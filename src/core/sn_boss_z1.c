#include "sn_boss_z1.h"
#include "sn_math.h"
#include "sn_terrain.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 1 Boss: Egg Hammer Tank II (NGHZ Act 2).
 * Implements SA1 boss_1_egg_hammer_tank.c + all 4 NONMATCH .inc behaviors:
 *   - BOSS_1_INTRO at (10544, 648), trigger cam.x >= 10176
 *   - EGG_HAMMER_TANK at (10968, 752), trigger cam.x >= 10600
 *   - Phase 1 continuous +/-Q(1) patrol + 96 px 5-segment hammer
 *   - Phase 2 (7th hit) 360-deg hammer tank-catapult flip arc
 *   - Defeat bounce (-0.75 * vy), 240f explosion, PostBossEggMobile + BossCapsule
 * OAM budget: SCR2 chassis (0) + Eggman (6) + 5 segs (5) + 32x32 hammer (16) = 27 cells (<= 36).
 */

#define B1_INTRO_OX      10544
#define B1_INTRO_OY      648
#define B1_INTRO_TRIG_X  10176  /* 10544 - (240 + 128) */

#define B1_TANK_OX       10968
#define B1_TANK_OY       752
#define B1_TANK_TRIG_X   10600  /* 10968 - (240 + 128) */

#define B1_HIT_NONE      0u
#define B1_HIT_ENEMY     1u
#define B1_HIT_PLAYER    2u

/* Module-scope terrain context avoids &local stack pointers on NgpCraft */
static SnTerrainCtx s_b1_tctx;

static sn_u8 b1_rect_overlap(sn_s16 x0, sn_s16 y0, sn_s8 l0, sn_s8 t0, sn_s8 r0, sn_s8 b0,
                             sn_s16 x1, sn_s16 y1, sn_s8 l1, sn_s8 t1, sn_s8 r1, sn_s8 b1) {
    sn_s16 ax0 = (sn_s16)(x0 + (sn_s16)l0);
    sn_s16 ax1 = (sn_s16)(x0 + (sn_s16)r0);
    sn_s16 bx0 = (sn_s16)(x1 + (sn_s16)l1);
    sn_s16 bx1 = (sn_s16)(x1 + (sn_s16)r1);
    sn_s16 ay0;
    sn_s16 ay1;
    sn_s16 by0;
    sn_s16 by1;
    if (ax1 < bx0 || bx1 < ax0) {
        return 0u;
    }
    ay0 = (sn_s16)(y0 + (sn_s16)t0);
    ay1 = (sn_s16)(y0 + (sn_s16)b0);
    by0 = (sn_s16)(y1 + (sn_s16)t1);
    by1 = (sn_s16)(y1 + (sn_s16)b1);
    if (ay1 < by0 || by1 < ay0) {
        return 0u;
    }
    return 1u;
}

static sn_s16 b1_mul3_shr9(sn_s32 v) {
    sn_s32 v3 = v + v + v;
    return (sn_s16)(v3 >> 9);
}

static sn_s16 b1_arm_seg_off(sn_s16 trig_val, sn_u8 idx) {
    sn_s32 v = (sn_s32)trig_val;
    if (idx == 0u) {
        return 0;
    }
    if (idx == 1u) {
        return (sn_s16)(v >> 10);
    }
    if (idx == 2u) {
        return (sn_s16)(v >> 9);
    }
    if (idx == 3u) {
        sn_s32 v3 = v + v + v;
        return (sn_s16)(v3 >> 10);
    }
    return (sn_s16)(v >> 8);
}

