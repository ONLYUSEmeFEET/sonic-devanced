#include "sn_entities.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Portable fixed-RAM multi-act entity engine (Zone 1 Act 1 & Act 2):
 *   - Data-driven via SnActDesc (interactables, item boxes, Zone 1 badniks)
 *   - Supports Act 2 gimmicks (left/down springs, hiding spikes, water bridges,
 *     mini-loop boosters, left wall poles)
 *   - Physical bouncing scattered rings on damage + pop explosion VFX + PSG SFX
 */

static sn_u16 bsearch_x(const sn_u16 *xs, sn_u16 count, sn_s16 target_x) {
    sn_u16 lo = 0u;
    sn_u16 hi = count;
    sn_u16 mid;
    while (lo < hi) {
        mid = (sn_u16)((lo + hi) >> 1);
        if ((sn_s16)xs[mid] < target_x) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

void sn_entities_begin_frame(SnEntityWorld *w) {
    w->draw_count = 0u;
    w->prio_draw_count = 0u;
}

void sn_entities_mark_prio_end(SnEntityWorld *w) {
    w->prio_draw_count = w->draw_count;
}

void sn_entities_add_draw(SnEntityWorld *w, sn_s16 x, sn_s16 y, sn_u8 spr_id, sn_u8 hflip) {
    SnDrawObj *d;
    if (w->draw_count >= SN_MAX_DRAW_OBJS) {
        return;
    }
    d = &w->draw_objs[w->draw_count++];
    d->x = x;
    d->y = y;
    d->spr_id = spr_id;
    d->hflip = hflip;
}

void sn_entities_spawn_particle(SnEntityWorld *w, sn_s16 x, sn_s16 y, sn_u8 spr_id, sn_u8 life) {
    sn_u8 i;
    for (i = 0u; i < SN_MAX_PARTICLES; ++i) {
        if (!w->particles[i].active) {
            w->particles[i].active = 1u;
            w->particles[i].spr_id = spr_id;
            w->particles[i].timer = life;
            w->particles[i].x = x;
            w->particles[i].y = y;
            return;
        }
    }
}

static void spawn_proj(SnEntityWorld *w, sn_s16 x, sn_s16 y, sn_s16 vx, sn_s16 vy, sn_u8 spr_id, sn_u8 grav) {
    sn_u8 i;
    for (i = 0u; i < SN_MAX_PROJS; ++i) {
        if (!w->projs[i].active) {
            w->projs[i].active = 1u;
            w->projs[i].spr_id = spr_id;
            w->projs[i].gravity = grav;
            w->projs[i].timer = 110u;
            w->projs[i].x = x;
            w->projs[i].y = y;
            w->projs[i].vx = vx;
            w->projs[i].vy = vy;
            return;
        }
    }
}

void sn_entities_init(SnEntityWorld *w, const SnActDesc *act) {
    sn_u8 i;
    w->act = act;
    for (i = 0u; i < SN_MAX_ACTIVE_ENEMIES; ++i) w->enemies[i].active = 0u;
    for (i = 0u; i < SN_MAX_PROJS; ++i)          w->projs[i].active = 0u;
    for (i = 0u; i < SN_MAX_SCATTER_RINGS; ++i)  w->scatter[i].active = 0u;
    for (i = 0u; i < SN_MAX_PARTICLES; ++i)      w->particles[i].active = 0u;
    for (i = 0u; i < 2u; ++i)                    w->item_broken[i] = 0u;
    for (i = 0u; i < 4u; ++i)                    w->enemy_dead[i] = 0u;
    for (i = 0u; i < 24u; ++i)                   w->checkpoint_hit[i] = 0u;
    w->draw_count = 0u;
    w->prio_draw_count = 0u;
}

void sn_entities_spawn_scatter(SnEntityWorld *w, sn_s16 wx, sn_s16 wy, sn_u8 count) {
    static const sn_s16 k_vx[16] = {
         0x0180, -0x0180,  0x0280, -0x0280,  0x0360, -0x0360,  0x0100, -0x0100,
         0x0200, -0x0200,  0x0300, -0x0300,  0x03C0, -0x03C0,  0x0140, -0x0140
    };
    static const sn_s16 k_vy[16] = {
        -0x03C0, -0x03C0, -0x0340, -0x0340, -0x0280, -0x0280, -0x0420, -0x0420,
        -0x0380, -0x0380, -0x02E0, -0x02E0, -0x0220, -0x0220, -0x03E0, -0x03E0
    };
    sn_u8 i;
    if (count > SN_MAX_SCATTER_RINGS) {
        count = SN_MAX_SCATTER_RINGS;
    }
    for (i = 0u; i < count; ++i) {
        w->scatter[i].active = 1u;
        w->scatter[i].timer = 200u;
        w->scatter[i].qx = SN_Q(wx);
        w->scatter[i].qy = SN_Q(wy);
        w->scatter[i].vx = k_vx[i];
        w->scatter[i].vy = k_vy[i];
    }
}

void sn_entities_hurt_player(SnEntityWorld *w, SnPlayerState *p, sn_s16 hazard_x) {
    sn_u8 drop = sn_player_apply_damage(p, hazard_x);
    if (drop > 0u) {
        sn_entities_spawn_scatter(w, (sn_s16)(p->qWorldX >> 8), (sn_s16)(p->qWorldY >> 8), drop);
    }
}

static void step_interactables(SnEntityWorld *w, SnPlayerState *p, sn_u8 anim_tick) {
    const SnActDesc *act = w->act;
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 min_x = p->cam_x - 32;
    sn_s16 max_x = p->cam_x + SN_VIEW_W + 32;
    sn_s16 min_y = p->cam_y - 32;
    sn_s16 max_y = p->cam_y + SN_VIEW_H + 32;
    /* Search slightly earlier so wide triggers (e.g. 416px Water Bridge) stay active across their full width */
    sn_u16 idx = bsearch_x(act->ia_x, act->ia_count, (sn_s16)(min_x - 256));

    while (idx < act->ia_count) {
        sn_s16 ix = (sn_s16)act->ia_x[idx];
        sn_s16 iy;
        sn_u8  itype;
        sn_s16 dx;
        sn_s16 dy;
        sn_u8  on_screen;

        if (ix > (sn_s16)(max_x + 256)) {
            break;
        }
        itype = act->ia_type[idx];
        /* Fast skip narrow entities outside standard X window */
        if (itype != SN_IA_WATER_BRIDGE && itype != SN_IA_TOGGLE_LAYER_FRONT && itype != SN_IA_TOGGLE_LAYER_BACK) {
            if (ix < min_x || ix > max_x) {
                idx++;
                continue;
            }
        }
        iy = (sn_s16)act->ia_y[idx];
        on_screen = (sn_u8)(ix >= min_x && ix <= max_x && iy >= min_y && iy <= max_y);
        dx = px - ix;
        dy = py - iy;

        switch (itype) {
            case SN_IA_TOGGLE_LAYER_FRONT:
            case SN_IA_TOGGLE_LAYER_BACK: {
                /* Retail trigger box uses d2/d3 tile extents (8 px units) */
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                if (bw < 16) bw = 24;
                if (bh < 16) bh = 48;
                if (px >= ix - 8 && px <= ix + bw + 8 && py >= iy - 8 && py <= iy + bh + 8) {
                    p->layer = (itype == SN_IA_TOGGLE_LAYER_FRONT) ? 0u : 1u;
                }
                break;
            }

            case SN_IA_SPRING_UP:
            case SN_IA_SPECIAL_SPRING:
                if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_SPRING_UP, 0u);
                if (dx >= -14 && dx <= 14 && dy >= -22 && dy <= 10) {
                    p->qSpeedAirY = (itype == SN_IA_SPECIAL_SPRING) ? -0x0820 : -0x0740;
                    p->in_air = 1u;
                    p->rolling = 0u;
                    p->grinding = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_SPRING_DOWN:
                if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_SPRING_UP, 0u);
                if (dx >= -14 && dx <= 14 && dy >= -8 && dy <= 22) {
                    p->qSpeedAirY = 0x0640;
                    p->in_air = 1u;
                    p->rolling = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_SPRING_RIGHT:
                if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_SPRING_RIGHT, 0u);
                if (dx >= -14 && dx <= 18 && dy >= -18 && dy <= 18) {
                    p->qSpeedGround = 0x0780;
                    p->qSpeedAirX = 0x0780;
                    p->facing_left = 0u;
                    p->control_lock = 16u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_SPRING_LEFT:
                if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_SPRING_RIGHT, 1u);
                if (dx >= -18 && dx <= 14 && dy >= -18 && dy <= 18) {
                    p->qSpeedGround = -0x0780;
                    p->qSpeedAirX = -0x0780;
                    p->facing_left = 1u;
                    p->control_lock = 16u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_SPRING_BIG_UPRIGHT:
            case SN_IA_SPRING_SMALL_UPRIGHT:
                if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_SPRING_DIAG, 0u);
                if (dx >= -16 && dx <= 16 && dy >= -20 && dy <= 12) {
                    p->qSpeedAirX = (itype == SN_IA_SPRING_BIG_UPRIGHT) ? 0x0600 : 0x0480;
                    p->qSpeedAirY = (itype == SN_IA_SPRING_BIG_UPRIGHT) ? -0x0640 : -0x04C0;
                    p->in_air = 1u;
                    p->rolling = 0u;
                    p->facing_left = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_SPRING_BIG_UPLEFT:
            case SN_IA_SPRING_SMALL_UPLEFT:
                if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_SPRING_DIAG, 1u);
                if (dx >= -16 && dx <= 16 && dy >= -20 && dy <= 12) {
                    p->qSpeedAirX = (itype == SN_IA_SPRING_BIG_UPLEFT) ? -0x0600 : -0x0480;
                    p->qSpeedAirY = (itype == SN_IA_SPRING_BIG_UPLEFT) ? -0x0640 : -0x04C0;
                    p->in_air = 1u;
                    p->rolling = 0u;
                    p->facing_left = 1u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_BOOSTER:
            case SN_IA_BOOSTER_SLIGHT_RIGHT:
            case SN_IA_MINILOOP_START_BOOST:
            case SN_IA_MINILOOP_ENTRANCE:
                if (on_screen && (itype == SN_IA_BOOSTER || itype == SN_IA_BOOSTER_SLIGHT_RIGHT)) {
                    sn_entities_add_draw(w, ix, iy, OBJ_SPR_BOOSTER, 0u);
                }
                if (dx >= -18 && dx <= 18 && dy >= -16 && dy <= 12) {
                    if (p->qSpeedGround < 0x0780) {
                        p->qSpeedGround = 0x0780;
                        sn_sfx_play(SN_SFX_BOOSTER);
                    }
                    p->qSpeedAirX = 0x0780;
                    p->facing_left = 0u;
                }
                break;

            case SN_IA_BOOSTER_SLIGHT_LEFT:
                if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_BOOSTER, 1u);
                if (dx >= -18 && dx <= 18 && dy >= -16 && dy <= 12) {
                    if (p->qSpeedGround > -0x0780) {
                        p->qSpeedGround = -0x0780;
                        sn_sfx_play(SN_SFX_BOOSTER);
                    }
                    p->qSpeedAirX = -0x0780;
                    p->facing_left = 1u;
                }
                break;

            case SN_IA_TRAMPOLINE:
            case SN_IA_BOUNCE_BLOCK:
                if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_SPRING_UP, 0u);
                if (dx >= -16 && dx <= 16 && dy >= -20 && dy <= 8 && p->qSpeedAirY >= 0) {
                    p->qSpeedAirY = -0x0620;
                    p->in_air = 1u;
                    p->rolling = 1u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_INCLINE_RAMP:
                if (dx >= -16 && dx <= 16 && dy >= -18 && dy <= 12 && p->qSpeedAirX > 0x0280) {
                    p->qSpeedAirX = 0x0640;
                    p->qSpeedAirY = -0x0520;
                    p->in_air = 1u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_WATER_BRIDGE: {
                /* Retail water bridge spans [ix + d0*8, ix + (d0 + d2)*8] (416 px in Act 2!) */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 br;
                if (bw < 48) {
                    bl = (sn_s16)(ix - 32);
                    bw = 64;
                }
                br = (sn_s16)(bl + bw);
                if (iy >= min_y && iy <= max_y) {
                    sn_s16 bx = bl + 12;
                    while (bx < br) {
                        if (bx >= min_x && bx <= max_x) {
                            sn_entities_add_draw(w, bx, iy, OBJ_SPR_PLATFORM, 0u);
                        }
                        bx = (sn_s16)(bx + 24);
                    }
                }
                if (px >= bl && px <= br && dy >= -22 && dy <= -4 && (!p->in_air || p->qSpeedAirY >= 0)) {
                    p->qWorldY = SN_Q(iy - 14);
                    if (p->in_air) {
                        p->qSpeedGround = p->qSpeedAirX;
                        p->qSpeedAirY = 0;
                        p->in_air = 0u;
                        p->rolling = 0u;
                        p->hurt_air = 0u;
                    }
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                }
                break;
            }

            case SN_IA_PLATFORM_THIN:
            case SN_IA_PLATFORM_FALLING:
            case SN_IA_PLATFORM_CRUMBLING:
                if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_PLATFORM, 0u);
                if (p->in_air && p->qSpeedAirY >= 0 && dx >= -24 && dx <= 24 && dy >= -20 && dy <= -4) {
                    p->qWorldY = SN_Q(iy - 14);
                    p->qSpeedGround = p->qSpeedAirX;
                    p->qSpeedAirY = 0;
                    p->in_air = 0u;
                    p->rolling = 0u;
                    p->hurt_air = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                }
                break;

            case SN_IA_GRIND_RAIL_START:
                if (!p->grinding && dx >= -12 && dx <= 12 && dy >= -16 && dy <= 10) {
                    p->grinding = 1u;
                    p->in_air = 0u;
                    p->rolling = 0u;
                    p->qWorldY = SN_Q(iy - 12);
                    if (p->qSpeedGround < 0x0480) p->qSpeedGround = 0x0480;
                }
                break;

            case SN_IA_GRIND_RAIL_END:
                if (p->grinding && dx >= -16 && dx <= 24 && dy >= -48 && dy <= 48) {
                    p->grinding = 0u;
                    p->in_air = 1u;
                    p->qSpeedAirX = 0x0540;
                    p->qSpeedAirY = -0x0320;
                }
                break;

            case SN_IA_WALL_POLE_RIGHT:
                if (dx >= -10 && dx <= 14 && dy >= -20 && dy <= 20 && p->qSpeedAirX < 0x0380) {
                    p->qSpeedAirX = 0x0620;
                    p->qSpeedAirY = -0x0320;
                    p->in_air = 1u;
                    p->facing_left = 0u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_WALL_POLE_LEFT:
                if (dx >= -14 && dx <= 10 && dy >= -20 && dy <= 20 && p->qSpeedAirX > -0x0380) {
                    p->qSpeedAirX = -0x0620;
                    p->qSpeedAirY = -0x0320;
                    p->in_air = 1u;
                    p->facing_left = 1u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_SPIKES_UP:
                if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_SPIKES_UP, 0u);
                if (dx >= -14 && dx <= 14 && dy >= -18 && dy <= 8) {
                    sn_entities_hurt_player(w, p, ix);
                }
                break;

            case SN_IA_SPIKES_HIDING_UP:
                if ((anim_tick & 64u) != 0u) {
                    if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_SPIKES_UP, 0u);
                    if (dx >= -14 && dx <= 14 && dy >= -18 && dy <= 8) {
                        sn_entities_hurt_player(w, p, ix);
                    }
                }
                break;

            case SN_IA_SPIKES_LEFT:
                if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_SPIKES_LEFT, 0u);
                if (dx >= -16 && dx <= 10 && dy >= -16 && dy <= 16) {
                    sn_entities_hurt_player(w, p, ix);
                }
                break;

            case SN_IA_SPIKES_RIGHT:
                if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_SPIKES_LEFT, 1u);
                if (dx >= -10 && dx <= 16 && dy >= -16 && dy <= 16) {
                    sn_entities_hurt_player(w, p, ix);
                }
                break;

            case SN_IA_CHECKPOINT:
                if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_CHECKPOINT, 0u);
                if (dx >= -12 && dx <= 12 && dy >= -36 && dy <= 10 && (idx >> 3) < 24u) {
                    sn_u8 mask = (sn_u8)(1u << (idx & 7u));
                    if (!(w->checkpoint_hit[idx >> 3] & mask)) {
                        w->checkpoint_hit[idx >> 3] |= mask;
                        p->respawn_x = ix;
                        p->respawn_y = iy - 16;
                        p->respawn_layer = p->layer;
                        sn_entities_spawn_particle(w, ix, iy - 28, OBJ_SPR_SHIELD, 16u);
                        sn_sfx_play(SN_SFX_CHECKPOINT);
                    }
                }
                break;

            case SN_IA_STAGE_GOAL:
                /* Boss acts clear on boss defeat, not by crossing an end-of-act goal marker */
                if (act->has_boss) {
                    break;
                }
                /* Draw signpost once (strictly the bottom-most goal entity in the sorted column) */
                if (on_screen && (idx + 1u == act->ia_count || act->ia_type[idx + 1u] != SN_IA_STAGE_GOAL)) {
                    sn_entities_add_draw(w, ix, iy, OBJ_SPR_GOAL, 0u);
                }
                if (!p->act_cleared && px >= ix) {
                    p->act_cleared = 1u;
                    if (p->ring_count >= 50u) {
                        p->emerald_awarded = 1u;
                        p->emeralds_mask |= act->emerald_bit;
                        sn_sfx_play(SN_SFX_EMERALD);
                    } else {
                        sn_sfx_play(SN_SFX_GOAL_CLEAR);
                    }
                }
                break;

            default:
                break;
        }
        idx++;
    }
}

