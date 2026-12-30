/*
 * tcg_goodbye.h - Lifted EU JoyBusTransferOverlayTask (passive non-JoyBus
 * path, with ISR JoyBus branches compiled out under TCG_DISABLE_JOYBUS per Q9).
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_GOODBYE_H
#define TCG_V2_GOODBYE_H

#include "tcg_core.h"
#include "tcg_menu.h"

#define TCG_VA_JOYBUS_SPARKLE_TASK 0x02002FB9UL
#define TCG_VA_JOYBUS_SPARKLE_OAM  0x02018D98UL

/* Optional JoyBus link flags (compiled out on standalone NGPC under TCG_DISABLE_JOYBUS) */
typedef struct TcgJoyBusLinkState {
    u8  recv_status;    /* EU 0x03003818 */
    u8  send_status;    /* EU 0x03003824 */
    u8  transfer_type;  /* EU 0x03003828 */
    u8  link_active;    /* EU 0x0300382C */
    u32 recv_len;       /* EU 0x03003820 */
    const u8 *recv_buf; /* EU 0x03002780 */
} TcgJoyBusLinkState;

typedef struct TcgJoyBusOverlayCtx {
    u16 *tilemap_buf;          /* EU 0x0203F800 */
    u16 *bg1_vram_base;        /* EU 0x0600E800 */
    const u16 *gc_icon_tiles;  /* EU 0x0201897A (4x5 u16) */
    TcgMsgLookupFn msg_lookup;
    void *msg_lookup_ctx;
    void (*on_joybus_set_mode)(void *ctx, u8 mode);
    void (*on_spawn_sparkle)(void *ctx, TcgTask *parent, u8 idx);
    void *cb_ctx;
} TcgJoyBusOverlayCtx;

/* @va 0x02002AE4 @status AB_PASS */
void tcg_v2_joybus_transfer_overlay_task(
    TcgCoreState *core,
    TcgTask *task,
    TcgJoyBusLinkState *link,
    const TcgJoyBusOverlayCtx *ctx
);

#endif /* TCG_V2_GOODBYE_H */