static sn_u8 b1_coll_player_boss1(const SnBossZ1 *b, SnPlayerState *p, SnEntityWorld *w,
                                  sn_s16 wx, sn_s16 wy) {
    sn_s16 px;
    sn_s16 py;
    sn_s8  hb0_l;
    sn_s8  hb0_r;
    sn_s8  p0_l;
    sn_s8  p0_t;
    sn_s8  p0_r;
    sn_s8  p0_b;

    if (!b->body_hb_ready || p->dead_timer > 0u) {
        return B1_HIT_NONE;
    }

    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    /* Lossless AABB early-out: max player hb1 is [-48..48, -42..33], tank body is [-32..32, -56..0] */
    if (px < (sn_s16)(wx - 84) || px > (sn_s16)(wx + 84) ||
        py < (sn_s16)(wy - 98) || py > (sn_s16)(wy + 44)) {
        return B1_HIT_NONE;
    }
    hb0_l = b->hb0_xflip ? -29 : -32;
    hb0_r = b->hb0_xflip ? 32 : 29;
    p0_l = sn_player_hb0_l(p);
    p0_t = sn_player_hb0_t(p);
    p0_r = sn_player_hb0_r(p);
    p0_b = sn_player_hb0_b(p);

    /* SA1 Coll_Player_Boss_1: check armored hub hb1 BEFORE vulnerable body hb0 */
    if (sn_player_hb1_active(p)) {
        sn_s8 p1_l;
        sn_s8 p1_t;
        sn_s8 p1_r;
        sn_s8 p1_b;
        if (b1_rect_overlap(wx, wy, -16, -36, 16, -16, px, py, p0_l, p0_t, p0_r, p0_b)) {
            sn_entities_hurt_player(w, p, wx);
            return B1_HIT_PLAYER;
        }
        p1_l = sn_player_hb1_l(p);
        p1_t = sn_player_hb1_t(p);
        p1_r = sn_player_hb1_r(p);
        p1_b = sn_player_hb1_b(p);
        if (b1_rect_overlap(wx, wy, hb0_l, -56, hb0_r, 0, px, py, p1_l, p1_t, p1_r, p1_b)) {
            if (p->active_char == SN_CHAR_ID_AMY) {
                p->qSpeedAirX = (sn_s16)(p->qSpeedAirX >> 1);
            } else {
                p->qSpeedAirX = (sn_s16)(-p->qSpeedAirX);
            }
            p->qSpeedAirY = (sn_s16)(-p->qSpeedAirY);
            return B1_HIT_ENEMY;
        }
    }

    if (b1_rect_overlap(wx, wy, hb0_l, -56, hb0_r, 0, px, py, p0_l, p0_t, p0_r, p0_b)) {
        sn_entities_hurt_player(w, p, wx);
        return B1_HIT_PLAYER;
    }

    return B1_HIT_NONE;
}

static void b1_update_body_anim(SnBossZ1 *b) {
    if (b->body_anim_tick == 0u) {
        b->body_hb_ready = 1u;
        b->hb0_xflip = b->x_flip;
    }
    b->body_anim_tick++;
    if (b->body_anim_tick >= 12u) {
        b->body_anim_tick = 0u;
    }
    if (b->egg_timer > 0u) {
        b->egg_timer--;
        if (b->egg_timer == 0u) {
            b->egg_var = 0u;
        }
    }
}

static void b1_step_hammer_combat(SnBossZ1 *b, SnPlayerState *p, SnEntityWorld *w,
                                  sn_s16 wx, sn_s16 wy) {
    sn_u16 rot = (sn_u16)b->angle & 0x3FFu;
    sn_s16 pivot_y = (sn_s16)(wy - 36);
    sn_s16 cos_v = SN_COS(rot);
    sn_s16 sin_v = SN_SIN(rot);
    sn_s32 c3 = (sn_s32)cos_v;
    sn_s32 s3 = (sn_s32)sin_v;
    sn_s16 hx;
    sn_s16 hy;

    c3 += (sn_s32)cos_v;
    c3 += (sn_s32)cos_v;
    s3 += (sn_s32)sin_v;
    s3 += (sn_s32)sin_v;
    hx = (sn_s16)(wx + (sn_s16)(c3 >> 9));
    hy = (sn_s16)(pivot_y + (sn_s16)(s3 >> 9));

    b->ham_x = hx;
    b->ham_y = hy;

    /* SA1 Task_EHTHammer: hammer hitbox [-16,-16,16,16] active whenever unk9B == 0 */
    if (b->invuln == 0u && p->dead_timer == 0u) {
        sn_s16 px = (sn_s16)(p->qWorldX >> 8);
        sn_s16 py = (sn_s16)(p->qWorldY >> 8);
        sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
        sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
        if ((sn_s16)(hx + 16) >= (sn_s16)(px - ox) && (sn_s16)(px + ox) >= (sn_s16)(hx - 16) &&
            (sn_s16)(hy + 16) >= (sn_s16)(py - oy) && (sn_s16)(py + oy) >= (sn_s16)(hy - 16)) {
            sn_entities_hurt_player(w, p, hx);
            b->egg_var = 1u;
            b->egg_timer = 36u;
        }
    }

    /* Draw hammer head before 5 arm segments so hammer layers in front of joint on K2GE */
    sn_entities_add_draw(w, hx, hy, OBJ_SPR_BOSS_HAMMER, b->x_flip ? 1u : 0u);
    sn_entities_add_draw(w, wx, pivot_y, OBJ_SPR_BOSS_SEG, 0u);
    sn_entities_add_draw(w, (sn_s16)(wx + (sn_s16)(cos_v >> 10)),
                            (sn_s16)(pivot_y + (sn_s16)(sin_v >> 10)), OBJ_SPR_BOSS_SEG, 0u);
    sn_entities_add_draw(w, (sn_s16)(wx + (sn_s16)(cos_v >> 9)),
                            (sn_s16)(pivot_y + (sn_s16)(sin_v >> 9)), OBJ_SPR_BOSS_SEG, 0u);
    sn_entities_add_draw(w, (sn_s16)(wx + (sn_s16)(c3 >> 10)),
                            (sn_s16)(pivot_y + (sn_s16)(s3 >> 10)), OBJ_SPR_BOSS_SEG, 0u);
    sn_entities_add_draw(w, (sn_s16)(wx + (sn_s16)(cos_v >> 8)),
                            (sn_s16)(pivot_y + (sn_s16)(sin_v >> 8)), OBJ_SPR_BOSS_SEG, 0u);
}

