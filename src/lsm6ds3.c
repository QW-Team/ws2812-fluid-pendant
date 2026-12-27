#include "lsm6ds3.h"
#include <stdbool.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "config.h"

/* LSM6DS3TR-C 寄存器（datasheet Rev.8） */
#define REG_WHO_AM_I     0x0F   /* 读回 0x6A */
#define REG_CTRL1_XL     0x10   /* 加速度计 ODR + 满量程 */
#define REG_CTRL2_G      0x11   /* 陀螺仪 ODR + 满量程 */
#define REG_CTRL3_C      0x12   /* BDU / IF_INC / SW_RESET */
#define REG_CTRL6_C      0x15   /* [4] XL_HM_MODE: 1=低功耗加速度计 */
#define REG_WAKE_UP_SRC  0x1B   /* 唤醒源状态，读清锁存 */
#define REG_OUTX_L_G     0x22   /* 0x22..0x27: 陀螺 X/Y/Z 小端；0x28..0x2D: 加速度 X/Y/Z 小端 */
#define REG_OUTX_L_XL    0x28   /* 0x28..0x2D: X/Y/Z 加速度小端 */
#define REG_TAP_CFG      0x58   /* bit7 INTERRUPTS_ENABLE, bit0 LIR 锁存 */
#define REG_WAKE_UP_THS  0x5B   /* [5:0] WK_THS，LSB=FS_XL/64 */
#define REG_WAKE_UP_DUR  0x5C   /* [6:5] WAKE_DUR */
#define REG_MD1_CFG      0x5E   /* bit5 INT1_WU */

#define CTRL3_C_SW_RESET 0x01
#define CTRL3_C_IF_INC   0x04
#define CTRL3_C_BDU      0x40

/* CTRL1_XL: ODR_XL[7:4]=0110 -> 416Hz, FS_XL[3:2]=10 -> ±4g (0.122 mg/LSB) */
#define CTRL1_XL_VALUE   0x68
/* CTRL2_G: ODR_G[7:4]=0110 -> 416Hz, FS_G[3:2]=11 -> ±2000dps (70 mdps/LSB), FS_125=0 */
#define CTRL2_G_VALUE    0x6C
/* 低功耗摇晃唤醒配置 */
#define CTRL1_XL_WAKE    0x20   /* ODR_XL=0010 -> 26Hz, FS_XL=00 -> ±2g（WK_THS LSB=31.25mg） */
#define CTRL6_C_WAKE     0x10   /* XL_HM_MODE=1 -> 加速度计低功耗模式 */
#define TAP_CFG_WAKE     0x81   /* INTERRUPTS_ENABLE=1 | LIR=1（锁存中断，保持到读状态） */
#define WAKE_THS_WAKE    0x10   /* 16 * 31.25mg = 500mg 唤醒阈值，避免轻碰/放下就误唤醒 */
#define WAKE_DUR_WAKE    0x60   /* WAKE_DUR=11 -> 连续 4 个 ODR 周期（约 154ms@26Hz） */
#define MD1_CFG_WAKE     0x20   /* INT1_WU=1：唤醒事件路由到 INT1 */
#define I2C_TIMEOUT_MS   100

static esp_err_t write_reg(lsm6ds3_t *s, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(s->dev, buf, sizeof(buf), I2C_TIMEOUT_MS);
}

static esp_err_t read_regs(lsm6ds3_t *s, uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(s->dev, &reg, 1, buf, len, I2C_TIMEOUT_MS);
}

void lsm6ds3_deinit(lsm6ds3_t *s)
{
    if (s->dev) {
        i2c_master_bus_rm_device(s->dev);
        s->dev = NULL;
    }
    if (s->bus) {
        i2c_del_master_bus(s->bus);
        s->bus = NULL;
    }
}

