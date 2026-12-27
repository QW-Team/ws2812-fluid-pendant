#include "imu.h"
#include <string.h>


esp_err_t imu_init(imu_t *imu)
{
    memset(imu, 0, sizeof(*imu));
    imu->chip = IMU_CHIP_NONE;

    /* 1) 先试 V2 BOM 上的 LSM6DS3TR-C：0x6A，WHO_AM_I(0x0F)=0x6A */
    esp_err_t lsm_err = lsm6ds3_init(&imu->u.lsm, IMU_I2C_PORT, LSM6DS3_I2C_ADDR,
                                     IMU_I2C_SDA_GPIO, IMU_I2C_SCL_GPIO, IMU_I2C_FREQ_HZ);
    if (lsm_err == ESP_OK) {
        esp_err_t cfg = lsm6ds3_reset_and_config(&imu->u.lsm);
        if (cfg != ESP_OK) {
            lsm6ds3_deinit(&imu->u.lsm);
            return cfg;
        }
        imu->chip = IMU_CHIP_LSM6DS3TRC;
        return ESP_OK;
    }

    /* 2) 再试旧料 ICM-42670-P：0x68，WHO_AM_I(0x75)=0x67 */
    esp_err_t icm_err = icm42670_init(&imu->u.icm, IMU_I2C_PORT, ICM42670_I2C_ADDR,
                                      IMU_I2C_SDA_GPIO, IMU_I2C_SCL_GPIO, IMU_I2C_FREQ_HZ);
    if (icm_err == ESP_OK) {
        esp_err_t cfg = icm42670_reset_and_config(&imu->u.icm);
        if (cfg != ESP_OK) {
            icm42670_deinit(&imu->u.icm);
            return cfg;
        }
        imu->chip = IMU_CHIP_ICM42670P;
        return ESP_OK;
    }

    return ESP_ERR_NOT_FOUND;
}

esp_err_t imu_read(imu_t *imu, imu_sample_t *out)
{
    int16_t acc[3], gyr[3];
    esp_err_t err;
    switch (imu->chip) {
    case IMU_CHIP_LSM6DS3TRC:
        err = lsm6ds3_read_raw6(&imu->u.lsm, acc, gyr);
        if (err == ESP_OK) {
            for (int i = 0; i < 3; i++) {
                out->accel_g[i] = (float)acc[i] * ACCEL_G_PER_LSB;
                out->gyro_rps[i] = (float)gyr[i] * LSM6DS3_GYRO_RAD_PER_LSB;
            }
        }
        return err;
    case IMU_CHIP_ICM42670P:
        err = icm42670_read_raw6(&imu->u.icm, acc, gyr);
        if (err == ESP_OK) {
            for (int i = 0; i < 3; i++) {
                out->accel_g[i] = (float)acc[i] * ACCEL_G_PER_LSB;
                out->gyro_rps[i] = (float)gyr[i] * ICM42670_GYRO_RAD_PER_LSB;
            }
        }
        return err;
    default:
        return ESP_ERR_INVALID_STATE;
    }
}

esp_err_t imu_recover(imu_t *imu)
{
    switch (imu->chip) {
    case IMU_CHIP_LSM6DS3TRC: return lsm6ds3_recover(&imu->u.lsm);
    case IMU_CHIP_ICM42670P:  return icm42670_recover(&imu->u.icm);
    default:                  return ESP_ERR_INVALID_STATE;
    }
}

esp_err_t imu_enter_wake_mode(imu_t *imu, float threshold_g)
{
    switch (imu->chip) {
    case IMU_CHIP_LSM6DS3TRC: return lsm6ds3_enter_wake_mode(&imu->u.lsm, threshold_g);
    case IMU_CHIP_ICM42670P:  return icm42670_enter_wake_mode(&imu->u.icm, threshold_g);
    default:                  return ESP_ERR_INVALID_STATE;
    }
}

esp_err_t imu_clear_wake_irq(imu_t *imu)
{
    switch (imu->chip) {
    case IMU_CHIP_LSM6DS3TRC: return lsm6ds3_clear_wake_irq(&imu->u.lsm);
    case IMU_CHIP_ICM42670P:  return icm42670_clear_wake_irq(&imu->u.icm);
    default:                  return ESP_ERR_INVALID_STATE;
    }
}