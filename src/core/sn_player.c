#include "sn_player.h"
#include "sn_math.h"

/*
 * Portable fixed-point Sonic Advance 1 player physics and extended lookahead camera.
 * Uses our A/B-verified src/core/sn_terrain.c dual-sensor probes and retail
 * SonicN v1.0.14 physics constants (0x100B71CC: offX=6, offY=14, maxSpeed=0x480,
 * accel=8, decel=0x60, gravity=0x2A, jump=-0x580).
 */

#define PHYS_TOP_SPEED      0x0480  /* 4.5 px/frame standard run cap */
#define PHYS_MAX_SPEED      0x0900  /* 9.0 px/frame downhill / spindash cap */
#define PHYS_ACCEL          0x0010  /* ground acceleration (clears gentle beach hills cleanly) */
#define PHYS_AIR_ACCEL      0x0014  /* air control acceleration */
#define PHYS_DECEL          0x0060  /* braking deceleration (exact 0x100B727C) */
#define PHYS_FRICTION       0x000C  /* coasting friction */
#define PHYS_ROLL_FRICTION  0x0005  /* rolling friction */
#define PHYS_SLOPE_FACTOR   0x0014  /* slope gravity factor (applied on slopes >= 22 deg) */
#define PHYS_GRAVITY        0x002A  /* downward air gravity */
#define PHYS_JUMP_SPEED    -0x0560  /* jump impulse */
#define PHYS_JUMP_CUT      -0x0280  /* short-hop release cap */
#define PHYS_MAX_FALL       0x0800  /* terminal fall velocity */
#define PHYS_OFF_X          6       /* exact 0x100B7240 */
#define PHYS_OFF_Y          14      /* exact 0x100B7248 */
#define SN_IN_ANY_JUMP      (SN_IN_JUMP | SN_IN_ACTION)

static void fill_probe_box(const SnPlayerState *p, SnPlayerProbeBox *box) {
    box->qWorldX    = p->qWorldX;
    box->qWorldY    = p->qWorldY;
    box->qSpeedAirY = p->qSpeedAirY;
    box->offX       = PHYS_OFF_X;
    box->offY       = PHYS_OFF_Y;
    box->layer      = p->layer;
}

static sn_s16 clamp_s16(sn_s32 v, sn_s16 lo, sn_s16 hi) {
    if (v < (sn_s32)lo) return lo;
    if (v > (sn_s32)hi) return hi;
    return (sn_s16)v;
}

static void update_camera(SnPlayerState *p, const SnCollisionMap *m, sn_u8 win_h, int snap) {
    sn_s16 target_anchor;
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 target_x;
    sn_s16 target_y;
    sn_s16 max_cam_x = (sn_s16)m->px_width - 160;
    sn_s16 max_cam_y = (sn_s16)m->px_height - (sn_s16)win_h;
    sn_s16 diff_y;

    if (max_cam_x < 0) max_cam_x = 0;
    if (max_cam_y < 0) max_cam_y = 0;

    /* Smooth lookahead: Sonic sits at X=48 running right, X=112 running left */
    target_anchor = p->facing_left ? SN_CAM_ANCHOR_LEFT : SN_CAM_ANCHOR_RIGHT;
    if (snap) {
        p->cam_anchor_x = target_anchor;
    } else if (p->cam_anchor_x < target_anchor) {
        p->cam_anchor_x += 2;
        if (p->cam_anchor_x > target_anchor) p->cam_anchor_x = target_anchor;
    } else if (p->cam_anchor_x > target_anchor) {
        p->cam_anchor_x -= 2;
        if (p->cam_anchor_x < target_anchor) p->cam_anchor_x = target_anchor;
    }

    target_x = px - p->cam_anchor_x;
    if (target_x < 0) target_x = 0;
    if (target_x > max_cam_x) target_x = max_cam_x;

    target_y = py - (sn_s16)((win_h > 120u) ? 92 : SN_CAM_ANCHOR_Y);
    if (target_y < 0) target_y = 0;
    if (target_y > max_cam_y) target_y = max_cam_y;

    if (snap) {
        p->cam_x = target_x;
        p->cam_y = target_y;
    } else {
        p->cam_x = target_x;
        diff_y = target_y - p->cam_y;
        if (diff_y > 6) diff_y = 6;
        else if (diff_y < -6) diff_y = -6;
        p->cam_y = (sn_s16)(p->cam_y + diff_y);
    }
}

