#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <math.h>
#include "sim_config.h"

/* 强甩退出检测（原始 6 轴，不依赖校准，可在主机端单独测试）
 *
 * 设计要点：
 *   1) 力度判定而非幅度判定：用陀螺仪跟踪重力方向、加速度计仅在接近 1g 时慢速校正，
 *      得到真正的线性加速度矢量 a - grav，再取模长；单纯转动/翻转/倾斜只改变重力方向，
 *      不会产生线性加速度，也不会触发退出。
 *   2) 力度加权：force / threshold 归一化为权重 w（1.0=刚到阈值，越用力越大，上限
 *      SHAKE_FORCE_WEIGHT_MAX），累计 score += w * dt；力度越大越快达到触发分，慢慢晃够久
 *      不会触发。默认力度阈值 SHAKE_FORCE_DEFAULT_G=2.20g，设置里的“摇晃灵敏度 0..10”
 *      实时映射为 0=3.2g（很用力）..5=2.2g（默认）..10=1.2g（较轻）。
 *   3) 防误触：至少持续跨度 SHAKE_MIN_ACTIVE_S(0.24s)、相邻有效力度间隔 <=0.15s、
 *      单次敲击/碰撞（80ms 左右）分数远不够；触发后冷却 1.0s。 */
typedef struct {
    bool    active;
    bool    grav_init;  /* 重力方向估计是否已初始化 */
    float   hold_t;     /* 本次强甩有效跨度（含允许的短暂过零间隙） */
    float   gap_t;      /* 距离最近一次有效力度的静默时间 */
    float   score;      /* 力度权重累计（归一化·秒） */
    float   cooldown;   /* 触发后的冷却时间（期间仍跟踪重力，冷却结束即可重新检测） */
    float   grav_lp[3]; /* 陀螺仪跟踪 + 加速度计慢速校正的重力方向（原始加速度坐标系，≈1g） */
    float   force_g;    /* 摇晃力度阈值(g)；<=0 时使用默认 SHAKE_FORCE_DEFAULT_G */
} shake_det_t;

/* 摇晃灵敏度 0..10 → 线性加速度力度阈值(g)：数值越大越灵敏（0=3.2g 很用力，5=2.2g 默认，10=1.2g 较轻） */
static inline float shake_level_to_force_g(int level)
{
    if (level < 0) level = 0;
    if (level > 10) level = 10;
    return SHAKE_FORCE_HARD_G +
           (SHAKE_FORCE_LIGHT_G - SHAKE_FORCE_HARD_G) * ((float)level / 10.0f);
}

/* 清空本轮摇晃累计（不动重力估计与冷却；有效敲击后调用，避免连击误累计成摇晃） */
static inline void shake_det_reset_progress(shake_det_t *sd)
{
    sd->active = false;
    sd->hold_t = 0.0f;
    sd->gap_t = 0.0f;
    sd->score = 0.0f;
}

/* 设置摇晃灵敏度：立即更新力度阈值并丢弃旧的半截累计 */
static inline void shake_det_set_level(shake_det_t *sd, int level)
{
    sd->force_g = shake_level_to_force_g(level);
    shake_det_reset_progress(sd);
}

/* 主菜单摇晃动作决策：
 *   - 在子页：先回主菜单上次停留项；
 *   - 在主菜单但不在第一项：回到第一项“流体”；
 *   - 已在主菜单第一项：继续摇晃进入流体（未校准则走校准）。 */
typedef enum {
    MENU_SHAKE_NONE = 0,
    MENU_SHAKE_BACK_LAST,
    MENU_SHAKE_BACK_FIRST,
    MENU_SHAKE_ENTER_FLUID
} menu_shake_action_t;

static inline menu_shake_action_t shake_menu_action(bool menu_active, bool main_page, int sel)
{
    if (!menu_active) return MENU_SHAKE_NONE;
    if (!main_page) return MENU_SHAKE_BACK_LAST;
    if (sel != 0) return MENU_SHAKE_BACK_FIRST;
    return MENU_SHAKE_ENTER_FLUID;
}

/* 跟踪重力方向：陀螺仪做 −ω×g 旋转（设备转动时重力在机体系里的方向跟着变），
 * 仅在加速度模长接近 1g（没有明显线性加速度/冲击）时用加速度计慢速校正。
 * 返回 false 表示尚未获得有效重力基准（跳过本轮力度判定）。 */
