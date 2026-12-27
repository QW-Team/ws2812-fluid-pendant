/* ====================================================================
 * 流体吊坠 V2 正式固件（ESP32-PICO-V3）
 * --------------------------------------------------------------------
 * 功能：
 *   1) 6 轴 IMU（LSM6DS3TR-C / ICM-42670-P 自动识别）驱动流体仿真：
 *      - 13x13 PIC/FLIP 仿真（粒子数可在设置里调节 10..150，默认 50）
 *      - 重力驱动流动/飞溅；任意方向甩动的线性加速度惯性（水被甩向甩动方向）
 *      - 陀螺仪 Z 轴驱动平放旋转（离心 + 粘性共转 + 壁面拖曳）
 *   2) 首次开机（NVS 无有效校准）或手动触发时走 6 面校准（平放/上/下/中间平放/左/右）
 *   3) 97 颗 WS2812 圆盘 1:1 显示；流体支持 3 种样式（默认 / 压力大处变亮 / 白色浪花）
 *   3b) 开机首次过渡（进入流体/首次校准）：开机圆弧动画——圆形遮罩从中心向外扩大，
 *       圆内显示深海军蓝背景 + 深绿开机 logo（logo 随圆弧逐步揭示，圆外熄灭）；整屏铺满
 *       停留 1s → 圆形半径缩回中心并逐颗熄灭（logo 一起被圆形吃掉）→ 切到目标画面；
 *       扩散/缩回各 0.378s，总时长约 1.756s
 *       手动关机/自动关机同样复用这套圆弧 logo 动画，播完缩回熄灭后再断电深睡；
 *       其余模式切换/菜单转场仍为原 0.90s 青色粒子动画，不走开机圆弧
 *   4) 轻弹敲击手势（IMU 2ms 采样检测，静默 450ms 结算，防晃动/翻面误触）：
 *      - 有效敲击会清零摇晃力度累计，避免五连击被误判成摇晃退出
 *      - 流体模式：敲两下换颜色（色相 +32 循环 8 色）、敲三下换样式（1→2→3→1）、
 *        敲五下开关居中显示帧率（绿色数字只覆盖数字像素，周围流体照常显示）
 *      - 菜单页：任意菜单项敲两下 → 圆盘中央横向滚动显示该项中文名，滚一遍自动恢复图标
 *      - 颜色/样式写入 NVS，FPS 开关仅本次运行有效；滑动/确认会立即收起中文名
 *   5) 任意模式、任意方向用力摇晃（按线性加速度力度加权，默认阈值 2.2g，摇晃灵敏度 0..10 可调）→ 打开主菜单
 *      已在主菜单继续摇晃：不在第一项先回第一项“流体模拟”，再继续摇晃即进入流体（未校准则走校准）。
 *      平拿设备：左右倾斜圆弧滑动选项（数值页按住可连续调节）；
 *      前推并保持 0.65 秒确认（相对中性持握前倾约 60°；顶部圆点白→绿渐变，保持阶段绿色脉动，保持满立即执行并开始切换动画）
 *      主菜单（9 项）：流体模拟 / 火焰模拟 / 动画模式 / 展示模式 / 倒计时 /
 *            秒表 / 游戏模式 / 设置 / 关机；退出模式后停留上次主菜单项
 *      展示模式：旧 ws2812-test 全部 13 个演示灯效，左右倾斜切换、不显示交互指示器
 *      火焰模拟：独立 11x11 热场火焰模拟（底部暖黄/橙渐变，仅上部火舌红色）
 *      动画模式：50 个动画（9 个基础动画 + 41 个纯色像素画：小猫/小狗/小鱼/火箭/月亮/骰子/吃豆人/俄罗斯方块…），左右倾斜切换、不显示指示器
 *      游戏模式：游戏选择页（贪吃蛇 / 打砖块）→ 前推确认开始；贪吃蛇用水平面四向倾斜控制
 *      流体模拟 / 火焰模拟 / 动画模式 / 展示模式 / 游戏模式 均通过任意方向用力摇晃（力度加权）退出回主菜单
 *      设置：粒子数量 / 屏幕亮度 / 自动关机(5..120s 或无限) / 帧率(5..185/无限制) / 流体设置 / 灵敏度 / 重校准 / 返回
 *      倒计时：全盘点亮，从上到下逐颗熄灭；当前颗黄灯呼吸；熄灭瞬间仅该颗渐亮闪红爆炸；
 *              最后一颗同样单颗爆炸后全灭停顿，再全盘红色渐变呼吸告警
 *      秒表：中央 1~60 秒数字；每满 1 分钟从最下左侧亮 1 颗分钟点，每圈 62 颗，
 *            满圈后从最下左侧重新叠色（青→红→黄循环）；回正只显示中上白点；
 *            左倾归零、右倾开始/暂停；退出统一用全局力度摇晃；5 秒无交互隐藏交互条并禁用手势，
 *            轻轻摇晃唤醒（需回中再恢复手势）
 *      静止放置超过设置时长（默认 30 秒）自动关机；校准/过渡/倒计时/秒表/展示/火焰/动画/游戏期间不自动关机
 *      关机进入深睡：手动/自动关机先播放完整圆弧 logo 动画，缩回全灭后关闭 LED 电源并保持，
 *      加速度计 WOM 中断 INT1(IO35) 唤醒（中等力度摇晃），唤醒后重新启动并默认进入流体模式；
 *      BOOT 键也可作为唤醒兜底
 *      设置与倒计时/自动关机设定写入 NVS（flip_cfg），重启不丢失
 *
 * 性能：主循环按设置里的 FPS 档位限帧（5/24/30/60/90/100/120/144/185/无限制，默认 100Hz）；
 *       WS2812 异步发送、IMU I2C 400kHz（独立采样任务 500Hz 轮询 400/416Hz ODR）、
 *       默认样式保持零额外密度/速度计算；压力与浪花样式只在渲染层做轻量统计，不影响流体仿真手感；
 *       低 FPS 档位自动提高单帧最大仿真步数，保持真实时间流速；已完全关闭串口控制台与调试输出，运行时无串口开销。
 *
 * 重校准入口：
 *   - 主菜单 → 设置 → 重校准（前推确认）
 *   - 正常运行时按住 BOOT(IO0/TP3→GND) 2 秒
 * ==================================================================== */
#include <string.h>
#include <stdbool.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "nvs_flash.h"

#include "config.h"
#include "led_map.h"
#include "ws2812.h"
#include "imu.h"
#include "sand_sim.h"
#include "attitude.h"
#include "calib.h"
#include "render.h"
#include "settings.h"
#include "menu.h"
#include "shake.h"
#include "countdown.h"
#include "stopwatch.h"
#include "slosh.h"
#include "showcase.h"
#include "flame.h"
#include "anim.h"
#include "game.h"
#include "ui_fx.h"
#include "boot_logo.h"
#include "tap_det.h"