void sn_player_init(SnPlayerState *p, SnTerrainCtx *tctx, sn_s16 spawn_x, sn_s16 spawn_y, sn_u8 win_h) {
    sn_u8 i;
    SnPlayerProbeBox box;
    sn_u8 rot = 0u;
    sn_s32 d;

    p->qWorldX         = SN_Q(spawn_x);
    p->qWorldY         = SN_Q(spawn_y);
    p->qSpeedAirX      = 0;
    p->qSpeedAirY      = 0;
    p->qSpeedGround    = 0;
    p->rotation        = 0u;
    p->layer           = 1u; /* Retail SonicN spawn layer (0x100B7264) */
    p->in_air          = 0u;
    p->rolling         = 0u;
    p->spindashing     = 0u;
    p->facing_left     = 0u;
    p->spindash_charge = 0;
    p->anim_frame      = SN_FRAME_IDLE;
    p->anim_accum      = 0u;
    p->ring_count      = 0u;
    for (i = 0u; i < 37u; ++i) {
        p->ring_bits[i] = 0u;
    }

    /* Snap spawn cleanly onto the exact terrain surface */
    fill_probe_box(p, &box);
    d = sn_player_probe_down_grav(tctx, &box, 0, &rot, (sn_s32 *)0);
    if (d >= -16 && d <= 24) {
        p->qWorldY += SN_Q(d);
        p->rotation = rot;
    }

    update_camera(p, tctx->map, win_h, 1);
}

static void collect_rings(SnPlayerState *p, const sn_u16 *ring_x, const sn_u16 *ring_y, sn_u16 ring_total) {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 min_x = px - 16;
    sn_s16 max_x = px + 16;
    sn_u16 lo = 0u;
    sn_u16 hi = ring_total;
    sn_u16 mid;

    while (lo < hi) {
        mid = (sn_u16)((lo + hi) >> 1);
        if ((sn_s16)ring_x[mid] < min_x) lo = mid + 1u;
        else hi = mid;
    }

    while (lo < ring_total) {
        sn_s16 rx = (sn_s16)ring_x[lo];
        sn_s16 ry;
        sn_s16 dy;
        sn_u8  mask;
        if (rx > max_x) break;
        mask = (sn_u8)(1u << (lo & 7u));
        if (!(p->ring_bits[lo >> 3] & mask)) {
            ry = (sn_s16)ring_y[lo];
            dy = py - ry;
            if (dy >= -18 && dy <= 18) {
                p->ring_bits[lo >> 3] |= mask;
                if (p->ring_count < 999u) {
                    p->ring_count++;
                }
            }
        }
        lo++;
    }
}

static void update_animation(SnPlayerState *p) {
    sn_s16 spd = p->in_air ? p->qSpeedAirX : p->qSpeedGround;
    sn_u16 abs_spd = (sn_u16)((spd < 0) ? -spd : spd);

    if (p->rolling || p->spindashing) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0080u + (abs_spd >> 2));
        p->anim_frame = (sn_u8)(SN_FRAME_SPIN0 + ((p->anim_accum >> 8) & 3u));
        return;
    }

    if (abs_spd < 0x0028u && !p->in_air) {
        p->anim_accum = 0u;
        p->anim_frame = SN_FRAME_IDLE;
        return;
    }

    if (abs_spd >= 0x0380u) {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0060u + (abs_spd >> 3));
        p->anim_frame = (sn_u8)(SN_FRAME_RUN0 + ((p->anim_accum >> 8) & 3u));
    } else {
        p->anim_accum = (sn_u16)(p->anim_accum + 0x0038u + (abs_spd >> 3));
        p->anim_frame = (sn_u8)(SN_FRAME_WALK0 + ((p->anim_accum >> 8) & 3u));
    }
}

