#include "icm42670.h"
#include <stdbool.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "config.h"

/* ICM-42670-P 寄存器（datasheet DS-000451） */
#define REG_MCLK_RDY          0x00   /* bit3: 内部时钟就绪 */
#define REG_SIGNAL_PATH_RESET 0x02   /* bit4: SOFT_RESET_DEVICE_CONFIG（自动清零） */
#define REG_INT_CONFIG        0x06   /* [2:0] INT1 mode/drive/polarity */
#define REG_ACCEL_DATA_X1     0x0B   /* 0x0B..0x10 加速度 X/Y/Z 大端；0x11..0x16 陀螺 X/Y/Z 大端 */
#define REG_PWR_MGMT0         0x1F   /* [1:0] ACCEL_MODE, [3:2] GYRO_MODE, [4] IDLE, [7] ACCEL_LP_CLK_SEL */
#define REG_GYRO_CONFIG0      0x20   /* [7:5] FS_SEL, [3:0] ODR */
#define REG_ACCEL_CONFIG0     0x21   /* [7:5] FS_SEL, [3:0] ODR */
#define REG_WOM_CONFIG        0x27   /* [4:3] WOM_INT_DUR, [2] INT_MODE, [1] MODE, [0] EN */
#define REG_INT_SOURCE0       0x2B   /* INT1 基本中断源（DRDY/FIFO 等） */
#define REG_INT_SOURCE1       0x2C   /* INT1 WOM/SMD 中断源 */
#define REG_INT_STATUS2       0x3B   /* 读清 WOM 等锁存中断 */
#define REG_WHO_AM_I          0x75   /* 读回 0x67 */
/* MREG 间接访问寄存器（datasheet 的 MREG1 阈值等） */
#define REG_BLK_SEL_W         0x79
#define REG_MADDR_W           0x7A
#define REG_MREG_W            0x7B
#define REG_BLK_SEL_R         0x7C
#define REG_MADDR_R           0x7D
#define REG_MREG_R            0x7E

#define SIGNAL_PATH_RESET_SOFT_RESET 0x10

/* ACCEL_CONFIG0: FS_SEL[7:5]=010 -> ±4g (8192 LSB/g, 0.122 mg/LSB)
 *                ODR[3:0]=0111 -> 400Hz（供 500Hz 轮询的敲击手势检测，2.5ms 一个新样本） */
#define ACCEL_CONFIG0_VALUE   0x47
/* GYRO_CONFIG0:  FS_SEL[7:5]=000 -> ±2000 dps (16.4 LSB/dps)
 *                ODR[3:0]=0111 -> 400Hz */
#define GYRO_CONFIG0_VALUE    0x07
/* PWR_MGMT0: ACCEL_MODE[1:0]=11 (LN), GYRO_MODE[3:2]=11 (LN), IDLE[4]=0 */
#define PWR_MGMT0_VALUE       0x0F

/* 低功耗 WOM 唤醒配置（MREG1 阈值只能在 LN/RC 时钟下访问，先写阈值再切 LP+WUOSC） */
#define ACCEL_CONFIG0_WAKE    0x4A   /* ±4g(010) + 50Hz(1010) */
#define PWR_MGMT0_WAKE        0x02   /* ACCEL LP(WUOSC) + GYRO OFF */
#define INT_CONFIG_WAKE       0x07   /* INT1: latched + push-pull + active-high */
/* 开关机摇晃唤醒：进一步收紧阈值并拉满连续命中次数，避免放下/拿取/桌面轻碰就误唤醒。
 * 阈值 128/256g = 0.50g/轴（差分，相对上一样本），且需连续 4 个 50Hz 样本（约 80ms）
 * 都超阈值才置 INT1；中等力度连续摇晃仍可达到。 */
#define WOM_CONFIG_BASE       0x1A   /* DUR=11(连续第 4 个样本) | OR | 差分(与上一样本比，REF_LAST) */
#define WOM_CONFIG_ON         0x1B   /* 同上 + WOM_EN */
#define INT_SOURCE1_WOM       0x07   /* WOM X/Y/Z 映射到 INT1 */
#define MREG1_BLK             0x00
#define MREG1_WOM_X_THR       0x4B
#define MREG1_WOM_Y_THR       0x4C
#define MREG1_WOM_Z_THR       0x4D
#define WOM_THRESHOLD_VALUE   128u   /* 128/256 g = 0.50g/轴（原 0.25g 仍偏灵敏） */

#define I2C_TIMEOUT_MS        100

static esp_err_t write_reg(icm42670_t *s, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(s->dev, buf, sizeof(buf), I2C_TIMEOUT_MS);
}

static esp_err_t read_regs(icm42670_t *s, uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(s->dev, &reg, 1, buf, len, I2C_TIMEOUT_MS);
}

void icm42670_deinit(icm42670_t *s)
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

