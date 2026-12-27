#include "menu.h"
#include "ui_fx.h"
#include <math.h>
#include <string.h>
#include <stdbool.h>
#include "sim_config.h"
#include "nav_gesture.h"
#include "fluid_color.h"
#include "render.h"
#include "led_map.h"
#include "ws2812.h"
#include "ui_text.h"


/* 顶部 / 最左 / 最右三个圆点（与校准提示灯位置一致） */
#define TOP_LED_IDX    2
#define LEFT_LED_IDX   53
#define RIGHT_LED_IDX  43

/* 外环从顶部向左侧 / 右侧延伸的 LED 顺序（最后一个是左右圆点本身） */
static const uint8_t ARC_LEFT[7]  = { 1, 0, 11, 12, 31, 32, 53 };
static const uint8_t ARC_RIGHT[7] = { 3, 4, 5, 20, 21, 42, 43 };
#define ARC_LEN 7

/* 外圈 27 颗灯（不含顶部圆点），从顶部顺时针：用于前推保持的绿色进度环 / 拒绝红环 */
static const uint8_t RING_CW[27] = {
    3, 4, 5, 20, 21, 42, 43, 64, 65, 84, 85, 96, 95, 94,
    93, 92, 91, 76, 75, 54, 53, 32, 31, 12, 11, 0, 1
};
#define RING_LEN 27

/* ---------------- 标准色板 ----------------
 * 整套菜单只使用 5 个标准色，不混搭自定义色相；层次只通过 brightness 调整。
 * 每个通道值都在 ws2812_cap_rgb 上限内（单通道≤229 / 双通道≤153 / 白≤63），
 * 避免硬件二次截断后色相跑偏。
 *   白  WHITE  中性提示（顶部圆点待机）
 *   青  CYAN   常规界面与导航（流体/设置/粒子/校准/返回/侧点/圆弧）
 *   黄  YELLOW 时间与亮度（倒计时/时分秒/亮度/圆弧命中）
 *   绿  GREEN  确认与数值（开始/数值/脉冲/确认环）
 *   红  RED    关机与拒绝（关机/自动关机/禁用开始/拒绝提示） */
typedef struct {
    uint8_t r, g, b;
} ui_color_t;

static const ui_color_t UI_WHITE  = {  63,  63,  63 };
static const ui_color_t UI_CYAN   = {   0, 153, 153 };
static const ui_color_t UI_YELLOW = { 153, 153,   0 };
static const ui_color_t UI_GREEN  = {   0, 204,   0 };
static const ui_color_t UI_RED    = { 229,   0,   0 };
static const ui_color_t UI_ORANGE = { 153,  85,   0 };  /* 三色火焰 / 编辑器基础色板橙：双通道≤153，避免二次截断偏色 */

static void set_led_color(int idx, ui_color_t c, uint8_t brightness)
{
    ws2812_set_capped(idx, c.r, c.g, c.b, brightness);
}

#define UI_TWO_PI        6.28318530718f

/* 过渡类型 */
#define TRANS_NONE   0
#define TRANS_ITEM   1
#define TRANS_PAGE   2

/* 滑动距离：内容可用区域是中间 9x9；滑 11 格可以保证旧/新内容在过渡中不重叠，
 * 中间短暂留一条暗缝，像清晰的翻页推入而不是两幅图标糊在一起。 */
#define SLIDE_DIST   11

/* pending_kind */
#define PEND_NONE            0
#define PEND_PAGE            1
#define PEND_ENTER_FLUID     2
#define PEND_RECALIB         3
#define PEND_START_COUNTDOWN 4
#define PEND_SHUTDOWN        5
#define PEND_START_STOPWATCH 6
#define PEND_ENTER_SHOWCASE  7
#define PEND_ENTER_FLAME     8
#define PEND_ENTER_ANIM      9
#define PEND_ENTER_GAME      10

/* 图标颜色板（8 色；图标点阵字符 '0'..'7' 对应索引；可在图标编辑器调色板中自行调整 RGB 后整段替换）。
 * 默认值：0 青 / 1 黄 / 2 绿 / 3 红 / 4 橙 / 5 白 / 6 蓝 / 7 粉。 */
static const uint8_t ICON_PALETTE[8][3] = {
    {   0, 153, 153 }, /* 0 色1 */
    { 153, 153,   0 }, /* 1 色2 */
    {   0, 204,   0 }, /* 2 色3 */
    { 229,   0,   0 }, /* 3 色4 */
    { 153,  85,   0 }, /* 4 色5 */
    { 255, 255, 255 }, /* 5 色6 */
    {   0,  96, 229 }, /* 6 色7 */
    { 255,   0, 153 }, /* 7 色8 */
};

/* 图标像素（11x11；'.'=熄灭，'0'..'7'=ICON_PALETTE 颜色索引，C=青 Y=黄 G=绿 R=红 O=橙 W=白，#=默认色；中心 7x8 安全区 x2..8, y2..9）。
 * 图标由用户在图标编辑器中设计并导出；兼容旧导出格式的 C/Y/G/R/O/W 与 '#'。 */

/* 饱满水滴 */
static const char *ICON_DROP[11] = {
    "...........",
    "...........",
    ".....6.....",
    ".....6.....",
    "....666....",
    "....666....",
    "...66656...",
    "...66556...",
    "....666....",
    "...........",
    "...........",
};

/* 屏幕框 + 实心播放三角 */
static const char *ICON_SHOWCASE[11] = {
    "...........",
    "...........",
    "...........",
    ".0..33.22..",
    ".0..3..2.2.",
    ".0..33.2.2.",
    ".0..3..2.2.",
    ".00.33.22..",
    "...........",
    "...........",
    "...........",
};

/* 主菜单“火焰模拟”：红边(R)、橙体(O)、黄芯(Y)三色火苗 */
static const char *ICON_FLAME[11] = {
    "...........",
    "...........",
    ".....3.....",
    "....343....",
    "...34443...",
    "..3341433..",
    "..3441143..",
    "..3411143..",
    "...34143...",
    "....343....",
    "...........",
};

/* 主菜单第 4 项：动画模式 */
static const char *ICON_ANIM[11] = {
    "...........",
    "...........",
    "...7...7...",
    "..7777777..",
    "..7.....7..",
    "..7.7.7.7..",
    "..7.7.7.7..",
    "..7.....7..",
    "..7777777..",
    "...........",
    "...........",
};

/* 主菜单“游戏模式”：游戏手柄（左右握把 + 十字键/按键） */
static const char *ICON_GAME[11] = {
    "...........",
    "...........",
    "...........",
    "..3333333..",
    "..3.....3..",
    "..3.0.0.3..",
    "..3.....3..",
    "..3.333.3..",
    "..33...33..",
    "...........",
    "...........",
};

/* 上下宽、细腰的沙漏 */
static const char *ICON_HOURGLASS[11] = {
    "...........",
    "...........",
    "...55555...",
    "...53335...",
    "....535....",
    ".....5.....",
    "....555....",
    "...55555...",
    "...55555...",
    "...........",
    "...........",
};

/* 顶部按钮 + 圆形表盘 + 斜向指针 */
static const char *ICON_STOPWATCH[11] = {
    "...........",
    "...........",
    ".....5.....",
    "....555....",
    "...5.0.5...",
    "...5.005...",
    "...5...5...",
    "....555....",
    "...........",
    "...........",
    "...........",
};

/* 设置：八齿齿轮 + 中心孔 */
static const char *ICON_GEAR[11] = {
    "...........",
    "...........",
    "....555....",
    "...5...5...",
    "..5.555.5..",
    "..5.5.5.5..",
    "..5.555.5..",
    "...5...5...",
    "....555....",
    "...........",
    "...........",
};

/* 关机/自动关机：粗电源符号（上方短竖杠 + 开口圆环） */
static const char *ICON_POWER[11] = {
    "...........",
    "...........",
    ".....3.....",
    ".....3.....",
    "...3.3.3...",
    "..3..3..3..",
    "..3..3..3..",
    "..3.....3..",
    "...3...3...",
    "....333....",
    "...........",
};

/* 倒计时设置项：粗体 H 代表小时 */
static const char *ICON_CD_HOURS[11] = {
    "...........",
    "...........",
    "...5...5...",
    "...5...5...",
    "...5...5...",
    "...55555...",
    "...5...5...",
    "...5...5...",
    "...5...5...",
    "...........",
    "...........",
};

/* 倒计时设置项：粗体 M 代表分钟 */
static const char *ICON_CD_MINUTES[11] = {
    "...........",
    "...........",
    "...........",
    "...5...5...",
    "...55.55...",
    "...5.5.5...",
    "...5.5.5...",
    "...5...5...",
    "...........",
    "...........",
    "...........",
};

/* 倒计时设置项：粗体 S 代表秒 */
static const char *ICON_CD_SECONDS[11] = {
    "...........",
    "...........",
    "....555....",
    "...5...5...",
    "...5.......",
    "....555....",
    ".......5...",
    "...5...5...",
    "....555....",
    "...........",
    "...........",
};

