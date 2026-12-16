#ifndef SN_SPR_RENDER_H
#define SN_SPR_RENDER_H

#include "../core/sn_types.h"

/*
 * K2GE hardware sprite renderer for Sonic Devanced:
 *   - Dual-layer 6-color Sonic (VRAM slots 448..479, peak 29 cells)
 *   - 4-frame animated Gold Rings (VRAM slots 480..483, up to 7 visible rings = 28 sprites)
 *   - Crisp 8x8 HUD ring counter (VRAM slots 484..495, 4 sprites)
 */

void spr_render_init(void);
void spr_render_frame(sn_s16 cam_x, sn_s16 cam_y, sn_u8 win_y, sn_u8 win_h,
                      sn_s16 sonic_wx, sn_s16 sonic_wy, sn_u8 sonic_frame, sn_u8 facing_left,
                      const sn_u8 *ring_collected_bits, sn_u16 ring_count, sn_u8 anim_tick);

#endif /* SN_SPR_RENDER_H */
