#pragma once
#include <stdbool.h>
#include <stdint.h>

/* ================= 统一手势交互系统 =================
 * 主菜单、游戏选择页、动画模式、展示模式、秒表模式全部调用本模块，
 * 不再各自实现一套倾斜算法/阈值/锁存/回中判定。
 *
 * 统一规则：
 *  - 以当前持握姿态为中性俯仰基准（连续稳定 MENU_BASE_SETTLE_S 才建立，
 *    直立/平拿/侧向开机都能在稳定后得到正确基准）；大幅负向换姿态自动重设。
 *  - 前推 = 相对中性基准的前倾（sin 俯仰差），阈值由 ui_nav_cfg_t 配置；
 *    菜单/游戏选择/动画/展示默认 60° 保持 0.65s；秒表关闭前推确认，只用左右倾斜。
 *  - 左右滑动 = g_down[0] 平滑后经过阈值；同方向只触发一次，回中解锁；
 *    直接甩到对侧阈值也立即触发反向一次。
 *  - 支持“等待回中”（进入模式/确认退出后）：等回中或稳定到新姿态再解锁。
 *  - 前推保持期间继续前推超过阈值不会取消；保持中回弹到 confirm_y_hold_min 以下才取消；
 *    确认后回摆到 confirm_rearm_y 以下才重新允许下一次前推确认（不必拉回接近中性）。
 *
 * 事件位（ui_nav_update 返回值）：
 *   UI_NAV_EVT_SWIPE_LEFT / RIGHT：本帧刚触发一次左/右滑动
 *   UI_NAV_EVT_CONFIRM：本次前推保持刚满，触发确认（锁存到回正释放）
 * 调用方读取 n->x / n->y 绘制圆弧与顶部圆点，读取 n->hold_active/hold_t 绘制进度环。
 * ===================================================== */

#define UI_NAV_EVT_NONE         0u
#define UI_NAV_EVT_SWIPE_LEFT   (1u << 0)
#define UI_NAV_EVT_SWIPE_RIGHT  (1u << 1)
#define UI_NAV_EVT_CONFIRM      (1u << 2)

/* 调用标志：按模式/状态临时屏蔽某类输入（仍持续更新基准与滤波） */
#define UI_NAV_FLAG_BLOCKED     (1u << 0)  /* 本期完全禁用输入（进入菜单屏蔽等），x/y 清零 */
#define UI_NAV_FLAG_NO_SWIPE    (1u << 1)  /* 禁用左右滑动（如秒表交互条隐藏时或指定锁定态） */
#define UI_NAV_FLAG_NO_CONFIRM  (1u << 2)  /* 禁用前推确认（动画/展示等无确认模式） */

typedef struct {
    /* 阈值配置；每类交互传同一份，保证算法一致、仅按用途调整阈值 */
    float swipe_threshold;       /* 左右触发阈值（平滑 g_down[0]） */
    float swipe_release;         /* 左右回中释放阈值 */
    float confirm_y_threshold;   /* 前推触发阈值（相对中性基准的 sin 俯仰差） */
    float confirm_y_hold_min;    /* 保持阶段允许的轻微回弹下限 */
    float confirm_y_release;     /* 等待回中判定用的前推释放阈值 */
    float confirm_rearm_y;       /* 已确认后回摆低于此值才重新允许下一次前推确认 */
    float confirm_x_block;       /* 左右偏超过此值不开始前推确认 */
    float confirm_x_cancel;      /* 保持中左右偏超过此值取消本次保持 */
    float confirm_hold_s;        /* 确认需保持时间；<=0 表示该模式无前推确认 */
    float smooth_tau;            /* 倾角滤波时间常数 */
} ui_nav_cfg_t;

/* 菜单 / 游戏选择 / 动画 / 展示：60° 前推、保持 0.65s、左右 33° 触发（见 sim_config.h） */
extern const ui_nav_cfg_t UI_NAV_CFG_DEFAULT;
/* 秒表：左右 30° 控制归零/开始暂停，关闭前推确认（见 sim_config.h） */
extern const ui_nav_cfg_t UI_NAV_CFG_STOPWATCH;

typedef struct {
    /* 平滑后的相对倾斜：x 左(-)/右(+)，y 前推 0..1 */
    float x;
    float y;

    /* 中性俯仰基准跟踪 */
    float pitch;                 /* 当前帧原始俯仰角（弧度） */
    float pitch_base;
    bool  pitch_base_set;
    float pitch_watch;
    float pitch_still_t;
    float pitch_settle_t;
    bool  pitch_watch_valid;
    bool  pose_ok;
    bool  filter_primed;

    /* 等待回中（进入模式/确认后/摇晃退出后） */
    bool  ignore_until_neutral;
    float pitch_confirm;
    bool  pitch_confirm_wait;

    /* 左右滑动锁存：0 未锁存，+1 右倾锁存，-1 左倾锁存（供连续滚动判断方向） */
    int8_t swipe_dir;

    /* 前推保持确认 */
    bool  hold_active;
    float hold_t;
    bool  confirm_latched;       /* 已确认，回正释放前不重复触发 */

    /* 状态标记 */
    bool  rebased;               /* 本帧因大幅换持握姿态重设了基准，调用方应清自身连发计时 */
    bool  locked;                /* 本帧输入被屏蔽/等待回中/基准未就绪 */
} ui_nav_t;

/* 初始化并进入“等待回中”状态（模式切换/菜单进入时调用）。
 * 基准与滤波重新开始，等姿态稳定回中后自动解锁。 */
void ui_nav_init(ui_nav_t *n, bool wait_neutral);

/* 复位俯仰基准（秒表唤醒/回到模式等），不改变其他状态；
 * 若同时需要等待回中，配合 ui_nav_wait_neutral() 使用。 */
void ui_nav_reset_baseline(ui_nav_t *n);

/* 进入等待回中状态。wait_for_release=true 用于“确认后进入独立模式”前，
 * 需先从确认前推姿态回摆超过 MENU_CONFIRM_RELEASE_RAD 才接受新持握姿态；
 * false 用于摇晃退出/进入子模式/秒表唤醒：允许直接稳定到新持握姿态。 */
void ui_nav_wait_neutral(ui_nav_t *n, bool wait_for_release);

/* 每帧调用；返回本帧事件位（UI_NAV_EVT_*）。
 * flags 可组合 UI_NAV_FLAG_*；cfg 传对应模式配置。 */
uint32_t ui_nav_update(ui_nav_t *n, float dt, const float g_down[3],
                       const ui_nav_cfg_t *cfg, uint32_t flags);

/* 当前是否已就绪可交互（基准建立、未在等待回中、未 locked） */
static inline bool ui_nav_ready(const ui_nav_t *n)
{
    return n && n->pitch_base_set && !n->ignore_until_neutral && !n->locked;
}