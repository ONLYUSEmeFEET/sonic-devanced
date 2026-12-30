/*
 * tcg_ngpc_camera.c - Unscaled 160x152 cursor-follow camera over the
 * 240x160 retail virtual frame (Q4/Q17).
 *
 * Keeps the active cursor inside the visible 160x152 viewport across every
 * screen (garden, shop panel, rename grid, Matching, and RPS) and slides side
 * panels cleanly into view as the cursor approaches either horizontal edge.
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#include "tcg_ngpc_camera.h"
#include "../../../include/tcg_minigame_api.h"

static s16 clamp_s16(s16 v, s16 lo, s16 hi) {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static s16 step_toward(s16 cur, s16 target, s16 max_step) {
    s16 delta = (s16)(target - cur);
    if (delta > max_step) {
        return (s16)(cur + max_step);
    }
    if (delta < (s16)(0 - max_step)) {
        return (s16)(cur - max_step);
    }
    return target;
}

static s16 mode_max_x(u8 mode) {
    const TcgMinigameModule *mg;
    if (mode == TCG_CAM_MODE_RENAME) {
        return TCG_CAM_MAX_X; /* 80: full 240px Rename grid + OK/CANCEL/Name bar */
    }
    mg = tcg_minigame_find_by_cam_mode(mode);
    if (mg != 0 && mg->get_cam_max_x != 0) {
        return mg->get_cam_max_x();
    }
    /* Garden (22*8=176px) and Shop: 16px max pan, zero sidebar scroll */
    return 16;
}

static s16 compute_target_x(s16 focus_x, u8 mode, s8 shop_boundary_x) {
    s16 tx;
    s16 max_x = mode_max_x(mode);

    /* When left shop panel is open and cursor is inside it, frame x=0..159 */
    if (mode == TCG_CAM_MODE_SHOP ||
        (shop_boundary_x > 11 && focus_x < (s16)shop_boundary_x)) {
        return 0;
    }

    tx = (s16)(focus_x - TCG_CAM_HALF_W);
    return clamp_s16(tx, 0, max_x);
}

static s16 compute_target_y(s16 focus_y) {
    s16 ty = (s16)(focus_y - TCG_CAM_HALF_H);
    return clamp_s16(ty, 0, TCG_CAM_MAX_Y);
}

void tcg_ngpc_camera_init(TcgNgpcCamera *cam) {
    if (cam == 0) {
        return;
    }
    cam->cam_x = 0;
    cam->cam_y = 0;
    cam->focus_x = 88;
    cam->focus_y = 80;
    cam->mode = TCG_CAM_MODE_GARDEN;
    cam->snapped = 0u;
    cam->pad[0] = 0u;
    cam->pad[1] = 0u;
}

void tcg_ngpc_camera_snap(TcgNgpcCamera *cam, s16 focus_x, s16 focus_y, u8 mode) {
    s16 fx;
    s16 fy;

    if (cam == 0) {
        return;
    }
    fx = clamp_s16(focus_x, 0, (s16)(TCG_VIRT_WIDTH - 1u));
    fy = clamp_s16(focus_y, 0, (s16)(TCG_VIRT_HEIGHT - 1u));
    cam->focus_x = fx;
    cam->focus_y = fy;
    cam->mode = mode;
    cam->cam_x = compute_target_x(fx, mode, 0);
    cam->cam_y = compute_target_y(fy);
    cam->snapped = 1u;
}

