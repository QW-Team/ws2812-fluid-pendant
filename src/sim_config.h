#pragma once

/* ====================================================================
 * 流体吊坠 V2 纯参数配置（不依赖 ESP-IDF，主机端单元测试也可直接包含）
 * 数值对齐 PC 模拟器 esp32-flip/tools/fluid_sim_esp32.py 与移植计划
 * ==================================================================== */

/* ---------------- WS2812 亮度上限 ---------------- */
#define WS2812_CAP_MONO         229
#define WS2812_CAP_WHITE        63
#define WS2812_CAP_DUAL         153  /* 双通道颜色按最大通道等比缩放到该上限，保持色相 */
#define WS2812_CAP_TOTAL_MIX    191

/* ---------------- 流体仿真参数 ---------------- */
#define SIM_NUM_PARTICLES       50
#define SIM_MAX_PARTICLES       300
#define SIM_PARTICLE_RADIUS     0.022f
#define SIM_SPACING             0.045f
#define SIM_CELL_NUM_X          13
#define SIM_CELL_NUM_Y          13
#define SIM_CELL_COUNT          (SIM_CELL_NUM_X * SIM_CELL_NUM_Y)
#define SIM_DT                  0.014f
#define SIM_MAX_STEPS_PER_LOOP  2       /* 默认每帧最多补 2 步（正常 100Hz 下只需 1~2 步），低 FPS 档位自动放宽，主循环另设上限 20 步防雪崩 */
#define SIM_BOUNCINESS          (-0.50f)
#define SIM_OVER_RELAXATION     1.9f
/* 人为压缩修正项（原 PC 版=1.0）：只保留速度散度投影，关闭该项。
 * 原因：密堆积/池边单元的 density-rest_density 长期为正，会每步向流体注入
 * 虚假扩散力，形成停不下来的微抖与越界闪烁；关闭后流体仍由重力+散度压力正常
 * 流动/飞溅/旋转，同时静止态自然收敛。 */
#define SIM_STIFFNESS           0.0f
#define SIM_PUSH_ITER           3
#define SIM_GRID_ITER           14
#define SIM_WALL_FRICTION       0.85f   /* 高速撞墙时切向速度保留系数 */
#define SIM_WALL_SLIDE_FRICTION  0.92f  /* 贴墙低速滑动时切向速度保留系数（避免粒子黏在壁上） */
#define SIM_FLIP_RATIO          0.9f

/* 平放旋转参数（陀螺仪 Z 轴角速度输入）
 * 灵敏度：把日常手转的角速度放大到流体可明显起转的量级；
 * 惯性：流体角速度作为独立状态，停手后按 COAST_TAU 缓慢衰减，并在此期间跳过静止阻尼，
 *       让粒子能持续旋转几秒而不是停手即被低速阻尼瞬间刹停。 */
#define ROTATION_INPUT_DEADZONE 0.05f   /* rad/s，过滤平放静止时的陀螺仪漂移 */
#define ROTATION_SENSITIVITY    1.8f    /* 陀螺仪 Z 轴输入放大倍率（2.0→1.8：旋转灵敏度略微降低） */
#define ROTATION_MAX_OMEGA      10.0f   /* rad/s，约 95 RPM，最终驱动上限 */
#define ROTATION_SPIN_UP_TAU_S  0.08f   /* 起转时间常数，越小越灵敏跟手 */
#define ROTATION_COAST_TAU_S    2.4f    /* 停手后角速度惯性衰减时间常数（秒） */
#define ROTATION_MIN_DRIVE      0.02f   /* 低于此角速度视为停止，恢复静止阻尼 */
#define ROTATION_VISCOSITY      2.6f    /* 流体向共转速度靠拢的粘性耦合强度（1/s） */
#define ROTATION_WALL_DRAG      0.20f   /* 旋转时壁面切向拖曳比例 */
#define ROTATION_CENTRIFUGAL_GAIN 0.50f /* 离心力 ω²r 的额外增益：旋转更易起转后，向外甩的离心力单独减半避免过冲 */

/* 重力（与 PC 模拟器一致：9.8 格/s²，scale=1.0） */
#define SIM_GRAVITY_MAG         9.8f
#define SIM_GRAVITY_SCALE       1.0f

