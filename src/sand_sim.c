#include "sand_sim.h"
#include <math.h>
#include <string.h>

static inline int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline void clamp_to_circle(float *x, float *y)
{
    const float cx = SIM_CIRCLE_CENTER_X;
    const float cy = SIM_CIRCLE_CENTER_Y;
    const float r = SIM_CIRCLE_RADIUS;
    const float r2 = r * r;
    float rx = *x - cx;
    float ry = *y - cy;
    float d2 = rx * rx + ry * ry;
    if (d2 > r2 && d2 > 0.0f) {
        float sc = r / sqrtf(d2);
        *x = cx + rx * sc;
        *y = cy + ry * sc;
    }
}

static void setup_solid_mask(fluid_sim_t *s)
{
    for (int x = 0; x < SIM_CELL_NUM_X; x++) {
        for (int y = 0; y < SIM_CELL_NUM_Y; y++) {
            int dx = x - SIM_CIRCLE_IDX_CX;
            int dy = y - SIM_CIRCLE_IDX_CY;
            int solid = (dx * dx + dy * dy <= SIM_CIRCLE_CELL_R2) ? 1 : 0;
            s->solid_mask[SIM_IDX(x, y)] = (uint8_t)solid;
        }
    }
}

static void init_particles(fluid_sim_t *s)
{
    /* 六角晶格铺满整个圆形域，再按粒子数量等距抽样；
     * 原版按列顺序取前 N 个会把少量粒子全堆在左侧，静止冻结后左边成一条、右边全空。
     * 等距抽样保证任意粒子数（尤其默认 30~50）都均匀铺在整个圆盘内。 */
    const float h = SIM_SPACING;
    const float r = SIM_PARTICLE_RADIUS;
    const float cx = SIM_CIRCLE_CENTER_X;
    const float cy = SIM_CIRCLE_CENTER_Y;
    const float cr = SIM_CIRCLE_RADIUS;
    const float cr2 = cr * cr;
    const float dx = 2.0f * r;
    const float dy = 0.86602540378f * dx;
    const float max_x0 = (SIM_CELL_NUM_X - 1) * h - r;
    const float max_y0 = (SIM_CELL_NUM_Y - 1) * h - r;
    int total = 0;
    for (int i = 0; i < SIM_CELL_NUM_X; i++) {
        for (int j = 0; j < SIM_CELL_NUM_Y; j++) {
            float px = h + r + dx * (float)i + ((j % 2 == 0) ? 0.0f : r);
            float py = h + r + dy * (float)j;
            if (px > max_x0 || py > max_y0) continue;
            float ex = px - cx;
            float ey = py - cy;
            if (ex * ex + ey * ey > cr2) continue;
            total++;
        }
    }
    int p_num = 0;
    int acc = 0;
    for (int i = 0; i < SIM_CELL_NUM_X && p_num < s->num_particles; i++) {
        for (int j = 0; j < SIM_CELL_NUM_Y && p_num < s->num_particles; j++) {
            float px = h + r + dx * (float)i + ((j % 2 == 0) ? 0.0f : r);
            float py = h + r + dy * (float)j;
            if (px > max_x0 || py > max_y0) continue;
            float ex = px - cx;
            float ey = py - cy;
            if (ex * ex + ey * ey > cr2) continue;
            acc += s->num_particles;
            if (acc >= total) {
                acc -= total;
                s->pos[2 * p_num] = px;
                s->pos[2 * p_num + 1] = py;
                p_num++;
            }
        }
    }
    /* 粒子数超过晶格容量时，剩余粒子放在圆内中心附近由分离迭代推开 */
    while (p_num < s->num_particles) {
        s->pos[2 * p_num] = cx - cr * 0.5f;
        s->pos[2 * p_num + 1] = cy;
        p_num++;
    }
    for (int i = 0; i < s->num_particles * 2; i++) {
        s->vel[i] = 0.0f;
    }
    s->rest_density = 0.0f;
}

void fluid_sim_init(fluid_sim_t *s)
{
    memset(s, 0, sizeof(*s));
    s->num_particles = SIM_NUM_PARTICLES;
    s->inv_spacing = 1.0f / SIM_SPACING;
    for (int k = 1; k <= 4; k++) {
        s->neg_over_inv_solid[k] = -SIM_OVER_RELAXATION / (float)k;
    }
    for (int i = 0; i < SIM_CELL_COUNT; i++) {
        s->cell_type[i] = SIM_AIR_CELL;
    }
    setup_solid_mask(s);
    init_particles(s);
}

