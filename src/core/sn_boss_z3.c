#include "sn_boss_z3.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 3 Boss: Egg Ball (Casino Paradise Zone Act 2).
 * Origin (7664, 2256), camera bounds (2072..2272, 7384..7664).
 * Reference: sa2-main/src/game/sa1/stage/enemies/boss_3_egg_ball.c.
 */

#define B3_OX         7664
#define B3_OY         2256
#define B3_TRIGGER_X  7296  /* 7664 - (240 + 128) */

/* Precomputed (0x01E9 * scale) / 10 and (0x0160 * scale) / 10 for scale = 10, 12, 14, 16 */
static const sn_s16 k_b3_hspd[4] = { 489, 586, 684, 782 };
static const sn_s16 k_b3_vspd[4] = { 352, 422, 492, 563 };

/* Pipe offsets relative to (7664, 2256) from gUnknown_084ACDD2 */
static const sn_s16 k_b3_pipe_ox[8] = { -223, -113,    0,    0, -113, -223, -280, -280 };
static const sn_s16 k_b3_pipe_oy[8] = {   16,   16,  -71, -153, -184, -184,  -71, -153 };

/* Volley path start offsets relative to (7664, 2256) from gUnknown_084ACE24 */
static const sn_s16 k_b3_path_ox[8] = { -312, -312,   32,   32, -195,  -85, -195,  -85 };
static const sn_s16 k_b3_path_oy[8] = { -125,  -43, -125,  -43, -208, -208,   40,   40 };

/* Volley pair table gUnknown_084ACEA4: { egg_path, spike_path } */
static const sn_u8 k_b3_pairs[8][2] = {
    { 0u, 3u }, { 5u, 1u }, { 3u, 6u }, { 4u, 5u },
    { 1u, 7u }, { 6u, 2u }, { 2u, 4u }, { 7u, 0u }
};

static SnTerrainCtx s_b3_tctx;
static sn_s16 s_b3_view_x;
static sn_s16 s_b3_view_y;

static sn_u8 b3_speed_tier(sn_u8 hp) {
    sn_u8 hits;
    hits = (hp < SN_BOSS_Z3_MAX_HP) ? (sn_u8)(SN_BOSS_Z3_MAX_HP - hp) : 0u;
    if (hits >= 7u) return 3u;
    if (hits >= 6u) return 2u;
    if (hits >= 4u) return 1u;
    return 0u;
}

static sn_u8 b3_hb_overlap(sn_s16 x0, sn_s16 y0, sn_s8 l0, sn_s8 t0, sn_s8 r0, sn_s8 b0,
                           sn_s16 x1, sn_s16 y1, sn_s8 l1, sn_s8 t1, sn_s8 r1, sn_s8 b1) {
    sn_s16 al;
    sn_s16 ar;
    sn_s16 bl;
    sn_s16 br;
    sn_s16 at;
    sn_s16 ab;
    sn_s16 bt;
    sn_s16 bb;
    al = (sn_s16)(x0 + (sn_s16)l0);
    ar = (sn_s16)(x0 + (sn_s16)r0);
    bl = (sn_s16)(x1 + (sn_s16)l1);
    br = (sn_s16)(x1 + (sn_s16)r1);
    if (al > br || bl > ar) {
        return 0u;
    }
    at = (sn_s16)(y0 + (sn_s16)t0);
    ab = (sn_s16)(y0 + (sn_s16)b0);
    bt = (sn_s16)(y1 + (sn_s16)t1);
    bb = (sn_s16)(y1 + (sn_s16)b1);
    if (at > bb || bt > ab) {
        return 0u;
    }
    return 1u;
}

static void b3_setup_egg_path(SnBossZ3 *b, sn_u8 path_id, sn_u8 tier) {
    sn_u8 idx;
    sn_s16 hspd;
    sn_s16 vspd;
    sn_s32 qox;
    sn_s32 qoy;
    idx = (sn_u8)(path_id & 7u);
    hspd = k_b3_hspd[tier];
    vspd = k_b3_vspd[tier];
    qox = SN_Q((sn_s32)B3_OX + (sn_s32)k_b3_path_ox[idx]);
    qoy = SN_Q((sn_s32)B3_OY + (sn_s32)k_b3_path_oy[idx]);
    b->qx = qox;
    b->qy = qoy;
    b->qvx = 0;
    b->qvy = 0;
    if (idx <= 1u) {
        b->qvx = hspd;
    } else if (idx <= 3u) {
        b->qvx = (sn_s16)(-hspd);
    } else if (idx <= 5u) {
        b->qvy = vspd;
    } else {
        b->qvy = (sn_s16)(-vspd);
    }
    b->facing_left = (b->qx >= SN_Q((sn_s32)B3_OX - 140)) ? 1u : 0u;
}

