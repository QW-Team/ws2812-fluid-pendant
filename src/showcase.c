#include "showcase.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "sim_config.h"
#include "led_map.h"
#include "ws2812.h"

#define PI_F   3.14159265358979f
#define TAU_F  6.28318530717959f
#define DAY_MS 86400000.0

static inline float clamp01(float x)
{
    return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
}

static inline float wrap01(float x)
{
    x -= floorf(x);
    return x;
}

static inline float lerpf(float a, float b, float t)
{
    return a + (b - a) * t;
}

static inline uint32_t hash_u32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

static inline float hash_f(int i, uint32_t seed)
{
    return (float)(hash_u32((uint32_t)i * 2654435761U + seed) & 0xFFFFFFU) / 16777215.0f;
}

/* 统一走 set_capped，遵守 WS2812 电流上限与设置页全局亮度 */
static inline void put_rgb(int idx, uint8_t r, uint8_t g, uint8_t b)
{
    ws2812_set_capped(idx, r, g, b, 255);
}

/* 二维值噪声 0..1（双线性 + smoothstep） */
static float vnoise(float x, float y, uint32_t seed)
{
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float fx = x - (float)ix, fy = y - (float)iy;
    float u = fx * fx * (3.0f - 2.0f * fx);
    float v = fy * fy * (3.0f - 2.0f * fy);
    float a = hash_f(ix,       seed + (uint32_t)iy * 7919U);
    float b = hash_f(ix + 1,   seed + (uint32_t)iy * 7919U);
    float c = hash_f(ix,       seed + (uint32_t)(iy + 1) * 7919U);
    float d = hash_f(ix + 1,   seed + (uint32_t)(iy + 1) * 7919U);
    return lerpf(lerpf(a, b, u), lerpf(c, d, u), v);
}

static float fbm(float x, float y, int octaves, uint32_t seed)
{
    float sum = 0.0f, amp = 0.5f, norm = 0.0f;
    for (int o = 0; o < octaves; o++) {
        sum += amp * vnoise(x, y, seed + (uint32_t)o * 131U);
        norm += amp;
        x *= 2.03f;
        y *= 2.03f;
        amp *= 0.5f;
    }
    return sum / norm;
}

/* HSV -> RGB, h 任意(内部回绕), s/v 0..1 */
static void hsv2rgb(float h, float s, float v, uint8_t *r, uint8_t *g, uint8_t *b)
{
    h = wrap01(h);
    s = clamp01(s);
    v = clamp01(v);
    float hh = h * 6.0f;
    int i = (int)hh;
    float f = hh - (float)i;
    float p = v * (1.0f - s);
    float q = v * (1.0f - s * f);
    float t = v * (1.0f - s * (1.0f - f));
    float rr, gg, bb;
    switch (i % 6) {
    case 0: rr = v; gg = t; bb = p; break;
    case 1: rr = q; gg = v; bb = p; break;
    case 2: rr = p; gg = v; bb = t; break;
    case 3: rr = p; gg = q; bb = v; break;
    case 4: rr = t; gg = p; bb = v; break;
    default: rr = v; gg = p; bb = q; break;
    }
    *r = (uint8_t)(rr * 255.0f + 0.5f);
    *g = (uint8_t)(gg * 255.0f + 0.5f);
    *b = (uint8_t)(bb * 255.0f + 0.5f);
}

static inline void put_hsv(int idx, float h, float s, float v)
{
    uint8_t r, g, b;
    hsv2rgb(h, s, v, &r, &g, &b);
    put_rgb(idx, r, g, b);
}

/* ================= 指针时钟（经典单像素指针表盘） ================= */

#define CLK_MAX_SLOTS 40
#define CLK_HOUR_LEN_F 2.8f
#define CLK_MIN_LEN_F  4.3f

typedef struct {
    int8_t idx;
    float  ang;
} clk_slot_t;

static double  s_clock_ms = 0.0;
static clk_slot_t s_clk_slots[CLK_MAX_SLOTS];
static int     s_clk_n = 0;
static uint8_t s_clk_tick[CLK_MAX_SLOTS];

static float clk_angle(const led_geo_t *g)
{
    float a = atan2f(g->dx, -g->dy);
    if (a < 0.0f) a += TAU_F;
    return a;
}

