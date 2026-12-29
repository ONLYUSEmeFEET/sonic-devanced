#include "sn_boss_z2.h"
#include "sn_terrain.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 2 Boss: Egg Press (SBZ Act 2).
 * Implements SA1 boss_2_egg_press.c (0 NONMATCH files):
 *   - MapEntity origin (9008, 1440), trigger cam.x >= 8640
 *   - Bosses_SetCamBounds(1296, 1456, 8708, 9008) (300 px scrolling arena)
 *   - 121f wait -> drop (-60, -144) + 15f land -> stand+laugh -> coil -> hop/high-jump
 *   - Coll_Player_Bosses_2_6 airborne-only damage + dynamic anim_0620 hitboxes
 *   - Defeat pod detach (-Q(48)), bounce (-0.75 * vy), 240f explode -> Eggmobile + Capsule
 * OAM budget: Eggman only (6-8 cells <= 36; 1:1 48x72 chassis on SCR2 = 0 OAM).
 */

#define B2_ORIGIN_X      9008
#define B2_ORIGIN_Y      1440
#define B2_TRIG_CAM_X    8640   /* 9008 - (240 + 128) */

#define B2_HIT_NONE      0u
#define B2_HIT_ENEMY     1u
#define B2_HIT_PLAYER    2u

/* SA1 gUnknown_084ACDAC[9] speed tiers (10,10,10,10,12,12,14,16,16) precomputed:
 *   qvy   = (sc * -0x0480) / 10
 *   qgrav = (sc * (sc * 0x20)) / 100
 *   rest  = 300 / sc */
static const sn_u8  k_b2_sc[9]          = { 10u, 10u, 10u, 10u, 12u, 12u, 14u, 16u, 16u };
static const sn_s16 k_b2_hop_vy[9]      = { -1152, -1152, -1152, -1152, -1382, -1382, -1612, -1843, -1843 };
static const sn_s16 k_b2_hop_grav[9]    = { 32, 32, 32, 32, 46, 46, 62, 81, 81 };
static const sn_u8  k_b2_rest_frames[9] = { 30u, 30u, 30u, 30u, 25u, 25u, 21u, 18u, 18u };

/* Module-scope terrain context avoids &local stack pointers on NgpCraft */
static SnTerrainCtx s_b2_tctx;