typedef enum {
    APP_FLUID = 0,
    APP_MENU,
    APP_CALIB,
    APP_COUNTDOWN,
    APP_STOPWATCH,
    APP_SHOWCASE,
    APP_FLAME,
    APP_ANIM,
    APP_GAME,
    APP_TRANS,      /* 进入模式统一粒子过渡：扩散→铺满→缩回，结束后切到目标模式 */
    APP_SHUTDOWN,   /* 关机过渡目标：缩回完成并播放完动画后再关屏进入深睡 */
} app_mode_t;

/* 这些模式运行期间不累计静止时间，避免正在计时/校准/演示时被自动关机打断 */
static bool mode_blocks_auto_off(app_mode_t st)
{
    switch (st) {
    case APP_TRANS:
    case APP_SHUTDOWN:
    case APP_CALIB:
    case APP_COUNTDOWN:
    case APP_STOPWATCH:
    case APP_SHOWCASE:
    case APP_FLAME:
    case APP_ANIM:
    case APP_GAME:
        return true;
    default:
        return false;
    }
}

static fluid_sim_t    s_sim;
static fluid_render_t s_render;
static attitude_t     s_att;
static imu_t          s_imu;
static calib_ctx_t    s_cal;
static imu_calib_t    s_calib;
static app_settings_t s_settings;
static menu_ctx_t     s_menu;
static countdown_ctx_t s_cd;
static stopwatch_ctx_t s_sw;
static showcase_ctx_t  s_show;
static flame_ctx_t     s_flame;
static anim_ctx_t      s_anim;
static game_ctx_t      s_game;
static slosh_filter_t  s_slosh;
static app_mode_t     s_app = APP_FLUID;
static bool           s_has_calib = false;
static bool           s_calib_return_fluid = true;
static float          s_idle_s = 0.0f;   /* 静止累计时间（自动关机用） */
static bool           s_cfg_dirty = false; /* 设置改动尚未写入 NVS */
static int64_t        s_cfg_dirty_us = 0;  /* 最近一次设置改动时间（防抖写 NVS） */
static int            s_last_main_sel = 0; /* 记住上次停留的主菜单项（退出模式回到该项） */
static bool           s_fluid_show_fps = false;  /* 流体模式敲五下切换：居中显示帧率叠加显示（不持久化） */
static float          s_fluid_fps_ema = 100.0f;  /* 主循环实际帧率平滑值 */

/* 统一进入模式过渡（流体/展示/火焰/动画/游戏/倒计时/秒表/校准/关机）
 * 开机首次过渡与关机复用圆弧 logo 动画（铺满后停留 1s），其余过渡保持 0.9s */
static app_mode_t     s_trans_target = APP_FLUID;
static app_mode_t     s_trans_from = APP_MENU;  /* 过渡开始前所在模式（关机动画失败时恢复原画面） */
static float          s_trans_t = 0.0f;
static float          s_trans_anim_t = 0.0f;
/* 开机首次过渡与关机：启用圆弧+logo 动画（铺满后停留 1s）；其余过渡保持 0.9s 粒子动画 */
static bool           s_trans_boot_logo = false;
static bool           s_boot_logo_pending = true;
/* 过渡开始瞬间的原页面帧缓冲快照：扩散阶段在原页面上叠加粒子，不再清空画布 */
static uint8_t        s_trans_src[LED_COUNT][3];

/* 甩动检测状态（逻辑在 shake.h：按线性加速度力度加权累计，默认阈值 2.2g） */
static shake_det_t s_shake;

/* ---- 高频 IMU 采样任务（400/416Hz ODR，2ms 轮询）+ 敲击手势检测 ----
 * 主循环默认 100Hz（可由设置里的 FPS 档位调节），只从快照读取最新 IMU 数据；采样任务独占 I2C，
 * 每个新样本同时喂给 tap_det，避免主循环（低 FPS 档位时更慢）漏掉短促敲击脉冲。 */
static tap_det_t      s_tap;
static int64_t        s_tap_epoch_us = 0;
static imu_sample_t   s_imu_snap;
static int64_t        s_imu_snap_us = 0;
static bool           s_imu_snap_valid = false;
static portMUX_TYPE   s_imu_snap_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool  s_imu_task_pause_req = false;
static volatile bool  s_imu_task_paused = false;
static TaskHandle_t   s_imu_sampler_task = NULL;

#define TAP_EVT_QUEUE_LEN 16
static tap_event_t    s_tap_q[TAP_EVT_QUEUE_LEN];
static int            s_tap_q_head = 0;
static int            s_tap_q_tail = 0;
static int            s_tap_q_count = 0;
static portMUX_TYPE   s_tap_q_mux = portMUX_INITIALIZER_UNLOCKED;

/* 有效敲击后丢弃摇晃累计：五连击等快速敲击的脉冲间隔可能小于摇晃的 0.15s 间隙，
 * 若不清零会把连续敲击误累计成“持续摇晃”而退出到主菜单；只清累计，不动重力估计/冷却。 */
static void reset_shake_progress(void)
{
    shake_det_reset_progress(&s_shake);
}

static void reset_shake_det(void)
{
    memset(&s_shake, 0, sizeof(s_shake));
    shake_det_set_level(&s_shake, (int)s_settings.shake_sens);
}

/* 深睡时用 gpio_hold 保持 LED_EN(IO2) 低电平、WS2812 DIN(IO4) 低电平，唤醒启动时先释放 */
static void release_sleep_holds(void)
{
    gpio_hold_dis(LED_POWER_EN_PIN);
    const int data_pins[] = WS2812_DATA_PINS;
    for (size_t i = 0; i < sizeof(data_pins) / sizeof(data_pins[0]); i++) {
        gpio_hold_dis((gpio_num_t)data_pins[i]);
    }
}

/* ---------------- LED 电源开关 ---------------- */
static void led_power_init(void)
{
    /* 先预先把 WS2812 数据脚拉低，再给灯珠上电：避免上电瞬间 DIN 悬空被噪声误采样，
     * 在部分灯珠里锁存出随机彩点。 */
    const int data_pins[] = WS2812_DATA_PINS;
    for (size_t i = 0; i < sizeof(data_pins) / sizeof(data_pins[0]); i++) {
        gpio_config_t dio = {
            .pin_bit_mask = 1ULL << data_pins[i],
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        gpio_config(&dio);
        gpio_set_level((gpio_num_t)data_pins[i], 0);
    }

    gpio_config_t io = {
        .pin_bit_mask = 1ULL << LED_POWER_EN_PIN,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));
    gpio_set_level(LED_POWER_EN_PIN, 0);       /* 先保持关断 */
    vTaskDelay(pdMS_TO_TICKS(5));
    gpio_set_level(LED_POWER_EN_PIN, 1);       /* 打开 LED_VDD */
    vTaskDelay(pdMS_TO_TICKS(20));             /* 等灯珠上电稳定 */
}

/* ---------------- BOOT 按键（IO0，低电平=按下） ---------------- */
static void boot_button_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << BOOT_BUTTON_PIN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));
}

/* 流体模式显示值：主循环实际帧率平滑值（3 位数字显示上限 999） */
static uint16_t fluid_fps_display_value(void)
{
    int v = (int)(s_fluid_fps_ema + 0.5f);
    if (v < 0) v = 0;
    if (v > 999) v = 999;
    return (uint16_t)v;
}

