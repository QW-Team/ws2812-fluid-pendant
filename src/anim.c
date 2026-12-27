#include "anim.h"
#include <math.h>
#include <string.h>
#include "sim_config.h"
#include "led_map.h"
#include "ws2812.h"
#if defined(ESP_PLATFORM)
#include "esp_system.h"
#include "esp_random.h"
#endif

#define ANIM_TAU 6.28318530718f

/* 每次进入动画模式重新生成一个随机种子（下雪积雪表面每次不同）。
 * ESP32 用硬件真随机 esp_random()；主机测试用自增伪随机保证每次 init 结果不同。 */
static uint32_t anim_next_seed(void)
{
#if defined(ESP_PLATFORM)
    uint32_t r = esp_random();
    return (r != 0u) ? r : 0x9E3779B9u;
#else
    static uint32_t host_seed = 0x13579BDFu;
    host_seed = host_seed * 1664525u + 1013904223u;
    return host_seed;
#endif
}

static inline float clamp01f(float x)
{
    return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
}

static inline float wrap01f(float x)
{
    x -= floorf(x);
    return x;
}

static uint32_t hash_u32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

static float hash01(uint32_t x)
{
    return (float)(hash_u32(x) & 0xFFFFFFu) / 16777215.0f;
}

static void hsv2rgb(float h, float s, float v, uint8_t *r, uint8_t *g, uint8_t *b)
{
    h = wrap01f(h);
    s = clamp01f(s);
    v = clamp01f(v);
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

/* ================= 0. 爱心 ================= */

static const char *HEART[LED_GRID] = {
    "...........",
    "..##...##..",
    ".####.####.",
    "###########",
    "###########",
    ".#########.",
    "..#######..",
    "...#####...",
    "....###....",
    ".....#.....",
    "...........",
};

static void render_heart(const anim_ctx_t *s)
{
    float t = s->t;
    /* 双跳节拍：咚-咚……停一下，再重复 */
    float b = wrap01f(t);
    float d1 = (b - 0.10f) / 0.055f;
    float d2 = (b - 0.29f) / 0.060f;
    float p1 = expf(-d1 * d1);
    float p2 = 0.62f * expf(-d2 * d2);
    float pulse = clamp01f(p1 + p2);
    uint8_t br = (uint8_t)(115.0f + 140.0f * pulse + 0.5f);
    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            if (HEART[y][x] != '#') continue;
            int idx = led_map[y][x];
            if (idx < 0) continue;
            ws2812_set_capped(idx, 229, 0, 0, br);
        }
    }
}

/* ================= 1. 代码雨 ================= */

static void render_code_rain(const anim_ctx_t *s)
{
    float t = s->t;
    for (int x = 0; x < LED_GRID; x++) {
        float speed = 4.2f + 2.8f * hash01((uint32_t)x * 7u + 11u);
        float off = 18.0f * hash01((uint32_t)x * 13u + 23u);
        float head = fmodf(t * speed + off, 18.0f) - 6.0f;   /* 从上方 -6 落到下方 11 */
        int len = 4 + (int)(hash01((uint32_t)x * 17u + 31u) * 4.0f);
        for (int y = 0; y < LED_GRID; y++) {
            int idx = led_map[y][x];
            if (idx < 0) continue;
            float d = head - (float)y;
            if (d < 0.0f || d >= (float)len) continue;
            float k = 1.0f - d / (float)len;
            uint8_t br;
            if (d < 1.0f) {
                br = 255;                       /* 头部最亮 */
            } else {
                br = (uint8_t)(28.0f + 205.0f * k * k + 0.5f);
            }
            ws2812_set_capped(idx, 0, 229, 0, br);
        }
    }
}

/* ================= 2. 下雪 =================
 * 空白场景：每一列各有一片雪花，从顶部持续缓慢飘落（无分批起落、无停顿），
 * 11 列全宽覆盖；落到底部后沿圆形灯阵下缘慢慢积雪，每列最终积 1~3 行，
 * 表面高低凹凸不平，且每次进入动画模式重新随机积雪形态；无其他背景/拖尾。 */

#define SNOW_FLAKES LED_GRID

