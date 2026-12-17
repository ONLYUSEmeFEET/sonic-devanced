#ifndef SN_SPR_RENDER_H
#define SN_SPR_RENDER_H

#include "../core/sn_types.h"
#include "../core/sn_player.h"
#include "../core/sn_entities.h"

/*
 * K2GE hardware sprite renderer for Sonic Devanced (native 160x152):
 *   - Dual-layer 6-color Sonic (VRAM slots 384..415, peak 29 cells)
 *   - Dynamic object/badnik/VFX cache (VRAM slots 416..463, 48 tiles)
 *   - 4-frame animated Gold Rings (VRAM slots 464..479, all 4 frames resident)
 *   - Compact 10-sprite HUD + Pause font (VRAM slots 480..511, 32 tiles):
 *       Top-left: Rings (4), Top-right: Timer M:SS (4), Bottom-left: Lives (2)
 */

void spr_render_init(void);
void spr_render_hide_gameplay(void);
void spr_render_frame(const SnPlayerState *p, const SnEntityWorld *world, sn_u8 anim_tick);

#endif /* SN_SPR_RENDER_H */