/* 开始：大号实心向右播放三角 */
static const char *ICON_START[11] = {
    "...........",
    "...........",
    "...........",
    "...........",
    ".......2...",
    "......2....",
    "...2.2.....",
    "....2......",
    "...........",
    "...........",
    "...........",
};

/* 粒子数量：三团大小不同的粒子云 */
static const char *ICON_PARTICLES[11] = {
    "...........",
    "...........",
    "...........",
    "...0.0.0...",
    "....5.5....",
    "...0.0.0...",
    "....5.5....",
    "...0.0.0...",
    "...........",
    "...........",
    "...........",
};

/* 屏幕亮度：实心日核 + 八向光芒 */
static const char *ICON_BRIGHTNESS[11] = {
    "...........",
    "...........",
    ".....1.....",
    "...1...1...",
    "....111....",
    "..1.111.1..",
    "....111....",
    "...1...1...",
    ".....1.....",
    "...........",
    "...........",
};

/* 设置“帧率”：用户设计的 FPS 点阵，白色（色格 5） */
static const char *ICON_FPS[11] = {
    "...........",
    "...........",
    "...........",
    ".55.55...5.",
    ".5..5.5.5..",
    ".55.55..5..",
    ".5..5....5.",
    ".5..5...5..",
    "...........",
    "...........",
    "...........",
};

/* 无穷/无限：自动关机“无限”与帧率“无限制”数值显示（色格 2 绿，与数值页绿色一致） */
static const char *ICON_INFINITE[11] = {
    "...........",
    "...........",
    "...........",
    "..22...22..",
    ".2..2.2..2.",
    ".2...2...2.",
    ".2..2.2..2.",
    "..22...22..",
    "...........",
    "...........",
    "...........",
};

/* 重校准：圆环 + 中心十字 */
static const char *ICON_RECALIB[11] = {
    "...........",
    "...........",
    "...55555...",
    "..5.....5..",
    "..5..2..5..",
    "..5.222.5..",
    "..5..2..5..",
    "..5.....5..",
    "...55555...",
    "...........",
    "...........",
};

/* 灵敏度：仪表盘 + 指针 */
static const char *ICON_SENSITIVITY[11] = {
    "...........",
    "...........",
    "...........",
    "...55.55...",
    "...5..55...",
    ".....5.....",
    "...55..5...",
    "...55.55...",
    "...........",
    "...........",
    "...........",
};

/* 开机灵敏度：电源符号（开机触动大小） */
static const char *ICON_BOOT_SENS[11] = {
    "...........",
    "...........",
    ".....1.....",
    ".....1.....",
    "...1.1.1...",
    "..1..1..1..",
    "..1..1..1..",
    "..1.....1..",
    "...1...1...",
    "....111....",
    "...........",
};

/* 摇晃灵敏度：饱满水滴（最新导出设计，替代原振动波纹） */
static const char *ICON_SHAKE_SENS[11] = {
    "...........",
    "...........",
    ".....6.....",
    ".....6.....",
    "....666....",
    "....666....",
    "...66656...",
    "...66556...",
    "....666....",
    "...........",
    "...........",
};

/* 返回：粗左箭头 */
static const char *ICON_BACK[11] = {
    "...........",
    "...........",
    "...........",
    ".....5.....",
    "....5......",
    "...55555...",
    "....5......",
    ".....5.....",
    "...........",
    "...........",
    "...........",
};

/* 3x5 数字字模（bit2=左列） */
/* 图标颜色映射（基础色板：青/黄/绿/红/橙/白；图标编辑器“全部导出”会给出同格式映射段，
 * 改色后粘贴覆盖本段即可，无需改绘制代码；ICON_FLAME 固定 R/O/Y 三色不走此表） */
#define ICON_COLOR_DROP       UI_CYAN
#define ICON_COLOR_SHOWCASE   UI_CYAN
#define ICON_COLOR_ANIM       UI_YELLOW
#define ICON_COLOR_GAME       UI_CYAN
#define ICON_COLOR_HOURGLASS  UI_YELLOW
#define ICON_COLOR_STOPWATCH  UI_YELLOW
#define ICON_COLOR_GEAR       UI_CYAN
#define ICON_COLOR_POWER      UI_RED
#define ICON_COLOR_CD_HOURS   UI_YELLOW
#define ICON_COLOR_CD_MINUTES UI_YELLOW
#define ICON_COLOR_CD_SECONDS UI_YELLOW
#define ICON_COLOR_START      UI_GREEN
#define ICON_COLOR_PARTICLES  UI_CYAN
#define ICON_COLOR_BRIGHTNESS UI_YELLOW
#define ICON_COLOR_FPS        UI_WHITE
#define ICON_COLOR_INFINITE   UI_GREEN
#define ICON_COLOR_RECALIB    UI_CYAN
#define ICON_COLOR_SENS       UI_CYAN
#define ICON_COLOR_BOOT_SENS  UI_YELLOW
#define ICON_COLOR_SHAKE_SENS UI_CYAN
#define ICON_COLOR_BACK       UI_CYAN

static const uint8_t DIGIT_FONT[10][5] = {
    { 0b111, 0b101, 0b101, 0b101, 0b111 }, /* 0 */
    { 0b010, 0b110, 0b010, 0b010, 0b111 }, /* 1 */
    { 0b111, 0b001, 0b111, 0b100, 0b111 }, /* 2 */
    { 0b111, 0b001, 0b111, 0b001, 0b111 }, /* 3 */
    { 0b101, 0b101, 0b111, 0b001, 0b001 }, /* 4 */
    { 0b111, 0b100, 0b111, 0b001, 0b111 }, /* 5 */
    { 0b111, 0b100, 0b111, 0b101, 0b111 }, /* 6 */
    { 0b111, 0b001, 0b010, 0b010, 0b010 }, /* 7 */
    { 0b111, 0b101, 0b111, 0b101, 0b111 }, /* 8 */
    { 0b111, 0b101, 0b111, 0b001, 0b111 }, /* 9 */
};

