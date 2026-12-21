#include "sn_boss_z4.h"
#include "sn_math.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 4 Boss: Egg Spider (Ice Mountain Zone Act 2).
 * Lifted from GBA SA1 Europe (sa2-main/src/game/sa1/stage/enemies/boss_4_egg_spider.c)
 * with extracted K2GE Egg Spider, Eggman, and Icicle sprites (no placeholders).
 *   - MapEntity origin: (8816, 1616), water_level=1664, floor=1792.
 *   - Spawns when virtual 240x160 camera enters region 34 (cam.x >= 8448).
 *   - Bosses_SetCamBounds(1616, 1808, 8496, 8816), 8 HP, 120f invuln, ceiling patrol + icicle drop.
 */

/* Extracted from SA1 Europe ROM 0x084ACEB4 (icicle spawn interval per hit count 0..7) */
static const sn_u8 k_b4_icicle_mod[8] = { 59u, 59u, 59u, 59u, 39u, 39u, 39u, 29u };

/* Extracted from SA1 Europe ROM 0x084ACEC6 (9 ceiling target X offsets relative to origin 8816) */
static const sn_s16 k_b4_target_off_x[9] = { -288, -256, -224, -192, -160, -128, -96, -64, -32 };

void sn_boss_z4_init(SnBossZ4 *b, const SnActDesc *act) {
    sn_u8 i;
    sn_s16 ox = act ? act->boss_spawn_x : 8816;
    sn_s16 oy = act ? act->boss_cam_y : 1616;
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
    b->qx = SN_Q((sn_s32)ox + 48);
    b->qy = SN_Q((sn_s32)oy + 16);
    b->qtarget_x = b->qx;
    b->qvx = 0;
    b->qvy = 0;
    for (i = 0u; i < SN_B4_MAX_ICICLES; ++i) {
        b->ic_active[i] = 0u;
        b->ic_x[i] = 0;
        b->ic_qy[i] = 0;
        b->ic_qvy[i] = 0;
        b->ic_acc[i] = 10;
    }
}

static void b4_spawn_icicle(SnBossZ4 *b, sn_s16 ox, sn_s16 oy) {
    sn_u8 i;
    for (i = 0u; i < SN_B4_MAX_ICICLES; ++i) {
        if (!b->ic_active[i]) {
            sn_u8 r7 = (sn_u8)(((b->anim_tick * 5u) + (i * 7u)) & 15u);
            sn_s16 rel_x = (sn_s16)(0 - (sn_s16)(((sn_u16)r7 * 20u) + 10u));
            b->ic_active[i] = 1u;
            b->ic_x[i] = (sn_s16)(ox + rel_x);
            b->ic_qy[i] = SN_Q((sn_s32)oy - 32);
            b->ic_qvy[i] = 0;
            b->ic_acc[i] = (sn_s16)(((b->anim_tick + i * 3u) & 15u) + 10u);
            return;
        }
    }
}

static sn_s16 s_b4_view_x;
static sn_s16 s_b4_view_y;

