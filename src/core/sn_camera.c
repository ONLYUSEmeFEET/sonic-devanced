#include "sn_camera.h"

/*
 * Virtual 240x160 camera matching GBA Sonic Advance (Europe ASOP).
 * ref: sa2-main/src/game/shared/stage/camera.c (InitCamera / UpdateCamera)
 * cross-checked against SonicN 0x100A8FA8.
 */

static sn_s16 cam_clamp_s16(sn_s32 v, sn_s32 lo, sn_s32 hi) {
    if (hi < lo) {
        return (sn_s16)lo;
    }
    if (v < lo) return (sn_s16)lo;
    if (v > hi) return (sn_s16)hi;
    return (sn_s16)v;
}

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
}

void sn_camera_update_wh(SnCamera *cam, sn_s16 view_w, sn_s16 view_h,
                         sn_s16 px, sn_s16 py, sn_s8 off_y, sn_u8 in_air, sn_u8 grav_inv) {
    sn_s32 new_x;
    sn_s32 new_y;
    sn_s32 max_cx_pre;
    sn_s32 max_cy_pre;
    sn_s32 max_cx;
    sn_s32 max_cy;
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
    new_x = (sn_s32)cam->x;
    new_y = (sn_s32)cam->y;
    max_cx_pre = (sn_s32)cam->max_x - ((sn_s32)view_w + 1);
    max_cy_pre = (sn_s32)cam->max_y - ((sn_s32)view_h + 1);
    max_cx = (sn_s32)cam->max_x - (sn_s32)view_w;
    max_cy = (sn_s32)cam->max_y - (sn_s32)view_h;

    new_x = cam_clamp_s16(new_x, cam->min_x, max_cx_pre);
    new_y = cam_clamp_s16(new_y, cam->min_y, max_cy_pre);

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
        sn_s32 dx = (sn_s32)cam->target_x - new_x;
        if (dx > (sn_s32)cam->dead_x) {
            sn_s32 temp = dx - (sn_s32)cam->dead_x;
            sn_s32 step = (sn_s32)cam->max_dx;
            if (step > temp) step = temp;
            new_x += step;
        } else if (dx < -(sn_s32)cam->dead_x) {
            sn_s32 temp = dx + (sn_s32)cam->dead_x;
            sn_s32 step = -(sn_s32)cam->max_dx;
            if (step < temp) step = temp;
            new_x += step;
        }
    }
    new_x = cam_clamp_s16(new_x, cam->min_x, max_cx);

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
        sn_s32 dy = (sn_s32)cam->target_y - new_y;
        sn_s32 ddead = (sn_s32)cam->dead_y;
        if (dy > ddead) {
            sn_s32 temp = dy - ddead;
            sn_s32 step = (sn_s32)cam->max_dy;
            if (step > temp) step = temp;
            new_y += step;
        } else if (dy < -ddead) {
            sn_s32 temp = dy + ddead;
            sn_s32 step = -(sn_s32)cam->max_dy;
            if (step < temp) step = temp;
            new_y += step;
        }
    }
    new_y = cam_clamp_s16(new_y, cam->min_y, max_cy);
    new_x = cam_clamp_s16(new_x, cam->min_x, max_cx);
    new_y = cam_clamp_s16(new_y, cam->min_y, max_cy);

    cam->x = (sn_s16)(new_x + cam->shake_x);
    cam->y = (sn_s16)(new_y + cam->shake_y);
}

void sn_camera_update(SnCamera *cam, sn_s16 px, sn_s16 py, sn_s8 off_y, sn_u8 in_air, sn_u8 grav_inv) {
    sn_camera_update_wh(cam, SN_VIRT_W, SN_VIRT_H, px, py, off_y, in_air, grav_inv);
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
    sn_s16 anchor_x = facing_left ? 108 : 52;
    sn_s16 vx = (sn_s16)(px - anchor_x);
    sn_s16 vy = (sn_s16)(py - 70);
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
