#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/rmt_tx.h"
#include "driver/rmt_encoder.h"
#include "soc/soc_caps.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "ws2812.h"
#include "config.h"
#include "led_map.h"


/* 两次灯帧之间必须保留 >280us 的低电平复位时间，否则灯珠可能把新帧数据接到旧帧尾部，
 * 表现为随机错位/彩点。WS2812 整帧约 2.9ms；高 FPS 档位或“无限制”档位下帧间隔会逼近硬件下限，
 * 这里在上一帧发完后若间隔不足 7ms 就补足 500us 复位低电平，保证任意帧率下锁存安全。 */
#define WS2812_RESET_GAP_US       500
#define WS2812_CATCHUP_WINDOW_US  7000

/* RMT 计数分辨率 10MHz -> 1 tick = 0.1us
 * WS2812B 时序: T0H=0.3us T0L=0.9us | T1H=0.7us T1L=0.5us (周期 1.2us ≈ 833kHz) */
#define WS2812_RMT_RES_HZ   (10 * 1000 * 1000)
#define WS2812_T0H_TICKS    3
#define WS2812_T0L_TICKS    9
#define WS2812_T1H_TICKS    7
#define WS2812_T1L_TICKS    5

static const int s_pins[] = WS2812_DATA_PINS;
#define PIN_COUNT ((int)(sizeof(s_pins) / sizeof(s_pins[0])))

static rmt_channel_handle_t  s_chan[PIN_COUNT];
static rmt_encoder_handle_t  s_encoder[PIN_COUNT];

static uint8_t s_rgb[LED_COUNT][3];       /* 逻辑帧缓冲: RGB */
static uint8_t s_tx_buf[LED_COUNT * 3];   /* RMT 发送缓冲: GRB（异步发送期间禁止改写） */
static int64_t s_tx_launch_us = 0;        /* 上一帧发起时刻，用于补帧复位间隔兜底 */
/* 全局亮度硬上限：满档只到 128/255 ≈ 50%，避免 100% 满亮发热/刺眼；
 * 设置档位仍为 1..100，由 settings_brightness_to_u8() 映射到 0..128。 */
#define WS2812_GLOBAL_BRIGHTNESS_MAX 128u

static uint8_t s_global_brightness = WS2812_GLOBAL_BRIGHTNESS_MAX; /* 全局亮度，默认最高约 50% */
static bool s_tx_busy = false;            /* 上一帧是否仍在 RMT 后台发送 */

void ws2812_set_global_brightness(uint8_t brightness)
{
    if (brightness > WS2812_GLOBAL_BRIGHTNESS_MAX) brightness = WS2812_GLOBAL_BRIGHTNESS_MAX;
    s_global_brightness = brightness;
}


esp_err_t ws2812_init(void)
{
    memset(s_rgb, 0, sizeof(s_rgb));

    for (int k = 0; k < PIN_COUNT; k++) {
        rmt_tx_channel_config_t chan_cfg = {
            .gpio_num = s_pins[k],
            .clk_src = RMT_CLK_SRC_DEFAULT,
            .resolution_hz = WS2812_RMT_RES_HZ,
            /* 每通道 1 个内存块：ESP32=64 字；驱动内部自动分块 ping-pong 发送 */
            .mem_block_symbols = SOC_RMT_MEM_WORDS_PER_CHANNEL,
            .trans_queue_depth = 4,
            /* 提高 RMT 中断优先级到最高档（3），缩短半块重填延迟，避免长帧传输中被其他中断/主循环任务延迟
             * 而缺数据，表现为随机彩点或错位。 */
            .intr_priority = 3,
        };
        esp_err_t err = rmt_new_tx_channel(&chan_cfg, &s_chan[k]);
        if (err != ESP_OK) {
            return err;
        }

        /* 每个 bit 先输出高电平脉冲(level0=1, duration0=T?H)，再输出低电平(level1=0, duration1=T?L) */
        rmt_bytes_encoder_config_t enc_cfg = {
            .bit0 = {
                .level0 = 1, .duration0 = WS2812_T0H_TICKS,
                .level1 = 0, .duration1 = WS2812_T0L_TICKS,
            },
            .bit1 = {
                .level0 = 1, .duration0 = WS2812_T1H_TICKS,
                .level1 = 0, .duration1 = WS2812_T1L_TICKS,
            },
            .flags.msb_first = true,
        };
        err = rmt_new_bytes_encoder(&enc_cfg, &s_encoder[k]);
        if (err != ESP_OK) {
            return err;
        }

        err = rmt_enable(s_chan[k]);
        if (err != ESP_OK) {
            return err;
        }
    }

    ws2812_clear();
    ws2812_show_raw();
    ws2812_wait_idle();   /* 初始化清屏必须真正发完，避免后面 NVS/Flash 操作打断首帧 */
    return ESP_OK;
}

