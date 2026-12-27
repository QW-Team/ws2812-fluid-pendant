#include "game.h"
#include <math.h>
#include <string.h>
#include "sim_config.h"
#include "nav_gesture.h"
#include "led_map.h"
#include "ui_text.h"
#include "ws2812.h"

#define GAME_TAU       6.28318530717959f

/* 与菜单完全一致的三个交互灯位与外圈顺序 */
#define G_TOP_LED_IDX    2
#define G_LEFT_LED_IDX   53
#define G_RIGHT_LED_IDX  43

static const uint8_t G_ARC_LEFT[7]  = { 1, 0, 11, 12, 31, 32, 53 };
static const uint8_t G_ARC_RIGHT[7] = { 3, 4, 5, 20, 21, 42, 43 };
#define G_ARC_LEN 7

static const uint8_t G_RING_CW[27] = {
    3, 4, 5, 20, 21, 42, 43, 64, 65, 84, 85, 96, 95, 94,
    93, 92, 91, 76, 75, 54, 53, 32, 31, 12, 11, 0, 1
};
#define G_RING_LEN 27

/* 与 menu.c 相同的标准色板 */
#define COL_WHITE_R   63
#define COL_WHITE_G   63
#define COL_WHITE_B   63
#define COL_CYAN_R     0
#define COL_CYAN_G   153
#define COL_CYAN_B   153
#define COL_YELLOW_R 153
#define COL_YELLOW_G 153
#define COL_YELLOW_B   0
#define COL_GREEN_R    0
#define COL_GREEN_G  204
#define COL_GREEN_B    0
#define COL_RED_R    229
#define COL_RED_G      0
#define COL_RED_B      0

/* 贪吃蛇方向倾斜阈值（水平面四个方向） */
#define GAME_DIR_THRESHOLD   0.46f
#define GAME_DIR_RELEASE     0.22f

/* 打砖块场地半径（格，圆心 (5,5)） */
#define BREAKOUT_R           4.75f
#define BREAKOUT_R2          (BREAKOUT_R * BREAKOUT_R)

static inline float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static uint32_t rng_next(game_ctx_t *g)
{
    g->rng = g->rng * 1664525u + 1013904223u;
    return g->rng;
}

static void set_led_color(int idx, uint8_t r, uint8_t gr, uint8_t b, uint8_t br)
{
    ws2812_set_capped(idx, r, gr, b, br);
}

/* ================= 游戏选择页图标 ================= */

static const char *ICON_SNAKE[11] = {
    "...........",
    "...........",
    "...........",
    "...#####...",
    ".......#...",
    "...#####...",
    "...#.......",
    "...#####...",
    ".......#...",
    "...........",
    "...........",
};

static const char *ICON_BREAKOUT[11] = {
    "...........",
    "...........",
    "..#######..",
    "..##.##.#..",
    "...........",
    ".....#.....",
    "...........",
    "...........",
    "...#####...",
    "...........",
    "...........",
};

/* ================= 贪吃蛇 ================= */

static bool snake_cell_free(const game_ctx_t *g, int x, int y)
{
    for (int i = 0; i < g->snake_len; i++) {
        if (g->snake_x[i] == x && g->snake_y[i] == y) return false;
    }
    return true;
}

static bool spawn_food(game_ctx_t *g)
{
    int cells[LED_COUNT];
    int n = 0;
    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            if (led_map[y][x] < 0) continue;
            if (!snake_cell_free(g, x, y)) continue;
            cells[n++] = y * LED_GRID + x;
        }
    }
    if (n <= 0) return false;
    int pick = cells[rng_next(g) % (uint32_t)n];
    g->food_x = pick % LED_GRID;
    g->food_y = pick / LED_GRID;
    return true;
}

static void game_finish(game_ctx_t *g, bool win)
{
    g->screen = GAME_SCREEN_RESULT;
    g->result_t = 0.0f;
    g->result_win = win;
}

