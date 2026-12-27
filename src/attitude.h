#pragma once
#include <stdbool.h>
#include "sim_config.h"

/* 6 轴姿态融合（Mahony 互补滤波）
 *
 * 坐标系（屏幕/机体右手系）：x 向右、y 向下、z 垂直屏幕向里。
 * 输入 a_down：校准后的"重力向下"单位向量（静止时模长≈1g），表达在屏幕坐标系；
 * 输入 gyro  ：校准后的角速度（rad/s），表达在屏幕坐标系。
 * 输出 v     ：融合后的重力向下单位向量（屏幕坐标系），
 *              v.x/v.y 直接作为 2D 重力方向；v 的更新会即时跟随陀螺仪转动，
 *              避免晃动时的线性加速度把重力方向带偏。
 */

typedef struct {
    float q[4];          /* w,x,y,z：机体(屏幕) -> 世界（世界 +Z = 重力向下） */
    float integral[3];   /* 陀螺零偏积分修正 (rad/s) */
    bool initialized;
} attitude_t;

/* 用当前校准后的重力向下向量初始化四元数（无需等待收敛） */
void attitude_init(attitude_t *att, const float a_down[3]);

/* 每帧更新：dt 秒；a_down 为校准后重力向下向量（g，不要求归一化）；gyro 为校准后角速度 rad/s */
void attitude_update(attitude_t *att, float dt, const float a_down[3], const float gyro[3]);

/* 取融合后的重力向下单位向量（屏幕坐标系） */
void attitude_get_gravity_down(const attitude_t *att, float g_down[3]);

