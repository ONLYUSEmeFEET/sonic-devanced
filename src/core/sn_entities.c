#include "sn_entities.h"
#include "sn_math.h"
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
    for (i = 0u; i < SN_MAX_PLATS; ++i)          w->plats[i].active = 0u;
    for (i = 0u; i < 2u; ++i)                    w->item_broken[i] = 0u;
    for (i = 0u; i < 4u; ++i)                    w->enemy_dead[i] = 0u;
    for (i = 0u; i < 24u; ++i)                   w->checkpoint_hit[i] = 0u;
    w->draw_count = 0u;
    w->prio_draw_count = 0u;
    w->anim_ia_idx = 0xFFu;
    w->anim_ia_timer = 0u;
    w->goal_spin_timer = 0u;
    w->steam_tick = 0u;
    w->ride_kind = 0u;
    w->ride_ia_idx = 0xFFu;
    w->ride_substate = 0u;
    w->ride_node_order = 0u;
    w->ride_timer = 0u;
    w->ride_cooldown = 0u;
    w->ride_ox = 0;
    w->ride_oy = 0;
    w->ride_tx = 0;
    w->ride_ty = 0;
    w->ride_qvel = 0;
    w->ride_qacc = 0;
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

/* Exact retail Sonic Advance 1 spring speed tiers (sData0Accel[4]: 7.5, 9.0, 10.5, 12.0 px/f) */
static sn_s16 spring_accel(sn_s8 d0, sn_s8 d1) {
    sn_u8 tier;
    if (d0 >= 4) {
        sn_s16 custom = (sn_s16)((sn_u16)(sn_u8)d1 << 4);
        if (custom >= 0x0400 && custom <= 0x0D00) {
            return custom;
        }
    }
    tier = (sn_u8)d0 & 3u;
    if (tier == 1u) return 0x0900;
    if (tier == 2u) return 0x0A80;
    if (tier == 3u) return 0x0C00;
    return 0x0780;
}

static SnPlatState *find_or_alloc_plat(SnEntityWorld *w, sn_u8 ia_idx) {
    sn_u8 i;
    sn_u8 free_slot = SN_MAX_PLATS;
    for (i = 0u; i < SN_MAX_PLATS; ++i) {
        if (w->plats[i].active) {
            if (w->plats[i].ia_idx == ia_idx) {
                return &w->plats[i];
            }
        } else if (free_slot == SN_MAX_PLATS) {
            free_slot = i;
        }
    }
    if (free_slot < SN_MAX_PLATS) {
        SnPlatState *pl = &w->plats[free_slot];
        pl->active = 1u;
        pl->ia_idx = ia_idx;
        pl->state = 0u;
        pl->timer = 0u;
        pl->fall_y = 0;
        return pl;
    }
    return (SnPlatState *)0;
}

/* Exact retail steam_exhaust.c parabolic lid height (160-frame cycle, -84 px peak + 2 bounces) */
static sn_s16 steam_lid_offset(sn_u8 t) {
    sn_s32 n;
    sn_s32 y;
    if (t == 0u || t >= 110u) {
        return 0;
    }
    if (t < 70u) {
        n = (sn_s32)t;
        y = (-1280 * n + ((37 * n * (n + 1)) >> 1)) >> 8;
    } else if (t < 98u) {
        n = (sn_s32)(t - 69u);
        y = (-509 * n + ((37 * n * (n + 1)) >> 1)) >> 8;
    } else {
        n = (sn_s32)(t - 97u);
        y = (-204 * n + ((37 * n * (n + 1)) >> 1)) >> 8;
    }
    return (y > 0) ? 0 : (sn_s16)y;
}

/* Exact retail swinging_hook.c pendulum bob coordinates (48 px arc, d0 adds 180-deg phase) */
static sn_s16 swing_hook_x(sn_s16 ox, sn_u8 anim_tick, sn_u8 phase) {
    sn_u8 ang = (sn_u8)((anim_tick << 1) + phase);
    return (sn_s16)(ox + (((sn_s32)44 * SN_SIN_24_8(ang)) >> 8));
}

static sn_s16 swing_hook_y(sn_s16 ox, sn_s16 oy, sn_s16 hx) {
    sn_s16 adx = (hx >= ox) ? (sn_s16)(hx - ox) : (sn_s16)(ox - hx);
    return (sn_s16)(oy + 48 - (((sn_s32)adx * (sn_s32)adx) >> 6));
}

