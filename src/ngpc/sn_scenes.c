#include "sn_scenes.h"
#include "../core/sn_act.h"
#include "../core/sn_player.h"
#include "../audio/sn_sfx.h"
#include "sn_menu_flow.h"

static sn_u8  s_last_scene;
static sn_u16 s_play_count;

/* Compact 16-entry triangle wave (-4..+4 px) for gentle Tornado bobbing */
static const sn_s8 k_bob_wave[16] = {
    0, 1, 2, 3, 4, 3, 2, 1, 0, -1, -2, -3, -4, -3, -2, -1
};

void sn_scene_reset_stats(void) {
    s_last_scene = (sn_u8)SN_SCENE_NONE;
    s_play_count = 0u;
}

SnSceneId sn_scene_last_played(void) {
    return (SnSceneId)s_last_scene;
}

sn_u16 sn_scene_play_count(void) {
    return s_play_count;
}

SnSceneId sn_scene_for_act_clear(sn_u8 act_index) {
    if (act_index == SN_ACT_NGHZ_1) return SN_SCENE_Z1_A1_TO_A2;
    if (act_index == SN_ACT_NGHZ_2) return SN_SCENE_Z1_BOSS_CLEAR;
    if (act_index == SN_ACT_SBZ_1)  return SN_SCENE_Z2_A1_TO_A2;
    if (act_index == SN_ACT_SBZ_2)  return SN_SCENE_Z2_BOSS_CLEAR;
    if (act_index == SN_ACT_CPZ_1)  return SN_SCENE_Z3_A1_TO_A2;
    if (act_index == SN_ACT_CPZ_2)  return SN_SCENE_Z3_BOSS_CLEAR;
    if (act_index == SN_ACT_IMZ_1)  return SN_SCENE_Z4_A1_TO_A2;
    if (act_index == SN_ACT_IMZ_2)  return SN_SCENE_Z4_BOSS_CLEAR;
    if (act_index == SN_ACT_AIZ_1)  return SN_SCENE_Z5_A1_TO_A2;
    if (act_index == SN_ACT_AIZ_2)  return SN_SCENE_Z5_BOSS_CLEAR;
    if (act_index == SN_ACT_Z6_1)   return SN_SCENE_Z6_A1_TO_A2;
    if (act_index == SN_ACT_Z6_2)   return SN_SCENE_Z6_BOSS_CLEAR;
    if (act_index == SN_ACT_Z7_1)   return SN_SCENE_FINAL_ZONE_CLEAR;
    if (act_index == SN_ACT_Z7_2)   return SN_SCENE_TRUE_ENDING;
    return SN_SCENE_NONE;
}

void sn_scene_play(SnSceneId id) {
    if (id == SN_SCENE_NONE || id >= SN_SCENE_COUNT) {
        return;
    }
    s_last_scene = (sn_u8)id;
    s_play_count++;

    switch (id) {
        case SN_SCENE_INTRO:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z1_A1_TO_A2:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z1_BOSS_CLEAR:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z2_A1_TO_A2:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z2_BOSS_CLEAR:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z3_A1_TO_A2:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z3_BOSS_CLEAR:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z4_A1_TO_A2:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z4_BOSS_CLEAR:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z5_A1_TO_A2:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z5_BOSS_CLEAR:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z6_A1_TO_A2:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z6_BOSS_CLEAR:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_FINAL_ZONE_CLEAR:
            /* Live Normal Ending state machine driven by sn_ending_start/step */
            break;
        case SN_SCENE_MOON_ZONE_ENTER:
            /* Live Moon Zone launch transition */
            break;
        case SN_SCENE_TRUE_ENDING:
            /* Live True Ending state machine driven by sn_ending_start/step */
            break;
        default:
            break;
    }
}

sn_u8 sn_moon_zone_is_unlocked(sn_u8 emeralds_mask, sn_u8 zones_cleared_hi) {
    if ((emeralds_mask & SN_EMERALD_ALL_MASK) != SN_EMERALD_ALL_MASK) {
        return 0u;
    }
    if ((zones_cleared_hi & SN_FINAL_ZONE_CLEAR_BIT) == 0u) {
        return 0u;
    }
    return 1u;
}