static inline bool shake_gravity_update(shake_det_t *sd, float dt, const float a[3],
                                        const float g[3])
{
    float an = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);

    if (!sd->grav_init) {
        float gn = sqrtf(sd->grav_lp[0] * sd->grav_lp[0] +
                         sd->grav_lp[1] * sd->grav_lp[1] +
                         sd->grav_lp[2] * sd->grav_lp[2]);
        if (gn > 0.5f && gn < 1.5f) {
            float inv = 1.0f / gn;
            sd->grav_lp[0] *= inv;
            sd->grav_lp[1] *= inv;
            sd->grav_lp[2] *= inv;
            sd->grav_init = true;
        } else if (an > 0.5f && an < 1.5f) {
            float inv = 1.0f / an;
            sd->grav_lp[0] = a[0] * inv;
            sd->grav_lp[1] = a[1] * inv;
            sd->grav_lp[2] = a[2] * inv;
            sd->grav_init = true;
        } else {
            return false;
        }
    } else {
        /* 1) 陀螺仪旋转重力方向：g' = g*cosθ − (ω̂×g)*sinθ + ω̂(ω̂·g)(1−cosθ)，θ=|ω|dt */
        float wx = g[0], wy = g[1], wz = g[2];
        float wn = sqrtf(wx * wx + wy * wy + wz * wz);
        if (wn > 1e-4f && dt > 0.0f) {
            float ang = wn * dt;
            float c = cosf(ang), s = sinf(ang);
            float inv = 1.0f / wn;
            float ax = wx * inv, ay = wy * inv, az = wz * inv;
            float gx = sd->grav_lp[0], gy = sd->grav_lp[1], gz = sd->grav_lp[2];
            /* axis × g */
            float cx = ay * gz - az * gy;
            float cy = az * gx - ax * gz;
            float cz = ax * gy - ay * gx;
            float dot = ax * gx + ay * gy + az * gz;
            float nx = gx * c - cx * s + ax * dot * (1.0f - c);
            float ny = gy * c - cy * s + ay * dot * (1.0f - c);
            float nz = gz * c - cz * s + az * dot * (1.0f - c);
            float nn = sqrtf(nx * nx + ny * ny + nz * nz);
            if (nn > 1e-5f) {
                float invn = 1.0f / nn;
                sd->grav_lp[0] = nx * invn;
                sd->grav_lp[1] = ny * invn;
                sd->grav_lp[2] = nz * invn;
            }
        }

        /* 2) 仅在接近 1g 时信任加速度计方向，慢速把重力方向拉回真实方向 */
        if (an > 1e-4f) {
            float dev = fabsf(an - 1.0f);
            float conf = 0.0f;
            if (dev <= SHAKE_GRAV_CONF_LOW_G) {
                conf = 1.0f;
            } else if (dev < SHAKE_GRAV_CONF_HIGH_G) {
                conf = (SHAKE_GRAV_CONF_HIGH_G - dev) /
                       (SHAKE_GRAV_CONF_HIGH_G - SHAKE_GRAV_CONF_LOW_G);
            }
            if (conf > 0.0f) {
                float k = conf * dt / (SHAKE_GRAV_TAU_S + dt);
                float tx = a[0] / an, ty = a[1] / an, tz = a[2] / an;
                float nx = sd->grav_lp[0] * (1.0f - k) + tx * k;
                float ny = sd->grav_lp[1] * (1.0f - k) + ty * k;
                float nz = sd->grav_lp[2] * (1.0f - k) + tz * k;
                float nn = sqrtf(nx * nx + ny * ny + nz * nz);
                if (nn > 1e-5f) {
                    float invn = 1.0f / nn;
                    sd->grav_lp[0] = nx * invn;
                    sd->grav_lp[1] = ny * invn;
                    sd->grav_lp[2] = nz * invn;
                }
            }
        }
    }
    return true;
}

static inline bool shake_det_update(shake_det_t *sd, float dt, const float a[3],
                                    const float g[3])
{
    if (dt <= 0.0f) return false;
    if (dt > 0.25f) dt = 0.25f;   /* 覆盖 FPS 档位 5（200ms 帧间隔），摇晃累计不慢放 */

    /* 冷却期间也持续跟踪重力，冷却结束可直接重新判定 */
    bool grav_ok = shake_gravity_update(sd, dt, a, g);
    if (sd->cooldown > 0.0f) {
        sd->cooldown -= dt;
        if (sd->cooldown < 0.0f) sd->cooldown = 0.0f;
        return false;
    }
    if (!grav_ok) return false;

    /* 真正的线性加速度（已排除重力方向变化/转动），取模长得到摇晃力度(g) */
    float lx = a[0] - sd->grav_lp[0];
    float ly = a[1] - sd->grav_lp[1];
    float lz = a[2] - sd->grav_lp[2];
    float force = sqrtf(lx * lx + ly * ly + lz * lz);

    float thresh = (sd->force_g > 0.0f) ? sd->force_g : SHAKE_FORCE_DEFAULT_G;
    bool hit = (force >= thresh);

    if (hit) {
        if (!sd->active) {
            sd->active = true;
            sd->hold_t = 0.0f;
            sd->gap_t = 0.0f;
            sd->score = 0.0f;
        } else {
            /* 把上一次有效力度到这一次之间的过零间隙并入有效跨度 */
            sd->hold_t += sd->gap_t;
        }
        sd->gap_t = 0.0f;

        /* 力度越大权重越高（封顶防单次超强碰撞）；累计的是“力度分”而不是固定时长 */
        float w = force / thresh;
        if (w > SHAKE_FORCE_WEIGHT_MAX) w = SHAKE_FORCE_WEIGHT_MAX;
        sd->score += w * dt;
        sd->hold_t += dt;

        if (sd->score >= SHAKE_FORCE_SCORE_TRIGGER && sd->hold_t >= SHAKE_MIN_ACTIVE_S) {
            shake_det_reset_progress(sd);
            sd->cooldown = SHAKE_COOLDOWN_S;
            return true;
        }
    } else if (sd->active) {
        sd->gap_t += dt;
        sd->score -= SHAKE_SCORE_DECAY_S * dt;
        if (sd->score < 0.0f) sd->score = 0.0f;
        if (sd->gap_t > SHAKE_GAP_S || sd->score <= 0.0f) {
            /* 静默太久或力度分衰减完：说明停手/力度不够，清零重计 */
            shake_det_reset_progress(sd);
        }
    }
    return false;
}