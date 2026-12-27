#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "sim_config.h"

/* 13x13 PIC/FLIP 流体仿真（逐行移植自 esp32-flip/tools/fluid_sim_esp32.py）
 *
 * 坐标：屏幕坐标 x 向右、y 向下；1 格 = SIM_SPACING。
 * 重力输入 ax/ay 单位：格/s²（= 加速度方向 × 9.8）；omega_z 单位 rad/s。
 */

#define SIM_FLUID_CELL 0
#define SIM_AIR_CELL   1
#define SIM_SOLID_CELL 2

#define SIM_IDX(x, y)  ((x) * SIM_CELL_NUM_Y + (y))

typedef struct {
    int num_particles;
    float pos[SIM_MAX_PARTICLES * 2];   /* [x0,y0,x1,y1,...] */
    float vel[SIM_MAX_PARTICLES * 2];
    float u_vel[SIM_CELL_COUNT];
    float v_vel[SIM_CELL_COUNT];
    float u_prev[SIM_CELL_COUNT];
    float v_prev[SIM_CELL_COUNT];
    float u_weight[SIM_CELL_COUNT];
    float v_weight[SIM_CELL_COUNT];
    float density[SIM_CELL_COUNT];
    float rest_density;
    uint8_t solid_mask[SIM_CELL_COUNT]; /* 1=可通过, 0=固体 */
    uint8_t cell_type[SIM_CELL_COUNT];
    int16_t fluid_cells[SIM_CELL_COUNT];
    int fluid_count;

    float inv_spacing;
    float neg_over_inv_solid[5];
    float rot_omega;                    /* 流体旋转驱动角速度（含起转平滑与停手惯性，rad/s） */

    /* 复用的临时缓冲（避免主任务栈溢出） */
    uint16_t cell_prefix[SIM_CELL_COUNT + 1];
    uint16_t particle_cell[SIM_MAX_PARTICLES];
    uint16_t particle_pos_id[SIM_MAX_PARTICLES];
} fluid_sim_t;

/* 初始化网格与默认数量（SIM_NUM_PARTICLES）的粒子（六边形排列） */
void fluid_sim_init(fluid_sim_t *s);

/* 重新初始化粒子（保留网格） */
void fluid_sim_reset(fluid_sim_t *s);

/* 运行时设置粒子数量（夹紧到 1..SIM_MAX_PARTICLES）并重置流体 */
void fluid_sim_set_particles(fluid_sim_t *s, int num_particles);

/* 单步推进：ax, ay 为屏幕坐标系重力加速度（格/s²），omega_z 为绕屏幕法线角速度（rad/s，
 * 内部含输入死区、灵敏度放大和停手后的惯性滑行状态 rot_omega）；alpha_z 仅保留接口未使用 */
void fluid_sim_step(fluid_sim_t *s, float ax, float ay, float omega_z, float alpha_z);