static float clk_angle_diff(float a, float b)
{
    float d = a - b;
    while (d > PI_F) d -= TAU_F;
    while (d < -PI_F) d += TAU_F;
    return fabsf(d);
}

static int clk_find_slot(float ang)
{
    int best = 0;
    float bd = 1e9f;
    for (int i = 0; i < s_clk_n; i++) {
        float d = clk_angle_diff(s_clk_slots[i].ang, ang);
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    return best;
}

static void clk_draw_line(int x0, int y0, int x1, int y1,
                          uint8_t r, uint8_t g, uint8_t b)
{
    int dx = abs(x1 - x0);
    int dy = abs(y1 - y0);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;
    for (;;) {
        if (x0 >= 0 && x0 < LED_GRID && y0 >= 0 && y0 < LED_GRID) {
            int idx = led_map[y0][x0];
            if (idx >= 0) put_rgb(idx, r, g, b);
        }
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx)  { err += dx; y0 += sy; }
    }
}

static void clk_draw_hand(float ang, float len, uint8_t r, uint8_t g, uint8_t b)
{
    const int cx = LED_GRID / 2, cy = LED_GRID / 2;
    int ex = cx + (int)lroundf(len * sinf(ang));
    int ey = cy - (int)lroundf(len * cosf(ang));
    if (ex < 0) ex = 0;
    if (ex >= LED_GRID) ex = LED_GRID - 1;
    if (ey < 0) ey = 0;
    if (ey >= LED_GRID) ey = LED_GRID - 1;
    clk_draw_line(cx, cy, ex, ey, r, g, b);
}

static void clock_setup(void)
{
    int h = 12, m = 0, s = 0;
    if (sscanf(__TIME__, "%d:%d:%d", &h, &m, &s) != 3) {
        h = 12;
        m = 0;
        s = 0;
    }
    s_clock_ms = (double)(((h % 24) * 3600 + (m % 60) * 60 + (s % 60)) % 86400) * 1000.0;

    s_clk_n = 0;
    memset(s_clk_tick, 0, sizeof(s_clk_tick));
    for (int i = 0; i < LED_COUNT; i++) {
        if (led_geo[i].r >= 4.95f && s_clk_n < CLK_MAX_SLOTS) {
            s_clk_slots[s_clk_n].idx = (int8_t)i;
            s_clk_slots[s_clk_n].ang = clk_angle(&led_geo[i]);
            s_clk_n++;
        }
    }
    /* 按相对 12 点顺时针角度插入排序 */
    for (int i = 1; i < s_clk_n; i++) {
        clk_slot_t key = s_clk_slots[i];
        int j = i - 1;
        while (j >= 0 && s_clk_slots[j].ang > key.ang) {
            s_clk_slots[j + 1] = s_clk_slots[j];
            j--;
        }
        s_clk_slots[j + 1] = key;
    }
    /* 外圈 12 个整点刻度：12/3/6/9 为主刻度 */
    for (int hr = 0; hr < 12; hr++) {
        int k = clk_find_slot((float)hr * TAU_F / 12.0f);
        s_clk_tick[k] = (hr % 3 == 0) ? 2 : 1;
    }
}

static void fx_clock(float t, float dt)
{
    (void)t;
    (void)dt;
    /* 1. 外圈 12 个整点刻度（秒针经过时被秒点覆盖） */
    for (int k = 0; k < s_clk_n; k++) {
        if (s_clk_tick[k] == 2) put_rgb(s_clk_slots[k].idx, 0, 0, 153);
        else if (s_clk_tick[k] == 1) put_rgb(s_clk_slots[k].idx, 0, 0, 60);
    }

    /* 2. 三根针角度（秒带毫秒平滑扫秒） */
    double sec_total = s_clock_ms / 1000.0;
    float sec = (float)fmod(sec_total, 60.0);
    float min = (float)fmod(sec_total / 60.0, 60.0);
    float hr  = (float)fmod(sec_total / 3600.0, 12.0);
    float a_hr  = hr * TAU_F / 12.0f;
    float a_min = min * TAU_F / 60.0f;
    float a_sec = sec * TAU_F / 60.0f;

    /* 3. 分针先画、时针后画盖在上面 */
    clk_draw_hand(a_min, CLK_MIN_LEN_F, 0, 153, 153);
    clk_draw_hand(a_hr, CLK_HOUR_LEN_F, 153, 90, 0);

    /* 4. 秒针：外圈一颗红色亮点 */
    if (s_clk_n > 0) {
        int si = clk_find_slot(a_sec);
        put_rgb(s_clk_slots[si].idx, 153, 0, 0);
    }

    /* 5. 圆心白色轴点 */
    int center = led_map[LED_GRID / 2][LED_GRID / 2];
    if (center >= 0) put_rgb(center, 63, 63, 63);
}