/* 单个 LED 像素：r/g/b 为逻辑色（会被 ws2812 上限与全局亮度缩放），br=相对亮度 0..255 */
typedef struct {
    uint8_t r, g, b, br;
} ui_px_t;

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static int clamp_int(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* ---------------- 双击菜单项：滚动显示中文名 ---------------- */
static const char *const MENU_NAMES_MAIN[MENU_ROOT_COUNT] = {
    "流体", "火焰", "动画", "展示", "倒计时",
    "秒表", "游戏", "设置", "关机"
};
static const char *const MENU_NAMES_COUNTDOWN[5] = {
    "时", "分", "秒", "开始", "返回"
};
static const char *const MENU_NAMES_SETTINGS[MENU_SETTINGS_COUNT] = {
    "粒子", "亮度", "自动关机", "帧率", "流体", "灵敏度", "重校准", "返回"
};
static const char *const MENU_NAMES_FLUID[2] = {
    "颜色", "返回"
};
static const char *const MENU_NAMES_SENSITIVITY[3] = {
    "开机", "摇晃", "返回"
};

static const char *menu_name_for(menu_page_t page, int sel)
{
    switch (page) {
    case MENU_PAGE_MAIN:
        return (sel >= 0 && sel < MENU_ROOT_COUNT) ? MENU_NAMES_MAIN[sel] : NULL;
    case MENU_PAGE_COUNTDOWN:
        return (sel >= 0 && sel < 5) ? MENU_NAMES_COUNTDOWN[sel] : NULL;
    case MENU_PAGE_SETTINGS:
        return (sel >= 0 && sel < MENU_SETTINGS_COUNT) ? MENU_NAMES_SETTINGS[sel] : NULL;
    case MENU_PAGE_FLUID:
        return (sel >= 0 && sel < 2) ? MENU_NAMES_FLUID[sel] : NULL;
    case MENU_PAGE_SENSITIVITY:
        return (sel >= 0 && sel < 3) ? MENU_NAMES_SENSITIVITY[sel] : NULL;
    case MENU_PAGE_ADJ_CD_HOURS:    return "时";
    case MENU_PAGE_ADJ_CD_MINUTES:  return "分";
    case MENU_PAGE_ADJ_CD_SECONDS:  return "秒";
    case MENU_PAGE_ADJ_PARTICLES:   return "粒子";
    case MENU_PAGE_ADJ_BRIGHTNESS:  return "亮度";
    case MENU_PAGE_ADJ_AUTO_OFF:    return "自动关机";
    case MENU_PAGE_ADJ_FPS:         return "帧率";
    case MENU_PAGE_ADJ_BOOT_SENS:   return "开机";
    case MENU_PAGE_ADJ_SHAKE_SENS:  return "摇晃";
    case MENU_PAGE_ADJ_FLUID_COLOR: return "颜色";
    default:                        return NULL;
    }
}

void menu_hide_name(menu_ctx_t *m)
{
    if (!m) return;
    m->name_text = NULL;
    m->name_t = 0.0f;
    m->name_dur = 0.0f;
}

bool menu_name_active(const menu_ctx_t *m)
{
    return m && m->name_text && m->name_dur > 0.0f && m->name_t < m->name_dur;
}

bool menu_show_selected_name(menu_ctx_t *m)
{
    if (!m) return false;
    /* 页面切换动画播放中不叠加文字滚动，避免和粒子转场混在一起 */
    if (m->trans_dur > 0.0f && m->trans_t < m->trans_dur) return false;
    const char *name = menu_name_for(m->page, m->sel);
    if (!name) return false;
    int width = ui_text_width_px(name);
    if (width <= 0) return false;
    m->name_text = name;
    m->name_t = 0.0f;
    m->name_dur = (float)((LED_GRID - MENU_NAME_START_INSET) + width) / MENU_NAME_SCROLL_SPEED_PX_S;
    return true;
}

/* 数值页连发速度：以“刚碰到端点”的倾斜量为下限、MENU_SWIPE_X_FAST 为上限，
 * 按当前倾斜幅值在 SLOW_HZ..FAST_HZ 之间线性插值。倾斜越大越快，越小越慢。 */
static float adjust_repeat_hz(float mag)
{
    float denom = MENU_SWIPE_X_FAST - MENU_SWIPE_X_THRESHOLD;
    float u = (denom > 0.0f) ? (mag - MENU_SWIPE_X_THRESHOLD) / denom : 1.0f;
    u = clampf(u, 0.0f, 1.0f);
    return MENU_ADJ_REPEAT_SLOW_HZ + (MENU_ADJ_REPEAT_FAST_HZ - MENU_ADJ_REPEAT_SLOW_HZ) * u;
}

/* 列表页连续滚动速度：和数值页一样随倾斜幅值线性变快，但上限更慢，保证图标切换看得清 */
static float list_repeat_hz(float mag)
{
    float denom = MENU_SWIPE_X_FAST - MENU_SWIPE_X_THRESHOLD;
    float u = (denom > 0.0f) ? (mag - MENU_SWIPE_X_THRESHOLD) / denom : 1.0f;
    u = clampf(u, 0.0f, 1.0f);
    return MENU_LIST_REPEAT_SLOW_HZ + (MENU_LIST_REPEAT_FAST_HZ - MENU_LIST_REPEAT_SLOW_HZ) * u;
}

/* 流体颜色无极调节：保持倾斜时按倾角连续改变色相（256 级/整圈），
 * 轻靠约 70 级/秒、倾到最大约 220 级/秒，随手左右倾就能平滑扫过整圈颜色。 */
static float fluid_color_repeat_hz(float mag)
{
    float denom = MENU_SWIPE_X_FAST - MENU_SWIPE_X_THRESHOLD;
    float u = (denom > 0.0f) ? (mag - MENU_SWIPE_X_THRESHOLD) / denom : 1.0f;
    u = clampf(u, 0.0f, 1.0f);
    return 70.0f + (220.0f - 70.0f) * u;
}

static int countdown_total_s(const app_settings_t *cfg)
{
    return (int)cfg->cd_hours * 3600 + (int)cfg->cd_minutes * 60 + (int)cfg->cd_seconds;
}

/* ---------------- 内容栅格绘制（11x11 逻辑像素，最后按圆形 mask 输出） ---------------- */

/* 图标颜色字符：'0'..'7'=ICON_PALETTE 色格；兼容旧式 C=青 Y=黄 G=绿 R=红 O=橙 W=白；
 * '#' 沿用调用方传入的默认色。调色板颜色由 ws2812_set_capped() 统一做通道上限处理。 */
static ui_color_t icon_cell_color(char p, ui_color_t base)
{
    if (p >= '0' && p <= '7') {
        int idx = p - '0';
        return (ui_color_t){ ICON_PALETTE[idx][0], ICON_PALETTE[idx][1], ICON_PALETTE[idx][2] };
    }
    switch (p) {
    case 'C': return UI_CYAN;
    case 'Y': return UI_YELLOW;
    case 'G': return UI_GREEN;
    case 'R': return UI_RED;
    case 'O': return UI_ORANGE;
    case 'W': return UI_WHITE;
    case '#':
    default:  return base;
    }
}

static void put_icon_pixel(ui_px_t g[LED_GRID][LED_GRID], int x, int y,
                           ui_color_t c, uint8_t max_br)
{
    /* 严格按图标点阵的色格输出，不再按到中心距离压暗边缘，
     * 避免硬件实际显示与编辑器点阵/设计稿出现明暗偏差。 */
    g[y][x] = (ui_px_t){ c.r, c.g, c.b, max_br };
}

static void put_icon(ui_px_t g[LED_GRID][LED_GRID], const char *const icon[11],
                     ui_color_t base, uint8_t max_br)
{
    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            char p = icon[y][x];
            if (p == '.' || p == ' ') continue;
            put_icon_pixel(g, x, y, icon_cell_color(p, base), max_br);
        }
    }
}

/* 强制单色版本：用于禁用/告警等需要整图统一着色的状态 */
static void put_icon_tinted(ui_px_t g[LED_GRID][LED_GRID], const char *const icon[11],
                            ui_color_t c, uint8_t max_br)
{
    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            char p = icon[y][x];
            if (p == '.' || p == ' ') continue;
            put_icon_pixel(g, x, y, c, max_br);
        }
    }
}

/* 火焰图标同样走逐像素颜色字符（兼容旧 R/O/Y 三色） */
static void put_flame_icon(ui_px_t g[LED_GRID][LED_GRID], uint8_t max_br)
{
    put_icon(g, ICON_FLAME, UI_YELLOW, max_br);
}

/* 居中绘制 1~3 位数字（3x5 字体） */
static void put_number(ui_px_t g[LED_GRID][LED_GRID], int value,
                       ui_color_t c, uint8_t br)
{
    char digits[4];
    int n = 0;
    if (value < 0) value = 0;
    if (value > 999) value = 999;
    if (value >= 100) {
        digits[n++] = (char)('0' + value / 100);
        digits[n++] = (char)('0' + (value / 10) % 10);
        digits[n++] = (char)('0' + value % 10);
    } else if (value >= 10) {
        digits[n++] = (char)('0' + value / 10);
        digits[n++] = (char)('0' + value % 10);
    } else {
        digits[n++] = (char)('0' + value);
    }
    int width = n * 3 + (n - 1);
    int x0 = (11 - width) / 2;
    int y0 = 3;
    for (int i = 0; i < n; i++) {
        int d = digits[i] - '0';
        int dx = x0 + i * 4;
        for (int row = 0; row < 5; row++) {
            uint8_t bits = DIGIT_FONT[d][row];
            for (int col = 0; col < 3; col++) {
                if ((bits & (1u << (2 - col))) == 0) continue;
                int x = dx + col;
                int y = y0 + row;
                if (x < 0 || x >= LED_GRID || y < 0 || y >= LED_GRID) continue;
                g[y][x] = (ui_px_t){ c.r, c.g, c.b, br };
            }
        }
    }
}

/* 把当前菜单项中文名画成从右向左滚动的一行（11x11 字模，字距 2 格）。
 * 起始时先露出首字左侧 3 格，双击后立刻有反馈；滚到整段完全离开左侧即结束。
 * 顶部/左右三个手势圆点位置留给导航指示，不被文字盖住。 */
static void put_name_ticker(ui_px_t g[LED_GRID][LED_GRID], const menu_ctx_t *m)
{
    if (!menu_name_active(m)) return;
    int n = ui_text_char_count(m->name_text);
    int width = ui_text_width_px(m->name_text);
    int start_x0 = LED_GRID - MENU_NAME_START_INSET;
    float travel = (float)(start_x0 + width);
    float offset = (m->name_dur > 0.0f) ? (travel * (m->name_t / m->name_dur)) : 0.0f;
    int base_x = start_x0 - (int)(offset + 0.5f);
    for (int i = 0; i < n; i++) {
        uint16_t rows[UI_TEXT_GLYPH_H];
        if (!ui_text_glyph_rows(m->name_text, i, rows)) continue;
        int gx = base_x + i * (UI_TEXT_GLYPH_W + UI_TEXT_GLYPH_GAP);
        if (gx >= LED_GRID || gx + UI_TEXT_GLYPH_W <= 0) continue;
        for (int y = 0; y < UI_TEXT_GLYPH_H; y++) {
            uint16_t bits = rows[y];
            if (bits == 0) continue;
            for (int col = 0; col < UI_TEXT_GLYPH_W; col++) {
                if ((bits & (1u << (UI_TEXT_GLYPH_W - 1 - col))) == 0) continue;
                int x = gx + col;
                if (x < 0 || x >= LED_GRID) continue;
                g[y][x] = (ui_px_t){ UI_CYAN.r, UI_CYAN.g, UI_CYAN.b, 255 };
            }
        }
    }
}

