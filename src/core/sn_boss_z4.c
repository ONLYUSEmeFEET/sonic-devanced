#include "sn_boss_z4.h"
#include "sn_math.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 4 Boss: Egg Spider (Ice Mountain Zone Act 2).
 * PROTOTYPE_STUB: awaiting sonicnhost --ab-verify lift and retail Egg Spider sprite extraction.
 *   - 8 HP, arena chamber x=8656..8816, floor y=1792, 160x120 LetterBox cam y=1688.
 *   - Placeholder Boss 3 / platform sprites and simplified icicle/lunge loop.
 */

void sn_boss_z4_init(SnBossZ4 *b, const SnActDesc *act) {
    sn_u8 i;
    b->state = SN_B4_IDLE;
    b->hp = SN_BOSS_Z4_MAX_HP;
    b->invuln = 0u;
    b->timer = 0u;
    b->egg_face = 0u;
    b->face_timer = 0u;
    b->facing_left = 1u;
    b->anim_tick = 0u;
    b->swing_phase = 0u;
    b->qx = SN_Q(act ? act->boss_spawn_x : 8736);
    b->qy = SN_Q(act ? (sn_s16)(act->boss_cam_y - 16) : 1672);
    b->qvx = 0;
    b->qvy = 0;
    for (i = 0u; i < SN_B4_MAX_ICICLES; ++i) {
        b->ic_active[i] = 0u;
        b->ic_x[i] = 0;
        b->ic_y[i] = 0;
        b->ic_vy[i] = 0;
        b->ic_timer[i] = 0u;
    }
}

static void b4_spawn_icicle(SnBossZ4 *b, sn_s16 x, sn_s16 y) {
    sn_u8 i;
    for (i = 0u; i < SN_B4_MAX_ICICLES; ++i) {
        if (!b->ic_active[i]) {
            b->ic_active[i] = 1u;
            b->ic_x[i] = x;
            b->ic_y[i] = y;
            b->ic_vy[i] = 0x0080;
            b->ic_timer[i] = 220u;
            return;
        }
    }
}

static void b4_step_icicles(SnBossZ4 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 hover_y = (sn_s16)(act->boss_floor_y - 36);
    sn_u8 i;

    for (i = 0u; i < SN_B4_MAX_ICICLES; ++i) {
        sn_s16 ix;
        sn_s16 iy;
        if (!b->ic_active[i]) {
            continue;
        }
        if (b->ic_timer[i] == 0u) {
            b->ic_active[i] = 0u;
            continue;
        }
        b->ic_timer[i]--;

        /* Sink smoothly to hover_y in the underwater chamber so Sonic can ride it */
        if (b->ic_y[i] < hover_y) {
            b->ic_y[i] = (sn_s16)(b->ic_y[i] + 1);
        }
        ix = b->ic_x[i];
        iy = b->ic_y[i];
        sn_entities_add_draw(w, ix, iy, OBJ_SPR_PLATFORM, 0u);

        if (!p->ia_override && (!p->in_air || p->qSpeedAirY >= 0)) {
            sn_s16 dx = (sn_s16)(px - ix);
            sn_s16 dy = (sn_s16)(py - iy);
            if (dx >= -18 && dx <= 18 && dy >= -22 && dy <= -2) {
                p->qWorldY = SN_Q(iy - 16);
                if (p->in_air) {
                    p->qSpeedGround = p->qSpeedAirX;
                    p->qSpeedAirY = 0;
                    p->in_air = 0u;
                    p->jumping = 0u;
                    p->spring_state = 0u;
                    p->rolling = 0u;
                    p->hurt_air = 0u;
                }
                p->on_platform = 1u;
                p->rotation = 0u;
                p->ground_mode = 0u;
            }
        }
    }
}

static void b4_draw_spider(const SnBossZ4 *b, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 ex = (sn_s16)(b->qx >> 8);
    sn_s16 ey = (sn_s16)(b->qy >> 8);
    sn_u8  flash_hide = (sn_u8)(b->invuln > 0u && ((b->invuln >> 1) & 1u));
    sn_u8  face_spr = OBJ_SPR_BOSS3_EGGMAN;
    (void)act;

    if (flash_hide) {
        return;
    }
    if (b->egg_face == 2u) face_spr = OBJ_SPR_BOSS3_EGG_HURT;
    else if (b->egg_face == 1u) face_spr = OBJ_SPR_BOSS3_EGG_LAUGH;

    sn_entities_add_draw(w, ex, ey, OBJ_SPR_BOSS3_MOBILE, b->facing_left ? 0u : 1u);
    sn_entities_add_draw(w, ex, (sn_s16)(ey - 10), face_spr, b->facing_left ? 0u : 1u);
}