void fluid_sim_reset(fluid_sim_t *s)
{
    memset(s->u_vel, 0, sizeof(s->u_vel));
    memset(s->v_vel, 0, sizeof(s->v_vel));
    memset(s->u_prev, 0, sizeof(s->u_prev));
    memset(s->v_prev, 0, sizeof(s->v_prev));
    memset(s->u_weight, 0, sizeof(s->u_weight));
    memset(s->v_weight, 0, sizeof(s->v_weight));
    memset(s->density, 0, sizeof(s->density));
    s->fluid_count = 0;
    s->rot_omega = 0.0f;
    for (int i = 0; i < SIM_CELL_COUNT; i++) {
        s->cell_type[i] = SIM_AIR_CELL;
    }
    init_particles(s);
}

void fluid_sim_set_particles(fluid_sim_t *s, int num_particles)
{
    if (num_particles < 1) num_particles = 1;
    if (num_particles > SIM_MAX_PARTICLES) num_particles = SIM_MAX_PARTICLES;
    s->num_particles = num_particles;
    fluid_sim_reset(s);
}

/* ---------- ParticleIntegrate ---------- */
static void particle_integrate(fluid_sim_t *s, float ax, float ay, float spin_omega)
{
    const float dt = SIM_DT;
    const float wall_friction = SIM_WALL_FRICTION;
    const float wall_slide_friction = SIM_WALL_SLIDE_FRICTION;
    const float cx_grid = SIM_CIRCLE_CENTER_X;
    const float cy_grid = SIM_CIRCLE_CENTER_Y;
    const float circ_r = SIM_CIRCLE_RADIUS;
    const float circ_r2 = circ_r * circ_r;
    /* 灵敏度放大后 spin_omega 可达原始手转角速度的 2 倍，ω² 会把离心力放大 4 倍；
     * 这里额外乘离心增益，把向外甩的力度单独收一半，旋转跟手/惯性保持不变。 */
    const float omega2 = spin_omega * spin_omega * ROTATION_CENTRIFUGAL_GAIN;
    const bool has_rotation = fabsf(spin_omega) > 1e-4f;
    /* 时间常数形式的一阶耦合：与帧率无关，比直接乘 dt 更稳定 */
    const float visc = 1.0f - expf(-ROTATION_VISCOSITY * dt);
    const float drag = ROTATION_WALL_DRAG;

    for (int i = 0; i < s->num_particles; i++) {
        float *px = &s->pos[2 * i];
        float *py = &s->pos[2 * i + 1];
        float *vx = &s->vel[2 * i];
        float *vy = &s->vel[2 * i + 1];

        /* 重力加速度 */
        *vx += ax * dt;
        *vy += ay * dt;

        /* 旋转力：离心力 + 粘性耦合（拖曳向设备共转速度 v_rot = ω×r） */
        if (has_rotation) {
            float rx = *px - cx_grid;
            float ry = *py - cy_grid;
            *vx += omega2 * rx * dt;
            *vy += omega2 * ry * dt;
            float v_rot_x = -spin_omega * ry;
            float v_rot_y =  spin_omega * rx;
            *vx += (v_rot_x - *vx) * visc;
            *vy += (v_rot_y - *vy) * visc;
        }

        /* 静止微抖阻尼：只在没有旋转驱动/惯性滑行时施加，否则会把低速旋转和惯性一起刹停 */
        if (!has_rotation) {
            float sp2 = (*vx) * (*vx) + (*vy) * (*vy);
            if (sp2 < SIM_REST_SPEED * SIM_REST_SPEED) {
                *vx *= SIM_REST_DAMP;
                *vy *= SIM_REST_DAMP;
            }
        }

        /* 位置积分 */
        float x = *px + *vx * dt;
        float y = *py + *vy * dt;

        /* 圆形边界碰撞 + 壁面旋转拖曳：
         * 高速撞击保留 0.5 弹性并施加撞墙摩擦；低速贴墙/沿壁滑动时法向不反弹，
         * 切向只做很轻的滑动摩擦，避免慢速流动时粒子像被壁面粘住。 */
        float rx = x - cx_grid;
        float ry = y - cy_grid;
        float r2 = rx * rx + ry * ry;
        if (r2 > circ_r2 && r2 > 0.0f) {
            float r = sqrtf(r2);
            float nx = rx / r;
            float ny = ry / r;
            x = cx_grid + nx * circ_r;
            y = cy_grid + ny * circ_r;

            float vn = (*vx) * nx + (*vy) * ny;
            bool impact = false;
            if (vn > 0.0f) {
                if (vn > SIM_WALL_BOUNCE_MIN) {
                    vn *= SIM_BOUNCINESS;
                    impact = true;
                } else {
                    vn = 0.0f;
                }
            }
            float tx = -ny;
            float ty = nx;
            float vt = (*vx) * tx + (*vy) * ty;
            vt *= impact ? wall_friction : wall_slide_friction;
            if (has_rotation) {
                vt = vt * (1.0f - drag) + (spin_omega * circ_r) * drag;
            }
            *vx = vn * nx + vt * tx;
            *vy = vn * ny + vt * ty;
        }
        *px = x;
        *py = y;
    }
}

