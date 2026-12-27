#pragma once
#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"
#include "driver/gpio.h"

/* LSM6DS3TR-C 最小驱动（6 轴：加速度计 + 陀螺仪，轮询读取，不启用 FIFO/中断） */

typedef struct {
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
} lsm6ds3_t;

/* 建立 I2C 总线 + 设备，并校验 WHO_AM_I。
 * 成功返回 ESP_OK；返回 LSM6DS3_ERR_ID_MISMATCH 表示 WHO_AM_I 不匹配。
 * 失败时内部已释放资源。 */
esp_err_t lsm6ds3_init(lsm6ds3_t *s, i2c_port_num_t port, uint8_t addr,
                       gpio_num_t sda, gpio_num_t scl, uint32_t freq_hz);

/* 软复位并配置：BDU+IF_INC、加速度计 416Hz / ±4g、陀螺仪 416Hz / ±2000dps（高性能模式）。 */
esp_err_t lsm6ds3_reset_and_config(lsm6ds3_t *s);

/* 读 6 轴原始数据：从 OUTX_L_G(0x22) 起突发读 12 字节（陀螺 6 + 加速度 6，小端 int16）。
 * accel/gyro 任一可为 NULL。 */
esp_err_t lsm6ds3_read_raw6(lsm6ds3_t *s, int16_t accel[3], int16_t gyro[3]);

/* 总线异常恢复：I2C 总线复位 + 重新配置传感器。 */
esp_err_t lsm6ds3_recover(lsm6ds3_t *s);

/* 进入低功耗摇晃唤醒模式：
 *   陀螺仪关闭；加速度计 26Hz/±2g 低功耗模式；唤醒阈值 500mg，连续 4 个 ODR 周期，
 *   中断锁存到 INT1 推挽高有效，用于深睡 ext0 唤醒。 */
esp_err_t lsm6ds3_enter_wake_mode(lsm6ds3_t *s, float threshold_g);

/* 清除唤醒中断锁存（读 WAKE_UP_SRC），使 INT1 回到低电平。 */
esp_err_t lsm6ds3_clear_wake_irq(lsm6ds3_t *s);

/* lsm6ds3_init 专用返回码：I2C 通讯正常但 WHO_AM_I 不是 0x6A
 * （注意：与 I2C NACK 的 ESP_ERR_INVALID_RESPONSE 区分开） */
#define LSM6DS3_ERR_ID_MISMATCH  0x2A01

/* 释放总线与设备（可重复调用）。 */
void lsm6ds3_deinit(lsm6ds3_t *s);