static void b3_setup_ball_path(SnBossZ3 *b, sn_u8 path_id, sn_u8 tier) {
    sn_u8 idx;
    sn_s16 hspd;
    sn_s16 vspd;
    sn_s32 qox;
    sn_s32 qoy;
    idx = (sn_u8)(path_id & 7u);
    hspd = k_b3_hspd[tier];
    vspd = k_b3_vspd[tier];
    qox = SN_Q((sn_s32)B3_OX + (sn_s32)k_b3_path_ox[idx]);
    qoy = SN_Q((sn_s32)B3_OY + (sn_s32)k_b3_path_oy[idx]);
    b->ball_qx = qox;
    b->ball_qy = qoy;
    b->ball_qvx = 0;
    b->ball_qvy = 0;
    if (idx <= 1u) {
        b->ball_qvx = hspd;
    } else if (idx <= 3u) {
        b->ball_qvx = (sn_s16)(-hspd);
    } else if (idx <= 5u) {
        b->ball_qvy = vspd;
    } else {
        b->ball_qvy = (sn_s16)(-vspd);
    }
}

static sn_u8 b3_out_of_bounds(sn_s32 qx, sn_s32 qy) {
    sn_s32 qdx;
    sn_s32 qdy;
    sn_u32 ux;
    qdx = qx - SN_Q((sn_s32)B3_OX);
    qdy = qy - SN_Q((sn_s32)B3_OY);
    ux = (sn_u32)(qdx + SN_Q(312));
    if (ux > (sn_u32)SN_Q(344)) {
        return 1u;
    }
    if (qdy < -SN_Q(208) || qdy > SN_Q(40)) {
        return 1u;
    }
    return 0u;
}

static void b3_draw_pod(const SnBossZ3 *b, SnEntityWorld *w) {
    sn_s16 ex;
    sn_s16 ey;
    sn_u8  flash_hide;
    sn_u8  face_spr;
    sn_u8  hflip;
    if (!b->egg_active) {
        return;
    }
    flash_hide = (sn_u8)(b->hp > 0u && b->invuln > 16u && ((b->invuln & 2u) == 0u));
    if (flash_hide) {
        return;
    }
    ex = (sn_s16)(b->qx >> 8);
    ey = (sn_s16)(b->qy >> 8);
    /* Defeat bounce probes wy+24 vs floor; 24x24 pod (op_maxy=+11) needs +12 at rest */
    if (b->state == SN_B3_DEFEAT_EXPLODE) {
        ey = (sn_s16)(ey + 12);
    } else if (b->state == SN_B3_DEFEAT_BOUNCE && ey > (sn_s16)(B3_OY - 45)) {
        sn_s16 d = (sn_s16)((ey - (B3_OY - 45)) >> 1);
        if (d > 12) {
            d = 12;
        }
        ey = (sn_s16)(ey + d);
    }
    face_spr = OBJ_SPR_BOSS3_EGGMAN;
    if (b->egg_face == 2u) {
        face_spr = OBJ_SPR_BOSS3_EGG_HURT;
    } else if (b->egg_face == 1u) {
        face_spr = OBJ_SPR_BOSS3_EGG_LAUGH;
    }
    hflip = b->facing_left ? 0u : 1u;
    sn_entities_add_draw(w, ex, ey, OBJ_SPR_BOSS3_MOBILE, hflip);
    sn_entities_add_draw(w, ex, (sn_s16)(ey - 10), face_spr, hflip);
}

static void b3_spawn_defeat_burst(SnEntityWorld *w, SnPlayerState *p, sn_s16 wx, sn_s16 wy) {
    sn_u32 rnd;
    sn_s16 ex;
    sn_s16 ey;
    /* Consume 2 PRNG draws for NutsAndBolts (rndIndex, rndTheta) + 1 for explosion pos */
    (void)sn_player_pseudo_random(p);
    (void)sn_player_pseudo_random(p);
    rnd = sn_player_pseudo_random(p);
    ex = (sn_s16)(wx + (sn_s16)(rnd & 0x3FUL) - 32);
    ey = (sn_s16)(wy + 32 - (sn_s16)((rnd >> 16) & 0x3FUL));
    sn_entities_spawn_boss_explosion(w, p, ex, ey);
    sn_sfx_play(SN_SFX_POP);
}

