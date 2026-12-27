#pragma once
#include <stdint.h>
#include "sand_sim.h"
#include "sim_config.h"
#include "fluid_color.h"

/* 流体仿真 → 97 颗 WS2812 灯阵渲染（逐粒子映射最近空闲可见灯 + 灯珠级 3 帧防抖 + 亮度上限） */

#define FLUID_COLOR_COUNT FLUID_HUE_STEPS   /* 0..255 连续色相（兼容旧宏名） */

typedef struct {
    uint8_t cell_on[DISPLAY_COLS * DISPLAY_ROWS];       /* 已确认的亮灭状态 */
    uint8_t cell_pending[DISPLAY_COLS * DISPLAY_ROWS];  /* 待确认的新状态 */
    uint8_t cell_streak[DISPLAY_COLS * DISPLAY_ROWS];   /* 连续一致帧数 */
    uint8_t color_idx;
    uint8_t brightness;   /* 0..255，默认 255 */

    /* 流体样式与渲染层滤波状态（不参与仿真手感） */
    uint8_t style;          /* FLUID_STYLE_DEFAULT/PRESSURE/FOAM，1..3 */
    uint8_t style_applied;  /* 上一帧实际应用的样式，切换时清平滑状态 */
    uint8_t cell_pressure[DISPLAY_COLS * DISPLAY_ROWS]; /* 样式2 平滑后相对亮度 0..255 */
    uint8_t cell_foam[DISPLAY_COLS * DISPLAY_ROWS];     /* 样式3 平滑后白沫强度 0..255 */
    float density[SIM_CELL_COUNT];                      /* 样式2/3 每帧临时密度场 */

    /* 敲五下开关：居中 FPS 叠加显示（不写入设置） */
    uint8_t fps_show;
    uint16_t fps_value;
} fluid_render_t;

void fluid_render_init(fluid_render_t *r);

/* 根据当前仿真帧写 WS2812 帧缓冲（调用后需 ws2812_show_raw 发送）
 * r->style 控制显示样式；r->fps_show/fps_value 控制居中 FPS 叠加（仅数字像素覆盖，不遮挡周围流体） */
void fluid_render_frame(const fluid_sim_t *s, fluid_render_t *r);

