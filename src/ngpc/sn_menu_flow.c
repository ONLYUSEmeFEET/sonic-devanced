#include "sn_menu_flow.h"
#include "../core/sn_act.h"
#include "../core/sn_player.h"

sn_u8 sn_menu_char_is_unlocked(sn_u8 char_id) {
    /* DV-005: Sonic, Tails, and Knuckles playable; Amy shown visibly locked. */
    if (char_id == (sn_u8)SN_CHAR_SONIC ||
        char_id == (sn_u8)SN_CHAR_TAILS ||
        char_id == (sn_u8)SN_CHAR_KNUCKLES) {
        return 1u;
    }
    return 0u;
}

sn_u8 sn_menu_zone_act1(sn_u8 zone_id) {
    if (zone_id == SN_ZONE_Z7)  return SN_ACT_Z7_1;
    if (zone_id == SN_ZONE_Z6)  return SN_ACT_Z6_1;
    if (zone_id == SN_ZONE_AIZ) return SN_ACT_AIZ_1;
    if (zone_id == SN_ZONE_IMZ) return SN_ACT_IMZ_1;
    if (zone_id == SN_ZONE_CPZ) return SN_ACT_CPZ_1;
    if (zone_id == SN_ZONE_SBZ) return SN_ACT_SBZ_1;
    return SN_ACT_NGHZ_1;
}

sn_u8 sn_menu_course_max_act(const SnMenuFlow *m) {
    sn_u8 lim = m->unlocked_act;
    if (m->time_attack_mode) {
        if (lim > SN_ACT_Z6_2) {
            lim = SN_ACT_Z6_2; /* 12 Time Attack stages: Z1A1..Z6A2 */
        }
        return lim;
    }
    if (m->moon_unlocked && m->selected_char == (sn_u8)SN_CHAR_SONIC) {
        if (lim < SN_ACT_Z7_2) {
            lim = SN_ACT_Z7_2;
        }
    } else if (lim > SN_ACT_Z7_1) {
        lim = SN_ACT_Z7_1;
    }
    return lim;
}

static sn_u8 main_item_count(const SnMenuFlow *m) {
    return m->debug_enabled ? 5u : 4u;
}

void sn_menu_flow_init(SnMenuFlow *m, sn_u8 control_swap, sn_u8 debug_enabled) {
    m->screen             = (sn_u8)SN_MENU_TITLE;
    m->main_cursor        = SN_MAIN_ITEM_GAME_START;
    m->char_cursor        = (sn_u8)SN_CHAR_SONIC;
    m->course_cursor      = SN_ACT_NGHZ_1;
    m->ta_cursor          = SN_TA_ITEM_COURSE;
    m->ta_rec_cursor      = 0u;
    m->opt_cursor         = SN_OPT_ITEM_SOUND_TEST;
    m->st_cursor          = SN_ST_ITEM_BGM;
    m->st_bgm_id          = 1u;
    m->st_sfx_id          = 1u;
    m->del_cursor         = 0u;
    m->debug_cursor       = SN_DBG_ITEM_ACT1;
    m->debug_zone         = SN_ZONE_NGHZ;
    m->debug_enabled      = debug_enabled ? 1u : 0u;
    m->time_attack_mode   = 0u;
    m->control_swap       = control_swap ? 1u : 0u;
    m->bgm_enabled        = 1u;
    m->difficulty_easy    = 0u;
    m->time_limit_off     = 0u;
    m->selected_char      = (sn_u8)SN_CHAR_SONIC;
    m->launch_act         = SN_ACT_NGHZ_1;
    m->unlocked_act       = 0u;
    m->moon_unlocked      = 0u;
    m->locked_flash_timer = 0u;
    m->redraw             = 1u;
    m->save_dirty         = 0u;
    m->bgm_dirty          = 0u;
    m->sfx_event          = (sn_u8)SN_MENU_SFX_NONE;
    m->action             = (sn_u8)SN_MENU_ACT_NONE;
}

