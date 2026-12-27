#pragma once
#include <stdint.h>
#include <stdbool.h>

/* 敲击手势检测（纯 C，可主机测试）
 *
 * 输入：400/416Hz IMU 的原始加速度三轴（g），无需校准、与设备朝向无关。
 * 原理：慢速低通估计重力+零偏，取线性加速度矢量模长：
 *   - 短促尖峰（上升沿 jerk 大、宽度 ≤ TAP_MAX_WIDTH_S、峰值 ≥ TAP_MIN_PEAK_G）判为一次敲击；
 *   - 同一敲击的机械余震在 100ms 最小间隔内忽略（BOUNCE，不计入也不取消当前序列）；
 *   - 持续晃动/快速翻转超宽（> TAP_MAX_WIDTH_S）按 WIDTH 拒绝并取消未完成序列，防误触；
 *   - 连续敲击间隔 ≤ 450ms 归为同一串，最后一次敲击后静默 450ms 结算输出总数。 */

typedef enum {
    TAP_EVT_NONE = 0,
    TAP_EVT_IMPULSE,     /* 单个脉冲结束（accepted=1 计入连击；accepted=0 被拒） */
    TAP_EVT_SEQUENCE,    /* 一串连击静默超时结算，count 为总次数 */
} tap_evt_kind_t;

typedef enum {
    TAP_OK = 0,
    TAP_REJECT_JERK,     /* 上升沿不够陡（缓慢抬手/倾斜） */
    TAP_REJECT_PEAK,     /* 峰值不足（轻碰/噪声） */
    TAP_REJECT_WIDTH,    /* 脉冲太宽（晃动/翻转/持续运动） */
    TAP_REJECT_BOUNCE,   /* 同一敲击的回弹余震（未到最小间隔） */
} tap_reject_t;

typedef struct {
    uint8_t kind;          /* tap_evt_kind_t */
    uint8_t accepted;      /* 仅 IMPULSE 有效：1=有效敲击，0=被拒 */
    uint8_t reason;        /* 仅 IMPULSE 且 accepted=0 有效：tap_reject_t */
    uint8_t count;         /* IMPULSE：本次计入后当前连击数；SEQUENCE：最终连击数 */
    float   t_sec;         /* 事件时间（秒） */
    float   peak_g;        /* 脉冲峰值线性加速度 (g) */
    float   width_ms;      /* 脉冲宽度 (ms) */
    float   jerk_gps;      /* 起始跃变 (g/s) */
    float   interval_ms;   /* 距上一次有效敲击的间隔 (ms，首次为 0) */
    float   mean_interval_ms; /* SEQUENCE：平均间隔（单次为 0） */
} tap_event_t;

typedef struct {
    bool    primed;
    float   prev_t;
    float   warm_until_t;
    float   quiet_s;         /* 当前连续低于 TAP_END_G 的安静时长 */
    float   rising_s;        /* 从安静基线离开后、尚未达到 TAP_ONSET_G 的上升时长 */
    float   rise_quiet_s;    /* 本次上升前累计的安静时长（用于敲击前安静门控） */
    float   grav_lp[3];
    float   prev_lin_vec[3];

    bool    active;          /* 正在跟踪一个高于 TAP_END_G 的脉冲 */
    bool    too_long;        /* 已超过最大宽度（仍保持 active 等回落到结束阈值） */
    float   start_t;
    float   peak_g;
    float   onset_jerk_gps;

    bool    has_accepted;
    float   last_accepted_t;

    uint8_t seq_count;
    float   seq_last_t;
    float   seq_interval_sum_s;

    uint32_t total_accepted;
} tap_det_t;

void tap_det_init(tap_det_t *s);

/* 喂入一个 IMU 加速度样本（raw g，含重力）。
 * 最多向 out 写入 max_out 个事件，返回写入数量（通常 0，最多 2：结算旧序列+新脉冲结算）。 */
int tap_det_update(tap_det_t *s, float t_sec, const float accel_g[3],
                   tap_event_t *out, int max_out);