sn_u8 sn_moon_zone_try_enter(sn_u8 emeralds_mask, sn_u8 zones_cleared_hi) {
    if (!sn_moon_zone_is_unlocked(emeralds_mask, zones_cleared_hi)) {
        return 0u;
    }
    sn_scene_play(SN_SCENE_MOON_ZONE_ENTER);
    return 1u;
}

sn_u8 sn_ending_pilot_for_char(sn_u8 active_char) {
    /* Retail SA1 table 0x68B3F8: Tails pilots for Sonic; Sonic pilots for Tails/Knux/Amy */
    if (active_char == (sn_u8)SN_CHAR_SONIC) {
        return (sn_u8)SN_CHAR_TAILS;
    }
    return (sn_u8)SN_CHAR_SONIC;
}

sn_u8 sn_ending_char_spr_base(sn_u8 active_char) {
    sn_u8 c = (active_char < (sn_u8)SN_CHAR_COUNT) ? active_char : (sn_u8)SN_CHAR_SONIC;
    /* Matches END_SPR_SONIC_FALL0 (9u) + c * 3u in sa1_ending_gfx.h */
    return (sn_u8)(9u + c * 3u);
}

const char *sn_ending_char_name(sn_u8 active_char) {
    if (active_char == (sn_u8)SN_CHAR_TAILS)    return "TAILS";
    if (active_char == (sn_u8)SN_CHAR_KNUCKLES) return "KNUCKLES";
    if (active_char == (sn_u8)SN_CHAR_AMY)      return "AMY";
    return "SONIC";
}

static void ending_clear_visuals(SnEndingState *st) {
    st->tornado_vis  = 0u;
    st->char_vis     = 0u;
    st->sparkle_vis  = 0u;
    st->fg_cloud_vis = 0u;
}

static void ending_enter_phase(SnEndingState *st, sn_u8 next_phase) {
    st->phase         = next_phase;
    st->phase_timer   = 0u;
    st->phase_changed = 1u;
    st->redraw_ui     = 0u;
    st->blink_on      = 1u;
    ending_clear_visuals(st);

    if (st->kind == (sn_u8)SN_ENDING_NORMAL) {
        if (next_phase == (sn_u8)SN_NEND_FALLING) {
            st->bgm_request    = SN_BGM_ENDING_TORNADO;
            st->sky_scroll_y   = 0u;
            st->cloud_scroll_x = 0u;
            st->cloud_scroll_y = 0u;
            st->char_vis       = 1u;
            st->char_pose      = SN_END_POSE_FALL0;
            st->char_x         = 80;
            st->char_y         = 18;
        } else if (next_phase == (sn_u8)SN_NEND_SWOOP_CATCH) {
            st->sky_scroll_y   = 136u;
            st->tornado_vis    = 1u;
            st->tornado_x      = 196;
            st->tornado_y      = 92;
            st->char_vis       = 1u;
            st->char_pose      = SN_END_POSE_FALL0;
            st->char_x         = 80;
            st->char_y         = 50;
            st->fg_cloud_vis   = 1u;
            st->fg_cloud_x     = 176;
            st->fg_cloud_y     = 22;
        } else if (next_phase == (sn_u8)SN_NEND_FLYBY) {
            st->sky_scroll_y   = 136u;
            st->tornado_vis    = 1u;
            st->tornado_x      = 84;
            st->tornado_y      = 72;
            st->char_vis       = 1u;
            st->char_pose      = SN_END_POSE_WING;
            st->char_x         = 70;
            st->char_y         = 60;
            st->fg_cloud_vis   = 1u;
            st->fg_cloud_x     = 176;
            st->fg_cloud_y     = 20;
        } else {
            st->redraw_ui      = 1u;
        }
    } else if (st->kind == (sn_u8)SN_ENDING_TRUE) {
        if (next_phase == (sn_u8)SN_TEND_SPACE_SPARKLE) {
            st->bgm_request    = SN_BGM_ENDING_DAYS;
            st->char_vis       = 1u;
            st->char_pose      = SN_END_POSE_SUPER_HOVER;
            st->char_x         = 80;
            st->char_y         = 44;
            st->sparkle_vis    = 0u;
            st->sparkle_x      = 80;
            st->sparkle_y      = 44;
        } else if (next_phase == (sn_u8)SN_TEND_FEW_DAYS_CARD) {
            /* Clean black card with retail A_FEW_DAYS_LATER_EN on SCR1 */
        } else if (next_phase == (sn_u8)SN_TEND_TORNADO_FLYBY) {
            st->sky_scroll_y   = 136u;
            st->cloud_scroll_x = 0u;
            st->cloud_scroll_y = 0u;
            st->tornado_vis    = 1u;
            st->tornado_x      = 196;
            st->tornado_y      = 64;
            st->fg_cloud_vis   = 1u;
            st->fg_cloud_x     = 180;
            st->fg_cloud_y     = 22;
        } else if (next_phase == (sn_u8)SN_TEND_ART_A0) {
            st->bgm_request    = SN_BGM_STAFF_CREDITS;
        } else if (next_phase == (sn_u8)SN_TEND_FINALE) {
            st->redraw_ui      = 1u;
        }
    }
}

