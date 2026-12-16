#ifndef SN_PLAYER_H
#define SN_PLAYER_H

#include "sn_types.h"
#include "sn_terrain.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Input bitmask (matches NGPC HW_JOYPAD bits) */
#define SN_IN_UP     0x01u
#define SN_IN_DOWN   0x02u
#define SN_IN_LEFT   0x04u
#define SN_IN_RIGHT  0x08u
#define SN_IN_JUMP   0x10u  /* NGPC Button A */
#define SN_IN_ACTION 0x20u  /* NGPC Button B */

/* Animation frame indices into NGHZ1 Sonic sprite table */
#define SN_FRAME_IDLE   0u
#define SN_FRAME_WALK0  1u
#define SN_FRAME_RUN0   5u
#define SN_FRAME_SPIN0  9u

/* Lookahead camera targets on native 160x152 NGPC display:
 *   Facing right -> Sonic at X = 48 (112 px forward visibility)
 *   Facing left  -> Sonic at X = 112 (112 px leftward visibility) */
#define SN_VIEW_W            160
#define SN_VIEW_H            152
#define SN_CAM_ANCHOR_RIGHT  48
#define SN_CAM_ANCHOR_LEFT   112
#define SN_CAM_ANCHOR_Y      92

typedef struct SnPlayerState {
    sn_s32 qWorldX;         /* Q24.8 world X */
    sn_s32 qWorldY;         /* Q24.8 world Y */
    sn_s16 qSpeedAirX;      /* Q8.8 horizontal velocity */
    sn_s16 qSpeedAirY;      /* Q8.8 vertical velocity */
    sn_s16 qSpeedGround;    /* Q8.8 ground tangent speed */
    sn_u8  rotation;        /* 0..255 terrain slope angle */
    sn_u8  layer;           /* 1 = map_back (spawn layer), 0 = map_front */
    sn_u8  in_air;          /* 1 if airborne */
    sn_u8  rolling;         /* 1 if curled/jumping/rolling */
    sn_u8  spindashing;     /* 1 if charging spindash */
    sn_u8  facing_left;     /* 0 = facing right, 1 = facing left */
    sn_s16 spindash_charge; /* Q8.8 spindash rev charge */
    sn_u8  anim_frame;      /* 0..12 current sprite frame */
    sn_u16 anim_accum;      /* animation speed accumulator */

    /* Extended lookahead camera state */
    sn_s16 cam_x;
    sn_s16 cam_y;
    sn_s16 cam_anchor_x;    /* smoothly pans between 48 (right) and 112 (left) */

    /* Ring collection state */
    sn_u16 ring_count;
    sn_u8  ring_bits[37];   /* 1 bit per canonical ring (291 rings = 37 bytes) */
} SnPlayerState;

void sn_player_init(SnPlayerState *p, SnTerrainCtx *tctx, sn_s16 spawn_x, sn_s16 spawn_y);
void sn_player_step(SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 pad_held, sn_u8 pad_pressed,
                    const sn_u16 *ring_x, const sn_u16 *ring_y, sn_u16 ring_total);

#ifdef __cplusplus
}
#endif

#endif /* SN_PLAYER_H */
