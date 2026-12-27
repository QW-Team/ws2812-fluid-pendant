#pragma once
#include <stdint.h>
#include "esp_err.h"

/* WS2812B-1010 驱动（ESP32 RMT TX + 字节编码器）
 * 正式固件：按灯链索引写 RGB → 原样 RGB→GRB 发送；亮度上限由上层统一套用。 */

esp_err_t ws2812_init(void);

/* 清空帧缓冲（全灭） */
void ws2812_clear(void);

/* 按灯链索引 0..LED_COUNT-1 设置颜色（0..255，原样输出） */
void ws2812_set(int idx, uint8_t r, uint8_t g, uint8_t b);

/* 读取帧缓冲中某颗灯当前颜色（用于过渡动画保留原页面画面） */
void ws2812_get(int idx, uint8_t *r, uint8_t *g, uint8_t *b);

/* 亮度上限规则（对齐 PC 模拟器 ws2812_apply_brightness_cap）：
 * 单色 ≤229，双色按最大通道等比缩放到 ≤153（保持色相），全白 ≤63，三色混合总和 ≤191 */
void ws2812_cap_rgb(uint8_t *r, uint8_t *g, uint8_t *b);

/* 套用亮度上限 + 全局亮度（0..255，255 为不缩放）后写入帧缓冲。
 * 本灯 brightness=0 或全局亮度=0 时强制输出全黑；低亮度下有效颜色
 * （通道≥63）保底 1 级，暗微光/淡出残值仍按截断归零，不会把熄灯抬成浅白。 */
void ws2812_set_capped(int idx, uint8_t r, uint8_t g, uint8_t b, uint8_t brightness);

/* 全局亮度（0..255）：对所有 set_capped 输出再乘一次，用于设置页的屏幕亮度 */
void ws2812_set_global_brightness(uint8_t brightness);

/* 把帧缓冲原样发到灯链（异步：RMT 后台输出，调用后立即返回） */
void ws2812_show_raw(void);

/* 等待 RMT 把上一帧发送完成（关机切 LED 电源前必须调用） */
void ws2812_wait_idle(void);