static void snake_setup(game_ctx_t *g)
{
    g->snake_len = 3;
    g->snake_x[0] = 5; g->snake_y[0] = 5;
    g->snake_x[1] = 4; g->snake_y[1] = 5;
    g->snake_x[2] = 3; g->snake_y[2] = 5;
    g->dir_x = 1;
    g->dir_y = 0;
    g->dir_latched = false;
    g->input_wait_neutral = true;
    g->move_acc = 0.0f;
    g->move_interval = 0.28f;
    g->food_x = -1;
    g->food_y = -1;
    if (!spawn_food(g)) game_finish(g, true);
}

/* 贪吃蛇场地循环：碰到边界从另一头出现；圆形点阵四角没有灯珠，
 * 沿当前移动方向继续环绕到下一个有效灯位。 */
static bool snake_next_cell(const game_ctx_t *g, int *out_x, int *out_y)
{
    int nx = g->snake_x[0];
    int ny = g->snake_y[0];
    for (int step = 0; step < LED_GRID; step++) {
        nx += (int)g->dir_x;
        ny += (int)g->dir_y;
        if (nx < 0) nx = LED_GRID - 1;
        else if (nx >= LED_GRID) nx = 0;
        if (ny < 0) ny = LED_GRID - 1;
        else if (ny >= LED_GRID) ny = 0;
        if (led_map[ny][nx] >= 0) {
            *out_x = nx;
            *out_y = ny;
            return true;
        }
    }
    return false;
}

static void snake_step(game_ctx_t *g)
{
    int nx = 0, ny = 0;
    if (!snake_next_cell(g, &nx, &ny)) {
        game_finish(g, false);
        return;
    }

    bool eat = (nx == g->food_x && ny == g->food_y);
    int check_n = eat ? g->snake_len : g->snake_len - 1;
    for (int i = 0; i < check_n; i++) {
        if (g->snake_x[i] == nx && g->snake_y[i] == ny) {
            game_finish(g, false);
            return;
        }
    }

    if (eat) {
        if (g->snake_len >= GAME_SNAKE_MAX_LEN) {
            game_finish(g, true);
            return;
        }
        for (int i = g->snake_len; i > 0; i--) {
            g->snake_x[i] = g->snake_x[i - 1];
            g->snake_y[i] = g->snake_y[i - 1];
        }
        g->snake_x[0] = (int8_t)nx;
        g->snake_y[0] = (int8_t)ny;
        g->snake_len++;
        g->move_interval -= 0.006f;
        if (g->move_interval < 0.14f) g->move_interval = 0.14f;
        if (!spawn_food(g)) game_finish(g, true);
    } else {
        for (int i = g->snake_len - 1; i > 0; i--) {
            g->snake_x[i] = g->snake_x[i - 1];
            g->snake_y[i] = g->snake_y[i - 1];
        }
        g->snake_x[0] = (int8_t)nx;
        g->snake_y[0] = (int8_t)ny;
    }
}

/* 水平面四方向：左/右/前(屏幕上方)/后(屏幕下方) */
static int tilt_direction(const float g_down[3], float *mag_out)
{
    if (!g_down || g_down[2] <= MENU_FLAT_Z_MIN) {
        *mag_out = 0.0f;
        return 0;
    }
    float x = g_down[0];
    float y = g_down[1];
    float ax = fabsf(x), ay = fabsf(y);
    *mag_out = ax > ay ? ax : ay;
    if (*mag_out < GAME_DIR_THRESHOLD) return 0;
    if (ax >= ay) return x > 0.0f ? 4 : 3;   /* 4=右 3=左 */
    return y < 0.0f ? 1 : 2;                 /* y<0=前推(屏幕上方) 1；y>0=后推(下方) 2 */
}

