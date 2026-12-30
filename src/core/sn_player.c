#include "sn_player.h"
#include "sn_player_tables.h"
#include "sn_time_bonus_table.h"
#include "sn_math.h"
#include "../audio/sn_sfx.h"

/*
 * Portable fixed-point Sonic Advance 1 player physics, 360-degree 4-quadrant
 * loop adhesion, physical NGPC controls (B=Jump, A=Attack), combat actions,
 * and extended lookahead camera (native 160x152).
 *
 * Uses src/core/sn_terrain.c dual-sensor probes (host C partially A/B-exercised; device asm unverified) and
 * SonicN v1.0.14 physics constants (0x100B71CC: offX=6, offY=14, maxSpeed=0x480,
 * decel=0x60, gravity=0x2A).
 */

#define PHYS_TOP_SPEED      0x0480  /* ref: sonicn.app 0x100BB070 (unverified): 4.5 px/frame standard run cap */
#define PHYS_SHOES_SPEED    0x0900  /* ref: sonicn.app 0x100BB070 (unverified): 2x speed shoes cap (9.0 px/f) */
#define PHYS_MAX_SPEED      0x0C00  /* ref (unverified) 12.0 px/f cap (boosters, springs, shoes spindash) */
#define PHYS_ACCEL          0x0008  /* ref: sonicn.app 0x100BB070 (unverified): ground acceleration (8/256) */
#define PHYS_SHOES_ACCEL    0x0010  /* ref: sonicn.app 0x100BB070 (unverified): 2x speed shoes acceleration */
#define PHYS_AIR_ACCEL      0x0010  /* ref: sonicn.app 0x100BA87C (unverified): 2x ground accel in air (16/256) */
#define PHYS_DECEL          0x0060  /* ref: sonicn.app 0x100BB070 (unverified): braking deceleration (96/256) */
#define PHYS_FRICTION       0x0008  /* ref: sonicn.app 0x100BB75C (unverified): coasting friction (8/256) */
#define PHYS_ROLL_FRICTION  0x0004  /* ref: sonicn.app 0x100B9AD4 (unverified): rolling friction (accel >> 1) */
#define PHYS_GRAVITY        0x002A  /* ref: sonicn.app 0x100B9D10 (unverified): downward air gravity (42/256) */
#define PHYS_UW_GRAVITY     0x000C  /* ref: sa2-main (unverified) characters.h: PLAYER_GRAVITY_UNDER_WATER (12/256) */
#define PHYS_HURT_GRAVITY   0x002A  /* ref (unverified) Player_Hurt uses PLAYER_GRAVITY (0x2A) */
#define PHYS_JUMP_SPEED    -0x04E0  /* ref: sonicn.app 0x100BA3A8 (unverified): jump impulse (-4.875 px/f) */
#define PHYS_UW_JUMP_SPEED -0x02A0  /* ref: sa2-main (unverified) characters.h: PLAYER_JUMP_HEIGHT_UNDER_WATER (-2.625 px/f) */
#define PHYS_JUMP_CUT      -0x0300  /* ref: sonicn.app 0x100BA9E4 (unverified): jump cut threshold (-3.0 px/f) */
#define PHYS_UW_JUMP_CUT   -0x0180  /* ref: sa2-main (unverified) player.c:3993 underwater jump cut (-1.5 px/f) */
#define PHYS_UW_TOP_SPEED   0x0240  /* ref: sa2-main (unverified) player.c:4344 underwater maxSpeed (2.25 px/f) */
#define PHYS_UW_ACCEL       0x0004  /* ref: sa2-main (unverified) player.c:4345 underwater acceleration (4/256) */
#define PHYS_MAX_FALL       0x0800  /* terminal fall velocity */
#define PHYS_LOOP_MIN_SPD   0x01E0  /* SA1 Q(1.875) min speed to stay adhered to steep slope/wall/ceiling */
#define PHYS_OFF_X          6       /* ref: sonicn.app 0x100B7240 (unverified) */
#define PHYS_OFF_Y          14      /* ref: sonicn.app 0x100B7248 (unverified) */

static sn_s32 sensor_right_sa1(SnTerrainCtx *tctx, const SnPlayerState *p, sn_u8 *out_rot) {
    sn_s16 x = (sn_s16)((p->qWorldX >> 8) + (sn_s32)(p->off_y ? p->off_y : PHYS_OFF_Y));
    sn_s16 y = (sn_s16)(p->qWorldY >> 8);
    sn_s16 spread = (sn_s16)(2 + (p->off_x ? p->off_x : PHYS_OFF_X));
    sn_u8  rot_a[1];
    sn_u8  rot_b[1];
    sn_s32 d_a;
    sn_s32 d_b;
    /* SA1 sub_8022C44: resultA at y + spread (bottom), resultB at y - spread (top); tie picks resultB. */
    rot_a[0] = 0u;
    rot_b[0] = 0u;
    d_a = sn_coll_raycast_3tile_rot(tctx, (sn_s32)x, (sn_s32)(y + spread), (sn_u32)p->layer, 8, rot_a, SN_PROBE_HEIGHT_X_ROT);
    d_b = sn_coll_raycast_3tile_rot(tctx, (sn_s32)x, (sn_s32)(y - spread), (sn_u32)p->layer, 8, rot_b, SN_PROBE_HEIGHT_X_ROT);
    if (d_a < d_b) {
        out_rot[0] = rot_a[0];
        return d_a;
    }
    out_rot[0] = rot_b[0];
    return d_b;
}

static sn_s32 sensor_ceil_sa1(SnTerrainCtx *tctx, const SnPlayerState *p, sn_u8 *out_rot) {
    sn_s16 x = (sn_s16)(p->qWorldX >> 8);
    sn_s16 y = (sn_s16)((p->qWorldY >> 8) - (sn_s32)(p->off_y ? p->off_y : PHYS_OFF_Y));
    sn_s16 spread = (sn_s16)(2 + (p->off_x ? p->off_x : PHYS_OFF_X));
    sn_u8  rot_a[1];
    sn_u8  rot_b[1];
    sn_s32 d_a;
    sn_s32 d_b;
    /* SA1 sub_80229EC: resultA at x + spread (right), resultB at x - spread (left); tie picks resultB. */
    rot_a[0] = 0u;
    rot_b[0] = 0u;
    d_a = sn_coll_raycast_3tile_rot(tctx, (sn_s32)y, (sn_s32)(x + spread), (sn_u32)p->layer, -8, rot_a, SN_PROBE_HEIGHT_Y_ROT);
    d_b = sn_coll_raycast_3tile_rot(tctx, (sn_s32)y, (sn_s32)(x - spread), (sn_u32)p->layer, -8, rot_b, SN_PROBE_HEIGHT_Y_ROT);
    if (d_a < d_b) {
        out_rot[0] = rot_a[0];
        return d_a;
    }
    out_rot[0] = rot_b[0];
    return d_b;
}

static sn_s32 sensor_left_sa1(SnTerrainCtx *tctx, const SnPlayerState *p, sn_u8 *out_rot) {
    sn_s16 x = (sn_s16)((p->qWorldX >> 8) - (sn_s32)(p->off_y ? p->off_y : PHYS_OFF_Y));
    sn_s16 y = (sn_s16)(p->qWorldY >> 8);
    sn_s16 spread = (sn_s16)(2 + (p->off_x ? p->off_x : PHYS_OFF_X));
    sn_u8  rot_a[1];
    sn_u8  rot_b[1];
    sn_s32 d_a;
    sn_s32 d_b;
    /* SA1 sub_8022B18: resultA at y - spread (top), resultB at y + spread (bottom); tie picks resultB. */
    rot_a[0] = 0u;
    rot_b[0] = 0u;
    d_a = sn_coll_raycast_3tile_rot(tctx, (sn_s32)x, (sn_s32)(y - spread), (sn_u32)p->layer, -8, rot_a, SN_PROBE_HEIGHT_X_ROT);
    d_b = sn_coll_raycast_3tile_rot(tctx, (sn_s32)x, (sn_s32)(y + spread), (sn_u32)p->layer, -8, rot_b, SN_PROBE_HEIGHT_X_ROT);
    if (d_a < d_b) {
        out_rot[0] = rot_a[0];
        return d_a;
    }
    out_rot[0] = rot_b[0];
    return d_b;
}

static void fill_probe_box(const SnPlayerState *p, SnPlayerProbeBox *box) {
    box->qWorldX    = p->qWorldX;
    box->qWorldY    = p->qWorldY;
    /* Retail SonicN only sets ignore-semisolid (bit 7 of qSpeedAirY >> 8) while airborne */
    box->qSpeedAirY = p->in_air ? p->qSpeedAirY : 0;
    box->offX       = p->off_x ? p->off_x : PHYS_OFF_X;
    box->offY       = p->off_y ? p->off_y : PHYS_OFF_Y;
    box->layer      = p->layer;
}

/* TD-08: route 32-bit SnPlayerProbeBox mutations through pointer helpers so NgpCraft emits 32-bit ld (XBC), XWA */
static void set_probe_box_x(SnPlayerProbeBox *box, sn_s32 qx) {
    box->qWorldX = qx;
}

static void set_probe_box_y(SnPlayerProbeBox *box, sn_s32 qy) {
    box->qWorldY = qy;
}

/* TD-25: SA1 sub_8022F58(rot + 0x80, p) ceiling clearance probe for < 4 px low-ceiling jump guard */
static sn_s32 player_ceil_clearance(const SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 grav_inv) {
    SnPlayerProbeBox box;
    sn_u8 rot = p->rotation;
    sn_u8 param;
    sn_u8 q;
    sn_u8 dummy_rot[1];
    dummy_rot[0] = 0u;
    if (grav_inv) {
        sn_s16 r = (sn_s16)(sn_u8)(rot + 0x40u);
        rot = (sn_u8)((sn_u8)(0 - r) - 0x40u);
    }
    param = (sn_u8)(rot + 0x80u);
    q = (sn_u8)(((sn_u8)(param + 0x20u)) >> 6);
    fill_probe_box(p, &box);
    if (q == 0u) return sn_player_sensor_floor(tctx, &box, dummy_rot, (sn_s32 *)0);
    if (q == 1u) return sn_player_sensor_left(tctx, &box, dummy_rot, (sn_s32 *)0);
    if (q == 2u) return sn_player_sensor_ceil(tctx, &box, dummy_rot, (sn_s32 *)0);
    return sn_player_sensor_right(tctx, &box, dummy_rot, (sn_s32 *)0);
}

static sn_u8 rot_for_grav(sn_u8 rot, sn_u8 grav_inv) {
    if (grav_inv) {
        return (sn_u8)((0x80u - (sn_u16)rot) & 0xFFu);
    }
    return rot;
}

static sn_u8 rot_to_mode(sn_u8 rot);

static void change_shift_offsets(SnPlayerState *p, sn_s8 new_x, sn_s8 new_y) {
    sn_s8 cur_y = p->off_y ? p->off_y : PHYS_OFF_Y;
    if (cur_y != new_y) {
        sn_s32 delta = SN_Q((sn_s32)cur_y - (sn_s32)new_y);
        sn_u8  grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
        sn_u8  pmode = rot_to_mode(rot_for_grav(p->rotation, grav_inv));
        if (pmode == 1u) {
            p->qWorldX -= delta;
        } else if (pmode == 3u) {
            p->qWorldX += delta;
        } else if (pmode == 2u) {
            p->qWorldY -= delta;
        } else {
            p->qWorldY += delta;
        }
    }
    p->off_x = new_x;
    p->off_y = new_y;
}

static sn_s16 clamp_s16(sn_s32 v, sn_s16 lo, sn_s16 hi) {
    if (v < (sn_s32)lo) return lo;
    if (v > (sn_s32)hi) return hi;
    return (sn_s16)v;
}

/*
 * Map 8-bit SonicN rotation (0..255, right-handed +X right / +Y down) to quadrant:
 *   0: Floor      (0xE0..0x20) -> surface below (+Y)
 *   1: Left wall  (0x21..0x5F) -> surface left  (-X), running right goes down (+Y)
 *   2: Ceiling    (0x60..0x9F) -> surface above (-Y), running right goes left (-X)
 *   3: Right wall (0xA0..0xDF) -> surface right (+X), running right goes up   (-Y)
 */
static sn_u8 rot_to_mode(sn_u8 rot) {
    /* Source: build/sa1_ref/player.c sub_8022D6C lines 2833-2849:
     * switch (r1 >> 6): 0=floor, 1=left wall, 2=ceiling, 3=right wall. */
    sn_s8 srot = (sn_s8)rot;
    sn_u8 r1;
    if ((sn_s16)srot + 0x20 > 0) {
        r1 = (srot <= 0) ? (sn_u8)(rot + 0x20u) : (sn_u8)(rot + 0x1Fu);
    } else {
        r1 = (srot > 0) ? (sn_u8)(rot + 0x20u) : (sn_u8)(rot + 0x1Fu);
    }
    return (sn_u8)(r1 >> 6);
}

/* SA1 PSEUDO_RANDOM_32() without 32-bit C9H_mulls: r * 0x196225 + 0x3C6EF35F.
 * Sequential <=8-bit shifts avoid NgpCraft 0.1.0-alpha XWA regalloc clobber on deep sum trees. */
sn_u32 sn_player_pseudo_random(SnPlayerState *p) {
    sn_u32 r = p->rng_state;
    sn_u32 r8 = r << 8;
    sn_u32 r16 = r8 << 8;
    sn_u32 prod = r;
    prod += (r << 2);
    prod += (r << 5);
    prod += (r8 << 1);
    prod += (r8 << 5);
    prod += (r8 << 6);
    prod += r16;
    prod += (r16 << 3);
    prod += (r16 << 4);
    prod += 0x3C6EF35FUL;
    p->rng_state = prod;
    return prod;
}

void sn_player_start_shake(SnPlayerState *p, sn_s16 p0, sn_s16 p1, sn_s16 p2, sn_s16 p3, sn_u8 flags) {
    p->shake_active = 1u;
    p->shake_flags = flags;
    p->shake_p0 = p0;
    p->shake_p1 = p1;
    p->shake_p2 = p2;
    p->shake_p3 = p3;
    p->shake_ang = 0u;
}

void sn_player_stop_shake(SnPlayerState *p) {
    if (p->shake_active) {
        if (p->shake_flags & SN_SHAKE_HORIZ) p->cam.shake_x = 0;
        if (p->shake_flags & SN_SHAKE_VERT)  p->cam.shake_y = 0;
        p->shake_active = 0u;
    }
}

/* SA1 Task_ScreenShake (priority 0xEFF, runs right before UpdateCamera at 0xF00) */
static void step_screen_shake(SnPlayerState *p) {
    sn_s32 factor;
    sn_s32 r2;
    sn_s16 sp0;
    if (!p->shake_active) {
        return;
    }
    if (p->shake_p3 == 0 || p->shake_p0 <= 0) {
        sn_player_stop_shake(p);
        return;
    }
    if (p->shake_flags & SN_SHAKE_RANDOM) {
        sn_u32 rv = sn_player_pseudo_random(p);
        factor = (sn_s32)((rv << 15) >> 23) - 0xFF;
    } else {
        factor = (sn_s32)SN_SIN_24_8((sn_u8)((p->shake_ang >> 2) & 0xFFu));
    }
    sp0 = p->shake_p0;
    r2 = ((sn_s32)sp0 * (sn_s32)(sn_s16)factor) >> 16;
    if (p->shake_flags & SN_SHAKE_HORIZ) {
        p->cam.shake_x = (sn_s16)r2;
    }
    if (p->shake_flags & SN_SHAKE_VERT) {
        p->cam.shake_y = (sn_s16)r2;
    }
    if (p->shake_p3 > 0) {
        p->shake_p3--;
    }
    if (p->shake_p0 > 0) {
        p->shake_p0 = (sn_s16)(p->shake_p0 - p->shake_p1);
    }
    p->shake_ang = (sn_u16)((p->shake_ang + (sn_u16)p->shake_p2) & 0x3FFu);
}

static void update_camera(SnPlayerState *p, const SnCollisionMap *m, int snap) {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s8 oy = p->off_y ? p->off_y : PHYS_OFF_Y;
    sn_u8 grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
    if (snap) {
        sn_camera_init(&p->cam, m, px, py, oy);
        if (p->cam_lock_active) {
            sn_camera_lock(&p->cam, p->cam_lock_x, (sn_s16)(p->cam_lock_x + SN_VIRT_W),
                           p->cam_lock_y, (sn_s16)(p->cam_lock_y + SN_VIRT_H));
            p->cam.x = p->cam_lock_x;
            p->cam.y = p->cam_lock_y;
            p->cam.target_x = p->cam_lock_x;
            p->cam.target_y = p->cam_lock_y;
        }
        p->cam_delay = 0u;
        p->cam_air_dead_y = 0u;
    } else {
        if (p->cam_delay > 0u) {
            p->cam.delay = (sn_s16)p->cam_delay;
            p->cam_delay = 0u;
        }
        if (p->cam_lock_active) {
            sn_camera_lock(&p->cam, p->cam_lock_x, (sn_s16)(p->cam_lock_x + SN_VIRT_W),
                           p->cam_lock_y, (sn_s16)(p->cam_lock_y + SN_VIRT_H));
        }
        sn_camera_update(&p->cam, px, py, oy, p->in_air, grav_inv);
        p->cam_air_dead_y = (sn_u8)(p->cam.dead_y > 0 ? p->cam.dead_y : 0);
    }
    p->cam_x = p->cam.x;
    p->cam_y = p->cam.y;
    p->cam_anchor_x = SN_VIRT_CENTER_X;
}

void sn_player_add_rings(SnPlayerState *p, sn_u16 amount) {
    sn_u16 total = p->ring_count + amount;
    sn_u8  got_1up = 0u;
    if (total > 999u) {
        total = 999u;
    }
    p->ring_count = total;
    while (p->ring_count >= p->next_1up_rings) {
        if (p->lives < 9u) {
            p->lives++;
        }
        p->next_1up_rings += 100u;
        got_1up = 1u;
    }
    sn_sfx_play(got_1up ? SN_SFX_1UP : SN_SFX_RING);
}

/* Extracted from SA1 Europe ROM CreateStageResults (src/core/sn_time_bonus_table.h) */
sn_u32 sn_calc_time_bonus(sn_u16 timer_secs) {
    sn_u8 i;
    for (i = 0u; i < SN_TIME_BONUS_TIER_COUNT; ++i) {
        if (timer_secs >= k_sn_time_bonus_min_secs[i]) {
            return k_sn_time_bonus_points[i];
        }
    }
    return SN_TIME_BONUS_DEFAULT;
}

/* DV-001: Direct collectible Hidden Chaos Emerald pickup at the 7 retail SA1 IA 102
 * coordinates (Z1A1, Z2A2, Z3A1, Z4A1, Z4A2, Z5A2, Z6A2). No ring requirement on touch;
 * banked into SNDV v3 flash only on act clear (restored from save on death/restart). */
sn_u8 sn_player_collect_hidden_emerald(SnPlayerState *p, sn_u8 act_index, sn_u8 emerald_bit) {
    sn_u16 act_bit;
    sn_u8  em_bit;

    if (act_index >= 16u || emerald_bit >= 7u) {
        return 0u;
    }
    act_bit = (sn_u16)(1u << act_index);
    if ((p->act_emeralds_mask & act_bit) != 0u) {
        return 0u;
    }
    em_bit = (sn_u8)(1u << emerald_bit);
    p->emeralds_mask = (sn_u8)((p->emeralds_mask | em_bit) & SN_EMERALD_ALL_MASK);
    p->act_emeralds_mask = (sn_u16)(p->act_emeralds_mask | act_bit);
    p->emerald_awarded = 1u;
    return 1u;
}

/* Retired legacy 50-ring goal-post trigger (replaced by the 7 direct Hidden Chaos Emeralds). */
sn_u8 sn_player_try_award_act_emerald(SnPlayerState *p, sn_u8 act_index, sn_u8 has_boss) {
    (void)p;
    (void)act_index;
    (void)has_boss;
    return 0u;
}

void sn_player_clear_grinding(SnPlayerState *p) {
    if (p && p->grinding) {
        p->grinding = 0u;
        p->layer ^= 1u;
    }
}

static volatile sn_u32 s_score_add_tmp;

void sn_player_add_score32(SnPlayerState *p, sn_u32 points) {
    sn_u32 cur;
    sn_u32 total;
    if (!p || points == 0UL) {
        return;
    }
    s_score_add_tmp = points;
    cur = p->score;
    total = cur + s_score_add_tmp;
    if (total > 999999UL) {
        total = 999999UL;
    }
    p->score = total;
    while (p->score >= p->next_1up_score && p->next_1up_score > 0UL) {
        if (p->lives < 9u) {
            p->lives++;
        }
        p->next_1up_score += 50000UL;
        sn_sfx_play(SN_SFX_1UP);
    }
}

void sn_player_add_score(SnPlayerState *p, sn_u16 points) {
    sn_player_add_score32(p, (sn_u32)points);
}

int sn_player_is_attacking(const SnPlayerState *p) {
    if (p->hurt_air || p->dead_timer > 0u) {
        return 0;
    }
    if (p->rolling || p->spindashing || p->invinc_timer > 0u) {
        return 1;
    }
    if (p->attack_kind == SN_ATK_AMY_STEP_SKID) {
        return 0;
    }
    if (p->attack_kind >= SN_ATK_AMY_HAMMER1 && p->attack_kind <= SN_ATK_AMY_STEP_SLIDE) {
        return (int)sn_player_hb1_active(p);
    }
    if (p->attack_kind != SN_ATK_NONE) {
        return 1;
    }
    if (p->active_char == SN_CHAR_ID_KNUCKLES &&
        (p->knux_state == SN_KNUX_GLIDE || p->knux_state == SN_KNUX_GLIDE_SLIDE)) {
        return 1;
    }
    if (p->active_char == SN_CHAR_ID_TAILS && p->tails_fly_state != 0u &&
        p->tails_fly_timer > 0u && !p->underwater) {
        return 1;
    }
    return 0;
}

sn_s8 sn_player_hb0_l(const SnPlayerState *p) {
    if (p->rolling || p->spindashing || (p->in_air && p->jumping && p->active_char != SN_CHAR_ID_AMY)) {
        return -8;
    }
    return -6;
}

sn_s8 sn_player_hb0_t(const SnPlayerState *p) {
    if (p->rolling || p->spindashing || (p->in_air && p->jumping && p->active_char != SN_CHAR_ID_AMY)) {
        return -8;
    }
    if (p->crouching) {
        return -6;
    }
    return -13;
}

sn_s8 sn_player_hb0_r(const SnPlayerState *p) {
    if (p->rolling || p->spindashing || (p->in_air && p->jumping && p->active_char != SN_CHAR_ID_AMY)) {
        return 8;
    }
    return 6;
}

sn_s8 sn_player_hb0_b(const SnPlayerState *p) {
    if (p->rolling || p->spindashing || (p->in_air && p->jumping && p->active_char != SN_CHAR_ID_AMY)) {
        return 8;
    }
    return 16;
}

