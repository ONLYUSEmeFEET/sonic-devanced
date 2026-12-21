#include "sn_boss_z3.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 3 Boss: Egg Ball (Casino Paradise Zone Act 2, arena x=7504..7664, floor y=2260).
 * Based on sa2-main sa1/stage/enemies/boss_3_egg_ball.c:
 *   - 8 royal-blue & gold-star casino pipes slide in from floor (2 solid platforms),
 *     ceiling (2), left wall (2), and right wall (2)
 *   - Intro: Egg Ball rises out of right floor pipe, laughs, ascends into right ceiling pipe
 *   - Battle: 8 retail pipe-pair volleys launch Egg Ball AND Spiked Decoy Ball simultaneously
 *     straight across opposite horizontal/vertical lanes, ramping 1.0x -> 1.2x -> 1.4x -> 1.6x
 *   - Defeat: all 8 pipes retract, Egg Ball & Spike Ball bounce off floor exploding,
 *     Eggman escapes, and Boss Capsule drops for Sonic to smash
 */

static sn_s16 b3_speed_scale(sn_u8 hp) {
    /* ref: sa2-main boss_3_egg_ball.c (unverified): hits=0..3 -> 10, 4..5 -> 12, 6 -> 14, 7 -> 16 */
    sn_u8 hits = (hp < SN_BOSS_Z3_MAX_HP) ? (sn_u8)(SN_BOSS_Z3_MAX_HP - hp) : 0u;
    if (hits >= 7u) return 16;
    if (hits >= 6u) return 14;
    if (hits >= 4u) return 12;
    return 10;
}

static void b3_setup_path(const SnActDesc *act, sn_u8 path_id, sn_s16 scale,
                          sn_s32 *out_qx, sn_s32 *out_qy, sn_s16 *out_qvx, sn_s16 *out_qvy,
                          sn_u8 *out_face_left) {
    /* ref: sa2-main boss_3_egg_ball.c (unverified) 8-path cross-chamber geometry scaled to NGPC arena:
     *   0: Left-High -> Right-High   1: Left-Low -> Right-Low
     *   2: Right-High -> Left-High   3: Right-Low -> Left-Low
     *   4: Top-Left -> Bottom-Left   5: Top-Right -> Bottom-Right
     *   6: Bottom-Left -> Top-Left   7: Bottom-Right -> Top-Right */
    sn_s16 cx = act->boss_cam_x;
    sn_s16 fy = act->boss_floor_y;
    sn_s16 hspd = (sn_s16)((0x01E9 * (sn_s32)scale) / 10); /* EU ROM 0x4ACE24: 0x01E9 (1.91 px/f) */
    sn_s16 vspd = (sn_s16)((0x0160 * (sn_s32)scale) / 10); /* EU ROM 0x4ACE24: 0x0160 (1.38 px/f) */
    sn_s16 sx = (sn_s16)(cx + 48);
    sn_s16 sy = (sn_s16)(fy - 32);
    sn_s16 vx = 0;
    sn_s16 vy = 0;
    sn_u8  fl = 1u;

    switch (path_id & 7u) {
        case 0u: sx = (sn_s16)(cx - 16);  sy = (sn_s16)(fy - 72);  vx = hspd;  fl = 0u; break;
        case 1u: sx = (sn_s16)(cx - 16);  sy = (sn_s16)(fy - 32);  vx = hspd;  fl = 0u; break;
        case 2u: sx = (sn_s16)(cx + 176); sy = (sn_s16)(fy - 72);  vx = (sn_s16)(-hspd); fl = 1u; break;
        case 3u: sx = (sn_s16)(cx + 176); sy = (sn_s16)(fy - 32);  vx = (sn_s16)(-hspd); fl = 1u; break;
        case 4u: sx = (sn_s16)(cx + 48);  sy = (sn_s16)(fy - 118); vy = vspd;  fl = 0u; break;
        case 5u: sx = (sn_s16)(cx + 112); sy = (sn_s16)(fy - 118); vy = vspd;  fl = 1u; break;
        case 6u: sx = (sn_s16)(cx + 48);  sy = (sn_s16)(fy + 18);  vy = (sn_s16)(-vspd); fl = 0u; break;
        default: sx = (sn_s16)(cx + 112); sy = (sn_s16)(fy + 18);  vy = (sn_s16)(-vspd); fl = 1u; break;
    }
    *out_qx = SN_Q(sx);
    *out_qy = SN_Q(sy);
    *out_qvx = vx;
    *out_qvy = vy;
    if (out_face_left) *out_face_left = fl;
}