void ws2812_clear(void)
{
    memset(s_rgb, 0, sizeof(s_rgb));
}

void ws2812_set(int idx, uint8_t r, uint8_t g, uint8_t b)
{
    if (idx < 0 || idx >= LED_COUNT) return;
    s_rgb[idx][0] = r;
    s_rgb[idx][1] = g;
    s_rgb[idx][2] = b;
}

void ws2812_get(int idx, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (!r || !g || !b) return;
    if (idx < 0 || idx >= LED_COUNT) {
        *r = 0; *g = 0; *b = 0;
        return;
    }
    *r = s_rgb[idx][0];
    *g = s_rgb[idx][1];
    *b = s_rgb[idx][2];
}

void ws2812_cap_rgb(uint8_t *r, uint8_t *g, uint8_t *b)
{
    uint8_t vr = *r, vg = *g, vb = *b;
    int nz = (vr > 0) + (vg > 0) + (vb > 0);
    if (nz == 0) {
        return;
    }
    if (nz == 1) {
        if (vr > WS2812_CAP_MONO) vr = WS2812_CAP_MONO;
        if (vg > WS2812_CAP_MONO) vg = WS2812_CAP_MONO;
        if (vb > WS2812_CAP_MONO) vb = WS2812_CAP_MONO;
    } else if (nz == 2) {
        /* 双通道颜色按最大通道等比缩放，而不是单通道硬截断：
         * 蓝色 (0,96,229) 直接截断会变成偏青的 (0,96,153)，
         * 粉色 (255,0,153) 会偏紫；等比缩放保持色相不变且仍满足每通道 ≤153。 */
        int mx = vr > vg ? vr : vg;
        if (vb > mx) mx = vb;
        if (mx > WS2812_CAP_DUAL) {
            vr = (uint8_t)(((int)vr * WS2812_CAP_DUAL + mx / 2) / mx);
            vg = (uint8_t)(((int)vg * WS2812_CAP_DUAL + mx / 2) / mx);
            vb = (uint8_t)(((int)vb * WS2812_CAP_DUAL + mx / 2) / mx);
        }
    } else {
        if (vr == vg && vg == vb) {
            if (vr > WS2812_CAP_WHITE) vr = vg = vb = WS2812_CAP_WHITE;
        } else {
            int total = (int)vr + vg + vb;
            if (total > WS2812_CAP_TOTAL_MIX) {
                float scale = (float)WS2812_CAP_TOTAL_MIX / (float)total;
                vr = (uint8_t)((float)vr * scale);
                vg = (uint8_t)((float)vg * scale);
                vb = (uint8_t)((float)vb * scale);
            }
        }
    }
    *r = vr;
    *g = vg;
    *b = vb;
}

/* 标准可见色的最低有效通道（与全白亮度上限 63 对齐）。
 * 低亮度缩放后若整通道被截成 0，只给达到该阈值的有效颜色保底 1；
 * 低于阈值的暗微光/淡出残值按正常截断归零，避免“原本应熄灭的灯”被抬成浅白。 */
