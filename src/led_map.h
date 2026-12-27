#pragma once
/* 本文件由 tools/gen_led_map.py 自动生成，请勿手改 */
#include <stdint.h>

#define LED_COUNT 97   /* 灯珠总数：97 颗 XL-1010RGBC-2812B */
#define LED_GRID  11    /* 逻辑网格 11 x 11，圆心 (5,5)，r^2 = 29 */

typedef struct {
    float   dx, dy;   /* 相对圆心 (5,5) 的坐标，单位=灯珠间距 */
    float   r;        /* 到圆心距离，0 .. 5.385 */
    float   theta;    /* 极角归一化到 [0,1)，atan2(dy,dx) 映射 */
    uint8_t ring;     /* 所在同心环序号 0..5（四舍五入） */
} led_geo_t;

/* [y][x] -> 灯链索引 0..96，-1 表示该位置无灯 */
extern const int8_t  led_map[LED_GRID][LED_GRID];
/* [链索引] -> {x, y} 逻辑网格坐标 */
extern const uint8_t led_xy[LED_COUNT][2];
/* [链索引] -> 几何数据（供圆盘径向/角度特效使用） */
extern const led_geo_t led_geo[LED_COUNT];