/* 任意方向甩动惯性（线性加速度）：与重力同量纲叠加到流体 */
#define SIM_SLOSH_GAIN          1.8f    /* 线性惯性力增益（放大甩动响应，静止时 lin≈0 无影响） */
#define SIM_SLOSH_SMOOTH_TAU_S  0.025f  /* 甩动加速度低通时间常数，越小越跟手 */
#define SIM_SLOSH_DEADZONE_G    0.02f   /* 死区：过滤静止传感器噪声（g） */
#define SIM_SLOSH_MAX_G         3.0f    /* 限幅：防止暴力甩动把粒子速度打飞（g） */

/* ---------------- 静止稳定性（持续仿真，不冻结；抑制池边微抖/闪烁） ---------------- */
#define SIM_WALL_BOUNCE_MIN     0.35f   /* 撞墙法向速度低于此值不再反弹，直接贴合墙面（格/s） */
#define SIM_REST_SPEED          0.30f   /* 低于此速度视为低速接触，施加接触阻尼（格/s；旋转惯性期间跳过） */
#define SIM_REST_DAMP           0.75f   /* 低速接触每步速度衰减系数 */

/* 仿真 -> 显示 11x11 偏移与 LED 单元确认帧数（1:1 映射，不膨胀、无拖尾） */
#define SIM_DISPLAY_OFFSET_X    1
#define SIM_DISPLAY_OFFSET_Y    1
#define DISPLAY_COLS            11
#define DISPLAY_ROWS            11
#ifndef LED_DEBOUNCE_FRAMES
#define LED_DEBOUNCE_FRAMES     3u      /* 单元亮/灭需连续 3 帧一致才更新，过滤边界亚像素临界抖动 */
#endif

/* ---------------- 流体显示样式（敲三下循环切换，1→2→3） ---------------- */
#define FLUID_STYLE_DEFAULT       1u
#define FLUID_STYLE_PRESSURE      2u
#define FLUID_STYLE_FOAM          3u
#define FLUID_STYLE_MIN           FLUID_STYLE_DEFAULT
#define FLUID_STYLE_MAX           FLUID_STYLE_FOAM
#define FLUID_TAP_HUE_STEP       32u     /* 敲两下换颜色：每次色相前进 32（整圈 8 个明显不同的颜色） */

/* 样式 2「压力大的地方变亮」：用 13x13 双线性密度近似局部压力（不启用 SIM_STIFFNESS，
 * 只在渲染层做一次轻量密度统计，不改变仿真手感）。D0 约等于单颗粒子密度，D1 为明显挤压/贴壁密度。 */
#define FLUID_PRESSURE_D0         0.82f
#define FLUID_PRESSURE_D1         1.45f
#define FLUID_PRESSURE_MIN_BR     0.55f  /* 普通区域最低相对亮度，挤压区升到 1.0 */
#define FLUID_PRESSURE_ALPHA      0.14f  /* 每帧亮度平滑系数，压住交界处跳变 */

/* 样式 3「白色浪花」：粒子速度越快越容易泛白；每颗粒子按编号错开阈值，形成随波移动的白色泡沫。
 * 速度量化：q = speed / FLUID_FOAM_SPEED_FULL * 255（格/s）。静止 q=0 不出现白点。 */
#define FLUID_FOAM_SPEED_FULL     0.80f
#define FLUID_FOAM_THR_MIN_Q      40     /* 约 0.125 格/s 起白 */
#define FLUID_FOAM_THR_SPAN_Q     165    /* 各粒子阈值错开 0.125~0.64 格/s */
#define FLUID_FOAM_PRESSURE_BOOST_Q 28   /* 挤压/浪峰额外加成，约 0.09 格/s */
#define FLUID_FOAM_RAMP_Q         58     /* 过阈后约 0.18 格/s 渐显到纯白 */
#define FLUID_FOAM_ALPHA          0.28f  /* 泡沫亮白平滑系数 */
#define FLUID_FOAM_WHITE_THRESH   0.72f  /* 泡沫强度达到该比例后输出纯白 */

/* 样式 3/2 每帧密度统计的标定用固定粒子数占比无关：单颗粒子密度≈1，挤压区上升到 1.4+ */

/* 圆形刚体边界：实际显示圆盘由 11x11 圆盘点阵（led_map 97 灯）决定，
 * 对应 13x13 网格中心 cell 1..11 内 (dx^2+dy^2)<=29 的 97 格。
 * 仿真内壁比显示圆盘略大一圈：可通行域扩到 R2=35，多出 12 个显示区四角的
 * 隐藏缓冲格（它们没有 LED，不会显示），让粒子在显示边缘也有足够活动空间，
 * 避免边缘粒子贴着旧内壁来回抖动时随机空缺。
 * 半径 5.45 格：大于最外圈显示灯中心半径（sqrt(29)≈5.385 格），又仍小于
 * 5.5 格，粒子不会越过 cell 1..11 的外沿进入 13x13 网格的边界固体格。 */
