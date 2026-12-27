#include "stopwatch.h"
#include <math.h>
#include <string.h>
#include "sim_config.h"
#include "led_map.h"
#include "ws2812.h"

#define SW_TWO_PI 6.28318530718f

/* 左右交互指示：回正时仅中上圆点；左右倾斜超过死区后圆弧从顶部向对应侧延伸 */
#define SW_TOP_LED_IDX 2
static const uint8_t SW_ARC_LEFT[7]  = { 1, 0, 11, 12, 31, 32, 53 };
static const uint8_t SW_ARC_RIGHT[7] = { 3, 4, 5, 20, 21, 42, 43 };
#define SW_ARC_LEN 7
#define SW_MIN_COLOR_LAYERS 3

/* 分钟点每圈颜色：青 → 红 → 黄 循环 */
static const uint8_t SW_MIN_PALETTE[SW_MIN_COLOR_LAYERS][3] = {
    { 0, 153, 153 },
    { 229, 0, 0 },
    { 153, 153, 0 },
};

/* 3x5 数字字模（bit2=左列），与菜单数字同款 */
static const uint8_t SW_DIGIT_FONT[10][5] = {
    { 0b111, 0b101, 0b101, 0b101, 0b111 }, /* 0 */
    { 0b010, 0b110, 0b010, 0b010, 0b111 }, /* 1 */
    { 0b111, 0b001, 0b111, 0b100, 0b111 }, /* 2 */
    { 0b111, 0b001, 0b111, 0b001, 0b111 }, /* 3 */
    { 0b101, 0b101, 0b111, 0b001, 0b001 }, /* 4 */
    { 0b111, 0b100, 0b111, 0b001, 0b111 }, /* 5 */
    { 0b111, 0b100, 0b111, 0b101, 0b111 }, /* 6 */
    { 0b111, 0b001, 0b010, 0b010, 0b010 }, /* 7 */
    { 0b111, 0b101, 0b111, 0b101, 0b111 }, /* 8 */
    { 0b111, 0b101, 0b111, 0b001, 0b111 }, /* 9 */
};

/* 分钟点轨道：外圈(ring5) 28 颗 + 次外圈(ring4) 28 颗，都避开中央 7x7 数字区；
 * 全部从最下方左侧开始，沿底部向右→右侧向上→顶部向左→左侧向下绕一圈。
 * 最后 6 个用上下对称的内圈点（57..60 为左右成对，61..62 为中点），
 * 满 60 分钟时正好是外两圈 + 上下四个对称点，视觉均衡。 */
static uint8_t s_min_track[SW_MAX_MINUTE_DOTS];
static int s_min_count = 0;
static bool s_track_ready = false;

static bool in_digit_box(uint8_t idx)
{
    int x = (int)led_xy[idx][0];
    int y = (int)led_xy[idx][1];
    return (x >= 2 && x <= 8 && y >= 3 && y <= 7);
}

static void append_ring(int ring, float start_dx, float start_dy)
{
    uint8_t cand[32];
    float key[32];
    int n = 0;
    const float start = atan2f(start_dy, start_dx);
    for (int i = 0; i < LED_COUNT && n < 32; i++) {
        if ((int)led_geo[i].ring != ring) continue;
        if (in_digit_box((uint8_t)i)) continue;
        cand[n] = (uint8_t)i;
        float a = atan2f(led_geo[i].dy, led_geo[i].dx);
        float d = start - a;
        while (d < 0.0f) d += SW_TWO_PI;
        while (d >= SW_TWO_PI) d -= SW_TWO_PI;
        key[n] = d;
        n++;
    }
    /* 按从最下左侧起的绕行顺序插入排序 */
    for (int i = 1; i < n; i++) {
        uint8_t kc = cand[i];
        float kk = key[i];
        int j = i - 1;
        while (j >= 0 && kk < key[j]) {
            cand[j + 1] = cand[j];
            key[j + 1] = key[j];
            j--;
        }
        cand[j + 1] = kc;
        key[j + 1] = kk;
    }
    for (int i = 0; i < n && s_min_count < SW_MAX_MINUTE_DOTS; i++) {
        s_min_track[s_min_count++] = cand[i];
    }
}