sn_u8 sn_player_hb1_active(const SnPlayerState *p) {
    if (p->hurt_air || p->dead_timer > 0u) {
        return 0u;
    }
    if (p->rolling || p->spindashing) {
        return 1u;
    }
    if (p->attack_kind == SN_ATK_TAILS_SWIPE) {
        /* SA1 aid 149: hb1 active strictly on frames 3..5 (elapsed 9..17 -> attack_timer 13..21) */
        return (sn_u8)(p->attack_timer >= 13u && p->attack_timer <= 21u);
    }
    if (p->attack_kind == SN_ATK_AMY_HAMMER1) {
        /* SA1 aid 348 (28f): hb1 active on f7..11 (elapsed 10..18 -> attack_timer 10..18) */
        return (sn_u8)(p->attack_timer >= 10u && p->attack_timer <= 18u);
    }
    if (p->attack_kind == SN_ATK_AMY_HAMMER2) {
        /* SA1 aid 353 (40f): hb1 active on f8..14 (elapsed 14..30 -> attack_timer 10..26) */
        return (sn_u8)(p->attack_timer >= 10u && p->attack_timer <= 26u);
    }
    if (p->attack_kind == SN_ATK_AMY_AIR_HAMMER) {
        /* SA1 aid 376 (44f loop): hb1 active on f2..4 (elapsed 7..15) */
        return (sn_u8)(p->anim_accum >= 7u && p->anim_accum <= 15u);
    }
    if (p->attack_kind == SN_ATK_AMY_AIR_SWIRL) {
        /* SA1 aid 377 (22f loop): hb1 active on f3..8 (elapsed >= 10) */
        return (sn_u8)(p->anim_accum >= 10u);
    }
    if (p->attack_kind == SN_ATK_AMY_STEP_SLIDE) {
        /* SA1 aid 375 v0 (14f loop): hb1 active on f1..5 (elapsed >= 2) */
        return (sn_u8)(p->anim_accum >= 2u);
    }
    if (p->attack_kind == SN_ATK_AMY_STEP_SKID) {
        return 0u;
    }
    if (p->attack_kind != SN_ATK_NONE) {
        return 1u;
    }
    if (p->active_char == SN_CHAR_ID_KNUCKLES &&
        (p->knux_state == SN_KNUX_GLIDE || p->knux_state == SN_KNUX_GLIDE_SLIDE)) {
        return 1u;
    }
    if (p->active_char == SN_CHAR_ID_TAILS && p->tails_fly_state != 0u &&
        p->tails_fly_timer > 0u && !p->underwater) {
        return 1u;
    }
    return 0u;
}

sn_s8 sn_player_hb1_l(const SnPlayerState *p) {
    if (p->attack_kind == SN_ATK_INSTASHIELD) {
        return -14;
    }
    if (p->attack_kind == SN_ATK_SOMERSAULT || p->attack_kind == SN_ATK_SLIDE) {
        return p->facing_left ? -23 : -6;
    }
    if (p->attack_kind == SN_ATK_KNUX_PUNCH1 || p->attack_kind == SN_ATK_KNUX_PUNCH2) {
        return p->facing_left ? -32 : -6;
    }
    if (p->attack_kind == SN_ATK_KNUX_UPPERCUT) {
        return p->facing_left ? -16 : -6;
    }
    if (p->attack_kind == SN_ATK_TAILS_SWIPE) {
        /* SA1 aid 149: f3 (-20,-6), f4 (-48,-12), f5 (-40,-14) facing left; mirrored facing right */
        if (p->attack_timer >= 19u)      return p->facing_left ? -20 : 6;
        else if (p->attack_timer >= 16u) return p->facing_left ? -48 : 12;
        else                             return p->facing_left ? -40 : 14;
    }
    if (p->attack_kind == SN_ATK_AMY_HAMMER1) {
        if (p->attack_timer >= 18u) return p->facing_left ? -20 : -10;
        return p->facing_left ? -32 : 0;
    }
    if (p->attack_kind == SN_ATK_AMY_HAMMER2) {
        if (p->attack_timer >= 26u)      return p->facing_left ? -32 : 0;
        else if (p->attack_timer >= 25u) return p->facing_left ? -40 : 7;
        else                             return p->facing_left ? -44 : 11;
    }
    if (p->attack_kind == SN_ATK_AMY_AIR_HAMMER) {
        if (p->anim_accum <= 9u)       return p->facing_left ? -24 : -21;
        else if (p->anim_accum <= 12u) return p->facing_left ? -39 : -17;
        else                           return p->facing_left ? -29 : -14;
    }
    if (p->attack_kind == SN_ATK_AMY_AIR_SWIRL) {
        return -24;
    }
    if (p->attack_kind == SN_ATK_AMY_STEP_SLIDE) {
        return p->facing_left ? -16 : 0;
    }
    if (p->active_char == SN_CHAR_ID_TAILS && p->tails_fly_state != 0u &&
        p->tails_fly_timer > 0u && !p->underwater) {
        return (p->tails_turn_timer > 0u) ? -17 : -21;
    }
    if (p->active_char == SN_CHAR_ID_KNUCKLES &&
        (p->knux_state == SN_KNUX_GLIDE || p->knux_state == SN_KNUX_GLIDE_SLIDE)) {
        return p->facing_left ? -16 : -6;
    }
    return -8;
}

sn_s8 sn_player_hb1_t(const SnPlayerState *p) {
    if (p->attack_kind == SN_ATK_INSTASHIELD) {
        return -14;
    }
    if (p->attack_kind == SN_ATK_SOMERSAULT || p->attack_kind == SN_ATK_SLIDE) {
        return -13;
    }
    if (p->attack_kind == SN_ATK_KNUX_PUNCH1 || p->attack_kind == SN_ATK_KNUX_PUNCH2) {
        return -12;
    }
    if (p->attack_kind == SN_ATK_KNUX_UPPERCUT) {
        return -35;
    }
    if (p->attack_kind == SN_ATK_TAILS_SWIPE) {
        return -10;
    }
    if (p->attack_kind == SN_ATK_AMY_HAMMER1) {
        return (p->attack_timer >= 18u) ? -35 : -23;
    }
    if (p->attack_kind == SN_ATK_AMY_HAMMER2) {
        if (p->attack_timer >= 26u)      return -42;
        else if (p->attack_timer >= 25u) return -34;
        else                             return -23;
    }
    if (p->attack_kind == SN_ATK_AMY_AIR_HAMMER) {
        if (p->anim_accum <= 9u)       return -27;
        else if (p->anim_accum <= 12u) return -25;
        else                           return -23;
    }
    if (p->attack_kind == SN_ATK_AMY_AIR_SWIRL) {
        return -6;
    }
    if (p->attack_kind == SN_ATK_AMY_STEP_SLIDE) {
        return (p->anim_accum < 6u) ? -14 : -2;
    }
    if (p->active_char == SN_CHAR_ID_TAILS && p->tails_fly_state != 0u &&
        p->tails_fly_timer > 0u && !p->underwater) {
        return -19;
    }
    if (p->active_char == SN_CHAR_ID_KNUCKLES &&
        (p->knux_state == SN_KNUX_GLIDE || p->knux_state == SN_KNUX_GLIDE_SLIDE)) {
        return -6;
    }
    return -8;
}

sn_s8 sn_player_hb1_r(const SnPlayerState *p) {
    if (p->attack_kind == SN_ATK_INSTASHIELD) {
        return 14;
    }
    if (p->attack_kind == SN_ATK_SOMERSAULT || p->attack_kind == SN_ATK_SLIDE) {
        return p->facing_left ? 6 : 23;
    }
    if (p->attack_kind == SN_ATK_KNUX_PUNCH1 || p->attack_kind == SN_ATK_KNUX_PUNCH2) {
        return p->facing_left ? 6 : 32;
    }
    if (p->attack_kind == SN_ATK_KNUX_UPPERCUT) {
        return p->facing_left ? 6 : 16;
    }
    if (p->attack_kind == SN_ATK_TAILS_SWIPE) {
        if (p->attack_timer >= 19u)      return p->facing_left ? -6  : 20;
        else if (p->attack_timer >= 16u) return p->facing_left ? -12 : 48;
        else                             return p->facing_left ? -14 : 40;
    }
    if (p->attack_kind == SN_ATK_AMY_HAMMER1) {
        if (p->attack_timer >= 18u) return p->facing_left ? 10 : 20;
        return p->facing_left ? 0 : 32;
    }
    if (p->attack_kind == SN_ATK_AMY_HAMMER2) {
        if (p->attack_timer >= 26u)      return p->facing_left ? 0   : 32;
        else if (p->attack_timer >= 25u) return p->facing_left ? -7  : 40;
        else                             return p->facing_left ? -11 : 44;
    }
    if (p->attack_kind == SN_ATK_AMY_AIR_HAMMER) {
        if (p->anim_accum <= 9u)       return p->facing_left ? 21 : 24;
        else if (p->anim_accum <= 12u) return p->facing_left ? 17 : 39;
        else                           return p->facing_left ? 14 : 29;
    }
    if (p->attack_kind == SN_ATK_AMY_AIR_SWIRL) {
        return 24;
    }
    if (p->attack_kind == SN_ATK_AMY_STEP_SLIDE) {
        return p->facing_left ? 0 : 16;
    }
    if (p->active_char == SN_CHAR_ID_TAILS && p->tails_fly_state != 0u &&
        p->tails_fly_timer > 0u && !p->underwater) {
        return (p->tails_turn_timer > 0u) ? 17 : 22;
    }
    if (p->active_char == SN_CHAR_ID_KNUCKLES &&
        (p->knux_state == SN_KNUX_GLIDE || p->knux_state == SN_KNUX_GLIDE_SLIDE)) {
        return p->facing_left ? 6 : 16;
    }
    return 8;
}

sn_s8 sn_player_hb1_b(const SnPlayerState *p) {
    if (p->attack_kind == SN_ATK_INSTASHIELD) {
        return 14;
    }
    if (p->attack_kind == SN_ATK_SOMERSAULT || p->attack_kind == SN_ATK_SLIDE) {
        return 16;
    }
    if (p->attack_kind == SN_ATK_KNUX_PUNCH1 || p->attack_kind == SN_ATK_KNUX_PUNCH2) {
        return 16;
    }
    if (p->attack_kind == SN_ATK_KNUX_UPPERCUT) {
        return 16;
    }
    if (p->attack_kind == SN_ATK_TAILS_SWIPE) {
        return 16;
    }
    if (p->attack_kind == SN_ATK_AMY_HAMMER1) {
        return (p->attack_timer >= 18u) ? -2 : 16;
    }
    if (p->attack_kind == SN_ATK_AMY_HAMMER2) {
        if (p->attack_timer >= 26u)      return 0;
        else if (p->attack_timer >= 25u) return 6;
        else                             return 16;
    }
    if (p->attack_kind == SN_ATK_AMY_AIR_HAMMER) {
        if (p->anim_accum <= 9u)       return 12;
        else if (p->anim_accum <= 12u) return 28;
        else                           return 33;
    }
    if (p->attack_kind == SN_ATK_AMY_AIR_SWIRL) {
        return 14;
    }
    if (p->attack_kind == SN_ATK_AMY_STEP_SLIDE) {
        return 16;
    }
    if (p->active_char == SN_CHAR_ID_TAILS && p->tails_fly_state != 0u &&
        p->tails_fly_timer > 0u && !p->underwater) {
        return -11;
    }
    return 8;
}

/*
 * Apply hazard/enemy hit to Sonic.
 * Returns number of scattered rings to spawn (0..16).
 */
sn_u8 sn_player_apply_damage(SnPlayerState *p, sn_s16 hazard_x) {
    sn_u8 drop = 0u;
    sn_s16 px;

    if (p->invuln_timer > 0u || p->invinc_timer > 0u || p->hurt_air || p->dead_timer > 0u || p->act_cleared) {
        return 0u;
    }

    p->rolling = 0u;
    p->air_roll_lock = 0u;
    p->jumping = 0u;
    p->spring_state = 0u;
    p->on_platform = 0u;
    p->pushing = 0u;
    p->balancing = 0u;
    p->halfpipe_mode = 0u;
    p->halfpipe_stage = 0u;
    p->ia_override = 0u;
    p->cutscene_lock = 0u;
    p->hanging = 0u;
    p->hidden = 0u;
    p->enemy_chain = 0u;
    p->spindashing = 0u;
    sn_player_clear_grinding(p);
    p->attack_kind = SN_ATK_NONE;
    p->attack_timer = 0u;
    p->combo_stage = 0u;
    p->combo_next = 0u;
    p->knux_state = SN_KNUX_NONE;
    p->knux_shift = 0;
    p->knux_timer = 0u;
    p->knux_flags = 0u;
    p->tails_fly_state = 0u;
    p->tails_fly_timer = 0u;
    p->tails_turn_timer = 0u;
    p->amy_air_mode = SN_AMY_AIR_NONE;
    p->amy_step_stage = 0u;
    p->crouching = 0u;
    p->rotation = 0u;
    p->ground_mode = 0u;

    if (p->shield != SN_SHIELD_NONE) {
        p->shield = SN_SHIELD_NONE;
        sn_sfx_play(SN_SFX_HURT_SCATTER);
    } else if (p->ring_count > 0u) {
        drop = (p->ring_count > 32u) ? 32u : (sn_u8)p->ring_count;
        p->ring_count = 0u;
        sn_sfx_play(SN_SFX_HURT_SCATTER);
    } else {
        /* Zero rings and no shield: player loses a life (SA1 MOVESTATE_DEAD).
         * dead_timer=131u matches SA1 Task_PlayerDied respawn latency (130 frames). */
        p->in_air = 1u;
        p->dead_timer = 131u;
        p->qSpeedGround = p->qSpeedAirX;
        p->qSpeedAirX = 0;
        p->qSpeedAirY = -0x0300;
        p->anim_frame = SN_FRAME_DEATH;
        sn_sfx_play(SN_SFX_HURT_SCATTER);
        return 0u;
    }

    p->in_air = 1u;
    p->hurt_air = 1u;
    p->invuln_timer = 120u;
    /* Source: sa2-main collision_3.c Coll_DamagePlayer lines 939-951 (does NOT modify qSpeedGround) */
    if (p->qSpeedAirX < 0 || (p->qSpeedAirX == 0 && p->facing_left)) {
        p->qSpeedAirX = 0x0180;
    } else {
        p->qSpeedAirX = -0x0180;
    }
    p->qSpeedAirY = -0x0300;
    if (p->underwater) {
        p->qSpeedAirX = (sn_s16)(p->qSpeedAirX >> 1);
        p->qSpeedAirY = (sn_s16)(p->qSpeedAirY >> 1);
    }
    change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
    p->anim_frame = SN_FRAME_HURT0;
    (void)hazard_x;
    (void)px;
    return drop;
}

void sn_player_respawn(SnPlayerState *p, SnTerrainCtx *tctx) {
    SnPlayerProbeBox box;
    sn_u8 rot[1];
    sn_s32 d;
    sn_u8 i;

    rot[0] = 0u;
    p->qWorldX         = SN_Q(p->respawn_x);
    p->qWorldY         = SN_Q(p->respawn_y);
    p->qSpeedAirX      = 0;
    p->qSpeedAirY      = 0;
    p->qSpeedGround    = 0;
    p->rotation        = 0u;
    p->ground_mode     = 0u;
    p->layer           = p->respawn_layer;
    p->off_x           = PHYS_OFF_X;
    p->off_y           = PHYS_OFF_Y;
    p->in_air          = 0u;
    p->jumping         = 0u;
    p->spring_state    = 0u;
    p->on_platform     = 0u;
    p->pushing         = 0u;
    p->balancing       = 0u;
    p->halfpipe_mode   = 0u;
    p->halfpipe_stage  = 0u;
    p->ia_override     = 0u;
    p->cutscene_lock   = 0u;
    p->hanging         = 0u;
    p->hidden          = 0u;
    p->enemy_chain     = 0u;
    p->last_pad_held   = 0u;
    p->last_pad_pressed = 0u;
    p->idle_timer      = 0u;
    p->rolling         = 0u;
    p->air_roll_lock   = 0u;
    p->spindashing     = 0u;
    p->facing_left     = 0u;
    p->crouching       = 0u;
    p->looking_up      = 0u;
    p->skidding        = 0u;
    p->grinding        = 0u;
    p->attack_kind     = SN_ATK_NONE;
    p->attack_timer    = 0u;
    p->combo_stage     = 0u;
    p->combo_next      = 0u;
    p->knux_state      = SN_KNUX_NONE;
    p->knux_shift      = 0;
    p->knux_timer      = 0u;
    p->knux_flags      = 0u;
    p->tails_fly_state = 0u;
    p->tails_fly_timer = 0u;
    p->tails_turn_timer = 0u;
    p->amy_air_mode    = SN_AMY_AIR_NONE;
    p->amy_step_stage  = 0u;
    for (i = 0u; i < 11u; ++i) {
        p->dpad_hist_held[i] = 0u;
        p->dpad_hist_press[i] = 0u;
    }
    p->airdash_used    = 0u;
    p->control_lock    = 0u;
    p->hurt_air        = 0u;
    p->invuln_timer    = 90u;
    p->shield          = SN_SHIELD_NONE;
    p->invinc_timer    = 0u;
    p->speed_timer     = 0u;
    p->spindash_charge = 0;
    p->anim_frame      = SN_FRAME_IDLE;
    p->anim_accum      = 0u;
    p->dead_timer      = 0u;
    p->ring_count      = 0u;
    p->next_1up_rings  = 100u;
    p->cam_lock_active = 0u;

    /* Retail SA1: always respawn all stage rings upon losing a life */
    for (i = 0u; i < SN_RING_BITS_BYTES; ++i) {
        p->ring_bits[i] = 0u;
    }
    p->underwater = 0u;
    p->air_timer  = 0u;
    p->stage_flags &= (sn_u16)(~(SN_STG_GRAVITY_INV | SN_STG_ACT_START));
    p->prev_stage_flags = p->stage_flags;
    sn_player_stop_shake(p);

    fill_probe_box(p, &box);
    d = sn_player_probe_down_grav(tctx, &box, 0, rot, (sn_s32 *)0);
    if (d >= -16 && d <= 24) {
        p->qWorldY += SN_Q(d);
        p->rotation = rot[0];
        p->ground_mode = rot_to_mode(rot[0]);
    }
    update_camera(p, tctx->map, 1);
    /* StageInit_Zone6Act1 checkpoint respawn restoration (sa2-main stage.c:945-983) */
    if (p->boss_index > 0u && tctx->map && tctx->map->px_height == 7968u) {
        p->cam.min_x = 0x422;
        if (p->boss_index > 1u) {
            p->cam.max_y = 5568; /* 58 * 96 */
        }
        if (p->boss_index > 2u) {
            p->cam.max_y = 3264; /* 34 * 96 */
        }
        p->stage_flags |= SN_STG_TIMER_REVERSED;
        p->prev_stage_flags = p->stage_flags;
        p->timer_secs = 300u;
        p->timer_sub = 0u;
        update_camera(p, tctx->map, 0);
    }
}

void sn_player_init(SnPlayerState *p, SnTerrainCtx *tctx, sn_s16 spawn_x, sn_s16 spawn_y) {
    sn_u8  i;
    sn_u8  keep_swap = p->control_swap;
    sn_u8  keep_char = p->active_char;
    sn_u8  keep_emeralds = (sn_u8)(p->emeralds_mask & SN_EMERALD_ALL_MASK);
    sn_u16 keep_act_emeralds = p->act_emeralds_mask;

    p->control_swap      = keep_swap;
    p->easy_mode         = 0u;
    p->active_char       = (keep_char < 4u) ? keep_char : SN_CHAR_ID_SONIC;
    p->emeralds_mask     = keep_emeralds;
    p->act_emeralds_mask = keep_act_emeralds;
    p->lives           = 3u;
    p->game_over       = 0u;
    p->time_over       = 0u;
    p->enemy_chain     = 0u;
    p->score           = 0u;
    p->next_1up_score  = 50000UL;
    p->act_cleared     = 0u;
    p->emerald_awarded = 0u;
    p->timer_sub       = 0u;
    p->timer_secs      = 0u;
    p->next_1up_rings  = 100u;
    p->spawn_x         = spawn_x;
    p->spawn_y         = spawn_y;
    p->respawn_x       = spawn_x;
    p->respawn_y       = spawn_y;
    p->respawn_layer   = 1u; /* Retail SonicN spawn layer (0x100B7264) */
    p->cam_lock_active = 0u;
    p->cam_lock_x      = 0;
    p->cam_lock_y      = 0;
    p->water_level     = 0;
    p->underwater      = 0u;
    p->air_timer       = 0u;
    p->stage_flags     = 0u;
    p->prev_stage_flags = 0u;
    p->boss_index      = 0u;
    p->rng_state       = 0UL;
    p->shake_active    = 0u;
    p->shake_flags     = 0u;
    p->shake_p0        = 0;
    p->shake_p1        = 0;
    p->shake_p2        = 0;
    p->shake_p3        = 0;
    p->shake_ang       = 0u;

    for (i = 0u; i < SN_RING_BITS_BYTES; ++i) {
        p->ring_bits[i] = 0u;
    }

    sn_player_respawn(p, tctx);
    p->invuln_timer = 0u;
}

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
extern sn_u16 ngpc_bsearch_u16(const sn_u16 *arr, sn_u16 count, sn_s16 key);
#endif

static void collect_rings(SnPlayerState *p, const sn_u16 *ring_x, const sn_u16 *ring_y, sn_u16 ring_total) {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
    sn_u8  mag = (sn_u8)(p->shield == SN_SHIELD_MAGNETIC);
    sn_s16 rad_x = mag ? 64 : (sn_s16)(ox + 8);
    sn_s16 min_x = (sn_s16)(px - rad_x);
    sn_s16 max_x = (sn_s16)(px + rad_x);
    sn_u16 lo;
#if defined(__GNUC__) || defined(_MSC_VER) || defined(SN_HOST_BUILD) || defined(SN_HOST_TEST)
    sn_u16 hi;
    sn_u16 mid;
#endif
    sn_s16 py;
    sn_s16 oy;
    if (max_x < (sn_s16)ring_x[0] || min_x > (sn_s16)ring_x[ring_total - 1u]) {
        return;
    }
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
    lo = ngpc_bsearch_u16(ring_x, ring_total, min_x);
#else
    hi = ring_total;
    lo = 0u;
    while (lo < hi) {
        mid = (sn_u16)((lo + hi) >> 1);
        if ((sn_s16)ring_x[mid] < min_x) lo = mid + 1u;
        else hi = mid;
    }
#endif
    if (lo >= ring_total || (sn_s16)ring_x[lo] > max_x) {
        return;
    }
    py = (sn_s16)(p->qWorldY >> 8);
    oy = (sn_s16)(p->off_y ? p->off_y : 14);

    while (lo < ring_total) {
        sn_s16 rx = (sn_s16)ring_x[lo];
        sn_s16 ry;
        sn_u8  mask;
        if (rx > max_x) break;
        if ((lo >> 3) >= SN_RING_BITS_BYTES) break;
        mask = (sn_u8)(1u << (lo & 7u));
        if (!(p->ring_bits[lo >> 3] & mask)) {
            ry = (sn_s16)ring_y[lo];
            /* ref: sa2-main rings_manager.h RECT_TOUCHING_RING (ring box [rx-8..rx+8, ry-16..ry]) */
            if (mag) {
                sn_s16 dy = (sn_s16)(py - ry);
                if (dy >= -64 && dy <= 64) {
                    p->ring_bits[lo >> 3] |= mask;
                    sn_player_add_rings(p, 1u);
                }
            } else {
                /* ref: sa2-main rings_manager.c:67-71 SA1 256px region window bounds */
                sn_s16 rrx = (sn_s16)((rx - 8) >> 8);
                sn_s16 rry = (sn_s16)((ry - 16) >> 8);
                if (rrx >= (sn_s16)((px - ox - 8) >> 8) && rrx <= (sn_s16)((px + ox - 8) >> 8) &&
                    rry >= (sn_s16)((py - oy) >> 8) && rry <= (sn_s16)((py + oy - 16) >> 8) &&
                    py + oy >= (sn_s16)(ry - 16) && py - oy <= ry) {
                    p->ring_bits[lo >> 3] |= mask;
                    sn_player_add_rings(p, 1u);
                }
            }
        }
        lo++;
    }
}

