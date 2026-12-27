#include "flame.h"
#include <math.h>
#include <string.h>
#include "led_map.h"
#include "ws2812.h"

/* 固定步长积分：10ms；最多补 24 步（覆盖 5FPS 的 200ms 帧间隔 + 抖动余量） */
#define FLAME_DT            0.010f
#define FLAME_MAX_STEPS     24

/* 火焰底部锚点（屏幕 y 坐标，略低于最底行，让火焰从底部自然长出） */
#define FLAME_BASE_Y        10.75f

/* 热力 → 颜色梯度（0=暗红余烬，1=最亮黄核）
 * 全部控制在 ws2812_cap_rgb 上限内（单通道≤229，双通道各≤153） */
typedef struct {
    float pos;
    uint8_t r, g, b;
} flame_stop_t;

static const flame_stop_t FLAME_PALETTE[] = {
    { 0.00f,   0,   0, 0 },
    { 0.05f,  30,   0, 0 },   /* 暗红余烬 */
    { 0.13f,  85,   0, 0 },   /* 深红 */
    { 0.22f, 145,   0, 0 },   /* 红 */
    { 0.32f, 185,   0, 0 },   /* 亮红 */
    { 0.42f, 153,  35, 0 },   /* 橙红 */
    { 0.54f, 153,  70, 0 },   /* 橙 */
    { 0.68f, 153, 112, 0 },   /* 琥珀黄 */
    { 0.82f, 153, 148, 0 },   /* 亮黄 */
    { 0.92f, 153, 153, 0 },   /* 最亮焰心 */
    { 1.00f, 153, 153, 0 },
};
#define FLAME_PALETTE_N ((int)(sizeof(FLAME_PALETTE) / sizeof(FLAME_PALETTE[0])))

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* 便宜稳定的二维值噪声（0..1），用于火舌边缘抖动和内部上浮热流纹理 */
static float hash01(int x, int y)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + 0x9e3779b9u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xffffu) * (1.0f / 65535.0f);
}

static float vnoise(float x, float y)
{
    int xi = (int)floorf(x);
    int yi = (int)floorf(y);
    float fx = x - (float)xi;
    float fy = y - (float)yi;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    float a = hash01(xi, yi);
    float b = hash01(xi + 1, yi);
    float c = hash01(xi, yi + 1);
    float d = hash01(xi + 1, yi + 1);
    float ab = a + (b - a) * fx;
    float cd = c + (d - c) * fx;
    return ab + (cd - ab) * fy;
}

/* 多频不规则摆动目标值，避免规则的钟摆感 */
static float sway_target(float t)
{
    return 1.25f * sinf(t * 1.35f) +
           0.65f * sinf(t * 2.17f + 0.90f) +
           0.32f * sinf(t * 3.41f + 2.10f);
}

/* 高度呼吸目标值（行）：约 10.3~11.1 行，顶部保持顶格并随呼吸上下窜动 */
static float height_target(float t)
{
    return 10.68f + 0.30f * sinf(t * 1.45f) + 0.10f * sinf(t * 2.70f + 0.50f);
}

static void flame_step(flame_ctx_t *s)
{
    s->time += FLAME_DT;
    float t = s->time;

    /* 阻尼弹簧跟随目标：让火焰左右摆动带惯性和回摆，不是机械正弦 */
    float st = sway_target(t);
    s->sway_v += (26.0f * (st - s->sway) - 7.5f * s->sway_v) * FLAME_DT;
    s->sway += s->sway_v * FLAME_DT;

    float ht = height_target(t);
    s->height_v += (30.0f * (ht - s->height) - 8.0f * s->height_v) * FLAME_DT;
    s->height += s->height_v * FLAME_DT;

    /* 宽度呼吸与整体亮度闪烁（双频叠加让火焰更活） */
    s->pulse = 1.0f + 0.07f * sinf(t * 2.10f) + 0.05f * sinf(t * 3.60f + 0.70f);
    float e = sinf(t * 7.10f + 0.30f) * sinf(t * 1.90f + 1.00f);
    s->energy = 0.87f + 0.13f * (0.5f + 0.5f * e);
}

void flame_init(flame_ctx_t *s)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->sway = sway_target(0.0f);
    s->height = height_target(0.0f);
    s->pulse = 1.0f;
    s->energy = 0.95f;
    flame_step(s);
}

