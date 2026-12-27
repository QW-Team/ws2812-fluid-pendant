#include "attitude.h"
#include <math.h>
#include <string.h>

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static void quat_normalize(float q[4])
{
    float n = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (n < 1e-9f) {
        q[0] = 1.0f; q[1] = q[2] = q[3] = 0.0f;
        return;
    }
    float inv = 1.0f / n;
    q[0] *= inv; q[1] *= inv; q[2] *= inv; q[3] *= inv;
}

void attitude_init(attitude_t *att, const float a_down[3])
{
    memset(att, 0, sizeof(*att));

    float ax = a_down[0], ay = a_down[1], az = a_down[2];
    float n = sqrtf(ax * ax + ay * ay + az * az);
    if (n < 1e-6f) {
        att->q[0] = 1.0f;
        att->initialized = true;
        return;
    }
    ax /= n; ay /= n; az /= n;

    /* 求把机体向量 a_down 旋转到世界 +Z(向下) 的四元数：轴 = a × ez, 角 = acos(a·ez) */
    float c = clampf(az, -1.0f, 1.0f);
    float axis_x = ay;    /* a × ez = (ay*1 - az*0, az*0 - ax*1, 0) = (ay, -ax, 0) */
    float axis_y = -ax;
    float s = sqrtf(axis_x * axis_x + axis_y * axis_y);   /* = sin(theta) */

    if (s < 1e-6f) {
        if (c > 0.0f) {
            att->q[0] = 1.0f; att->q[1] = att->q[2] = att->q[3] = 0.0f;
        } else {
            /* 完全倒置：绕 X 轴转 180° */
            att->q[0] = 0.0f; att->q[1] = 1.0f; att->q[2] = 0.0f; att->q[3] = 0.0f;
        }
    } else {
        float half = 0.5f * acosf(c);
        float sh = sinf(half);
        float inv_s = 1.0f / s;
        att->q[0] = cosf(half);
        att->q[1] = axis_x * inv_s * sh;
        att->q[2] = axis_y * inv_s * sh;
        att->q[3] = 0.0f;
    }
    quat_normalize(att->q);
    att->initialized = true;
}

void attitude_update(attitude_t *att, float dt, const float a_down[3], const float gyro[3])
{
    if (dt <= 0.0f) {
        return;
    }
    if (dt > 0.25f) {
        dt = 0.25f;   /* 覆盖 5FPS（200ms 帧间隔）姿态步长，异常卡顿时限幅防积分发散 */
    }
    if (!att->initialized) {
        attitude_init(att, a_down);
        return;
    }

    const float q0 = att->q[0], q1 = att->q[1], q2 = att->q[2], q3 = att->q[3];

    /* 由四元数估计的重力向下方向 v = R(q)^T * ez_world（世界 +Z 向下） */
    float vx = 2.0f * (q1 * q3 - q0 * q2);
    float vy = 2.0f * (q2 * q3 + q0 * q1);
    float vz = q0 * q0 - q1 * q1 - q2 * q2 + q3 * q3;

    /* 加速度计置信度：|‖a‖-1g| 越大（线性加速度/冲击）越不信任 */
    float an = sqrtf(a_down[0] * a_down[0] + a_down[1] * a_down[1] + a_down[2] * a_down[2]);
    float conf = 0.0f;
    if (an > 1e-4f) {
        float dev = fabsf(an - 1.0f);
        if (dev <= ATT_ACCEL_CONF_LOW) {
            conf = 1.0f;
        } else if (dev < ATT_ACCEL_CONF_HIGH) {
            conf = (ATT_ACCEL_CONF_HIGH - dev) / (ATT_ACCEL_CONF_HIGH - ATT_ACCEL_CONF_LOW);
        }
    }

    float ex = 0.0f, ey = 0.0f, ez = 0.0f;
    if (conf > 0.0f) {
        float inv_an = 1.0f / an;
        float ax = a_down[0] * inv_an;
        float ay = a_down[1] * inv_an;
        float az = a_down[2] * inv_an;
        /* 误差 = a × v（把估计的 v 修正到测量的 a 方向） */
        ex = ay * vz - az * vy;
        ey = az * vx - ax * vz;
        ez = ax * vy - ay * vx;

        /* 抗积分饱和：只在误差较小时累计零偏（初始大角度偏差/剧烈晃动不积分），
         * 避免把初始未对齐量误学成陀螺零偏造成来回摆动 */
        float e_norm = sqrtf(ex * ex + ey * ey + ez * ez);
        if (conf > 0.99f && e_norm < 0.12f) {
            float ki_dt = ATT_KI * dt * conf;
            att->integral[0] = clampf(att->integral[0] + ex * ki_dt, -0.2f, 0.2f);
            att->integral[1] = clampf(att->integral[1] + ey * ki_dt, -0.2f, 0.2f);
            att->integral[2] = clampf(att->integral[2] + ez * ki_dt, -0.2f, 0.2f);
        }
    }

    float kp = ATT_KP * conf;
    float gx = gyro[0] + kp * ex + att->integral[0];
    float gy = gyro[1] + kp * ey + att->integral[1];
    float gz = gyro[2] + kp * ez + att->integral[2];
    gx = clampf(gx, -40.0f, 40.0f);
    gy = clampf(gy, -40.0f, 40.0f);
    gz = clampf(gz, -40.0f, 40.0f);

    /* q_dot = 0.5 * q ⊗ [0, g] */
    float h = 0.5f * dt;
    float dq0 = (-q1 * gx - q2 * gy - q3 * gz) * h;
    float dq1 = ( q0 * gx + q2 * gz - q3 * gy) * h;
    float dq2 = ( q0 * gy - q1 * gz + q3 * gx) * h;
    float dq3 = ( q0 * gz + q1 * gy - q2 * gx) * h;
    att->q[0] += dq0;
    att->q[1] += dq1;
    att->q[2] += dq2;
    att->q[3] += dq3;
    quat_normalize(att->q);
}

void attitude_get_gravity_down(const attitude_t *att, float g_down[3])
{
    const float q0 = att->q[0], q1 = att->q[1], q2 = att->q[2], q3 = att->q[3];
    g_down[0] = 2.0f * (q1 * q3 - q0 * q2);
    g_down[1] = 2.0f * (q2 * q3 + q0 * q1);
    g_down[2] = q0 * q0 - q1 * q1 - q2 * q2 + q3 * q3;
}