/* ---------- PushParticlesApart ---------- */
static void push_particles_apart(fluid_sim_t *s, int n_iters)
{
    const int np = s->num_particles;
    const float h1 = s->inv_spacing;

    memset(s->cell_prefix, 0, sizeof(uint16_t) * (SIM_CELL_COUNT + 1));
    for (int i = 0; i < np; i++) {
        int xi = clampi((int)(s->pos[2 * i] * h1), 0, SIM_CELL_NUM_X - 1);
        int yi = clampi((int)(s->pos[2 * i + 1] * h1), 0, SIM_CELL_NUM_Y - 1);
        int cn = SIM_IDX(xi, yi);
        s->particle_cell[i] = (uint16_t)cn;
        s->cell_prefix[cn]++;
    }
    int prefix = 0;
    for (int i = 0; i < SIM_CELL_COUNT; i++) {
        prefix += s->cell_prefix[i];
        s->cell_prefix[i] = (uint16_t)prefix;
    }
    s->cell_prefix[SIM_CELL_COUNT] = (uint16_t)prefix;
    for (int i = 0; i < np; i++) {
        int cn = s->particle_cell[i];
        s->cell_prefix[cn]--;
        s->particle_pos_id[s->cell_prefix[cn]] = (uint16_t)i;
    }

    const float min_dist = 2.0f * SIM_PARTICLE_RADIUS;
    const float min_dist2 = min_dist * min_dist;

    for (int it = 0; it < n_iters; it++) {
        for (int i = 0; i < np; i++) {
            float px = s->pos[2 * i];
            float py = s->pos[2 * i + 1];
            int pxi = clampi((int)(px * h1), 0, SIM_CELL_NUM_X - 1);
            int pyi = clampi((int)(py * h1), 0, SIM_CELL_NUM_Y - 1);
            int x0 = pxi > 0 ? pxi - 1 : 0;
            int y0 = pyi > 0 ? pyi - 1 : 0;
            int x1 = pxi + 1 < SIM_CELL_NUM_X ? pxi + 1 : SIM_CELL_NUM_X - 1;
            int y1 = pyi + 1 < SIM_CELL_NUM_Y ? pyi + 1 : SIM_CELL_NUM_Y - 1;
            for (int xi = x0; xi <= x1; xi++) {
                for (int yi = y0; yi <= y1; yi++) {
                    int cn = SIM_IDX(xi, yi);
                    int first = s->cell_prefix[cn];
                    int last = s->cell_prefix[cn + 1];
                    for (int j = first; j < last; j++) {
                        int pid = s->particle_pos_id[j];
                        if (pid == i) {
                            continue;
                        }
                        float qx = s->pos[2 * pid];
                        float qy = s->pos[2 * pid + 1];
                        float dx = qx - px;
                        float dy = qy - py;
                        float d2 = dx * dx + dy * dy;
                        if (d2 > min_dist2 || d2 == 0.0f) {
                            continue;
                        }
                        float d = sqrtf(d2);
                        float sc = 0.5f * (min_dist - d) / d;
                        dx *= sc;
                        dy *= sc;
                        s->pos[2 * i]       -= dx;
                        s->pos[2 * i + 1]   -= dy;
                        s->pos[2 * pid]     += dx;
                        s->pos[2 * pid + 1] += dy;
                    }
                }
            }
        }
    }

    /* 圆形边界约束：只钳制位置到圆内 */
    for (int i = 0; i < np; i++) {
        clamp_to_circle(&s->pos[2 * i], &s->pos[2 * i + 1]);
    }
}

