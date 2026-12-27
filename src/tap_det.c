#include "tap_det.h"
#include <math.h>
#include <string.h>
#include "sim_config.h"

static float vec_norm3(const float v[3])
{
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

void tap_det_init(tap_det_t *s)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->prev_t = 0.0f;
    s->warm_until_t = 0.0f;
    s->last_accepted_t = 0.0f;
    s->seq_last_t = 0.0f;
}

static void emit_sequence(tap_det_t *s, float t_sec, tap_event_t *out, int max_out, int *n)
{
    if (!out || *n >= max_out || s->seq_count == 0) return;
    tap_event_t *e = &out[(*n)++];
    memset(e, 0, sizeof(*e));
    e->kind = TAP_EVT_SEQUENCE;
    e->t_sec = t_sec;
    e->count = s->seq_count;
    e->mean_interval_ms = (s->seq_count > 1)
        ? (s->seq_interval_sum_s / (float)(s->seq_count - 1)) * 1000.0f
        : 0.0f;
    s->seq_count = 0;
    s->seq_last_t = 0.0f;
    s->seq_interval_sum_s = 0.0f;
}

static void cancel_sequence(tap_det_t *s)
{
    s->seq_count = 0;
    s->seq_last_t = 0.0f;
    s->seq_interval_sum_s = 0.0f;
}

static void emit_impulse_reject(tap_event_t *out, int max_out, int *n,
                                float t_sec, uint8_t reason, float peak_g,
                                float width_ms, float jerk_gps)
{
    if (!out || *n >= max_out) return;
    tap_event_t *e = &out[(*n)++];
    memset(e, 0, sizeof(*e));
    e->kind = TAP_EVT_IMPULSE;
    e->accepted = 0;
    e->reason = reason;
    e->t_sec = t_sec;
    e->peak_g = peak_g;
    e->width_ms = width_ms;
    e->jerk_gps = jerk_gps;
}

