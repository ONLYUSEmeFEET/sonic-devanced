#include "sn_boss_z1.h"
#include "sn_math.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 1 Boss: Egg Hammer Tank II (NGHZ Act 2 arena, x = 10832..10952, floor y = 744).
 * Uses 4 compact K2GE sprite parts (29 OAM cells total):
 *   - OBJ_SPR_BOSS_BODY   (12 cells)
 *   - OBJ_SPR_BOSS_EGGMAN ( 6 cells)
 *   - OBJ_SPR_BOSS_HAMMER ( 9 cells)
 *   - OBJ_SPR_BOSS_SEG    ( 1 cell, drawn twice for arm linkage)
 */

void sn_boss_z1_init(SnBossZ1 *b, const SnActDesc *act) {
    b->state = SN_BOSS_IDLE;
    b->hp = SN_BOSS_Z1_MAX_HP;
    b->invuln = 0u;
    b->timer = 0u;
    b->facing_left = 1u;
    b->anim_tick = 0u;
    b->arm_angle = 0x10u;
    b->slam_impacted = 0u;
    if (act && act->has_boss) {
        /* Start Eggman hovering in his Egg Mobile at the retail EN[23] intro trigger (x=10544) */
        b->x = act->boss_trigger_x;
        b->y = (sn_s16)(act->boss_floor_y - 42);
        b->ham_x = b->x - 10;
        b->ham_y = b->y - 44;
    } else {
        b->x = 0;
        b->y = 0;
        b->ham_x = 0;
        b->ham_y = 0;
    }
    b->vx = -1;
}

static void update_hammer_pos(SnBossZ1 *b) {
    sn_s16 dir = b->facing_left ? -1 : 1;
    sn_s16 sx = b->x;
    sn_s16 sy = (sn_s16)(b->y - 22);
    sn_s32 ox = (36 * SN_SIN_24_8(b->arm_angle)) >> 8;
    sn_s32 oy = (36 * SN_COS_24_8(b->arm_angle)) >> 8;
    b->ham_x = (sn_s16)(sx + dir * (sn_s16)ox);
    b->ham_y = (sn_s16)(sy - (sn_s16)oy);
}