static void snake_update(game_ctx_t *g, float dt, const float g_down[3])
{
    bool flat = g_down[2] > MENU_FLAT_Z_MIN;
    float ax = flat ? fabsf(g_down[0]) : 0.0f;
    float ay = flat ? fabsf(g_down[1]) : 0.0f;
    bool neutral = (!flat) || (ax < GAME_DIR_RELEASE && ay < GAME_DIR_RELEASE);

    if (g->input_wait_neutral) {
        if (!neutral) return;          /* 等菜单确认的前推余势回中后才开始计时 */
        g->input_wait_neutral = false;
        g->dir_latched = false;
    }

    if (neutral) g->dir_latched = false;

    float mag = 0.0f;
    int d = tilt_direction(g_down, &mag);
    if (d != 0 && !g->dir_latched) {
        g->dir_latched = true;
        int ndx = 0, ndy = 0;
        switch (d) {
        case 1: ndy = -1; break;       /* 前推 -> 上 */
        case 2: ndy = +1; break;       /* 后推 -> 下 */
        case 3: ndx = -1; break;       /* 左推 -> 左 */
        default: ndx = +1; break;      /* 右推 -> 右 */
        }
        if (!(ndx == -g->dir_x && ndy == -g->dir_y)) {
            g->dir_x = (int8_t)ndx;
            g->dir_y = (int8_t)ndy;
        }
    }

    g->move_acc += dt;
    int guard = 0;
    while (g->move_acc >= g->move_interval && guard++ < 4) {
        g->move_acc -= g->move_interval;
        snake_step(g);
        if (g->screen != GAME_SCREEN_PLAY) return;
    }
}

/* ================= 打砖块 ================= */

static bool breakout_in_field(float x, float y)
{
    float dx = x - 5.0f, dy = y - 5.0f;
    return dx * dx + dy * dy <= BREAKOUT_R2;
}

static void breakout_setup(game_ctx_t *g)
{
    memset(g->bricks, 0, sizeof(g->bricks));
    g->bricks_left = 0;
    for (int y = 1; y <= 3; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            if (led_map[y][x] < 0) continue;
            g->bricks[y][x] = 1;
            g->bricks_left++;
        }
    }
    g->paddle_x = 5.0f;
    g->ball_x = 5.0f;
    g->ball_y = 8.1f;
    g->ball_vx = 0.0f;
    g->ball_vy = 0.0f;
    g->ball_launched = false;
    g->serve_t = 0.0f;
    g->input_wait_neutral = true;
}

static void breakout_step(game_ctx_t *g, float dt)
{
    float old_x = g->ball_x;
    float old_y = g->ball_y;

    /* 分轴移动，圆形边界碰壁反弹 */
    float nx = g->ball_x + g->ball_vx * dt;
    if (breakout_in_field(nx, g->ball_y)) {
        g->ball_x = nx;
    } else {
        g->ball_vx = -g->ball_vx;
    }
    float ny = g->ball_y + g->ball_vy * dt;
    /* 进入挡板下方区域后底部不再当圆墙反弹：没接住就按底线掉落判负，
     * 避免球在左右下角被圆弧弹回后永远漏不下去。 */
    bool over_bottom = (g->ball_vy > 0.0f && g->ball_y >= 8.35f);
    if (breakout_in_field(g->ball_x, ny) || over_bottom) {
        g->ball_y = ny;
    } else {
        g->ball_vy = -g->ball_vy;
    }

    /* 挡板 */
    if (g->ball_vy > 0.0f && g->ball_y >= 8.35f) {
        float dx = g->ball_x - g->paddle_x;
        if (fabsf(dx) <= 1.75f && g->ball_y <= 9.35f) {
            g->ball_y = 8.30f;
            g->ball_vy = -fabsf(g->ball_vy);
            g->ball_vx += dx * 1.55f;
            g->ball_vx = clampf(g->ball_vx, -5.0f, 5.0f);
            g->ball_vy = clampf(g->ball_vy, -5.2f, -2.6f);
        }
    }

    /* 掉出底部 */
    if (g->ball_y > 9.5f) {
        game_finish(g, false);
        return;
    }

    /* 砖块碰撞（只在顶部三行） */
    int cx = (int)(g->ball_x + 0.5f);
    int cy = (int)(g->ball_y + 0.5f);
    if (cx >= 0 && cx < LED_GRID && cy >= 0 && cy < LED_GRID &&
        g->bricks[cy][cx]) {
        g->bricks[cy][cx] = 0;
        g->bricks_left--;
        int ocx = (int)(old_x + 0.5f);
        int ocy = (int)(old_y + 0.5f);
        bool xh = (ocx != cx);
        bool yh = (ocy != cy);
        if (xh && !yh) {
            g->ball_vx = -g->ball_vx;
            g->ball_x = old_x;
        } else if (yh && !xh) {
            g->ball_vy = -g->ball_vy;
            g->ball_y = old_y;
        } else {
            g->ball_vx = -g->ball_vx;
            g->ball_vy = -g->ball_vy;
            g->ball_x = old_x;
            g->ball_y = old_y;
        }
        if (g->bricks_left <= 0) {
            game_finish(g, true);
            return;
        }
    }
}

