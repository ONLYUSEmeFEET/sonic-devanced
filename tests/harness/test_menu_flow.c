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

    printf("=== DV-003 & DV-005 SA1 Menu Flow & Time Attack Tests ===\n");

    /* 1. Release mode: Title -> Main Menu (GAME START, TIME ATTACK, TCG, OPTION) */
    sn_menu_flow_init(&m, 0u, 0u);
    check(m.screen == (sn_u8)SN_MENU_TITLE && m.control_swap == 0u && m.bgm_enabled == 1u,
          "init starts on SN_MENU_TITLE with default options");

    act = sn_menu_flow_step(&m, SN_IN_OPTION);
    check(act == SN_MENU_ACT_NONE && m.screen == (sn_u8)SN_MENU_MAIN &&
          m.main_cursor == SN_MAIN_ITEM_GAME_START && m.sfx_event == (sn_u8)SN_MENU_SFX_SELECT,
          "Title -> Main Menu on OPTION");

    sn_menu_flow_step(&m, SN_IN_DOWN);
    check(m.main_cursor == SN_MAIN_ITEM_TIME_ATTACK, "Main Menu DOWN -> TIME ATTACK");
    sn_menu_flow_step(&m, SN_IN_DOWN);
    check(m.main_cursor == SN_MAIN_ITEM_TCG, "Main Menu DOWN -> TINY CHAO GARDEN");
    sn_menu_flow_step(&m, SN_IN_DOWN);
    check(m.main_cursor == SN_MAIN_ITEM_OPTION, "Main Menu DOWN -> OPTION");
    sn_menu_flow_step(&m, SN_IN_DOWN);
    check(m.main_cursor == SN_MAIN_ITEM_GAME_START, "Release Main Menu wraps OPTION -> GAME START (no debug)");
    sn_menu_flow_step(&m, SN_IN_UP);
    check(m.main_cursor == SN_MAIN_ITEM_OPTION, "Release Main Menu UP wraps GAME START -> OPTION");

    /* Release mode blocks direct entry into DEBUG_SELECT */
    sn_menu_flow_enter_screen(&m, SN_MENU_DEBUG_SELECT);
    check(m.screen == (sn_u8)SN_MENU_MAIN, "Release mode blocks direct entry into DEBUG_SELECT");

    /* 2. CHAO GARDEN Main Menu entry (Phase 3.3 live bridge action + fallback screen) */
    sn_menu_flow_step(&m, SN_IN_UP); /* OPTION -> TCG */
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_ENTER_TCG && m.screen == (sn_u8)SN_MENU_TCG_RESERVED,
          "Main Menu CHAO GARDEN emits SN_MENU_ACT_ENTER_TCG");
    sn_menu_flow_step(&m, SN_IN_A);
    check(m.screen == (sn_u8)SN_MENU_MAIN, "TCG Reserved A returns to Main Menu");

    /* 3. OPTION submenu: SOUND TEST, DIFFICULTY, TIME LIMIT, CONTROLS, BGM, DELETE DATA, BACK */
    sn_menu_flow_step(&m, SN_IN_DOWN); /* TCG -> OPTION */
    sn_menu_flow_step(&m, SN_IN_B);
    check(m.screen == (sn_u8)SN_MENU_OPTIONS && m.opt_cursor == SN_OPT_ITEM_SOUND_TEST,
          "Main Menu OPTION -> SN_MENU_OPTIONS defaulting to SOUND TEST");

    /* Sound Test BGM/SFX audition */
    sn_menu_flow_step(&m, SN_IN_B);
    check(m.screen == (sn_u8)SN_MENU_SOUND_TEST && m.st_bgm_id == 1u && m.st_sfx_id == 1u,
          "SOUND TEST opens at BGM 1 / SFX 1");
    sn_menu_flow_step(&m, SN_IN_RIGHT);
    check(m.st_bgm_id == 2u, "SOUND TEST RIGHT increments BGM ID");
    sn_menu_flow_step(&m, SN_IN_LEFT);
    sn_menu_flow_step(&m, SN_IN_LEFT);
    check(m.st_bgm_id == SN_ST_BGM_MAX && SN_ST_BGM_MAX == 31u,
          "SOUND TEST BGM LEFT wraps 1 -> 31 (exposing SA1 ending BGM tracks 29..31)");
    sn_menu_flow_step(&m, SN_IN_RIGHT);
    sn_menu_flow_step(&m, SN_IN_RIGHT);
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_PLAY_BGM && m.st_bgm_id == 2u, "SOUND TEST B plays BGM");
    sn_menu_flow_step(&m, SN_IN_DOWN);
    sn_menu_flow_step(&m, SN_IN_LEFT);
    check(m.st_sfx_id == SN_ST_SFX_MAX, "SOUND TEST SFX LEFT wraps 1 -> 18");
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_PLAY_SFX && m.st_sfx_id == SN_ST_SFX_MAX, "SOUND TEST B plays SFX");
    sn_menu_flow_step(&m, SN_IN_A);
    check(m.screen == (sn_u8)SN_MENU_OPTIONS && m.bgm_dirty == 1u, "SOUND TEST A returns to OPTION and restores BGM");

    /* DIFFICULTY, TIME LIMIT, CONTROLS, BGM toggles */
    sn_menu_flow_step(&m, SN_IN_DOWN);
    sn_menu_flow_step(&m, SN_IN_RIGHT);
    check(m.difficulty_easy == 1u && m.save_dirty == 1u, "OPTION DIFFICULTY toggles EASY and marks save_dirty");
    sn_menu_flow_step(&m, SN_IN_DOWN);
    sn_menu_flow_step(&m, SN_IN_B);
    check(m.time_limit_off == 1u && m.save_dirty == 1u, "OPTION TIME LIMIT toggles OFF and marks save_dirty");
    sn_menu_flow_step(&m, SN_IN_DOWN);
    sn_menu_flow_step(&m, SN_IN_B);
    check(m.control_swap == 1u && m.save_dirty == 1u, "OPTION CONTROLS toggles A-JMP and marks save_dirty");
    sn_menu_flow_step(&m, SN_IN_DOWN);
    sn_menu_flow_step(&m, SN_IN_LEFT);
    check(m.bgm_enabled == 0u && m.bgm_dirty == 1u && m.save_dirty == 1u, "OPTION BGM toggles OFF and marks bgm+save dirty");

    /* DELETE DATA two-step confirmation (defaults to NO; YES emits SN_MENU_ACT_DELETE_DATA) */
    sn_menu_flow_step(&m, SN_IN_DOWN);
    sn_menu_flow_step(&m, SN_IN_B);
    check(m.screen == (sn_u8)SN_MENU_DELETE_CONFIRM && m.del_cursor == 0u,
          "DELETE DATA enters two-step confirmation defaulting to NO");
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_NONE && m.screen == (sn_u8)SN_MENU_OPTIONS, "Confirming NO cancels DELETE DATA");
    sn_menu_flow_step(&m, SN_IN_B);
    sn_menu_flow_step(&m, SN_IN_DOWN);
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_DELETE_DATA && m.screen == (sn_u8)SN_MENU_OPTIONS,
          "Confirming YES emits SN_MENU_ACT_DELETE_DATA");
    sn_menu_flow_step(&m, SN_IN_A);
    check(m.screen == (sn_u8)SN_MENU_MAIN, "OPTION A returns to Main Menu");

    /* 4. GAME START -> Character Select (DV-005) -> Course Select (with Moon Zone gate) */
    check(sn_menu_char_is_unlocked((sn_u8)SN_CHAR_SONIC) == 1u, "Sonic is unlocked");
    check(sn_menu_char_is_unlocked((sn_u8)SN_CHAR_TAILS) == 1u, "Tails is unlocked (DV-005)");
    check(sn_menu_char_is_unlocked((sn_u8)SN_CHAR_KNUCKLES) == 1u, "Knuckles is unlocked (DV-005)");
    check(sn_menu_char_is_unlocked((sn_u8)SN_CHAR_AMY) == 1u, "Amy is unlocked (DV-005)");

    sn_menu_flow_sync_save(&m, SN_ACT_Z7_1, 1u, 0u, 0u, 0u, 1u);
    sn_menu_flow_enter_screen(&m, SN_MENU_MAIN);
    m.main_cursor = SN_MAIN_ITEM_GAME_START;
    sn_menu_flow_step(&m, SN_IN_B);
    check(m.screen == (sn_u8)SN_MENU_CHAR_SELECT && m.char_cursor == (sn_u8)SN_CHAR_SONIC,
          "GAME START -> Character Select defaulting to Sonic");

    /* Select Tails -> Course Select (Moon Zone stays Sonic-only even when moon_unlocked==1) */
    sn_menu_flow_step(&m, SN_IN_DOWN); /* Sonic -> Tails */
    sn_menu_flow_step(&m, SN_IN_B);
    check(m.screen == (sn_u8)SN_MENU_COURSE_SELECT &&
          m.selected_char == (sn_u8)SN_CHAR_TAILS &&
          sn_menu_course_max_act(&m) == SN_ACT_Z7_1 &&
          m.course_cursor == SN_ACT_Z7_1,
          "Tails confirm enters Course Select capped at X-Zone (Moon Zone stays Sonic-only)");
    sn_menu_flow_step(&m, SN_IN_A); /* Back to Char Select (still on Tails) */

    /* Select Knuckles -> Course Select (Moon Zone stays Sonic-only even when moon_unlocked==1) */
    sn_menu_flow_step(&m, SN_IN_DOWN); /* Tails -> Knuckles */
    sn_menu_flow_step(&m, SN_IN_B);
    check(m.screen == (sn_u8)SN_MENU_COURSE_SELECT &&
          m.selected_char == (sn_u8)SN_CHAR_KNUCKLES &&
          sn_menu_course_max_act(&m) == SN_ACT_Z7_1 &&
          m.course_cursor == SN_ACT_Z7_1,
          "Knuckles confirm enters Course Select capped at X-Zone (Moon Zone stays Sonic-only)");
    sn_menu_flow_step(&m, SN_IN_A); /* Back to Char Select (still on Knuckles) */

    /* Select Amy -> Course Select (Moon Zone stays Sonic-only even when moon_unlocked==1) */
    sn_menu_flow_step(&m, SN_IN_DOWN); /* Knuckles -> Amy */
    sn_menu_flow_step(&m, SN_IN_B);
    check(m.screen == (sn_u8)SN_MENU_COURSE_SELECT &&
          m.selected_char == (sn_u8)SN_CHAR_AMY &&
          sn_menu_course_max_act(&m) == SN_ACT_Z7_1 &&
          m.course_cursor == SN_ACT_Z7_1,
          "Amy confirm enters Course Select capped at X-Zone (Moon Zone stays Sonic-only)");
    sn_menu_flow_step(&m, SN_IN_A); /* Back to Char Select (still on Amy) */
    check(sn_menu_char_is_unlocked(99u) == 0u, "Out-of-range char_id rejected cleanly");

    /* Select Sonic -> Course Select (Moon Zone accessible when moon_unlocked==1) */
    sn_menu_flow_step(&m, SN_IN_DOWN); /* Wrap Amy -> Sonic */
    sn_menu_flow_step(&m, SN_IN_B);
    check(m.screen == (sn_u8)SN_MENU_COURSE_SELECT &&
          sn_menu_course_max_act(&m) == SN_ACT_Z7_2 &&
          m.course_cursor == SN_ACT_Z7_2,
          "Sonic confirm enters Course Select defaulting to highest unlocked act (Moon Zone)");
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_START_GAME && m.launch_act == SN_ACT_Z7_2 && m.time_attack_mode == 0u,
          "Course Select launches selected act in GAME START mode");

    /* 5. TIME ATTACK flow: Lobby (COURSE / RECORDS) -> Char -> Course (capped to 12 stages Z1A1..Z6A2) */
    sn_menu_flow_enter_screen(&m, SN_MENU_MAIN);
    sn_menu_flow_step(&m, SN_IN_DOWN); /* -> TIME ATTACK */
    sn_menu_flow_step(&m, SN_IN_B);
    check(m.screen == (sn_u8)SN_MENU_TA_LOBBY && m.ta_cursor == SN_TA_ITEM_COURSE,
          "Main Menu TIME ATTACK enters TA Lobby");
    sn_menu_flow_step(&m, SN_IN_DOWN); /* -> RECORDS */
    sn_menu_flow_step(&m, SN_IN_B);
    check(m.screen == (sn_u8)SN_MENU_TA_RECORDS && m.ta_rec_cursor == 0u,
          "TA Lobby RECORDS enters 12-stage Records screen");
    sn_menu_flow_step(&m, SN_IN_UP);
    check(m.ta_rec_cursor == 11u, "TA Records UP wraps 0 -> 11 (Z6A2)");
    sn_menu_flow_step(&m, SN_IN_A); /* -> TA Lobby */
    sn_menu_flow_step(&m, SN_IN_UP); /* -> COURSE */
    sn_menu_flow_step(&m, SN_IN_B); /* -> Char Select (TA mode) */
    check(m.screen == (sn_u8)SN_MENU_CHAR_SELECT && m.time_attack_mode == 1u,
          "TA COURSE -> Character Select with time_attack_mode=1");
    sn_menu_flow_step(&m, SN_IN_B); /* Sonic -> Course Select */
    check(m.screen == (sn_u8)SN_MENU_COURSE_SELECT && sn_menu_course_max_act(&m) == SN_ACT_Z6_2,
          "TA Course Select caps at SN_ACT_Z6_2 (12 stages Z1A1..Z6A2)");
    sn_menu_flow_step(&m, SN_IN_UP); /* Wrap 0 -> 11 (Z6A2) */
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_START_TA && m.launch_act == SN_ACT_Z6_2,
          "TA Course Select emits SN_MENU_ACT_START_TA for Z6A2");

    /* 6. Debug mode exposes DEBUG SELECT as 5th Main Menu item */
    sn_menu_flow_init(&m, 0u, 1u);
    sn_menu_flow_step(&m, SN_IN_B); /* Title -> Main */
    sn_menu_flow_step(&m, SN_IN_UP); /* Wrap GAME START -> DEBUG */
    check(m.main_cursor == SN_MAIN_ITEM_DEBUG, "Debug Main Menu exposes DEBUG SELECT");
    sn_menu_flow_step(&m, SN_IN_B);
    check(m.screen == (sn_u8)SN_MENU_DEBUG_SELECT, "Debug Main Menu enters DEBUG_SELECT");
    sn_menu_flow_step(&m, SN_IN_LEFT); /* Wrap Z1 -> Z7 */
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_START_ACT && m.launch_act == SN_ACT_Z7_1,
          "Debug Select launches X-Zone directly");

    /* Debug Select ending preview shortcuts (NORM ENDING & TRUE ENDING) */
    sn_menu_flow_step(&m, SN_IN_DOWN); /* ACT1 -> ACT2 */
    sn_menu_flow_step(&m, SN_IN_DOWN); /* ACT2 -> BOSS */
    sn_menu_flow_step(&m, SN_IN_DOWN); /* BOSS -> NORM ENDING */
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_PLAY_NORMAL_END, "Debug Select NORM ENDING emits SN_MENU_ACT_PLAY_NORMAL_END");
    sn_menu_flow_step(&m, SN_IN_DOWN); /* NORM ENDING -> TRUE ENDING */
    act = sn_menu_flow_step(&m, SN_IN_B);
    check(act == SN_MENU_ACT_PLAY_TRUE_END, "Debug Select TRUE ENDING emits SN_MENU_ACT_PLAY_TRUE_END");
    sn_menu_flow_step(&m, SN_IN_DOWN); /* TRUE ENDING -> CHAR */
    sn_menu_flow_step(&m, SN_IN_B);
    check(m.selected_char == (sn_u8)SN_CHAR_TAILS, "Debug Select CHAR cycles SONIC -> TAILS");
    sn_menu_flow_step(&m, SN_IN_RIGHT);
    check(m.selected_char == (sn_u8)SN_CHAR_KNUCKLES, "Debug Select CHAR RIGHT cycles TAILS -> KNUCKLES");
    sn_menu_flow_step(&m, SN_IN_RIGHT);
    check(m.selected_char == (sn_u8)SN_CHAR_AMY, "Debug Select CHAR RIGHT cycles KNUCKLES -> AMY");
    sn_menu_flow_step(&m, SN_IN_RIGHT);
    check(m.selected_char == (sn_u8)SN_CHAR_SONIC, "Debug Select CHAR RIGHT wraps AMY -> SONIC");
    sn_menu_flow_step(&m, SN_IN_LEFT);
    check(m.selected_char == (sn_u8)SN_CHAR_AMY, "Debug Select CHAR LEFT wraps SONIC -> AMY");
    sn_menu_flow_step(&m, SN_IN_LEFT);
    check(m.selected_char == (sn_u8)SN_CHAR_KNUCKLES, "Debug Select CHAR LEFT cycles AMY -> KNUCKLES");
    sn_menu_flow_step(&m, SN_IN_LEFT);
    check(m.selected_char == (sn_u8)SN_CHAR_TAILS, "Debug Select CHAR LEFT cycles KNUCKLES -> TAILS");

    printf("Result: %d/%d passed\n", g_pass, g_pass + g_fail);
    return (g_fail == 0) ? 0 : 1;
}