/* 当前流体颜色（连续色相 0..255 → RGB），用于菜单水滴图标与调色预览 */
static ui_color_t fluid_color_ui(const app_settings_t *cfg)
{
    uint8_t rgb[3];
    fluid_hue_rgb(cfg ? cfg->color_idx : FLUID_HUE_DEFAULT, rgb);
    return (ui_color_t){ rgb[0], rgb[1], rgb[2] };
}

static void put_icon_tinted(ui_px_t g[LED_GRID][LED_GRID], const char *const icon[11],
                            ui_color_t c, uint8_t max_br);

static void build_content(const menu_ctx_t *m, menu_page_t page, int sel,
                          const app_settings_t *cfg, ui_px_t out[LED_GRID][LED_GRID])
{
    memset(out, 0, sizeof(ui_px_t) * LED_GRID * LED_GRID);

    switch (page) {
    case MENU_PAGE_MAIN:
        if (sel == 0) put_icon(out, ICON_DROP, ICON_COLOR_DROP, 255);
        else if (sel == 1) put_flame_icon(out, 255);
        else if (sel == 2) put_icon(out, ICON_ANIM, ICON_COLOR_ANIM, 255);
        else if (sel == 3) put_icon(out, ICON_SHOWCASE, ICON_COLOR_SHOWCASE, 255);
        else if (sel == 4) put_icon(out, ICON_HOURGLASS, ICON_COLOR_HOURGLASS, 255);
        else if (sel == 5) put_icon(out, ICON_STOPWATCH, ICON_COLOR_STOPWATCH, 255);
        else if (sel == 6) put_icon(out, ICON_GAME, ICON_COLOR_GAME, 255);
        else if (sel == 7) put_icon(out, ICON_GEAR, ICON_COLOR_GEAR, 255);
        else put_icon(out, ICON_POWER, ICON_COLOR_POWER, 255);
        break;

    case MENU_PAGE_COUNTDOWN:
        if (sel == 0) put_icon(out, ICON_CD_HOURS, ICON_COLOR_CD_HOURS, 255);
        else if (sel == 1) put_icon(out, ICON_CD_MINUTES, ICON_COLOR_CD_MINUTES, 255);
        else if (sel == 2) put_icon(out, ICON_CD_SECONDS, ICON_COLOR_CD_SECONDS, 255);
        else if (sel == 3) {
            if (countdown_total_s(cfg) > 0) {
                put_icon(out, ICON_START, ICON_COLOR_START, 255);
            } else {
                put_icon_tinted(out, ICON_START, UI_RED, 120);
            }
        } else {
            put_icon(out, ICON_BACK, ICON_COLOR_BACK, 255);
        }
        break;

    case MENU_PAGE_SETTINGS:
        if (sel == 0) put_icon(out, ICON_PARTICLES, ICON_COLOR_PARTICLES, 255);
        else if (sel == 1) put_icon(out, ICON_BRIGHTNESS, ICON_COLOR_BRIGHTNESS, 255);
        else if (sel == 2) put_icon(out, ICON_POWER, ICON_COLOR_POWER, 255);
        else if (sel == 3) put_icon(out, ICON_FPS, ICON_COLOR_FPS, 255);   /* FPS 图标固定白色 */
        else if (sel == 4) {
            /* 流体设置入口：使用流体水滴图标，并按当前流体颜色着色 */
            put_icon_tinted(out, ICON_DROP, fluid_color_ui(cfg), 255);
        }
        else if (sel == 5) put_icon(out, ICON_SENSITIVITY, ICON_COLOR_SENS, 255);
        else if (sel == 6) put_icon(out, ICON_RECALIB, ICON_COLOR_RECALIB, 255);
        else put_icon(out, ICON_BACK, ICON_COLOR_BACK, 255);
        break;

    case MENU_PAGE_FLUID:
        if (sel == 0) put_icon_tinted(out, ICON_DROP, fluid_color_ui(cfg), 255);
        else put_icon(out, ICON_BACK, ICON_COLOR_BACK, 255);
        break;

    case MENU_PAGE_SENSITIVITY:
        if (sel == 0) put_icon(out, ICON_BOOT_SENS, ICON_COLOR_BOOT_SENS, 255);
        else if (sel == 1) put_icon(out, ICON_SHAKE_SENS, ICON_COLOR_SHAKE_SENS, 255);
        else put_icon(out, ICON_BACK, ICON_COLOR_BACK, 255);
        break;

    case MENU_PAGE_ADJ_FLUID_COLOR: {
        /* 全盘点亮当前流体颜色作为实时预览；圆弧/顶部圆点随后覆盖在外圈，交互状态仍清晰 */
        ui_color_t c = fluid_color_ui(cfg);
        for (int y = 0; y < LED_GRID; y++) {
            for (int x = 0; x < LED_GRID; x++) {
                out[y][x] = (ui_px_t){ c.r, c.g, c.b, 130 };
            }
        }
        break;
    }

    case MENU_PAGE_ADJ_CD_HOURS:
    case MENU_PAGE_ADJ_CD_MINUTES:
    case MENU_PAGE_ADJ_CD_SECONDS:
    case MENU_PAGE_ADJ_PARTICLES:
    case MENU_PAGE_ADJ_BRIGHTNESS:
    case MENU_PAGE_ADJ_AUTO_OFF:
    case MENU_PAGE_ADJ_FPS:
    case MENU_PAGE_ADJ_BOOT_SENS:
    case MENU_PAGE_ADJ_SHAKE_SENS: {
        int value = 0;
        bool show_inf = false;
        if (page == MENU_PAGE_ADJ_CD_HOURS) value = (int)cfg->cd_hours;
        else if (page == MENU_PAGE_ADJ_CD_MINUTES) value = (int)cfg->cd_minutes;
        else if (page == MENU_PAGE_ADJ_CD_SECONDS) value = (int)cfg->cd_seconds;
        else if (page == MENU_PAGE_ADJ_PARTICLES) value = (int)cfg->particles;
        else if (page == MENU_PAGE_ADJ_BRIGHTNESS) value = (int)cfg->brightness_pct;
        else if (page == MENU_PAGE_ADJ_AUTO_OFF) {
            show_inf = (cfg->auto_off_s == SETTINGS_AUTO_OFF_UNLIMITED);
            value = (int)cfg->auto_off_s;
        }
        else if (page == MENU_PAGE_ADJ_FPS) {
            show_inf = settings_fps_is_unlimited((int)cfg->fps_idx);
            value = (int)settings_fps_value((int)cfg->fps_idx);
        }
        else if (page == MENU_PAGE_ADJ_BOOT_SENS) value = (int)cfg->boot_sens;
        else value = (int)cfg->shake_sens;

        float pulse = 0.0f;
        if (m && m->value_pulse_t > 0.0f) {
            pulse = clampf(m->value_pulse_t / MENU_VALUE_PULSE_S, 0.0f, 1.0f);
        }
        uint8_t br = (uint8_t)(190.0f + 65.0f * pulse);
        if (show_inf) {
            put_icon(out, ICON_INFINITE, ICON_COLOR_INFINITE, br);
        } else {
            put_number(out, value, UI_GREEN, br);
        }
        break;
    }
    default:
        break;
    }
}

