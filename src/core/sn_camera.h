#ifndef SN_CAMERA_H
#define SN_CAMERA_H

#include "sn_types.h"
#include "sn_terrain.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Virtual GBA SA1 camera viewport dimensions (Tier A oracle, DV-002) */
#define SN_VIRT_W         240
#define SN_VIRT_H         160
#define SN_VIRT_CENTER_X  120
#define SN_VIRT_CENTER_Y  80

/* Derived NGPC LetterBox presentation viewport dimensions (DV-002) */
#define SN_VIEW_W         160
#define SN_VIEW_H         120

/*
 * SnCamera mirrors GBA SA1 gCamera (sa2-main/include/game/shared/stage/camera.h).
 * All simulation logic (object activation, boss locks, death line) uses SnCamera
 * in virtual 240x160 coordinates. The 160x120 NGPC view window is derived strictly
 * for presentation via sn_camera_get_view().
 */
typedef struct SnCamera {
    sn_s16 x;
    sn_s16 y;
    sn_s16 max_dx;        /* SA1 unk8  (default 16 px/frame) */
    sn_s16 max_dy;        /* SA1 unkC  (default 12 px/frame) */
    sn_s16 target_x;      /* SA1 unk10 */
    sn_s16 target_y;      /* SA1 unk14 */
    sn_s16 shift_x;
    sn_s16 shift_y;
    sn_s16 min_y;
    sn_s16 max_y;
    sn_s16 min_x;
    sn_s16 max_x;
    sn_s16 delay;         /* SA1 unk40 (spindash lag frames) */
    sn_s16 dead_x;        /* SA1 unk44 (default 8 px) */
    sn_s16 dead_y;        /* SA1 unk48 (0..24 px dynamic airborne deadzone) */
    sn_s16 offset_y_base; /* SA1 unk4C */
    sn_u16 flags;         /* SA1 unk50 (bit 0: lock X target, bit 1: lock Y target) */
    sn_s16 shake_x;
    sn_s16 shake_y;
    sn_s16 offset_y_cur;  /* SA1 unk64 (tracks spriteOffsetY - 4) */
    sn_u8  pan_active;    /* SA1 Task_PreBossCameraPan (1=Y) / Bosses_SetCamBounds (2=XY) */
    sn_s16 pan_min_y;     /* SA1 CameraPanning.unk0 */
    sn_s16 pan_max_y;     /* SA1 CameraPanning.unk2 */
    sn_s16 pan_min_x;     /* SA1 CameraPanning.unk4 */
} SnCamera;

void sn_camera_init(SnCamera *cam, const SnCollisionMap *m, sn_s16 px, sn_s16 py, sn_s8 off_y);
void sn_camera_update_wh(SnCamera *cam, sn_s16 view_w, sn_s16 view_h,
                         sn_s16 px, sn_s16 py, sn_s8 off_y, sn_u8 in_air, sn_u8 grav_inv);
void sn_camera_update(SnCamera *cam, sn_s16 px, sn_s16 py, sn_s8 off_y, sn_u8 in_air, sn_u8 grav_inv);
void sn_camera_lock(SnCamera *cam, sn_s16 min_x, sn_s16 max_x, sn_s16 min_y, sn_s16 max_y);
void sn_camera_pan_to(SnCamera *cam, sn_s16 min_y, sn_s16 max_y);
void sn_camera_set_boss_bounds(SnCamera *cam, sn_s16 min_y, sn_s16 max_y, sn_s16 min_x, sn_s16 max_x);
void sn_camera_unlock(SnCamera *cam, const SnCollisionMap *m);

/*
 * Presentation-only 160x120 LetterBox viewport smoother (DV-002).
 * Strictly derived inside [cam->x..cam->x+80, cam->y..cam->y+40] with smooth
 * horizontal look-ahead slew (+/-2 px/f) and vertical deadzone so turning or
 * jumping never hard-snaps the NGPC screen. Never feeds back into SnCamera or
 * simulation state.
 */
typedef struct SnViewCam {
    sn_s16 anchor_x;
    sn_s16 vx;
    sn_s16 vy;
    sn_u8  initialized;
    sn_u8  delay_lead;  /* 1 while easing out of Spindash cam->delay lead */
    sn_s16 look_y;      /* -56..+56 presentation-only vertical look pan */
    sn_u8  look_timer;  /* stationary hold frames before look pan begins */
} SnViewCam;

/*
 * Optional presentation-only boss framing hints for 160x120 SnViewCam (DV-002).
 * Applied on the next sn_view_cam_update() call and then cleared automatically
 * so hints can never stick across transitions or affect SnCamera simulation.
 */
#define SN_BV_NONE         0x00u
#define SN_BV_FOCUS_X      0x01u  /* Bias X toward midpoint of player and focus_x */
#define SN_BV_LOCK_X       0x02u  /* Lock vx to cam->x (centered chamber) */
#define SN_BV_BIAS_Y_UP    0x04u  /* Raise view toward cam->y while keeping feet visible */
#define SN_BV_CLAMP_MAX_X  0x08u  /* Clamp vx + SN_VIEW_W <= focus_x (map right edge) */
#define SN_BV_ARENA_Y      0x10u  /* Allow vy to pan smoothly across [cam->min_y..cam->max_y-SN_VIEW_H] */
#define SN_BV_FOCUS_Y      0x20u  /* Center vy on focus_y (for boss intro/cutscene framing) */
#define SN_BV_MOON_FRAMING 0x40u  /* Moon Zone dual-BG midpoint framing (Super Sonic + SCR1 giant boss) */
#define SN_BV_CENTER_X     0x80u  /* Center vx smoothly on Sonic (anchor 80, no turn swing or boss yank) */

void sn_camera_set_boss_view(sn_u8 mode, sn_s16 focus_x, sn_s16 focus_y);
void sn_camera_set_look_dir(sn_s8 dir); /* -1 = look up, +1 = look down, 0 = neutral */
void sn_camera_set_grav_inv(sn_u8 grav_inv); /* presentation-only inverted gravity Y anchor */

void sn_view_cam_reset(SnViewCam *vc);
void sn_view_cam_update(
    SnViewCam *vc,
    const SnCamera *cam,
    sn_s16 px,
    sn_s16 py,
    sn_u8 facing_left,
    sn_u8 in_air
);
void sn_camera_set_active_view(sn_s16 vx, sn_s16 vy);
void sn_camera_get_active_view(sn_s16 *out_vx, sn_s16 *out_vy);
sn_u8 sn_camera_has_active_view(void);

/*
 * Derive the NGPC 160x120 LetterBox presentation window (DV-002) strictly from
 * the virtual 240x160 camera box [cam->x..cam->x+240, cam->y..cam->y+160].
 */
void sn_camera_get_view(
    const SnCamera *cam,
    sn_s16 px,
    sn_s16 py,
    sn_u8 facing_left,
    sn_s16 *out_vx,
    sn_s16 *out_vy
);

#ifdef __cplusplus
}
#endif

#endif /* SN_CAMERA_H */
