#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "led_map.h"

/* 开机图标（用户 2026-12-27 导出 icon_boot.txt）：作为开机圆弧动画里的内容——
 * 圆形遮罩从中心扩大时逐步揭示图标（圆内深海军蓝背景+深绿图标，圆外熄灭），整屏停留 1s
 * 后圆形半径缩回中心，图标随圆形边界一起熄灭；不叠加在圆外。
 * 字符 '.'=不点亮，'0'..'7' 对应下方 8 色板；当前图形使用色 2（深绿 0,128,0）。
 * 仅用于开机/关机圆弧动画，不占菜单图标槽位。 */
static const uint8_t BOOT_LOGO_PALETTE[8][3] = {
    {   0, 153, 153 }, /* 0 青 */
    { 153, 153,   0 }, /* 1 黄 */
    {   0, 128,   0 }, /* 2 深绿（开机 logo，保持绿色色相） */
    { 229,   0,   0 }, /* 3 红 */
    { 153,  85,   0 }, /* 4 橙 */
    { 255, 255, 255 }, /* 5 白 */
    {   0,  96, 229 }, /* 6 蓝 */
    { 255,   0, 153 }, /* 7 品红 */
};

static const char *BOOT_LOGO_ROWS[LED_GRID] = {
    "...........",
    "...........",
    "...........",
    ".222.2...2.",
    ".2.2.2.2.2.",
    ".2.2.2.2.2.",
    ".2.2.2.2.2.",
    ".2222.2.2..",
    "...........",
    "...........",
    "...........",
};

/* (x,y) 处是否为开机图标点亮像素；是则写入对应色板 RGB 并返回 true。 */
static inline bool boot_logo_pixel(int x, int y, uint8_t rgb[3])
{
    if (!rgb || x < 0 || y < 0 || x >= LED_GRID || y >= LED_GRID) return false;
    char c = BOOT_LOGO_ROWS[y][x];
    if (c < '0' || c > '7') return false;
    int k = (int)(c - '0');
    rgb[0] = BOOT_LOGO_PALETTE[k][0];
    rgb[1] = BOOT_LOGO_PALETTE[k][1];
    rgb[2] = BOOT_LOGO_PALETTE[k][2];
    return true;
}