esp_err_t icm42670_init(icm42670_t *s, i2c_port_num_t port, uint8_t addr,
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
        icm42670_deinit(s);
        return err;
    }

    uint8_t id = 0;
    err = read_regs(s, REG_WHO_AM_I, &id, 1);
    if (err != ESP_OK) {
        icm42670_deinit(s);
        return err;
    }
    if (id != ICM42670_WHO_AM_I_VALUE) {
        icm42670_deinit(s);
        return ICM42670_ERR_ID_MISMATCH;
    }
    return ESP_OK;
}

esp_err_t icm42670_reset_and_config(icm42670_t *s)
{
    esp_err_t err = write_reg(s, REG_SIGNAL_PATH_RESET, SIGNAL_PATH_RESET_SOFT_RESET);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(20));

    /* 确认软复位位已自动清零（最多再等 50ms） */
    uint8_t v = 0;
    bool cleared = false;
    for (int i = 0; i < 10; i++) {
        err = read_regs(s, REG_SIGNAL_PATH_RESET, &v, 1);
        if (err != ESP_OK) {
            return err;
        }
        if ((v & SIGNAL_PATH_RESET_SOFT_RESET) == 0) {
            cleared = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    if (!cleared) {
        return ESP_ERR_TIMEOUT;
    }

    /* 先配量程/ODR，再把加速度计与陀螺仪从 OFF 切到低噪声模式 */
    err = write_reg(s, REG_ACCEL_CONFIG0, ACCEL_CONFIG0_VALUE);
    if (err != ESP_OK) {
        return err;
    }
    err = write_reg(s, REG_GYRO_CONFIG0, GYRO_CONFIG0_VALUE);
    if (err != ESP_OK) {
        return err;
    }
    err = write_reg(s, REG_PWR_MGMT0, PWR_MGMT0_VALUE);
    if (err != ESP_OK) {
        return err;
    }
    /* 从 OFF 切到 LN 后 200us 内不要再写寄存器；等首个样本输出 */
    vTaskDelay(pdMS_TO_TICKS(60));

    /* 回读校验配置生效 */
    uint8_t c0 = 0, g0 = 0, p0 = 0;
    err = read_regs(s, REG_ACCEL_CONFIG0, &c0, 1);
    if (err != ESP_OK) {
        return err;
    }
    err = read_regs(s, REG_GYRO_CONFIG0, &g0, 1);
    if (err != ESP_OK) {
        return err;
    }
    err = read_regs(s, REG_PWR_MGMT0, &p0, 1);
    if (err != ESP_OK) {
        return err;
    }
    if (c0 != ACCEL_CONFIG0_VALUE || g0 != GYRO_CONFIG0_VALUE || p0 != PWR_MGMT0_VALUE) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

esp_err_t icm42670_read_raw6(icm42670_t *s, int16_t accel[3], int16_t gyro[3])
{
    uint8_t buf[12];
    esp_err_t err = read_regs(s, REG_ACCEL_DATA_X1, buf, sizeof(buf));
    if (err != ESP_OK) {
        return err;
    }
    /* ICM 为大端：buf[0..5] 加速度 X/Y/Z，buf[6..11] 陀螺 X/Y/Z */
    if (accel) {
        accel[0] = (int16_t)(((uint16_t)buf[0] << 8) | buf[1]);
        accel[1] = (int16_t)(((uint16_t)buf[2] << 8) | buf[3]);
        accel[2] = (int16_t)(((uint16_t)buf[4] << 8) | buf[5]);
    }
    if (gyro) {
        gyro[0] = (int16_t)(((uint16_t)buf[6] << 8) | buf[7]);
        gyro[1] = (int16_t)(((uint16_t)buf[8] << 8) | buf[9]);
        gyro[2] = (int16_t)(((uint16_t)buf[10] << 8) | buf[11]);
    }
    return ESP_OK;
}


esp_err_t icm42670_recover(icm42670_t *s)
{
    if (s->bus == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    i2c_master_bus_reset(s->bus);               /* 发 9 个 SCL 脉冲释放被从机拉死的总线 */
    return icm42670_reset_and_config(s);
}

static esp_err_t write_mreg(icm42670_t *s, uint8_t blk, uint8_t addr, uint8_t val)
{
    esp_err_t err = write_reg(s, REG_BLK_SEL_W, blk);
    if (err != ESP_OK) return err;
    err = write_reg(s, REG_MADDR_W, addr);
    if (err != ESP_OK) return err;
    err = write_reg(s, REG_MREG_W, val);
    if (err != ESP_OK) return err;
    vTaskDelay(1);
    return ESP_OK;
}

static esp_err_t read_mreg(icm42670_t *s, uint8_t blk, uint8_t addr, uint8_t *val)
{
    esp_err_t err = write_reg(s, REG_BLK_SEL_R, blk);
    if (err != ESP_OK) return err;
    err = write_reg(s, REG_MADDR_R, addr);
    if (err != ESP_OK) return err;
    return read_regs(s, REG_MREG_R, val, 1);
}

static esp_err_t wait_mclk_ready(icm42670_t *s)
{
    for (int i = 0; i < 15; i++) {
        uint8_t v = 0;
        esp_err_t err = read_regs(s, REG_MCLK_RDY, &v, 1);
        if (err != ESP_OK) return err;
        if (v & 0x08u) return ESP_OK;
        vTaskDelay(2);
    }
    return ESP_ERR_TIMEOUT;
}

esp_err_t icm42670_enter_wake_mode(icm42670_t *s, float threshold_g)
{
    if (!s || s->dev == NULL) return ESP_ERR_INVALID_STATE;

    /* MREG1 WOM 阈值寄存器分辨率 1/256g：默认 0.50g → 128；
     * 设置里的“开机灵敏度”通过 threshold_g 传入，至少保留 1 级 */
    int thr_i = (int)(threshold_g * 256.0f + 0.5f);
    if (thr_i < 1) thr_i = 1;
    if (thr_i > 255) thr_i = 255;
    uint8_t thr_val = (uint8_t)thr_i;

    /* MREG1 访问要求 MCLK 就绪（当前还在 LN 200Hz 模式，时钟正常） */
    esp_err_t err = wait_mclk_ready(s);
    if (err != ESP_OK) return err;

    /* 1) 先设定 50Hz/±4g（仍处于 LN，MCLK 运行中，可访问 MREG1） */
    err = write_reg(s, REG_ACCEL_CONFIG0, ACCEL_CONFIG0_WAKE);
    if (err != ESP_OK) return err;
    err = wait_mclk_ready(s);
    if (err != ESP_OK) return err;

    /* 2) 写 MREG1 三轴 WOM 阈值并回读校验 */
    const uint8_t thr_regs[3] = { MREG1_WOM_X_THR, MREG1_WOM_Y_THR, MREG1_WOM_Z_THR };
    for (int i = 0; i < 3; i++) {
        err = write_mreg(s, MREG1_BLK, thr_regs[i], thr_val);
        if (err != ESP_OK) return err;
        uint8_t rb = 0;
        err = read_mreg(s, MREG1_BLK, thr_regs[i], &rb);
        if (err != ESP_OK) return err;
        if (rb != thr_val) {
            return ESP_ERR_INVALID_RESPONSE;
        }
    }

    /* 3) INT1 锁存推挽高有效；WOM X/Y/Z 映射到 INT1；WOM 差分+任轴+连续 4 个样本 */
    err = write_reg(s, REG_INT_CONFIG, INT_CONFIG_WAKE);
    if (err != ESP_OK) return err;
    err = write_reg(s, REG_INT_SOURCE0, 0x00);
    if (err != ESP_OK) return err;
    err = write_reg(s, REG_INT_SOURCE1, INT_SOURCE1_WOM);
    if (err != ESP_OK) return err;
    err = write_reg(s, REG_WOM_CONFIG, WOM_CONFIG_BASE);
    if (err != ESP_OK) return err;
    err = write_reg(s, REG_WOM_CONFIG, WOM_CONFIG_ON);
    if (err != ESP_OK) return err;

    /* 清一次可能存在的旧中断，再切陀螺关闭 + 加速度计 LP(WUOSC) */
    uint8_t st = 0;
    read_regs(s, REG_INT_STATUS2, &st, 1);
    err = write_reg(s, REG_PWR_MGMT0, PWR_MGMT0_WAKE);
    if (err != ESP_OK) return err;
    /* 从 LN 切 LP 后 200us 内不写寄存器；等 4 个 50Hz 样本 + WOM 稳定 */
    vTaskDelay(pdMS_TO_TICKS(90));

    /* 4) 回读用户寄存器校验（LP WUOSC 下不能再访问 MREG） */
    uint8_t a0 = 0, p0 = 0, ic = 0, is1 = 0, wc = 0;
    err = read_regs(s, REG_ACCEL_CONFIG0, &a0, 1);
    if (err != ESP_OK) return err;
    err = read_regs(s, REG_PWR_MGMT0, &p0, 1);
    if (err != ESP_OK) return err;
    err = read_regs(s, REG_INT_CONFIG, &ic, 1);
    if (err != ESP_OK) return err;
    err = read_regs(s, REG_INT_SOURCE1, &is1, 1);
    if (err != ESP_OK) return err;
    err = read_regs(s, REG_WOM_CONFIG, &wc, 1);
    if (err != ESP_OK) return err;
    if (a0 != ACCEL_CONFIG0_WAKE || p0 != PWR_MGMT0_WAKE ||
        ic != INT_CONFIG_WAKE || is1 != INT_SOURCE1_WOM || wc != WOM_CONFIG_ON) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    /* 清掉配置/切换瞬间可能触发的 WOM 锁存 */
    read_regs(s, REG_INT_STATUS2, &st, 1);
    return ESP_OK;
}

esp_err_t icm42670_clear_wake_irq(icm42670_t *s)
{
    if (!s || s->dev == NULL) return ESP_ERR_INVALID_STATE;
    uint8_t st = 0;
    return read_regs(s, REG_INT_STATUS2, &st, 1);
}