static void b1_draw_tank_body(const SnBossZ1 *b, SnEntityWorld *w, sn_s16 wx, sn_s16 wy) {
    sn_u8  hflip = b->x_flip ? 1u : 0u;
    sn_s16 body_y = wy;
    sn_s16 egg_x;
    sn_s16 egg_y;
    /* Keep defeated treads on bridge deck (y=752) instead of sinking into front rail at wy=755 */
    if (b->state >= SN_BOSS_DEFEAT_BOUNCE && body_y > B1_TANK_OY) {
        body_y = B1_TANK_OY;
    }
    /* Retail SA1 anim 610 (Eggman) opaque span is [-18..7, -63..-48] relative to (wx, body_y).
     * OBJ_SPR_BOSS_EGGMAN (24x15, op_x=[-12..11], op_y=[-15..-1]) aligns at (wx -/+ 5, body_y - 47).
     * Do not apply retail's -1px v2 bob on body_anim_tick >= 8: our 1-frame SCR2 tank chassis does not
     * bob upward, so shifting Eggman up 1px opens a 1px sky gap above the cockpit rim at y=-47. */
    egg_x = hflip ? (sn_s16)(wx + 5) : (sn_s16)(wx - 5);
    egg_y = (sn_s16)(body_y - 47);
    /* Main 72x55 chassis renders on K2GE SCR2 (0 OAM); emit only OAM Eggman cockpit. */
    sn_entities_add_draw(w, egg_x, egg_y, OBJ_SPR_BOSS_EGGMAN, hflip);
}

static void b1_launch_defeat_debris(SnBossZ1 *b, const SnPlayerState *p, sn_s16 wx, sn_s16 wy) {
    sn_u16 rot = (sn_u16)b->angle & 0x3FFu;
    sn_s16 pivot_y = (sn_s16)(wy - 36);
    sn_s16 hx;
    sn_s16 hy;
    sn_s16 hrot = 0;
    sn_u8  i;

    /* SA1 boss_1__Task_80271E4.inc: odd arm segments (unk50 & 1) launch +Q(2), even launch -Q(2) */
    for (i = 0u; i < SN_BOSS_Z1_ARM_SEGS; ++i) {
        SnBossZ1Debris *arm = &b->arms[i];
        arm->active = 1u;
        arm->timer = 0u;
        arm->ox = (sn_s16)(wx + b1_arm_seg_off(SN_COS(rot), i));
        arm->oy = (sn_s16)(pivot_y + b1_arm_seg_off(SN_SIN(rot), i));
        arm->qx = 0L;
        arm->qy = 0L;
        arm->qvx = (i & 1u) ? SN_Q(2) : -SN_Q(2);
        arm->qvy = -SN_Q(6);
    }

    /* SA1 boss_1__Task_8027600.inc: tf->rotation += gSpriteTransformRotation is unconditional */
    if (b->angle < 0) {
        sn_s16 tmp = (sn_s16)(-b->angle - 512);
        if (tmp > 0) {
            hrot = tmp;
        }
    } else if (b->angle > 0) {
        hrot = (sn_s16)(-b->angle);
    }
    hrot = (sn_s16)((hrot + (sn_s16)rot) & 0x3FF);
    b->ham_rot = hrot;
    b->ham_rot_spd = 42;

    hx = (sn_s16)(wx + b1_mul3_shr9((sn_s32)SN_COS(rot)));
    hy = (sn_s16)(pivot_y + b1_mul3_shr9((sn_s32)SN_SIN(rot)));
    b->hammer_deb.active = 1u;
    b->hammer_deb.timer = 0u;
    b->hammer_deb.ox = hx;
    b->hammer_deb.oy = hy;
    b->hammer_deb.qx = 0L;
    b->hammer_deb.qy = 0L;
    b->hammer_deb.qvx = (hx < (sn_s16)(p->cam.x + SN_VIRT_CENTER_X)) ? SN_Q(2) : -SN_Q(2);
    b->hammer_deb.qvy = -SN_Q(6);
}

