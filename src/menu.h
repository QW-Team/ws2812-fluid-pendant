#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "settings.h"
#include "ui_nav.h"

/* 主菜单 / 倒计时设置 / 设置菜单（97 灯圆形点阵）
 *
 * 交互：
 *   - 平拿设备，顶部圆点向左右延伸成圆弧；圆弧碰到最左/最右圆点 = 左滑/右滑
 *   - 列表页（主菜单/倒计时/设置/灵敏度）：圆弧碰到最左/最右圆点切一项；
 *     继续保持在端点上会按倾斜角度连续滚动（越斜越快），回中解锁
 *   - 数值调节页：圆弧到达端点先步进一次；保持端点时按倾斜角度连续加减（越斜越快），回中解锁
 *   - 前推并保持：顶部圆点由白渐变到绿，达到60°阈值后深绿脉动，保持满 0.65s
 *     确认并立即执行/开始切换动画（条件不满足时顶部圆点红闪提示）
 *   - 主菜单（9 项，左右循环）：流体模拟 / 火焰模拟 / 动画模式 / 展示模式 /
 *     倒计时 / 秒表 / 游戏模式 / 设置 / 关机
 *   - 展示模式：左右倾斜切换 13 个 WS2812 演示灯效，不显示任何交互指示器
 *   - 动画模式：左右倾斜切换基础动画（爱心/代码雨/下雪/弹跳球/彩虹波浪），不显示指示器
 *   - 游戏模式：进入游戏选择页（贪吃蛇/打砖块），前推确认开始；游戏内摇退出
 *   - 倒计时设置页：小时 / 分钟 / 秒 / 开始 / 返回
 *   - 设置页：粒子数量 / 屏幕亮度 / 自动关机(5..120s 或无限) / 帧率 / 流体设置 / 灵敏度 / 重校准 / 返回
 *   - 流体设置页：流体颜色（左右滑动连续切换 256 级色相，无极调色）/ 返回
 *   - 帧率页：5/24/30/60/90/100/120/144/185/无限制，无限用无穷图标显示
 *   - 灵敏度页：开机灵敏度 / 摇晃灵敏度 / 返回（0..10，越大越灵敏）
 *   - 任意菜单项双击（敲两下）：在圆盘中央横向滚动显示当前菜单项简短中文名，
 *     显示期间隐藏顶部/左右圆点与左右倾斜交互圆弧；滚动一遍后自动恢复图标，滑动/确认会立即收起
 */

#define MENU_ROOT_COUNT 9
#define MENU_SETTINGS_COUNT 8

typedef enum {
    MENU_PAGE_MAIN = 0,            /* 主菜单：流体/展示/火焰/动画/游戏/倒计时/秒表/设置/关机 */
    MENU_PAGE_COUNTDOWN,           /* 倒计时设置列表：时/分/秒/开始/返回 */
    MENU_PAGE_SETTINGS,            /* 设置列表：粒子/亮度/自动关机/帧率/流体/灵敏度/重校准/返回 */
    MENU_PAGE_SENSITIVITY,         /* 灵敏度列表：开机灵敏度/摇晃灵敏度/返回 */
    MENU_PAGE_FLUID,               /* 流体设置列表：流体颜色/返回 */
    MENU_PAGE_ADJ_CD_HOURS,        /* 倒计时小时调节 */
    MENU_PAGE_ADJ_CD_MINUTES,      /* 倒计时分钟调节 */
    MENU_PAGE_ADJ_CD_SECONDS,      /* 倒计时秒调节 */
    MENU_PAGE_ADJ_PARTICLES,       /* 粒子数量调节 */
    MENU_PAGE_ADJ_BRIGHTNESS,      /* 屏幕亮度调节 */
    MENU_PAGE_ADJ_AUTO_OFF,        /* 静止自动关机时间调节（5..120 秒步长 5 秒 / 无限） */
    MENU_PAGE_ADJ_FPS,             /* 主循环帧率调节（5/24/30/60/90/100/120/144/185/无限制） */
    MENU_PAGE_ADJ_BOOT_SENS,       /* 开机灵敏度调节（0..10） */
    MENU_PAGE_ADJ_SHAKE_SENS,      /* 摇晃灵敏度调节（0..10） */
    MENU_PAGE_ADJ_FLUID_COLOR,     /* 流体颜色无极调节（256 级连续色相） */
} menu_page_t;