static void b4_check_hit(SnBossZ4 *b, SnPlayerState *p, SnEntityWorld *w) {
    sn_s16 ex = (sn_s16)(b->qx >> 8);
    sn_s16 ey = (sn_s16)(b->qy >> 8);
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 dx = (sn_s16)(px - ex);
    sn_s16 dy = (sn_s16)(py - ey);

    if (dx < -20 || dx > 20 || dy < -20 || dy > 20) {
        return;
    }
    if (sn_player_is_attacking(p) || p->invinc_timer > 0u) {
        if (b->invuln == 0u) {
            if (b->hp > 0u) {
                b->hp--;
            }
            b->invuln = 34u;
            b->egg_face = 2u;
            b->face_timer = 32u;
            p->qSpeedAirY = (sn_s16)(dy <= 0 ? -0x0400 : 0x0300);
            p->qSpeedAirX = (sn_s16)(dx < 0 ? -0x0280 : 0x0280);
            p->in_air = 1u;
            sn_entities_spawn_particle(w, ex, ey, OBJ_SPR_EXPLOSION, 16u);
            if (b->hp == 0u) {
                sn_player_add_score(p, 1000u);
                b->state = SN_B4_EXPLODE;
                b->timer = 76u;
                sn_bgm_play(SN_BGM_BOSS_CLEAR);
                sn_sfx_play(SN_SFX_BOSS_EXPLODE);
            } else {
                sn_sfx_play(SN_SFX_BOSS_HIT);
            }
        }
    } else if (p->invuln_timer == 0u && p->invinc_timer == 0u && p->dead_timer == 0u) {
        sn_entities_hurt_player(w, p, ex);
        b->egg_face = 1u;
        b->face_timer = 36u;
    }
}

