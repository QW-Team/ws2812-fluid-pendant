#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "ui_nav.h"

/* 展示模式（97 灯圆盘）
 *
 * 把原 ws2812-test 固件的全部 13 个演示灯效搬进来：
 *   0 指针时钟 / 1 彩虹旋转 / 2 雷达扫描 / 3 中心涟漪 / 4 熔岩火焰 /
 *   5 等离子 / 6 呼吸灯 / 7 螺旋星云 / 8 双彗星 / 9 星空闪烁 /
 *   10 烟花爆炸 / 11 逐颗自检 / 12 色轮
 *
 * 交互（平拿设备）：
 *   - 左右倾斜滑动：切换上一个/下一个灯效（回中后解锁，一次倾斜只切一次）
 *   - 屏幕只显示灯效本身，不绘制菜单/秒表那种顶部圆点、左右圆点或圆弧指示器
 *   - 任意方向用力摇晃（力度加权）：退出回主菜单（主循环统一处理） */

#define SHOWCASE_EFFECT_COUNT 13

typedef struct {
    int   effect;          /* 当前灯效索引 0..SHOWCASE_EFFECT_COUNT-1 */
    float t;               /* 当前灯效已播放时间（切灯效归零） */
    ui_nav_t nav;          /* 统一手势交互系统（仅左右切换，无前推确认） */
} showcase_ctx_t;

#define SHOW_EVT_NONE     0u
#define SHOW_EVT_CHANGED  (1u << 0)   /* 左右倾斜切换了灯效 */

/* 初始化/复位展示模式（从第 0 个灯效开始） */
void showcase_init(showcase_ctx_t *s);

/* 每帧推进：dt 秒；g_down 为屏幕系重力向下单位向量（来自姿态融合） */
uint32_t showcase_update(showcase_ctx_t *s, float dt, const float g_down[3]);

/* 绘制当前灯效到 WS2812 帧缓冲（调用后需 ws2812_show_raw） */
void showcase_draw(const showcase_ctx_t *s);

/* 当前灯效名称（用于日志/帮助） */