void sn_boss_z1_step(SnBossZ1 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 px;
    sn_s16 py;
    sn_s16 min_bx;
    sn_s16 max_bx;
    sn_s16 dx;
    sn_s16 dy;
    sn_s16 sx;
    sn_s16 sy;
    sn_u8  hflip;

    if (!act || !act->has_boss || b->state == SN_BOSS_DONE) {
        return;
    }

    b->anim_tick++;
    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    min_bx = (sn_s16)(act->boss_cam_x + 56);
    max_bx = (sn_s16)(act->boss_cam_x + SN_VIRT_W - 64);

    /* Phase 1: Retail Eggman flying/fleeing chase intro along the Act 2 suspension bridge */
    if (b->state == SN_BOSS_IDLE) {
        sn_s16 bob = (sn_s16)((b->anim_tick & 16u) ? -2 : 2);
        sn_s16 s2y = (sn_s16)(act->boss_floor_y - 96);
        /* Draw Eggman hovering in his Egg Mobile as soon as he scrolls into view */
        if (b->x >= p->cam.x - 32 && b->x <= p->cam.x + SN_VIRT_W + 32) {
            sn_entities_add_draw(w, b->x, (sn_s16)(b->y + bob), OBJ_SPR_EGGMOBILE, 0u);
            sn_entities_add_draw(w, b->x, (sn_s16)(b->y + bob - 18), OBJ_SPR_BOSS_EGGMAN, 0u);
            if (!b->slam_impacted) {
                /* ref: sa2-main sa1 boss_1_egg_hammer_tank.c CreateEntity_EggHammerTank_Intro */
                sn_s16 min_x = (sn_s16)(b->x - SN_VIRT_W);
                if (min_x < 0) min_x = 0;
                p->cam.min_x = min_x;
                p->cam.max_x = (sn_s16)(b->x + 64);
                sn_camera_pan_to(&p->cam, (sn_s16)(s2y - 48), (sn_s16)(s2y + SN_VIRT_H - 48));
                b->slam_impacted = 1u;
            }
            if (p->cam.x < (sn_s16)(p->cam.max_x - SN_VIRT_W)) {
                p->cam.min_x = p->cam.x;
            } else {
                p->cam.min_x = (sn_s16)(p->cam.max_x - SN_VIRT_W);
            }
            {
                sn_s16 rel_x = (sn_s16)(b->x - p->cam.x);
                if (rel_x < (sn_s16)(SN_VIRT_W - 63)) {
                    p->qSpeedGround = 0;
                    p->qSpeedAirX = 0;
                    p->last_pad_held = 0u;
                    p->cutscene_lock = 1u;
                    b->state = SN_BOSS_CHASE_SHOCK;
                    b->timer = 106u;
                    b->facing_left = 1u;
                    b->slam_impacted = 0u;
                    sn_bgm_play(SN_BGM_BOSS_INTRO);
                    return;
                }
            }
        }
        return;
    } else if (b->state == SN_BOSS_CHASE_SHOCK) {
        sn_s16 bob = (sn_s16)((b->anim_tick & 8u) ? -1 : 1);
        sn_entities_add_draw(w, b->x, (sn_s16)(b->y + bob), OBJ_SPR_EGGMOBILE, 0u);
        sn_entities_add_draw(w, b->x, (sn_s16)(b->y + bob - 18), OBJ_SPR_EGGMAN_SHOCK, 0u);
        p->qSpeedGround = 0;
        p->qSpeedAirX = 0;
        if (b->timer > 0u) {
            b->timer--;
        } else {
            b->state = SN_BOSS_CHASE_FLEE;
            b->facing_left = 0u;
            sn_camera_pan_to(&p->cam, (sn_s16)(act->boss_floor_y - 144), (sn_s16)(act->boss_floor_y + 16));
        }
        return;
    } else if (b->state == SN_BOSS_CHASE_FLEE) {
        sn_s16 bob = (sn_s16)((b->anim_tick & 8u) ? -2 : 2);
        sn_s16 target_x = (sn_s16)(act->boss_spawn_x + 64);
        sn_s16 rel_x;
        if (b->x < target_x) {
            /* SA1 Task_8025E6C: Eggman moves right at +2 px/f until past DISPLAY_WIDTH+64 */
            b->x = (sn_s16)(b->x + 2);
            if (b->x > target_x) {
                b->x = target_x;
            }
        }
        /* Latch unlock once past DISPLAY_WIDTH+64 so Sonic is never re-locked mid-run */
        if (!b->slam_impacted) {
            rel_x = (sn_s16)(b->x - p->cam.x);
            if (rel_x < (sn_s16)(SN_VIRT_W + 65)) {
                p->qSpeedGround = 0;
                p->qSpeedAirX = 0;
                p->cutscene_lock = 1u;
            } else {
                b->slam_impacted = 1u;
                p->cutscene_lock = 0u;
                if (p->cam.max_x < p->cam.x + SN_VIRT_W + 512) {
                    p->cam.max_x = (sn_s16)act->coll_map->px_width;
                }
            }
        }
        if (b->x >= p->cam.x - 32 && b->x <= p->cam.x + SN_VIRT_W + 32) {
            sn_entities_add_draw(w, b->x, (sn_s16)(b->y + bob), OBJ_SPR_EGGMOBILE, 1u);
            sn_entities_add_draw(w, b->x, (sn_s16)(b->y + bob - 18), OBJ_SPR_BOSS_EGGMAN, 1u);
        }
        /* Once Eggman clears the right side AND Sonic reaches the arena, drop Egg Hammer Tank II */
        if (b->x >= target_x && px >= (sn_s16)(act->boss_cam_x - 16)) {
            b->state = SN_BOSS_INTRO;
            b->x = act->boss_spawn_x;
            b->y = (sn_s16)(act->boss_floor_y - 64);
            b->timer = 28u;
            b->facing_left = 1u;
            b->arm_angle = 0x10u;
            b->slam_impacted = 0u;
            sn_bgm_play(SN_BGM_BOSS_1);
            update_hammer_pos(b);
        }
        return;
    }

    /* If Sonic died and respawned back at a checkpoint before the arena, reset the boss cleanly */
    if (b->state < SN_BOSS_EXPLODE && !p->cam_lock_active && px < (sn_s16)(act->boss_trigger_x - 128)) {
        sn_boss_z1_init(b, act);
        sn_bgm_play(SN_BGM_NGHZ_2);
        return;
    }

    /* Lock the camera cleanly once Sonic steps into the 160px arena */
    if (!p->cam_lock_active && px >= (sn_s16)(act->boss_cam_x + 12)) {
        p->cam_lock_active = 1u;
        p->cam_lock_x = act->boss_cam_x;
        p->cam_lock_y = act->boss_cam_y;
    }

    if (p->cam_lock_active && b->state >= SN_BOSS_INTRO && b->state <= SN_BOSS_EXPLODE) {
        sn_camera_set_boss_view(SN_BV_FOCUS_X, b->x, 0);
    }

    if (b->invuln > 0u) {
        b->invuln--;
    }

    switch (b->state) {
        case SN_BOSS_INTRO:
            if (b->y < act->boss_floor_y) {
                b->y += 2;
                if (b->y >= act->boss_floor_y) {
                    b->y = act->boss_floor_y;
                    sn_sfx_play(SN_SFX_BOSS_SLAM);
                }
            } else {
                if (b->timer > 0u) {
                    b->timer--;
                } else if (p->cam_lock_active) {
                    b->state = SN_BOSS_PATROL;
                    b->timer = 60u;
                    b->vx = -1;
                }
            }
            break;

        case SN_BOSS_PATROL: {
            sn_s16 spd = (b->hp <= 3u) ? 2 : 1;
            b->facing_left = (px < b->x) ? 1u : 0u;
            b->x = (sn_s16)(b->x + (b->vx < 0 ? -spd : spd));
            if (b->x <= min_bx) {
                b->x = min_bx;
                b->vx = 1;
            } else if (b->x >= max_bx) {
                b->x = max_bx;
                b->vx = -1;
            }
            /* Gentle idle hammer bob around +0x10 */
            b->arm_angle = (sn_u8)(0x10u + ((b->anim_tick & 16u) ? 3u : 0u));
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->facing_left = (px < b->x) ? 1u : 0u;
                b->state = SN_BOSS_WINDUP;
                b->timer = (b->hp <= 3u) ? 18u : 26u;
            }
            break;
        }

        case SN_BOSS_WINDUP:
            /* Continuously cock the 2-segment hammer arm back behind cockpit toward 0xDC (-36) */
            if ((sn_s8)b->arm_angle > -36) {
                sn_s8 na = (sn_s8)((sn_s8)b->arm_angle - 3);
                if (na < -36) na = -36;
                b->arm_angle = (sn_u8)na;
            }
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->state = SN_BOSS_SLAM;
                b->timer = 28u;
                b->slam_impacted = 0u;
            }
            break;

        case SN_BOSS_SLAM: {
            /* Fast continuous downward hammer swing (0xDC -> 0x00 -> 0x52) with floor impact! */
            sn_s8 cur_a = (sn_s8)b->arm_angle;
            sn_s8 step_a = (b->hp <= 3u) ? 10 : 8;
            if (!b->slam_impacted) {
                cur_a = (sn_s8)(cur_a + step_a);
                if (cur_a >= 0x52) {
                    cur_a = 0x52;
                    b->slam_impacted = 1u;
                    b->arm_angle = (sn_u8)cur_a;
                    update_hammer_pos(b);
                    sn_sfx_play(SN_SFX_BOSS_SLAM);
                    sn_entities_spawn_particle(w, b->ham_x, act->boss_floor_y - 4, OBJ_SPR_EXPLOSION, 10u);
                } else {
                    b->arm_angle = (sn_u8)cur_a;
                }
            } else if (b->timer > 0u) {
                b->timer--;
            } else {
                b->state = SN_BOSS_RECOVER;
                b->timer = 20u;
            }
            break;
        }

        case SN_BOSS_RECOVER:
            /* Smoothly lift hammer arm back up from 0x52 to 0x10 */
            if ((sn_s8)b->arm_angle > 0x10) {
                sn_s8 na = (sn_s8)((sn_s8)b->arm_angle - 4);
                if (na < 0x10) na = 0x10;
                b->arm_angle = (sn_u8)na;
            }
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->state = SN_BOSS_PATROL;
                b->timer = (b->hp <= 3u) ? 44u : 64u;
            }
            break;

        case SN_BOSS_EXPLODE:
            if (b->timer > 0u) {
                if ((b->timer & 15u) == 0u) {
                    sn_s16 ox = (sn_s16)((b->timer & 16u) ? -12 : 12);
                    sn_s16 oy = (sn_s16)((b->timer & 32u) ? -26 : -10);
                    sn_entities_spawn_particle(w, (sn_s16)(b->x + ox), (sn_s16)(b->y + oy), OBJ_SPR_EXPLOSION, 14u);
                    sn_sfx_play(SN_SFX_BOSS_EXPLODE);
                }
                b->timer--;
            } else {
                /* Retail Post-Boss Egg Mobile escape -> Boss Capsule drop! */
                b->state = SN_BOSS_ESCAPE;
                b->timer = 72u;
                b->y = (sn_s16)(act->boss_floor_y - 24);
                b->facing_left = 1u;
            }
            break;

        case SN_BOSS_ESCAPE:
            if (b->timer > 48u) {
                b->y = (sn_s16)(b->y - 2);
                b->facing_left = 1u;
            } else {
                b->facing_left = 0u;
                b->x = (sn_s16)(b->x + 3);
            }
            if (b->x <= p->cam_x + SN_VIRT_W + 40) {
                hflip = b->facing_left ? 0u : 1u;
                sn_entities_add_draw(w, b->x, b->y, OBJ_SPR_EGGMOBILE, hflip);
                sn_entities_add_draw(w, b->x, (sn_s16)(b->y - 18), OBJ_SPR_EGGMAN_SHOCK, hflip);
            }
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->state = SN_BOSS_CAPSULE_DROP;
                b->x = (sn_s16)(act->boss_cam_x + (SN_VIRT_W / 2));
                b->y = (sn_s16)(act->boss_floor_y - 112);
            }
            return;

        case SN_BOSS_CAPSULE_DROP:
            b->y = (sn_s16)(b->y + 4);
            if (b->y >= act->boss_floor_y) {
                b->y = act->boss_floor_y;
                b->state = SN_BOSS_CAPSULE_WAIT;
                sn_sfx_play(SN_SFX_BOSS_SLAM);
            }
            sn_entities_add_draw(w, b->x, b->y, OBJ_SPR_CAPSULE, 0u);
            sn_entities_add_draw(w, b->x, (sn_s16)(b->y - 31), OBJ_SPR_CAPSULE_BTN, 0u);
            return;

        case SN_BOSS_CAPSULE_WAIT:
            sn_entities_add_draw(w, b->x, b->y, OBJ_SPR_CAPSULE, 0u);
            sn_entities_add_draw(w, b->x, (sn_s16)(b->y - 31), OBJ_SPR_CAPSULE_BTN, 0u);
            dx = (sn_s16)(px - b->x);
            dy = (sn_s16)(py - b->y);
            if (dx >= -24 && dx <= 24 && dy >= -54 && dy <= 4) {
                if ((dy <= -20 && (!p->in_air || p->qSpeedAirY >= 0)) || sn_player_is_attacking(p)) {
                    b->state = SN_BOSS_CAPSULE_OPEN;
                    b->timer = 110u;
                    p->in_air = 1u;
                    p->qSpeedAirY = -0x0380;
                    p->qSpeedAirX = (px < b->x) ? -0x0180 : 0x0180;
                    p->jumping = 0u;
                    p->rolling = 0u;
                    sn_entities_spawn_particle(w, b->x, (sn_s16)(b->y - 24), OBJ_SPR_EXPLOSION, 16u);
                    sn_entities_spawn_particle(w, (sn_s16)(b->x - 14), (sn_s16)(b->y - 18), OBJ_SPR_EXPLOSION, 16u);
                    sn_entities_spawn_particle(w, (sn_s16)(b->x + 14), (sn_s16)(b->y - 18), OBJ_SPR_EXPLOSION, 16u);
                    sn_sfx_play(SN_SFX_BOSS_EXPLODE);
                    if (!p->act_cleared) {
                        p->act_cleared = 1u;
                        /* DV-001: Boss acts never award Chaos Emeralds. */
                        sn_sfx_play(SN_SFX_GOAL_CLEAR);
                    }
                }
            }
            return;

        case SN_BOSS_CAPSULE_OPEN:
            sn_entities_add_draw(w, b->x, b->y, OBJ_SPR_CAPSULE_OPEN, 0u);
            if (b->timer > 70u && (b->timer & 7u) == 0u) {
                sn_s16 sx_off = (sn_s16)((b->timer & 8u) ? -14 : 14);
                sn_entities_spawn_particle(w, (sn_s16)(b->x + sx_off), (sn_s16)(b->y - 26), OBJ_SPR_SHIELD, 12u);
            }
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->state = SN_BOSS_DONE;
            }
            return;

        default:
            break;
    }

    update_hammer_pos(b);

    /* Combat hitboxes while fight is live */
    if (b->state >= SN_BOSS_PATROL && b->state <= SN_BOSS_RECOVER && p->dead_timer == 0u) {
        /* 1. Hammer head hazard during active downward swing and ground slam */
        if (b->state == SN_BOSS_SLAM && (sn_s8)b->arm_angle >= 0x18) {
            dx = px - b->ham_x;
            dy = py - b->ham_y;
            if (dx >= -14 && dx <= 14 && dy >= -14 && dy <= 14) {
                sn_entities_hurt_player(w, p, b->ham_x);
            }
        }

        /* 2. Tank chassis / Eggman cockpit collision */
        dx = px - b->x;
        dy = py - (sn_s16)(b->y - 20);
        if (dx >= -22 && dx <= 22 && dy >= -22 && dy <= 18) {
            if (sn_player_is_attacking(p)) {
                if (b->invuln == 0u) {
                    b->hp--;
                    b->invuln = 30u;
                    sn_entities_spawn_particle(w, b->x, (sn_s16)(b->y - 24), OBJ_SPR_EXPLOSION, 14u);
                    p->in_air = 1u;
                    p->qSpeedAirY = -0x03E0;
                    p->qSpeedAirX = (px < b->x) ? -0x0260 : 0x0260;
                    if (b->hp == 0u) {
                        b->state = SN_BOSS_EXPLODE;
                        b->timer = 88u;
                        sn_player_add_score(p, 1000u);
                        sn_sfx_play(SN_SFX_BOSS_EXPLODE);
                    } else {
                        sn_sfx_play(SN_SFX_BOSS_HIT);
                    }
                }
            } else if (b->invuln == 0u) {
                sn_entities_hurt_player(w, p, b->x);
            }
        }
    }

    /* Draw Egg Hammer Tank II (blinks during 30-frame hit invulnerability) */
    if (b->state != SN_BOSS_DONE && (b->invuln == 0u || (b->invuln & 4u) == 0u)) {
        hflip = b->facing_left ? 0u : 1u;
        sx = b->x;
        sy = (sn_s16)(b->y - 22);
        sn_entities_add_draw(w, b->x, b->y, OBJ_SPR_BOSS_BODY, hflip);
        sn_entities_add_draw(w, b->x, (sn_s16)(b->y - 20), OBJ_SPR_BOSS_EGGMAN, hflip);
        /* Two arm linkage segments centered cleanly between tank shoulder and hammer head */
        dx = (sn_s16)(b->ham_x - sx);
        dy = (sn_s16)(b->ham_y - sy);
        sn_entities_add_draw(w, (sn_s16)(sx + ((dx * 3) >> 3)), (sn_s16)(sy + ((dy * 3) >> 3)), OBJ_SPR_BOSS_SEG, 0u);
        sn_entities_add_draw(w, (sn_s16)(sx + ((dx * 5) >> 3)), (sn_s16)(sy + ((dy * 5) >> 3)), OBJ_SPR_BOSS_SEG, 0u);
        sn_entities_add_draw(w, b->ham_x, b->ham_y, OBJ_SPR_BOSS_HAMMER, hflip);
    }
}
