#include "sn_boss_z4.h"
#include "sn_math.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 4 Boss: Egg Spider (Ice Mountain Zone Act 2).
 * Origin (8816, 1616), water_level=1664, floor=1792.
 * Spawns when cam.x >= 8448, Bosses_SetCamBounds(1616, 1808, 8496, 8816).
 * Reference: sa2-main/src/game/sa1/stage/enemies/boss_4_egg_spider.c.
 */

#define B4_OX        8816
#define B4_OY        1616
#define B4_TRIGGER_X 8448

/* Extracted from SA1 Europe ROM 0x084ACEB4 (icicle spawn modulo per hit count 0..7) */
static const sn_u8 k_b4_icicle_mod[8] = { 59u, 59u, 59u, 59u, 39u, 39u, 39u, 29u };

/* Extracted from SA1 Europe ROM 0x084ACEC6 (9 ceiling target X offsets relative to 8816) */
static const sn_s16 k_b4_target_off_x[9] = { -288, -256, -224, -192, -160, -128, -96, -64, -32 };

static SnTerrainCtx s_b4_tctx;
static sn_s16 s_b4_view_x;
static sn_s16 s_b4_view_y;

/* Division-free u32 modulo 9 using 2^6 == 64 == 1 (mod 9) chunk reduction */
static sn_u8 b4_mod9_u32(sn_u32 v) {
    sn_u16 s;
    s = (sn_u16)((v & 63UL) +
                 ((v >> 6) & 63UL) +
                 ((v >> 12) & 63UL) +
                 ((v >> 18) & 63UL) +
                 ((v >> 24) & 63UL) +
                 (v >> 30));
    s = (sn_u16)((s & 63u) + (s >> 6));
    while (s >= 9u) {
        s = (sn_u16)(s - 9u);
    }
    return (sn_u8)s;
}

/* Division-free check (val % mod == 0) for val <= 120 and mod in {29, 39, 59} */
static sn_u8 b4_is_mult_u16(sn_u16 val, sn_u8 mod) {
    sn_u16 r;
    r = val;
    while (r >= (sn_u16)mod) {
        r = (sn_u16)(r - (sn_u16)mod);
    }
    return (sn_u8)(r == 0u ? 1u : 0u);
}