#define SIM_CIRCLE_IDX_CX       (SIM_CELL_NUM_X / 2)
#define SIM_CIRCLE_IDX_CY       (SIM_CELL_NUM_Y / 2)
#define SIM_CIRCLE_CELL_R2      35
#define SIM_CIRCLE_CENTER_X     (0.5f * (float)SIM_CELL_NUM_X * SIM_SPACING)
#define SIM_CIRCLE_CENTER_Y     (0.5f * (float)SIM_CELL_NUM_Y * SIM_SPACING)
#define SIM_CIRCLE_RADIUS       (5.45f * SIM_SPACING)

/* ---------------- 姿态融合（Mahony 互补滤波） ---------------- */
#define ATT_KP                  1.0f
#define ATT_KI                  0.01f
#define ATT_ACCEL_CONF_LOW      0.08f   /* |‖a‖-1g| 超过此值开始降低加速度计权重 */
#define ATT_ACCEL_CONF_HIGH     0.22f   /* 超过此值完全信任陀螺仪 */

/* ---------------- 校准流程（6 面：平放 + 上/下 + 中间平放 + 左/右） ---------------- */
#define CALIB_NVS_NAMESPACE     "flip_calib"
#define CALIB_NVS_KEY           "calib_v1"
#define CALIB_NUM_FACES         6
#define CALIB_START_COLOR_S     1.0f
#define CALIB_COUNTDOWN_S       3.0f
#define CALIB_SAMPLE_S          2.0f
#define CALIB_HINT_S            1.0f
#define CALIB_OK_S              2.5f
#define CALIB_FAIL_S            1.5f
#define CALIB_HINT_BLINK_HZ     5.0f
#define CALIB_SAMPLE_BREATH_HZ  1.5f
#define CALIB_STABLE_HOLD_S     0.5f    /* 连续稳定这么久才允许开始采样 */
#define CALIB_ACCEL_NORM_TOL    0.08f   /* 等待/采样前：|‖a‖-1g| 瞬时容差 */
#define CALIB_GYRO_MAX_RPS      0.20f   /* 等待/采样前：瞬时角速度上限 (rad/s) */
#define CALIB_SAMPLE_ACCEL_TOL  0.10f   /* 采样中：允许的瞬时 |‖a‖-1g| */
#define CALIB_SAMPLE_GYRO_MAX   0.30f   /* 采样中：允许的瞬时角速度 (rad/s) */
#define CALIB_STD_MAX           0.08f   /* 采样中/结束时单轴标准差上限（g），超过则放弃本次采样 */
#define CALIB_MIN_SAMPLES       60u     /* 每面最少有效样本数（约 0.6s@100Hz） */
#define CALIB_NORM_MIN          0.90f   /* 单面均值模长允许范围 */
#define CALIB_NORM_MAX          1.10f
#define CALIB_FACE_DOT_TOL      0.50f   /* 相邻面方向关系校验容忍度（约 ±25° 手持倾斜） */
#define CALIB_RESIDUAL_MAX      0.08f   /* 拟合后残差 RMS 上限 */

/* ---------------- 主菜单手势 / 甩动检测 ---------------- */
/* 任意方向强甩判定（力度加权，不按摇摆幅度/持续时间硬计时）：
 *   1) 陀螺仪跟踪重力方向 + 加速度计慢速校正，得到真正的线性加速度 a - grav；
 *      转动/翻转/倾斜只改变重力方向，不会被当成摇晃力度。
 *   2) 把线性加速度模长按当前阈值归一化为力度权重 w（1.0=刚到阈值，越用力越大，上限 3.0），
 *      累计 score += w*dt：力度越大越快达到触发分，避免只是“慢慢晃够久”就退出。
 *   3) 默认阈值由 1.8g 提高到 2.2g；设置里的“摇晃灵敏度 0..10”实时映射为力度阈值：
 *      0=3.2g 很用力，5=2.2g 默认，10=1.2g 较轻。
 *   4) 还需持续跨度 >=0.24s、相邻有效力度间隔 <=0.15s，挡掉单次碰撞/敲击/翻转。 */
