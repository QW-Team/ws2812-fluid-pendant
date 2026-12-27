#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "config.h"
#include "lsm6ds3.h"
#include "icm42670.h"

/* IMU 抽象层：自动识别 LSM6DS3TR-C / ICM-42670-P，输出 6 轴物理量 */

typedef enum {
    IMU_CHIP_NONE = 0,
    IMU_CHIP_LSM6DS3TRC,
    IMU_CHIP_ICM42670P,
} imu_chip_t;

typedef struct {
    imu_chip_t chip;
    union {
        lsm6ds3_t lsm;
        icm42670_t icm;
    } u;
    uint32_t error_count;
} imu_t;

typedef struct {
    float accel_g[3];     /* 加速度计原始读数，单位 g（含零偏，未校准） */
    float gyro_rps[3];    /* 陀螺仪角速度，单位 rad/s（含零偏，未校准） */
} imu_sample_t;

/* 识别芯片并初始化 6 轴（加速度计 ±4g + 陀螺仪 ±2000dps，400/416Hz；主循环按 FPS 档位取最新快照） */
esp_err_t imu_init(imu_t *imu);

/* 读取 6 轴：先拿 int16 原始值，再换算成 g 与 rad/s */
esp_err_t imu_read(imu_t *imu, imu_sample_t *out);

/* 总线异常恢复（重配芯片） */
esp_err_t imu_recover(imu_t *imu);

/* 进入低功耗摇晃唤醒模式：加速度计低功耗 + WOM/唤醒中断从 INT1 锁存输出高电平，
 * 供 ESP32 深睡 ext0（IO35 高电平）唤醒。 */
esp_err_t imu_enter_wake_mode(imu_t *imu, float threshold_g);

/* 清除唤醒中断锁存，使 INT1 回到低电平 */
esp_err_t imu_clear_wake_irq(imu_t *imu);

