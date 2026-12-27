#pragma once
#include <stdint.h>

/* 纯色像素动画（多色像素画）数据与绘制：11×11 圆盘点阵、全部逐帧静态像素画。
 * 每格固定纯色（无亮度渐变/淡入淡出），每帧整格以 brightness=255 点亮，
 * 帧内越出圆形有效区的格子由 led_map 自动忽略。
 * 动画顺序（anim.c 中接在原 9 个基础动画之后，索引 9..ANIM_COUNT-1）：
 *   cat / dog / bird / fish / crab / butterfly / rabbit / frog / bee / penguin / octopus / whale / sun / storm / moon / snowman / flower / mushroom / rocket / ufo / robot / ghost / clock / hourglass / battery / gift / dice / cake / coffee / umbrella / crown / diamond / lightbulb / music / pacman / invader / tetris / pong / gamepad / xmas_tree / lantern */

#define ANIM_PIXEL_COUNT 41

uint8_t anim_pixel_count(void);
uint8_t anim_pixel_frame_count(int index);
uint16_t anim_pixel_frame_ms(int index);

/* 绘制第 index 个纯色像素动画在 t 秒时刻的帧（调用前 anim_draw 已清屏） */
void anim_pixel_draw(int index, float t);