#define SHAKE_FORCE_HARD_G      3.20f   /* 灵敏度 0：所需线性加速度力度阈值(g) */
#define SHAKE_FORCE_DEFAULT_G   2.20f   /* 灵敏度 5（默认）：比原 1.80g 更有力才触发 */
#define SHAKE_FORCE_LIGHT_G     1.20f   /* 灵敏度 10：最轻力度阈值(g) */
#define SHAKE_FORCE_SCORE_TRIGGER 0.55f /* 力度权重累计达到该值触发（归一化·秒） */
#define SHAKE_FORCE_WEIGHT_MAX  3.00f   /* 单样本力度权重上限，避免一次超强碰撞直接触发 */
#define SHAKE_MIN_ACTIVE_S      0.24f   /* 有效跨度下限，挡单次撞击/敲击 */
#define SHAKE_GRAV_TAU_S        1.00f   /* 加速度计校正重力方向的时间常数（秒） */
#define SHAKE_GRAV_CONF_LOW_G   0.10f   /* |‖a‖-1g| 低于此值完全信任加速度计方向 */
#define SHAKE_GRAV_CONF_HIGH_G  0.35f   /* 高于此值不修正重力，避免把甩动力度吃进重力估计 */
#define SHAKE_GAP_S             0.15f   /* 强甩过零/换向时允许的最长静默间隙（秒） */
#define SHAKE_SCORE_DECAY_S     0.25f   /* 非命中期间每秒衰减的力度分 */
#define SHAKE_COOLDOWN_S        1.00f   /* 触发后冷却，防止余振重复触发 */

#define MENU_FLAT_Z_MIN         -0.35f  /* 持握姿态允许范围：直立(z≈0)~平放(z≈1)均可响应，屏幕朝下(z<-0.35)不响应 */
#define MENU_BASE_SETTLE_S      0.15f   /* 进入菜单/基准失效后，姿态连续稳定这么久才锁定中性俯仰基准，避免锁到摇晃/过渡中的瞬时姿态 */
#define MENU_POSTURE_REBASE_RAD 1.35f   /* 等待回中期间持握姿态正向变化超过≈77°并稳定：视为换成新持握姿态，直接重设基准 */
#define MENU_CONFIRM_RELEASE_RAD 0.30f  /* 确认保持姿态后至少回摆≈17°才算松开确认，之后稳定到任意新姿态即可重设中性 */
#define MENU_SMOOTH_TAU_S       0.06f   /* 倾角平滑时间常数 */
#define MENU_SWIPE_X_THRESHOLD  0.55f   /* 左右倾斜触发滑动 (≈33°)，也是数值页圆弧到达左右端点的位置 */
#define MENU_SWIPE_X_RELEASE    0.28f   /* 回中释放阈值（滞回） */
#define MENU_SWIPE_X_FAST       0.88f   /* 数值页连发达到最高速度的倾斜分量 (≈62°) */
#define MENU_ADJ_REPEAT_SLOW_HZ 2.0f    /* 数值页刚到端点/轻靠端点时的步进速度（2 步/秒） */
#define MENU_ADJ_REPEAT_FAST_HZ 12.0f   /* 数值页倾斜到 MENU_SWIPE_X_FAST 时的步进速度（12 步/秒） */
#define MENU_LIST_REPEAT_DELAY_S 0.30f  /* 列表页触发一次后继续保持在端点，等待该时间开始连续滚动 */
#define MENU_LIST_REPEAT_SLOW_HZ 2.0f   /* 列表页轻靠端点时的连续滚动速度（2 项/秒） */
#define MENU_LIST_REPEAT_FAST_HZ 5.0f   /* 列表页倾斜到 MENU_SWIPE_X_FAST 时的连续滚动速度（5 项/秒） */
#define MENU_CONFIRM_Y_THRESHOLD 0.8660254f /* 相对当前持握中性姿态前倾触发保持计时 (sin60°≈0.866，直立或平拿都适用) */
#define MENU_CONFIRM_Y_HOLD_MIN 0.20f   /* 保持阶段允许的轻微回弹下限 */
#define MENU_CONFIRM_Y_RELEASE  0.10f   /* 进入模式/确认后等待回中：前推分量回落到此值以下才算回中 */
#define MENU_CONFIRM_REARM_Y    0.78f   /* 确认后重新解锁下一次确认：回摆到约51°以下即可再次前推，不必拉回接近中性 */
#define MENU_PITCH_REBASE_RAD   1.05f   /* 相对中性俯仰负向变化超过≈60°：视为倒置换持握方向并重设基准；正向不重设，保持前推进度 */
#define MENU_PITCH_PUSH_EPS_RAD 0.04f   /* 姿态累计变化超过≈2.3°即认为仍在移动/前推，重置静止计时、不吃掉角度 */
#define MENU_PITCH_RECENTER_DELAY_S 0.90f /* 前推停止满该时间才缓慢跟随正向持握角（长于0.65s确认保持，避免吃掉前推确认） */
#define MENU_PITCH_BASE_TAU_S   0.80f   /* 静止持握角度缓慢跟随时间常数 */
#define MENU_CONFIRM_X_BLOCK    0.34f   /* 左右倾斜超过此值时不开始前推确认（先回正） */
#define MENU_CONFIRM_X_CANCEL   0.50f   /* 保持确认途中左右偏太多则取消本次保持 */
#define MENU_CONFIRM_HOLD_S     0.65f   /* 前推到60°阈值后需保持 0.65s 才确认进入（确认后立即执行/播放过渡） */
#define MENU_DENY_FLASH_S       0.35f   /* 条件不满足无法确认时顶部圆点红色提示时间 */
#define MENU_INPUT_BLOCK_S      0.35f   /* 进入菜单后的输入屏蔽时间 */
#define MENU_ANIM_PAGE_S        0.90f   /* 进入/退出子页与进入模式的粒子扩散+铺满+缩回动画总时长 */
#define MENU_ANIM_ITEM_S        0.20f   /* 同页左右切换项目的滑动动画时长 */
#define MENU_VALUE_PULSE_S      0.12f   /* 数值页步进后的高亮脉冲时长（≤连发间隔，避免糊） */
#define MENU_NAME_SCROLL_SPEED_PX_S 15.0f /* 双击菜单项后中文名横向滚动速度（像素/秒） */
#define MENU_NAME_START_INSET   3       /* 起始时首字先露出左侧几列（格），双击后立刻有视觉反馈 */