void flame_update(flame_ctx_t *s, float dt)
{
    if (!s || dt <= 0.0f) return;
    if (dt > 0.25f) dt = 0.25f;   /* 覆盖 5FPS（200ms 帧间隔），低 FPS 档位火焰不慢放 */
    s->step_acc += dt;
    int steps = 0;
    while (s->step_acc >= FLAME_DT && steps < FLAME_MAX_STEPS) {
        flame_step(s);
        s->step_acc -= FLAME_DT;
        steps++;
    }
    if (s->step_acc > FLAME_DT * (float)FLAME_MAX_STEPS) {
        s->step_acc = 0.0f;
    }
}

static void palette_lookup(float temp, uint8_t *r, uint8_t *g, uint8_t *b)
{
    int seg = 0;
    while (seg < FLAME_PALETTE_N - 2 && temp > FLAME_PALETTE[seg + 1].pos) {
        seg++;
    }
    const flame_stop_t *lo = &FLAME_PALETTE[seg];
    const flame_stop_t *hi = &FLAME_PALETTE[seg + 1];
    float span = hi->pos - lo->pos;
    float k = (span > 1e-6f) ? clampf((temp - lo->pos) / span, 0.0f, 1.0f) : 0.0f;
    *r = (uint8_t)((float)lo->r + ((float)hi->r - (float)lo->r) * k + 0.5f);
    *g = (uint8_t)((float)lo->g + ((float)hi->g - (float)lo->g) * k + 0.5f);
    *b = (uint8_t)((float)lo->b + ((float)hi->b - (float)lo->b) * k + 0.5f);
}

void flame_draw(const flame_ctx_t *s)
{
    ws2812_clear();
    if (!s) return;

    float t = s->time;
    float base_y = FLAME_BASE_Y;
    float height = clampf(s->height, 8.5f, 11.3f);
    float pulse = clampf(s->pulse, 0.85f, 1.15f);
    float energy = clampf(s->energy, 0.80f, 1.02f);

    for (int y = 0; y < FLAME_GRID; y++) {
        /* u=0 底部，u=1 顶部；每个像素行只算一次轮廓量 */
        float u = (base_y - (float)y) / height;
        if (u < -0.02f || u > 1.06f) continue;
        float uc = clampf(u, 0.0f, 1.0f);

        /* 泪滴/叶片形轮廓：底部收圆、中下部最宽、向上明显收尖 */
        float profile = 2.33f * powf(uc, 0.42f) * powf(1.0f - uc, 0.95f);
        float half_w = 4.85f * profile * pulse;
        if (half_w < 0.55f) half_w = 0.55f;

        /* 中心线弯曲：底部锚定，越靠上摆得越开；叠加一层快速甩尾 */
        float bend = powf(uc, 1.55f);
        float lick = powf(uc, 2.20f);
        float cx = 5.0f + 0.92f * s->sway * bend +
                   0.40f * sinf(t * 4.30f - uc * 4.20f) * lick;

        /* 纵向温度：底部最热，顶部逐渐降温变红 */
        float vprof = 1.02f - 0.52f * powf(uc, 1.35f);

        for (int x = 0; x < FLAME_GRID; x++) {
            int idx = led_map[y][x];
            if (idx < 0) continue;

            float dx = fabsf((float)x - cx);

            /* 火舌边缘随时间起伏，局部宽窄变化，形成舔动/凹凸 */
            float edge_n = vnoise((float)x * 0.85f + 11.0f,
                                  (float)y * 0.68f + t * 2.60f);
            float local_w = half_w * (0.86f + 0.28f * edge_n);
            float radial = dx / local_w;
            if (radial >= 1.0f) continue;

            /* 内部亮度纹理向上流动，模拟热流翻涌 */
            float heat_n = vnoise((float)x * 0.95f + 4.0f,
                                  (float)y * 0.95f + t * 4.20f);
            float core = 1.0f - radial * radial;
            float temp = core * vprof * (0.84f + 0.28f * heat_n) * energy;
            temp = clampf(temp, 0.0f, 1.0f);
            if (temp < 0.045f) continue;

            uint8_t r, g, b;
            palette_lookup(temp, &r, &g, &b);
            ws2812_set_capped(idx, r, g, b, 255);
        }
    }
}