void sn_ending_start(SnEndingState *st, sn_u8 kind, sn_u8 active_char, sn_u8 emeralds_mask) {
    sn_u8 c = (active_char < (sn_u8)SN_CHAR_COUNT) ? active_char : (sn_u8)SN_CHAR_SONIC;
    if (!st) {
        return;
    }
    st->kind           = (kind == (sn_u8)SN_ENDING_TRUE) ? (sn_u8)SN_ENDING_TRUE : (sn_u8)SN_ENDING_NORMAL;
    st->phase          = 0u;
    st->active_char    = c;
    st->pilot_char     = sn_ending_pilot_for_char(c);
    st->emeralds_mask  = (sn_u8)(emeralds_mask & SN_EMERALD_ALL_MASK);
    st->done           = 0u;
    st->phase_changed  = 0u;
    st->bgm_request    = SN_BGM_NONE;
    st->redraw_ui      = 0u;
    st->blink_on       = 1u;
    st->phase_timer    = 0u;
    st->total_timer    = 0u;
    st->sky_scroll_y   = 0u;
    st->cloud_scroll_x = 0u;
    st->cloud_scroll_y = 0u;
    st->tornado_frame  = 0u;
    st->tornado_x      = 80;
    st->tornado_y      = 72;
    st->char_pose      = SN_END_POSE_FALL0;
    st->char_x         = 80;
    st->char_y         = 40;
    st->sparkle_frame  = 0u;
    st->sparkle_x      = 80;
    st->sparkle_y      = 44;
    st->fg_cloud_x     = 176;
    st->fg_cloud_y     = 22;

    if (st->kind == (sn_u8)SN_ENDING_TRUE) {
        sn_scene_play(SN_SCENE_TRUE_ENDING);
        ending_enter_phase(st, (sn_u8)SN_TEND_SPACE_SPARKLE);
    } else {
        sn_scene_play(SN_SCENE_FINAL_ZONE_CLEAR);
        ending_enter_phase(st, (sn_u8)SN_NEND_FALLING);
    }
}

