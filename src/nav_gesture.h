#pragma once
#include <math.h>
#include <stdbool.h>
#include "sim_config.h"

/* 菜单 / 游戏选择页共用的姿态手势数学。
 * 所有页面必须统一用“相对当前中性持握姿态的俯仰变化”来判定前推：
 * 直立或平拿时前倾约 60° 触发；不能直接用绝对重力分量 -g_down[1]，
 * 否则直立/侧向开机或持握时基准偏移，会表现为要往前推很多才触发。 */

static inline bool nav_pose_ok(const float g_down[3])
{
    /* 只要求重力向量有效（非零/非异常），不能再用绝对 z 门限 MENU_FLAT_Z_MIN：
     * 本模块前推判定是“相对中性基准”的俯仰变化，直立持握向前倾 60° 时
     * g_down[2] 本来就会低于 -0.35（约 -0.5），旧门限会把姿态判为无效，
     * 表现为直立时必须一直推到前端朝下/推很多才触发，或者根本达不到 60°。
     * 基准建立阶段本身会过滤无效姿态并稳定后锁定，因此这里不再限制朝向。 */
    if (!g_down) return false;
    float n2 = g_down[0] * g_down[0] + g_down[1] * g_down[1] + g_down[2] * g_down[2];
    return n2 > 0.25f && n2 < 4.0f;
}

static inline float nav_pitch_angle(const float g_down[3])
{
    return atan2f(-g_down[1], g_down[2]);
}

static inline float nav_wrap_pi(float rad)
{
    while (rad > 3.14159265f) rad -= 6.2831853f;
    while (rad < -3.14159265f) rad += 6.2831853f;
    return rad;
}

static inline float nav_pitch_delta(float pitch, float pitch_base)
{
    return nav_wrap_pi(pitch - pitch_base);
}

static inline float nav_confirm_rf(float pitch_delta)
{
    float d = pitch_delta;
    if (d < -1.5707963f) d = -1.5707963f;
    if (d > 1.5707963f) d = 1.5707963f;
    return sinf(d);
}

static inline float nav_smooth_alpha(float dt)
{
    return 1.0f - expf(-dt / MENU_SMOOTH_TAU_S);
}