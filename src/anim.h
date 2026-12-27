#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "ui_nav.h"
#include "anim_pixel.h"

/* 动画模式（97 灯圆盘）
 *
 * 基础动画（0..8）：
 *   0 爱心 / 1 代码雨 / 2 下雪 / 3 弹跳球 / 4 彩虹波浪 /
 *   5 烟花 / 6 星空 / 7 流星 / 8 涟漪
 * 纯色像素动画（9..ANIM_COUNT-1，逐帧多色像素画，详见 anim_pixel.c/.h，共 41 个）：
 *   9 小猫 / 10 小狗 / 11 小鸟 / 12 小鱼 / 13 螃蟹 / 14 蝴蝶 / 15 兔子 / 16 青蛙 /
 *   17 蜜蜂 / 18 企鹅 / 19 章鱼 / 20 鲸鱼 / 21 太阳 / 22 雷雨 / 23 月相 / 24 雪人 /
 *   25 花朵 / 26 蘑菇 / 27 火箭 / 28 飞碟 / 29 机器人 / 30 幽灵 / 31 时钟 /
 *   32 沙漏 / 33 电池 / 34 礼物 / 35 骰子 / 36 蛋糕 / 37 咖啡 / 38 雨伞 /
 *   39 皇冠 / 40 钻石 / 41 灯泡 / 42 音符 / 43 吃豆人 / 44 外星人 / 45 俄罗斯方块 /
 *   46 乒乓 / 47 游戏手柄 / 48 圣诞树 / 49 灯笼
 *
 * 交互（与展示模式保持一致）：
 *   - 平拿设备左右倾斜滑动：切换上一个/下一个动画（回中后解锁，一次倾斜只切一次）
 *   - 屏幕只显示动画本身，不绘制任何交互指示器
 *   - 任意方向用力摇晃（力度加权）：退出回主菜单（主循环统一处理） */

#define ANIM_BASE_COUNT 9
#define ANIM_COUNT (ANIM_BASE_COUNT + ANIM_PIXEL_COUNT)

typedef struct {
    int   index;           /* 当前动画索引 0..ANIM_COUNT-1 */
    float t;               /* 当前动画已播放时间（切换归零） */
    ui_nav_t nav;          /* 统一手势交互系统（仅左右切换，无前推确认） */
    uint8_t snow_height[11]; /* 下雪最终积雪厚度（每列 1..3 行，每次进入随机生成） */
} anim_ctx_t;

#define ANIM_EVT_NONE     0u
#define ANIM_EVT_CHANGED  (1u << 0)

/* 初始化/复位动画模式（从第 0 个动画开始） */
void anim_init(anim_ctx_t *s);

/* 每帧推进：dt 秒；g_down 为屏幕系重力向下单位向量 */
uint32_t anim_update(anim_ctx_t *s, float dt, const float g_down[3]);

/* 绘制当前动画到 WS2812 帧缓冲（调用后需 ws2812_show_raw） */
void anim_draw(const anim_ctx_t *s);