static sn_u8 update_anim_knuckles(SnPlayerState *p) {
    sn_u8 f;
    if (p->knux_state == SN_KNUX_GLIDE) {
        sn_s8 sh = p->knux_shift;
        if ((sh & 0x7F) == 0) {
            p->anim_accum = (sn_u16)(p->anim_accum + 0x0050u);
            if (p->underwater) {
                f = ((p->anim_accum >> 8) & 1u) ? SN_KFRAME_SWIM1 : SN_KFRAME_SWIM0;
            } else {
                f = ((p->anim_accum >> 8) & 1u) ? SN_KFRAME_GLIDE1 : SN_KFRAME_GLIDE0;
            }
        } else {
            sn_u8 ash = (sh < 0) ? (sn_u8)(-sh) : (sn_u8)sh;
            sn_u8 ti = (sn_u8)((ash & 0x7Fu) >> 5);
            if (ti > 3u) ti = 3u;
            f = (sn_u8)(SN_KFRAME_GLIDE_TURN0 + ti);
        }
        p->anim_frame = f;
        return 1u;
    }
    if (p->knux_state == SN_KNUX_GLIDE_SLIDE) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0060u);
        p->anim_frame = ((p->anim_accum >> 8) & 1u) ? SN_KFRAME_GLIDE_SLIDE1 : SN_KFRAME_GLIDE_SLIDE0;
        return 1u;
    }
    if (p->knux_state == SN_KNUX_GLIDE_DROP) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0040u);
        p->anim_frame = ((p->anim_accum >> 8) & 1u) ? SN_KFRAME_GLIDE_DROP1 : SN_KFRAME_GLIDE_DROP0;
        return 1u;
    }
    if (p->knux_state == SN_KNUX_LAND_REC) {
        p->anim_frame = SN_KFRAME_GLIDE_LAND;
        return 1u;
    }
    if (p->knux_state == SN_KNUX_CLIMB) {
        if (p->knux_timer > 0u) {
            f = SN_KFRAME_WALL_GRAB;
        } else {
            f = (sn_u8)(SN_KFRAME_CLIMB0 + ((p->anim_accum >> 8) & 3u));
        }
        p->anim_frame = f;
        return 1u;
    }
    if (p->knux_state == SN_KNUX_LEDGE_1) {
        p->anim_frame = SN_KFRAME_LEDGE0;
        return 1u;
    }
    if (p->knux_state == SN_KNUX_LEDGE_2) {
        p->anim_frame = SN_KFRAME_LEDGE1;
        return 1u;
    }
    if (p->knux_state == SN_KNUX_FLOAT) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0040u);
        p->anim_frame = ((p->anim_accum >> 8) & 1u) ? SN_KFRAME_FLOAT1 : SN_KFRAME_FLOAT0;
        return 1u;
    }
    if (p->attack_kind == SN_ATK_KNUX_PUNCH1) {
        if (p->attack_timer >= 11u)     f = SN_KFRAME_PUNCH1_0;
        else if (p->attack_timer >= 5u) f = SN_KFRAME_PUNCH1_1;
        else                            f = SN_KFRAME_PUNCH1_2;
        p->anim_frame = f;
        return 1u;
    }
    if (p->attack_kind == SN_ATK_KNUX_PUNCH2) {
        if (p->attack_timer >= 13u)     f = SN_KFRAME_PUNCH2_0;
        else if (p->attack_timer >= 6u) f = SN_KFRAME_PUNCH2_1;
        else                            f = SN_KFRAME_PUNCH2_2;
        p->anim_frame = f;
        return 1u;
    }
    if (p->attack_kind == SN_ATK_KNUX_UPPERCUT) {
        if (p->attack_timer >= 19u)      f = SN_KFRAME_UPPERCUT0;
        else if (p->attack_timer >= 14u) f = SN_KFRAME_UPPERCUT1;
        else if (p->attack_timer >= 10u) f = SN_KFRAME_UPPERCUT2;
        else                             f = SN_KFRAME_UPPERCUT3;
        p->anim_frame = f;
        return 1u;
    }
    return 0u;
}

static sn_u8 update_anim_tails(SnPlayerState *p) {
    sn_u8 f;
    if (p->tails_fly_state != 0u && p->in_air) {
        if (p->tails_fly_timer == 0u) {
            p->anim_accum = (sn_u16)(p->anim_accum + 0x002Au);
            if (p->underwater) {
                f = (sn_u8)(SN_TFRAME_SWIM_TIRED0 + ((p->anim_accum >> 8) & 3u));
            } else {
                f = (sn_u8)(SN_TFRAME_FLY_TIRED0 + ((p->anim_accum >> 8) & 3u));
            }
        } else if (p->underwater) {
            if (p->tails_turn_timer > 0u) {
                f = (p->tails_turn_timer > 1u) ? SN_TFRAME_SWIM_TURN0 : SN_TFRAME_SWIM_TURN1;
            } else {
                p->anim_accum = (sn_u16)(p->anim_accum + 0x0048u);
                f = (sn_u8)(SN_TFRAME_SWIM0 + ((p->anim_accum >> 8) & 3u));
            }
        } else if (p->tails_turn_timer > 0u) {
            f = (p->tails_turn_timer > 1u) ? SN_TFRAME_FLY_TURN0 : SN_TFRAME_FLY_TURN1;
        } else {
            p->anim_accum = (sn_u16)(p->anim_accum + 0x0080u);
            f = (sn_u8)(SN_TFRAME_FLY0 + ((p->anim_accum >> 8) & 3u));
        }
        p->anim_frame = f;
        return 1u;
    }
    if (p->attack_kind == SN_ATK_TAILS_SWIPE) {
        /* SA1 aid 149: 9 frames with durations [3,3,3,3,3,3,4,4,4] (30 frames total) */
        if (p->attack_timer >= 28u)      f = SN_TFRAME_SWIPE0;
        else if (p->attack_timer >= 25u) f = SN_TFRAME_SWIPE1;
        else if (p->attack_timer >= 22u) f = SN_TFRAME_SWIPE2;
        else if (p->attack_timer >= 19u) f = SN_TFRAME_SWIPE3;
        else if (p->attack_timer >= 16u) f = SN_TFRAME_SWIPE4;
        else if (p->attack_timer >= 13u) f = SN_TFRAME_SWIPE5;
        else if (p->attack_timer >= 9u)  f = SN_TFRAME_SWIPE6;
        else if (p->attack_timer >= 5u)  f = SN_TFRAME_SWIPE7;
        else                             f = SN_TFRAME_SWIPE8;
        p->anim_frame = f;
        return 1u;
    }
    return 0u;
}

static sn_u8 update_anim_amy(SnPlayerState *p) {
    sn_u8 f;
    sn_u16 aa;
    if (p->attack_kind == SN_ATK_AMY_HAMMER1) {
        /* SA1 aid 348 (28f): attack_timer 28..0 */
        if (p->attack_timer >= 26u)      f = SN_AFRAME_HAMMER1_0;
        else if (p->attack_timer >= 23u) f = SN_AFRAME_HAMMER1_1;
        else if (p->attack_timer >= 19u) f = SN_AFRAME_HAMMER1_2;
        else if (p->attack_timer >= 18u) f = SN_AFRAME_HAMMER1_3;
        else if (p->attack_timer >= 14u) f = SN_AFRAME_HAMMER1_4;
        else if (p->attack_timer >= 10u) f = SN_AFRAME_HAMMER1_5;
        else if (p->attack_timer >= 5u)  f = SN_AFRAME_HAMMER1_6;
        else                             f = SN_AFRAME_HAMMER1_7;
        p->anim_frame = f;
        return 1u;
    }
    if (p->attack_kind == SN_ATK_AMY_HAMMER2) {
        /* SA1 aid 353 (40f): attack_timer 40..0 */
        if (p->attack_timer >= 36u)      f = SN_AFRAME_HAMMER2_0;
        else if (p->attack_timer >= 27u) f = SN_AFRAME_HAMMER2_1;
        else if (p->attack_timer >= 25u) f = SN_AFRAME_HAMMER2_2;
        else if (p->attack_timer >= 18u) f = SN_AFRAME_HAMMER2_3;
        else if (p->attack_timer >= 10u) f = SN_AFRAME_HAMMER2_4;
        else                             f = SN_AFRAME_HAMMER2_5;
        p->anim_frame = f;
        return 1u;
    }
    if (p->attack_kind == SN_ATK_AMY_AIR_HAMMER) {
        /* SA1 aid 376 (44f loop): anim_accum 0..43 */
        aa = p->anim_accum;
        if (aa < 7u)       f = SN_AFRAME_AIR_HAMMER0;
        else if (aa < 10u) f = SN_AFRAME_AIR_HAMMER1;
        else if (aa < 13u) f = SN_AFRAME_AIR_HAMMER2;
        else if (aa < 16u) f = SN_AFRAME_AIR_HAMMER3;
        else               f = SN_AFRAME_AIR_HAMMER4;
        aa++;
        if (aa >= 44u) aa = 0u;
        p->anim_accum = aa;
        p->anim_frame = f;
        return 1u;
    }
    if (p->attack_kind == SN_ATK_AMY_AIR_SWIRL) {
        /* SA1 aid 377 (22f loop): anim_accum 0..21 */
        aa = p->anim_accum;
        if (aa < 10u)      f = SN_AFRAME_AIR_SWIRL0;
        else if (aa < 14u) f = SN_AFRAME_AIR_SWIRL1;
        else if (aa < 18u) f = SN_AFRAME_AIR_SWIRL2;
        else               f = SN_AFRAME_AIR_SWIRL3;
        aa++;
        if (aa >= 22u) aa = 10u; /* loops swirl phase matching aid 377 end=0xfffffffd */
        p->anim_accum = aa;
        p->anim_frame = f;
        return 1u;
    }
    if (p->attack_kind == SN_ATK_AMY_STEP_SLIDE) {
        /* SA1 aid 375 v0 (14f loop): anim_accum 0..13 */
        aa = p->anim_accum;
        if (aa < 2u)      f = SN_AFRAME_STEP_SLIDE0;
        else if (aa < 6u) f = SN_AFRAME_STEP_SLIDE1;
        else              f = SN_AFRAME_STEP_SLIDE2;
        aa++;
        if (aa >= 14u) aa = 6u;
        p->anim_accum = aa;
        p->anim_frame = f;
        return 1u;
    }
    if (p->attack_kind == SN_ATK_AMY_STEP_SKID) {
        /* SA1 aid 375 v1 (42f recovery): attack_timer 42..0 */
        if (p->attack_timer >= 34u)      f = SN_AFRAME_STEP_SKID0;
        else if (p->attack_timer >= 18u) f = SN_AFRAME_STEP_SKID1;
        else                             f = SN_AFRAME_STEP_SKID2;
        p->anim_frame = f;
        return 1u;
    }
    if (p->in_air && p->amy_air_mode == SN_AMY_AIR_HAMMER_JUMP) {
        /* SA1 aid 373 (CHARSTATE_86 Hammer Jump) */
        aa = p->anim_accum;
        if (aa < 3u)       f = SN_AFRAME_HJUMP0;
        else if (aa < 6u)  f = SN_AFRAME_HJUMP1;
        else if (p->qSpeedAirY < 0x0180) {
            sn_u8 cyc = (sn_u8)(((aa - 6u) >> 2) & 3u);
            if (cyc == 0u)      f = SN_AFRAME_HJUMP2;
            else if (cyc == 1u) f = SN_AFRAME_HJUMP3;
            else if (cyc == 2u) f = SN_AFRAME_HJUMP4;
            else                f = SN_AFRAME_HJUMP3;
        } else {
            f = SN_AFRAME_HJUMP5;
        }
        if (aa < 200u) aa++;
        p->anim_accum = aa;
        p->anim_frame = f;
        return 1u;
    }
    if (p->in_air && p->amy_air_mode == SN_AMY_AIR_GSTEP) {
        /* SA1 aid 374 (CHARSTATE_91 Giant Step) */
        aa = p->anim_accum;
        if (aa < 3u)      f = SN_AFRAME_GSTEP0;
        else if (aa < 6u) f = SN_AFRAME_GSTEP1;
        else              f = SN_AFRAME_GSTEP2;
        if (aa < 200u) aa++;
        p->anim_accum = aa;
        p->anim_frame = f;
        return 1u;
    }
    return 0u;
}

static void update_anim_in_air(SnPlayerState *p) {
    sn_u8 f;
    if (p->spring_state == 2u && p->qSpeedAirY < 0x0200) {
        /* Full 4-frame 360-degree Spring Twirl */
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0060u);
        f = (sn_u8)(SN_FRAME_SPRING_SPIN0 + ((p->anim_accum >> 8) & 3u));
    } else if ((p->spring_state == 3u || p->spring_state == 4u) && p->qSpeedAirY < 0x0240) {
        /* Full 4-frame Mid-Air Spring/Ramp Flip */
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0058u);
        f = (sn_u8)(SN_FRAME_SPRING_FLIP0 + ((p->anim_accum >> 8) & 3u));
    } else if (p->spring_state == 1u && p->qSpeedAirY < 0x0100) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0040u);
        f = ((p->anim_accum >> 8) & 1u) ? SN_FRAME_SPRING_UP1 : SN_FRAME_SPRING_UP0;
    } else if (p->active_char == SN_CHAR_ID_AMY && p->jumping) {
        /* SA1 CHARSTATE_85 (aid 308 v0) while vy < -1.5, then CHARSTATE_18/19 falling */
        if (p->qSpeedAirY < -0x0180) {
            sn_u8 jf;
            p->anim_accum = (sn_u16)(p->anim_accum + 0x0055u);
            jf = (sn_u8)((p->anim_accum >> 8) % 3u);
            f = (sn_u8)(SN_AFRAME_JUMP_UP0 + jf);
        } else if (p->qSpeedAirY < 0x0100) {
            p->anim_accum = (sn_u16)(p->anim_accum + 0x0040u);
            f = ((p->anim_accum >> 8) & 1u) ? SN_AFRAME_JUMP_APEX1 : SN_AFRAME_JUMP_APEX0;
        } else {
            p->anim_accum = (sn_u16)(p->anim_accum + 0x0038u);
            f = ((p->anim_accum >> 8) & 1u) ? SN_FRAME_AIR_FALL1 : SN_FRAME_AIR_FALL0;
        }
    } else if (p->qSpeedAirY < -0x0080) {
        f = SN_FRAME_SPRING_UP0;
    } else {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0038u);
        f = ((p->anim_accum >> 8) & 1u) ? SN_FRAME_AIR_FALL1 : SN_FRAME_AIR_FALL0;
    }
    p->anim_frame = f;
}

static sn_u8 update_anim_sonic_idle(SnPlayerState *p) {
    /* SA1 aid 0 (SA1_ANIM_SONIC_IDLE): 35-cel rhythmic bounce, eye blink, and heel tap (224f cycle) */
    static const sn_u8 k_sonic_idle_frames[35] = {
        SN_FRAME_IDLE,    SN_SFRAME_IDLE1,  SN_SFRAME_IDLE2,  SN_SFRAME_IDLE3,
        SN_SFRAME_IDLE4,  SN_SFRAME_IDLE5,  SN_SFRAME_IDLE6,  SN_SFRAME_IDLE7,
        SN_FRAME_IDLE,    SN_SFRAME_IDLE1,  SN_SFRAME_IDLE8,  SN_SFRAME_IDLE9,
        SN_SFRAME_IDLE4,  SN_SFRAME_IDLE5,  SN_SFRAME_IDLE6,  SN_SFRAME_IDLE7,
        SN_FRAME_IDLE,    SN_SFRAME_IDLE1,  SN_SFRAME_IDLE2,  SN_SFRAME_IDLE3,
        SN_SFRAME_IDLE4,  SN_SFRAME_IDLE5,  SN_SFRAME_IDLE6,  SN_SFRAME_IDLE7,
        SN_SFRAME_IDLE10, SN_SFRAME_IDLE11, SN_SFRAME_IDLE12, SN_SFRAME_IDLE11,
        SN_SFRAME_IDLE12, SN_SFRAME_IDLE11, SN_SFRAME_IDLE10, SN_FRAME_IDLE,
        SN_SFRAME_IDLE5,  SN_SFRAME_IDLE6,  SN_SFRAME_IDLE7
    };
    static const sn_u8 k_sonic_idle_ends[35] = {
        6u,   12u,  18u,  24u,  30u,  36u,  42u,  48u,
        54u,  60u,  66u,  72u,  78u,  84u,  90u,  96u,
        102u, 108u, 114u, 120u, 126u, 132u, 138u, 144u,
        150u, 162u, 168u, 174u, 180u, 192u, 200u, 206u,
        212u, 218u, 224u
    };
    sn_u8 si;
    sn_u8 t;
    sn_u16 next_acc;
    if (p->idle_timer <= 1u || p->anim_accum >= 224u) {
        p->anim_accum = 0u;
    }
    t = (sn_u8)p->anim_accum;
    si = 0u;
    while (si < 34u && t >= k_sonic_idle_ends[si]) {
        si++;
    }
    next_acc = (sn_u16)(p->anim_accum + 1u);
    if (next_acc >= 224u) {
        next_acc = 0u;
    }
    p->anim_accum = next_acc;
    return k_sonic_idle_frames[si];
}

static void update_anim_idle(SnPlayerState *p) {
    static const sn_u8 k_tails_idle_seq[16] = {
        SN_FRAME_IDLE,        SN_TFRAME_IDLE1,       SN_TFRAME_IDLE2, SN_TFRAME_IDLE3,
        SN_TFRAME_IDLE4,      SN_TFRAME_IDLE5,       SN_TFRAME_IDLE6, SN_TFRAME_IDLE7,
        SN_FRAME_IDLE,        SN_TFRAME_IDLE_BLINK0, SN_TFRAME_IDLE_BLINK1, SN_TFRAME_IDLE3,
        SN_TFRAME_IDLE4,      SN_TFRAME_IDLE5,       SN_TFRAME_IDLE6, SN_TFRAME_IDLE7
    };
    static const sn_u8 k_amy_idle_seq[16] = {
        SN_FRAME_IDLE,        SN_AFRAME_IDLE1,       SN_AFRAME_IDLE2,       SN_AFRAME_IDLE_TUCK,
        SN_AFRAME_IDLE3,      SN_AFRAME_IDLE_OPEN,   SN_AFRAME_IDLE4,       SN_AFRAME_IDLE_WIDE,
        SN_FRAME_IDLE,        SN_AFRAME_IDLE_BLINK0, SN_AFRAME_IDLE_BLINK1, SN_AFRAME_IDLE_BLINK2,
        SN_AFRAME_IDLE3,      SN_AFRAME_IDLE_OPEN,   SN_AFRAME_IDLE4,       SN_AFRAME_IDLE_WIDE
    };
    sn_u8 f;
    /* SA1 player.c:5876-5887: wait TIME(0, 6) = 360 frames (6.0s) before impatient idle */
    if (p->idle_timer < 420u) {
        p->idle_timer++;
    }
    if (p->idle_timer >= 396u) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x001Cu);
        f = ((p->anim_accum >> 8) & 1u) ? SN_FRAME_IDLE_TAP1 : SN_FRAME_IDLE_TAP0;
    } else if (p->idle_timer >= 360u) {
        if (p->idle_timer == 360u) {
            p->anim_accum = 0u;
        }
        f = SN_FRAME_IDLE_EXCL;
    } else if (p->active_char == SN_CHAR_ID_KNUCKLES) {
        /* SA1 anim_0199__v0: 5-frame bobbing fighting stance (5 frames per cel = 25f loop) */
        p->anim_accum++;
        if (p->anim_accum >= 25u) {
            p->anim_accum = 0u;
        }
        if (p->anim_accum < 5u)       f = SN_FRAME_IDLE;
        else if (p->anim_accum < 10u) f = SN_KFRAME_IDLE1;
        else if (p->anim_accum < 15u) f = SN_KFRAME_IDLE2;
        else if (p->anim_accum < 20u) f = SN_KFRAME_IDLE3;
        else                          f = SN_KFRAME_IDLE4;
    } else if (p->active_char == SN_CHAR_ID_TAILS) {
        /* SA1 anim_0099__v0: 16-cel tail-wag + periodic blink loop (8f per cel = 128f cycle) */
        sn_u8 ti;
        p->anim_accum++;
        if (p->anim_accum >= 128u) {
            p->anim_accum = 0u;
        }
        ti = (sn_u8)(p->anim_accum >> 3);
        f = k_tails_idle_seq[ti & 15u];
    } else if (p->active_char == SN_CHAR_ID_AMY) {
        /* SA1 aid 298: 16-cel hair-sway + periodic blink loop (6f per cel = 96f cycle) */
        sn_u8 ai;
        p->anim_accum++;
        if (p->anim_accum >= 96u) {
            p->anim_accum = 0u;
        }
        ai = (sn_u8)(p->anim_accum / 6u);
        f = k_amy_idle_seq[ai & 15u];
    } else {
        f = update_anim_sonic_idle(p);
    }
    p->anim_frame = f;
}

static void update_anim_halfpipe(SnPlayerState *p, sn_u16 abs_spd) {
    sn_u8 base;
    sn_u8 stage_off;
    sn_u8 cel;
    sn_u16 step;
    p->idle_timer = 0u;
    /* Cap at 0x0080 (1 cel / 2 frames) so all 8 wall-run cels play smoothly without skipping
     * and VBlank character VRAM DMA stays well within the 60 fps scanline budget at booster speed. */
    step = (sn_u16)(0x0028u + (abs_spd >> 4));
    if (step > 0x0080u) {
        step = 0x0080u;
    }
    p->anim_accum = (sn_u16)(p->anim_accum + step);
    if (p->active_char == SN_CHAR_ID_TAILS) {
        base = SN_TFRAME_HP_INIT0;
    } else if (p->active_char == SN_CHAR_ID_KNUCKLES) {
        base = SN_KFRAME_HP_INIT0;
    } else if (p->active_char == SN_CHAR_ID_AMY) {
        base = SN_AFRAME_HP_INIT0;
    } else {
        base = SN_SFRAME_HP_INIT0;
    }
    stage_off = (sn_u8)((p->halfpipe_stage - 1u) << 3);
    cel = (sn_u8)((p->anim_accum >> 8) & 7u);
    p->anim_frame = (sn_u8)(base + stage_off + cel);
}

