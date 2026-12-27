#include "countdown.h"
#include <math.h>
#include <string.h>
#include "sim_config.h"
#include "led_map.h"
#include "ws2812.h"

#define CD_TWO_PI 6.28318530718f

/* 预计算：从上到下逐颗熄灭顺序/名次。
 * 先按行 y 从小到大（顶部先熄灭），同一行按 x 从左到右，顺序稳定、不会来回跳。 */
static uint8_t s_cd_order[LED_COUNT];
static uint8_t s_cd_rank[LED_COUNT];
static bool    s_geo_ready = false;

static void ensure_geo(void)
{
    if (s_geo_ready) {
        return;
    }
    int pos = 0;
    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            int idx = led_map[y][x];
            if (idx < 0) continue;
            s_cd_order[pos] = (uint8_t)idx;
            s_cd_rank[idx] = (uint8_t)pos;
            pos++;
        }
    }
    /* 理论上 11x11 圆盘正好 97 颗；若映射异常则补全，保证索引有效 */
    for (int i = 0; i < LED_COUNT && pos < LED_COUNT; i++) {
        bool used = false;
        for (int k = 0; k < pos; k++) {
            if (s_cd_order[k] == (uint8_t)i) { used = true; break; }
        }
        if (!used) {
            s_cd_order[pos] = (uint8_t)i;
            s_cd_rank[i] = (uint8_t)pos;
            pos++;
        }
    }
    s_geo_ready = true;
}

