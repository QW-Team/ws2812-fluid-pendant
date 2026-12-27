#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <math.h>

/* 粒子过渡公共参数与像素函数（菜单跨页 + 任意模式进入动画共用）
 *
 * 动画时间轴（p = 0..1）：
 *   0 .. UI_FX_FULL_START          从中心向外扩散粒子；
 *   UI_FX_FULL_START .. UI_FX_FULL_END  直接全屏铺满（整屏所有有效灯都亮）；
 *   UI_FX_FULL_END .. 1            从边缘向中心缩回，露出目标画面。
 * 背景由调用方决定：保留当前原页面到全屏铺满前，铺满后切到目标画面，缩回时逐步露出目标画面。
 *
 * 所有被粒子覆盖的灯颜色与亮度完全一致（标准青、全亮），不做涟漪、拖尾或闪烁。 */

#define UI_FX_FULL_START  0.42f
#define UI_FX_FULL_END    0.58f

/* 开机首次/关机过渡专用：不走随机粒子，而是用干净的圆形遮罩从中心向外扩大揭示开机 logo，
 * 整屏铺满保持 UI_FX_BOOT_HOLD_S 秒后，圆形半径再缩回中心，圆外逐颗熄灭。
 * 圆内是填充的深海军蓝背景 + 深绿开机 logo（logo 属于圆形遮罩的一部分，圆外不显示 logo）；
 * 展开/缩回速度沿用原 0.90s 过渡的 0.42 段（各 base_s*0.42 秒）。 */
#define UI_FX_BOOT_HOLD_S     1.00f
#define UI_FX_BOOT_RADIUS_MAX 5.5f   /* 覆盖 11x11 圆盘全部有效灯珠（最远灯珠半径约 5.385） */

/* 开机/关机圆弧圆内背景色：深海军蓝 (0,0,96)，与深绿 logo (0,128,0) 拉开色相和明度，
 * 不含红通道；蓝色单通道在 WS2812 上限内（单通道上限 229），不会被截偏色 */
#define UI_FX_BOOT_BG_R       0
#define UI_FX_BOOT_BG_G       0
#define UI_FX_BOOT_BG_B       96
#define UI_FX_BOOT_BG_BR      255

static inline float ui_fx_boot_hold_start_s(float base_s)
{
    return base_s * UI_FX_FULL_START;
}

static inline float ui_fx_boot_hold_end_s(float base_s)
{
    return ui_fx_boot_hold_start_s(base_s) + UI_FX_BOOT_HOLD_S;
}

static inline float ui_fx_boot_total_s(float base_s)
{
    return ui_fx_boot_hold_end_s(base_s) + base_s * (1.0f - UI_FX_FULL_END);
}

/* 过渡是否走开机/关机圆弧 logo 动画：开机首次待播，或目标为关机 */
static inline bool ui_fx_uses_boot_arc(bool boot_pending, bool target_shutdown)
{
    return boot_pending || target_shutdown;
}

static inline bool ui_fx_boot_hold_active(float base_s, float t)
{
    return t >= ui_fx_boot_hold_start_s(base_s) && t < ui_fx_boot_hold_end_s(base_s);
}

/* 开机圆形遮罩当前半径比例（0..1，1=整屏铺满）：
 *   扩散段 0→1；铺满停留段固定 1；缩回段 1→0；t=0 与动画结束均为 0（全部熄灭）。 */
static inline float ui_fx_boot_reveal(float base_s, float t)
{
    if (base_s <= 0.0f) return 0.0f;
    float hold_start = ui_fx_boot_hold_start_s(base_s);
    float hold_end = ui_fx_boot_hold_end_s(base_s);
    float total = ui_fx_boot_total_s(base_s);
    if (t <= 0.0f || t >= total) return 0.0f;
    if (t < hold_start) {
        float u = t / hold_start;
        return u > 1.0f ? 1.0f : u;
    }
    if (t < hold_end) return 1.0f;
    float u = 1.0f - (t - hold_end) / (total - hold_end);
    return u < 0.0f ? 0.0f : u;
}

/* 格点 (x,y) 当前是否落在开机圆形遮罩内（圆内亮、圆外灭）。
 * 圆心固定在 LED 圆盘中心 (5,5)，边界是干净的圆弧，不带随机散列抖动。 */
static inline bool ui_fx_boot_lit(int x, int y, float base_s, float t)
{
    float u = ui_fx_boot_reveal(base_s, t);
    if (u <= 0.0f) return false;
    float dx = (float)x - 5.0f;
    float dy = (float)y - 5.0f;
    float r = u * UI_FX_BOOT_RADIUS_MAX;
    return dx * dx + dy * dy <= r * r + 1e-4f;
}

/* 粒子统一颜色（标准青，双色不超过 153 上限）与统一亮度 */
#define UI_FX_COLOR_R     0
#define UI_FX_COLOR_G     153
#define UI_FX_COLOR_B     153
#define UI_FX_COLOR_BR    255

static inline float ui_fx_hash01(int x, int y)
{
    uint32_t h = (uint32_t)(x * 73856093) ^ (uint32_t)(y * 19349663);
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return (float)(h & 255u) / 255.0f;
}

/* 每颗灯从中心向外被粒子波前点亮的阈值（0.05..0.95）
 * 中心小、边缘大；叠加少量散列抖动让粒子显得不规则。 */
static inline float ui_fx_threshold(int x, int y)
{
    float dx = (float)x - 5.0f;
    float dy = (float)y - 5.0f;
    float r = sqrtf(dx * dx + dy * dy) / 7.0710678f;
    if (r > 1.0f) r = 1.0f;
    return 0.05f + 0.70f * r + 0.20f * ui_fx_hash01(x, y);
}

/* 当前时刻该格是否被粒子覆盖；覆盖时 br_out 恒为 UI_FX_COLOR_BR（255）。
 * anim_t 保留接口但不参与亮度/颜色变化，保证展开与缩回期间所有粒子完全相同。
 * 无粒子时返回 false，调用方保留背景内容。 */
static inline bool ui_fx_particle(int x, int y, float p, float anim_t, uint8_t *br_out)
{
    (void)anim_t;
    if (p <= 0.0f || p >= 1.0f) return false;

    /* 全屏铺满阶段：整屏所有有效灯统一点亮，无闪烁。 */
    if (p >= UI_FX_FULL_START && p < UI_FX_FULL_END) {
        *br_out = UI_FX_COLOR_BR;
        return true;
    }

    /* 波前位置：扩张 0→1；缩回 1→0。 */
    float u;
    if (p < UI_FX_FULL_START) {
        u = p / UI_FX_FULL_START;
    } else {
        u = 1.0f - (p - UI_FX_FULL_END) / (1.0f - UI_FX_FULL_END);
    }
    if (u <= 0.0f) return false;

    float thr = ui_fx_threshold(x, y);
    if (thr > u + 1e-4f) return false;

    *br_out = UI_FX_COLOR_BR;
    return true;
}