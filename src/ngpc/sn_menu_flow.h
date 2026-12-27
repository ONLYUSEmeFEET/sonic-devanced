#ifndef SN_MENU_FLOW_H
#define SN_MENU_FLOW_H

#include "../core/sn_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Portable Sonic Advance 1 single-player menu state machine (DV-003, DV-005).
 *
 * Flow:
 *   Title -> Main Menu (GAME START, TIME ATTACK, TINY CHAO GARDEN, OPTION[, DEBUG])
 *         -> Character Select (Sonic, Tails & Knuckles unlocked; Amy locked)
 *         -> Course/Zone Select (unlocked acts + Moon Zone + 7-emerald badges)
 *         -> Stage Intro Title Card -> Active Gameplay -> SA1 Stage Results
 *   Time Attack -> Lobby (COURSE, RECORDS, BACK) -> Character -> Course (12 stages)
 *   Option -> SOUND TEST / DIFFICULTY / TIME LIMIT / CONTROLS / BGM / DELETE DATA / BACK
 *   Tiny Chao Garden -> Reserved / Coming Soon screen (DV-004)
 *
 * Link-cable VS is omitted (logged in DV-003).
 */

typedef enum SnMenuScreen {
    SN_MENU_TITLE = 0,
    SN_MENU_MAIN,
    SN_MENU_CHAR_SELECT,
    SN_MENU_COURSE_SELECT,
    SN_MENU_TA_LOBBY,
    SN_MENU_TA_RECORDS,
    SN_MENU_TCG_RESERVED,
    SN_MENU_OPTIONS,
    SN_MENU_SOUND_TEST,
    SN_MENU_DELETE_CONFIRM,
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
    SN_MENU_ACT_START_TA,
    SN_MENU_ACT_START_ACT,
    SN_MENU_ACT_START_BOSS,
    SN_MENU_ACT_PLAY_BGM,
    SN_MENU_ACT_PLAY_SFX,
    SN_MENU_ACT_DELETE_DATA,
    SN_MENU_ACT_PLAY_NORMAL_END,
    SN_MENU_ACT_PLAY_TRUE_END,
    SN_MENU_ACT_ENTER_TCG
} SnMenuAction;

typedef enum SnMenuSfx {
    SN_MENU_SFX_NONE = 0,
    SN_MENU_SFX_MOVE,
    SN_MENU_SFX_SELECT,
    SN_MENU_SFX_BACK,
    SN_MENU_SFX_REJECT
} SnMenuSfx;

/* SA1 Main Menu items (VS omitted per DV-003) */
#define SN_MAIN_ITEM_GAME_START  0u
#define SN_MAIN_ITEM_TIME_ATTACK 1u
#define SN_MAIN_ITEM_TCG         2u
#define SN_MAIN_ITEM_OPTION      3u
#define SN_MAIN_ITEM_DEBUG       4u

/* Time Attack Lobby items */
#define SN_TA_ITEM_COURSE        0u
#define SN_TA_ITEM_RECORDS       1u
#define SN_TA_ITEM_BACK          2u
#define SN_TA_ITEM_COUNT         3u

/* SA1 Option items */
#define SN_OPT_ITEM_SOUND_TEST   0u
#define SN_OPT_ITEM_DIFFICULTY   1u
#define SN_OPT_ITEM_TIME_LIMIT   2u
#define SN_OPT_ITEM_CONTROLS     3u
#define SN_OPT_ITEM_BGM          4u
#define SN_OPT_ITEM_DELETE_DATA  5u
#define SN_OPT_ITEM_BACK         6u
#define SN_OPT_ITEM_COUNT        7u

/* Sound Test items */
#define SN_ST_ITEM_BGM           0u
#define SN_ST_ITEM_SFX           1u
#define SN_ST_ITEM_BACK          2u
#define SN_ST_ITEM_COUNT         3u
#define SN_ST_BGM_MAX            31u
#define SN_ST_SFX_MAX            18u

/* Debug Select items */
#define SN_DBG_ITEM_ZONE         0u
#define SN_DBG_ITEM_ACT1         1u
#define SN_DBG_ITEM_ACT2         2u
#define SN_DBG_ITEM_BOSS         3u
#define SN_DBG_ITEM_NORMAL_END   4u
#define SN_DBG_ITEM_TRUE_END     5u
#define SN_DBG_ITEM_CHAR         6u
#define SN_DBG_ITEM_BACK         7u
#define SN_DBG_ITEM_COUNT        8u

#define SN_MENU_LOCKED_FLASH_FRAMES 30u

typedef struct SnMenuFlow {
    sn_u8 screen;
    sn_u8 main_cursor;
    sn_u8 char_cursor;
    sn_u8 course_cursor;
    sn_u8 ta_cursor;
    sn_u8 ta_rec_cursor;
    sn_u8 opt_cursor;
    sn_u8 st_cursor;
    sn_u8 st_bgm_id;
    sn_u8 st_sfx_id;
    sn_u8 del_cursor;
    sn_u8 debug_cursor;
    sn_u8 debug_zone;
    sn_u8 debug_enabled;
    sn_u8 time_attack_mode;
    sn_u8 control_swap;
    sn_u8 bgm_enabled;
    sn_u8 difficulty_easy;
    sn_u8 time_limit_off;
    sn_u8 selected_char;
    sn_u8 launch_act;
    sn_u8 unlocked_act;
    sn_u8 moon_unlocked;
    sn_u8 locked_flash_timer;
    sn_u8 redraw;
    sn_u8 save_dirty;
    sn_u8 bgm_dirty;
    sn_u8 sfx_event;
    sn_u8 action;
} SnMenuFlow;

sn_u8 sn_menu_char_is_unlocked(sn_u8 char_id);
sn_u8 sn_menu_zone_act1(sn_u8 zone_id);
sn_u8 sn_menu_course_max_act(const SnMenuFlow *m);
void  sn_menu_flow_init(SnMenuFlow *m, sn_u8 control_swap, sn_u8 debug_enabled);
void  sn_menu_flow_sync_save(SnMenuFlow *m, sn_u8 unlocked_act, sn_u8 moon_unlocked,
                             sn_u8 control_swap, sn_u8 difficulty_easy,
                             sn_u8 time_limit_off, sn_u8 bgm_enabled);
void  sn_menu_flow_enter_screen(SnMenuFlow *m, SnMenuScreen screen);
SnMenuAction sn_menu_flow_step(SnMenuFlow *m, sn_u8 pressed);

#ifdef __cplusplus
}
#endif

#endif /* SN_MENU_FLOW_H */
