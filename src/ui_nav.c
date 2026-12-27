#include "ui_nav.h"
#include <math.h>
#include <string.h>
#include "sim_config.h"
#include "nav_gesture.h"

const ui_nav_cfg_t UI_NAV_CFG_DEFAULT = {
    .swipe_threshold     = MENU_SWIPE_X_THRESHOLD,
    .swipe_release       = MENU_SWIPE_X_RELEASE,
    .confirm_y_threshold = MENU_CONFIRM_Y_THRESHOLD,
    .confirm_y_hold_min  = MENU_CONFIRM_Y_HOLD_MIN,
    .confirm_y_release   = MENU_CONFIRM_Y_RELEASE,
    .confirm_rearm_y     = MENU_CONFIRM_REARM_Y,
    .confirm_x_block     = MENU_CONFIRM_X_BLOCK,
    .confirm_x_cancel    = MENU_CONFIRM_X_CANCEL,
    .confirm_hold_s      = MENU_CONFIRM_HOLD_S,
    .smooth_tau          = MENU_SMOOTH_TAU_S,
};

const ui_nav_cfg_t UI_NAV_CFG_STOPWATCH = {
    .swipe_threshold     = SW_TILT_THRESHOLD,
    .swipe_release       = SW_TILT_RELEASE,
    .confirm_hold_s      = 0.0f,   /* 秒表不启用前推确认；退出统一用全局摇晃 */
    .smooth_tau          = SW_SMOOTH_TAU_S,
};

void ui_nav_reset_baseline(ui_nav_t *n)
{
    if (!n) return;
    n->pitch_base = 0.0f;
    n->pitch_base_set = false;
    n->pitch_watch = 0.0f;
    n->pitch_still_t = 0.0f;
    n->pitch_settle_t = 0.0f;
    n->pitch_watch_valid = false;
    n->filter_primed = false;
}

void ui_nav_wait_neutral(ui_nav_t *n, bool wait_for_release)
{
    if (!n) return;
    n->ignore_until_neutral = true;
    n->pitch_confirm = n->pitch;
    n->pitch_confirm_wait = wait_for_release;
    n->x = 0.0f;
    n->y = 0.0f;
    n->swipe_dir = 0;
    n->hold_active = false;
    n->hold_t = 0.0f;
    n->confirm_latched = false;
    n->pitch_settle_t = 0.0f;
    n->pitch_still_t = 0.0f;
    n->pitch_watch_valid = false;
    n->locked = true;
}

void ui_nav_init(ui_nav_t *n, bool wait_neutral)
{
    if (!n) return;
    memset(n, 0, sizeof(*n));
    if (wait_neutral) {
        ui_nav_wait_neutral(n, false);
        ui_nav_reset_baseline(n);
    }
}

static uint32_t nav_lock_frame(ui_nav_t *n)
{
    n->x = 0.0f;
    n->y = 0.0f;
    n->hold_active = false;
    n->hold_t = 0.0f;
    n->swipe_dir = 0;
    n->locked = true;
    return UI_NAV_EVT_NONE;
}