/* 合成当前应显示的内容层（含同页左右滑动 / 跨页粒子铺满再缩回动画） */
static void build_display_content(const menu_ctx_t *m, const app_settings_t *cfg,
                                  ui_px_t out[LED_GRID][LED_GRID])
{
    ui_px_t cur[LED_GRID][LED_GRID];
    build_content(m, m->page, m->sel, cfg, cur);

    bool in_trans = (m->trans_dur > 0.0f && m->trans_t < m->trans_dur && m->trans_kind != TRANS_NONE);
    if (!in_trans && menu_name_active(m)) {
        memset(cur, 0, sizeof(cur));
        put_name_ticker(cur, m);
        memcpy(out, cur, sizeof(cur));
        return;
    }
    if (!in_trans) {
        memcpy(out, cur, sizeof(cur));
        return;
    }

    ui_px_t prev[LED_GRID][LED_GRID];
    build_content(m, m->trans_prev_page, m->trans_prev_sel, cfg, prev);

    float p = clampf(m->trans_t / m->trans_dur, 0.0f, 1.0f);

    /* 跨页进入/退出：中心粒子向外扩散 → 直接铺满全屏 → 向中心缩回。
     * 铺满前半段背景是旧页面；进入全屏填充之前即切成新页面背景，缩回时逐步露出新页。 */
    if (m->trans_kind == TRANS_PAGE) {
        bool before_full = (p < UI_FX_FULL_START);
        memcpy(out, before_full ? prev : cur, sizeof(ui_px_t) * LED_GRID * LED_GRID);
        for (int y = 0; y < LED_GRID; y++) {
            for (int x = 0; x < LED_GRID; x++) {
                uint8_t br = 0;
                if (ui_fx_particle(x, y, p, m->anim_t, &br)) {
                    out[y][x] = (ui_px_t){ UI_CYAN.r, UI_CYAN.g, UI_CYAN.b, br };
                }
            }
        }
        return;
    }

    /* 同页左右滑动（保持不变） */
    float e = 1.0f - (1.0f - p) * (1.0f - p) * (1.0f - p);   /* ease-out cubic：起步快、落位稳 */
    int off = (int)(e * (float)SLIDE_DIST + 0.5f);
    if (off >= SLIDE_DIST) {
        memcpy(out, cur, sizeof(cur));
        return;
    }

    memset(out, 0, sizeof(ui_px_t) * LED_GRID * LED_GRID);
    int dir = (m->trans_dir >= 0) ? 1 : -1;
    bool horizontal = (m->trans_kind == TRANS_ITEM);

    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            const ui_px_t *po = NULL, *pn = NULL;
            if (horizontal) {
                int sx_old = x + dir * off;
                int sx_new = x + dir * (off - SLIDE_DIST);
                if (sx_old >= 0 && sx_old < LED_GRID) po = &prev[y][sx_old];
                if (sx_new >= 0 && sx_new < LED_GRID) pn = &cur[y][sx_new];
            } else {
                int sy_old = y + dir * off;
                int sy_new = y + dir * (off - SLIDE_DIST);
                if (sy_old >= 0 && sy_old < LED_GRID) po = &prev[sy_old][x];
                if (sy_new >= 0 && sy_new < LED_GRID) pn = &cur[sy_new][x];
            }
            bool n_on = pn && pn->br > 0 && (pn->r | pn->g | pn->b);
            bool o_on = po && po->br > 0 && (po->r | po->g | po->b);
            if (n_on) {
                out[y][x] = *pn;          /* 新页面/新项目保持全亮 */
            } else if (o_on) {
                ui_px_t old_px = *po;
                old_px.br = (uint8_t)((float)old_px.br * (1.0f - 0.65f * e));  /* 旧内容滑出时渐暗，方向更清楚 */
                out[y][x] = old_px;
            }
        }
    }
}

static void output_content_grid(const ui_px_t g[LED_GRID][LED_GRID])
{
    for (int y = 0; y < LED_GRID; y++) {
        for (int x = 0; x < LED_GRID; x++) {
            int idx = led_map[y][x];
            if (idx < 0) continue;
            const ui_px_t *px = &g[y][x];
            if (px->br == 0 || (px->r | px->g | px->b) == 0) continue;
            ws2812_set_capped(idx, px->r, px->g, px->b, px->br);
        }
    }
}

/* ---------------- 菜单状态与手势 ---------------- */

static void menu_enter_common(menu_ctx_t *m, menu_page_t page, int sel)
{
    memset(m, 0, sizeof(*m));
    m->page = page;
    m->sel = sel;
    ui_nav_init(&m->nav, true);   /* 进入菜单/子页先等回中再接受手势 */
    m->block_t = MENU_INPUT_BLOCK_S;
}

void menu_enter_root_at(menu_ctx_t *m, int sel)
{
    menu_enter_common(m, MENU_PAGE_MAIN, clamp_int(sel, 0, MENU_ROOT_COUNT - 1));
}

void menu_enter_root(menu_ctx_t *m)
{
    menu_enter_root_at(m, 0);
}

static void start_transition(menu_ctx_t *m, uint8_t kind, menu_page_t prev_page,
                             int prev_sel, int dir, float dur);

/* 摇晃/退出回到主菜单：恢复到上次停留的主菜单项；在子页/不同项时播放跨页粒子动画。 */
void menu_enter_root_at_animated(menu_ctx_t *m, int sel)
{
    sel = clamp_int(sel, 0, MENU_ROOT_COUNT - 1);
    menu_page_t old_page = m->page;
    int old_sel = m->sel;
    menu_enter_root_at(m, sel);
    if (old_page != MENU_PAGE_MAIN || old_sel != sel) {
        start_transition(m, TRANS_PAGE, old_page, old_sel, -1, MENU_ANIM_PAGE_S);
    }
}

void menu_enter_root_animated(menu_ctx_t *m)
{
    menu_enter_root_at_animated(m, 0);
}

void menu_prewarm_input(menu_ctx_t *m, float dt, const float g_down[3])
{
    if (!m || !g_down || dt <= 0.0f) return;
    if (dt > 0.25f) dt = 0.25f;
    if (m->block_t > 0.0f) {
        m->block_t -= dt;
        if (m->block_t < 0.0f) m->block_t = 0.0f;
    }
    /* 带 BLOCKED 标记：ui_nav 仍会做中性俯仰基准建立与“等待回中”吸收姿态，
     * 但不会平滑/滑动/确认，也不产生任何事件。 */
    (void)ui_nav_update(&m->nav, dt, g_down, &UI_NAV_CFG_DEFAULT, UI_NAV_FLAG_BLOCKED);
}

void menu_enter_settings(menu_ctx_t *m)
{
    menu_enter_common(m, MENU_PAGE_SETTINGS, 0);
}

void menu_enter_countdown(menu_ctx_t *m)
{
    menu_enter_common(m, MENU_PAGE_COUNTDOWN, 0);
}

static void start_transition(menu_ctx_t *m, uint8_t kind, menu_page_t prev_page,
                             int prev_sel, int dir, float dur)
{
    m->trans_kind = kind;
    m->trans_prev_page = prev_page;
    m->trans_prev_sel = prev_sel;
    m->trans_dir = (int8_t)dir;
    m->trans_t = 0.0f;
    m->trans_dur = dur;
}

