#ifndef SN_PLAYER_H
#define SN_PLAYER_H

#include "sn_types.h"
#include "sn_terrain.h"
#include "sn_camera.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Raw NGPC HW_JOYPAD bitmask */
#define SN_IN_UP     0x01u
#define SN_IN_DOWN   0x02u
#define SN_IN_LEFT   0x04u
#define SN_IN_RIGHT  0x08u
#define SN_IN_A      0x10u  /* Physical left button on NGPC (default: Attack/Somersault/Insta-Shield) */
#define SN_IN_B      0x20u  /* Physical right button on NGPC (default: Jump/Air-Dash/Spindash) */
#define SN_IN_OPTION 0x40u  /* Pause */

/* Animation frame indices into NGHZ1 Sonic sprite table (67 verified frames) */
#define SN_FRAME_IDLE          0u
#define SN_FRAME_WALK0         1u   /* 1..8: full 8-frame retail Walk */
#define SN_FRAME_RUN0          9u   /* 9..12: 4-frame retail Run */
#define SN_FRAME_SPIN0         13u  /* 13..16: 4-frame retail Spin */
#define SN_FRAME_WALL_RUN0     17u  /* 17..20: 4-frame 90-deg CCW wall run for loops */
#define SN_FRAME_PEELOUT0      21u  /* 21..24: 4-frame top-speed figure-8 peel-out run */
#define SN_FRAME_IDLE_EXCL     25u  /* impatient idle '!' alert */
#define SN_FRAME_IDLE_TAP0     26u  /* impatient idle foot tap 0 */
#define SN_FRAME_IDLE_TAP1     27u  /* impatient idle foot tap 1 */
#define SN_FRAME_CROUCH        28u
#define SN_FRAME_LOOKUP        29u
#define SN_FRAME_SPINDASH      30u
#define SN_FRAME_SPINDASH1     31u
#define SN_FRAME_SOMERSAULT    32u
#define SN_FRAME_SOMERSAULT1   33u
#define SN_FRAME_SLIDE         34u
#define SN_FRAME_SLIDE1        35u
#define SN_FRAME_AIRDASH       36u
#define SN_FRAME_AIRDASH1      37u
#define SN_FRAME_INSTASHIELD   38u
#define SN_FRAME_INSTASHIELD1  39u
#define SN_FRAME_SKID          40u
#define SN_FRAME_SKID1         41u
#define SN_FRAME_SPRING_UP0    42u
#define SN_FRAME_SPRING_UP1    43u
#define SN_FRAME_SPRING_FLIP0  44u  /* 44..47: 4-frame mid-air spring/ramp flip */
#define SN_FRAME_SPRING_SPIN0  48u  /* 48..51: 4-frame 360-deg spring twirl */
#define SN_FRAME_AIR_FALL0     52u
#define SN_FRAME_AIR_FALL1     53u
#define SN_FRAME_GRIND         54u
#define SN_FRAME_GRIND1        55u
#define SN_FRAME_BALANCE_FWD0  56u
#define SN_FRAME_BALANCE_FWD1  57u
#define SN_FRAME_BALANCE_BWD0  58u
#define SN_FRAME_BALANCE_BWD1  59u
#define SN_FRAME_PUSH0         60u
#define SN_FRAME_PUSH1         61u
#define SN_FRAME_HURT0         62u
#define SN_FRAME_HURT1         63u
#define SN_FRAME_VICTORY0      64u
#define SN_FRAME_VICTORY1      65u
#define SN_FRAME_DEATH         66u
#define SN_FRAME_HANG0         67u  /* retail CHARSTATE_38 arms-up hang (Hook Rail/Swing/Crane) */
#define SN_FRAME_HANG1         68u  /* retail arms-up hang sway */
#define SN_FRAME_SUPER_FLY0    69u  /* 69..72: 4-frame Super Sonic space flight idle */
#define SN_FRAME_SUPER_FAST0   73u  /* 73..76: 4-frame Super Sonic boost/forward flight */
#define SN_FRAME_SUPER_HURT    77u  /* Super Sonic hurt knockback */
#define SN_FRAME_SUPER_TRANS0  78u  /* Super Sonic transform/victory pose 0 */
#define SN_FRAME_SUPER_TRANS1  79u  /* Super Sonic transform/victory pose 1 */
#define SN_FRAME_VICTORY_SPIN0 80u  /* SA1 aid 22 victory spin-in 0..5 (80..85) */
#define SN_FRAME_VICTORY_SPIN1 81u
#define SN_FRAME_VICTORY_SPIN2 82u
#define SN_FRAME_VICTORY_SPIN3 83u
#define SN_FRAME_VICTORY_SPIN4 84u
#define SN_FRAME_VICTORY_SPIN5 85u