static void render_snow(const anim_ctx_t *s)
{
    float t = s->t;
    uint8_t lit[LED_GRID][LED_GRID];
    memset(lit, 0, sizeof(lit));

    /* 每列最低的有效灯位：中间 5 列在 y=10，两翼逐列抬高贴合圆形下缘 */
    static const uint8_t snow_bottom[LED_GRID] = { 7, 8, 9, 10, 10, 10, 10, 10, 9, 8, 7 };
    /* 各列雪花速度（行/秒，慢速）与相位错开，避免整屏同步成波次 */
    static const float snow_speed[LED_GRID] = {
        0.82f, 0.90f, 0.76f, 0.88f, 0.98f, 0.80f, 0.93f, 0.74f, 0.86f, 0.95f, 0.78f
    };
    static const float snow_phase[LED_GRID] = {
        0.42f, 0.18f, 0.51f, 0.07f, 0.36f, 0.59f, 0.24f, 0.45f, 0.11f, 0.53f, 0.30f
    };

    for (int i = 0; i < SNOW_FLAKES; i++) {
        int col = i;
        int bottom = snow_bottom[col];
        float span = (float)(bottom + 1);    /* y 从 -1 连续走到 bottom */
        float speed = snow_speed[col];
        float cyc = span / speed;
        int target_h = (int)s->snow_height[col];
        if (target_h < 1) target_h = 1;
        if (target_h > 3) target_h = 3;

        /* 每落下一片雪就加厚一层（最多 target_h 行），最上层 1.2s 渐亮，形成凹凸雪堆 */
        float land_t = fmodf((1.0f - snow_phase[col]) * span / speed, cyc);
        if (t >= land_t) {
            int landings = 1 + (int)((t - land_t) / cyc);
            int layers = (landings < target_h) ? landings : target_h;
            float last_t = land_t + (float)(layers - 1) * cyc;
            float grow = clamp01f((t - last_t) / 1.2f);
            for (int k = 0; k < layers; k++) {
                int yy = bottom - k;
                if (yy < 0 || led_map[yy][col] < 0) continue;
                uint8_t gbr = (k == layers - 1)
                                  ? (uint8_t)(135.0f + 75.0f * grow + 0.5f)
                                  : (uint8_t)(185.0f + 12.0f * (float)k);
                if (gbr > lit[yy][col]) lit[yy][col] = gbr;
            }
        }

        /* 持续循环下落：到顶立即重新开始，没有批次延迟或底部停顿 */
        float pos = fmodf(t * speed + snow_phase[col] * span, span);
        float y = -1.0f + pos;
        if (y < 0.0f || y > (float)bottom + 0.49f) continue;

        /* 下落时轻微左右摆动（幅度小于半格，不会串到相邻列） */
        float x = (float)col + 0.30f * sinf(t * 0.60f + (float)col * 1.9f);
        int ix = (int)lroundf(x);
        int iy = (int)lroundf(y);
        if (iy > bottom) iy = bottom;
        if (ix < 0 || ix >= LED_GRID || iy < 0 || iy >= LED_GRID) continue;
        if (led_map[iy][ix] < 0) continue;

        uint8_t br = (uint8_t)(225.0f + 30.0f * hash01((uint32_t)col * 149u + 41u));
        if (br > lit[iy][ix]) lit[iy][ix] = br;
    }

    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            int idx = led_map[y][x];
            if (idx < 0 || lit[y][x] == 0) continue;
            ws2812_set_capped(idx, 63, 63, 63, lit[y][x]);
        }
    }
}

/* ================= 3. 弹跳球 ================= */

static float tri_wave(float phase)
{
    phase = wrap01f(phase);
    return (phase < 0.5f) ? (phase * 2.0f) : (2.0f - 2.0f * phase);
}

static void bounce_pos(float t, float *px, float *py)
{
    *px = 2.0f + 5.0f * tri_wave(t / 1.70f + 0.12f);
    *py = 2.0f + 5.0f * tri_wave(t / 2.10f + 0.37f);
}

static void render_bounce(const anim_ctx_t *s)
{
    float t = s->t;
    static const float trail[4] = { 0.0f, 0.16f, 0.32f, 0.48f };
    static const uint8_t trail_br[4] = { 255, 150, 85, 40 };
    for (int k = 3; k >= 0; k--) {
        float px, py;
        bounce_pos(t - trail[k], &px, &py);
        int ix = (int)lroundf(px);
        int iy = (int)lroundf(py);
        if (ix < 1 || ix >= LED_GRID - 2 || iy < 1 || iy >= LED_GRID - 2) continue;
        /* 2x2 亮球，11x11 点阵上更醒目；拖尾依次变暗 */
        for (int dy = 0; dy < 2; dy++) {
            for (int dx = 0; dx < 2; dx++) {
                int idx = led_map[iy + dy][ix + dx];
                if (idx < 0) continue;
                ws2812_set_capped(idx, 0, 153, 153, trail_br[k]);
            }
        }
    }
}

/* ================= 4. 彩虹波浪 ================= */

