#include "sn_camera.h"

/*
 * Virtual 240x160 camera matching GBA Sonic Advance (Europe ASOP).
 * ref: sa2-main/src/game/shared/stage/camera.c (InitCamera / UpdateCamera)
 * cross-checked against SonicN 0x100A8FA8.
 */

static sn_s16 s_active_vx;
static sn_s16 s_active_vy;
static sn_u8  s_active_view_set;
static sn_u8  s_bv_mode;
static sn_s16 s_bv_fx;
static sn_s16 s_bv_fy;
static sn_s8  s_look_dir;
static sn_u8  s_grav_inv;

#define SN_VIEW_LOOK_DELAY  24u
#define SN_VIEW_LOOK_MAX    56
#define SN_VIEW_LOOK_STEP   2
#define SN_VIEW_LOOK_RET    4

static sn_s16 cam_clamp_s16(sn_s32 v, sn_s32 lo, sn_s32 hi) {
    if (hi < lo) {
        return (sn_s16)lo;
    }
    if (v < lo) return (sn_s16)lo;
    if (v > hi) return (sn_s16)hi;
    return (sn_s16)v;
}

#define CAM_CLAMP16(out, v, lo, hi) do { \
    sn_s16 _v = (v); \
    sn_s16 _lo = (lo); \
    sn_s16 _hi = (hi); \
    if (_hi < _lo) (out) = _lo; \
    else if (_v < _lo) (out) = _lo; \
    else if (_v > _hi) (out) = _hi; \
    else (out) = _v; \
} while (0)

void sn_camera_init(SnCamera *cam, const SnCollisionMap *m, sn_s16 px, sn_s16 py, sn_s8 off_y) {
    sn_s32 max_x = m ? (sn_s32)m->px_width : SN_VIRT_W;
    sn_s32 max_y = m ? (sn_s32)m->px_height : SN_VIRT_H;

    cam->min_x = 0;
    cam->min_y = 0;
    cam->max_x = (sn_s16)max_x;
    cam->max_y = (sn_s16)max_y;

    cam->max_dx = 16;
    cam->max_dy = 12;
    cam->shift_x = 0;
    cam->shift_y = 0;
    cam->delay = 0;
    cam->dead_x = 8;
    cam->dead_y = 0;
    cam->offset_y_base = 0;
    cam->flags = 0u;
    cam->shake_x = 0;
    cam->shake_y = 0;
    cam->offset_y_cur = (sn_s16)((sn_s16)off_y - 4);
    cam->pan_active = 0u;
    cam->pan_min_y = 0;
    cam->pan_max_y = 0;
    cam->pan_min_x = 0;
    s_bv_mode = SN_BV_NONE;
    s_bv_fx = 0;
    s_bv_fy = 0;
    s_look_dir = 0;
    s_grav_inv = 0u;
    s_active_view_set = 0u;

    cam->target_x = (sn_s16)(px - SN_VIRT_CENTER_X);
    cam->target_y = (sn_s16)(py + cam->offset_y_base - SN_VIRT_CENTER_Y + cam->offset_y_cur);
    cam->x = cam_clamp_s16(cam->target_x, cam->min_x, (sn_s32)cam->max_x - SN_VIRT_W);
    cam->y = cam_clamp_s16(cam->target_y, cam->min_y, (sn_s32)cam->max_y - SN_VIRT_H);
}

void sn_camera_lock(SnCamera *cam, sn_s16 min_x, sn_s16 max_x, sn_s16 min_y, sn_s16 max_y) {
    cam->min_x = min_x;
    cam->max_x = max_x;
    cam->min_y = min_y;
    cam->max_y = max_y;
}

void sn_camera_pan_to(SnCamera *cam, sn_s16 min_y, sn_s16 max_y) {
    /* ref: sa2-main sa1/stage/enemies/bosses_misc.c CreatePreBossCameraPan */
    cam->pan_active = 1u;
    cam->pan_min_y = min_y;
    cam->pan_max_y = max_y;
    cam->pan_min_x = cam->min_x;
    cam->min_y = cam->y;
    cam->max_y = (sn_s16)(cam->y + SN_VIRT_H);
    if ((sn_s32)max_y > (sn_s32)cam->max_y) {
        cam->max_y = (sn_s16)(cam->y + 320);
    }
}