static sn_u8 b2_rect_overlap(sn_s16 x0, sn_s16 y0, sn_s8 l0, sn_s8 t0, sn_s8 r0, sn_s8 b0,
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

/* Signed truncating division num / den without 32-bit C9H_divls */
static sn_s32 b2_div_s32_u16(sn_s32 num, sn_u16 den) {
    sn_u8  neg = 0u;
    sn_u32 n;
    sn_u32 q = 0uL;
    sn_u32 d;
    sn_u32 bit = 1uL;

    if (num < 0L) {
        neg = 1u;
        n = (sn_u32)(0L - num);
    } else {
        n = (sn_u32)num;
    }
    d = (sn_u32)den;
    while ((d << 1) <= n && (d & 0x40000000uL) == 0uL) {
        d <<= 1;
        bit <<= 1;
    }
    while (bit != 0uL) {
        if (n >= d) {
            n -= d;
            q |= bit;
        }
        d >>= 1;
        bit >>= 1;
    }
    return neg ? (sn_s32)(0L - (sn_s32)q) : (sn_s32)q;
}

static sn_s32 b2_scale_vx(sn_s32 qvx, sn_u8 sc) {
    sn_s32 num;
    if (sc == 10u) {
        return qvx;
    }
    if (sc == 12u) {
        num = (qvx << 3) + (qvx << 2);
    } else if (sc == 14u) {
        num = (qvx << 4) - (qvx << 1);
    } else {
        num = (qvx << 4);
    }
    return b2_div_s32_u16(num, 10u);
}

static void b2_sync_world_q(SnBossZ2 *b) {
    b->qx = SN_Q((sn_s32)B2_ORIGIN_X) + b->qdx;
    b->qy = SN_Q((sn_s32)B2_ORIGIN_Y) + b->qdy;
}

static void b2_set_hb_pose(SnBossZ2 *b, sn_s8 h0t, sn_s8 h0b, sn_s8 h1t, sn_s8 h1b) {
    b->hb_valid = 1u;
    if (b->x_flip) {
        b->hb0_l = -20;
        b->hb0_r = 19;
    } else {
        b->hb0_l = -19;
        b->hb0_r = 20;
    }
    b->hb0_t = h0t;
    b->hb0_b = h0b;
    b->hb1_l = -16;
    b->hb1_t = h1t;
    b->hb1_r = 16;
    b->hb1_b = h1b;
}

/* Mirrors SA1 UpdateSpriteAnimation(s) on anim_0620 variants 0, 1, 2 */
static void b2_update_body_anim(SnBossZ2 *b) {
    if (b->body_prev_var != b->body_var) {
        b->body_prev_var = b->body_var;
        b->body_tick = 0u;
        b->body_anim_over = 0u;
    }
    if (b->body_anim_over) {
        return;
    }

    if (b->body_var == 0u) {
        if ((b->body_tick & 3u) == 0u) {
            b2_set_hb_pose(b, -65, -30, -30, 2);
        }
        b->body_tick++;
        if (b->body_tick >= 16u) {
            b->body_tick = 0u;
        }
    } else if (b->body_var == 1u) {
        /* 5 frames x 3 ticks = 15 ticks, END() on call 16 (tick == 15) */
        if (b->body_tick == 0u) {
            b2_set_hb_pose(b, -68, -33, -35, 2);
        } else if (b->body_tick == 3u) {
            b2_set_hb_pose(b, -54, -19, -19, 3);
        } else if (b->body_tick == 6u) {
            b2_set_hb_pose(b, -44, -9, -9, 3);
        } else if (b->body_tick == 9u) {
            b2_set_hb_pose(b, -54, -19, -18, 2);
        } else if (b->body_tick == 12u) {
            b2_set_hb_pose(b, -68, -33, -35, 2);
        } else if (b->body_tick >= 15u) {
            b->body_anim_over = 1u;
            return;
        }
        b->body_tick++;
    } else if (b->body_var == 2u) {
        /* 9 frames (3,3,6,6,5,5,4,4,3 = 39 ticks), END() on call 40 (tick == 39) */
        if (b->body_tick == 0u || b->body_tick == 36u) {
            b2_set_hb_pose(b, -68, -33, -35, 2);
        } else if (b->body_tick == 3u || b->body_tick == 12u || b->body_tick == 23u || b->body_tick == 32u) {
            b2_set_hb_pose(b, -54, -19, -19, 3);
        } else if (b->body_tick == 6u || b->body_tick == 18u || b->body_tick == 28u) {
            b2_set_hb_pose(b, -44, -9, -9, 3);
        } else if (b->body_tick >= 39u) {
            b->body_anim_over = 1u;
            return;
        }
        b->body_tick++;
    }
}

/* Mirrors SA1 UpdateSpriteAnimation(s2) on anim_0618 variants 0 (1f), 1 (36f), 2 (24f) */
static void b2_update_egg_anim(SnBossZ2 *b) {
    sn_u8 limit;
    if (b->egg_prev_var != b->egg_var) {
        b->egg_prev_var = b->egg_var;
        b->egg_tick = 0u;
        b->egg_anim_over = 0u;
    }
    if (b->egg_anim_over) {
        return;
    }
    if (b->egg_var == 1u) {
        limit = 36u;
    } else if (b->egg_var == 2u) {
        limit = 24u;
    } else {
        limit = 1u;
    }
    if (b->egg_tick >= limit) {
        b->egg_anim_over = 1u;
        return;
    }
    b->egg_tick++;
}

static void b2_reset_egg_if_over(SnBossZ2 *b) {
    if (b->egg_var != 0u && b->egg_anim_over) {
        b->egg_var = 0u;
        b->egg_prev_var = 0xFFu;
    }
}

static sn_u8 b2_coll_player_boss2(const SnBossZ2 *b, SnPlayerState *p, SnEntityWorld *w,
                                  sn_s16 wx, sn_s16 wy) {
    sn_s16 px;
    sn_s16 py;
    sn_s8  p0_l;
    sn_s8  p0_t;
    sn_s8  p0_r;
    sn_s8  p0_b;

    if (!b->hb_valid || p->dead_timer > 0u) {
        return B2_HIT_NONE;
    }

    px = (sn_s16)(p->qWorldX >> 8);
    /* Lossless AABB early-out: max player hb1 [-48..48,-42..33], boss hb0/hb1 [-20..20,-68..3] */
    if ((sn_s16)(px + 48) < (sn_s16)(wx - 20) || (sn_s16)(px - 48) > (sn_s16)(wx + 20)) {
        return B2_HIT_NONE;
    }
    py = (sn_s16)(p->qWorldY >> 8);
    if ((sn_s16)(py + 33) < (sn_s16)(wy - 68) || (sn_s16)(py - 42) > (sn_s16)(wy + 3)) {
        return B2_HIT_NONE;
    }

    /* SA1 Coll_Player_Bosses_2_6: REQUIRES in_air AND hitboxes[1] active to hit Boss 2 */
    if (p->in_air && sn_player_hb1_active(p)) {
        sn_s8 p1_l = sn_player_hb1_l(p);
        sn_s8 p1_t = sn_player_hb1_t(p);
        sn_s8 p1_r = sn_player_hb1_r(p);
        sn_s8 p1_b = sn_player_hb1_b(p);
        if (b2_rect_overlap(wx, wy, b->hb0_l, b->hb0_t, b->hb0_r, b->hb0_b,
                            px, py, p1_l, p1_t, p1_r, p1_b)) {
            if (p->active_char == SN_CHAR_ID_AMY) {
                p->qSpeedAirX = (sn_s16)(p->qSpeedAirX >> 1);
            } else {
                p->qSpeedAirX = (sn_s16)(-p->qSpeedAirX);
            }
            p->qSpeedAirY = (sn_s16)(-p->qSpeedAirY);
            return B2_HIT_ENEMY;
        }
    }

    p0_l = sn_player_hb0_l(p);
    p0_t = sn_player_hb0_t(p);
    p0_r = sn_player_hb0_r(p);
    p0_b = sn_player_hb0_b(p);

    if (b2_rect_overlap(wx, wy, b->hb0_l, b->hb0_t, b->hb0_r, b->hb0_b,
                        px, py, p0_l, p0_t, p0_r, p0_b)) {
        sn_entities_hurt_player(w, p, wx);
        return B2_HIT_PLAYER;
    }
    if (b2_rect_overlap(wx, wy, b->hb1_l, b->hb1_t, b->hb1_r, b->hb1_b,
                        px, py, p0_l, p0_t, p0_r, p0_b)) {
        sn_entities_hurt_player(w, p, wx);
        return B2_HIT_PLAYER;
    }

    return B2_HIT_NONE;
}

static void b2_check_coll(SnBossZ2 *b, SnPlayerState *p, SnEntityWorld *w, sn_s16 wx, sn_s16 wy) {
    if (b->invuln == 0u) {
        sn_u8 coll = b2_coll_player_boss2(b, p, w, wx, wy);
        if (coll == B2_HIT_ENEMY) {
            b->hits++;
            b->hp = (b->hits < SN_BOSS_Z2_MAX_HP) ? (sn_u8)(SN_BOSS_Z2_MAX_HP - b->hits) : 0u;
            b->invuln = 32u;
            if (b->hits == 4u) {
                b->high_cnt = 1u;
            }
            b->egg_var = 2u;
            b->egg_anim_over = 0u;
            b->egg_prev_var = 0xFFu;
            sn_sfx_play(SN_SFX_BOSS_HIT);
        } else if (coll == B2_HIT_PLAYER) {
            b->egg_var = 1u;
            b->egg_anim_over = 0u;
            b->egg_prev_var = 0xFFu;
        }
    }
}

static void b2_draw(SnBossZ2 *b, SnEntityWorld *w, sn_s16 wx, sn_s16 wy, sn_u8 no_spring, sn_u8 flash_hide) {
    sn_u8  hflip = b->x_flip ? 1u : 0u;
    sn_u8  frame = 0u;
    sn_u16 egg_spr = OBJ_SPR_BOSS2_EGGMAN;
    sn_s16 scr2_y = wy;
    sn_s16 egg_dy = -55;

    /* Map SA1 anim_0620/0621 poses to 1:1 48x72 SCR2 frames (0=stand, 1=coil, 2=jump, 3=nospr, 4=mid_coil)
     * and align bottom-anchored Eggman flush on the exact retail cockpit rim. */
    if (no_spring != 0u) {
        frame = 3u;
        scr2_y = (sn_s16)(wy + 14); /* tile-aligned nospr dy_shift=-14 -> lands at wy+[-21..+15] */
        egg_dy = -9;
    } else if (b->state == SN_B2_HOP || b->state == SN_B2_HIGH_JUMP ||
               (b->state == SN_B2_INTRO_DROP && b->qdy != 0L)) {
        frame = 2u;
        egg_dy = -58;
    } else if (b->body_var != 0u &&
               (b->state == SN_B2_COIL || b->state == SN_B2_LAND ||
                b->state == SN_B2_HIGH_LAND || b->state == SN_B2_INTRO_DROP)) {
        if (b->hb0_t == -44) {
            frame = 1u;
            egg_dy = -35;
        } else if (b->hb0_t == -54) {
            frame = 4u;
            egg_dy = -42;
        } else {
            frame = 2u;
            egg_dy = -58;
        }
    }

    if (b->egg_var == 2u) {
        egg_spr = OBJ_SPR_BOSS2_EGG_HURT;
    } else if (b->egg_var == 1u) {
        egg_spr = OBJ_SPR_BOSS2_EGG_LAUGH;
    }

    b->scr2_wx = wx;
    b->scr2_wy = scr2_y;
    b->scr2_frame = frame;
    b->scr2_hflip = hflip;
    b->scr2_active = 1u;

    if (wy >= 1264) {
        sn_s16 egg_y = (sn_s16)(wy + egg_dy);
        b->scr2_visible = flash_hide ? 0u : 1u;
        /* Pass constant hflip (1u/0u) so NgpCraft never emits extz WA clobbering egg_spr in WA. */
        if (hflip != 0u) {
            sn_entities_add_draw(w, (sn_s16)(wx + 2), egg_y, egg_spr, 1u);
        } else {
            sn_entities_add_draw(w, (sn_s16)(wx - 2), egg_y, egg_spr, 0u);
        }
    } else {
        b->scr2_visible = 0u;
    }
}

static void b2_step_invuln_and_draw(SnBossZ2 *b, SnEntityWorld *w, sn_s16 wx, sn_s16 wy) {
    sn_u8 flash_hide = 0u;
    if (b->invuln != 0u) {
        b->invuln--;
    }
    if (b->invuln > 16u && (b->invuln & 2u) == 0u) {
        flash_hide = 1u;
    }
    b2_draw(b, w, wx, wy, 0u, flash_hide);
}

void sn_boss_z2_get_scr2_view(const SnBossZ2 *b, SnBossScr2View *out) {
    if (!b || !out) {
        return;
    }
    if (b->scr2_active == 0u) {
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
    out->wx = b->scr2_wx;
    out->wy = b->scr2_wy;
    out->boss_id = (sn_u8)SN_BOSS_SCR2_Z2;
    out->frame = b->scr2_frame;
    out->hflip = b->scr2_hflip;
    out->vflip = 0u;
    out->visible = b->scr2_visible;
    out->active = 1u;
}

static void b2_step_defeat_bounce(SnBossZ2 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 wx;
    sn_s16 wy;

    b->defeat_vy = (sn_s16)(b->defeat_vy + 0x28);
    b->qdy += (sn_s32)b->defeat_vy;

    wx = (sn_s16)(B2_ORIGIN_X + (sn_s16)(b->qdx >> 8));
    wy = (sn_s16)(B2_ORIGIN_Y + (sn_s16)(b->qdy >> 8));

    if (act->coll_map) {
        sn_s32 res;
        s_b2_tctx.map = act->coll_map;
        sn_div12_caches_clear(&s_b2_tctx);
        res = sn_coll_probe_1tile(&s_b2_tctx, (sn_s32)(wy + 16), (sn_s32)wx, 1u, 8, SN_PROBE_HEIGHT_Y);
        if (res < 0L) {
            b->qdy += SN_Q(res);
            b->defeat_vy = (sn_s16)((b->defeat_vy >> 2) - b->defeat_vy);
            if (b->defeat_vy > -SN_Q(1)) {
                b->defeat_vy = 0;
                b->state = SN_B2_DEFEAT_EXPLODE;
            }
        }
    }

    b2_sync_world_q(b);

    b->timer16++;
    if ((b->timer16 & 7u) == 0u) {
        sn_u32 r = sn_player_pseudo_random(p);
        sn_s16 ex = (sn_s16)(wx + (sn_s16)(r & 0x3Fu) - 32);
        sn_s16 ey = (sn_s16)(wy - (sn_s16)((r >> 16) & 0x3Fu));
        sn_entities_spawn_boss_explosion(w, p, ex, ey);
        sn_sfx_play(SN_SFX_BOSS_EXPLODE);
    }

    b2_update_egg_anim(b);
    b2_draw(b, w, wx, wy, 1u, 0u);
}

static void b2_enter_defeat(SnBossZ2 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    b->qdy -= SN_Q(48L);
    b->egg_var = 2u;
    b->egg_prev_var = 0xFFu;
    b->defeat_vy = -SN_Q(2);
    b->timer16 = 0u;
    sn_sfx_play(SN_SFX_BOSS_EXPLODE);

    p->cam.min_x = p->cam.x;
    p->cam.max_x = (sn_s16)(p->cam.x + SN_VIRT_W);
    sn_player_add_score(p, 1000u);

    b->state = SN_B2_DEFEAT_BOUNCE;
    b2_step_defeat_bounce(b, p, w, act);
}

static void b2_step_intro_drop(SnBossZ2 *b, SnEntityWorld *w) {
    sn_s16 wx;
    sn_s16 wy;

    if (b->qdy != 0L) {
        b->qvy += 0x20L;
        b->qdy += b->qvy;
        if (b->qdy >= 0L) {
            b->qdy = 0L;
            b->body_var = 1u;
            b->body_prev_var = 0xFFu;
            b2_update_body_anim(b);
            b2_update_egg_anim(b);
            sn_sfx_play(SN_SFX_BOSS_SLAM);
        }
        b2_sync_world_q(b);
        wx = (sn_s16)(b->qx >> 8);
        wy = (sn_s16)(b->qy >> 8);
        b2_draw(b, w, wx, wy, 0u, 0u);
    } else {
        b2_update_body_anim(b);
        b2_update_egg_anim(b);
        b2_sync_world_q(b);
        wx = (sn_s16)(b->qx >> 8);
        wy = (sn_s16)(b->qy >> 8);
        b2_draw(b, w, wx, wy, 0u, 0u);
        if (b->body_anim_over) {
            b->state = SN_B2_INTRO_LAUGH;
            b->body_var = 0u;
            b->body_prev_var = 0xFFu;
            b->timer16 = 120u;
        }
    }
}

void sn_boss_z2_init(SnBossZ2 *b, const SnActDesc *act) {
    (void)act;
    b->state = SN_B2_IDLE;
    b->hp = SN_BOSS_Z2_MAX_HP;
    b->hits = 0u;
    b->invuln = 0u;
    b->x_flip = 0u;
    b->high_cnt = 0u;
    b->done = 0u;
    b->body_var = 1u;
    b->body_prev_var = 0xFFu;
    b->body_tick = 0u;
    b->body_anim_over = 0u;
    b->egg_var = 0u;
    b->egg_prev_var = 0xFFu;
    b->egg_tick = 0u;
    b->egg_anim_over = 0u;
    b->hb_valid = 0u;
    b->hb0_l = 0;
    b->hb0_t = 0;
    b->hb0_r = 0;
    b->hb0_b = 0;
    b->hb1_l = 0;
    b->hb1_t = 0;
    b->hb1_r = 0;
    b->hb1_b = 0;
    b->timer16 = 0u;
    b->defeat_vy = 0;
    b->qdx = 0L;
    b->qdy = 0L;
    b->qx = 0L;
    b->qy = 0L;
    b->qvx = 0L;
    b->qvy = 0L;
    b->qgrav = 0x20L;
    b->scr2_wx = 0;
    b->scr2_wy = 0;
    b->scr2_frame = 0u;
    b->scr2_hflip = 0u;
    b->scr2_visible = 0u;
    b->scr2_active = 0u;
}

void sn_boss_z2_step(SnBossZ2 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 wx;
    sn_s16 wy;
    sn_u8  cur_state;

    if (!act || !act->has_boss || act->zone_id != SN_ZONE_SBZ || b->state == SN_B2_DONE) {
        if (b && b->state == SN_B2_DONE) {
            b->scr2_active = 0u;
            b->scr2_visible = 0u;
        }
        return;
    }

    if (b->state == SN_B2_IDLE) {
        if (!b->done && p->cam.x >= B2_TRIG_CAM_X) {
            /* CreateEntity_EggPress at (9008, 1440) */
            b->state = SN_B2_WAIT121;
            b->hits = p->easy_mode ? 2u : 0u;
            b->hp = (sn_u8)(SN_BOSS_Z2_MAX_HP - b->hits);
            b->invuln = 0u;
            b->x_flip = 0u;
            b->high_cnt = 0u;
            b->body_var = 1u;
            b->body_prev_var = 0xFFu;
            b->body_tick = 0u;
            b->body_anim_over = 0u;
            b->egg_var = 0u;
            b->egg_prev_var = 0xFFu;
            b->egg_tick = 0u;
            b->egg_anim_over = 0u;
            b->hb_valid = 0u;
            b->timer16 = 0u;
            b->defeat_vy = 0;
            b->qdx = 0L;
            b->qdy = 0L;
            b2_sync_world_q(b);
            b->qvx = 0L;
            b->qvy = 0L;
            b->qgrav = 0x20L;
            sn_camera_set_boss_bounds(&p->cam, 1296, 1456, 8708, 9008);
            sn_bgm_play(SN_BGM_BOSS_1);
            /* Fall through to first Task_EggPressMain tick on spawn frame */
        } else {
            return;
        }
    }

    if (act->coll_map) {
        sn_camera_set_boss_view(
            (sn_u8)(SN_BV_FOCUS_X | SN_BV_FOCUS_Y | SN_BV_CLAMP_MAX_X),
            (sn_s16)(b->qx >> 8),
            (sn_s16)((b->qy >> 8) + 28)
        );
    }

    cur_state = b->state;

    if (cur_state == SN_B2_WAIT121) {
        b2_sync_world_q(b);
        if (b->timer16++ > 120u) {
            b->qdx = -SN_Q(60L);
            b->qdy = -SN_Q(144L);
            b->qvy = 0L;
            b2_sync_world_q(b);
            b2_update_body_anim(b);
            b2_update_egg_anim(b);
            b->state = SN_B2_INTRO_DROP;
            b2_step_intro_drop(b, w);
        }
        return;
    } else if (cur_state == SN_B2_INTRO_DROP) {
        b2_step_intro_drop(b, w);
        return;
    } else if (cur_state == SN_B2_INTRO_LAUGH) {
        if (b->egg_var == 0u) {
            b->timer16--;
            if (b->timer16 == 60u) {
                b->egg_var = 1u;
                b->egg_prev_var = 0xFFu;
            }
            if (b->timer16 == 0u) {
                b->state = SN_B2_COIL;
                b->qvy = 0L;
                b->body_var = 1u;
                b->body_prev_var = 0xFFu;
                b->egg_var = 0u;
                b->egg_prev_var = 0xFFu;
            }
        } else if (b->egg_anim_over) {
            b->egg_var = 0u;
            b->egg_prev_var = 0xFFu;
        }
        b2_update_body_anim(b);
        b2_update_egg_anim(b);
        b2_sync_world_q(b);
        wx = (sn_s16)(b->qx >> 8);
        wy = (sn_s16)(b->qy >> 8);
        b2_draw(b, w, wx, wy, 0u, 0u);
        return;
    } else if (cur_state == SN_B2_COIL) {
        b2_sync_world_q(b);
        wx = (sn_s16)(b->qx >> 8);
        wy = (sn_s16)(b->qy >> 8);
        b2_check_coll(b, p, w, wx, wy);
        if (b->hits > 7u) {
            b2_enter_defeat(b, p, w, act);
            return;
        }
        b2_reset_egg_if_over(b);
        b2_update_body_anim(b);
        b2_update_egg_anim(b);
        b2_step_invuln_and_draw(b, w, wx, wy);

        if (b->body_anim_over) {
            if ((b->high_cnt & 3u) == 1u) {
                b->qvx = 0L;
                b->qvy = -SN_Q(10L);
                b->state = SN_B2_HIGH_JUMP;
                sn_sfx_play(SN_SFX_SPRING);
            } else {
                sn_u8 hidx = (b->hits <= 8u) ? b->hits : 8u;
                sn_s32 raw_vx = b2_div_s32_u16(p->qWorldX - SN_Q((sn_s32)wx), 72u);
                b->qvx = b2_scale_vx(raw_vx, k_b2_sc[hidx]);
                b->qvy = (sn_s32)k_b2_hop_vy[hidx];
                b->qgrav = (sn_s32)k_b2_hop_grav[hidx];
                b->x_flip = (b->qvx < 0L) ? 0u : 1u;
                b->state = SN_B2_HOP;
                sn_sfx_play(SN_SFX_SPRING);
            }
            if (b->high_cnt != 0u) {
                b->high_cnt++;
            }
        }
        return;
    } else if (cur_state == SN_B2_HOP) {
        b->qvy += b->qgrav;
        b->qdx += b->qvx;
        b->qdy += b->qvy;
        if (b->qdy >= 0L) {
            b->qdy = 0L;
            b->qvx = 0L;
            b->qvy = 0L;
            b->body_var = 1u;
            b->body_prev_var = 0xFFu;
            b2_update_body_anim(b);
            b2_update_egg_anim(b);
            b->state = SN_B2_LAND;
            sn_sfx_play(SN_SFX_BOSS_SLAM);
        }
        b2_sync_world_q(b);
        wx = (sn_s16)(b->qx >> 8);
        wy = (sn_s16)(b->qy >> 8);
        b2_check_coll(b, p, w, wx, wy);
        if (b->hits > 7u) {
            b2_enter_defeat(b, p, w, act);
            return;
        }
        b2_reset_egg_if_over(b);
        b2_step_invuln_and_draw(b, w, wx, wy);
        return;
    } else if (cur_state == SN_B2_LAND) {
        b2_sync_world_q(b);
        wx = (sn_s16)(b->qx >> 8);
        wy = (sn_s16)(b->qy >> 8);
        b2_check_coll(b, p, w, wx, wy);
        if (b->hits > 7u) {
            b2_enter_defeat(b, p, w, act);
            return;
        }
        b2_reset_egg_if_over(b);
        b2_update_body_anim(b);
        b2_update_egg_anim(b);
        b2_step_invuln_and_draw(b, w, wx, wy);

        if (b->body_anim_over) {
            sn_u8 hidx = (b->hits <= 8u) ? b->hits : 8u;
            b->body_var = 0u;
            b->body_prev_var = 0xFFu;
            b->timer16 = (sn_u16)k_b2_rest_frames[hidx];
            b->state = SN_B2_REST;
        }
        return;
    } else if (cur_state == SN_B2_REST) {
        b2_sync_world_q(b);
        wx = (sn_s16)(b->qx >> 8);
        wy = (sn_s16)(b->qy >> 8);
        b2_check_coll(b, p, w, wx, wy);
        if (b->hits > 7u) {
            b2_enter_defeat(b, p, w, act);
            return;
        }
        b2_reset_egg_if_over(b);
        b2_update_body_anim(b);
        b2_update_egg_anim(b);
        b2_step_invuln_and_draw(b, w, wx, wy);

        b->timer16--;
        if (b->timer16 == 0u) {
            b->body_var = 1u;
            b->body_prev_var = 0xFFu;
            b->state = SN_B2_COIL;
        }
        return;
    } else if (cur_state == SN_B2_HIGH_JUMP) {
        b->qvy += 0x20L;
        b->qdy += b->qvy;
        if (b->qdy < -SN_Q(200L)) {
            b->qdx = p->qWorldX - SN_Q((sn_s32)B2_ORIGIN_X);
        }
        if (b->qdy >= 0L) {
            b->qdy = 0L;
            b->qvy = 0L;
            b->timer16 = 60u;
            b->body_var = 2u;
            b->body_prev_var = 0xFFu;
            b->state = SN_B2_HIGH_LAND;
            sn_sfx_play(SN_SFX_BOSS_SLAM);
            sn_player_start_shake(p, 0x0800, 0x0040, 0x0100, -1, SN_SHAKE_VERT);
            if (!p->in_air && p->dead_timer == 0u) {
                sn_entities_hurt_player(w, p, (sn_s16)(B2_ORIGIN_X + (sn_s16)(b->qdx >> 8)));
                b->egg_var = 1u;
                b->egg_anim_over = 0u;
                b->egg_prev_var = 0xFFu;
            }
        }
        b2_sync_world_q(b);
        wx = (sn_s16)(b->qx >> 8);
        wy = (sn_s16)(b->qy >> 8);
        b2_check_coll(b, p, w, wx, wy);
        if (b->hits > 7u) {
            b2_enter_defeat(b, p, w, act);
            return;
        }
        b2_reset_egg_if_over(b);
        b2_step_invuln_and_draw(b, w, wx, wy);
        return;
    } else if (cur_state == SN_B2_HIGH_LAND) {
        b2_sync_world_q(b);
        wx = (sn_s16)(b->qx >> 8);
        wy = (sn_s16)(b->qy >> 8);
        b2_check_coll(b, p, w, wx, wy);
        if (b->hits > 7u) {
            b2_enter_defeat(b, p, w, act);
            return;
        }
        b2_reset_egg_if_over(b);
        b2_update_body_anim(b);
        b2_update_egg_anim(b);
        b2_step_invuln_and_draw(b, w, wx, wy);

        if (b->body_var == 2u) {
            if (b->body_anim_over) {
                b->body_var = 0u;
                b->body_prev_var = 0xFFu;
            }
            return;
        }
        b->timer16--;
        if (b->timer16 == 0u) {
            b->body_var = 1u;
            b->body_prev_var = 0xFFu;
            b->state = SN_B2_COIL;
        }
        return;
    } else if (cur_state == SN_B2_DEFEAT_BOUNCE) {
        b2_step_defeat_bounce(b, p, w, act);
        return;
    } else if (cur_state == SN_B2_DEFEAT_EXPLODE) {
        b2_sync_world_q(b);
        wx = (sn_s16)(b->qx >> 8);
        wy = (sn_s16)(b->qy >> 8);
        if (b->timer16++ > 240u) {
            sn_entities_spawn_post_eggmobile(w, wx, (sn_s16)(wy - 4));
            sn_entities_spawn_boss_capsule(w, wx, wy);
            /* SA1 priority 0x2000 child tasks run 1 tick on the spawn frame (step_post_boss already ran) */
            w->pb_egg_timer++;
            w->pb_cap_qvy = (sn_s16)(w->pb_cap_qvy - 0x10);
            w->pb_cap_oy = (sn_s16)(w->pb_cap_oy + (w->pb_cap_qvy >> 8));
            sn_bgm_play(act->bgm_id);
            b->done = 1u;
            b->scr2_active = 0u;
            b->scr2_visible = 0u;
            b->state = SN_B2_DONE;
            return;
        }
        if ((b->timer16 & 7u) == 0u) {
            sn_u32 r = sn_player_pseudo_random(p);
            sn_s16 ex = (sn_s16)(wx + (sn_s16)(r & 0x3Fu) - 32);
            sn_s16 ey = (sn_s16)(wy - (sn_s16)((r >> 16) & 0x3Fu));
            sn_entities_spawn_boss_explosion(w, p, ex, ey);
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
        }
        b2_update_egg_anim(b);
        b2_draw(b, w, wx, wy, 1u, 0u);
        return;
    }
}
