/*
 * tcg_ngpc_camera.h - Unscaled 160x152 cursor-follow camera over the
 * 240x160 retail virtual frame (Q4/Q17).
 *
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 */
#ifndef TCG_NGPC_CAMERA_H
#define TCG_NGPC_CAMERA_H

#include "../tcg_core.h"

#define TCG_CAM_MAX_X        ((s16)(TCG_VIRT_WIDTH - TCG_NGPC_VIEW_WIDTH))   /* 80 */
#define TCG_CAM_MAX_Y        ((s16)(TCG_VIRT_HEIGHT - TCG_NGPC_VIEW_HEIGHT)) /* 8  */
#define TCG_CAM_HALF_W       ((s16)(TCG_NGPC_VIEW_WIDTH / 2u))               /* 80 */
#define TCG_CAM_HALF_H       ((s16)(TCG_NGPC_VIEW_HEIGHT / 2u))              /* 76 */
#define TCG_CAM_EDGE_PAD_X   20
#define TCG_CAM_EDGE_PAD_Y   16
#define TCG_CAM_PAN_SPEED_X  4
#define TCG_CAM_PAN_SPEED_Y  2

/* Active screen mode for side-panel framing and focus derivation */
#define TCG_CAM_MODE_GARDEN  0u
#define TCG_CAM_MODE_SHOP    1u
#define TCG_CAM_MODE_RENAME  2u
#define TCG_CAM_MODE_MATCH   3u
#define TCG_CAM_MODE_RPS     4u

typedef struct TcgNgpcCamera {
    s16 cam_x;      /* Clamped [0..80] */
    s16 cam_y;      /* Clamped [0..8]  */
    s16 focus_x;    /* Last virtual focus X [0..239] */
    s16 focus_y;    /* Last virtual focus Y [0..159] */
    u8  mode;       /* TCG_CAM_MODE_* */
    u8  snapped;    /* 1 after initial snap */
    u8  pad[2];
} TcgNgpcCamera;

void tcg_ngpc_camera_init(TcgNgpcCamera *cam);
void tcg_ngpc_camera_snap(TcgNgpcCamera *cam, s16 focus_x, s16 focus_y, u8 mode);
void tcg_ngpc_camera_update(
    TcgNgpcCamera *cam,
    s16 focus_x,
    s16 focus_y,
    u8 mode,
    s8 shop_boundary_x
);

/* Derive virtual cursor focus (0..239, 0..159) and screen mode from core state */
void tcg_ngpc_camera_derive_focus(
    const TcgCoreState *core,
    s16 *out_x,
    s16 *out_y,
    u8 *out_mode
);

/* Coordinate projections from 240x160 virtual space into 160x152 NGPC space */
s16 tcg_ngpc_camera_world_to_screen_x(const TcgNgpcCamera *cam, s16 virt_x);
s16 tcg_ngpc_camera_world_to_screen_y(const TcgNgpcCamera *cam, s16 virt_y);
u8  tcg_ngpc_camera_bg_ofs_x(const TcgNgpcCamera *cam, u16 gba_hofs);
u8  tcg_ngpc_camera_bg_ofs_y(const TcgNgpcCamera *cam, u16 gba_vofs);

#endif /* TCG_NGPC_CAMERA_H */
