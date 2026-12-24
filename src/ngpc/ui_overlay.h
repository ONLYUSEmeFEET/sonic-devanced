#ifndef SN_UI_OVERLAY_H
#define SN_UI_OVERLAY_H

#include "../../build/sn_build_config.h"
#include "../core/sn_types.h"
#include "sn_menu_flow.h"
#include "sn_save_v2.h"

/*
 * SCR2 UI Overlay renderer for Sonic Devanced (160x120 LetterBox gameplay).
 * Draws SA1-parity single-player menus (DV-003, DV-005), Stage Intro Title Card,
 * Pause Menu, Time Attack Records, and SA1 Stage Results on SCR2 while pairing
 * with SCR1 SA1 artwork (title art, character portraits, zone title banners).
 */

void ui_overlay_init(void);
void ui_overlay_clear(void);
void ui_overlay_draw_menu(const SnMenuFlow *menu, sn_u8 emeralds_mask,
                          sn_u16 act_emeralds_mask, const SnTimeAttackSave *ta,
                          sn_u8 blink_on);
void ui_overlay_draw_stage_intro(sn_u8 act_index, sn_u8 time_attack_mode);
void ui_overlay_draw_pause(sn_u8 cursor, sn_u8 control_swap, sn_u8 bgm_enabled,
                           sn_u8 perf_hud, sn_u8 act_index, sn_u32 score,
                           sn_u8 emeralds_mask, sn_u8 time_attack_mode);
void ui_overlay_draw_act_clear(sn_u8 act_index, sn_u8 active_char, sn_u16 ring_count, sn_u16 timer_secs,
                               sn_u8 timer_cs, sn_u8 emerald_awarded, sn_u8 moon_unlocked,
                               sn_u32 score, sn_u8 emeralds_mask,
                               sn_u8 time_attack_mode, sn_u8 ta_new_record,
                               sn_u16 ta_best_secs, sn_u8 ta_best_cs);
void ui_overlay_draw_game_over(sn_u8 is_time_over, sn_u32 score);
void ui_overlay_draw_ending_emeralds(sn_u8 active_char, sn_u8 emeralds_mask, sn_u8 blink_on);
void ui_overlay_draw_true_ending_finale(sn_u8 active_char, sn_u8 blink_on);

#endif /* SN_UI_OVERLAY_H */
