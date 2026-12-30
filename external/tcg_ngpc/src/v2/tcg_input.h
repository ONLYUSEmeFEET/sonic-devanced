/*
 * tcg_input.h - Lifted EU Sonic Advance Tiny Chao Garden key input functions.
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_INPUT_H
#define TCG_V2_INPUT_H

#include "tcg_core.h"

/* @va 0x02000B84 @status AB_PASS */
void tcg_v2_init_key_input(TcgInputState *in);

/* @va 0x02000BA8 @status AB_PASS */
u8 tcg_v2_read_key_input(
    TcgInputState *in,
    u16 raw_keyinput,
    u8 state_flags,
    u8 ngpc_mode
);

#endif /* TCG_V2_INPUT_H */