void sn_menu_flow_sync_save(SnMenuFlow *m, sn_u8 unlocked_act, sn_u8 moon_unlocked,
                            sn_u8 control_swap, sn_u8 difficulty_easy,
                            sn_u8 time_limit_off, sn_u8 bgm_enabled) {
    if (unlocked_act >= SN_ACT_COUNT) {
        unlocked_act = (sn_u8)(SN_ACT_COUNT - 1u);
    }
    m->unlocked_act    = unlocked_act;
    m->moon_unlocked   = moon_unlocked ? 1u : 0u;
    m->control_swap    = control_swap ? 1u : 0u;
    m->difficulty_easy = difficulty_easy ? 1u : 0u;
    m->time_limit_off  = time_limit_off ? 1u : 0u;
    m->bgm_enabled     = bgm_enabled ? 1u : 0u;
    if (m->course_cursor > sn_menu_course_max_act(m)) {
        m->course_cursor = sn_menu_course_max_act(m);
    }
}

void sn_menu_flow_enter_screen(SnMenuFlow *m, SnMenuScreen screen) {
    if (screen == SN_MENU_DEBUG_SELECT && !m->debug_enabled) {
        screen = SN_MENU_MAIN;
    }
    m->screen = (sn_u8)screen;
    if (screen == SN_MENU_MAIN) {
        m->time_attack_mode = 0u;
        if (m->main_cursor >= main_item_count(m)) {
            m->main_cursor = SN_MAIN_ITEM_GAME_START;
        }
    } else if (screen == SN_MENU_COURSE_SELECT) {
        sn_u8 max_a = sn_menu_course_max_act(m);
        if (m->course_cursor > max_a) {
            m->course_cursor = max_a;
        }
    } else if (screen == SN_MENU_DELETE_CONFIRM) {
        m->del_cursor = 0u;
    }
    m->locked_flash_timer = 0u;
    m->redraw             = 1u;
    m->save_dirty         = 0u;
    m->bgm_dirty          = 0u;
    m->sfx_event          = (sn_u8)SN_MENU_SFX_NONE;
    m->action             = (sn_u8)SN_MENU_ACT_NONE;
}

static SnMenuAction step_main(SnMenuFlow *m, sn_u8 pressed, sn_u8 confirm, sn_u8 back) {
    sn_u8 cnt = main_item_count(m);
    if (pressed & SN_IN_UP) {
        m->main_cursor = (m->main_cursor == 0u) ? (sn_u8)(cnt - 1u) : (sn_u8)(m->main_cursor - 1u);
        m->sfx_event   = (sn_u8)SN_MENU_SFX_MOVE;
        m->redraw      = 1u;
    } else if (pressed & SN_IN_DOWN) {
        sn_u8 next = (sn_u8)(m->main_cursor + 1u);
        m->main_cursor = (next >= cnt) ? 0u : next;
        m->sfx_event   = (sn_u8)SN_MENU_SFX_MOVE;
        m->redraw      = 1u;
    } else if (back) {
        m->screen    = (sn_u8)SN_MENU_TITLE;
        m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
        m->redraw    = 1u;
    } else if (confirm) {
        m->sfx_event = (sn_u8)SN_MENU_SFX_SELECT;
        m->redraw    = 1u;
        if (m->main_cursor == SN_MAIN_ITEM_GAME_START) {
            m->time_attack_mode   = 0u;
            m->screen             = (sn_u8)SN_MENU_CHAR_SELECT;
            m->char_cursor        = (sn_u8)SN_CHAR_SONIC;
            m->locked_flash_timer = 0u;
        } else if (m->main_cursor == SN_MAIN_ITEM_TIME_ATTACK) {
            m->time_attack_mode = 1u;
            m->screen           = (sn_u8)SN_MENU_TA_LOBBY;
            m->ta_cursor        = SN_TA_ITEM_COURSE;
        } else if (m->main_cursor == SN_MAIN_ITEM_TCG) {
            m->screen = (sn_u8)SN_MENU_TCG_RESERVED;
        } else if (m->main_cursor == SN_MAIN_ITEM_OPTION) {
            m->screen     = (sn_u8)SN_MENU_OPTIONS;
            m->opt_cursor = SN_OPT_ITEM_SOUND_TEST;
        } else if (m->debug_enabled && m->main_cursor == SN_MAIN_ITEM_DEBUG) {
            m->screen       = (sn_u8)SN_MENU_DEBUG_SELECT;
            m->debug_cursor = SN_DBG_ITEM_ACT1;
        }
    }
    return SN_MENU_ACT_NONE;
}