static void b4_step_icicles(SnBossZ4 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 oy = act->boss_cam_y;
    sn_s16 fy = act->boss_floor_y;
    sn_s16 max_stand_y = (sn_s16)(fy + 16);
    sn_s16 water_y = (p->water_level > 0) ? p->water_level : act->water_level;
    sn_u8  k;
    sn_u8  rot = (sn_u8)(b->anim_tick & 1u);
    sn_u8  stood_on_icicle = 0u;

    sn_camera_get_active_view(&s_b4_view_x, &s_b4_view_y);

    for (k = 0u; k < SN_B4_MAX_ICICLES; ++k) {
        sn_u8  i = (sn_u8)(k ^ rot);
        sn_s16 ix;
        sn_s16 iy;
        sn_s32 step_y;
        sn_u8  in_water;

        if (!b->ic_active[i]) {
            continue;
        }
        iy = (sn_s16)(b->ic_qy[i] >> 8);
        if ((sn_s16)(iy - 17) < water_y) {
            in_water = 0u;
            b->ic_qvy[i] += (sn_s32)b->ic_acc[i];
            b->ic_qy[i] += b->ic_qvy[i];
        } else {
            in_water = 1u;
            if (b->hp == 0u) {
                b->ic_qvy[i] += (sn_s32)b->ic_acc[i];
            } else {
                b->ic_qvy[i] += (sn_s32)(b->ic_acc[i] >> 3);
            }
            step_y = b->ic_qvy[i] >> 3;
            b->ic_qy[i] += step_y;
        }

        if (b->ic_qy[i] > SN_Q((sn_s32)oy + 208)) {
            b->ic_active[i] = 0u;
            continue;
        }

        ix = b->ic_x[i];
        iy = (sn_s16)(b->ic_qy[i] >> 8);
        /* Draw 16x24 icicle (dy=-12..+12) shifted -5 so visual top aligns with SA1 hitbox[0].top (-17);
         * cull outside 160px active view (when set) so off-screen icicles do not waste prio OAM. */
        if (s_b4_view_x == 0 || (ix >= (sn_s16)(s_b4_view_x - 16) && ix <= (sn_s16)(s_b4_view_x + SN_VIEW_W + 16))) {
            sn_entities_add_draw(w, ix, (sn_s16)(iy - 5), OBJ_SPR_BOSS4_ICICLE, 0u);
        }

        /* SA1 Coll_Player_PlatformCrumbling + anim_0630 HITBOX(0, -12, -17, 11, 6) + sub_8031AB4 */
        if (in_water && !stood_on_icicle && iy <= max_stand_y && !p->ia_override && (!p->in_air || p->qSpeedAirY >= 0)) {
            sn_s16 off_x = (sn_s16)(p->off_x ? p->off_x : 6);
            sn_s16 off_y = (sn_s16)(p->off_y ? p->off_y : 14);
            sn_s16 dx = (sn_s16)(px - ix);
            sn_s16 dy = (sn_s16)(py - iy);
            if (dx >= (sn_s16)(-12 - off_x) && dx <= (sn_s16)(11 + off_x) &&
                dy >= (sn_s16)(-17 - off_y - 2) && dy <= (sn_s16)(6 + off_y)) {
                if (p->in_air) {
                    p->qSpeedGround = p->qSpeedAirX;
                    p->qSpeedAirY = 0;
                    p->in_air = 0u;
                    p->jumping = 0u;
                    p->spring_state = 0u;
                    p->rolling = 0u;
                    p->hurt_air = 0u;
                    p->airdash_used = 0u;
                    p->enemy_chain = 0u;
                    /* SA1 sub_8021BE0: restore standing hitbox offsets on landing */
                    p->off_x = 6;
                    p->off_y = 14;
                    off_y = 14;
                }
                p->qWorldY = (b->ic_qy[i] - SN_Q((sn_s32)17 + (sn_s32)off_y)) + SN_Q(1);
                p->on_platform = 2u;
                p->rotation = 0u;
                p->ground_mode = 0u;
                stood_on_icicle = 1u;
            }
        } else if (!in_water && b->hp > 0u && p->invuln_timer == 0u && p->invinc_timer == 0u && p->dead_timer == 0u) {
            sn_s16 dx = (sn_s16)(px - ix);
            sn_s16 dy = (sn_s16)(py - (iy + 5));
            if (dx >= -10 && dx <= 10 && dy >= -10 && dy <= 10) {
                sn_entities_hurt_player(w, p, ix);
            }
        }
    }

    if (p->on_platform == 2u && !stood_on_icicle && !p->ia_override) {
        p->on_platform = 0u;
        p->in_air = 1u;
    }
}

