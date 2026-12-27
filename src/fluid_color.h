#pragma once
#include <stdint.h>

/* 流体颜色：色相轮 0..255 连续调色（与设置里的流体颜色滑块一致）。
 * 0=红，约 85=绿，约 171=蓝，213=紫；默认 144 ≈ 海洋蓝 (0,96,153) 的色相。
 * 输出全饱和/全亮 RGB，驱动层 ws2812_set_capped() 会按 WS2812 上限等比限幅，
 * 保持色相不变。 */
#define FLUID_HUE_STEPS    256
#define FLUID_HUE_DEFAULT  144

static inline void fluid_hue_rgb(uint8_t hue, uint8_t out[3])
{
    /* 参考 PC 模拟器/编辑器色相环：把 0..255 等分成 6 段 */
    uint8_t region = (uint8_t)(hue / 43);
    if (region > 5) region = 5;
    uint8_t rem = (uint8_t)((uint8_t)(hue - (uint8_t)(region * 43)) * 6);
    uint8_t r = 0, g = 0, b = 0;
    switch (region) {
    case 0:  r = 255;          g = rem;          b = 0;            break;
    case 1:  r = (uint8_t)(255 - rem); g = 255;  b = 0;            break;
    case 2:  r = 0;            g = 255;          b = rem;          break;
    case 3:  r = 0;            g = (uint8_t)(255 - rem); b = 255;   break;
    case 4:  r = rem;          g = 0;            b = 255;          break;
    default: r = 255;          g = 0;            b = (uint8_t)(255 - rem); break;
    }
    out[0] = r;
    out[1] = g;
    out[2] = b;
}