static sn_u8 b4_hb_overlap(sn_s16 x0, sn_s16 y0, sn_s8 l0, sn_s8 t0, sn_s8 r0, sn_s8 b0,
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

void sn_boss_z4_init(SnBossZ4 *b, const SnActDesc *act) {
    sn_u8 i;
    (void)act;
    b->state = SN_B4_IDLE;
    b->substate = 0u;
    b->hp = SN_BOSS_Z4_MAX_HP;
    b->invuln = 0u;
    b->timer = 0u;
    b->icicle_cd = 0u;
    b->egg_face = 0u;
    b->face_timer = 0u;
    b->facing_left = 1u;
    b->anim_tick = 0u;
    b->target_idx = 0u;
    b->prev_underwater = 0u;
    b->water_draining = 0u;
    b->water_target = 0;
    b->qx = SN_Q((sn_s32)B4_OX + 48);
    b->qy = SN_Q((sn_s32)B4_OY + 16);
    b->qtarget_x = b->qx;
    b->qvx = 0;
    b->qvy = 0;
    b->ic_count = 0u;
    b->stood_icicle = 0xFFu;
    for (i = 0u; i < SN_B4_MAX_ICICLES; ++i) {
        b->ic_x[i] = 0;
        b->ic_qoff_y[i] = 0;
        b->ic_qvy[i] = 0;
        b->ic_acc[i] = 10;
    }
}

static void b4_spawn_icicle(SnBossZ4 *b, SnPlayerState *p) {
    sn_u32 r1;
    sn_u32 r3;
    sn_u8  r7;
    sn_s16 rel_x;
    sn_u8  slot;

    /* SA1 boss_4__CreateIciclePlatform.inc 3-step PRNG sequence */
    r1 = sn_player_pseudo_random(p);
    r7 = (sn_u8)((r1 >> 1) & 0x0Fu);
    (void)sn_player_pseudo_random(p);
    r3 = sn_player_pseudo_random(p);

    rel_x = (sn_s16)(0 - (sn_s16)((((sn_u16)r7 << 4) + ((sn_u16)r7 << 2)) + 10u));
    if (b->ic_count >= SN_B4_MAX_ICICLES) {
        return;
    }
    slot = b->ic_count;
    b->ic_count = (sn_u8)(slot + 1u);
    b->ic_x[slot] = (sn_s16)(B4_OX + rel_x);
    b->ic_qoff_y[slot] = -SN_Q(32);
    b->ic_qvy[slot] = 0;
    b->ic_acc[slot] = (sn_s16)((sn_u16)(r3 & 0x0Fu) + 10u);
}

static void b4_step_icicles(SnBossZ4 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 px;
    sn_s16 py;
    sn_s16 pl;
    sn_s16 pr;
    sn_s16 pt;
    sn_s16 pb;
    sn_s16 water_y;
    sn_u8  i;
    sn_u8  j;
    sn_u8  best0;
    sn_u8  best1;
    sn_s16 dist0;
    sn_s16 dist1;

    if (p->on_platform != 2u) {
        b->stood_icicle = 0xFFu;
    }
    if (b->ic_count == 0u) {
        return;
    }

    water_y = (p->water_level > 0) ? p->water_level : act->water_level;
    sn_camera_get_active_view(&s_b4_view_x, &s_b4_view_y);

    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    pl = (sn_s16)(px + (sn_s16)sn_player_hb0_l(p));
    pr = (sn_s16)(px + (sn_s16)sn_player_hb0_r(p));
    pt = (sn_s16)(py + (sn_s16)sn_player_hb0_t(p));
    pb = (sn_s16)(py + (sn_s16)sn_player_hb0_b(p));

    best0 = 0xFFu;
    best1 = 0xFFu;
    dist0 = 32767;
    dist1 = 32767;

    i = 0u;
    while (i < b->ic_count) {
        sn_s16 ix;
        sn_s16 iy;
        sn_s32 qoff;
        sn_s32 qvy;
        sn_s32 step_y;
        sn_u8  in_water;

        iy = (sn_s16)(B4_OY + (sn_s16)(b->ic_qoff_y[i] >> 8));
        if ((sn_s16)(iy - 17) < water_y) {
            sn_s32 acc32 = (sn_s32)b->ic_acc[i];
            in_water = 0u;
            qvy = b->ic_qvy[i];
            qvy += acc32;
            b->ic_qvy[i] = qvy;
            step_y = qvy;
        } else {
            sn_s32 acc32 = (b->hp == 0u) ? (sn_s32)b->ic_acc[i] : (sn_s32)(b->ic_acc[i] >> 3);
            in_water = 1u;
            qvy = b->ic_qvy[i];
            qvy += acc32;
            b->ic_qvy[i] = qvy;
            step_y = qvy >> 3;
        }
        qoff = b->ic_qoff_y[i];
        qoff += step_y;
        b->ic_qoff_y[i] = qoff;

        if (b->ic_qoff_y[i] > SN_Q(208)) {
            /* Compact FIFO array while preserving task creation order */
            if (b->stood_icicle == i) {
                b->stood_icicle = 0xFFu;
            } else if (b->stood_icicle != 0xFFu && b->stood_icicle > i) {
                b->stood_icicle--;
            }
            if (best0 != 0xFFu && best0 > i) best0--;
            if (best1 != 0xFFu && best1 > i) best1--;
            for (j = i; (sn_u8)(j + 1u) < b->ic_count; ++j) {
                b->ic_x[j] = b->ic_x[j + 1u];
                b->ic_qoff_y[j] = b->ic_qoff_y[j + 1u];
                b->ic_qvy[j] = b->ic_qvy[j + 1u];
                b->ic_acc[j] = b->ic_acc[j + 1u];
            }
            b->ic_count--;
            continue;
        }

        ix = b->ic_x[i];
        iy = (sn_s16)(B4_OY + (sn_s16)(b->ic_qoff_y[i] >> 8));

        /* Tip hazard (sub_800BFEC, HITBOX(1, -5, 5, 4, 15)) runs both above and underwater while hp > 0 */
        if (b->hp > 0u && p->dead_timer == 0u) {
            if ((sn_s16)(ix - 5) <= pr && pl <= (sn_s16)(ix + 4) &&
                (sn_s16)(iy + 5) <= pb && pt <= (sn_s16)(iy + 15)) {
                sn_entities_hurt_player(w, p, ix);
                if (p->on_platform != 2u) {
                    b->stood_icicle = 0xFFu;
                }
                px = (sn_s16)(p->qWorldX >> 8);
                py = (sn_s16)(p->qWorldY >> 8);
                pl = (sn_s16)(px + (sn_s16)sn_player_hb0_l(p));
                pr = (sn_s16)(px + (sn_s16)sn_player_hb0_r(p));
                pt = (sn_s16)(py + (sn_s16)sn_player_hb0_t(p));
                pb = (sn_s16)(py + (sn_s16)sn_player_hb0_b(p));
            }
        }

        /* Crumbling platform (HITBOX(0, -12, -17, 11, 6)) only when top is underwater */
        if (in_water) {
            /* Explicit if avoids cc900 clobbering WA=0 with b->stood_icicle in ternary */
            sn_u8 was_stood = 0u;
            if (p->on_platform == 2u && b->stood_icicle == i) {
                was_stood = 1u;
            }
            if (was_stood ||
                (p->qSpeedAirY >= 0 && p->dead_timer == 0u && !p->ia_override &&
                 ix >= (sn_s16)(px - 28) && ix <= (sn_s16)(px + 28) &&
                 iy >= (sn_s16)(py - 36) && iy <= (sn_s16)(py + 36))) {
                sn_u8 stood_now = sn_entities_coll_crumbling_boss(p, ix, iy, -12, -17, 11, 6, was_stood);
                if (stood_now) {
                    b->stood_icicle = i;
                    if (!was_stood) {
                        p->attack_kind = SN_ATK_NONE;
                        p->attack_timer = 0u;
                    }
                    py = (sn_s16)(p->qWorldY >> 8);
                    pt = (sn_s16)(py + (sn_s16)sn_player_hb0_t(p));
                    pb = (sn_s16)(py + (sn_s16)sn_player_hb0_b(p));
                } else if (was_stood) {
                    b->stood_icicle = 0xFFu;
                }
            }
        }

        /* Standing carry: release past Q(196), else carry downward by Q(1) + step_y */
        if (p->on_platform == 2u && b->stood_icicle == i) {
            if (b->ic_qoff_y[i] > SN_Q(196)) {
                p->on_platform = 0u;
                b->stood_icicle = 0xFFu;
            } else {
                sn_s32 py_next = p->qWorldY;
                py_next += 0x100L;
                py_next += step_y;
                p->qWorldY = py_next;
                py = (sn_s16)(py_next >> 8);
                pt = (sn_s16)(py + (sn_s16)sn_player_hb0_t(p));
                pb = (sn_s16)(py + (sn_s16)sn_player_hb0_b(p));
            }
        }

        /* Track up to 2 nearest on-screen icicles to stay within 36-cell NGPC OAM budget */
        if (s_b4_view_x == 0 ||
            (ix >= (sn_s16)(s_b4_view_x - 16) && ix <= (sn_s16)(s_b4_view_x + SN_VIEW_W + 16))) {
            sn_s16 d;
            d = (ix >= px) ? (sn_s16)(ix - px) : (sn_s16)(px - ix);
            if (d < dist0) {
                dist1 = dist0;
                best1 = best0;
                dist0 = d;
                best0 = i;
            } else if (d < dist1) {
                dist1 = d;
                best1 = i;
            }
        }
        i++;
    }

    if (best0 < b->ic_count) {
        sn_s16 dy0 = (sn_s16)(B4_OY + (sn_s16)(b->ic_qoff_y[best0] >> 8) - 5);
        sn_entities_add_draw(w, b->ic_x[best0], dy0, OBJ_SPR_BOSS4_ICICLE, 0u);
    }
    if (best1 < b->ic_count) {
        sn_s16 dy1 = (sn_s16)(B4_OY + (sn_s16)(b->ic_qoff_y[best1] >> 8) - 5);
        sn_entities_add_draw(w, b->ic_x[best1], dy1, OBJ_SPR_BOSS4_ICICLE, 0u);
    }
}

static void b4_draw_spider(const SnBossZ4 *b, SnEntityWorld *w) {
    sn_s16 ex;
    sn_s16 wy;
    sn_u8  flash_hide;
    sn_u8  face_spr;

    flash_hide = (sn_u8)(b->hp > 0u && b->invuln > 0u && ((b->invuln & 2u) == 0u));
    if (flash_hide) {
        return;
    }
    ex = (sn_s16)(b->qx >> 8);
    wy = (sn_s16)(b->qy >> 8);

    face_spr = OBJ_SPR_BOSS4_EGGMAN;
    if (b->egg_face == 2u) {
        face_spr = OBJ_SPR_BOSS4_EGG_HURT;
    } else if (b->egg_face == 1u) {
        face_spr = OBJ_SPR_BOSS4_EGG_LAUGH;
    }

    /* Main 64x58 spider chassis (4 frames: walk0/walk1/shake/body) renders on K2GE SCR2 (0 OAM,
     * ox=32, oy=0, flush with ceiling wy=1632 and defeat floor probe wy+56).
     * Retail SA1 anim 629 (Eggman) opaque span is [-12..11, 28..41] relative to (wx, wy).
     * OBJ_SPR_BOSS4_EGGMAN (24x14, op_x=[-12..11], op_y=[-14..-1]) aligns at (ex, wy + 42). */
    sn_entities_add_draw(w, ex, (sn_s16)(wy + 42), face_spr, 0u);
}

static void b4_spawn_defeat_burst(SnEntityWorld *w, SnPlayerState *p, sn_s16 wx, sn_s16 wy) {
    sn_u32 rnd;
    sn_s16 ex;
    sn_s16 ey;
    /* 2 PRNG calls for NutsAndBolts + 1 for explosion position + 1 inside spawn_boss_explosion */
    (void)sn_player_pseudo_random(p);
    (void)sn_player_pseudo_random(p);
    rnd = sn_player_pseudo_random(p);
    ex = (sn_s16)(wx + (sn_s16)(rnd & 0x3FUL) - 32);
    ey = (sn_s16)(wy + 32 - (sn_s16)((rnd >> 16) & 0x3FUL));
    sn_entities_spawn_boss_explosion(w, p, ex, ey);
    sn_sfx_play(SN_SFX_BOSS_EXPLODE);
}

static void b4_step_defeat_fall(SnBossZ4 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 wx;
    sn_s16 wy;
    sn_s32 qy_next;
    sn_s32 res;

    b->qvy = (sn_s16)(b->qvy + 2);
    qy_next = b->qy + (sn_s32)b->qvy;
    b->qy = qy_next;
    wx = (sn_s16)(b->qx >> 8);
    wy = (sn_s16)(b->qy >> 8);

    if (b->timer == 1u) {
        /* SA1 Task_PreBossCameraPan (0x2000) first increments minY after f+1 UpdateCamera (0x0F00) */
        sn_s16 prev_min_y = p->cam.min_y;
        sn_s16 prev_max_y = p->cam.max_y;
        sn_camera_pan_to(&p->cam, (sn_s16)(prev_max_y - SN_VIRT_H), prev_max_y);
        p->cam.min_y = prev_min_y;
        p->cam.max_y = prev_max_y;
    }

    if (act->coll_map) {
        s_b4_tctx.map = act->coll_map;
        sn_div12_caches_clear(&s_b4_tctx);
        res = sn_coll_probe_1tile(&s_b4_tctx, (sn_s32)wy + 0x38L, (sn_s32)wx, 1u, 8, SN_PROBE_HEIGHT_Y);
        if (b->timer > 120u && res < 0L) {
            b->qvy = 0;
            b->state = SN_B4_EXPLODE;
        }
    }

    b->timer++;
    if ((b->timer & 7u) == 0u) {
        b4_spawn_defeat_burst(w, p, wx, wy);
    }
    sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP | SN_BV_ARENA_Y), wx, 0);
    b4_draw_spider(b, w);
}

