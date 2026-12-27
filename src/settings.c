#include "settings.h"
#include <string.h>
#include "nvs.h"

#define SETTINGS_NVS_NS   "flip_cfg"
#define SETTINGS_NVS_KEY  "cfg_v1"
#define SETTINGS_MAGIC    0x464C4950u   /* "FLIP" */
#define SETTINGS_VERSION  7u

/* 当前 v7 记录与 v6 同为 20 字节布局（含结构尾部对齐填充）：v7 在 v6 的 reserved 字段后追加 fps_idx（0..9）。
 * v6 把 v5 的第一个保留字节改为 fluid_style（1..3），无 fps_idx（读取后默认 100 档）。
 * color_idx 在 v5+ 中表示 0..255 连续色相，v4 及更早的 0..9 离散色号在读取时迁移。
 * auto_off_s=0 表示“无限”（永不自动关机），5..120 仍为秒数。
 * 零初始化后 memcpy 读写。 */
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t particles;
    uint8_t  brightness_pct;
    uint8_t  color_idx;
    uint8_t  cd_hours;
    uint8_t  cd_minutes;
    uint8_t  cd_seconds;
    uint8_t  auto_off_s;
    uint8_t  boot_sens;
    uint8_t  shake_sens;
    uint8_t  fluid_style;   /* 1..3 */
    uint8_t  reserved;
    uint8_t  fps_idx;       /* 0..9 */
} settings_blob_v7_t;

/* v6 记录：20 字节，末尾 reserved 字节未使用，fps 用默认值 */
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t particles;
    uint8_t  brightness_pct;
    uint8_t  color_idx;
    uint8_t  cd_hours;
    uint8_t  cd_minutes;
    uint8_t  cd_seconds;
    uint8_t  auto_off_s;
    uint8_t  boot_sens;
    uint8_t  shake_sens;
    uint8_t  fluid_style;   /* 1..3 */
    uint8_t  reserved;
} settings_blob_v6_t;

_Static_assert(sizeof(settings_blob_v7_t) == 20, "v7 settings blob must stay 20 bytes");
_Static_assert(sizeof(settings_blob_v6_t) == 20, "v6 settings blob must stay 20 bytes");

/* v5 及更早同布局记录（20 字节，最后 2 字节保留） */
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t particles;
    uint8_t  brightness_pct;
    uint8_t  color_idx;
    uint8_t  cd_hours;
    uint8_t  cd_minutes;
    uint8_t  cd_seconds;
    uint8_t  auto_off_s;
    uint8_t  boot_sens;
    uint8_t  shake_sens;
    uint8_t  reserved[2];
} settings_blob_v5_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t particles;
    uint8_t  brightness_pct;
    uint8_t  color_idx;
    uint8_t  cd_hours;
    uint8_t  cd_minutes;
    uint8_t  cd_seconds;
    uint8_t  auto_off_s;
    uint8_t  boot_sens;
    uint8_t  shake_sens;
    uint8_t  reserved[2];
} settings_blob_v4_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t particles;
    uint8_t  brightness_pct;
    uint8_t  color_idx;
    uint8_t  cd_hours;
    uint8_t  cd_minutes;
    uint8_t  cd_seconds;
    uint8_t  auto_off_s;
    uint8_t  reserved[4];
} settings_blob_v3_t;

/* 旧版 v2 记录（20 字节，无自动关机字段），只用于兼容读取并保留旧用户设置 */
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t particles;
    uint8_t  brightness_pct;
    uint8_t  color_idx;
    uint8_t  cd_hours;
    uint8_t  cd_minutes;
    uint8_t  cd_seconds;
    uint8_t  reserved[5];
} settings_blob_v2_t;

/* 旧版 v1 记录（12 字节，无倒计时字段），只用于兼容读取并保留旧用户设置 */
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t particles;
    uint8_t  brightness_pct;
    uint8_t  color_idx;
    uint8_t  reserved[2];
} settings_blob_v1_t;

static uint8_t clamp_u8(int v, int lo, int hi)
{
    if (v < lo) return (uint8_t)lo;
    if (v > hi) return (uint8_t)hi;
    return (uint8_t)v;
}

/* 旧版 10 色离散索引 → 连续色相索引（0..255）迁移表：
 * 对应旧 FLUID_COLORS 蓝/品红/翠绿/橙红/红/绿/蓝/白/琥珀/紫；
 * 旧“白”无饱和色相，迁移到默认海洋蓝。 */
static uint8_t legacy_color_to_hue(uint8_t idx)
{
    static const uint8_t map[10] = {
        144, 190, 105, 20, 0, 85, 171, 144, 33, 213
    };
    if (idx < 10u) return map[idx];
    return FLUID_HUE_DEFAULT;
}