static float clamp01(float v)
{
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

/* 单颗 LED 熄灭爆炸包络（0..255）：
 *   0..RISE  : 从 0 平滑渐亮到峰值（短促但不突亮）
 *   RISE..DUR: 峰值后二次衰减到 0
 * 只作用于这一颗灯，不影响周围任何灯。 */
static float explode_brightness(float age)
{
    if (age <= 0.0f || age >= CD_EXPLODE_DUR_S) {
        return 0.0f;
    }
    if (age < CD_EXPLODE_RISE_S) {
        float t = age / CD_EXPLODE_RISE_S;
        float k = t * t * (3.0f - 2.0f * t);       /* smoothstep：瞬间变亮的过渡 */
        return k * 255.0f;
    }
    float u = (age - CD_EXPLODE_RISE_S) / CD_EXPLODE_FALL_S;
    if (u < 0.0f) u = 0.0f;
    if (u > 1.0f) u = 1.0f;
    float k = 1.0f - u;
    return k * k * 255.0f;                         /* 亮闪后快速衰减 */
}

void countdown_init(countdown_ctx_t *c)
{
    ensure_geo();
    if (c) {
        memset(c, 0, sizeof(*c));
        c->state = COUNTDOWN_IDLE;
    }
}

bool countdown_start(countdown_ctx_t *c, int hours, int minutes, int seconds)
{
    ensure_geo();
    if (!c) return false;
    if (hours < 0) hours = 0;
    if (hours > 23) hours = 23;
    if (minutes < 0) minutes = 0;
    if (minutes > 59) minutes = 59;
    if (seconds < 0) seconds = 0;
    if (seconds > 59) seconds = 59;
    float total = (float)(hours * 3600 + minutes * 60 + seconds);
    if (total <= 0.0f) {
        return false;
    }
    c->total_s = total;
    c->remaining_s = total;
    c->anim_t = 0.0f;
    c->finish_t = 0.0f;
    c->state = COUNTDOWN_RUNNING;
    return true;
}

void countdown_cancel(countdown_ctx_t *c)
{
    if (!c) return;
    c->state = COUNTDOWN_IDLE;
    c->total_s = 0.0f;
    c->remaining_s = 0.0f;
    c->anim_t = 0.0f;
    c->finish_t = 0.0f;
}

uint32_t countdown_update(countdown_ctx_t *c, float dt)
{
    if (!c || dt <= 0.0f) return CD_EVT_NONE;
    if (dt > 0.25f) dt = 0.25f;   /* 覆盖 5FPS（200ms 帧间隔），低 FPS 档位计时不慢放 */
    c->anim_t += dt;

    if (c->state == COUNTDOWN_RUNNING) {
        c->remaining_s -= dt;
        if (c->remaining_s <= 0.0f) {
            c->remaining_s = 0.0f;
            c->finish_t = 0.0f;
            c->state = COUNTDOWN_FINISHED;
            return CD_EVT_FINISHED;
        }
    } else if (c->state == COUNTDOWN_FINISHED) {
        /* 保持全灭 + 快闪红灯，直到用户用力摇晃退出（主循环负责取消） */
        c->finish_t += dt;
    }
    return CD_EVT_NONE;
}

void countdown_draw(const countdown_ctx_t *c)
{
    ensure_geo();
    ws2812_clear();
    if (!c || c->total_s <= 0.0f) {
        return;
    }

    if (c->state == COUNTDOWN_RUNNING) {
        float elapsed = c->total_s - c->remaining_s;
        if (elapsed < 0.0f) elapsed = 0.0f;
        if (elapsed > c->total_s) elapsed = c->total_s;

        /* 当前正在计时的那颗 = 已过进度对应的名次（0..96） */
        int rank = (int)(clamp01(elapsed / c->total_s) * (float)LED_COUNT);
        if (rank < 0) rank = 0;
        if (rank > LED_COUNT - 1) rank = LED_COUNT - 1;

        float breath = 0.5f + 0.5f * sinf(c->anim_t * CD_TWO_PI * CD_ACTIVE_BREATH_HZ);
        uint8_t yellow_br = (uint8_t)(CD_ACTIVE_BR_MIN +
                                      (255.0f - CD_ACTIVE_BR_MIN) * breath);

        for (int i = 0; i < LED_COUNT; i++) {
            int pos = (int)s_cd_rank[i];
            if (pos < rank) {
                /* 已熄灭的灯：只有刚熄灭的那一小段时间内单独闪红爆炸 */
                float kill_t = ((float)(pos + 1) / (float)LED_COUNT) * c->total_s;
                float age = elapsed - kill_t;
                float brf = explode_brightness(age);
                if (brf > 0.5f) {
                    if (brf > 255.0f) brf = 255.0f;
                    uint8_t br = (uint8_t)brf;
                    ws2812_set_capped(i, 229, 0, 0, br);   /* 只亮这一颗：红闪爆炸 */
                }
            } else if (pos == rank) {
                ws2812_set_capped(i, 153, 153, 0, yellow_br);   /* 当前计时点：标准黄呼吸 */
            } else {
                ws2812_set_capped(i, 0, 153, 153, 220);         /* 尚未熄灭：标准青常亮 */
            }
        }
    } else if (c->state == COUNTDOWN_FINISHED) {
        /* 最后一颗也按“单颗红色爆炸”消失（从 0 渐亮，不突亮），
         * 随后保持全黑 CD_FINISH_DARK_S，再全盘红色渐变呼吸告警直到摇晃退出。 */
        float last_age = c->finish_t;
        float brf = explode_brightness(last_age);
        if (brf > 0.5f) {
            if (brf > 255.0f) brf = 255.0f;
            uint8_t br = (uint8_t)brf;
            uint8_t last_idx = s_cd_order[LED_COUNT - 1];
            ws2812_set_capped(last_idx, 229, 0, 0, br);
            return;
        }
        if (c->finish_t < CD_FINISH_DARK_S) {
            return;                              /* 全黑停顿 */
        }
        /* 全灭停顿后，整屏红色告警采用平滑余弦渐变呼吸（亮→暗→亮），
         * 不做硬开硬关的突变闪烁，避免刺眼。 */
        float t_alert = c->finish_t - CD_FINISH_DARK_S;
        if (t_alert < 0.0f) t_alert = 0.0f;
        float ph = t_alert * CD_FINISH_BLINK_HZ * CD_TWO_PI;
        float k = 0.5f - 0.5f * cosf(ph);
        float brf_alert = CD_FINISH_BLINK_BR_MIN +
                          (CD_FINISH_BLINK_BR_MAX - CD_FINISH_BLINK_BR_MIN) * k;
        if (brf_alert > 0.5f) {
            if (brf_alert > 255.0f) brf_alert = 255.0f;
            uint8_t br = (uint8_t)(brf_alert + 0.5f);
            for (int i = 0; i < LED_COUNT; i++) {
                ws2812_set_capped(i, 229, 0, 0, br);
            }
        }
    }
}