static void b4_enter_defeat(SnBossZ4 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    b->egg_face = 2u;
    b->qvx = 0;
    b->qvy = 0;
    b->timer = 0u;
    sn_sfx_play(SN_SFX_BOSS_EXPLODE);

    p->cam.min_x = p->cam.x;
    p->cam.max_x = (sn_s16)(p->cam.x + SN_VIRT_W);

    b->water_target = (sn_s16)(p->water_level + SN_VIRT_H);
    b->water_draining = 1u;

    sn_player_add_score(p, 1000u);

    b->state = SN_B4_DEFEAT_FALL;
    b4_step_defeat_fall(b, p, w, act);
}

static void b4_check_hit(SnBossZ4 *b, SnPlayerState *p, SnEntityWorld *w) {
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
    /* Lossless AABB early-out: max player hb1 is [-48..48, -42..33], spider is [-23..23, 0..53] */
    dx = (sn_s16)(px - ex);
    if (dx < -74 || dx > 74) {
        return;
    }
    dy = (sn_s16)(py - ey);
    if (dy < -44 || dy > 96) {
        return;
    }

    if (sn_player_hb1_active(p)) {
        if (b4_hb_overlap(ex, ey, -23, 0, 23, 53,
                          px, py,
                          sn_player_hb1_l(p), sn_player_hb1_t(p),
                          sn_player_hb1_r(p), sn_player_hb1_b(p))) {
            if (p->active_char == SN_CHAR_ID_AMY) {
                p->qSpeedAirX = (sn_s16)(p->qSpeedAirX >> 1);
            } else {
                p->qSpeedAirX = (sn_s16)(-p->qSpeedAirX);
            }
            p->qSpeedAirY = (sn_s16)(-p->qSpeedAirY);
            if (b->hp > 0u) {
                b->hp--;
            }
            b->invuln = 120u;
            b->egg_face = 2u;
            b->face_timer = 36u;
            sn_sfx_play(SN_SFX_BOSS_HIT);
            return;
        }
    }

    if (b4_hb_overlap(ex, ey, -23, 0, 23, 53,
                      px, py,
                      sn_player_hb0_l(p), sn_player_hb0_t(p),
                      sn_player_hb0_r(p), sn_player_hb0_b(p))) {
        sn_entities_hurt_player(w, p, ex);
        b->egg_face = 1u;
        b->face_timer = 36u;
    }
}

