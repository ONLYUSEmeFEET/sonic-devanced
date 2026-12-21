#include "sn_boss_z2.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 2 Boss: Egg Press (Secret Base Zone Act 2, arena x=8848..9008, floor y=1440).
 * Faithful to retail sa1/stage/enemies/boss_2_egg_press.c and sonicn.app speed table:
 *   - Drops into arena, Eggman laughs, coils spring and hops toward Sonic
 *   - Hop speed ramps across 8 HP using ref tiers (unverified) (1.0x -> 1.2x -> 1.4x -> 1.6x)
 *   - At <= 4 HP (and every 4th hop thereafter), leaps off-screen and tracks Sonic for a
 *     High-Jump Slam whose shockwave damages Sonic if he is standing on the ground
 *   - On defeat: spring detaches, Egg Mobile pod bounces & explodes, Eggman escapes,
 *     and Boss Capsule drops for Sonic to smash open!
 */

static sn_s16 b2_speed_scale(sn_u8 hp) {
    /* Retail gUnknown_084ACDAC[hits]: hits=0..3 -> 10, 4..5 -> 12, 6 -> 14, 7 -> 16 */
    sn_u8 hits = (hp < SN_BOSS_Z2_MAX_HP) ? (sn_u8)(SN_BOSS_Z2_MAX_HP - hp) : 0u;
    if (hits >= 7u) return 16;
    if (hits >= 6u) return 14;
    if (hits >= 4u) return 12;
    return 10;
}

void sn_boss_z2_init(SnBossZ2 *b, const SnActDesc *act) {
    b->state = SN_B2_IDLE;
    b->hp = SN_BOSS_Z2_MAX_HP;
    b->invuln = 0u;
    b->timer = 0u;
    b->facing_left = 1u;
    b->anim_tick = 0u;
    b->hop_count = 0u;
    b->egg_face = 0u;
    b->face_timer = 0u;
    b->high_slam_flag = 0u;
    if (act && act->has_boss && act->zone_id == SN_ZONE_SBZ) {
        b->qx = SN_Q(act->boss_spawn_x);
        b->qy = SN_Q(act->boss_floor_y - 128);
    } else {
        b->qx = 0;
        b->qy = 0;
    }
    b->qvx = 0;
    b->qvy = 0;
    b->qgrav = 0x0020;
}