void sn_camera_set_boss_bounds(SnCamera *cam, sn_s16 min_y, sn_s16 max_y, sn_s16 min_x, sn_s16 max_x) {
    /* ref: sa2-main sa1/stage/enemies/bosses_misc.c Bosses_SetCamBounds (Task_8017244) */
    cam->pan_active = 2u;
    cam->pan_min_y = min_y;
    cam->pan_max_y = max_y;
    cam->pan_min_x = min_x;
    cam->min_y = cam->y;
    cam->max_y = (sn_s16)(cam->y + SN_VIRT_H);
    cam->min_x = cam->x;
    cam->max_x = max_x;
    if ((sn_s32)max_y > (sn_s32)cam->max_y) {
        cam->max_y = (sn_s16)(cam->y + 320);
    }
}

void sn_camera_unlock(SnCamera *cam, const SnCollisionMap *m) {
    cam->min_x = 0;
    cam->min_y = 0;
    cam->max_x = m ? (sn_s16)m->px_width : SN_VIRT_W;
    cam->max_y = m ? (sn_s16)m->px_height : SN_VIRT_H;
    cam->pan_active = 0u;
    s_bv_mode = SN_BV_NONE;
    s_bv_fx = 0;
    s_bv_fy = 0;
    s_look_dir = 0;
    s_grav_inv = 0u;
    s_active_view_set = 0u;
}

void sn_camera_update_wh(SnCamera *cam, sn_s16 view_w, sn_s16 view_h,
                         sn_s16 px, sn_s16 py, sn_s8 off_y, sn_u8 in_air, sn_u8 grav_inv) {
    sn_s16 new_x;
    sn_s16 new_y;
    sn_s16 max_cx_pre;
    sn_s16 max_cy_pre;
    sn_s16 max_cx;
    sn_s16 max_cy;
    s_grav_inv = grav_inv ? 1u : 0u;
    if (cam->pan_active) {
        /* ref: sa2-main sa1/stage/enemies/bosses_misc.c Task_PreBossCameraPan / Task_8017244 */
        if (cam->pan_min_y > cam->min_y) cam->min_y++;
        else if (cam->pan_min_y < cam->min_y) cam->min_y--;
        if (cam->pan_max_y > cam->max_y) cam->max_y++;
        else if (cam->pan_max_y < cam->max_y) cam->max_y--;
        if (cam->pan_active == 2u) {
            if (cam->pan_min_x > cam->min_x) cam->min_x++;
            else if (cam->pan_min_x < cam->min_x) cam->min_x--;
            if (cam->pan_min_y == cam->min_y && cam->pan_max_y == cam->max_y && cam->pan_min_x == cam->min_x) {
                cam->pan_active = 0u;
            }
        } else if (cam->pan_min_y == cam->min_y && cam->pan_max_y == cam->max_y) {
            cam->pan_active = 0u;
        }
    }
    max_cx = (sn_s16)(cam->max_x - view_w);
    max_cy = (sn_s16)(cam->max_y - view_h);
    max_cx_pre = (sn_s16)(max_cx - 1);
    max_cy_pre = (sn_s16)(max_cy - 1);

    CAM_CLAMP16(new_x, cam->x, cam->min_x, max_cx_pre);
    CAM_CLAMP16(new_y, cam->y, cam->min_y, max_cy_pre);

    if (cam->delay != 0) {
        cam->delay--;
    } else {
        if ((cam->flags & 1u) == 0u) {
            cam->target_x = (sn_s16)(px + cam->shift_x - (view_w >> 1));
        }
        if ((cam->flags & 2u) == 0u) {
            sn_s16 cur = cam->offset_y_cur;
            sn_s16 tgt = (sn_s16)((sn_s16)off_y - 4);
            if (grav_inv) {
                tgt = (sn_s16)(-tgt);
            }
            if (cur != tgt) {
                if (cur < tgt) {
                    cur = (sn_s16)(cur + 5);
                    if (cur > tgt) cur = tgt;
                } else {
                    cur = (sn_s16)(cur - 5);
                    if (cur < tgt) cur = tgt;
                }
                cam->offset_y_cur = cur;
            }
            cam->target_y = (sn_s16)(py + cam->shift_y - (view_h >> 1) + cam->offset_y_base + cam->offset_y_cur);
        }
    }

    {
        sn_s16 dx = (sn_s16)(cam->target_x - new_x);
        sn_s16 dead_x = cam->dead_x;
        if (dx > dead_x) {
            sn_s16 temp = (sn_s16)(dx - dead_x);
            sn_s16 step = cam->max_dx;
            if (step > temp) step = temp;
            new_x = (sn_s16)(new_x + step);
        } else if (dx < (sn_s16)(-dead_x)) {
            sn_s16 temp = (sn_s16)(dx + dead_x);
            sn_s16 step = (sn_s16)(-cam->max_dx);
            if (step < temp) step = temp;
            new_x = (sn_s16)(new_x + step);
        }
    }
    CAM_CLAMP16(new_x, new_x, cam->min_x, max_cx);

    if (in_air) {
        sn_s16 dy_dead = (sn_s16)(cam->dead_y + 4);
        if (dy_dead > 24) dy_dead = 24;
        cam->dead_y = dy_dead;
    } else {
        sn_s16 dy_dead = (sn_s16)(cam->dead_y - 4);
        if (dy_dead < 0) dy_dead = 0;
        cam->dead_y = dy_dead;
    }

    {
        sn_s16 dy = (sn_s16)(cam->target_y - new_y);
        sn_s16 ddead = cam->dead_y;
        if (dy > ddead) {
            sn_s16 temp = (sn_s16)(dy - ddead);
            sn_s16 step = cam->max_dy;
            if (step > temp) step = temp;
            new_y = (sn_s16)(new_y + step);
        } else if (dy < (sn_s16)(-ddead)) {
            sn_s16 temp = (sn_s16)(dy + ddead);
            sn_s16 step = (sn_s16)(-cam->max_dy);
            if (step < temp) step = temp;
            new_y = (sn_s16)(new_y + step);
        }
    }
    CAM_CLAMP16(new_y, new_y, cam->min_y, max_cy);

    cam->x = (sn_s16)(new_x + cam->shake_x);
    cam->y = (sn_s16)(new_y + cam->shake_y);
}