static void breakout_update(game_ctx_t *g, float dt, const float g_down[3])
{
    bool flat = g_down[2] > MENU_FLAT_Z_MIN;
    if (g->input_wait_neutral) {
        float ax = flat ? fabsf(g_down[0]) : 0.0f;
        float rf = flat ? fabsf(g_down[1]) : 0.0f;
        if (!flat || (ax < 0.20f && rf < 0.14f)) {
            g->input_wait_neutral = false;
        } else {
            return;
        }
    }

    float tilt = flat ? g->play_x : 0.0f;
    float target = 5.0f + clampf(tilt / 0.72f, -1.0f, 1.0f) * 3.0f;
    float alpha = 1.0f - expf(-dt / 0.055f);
    g->paddle_x += (target - g->paddle_x) * alpha;
    g->paddle_x = clampf(g->paddle_x, 2.0f, 8.0f);

    if (!g->ball_launched) {
        g->ball_x = g->paddle_x;
        g->ball_y = 8.1f;
        g->serve_t += dt;
        if (g->serve_t >= 0.55f) {
            g->ball_launched = true;
            g->ball_vx = (rng_next(g) & 1u) ? 2.7f : -2.7f;
            g->ball_vy = -3.7f;
        }
        return;
    }

    /* 拆成小步，避免快速球穿砖 */
    float remain = dt;
    int guard = 0;
    while (remain > 1e-4f && guard++ < 8 && g->screen == GAME_SCREEN_PLAY) {
        float step = remain > 0.012f ? 0.012f : remain;
        breakout_step(g, step);
        remain -= step;
    }
}

/* ================= 游戏启动/更新入口 ================= */

static const char *game_name_for(int idx)
{
    return (idx == GAME_SNAKE) ? "贪吃蛇" : "打砖块";
}

void game_hide_name(game_ctx_t *g)
{
    if (!g) return;
    g->name_text = NULL;
    g->name_t = 0.0f;
    g->name_dur = 0.0f;
}

bool game_name_active(const game_ctx_t *g)
{
    return g && g->screen == GAME_SCREEN_SELECT && g->name_text &&
           g->name_dur > 0.0f && g->name_t < g->name_dur;
}

bool game_show_selected_name(game_ctx_t *g)
{
    if (!g || g->screen != GAME_SCREEN_SELECT) return false;
    /* 左右切换图标动画期间不叠加文字滚动 */
    if (g->sel_trans_t > 0.0f) return false;
    const char *name = game_name_for(g->selected);
    int width = ui_text_width_px(name);
    if (width <= 0) return false;
    g->name_text = name;
    g->name_t = 0.0f;
    g->name_dur = (float)((LED_GRID - MENU_NAME_START_INSET) + width) / MENU_NAME_SCROLL_SPEED_PX_S;
    return true;
}

static void start_selected_game(game_ctx_t *g)
{
    game_hide_name(g);
    g->screen = GAME_SCREEN_PLAY;
    g->result_t = 0.0f;
    g->result_win = false;
    if (g->selected == GAME_SNAKE) {
        snake_setup(g);
    } else {
        breakout_setup(g);
    }
}

void game_init(game_ctx_t *g)
{
    if (!g) return;
    memset(g, 0, sizeof(*g));
    g->screen = GAME_SCREEN_SELECT;
    g->selected = 0;
    g->prev_selected = 0;
    g->rng = 0x1A2B3C4Du;
    g->play_filter_primed = false;
    g->sel_trans_t = 0.0f;
    /* 游戏选择页与主菜单共用统一手势系统：进入先等回中，基准稳定后再接受手势 */
    ui_nav_init(&g->nav, true);
}