/* ---------------- 倒计时（从上到下逐颗熄灭 + 当前颗黄灯呼吸 + 单颗闪红爆炸 + 结束快闪红灯） ---------------- */
#define CD_ACTIVE_BREATH_HZ     1.60f   /* 正在熄灭的那颗黄灯呼吸闪烁频率 */
#define CD_ACTIVE_BR_MIN        100.0f  /* 当前黄灯呼吸最低亮度（0..255） */
#define CD_EXPLODE_RISE_S       0.045f  /* 熄灭瞬间红色爆炸：渐亮过渡（不能突亮） */
#define CD_EXPLODE_FALL_S       0.200f  /* 爆炸峰值后衰减时间；结束后该颗保持全黑 */
#define CD_EXPLODE_DUR_S        (CD_EXPLODE_RISE_S + CD_EXPLODE_FALL_S)
#define CD_FINISH_DARK_S        0.35f   /* 最后一颗熄灭后保持全黑的短暂停顿（含最后颗爆炸时间） */
#define CD_FINISH_BLINK_HZ      2.00f   /* 全灭后全盘红色告警渐变呼吸频率（提醒用力摇晃退出） */
#define CD_FINISH_BLINK_BR_MIN  0.0f    /* 渐变最低亮度（0=由暗平滑渐亮，无硬切） */
#define CD_FINISH_BLINK_BR_MAX  235.0f  /* 渐变最高亮度 */

/* ---------------- 秒表模式（中间 1~60 数字 + 分钟点 + 手势） ---------------- */
#define SW_SMOOTH_TAU_S         0.07f   /* 秒表手势平滑时间常数（略加大，抑制手抖/轻碰误触） */
#define SW_TILT_THRESHOLD       0.70f   /* 左右倾斜触发：左=归零，右=开始/暂停 (≈44°，原 0.50≈30° 偏敏感易误触) */
#define SW_TILT_RELEASE         0.38f   /* 回中释放阈值（≈22°，需明显回正后才解锁下一次触发） */
#define SW_MAX_MINUTE_DOTS      62      /* 每圈 62 颗分钟点；超过后从最下左侧重新叠加下一圈颜色 */
#define SW_ARC_NEUTRAL          0.12f   /* 左右圆弧死区：水平附近只显示中上圆点，不向左/右偏 */
#define SW_BAR_HIDE_S           5.0f    /* 5 秒无交互自动隐藏交互条并禁用手势 */
#define SW_WAKE_SHAKE_G         0.55f   /* 隐藏时轻摇唤醒的线性加速度阈值（g，远低于强甩退出默认 2.2g） */
#define SW_WAKE_MIN_HITS        2u      /* 轻摇唤醒需要的连续命中样本数（100Hz 下约 20ms） */
#define SW_WAKE_GAP_S           0.25f   /* 两次轻摇命中允许的最大间隔 */
#define SW_WAKE_REARM_X         0.28f   /* 唤醒后回中门槛：低于它才重新允许左右手势 */
#define SW_ACTIVITY_X           0.12f   /* 超过该倾斜量重置 5 秒隐藏计时 */
#define SW_ACTIVITY_Y           0.10f