static SnMenuAction step_char_select(SnMenuFlow *m, sn_u8 pressed, sn_u8 confirm, sn_u8 back) {
    if (pressed & (SN_IN_UP | SN_IN_LEFT)) {
        m->char_cursor        = (m->char_cursor == 0u) ? (sn_u8)(SN_CHAR_COUNT - 1u) : (sn_u8)(m->char_cursor - 1u);
        m->locked_flash_timer = 0u;
        m->sfx_event          = (sn_u8)SN_MENU_SFX_MOVE;
        m->redraw             = 1u;
    } else if (pressed & (SN_IN_DOWN | SN_IN_RIGHT)) {
        sn_u8 next = (sn_u8)(m->char_cursor + 1u);
        m->char_cursor        = (next >= (sn_u8)SN_CHAR_COUNT) ? 0u : next;
        m->locked_flash_timer = 0u;
        m->sfx_event          = (sn_u8)SN_MENU_SFX_MOVE;
        m->redraw             = 1u;
    } else if (back) {
        m->screen             = m->time_attack_mode ? (sn_u8)SN_MENU_TA_LOBBY : (sn_u8)SN_MENU_MAIN;
        m->locked_flash_timer = 0u;
        m->sfx_event          = (sn_u8)SN_MENU_SFX_BACK;
        m->redraw             = 1u;
    } else if (confirm) {
        if (sn_menu_char_is_unlocked(m->char_cursor)) {
            sn_u8 max_a;
            m->selected_char = m->char_cursor;
            max_a = sn_menu_course_max_act(m);
            m->course_cursor = m->time_attack_mode ? 0u : max_a;
            m->screen        = (sn_u8)SN_MENU_COURSE_SELECT;
            m->sfx_event     = (sn_u8)SN_MENU_SFX_SELECT;
            m->redraw        = 1u;
        } else {
            m->locked_flash_timer = SN_MENU_LOCKED_FLASH_FRAMES;
            m->sfx_event          = (sn_u8)SN_MENU_SFX_REJECT;
            m->redraw             = 1u;
        }
    }
    return SN_MENU_ACT_NONE;
}

static SnMenuAction step_course_select(SnMenuFlow *m, sn_u8 pressed, sn_u8 confirm, sn_u8 back) {
    sn_u8 max_a = sn_menu_course_max_act(m);
    if (pressed & (SN_IN_UP | SN_IN_LEFT)) {
        m->course_cursor = (m->course_cursor == 0u) ? max_a : (sn_u8)(m->course_cursor - 1u);
        m->sfx_event     = (sn_u8)SN_MENU_SFX_MOVE;
        m->redraw        = 1u;
    } else if (pressed & (SN_IN_DOWN | SN_IN_RIGHT)) {
        m->course_cursor = (m->course_cursor >= max_a) ? 0u : (sn_u8)(m->course_cursor + 1u);
        m->sfx_event     = (sn_u8)SN_MENU_SFX_MOVE;
        m->redraw        = 1u;
    } else if (back) {
        m->screen    = (sn_u8)SN_MENU_CHAR_SELECT;
        m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
        m->redraw    = 1u;
    } else if (confirm) {
        m->launch_act = m->course_cursor;
        m->sfx_event  = (sn_u8)SN_MENU_SFX_SELECT;
        if (m->time_attack_mode) {
            m->action = (sn_u8)SN_MENU_ACT_START_TA;
            return SN_MENU_ACT_START_TA;
        }
        m->action = (sn_u8)SN_MENU_ACT_START_GAME;
        return SN_MENU_ACT_START_GAME;
    }
    return SN_MENU_ACT_NONE;
}

