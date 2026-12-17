#include "sn_boss_z1.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 1 Boss: Egg Hammer Tank II (NGHZ Act 2 arena, x = 10816..10976, floor y = 744).
 * Uses 4 compact K2GE sprite parts (21 tiles, 22 OAM sprites total):
 *   - OBJ_SPR_BOSS_BODY   (12 cells)
 *   - OBJ_SPR_BOSS_EGGMAN ( 4 cells)
 *   - OBJ_SPR_BOSS_HAMMER ( 4 cells)
 *   - OBJ_SPR_BOSS_SEG    ( 1 cell, drawn twice for arm linkage)
 */

void sn_boss_z1_init(SnBossZ1 *b, const SnActDesc *act) {
    b->state = SN_BOSS_IDLE;
    b->hp = SN_BOSS_Z1_MAX_HP;
    b->invuln = 0u;
    b->timer = 0u;
    b->facing_left = 1u;
    if (act && act->has_boss) {
        b->x = act->boss_spawn_x;
        b->y = act->boss_floor_y - 64;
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
    switch (b->state) {
        case SN_BOSS_WINDUP:
            /* Raised high behind/over cockpit as clear telegraph */
            b->ham_x = (sn_s16)(b->x - dir * 10);
            b->ham_y = (sn_s16)(b->y - 46);
            break;

        case SN_BOSS_SLAM:
            /* Heavy forward slam onto the beach floor */
            b->ham_x = (sn_s16)(b->x + dir * 32);
            b->ham_y = (sn_s16)(b->y - 8);
            break;

        case SN_BOSS_RECOVER:
            /* Lifting hammer back up to mid-arc */
            b->ham_x = (sn_s16)(b->x + dir * 20);
            b->ham_y = (sn_s16)(b->y - 34);
            break;

        default:
            /* Patrol carry posture above tank */
            b->ham_x = (sn_s16)(b->x + dir * 8);
            b->ham_y = (sn_s16)(b->y - 40);
            break;
    }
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

    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    min_bx = (sn_s16)(act->boss_cam_x + 48);
    max_bx = (sn_s16)(act->boss_cam_x + SN_VIEW_W - 44);

    if (b->state == SN_BOSS_IDLE) {
        if (px >= act->boss_trigger_x) {
            b->state = SN_BOSS_INTRO;
            b->x = act->boss_spawn_x;
            b->y = act->boss_floor_y - 64;
            b->timer = 30u;
            b->facing_left = 1u;
            update_hammer_pos(b);
            sn_bgm_play(SN_BGM_BOSS_1);
        }
        return;
    }

    /* If Sonic died and respawned back at a checkpoint before the arena, reset the boss cleanly */
    if (b->state < SN_BOSS_EXPLODE && !p->cam_lock_active && px < (sn_s16)(act->boss_trigger_x - 64)) {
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
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->state = SN_BOSS_SLAM;
                b->timer = 24u;
                update_hammer_pos(b);
                sn_sfx_play(SN_SFX_BOSS_SLAM);
                sn_entities_spawn_particle(w, b->ham_x, act->boss_floor_y - 4, OBJ_SPR_EXPLOSION, 10u);
            }
            break;

        case SN_BOSS_SLAM:
            if (b->timer > 0u) {
                b->timer--;
            } else {
                b->state = SN_BOSS_RECOVER;
                b->timer = 20u;
            }
            break;

        case SN_BOSS_RECOVER:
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
                b->state = SN_BOSS_DONE;
                if (!p->act_cleared) {
                    p->act_cleared = 1u;
                    if (p->ring_count >= 50u) {
                        p->emerald_awarded = 1u;
                        p->emeralds_mask |= act->emerald_bit;
                        sn_sfx_play(SN_SFX_EMERALD);
                    } else {
                        sn_sfx_play(SN_SFX_GOAL_CLEAR);
                    }
                }
            }
            break;

        default:
            break;
    }

    update_hammer_pos(b);

    /* Combat hitboxes while fight is live */
    if (b->state >= SN_BOSS_PATROL && b->state <= SN_BOSS_RECOVER && p->dead_timer == 0u) {
        /* 1. Hammer head hazard during active ground slam */
        if (b->state == SN_BOSS_SLAM) {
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