static void b4_step_water_drain(SnBossZ4 *b, SnPlayerState *p, const SnEntityWorld *w) {
    sn_u32 prev_st;
    if (!b->water_draining) {
        return;
    }
    /* SA1 Task_StageWaterTask (priority 0xFFFE) steps currentWaterLevel on odd gStageTime */
    prev_st = (w->stage_time > 0UL) ? (w->stage_time - 1UL) : 0UL;
    if ((prev_st & 1UL) != 0UL) {
        if (p->water_level < b->water_target) {
            p->water_level++;
        } else {
            b->water_draining = 0u;
        }
    }
}

static void b4_sync_uw_rng(SnBossZ4 *b, SnPlayerState *p, const SnEntityWorld *w) {
    /* SA1 player.c:4388 runs at priority 0x3000 (after EggSpider 0x2000): when underwater
     * and (gStageTime % 16) == 0, advances gPseudoRandom once for small air bubble check. */
    if (w->stage_time >= 2UL) {
        sn_u32 prev_st = w->stage_time - 2UL;
        if (b->prev_underwater && ((prev_st & 15UL) == 0UL)) {
            (void)sn_player_pseudo_random(p);
        }
    }
    b->prev_underwater = (sn_u8)(p->water_level > 0 && ((sn_s16)(p->qWorldY >> 8) - 4) >= p->water_level);
}