/* 进入/重建流体渲染器后同步其显示选项（颜色、样式、FPS 叠加） */
static void sync_fluid_render_options(void)
{
    s_render.color_idx = s_settings.color_idx % FLUID_COLOR_COUNT;
    s_render.style = s_settings.fluid_style;
    s_render.fps_show = s_fluid_show_fps ? 1u : 0u;
    s_render.fps_value = fluid_fps_display_value();
}

static void reset_fluid_mode_state(void)
{
    fluid_sim_init(&s_sim);
    if ((int)s_settings.particles != s_sim.num_particles) {
        fluid_sim_set_particles(&s_sim, (int)s_settings.particles);
    }
    fluid_render_init(&s_render);
    sync_fluid_render_options();
    memset(&s_att, 0, sizeof(s_att));
    slosh_reset(&s_slosh);
}

/* 流体模式敲击手势：
 *   敲两下 → 换颜色（色相 +32，8 个明显不同的颜色循环）
 *   敲三下 → 换样式（1 默认 → 2 压力大处变亮 → 3 白色浪花 → 1）
 *   敲五下 → 开关居中显示帧率（仅本次运行，不写 NVS）
 * 颜色/样式写入设置并走 400ms 防抖落盘；其他击数忽略。 */
static void handle_fluid_tap(uint8_t count)
{
    if (count == 2) {
        uint8_t next = (uint8_t)((s_settings.color_idx + FLUID_TAP_HUE_STEP) & 0xFFu);
        s_settings.color_idx = next;
        s_render.color_idx = next;
        s_cfg_dirty = true;
        s_cfg_dirty_us = esp_timer_get_time();
        s_idle_s = 0.0f;
    } else if (count == 3) {
        uint8_t next = (uint8_t)(s_settings.fluid_style + 1u);
        if (next < SETTINGS_FLUID_STYLE_MIN || next > SETTINGS_FLUID_STYLE_MAX) {
            next = SETTINGS_FLUID_STYLE_DEFAULT;
        }
        s_settings.fluid_style = next;
        s_render.style = next;
        s_cfg_dirty = true;
        s_cfg_dirty_us = esp_timer_get_time();
        s_idle_s = 0.0f;
    } else if (count == 5) {
        s_fluid_show_fps = !s_fluid_show_fps;
        s_render.fps_show = s_fluid_show_fps ? 1u : 0u;
        s_render.fps_value = fluid_fps_display_value();
        s_idle_s = 0.0f;
    }
}

static void begin_mode_transition(app_mode_t target)
{
    /* 先保存当前屏幕原页面的最终颜色（已含亮度缩放），供扩散阶段做底图 */
    for (int i = 0; i < LED_COUNT; i++) {
        ws2812_get(i, &s_trans_src[i][0], &s_trans_src[i][1], &s_trans_src[i][2]);
    }
    s_trans_from = (s_app == APP_TRANS) ? s_trans_target : s_app;
    s_trans_target = target;
    s_trans_t = 0.0f;
    s_trans_anim_t = 0.0f;
    /* 开机首次过渡与关机都走圆弧 logo 动画；其余模式切换保持 0.9s 粒子过渡 */
    s_trans_boot_logo = ui_fx_uses_boot_arc(s_boot_logo_pending, target == APP_SHUTDOWN);
    s_boot_logo_pending = false;
    s_app = APP_TRANS;
    s_idle_s = 0.0f;
    /* 过渡动画：普通过渡 0.9s；开机首次与关机因铺满停留显示开机 logo 1s，共约 1.76s。
     * 结束后回到主菜单时不再叠加额外输入屏蔽；仍保留 ignore_until_neutral，需回正后才接受下一次手势。 */
    if (target == APP_MENU) s_menu.block_t = 0.0f;
}

static void enter_fluid_mode(void)
{
    reset_fluid_mode_state();
    begin_mode_transition(APP_FLUID);
}

static void start_recalibration(bool return_to_fluid)
{
    /* 不立刻擦除 NVS：中途甩动退出/失败时仍保留旧校准可用，成功后覆盖写入 */
    if (s_app == APP_COUNTDOWN ||
        (s_app == APP_TRANS && s_trans_target == APP_COUNTDOWN)) {
        countdown_cancel(&s_cd);
    }
    calib_begin(&s_cal);
    s_calib_return_fluid = return_to_fluid;
    begin_mode_transition(APP_CALIB);
}

static bool enter_countdown_mode(void)
{
    if (!countdown_start(&s_cd, (int)s_settings.cd_hours,
                         (int)s_settings.cd_minutes, (int)s_settings.cd_seconds)) {
        return false;
    }
    begin_mode_transition(APP_COUNTDOWN);
    return true;
}

/* 主菜单确认“流体模拟”：已校准则进入流体；尚未校准则走首次校准流程 */
static void enter_fluid_or_calibrate(float *sim_acc)
{
    if (s_has_calib) {
        enter_fluid_mode();
        if (sim_acc) *sim_acc = 0.0f;
    } else {
        start_recalibration(true);
    }
}

static void enter_stopwatch_mode(void)
{
    stopwatch_init(&s_sw);
    /* 沿用菜单里已跟踪的姿态，避免重置后瞬间误判；退出由全局摇晃统一处理 */
    begin_mode_transition(APP_STOPWATCH);
}

static void enter_showcase_mode(void)
{
    showcase_init(&s_show);
    begin_mode_transition(APP_SHOWCASE);
}

static void enter_flame_mode(void)
{
    flame_init(&s_flame);
    begin_mode_transition(APP_FLAME);
}

static void enter_anim_mode(void)
{
    anim_init(&s_anim);
    begin_mode_transition(APP_ANIM);
}

static void enter_game_mode(void)
{
    game_init(&s_game);
    begin_mode_transition(APP_GAME);
}

/* 进入过渡的背景帧：直接绘制目标模式的当前静态画面（不推进目标状态）。
 * 校准模式初始画面为全红，与 calib.c 的 ST_START_RED 一致。 */
static void draw_mode_frame(app_mode_t mode)
{
    switch (mode) {
    case APP_FLUID:
        fluid_render_frame(&s_sim, &s_render);
        break;
    case APP_COUNTDOWN:
        countdown_draw(&s_cd);
        break;
    case APP_STOPWATCH:
        stopwatch_draw(&s_sw);
        break;
    case APP_SHOWCASE:
        showcase_draw(&s_show);
        break;
    case APP_FLAME:
        flame_draw(&s_flame);
        break;
    case APP_ANIM:
        anim_draw(&s_anim);
        break;
    case APP_GAME:
        game_draw(&s_game);
        break;
    case APP_CALIB:
        ws2812_clear();
        for (int i = 0; i < LED_COUNT; i++) ws2812_set_capped(i, 255, 0, 0, 255);
        break;
    case APP_MENU:
        menu_draw(&s_menu, &s_settings);
        break;
    case APP_SHUTDOWN:
        ws2812_clear();   /* 关机：圆弧 logo 动画缩回熄灭后再清屏，随后真正断电进入深睡 */
        break;
    default:
        ws2812_clear();
        break;
    }
}

