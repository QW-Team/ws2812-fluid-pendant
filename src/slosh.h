#pragma once
#include <math.h>
#include <stdbool.h>
#include "sim_config.h"

/* 流体甩动惯性：把“线性加速度”从校准后的向下向量里分离出来，再叠回重力。
 *
 * 符号约定（与 calib_apply / attitude 一致）：
 *   a_down ≈ g_down - a_device   （静止时 a_down == g_down == 重力向下单位向量）
 * 因此 lin = a_down - g_down = -a_device，就是设备参考系里的惯性力（水被甩向的反方向），
 * 与重力合成后正好是“在设备平面内实际驱动水流的有效重力”。
 * g_down 来自姿态融合（已滤掉甩动加速度），所以两者相减能保留任意方向的平动甩动，
 * 又不会因为单独低通原始加速度而把重力方向拖慢。
 * 平面旋转仍由陀螺仪 Z 轴在 sand_sim.c 中处理（离心 + 粘性共转 + 壁面拖曳）。 */

typedef struct {
    float lin_x;     /* 低通后的线性惯性力（g，屏幕系 x 向右） */
    float lin_y;     /* 低通后的线性惯性力（g，屏幕系 y 向下） */
    bool primed;
} slosh_filter_t;

static inline void slosh_reset(slosh_filter_t *f)
{
    if (!f) return;
    f->lin_x = 0.0f;
    f->lin_y = 0.0f;
    f->primed = false;
}

/* 每帧调用：a_down/g_down 均为屏幕系（g 单位）。
 * 输出 ax/ay 为可直接传给 fluid_sim_step 的有效重力加速度（格/s²）。 */
static inline void slosh_effective_accel(slosh_filter_t *f, float dt,
                                         const float a_down[3], const float g_down[3],
                                         float *ax, float *ay)
{
    float raw_x = a_down[0] - g_down[0];
    float raw_y = a_down[1] - g_down[1];

    if (!f->primed) {
        /* 首次进入流体：从 0 开始，避免把进入瞬间的姿态误差当成一次猛甩 */
        f->lin_x = 0.0f;
        f->lin_y = 0.0f;
        f->primed = true;
    }
    if (dt > 0.0f) {
        if (dt > 0.25f) dt = 0.25f;   /* 覆盖 5FPS（200ms 帧间隔） */
        float alpha = 1.0f - expf(-dt / SIM_SLOSH_SMOOTH_TAU_S);
        f->lin_x += (raw_x - f->lin_x) * alpha;
        f->lin_y += (raw_y - f->lin_y) * alpha;
    }

    float lx = f->lin_x;
    float ly = f->lin_y;
    float mag2 = lx * lx + ly * ly;
    float dead2 = SIM_SLOSH_DEADZONE_G * SIM_SLOSH_DEADZONE_G;
    if (mag2 < dead2) {
        lx = 0.0f;
        ly = 0.0f;
    } else {
        float mag = sqrtf(mag2);
        if (mag > SIM_SLOSH_MAX_G) {
            float sc = SIM_SLOSH_MAX_G / mag;
            lx *= sc;
            ly *= sc;
        }
    }

    float eff_x = g_down[0] + lx * SIM_SLOSH_GAIN;
    float eff_y = g_down[1] + ly * SIM_SLOSH_GAIN;
    *ax = eff_x * SIM_GRAVITY_MAG * SIM_GRAVITY_SCALE;
    *ay = eff_y * SIM_GRAVITY_MAG * SIM_GRAVITY_SCALE;
}