static void step_itemboxes(SnEntityWorld *w, SnPlayerState *p, sn_u8 anim_tick) {
    const SnActDesc *act = w->act;
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 min_x = p->cam_x - 24;
    sn_s16 max_x = p->cam_x + SN_VIEW_W + 24;
    sn_s16 min_y = p->cam_y - 32;
    sn_s16 max_y = p->cam_y + SN_VIEW_H + 32;
    sn_u16 idx = bsearch_x(act->item_x, act->item_count, min_x);

    while (idx < act->item_count) {
        sn_s16 ix = (sn_s16)act->item_x[idx];
        sn_s16 iy;
        sn_u8  mask;
        sn_s16 dx;
        sn_s16 dy;

        if (ix > max_x) {
            break;
        }
        if ((idx >> 3) >= 2u) {
            break;
        }
        mask = (sn_u8)(1u << (idx & 7u));
        if (!(w->item_broken[idx >> 3] & mask)) {
            iy = (sn_s16)act->item_y[idx];
            if (iy < min_y || iy > max_y) {
                idx++;
                continue;
            }
            sn_entities_add_draw(w, ix, iy, OBJ_SPR_ITEMBOX, 0u);
            dx = px - ix;
            dy = py - (iy - 14);
            if (dx >= -18 && dx <= 18 && dy >= -22 && dy <= 18) {
                if (sn_player_is_attacking(p) || (p->in_air && p->qSpeedAirY > 0)) {
                    sn_u8 kind = act->item_type[idx];
                    w->item_broken[idx >> 3] |= mask;
                    sn_entities_spawn_particle(w, ix, iy - 12, OBJ_SPR_EXPLOSION, 16u);
                    sn_sfx_play(SN_SFX_POP);
                    if (p->in_air && p->qSpeedAirY > 0) {
                        p->qSpeedAirY = -0x0400;
                    }
                    switch (kind) {
                        case SN_ITEM_ONE_UP:
                            if (p->lives < 9u) p->lives++;
                            sn_sfx_play(SN_SFX_1UP);
                            break;
                        case SN_ITEM_SHIELD:
                            p->shield = SN_SHIELD_NORMAL;
                            break;
                        case SN_ITEM_SHIELD_MAGNETIC:
                            p->shield = SN_SHIELD_MAGNETIC;
                            break;
                        case SN_ITEM_INVINCIBILITY:
                            p->invinc_timer = 1200u;
                            break;
                        case SN_ITEM_SPEED_UP:
                            p->speed_timer = 1200u;
                            break;
                        case SN_ITEM_RINGS_RANDOM:
                            sn_player_add_rings(p, (sn_u16)(5u + ((anim_tick & 3u) * 5u)));
                            break;
                        case SN_ITEM_RINGS_5:
                            sn_player_add_rings(p, 5u);
                            break;
                        default:
                            sn_player_add_rings(p, 10u);
                            break;
                    }
                }
            }
        }
        idx++;
    }
}