uint32_t game_update(game_ctx_t *g, float dt, const float g_down[3])
{
    uint32_t evt = GAME_EVT_NONE;
    if (!g || !g_down || dt <= 0.0f) return evt;
    if (dt > 0.25f) dt = 0.25f;   /* 覆盖 5FPS（200ms 帧间隔） */
    g->anim_t += dt;
    if (g->name_text) {
        g->name_t += dt;
        if (g->name_t >= g->name_dur) game_hide_name(g);
    }

    if (g->screen == GAME_SCREEN_SELECT) {
        if (g->sel_trans_t > 0.0f) {
            g->sel_trans_t -= dt;
            if (g->sel_trans_t < 0.0f) g->sel_trans_t = 0.0f;
        }

        /* 与主菜单同一个 ui_nav：相对中性俯仰基准前推60°保持0.65s、左右阈值/锁存完全一致 */
        uint32_t nevt = ui_nav_update(&g->nav, dt, g_down, &UI_NAV_CFG_DEFAULT, 0u);
        if (g->nav.locked) return evt;

        int dir = 0;
        if (nevt & UI_NAV_EVT_SWIPE_RIGHT) dir = +1;
        else if (nevt & UI_NAV_EVT_SWIPE_LEFT) dir = -1;
        if (dir != 0) {
            game_hide_name(g);
            int old = g->selected;
            g->selected = (g->selected + dir + GAME_COUNT) % GAME_COUNT;
            if (g->selected != old) {
                g->prev_selected = old;
                g->sel_trans_dir = (int8_t)dir;
                g->sel_trans_t = MENU_ANIM_ITEM_S;
            }
        }

        if (nevt & UI_NAV_EVT_CONFIRM) {
            game_hide_name(g);
            start_selected_game(g);
            evt |= GAME_EVT_STARTED;
        }
    } else if (g->screen == GAME_SCREEN_PLAY) {
        /* 游戏内用绝对水平面重力模拟摇杆（蛇=左/右/前/后四向倾斜），不再做页面手势 */
        bool flat = g_down[2] > MENU_FLAT_Z_MIN;
        float rx = flat ? g_down[0] : 0.0f;
        float alpha = nav_smooth_alpha(dt);
        if (!g->play_filter_primed) {
            g->play_x = rx;
            g->play_filter_primed = true;
        } else {
            g->play_x += (rx - g->play_x) * alpha;
        }
        if (g->selected == GAME_SNAKE) {
            snake_update(g, dt, g_down);
        } else {
            breakout_update(g, dt, g_down);
        }
        if (g->screen == GAME_SCREEN_RESULT) evt |= GAME_EVT_RESULT;
    } else { /* GAME_SCREEN_RESULT */
        g->result_t += dt;
        if (g->result_t >= GAME_RESULT_S) {
            g->screen = GAME_SCREEN_SELECT;
            game_hide_name(g);
            g->prev_selected = g->selected;
            g->sel_trans_t = 0.0f;
            /* 回到选择页统一走 ui_nav“等待回中”，并重新建立当前姿态的中性基准 */
            ui_nav_init(&g->nav, true);
            g->play_filter_primed = false;
        }
    }

    return evt;
}

/* ================= 绘制 ================= */

static void draw_icon_layer(int idx, uint8_t layer[LED_GRID][LED_GRID])
{
    const char *const *icon = ((idx % GAME_COUNT) == GAME_SNAKE) ? ICON_SNAKE : ICON_BREAKOUT;
    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            layer[y][x] = (icon[y][x] == '#') ? 255 : 0;
        }
    }
}

/* 把当前游戏名画成从右向左滚动的一行（11x11 字模，字距 2 格），
 * 起始先露出首字左侧 3 格，滚动参数与主菜单中文名完全一致。 */