/* 开机/关机圆弧动画帧：圆形遮罩内的格子填深海军蓝背景，落在开机 logo 上的格子显示深绿；
 * 圆外全部熄灭（不画目标背景、不叠加圆外 logo）。圆弧扩大时逐步揭示 logo，
 * 缩回时 logo 随圆形边界一起被遮掉熄灭。 */
static void draw_boot_anim_frame(float t)
{
    ws2812_clear();
    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            int idx = led_map[y][x];
            if (idx < 0) continue;
            if (!ui_fx_boot_lit(x, y, MENU_ANIM_PAGE_S, t)) continue;
            uint8_t rgb[3];
            if (boot_logo_pixel(x, y, rgb)) {
                ws2812_set_capped(idx, rgb[0], rgb[1], rgb[2], 255);
            } else {
                ws2812_set_capped(idx, UI_FX_BOOT_BG_R, UI_FX_BOOT_BG_G, UI_FX_BOOT_BG_B,
                                  UI_FX_BOOT_BG_BR);
            }
        }
    }
}

/* 统一粒子覆盖：所有被粒子覆盖的灯颜色、亮度完全相同（标准青、全亮），
 * 不带涟漪/拖尾/闪烁。扩散阶段保留原页面作为背景，只把粒子覆盖上去（不清空画布）；
 * 铺满与缩回阶段背景切成目标模式/主菜单画面。
 * 开机首次过渡与关机改走独立圆形遮罩圆弧动画（draw_boot_anim_frame），不使用随机粒子。 */
static void draw_transition_frame(float p)
{
    if (s_trans_boot_logo) {
        draw_boot_anim_frame(s_trans_t);
        return;
    }
    if (p < UI_FX_FULL_START) {
        ws2812_clear();
        for (int i = 0; i < LED_COUNT; i++) {
            ws2812_set(i, s_trans_src[i][0], s_trans_src[i][1], s_trans_src[i][2]);
        }
    } else {
        draw_mode_frame(s_trans_target);
    }
    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            int idx = led_map[y][x];
            if (idx < 0) continue;
            uint8_t br = 0;
            if (ui_fx_particle(x, y, p, s_trans_anim_t, &br)) {
                ws2812_set_capped(idx, UI_FX_COLOR_R, UI_FX_COLOR_G, UI_FX_COLOR_B,
                                  UI_FX_COLOR_BR);
            }
        }
    }
}

static void open_main_menu(float *sim_acc)
{
    app_mode_t cur = (s_app == APP_TRANS) ? s_trans_target : s_app;
    if (cur == APP_MENU) {
        /* 已在主菜单：继续摇晃先回第一项“流体模拟”，已在第一项则再摇直接进入流体；
         * 若当前在设置/倒计时等子页，本次先回到主菜单上次项。 */
        if (s_app == APP_MENU) {
            menu_shake_action_t act = shake_menu_action(true, s_menu.page == MENU_PAGE_MAIN, s_menu.sel);
            if (act == MENU_SHAKE_BACK_LAST) {
                menu_enter_root_at_animated(&s_menu, s_last_main_sel);
            } else if (act == MENU_SHAKE_BACK_FIRST) {
                s_last_main_sel = 0;
                menu_enter_root_at_animated(&s_menu, 0);
            } else if (act == MENU_SHAKE_ENTER_FLUID) {
                s_last_main_sel = 0;
                enter_fluid_or_calibrate(sim_acc);
            }
        }
        s_idle_s = 0.0f;
        return;
    }
    if (cur == APP_CALIB) {
        calib_abort(&s_cal);
        memset(&s_att, 0, sizeof(s_att));
    }
    if (cur == APP_COUNTDOWN) {
        countdown_cancel(&s_cd);
    }
    if (cur == APP_STOPWATCH) {
        stopwatch_init(&s_sw);
    }
    if (cur == APP_SHOWCASE) {
        showcase_init(&s_show);
    }
    if (cur == APP_FLAME) {
        memset(&s_flame, 0, sizeof(s_flame));
    }
    if (cur == APP_ANIM) {
        memset(&s_anim, 0, sizeof(s_anim));
    }
    if (cur == APP_GAME) {
        memset(&s_game, 0, sizeof(s_game));
    }
    /* 摇晃/主动退出统一走扩散→铺满→缩回动画，缩回后停在离开前的主菜单项 */
    menu_enter_root_at(&s_menu, s_last_main_sel);
    begin_mode_transition(APP_MENU);
    s_idle_s = 0.0f;
}

static void imu_sampler_pause(void);
static void imu_sampler_resume(void);

/* ---------------- 关机：IMU 低功耗摇晃唤醒 + 深睡 ----------------
 * 返回 false 表示未能进入深睡（已恢复 IMU 正常运行），true 时实际不会返回。 */
static bool power_enter_deep_sleep(void)
{
    /* 设置项在菜单里改动后已按 0.4s 防抖落盘（离开菜单/关门前会立即落盘），
     * 这里不再无条件写 Flash：既减少擦写磨损，也避免异步灯帧还没发完时被 Flash 操作打断。
     * 若确实有未落盘的改动，先等当前帧发完再写。 */
    if (s_cfg_dirty) {
        ws2812_wait_idle();
        settings_save(&s_settings);
        s_cfg_dirty = false;
    }
    s_idle_s = 0.0f;
    /* 深睡前先暂停高频采样任务（独占 I2C），避免与低功耗唤醒模式配置冲突 */
    imu_sampler_pause();

    esp_err_t err = imu_enter_wake_mode(&s_imu,
                                        settings_boot_wake_threshold_g(s_settings.boot_sens));
    if (err != ESP_OK) {
        imu_sampler_resume();
        return false;
    }

    /* 等待 INT1 稳定为低：清锁存并确认设备已放稳，避免关机瞬间立刻被摇醒 */
    bool irq_low = false;
    for (uint32_t i = 0; i < WAKE_IRQ_SETTLE_TRIES; i++) {
        if (gpio_get_level(IMU_INT1_GPIO) == 0) {
            irq_low = true;
            break;
        }
        imu_clear_wake_irq(&s_imu);
        vTaskDelay(pdMS_TO_TICKS(WAKE_IRQ_SETTLE_MS));
    }
    if (!irq_low) {
        imu_recover(&s_imu);
        reset_shake_det();
        imu_sampler_resume();
        return false;
    }

    gpio_config_t wake_io = {
        .pin_bit_mask = 1ULL << IMU_INT1_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&wake_io);

    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    err = esp_sleep_enable_ext0_wakeup(IMU_INT1_GPIO, 1);   /* IMU INT1 高电平唤醒 */
    if (err != ESP_OK) {
        imu_recover(&s_imu);
        imu_sampler_resume();
        return false;
    }
    /* BOOT 键兜底唤醒（ext1 低电平触发；GPIO0 在深睡时启用 RTC 上拉） */
    rtc_gpio_pullup_en(BOOT_BUTTON_PIN);
    rtc_gpio_pulldown_dis(BOOT_BUTTON_PIN);
    esp_err_t e1 = esp_sleep_enable_ext1_wakeup(1ULL << BOOT_BUTTON_PIN,
                                                ESP_EXT1_WAKEUP_ALL_LOW);
    (void)e1;

    /* 关屏并切断 LED_VDD，锁存 IO2=LOW / IO4=LOW，防止深睡时灯珠漏电或倒灌 */
    ws2812_clear();
    ws2812_show_raw();
    ws2812_wait_idle();
    vTaskDelay(pdMS_TO_TICKS(2));
    gpio_set_level(LED_POWER_EN_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(2));
    const int data_pins[] = WS2812_DATA_PINS;
    for (size_t i = 0; i < sizeof(data_pins) / sizeof(data_pins[0]); i++) {
        gpio_set_level((gpio_num_t)data_pins[i], 0);
        gpio_set_direction((gpio_num_t)data_pins[i], GPIO_MODE_OUTPUT);
    }
    gpio_hold_en(LED_POWER_EN_PIN);
    for (size_t i = 0; i < sizeof(data_pins) / sizeof(data_pins[0]); i++) {
        gpio_hold_en((gpio_num_t)data_pins[i]);
    }
    gpio_deep_sleep_hold_en();

    esp_deep_sleep_start();
    return true;
}