static void b1_step_defeat_debris(SnBossZ1 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_u8 i;

    for (i = 0u; i < SN_BOSS_Z1_ARM_SEGS; ++i) {
        SnBossZ1Debris *arm = &b->arms[i];
        sn_s16 ax;
        sn_s16 ay;
        if (!arm->active) {
            continue;
        }
        if (arm->timer++ > 180u) {
            arm->active = 0u;
            continue;
        }
        arm->qvy = (sn_s16)(arm->qvy + 0x28);
        arm->qx += (sn_s32)arm->qvx;
        arm->qy += (sn_s32)arm->qvy;
        ax = (sn_s16)(arm->ox + (sn_s16)(arm->qx >> 8));
        ay = (sn_s16)(arm->oy + (sn_s16)(arm->qy >> 8));
        if (arm->qvy > 0 && act->coll_map) {
            sn_s32 res;
            s_b1_tctx.map = act->coll_map;
            sn_div12_caches_clear(&s_b1_tctx);
            res = sn_coll_probe_1tile(&s_b1_tctx, (sn_s32)ay, (sn_s32)ax, 1u, 8, SN_PROBE_HEIGHT_Y);
            if (res < 0L) {
                arm->qy += SN_Q(res);
                arm->qvy = (sn_s16)((arm->qvy >> 2) - arm->qvy);
                ay = (sn_s16)(arm->oy + (sn_s16)(arm->qy >> 8));
            }
        }
        if (ax > (sn_s16)(p->cam.x + SN_VIRT_W) || ax < p->cam.x) {
            arm->qvx = (sn_s16)(-arm->qvx);
        }
        sn_entities_add_draw(w, ax, ay, OBJ_SPR_BOSS_SEG, 0u);
    }

    if (b->hammer_deb.active) {
        SnBossZ1Debris *hm = &b->hammer_deb;
        if (hm->timer++ > 180u) {
            hm->active = 0u;
        } else {
            sn_s16 hx;
            sn_s16 hy;
            hm->qvy = (sn_s16)(hm->qvy + 0x28);
            hm->qx += (sn_s32)hm->qvx;
            hm->qy += (sn_s32)hm->qvy;
            hx = (sn_s16)(hm->ox + (sn_s16)(hm->qx >> 8));
            hy = (sn_s16)(hm->oy + (sn_s16)(hm->qy >> 8));
            if (hm->qvy > 0 && act->coll_map) {
                sn_s32 res;
                s_b1_tctx.map = act->coll_map;
                sn_div12_caches_clear(&s_b1_tctx);
                res = sn_coll_probe_1tile(&s_b1_tctx, (sn_s32)hy, (sn_s32)hx, 1u, 8, SN_PROBE_HEIGHT_Y);
                if (res < 0L) {
                    hm->qy += SN_Q(res);
                    hm->qvy = (sn_s16)((hm->qvy >> 2) - hm->qvy);
                    b->ham_rot_spd = (sn_s16)(-b->ham_rot_spd);
                    hy = (sn_s16)(hm->oy + (sn_s16)(hm->qy >> 8));
                }
            }
            b->ham_rot = (sn_s16)((b->ham_rot + b->ham_rot_spd) & 0x3FF);
            sn_entities_add_draw(w, hx, (hy > 736) ? 736 : hy, OBJ_SPR_BOSS_HAMMER, (b->ham_rot & 0x200) ? 1u : 0u);
        }
    }
}

static void b1_step_phase1(SnBossZ1 *b, SnPlayerState *p, SnEntityWorld *w) {
    sn_s16 wx;
    sn_s16 wy;
    sn_u8  vis = 1u;

    b->angle = (sn_s16)(b->angle + b->ang_vel);
    if (!(b->angle > -568 && b->angle < 56)) {
        sn_sfx_play(SN_SFX_BOSS_SLAM);
        b->ang_vel = (sn_s16)(-b->ang_vel);
        sn_player_start_shake(p, 0x0800, 0x0040, 0x0100, -1, SN_SHAKE_VERT);
    }

    if (b->x_flip) {
        b->qx += SN_Q(1L);
    } else {
        b->qx -= SN_Q(1L);
    }

    wx = (sn_s16)(B1_TANK_OX + (sn_s16)(b->qx >> 8));
    wy = B1_TANK_OY;
    b->x = wx;
    b->y = wy;

    if (b->invuln == 0u) {
        sn_u8 coll = b1_coll_player_boss1(b, p, w, wx, wy);
        if (coll == B1_HIT_ENEMY) {
            b->hits++;
            b->hp = (b->hits < SN_BOSS_Z1_MAX_HP) ? (sn_u8)(SN_BOSS_Z1_MAX_HP - b->hits) : 0u;
            b->invuln = 32u;
            if (b->hits == 7u) {
                b->invuln = 64u;
                b->state = SN_BOSS_PHASE2;
            } else if (b->hits > 4u) {
                if (b->ang_vel > 0) {
                    b->ang_vel = (sn_s16)((sn_s8)b->hits + 1);
                } else {
                    b->ang_vel = (sn_s16)(~(sn_s32)(sn_s8)b->hits);
                }
            }
            b->egg_var = 2u;
            b->egg_timer = 24u;
            sn_sfx_play(SN_SFX_BOSS_HIT);
        } else if (coll == B1_HIT_PLAYER) {
            b->egg_var = 1u;
            b->egg_timer = 36u;
        }
    }

    if (wx < (sn_s16)(p->cam.min_x - 64)) {
        b->x_flip = 1u;
    } else if (wx > (sn_s16)(p->cam.max_x + 64)) {
        b->x_flip = 0u;
    }

    b1_update_body_anim(b);

    if (b->invuln != 0u) {
        b->invuln--;
        if (b->invuln <= 16u && (b->invuln & 2u) == 0u) {
            vis = 0u;
        }
    }
    b->scr2_hide = vis ? 0u : 1u;

    sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP), wx, (sn_s16)(B1_TANK_OY - 14));
    if (vis) {
        b1_draw_tank_body(b, w, wx, wy);
    }
    b1_step_hammer_combat(b, p, w, wx, wy);
}

