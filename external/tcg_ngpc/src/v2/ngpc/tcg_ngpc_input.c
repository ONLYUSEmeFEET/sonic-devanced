/*
 * tcg_ngpc_input.c - NGPC joypad mapping to EU GBA REG_KEYINPUT and
 * OPTION menu extension (TCG_NGPC_MENU_EXT, Q10/Q15).
 *
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 */
#include "tcg_ngpc_input.h"
#include "../tcg_main.h"
#include "../tcg_save_v2.h"

void tcg_ngpc_input_init(TcgNgpcInputCtx *ctx) {
    if (ctx == 0) {
        return;
    }
    ctx->override_active = 0u;
    ctx->prev_pad = 0u;
    ctx->opt_open = 0u;
    ctx->opt_cursor = 0u;
    ctx->override_buttons = 0u;
    ctx->injected_mask = 0u;
}

u16 tcg_ngpc_pad_to_gba_keyinput(u8 ngpc_pad, u16 injected_active_high) {
    u16 active_high = (u16)(injected_active_high & 0x03FFu);

    /* Physical GBA button positions as oracle (docs/divergences.md Section 5):
     * NGPC Right button (B) -> GBA Right button (A = Select/Confirm)
     * NGPC Left  button (A) -> GBA Left  button (B = Cancel/Back/Stats) */
    if ((ngpc_pad & TCG_NGPC_PAD_B) != 0u) {
        active_high = (u16)(active_high | TCG_BTN_A);
    }
    if ((ngpc_pad & TCG_NGPC_PAD_A) != 0u) {
        active_high = (u16)(active_high | TCG_BTN_B);
    }
    if ((ngpc_pad & TCG_NGPC_PAD_OPTION) != 0u) {
        active_high = (u16)(active_high | TCG_BTN_START);
    }
    if ((ngpc_pad & TCG_NGPC_PAD_RIGHT) != 0u) {
        active_high = (u16)(active_high | TCG_BTN_RIGHT);
    }
    if ((ngpc_pad & TCG_NGPC_PAD_LEFT) != 0u) {
        active_high = (u16)(active_high | TCG_BTN_LEFT);
    }
    if ((ngpc_pad & TCG_NGPC_PAD_UP) != 0u) {
        active_high = (u16)(active_high | TCG_BTN_UP);
    }
    if ((ngpc_pad & TCG_NGPC_PAD_DOWN) != 0u) {
        active_high = (u16)(active_high | TCG_BTN_DOWN);
    }

    /* GBA REG_KEYINPUT is active-low (0 = pressed, 1 = released, bits 10..15 = 0) */
    return (u16)((~active_high) & 0x03FFu);
}

u16 tcg_ngpc_input_read_keyinput(TcgNgpcInputCtx *ctx, u8 hw_pad) {
    u16 inj = 0u;

    if (ctx != 0) {
        inj = ctx->injected_mask;
        ctx->injected_mask = 0u;
        if (ctx->override_active != 0u) {
            u16 merged = (u16)((ctx->override_buttons | inj) & 0x03FFu);
            return (u16)((~merged) & 0x03FFu);
        }

        /* Suppress game input while NGPC OPTION menu overlay owns focus */
        if (ctx->opt_open != 0u) {
            u8 reset_combo = (u8)(TCG_NGPC_PAD_A | TCG_NGPC_PAD_B | TCG_NGPC_PAD_OPTION);
            if ((hw_pad & reset_combo) == reset_combo) {
                return tcg_ngpc_pad_to_gba_keyinput(hw_pad, 0u);
            }
            return (u16)((~inj) & 0x03FFu);
        }
    }

    return tcg_ngpc_pad_to_gba_keyinput(hw_pad, inj);
}

void tcg_ngpc_input_set_override(TcgNgpcInputCtx *ctx, u16 active_high_btns) {
    if (ctx == 0) {
        return;
    }
    ctx->override_active = 1u;
    ctx->override_buttons = (u16)(active_high_btns & 0x03FFu);
}

void tcg_ngpc_input_clear_override(TcgNgpcInputCtx *ctx) {
    if (ctx == 0) {
        return;
    }
    ctx->override_active = 0u;
    ctx->override_buttons = 0u;
}

