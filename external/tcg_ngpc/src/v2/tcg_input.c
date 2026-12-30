/*
 * tcg_input.c - Lifted EU Sonic Advance Tiny Chao Garden key input functions.
 * Verified against build/oracle/sa1eu_tcg.gba (Ghidra EU project sa1eu-tcg).
 * Global state in EU IWRAM: gInput @ 0x03003830 (11 bytes).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#include "tcg_input.h"

/*
 * @va 0x02000B84
 * @status AB_PASS
 * EU InitKeyInput: clears held/new/repeat, sets prevRaw=0xFFFF,
 * repInitialDelay=15, repTimer=15, repInterval=7.
 */
void tcg_v2_init_key_input(TcgInputState *in) {
    in->repeat = 0u;
    in->new_pressed = 0u;
    in->held = 0u;
    in->prev_raw = 0xFFFFu;
    in->rep_initial_delay = 15u;
    in->rep_timer = 15u;
    in->rep_interval = 7u;
}

/*
 * @va 0x02000BA8
 * @status AB_PASS
 * EU ReadKeyInput: sole reader of REG_KEYINPUT (0x04000130).
 * Updates prev_raw, held, new_pressed, repeat, and rep_timer.
 * Returns 1 if soft-reset combo triggered (caller invokes audio stop + reset),
 * or 0 during normal frame input processing.
 *
 * Soft-reset combo:
 *   - Retail GBA mode (ngpc_mode == 0): A+B+SELECT+START (0x000F)
 *   - Standalone NGPC mode (ngpc_mode != 0): A+B+OPTION (0x000B, Q10/Q15)
 */
u8 tcg_v2_read_key_input(
    TcgInputState *in,
    u16 raw_keyinput,
    u8 state_flags,
    u8 ngpc_mode
) {
    u16 prev_held;
    u16 prev_raw;
    u16 cur_raw;
    u16 cur_held;
    u16 reset_mask;
    u8 next_rep;

    prev_held = in->held;
    prev_raw = in->prev_raw;

    cur_raw = (u16)(raw_keyinput | 0xFC00u);
    in->prev_raw = cur_raw;
    cur_held = (u16)((~cur_raw) & 0xFFFFu);
    in->held = cur_held;

    reset_mask = (ngpc_mode != 0u) ? TCG_BTN_SOFT_RESET_NGPC : TCG_BTN_SOFT_RESET_GBA;
    if ((state_flags & TCG_MAIN_FLAG_NO_RESET) == 0u &&
        (cur_held & reset_mask) == reset_mask) {
        return 1u;
    }

    in->new_pressed = (u16)(prev_raw & cur_held);

    if (cur_held == 0u) {
        in->repeat = 0u;
    } else if (cur_held > prev_held) {
        in->repeat = (u16)(prev_held ^ cur_held);
        in->rep_timer = in->rep_initial_delay;
    } else {
        next_rep = (u8)((in->rep_timer - 1u) & 0xFFu);
        in->rep_timer = next_rep;
        if (next_rep == 0u) {
            in->repeat = cur_held;
            in->rep_timer = in->rep_interval;
        } else {
            in->repeat = 0u;
        }
    }

    return 0u;
}