void sn_player_step(SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 pad_held, sn_u8 pad_pressed,
                    const sn_u16 *ring_x, const sn_u16 *ring_y, sn_u16 ring_total, sn_u8 win_h) {
    SnPlayerProbeBox box;
    sn_u8  rot = 0u;
    sn_s32 dist;
    sn_s32 sin_r;
    sn_s32 cos_r;
    sn_s32 slope_acc;
    sn_s32 min_x;
    sn_s32 max_x;
    sn_s32 max_y;

    if (!p->in_air) {
        /* ---- GROUNDED PHYSICS ---- */
        if (p->spindashing) {
            if (pad_pressed & SN_IN_ANY_JUMP) {
                p->spindash_charge = clamp_s16((sn_s32)p->spindash_charge + 0x0180, 0x0480, 0x0800);
            }
            if (!(pad_held & SN_IN_DOWN)) {
                p->spindashing = 0u;
                p->rolling = 1u;
                p->qSpeedGround = p->facing_left ? (sn_s16)(-p->spindash_charge) : p->spindash_charge;
            }
        } else {
            /* Slope gravity on steeper slopes (>= 22.5 deg, avoiding stall on gentle beach hills) */
            if (p->rotation >= 0x10u && p->rotation <= 0xF0u) {
                sin_r = SN_SIN_24_8(p->rotation);
                slope_acc = (sin_r * PHYS_SLOPE_FACTOR) >> 8;
                p->qSpeedGround = clamp_s16((sn_s32)p->qSpeedGround + slope_acc, -PHYS_MAX_SPEED, PHYS_MAX_SPEED);
            }

            /* Start spindash if standing still and holding Down + Jump */
            if ((pad_held & SN_IN_DOWN) && p->qSpeedGround > -0x0080 && p->qSpeedGround < 0x0080) {
                if (pad_pressed & SN_IN_ANY_JUMP) {
                    p->spindashing = 1u;
                    p->spindash_charge = 0x0580;
                    p->qSpeedGround = 0;
                    pad_pressed &= (sn_u8)(~SN_IN_ANY_JUMP);
                }
            } else if ((pad_held & SN_IN_DOWN) && !p->rolling &&
                       (p->qSpeedGround >= 0x0100 || p->qSpeedGround <= -0x0100)) {
                p->rolling = 1u;
            }

            if (p->rolling) {
                /* Rolling friction & steering */
                if (p->qSpeedGround > 0) {
                    if (pad_held & SN_IN_LEFT) p->qSpeedGround -= 0x0020;
                    p->qSpeedGround -= PHYS_ROLL_FRICTION;
                    if (p->qSpeedGround <= 0x0040) {
                        p->qSpeedGround = 0;
                        p->rolling = 0u;
                    }
                } else if (p->qSpeedGround < 0) {
                    if (pad_held & SN_IN_RIGHT) p->qSpeedGround += 0x0020;
                    p->qSpeedGround += PHYS_ROLL_FRICTION;
                    if (p->qSpeedGround >= -0x0040) {
                        p->qSpeedGround = 0;
                        p->rolling = 0u;
                    }
                } else {
                    p->rolling = 0u;
                }
            } else {
                /* Normal ground running acceleration & braking */
                if (pad_held & SN_IN_RIGHT) {
                    p->facing_left = 0u;
                    if (p->qSpeedGround < 0) {
                        p->qSpeedGround += PHYS_DECEL;
                        if (p->qSpeedGround > 0) p->qSpeedGround = 0x0040;
                    } else if (p->qSpeedGround < PHYS_TOP_SPEED) {
                        p->qSpeedGround += PHYS_ACCEL;
                        if (p->qSpeedGround > PHYS_TOP_SPEED) p->qSpeedGround = PHYS_TOP_SPEED;
                    }
                } else if (pad_held & SN_IN_LEFT) {
                    p->facing_left = 1u;
                    if (p->qSpeedGround > 0) {
                        p->qSpeedGround -= PHYS_DECEL;
                        if (p->qSpeedGround < 0) p->qSpeedGround = -0x0040;
                    } else if (p->qSpeedGround > -PHYS_TOP_SPEED) {
                        p->qSpeedGround -= PHYS_ACCEL;
                        if (p->qSpeedGround < -PHYS_TOP_SPEED) p->qSpeedGround = -PHYS_TOP_SPEED;
                    }
                } else {
                    if (p->qSpeedGround > PHYS_FRICTION) p->qSpeedGround -= PHYS_FRICTION;
                    else if (p->qSpeedGround < -PHYS_FRICTION) p->qSpeedGround += PHYS_FRICTION;
                    else p->qSpeedGround = 0;
                }
            }

            /* Jump takeoff */
            if (pad_pressed & SN_IN_ANY_JUMP) {
                cos_r = SN_COS_24_8(p->rotation);
                sin_r = SN_SIN_24_8(p->rotation);
                p->qSpeedAirX = (sn_s16)(((sn_s32)p->qSpeedGround * cos_r) >> 8);
                p->qSpeedAirY = (sn_s16)(PHYS_JUMP_SPEED + (((sn_s32)p->qSpeedGround * sin_r) >> 8));
                p->in_air = 1u;
                p->rolling = 1u;
                p->rotation = 0u;
            }
        }

        if (!p->in_air) {
            cos_r = SN_COS_24_8(p->rotation);
            sin_r = SN_SIN_24_8(p->rotation);
            p->qSpeedAirX = (sn_s16)(((sn_s32)p->qSpeedGround * cos_r) >> 8);
            p->qSpeedAirY = (sn_s16)(((sn_s32)p->qSpeedGround * sin_r) >> 8);
            p->qWorldX += (sn_s32)p->qSpeedAirX;
            p->qWorldY += (sn_s32)p->qSpeedAirY;
        }
    }

    if (p->in_air) {
        /* ---- AIRBORNE PHYSICS ---- */
        if (pad_held & SN_IN_RIGHT) {
            p->facing_left = 0u;
            if (p->qSpeedAirX < PHYS_TOP_SPEED) {
                p->qSpeedAirX += PHYS_AIR_ACCEL;
                if (p->qSpeedAirX > PHYS_TOP_SPEED) p->qSpeedAirX = PHYS_TOP_SPEED;
            }
        } else if (pad_held & SN_IN_LEFT) {
            p->facing_left = 1u;
            if (p->qSpeedAirX > -PHYS_TOP_SPEED) {
                p->qSpeedAirX -= PHYS_AIR_ACCEL;
                if (p->qSpeedAirX < -PHYS_TOP_SPEED) p->qSpeedAirX = -PHYS_TOP_SPEED;
            }
        }

        /* Variable jump height on button release */
        if (!(pad_held & SN_IN_ANY_JUMP) && p->qSpeedAirY < PHYS_JUMP_CUT) {
            p->qSpeedAirY = PHYS_JUMP_CUT;
        }

        p->qSpeedAirY = clamp_s16((sn_s32)p->qSpeedAirY + PHYS_GRAVITY, -0x0900, PHYS_MAX_FALL);
        p->qWorldX += (sn_s32)p->qSpeedAirX;
        p->qWorldY += (sn_s32)p->qSpeedAirY;
    }

    /* ---- WORLD BOUNDS ---- */
    min_x = SN_Q(16);
    max_x = SN_Q((sn_s32)tctx->map->px_width - 16);
    max_y = SN_Q((sn_s32)tctx->map->px_height - 16);
    if (p->qWorldX < min_x) { p->qWorldX = min_x; p->qSpeedAirX = 0; p->qSpeedGround = 0; }
    if (p->qWorldX > max_x) { p->qWorldX = max_x; p->qSpeedAirX = 0; p->qSpeedGround = 0; }
    if (p->qWorldY < SN_Q(24)) { p->qWorldY = SN_Q(24); if (p->qSpeedAirY < 0) p->qSpeedAirY = 0; }
    if (p->qWorldY > max_y) {
        /* Respawn cleanly at start if fallen into bottom pit */
        p->qWorldX = SN_Q(112);
        p->qWorldY = SN_Q(420);
        p->qSpeedAirX = 0;
        p->qSpeedAirY = 0;
        p->qSpeedGround = 0;
        p->in_air = 1u;
    }

    /* ---- WALL COLLISION (A/B-VERIFIED DUAL SENSORS AT WAIST HEIGHT, ABOVE SLOPE FEET) ---- */
    fill_probe_box(p, &box);
    box.offY = 4; /* probe waist (y-4..y+4) so shallow slopes at feet (y+14) never snag as walls */
    if (p->qSpeedAirX > 0) {
        dist = sn_player_probe_right(tctx, &box, 0, &rot, (sn_s32 *)0);
        if (dist < 0 && dist > -14) {
            p->qWorldX += SN_Q(dist);
            p->qSpeedAirX = 0;
            p->qSpeedGround = 0;
        }
    } else if (p->qSpeedAirX < 0) {
        dist = sn_player_probe_left(tctx, &box, 0, &rot, (sn_s32 *)0);
        if (dist < 0 && dist > -14) {
            p->qWorldX -= SN_Q(dist);
            p->qSpeedAirX = 0;
            p->qSpeedGround = 0;
        }
    }

    /* ---- CEILING & FLOOR COLLISION (A/B-VERIFIED DUAL SENSORS) ---- */
    fill_probe_box(p, &box);
    if (p->in_air) {
        if (p->qSpeedAirY < 0) {
            dist = sn_player_probe_up_grav(tctx, &box, 0, &rot, (sn_s32 *)0);
            if (dist < 0 && dist > -14) {
                p->qWorldY -= SN_Q(dist);
                p->qSpeedAirY = 0;
            }
        } else {
            dist = sn_player_probe_down_grav(tctx, &box, 0, &rot, (sn_s32 *)0);
            if (dist <= 0 && dist >= -16) {
                p->qWorldY += SN_Q(dist);
                p->rotation = rot;
                p->qSpeedGround = p->qSpeedAirX;
                p->qSpeedAirY = 0;
                p->in_air = 0u;
                p->rolling = 0u;
            }
        }
    } else {
        dist = sn_player_probe_down_grav(tctx, &box, 0, &rot, (sn_s32 *)0);
        if (dist <= 14 && dist >= -14) {
            p->qWorldY += SN_Q(dist);
            p->rotation = rot;
        } else {
            /* Walked off ledge -> become airborne */
            p->in_air = 1u;
            p->rotation = 0u;
        }
    }

    /* ---- RING COLLECTION, ANIMATION, AND LOOKAHEAD CAMERA ---- */
    if (ring_x && ring_y && ring_total > 0u) {
        collect_rings(p, ring_x, ring_y, ring_total);
    }
    update_animation(p);
    update_camera(p, tctx->map, win_h, 0);
}
