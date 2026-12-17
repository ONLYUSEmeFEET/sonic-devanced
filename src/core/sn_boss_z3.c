#include "sn_boss_z3.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 3 Boss: Egg Ball (Casino Paradise Zone Act 2, arena x=7504..7664, floor y=2260).
 * Faithful to retail sa1/stage/enemies/boss_3_egg_ball.c:
 *   - 4 extendable casino wall pipes act as solid platforms for Sonic
 *   - Eggman emerges from pipes in Egg Ball pod, fires bouncing Spike Ball across arena,
 *     and retreats back into the pipe (8 HP, faster cadence at lower HP)
 *   - On defeat: explosion cascade, Eggman escapes, Boss Capsule drops for Sonic to smash
 */

static sn_s16 b3_pipe_x(const SnActDesc *act, sn_u8 idx, sn_u8 ext) {
    sn_s16 base_l = (sn_s16)(act->boss_cam_x - 4 + (sn_s16)ext);
    sn_s16 base_r = (sn_s16)(act->boss_cam_x + SN_VIEW_W + 4 - (sn_s16)ext);
    return (idx & 1u) ? base_r : base_l;
}

static sn_s16 b3_pipe_y(const SnActDesc *act, sn_u8 idx) {
    return (idx >= 2u) ? (sn_s16)(act->boss_floor_y - 80) : (sn_s16)(act->boss_floor_y - 36);
}