static void spawn_nearby_enemies(SnEntityWorld *w, sn_s16 cam_x, sn_s16 cam_y) {
    const SnActDesc *act = w->act;
    sn_s16 min_x = cam_x - 32;
    sn_s16 max_x = cam_x + SN_VIEW_W + 40;
    sn_s16 min_y = cam_y - 56;
    sn_s16 max_y = cam_y + SN_VIEW_H + 56;
    sn_u16 idx = bsearch_x(act->enemy_x, act->enemy_count, min_x);

    while (idx < act->enemy_count) {
        sn_s16 ex = (sn_s16)act->enemy_x[idx];
        sn_s16 ey;
        sn_u8  etype;
        sn_u8  mask;
        sn_u8  already = 0u;
        sn_u8  slot = SN_MAX_ACTIVE_ENEMIES;
        sn_u8  i;

        if (ex > max_x) {
            break;
        }
        if ((idx >> 3) >= 4u) {
            break;
        }
        ey = (sn_s16)act->enemy_y[idx];
        if (ey < min_y || ey > max_y) {
            idx++;
            continue;
        }
        etype = act->enemy_type[idx];
        if (etype == SN_ENEMY_BOSS_1_INTRO || etype == SN_ENEMY_EGG_HAMMER_TANK) {
            idx++;
            continue;
        }
        mask = (sn_u8)(1u << (idx & 7u));
        if (!(w->enemy_dead[idx >> 3] & mask)) {
            for (i = 0u; i < SN_MAX_ACTIVE_ENEMIES; ++i) {
                if (w->enemies[i].active) {
                    if (w->enemies[i].spawn_idx == (sn_u8)idx) {
                        already = 1u;
                        break;
                    }
                } else if (slot == SN_MAX_ACTIVE_ENEMIES) {
                    slot = i;
                }
            }
            if (!already && slot < SN_MAX_ACTIVE_ENEMIES) {
                SnActiveEnemy *e = &w->enemies[slot];
                sn_s16 range_l = (sn_s16)act->enemy_d0[idx] * 8;
                sn_s16 range_w = (sn_s16)act->enemy_d2[idx] * 8;
                if (range_w < 32) range_w = 64;
                e->active = 1u;
                e->spawn_idx = (sn_u8)idx;
                e->type = etype;
                e->facing_left = 1u;
                e->x = ex;
                e->y = ey;
                e->home_x = e->x;
                e->home_y = e->y;
                e->min_x = ex + range_l;
                e->max_x = ex + range_l + range_w;
                if (e->min_x >= e->max_x) {
                    e->min_x = ex - 40;
                    e->max_x = ex + 40;
                }
                e->vx = -1;
                e->vy = 0;
                e->timer = 45u;
                e->state = 0u;
            }
        }
        idx++;
    }
}