static sn_u8 b3_out_of_arena(const SnActDesc *act, sn_s16 x, sn_s16 y) {
    /* Chamber spans 160 px (SN_VIEW_W); keep despawn symmetric 6 px past pipe spawns. */
    if (x < (sn_s16)(act->boss_cam_x - 22) || x > (sn_s16)(act->boss_cam_x + SN_VIEW_W + 22)) {
        return 1u;
    }
    if (y < (sn_s16)(act->boss_floor_y - 124) || y > (sn_s16)(act->boss_floor_y + 24)) {
        return 1u;
    }
    return 0u;
}

static void b3_step_pipes(const SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 rem = (sn_s16)(16 - (sn_s16)b->pipe_ext);
    sn_s16 cx = act->boss_cam_x;
    sn_s16 fy = act->boss_floor_y;
    sn_u8  i;
    sn_u8  stood_on_pipe = 0u;

    if (b->pipe_ext == 0u) {
        if (p->on_platform == 2u && !p->ia_override) {
            p->on_platform = 0u;
            p->in_air = 1u;
        }
        return;
    }

    for (i = 0u; i < 8u; ++i) {
        sn_s16 pipe_x;
        sn_s16 pipe_y;
        sn_u8  spr = OBJ_SPR_BOSS3_PIPE;
        sn_u8  hflip = 0u;

        if (i == 0u) {
            pipe_x = (sn_s16)(cx + 48);
            pipe_y = (sn_s16)(fy - 4 + rem);
        } else if (i == 1u) {
            pipe_x = (sn_s16)(cx + 112);
            pipe_y = (sn_s16)(fy - 4 + rem);
        } else if (i == 2u) {
            pipe_x = (sn_s16)(cx + 156 + rem);
            pipe_y = (sn_s16)(fy - 32);
            spr = OBJ_SPR_BOSS3_PIPE_V;
            hflip = 0x01u;
        } else if (i == 3u) {
            pipe_x = (sn_s16)(cx + 156 + rem);
            pipe_y = (sn_s16)(fy - 72);
            spr = OBJ_SPR_BOSS3_PIPE_V;
            hflip = 0x01u;
        } else if (i == 4u) {
            /* EU ROM 0x4ACDD2 pipe 4: flags=0x0800 (V-flip = bit 1); kept inside 160x120 view */
            pipe_x = (sn_s16)(cx + 112);
            pipe_y = (sn_s16)(fy - 100 - rem);
            hflip = 0x02u;
        } else if (i == 5u) {
            /* EU ROM 0x4ACDD2 pipe 5: flags=0x0800 (V-flip = bit 1); kept inside 160x120 view */
            pipe_x = (sn_s16)(cx + 48);
            pipe_y = (sn_s16)(fy - 100 - rem);
            hflip = 0x02u;
        } else if (i == 6u) {
            pipe_x = (sn_s16)(cx + 4 - rem);
            pipe_y = (sn_s16)(fy - 32);
            spr = OBJ_SPR_BOSS3_PIPE_V;
        } else {
            pipe_x = (sn_s16)(cx + 4 - rem);
            pipe_y = (sn_s16)(fy - 72);
            spr = OBJ_SPR_BOSS3_PIPE_V;
        }

        sn_entities_add_draw(w, pipe_x, pipe_y, spr, hflip);

        /* ref: sa2-main boss_3_egg_ball.c line 935 (unverified): !(6 & i) -> floor pipes 0 & 1 are solid platforms! */
        if (i <= 1u && b->pipe_ext >= 12u && !p->ia_override && (!p->in_air || p->qSpeedAirY >= 0)) {
            sn_s16 dx = (sn_s16)(px - pipe_x);
            sn_s16 dy = (sn_s16)(py - pipe_y);
            if (dx >= -14 && dx <= 14 && dy >= -22 && dy <= -2) {
                p->qWorldY = SN_Q(pipe_y - 16);
                if (p->in_air) {
                    p->qSpeedGround = p->qSpeedAirX;
                    p->qSpeedAirY = 0;
                    p->in_air = 0u;
                    p->jumping = 0u;
                    p->spring_state = 0u;
                    p->rolling = 0u;
                    p->hurt_air = 0u;
                }
                p->on_platform = 2u;
                p->rotation = 0u;
                p->ground_mode = 0u;
                stood_on_pipe = 1u;
            }
        }
    }

    if (p->on_platform == 2u && !stood_on_pipe && !p->ia_override) {
        p->on_platform = 0u;
        p->in_air = 1u;
    }
}