static void b4_draw_spider(const SnBossZ4 *b, SnEntityWorld *w) {
    sn_s16 ex = (sn_s16)(b->qx >> 8);
    sn_s16 ey = (sn_s16)(b->qy >> 8);
    sn_u8  flash_hide = (sn_u8)(b->invuln > 0u && ((b->invuln >> 1) & 1u));
    sn_u8  body_spr;
    sn_u8  face_spr = OBJ_SPR_BOSS4_EGGMAN;

    if (flash_hide) {
        return;
    }
    if (b->state == SN_B4_DEFEAT_FALL || b->state == SN_B4_EXPLODE) {
        body_spr = OBJ_SPR_BOSS4_BODY;
    } else if (b->state == SN_B4_SHAKE) {
        body_spr = OBJ_SPR_BOSS4_SHAKE;
    } else if (b->qvx != 0 && ((b->anim_tick >> 3) & 1u)) {
        body_spr = OBJ_SPR_BOSS4_WALK1;
    } else {
        body_spr = OBJ_SPR_BOSS4_WALK0;
    }
    if (b->egg_face == 2u) {
        face_spr = OBJ_SPR_BOSS4_EGG_HURT;
    } else if (b->egg_face == 1u) {
        face_spr = OBJ_SPR_BOSS4_EGG_LAUGH;
    }
    /* Emit Eggman face before spider body so lower K2GE OAM index draws Eggman in front (SA1 OAM 21 vs 22) */
    sn_entities_add_draw(w, ex, (sn_s16)(ey - 6), face_spr, 0u);
    sn_entities_add_draw(w, ex, ey, body_spr, 0u);
}

static void b4_check_hit(SnBossZ4 *b, SnPlayerState *p, SnEntityWorld *w) {
    sn_s16 ex = (sn_s16)(b->qx >> 8);
    sn_s16 ey = (sn_s16)(b->qy >> 8);
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 dx = (sn_s16)(px - ex);
    sn_s16 dy = (sn_s16)(py - ey);

    if (b->invuln > 0u || dx < -22 || dx > 22 || dy < -20 || dy > 24) {
        return;
    }
    if (sn_player_is_attacking(p) || p->invinc_timer > 0u) {
        if (b->hp > 0u) {
            b->hp--;
        }
        b->invuln = 120u;
        b->egg_face = 2u;
        b->face_timer = 36u;
        p->qSpeedAirY = (sn_s16)(dy <= 0 ? -0x0380 : 0x0280);
        p->qSpeedAirX = (sn_s16)(dx < 0 ? -0x0200 : 0x0200);
        p->in_air = 1u;
        sn_entities_spawn_particle(w, ex, ey, OBJ_SPR_EXPLOSION, 16u);
        if (b->hp == 0u) {
            sn_player_add_score(p, 1000u);
            b->state = SN_B4_DEFEAT_FALL;
            b->timer = 0u;
            b->qvx = 0;
            b->qvy = 0;
            b->egg_face = 2u;
            p->water_level = (sn_s16)(p->water_level + SN_VIRT_H);
            sn_bgm_play(SN_BGM_BOSS_CLEAR);
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
        } else {
            sn_sfx_play(SN_SFX_BOSS_HIT);
        }
    } else if (p->invuln_timer == 0u && p->invinc_timer == 0u && p->dead_timer == 0u) {
        sn_entities_hurt_player(w, p, ex);
        b->egg_face = 1u;
        b->face_timer = 36u;
    }
}