/* Sonic standing idle animation frames (SA1 aid 0, indices 86..97 in g_nghz1_sonic_*).
 * Frame 0 (SN_FRAME_IDLE) is oam 0; 86..92 are bounce oam 1..7, 93..94 are eye blink
 * oam 8..9, and 95..97 are heel tap oam 10..12. */
#define SN_SFRAME_IDLE1        86u
#define SN_SFRAME_IDLE2        87u
#define SN_SFRAME_IDLE3        88u
#define SN_SFRAME_IDLE4        89u
#define SN_SFRAME_IDLE5        90u
#define SN_SFRAME_IDLE6        91u
#define SN_SFRAME_IDLE7        92u
#define SN_SFRAME_IDLE8        93u
#define SN_SFRAME_IDLE9        94u
#define SN_SFRAME_IDLE10       95u
#define SN_SFRAME_IDLE11       96u
#define SN_SFRAME_IDLE12       97u
/* Retail SA1 HalfPipe wall-run frames (aid 36 v0/v1/v2 x 8 -> 98..121) */
#define SN_SFRAME_HP_INIT0     98u
#define SN_SFRAME_HP_TOWALL0   106u
#define SN_SFRAME_HP_ONWALL0   114u

/* Character IDs (mirrors SnCharId in sn_menu_flow.h) */
#define SN_CHAR_ID_SONIC       0u
#define SN_CHAR_ID_TAILS       1u
#define SN_CHAR_ID_KNUCKLES    2u
#define SN_CHAR_ID_AMY         3u

/* Knuckles animation frame indices into g_knux_* sprite table (103 verified frames).
 * Indices 0..31, 40..68, and 80..85 match SN_FRAME_* for shared animations. */
#define SN_KFRAME_PUNCH1_0     32u
#define SN_KFRAME_PUNCH1_1     33u
#define SN_KFRAME_PUNCH1_2     34u
#define SN_KFRAME_PUNCH2_0     35u
#define SN_KFRAME_PUNCH2_1     36u
#define SN_KFRAME_PUNCH2_2     37u
#define SN_KFRAME_UPPERCUT0    38u
#define SN_KFRAME_UPPERCUT1    39u
#define SN_KFRAME_GLIDE0       69u
#define SN_KFRAME_GLIDE1       70u
#define SN_KFRAME_GLIDE_TURN0  71u
#define SN_KFRAME_GLIDE_TURN1  72u
#define SN_KFRAME_GLIDE_TURN2  73u
#define SN_KFRAME_GLIDE_TURN3  74u
#define SN_KFRAME_GLIDE_SLIDE0 75u
#define SN_KFRAME_GLIDE_SLIDE1 76u
#define SN_KFRAME_GLIDE_DROP0  77u
#define SN_KFRAME_GLIDE_DROP1  78u
#define SN_KFRAME_GLIDE_LAND   79u
#define SN_KFRAME_WALL_GRAB    86u
#define SN_KFRAME_CLIMB0       87u
#define SN_KFRAME_CLIMB1       88u
#define SN_KFRAME_CLIMB2       89u
#define SN_KFRAME_CLIMB3       90u
#define SN_KFRAME_LEDGE0       91u
#define SN_KFRAME_LEDGE1       92u
#define SN_KFRAME_SWIM0        93u
#define SN_KFRAME_SWIM1        94u
#define SN_KFRAME_FLOAT0       95u
#define SN_KFRAME_FLOAT1       96u
#define SN_KFRAME_IDLE1        97u
#define SN_KFRAME_IDLE2        98u
#define SN_KFRAME_IDLE3        99u
#define SN_KFRAME_IDLE4        100u
#define SN_KFRAME_UPPERCUT2    101u
#define SN_KFRAME_UPPERCUT3    102u
/* Retail SA1 HalfPipe wall-run frames (aid 235 v0/v1/v2 x 8 -> 103..126) */
#define SN_KFRAME_HP_INIT0     103u
#define SN_KFRAME_HP_TOWALL0   111u
#define SN_KFRAME_HP_ONWALL0   119u

