#ifndef SN_K2GE_STREAM_H
#define SN_K2GE_STREAM_H

#include "../core/sn_types.h"

/*
 * Dynamic K2GE 2bpp FG tile streamer for Neo Green Hill Zone Act 1 (Option A).
 *
 * Uses K2GE hardware backdrop (HW_PAL_BG[0] = 0x0FC0) for the sky (0 BG tiles)
 * and manages a 447-slot dynamic VRAM cache (tiles 1..447) for lossless 2bpp
 * FG tiles streamed from ROM into HW_SCR1_MAP on scroll.
 */

void k2ge_stream_init(void);
void k2ge_stream_reset_view(sn_s16 cam_x, sn_s16 cam_y, sn_u8 win_y, sn_u8 win_h);
void k2ge_stream_update(sn_s16 cam_x, sn_s16 cam_y, sn_u8 win_y, sn_u8 win_h);

#endif /* SN_K2GE_STREAM_H */