static uint32_t handle_swipe(menu_ctx_t *m, int dir, app_settings_t *cfg)
{
    uint32_t evt = MENU_EVT_NONE;
    menu_hide_name(m);
    switch (m->page) {
    case MENU_PAGE_MAIN: {
        int count = MENU_ROOT_COUNT;
        int old_sel = m->sel;
        m->sel = (m->sel + dir + count) % count;
        if (m->sel != old_sel) {
            start_transition(m, TRANS_ITEM, m->page, old_sel, dir, MENU_ANIM_ITEM_S);
        }
        break;
    }
    case MENU_PAGE_COUNTDOWN: {
        int count = 5;
        int old_sel = m->sel;
        m->sel = (m->sel + dir + count) % count;
        if (m->sel != old_sel) {
            start_transition(m, TRANS_ITEM, m->page, old_sel, dir, MENU_ANIM_ITEM_S);
        }
        break;
    }
    case MENU_PAGE_SETTINGS: {
        int count = MENU_SETTINGS_COUNT;   /* 粒子/亮度/自动关机/帧率/流体/灵敏度/重校准/返回 */
        int old_sel = m->sel;
        m->sel = (m->sel + dir + count) % count;
        if (m->sel != old_sel) {
            start_transition(m, TRANS_ITEM, m->page, old_sel, dir, MENU_ANIM_ITEM_S);
        }
        break;
    }
    case MENU_PAGE_FLUID: {
        int count = 2;   /* 流体颜色/返回 */
        int old_sel = m->sel;
        m->sel = (m->sel + dir + count) % count;
        if (m->sel != old_sel) {
            start_transition(m, TRANS_ITEM, m->page, old_sel, dir, MENU_ANIM_ITEM_S);
        }
        break;
    }
    case MENU_PAGE_SENSITIVITY: {
        int count = 3;
        int old_sel = m->sel;
        m->sel = (m->sel + dir + count) % count;
        if (m->sel != old_sel) {
            start_transition(m, TRANS_ITEM, m->page, old_sel, dir, MENU_ANIM_ITEM_S);
        }
        break;
    }
    case MENU_PAGE_ADJ_CD_HOURS: {
        int v = clamp_int((int)cfg->cd_hours + dir,
                          SETTINGS_CD_HOURS_MIN, SETTINGS_CD_HOURS_MAX);
        if ((uint8_t)v != cfg->cd_hours) {
            cfg->cd_hours = (uint8_t)v;
            evt |= MENU_EVT_COUNTDOWN_CHANGED;
            m->value_pulse_t = MENU_VALUE_PULSE_S;
        }
        break;
    }
    case MENU_PAGE_ADJ_CD_MINUTES: {
        int v = clamp_int((int)cfg->cd_minutes + dir,
                          SETTINGS_CD_MINUTES_MIN, SETTINGS_CD_MINUTES_MAX);
        if ((uint8_t)v != cfg->cd_minutes) {
            cfg->cd_minutes = (uint8_t)v;
            evt |= MENU_EVT_COUNTDOWN_CHANGED;
            m->value_pulse_t = MENU_VALUE_PULSE_S;
        }
        break;
    }
    case MENU_PAGE_ADJ_CD_SECONDS: {
        int v = clamp_int((int)cfg->cd_seconds + dir,
                          SETTINGS_CD_SECONDS_MIN, SETTINGS_CD_SECONDS_MAX);
        if ((uint8_t)v != cfg->cd_seconds) {
            cfg->cd_seconds = (uint8_t)v;
            evt |= MENU_EVT_COUNTDOWN_CHANGED;
            m->value_pulse_t = MENU_VALUE_PULSE_S;
        }
        break;
    }
    case MENU_PAGE_ADJ_PARTICLES: {
        int v = (int)cfg->particles + dir * SETTINGS_PARTICLES_STEP;
        v = clamp_int(v, SETTINGS_PARTICLES_MIN, SETTINGS_PARTICLES_MAX);
        if ((uint16_t)v != cfg->particles) {
            cfg->particles = (uint16_t)v;
            evt |= MENU_EVT_PARTICLES_CHANGED;
            m->value_pulse_t = MENU_VALUE_PULSE_S;
        }
        break;
    }
    case MENU_PAGE_ADJ_BRIGHTNESS: {
        /* 最低可调到 1%：1..5% 之间逐 1% 微调（1 2 3 4 5 都能停），
         * 离开低亮度区后按 5% 一档调节（5↔10↔15 ... 100）。 */
        int cur = (int)cfg->brightness_pct;
        int step;
        if (dir > 0) step = (cur >= SETTINGS_BRIGHTNESS_FINE_MAX) ? SETTINGS_BRIGHTNESS_STEP : 1;
        else step = (cur <= SETTINGS_BRIGHTNESS_FINE_MAX) ? 1 : SETTINGS_BRIGHTNESS_STEP;
        int v = cur + dir * step;
        v = clamp_int(v, SETTINGS_BRIGHTNESS_MIN, SETTINGS_BRIGHTNESS_MAX);
        if ((uint8_t)v != cfg->brightness_pct) {
            cfg->brightness_pct = (uint8_t)v;
            evt |= MENU_EVT_BRIGHTNESS_CHANGED;
            m->value_pulse_t = MENU_VALUE_PULSE_S;
        }
        break;
    }
    case MENU_PAGE_ADJ_AUTO_OFF: {
        /* 5,10,...,120,无限(0)：120 再向右进入无限；无限向左回到 120 */
        int cur = (int)cfg->auto_off_s;
        int v;
        if (cur == SETTINGS_AUTO_OFF_UNLIMITED) {
            v = (dir > 0) ? SETTINGS_AUTO_OFF_UNLIMITED : SETTINGS_AUTO_OFF_MAX;
        } else if (dir > 0) {
            if (cur >= SETTINGS_AUTO_OFF_MAX) v = SETTINGS_AUTO_OFF_UNLIMITED;
            else {
                v = cur + SETTINGS_AUTO_OFF_STEP;
                if (v > SETTINGS_AUTO_OFF_MAX) v = SETTINGS_AUTO_OFF_MAX;
            }
        } else {
            v = cur - SETTINGS_AUTO_OFF_STEP;
            if (v < SETTINGS_AUTO_OFF_MIN) v = SETTINGS_AUTO_OFF_MIN;
        }
        if ((uint8_t)v != cfg->auto_off_s) {
            cfg->auto_off_s = (uint8_t)v;
            evt |= MENU_EVT_AUTO_OFF_CHANGED;
            m->value_pulse_t = MENU_VALUE_PULSE_S;
        }
        break;
    }
    case MENU_PAGE_ADJ_FPS: {
        int cur = (int)settings_fps_clamp_idx((int)cfg->fps_idx);
        int v = clamp_int(cur + dir, 0, SETTINGS_FPS_COUNT - 1);
        if ((uint8_t)v != cfg->fps_idx) {
            cfg->fps_idx = (uint8_t)v;
            evt |= MENU_EVT_FPS_CHANGED;
            m->value_pulse_t = MENU_VALUE_PULSE_S;
        }
        break;
    }
    case MENU_PAGE_ADJ_BOOT_SENS: {
        int v = clamp_int((int)cfg->boot_sens + dir * SETTINGS_SENS_STEP,
                          SETTINGS_SENS_MIN, SETTINGS_SENS_MAX);
        if ((uint8_t)v != cfg->boot_sens) {
            cfg->boot_sens = (uint8_t)v;
            evt |= MENU_EVT_SENS_CHANGED;
            m->value_pulse_t = MENU_VALUE_PULSE_S;
        }
        break;
    }
    case MENU_PAGE_ADJ_SHAKE_SENS: {
        int v = clamp_int((int)cfg->shake_sens + dir * SETTINGS_SENS_STEP,
                          SETTINGS_SENS_MIN, SETTINGS_SENS_MAX);
        if ((uint8_t)v != cfg->shake_sens) {
            cfg->shake_sens = (uint8_t)v;
            evt |= MENU_EVT_SENS_CHANGED;
            m->value_pulse_t = MENU_VALUE_PULSE_S;
        }
        break;
    }
    default:
        break;
    }
    return evt;
}

static bool prepare_confirm(menu_ctx_t *m, const app_settings_t *cfg)
{
    m->pending_kind = PEND_NONE;
    switch (m->page) {
    case MENU_PAGE_MAIN:
        if (m->sel == 0) {
            m->pending_kind = PEND_ENTER_FLUID;
        } else if (m->sel == 1) {
            m->pending_kind = PEND_ENTER_FLAME;
        } else if (m->sel == 2) {
            m->pending_kind = PEND_ENTER_ANIM;
        } else if (m->sel == 3) {
            m->pending_kind = PEND_ENTER_SHOWCASE;
        } else if (m->sel == 4) {
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_COUNTDOWN;
            m->pending_sel = 0;
        } else if (m->sel == 5) {
            m->pending_kind = PEND_START_STOPWATCH;
        } else if (m->sel == 6) {
            m->pending_kind = PEND_ENTER_GAME;
        } else if (m->sel == 7) {
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_SETTINGS;
            m->pending_sel = 0;
        } else {
            m->pending_kind = PEND_SHUTDOWN;
        }
        break;
    case MENU_PAGE_COUNTDOWN:
        switch (m->sel) {
        case 0:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_ADJ_CD_HOURS;
            m->pending_sel = 0;
            break;
        case 1:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_ADJ_CD_MINUTES;
            m->pending_sel = 0;
            break;
        case 2:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_ADJ_CD_SECONDS;
            m->pending_sel = 0;
            break;
        case 3:
            /* 0:00:00 不能开始：返回 false，顶部圆点红闪提示 */
            if (countdown_total_s(cfg) <= 0) {
                return false;
            }
            m->pending_kind = PEND_START_COUNTDOWN;
            break;
        default:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_MAIN;
            m->pending_sel = 5;   /* 返回主菜单时停在“倒计时”项 */
            break;
        }
        break;
    case MENU_PAGE_SETTINGS:
        switch (m->sel) {
        case 0:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_ADJ_PARTICLES;
            m->pending_sel = 0;
            break;
        case 1:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_ADJ_BRIGHTNESS;
            m->pending_sel = 0;
            break;
        case 2:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_ADJ_AUTO_OFF;
            m->pending_sel = 0;
            break;
        case 3:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_ADJ_FPS;
            m->pending_sel = 0;
            break;
        case 4:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_FLUID;
            m->pending_sel = 0;
            break;
        case 5:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_SENSITIVITY;
            m->pending_sel = 0;
            break;
        case 6:
            m->pending_kind = PEND_RECALIB;
            break;
        default:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_MAIN;
            m->pending_sel = 7;   /* 返回主菜单时停在“设置”项 */
            break;
        }
        break;
    case MENU_PAGE_FLUID:
        switch (m->sel) {
        case 0:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_ADJ_FLUID_COLOR;
            m->pending_sel = 0;
            break;
        default:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_SETTINGS;
            m->pending_sel = 4;   /* 返回设置页停在“流体设置”项 */
            break;
        }
        break;
    case MENU_PAGE_SENSITIVITY:
        switch (m->sel) {
        case 0:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_ADJ_BOOT_SENS;
            m->pending_sel = 0;
            break;
        case 1:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_ADJ_SHAKE_SENS;
            m->pending_sel = 0;
            break;
        default:
            m->pending_kind = PEND_PAGE;
            m->pending_page = MENU_PAGE_SETTINGS;
            m->pending_sel = 5;   /* 返回设置页停在“灵敏度”项 */
            break;
        }
        break;
    case MENU_PAGE_ADJ_CD_HOURS:
        m->pending_kind = PEND_PAGE;
        m->pending_page = MENU_PAGE_COUNTDOWN;
        m->pending_sel = 0;
        break;
    case MENU_PAGE_ADJ_CD_MINUTES:
        m->pending_kind = PEND_PAGE;
        m->pending_page = MENU_PAGE_COUNTDOWN;
        m->pending_sel = 1;
        break;
    case MENU_PAGE_ADJ_CD_SECONDS:
        m->pending_kind = PEND_PAGE;
        m->pending_page = MENU_PAGE_COUNTDOWN;
        m->pending_sel = 2;
        break;
    case MENU_PAGE_ADJ_PARTICLES:
        m->pending_kind = PEND_PAGE;
        m->pending_page = MENU_PAGE_SETTINGS;
        m->pending_sel = 0;
        break;
    case MENU_PAGE_ADJ_BRIGHTNESS:
        m->pending_kind = PEND_PAGE;
        m->pending_page = MENU_PAGE_SETTINGS;
        m->pending_sel = 1;
        break;
    case MENU_PAGE_ADJ_AUTO_OFF:
        m->pending_kind = PEND_PAGE;
        m->pending_page = MENU_PAGE_SETTINGS;
        m->pending_sel = 2;
        break;
    case MENU_PAGE_ADJ_FPS:
        m->pending_kind = PEND_PAGE;
        m->pending_page = MENU_PAGE_SETTINGS;
        m->pending_sel = 3;
        break;
    case MENU_PAGE_ADJ_BOOT_SENS:
        m->pending_kind = PEND_PAGE;
        m->pending_page = MENU_PAGE_SENSITIVITY;
        m->pending_sel = 0;
        break;
    case MENU_PAGE_ADJ_SHAKE_SENS:
        m->pending_kind = PEND_PAGE;
        m->pending_page = MENU_PAGE_SENSITIVITY;
        m->pending_sel = 1;
        break;
    case MENU_PAGE_ADJ_FLUID_COLOR:
        m->pending_kind = PEND_PAGE;
        m->pending_page = MENU_PAGE_FLUID;
        m->pending_sel = 0;
        break;
    default:
        return false;
    }
    return m->pending_kind != PEND_NONE;
}