static void b3_step_defeat_bounce(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 wx;
    sn_s16 wy;
    sn_s32 res;
    sn_s32 qy_next;
    sn_s16 qvy_next;
    b->defeat_qvy = (sn_s16)(b->defeat_qvy + 0x28);
    qy_next = b->qy + (sn_s32)b->defeat_qvy;
    b->qy = qy_next;
    wx = (sn_s16)(b->qx >> 8);
    wy = (sn_s16)(b->qy >> 8);
    if (act->coll_map) {
        s_b3_tctx.map = act->coll_map;
        sn_div12_caches_clear(&s_b3_tctx);
        res = sn_coll_probe_1tile(&s_b3_tctx, (sn_s32)wy + 0x18L, (sn_s32)wx, 1u, 8, SN_PROBE_HEIGHT_Y);
        if (res < 0L) {
            qy_next = b->qy + SN_Q(res);
            b->qy = qy_next;
            qvy_next = (sn_s16)((b->defeat_qvy >> 2) - b->defeat_qvy);
            b->defeat_qvy = qvy_next;
            if (qvy_next > -SN_Q(1)) {
                b->defeat_qvy = 0;
                b->state = SN_B3_DEFEAT_EXPLODE;
            }
            wy = (sn_s16)(b->qy >> 8);
        }
    }
    b->timer++;
    if ((b->timer & 7u) == 0u) {
        b3_spawn_defeat_burst(w, p, wx, wy);
    }
    b3_draw_pod(b, w);
}

static void b3_enter_defeat(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 prev_min_y;
    sn_s16 prev_max_y;
    b->egg_face = 2u;
    b->defeat_qvy = -0x0200;
    b->egg_active = 1u;
    sn_sfx_play(SN_SFX_BOSS_EXPLODE);

    if (b->ball_state != 0u) {
        b->ball_state = 3u;
        b->ball_launch = 1u; /* run Task_8030364 init on this frame when Spike Ball steps */
    }

    p->on_platform = 0u;
    b->stood_pipe = 0u;

    p->cam.min_x = p->cam.x;
    p->cam.max_x = (sn_s16)(p->cam.x + SN_VIRT_W);

    prev_min_y = p->cam.min_y;
    prev_max_y = p->cam.max_y;
    sn_camera_pan_to(&p->cam, (sn_s16)(prev_min_y + 40), prev_max_y);
    p->cam.min_y = prev_min_y;
    p->cam.max_y = prev_max_y;

    sn_player_add_score(p, 1000u);

    b->state = SN_B3_DEFEAT_BOUNCE;
    b3_step_defeat_bounce(b, p, w, act);
}

static void b3_check_hit(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w) {
    sn_s16 ex;
    sn_s16 ey;
    sn_s16 px;
    sn_s16 py;
    sn_s16 dx;
    sn_s16 dy;
    if (b->invuln != 0u || p->dead_timer > 0u) {
        return;
    }
    ex = (sn_s16)(b->qx >> 8);
    ey = (sn_s16)(b->qy >> 8);
    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    /* Lossless AABB early-out: max player hb1 is [-23..23, -14..16], pod is [-20..20, -20..22] */
    dx = (sn_s16)(px - ex);
    if (dx < -44 || dx > 44) {
        return;
    }
    dy = (sn_s16)(py - ey);
    if (dy < -38 || dy > 38) {
        return;
    }

    if (sn_player_hb1_active(p)) {
        if (b3_hb_overlap(ex, ey, -20, -20, 20, 22,
                          px, py,
                          sn_player_hb1_l(p), sn_player_hb1_t(p),
                          sn_player_hb1_r(p), sn_player_hb1_b(p))) {
            p->qSpeedAirX = (sn_s16)(-p->qSpeedAirX);
            p->qSpeedAirY = (sn_s16)(-p->qSpeedAirY);
            if (b->hp > 0u) {
                b->hp--;
            }
            b->invuln = 32u;
            b->egg_face = 2u;
            b->face_timer = 36u;
            sn_sfx_play(SN_SFX_BOSS_HIT);
            return;
        }
    }

    if (b3_hb_overlap(ex, ey, -20, -20, 20, 22,
                      px, py,
                      sn_player_hb0_l(p), sn_player_hb0_t(p),
                      sn_player_hb0_r(p), sn_player_hb0_b(p))) {
        sn_entities_hurt_player(w, p, ex);
        b->egg_face = 1u;
        b->face_timer = 36u;
    }
}