static void render_rainbow_wave(const anim_ctx_t *s)
{
    float t = s->t;
    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            int idx = led_map[y][x];
            if (idx < 0) continue;
            float h = t * 0.075f + (float)x * 0.052f + (float)y * 0.021f;
            float wave = 0.5f + 0.5f * sinf(t * 2.2f + (float)x * 0.85f - (float)y * 0.45f);
            uint8_t r, g, b;
            hsv2rgb(h, 0.88f, 1.0f, &r, &g, &b);
            ws2812_set_capped(idx, r, g, b, (uint8_t)(70.0f + 185.0f * wave));
        }
    }
}

/* ================= 5. 烟花 ================= */

static void render_fireworks(const anim_ctx_t *s)
{
    float t = s->t;
    for (int k = 0; k < 3; k++) {
        const float cycle = 3.6f;
        float tt = t + (float)k * 1.25f;
        float age = fmodf(tt, cycle);
        if (age > 1.9f) continue;
        uint32_t bid = (uint32_t)floorf(tt / cycle);
        uint32_t h = hash_u32(bid * 17u + (uint32_t)k * 101u + 7u);
        float cx = 3.2f + 3.6f * hash01(h + 1u);
        float cy = 2.8f + 2.4f * hash01(h + 2u);
        float radius = 0.35f + 2.45f * age;
        float life = clamp01f(age / 1.9f);
        float fade = (1.0f - life) * (1.0f - life);
        float hue = hash01(h + 3u);

        /* 中心起始亮点 */
        if (age < 0.28f) {
            int ix = (int)lroundf(cx), iy = (int)lroundf(cy);
            if (ix >= 0 && ix < LED_GRID && iy >= 0 && iy < LED_GRID && led_map[iy][ix] >= 0) {
                uint8_t br = (uint8_t)(255.0f * (1.0f - age / 0.28f) + 0.5f);
                ws2812_set_capped(led_map[iy][ix], 255, 235, 170, br);
            }
        }
        /* 向外炸开的火花环 */
        uint8_t br = (uint8_t)(55.0f + 200.0f * fade + 0.5f);
        for (int m = 0; m < 10; m++) {
            float ang = ANIM_TAU * (float)m / 10.0f + hue * ANIM_TAU;
            int ix = (int)lroundf(cx + cosf(ang) * radius);
            int iy = (int)lroundf(cy + sinf(ang) * radius);
            if (ix < 0 || ix >= LED_GRID || iy < 0 || iy >= LED_GRID) continue;
            int idx = led_map[iy][ix];
            if (idx < 0) continue;
            uint8_t r, g, b;
            hsv2rgb(hue + 0.08f * (float)m, 0.72f, 1.0f, &r, &g, &b);
            ws2812_set_capped(idx, r, g, b, br);
        }
    }
}

/* ================= 6. 星空 ================= */

static void render_stars(const anim_ctx_t *s)
{
    float t = s->t;
    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            int idx = led_map[y][x];
            if (idx < 0) continue;
            uint32_t key = (uint32_t)(x * 37 + y * 91 + 13);
            if (hash01(key) > 0.26f) continue;
            float speed = 0.55f + 1.45f * hash01(key + 1u);
            float ph = ANIM_TAU * hash01(key + 2u);
            float tw = 0.5f + 0.5f * sinf(t * speed + ph);
            tw = tw * tw * tw;
            uint8_t br = (uint8_t)(18.0f + 225.0f * tw + 0.5f);
            uint8_t r, g, b;
            float tint = hash01(key + 3u);
            if (tint < 0.60f) { r = 210; g = 225; b = 255; }       /* 冷白 */
            else if (tint < 0.82f) { r = 160; g = 205; b = 255; }  /* 淡蓝 */
            else { r = 255; g = 225; b = 160; }                    /* 暖黄 */
            ws2812_set_capped(idx, r, g, b, br);
        }
    }
}

/* ================= 7. 流星 ================= */

static void render_meteors(const anim_ctx_t *s)
{
    float t = s->t;
    for (int k = 0; k < 3; k++) {
        float cycle = 2.5f + 0.35f * (float)k;
        float u = wrap01f(t / cycle + (float)k * 0.34f);
        float hx = 8.6f - 10.2f * u;
        float hy = 0.8f + 9.6f * u;
        for (int j = 0; j < 6; j++) {
            int ix = (int)lroundf(hx + 0.55f * (float)j);
            int iy = (int)lroundf(hy - 0.55f * (float)j);
            if (ix < 0 || ix >= LED_GRID || iy < 0 || iy >= LED_GRID) continue;
            int idx = led_map[iy][ix];
            if (idx < 0) continue;
            uint8_t br = (j == 0) ? 255 : (uint8_t)(220 - j * 34);
            if (j == 0) {
                ws2812_set_capped(idx, 215, 235, 255, br);      /* 白色亮头 */
            } else {
                ws2812_set_capped(idx, 110, 165, 255, br);      /* 蓝白渐暗尾迹 */
            }
        }
    }
}

