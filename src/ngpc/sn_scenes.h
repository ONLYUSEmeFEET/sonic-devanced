#ifndef SN_SCENES_H
#define SN_SCENES_H

#include "../core/sn_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Cutscene slot hooks (DV-008+), Moon Zone unlock gate, and character-parameterized
 * Sonic Advance 1 Normal Ending and True Ending cutscene state machine.
 *
 * Non-ending inter-act cutscene slots remain marked PROTOTYPE_STUB no-ops until built.
 * SN_SCENE_FINAL_ZONE_CLEAR (Normal Ending) and SN_SCENE_TRUE_ENDING (True Ending)
 * drive the portable SnEndingState state machine parameterized by active_char (0..3).
 */

#define SN_FINAL_ZONE_CLEAR_BIT 0x40u /* Zone 7 (final zone) cleared in zones_cleared_hi */

typedef enum SnSceneId {
    SN_SCENE_NONE = 0,
    SN_SCENE_INTRO,
    SN_SCENE_Z1_A1_TO_A2,
    SN_SCENE_Z1_BOSS_CLEAR,
    SN_SCENE_Z2_A1_TO_A2,
    SN_SCENE_Z2_BOSS_CLEAR,
    SN_SCENE_Z3_A1_TO_A2,
    SN_SCENE_Z3_BOSS_CLEAR,
    SN_SCENE_Z4_A1_TO_A2,
    SN_SCENE_Z4_BOSS_CLEAR,
    SN_SCENE_Z5_A1_TO_A2,
    SN_SCENE_Z5_BOSS_CLEAR,
    SN_SCENE_Z6_A1_TO_A2,
    SN_SCENE_Z6_BOSS_CLEAR,
    SN_SCENE_FINAL_ZONE_CLEAR,
    SN_SCENE_MOON_ZONE_ENTER,
    SN_SCENE_TRUE_ENDING,
    SN_SCENE_COUNT
} SnSceneId;

typedef enum SnEndingKind {
    SN_ENDING_NONE = 0,
    SN_ENDING_NORMAL = 1,
    SN_ENDING_TRUE = 2
} SnEndingKind;

/* Normal Ending phases (after X-Zone with < 7 Chaos Emeralds) */
typedef enum SnNormalEndPhase {
    SN_NEND_FALLING = 0,     /* Character falling from space through clouds */
    SN_NEND_SWOOP_CATCH = 1, /* Pilot swoops in on Tornado and catches character */
    SN_NEND_FLYBY = 2,       /* Character stands on Tornado wing across sky */
    SN_NEND_EMERALDS = 3     /* COLLECT ALL 7 CHAOS EMERALDS prompt screen */
} SnNormalEndPhase;

/* True Ending phases (after The Moon Zone with all 7 Chaos Emeralds) */
typedef enum SnTrueEndPhase {
    SN_TEND_SPACE_SPARKLE = 0, /* Super form shimmers and vanishes over Earth */
    SN_TEND_FEW_DAYS_CARD = 1, /* Retail "A few days later" title card */
    SN_TEND_TORNADO_FLYBY = 2, /* Pilot flying Tornado through drifting clouds */
    SN_TEND_ART_A0 = 3,        /* Full-screen SA1 ART_A v0 (Tornado + sparkle) */
    SN_TEND_ART_A1 = 4,        /* Full-screen SA1 ART_A v1 (Tails waving) */
    SN_TEND_ART_B_SEPIA = 5,   /* Full-screen SA1 ART_B v0 (sepia eye) */
    SN_TEND_FINALE = 6         /* Full-color SA1 ART_B v1 + CONGRATULATIONS / THE END */
} SnTrueEndPhase;

/* Character sprite pose selector for ending renderer */
#define SN_END_POSE_FALL0       0u
#define SN_END_POSE_FALL1       1u
#define SN_END_POSE_WING        2u
#define SN_END_POSE_SUPER_HOVER 3u

#define SN_END_FINALE_LOCK_FRAMES 45u
#define SN_END_SKIP_GUARD_FRAMES  15u

typedef struct SnEndingState {
    sn_u8  kind;           /* SnEndingKind */
    sn_u8  phase;          /* SnNormalEndPhase or SnTrueEndPhase */
    sn_u8  active_char;    /* 0=Sonic, 1=Tails, 2=Knuckles, 3=Amy */
    sn_u8  pilot_char;     /* 1=Tails when Sonic active, else 0=Sonic (SA1 0x68B3F8) */
    sn_u8  emeralds_mask;  /* 7-bit Chaos Emerald mask for Normal Ending prompt */
    sn_u8  done;           /* 1 once user exits finale card -> return to Title */
    sn_u8  phase_changed;  /* 1 on the exact frame a phase begins */
    sn_u8  bgm_request;    /* non-zero SN_BGM_* cue on transition frame, else 0 */
    sn_u8  redraw_ui;      /* 1 when finale SCR2 card needs (re)draw (e.g. blink) */
    sn_u8  blink_on;       /* blinking prompt state */
    sn_u16 phase_timer;    /* frames elapsed in current phase */
    sn_u16 total_timer;    /* total frames elapsed in ending */

    /* Deterministic scroll & sprite animation outputs (160x120 LetterBox space) */
    sn_u8  sky_scroll_y;
    sn_u8  cloud_scroll_x;
    sn_u8  cloud_scroll_y;
    sn_u8  tornado_vis;
    sn_u8  tornado_frame;
    sn_s16 tornado_x;
    sn_s16 tornado_y;
    sn_u8  char_vis;
    sn_u8  char_pose;
    sn_s16 char_x;
    sn_s16 char_y;
    sn_u8  sparkle_vis;
    sn_u8  sparkle_frame;
    sn_s16 sparkle_x;
    sn_s16 sparkle_y;
    sn_u8  fg_cloud_vis;
    sn_s16 fg_cloud_x;
    sn_s16 fg_cloud_y;
} SnEndingState;

/* Map a cleared act index to its inter-act or post-boss cutscene slot. */
SnSceneId sn_scene_for_act_clear(sn_u8 act_index);

/* Invoke a cutscene slot hook. */
void sn_scene_play(SnSceneId id);

/* Moon Zone unlock gate: returns 1 if all 7 emeralds + final zone cleared. */
sn_u8 sn_moon_zone_is_unlocked(sn_u8 emeralds_mask, sn_u8 zones_cleared_hi);

/* Enter Moon Zone hook if unlocked; returns 1 if triggered, else 0. */
sn_u8 sn_moon_zone_try_enter(sn_u8 emeralds_mask, sn_u8 zones_cleared_hi);

/* Character-parameterized SA1 Normal & True Ending state machine. */
void  sn_ending_start(SnEndingState *st, sn_u8 kind, sn_u8 active_char, sn_u8 emeralds_mask);
void  sn_ending_step(SnEndingState *st, sn_u8 pressed);
sn_u8 sn_ending_pilot_for_char(sn_u8 active_char);
sn_u8 sn_ending_char_spr_base(sn_u8 active_char);
const char *sn_ending_char_name(sn_u8 active_char);

/* Observability helpers for host unit tests. */
void      sn_scene_reset_stats(void);
SnSceneId sn_scene_last_played(void);
sn_u16    sn_scene_play_count(void);

#ifdef __cplusplus
}
#endif

#endif /* SN_SCENES_H */