static void step_active_ride(SnEntityWorld *w, SnPlayerState *p, sn_u8 anim_tick) {
    sn_u8 jump_mask = p->control_swap ? SN_IN_A : SN_IN_B;
    sn_u8 pad_held = p->last_pad_held;
    sn_u8 pad_pressed = p->last_pad_pressed;
    sn_s16 rpx = (sn_s16)(p->qWorldX >> 8);
    sn_s16 rpy = (sn_s16)(p->qWorldY >> 8);

    if (p->dead_timer > 0u || p->hurt_air) {
        w->ride_kind = 0u;
        w->ride_cooldown = 30u;
        p->ia_override = 0u;
        p->hanging = 0u;
        return;
    }

    p->ia_override = 1u;
    p->on_platform = 0u;
    p->rotation = 0u;
    p->ground_mode = 0u;

    if (w->ride_kind == 1u) {
        /* Retail hook_rail.c Type 1 (d0!=0): 480 px accelerating 2:1 right/down zipline */
        w->ride_qacc = (sn_s16)(w->ride_qacc + 0x0010);
        if (w->ride_qacc > 0x0900) w->ride_qacc = 0x0900;
        w->ride_qvel += (sn_s32)w->ride_qacc;
        p->qWorldX = SN_Q(w->ride_ox - 6) + w->ride_qvel;
        p->qWorldY = SN_Q(w->ride_oy + 36) + (w->ride_qvel >> 1);
        p->qSpeedAirX = w->ride_qacc;
        p->qSpeedGround = w->ride_qacc;
        p->qSpeedAirY = 0;
        p->facing_left = 0u;
        p->in_air = 0u;
        p->hanging = 1u;
        p->grinding = 0u;
        p->rolling = 0u;
        sn_entities_add_draw(w, (sn_s16)((p->qWorldX >> 8) + 5), (sn_s16)((p->qWorldY >> 8) - 36), OBJ_SPR_SBZ_HOOK_RAIL, 0u);
        if ((w->ride_qvel >> 8) >= 480) {
            w->ride_kind = 0u;
            w->ride_cooldown = 20u;
            p->ia_override = 0u;
            p->hanging = 0u;
            p->grinding = 0u;
            p->in_air = 0u;
            p->qWorldY -= SN_Q(10);
            p->qSpeedGround = w->ride_qacc;
            p->qSpeedAirX = w->ride_qacc;
            p->qSpeedAirY = 0;
        }
    } else if (w->ride_kind == 6u) {
        /* Retail hook_rail.c Type 0 (d0==0): 2-stage switchback zipline (-244 px left -> reverse right) */
        if (w->ride_substate == 0u) {
            w->ride_qacc = (sn_s16)(w->ride_qacc - 0x0009);
            if (w->ride_qacc < -0x0600) w->ride_qacc = -0x0600;
            w->ride_qvel += (sn_s32)w->ride_qacc;
            p->qWorldX = SN_Q(w->ride_ox - 6) + w->ride_qvel;
            p->qWorldY = SN_Q(w->ride_oy + 38) - (w->ride_qvel >> 1);
            p->facing_left = 1u;
            if ((w->ride_qvel >> 8) <= -244) {
                w->ride_substate = 1u;
                w->ride_qacc = 0x0100;
                p->facing_left = 0u;
            }
        } else {
            w->ride_qacc = (sn_s16)(w->ride_qacc + 0x0014);
            if (w->ride_qacc > 0x0900) w->ride_qacc = 0x0900;
            w->ride_qvel += (sn_s32)w->ride_qacc;
            p->qWorldX = SN_Q(w->ride_ox - 6) + w->ride_qvel;
            p->qWorldY = SN_Q(w->ride_oy + 276) + (w->ride_qvel >> 1);
            p->facing_left = 0u;
            if ((w->ride_qvel >> 8) >= 2) {
                w->ride_kind = 0u;
                w->ride_cooldown = 20u;
                p->ia_override = 0u;
                p->hanging = 0u;
                p->grinding = 0u;
                p->in_air = 0u;
                p->qWorldY -= SN_Q(10);
                p->qSpeedGround = w->ride_qacc;
                p->qSpeedAirX = w->ride_qacc;
                p->qSpeedAirY = 0;
            }
        }
        p->qSpeedAirX = w->ride_qacc;
        p->qSpeedGround = w->ride_qacc;
        p->qSpeedAirY = 0;
        p->in_air = 0u;
        if (w->ride_kind == 6u) p->hanging = 1u;
        p->grinding = 0u;
        p->rolling = 0u;
        sn_entities_add_draw(w, (sn_s16)((p->qWorldX >> 8) + 5), (sn_s16)((p->qWorldY >> 8) - 36), OBJ_SPR_SBZ_HOOK_RAIL, 0u);
    } else if (w->ride_kind == 2u) {
        /* Retail swinging_hook.c: hangs on pendulum until Jump dismount (-Q(5.0) Y, +/-Q(2.0) X) */
        sn_s16 hx = swing_hook_x(w->ride_ox, anim_tick, w->ride_substate);
        sn_s16 hy = swing_hook_y(w->ride_ox, w->ride_oy, hx);
        p->qWorldX = SN_Q(hx);
        p->qWorldY = SN_Q(hy + 18);
        p->qSpeedAirX = 0;
        p->qSpeedAirY = 0;
        p->qSpeedGround = 0;
        p->in_air = 0u;
        p->hanging = 1u;
        p->grinding = 0u;
        p->rolling = 0u;
        sn_entities_add_draw(w, hx, hy, OBJ_SPR_SBZ_SWING_HOOK, 0u);
        if (pad_pressed & jump_mask) {
            w->ride_kind = 0u;
            w->ride_cooldown = 24u;
            p->ia_override = 0u;
            p->hanging = 0u;
            p->grinding = 0u;
            p->in_air = 1u;
            p->jumping = 0u;
            p->rolling = 1u;
            p->qSpeedAirY = -0x0500;
            if (pad_held & SN_IN_LEFT) {
                p->qSpeedAirX = -0x0200;
                p->facing_left = 1u;
            } else if (pad_held & SN_IN_RIGHT) {
                p->qSpeedAirX = 0x0200;
                p->facing_left = 0u;
            } else {
                p->qSpeedAirX = 0;
            }
            p->qSpeedGround = p->qSpeedAirX;
            sn_sfx_play(SN_SFX_JUMP);
        }
    } else if (w->ride_kind == 3u) {
        /* Retail crane_claw_and_lift.c: 4f snap -> 30f 48px vertical lift -> 2 px/f right carry -> drop */
        sn_s16 cx = rpx;
        sn_s16 cy = w->ride_oy;
        if (w->ride_substate == 0u) {
            cx = w->ride_ox;
            cy = (sn_s16)(w->ride_oy + 48);
            if (w->ride_timer > 0u) {
                w->ride_timer--;
            } else {
                w->ride_substate = 1u;
                w->ride_timer = 30u;
            }
        } else if (w->ride_substate == 1u) {
            cx = w->ride_ox;
            if (w->ride_timer > 0u) {
                w->ride_timer--;
            }
            cy = (sn_s16)(w->ride_oy + (sn_s16)(((sn_s32)w->ride_timer * 48) / 30));
            if (w->ride_timer == 0u) {
                w->ride_substate = 2u;
            }
        } else {
            cx = (sn_s16)(rpx + 2);
            cy = w->ride_oy;
            if (cx >= w->ride_tx) {
                cx = w->ride_tx;
                w->ride_kind = 0u;
                w->ride_cooldown = 36u;
                p->ia_override = 0u;
                p->hanging = 0u;
                p->grinding = 0u;
                p->in_air = 1u;
                p->jumping = 0u;
                p->qSpeedAirX = 0;
                p->qSpeedAirY = 0;
                p->qSpeedGround = 0;
            }
        }
        p->qWorldX = SN_Q(cx);
        p->qWorldY = SN_Q(cy + 20);
        p->qSpeedAirX = 0;
        p->qSpeedAirY = 0;
        p->qSpeedGround = 0;
        p->facing_left = 0u;
        if (w->ride_kind == 3u) {
            p->in_air = 0u;
            p->hanging = 1u;
            p->grinding = 0u;
            p->rolling = 0u;
        }
        sn_entities_add_draw(w, cx, cy, OBJ_SPR_SBZ_CRANE_CLAW, 0u);
    } else if (w->ride_kind == 4u) {
        /* Retail pipe.c / track.c: 8 px/f smooth tube transit with monotonic u3 node order */
        sn_s16 ddx = (sn_s16)(w->ride_tx - rpx);
        sn_s16 ddy = (sn_s16)(w->ride_ty - rpy);
        sn_s16 step = 8;
        if (ddx > step) rpx = (sn_s16)(rpx + step);
        else if (ddx < -step) rpx = (sn_s16)(rpx - step);
        else rpx = w->ride_tx;
        if (ddy > step) rpy = (sn_s16)(rpy + step);
        else if (ddy < -step) rpy = (sn_s16)(rpy - step);
        else rpy = w->ride_ty;
        p->qWorldX = SN_Q(rpx);
        p->qWorldY = SN_Q(rpy);
        p->qSpeedAirX = (ddx > 0) ? 0x0600 : ((ddx < 0) ? -0x0600 : 0);
        p->qSpeedAirY = (ddy > 0) ? 0x0600 : ((ddy < 0) ? -0x0600 : 0);
        p->qSpeedGround = p->qSpeedAirX;
        p->in_air = 1u;
        p->rolling = 1u;
        if (rpx == w->ride_tx && rpy == w->ride_ty) {
            w->ride_kind = 0u;
            w->ride_cooldown = 10u;
            p->ia_override = 0u;
        }
    } else if (w->ride_kind == 5u) {
        /* Retail swing_rope.c: horizontal spinning trapeze bar with Jump +/-Q(6.75) launch */
        if (w->ride_qacc < 0x00E8) {
            w->ride_qacc = (sn_s16)(w->ride_qacc + 0x0010);
        }
        if (pad_held & SN_IN_RIGHT) {
            w->ride_qacc = (sn_s16)(w->ride_qacc + 0x0010);
        } else if ((pad_held & SN_IN_LEFT) && w->ride_qacc > 0x00E8) {
            w->ride_qacc = (sn_s16)(w->ride_qacc - 0x0010);
        }
        if (w->ride_qacc > 0x0900) w->ride_qacc = 0x0900;
        p->qWorldX += (sn_s32)w->ride_qacc;
        p->qWorldY = SN_Q(w->ride_oy + 1);
        p->qSpeedAirX = w->ride_qacc;
        p->qSpeedGround = w->ride_qacc;
        p->qSpeedAirY = 0;
        p->facing_left = 0u;
        p->in_air = 0u;
        p->rolling = 1u;
        p->grinding = 0u;
        w->ride_timer++;
        if (w->ride_timer >= 30u) {
            w->ride_timer = 0u;
        }
        if (pad_pressed & jump_mask) {
            w->ride_kind = 0u;
            w->ride_cooldown = 20u;
            p->ia_override = 0u;
            p->in_air = 1u;
            p->jumping = 0u;
            p->rolling = 1u;
            p->qWorldY = SN_Q(w->ride_oy + 9);
            p->qSpeedAirX = 0;
            p->qSpeedGround = 0;
            if (pad_held & SN_IN_UP) {
                p->qSpeedAirY = -0x06C0;
            } else if (pad_held & SN_IN_DOWN) {
                p->qSpeedAirY = 0x06C0;
            } else {
                p->qSpeedAirY = (w->ride_timer >= 15u) ? 0x06C0 : -0x06C0;
            }
            sn_sfx_play(SN_SFX_SPRING);
        } else if ((sn_s16)(p->qWorldX >> 8) > w->ride_tx) {
            w->ride_kind = 0u;
            w->ride_cooldown = 16u;
            p->ia_override = 0u;
            p->hidden = 0u;
            p->in_air = 1u;
            p->jumping = 0u;
            p->qSpeedAirX = w->ride_qacc;
            p->qSpeedGround = w->ride_qacc;
            p->qSpeedAirY = 0;
        }
    } else if (w->ride_kind == 7u) {
        /* Retail IA 66 SBZ Drop Chute: straight vertical descent through shaft */
        sn_s16 ny = (sn_s16)(rpy + 8);
        if (ny >= w->ride_ty) {
            ny = w->ride_ty;
            w->ride_kind = 0u;
            w->ride_cooldown = 16u;
            p->ia_override = 0u;
            p->hidden = 0u;
            p->in_air = 1u;
            p->rolling = 1u;
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0x0500;
            p->qSpeedGround = 0;
        }
        p->qWorldX = SN_Q(w->ride_tx);
        p->qWorldY = SN_Q(ny);
        p->rolling = 1u;
    } else if (w->ride_kind == 8u) {
        /* Retail IA 111 Pipe Exit glide: clears pipe mouth cleanly before restoring free collision */
        p->qWorldX += (sn_s32)w->ride_qacc;
        p->qWorldY += (sn_s32)w->ride_ty;
        p->qSpeedAirX = w->ride_qacc;
        p->qSpeedAirY = w->ride_ty;
        p->qSpeedGround = w->ride_qacc;
        p->in_air = 1u;
        p->rolling = 1u;
        if (w->ride_timer > 0u) {
            w->ride_timer--;
        } else {
            w->ride_kind = 0u;
            w->ride_cooldown = 20u;
            p->ia_override = 0u;
        }
    } else {
        w->ride_kind = 0u;
        p->ia_override = 0u;
    }
}

