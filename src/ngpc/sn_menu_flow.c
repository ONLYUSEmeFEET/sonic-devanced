#include "sn_menu_flow.h"
#include "../core/sn_act.h"
#include "../core/sn_player.h"

sn_u8 sn_menu_char_is_unlocked(sn_u8 char_id) {
    /* DV-005: Sonic only before Z5; Tails, Knuckles, and Amy are shown locked. */
    if (char_id == (sn_u8)SN_CHAR_SONIC) {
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

static sn_u8 main_item_default(const SnMenuFlow *m) {
    return (m->continue_act > 0u) ? SN_MAIN_ITEM_CONTINUE : SN_MAIN_ITEM_START;
}

static sn_u8 main_item_next(const SnMenuFlow *m, sn_u8 cur) {
    if (cur == SN_MAIN_ITEM_CONTINUE) {
        return SN_MAIN_ITEM_START;
    } else if (cur == SN_MAIN_ITEM_START) {
        return SN_MAIN_ITEM_OPTIONS;
    } else if (cur == SN_MAIN_ITEM_OPTIONS) {
        if (m->debug_enabled) {
            return SN_MAIN_ITEM_DEBUG;
        }
        return main_item_default(m);
    } else {
        return main_item_default(m);
    }
}

static sn_u8 main_item_prev(const SnMenuFlow *m, sn_u8 cur) {
    if (cur == SN_MAIN_ITEM_CONTINUE) {
        return m->debug_enabled ? SN_MAIN_ITEM_DEBUG : SN_MAIN_ITEM_OPTIONS;
    } else if (cur == SN_MAIN_ITEM_START) {
        if (m->continue_act > 0u) {
            return SN_MAIN_ITEM_CONTINUE;
        }
        return m->debug_enabled ? SN_MAIN_ITEM_DEBUG : SN_MAIN_ITEM_OPTIONS;
    } else if (cur == SN_MAIN_ITEM_OPTIONS) {
        return SN_MAIN_ITEM_START;
    } else {
        return SN_MAIN_ITEM_OPTIONS;
    }
}

void sn_menu_flow_init(SnMenuFlow *m, sn_u8 control_swap, sn_u8 debug_enabled) {
    m->screen             = (sn_u8)SN_MENU_TITLE;
    m->main_cursor        = SN_MAIN_ITEM_START;
    m->char_cursor        = (sn_u8)SN_CHAR_SONIC;
    m->opt_cursor         = SN_OPT_ITEM_CONTROLS;
    m->debug_cursor       = SN_DBG_ITEM_ACT1;
    m->debug_zone         = SN_ZONE_NGHZ;
    m->debug_enabled      = debug_enabled ? 1u : 0u;
    m->control_swap       = control_swap ? 1u : 0u;
    m->bgm_enabled        = 1u;
    m->selected_char      = (sn_u8)SN_CHAR_SONIC;
    m->launch_act         = SN_ACT_NGHZ_1;
    m->continue_act       = 0u;
    m->locked_flash_timer = 0u;
    m->redraw             = 1u;
    m->save_dirty         = 0u;
    m->bgm_dirty          = 0u;
    m->sfx_event          = (sn_u8)SN_MENU_SFX_NONE;
    m->action             = (sn_u8)SN_MENU_ACT_NONE;
}

void sn_menu_flow_set_continue(SnMenuFlow *m, sn_u8 unlocked_act) {
    if (unlocked_act == 0u) {
        m->continue_act = 0u;
        if (m->main_cursor == SN_MAIN_ITEM_CONTINUE) {
            m->main_cursor = SN_MAIN_ITEM_START;
        }
    } else {
        if (unlocked_act >= SN_ACT_COUNT) {
            unlocked_act = (sn_u8)(SN_ACT_COUNT - 1u);
        }
        m->continue_act = unlocked_act;
    }
}

void sn_menu_flow_enter_screen(SnMenuFlow *m, SnMenuScreen screen) {
    if (screen == SN_MENU_DEBUG_SELECT && !m->debug_enabled) {
        screen = SN_MENU_MAIN;
    }
    m->screen             = (sn_u8)screen;
    if (screen == SN_MENU_MAIN) {
        m->main_cursor = main_item_default(m);
    }
    m->locked_flash_timer = 0u;
    m->redraw             = 1u;
    m->save_dirty         = 0u;
    m->bgm_dirty          = 0u;
    m->sfx_event          = (sn_u8)SN_MENU_SFX_NONE;
    m->action             = (sn_u8)SN_MENU_ACT_NONE;
}

SnMenuAction sn_menu_flow_step(SnMenuFlow *m, sn_u8 pressed) {
    sn_u8 confirm = (sn_u8)(pressed & (SN_IN_B | SN_IN_OPTION));
    sn_u8 back    = (sn_u8)(pressed & SN_IN_A);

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

    if (m->screen == (sn_u8)SN_MENU_TITLE) {
        if (pressed & (SN_IN_B | SN_IN_A | SN_IN_OPTION)) {
            m->screen      = (sn_u8)SN_MENU_MAIN;
            m->main_cursor = main_item_default(m);
            m->sfx_event   = (sn_u8)SN_MENU_SFX_SELECT;
            m->redraw      = 1u;
            return SN_MENU_ACT_NONE;
        }
    } else if (m->screen == (sn_u8)SN_MENU_MAIN) {
        if (pressed & SN_IN_UP) {
            m->main_cursor = main_item_prev(m, m->main_cursor);
            m->sfx_event   = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw      = 1u;
            return SN_MENU_ACT_NONE;
        } else if (pressed & SN_IN_DOWN) {
            m->main_cursor = main_item_next(m, m->main_cursor);
            m->sfx_event   = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw      = 1u;
            return SN_MENU_ACT_NONE;
        } else if (back) {
            m->screen    = (sn_u8)SN_MENU_TITLE;
            m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
            m->redraw    = 1u;
            return SN_MENU_ACT_NONE;
        } else if (confirm) {
            m->sfx_event = (sn_u8)SN_MENU_SFX_SELECT;
            m->redraw    = 1u;
            if (m->main_cursor == SN_MAIN_ITEM_CONTINUE && m->continue_act > 0u) {
                m->selected_char = (sn_u8)SN_CHAR_SONIC;
                m->launch_act    = m->continue_act;
                m->action        = (sn_u8)SN_MENU_ACT_CONTINUE;
                return SN_MENU_ACT_CONTINUE;
            } else if (m->main_cursor == SN_MAIN_ITEM_START) {
                m->screen             = (sn_u8)SN_MENU_CHAR_SELECT;
                m->char_cursor        = (sn_u8)SN_CHAR_SONIC;
                m->locked_flash_timer = 0u;
                return SN_MENU_ACT_NONE;
            } else if (m->main_cursor == SN_MAIN_ITEM_OPTIONS) {
                m->screen     = (sn_u8)SN_MENU_OPTIONS;
                m->opt_cursor = SN_OPT_ITEM_CONTROLS;
                return SN_MENU_ACT_NONE;
            } else if (m->debug_enabled && m->main_cursor == SN_MAIN_ITEM_DEBUG) {
                m->screen       = (sn_u8)SN_MENU_DEBUG_SELECT;
                m->debug_cursor = SN_DBG_ITEM_ACT1;
                return SN_MENU_ACT_NONE;
            }
        }
    } else if (m->screen == (sn_u8)SN_MENU_CHAR_SELECT) {
        if (pressed & (SN_IN_UP | SN_IN_LEFT)) {
            m->char_cursor        = (m->char_cursor == 0u) ? (sn_u8)(SN_CHAR_COUNT - 1u) : (sn_u8)(m->char_cursor - 1u);
            m->locked_flash_timer = 0u;
            m->sfx_event          = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw             = 1u;
            return SN_MENU_ACT_NONE;
        } else if (pressed & (SN_IN_DOWN | SN_IN_RIGHT)) {
            m->char_cursor        = (m->char_cursor >= (sn_u8)(SN_CHAR_COUNT - 1u)) ? 0u : (sn_u8)(m->char_cursor + 1u);
            m->locked_flash_timer = 0u;
            m->sfx_event          = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw             = 1u;
            return SN_MENU_ACT_NONE;
        } else if (back) {
            m->screen             = (sn_u8)SN_MENU_MAIN;
            m->locked_flash_timer = 0u;
            m->sfx_event          = (sn_u8)SN_MENU_SFX_BACK;
            m->redraw             = 1u;
            return SN_MENU_ACT_NONE;
        } else if (confirm) {
            if (sn_menu_char_is_unlocked(m->char_cursor)) {
                m->selected_char = m->char_cursor;
                m->launch_act    = SN_ACT_NGHZ_1;
                m->sfx_event     = (sn_u8)SN_MENU_SFX_SELECT;
                m->action        = (sn_u8)SN_MENU_ACT_START_GAME;
                return SN_MENU_ACT_START_GAME;
            } else {
                /* DV-005: Reject locked character selection cleanly */
                m->locked_flash_timer = SN_MENU_LOCKED_FLASH_FRAMES;
                m->sfx_event          = (sn_u8)SN_MENU_SFX_REJECT;
                m->redraw             = 1u;
                return SN_MENU_ACT_NONE;
            }
        }
    } else if (m->screen == (sn_u8)SN_MENU_OPTIONS) {
        if (pressed & SN_IN_UP) {
            m->opt_cursor = (m->opt_cursor == 0u) ? (sn_u8)(SN_OPT_ITEM_COUNT - 1u) : (sn_u8)(m->opt_cursor - 1u);
            m->sfx_event  = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw     = 1u;
            return SN_MENU_ACT_NONE;
        } else if (pressed & SN_IN_DOWN) {
            m->opt_cursor = (m->opt_cursor >= (sn_u8)(SN_OPT_ITEM_COUNT - 1u)) ? 0u : (sn_u8)(m->opt_cursor + 1u);
            m->sfx_event  = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw     = 1u;
            return SN_MENU_ACT_NONE;
        } else if (back) {
            m->screen    = (sn_u8)SN_MENU_MAIN;
            m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
            m->redraw    = 1u;
            return SN_MENU_ACT_NONE;
        } else if (confirm || (pressed & (SN_IN_LEFT | SN_IN_RIGHT))) {
            if (m->opt_cursor == SN_OPT_ITEM_CONTROLS) {
                m->control_swap = (sn_u8)(!m->control_swap);
                m->save_dirty   = 1u;
                m->sfx_event    = (sn_u8)SN_MENU_SFX_SELECT;
                m->redraw       = 1u;
                return SN_MENU_ACT_NONE;
            } else if (m->opt_cursor == SN_OPT_ITEM_BGM) {
                m->bgm_enabled = (sn_u8)(!m->bgm_enabled);
                m->bgm_dirty   = 1u;
                m->sfx_event   = (sn_u8)SN_MENU_SFX_SELECT;
                m->redraw      = 1u;
                return SN_MENU_ACT_NONE;
            } else if (confirm) {
                m->screen    = (sn_u8)SN_MENU_MAIN;
                m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
                m->redraw    = 1u;
                return SN_MENU_ACT_NONE;
            }
        }
    } else if (m->screen == (sn_u8)SN_MENU_DEBUG_SELECT) {
        if (!m->debug_enabled) {
            m->screen = (sn_u8)SN_MENU_MAIN;
            m->redraw = 1u;
            return SN_MENU_ACT_NONE;
        }
        if (pressed & SN_IN_UP) {
            m->debug_cursor = (m->debug_cursor == 0u) ? (sn_u8)(SN_DBG_ITEM_COUNT - 1u) : (sn_u8)(m->debug_cursor - 1u);
            m->sfx_event    = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw       = 1u;
            return SN_MENU_ACT_NONE;
        } else if (pressed & SN_IN_DOWN) {
            m->debug_cursor = (m->debug_cursor >= (sn_u8)(SN_DBG_ITEM_COUNT - 1u)) ? 0u : (sn_u8)(m->debug_cursor + 1u);
            m->sfx_event    = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw       = 1u;
            return SN_MENU_ACT_NONE;
        } else if (pressed & SN_IN_LEFT) {
            m->debug_zone = (m->debug_zone == 0u) ? (sn_u8)(SN_ZONE_COUNT - 1u) : (sn_u8)(m->debug_zone - 1u);
            m->sfx_event  = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw     = 1u;
            return SN_MENU_ACT_NONE;
        } else if (pressed & SN_IN_RIGHT) {
            m->debug_zone = (sn_u8)((m->debug_zone + 1u) % SN_ZONE_COUNT);
            m->sfx_event  = (sn_u8)SN_MENU_SFX_MOVE;
            m->redraw     = 1u;
            return SN_MENU_ACT_NONE;
        } else if (back) {
            m->screen    = (sn_u8)SN_MENU_MAIN;
            m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
            m->redraw    = 1u;
            return SN_MENU_ACT_NONE;
        } else if (confirm) {
            m->sfx_event = (sn_u8)SN_MENU_SFX_SELECT;
            if (m->debug_cursor == SN_DBG_ITEM_ZONE) {
                m->debug_zone = (sn_u8)((m->debug_zone + 1u) % SN_ZONE_COUNT);
                m->redraw     = 1u;
                return SN_MENU_ACT_NONE;
            } else if (m->debug_cursor == SN_DBG_ITEM_ACT1) {
                m->launch_act = sn_menu_zone_act1(m->debug_zone);
                m->action     = (sn_u8)SN_MENU_ACT_START_ACT;
                return SN_MENU_ACT_START_ACT;
            } else if (m->debug_cursor == SN_DBG_ITEM_ACT2) {
                m->launch_act = (sn_u8)(sn_menu_zone_act1(m->debug_zone) + 1u);
                m->action     = (sn_u8)SN_MENU_ACT_START_ACT;
                return SN_MENU_ACT_START_ACT;
            } else if (m->debug_cursor == SN_DBG_ITEM_BOSS) {
                m->action = (sn_u8)SN_MENU_ACT_START_BOSS;
                return SN_MENU_ACT_START_BOSS;
            } else {
                m->screen    = (sn_u8)SN_MENU_MAIN;
                m->sfx_event = (sn_u8)SN_MENU_SFX_BACK;
                m->redraw    = 1u;
                return SN_MENU_ACT_NONE;
            }
        }
    }

    return SN_MENU_ACT_NONE;
}