static SnMenuAction step_options(SnMenuFlow *m, sn_u8 pressed, sn_u8 confirm, sn_u8 back) {
    if (pressed & SN_IN_UP) {
        m->opt_cursor = (m->opt_cursor == 0u) ? (sn_u8)(SN_OPT_ITEM_COUNT - 1u) : (sn_u8)(m->opt_cursor - 1u);
        m->sfx_event  = (sn_u8)SN_MENU_SFX_MOVE;
        m->redraw     = 1u;
    } else if (pressed & SN_IN_DOWN) {
        sn_u8 next = (sn_u8)(m->opt_cursor + 1u);
        m->opt_cursor = (next >= SN_OPT_ITEM_COUNT) ? 0u : next;
        m->sfx_event  = (sn_u8)SN_MENU_SFX_MOVE;
        m->redraw     = 1u;
    } else if (back) {
        m->screen    = (sn_u8)SN_MENU_MAIN;
        m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
        m->redraw    = 1u;
    } else if (confirm || (pressed & (SN_IN_LEFT | SN_IN_RIGHT))) {
        if (m->opt_cursor == SN_OPT_ITEM_SOUND_TEST) {
            if (confirm) {
                m->screen    = (sn_u8)SN_MENU_SOUND_TEST;
                m->st_cursor = SN_ST_ITEM_BGM;
                m->sfx_event = (sn_u8)SN_MENU_SFX_SELECT;
                m->redraw    = 1u;
            }
        } else if (m->opt_cursor == SN_OPT_ITEM_DIFFICULTY) {
            m->difficulty_easy = (sn_u8)(!m->difficulty_easy);
            m->save_dirty      = 1u;
            m->sfx_event       = (sn_u8)SN_MENU_SFX_SELECT;
            m->redraw          = 1u;
        } else if (m->opt_cursor == SN_OPT_ITEM_TIME_LIMIT) {
            m->time_limit_off = (sn_u8)(!m->time_limit_off);
            m->save_dirty     = 1u;
            m->sfx_event      = (sn_u8)SN_MENU_SFX_SELECT;
            m->redraw         = 1u;
        } else if (m->opt_cursor == SN_OPT_ITEM_CONTROLS) {
            m->control_swap = (sn_u8)(!m->control_swap);
            m->save_dirty   = 1u;
            m->sfx_event    = (sn_u8)SN_MENU_SFX_SELECT;
            m->redraw       = 1u;
        } else if (m->opt_cursor == SN_OPT_ITEM_BGM) {
            m->bgm_enabled = (sn_u8)(!m->bgm_enabled);
            m->bgm_dirty   = 1u;
            m->save_dirty  = 1u;
            m->sfx_event   = (sn_u8)SN_MENU_SFX_SELECT;
            m->redraw      = 1u;
        } else if (m->opt_cursor == SN_OPT_ITEM_DELETE_DATA) {
            if (confirm) {
                m->screen     = (sn_u8)SN_MENU_DELETE_CONFIRM;
                m->del_cursor = 0u; /* Default to NO for safety */
                m->sfx_event  = (sn_u8)SN_MENU_SFX_SELECT;
                m->redraw     = 1u;
            }
        } else if (confirm) {
            m->screen    = (sn_u8)SN_MENU_MAIN;
            m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
            m->redraw    = 1u;
        }
    }
    return SN_MENU_ACT_NONE;
}

static SnMenuAction step_sound_test(SnMenuFlow *m, sn_u8 pressed, sn_u8 confirm, sn_u8 back) {
    if (pressed & SN_IN_UP) {
        m->st_cursor = (m->st_cursor == 0u) ? (sn_u8)(SN_ST_ITEM_COUNT - 1u) : (sn_u8)(m->st_cursor - 1u);
        m->sfx_event = (sn_u8)SN_MENU_SFX_MOVE;
        m->redraw    = 1u;
    } else if (pressed & SN_IN_DOWN) {
        sn_u8 next = (sn_u8)(m->st_cursor + 1u);
        m->st_cursor = (next >= SN_ST_ITEM_COUNT) ? 0u : next;
        m->sfx_event = (sn_u8)SN_MENU_SFX_MOVE;
        m->redraw    = 1u;
    } else if (pressed & SN_IN_LEFT) {
        if (m->st_cursor == SN_ST_ITEM_BGM) {
            m->st_bgm_id = (m->st_bgm_id <= 1u) ? SN_ST_BGM_MAX : (sn_u8)(m->st_bgm_id - 1u);
            m->sfx_event = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw    = 1u;
        } else if (m->st_cursor == SN_ST_ITEM_SFX) {
            m->st_sfx_id = (m->st_sfx_id <= 1u) ? SN_ST_SFX_MAX : (sn_u8)(m->st_sfx_id - 1u);
            m->sfx_event = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw    = 1u;
        }
    } else if (pressed & SN_IN_RIGHT) {
        if (m->st_cursor == SN_ST_ITEM_BGM) {
            m->st_bgm_id = (m->st_bgm_id >= SN_ST_BGM_MAX) ? 1u : (sn_u8)(m->st_bgm_id + 1u);
            m->sfx_event = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw    = 1u;
        } else if (m->st_cursor == SN_ST_ITEM_SFX) {
            m->st_sfx_id = (m->st_sfx_id >= SN_ST_SFX_MAX) ? 1u : (sn_u8)(m->st_sfx_id + 1u);
            m->sfx_event = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw    = 1u;
        }
    } else if (back) {
        m->screen    = (sn_u8)SN_MENU_OPTIONS;
        m->bgm_dirty = 1u;
        m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
        m->redraw    = 1u;
    } else if (confirm) {
        if (m->st_cursor == SN_ST_ITEM_BGM) {
            m->action = (sn_u8)SN_MENU_ACT_PLAY_BGM;
            return SN_MENU_ACT_PLAY_BGM;
        } else if (m->st_cursor == SN_ST_ITEM_SFX) {
            m->action = (sn_u8)SN_MENU_ACT_PLAY_SFX;
            return SN_MENU_ACT_PLAY_SFX;
        } else {
            m->screen    = (sn_u8)SN_MENU_OPTIONS;
            m->bgm_dirty = 1u;
            m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
            m->redraw    = 1u;
        }
    }
    return SN_MENU_ACT_NONE;
}

