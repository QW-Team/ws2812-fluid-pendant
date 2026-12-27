#include "render.h"
#include <math.h>
#include <string.h>
#include "led_map.h"
#include "render_spiral.h"
#include "ws2812.h"
#include "fluid_color.h"

/* 流体颜色使用连续色相轮 0..255（fluid_color.h），不再使用 10 个离散固定色；
 * 驱动层 ws2812_set_capped() 按 WS2812 上限等比限幅，保持色相不变。
 *
 * 三种显示样式（敲三下循环 1→2→3）：
 *   1 默认：所有亮灯同一颜色/亮度（零额外计算，保持原手感与性能）；
 *   2 压力变亮：渲染层临时统计 13x13 密度场近似局部压力，普通区域约 55% 亮度，
 *     挤压/贴壁/浪峰处平滑升到 100% 亮度（不改 SIM_STIFFNESS，不影响流体仿真）；
 *   3 白色浪花：粒子速度超过按编号错开的阈值后泛白，挤压区额外加成，
 *     形成随流体移动的白色浪花；静止时速度为 0，不会出现白点。 */

#define CELL_TOTAL (DISPLAY_COLS * DISPLAY_ROWS)

/* 与菜单保持一致 3x5 数字字模，用于居中 FPS 叠加 */
static const uint8_t FPS_DIGIT_FONT[10][5] = {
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

static uint8_t normalize_style(uint8_t style)
{
    if (style < FLUID_STYLE_MIN || style > FLUID_STYLE_MAX) return FLUID_STYLE_DEFAULT;
    return style;
}

static float clampf_local(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* 整数指数平滑：差值为 1 时也保证至少走 1，避免小数截断后永远停在旧值 */
static uint8_t smooth_u8(uint8_t cur, uint8_t target, float alpha)
{
    if (cur == target) return cur;
    int diff = (int)target - (int)cur;
    int step = (int)((float)diff * alpha);
    if (step == 0) step = (diff > 0) ? 1 : -1;
    int v = (int)cur + step;
    if (v < 0) v = 0; else if (v > 255) v = 255;
    return (uint8_t)v;
}

void fluid_render_init(fluid_render_t *r)
{
    memset(r, 0, sizeof(*r));
    r->color_idx = FLUID_HUE_DEFAULT;
    r->brightness = 255;
    r->style = FLUID_STYLE_DEFAULT;
    r->style_applied = 0;   /* 首帧按新样式清一次平滑状态 */
}

/* 找离粒子最近的空闲可见灯：
 * 用按距离排序的静态偏移表 LED_SPIRAL 从目标格向外扫，第一颗合法且未占用的灯即最近灯；
 * 常规情况第一项 (0,0) 命中直接返回，密集堆积/隐藏缓冲格才会多查几个偏移，
 * 避免每帧遍历 97 灯与浮点距离计算（旧版会拖慢主循环导致流体发卡）。 */
static bool assign_particle_led(const fluid_sim_t *s, int p, int assigned,
                                uint8_t *used, int *out_dx, int *out_dy)
{
    const float inv = 1.0f / SIM_SPACING;
    float gx = s->pos[2 * p] * inv;
    float gy = s->pos[2 * p + 1] * inv;
    int sx = (int)gx;
    int sy = (int)gy;
    if (sx < 0) sx = 0; else if (sx >= SIM_CELL_NUM_X) sx = SIM_CELL_NUM_X - 1;
    if (sy < 0) sy = 0; else if (sy >= SIM_CELL_NUM_Y) sy = SIM_CELL_NUM_Y - 1;
    int tdx = sx - SIM_DISPLAY_OFFSET_X;
    int tdy = sy - SIM_DISPLAY_OFFSET_Y;
    int cdx = tdx < 0 ? 0 : (tdx >= DISPLAY_COLS ? DISPLAY_COLS - 1 : tdx);
    int cdy = tdy < 0 ? 0 : (tdy >= DISPLAY_ROWS ? DISPLAY_ROWS - 1 : tdy);

    /* 97 颗可见灯已全部占用（粒子数 >97）：共享离粒子最近的可见灯，不丢粒子 */
    if (assigned >= LED_COUNT) {
        for (int k = 0; k < LED_SPIRAL_COUNT; k++) {
            int nx = cdx + LED_SPIRAL[k][0];
            int ny = cdy + LED_SPIRAL[k][1];
            if ((unsigned)nx >= DISPLAY_COLS || (unsigned)ny >= DISPLAY_ROWS) continue;
            if (led_map[ny][nx] < 0) continue;
            *out_dx = nx;
            *out_dy = ny;
            return true;
        }
        return false;
    }

    for (int k = 0; k < LED_SPIRAL_COUNT; k++) {
        int nx = cdx + LED_SPIRAL[k][0];
        int ny = cdy + LED_SPIRAL[k][1];
        if ((unsigned)nx >= DISPLAY_COLS || (unsigned)ny >= DISPLAY_ROWS) continue;
        if (led_map[ny][nx] < 0) continue;
        int ti = ny * DISPLAY_COLS + nx;
        if (used[ti]) continue;
        used[ti] = 1;
        *out_dx = nx;
        *out_dy = ny;
        return true;
    }
    return false;
}

/* 与 sand_sim.c 的 density_update 相同核函数，只做渲染层局部压力估计（不写 s->density，
 * 也不参与受力/密度修正），用 169 个 float 的临时场获得平滑的挤压分布。 */
static void compute_density_field(const fluid_sim_t *s, float dens[SIM_CELL_COUNT])
{
    memset(dens, 0, sizeof(float) * SIM_CELL_COUNT);
    const float h = SIM_SPACING;
    const float h1 = 1.0f / SIM_SPACING;
    const float h2 = 0.5f * SIM_SPACING;
    for (int i = 0; i < s->num_particles; i++) {
        float x = s->pos[2 * i];
        float y = s->pos[2 * i + 1];
        if (x < h) x = h;
        if (x > (SIM_CELL_NUM_X - 1) * h) x = (SIM_CELL_NUM_X - 1) * h;
        if (y < h) y = h;
        if (y > (SIM_CELL_NUM_Y - 1) * h) y = (SIM_CELL_NUM_Y - 1) * h;
        int x0 = (int)((x - h2) * h1);
        int y0 = (int)((y - h2) * h1);
        if (x0 < 0) x0 = 0; else if (x0 > SIM_CELL_NUM_X - 2) x0 = SIM_CELL_NUM_X - 2;
        if (y0 < 0) y0 = 0; else if (y0 > SIM_CELL_NUM_Y - 2) y0 = SIM_CELL_NUM_Y - 2;
        float tx = ((x - h2) - (float)x0 * h) * h1;
        float ty = ((y - h2) - (float)y0 * h) * h1;
        float sx = 1.0f - tx;
        float sy = 1.0f - ty;
        dens[SIM_IDX(x0, y0)]         += sx * sy;
        dens[SIM_IDX(x0 + 1, y0)]     += tx * sy;
        dens[SIM_IDX(x0 + 1, y0 + 1)] += tx * ty;
        dens[SIM_IDX(x0, y0 + 1)]     += sx * ty;
    }
}

/* 局部密度 → 样式2 目标相对亮度（0..255） */
static uint8_t pressure_target_br(float d)
{
    float p = (d - FLUID_PRESSURE_D0) / (FLUID_PRESSURE_D1 - FLUID_PRESSURE_D0);
    p = clampf_local(p, 0.0f, 1.0f);
    float f = FLUID_PRESSURE_MIN_BR + (1.0f - FLUID_PRESSURE_MIN_BR) * p;
    return (uint8_t)(f * 255.0f + 0.5f);
}

/* 每颗粒子按编号错开白色浪花阈值（0..255 速度量化单位），避免整片同时变白 */
static int foam_threshold_q(int p)
{
    uint32_t h = (((uint32_t)p * 2654435761u) + 0x9E3779B9u) >> 24;   /* 0..255 伪随机 */
    return FLUID_FOAM_THR_MIN_Q + (int)((h * (uint32_t)FLUID_FOAM_THR_SPAN_Q + 127u) / 255u);
}

/* 居中 FPS 叠加：只标出数字绿色点（与菜单数值页 UI_GREEN 一致 0,204,0）；数字以外的灯继续保持流体画面，不留黑边不遮罩 */
static void prepare_fps_overlay(uint16_t fps, uint8_t digit_on[CELL_TOTAL])
{
    memset(digit_on, 0, CELL_TOTAL);
    int f = (int)fps;
    if (f < 0) f = 0; else if (f > 999) f = 999;
    char digits[3];
    int n;
    if (f >= 100) {
        n = 3;
        digits[0] = (char)('0' + f / 100);
        digits[1] = (char)('0' + (f / 10) % 10);
        digits[2] = (char)('0' + f % 10);
    } else if (f >= 10) {
        n = 2;
        digits[0] = (char)('0' + f / 10);
        digits[1] = (char)('0' + f % 10);
    } else {
        n = 1;
        digits[0] = (char)('0' + f);
    }
    int width = n * 3 + (n - 1);
    int x0 = (DISPLAY_COLS - width) / 2;
    /* 数字高 5 行，垂直居中在 y=3..7；不再生成周围黑边 */
    for (int i = 0; i < n; i++) {
        int d = digits[i] - '0';
        int dx = x0 + i * 4;
        for (int row = 0; row < 5; row++) {
            uint8_t bits = FPS_DIGIT_FONT[d][row];
            int y = 3 + row;
            if (y < 0 || y >= DISPLAY_ROWS) continue;
            for (int col = 0; col < 3; col++) {
                if ((bits & (1u << (2 - col))) == 0) continue;
                int x = dx + col;
                if (x < 0 || x >= DISPLAY_COLS) continue;
                digit_on[y * DISPLAY_COLS + x] = 1;
            }
        }
    }
}

void fluid_render_frame(const fluid_sim_t *s, fluid_render_t *r)
{
    uint8_t fluid_col[3];
    fluid_hue_rgb(r->color_idx, fluid_col);

    uint8_t style = normalize_style(r->style);
    r->style = style;
    if (style != r->style_applied) {
        memset(r->cell_pressure, 0, sizeof(r->cell_pressure));
        memset(r->cell_foam, 0, sizeof(r->cell_foam));
        r->style_applied = style;
    }

    bool need_density = (style == FLUID_STYLE_PRESSURE || style == FLUID_STYLE_FOAM);
    if (need_density) {
        compute_density_field(s, r->density);
    }

    uint8_t fps_digit[CELL_TOTAL];
    if (r->fps_show) {
        prepare_fps_overlay(r->fps_value, fps_digit);
    }

    ws2812_clear();

    uint8_t raw_on[CELL_TOTAL];
    uint8_t used[CELL_TOTAL];
    uint8_t raw_speed_q[CELL_TOTAL];
    uint8_t raw_thr_q[CELL_TOTAL];
    memset(raw_on, 0, sizeof(raw_on));
    memset(used, 0, sizeof(used));
    memset(raw_speed_q, 0, sizeof(raw_speed_q));
    memset(raw_thr_q, 0, sizeof(raw_thr_q));

    int assigned = 0;
    for (int p = 0; p < s->num_particles; p++) {
        int dx = 0, dy = 0;
        if (assign_particle_led(s, p, assigned, used, &dx, &dy)) {
            if (assigned < LED_COUNT) assigned++;
            int ti = dy * DISPLAY_COLS + dx;
            raw_on[ti] = 1;
            if (style == FLUID_STYLE_FOAM) {
                float vx = s->vel[2 * p];
                float vy = s->vel[2 * p + 1];
                float sp = sqrtf(vx * vx + vy * vy);
                int q = (int)(sp * (255.0f / FLUID_FOAM_SPEED_FULL) + 0.5f);
                if (q > 255) q = 255;
                /* 粒子数 >97 时多颗粒子共享同一灯：保留速度最快（浪花最强）的一颗 */
                if (q >= (int)raw_speed_q[ti]) {
                    raw_speed_q[ti] = (uint8_t)q;
                    raw_thr_q[ti] = (uint8_t)foam_threshold_q(p);
                }
            }
        }
    }

    for (int dy = 0; dy < DISPLAY_ROWS; dy++) {
        for (int dx = 0; dx < DISPLAY_COLS; dx++) {
            int idx = led_map[dy][dx];
            if (idx < 0) {
                continue;
            }

            /* 灯珠级时间确认（纯时间滤波，不加余晖/拖尾）：
             * 单颗灯亮/灭必须连续 LED_DEBOUNCE_FRAMES 帧一致才真正切换。
             * 粒子在分配灯珠边界附近亚像素级来回抖动时，原始占位会隔帧翻转，
             * 3 帧确认直接忽略这种瞬态；真实流动过渡仅延迟约 20~30ms。 */
            int i = dy * DISPLAY_COLS + dx;
            bool raw = raw_on[i] != 0;
            if (raw == (r->cell_on[i] != 0)) {
                r->cell_pending[i] = raw ? 1 : 0;
                r->cell_streak[i] = 0;
            } else if ((raw ? 1 : 0) == r->cell_pending[i]) {
                r->cell_streak[i]++;
                if (r->cell_streak[i] >= LED_DEBOUNCE_FRAMES) {
                    r->cell_on[i] = raw ? 1 : 0;
                    r->cell_streak[i] = 0;
                }
            } else {
                r->cell_pending[i] = raw ? 1 : 0;
                r->cell_streak[i] = 1;
            }

            bool on = r->cell_on[i] != 0;
            uint8_t lr = 0, lg = 0, lb = 0;
            uint8_t lbr = r->brightness;

            if (style == FLUID_STYLE_PRESSURE) {
                if (on) {
                    int sim_i = SIM_IDX(dx + SIM_DISPLAY_OFFSET_X, dy + SIM_DISPLAY_OFFSET_Y);
                    uint8_t target = pressure_target_br(r->density[sim_i]);
                    uint8_t cur = r->cell_pressure[i];
                    if (cur == 0) cur = target;   /* 首次点亮/切样式直接到位，不先暗一下 */
                    else cur = smooth_u8(cur, target, FLUID_PRESSURE_ALPHA);
                    r->cell_pressure[i] = cur;
                    lr = fluid_col[0];
                    lg = fluid_col[1];
                    lb = fluid_col[2];
                    lbr = (uint8_t)(((uint32_t)r->brightness * (uint32_t)cur + 127u) / 255u);
                } else {
                    r->cell_pressure[i] = 0;
                }
            } else if (style == FLUID_STYLE_FOAM) {
                if (on) {
                    int sim_i = SIM_IDX(dx + SIM_DISPLAY_OFFSET_X, dy + SIM_DISPLAY_OFFSET_Y);
                    float d = r->density[sim_i];
                    float dp = clampf_local((d - 0.90f) / 0.55f, 0.0f, 1.0f);
                    int qeff = (int)raw_speed_q[i] +
                               (int)(dp * (float)FLUID_FOAM_PRESSURE_BOOST_Q + 0.5f);
                    int thr = (raw_thr_q[i] != 0) ? (int)raw_thr_q[i] : 256;
                    int target = 0;
                    if (qeff > thr) {
                        target = (qeff - thr) * 255 / FLUID_FOAM_RAMP_Q;
                        if (target > 255) target = 255;
                    }
                    uint8_t cur = smooth_u8(r->cell_foam[i], (uint8_t)target, FLUID_FOAM_ALPHA);
                    r->cell_foam[i] = cur;
                    float f = (float)cur / 255.0f;
                    if (f >= FLUID_FOAM_WHITE_THRESH) {
                        lr = 255; lg = 255; lb = 255;
                    } else {
                        lr = (uint8_t)((float)fluid_col[0] + (255.0f - (float)fluid_col[0]) * f);
                        lg = (uint8_t)((float)fluid_col[1] + (255.0f - (float)fluid_col[1]) * f);
                        lb = (uint8_t)((float)fluid_col[2] + (255.0f - (float)fluid_col[2]) * f);
                    }
                } else {
                    r->cell_foam[i] = 0;
                }
            } else {
                if (on) {
                    lr = fluid_col[0];
                    lg = fluid_col[1];
                    lb = fluid_col[2];
                }
            }

            /* 居中 FPS 叠加：只覆盖数字点亮的像素为绿色，其余灯保留流体/浪花原样 */
            if (r->fps_show && fps_digit[i]) {
                lr = 0; lg = 204; lb = 0;
                lbr = r->brightness;
            }
            ws2812_set_capped(idx, lr, lg, lb, lbr);
        }
    }
}