/* ================= 其余 12 个灯效（与旧 ws2812-test 一致） ================= */

/* 01 彩虹旋转 */
static void fx_rainbow(float t, float dt)
{
    (void)dt;
    for (int i = 0; i < LED_COUNT; i++) {
        const led_geo_t *g = &led_geo[i];
        float hue = g->theta + t * 0.12f + g->r * 0.10f;
        float v = 0.62f + 0.38f * sinf(g->r * 3.6f - t * 3.2f);
        v *= (0.55f + 0.45f * (1.0f - g->r / 5.4f));
        put_hsv(i, hue, 0.95f, v);
    }
}

/* 02 雷达扫描 */
static void fx_radar(float t, float dt)
{
    (void)dt;
    float beam = wrap01(t * 0.28f);
    for (int i = 0; i < LED_COUNT; i++) {
        const led_geo_t *g = &led_geo[i];
        float behind = wrap01(beam - g->theta);
        float I = 0.0f;
        if (behind < 0.24f) {
            float k = 1.0f - behind / 0.24f;
            I = k * k;
        }
        float gr = 0.5f + 0.5f * sinf(g->r * 7.0f);
        float base = 0.035f + 0.055f * gr * gr * gr * gr;
        put_hsv(i, 0.36f, 0.80f, I + base);
    }
}

/* 03 中心涟漪 */
static void fx_ripple(float t, float dt)
{
    (void)dt;
    for (int i = 0; i < LED_COUNT; i++) {
        const led_geo_t *g = &led_geo[i];
        float v = 0.0f, hue = 0.52f;
        for (int k = 0; k < 3; k++) {
            float rad = fmodf(t * 1.7f + (float)k * 2.0f, 6.0f);
            float d = fabsf(g->r - rad);
            if (d < 0.90f) {
                float kk = 1.0f - d / 0.90f;
                float I = kk * kk * (1.0f - rad / 7.0f);
                if (I > v) {
                    v = I;
                    hue = 0.50f + 0.12f * rad;
                }
            }
        }
        if (v > 0.004f) {
            put_hsv(i, hue, 0.75f, v * 1.35f);
        } else {
            put_rgb(i, 0, 2, 6);
        }
    }
}

/* 04 熔岩火焰（展示模式里的旧灯效；独立“火焰模拟”用 flame.c 热场模拟） */
static void fx_fire(float t, float dt)
{
    (void)dt;
    for (int i = 0; i < LED_COUNT; i++) {
        const led_geo_t *g = &led_geo[i];
        float n = fbm(g->dx * 0.42f + 11.3f, g->dy * 0.42f - t * 1.4f + 7.7f, 3, 0xA341U);
        float heat = 1.0f - g->r / 6.2f;
        float f = clamp01((n * 1.5f - 0.22f) * (0.35f + heat * 1.15f) + (heat - 0.5f) * 0.25f);
        if (f < 0.03f) {
            put_rgb(i, 0, 0, 0);
            continue;
        }
        float hue = 0.015f + 0.115f * f;
        float sat = 1.0f - 0.60f * clamp01((f - 0.55f) / 0.45f);
        put_hsv(i, hue, sat, f * 1.15f);
    }
}

/* 05 等离子 */
static void fx_plasma(float t, float dt)
{
    (void)dt;
    for (int i = 0; i < LED_COUNT; i++) {
        const led_geo_t *g = &led_geo[i];
        float v = sinf(g->dx * 0.85f + t * 1.3f)
                + sinf(g->dy * 0.85f - t * 1.1f)
                + sinf(g->r * 1.25f - t * 1.9f);
        float hue = v / 6.0f + 0.58f + t * 0.02f;
        float val = 0.55f + 0.45f * sinf(v * 1.4f + t * 0.8f);
        put_hsv(i, hue, 0.85f, val);
    }
}