void sn_camera_update(SnCamera *cam, sn_s16 px, sn_s16 py, sn_s8 off_y, sn_u8 in_air, sn_u8 grav_inv) {
    sn_camera_update_wh(cam, SN_VIRT_W, SN_VIRT_H, px, py, off_y, in_air, grav_inv);
}

void sn_camera_set_boss_view(sn_u8 mode, sn_s16 focus_x, sn_s16 focus_y) {
    s_bv_mode = mode;
    s_bv_fx = focus_x;
    s_bv_fy = focus_y;
}

void sn_camera_set_look_dir(sn_s8 dir) {
    if (dir < 0) {
        s_look_dir = -1;
    } else if (dir > 0) {
        s_look_dir = 1;
    } else {
        s_look_dir = 0;
    }
}

void sn_camera_set_grav_inv(sn_u8 grav_inv) {
    s_grav_inv = grav_inv ? 1u : 0u;
}

void sn_view_cam_reset(SnViewCam *vc) {
    if (!vc) {
        return;
    }
    vc->anchor_x = 60;
    vc->vx = 0;
    vc->vy = 0;
    vc->initialized = 0u;
    vc->delay_lead = 0u;
    vc->look_y = 0;
    vc->look_timer = 0u;
    s_bv_mode = SN_BV_NONE;
    s_bv_fx = 0;
    s_bv_fy = 0;
    s_look_dir = 0;
    s_grav_inv = 0u;
    s_active_view_set = 0u;
}

