/*
 * tcg_ngpc_minigames.c - Static 2-slot minigame registry for standalone NGPC
 * Tiny Chao Garden.
 *
 * Swap either slot in k_tcg_minigames[] to plug in a new minigame with its
 * own 24x16 NGPC entrance icon, shell palette, camera range, and shared
 * scratchpad RAM state without modifying world, camera, or K2GE Garden code.
 *
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 * Zero C string literals.
 */
#include "../../../include/tcg_minigame_api.h"
#include "../tcg_mg_matching.h"
#include "../tcg_mg_rps.h"
#include "tcg_ngpc_camera.h"
#include "tcg_ngpc_icons.h"

/* ---- Slot 0: Matching (Ocean Blue NGPC) ---- */

static void slot0_match_init(TcgMgState *arena) {
    u16 bi;
    s8 *flat_b = &arena->u.match.board[0][0];
    for (bi = 0u; bi < 30u; ++bi) {
        flat_b[bi] = -1;
    }
    arena->u.match.picks[0].card_id = -1;
    arena->u.match.picks[1].card_id = -1;
    arena->u.match.push_card = -1;
    tcg_v2_match_init(arena);
}

static void slot0_match_tick(TcgMgState *arena, TcgCoreState *core, const TcgMgHw *hw) {
    tcg_v2_match_main(arena, core, hw);
}

static void slot0_match_mirror(const TcgMgState *arena, TcgCoreState *core) {
    core->garden.mg_match_phase = (u8)arena->u.match.phase;
    core->garden.mg_match_substate = (u8)arena->u.match.sub_state;
    core->garden.mg_pause_state = (u8)arena->pause_blink;
    core->garden.mg_pause_cursor = (u8)arena->pause_cursor;
    core->garden.mg_intro_phase = (u8)arena->banner_phase;
}

static void slot0_match_focus(const TcgMgState *arena, s16 *out_x, s16 *out_y) {
    s16 fx;
    s16 fy;
    if (arena->u.match.phase == 5l && arena->u.match.chao_x > 0) {
        /* Follow Chao during peek walk */
        fx = arena->u.match.chao_x;
        fy = arena->u.match.chao_y;
    } else {
        fx = arena->u.match.cursor_x;
        fy = arena->u.match.cursor_y;
    }
    if (fx <= 0 && fy <= 0) {
#ifdef TCG_NGPC_GAMEPLAY_EXT
        fx = 80;
#else
        fx = 120;
#endif
        fy = 80;
    }
    if (out_x != 0) *out_x = fx;
    if (out_y != 0) *out_y = fy;
}

static s16 slot0_match_cam_max_x(void) {
#ifdef TCG_NGPC_GAMEPLAY_EXT
    return 0;  /* 5x5 Matching board = 160px wide -> zero horizontal scroll */
#else
    return 32; /* 6x5 retail Matching board (cols 0..23) */
#endif
}

static u8 slot0_match_peek(const TcgMgState *arena, const TcgCoreState *core) {
    if (arena->u.match.phase >= 5l && arena->u.match.paused == 0 &&
        (core->input.held & TCG_BTN_B) != 0u) {
        return 1u;
    }
    return 0u;
}

static const TcgMinigameModule k_mg_slot0_matching = {
    0u,
    TCG_CAM_MODE_MATCH,
    0u,
    0u,
    (u16)sizeof(TcgMatchState),
    0u,
    TCG_VA_MATCH_MAIN,
    tcg_ngpc_icon_match_tiles,
    tcg_ngpc_icon_match_pal,
    slot0_match_init,
    slot0_match_tick,
    slot0_match_mirror,
    slot0_match_focus,
    slot0_match_cam_max_x,
    slot0_match_peek
};

/* ---- Slot 1: Rock-Paper-Scissors (Platinum Silver NGPC) ---- */

static void slot1_rps_init(TcgMgState *arena) {
    tcg_v2_rps_init(arena);
}

static void slot1_rps_tick(TcgMgState *arena, TcgCoreState *core, const TcgMgHw *hw) {
    tcg_v2_rps_main(arena, core, hw);
}

static void slot1_rps_mirror(const TcgMgState *arena, TcgCoreState *core) {
    core->garden.mg_rps_cursor_idx = arena->u.rps.cursor_idx;
    core->garden.mg_rps_cursor_x = arena->u.rps.cursor_x;
    core->garden.mg_rps_phase = (u8)arena->u.rps.phase;
    core->garden.mg_rps_round = (u8)arena->u.rps.wave;
    core->garden.mg_rps_state = (u32)arena->u.rps.phase;
    core->garden.mg_pause_state = (u8)arena->pause_blink;
    core->garden.mg_pause_cursor = (u8)arena->pause_cursor;
    core->garden.mg_intro_phase = (u8)arena->banner_phase;
}

static void slot1_rps_focus(const TcgMgState *arena, s16 *out_x, s16 *out_y) {
    s16 fx = (s16)(arena->u.rps.cursor_x + 16);
    if (fx <= 16) {
        fx = 100;
    }
    if (out_x != 0) *out_x = fx;
    if (out_y != 0) *out_y = 112;
}

static s16 slot1_rps_cam_max_x(void) {
    return 16; /* 22x8=176px RPS field -> 16px max horizontal pan */
}

static u8 slot1_rps_peek(const TcgMgState *arena, const TcgCoreState *core) {
    (void)arena;
    (void)core;
    return 0u;
}

static const TcgMinigameModule k_mg_slot1_rps = {
    1u,
    TCG_CAM_MODE_RPS,
    1u,
    0u,
    (u16)sizeof(TcgRpsState),
    0u,
    TCG_VA_RPS_MAIN,
    tcg_ngpc_icon_rps_tiles,
    tcg_ngpc_icon_rps_pal,
    slot1_rps_init,
    slot1_rps_tick,
    slot1_rps_mirror,
    slot1_rps_focus,
    slot1_rps_cam_max_x,
    slot1_rps_peek
};

/* ---- 2-Slot Swappable Minigame Registry Table ---- */
static const TcgMinigameModule *const k_tcg_minigames[TCG_MINIGAME_SLOT_COUNT] = {
    &k_mg_slot0_matching,
    &k_mg_slot1_rps
};

const TcgMinigameModule *tcg_minigame_get(u8 slot_id) {
    if (slot_id >= (u8)TCG_MINIGAME_SLOT_COUNT) {
        return 0;
    }
    return k_tcg_minigames[slot_id];
}

const TcgMinigameModule *tcg_minigame_find_by_va(u32 main_cb_va) {
    u8 i;
    for (i = 0u; i < (u8)TCG_MINIGAME_SLOT_COUNT; ++i) {
        if (k_tcg_minigames[i]->main_cb_va == main_cb_va) {
            return k_tcg_minigames[i];
        }
    }
    return 0;
}

const TcgMinigameModule *tcg_minigame_find_by_cam_mode(u8 cam_mode) {
    u8 i;
    for (i = 0u; i < (u8)TCG_MINIGAME_SLOT_COUNT; ++i) {
        if (k_tcg_minigames[i]->cam_mode == cam_mode) {
            return k_tcg_minigames[i];
        }
    }
    return 0;
}

void tcg_minigame_scrub_arena(TcgMgState *arena, u16 state_bytes) {
    u8 *dst;
    u16 n;
    u16 i;

    if (arena == 0) {
        return;
    }
    n = state_bytes;
    if (n > (u16)TCG_MG_ARENA_BYTES) {
        n = (u16)TCG_MG_ARENA_BYTES;
    }
    dst = arena->u.raw;
    for (i = 0u; i < n; ++i) {
        dst[i] = 0u;
    }
}