/* Tails animation frame indices into g_tails_* sprite table (105 verified frames).
 * Indices 0..31, 40..68, and 80..85 match SN_FRAME_* for shared animations. */
#define SN_TFRAME_SWIPE0       32u
#define SN_TFRAME_SWIPE1       33u
#define SN_TFRAME_SWIPE2       34u
#define SN_TFRAME_SWIPE3       35u
#define SN_TFRAME_SWIPE4       36u
#define SN_TFRAME_SWIPE5       37u
#define SN_TFRAME_SWIPE6       38u
#define SN_TFRAME_SWIPE7       39u
#define SN_TFRAME_FLY0         69u
#define SN_TFRAME_FLY1         70u
#define SN_TFRAME_FLY2         71u
#define SN_TFRAME_FLY3         72u
#define SN_TFRAME_FLY_TURN0    73u
#define SN_TFRAME_FLY_TURN1    74u
#define SN_TFRAME_FLY_TIRED0   75u
#define SN_TFRAME_FLY_TIRED1   76u
#define SN_TFRAME_FLY_TIRED2   77u
#define SN_TFRAME_FLY_TIRED3   78u
#define SN_TFRAME_SWIPE8       79u
#define SN_TFRAME_SWIM0        86u
#define SN_TFRAME_SWIM1        87u
#define SN_TFRAME_SWIM2        88u
#define SN_TFRAME_SWIM3        89u
#define SN_TFRAME_SWIM_TURN0   90u
#define SN_TFRAME_SWIM_TURN1   91u
#define SN_TFRAME_SWIM_TIRED0  92u
#define SN_TFRAME_SWIM_TIRED1  93u
#define SN_TFRAME_SWIM_TIRED2  94u
#define SN_TFRAME_SWIM_TIRED3  95u
#define SN_TFRAME_IDLE1        96u
#define SN_TFRAME_IDLE2        97u
#define SN_TFRAME_IDLE3        98u
#define SN_TFRAME_IDLE4        99u
#define SN_TFRAME_IDLE5        100u
#define SN_TFRAME_IDLE6        101u
#define SN_TFRAME_IDLE7        102u
#define SN_TFRAME_IDLE_BLINK0  103u
#define SN_TFRAME_IDLE_BLINK1  104u
/* Retail SA1 HalfPipe wall-run frames (aid 135 v0/v1/v2 x 8 -> 105..128) */
#define SN_TFRAME_HP_INIT0     105u
#define SN_TFRAME_HP_TOWALL0   113u
#define SN_TFRAME_HP_ONWALL0   121u

/* Amy animation frame indices into g_amy_* sprite table (116 verified frames).
 * Indices 0..31, 40..68, and 80..85 match SN_FRAME_* for shared animations. */