/* ---------- particles_to_grid ---------- */
static void particles_to_grid(fluid_sim_t *s)
{
    const int np = s->num_particles;
    const float h = SIM_SPACING;
    const float h1 = s->inv_spacing;
    const float h2 = 0.5f * h;

    for (int i = 0; i < SIM_CELL_COUNT; i++) {
        s->u_vel[i] = 0.0f;
        s->v_vel[i] = 0.0f;
        s->u_weight[i] = 0.0f;
        s->v_weight[i] = 0.0f;
        s->cell_type[i] = s->solid_mask[i] == 0 ? SIM_SOLID_CELL : SIM_AIR_CELL;
    }

    for (int i = 0; i < np; i++) {
        int xi = clampi((int)(s->pos[2 * i] * h1), 0, SIM_CELL_NUM_X - 1);
        int yi = clampi((int)(s->pos[2 * i + 1] * h1), 0, SIM_CELL_NUM_Y - 1);
        int ci = SIM_IDX(xi, yi);
        if (s->solid_mask[ci]) s->cell_type[ci] = SIM_FLUID_CELL;
    }

    for (int component = 0; component < 2; component++) {
        float off_x = (component == 0) ? 0.0f : h2;
        float off_y = (component == 0) ? h2 : 0.0f;
        float *f = (component == 0) ? s->u_vel : s->v_vel;
        float *w = (component == 0) ? s->u_weight : s->v_weight;

        for (int i = 0; i < np; i++) {
            float x = clampf(s->pos[2 * i], h, (SIM_CELL_NUM_X - 1) * h);
            float y = clampf(s->pos[2 * i + 1], h, (SIM_CELL_NUM_Y - 1) * h);
            int x0 = clampi((int)((x - off_x) * h1), 0, SIM_CELL_NUM_X - 2);
            int y0 = clampi((int)((y - off_y) * h1), 0, SIM_CELL_NUM_Y - 2);
            int x1 = x0 + 1;
            int y1 = y0 + 1;
            float tx = ((x - off_x) - x0 * h) * h1;
            float ty = ((y - off_y) - y0 * h) * h1;
            float sx = 1.0f - tx;
            float sy = 1.0f - ty;
            float w0 = sx * sy;
            float w1 = tx * sy;
            float w2 = tx * ty;
            float w3 = sx * ty;
            float pv = s->vel[2 * i + component];
            int nr0 = SIM_IDX(x0, y0);
            int nr1 = SIM_IDX(x1, y0);
            int nr2 = SIM_IDX(x1, y1);
            int nr3 = SIM_IDX(x0, y1);
            f[nr0] += pv * w0; w[nr0] += w0;
            f[nr1] += pv * w1; w[nr1] += w1;
            f[nr2] += pv * w2; w[nr2] += w2;
            f[nr3] += pv * w3; w[nr3] += w3;
        }
        for (int i = 0; i < SIM_CELL_COUNT; i++) {
            if (w[i] > 0.0f) {
                f[i] = f[i] / w[i];
            }
        }
        /* 固体边界处理：恢复 prev 速度 */
        for (int x = 0; x < SIM_CELL_NUM_X; x++) {
            for (int y = 0; y < SIM_CELL_NUM_Y; y++) {
                int idx = SIM_IDX(x, y);
                bool solid = s->cell_type[idx] == SIM_SOLID_CELL;
                if (component == 0) {
                    bool left_solid = (x > 0 && s->cell_type[SIM_IDX(x - 1, y)] == SIM_SOLID_CELL);
                    if (solid || left_solid) {
                        s->u_vel[idx] = s->u_prev[idx];
                    }
                } else {
                    bool bottom_solid = (y > 0 && s->cell_type[SIM_IDX(x, y - 1)] == SIM_SOLID_CELL);
                    if (solid || bottom_solid) {
                        s->v_vel[idx] = s->v_prev[idx];
                    }
                }
            }
        }
    }

    /* 收集流体单元（按 x 外层、y 内层扫描，与 Python 一致） */
    s->fluid_count = 0;
    for (int x = 1; x < SIM_CELL_NUM_X - 1; x++) {
        for (int y = 1; y < SIM_CELL_NUM_Y - 1; y++) {
            int idx = SIM_IDX(x, y);
            if (s->cell_type[idx] == SIM_FLUID_CELL) {
                s->fluid_cells[s->fluid_count++] = (int16_t)idx;
            }
        }
    }
}