static void step_enemies(SnEntityWorld *w, SnPlayerState *p, sn_u8 anim_tick) {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 min_y = p->cam_y - 32;
    sn_s16 max_y = p->cam_y + SN_VIEW_H + 32;
    sn_u8  i;
    sn_u8  anim_alt = (sn_u8)((anim_tick >> 3) & 1u);

    spawn_nearby_enemies(w, p->cam_x, p->cam_y);

    for (i = 0u; i < SN_MAX_ACTIVE_ENEMIES; ++i) {
        SnActiveEnemy *e = &w->enemies[i];
        sn_s16 dx;
        sn_s16 dy;
        sn_u8  spr_id;

        if (!e->active) {
            continue;
        }
        /* Despawn cleanly if far off-screen horizontally OR vertically */
        if (e->x < p->cam_x - 80 || e->x > p->cam_x + SN_VIEW_W + 96 ||
            e->y < p->cam_y - 96 || e->y > p->cam_y + SN_VIEW_H + 96) {
            e->active = 0u;
            continue;
        }

        switch (e->type) {
            case SN_ENEMY_BUZZER:
                spr_id = (anim_tick & 4u) ? OBJ_SPR_BUZZER_1 : OBJ_SPR_BUZZER;
                e->x += e->vx;
                if (e->x <= e->min_x) { e->x = e->min_x; e->vx = 1; e->facing_left = 0u; }
                if (e->x >= e->max_x) { e->x = e->max_x; e->vx = -1; e->facing_left = 1u; }
                if (e->timer > 0u) {
                    e->timer--;
                } else {
                    dx = px - e->x;
                    if (dx > -72 && dx < 72 && py > e->y - 8 && py < e->y + 80) {
                        spawn_proj(w, e->x, e->y + 6, (dx < 0) ? -2 : 2, 2, OBJ_SPR_PROJ_STING, 0u);
                        e->timer = 95u;
                    }
                }
                break;

            case SN_ENEMY_KEROKERO:
                spr_id = (e->state != 0u) ? OBJ_SPR_KEROKERO_1 : OBJ_SPR_KEROKERO;
                if (e->state == 0u) {
                    if (e->timer > 0u) {
                        e->timer--;
                    } else {
                        e->state = 1u;
                        e->facing_left = (px < e->x) ? 1u : 0u;
                        e->vx = e->facing_left ? -1 : 1;
                        e->vy = -5;
                    }
                } else {
                    e->x += e->vx;
                    e->y += e->vy;
                    e->vy++;
                    if (e->y >= e->home_y) {
                        e->y = e->home_y;
                        e->vy = 0;
                        e->state = 0u;
                        e->timer = 45u;
                    }
                }
                break;

            case SN_ENEMY_KIKI:
                spr_id = OBJ_SPR_KIKI;
                e->facing_left = (px < e->x) ? 1u : 0u;
                if (e->timer > 0u) {
                    e->timer--;
                } else {
                    dx = px - e->x;
                    if (dx > -96 && dx < 96) {
                        spawn_proj(w, e->x, e->y - 16, (dx < 0) ? -2 : 2, -4, OBJ_SPR_PROJ_BOMB, 1u);
                        e->timer = 100u;
                    }
                }
                break;

            case SN_ENEMY_GAMIGAMI:
                spr_id = anim_alt ? OBJ_SPR_GAMIGAMI_1 : OBJ_SPR_GAMIGAMI;
                e->x += e->vx;
                if (e->x <= e->min_x) { e->x = e->min_x; e->vx = 1; e->facing_left = 0u; }
                if (e->x >= e->max_x) { e->x = e->max_x; e->vx = -1; e->facing_left = 1u; }
                break;

            case SN_ENEMY_RHINOTANK:
            default:
                spr_id = anim_alt ? OBJ_SPR_RHINOTANK_1 : OBJ_SPR_RHINOTANK;
                dx = px - e->x;
                if (dx > -72 && dx < 72 && py > e->y - 36 && py < e->y + 16) {
                    e->vx = (dx < 0) ? -2 : 2;
                    e->facing_left = (dx < 0) ? 1u : 0u;
                }
                e->x += e->vx;
                if (e->x <= e->min_x) { e->x = e->min_x; e->vx = 1; e->facing_left = 0u; }
                if (e->x >= e->max_x) { e->x = e->max_x; e->vx = -1; e->facing_left = 1u; }
                break;
        }

        if (e->y >= min_y && e->y <= max_y) {
            sn_entities_add_draw(w, e->x, e->y, spr_id, e->facing_left ? 0u : 1u);
        }

        /* Player vs Badnik hitbox (expanded slightly during Insta-Shield) */
        dx = px - e->x;
        dy = py - (e->y - 12);
        {
            sn_s16 reach = (p->attack_kind == SN_ATK_INSTASHIELD) ? 24 : 16;
            if (dx >= -reach && dx <= reach && dy >= -reach && dy <= reach) {
                if (sn_player_is_attacking(p)) {
                    w->enemy_dead[e->spawn_idx >> 3] |= (sn_u8)(1u << (e->spawn_idx & 7u));
                    sn_entities_spawn_particle(w, e->x, e->y - 12, OBJ_SPR_EXPLOSION, 16u);
                    sn_sfx_play(SN_SFX_POP);
                    e->active = 0u;
                    if (p->in_air && p->qSpeedAirY > 0) {
                        p->qSpeedAirY = -0x0420;
                    }
                } else {
                    sn_entities_hurt_player(w, p, e->x);
                }
            }
        }
    }
}

