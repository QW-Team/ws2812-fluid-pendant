#include "calib_math.h"
#include <math.h>
#include <string.h>

/* ==================== 3x3 线性代数 ==================== */

static float mat3_det(const float m[9])
{
    return m[0] * (m[4] * m[8] - m[5] * m[7])
         - m[1] * (m[3] * m[8] - m[5] * m[6])
         + m[2] * (m[3] * m[7] - m[4] * m[6]);
}

static bool mat3_inv(const float m[9], float inv[9])
{
    float det = mat3_det(m);
    if (fabsf(det) < 1e-8f) {
        return false;
    }
    float id = 1.0f / det;
    inv[0] =  (m[4] * m[8] - m[5] * m[7]) * id;
    inv[1] = -(m[1] * m[8] - m[2] * m[7]) * id;
    inv[2] =  (m[1] * m[5] - m[2] * m[4]) * id;
    inv[3] = -(m[3] * m[8] - m[5] * m[6]) * id;
    inv[4] =  (m[0] * m[8] - m[2] * m[6]) * id;
    inv[5] = -(m[0] * m[5] - m[2] * m[3]) * id;
    inv[6] =  (m[3] * m[7] - m[4] * m[6]) * id;
    inv[7] = -(m[0] * m[7] - m[1] * m[6]) * id;
    inv[8] =  (m[0] * m[4] - m[1] * m[3]) * id;
    return true;
}

/* 极分解（Newton 迭代）：返回正交极因子 polar(X)，要求 det(X)>0。
 * X_{k+1} = 0.5 * (X_k + (X_k^{-1})^T) */
static bool mat3_polar(const float x0[9], float out[9])
{
    if (mat3_det(x0) <= 0.0f) {
        return false;
    }
    float x[9], inv[9], next[9];
    memcpy(x, x0, sizeof(x));
    for (int it = 0; it < 25; it++) {
        if (!mat3_inv(x, inv)) {
            return false;
        }
        float diff = 0.0f;
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 3; c++) {
                float v = 0.5f * (x[r * 3 + c] + inv[c * 3 + r]);
                next[r * 3 + c] = v;
                float d = v - x[r * 3 + c];
                diff += d * d;
            }
        }
        memcpy(x, next, sizeof(x));
        if (diff < 1e-12f) {
            break;
        }
    }
    memcpy(out, x, sizeof(x));
    return true;
}

/* ==================== CRC32 ==================== */

static uint32_t calc_crc32(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
        }
    }
    return ~crc;
}

uint32_t calib_math_crc(const imu_calib_t *c)
{
    return calc_crc32((const uint8_t *)c, offsetof(imu_calib_t, crc32));
}

bool calib_is_valid(const imu_calib_t *c)
{
    if (c->magic != CALIB_MAGIC || c->version != CALIB_VERSION) {
        return false;
    }
    if (c->crc32 != calib_math_crc(c)) {
        return false;
    }
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            float dot = c->R[0 * 3 + i] * c->R[0 * 3 + j] +
                        c->R[1 * 3 + i] * c->R[1 * 3 + j] +
                        c->R[2 * 3 + i] * c->R[2 * 3 + j];
            float want = (i == j) ? 1.0f : 0.0f;
            if (fabsf(dot - want) > 0.02f) {
                return false;
            }
        }
    }
    float det = mat3_det(c->R);
    if (fabsf(det - 1.0f) > 0.03f) {
        return false;
    }
    for (int i = 0; i < 3; i++) {
        if (!isfinite(c->accel_bias[i]) || !isfinite(c->gyro_bias[i])) {
            return false;
        }
    }
    if (!isfinite(c->scale_gain) || c->scale_gain < 0.8f || c->scale_gain > 1.2f) {
        return false;
    }
    return true;
}

/* ==================== 6 面校准解算（Procrustes 配准） ==================== */

/* 各面放置时"重力向下"在屏幕坐标系（x右 y下 z向屏幕里）中的期望单位向量 */
const float CALIB_FACE_EXPECTED[CALIB_NUM_FACES][3] = {
    {  0.0f,  0.0f, 1.0f },   /* 面1：LED 面朝上平放 */
    {  0.0f, -1.0f, 0.0f },   /* 面2：顶部朝下竖立 */
    {  0.0f,  1.0f, 0.0f },   /* 面3：底部朝下竖立 */
    {  0.0f,  0.0f, 1.0f },   /* 面4：中间再次平放校准（中心点提示） */
    { -1.0f,  0.0f, 0.0f },   /* 面5：左侧朝下竖立 */
    {  1.0f,  0.0f, 0.0f },   /* 面6：右侧朝下竖立 */
};