#define SN_AFRAME_HAMMER1_0    32u
#define SN_AFRAME_HAMMER1_1    33u
#define SN_AFRAME_HAMMER1_2    34u
#define SN_AFRAME_HAMMER1_3    35u
#define SN_AFRAME_HAMMER1_4    36u
#define SN_AFRAME_HAMMER1_5    37u
#define SN_AFRAME_HAMMER1_6    38u
#define SN_AFRAME_HAMMER1_7    39u
#define SN_AFRAME_JUMP_UP0     69u
#define SN_AFRAME_JUMP_UP1     70u
#define SN_AFRAME_JUMP_UP2     71u
#define SN_AFRAME_JUMP_APEX0   72u
#define SN_AFRAME_JUMP_APEX1   73u
#define SN_AFRAME_HJUMP0       74u
#define SN_AFRAME_HJUMP1       75u
#define SN_AFRAME_HJUMP2       76u
#define SN_AFRAME_HJUMP3       77u
#define SN_AFRAME_HJUMP4       78u
#define SN_AFRAME_HJUMP5       79u
#define SN_AFRAME_HAMMER2_0    86u
#define SN_AFRAME_HAMMER2_1    87u
#define SN_AFRAME_HAMMER2_2    88u
#define SN_AFRAME_HAMMER2_3    89u
#define SN_AFRAME_HAMMER2_4    90u
#define SN_AFRAME_HAMMER2_5    91u
#define SN_AFRAME_GSTEP0       92u
#define SN_AFRAME_GSTEP1       93u
#define SN_AFRAME_GSTEP2       94u
#define SN_AFRAME_STEP_SLIDE0  95u
#define SN_AFRAME_STEP_SLIDE1  96u
#define SN_AFRAME_STEP_SLIDE2  97u
#define SN_AFRAME_STEP_SKID0   98u
#define SN_AFRAME_STEP_SKID1   99u
#define SN_AFRAME_STEP_SKID2   100u
#define SN_AFRAME_AIR_HAMMER0  101u
#define SN_AFRAME_AIR_HAMMER1  102u
#define SN_AFRAME_AIR_HAMMER2  103u
#define SN_AFRAME_AIR_HAMMER3  104u
#define SN_AFRAME_AIR_HAMMER4  105u
#define SN_AFRAME_AIR_SWIRL0   106u
#define SN_AFRAME_AIR_SWIRL1   107u
#define SN_AFRAME_AIR_SWIRL2   108u
#define SN_AFRAME_AIR_SWIRL3   109u
#define SN_AFRAME_IDLE1        110u
#define SN_AFRAME_IDLE2        111u
#define SN_AFRAME_IDLE3        112u
#define SN_AFRAME_IDLE4        113u
#define SN_AFRAME_IDLE_BLINK0  114u
#define SN_AFRAME_IDLE_BLINK1  115u
#define SN_AFRAME_IDLE_TUCK    116u
#define SN_AFRAME_IDLE_OPEN    117u
#define SN_AFRAME_IDLE_WIDE    118u
#define SN_AFRAME_IDLE_BLINK2  119u
/* Retail SA1 HalfPipe wall-run frames (aid 334 v0/v1/v2 x 8 -> 120..143) */
#define SN_AFRAME_HP_INIT0     120u
#define SN_AFRAME_HP_TOWALL0   128u
#define SN_AFRAME_HP_ONWALL0   136u

/* Shield types */
#define SN_SHIELD_NONE      0u
#define SN_SHIELD_NORMAL    1u
#define SN_SHIELD_MAGNETIC  2u

/* Attack sub-states */
#define SN_ATK_NONE          0u
#define SN_ATK_SOMERSAULT    1u
#define SN_ATK_INSTASHIELD   2u
#define SN_ATK_SLIDE         3u
#define SN_ATK_AIRDASH       4u
#define SN_ATK_ROLL          5u
#define SN_ATK_KNUX_PUNCH1   6u
#define SN_ATK_KNUX_PUNCH2   7u
#define SN_ATK_KNUX_UPPERCUT 8u
#define SN_ATK_TAILS_SWIPE      9u
#define SN_ATK_AMY_HAMMER1     10u
#define SN_ATK_AMY_HAMMER2     11u
#define SN_ATK_AMY_AIR_HAMMER  12u
#define SN_ATK_AMY_AIR_SWIRL   13u
#define SN_ATK_AMY_STEP_SLIDE  14u
#define SN_ATK_AMY_STEP_SKID   15u

