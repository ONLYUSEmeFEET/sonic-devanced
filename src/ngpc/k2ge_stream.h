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
void k2ge_stream_load_title_splash(void);
void k2ge_stream_load_sa1_char_select(sn_u8 char_cursor);
void k2ge_stream_load_stage_intro_banner(sn_u8 act_index);
void k2ge_stream_load_ending_sky(void);
void k2ge_stream_load_ending_space(void);
void k2ge_stream_load_ending_few_days(void);
void k2ge_stream_load_ending_art(sn_u8 art_id);
void k2ge_stream_ending_art_b_reveal_color(void);
void k2ge_stream_clear_scr1_rows(sn_u8 y0, sn_u8 count);
void k2ge_stream_clear_scr1(void);
void k2ge_stream_reset_view(sn_s16 cam_x, sn_s16 cam_y);
void k2ge_stream_sync_parallax_ofs(sn_s16 cam_x, sn_s16 cam_y);
void k2ge_stream_tick_parallax(sn_u16 stage_tick);
void k2ge_stream_reset_moon(sn_s16 view_x, sn_s16 scroll_x, sn_s16 view_y);
void k2ge_stream_init_moon_boss(void);
sn_u8 k2ge_stream_needs_reset(sn_s16 cam_x, sn_s16 cam_y);
/* Incremental scroll update; returns 1 if display window was blanked for a >48 px full rebuild */
sn_u8 k2ge_stream_update(sn_s16 cam_x, sn_s16 cam_y);
void k2ge_stream_sync_z7_fall_blocks(sn_s16 cam_x, sn_s16 cam_y,
                                     sn_u16 omit_lo, sn_u16 omit_hi);
void k2ge_stream_sync_boss3_pipes(sn_s16 cam_x, sn_s16 cam_y, sn_u8 pipe_ext);
void k2ge_stream_update_moon(sn_s16 view_x, sn_s16 scroll_x, sn_s16 view_y);
void k2ge_stream_update_moon_boss(sn_s16 boss_scr_x, sn_s16 boss_scr_y,
                                  sn_s16 scroll_x, sn_s16 view_y,
                                  sn_u8 hurt_flash, sn_u8 boss_visible);
void k2ge_stream_boss_scr2_load(sn_u8 boss_id);
void k2ge_stream_boss_scr2_update(sn_s16 sx, sn_s16 sy, sn_u8 frame,
                                  sn_u8 hflip, sn_u8 vflip, sn_u8 visible);
void k2ge_stream_boss_scr2_unload(void);
sn_u8 k2ge_stream_boss_scr2_active_id(void);
extern sn_u8 g_k2ge_boss_scr2_id;

#endif /* SN_K2GE_STREAM_H */
