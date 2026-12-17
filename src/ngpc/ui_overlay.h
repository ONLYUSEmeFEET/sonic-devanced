#ifndef SN_UI_OVERLAY_H
#define SN_UI_OVERLAY_H

#include "../core/sn_types.h"

/*
 * SCR2 UI Overlay renderer for Sonic Devanced (native 160x152).
 * Keeps SCR2 completely blank during gameplay (Option A) and draws crisp
 * Pause and Act Clear panels on SCR2 when active using resident HUD font
 * tiles (NGHZ1_HUD_VRAM_BASE = 480..511).
 */

void ui_overlay_clear(void);
void ui_overlay_draw_pause(sn_u8 cursor, sn_u8 control_swap);
void ui_overlay_draw_act_clear(sn_u16 ring_count, sn_u8 emerald_awarded);

#endif /* SN_UI_OVERLAY_H */