static void b3_step_pipes(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w) {
    sn_u8  i;
    sn_s16 rem;
    sn_s16 wx;
    sn_s16 wy;
    sn_s16 draw_x;
    sn_s16 draw_y;
    sn_u8  spr;
    sn_u8  hflip;

    if (b->pipe_active == 0u) {
        return;
    }
    if (b->pipe_active == 1u) {
        if (b->pipe_delay > 0u) {
            b->pipe_delay--;
        }
        if (b->pipe_delay == 0u) {
            b->pipe_active = 2u;
            b->pipe_ext = 0u;
        }
        return;
    }

    if (b->hp == 0u) {
        if (b->pipe_ext <= 2u) {
            b->pipe_ext = 0u;
            b->pipe_active = 0u;
            if (b->stood_pipe != 0u) {
                b->stood_pipe = 0u;
                if (p->on_platform == 2u) {
                    p->on_platform = 0u;
                    p->in_air = 1u;
                }
            }
            return;
        }
        b->pipe_ext = (sn_u8)(b->pipe_ext - 2u);
    } else if (b->pipe_ext < 32u) {
        b->pipe_ext++;
    }

    rem = (sn_s16)(32 - (sn_s16)b->pipe_ext);
    sn_camera_get_active_view(&s_b3_view_x, &s_b3_view_y);

    for (i = 0u; i < 8u; ++i) {
        wx = (sn_s16)(B3_OX + k_b3_pipe_ox[i]);
        wy = (sn_s16)(B3_OY + k_b3_pipe_oy[i]);
        spr = OBJ_SPR_BOSS3_PIPE;
        hflip = 0u;

        if (i <= 1u) {
            wy = (sn_s16)(wy + rem);
            draw_x = (sn_s16)(wx + 28);
            /* Align pipe lip top (-4) with solid standing surface (wy - 30) */
            draw_y = (sn_s16)(wy - 26);
        } else if (i <= 3u) {
            wx = (sn_s16)(wx + rem);
            draw_x = (sn_s16)(wx - 4);
            draw_y = (sn_s16)(wy + 28);
            spr = OBJ_SPR_BOSS3_PIPE_V;
            hflip = 0x01u;
        } else if (i <= 5u) {
            wy = (sn_s16)(wy - rem);
            draw_x = (sn_s16)(wx + 28);
            draw_y = (sn_s16)(wy + 4);
            hflip = 0x02u;
        } else {
            wx = (sn_s16)(wx - rem);
            draw_x = (sn_s16)(wx + 4);
            draw_y = (sn_s16)(wy + 28);
            spr = OBJ_SPR_BOSS3_PIPE_V;
        }

        if (s_b3_view_x == 0 ||
            (draw_x >= (sn_s16)(s_b3_view_x - 32) && draw_x <= (sn_s16)(s_b3_view_x + SN_VIEW_W + 32) &&
             draw_y >= (sn_s16)(s_b3_view_y - 32) && draw_y <= (sn_s16)(s_b3_view_y + SN_VIEW_H + 32))) {
            if (i <= 1u) {
                /* Skip pipe rows once retracted below arena floor (y=2259) */
                if (draw_y <= 2255) {
                    sn_entities_add_draw(w, draw_x, draw_y, spr, hflip);
                }
                if ((sn_s16)(draw_y + 8) <= 2255) {
                    sn_entities_add_draw(w, draw_x, (sn_s16)(draw_y + 8), spr, hflip);
                }
            } else {
                sn_entities_add_draw(w, draw_x, draw_y, spr, hflip);
            }
        }

        /* Floor pipes 0 & 1 are solid platforms: HITBOX(0, 0, -30, 56, 0) */
        if (i <= 1u && p->dead_timer == 0u && !p->ia_override) {
            sn_u8 pipe_tag = (sn_u8)(i + 1u);
            sn_u8 was_stood = (sn_u8)((p->on_platform == 2u && b->stood_pipe == pipe_tag) ? 1u : 0u);
            sn_s16 px = (sn_s16)(p->qWorldX >> 8);
            sn_s16 py = (sn_s16)(p->qWorldY >> 8);
            if (!was_stood && (px < (sn_s16)(wx - 20) || px > (sn_s16)(wx + 76) ||
                               py < (sn_s16)(wy - 60) || py > (sn_s16)(wy + 30))) {
                continue;
            }
            {
            sn_u8 hit;
            if (was_stood) {
                p->on_platform = 0u;
            }
            /* SA1 collision_2.c sub_800C934 snaps qWorldY to top surface BEFORE rejecting qSpeedAirY < 0,
             * which prevents sub_800CBBC from side-pushing Sonic when jumping off a rising floor pipe. */
            if ((p->in_air || was_stood) && p->qSpeedAirY < 0) {
                sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
                sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
                sn_s16 st = (sn_s16)(wy - 30);
                sn_s16 mid_y = (sn_s16)(wy - 15);
                if (px + ox >= wx && px - ox <= (sn_s16)(wx + 56) &&
                    py + oy >= st && py - oy <= wy && py <= mid_y) {
                    sn_s32 frac = p->qWorldY & 0xFFL;
                    sn_s32 snap_q = SN_Q((sn_s32)(st - oy)) + frac;
                    p->qWorldY = snap_q;
                }
            }
            hit = sn_entities_coll_platform(p, (sn_s16)(wx + 28), wy, -28, -30, 28, 0);
            if ((hit & 1u) != 0u) {
                p->on_platform = 2u;
                b->stood_pipe = pipe_tag;
                if (!was_stood) {
                    /* SA1 sub_800C934 -> sub_8021BE0: restore standing offsets (6, 14) & clear air flags */
                    if (p->off_y != 14) {
                        sn_s32 frac = p->qWorldY & 0xFFL;
                        sn_s32 top_q = SN_Q((sn_s32)((wy - 30) - 14)) + frac;
                        p->qWorldY = top_q;
                        p->off_x = 6;
                        p->off_y = 14;
                    }
                    p->spring_state = 0u;
                    p->airdash_used = 0u;
                    p->enemy_chain = 0u;
                    p->attack_kind = SN_ATK_NONE;
                    p->attack_timer = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                }
            } else if (was_stood) {
                b->stood_pipe = 0u;
                if (p->on_platform == 0u) {
                    p->pushing = 0u;
                    p->in_air = 1u;
                }
            }
            }
        }
    }
}

