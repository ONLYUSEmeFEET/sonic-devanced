#include "sn_boss_z7.h"
#include "sn_math.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 7 Act 1 (X-Zone) Boss Gauntlet:
 *   - Boss X1: Egg Wrecker   (864, 624), 4 hits, pendulum ball + 4 chains (NONMATCH +22 Y fix)
 *   - Boss X2: Egg Drillster (1632, 688), 4 hits, gBossIndex skip guard, drill launch, 4 wheels
 *   - Boss X3: Egg X         (2504, 280), 8 hits, rotary shield ring, ROM weight table,
 *              bombs, laser (all 4 NONMATCH fixes), grapple claw (NONMATCH angle clamp fix), dash
 *
 * Lifted from GBA Sonic Advance (Europe, ASOP) ROM + sa2-main reference sources.
 */

#define X1_ORIG_X   864
#define X1_ORIG_Y   624
#define X2_ORIG_X   1632
#define X2_ORIG_Y   688
#define X3_ORIG_X   2504
#define X3_ORIG_Y   280

/* Boss X1 slot indices */
#define X1_S_OSC_ANG   0u
#define X1_S_PEND_ANG  1u
#define X1_B_SPAWNED   0u
#define X1_B_CAP_ACT   1u
#define X1_B_CAP_T     2u
#define X1_B_BALL_ST   3u  /* 0=gone, 1=drop-in, 2=swing */
#define X1_B_BALL_T    4u
#define X1_B_CH_ST     5u  /* 5..8 */
#define X1_B_CH_T      9u  /* 9..12 */

/* Boss X2 slot indices */
#define X2_Q_DRILL_X   0u
#define X2_Q_DRILL_Y   1u
#define X2_Q_WH_X      2u  /* 2..5 */
#define X2_Q_WH_Y      6u  /* 6..9 */
#define X2_S_DRILL_VX  0u
#define X2_S_WH_OX     1u  /* 1..4 */
#define X2_S_WH_OY     5u  /* 5..8 */
#define X2_S_WH_VX     9u  /* 9..12 */
#define X2_S_WH_VY     13u /* 13..16 */
#define X2_B_SPAWNED   0u
#define X2_B_DRILL_ST  1u  /* 0=gone, 1=attached, 2=launched */
#define X2_B_DRILL_T   2u
#define X2_B_DRILL_HF  3u
#define X2_B_WH_ST     4u  /* 4..7: 0=gone, 1=attached, 2=detached */

/* Boss X3 slot indices */
#define X3_Q_AX        0u
#define X3_Q_ROT_Y     1u
#define X3_Q_BOMB_X    2u  /* 2..3 */
#define X3_Q_BOMB_Y    4u  /* 4..5 */
#define X3_Q_CLAW_LEN  6u
#define X3_Q_CLAW_MAX  7u
#define X3_Q_CLAW_DX   8u  /* defeat drop world Q24.8 X */
#define X3_Q_CLAW_DY   9u  /* defeat drop world Q24.8 Y */
#define X3_S_BOB_ANG   0u
#define X3_S_ROT_VY    1u
#define X3_S_BOMB_VX   2u  /* 2..3 */
#define X3_S_BOMB_VY   4u  /* 4..5 */
#define X3_S_CLAW_T    6u
#define X3_S_CLAW_OX   7u
#define X3_S_CLAW_OY   8u
#define X3_S_CLAW_ANG  9u
#define X3_S_CLAW_PANG 10u
#define X3_S_CLAW_STEP 11u
#define X3_S_CLAW_SPD  12u
#define X3_B_ATK_KIND  0u
#define X3_B_ROT_ACT   1u
#define X3_B_ROT_SUB   2u
#define X3_B_ROT_TGT   3u
#define X3_B_ROT_FLG   4u
#define X3_B_ROT_VAR   5u
#define X3_B_ROT_AT    6u
#define X3_B_ROT_AO    7u
#define X3_B_ROT_T     8u
#define X3_B_BOMB_ACT  9u  /* 9..10 */
#define X3_B_BOMB_GRV  11u /* 11..12 */
#define X3_B_CLAW_ACT  13u /* 0=none, 1=active, 2=defeat_drop */
#define X3_B_CLAW_ST   14u /* 0..9 */
#define X3_B_CLAW_GRAB 15u
#define X3_B_CLAW_HF   16u
#define X3_B_CLAW_VAR  17u
#define X3_B_CLAW_AT   18u
#define X3_B_CLAW_AO   19u
#define X3_B_CLAW_LNK  20u

/* SA1 Europe ROM anim durations (verified from gAnimations @ 0x101F7C):
 *   Anim 686 (X1 Eggman) & 680 (X2 Eggman): v0=1, v1=36, v2=24
 *   Anim 691 (X3 Eggman): v0=1, v1=75, v2=24, v3=36
 *   Anim 688 (X3 Rotary): v2..7=4, v8..13=16, v14..19=4
 *   Anim 689 (X3 Hand):   v0=1, v1=1, v2=10 */
static const sn_u8 k_x12_egg_dur[3] = { 1u, 36u, 24u };
static const sn_u8 k_x3_egg_dur[4]  = { 1u, 75u, 24u, 36u };
static const sn_u8 k_x3_hand_dur[3] = { 1u, 1u, 10u };

/* SA1 Europe ROM 0x084ACF1C..0x084ACF3B: Boss X3 AI attack weight tables (sum = 100) */
static const sn_s8 k_x3_w_gnd_near[4] = { 30, 10, 30, 30 };
static const sn_s8 k_x3_w_air_near[4] = { 50, 50,  0,  0 };
static const sn_s8 k_x3_w_gnd_far[4]  = { 20, 40, 20, 20 };
static const sn_s8 k_x3_w_air_far[4]  = { 30, 50,  0, 20 };

/* Boss X1 pendulum chain radii * 4 (rad = i*14 + 13 -> 52, 108, 164, 220; avoids loop mul) */
static const sn_s16 k_x1_ch_rad4[4] = { 52, 108, 164, 220 };

/* Boss X2 wheel visual offsets (1:1 retail SA1 centers, left-facing: 0=near front, 1=far front,
 * 2=near rear, 3=far rear) and defeat launch velocities (SA1 Task_8036810) */
static const sn_s8  k_x2_wh_dx[4]  = { -10, -26, 22, 6 };
static const sn_s16 k_x2_wh_vx[4]  = { -0x00C0, -0x0100, 0x0100, 0x00E0 };
static const sn_s16 k_x2_wh_vy[4]  = { -0x01B0, -0x0180, -0x0190, -0x01A0 };

/* SA1 sprite.c sub_8004418 octant base table */
static const sn_u8 k_b7_atan_oct[8] = {
    1u, 0u, 2u, 3u, 6u, 7u, 5u, 4u
};

/* ---------- Shared math, RNG, and collision helpers ---------- */

static void b7_clear_slots(SnBossZ7 *b) {
    sn_u8 i;
    for (i = 0u; i < SN_BZ7_QSLOTS; ++i) b->qslot[i] = 0L;
    for (i = 0u; i < SN_BZ7_SSLOTS; ++i) b->sslot[i] = 0;
    for (i = 0u; i < SN_BZ7_BSLOTS; ++i) b->bslot[i] = 0u;
}

/* SA1 CreatePreBossCameraPan (priority 0x2000 > UpdateCamera 0xF00):
 * Initializes min_y/max_y immediately and starts 1 px/f panning on the next frame. */
static void b7_pan_to(SnBossZ7 *b, SnPlayerState *p, sn_s16 min_y, sn_s16 max_y) {
    p->cam.pan_active = 0u;
    p->cam.min_y = p->cam.y;
    p->cam.max_y = (sn_s16)(p->cam.y + SN_VIRT_H);
    if ((sn_s32)max_y > (sn_s32)p->cam.max_y) {
        p->cam.max_y = (sn_s16)(p->cam.y + 320);
    }
    b->pan_defer = 1u;
    b->pan_min_y = min_y;
    b->pan_max_y = max_y;
}

static sn_u8 b7_mod100(sn_u32 v) {
    /* Unsigned (v % 100) using only 16-bit arithmetic (65536 % 100 == 36, zero C9H_divls) */
    sn_u16 hi = (sn_u16)(v >> 16);
    sn_u16 lo = (sn_u16)(v & 0xFFFFUL);
    sn_u16 mhi = (sn_u16)(hi % 100u);
    sn_u16 mlo = (sn_u16)(lo % 100u);
    sn_u16 sum = (sn_u16)((sn_u16)(mhi * 36u) + mlo);
    return (sn_u8)(sum % 100u);
}

static sn_s8 b7_smod100(sn_s32 v) {
    /* Signed (v % 100) in -99..+99 matching ARM __modsi3 (zero C9H_divls) */
    if (v < 0L) {
        sn_u32 mag = (sn_u32)(0UL - (sn_u32)v);
        return (sn_s8)(0 - (sn_s16)b7_mod100(mag));
    }
    return (sn_s8)b7_mod100((sn_u32)v);
}

/* 32-bit unsigned square of u16 without C9H_mulls */
static sn_u32 b7_sq_u16(sn_u16 a) {
    sn_u32 acc = 0UL;
    sn_u32 cur = (sn_u32)a;
    sn_u16 m = a;
    while (m != 0u) {
        if ((m & 1u) != 0u) {
            acc += cur;
        }
        cur <<= 1;
        m >>= 1;
    }
    return acc;
}