/* ---------------- 高频 IMU 采样任务 + 敲击手势检测 ----------------
 * 采样任务独占 I2C：以 IMU_TAP_POLL_MS(2ms) 轮询 400/416Hz ODR 的 IMU，
 * 更新主循环快照（默认 100Hz 主循环每帧读取最新样本），同时逐样本喂给 tap_det。
 * 主循环不再直接读 I2C；进入深睡前暂停该任务并在失败时恢复。 */
static void tap_evt_queue_push(const tap_event_t *ev)
{
    portENTER_CRITICAL(&s_tap_q_mux);
    if (s_tap_q_count < TAP_EVT_QUEUE_LEN) {
        s_tap_q[s_tap_q_head] = *ev;
        s_tap_q_head = (s_tap_q_head + 1) % TAP_EVT_QUEUE_LEN;
        s_tap_q_count++;
    }
    portEXIT_CRITICAL(&s_tap_q_mux);
}

static bool tap_evt_queue_pop(tap_event_t *ev)
{
    bool ok = false;
    portENTER_CRITICAL(&s_tap_q_mux);
    if (s_tap_q_count > 0) {
        *ev = s_tap_q[s_tap_q_tail];
        s_tap_q_tail = (s_tap_q_tail + 1) % TAP_EVT_QUEUE_LEN;
        s_tap_q_count--;
        ok = true;
    }
    portEXIT_CRITICAL(&s_tap_q_mux);
    return ok;
}

static void imu_sampler_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    while (1) {
        if (s_imu_task_pause_req) {
            s_imu_task_paused = true;
            vTaskDelay(pdMS_TO_TICKS(2));
            last_wake = xTaskGetTickCount();   /* 恢复后重新对齐节拍 */
            continue;
        }
        s_imu_task_paused = false;

        imu_sample_t smp;
        esp_err_t err = imu_read(&s_imu, &smp);
        int64_t t_us = esp_timer_get_time();
        if (err == ESP_OK) {
            s_imu.error_count = 0;

            portENTER_CRITICAL(&s_imu_snap_mux);
            s_imu_snap = smp;
            s_imu_snap_us = t_us;
            s_imu_snap_valid = true;
            portEXIT_CRITICAL(&s_imu_snap_mux);

            /* 敲击检测按相对时间戳计算（避免长时间运行后 float 秒数精度下降） */
            int64_t rel_us = t_us - s_tap_epoch_us;
            if (rel_us < 0 || rel_us > 600000000LL) {
                tap_det_init(&s_tap);
                s_tap_epoch_us = t_us;
                rel_us = 0;
            }
            tap_event_t tev[2];
            int n = tap_det_update(&s_tap, (float)((double)rel_us * 1e-6),
                                   smp.accel_g, tev, 2);
            for (int i = 0; i < n; i++) {
                tap_evt_queue_push(&tev[i]);
            }
        } else {
            s_imu.error_count++;
            if (s_imu.error_count == 5 ||
                (s_imu.error_count > 5 && (s_imu.error_count % 50) == 0)) {
                (void)imu_recover(&s_imu);
            }
        }
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(IMU_TAP_POLL_MS));
    }
}