static void step_normal_falling(SnEndingState *st, sn_u8 pressed) {
    sn_u16 t = st->phase_timer;
    sn_s8 wobble;

    if (t >= SN_END_SKIP_GUARD_FRAMES && (pressed & SN_IN_OPTION)) {
        ending_enter_phase(st, (sn_u8)SN_NEND_SWOOP_CATCH);
        return;
    }
    if (t >= 180u) {
        ending_enter_phase(st, (sn_u8)SN_NEND_SWOOP_CATCH);
        return;
    }

    /* Smooth vertical descent through space -> clouds -> bright blue sky */
    if (st->sky_scroll_y < 136u) {
        sn_u16 ny = (sn_u16)st->sky_scroll_y + 1u;
        if (ny > 136u) ny = 136u;
        st->sky_scroll_y = (sn_u8)ny;
    }
    st->cloud_scroll_y = (sn_u8)(st->cloud_scroll_y + 3u);
    st->cloud_scroll_x = (sn_u8)(st->cloud_scroll_x + 1u);

    wobble = k_bob_wave[(t >> 2) & 15u];
    st->char_vis  = 1u;
    st->char_pose = ((t >> 3) & 1u) ? SN_END_POSE_FALL1 : SN_END_POSE_FALL0;
    st->char_x    = (sn_s16)(80 + wobble);
    if (t < 64u) {
        st->char_y = (sn_s16)(18 + (sn_s16)(t >> 1));
    } else {
        st->char_y = (sn_s16)(50 + (k_bob_wave[(t >> 3) & 15u] >> 1));
    }
}

static void step_normal_swoop_catch(SnEndingState *st, sn_u8 pressed) {
    sn_u16 t = st->phase_timer;
    sn_s16 tx;
    sn_s16 ty;

    if (t >= SN_END_SKIP_GUARD_FRAMES && (pressed & SN_IN_OPTION)) {
        ending_enter_phase(st, (sn_u8)SN_NEND_FLYBY);
        return;
    }
    if (t >= 140u) {
        ending_enter_phase(st, (sn_u8)SN_NEND_FLYBY);
        return;
    }

    st->cloud_scroll_x = (sn_u8)(st->cloud_scroll_x - 2u);
    st->tornado_vis    = 1u;
    st->tornado_frame  = (sn_u8)((t >> 1) & 1u);

    /* Tornado swoops in from right (196 -> 84) and lifts slightly (92 -> 72) */
    if (t < 80u) {
        sn_s16 dx = (sn_s16)((t * 112u) / 80u);
        sn_s16 dy = (sn_s16)((t * 20u) / 80u);
        tx = (sn_s16)(196 - dx);
        ty = (sn_s16)(92 - dy);
    } else {
        tx = 84;
        ty = (sn_s16)(72 + (k_bob_wave[(t >> 2) & 15u] >> 1));
    }
    st->tornado_x = tx;
    st->tornado_y = ty;

    /* Character lands onto the Tornado wing once Tornado arrives beneath (t >= 76) */
    st->char_vis = 1u;
    if (t < 76u) {
        st->char_pose = ((t >> 3) & 1u) ? SN_END_POSE_FALL1 : SN_END_POSE_FALL0;
        st->char_x    = 80;
        st->char_y    = (sn_s16)(50 + (k_bob_wave[(t >> 3) & 15u] >> 1));
    } else {
        st->char_pose = SN_END_POSE_WING;
        st->char_x    = (sn_s16)(tx - 14);
        st->char_y    = (sn_s16)(ty - 12);
    }

    st->fg_cloud_vis = 1u;
    st->fg_cloud_x   = (sn_s16)(st->fg_cloud_x + 3);
    if (st->fg_cloud_x > 192) {
        st->fg_cloud_x = -32;
        st->fg_cloud_y = (st->fg_cloud_y == 22) ? 98 : 22;
    }
}