static void ensure_track(void)
{
    if (s_track_ready) return;
    s_min_count = 0;
    append_ring(5, -2.0f, 5.0f);   /* 最下左侧 (3,10) 起 */
    append_ring(4, -2.0f, 4.0f);   /* 其次 (3,9) 起 */
    static const uint8_t extra_xy[6][2] = {
        { 4, 8 }, { 6, 8 },   /* 57 / 58：底部左右成对 */
        { 4, 2 }, { 6, 2 },   /* 59 / 60：顶部左右成对 */
        { 5, 8 }, { 5, 2 },   /* 61 / 62：上下中轴 */
    };
    for (int i = 0; i < 6 && s_min_count < SW_MAX_MINUTE_DOTS; i++) {
        int idx = led_map[extra_xy[i][1]][extra_xy[i][0]];
        if (idx >= 0) {
            s_min_track[s_min_count++] = (uint8_t)idx;
        }
    }
    s_track_ready = true;
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* 居中绘制 1~2 位数字（3x5 字体，限制在中央 7x7 安全区） */
static void put_number_center(int value, uint8_t r, uint8_t g, uint8_t b, uint8_t br)
{
    char digits[3];
    int n = 0;
    if (value < 0) value = 0;
    if (value > 60) value = 60;
    if (value >= 10) {
        digits[n++] = (char)('0' + value / 10);
        digits[n++] = (char)('0' + value % 10);
    } else {
        digits[n++] = (char)('0' + value);
    }
    int width = n * 3 + (n - 1);
    int x0 = (LED_GRID - width) / 2;
    int y0 = 3;
    for (int i = 0; i < n; i++) {
        int d = digits[i] - '0';
        int dx = x0 + i * 4;
        for (int row = 0; row < 5; row++) {
            uint8_t bits = SW_DIGIT_FONT[d][row];
            for (int col = 0; col < 3; col++) {
                if ((bits & (1u << (2 - col))) == 0) continue;
                int x = dx + col;
                int y = y0 + row;
                if (x < 0 || x >= LED_GRID || y < 0 || y >= LED_GRID) continue;
                int idx = led_map[y][x];
                if (idx < 0) continue;
                ws2812_set_capped(idx, r, g, b, br);
            }
        }
    }
}

void stopwatch_init(stopwatch_ctx_t *s)
{
    ensure_track();
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->bar_visible = true;
    s->bar_idle_t = 0.0f;
    s->idle_ref_x = 0.0f;
    s->idle_ref_y = 0.0f;
    s->wake_rearm = false;
    s->grav_primed = false;
    s->wake_hits = 0;
    s->wake_gap_t = 0.0f;
    /* 统一手势系统：进入秒表先等回中，基准稳定后接受手势 */
    ui_nav_init(&s->nav, true);
}

uint32_t stopwatch_update(stopwatch_ctx_t *s, float dt, const float g_down[3])
{
    return stopwatch_update_ex(s, dt, g_down, NULL);
}

uint32_t stopwatch_update_ex(stopwatch_ctx_t *s, float dt, const float g_down[3],
                             const float accel_g[3])
{
    uint32_t evt = SW_EVT_NONE;
    if (!s || !g_down || dt <= 0.0f) return evt;
    if (dt > 0.25f) dt = 0.25f;   /* 覆盖 5FPS（200ms 帧间隔），低 FPS 档位计时仍按真实时间 */
    s->anim_t += dt;
    if (s->running) {
        s->elapsed_s += dt;
    }

    /* ---- 交互条隐藏时的轻摇唤醒（原始加速度扣除慢速重力后的线性分量） ---- */
    if (accel_g) {
        if (!s->grav_primed) {
            for (int i = 0; i < 3; i++) s->grav_lp[i] = accel_g[i];
            s->grav_primed = true;
            s->wake_hits = 0;
            s->wake_gap_t = SW_WAKE_GAP_S;
        } else {
            float ga = dt / (1.0f + dt);   /* 约 1s 慢速低通，只跟踪重力/零偏 */
            for (int i = 0; i < 3; i++) {
                s->grav_lp[i] += (accel_g[i] - s->grav_lp[i]) * ga;
            }
            if (!s->bar_visible) {
                float lx = accel_g[0] - s->grav_lp[0];
                float ly = accel_g[1] - s->grav_lp[1];
                float lz = accel_g[2] - s->grav_lp[2];
                float lin = sqrtf(lx * lx + ly * ly + lz * lz);
                if (lin > SW_WAKE_SHAKE_G) {
                    if (s->wake_hits == 0 || s->wake_gap_t <= SW_WAKE_GAP_S) {
                        if (s->wake_hits < 255) s->wake_hits++;
                    } else {
                        s->wake_hits = 1;
                    }
                    s->wake_gap_t = 0.0f;
                } else {
                    s->wake_gap_t += dt;
                    if (s->wake_gap_t > SW_WAKE_GAP_S) s->wake_hits = 0;
                }
                if (s->wake_hits >= SW_WAKE_MIN_HITS) {
                    /* 轻摇唤醒：显示交互条，重置统一手势系统并等姿态稳定回中后再启用；
                     * 不归零/不暂停秒表。 */
                    s->bar_visible = true;
                    s->bar_idle_t = 0.0f;
                    s->idle_ref_x = 0.0f;
                    s->idle_ref_y = 0.0f;
                    s->wake_rearm = true;
                    s->wake_hits = 0;
                    s->wake_gap_t = 0.0f;
                    ui_nav_init(&s->nav, true);
                }
            } else {
                s->wake_hits = 0;
                s->wake_gap_t = 0.0f;
            }
        }
    }

    /* ---- 统一手势系统（秒表配置：只响应左右倾斜归零/开始暂停，不启用前推确认；
     *      退出统一由主循环的全局力度摇晃处理） ---- */
    uint32_t nav_flags = UI_NAV_FLAG_NO_CONFIRM;
    if (!s->bar_visible) {
        nav_flags |= UI_NAV_FLAG_BLOCKED | UI_NAV_FLAG_NO_SWIPE;
    }
    uint32_t nevt = ui_nav_update(&s->nav, dt, g_down, &UI_NAV_CFG_STOPWATCH, nav_flags);

    if (s->wake_rearm && ui_nav_ready(&s->nav)) {
        s->wake_rearm = false;
        /* 唤醒真正解锁（已回中）后重新给满 5 秒交互时间，避免刚解锁就被隐藏 */
        s->bar_idle_t = 0.0f;
        s->idle_ref_x = s->nav.x;
        s->idle_ref_y = s->nav.y;
    }

    if (s->bar_visible && !s->wake_rearm && !s->nav.ignore_until_neutral) {
        if (nevt & UI_NAV_EVT_SWIPE_LEFT) {
            s->running = false;
            s->elapsed_s = 0.0f;
            evt |= SW_EVT_RESET;
        } else if (nevt & UI_NAV_EVT_SWIPE_RIGHT) {
            s->running = !s->running;
            evt |= SW_EVT_TOGGLED;
        }
    }

    /* ---- 5 秒无交互自动隐藏交互条并禁用全部手势 ----
     * 这里按“新的倾斜动作/交互事件”计时，不把当前绝对倾角或等待回中状态当成持续活动：
     * 否则秒表放歪一点放 5 秒、或轻摇唤醒后一直没回中，交互条就会永远不隐藏。 */
    if (s->bar_visible) {
        float dx = fabsf(s->nav.x - s->idle_ref_x);
        float dy = fabsf(s->nav.y - s->idle_ref_y);
        bool moved = (dx > SW_ACTIVITY_X) || (dy > SW_ACTIVITY_Y);
        bool active = moved || nevt != 0u || evt != SW_EVT_NONE;
        if (active) {
            s->bar_idle_t = 0.0f;
            s->idle_ref_x = s->nav.x;
            s->idle_ref_y = s->nav.y;
        } else {
            s->bar_idle_t += dt;
        }
        if (s->bar_idle_t >= SW_BAR_HIDE_S) {
            s->bar_visible = false;
            s->bar_idle_t = SW_BAR_HIDE_S;
            s->wake_hits = 0;
            s->wake_gap_t = SW_WAKE_GAP_S;
        }
    }
    return evt;
}

static void stopwatch_draw_content(const stopwatch_ctx_t *s)
{
    /* ---- 中央秒数：1~60，归零显示 0 ---- */
    int sec_show = 0;
    if (s->elapsed_s > 0.0001f) {
        int total = (int)ceilf(s->elapsed_s - 0.0001f);
        if (total < 1) total = 1;
        sec_show = (total - 1) % 60 + 1;
    }
    int minutes = (int)floorf(s->elapsed_s / 60.0f);
    if (minutes < 0) minutes = 0;

    uint8_t dr, dg, db, dbr;
    bool reset_view = (s->elapsed_s <= 0.0001f && !s->running);
    if (reset_view) {
        dr = 0; dg = 153; db = 153; dbr = 190;          /* 归零：标准青 0 */
    } else if (s->running) {
        dr = 153; dg = 153; db = 0; dbr = 255;          /* 运行：标准黄全亮 */
    } else {
        float breath = 0.5f + 0.5f * sinf(s->anim_t * SW_TWO_PI * 0.8f);
        dr = 153; dg = 153; db = 0;
        dbr = (uint8_t)(145.0f + 70.0f * breath);       /* 暂停：黄灯缓慢呼吸 */
    }

    put_number_center(sec_show, dr, dg, db, dbr);

    /* ---- 分钟点：每满 1 分钟亮 1 颗，从最下方左侧沿边框生长 ----
     * 满一圈（s_min_count 颗）后，下一个从最下左侧重新开始叠加下一圈颜色：
     * 青 → 红 → 黄 循环，新一圈逐步覆盖旧一圈，最新一颗最亮。 */
    int n_track = s_min_count;
    if (minutes > 0 && n_track > 0) {
        int full_laps = minutes / n_track;
        int rem = minutes % n_track;
        int newest = (rem > 0) ? (rem - 1) : (n_track - 1);
        bool layered = (full_laps > 0);
        for (int k = 0; k < n_track; k++) {
            int layer;
            if (!layered) {
                if (k >= rem) continue;
                layer = 0;
            } else {
                layer = (k < rem) ? full_laps : (full_laps - 1);
                if (layer < 0) continue;
            }
            const uint8_t *col = SW_MIN_PALETTE[layer % SW_MIN_COLOR_LAYERS];
            uint8_t br;
            if (k == newest) {
                br = s->running ? 255 : 205;
            } else {
                br = s->running ? 210 : 155;
            }
            ws2812_set_capped(s_min_track[k], col[0], col[1], col[2], br);
        }
    }

    /* ---- 交互条（显示时才绘制）：回正只有中上圆点；倾斜超过死区才向对应侧画弧 ---- */
    if (!s->bar_visible) return;

    float x = s->nav.x;
    float absx = fabsf(x);
    bool side_allowed = !s->wake_rearm && !s->nav.ignore_until_neutral;
    float p = 0.0f;
    if (side_allowed && absx > SW_ARC_NEUTRAL) {
        float span = SW_TILT_THRESHOLD - SW_ARC_NEUTRAL;
        p = clampf((absx - SW_ARC_NEUTRAL) / span, 0.0f, 1.0f);
    }

    if (p <= 0.001f) {
        /* 水平：只有中上圆点（白色），左右两侧不亮、不偏向任何一边 */
        ws2812_set_capped(SW_TOP_LED_IDX, 63, 63, 63, 255);
        return;
    }

    /* 中上圆点保留稍暗作为基准；圆弧从其旁边向倾斜侧延伸 */
    ws2812_set_capped(SW_TOP_LED_IDX, 63, 63, 63, 170);
    const uint8_t *path = (x < 0.0f) ? SW_ARC_LEFT : SW_ARC_RIGHT;
    bool hit = (p >= 0.999f);
    int n_arc = (int)(p * (float)(SW_ARC_LEN - 1) + 0.999f);
    if (n_arc > SW_ARC_LEN - 1) n_arc = SW_ARC_LEN - 1;
    float pulse = 0.5f + 0.5f * sinf(s->anim_t * SW_TWO_PI * 5.0f);
    for (int i = 0; i < n_arc; i++) {
        if (hit) {
            ws2812_set_capped(path[i], 153, 153, 0, (uint8_t)(195.0f + 60.0f * pulse));
        } else if (i == n_arc - 1) {
            ws2812_set_capped(path[i], 0, 153, 153, 255);
        } else {
            ws2812_set_capped(path[i], 0, 153, 153, 190);
        }
    }
    if (hit) {
        ws2812_set_capped(path[SW_ARC_LEN - 1], 153, 153, 0,
                          (uint8_t)(205.0f + 50.0f * pulse));
    }
}

void stopwatch_draw(const stopwatch_ctx_t *s)
{
    ensure_track();
    ws2812_clear();
    if (!s) return;
    stopwatch_draw_content(s);
}