static void put_name_ticker(const game_ctx_t *g)
{
    if (!game_name_active(g)) return;
    int n = ui_text_char_count(g->name_text);
    int width = ui_text_width_px(g->name_text);
    int start_x0 = LED_GRID - MENU_NAME_START_INSET;
    float travel = (float)(start_x0 + width);
    float offset = (g->name_dur > 0.0f) ? (travel * (g->name_t / g->name_dur)) : 0.0f;
    int base_x = start_x0 - (int)(offset + 0.5f);
    for (int i = 0; i < n; i++) {
        uint16_t rows[UI_TEXT_GLYPH_H];
        if (!ui_text_glyph_rows(g->name_text, i, rows)) continue;
        int gx = base_x + i * (UI_TEXT_GLYPH_W + UI_TEXT_GLYPH_GAP);
        if (gx >= LED_GRID || gx + UI_TEXT_GLYPH_W <= 0) continue;
        for (int y = 0; y < UI_TEXT_GLYPH_H; y++) {
            uint16_t bits = rows[y];
            if (bits == 0) continue;
            for (int col = 0; col < UI_TEXT_GLYPH_W; col++) {
                if ((bits & (1u << (UI_TEXT_GLYPH_W - 1 - col))) == 0) continue;
                int x = gx + col;
                if (x < 0 || x >= LED_GRID) continue;
                int idx = led_map[y][x];
                if (idx < 0) continue;
                set_led_color(idx, COL_CYAN_R, COL_CYAN_G, COL_CYAN_B, 255);
            }
        }
    }
}