static void b1_step_defeat_bounce(SnBossZ1 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 wx;
    sn_s16 wy;

    b->defeat_vy = (sn_s16)(b->defeat_vy + 0x28);
    b->qy += (sn_s32)b->defeat_vy;
    wx = (sn_s16)(B1_TANK_OX + (sn_s16)(b->qx >> 8));
    wy = (sn_s16)(B1_TANK_OY + (sn_s16)(b->qy >> 8));

    if (act->coll_map) {
        sn_s32 res;
        s_b1_tctx.map = act->coll_map;
        sn_div12_caches_clear(&s_b1_tctx);
        res = sn_coll_probe_1tile(&s_b1_tctx, (sn_s32)(wy - 8), (sn_s32)wx, 1u, 8, SN_PROBE_HEIGHT_Y);
        if (res < 0L) {
            b->qy += SN_Q(res);
            b->defeat_vy = (sn_s16)((b->defeat_vy >> 2) - b->defeat_vy);
            if (b->defeat_vy > -SN_Q(1)) {
                b->defeat_vy = 0;
                b->state = SN_BOSS_DEFEAT_EXPLODE;
            }
        }
    }

    /* SA1 Task_8026C44 stores s->x/s->y from pre-snap worldX/worldY */
    b->x = wx;
    b->y = wy;

    b->timer16++;
    if ((b->timer16 & 7u) == 0u) {
        sn_u32 r = sn_player_pseudo_random(p);
        sn_s16 ex = (sn_s16)(wx + (sn_s16)(r & 0x3Fu) - 32);
        sn_s16 ey = (sn_s16)(wy - (sn_s16)(((r >> 16) & 0x3Fu) + 32u));
        sn_entities_spawn_boss_explosion(w, p, ex, ey);
        sn_sfx_play(SN_SFX_BOSS_EXPLODE);
    }

    b1_update_body_anim(b);
    b->scr2_hide = 0u;
    sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP), wx, (sn_s16)(B1_TANK_OY - 14));
    b1_draw_tank_body(b, w, wx, wy);
    b1_step_defeat_debris(b, p, w, act);
}

