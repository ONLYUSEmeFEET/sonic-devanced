#include <stdio.h>
#include "sn_types.h"
#include "sn_act.h"
#include "sn_player.h"
#include "sn_menu_flow.h"

static int g_pass = 0;
static int g_fail = 0;

static void check(int cond, const char *name) {
    if (cond) {
        g_pass++;
        printf("  [PASS] %s\n", name);
    } else {
        g_fail++;
        printf("  [FAIL] %s\n", name);
    }
}

int main(void) {
    SnMenuFlow m;
    SnMenuAction act;
    int i;

    printf("=== DV-003 & DV-005 Menu Flow Tests ===\n");

    /* 1. Release mode: Title -> Main Menu (Start, Options only) */
    sn_menu_flow_init(&m, 0u, 0u);
    check(m.screen == (sn_u8)SN_MENU_TITLE && m.control_swap == 0u && m.bgm_enabled == 1u,
          "init starts on SN_MENU_TITLE with default options");

    act = sn_menu_flow_step(&m, SN_IN_OPTION);
    check(act == SN_MENU_ACT_NONE && m.screen == (sn_u8)SN_MENU_MAIN &&
          m.main_cursor == SN_MAIN_ITEM_START && m.sfx_event == (sn_u8)SN_MENU_SFX_SELECT,
          "Title -> Main Menu on OPTION");

    /* Verify release Main Menu wraps strictly between START (0) and OPTIONS (1) */
    sn_menu_flow_step(&m, SN_IN_DOWN);
    check(m.main_cursor == SN_MAIN_ITEM_OPTIONS, "Main Menu DOWN -> OPTIONS");
    sn_menu_flow_step(&m, SN_IN_DOWN);
    check(m.main_cursor == SN_MAIN_ITEM_START, "Release Main Menu wraps OPTIONS -> START (no debug item)");
    sn_menu_flow_step(&m, SN_IN_UP);
    check(m.main_cursor == SN_MAIN_ITEM_OPTIONS, "Release Main Menu UP wraps START -> OPTIONS");

    /* Release mode cannot force-enter debug select screen */
    sn_menu_flow_enter_screen(&m, SN_MENU_DEBUG_SELECT);
    check(m.screen == (sn_u8)SN_MENU_MAIN, "Release mode blocks direct entry into DEBUG_SELECT");

    /* Back from Main Menu returns to Title */
    sn_menu_flow_step(&m, SN_IN_A);
    check(m.screen == (sn_u8)SN_MENU_TITLE && m.sfx_event == (sn_u8)SN_MENU_SFX_BACK,
          "Main Menu A -> Title");

    /* 2. Options flow: control_swap toggle, BGM toggle, Back */
    sn_menu_flow_step(&m, SN_IN_B);          /* Title -> Main */
    sn_menu_flow_step(&m, SN_IN_DOWN);       /* -> OPTIONS */
    sn_menu_flow_step(&m, SN_IN_B);          /* -> SN_MENU_OPTIONS */
    check(m.screen == (sn_u8)SN_MENU_OPTIONS && m.opt_cursor == SN_OPT_ITEM_CONTROLS,
          "Main Menu OPTIONS -> SN_MENU_OPTIONS");

    sn_menu_flow_step(&m, SN_IN_B);          /* Toggle control_swap 0 -> 1 */
    check(m.control_swap == 1u && m.save_dirty == 1u && m.redraw == 1u,
          "Options CONTROLS toggle sets control_swap=1 and save_dirty=1");

    sn_menu_flow_step(&m, SN_IN_LEFT);       /* Toggle control_swap 1 -> 0 via LEFT */
    check(m.control_swap == 0u && m.save_dirty == 1u,
          "Options CONTROLS LEFT toggles control_swap back to 0");

    sn_menu_flow_step(&m, SN_IN_DOWN);       /* -> BGM */
    check(m.opt_cursor == SN_OPT_ITEM_BGM, "Options DOWN -> BGM");
    sn_menu_flow_step(&m, SN_IN_RIGHT);      /* Toggle BGM 1 -> 0 */
    check(m.bgm_enabled == 0u && m.bgm_dirty == 1u, "Options BGM toggle sets bgm_enabled=0 and bgm_dirty=1");
    sn_menu_flow_step(&m, SN_IN_B);          /* Toggle BGM 0 -> 1 */
    check(m.bgm_enabled == 1u && m.bgm_dirty == 1u, "Options BGM confirm restores bgm_enabled=1");

    sn_menu_flow_step(&m, SN_IN_DOWN);       /* -> BACK */
    check(m.opt_cursor == SN_OPT_ITEM_BACK, "Options DOWN -> BACK");
    sn_menu_flow_step(&m, SN_IN_B);          /* Confirm BACK -> Main Menu */
    check(m.screen == (sn_u8)SN_MENU_MAIN && m.sfx_event == (sn_u8)SN_MENU_SFX_BACK,
          "Options BACK -> Main Menu");

    /* 3. Character Select (DV-005): Sonic unlocked; Tails/Knuckles/Amy locked & rejected */
    check(sn_menu_char_is_unlocked((sn_u8)SN_CHAR_SONIC) == 1u, "Sonic is unlocked");
    check(sn_menu_char_is_unlocked((sn_u8)SN_CHAR_TAILS) == 0u, "Tails is locked (DV-005)");
    check(sn_menu_char_is_unlocked((sn_u8)SN_CHAR_KNUCKLES) == 0u, "Knuckles is locked (DV-005)");
    check(sn_menu_char_is_unlocked((sn_u8)SN_CHAR_AMY) == 0u, "Amy is locked (DV-005)");

    sn_menu_flow_step(&m, SN_IN_UP);         /* OPTIONS -> START */
    sn_menu_flow_step(&m, SN_IN_B);          /* START -> CHAR_SELECT */
    check(m.screen == (sn_u8)SN_MENU_CHAR_SELECT && m.char_cursor == (sn_u8)SN_CHAR_SONIC,
          "Main Menu START -> Character Select defaulting to Sonic");

    /* Try Tails (locked) */
    sn_menu_flow_step(&m, SN_IN_DOWN);
    check(m.char_cursor == (sn_u8)SN_CHAR_TAILS, "Char Select DOWN -> Tails");
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_NONE && m.screen == (sn_u8)SN_MENU_CHAR_SELECT &&
          m.sfx_event == (sn_u8)SN_MENU_SFX_REJECT && m.locked_flash_timer == SN_MENU_LOCKED_FLASH_FRAMES,
          "Selecting locked Tails is rejected and triggers flash timer");

    /* Flash timer counts down and triggers redraw on expiry */
    for (i = 0; i < (int)SN_MENU_LOCKED_FLASH_FRAMES - 1; ++i) {
        sn_menu_flow_step(&m, 0u);
    }
    sn_menu_flow_step(&m, 0u);
    check(m.locked_flash_timer == 0u && m.redraw == 1u,
          "Locked flash timer expires cleanly and requests redraw");

    /* Try Knuckles (locked) */
    sn_menu_flow_step(&m, SN_IN_DOWN);
    check(m.char_cursor == (sn_u8)SN_CHAR_KNUCKLES, "Char Select DOWN -> Knuckles");
    act = sn_menu_flow_step(&m, SN_IN_OPTION);
    check(act == SN_MENU_ACT_NONE && m.screen == (sn_u8)SN_MENU_CHAR_SELECT &&
          m.sfx_event == (sn_u8)SN_MENU_SFX_REJECT,
          "Selecting locked Knuckles is rejected");

    /* Try Amy (locked) */
    sn_menu_flow_step(&m, SN_IN_DOWN);
    check(m.char_cursor == (sn_u8)SN_CHAR_AMY, "Char Select DOWN -> Amy");
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_NONE && m.screen == (sn_u8)SN_MENU_CHAR_SELECT &&
          m.sfx_event == (sn_u8)SN_MENU_SFX_REJECT,
          "Selecting locked Amy is rejected");

    /* Back from Char Select -> Main Menu, then re-enter and select Sonic -> Zone 1 Act 1 */
    sn_menu_flow_step(&m, SN_IN_A);
    check(m.screen == (sn_u8)SN_MENU_MAIN, "Char Select A -> Main Menu");
    sn_menu_flow_step(&m, SN_IN_B);
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_START_GAME && m.selected_char == (sn_u8)SN_CHAR_SONIC &&
          m.launch_act == SN_ACT_NGHZ_1,
          "Selecting Sonic launches Zone 1 Act 1");

    /* 4. Debug mode: Main Menu exposes DEBUG SELECT with Zone/Act/Boss launchers */
    sn_menu_flow_init(&m, 1u, 1u);
    sn_menu_flow_step(&m, SN_IN_B);          /* Title -> Main */
    sn_menu_flow_step(&m, SN_IN_UP);         /* Wrap START -> DEBUG (2) */
    check(m.main_cursor == SN_MAIN_ITEM_DEBUG, "Debug Main Menu exposes DEBUG SELECT item");
    sn_menu_flow_step(&m, SN_IN_B);          /* -> DEBUG_SELECT */
    check(m.screen == (sn_u8)SN_MENU_DEBUG_SELECT && m.debug_cursor == SN_DBG_ITEM_ACT1,
          "Debug Main Menu enters SN_MENU_DEBUG_SELECT");

    sn_menu_flow_step(&m, SN_IN_RIGHT);      /* Zone 0 -> Zone 1 (SBZ) */
    check(m.debug_zone == SN_ZONE_SBZ, "Debug Select RIGHT cycles zone to SBZ");
    act = sn_menu_flow_step(&m, SN_IN_B);    /* PLAY ACT 1 -> SBZ Act 1 */
    check(act == SN_MENU_ACT_START_ACT && m.launch_act == SN_ACT_SBZ_1,
          "Debug Select ACT 1 launches SBZ Act 1");

    sn_menu_flow_step(&m, SN_IN_DOWN);       /* -> ACT 2 */
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_START_ACT && m.launch_act == SN_ACT_SBZ_2,
          "Debug Select ACT 2 launches SBZ Act 2");

    sn_menu_flow_step(&m, SN_IN_DOWN);       /* -> BOSS */
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_START_BOSS && m.debug_zone == SN_ZONE_SBZ,
          "Debug Select BOSS triggers Boss Z2 launch");

    printf("Result: %d/%d passed\n", g_pass, g_pass + g_fail);
    return (g_fail == 0) ? 0 : 1;
}
