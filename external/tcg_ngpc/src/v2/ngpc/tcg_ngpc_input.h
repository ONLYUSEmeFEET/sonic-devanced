/*
 * tcg_ngpc_input.h - NGPC joypad mapping to EU GBA REG_KEYINPUT and
 * OPTION menu extension (TCG_NGPC_MENU_EXT, Q10/Q15).
 *
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 */
#ifndef TCG_NGPC_INPUT_H
#define TCG_NGPC_INPUT_H

#include "../tcg_core.h"

/* NGPC HW_JOYPAD active-high bitmasks (matches src/hw/ngpc_regs.h) */
#define TCG_NGPC_PAD_UP      0x01u
#define TCG_NGPC_PAD_DOWN    0x02u
#define TCG_NGPC_PAD_LEFT    0x04u
#define TCG_NGPC_PAD_RIGHT   0x08u
#define TCG_NGPC_PAD_A       0x10u
#define TCG_NGPC_PAD_B       0x20u
#define TCG_NGPC_PAD_OPTION  0x40u

/* OPTION menu item count (CONTINUE / SHOP / RENAME / SAVE & EXIT) */
#define TCG_OPT_MENU_ITEMS   4u
#define TCG_OPT_ACT_NONE     0u
#define TCG_OPT_ACT_CONTINUE 1u
#define TCG_OPT_ACT_SHOP     2u
#define TCG_OPT_ACT_RENAME   3u
#define TCG_OPT_ACT_SAVEEXIT 4u

typedef struct TcgNgpcInputCtx {
    u8  override_active;
    u8  prev_pad;
    u8  opt_open;
    u8  opt_cursor;
    u16 override_buttons; /* Active-high GBA button mask for devtrace replay */
    u16 injected_mask;    /* 1-frame active-high GBA mask (e.g. TCG_BTN_L for SHOP) */
} TcgNgpcInputCtx;

void tcg_ngpc_input_init(TcgNgpcInputCtx *ctx);

/*
 * Convert NGPC active-high HW_JOYPAD byte to GBA active-low REG_KEYINPUT word:
 *   A->A, B->B, OPTION->START, D-pad->D-pad, A+B+OPTION->soft-reset (0x000B).
 */
u16  tcg_ngpc_pad_to_gba_keyinput(u8 ngpc_pad, u16 injected_active_high);

/* Read active-low GBA keyinput suitable for TcgPlatformOps.read_keyinput */
u16  tcg_ngpc_input_read_keyinput(TcgNgpcInputCtx *ctx, u8 hw_pad);

/* Devtrace / host test deterministic button injection (active-high GBA mask) */
void tcg_ngpc_input_set_override(TcgNgpcInputCtx *ctx, u16 active_high_btns);
void tcg_ngpc_input_clear_override(TcgNgpcInputCtx *ctx);

#ifdef TCG_NGPC_MENU_EXT
/*
 * Update NGPC OPTION menu (Q10/Q15).
 * Returns TCG_OPT_ACT_* when user confirms an item, or TCG_OPT_ACT_NONE.
 */
u8   tcg_ngpc_opt_menu_step(TcgNgpcInputCtx *ctx, TcgCoreState *core, u8 hw_pad);
u8   tcg_ngpc_opt_menu_is_open(const TcgNgpcInputCtx *ctx);
u8   tcg_ngpc_opt_menu_cursor(const TcgNgpcInputCtx *ctx);
#endif

#endif /* TCG_NGPC_INPUT_H */