/* Amy airborne movement modes (mirrors SA1 MOVESTATE_2000000 / MOVESTATE_4000000) */
#define SN_AMY_AIR_NONE        0u
#define SN_AMY_AIR_HAMMER_JUMP 1u
#define SN_AMY_AIR_GSTEP       2u

/* Knuckles mid-air/wall/swim ability states (mirrors SA1 Player.unk61) */
#define SN_KNUX_NONE        0u
#define SN_KNUX_GLIDE       1u
#define SN_KNUX_GLIDE_DROP  2u
#define SN_KNUX_GLIDE_SLIDE 3u
#define SN_KNUX_CLIMB       4u
#define SN_KNUX_LEDGE_1     5u
#define SN_KNUX_LEDGE_2     6u
#define SN_KNUX_LAND_REC    7u
#define SN_KNUX_FLOAT       9u

/* DV-001: Act-end ring-check Chaos Emerald threshold (non-boss acts only). */
#define SN_EMERALD_RING_REQ 50u
#define SN_EMERALD_ALL_MASK 0x7Fu

/* SA1 gStageFlags bitmasks */
#define SN_STG_ACT_START      0x0001u /* Timer paused (act clear, Egg Rocket sep, boss clear) */
#define SN_STG_TIMER_REVERSED 0x0040u /* Egg Rocket 5:00 countdown timer */
#define SN_STG_GRAVITY_INV    0x0080u /* Cosmic Angel inverted gravity */

/* SA1 ScreenShake flag bitmasks (screen_shake.h) */
#define SN_SHAKE_RANDOM       0x10u
#define SN_SHAKE_HORIZ        0x40u
#define SN_SHAKE_VERT         0x80u

/* Virtual 240x160 camera & derived 160x120 NGPC LetterBox view (DV-002).
 * SN_VIEW_W / SN_VIEW_H come from sn_camera.h. */
#define SN_CAM_ANCHOR_RIGHT  SN_VIRT_CENTER_X
#define SN_CAM_ANCHOR_LEFT   SN_VIRT_CENTER_X
#define SN_CAM_ANCHOR_Y      (SN_VIRT_CENTER_Y + 4)