void sn_boss_z4_step(SnBossZ4 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    if (!act || !act->has_boss || act->zone_id != SN_ZONE_IMZ) {
        return;
    }

    b4_sync_uw_rng(b, p, w);
    b4_step_water_drain(b, p, w);

    if (b->state == SN_B4_DONE) {
        b4_step_icicles(b, p, w, act);
        return;
    }

    b->anim_tick++;

    if (b->state == SN_B4_IDLE) {
        if (p->cam.x >= B4_TRIGGER_X) {
            b->state = SN_B4_INTRO_WAIT;
            b->substate = 0u;
            b->hp = p->easy_mode ? 6u : SN_BOSS_Z4_MAX_HP;
            b->invuln = 0u;
            b->timer = 120u;
            b->icicle_cd = 0u;
            b->qx = SN_Q((sn_s32)B4_OX + 48);
            b->qy = SN_Q((sn_s32)B4_OY + 16);
            b->qtarget_x = b->qx;
            b->qvx = 0;
            b->qvy = 0;
            sn_camera_set_boss_bounds(&p->cam, B4_OY, (sn_s16)(B4_OY + SN_VIRT_H + 32),
                                      (sn_s16)(B4_OX - (SN_VIRT_W + 80)), B4_OX);
            p->qSpeedGround = 0;
            p->cutscene_lock = 1u;
            /* Task_EggSpiderInit (0x2000) runs on the same frame after entities_manager */
        } else {
            return;
        }
    }

    if (b->face_timer > 0u) {
        b->face_timer--;
        if (b->face_timer == 0u && b->state != SN_B4_INTRO_LAUGH && b->hp > 0u) {
            b->egg_face = 0u;
        }
    }

    if (b->state >= SN_B4_INTRO_WAIT && b->state <= SN_B4_INTRO_EXIT) {
        /* Task_EggSpiderInit */
        sn_s16 ex;
        sn_s16 ey;
        sn_s32 qx_next;
        qx_next = b->qx + (sn_s32)b->qvx;
        b->qx = qx_next;
        ex = (sn_s16)(b->qx >> 8);
        ey = (sn_s16)(b->qy >> 8);
        if (b->substate >= 1u) {
            sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_FOCUS_Y | SN_BV_ARENA_Y), ex, (sn_s16)(ey + 44));
        } else {
            sn_camera_set_boss_view((sn_u8)(SN_BV_BIAS_Y_UP | SN_BV_ARENA_Y), 0, 0);
        }
        if (b->invuln > 0u) {
            b->invuln--;
        }
        b4_draw_spider(b, w);

        if (b->substate == 0u) {
            b->timer = (sn_u16)(b->timer - 1u);
            if (b->timer == 0u) {
                sn_bgm_play(SN_BGM_BOSS_1);
                b->qvx = -0x0100;
                b->substate = 1u;
                b->state = SN_B4_INTRO_WALK;
            }
        } else if (b->substate == 1u) {
            if (b->qx <= SN_Q((sn_s32)B4_OX - 120)) {
                b->qx = SN_Q((sn_s32)B4_OX - 120);
                b->qvx = 0;
                b->timer = 60u;
                b->substate = 2u;
                b->state = SN_B4_INTRO_HOLD;
            }
            if (p->cam.shift_y != -96) {
                p->cam.shift_y--;
            }
        } else if (b->substate == 2u) {
            b->timer = (sn_u16)(b->timer - 1u);
            if (b->timer == 0u) {
                b->egg_face = 1u;
                b->face_timer = 37u;
                b->substate = 3u;
                b->state = SN_B4_INTRO_LAUGH;
            }
        } else if (b->substate == 3u) {
            if (b->face_timer == 0u) {
                b->egg_face = 0u;
                b->timer = 60u;
                b->substate = 4u;
                b->state = SN_B4_INTRO_EXIT;
            }
        } else {
            b->timer = (sn_u16)(b->timer - 1u);
            if (b->timer == 0u) {
                p->cam.shift_y = 0;
                p->cutscene_lock = 0u;
                b->substate = 0u;
                b->state = SN_B4_WAIT;
                b->timer = 30u;
            }
        }
        b4_step_icicles(b, p, w, act);
        return;
    } else if (b->state >= SN_B4_WAIT && b->state <= SN_B4_SHAKE) {
        /* sub_8030EE4: battle states 6..9, qy remains Q(1632) throughout */
        sn_s32 qx_next;
        qx_next = b->qx + (sn_s32)b->qvx;
        b->qx = qx_next;

        b4_check_hit(b, p, w);
        if (b->hp == 0u) {
            b4_enter_defeat(b, p, w, act);
            b4_step_icicles(b, p, w, act);
            return;
        }

        if (b->invuln > 0u) {
            b->invuln--;
        }
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP | SN_BV_ARENA_Y), (sn_s16)(b->qx >> 8), 0);
        b4_draw_spider(b, w);

        if (b->icicle_cd > 0u) {
            b->icicle_cd--;
        }

        if (b->substate == 0u) {
            b->timer = (sn_u16)(b->timer - 1u);
            if (b->timer == 0u) {
                sn_u32 rnd;
                sn_u8  idx;
                sn_s32 next_tx;
                rnd = sn_player_pseudo_random(p);
                idx = b4_mod9_u32(rnd);
                next_tx = SN_Q((sn_s32)B4_OX + (sn_s32)k_b4_target_off_x[idx]);
                if (b->qx == next_tx) {
                    idx = (sn_u8)(idx + 5u);
                    if (idx >= 9u) {
                        idx = (sn_u8)(idx - 9u);
                    }
                    next_tx = SN_Q((sn_s32)B4_OX + (sn_s32)k_b4_target_off_x[idx]);
                }
                b->target_idx = idx;
                b->qtarget_x = next_tx;
                b->qvx = (b->qx <= b->qtarget_x) ? 0x0100 : -0x0100;
                b->substate = 1u;
                b->state = SN_B4_WALK;
            }
        } else if (b->substate == 1u) {
            sn_u8 reached = 0u;
            if (b->qvx > 0) {
                if (b->qx > b->qtarget_x) {
                    reached = 1u;
                }
            } else {
                if (b->qx < b->qtarget_x) {
                    reached = 1u;
                }
            }
            if (reached) {
                b->qx = b->qtarget_x;
                b->qvx = 0;
                b->timer = 30u;
                b->substate = 2u;
                b->state = SN_B4_PRE_SHAKE;
            }
        } else if (b->substate == 2u) {
            b->timer = (sn_u16)(b->timer - 1u);
            if (b->timer == 0u) {
                if (b->icicle_cd != 0u) {
                    b->timer = 30u;
                    b->substate = 0u;
                    b->state = SN_B4_WAIT;
                } else {
                    b->timer = 120u;
                    b->substate = 3u;
                    b->state = SN_B4_SHAKE;
                    if (p->dead_timer == 0u) {
                        sn_player_start_shake(p, 0x0400, 0, 0x0100, 120, SN_SHAKE_VERT);
                    }
                }
            }
        } else {
            b->timer = (sn_u16)(b->timer - 1u);
            if (b->timer == 0u) {
                b->timer = 30u;
                b->icicle_cd = 120u;
                b->substate = 0u;
                b->state = SN_B4_WAIT;
            } else {
                sn_u8 hits;
                sn_u8 mod;
                hits = (b->hp <= SN_BOSS_Z4_MAX_HP) ? (sn_u8)(SN_BOSS_Z4_MAX_HP - b->hp) : 7u;
                mod = k_b4_icicle_mod[(hits < 8u) ? hits : 7u];
                if (b4_is_mult_u16(b->timer, mod) && p->dead_timer == 0u) {
                    b4_spawn_icicle(b, p);
                    sn_sfx_play(SN_SFX_BOSS_SLAM);
                }
            }
        }
        b4_step_icicles(b, p, w, act);
        return;
    } else if (b->state == SN_B4_DEFEAT_FALL) {
        /* Task_8031480 */
        b4_step_defeat_fall(b, p, w, act);
        b4_step_icicles(b, p, w, act);
        return;
    } else if (b->state == SN_B4_EXPLODE) {
        /* sub_803170C */
        sn_s16 wx;
        sn_s16 wy;
        wx = (sn_s16)(b->qx >> 8);
        wy = (sn_s16)(b->qy >> 8);
        if (b->timer > 300u) {
            b->timer = (sn_u16)(b->timer + 1u);
            sn_entities_spawn_post_eggmobile(w, wx, (sn_s16)(wy + 40));
            sn_entities_spawn_boss_capsule(w, wx, wy);
            /* sn_entities_step already ran earlier this frame; advance 1st tick to match SA1 task order */
            w->pb_egg_timer = 1u;
            w->pb_cap_qvy = 0x07F0;
            w->pb_cap_oy = 7;
            sn_bgm_play(act->bgm_id);
            b->state = SN_B4_DONE;
            b4_step_icicles(b, p, w, act);
            return;
        }
        b->timer = (sn_u16)(b->timer + 1u);
        if ((b->timer & 7u) == 0u) {
            b4_spawn_defeat_burst(w, p, wx, wy);
        }
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP | SN_BV_ARENA_Y), wx, 0);
        b4_draw_spider(b, w);
        b4_step_icicles(b, p, w, act);
        return;
    }
}

void sn_boss_z4_get_scr2_view(const SnBossZ4 *b, SnBossScr2View *out) {
    sn_u8 flash_hide;
    sn_u8 frame;
    if (!out) {
        return;
    }
    if (!b || b->state < SN_B4_INTRO_WAIT || b->state > SN_B4_EXPLODE) {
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
    if (b->state == SN_B4_DEFEAT_FALL || b->state == SN_B4_EXPLODE) {
        frame = 3u;
    } else if (b->state == SN_B4_SHAKE) {
        frame = 2u;
    } else if (b->qvx != 0 && ((b->anim_tick >> 3) & 1u)) {
        frame = 1u;
    } else {
        frame = 0u;
    }
    flash_hide = (sn_u8)(b->hp > 0u && b->invuln > 0u && ((b->invuln & 2u) == 0u));
    out->wx = (sn_s16)(b->qx >> 8);
    out->wy = (sn_s16)(b->qy >> 8);
    out->boss_id = (sn_u8)SN_BOSS_SCR2_Z4;
    out->frame = frame;
    out->hflip = 0u;
    out->vflip = 0u;
    out->visible = flash_hide ? 0u : 1u;
    out->active = 1u;
}