static void step_normal_flyby(SnEndingState *st, sn_u8 pressed) {
    sn_u16 t = st->phase_timer;
    sn_s16 tx;
    sn_s16 ty;

    if (t >= SN_END_SKIP_GUARD_FRAMES && (pressed & SN_IN_OPTION)) {
        ending_enter_phase(st, (sn_u8)SN_NEND_EMERALDS);
        return;
    }
    if (t >= 220u) {
        ending_enter_phase(st, (sn_u8)SN_NEND_EMERALDS);
        return;
    }

    st->cloud_scroll_x = (sn_u8)(st->cloud_scroll_x - 3u);
    st->tornado_vis    = 1u;
    st->tornado_frame  = (sn_u8)((t >> 1) & 1u);

    /* Cruise at center then fly cleanly off left side of screen */
    if (t < 150u) {
        tx = 84;
    } else {
        tx = (sn_s16)(84 - (sn_s16)((t - 150u) * 2u));
    }
    ty = (sn_s16)(72 + k_bob_wave[(t >> 2) & 15u]);

    st->tornado_x = tx;
    st->tornado_y = ty;
    st->char_vis  = 1u;
    st->char_pose = SN_END_POSE_WING;
    st->char_x    = (sn_s16)(tx - 14);
    st->char_y    = (sn_s16)(ty - 12);

    st->fg_cloud_vis = 1u;
    st->fg_cloud_x   = (sn_s16)(st->fg_cloud_x + 4);
    if (st->fg_cloud_x > 192) {
        st->fg_cloud_x = -32;
        st->fg_cloud_y = (st->fg_cloud_y == 20) ? 100 : 20;
    }
}

static void step_true_space_sparkle(SnEndingState *st, sn_u8 pressed) {
    sn_u16 t = st->phase_timer;

    if (t >= SN_END_SKIP_GUARD_FRAMES && (pressed & SN_IN_OPTION)) {
        ending_enter_phase(st, (sn_u8)SN_TEND_FEW_DAYS_CARD);
        return;
    }
    if (t >= 220u) {
        ending_enter_phase(st, (sn_u8)SN_TEND_FEW_DAYS_CARD);
        return;
    }

    /* Super Sonic shimmers above Earth (0..134), flashes into Sparkle B (104..175), vanishes */
    st->char_pose = SN_END_POSE_SUPER_HOVER;
    st->char_x    = 80;
    st->char_y    = (sn_s16)(44 + (k_bob_wave[(t >> 3) & 15u] >> 1));
    if (t < 104u) {
        st->char_vis = 1u;
    } else if (t < 136u) {
        st->char_vis = (sn_u8)(((t >> 1) & 1u) == 0u);
    } else {
        st->char_vis = 0u;
    }

    st->sparkle_x = 80;
    st->sparkle_y = 44;
    if (t >= 104u && t < 176u) {
        sn_u16 dt = (sn_u16)(t - 104u);
        sn_u8 sf;
        st->sparkle_vis = 1u;
        if (dt < 18u)      sf = 3u; /* small core */
        else if (dt < 36u) sf = 1u; /* four-point star */
        else if (dt < 54u) sf = 2u; /* full starburst */
        else               sf = 0u; /* bright orb flash */
        st->sparkle_frame = sf;
    } else {
        st->sparkle_vis = 0u;
    }
}

static void step_true_few_days(SnEndingState *st, sn_u8 pressed) {
    sn_u16 t = st->phase_timer;
    if (t >= SN_END_SKIP_GUARD_FRAMES && (pressed & SN_IN_OPTION)) {
        ending_enter_phase(st, (sn_u8)SN_TEND_TORNADO_FLYBY);
        return;
    }
    if (t >= 150u) {
        ending_enter_phase(st, (sn_u8)SN_TEND_TORNADO_FLYBY);
        return;
    }
}

static void step_true_tornado_flyby(SnEndingState *st, sn_u8 pressed) {
    sn_u16 t = st->phase_timer;
    sn_s16 tx;
    sn_s16 ty;

    if (t >= SN_END_SKIP_GUARD_FRAMES && (pressed & SN_IN_OPTION)) {
        ending_enter_phase(st, (sn_u8)SN_TEND_ART_A0);
        return;
    }
    if (t >= 240u) {
        ending_enter_phase(st, (sn_u8)SN_TEND_ART_A0);
        return;
    }

    st->cloud_scroll_x = (sn_u8)(st->cloud_scroll_x - 3u);
    st->tornado_vis    = 1u;
    st->tornado_frame  = (sn_u8)((t >> 1) & 1u);

    /* Tornado glides in from right (196 -> 80), cruises, then flies off left (-48) */
    if (t < 64u) {
        tx = (sn_s16)(196 - (sn_s16)((t * 116u) / 64u));
    } else if (t < 176u) {
        tx = 80;
    } else {
        tx = (sn_s16)(80 - (sn_s16)((t - 176u) * 2u));
    }
    ty = (sn_s16)(64 + k_bob_wave[(t >> 2) & 15u]);

    st->tornado_x = tx;
    st->tornado_y = ty;
    st->char_vis  = 0u; /* Pilot only inside cockpit */

    st->fg_cloud_vis = 1u;
    st->fg_cloud_x   = (sn_s16)(st->fg_cloud_x + 4);
    if (st->fg_cloud_x > 192) {
        st->fg_cloud_x = -32;
        st->fg_cloud_y = (st->fg_cloud_y == 22) ? 98 : 22;
    }
}