static int page_depth(menu_page_t page)
{
    if (page == MENU_PAGE_MAIN) return 0;
    if (page == MENU_PAGE_COUNTDOWN || page == MENU_PAGE_SETTINGS) return 1;
    if (page == MENU_PAGE_SENSITIVITY || page == MENU_PAGE_FLUID) return 2;
    if (page == MENU_PAGE_ADJ_BOOT_SENS || page == MENU_PAGE_ADJ_SHAKE_SENS ||
        page == MENU_PAGE_ADJ_FLUID_COLOR) return 3;
    return 2;
}

static uint32_t execute_pending(menu_ctx_t *m)
{
    uint32_t evt = MENU_EVT_NONE;
    switch (m->pending_kind) {
    case PEND_PAGE: {
        menu_page_t old_page = m->page;
        int old_sel = m->sel;
        m->page = m->pending_page;
        m->sel = m->pending_sel;
        if (old_page != m->page) {
            int dir = (page_depth(m->page) >= page_depth(old_page)) ? +1 : -1;
            start_transition(m, TRANS_PAGE, old_page, old_sel, dir, MENU_ANIM_PAGE_S);
        }
        break;
    }
    case PEND_ENTER_FLUID:
        evt |= MENU_EVT_ENTER_FLUID;
        break;
    case PEND_ENTER_SHOWCASE:
        evt |= MENU_EVT_ENTER_SHOWCASE;
        break;
    case PEND_ENTER_FLAME:
        evt |= MENU_EVT_ENTER_FLAME;
        break;
    case PEND_ENTER_ANIM:
        evt |= MENU_EVT_ENTER_ANIM;
        break;
    case PEND_ENTER_GAME:
        evt |= MENU_EVT_ENTER_GAME;
        break;
    case PEND_RECALIB:
        evt |= MENU_EVT_RECALIBRATE;
        break;
    case PEND_START_COUNTDOWN:
        evt |= MENU_EVT_START_COUNTDOWN;
        break;
    case PEND_START_STOPWATCH:
        evt |= MENU_EVT_START_STOPWATCH;
        break;
    case PEND_SHUTDOWN:
        evt |= MENU_EVT_SHUTDOWN;
        break;
    default:
        break;
    }
    m->pending_kind = PEND_NONE;
    return evt;
}

static bool is_adjust_page(menu_page_t page)
{
    return page == MENU_PAGE_ADJ_PARTICLES ||
           page == MENU_PAGE_ADJ_BRIGHTNESS ||
           page == MENU_PAGE_ADJ_CD_HOURS ||
           page == MENU_PAGE_ADJ_CD_MINUTES ||
           page == MENU_PAGE_ADJ_CD_SECONDS ||
           page == MENU_PAGE_ADJ_AUTO_OFF ||
           page == MENU_PAGE_ADJ_FPS ||
           page == MENU_PAGE_ADJ_BOOT_SENS ||
           page == MENU_PAGE_ADJ_SHAKE_SENS ||
           page == MENU_PAGE_ADJ_FLUID_COLOR;
}

uint32_t menu_update(menu_ctx_t *m, float dt, const float g_down[3], app_settings_t *cfg)
{
    uint32_t evt = MENU_EVT_NONE;
    if (dt <= 0.0f) return evt;
    if (dt > 0.25f) dt = 0.25f;   /* 覆盖 5FPS（200ms 帧间隔），避免菜单计时和手势被截慢 */
    m->anim_t += dt;
    if (m->name_text) {
        m->name_t += dt;
        if (m->name_t >= m->name_dur) menu_hide_name(m);
    }

    if (m->trans_dur > 0.0f && m->trans_t < m->trans_dur) {
        m->trans_t += dt;
        if (m->trans_t > m->trans_dur) m->trans_t = m->trans_dur;
    }
    if (m->value_pulse_t > 0.0f) {
        m->value_pulse_t -= dt;
        if (m->value_pulse_t < 0.0f) m->value_pulse_t = 0.0f;
    }
    if (m->deny_t > 0.0f) {
        m->deny_t -= dt;
        if (m->deny_t < 0.0f) m->deny_t = 0.0f;
    }
    if (m->block_t > 0.0f) {
        m->block_t -= dt;
        if (m->block_t < 0.0f) m->block_t = 0.0f;
    }

    /* 统一手势系统：俯仰基准/前推确认60°保持0.65s/左右滑动/等待回中全部在 ui_nav 内 */
    uint32_t nav_flags = (m->block_t > 0.0f) ? UI_NAV_FLAG_BLOCKED : 0u;
    uint32_t nevt = ui_nav_update(&m->nav, dt, g_down, &UI_NAV_CFG_DEFAULT, nav_flags);

    if (m->nav.rebased || m->nav.locked) {
        m->repeat_dir = 0;
        m->repeat_phase = 0.0f;
        m->list_hold_t = 0.0f;
        if (m->nav.locked) return evt;
    }

    int edge_dir = 0;
    if (nevt & UI_NAV_EVT_SWIPE_RIGHT) edge_dir = +1;
    else if (nevt & UI_NAV_EVT_SWIPE_LEFT) edge_dir = -1;

    bool is_color = (m->page == MENU_PAGE_ADJ_FLUID_COLOR);
    bool is_adj = is_adjust_page(m->page);
    float x = m->nav.x;

    /* 首次跨过阈值：立即切一项/步进一次（连续调色页除外，调色全程连续累积不跳变） */
    if (edge_dir != 0) {
        menu_hide_name(m);
        m->repeat_dir = (int8_t)edge_dir;
        m->repeat_phase = 0.0f;
        m->list_hold_t = 0.0f;
        if (!is_color) evt |= handle_swipe(m, edge_dir, cfg);
    }

    if (m->nav.swipe_dir == 0) {
        /* 回中释放：解锁连发，下一次倾斜重新触发 */
        m->repeat_dir = 0;
        m->repeat_phase = 0.0f;
        m->list_hold_t = 0.0f;
    } else {
        int dir = (int)m->nav.swipe_dir;
        m->repeat_dir = (int8_t)dir;
        float mag = (dir > 0) ? x : -x;

        if (is_color) {
            /* 流体颜色：保持倾斜即按倾角连续改变色相（256 级/整圈，无极平滑） */
            if (mag >= MENU_SWIPE_X_THRESHOLD) {
                float hz = fluid_color_repeat_hz(mag);
                m->repeat_phase += hz * dt;
                int steps = (int)m->repeat_phase;
                if (steps > 8) steps = 8;   /* dt≤0.12s 兜底防异常 */
                if (steps > 0) {
                    m->repeat_phase -= (float)steps;
                    int v = (int)cfg->color_idx + dir * steps;
                    v %= FLUID_HUE_STEPS;
                    if (v < 0) v += FLUID_HUE_STEPS;
                    if ((uint8_t)v != cfg->color_idx) {
                        cfg->color_idx = (uint8_t)v;
                        evt |= MENU_EVT_FLUID_COLOR_CHANGED;
                    }
                }
            } else {
                /* 已锁存但在释放阈值与触发阈值之间：暂停步进，保留方向锁存 */
                m->repeat_phase = 0.0f;
            }
        } else if (is_adj) {
            /* 数值页：到达端点先步进一次（上面 edge 已做），保持端点按倾角连续加减 */
            if (edge_dir == 0) {
                if (mag >= MENU_SWIPE_X_THRESHOLD) {
                    float hz = adjust_repeat_hz(mag);
                    m->repeat_phase += hz * dt;
                    int guard = 0;
                    while (m->repeat_phase >= 1.0f && guard++ < 8) {
                        m->repeat_phase -= 1.0f;
                        evt |= handle_swipe(m, dir, cfg);
                    }
                    if (m->repeat_phase >= 1.0f) m->repeat_phase = 0.0f;
                } else {
                    m->repeat_phase = 0.0f;
                }
            }
        } else {
            /* 列表页：碰到端点先切一项；保持超过延迟后按倾角连续滚动 */
            if (edge_dir == 0) {
                if (mag >= MENU_SWIPE_X_THRESHOLD) {
                    m->list_hold_t += dt;
                    if (m->list_hold_t >= MENU_LIST_REPEAT_DELAY_S) {
                        float hz = list_repeat_hz(mag);
                        m->repeat_phase += hz * dt;
                        int guard = 0;
                        while (m->repeat_phase >= 1.0f && guard++ < 4) {
                            m->repeat_phase -= 1.0f;
                            evt |= handle_swipe(m, dir, cfg);
                        }
                        if (m->repeat_phase >= 1.0f) m->repeat_phase = 0.0f;
                    }
                } else {
                    m->repeat_phase = 0.0f;
                    m->list_hold_t = 0.0f;
                }
            }
        }
    }

    /* 前推确认事件：保持满后立即执行；条件不满足顶部圆点红闪 */
    if (nevt & UI_NAV_EVT_CONFIRM) {
        menu_hide_name(m);
        m->trans_dur = 0.0f;
        m->trans_kind = TRANS_NONE;
        if (prepare_confirm(m, cfg)) {
            uint8_t pending_kind = m->pending_kind;
            m->nav.x = 0.0f;
            /* 注意：不清零 nav.y。保持前倾时 confirm_latched 依赖真实 y 维持锁存，
             * 若清零会在切页瞬间误判成已回摆而自动连触发下一页；
             * 用户回摆到约 40° 以下时 ui_nav 自动解锁下一次确认。 */
            m->nav.swipe_dir = 0;
            m->repeat_dir = 0;
            m->repeat_phase = 0.0f;
            m->list_hold_t = 0.0f;
            if (pending_kind == PEND_PAGE) {
                /* 切页确认后不回中：继续倾斜即可立即左右滑动/调节；
                 * confirm_latched 仍会在保持前倾时阻止重复确认。 */
                m->nav.ignore_until_neutral = false;
                m->nav.pitch_confirm_wait = false;
                m->nav.pitch_settle_t = 0.0f;
            } else {
                /* 进入独立模式/关机/校准：等待回中/回摆后再释放输入 */
                ui_nav_wait_neutral(&m->nav, true);
            }
            evt |= execute_pending(m);
        } else {
            m->deny_t = MENU_DENY_FLASH_S;
        }
    }

    return evt;
}

