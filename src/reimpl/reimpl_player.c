#include "sn_reimpl.h"
#include "../core/sn_camera.h"
#include "../core/sn_player.h"

#include <stdint.h>
#include <string.h>

/*
 * Batch 3: SonicN Camera, Slope Gravity & Ground Brake Helpers
 *
 * Bridges guest SonicN GameContext / Camera / Player structs to shared
 * portable C implementations in src/core/sn_camera.c and src/core/sn_player.c.
 */

#define OFF_DISP_W      0x30u
#define OFF_DISP_H      0x34u
#define OFF_CAMERA      0x3E5F0u
#define OFF_PLAYER      0x3E744u
#define OFF_GRAV_FLAGS  0x3F580u
#define OFF_GAME_MODE   0x3F585u

#define PL_QSPEED_GND   0x0Cu
#define PL_OFF_Y        0x0Fu
#define PL_MOVESTATE    0x10u
#define PL_ROTATION     0x14u
#define PL_ANIM         0x3Du
#define PL_CHARSTATE    0x59u

#define VA_CAM_SYNC_BG  0x100A9628u

/*
 * @va 0x100A8FF4
 * @name sn_camera_update_wh
 */
static bool reimpl_camera_update_wh(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va;
    (void)user;
    uint32_t ctx_va = cpu->r[0];
    uint32_t cam_va = ctx_va + OFF_CAMERA;
    uint32_t pl_va  = ctx_va + OFF_PLAYER;

    /* Fall back cleanly to guest for multiplayer spectator camera */
    if (arm_r8(cpu, ctx_va + OFF_GAME_MODE) > 1u) {
        return false;
    }

    SnCamera cam;
    memset(&cam, 0, sizeof(cam));
    cam.x             = (sn_s16)arm_r16(cpu, cam_va + 0x00u);
    cam.y             = (sn_s16)arm_r16(cpu, cam_va + 0x02u);
    cam.max_dx        = (sn_s16)arm_r16(cpu, cam_va + 0x04u);
    cam.max_dy        = (sn_s16)arm_r16(cpu, cam_va + 0x06u);
    cam.target_x      = (sn_s16)arm_r16(cpu, cam_va + 0x08u);
    cam.target_y      = (sn_s16)arm_r16(cpu, cam_va + 0x0Au);
    cam.shift_x       = (sn_s16)arm_r16(cpu, cam_va + 0x0Cu);
    cam.shift_y       = (sn_s16)arm_r16(cpu, cam_va + 0x0Eu);
    cam.min_y         = (sn_s16)arm_r16(cpu, cam_va + 0x14u);
    cam.max_y         = (sn_s16)arm_r16(cpu, cam_va + 0x16u);
    cam.min_x         = (sn_s16)arm_r16(cpu, cam_va + 0x18u);
    cam.max_x         = (sn_s16)arm_r16(cpu, cam_va + 0x1Au);
    cam.delay         = (sn_s16)arm_r16(cpu, cam_va + 0x1Cu);
    cam.dead_x        = (sn_s16)arm_r16(cpu, cam_va + 0x1Eu);
    cam.dead_y        = (sn_s16)arm_r16(cpu, cam_va + 0x20u);
    cam.offset_y_base = (sn_s16)arm_r16(cpu, cam_va + 0x22u);
    cam.flags         = (sn_u16)arm_r16(cpu, cam_va + 0x26u);
    cam.shake_x       = (sn_s16)arm_r16(cpu, cam_va + 0x34u);
    cam.shake_y       = (sn_s16)arm_r16(cpu, cam_va + 0x36u);
    cam.offset_y_cur  = (sn_s16)arm_r16(cpu, cam_va + 0x38u);

    sn_s16 view_w = (sn_s16)arm_r32(cpu, ctx_va + OFF_DISP_W);
    sn_s16 view_h = (sn_s16)arm_r32(cpu, ctx_va + OFF_DISP_H);
    sn_s16 px     = (sn_s16)((sn_s32)arm_r32(cpu, pl_va + 0x00u) >> 8);
    sn_s16 py     = (sn_s16)((sn_s32)arm_r32(cpu, pl_va + 0x04u) >> 8);
    sn_s8  off_y  = (sn_s8)arm_r8(cpu, pl_va + PL_OFF_Y);
    sn_u8  grav   = (sn_u8)((arm_r8(cpu, ctx_va + OFF_GRAV_FLAGS) & 0x80u) != 0u);
    sn_u8  ms_lo  = arm_r8(cpu, pl_va + PL_MOVESTATE);
    sn_s8  cs     = (sn_s8)arm_r8(cpu, pl_va + PL_CHARSTATE);
    sn_s8  anim   = (sn_s8)arm_r8(cpu, pl_va + PL_ANIM);
    sn_u8  in_air = (sn_u8)(((ms_lo & 2u) != 0u) && !(cs == 2 && anim == 9));

    sn_camera_update_wh(&cam, view_w, view_h, px, py, off_y, in_air, grav);
    if (cam.x < 0) cam.x = 0;
    if (cam.y < 0) cam.y = 0;

    arm_w16(cpu, cam_va + 0x00u, (uint16_t)cam.x);
    arm_w16(cpu, cam_va + 0x02u, (uint16_t)cam.y);
    arm_w16(cpu, cam_va + 0x08u, (uint16_t)cam.target_x);
    arm_w16(cpu, cam_va + 0x0Au, (uint16_t)cam.target_y);
    arm_w16(cpu, cam_va + 0x1Cu, (uint16_t)cam.delay);
    arm_w16(cpu, cam_va + 0x20u, (uint16_t)cam.dead_y);
    arm_w16(cpu, cam_va + 0x38u, (uint16_t)cam.offset_y_cur);

    /* Preserve guest BG scroll sync and optional fnBgUpdate callback */
    arm_call(cpu, VA_CAM_SYNC_BG, ctx_va, (uint32_t)(int32_t)cam.x, (uint32_t)(int32_t)cam.y, 0u);
    uint32_t bg_cb = arm_r32(cpu, cam_va + 0x2Cu);
    if (bg_cb != 0u) {
        arm_call(cpu, bg_cb, ctx_va, (uint32_t)(int32_t)cam.x, (uint32_t)(int32_t)cam.y, 0u);
    }
    return true;
}