typedef struct SnPlayerState {
    sn_s32 qWorldX;         /* Q24.8 world X */
    sn_s32 qWorldY;         /* Q24.8 world Y */
    sn_s16 qSpeedAirX;      /* Q8.8 horizontal velocity */
    sn_s16 qSpeedAirY;      /* Q8.8 vertical velocity */
    sn_s16 qSpeedGround;    /* Q8.8 ground tangent speed */
    sn_u8  rotation;        /* 0..255 terrain slope angle */
    sn_u8  ground_mode;     /* 0=floor, 1=left wall, 2=ceiling, 3=right wall */
    sn_u8  layer;           /* 1 = map_back (spawn layer), 0 = map_front */
    sn_s8  off_x;           /* SA1 spriteOffsetX (default 6) */
    sn_s8  off_y;           /* SA1 spriteOffsetY (14 standing, 9 curled/spindash) */
    sn_u8  in_air;          /* 1 if airborne */
    sn_u8  jumping;         /* 1 ONLY on manual jump takeoff (guards variable jump-cut) */
    sn_u8  spring_state;    /* 0=none, 1=spring up, 2=spring twirl 4f, 3=spring/ramp flip 4f */
    sn_u8  on_platform;     /* 0=none, 1=entity platform (sn_entities), 2=boss platform (sn_boss_z3/z4) */
    sn_u8  pushing;         /* 1 while pressing against a solid wall */
    sn_u8  balancing;       /* 0=none, 1=forward edge balance, 2=backward edge balance */
    sn_u8  halfpipe_mode;   /* 1 while inside Act 1 halfpipe (SA1 MOVESTATE_8000) */
    sn_u8  halfpipe_stage;  /* 0=walk, 1=WALLRUN_INIT, 2=WALLRUN_TO_WALL, 3=WALLRUN_ON_WALL */
    sn_u8  ia_override;     /* 1 while an interactable owns player movement */
    sn_u8  cutscene_lock;   /* 1 while boss intro/cutscene ignores input (SA1 0x200000) */
    sn_u8  hanging;         /* 1 while hanging from Hook Rail / Swinging Hook / Crane */
    sn_u8  hidden;          /* 1 while behind FG pipe via IA 70 TOGGLE_VISIBILITY */
    sn_u8  last_pad_held;   /* pad_held snapshot for interactable controls */
    sn_u8  last_pad_pressed;/* pad_pressed snapshot for interactable controls */
    sn_u16 idle_timer;      /* stationary frames for idle impatience anim (SA1 TIME(0, 6) = 360f) */
    sn_u8  rolling;         /* 1 if curled/jumping/rolling */
    sn_u8  air_roll_lock;   /* 1 when SA1 MOVESTATE_FLIP_WITH_MOVE_DIR locks air X steering */
    sn_u8  spindashing;     /* 1 if charging spindash */
    sn_u8  facing_left;     /* 0 = facing right, 1 = facing left */
    sn_u8  crouching;       /* 1 if crouching still */
    sn_u8  looking_up;      /* 1 if holding Up while standing still */
    sn_u8  skidding;        /* 1 if braking hard against travel direction */
    sn_u8  grinding;        /* 1 if locked on a grind rail */
    sn_u8  attack_kind;     /* SN_ATK_* */
    sn_u8  attack_timer;    /* remaining attack frames */
    sn_u8  combo_stage;     /* retail player_sonic.c ground A combo: 0=none, 1=roll, 2=somersault, 3=slide */
    sn_u8  combo_next;      /* queued follow-up during somersault: 0=none, 1=slide, 2=backjump */
    sn_u8  airdash_used;    /* 1 once mid-air B dash used this jump */
    sn_u8  control_lock;    /* horizontal lock frames after slope slip / hurt */
    sn_u8  hurt_air;        /* 1 while in knockback hurt arc */
    sn_u8  invuln_timer;    /* post-hit blink invulnerability frames */
    sn_u16 invinc_timer;    /* monitor invincibility frames */
    sn_u16 speed_timer;     /* speed shoes frames */
    sn_s16 spindash_charge; /* Q8.8 spindash rev charge */
    sn_u8  anim_frame;      /* 0..17 current sprite frame */
    sn_u8  shield;          /* SN_SHIELD_* */
    sn_u16 anim_accum;      /* animation speed accumulator */

    /* Controls & progression */
    sn_u8  control_swap;    /* 0 = NGPC default (B=Jump, A=Attack), 1 = swapped (A=Jump, B=Attack) */
    sn_u8  time_limit_off;  /* 0 = SA1 default 10:00 limit ON, 1 = OPTION TIME LIMIT OFF */
    sn_u8  time_attack_mode;/* 0 = Story/Course, 1 = Time Attack (hides IA 102 per SA1 special_spring.c:29) */
    sn_u8  easy_mode;       /* 0 = Normal (8 HP bosses), 1 = Easy (6 HP bosses per SA1 difficultyLevel) */
    sn_u8  lives;           /* starts at 3, max 9 */
    sn_u8  dead_timer;      /* >0 while dying/respawning */
    sn_u8  game_over;       /* 1 once lives reach 0 after death */
    sn_u8  time_over;       /* 1 if act timer reaches 10:00 (600s) */
    sn_u32 score;           /* cumulative stage score (0..999999) */
    sn_u32 next_1up_score;  /* 50000, 100000, ... */
    sn_u8  act_cleared;       /* 1 once Goal Ring crossed */
    sn_u8  emerald_awarded;   /* 1 if DV-001 Hidden Chaos Emerald collected during this act run */
    sn_u8  emeralds_mask;     /* bitmask of earned Chaos Emeralds (bits 0..6, one per retail IA 102 act) */
    sn_u8  enemy_chain;     /* airborne/rolling badnik chain counter (100/200/500/1000) */
    sn_u16 act_emeralds_mask; /* per-act emerald already-awarded bitmask (matches SNDV v3 0x16..0x17) */
    sn_u16 timer_secs;      /* elapsed act seconds (avoids 32-bit div in VBlank) */
    sn_s16 spawn_x;         /* current act initial spawn X */
    sn_s16 spawn_y;         /* current act initial spawn Y */
    sn_s16 respawn_x;       /* active checkpoint or spawn X */
    sn_s16 respawn_y;       /* active checkpoint or spawn Y */
    sn_u8  respawn_layer;   /* active checkpoint or spawn layer */
    sn_u8  timer_sub;       /* 0..59 sub-second frame counter */

    /* Virtual 240x160 camera (Tier A oracle) + synced cam_x/cam_y aliases */
    SnCamera cam;
    sn_s16 cam_x;
    sn_s16 cam_y;
    sn_s16 cam_anchor_x;
    sn_u8  cam_delay;
    sn_u8  cam_air_dead_y;
    sn_s16 cam_lock_x;
    sn_s16 cam_lock_y;

/* Ring bitset capacity: 72 bytes = 576 rings (covers all Z1-Z6 acts, max 549 in Z6A2). */
#define SN_RING_BITS_BYTES 72u

    /* Ring collection state */
    sn_u16 ring_count;
    sn_u16 next_1up_rings;  /* 100, 200, ... */
    sn_u8  ring_bits[SN_RING_BITS_BYTES];   /* 1 bit per canonical ring (up to 576 rings) */
    sn_s16 water_level;     /* 0 = no water, else world Y of water surface (IMZ1=1546, IMZ2=1664) */
    sn_u8  underwater;      /* 1 while Sonic center is below water_level */
    sn_u8  cam_lock_active; /* 1 while locked inside boss arena */
    sn_u16 air_timer;       /* underwater breath frames (0..1860 = 31s; resets on surface or air bubble) */

    /* Zone 6 stage flags, Egg Rocket progression/countdown, ScreenShake & SA1 PRNG */
    sn_u16 stage_flags;      /* SN_STG_* bitmask */
    sn_u16 prev_stage_flags; /* previous-frame stage_flags (edge detection for gravity flip) */
    sn_u32 rng_state;        /* SA1 gPseudoRandom LCG state */
    sn_u8  shake_active;
    sn_u8  shake_flags;      /* SN_SHAKE_* */
    sn_s16 shake_p0;         /* amplitude (Q8.8) */
    sn_s16 shake_p1;         /* decay per frame */
    sn_s16 shake_p2;         /* angle increment */
    sn_s16 shake_p3;         /* remaining frames (-1 = infinite) */
    sn_u16 shake_ang;        /* sine table phase (0..1023) */
    sn_u8  is_super;         /* 1 in The Moon Zone (Super Sonic) */
    sn_u8  active_char;      /* 0=Sonic, 1=Tails, 2=Knuckles, 3=Amy (default 0=Sonic) */
    sn_u8  knux_state;       /* SN_KNUX_* glide/drop/slide/climb/ledge/float state */
    sn_s8  knux_shift;       /* SA1 w.kf.shift glide steer angle (-128..127) */
    sn_u8  knux_timer;       /* Knuckles grab/ledge/landing recovery timer */
    sn_u8  knux_flags;       /* bit0=grab_hold, bit1=glide_air, bit5=wall_hit */
    sn_u8  tails_fly_state;  /* SA1 Player.unk61: 0=none, 1=flying/swim, 2..31=propeller boost */
    sn_u8  tails_fly_timer;  /* SA1 w.tf.flyingDuration: 0..240 (480 frames = 8.0s) */
    sn_u8  tails_turn_timer; /* 2f fly/swim turnaround anim timer (CHARSTATE_54 / 58) */
    sn_u8  amy_air_mode;     /* SN_AMY_AIR_* (Hammer Jump / Giant Step mode) */
    sn_u8  amy_step_stage;   /* SA1 Giant Step slide sub-state: 0=hop, 1=slide air, 2=slide ground */
    sn_u8  boss_index;       /* SA1 gBossIndex (Egg Rocket launch/sep phase 0..3) */
    /* SA1 player_controls.c 11-frame D-pad history for GetAirDashDirection(10) */
    sn_u8  dpad_hist_held[11];
    sn_u8  dpad_hist_press[11];
} SnPlayerState;