/* ---------- density_update ---------- */
static void density_update(fluid_sim_t *s)
{
    const int np = s->num_particles;
    const float h = SIM_SPACING;
    const float h1 = s->inv_spacing;
    const float h2 = 0.5f * h;

    for (int i = 0; i < SIM_CELL_COUNT; i++) {
        s->density[i] = 0.0f;
    }
    for (int i = 0; i < np; i++) {
        float x = clampf(s->pos[2 * i], h, (SIM_CELL_NUM_X - 1) * h);
        float y = clampf(s->pos[2 * i + 1], h, (SIM_CELL_NUM_Y - 1) * h);
        int x0 = clampi((int)((x - h2) * h1), 0, SIM_CELL_NUM_X - 2);
        int y0 = clampi((int)((y - h2) * h1), 0, SIM_CELL_NUM_Y - 2);
        int x1 = x0 + 1;
        int y1 = y0 + 1;
        float tx = ((x - h2) - x0 * h) * h1;
        float ty = ((y - h2) - y0 * h) * h1;
        float sx = 1.0f - tx;
        float sy = 1.0f - ty;
        s->density[SIM_IDX(x0, y0)] += sx * sy;
        s->density[SIM_IDX(x1, y0)] += tx * sy;
        s->density[SIM_IDX(x1, y1)] += tx * ty;
        s->density[SIM_IDX(x0, y1)] += sx * ty;
    }

    /* 估计静止密度（仅当 rest_density == 0 时） */
    if (s->rest_density == 0.0f) {
        float sum = 0.0f;
        int num = 0;
        for (int i = 0; i < SIM_CELL_COUNT; i++) {
            if (s->cell_type[i] == SIM_FLUID_CELL) {
                sum += s->density[i];
                num++;
            }
        }
        if (num > 0) {
            s->rest_density = sum / (float)num;
        }
    }
}

/* ---------- compute_grid_forces ---------- */
static void compute_grid_forces(fluid_sim_t *s, int n_iters)
{
    memcpy(s->u_prev, s->u_vel, sizeof(s->u_vel));
    memcpy(s->v_prev, s->v_vel, sizeof(s->v_vel));

    for (int it = 0; it < n_iters; it++) {
        for (int k = 0; k < s->fluid_count; k++) {
            int center = s->fluid_cells[k];
            int left = center - SIM_CELL_NUM_Y;
            int right = center + SIM_CELL_NUM_Y;
            int bottom = center - 1;
            int top = center + 1;
            uint8_t sx0 = s->solid_mask[left];
            uint8_t sx1 = s->solid_mask[right];
            uint8_t sy0 = s->solid_mask[bottom];
            uint8_t sy1 = s->solid_mask[top];
            int sum_s = (int)sx0 + sx1 + sy0 + sy1;
            if (sum_s == 0) {
                continue;
            }
            float div = s->u_vel[right] - s->u_vel[center] +
                        s->v_vel[top] - s->v_vel[center];
            /* SIM_STIFFNESS=0 时压缩修正项不参与计算，编译器会折叠掉整个分支 */
            if (SIM_STIFFNESS != 0.0f && s->rest_density > 0.0f) {
                float compression = s->density[center] - s->rest_density;
                if (compression > 0.0f) {
                    div -= compression * SIM_STIFFNESS;
                }
            }
            float p = div * s->neg_over_inv_solid[sum_s];
            if (sx0 != 0) s->u_vel[center] -= p;
            if (sx1 != 0) s->u_vel[right]  += p;
            if (sy0 != 0) s->v_vel[center] -= p;
            if (sy1 != 0) s->v_vel[top]    += p;
        }
    }
}

/* ---------- grid_to_particles ---------- */
static inline bool cell_valid(const fluid_sim_t *s, int nr, int offset)
{
    return (s->cell_type[nr] != SIM_AIR_CELL) ||
           (nr - offset >= 0 && s->cell_type[nr - offset] != SIM_AIR_CELL);
}