static void step_projs_scatter_particles(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx) {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_u8 i;

    /* Enemy projectiles */
    for (i = 0u; i < SN_MAX_PROJS; ++i) {
        SnProj *pr = &w->projs[i];
        sn_s16 dx;
        sn_s16 dy;
        if (!pr->active) continue;
        pr->x += pr->vx;
        pr->y += pr->vy;
        if (pr->gravity && (pr->timer & 3u) == 0u) {
            pr->vy++;
        }
        pr->timer--;
        if (pr->timer == 0u || pr->x < p->cam_x - 32 || pr->x > p->cam_x + SN_VIEW_W + 32) {
            pr->active = 0u;
            continue;
        }
        sn_entities_add_draw(w, pr->x, pr->y, pr->spr_id, 0u);
        dx = px - pr->x;
        dy = py - pr->y;
        if (dx >= -12 && dx <= 12 && dy >= -14 && dy <= 14) {
            if (p->attack_kind == SN_ATK_INSTASHIELD || p->invinc_timer > 0u) {
                pr->active = 0u;
                sn_entities_spawn_particle(w, pr->x, pr->y, OBJ_SPR_EXPLOSION, 10u);
                sn_sfx_play(SN_SFX_POP);
            } else {
                pr->active = 0u;
                sn_entities_hurt_player(w, p, pr->x);
            }
        }
    }

    /* Scattered bouncing rings */
    for (i = 0u; i < SN_MAX_SCATTER_RINGS; ++i) {
        SnScatterRing *sr = &w->scatter[i];
        sn_s16 rx;
        sn_s16 ry;
        sn_s16 dx;
        sn_s16 dy;
        sn_s32 h;
        if (!sr->active) continue;
        sr->vy += 0x0018;
        sr->qx += (sn_s32)sr->vx;
        sr->qy += (sn_s32)sr->vy;
        rx = (sn_s16)(sr->qx >> 8);
        ry = (sn_s16)(sr->qy >> 8);
        if (sr->vy > 0) {
            h = sn_coll_height_y(tctx, ry + 8, rx, (sn_u32)p->layer);
            if (h > 0) {
                sr->vy = (sn_s16)(-(sr->vy * 3) >> 2);
                sr->qy -= SN_Q(4);
            }
        }
        sr->timer--;
        if (sr->timer == 0u) {
            sr->active = 0u;
            continue;
        }
        /* Re-collect after 24 frames of bounce */
        if (sr->timer < 176u && !p->hurt_air) {
            dx = px - rx;
            dy = py - ry;
            if (dx >= -16 && dx <= 16 && dy >= -18 && dy <= 18) {
                sr->active = 0u;
                sn_player_add_rings(p, 1u);
            }
        }
    }

    /* Explosion / spark VFX particles */
    for (i = 0u; i < SN_MAX_PARTICLES; ++i) {
        SnParticle *pt = &w->particles[i];
        if (!pt->active) continue;
        sn_entities_add_draw(w, pt->x, pt->y, pt->spr_id, 0u);
        pt->timer--;
        if (pt->timer == 0u) {
            pt->active = 0u;
        }
    }

    /* Active shield / Insta-Shield spark around Sonic */
    if (p->attack_kind == SN_ATK_INSTASHIELD || p->shield != SN_SHIELD_NONE || p->invinc_timer > 0u) {
        sn_entities_add_draw(w, px, py, OBJ_SPR_SHIELD, 0u);
    }
}

void sn_entities_step(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 anim_tick) {
    if (!w->act || p->dead_timer > 0u) {
        return;
    }
    /* Queue enemies before interactables/particles so badniks have priority over props */
    step_enemies(w, p, anim_tick);
    step_interactables(w, p, anim_tick);
    step_itemboxes(w, p, anim_tick);
    step_projs_scatter_particles(w, p, tctx);
}