static void draw_select_screen(const game_ctx_t *g)
{
    bool showing_name = game_name_active(g);

    /* 左右圆点；中文名滚动时让位给完整 11x11 字模 */
    if (!showing_name) {
        float pl = clampf(-g->nav.x / MENU_SWIPE_X_THRESHOLD, 0.0f, 1.0f);
        float pr = clampf(g->nav.x / MENU_SWIPE_X_THRESHOLD, 0.0f, 1.0f);
        set_led_color(G_LEFT_LED_IDX, COL_CYAN_R, COL_CYAN_G, COL_CYAN_B,
                      (uint8_t)(90.0f + 80.0f * pl));
        set_led_color(G_RIGHT_LED_IDX, COL_CYAN_R, COL_CYAN_G, COL_CYAN_B,
                      (uint8_t)(90.0f + 80.0f * pr));
    }

    /* 图标层（含左右滑动切换）；显示中文名时改为文字滚动 */
    if (showing_name) {
        put_name_ticker(g);
    } else {
    uint8_t out[LED_GRID][LED_GRID];
    uint8_t cur[LED_GRID][LED_GRID];
    draw_icon_layer(g->selected, cur);

    float e = 1.0f;
    if (g->sel_trans_t > 0.0f) {
        float p = clampf(1.0f - g->sel_trans_t / MENU_ANIM_ITEM_S, 0.0f, 1.0f);
        e = 1.0f - (1.0f - p) * (1.0f - p) * (1.0f - p);
        uint8_t prev[LED_GRID][LED_GRID];
        draw_icon_layer(g->prev_selected, prev);
        int off = (int)(e * 11.0f + 0.5f);
        if (off >= 11) {
            memcpy(out, cur, sizeof(out));
        } else {
            memset(out, 0, sizeof(out));
            int dir = (g->sel_trans_dir >= 0) ? 1 : -1;
            for (int y = 0; y < LED_GRID; y++) {
                for (int x = 0; x < LED_GRID; x++) {
                    int sx_old = x + dir * off;
                    int sx_new = x + dir * (off - 11);
                    uint8_t vn = 0, vo = 0;
                    if (sx_new >= 0 && sx_new < LED_GRID) vn = cur[y][sx_new];
                    if (sx_old >= 0 && sx_old < LED_GRID) vo = prev[y][sx_old];
                    if (vn) out[y][x] = vn;
                    else if (vo) out[y][x] = (uint8_t)((float)vo * (1.0f - 0.65f * e));
                }
            }
        }
    } else {
        memcpy(out, cur, sizeof(out));
    }

    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            if (out[y][x] == 0) continue;
            int idx = led_map[y][x];
            if (idx < 0) continue;
            /* 与菜单图标一致：每格均匀亮度，不按到中心距离压暗边缘 */
            set_led_color(idx, COL_CYAN_R, COL_CYAN_G, COL_CYAN_B, out[y][x]);
        }
    }
    }

    /* 倾斜圆弧（与菜单同款；中文名滚动时同样隐藏） */
    float ax = g->nav.x;
    float p = clampf(fabsf(ax) / MENU_SWIPE_X_THRESHOLD, 0.0f, 1.0f);
    if (p > 0.01f && !showing_name && !(g->nav.ignore_until_neutral || g->nav.locked)) {
        const uint8_t *path = (ax < 0.0f) ? G_ARC_LEFT : G_ARC_RIGHT;
        bool hit = (p >= 0.999f);
        int n_arc = (int)(p * (float)(G_ARC_LEN - 1) + 0.999f);
        if (n_arc > G_ARC_LEN - 1) n_arc = G_ARC_LEN - 1;
        float pulse = 0.5f + 0.5f * sinf(g->anim_t * GAME_TAU * 5.0f);
        for (int i = 0; i < n_arc; i++) {
            if (hit) {
                uint8_t br = (uint8_t)(195.0f + 60.0f * pulse);
                set_led_color(path[i], COL_YELLOW_R, COL_YELLOW_G, COL_YELLOW_B, br);
            } else if (i == n_arc - 1) {
                set_led_color(path[i], COL_CYAN_R, COL_CYAN_G, COL_CYAN_B, 255);
            } else {
                set_led_color(path[i], COL_CYAN_R, COL_CYAN_G, COL_CYAN_B, 190);
            }
        }
        if (hit) {
            uint8_t br = (uint8_t)(205.0f + 50.0f * pulse);
            set_led_color(path[G_ARC_LEN - 1], COL_YELLOW_R, COL_YELLOW_G, COL_YELLOW_B, br);
        }
    }

    /* 前推保持绿色进度环 */
    if (g->nav.hold_active) {
        float hp = clampf(g->nav.hold_t / MENU_CONFIRM_HOLD_S, 0.0f, 1.0f);
        int filled = (int)(hp * (float)G_RING_LEN + 0.999f);
        if (filled > G_RING_LEN) filled = G_RING_LEN;
        for (int i = 0; i < filled; i++) {
            set_led_color(G_RING_CW[i], COL_GREEN_R, COL_GREEN_G, COL_GREEN_B,
                          (i == filled - 1) ? 255 : 185);
        }
    }

    /* 顶部圆点：白→绿渐变 / 保持时绿色脉动；中文名滚动时暂不覆盖中心灯 */
    if (!showing_name) {
        if (g->nav.ignore_until_neutral || g->nav.locked) {
            set_led_color(G_TOP_LED_IDX, COL_WHITE_R, COL_WHITE_G, COL_WHITE_B, 255);
        } else if (g->nav.hold_active) {
            float ph = clampf(g->nav.hold_t / MENU_CONFIRM_HOLD_S, 0.0f, 1.0f);
            float pulse = 0.5f + 0.5f * sinf(g->anim_t * GAME_TAU * 4.0f);
            set_led_color(G_TOP_LED_IDX, COL_GREEN_R, COL_GREEN_G, COL_GREEN_B,
                          (uint8_t)(145.0f + 60.0f * ph + 35.0f * pulse));
        } else {
            float k = clampf(g->nav.y / MENU_CONFIRM_Y_THRESHOLD, 0.0f, 1.0f);
            uint8_t tr = (uint8_t)((float)COL_WHITE_R * (1.0f - k));
            uint8_t tb = tr;
            uint8_t tg = (uint8_t)((float)COL_WHITE_G +
                                   ((float)COL_GREEN_G - (float)COL_WHITE_G) * k);
            ws2812_set_capped(G_TOP_LED_IDX, tr, tg, tb, 255);
        }
    }
}