static void b3_step_spike_ball(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 bx;
    sn_s16 by;
    sn_s32 qx_next;
    sn_s32 qy_next;

    if (b->ball_state == 0u) {
        return;
    }

    if (b->ball_state == 1u) {
        /* Task_8030120 */
        if (b->ball_launch != 0u) {
            sn_u8 p_spk = k_b3_pairs[b->pair_idx & 7u][1];
            sn_u8 tier = b3_speed_tier(b->hp);
            b3_setup_ball_path(b, p_spk, tier);
            b->ball_launch = 0u;
            b->ball_state = 2u;
        }
        return;
    }

    if (b->ball_state == 2u) {
        /* Task_803020C */
        qx_next = b->ball_qx + (sn_s32)b->ball_qvx;
        qy_next = b->ball_qy + (sn_s32)b->ball_qvy;
        b->ball_qx = qx_next;
        b->ball_qy = qy_next;
        if (b3_out_of_bounds(b->ball_qx, b->ball_qy)) {
            b->ball_state = 1u;
        }
        bx = (sn_s16)(b->ball_qx >> 8);
        by = (sn_s16)(b->ball_qy >> 8);
        if (p->dead_timer == 0u) {
            sn_s16 px = (sn_s16)(p->qWorldX >> 8);
            sn_s16 py = (sn_s16)(p->qWorldY >> 8);
            sn_s16 dx = (sn_s16)(px - bx);
            sn_s16 dy = (sn_s16)(py - by);
            if (dx >= -30 && dx <= 30 && dy >= -38 && dy <= 38) {
                if (b3_hb_overlap(bx, by, -20, -20, 20, 22,
                                  px, py,
                                  sn_player_hb0_l(p), sn_player_hb0_t(p),
                                  sn_player_hb0_r(p), sn_player_hb0_b(p))) {
                    sn_entities_hurt_player(w, p, bx);
                    b->egg_face = 1u;
                    b->face_timer = 36u;
                }
            }
        }
        sn_entities_add_draw(w, bx, by, OBJ_SPR_BOSS3_SPIKEBALL, (b->anim_tick & 4u) ? 1u : 0u);
        return;
    }

    /* ball_state == 3u: Task_8030364 / Task_8030414 defeat bounce */
    if (b->ball_launch != 0u) {
        bx = (sn_s16)(b->ball_qx >> 8);
        b->ball_qvx = (bx < (sn_s16)(p->cam.x + SN_VIRT_CENTER_X)) ? SN_Q(2) : -SN_Q(2);
        if (b->ball_qvy == 0) {
            b->ball_qvy = -SN_Q(6);
        } else if (b->ball_qvy < 0) {
            b->ball_qvy = (sn_s16)(b->ball_qvy - SN_Q(3));
        } else {
            b->ball_qvy = (sn_s16)(b->ball_qvy + SN_Q(3));
        }
        b->ball_timer = 0u;
        b->ball_launch = 0u;
    }

    if (b->ball_timer > 0xB4u) {
        b->ball_timer = (sn_u16)(b->ball_timer + 1u);
        b->ball_state = 0u;
        return;
    }
    b->ball_timer = (sn_u16)(b->ball_timer + 1u);

    b->ball_qvy = (sn_s16)(b->ball_qvy + 0x28);
    qx_next = b->ball_qx + (sn_s32)b->ball_qvx;
    qy_next = b->ball_qy + (sn_s32)b->ball_qvy;
    b->ball_qx = qx_next;
    b->ball_qy = qy_next;
    bx = (sn_s16)(b->ball_qx >> 8);
    by = (sn_s16)(b->ball_qy >> 8);

    if (b->ball_qvy > 0 && act->coll_map) {
        sn_s32 res;
        s_b3_tctx.map = act->coll_map;
        sn_div12_caches_clear(&s_b3_tctx);
        res = sn_coll_probe_1tile(&s_b3_tctx, (sn_s32)by + 0x18L, (sn_s32)bx, 1u, 8, SN_PROBE_HEIGHT_Y);
        if (res < 0L) {
            qy_next = b->ball_qy + SN_Q(res);
            b->ball_qy = qy_next;
            b->ball_qvy = (sn_s16)((b->ball_qvy >> 2) - b->ball_qvy);
            by = (sn_s16)(b->ball_qy >> 8);
        }
    }

    if ((b->ball_timer & 7u) == 0u) {
        sn_u32 rnd = sn_player_pseudo_random(p);
        sn_s16 ex = (sn_s16)(bx + (sn_s16)(rnd & 0x3FUL) - 32);
        sn_s16 ey = (sn_s16)(by + 32 - (sn_s16)((rnd >> 16) & 0x3FUL));
        sn_entities_spawn_boss_explosion(w, p, ex, ey);
    }

    {
        sn_s16 by_draw = by;
        if (by > (sn_s16)(B3_OY - 53)) {
            sn_s16 d = (sn_s16)((by - (B3_OY - 53)) >> 1);
            if (d > 16) {
                d = 16;
            }
            by_draw = (sn_s16)(by + d);
        }
        sn_entities_add_draw(w, bx, by_draw, OBJ_SPR_BOSS3_SPIKEBALL, (b->anim_tick & 4u) ? 1u : 0u);
    }
}