static void update_animation(SnPlayerState *p) {
    sn_s16 spd = p->in_air ? p->qSpeedAirX : p->qSpeedGround;
    sn_u16 abs_spd = (sn_u16)((spd < 0) ? -spd : spd);

    if (p->dead_timer > 0u) {
        p->anim_frame = SN_FRAME_DEATH;
        return;
    }
    if (p->hurt_air) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0030u);
        p->anim_frame = ((p->anim_accum >> 8) & 1u) ? SN_FRAME_HURT1 : SN_FRAME_HURT0;
        return;
    }
    if (p->act_cleared) {
        if (!p->in_air && abs_spd >= 0x0040u) {
            /* Keep normal running/walking deceleration while slowing down past the signpost */
            p->idle_timer = 0u;
        } else if (!p->in_air) {
            /* Full 6-frame SA1 aid 22 spin-around into iconic peace-sign grin + wink hold */
            sn_u16 vt = p->idle_timer;
            if (vt < 24u) {
                p->anim_frame = (sn_u8)(SN_FRAME_VICTORY_SPIN0 + (sn_u8)(vt >> 2));
            } else {
                sn_u8 wink_ph = (sn_u8)((vt - 24u) & 63u);
                p->anim_frame = (wink_ph >= 48u && wink_ph < 58u) ? SN_FRAME_VICTORY1 : SN_FRAME_VICTORY0;
            }
            if (p->idle_timer < 60000u) {
                p->idle_timer++;
            }
            return;
        }
    }

    /* SA1 player.c:5875: reset idle wait timer on any movement, input, or non-idle state */
    if (p->idle_timer != 0u &&
        (p->in_air || p->rolling || p->spindashing || p->hanging || p->grinding ||
         p->crouching || p->looking_up || p->skidding || p->pushing || p->balancing != 0u ||
         p->hurt_air || p->attack_kind != SN_ATK_NONE || abs_spd >= 0x0028u ||
         (p->last_pad_held & (SN_IN_UP | SN_IN_DOWN | SN_IN_LEFT | SN_IN_RIGHT | SN_IN_A | SN_IN_B)) != 0u)) {
        p->idle_timer = 0u;
    }
    if (p->hanging) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0024u);
        p->anim_frame = ((p->anim_accum >> 8) & 1u) ? SN_FRAME_HANG1 : SN_FRAME_HANG0;
        return;
    }

    /* Character-specific animations in standalone helpers to avoid NgpCraft 0.1.0-alpha
     * dropped-return fallthrough on nested if/else chains before return. */
    if (p->active_char == SN_CHAR_ID_KNUCKLES) {
        if (update_anim_knuckles(p)) {
            return;
        }
    }
    if (p->active_char == SN_CHAR_ID_TAILS) {
        if (update_anim_tails(p)) {
            return;
        }
    }
    if (p->active_char == SN_CHAR_ID_AMY) {
        if (update_anim_amy(p)) {
            return;
        }
    }

    if (p->attack_kind == SN_ATK_SLIDE) {
        p->anim_frame = (p->attack_timer & 4u) ? SN_FRAME_SLIDE : SN_FRAME_SLIDE1;
        return;
    }
    if (p->attack_kind == SN_ATK_SOMERSAULT) {
        p->anim_frame = (p->attack_timer & 4u) ? SN_FRAME_SOMERSAULT : SN_FRAME_SOMERSAULT1;
        return;
    }
    if (p->attack_kind == SN_ATK_AIRDASH) {
        /* SA1 CHARSTATE_AIR_DASH (anim 49 v0): forward mid-air dash burst */
        p->anim_frame = (p->attack_timer & 2u) ? SN_FRAME_AIRDASH1 : SN_FRAME_AIRDASH;
        return;
    }
    if (p->attack_kind == SN_ATK_ROLL || p->attack_kind == SN_ATK_INSTASHIELD) {
        /* Retail SonicN 0x100C864C Insta-Shield & Stage-1 Ground Roll: fast spin ball */
        p->anim_accum = (sn_u16)(p->anim_accum + 0x00C0u);
        p->anim_frame = (sn_u8)(SN_FRAME_SPIN0 + ((p->anim_accum >> 8) & 3u));
        return;
    }

    if (p->spindashing) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0080u);
        p->anim_frame = ((p->anim_accum >> 8) & 1u) ? SN_FRAME_SPINDASH1 : SN_FRAME_SPINDASH;
        return;
    }

    if (p->grinding && !p->in_air) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0040u);
        p->anim_frame = ((p->anim_accum >> 8) & 1u) ? SN_FRAME_GRIND1 : SN_FRAME_GRIND;
        return;
    }

    if (p->rolling) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0080u + (abs_spd >> 2));
        p->anim_frame = (sn_u8)(SN_FRAME_SPIN0 + ((p->anim_accum >> 8) & 3u));
        return;
    }

    if (p->skidding) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0040u);
        p->anim_frame = ((p->anim_accum >> 8) & 1u) ? SN_FRAME_SKID1 : SN_FRAME_SKID;
        return;
    }

    if (p->halfpipe_mode != 0u && p->halfpipe_stage != 0u) {
        update_anim_halfpipe(p, abs_spd);
        return;
    }

    if (p->in_air && p->halfpipe_mode == 0u) {
        update_anim_in_air(p);
        return;
    }

    if ((p->ground_mode == 3u && p->rotation >= 0xA0u && p->rotation <= 0xD0u) ||
        (p->ground_mode == 1u && p->rotation >= 0x30u && p->rotation < 0x60u)) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0060u + (abs_spd >> 3));
        p->anim_frame = (sn_u8)(SN_FRAME_WALL_RUN0 + ((p->anim_accum >> 8) & 3u));
        return;
    }

    if (p->crouching) {
        p->anim_frame = SN_FRAME_CROUCH;
        return;
    }
    if (p->looking_up) {
        p->anim_frame = SN_FRAME_LOOKUP;
        return;
    }
    if (p->pushing) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0030u);
        p->anim_frame = ((p->anim_accum >> 8) & 1u) ? SN_FRAME_PUSH1 : SN_FRAME_PUSH0;
        return;
    }
    if (p->balancing != 0u) {
        sn_u8 bf;
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0030u);
        if (p->balancing == 1u) {
            bf = ((p->anim_accum >> 8) & 1u) ? SN_FRAME_BALANCE_FWD1 : SN_FRAME_BALANCE_FWD0;
        } else {
            bf = ((p->anim_accum >> 8) & 1u) ? SN_FRAME_BALANCE_BWD1 : SN_FRAME_BALANCE_BWD0;
        }
        p->anim_frame = bf;
        return;
    }

    if (abs_spd < 0x0028u) {
        update_anim_idle(p);
        return;
    }

    p->idle_timer = 0u;
    /* Retail SonicN 0x100BCE7C: switches Run -> Peelout/Dash at maxSpeed (0x0480) */
    if (abs_spd >= 0x0480u) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0078u + (abs_spd >> 3));
        p->anim_frame = (sn_u8)(SN_FRAME_PEELOUT0 + ((p->anim_accum >> 8) & 3u));
    } else if (abs_spd >= 0x0280u) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0060u + (abs_spd >> 3));
        p->anim_frame = (sn_u8)(SN_FRAME_RUN0 + ((p->anim_accum >> 8) & 3u));
    } else {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0040u + (abs_spd >> 3));
        p->anim_frame = (sn_u8)(SN_FRAME_WALK0 + ((p->anim_accum >> 8) & 7u));
    }
}

/* Script-extracted spindash release tables (tools/extract_player_tables.py, SA1==SonicN) */
static sn_s16 spindash_release_speed(sn_s16 charge, sn_u8 has_shoes) {
    sn_s16 idx = (sn_s16)(charge >> 8);
    if (idx < 0) idx = 0;
    if (idx > 8) idx = 8;
    return has_shoes ? k_sn_spindash_shoes[idx] : k_sn_spindash_norm[idx];
}

/* Pure slope-gravity and brake helpers shared with src/reimpl/reimpl_player.c */
sn_s16 sn_player_slope_gravity_stand_k(sn_s16 qSpeedGround, sn_u8 rotation, sn_s16 k) {
    sn_u8 r = (sn_u8)(rotation + 0x60u);
    sn_s16 sin_r;
    if (r > 0xBFu) {
        return qSpeedGround;
    }
    sin_r = SN_SIN_24_8(rotation);
    return (sn_s16)(qSpeedGround + (sn_s16)((sin_r * k) >> 5));
}

sn_s16 sn_player_slope_gravity_roll(sn_s16 qSpeedGround, sn_u8 rotation) {
    sn_u8 r = (sn_u8)(rotation + 0x60u);
    sn_s16 sin_r;
    sn_s16 raw;
    sn_s16 down;
    sn_s16 up;
    sn_s16 slope_acc;
    if (r > 0xBFu || qSpeedGround == 0) {
        return qSpeedGround;
    }
    sin_r = SN_SIN_24_8(rotation);
    raw = (sn_s16)(sin_r * 60);
    down = (sn_s16)(raw >> 8);
    up = (sn_s16)(raw >> 10);
    if (qSpeedGround <= 0) {
        slope_acc = (down >= 0) ? (sn_s16)(down >> 2) : down;
    } else {
        slope_acc = (down <= 0) ? up : down;
    }
    return (sn_s16)(qSpeedGround + slope_acc);
}

void sn_player_brake_left(sn_s16 *qSpeedGround, sn_u32 *moveState) {
    sn_s16 gs = *qSpeedGround;
    if (gs <= 0) {
        *moveState |= 1u;
    } else {
        gs = (sn_s16)(gs - 0x18);
        if (gs < 0) gs = (sn_s16)(-0x60);
        *qSpeedGround = gs;
    }
}

void sn_player_brake_right(sn_s16 *qSpeedGround, sn_u32 *moveState) {
    sn_s16 gs = *qSpeedGround;
    if (gs >= 0) {
        *moveState &= ~1u;
    } else {
        gs = (sn_s16)(gs + 0x18);
        if (gs > 0) gs = 0x60;
        *qSpeedGround = gs;
    }
}

/* ref: sa2-main SA1 player.c (stand k=3) and sonicn.app 0x100B95EC (rolling asymmetric slope gravity) */
static void apply_slope_gravity(SnPlayerState *p, sn_u8 pad_held) {
    sn_u8 r;
    sn_s16 next_gs;
    (void)pad_held;
    if (p->rotation == 0u) {
        return;
    }
    r = (sn_u8)(p->rotation + 0x60u);
    if (r >= 0xC0u) {
        return; /* ceiling quadrant 0x60..0x9F */
    }
    if (p->qSpeedGround == 0) {
        return;
    }
    if (p->rolling) {
        next_gs = sn_player_slope_gravity_roll(p->qSpeedGround, p->rotation);
    } else {
        next_gs = sn_player_slope_gravity_stand_k(p->qSpeedGround, p->rotation, 3);
    }
    /* SA1 sub_8029CE0 / sub_8029D14: no 0x0C00 cap on downhill slope gravity (only +/-0x0F00 stage cap) */
    p->qSpeedGround = clamp_s16((sn_s32)next_gs, -0x0F00, 0x0F00);
}

/* SA1 player_controls.c sub_804D13C: 11-frame rolling D-pad held & pressed history */
static void record_dpad_history(SnPlayerState *p, sn_u8 dpad_held) {
    sn_u8 i;
    sn_u8 h = (sn_u8)(dpad_held & (SN_IN_UP | SN_IN_DOWN | SN_IN_LEFT | SN_IN_RIGHT));
    for (i = 10u; i > 0u; --i) {
        p->dpad_hist_held[i] = p->dpad_hist_held[i - 1u];
        p->dpad_hist_press[i] = p->dpad_hist_press[i - 1u];
    }
    p->dpad_hist_held[0] = h;
    p->dpad_hist_press[0] = (sn_u8)(h & (sn_u8)(~p->dpad_hist_held[1]));
}

/* SA1 player_controls.c GetAirDashDirection(10): double-tap Left or Right
 * within 5..10 frames with no other D-pad direction held in between. */
static sn_s8 get_air_dash_dir(const SnPlayerState *p) {
    sn_u8 chk = (sn_u8)(p->dpad_hist_press[0] & (SN_IN_LEFT | SN_IN_RIGHT));
    sn_u8 i;
    if (chk == SN_IN_LEFT) {
        for (i = 0u; i < 10u; ++i) {
            if ((p->dpad_hist_held[i] & (SN_IN_UP | SN_IN_DOWN | SN_IN_RIGHT)) != 0u) {
                return 0;
            }
            if (i >= 4u && (p->dpad_hist_press[i + 1u] & SN_IN_LEFT) != 0u) {
                return -1;
            }
        }
    } else if (chk == SN_IN_RIGHT) {
        for (i = 0u; i < 10u; ++i) {
            if ((p->dpad_hist_held[i] & (SN_IN_UP | SN_IN_DOWN | SN_IN_LEFT)) != 0u) {
                return 0;
            }
            if (i >= 4u && (p->dpad_hist_press[i + 1u] & SN_IN_RIGHT) != 0u) {
                return 1;
            }
        }
    }
    return 0;
}

/* Knuckles SA1 3-stage ground combo (player_knuckles.c sub_8048ADC / sub_8048B38 / sub_8048C3C):
 *   Stage 1 (A): Punch 1, qSpeedGround += +/-Q(3.0), decel 96/256 (14f, anim 249 v0)
 *   Stage 2 (A queued): Punch 2, qSpeedGround += +/-Q(3.0), decel 96/256 (16f, anim 249 v1)
 *   Stage 3 (A queued): Rising Uppercut, qSpeedGround += +/-Q(3.0) then airborne
 *                       vx += +/-Q(2.0), vy = -Q(2.0) (-Q(1.0) underwater) (24f, anim 250 v1) */
static sn_u8 knux_step_ground_combo(SnPlayerState *p, sn_u8 pad_pressed, sn_u8 atk_mask) {
    sn_s16 dec = 0x0060;
    if (p->combo_stage == 0u) {
        if (!p->spindashing && !p->rolling && p->ground_mode == 0u &&
            (p->rotation <= 0x3Fu || p->rotation >= 0xC1u) && (pad_pressed & atk_mask)) {
            sn_s16 imp = p->facing_left ? -0x0300 : 0x0300;
            p->combo_stage = 1u;
            p->combo_next = 0u;
            p->attack_kind = SN_ATK_KNUX_PUNCH1;
            p->attack_timer = 14u;
            p->qSpeedGround = clamp_s16((sn_s32)p->qSpeedGround + (sn_s32)imp, -PHYS_MAX_SPEED, PHYS_MAX_SPEED);
            sn_sfx_play(SN_SFX_ATTACK);
            return 1u;
        }
        return 0u;
    }

    if (p->qSpeedGround > dec) p->qSpeedGround = (sn_s16)(p->qSpeedGround - dec);
    else if (p->qSpeedGround < -dec) p->qSpeedGround = (sn_s16)(p->qSpeedGround + dec);
    else p->qSpeedGround = 0;

    if (p->combo_stage == 1u || p->combo_stage == 2u) {
        if (pad_pressed & atk_mask) {
            p->combo_next = 1u;
        }
        if (p->attack_timer == 0u) {
            if (p->combo_next != 0u) {
                p->combo_next = 0u;
                if (p->combo_stage == 1u) {
                    sn_s16 imp = p->facing_left ? -0x0300 : 0x0300;
                    p->combo_stage = 2u;
                    p->attack_kind = SN_ATK_KNUX_PUNCH2;
                    p->attack_timer = 16u;
                    p->qSpeedGround = clamp_s16((sn_s32)p->qSpeedGround + (sn_s32)imp, -PHYS_MAX_SPEED, PHYS_MAX_SPEED);
                    sn_sfx_play(SN_SFX_ATTACK);
                    return 1u;
                } else {
                    /* Stage 3: Rising Uppercut (player.c:6295 + sub_8048B38) */
                    sn_s16 p2_imp = p->facing_left ? -0x0300 : 0x0300;
                    sn_s16 ux = p->facing_left ? -0x0200 : 0x0200;
                    sn_s16 uy = p->underwater ? -0x0100 : -0x0200;
                    sn_s16 gs_next = clamp_s16((sn_s32)p->qSpeedGround + (sn_s32)p2_imp, -PHYS_MAX_SPEED, PHYS_MAX_SPEED);
                    p->combo_stage = 0u;
                    p->attack_kind = SN_ATK_KNUX_UPPERCUT;
                    p->attack_timer = 24u;
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->rolling = 0u;
                    p->on_platform = 0u;
                    p->pushing = 0u;
                    p->qSpeedGround = gs_next;
                    p->qSpeedAirX = clamp_s16((sn_s32)gs_next + (sn_s32)ux, -PHYS_MAX_SPEED, PHYS_MAX_SPEED);
                    p->qSpeedAirY = uy;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    sn_sfx_play(SN_SFX_JUMP);
                    return 2u;
                }
            } else {
                p->combo_stage = 0u;
                p->combo_next = 0u;
                p->attack_kind = SN_ATK_NONE;
                p->qSpeedGround = 0;
                return 0u;
            }
        }
        return 1u;
    }

    p->combo_stage = 0u;
    p->combo_next = 0u;
    p->attack_kind = SN_ATK_NONE;
    return 0u;
}

/* Tails SA1 Ground Tail Swipe (player_tails.c Player_Tails_8047B04 / sub_80480C4 / sub_8048110):
 *   Trigger: grounded, !spindashing, !rolling, !pushing, flat/gentle floor, Attack pressed.
 *   Startup frame (combo_stage 0 -> 1): returns 3u so caller skips same-frame ground integration
 *   (matching sub_8047E94_inline).
 *   Active frames (combo_stage == 1, 30f): slope gravity + decel >> 1 toward 0, no jump-cancel. */
static sn_u8 tails_step_ground_attack(SnPlayerState *p, sn_u8 pad_held, sn_u8 pad_pressed,
                                      sn_u8 atk_mask, sn_s16 decel) {
    if (p->combo_stage == 0u) {
        if (!p->spindashing && !p->rolling && !p->pushing && p->ground_mode == 0u &&
            (p->rotation <= 0x3Fu || p->rotation >= 0xC1u) && (pad_pressed & atk_mask)) {
            p->combo_stage = 1u;
            p->combo_next = 0u;
            p->attack_kind = SN_ATK_TAILS_SWIPE;
            p->attack_timer = 30u;
            sn_sfx_play(SN_SFX_ATTACK);
            return 3u;
        }
        return 0u;
    }

    /* SA1 sub_8047E94_inline: slope gravity runs BEFORE Player_Tails_8047B04 (decel >> 1) */
    apply_slope_gravity(p, pad_held);
    {
        sn_s16 half_dec = (sn_s16)(decel >> 1);
        if (p->qSpeedGround > 0) {
            p->qSpeedGround = (sn_s16)(p->qSpeedGround - half_dec);
            if (p->qSpeedGround < 0) p->qSpeedGround = 0;
        } else if (p->qSpeedGround < 0) {
            p->qSpeedGround = (sn_s16)(p->qSpeedGround + half_dec);
            if (p->qSpeedGround > 0) p->qSpeedGround = 0;
        }
    }

    if (p->attack_timer == 0u) {
        p->combo_stage = 0u;
        p->combo_next = 0u;
        p->attack_kind = SN_ATK_NONE;
        p->enemy_chain = 0u;
    }
    return 1u;
}

/* SA1 player_tails.c Player_Tails_InitFlying */
static void tails_init_flying(SnPlayerState *p) {
    if (p->rolling) {
        p->rolling = 0u;
        change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
    }
    p->air_roll_lock = 0u;
    p->spring_state = 0u;
    p->attack_kind = SN_ATK_NONE;
    p->attack_timer = 0u;
    p->tails_fly_state = 1u;
    p->tails_fly_timer = 240u; /* SA1 TIME(0, 4) = 240; ticks on odd frames -> 480f = 8.0s */
    p->tails_turn_timer = 0u;
    if (!p->underwater) {
        sn_sfx_play(SN_SFX_ATTACK);
    }
}

/* SA1 player_tails.c Player_Tails_8047A3C + Player_Tails_8047990 */
static void tails_step_flying_vertical(SnPlayerState *p, sn_u8 pad_held, sn_u8 pad_pressed, sn_u8 jump_mask) {
    if ((p->timer_sub & 1u) != 0u && p->tails_fly_timer > 0u) {
        p->tails_fly_timer--;
    }

    if (p->tails_fly_state != 1u) {
        if (p->qSpeedAirY >= -0x00C0) {
            p->qSpeedAirY = (sn_s16)(p->qSpeedAirY - 0x0018);
            p->tails_fly_state++;
            if (p->tails_fly_state >= 32u) {
                p->tails_fly_state = 1u;
            }
        } else {
            p->tails_fly_state = 1u;
        }
    } else {
        if ((pad_pressed & jump_mask) && p->qSpeedAirY >= -0x00C0 && p->tails_fly_timer != 0u) {
            p->tails_fly_state = 2u;
        }
        p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + 0x0008);
    }

    if (p->qWorldY < SN_Q((sn_s32)p->cam.min_y)) {
        p->qWorldY = SN_Q((sn_s32)p->cam.min_y);
        if (p->qSpeedAirY < 0) {
            p->qSpeedAirY = 0;
        }
    }

    /* Track turn animation (CHARSTATE_54 / CHARSTATE_58) */
    if (p->tails_fly_timer == 0u) {
        p->tails_turn_timer = 0u;
    } else if (((pad_held & SN_IN_LEFT) && !p->facing_left) ||
               ((pad_held & SN_IN_RIGHT) && p->facing_left)) {
        p->tails_turn_timer = 2u;
    } else if (p->tails_turn_timer > 0u) {
        p->tails_turn_timer--;
    }
}

/* Amy SA1 Ground Hammer Attack (CHARSTATE_87/88) & Hammer Jump (CHARSTATE_86).
 * Source: sa2-main/src/game/sa1/stage/player_amy.c Player_Amy_8049370 & Player_Amy_80494E8.
 * Returns: 0=normal ground, 1=active swing/skid, 3=skip ground integration this frame, 4=Hammer Jump takeoff. */
static sn_u8 amy_step_ground_attack(SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 pad_held,
                                    sn_u8 pad_pressed, sn_u8 atk_mask, sn_u8 grav_inv) {
    if (p->combo_stage == 0u) {
        if (!p->spindashing && !p->rolling && (pad_pressed & atk_mask)) {
            if (!(pad_held & SN_IN_DOWN)) {
                /* Ground Hammer 1 (CHARSTATE_87, aid 348, 28f) */
                if (!p->pushing && p->ground_mode == 0u &&
                    (p->rotation <= 0x3Fu || p->rotation >= 0xC1u)) {
                    p->combo_stage = 1u;
                    p->combo_next = 0u;
                    p->attack_kind = SN_ATK_AMY_HAMMER1;
                    p->attack_timer = 28u;
                    sn_sfx_play(SN_SFX_ATTACK);
                    return 3u;
                }
                return 0u;
            } else {
                /* Hammer Jump (CHARSTATE_86, aid 373): Q(6.0) land / Q(3.375) water */
                SnPlayerProbeBox cbox;
                sn_u8 crot[1];
                sn_s32 cdist;
                sn_s16 qspd;
                sn_u8 jrot;
                fill_probe_box(p, &cbox);
                cdist = grav_inv ? sn_player_probe_floor(tctx, &cbox, grav_inv, crot, (sn_s32 *)0)
                                 : sn_player_probe_ceil(tctx, &cbox, grav_inv, crot, (sn_s32 *)0);
                if (cdist < 4 && cdist > -16) {
                    return 0u;
                }
                qspd = p->underwater ? 0x0360 : 0x0600;
                jrot = (sn_u8)(p->rotation - 64u);
                p->qSpeedAirX = (sn_s16)(p->qSpeedAirX + SN_MUL_S16_SHR8(qspd, SN_COS_24_8(jrot)));
                p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + SN_MUL_S16_SHR8(qspd, SN_SIN_24_8(jrot)));
                p->in_air = 1u;
                p->jumping = 1u;
                p->rolling = 0u;
                p->pushing = 0u;
                p->crouching = 0u;
                p->spring_state = 0u;
                p->ground_mode = 0u;
                p->amy_air_mode = SN_AMY_AIR_HAMMER_JUMP;
                p->amy_step_stage = 0u;
                p->anim_accum = 0u;
                sn_sfx_play(SN_SFX_JUMP);
                return 4u;
            }
        }
        return 0u;
    }

    /* Active ground hammer swing (CHARSTATE_87/88) or Step Skid recovery (CHARSTATE_93) */
    if (p->attack_kind == SN_ATK_AMY_HAMMER1 && p->combo_stage == 1u &&
        !p->pushing && (p->rotation <= 0x3Fu || p->rotation >= 0xC1u) &&
        p->combo_next == 0u && (pad_pressed & atk_mask)) {
        p->combo_next = 1u;
    }

    apply_slope_gravity(p, pad_held);
    if (p->qSpeedGround > 0) {
        p->qSpeedGround = (sn_s16)(p->qSpeedGround - 0x0060);
        if (p->qSpeedGround < 0) p->qSpeedGround = 0;
    } else if (p->qSpeedGround < 0) {
        p->qSpeedGround = (sn_s16)(p->qSpeedGround + 0x0060);
        if (p->qSpeedGround > 0) p->qSpeedGround = 0;
    }

    if (p->attack_timer == 0u) {
        if (p->attack_kind == SN_ATK_AMY_HAMMER1 && p->combo_next != 0u) {
            /* Chain into Ground Hammer Combo 2 (CHARSTATE_88, aid 353, 40f, +/- Q(3.0) lunge) */
            sn_s16 lunge = p->facing_left ? -0x0300 : 0x0300;
            p->combo_next = 0u;
            p->combo_stage = 2u;
            p->attack_kind = SN_ATK_AMY_HAMMER2;
            p->attack_timer = 40u;
            p->qSpeedGround = (sn_s16)(p->qSpeedGround + lunge);
            sn_sfx_play(SN_SFX_ATTACK);
            return 3u;
        }
        p->combo_stage = 0u;
        p->combo_next = 0u;
        p->attack_kind = SN_ATK_NONE;
        p->enemy_chain = 0u;
        return 1u;
    }
    return 1u;
}