static void b3_draw_pod(const SnBossZ3 *b, SnEntityWorld *w) {
    sn_s16 ex = (sn_s16)(b->qx >> 8);
    sn_s16 ey = (sn_s16)(b->qy >> 8);
    sn_u8  flash_hide = (sn_u8)(b->invuln > 0u && ((b->invuln >> 1) & 1u));
    sn_u8  face_spr = OBJ_SPR_BOSS3_EGGMAN;
    if (flash_hide) {
        return;
    }
    if (b->egg_face == 2u) face_spr = OBJ_SPR_BOSS3_EGG_HURT;
    else if (b->egg_face == 1u) face_spr = OBJ_SPR_BOSS3_EGG_LAUGH;

    sn_entities_add_draw(w, ex, ey, OBJ_SPR_BOSS3_MOBILE, b->facing_left ? 0u : 1u);
    sn_entities_add_draw(w, ex, (sn_s16)(ey - 10), face_spr, b->facing_left ? 0u : 1u);
}

static void b3_check_hit(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w) {
    sn_s16 ex = (sn_s16)(b->qx >> 8);
    sn_s16 ey = (sn_s16)(b->qy >> 8);
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 dx = (sn_s16)(px - ex);
    sn_s16 dy = (sn_s16)(py - ey);

    if (b->invuln > 0u || dx < -20 || dx > 20 || dy < -22 || dy > 20) {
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
        sn_entities_spawn_particle(w, ex, ey, OBJ_SPR_EXPLOSION, 14u);
        if (b->hp == 0u) {
            b->state = SN_B3_EXPLODE;
            b->timer = 110u;
            b->qvx = 0;
            b->qvy = -0x0200;
            if (b->ball_active) {
                b->ball_qvx = ((sn_s16)(b->ball_qx >> 8) < (sn_s16)(w->act->boss_cam_x + 80)) ? 0x0200 : -0x0200;
                b->ball_qvy = -0x0480;
            }
            sn_player_add_score(p, 1000u);
            sn_bgm_play(SN_BGM_BOSS_CLEAR);
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
        } else {
            sn_sfx_play(SN_SFX_BOSS_HIT);
        }
    } else if (p->invinc_timer == 0u) {
        sn_entities_hurt_player(w, p, ex);
        b->egg_face = 1u;
        b->face_timer = 40u;
    }
}

static void b3_step_decoy_volley(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 bx;
    sn_s16 by;
    sn_s16 px;
    sn_s16 py;
    sn_s16 dx;
    sn_s16 dy;

    if (!b->ball_active) {
        return;
    }
    b->ball_qx += (sn_s32)b->ball_qvx;
    b->ball_qy += (sn_s32)b->ball_qvy;
    bx = (sn_s16)(b->ball_qx >> 8);
    by = (sn_s16)(b->ball_qy >> 8);
    if (b3_out_of_arena(act, bx, by)) {
        b->ball_active = 0u;
        return;
    }
    sn_entities_add_draw(w, bx, by, OBJ_SPR_BOSS3_SPIKEBALL, (b->anim_tick & 4u) ? 1u : 0u);

    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    dx = (sn_s16)(px - bx);
    dy = (sn_s16)(py - by);
    if (dx >= -13 && dx <= 13 && dy >= -13 && dy <= 13 &&
        b->invuln < 32u && p->invuln_timer == 0u && p->invinc_timer == 0u) {
        sn_entities_hurt_player(w, p, bx);
        b->egg_face = 1u;
        b->face_timer = 40u;
    }
}