static void grid_to_particles(fluid_sim_t *s)
{
    const float flip_ratio = SIM_FLIP_RATIO;
    const int np = s->num_particles;
    const float h = SIM_SPACING;
    const float h1 = s->inv_spacing;
    const float h2 = 0.5f * h;

    for (int component = 0; component < 2; component++) {
        float off_x = (component == 0) ? 0.0f : h2;
        float off_y = (component == 0) ? h2 : 0.0f;
        const float *f = (component == 0) ? s->u_vel : s->v_vel;
        const float *prev_f = (component == 0) ? s->u_prev : s->v_prev;
        const int offset = (component == 0) ? SIM_CELL_NUM_Y : 1;

        for (int i = 0; i < np; i++) {
            float x = clampf(s->pos[2 * i], h, (SIM_CELL_NUM_X - 1) * h);
            float y = clampf(s->pos[2 * i + 1], h, (SIM_CELL_NUM_Y - 1) * h);
            int x0 = clampi((int)((x - off_x) * h1), 0, SIM_CELL_NUM_X - 2);
            int y0 = clampi((int)((y - off_y) * h1), 0, SIM_CELL_NUM_Y - 2);
            int x1 = x0 + 1;
            int y1 = y0 + 1;
            float tx = ((x - off_x) - x0 * h) * h1;
            float ty = ((y - off_y) - y0 * h) * h1;
            float sx = 1.0f - tx;
            float sy = 1.0f - ty;
            float d0 = sx * sy;
            float d1 = tx * sy;
            float d2 = tx * ty;
            float d3 = sx * ty;
            int nr0 = SIM_IDX(x0, y0);
            int nr1 = SIM_IDX(x1, y0);
            int nr2 = SIM_IDX(x1, y1);
            int nr3 = SIM_IDX(x0, y1);

            float d = 0.0f, pic_num = 0.0f, corr_num = 0.0f;
            if (cell_valid(s, nr0, offset)) {
                d += d0;
                pic_num += d0 * f[nr0];
                corr_num += d0 * (f[nr0] - prev_f[nr0]);
            }
            if (cell_valid(s, nr1, offset)) {
                d += d1;
                pic_num += d1 * f[nr1];
                corr_num += d1 * (f[nr1] - prev_f[nr1]);
            }
            if (cell_valid(s, nr2, offset)) {
                d += d2;
                pic_num += d2 * f[nr2];
                corr_num += d2 * (f[nr2] - prev_f[nr2]);
            }
            if (cell_valid(s, nr3, offset)) {
                d += d3;
                pic_num += d3 * f[nr3];
                corr_num += d3 * (f[nr3] - prev_f[nr3]);
            }
            if (d <= 0.0f) {
                continue;
            }
            float inv_d = 1.0f / d;
            float pic_v = pic_num * inv_d;
            float corr = corr_num * inv_d;
            float old_v = s->vel[2 * i + component];
            float flip_v = old_v + corr;
            s->vel[2 * i + component] = (1.0f - flip_ratio) * pic_v + flip_ratio * flip_v;
        }
    }
}

static float update_rotational_drive(fluid_sim_t *s, float omega_z)
{
    float in = omega_z;
    if (fabsf(in) < ROTATION_INPUT_DEADZONE) {
        in = 0.0f;
    }
    if (in != 0.0f) {
        float target = in * ROTATION_SENSITIVITY;
        if (target > ROTATION_MAX_OMEGA) target = ROTATION_MAX_OMEGA;
        if (target < -ROTATION_MAX_OMEGA) target = -ROTATION_MAX_OMEGA;
        float alpha = 1.0f - expf(-SIM_DT / ROTATION_SPIN_UP_TAU_S);
        s->rot_omega += (target - s->rot_omega) * alpha;
    } else {
        s->rot_omega *= expf(-SIM_DT / ROTATION_COAST_TAU_S);
        if (fabsf(s->rot_omega) < ROTATION_MIN_DRIVE) {
            s->rot_omega = 0.0f;
        }
    }
    return s->rot_omega;
}

void fluid_sim_step(fluid_sim_t *s, float ax, float ay, float omega_z, float alpha_z)
{
    (void)alpha_z;

    /* 持续仿真，任何姿态/静止状态都不冻结、不跳过求解；
     * 静止稳定由 SIM_STIFFNESS=0（去掉压缩修正项） + 低速接触阻尼 + 贴墙不反弹共同实现；
     * 旋转时由独立 rot_omega 状态提供快速起转与停手后的惯性滑行（期间跳过静止阻尼，避免惯性被刹停）。 */
    float spin_omega = update_rotational_drive(s, omega_z);
    particle_integrate(s, ax, ay, spin_omega);
    push_particles_apart(s, SIM_PUSH_ITER);
    particles_to_grid(s);
    /* SIM_STIFFNESS=0 时 density 不参与任何后续计算（仅压缩修正项使用），
     * 跳过整张密度网格重算，物理结果与之前完全等价；若恢复非零刚度会自动启用。 */
    if (SIM_STIFFNESS != 0.0f) {
        density_update(s);
    }
    compute_grid_forces(s, SIM_GRID_ITER);
    grid_to_particles(s);
}