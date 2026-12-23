#ifndef SN_K2GE_STREAM_H
#define SN_K2GE_STREAM_H

#include "../../build/sn_build_config.h"
#include "../core/sn_types.h"
#include "../core/sn_act.h"

/*
 * Multi-act dynamic K2GE 2bpp FG tile streamer (Option A: solid sky backdrop).
 *
 * Uses K2GE hardware backdrop (HW_PAL_BG[0] = 0x0FC0) for the sky (0 BG tiles)
 * and manages a 383-slot dynamic VRAM cache (tiles 1..383) for lossless 2bpp
 * FG tiles streamed from ROM into HW_SCR1_MAP on scroll.
 */

void k2ge_stream_init(void);
void k2ge_stream_set_act(const SnActDesc *act);
void k2ge_stream_load_parallax(sn_u8 zone_id);
#if SN_DEBUG_BUILD
void k2ge_stream_load_title_splash(void);
#endif
void k2ge_stream_clear_scr1(void);
void k2ge_stream_reset_view(sn_s16 cam_x, sn_s16 cam_y);
void k2ge_stream_reset_moon(sn_s16 view_x, sn_s16 scroll_x, sn_s16 view_y);
void k2ge_stream_update(sn_s16 cam_x, sn_s16 cam_y);
void k2ge_stream_update_moon(sn_s16 view_x, sn_s16 scroll_x, sn_s16 view_y);

#endif /* SN_K2GE_STREAM_H */