/* 06 呼吸灯 */
static void fx_breath(float t, float dt)
{
    (void)dt;
    float b = 0.5f - 0.5f * cosf(t * 1.7f);
    b = b * b * (3.0f - 2.0f * b);
    float hue = t * 0.06f;
    for (int i = 0; i < LED_COUNT; i++) {
        const led_geo_t *g = &led_geo[i];
        float k = b * (0.68f + 0.32f * (1.0f - g->r / 5.4f));
        put_hsv(i, hue, 0.85f, k);
    }
}

/* 07 螺旋星云 */
static void fx_spiral(float t, float dt)
{
    (void)dt;
    for (int i = 0; i < LED_COUNT; i++) {
        const led_geo_t *g = &led_geo[i];
        float a = 0.5f + 0.5f * cosf(g->theta * TAU_F * 2.0f - g->r * 1.45f - t * 3.0f);
        float s = a * a * a * a;
        float fade = 1.0f - 0.55f * (g->r / 5.4f);
        float hue = g->theta + t * 0.15f + g->r * 0.04f;
        put_hsv(i, hue, 0.92f, s * fade * 1.15f);
    }
}

/* 08 双彗星 */
static void fx_comet(float t, float dt)
{
    (void)dt;
    for (int i = 0; i < LED_COUNT; i++) {
        const led_geo_t *g = &led_geo[i];
        float best = 0.0f, hue = 0.55f;
        for (int k = 0; k < 2; k++) {
            float head = wrap01(t * 0.35f + (float)k * 0.5f);
            float behind = wrap01(head - g->theta);
            float dr = g->r - 4.35f;
            float radial = expf(-(dr * dr) / 1.5f);
            float I = expf(-behind * 8.0f) * radial;
            if (I > best) {
                best = I;
                hue = (k == 0) ? 0.55f : 0.07f;
            }
        }
        if (best > 0.01f) put_hsv(i, hue, 0.82f, best * 1.25f);
    }
}

/* 09 星空闪烁 */
static void fx_starfield(float t, float dt)
{
    (void)dt;
    for (int i = 0; i < LED_COUNT; i++) {
        float h1 = hash_f(i * 3 + 1, 0x1234U);
        float h2 = hash_f(i * 7 + 5, 0x5678U);
        float h3 = hash_f(i * 11 + 9, 0x9ABCU);
        float speed = 0.6f + 1.8f * h2;
        float tw = 0.5f + 0.5f * sinf(t * speed + h1 * TAU_F);
        float I = powf(tw, 6.0f);
        float amb = 0.08f * powf(0.5f + 0.5f * sinf(t * 0.8f + h3 * TAU_F), 2.0f);
        I = clamp01(I + amb);
        float hue = (h3 > 0.78f) ? 0.09f : (0.55f + 0.24f * (h3 - 0.5f));
        float sat = 0.25f + 0.35f * h1;
        put_hsv(i, hue, sat, I);
    }
}

/* 10 烟花爆炸 */
static void fx_fireworks(float t, float dt)
{
    (void)dt;
    const int NB = 3;
    const float period = 1.8f;
    for (int i = 0; i < LED_COUNT; i++) {
        const led_geo_t *g = &led_geo[i];
        float fr = 0.0f, fg = 0.0f, fb = 0.0f;
        for (int k = 0; k < NB; k++) {
            float cyc = t / period + (float)k / (float)NB;
            float bid = floorf(cyc);
            float age = (cyc - bid) * period;
            int id = (int)bid * 17 + k * 31;
            float rndA = hash_f(id, 0x1111U);
            float rndR = hash_f(id + 5, 0x2222U);
            float ang = rndA * TAU_F;
            float cr = 1.0f + 2.2f * rndR;
            float cx = cosf(ang) * cr, cy = sinf(ang) * cr;
            float ddx = g->dx - cx, ddy = g->dy - cy;
            float d = sqrtf(ddx * ddx + ddy * ddy);
            float rad = age * 3.4f;
            float w = 0.55f + 0.25f * age;
            float dr = d - rad;
            float ring = expf(-(dr * dr) / (w * w));
            float I = ring * expf(-age * 1.9f);
            if (I < 0.01f) continue;
            uint8_t r, gg, b;
            hsv2rgb(rndA + 0.12f + (float)k * 0.3f, 0.72f, clamp01(I * 1.3f), &r, &gg, &b);
            if ((float)r > fr) fr = (float)r;
            if ((float)gg > fg) fg = (float)gg;
            if ((float)b > fb) fb = (float)b;
        }
        put_rgb(i, (uint8_t)fr, (uint8_t)fg, (uint8_t)fb);
    }
}