void sn_boss_z3_init(SnBossZ3 *b, const SnActDesc *act) {
    (void)act;
    b->state = SN_B3_IDLE;
    b->sub = 0u;
    b->hp = SN_BOSS_Z3_MAX_HP;
    b->invuln = 0u;
    b->timer = 0u;
    b->pipe_active = 0u;
    b->pipe_delay = 0u;
    b->pipe_ext = 0u;
    b->stood_pipe = 0u;
    b->pair_idx = 0u;
    b->egg_face = 0u;
    b->face_timer = 0u;
    b->facing_left = 1u;
    b->anim_tick = 0u;
    b->egg_active = 0u;
    b->ball_state = 0u;
    b->ball_launch = 0u;
    b->ball_timer = 0u;
    b->qx = SN_Q((sn_s32)B3_OX);
    b->qy = SN_Q((sn_s32)B3_OY);
    b->qvx = 0;
    b->qvy = 0;
    b->defeat_qvy = 0;
    b->ball_qx = 0;
    b->ball_qy = 0;
    b->ball_qvx = 0;
    b->ball_qvy = 0;
}

void sn_boss_z3_step(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    if (!act || !act->has_boss || act->zone_id != SN_ZONE_CPZ || b->state == SN_B3_DONE) {
        return;
    }

    b->anim_tick++;

    if (b->state == SN_B3_IDLE) {
        if (p->cam.x >= B3_TRIGGER_X) {
            /* CreateEntity_EggBall: seed gPseudoRandom = gFrameCount (matches w->stage_time) */
            p->rng_state = w->stage_time;
            b->state = SN_B3_WAIT121;
            b->sub = 0u;
            b->hp = SN_BOSS_Z3_MAX_HP;
            b->invuln = 0u;
            b->timer = 0u;
            b->pipe_active = 1u;
            b->pipe_delay = 90u;
            b->pipe_ext = 0u;
            b->stood_pipe = 0u;
            b->egg_active = 0u;
            b->ball_state = 0u;
            b->ball_launch = 0u;
            b->qx = SN_Q((sn_s32)B3_OX);
            b->qy = SN_Q((sn_s32)B3_OY);
            b->qvx = 0;
            b->qvy = 0;
            b->facing_left = 1u;
            sn_camera_set_boss_bounds(&p->cam, (sn_s16)(B3_OY - 184), (sn_s16)(B3_OY + 16),
                                      (sn_s16)(B3_OX - 280), B3_OX);
            sn_bgm_play(SN_BGM_BOSS_1);
            /* EggBall (0x2100) and Pipes (0x2200) run on the same frame after entities_manager (0x2000) */
        } else {
            return;
        }
    } else {
        /* SA1 StageBgUpdate_Zone3Acts12 (zone_3.inc.c:207) runs at camera priority before EggBall
         * and advances gPseudoRandom whenever (gStageTime % 4) == 0. */
        sn_u32 bg_t = (w->stage_time > 0UL) ? (w->stage_time - 1UL) : 0UL;
        if ((bg_t & 3UL) == 0UL) {
            if ((sn_player_pseudo_random(p) & 0x700UL) == 0UL) {
                (void)sn_player_pseudo_random(p);
                (void)sn_player_pseudo_random(p);
                (void)sn_player_pseudo_random(p);
            }
        }
    }

    if (b->face_timer > 0u) {
        b->face_timer--;
        if (b->face_timer == 0u && b->state != SN_B3_INTRO_LAUGH_ASC && b->hp > 0u) {
            b->egg_face = 0u;
        }
    }

    if (b->state == SN_B3_WAIT121) {
        /* Task_EggBallMain */
        sn_camera_set_boss_view(SN_BV_ARENA_Y, 0, 0);
        if (b->timer > 120u) {
            b->timer = (sn_u16)(b->timer + 1u);
            b->qx = SN_Q((sn_s32)B3_OX - 85);
            b->qy = SN_Q((sn_s32)B3_OY);
            b->qvx = 0;
            b->qvy = -SN_Q(1);
            b->timer = 60u;
            b->egg_active = 1u;
            b->state = SN_B3_INTRO_RISE;
            /* Immediately executes Task_802F56C on the same frame */
            b->qy -= SN_Q(1);
            b3_draw_pod(b, w);
        } else {
            b->timer = (sn_u16)(b->timer + 1u);
        }
        b3_step_pipes(b, p, w);
        b3_step_spike_ball(b, p, w, act);
        return;
    } else if (b->state == SN_B3_INTRO_RISE) {
        /* Task_802F56C */
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_ARENA_Y), (sn_s16)(b->qx >> 8), 0);
        if (b->qy <= SN_Q((sn_s32)B3_OY - 80)) {
            b->timer = (sn_u16)(b->timer - 1u);
            if (b->timer == 0u) {
                b->egg_face = 1u;
                b->face_timer = 37u;
                b->timer = 60u;
                b->sub = 0u;
                b->state = SN_B3_INTRO_LAUGH_ASC;
            }
        } else {
            b->qy -= SN_Q(1);
        }
        b3_draw_pod(b, w);
        b3_step_pipes(b, p, w);
        b3_step_spike_ball(b, p, w, act);
        return;
    } else if (b->state == SN_B3_INTRO_LAUGH_ASC) {
        /* Task_802F644 */
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_ARENA_Y), (sn_s16)(b->qx >> 8), 0);
        if (b->sub == 0u) {
            /* Wait for SA1_ANIM_BOSS_3_EGGMAN v1 laugh (36 frames) */
            if (b->face_timer == 0u) {
                b->egg_face = 0u;
                b->timer = 60u;
                b->sub = 1u;
            }
        } else if (b->sub == 1u) {
            if (b->timer == 0u) {
                b->sub = 2u;
                b->qy -= SN_Q(1);
            } else {
                b->timer--;
            }
        } else {
            b->qy -= SN_Q(1);
            if (b->qy <= SN_Q((sn_s32)B3_OY - 208)) {
                b->timer = 60u;
                b->state = SN_B3_WAIT_VOLLEY;
                b->ball_state = 1u;
                b->ball_launch = 0u;
                b->ball_qx = b->qx;
                b->ball_qy = b->qy;
                b->ball_qvx = 0;
                b->ball_qvy = 0;
            }
        }
        b3_draw_pod(b, w);
        b3_step_pipes(b, p, w);
        b3_step_spike_ball(b, p, w, act);
        return;
    } else if (b->state == SN_B3_WAIT_VOLLEY) {
        /* Task_802F804 */
        sn_camera_set_boss_view(SN_BV_ARENA_Y, 0, 0);
        b->egg_active = 0u;
        b->timer = (sn_u16)(b->timer - 1u);
        if (b->timer == 0u) {
            sn_u32 rnd;
            sn_u8  pair;
            sn_u8  p_egg;
            sn_u8  tier;
            rnd = sn_player_pseudo_random(p);
            pair = (sn_u8)(rnd & 7u);
            b->pair_idx = pair;
            p_egg = k_b3_pairs[pair][0];
            tier = b3_speed_tier(b->hp);
            b3_setup_egg_path(b, p_egg, tier);
            b->egg_active = 1u;
            b->ball_launch = 1u;
            b->state = SN_B3_VOLLEY;
            sn_sfx_play(SN_SFX_SPRING);
        }
        b->invuln = 0u;
        b3_step_pipes(b, p, w);
        b3_step_spike_ball(b, p, w, act);
        return;
    } else if (b->state == SN_B3_VOLLEY) {
        /* Task_802F9F8 */
        sn_s32 qx_next;
        sn_s32 qy_next;
        qx_next = b->qx + (sn_s32)b->qvx;
        qy_next = b->qy + (sn_s32)b->qvy;
        b->qx = qx_next;
        b->qy = qy_next;
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_ARENA_Y), (sn_s16)(b->qx >> 8), 0);
        if (b3_out_of_bounds(b->qx, b->qy)) {
            b->timer = 60u;
            b->state = SN_B3_WAIT_VOLLEY;
        }
        b3_check_hit(b, p, w);
        if (b->hp == 0u) {
            b3_enter_defeat(b, p, w, act);
        } else {
            /* Task_802F0D0: decrement invuln after hit check on same frame */
            if (b->invuln > 0u) {
                b->invuln--;
            }
            b3_draw_pod(b, w);
        }
        b3_step_pipes(b, p, w);
        b3_step_spike_ball(b, p, w, act);
        return;
    } else if (b->state == SN_B3_DEFEAT_BOUNCE) {
        /* Task_802FC14 */
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_ARENA_Y), (sn_s16)(b->qx >> 8), 0);
        b3_step_defeat_bounce(b, p, w, act);
        b3_step_pipes(b, p, w);
        b3_step_spike_ball(b, p, w, act);
        return;
    } else if (b->state == SN_B3_DEFEAT_EXPLODE) {
        /* Task_802FE88 */
        sn_s16 wx;
        sn_s16 wy;
        wx = (sn_s16)(b->qx >> 8);
        wy = (sn_s16)(b->qy >> 8);
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_ARENA_Y), wx, 0);
        if (b->timer > 240u) {
            b->timer = (sn_u16)(b->timer + 1u);
            sn_entities_spawn_post_eggmobile(w, wx, (sn_s16)(wy - 8));
            sn_entities_spawn_boss_capsule(w, wx, wy);
            sn_bgm_play(act->bgm_id);
            b->egg_active = 0u;
            b->state = SN_B3_DONE;
            b3_step_pipes(b, p, w);
            b3_step_spike_ball(b, p, w, act);
            return;
        }
        b->timer = (sn_u16)(b->timer + 1u);
        if ((b->timer & 7u) == 0u) {
            b3_spawn_defeat_burst(w, p, wx, wy);
        }
        b3_draw_pod(b, w);
        b3_step_pipes(b, p, w);
        b3_step_spike_ball(b, p, w, act);
        return;
    }
}