void sn_view_cam_update(
    SnViewCam *vc,
    const SnCamera *cam,
    sn_s16 px,
    sn_s16 py,
    sn_u8 facing_left,
    sn_u8 in_air
) {
    sn_s16 target_anchor;
    sn_s16 lo_x;
    sn_s16 hi_x;
    sn_s16 lo_y;
    sn_s16 hi_y;
    sn_s16 tx;
    sn_s16 ty;
    sn_s16 dx;
    sn_s16 dy;
    sn_s16 dead_y;
    sn_s16 step_y;
    sn_s16 y_anchor;
    sn_u8  bv_mode;
    sn_s16 bv_fx;
    sn_s16 bv_fy;
    sn_u8  is_b4_bounds;
    sn_s8  eff_look;
    sn_s16 prev_look;
    sn_s16 map_max_vy;

    if (!vc || !cam) {
        return;
    }

    prev_look = vc->look_y;
    bv_mode = s_bv_mode;
    bv_fx = s_bv_fx;
    bv_fy = s_bv_fy;
    s_bv_mode = SN_BV_NONE;
    s_bv_fx = 0;
    s_bv_fy = 0;

    is_b4_bounds = (sn_u8)(
        cam->pan_active == 0u &&
        (sn_s16)(cam->max_x - cam->min_x) == 320 &&
        (sn_s16)(cam->max_y - cam->min_y) == 192
    );

    /* Fast path for standard 160x120 traversal (no boss-view flags, no Up/Down look pan, no spindash delay/grav_inv) */
    if (vc->initialized && bv_mode == SN_BV_NONE && s_look_dir == 0 && vc->look_y == 0 &&
        !is_b4_bounds && s_grav_inv == 0u && cam->delay == 0 && vc->delay_lead == 0u) {
        vc->look_timer = 0u;
        target_anchor = facing_left ? 100 : 60;
        if (vc->anchor_x != target_anchor) {
            if (vc->anchor_x < target_anchor) {
                vc->anchor_x = (sn_s16)(vc->anchor_x + 4);
                if (vc->anchor_x > target_anchor) vc->anchor_x = target_anchor;
            } else {
                vc->anchor_x = (sn_s16)(vc->anchor_x - 4);
                if (vc->anchor_x < target_anchor) vc->anchor_x = target_anchor;
            }
        }
        lo_x = cam->x;
        hi_x = (sn_s16)(lo_x + (SN_VIRT_W - SN_VIEW_W));
        tx = (sn_s16)(px - vc->anchor_x);
        if (tx < lo_x) tx = lo_x;
        else if (tx > hi_x) tx = hi_x;
        dx = (sn_s16)(tx - vc->vx);
        if (dx > 16) dx = 16;
        else if (dx < -16) dx = -16;
        tx = (sn_s16)(vc->vx + dx);
        if (tx < lo_x) tx = lo_x;
        else if (tx > hi_x) tx = hi_x;
        vc->vx = tx;

        /* Decouple normal traversal vy clamp from cam->y's +/-5px offset_y_cur wobble on jump/land
           while keeping SnCamera untouched for GBA parity and clamping strictly to map bounds. */
        if (cam->max_y > cam->min_y) {
            map_max_vy = (sn_s16)(cam->max_y - SN_VIEW_H);
            if (map_max_vy < cam->min_y) map_max_vy = cam->min_y;
            lo_y = cam->min_y;
            hi_y = map_max_vy;
        } else {
            lo_y = cam->y;
            hi_y = (sn_s16)(cam->y + (SN_VIRT_H - SN_VIEW_H));
        }

        ty = (sn_s16)(py - 68);
        if (ty < lo_y) ty = lo_y;
        else if (ty > hi_y) ty = hi_y;
        dy = (sn_s16)(ty - vc->vy);
        dead_y = in_air ? 12 : 4;
        step_y = 6;
        if (dy > dead_y) {
            sn_s16 want = (sn_s16)(dy - dead_y);
            if (want > 12) want = 12;
            else if (want > step_y && dy < 28) want = step_y;
            ty = (sn_s16)(vc->vy + want);
        } else if (dy < -dead_y) {
            sn_s16 want = (sn_s16)(dy + dead_y);
            if (want < -12) want = -12;
            else if (want < -step_y && dy > -28) want = (sn_s16)(-step_y);
            ty = (sn_s16)(vc->vy + want);
        } else {
            ty = vc->vy;
        }
        if (ty < lo_y) ty = lo_y;
        else if (ty > hi_y) ty = hi_y;
        vc->vy = ty;
        return;
    }

    if ((bv_mode & SN_BV_BIAS_Y_UP) != 0u || is_b4_bounds) {
        y_anchor = 102;
    } else if (s_grav_inv != 0u) {
        y_anchor = 40;
    } else {
        y_anchor = 68;
    }

    /* SA1-style hold Up/Down vertical look pan (presentation only, never touches SnCamera) */
    if (s_look_dir != 0 || vc->look_y != 0) {
        eff_look = (!in_air && (bv_mode & SN_BV_FOCUS_Y) == 0u) ? s_look_dir : 0;
        if (eff_look != 0) {
            if (vc->look_timer < SN_VIEW_LOOK_DELAY) {
                vc->look_timer++;
            } else if (eff_look < 0) {
                if (vc->look_y > (sn_s16)(-SN_VIEW_LOOK_MAX)) {
                    vc->look_y = (sn_s16)(vc->look_y - SN_VIEW_LOOK_STEP);
                    if (vc->look_y < (sn_s16)(-SN_VIEW_LOOK_MAX)) {
                        vc->look_y = (sn_s16)(-SN_VIEW_LOOK_MAX);
                    }
                }
            } else {
                if (vc->look_y < SN_VIEW_LOOK_MAX) {
                    vc->look_y = (sn_s16)(vc->look_y + SN_VIEW_LOOK_STEP);
                    if (vc->look_y > SN_VIEW_LOOK_MAX) {
                        vc->look_y = SN_VIEW_LOOK_MAX;
                    }
                }
            }
        } else {
            vc->look_timer = 0u;
            if (vc->look_y > 0) {
                vc->look_y = (sn_s16)(vc->look_y - SN_VIEW_LOOK_RET);
                if (vc->look_y < 0) vc->look_y = 0;
            } else if (vc->look_y < 0) {
                vc->look_y = (sn_s16)(vc->look_y + SN_VIEW_LOOK_RET);
                if (vc->look_y > 0) vc->look_y = 0;
            }
        }
    } else {
        vc->look_timer = 0u;
    }

    target_anchor = ((bv_mode & SN_BV_CENTER_X) != 0u) ? (SN_VIEW_W >> 1) : (facing_left ? 100 : 60);
    if (cam->delay > 0 && (bv_mode & (SN_BV_LOCK_X | SN_BV_MOON_FRAMING | SN_BV_FOCUS_X)) == 0u) {
        vc->delay_lead = 1u;
    } else if ((bv_mode & (SN_BV_LOCK_X | SN_BV_MOON_FRAMING | SN_BV_FOCUS_X)) != 0u) {
        vc->delay_lead = 0u;
    }
    if (vc->delay_lead != 0u) {
        lo_x = cam->min_x;
        hi_x = (sn_s16)(cam->max_x - SN_VIEW_W);
        if (hi_x < lo_x) hi_x = lo_x;
    } else {
        lo_x = cam->x;
        hi_x = (sn_s16)(cam->x + (SN_VIRT_W - SN_VIEW_W));
    }
    if ((bv_mode & SN_BV_CLAMP_MAX_X) != 0u) {
        sn_s16 max_right = ((bv_mode & SN_BV_FOCUS_X) != 0u) ? cam->max_x : bv_fx;
        sn_s16 cap_hi = (sn_s16)(max_right - SN_VIEW_W);
        if (cap_hi < lo_x) cap_hi = lo_x;
        if (cap_hi < hi_x) hi_x = cap_hi;
    }

    lo_y = cam->y;
    hi_y = (sn_s16)(cam->y + (SN_VIRT_H - SN_VIEW_H));
    if (cam->max_y > cam->min_y) {
        map_max_vy = (sn_s16)(cam->max_y - SN_VIEW_H);
        if (map_max_vy < cam->min_y) {
            map_max_vy = cam->min_y;
        }
        if ((bv_mode & SN_BV_ARENA_Y) != 0u) {
            if (cam->min_y < lo_y) {
                lo_y = cam->min_y;
            }
            if (map_max_vy > hi_y) {
                hi_y = map_max_vy;
            }
        }
        if (vc->look_y < 0) {
            sn_s16 pan_lo = (sn_s16)(cam->y + vc->look_y);
            if (pan_lo < cam->min_y) pan_lo = cam->min_y;
            if (pan_lo < lo_y) lo_y = pan_lo;
        } else if (vc->look_y > 0) {
            sn_s16 pan_hi = (sn_s16)(hi_y + vc->look_y);
            if (pan_hi > map_max_vy) pan_hi = map_max_vy;
            if (pan_hi > hi_y) hi_y = pan_hi;
        }
        if (hi_y > map_max_vy) {
            hi_y = map_max_vy;
        }
        if (lo_y < cam->min_y) {
            lo_y = cam->min_y;
        }
        if (hi_y < lo_y) {
            hi_y = lo_y;
        }
    }

    if (!vc->initialized) {
        vc->anchor_x = target_anchor;
        if ((bv_mode & SN_BV_LOCK_X) != 0u) {
            tx = lo_x;
        } else if ((bv_mode & SN_BV_MOON_FRAMING) != 0u) {
            sn_s16 min_px = (sn_s16)(px - (SN_VIEW_W - 14));
            sn_s16 max_px = (sn_s16)(px - 14);
            tx = (sn_s16)(bv_fx - 120);
            if (tx < min_px) tx = min_px;
            if (tx > max_px) tx = max_px;
            CAM_CLAMP16(tx, tx, lo_x, hi_x);
        } else {
            CAM_CLAMP16(tx, (sn_s16)(px - vc->anchor_x), lo_x, hi_x);
        }
        vc->vx = tx;
        if ((bv_mode & SN_BV_MOON_FRAMING) != 0u) {
            sn_s16 min_py = (sn_s16)(py - (SN_VIEW_H - 14));
            sn_s16 max_py = (sn_s16)(py - 14);
            ty = (sn_s16)(bv_fy - 56);
            if (ty < min_py) ty = min_py;
            if (ty > max_py) ty = max_py;
            CAM_CLAMP16(vc->vy, ty, lo_y, hi_y);
        } else {
            CAM_CLAMP16(vc->vy, (sn_s16)(py - y_anchor), lo_y, hi_y);
        }
        vc->initialized = 1u;
        return;
    }

    /* Smooth horizontal look-ahead slew (+/-4 px/frame) instead of 1-frame snap */
    if (vc->anchor_x < target_anchor) {
        vc->anchor_x = (sn_s16)(vc->anchor_x + 4);
        if (vc->anchor_x > target_anchor) vc->anchor_x = target_anchor;
    } else if (vc->anchor_x > target_anchor) {
        vc->anchor_x = (sn_s16)(vc->anchor_x - 4);
        if (vc->anchor_x < target_anchor) vc->anchor_x = target_anchor;
    }

    if ((bv_mode & SN_BV_LOCK_X) != 0u) {
        tx = lo_x;
    } else if ((bv_mode & SN_BV_MOON_FRAMING) != 0u) {
        /* Frame both Super Sonic (>=14px margin) and SCR1 Giant Super Egg Robo on right */
        sn_s16 min_px = (sn_s16)(px - (SN_VIEW_W - 14));
        sn_s16 max_px = (sn_s16)(px - 14);
        tx = (sn_s16)(bv_fx - 120);
        if (tx < min_px) tx = min_px;
        if (tx > max_px) tx = max_px;
        CAM_CLAMP16(tx, tx, lo_x, hi_x);
    } else if ((bv_mode & SN_BV_FOCUS_X) != 0u) {
        sn_s16 mid_x = (sn_s16)(px + (sn_s16)((bv_fx - px) >> 1));
        sn_s16 min_px = (sn_s16)(px - (SN_VIEW_W - 14));
        sn_s16 max_px = (sn_s16)(px - 14);
        tx = (sn_s16)(mid_x - (SN_VIEW_W >> 1));
        if (tx < min_px) tx = min_px;
        if (tx > max_px) tx = max_px;
        CAM_CLAMP16(tx, tx, lo_x, hi_x);
    } else {
        CAM_CLAMP16(tx, (sn_s16)(px - vc->anchor_x), lo_x, hi_x);
    }
    dx = (sn_s16)(tx - vc->vx);
    if (dx > 16) dx = 16;
    if (dx < -16) dx = -16;
    CAM_CLAMP16(vc->vx, (sn_s16)(vc->vx + dx), lo_x, hi_x);
    if (vc->delay_lead != 0u && cam->delay == 0 &&
        vc->vx >= cam->x && vc->vx <= (sn_s16)(cam->x + (SN_VIRT_W - SN_VIEW_W))) {
        vc->delay_lead = 0u;
    }

    /* Vertical deadzone + smooth tracking inside [lo_y .. hi_y] */
    if ((bv_mode & SN_BV_MOON_FRAMING) != 0u) {
        sn_s16 min_py = (sn_s16)(py - (SN_VIEW_H - 14));
        sn_s16 max_py = (sn_s16)(py - 14);
        ty = (sn_s16)(bv_fy - 56);
        if (ty < min_py) ty = min_py;
        if (ty > max_py) ty = max_py;
        CAM_CLAMP16(ty, ty, lo_y, hi_y);
    } else if ((bv_mode & SN_BV_FOCUS_Y) != 0u) {
        CAM_CLAMP16(ty, (sn_s16)(bv_fy - (SN_VIEW_H >> 1)), lo_y, hi_y);
    } else {
        CAM_CLAMP16(ty, (sn_s16)(py - y_anchor + vc->look_y), lo_y, hi_y);
        if ((bv_mode & SN_BV_BIAS_Y_UP) != 0u && bv_fy > 0) {
            sn_s16 floor_lo = (sn_s16)(bv_fy - (SN_VIEW_H - 2));
            if (floor_lo > lo_y) {
                sn_s16 want_y = (floor_lo < hi_y) ? floor_lo : hi_y;
                if (ty < want_y) ty = want_y;
            }
        }
    }
    dy = (sn_s16)(ty - vc->vy);
    if (vc->look_y != 0 || prev_look != 0 || (bv_mode & (SN_BV_FOCUS_Y | SN_BV_MOON_FRAMING)) != 0u) {
        dead_y = 0;
        step_y = 6;
    } else if ((bv_mode & SN_BV_ARENA_Y) != 0u) {
        dead_y = 2;
        step_y = 6;
    } else if (in_air) {
        dead_y = 8;
        step_y = 6;
    } else {
        dead_y = 8;
        step_y = 6;
    }
    if (dy > dead_y) {
        sn_s16 want = (sn_s16)(dy - dead_y);
        if (want > 12) want = 12;
        else if (want > step_y && dy < 28) want = step_y;
        vc->vy = (sn_s16)(vc->vy + want);
    } else if (dy < -dead_y) {
        sn_s16 want = (sn_s16)(dy + dead_y);
        if (want < -12) want = -12;
        else if (want < -step_y && dy > -28) want = (sn_s16)(-step_y);
        vc->vy = (sn_s16)(vc->vy + want);
    }
    CAM_CLAMP16(vc->vy, vc->vy, lo_y, hi_y);
}

