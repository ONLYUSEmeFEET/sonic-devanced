/*
 * tcg_ngpc_pacer.h - 60 Hz VBlank simulation pacer with render-skip overrun
 * recovery (backlog capped at 2) and soak telemetry (Q12).
 *
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 */
#ifndef TCG_NGPC_PACER_H
#define TCG_NGPC_PACER_H

#include "../tcg_core.h"

#define TCG_PACER_MAX_BACKLOG 2u

typedef struct TcgNgpcPacer {
    u32 last_vblank;
    u32 sim_ticks;
    u32 render_ticks;
    u32 skipped_renders;
    u32 dropped_sim_ticks;
    u8  pending_ticks;
    u8  max_backlog;
    u8  max_scanline;
    u8  pad;
} TcgNgpcPacer;

void tcg_ngpc_pacer_init(TcgNgpcPacer *p, u32 initial_vblank);

/*
 * Latch elapsed 60 Hz VBlanks since the previous frame.
 * Caps pending simulation backlog at TCG_PACER_MAX_BACKLOG (2) and counts any
 * overflow beyond the cap as dropped_sim_ticks.
 * Returns the number of pending sim ticks ready to step (>= 0).
 */
u8 tcg_ngpc_pacer_latch(TcgNgpcPacer *p, u32 current_vblank);

/*
 * Consume one pending sim tick.
 * Sets *out_should_render = 1 if caught up (pending == 0 after decrement),
 * or 0 when behind (render skipped to catch up on sim, Q12).
 * Returns 1 if a tick was consumed, 0 if no ticks remain.
 */
u8 tcg_ngpc_pacer_consume(TcgNgpcPacer *p, u8 *out_should_render);

/* Record post-frame K2GE raster scanline (HW_RAS_V) for soak profiling */
void tcg_ngpc_pacer_record_scanline(TcgNgpcPacer *p, u8 scanline);

#endif /* TCG_NGPC_PACER_H */
