#ifndef SN_UI_OVERLAY_H
#define SN_UI_OVERLAY_H

#include "../core/sn_types.h"

/*
 * SCR2 UI Overlay renderer for Sonic Devanced (native 160x152).
 * Keeps SCR2 completely blank during gameplay (Option A) and draws crisp
 * Title Screen, Pause Menu, and Act Clear tally boxes on SCR2.
 * Uses resident HUD font (480..511) plus 21 temporary UI-only glyphs
 * (0-9, ':' in 442..452 and F H I K Q V W X Y Z in 454..463) loaded once
 * per overlay activation while gameplay sprites are hidden.
 */

void ui_overlay_init(void);
void ui_overlay_clear(void);
void ui_overlay_draw_splash(sn_u8 blink_on);
void ui_overlay_draw_title(sn_u8 cursor, sn_u8 zone_id, sn_u8 control_swap, sn_u8 emeralds_mask);
void ui_overlay_draw_tcg(sn_u8 cursor, sn_u32 ring_bank, sn_u8 chao_flags, sn_u8 happy, sn_u8 belly, sn_u8 stat_lvl, sn_u8 msg_id);
void ui_overlay_draw_pause(sn_u8 cursor, sn_u8 control_swap, sn_u8 perf_hud, sn_u8 act_index);
void ui_overlay_draw_act_clear(sn_u8 act_index, sn_u16 ring_count, sn_u16 timer_secs, sn_u8 emerald_awarded, sn_u32 score);
void ui_overlay_draw_game_over(sn_u8 is_time_over, sn_u32 score);

#endif /* SN_UI_OVERLAY_H */