void sn_camera_set_active_view(sn_s16 vx, sn_s16 vy) {
    s_active_vx = vx;
    s_active_vy = vy;
    s_active_view_set = 1u;
}

void sn_camera_get_active_view(sn_s16 *out_vx, sn_s16 *out_vy) {
    if (out_vx) *out_vx = s_active_vx;
    if (out_vy) *out_vy = s_active_vy;
}

sn_u8 sn_camera_has_active_view(void) {
    return s_active_view_set;
}

void sn_camera_get_view(
    const SnCamera *cam,
    sn_s16 px,
    sn_s16 py,
    sn_u8 facing_left,
    sn_s16 *out_vx,
    sn_s16 *out_vy
) {
    /*
     * DV-002: derive the 160x120 NGPC LetterBox presentation window strictly
     * inside the virtual 240x160 camera rectangle [cam->x..cam->x+240, cam->y..cam->y+160].
     */
    sn_s16 anchor_x = facing_left ? 100 : 60;
    sn_s16 vx = (sn_s16)(px - anchor_x);
    sn_s16 vy = (sn_s16)(py - (s_grav_inv ? 40 : 60));
    sn_s16 lo_x = cam->x;
    sn_s16 hi_x = (sn_s16)(cam->x + (SN_VIRT_W - SN_VIEW_W));
    sn_s16 lo_y = cam->y;
    sn_s16 hi_y = (sn_s16)(cam->y + (SN_VIRT_H - SN_VIEW_H));

    if (vx < lo_x) vx = lo_x;
    if (vx > hi_x) vx = hi_x;
    if (vy < lo_y) vy = lo_y;
    if (vy > hi_y) vy = hi_y;

    if (out_vx) *out_vx = vx;
    if (out_vy) *out_vy = vy;
}