void sn_boss_z3_init(SnBossZ3 *b, const SnActDesc *act) {
    b->state = SN_B3_IDLE;
    b->hp = SN_BOSS_Z3_MAX_HP;
    b->invuln = 0u;
    b->timer = 0u;
    b->pipe_ext = 0u;
    b->pair_idx = 0u;
    b->egg_face = 0u;
    b->face_timer = 0u;
    b->facing_left = 1u;
    b->anim_tick = 0u;
    b->egg_active = 0u;
    b->ball_active = 0u;
    b->qx = 0;
    b->qy = 0;
    b->qvx = 0;
    b->qvy = 0;
    b->ball_qx = 0;
    b->ball_qy = 0;
    b->ball_qvx = 0;
    b->ball_qvy = 0;
    if (act && act->has_boss && act->zone_id == SN_ZONE_CPZ) {
        b->qx = SN_Q(act->boss_cam_x + 112);
        b->qy = SN_Q(act->boss_floor_y + 12);
    }
}

void sn_boss_z3_step(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    static const sn_u8 k_pairs[8][2] = {
        { 0u, 3u }, { 5u, 1u }, { 3u, 6u }, { 4u, 5u },
        { 1u, 7u }, { 6u, 2u }, { 2u, 4u }, { 7u, 0u }
    };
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
            b->state = SN_B3_INTRO_PIPES;
            b->pipe_ext = 0u;
            b->timer = 32u;
            b->facing_left = 1u;
            b->qx = SN_Q(act->boss_cam_x + 112);
            b->qy = SN_Q(act->boss_floor_y + 12);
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

    /* Lock canonical boss box and clamp Sonic strictly inside left/right pipe spawners (cx+4 / cx+156) */
    if (!p->cam_lock_active && px >= (sn_s16)(act->boss_cam_x + 12)) {
        p->cam_lock_active = 1u;
        p->cam_lock_x = act->boss_cam_x;
        p->cam_lock_y = act->boss_cam_y;
    }
    if (p->cam_lock_active) {
        sn_s32 min_px = SN_Q((sn_s32)act->boss_cam_x + 12);
        sn_s32 max_px = SN_Q((sn_s32)act->boss_cam_x + SN_VIEW_W - 12);
        if (p->qWorldX < min_px) {
            p->qWorldX = min_px;
            if (p->qSpeedAirX < 0) p->qSpeedAirX = 0;
            if (p->qSpeedGround < 0) p->qSpeedGround = 0;
        } else if (p->qWorldX > max_px) {
            p->qWorldX = max_px;
            if (p->qSpeedAirX > 0) p->qSpeedAirX = 0;
            if (p->qSpeedGround > 0) p->qSpeedGround = 0;
        }
        px = (sn_s16)(p->qWorldX >> 8);
        sn_camera_set_boss_view(SN_BV_LOCK_X, 0, 0);
    }

    if (b->invuln > 0u) b->invuln--;
    if (b->face_timer > 0u) {
        b->face_timer--;
        if (b->face_timer == 0u) b->egg_face = 0u;
    }

    switch (b->state) {
        case SN_B3_INTRO_PIPES:
            if (!p->cam_lock_active) {
                return;
            }
            if (b->pipe_ext < 16u && (b->anim_tick & 1u) == 0u) {
                b->pipe_ext++;
            }
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->pipe_ext = 16u;
                b->state = SN_B3_INTRO_RISE;
                b->qx = SN_Q(act->boss_cam_x + 112);
                b->qy = SN_Q(act->boss_floor_y + 8);
                b->egg_active = 1u;
                sn_sfx_play(SN_SFX_BOSS_SLAM);
            }
            break;

        case SN_B3_INTRO_RISE:
            /* Retail Task_802F56C: rise straight up out of right floor pipe */
            b->qy -= 0x0180;
            b3_draw_pod(b, w);
            if ((sn_s16)(b->qy >> 8) <= (sn_s16)(act->boss_floor_y - 68)) {
                b->qy = SN_Q(act->boss_floor_y - 68);
                b->state = SN_B3_INTRO_LAUGH;
                b->timer = 50u;
                b->egg_face = 1u;
                b->face_timer = 46u;
            }
            break;

        case SN_B3_INTRO_LAUGH:
            b3_draw_pod(b, w);
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->state = SN_B3_INTRO_ASCEND;
                sn_bgm_play(SN_BGM_BOSS_1);
            }
            break;

        case SN_B3_INTRO_ASCEND:
            /* Retail Task_802F644: ascend into ceiling pipe before first cross-chamber volley */
            b->qy -= 0x01C0;
            b3_draw_pod(b, w);
            if ((sn_s16)(b->qy >> 8) <= (sn_s16)(act->boss_floor_y - 120)) {
                b->egg_active = 0u;
                b->state = SN_B3_WAIT_VOLLEY;
                b->timer = 28u;
            }
            break;

        case SN_B3_WAIT_VOLLEY:
            if (b->timer > 0u) {
                b->timer--;
            } else {
                sn_s16 sc = b3_speed_scale(b->hp);
                sn_u8  p_egg = k_pairs[b->pair_idx & 7u][0];
                sn_u8  p_spk = k_pairs[b->pair_idx & 7u][1];
                b->pair_idx = (sn_u8)((b->pair_idx + 1u) & 7u);
                b3_setup_path(act, p_egg, sc, &b->qx, &b->qy, &b->qvx, &b->qvy, &b->facing_left);
                b3_setup_path(act, p_spk, sc, &b->ball_qx, &b->ball_qy, &b->ball_qvx, &b->ball_qvy, (sn_u8 *)0);
                b->egg_active = 1u;
                b->ball_active = 1u;
                b->state = SN_B3_VOLLEY;
                sn_sfx_play(SN_SFX_SPRING);
            }
            break;

        case SN_B3_VOLLEY:
            if (b->egg_active) {
                sn_s16 ex;
                sn_s16 ey;
                b->qx += (sn_s32)b->qvx;
                b->qy += (sn_s32)b->qvy;
                ex = (sn_s16)(b->qx >> 8);
                ey = (sn_s16)(b->qy >> 8);
                if (b3_out_of_arena(act, ex, ey)) {
                    b->egg_active = 0u;
                } else {
                    b3_draw_pod(b, w);
                    b3_check_hit(b, p, w);
                }
            }
            if (b->state == SN_B3_VOLLEY) {
                b3_step_decoy_volley(b, p, w, act);
                if (!b->egg_active && !b->ball_active) {
                    b->state = SN_B3_WAIT_VOLLEY;
                    b->timer = (b->hp <= 3u) ? 24u : 38u;
                }
            }
            break;

        case SN_B3_EXPLODE:
            /* Retail Task_802FC14 & Task_PipeExtend: pipes retract while Egg Ball & Spike Ball bounce */
            if (b->pipe_ext > 0u && (b->anim_tick & 1u) == 0u) {
                b->pipe_ext--;
            }
            if (b->timer > 30u) {
                b->qvy = (sn_s16)(b->qvy + 0x0028);
                b->qy += (sn_s32)b->qvy;
                if ((sn_s16)(b->qy >> 8) >= (sn_s16)(act->boss_floor_y - 12)) {
                    b->qy = SN_Q(act->boss_floor_y - 12);
                    b->qvy = (sn_s16)(-((b->qvy * 3) >> 2));
                    if (b->qvy > -0x0100) b->qvy = 0;
                }
            } else {
                b->qy -= 0x0280;
            }
            if (b->ball_active) {
                b->ball_qvy = (sn_s16)(b->ball_qvy + 0x0028);
                b->ball_qx += (sn_s32)b->ball_qvx;
                b->ball_qy += (sn_s32)b->ball_qvy;
                if ((sn_s16)(b->ball_qy >> 8) >= (sn_s16)(act->boss_floor_y - 10)) {
                    b->ball_qy = SN_Q(act->boss_floor_y - 10);
                    b->ball_qvy = (sn_s16)(-((b->ball_qvy * 3) >> 2));
                }
                if (b3_out_of_arena(act, (sn_s16)(b->ball_qx >> 8), (sn_s16)(b->ball_qy >> 8))) {
                    b->ball_active = 0u;
                } else {
                    sn_entities_add_draw(w, (sn_s16)(b->ball_qx >> 8), (sn_s16)(b->ball_qy >> 8),
                                         OBJ_SPR_BOSS3_SPIKEBALL, (b->anim_tick & 4u) ? 1u : 0u);
                }
            }
            if (b->timer > 0u) {
                b->timer--;
                if ((b->timer & 7u) == 0u) {
                    sn_s16 ox = (sn_s16)(((sn_s16)(b->timer & 15u) - 8) * 2);
                    sn_s16 oy = (sn_s16)(((sn_s16)((b->timer >> 2) & 7u) - 4) * 3);
                    sn_entities_spawn_particle(w, (sn_s16)((b->qx >> 8) + ox), (sn_s16)((b->qy >> 8) + oy),
                                               OBJ_SPR_EXPLOSION, 14u);
                    sn_sfx_play(SN_SFX_POP);
                }
                b3_draw_pod(b, w);
            } else {
                sn_s16 cap_x = (sn_s16)(b->qx >> 8);
                if (cap_x < (sn_s16)(act->boss_cam_x + 24)) {
                    cap_x = (sn_s16)(act->boss_cam_x + 24);
                } else if (cap_x > (sn_s16)(act->boss_cam_x + SN_VIEW_W - 24)) {
                    cap_x = (sn_s16)(act->boss_cam_x + SN_VIEW_W - 24);
                }
                b->ball_active = 0u;
                b->pipe_ext = 0u;
                b->state = SN_B3_CAPSULE_DROP;
                b->qx = SN_Q(cap_x);
                b->qy = SN_Q(act->boss_floor_y - 112);
            }
            break;

        case SN_B3_CAPSULE_DROP:
            b->qy += SN_Q(3);
            if ((sn_s16)(b->qy >> 8) >= act->boss_floor_y) {
                b->qy = SN_Q(act->boss_floor_y);
                b->state = SN_B3_CAPSULE_WAIT;
                sn_sfx_play(SN_SFX_BOSS_SLAM);
            }
            sn_entities_add_draw(w, (sn_s16)(b->qx >> 8), (sn_s16)(b->qy >> 8), OBJ_SPR_CAPSULE, 0u);
            sn_entities_add_draw(w, (sn_s16)(b->qx >> 8), (sn_s16)((b->qy >> 8) - 24), OBJ_SPR_CAPSULE_BTN, 0u);
            break;

        case SN_B3_CAPSULE_WAIT: {
            sn_s16 cx = (sn_s16)(b->qx >> 8);
            sn_s16 cy = (sn_s16)(b->qy >> 8);
            sn_s16 dx = (sn_s16)(px - cx);
            sn_s16 dy = (sn_s16)(py - (cy - 18));
            sn_entities_add_draw(w, cx, cy, OBJ_SPR_CAPSULE, 0u);
            sn_entities_add_draw(w, cx, (sn_s16)(cy - 24), OBJ_SPR_CAPSULE_BTN, 0u);
            if (dx >= -24 && dx <= 24 && dy >= -26 && dy <= 24 &&
                (sn_player_is_attacking(p) || (p->in_air && p->qSpeedAirY > 0))) {
                b->state = SN_B3_DONE;
                p->act_cleared = 1u;
                p->qSpeedAirY = -0x0400;
                sn_entities_spawn_particle(w, cx, (sn_s16)(cy - 20), OBJ_SPR_EXPLOSION, 16u);
                sn_sfx_play(SN_SFX_GOAL_CLEAR);
            }
            break;
        }

        default:
            break;
    }

    if (b->state <= SN_B3_EXPLODE && b->pipe_ext > 0u) {
        b3_step_pipes(b, p, w, act);
    } else if (p->on_platform == 2u && !p->ia_override) {
        p->on_platform = 0u;
        p->in_air = 1u;
    }
}
