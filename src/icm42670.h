#pragma once
#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"
#include "driver/gpio.h"

/* ICM-42670-P 最小驱动（6 轴：加速度计 + 陀螺仪，轮询读取，不启用 FIFO/中断） */

typedef struct {
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
} icm42670_t;

/* 建立 I2C 总线 + 设备，并校验 WHO_AM_I(0x75)=0x67。
 * 成功返回 ESP_OK；返回 ESP_ERR_INVALID_RESPONSE 表示地址无应答(NACK)；
 * 返回 ICM42670_ERR_ID_MISMATCH 表示通讯正常但 ID 不符。
 * 失败时内部已释放资源。 */
esp_err_t icm42670_init(icm42670_t *s, i2c_port_num_t port, uint8_t addr,
                        gpio_num_t sda, gpio_num_t scl, uint32_t freq_hz);

/* 软复位并配置：加速度计 400Hz / ±4g，陀螺仪 400Hz / ±2000dps（低噪声模式）。 */
esp_err_t icm42670_reset_and_config(icm42670_t *s);

/* 读 6 轴原始数据：从 ACCEL_DATA_X1(0x0B) 起突发读 12 字节（加速度 6 + 陀螺 6，大端 int16）。
 * accel/gyro 任一可为 NULL。 */
esp_err_t icm42670_read_raw6(icm42670_t *s, int16_t accel[3], int16_t gyro[3]);

/* 总线异常恢复：I2C 总线复位 + 重新配置传感器。 */
esp_err_t icm42670_recover(icm42670_t *s);

/* 进入低功耗摇晃唤醒模式：
 *   加速度计 LP 50Hz/±4g（WUOSC 时钟）+ Wake-on-Motion（差分、任轴、连续 4 次超阈值），
 *   阈值约 0.50g/轴；陀螺仪关闭；WOM 中断从 INT1 推挽锁存输出（高有效），用于深睡 ext0 唤醒。 */
esp_err_t icm42670_enter_wake_mode(icm42670_t *s, float threshold_g);

/* 清除唤醒中断锁存（读 INT_STATUS2），使 INT1 回到低电平。 */
esp_err_t icm42670_clear_wake_irq(icm42670_t *s);

/* 释放总线与设备（可重复调用）。 */
void icm42670_deinit(icm42670_t *s);

/* icm42670_init 专用返回码：I2C 通讯正常但 WHO_AM_I 不是 0x67
 * （与 I2C NACK 的 ESP_ERR_INVALID_RESPONSE 区分开） */
#define ICM42670_ERR_ID_MISMATCH  0x2B01