#define WS2812_MIN_SAFE_CHANNEL 63u

static uint8_t ws2812_scale_channel(uint8_t c, uint32_t eff)
{
    if (c == 0u || eff == 0u) return 0u;
    if (eff >= 255u) return c;
    uint8_t out = (uint8_t)(((uint32_t)c * eff) >> 8);
    if (out == 0u && c >= WS2812_MIN_SAFE_CHANNEL) out = 1u;
    return out;
}

void ws2812_set_capped(int idx, uint8_t r, uint8_t g, uint8_t b, uint8_t brightness)
{
    /* 明确熄灭（本灯亮度为 0 或全局亮度为 0）时直接输出全黑 */
    if (brightness == 0u || s_global_brightness == 0u) {
        ws2812_set(idx, 0u, 0u, 0u);
        return;
    }
    ws2812_cap_rgb(&r, &g, &b);
    uint32_t eff = ((uint32_t)brightness * (uint32_t)s_global_brightness + 127u) / 255u;
    if (eff < 255u) {
        r = ws2812_scale_channel(r, eff);
        g = ws2812_scale_channel(g, eff);
        b = ws2812_scale_channel(b, eff);
    }
    ws2812_set(idx, r, g, b);
}

void ws2812_show_raw(void)
{
    /* 上一帧由 RMT 硬件在后台发送（整帧约 2.9ms），默认 100Hz 主循环下早已完成；
     * 开头只确认上一帧结束以安全复用 tx_buf；高 FPS 档位下如需等 RMT 完成会自动等待，
     * 因此“无限制”档位的实际帧率也受 WS2812 约 2.9ms 帧长 + 0.5ms 复位的硬件下限约束。 */
    if (s_tx_busy) {
        for (int k = 0; k < PIN_COUNT; k++) {
            esp_err_t werr = rmt_tx_wait_all_done(s_chan[k], 5);
            if (werr != ESP_OK) {
                return;
            }
        }
        s_tx_busy = false;
        /* 若上一帧发起至今不足 7ms，等待补足复位低电平再发（高帧率/追赶补帧时防止锁存错位） */
        if (s_tx_launch_us > 0 &&
            (esp_timer_get_time() - s_tx_launch_us) < WS2812_CATCHUP_WINDOW_US) {
            esp_rom_delay_us(WS2812_RESET_GAP_US);
        }
    }

    /* 电脑端已算好实际亮度，这里只做 RGB->GRB，不再做 Gamma/全局亮度 */
    for (int i = 0; i < LED_COUNT; i++) {
        s_tx_buf[i * 3 + 0] = s_rgb[i][1]; /* G */
        s_tx_buf[i * 3 + 1] = s_rgb[i][0]; /* R */
        s_tx_buf[i * 3 + 2] = s_rgb[i][2]; /* B */
    }

    rmt_transmit_config_t tx_cfg = { .loop_count = 0 };
    int started = 0;
    for (int k = 0; k < PIN_COUNT; k++) {
        esp_err_t err = rmt_transmit(s_chan[k], s_encoder[k], s_tx_buf, sizeof(s_tx_buf), &tx_cfg);
        if (err == ESP_OK) {
            started++;
        }
    }

    /* 不阻塞等待发送完成：CPU 立刻继续仿真/渲染，RMT 硬件后台输出 2.9ms。
     * WS2812 锁存复位要求低电平 >280us：下一帧在 10ms 后开始，天然满足锁存时序，
     * 同时也省掉了原先每帧多余的 1ms vTaskDelay。 */
    s_tx_launch_us = esp_timer_get_time();
    s_tx_busy = (started > 0);
}

void ws2812_wait_idle(void)
{
    if (!s_tx_busy) {
        return;
    }
    for (int k = 0; k < PIN_COUNT; k++) {
        rmt_tx_wait_all_done(s_chan[k], 100);
    }
    s_tx_busy = false;
}