void sn_boss_z2_step(SnBossZ2 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 px;
    sn_s16 py;
    sn_s16 bx;
    sn_s16 by;
    sn_s16 min_bx;
    sn_s16 max_bx;
    sn_s16 dx;
    sn_s16 dy;
    sn_u8  hflip;

    if (!act || !act->has_boss || act->zone_id != SN_ZONE_SBZ || b->state == SN_B2_DONE) {
        return;
    }

    b->anim_tick++;
    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    min_bx = (sn_s16)(act->boss_cam_x + 24);
    max_bx = (sn_s16)(act->boss_cam_x + SN_VIRT_W - 24);
    if (act->coll_map && max_bx > (sn_s16)(act->coll_map->px_width - 24)) {
        max_bx = (sn_s16)(act->coll_map->px_width - 24);
    }

    /* Wait until Sonic approaches the SBZ Act 2 boss room */
    if (b->state == SN_B2_IDLE) {
        if (px >= (sn_s16)(act->boss_trigger_x - 32)) {
            b->state = SN_B2_INTRO_DROP;
            b->qx = SN_Q(act->boss_spawn_x);
            b->qy = SN_Q(act->boss_floor_y - 144);
            b->qvx = 0;
            b->qvy = 0;
            b->qgrav = 0x0020;
            b->facing_left = 1u;
            b->timer = 44u;
            sn_bgm_play(SN_BGM_BOSS_INTRO);
        }
        return;
    }

    /* Reset cleanly if Sonic died and respawned (or walked back before the boss room) */
    if (b->state < SN_B2_EXPLODE && !p->cam_lock_active &&
        (p->dead_timer > 0u || px < (sn_s16)(act->boss_trigger_x - 96))) {
        sn_boss_z2_init(b, act);
        sn_bgm_play(SN_BGM_SBZ_2);
        return;
    }

    /* Lock camera cleanly once Sonic steps into the 160px Boss 2 chamber */
    if (!p->cam_lock_active && px >= (sn_s16)(act->boss_cam_x + 12)) {
        p->cam_lock_active = 1u;
        p->cam_lock_x = act->boss_cam_x;
        p->cam_lock_y = act->boss_cam_y;
    }

    if (p->cam_lock_active && act->coll_map) {
        sn_camera_set_boss_view(SN_BV_CLAMP_MAX_X, (sn_s16)act->coll_map->px_width, 0);
    }

    if (b->invuln > 0u) {
        b->invuln--;
    }
    if (b->face_timer > 0u) {
        b->face_timer--;
        if (b->face_timer == 0u) {
            b->egg_face = 0u;
        }
    }

    switch (b->state) {
        case SN_B2_INTRO_DROP:
            /* Hold Egg Press above the ceiling until Sonic actually enters the locked arena! */
            if (!p->cam_lock_active) {
                return;
            }
            if (b->timer > 0u) {
                b->timer--;
                return;
            }
            b->qvy = (sn_s16)(b->qvy + 0x0020);
            b->qy += (sn_s32)b->qvy;
            if ((sn_s16)(b->qy >> 8) >= act->boss_floor_y) {
                b->qy = SN_Q(act->boss_floor_y);
                b->qvy = 0;
                b->state = SN_B2_INTRO_LAUGH;
                b->timer = 72u;
                b->egg_face = 1u;
                b->face_timer = 56u;
                sn_sfx_play(SN_SFX_BOSS_SLAM);
                sn_entities_spawn_particle(w, (sn_s16)(b->qx >> 8), (sn_s16)(act->boss_floor_y - 6), OBJ_SPR_EXPLOSION, 12u);
            }
            break;

        case SN_B2_INTRO_LAUGH:
            if (b->timer > 0u) {
                b->timer--;
            } else if (p->cam_lock_active) {
                b->state = SN_B2_COIL;
                b->timer = 16u;
                sn_bgm_play(SN_BGM_BOSS_1);
            }
            break;

        case SN_B2_COIL:
            if (b->timer > 0u) {
                b->timer--;
            } else {
                sn_s16 sc = b2_speed_scale(b->hp);
                bx = (sn_s16)(b->qx >> 8);
                if (b->hp <= 4u && (b->hop_count & 3u) == 1u) {
                    /* Retail High-Jump Shockwave Slam */
                    b->qvx = 0;
                    b->qvy = -0x0A00;
                    b->qgrav = 0x0020;
                    b->high_slam_flag = 1u;
                    b->state = SN_B2_HIGH_JUMP;
                    sn_sfx_play(SN_SFX_SPRING);
                } else {
                    /* Retail targeted parabolic hop */
                    sn_s16 dist_x = (sn_s16)(px - bx);
                    sn_s16 base_vx;
                    if (dist_x > 112) dist_x = 112;
                    if (dist_x < -112) dist_x = -112;
                    base_vx = (sn_s16)(((sn_s32)dist_x * 256) / 72); /* SA1 Task_802DEFC: (playerX - bossX) / 72 */
                    b->qvx = (sn_s16)((base_vx * sc) / 10);
                    b->qvy = (sn_s16)((-0x0480 * sc) / 10);
                    b->qgrav = (sn_s16)((0x0020 * sc * sc) / 100);
                    b->facing_left = (b->qvx < 0) ? 1u : 0u;
                    b->high_slam_flag = 0u;
                    b->state = SN_B2_HOP;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                if (b->hp <= 4u) {
                    b->hop_count++;
                }
            }
            break;

        case SN_B2_HOP:
            b->qvy = (sn_s16)(b->qvy + b->qgrav);
            b->qx += (sn_s32)b->qvx;
            b->qy += (sn_s32)b->qvy;
            bx = (sn_s16)(b->qx >> 8);
            if (bx < min_bx) {
                b->qx = SN_Q(min_bx);
                if (b->qvx < 0) b->qvx = 0;
            } else if (bx > max_bx) {
                b->qx = SN_Q(max_bx);
                if (b->qvx > 0) b->qvx = 0;
            }
            if ((sn_s16)(b->qy >> 8) >= act->boss_floor_y) {
                b->qy = SN_Q(act->boss_floor_y);
                b->qvx = 0;
                b->qvy = 0;
                b->state = SN_B2_LAND;
                b->timer = 10u;
                sn_sfx_play(SN_SFX_BOSS_SLAM);
            }
            break;

        case SN_B2_HIGH_JUMP:
            b->qvy = (sn_s16)(b->qvy + 0x0020);
            b->qy += (sn_s32)b->qvy;
            /* While high off-screen, track directly above Sonic */
            if ((sn_s16)(b->qy >> 8) < (sn_s16)(act->boss_floor_y - 200)) {
                sn_s16 tx = px;
                if (tx < min_bx) tx = min_bx;
                if (tx > max_bx) tx = max_bx;
                b->qx = SN_Q(tx);
                b->facing_left = (px < tx) ? 1u : 0u;
            }
            if ((sn_s16)(b->qy >> 8) >= act->boss_floor_y) {
                b->qy = SN_Q(act->boss_floor_y);
                b->qvy = 0;
                b->state = SN_B2_LAND;
                b->timer = 36u;
                sn_sfx_play(SN_SFX_BOSS_SLAM);
                sn_entities_spawn_particle(w, (sn_s16)(b->qx >> 8), act->boss_floor_y - 6, OBJ_SPR_EXPLOSION, 14u);
                /* Retail shockwave: damages Sonic if grounded when Egg Press slams down! */
                if (!p->in_air && p->dead_timer == 0u) {
                    sn_entities_hurt_player(w, p, (sn_s16)(b->qx >> 8));
                    b->egg_face = 1u;
                    b->face_timer = 40u;
                }
            }
            break;

        case SN_B2_LAND:
            if (b->timer > 0u) {
                b->timer--;
            } else {
                sn_s16 sc = b2_speed_scale(b->hp);
                b->state = SN_B2_REST;
                b->timer = (sn_u8)(300 / sc);
            }
            break;

        case SN_B2_REST:
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->state = SN_B2_COIL;
                b->timer = 14u;
            }
            break;

        case SN_B2_EXPLODE:
            /* Defeated Egg Mobile pod bounces on floor while exploding */
            b->qvy = (sn_s16)(b->qvy + 0x0028);
            b->qy += (sn_s32)b->qvy;
            if ((sn_s16)(b->qy >> 8) >= act->boss_floor_y) {
                b->qy = SN_Q(act->boss_floor_y);
                b->qvy = (sn_s16)(-(b->qvy >> 1));
                if (b->qvy > -0x0080) {
                    b->qvy = 0;
                }
            }
            if (b->timer > 0u) {
                if ((b->timer & 15u) == 0u) {
                    sn_s16 ox = (sn_s16)((b->timer & 16u) ? -14 : 14);
                    sn_s16 oy = (sn_s16)((b->timer & 32u) ? -22 : -8);
                    sn_entities_spawn_particle(w, (sn_s16)((b->qx >> 8) + ox), (sn_s16)((b->qy >> 8) + oy), OBJ_SPR_EXPLOSION, 14u);
                    sn_sfx_play(SN_SFX_BOSS_EXPLODE);
                }
                b->timer--;
            } else {
                b->state = SN_B2_ESCAPE;
                b->timer = 72u;
                b->qy = SN_Q(act->boss_floor_y - 24);
                b->facing_left = 1u;
            }
            break;

        case SN_B2_ESCAPE:
            bx = (sn_s16)(b->qx >> 8);
            by = (sn_s16)(b->qy >> 8);
            if (b->timer > 48u) {
                by = (sn_s16)(by - 2);
                b->facing_left = 1u;
            } else {
                b->facing_left = 0u;
                bx = (sn_s16)(bx + 3);
            }
            b->qx = SN_Q(bx);
            b->qy = SN_Q(by);
            if (bx <= p->cam_x + SN_VIRT_W + 40) {
                hflip = b->facing_left ? 0u : 1u;
                sn_entities_add_draw(w, bx, by, OBJ_SPR_EGGMOBILE, hflip);
                sn_entities_add_draw(w, bx, (sn_s16)(by - 18), OBJ_SPR_BOSS2_EGG_HURT, hflip);
            }
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->state = SN_B2_CAPSULE_DROP;
                b->qx = SN_Q(act->boss_cam_x + 88);
                b->qy = SN_Q(act->boss_floor_y - 112);
            }
            return;

        case SN_B2_CAPSULE_DROP:
            by = (sn_s16)((b->qy >> 8) + 4);
            if (by >= act->boss_floor_y) {
                by = act->boss_floor_y;
                b->state = SN_B2_CAPSULE_WAIT;
                sn_sfx_play(SN_SFX_BOSS_SLAM);
            }
            b->qy = SN_Q(by);
            bx = (sn_s16)(b->qx >> 8);
            sn_entities_add_draw(w, bx, by, OBJ_SPR_CAPSULE, 0u);
            sn_entities_add_draw(w, bx, (sn_s16)(by - 30), OBJ_SPR_CAPSULE_BTN, 0u);
            return;

        case SN_B2_CAPSULE_WAIT:
            bx = (sn_s16)(b->qx >> 8);
            by = (sn_s16)(b->qy >> 8);
            sn_entities_add_draw(w, bx, by, OBJ_SPR_CAPSULE, 0u);
            sn_entities_add_draw(w, bx, (sn_s16)(by - 30), OBJ_SPR_CAPSULE_BTN, 0u);
            dx = (sn_s16)(px - bx);
            dy = (sn_s16)(py - (by - 28));
            if (dx >= -22 && dx <= 22 && dy >= -22 && dy <= 18 &&
                (sn_player_is_attacking(p) || (p->in_air && p->qSpeedAirY >= 0))) {
                b->state = SN_B2_CAPSULE_OPEN;
                b->timer = 110u;
                sn_sfx_play(SN_SFX_BOSS_EXPLODE);
                sn_sfx_play(SN_SFX_GOAL_CLEAR);
                sn_entities_spawn_particle(w, bx, (sn_s16)(by - 24), OBJ_SPR_EXPLOSION, 16u);
                if (p->in_air) {
                    p->qSpeedAirY = -0x0400;
                    p->jumping = 0u;
                }
                p->qSpeedGround = 0;
                p->qSpeedAirX = 0;
                p->act_cleared = 1u;
                /* DV-001: Boss acts never award Chaos Emeralds. */
            }
            return;

        case SN_B2_CAPSULE_OPEN:
            bx = (sn_s16)(b->qx >> 8);
            by = (sn_s16)(b->qy >> 8);
            sn_entities_add_draw(w, bx, by, OBJ_SPR_CAPSULE_OPEN, 0u);
            if (b->timer > 0u) {
                if ((b->timer & 15u) == 0u) {
                    sn_s16 fx = (sn_s16)(bx + ((b->timer & 16u) ? -14 : 14));
                    sn_s16 fy = (sn_s16)(by - 26 - ((b->timer & 32u) ? 10 : 0));
                    sn_entities_spawn_particle(w, fx, fy, OBJ_SPR_SHIELD, 12u);
                }
                b->timer--;
            } else {
                b->state = SN_B2_DONE;
            }
            return;

        default:
            return;
    }

    bx = (sn_s16)(b->qx >> 8);
    by = (sn_s16)(b->qy >> 8);

    /* Player vs Boss 2 Egg Press combat collision (active states only) */
    if (b->state >= SN_B2_COIL && b->state <= SN_B2_REST && p->dead_timer == 0u) {
        sn_s16 body_cy = (sn_s16)(by - 24);
        dx = (sn_s16)(px - bx);
        dy = (sn_s16)(py - body_cy);
        /* Retail underside spring-piston hazard while airborne (cannot hit Egg Press from directly below!) */
        if ((b->state == SN_B2_HOP || b->state == SN_B2_HIGH_JUMP) &&
            dx >= -16 && dx <= 16 && py >= (sn_s16)(by - 14) && py <= (sn_s16)(by + 10)) {
            if (b->invuln == 0u) {
                sn_entities_hurt_player(w, p, bx);
                b->egg_face = 1u;
                b->face_timer = 36u;
            }
        } else if (dx >= -22 && dx <= 22 && dy >= -24 && dy <= 22) {
            if (sn_player_is_attacking(p) && b->invuln == 0u) {
                if (b->hp > 0u) {
                    b->hp--;
                    if (b->hp == 4u) {
                        /* SA1 boss_2_egg_press.c:113-115: trigger High-Jump Slam on next coil */
                        b->hop_count = 1u;
                    }
                }
                b->invuln = 32u;
                b->egg_face = 2u;
                b->face_timer = 32u;
                if (p->in_air) {
                    p->qSpeedAirY = -0x0480;
                    p->qSpeedAirX = (px < bx) ? -0x0240 : 0x0240;
                    p->jumping = 0u;
                } else {
                    p->qSpeedGround = (px < bx) ? -0x0380 : 0x0380;
                }
                sn_entities_spawn_particle(w, bx, body_cy, OBJ_SPR_EXPLOSION, 14u);
                if (b->hp == 0u) {
                    b->state = SN_B2_EXPLODE;
                    b->timer = 96u;
                    b->qvy = -0x0200;
                    b->egg_face = 2u;
                    b->face_timer = 120u;
                    sn_player_add_score(p, 1000u);
                    sn_sfx_play(SN_SFX_BOSS_EXPLODE);
                } else {
                    sn_sfx_play(SN_SFX_BOSS_HIT);
                }
            } else if (!sn_player_is_attacking(p) && b->invuln == 0u) {
                sn_entities_hurt_player(w, p, bx);
                b->egg_face = 1u;
                b->face_timer = 36u;
            }
        }
    }

    /* Queue Boss 2 Egg Press sprites (blink on invuln, zero-flicker 26..30 OAM cells) */
    if ((b->invuln & 4u) == 0u && by >= (sn_s16)(act->boss_cam_y - 32)) {
        sn_u8 body_spr = OBJ_SPR_BOSS2_STAND;
        sn_s16 egg_dy = -34;
        sn_u8 egg_spr = OBJ_SPR_BOSS2_EGGMAN;
        hflip = b->facing_left ? 0u : 1u;

        if (b->state == SN_B2_EXPLODE) {
            body_spr = OBJ_SPR_BOSS2_NOSPR;
            egg_dy = -16;
        } else if (b->state == SN_B2_COIL || b->state == SN_B2_LAND) {
            body_spr = OBJ_SPR_BOSS2_COIL;
            egg_dy = -24;
        } else if (b->state == SN_B2_HOP || b->state == SN_B2_HIGH_JUMP || b->state == SN_B2_INTRO_DROP) {
            body_spr = OBJ_SPR_BOSS2_JUMP;
            egg_dy = -38;
        }

        if (b->egg_face == 2u) {
            egg_spr = OBJ_SPR_BOSS2_EGG_HURT;
        } else if (b->egg_face == 1u) {
            egg_spr = OBJ_SPR_BOSS2_EGG_LAUGH;
        }

        sn_entities_add_draw(w, bx, by, body_spr, hflip);
        sn_entities_add_draw(w, bx, (sn_s16)(by + egg_dy), egg_spr, hflip);
    }
}