esp_err_t lsm6ds3_init(lsm6ds3_t *s, i2c_port_num_t port, uint8_t addr,
                       gpio_num_t sda, gpio_num_t scl, uint32_t freq_hz)
{
    memset(s, 0, sizeof(*s));

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = port,
        .sda_io_num = sda,
        .scl_io_num = scl,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,   /* 板上另有 4.7k 外部上拉 */
    };
    esp_err_t err = i2c_new_master_bus(&bus_cfg, &s->bus);
    if (err != ESP_OK) {
        s->bus = NULL;
        return err;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = freq_hz,
    };
    err = i2c_master_bus_add_device(s->bus, &dev_cfg, &s->dev);
    if (err != ESP_OK) {
        s->dev = NULL;
        lsm6ds3_deinit(s);
        return err;
    }

    uint8_t id = 0;
    err = read_regs(s, REG_WHO_AM_I, &id, 1);
    if (err != ESP_OK) {
        lsm6ds3_deinit(s);
        return err;
    }
    if (id != LSM6DS3_WHO_AM_I_VALUE) {
        lsm6ds3_deinit(s);
        return LSM6DS3_ERR_ID_MISMATCH;
    }
    return ESP_OK;
}

esp_err_t lsm6ds3_reset_and_config(lsm6ds3_t *s)
{
    esp_err_t err = write_reg(s, REG_CTRL3_C, CTRL3_C_SW_RESET);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(20));              /* 等软复位完成（复位后 ODR 默认掉电） */

    /* SW_RESET 自清零确认（最多等 50ms） */
    uint8_t v = 0;
    bool cleared = false;
    for (int i = 0; i < 10; i++) {
        err = read_regs(s, REG_CTRL3_C, &v, 1);
        if (err != ESP_OK) {
            return err;
        }
        if ((v & CTRL3_C_SW_RESET) == 0) {
            cleared = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    if (!cleared) {
        return ESP_ERR_TIMEOUT;
    }

    /* BDU=1（高低字节同步锁存）+ IF_INC=1（地址自增，支持突发读） */
    err = write_reg(s, REG_CTRL3_C, CTRL3_C_BDU | CTRL3_C_IF_INC);
    if (err != ESP_OK) {
        return err;
    }
    /* 陀螺仪：416Hz + ±2000dps，高性能模式（ODR_G != 0 即退出掉电） */
    err = write_reg(s, REG_CTRL2_G, CTRL2_G_VALUE);
    if (err != ESP_OK) {
        return err;
    }
    /* 加速度计：416Hz + ±4g，启动输出 */
    err = write_reg(s, REG_CTRL1_XL, CTRL1_XL_VALUE);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(60));              /* 等陀螺仪/加速度计首个有效样本 */

    /* 回读校验配置生效 */
    uint8_t c1 = 0, c2 = 0, c3 = 0;
    err = read_regs(s, REG_CTRL1_XL, &c1, 1);
    if (err != ESP_OK) {
        return err;
    }
    err = read_regs(s, REG_CTRL2_G, &c2, 1);
    if (err != ESP_OK) {
        return err;
    }
    err = read_regs(s, REG_CTRL3_C, &c3, 1);
    if (err != ESP_OK) {
        return err;
    }
    if (c1 != CTRL1_XL_VALUE || c2 != CTRL2_G_VALUE ||
        c3 != (CTRL3_C_BDU | CTRL3_C_IF_INC)) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

esp_err_t lsm6ds3_read_raw6(lsm6ds3_t *s, int16_t accel[3], int16_t gyro[3])
{
    uint8_t reg = REG_OUTX_L_G;
    uint8_t buf[12];
    esp_err_t err = i2c_master_transmit_receive(s->dev, &reg, 1, buf, sizeof(buf),
                                                I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        return err;
    }
    /* 小端：buf[0..5] 陀螺 X/Y/Z，buf[6..11] 加速度 X/Y/Z */
    if (gyro) {
        gyro[0] = (int16_t)((uint16_t)buf[0]  | ((uint16_t)buf[1]  << 8));
        gyro[1] = (int16_t)((uint16_t)buf[2]  | ((uint16_t)buf[3]  << 8));
        gyro[2] = (int16_t)((uint16_t)buf[4]  | ((uint16_t)buf[5]  << 8));
    }
    if (accel) {
        accel[0] = (int16_t)((uint16_t)buf[6]  | ((uint16_t)buf[7]  << 8));
        accel[1] = (int16_t)((uint16_t)buf[8]  | ((uint16_t)buf[9]  << 8));
        accel[2] = (int16_t)((uint16_t)buf[10] | ((uint16_t)buf[11] << 8));
    }
    return ESP_OK;
}


esp_err_t lsm6ds3_recover(lsm6ds3_t *s)
{
    if (s->bus == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    i2c_master_bus_reset(s->bus);               /* 发 9 个 SCL 脉冲释放被从机拉死的总线 */
    return lsm6ds3_reset_and_config(s);
}

esp_err_t lsm6ds3_enter_wake_mode(lsm6ds3_t *s, float threshold_g)
{
    if (!s || s->dev == NULL) return ESP_ERR_INVALID_STATE;

    /* WK_THS 分辨率 = FS_XL/64 = 31.25mg（±2g）；默认 0.50g → 16，
     * 设置里的“开机灵敏度”通过 threshold_g 传入，寄存器范围 1..63 */
    int ths_i = (int)(threshold_g * 32.0f + 0.5f);
    if (ths_i < 1) ths_i = 1;
    if (ths_i > 63) ths_i = 63;
    uint8_t ths_val = (uint8_t)ths_i;

    /* 1) 陀螺仪掉电；加速度计切 26Hz/±2g + 低功耗模式 */
    esp_err_t err = write_reg(s, REG_CTRL2_G, 0x00);
    if (err != ESP_OK) return err;
    err = write_reg(s, REG_CTRL6_C, CTRL6_C_WAKE);
    if (err != ESP_OK) return err;
    err = write_reg(s, REG_CTRL1_XL, CTRL1_XL_WAKE);
    if (err != ESP_OK) return err;

    /* 2) 唤醒阈值/时长、INT1 锁存高有效，并清一次旧状态 */
    err = write_reg(s, REG_WAKE_UP_DUR, WAKE_DUR_WAKE);
    if (err != ESP_OK) return err;
    err = write_reg(s, REG_WAKE_UP_THS, ths_val);
    if (err != ESP_OK) return err;
    err = write_reg(s, REG_TAP_CFG, TAP_CFG_WAKE);
    if (err != ESP_OK) return err;
    err = write_reg(s, REG_MD1_CFG, MD1_CFG_WAKE);
    if (err != ESP_OK) return err;

    uint8_t st = 0;
    err = read_regs(s, REG_WAKE_UP_SRC, &st, 1);
    if (err != ESP_OK) return err;
    vTaskDelay(pdMS_TO_TICKS(80));   /* 等 2 个 26Hz 样本，唤醒链路就绪 */

    /* 3) 回读校验 */
    uint8_t c1 = 0, c2 = 0, c6 = 0, tc = 0, wt = 0, md = 0;
    if ((err = read_regs(s, REG_CTRL1_XL, &c1, 1)) != ESP_OK) return err;
    if ((err = read_regs(s, REG_CTRL2_G, &c2, 1)) != ESP_OK) return err;
    if ((err = read_regs(s, REG_CTRL6_C, &c6, 1)) != ESP_OK) return err;
    if ((err = read_regs(s, REG_TAP_CFG, &tc, 1)) != ESP_OK) return err;
    if ((err = read_regs(s, REG_WAKE_UP_THS, &wt, 1)) != ESP_OK) return err;
    if ((err = read_regs(s, REG_MD1_CFG, &md, 1)) != ESP_OK) return err;
    if (c1 != CTRL1_XL_WAKE || c2 != 0x00 || c6 != CTRL6_C_WAKE ||
        tc != TAP_CFG_WAKE || wt != ths_val || md != MD1_CFG_WAKE) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    /* 清掉配置期间可能触发的锁存 */
    err = read_regs(s, REG_WAKE_UP_SRC, &st, 1);
    return err;
}

esp_err_t lsm6ds3_clear_wake_irq(lsm6ds3_t *s)
{
    if (!s || s->dev == NULL) return ESP_ERR_INVALID_STATE;
    uint8_t st = 0;
    return read_regs(s, REG_WAKE_UP_SRC, &st, 1);
}