static void b1_step_phase2(SnBossZ1 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s32 sp08 = 0L;
    sn_s32 sp0C = 0L;
    sn_s16 wx;
    sn_s16 wy;
    sn_u8  vis = 1u;

    if (b->x_flip) {
        b->ang_vel = (sn_s16)(((sn_s16)(sn_s8)b->hits * 2) - 2);
    } else {
        b->ang_vel = (sn_s16)(-4 - (((sn_s16)(sn_s8)b->hits - 3) * 2));
    }

    b->angle = (sn_s16)(b->angle + b->ang_vel);
    if (b->angle < -768) {
        sn_s32 c56 = (sn_s32)SN_COS(56);
        b->angle = (sn_s16)(b->angle + 1024);
        b->qx -= (c56 + c56 + c56);
    } else if (b->angle > 256) {
        sn_s32 c56 = (sn_s32)SN_COS(56);
        b->angle = (sn_s16)(b->angle - 1024);
        b->qx += (c56 + c56 + c56);
    }

    if (b->angle <= -568) {
        sn_u16 theta = (sn_u16)((512 - b->angle) & 0x3FF);
        sn_s32 dc = (sn_s32)SN_COS(56) - (sn_s32)SN_COS(theta);
        sn_s32 ds = (sn_s32)SN_SIN(theta) - (sn_s32)SN_SIN(56);
        if (b->impact_latch == 0u) {
            b->impact_latch = 1u;
            sn_sfx_play(SN_SFX_BOSS_SLAM);
            sn_player_start_shake(p, 0x0800, 0x0040, 0x0100, -1, SN_SHAKE_VERT);
        }
        sp08 = -((dc + dc + dc) >> 9);
        sp0C = -((ds + ds + ds) >> 9);
    } else if (b->angle > 55) {
        sn_u16 theta = (sn_u16)(b->angle & 0x3FF);
        sn_s32 dc = (sn_s32)SN_COS(56) - (sn_s32)SN_COS(theta);
        sn_s32 ds = (sn_s32)SN_SIN(theta) - (sn_s32)SN_SIN(56);
        if (b->impact_latch == 0u) {
            b->impact_latch = 1u;
            sn_sfx_play(SN_SFX_BOSS_SLAM);
            sn_player_start_shake(p, 0x0800, 0x0040, 0x0100, -1, SN_SHAKE_VERT);
        }
        sp08 = (dc + dc + dc) >> 9;
        sp0C = -((ds + ds + ds) >> 9);
    } else {
        if (b->impact_latch == 1u) {
            b->impact_latch = 0u;
        }
        if (b->x_flip) {
            b->qx += SN_Q(1L);
        } else {
            b->qx -= SN_Q(1L);
        }
    }

    wx = (sn_s16)(B1_TANK_OX + (sn_s16)(b->qx >> 8) + (sn_s16)sp08);
    wy = (sn_s16)(B1_TANK_OY + (sn_s16)sp0C);
    b->x = wx;
    b->y = wy;

    if (b->invuln == 0u) {
        sn_u8 coll = b1_coll_player_boss1(b, p, w, wx, wy);
        if (coll == B1_HIT_ENEMY) {
            b->hits++;
            b->hp = 0u;
            b->invuln = 32u;
            b->egg_var = 2u;
            b->egg_timer = 24u;
            b->defeat_vy = -SN_Q(2);
            sn_player_add_score(p, 1000u);
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);

            b1_launch_defeat_debris(b, p, wx, wy);
            b->qx += SN_Q(sp08);
            b->qy = SN_Q(sp0C);
            b->timer16 = 0u;

            p->cam.min_x = p->cam.x;
            p->cam.max_x = (sn_s16)(p->cam.x + SN_VIRT_W);
            b->state = SN_BOSS_DEFEAT_BOUNCE;
            b1_step_defeat_bounce(b, p, w, act);
            return;
        } else if (coll == B1_HIT_PLAYER) {
            b->egg_var = 1u;
            b->egg_timer = 36u;
        }
    }

    if (sp0C == 0L) {
        if (wx < (sn_s16)(p->cam.min_x - 64)) {
            b->x_flip = 1u;
        } else if (wx > (sn_s16)(p->cam.max_x + 64)) {
            b->x_flip = 0u;
        }
    }

    b1_update_body_anim(b);

    if (b->invuln != 0u) {
        b->invuln--;
        if (b->invuln <= 16u && (b->invuln & 2u) == 0u) {
            vis = 0u;
        }
    }
    b->scr2_hide = vis ? 0u : 1u;

    sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP), wx, (sn_s16)(B1_TANK_OY - 14));
    if (vis) {
        b1_draw_tank_body(b, w, wx, wy);
    }
    b1_step_hammer_combat(b, p, w, wx, wy);
}

void sn_boss_z1_init(SnBossZ1 *b, const SnActDesc *act) {
    sn_u8 i;
    (void)act;
    b->state = SN_BOSS_IDLE;
    b->hp = SN_BOSS_Z1_MAX_HP;
    b->hits = 0u;
    b->invuln = 0u;
    b->x_flip = 0u;
    b->impact_latch = 0u;
    b->intro_done = 0u;
    b->tank_done = 0u;
    b->body_hb_ready = 0u;
    b->body_anim_tick = 0u;
    b->hb0_xflip = 0u;
    b->egg_var = 0u;
    b->egg_timer = 0u;
    b->scr2_hide = 0u;
    b->timer16 = 0u;
    b->angle = 0;
    b->ang_vel = -4;
    b->defeat_vy = 0;
    b->qx = 0L;
    b->qy = 0L;
    b->x = 0;
    b->y = 0;
    b->ham_x = 0;
    b->ham_y = 0;
    b->ham_rot = 0;
    b->ham_rot_spd = 42;
    for (i = 0u; i < SN_BOSS_Z1_ARM_SEGS; ++i) {
        b->arms[i].active = 0u;
    }
    b->hammer_deb.active = 0u;
}