static void apply_common_fields(app_settings_t *st, uint16_t particles,
                                uint8_t brightness_pct, uint8_t color_idx,
                                bool legacy_palette)
{
    st->particles = (uint16_t)clamp_u8((int)particles,
                                       SETTINGS_PARTICLES_MIN, SETTINGS_PARTICLES_MAX);
    st->brightness_pct = clamp_u8((int)brightness_pct,
                                  SETTINGS_BRIGHTNESS_MIN, SETTINGS_BRIGHTNESS_MAX);
    st->color_idx = legacy_palette ? legacy_color_to_hue(color_idx) : color_idx;
}

static uint8_t normalize_auto_off(int v)
{
    int lo = SETTINGS_AUTO_OFF_MIN, hi = SETTINGS_AUTO_OFF_MAX;
    if (v == SETTINGS_AUTO_OFF_UNLIMITED) return SETTINGS_AUTO_OFF_UNLIMITED;
    if (v <= lo) return (uint8_t)lo;
    if (v >= hi) return (uint8_t)hi;
    int step = SETTINGS_AUTO_OFF_STEP;
    int snapped = lo + ((v - lo + step / 2) / step) * step;
    if (snapped > hi) snapped = hi;
    if (snapped < lo) snapped = lo;
    return (uint8_t)snapped;
}

static uint8_t normalize_fps_idx(int v)
{
    if (v < 0 || v >= SETTINGS_FPS_COUNT) return SETTINGS_FPS_DEFAULT_IDX;
    return (uint8_t)v;
}

static uint8_t normalize_style(int v)
{
    if (v < SETTINGS_FLUID_STYLE_MIN) return SETTINGS_FLUID_STYLE_DEFAULT;
    if (v > SETTINGS_FLUID_STYLE_MAX) return (uint8_t)SETTINGS_FLUID_STYLE_MAX;
    return (uint8_t)v;
}

void settings_defaults(app_settings_t *st)
{
    st->particles = SETTINGS_PARTICLES_DEFAULT;
    st->brightness_pct = SETTINGS_BRIGHTNESS_DEFAULT;
    st->color_idx = FLUID_HUE_DEFAULT;
    st->fluid_style = SETTINGS_FLUID_STYLE_DEFAULT;
    st->cd_hours = SETTINGS_CD_HOURS_DEFAULT;
    st->cd_minutes = SETTINGS_CD_MINUTES_DEFAULT;
    st->cd_seconds = SETTINGS_CD_SECONDS_DEFAULT;
    st->auto_off_s = SETTINGS_AUTO_OFF_DEFAULT;
    st->boot_sens = SETTINGS_SENS_DEFAULT;
    st->shake_sens = SETTINGS_SENS_DEFAULT;
    st->fps_idx = SETTINGS_FPS_DEFAULT_IDX;
}

static uint8_t clamp_sens(int v)
{
    return clamp_u8(v, SETTINGS_SENS_MIN, SETTINGS_SENS_MAX);
}