static SnMenuAction step_debug_select(SnMenuFlow *m, sn_u8 pressed, sn_u8 confirm, sn_u8 back) {
    if (!m->debug_enabled) {
        m->screen = (sn_u8)SN_MENU_MAIN;
        m->redraw = 1u;
        return SN_MENU_ACT_NONE;
    }
    if (pressed & SN_IN_UP) {
        m->debug_cursor = (m->debug_cursor == 0u) ? (sn_u8)(SN_DBG_ITEM_COUNT - 1u) : (sn_u8)(m->debug_cursor - 1u);
        m->sfx_event    = (sn_u8)SN_MENU_SFX_MOVE;
        m->redraw       = 1u;
    } else if (pressed & SN_IN_DOWN) {
        sn_u8 next = (sn_u8)(m->debug_cursor + 1u);
        m->debug_cursor = (next >= SN_DBG_ITEM_COUNT) ? 0u : next;
        m->sfx_event    = (sn_u8)SN_MENU_SFX_MOVE;
        m->redraw       = 1u;
    } else if (pressed & SN_IN_LEFT) {
        if (m->debug_cursor == SN_DBG_ITEM_CHAR) {
            if (m->selected_char == (sn_u8)SN_CHAR_KNUCKLES)      m->selected_char = (sn_u8)SN_CHAR_TAILS;
            else if (m->selected_char == (sn_u8)SN_CHAR_TAILS)    m->selected_char = (sn_u8)SN_CHAR_SONIC;
            else                                                  m->selected_char = (sn_u8)SN_CHAR_KNUCKLES;
        } else {
            m->debug_zone = (m->debug_zone == 0u) ? (sn_u8)(SN_ZONE_COUNT - 1u) : (sn_u8)(m->debug_zone - 1u);
        }
        m->sfx_event  = (sn_u8)SN_MENU_SFX_MOVE;
        m->redraw     = 1u;
    } else if (pressed & SN_IN_RIGHT) {
        if (m->debug_cursor == SN_DBG_ITEM_CHAR) {
            if (m->selected_char == (sn_u8)SN_CHAR_SONIC)         m->selected_char = (sn_u8)SN_CHAR_TAILS;
            else if (m->selected_char == (sn_u8)SN_CHAR_TAILS)    m->selected_char = (sn_u8)SN_CHAR_KNUCKLES;
            else                                                  m->selected_char = (sn_u8)SN_CHAR_SONIC;
        } else {
            sn_u8 next = (sn_u8)(m->debug_zone + 1u);
            m->debug_zone = (next >= SN_ZONE_COUNT) ? 0u : next;
        }
        m->sfx_event  = (sn_u8)SN_MENU_SFX_MOVE;
        m->redraw     = 1u;
    } else if (back) {
        m->screen    = (sn_u8)SN_MENU_MAIN;
        m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
        m->redraw    = 1u;
    } else if (confirm) {
        m->sfx_event = (sn_u8)SN_MENU_SFX_SELECT;
        if (m->debug_cursor == SN_DBG_ITEM_ZONE) {
            sn_u8 next = (sn_u8)(m->debug_zone + 1u);
            m->debug_zone = (next >= SN_ZONE_COUNT) ? 0u : next;
            m->redraw     = 1u;
        } else if (m->debug_cursor == SN_DBG_ITEM_CHAR) {
            if (m->selected_char == (sn_u8)SN_CHAR_SONIC)         m->selected_char = (sn_u8)SN_CHAR_TAILS;
            else if (m->selected_char == (sn_u8)SN_CHAR_TAILS)    m->selected_char = (sn_u8)SN_CHAR_KNUCKLES;
            else                                                  m->selected_char = (sn_u8)SN_CHAR_SONIC;
            m->redraw        = 1u;
        } else if (m->debug_cursor == SN_DBG_ITEM_ACT1) {
            m->time_attack_mode = 0u;
            m->launch_act = sn_menu_zone_act1(m->debug_zone);
            m->action     = (sn_u8)SN_MENU_ACT_START_ACT;
            return SN_MENU_ACT_START_ACT;
        } else if (m->debug_cursor == SN_DBG_ITEM_ACT2) {
            m->time_attack_mode = 0u;
            m->launch_act = (sn_u8)(sn_menu_zone_act1(m->debug_zone) + 1u);
            m->action     = (sn_u8)SN_MENU_ACT_START_ACT;
            return SN_MENU_ACT_START_ACT;
        } else if (m->debug_cursor == SN_DBG_ITEM_BOSS) {
            m->time_attack_mode = 0u;
            m->action = (sn_u8)SN_MENU_ACT_START_BOSS;
            return SN_MENU_ACT_START_BOSS;
        } else if (m->debug_cursor == SN_DBG_ITEM_NORMAL_END) {
            m->time_attack_mode = 0u;
            m->action = (sn_u8)SN_MENU_ACT_PLAY_NORMAL_END;
            return SN_MENU_ACT_PLAY_NORMAL_END;
        } else if (m->debug_cursor == SN_DBG_ITEM_TRUE_END) {
            m->time_attack_mode = 0u;
            m->action = (sn_u8)SN_MENU_ACT_PLAY_TRUE_END;
            return SN_MENU_ACT_PLAY_TRUE_END;
        } else {
            m->screen    = (sn_u8)SN_MENU_MAIN;
            m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
            m->redraw    = 1u;
        }
    }
    return SN_MENU_ACT_NONE;
}