int tap_det_update(tap_det_t *s, float t_sec, const float accel_g[3],
                   tap_event_t *out, int max_out)
{
    if (!s || !accel_g || !out || max_out <= 0) return 0;
    int n = 0;

    /* ---- 首次样本：初始化重力基准并进入短暂稳定期 ---- */
    if (!s->primed) {
        for (int i = 0; i < 3; i++) {
            s->grav_lp[i] = accel_g[i];
            s->prev_lin_vec[i] = 0.0f;
        }
        s->primed = true;
        s->active = false;
        s->too_long = false;
        s->seq_count = 0;
        s->quiet_s = 0.0f;
        s->prev_t = t_sec;
        s->warm_until_t = t_sec + TAP_WARMUP_S;
        return 0;
    }

    float dt = t_sec - s->prev_t;
    if (dt <= 0.0f) {
        return 0;   /* 重复时间戳/时钟异常：忽略该样本 */
    }
    /* 采样任务异常停顿（恢复/阻塞）或时间跳变：结算旧序列并重新建立基准，避免误判 */
    if (dt > 0.10f) {
        emit_sequence(s, t_sec, out, max_out, &n);
        for (int i = 0; i < 3; i++) {
            s->grav_lp[i] = accel_g[i];
            s->prev_lin_vec[i] = 0.0f;
        }
        s->active = false;
        s->too_long = false;
        s->quiet_s = 0.0f;
        s->prev_t = t_sec;
        s->warm_until_t = t_sec + 0.10f;
        return n;
    }
    s->prev_t = t_sec;

    /* ---- 先检查上一串连击是否已经静默超时（有脉冲正在跟踪时延后到脉冲结束） ---- */
    if (!s->active && s->seq_count > 0 &&
        (t_sec - s->seq_last_t) >= TAP_SEQ_GAP_S) {
        emit_sequence(s, t_sec, out, max_out, &n);
    }

    /* ---- 慢速低通估计重力/零偏，得到线性加速度矢量 ---- */
    float alpha = dt / (TAP_GRAV_TAU_S + dt);
    float lin_vec[3];
    for (int i = 0; i < 3; i++) {
        s->grav_lp[i] += (accel_g[i] - s->grav_lp[i]) * alpha;
        lin_vec[i] = accel_g[i] - s->grav_lp[i];
    }
    float lin = vec_norm3(lin_vec);

    /* 起始跃变：用矢量差/dt，方向突变也能捕捉；重复样本差为 0 */
    float diff[3] = {
        lin_vec[0] - s->prev_lin_vec[0],
        lin_vec[1] - s->prev_lin_vec[1],
        lin_vec[2] - s->prev_lin_vec[2],
    };
    float jerk = vec_norm3(diff) / dt;
    for (int i = 0; i < 3; i++) s->prev_lin_vec[i] = lin_vec[i];

    /* 启动稳定期：只更新基准与历史样本，不接受手势 */
    if (t_sec < s->warm_until_t) {
        if (s->active) s->active = false;
        s->quiet_s = (lin <= TAP_END_G) ? (s->quiet_s + dt) : 0.0f;
        return n;
    }

    if (!s->active) {
        if (lin <= TAP_END_G) {
            s->quiet_s += dt;
            if (s->quiet_s > 1.0f) s->quiet_s = 1.0f;
            s->rising_s = 0.0f;
            s->rise_quiet_s = 0.0f;
        } else {
            /* 离开安静基线进入上升沿：记住上升前的安静时长；
             * 若在结束/起始阈值之间磨蹭超过 60ms，则视为慢动作，不再算安静敲击 */
            if (s->rising_s <= 0.0f) {
                s->rise_quiet_s = s->quiet_s;
                s->rising_s = dt;
            } else {
                s->rising_s += dt;
                if (s->rising_s > 0.060f) s->rise_quiet_s = 0.0f;
            }
            s->quiet_s = 0.0f;
            if (lin >= TAP_ONSET_G && s->rise_quiet_s >= TAP_MIN_QUIET_S) {
                /* 安静基线之后出现陡峭上升沿：开始跟踪一个脉冲 */
                s->active = true;
                s->too_long = false;
                s->start_t = t_sec;
                s->peak_g = lin;
                s->onset_jerk_gps = jerk;
                s->quiet_s = 0.0f;
                s->rising_s = 0.0f;
                s->rise_quiet_s = 0.0f;
            }
        }
        return n;
    }

    /* ---- 正在跟踪脉冲：更新峰值/宽度 ---- */
    if (lin > s->peak_g) s->peak_g = lin;
    if ((t_sec - s->start_t) > TAP_MAX_WIDTH_S) s->too_long = true;

    if (lin > TAP_END_G) {
        return n;   /* 还没回落，继续等 */
    }

    /* ---- 脉冲回落结束：判定 ---- */
    float width_s = t_sec - s->start_t;
    if (width_s < 0.0f) width_s = 0.0f;
    float width_ms = width_s * 1000.0f;
    float peak = s->peak_g;
    float onset_jerk = s->onset_jerk_gps;
    bool too_long = s->too_long || (width_s > TAP_MAX_WIDTH_S);
    float tap_t = s->start_t;
    s->active = false;
    s->too_long = false;
    s->quiet_s = 0.0f;
    s->rising_s = 0.0f;
    s->rise_quiet_s = 0.0f;

    if (too_long) {
        /* 持续晃动/快速翻转：不是敲击，并取消未完成连击序列避免误触发 */
        emit_impulse_reject(out, max_out, &n, tap_t, TAP_REJECT_WIDTH,
                            peak, width_ms, onset_jerk);
        cancel_sequence(s);
        return n;
    }
    if (peak < TAP_MIN_PEAK_G) {
        emit_impulse_reject(out, max_out, &n, tap_t, TAP_REJECT_PEAK,
                            peak, width_ms, onset_jerk);
        cancel_sequence(s);
        return n;
    }
    if (onset_jerk < TAP_MIN_JERK_GPS) {
        emit_impulse_reject(out, max_out, &n, tap_t, TAP_REJECT_JERK,
                            peak, width_ms, onset_jerk);
        cancel_sequence(s);
        return n;
    }

    /* 同一次敲击的余震/回弹：忽略，不打断当前连击序列 */
    if (s->has_accepted && (tap_t - s->last_accepted_t) < TAP_MIN_INTERVAL_S) {
        emit_impulse_reject(out, max_out, &n, tap_t, TAP_REJECT_BOUNCE,
                            peak, width_ms, onset_jerk);
        return n;
    }

    /* ---- 有效敲击：计入连击序列 ---- */
    float interval_s = 0.0f;
    if (s->seq_count == 0) {
        s->seq_count = 1;
        s->seq_interval_sum_s = 0.0f;
    } else {
        float gap_s = tap_t - s->seq_last_t;
        if (gap_s > TAP_SEQ_GAP_S) {
            /* 理论上前面的超时已结算；这里兜底拆成新序列 */
            emit_sequence(s, tap_t, out, max_out, &n);
            s->seq_count = 1;
            s->seq_interval_sum_s = 0.0f;
        } else if (s->seq_count < TAP_MAX_COUNT) {
            interval_s = gap_s;
            s->seq_interval_sum_s += interval_s;
            s->seq_count++;
        } else {
            /* 已到上限，保持最大计数 */
            interval_s = gap_s;
        }
    }
    s->seq_last_t = tap_t;
    s->last_accepted_t = tap_t;
    s->has_accepted = true;
    if (s->total_accepted < UINT32_MAX) s->total_accepted++;

    if (out && n < max_out) {
        tap_event_t *e = &out[n++];
        memset(e, 0, sizeof(*e));
        e->kind = TAP_EVT_IMPULSE;
        e->accepted = 1;
        e->reason = TAP_OK;
        e->count = s->seq_count;
        e->t_sec = tap_t;
        e->peak_g = peak;
        e->width_ms = width_ms;
        e->jerk_gps = onset_jerk;
        e->interval_ms = interval_s * 1000.0f;
    }
    return n;
}