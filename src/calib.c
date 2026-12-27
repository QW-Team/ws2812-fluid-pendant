#include "calib.h"
#include <math.h>
#include <string.h>
#include "nvs.h"
#include "ws2812.h"
#include "led_map.h"


/* ==================== NVS 读写 ==================== */

bool calib_load(imu_calib_t *c)
{
    nvs_handle_t h;
    if (nvs_open(CALIB_NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t len = sizeof(*c);
    imu_calib_t tmp;
    esp_err_t err = nvs_get_blob(h, CALIB_NVS_KEY, &tmp, &len);
    nvs_close(h);
    if (err != ESP_OK || len != sizeof(tmp)) {
        return false;
    }
    if (!calib_is_valid(&tmp)) {
        return false;
    }
    *c = tmp;
    return true;
}

bool calib_save(const imu_calib_t *c)
{
    ws2812_wait_idle();   /* NVS/Flash 操作会关 cache，先等当前 RMT 灯帧发完 */
    imu_calib_t tmp = *c;
    tmp.magic = CALIB_MAGIC;
    tmp.version = CALIB_VERSION;
    tmp.reserved = 0;
    tmp.crc32 = calib_math_crc(&tmp);

    nvs_handle_t h;
    if (nvs_open(CALIB_NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    esp_err_t err = nvs_set_blob(h, CALIB_NVS_KEY, &tmp, sizeof(tmp));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err == ESP_OK;
}


/* ==================== 校准 UI（圆形点阵 97 灯） ==================== */

static void ui_all(uint8_t r, uint8_t g, uint8_t b, uint8_t brightness)
{
    ws2812_clear();
    for (int i = 0; i < LED_COUNT; i++) {
        ws2812_set_capped(i, r, g, b, brightness);
    }
}

static void ui_show(void)
{
    ws2812_show_raw();
}

/* 5x7 数字字模（bit4..bit0 = 左..右） */
static const uint8_t FONT_DIGITS[3][7] = {
    { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E },   /* 1 */
    { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F },   /* 2 */
    { 0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E },   /* 3 */
};

static void draw_bitmap(int x0, int y0, int w, int h, const uint8_t *rows,
                        uint8_t r, uint8_t g, uint8_t b)
{
    for (int row = 0; row < h; row++) {
        int gy = y0 + row;
        if (gy < 0 || gy >= LED_GRID) continue;
        for (int col = 0; col < w; col++) {
            if (rows[row] & (1u << (w - 1 - col))) {
                int gx = x0 + col;
                if (gx < 0 || gx >= LED_GRID) continue;
                int idx = led_map[gy][gx];
                if (idx >= 0) {
                    ws2812_set_capped(idx, r, g, b, 255);
                }
            }
        }
    }
}

/* 用户设计的绿色对勾（与图标编辑器/主菜单“开始”图标同形，11x11 画布） */
static const char *CALIB_OK_ICON[11] = {
    "...........",
    "...........",
    "...........",
    "...........",
    ".......2...",
    "......2....",
    "...2.2.....",
    "....2......",
    "...........",
    "...........",
    "...........",
};

static void ui_countdown_digit(int digit)
{
    ws2812_clear();
    if (digit < 1) digit = 1;
    if (digit > 3) digit = 3;
    draw_bitmap(3, 2, 5, 7, FONT_DIGITS[digit - 1], 255, 255, 255);   /* 上限后 63,63,63 */
}

static void ui_sample(float t)
{
    /* 全绿呼吸：0.15~1.0 亮度，1.5Hz */
    float ph = 2.0f * 3.14159265f * CALIB_SAMPLE_BREATH_HZ * t;
    float k = 0.15f + 0.85f * (0.5f - 0.5f * cosf(ph));
    uint8_t g = (uint8_t)(255.0f * k);
    ui_all(0, g, 0, 255);
}

static void ui_wait_stable(float t)
{
    /* 琥珀色脉冲（3Hz）：表示"还在晃动/没放稳，先别动，稳定后才开始采样" */
    float ph = 2.0f * 3.14159265f * 3.0f * t;
    float k = 0.35f + 0.65f * (0.5f - 0.5f * cosf(ph));
    uint8_t br = (uint8_t)(255.0f * k);
    ui_all(255, 140, 0, br);
}

static int hint_led_index(int face)
{
    switch (face) {
    case 0: return led_map[5][5];    /* 开头平放：中心点提示 */
    case 1: return led_map[0][5];    /* 顶部中点 idx=2  */
    case 2: return led_map[10][5];   /* 底部中点 idx=94 */
    case 3: return led_map[5][5];    /* 中间平放：中心点提示 */
    case 4: return led_map[5][0];    /* 左侧中点 idx=53 */
    case 5: return led_map[5][10];   /* 右侧中点 idx=43 */
    default: return -1;
    }
}

static void ui_hint(float t, int face)
{
    ws2812_clear();
    int idx = hint_led_index(face);
    bool on = fmodf(t * CALIB_HINT_BLINK_HZ, 1.0f) < 0.6f;
    if (idx >= 0 && on) {
        ws2812_set_capped(idx, 255, 255, 255, 255);   /* 白闪（上限后 63,63,63） */
    }
}

static void ui_ok(void)
{
    ws2812_clear();
    for (int y = 0; y < 11; y++) {
        for (int x = 0; x < 11; x++) {
            if (CALIB_OK_ICON[y][x] == '.') continue;
            int idx = led_map[y][x];
            if (idx >= 0) {
                ws2812_set_capped(idx, 0, 204, 0, 255);   /* 标准绿，与用户图标色板一致 */
            }
        }
    }
}

static void ui_fail(float t)
{
    /* 失败红色告警：余弦平滑渐变明暗，不做硬开硬关的突闪 */
    float k = 0.5f - 0.5f * cosf(t * 6.28318530718f / 0.9f);
    float brf = 235.0f * k;
    if (brf > 0.5f) {
        uint8_t br = (uint8_t)(brf + 0.5f);
        for (int i = 0; i < LED_COUNT; i++) {
            ws2812_set_capped(i, 255, 0, 0, br);
        }
    } else {
        ws2812_clear();
    }
}

/* ==================== 校准状态机 ==================== */

static void clear_face_samples(calib_ctx_t *c)
{
    c->sample_n = 0;
    for (int j = 0; j < 3; j++) {
        c->sum_a[j] = 0.0f;
        c->sum_a2[j] = 0.0f;
        c->sum_g[j] = 0.0f;
    }
}

void calib_begin(calib_ctx_t *c)
{
    memset(c, 0, sizeof(*c));
    c->state = CALIB_ST_START_RED;
    c->t = 0.0f;
    c->face = 0;
    c->hint_face = 0;
    clear_face_samples(c);
}

void calib_abort(calib_ctx_t *c)
{
    c->state = CALIB_ST_IDLE;
    c->t = 0.0f;
    c->face = 0;
    c->sample_n = 0;
    c->has_result = false;
    ws2812_clear();
}

static void enter_countdown(calib_ctx_t *c, int face)
{
    c->state = CALIB_ST_COUNTDOWN;
    c->face = face;
    c->t = 0.0f;
    c->stable_time = 0.0f;
    clear_face_samples(c);
}

static void enter_wait_stable(calib_ctx_t *c, int face)
{
    c->state = CALIB_ST_WAIT_STABLE;
    c->face = face;
    c->t = 0.0f;
    c->stable_time = 0.0f;
    clear_face_samples(c);
}

static void enter_sample(calib_ctx_t *c, int face)
{
    c->state = CALIB_ST_SAMPLE;
    c->face = face;
    c->t = 0.0f;
    c->stable_time = 0.0f;
    clear_face_samples(c);
}

static inline float vec3_norm(const float v[3])
{
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

/* 采样中实时检查：数据有效、模长正常、未旋转且每轴方差未超限 */
static bool sample_is_stable(const calib_ctx_t *c, const float a[3], const float g[3])
{
    float an = vec3_norm(a);
    float gn = vec3_norm(g);
    if (!isfinite(an) || !isfinite(gn)) {
        return false;
    }
    if (fabsf(an - 1.0f) > CALIB_SAMPLE_ACCEL_TOL) {
        return false;
    }
    if (gn > CALIB_SAMPLE_GYRO_MAX) {
        return false;
    }
    if (c->sample_n >= 8) {
        /* 用当前累计样本的每轴标准差检测持续抖动/缓慢移动 */
        float n = (float)c->sample_n;
        float std_max = 0.0f;
        for (int j = 0; j < 3; j++) {
            float mean = c->sum_a[j] / n;
            float var = c->sum_a2[j] / n - mean * mean;
            if (var < 0.0f) var = 0.0f;
            float sd = sqrtf(var);
            if (sd > std_max) std_max = sd;
        }
        if (std_max > CALIB_STD_MAX) {
            return false;
        }
    }
    return true;
}

static void sample_add(calib_ctx_t *c, const float a[3], const float g[3])
{
    for (int j = 0; j < 3; j++) {
        c->sum_a[j] += a[j];
        c->sum_a2[j] += a[j] * a[j];
        c->sum_g[j] += g[j];
    }
    c->sample_n++;
}

static bool sample_finish(calib_ctx_t *c)
{
    int f = c->face;
    if (c->sample_n < CALIB_MIN_SAMPLES) {
        return false;
    }
    float n = (float)c->sample_n;
    float mean[3], std_max = 0.0f;
    for (int j = 0; j < 3; j++) {
        mean[j] = c->sum_a[j] / n;
        float var = c->sum_a2[j] / n - mean[j] * mean[j];
        if (var < 0.0f) var = 0.0f;
        float sd = sqrtf(var);
        if (sd > std_max) std_max = sd;
        c->face_accel[f][j] = mean[j];
        c->face_gyro[f][j] = c->sum_g[j] / n;
    }
    float norm = sqrtf(mean[0] * mean[0] + mean[1] * mean[1] + mean[2] * mean[2]);

    if (std_max > CALIB_STD_MAX) {
        return false;
    }
    if (norm < CALIB_NORM_MIN || norm > CALIB_NORM_MAX) {
        return false;
    }

    /* 面间方向关系检测（与 IMU 安装方向无关的旋转不变量）：
     * 当前面重力向下单位向量与前面各面的点积，应接近期望向量点积，
     * 例如 面2·面3≈-1（上下相反）、面1·面2≈0（平放与竖立正交）。
     * 放错边/放反了会在这一面立刻被发现，不用等到最后解算。 */
    float u[3] = { -mean[0] / norm, -mean[1] / norm, -mean[2] / norm };
    for (int j = 0; j < f; j++) {
        float pn = vec3_norm(c->face_accel[j]);
        if (pn < 1e-4f) continue;
        float v[3] = { -c->face_accel[j][0] / pn, -c->face_accel[j][1] / pn, -c->face_accel[j][2] / pn };
        float dot = u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
        float expect = CALIB_FACE_EXPECTED[f][0] * CALIB_FACE_EXPECTED[j][0] +
                       CALIB_FACE_EXPECTED[f][1] * CALIB_FACE_EXPECTED[j][1] +
                       CALIB_FACE_EXPECTED[f][2] * CALIB_FACE_EXPECTED[j][2];
        if (fabsf(dot - expect) > CALIB_FACE_DOT_TOL) {
            return false;
        }
    }
    return true;
}

bool calib_update(calib_ctx_t *c, float dt, const float accel_g[3], const float gyro_rps[3])
{
    if (c->state == CALIB_ST_IDLE) {
        return false;
    }
    c->t += dt;

    switch (c->state) {
    case CALIB_ST_START_RED:
        ui_all(255, 0, 0, 255);                 /* 全红（上限 229,0,0） */
        if (c->t >= CALIB_START_COLOR_S) {
            c->hint_face = 0;                   /* 开头平放同样用中心点白闪提示 */
            c->state = CALIB_ST_HINT;
            c->t = 0.0f;
        }
        break;

    case CALIB_ST_COUNTDOWN: {
        /* 倒计时期间也持续检测：一旦晃动立刻回到琥珀色等待，稳定后重新从 3 倒数 */
        float an = vec3_norm(accel_g);
        float gn = vec3_norm(gyro_rps);
        bool ok = isfinite(an) && isfinite(gn) &&
                  fabsf(an - 1.0f) <= CALIB_ACCEL_NORM_TOL &&
                  gn <= CALIB_GYRO_MAX_RPS;
        if (!ok) {
            enter_wait_stable(c, c->face);
            break;
        }
        int step = (int)(c->t / (CALIB_COUNTDOWN_S / 3.0f));
        int digit = 3 - step;
        if (digit < 1) digit = 1;
        ui_countdown_digit(digit);
        if (c->t >= CALIB_COUNTDOWN_S) {
            enter_sample(c, c->face);
        }
        break;
    }

    case CALIB_ST_WAIT_STABLE: {
        float an = vec3_norm(accel_g);
        float gn = vec3_norm(gyro_rps);
        bool ok = isfinite(an) && isfinite(gn) &&
                  fabsf(an - 1.0f) <= CALIB_ACCEL_NORM_TOL &&
                  gn <= CALIB_GYRO_MAX_RPS;
        ui_wait_stable(c->t);
        if (ok) {
            c->stable_time += dt;
            if (c->stable_time >= CALIB_STABLE_HOLD_S) {
                enter_countdown(c, c->face);
            }
        } else {
            c->stable_time = 0.0f;
        }
        break;
    }

    case CALIB_ST_SAMPLE: {
        if (!sample_is_stable(c, accel_g, gyro_rps)) {
            enter_wait_stable(c, c->face);
            break;
        }
        sample_add(c, accel_g, gyro_rps);
        ui_sample(c->t);
        if (c->t >= CALIB_SAMPLE_S) {
            if (!sample_finish(c)) {
                c->state = CALIB_ST_FAIL;
                c->t = 0.0f;
            } else if (c->face + 1 >= CALIB_NUM_FACES) {
                c->state = CALIB_ST_COMPUTE;
                c->t = 0.0f;
            } else {
                c->hint_face = c->face + 1;
                c->state = CALIB_ST_HINT;
                c->t = 0.0f;
            }
        }
        break;
    }

    case CALIB_ST_HINT:
        ui_hint(c->t, c->hint_face);
        if (c->t >= CALIB_HINT_S) {
            enter_wait_stable(c, c->hint_face);
        }
        break;

    case CALIB_ST_COMPUTE:
        c->has_result = calib_solve_math(c->face_accel, c->face_gyro, &c->result);
        if (c->has_result && !calib_save(&c->result)) {
            c->has_result = false;
        }
        if (c->has_result) {
            c->state = CALIB_ST_SUCCESS;
            c->t = 0.0f;
        } else {
            c->state = CALIB_ST_FAIL;
            c->t = 0.0f;
        }
        break;

    case CALIB_ST_SUCCESS:
        ui_ok();
        if (c->t >= CALIB_OK_S) {
            c->state = CALIB_ST_IDLE;
            c->t = 0.0f;
            ws2812_clear();
            ui_show();
            return true;   /* 校准完成，通知 main 进入正常流体模式 */
        }
        break;

    case CALIB_ST_FAIL:
        ui_fail(c->t);
        if (c->t >= CALIB_FAIL_S) {
            calib_begin(c);   /* 从第一步重新开始 */
        }
        break;

    default:
        c->state = CALIB_ST_IDLE;
        break;
    }

    ui_show();
    return false;
}