/* Integer square root matching GBA BIOS Sqrt (zero mul/div) */
static sn_u16 b7_isqrt32(sn_u32 n) {
    sn_u32 res = 0UL;
    sn_u32 bit = 0x40000000UL;
    while (bit > n) {
        bit >>= 2;
    }
    while (bit != 0UL) {
        sn_u32 t = res + bit;
        if (n >= t) {
            n -= t;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return (sn_u16)res;
}

/* SA1 sprite.c sub_8004418: 10-bit vector-to-angle (0..1023, or -1 if 0,0) */
static sn_s16 b7_atan2(sn_s16 x, sn_s16 y) {
    sn_u8  idx = 0u;
    sn_u8  oct;
    sn_u16 ux;
    sn_u16 uy;
    sn_u16 frac;
    sn_u16 res;

    if ((x | y) == 0) {
        return -1;
    }
    if (x <= 0) {
        x = (sn_s16)(-x);
        idx = 4u;
    }
    if (y <= 0) {
        y = (sn_s16)(-y);
        idx = (sn_u8)(idx + 2u);
    }
    ux = (sn_u16)x;
    uy = (sn_u16)y;
    if (ux >= uy) {
        sn_u16 num = (sn_u16)(uy << 7);
        frac = (ux == 0u) ? num : (sn_u16)(num / ux);
    } else {
        sn_u16 num = (sn_u16)(ux << 7);
        idx = (sn_u8)(idx + 1u);
        frac = (uy == 0u) ? num : (sn_u16)(num / uy);
    }
    oct = k_b7_atan_oct[idx];
    if (oct & 1u) {
        frac = (sn_u16)(128u - frac);
    }
    res = (sn_u16)((frac + (sn_u16)((sn_u16)oct << 7)) & 0x03FFu);
    return (sn_s16)res;
}

static int b7_hb_overlap(sn_s16 x0, sn_s16 y0, sn_s8 l0, sn_s8 t0, sn_s8 r0, sn_s8 b0,
                         sn_s16 x1, sn_s16 y1, sn_s8 l1, sn_s8 t1, sn_s8 r1, sn_s8 b1) {
    sn_s16 ax0 = (sn_s16)(x0 + (sn_s16)l0);
    sn_s16 ax1 = (sn_s16)(x0 + (sn_s16)r0);
    sn_s16 bx0 = (sn_s16)(x1 + (sn_s16)l1);
    sn_s16 bx1 = (sn_s16)(x1 + (sn_s16)r1);
    sn_s16 ay0;
    sn_s16 ay1;
    sn_s16 by0;
    sn_s16 by1;
    if (ax0 > bx1 || bx0 > ax1) {
        return 0;
    }
    ay0 = (sn_s16)(y0 + (sn_s16)t0);
    ay1 = (sn_s16)(y0 + (sn_s16)b0);
    by0 = (sn_s16)(y1 + (sn_s16)t1);
    by1 = (sn_s16)(y1 + (sn_s16)b1);
    if (ay0 > by1 || by0 > ay1) {
        return 0;
    }
    return 1;
}

static int b7_hb_overlap_flip(sn_s16 x0, sn_s16 y0, sn_s8 l0, sn_s8 t0, sn_s8 r0, sn_s8 b0,
                              sn_u8 hflip, sn_s16 x1, sn_s16 y1, sn_s8 l1, sn_s8 t1, sn_s8 r1, sn_s8 b1) {
    sn_s8 fl = hflip ? (sn_s8)(-r0) : l0;
    sn_s8 fr = hflip ? (sn_s8)(-l0) : r0;
    return b7_hb_overlap(x0, y0, fl, t0, fr, b0, x1, y1, l1, t1, r1, b1);
}

/* SA1 Coll_Player_Enemy: returns 0=NONE, 1=HIT_ENEMY, 2=HIT_PLAYER */
static sn_u8 b7_coll_player_enemy(SnPlayerState *p, SnEntityWorld *w,
                                  sn_s16 wx, sn_s16 wy,
                                  sn_s8 l, sn_s8 t, sn_s8 r, sn_s8 bot, sn_u8 hflip) {
    sn_s16 px;
    sn_s16 py;
    sn_s16 fl;
    sn_s16 fr;

    if (p->dead_timer > 0u) {
        return 0u;
    }
    px = (sn_s16)(p->qWorldX >> 8);
    fl = hflip ? (sn_s16)(0 - (sn_s16)r) : (sn_s16)l;
    fr = hflip ? (sn_s16)(0 - (sn_s16)l) : (sn_s16)r;
    /* Lossless AABB early-out: max player hb1 is [-48..48, -42..33], hb0 is [-8..8, -13..16] */
    if ((sn_s16)(px + 48) < (sn_s16)(wx + fl) || (sn_s16)(px - 48) > (sn_s16)(wx + fr)) {
        return 0u;
    }
    py = (sn_s16)(p->qWorldY >> 8);
    if ((sn_s16)(py + 33) < (sn_s16)(wy + (sn_s16)t) || (sn_s16)(py - 42) > (sn_s16)(wy + (sn_s16)bot)) {
        return 0u;
    }

    if (sn_player_hb1_active(p)) {
        sn_s8 al = (p->in_air && p->airdash_used != 0u) ? -14 : sn_player_hb1_l(p);
        sn_s8 at = (p->in_air && p->airdash_used != 0u) ? -14 : sn_player_hb1_t(p);
        sn_s8 ar = (p->in_air && p->airdash_used != 0u) ?  14 : sn_player_hb1_r(p);
        sn_s8 ab = (p->in_air && p->airdash_used != 0u) ?  14 : sn_player_hb1_b(p);
        if (b7_hb_overlap_flip(wx, wy, l, t, r, bot, hflip, px, py, al, at, ar, ab)) {
            if (p->active_char == SN_CHAR_ID_AMY) {
                p->qSpeedAirX = (sn_s16)(p->qSpeedAirX >> 1);
            } else {
                p->qSpeedAirX = (sn_s16)(-p->qSpeedAirX);
            }
            p->qSpeedAirY = (sn_s16)(-p->qSpeedAirY);
            return 1u;
        }
    }

    if ((sn_s16)(px + 8) < (sn_s16)(wx + fl) || (sn_s16)(px - 8) > (sn_s16)(wx + fr) ||
        (sn_s16)(py + 16) < (sn_s16)(wy + (sn_s16)t) || (sn_s16)(py - 13) > (sn_s16)(wy + (sn_s16)bot)) {
        return 0u;
    }
    if (b7_hb_overlap_flip(wx, wy, l, t, r, bot, hflip, px, py,
                           sn_player_hb0_l(p), sn_player_hb0_t(p),
                           sn_player_hb0_r(p), sn_player_hb0_b(p))) {
        sn_entities_hurt_player(w, p, wx);
        return 2u;
    }
    return 0u;
}

/* SA1 sub_800BF10 / sub_800BFEC / sub_800C1E8: always damages player on body overlap */
static sn_u8 b7_coll_hazard_player(SnPlayerState *p, SnEntityWorld *w,
                                   sn_s16 wx, sn_s16 wy,
                                   sn_s8 l, sn_s8 t, sn_s8 r, sn_s8 bot, sn_u8 hflip) {
    sn_s16 px;
    sn_s16 py;
    sn_s16 fl;
    sn_s16 fr;

    if (p->dead_timer > 0u) {
        return 0u;
    }
    px = (sn_s16)(p->qWorldX >> 8);
    fl = hflip ? (sn_s16)(0 - (sn_s16)r) : (sn_s16)l;
    fr = hflip ? (sn_s16)(0 - (sn_s16)l) : (sn_s16)r;
    /* Lossless AABB early-out: player hb0 is always within [-8..8, -13..16] */
    if ((sn_s16)(px + 8) < (sn_s16)(wx + fl) || (sn_s16)(px - 8) > (sn_s16)(wx + fr)) {
        return 0u;
    }
    py = (sn_s16)(p->qWorldY >> 8);
    if ((sn_s16)(py + 16) < (sn_s16)(wy + (sn_s16)t) || (sn_s16)(py - 13) > (sn_s16)(wy + (sn_s16)bot)) {
        return 0u;
    }

    if (b7_hb_overlap_flip(wx, wy, l, t, r, bot, hflip, px, py,
                           sn_player_hb0_l(p), sn_player_hb0_t(p),
                           sn_player_hb0_r(p), sn_player_hb0_b(p))) {
        sn_entities_hurt_player(w, p, wx);
        return 2u;
    }
    return 0u;
}

/* SA1 sub_800C2B8: grab check without immediate damage (requires invuln == 0 & invinc == 0) */
static sn_u8 b7_coll_grab_player(const SnPlayerState *p,
                                 sn_s16 wx, sn_s16 wy,
                                 sn_s8 l, sn_s8 t, sn_s8 r, sn_s8 bot, sn_u8 hflip) {
    sn_s16 px;
    sn_s16 py;
    sn_s16 fl;
    sn_s16 fr;

    if (p->dead_timer > 0u || p->invuln_timer > 0u || p->invinc_timer > 0u) {
        return 0u;
    }
    px = (sn_s16)(p->qWorldX >> 8);
    fl = hflip ? (sn_s16)(0 - (sn_s16)r) : (sn_s16)l;
    fr = hflip ? (sn_s16)(0 - (sn_s16)l) : (sn_s16)r;
    if ((sn_s16)(px + 8) < (sn_s16)(wx + fl) || (sn_s16)(px - 8) > (sn_s16)(wx + fr)) {
        return 0u;
    }
    py = (sn_s16)(p->qWorldY >> 8);
    if ((sn_s16)(py + 16) < (sn_s16)(wy + (sn_s16)t) || (sn_s16)(py - 13) > (sn_s16)(wy + (sn_s16)bot)) {
        return 0u;
    }

    if (b7_hb_overlap_flip(wx, wy, l, t, r, bot, hflip, px, py,
                           sn_player_hb0_l(p), sn_player_hb0_t(p),
                           sn_player_hb0_r(p), sn_player_hb0_b(p))) {
        return 2u;
    }
    return 0u;
}

static void b7_set_egg_var(SnBossZ7 *b, sn_u8 v) {
    b->egg_var = v;
    b->egg_anim_t = 0u;
    b->egg_anim_over = 0u;
}

static void b7_tick_egg_anim(SnBossZ7 *b, sn_u8 is_x3) {
    sn_u8 t;
    sn_u8 dur;
    if (b->egg_anim_over) {
        return;
    }
    t = (sn_u8)(b->egg_anim_t + 1u);
    b->egg_anim_t = t;
    if (is_x3) {
        dur = (b->egg_var < 4u) ? k_x3_egg_dur[b->egg_var] : 1u;
    } else {
        dur = (b->egg_var < 3u) ? k_x12_egg_dur[b->egg_var] : 1u;
    }
    if (t > dur) {
        b->egg_anim_over = 1u;
    }
}

/* SA1 sub_8034EE0 / sub_8036478 / sub_8038420: consume 3 RNG calls + sub_8017540 explosion (+1 RNG) */
static void b7_spawn_defeat_fx(SnPlayerState *p, SnEntityWorld *w, sn_s16 wx, sn_s16 wy, sn_s16 y_bias) {
    sn_u32 r3;
    sn_s16 ex;
    sn_s16 ey;
    (void)sn_player_pseudo_random(p);
    (void)sn_player_pseudo_random(p);
    r3 = sn_player_pseudo_random(p);
    ex = (sn_s16)((wx + (sn_s16)(r3 & 0x3FUL)) - 32);
    ey = (sn_s16)(wy + y_bias - (sn_s16)((r3 >> 16) & 0x3FUL));
    sn_entities_spawn_boss_explosion(w, p, ex, ey);
}

/* =========================================================================
 * Boss X1: Egg Wrecker (864, 624), 4 hits
 * ========================================================================= */

static void b7_x1_activate(SnBossZ7 *b) {
    b7_clear_slots(b);
    b->active_boss = SN_BZ7_X1;
    b->state = SN_BZ7_INIT;
    b->sub = 0u;
    b->hits = 0u;
    b->invuln = 0u;
    b->combat_ready = 0u;
    b->hflip = 0u;
    b->egg_var = 0u;
    b->egg_anim_t = 0u;
    b->egg_anim_over = 0u;
    b->timer = 120u;
    b->cur_x = X1_ORIG_X;
    b->cur_y = X1_ORIG_Y;
    b->qx = 0x4000L;
    b->qy = -0x6000L;
    b->qvx = 0L;
    b->qvy = 0L;
}

static void b7_x1_spawn_children(SnBossZ7 *b) {
    sn_u8 i;
    b->bslot[X1_B_SPAWNED] = 1u;
    b->bslot[X1_B_CAP_ACT] = 1u;
    b->bslot[X1_B_CAP_T] = 64u;
    b->bslot[X1_B_BALL_ST] = 1u;
    b->bslot[X1_B_BALL_T] = 64u;
    for (i = 0u; i < 4u; ++i) {
        b->bslot[X1_B_CH_ST + i] = 1u;
        b->bslot[X1_B_CH_T + i] = 64u;
    }
}

static void b7_x1_draw_body(const SnBossZ7 *b, SnEntityWorld *w, sn_s16 wx, sn_s16 wy) {
    sn_u16 espr = OBJ_SPR_BOSSX1_EGGMAN;
    sn_s16 ey = (sn_s16)(wy - 10);
    if (b->egg_var == 1u) {
        espr = OBJ_SPR_BOSSX1_EGG_LAUGH;
    } else if (b->egg_var == 2u) {
        espr = OBJ_SPR_BOSSX1_EGG_HURT;
    }
    /* Chassis renders at 1:1 native 47x40 on SCR2 (0 OAM cells).
     * 24x14 Eggman (6c, bottom-anchored) sits at (wx +/- 4, wy - 10) flush on cockpit rim y=-10.
     * Pass constant hflip (1u/0u) so NgpCraft never emits extz WA clobbering espr in WA. */
    if (b->hflip != 0u) {
        sn_entities_add_draw(w, (sn_s16)(wx - 4), ey, espr, 1u);
    } else {
        sn_entities_add_draw(w, (sn_s16)(wx + 4), ey, espr, 0u);
    }
}

static void b7_x1_step_children_fast(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w,
                                     sn_s16 cur_x, sn_s16 cur_y) {
    /* Steady-state combat fast path (bit-exact ball hitbox/PRNG; unrolled 4-chain draw
     * avoids 8 cross-TU SN_MUL_S16_SHR8 calls, loop overhead, and bslot indexing). */
    sn_s16 pend_ang;
    sn_s16 c14;
    sn_s16 s14;
    sn_s16 c_u;
    sn_s16 s_u;
    sn_s16 c_acc;
    sn_s16 s_acc;
    sn_s16 c_stp;
    sn_s16 s_stp;
    sn_s16 cur_y22 = (sn_s16)(cur_y + 22);
    sn_s16 bx;
    sn_s16 by;
    sn_s16 px;
    sn_s16 py;
    sn_u16 bspr = (b->anim_tick & 4u) ? OBJ_SPR_BOSSX1_BALL_1 : OBJ_SPR_BOSSX1_BALL_0;

    pend_ang = b->sslot[X1_S_PEND_ANG];
    c14 = SN_COS((sn_u16)pend_ang);
    s14 = SN_SIN((sn_u16)(pend_ang & 0x1FF));

    /* 1. Mount */
    sn_entities_add_draw(w, cur_x, (sn_s16)(cur_y + 24), OBJ_SPR_BOSSX1_MOUNT, 0u);

    /* 2. Four chain links (radii 13, 27, 41, 55; linear step 14; fits s16: 256*55=14080) */
    c_u = (sn_s16)(c14 >> 6);
    s_u = (sn_s16)(s14 >> 6);
    c_acc = (sn_s16)(c_u * 13);
    s_acc = (sn_s16)(s_u * 13);
    c_stp = (sn_s16)(c_u * 14);
    s_stp = (sn_s16)(s_u * 14);
    sn_entities_add_draw(w, (sn_s16)(cur_x + (c_acc >> 8)), (sn_s16)(cur_y22 + (s_acc >> 8)), OBJ_SPR_BOSSX1_CHAIN, 0u);
    c_acc = (sn_s16)(c_acc + c_stp);
    s_acc = (sn_s16)(s_acc + s_stp);
    sn_entities_add_draw(w, (sn_s16)(cur_x + (c_acc >> 8)), (sn_s16)(cur_y22 + (s_acc >> 8)), OBJ_SPR_BOSSX1_CHAIN, 0u);
    c_acc = (sn_s16)(c_acc + c_stp);
    s_acc = (sn_s16)(s_acc + s_stp);
    sn_entities_add_draw(w, (sn_s16)(cur_x + (c_acc >> 8)), (sn_s16)(cur_y22 + (s_acc >> 8)), OBJ_SPR_BOSSX1_CHAIN, 0u);
    c_acc = (sn_s16)(c_acc + c_stp);
    s_acc = (sn_s16)(s_acc + s_stp);
    sn_entities_add_draw(w, (sn_s16)(cur_x + (c_acc >> 8)), (sn_s16)(cur_y22 + (s_acc >> 8)), OBJ_SPR_BOSSX1_CHAIN, 0u);

    /* 3. Wrecking ball (exact SN_MUL_S16_SHR8 for 100% bit-exact hitbox + sslot[17]) */
    bx = (sn_s16)(cur_x + (SN_MUL_S16_SHR8(c14, 308) >> 8));
    by = (sn_s16)(cur_y22 + (SN_MUL_S16_SHR8(s14, 308) >> 8));
    b->sslot[17] = bx;
    if (p->dead_timer == 0u) {
        px = (sn_s16)(p->qWorldX >> 8);
        if (px >= (sn_s16)(bx - 22) && px <= (sn_s16)(bx + 22)) {
            py = (sn_s16)(p->qWorldY >> 8);
            if (py >= (sn_s16)(by - 30) && py <= (sn_s16)(by + 27)) {
                if (b7_coll_hazard_player(p, w, bx, by, -14, -14, 14, 14, 0u) == 2u) {
                    b7_set_egg_var(b, 1u);
                }
            }
        }
    }
    sn_entities_add_draw(w, bx, by, bspr, 0u);

    /* 4. Exhaust flame */
    if (b->combat_ready != 0u && b->qvx != 0L && b->qx <= SN_Q(300)) {
        if (b->hflip != 0u) {
            sn_entities_add_draw(w, (sn_s16)(cur_x - 29), (sn_s16)(cur_y + 4), OBJ_SPR_BOSSX1_THRUST, 1u);
        } else {
            sn_entities_add_draw(w, (sn_s16)(cur_x + 29), (sn_s16)(cur_y + 4), OBJ_SPR_BOSSX1_THRUST, 0u);
        }
    }
}

static void b7_x1_step_children_slow(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w,
                                     sn_s16 cur_x, sn_s16 cur_y) {
    sn_u8  i;
    sn_s16 pend_ang;
    sn_s16 c14 = 0;
    sn_s16 s14 = 0;

    if (b->bslot[X1_B_BALL_ST] == 2u || b->bslot[X1_B_CH_ST] == 2u) {
        pend_ang = b->sslot[X1_S_PEND_ANG];
        c14 = SN_COS((sn_u16)pend_ang);
        s14 = SN_SIN((sn_u16)(pend_ang & 0x1FF));
    }

    /* 1. Cap / mount (Task_80352C0) */
    if (b->bslot[X1_B_CAP_ACT] != 0u) {
        sn_u8 ct = b->bslot[X1_B_CAP_T];
        sn_s16 drop_off = 0;
        sn_s16 cy;
        if (ct != 0u) {
            ct--;
            b->bslot[X1_B_CAP_T] = ct;
            drop_off = (sn_s16)(ct >> 3);
        }
        cy = (sn_s16)(cur_y - drop_off);
        /* Align 12x8 mount center (ctr_y=+24) flush under 1:1 SCR2 chassis bottom (+20) */
        sn_entities_add_draw(w, cur_x, (sn_s16)(cy + 24), OBJ_SPR_BOSSX1_MOUNT, 0u);
        if (b->hits > 3u) {
            sn_entities_spawn_boss_explosion(w, p, cur_x, (sn_s16)(cy + 20));
            b->bslot[X1_B_CAP_ACT] = 0u;
        }
    }

    /* 2. Four chain links (Task_8035354 -> Task_803540C WITH .inc +22 Y fix) */
    for (i = 0u; i < 4u; ++i) {
        sn_u8 st = b->bslot[X1_B_CH_ST + i];
        sn_u8 ct = b->bslot[X1_B_CH_T + i];
        sn_s16 cx = cur_x;
        sn_s16 cy = cur_y;
        if (st == 0u) {
            continue;
        }
        if (st == 1u) {
            sn_s16 r2 = (sn_s16)(i * 14u);
            if (ct > 1u) {
                sn_s16 sub_v;
                ct--;
                b->bslot[X1_B_CH_T + i] = ct;
                sub_v = SN_MUL_S16_SHR8((sn_s16)(r2 + 21), (sn_s16)((sn_u16)ct << 2));
                r2 = (sn_s16)(r2 - (sub_v - 35));
            } else {
                r2 = (sn_s16)(r2 + 35);
                b->bslot[X1_B_CH_T + i] = (sn_u8)(i * 8u + 8u);
                b->bslot[X1_B_CH_ST + i] = 2u;
            }
            cy = (sn_s16)(cur_y + r2);
            sn_entities_add_draw(w, cx, cy, OBJ_SPR_BOSSX1_CHAIN, 0u);
        } else {
            /* NONMATCH Task_803540C.inc fix: +22 Y offset on all 4 chain links */
            sn_s16 rad4 = k_x1_ch_rad4[i];
            sn_s16 dx = (sn_s16)(SN_MUL_S16_SHR8(c14, rad4) >> 8);
            sn_s16 dy = (sn_s16)((SN_MUL_S16_SHR8(s14, rad4) >> 8) + 22);
            cx = (sn_s16)(cur_x + dx);
            cy = (sn_s16)(cur_y + dy);
            sn_entities_add_draw(w, cx, cy, OBJ_SPR_BOSSX1_CHAIN, 0u);
            if (b->hits > 3u) {
                if (ct > 0u) {
                    ct--;
                    b->bslot[X1_B_CH_T + i] = ct;
                }
                if (ct == 0u) {
                    sn_entities_spawn_boss_explosion(w, p, cx, cy);
                    b->bslot[X1_B_CH_ST + i] = 0u;
                }
            }
        }
    }

    /* 3. Wrecking ball (Task_80354F4 -> Task_8035588, radius 77 + 22 Y) */
    if (b->bslot[X1_B_BALL_ST] == 1u) {
        sn_u8 bt = b->bslot[X1_B_BALL_T];
        sn_s16 r1;
        if (bt > 1u) {
            sn_s16 v;
            bt--;
            b->bslot[X1_B_BALL_T] = bt;
            v = SN_MUL_S16_SHR8((sn_s16)((sn_u16)bt << 2), 93);
            r1 = (sn_s16)(99 - v);
        } else {
            r1 = 99;
            b->bslot[X1_B_BALL_T] = 60u;
            b->bslot[X1_B_BALL_ST] = 2u;
        }
        sn_entities_add_draw(w, cur_x, (sn_s16)(cur_y + r1),
                             (b->anim_tick & 4u) ? OBJ_SPR_BOSSX1_BALL_1 : OBJ_SPR_BOSSX1_BALL_0, 0u);
    } else if (b->bslot[X1_B_BALL_ST] == 2u) {
        /* 77 * 4 = 308 -> SN_MUL_S16_SHR8(c14, 308) >> 8 == (c14 * 77) >> 14 */
        sn_s16 bx = (sn_s16)(cur_x + (SN_MUL_S16_SHR8(c14, 308) >> 8));
        sn_s16 by = (sn_s16)(cur_y + (SN_MUL_S16_SHR8(s14, 308) >> 8) + 22);
        b->sslot[17] = bx;
        if (b->hits < 4u) {
            if (b7_coll_hazard_player(p, w, bx, by, -14, -14, 14, 14, 0u) == 2u) {
                b7_set_egg_var(b, 1u);
            }
        }
        sn_entities_add_draw(w, bx, by,
                             (b->anim_tick & 4u) ? OBJ_SPR_BOSSX1_BALL_1 : OBJ_SPR_BOSSX1_BALL_0, 0u);
        if (b->hits > 3u) {
            sn_u8 bt = b->bslot[X1_B_BALL_T];
            if ((bt & 7u) == 0u) {
                sn_u32 r = sn_player_pseudo_random(p);
                sn_s16 ex = (sn_s16)((bx + (sn_s16)(r & 0x1FUL)) - 15);
                sn_s16 ey = (sn_s16)((by + (sn_s16)((r >> 16) & 0x1FUL)) - 15);
                sn_entities_spawn_boss_explosion(w, p, ex, ey);
            }
            if (bt > 0u) {
                bt--;
                b->bslot[X1_B_BALL_T] = bt;
            }
            if (bt == 0u) {
                b->bslot[X1_B_BALL_ST] = 0u;
            }
        }
    }

    /* 4. Exhaust flame (Task_8035768): flush at tailpipe (+24 -> center +/-29 for 8x8 flame) */
    if (b->combat_ready != 0u && b->qvx != 0L && b->qx <= SN_Q(300)) {
        if (b->hflip != 0u) {
            sn_entities_add_draw(w, (sn_s16)(cur_x - 29), (sn_s16)(cur_y + 4), OBJ_SPR_BOSSX1_THRUST, 1u);
        } else {
            sn_entities_add_draw(w, (sn_s16)(cur_x + 29), (sn_s16)(cur_y + 4), OBJ_SPR_BOSSX1_THRUST, 0u);
        }
    }
}

static void b7_x1_step_children(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w) {
    sn_s16 cur_x;
    sn_s16 cur_y;

    if (b->bslot[X1_B_SPAWNED] == 0u) {
        return;
    }

    cur_x = b->cur_x;
    cur_y = b->cur_y;
    if (b->hits <= 3u && b->bslot[X1_B_BALL_ST] == 2u &&
        b->bslot[X1_B_CAP_ACT] != 0u && b->bslot[X1_B_CAP_T] == 0u &&
        b->bslot[X1_B_CH_ST + 0u] == 2u && b->bslot[X1_B_CH_ST + 1u] == 2u &&
        b->bslot[X1_B_CH_ST + 2u] == 2u && b->bslot[X1_B_CH_ST + 3u] == 2u) {
        b7_x1_step_children_fast(b, p, w, cur_x, cur_y);
    } else {
        b7_x1_step_children_slow(b, p, w, cur_x, cur_y);
    }
}

static void b7_x1_step_defeat_body(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s32 qx = b->qx + b->qvx;
    sn_s32 qy = b->qy + b->qvy;
    sn_s16 wx = (sn_s16)(X1_ORIG_X + (sn_s16)(qx >> 8));
    sn_s16 wy = (sn_s16)(X1_ORIG_Y + (sn_s16)(qy >> 8));

    b->qx = qx;
    b->qy = qy;
    b->cur_x = wx;
    b->cur_y = wy;

    if ((b->timer & 7u) == 0u) {
        b7_spawn_defeat_fx(p, w, wx, wy, 0);
    }
    b7_tick_egg_anim(b, 0u);
    b7_x1_draw_body(b, w, wx, wy);

    if (b->sub == 0u) {
        b->timer--;
        if (b->timer == 0u) {
            b->timer = 90u;
            b->sub = 1u;
            b7_set_egg_var(b, 2u);
        }
    } else if (b->sub == 1u) {
        sn_s32 qvy_t = b->qvy;
        qvy_t += 3L;
        b->qvy = qvy_t;
        b->timer--;
        if (b->timer == 0u) {
            b->timer = 30u;
            b->sub = 2u;
        }
    } else if (b->sub == 2u) {
        b->qvy = b->qvy - 0x18L;
        b->timer--;
        if (b->timer == 0u) {
            b->qvx = 0x200L;
            b->qvy = -0x40L;
            b->timer = 1u;
            b->sub = 3u;
            b->hflip = 1u;
            b7_set_egg_var(b, 0u);
        }
    } else {
        if (b->qx > 0x13000L) {
            p->cam.min_y = 0;
            p->cam.max_y = (sn_s16)act->coll_map->px_height;
            p->cam.max_x = (sn_s16)act->coll_map->px_width;
            sn_bgm_play(SN_BGM_Z7_1);
            b->x1_done = 1u;
            b->active_boss = SN_BZ7_NONE;
        }
    }
}

static void b7_x1_step(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_u8 cur_state = b->state;
    if (cur_state == SN_BZ7_INIT) {
        if (b->sub == 0u) {
            if (p->cam.x >= (X1_ORIG_X - SN_VIRT_CENTER_X)) {
                p->cam.min_x = (sn_s16)(X1_ORIG_X - SN_VIRT_CENTER_X);
                p->cam.max_x = (sn_s16)(p->cam.min_x + SN_VIRT_W);
                b->sub = 1u;
            }
        } else if (b->sub == 1u) {
            if (p->cam.y >= (X1_ORIG_Y - 64)) {
                b7_pan_to(b, p, X1_ORIG_Y, (sn_s16)(X1_ORIG_Y + SN_VIRT_H));
                b->sub = 2u;
            }
        }
        if (p->cam.min_x == (X1_ORIG_X - SN_VIRT_CENTER_X) &&
            p->cam.max_y == (X1_ORIG_Y + SN_VIRT_H)) {
            b->sub = 0u;
            b->qvy = SN_Q(1);
            b->state = SN_BZ7_INTRO;
            sn_bgm_play(SN_BGM_BOSS_WRECKER);
        }
        return;
    } else if (cur_state == SN_BZ7_INTRO) {
        sn_s32 qx = b->qx + b->qvx;
        sn_s32 qy = b->qy + b->qvy;
        sn_s16 wx = (sn_s16)(X1_ORIG_X + (sn_s16)(qx >> 8));
        sn_s16 wy = (sn_s16)(X1_ORIG_Y + (sn_s16)(qy >> 8));
        b->qx = qx;
        b->qy = qy;
        b->cur_x = wx;
        b->cur_y = wy;

        b7_tick_egg_anim(b, 0u);
        b7_x1_draw_body(b, w, wx, wy);

        if (b->sub == 0u) {
            if (b->qy >= SN_Q(32)) {
                b->qy = SN_Q(32);
                b->qvx = -SN_Q(1);
                b->qvy = -16L;
                b->sub = 1u;
            }
        } else if (b->sub == 1u) {
            if (b->qx <= 0L) {
                b->qx = 0L;
                b->qvx = 0L;
                b->qvy = 0L;
                b->timer = 4u;
                b->sub = 2u;
            }
        } else if (b->sub == 2u) {
            b->timer--;
            if (b->timer == 0u) {
                b7_set_egg_var(b, 1u);
                b->sslot[X1_S_OSC_ANG] = 0x100;
                b->sslot[X1_S_PEND_ANG] = 0x100;
                b->timer = 64u;
                b->sub = 3u;
                b7_x1_spawn_children(b);
            }
        } else {
            if (b->timer > 0u) {
                b->timer--;
            }
            if (b->egg_anim_over) {
                b7_set_egg_var(b, 0u);
            }
            if (b->egg_var == 0u && b->timer == 0u) {
                b->qvx = -48L;
                b->combat_ready = 1u;
                b->sub = 0u;
                b->state = SN_BZ7_COMBAT;
                b7_pan_to(b, p, (sn_s16)(p->cam.min_y - SN_VIRT_CENTER_Y), p->cam.max_y);
            }
        }
        b7_x1_step_children(b, p, w);
        return;
    } else if (cur_state == SN_BZ7_COMBAT) {
        sn_s32 qx = b->qx + b->qvx;
        sn_s32 qy = b->qy + b->qvy;
        sn_s16 osc = (sn_s16)((b->sslot[X1_S_OSC_ANG] - 4) & 0x3FF);
        sn_s16 bob;
        sn_s16 wx;
        sn_s16 wy;
        sn_s16 c24;

        b->qx = qx;
        b->qy = qy;
        b->sslot[X1_S_OSC_ANG] = osc;
        if ((osc & 0x1FF) == 0x100) {
            b->hflip ^= 1u;
        }
        bob = (sn_s16)(SN_COS((sn_u16)(((osc + 0x100) << 1) & 0x3FF)) >> 13);
        wx = (sn_s16)(X1_ORIG_X + (sn_s16)(qx >> 8));
        wy = (sn_s16)(X1_ORIG_Y + (sn_s16)(qy >> 8) + bob);
        b->cur_x = wx;
        b->cur_y = wy;

        c24 = (sn_s16)(SN_COS((sn_u16)osc) >> 6);
        if (c24 > 0xFF) {
            c24 = 0xFF;
        }
        b->sslot[X1_S_PEND_ANG] = (sn_s16)(c24 + 0x300);

        if (b->invuln == 0u && p->dead_timer == 0u) {
            sn_s16 px = (sn_s16)(p->qWorldX >> 8);
            /* Lossless AABB early-out before cross-func call: body [-20..22,-18..18], max hb1 [-48..48,-42..33] */
            if (px >= (sn_s16)(wx - 68) && px <= (sn_s16)(wx + 70)) {
                sn_s16 py = (sn_s16)(p->qWorldY >> 8);
                if (py >= (sn_s16)(wy - 51) && py <= (sn_s16)(wy + 60)) {
                    /* ROM anim 684 (END after frame 1): ADD_HITBOX runs once at Intro with X_FLIP=0 */
                    sn_u8 col = b7_coll_player_enemy(p, w, wx, wy, -20, -18, 22, 18, 0u);
                    if (col == 1u) {
                        b->hits++;
                        b->invuln = 32u;
                        b7_set_egg_var(b, 2u);
                        sn_entities_spawn_particle(w, wx, wy, OBJ_SPR_EXPLOSION, 14u);
                        sn_sfx_play(SN_SFX_BOSS_HIT);
                    } else if (col == 2u) {
                        b7_set_egg_var(b, 1u);
                    }
                }
            }
        }

        if (b->hits > 3u) {
            /* sub_8034B7C */
            sn_s16 theta = (sn_s16)(((osc + 0x100) << 1) & 0x3FF);
            sn_s32 qy_adj = b->qy + SN_Q((sn_s32)(SN_COS((sn_u16)theta) >> 13));
            b->qy = qy_adj;
            b->sub = 0u;
            b->timer = 60u;
            b->qvx = 0L;
            b->qvy = 0L;
            b->invuln = 0u;
            b7_set_egg_var(b, 2u);
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
            sn_player_add_score(p, 1000u);
            b->state = SN_BZ7_DEFEAT;
            b7_x1_step_defeat_body(b, p, w, act);
            b7_x1_step_children(b, p, w);
            return;
        }

        if (b->egg_var != 0u && b->egg_anim_over) {
            b7_set_egg_var(b, 0u);
        }
        if (b->egg_anim_over == 0u) {
            b7_tick_egg_anim(b, 0u);
        }
        if (b->invuln != 0u) {
            b->invuln--;
        }
        b7_x1_draw_body(b, w, wx, wy);

        if (b->sub == 0u) {
            if (osc > 0x100 && osc <= 0x300) {
                b->qvx = 0L;
                b->sub = 1u;
            }
        } else if (b->sub == 1u) {
            if (osc <= 0x200) {
                b->qvx = 0xC0L;
                b->sub = 2u;
            }
        } else if (b->sub == 2u) {
            if (osc <= 0x100) {
                b->qvx = 0L;
                b->sub = 3u;
            }
        } else {
            if (osc == 0 || osc > 0x100) {
                b->qvx = -0xC0L;
                b->sub = 0u;
            }
        }

        b7_x1_step_children(b, p, w);
        return;
    } else if (cur_state == SN_BZ7_DEFEAT) {
        b7_x1_step_defeat_body(b, p, w, act);
        b7_x1_step_children(b, p, w);
        return;
    }
}

/* =========================================================================
 * Boss X2: Egg Drillster (1632, 688), 4 hits
 * ========================================================================= */

static void b7_x2_activate(SnBossZ7 *b) {
    b7_clear_slots(b);
    b->active_boss = SN_BZ7_X2;
    b->state = SN_BZ7_INIT;
    b->sub = 0u;
    b->hits = 0u;
    b->invuln = 0u;
    b->combat_ready = 0u;
    b->hflip = 0u;
    b->egg_var = 0u;
    b->egg_anim_t = 0u;
    b->egg_anim_over = 0u;
    b->timer = 120u;
    b->cur_x = (sn_s16)(X2_ORIG_X + 192);
    b->cur_y = (sn_s16)(X2_ORIG_Y - 40);
    b->qx = 0xC020L;
    b->qy = -SN_Q(40);
    b->qvx = 0L;
    b->qvy = 0L;
}

static void b7_x2_spawn_children(SnBossZ7 *b) {
    sn_u8 i;
    b->bslot[X2_B_SPAWNED] = 1u;
    b->bslot[X2_B_DRILL_ST] = 1u;
    b->bslot[X2_B_DRILL_T] = 60u;
    b->bslot[X2_B_DRILL_HF] = 0u;
    for (i = 0u; i < 4u; ++i) {
        b->bslot[X2_B_WH_ST + i] = 1u;
    }
}

static void b7_x2_draw_body(const SnBossZ7 *b, SnEntityWorld *w, sn_s16 wx, sn_s16 wy) {
    sn_u16 espr = OBJ_SPR_BOSSX2_EGGMAN;
    sn_u16 dspr = (b->anim_tick & 2u) ? OBJ_SPR_BOSSX2_DRILL_1 : OBJ_SPR_BOSSX2_DRILL_0;
    sn_u16 wspr = (b->qvx != 0L && (b->anim_tick & 4u)) ? OBJ_SPR_BOSSX2_WHEEL_1 : OBJ_SPR_BOSSX2_WHEEL_0;
    sn_s16 wy_wh = (sn_s16)(wy + 19);
    sn_s16 wy_dr = (sn_s16)(wy + 12);
    sn_s16 wy_eg = (sn_s16)(wy - 6);
    if (b->egg_var == 1u) {
        espr = OBJ_SPR_BOSSX2_EGG_LAUGH;
    } else if (b->egg_var == 2u) {
        espr = OBJ_SPR_BOSSX2_EGG_HURT;
    }
    /* Chassis renders at 1:1 native 66x48 on SCR2 (0 OAM cells).
     * K2GE draws lower OAM indices in front: 2 near wheels (18c) -> native 27x21 drill (11c)
     * -> 24x15 Eggman (6c) = 35/36c zero-flicker, aligned to exact retail SA1 origins.
     * Pass constant hflip (1u/0u) so NgpCraft never emits extz WA clobbering offsets in WA. */
    if (b->hflip != 0u) {
        if (b->bslot[X2_B_SPAWNED] != 0u) {
            if (b->bslot[X2_B_WH_ST + 0u] == 1u) {
                sn_entities_add_draw(w, (sn_s16)(wx + 10), wy_wh, wspr, 1u);
            }
            if (b->bslot[X2_B_WH_ST + 2u] == 1u) {
                sn_entities_add_draw(w, (sn_s16)(wx - 22), wy_wh, wspr, 1u);
            }
            if (b->bslot[X2_B_DRILL_ST] == 1u) {
                sn_entities_add_draw(w, (sn_s16)(wx + 40), wy_dr, dspr, 1u);
            }
        }
        sn_entities_add_draw(w, (sn_s16)(wx + 1), wy_eg, espr, 1u);
    } else {
        if (b->bslot[X2_B_SPAWNED] != 0u) {
            if (b->bslot[X2_B_WH_ST + 0u] == 1u) {
                sn_entities_add_draw(w, (sn_s16)(wx - 10), wy_wh, wspr, 0u);
            }
            if (b->bslot[X2_B_WH_ST + 2u] == 1u) {
                sn_entities_add_draw(w, (sn_s16)(wx + 22), wy_wh, wspr, 0u);
            }
            if (b->bslot[X2_B_DRILL_ST] == 1u) {
                sn_entities_add_draw(w, (sn_s16)(wx - 40), wy_dr, dspr, 0u);
            }
        }
        sn_entities_add_draw(w, (sn_s16)(wx - 1), wy_eg, espr, 0u);
    }
}

static void b7_x2_step_children(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w, SnTerrainCtx *tctx) {
    sn_u8 i;
    sn_u16 dspr = (b->anim_tick & 2u) ? OBJ_SPR_BOSSX2_DRILL_1 : OBJ_SPR_BOSSX2_DRILL_0;
    sn_u8 oam_used = (b->state == SN_BZ7_DEFEAT && b->sub < 2u) ? 6u : 0u;
    sn_u8 near_cnt = 0u;
    sn_u8 far_drawn = 0u;

    if (b->bslot[X2_B_SPAWNED] == 0u) {
        return;
    }

    /* 1. Front Drill (Task_Drill -> Task_8036B94) */
    if (b->bslot[X2_B_DRILL_ST] == 1u) {
        sn_s16 dwx = b->cur_x;
        sn_s16 dwy = b->cur_y;
        if (b->combat_ready != 0u && b->hits <= 3u) {
            if (b7_coll_hazard_player(p, w, dwx, dwy, -49, 2, -28, 23, b->hflip) == 2u) {
                b7_set_egg_var(b, 1u);
            }
        }

        if (b->hits > 2u) {
            sn_u8 fire = 0u;
            sn_u8 dt = b->bslot[X2_B_DRILL_T];
            sn_s16 px = (sn_s16)(p->qWorldX >> 8);
            if (dt != 0u) {
                dt--;
                b->bslot[X2_B_DRILL_T] = dt;
            } else if (b->hflip != 0u) {
                if ((sn_s16)(dwx + 16) < px) {
                    fire = 1u;
                }
            } else if ((sn_s16)(dwx - 16) > px) {
                fire = 1u;
            }
            if (b->hits > 3u) {
                fire = 1u;
            }
            if (fire != 0u) {
                b->qslot[X2_Q_DRILL_X] = b->qx;
                b->qslot[X2_Q_DRILL_Y] = b->qy;
                b->sslot[X2_S_DRILL_VX] = b->hflip ? SN_Q(3) : -SN_Q(3);
                b->bslot[X2_B_DRILL_HF] = b->hflip;
                b->bslot[X2_B_DRILL_ST] = 2u;
            }
        }
    } else if (b->bslot[X2_B_DRILL_ST] == 2u) {
        sn_s32 dqx = b->qslot[X2_Q_DRILL_X] + (sn_s32)b->sslot[X2_S_DRILL_VX];
        sn_s32 dqy = b->qslot[X2_Q_DRILL_Y];
        sn_s16 dwx = (sn_s16)(X2_ORIG_X + (sn_s16)(dqx >> 8));
        sn_s16 dwy = (sn_s16)(X2_ORIG_Y + (sn_s16)(dqy >> 8));
        sn_u8  dhf = b->bslot[X2_B_DRILL_HF];
        sn_s16 draw_dx = dhf ? 40 : -40;
        b->qslot[X2_Q_DRILL_X] = dqx;
        if (b->hits < 4u) {
            if (b7_coll_hazard_player(p, w, dwx, dwy, -49, 2, -28, 23, dhf) == 2u) {
                b7_set_egg_var(b, 1u);
            }
        }
        sn_entities_add_draw(w, (sn_s16)(dwx + draw_dx), (sn_s16)(dwy + 12), dspr, dhf);
        oam_used = (sn_u8)(oam_used + 11u);
        /* SA1 Task_8036B94: Q(240 + 2 * 72) = Q(384) */
        if ((sn_u32)(dqx + SN_Q(192)) > (sn_u32)SN_Q(384)) {
            b->bslot[X2_B_DRILL_ST] = 0u;
        }
    }

    /* 2. Four wheels (sub_803673C -> Task_8036810).
     * While attached (wst == 1), the 2 near-side foreground wheels (i=0, 2) are drawn in
     * b7_x2_draw_body ahead of the SCR2 chassis; on defeat, all 4 wheels simulate bounce
     * and draw within the 36-cell OAM budget (prioritizing near wheels 0, 2 over far 1, 3). */
    if (b->bslot[X2_B_WH_ST + 0u] == 2u) {
        near_cnt++;
    }
    if (b->bslot[X2_B_WH_ST + 2u] == 2u) {
        near_cnt++;
    }
    for (i = 0u; i < 4u; ++i) {
        sn_u8 wst = b->bslot[X2_B_WH_ST + i];
        sn_s16 wdx = b->hflip ? (sn_s16)(-k_x2_wh_dx[i]) : (sn_s16)k_x2_wh_dx[i];
        if (wst == 0u) {
            continue;
        }
        if (wst == 1u) {
            if (b->hits > 3u) {
                b->sslot[X2_S_WH_OX + i] = b->cur_x;
                b->sslot[X2_S_WH_OY + i] = b->cur_y;
                b->qslot[X2_Q_WH_X + i] = 0L;
                b->qslot[X2_Q_WH_Y + i] = 0L;
                b->sslot[X2_S_WH_VX + i] = 0;
                b->sslot[X2_S_WH_VY + i] = 0;
                b->bslot[X2_B_WH_ST + i] = 2u;
            }
        } else {
            sn_s16 wx = b->sslot[X2_S_WH_OX + i];
            sn_s16 wy = b->sslot[X2_S_WH_OY + i];
            sn_u8 draw_wh = 1u;
            if (b->sub != 0u) {
                sn_s16 vx = b->sslot[X2_S_WH_VX + i];
                sn_s16 vy = b->sslot[X2_S_WH_VY + i];
                sn_s32 qwx;
                sn_s32 qwy;
                sn_s32 res;
                if (vx == 0) {
                    vx = k_x2_wh_vx[i];
                    vy = k_x2_wh_vy[i];
                    if (b->hflip != 0u) {
                        vx = (sn_s16)(-vx);
                    }
                    b->sslot[X2_S_WH_VX + i] = vx;
                }
                vy = (sn_s16)(vy + 24);
                qwx = b->qslot[X2_Q_WH_X + i] + (sn_s32)vx;
                qwy = b->qslot[X2_Q_WH_Y + i] + (sn_s32)vy;
                wx = (sn_s16)(wx + (sn_s16)(qwx >> 8));
                wy = (sn_s16)(wy + (sn_s16)(qwy >> 8));
                res = sn_coll_probe_1tile(tctx, (sn_s32)(wy + 30), (sn_s32)wx, 1u, 8, SN_PROBE_HEIGHT_Y);
                if (res < 0) {
                    qwy += SN_Q(res);
                    vy = (sn_s16)((0 - vy) + 4);
                    if (wx < (sn_s16)(p->cam.x - 32) || wx > (sn_s16)(p->cam.x + SN_VIRT_W + 32)) {
                        b->bslot[X2_B_WH_ST + i] = 0u;
                        continue;
                    }
                }
                b->qslot[X2_Q_WH_X + i] = qwx;
                b->qslot[X2_Q_WH_Y + i] = qwy;
                b->sslot[X2_S_WH_VY + i] = vy;
            }
            if (i == 1u || i == 3u) {
                sn_u8 req = (sn_u8)(oam_used + (sn_u8)((sn_u8)(near_cnt + far_drawn + 1u) * 9u));
                if (b->sub == 0u || req > 36u) {
                    draw_wh = 0u;
                } else {
                    far_drawn++;
                }
            }
            if (draw_wh != 0u) {
                sn_s16 wdy = (b->sub == 0u && (i == 1u || i == 3u)) ? 17 : 19;
                sn_entities_add_draw(w, (sn_s16)(wx + wdx), (sn_s16)(wy + wdy),
                                     (b->anim_tick & 4u) ? OBJ_SPR_BOSSX2_WHEEL_1 : OBJ_SPR_BOSSX2_WHEEL_0,
                                     b->hflip);
            }
        }
    }
}

static void b7_x2_step_defeat_body(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w,
                                   const SnActDesc *act, SnTerrainCtx *tctx) {
    sn_s16 wx = b->cur_x;
    sn_s16 wy = b->cur_y;

    if (b->sub < 2u) {
        sn_s32 qx;
        sn_s32 qy;
        if (b->sub == 0u) {
            sn_s32 qvy_t = b->qvy;
            qvy_t += 0x10L;
            b->qvy = qvy_t;
        }
        qx = b->qx + b->qvx;
        qy = b->qy + b->qvy;
        b->qx = qx;
        b->qy = qy;
        wx = (sn_s16)(X2_ORIG_X + (sn_s16)(qx >> 8));
        wy = (sn_s16)(X2_ORIG_Y + (sn_s16)(qy >> 8));
        b->cur_x = wx;
        b->cur_y = wy;

        if ((b->timer & 7u) == 0u) {
            b7_spawn_defeat_fx(p, w, wx, wy, 32);
        }
        b7_tick_egg_anim(b, 0u);
        b7_x2_draw_body(b, w, wx, wy);
    }

    if (b->sub == 0u) {
        sn_s32 res;
        b->timer--;
        res = sn_coll_probe_1tile(tctx, (sn_s32)(wy + 20), (sn_s32)wx, 1u, 8, SN_PROBE_HEIGHT_Y);
        if (res < 0) {
            b->qy = b->qy + SN_Q(res);
            b->qvy = 0L;
            b->timer = SN_VIRT_W;
            b->sub = 1u;
        }
    } else if (b->sub == 1u) {
        b->timer--;
        if (b->timer == 0u) {
            sn_entities_spawn_post_eggmobile(w, wx, wy);
            sn_bgm_play(SN_BGM_Z7_1);
            sn_entities_spawn_boss_explosion(w, p, (sn_s16)(wx + 16), (sn_s16)(wy - 16));
            sn_entities_spawn_boss_explosion(w, p, (sn_s16)(wx - 16), (sn_s16)(wy - 16));
            sn_entities_spawn_boss_explosion(w, p, (sn_s16)(wx + 20), (sn_s16)(wy + 16));
            sn_entities_spawn_boss_explosion(w, p, (sn_s16)(wx - 20), (sn_s16)(wy + 16));
            b->timer = SN_VIRT_W;
            b->sub = 2u;
        }
    } else {
        b->timer--;
        if (b->timer == 0u) {
            p->cam.min_y = 0;
            p->cam.max_y = (sn_s16)act->coll_map->px_height;
            p->cam.max_x = (sn_s16)act->coll_map->px_width;
            b->x2_done = 1u;
            b->active_boss = SN_BZ7_NONE;
        }
    }
}

static void b7_x2_step(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w,
                       const SnActDesc *act, SnTerrainCtx *tctx) {
    sn_u8 cur_state = b->state;
    if (cur_state == SN_BZ7_INIT) {
        if (b->sub == 0u) {
            if (p->cam.x >= (X2_ORIG_X - SN_VIRT_CENTER_X)) {
                p->cam.min_x = (sn_s16)(X2_ORIG_X - SN_VIRT_CENTER_X - 32);
                p->cam.max_x = (sn_s16)(X2_ORIG_X + SN_VIRT_CENTER_X + 32);
                b->sub = 1u;
            }
        } else if (b->sub == 1u) {
            if (p->cam.y >= (X2_ORIG_Y - 224)) {
                b7_pan_to(b, p, (sn_s16)(X2_ORIG_Y - SN_VIRT_H), X2_ORIG_Y);
                b->sub = 2u;
            }
        }
        if (b->sub == 2u) {
            b->sub = 0u;
            b->qvx = -0x180L;
            b7_x2_spawn_children(b);
            b->state = SN_BZ7_INTRO;
            sn_bgm_play(SN_BGM_BOSS_DRILLSTER);
            b7_x2_step_children(b, p, w, tctx);
        }
        return;
    } else if (cur_state == SN_BZ7_INTRO) {
        sn_s32 qx = b->qx + b->qvx;
        sn_s32 qy = b->qy + b->qvy;
        sn_s16 wx = (sn_s16)(X2_ORIG_X + (sn_s16)(qx >> 8));
        sn_s16 wy = (sn_s16)(X2_ORIG_Y + (sn_s16)(qy >> 8));
        b->qx = qx;
        b->qy = qy;
        b->cur_x = wx;
        b->cur_y = wy;

        b7_tick_egg_anim(b, 0u);
        b7_x2_draw_body(b, w, wx, wy);

        if (b->sub == 0u) {
            if (b->qx <= 0L) {
                b->qx = 0L;
                b->qvx = 0L;
                b->qvy = 0L;
                b->timer = 15u;
                b->sub = 1u;
            }
        } else if (b->sub == 1u) {
            b->timer--;
            if (b->timer == 0u) {
                b7_set_egg_var(b, 1u);
                b->sub = 2u;
            }
        } else if (b->sub == 2u) {
            if (b->egg_anim_over) {
                b7_set_egg_var(b, 0u);
                b->timer = 15u;
                b->sub = 3u;
            }
        } else {
            b->timer--;
            if (b->timer == 0u) {
                b->qvx = -0x200L;
                b->combat_ready = 1u;
                b->sub = 0u;
                b->state = SN_BZ7_COMBAT;
            }
        }
        b7_x2_step_children(b, p, w, tctx);
        return;
    } else if (cur_state == SN_BZ7_COMBAT) {
        sn_s32 qx = b->qx + b->qvx;
        sn_s32 qy = b->qy + b->qvy;
        sn_s16 wx = (sn_s16)(X2_ORIG_X + (sn_s16)(qx >> 8));
        sn_s16 wy = (sn_s16)(X2_ORIG_Y + (sn_s16)(qy >> 8));
        b->qx = qx;
        b->qy = qy;
        b->cur_x = wx;
        b->cur_y = wy;

        if (b->invuln == 0u) {
            /* ROM anim 682 (END after frame 1): ADD_HITBOX runs once at Intro with X_FLIP=0 */
            sn_u8 col = b7_coll_player_enemy(p, w, wx, wy, -28, -14, 26, 24, 0u);
            if (col == 1u) {
                b->hits++;
                b->invuln = 32u;
                b7_set_egg_var(b, 2u);
                sn_entities_spawn_particle(w, wx, wy, OBJ_SPR_EXPLOSION, 14u);
                sn_sfx_play(SN_SFX_BOSS_HIT);
            } else if (col == 2u) {
                b7_set_egg_var(b, 1u);
            }
        }

        if (b->hits > 3u) {
            /* sub_8036150 */
            b->sub = 0u;
            b->qvx = 0L;
            b->qvy = 0L;
            b->invuln = 0u;
            b7_set_egg_var(b, 2u);
            p->cam.min_x = p->cam.x;
            p->cam.max_x = (sn_s16)(p->cam.x + SN_VIRT_W);
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
            sn_player_add_score(p, 1000u);
            b->state = SN_BZ7_DEFEAT;
            b7_x2_step_defeat_body(b, p, w, act, tctx);
            b7_x2_step_children(b, p, w, tctx);
            return;
        }

        if (b->egg_var != 0u && b->egg_anim_over) {
            b7_set_egg_var(b, 0u);
        }
        if (b->egg_anim_over == 0u) {
            b7_tick_egg_anim(b, 0u);
        }
        if (b->invuln != 0u) {
            b->invuln--;
        }
        b7_x2_draw_body(b, w, wx, wy);

        if (b->sub == 0u) {
            if (b->qx <= -SN_Q(192)) {
                b->qvx = 0L;
                b->timer = 30u;
                b->sub = 1u;
            }
        } else if (b->sub == 1u) {
            b->timer--;
            if (b->timer == 0u) {
                b->qvx = 0x200L;
                b->hflip = 1u;
                b->sub = 2u;
            }
        } else if (b->sub == 2u) {
            if (b->qx > 0xBFFFL) {
                b->qvx = 0L;
                b->timer = 30u;
                b->sub = 3u;
            }
        } else {
            b->timer--;
            if (b->timer == 0u) {
                b->qvx = -0x200L;
                b->hflip = 0u;
                b->sub = 0u;
            }
        }

        b7_x2_step_children(b, p, w, tctx);
        return;
    } else if (cur_state == SN_BZ7_DEFEAT) {
        b7_x2_step_defeat_body(b, p, w, act, tctx);
        b7_x2_step_children(b, p, w, tctx);
        return;
    }
}

/* =========================================================================
 * Boss X3: Egg X (2504, 280), 8 hits
 * ========================================================================= */

static void b7_x3_activate(SnBossZ7 *b, sn_u8 easy_mode) {
    b7_clear_slots(b);
    b->active_boss = SN_BZ7_X3;
    b->state = SN_BZ7_INIT;
    b->sub = 0u;
    b->hits = easy_mode ? 2u : 0u;
    b->invuln = 0u;
    b->combat_ready = 0u;
    b->hflip = 0u;
    b->egg_var = 0u;
    b->egg_anim_t = 0u;
    b->egg_anim_over = 0u;
    b->timer = 120u;
    b->cur_x = (sn_s16)(X3_ORIG_X + 116);
    b->cur_y = (sn_s16)(X3_ORIG_Y + 232);
    b->qx = SN_Q(116);
    b->qy = SN_Q(232);
    b->qvx = 0L;
    b->qvy = 0L;
}

static void b7_x3_set_rot_var(SnBossZ7 *b, sn_u8 v) {
    b->bslot[X3_B_ROT_VAR] = v;
    b->bslot[X3_B_ROT_AT] = 0u;
    b->bslot[X3_B_ROT_AO] = 0u;
}

static void b7_x3_tick_rot_anim(SnBossZ7 *b) {
    sn_u8 v;
    sn_u8 dur;
    sn_u8 t;
    if (b->bslot[X3_B_ROT_AO] != 0u) {
        return;
    }
    v = b->bslot[X3_B_ROT_VAR];
    dur = (v >= 8u && v <= 13u) ? 16u : 4u;
    t = (sn_u8)(b->bslot[X3_B_ROT_AT] + 1u);
    b->bslot[X3_B_ROT_AT] = t;
    if (t > dur) {
        b->bslot[X3_B_ROT_AO] = 1u;
    }
}

static void b7_x3_set_claw_var(SnBossZ7 *b, sn_u8 v) {
    b->bslot[X3_B_CLAW_VAR] = v;
    b->bslot[X3_B_CLAW_AT] = 0u;
    b->bslot[X3_B_CLAW_AO] = 0u;
}

static void b7_x3_tick_claw_anim(SnBossZ7 *b) {
    sn_u8 v;
    sn_u8 dur;
    sn_u8 t;
    if (b->bslot[X3_B_CLAW_AO] != 0u) {
        return;
    }
    v = b->bslot[X3_B_CLAW_VAR];
    dur = (v < 3u) ? k_x3_hand_dur[v] : 1u;
    t = (sn_u8)(b->bslot[X3_B_CLAW_AT] + 1u);
    b->bslot[X3_B_CLAW_AT] = t;
    if (t > dur) {
        b->bslot[X3_B_CLAW_AO] = 1u;
    }
}

/* SA1 sub_803711C: ROM weight table attack selector (returns 1..4) */
static sn_u8 b7_x3_pick_attack(SnPlayerState *p, sn_s16 wx) {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 adx = (sn_s16)(px - wx);
    const sn_s8 *tbl;
    sn_s16 r;
    sn_u8 i;

    if (adx < 0) {
        adx = (sn_s16)(-adx);
    }
    if (p->in_air) {
        tbl = (adx > 120) ? k_x3_w_air_far : k_x3_w_air_near;
    } else {
        tbl = (adx > 120) ? k_x3_w_gnd_far : k_x3_w_gnd_near;
    }

    r = (sn_s16)b7_mod100(sn_player_pseudo_random(p));
    for (i = 0u; i < 4u; ++i) {
        r = (sn_s16)(r - (sn_s16)tbl[i]);
        if (r <= 0) {
            break;
        }
    }
    return (sn_u8)(i + 1u);
}

static void b7_x3_draw_body(const SnBossZ7 *b, SnEntityWorld *w, sn_s16 wx, sn_s16 wy) {
    sn_u16 espr = OBJ_SPR_BOSSX3_EGGMAN;
    sn_u8  flash = (sn_u8)(b->hits < 8u && b->invuln > 16u && (b->invuln & 2u) == 0u);
    sn_u8  egg_occluded;
    sn_s16 egg_dx = b->hflip ? -1 : 1;

    /* Chassis renders at 1:1 native 42x50 on SCR2 (0 OAM cells; bottom +21 seats flush on floor y=424).
     * Cull Eggman (6c) whenever the opaque 48x20 rotary shield (at 1.0x native travel) fully covers
     * Eggman's cockpit rect [-11..12, -29..-15] (rot_px <= -19 -> rotary [-29..-10]..[-33..-14]). */
    egg_occluded = (sn_u8)(!flash &&
                           b->bslot[X3_B_ROT_ACT] != 0u &&
                           b->qslot[X3_Q_ROT_Y] <= -0x1300L);
    if (egg_occluded != 0u) {
        return;
    }

    if (b->egg_var == 1u) {
        espr = OBJ_SPR_BOSSX3_EGG_GRIN;
    } else if (b->egg_var == 2u) {
        espr = OBJ_SPR_BOSSX3_EGG_HURT;
    } else if (b->egg_var == 3u) {
        espr = OBJ_SPR_BOSSX3_EGG_LAUGH;
    }
    /* K2GE draws lower OAM indices in front. Rotary (emitted first) overlaps Eggman cleanly;
     * Eggman bottom at wy - 14 matches retail SA1 gba y=[-30..-15] inside the 1:1 glass dome. */
    sn_entities_add_draw(w, (sn_s16)(wx + egg_dx), (sn_s16)(wy - 14), espr, b->hflip);
}

static void b7_x3_spawn_rotary(SnBossZ7 *b) {
    b->bslot[X3_B_ROT_ACT] = 1u;
    b->qslot[X3_Q_ROT_Y] = -0x1700L;
    b->sslot[X3_S_ROT_VY] = 0;
    b->bslot[X3_B_ROT_SUB] = 0u;
    b->bslot[X3_B_ROT_TGT] = 0u;
    b->bslot[X3_B_ROT_FLG] = 0u;
    b->bslot[X3_B_ROT_T] = 0u;
    b7_x3_set_rot_var(b, 8u);
}

/* SA1 Task_8039264: rotary shield ring (runs at priority 0x2001 after EggX parent) */
static void b7_x3_step_rotary(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w) {
    sn_u8  rsub;
    sn_s32 rqy;
    sn_s16 rvy;
    sn_u8  rflg;
    sn_s16 rwx;
    sn_s16 rwy;
    sn_u8  rvar;
    sn_u8  rtgt;
    sn_u16 rspr;
    sn_u8  flash;

    if (b->bslot[X3_B_ROT_ACT] == 0u) {
        return;
    }

    rsub = b->bslot[X3_B_ROT_SUB];
    rqy = b->qslot[X3_Q_ROT_Y];
    rvy = b->sslot[X3_S_ROT_VY];
    rflg = b->bslot[X3_B_ROT_FLG];

    if (b->hits > 7u) {
        if (rsub != 0u) {
            sn_u8 rv = b->bslot[X3_B_ROT_VAR];
            if (rv != 6u) {
                if (rv == 4u) {
                    b7_x3_set_rot_var(b, 14u);
                    b->bslot[X3_B_ROT_TGT] = 14u;
                } else if (rv == 2u) {
                    b7_x3_set_rot_var(b, 15u);
                    b->bslot[X3_B_ROT_TGT] = 15u;
                }
            }
            rsub = 0u;
        }
        rvy = 0;
        if (b->sub > 1u) {
            b->bslot[X3_B_ROT_ACT] = 0u;
            return;
        }
    } else {
        if (rsub == 1u) {
            b->bslot[X3_B_ROT_TGT] = 8u;
            if ((rflg & 1u) != 0u) {
                b->bslot[X3_B_ROT_T] = 30u;
                rsub = 2u;
            }
        } else if (rsub == 2u) {
            sn_u8 rt = (sn_u8)(b->bslot[X3_B_ROT_T] - 1u);
            b->bslot[X3_B_ROT_T] = rt;
            if (rt == 0u) {
                rvy = 0x100;
                rsub = 3u;
            }
        } else if (rsub == 3u) {
            if ((rqy + (sn_s32)rvy) >= 0L) {
                rqy = 0L;
                rvy = 0;
                rsub = 4u;
            }
        } else if (rsub == 5u) {
            rvy = -0x100;
            rsub = 6u;
        } else if (rsub == 8u || rsub == 9u) {
            sn_u8 ak = b->bslot[X3_B_ATK_KIND];
            if (rsub == 8u) {
                rqy = -0x1700L;
                b->bslot[X3_B_ROT_TGT] = 0u;
                rsub = 9u;
            }
            if (ak == 1u) {
                b->bslot[X3_B_ROT_TGT] = 8u;
            } else if (ak == 2u) {
                b->bslot[X3_B_ROT_TGT] = 9u;
            } else if (ak == 3u) {
                b->bslot[X3_B_ROT_TGT] = 10u;
            }
        } else if (rsub == 10u || rsub == 11u) {
            if (rsub == 10u) {
                rvy = 0x200;
                rsub = 11u;
            }
            if ((rqy + (sn_s32)rvy) >= 0L) {
                rqy = 0L;
                rvy = 0;
                rsub = 12u;
            }
        } else if (rsub == 13u) {
            sn_u8 ak = b->bslot[X3_B_ATK_KIND];
            if (ak == 1u) {
                b7_x3_set_rot_var(b, 4u);
                b->bslot[X3_B_ROT_TGT] = 4u;
            } else if (ak == 2u) {
                b7_x3_set_rot_var(b, 2u);
                b->bslot[X3_B_ROT_TGT] = 2u;
            } else if (ak == 3u) {
                b7_x3_set_rot_var(b, 6u);
                b->bslot[X3_B_ROT_TGT] = 6u;
            }
            rsub = 14u;
        } else if (rsub == 15u || rsub == 16u) {
            sn_u8 rt;
            if (rsub == 15u) {
                sn_u8 rv = b->bslot[X3_B_ROT_VAR];
                if (rv == 4u) {
                    b7_x3_set_rot_var(b, 14u);
                    b->bslot[X3_B_ROT_TGT] = 14u;
                } else if (rv == 2u) {
                    b7_x3_set_rot_var(b, 15u);
                    b->bslot[X3_B_ROT_TGT] = 15u;
                } else if (rv == 6u) {
                    b7_x3_set_rot_var(b, 16u);
                    b->bslot[X3_B_ROT_TGT] = 16u;
                }
                b->bslot[X3_B_ROT_T] = 10u;
                rsub = 16u;
            }
            rt = (sn_u8)(b->bslot[X3_B_ROT_T] - 1u);
            b->bslot[X3_B_ROT_T] = rt;
            if (rt == 0u) {
                rvy = -0x200;
                rsub = 17u;
            }
        } else if (rsub == 19u) {
            rvy = -0x200;
            rsub = 21u;
        } else if (rsub == 6u || rsub == 17u || rsub == 21u) {
            if ((rqy + (sn_s32)rvy) <= -0x1700L) {
                rqy = -0x1700L;
                rvy = 0;
                rsub = (sn_u8)(rsub + 1u);
            }
        }
    }

    rqy = rqy + (sn_s32)rvy;
    b->qslot[X3_Q_ROT_Y] = rqy;
    b->sslot[X3_S_ROT_VY] = rvy;
    b->bslot[X3_B_ROT_SUB] = rsub;

    if (rqy <= -0x1700L) {
        rflg = (sn_u8)(rflg | 4u);
    } else {
        rflg = (sn_u8)(rflg & (sn_u8)(~4u));
    }
    if (rqy >= 0L) {
        rflg = (sn_u8)(rflg | 2u);
    } else {
        rflg = (sn_u8)(rflg & (sn_u8)(~2u));
    }

    /* sub_803918C: rotate rotary ring variants toward target */
    rvar = b->bslot[X3_B_ROT_VAR];
    rtgt = b->bslot[X3_B_ROT_TGT];
    if (b->bslot[X3_B_ROT_AO] != 0u) {
        if (rvar == rtgt) {
            rflg = (sn_u8)(rflg | 1u);
        } else {
            if (rvar == 8u || rvar == 14u) {
                b7_x3_set_rot_var(b, 10u);
            } else if (rvar == 9u || rvar == 15u) {
                b7_x3_set_rot_var(b, 8u);
            } else if (rvar == 10u || rvar == 16u) {
                b7_x3_set_rot_var(b, 9u);
            }
            rflg = (sn_u8)(rflg & (sn_u8)(~1u));
        }
    } else {
        rflg = (sn_u8)(rflg & (sn_u8)(~1u));
    }
    b->bslot[X3_B_ROT_FLG] = rflg;

    rwx = b->cur_x;
    rwy = (sn_s16)(b->cur_y + (sn_s16)(rqy >> 8));

    if (b->combat_ready != 0u && b->invuln == 0u && b->hits < 8u) {
        if (b7_coll_hazard_player(p, w, rwx, rwy, -28, -12, 28, 12, 0u) == 2u) {
            b7_set_egg_var(b, 3u);
        }
    }

    b7_x3_tick_rot_anim(b);

    /* Draw upscaled 48x20 rotary shield (18 cells, lowest OAM = in front of Eggman & SCR2 Body)
     * at 1.0x native SA1 vertical travel scale (rqy in [-0x1700..0] -> [-23..0] px). */
    flash = (sn_u8)(b->hits < 8u && b->invuln > 16u && (b->invuln & 2u) == 0u);
    if (!flash) {
        rvar = b->bslot[X3_B_ROT_VAR];
        if (rvar == 2u) {
            rspr = OBJ_SPR_BOSSX3_ROT_LASER;
        } else if (rvar == 4u) {
            rspr = OBJ_SPR_BOSSX3_ROT_SPIKE;
        } else if (rvar == 6u) {
            rspr = OBJ_SPR_BOSSX3_ROT_ORB;
        } else if (rvar == 8u || rvar == 14u) {
            rspr = OBJ_SPR_BOSSX3_ROT_IDLE;
        } else {
            rspr = OBJ_SPR_BOSSX3_ROT_PORT;
        }
        sn_entities_add_draw(w, rwx, rwy, rspr, b->hflip);
    }
}

/* SA1 sub_803967C: spawn bouncing bomb */
static void b7_x3_spawn_bomb(SnBossZ7 *b, SnPlayerState *p) {
    sn_u32 rnd = sn_player_pseudo_random(p) & 0x800UL;
    sn_u8 slot = (b->bslot[X3_B_BOMB_ACT] == 0u) ? 0u : 1u;
    sn_s32 bqx = b->qx;
    sn_s16 r2;

    b->bslot[X3_B_BOMB_ACT + slot] = 1u;
    b->qslot[X3_Q_BOMB_Y + slot] = b->qy;
    if (rnd != 0UL) {
        b->bslot[X3_B_BOMB_GRV + slot] = 40u;
        b->sslot[X3_S_BOMB_VY + slot] = -SN_Q(2);
        r2 = SN_Q(3);
    } else {
        b->bslot[X3_B_BOMB_GRV + slot] = 48u;
        b->sslot[X3_S_BOMB_VY + slot] = -SN_Q(5);
        r2 = 0x180;
    }
    if (b->hflip != 0u) {
        bqx = bqx + SN_Q(20);
        b->sslot[X3_S_BOMB_VX + slot] = r2;
    } else {
        bqx = bqx - SN_Q(20);
        b->sslot[X3_S_BOMB_VX + slot] = (sn_s16)(-r2);
    }
    b->qslot[X3_Q_BOMB_X + slot] = bqx;
    sn_sfx_play(SN_SFX_BOSS_SLAM);
}

/* SA1 Task_80397A8: step active bouncing bombs */
static void b7_x3_step_bombs(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w, SnTerrainCtx *tctx) {
    sn_u8 i;
    if ((b->bslot[X3_B_BOMB_ACT] | b->bslot[X3_B_BOMB_ACT + 1u]) == 0u) {
        return;
    }
    for (i = 0u; i < 2u; ++i) {
        sn_s16 bvy;
        sn_s32 bqx;
        sn_s32 bqy;
        sn_s16 wx;
        sn_s16 wy;
        sn_s32 res;

        if (b->bslot[X3_B_BOMB_ACT + i] == 0u) {
            continue;
        }
        bvy = (sn_s16)(b->sslot[X3_S_BOMB_VY + i] + (sn_s16)b->bslot[X3_B_BOMB_GRV + i]);
        bqx = b->qslot[X3_Q_BOMB_X + i] + (sn_s32)b->sslot[X3_S_BOMB_VX + i];
        bqy = b->qslot[X3_Q_BOMB_Y + i] + (sn_s32)bvy;
        wx = (sn_s16)(X3_ORIG_X + (sn_s16)(bqx >> 8));
        wy = (sn_s16)(X3_ORIG_Y + (sn_s16)(bqy >> 8));

        res = sn_coll_probe_1tile(tctx, (sn_s32)(wy + 8), (sn_s32)wx, 1u, 8, SN_PROBE_HEIGHT_Y);
        if (res < 0) {
            sn_s16 r0 = bvy;
            bqy = bqy + SN_Q(res);
            if (r0 < 0) {
                r0 = (sn_s16)(r0 + 3);
            }
            bvy = (sn_s16)((0 - bvy) + (r0 >> 2));
        }

        b->qslot[X3_Q_BOMB_X + i] = bqx;
        b->qslot[X3_Q_BOMB_Y + i] = bqy;
        b->sslot[X3_S_BOMB_VY + i] = bvy;

        if (b->hits <= 7u) {
            if (b7_coll_hazard_player(p, w, wx, wy, -7, -7, 7, 7, 0u) == 2u) {
                b7_set_egg_var(b, 3u);
            }
        }
        sn_entities_add_draw(w, wx, (sn_s16)(wy + 4), OBJ_SPR_BOSSX3_ORB, 0u);

        if ((sn_u32)(bqx + 0xD000L) > 0x1A000UL) {
            b->bslot[X3_B_BOMB_ACT + i] = 0u;
        }
    }
}

/* SA1 sub_8039940: spawn grapple claw */
static void b7_x3_spawn_claw(SnBossZ7 *b) {
    sn_s16 ox = (sn_s16)(X3_ORIG_X + (sn_s16)(b->qx >> 8));
    sn_s16 oy = (sn_s16)(X3_ORIG_Y + (sn_s16)(b->qy >> 8));
    if (b->hflip != 0u) {
        ox = (sn_s16)(ox + 26);
    } else {
        ox = (sn_s16)(ox - 26);
    }
    b->bslot[X3_B_CLAW_ACT] = 1u;
    b->bslot[X3_B_CLAW_ST] = 0u;
    b->bslot[X3_B_CLAW_GRAB] = 0u;
    b->bslot[X3_B_CLAW_HF] = b->hflip;
    b->bslot[X3_B_CLAW_LNK] = 0u;
    b->sslot[X3_S_CLAW_OX] = ox;
    b->sslot[X3_S_CLAW_OY] = oy;
    b->sslot[X3_S_CLAW_T] = 17;
    b->sslot[X3_S_CLAW_ANG] = 0;
    b->sslot[X3_S_CLAW_PANG] = 0;
    b->sslot[X3_S_CLAW_STEP] = 0;
    b->sslot[X3_S_CLAW_SPD] = -SN_Q(2);
    b->qslot[X3_Q_CLAW_LEN] = SN_Q(14);
    b->qslot[X3_Q_CLAW_MAX] = 0L;
    b7_x3_set_claw_var(b, 0u);
}

/* SA1 sub_803A170: throw grabbed player */
static void b7_x3_throw_player(SnPlayerState *p, sn_u8 hflip) {
    sn_s8 cur_y = p->off_y ? p->off_y : 14;
    p->invuln_timer = 120u;
    p->qSpeedAirX = hflip ? -SN_Q(2) : SN_Q(2);
    p->qSpeedAirY = -0x5E0;
    p->rotation = 0u;
    p->ground_mode = 0u;
    p->in_air = 1u;
    p->on_platform = 0u;
    p->rolling = 0u;
    p->spindashing = 0u;
    p->ia_override = 0u;
    p->cutscene_lock = 0u;
    p->hanging = 0u;
    p->hurt_air = 0u;
    p->jumping = 0u;
    p->spring_state = 0u;
    p->attack_kind = SN_ATK_NONE;
    p->attack_timer = 0u;
    if (cur_y != 14) {
        p->qWorldY = p->qWorldY + SN_Q((sn_s32)cur_y - 14L);
    }
    p->off_x = 6;
    p->off_y = 14;
}

/* SA1 Task_8039A64 + Task_803A2F8 + Task_803A46C (WITH NONMATCH angle clamp fix) */
static void b7_x3_step_claw(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w, SnTerrainCtx *tctx) {
    sn_u8  act_st = b->bslot[X3_B_CLAW_ACT];
    sn_u8  chf;
    sn_s16 ox;
    sn_s16 oy;
    sn_s32 qlen;
    sn_s16 ang;
    sn_s16 r6;
    sn_s16 len_px;
    sn_s16 wx;
    sn_s16 wy;
    sn_u8  cst;
    sn_u8  col = 0u;

    if (act_st == 0u) {
        return;
    }

    if (act_st == 2u) {
        /* Task_803A46C: defeat bounce drop */
        sn_s16 spd = (sn_s16)(b->sslot[X3_S_CLAW_SPD] + 0x20);
        sn_s32 qy = b->qslot[X3_Q_CLAW_DY] + (sn_s32)spd;
        sn_s16 dx = (sn_s16)(b->qslot[X3_Q_CLAW_DX] >> 8);
        sn_s16 dy = (sn_s16)(qy >> 8);
        sn_s32 res = sn_coll_probe_1tile(tctx, (sn_s32)(dy + 8), (sn_s32)dx, 1u, 8, SN_PROBE_HEIGHT_Y);
        if (res < 0) {
            qy = qy + SN_Q(res);
            spd = (sn_s16)((spd >> 2) - spd);
        }
        b->sslot[X3_S_CLAW_SPD] = spd;
        b->qslot[X3_Q_CLAW_DY] = qy;
        sn_entities_add_draw(w, dx, (sn_s16)(qy >> 8), OBJ_SPR_BOSSX3_HAND_0, b->bslot[X3_B_CLAW_HF]);
        b->sslot[X3_S_CLAW_T] = (sn_s16)(b->sslot[X3_S_CLAW_T] - 1);
        if (b->sslot[X3_S_CLAW_T] <= 0) {
            sn_entities_spawn_boss_explosion(w, p, dx, (sn_s16)(qy >> 8));
            b->bslot[X3_B_CLAW_ACT] = 0u;
        }
        return;
    }

    chf = b->bslot[X3_B_CLAW_HF];
    if (b->hits <= 7u) {
        ox = b->cur_x;
        oy = b->cur_y;
        ox = chf ? (sn_s16)(ox + 26) : (sn_s16)(ox - 26);
        b->sslot[X3_S_CLAW_OX] = ox;
        b->sslot[X3_S_CLAW_OY] = oy;
    } else {
        ox = b->sslot[X3_S_CLAW_OX];
        oy = b->sslot[X3_S_CLAW_OY];
    }

    qlen = b->qslot[X3_Q_CLAW_LEN] + (sn_s32)b->sslot[X3_S_CLAW_SPD];
    b->qslot[X3_Q_CLAW_LEN] = qlen;
    ang = b->sslot[X3_S_CLAW_ANG];
    b->sslot[X3_S_CLAW_PANG] = ang;

    r6 = ang;
    if (chf != 0u) {
        r6 = (sn_s16)((0 - r6 - 0x200) & 0x3FF);
    }

    /* qlen is always a multiple of 256 -> SN_MUL_S16_SHR8 preserves integer precision */
    len_px = (sn_s16)(qlen >> 8);
    wx = (sn_s16)(ox + SN_MUL_S16_SHR8((sn_s16)(SN_COS((sn_u16)r6) >> 6), len_px));
    wy = (sn_s16)(oy + SN_MUL_S16_SHR8((sn_s16)(SN_SIN((sn_u16)r6) >> 6), len_px));

    b7_x3_tick_claw_anim(b);

    /* Draw up to 4 arm links + hand (keeps total Boss X3 cells <= 34/36) */
    {
        sn_u8 links = b->bslot[X3_B_CLAW_LNK];
        sn_u8 drawn = 0u;
        sn_u8 k;
        for (k = 1u; k <= links && drawn < 4u; ++k) {
            sn_s16 lpx = (sn_s16)(len_px + (sn_s16)((sn_u16)k << 4) + 8);
            if (lpx <= 8) {
                sn_s16 lx = (sn_s16)(ox + SN_MUL_S16_SHR8((sn_s16)(SN_COS((sn_u16)r6) >> 6), lpx));
                sn_s16 ly = (sn_s16)(oy + SN_MUL_S16_SHR8((sn_s16)(SN_SIN((sn_u16)r6) >> 6), lpx));
                sn_entities_add_draw(w, lx, ly, OBJ_SPR_BOSSX3_RING, 0u);
                drawn++;
            }
        }
        sn_entities_add_draw(w, wx, wy,
                             (b->bslot[X3_B_CLAW_VAR] == 0u) ? OBJ_SPR_BOSSX3_HAND_0 : OBJ_SPR_BOSSX3_HAND_1,
                             chf);
    }

    if (b->hits > 7u) {
        b->sslot[X3_S_CLAW_SPD] = 0;
        b->qslot[X3_Q_CLAW_DX] = SN_Q((sn_s32)wx);
        b->qslot[X3_Q_CLAW_DY] = SN_Q((sn_s32)wy);
        b->sslot[X3_S_CLAW_T] = 0x50;
        b->bslot[X3_B_CLAW_ACT] = 2u;
        return;
    }

    cst = b->bslot[X3_B_CLAW_ST];
    if (cst == 0u || cst == 1u) {
        if (b7_coll_hazard_player(p, w, wx, wy, -10, -10, 20, 10, chf) == 2u) {
            b7_set_egg_var(b, 3u);
        }
    } else if (cst == 2u) {
        col = b7_coll_grab_player(p, wx, wy, -6, -6, 6, 6, chf);
        if (col == 2u) {
            b7_set_egg_var(b, 3u);
            if (p->ring_count == 0u) {
                sn_entities_hurt_player(w, p, wx);
                col = 0u;
            }
        }
    }

    if (cst == 0u) {
        sn_s16 t = (sn_s16)(b->sslot[X3_S_CLAW_T] - 1);
        b->sslot[X3_S_CLAW_T] = t;
        if (t == 0) {
            sn_s8 m100 = b7_smod100((sn_s32)sn_player_pseudo_random(p));
            b->sslot[X3_S_CLAW_SPD] = 0;
            b->bslot[X3_B_CLAW_ST] = 1u;
            if (m100 <= 35) {
                b->sslot[X3_S_CLAW_T] = 180;
            } else if (m100 <= 70) {
                b->sslot[X3_S_CLAW_T] = 60;
            } else if (m100 <= 90) {
                b->sslot[X3_S_CLAW_T] = 18;
            } else {
                b->sslot[X3_S_CLAW_T] = 300;
            }
        }
    } else if (cst == 1u) {
        sn_s16 dx = (sn_s16)(ox - (sn_s16)(p->qWorldX >> 8));
        sn_s16 dy = (sn_s16)(oy - (sn_s16)(p->qWorldY >> 8));
        sn_u16 target_a;
        sn_s16 a_s;
        sn_s16 tgt_s;
        sn_s16 t;

        if (dx < 0) {
            dx = (sn_s16)(-dx);
        }
        target_a = (sn_u16)b7_atan2(dy, dx);
        /* NONMATCH Task_8039A64.inc fix: clamp [225..511]->224, [513..799]->800 */
        if ((sn_u16)(target_a - 225u) < 0x11Fu) {
            target_a = 224u;
        }
        if ((sn_u16)(target_a - 513u) < 0x11Fu) {
            target_a = 800u;
        }

        a_s = (sn_s16)(ang << 6);
        tgt_s = (sn_s16)((sn_s16)target_a << 6);
        if (a_s > tgt_s) {
            if (a_s >= (sn_s16)(tgt_s + 0x180)) {
                ang = (sn_s16)(ang - 6);
            } else {
                ang = (sn_s16)target_a;
            }
        } else if (a_s < tgt_s) {
            if (a_s > (sn_s16)(tgt_s - 0x180)) {
                ang = (sn_s16)target_a;
            } else {
                ang = (sn_s16)(ang + 6);
            }
        }
        b->sslot[X3_S_CLAW_ANG] = (sn_s16)(ang & 0x3FF);

        t = (sn_s16)(b->sslot[X3_S_CLAW_T] - 1);
        b->sslot[X3_S_CLAW_T] = t;
        if (t == 0) {
            sn_s16 pdx = (sn_s16)(ox - (sn_s16)(p->qWorldX >> 8));
            sn_s16 pdy = (sn_s16)(oy - (sn_s16)(p->qWorldY >> 8));
            sn_u16 adx = (pdx < 0) ? (sn_u16)(-pdx) : (sn_u16)pdx;
            sn_u16 ady = (pdy < 0) ? (sn_u16)(-pdy) : (sn_u16)pdy;
            sn_u32 sum_sq = b7_sq_u16(adx) + b7_sq_u16(ady);
            sn_u16 root = b7_isqrt32(sum_sq << 8);
            b->qslot[X3_Q_CLAW_MAX] = -((sn_s32)root << 4) - SN_Q(16);
            b->sslot[X3_S_CLAW_SPD] = -SN_Q(6);
            b->bslot[X3_B_CLAW_LNK] = 0u;
            b->bslot[X3_B_CLAW_ST] = 2u;
            b7_x3_set_claw_var(b, 1u);
            sn_sfx_play(SN_SFX_BOSS_SLAM);
        }
    } else if (cst == 2u) {
        sn_s16 neg_px = (sn_s16)((0L - qlen) >> 8);
        if (neg_px >= 20) {
            sn_u8 need_links = (sn_u8)(((neg_px - 20) >> 4) + 1);
            if (b->bslot[X3_B_CLAW_LNK] < need_links) {
                b->bslot[X3_B_CLAW_LNK] = need_links;
            }
        }

        if (col == 2u) {
            b->bslot[X3_B_CLAW_GRAB] = 0xFFu;
            b->sslot[X3_S_CLAW_SPD] = 0;
            b->bslot[X3_B_CLAW_ST] = 7u;
            b7_x3_set_claw_var(b, 2u);
            p->qWorldX = SN_Q((sn_s32)wx);
            p->qWorldY = SN_Q((sn_s32)wy);
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0;
            p->qSpeedGround = 0;
            p->ia_override = 1u;
            p->cutscene_lock = 1u;
            p->on_platform = 0u;
            p->in_air = 1u;
            p->rolling = 0u;
            p->rotation = chf ? (sn_u8)((0 - ang) >> 2) : (sn_u8)(ang >> 2);
        } else if (qlen <= b->qslot[X3_Q_CLAW_MAX]) {
            b->sslot[X3_S_CLAW_SPD] = 0;
            b->bslot[X3_B_CLAW_ST] = 3u;
            b7_x3_set_claw_var(b, 2u);
        }
    } else if (cst == 3u) {
        if (b->bslot[X3_B_CLAW_AO] != 0u) {
            b->sslot[X3_S_CLAW_SPD] = SN_Q(2);
            b->bslot[X3_B_CLAW_ST] = 4u;
        }
    } else if (cst == 4u) {
        if (qlen >= -SN_Q(20)) {
            b->qslot[X3_Q_CLAW_LEN] = -SN_Q(20);
            b->sslot[X3_S_CLAW_SPD] = 0;
            b7_x3_set_claw_var(b, 0u);
            b->bslot[X3_B_CLAW_ST] = 5u;
        }
    } else if (cst == 5u) {
        if (ang == 0) {
            b->sslot[X3_S_CLAW_SPD] = SN_Q(1);
            b->bslot[X3_B_CLAW_ST] = 6u;
        } else if (ang > 0x200) {
            ang = (sn_s16)((ang + 6) & 0x3FF);
            if (ang < 7) {
                ang = 0;
            }
            b->sslot[X3_S_CLAW_ANG] = ang;
        } else {
            ang = (sn_s16)((ang - 6) & 0x3FF);
            if (ang > 0x200) {
                ang = 0;
            }
            b->sslot[X3_S_CLAW_ANG] = ang;
        }
    } else if (cst == 6u) {
        if (qlen >= SN_Q(14)) {
            if (b->bslot[X3_B_CLAW_GRAB] == 0u) {
                b->sub = (sn_u8)(b->sub + 1u);
            } else {
                b->timer = 1u;
            }
            b->bslot[X3_B_CLAW_ACT] = 0u;
        }
    } else if (cst == 7u) {
        p->qWorldX = SN_Q((sn_s32)wx);
        p->qWorldY = SN_Q((sn_s32)wy);
        p->rotation = chf ? (sn_u8)((0 - ang) >> 2) : (sn_u8)(ang >> 2);
        if (b->bslot[X3_B_CLAW_AO] != 0u) {
            b->sslot[X3_S_CLAW_SPD] = SN_Q(6);
            b->bslot[X3_B_CLAW_ST] = 8u;
        }
    } else if (cst == 8u) {
        p->qWorldX = SN_Q((sn_s32)wx);
        p->qWorldY = SN_Q((sn_s32)wy);
        p->rotation = chf ? (sn_u8)((0 - ang) >> 2) : (sn_u8)(ang >> 2);
        if (qlen >= -SN_Q(36)) {
            b->qslot[X3_Q_CLAW_LEN] = -SN_Q(36);
            b->sslot[X3_S_CLAW_SPD] = 0;
            b->sslot[X3_S_CLAW_STEP] = 0x10;
            b->sslot[X3_S_CLAW_T] = 0;
            b->bslot[X3_B_CLAW_ST] = 9u;
        }
    } else if (cst == 9u) {
        sn_s16 step = b->sslot[X3_S_CLAW_STEP];
        p->qWorldX = SN_Q((sn_s32)wx);
        p->qWorldY = SN_Q((sn_s32)wy);
        p->rotation = chf ? (sn_u8)((0 - ang) >> 2) : (sn_u8)(ang >> 2);

        ang = (sn_s16)((ang + step) & 0x3FF);
        b->sslot[X3_S_CLAW_ANG] = ang;
        if (ang > 0x1FF) {
            if (p->ring_count > 0u && step < 0) {
                sn_u8 drop = (p->ring_count > 5u) ? 5u : (sn_u8)p->ring_count;
                sn_entities_spawn_scatter(w, (sn_s16)(p->qWorldX >> 8), (sn_s16)(p->qWorldY >> 8), drop);
                p->ring_count = (sn_u16)(p->ring_count - drop);
                sn_sfx_play(SN_SFX_HURT_SCATTER);
            }
            b->sslot[X3_S_CLAW_STEP] = 0x10;
        }
        if ((sn_u16)((sn_u16)ang - 0x100u) < 0x100u) {
            sn_s16 cnt = (sn_s16)(b->sslot[X3_S_CLAW_T] + 1);
            b->sslot[X3_S_CLAW_STEP] = -0x10;
            b->sslot[X3_S_CLAW_T] = cnt;
            if (cnt == 4) {
                b->sub = 0x33u;
            }
            if (cnt == 5) {
                b7_x3_throw_player(p, chf);
                b->bslot[X3_B_CLAW_ST] = 5u;
            }
        }
    }
}

static void b7_x3_step_defeat_body(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w, SnTerrainCtx *tctx) {
    sn_s16 wx = b->cur_x;
    sn_s16 wy = b->cur_y;

    if (b->sub <= 1u) {
        sn_s32 qx;
        sn_s32 qy;
        if (b->sub == 0u) {
            sn_s32 qvy_t = b->qvy;
            qvy_t += 0x10L;
            b->qvy = qvy_t;
        }
        qx = b->qx + b->qvx;
        qy = b->qy + b->qvy;
        b->qx = qx;
        b->qy = qy;
        wx = (sn_s16)(X3_ORIG_X + (sn_s16)(qx >> 8));
        wy = (sn_s16)(X3_ORIG_Y + (sn_s16)(qy >> 8));
        b->cur_x = wx;
        b->cur_y = wy;

        if ((b->timer & 7u) == 0u) {
            b7_spawn_defeat_fx(p, w, wx, wy, 32);
        }
        b7_tick_egg_anim(b, 1u);
    }

    if (b->sub == 0u) {
        sn_s32 res;
        b->timer--;
        res = sn_coll_probe_1tile(tctx, (sn_s32)(wy + 20), (sn_s32)wx, 1u, 8, SN_PROBE_HEIGHT_Y);
        if (res < 0) {
            sn_s32 qvy_new;
            b->qy = b->qy + SN_Q(res);
            qvy_new = (b->qvy >> 2) - b->qvy;
            b->qvy = qvy_new;
            if (qvy_new > -SN_Q(1)) {
                b->qvy = 0L;
                b->timer = 240u;
                b->sub = 1u;
            }
        }
    } else if (b->sub == 1u) {
        b->timer--;
        if (b->timer == 0u) {
            sn_entities_spawn_post_eggmobile(w, wx, (sn_s16)(wy - 8));
            sn_bgm_play(SN_BGM_FINAL_CLEAR);
            sn_entities_spawn_boss_explosion(w, p, wx, (sn_s16)(wy - 24));
            sn_entities_spawn_boss_explosion(w, p, (sn_s16)(wx - 16), wy);
            sn_entities_spawn_boss_explosion(w, p, (sn_s16)(wx + 16), wy);
            sn_entities_spawn_boss_explosion(w, p, wx, (sn_s16)(wy + 24));
            b->sub = 2u;
        }
    } else {
        p->act_cleared = 1u;
        b->x3_done = 1u;
        b->active_boss = SN_BZ7_NONE;
    }
}

static void b7_x3_step_init(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w) {
    if (b->sub == 0u) {
        if (p->cam.x >= (X3_ORIG_X - SN_VIRT_CENTER_X)) {
            p->cam.min_x = (sn_s16)(X3_ORIG_X - (SN_VIRT_CENTER_X + 24));
            p->cam.max_x = (sn_s16)(X3_ORIG_X + (SN_VIRT_CENTER_X + 24));
            b->sub = 1u;
        }
    } else if (b->sub == 1u) {
        if (p->cam.y >= (X3_ORIG_Y - 40)) {
            b7_pan_to(b, p, (sn_s16)(X3_ORIG_Y - 40), (sn_s16)(X3_ORIG_Y + SN_VIRT_H));
            b->sub = 2u;
        }
    } else if (b->sub == 2u) {
        if (p->cam.min_y == (X3_ORIG_Y - 40) && p->cam.max_y == (X3_ORIG_Y + SN_VIRT_H)) {
            b->sub = 3u;
        }
    } else {
        b->sub = 0u;
        b->qvy = -SN_Q(1);
        b->cur_x = (sn_s16)(X3_ORIG_X + (sn_s16)(b->qx >> 8));
        b->cur_y = (sn_s16)(X3_ORIG_Y + (sn_s16)(b->qy >> 8));
        b7_x3_spawn_rotary(b);
        b->state = SN_BZ7_INTRO;
        sn_player_start_shake(p, 0x400, 4, 0x100, 0x7A, SN_SHAKE_VERT);
        sn_bgm_play(SN_BGM_BOSS_7);
        b7_x3_step_rotary(b, p, w);
    }
}

static void b7_x3_step(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w, SnTerrainCtx *tctx) {
    sn_u8 cur_state = b->state;
    if (cur_state == SN_BZ7_INIT) {
        b7_x3_step_init(b, p, w);
        return;
    } else if (cur_state == SN_BZ7_INTRO) {
        sn_s32 qx = b->qx + b->qvx;
        sn_s32 qy = b->qy + b->qvy;
        sn_s16 wx = (sn_s16)(X3_ORIG_X + (sn_s16)(qx >> 8));
        sn_s16 wy = (sn_s16)(X3_ORIG_Y + (sn_s16)(qy >> 8));

        b->qx = qx;
        b->qy = qy;
        if (b->qvy == 0L) {
            sn_u16 ba = (sn_u16)((b->sslot[X3_S_BOB_ANG] + 8) & 0x3FF);
            b->sslot[X3_S_BOB_ANG] = (sn_s16)ba;
            wy = (sn_s16)(wy + (SN_COS(ba) >> 12));
        } else {
            b->sslot[X3_S_BOB_ANG] = 0;
        }
        b->cur_x = wx;
        b->cur_y = wy;

        b7_tick_egg_anim(b, 1u);

        if (b->sub == 0u) {
            if (b->qy <= SN_Q(110)) {
                b->qy = SN_Q(110);
                b->qvx = 0L;
                b->qvy = 0L;
                b->timer = 15u;
                b->sub = 1u;
            }
        } else if (b->sub == 1u) {
            b->timer--;
            if (b->timer == 0u) {
                b->bslot[X3_B_ROT_SUB] = 1u;
                b->sub = 2u;
            }
        } else if (b->sub == 2u) {
            if (b->bslot[X3_B_ROT_SUB] == 4u) {
                b7_set_egg_var(b, 1u);
                b->sub = 3u;
            }
        } else if (b->sub == 3u) {
            if (b->egg_anim_over) {
                b->bslot[X3_B_ROT_SUB] = 5u;
                b7_set_egg_var(b, 0u);
                b->sub = 4u;
            }
        } else if (b->sub == 4u) {
            if (b->bslot[X3_B_ROT_SUB] == 7u) {
                b->timer = 15u;
                b->sub = 5u;
            }
        } else {
            b->timer--;
            if (b->timer == 0u) {
                b->combat_ready = 1u;
                b->sub = 0u;
                b->state = SN_BZ7_COMBAT;
            }
        }
        b7_x3_step_rotary(b, p, w);
        b7_x3_draw_body(b, w, wx, wy);
        return;
    } else if (cur_state == SN_BZ7_COMBAT) {
        sn_s32 qvx = b->qvx + b->qslot[X3_Q_AX];
        sn_s32 qx = b->qx;
        sn_s32 qy = b->qy + b->qvy;
        sn_s16 wx;
        sn_s16 wy;

        if (b->hflip != 0u) {
            qx = qx - qvx;
        } else {
            qx = qx + qvx;
        }
        wx = (sn_s16)(X3_ORIG_X + (sn_s16)(qx >> 8));
        wy = (sn_s16)(X3_ORIG_Y + (sn_s16)(qy >> 8));

        b->qvx = qvx;
        b->qx = qx;
        b->qy = qy;
        if (b->qvy == 0L) {
            sn_u16 ba = (sn_u16)((b->sslot[X3_S_BOB_ANG] + 8) & 0x3FF);
            b->sslot[X3_S_BOB_ANG] = (sn_s16)ba;
            wy = (sn_s16)(wy + (SN_COS(ba) >> 12));
        } else {
            b->sslot[X3_S_BOB_ANG] = 0;
        }
        b->cur_x = wx;
        b->cur_y = wy;

        /* sub_8036E20: vulnerable cockpit top ONLY when rotary shield is not raised (!(rot_flags & 4)) */
        if (b->invuln == 0u) {
            sn_u8 col = 0u;
            if ((b->bslot[X3_B_ROT_FLG] & 4u) == 0u) {
                col = b7_coll_player_enemy(p, w, wx, wy, -18, -27, 17, -14, b->hflip);
            }
            if (col == 0u) {
                col = b7_coll_hazard_player(p, w, wx, wy, -22, -16, 24, 31, b->hflip);
            }
            if (col == 1u) {
                b->hits++;
                b->invuln = 32u;
                b7_set_egg_var(b, 2u);
                sn_entities_spawn_particle(w, wx, (sn_s16)(wy - 16), OBJ_SPR_EXPLOSION, 14u);
                sn_sfx_play(SN_SFX_BOSS_HIT);
            } else if (col == 2u) {
                b7_set_egg_var(b, 3u);
            }
        }

        if (b->hits > 7u) {
            /* sub_803803C */
            b->sub = 0u;
            b->qvx = 0L;
            b->qvy = 0L;
            b->invuln = 0u;
            b7_set_egg_var(b, 2u);
            p->cam.min_x = p->cam.x;
            p->cam.max_x = (sn_s16)(p->cam.x + SN_VIRT_W);
            p->qSpeedGround = 0;
            p->cutscene_lock = 1u;
            p->stage_flags |= 3u;
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
            sn_player_add_score(p, 1000u);
            b->state = SN_BZ7_DEFEAT;
            b7_x3_step_defeat_body(b, p, w, tctx);
            b7_x3_step_rotary(b, p, w);
            if (b->sub <= 1u) {
                b7_x3_draw_body(b, w, b->cur_x, b->cur_y);
            }
            b7_x3_step_bombs(b, p, w, tctx);
            b7_x3_step_claw(b, p, w, tctx);
            return;
        }

        if (b->egg_var != 0u && b->egg_anim_over) {
            b7_set_egg_var(b, 0u);
        }
        b7_tick_egg_anim(b, 1u);
        if (b->invuln != 0u) {
            b->invuln--;
        }

        /* Task_803775C AI state machine (WITH all 4 laser NONMATCH .inc fixes) */
        if (b->sub == 0x00u || b->sub == 0x01u) {
            if (b->sub == 0x00u) {
                sn_u8 rnd = (sn_u8)((sn_player_pseudo_random(p) & 0x30UL) >> 4);
                b->bslot[X3_B_ATK_KIND] = 0u;
                b->bslot[X3_B_ROT_SUB] = 8u;
                b->sub = 0x01u;
                if (rnd == 1u) {
                    b->timer = 180u;
                } else if (rnd == 2u) {
                    b->timer = 240u;
                } else {
                    b->timer = 90u;
                }
            }
            b->timer--;
            if (b->timer == 0u) {
                sn_u8 ak = b7_x3_pick_attack(p, wx);
                b->bslot[X3_B_ATK_KIND] = ak;
                if (ak != 4u) {
                    b->timer = 10u;
                    b->sub = 0x02u;
                } else {
                    b->bslot[X3_B_ROT_SUB] = 10u;
                    b->timer = 20u;
                    b->sub = 0x40u;
                }
            }
        } else if (b->sub == 0x02u) {
            sn_u8 rf = (sn_u8)(b->bslot[X3_B_ROT_FLG] & 1u);
            b->bslot[X3_B_ROT_FLG] = rf;
            if (rf != 0u) {
                b->timer--;
                if (b->timer == 0u) {
                    b->timer = 10u;
                    b->sub = 0x03u;
                    b->bslot[X3_B_ROT_SUB] = 10u;
                }
            }
        } else if (b->sub == 0x03u) {
            if ((b->bslot[X3_B_ROT_FLG] & 2u) != 0u) {
                b->timer--;
                if (b->timer == 0u) {
                    sn_u8 ak = b->bslot[X3_B_ATK_KIND];
                    b->bslot[X3_B_ROT_SUB] = 13u;
                    b->sub = (sn_u8)(ak << 4);
                    if (ak == 2u) {
                        b->timer = 30u;
                        sn_sfx_play(SN_SFX_BOSS_SLAM);
                    } else if (ak == 1u) {
                        b->timer = 0u;
                    }
                }
            }
        } else if (b->sub == 0x04u) {
            b->bslot[X3_B_ROT_SUB] = 15u;
            b->bslot[X3_B_ATK_KIND] = 0u;
            b->sub = 0x05u;
        } else if (b->sub == 0x05u) {
            if ((b->bslot[X3_B_ROT_FLG] & 4u) != 0u) {
                b->sub = 0x00u;
            }
        } else if (b->sub == 0x10u) {
            b7_x3_spawn_bomb(b, p);
            b->timer++;
            b->qvx = 0x200L;
            b->qslot[X3_Q_AX] = -0x40L;
            b->sub = 0x11u;
        } else if (b->sub == 0x11u) {
            sn_u8 done = 0u;
            if (b->qvx <= 0L) {
                sn_s32 qax = b->qslot[X3_Q_AX];
                sn_s32 t = (qax < 0L) ? (qax + 3L) : qax;
                b->qslot[X3_Q_AX] = qax - (t >> 2);
            }
            if (b->hflip != 0u) {
                if (b->qx >= -0x7400L) {
                    b->qx = -0x7400L;
                    done = 1u;
                }
            } else if (b->qx <= 0x7400L) {
                b->qx = 0x7400L;
                done = 1u;
            }
            if (done != 0u) {
                b->qvx = 0L;
                b->qslot[X3_Q_AX] = 0L;
                b->sub = (b->timer != 0u) ? 0x04u : 0x10u;
            }
        } else if (b->sub == 0x20u) {
            /* Attack 2: Horizontal Laser WITH ALL 4 NONMATCH Task_803775C.inc fixes */
            b->timer--;
            if (b->timer == 0u) {
                b->sub = 0x04u;
            } else {
                sn_s16 d = (sn_s16)((sn_s16)b->timer - 15);
                sn_s16 h;
                sn_s16 sx_scr = (sn_s16)(wx - p->cam.x);
                sn_s16 cam_cx = (sn_s16)(p->cam.x + SN_VIRT_CENTER_X);
                sn_s8  rl;
                sn_s8  rr;
                sn_s8  rt;
                sn_s8  rb;
                sn_u8  lhit;
                sn_u8  k;

                if (d < 0) {
                    d = (sn_s16)(-d);
                }
                h = (sn_s16)(15 - d);
                if (h > 11) {
                    h = 11;
                }
                rt = (sn_s8)(-h);
                rb = (sn_s8)(h);

                if (b->hflip != 0u) {
                    /* Facing RIGHT: spans world [bossX + 32 .. camX + 240] relative to camX + 120 */
                    rl = (sn_s8)(sx_scr - 88);
                    rr = 120;
                } else {
                    /* Facing LEFT (strict else branch!): spans world [camX .. bossX - 32] */
                    rl = -120;
                    rr = (sn_s8)(sx_scr - 152);
                }
                lhit = b7_coll_hazard_player(p, w, cam_cx, wy, rl, rt, rr, rb, 0u);
                if (lhit == 2u) {
                    b7_set_egg_var(b, 3u);
                }
                /* Draw compact beam orbs (4 cells) for visual telegraph on NGPC */
                for (k = 0u; k < 4u; ++k) {
                    sn_s16 step = (sn_s16)(32 + (sn_s16)((sn_u16)k << 5));
                    sn_s16 lx = b->hflip ? (sn_s16)(wx + step) : (sn_s16)(wx - step);
                    sn_entities_add_draw(w, lx, wy, OBJ_SPR_BOSSX3_ORB, 0u);
                }
            }
        } else if (b->sub == 0x30u) {
            b7_x3_spawn_claw(b);
            b->sub = 0x31u;
        } else if (b->sub == 0x32u) {
            b->sub = 0x04u;
        } else if (b->sub == 0x33u) {
            b->qvx = -SN_Q(2);
            b->timer = 0u;
            b->sub = 0x34u;
        } else if (b->sub == 0x34u) {
            sn_u8 hit_side = 0u;
            sn_s32 clamp_x = 0L;
            if (b->timer != 0u) {
                b->bslot[X3_B_ROT_SUB] = 15u;
                b->timer = 0u;
            }
            if (b->hflip != 0u) {
                if (b->qx >= 0xD000L) {
                    clamp_x = 0xD000L;
                    hit_side = 1u;
                }
            } else if (b->qx <= -0xD000L) {
                clamp_x = -0xD000L;
                hit_side = 1u;
            }
            if (hit_side != 0u) {
                b->qx = clamp_x;
                b->hflip ^= 1u;
                b->sub = 0x35u;
            }
        } else if (b->sub == 0x35u) {
            sn_u8 hit_home = 0u;
            sn_s32 clamp_x = 0L;
            if (b->hflip != 0u) {
                if (b->qx >= -0x7400L) {
                    clamp_x = -0x7400L;
                    hit_home = 1u;
                }
            } else if (b->qx <= 0x7400L) {
                clamp_x = 0x7400L;
                hit_home = 1u;
            }
            if (hit_home != 0u) {
                b->qx = clamp_x;
                b->qvx = 0L;
                b->sub = 0x00u;
            }
        } else if (b->sub == 0x40u) {
            if ((b->bslot[X3_B_ROT_FLG] & 2u) != 0u) {
                b->timer--;
                if (b->timer == 0u) {
                    b->qvx = -0x300L;
                    b->sub = 0x41u;
                }
            }
        } else if (b->sub == 0x41u) {
            sn_u8 hit_side = 0u;
            sn_s32 clamp_x = 0L;
            if (b->hflip != 0u) {
                if (b->qx >= 0xD000L) {
                    clamp_x = 0xD000L;
                    hit_side = 1u;
                }
            } else if (b->qx <= -0xD000L) {
                clamp_x = -0xD000L;
                hit_side = 1u;
            }
            if (hit_side != 0u) {
                b->qvx = -0x200L;
                b->bslot[X3_B_ROT_SUB] = 19u;
                b->qx = clamp_x;
                b->hflip ^= 1u;
                b->sub = 0x42u;
            }
        } else if (b->sub == 0x42u) {
            sn_u8 hit_home = 0u;
            if (b->hflip != 0u) {
                if (b->qx >= -0x7400L) {
                    b->qx = -0x7400L;
                    b->qvx = 0L;
                    hit_home = 1u;
                }
            } else if (b->qx <= 0x7400L) {
                b->qx = 0x7400L;
                b->qvx = 0L;
                hit_home = 1u;
            }
            if (hit_home != 0u && (b->bslot[X3_B_ROT_FLG] & 4u) != 0u) {
                b->sub = 0x00u;
            }
        }

        b7_x3_step_rotary(b, p, w);
        b7_x3_draw_body(b, w, wx, wy);
        b7_x3_step_bombs(b, p, w, tctx);
        b7_x3_step_claw(b, p, w, tctx);
        return;
    } else if (cur_state == SN_BZ7_DEFEAT) {
        b7_x3_step_defeat_body(b, p, w, tctx);
        b7_x3_step_rotary(b, p, w);
        if (b->sub <= 1u) {
            b7_x3_draw_body(b, w, b->cur_x, b->cur_y);
        }
        b7_x3_step_bombs(b, p, w, tctx);
        b7_x3_step_claw(b, p, w, tctx);
        return;
    }
}

/* =========================================================================
 * Public API
 * ========================================================================= */

void sn_boss_z7_init(SnBossZ7 *b, const SnActDesc *act) {
    (void)act;
    b->active_boss = SN_BZ7_NONE;
    b->x1_done = 0u;
    b->x2_done = 0u;
    b->x3_done = 0u;
    b->state = SN_BZ7_INIT;
    b->sub = 0u;
    b->hits = 0u;
    b->invuln = 0u;
    b->combat_ready = 0u;
    b->hflip = 0u;
    b->egg_var = 0u;
    b->egg_anim_t = 0u;
    b->egg_anim_over = 0u;
    b->anim_tick = 0u;
    b->pan_defer = 0u;
    b->pan_min_y = 0;
    b->pan_max_y = 0;
    b->timer = 0u;
    b->cur_x = 0;
    b->cur_y = 0;
    b->qx = 0L;
    b->qy = 0L;
    b->qvx = 0L;
    b->qvy = 0L;
    b7_clear_slots(b);
}

void sn_boss_z7_on_respawn(SnBossZ7 *b, const SnActDesc *act) {
    /* On death respawn, reset active boss fight cleanly; checkpoint sets p->boss_index = 1
     * so Boss X2 is skipped automatically by its spawn guard. */
    sn_boss_z7_init(b, act);
}

void sn_boss_z7_step(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w,
                     const SnActDesc *act, SnTerrainCtx *tctx) {
    if (!act || act->act_index != SN_ACT_Z7_1) {
        return;
    }

    b->anim_tick++;

    if (b->pan_defer != 0u) {
        b->pan_defer = 0u;
        p->cam.pan_active = 1u;
        p->cam.pan_min_y = b->pan_min_y;
        p->cam.pan_max_y = b->pan_max_y;
        p->cam.pan_min_x = p->cam.min_x;
    }

    if (b->active_boss == SN_BZ7_NONE) {
        sn_s16 cx = p->cam.x;
        /* SA1 EntitiesManager spawns boss when entity enters display range (cam.x + 368);
         * boss task runs starting on the NEXT frame. */
        if (b->x1_done == 0u && cx >= (X1_ORIG_X - 368) && cx <= (X1_ORIG_X + SN_VIRT_CENTER_X)) {
            b7_x1_activate(b);
            return;
        } else if (b->x2_done == 0u && p->boss_index == 0u &&
                   cx >= (X2_ORIG_X - 368) && cx <= (X2_ORIG_X + SN_VIRT_CENTER_X)) {
            b7_x2_activate(b);
            return;
        } else if (b->x3_done == 0u && cx >= (X3_ORIG_X - 368) && cx <= (X3_ORIG_X + SN_VIRT_CENTER_X)) {
            b7_x3_activate(b, p->easy_mode);
            return;
        } else {
            return;
        }
    }

    if (b->active_boss == SN_BZ7_X1) {
        sn_s16 fx;
        sn_s16 fy;
        b7_x1_step(b, p, w, act);
        sn_entities_mark_prio_end(w);
        fx = b->cur_x;
        fy = (sn_s16)(b->cur_y + 28);
        if (b->bslot[X1_B_BALL_ST] == 2u) {
            fx = (sn_s16)(b->cur_x + ((b->sslot[17] - b->cur_x) >> 1));
        }
        sn_camera_set_boss_view(SN_BV_FOCUS_X | SN_BV_FOCUS_Y, fx, fy);
        return;
    } else if (b->active_boss == SN_BZ7_X2) {
        b7_x2_step(b, p, w, act, tctx);
        sn_entities_mark_prio_end(w);
        sn_camera_set_boss_view(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP, b->cur_x, (sn_s16)(X2_ORIG_Y - 12));
        return;
    } else if (b->active_boss == SN_BZ7_X3) {
        b7_x3_step(b, p, w, tctx);
        sn_entities_mark_prio_end(w);
        sn_camera_set_boss_view(SN_BV_FOCUS_X | SN_BV_ARENA_Y, b->cur_x, b->cur_y);
        return;
    }
}

void sn_boss_z7_get_scr2_view(const SnBossZ7 *b, SnBossScr2View *out) {
    if (!b || !out) {
        return;
    }
    out->wx = 0;
    out->wy = 0;
    out->boss_id = (sn_u8)SN_BOSS_SCR2_NONE;
    out->frame = 0u;
    out->hflip = 0u;
    out->vflip = 0u;
    out->visible = 0u;
    out->active = 0u;

    /* All 3 Zone 7 bosses (X1, X2, X3) use 1:1 SCR2 chassis. */
    if (b->active_boss == SN_BZ7_X1) {
        if (b->state == SN_BZ7_INTRO || b->state == SN_BZ7_COMBAT || b->state == SN_BZ7_DEFEAT) {
            sn_u8 flash = (sn_u8)(b->state == SN_BZ7_COMBAT &&
                                  b->invuln > 16u && (b->invuln & 2u) == 0u);
            sn_u8 intro_pre = (sn_u8)(b->state == SN_BZ7_INTRO && b->sub == 0u && b->qy == -0x6000L);
            out->wx = b->cur_x;
            out->wy = b->cur_y;
            out->boss_id = (sn_u8)SN_BOSS_SCR2_Z7_X1;
            out->frame = 0u;
            out->hflip = b->hflip ? 1u : 0u;
            out->vflip = 0u;
            out->visible = (flash || intro_pre) ? 0u : 1u;
            out->active = 1u;
        }
    } else if (b->active_boss == SN_BZ7_X2) {
        if (b->state == SN_BZ7_INTRO || b->state == SN_BZ7_COMBAT ||
            (b->state == SN_BZ7_DEFEAT && b->sub < 2u)) {
            sn_u8 flash = (sn_u8)(b->state == SN_BZ7_COMBAT &&
                                  b->invuln > 16u && (b->invuln & 2u) == 0u);
            out->wx = b->cur_x;
            out->wy = b->cur_y;
            out->boss_id = (sn_u8)SN_BOSS_SCR2_Z7_X2;
            out->frame = 0u;
            out->hflip = b->hflip ? 1u : 0u;
            out->vflip = 0u;
            out->visible = flash ? 0u : 1u;
            out->active = 1u;
        }
    } else if (b->active_boss == SN_BZ7_X3) {
        if (b->state == SN_BZ7_INTRO || b->state == SN_BZ7_COMBAT ||
            (b->state == SN_BZ7_DEFEAT && b->sub <= 1u)) {
            sn_u8 flash = (sn_u8)(b->hits < 8u &&
                                  b->invuln > 16u && (b->invuln & 2u) == 0u);
            out->wx = b->cur_x;
            out->wy = b->cur_y;
            out->boss_id = (sn_u8)SN_BOSS_SCR2_Z7_X3;
            out->frame = (sn_u8)(((b->anim_tick & 4u) != 0u) ? 1u : 0u);
            out->hflip = b->hflip ? 1u : 0u;
            out->vflip = 0u;
            out->visible = flash ? 0u : 1u;
            out->active = 1u;
        }
    }
}
