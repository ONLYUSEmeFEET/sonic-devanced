/*
 * tcg_ngpc_pacer.c - 60 Hz VBlank simulation pacer (Q12).
 *
 * Sim ticks once per 60 Hz VBlank. On frame overrun, render commit is skipped
 * while simulation catches up (backlog capped at 2). Any overrun beyond the
 * backlog cap is recorded in dropped_sim_ticks (must be 0 across 36,000-frame
 * soak).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#include "tcg_ngpc_pacer.h"

void tcg_ngpc_pacer_init(TcgNgpcPacer *p, u32 initial_vblank) {
    if (p == 0) {
        return;
    }
    p->last_vblank = initial_vblank;
    p->sim_ticks = 0ul;
    p->render_ticks = 0ul;
    p->skipped_renders = 0ul;
    p->dropped_sim_ticks = 0ul;
    p->pending_ticks = 0u;
    p->max_backlog = 0u;
    p->max_scanline = 0u;
    p->pad = 0u;
}

u8 tcg_ngpc_pacer_latch(TcgNgpcPacer *p, u32 current_vblank) {
    u32 elapsed;
    u32 total;

    if (p == 0) {
        return 0u;
    }

    elapsed = (u32)(current_vblank - p->last_vblank);
    p->last_vblank = current_vblank;

    total = (u32)p->pending_ticks + elapsed;
    if (total > (u32)TCG_PACER_MAX_BACKLOG) {
        p->dropped_sim_ticks = (u32)(p->dropped_sim_ticks + (total - (u32)TCG_PACER_MAX_BACKLOG));
        total = (u32)TCG_PACER_MAX_BACKLOG;
    }

    p->pending_ticks = (u8)total;
    if (p->pending_ticks > p->max_backlog) {
        p->max_backlog = p->pending_ticks;
    }
    return p->pending_ticks;
}

u8 tcg_ngpc_pacer_consume(TcgNgpcPacer *p, u8 *out_should_render) {
    u8 rem;
    u8 do_render;

    if (p == 0 || p->pending_ticks == 0u) {
        if (out_should_render != 0) {
            *out_should_render = 0u;
        }
        return 0u;
    }

    rem = (u8)(p->pending_ticks - 1u);
    p->pending_ticks = rem;
    p->sim_ticks = (u32)(p->sim_ticks + 1ul);

    if (rem == 0u) {
        do_render = 1u;
        p->render_ticks = (u32)(p->render_ticks + 1ul);
    } else {
        do_render = 0u;
        p->skipped_renders = (u32)(p->skipped_renders + 1ul);
    }

    if (out_should_render != 0) {
        *out_should_render = do_render;
    }
    return 1u;
}

void tcg_ngpc_pacer_record_scanline(TcgNgpcPacer *p, u8 scanline) {
    if (p == 0) {
        return;
    }
    if (scanline > p->max_scanline) {
        p->max_scanline = scanline;
    }
}