static void resolve_wall_collision(SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 pad_held);

/* Amy SA1 Giant Step Slide airborne/floor phase (player_amy.c Player_Amy_80495F0 cases 1 & 2).
 * Runs when amy_air_mode == SN_AMY_AIR_GSTEP && amy_step_stage != 0. */
static void amy_step_gstep_slide(SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 pad_held, sn_u8 grav_inv) {
    SnPlayerProbeBox box;
    sn_u8 rot[1];
    sn_s32 dist;
    sn_s16 grav;
    sn_s32 min_x;
    sn_s32 max_x;

    /* SA1 Player_Amy_80495F0 skips Player_AirInputControls (no air steering or rising air drag) */
    p->qWorldX += (sn_s32)p->qSpeedAirX;
    if (grav_inv) p->qWorldY -= (sn_s32)p->qSpeedAirY;
    else          p->qWorldY += (sn_s32)p->qSpeedAirY;
    grav = p->underwater ? PHYS_UW_GRAVITY : PHYS_GRAVITY;
    p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + grav);

    /* World bounds clamp */
    min_x = SN_Q(0);
    max_x = SN_Q((sn_s32)tctx->map->px_width - 16);
    if (p->qWorldX < min_x) { p->qWorldX = min_x; p->qSpeedAirX = 0; }
    if (p->qWorldX > max_x) { p->qWorldX = max_x; p->qSpeedAirX = 0; }

    resolve_wall_collision(p, tctx, pad_held);

    if (p->amy_step_stage == 1u) {
        /* Case 1: waiting for floor touchdown (sub_8022838 clears af.flags bit 1) */
        sn_u8 landed = 0u;
        if (p->on_platform) {
            landed = 1u;
            p->qSpeedAirY = 0;
        } else if (p->qSpeedAirY >= 0) {
            fill_probe_box(p, &box);
            dist = grav_inv ? sn_player_probe_ceil(tctx, &box, grav_inv, rot, (sn_s32 *)0)
                            : sn_player_probe_floor(tctx, &box, grav_inv, rot, (sn_s32 *)0);
            if (dist <= 0 && dist >= -24) {
                p->qWorldY = grav_inv ? (p->qWorldY - SN_Q(dist)) : (p->qWorldY + SN_Q(dist));
                p->rotation = rot[0];
                p->qSpeedAirY = 0;
                landed = 1u;
            }
        }
        if (landed) {
            sn_s16 min_spd = p->underwater ? 0x0140 : 0x0200;
            sn_s16 vx = p->qSpeedAirX;
            if (p->facing_left) {
                sn_s16 av = (sn_s16)(-vx);
                if (av < min_spd) av = min_spd;
                vx = (sn_s16)(-av);
            } else {
                if (vx < min_spd) vx = min_spd;
            }
            p->qSpeedAirX = vx;
            p->qSpeedGround = vx;
            p->amy_step_stage = 2u;
            sn_sfx_play(SN_SFX_ATTACK);
        }
    } else {
        /* Case 2: ground slide decelerating Q(24/256) per frame (keeps in_air=1 until stop) */
        sn_u8 stopped = 0u;
        p->qSpeedAirY = 0;
        if (p->qSpeedAirX <= 0) {
            p->qSpeedAirX = (sn_s16)(p->qSpeedAirX + 0x0018);
            if (p->qSpeedAirX >= 0) stopped = 1u;
        } else {
            p->qSpeedAirX = (sn_s16)(p->qSpeedAirX - 0x0018);
            if (p->qSpeedAirX <= 0) stopped = 1u;
        }
        if (stopped) {
            p->qSpeedGround = 0;
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0;
            p->in_air = 0u;
            p->jumping = 0u;
            p->pushing = 0u;
            p->rolling = 0u;
            p->enemy_chain = 0u;
            p->amy_air_mode = SN_AMY_AIR_NONE;
            p->amy_step_stage = 0u;
            p->control_lock = 15u;
            p->combo_stage = 1u;
            p->combo_next = 0u;
            p->attack_kind = SN_ATK_AMY_STEP_SKID;
            p->attack_timer = 42u;
            update_animation(p);
            return;
        }
        if (!p->on_platform) {
            fill_probe_box(p, &box);
            dist = grav_inv ? sn_player_probe_ceil(tctx, &box, grav_inv, rot, (sn_s32 *)0)
                            : sn_player_probe_floor(tctx, &box, grav_inv, rot, (sn_s32 *)0);
            if (dist < 7 && dist >= -16) {
                p->qWorldY = grav_inv ? (p->qWorldY - SN_Q(dist)) : (p->qWorldY + SN_Q(dist));
                p->rotation = rot[0];
            } else {
                p->amy_step_stage = 1u;
            }
        }
    }
    update_animation(p);
}

/* SA1 player_knuckles.c Player_Knuckles_InitGlide */
static void knux_init_glide(SnPlayerState *p) {
    sn_s16 gspd = p->underwater ? 0x0180 : 0x0300;
    p->rolling = 0u;
    p->air_roll_lock = 0u;
    p->jumping = 0u;
    p->spring_state = 0u;
    p->attack_kind = SN_ATK_NONE;
    p->attack_timer = 0u;
    change_shift_offsets(p, PHYS_OFF_X, 6);
    p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + 0x0180);
    if (p->qSpeedAirY < 0) {
        p->qSpeedAirY = 0;
    }
    if (p->facing_left) {
        p->qSpeedGround = (sn_s16)(-gspd);
        p->qSpeedAirX = p->qSpeedGround;
        p->knux_shift = (sn_s8)-128;
    } else {
        p->qSpeedGround = gspd;
        p->qSpeedAirX = p->qSpeedGround;
        p->knux_shift = 0;
    }
    p->rotation = 0u;
    p->ground_mode = 0u;
    p->knux_state = SN_KNUX_GLIDE;
    p->knux_timer = 0u;
    p->knux_flags = 0x02u;
    sn_sfx_play(SN_SFX_ATTACK);
}

/* SA1 player_knuckles.c sub_8048650 wall contact probe for climb */
static sn_s32 knux_climb_wall_probe(SnPlayerState *p, SnTerrainCtx *tctx, sn_s16 y_off) {
    sn_u8 rot[1];
    sn_s16 wx;
    sn_s16 wy;
    sn_s8 ox = p->off_x ? p->off_x : PHYS_OFF_X;
    rot[0] = 0u;
    wy = (sn_s16)((p->qWorldY >> 8) + y_off);
    if (p->facing_left) {
        wx = (sn_s16)((p->qWorldX >> 8) - 2 - (sn_s16)ox);
        return sn_coll_raycast_3tile_rot(tctx, (sn_s32)wx, (sn_s32)wy, (sn_u32)p->layer, -8, rot, SN_PROBE_HEIGHT_X_ROT);
    } else {
        wx = (sn_s16)((p->qWorldX >> 8) + 2 + (sn_s16)ox);
        return sn_coll_raycast_3tile_rot(tctx, (sn_s32)wx, (sn_s32)wy, (sn_u32)p->layer, 8, rot, SN_PROBE_HEIGHT_X_ROT);
    }
}

/* Clamp world bounds during Knuckles special states (matches sn_player_step_after_cam) */
static sn_u8 knux_clamp_bounds(SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 grav_inv) {
    sn_s32 min_x = SN_Q(0);
    sn_s32 max_x = SN_Q((sn_s32)tctx->map->px_width - 16);
    sn_s32 max_y;
    if (p->cam_lock_active) {
        sn_s32 lock_min = SN_Q((sn_s32)p->cam_lock_x + 12);
        sn_s32 lock_max = SN_Q((sn_s32)p->cam_lock_x + SN_VIRT_W - 12);
        if (lock_min > min_x) min_x = lock_min;
        if (lock_max < max_x) max_x = lock_max;
    } else {
        if (p->cam.min_x > 0) min_x = SN_Q((sn_s32)p->cam.min_x);
        if (p->cam.max_x > 0 && p->cam.max_x < (sn_s16)tctx->map->px_width) {
            sn_s32 cmax = SN_Q((sn_s32)p->cam.max_x);
            max_x = cmax - 1L;
        }
    }
    max_y = SN_Q((sn_s32)p->cam.max_y) - 1;
    if (p->qWorldX < min_x) { p->qWorldX = min_x; p->qSpeedAirX = 0; p->qSpeedGround = 0; }
    if (p->qWorldX > max_x) { p->qWorldX = max_x; p->qSpeedAirX = 0; p->qSpeedGround = 0; }
    if (grav_inv) {
        if (p->qWorldY <= SN_Q((sn_s32)p->cam.min_y)) {
            p->dead_timer = 1u;
            return 1u;
        }
    } else {
        if (p->qWorldY < SN_Q(24)) { p->qWorldY = SN_Q(24); if (p->qSpeedAirY < 0) p->qSpeedAirY = 0; }
        if (p->qWorldY >= max_y) {
            p->dead_timer = 1u;
            return 1u;
        }
    }
    return 0u;
}

static void resolve_wall_collision(SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 pad_held);

/* SA1 player_knuckles.c Glide, Glide Drop, Glide Slide, Wall Climb, Ledge Pull-Up, Land Rec, and Swim Float */
static void knux_step_ability(SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 pad_held, sn_u8 pad_pressed,
                              sn_u8 jump_mask, sn_s16 top_spd, sn_s16 air_accel, sn_u8 grav_inv) {
    SnPlayerProbeBox box;
    sn_u8  rot[1];
    sn_s32 dist;
    sn_u8  ks = p->knux_state;

    rot[0] = 0u;

    if (ks == SN_KNUX_GLIDE) {
        /* SA1 sub_8048980 speed & steer */
        sn_s16 gs = (p->qSpeedGround < 0) ? (sn_s16)(-p->qSpeedGround) : p->qSpeedGround;
        sn_s8  shift = p->knux_shift;
        sn_u8  wall_hit = 0u;

        if (gs < 0x0300) {
            gs = (sn_s16)(gs + 6);
        } else if (gs < 0x1200 && ((shift & 0x7F) == 0)) {
            gs = (sn_s16)(gs + (p->speed_timer > 0u ? 9 : 3));
        }
        if (p->underwater && gs > 0x0300) {
            gs = (sn_s16)(gs - (p->speed_timer > 0u ? 12 : 9));
            if (gs < 0x0300) gs = 0x0300;
        }
        if (((sn_s8)((sn_u8)shift + 0x40u)) <= 0) {
            p->qSpeedGround = (sn_s16)(-gs);
        } else {
            p->qSpeedGround = gs;
        }

        if (pad_held & SN_IN_LEFT) {
            if ((sn_u8)shift != 0x80u) {
                if (shift < 0) shift = (sn_s8)(-shift);
                shift = (sn_s8)(shift + 2);
            }
        } else if (pad_held & SN_IN_RIGHT) {
            if (shift != 0) {
                if (shift > 0) shift = (sn_s8)(-shift);
                shift = (sn_s8)(shift + 2);
            }
        } else if ((shift & 0x7F) != 0) {
            shift = (sn_s8)(shift + 2);
        }
        p->knux_shift = shift;
        p->qSpeedAirX = SN_MUL_S16_SHR8(gs, SN_COS_24_8((sn_u8)shift));

        if (p->qSpeedAirY < 0x0080) {
            p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + 0x0018);
        } else {
            p->qSpeedAirY = (sn_s16)(p->qSpeedAirY - 0x0018);
        }

        if ((shift & 0x7F) == 0) {
            p->facing_left = ((sn_u8)shift == 0x80u) ? 1u : 0u;
        } else {
            p->facing_left = 0u;
        }

        if (p->on_platform != 0u) {
            p->rotation = 0u;
            p->ground_mode = 0u;
            p->qSpeedAirY = 0;
            p->facing_left = (p->qSpeedAirX <= 0) ? 1u : 0u;
            p->knux_state = SN_KNUX_GLIDE_SLIDE;
            sn_sfx_play(SN_SFX_ATTACK);
            update_animation(p);
            return;
        }

        p->qWorldX += (sn_s32)p->qSpeedAirX;
        if (grav_inv) p->qWorldY -= (sn_s32)p->qSpeedAirY;
        else          p->qWorldY += (sn_s32)p->qSpeedAirY;
        if (knux_clamp_bounds(p, tctx, grav_inv)) return;

        /* Glide wall probes (SA1 sub_80223BC) */
        fill_probe_box(p, &box);
        box.offY = 0;
        box.offX = (sn_s8)((p->off_x ? p->off_x : PHYS_OFF_X) + 1);
        dist = sn_player_probe_left(tctx, &box, grav_inv, rot, (sn_s32 *)0);
        if (dist <= 0 && dist > -20) {
            p->qWorldX -= SN_Q(dist);
            p->qSpeedAirX = 0;
            if (((sn_s8)((sn_u8)shift + 0x40u)) <= 0) {
                wall_hit = 1u;
                p->facing_left = 1u;
            }
        }
        rot[0] = 0u;
        set_probe_box_x(&box, p->qWorldX);
        dist = sn_player_probe_right(tctx, &box, grav_inv, rot, (sn_s32 *)0);
        if (dist <= 0 && dist > -20) {
            p->qWorldX += SN_Q(dist);
            p->qSpeedAirX = 0;
            if (((sn_s8)((sn_u8)shift + 0x40u)) > 0) {
                wall_hit = 1u;
                p->facing_left = 0u;
            }
        }

        /* Glide floor probe */
        fill_probe_box(p, &box);
        dist = grav_inv ? sn_player_probe_ceil(tctx, &box, grav_inv, rot, (sn_s32 *)0)
                        : sn_player_probe_floor(tctx, &box, grav_inv, rot, (sn_s32 *)0);
        if (dist <= 0 && dist >= -20) {
            sn_u8 lrot = rot[0];
            p->qWorldY = grav_inv ? (p->qWorldY - SN_Q(dist)) : (p->qWorldY + SN_Q(dist));
            p->rotation = lrot;
            p->ground_mode = rot_to_mode(lrot);
            p->qSpeedAirY = 0;
            p->facing_left = (p->qSpeedAirX <= 0) ? 1u : 0u;
            if (((lrot + 0x20u) & 0xC0u) != 0u) {
                change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                p->in_air = 0u;
                p->knux_state = SN_KNUX_NONE;
            } else {
                p->knux_state = SN_KNUX_GLIDE_SLIDE;
                sn_sfx_play(SN_SFX_ATTACK);
            }
        } else if (wall_hit) {
            /* Grab wall if solid wall exists at chest height and not blocked below */
            sn_s32 w_mid = knux_climb_wall_probe(p, tctx, 0);
            if (w_mid <= 2 && w_mid > -16) {
                p->qSpeedGround = 0;
                p->qSpeedAirX = 0;
                p->qSpeedAirY = 0;
                p->knux_state = SN_KNUX_CLIMB;
                p->knux_timer = 6u;
                p->anim_accum = 0u;
                sn_sfx_play(SN_SFX_MENU_MOVE);
            } else {
                p->knux_state = SN_KNUX_GLIDE_DROP;
                change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
            }
        } else if (!(pad_held & jump_mask)) {
            /* Release Jump -> Glide Drop */
            p->facing_left = (p->qSpeedAirX < 0) ? 1u : (p->qSpeedAirX > 0 ? 0u : p->facing_left);
            p->qSpeedAirX = (sn_s16)(p->qSpeedAirX >> 2);
            change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
            p->knux_state = SN_KNUX_GLIDE_DROP;
        }
    } else if (ks == SN_KNUX_GLIDE_DROP) {
        /* SA1 sub_80484CC: air control + gravity until floor landing */
        sn_s16 grav = p->underwater ? PHYS_UW_GRAVITY : PHYS_GRAVITY;
        if (p->on_platform != 0u) {
            p->rotation = 0u;
            p->ground_mode = 0u;
            p->qSpeedGround = 0;
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0;
            change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
            p->in_air = 0u;
            p->enemy_chain = 0u;
            p->knux_state = SN_KNUX_LAND_REC;
            p->knux_timer = 15u;
            update_animation(p);
            return;
        }
        if (pad_held & SN_IN_RIGHT) {
            p->facing_left = 0u;
            if (p->qSpeedAirX < top_spd) {
                p->qSpeedAirX = (sn_s16)(p->qSpeedAirX + air_accel);
                if (p->qSpeedAirX > top_spd) p->qSpeedAirX = top_spd;
            }
        } else if (pad_held & SN_IN_LEFT) {
            p->facing_left = 1u;
            if (p->qSpeedAirX > -top_spd) {
                p->qSpeedAirX = (sn_s16)(p->qSpeedAirX - air_accel);
                if (p->qSpeedAirX < -top_spd) p->qSpeedAirX = (sn_s16)(-top_spd);
            }
        }
        p->qWorldX += (sn_s32)p->qSpeedAirX;
        if (grav_inv) p->qWorldY -= (sn_s32)p->qSpeedAirY;
        else          p->qWorldY += (sn_s32)p->qSpeedAirY;
        p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + grav);
        if (knux_clamp_bounds(p, tctx, grav_inv)) return;

        resolve_wall_collision(p, tctx, pad_held);
        fill_probe_box(p, &box);
        dist = grav_inv ? sn_player_probe_ceil(tctx, &box, grav_inv, rot, (sn_s32 *)0)
                        : sn_player_probe_floor(tctx, &box, grav_inv, rot, (sn_s32 *)0);
        if (dist <= 0 && dist >= -24) {
            p->qWorldY = grav_inv ? (p->qWorldY - SN_Q(dist)) : (p->qWorldY + SN_Q(dist));
            p->rotation = rot[0];
            p->ground_mode = rot_to_mode(rot[0]);
            p->qSpeedGround = 0;
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0;
            change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
            p->in_air = 0u;
            p->enemy_chain = 0u;
            if (((rot[0] + 0x20u) & 0xC0u) == 0u) {
                p->knux_state = SN_KNUX_LAND_REC;
                p->knux_timer = 15u;
            } else {
                p->knux_state = SN_KNUX_NONE;
            }
        }
    } else if (ks == SN_KNUX_GLIDE_SLIDE) {
        /* SA1 sub_80485CC: ground skid while Jump held, decel 24/256 */
        sn_u8 keep_slide = 0u;
        if (pad_held & jump_mask) {
            if (p->qSpeedAirX <= 0) {
                p->qSpeedAirX = (sn_s16)(p->qSpeedAirX + 0x0018);
                if (p->qSpeedAirX < 0) keep_slide = 1u;
            } else {
                p->qSpeedAirX = (sn_s16)(p->qSpeedAirX - 0x0018);
                if (p->qSpeedAirX > 0) keep_slide = 1u;
            }
        }
        if (keep_slide) {
            p->qWorldX += (sn_s32)p->qSpeedAirX;
            if (knux_clamp_bounds(p, tctx, grav_inv)) return;
            resolve_wall_collision(p, tctx, pad_held);
            fill_probe_box(p, &box);
            dist = grav_inv ? sn_player_probe_ceil(tctx, &box, grav_inv, rot, (sn_s32 *)0)
                            : sn_player_probe_floor(tctx, &box, grav_inv, rot, (sn_s32 *)0);
            if (dist < 12) {
                p->qWorldY = grav_inv ? (p->qWorldY - SN_Q(dist)) : (p->qWorldY + SN_Q(dist));
                p->rotation = rot[0];
                p->ground_mode = rot_to_mode(rot[0]);
            } else if (!p->on_platform) {
                change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                p->in_air = 1u;
                p->knux_state = SN_KNUX_GLIDE_DROP;
            }
        } else {
            p->qSpeedGround = 0;
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0;
            change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
            p->in_air = 0u;
            p->knux_state = SN_KNUX_LAND_REC;
            p->knux_timer = 15u;
        }
    } else if (ks == SN_KNUX_CLIMB) {
        /* SA1 sub_80486E8: wall climb up/down, ledge pull-up, and wall jump */
        sn_s16 cspd = p->underwater ? 0x0080 : 0x00C0;
        sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 6);
        if (p->speed_timer > 0u) cspd = (sn_s16)(cspd << 1);
        p->qSpeedGround = 0;
        p->qSpeedAirX = 0;
        p->qSpeedAirY = 0;
        if (p->knux_timer > 0u) {
            p->knux_timer--;
        }

        if (pad_pressed & jump_mask) {
            /* SA1 Wall Jump: vy = -Q(2.625), vx = +/-Q(3.0) away from wall */
            sn_u8 new_fl = (sn_u8)(p->facing_left ^ 1u);
            p->facing_left = new_fl;
            p->qSpeedAirY = -0x02A0;
            p->qSpeedAirX = new_fl ? -0x0300 : 0x0300;
            p->rolling = 1u;
            p->in_air = 1u;
            p->jumping = 1u;
            change_shift_offsets(p, PHYS_OFF_X, 9);
            p->knux_state = SN_KNUX_NONE;
            sn_sfx_play(SN_SFX_JUMP);
        } else if (pad_held & SN_IN_UP) {
            sn_s32 top_w = knux_climb_wall_probe(p, tctx, (sn_s16)(grav_inv ? oy : -oy));
            if (top_w > 2) {
                /* Top of wall reached -> 2-stage Ledge Pull-Up */
                p->knux_state = SN_KNUX_LEDGE_1;
                p->knux_timer = 10u;
                if (grav_inv) p->qWorldY += SN_Q((sn_s32)oy);
                else          p->qWorldY -= SN_Q((sn_s32)oy);
            } else if (top_w >= 0) {
                sn_s32 qy_probe = grav_inv ? (p->qWorldY + SN_Q(9)) : (p->qWorldY - SN_Q(9));
                fill_probe_box(p, &box);
                set_probe_box_y(&box, qy_probe);
                dist = grav_inv ? sn_player_probe_floor(tctx, &box, grav_inv, rot, (sn_s32 *)0)
                                : sn_player_probe_ceil(tctx, &box, grav_inv, rot, (sn_s32 *)0);
                if (dist >= 0) {
                    if (grav_inv) p->qWorldY += (sn_s32)cspd;
                    else          p->qWorldY -= (sn_s32)cspd;
                    p->anim_accum = (sn_u16)(p->anim_accum + 0x0034u);
                }
            }
        } else if (pad_held & SN_IN_DOWN) {
            sn_s32 bot_w = knux_climb_wall_probe(p, tctx, (sn_s16)(grav_inv ? -oy : oy));
            if (bot_w > 0) {
                change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                p->in_air = 1u;
                p->knux_state = SN_KNUX_GLIDE_DROP;
            } else {
                fill_probe_box(p, &box);
                dist = grav_inv ? sn_player_probe_ceil(tctx, &box, grav_inv, rot, (sn_s32 *)0)
                                : sn_player_probe_floor(tctx, &box, grav_inv, rot, (sn_s32 *)0);
                if (dist < 0) {
                    p->qWorldY = grav_inv ? (p->qWorldY - SN_Q(dist)) : (p->qWorldY + SN_Q(dist));
                    p->rotation = rot[0];
                    p->ground_mode = rot_to_mode(rot[0]);
                    change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                    p->in_air = 0u;
                    p->knux_state = SN_KNUX_NONE;
                } else {
                    if (grav_inv) p->qWorldY -= (sn_s32)cspd;
                    else          p->qWorldY += (sn_s32)cspd;
                    p->anim_accum = (sn_u16)(p->anim_accum + 0x0034u);
                }
            }
        } else {
            /* Idle on wall: verify wall still present */
            if (knux_climb_wall_probe(p, tctx, 0) > 2) {
                change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                p->in_air = 1u;
                p->knux_state = SN_KNUX_GLIDE_DROP;
            }
        }
        if (knux_clamp_bounds(p, tctx, grav_inv)) return;
    } else if (ks == SN_KNUX_LEDGE_1) {
        if (p->knux_timer > 0u) {
            p->knux_timer--;
        }
        if (p->knux_timer == 0u) {
            sn_s32 dx_step = p->facing_left ? -SN_Q(9) : SN_Q(9);
            p->qWorldX += dx_step;
            p->off_x = PHYS_OFF_X;
            p->off_y = PHYS_OFF_Y;
            if (grav_inv) p->qWorldY += SN_Q(14);
            else          p->qWorldY -= SN_Q(14);
            p->knux_state = SN_KNUX_LEDGE_2;
            p->knux_timer = 8u;
        }
    } else if (ks == SN_KNUX_LEDGE_2) {
        if (p->knux_timer > 0u) {
            p->knux_timer--;
        }
        if (p->knux_timer == 0u) {
            p->rotation = 0u;
            p->ground_mode = 0u;
            p->in_air = 0u;
            p->qSpeedGround = 0;
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0;
            p->knux_state = SN_KNUX_NONE;
        }
    } else if (ks == SN_KNUX_LAND_REC) {
        if (p->knux_timer > 0u) {
            p->knux_timer--;
        }
        if ((pad_pressed & jump_mask) != 0u) {
            sn_s16 jspd = p->underwater ? (sn_s16)(0 - (PHYS_UW_JUMP_SPEED)) : (sn_s16)(0 - (PHYS_JUMP_SPEED));
            p->qSpeedAirY = (sn_s16)(-jspd);
            p->in_air = 1u;
            p->jumping = 1u;
            p->rolling = 1u;
            change_shift_offsets(p, PHYS_OFF_X, 9);
            p->knux_state = SN_KNUX_NONE;
            p->knux_timer = 0u;
            sn_sfx_play(SN_SFX_JUMP);
        } else if (p->knux_timer == 0u) {
            p->knux_state = SN_KNUX_NONE;
        }
    } else if (ks == SN_KNUX_FLOAT) {
        /* SA1 player_knuckles.c:831-880, 964-975 (Player_Knuckles_SwimFloat_8048D74) */
        if ((pad_held & SN_IN_DOWN) || p->water_level <= 0) {
            p->knux_state = SN_KNUX_NONE;
        } else if (pad_pressed & jump_mask) {
            p->qSpeedAirY = -0x0150;
            p->rolling = 1u;
            p->jumping = 1u;
            change_shift_offsets(p, PHYS_OFF_X, 9);
            p->knux_state = SN_KNUX_NONE;
            sn_sfx_play(SN_SFX_JUMP);
        } else {
            if (pad_held & SN_IN_RIGHT) {
                p->facing_left = 0u;
                if (p->qSpeedAirX < top_spd) {
                    p->qSpeedAirX = (sn_s16)(p->qSpeedAirX + air_accel);
                    if (p->qSpeedAirX > top_spd) p->qSpeedAirX = top_spd;
                }
            } else if (pad_held & SN_IN_LEFT) {
                p->facing_left = 1u;
                if (p->qSpeedAirX > -top_spd) {
                    p->qSpeedAirX = (sn_s16)(p->qSpeedAirX - air_accel);
                    if (p->qSpeedAirX < -top_spd) p->qSpeedAirX = -top_spd;
                }
            }
            p->qWorldX += (sn_s32)p->qSpeedAirX;
            p->qWorldY += (sn_s32)p->qSpeedAirY;
            if (p->underwater) {
                p->qSpeedAirY = (sn_s16)(p->qSpeedAirY - 0x0018);
                if (p->qSpeedAirY < -0x0100) p->qSpeedAirY = -0x0100;
            }
            if (((sn_s16)(p->qWorldY >> 8) - 4) < p->water_level) {
                p->qWorldY = SN_Q((sn_s32)p->water_level + 4);
                p->qSpeedAirY = 0;
                p->underwater = 1u;
                p->air_timer = 0u;
            }
            p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + PHYS_UW_GRAVITY);
            if (knux_clamp_bounds(p, tctx, grav_inv)) return;
            resolve_wall_collision(p, tctx, pad_held);
            if (p->qSpeedAirY >= 0) {
                fill_probe_box(p, &box);
                dist = sn_player_probe_floor(tctx, &box, grav_inv, rot, (sn_s32 *)0);
                if (dist <= 0 && dist > -16) {
                    p->qWorldY += SN_Q(dist);
                    p->rotation = rot[0];
                    p->ground_mode = rot_to_mode(rot[0]);
                    p->qSpeedGround = p->qSpeedAirX;
                    p->qSpeedAirY = 0;
                    p->in_air = 0u;
                    p->knux_state = SN_KNUX_NONE;
                }
            }
        }
    }

    update_animation(p);
}