/*
 * @va 0x100B95A0
 * @name sn_player_slope_gravity_stand
 */
static bool reimpl_player_slope_gravity_stand(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va;
    (void)user;
    uint32_t pl_va = cpu->r[0];
    sn_u8  rot = arm_r8(cpu, pl_va + PL_ROTATION);
    sn_s16 gs  = (sn_s16)arm_r16(cpu, pl_va + PL_QSPEED_GND);
    /* SonicN 0x100B95A0 uses k=5; SA1 GBA uses k=3 in sn_player.c */
    sn_s16 next_gs = sn_player_slope_gravity_stand_k(gs, rot, 5);
    if (((sn_u8)(rot + 0x60u)) <= 0xBFu) {
        arm_w16(cpu, pl_va + PL_QSPEED_GND, (uint16_t)next_gs);
    }
    return true;
}

/*
 * @va 0x100B95EC
 * @name sn_player_slope_gravity_roll
 */
static bool reimpl_player_slope_gravity_roll(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va;
    (void)user;
    uint32_t pl_va = cpu->r[1];
    sn_u8  rot = arm_r8(cpu, pl_va + PL_ROTATION);
    sn_s16 gs  = (sn_s16)arm_r16(cpu, pl_va + PL_QSPEED_GND);
    if (((sn_u8)(rot + 0x60u)) <= 0xBFu && gs != 0) {
        sn_s16 next_gs = sn_player_slope_gravity_roll(gs, rot);
        arm_w16(cpu, pl_va + PL_QSPEED_GND, (uint16_t)next_gs);
    }
    return true;
}

/*
 * @va 0x100B9674
 * @name sn_player_brake_left
 */
static bool reimpl_player_brake_left(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va;
    (void)user;
    uint32_t pl_va = cpu->r[1];
    sn_s16 gs = (sn_s16)arm_r16(cpu, pl_va + PL_QSPEED_GND);
    sn_u32 ms = arm_r32(cpu, pl_va + PL_MOVESTATE);
    sn_player_brake_left(&gs, &ms);
    arm_w16(cpu, pl_va + PL_QSPEED_GND, (uint16_t)gs);
    arm_w32(cpu, pl_va + PL_MOVESTATE, ms);
    return true;
}

/*
 * @va 0x100B96A8
 * @name sn_player_brake_right
 */
static bool reimpl_player_brake_right(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va;
    (void)user;
    uint32_t pl_va = cpu->r[1];
    sn_s16 gs = (sn_s16)arm_r16(cpu, pl_va + PL_QSPEED_GND);
    sn_u32 ms = arm_r32(cpu, pl_va + PL_MOVESTATE);
    sn_player_brake_right(&gs, &ms);
    arm_w16(cpu, pl_va + PL_QSPEED_GND, (uint16_t)gs);
    arm_w32(cpu, pl_va + PL_MOVESTATE, ms);
    return true;
}

void sn_reimpl_register_player(SnAbState *ab, ArmCpu *cpu, SymbianHost *sh) {
    sn_ab_register(ab, cpu, 0x100A8FF4u, "sn_camera_update_wh",          "reimpl_player.c", reimpl_camera_update_wh,          sh, true, false);
    sn_ab_register(ab, cpu, 0x100B95A0u, "sn_player_slope_gravity_stand","reimpl_player.c", reimpl_player_slope_gravity_stand,sh, true, false);
    sn_ab_register(ab, cpu, 0x100B95ECu, "sn_player_slope_gravity_roll", "reimpl_player.c", reimpl_player_slope_gravity_roll, sh, true, false);
    sn_ab_register(ab, cpu, 0x100B9674u, "sn_player_brake_left",         "reimpl_player.c", reimpl_player_brake_left,         sh, true, false);
    sn_ab_register(ab, cpu, 0x100B96A8u, "sn_player_brake_right",        "reimpl_player.c", reimpl_player_brake_right,        sh, true, false);
}