SnMenuAction sn_menu_flow_step(SnMenuFlow *m, sn_u8 pressed) {
    sn_u8 confirm = (sn_u8)(pressed & (SN_IN_B | SN_IN_OPTION));
    sn_u8 back    = (sn_u8)(pressed & SN_IN_A);
    sn_u8 scr     = m->screen;

    m->redraw     = 0u;
    m->save_dirty = 0u;
    m->bgm_dirty  = 0u;
    m->sfx_event  = (sn_u8)SN_MENU_SFX_NONE;
    m->action     = (sn_u8)SN_MENU_ACT_NONE;

    if (m->locked_flash_timer > 0u) {
        m->locked_flash_timer--;
        if (m->locked_flash_timer == 0u) {
            m->redraw = 1u;
        }
    }

    if (scr == (sn_u8)SN_MENU_TITLE) {
        if (pressed & (SN_IN_B | SN_IN_A | SN_IN_OPTION)) {
            m->screen      = (sn_u8)SN_MENU_MAIN;
            m->main_cursor = SN_MAIN_ITEM_GAME_START;
            m->sfx_event   = (sn_u8)SN_MENU_SFX_SELECT;
            m->redraw      = 1u;
        }
        return SN_MENU_ACT_NONE;
    } else if (scr == (sn_u8)SN_MENU_MAIN) {
        return step_main(m, pressed, confirm, back);
    } else if (scr == (sn_u8)SN_MENU_CHAR_SELECT) {
        return step_char_select(m, pressed, confirm, back);
    } else if (scr == (sn_u8)SN_MENU_COURSE_SELECT) {
        return step_course_select(m, pressed, confirm, back);
    } else if (scr == (sn_u8)SN_MENU_TA_LOBBY) {
        if (pressed & SN_IN_UP) {
            m->ta_cursor = (m->ta_cursor == 0u) ? (sn_u8)(SN_TA_ITEM_COUNT - 1u) : (sn_u8)(m->ta_cursor - 1u);
            m->sfx_event = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw    = 1u;
        } else if (pressed & SN_IN_DOWN) {
            sn_u8 next = (sn_u8)(m->ta_cursor + 1u);
            m->ta_cursor = (next >= SN_TA_ITEM_COUNT) ? 0u : next;
            m->sfx_event = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw    = 1u;
        } else if (back) {
            m->time_attack_mode = 0u;
            m->screen    = (sn_u8)SN_MENU_MAIN;
            m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
            m->redraw    = 1u;
        } else if (confirm) {
            if (m->ta_cursor == SN_TA_ITEM_COURSE) {
                m->time_attack_mode = 1u;
                m->screen           = (sn_u8)SN_MENU_CHAR_SELECT;
                m->char_cursor      = (sn_u8)SN_CHAR_SONIC;
                m->sfx_event        = (sn_u8)SN_MENU_SFX_SELECT;
                m->redraw           = 1u;
            } else if (m->ta_cursor == SN_TA_ITEM_RECORDS) {
                m->screen        = (sn_u8)SN_MENU_TA_RECORDS;
                m->ta_rec_cursor = 0u;
                m->sfx_event     = (sn_u8)SN_MENU_SFX_SELECT;
                m->redraw        = 1u;
            } else {
                m->time_attack_mode = 0u;
                m->screen    = (sn_u8)SN_MENU_MAIN;
                m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
                m->redraw    = 1u;
            }
        }
        return SN_MENU_ACT_NONE;
    } else if (scr == (sn_u8)SN_MENU_TA_RECORDS) {
        if (pressed & SN_IN_UP) {
            m->ta_rec_cursor = (m->ta_rec_cursor == 0u) ? 11u : (sn_u8)(m->ta_rec_cursor - 1u);
            m->sfx_event     = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw        = 1u;
        } else if (pressed & SN_IN_DOWN) {
            sn_u8 next = (sn_u8)(m->ta_rec_cursor + 1u);
            m->ta_rec_cursor = (next >= 12u) ? 0u : next;
            m->sfx_event     = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw        = 1u;
        } else if (back || confirm) {
            m->screen    = (sn_u8)SN_MENU_TA_LOBBY;
            m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
            m->redraw    = 1u;
        }
        return SN_MENU_ACT_NONE;
    } else if (scr == (sn_u8)SN_MENU_TCG_RESERVED) {
        if (back || confirm) {
            m->screen    = (sn_u8)SN_MENU_MAIN;
            m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
            m->redraw    = 1u;
        }
        return SN_MENU_ACT_NONE;
    } else if (scr == (sn_u8)SN_MENU_OPTIONS) {
        return step_options(m, pressed, confirm, back);
    } else if (scr == (sn_u8)SN_MENU_SOUND_TEST) {
        return step_sound_test(m, pressed, confirm, back);
    } else if (scr == (sn_u8)SN_MENU_DELETE_CONFIRM) {
        if (pressed & (SN_IN_UP | SN_IN_DOWN | SN_IN_LEFT | SN_IN_RIGHT)) {
            m->del_cursor = (sn_u8)(!m->del_cursor);
            m->sfx_event  = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw     = 1u;
        } else if (back) {
            m->screen    = (sn_u8)SN_MENU_OPTIONS;
            m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
            m->redraw    = 1u;
        } else if (confirm) {
            m->screen = (sn_u8)SN_MENU_OPTIONS;
            m->redraw = 1u;
            if (m->del_cursor == 1u) {
                m->sfx_event = (sn_u8)SN_MENU_SFX_SELECT;
                m->action    = (sn_u8)SN_MENU_ACT_DELETE_DATA;
                return SN_MENU_ACT_DELETE_DATA;
            }
            m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
        }
        return SN_MENU_ACT_NONE;
    } else if (scr == (sn_u8)SN_MENU_DEBUG_SELECT) {
        return step_debug_select(m, pressed, confirm, back);
    }

    return SN_MENU_ACT_NONE;
}