uint32_t ui_nav_update(ui_nav_t *n, float dt, const float g_down[3],
                       const ui_nav_cfg_t *cfg, uint32_t flags)
{
    if (!n || !g_down || !cfg || dt <= 0.0f) return UI_NAV_EVT_NONE;
    if (dt > 0.25f) dt = 0.25f;   /* 覆盖 5FPS（200ms 帧间隔） */
    n->rebased = false;
    n->locked = false;

    float pitch = nav_pitch_angle(g_down);
    bool pose_ok = nav_pose_ok(g_down);
    n->pitch = pitch;
    n->pose_ok = pose_ok;

    /* ---- 1) 建立中性俯仰基准：姿态连续稳定 MENU_BASE_SETTLE_S 才锁定 ---- */
    if (!n->pitch_base_set) {
        if (pose_ok) {
            if (!n->pitch_watch_valid ||
                fabsf(pitch - n->pitch_watch) > MENU_PITCH_PUSH_EPS_RAD) {
                n->pitch_watch_valid = true;
                n->pitch_watch = pitch;
                n->pitch_settle_t = 0.0f;
            } else if (n->pitch_settle_t < MENU_BASE_SETTLE_S) {
                n->pitch_settle_t += dt;
            }
            if (n->pitch_settle_t >= MENU_BASE_SETTLE_S) {
                n->pitch_base = pitch;
                n->pitch_base_set = true;
                n->pitch_watch = pitch;
                n->pitch_watch_valid = true;
                n->pitch_settle_t = 0.0f;
                n->pitch_still_t = 0.0f;
            }
        } else {
            n->pitch_watch_valid = false;
            n->pitch_settle_t = 0.0f;
        }
    }

    if (!n->pitch_base_set) {
        /* 基准未建立：不接受任何手势，等姿态稳定 */
        n->filter_primed = false;
        return nav_lock_frame(n);
    }

    float pitch_delta = nav_pitch_delta(pitch, n->pitch_base);

    /* 大幅负向换姿态（倒置/换持握方向）立即重设基准并清干净旧手势。
     * 正向超过阈值是持续前推，必须保留进度不能重设。 */
    if (pose_ok && pitch_delta < -MENU_PITCH_REBASE_RAD) {
        n->pitch_base = pitch;
        pitch_delta = 0.0f;
        n->pitch_watch = pitch;
        n->pitch_watch_valid = true;
        n->pitch_settle_t = 0.0f;
        n->pitch_still_t = 0.0f;
        n->x = 0.0f;
        n->y = 0.0f;
        n->hold_t = 0.0f;
        n->hold_active = false;
        n->swipe_dir = 0;
        n->confirm_latched = false;
        n->rebased = true;
    }

    float rx = pose_ok ? g_down[0] : 0.0f;
    /* 保持/已确认期间即使屏幕压出有效姿态范围，也保持前推分量，不因姿态门限取消 */
    bool forward_active = n->hold_active || n->confirm_latched;
    float rf = (pose_ok || forward_active) ? nav_confirm_rf(pitch_delta) : 0.0f;

    /* ---- 2) 等待回中：吸收进入模式/确认后/摇晃退出后的残余倾斜 ---- */
    if (n->ignore_until_neutral) {
        if (n->pitch_confirm_wait && pose_ok &&
            fabsf(pitch - n->pitch_confirm) > MENU_CONFIRM_RELEASE_RAD) {
            n->pitch_confirm_wait = false;   /* 已从确认前推姿态回摆，可接受稳定新姿态 */
        }
        bool near_neutral = pose_ok &&
                            fabsf(rx) < cfg->swipe_release &&
                            fabsf(rf) < cfg->confirm_y_release;
        if (near_neutral) {
            n->pitch_settle_t = 0.0f;
            n->pitch_confirm_wait = false;
            n->ignore_until_neutral = false;
            n->filter_primed = false;
        } else if (pose_ok && !n->pitch_confirm_wait) {
            if (!n->pitch_watch_valid ||
                fabsf(pitch - n->pitch_watch) > MENU_PITCH_PUSH_EPS_RAD) {
                n->pitch_watch_valid = true;
                n->pitch_watch = pitch;
                n->pitch_settle_t = 0.0f;
            } else if (n->pitch_settle_t < MENU_BASE_SETTLE_S) {
                n->pitch_settle_t += dt;
            }
            if (n->pitch_settle_t >= MENU_BASE_SETTLE_S) {
                n->pitch_base = pitch;
                n->pitch_watch_valid = true;
                n->pitch_watch = pitch;
                n->pitch_settle_t = 0.0f;
                n->pitch_still_t = 0.0f;
                if (fabsf(rx) < cfg->swipe_release) {
                    n->ignore_until_neutral = false;
                    n->filter_primed = false;
                }
            }
        } else if (!n->pitch_confirm_wait) {
            n->pitch_watch_valid = false;
            n->pitch_settle_t = 0.0f;
        } else {
            /* 仍保持确认前推姿态：不重设基准，继续等回摆/回中 */
            n->pitch_settle_t = 0.0f;
        }
        return nav_lock_frame(n);
    }

    if (flags & UI_NAV_FLAG_BLOCKED) {
        return nav_lock_frame(n);
    }

    /* ---- 3) 倾角平滑 ---- */
    float alpha = 1.0f - expf(-dt / cfg->smooth_tau);
    if (!n->filter_primed) {
        n->x = rx;
        n->y = rf;
        n->filter_primed = true;
    } else {
        n->x += (rx - n->x) * alpha;
        n->y += (rf - n->y) * alpha;
    }

    /* ---- 4) 中性持握角跟踪 ----
     * 回拉立即跟随到最低点（回拉后再前推同样按 60° 触发）；
     * 前推中不跟随；静止 MENU_PITCH_RECENTER_DELAY_S 后才缓慢跟随新持握角。 */
    if (pitch_delta < 0.0f) {
        if (!n->hold_active && !n->confirm_latched) {
            n->pitch_base = pitch;
            n->pitch_watch = pitch;
            n->pitch_still_t = 0.0f;
        }
    } else if (pose_ok && !n->hold_active && !n->confirm_latched) {
        if (fabsf(pitch - n->pitch_watch) > MENU_PITCH_PUSH_EPS_RAD) {
            n->pitch_watch = pitch;
            n->pitch_still_t = 0.0f;
        } else if (n->pitch_still_t < 10.0f) {
            n->pitch_still_t += dt;
        }
        if (n->pitch_still_t >= MENU_PITCH_RECENTER_DELAY_S) {
            float beta = 1.0f - expf(-dt / MENU_PITCH_BASE_TAU_S);
            n->pitch_base += pitch_delta * beta;
        }
    } else {
        n->pitch_still_t = 0.0f;
        n->pitch_watch = pitch;
    }

    /* ---- 5) 左右滑动：滞后阈值 + 单次锁存；直接甩到对侧可立即触发反向 ---- */
    uint32_t evt = UI_NAV_EVT_NONE;
    if (!(flags & UI_NAV_FLAG_NO_SWIPE)) {
        if (n->swipe_dir != 0) {
            if (n->swipe_dir > 0 && n->x <= -cfg->swipe_threshold) {
                n->swipe_dir = -1;
                evt |= UI_NAV_EVT_SWIPE_LEFT;
            } else if (n->swipe_dir < 0 && n->x >= cfg->swipe_threshold) {
                n->swipe_dir = +1;
                evt |= UI_NAV_EVT_SWIPE_RIGHT;
            } else if (fabsf(n->x) < cfg->swipe_release) {
                n->swipe_dir = 0;
            }
        } else {
            if (n->x >= cfg->swipe_threshold) {
                n->swipe_dir = +1;
                evt |= UI_NAV_EVT_SWIPE_RIGHT;
            } else if (n->x <= -cfg->swipe_threshold) {
                n->swipe_dir = -1;
                evt |= UI_NAV_EVT_SWIPE_LEFT;
            }
        }
    } else if (fabsf(n->x) < cfg->swipe_release) {
        n->swipe_dir = 0;
    }

    /* ---- 6) 前推确认：过阈值 + 保持 confirm_hold_s 才触发 ---- */
    if (cfg->confirm_hold_s > 0.0f && !(flags & UI_NAV_FLAG_NO_CONFIRM)) {
        /* 已确认后只要明显回摆到确认阈值以下（低于 confirm_rearm_y，约51°）就重新允许下一次确认；
         * 不再要求拉回接近中性（旧值 0.10≈6°）才解锁，避免出现“绿点亮了却不触发”。 */
        if (n->y < cfg->confirm_rearm_y) n->confirm_latched = false;
        if (!n->confirm_latched) {
            if (!n->hold_active) {
                if (n->y >= cfg->confirm_y_threshold &&
                    fabsf(n->x) <= cfg->confirm_x_block) {
                    n->hold_active = true;
                    n->hold_t = 0.0f;
                }
            } else if (n->y >= cfg->confirm_y_hold_min &&
                       fabsf(n->x) <= cfg->confirm_x_cancel) {
                n->hold_t += dt;
                if (n->hold_t >= cfg->confirm_hold_s) {
                    n->hold_active = false;
                    n->hold_t = 0.0f;
                    n->confirm_latched = true;
                    evt |= UI_NAV_EVT_CONFIRM;
                }
            } else {
                n->hold_active = false;
                n->hold_t = 0.0f;
            }
        }
    } else {
        n->hold_active = false;
        n->hold_t = 0.0f;
        n->confirm_latched = false;
    }

    return evt;
}