static void step_interactables(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 anim_tick) {
    const SnActDesc *act = w->act;
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 min_x = p->cam_x - 32;
    sn_s16 max_x = p->cam_x + SN_VIEW_W + 32;
    sn_s16 min_y = p->cam_y - 32;
    sn_s16 max_y = p->cam_y + SN_VIEW_H + 32;
    /* Search slightly earlier so wide triggers (e.g. 416px Water Bridge) stay active across their full width */
    sn_u16 idx = bsearch_x(act->ia_x, act->ia_count, (sn_s16)(min_x - 256));
    sn_u8  stood_on_any = 0u;
    sn_u8  pi;
    sn_u8  boost_spr;

    if (w->anim_ia_timer > 0u) w->anim_ia_timer--;
    if (w->goal_spin_timer > 0u) w->goal_spin_timer--;
    {
        sn_u8 bt = (sn_u8)((anim_tick >> 2) & 3u);
        if (bt == 1u) boost_spr = OBJ_SPR_BOOSTER_1;
        else if (bt == 2u) boost_spr = OBJ_SPR_BOOSTER_2;
        else boost_spr = OBJ_SPR_BOOSTER;
    }

    /* Reset dynamic falling/crumbling platforms & gates once scrolled far off-screen */
    for (pi = 0u; pi < SN_MAX_PLATS; ++pi) {
        if (w->plats[pi].active) {
            sn_u8 iai = w->plats[pi].ia_idx;
            if (iai >= act->ia_count) {
                w->plats[pi].active = 0u;
            } else {
                sn_s16 plx = (sn_s16)act->ia_x[iai];
                if (plx < p->cam_x - 224 || plx > p->cam_x + SN_VIEW_W + 224) {
                    w->plats[pi].active = 0u;
                }
            }
        }
    }

    /* Advance exact retail 160-frame steam exhaust cycle */
    w->steam_tick++;
    if (w->steam_tick >= 160u) {
        w->steam_tick = 0u;
    }

    /* Update active Zone 2 ride / tube / crane / rope gimmick before scanning IAs */
    if (w->ride_cooldown > 0u) {
        w->ride_cooldown--;
    }
    if (w->ride_kind != 0u) {
        step_active_ride(w, p, anim_tick);
        px = (sn_s16)(p->qWorldX >> 8);
        py = (sn_s16)(p->qWorldY >> 8);
    } else {
        if (p->ia_override != 0u) p->ia_override = 0u;
        if (p->hanging != 0u) p->hanging = 0u;
    }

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
        if (itype != SN_IA_WATER_BRIDGE &&
            itype != SN_IA_WATERFALL &&
            itype != SN_IA_SHRUBBERY &&
            itype != SN_IA_INCLINE_RAMP &&
            itype != SN_IA_TOGGLE_LAYER_FRONT &&
            itype != SN_IA_TOGGLE_LAYER_BACK &&
            itype != SN_IA_PLATFORM_THIN &&
            itype != SN_IA_MINILOOP_START_BOOST &&
            itype != SN_IA_MINILOOP_EXIT &&
            itype != SN_IA_MINILOOP_ENTRANCE &&
            itype != SN_IA_FORCE_SPIN &&
            itype != SN_IA_FORCED_SLIDE &&
            itype != SN_IA_HALFPIPE_START &&
            itype != SN_IA_HALFPIPE_END &&
            itype != SN_IA_CONVEYOR_BELT &&
            itype != SN_IA_LAVA &&
            itype != SN_IA_SECURITY_GATE &&
            itype != SN_IA_SWING_ROPE &&
            itype != SN_IA_CRANE_CLAW &&
            itype != SN_IA_TRACK &&
            itype != SN_IA_PIPE_EXIT &&
            itype != SN_IA_SBZ_DROP_PIPE) {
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
            case SN_IA_DECORATION_ROCK: {
                /* Retail SA1_ANIM_ROCK (decoration.c): breakable boulder (6 in Zone 1) */
                sn_u8 r_broken = 0u;
                if ((idx >> 3) < 24u) {
                    sn_u8 mask = (sn_u8)(1u << (idx & 7u));
                    r_broken = (sn_u8)((w->checkpoint_hit[idx >> 3] & mask) != 0u);
                    if (!r_broken) {
                        if (on_screen) {
                            sn_entities_add_draw(w, ix, iy, OBJ_SPR_ROCK, 0u);
                        }
                        if (dx >= -20 && dx <= 20 && dy >= -28 && dy <= 6) {
                            if (sn_player_is_attacking(p) ||
                                p->qSpeedGround >= 0x0480 || p->qSpeedGround <= -0x0480) {
                                w->checkpoint_hit[idx >> 3] |= mask;
                                sn_player_add_score(p, 100u);
                                sn_entities_spawn_particle(w, ix, iy - 12, OBJ_SPR_EXPLOSION, 16u);
                                sn_sfx_play(SN_SFX_POP);
                                if (p->in_air && p->qSpeedAirY > 0) {
                                    p->qSpeedAirY = -0x0420;
                                    p->jumping = 0u;
                                }
                            } else if (dy <= -12 && (!p->in_air || p->qSpeedAirY >= 0)) {
                                /* Stand cleanly on top of intact rock */
                                p->qWorldY = SN_Q(iy - 24);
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
                                stood_on_any = 1u;
                                p->rotation = 0u;
                                p->ground_mode = 0u;
                            }
                        }
                    }
                }
                break;
            }

            case SN_IA_TOGGLE_LAYER_FRONT:
            case SN_IA_TOGGLE_LAYER_BACK: {
                /* Exact retail sa1/toggle_player_layer.c trigger box including d0/d1 offsets */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                if (bw < 8) bw = 16;
                if (bh < 8) bh = 24;
                if (px >= bl && px <= (sn_s16)(bl + bw) && py >= bt && py <= (sn_s16)(bt + bh)) {
                    p->layer = (itype == SN_IA_TOGGLE_LAYER_FRONT) ? 0u : 1u;
                }
                break;
            }

            case SN_IA_SPRING_UP:
                if (dx >= -14 && dx <= 14 && dy >= -22 && dy <= 10) {
                    sn_s16 acc = spring_accel(act->ia_d0[idx], act->ia_d1[idx]);
                    p->qSpeedAirY = (sn_s16)(-acc);
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->on_platform = 0u;
                    p->spring_state = ((act->ia_d0[idx] & 1) != 0) ? 2u : 1u;
                    p->rolling = 0u;
                    p->grinding = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    w->anim_ia_idx = (sn_u8)idx;
                    w->anim_ia_timer = 14u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                if (on_screen) {
                    sn_u8 ext = (sn_u8)(w->anim_ia_idx == (sn_u8)idx &&
                        (w->anim_ia_timer >= 7u || (w->anim_ia_timer >= 2u && w->anim_ia_timer <= 4u)));
                    sn_entities_add_draw(w, ix, iy, ext ? OBJ_SPR_SPRING_UP_EXT : OBJ_SPR_SPRING_UP, 0u);
                }
                break;

            case SN_IA_SPRING_DOWN:
                if (dx >= -14 && dx <= 14 && dy >= -8 && dy <= 22) {
                    sn_s16 acc = spring_accel(act->ia_d0[idx], act->ia_d1[idx]);
                    p->qSpeedAirY = acc;
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->on_platform = 0u;
                    p->spring_state = 0u;
                    p->rolling = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    w->anim_ia_idx = (sn_u8)idx;
                    w->anim_ia_timer = 14u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                if (on_screen) {
                    sn_u8 ext = (sn_u8)(w->anim_ia_idx == (sn_u8)idx &&
                        (w->anim_ia_timer >= 7u || (w->anim_ia_timer >= 2u && w->anim_ia_timer <= 4u)));
                    sn_entities_add_draw(w, ix, iy, ext ? OBJ_SPR_SPRING_UP_EXT : OBJ_SPR_SPRING_UP, 0u);
                }
                break;

            case SN_IA_SPRING_RIGHT:
                if (dx >= -14 && dx <= 18 && dy >= -18 && dy <= 18) {
                    sn_s16 acc = spring_accel(act->ia_d0[idx], act->ia_d1[idx]);
                    p->qSpeedGround = acc;
                    p->qSpeedAirX = acc;
                    p->facing_left = 0u;
                    p->control_lock = 16u;
                    w->anim_ia_idx = (sn_u8)idx;
                    w->anim_ia_timer = 14u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                if (on_screen) {
                    sn_u8 ext = (sn_u8)(w->anim_ia_idx == (sn_u8)idx &&
                        (w->anim_ia_timer >= 7u || (w->anim_ia_timer >= 2u && w->anim_ia_timer <= 4u)));
                    sn_entities_add_draw(w, ix, iy, ext ? OBJ_SPR_SPRING_RIGHT_EXT : OBJ_SPR_SPRING_RIGHT, 0u);
                }
                break;

            case SN_IA_SPRING_LEFT:
                if (dx >= -18 && dx <= 14 && dy >= -18 && dy <= 18) {
                    sn_s16 acc = spring_accel(act->ia_d0[idx], act->ia_d1[idx]);
                    p->qSpeedGround = (sn_s16)(-acc);
                    p->qSpeedAirX = (sn_s16)(-acc);
                    p->facing_left = 1u;
                    p->control_lock = 16u;
                    w->anim_ia_idx = (sn_u8)idx;
                    w->anim_ia_timer = 14u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                if (on_screen) {
                    sn_u8 ext = (sn_u8)(w->anim_ia_idx == (sn_u8)idx &&
                        (w->anim_ia_timer >= 7u || (w->anim_ia_timer >= 2u && w->anim_ia_timer <= 4u)));
                    sn_entities_add_draw(w, ix, iy, ext ? OBJ_SPR_SPRING_RIGHT_EXT : OBJ_SPR_SPRING_RIGHT, 1u);
                }
                break;

            case SN_IA_SPRING_BIG_UPRIGHT:
            case SN_IA_SPRING_SMALL_UPRIGHT:
                if (dx >= -16 && dx <= 16 && dy >= -20 && dy <= 12) {
                    sn_s16 acc = spring_accel(act->ia_d0[idx], act->ia_d1[idx]);
                    if (itype == SN_IA_SPRING_SMALL_UPRIGHT) {
                        acc = (sn_s16)(acc - (acc >> 2));
                    }
                    p->qSpeedAirX = acc;
                    p->qSpeedAirY = (sn_s16)(-acc);
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->on_platform = 0u;
                    p->spring_state = 3u;
                    p->rolling = 0u;
                    p->facing_left = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    w->anim_ia_idx = (sn_u8)idx;
                    w->anim_ia_timer = 14u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                if (on_screen) {
                    sn_u8 ext = (sn_u8)(w->anim_ia_idx == (sn_u8)idx &&
                        (w->anim_ia_timer >= 7u || (w->anim_ia_timer >= 2u && w->anim_ia_timer <= 4u)));
                    sn_entities_add_draw(w, ix, iy, ext ? OBJ_SPR_SPRING_DIAG_EXT : OBJ_SPR_SPRING_DIAG, 0u);
                }
                break;

            case SN_IA_SPRING_BIG_UPLEFT:
            case SN_IA_SPRING_SMALL_UPLEFT:
                if (dx >= -16 && dx <= 16 && dy >= -20 && dy <= 12) {
                    sn_s16 acc = spring_accel(act->ia_d0[idx], act->ia_d1[idx]);
                    if (itype == SN_IA_SPRING_SMALL_UPLEFT) {
                        acc = (sn_s16)(acc - (acc >> 2));
                    }
                    p->qSpeedAirX = (sn_s16)(-acc);
                    p->qSpeedAirY = (sn_s16)(-acc);
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->on_platform = 0u;
                    p->spring_state = 3u;
                    p->rolling = 0u;
                    p->facing_left = 1u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    w->anim_ia_idx = (sn_u8)idx;
                    w->anim_ia_timer = 14u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                if (on_screen) {
                    sn_u8 ext = (sn_u8)(w->anim_ia_idx == (sn_u8)idx &&
                        (w->anim_ia_timer >= 7u || (w->anim_ia_timer >= 2u && w->anim_ia_timer <= 4u)));
                    sn_entities_add_draw(w, ix, iy, ext ? OBJ_SPR_SPRING_DIAG_EXT : OBJ_SPR_SPRING_DIAG, 1u);
                }
                break;

            case SN_IA_BOOSTER:
            case SN_IA_BOOSTER_SLIGHT_RIGHT:
                if (on_screen) {
                    sn_entities_add_draw(w, ix, iy, boost_spr, 0u);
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
                if (on_screen) sn_entities_add_draw(w, ix, iy, boost_spr, 1u);
                if (dx >= -18 && dx <= 18 && dy >= -16 && dy <= 12) {
                    if (p->qSpeedGround > -0x0780) {
                        p->qSpeedGround = -0x0780;
                        sn_sfx_play(SN_SFX_BOOSTER);
                    }
                    p->qSpeedAirX = -0x0780;
                    p->facing_left = 1u;
                }
                break;

            case SN_IA_FORCE_SPIN: {
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= bl && px <= br && py >= bt && py <= bb && !p->in_air) {
                    p->rolling = 1u;
                }
                break;
            }

            case SN_IA_MINILOOP_START_BOOST: {
                /* Exact retail sa1/mini_loop.c: boost grounded floor entry speed to +Q(9.0) */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= bl && px <= br && py >= bt && py <= bb &&
                    !p->in_air && p->ground_mode == 0u && p->qSpeedGround >= 0) {
                    p->qSpeedGround = 0x0900;
                    p->rolling = 1u;
                }
                break;
            }

            case SN_IA_MINILOOP_EXIT: {
                /* Keep strong clockwise exit speed (-Q(8.0)) through bottom/left exit wall */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= bl && px <= br && py >= bt && py <= bb && !p->in_air &&
                    (p->ground_mode == 0u || p->ground_mode == 1u) && p->qSpeedGround < 0) {
                    if (p->qSpeedGround > -0x0800) {
                        p->qSpeedGround = -0x0800;
                    }
                }
                break;
            }

            case SN_IA_MINILOOP_ENTRANCE: {
                /* Flip entering floor runner onto ceiling (0x80) clockwise around mini-loop */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= bl && px <= br && py >= bt && py <= bb &&
                    !p->in_air && p->ground_mode == 0u && p->qSpeedGround > 0) {
                    p->rotation = 0x80u;
                    p->ground_mode = 2u;
                    p->qSpeedGround = (sn_s16)(-p->qSpeedGround);
                }
                break;
            }

            case SN_IA_HALFPIPE_START:
            case SN_IA_HALFPIPE_END: {
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= bl && px <= br && py >= bt && py <= bb) {
                    if (itype == SN_IA_HALFPIPE_START) {
                        p->halfpipe_mode = 1u;
                        if (p->qSpeedGround < 0x0600 && p->qSpeedGround > -0x0600) {
                            p->qSpeedGround = p->facing_left ? -0x0600 : 0x0600;
                        }
                    } else {
                        p->halfpipe_mode = 0u;
                    }
                }
                break;
            }

            case SN_IA_FORCED_SLIDE: {
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                if (px >= ix && px <= ix + bw && py >= iy && py <= iy + bh) {
                    sn_s16 spd = (act->ia_d0[idx] < 0) ? -0x0480 : 0x0480;
                    p->qSpeedGround = spd;
                    p->qSpeedAirX = spd;
                    p->rolling = 1u;
                }
                break;
            }

            case SN_IA_TRAMPOLINE:
                if (on_screen) {
                    sn_u8 tspr;
                    if (act->zone_id == SN_ZONE_SBZ) {
                        tspr = OBJ_SPR_SBZ_TRAMPOLINE;
                    } else {
                        tspr = (w->anim_ia_timer > 0u && w->anim_ia_idx == (sn_u8)idx)
                            ? OBJ_SPR_TRAMPOLINE_1 : OBJ_SPR_TRAMPOLINE;
                    }
                    sn_entities_add_draw(w, ix, iy, tspr, 0u);
                }
                if (dx >= -18 && dx <= 18 && dy >= -22 && dy <= 8 && (!p->in_air || p->qSpeedAirY >= 0)) {
                    p->qSpeedAirY = -0x0740;
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->on_platform = 0u;
                    p->spring_state = 2u;
                    p->rolling = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    w->anim_ia_idx = (sn_u8)idx;
                    w->anim_ia_timer = 14u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_BOUNCE_BLOCK:
                /* Real retail Zone 1 floating bounce block (SA1_ANIM_BOUNCE_BLOCK_1) with recoil */
                if (on_screen) {
                    sn_s16 by = iy;
                    if (w->anim_ia_timer > 0u && w->anim_ia_idx == (sn_u8)idx) {
                        if (w->anim_ia_timer > 9u) by = (sn_s16)(iy + 3);
                        else if (w->anim_ia_timer > 4u) by = (sn_s16)(iy - 2);
                        else by = (sn_s16)(iy + 1);
                    }
                    sn_entities_add_draw(w, ix, by,
                        (act->zone_id == SN_ZONE_SBZ) ? OBJ_SPR_SBZ_BOUNCE_BLK : OBJ_SPR_BOUNCE_BLOCK, 0u);
                }
                if (dx >= -16 && dx <= 16 && dy >= -24 && dy <= 4 && (!p->in_air || p->qSpeedAirY >= 0)) {
                    p->qWorldY = SN_Q(iy - 22);
                    p->qSpeedAirY = -0x0580;
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->on_platform = 0u;
                    p->spring_state = 3u;
                    p->rolling = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    w->anim_ia_idx = (sn_u8)idx;
                    w->anim_ia_timer = 14u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_INCLINE_RAMP: {
                /* Retail incline_ramp.c trigger box [ix..ix+d2*8, iy..iy+d3*8] */
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                if (bw < 16) bw = 32;
                if (bh < 16) bh = 32;
                if (px >= ix && px <= ix + bw && py >= iy && py <= iy + bh) {
                    if (act->ia_d0[idx] != 0) {
                        if (p->qSpeedAirX > 0x0400 || p->qSpeedGround > 0x0400) {
                            p->qSpeedAirX = 0x0680;
                            p->qSpeedAirY = -0x0540;
                            p->in_air = 1u;
                            p->jumping = 0u;
                            p->on_platform = 0u;
                            p->spring_state = 3u;
                            p->rotation = 0u;
                            p->ground_mode = 0u;
                            sn_sfx_play(SN_SFX_SPRING);
                        }
                    } else {
                        if (p->qSpeedAirX < -0x0400 || p->qSpeedGround < -0x0400) {
                            p->qSpeedAirX = -0x0680;
                            p->qSpeedAirY = -0x0540;
                            p->in_air = 1u;
                            p->jumping = 0u;
                            p->on_platform = 0u;
                            p->spring_state = 3u;
                            p->rotation = 0u;
                            p->ground_mode = 0u;
                            sn_sfx_play(SN_SFX_SPRING);
                        }
                    }
                }
                break;
            }

            case SN_IA_WATERFALL: {
                /* Retail waterfall.c (10 across Zone 1): foam splash when Sonic runs through */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= bl && px <= br && py >= bt && py <= bb) {
                    sn_u8 wspr = (anim_tick & 4u) ? OBJ_SPR_WATER_SPLASH1 : OBJ_SPR_WATER_SPLASH;
                    sn_entities_add_draw(w, px, py + 6, wspr, 0u);
                }
                break;
            }

            case SN_IA_SHRUBBERY: {
                /* Retail shrubbery.c (34 across Act 2 foliage): fluttering leaf burst */
                sn_s16 br = (sn_s16)(ix + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(iy + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= ix && px <= br && py >= iy && py <= bb && (anim_tick & 7u) == 0u) {
                    if (p->qSpeedGround != 0 || p->qSpeedAirX != 0) {
                        sn_entities_spawn_particle(w, px, py - 4, OBJ_SPR_SHRUB_LEAF, 14u);
                    }
                }
                break;
            }

            case SN_IA_WATER_BRIDGE: {
                /* Exact retail water_bridge.c: sinusoidal arching waterfall run (NOT flat platforms!) */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                sn_s16 br = (sn_s16)(bl + bw);
                sn_s16 bb = (sn_s16)(bt + bh);
                sn_s16 pfeet = (sn_s16)(py + 14);
                if (bw > 0 && bh > 0 && px >= bl && px <= br && pfeet >= bt - 16 && pfeet <= bb + 16) {
                    sn_s32 rel_x = (sn_s32)(px - bl);
                    sn_u8  theta = (sn_u8)((rel_x * 127) / (sn_s32)bw);
                    sn_s16 arch_y = (sn_s16)(bb - (sn_s16)(((sn_s32)SN_SIN_24_8(theta) * (sn_s32)bh) >> 8));
                    if (pfeet >= arch_y - 16 && pfeet <= arch_y + 24) {
                        sn_s16 vx = p->in_air ? p->qSpeedAirX : p->qSpeedGround;
                        sn_s32 qcos = SN_COS_24_8(theta);
                        sn_s16 vy;
                        vx = (sn_s16)(vx + 0x0040);
                        if (vx < 0x0480) vx = 0x0480;
                        if (vx > 0x0800) vx = 0x0800;
                        p->qSpeedGround = vx;
                        p->qSpeedAirX = vx;
                        vy = (sn_s16)(((-(sn_s32)bh * qcos * (sn_s32)vx) >> 16) - 42);
                        if (vy < -0x0800) vy = -0x0800;
                        if (vy > 0x0800) vy = 0x0800;
                        p->qWorldY = SN_Q(arch_y - 14);
                        p->qSpeedAirY = vy;
                        p->in_air = 1u;
                        p->jumping = 0u;
                        p->on_platform = 0u;
                        p->rolling = 0u;
                        p->facing_left = 0u;
                        p->rotation = 0u;
                        p->ground_mode = 0u;
                        sn_entities_add_draw(
                            w, px + 4, arch_y - 2,
                            (anim_tick & 4u) ? OBJ_SPR_WATER_SPLASH1 : OBJ_SPR_WATER_SPLASH,
                            0u
                        );
                    }
                }
                break;
            }

            case SN_IA_WATER_BRIDGE_SPLASH:
                /* Retail water_bridge_splash.c (IA 43): continuous foaming splash at arch landing */
                if (on_screen) {
                    sn_u8 aspr = (anim_tick & 4u) ? OBJ_SPR_WATER_ARCH1 : OBJ_SPR_WATER_ARCH;
                    sn_entities_add_draw(w, ix, iy + 8, aspr, 0u);
                }
                break;

            case SN_IA_PLATFORM_THIN: {
                /* Exact retail platform_thin.c: amp = u*8 px, period = 256 frames, phase = +128 if d<0 */
                sn_u8  u2 = act->ia_d2[idx];
                sn_u8  u3 = act->ia_d3[idx];
                sn_s16 ox = 0;
                sn_s16 oy = 0;
                sn_s16 pox = 0;
                sn_s16 poy = 0;
                sn_s16 cur_x;
                sn_s16 cur_y;
                sn_s16 pdx;
                sn_s16 pdy;
                sn_s16 prev_pdy;
                if (u2 > u3 && u2 > 2u) {
                    sn_s16 amp = (sn_s16)((sn_u16)u2 << 3);
                    sn_u8  ph  = (act->ia_d0[idx] < 0) ? 128u : 0u;
                    sn_u8  ang = (sn_u8)(anim_tick + ph);
                    sn_u8  pang = (sn_u8)((sn_u8)(anim_tick - 1u) + ph);
                    ox = (sn_s16)(((sn_s32)amp * SN_SIN_24_8(ang)) >> 8);
                    pox = (sn_s16)(((sn_s32)amp * SN_SIN_24_8(pang)) >> 8);
                } else if (u3 > 2u) {
                    sn_s16 amp = (sn_s16)((sn_u16)u3 << 3);
                    sn_u8  ph  = (act->ia_d1[idx] < 0) ? 128u : 0u;
                    sn_u8  ang = (sn_u8)(anim_tick + ph);
                    sn_u8  pang = (sn_u8)((sn_u8)(anim_tick - 1u) + ph);
                    oy = (sn_s16)(((sn_s32)amp * SN_SIN_24_8(ang)) >> 8);
                    poy = (sn_s16)(((sn_s32)amp * SN_SIN_24_8(pang)) >> 8);
                }
                cur_x = (sn_s16)(ix + ox);
                cur_y = (sn_s16)(iy + oy);
                if (cur_x >= min_x && cur_x <= max_x && cur_y >= min_y && cur_y <= max_y) {
                    sn_entities_add_draw(w, cur_x, cur_y,
                        (act->zone_id == SN_ZONE_SBZ) ? OBJ_SPR_SBZ_PLATFORM : OBJ_SPR_PLATFORM, 0u);
                }
                pdx = (sn_s16)(px - cur_x);
                pdy = (sn_s16)(py - cur_y);
                prev_pdy = (sn_s16)(py - (iy + poy));
                {
                    sn_s16 hw = (act->zone_id == SN_ZONE_SBZ) ? 24 : 22;
                    sn_s16 snap_y = (act->zone_id == SN_ZONE_SBZ) ? (sn_s16)(cur_y - 16) : (sn_s16)(cur_y - 22);
                    sn_s16 prev_py = (sn_s16)(py - (p->in_air ? (p->qSpeedAirY >> 8) : 0));
                    if (!p->ia_override && (!p->in_air || p->qSpeedAirY >= 0) && pdx >= -hw && pdx <= hw &&
                        ((pdy >= -28 && pdy <= 4) ||
                         (p->in_air && prev_py <= (sn_s16)(cur_y - 10) && py >= (sn_s16)(cur_y - 24)) ||
                         (p->on_platform && prev_pdy >= -28 && prev_pdy <= 4))) {
                        p->qWorldX += SN_Q(ox - pox);
                        p->qWorldY = SN_Q(snap_y);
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
                        stood_on_any = 1u;
                        p->rotation = 0u;
                        p->ground_mode = 0u;
                    }
                }
                break;
            }

            case SN_IA_PLATFORM_FALLING:
            case SN_IA_PLATFORM_CRUMBLING: {
                SnPlatState *pl = find_or_alloc_plat(w, (sn_u8)idx);
                sn_s16 cur_y = iy;
                sn_u8  solid = 1u;
                sn_u8  vis = 1u;
                sn_s16 pdy;
                if (pl) {
                    if (pl->state == 1u) {
                        if (pl->timer > 0u) {
                            pl->timer--;
                        } else {
                            pl->state = 2u;
                            if (itype == SN_IA_PLATFORM_CRUMBLING) {
                                sn_entities_spawn_particle(w, ix, iy, OBJ_SPR_EXPLOSION, 12u);
                            }
                        }
                    } else if (pl->state == 2u) {
                        if (itype == SN_IA_PLATFORM_FALLING) {
                            if (pl->fall_y < 180) pl->fall_y = (sn_s16)(pl->fall_y + 3);
                            cur_y = (sn_s16)(iy + pl->fall_y);
                            if (pl->fall_y >= 160) vis = 0u;
                        } else {
                            vis = 0u;
                        }
                        solid = 0u;
                    }
                }
                if (vis && cur_y >= min_y && cur_y <= max_y && ix >= min_x && ix <= max_x) {
                    sn_s16 draw_x = (pl && pl->state == 1u && (pl->timer & 2u)) ? (sn_s16)(ix + 1) : ix;
                    sn_u8 spr;
                    if (act->zone_id == SN_ZONE_SBZ) {
                        spr = (itype == SN_IA_PLATFORM_CRUMBLING) ? OBJ_SPR_SBZ_CRUMBLE : OBJ_SPR_SBZ_PLATFORM;
                    } else {
                        spr = (itype == SN_IA_PLATFORM_CRUMBLING) ? OBJ_SPR_CRUMBLE : OBJ_SPR_PLATFORM;
                    }
                    sn_entities_add_draw(w, draw_x, cur_y, spr, 0u);
                }
                pdy = (sn_s16)(py - cur_y);
                {
                    sn_s16 hw = (act->zone_id == SN_ZONE_SBZ)
                        ? ((itype == SN_IA_PLATFORM_CRUMBLING) ? 30 : 24)
                        : 20;
                    sn_s16 snap_y = (act->zone_id == SN_ZONE_SBZ) ? (sn_s16)(cur_y - 16) : (sn_s16)(cur_y - 22);
                    sn_s16 prev_py = (sn_s16)(py - (p->in_air ? (p->qSpeedAirY >> 8) : 0));
                    if (solid && !p->ia_override && (!p->in_air || p->qSpeedAirY >= 0) &&
                        dx >= -hw && dx <= hw &&
                        ((pdy >= -28 && pdy <= 4) ||
                         (p->in_air && prev_py <= (sn_s16)(cur_y - 10) && py >= (sn_s16)(cur_y - 24)))) {
                        p->qWorldY = SN_Q(snap_y);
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
                        stood_on_any = 1u;
                        p->rotation = 0u;
                        p->ground_mode = 0u;
                        if (pl && pl->state == 0u) {
                            pl->state = 1u;
                            pl->timer = 30u;
                        }
                    }
                }
                break;
            }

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
                /* Mounted on right-hand wall (x >= ix), bouncy bar sticks LEFT into open air */
                if (on_screen) {
                    sn_s16 by = (w->anim_ia_timer > 0u && w->anim_ia_idx == (sn_u8)idx && (w->anim_ia_timer & 2u))
                        ? (sn_s16)(iy + 4) : iy;
                    sn_entities_add_draw(w, ix - 14, by, OBJ_SPR_BOUNCY_BAR, 1u);
                }
                if (dx >= -28 && dx <= 4 && dy >= -24 && dy <= 10 && (!p->in_air || p->qSpeedAirY >= 0)) {
                    p->qSpeedAirY = -0x0780;
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->on_platform = 0u;
                    p->spring_state = 2u;
                    p->rolling = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    w->anim_ia_idx = (sn_u8)idx;
                    w->anim_ia_timer = 14u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_WALL_POLE_LEFT:
                /* Mounted on left-hand wall (x <= ix), bouncy bar sticks RIGHT into open air */
                if (on_screen) {
                    sn_s16 by = (w->anim_ia_timer > 0u && w->anim_ia_idx == (sn_u8)idx && (w->anim_ia_timer & 2u))
                        ? (sn_s16)(iy + 4) : iy;
                    sn_entities_add_draw(w, ix + 14, by, OBJ_SPR_BOUNCY_BAR, 0u);
                }
                if (dx >= -4 && dx <= 28 && dy >= -24 && dy <= 10 && (!p->in_air || p->qSpeedAirY >= 0)) {
                    p->qSpeedAirY = -0x0780;
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->on_platform = 0u;
                    p->spring_state = 2u;
                    p->rolling = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    w->anim_ia_idx = (sn_u8)idx;
                    w->anim_ia_timer = 14u;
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

            case SN_IA_CHECKPOINT: {
                sn_u8 cp_hit = 0u;
                if ((idx >> 3) < 24u) {
                    sn_u8 mask = (sn_u8)(1u << (idx & 7u));
                    cp_hit = (sn_u8)((w->checkpoint_hit[idx >> 3] & mask) != 0u);
                    if (dx >= -12 && dx <= 12 && dy >= -36 && dy <= 10 && !cp_hit) {
                        w->checkpoint_hit[idx >> 3] |= mask;
                        cp_hit = 1u;
                        p->respawn_x = ix;
                        p->respawn_y = iy - 16;
                        p->respawn_layer = p->layer;
                        sn_entities_spawn_particle(w, ix, iy - 28, OBJ_SPR_SHIELD, 16u);
                        sn_sfx_play(SN_SFX_CHECKPOINT);
                    }
                }
                if (on_screen) {
                    sn_u8 cspr = OBJ_SPR_CHECKPOINT;
                    if (cp_hit) {
                        cspr = (anim_tick & 8u) ? OBJ_SPR_CHECKPOINT_ON1 : OBJ_SPR_CHECKPOINT_ON0;
                    }
                    sn_entities_add_draw(w, ix, iy, cspr, 0u);
                }
                break;
            }

            case SN_IA_STAGE_GOAL:
                /* Boss acts clear on boss defeat, not by crossing an end-of-act goal marker */
                if (act->has_boss) {
                    break;
                }
                /* Draw signpost once (strictly the bottom-most goal entity in the sorted column) */
                if (on_screen && (idx + 1u == act->ia_count || act->ia_type[idx + 1u] != SN_IA_STAGE_GOAL)) {
                    sn_u8 gspr = p->act_cleared ? OBJ_SPR_GOAL_SONIC : OBJ_SPR_GOAL;
                    if (w->goal_spin_timer > 0u) {
                        sn_u8 ph = (sn_u8)((w->goal_spin_timer >> 2) & 3u);
                        if (ph == 1u || ph == 3u) gspr = OBJ_SPR_GOAL_SPIN1;
                        else if (ph == 2u) gspr = OBJ_SPR_GOAL_SPIN2;
                    }
                    sn_entities_add_draw(w, ix, iy, gspr, 0u);
                }
                if (!p->act_cleared && px >= ix) {
                    p->act_cleared = 1u;
                    w->goal_spin_timer = 90u;
                    if (p->ring_count >= 50u) {
                        p->emerald_awarded = 1u;
                        p->emeralds_mask |= act->emerald_bit;
                        sn_sfx_play(SN_SFX_EMERALD);
                    } else {
                        sn_sfx_play(SN_SFX_GOAL_CLEAR);
                    }
                }
                break;

            case SN_IA_CONVEYOR_BELT: {
                /* Exact retail conveyor_belt_movement.c: d0!=0 RIGHT (+Q(0.625)), d0==0 LEFT (-Q(0.625)) + wall check */
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                if (!p->in_air && !p->ia_override &&
                    px >= ix && px <= (sn_s16)(ix + bw) &&
                    py >= (sn_s16)(iy - 16) && py <= (sn_s16)(iy + bh)) {
                    SnPlayerProbeBox wbox;
                    sn_u8 wrot[1];
                    sn_s32 wd;
                    wrot[0] = 0u;
                    if (act->ia_d0[idx] != 0) {
                        p->qWorldX += 0x00A0;
                    } else {
                        p->qWorldX -= 0x00A0;
                    }
                    wbox.qWorldX = p->qWorldX;
                    wbox.qWorldY = p->qWorldY;
                    wbox.qSpeedAirY = 0;
                    wbox.offX = 8;
                    wbox.offY = 2;
                    wbox.layer = p->layer;
                    if (act->ia_d0[idx] != 0) {
                        wd = sn_player_probe_right(tctx, &wbox, 0, wrot, (sn_s32 *)0);
                        if (wd < 0 && wd > -14) {
                            p->qWorldX += SN_Q(wd);
                        }
                    } else {
                        wd = sn_player_probe_left(tctx, &wbox, 0, wrot, (sn_s32 *)0);
                        if (wd < 0 && wd > -14) {
                            p->qWorldX -= SN_Q(wd);
                        }
                    }
                }
                break;
            }

            case SN_IA_TOGGLE_VISIBILITY: {
                /* Retail toggle_player_visibility.c: hides Sonic behind SBZ FG drop tubes via K2GE SPR_BEHIND */
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                if (bw < 8) bw = 24;
                if (bh < 8) bh = 32;
                if (px >= ix && px <= (sn_s16)(ix + bw) && py >= iy && py <= (sn_s16)(iy + bh)) {
                    p->hidden = (act->ia_d0[idx] != 0) ? 1u : 0u;
                }
                break;
            }

            case SN_IA_HOOK_RAIL:
                /* Exact retail hook_rail.c: d0!=0 Type 1 (480px right/down), d0==0 Type 0 (switchback) */
                if (on_screen &&
                    !((w->ride_kind == 1u || w->ride_kind == 6u) && w->ride_ia_idx == (sn_u8)idx)) {
                    sn_entities_add_draw(w, ix, iy, OBJ_SPR_SBZ_HOOK_RAIL, 0u);
                }
                if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u &&
                    dx >= -18 && dx <= 18 && dy >= -16 && dy <= 44) {
                    sn_s16 spd = p->in_air ? p->qSpeedAirX : p->qSpeedGround;
                    sn_s16 abs_s = (spd < 0) ? (sn_s16)(-spd) : spd;
                    if (abs_s < 0x0100) abs_s = 0x0100;
                    w->ride_ia_idx = (sn_u8)idx;
                    w->ride_ox = ix;
                    w->ride_oy = iy;
                    w->ride_substate = 0u;
                    w->ride_qvel = 0;
                    p->ia_override = 1u;
                    p->in_air = 0u;
                    p->hanging = 1u;
                    p->grinding = 0u;
                    p->rolling = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    if (act->ia_d0[idx] == 0) {
                        w->ride_kind = 6u;
                        w->ride_qacc = (sn_s16)(-abs_s);
                        p->facing_left = 1u;
                        p->qWorldX = SN_Q(ix - 6);
                        p->qWorldY = SN_Q(iy + 38);
                    } else {
                        w->ride_kind = 1u;
                        w->ride_qacc = abs_s;
                        p->facing_left = 0u;
                        p->qWorldX = SN_Q(ix - 6);
                        p->qWorldY = SN_Q(iy + 36);
                    }
                    sn_sfx_play(SN_SFX_BOOSTER);
                }
                break;

            case SN_IA_SWINGING_HOOK: {
                /* Exact retail swinging_hook.c: d0 adds 180-deg phase; hangs until Jump dismount */
                sn_u8  phase = (act->ia_d0[idx] != 0) ? 128u : 0u;
                sn_s16 hx = swing_hook_x(ix, anim_tick, phase);
                sn_s16 hy = swing_hook_y(ix, iy, hx);
                if (hx >= min_x && hx <= max_x && hy >= min_y && hy <= max_y &&
                    (w->ride_kind != 2u || w->ride_ia_idx != (sn_u8)idx)) {
                    sn_entities_add_draw(w, hx, hy, OBJ_SPR_SBZ_SWING_HOOK, 0u);
                }
                if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u &&
                    px >= (sn_s16)(hx - 18) && px <= (sn_s16)(hx + 18) &&
                    py >= (sn_s16)(hy - 16) && py <= (sn_s16)(hy + 26)) {
                    w->ride_kind = 2u;
                    w->ride_ia_idx = (sn_u8)idx;
                    w->ride_ox = ix;
                    w->ride_oy = iy;
                    w->ride_substate = phase;
                    p->ia_override = 1u;
                    p->in_air = 0u;
                    p->hanging = 1u;
                    p->grinding = 0u;
                    p->rolling = 0u;
                    p->qWorldX = SN_Q(hx);
                    p->qWorldY = SN_Q(hy + 18);
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;
            }

            case SN_IA_SECURITY_GATE: {
                /* Exact retail security_gate.c: d0==1 triggers TO THE RIGHT after passing, slams 48px in 8f */
                SnPlatState *pl = find_or_alloc_plat(w, (sn_u8)idx);
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                sn_s16 unk3e = (act->ia_d0[idx] == 0) ? (sn_s16)(bw - 10) : -10;
                sn_s16 trig_l = (sn_s16)(ix - unk3e);
                sn_s16 trig_r = (sn_s16)(trig_l + bw);
                sn_s16 gy = iy;
                if (pl) {
                    if (pl->state == 0u && px >= trig_l && px <= trig_r &&
                        py >= iy && py <= (sn_s16)(iy + bh)) {
                        pl->state = 1u;
                        pl->timer = 8u;
                        pl->fall_y = 0;
                    } else if (pl->state == 1u) {
                        if (pl->timer > 0u) {
                            pl->timer--;
                            pl->fall_y = (sn_s16)(pl->fall_y + 6);
                        }
                        if (pl->timer == 0u || pl->fall_y >= 48) {
                            pl->fall_y = 48;
                            pl->state = 2u;
                        }
                    }
                    gy = (sn_s16)(iy + pl->fall_y);
                }
                if (on_screen) {
                    sn_entities_add_draw(w, ix, gy, OBJ_SPR_SBZ_SEC_GATE, 0u);
                }
                /* Once closed (state 2), acts as a solid vertical barrier centered at ix */
                if (pl && pl->state == 2u && !p->ia_override &&
                    py >= (sn_s16)(iy - 4) && py <= (sn_s16)(gy + 8)) {
                    if (px >= (sn_s16)(ix - 14) && px < ix) {
                        p->qWorldX = SN_Q(ix - 14);
                        if (p->qSpeedGround > 0) p->qSpeedGround = 0;
                        if (p->qSpeedAirX > 0) p->qSpeedAirX = 0;
                    } else if (px >= ix && px <= (sn_s16)(ix + 14)) {
                        p->qWorldX = SN_Q(ix + 14);
                        if (p->qSpeedGround < 0) p->qSpeedGround = 0;
                        if (p->qSpeedAirX < 0) p->qSpeedAirX = 0;
                    }
                }
                break;
            }

            case SN_IA_SWING_ROPE: {
                /* Exact retail swing_rope.c: horizontal sliding trapeze bar with Jump +/-Q(6.75) launch */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u &&
                    px >= bl && px <= br && py >= (sn_s16)(bt - 8) && py <= (sn_s16)(bb + 8)) {
                    sn_s16 init_v = (p->in_air ? p->qSpeedAirX : p->qSpeedGround) >> 1;
                    if (init_v < 0x00E8) init_v = 0x00E8;
                    w->ride_kind = 5u;
                    w->ride_ia_idx = (sn_u8)idx;
                    w->ride_ox = bl;
                    w->ride_tx = br;
                    w->ride_oy = iy;
                    w->ride_qacc = init_v;
                    w->ride_timer = 0u;
                    p->ia_override = 1u;
                    p->in_air = 0u;
                    p->rolling = 1u;
                    p->grinding = 0u;
                    p->qWorldY = SN_Q(iy + 1);
                    sn_sfx_play(SN_SFX_BOOSTER);
                }
                break;
            }

            case SN_IA_STEAM_EXHAUST: {
                /* Exact retail steam_exhaust.c: 160-frame cycle, -84 px parabolic lid lift + steam hazard */
                sn_u8  st = w->steam_tick;
                sn_u8  pst = (st == 0u) ? 159u : (sn_u8)(st - 1u);
                sn_s16 lid_y = (sn_s16)(iy + steam_lid_offset(st));
                sn_s16 prev_lid_y = (sn_s16)(iy + steam_lid_offset(pst));
                if (on_screen || (ix >= min_x && ix <= max_x && lid_y >= min_y && lid_y <= max_y)) {
                    if (st >= 5u && st <= 52u) {
                        sn_entities_add_draw(w, ix, iy, OBJ_SPR_SBZ_STEAM_JET, 0u);
                    }
                    sn_entities_add_draw(w, ix, lid_y, OBJ_SPR_SBZ_STEAM_LID, 0u);
                }
                if (!p->ia_override && dx >= -16 && dx <= 16) {
                    sn_s16 pdy = (sn_s16)(py - lid_y);
                    sn_s16 prev_pdy = (sn_s16)(py - prev_lid_y);
                    sn_s16 prev_py = (sn_s16)(py - (p->in_air ? (p->qSpeedAirY >> 8) : 0));
                    if ((!p->in_air || p->qSpeedAirY >= 0) &&
                        ((pdy >= -24 && pdy <= 6) ||
                         (p->in_air && prev_py <= (sn_s16)(lid_y - 10) && py >= (sn_s16)(lid_y - 24)) ||
                         (p->on_platform && prev_pdy >= -26 && prev_pdy <= 8))) {
                        p->qWorldY = SN_Q(lid_y - 16);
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
                        stood_on_any = 1u;
                        p->rotation = 0u;
                        p->ground_mode = 0u;
                    } else if (st >= 6u && st <= 52u && py > (sn_s16)(lid_y + 4) && py <= (sn_s16)(iy + 4)) {
                        sn_entities_hurt_player(w, p, ix);
                    }
                }
                break;
            }

            case SN_IA_CRANE_CLAW: {
                /* Exact retail crane_claw_and_lift.c: hangs at iy+48, grabs, lifts 48px, carries u2*8 right */
                sn_s16 cy = (sn_s16)(iy + 48);
                if (on_screen && (w->ride_kind != 3u || w->ride_ia_idx != (sn_u8)idx)) {
                    sn_entities_add_draw(w, ix, cy, OBJ_SPR_SBZ_CRANE_CLAW, 0u);
                }
                if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u &&
                    dx >= -20 && dx <= 20 && py >= (sn_s16)(cy - 20) && py <= (sn_s16)(cy + 24)) {
                    sn_s16 span = (sn_s16)act->ia_d2[idx] * 8;
                    if (span < 64) span = 240;
                    w->ride_kind = 3u;
                    w->ride_ia_idx = (sn_u8)idx;
                    w->ride_substate = 0u;
                    w->ride_timer = 4u;
                    w->ride_ox = ix;
                    w->ride_oy = iy;
                    w->ride_tx = (sn_s16)(ix + span);
                    p->ia_override = 1u;
                    p->in_air = 0u;
                    p->hanging = 1u;
                    p->grinding = 0u;
                    p->rolling = 0u;
                    p->facing_left = 0u;
                    p->qWorldX = SN_Q(ix);
                    p->qWorldY = SN_Q(iy + 68);
                    sn_sfx_play(SN_SFX_BOOSTER);
                }
                break;
            }

            case SN_IA_SBZ_FORCE_SPIN:
                if (dx >= -12 && dx <= 12 && dy >= -12 && dy <= 12) {
                    p->rolling = 1u;
                }
                break;

            case SN_IA_SPECIAL_SPRING: {
                /* Retail special_spring.c: high bounce + one-time 10-Ring Chaos Emerald bonus */
                sn_u8 sp_used = 0u;
                if ((idx >> 3) < 24u) {
                    sn_u8 mask = (sn_u8)(1u << (idx & 7u));
                    sp_used = (sn_u8)((w->checkpoint_hit[idx >> 3] & mask) != 0u);
                    if (on_screen) {
                        sn_entities_add_draw(w, ix, iy, OBJ_SPR_SBZ_SPEC_SPRING, 0u);
                    }
                    if (dx >= -16 && dx <= 16 && dy >= -26 && dy <= 8 && (!p->in_air || p->qSpeedAirY >= 0)) {
                        p->qSpeedAirY = -0x0900;
                        p->in_air = 1u;
                        p->jumping = 0u;
                        p->on_platform = 0u;
                        p->spring_state = 2u;
                        p->rolling = 0u;
                        sn_sfx_play(SN_SFX_SPRING);
                        if (!sp_used) {
                            w->checkpoint_hit[idx >> 3] |= mask;
                            sn_player_add_rings(p, 10u);
                            sn_entities_spawn_particle(w, ix, (sn_s16)(iy - 20), OBJ_SPR_SHIELD, 18u);
                            sn_sfx_play(SN_SFX_EMERALD);
                        }
                    }
                }
                break;
            }

            case SN_IA_LAVA: {
                /* Retail lava.c: damage pit/vat with survival hop if Sonic has rings/shield */
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                if (w->ride_kind == 0u && px >= ix && px <= (sn_s16)(ix + bw) &&
                    py >= iy && py <= (sn_s16)(iy + bh)) {
                    sn_entities_hurt_player(w, p, ix);
                    if (p->dead_timer == 0u) {
                        p->qSpeedAirY = -0x0580;
                        p->in_air = 1u;
                    }
                }
                break;
            }

            case SN_IA_SBZ_DROP_PIPE:
                /* Exact retail marble_track.c (IA 66): vertical SBZ drop chute of d0*8 pixels */
                if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u &&
                    dx >= -14 && dx <= 14 && dy >= -14 && dy <= 14) {
                    sn_s16 drop_h = (sn_s16)act->ia_d0[idx] * 8;
                    if (drop_h < 32) drop_h = 128;
                    w->ride_kind = 7u;
                    w->ride_ia_idx = (sn_u8)idx;
                    w->ride_tx = ix;
                    w->ride_ty = (sn_s16)(iy + drop_h);
                    p->ia_override = 1u;
                    p->in_air = 1u;
                    p->rolling = 1u;
                    p->qWorldX = SN_Q(ix);
                    p->qWorldY = SN_Q(iy);
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_PIPE_ENTRANCE:
                /* Exact retail pipe.c (IA 110): enters pipe network with monotonic u3 order = 0 */
                if (on_screen) {
                    sn_u8 pspr = (act->ia_d0[idx] != 0) ? OBJ_SPR_SBZ_PIPE_H : OBJ_SPR_SBZ_PIPE_V;
                    sn_entities_add_draw(w, ix, iy, pspr, 0u);
                }
                if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u &&
                    dx >= -18 && dx <= 18 && dy >= -18 && dy <= 18) {
                    w->ride_kind = 4u;
                    w->ride_ia_idx = (sn_u8)idx;
                    w->ride_node_order = 0u;
                    w->ride_tx = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                    w->ride_ty = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                    p->ia_override = 1u;
                    p->in_air = 1u;
                    p->rolling = 1u;
                    p->qWorldX = SN_Q(ix);
                    p->qWorldY = SN_Q(iy);
                    sn_sfx_play(SN_SFX_BOOSTER);
                }
                break;

            case SN_IA_TRACK:
                /* Exact retail track.c (IA 106): monotonic u3 node order redirects pipe along (d0*8, d1*8) */
                if (w->ride_kind == 4u && w->ride_ia_idx != (sn_u8)idx &&
                    (act->ia_d3[idx] == 0u || w->ride_node_order < act->ia_d3[idx]) &&
                    dx >= -12 && dx <= 12 && dy >= -12 && dy <= 12) {
                    w->ride_ia_idx = (sn_u8)idx;
                    w->ride_node_order = act->ia_d3[idx];
                    w->ride_tx = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                    w->ride_ty = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                    p->qWorldX = SN_Q(ix);
                    p->qWorldY = SN_Q(iy);
                    sn_sfx_play(SN_SFX_BOOSTER);
                }
                break;

            case SN_IA_PIPE_EXIT:
                /* Exact retail pipe.c (IA 111): direction from u2 (0=down, 1=up, 2=right, 3=left), speed d1*64 */
                if (on_screen) {
                    sn_u8 pspr = (act->ia_d2[idx] >= 2u) ? OBJ_SPR_SBZ_PIPE_H : OBJ_SPR_SBZ_PIPE_V;
                    sn_entities_add_draw(w, ix, iy, pspr, 0u);
                }
                if (w->ride_kind == 4u &&
                    (act->ia_d3[idx] == 0u || w->ride_node_order < act->ia_d3[idx]) &&
                    dx >= -14 && dx <= 14 && dy >= -14 && dy <= 14) {
                    sn_s16 espeed = (sn_s16)act->ia_d1[idx] * 64;
                    sn_u8  edir = act->ia_d2[idx];
                    sn_s16 evx = 0;
                    sn_s16 evy = 0;
                    if (espeed < 0x0500) espeed = 0x0600;
                    if (espeed > 0x0900) espeed = 0x0900;
                    if (edir == 0u) {
                        evy = espeed;
                    } else if (edir == 1u) {
                        evy = (sn_s16)(-espeed);
                    } else if (edir == 3u) {
                        evx = (sn_s16)(-espeed);
                        p->facing_left = 1u;
                    } else {
                        evx = espeed;
                        p->facing_left = 0u;
                    }
                    w->ride_kind = 8u;
                    w->ride_ia_idx = (sn_u8)idx;
                    w->ride_timer = 6u;
                    w->ride_qacc = evx;
                    w->ride_ty = evy;
                    p->ia_override = 1u;
                    p->in_air = 1u;
                    p->rolling = 1u;
                    p->qWorldX = SN_Q(ix);
                    p->qWorldY = SN_Q(iy);
                    p->qSpeedAirX = evx;
                    p->qSpeedAirY = evy;
                    p->qSpeedGround = evx;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            default:
                break;
        }
        idx++;
    }

    /* Release floating-platform support once Sonic steps off the edge */
    if (p->on_platform && !stood_on_any) {
        p->on_platform = 0u;
        p->in_air = 1u;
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
            {
                sn_u8 kind = act->item_type[idx];
                sn_u8 ispr = OBJ_SPR_ITEMBOX;
                if (kind == SN_ITEM_ONE_UP) ispr = OBJ_SPR_ITEMBOX_1UP;
                else if (kind == SN_ITEM_SHIELD || kind == SN_ITEM_SHIELD_MAGNETIC) ispr = OBJ_SPR_ITEMBOX_SHIELD;
                else if (kind == SN_ITEM_SPEED_UP || kind == SN_ITEM_INVINCIBILITY) ispr = OBJ_SPR_ITEMBOX_SHOES;
                sn_entities_add_draw(w, ix, iy, ispr, 0u);
            }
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
                            sn_bgm_play(SN_BGM_INVINC);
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

/* Isolated slot initializer: avoids ngpcraft 0.1.0-alpha XBC/XDE register clobber in spawn_nearby_enemies */
static void init_enemy_slot(SnActiveEnemy *e, sn_u8 spawn_idx, sn_u8 etype,
                            sn_s16 ex, sn_s16 ey, sn_s16 range_l, sn_s16 range_w) {
    sn_s16 mn = (sn_s16)(ex + range_l);
    sn_s16 mx = (sn_s16)(mn + range_w);
    if (mn >= mx) {
        mn = (sn_s16)(ex - 40);
        mx = (sn_s16)(ex + 40);
    }
    e->active = 1u;
    e->spawn_idx = spawn_idx;
    e->type = etype;
    e->facing_left = 1u;
    e->x = ex;
    e->y = ey;
    e->home_x = ex;
    e->home_y = ey;
    e->min_x = mn;
    e->max_x = mx;
    e->vx = -1;
    e->vy = 0;
    e->timer = 45u;
    e->state = 0u;
}

static void spawn_nearby_enemies(SnEntityWorld *w, sn_s16 cam_x, sn_s16 cam_y) {
    const SnActDesc *act = w->act;
    /* Retail SonicN 0x1006B0E0 wide spawn margin so fast Sonic never outruns badniks */
    sn_s16 min_x = cam_x - 80;
    sn_s16 max_x = cam_x + SN_VIEW_W + 96;
    sn_s16 min_y = cam_y - 96;
    sn_s16 max_y = cam_y + SN_VIEW_H + 96;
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
        if (etype == SN_ENEMY_BOSS_1_INTRO || etype == SN_ENEMY_EGG_HAMMER_TANK || etype == SN_ENEMY_EGG_PRESS) {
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
                sn_s16 range_l = (sn_s16)act->enemy_d0[idx] * 8;
                sn_s16 range_w = (sn_s16)act->enemy_d2[idx] * 8;
                if (range_w < 32) range_w = 64;
                init_enemy_slot(&w->enemies[slot], (sn_u8)idx, etype, ex, ey, range_l, range_w);
            }
        }
        idx++;
    }
}

static void snap_enemy_to_floor(SnTerrainCtx *tctx, SnActiveEnemy *e) {
    sn_s32 d = sn_coll_probe_1tile(tctx, e->y, e->x, 1u, 1, SN_PROBE_HEIGHT_Y);
    if (d < -8 || d > 12) {
        sn_s32 d0 = sn_coll_probe_1tile(tctx, e->y, e->x, 0u, 1, SN_PROBE_HEIGHT_Y);
        if (d0 >= -8 && d0 <= 12) {
            d = d0;
        }
    }
    if (d >= -8 && d <= 12) {
        e->y = (sn_s16)(e->y + d);
    }
}

/* Isolated badnik defeat helper: avoids ngpcraft 0.1.0-alpha register-allocator L/IY mismatch */
static void defeat_enemy_slot(SnEntityWorld *w, SnPlayerState *p, SnActiveEnemy *e) {
    static const sn_u16 k_chain_pts[4] = { 100u, 200u, 500u, 1000u };
    sn_u8 ci = (p->enemy_chain < 3u) ? p->enemy_chain : 3u;
    sn_u8 byte_idx = (sn_u8)(e->spawn_idx >> 3);
    sn_u8 bit_mask = (sn_u8)(1u << (e->spawn_idx & 7u));
    sn_s16 ex = e->x;
    sn_s16 ey = (sn_s16)(e->y - 12);

    if (byte_idx < 4u) {
        w->enemy_dead[byte_idx] |= bit_mask;
    }
    e->active = 0u;
    sn_player_add_score(p, k_chain_pts[ci]);
    if (p->enemy_chain < 3u) {
        p->enemy_chain++;
    }
    sn_entities_spawn_particle(w, ex, ey, OBJ_SPR_EXPLOSION, 16u);
    sn_sfx_play(SN_SFX_POP);
    if (p->in_air && p->qSpeedAirY > 0) {
        p->qSpeedAirY = -0x0420;
        p->jumping = 0u;
    }
}

static void step_enemies(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 anim_tick) {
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
        /* Exact retail SonicN 0x1008CC38 +/-128 px (0x80) despawn margin */
        if (e->x < p->cam_x - 128 || e->x > p->cam_x + SN_VIEW_W + 128 ||
            e->y < p->cam_y - 128 || e->y > p->cam_y + SN_VIEW_H + 128) {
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
                    snap_enemy_to_floor(tctx, e);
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
                    if (e->x < e->min_x) e->x = e->min_x;
                    if (e->x > e->max_x) e->x = e->max_x;
                    e->vy++;
                    if (e->vy > 0) {
                        sn_s32 fd = sn_coll_probe_1tile(tctx, e->y, e->x, 1u, 1, SN_PROBE_HEIGHT_Y);
                        if (fd < -8 || fd > 6) {
                            fd = sn_coll_probe_1tile(tctx, e->y, e->x, 0u, 1, SN_PROBE_HEIGHT_Y);
                        }
                        if ((fd >= -8 && fd <= 6) || e->y >= e->home_y + 24) {
                            if (fd >= -8 && fd <= 6) e->y = (sn_s16)(e->y + fd);
                            else e->y = e->home_y;
                            e->vy = 0;
                            e->state = 0u;
                            e->timer = 45u;
                        }
                    }
                }
                break;

            case SN_ENEMY_KIKI:
                spr_id = (e->timer > 85u) ? OBJ_SPR_KIKI_1 : OBJ_SPR_KIKI;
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
                if (e->timer > 0u) {
                    e->timer--;
                } else {
                    dx = px - e->x;
                    if (dx > -88 && dx < 88 && py > e->y - 64 && py < e->y + 32) {
                        /* Retail enemies/gamigami.c twin arcing claw projectiles */
                        spawn_proj(w, e->x - 6, e->y - 18, -1, -4, OBJ_SPR_PROJ_CLAW, 1u);
                        spawn_proj(w, e->x + 6, e->y - 18,  1, -4, OBJ_SPR_PROJ_CLAW, 1u);
                        e->timer = 110u;
                    }
                }
                if ((anim_tick & 1u) == 0u) {
                    e->x += e->vx;
                    if (e->x <= e->min_x) { e->x = e->min_x; e->vx = 1; e->facing_left = 0u; }
                    if (e->x >= e->max_x) { e->x = e->max_x; e->vx = -1; e->facing_left = 1u; }
                    snap_enemy_to_floor(tctx, e);
                }
                break;

            case SN_ENEMY_SENBON:
                /* Retail enemies/senbon.c: patrols, then curls into invulnerable spikes when Sonic nears */
                if (e->state == 0u) {
                    spr_id = anim_alt ? OBJ_SPR_SBZ_SENBON_1 : OBJ_SPR_SBZ_SENBON_0;
                    if ((anim_tick & 1u) == 0u) {
                        e->x += e->vx;
                        if (e->x <= e->min_x) { e->x = e->min_x; e->vx = 1; e->facing_left = 0u; }
                        if (e->x >= e->max_x) { e->x = e->max_x; e->vx = -1; e->facing_left = 1u; }
                        snap_enemy_to_floor(tctx, e);
                    }
                    if (e->timer > 0u) {
                        e->timer--;
                    } else {
                        dx = px - e->x;
                        if ((e->facing_left && dx <= 0 && dx >= -76) ||
                            (!e->facing_left && dx >= 0 && dx <= 76)) {
                            e->state = 1u;
                            e->timer = 60u;
                        }
                    }
                } else {
                    spr_id = OBJ_SPR_SBZ_SENBON_SPK;
                    if (e->timer > 0u) {
                        e->timer--;
                    } else {
                        e->state = 0u;
                        e->timer = 110u;
                    }
                }
                break;

            case SN_ENEMY_TENTOU: {
                /* Retail enemies/tentou.c: sinusoidal mechanical ladybug firing twin arcing shots */
                sn_u8 ang = (sn_u8)(anim_tick + (sn_u8)(e->spawn_idx << 5));
                e->x = (sn_s16)(e->home_x + (((sn_s32)32 * SN_SIN_24_8(ang)) >> 8));
                e->y = (sn_s16)(e->home_y + (((sn_s32)16 * SN_COS_24_8((sn_u8)(ang << 1))) >> 8));
                spr_id = (anim_tick & 8u) ? OBJ_SPR_SBZ_TENTOU_1 : OBJ_SPR_SBZ_TENTOU_0;
                if (e->timer > 0u) {
                    e->timer--;
                } else {
                    dx = px - e->x;
                    dy = py - e->y;
                    if (dx >= -80 && dx <= 80 && dy >= -64 && dy <= 64) {
                        spawn_proj(w, (sn_s16)(e->x - 6), e->y, -2, 0, OBJ_SPR_PROJ_CLAW, 1u);
                        spawn_proj(w, (sn_s16)(e->x + 6), e->y,  2, 0, OBJ_SPR_PROJ_CLAW, 1u);
                        e->timer = 96u;
                    }
                }
                break;
            }

            case SN_ENEMY_FIREBALL:
                /* Retail enemies/fireball.c: leaps from lava every ~180f, splits into 2 sparks at apex */
                if (e->state == 0u) {
                    /* Waiting in lava */
                    if (e->timer > 0u) {
                        e->timer--;
                    } else {
                        e->state = 1u;
                        e->x = e->home_x;
                        e->y = (sn_s16)(e->home_y + 20);
                        e->vy = -6;
                    }
                    continue;
                } else {
                    spr_id = (anim_tick & 4u) ? OBJ_SPR_SBZ_FIREBALL_1 : OBJ_SPR_SBZ_FIREBALL_0;
                    e->y = (sn_s16)(e->y + e->vy);
                    if ((anim_tick & 3u) == 0u) {
                        e->vy++;
                        if (e->vy == 0) {
                            spawn_proj(w, (sn_s16)(e->x - 6), (sn_s16)(e->y - 8), -2, -2, OBJ_SPR_SBZ_FIRE_SPARK, 1u);
                            spawn_proj(w, (sn_s16)(e->x + 6), (sn_s16)(e->y - 8),  2, -2, OBJ_SPR_SBZ_FIRE_SPARK, 1u);
                        }
                    }
                    if (e->vy > 2 && e->y >= e->home_y + 24) {
                        e->state = 0u;
                        e->timer = 150u;
                        continue;
                    }
                }
                break;

            case SN_ENEMY_MOLE:
                /* Retail enemies/mole.c: hatch alternates hidden (60f) and popped-up (60f) */
                if (e->timer > 0u) {
                    e->timer--;
                } else {
                    e->state = (e->state == 0u) ? 1u : 0u;
                    e->timer = 60u;
                    e->facing_left = (px < e->x) ? 1u : 0u;
                }
                spr_id = (e->state != 0u) ? OBJ_SPR_SBZ_MOLE_UP : OBJ_SPR_SBZ_MOLE_HATCH;
                break;

            case SN_ENEMY_RHINOTANK:
            default:
                spr_id = anim_alt ? OBJ_SPR_RHINOTANK_1 : OBJ_SPR_RHINOTANK;
                dx = px - e->x;
                if (dx > -80 && dx < 80 && py > e->y - 36 && py < e->y + 20) {
                    e->vx = (dx < 0) ? -2 : 2;
                    e->facing_left = (dx < 0) ? 1u : 0u;
                    e->x += e->vx;
                } else if ((anim_tick & 1u) == 0u) {
                    e->x += (e->vx < 0) ? -1 : 1;
                }
                if (e->x <= e->min_x) { e->x = e->min_x; e->vx = 1; e->facing_left = 0u; }
                if (e->x >= e->max_x) { e->x = e->max_x; e->vx = -1; e->facing_left = 1u; }
                snap_enemy_to_floor(tctx, e);
                break;
        }

        if (e->y >= min_y && e->y <= max_y) {
            sn_entities_add_draw(w, e->x, e->y, spr_id, e->facing_left ? 0u : 1u);
        }

        /* Player vs Badnik hitbox (expanded slightly during Insta-Shield) */
        /* Hidden Mole hatch is harmless until popped up; spiked Senbon & Fireball cannot be stomped */
        if (e->type == SN_ENEMY_MOLE && e->state == 0u) {
            continue;
        }
        dx = px - e->x;
        dy = py - (e->y - 12);
        {
            sn_s16 reach = (p->attack_kind == SN_ATK_INSTASHIELD) ? 24 : 16;
            if (dx >= -reach && dx <= reach && dy >= -reach && dy <= reach) {
                sn_u8 invuln_en = (sn_u8)(e->type == SN_ENEMY_FIREBALL ||
                    (e->type == SN_ENEMY_SENBON && e->state != 0u));
                if (sn_player_is_attacking(p) && !invuln_en) {
                    defeat_enemy_slot(w, p, e);
                } else if (p->invinc_timer == 0u) {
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
        /* Kiki bomb detonates cleanly when hitting ground terrain */
        if (pr->spr_id == OBJ_SPR_PROJ_BOMB && pr->vy > 0) {
            if (sn_coll_height_y(tctx, pr->y + 4, pr->x, (sn_u32)p->layer) > 0) {
                pr->active = 0u;
                sn_entities_spawn_particle(w, pr->x, pr->y, OBJ_SPR_EXPLOSION, 16u);
                continue;
            }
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
}

/* Isolated particle stepper: avoids ngpcraft 0.1.0-alpha XIY/XIX clobber across sn_entities_add_draw */
static void step_particles_and_shield(SnEntityWorld *w, const SnPlayerState *p) {
    sn_u8 i;
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);

    for (i = 0u; i < SN_MAX_PARTICLES; ++i) {
        if (w->particles[i].active) {
            sn_u8 t = w->particles[i].timer;
            sn_u8 pspr = w->particles[i].spr_id;
            sn_s16 ptx = w->particles[i].x;
            sn_s16 pty = w->particles[i].y;
            if (pspr == OBJ_SPR_EXPLOSION) {
                if (t > 12u) pspr = OBJ_SPR_EXPLOSION;
                else if (t > 8u) pspr = OBJ_SPR_EXPLOSION_1;
                else if (t > 4u) pspr = OBJ_SPR_EXPLOSION_2;
                else pspr = OBJ_SPR_EXPLOSION_3;
            }
            if (t <= 1u) {
                w->particles[i].timer = 0u;
                w->particles[i].active = 0u;
            } else {
                w->particles[i].timer = (sn_u8)(t - 1u);
            }
            sn_entities_add_draw(w, ptx, pty, pspr, 0u);
        }
    }

    /* Active shield / Magnetic Shield / Insta-Shield / Air-Spin burst ring around Sonic */
    if (p->shield == SN_SHIELD_MAGNETIC) {
        sn_u8 sspr = (p->invinc_timer > 0u && ((p->invinc_timer >> 2) & 1u))
            ? OBJ_SPR_SHIELD : OBJ_SPR_MAG_SHIELD;
        sn_entities_add_draw(w, px, py, sspr, 0u);
    } else if (p->attack_kind == SN_ATK_INSTASHIELD || p->attack_kind == SN_ATK_AIRDASH ||
               p->shield != SN_SHIELD_NONE || p->invinc_timer > 0u) {
        sn_entities_add_draw(w, px, py, OBJ_SPR_SHIELD, 0u);
    }
}

void sn_entities_step(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 anim_tick) {
    if (!w->act || p->dead_timer > 0u) {
        if (w->ride_kind != 0u) {
            w->ride_kind = 0u;
            p->ia_override = 0u;
            p->hanging = 0u;
        }
        return;
    }
    /* Queue enemies before interactables/particles so badniks have priority over props */
    step_enemies(w, p, tctx, anim_tick);
    step_interactables(w, p, tctx, anim_tick);
    step_itemboxes(w, p, anim_tick);
    step_projs_scatter_particles(w, p, tctx);
    step_particles_and_shield(w, p);
}