#ifdef TCG_NGPC_MENU_EXT
u8 tcg_ngpc_opt_menu_step(TcgNgpcInputCtx *ctx, TcgCoreState *core, u8 hw_pad) {
    u8 newly;
    u8 reset_combo;
    u8 cur;

    if (ctx == 0 || core == 0) {
        return TCG_OPT_ACT_NONE;
    }

    newly = (u8)(hw_pad & (u8)(~ctx->prev_pad));
    ctx->prev_pad = hw_pad;

    /* Allow A+B+OPTION soft reset to pass through uninterrupted */
    reset_combo = (u8)(TCG_NGPC_PAD_A | TCG_NGPC_PAD_B | TCG_NGPC_PAD_OPTION);
    if ((hw_pad & reset_combo) == reset_combo) {
        ctx->opt_open = 0u;
        return TCG_OPT_ACT_NONE;
    }

    /* Do not intercept OPTION while fading or inside minigames */
    if ((core->main.state_flags & TCG_MAIN_FLAG_FADING) != 0u ||
        core->garden.mg_match_phase != 0u ||
        core->garden.mg_rps_phase != 0u) {
        ctx->opt_open = 0u;
        return TCG_OPT_ACT_NONE;
    }

    if (ctx->opt_open == 0u) {
        if ((newly & TCG_NGPC_PAD_OPTION) != 0u) {
            ctx->opt_open = 1u;
            ctx->opt_cursor = 0u;
            m4aSongNumStart(TCG_SE_11);
        }
        return TCG_OPT_ACT_NONE;
    }

    /* Menu open: navigate CONTINUE(0) / SHOP(1) / RENAME(2) / SAVE & EXIT(3) */
    if ((newly & TCG_NGPC_PAD_UP) != 0u) {
        cur = ctx->opt_cursor;
        if (cur == 0u) {
            cur = (u8)(TCG_OPT_MENU_ITEMS - 1u);
        } else {
            cur = (u8)(cur - 1u);
        }
        ctx->opt_cursor = cur;
        m4aSongNumStart(TCG_SE_11);
        return TCG_OPT_ACT_NONE;
    }
    if ((newly & TCG_NGPC_PAD_DOWN) != 0u) {
        cur = (u8)(ctx->opt_cursor + 1u);
        if (cur >= TCG_OPT_MENU_ITEMS) {
            cur = 0u;
        }
        ctx->opt_cursor = cur;
        m4aSongNumStart(TCG_SE_11);
        return TCG_OPT_ACT_NONE;
    }
    if ((newly & (TCG_NGPC_PAD_A | TCG_NGPC_PAD_OPTION)) != 0u) {
        ctx->opt_open = 0u;
        m4aSongNumStart(TCG_SE_12);
        return TCG_OPT_ACT_CONTINUE;
    }
    if ((newly & TCG_NGPC_PAD_B) != 0u) {
        cur = ctx->opt_cursor;
        ctx->opt_open = 0u;
        if (cur == 0u) {
            m4aSongNumStart(TCG_SE_12);
            return TCG_OPT_ACT_CONTINUE;
        }
        if (cur == 1u) {
            /* Trigger retail L shop-panel toggle on the next core tick (Q10/Q15) */
            ctx->injected_mask = (u16)(ctx->injected_mask | TCG_BTN_L);
            m4aSongNumStart(TCG_SE_12);
            return TCG_OPT_ACT_SHOP;
        }
        if (cur == 2u) {
            m4aSongNumStart(TCG_SE_12);
            if (core->hooks.on_rename_enter != 0) {
                core->hooks.on_rename_enter(core);
            }
            return TCG_OPT_ACT_RENAME;
        }
        if (cur == 3u) {
            m4aSongNumStart(TCG_SE_12);
            tcg_v2_save_game_state(core);
            core->main.next_cb = 0;
            core->main.next_cb_va = 0ul;
            tcg_v2_start_fade_out_black(core);
            return TCG_OPT_ACT_SAVEEXIT;
        }
    }

    return TCG_OPT_ACT_NONE;
}

u8 tcg_ngpc_opt_menu_is_open(const TcgNgpcInputCtx *ctx) {
    return (ctx != 0) ? ctx->opt_open : 0u;
}

u8 tcg_ngpc_opt_menu_cursor(const TcgNgpcInputCtx *ctx) {
    return (ctx != 0) ? ctx->opt_cursor : 0u;
}
#endif