/* 11 逐颗自检：按灯链索引 0->96 顺序跑动带彩虹拖尾 */
static void fx_chase(float t, float dt)
{
    (void)dt;
    int pos = ((int)(t * 14.0f)) % LED_COUNT;
    for (int i = 0; i < LED_COUNT; i++) {
        int d = (pos - i + LED_COUNT) % LED_COUNT;
        if (i == pos) {
            put_rgb(i, 153, 145, 0);        /* 头部亮点（双色通道，避免三色混合被压暗） */
        } else if (d < 9) {
            float k = 1.0f - (float)d / 9.0f;
            put_hsv(i, (float)i / (float)LED_COUNT, 0.95f, k * k);
        }
    }
}

/* 12 色轮 */
static void fx_colorwheel(float t, float dt)
{
    (void)dt;
    for (int i = 0; i < LED_COUNT; i++) {
        const led_geo_t *g = &led_geo[i];
        float v = 0.55f + 0.45f * sinf(g->r * 2.4f - t * 3.0f);
        put_hsv(i, g->theta + t * 0.03f, 0.95f, v);
    }
}

/* ================= 灯效表 ================= */

typedef void (*showcase_render_fn)(float t, float dt);
static const showcase_render_fn SHOWCASE_FX[SHOWCASE_EFFECT_COUNT] = {
    fx_clock,
    fx_rainbow,
    fx_radar,
    fx_ripple,
    fx_fire,
    fx_plasma,
    fx_breath,
    fx_spiral,
    fx_comet,
    fx_starfield,
    fx_fireworks,
    fx_chase,
    fx_colorwheel,
};

void showcase_init(showcase_ctx_t *s)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->effect = 0;
    s->t = 0.0f;
    ui_nav_init(&s->nav, true);
    clock_setup();
}


uint32_t showcase_update(showcase_ctx_t *s, float dt, const float g_down[3])
{
    uint32_t evt = SHOW_EVT_NONE;
    if (!s || !g_down || dt <= 0.0f) return evt;
    if (dt > 0.25f) dt = 0.25f;   /* 覆盖 5FPS（200ms 帧间隔） */

    s->t += dt;
    /* 指针时钟后台持续走时（与旧版一致） */
    s_clock_ms += (double)dt * 1000.0;
    while (s_clock_ms >= DAY_MS) s_clock_ms -= DAY_MS;
    while (s_clock_ms < 0.0) s_clock_ms += DAY_MS;

    /* 统一手势系统：左右滑动切换灯效（无前推确认），进入先等回中 */
    uint32_t nevt = ui_nav_update(&s->nav, dt, g_down, &UI_NAV_CFG_DEFAULT,
                                  UI_NAV_FLAG_NO_CONFIRM);
    int dir = 0;
    if (nevt & UI_NAV_EVT_SWIPE_RIGHT) dir = +1;
    else if (nevt & UI_NAV_EVT_SWIPE_LEFT) dir = -1;
    if (dir != 0) {
        s->effect = (s->effect + dir + SHOWCASE_EFFECT_COUNT) % SHOWCASE_EFFECT_COUNT;
        s->t = 0.0f;
        evt |= SHOW_EVT_CHANGED;
    }
    return evt;
}

void showcase_draw(const showcase_ctx_t *s)
{
    ws2812_clear();
    if (!s) return;
    int idx = s->effect;
    if (idx < 0 || idx >= SHOWCASE_EFFECT_COUNT) idx = 0;
    SHOWCASE_FX[idx](s->t, 0.0f);
}