/* ref: sonicn.app (unverified) player_sonic.c 3-stage ground A combo:
 *   Stage 1 (A): Forward Roll +/-Q(2.0), decel 8/256
 *   Stage 2 (A): Somersault +/-Q(3.0), decel 8/256
 *   Stage 3 (A queued in Stage 2): Slide +/-Q(4.0), decel 32/256 until 0
 *   Backjump (B queued in Stage 2): vx = -vx, vy = -Q(4.875) curled jump */
static sn_u8 step_ground_combo(SnPlayerState *p, sn_u8 pad_pressed, sn_u8 atk_mask, sn_u8 jump_mask) {
    sn_s16 dec;
    if (p->combo_stage == 0u) {
        if (!p->spindashing && !p->rolling && p->ground_mode == 0u &&
            (p->rotation <= 0x3Fu || p->rotation >= 0xC1u) && (pad_pressed & atk_mask)) {
            p->combo_stage = 1u;
            p->combo_next = 0u;
            p->attack_kind = SN_ATK_ROLL;
            p->attack_timer = 16u;
            p->qSpeedGround = p->facing_left ? -0x0200 : 0x0200;
            p->qSpeedAirX = 0;
            sn_sfx_play(SN_SFX_ATTACK);
            return 1u;
        }
        return 0u;
    }

    dec = (p->combo_stage == 3u) ? 0x0020 : 0x0008;
    if (p->qSpeedGround > dec) p->qSpeedGround = (sn_s16)(p->qSpeedGround - dec);
    else if (p->qSpeedGround < -dec) p->qSpeedGround = (sn_s16)(p->qSpeedGround + dec);
    else p->qSpeedGround = 0;

    if (p->combo_stage == 1u) {
        if (pad_pressed & atk_mask) {
            p->combo_stage = 2u;
            p->combo_next = 0u;
            p->attack_kind = SN_ATK_SOMERSAULT;
            p->attack_timer = 18u;
            p->qSpeedGround = p->facing_left ? -0x0300 : 0x0300;
            sn_sfx_play(SN_SFX_ATTACK);
            return 1u;
        }
        if (p->attack_timer == 0u || p->qSpeedGround == 0) {
            p->combo_stage = 0u;
            p->attack_kind = SN_ATK_NONE;
            p->attack_timer = 0u;
            return 0u;
        }
    } else if (p->combo_stage == 2u) {
        if (p->combo_next == 0u) {
            if (pad_pressed & atk_mask) {
                p->combo_next = 1u;
            } else if (pad_pressed & jump_mask) {
                p->combo_next = 2u;
            }
        }
        if (p->attack_timer == 0u) {
            if (p->combo_next == 1u) {
                p->combo_stage = 3u;
                p->combo_next = 0u;
                p->attack_kind = SN_ATK_SLIDE;
                p->attack_timer = 32u;
                p->qSpeedGround = p->facing_left ? -0x0400 : 0x0400;
                sn_sfx_play(SN_SFX_ATTACK);
                return 1u;
            } else if (p->combo_next == 2u) {
                p->combo_stage = 0u;
                p->combo_next = 0u;
                p->attack_kind = SN_ATK_NONE;
                p->attack_timer = 0u;
                p->qSpeedAirX = (sn_s16)(-p->qSpeedGround);
                p->qSpeedAirY = p->underwater ? PHYS_UW_JUMP_SPEED : PHYS_JUMP_SPEED;
                p->in_air = 1u;
                p->jumping = 0u; /* fixed-height backflip (no variable jump-cut) */
                p->rolling = 1u;
                change_shift_offsets(p, PHYS_OFF_X, 9);
                p->on_platform = 0u;
                p->rotation = 0u;
                p->ground_mode = 0u;
                sn_sfx_play(SN_SFX_JUMP);
                return 1u;
            } else {
                p->combo_stage = 0u;
                p->attack_kind = SN_ATK_NONE;
                return 0u;
            }
        }
    } else {
        /* Stage 3: Slide decelerates at 32/256 until speed reaches 0 */
        if (p->qSpeedGround == 0 || p->attack_timer == 0u) {
            p->combo_stage = 0u;
            p->combo_next = 0u;
            p->attack_kind = SN_ATK_NONE;
            p->attack_timer = 0u;
            return 0u;
        }
    }
    return 1u;
}

/* SA1 sub_802302C + sub_8023128 (grounded 4-quadrant wall resolver) & sub_8021C4C (airborne wall probes) */
static sn_s16 ground_wall_probe_802302C(sn_u8 param0, const SnPlayerState *p, SnTerrainCtx *tctx) {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : PHYS_OFF_X);
    sn_s8  r3 = (sn_s8)param0;
    sn_s8  r0 = (sn_s8)(param0 + 0x20u);
    sn_u8  q;
    if (r0 > 0) {
        param0 = (sn_u8)(param0 + ((r3 <= 0) ? 0x20u : 0x1Fu));
    } else {
        param0 = (sn_u8)(param0 + ((r3 <= 0) ? 0x1Fu : 0x20u));
    }
    q = (sn_u8)(param0 >> 6);
    return sn_coll_ground_wall_probe16(tctx, q, px, py, ox, p->layer);
}

static void resolve_wall_collision(SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 pad_held) {
    SnPlayerProbeBox box;
    sn_u8  rot[1];
    sn_s32 dist;
    sn_u8  grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
    (void)pad_held;

    if (p->in_air) {
        /* SA1 sub_8021C4C: single-point horizontal wall probes at offY = 0 */
        rot[0] = 0u;
        fill_probe_box(p, &box);
        box.offX = PHYS_OFF_X + 1;
        box.offY = 0;
        dist = sn_player_probe_left(tctx, &box, grav_inv, rot, (sn_s32 *)0);
        if (dist <= 0 && dist > -20) {
            p->qWorldX -= SN_Q(dist);
            p->qSpeedAirX = 0;
            set_probe_box_x(&box, p->qWorldX);
        }
        rot[0] = 0u;
        dist = sn_player_probe_right(tctx, &box, grav_inv, rot, (sn_s32 *)0);
        if (dist <= 0 && dist > -20) {
            p->qWorldX += SN_Q(dist);
            p->qSpeedAirX = 0;
        }
    } else {
        /* SA1 sub_8023128: 4-quadrant grounded wall resolver with roll uncurl & combo cancel */
        sn_u8 r1;
        sn_u8 r5;
        sn_s32 r2;
        if (p->qSpeedGround == 0) {
            return;
        }
        r1 = (p->qSpeedGround >= 0) ? (sn_u8)0xC0u : (sn_u8)0x40u;
        r5 = (sn_u8)(p->rotation + r1);
        r2 = ground_wall_probe_802302C(r5, p, tctx);
        if (r2 <= 0L) {
            sn_u8 q = (sn_u8)(((sn_u8)(r5 + 0x20u)) >> 6);
            sn_s32 qr2 = SN_Q(r2);
            if (q == 0u) {
                p->qWorldY += qr2;
                p->qSpeedAirY = 0;
            } else if (q == 1u) {
                p->qWorldX -= qr2;
                p->qSpeedAirX = 0;
                p->pushing = 1u;
                p->rolling = 0u;
                change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                p->qSpeedGround = 0;
            } else if (q == 2u) {
                p->qWorldY -= qr2;
                p->qSpeedAirY = 0;
                p->in_air = 1u;
            } else {
                p->qWorldX += qr2;
                p->qSpeedAirX = 0;
                p->pushing = 1u;
                p->rolling = 0u;
                change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                p->qSpeedGround = 0;
            }
            p->combo_stage = 0u;
            p->combo_next = 0u;
            if (p->attack_kind != SN_ATK_NONE) {
                p->attack_kind = SN_ATK_NONE;
                p->attack_timer = 0u;
            }
        }
    }
}

void sn_player_update_camera(SnPlayerState *p, const SnCollisionMap *m) {
    /* Snapshot stage_flags at start of frame (SA1 Task_StageMain 0x100) before entities toggle gravity */
    p->prev_stage_flags = p->stage_flags;
    if (p->game_over || p->dead_timer > 0u) {
        return;
    }
    step_screen_shake(p);
    update_camera(p, m, 0);
}

void sn_player_collect_rings(SnPlayerState *p, const sn_u16 *ring_x, const sn_u16 *ring_y, sn_u16 ring_total) {
    if (ring_x && ring_y && ring_total > 0u && !p->dead_timer && !p->hurt_air) {
        collect_rings(p, ring_x, ring_y, ring_total);
    }
}

void sn_player_step(SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 pad_held, sn_u8 pad_pressed,
                    const sn_u16 *ring_x, const sn_u16 *ring_y, sn_u16 ring_total) {
    sn_player_update_camera(p, tctx->map);
    sn_player_collect_rings(p, ring_x, ring_y, ring_total);
    sn_player_step_after_cam(p, tctx, pad_held, pad_pressed, (const sn_u16 *)0, (const sn_u16 *)0, 0u);
}