sn_u32 sn_player_pseudo_random(SnPlayerState *p);
void   sn_player_start_shake(SnPlayerState *p, sn_s16 p0, sn_s16 p1, sn_s16 p2, sn_s16 p3, sn_u8 flags);
void   sn_player_stop_shake(SnPlayerState *p);

void sn_player_init(SnPlayerState *p, SnTerrainCtx *tctx, sn_s16 spawn_x, sn_s16 spawn_y);
void sn_player_respawn(SnPlayerState *p, SnTerrainCtx *tctx);
void sn_player_clear_grinding(SnPlayerState *p);
void sn_player_add_rings(SnPlayerState *p, sn_u16 amount);
void sn_player_add_score(SnPlayerState *p, sn_u16 points);
void sn_player_add_score32(SnPlayerState *p, sn_u32 points);
sn_u32 sn_calc_time_bonus(sn_u16 timer_secs);
sn_u8  sn_player_collect_hidden_emerald(SnPlayerState *p, sn_u8 act_index, sn_u8 emerald_bit);
sn_u8  sn_player_try_award_act_emerald(SnPlayerState *p, sn_u8 act_index, sn_u8 has_boss);
int  sn_player_is_attacking(const SnPlayerState *p);
/* SA1 sprPlayer->hitboxes[0] (body) and hitboxes[1] (attack) helpers (value-returning for NgpCraft safety) */
sn_s8 sn_player_hb0_l(const SnPlayerState *p);
sn_s8 sn_player_hb0_t(const SnPlayerState *p);
sn_s8 sn_player_hb0_r(const SnPlayerState *p);
sn_s8 sn_player_hb0_b(const SnPlayerState *p);
sn_u8 sn_player_hb1_active(const SnPlayerState *p);
sn_s8 sn_player_hb1_l(const SnPlayerState *p);
sn_s8 sn_player_hb1_t(const SnPlayerState *p);
sn_s8 sn_player_hb1_r(const SnPlayerState *p);
sn_s8 sn_player_hb1_b(const SnPlayerState *p);
sn_u8 sn_player_apply_damage(SnPlayerState *p, sn_s16 hazard_x);

sn_s16 sn_player_slope_gravity_stand_k(sn_s16 qSpeedGround, sn_u8 rotation, sn_s16 k);
sn_s16 sn_player_slope_gravity_roll(sn_s16 qSpeedGround, sn_u8 rotation);
void   sn_player_brake_left(sn_s16 *qSpeedGround, sn_u32 *moveState);
void   sn_player_brake_right(sn_s16 *qSpeedGround, sn_u32 *moveState);

void sn_player_update_camera(SnPlayerState *p, const SnCollisionMap *m);
void sn_player_collect_rings(SnPlayerState *p, const sn_u16 *ring_x, const sn_u16 *ring_y, sn_u16 ring_total);
void sn_player_step_after_cam(SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 pad_held, sn_u8 pad_pressed,
                              const sn_u16 *ring_x, const sn_u16 *ring_y, sn_u16 ring_total);
void sn_player_step(SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 pad_held, sn_u8 pad_pressed,
                    const sn_u16 *ring_x, const sn_u16 *ring_y, sn_u16 ring_total);

#ifdef __cplusplus
}
#endif

#endif /* SN_PLAYER_H */
