#pragma once
#include <stdint.h>

/* 模拟火焰模式（97 灯圆盘）—— 实时程序化烛焰
 *
 * 重构要点（2026-12-27）：
 *   - 不再使用固定圆锥轮廓/固定色带，改为随高度收放的泪滴形烛焰；
 *   - 底部锚定、中下部最宽、顶部收尖，边缘用平滑噪声实时扰动，形成火舌舔动；
 *   - 整体带惯性左右摇摆（阻尼弹簧驱动中心线弯曲），顶部叠加快速甩动；
 *   - 高度呼吸伸缩、宽度脉动、亮度闪烁叠加，内部明暗随上升热流变化；
 *   - 颜色按“热力”映射：中心/下部亮黄，向外、向上依次过渡为橙、红、暗红余烬；
 *   - 退出：主循环统一处理任意方向用力摇晃（力度加权）。 */

#define FLAME_GRID 11

typedef struct {
    float time;       /* 累计时间 */
    float step_acc;   /* 固定步长积分累加 */
    float sway;       /* 当前整体摆幅（格，带阻尼惯性） */
    float sway_v;     /* 摆幅速度 */
    float height;     /* 当前火焰高度（行，随呼吸伸缩） */
    float height_v;   /* 高度速度 */
    float pulse;      /* 宽度脉动系数 */
    float energy;     /* 整体亮度闪烁系数 */
} flame_ctx_t;

/* 初始化/复位火焰（直接生成首帧稳定烛焰） */
void flame_init(flame_ctx_t *s);

/* 每帧推进火焰模拟：dt 秒，内部按固定步长积分 */
void flame_update(flame_ctx_t *s, float dt);

/* 把当前火焰渲染到 WS2812 帧缓冲（调用后需 ws2812_show_raw） */
void flame_draw(const flame_ctx_t *s);