static void draw_snake(const game_ctx_t *g)
{
    if (g->food_x >= 0 && g->food_x < LED_GRID && g->food_y >= 0 && g->food_y < LED_GRID) {
        int idx = led_map[g->food_y][g->food_x];
        if (idx >= 0) {
            float pulse = 0.5f + 0.5f * sinf(g->anim_t * GAME_TAU * 2.2f);
            set_led_color(idx, COL_RED_R, COL_RED_G, COL_RED_B,
                          (uint8_t)(150.0f + 105.0f * pulse));
        }
    }
    for (int i = 0; i < g->snake_len; i++) {
        int x = g->snake_x[i];
        int y = g->snake_y[i];
        if (x < 0 || x >= LED_GRID || y < 0 || y >= LED_GRID) continue;
        int idx = led_map[y][x];
        if (idx < 0) continue;
        int br = 145 - i * 3;
        if (br < 70) br = 70;
        if (i == 0) br = 255;
        set_led_color(idx, COL_GREEN_R, COL_GREEN_G, COL_GREEN_B, (uint8_t)br);
    }
}

static void draw_breakout(const game_ctx_t *g)
{
    /* 砖块：顶行红、中行黄、底行青 */
    for (int y = 1; y <= 3; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            if (!g->bricks[y][x]) continue;
            int idx = led_map[y][x];
            if (idx < 0) continue;
            if (y == 1) set_led_color(idx, COL_RED_R, COL_RED_G, COL_RED_B, 230);
            else if (y == 2) set_led_color(idx, COL_YELLOW_R, COL_YELLOW_G, COL_YELLOW_B, 240);
            else set_led_color(idx, COL_CYAN_R, COL_CYAN_G, COL_CYAN_B, 240);
        }
    }

    /* 挡板：底部三颗绿点 */
    int px = (int)(g->paddle_x + 0.5f);
    for (int dx = -1; dx <= 1; dx++) {
        int x = px + dx;
        if (x < 2 || x > 8) continue;
        int idx = led_map[9][x];
        if (idx >= 0) set_led_color(idx, COL_GREEN_R, COL_GREEN_G, COL_GREEN_B, 240);
    }

    /* 球（亮白，带一格轻微拖影） */
    int bx = (int)(g->ball_x + 0.5f);
    int by = (int)(g->ball_y + 0.5f);
    if (bx >= 0 && bx < LED_GRID && by >= 0 && by < LED_GRID) {
        int idx = led_map[by][bx];
        if (idx >= 0) set_led_color(idx, COL_WHITE_R, COL_WHITE_G, COL_WHITE_B, 255);
    }
    int tx = (int)(g->ball_x - g->ball_vx * 0.035f + 0.5f);
    int ty = (int)(g->ball_y - g->ball_vy * 0.035f + 0.5f);
    if ((tx != bx || ty != by) && tx >= 0 && tx < LED_GRID && ty >= 0 && ty < LED_GRID) {
        int idx = led_map[ty][tx];
        if (idx >= 0) set_led_color(idx, COL_WHITE_R, COL_WHITE_G, COL_WHITE_B, 110);
    }
}

static void draw_result_screen(const game_ctx_t *g)
{
    /* 胜负结果整屏平滑呼吸渐变，不做硬开关式闪烁，避免刺眼 */
    float k = 0.5f - 0.5f * cosf(g->result_t * GAME_TAU * 2.0f);
    uint8_t br = (uint8_t)(30.0f + 205.0f * k + 0.5f);
    uint8_t r = g->result_win ? COL_GREEN_R : COL_RED_R;
    uint8_t gr = g->result_win ? COL_GREEN_G : COL_RED_G;
    uint8_t b = g->result_win ? COL_GREEN_B : COL_RED_B;
    for (int i = 0; i < LED_COUNT; i++) {
        ws2812_set_capped(i, r, gr, b, br);
    }
}

void game_draw(const game_ctx_t *g)
{
    ws2812_clear();
    if (!g) return;
    switch (g->screen) {
    case GAME_SCREEN_SELECT:
        draw_select_screen(g);
        break;
    case GAME_SCREEN_PLAY:
        if (g->selected == GAME_SNAKE) draw_snake(g);
        else draw_breakout(g);
        break;
    case GAME_SCREEN_RESULT:
    default:
        draw_result_screen(g);
        break;
    }
}