static void step_true_art_slide(SnEndingState *st, sn_u8 pressed, sn_u16 dur, sn_u8 next_phase) {
    sn_u16 t = st->phase_timer;
    if (t >= SN_END_SKIP_GUARD_FRAMES && (pressed & SN_IN_OPTION)) {
        ending_enter_phase(st, next_phase);
        return;
    }
    if (t >= dur) {
        ending_enter_phase(st, next_phase);
        return;
    }
}

static void step_interactive_finale(SnEndingState *st, sn_u8 pressed) {
    sn_u8 new_blink = (sn_u8)((st->phase_timer & 63u) < 48u ? 1u : 0u);
    if (new_blink != st->blink_on) {
        st->blink_on  = new_blink;
        st->redraw_ui = 1u;
    }
    if (st->phase_timer >= SN_END_FINALE_LOCK_FRAMES &&
        (pressed & (SN_IN_B | SN_IN_A | SN_IN_OPTION))) {
        st->done = 1u;
    }
}

void sn_ending_step(SnEndingState *st, sn_u8 pressed) {
    sn_u8 cur_phase;
    if (!st || st->done || st->kind == (sn_u8)SN_ENDING_NONE) {
        return;
    }

    st->phase_changed = 0u;
    st->bgm_request   = SN_BGM_NONE;
    st->redraw_ui     = 0u;
    st->phase_timer++;
    st->total_timer++;
    cur_phase = st->phase;

    if (st->kind == (sn_u8)SN_ENDING_NORMAL) {
        if (cur_phase == (sn_u8)SN_NEND_FALLING) {
            step_normal_falling(st, pressed);
            return;
        } else if (cur_phase == (sn_u8)SN_NEND_SWOOP_CATCH) {
            step_normal_swoop_catch(st, pressed);
            return;
        } else if (cur_phase == (sn_u8)SN_NEND_FLYBY) {
            step_normal_flyby(st, pressed);
            return;
        } else {
            step_interactive_finale(st, pressed);
            return;
        }
    }

    if (cur_phase == (sn_u8)SN_TEND_SPACE_SPARKLE) {
        step_true_space_sparkle(st, pressed);
        return;
    } else if (cur_phase == (sn_u8)SN_TEND_FEW_DAYS_CARD) {
        step_true_few_days(st, pressed);
        return;
    } else if (cur_phase == (sn_u8)SN_TEND_TORNADO_FLYBY) {
        step_true_tornado_flyby(st, pressed);
        return;
    } else if (cur_phase == (sn_u8)SN_TEND_ART_A0) {
        step_true_art_slide(st, pressed, 180u, (sn_u8)SN_TEND_ART_A1);
        return;
    } else if (cur_phase == (sn_u8)SN_TEND_ART_A1) {
        step_true_art_slide(st, pressed, 180u, (sn_u8)SN_TEND_ART_B_SEPIA);
        return;
    } else if (cur_phase == (sn_u8)SN_TEND_ART_B_SEPIA) {
        step_true_art_slide(st, pressed, 120u, (sn_u8)SN_TEND_FINALE);
        return;
    } else {
        step_interactive_finale(st, pressed);
        return;
    }
}
