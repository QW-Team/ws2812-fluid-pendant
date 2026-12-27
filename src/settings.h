#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "fluid_color.h"

/* 用户设置持久化（NVS 命名空间 flip_cfg，键 cfg_v1，内部数据版本 v7）
 * 保存内容：粒子数量、屏幕亮度百分比、流体颜色（连续色相 0..255）、流体样式（1 默认 / 2 压力亮 / 3 白色浪花）、
 * 倒计时设定（时/分/秒）、静止自动关机时间（5..120 秒步长 5 秒 / 0=无限，默认 30 秒）、
 * 主循环 FPS 档位（5/24/30/60/90/100/120/144/185/无限制，默认 100）、
 * 开机灵敏度（0..10）与摇晃灵敏度（0..10）。
 * 任何一项变化后防抖写回 NVS，重启不丢失；旧版 v1~v6 记录自动兼容读取
 * （旧 10 色离散颜色索引自动映射到对应色相，默认海洋蓝不变；v5 及更早无样式字段时默认样式 1；
 * v6 及更早无 FPS 字段时默认 100 FPS）。 */

#define SETTINGS_PARTICLES_DEFAULT   50
#define SETTINGS_PARTICLES_MIN       10
#define SETTINGS_PARTICLES_MAX       150
#define SETTINGS_PARTICLES_STEP      1

#define SETTINGS_BRIGHTNESS_DEFAULT  100
#define SETTINGS_BRIGHTNESS_MIN      1
#define SETTINGS_BRIGHTNESS_MAX      100   /* 调节档位仍为 1..100；硬件实际最高 50%（100→128/255，约 50%） */
#define SETTINGS_BRIGHTNESS_STEP     5
#define SETTINGS_BRIGHTNESS_FINE_MAX 5   /* 1..5% 可逐级 1% 调节；5% 以上按 5% 步进 */

#define SETTINGS_COLOR_COUNT         FLUID_HUE_STEPS   /* 兼容旧宏名：连续色相 0..255 级 */

/* 流体显示样式：1 默认 / 2 压力大处变亮 / 3 白色浪花；三击循环切换并持久化 */
#define SETTINGS_FLUID_STYLE_DEFAULT 1
#define SETTINGS_FLUID_STYLE_MIN     1
#define SETTINGS_FLUID_STYLE_MAX     3

/* 倒计时默认 0 小时 1 分 0 秒；时/分/秒各自独立调节并持久化 */
#define SETTINGS_CD_HOURS_DEFAULT    0
#define SETTINGS_CD_MINUTES_DEFAULT  1
#define SETTINGS_CD_SECONDS_DEFAULT  0
#define SETTINGS_CD_HOURS_MIN        0
#define SETTINGS_CD_HOURS_MAX        23
#define SETTINGS_CD_MINUTES_MIN      0
#define SETTINGS_CD_MINUTES_MAX      59
#define SETTINGS_CD_SECONDS_MIN      0
#define SETTINGS_CD_SECONDS_MAX      59

/* 静止放置自动关机：默认 30 秒，可在设置里 5..120 秒调节（步长 5 秒），0=无限（永不自动关机） */
#define SETTINGS_AUTO_OFF_DEFAULT    30
#define SETTINGS_AUTO_OFF_MIN        5
#define SETTINGS_AUTO_OFF_MAX        120
#define SETTINGS_AUTO_OFF_STEP       5
#define SETTINGS_AUTO_OFF_UNLIMITED  0

/* 主循环目标 FPS 档位：5/24/30/60/90/100/120/144/185/无限制（0=无限制）；
 * 默认 100 档保持原 100Hz 手感；无限制=主循环不等待，实际帧率由计算与 WS2812 刷新上限决定 */
#define SETTINGS_FPS_COUNT           10
#define SETTINGS_FPS_DEFAULT_IDX     5
#define SETTINGS_FPS_UNLIMITED_IDX   9

static inline uint8_t settings_fps_clamp_idx(int idx)
{
    if (idx < 0) return 0;
    if (idx >= SETTINGS_FPS_COUNT) return (uint8_t)(SETTINGS_FPS_COUNT - 1);
    return (uint8_t)idx;
}

/* 档位索引 → 目标 FPS；0 表示无限制 */
static inline uint16_t settings_fps_value(int idx)
{
    static const uint16_t fps_table[SETTINGS_FPS_COUNT] = {
        5u, 24u, 30u, 60u, 90u, 100u, 120u, 144u, 185u, 0u
    };
    int i = (int)settings_fps_clamp_idx(idx);
    return fps_table[i];
}

static inline bool settings_fps_is_unlimited(int idx)
{
    return settings_fps_clamp_idx(idx) == SETTINGS_FPS_UNLIMITED_IDX;
}

/* 灵敏度 0..10：数值越大越灵敏（所需触动/摇晃力度越小）；开机默认 5 对应 0.5g，摇晃默认 5 对应 2.2g */
#define SETTINGS_SENS_DEFAULT        5
#define SETTINGS_SENS_MIN            0
#define SETTINGS_SENS_MAX            10
#define SETTINGS_SENS_STEP           1

typedef struct {
    uint16_t particles;       /* 10..150，步长 1 */
    uint8_t  brightness_pct;  /* 1..100 (%)，1..5 逐 1%，5 以上步长 5 */
    uint8_t  color_idx;       /* 0..255 流体色相（连续无极调色；默认 144 ≈ 海洋蓝） */
    uint8_t  fluid_style;     /* 1..3 流体显示样式（默认/压力亮/白色浪花） */
    uint8_t  cd_hours;        /* 0..23 */
    uint8_t  cd_minutes;      /* 0..59 */
    uint8_t  cd_seconds;      /* 0..59 */
    uint8_t  auto_off_s;      /* 5..120 秒步长 5；0=无限（永不自动关机） */
    uint8_t  boot_sens;       /* 0..10 开机灵敏度（深睡唤醒触动阈值，越大越灵敏） */
    uint8_t  shake_sens;      /* 0..10 摇晃灵敏度（返回首页所需摇晃强度，越大越灵敏） */
    uint8_t  fps_idx;         /* 0..9 主循环 FPS 档位（5/24/30/60/90/100/120/144/185/无限制） */
} app_settings_t;

void settings_defaults(app_settings_t *st);

/* 从 NVS 读取；无记录/损坏则填默认值并返回 false */
bool settings_load(app_settings_t *st);

/* 写回 NVS 并提交 */
bool settings_save(const app_settings_t *st);

/* 百分比 → 0..255 驱动全局亮度 */
uint8_t settings_brightness_to_u8(uint8_t pct);

/* 开机灵敏度 0..10 → 深睡唤醒加速度阈值（g），数值越大阈值越低（越灵敏） */
float settings_boot_wake_threshold_g(uint8_t level);