bool settings_load(app_settings_t *st)
{
    settings_defaults(st);
    nvs_handle_t h;
    if (nvs_open(SETTINGS_NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    uint8_t raw[32];
    memset(raw, 0, sizeof(raw));
    size_t len = sizeof(raw);
    esp_err_t err = nvs_get_blob(h, SETTINGS_NVS_KEY, raw, &len);
    nvs_close(h);
    if (err != ESP_OK) {
        return false;
    }

    /* 优先按 v7 解析（当前版本：v6 + fps_idx） */
    if (len == sizeof(settings_blob_v7_t)) {
        settings_blob_v7_t blob;
        memcpy(&blob, raw, sizeof(blob));
        if (blob.magic == SETTINGS_MAGIC && blob.version == SETTINGS_VERSION) {
            apply_common_fields(st, blob.particles, blob.brightness_pct, blob.color_idx, false);
            st->fluid_style = normalize_style((int)blob.fluid_style);
            st->cd_hours = clamp_u8((int)blob.cd_hours,
                                    SETTINGS_CD_HOURS_MIN, SETTINGS_CD_HOURS_MAX);
            st->cd_minutes = clamp_u8((int)blob.cd_minutes,
                                      SETTINGS_CD_MINUTES_MIN, SETTINGS_CD_MINUTES_MAX);
            st->cd_seconds = clamp_u8((int)blob.cd_seconds,
                                      SETTINGS_CD_SECONDS_MIN, SETTINGS_CD_SECONDS_MAX);
            st->auto_off_s = normalize_auto_off((int)blob.auto_off_s);
            st->boot_sens = clamp_sens((int)blob.boot_sens);
            st->shake_sens = clamp_sens((int)blob.shake_sens);
            st->fps_idx = normalize_fps_idx((int)blob.fps_idx);
            return true;
        }
    }

    /* v6 记录：20 字节，含 fluid_style，无 fps_idx（保持默认 100 档） */
    if (len == sizeof(settings_blob_v6_t)) {
        settings_blob_v6_t blob;
        memcpy(&blob, raw, sizeof(blob));
        if (blob.magic == SETTINGS_MAGIC && blob.version == 6u) {
            apply_common_fields(st, blob.particles, blob.brightness_pct, blob.color_idx, false);
            st->fluid_style = normalize_style((int)blob.fluid_style);
            st->cd_hours = clamp_u8((int)blob.cd_hours,
                                    SETTINGS_CD_HOURS_MIN, SETTINGS_CD_HOURS_MAX);
            st->cd_minutes = clamp_u8((int)blob.cd_minutes,
                                      SETTINGS_CD_MINUTES_MIN, SETTINGS_CD_MINUTES_MAX);
            st->cd_seconds = clamp_u8((int)blob.cd_seconds,
                                      SETTINGS_CD_SECONDS_MIN, SETTINGS_CD_SECONDS_MAX);
            st->auto_off_s = normalize_auto_off((int)blob.auto_off_s);
            st->boot_sens = clamp_sens((int)blob.boot_sens);
            st->shake_sens = clamp_sens((int)blob.shake_sens);
            return true;
        }
    }

    /* v5 记录：20 字节，无 fluid_style，保持默认样式 1 */
    if (len == sizeof(settings_blob_v5_t)) {
        settings_blob_v5_t blob;
        memcpy(&blob, raw, sizeof(blob));
        if (blob.magic == SETTINGS_MAGIC && blob.version == 5u) {
            apply_common_fields(st, blob.particles, blob.brightness_pct, blob.color_idx, false);
            st->cd_hours = clamp_u8((int)blob.cd_hours,
                                    SETTINGS_CD_HOURS_MIN, SETTINGS_CD_HOURS_MAX);
            st->cd_minutes = clamp_u8((int)blob.cd_minutes,
                                      SETTINGS_CD_MINUTES_MIN, SETTINGS_CD_MINUTES_MAX);
            st->cd_seconds = clamp_u8((int)blob.cd_seconds,
                                      SETTINGS_CD_SECONDS_MIN, SETTINGS_CD_SECONDS_MAX);
            st->auto_off_s = normalize_auto_off((int)blob.auto_off_s);
            st->boot_sens = clamp_sens((int)blob.boot_sens);
            st->shake_sens = clamp_sens((int)blob.shake_sens);
            return true;
        }
    }

    /* v5 与 v4/v3 结构长度相同，按 version 字段兼容旧版（旧 color_idx 迁移到色相） */
    if (len == sizeof(settings_blob_v4_t)) {
        settings_blob_v4_t blob;
        memcpy(&blob, raw, sizeof(blob));
        if (blob.magic == SETTINGS_MAGIC && blob.version == 4u) {
            apply_common_fields(st, blob.particles, blob.brightness_pct, blob.color_idx, true);
            st->cd_hours = clamp_u8((int)blob.cd_hours,
                                    SETTINGS_CD_HOURS_MIN, SETTINGS_CD_HOURS_MAX);
            st->cd_minutes = clamp_u8((int)blob.cd_minutes,
                                      SETTINGS_CD_MINUTES_MIN, SETTINGS_CD_MINUTES_MAX);
            st->cd_seconds = clamp_u8((int)blob.cd_seconds,
                                      SETTINGS_CD_SECONDS_MIN, SETTINGS_CD_SECONDS_MAX);
            st->auto_off_s = normalize_auto_off((int)blob.auto_off_s);
            st->boot_sens = clamp_sens((int)blob.boot_sens);
            st->shake_sens = clamp_sens((int)blob.shake_sens);
            return true;
        }
        if (blob.magic == SETTINGS_MAGIC && blob.version == 3u) {
            settings_blob_v3_t old3;
            memcpy(&old3, raw, sizeof(old3));
            apply_common_fields(st, old3.particles, old3.brightness_pct, old3.color_idx, true);
            st->cd_hours = clamp_u8((int)old3.cd_hours,
                                    SETTINGS_CD_HOURS_MIN, SETTINGS_CD_HOURS_MAX);
            st->cd_minutes = clamp_u8((int)old3.cd_minutes,
                                      SETTINGS_CD_MINUTES_MIN, SETTINGS_CD_MINUTES_MAX);
            st->cd_seconds = clamp_u8((int)old3.cd_seconds,
                                      SETTINGS_CD_SECONDS_MIN, SETTINGS_CD_SECONDS_MAX);
            st->auto_off_s = normalize_auto_off((int)old3.auto_off_s);
            return true;
        }
    }

    /* 兼容 v2 旧记录（version==2 时无自动关机字段） */
    if (len == sizeof(settings_blob_v3_t)) {
        settings_blob_v3_t blob;
        memcpy(&blob, raw, sizeof(blob));
        if (blob.magic == SETTINGS_MAGIC && blob.version == 2u) {
            settings_blob_v2_t old2;
            memcpy(&old2, raw, sizeof(old2));
            apply_common_fields(st, old2.particles, old2.brightness_pct, old2.color_idx, true);
            st->cd_hours = clamp_u8((int)old2.cd_hours,
                                    SETTINGS_CD_HOURS_MIN, SETTINGS_CD_HOURS_MAX);
            st->cd_minutes = clamp_u8((int)old2.cd_minutes,
                                      SETTINGS_CD_MINUTES_MIN, SETTINGS_CD_MINUTES_MAX);
            st->cd_seconds = clamp_u8((int)old2.cd_seconds,
                                      SETTINGS_CD_SECONDS_MIN, SETTINGS_CD_SECONDS_MAX);
            return true;
        }
    }

    /* 兼容旧版 v1：保留粒子/亮度/颜色，倒计时与自动关机用默认值 */
    if (len == sizeof(settings_blob_v1_t)) {
        settings_blob_v1_t old;
        memcpy(&old, raw, sizeof(old));
        if (old.magic == SETTINGS_MAGIC && old.version == 1u) {
            apply_common_fields(st, old.particles, old.brightness_pct, old.color_idx, true);
            return true;
        }
    }

    return false;
}

bool settings_save(const app_settings_t *st)
{
    settings_blob_v7_t blob;
    memset(&blob, 0, sizeof(blob));
    blob.magic = SETTINGS_MAGIC;
    blob.version = SETTINGS_VERSION;
    blob.particles = (uint16_t)clamp_u8((int)st->particles,
                                        SETTINGS_PARTICLES_MIN, SETTINGS_PARTICLES_MAX);
    blob.brightness_pct = clamp_u8((int)st->brightness_pct,
                                   SETTINGS_BRIGHTNESS_MIN, SETTINGS_BRIGHTNESS_MAX);
    blob.color_idx = st->color_idx;   /* 0..255 连续色相 */
    blob.fluid_style = normalize_style((int)st->fluid_style);
    blob.cd_hours = clamp_u8((int)st->cd_hours,
                             SETTINGS_CD_HOURS_MIN, SETTINGS_CD_HOURS_MAX);
    blob.cd_minutes = clamp_u8((int)st->cd_minutes,
                               SETTINGS_CD_MINUTES_MIN, SETTINGS_CD_MINUTES_MAX);
    blob.cd_seconds = clamp_u8((int)st->cd_seconds,
                               SETTINGS_CD_SECONDS_MIN, SETTINGS_CD_SECONDS_MAX);
    blob.auto_off_s = normalize_auto_off((int)st->auto_off_s);
    blob.boot_sens = clamp_sens((int)st->boot_sens);
    blob.shake_sens = clamp_sens((int)st->shake_sens);
    blob.fps_idx = normalize_fps_idx((int)st->fps_idx);

    nvs_handle_t h;
    esp_err_t err = nvs_open(SETTINGS_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return false;
    }
    err = nvs_set_blob(h, SETTINGS_NVS_KEY, &blob, sizeof(blob));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    if (err != ESP_OK) {
        return false;
    }
    return true;
}

uint8_t settings_brightness_to_u8(uint8_t pct)
{
    if (pct > 100) pct = 100;
    /* 调节范围仍为 0..100 档，但硬件最高亮度限制为约 50%：
     * 100 → 128/255 ≈ 50%，50 → 64，1 → 1（最低档仍至少保留 1 级有效亮度） */
    return (uint8_t)(((unsigned)pct * 128u + 50u) / 100u);
}

float settings_boot_wake_threshold_g(uint8_t level)
{
    /* 0=最不灵敏(需约 1.0g 触动) ... 5=默认(0.50g) ... 10=最灵敏(约 0.20g) */
    static const float table[SETTINGS_SENS_MAX + 1] = {
        1.00f, 0.90f, 0.80f, 0.70f, 0.60f, 0.50f,
        0.42f, 0.35f, 0.29f, 0.24f, 0.20f
    };
    if (level > SETTINGS_SENS_MAX) level = SETTINGS_SENS_MAX;
    return table[level];
}