static void b3_step_pipes(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_u8  i;

    for (i = 0u; i < 4u; ++i) {
        sn_s16 pipe_x = b3_pipe_x(act, i, b->pipe_ext);
        sn_s16 pipe_y = b3_pipe_y(act, i);
        sn_u8  hflip = (i & 1u) ? 1u : 0u;
        sn_entities_add_draw(w, pipe_x, pipe_y, OBJ_SPR_BOSS3_PIPE, hflip);

        if (b->pipe_ext >= 14u && !p->ia_override && (!p->in_air || p->qSpeedAirY >= 0)) {
            sn_s16 dx = (sn_s16)(px - pipe_x);
            sn_s16 dy = (sn_s16)(py - pipe_y);
            if (dx >= -20 && dx <= 20 && dy >= -22 && dy <= 0) {
                p->qWorldY = SN_Q(pipe_y - 14);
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

static void b3_step_spikeball(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 bx;
    sn_s16 by;
    sn_s16 px;
    sn_s16 py;
    sn_s16 dx;
    sn_s16 dy;
    sn_s16 min_x;
    sn_s16 max_x;

    if (!b->ball_active) {
        return;
    }
    b->ball_qvy = (sn_s16)(b->ball_qvy + 0x001E);
    b->ball_qx += (sn_s32)b->ball_qvx;
    b->ball_qy += (sn_s32)b->ball_qvy;
    bx = (sn_s16)(b->ball_qx >> 8);
    by = (sn_s16)(b->ball_qy >> 8);
    min_x = (sn_s16)(act->boss_cam_x + 12);
    max_x = (sn_s16)(act->boss_cam_x + SN_VIEW_W - 12);

    if (bx < min_x) {
        bx = min_x;
        b->ball_qx = SN_Q(bx);
        if (b->ball_qvx < 0) b->ball_qvx = (sn_s16)(-b->ball_qvx);
        sn_sfx_play(SN_SFX_SPRING);
    } else if (bx > max_x) {
        bx = max_x;
        b->ball_qx = SN_Q(bx);
        if (b->ball_qvx > 0) b->ball_qvx = (sn_s16)(-b->ball_qvx);
        sn_sfx_play(SN_SFX_SPRING);
    }
    if (by >= (sn_s16)(act->boss_floor_y - 12)) {
        by = (sn_s16)(act->boss_floor_y - 12);
        b->ball_qy = SN_Q(by);
        b->ball_qvy = -0x04A0;
        sn_sfx_play(SN_SFX_BOSS_SLAM);
    }

    sn_entities_add_draw(w, bx, by, OBJ_SPR_BOSS3_SPIKEBALL, (b->anim_tick & 4u) ? 1u : 0u);

    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    dx = (sn_s16)(px - bx);
    dy = (sn_s16)(py - by);
    if (dx >= -14 && dx <= 14 && dy >= -14 && dy <= 14 && p->invinc_timer == 0u) {
        sn_entities_hurt_player(w, p, bx);
        b->egg_face = 1u;
        b->face_timer = 40u;
    }

    if (b->ball_timer > 0u) {
        b->ball_timer--;
    } else {
        b->ball_active = 0u;
        sn_entities_spawn_particle(w, bx, by, OBJ_SPR_EXPLOSION, 12u);
    }
}

static void b3_draw_pod(const SnBossZ3 *b, SnEntityWorld *w) {
    sn_u8 flash_hide = (sn_u8)(b->invuln > 0u && ((b->invuln >> 1) & 1u));
    sn_u8 face_spr = OBJ_SPR_BOSS3_EGGMAN;
    if (flash_hide) {
        return;
    }
    if (b->egg_face == 2u) face_spr = OBJ_SPR_BOSS3_EGG_HURT;
    else if (b->egg_face == 1u) face_spr = OBJ_SPR_BOSS3_EGG_LAUGH;

    sn_entities_add_draw(w, b->x, b->y, OBJ_SPR_BOSS3_MOBILE, b->facing_left ? 0u : 1u);
    sn_entities_add_draw(w, b->x, (sn_s16)(b->y - 10), face_spr, b->facing_left ? 0u : 1u);
}

static void b3_check_hit(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w) {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 dx = (sn_s16)(px - b->x);
    sn_s16 dy = (sn_s16)(py - b->y);

    if (b->invuln > 0u || dx < -22 || dx > 22 || dy < -24 || dy > 22) {
        return;
    }
    if (sn_player_is_attacking(p)) {
        if (b->hp > 0u) {
            b->hp--;
        }
        b->invuln = 32u;
        b->egg_face = 2u;
        b->face_timer = 32u;
        p->qSpeedAirY = (dy < 0) ? -0x0480 : 0x0280;
        p->qSpeedAirX = (dx < 0) ? -0x0280 : 0x0280;
        p->qSpeedGround = p->qSpeedAirX;
        p->in_air = 1u;
        p->jumping = 0u;
        p->on_platform = 0u;
        sn_player_add_score(p, 200u);
        sn_entities_spawn_particle(w, b->x, b->y, OBJ_SPR_EXPLOSION, 14u);
        sn_sfx_play(SN_SFX_BOSS_HIT);
        if (b->hp == 0u) {
            b->state = SN_B3_EXPLODE;
            b->timer = 90u;
            b->ball_active = 0u;
            sn_player_add_score(p, 1000u);
            sn_bgm_play(SN_BGM_BOSS_CLEAR);
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
        }
    } else if (p->invinc_timer == 0u) {
        sn_entities_hurt_player(w, p, b->x);
        b->egg_face = 1u;
        b->face_timer = 40u;
    }
}

void sn_boss_z3_init(SnBossZ3 *b, const SnActDesc *act) {
    b->state = SN_B3_IDLE;
    b->hp = SN_BOSS_Z3_MAX_HP;
    b->invuln = 0u;
    b->timer = 0u;
    b->pipe_idx = 1u;
    b->pipe_ext = 0u;
    b->egg_face = 0u;
    b->face_timer = 0u;
    b->facing_left = 1u;
    b->anim_tick = 0u;
    b->ball_active = 0u;
    b->ball_timer = 0u;
    b->ball_qx = 0;
    b->ball_qy = 0;
    b->ball_qvx = 0;
    b->ball_qvy = 0;
    if (act && act->has_boss && act->zone_id == SN_ZONE_CPZ) {
        b->x = (sn_s16)(act->boss_cam_x + SN_VIEW_W + 24);
        b->y = (sn_s16)(act->boss_floor_y - 44);
        b->target_x = (sn_s16)(act->boss_cam_x + 112);
    } else {
        b->x = 0;
        b->y = 0;
        b->target_x = 0;
    }
}

void sn_boss_z3_step(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 px;
    sn_s16 py;

    if (!act || !act->has_boss || act->zone_id != SN_ZONE_CPZ || b->state == SN_B3_DONE) {
        return;
    }

    b->anim_tick++;
    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);

    /* Trigger approach sequence as Sonic enters the CPZ Act 2 boss hallway */
    if (b->state == SN_B3_IDLE) {
        if (px >= (sn_s16)(act->boss_trigger_x - 32)) {
            b->state = SN_B3_INTRO_EXTEND;
            b->pipe_ext = 0u;
            b->pipe_idx = 1u;
            b->x = (sn_s16)(act->boss_cam_x + SN_VIEW_W + 24);
            b->y = (sn_s16)(act->boss_floor_y - 44);
            b->target_x = (sn_s16)(act->boss_cam_x + 112);
            b->facing_left = 1u;
            b->timer = 36u;
            sn_bgm_play(SN_BGM_BOSS_INTRO);
        }
        return;
    }

    /* Reset cleanly if Sonic died or retreated before the boss chamber */
    if (b->state < SN_B3_EXPLODE && !p->cam_lock_active &&
        (p->dead_timer > 0u || px < (sn_s16)(act->boss_trigger_x - 96))) {
        sn_boss_z3_init(b, act);
        sn_bgm_play(SN_BGM_CPZ_2);
        return;
    }

    /* Lock camera cleanly once Sonic steps into the 160px Boss 3 chamber */
    if (!p->cam_lock_active && px >= (sn_s16)(act->boss_cam_x + 12)) {
        p->cam_lock_active = 1u;
        p->cam_lock_x = act->boss_cam_x;
        p->cam_lock_y = act->boss_cam_y;
    }

    if (b->invuln > 0u) b->invuln--;
    if (b->face_timer > 0u) {
        b->face_timer--;
        if (b->face_timer == 0u) b->egg_face = 0u;
    }

    b3_step_spikeball(b, p, w, act);

    switch (b->state) {
        case SN_B3_INTRO_EXTEND:
            if (!p->cam_lock_active) {
                return;
            }
            if (b->pipe_ext < 20u && (b->anim_tick & 1u) == 0u) {
                b->pipe_ext++;
            }
            if (b->x > b->target_x) {
                b->x = (sn_s16)(b->x - 2);
            }
            b3_draw_pod(b, w);
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->pipe_ext = 20u;
                b->x = b->target_x;
                b->state = SN_B3_INTRO_LAUGH;
                b->timer = 60u;
                b->egg_face = 1u;
                b->face_timer = 54u;
                sn_sfx_play(SN_SFX_BOSS_SLAM);
            }
            break;

        case SN_B3_INTRO_LAUGH:
            b3_draw_pod(b, w);
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->state = SN_B3_ATTACK;
                b->timer = 46u;
                sn_bgm_play(SN_BGM_BOSS_1);
            }
            break;

        case SN_B3_EMERGE: {
            sn_s16 spd = (b->hp <= 4u) ? 3 : 2;
            if (b->x < b->target_x) {
                b->x = (sn_s16)(b->x + spd);
                if (b->x >= b->target_x) b->x = b->target_x;
            } else if (b->x > b->target_x) {
                b->x = (sn_s16)(b->x - spd);
                if (b->x <= b->target_x) b->x = b->target_x;
            }
            b3_draw_pod(b, w);
            b3_check_hit(b, p, w);
            if (b->state == SN_B3_EMERGE && b->x == b->target_x) {
                b->state = SN_B3_ATTACK;
                b->timer = (b->hp <= 3u) ? 36u : 52u;
                /* Fire bouncing Spike Ball toward Sonic */
                if (!b->ball_active) {
                    sn_s16 bvx = b->facing_left ? -0x0240 : 0x0240;
                    sn_s16 box = b->facing_left ? -16 : 16;
                    if (b->hp <= 4u) bvx = (sn_s16)(bvx + (b->facing_left ? -0x00A0 : 0x00A0));
                    b->ball_active = 1u;
                    b->ball_timer = 110u;
                    b->ball_qx = SN_Q(b->x + box);
                    b->ball_qy = SN_Q(b->y + 12);
                    b->ball_qvx = bvx;
                    b->ball_qvy = -0x0360;
                    sn_sfx_play(SN_SFX_SPRING);
                }
            }
            break;
        }

        case SN_B3_ATTACK:
            b3_draw_pod(b, w);
            b3_check_hit(b, p, w);
            if (b->state == SN_B3_ATTACK) {
                if (b->timer > 0u) {
                    b->timer--;
                } else {
                    b->state = SN_B3_RETREAT;
                    b->target_x = (b->pipe_idx & 1u)
                        ? (sn_s16)(act->boss_cam_x + SN_VIEW_W + 24)
                        : (sn_s16)(act->boss_cam_x - 24);
                }
            }
            break;

        case SN_B3_RETREAT: {
            sn_s16 spd = (b->hp <= 4u) ? 3 : 2;
            if (b->x < b->target_x) {
                b->x = (sn_s16)(b->x + spd);
                if (b->x >= b->target_x) b->x = b->target_x;
            } else if (b->x > b->target_x) {
                b->x = (sn_s16)(b->x - spd);
                if (b->x <= b->target_x) b->x = b->target_x;
            }
            b3_draw_pod(b, w);
            if (b->x == b->target_x) {
                /* Advance to next pipe in deterministic casino sequence */
                b->pipe_idx = (sn_u8)((b->pipe_idx + 1u) & 3u);
                b->facing_left = (b->pipe_idx & 1u) ? 1u : 0u;
                b->x = (b->pipe_idx & 1u)
                    ? (sn_s16)(act->boss_cam_x + SN_VIEW_W + 24)
                    : (sn_s16)(act->boss_cam_x - 24);
                b->y = (sn_s16)(b3_pipe_y(act, b->pipe_idx) - 6);
                b->target_x = (b->pipe_idx & 1u)
                    ? (sn_s16)(act->boss_cam_x + 112)
                    : (sn_s16)(act->boss_cam_x + 48);
                b->state = SN_B3_EMERGE;
            }
            break;
        }

        case SN_B3_EXPLODE:
            if (b->timer > 0u) {
                b->timer--;
                if ((b->timer & 7u) == 0u) {
                    sn_s16 ox = (sn_s16)(((sn_s16)(b->timer & 15u) - 8) * 2);
                    sn_s16 oy = (sn_s16)(((sn_s16)((b->timer >> 2) & 7u) - 4) * 3);
                    sn_entities_spawn_particle(w, (sn_s16)(b->x + ox), (sn_s16)(b->y + oy), OBJ_SPR_EXPLOSION, 14u);
                    sn_sfx_play(SN_SFX_POP);
                }
                if (b->timer < 30u) {
                    b->y = (sn_s16)(b->y - 3);
                }
                b3_draw_pod(b, w);
            } else {
                b->state = SN_B3_CAPSULE_DROP;
                b->x = (sn_s16)(act->boss_cam_x + 80);
                b->y = (sn_s16)(act->boss_floor_y - 112);
            }
            break;

        case SN_B3_CAPSULE_DROP:
            b->y = (sn_s16)(b->y + 3);
            if (b->y >= act->boss_floor_y) {
                b->y = act->boss_floor_y;
                b->state = SN_B3_CAPSULE_WAIT;
                sn_sfx_play(SN_SFX_BOSS_SLAM);
            }
            sn_entities_add_draw(w, b->x, b->y, OBJ_SPR_CAPSULE, 0u);
            sn_entities_add_draw(w, b->x, (sn_s16)(b->y - 24), OBJ_SPR_CAPSULE_BTN, 0u);
            break;

        case SN_B3_CAPSULE_WAIT: {
            sn_s16 dx = (sn_s16)(px - b->x);
            sn_s16 dy = (sn_s16)(py - (b->y - 18));
            sn_entities_add_draw(w, b->x, b->y, OBJ_SPR_CAPSULE, 0u);
            sn_entities_add_draw(w, b->x, (sn_s16)(b->y - 24), OBJ_SPR_CAPSULE_BTN, 0u);
            if (dx >= -24 && dx <= 24 && dy >= -26 && dy <= 24 &&
                (sn_player_is_attacking(p) || (p->in_air && p->qSpeedAirY > 0))) {
                b->state = SN_B3_DONE;
                p->act_cleared = 1u;
                p->qSpeedAirY = -0x0400;
                sn_entities_spawn_particle(w, b->x, (sn_s16)(b->y - 20), OBJ_SPR_EXPLOSION, 16u);
                sn_sfx_play(SN_SFX_GOAL_CLEAR);
            }
            break;
        }

        default:
            break;
    }

    if (b->state <= SN_B3_RETREAT) {
        b3_step_pipes(b, p, w, act);
    }
}