/* ---------------- 敲击手势检测（加速度脉冲序列：双击/三击/五击等） ----------------
 * 检测链路：IMU 采样任务以 400/416Hz ODR、2ms 轮询（约 500Hz）读取，检测器逐样本处理。
 * 单个“敲击”定义：扣除慢速重力后的线性加速度出现短促尖峰——
 *   起始 ≥ TAP_ONSET_G，峰值 ≥ TAP_MIN_PEAK_G，脉冲宽度 ≤ TAP_MAX_WIDTH_S，
 *   起始沿跃变（jerk）≥ TAP_MIN_JERK_GPS，回落到 TAP_END_G 以下后结算。
 * 同一敲击的机械余震/回弹若落在 TAP_MIN_INTERVAL_S 内直接忽略；
 * 连续敲击间隔 ≤ TAP_SEQ_GAP_S 才计入同一串，超时后输出最终连击数。
 * 持续晃动/快速翻转表现为超宽脉冲（> TAP_MAX_WIDTH_S），按 REJECT(WIDTH) 丢弃并取消未完成序列，
 * 不会拆成多次敲击。 */
#define TAP_GRAV_TAU_S          0.80f   /* 慢速重力/零偏低通时间常数（秒） */
#define TAP_WARMUP_S            0.30f   /* 启动后忽略检测的稳定时间（秒） */
#define TAP_ONSET_G             0.90f   /* 线性加速度上升沿触发阈值 (g) */
#define TAP_END_G               0.40f   /* 脉冲结束（回落）阈值 (g) */
#define TAP_MIN_PEAK_G          1.10f   /* 单次敲击最低峰值 (g)：实测软弹 1.23g 曾被 1.30g 误拒，下调留余量 */
#define TAP_MIN_JERK_GPS        120.0f  /* 起始跃变最低加速度变化率 (g/s)，滤掉缓慢抬手/翻身 */
#define TAP_MAX_WIDTH_S         0.100f  /* 单次敲击最大脉冲宽度（秒）：实测敲击 2~80ms（80ms 贴边），晃动/翻转≥198ms，取 100ms 留余量 */
#define TAP_MIN_QUIET_S         0.040f  /* 敲击前需要持续安静（线性加速度<结束阈值）的最短时间，过滤连续振荡 */
#define TAP_MIN_INTERVAL_S      0.100f  /* 两次有效敲击最小间隔（秒），抑制同一次敲击的回弹余震 */
#define TAP_SEQ_GAP_S           0.450f  /* 连击序列结束静默时间（秒） */
#define TAP_MAX_COUNT           9       /* 单串最多统计次数 */
#define IMU_TAP_POLL_MS         2u      /* IMU 采样任务轮询周期（500Hz；IMU ODR 400/416Hz） */

/* ---------------- 静止自动关机 / 低功耗摇晃开机 ---------------- */
/* 自动关机“静止”判据：加速度模长接近 1g 且角速度接近 0；任一超过即视为仍在动，
 * 重新开始计时。倒计时运行/结束告警期间不自动关机。 */
#define AUTO_OFF_STILL_ACCEL_DEV_G  0.08f  /* |‖a‖-1g| 小于此值才算静止 */
#define AUTO_OFF_STILL_GYRO_RPS     0.12f  /* 角速度模长小于此值才算静止 (rad/s) */
#define WAKE_IRQ_SETTLE_TRIES       20u    /* 关机前等待 INT1 回到低电平的最大重试次数 */
#define WAKE_IRQ_SETTLE_MS          30     /* 每次清除中断后等待的毫秒数 */

/* ---------------- 主循环 ---------------- */
/* 主循环节拍由设置里的 FPS 档位动态控制（默认 100Hz，可选 5/24/30..185 / 无限制） */