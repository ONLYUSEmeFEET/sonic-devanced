/*
 * tcg_ngpc_devtrace.h - On-device NGPC trace & 36,000-frame soak runner
 * (compiled active only under -DTCG_DEVTRACE=1).
 *
 * Writes canonical TCGDT v1 trace records (221-byte logical states + 64-bit
 * per-frame chain digest + soak pacer telemetry) into unused Chip 0 flash
 * at 0x240000..0x277FFF (strictly below save banks 0x278000..0x27FFFF).
 *
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 */
#ifndef TCG_NGPC_DEVTRACE_H
#define TCG_NGPC_DEVTRACE_H

#include "../tcg_core.h"
#include "tcg_ngpc_camera.h"
#include "tcg_ngpc_input.h"
#include "tcg_ngpc_k2ge.h"
#include "tcg_ngpc_pacer.h"
#include "tcg_ngpc_world.h"

#define TCG_DEVTRACE_FLASH_BASE  0x240000ul
#define TCG_DEVTRACE_FLASH_LIMIT 0x278000ul
#define TCG_DEVTRACE_HDR_BYTES   32u
#define TCG_DEVTRACE_DIR_ENTRY_B 32u
#define TCG_DEVTRACE_MAX_CASES   32u
#define TCG_DEVTRACE_DATA_OFF    0x0420ul /* 32 + 32*32 = 1056 = 0x420 */
#define TCG_DEVTRACE_SNAP_BYTES  232u     /* 4(frame)+2(btn)+2(crc)+221(state)+3(pad) */

/* Shared canonical chain-hash helper (used on both NGPC device and PC host) */
typedef struct TcgTraceChainHash {
    u32 h_fnv;
    u32 h_mix;
} TcgTraceChainHash;

void tcg_trace_chain_init(TcgTraceChainHash *h);
void tcg_trace_chain_step(
    TcgTraceChainHash *h,
    u32 frame,
    u16 buttons,
    const u8 *state221
);
u16  tcg_trace_crc16_buf(const u8 *buf, u16 len);

#ifdef TCG_DEVTRACE
/* Run embedded corpus + soak on NGPC hardware/emulator; returns 1 on PASS */
u8 tcg_ngpc_devtrace_run(
    TcgCoreState *core,
    TcgNgpcWorld *world,
    TcgNgpcCamera *cam,
    TcgNgpcInputCtx *in_ctx,
    TcgNgpcK2geState *k2ge,
    TcgNgpcPacer *pacer,
    volatile u32 *vblank_counter
);
#endif

#endif /* TCG_NGPC_DEVTRACE_H */