static void imu_sampler_pause(void)
{
    if (s_imu_sampler_task == NULL) return;
    s_imu_task_pause_req = true;
    for (int i = 0; i < 200 && !s_imu_task_paused; i++) {
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

static void imu_sampler_resume(void)
{
    s_imu_task_pause_req = false;
    s_imu_task_paused = false;
}

static void imu_sampler_start(void)
{
    tap_det_init(&s_tap);
    s_tap_epoch_us = esp_timer_get_time();
    s_imu_snap_valid = false;
    s_imu_task_pause_req = false;
    s_imu_task_paused = false;
    if (s_imu_sampler_task == NULL) {
        BaseType_t ok = xTaskCreatePinnedToCore(imu_sampler_task, "imu_tap", 4096,
                                                NULL, 4, &s_imu_sampler_task, 1);
        if (ok != pdPASS) {
            s_imu_sampler_task = NULL;
            return;
        }
    }
    /* 等第一帧快照就绪，主循环首帧即可拿到有效 IMU 数据 */
    for (int i = 0; i < 100 && !s_imu_snap_valid; i++) {
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

/* 主循环读取 IMU 快照（默认 100Hz）；超过 100ms 没更新视为读取失效 */
static bool read_imu(imu_sample_t *smp)
{
    int64_t now = esp_timer_get_time();
    bool ok = false;
    portENTER_CRITICAL(&s_imu_snap_mux);
    if (s_imu_snap_valid && (now - s_imu_snap_us) <= 100000LL) {
        *smp = s_imu_snap;
        ok = true;
    }
    portEXIT_CRITICAL(&s_imu_snap_mux);
    return ok;
}

void app_main(void)
{
    release_sleep_holds();   /* 深睡时锁存了 LED_EN/DIN 低电平，唤醒后先释放 */
    led_power_init();
    boot_button_init();
    ESP_ERROR_CHECK(ws2812_init());

    /* ws2812_init() 已同步发完清屏帧；这里再保证空闲后再初始化/擦写 NVS */
    ws2812_wait_idle();
    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err == ESP_ERR_NVS_NO_FREE_PAGES || nvs_err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_err);

    /* IMU 初始化（失败则每 0.5s 重试，同时红灯慢闪提示） */
    while (imu_init(&s_imu) != ESP_OK) {
        for (int k = 0; k < 2; k++) {
            for (int i = 0; i < LED_COUNT; i++) ws2812_set_capped(i, 255, 0, 0, 255);
            ws2812_show_raw();
            vTaskDelay(pdMS_TO_TICKS(250));
            ws2812_clear();
            ws2812_show_raw();
            vTaskDelay(pdMS_TO_TICKS(250));
        }
    }

    /* 读取用户设置并立即生效 */
    settings_load(&s_settings);
    ws2812_set_global_brightness(settings_brightness_to_u8(s_settings.brightness_pct));

    fluid_sim_init(&s_sim);
    if ((int)s_settings.particles != s_sim.num_particles) {
        fluid_sim_set_particles(&s_sim, (int)s_settings.particles);
    }
    fluid_render_init(&s_render);
    sync_fluid_render_options();
    memset(&s_att, 0, sizeof(s_att));
    memset(&s_cal, 0, sizeof(s_cal));
    reset_shake_det();
    memset(&s_menu, 0, sizeof(s_menu));
    menu_enter_root(&s_menu);
    s_last_main_sel = 0;
    countdown_init(&s_cd);
    stopwatch_init(&s_sw);
    anim_init(&s_anim);
    game_init(&s_game);
    slosh_reset(&s_slosh);

    s_has_calib = calib_load(&s_calib);
    if (s_has_calib) {
        enter_fluid_mode();
    } else {
        start_recalibration(true);
    }

    /* 启动高频 IMU 采样 + 敲击检测任务（内部等待首帧快照就绪） */
    imu_sampler_start();

    imu_sample_t last_smp;
    memset(&last_smp, 0, sizeof(last_smp));
    float sim_acc = 0.0f;
    float button_hold_s = 0.0f;
    int64_t next_frame_us = 0;   /* 主循环限帧的下一次目标时刻（无限制时为 0） */
    uint16_t sched_fps = 0;      /* 当前限帧排程对应的目标 FPS（切换档位时立即重排，不沿用旧档位等待） */
    bool sched_fps_valid = false;
    int64_t last_us = esp_timer_get_time();

    while (1) {
        int64_t now_us = esp_timer_get_time();
        int64_t delta_us = now_us - last_us;
        /* 用未限幅的真实帧间隔估算循环 FPS（敲五下显示用），限幅只用于仿真步进。
         * 上限放宽到 500 以适应“无限制”档位（WS2812 复位间隔本身限制最高约 290fps）。 */
        if (delta_us > 1000 && delta_us < 2000000) {
            float inst_fps = 1000000.0f / (float)delta_us;
            if (inst_fps > 500.0f) inst_fps = 500.0f;
            s_fluid_fps_ema += (inst_fps - s_fluid_fps_ema) * 0.08f;
        }
        float dt = (float)delta_us * 1e-6f;
        last_us = now_us;
        if (dt < 0.001f) dt = 0.001f;
        if (dt > 0.25f) dt = 0.25f;   /* 覆盖 5FPS（200ms 帧间隔），低 FPS 档位不慢放计时 */

        /* 1) 读取采样任务的最新 IMU 快照（失败沿用上次数据） */
        imu_sample_t smp;
        bool got_imu = read_imu(&smp);
        if (got_imu) {
            last_smp = smp;
        }
        const float *a = last_smp.accel_g;
        const float *g = last_smp.gyro_rps;

        /* 1b) 处理敲击检测事件：按当前模式分发连击动作 */
        tap_event_t tap_ev;
        while (tap_evt_queue_pop(&tap_ev)) {
            if (tap_ev.kind == TAP_EVT_IMPULSE) {
                /* 每一下被接受的有效敲击都把摇晃累计清零，避免 5 连击被误判成摇晃退出 */
                if (tap_ev.accepted) reset_shake_progress();
            } else if (tap_ev.kind == TAP_EVT_SEQUENCE) {
                if (s_app == APP_FLUID) {
                    handle_fluid_tap(tap_ev.count);
                } else if (s_app == APP_MENU && tap_ev.count == 2) {
                    menu_show_selected_name(&s_menu);
                } else if (s_app == APP_GAME && tap_ev.count == 2) {
                    game_show_selected_name(&s_game);
                }
            }
        }

        /* 3) 任意模式下用力摇晃达到力度累计 → 退出当前模式并打开主菜单
         * 关机动画播放期间忽略摇晃/长按，避免放下设备时把关机流程打断 */
        bool shutdown_animating = (s_app == APP_TRANS && s_trans_target == APP_SHUTDOWN);
        if (shake_det_update(&s_shake, dt, a, g) && !shutdown_animating) {
            open_main_menu(&sim_acc);
        }

        /* 4) BOOT 长按 2s 触发重校准（校准流程中不响应） */
        if (s_app != APP_CALIB && !shutdown_animating) {
            if (gpio_get_level(BOOT_BUTTON_PIN) == 0) {
                button_hold_s += dt;
                if (button_hold_s >= (BOOT_RECAL_HOLD_MS / 1000.0f)) {
                    button_hold_s = 0.0f;
                    start_recalibration(s_app == APP_FLUID);
                }
            } else {
                button_hold_s = 0.0f;
            }
        } else {
            button_hold_s = 0.0f;
        }

        /* 3b) 静止检测（自动关机）：加速度模长≈1g 且角速度≈0；交互/校准/过渡模式不累计；
         * 自动关机设为“无限”（auto_off_s==0）时清零静止计时、永不自动关机 */
        if (mode_blocks_auto_off(s_app) ||
            s_settings.auto_off_s == SETTINGS_AUTO_OFF_UNLIMITED) {
            s_idle_s = 0.0f;
        } else if (!got_imu) {
            s_idle_s = 0.0f;   /* IMU 读取异常时不自动关机，避免误睡 */
        } else {
            float an = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
            float wn = sqrtf(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
            bool still = (fabsf(an - 1.0f) <= AUTO_OFF_STILL_ACCEL_DEV_G) &&
                         (wn <= AUTO_OFF_STILL_GYRO_RPS);
            if (still) {
                s_idle_s += dt;
            } else {
                s_idle_s = 0.0f;
            }
        }

        /* 校准后的屏幕系 6 轴（未校准时用 -raw 近似，供菜单兜底使用） */
        float a_down[3], gyro_s[3];
        if (s_has_calib) {
            calib_apply(&s_calib, a, g, a_down, gyro_s);
        } else {
            a_down[0] = -a[0];
            a_down[1] = -a[1];
            a_down[2] = -a[2];
            gyro_s[0] = g[0];
            gyro_s[1] = g[1];
            gyro_s[2] = g[2];
        }

        /* 5) 按当前模式运行 */
        if (s_app == APP_TRANS) {
            /* 过渡期间继续更新姿态融合：否则退出模式/摇晃后 0.9s 内设备已转向正常持握姿态，
             * s_att 却停在摇晃瞬间的旧姿态，主菜单会把旧姿态记成中性俯仰基准并锁死交互。 */
            attitude_update(&s_att, dt, a_down, gyro_s);
            /* 退回主菜单的过渡动画期间同步预推进菜单手势：提前建立中性俯仰基准、消耗 0.35s 输入屏蔽、
             * 并吸收摇晃后的残余倾斜；全程处于 BLOCKED 不触发任何菜单动作，动画结束即可直接操作。 */
            if (s_trans_target == APP_MENU && !s_trans_boot_logo) {
                float g_pre[3];
                attitude_get_gravity_down(&s_att, g_pre);
                menu_prewarm_input(&s_menu, dt, g_pre);
            }
            /* 普通过渡：中心粒子扩散 → 全屏铺满 → 缩回露出目标画面；
             * 开机首次/关机：独立圆形遮罩圆弧扩大显示 logo → 整屏停留 1s → 圆弧缩回熄灭。
             * 过渡期间目标状态保持初始帧，动画结束立即切到目标并绘制首帧。 */
            s_trans_anim_t += dt;
            s_trans_t += dt;
            bool trans_done = s_trans_boot_logo
                ? (s_trans_t >= ui_fx_boot_total_s(MENU_ANIM_PAGE_S))
                : (s_trans_t >= MENU_ANIM_PAGE_S);
            if (trans_done) {
                s_trans_boot_logo = false;
                s_idle_s = 0.0f;
                if (s_trans_target == APP_SHUTDOWN) {
                    /* 关机确认/自动关机：完整播完圆弧 logo 动画（扩大→停留 1s→缩回熄灭）后再进入深睡 */
                    s_app = APP_SHUTDOWN;
                    draw_mode_frame(APP_SHUTDOWN);
                    ws2812_show_raw();
                    if (!power_enter_deep_sleep()) {
                        /* 进入深睡失败：恢复关机前画面，继续正常运行 */
                        s_app = s_trans_from;
                        s_idle_s = 0.0f;
                        draw_mode_frame(s_app);
                        ws2812_show_raw();
                    }
                } else {
                    s_app = s_trans_target;
                    draw_mode_frame(s_app);
                    ws2812_show_raw();
                }
            } else {
                draw_transition_frame(s_trans_t / MENU_ANIM_PAGE_S);
                ws2812_show_raw();
            }
        } else if (s_app == APP_CALIB) {
            bool done = calib_update(&s_cal, dt, a, g);
            if (done) {
                s_calib = s_cal.result;
                s_has_calib = true;
                sim_acc = 0.0f;
                if (s_calib_return_fluid) {
                    enter_fluid_mode();   /* 内部已 reset_fluid_mode_state()，不重复初始化 */
                } else {
                    reset_fluid_mode_state();
                    menu_enter_root_at(&s_menu, s_last_main_sel);
                    begin_mode_transition(APP_MENU);
                }
            }
        } else if (s_app == APP_FLUID) {
            /* 校准 + 6 轴姿态融合 */
            attitude_update(&s_att, dt, a_down, gyro_s);

            float g_down[3];
            attitude_get_gravity_down(&s_att, g_down);

            /* 重力 + 任意方向甩动惯性（线性加速度）；平面旋转由陀螺仪 Z 轴驱动 */
            float gx = 0.0f, gy = 0.0f;
            slosh_effective_accel(&s_slosh, dt, a_down, g_down, &gx, &gy);
            float wz = gyro_s[2];
            if (wz > ROTATION_MAX_OMEGA) wz = ROTATION_MAX_OMEGA;
            if (wz < -ROTATION_MAX_OMEGA) wz = -ROTATION_MAX_OMEGA;

            /* 真实时间固定步长推进（SIM_DT=14ms）。默认 100Hz 下每帧只需 1~2 步；
             * 低 FPS 档位（5/24/30）时按目标帧周期自动放宽单帧最大步数，保证真实时间流速不慢放；
             * 上限 20 步（覆盖 5FPS 每帧约 14~15 步及抖动余量）：偶发卡顿宁可丢掉多余累计时间也不连补过多步，避免补帧雪崩。 */
            int sim_max_steps = SIM_MAX_STEPS_PER_LOOP;
            uint16_t target_fps = settings_fps_value((int)s_settings.fps_idx);
            if (target_fps > 0) {
                int need = (int)((1.0f / (float)target_fps) / SIM_DT) + 2;
                if (need > sim_max_steps) sim_max_steps = need;
            }
            if (sim_max_steps > 20) sim_max_steps = 20;
            sim_acc += dt;
            if (sim_acc > SIM_DT * (float)sim_max_steps) {
                sim_acc = SIM_DT * (float)sim_max_steps;
            }
            int steps = 0;
            while (sim_acc >= SIM_DT && steps < sim_max_steps) {
                fluid_sim_step(&s_sim, gx, gy, wz, 0.0f);
                sim_acc -= SIM_DT;
                steps++;
            }

            s_render.style = s_settings.fluid_style;
            s_render.fps_show = s_fluid_show_fps ? 1u : 0u;
            s_render.fps_value = fluid_fps_display_value();
            fluid_render_frame(&s_sim, &s_render);
            ws2812_show_raw();
        } else if (s_app == APP_COUNTDOWN) {
            /* 倒计时：从上到下逐颗熄灭，当前颗黄灯呼吸，熄灭瞬间仅该颗渐亮闪红爆炸，
             * 最后一颗同样爆炸后全灭停顿、全盘快闪红灯；摇晃打开主菜单并取消倒计时 */
            uint32_t cevt = countdown_update(&s_cd, dt);
            (void)cevt;
            countdown_draw(&s_cd);
            ws2812_show_raw();
        } else if (s_app == APP_STOPWATCH) {
            /* 秒表：左倾归零 / 右倾开始暂停；退出统一用全局力度摇晃；5 秒无交互隐藏交互条并禁用手势 */
            attitude_update(&s_att, dt, a_down, gyro_s);
            float g_down[3];
            attitude_get_gravity_down(&s_att, g_down);
            (void)stopwatch_update_ex(&s_sw, dt, g_down, a);
            stopwatch_draw(&s_sw);
            ws2812_show_raw();
        } else if (s_app == APP_SHOWCASE) {
            /* 展示模式：左右倾斜切旧 ws2812-test 演示灯效，不画交互指示器 */
            attitude_update(&s_att, dt, a_down, gyro_s);
            float g_down[3];
            attitude_get_gravity_down(&s_att, g_down);
            uint32_t sevt = showcase_update(&s_show, dt, g_down);
            (void)sevt;
            showcase_draw(&s_show);
            ws2812_show_raw();
        } else if (s_app == APP_FLAME) {
            /* 火焰模拟：底部燃料 + 向上热对流 + 高度冷却 */
            flame_update(&s_flame, dt);
            flame_draw(&s_flame);
            ws2812_show_raw();
        } else if (s_app == APP_ANIM) {
            /* 动画模式：左右倾斜切动画（基础 9 个 + 纯色像素画 41 个，共 50 个） */
            attitude_update(&s_att, dt, a_down, gyro_s);
            float g_down[3];
            attitude_get_gravity_down(&s_att, g_down);
            uint32_t aevt = anim_update(&s_anim, dt, g_down);
            (void)aevt;
            anim_draw(&s_anim);
            ws2812_show_raw();
        } else if (s_app == APP_GAME) {
            /* 游戏模式：选择页左右切游戏/前推开始；贪吃蛇四向倾斜控制，打砖块左右倾斜 */
            attitude_update(&s_att, dt, a_down, gyro_s);
            float g_down[3];
            attitude_get_gravity_down(&s_att, g_down);
            uint32_t gevt = game_update(&s_game, dt, g_down);
            (void)gevt;
            game_draw(&s_game);
            ws2812_show_raw();
        } else { /* APP_MENU */
            attitude_update(&s_att, dt, a_down, gyro_s);
            float g_down[3];
            attitude_get_gravity_down(&s_att, g_down);

            uint32_t evt = menu_update(&s_menu, dt, g_down, &s_settings);
            if (s_menu.page == MENU_PAGE_MAIN) {
                s_last_main_sel = s_menu.sel;   /* 记住当前主菜单项，退出模式时回到这里 */
            }

            if (evt & MENU_EVT_PARTICLES_CHANGED) {
                fluid_sim_set_particles(&s_sim, (int)s_settings.particles);
                fluid_render_init(&s_render);
                sync_fluid_render_options();
            }
            if (evt & MENU_EVT_BRIGHTNESS_CHANGED) {
                ws2812_set_global_brightness(settings_brightness_to_u8(s_settings.brightness_pct));
            }
            if (evt & MENU_EVT_FLUID_COLOR_CHANGED) {
                /* 流体颜色无级调节：立即更新渲染色相预览（进入流体时同样使用该颜色） */
                s_render.color_idx = s_settings.color_idx % FLUID_COLOR_COUNT;
            }
            if (evt & MENU_EVT_SENS_CHANGED) {
                /* 摇晃灵敏度立即生效（力度阈值 + 清零旧的半截摇晃累计）；开机灵敏度在下次关机进入深睡时按新值写入 IMU */
                shake_det_set_level(&s_shake, (int)s_settings.shake_sens);
                s_idle_s = 0.0f;
            }
            /* 连续调节会每 120ms 触发一次变化，这里防抖 400ms 再写 NVS，
             * 避免连续调节时频繁擦写 flash；离开菜单(进入流体/重校准/倒计时)前立即落盘 */
            if (evt & (MENU_EVT_PARTICLES_CHANGED | MENU_EVT_BRIGHTNESS_CHANGED |
                       MENU_EVT_COUNTDOWN_CHANGED | MENU_EVT_AUTO_OFF_CHANGED |
                       MENU_EVT_FPS_CHANGED |
                       MENU_EVT_SENS_CHANGED | MENU_EVT_FLUID_COLOR_CHANGED)) {
                s_cfg_dirty = true;
                s_cfg_dirty_us = now_us;
                s_idle_s = 0.0f;
            }
            if (s_cfg_dirty && ((now_us - s_cfg_dirty_us) >= 400000LL ||
                (evt & (MENU_EVT_ENTER_FLUID | MENU_EVT_RECALIBRATE |
                        MENU_EVT_START_COUNTDOWN | MENU_EVT_START_STOPWATCH |
                        MENU_EVT_ENTER_SHOWCASE | MENU_EVT_ENTER_FLAME |
                        MENU_EVT_ENTER_ANIM | MENU_EVT_ENTER_GAME |
                        MENU_EVT_SHUTDOWN)))) {
                ws2812_wait_idle();   /* 先结束当前 RMT 发送，再做 Flash 写 */
                settings_save(&s_settings);
                s_cfg_dirty = false;
            }

            if (evt & MENU_EVT_RECALIBRATE) {
                start_recalibration(false);
            } else if (evt & MENU_EVT_ENTER_FLUID) {
                enter_fluid_or_calibrate(&sim_acc);
            } else if (evt & MENU_EVT_START_COUNTDOWN) {
                enter_countdown_mode();
            } else if (evt & MENU_EVT_ENTER_SHOWCASE) {
                enter_showcase_mode();
            } else if (evt & MENU_EVT_ENTER_FLAME) {
                enter_flame_mode();
            } else if (evt & MENU_EVT_ENTER_ANIM) {
                enter_anim_mode();
            } else if (evt & MENU_EVT_ENTER_GAME) {
                enter_game_mode();
            } else if (evt & MENU_EVT_START_STOPWATCH) {
                enter_stopwatch_mode();
            } else if (evt & MENU_EVT_SHUTDOWN) {
                /* 关机复用与开机相同的圆弧 logo 动画，播完缩回熄灭后再关屏进入深睡 */
                begin_mode_transition(APP_SHUTDOWN);
            } else {
                menu_draw(&s_menu, &s_settings);
                ws2812_show_raw();
            }
        }

        /* 5c) 设置防抖落盘：流体模式敲击改颜色/样式后也复用同一套 400ms 防抖，
         * 避免在主循环里同步写 Flash 造成掉帧 */
        if (s_cfg_dirty && (now_us - s_cfg_dirty_us) >= 400000LL) {
            ws2812_wait_idle();
            settings_save(&s_settings);
            s_cfg_dirty = false;
        }

        /* 5b) 静止超时自动关机（交互/校准/过渡/关机过渡中不自动关机；无限档 auto_off_s==0 不触发）
         * 自动关机同样先播放页面切换动画，动画结束后再进入深睡 */
        if (!mode_blocks_auto_off(s_app) &&
            s_settings.auto_off_s != SETTINGS_AUTO_OFF_UNLIMITED &&
            s_idle_s >= (float)s_settings.auto_off_s) {
            begin_mode_transition(APP_SHUTDOWN);
        }

        /* 7) 主循环限帧：按设置里的 FPS 档位动态控制节拍（0=无限制）；
         * 用微秒绝对时刻 + 短忙等补偿 FreeRTOS 1ms tick 粒度，避免 120/144/185 被 10ms 旧节拍锁死。
         * 无限制时不做任何等待（实际最高帧率由计算耗时与 WS2812 帧间隔/复位保护决定）。 */
        uint16_t target_fps = settings_fps_value((int)s_settings.fps_idx);
        if (!sched_fps_valid || target_fps != sched_fps) {
            /* 帧率档位刚切换：丢弃旧档位的下一个目标时刻，新节拍立即生效 */
            next_frame_us = 0;
            sched_fps = target_fps;
            sched_fps_valid = true;
        }
        if (target_fps > 0) {
            int64_t period_us = 1000000LL / (int64_t)target_fps;
            int64_t now_sched = esp_timer_get_time();
            if (next_frame_us == 0 || next_frame_us < now_sched - period_us) {
                next_frame_us = now_sched;   /* 首帧或已严重落后：重新对齐，不连续补帧 */
            }
            next_frame_us += period_us;
            for (;;) {
                int64_t remain = next_frame_us - esp_timer_get_time();
                if (remain <= 0) break;
                if (remain > 1200) {
                    uint32_t sleep_ms = (uint32_t)((remain - 800) / 1000);
                    if (sleep_ms > 0) {
                        vTaskDelay(pdMS_TO_TICKS(sleep_ms));
                    } else {
                        /* 余量不足 1.8ms：至少让出 1 个 tick，避免高 FPS 档位靠忙等硬耗 CPU */
                        vTaskDelay(1);
                    }
                } else {
                    esp_rom_delay_us((uint32_t)(remain > 100 ? 100 : remain));
                }
            }
        } else {
            next_frame_us = 0;
        }
    }
}