void tcg_ngpc_camera_update(
    TcgNgpcCamera *cam,
    s16 focus_x,
    s16 focus_y,
    u8 mode,
    s8 shop_boundary_x
) {
    s16 fx;
    s16 fy;
    s16 tx;
    s16 ty;
    s16 nx;
    s16 ny;
    s16 min_cx;
    s16 max_cx;
    s16 min_cy;
    s16 max_cy;

    if (cam == 0) {
        return;
    }

    fx = clamp_s16(focus_x, 0, (s16)(TCG_VIRT_WIDTH - 1u));
    fy = clamp_s16(focus_y, 0, (s16)(TCG_VIRT_HEIGHT - 1u));
    tx = compute_target_x(fx, mode, shop_boundary_x);
    ty = compute_target_y(fy);

    if (cam->snapped == 0u || cam->mode != mode) {
        nx = tx;
        ny = ty;
        cam->snapped = 1u;
    } else {
        nx = step_toward(cam->cam_x, tx, TCG_CAM_PAN_SPEED_X);
        ny = step_toward(cam->cam_y, ty, TCG_CAM_PAN_SPEED_Y);
    }

    /* Hard visibility invariant: keep active cursor inside safe margins */
    min_cx = (s16)(fx - (s16)(TCG_NGPC_VIEW_WIDTH - TCG_CAM_EDGE_PAD_X));
    max_cx = (s16)(fx - TCG_CAM_EDGE_PAD_X);
    if (nx < min_cx) {
        nx = min_cx;
    }
    if (nx > max_cx) {
        nx = max_cx;
    }
    nx = clamp_s16(nx, 0, mode_max_x(mode));

    min_cy = (s16)(fy - (s16)(TCG_NGPC_VIEW_HEIGHT - TCG_CAM_EDGE_PAD_Y));
    max_cy = (s16)(fy - TCG_CAM_EDGE_PAD_Y);
    if (ny < min_cy) {
        ny = min_cy;
    }
    if (ny > max_cy) {
        ny = max_cy;
    }
    ny = clamp_s16(ny, 0, TCG_CAM_MAX_Y);

    cam->cam_x = nx;
    cam->cam_y = ny;
    cam->focus_x = fx;
    cam->focus_y = fy;
    cam->mode = mode;
}

void tcg_ngpc_camera_derive_focus(
    const TcgCoreState *core,
    s16 *out_x,
    s16 *out_y,
    u8 *out_mode
) {
    s16 fx = 88;
    s16 fy = 80;
    u8 mode = TCG_CAM_MODE_GARDEN;

    if (core == 0) {
        if (out_x != 0) *out_x = fx;
        if (out_y != 0) *out_y = fy;
        if (out_mode != 0) *out_mode = mode;
        return;
    }

    if (core->render_out != 0 &&
        (core->render_out->cursor_x != 0 || core->render_out->cursor_y != 0)) {
        fx = (s16)core->render_out->cursor_x;
        fy = (s16)core->render_out->cursor_y;
    } else if (core->garden.mg_rps_phase != 0u) {
        mode = TCG_CAM_MODE_RPS;
        fx = (s16)core->garden.mg_rps_cursor_x;
        fy = 112;
    } else if (core->garden.mg_match_phase != 0u) {
        mode = TCG_CAM_MODE_MATCH;
        fx = 120;
        fy = 80;
    } else if (core->garden.shop_boundary_x > 20) {
        mode = TCG_CAM_MODE_SHOP;
        fx = 40;
        fy = 80;
    } else {
        /* Follow active Chao or Egg coordinate in save_sector when idle (0xFF = absent) */
        if (core->save_sector[TCG_SAV_OFF_CHAO_STATE] != 0xFFu) {
            fx = (s16)core->save_sector[TCG_SAV_OFF_CHAO_X];
            fy = (s16)core->save_sector[TCG_SAV_OFF_CHAO_Y];
        } else if (core->save_sector[TCG_SAV_OFF_EGG_STATE] != 0xFFu) {
            fx = (s16)core->save_sector[TCG_SAV_OFF_EGG_X];
            fy = (s16)core->save_sector[TCG_SAV_OFF_EGG_Y];
        }
        if (fx <= 0 || fx >= (s16)TCG_VIRT_WIDTH) {
            fx = 88;
        }
        if (fy <= 0 || fy >= (s16)TCG_VIRT_HEIGHT) {
            fy = 80;
        }
    }

    if (out_x != 0) *out_x = fx;
    if (out_y != 0) *out_y = fy;
    if (out_mode != 0) *out_mode = mode;
}

s16 tcg_ngpc_camera_world_to_screen_x(const TcgNgpcCamera *cam, s16 virt_x) {
    if (cam == 0) {
        return virt_x;
    }
    return (s16)(virt_x - cam->cam_x);
}

s16 tcg_ngpc_camera_world_to_screen_y(const TcgNgpcCamera *cam, s16 virt_y) {
    if (cam == 0) {
        return virt_y;
    }
    return (s16)(virt_y - cam->cam_y);
}

u8 tcg_ngpc_camera_bg_ofs_x(const TcgNgpcCamera *cam, u16 gba_hofs) {
    u16 cx = (cam != 0) ? (u16)cam->cam_x : 0u;
    return (u8)((gba_hofs + cx) & 0x00FFu);
}

u8 tcg_ngpc_camera_bg_ofs_y(const TcgNgpcCamera *cam, u16 gba_vofs) {
    u16 cy = (cam != 0) ? (u16)cam->cam_y : 0u;
    return (u8)((gba_vofs + cy) & 0x00FFu);
}
