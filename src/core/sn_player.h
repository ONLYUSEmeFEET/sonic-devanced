#ifndef SN_PLAYER_H
#define SN_PLAYER_H

#include "sn_types.h"
#include "sn_terrain.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Raw NGPC HW_JOYPAD bitmask */
#define SN_IN_UP     0x01u
#define SN_IN_DOWN   0x02u
#define SN_IN_LEFT   0x04u
#define SN_IN_RIGHT  0x08u
#define SN_IN_A      0x10u  /* Physical left button on NGPC (default: Attack/Somersault/Insta-Shield) */
#define SN_IN_B      0x20u  /* Physical right button on NGPC (default: Jump/Air-Dash/Spindash) */
#define SN_IN_OPTION 0x40u  /* Pause */

/* Animation frame indices into NGHZ1 Sonic sprite table (28 frames) */
#define SN_FRAME_IDLE        0u
#define SN_FRAME_WALK0       1u
#define SN_FRAME_RUN0        5u
#define SN_FRAME_SPIN0       9u
#define SN_FRAME_CROUCH      13u
#define SN_FRAME_SPINDASH    14u
#define SN_FRAME_SOMERSAULT  15u
#define SN_FRAME_AIRDASH     16u
#define SN_FRAME_HURT        17u
#define SN_FRAME_SPINDASH1   18u
#define SN_FRAME_SOMERSAULT1 19u
#define SN_FRAME_AIRDASH1    20u
#define SN_FRAME_SKID        21u
#define SN_FRAME_AIR_RISE    22u
#define SN_FRAME_AIR_FALL    23u
#define SN_FRAME_GRIND       24u
#define SN_FRAME_LOOKUP      25u
#define SN_FRAME_VICTORY     26u
#define SN_FRAME_DEATH       27u

/* Shield types */
#define SN_SHIELD_NONE      0u
#define SN_SHIELD_NORMAL    1u
#define SN_SHIELD_MAGNETIC  2u

/* Attack sub-states */
#define SN_ATK_NONE         0u
#define SN_ATK_SOMERSAULT   1u
#define SN_ATK_INSTASHIELD  2u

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
    sn_u8  ground_mode;     /* 0=floor, 1=left wall, 2=ceiling, 3=right wall */
    sn_u8  layer;           /* 1 = map_back (spawn layer), 0 = map_front */
    sn_u8  in_air;          /* 1 if airborne */
    sn_u8  rolling;         /* 1 if curled/jumping/rolling */
    sn_u8  spindashing;     /* 1 if charging spindash */
    sn_u8  facing_left;     /* 0 = facing right, 1 = facing left */
    sn_u8  crouching;       /* 1 if crouching still */
    sn_u8  looking_up;      /* 1 if holding Up while standing still */
    sn_u8  skidding;        /* 1 if braking hard against travel direction */
    sn_u8  grinding;        /* 1 if locked on a grind rail */
    sn_u8  attack_kind;     /* SN_ATK_* */
    sn_u8  attack_timer;    /* remaining attack frames */
    sn_u8  airdash_used;    /* 1 once mid-air B dash used this jump */
    sn_u8  control_lock;    /* horizontal lock frames after slope slip / hurt */
    sn_u8  hurt_air;        /* 1 while in knockback hurt arc */
    sn_u8  invuln_timer;    /* post-hit blink invulnerability frames */
    sn_u8  shield;          /* SN_SHIELD_* */
    sn_u16 invinc_timer;    /* monitor invincibility frames */
    sn_u16 speed_timer;     /* speed shoes frames */
    sn_s16 spindash_charge; /* Q8.8 spindash rev charge */
    sn_u8  anim_frame;      /* 0..17 current sprite frame */
    sn_u16 anim_accum;      /* animation speed accumulator */

    /* Controls & progression */
    sn_u8  control_swap;    /* 0 = NGPC default (B=Jump, A=Attack), 1 = swapped (A=Jump, B=Attack) */
    sn_u8  lives;           /* starts at 3, max 9 */
    sn_u8  dead_timer;      /* >0 while dying/respawning */
    sn_u8  act_cleared;     /* 1 once Goal Ring crossed */
    sn_u8  emerald_awarded; /* 1 if cleared with >= 50 rings */
    sn_u8  emeralds_mask;   /* bitmask of earned Chaos Emeralds (bits 0..6) */
    sn_u8  timer_sub;       /* 0..59 sub-second frame counter */
    sn_u16 timer_secs;      /* elapsed act seconds (avoids 32-bit div in VBlank) */
    sn_s16 spawn_x;         /* current act initial spawn X */
    sn_s16 spawn_y;         /* current act initial spawn Y */
    sn_s16 respawn_x;       /* active checkpoint or spawn X */
    sn_s16 respawn_y;       /* active checkpoint or spawn Y */
    sn_u8  respawn_layer;   /* active checkpoint or spawn layer */

    /* Extended lookahead camera state (+ optional boss arena lock) */
    sn_s16 cam_x;
    sn_s16 cam_y;
    sn_s16 cam_anchor_x;    /* smoothly pans between 48 (right) and 112 (left) */
    sn_u8  cam_lock_active; /* 1 while locked inside boss arena */
    sn_s16 cam_lock_x;
    sn_s16 cam_lock_y;

    /* Ring collection state */
    sn_u16 ring_count;
    sn_u16 next_1up_rings;  /* 100, 200, ... */
    sn_u8  ring_bits[40];   /* 1 bit per canonical ring (up to 320 rings) */
} SnPlayerState;

void sn_player_init(SnPlayerState *p, SnTerrainCtx *tctx, sn_s16 spawn_x, sn_s16 spawn_y);
void sn_player_respawn(SnPlayerState *p, SnTerrainCtx *tctx);
void sn_player_add_rings(SnPlayerState *p, sn_u16 amount);
int  sn_player_is_attacking(const SnPlayerState *p);
sn_u8 sn_player_apply_damage(SnPlayerState *p, sn_s16 hazard_x);

void sn_player_step(SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 pad_held, sn_u8 pad_pressed,
                    const sn_u16 *ring_x, const sn_u16 *ring_y, sn_u16 ring_total);

#ifdef __cplusplus
}
#endif

#endif /* SN_PLAYER_H */
