#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "sim_config.h"

/* 校准数学模块（纯计算，无硬件依赖，可在 PC 上做单元测试）
 *
 * 屏幕/机体右手坐标系：x 向右、y 向下、z 垂直屏幕向里。
 * 加速度计测的是比力（静止时 = -重力方向），所以：
 *   raw_accel = -Q * b_i + off      （b_i 为该面期望的"重力向下"方向）
 * 校准时对 6 面 (m_i = -raw_accel, b_i) 做 Procrustes 刚体配准：
 *   1) 去均值：H = Σ (m_i - m̄)(b_i - b̄)^T
 *   2) 极分解（Newton 迭代）：Q = polar(H)  （屏幕系 -> 传感器系）
 *   3) 平移项：c = m̄ - Q b̄；加速度零偏 accel_bias = -c（原始加速度域）
 *   4) R = Q^T（传感器系 -> 屏幕系），scale_gain 为模长比例增益（≈1）
 * 运行时：
 *   a_down_screen = R * (-(raw_accel - accel_bias)) * scale_gain
 *   gyro_screen   = R * (raw_gyro - gyro_bias)
 */

#define CALIB_MAGIC     0x464C5032u   /* "FLP2" */
#define CALIB_VERSION   1

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved;
    float accel_bias[3];   /* 加速度计零偏，单位 g（原始传感器坐标系） */
    float gyro_bias[3];    /* 陀螺仪零偏，rad/s（原始传感器坐标系） */
    float R[9];            /* 行主序 3x3：传感器系 -> 屏幕系 */
    float scale_gain;      /* 加速度计模长增益（≈1.0） */
    uint32_t crc32;        /* 前面字段的 CRC32 */
} imu_calib_t;

/* 各面放置时"重力向下"在屏幕坐标系中的期望单位向量（面1..面6：平放、顶下、底下、中间平放、左下、右下）
 * 供解算与面间方向关系检测共用；旋转不变量：任意两面测量向量的点积应等于期望向量点积 */
extern const float CALIB_FACE_EXPECTED[CALIB_NUM_FACES][3];

uint32_t calib_math_crc(const imu_calib_t *c);

/* 魔数 / 版本 / CRC / R 正交性(det≈+1) / 数值有效性检查 */
bool calib_is_valid(const imu_calib_t *c);

/* 输入 6 面原始加速度均值 (g) 与陀螺均值 (rad/s)，解算并校验；失败返回 false */
bool calib_solve_math(const float face_accel[CALIB_NUM_FACES][3],
                      const float face_gyro[CALIB_NUM_FACES][3],
                      imu_calib_t *out);

/* 运行时把 6 轴原始数据映射到屏幕坐标系 */
void calib_apply(const imu_calib_t *c, const float accel_g[3], const float gyro_rps[3],
                 float a_down_screen[3], float gyro_screen[3]);