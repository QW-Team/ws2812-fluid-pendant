#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "ui_nav.h"

/* 游戏模式（97 灯圆盘）
 *
 * 游戏列表：
 *   0 贪吃蛇：水平面左/右/上/下倾斜控制方向（左推=左、右推=右、前推=上、后推=下）
 *   1 打砖块：左右倾斜控制挡板，自动发球
 *
 * 交互：
 *   - 进入游戏模式先显示游戏选择页（与主菜单同款左右圆弧、顶部圆点与前推进度环）
 *   - 左右倾斜切换游戏（回中解锁），前推60°并保持 0.65s 开始游戏
 *   - 选择页双击（敲两下）：中央横向滚动显示当前游戏中文名（贪吃蛇/打砖块），
 *     显示期间隐藏顶部/左右圆点与左右倾斜交互圆弧
 *   - 游戏结束闪光提示后自动回到游戏选择页
 *   - 任意方向用力摇晃（力度加权）：退出回主菜单（主循环统一处理） */

#define GAME_COUNT 2

enum {
    GAME_SNAKE = 0,
    GAME_BREAKOUT = 1,
};

typedef enum {
    GAME_SCREEN_SELECT = 0,
    GAME_SCREEN_PLAY,
    GAME_SCREEN_RESULT,
} game_screen_t;

#define GAME_SNAKE_MAX_LEN 64
#define GAME_RESULT_S      1.60f

typedef struct {
    game_screen_t screen;
    int selected;              /* 当前选择的游戏 0..GAME_COUNT-1 */

    /* 游戏选择页统一调用 ui_nav（与主菜单同一套俯仰基准/左右滑动/前推保持/等待回中） */
    ui_nav_t nav;
    float anim_t;
    float play_x;              /* 游戏内打砖块摇杆平滑量（水平面绝对左右倾斜） */
    bool  play_filter_primed;
    float sel_trans_t;         /* 左右切换游戏图标的滑动动画计时 */
    int8_t sel_trans_dir;
    int   prev_selected;

    /* 双击选择页游戏项：滚动显示当前游戏中文名 */
    const char *name_text;     /* 指向静态字符串；NULL=未显示 */
    float name_t;
    float name_dur;

    /* 贪吃蛇 */
    int8_t snake_x[GAME_SNAKE_MAX_LEN];
    int8_t snake_y[GAME_SNAKE_MAX_LEN];
    int    snake_len;
    int8_t dir_x, dir_y;
    bool   dir_latched;
    bool   input_wait_neutral;
    float  move_acc;
    float  move_interval;
    int    food_x, food_y;

    /* 打砖块 */
    uint8_t bricks[11][11];
    int     bricks_left;
    float   paddle_x;
    float   ball_x, ball_y;
    float   ball_vx, ball_vy;
    bool    ball_launched;
    float   serve_t;

    /* 通用 */
    uint32_t rng;
    float    result_t;
    bool     result_win;
} game_ctx_t;

#define GAME_EVT_NONE    0u
#define GAME_EVT_STARTED (1u << 0)
#define GAME_EVT_RESULT  (1u << 1)

void game_init(game_ctx_t *g);

/* 每帧推进：dt 秒；g_down 为屏幕系重力向下单位向量 */
uint32_t game_update(game_ctx_t *g, float dt, const float g_down[3]);

/* 选择页双击显示当前游戏名称（贪吃蛇/打砖块）；滑动/确认/开始游戏会立即收起 */
bool game_show_selected_name(game_ctx_t *g);
void game_hide_name(game_ctx_t *g);
bool game_name_active(const game_ctx_t *g);

/* 绘制当前游戏选择页/游戏画面/结果提示 */
void game_draw(const game_ctx_t *g);