void sn_player_step_after_cam(SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 pad_held, sn_u8 pad_pressed,
                              const sn_u16 *ring_x, const sn_u16 *ring_y, sn_u16 ring_total) {
    SnPlayerProbeBox box;
    sn_u8  rot[1];
    sn_u8  jump_mask;
    sn_u8  atk_mask;
    sn_s16 top_spd;
    sn_s16 accel;
    sn_s16 decel;
    sn_s16 air_accel;
    sn_s16 fric;
    sn_s16 roll_fric;
    sn_s32 dist;
    sn_s16 sin_r;
    sn_s16 cos_r;
    sn_s32 min_x;
    sn_s32 max_x;
    sn_s32 max_y;
    sn_u8  just_jumped = 0u;
    sn_u8  just_sd_rel = 0u;
    sn_u8  grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);

    rot[0] = 0u;

    /* Death bounce-out & checkpoint respawn (or Game Over at 0 lives) */
    if (p->game_over) {
        return;
    }
    if (p->dead_timer > 0u) {
        if (p->dead_timer > 130u) {
            p->dead_timer = 130u;
            p->anim_frame = SN_FRAME_DEATH;
            return;
        }
        p->dead_timer--;
        /* SA1 Task_PlayerDied stops integrating once off the edge of the 240x160 camera (+/-80px) */
        if (grav_inv ? ((sn_s16)(p->qWorldY >> 8) > (sn_s16)(p->cam_y - 80))
                     : ((sn_s16)(p->qWorldY >> 8) < (sn_s16)(p->cam_y + SN_VIRT_H + 80))) {
            if (grav_inv) {
                p->qWorldY -= (sn_s32)p->qSpeedAirY;
            } else {
                p->qWorldY += (sn_s32)p->qSpeedAirY;
            }
            p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + PHYS_GRAVITY);
        }
        p->anim_frame = SN_FRAME_DEATH;
        if (p->dead_timer == 0u) {
            if (p->lives > 1u) {
                p->lives--;
                if (p->time_over) {
                    p->time_over = 0u;
                    p->timer_sub = 0u;
                    p->timer_secs = 0u;
                }
                sn_player_respawn(p, tctx);
                return;
            }
            p->lives = 0u;
            p->game_over = 1u;
            return;
        }
        return;
    }

    /* SA1 Task_RingsMgrMain (0x2000) skips pickup while hurt (CHARSTATE_HIT_AIR) or dead */
    if (ring_x && ring_y && ring_total > 0u && !p->dead_timer && !p->hurt_air) {
        collect_rings(p, ring_x, ring_y, ring_total);
    }

    if (!p->act_cleared) {
        if ((p->stage_flags & SN_STG_ACT_START) == 0u) {
            if (p->stage_flags & SN_STG_TIMER_REVERSED) {
                /* Egg Rocket Zone 5:00 reverse countdown (sa2-main stage.c:585-619) */
                if (p->timer_sub > 0u) {
                    p->timer_sub--;
                } else if (p->timer_secs > 0u) {
                    p->timer_secs--;
                    p->timer_sub = 59u;
                }
                if (p->timer_secs == 0u && p->timer_sub == 0u) {
                    p->stage_flags |= SN_STG_ACT_START;
                    p->time_over = 1u;
                    p->in_air = 1u;
                    p->ia_override = 0u;
                    p->hanging = 0u;
                    p->hidden = 0u;
                    p->dead_timer = 131u;
                    p->qSpeedAirX = 0;
                    p->qSpeedAirY = p->underwater ? -0x02A0 : -0x04E0;
                    p->qSpeedGround = 0;
                    p->anim_frame = SN_FRAME_DEATH;
                    sn_player_start_shake(p, 0x800, 8, 16, -1,
                                          (sn_u8)(SN_SHAKE_VERT | SN_SHAKE_HORIZ | SN_SHAKE_RANDOM));
                    sn_sfx_play(SN_SFX_HURT_SCATTER);
                    return;
                }
            } else {
                p->timer_sub++;
                if (p->timer_sub >= 60u) {
                    p->timer_sub = 0u;
                    if (p->timer_secs < 600u) {
                        p->timer_secs++;
                        if (p->timer_secs >= 600u && !p->time_limit_off) {
                            /* Retail 10:00 Time Over */
                            p->time_over = 1u;
                            p->in_air = 1u;
                            p->ia_override = 0u;
                            p->hanging = 0u;
                            p->hidden = 0u;
                            p->dead_timer = 90u;
                            p->qSpeedAirX = 0;
                            p->qSpeedAirY = -0x0480;
                            p->qSpeedGround = 0;
                            p->anim_frame = SN_FRAME_DEATH;
                            sn_sfx_play(SN_SFX_HURT_SCATTER);
                            return;
                        }
                    }
                }
            }
        }
    } else {
        /* Gentle celebration coast after crossing Goal Ring */
        pad_held = 0u;
        pad_pressed = 0u;
    }

    p->last_pad_held = pad_held;
    p->last_pad_pressed = pad_pressed;

    /* Underwater state & SA1 water entry/exit transitions (sa2-main player.c:4328-4415) */
    {
        sn_u8 was_uw = p->underwater;
        sn_u8 now_uw = (sn_u8)(p->water_level > 0 && ((sn_s16)(p->qWorldY >> 8) - 4) >= p->water_level);
        sn_u8 just_entered_water = 0u;
        p->underwater = now_uw;
        if (!was_uw && now_uw) {
            just_entered_water = 1u;
            p->qSpeedAirX = (sn_s16)(p->qSpeedAirX >> 1);
            p->qSpeedAirY = (sn_s16)(p->qSpeedAirY >> 2);
        } else if (was_uw && !now_uw) {
            if (p->qSpeedAirY < 0) {
                p->qSpeedAirY = (sn_s16)(p->qSpeedAirY << 1);
            }
        }
        /* SA1 player_knuckles.c:891-929,1013-1022: Knuckles automatically floats atop water
         * when entering water downward from air (MOVESTATE_1000 && MOVESTATE_IN_WATER && vy >= 0). */
        if (p->active_char == SN_CHAR_ID_KNUCKLES && just_entered_water &&
            p->in_air && p->qSpeedAirY >= 0 && !p->hurt_air && !p->hanging && !p->grinding &&
            !p->ia_override && p->spring_state != 4u &&
            (p->knux_state == SN_KNUX_NONE || p->knux_state == SN_KNUX_GLIDE_DROP)) {
            p->knux_state = SN_KNUX_FLOAT;
            p->rolling = 0u;
            p->jumping = 0u;
            p->spring_state = 0u;
            p->attack_kind = SN_ATK_NONE;
            p->attack_timer = 0u;
            p->combo_stage = 0u;
            p->combo_next = 0u;
            if (p->off_y != PHYS_OFF_Y) {
                change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
            }
        }
    }
    /* Hold air_timer at 0 during boss intro cutscene_lock so underwater intros do not drain breath.
     * SA1 player.c:4354-4386: countdown digits 5-4-3-2-1-0 every 120f from 1140f, drown at 1860f (31s). */
    if (p->underwater && !p->act_cleared && !p->cutscene_lock) {
        p->air_timer++;
        if (p->air_timer == 1140u || p->air_timer == 1260u || p->air_timer == 1380u ||
            p->air_timer == 1500u || p->air_timer == 1620u || p->air_timer == 1740u) {
            sn_sfx_play(SN_SFX_MENU_MOVE);
        } else if (p->air_timer >= 1860u) {
            p->air_timer = 0u;
            p->in_air = 1u;
            p->ia_override = 0u;
            p->hanging = 0u;
            p->hidden = 0u;
            p->dead_timer = 90u;
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0;
            p->qSpeedGround = 0;
            p->anim_frame = SN_FRAME_DEATH;
            sn_sfx_play(SN_SFX_HURT_SCATTER);
            return;
        }
    } else {
        p->air_timer = 0u;
    }

    /* SA1 player.c: timerInvulnerability pauses while CHARSTATE_HIT_AIR (hurt_air) */
    if (!p->hurt_air && p->invuln_timer > 0u) p->invuln_timer--;
    if (p->invinc_timer > 0u) p->invinc_timer--;
    if (p->speed_timer > 0u)  p->speed_timer--;
    if (p->attack_timer > 0u) {
        p->attack_timer--;
        if (p->attack_timer == 0u && p->combo_stage == 0u) {
            p->attack_kind = SN_ATK_NONE;
        }
    }

    /* SA1 MOVESTATE_IGNORE_INPUT (0x200000): cutscene holds input (bits 2/3 allow scripted L/R) */
    if (p->cutscene_lock != 0u) {
        pad_held = (sn_u8)(p->cutscene_lock & (SN_IN_LEFT | SN_IN_RIGHT));
        pad_pressed = 0u;
        p->last_pad_held = pad_held;
        p->last_pad_pressed = 0u;
        record_dpad_history(p, 0u);
    } else {
        record_dpad_history(p, pad_held);
    }

    /* SA1 Player_HandleInputs (player.c:5618-5624): horizontal D-pad masks vertical after raw history */
    if (pad_held & (SN_IN_LEFT | SN_IN_RIGHT)) {
        pad_held &= (sn_u8)(~(SN_IN_UP | SN_IN_DOWN));
    }
    if (pad_pressed & (SN_IN_LEFT | SN_IN_RIGHT)) {
        pad_pressed &= (sn_u8)(~(SN_IN_UP | SN_IN_DOWN));
    }
    p->last_pad_held = pad_held;
    p->last_pad_pressed = pad_pressed;

    /* SA1 MOVESTATE_IA_OVERRIDE: interactable owns position/velocity */
    if (p->ia_override != 0u) {
        if (p->knux_state != SN_KNUX_NONE) {
            p->knux_state = SN_KNUX_NONE;
            p->knux_timer = 0u;
        }
        if (p->tails_fly_state != 0u) {
            p->tails_fly_state = 0u;
            p->tails_fly_timer = 0u;
            p->tails_turn_timer = 0u;
        }
        p->amy_air_mode = SN_AMY_AIR_NONE;
        p->amy_step_stage = 0u;
        update_animation(p);
        return;
    }

    /* Physical NGPC button mapping (default: B=Jump, A=Attack; swappable in Pause) */
    jump_mask = p->control_swap ? SN_IN_A : SN_IN_B;
    atk_mask  = p->control_swap ? SN_IN_B : SN_IN_A;
    if (p->underwater) {
        top_spd = (p->speed_timer > 0u) ? 0x0480 : PHYS_UW_TOP_SPEED;
        accel   = (p->speed_timer > 0u) ? 0x0008 : PHYS_UW_ACCEL;
        decel   = (p->speed_timer > 0u) ? 0x0060 : 0x0030;
    } else {
        top_spd = (p->speed_timer > 0u) ? PHYS_SHOES_SPEED : PHYS_TOP_SPEED;
        accel   = (p->speed_timer > 0u) ? PHYS_SHOES_ACCEL : PHYS_ACCEL;
        decel   = (p->speed_timer > 0u) ? 0x00C0 : PHYS_DECEL;
    }
    air_accel = (sn_s16)(accel << 1);
    fric      = PHYS_ACCEL; /* SA1 Player_8044F7C:4634 flat friction is always Q(8/256), even underwater */
    roll_fric = (sn_s16)(accel >> 1);

    /* Knuckles dedicated Glide/Drop/Slide/Climb/Ledge/LandRec/Float state machine */
    if (p->active_char == SN_CHAR_ID_KNUCKLES && p->knux_state != SN_KNUX_NONE) {
        if (p->hurt_air || p->hanging || p->grinding || p->spring_state != 0u) {
            p->knux_state = SN_KNUX_NONE;
            p->knux_timer = 0u;
            if (p->off_y == 6) {
                change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
            }
        } else {
            knux_step_ability(p, tctx, pad_held, pad_pressed, jump_mask, top_spd, air_accel, grav_inv);
            return;
        }
    }

    /* Amy Giant Step Hammer Slide state machine (keeps in_air=1 during floor slide) */
    if (p->active_char == SN_CHAR_ID_AMY && p->in_air &&
        p->amy_air_mode == SN_AMY_AIR_GSTEP && p->amy_step_stage != 0u) {
        if (p->hurt_air || p->hanging || p->grinding || p->spring_state != 0u) {
            p->amy_air_mode = SN_AMY_AIR_NONE;
            p->amy_step_stage = 0u;
        } else {
            amy_step_gstep_slide(p, tctx, pad_held, grav_inv);
            return;
        }
    }

    if (!p->in_air) {
        /* ---- GROUNDED / 360-DEGREE LOOP PHYSICS ---- */
        sn_u8 prev_crouching = p->crouching;
        p->hurt_air = 0u;
        p->airdash_used = 0u;
        p->air_roll_lock = 0u;
        p->jumping = 0u;
        p->spring_state = 0u;
        p->crouching = 0u;
        p->looking_up = 0u;
        p->skidding = 0u;
        p->balancing = 0u;
        p->tails_fly_state = 0u;
        p->tails_fly_timer = 0u;
        p->tails_turn_timer = 0u;
        p->amy_air_mode = SN_AMY_AIR_NONE;
        p->amy_step_stage = 0u;

        if (p->spindashing) {
            /* SA1 Player_Spindash: decay -= (charge << 3) >> 8, rev sets MAX(charge + 0x200, 0x800) */
            if (!(pad_held & SN_IN_DOWN)) {
                sn_s16 rel = spindash_release_speed(p->spindash_charge, (sn_u8)(p->speed_timer > 0u));
                p->spindashing = 0u;
                p->rolling = 1u;
                just_sd_rel = 1u;
                p->cam_delay = 10u;
                p->qSpeedGround = p->facing_left ? (sn_s16)(-rel) : rel;
                p->qSpeedAirX = 0;
                sn_sfx_play(SN_SFX_SPINDASH_REL);
            } else {
                sn_s16 q = p->spindash_charge;
                if (q != 0) {
                    q = (sn_s16)(q - ((sn_s32)(q << 3) >> 8));
                    if (q <= 0) q = 0;
                }
                if (pad_pressed & jump_mask) {
                    q = (sn_s16)(q + 0x0200);
                    if (q < 0x0800) q = 0x0800; /* matches SA1 MAX(qNewAccel, Q(8.0)) */
                    sn_sfx_play(SN_SFX_SPINDASH_REV);
                }
                p->spindash_charge = q;
            }
        } else if (p->grinding) {
            /* SA1 player_sonic.c sub_80472B8 -> sub_8044434 (jump off) / sub_80449D8 (rail grind) */
            p->rolling = 0u;
            p->crouching = 0u;
            p->looking_up = 0u;
            p->facing_left = 0u;
            if (pad_pressed & jump_mask) {
                sn_s32 clr;
                p->layer ^= 1u;
                clr = player_ceil_clearance(p, tctx, grav_inv);
                p->layer ^= 1u;
                if (clr >= 4L) {
                    sn_s16 jspd = p->underwater ? (sn_s16)(0 - (PHYS_UW_JUMP_SPEED)) : (sn_s16)(0 - (PHYS_JUMP_SPEED));
                    sn_u8 jrot = (sn_u8)(p->rotation - 64u);
                    /* SA1 player.c:3877: rail jump sets Y-only velocity, preserving qSpeedAirX */
                    p->qSpeedAirY = SN_MUL_S16_SHR8(jspd, SN_SIN_24_8(jrot));
                    p->in_air = 1u;
                    p->jumping = 1u;
                    just_jumped = 1u;
                    p->pushing = 0u;
                    p->spring_state = 0u;
                    if (p->active_char != SN_CHAR_ID_AMY) {
                        p->rolling = 1u;
                        change_shift_offsets(p, PHYS_OFF_X, 9);
                    }
                    sn_player_clear_grinding(p);
                    p->attack_kind = SN_ATK_NONE;
                    p->attack_timer = 0u;
                    p->combo_stage = 0u;
                    p->combo_next = 0u;
                    p->ground_mode = 0u;
                    sn_sfx_play(SN_SFX_JUMP);
                }
            } else {
                sn_s16 qg = p->qSpeedGround;
                if ((pad_held & (SN_IN_DOWN | SN_IN_RIGHT)) != 0u) {
                    if (((sn_u8)(p->rotation + 0x60u)) < 0xC0u) {
                        sn_s32 s24 = (sn_s32)SN_SIN_24_8(p->rotation);
                        qg = (sn_s16)(qg + (sn_s16)((s24 * 5L) >> 5));
                    }
                }
                if ((pad_held & SN_IN_LEFT) != 0u) {
                    qg = (sn_s16)(qg - 8);
                }
                qg = (sn_s16)(qg - 8);
                if (qg < 0x00C0) {
                    qg = 0x00C0;
                } else if (qg > PHYS_MAX_SPEED) {
                    qg = PHYS_MAX_SPEED;
                }
                p->qSpeedGround = qg;
            }
        } else {
            /* Ground A combo: Sonic (Roll -> Somersault -> Slide), Knuckles (Punch 1 -> Punch 2 -> Uppercut),
             * Tails (Ground Tail Swipe), or Amy (Ground Hammer 1/2 + Hammer Jump) */
            {
                sn_u8 combo_res = 0u;
                if (p->halfpipe_mode == 0u) {
                    if (p->active_char == SN_CHAR_ID_KNUCKLES) {
                        combo_res = knux_step_ground_combo(p, pad_pressed, atk_mask);
                    } else if (p->active_char == SN_CHAR_ID_TAILS) {
                        combo_res = tails_step_ground_attack(p, pad_held, pad_pressed, atk_mask, decel);
                    } else if (p->active_char == SN_CHAR_ID_AMY) {
                        combo_res = amy_step_ground_attack(p, tctx, pad_held, pad_pressed, atk_mask, grav_inv);
                    } else {
                        combo_res = step_ground_combo(p, pad_pressed, atk_mask, jump_mask);
                    }
                }
                if (combo_res == 2u) {
                    /* Uppercut takeoff: guard against < 4 px low ceiling (SA1 sub_8022F58) */
                    if (player_ceil_clearance(p, tctx, grav_inv) < 4L) {
                        p->in_air = 0u;
                        p->attack_kind = SN_ATK_NONE;
                        p->attack_timer = 0u;
                        p->qSpeedAirY = 0;
                    } else {
                        p->qWorldX += (sn_s32)p->qSpeedAirX;
                        if (grav_inv) p->qWorldY -= (sn_s32)p->qSpeedAirY;
                        else          p->qWorldY += (sn_s32)p->qSpeedAirY;
                        just_jumped = 1u;
                    }
                } else if (combo_res == 3u) {
                    /* Startup / combo-chain frame skips same-frame ground integration */
                    just_sd_rel = 1u;
                } else if (combo_res == 4u) {
                    /* Amy Hammer Jump takeoff: skips same-frame air integration */
                    just_jumped = 1u;
                }
                if (combo_res != 0u) {
                    /* Active ground combo owns ground movement this frame */
                } else {
                /* Crouch / Spindash / Roll (Amy cannot roll or spindash; DOWN+Jump = Giant Step) */
                if (!p->in_air && (pad_held & SN_IN_DOWN) && p->ground_mode == 0u) {
                    if (p->active_char == SN_CHAR_ID_AMY) {
                        if (!(pad_pressed & jump_mask)) {
                            p->crouching = 1u;
                        }
                    } else if (p->qSpeedGround > -0x0080 && p->qSpeedGround < 0x0080) {
                        p->crouching = 1u;
                        if (pad_pressed & jump_mask) {
                            p->spindashing = 1u;
                            p->crouching = 0u;
                            p->halfpipe_mode = 0u;
                            p->halfpipe_stage = 0u;
                            p->spindash_charge = 0;
                            p->qSpeedGround = 0;
                            p->qSpeedAirX = 0;
                            change_shift_offsets(p, PHYS_OFF_X, 9);
                            pad_pressed &= (sn_u8)(~jump_mask);
                            sn_sfx_play(SN_SFX_SPINDASH_REV);
                        }
                    } else if (!p->rolling && (p->qSpeedGround >= 0x0100 || p->qSpeedGround <= -0x0100)) {
                        p->rolling = 1u;
                        change_shift_offsets(p, PHYS_OFF_X, 9);
                    }
                }

                /* Look Up when stationary */
                if (!p->in_air && !p->crouching && (pad_held & SN_IN_UP) && p->ground_mode == 0u &&
                    p->qSpeedGround > -0x0040 && p->qSpeedGround < 0x0040) {
                    p->looking_up = 1u;
                }

                if (!p->in_air) {
                    /* Check jump BEFORE ground acceleration (matches SA1 Player_Ground takeoff + < 4 px ceiling guard) */
                    if ((pad_pressed & jump_mask) && player_ceil_clearance(p, tctx, grav_inv) >= 4L) {
                        if (p->active_char == SN_CHAR_ID_AMY && (pad_held & SN_IN_DOWN)) {
                            /* SA1 player.c:3779-3806: Amy Giant Step (CHARSTATE_91, MOVESTATE_4000000) */
                            sn_s16 r2 = p->underwater ? 0x0280 : 0x0400;
                            sn_s16 r5 = p->underwater ? 0x00C0 : 0x0140;
                            sn_u8 jrot = (sn_u8)(p->rotation - 64u);
                            sn_s16 sx = SN_MUL_S16_SHR8(r2, SN_COS_24_8(p->rotation));
                            sn_s16 sy = SN_MUL_S16_SHR8(r2, SN_SIN_24_8(p->rotation));
                            if (p->facing_left) {
                                p->qSpeedAirX = (sn_s16)(-sx);
                                p->qSpeedAirY = (sn_s16)(-sy);
                            } else {
                                p->qSpeedAirX = sx;
                                p->qSpeedAirY = sy;
                            }
                            p->qSpeedAirX = (sn_s16)(p->qSpeedAirX + SN_MUL_S16_SHR8(r5, SN_COS_24_8(jrot)));
                            p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + SN_MUL_S16_SHR8(r5, SN_SIN_24_8(jrot)));
                            p->in_air = 1u;
                            p->jumping = 0u;
                            just_jumped = 1u;
                            p->pushing = 0u;
                            p->crouching = 0u;
                            p->halfpipe_mode = 0u;
                            p->halfpipe_stage = 0u;
                            p->spring_state = 0u;
                            p->rolling = 0u;
                            p->amy_air_mode = SN_AMY_AIR_GSTEP;
                            p->amy_step_stage = 0u;
                            p->anim_accum = 0u;
                            sn_player_clear_grinding(p);
                            p->attack_kind = SN_ATK_NONE;
                            p->attack_timer = 0u;
                            p->combo_stage = 0u;
                            p->combo_next = 0u;
                            p->ground_mode = 0u;
                            sn_sfx_play(SN_SFX_JUMP);
                        } else {
                            sn_s16 jspd = p->underwater ? (sn_s16)(0 - (PHYS_UW_JUMP_SPEED)) : (sn_s16)(0 - (PHYS_JUMP_SPEED));
                            sn_u8 jrot = (sn_u8)(p->rotation - 64u);
                            p->qSpeedAirX = (sn_s16)(p->qSpeedAirX + SN_MUL_S16_SHR8(jspd, SN_COS_24_8(jrot)));
                            p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + SN_MUL_S16_SHR8(jspd, SN_SIN_24_8(jrot)));
                            p->in_air = 1u;
                            p->jumping = 1u;
                            just_jumped = 1u;
                            p->pushing = 0u;
                            p->spring_state = 0u;
                            p->halfpipe_mode = 0u;
                            p->halfpipe_stage = 0u;
                            if (p->active_char != SN_CHAR_ID_AMY) {
                                if (!p->rolling) {
                                    p->rolling = 1u;
                                    change_shift_offsets(p, PHYS_OFF_X, 9);
                                } else {
                                    p->air_roll_lock = 1u;
                                }
                            } else {
                                p->rolling = 0u;
                                p->air_roll_lock = 0u;
                                p->amy_air_mode = SN_AMY_AIR_NONE;
                                p->amy_step_stage = 0u;
                            }
                            sn_player_clear_grinding(p);
                            p->attack_kind = SN_ATK_NONE;
                            p->attack_timer = 0u;
                            p->combo_stage = 0u;
                            p->combo_next = 0u;
                            p->ground_mode = 0u;
                            sn_sfx_play(SN_SFX_JUMP);
                        }
                    } else {
                        /* SA1 applies slope gravity BEFORE ground acceleration/input */
                        apply_slope_gravity(p, pad_held);
                        if (p->rolling) {
                        /* SA1 Player_8043DDC (player.c:3294-3364): control_lock gates roll braking, uncurl at == 0 */
                        if (p->control_lock == 0u) {
                            if (pad_held & SN_IN_RIGHT) {
                                if (p->qSpeedGround >= 0) {
                                    p->facing_left = 0u;
                                } else {
                                    p->qSpeedGround = (sn_s16)(p->qSpeedGround + 0x0018);
                                    if (p->qSpeedGround > 0) p->qSpeedGround = 0x0060;
                                }
                            } else if (pad_held & SN_IN_LEFT) {
                                if (p->qSpeedGround <= 0) {
                                    p->facing_left = 1u;
                                } else {
                                    p->qSpeedGround = (sn_s16)(p->qSpeedGround - 0x0018);
                                    if (p->qSpeedGround < 0) p->qSpeedGround = -0x0060;
                                }
                            }
                        }
                        if (p->qSpeedGround < 0) {
                            p->qSpeedGround = (sn_s16)(p->qSpeedGround + roll_fric);
                            if (p->qSpeedGround > 0) p->qSpeedGround = 0;
                        } else if (p->qSpeedGround > 0) {
                            p->qSpeedGround = (sn_s16)(p->qSpeedGround - roll_fric);
                            if (p->qSpeedGround < 0) p->qSpeedGround = 0;
                        }
                        if (p->qSpeedGround == 0) {
                            p->rolling = 0u;
                            change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                        }
                    } else if (!p->crouching && !p->looking_up) {
                        /* SA1 Player_8044F7C: skip both accel and flat friction when control_lock > 0 and holding L/R */
                        if (p->control_lock == 0u) {
                            if (pad_held & SN_IN_RIGHT) {
                                if (p->qSpeedGround < 0) {
                                    if (p->qSpeedGround <= -0x0180) p->skidding = 1u;
                                    p->qSpeedGround += decel;
                                    if (p->qSpeedGround > 0) p->qSpeedGround = 0x0060;
                                    if (p->qSpeedGround <= -0x0300) {
                                        change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                                    }
                                } else {
                                    if (p->facing_left) {
                                        p->pushing = 0u;
                                    }
                                    p->facing_left = 0u;
                                    if (p->qSpeedGround < top_spd) {
                                        p->qSpeedGround += accel;
                                        if (p->qSpeedGround > top_spd) p->qSpeedGround = top_spd;
                                    }
                                    change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                                }
                            } else if (pad_held & SN_IN_LEFT) {
                                if (p->qSpeedGround > 0) {
                                    if (p->qSpeedGround >= 0x0180) p->skidding = 1u;
                                    p->qSpeedGround -= decel;
                                    if (p->qSpeedGround < 0) p->qSpeedGround = -0x0060;
                                    if (p->qSpeedGround >= 0x0300) {
                                        change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                                    }
                                } else {
                                    if (!p->facing_left) {
                                        p->pushing = 0u;
                                    }
                                    p->facing_left = 1u;
                                    if (p->qSpeedGround > -top_spd) {
                                        p->qSpeedGround -= accel;
                                        if (p->qSpeedGround < -top_spd) p->qSpeedGround = -top_spd;
                                    }
                                    change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                                }
                            }
                        }
                        /* SA1 player.c:4611-4636: clear MOVESTATE_20 (pushing) BEFORE flat friction deceleration */
                        if ((((sn_u8)(p->rotation + 0x20u)) & 0xC0u) == 0u && p->qSpeedGround == 0) {
                            p->pushing = 0u;
                        }
                        if (!(pad_held & (SN_IN_LEFT | SN_IN_RIGHT))) {
                            if (p->qSpeedGround > fric) p->qSpeedGround -= fric;
                            else if (p->qSpeedGround < -fric) p->qSpeedGround += fric;
                            else p->qSpeedGround = 0;
                        }
                    } else {
                        if ((((sn_u8)(p->rotation + 0x20u)) & 0xC0u) == 0u && p->qSpeedGround == 0) {
                            p->pushing = 0u;
                        }
                        /* SA1 Player_8044F7C:4570-4588: Amy crouching subtracts decel when ALREADY in CHARSTATE_CROUCH,
                         * plus normal flat friction (on frame 0 of DOWN press, only flat friction runs). */
                        if (p->active_char == SN_CHAR_ID_AMY && p->crouching && prev_crouching) {
                            if (p->qSpeedGround > decel) p->qSpeedGround -= decel;
                            else if (p->qSpeedGround < -decel) p->qSpeedGround += decel;
                            else p->qSpeedGround = 0;
                        }
                        if (p->qSpeedGround > fric) p->qSpeedGround -= fric;
                        else if (p->qSpeedGround < -fric) p->qSpeedGround += fric;
                        else p->qSpeedGround = 0;
                    }
                    }
                }
                }
            }
        }

        if (!p->in_air && !p->spindashing && !just_sd_rel) {
            if (p->rotation == 0u) {
                p->qSpeedAirX = p->qSpeedGround;
                p->qSpeedAirY = 0;
            } else {
                cos_r = SN_COS_24_8(p->rotation);
                sin_r = SN_SIN_24_8(p->rotation);
                p->qSpeedAirX = SN_MUL_S16_SHR8(p->qSpeedGround, cos_r);
                p->qSpeedAirY = SN_MUL_S16_SHR8(p->qSpeedGround, sin_r);
            }
            /* SA1 sub_8023128 ground wall check runs BEFORE integrating ground velocity */
            resolve_wall_collision(p, tctx, pad_held);
            p->qWorldX += (sn_s32)p->qSpeedAirX;
            if ((p->stage_flags ^ p->prev_stage_flags) & SN_STG_GRAVITY_INV) {
                p->qSpeedAirY = (sn_s16)(-p->qSpeedAirY);
            }
            if (grav_inv) {
                p->qWorldY -= (sn_s32)p->qSpeedAirY;
            } else {
                p->qWorldY += (sn_s32)p->qSpeedAirY;
            }
        }
    }

    if (p->in_air && !just_jumped) {
        /* ---- AIRBORNE PHYSICS ---- */
        sn_u8 tails_was_flying = (sn_u8)(p->active_char == SN_CHAR_ID_TAILS && p->tails_fly_state != 0u && !p->hurt_air);
        if (!p->hurt_air) {
            if (tails_was_flying) {
                /* SA1 sub_8047F2C_inline: Player_Tails_8047A3C runs BEFORE Player_AirInputControls */
                tails_step_flying_vertical(p, pad_held, pad_pressed, jump_mask);
            }

            /* SA1 player_sonic.c sub_8047714: Sonic Air Dash (double-tap Left or Right during manual jump) */
            if (p->active_char == SN_CHAR_ID_SONIC && p->rolling && p->jumping &&
                !p->airdash_used && p->spring_state != 4u && p->attack_kind == SN_ATK_NONE) {
                sn_s8 ad_dir = get_air_dash_dir(p);
                if (ad_dir != 0) {
                    sn_s16 boost = (sn_s16)(top_spd >> 2);
                    p->airdash_used = 1u;
                    p->spring_state = 0u;
                    p->attack_kind = SN_ATK_AIRDASH;
                    p->attack_timer = 14u;
                    if (ad_dir > 0) {
                        p->qSpeedAirX = (sn_s16)(p->qSpeedAirX + boost);
                        p->facing_left = 0u;
                    } else {
                        p->qSpeedAirX = (sn_s16)(p->qSpeedAirX - boost);
                        p->facing_left = 1u;
                    }
                    p->qSpeedAirY = 0;
                    sn_sfx_play(SN_SFX_ATTACK);
                }
            }

            if (!p->air_roll_lock &&
                p->attack_kind != SN_ATK_KNUX_UPPERCUT &&
                !(p->active_char == SN_CHAR_ID_AMY && p->amy_air_mode == SN_AMY_AIR_GSTEP)) {
                if (pad_held & SN_IN_RIGHT) {
                    if (p->spring_state != 4u) p->facing_left = 0u;
                    if (p->qSpeedAirX < top_spd) {
                        p->qSpeedAirX += air_accel;
                        if (p->qSpeedAirX > top_spd) p->qSpeedAirX = top_spd;
                    }
                } else if (pad_held & SN_IN_LEFT) {
                    if (p->spring_state != 4u) p->facing_left = 1u;
                    if (p->qSpeedAirX > -top_spd) {
                        p->qSpeedAirX -= air_accel;
                        if (p->qSpeedAirX < -top_spd) p->qSpeedAirX = -top_spd;
                    }
                }
            }

            /* SA1 sub_80236C8 rising air drag (inside Player_AirInputControls):
             * skipped during Amy Giant Step (Player_Amy_80495F0 does not call Player_AirInputControls) */
            if (!(p->active_char == SN_CHAR_ID_AMY && p->amy_air_mode == SN_AMY_AIR_GSTEP) &&
                p->qSpeedAirY < 0 && (sn_u16)p->qSpeedAirY >= 0xBD00u) {
                sn_s16 drag = (sn_s16)(p->qSpeedAirX >> 5);
                if (drag != 0) {
                    p->qSpeedAirX = (sn_s16)(p->qSpeedAirX - drag);
                }
            }

            /* Variable jump height on release: ONLY on manual jumps (not Tails flight or Amy Hammer Jump/Giant Step) */
            if (!tails_was_flying &&
                !(p->active_char == SN_CHAR_ID_AMY && p->amy_air_mode != SN_AMY_AIR_NONE)) {
                sn_s16 jcut = p->underwater ? PHYS_UW_JUMP_CUT : PHYS_JUMP_CUT;
                if (p->jumping && !(pad_held & jump_mask) && p->qSpeedAirY < jcut) {
                    p->qSpeedAirY = jcut;
                }
            }

            /* Mid-air character action: Tails Flight/Swim, Knuckles Glide/Float, Amy Air Hammer/Swirl/StepSlide, or Sonic Insta-Shield */
            if (p->active_char == SN_CHAR_ID_TAILS) {
                sn_s16 jcut_t = p->underwater ? PHYS_UW_JUMP_CUT : PHYS_JUMP_CUT;
                if (!tails_was_flying && p->jumping && p->spring_state != 4u &&
                    p->qSpeedAirY >= jcut_t && (pad_pressed & jump_mask)) {
                    tails_init_flying(p);
                }
            } else if (p->active_char == SN_CHAR_ID_KNUCKLES) {
                sn_s16 jcut_k = p->underwater ? PHYS_UW_JUMP_CUT : PHYS_JUMP_CUT;
                if (p->jumping && p->knux_state == SN_KNUX_NONE &&
                    p->spring_state != 4u && p->attack_kind == SN_ATK_NONE) {
                    if (p->qSpeedAirY >= jcut_k && (pad_pressed & jump_mask)) {
                        knux_init_glide(p);
                        update_animation(p);
                        return;
                    }
                }
            } else if (p->active_char == SN_CHAR_ID_AMY) {
                if (p->amy_air_mode == SN_AMY_AIR_GSTEP) {
                    /* SA1 Player_Amy_80495F0 case 0: Attack mid-step triggers Step Hammer Slide (CHARSTATE_92) */
                    if (p->amy_step_stage == 0u && (pad_pressed & atk_mask)) {
                        p->amy_step_stage = 1u;
                        p->attack_kind = SN_ATK_AMY_STEP_SLIDE;
                        p->attack_timer = 0u;
                        p->anim_accum = 0u;
                    }
                } else if (p->amy_air_mode == SN_AMY_AIR_NONE && p->attack_kind == SN_ATK_NONE &&
                           p->spring_state != 4u && (pad_pressed & atk_mask)) {
                    /* SA1 Player_Amy_804948C: Mid-Air Hammer Swirl (DOWN+Attack, vx=0) or Super Hammer (Attack) */
                    p->attack_timer = 0u;
                    p->anim_accum = 0u;
                    if (pad_held & SN_IN_DOWN) {
                        p->attack_kind = SN_ATK_AMY_AIR_SWIRL;
                        p->qSpeedAirX = 0;
                    } else {
                        p->attack_kind = SN_ATK_AMY_AIR_HAMMER;
                    }
                    sn_sfx_play(SN_SFX_ATTACK);
                }
            } else if (p->attack_kind == SN_ATK_NONE && !p->airdash_used && p->spring_state != 4u) {
                if ((pad_pressed & atk_mask) ||
                    (p->qSpeedAirY >= PHYS_JUMP_CUT && (pad_pressed & jump_mask))) {
                    p->air_roll_lock = 0u;
                    p->airdash_used = 1u;
                    p->spring_state = 0u;
                    p->attack_kind = SN_ATK_INSTASHIELD;
                    p->attack_timer = 10u;
                    sn_sfx_play(SN_SFX_ATTACK);
                }
            }
        }

        /* Integrate position before gravity (matches SA1 Player_InAir frame step) */
        p->qWorldX += (sn_s32)p->qSpeedAirX;
        if ((p->stage_flags ^ p->prev_stage_flags) & SN_STG_GRAVITY_INV) {
            p->qSpeedAirY = (sn_s16)(-p->qSpeedAirY);
        }
        if (grav_inv) {
            p->qWorldY -= (sn_s32)p->qSpeedAirY;
        } else {
            p->qWorldY += (sn_s32)p->qSpeedAirY;
        }
        if (!tails_was_flying) {
            /* Source: build/sa1_ref/player.c:146,195-199 (no artificial 0x800 fall cap in SA1) */
            sn_s16 grav = p->underwater ? PHYS_UW_GRAVITY : (p->hurt_air ? PHYS_HURT_GRAVITY : PHYS_GRAVITY);
            p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + grav);
        }
        /* Source: sa2-main player.c Player_8047224 (CHARSTATE_BOUNCE spins +/-4/f, else decay by 2 toward 0) */
        if (p->spring_state == 4u) {
            p->rotation = p->facing_left ? (sn_u8)(p->rotation - 4u) : (sn_u8)(p->rotation + 4u);
        } else {
            sn_s8 srot = (sn_s8)p->rotation;
            if (srot < 0) {
                srot = (srot + 2 > 0) ? 0 : (sn_s8)(srot + 2);
            } else if (srot > 0) {
                srot = (srot - 2 < 0) ? 0 : (sn_s8)(srot - 2);
            }
            p->rotation = (sn_u8)srot;
        }
    }

    /* ---- WORLD BOUNDS ---- */
    min_x = SN_Q(0);
    max_x = SN_Q((sn_s32)tctx->map->px_width - 16);
    if (p->cam_lock_active) {
        sn_s32 lock_min = SN_Q((sn_s32)p->cam_lock_x + 12);
        sn_s32 lock_max = SN_Q((sn_s32)p->cam_lock_x + SN_VIRT_W - 12);
        if (lock_min > min_x) min_x = lock_min;
        if (lock_max < max_x) max_x = lock_max;
    } else {
        /* SA1 player.c:3600 clamps active boss arenas to [Q(gCamera.minX) .. Q(gCamera.maxX) - 1] */
        if (p->cam.min_x > 0) {
            min_x = SN_Q((sn_s32)p->cam.min_x);
        }
        if (p->cam.max_x > 0 && p->cam.max_x < (sn_s16)tctx->map->px_width) {
            sn_s32 cmax = SN_Q((sn_s32)p->cam.max_x);
            max_x = cmax - 1L;
        }
    }
    max_y = SN_Q((sn_s32)p->cam.max_y) - 1;
    /* SA1 clamps left/right AFTER movement (allows 1 frame overshoot past 0, then clamps to 0 with speed=0) */
    if ((p->qWorldX - (sn_s32)p->qSpeedAirX) < min_x) { p->qWorldX = min_x; p->qSpeedAirX = 0; p->qSpeedGround = 0; }
    if ((p->qWorldX - (sn_s32)p->qSpeedAirX) > max_x) { p->qWorldX = max_x; p->qSpeedAirX = 0; p->qSpeedGround = 0; }
    if (grav_inv) {
        if (p->qWorldY <= SN_Q((sn_s32)p->cam.min_y)) {
            p->dead_timer = 1u;
            return;
        }
    } else {
        if (p->qWorldY < SN_Q(24)) { p->qWorldY = SN_Q(24); if (p->qSpeedAirY < 0) p->qSpeedAirY = 0; }
        if (p->qWorldY >= max_y) {
            /* Bottom pit -> lose life and respawn at checkpoint */
            p->dead_timer = 1u;
            return;
        }
    }

    /* ---- WALL, CEILING & FLOOR COLLISION (SA1 sub_8022190 / sub_8022D6C) ---- */
    if (p->in_air) {
      if (!just_jumped) {
        /* Source: build/sa1_ref/player.c:1781-1814 (sub_8022190) quadrant dispatch */
        sn_s16 avx = (p->qSpeedAirX < 0) ? (sn_s16)(-p->qSpeedAirX) : p->qSpeedAirX;
        sn_s16 avy = (p->qSpeedAirY < 0) ? (sn_s16)(-p->qSpeedAirY) : p->qSpeedAirY;
        sn_u8 air_mode;
        if (avx == 0 && avy == 0) {
            air_mode = grav_inv ? 1u : 3u;
        } else if (avx > avy) {
            air_mode = (p->qSpeedAirX > 0) ? 3u : 1u;
        } else {
            air_mode = (p->qSpeedAirY >= 0) ? 0u : 2u;
        }

        if (air_mode == 0u) {
            /* sub_8021C4C (moving down in gravity frame) */
            sn_s32 land_base_y = p->qWorldY;
            sn_s32 min_d = -((p->qSpeedAirY >> 8) + 6);
            resolve_wall_collision(p, tctx, pad_held);
            fill_probe_box(p, &box);
            tctx->last_other_dist = 0;
            dist = grav_inv ? sn_player_probe_ceil(tctx, &box, grav_inv, rot, (sn_s32 *)0)
                            : sn_player_probe_floor(tctx, &box, grav_inv, rot, (sn_s32 *)0);
            if (dist < 0 && (dist >= min_d || tctx->last_other_dist >= min_d)) {
                sn_u8 lrot = rot[0];
                p->qWorldY = grav_inv ? (land_base_y - SN_Q(dist)) : (land_base_y + SN_Q(dist));
                p->rotation = lrot;
                p->ground_mode = rot_to_mode(lrot);
                change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                if (((lrot + 32u) & 0x40u) != 0u) {
                    sn_s16 airY;
                    p->qSpeedAirX = 0;
                    if (p->qSpeedAirY > 0x0BD0) p->qSpeedAirY = 0x0BD0;
                    airY = (p->qSpeedAirY < 0) ? (sn_s16)(-p->qSpeedAirY) : p->qSpeedAirY;
                    p->qSpeedGround = ((sn_s8)lrot < 0) ? (sn_s16)(-airY) : airY;
                } else if (((lrot + 16u) & 0x20u) == 0u) {
                    p->qSpeedAirY = 0;
                    p->qSpeedGround = p->qSpeedAirX;
                } else {
                    sn_s16 airY;
                    p->qSpeedAirY = (sn_s16)(p->qSpeedAirY >> 1);
                    airY = (p->qSpeedAirY < 0) ? (sn_s16)(-p->qSpeedAirY) : p->qSpeedAirY;
                    p->qSpeedGround = ((sn_s8)lrot < 0) ? (sn_s16)(-airY) : airY;
                }
                p->in_air = 0u;
                p->jumping = 0u;
                p->spring_state = 0u;
                p->on_platform = 0u;
                p->rolling = 0u;
                p->air_roll_lock = 0u;
                if (p->grinding) {
                    p->facing_left = 0u;
                    if (p->qSpeedGround < 0x00C0) p->qSpeedGround = 0x00C0;
                }
                p->hurt_air = 0u;
                p->airdash_used = 0u;
                p->enemy_chain = 0u;
                p->tails_fly_state = 0u;
                p->tails_fly_timer = 0u;
                p->tails_turn_timer = 0u;
                p->amy_air_mode = SN_AMY_AIR_NONE;
                p->amy_step_stage = 0u;
                if (p->attack_kind == SN_ATK_KNUX_UPPERCUT || p->attack_kind == SN_ATK_AIRDASH ||
                    p->attack_kind == SN_ATK_AMY_AIR_HAMMER || p->attack_kind == SN_ATK_AMY_AIR_SWIRL ||
                    p->attack_kind == SN_ATK_AMY_STEP_SLIDE) {
                    p->attack_kind = SN_ATK_NONE;
                    p->attack_timer = 0u;
                }
            }
        } else if (air_mode == 2u) {
            /* sub_8021DB8 (moving up in gravity frame) with ceiling-curve re-attachment (player.c:1555-1580) */
            resolve_wall_collision(p, tctx, pad_held);
            fill_probe_box(p, &box);
            dist = grav_inv ? sn_player_probe_floor(tctx, &box, grav_inv, rot, (sn_s32 *)0)
                            : sn_player_probe_ceil(tctx, &box, grav_inv, rot, (sn_s32 *)0);
            if (dist <= 0 && dist > -16) {
                sn_u8 crot = rot[0];
                p->qWorldY = grav_inv ? (p->qWorldY + SN_Q(dist)) : (p->qWorldY - SN_Q(dist));
                if (((crot + 32u) & 0x40u) != 0u && ((sn_s16)(sn_s8)crot - 0x40) > 0) {
                    sn_s16 spd = (p->qSpeedAirY < 0) ? (sn_s16)(-p->qSpeedAirY) : p->qSpeedAirY;
                    p->rotation = crot;
                    p->ground_mode = rot_to_mode(crot);
                    change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                    p->qSpeedGround = spd;
                    p->in_air = 0u;
                    p->jumping = 0u;
                    p->spring_state = 0u;
                    p->on_platform = 0u;
                    p->rolling = 0u;
                    p->air_roll_lock = 0u;
                    p->hurt_air = 0u;
                    p->airdash_used = 0u;
                    p->enemy_chain = 0u;
                    p->tails_fly_state = 0u;
                    p->tails_fly_timer = 0u;
                    p->tails_turn_timer = 0u;
                    p->amy_air_mode = SN_AMY_AIR_NONE;
                    p->amy_step_stage = 0u;
                } else {
                    if (p->qSpeedAirY < 0) p->qSpeedAirY = 0;
                }
            }
        } else {
            /* SA1 sub_8021EE4 (left, air_mode==1) / sub_802203C (right, air_mode==3):
             * single-point wall probe at playerY = I(qWorldY) and +/- (3 + off_x) */
            fill_probe_box(p, &box);
            box.offY = 0;
            box.offX = (sn_s8)((p->off_x ? p->off_x : PHYS_OFF_X) + 1);
            if (air_mode == 1u) {
                dist = sn_player_probe_left(tctx, &box, grav_inv, rot, (sn_s32 *)0);
                if (dist <= 0 && dist > -20) {
                    p->qWorldX -= SN_Q(dist);
                    p->qSpeedAirX = 0;
                    p->qSpeedGround = p->qSpeedAirY;
                }
            } else {
                dist = sn_player_probe_right(tctx, &box, grav_inv, rot, (sn_s32 *)0);
                if (dist <= 0 && dist > -20) {
                    p->qWorldX += SN_Q(dist);
                    p->qSpeedAirX = 0;
                    p->qSpeedGround = p->qSpeedAirY;
                }
            }
            fill_probe_box(p, &box);
            dist = grav_inv ? sn_player_probe_floor(tctx, &box, grav_inv, rot, (sn_s32 *)0)
                            : sn_player_probe_ceil(tctx, &box, grav_inv, rot, (sn_s32 *)0);
            if (dist <= 0) {
                p->qWorldY = grav_inv ? (p->qWorldY + SN_Q(dist)) : (p->qWorldY - SN_Q(dist));
                if (p->qSpeedAirY < 0) p->qSpeedAirY = 0;
            } else if (p->qSpeedAirY >= 0) {
                sn_s32 land_base_y = p->qWorldY;
                dist = grav_inv ? sn_player_probe_ceil(tctx, &box, grav_inv, rot, (sn_s32 *)0)
                                : sn_player_probe_floor(tctx, &box, grav_inv, rot, (sn_s32 *)0);
                if (dist <= 0 && dist >= -24) {
                    p->qWorldY = grav_inv ? (land_base_y - SN_Q(dist)) : (land_base_y + SN_Q(dist));
                    p->rotation = rot[0];
                    p->ground_mode = rot_to_mode(rot[0]);
                    change_shift_offsets(p, PHYS_OFF_X, PHYS_OFF_Y);
                    p->qSpeedAirY = 0;
                    p->qSpeedGround = p->qSpeedAirX;
                    p->in_air = 0u;
                    p->jumping = 0u;
                    p->spring_state = 0u;
                    p->on_platform = 0u;
                    p->rolling = 0u;
                    if (p->grinding) {
                        p->facing_left = 0u;
                        if (p->qSpeedGround < 0x00C0) p->qSpeedGround = 0x00C0;
                    }
                    p->hurt_air = 0u;
                    p->airdash_used = 0u;
                    p->enemy_chain = 0u;
                    p->tails_fly_state = 0u;
                    p->tails_fly_timer = 0u;
                    p->tails_turn_timer = 0u;
                    p->amy_air_mode = SN_AMY_AIR_NONE;
                    p->amy_step_stage = 0u;
                    if (p->attack_kind == SN_ATK_KNUX_UPPERCUT || p->attack_kind == SN_ATK_AIRDASH ||
                        p->attack_kind == SN_ATK_AMY_AIR_HAMMER || p->attack_kind == SN_ATK_AMY_AIR_SWIRL ||
                        p->attack_kind == SN_ATK_AMY_STEP_SLIDE) {
                        p->attack_kind = SN_ATK_NONE;
                        p->attack_timer = 0u;
                    }
                }
            }
        }
      }
    } else {
        sn_u8 phys_mode = rot_to_mode(rot_for_grav(p->rotation, grav_inv));
        /* Grinding maintains forward speed while still following sloped rail terrain below */
        if (p->grinding) {
            p->rolling = 0u;
            if (p->qSpeedGround < 0x0100 && p->qSpeedGround > -0x0100) {
                p->qSpeedGround = p->facing_left ? -0x0100 : 0x0100;
            }
        }
        /* Bidirectional 4-quadrant surface adhesion for 360-degree loops (SA1 sub_8022D6C) */
        if (p->on_platform) {
            /* SA1 sub_8022D6C (player.c:2745): skip terrain floor probe while MOVESTATE_STOOD_ON_OBJ */
            p->rotation = 0u;
            p->ground_mode = 0u;
        } else if (phys_mode == 0u) {
            sn_s32 abs_vx = (p->qSpeedAirX < 0) ? -(sn_s32)p->qSpeedAirX : (sn_s32)p->qSpeedAirX;
            sn_s32 max_snap = (abs_vx >> 8) + 3;
            sn_s32 snap_cap = p->grinding ? 14 : 11;
            fill_probe_box(p, &box);
            if (max_snap > snap_cap) max_snap = snap_cap;
            dist = sn_player_sensor_floor(tctx, &box, rot, (sn_s32 *)0);
            if (dist < -11) {
                /* SA1 sub_80228C0: return without changing pos or rotation */
            } else if (dist <= max_snap) {
                p->qWorldY += SN_Q(dist);
                if ((rot[0] & 1u) == 0u) {
                    sn_u8 lrot = rot_for_grav(rot[0], grav_inv);
                    p->rotation = lrot;
                    p->ground_mode = rot_to_mode(lrot);
                }
            } else {
                p->in_air = 1u;
                sn_player_clear_grinding(p);
                p->pushing = 0u;
            }
        } else if (phys_mode == 3u) {
            /* Right wall (SA1 sub_8022C44): sensor Y spread is +/-(2 + offX) */
            sn_s32 abs_vy = (p->qSpeedAirY < 0) ? -(sn_s32)p->qSpeedAirY : (sn_s32)p->qSpeedAirY;
            sn_s32 max_snap = (abs_vy >> 8) + 3;
            if (max_snap > 11) max_snap = 11;
            dist = sensor_right_sa1(tctx, p, rot);
            if (dist < -11) {
                /* SA1 sub_8022C44: return without changing pos or rotation */
            } else if (dist <= max_snap) {
                p->qWorldX += SN_Q(dist);
                if ((rot[0] & 1u) == 0u) {
                    sn_u8 lrot = rot_for_grav(rot[0], grav_inv);
                    p->rotation = lrot;
                    p->ground_mode = rot_to_mode(lrot);
                }
            } else {
                p->in_air = 1u;
                p->pushing = 0u;
            }
        } else if (phys_mode == 2u) {
            /* Ceiling (SA1 sub_80229EC) */
            sn_s32 abs_vx = (p->qSpeedAirX < 0) ? -(sn_s32)p->qSpeedAirX : (sn_s32)p->qSpeedAirX;
            sn_s32 max_snap = (abs_vx >> 8) + 3;
            if (max_snap > 11) max_snap = 11;
            dist = sensor_ceil_sa1(tctx, p, rot);
            if (dist < -11) {
                /* SA1 sub_80229EC: return without changing pos or rotation */
            } else if (dist <= max_snap) {
                p->qWorldY -= SN_Q(dist);
                if ((rot[0] & 1u) == 0u) {
                    sn_u8 lrot = rot_for_grav(rot[0], grav_inv);
                    p->rotation = lrot;
                    p->ground_mode = rot_to_mode(lrot);
                }
            } else {
                p->in_air = 1u;
                p->pushing = 0u;
            }
        } else {
            /* Left wall (SA1 sub_8022B18): sensor Y spread is +/-(2 + offX) */
            sn_s32 abs_vy = (p->qSpeedAirY < 0) ? -(sn_s32)p->qSpeedAirY : (sn_s32)p->qSpeedAirY;
            sn_s32 max_snap = (abs_vy >> 8) + 3;
            if (max_snap > 11) max_snap = 11;
            dist = sensor_left_sa1(tctx, p, rot);
            if (dist < -11) {
                /* SA1 sub_8022B18: return without changing pos or rotation */
            } else if (dist <= max_snap) {
                p->qWorldX -= SN_Q(dist);
                if ((rot[0] & 1u) == 0u) {
                    sn_u8 lrot = rot_for_grav(rot[0], grav_inv);
                    p->rotation = lrot;
                    p->ground_mode = rot_to_mode(lrot);
                }
            } else {
                p->in_air = 1u;
                p->pushing = 0u;
            }
        }
        /* SA1 PLAYERFN_UPDATE_UNK2A (sa2-main player.c:118-130).
         * Note: SA1 leaves MOVESTATE_IN_AIR set after sub_8022D6C over the empty HalfPipe gap so
         * camera deadzone matches retail; Task_HalfPipeStart/End (0x2000) clears it next frame. */
        if (!p->in_air) {
            if (p->control_lock > 0u) {
                p->control_lock--;
            } else if (((p->rotation + 0x20u) & 0xC0u) != 0u) {
                sn_s16 abs_gs = (p->qSpeedGround < 0) ? (sn_s16)(-p->qSpeedGround) : p->qSpeedGround;
                if (abs_gs < PHYS_LOOP_MIN_SPD) {
                    p->qSpeedGround = 0;
                    p->in_air = 1u;
                    p->control_lock = 30u;
                }
            }
        }
    }

    /* ---- EDGE BALANCE CHECK (probe once on stop; idle_timer stays 0 while balancing) ---- */
    if (p->qSpeedGround > -0x0028 && p->qSpeedGround < 0x0028 &&
        !p->in_air && p->idle_timer <= 1u && p->ground_mode == 0u && !p->on_platform && !p->crouching &&
        !p->looking_up && !p->rolling && !p->spindashing && !p->pushing &&
        p->attack_kind == SN_ATK_NONE &&
        (p->rotation <= 0x08u || p->rotation >= 0xF8u)) {
        sn_s16 epx = (sn_s16)(p->qWorldX >> 8);
        sn_s16 epy = (sn_s16)(p->qWorldY >> 8);
        sn_s16 ey4  = grav_inv ? (sn_s16)(epy - PHYS_OFF_Y - 4)  : (sn_s16)(epy + PHYS_OFF_Y + 4);
        sn_s16 ey12 = grav_inv ? (sn_s16)(epy - PHYS_OFF_Y - 12) : (sn_s16)(epy + PHYS_OFF_Y + 12);
        sn_u8  l_sol = (sn_u8)(
            sn_coll_height_y(tctx, ey4,  epx - 6, (sn_u32)p->layer) != 0 ||
            sn_coll_height_y(tctx, ey12, epx - 6, (sn_u32)p->layer) != 0
        );
        sn_u8  r_sol = (sn_u8)(
            sn_coll_height_y(tctx, ey4,  epx + 6, (sn_u32)p->layer) != 0 ||
            sn_coll_height_y(tctx, ey12, epx + 6, (sn_u32)p->layer) != 0
        );
        /* Never balance when standing beside a solid vertical cliff wall at chest height */
        if (l_sol != r_sol &&
            sn_coll_height_x(tctx, epx + 10, epy, (sn_u32)p->layer) == 0 &&
            sn_coll_height_x(tctx, epx - 10, epy, (sn_u32)p->layer) == 0) {
            if (l_sol && !r_sol) {
                p->balancing = p->facing_left ? 2u : 1u;
                p->idle_timer = 0u;
            } else if (r_sol && !l_sol) {
                p->balancing = p->facing_left ? 1u : 2u;
                p->idle_timer = 0u;
            }
        }
    }

    /* ---- ANIMATION ---- */
    update_animation(p);
}
