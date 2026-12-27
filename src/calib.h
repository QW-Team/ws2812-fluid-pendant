#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "calib_math.h"

/* ====================================================================
 * 6 面校准流程（平放 → 上 → 下 → 中间平放 → 左 → 右）：
 *   - 中间平放面用中心点白闪提示，其余边用对应边中点白闪提示；
 *   - UI：全红准备 → 3-2-1 倒计时 → 绿灯呼吸采样 2s → 方向提示灯 → …
 *   - 解算/校验见 calib_math.c；本模块负责 NVS 持久化、UI 与状态机。
 * ==================================================================== */

typedef enum {
    CALIB_ST_IDLE = 0,     /* 正常运行 */
    CALIB_ST_START_RED,    /* 全红 1s：提示平放准备第一面 */
    CALIB_ST_COUNTDOWN,    /* 3→2→1 白色数字倒计时 3s */
    CALIB_ST_WAIT_STABLE,  /* 琥珀色脉冲：晃动过大/未放稳，持续提示直到稳定 0.5s 才开始采样 */
    CALIB_ST_SAMPLE,       /* 全绿呼吸 2s：采样当前面（中途晃动会放弃本次采样并回到等待稳定） */
    CALIB_ST_HINT,         /* 边中点单灯白闪 1s：提示下一面朝向 */
    CALIB_ST_COMPUTE,      /* 解算 + 校验 + 写 NVS */
    CALIB_ST_SUCCESS,      /* 绿色对勾 2.5s → 进入正常模式 */
    CALIB_ST_FAIL,         /* 红闪 3 次 1.5s → 从第一步重新开始 */
} calib_state_t;

typedef struct {
    calib_state_t state;
    float t;                 /* 当前状态已持续时间 (s) */
    int face;                /* 当前倒计时/采样面 0..CALIB_NUM_FACES-1 */
    int hint_face;           /* HINT 状态将要提示的面 0..CALIB_NUM_FACES-1 */
    float stable_time;       /* WAIT_STABLE 中连续稳定的累计时间 (s) */
    uint32_t sample_n;
    float sum_a[3];
    float sum_a2[3];
    float sum_g[3];
    float face_accel[CALIB_NUM_FACES][3];   /* 每面原始加速度均值 (g) */
    float face_gyro[CALIB_NUM_FACES][3];    /* 每面原始陀螺均值 (rad/s) */
    imu_calib_t result;
    bool has_result;
} calib_ctx_t;

/* ---------- NVS 持久化 ---------- */
bool calib_load(imu_calib_t *c);                        /* 从 NVS 读取并校验 */
bool calib_save(const imu_calib_t *c);                  /* 写 NVS 并提交 */

/* ---------- 校准流程状态机 ---------- */
/* 开始（或重新开始）校准：清零采样、进入全红准备状态 */
void calib_begin(calib_ctx_t *c);

/* 立即中止校准流程（例如甩动退出），保留 NVS 中原有校准数据 */
void calib_abort(calib_ctx_t *c);

/* 每帧推进：dt 秒；accel_g/gyro_rps 为 IMU 原始读数。
 * 内部会直接驱动 LED 显示并调用 ws2812_show_raw()。
 * 返回 true 表示本帧校准刚成功完成并已写入 NVS（同时 state 回到 IDLE）。 */
bool calib_update(calib_ctx_t *c, float dt, const float accel_g[3], const float gyro_rps[3]);

/* 当前是否处于校准流程中 */
static inline bool calib_is_active(const calib_ctx_t *c)
{
    return c->state != CALIB_ST_IDLE;
}