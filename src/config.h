#pragma once
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "sim_config.h"

/* ====================================================================
 * 流体吊坠 V2（ESP32-PICO-V3 + 97 颗 WS2812 + 6 轴 IMU）硬件配置
 * --------------------------------------------------------------------
 *   主控  : ESP32-PICO-V3（4MB Flash，无 PSRAM，无天线 → 不开 WiFi）
 *   灯阵  : 97 颗 XL-1010RGBC-2812B，11x11 正圆；DIN=IO4，LED_EN=IO2
 *   IMU   : LSM6DS3TR-C(0x6A) 或 ICM-42670-P(0x68)，I2C SDA=IO32 / SCL=IO33
 *   串口  : UART0 TX=IO1(TP1) / RX=IO3(TP2)，460800 8N1（正式固件已关闭控制台；仅 ROM 下载/烧录用）
 *   按键  : BOOT = IO0(TP3)，运行时低电平 = 按下（长按 2s 重校准；深睡时也可按键唤醒）
 *   IMU中断: INT1 = IO35（仅输入/RTC GPIO，低功耗摇晃唤醒经 ext0 高电平触发深睡唤醒）
 * ==================================================================== */

/* ---------------- LED ---------------- */
#define WS2812_DATA_PINS        { GPIO_NUM_4 }
#define LED_POWER_EN_PIN        GPIO_NUM_2   /* 高电平打开 LED_VDD（上电默认关断） */

/* ---------------- 按键 ---------------- */
#define BOOT_BUTTON_PIN         GPIO_NUM_0
#define BOOT_RECAL_HOLD_MS      2000

/* ---------------- I2C / IMU ---------------- */
#define IMU_I2C_PORT            I2C_NUM_0
#define IMU_I2C_SDA_GPIO        GPIO_NUM_32
#define IMU_I2C_SCL_GPIO        GPIO_NUM_33
#define IMU_I2C_FREQ_HZ         400000  /* 两颗 IMU 均支持 Fast Mode 400kHz，读取 12 字节耗时降至约 0.4ms */
#define IMU_INT1_GPIO           GPIO_NUM_35  /* 两颗 IMU 的 INT1 均接到 IO35（输入专用 RTC GPIO） */

#define LSM6DS3_I2C_ADDR        0x6A
#define LSM6DS3_WHO_AM_I_VALUE  0x6A
#define ICM42670_I2C_ADDR       0x68
#define ICM42670_WHO_AM_I_VALUE 0x67

/* 两颗芯片同用 ±4g 加速度量程：0.122 mg/LSB = 1.22e-4 g/LSB */
#define ACCEL_G_PER_LSB         0.000122f
/* 陀螺仪量程 ±2000 dps（约 ±34.9 rad/s）换算到 rad/s */
#define DPS_TO_RAD_S            0.01745329252f
#define LSM6DS3_GYRO_RAD_PER_LSB (0.070f * DPS_TO_RAD_S)          /* 70 mdps/LSB */
#define ICM42670_GYRO_RAD_PER_LSB ((1.0f / 16.4f) * DPS_TO_RAD_S) /* 16.4 LSB/dps */