/* menu_update 返回值（位掩码） */
#define MENU_EVT_NONE               0u
#define MENU_EVT_ENTER_FLUID        (1u << 0)
#define MENU_EVT_RECALIBRATE        (1u << 1)
#define MENU_EVT_PARTICLES_CHANGED  (1u << 2)
#define MENU_EVT_BRIGHTNESS_CHANGED (1u << 3)
#define MENU_EVT_COUNTDOWN_CHANGED  (1u << 4)   /* 时/分/秒设定被修改，需要持久化 */
#define MENU_EVT_START_COUNTDOWN    (1u << 5)   /* 确认开始倒计时 */
#define MENU_EVT_AUTO_OFF_CHANGED   (1u << 6)   /* 静止自动关机秒数被修改，需要持久化 */
#define MENU_EVT_SHUTDOWN           (1u << 7)   /* 确认关机：保存设置并进入深睡 */
#define MENU_EVT_START_STOPWATCH    (1u << 8)   /* 确认进入秒表模式 */
#define MENU_EVT_ENTER_SHOWCASE     (1u << 9)   /* 确认进入展示模式 */
#define MENU_EVT_ENTER_FLAME        (1u << 10)  /* 确认进入火焰模拟 */
#define MENU_EVT_ENTER_ANIM         (1u << 11)  /* 确认进入动画模式 */
#define MENU_EVT_ENTER_GAME         (1u << 12)  /* 确认进入游戏模式 */
#define MENU_EVT_SENS_CHANGED       (1u << 13)  /* 开机/摇晃灵敏度被修改，需要更新阈值并持久化 */
#define MENU_EVT_FLUID_COLOR_CHANGED (1u << 14) /* 流体颜色被修改，需要立即应用到渲染并持久化 */
#define MENU_EVT_FPS_CHANGED        (1u << 15)  /* 主循环 FPS 档位被修改，需要立即应用并持久化 */

typedef struct {
    menu_page_t page;
    int sel;
    ui_nav_t nav;            /* 统一手势交互系统：x/y/俯仰基准/滑动锁存/前推保持/等待回中 */
    float deny_t;            /* 无法确认时的红闪提示剩余时间 */
    float block_t;           /* 输入屏蔽剩余时间 */
    float repeat_phase;      /* 连续滚动/连续调节的步进相位（按倾角速度累计） */
    float list_hold_t;       /* 列表页保持在端点等待开始连续滚动的计时 */
    float anim_t;            /* 动画时钟（保持阶段深绿脉动） */
    int8_t repeat_dir;       /* 0=未连发 +1=右倾连发 -1=左倾连发（与 nav.swipe_dir 同步） */
    uint8_t pending_kind;    /* 0 无 1 切页 2 进流体 3 重校准 4 开始倒计时 5 关机 6 开始秒表 7 进展示 8 进火焰 9 进动画 10 进游戏 */
    menu_page_t pending_page;
    int pending_sel;

    /* ---- 界面过渡与动效状态 ---- */
    float trans_t;           /* 当前过渡已播放时间 */
    float trans_dur;         /* 过渡总时长；0=静止 */
    uint8_t trans_kind;      /* 0=无 1=同页项目左右滑动 2=跨页中心粒子铺满再缩回 */
    int8_t trans_dir;        /* 项：+1 右侧来/旧向左，-1 左侧来/旧向右；页：+1 进入，-1 返回（粒子动画共用） */
    menu_page_t trans_prev_page;
    int trans_prev_sel;
    float value_pulse_t;     /* 数值页步进后的高亮脉冲剩余时间 */

    /* 双击菜单项滚动显示中文名 */
    const char *name_text;   /* 当前滚动显示的中文名（指向静态字符串）；NULL=未显示 */
    float name_t;            /* 已滚动时间（秒） */
    float name_dur;          /* 整段滚出屏幕所需时间（秒） */
} menu_ctx_t;

/* 进入主菜单根页（重置选择与手势状态，无过渡动画） */
void menu_enter_root(menu_ctx_t *m);

/* 进入/退出回主菜单并停在指定项 sel（0..8） */
void menu_enter_root_at(menu_ctx_t *m, int sel);

/* 摇晃退出回主菜单指定项：在子页/不同项时播放中心粒子跨页过渡，已在目标项则直接归位 */
void menu_enter_root_at_animated(menu_ctx_t *m, int sel);
void menu_enter_root_animated(menu_ctx_t *m);

/* 返回主菜单的过渡动画期间预推进手势：只建立中性基准/等待回中并消耗输入屏蔽计时，
 * 全程 BLOCKED 不产生事件也不移动选项，使动画播完即可直接操作（无需再居中等待）。 */
void menu_prewarm_input(menu_ctx_t *m, float dt, const float g_down[3]);

/* 进入设置页（可选：供校准返回时复用） */
void menu_enter_settings(menu_ctx_t *m);

/* 进入倒计时设置页（倒计时结束提示播放完毕后复用） */
void menu_enter_countdown(menu_ctx_t *m);

/* 双击当前菜单项：从头开始滚动显示该项中文名；当前页/项没有中文名时返回 false */
bool menu_show_selected_name(menu_ctx_t *m);

/* 立即收起中文名滚动显示 */
void menu_hide_name(menu_ctx_t *m);

/* 当前是否正在滚动显示中文名 */
bool menu_name_active(const menu_ctx_t *m);

/* 每帧推进手势与菜单逻辑；会直接修改 cfg 中可调项（粒子/亮度/倒计时时/分/秒） */
uint32_t menu_update(menu_ctx_t *m, float dt, const float g_down[3], app_settings_t *cfg);

/* 绘制当前菜单画面到 WS2812 帧缓冲（调用后需 ws2812_show_raw） */
void menu_draw(const menu_ctx_t *m, const app_settings_t *cfg);