/* ================= 8. 涟漪 ================= */

static void render_ripples(const anim_ctx_t *s)
{
    float t = s->t;
    const float period = 4.6f;
    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            int idx = led_map[y][x];
            if (idx < 0) continue;
            float dx = (float)x - 5.0f;
            float dy = (float)y - 5.0f;
            float dist = sqrtf(dx * dx + dy * dy);
            uint8_t best = 0;
            float best_phase = 0.0f;
            for (int k = 0; k < 2; k++) {
                float r = fmodf(t * 1.15f + (float)k * period * 0.5f, 5.4f);
                float d = fabsf(dist - r);
                if (d >= 0.68f) continue;
                float phase = r / 5.4f;
                float v = (1.0f - d / 0.68f) * (1.0f - 0.55f * phase);
                uint8_t br = (uint8_t)(230.0f * v + 0.5f);
                if (br > best) { best = br; best_phase = phase; }
            }
            if (best == 0) continue;
            uint8_t r, g, b;
            hsv2rgb(0.50f + 0.10f * best_phase, 0.80f, 1.0f, &r, &g, &b);
            ws2812_set_capped(idx, r, g, b, best);
        }
    }
}

typedef void (*anim_render_fn)(const anim_ctx_t *s);
static const anim_render_fn ANIM_FX[ANIM_BASE_COUNT] = {
    render_heart,
    render_code_rain,
    render_snow,
    render_bounce,
    render_rainbow_wave,
    render_fireworks,
    render_stars,
    render_meteors,
    render_ripples,
};

static void init_snow_heights(anim_ctx_t *s)
{
    uint32_t seed = anim_next_seed();
    bool has1 = false, has3 = false;
    for (int x = 0; x < LED_GRID; x++) {
        uint32_t h = hash_u32(seed ^ (0x9E3779B9u * (uint32_t)(x + 1)));
        int v = 1 + (int)(h % 3u);             /* 1..3 行积雪 */
        s->snow_height[x] = (uint8_t)v;
        if (v == 1) has1 = true;
        if (v == 3) has3 = true;
    }
    /* 保证每次都有高有低，表面明显凹凸不平 */
    if (!has1) s->snow_height[0] = 1;
    has3 = false;
    for (int x = 0; x < LED_GRID; x++) if (s->snow_height[x] == 3) has3 = true;
    if (!has3) s->snow_height[5] = 3;
}

void anim_init(anim_ctx_t *s)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->index = 0;
    s->t = 0.0f;
    ui_nav_init(&s->nav, true);
    init_snow_heights(s);
}

uint32_t anim_update(anim_ctx_t *s, float dt, const float g_down[3])
{
    uint32_t evt = ANIM_EVT_NONE;
    if (!s || !g_down || dt <= 0.0f) return evt;
    if (dt > 0.25f) dt = 0.25f;   /* 覆盖 5FPS（200ms 帧间隔），低 FPS 档位动画不慢放 */

    s->t += dt;

    /* 统一手势系统：左右滑动切换动画（无前推确认），进入先等回中 */
    uint32_t nevt = ui_nav_update(&s->nav, dt, g_down, &UI_NAV_CFG_DEFAULT,
                                  UI_NAV_FLAG_NO_CONFIRM);
    int dir = 0;
    if (nevt & UI_NAV_EVT_SWIPE_RIGHT) dir = +1;
    else if (nevt & UI_NAV_EVT_SWIPE_LEFT) dir = -1;
    if (dir != 0) {
        s->index = (s->index + dir + ANIM_COUNT) % ANIM_COUNT;
        s->t = 0.0f;
        evt |= ANIM_EVT_CHANGED;
    }
    return evt;
}

void anim_draw(const anim_ctx_t *s)
{
    ws2812_clear();
    if (!s) return;
    int idx = s->index;
    if (idx < 0 || idx >= ANIM_COUNT) idx = 0;
    if (idx < ANIM_BASE_COUNT) {
        ANIM_FX[idx](s);
    } else {
        /* 纯色像素画动画：逐帧静态像素图，每格固定纯色、无渐变 */
        anim_pixel_draw(idx - ANIM_BASE_COUNT, s->t);
    }
}