void sn_boss_z4_step(SnBossZ4 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 px;
    sn_s16 cx;
    sn_s16 cy;
    sn_s16 fy;

    if (!act || !act->has_boss || act->zone_id != SN_ZONE_IMZ || b->state == SN_B4_DONE) {
        return;
    }

    b->anim_tick++;
    px = (sn_s16)(p->qWorldX >> 8);
    cx = act->boss_cam_x;
    cy = act->boss_cam_y;
    fy = act->boss_floor_y;

    if (b->state == SN_B4_IDLE) {
        if (px >= (sn_s16)(act->boss_trigger_x - 24)) {
            b->state = SN_B4_INTRO_DESCEND;
            b->timer = 44u;
            b->qx = SN_Q(act->boss_spawn_x);
            b->qy = SN_Q((sn_s16)(cy - 12));
            sn_bgm_play(SN_BGM_BOSS_INTRO);
        }
        return;
    }

    /* Reset cleanly if Sonic died or retreated before locking the boss chamber */
    if (b->state < SN_B4_EXPLODE && !p->cam_lock_active &&
        (p->dead_timer > 0u || px < (sn_s16)(act->boss_trigger_x - 96))) {
        sn_boss_z4_init(b, act);
        sn_bgm_play(act->bgm_id);
        return;
    }

    if (!p->cam_lock_active && px >= (sn_s16)(cx + 12)) {
        p->cam_lock_active = 1u;
        p->cam_lock_x = cx;
        p->cam_lock_y = cy;
    }

    if (b->invuln > 0u) b->invuln--;
    if (b->face_timer > 0u) {
        b->face_timer--;
        if (b->face_timer == 0u) b->egg_face = 0u;
    }

    b4_step_icicles(b, p, w, act);

    switch (b->state) {
        case SN_B4_INTRO_DESCEND:
            if (!p->cam_lock_active) {
                return;
            }
            b->qy += 0x0100;
            b4_draw_spider(b, w, act);
            if ((sn_s16)(b->qy >> 8) >= (sn_s16)(cy + 34)) {
                b->qy = SN_Q((sn_s16)(cy + 34));
                b->state = SN_B4_SWING;
                b->timer = 90u;
                b->swing_phase = 0u;
                b->egg_face = 1u;
                b->face_timer = 40u;
                sn_bgm_play(SN_BGM_BOSS_1);
                b4_spawn_icicle(b, (sn_s16)(cx + 48), (sn_s16)(cy + 16));
                b4_spawn_icicle(b, (sn_s16)(cx + 112), (sn_s16)(cy + 16));
            }
            break;

        case SN_B4_SWING: {
            sn_s16 target_x;
            sn_s16 target_y;
            b->swing_phase = (sn_u8)(b->swing_phase + (b->hp <= 3u ? 4u : 2u));
            target_x = (sn_s16)(cx + 80 + ((sn_s32)SN_SIN_24_8(b->swing_phase) * 52 >> 8));
            target_y = (sn_s16)(cy + 36 + ((sn_s32)SN_COS_24_8((sn_u8)(b->swing_phase << 1)) * 10 >> 8));
            b->facing_left = (sn_u8)(px < target_x ? 1u : 0u);
            b->qx = SN_Q(target_x);
            b->qy = SN_Q(target_y);
            b4_draw_spider(b, w, act);
            b4_check_hit(b, p, w);
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->state = SN_B4_DROP_ATTACK;
                b->qvy = (sn_s16)(b->hp <= 3u ? 0x0240 : 0x01C0);
                sn_sfx_play(SN_SFX_BOSS_SLAM);
            }
            break;
        }

        case SN_B4_DROP_ATTACK:
            b->qy += b->qvy;
            b4_draw_spider(b, w, act);
            b4_check_hit(b, p, w);
            if ((sn_s16)(b->qy >> 8) >= (sn_s16)(fy - 22)) {
                b->qy = SN_Q((sn_s16)(fy - 22));
                b->state = SN_B4_RETRACT;
                b->timer = 24u;
                sn_sfx_play(SN_SFX_BOSS_SLAM);
                b4_spawn_icicle(b, (sn_s16)(cx + ((b->anim_tick & 32u) ? 44 : 116)), (sn_s16)(cy + 14));
            }
            break;

        case SN_B4_RETRACT:
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->qy -= 0x0180;
                if ((sn_s16)(b->qy >> 8) <= (sn_s16)(cy + 36)) {
                    b->qy = SN_Q((sn_s16)(cy + 36));
                    b->state = SN_B4_SWING;
                    b->timer = (sn_u8)(b->hp <= 3u ? 65u : 95u);
                }
            }
            b4_draw_spider(b, w, act);
            b4_check_hit(b, p, w);
            break;

        case SN_B4_EXPLODE:
            if ((b->timer & 7u) == 0u) {
                sn_s16 ox = (sn_s16)(((b->timer * 13u) & 31u) - 16);
                sn_s16 oy = (sn_s16)(((b->timer * 7u) & 23u) - 12);
                sn_entities_spawn_particle(w, (sn_s16)((b->qx >> 8) + ox), (sn_s16)((b->qy >> 8) + oy), OBJ_SPR_EXPLOSION, 16u);
                sn_sfx_play(SN_SFX_BOSS_EXPLODE);
            }
            if ((b->timer & 2u) == 0u) {
                b4_draw_spider(b, w, act);
            }
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->state = SN_B4_CAPSULE_DROP;
                b->qx = SN_Q((sn_s16)(cx + 80));
                b->qy = SN_Q((sn_s16)(cy + 8));
            }
            break;

        case SN_B4_CAPSULE_DROP:
            b->qy += SN_Q(3);
            if ((sn_s16)(b->qy >> 8) >= fy) {
                b->qy = SN_Q(fy);
                b->state = SN_B4_CAPSULE_WAIT;
                sn_sfx_play(SN_SFX_BOSS_SLAM);
            }
            sn_entities_add_draw(w, (sn_s16)(b->qx >> 8), (sn_s16)(b->qy >> 8), OBJ_SPR_CAPSULE, 0u);
            sn_entities_add_draw(w, (sn_s16)(b->qx >> 8), (sn_s16)((b->qy >> 8) - 24), OBJ_SPR_CAPSULE_BTN, 0u);
            break;

        case SN_B4_CAPSULE_WAIT: {
            sn_s16 cap_x = (sn_s16)(b->qx >> 8);
            sn_s16 cap_y = (sn_s16)(b->qy >> 8);
            sn_s16 dx = (sn_s16)(px - cap_x);
            sn_s16 dy = (sn_s16)((sn_s16)(p->qWorldY >> 8) - (cap_y - 18));
            sn_entities_add_draw(w, cap_x, cap_y, OBJ_SPR_CAPSULE, 0u);
            sn_entities_add_draw(w, cap_x, (sn_s16)(cap_y - 24), OBJ_SPR_CAPSULE_BTN, 0u);
            if (dx >= -24 && dx <= 24 && dy >= -26 && dy <= 24) {
                b->state = SN_B4_DONE;
                p->act_cleared = 1u;
                p->qSpeedAirY = -0x0400;
                sn_entities_spawn_particle(w, cap_x, (sn_s16)(cap_y - 20), OBJ_SPR_EXPLOSION, 16u);
                sn_sfx_play(SN_SFX_GOAL_CLEAR);
            }
            break;
        }

        default:
            break;
    }
}
