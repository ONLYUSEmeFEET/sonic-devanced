#ifndef SN_MENU_FLOW_H
#define SN_MENU_FLOW_H

#include "../core/sn_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Portable SonicN-order menu flow state machine (DV-003 and DV-005).
 *
 * Flow:
 *   Title -> Main Menu ([Continue,] Start, Options[, Debug Select])
 *         -> Character Select (Sonic unlocked; Tails, Knuckles, Amy locked)
 *         -> Zone 1 Act 1 (or unlocked act via Continue)
 *
 * Extracted from main.c so host unit tests (tests/harness/test_menu_flow.c)
 * verify every screen transition, locked character rejection, and Options
 * toggle without hardware dependencies.
 */

typedef enum SnMenuScreen {
    SN_MENU_TITLE = 0,
    SN_MENU_MAIN,
    SN_MENU_CHAR_SELECT,
    SN_MENU_OPTIONS,
    SN_MENU_DEBUG_SELECT
} SnMenuScreen;

typedef enum SnCharId {
    SN_CHAR_SONIC = 0,
    SN_CHAR_TAILS,
    SN_CHAR_KNUCKLES,
    SN_CHAR_AMY,
    SN_CHAR_COUNT
} SnCharId;

typedef enum SnMenuAction {
    SN_MENU_ACT_NONE = 0,
    SN_MENU_ACT_START_GAME,
    SN_MENU_ACT_START_ACT,
    SN_MENU_ACT_START_BOSS,
    SN_MENU_ACT_CONTINUE
} SnMenuAction;

typedef enum SnMenuSfx {
    SN_MENU_SFX_NONE = 0,
    SN_MENU_SFX_MOVE,
    SN_MENU_SFX_SELECT,
    SN_MENU_SFX_BACK,
    SN_MENU_SFX_REJECT
} SnMenuSfx;

#define SN_MAIN_ITEM_START    0u
#define SN_MAIN_ITEM_OPTIONS  1u
#define SN_MAIN_ITEM_DEBUG    2u
#define SN_MAIN_ITEM_CONTINUE 3u

#define SN_OPT_ITEM_CONTROLS  0u
#define SN_OPT_ITEM_BGM       1u
#define SN_OPT_ITEM_BACK      2u
#define SN_OPT_ITEM_COUNT     3u

#define SN_DBG_ITEM_ZONE      0u
#define SN_DBG_ITEM_ACT1      1u
#define SN_DBG_ITEM_ACT2      2u
#define SN_DBG_ITEM_BOSS      3u
#define SN_DBG_ITEM_BACK      4u
#define SN_DBG_ITEM_COUNT     5u

#define SN_MENU_LOCKED_FLASH_FRAMES 30u

typedef struct SnMenuFlow {
    sn_u8 screen;
    sn_u8 main_cursor;
    sn_u8 char_cursor;
    sn_u8 opt_cursor;
    sn_u8 debug_cursor;
    sn_u8 debug_zone;
    sn_u8 debug_enabled;
    sn_u8 control_swap;
    sn_u8 bgm_enabled;
    sn_u8 selected_char;
    sn_u8 launch_act;
    sn_u8 continue_act;
    sn_u8 locked_flash_timer;
    sn_u8 redraw;
    sn_u8 save_dirty;
    sn_u8 bgm_dirty;
    sn_u8 sfx_event;
    sn_u8 action;
} SnMenuFlow;

sn_u8 sn_menu_char_is_unlocked(sn_u8 char_id);
sn_u8 sn_menu_zone_act1(sn_u8 zone_id);
void  sn_menu_flow_init(SnMenuFlow *m, sn_u8 control_swap, sn_u8 debug_enabled);
void  sn_menu_flow_set_continue(SnMenuFlow *m, sn_u8 unlocked_act);
void  sn_menu_flow_enter_screen(SnMenuFlow *m, SnMenuScreen screen);
SnMenuAction sn_menu_flow_step(SnMenuFlow *m, sn_u8 pressed);

#ifdef __cplusplus
}
#endif

#endif /* SN_MENU_FLOW_H */