void sn_boss_z4_step(SnBossZ4 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 ox;
    sn_s16 oy;
    sn_s16 fy;
    sn_s16 px;

    if (!act || !act->has_boss || act->zone_id != SN_ZONE_IMZ || b->state == SN_B4_DONE) {
        return;
    }

    b->anim_tick++;
    ox = act->boss_spawn_x; /* 8816 */
    oy = act->boss_cam_y;   /* 1616 */
    fy = act->boss_floor_y; /* 1792 */
    px = (sn_s16)(p->qWorldX >> 8);

    if (b->state == SN_B4_IDLE) {
        /* SA1 entities_manager spawns region-34 EggSpider (x=8816) once cam.x >= 8448 (33*256) */
        if (p->cam.x >= act->boss_trigger_x) {
            b->state = SN_B4_INTRO;
            b->substate = 0u;
            b->timer = 119u;
            b->icicle_cd = 0u;
            b->qx = SN_Q((sn_s32)ox + 48);
            b->qy = SN_Q((sn_s32)oy + 16);
            b->qvx = 0;
            b->qvy = 0;
            /* SA1 CreateEntity_EggSpider: Bosses_SetCamBounds(1616, 1808, 8496, 8816) */
            sn_camera_set_boss_bounds(&p->cam, oy, (sn_s16)(oy + SN_VIRT_H + 32), (sn_s16)(ox - (SN_VIRT_W + 80)), ox);
            p->qSpeedGround = 0;
            p->qSpeedAirX = 0;
            p->cutscene_lock = 1u;
            p->air_timer = 0u;
            sn_bgm_play(SN_BGM_BOSS_INTRO);
        }
        return;
    }

    if (b->invuln > 0u) {
        b->invuln--;
    }
    if (b->face_timer > 0u) {
        b->face_timer--;
        if (b->face_timer == 0u && b->hp > 0u) {
            b->egg_face = 0u;
        }
    }

    if (b->state == SN_B4_INTRO) {
        /* SA1 Task_EggSpiderInit: 120f wait -> walk to -120 while shiftY -> -96 -> laugh -> fight */
        sn_s16 ex;
        sn_s16 ey;
        b->qx += (sn_s32)b->qvx;
        b->qy += (sn_s32)b->qvy;
        ex = (sn_s16)(b->qx >> 8);
        ey = (sn_s16)(b->qy >> 8);
        if (b->substate >= 1u) {
            sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_FOCUS_Y | SN_BV_ARENA_Y), ex, (sn_s16)(ey + 44));
        } else {
            sn_camera_set_boss_view((sn_u8)(SN_BV_BIAS_Y_UP | SN_BV_ARENA_Y), 0, 0);
        }
        b4_draw_spider(b, w);
        if (b->substate == 0u) {
            if (b->timer > 0u) {
                b->timer--;
            }
            if (b->timer == 0u) {
                b->qvx = -0x0100;
                b->substate = 1u;
            }
        } else if (b->substate == 1u) {
            if (b->qx <= SN_Q((sn_s32)ox - 120)) {
                b->qx = SN_Q((sn_s32)ox - 120);
                b->qvx = 0;
                b->timer = 60u;
                b->substate = 2u;
            }
            if (p->cam.shift_y != -96) {
                p->cam.shift_y--;
            }
        } else if (b->substate == 2u) {
            if (b->timer > 0u) {
                b->timer--;
            }
            if (b->timer == 0u) {
                b->egg_face = 1u;
                b->timer = 36u;
                b->substate = 3u;
            }
        } else if (b->substate == 3u) {
            if (b->timer > 0u) {
                b->timer--;
            }
            if (b->timer == 0u) {
                b->egg_face = 0u;
                b->timer = 60u;
                b->substate = 4u;
            }
        } else {
            /* Descend smoothly to NGPC battle patrol Y (oy+78=1694) so Egg Spider is visible on 120px screen */
            if (b->qy < SN_Q((sn_s32)oy + 78)) {
                b->qy += 0x0100;
                if (b->qy > SN_Q((sn_s32)oy + 78)) {
                    b->qy = SN_Q((sn_s32)oy + 78);
                }
            }
            if (b->timer > 0u) {
                b->timer--;
            }
            if (b->timer == 0u) {
                b->qy = SN_Q((sn_s32)oy + 78);
                p->cam.shift_y = 0;
                p->cutscene_lock = 0u;
                p->air_timer = 0u;
                b->state = SN_B4_WAIT;
                b->timer = 30u;
                sn_bgm_play(SN_BGM_BOSS_1);
            }
        }
        b4_step_icicles(b, p, w, act);
        return;
    } else if (b->state == SN_B4_WAIT) {
        if (b->qy < SN_Q((sn_s32)oy + 78)) {
            b->qy = SN_Q((sn_s32)oy + 78);
        }
        if (b->icicle_cd > 0u) {
            b->icicle_cd--;
        }
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP | SN_BV_ARENA_Y), (sn_s16)(b->qx >> 8), 0);
        b4_draw_spider(b, w);
        b4_check_hit(b, p, w);
        b4_step_icicles(b, p, w, act);
        if (b->state != SN_B4_WAIT) {
            return;
        }
        if (b->timer > 0u) {
            b->timer--;
        }
        if (b->timer == 0u) {
            sn_u8 idx = (sn_u8)((b->target_idx + 3u) % 9u);
            sn_s32 next_tx = SN_Q((sn_s32)ox + (sn_s32)k_b4_target_off_x[idx]);
            if (next_tx == b->qx) {
                idx = (sn_u8)((idx + 5u) % 9u);
                next_tx = SN_Q((sn_s32)ox + (sn_s32)k_b4_target_off_x[idx]);
            }
            b->target_idx = idx;
            b->qtarget_x = next_tx;
            b->qvx = (b->qx <= b->qtarget_x) ? 0x0100 : -0x0100;
            b->state = SN_B4_WALK;
        }
        return;
    } else if (b->state == SN_B4_WALK) {
        if (b->qy < SN_Q((sn_s32)oy + 78)) {
            b->qy = SN_Q((sn_s32)oy + 78);
        }
        if (b->icicle_cd > 0u) {
            b->icicle_cd--;
        }
        b->qx += (sn_s32)b->qvx;
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP | SN_BV_ARENA_Y), (sn_s16)(b->qx >> 8), 0);
        b4_draw_spider(b, w);
        b4_check_hit(b, p, w);
        b4_step_icicles(b, p, w, act);
        if (b->state != SN_B4_WALK) {
            return;
        }
        if ((b->qvx > 0 && b->qx > b->qtarget_x) || (b->qvx < 0 && b->qx < b->qtarget_x)) {
            b->qx = b->qtarget_x;
            b->qvx = 0;
            b->timer = 30u;
            b->state = SN_B4_PRE_SHAKE;
        }
        return;
    } else if (b->state == SN_B4_PRE_SHAKE) {
        if (b->qy < SN_Q((sn_s32)oy + 78)) {
            b->qy = SN_Q((sn_s32)oy + 78);
        }
        if (b->icicle_cd > 0u) {
            b->icicle_cd--;
        }
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP | SN_BV_ARENA_Y), (sn_s16)(b->qx >> 8), 0);
        b4_draw_spider(b, w);
        b4_check_hit(b, p, w);
        b4_step_icicles(b, p, w, act);
        if (b->state != SN_B4_PRE_SHAKE) {
            return;
        }
        if (b->timer > 0u) {
            b->timer--;
        }
        if (b->timer == 0u) {
            if (b->icicle_cd != 0u) {
                b->timer = 30u;
                b->state = SN_B4_WAIT;
            } else {
                b->timer = 120u;
                b->state = SN_B4_SHAKE;
                sn_sfx_play(SN_SFX_BOSS_SLAM);
            }
        }
        return;
    } else if (b->state == SN_B4_SHAKE) {
        if (b->qy < SN_Q((sn_s32)oy + 78)) {
            b->qy = SN_Q((sn_s32)oy + 78);
        }
        if (b->icicle_cd > 0u) {
            b->icicle_cd--;
        }
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP | SN_BV_ARENA_Y), (sn_s16)(b->qx >> 8), 0);
        b4_draw_spider(b, w);
        b4_check_hit(b, p, w);
        b4_step_icicles(b, p, w, act);
        if (b->state != SN_B4_SHAKE) {
            return;
        }
        if (b->timer > 0u) {
            b->timer--;
        }
        if (b->timer == 0u) {
            b->timer = 30u;
            b->icicle_cd = 120u;
            b->state = SN_B4_WAIT;
        } else {
            sn_u8 hits = (b->hp <= SN_BOSS_Z4_MAX_HP) ? (sn_u8)(SN_BOSS_Z4_MAX_HP - b->hp) : 7u;
            sn_u8 mod = k_b4_icicle_mod[(hits < 8u) ? hits : 7u];
            if ((b->timer % mod) == 0u && p->dead_timer == 0u) {
                b4_spawn_icicle(b, ox, oy);
                sn_sfx_play(SN_SFX_BOSS_SLAM);
            }
        }
        return;
    } else if (b->state == SN_B4_DEFEAT_FALL) {
        /* SA1 Task_8031480: legs blown off, body falls slowly with explosions until floor */
        b->qvy = (sn_s16)(b->qvy + 2);
        b->qy += (sn_s32)b->qvy;
        b->timer++;
        if ((b->timer & 7u) == 0u) {
            sn_s16 ex_off = (sn_s16)(((b->timer * 13u) & 31u) - 16);
            sn_s16 ey_off = (sn_s16)(((b->timer * 7u) & 23u) - 12);
            sn_entities_spawn_particle(w, (sn_s16)((b->qx >> 8) + ex_off), (sn_s16)((b->qy >> 8) + ey_off), OBJ_SPR_EXPLOSION, 16u);
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
        }
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP | SN_BV_ARENA_Y), (sn_s16)(b->qx >> 8), 0);
        b4_draw_spider(b, w);
        b4_step_icicles(b, p, w, act);
        if (b->timer > 120u && (sn_s16)(b->qy >> 8) >= (sn_s16)(fy - 28)) {
            b->qy = SN_Q((sn_s32)fy - 28);
            b->qvy = 0;
            b->state = SN_B4_EXPLODE;
        }
        return;
    } else if (b->state == SN_B4_EXPLODE) {
        /* SA1 sub_803170C: explode until timer > 300 then drop Boss Capsule */
        b->timer++;
        if ((b->timer & 7u) == 0u) {
            sn_s16 ex_off = (sn_s16)(((b->timer * 13u) & 31u) - 16);
            sn_s16 ey_off = (sn_s16)(((b->timer * 7u) & 23u) - 12);
            sn_entities_spawn_particle(w, (sn_s16)((b->qx >> 8) + ex_off), (sn_s16)((b->qy >> 8) + ey_off), OBJ_SPR_EXPLOSION, 16u);
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
        }
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP | SN_BV_ARENA_Y), (sn_s16)(b->qx >> 8), 0);
        if ((b->timer & 2u) == 0u) {
            b4_draw_spider(b, w);
        }
        b4_step_icicles(b, p, w, act);
        if (b->timer > 300u) {
            b->state = SN_B4_CAPSULE_DROP;
            b->qx = SN_Q((sn_s32)ox - 120);
            b->qy = SN_Q((sn_s32)oy + 8);
        }
        return;
    } else if (b->state == SN_B4_CAPSULE_DROP) {
        b4_step_icicles(b, p, w, act);
        b->qy += SN_Q(3);
        if ((sn_s16)(b->qy >> 8) >= fy) {
            b->qy = SN_Q(fy);
            b->state = SN_B4_CAPSULE_WAIT;
            sn_sfx_play(SN_SFX_BOSS_SLAM);
        }
        sn_entities_add_draw(w, (sn_s16)(b->qx >> 8), (sn_s16)(b->qy >> 8), OBJ_SPR_CAPSULE, 0u);
        sn_entities_add_draw(w, (sn_s16)(b->qx >> 8), (sn_s16)((b->qy >> 8) - 24), OBJ_SPR_CAPSULE_BTN, 0u);
        return;
    } else if (b->state == SN_B4_CAPSULE_WAIT) {
        sn_s16 cap_x = (sn_s16)(b->qx >> 8);
        sn_s16 cap_y = (sn_s16)(b->qy >> 8);
        sn_s16 dx = (sn_s16)(px - cap_x);
        sn_s16 dy = (sn_s16)((sn_s16)(p->qWorldY >> 8) - (cap_y - 18));
        b4_step_icicles(b, p, w, act);
        sn_entities_add_draw(w, cap_x, cap_y, OBJ_SPR_CAPSULE, 0u);
        sn_entities_add_draw(w, cap_x, (sn_s16)(cap_y - 24), OBJ_SPR_CAPSULE_BTN, 0u);
        if (dx >= -24 && dx <= 24 && dy >= -26 && dy <= 24) {
            b->state = SN_B4_DONE;
            p->act_cleared = 1u;
            p->qSpeedAirY = -0x0400;
            sn_entities_spawn_particle(w, cap_x, (sn_s16)(cap_y - 20), OBJ_SPR_EXPLOSION, 16u);
            sn_sfx_play(SN_SFX_GOAL_CLEAR);
        }
        return;
    }
}
