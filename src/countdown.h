#pragma once
#include <stdbool.h>
#include <stdint.h>

/* 倒计时模块（97 灯圆盘）
 *
 * 视觉：
 *   - 运行中：全盘 97 颗点亮（标准青），按“从上到下、同行从左到右”的顺序
 *     一颗一颗熄灭；当前正在计时的那颗固定为标准黄并呼吸闪烁。
 *   - 熄灭瞬间：只有该颗灯单独播放“闪红爆炸”——先约 45ms 从 0 平滑渐亮到峰值
 *     （不突亮），再约 200ms 衰减到 0，不波及任何相邻灯。
 *   - 全部熄灭后：最后一颗也按同样单颗爆炸消失，再保持短暂全黑
 *     （CD_FINISH_DARK_S），随后全盘红色告警以余弦渐变呼吸闪烁（CD_FINISH_BLINK_HZ），
 *     一直持续到用户用力摇晃退出（回主菜单）。
 * 设置交互（时/分/秒）与图标绘制在 menu 模块中完成。 */

typedef enum {
    COUNTDOWN_IDLE = 0,
    COUNTDOWN_RUNNING,
    COUNTDOWN_FINISHED,
} countdown_state_t;

typedef struct {
    countdown_state_t state;
    float total_s;       /* 本次倒计时总秒数 */
    float remaining_s;   /* 剩余秒数 */
    float anim_t;        /* 运行动画时钟（当前黄灯呼吸） */
    float finish_t;      /* 结束全黑/单颗爆炸/闪红灯动画时钟 */
} countdown_ctx_t;

#define CD_EVT_NONE        0u
#define CD_EVT_FINISHED    (1u << 0)   /* 刚到达 0：进入单颗收尾爆炸 + 全灭 + 快闪红灯告警 */

/* 初始化上下文并预计算逐颗熄灭顺序（从上到下，同行从左到右） */
void countdown_init(countdown_ctx_t *c);

/* 启动倒计时；总时长为 0 时拒绝启动并返回 false */
bool countdown_start(countdown_ctx_t *c, int hours, int minutes, int seconds);

/* 取消/清空当前倒计时 */
void countdown_cancel(countdown_ctx_t *c);

/* 每帧推进倒计时；返回 CD_EVT_* 位掩码 */
uint32_t countdown_update(countdown_ctx_t *c, float dt);

/* 将当前倒计时画面写入 WS2812 帧缓冲（调用后需 ws2812_show_raw） */
void countdown_draw(const countdown_ctx_t *c);