#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "led_map.h"

/* 菜单中文点阵字模（11x11，每个汉字与 LED 圆盘 1:1 对齐）。
 * 汉字取自开源方舟像素字体 Ark Pixel Font 12px（SIL OFL 1.1）的 11x11 点阵，
 * “摇”“帧”“率”由系统黑体补绘；仅嵌入菜单与游戏名称滚动显示所需 55 个字形，不携带完整字库。
 * 绘制时由 led_map 自动裁掉圆形外的四角，未映射的灯不会点亮。 */

#define UI_TEXT_GLYPH_W      LED_GRID
#define UI_TEXT_GLYPH_H      LED_GRID
#define UI_TEXT_GLYPH_GAP    2

/* 统计 UTF-8 字符串中的字符数（支持 1~4 字节序列，遇到 NUL 停止） */
int ui_text_char_count(const char *utf8);

/* 整段中文名水平滚动所需像素宽度：n*11 + (n-1)*2 */
int ui_text_width_px(const char *utf8);

/* 取第 index 个字符的 11 行点阵；rows[y] 的 bit(10-x) 对应列 x。
 * 字形缺失时把 rows 清零并返回 false。 */
bool ui_text_glyph_rows(const char *utf8, int index, uint16_t rows[UI_TEXT_GLYPH_H]);