void sn_boss_z1_step(SnBossZ1 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    if (!act || !act->has_boss || act->zone_id != SN_ZONE_NGHZ || b->state == SN_BOSS_DONE) {
        return;
    }

    if (b->state == SN_BOSS_IDLE) {
        if (!b->tank_done && p->cam.x >= B1_TANK_TRIG_X) {
            /* CreateEntity_EggHammerTank at (10968, 752) */
            b->state = SN_BOSS_WAIT121;
            b->hits = p->easy_mode ? 2u : 0u;
            b->hp = (sn_u8)(SN_BOSS_Z1_MAX_HP - b->hits);
            b->invuln = 0u;
            b->x_flip = 0u;
            b->impact_latch = 0u;
            b->body_hb_ready = 0u;
            b->body_anim_tick = 0u;
            b->hb0_xflip = 0u;
            b->egg_var = 0u;
            b->egg_timer = 0u;
            b->timer16 = 0u;
            b->angle = 0;
            b->ang_vel = -4;
            b->defeat_vy = 0;
            b->qx = 0L;
            b->qy = 0L;
            b->x = B1_TANK_OX;
            b->y = B1_TANK_OY;
            p->cam.shift_y = -56;
            p->cam.max_x = (sn_s16)(B1_TANK_OX - 64);
            p->cam.min_x = (sn_s16)(p->cam.max_x - 360);
            sn_bgm_play(SN_BGM_BOSS_1);
            /* Fall through to first Task_EggHammerTankMain tick on spawn frame */
        } else if (!b->intro_done && p->cam.x >= B1_INTRO_TRIG_X) {
            /* CreateEntity_EggHammerTank_Intro at (10544, 648) */
            sn_s16 temp_y = (sn_s16)(B1_INTRO_OY + (SN_VIRT_H - 48));
            b->state = SN_BOSS_INTRO_WAIT;
            b->hp = p->easy_mode ? 6u : SN_BOSS_Z1_MAX_HP;
            b->x_flip = 0u;
            b->timer16 = 0u;
            b->qx = 0L;
            b->qy = 0L;
            b->x = B1_INTRO_OX;
            b->y = B1_INTRO_OY;
            p->cam.min_x = (sn_s16)(B1_INTRO_OX - SN_VIRT_W);
            if (p->cam.min_x < 0) {
                p->cam.min_x = 0;
            }
            p->cam.max_x = (sn_s16)(B1_INTRO_OX + 64);
            sn_camera_pan_to(&p->cam, (sn_s16)(B1_INTRO_OY - 48), temp_y);
            if (temp_y > (sn_s16)(p->cam.y + SN_VIRT_H)) {
                p->cam.max_y = temp_y;
            }
            /* Fall through to first Task_EggHammerTank_Intro tick on spawn frame */
        } else {
            return;
        }
    }

    if (b->state == SN_BOSS_INTRO_WAIT) {
        sn_s16 rel_x;
        b->x = B1_INTRO_OX;
        b->y = B1_INTRO_OY;
        sn_entities_add_draw(w, b->x, (sn_s16)(b->y + 15), OBJ_SPR_EGGMOBILE, 0u);
        sn_entities_add_draw(w, b->x, (sn_s16)(b->y - 4), OBJ_SPR_BOSS_EGGMAN, 0u);

        if (p->cam.x < (sn_s16)(p->cam.max_x - SN_VIRT_W)) {
            p->cam.min_x = p->cam.x;
        } else {
            p->cam.min_x = (sn_s16)(p->cam.max_x - SN_VIRT_W);
        }

        rel_x = (sn_s16)(B1_INTRO_OX - p->cam.x);
        if (rel_x <= (sn_s16)(SN_VIRT_W - 64)) {
            p->qSpeedGround = 0;
            p->cutscene_lock = 1u;
            p->last_pad_held = 0u;
            b->state = SN_BOSS_INTRO_SHOCK;
            b->timer16 = 0u;
            sn_bgm_play(SN_BGM_BOSS_INTRO);
        }
        return;
    } else if (b->state == SN_BOSS_INTRO_SHOCK) {
        b->x = B1_INTRO_OX;
        b->y = B1_INTRO_OY;
        sn_entities_add_draw(w, b->x, (sn_s16)(b->y + 15), OBJ_SPR_EGGMOBILE, 0u);
        sn_entities_add_draw(w, b->x, (sn_s16)(b->y - 4), OBJ_SPR_EGGMAN_SHOCK, 0u);
        b->timer16++;
        if (b->timer16 >= 96u) {
            b->timer16 = 0u;
            b->state = SN_BOSS_INTRO_TURN;
        }
        return;
    } else if (b->state == SN_BOSS_INTRO_TURN) {
        b->x = B1_INTRO_OX;
        b->y = B1_INTRO_OY;
        sn_entities_add_draw(w, b->x, (sn_s16)(b->y + 15), OBJ_SPR_EGGMOBILE, 0u);
        sn_entities_add_draw(w, b->x, (sn_s16)(b->y - 4), OBJ_SPR_BOSS_EGGMAN, 0u);
        b->timer16++;
        if (b->timer16 >= 11u) {
            b->timer16 = 0u;
            b->x_flip = 1u;
            b->state = SN_BOSS_INTRO_FLEE;
            sn_camera_pan_to(&p->cam, (sn_s16)(B1_INTRO_OY - 48), (sn_s16)(B1_INTRO_OY + (SN_VIRT_H - 48)));
        }
        return;
    } else if (b->state == SN_BOSS_INTRO_FLEE) {
        sn_s16 sx;
        b->qx += SN_Q(2L);
        b->x = (sn_s16)(B1_INTRO_OX + (sn_s16)(b->qx >> 8));
        b->y = B1_INTRO_OY;
        sx = (sn_s16)(b->x - p->cam.x);
        if (sx > (sn_s16)(SN_VIRT_W + 64)) {
            p->cutscene_lock = 0u;
            if (act->coll_map) {
                p->cam.max_x = (sn_s16)act->coll_map->px_width;
            }
            b->intro_done = 1u;
            b->state = SN_BOSS_IDLE;
            return;
        }
        sn_entities_add_draw(w, b->x, (sn_s16)(b->y + 15), OBJ_SPR_EGGMOBILE, 1u);
        sn_entities_add_draw(w, b->x, (sn_s16)(b->y - 4), OBJ_SPR_BOSS_EGGMAN, 1u);
        return;
    } else if (b->state == SN_BOSS_WAIT121) {
        b->x = (sn_s16)(B1_TANK_OX + (sn_s16)(b->qx >> 8));
        b->y = (sn_s16)(B1_TANK_OY + (sn_s16)(b->qy >> 8));
        if (b->timer16++ > 120u) {
            b->state = SN_BOSS_PHASE1;
            b1_step_phase1(b, p, w);
        }
        return;
    } else if (b->state == SN_BOSS_PHASE1) {
        b1_step_phase1(b, p, w);
        return;
    } else if (b->state == SN_BOSS_PHASE2) {
        b1_step_phase2(b, p, w, act);
        return;
    } else if (b->state == SN_BOSS_DEFEAT_BOUNCE) {
        b1_step_defeat_bounce(b, p, w, act);
        return;
    } else if (b->state == SN_BOSS_DEFEAT_EXPLODE) {
        sn_s16 wx = (sn_s16)(B1_TANK_OX + (sn_s16)(b->qx >> 8));
        sn_s16 wy = (sn_s16)(B1_TANK_OY + (sn_s16)(b->qy >> 8));
        b->x = wx;
        b->y = wy;
        if (b->timer16++ > 240u) {
            sn_entities_spawn_post_eggmobile(w, wx, (sn_s16)(wy - 32));
            sn_entities_spawn_boss_capsule(w, wx, wy);
            /* SA1 priority 0x2000 child tasks run 1 tick on the spawn frame (step_post_boss already ran) */
            w->pb_egg_timer++;
            w->pb_cap_qvy = (sn_s16)(w->pb_cap_qvy - 0x10);
            w->pb_cap_oy = (sn_s16)(w->pb_cap_oy + (w->pb_cap_qvy >> 8));
            sn_bgm_play(act->bgm_id);
            b->tank_done = 1u;
            b->state = SN_BOSS_DONE;
            return;
        }
        if ((b->timer16 & 7u) == 0u) {
            sn_u32 r = sn_player_pseudo_random(p);
            sn_s16 ex = (sn_s16)(wx + (sn_s16)(r & 0x3Fu) - 32);
            sn_s16 ey = (sn_s16)(wy - (sn_s16)(((r >> 16) & 0x3Fu) + 32u));
            sn_entities_spawn_boss_explosion(w, p, ex, ey);
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
        }
        b1_update_body_anim(b);
        b->scr2_hide = 0u;
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP), wx, (sn_s16)(B1_TANK_OY - 14));
        b1_draw_tank_body(b, w, wx, wy);
        b1_step_defeat_debris(b, p, w, act);
        return;
    }
}

void sn_boss_z1_get_scr2_view(const SnBossZ1 *b, SnBossScr2View *out) {
    sn_s16 body_y;
    if (!out) {
        return;
    }
    if (!b || (b->state != SN_BOSS_PHASE1 && b->state != SN_BOSS_PHASE2 &&
               b->state != SN_BOSS_DEFEAT_BOUNCE && b->state != SN_BOSS_DEFEAT_EXPLODE)) {
        out->wx = 0;
        out->wy = 0;
        out->boss_id = (sn_u8)SN_BOSS_SCR2_NONE;
        out->frame = 0u;
        out->hflip = 0u;
        out->vflip = 0u;
        out->visible = 0u;
        out->active = 0u;
        return;
    }
    body_y = b->y;
    if (b->state >= SN_BOSS_DEFEAT_BOUNCE && body_y > B1_TANK_OY) {
        body_y = B1_TANK_OY;
    }
    out->wx = b->x;
    out->wy = body_y;
    out->boss_id = (sn_u8)SN_BOSS_SCR2_Z1;
    out->frame = 0u;
    out->hflip = b->x_flip ? 1u : 0u;
    out->vflip = 0u;
    out->visible = b->scr2_hide ? 0u : 1u;
    out->active = 1u;
}
