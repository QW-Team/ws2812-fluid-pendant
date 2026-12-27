#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "ui_nav.h"

/* 秒表模式（97 灯圆盘）
 *
 * 显示：
 *   - 中央 3x5 数字显示 1~60 秒（归零时显示 0），两位数字居中在 7x7 安全区；
 *   - 每满 1 分钟，在数字区外的边框从最下方左侧开始点亮 1 颗分钟点，
 *     依次沿外圈向上/环绕生长；满 62 颗后从最下方左侧重新开始叠加下一圈颜色：
 *     第 1 圈标准青 → 第 2 圈标准红 → 第 3 圈标准黄 → 循环。
 * 手势（平拿且交互条显示时）：
 *   - 向左倾斜：归零（同时停止）
 *   - 向右倾斜：开始 / 暂停（切换，回中后才能再次触发）
 *   - 任意方向用力摇晃（力度加权）：退出回主菜单（全局统一摇晃退出，不再使用前推退出）
 * 交互指示：水平回正时只显示中上圆点；左右倾斜超过死区后圆弧才从顶部向对应侧延伸，
 *   到达端点触发动作时整条圆弧变黄脉冲。
 * 自动隐藏：5 秒无交互后隐藏交互条并禁用全部手势（倾斜不响应）；
 *   轻轻摇晃设备唤醒并重新显示交互条，回中后恢复手势。用力摇晃仍是全局退出。
 * 状态颜色：运行数字黄亮；暂停数字黄呼吸；归零显示青色 0；分钟点按圈数分色。
 * 秒表运行/暂停/归零期间都不自动关机。 */

typedef struct {
    bool running;
    float elapsed_s;
    float anim_t;
    ui_nav_t nav;          /* 统一手势交互系统：秒表只用左右倾角，无前推确认 */

    /* 交互条自动隐藏 / 轻摇唤醒 */
    bool  bar_visible;     /* 交互条是否显示且允许手势 */
    float bar_idle_t;      /* 距离上次交互的时间，满 SW_BAR_HIDE_S 隐藏 */
    float idle_ref_x;      /* 上次有效活动时的倾斜参考点（判断是否有新的倾斜动作） */
    float idle_ref_y;      /* 不用当前绝对倾角，避免设备放歪时交互条永远不隐藏 */
    bool  wake_rearm;      /* 轻摇唤醒后等待 ui_nav 回中解锁 */
    float grav_lp[3];      /* 慢速重力/零偏估计（用于分离轻摇线性加速度） */
    bool  grav_primed;     /* 原始加速度首帧初始化 */
    uint8_t wake_hits;     /* 轻摇命中计数 */
    float wake_gap_t;      /* 距上次轻摇命中的间隔 */
} stopwatch_ctx_t;

#define SW_EVT_NONE      0u
#define SW_EVT_TOGGLED   (1u << 0)   /* 右倾：开始/暂停状态切换 */
#define SW_EVT_RESET     (1u << 1)   /* 左倾：归零并停止 */

/* 初始化/复位秒表（归零、停止、清手势状态） */
void stopwatch_init(stopwatch_ctx_t *s);

/* 每帧推进：dt 秒；g_down 为屏幕系重力向下单位向量（来自姿态融合）。
 * 兼容旧接口：不传原始加速度，不启用轻摇唤醒检测。 */
uint32_t stopwatch_update(stopwatch_ctx_t *s, float dt, const float g_down[3]);

/* 带原始加速度的完整推进（固件主循环使用）：额外检测交互条隐藏时的轻摇唤醒。
 * accel_g 为校准到 g 单位的原始三轴加速度；可传 NULL 等价于旧接口。 */
uint32_t stopwatch_update_ex(stopwatch_ctx_t *s, float dt, const float g_down[3],
                             const float accel_g[3]);

/* 绘制到 WS2812 帧缓冲（调用后需 ws2812_show_raw） */
void stopwatch_draw(const stopwatch_ctx_t *s);