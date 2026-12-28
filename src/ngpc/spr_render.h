#ifndef SN_SPR_RENDER_H
#define SN_SPR_RENDER_H

#include "../../build/sn_build_config.h"
#include "../core/sn_types.h"
#include "../core/sn_player.h"
#include "../core/sn_entities.h"
#include "../core/sn_act.h"
#include "sn_scenes.h"

/*
 * K2GE hardware sprite renderer for Sonic Devanced (native 160x152):
 *   - Dual-layer 6-color Sonic (VRAM slots 320..350, peak 31 cells, drawn first)
 *   - Dynamic object/badnik/boss/VFX cache (VRAM slots 352..458, 107 tiles)
 *   - Dual-palette Sonic life icon (VRAM slots 459..463, 5 tiles)
 *   - 4-frame animated Gold Rings (VRAM slots 464..479, all 4 frames resident)
 *   - Compact HUD + UI font (VRAM slots 480..511, 32 tiles)
 */

void spr_render_init(void);
void spr_render_hide_all(void);
void spr_render_hide_gameplay(void);
void spr_render_invalidate_obj_cache(void);
void spr_render_set_char(sn_u8 active_char);
void spr_render_set_super(sn_u8 is_super);
sn_u16 spr_render_vram_gen(void);
void spr_render_bump_vram_gen(void);
void spr_render_restore_gameplay_vram(void);
void spr_render_ending_load_sky(sn_u8 active_char, sn_u8 pilot_char);
void spr_render_ending_load_space(void);
void spr_render_ending_frame(const SnEndingState *st);
void spr_render_title_sonic(sn_s16 sx, sn_s16 sy, sn_u8 frame_idx, sn_u8 anim_tick);
void spr_render_title_char(sn_s16 sx, sn_s16 sy, sn_u8 char_id, sn_u8 frame_idx, sn_u8 anim_tick);
#if SN_DEBUG_BUILD
void spr_render_set_perf(sn_u8 enabled, sn_u16 scanlines, sn_u8 vblanks);
void spr_render_set_perf_split(sn_u16 dp, sn_u16 de, sn_u16 ds, sn_u16 dk);
#endif
void spr_render_prepare(const SnPlayerState *p, const SnEntityWorld *world, const SnActDesc *act, sn_u8 anim_tick);
void spr_render_commit(void);
void spr_render_frame(const SnPlayerState *p, const SnEntityWorld *world, const SnActDesc *act, sn_u8 anim_tick);

#endif /* SN_SPR_RENDER_H */
