#ifndef SN_UI_OVERLAY_H
#define SN_UI_OVERLAY_H

#include "../../build/sn_build_config.h"
#include "../core/sn_types.h"
#include "sn_menu_flow.h"

/*
 * SCR2 UI Overlay renderer for Sonic Devanced (160x120 LetterBox gameplay).
 * Keeps SCR2 completely blank during gameplay (Option A) and draws
 * SonicN-order menus (DV-003, DV-005), Pause Menu, and Act Clear tally on SCR2.
 * Uses resident HUD font (480..511) plus 22 temporary UI-only glyphs
 * (0-9, ':', '/' in 442..453 and F H I K Q V W X Y Z in 454..463) loaded once
 * per overlay activation while gameplay sprites are hidden.
 */

void ui_overlay_init(void);
void ui_overlay_clear(void);
#if SN_DEBUG_BUILD
void ui_overlay_draw_splash(sn_u8 blink_on);
#endif
void ui_overlay_draw_menu(const SnMenuFlow *menu, sn_u8 emeralds_mask, sn_u8 blink_on);
void ui_overlay_draw_pause(sn_u8 cursor, sn_u8 control_swap, sn_u8 bgm_enabled,
                           sn_u8 perf_hud, sn_u8 act_index, sn_u32 score,
                           sn_u8 emeralds_mask);
void ui_overlay_draw_act_clear(sn_u8 act_index, sn_u16 ring_count, sn_u16 timer_secs,
                               sn_u8 emerald_awarded, sn_u8 moon_unlocked, sn_u32 score,
                               sn_u8 emeralds_mask);
void ui_overlay_draw_game_over(sn_u8 is_time_over, sn_u32 score);

#endif /* SN_UI_OVERLAY_H */