void menu_draw(const menu_ctx_t *m, const app_settings_t *cfg)
{
    ws2812_clear();

    /* 1) 左右圆点：静息为暗青；倾斜时朝目标方向渐亮，由后续圆弧/命中色覆盖。
     *    中文名滚动时让位给完整 11x11 字模，避免切断笔画。 */
    bool showing_name = menu_name_active(m) &&
                        !(m->trans_dur > 0.0f && m->trans_t < m->trans_dur && m->trans_kind != TRANS_NONE);
    if (!showing_name) {
        float pl = clampf(-m->nav.x / MENU_SWIPE_X_THRESHOLD, 0.0f, 1.0f);
        float pr = clampf(m->nav.x / MENU_SWIPE_X_THRESHOLD, 0.0f, 1.0f);
        set_led_color(LEFT_LED_IDX, UI_CYAN, (uint8_t)(90.0f + 80.0f * pl));
        set_led_color(RIGHT_LED_IDX, UI_CYAN, (uint8_t)(90.0f + 80.0f * pr));
    }

    /* 2) 中央内容（图标/数字 + 过渡动画）；先画内容，圆弧后画以完整到达左右端点 */
    ui_px_t content[LED_GRID][LED_GRID];
    build_display_content(m, cfg, content);
    output_content_grid(content);

    /* 3) 左右倾斜圆弧：所有页面统一走完整 7 颗灯，随倾斜度从顶部延伸到最左/最右圆点；
     *    到达端点时整条变黄色并脉冲。数值页不再截短圆弧。
     *    中文名滚动时隐藏交互圆弧，避免文字笔画被圆弧切断。 */
    float ax = m->nav.x;
    float p = clampf(fabsf(ax) / MENU_SWIPE_X_THRESHOLD, 0.0f, 1.0f);
    if (p > 0.01f && !showing_name && !m->nav.locked && !m->nav.ignore_until_neutral && m->block_t <= 0.0f) {
        const uint8_t *path = (ax < 0.0f) ? ARC_LEFT : ARC_RIGHT;
        bool hit = (p >= 0.999f);
        int n_arc = (int)(p * (float)(ARC_LEN - 1) + 0.999f);
        if (n_arc > ARC_LEN - 1) n_arc = ARC_LEN - 1;
        float pulse = 0.5f + 0.5f * sinf(m->anim_t * UI_TWO_PI * 5.0f);
        for (int i = 0; i < n_arc; i++) {
            if (hit) {
                uint8_t br = (uint8_t)(195.0f + 60.0f * pulse);
                set_led_color(path[i], UI_YELLOW, br);
            } else if (i == n_arc - 1) {
                set_led_color(path[i], UI_CYAN, 255);
            } else {
                set_led_color(path[i], UI_CYAN, 190);
            }
        }
        if (hit) {
            /* 端点本身也点亮，保证圆弧到达最左/最右圆点 */
            uint8_t br = (uint8_t)(205.0f + 50.0f * pulse);
            set_led_color(path[ARC_LEN - 1], UI_YELLOW, br);
        }
    }

    float deny_ph = 0.5f + 0.5f * sinf(m->anim_t * UI_TWO_PI * 4.0f);
    uint8_t deny_br = (uint8_t)(60.0f + 165.0f * deny_ph + 0.5f);

    /* 4) 前推确认进度环 / 拒绝红环（外圈从顶部顺时针填充） */
    if (m->nav.hold_active) {
        float hp = clampf(m->nav.hold_t / MENU_CONFIRM_HOLD_S, 0.0f, 1.0f);
        int filled = (int)(hp * (float)RING_LEN + 0.999f);
        if (filled > RING_LEN) filled = RING_LEN;
        for (int i = 0; i < filled; i++) {
            if (i == filled - 1) {
                set_led_color(RING_CW[i], UI_GREEN, 255);
            } else {
                set_led_color(RING_CW[i], UI_GREEN, 185);
            }
        }
    } else if (m->deny_t > 0.0f) {
        for (int i = 0; i < RING_LEN; i++) {
            set_led_color(RING_CW[i], UI_RED, deny_br);
        }
    }

    /* 5) 顶部圆点：白 → 绿渐变；前推保持阶段绿色脉动；拒绝红色平滑渐变闪烁。
     *    中文名滚动时暂不覆盖顶部中心灯，让 11x11 字模完整显示。 */
    if (showing_name) {
        return;
    }
    if (m->deny_t > 0.0f) {
        set_led_color(TOP_LED_IDX, UI_RED, deny_br);
    } else if (m->nav.ignore_until_neutral || m->nav.locked || m->block_t > 0.0f) {
        set_led_color(TOP_LED_IDX, UI_WHITE, 255);
    } else if (m->nav.hold_active) {
        float ph = clampf(m->nav.hold_t / MENU_CONFIRM_HOLD_S, 0.0f, 1.0f);
        float pulse = 0.5f + 0.5f * sinf(m->anim_t * UI_TWO_PI * 4.0f);
        set_led_color(TOP_LED_IDX, UI_GREEN, (uint8_t)(145.0f + 60.0f * ph + 35.0f * pulse));
    } else if (m->nav.confirm_latched) {
        /* 刚确认过、还保持前推：不再显示满绿，提示需回摆一点才能再次确认 */
        set_led_color(TOP_LED_IDX, UI_WHITE, 150);
    } else {
        float k = clampf(m->nav.y / MENU_CONFIRM_Y_THRESHOLD, 0.0f, 1.0f);
        uint8_t tr = (uint8_t)((float)UI_WHITE.r * (1.0f - k));
        uint8_t tb = tr;
        uint8_t tg = (uint8_t)((float)UI_WHITE.g + (float)(UI_GREEN.g - UI_WHITE.g) * k);
        ws2812_set_capped(TOP_LED_IDX, tr, tg, tb, 255);
    }
}