bool calib_solve_math(const float face_accel[CALIB_NUM_FACES][3],
                      const float face_gyro[CALIB_NUM_FACES][3],
                      imu_calib_t *out)
{
    /* m[i] = 第 i 面测得的"重力向下"原始向量（传感器系，g）= -raw_accel_mean */
    float m[CALIB_NUM_FACES][3];
    float mean_m[3] = {0, 0, 0};
    float mean_b[3] = {0, 0, 0};
    for (int i = 0; i < CALIB_NUM_FACES; i++) {
        for (int j = 0; j < 3; j++) {
            m[i][j] = -face_accel[i][j];
            mean_m[j] += m[i][j];
            mean_b[j] += CALIB_FACE_EXPECTED[i][j];
        }
    }
    for (int j = 0; j < 3; j++) {
        mean_m[j] /= (float)CALIB_NUM_FACES;
        mean_b[j] /= (float)CALIB_NUM_FACES;
    }

    /* 去均值后求旋转 Q（屏幕 -> 传感器）：H = Σ (m_i - m̄)(b_i - b̄)^T，Q = polar(H) */
    float H[9] = {0};
    for (int i = 0; i < CALIB_NUM_FACES; i++) {
        float mt[3], bt[3];
        for (int j = 0; j < 3; j++) {
            mt[j] = m[i][j] - mean_m[j];
            bt[j] = CALIB_FACE_EXPECTED[i][j] - mean_b[j];
        }
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 3; c++) {
                H[r * 3 + c] += mt[r] * bt[c];
            }
        }
    }
    float Q[9];
    if (!mat3_polar(H, Q)) {
        return false;
    }

    /* 平移项：c = m̄ - Q b̄；加速度零偏 = -c */
    float cvec[3];
    for (int r = 0; r < 3; r++) {
        cvec[r] = mean_m[r] - (Q[r * 3 + 0] * mean_b[0] +
                               Q[r * 3 + 1] * mean_b[1] +
                               Q[r * 3 + 2] * mean_b[2]);
    }

    /* 运行时用 R = Q^T（传感器 -> 屏幕） */
    float R[9];
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            R[r * 3 + c] = Q[c * 3 + r];
        }
    }
    float det = mat3_det(R);
    if (det < 0.9f || det > 1.1f) {
        return false;
    }
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            float dot = R[0 * 3 + i] * R[0 * 3 + j] +
                        R[1 * 3 + i] * R[1 * 3 + j] +
                        R[2 * 3 + i] * R[2 * 3 + j];
            if (fabsf(dot - (i == j ? 1.0f : 0.0f)) > 0.03f) {
                return false;
            }
        }
    }

    /* 模长/比例增益 + 残差校验 */
    float num = 0.0f, den = 0.0f;
    float a_corr[CALIB_NUM_FACES][3];
    for (int i = 0; i < CALIB_NUM_FACES; i++) {
        for (int j = 0; j < 3; j++) {
            a_corr[i][j] = m[i][j] - cvec[j];
        }
        float ra[3];
        for (int r = 0; r < 3; r++) {
            ra[r] = R[r * 3 + 0] * a_corr[i][0] +
                    R[r * 3 + 1] * a_corr[i][1] +
                    R[r * 3 + 2] * a_corr[i][2];
        }
        for (int r = 0; r < 3; r++) {
            num += CALIB_FACE_EXPECTED[i][r] * ra[r];
        }
        den += a_corr[i][0] * a_corr[i][0] +
               a_corr[i][1] * a_corr[i][1] +
               a_corr[i][2] * a_corr[i][2];
    }
    if (den < 1e-6f) {
        return false;
    }
    float scale = num / den;
    if (scale < 0.88f || scale > 1.12f) {
        return false;
    }

    float err2 = 0.0f;
    for (int i = 0; i < CALIB_NUM_FACES; i++) {
        float ra[3];
        for (int r = 0; r < 3; r++) {
            ra[r] = (R[r * 3 + 0] * a_corr[i][0] +
                     R[r * 3 + 1] * a_corr[i][1] +
                     R[r * 3 + 2] * a_corr[i][2]) * scale;
            float e = ra[r] - CALIB_FACE_EXPECTED[i][r];
            err2 += e * e;
        }
    }
    float rms = sqrtf(err2 / (float)CALIB_NUM_FACES);
    if (rms > CALIB_RESIDUAL_MAX) {
        return false;
    }

    memset(out, 0, sizeof(*out));
    out->magic = CALIB_MAGIC;
    out->version = CALIB_VERSION;
    for (int j = 0; j < 3; j++) {
        out->accel_bias[j] = -cvec[j];
    }
    /* 陀螺零偏：6 面静止采样期间的平均原始角速度 */
    for (int j = 0; j < 3; j++) {
        float sum = 0.0f;
        for (int i = 0; i < CALIB_NUM_FACES; i++) {
            sum += face_gyro[i][j];
        }
        out->gyro_bias[j] = sum / (float)CALIB_NUM_FACES;
    }
    memcpy(out->R, R, sizeof(R));
    out->scale_gain = scale;
    out->crc32 = calib_math_crc(out);
    return true;
}

/* ==================== 运行时应用 ==================== */

void calib_apply(const imu_calib_t *c, const float accel_g[3], const float gyro_rps[3],
                 float a_down_screen[3], float gyro_screen[3])
{
    /* 原始加速度 -> 去零偏 -> 取反得到"重力向下"（加速度计测的是比力 = -重力） */
    float down[3];
    for (int i = 0; i < 3; i++) {
        down[i] = -(accel_g[i] - c->accel_bias[i]);
    }
    for (int i = 0; i < 3; i++) {
        a_down_screen[i] = (c->R[i * 3 + 0] * down[0] +
                            c->R[i * 3 + 1] * down[1] +
                            c->R[i * 3 + 2] * down[2]) * c->scale_gain;
    }
    float g_raw[3];
    for (int i = 0; i < 3; i++) {
        g_raw[i] = gyro_rps[i] - c->gyro_bias[i];
    }
    for (int i = 0; i < 3; i++) {
        gyro_screen[i] = c->R[i * 3 + 0] * g_raw[0] +
                         c->R[i * 3 + 1] * g_raw[1] +
                         c->R[i * 3 + 2] * g_raw[2];
    }
}