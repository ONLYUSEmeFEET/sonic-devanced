#ifndef SN_ENTITIES_H
#define SN_ENTITIES_H

#include "sn_types.h"
#include "sn_player.h"
#include "sn_act.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Verified retail SonicN / SA1 Interactable IDs used in NGHZ Act 1 & Act 2 */
#define SN_IA_STAGE_GOAL            0u
#define SN_IA_SPIKES_UP             1u
#define SN_IA_SPIKES_DOWN           2u
#define SN_IA_SPIKES_LEFT           3u
#define SN_IA_SPIKES_RIGHT          4u
#define SN_IA_SPIKES_HIDING_UP      5u
#define SN_IA_SPIKES_HIDING_DOWN    6u
#define SN_IA_CHECKPOINT            7u
#define SN_IA_SPRING_UP             8u
#define SN_IA_SPRING_DOWN           9u
#define SN_IA_SPRING_LEFT           10u
#define SN_IA_SPRING_RIGHT          11u
#define SN_IA_SPRING_BIG_UPLEFT     12u
#define SN_IA_SPRING_BIG_UPRIGHT    13u
#define SN_IA_SPRING_SMALL_UPLEFT   14u
#define SN_IA_SPRING_SMALL_UPRIGHT  15u
#define SN_IA_DECORATION_ROCK       16u
#define SN_IA_TOGGLE_LAYER_FRONT    17u
#define SN_IA_TOGGLE_LAYER_BACK     18u
#define SN_IA_GRIND_RAIL_START      19u
#define SN_IA_GRIND_RAIL_END        20u
#define SN_IA_PLATFORM_THIN         21u
#define SN_IA_PLATFORM_FALLING      22u
#define SN_IA_TRAMPOLINE            23u
#define SN_IA_PLATFORM_CRUMBLING    24u
#define SN_IA_BOUNCE_BLOCK          25u
#define SN_IA_INCLINE_RAMP          26u
#define SN_IA_WATERFALL             27u
#define SN_IA_HALFPIPE_START        28u
#define SN_IA_HALFPIPE_END          29u
#define SN_IA_SHRUBBERY             30u
#define SN_IA_BOOSTER               31u
#define SN_IA_BOOSTER_SLIGHT_LEFT   32u
#define SN_IA_BOOSTER_SLIGHT_RIGHT  33u
#define SN_IA_FORCE_SPIN            34u
#define SN_IA_MINILOOP_BASE         35u
#define SN_IA_MINILOOP_START_BOOST  36u
#define SN_IA_MINILOOP_EXIT         37u
#define SN_IA_MINILOOP_ENTRANCE     38u
#define SN_IA_WATER_BRIDGE          40u
#define SN_IA_RED_FLAG              42u
#define SN_IA_WATER_BRIDGE_SPLASH   43u
#define SN_IA_WALL_POLE_LEFT        44u
#define SN_IA_WALL_POLE_RIGHT       45u
#define SN_IA_FORCED_SLIDE          46u
#define SN_IA_BOOSTER_WALL          47u
/* Verified retail Zone 3 (Casino Paradise Zone) Interactable IDs */
#define SN_IA_BUMPER_HEX            48u
#define SN_IA_BUMPER_ROUND_LIN      49u
#define SN_IA_BUMPER_ROUND_CIRC     50u
#define SN_IA_BUMPER_TRI_H          51u
#define SN_IA_BUMPER_TRI_V          52u
#define SN_IA_BUMPER_TRI_BIG        53u
#define SN_IA_FLIPPER               54u
#define SN_IA_PLATFORM_SQUARE       55u
#define SN_IA_FLIPPER_VERT          56u
#define SN_IA_BARREL_MINI           57u
#define SN_IA_SEGA_LETTER           58u
#define SN_IA_PARTY_BALLOON         59u
#define SN_IA_SHIP_SWING            60u
#define SN_IA_PLATFORM_SPIKED       61u
#define SN_IA_BOWL                  62u
#define SN_IA_PANEL_GATE_V          63u
#define SN_IA_PANEL_GATE_H          64u
#define SN_IA_MARBLE_TRACK_DIR      65u
/* Verified retail Zone 2 (Secret Base Zone) Interactable IDs */
#define SN_IA_SBZ_DROP_PIPE         66u
#define SN_IA_MARBLE_TRACK_ENT      67u
#define SN_IA_MARBLE_TRACK_EXIT     68u
#define SN_IA_CONVEYOR_BELT         69u
#define SN_IA_TOGGLE_VISIBILITY     70u
#define SN_IA_WALL_BUMPER           71u
#define SN_IA_TELEPORT_ORB          72u
#define SN_IA_FLIPPER_BLUE          73u
#define SN_IA_CAROUSEL              74u
#define SN_IA_HOOK_RAIL             75u
#define SN_IA_SWINGING_HOOK         76u
#define SN_IA_SECURITY_GATE         77u
#define SN_IA_SWING_ROPE            78u
#define SN_IA_STEAM_EXHAUST         79u
#define SN_IA_CRANE_CLAW            80u
#define SN_IA_MOVING_SPRING         81u
#define SN_IA_IRON_BALL             82u
#define SN_IA_HANG_BAR              83u
#define SN_IA_SKATING_STONE         84u
#define SN_IA_PLAT_85               85u
#define SN_IA_RUN_WHEEL             86u
#define SN_IA_TORCH                 87u
#define SN_IA_LIFT                  88u
#define SN_IA_PLAT_89               89u
#define SN_IA_PLAYER_FLOAT          90u
#define SN_IA_FERRIS_WHEEL          91u
#define SN_IA_BOULDER_SPAWNER       92u
#define SN_IA_SPIKED_BARREL         93u
#define SN_IA_AIR_BUBBLES           94u
#define SN_IA_ICE_BLOCK             95u
#define SN_IA_SBZ_FORCE_SPIN        96u
#define SN_IA_UPDRAFT_DEBRIS        97u
#define SN_IA_UNDERWATER_LAVA_PLAT  98u
#define SN_IA_CONVEYOR_BELT_OBJ     99u
#define SN_IA_BOOSTER_STEEP         100u
#define SN_IA_SPECIAL_SPRING        102u
#define SN_IA_HIDDEN_EMERALD        102u
#define SN_IA_PROPELLER             103u
#define SN_IA_SMALL_FALL_BLOCK      104u
#define SN_IA_LAVA                  105u
#define SN_IA_TRACK                 106u
#define SN_IA_LAUNCHER_107          107u
#define SN_IA_SPRING_HIDING         108u
#define SN_IA_TOGGLE_GRAVITY        109u
#define SN_IA_PIPE_ENTRANCE         110u
#define SN_IA_PIPE_EXIT             111u
#define SN_IA_TRACK_AIR_CORNER      112u
#define SN_IA_BREAKABLE_WALL        114u

/* Verified retail Item Box IDs */
#define SN_ITEM_ONE_UP              0u
#define SN_ITEM_SHIELD              1u
#define SN_ITEM_SHIELD_MAGNETIC     2u
#define SN_ITEM_INVINCIBILITY       3u
#define SN_ITEM_SPEED_UP            4u
#define SN_ITEM_RINGS_RANDOM        5u
#define SN_ITEM_RINGS_5             6u
#define SN_ITEM_RINGS_10            7u

/* Verified retail Zone 1 & Zone 2 Enemy IDs */
#define SN_ENEMY_KIKI               0u
#define SN_ENEMY_BUZZER             1u
#define SN_ENEMY_GAMIGAMI           2u
#define SN_ENEMY_RHINOTANK          3u
#define SN_ENEMY_KEROKERO           4u
#define SN_ENEMY_SENBON             5u
#define SN_ENEMY_TENTOU             6u
#define SN_ENEMY_FIREBALL           7u
#define SN_ENEMY_HANABII            8u
#define SN_ENEMY_SLOT               9u
#define SN_ENEMY_PIERROT            10u
#define SN_ENEMY_LEON               11u
#define SN_ENEMY_MIRROR             12u
#define SN_ENEMY_WAMU               13u
#define SN_ENEMY_OCT                14u
#define SN_ENEMY_MOLE               15u
#define SN_ENEMY_YUKIMARU           16u
#define SN_ENEMY_YUKIMARU_SIDEWAYS  17u
#define SN_ENEMY_DRISAME            18u
#define SN_ENEMY_KURAA              19u
#define SN_ENEMY_PEN                20u
#define SN_ENEMY_BOSS_1_INTRO       21u
#define SN_ENEMY_EGG_HAMMER_TANK    22u
#define SN_ENEMY_EGG_PRESS          23u
#define SN_ENEMY_EGG_BALL           24u
#define SN_ENEMY_EGG_SPIDER         25u
#define SN_ENEMY_MECHA_KNUCKLES     26u
#define SN_ENEMY_EGG_SNAKE          27u
#define SN_ENEMY_EGG_WRECKER        28u
#define SN_ENEMY_EGG_DRILLSTER      29u
#define SN_ENEMY_EGG_X              30u
#define SN_ENEMY_SUPER_EGG_ROBOT    31u

/* Runtime bitset capacities (covers Z6A2: 523 IAs, 63 enemies, 30 itemboxes) */
#define SN_ITEM_BITS_BYTES          4u
#define SN_ENEMY_BITS_BYTES         8u
#define SN_BITS_IA_BYTES            72u

/* Fixed-RAM pool limits (compact for 11 KiB NGPC user RAM) */
#define SN_MAX_ACTIVE_ENEMIES       8u
#define SN_MAX_PROJS                8u
#define SN_MAX_SCATTER_RINGS        32u
#define SN_MAX_PARTICLES            6u
#define SN_MAX_DRAW_OBJS            28u
#define SN_MAX_PLATS                16u

typedef struct SnPlatState {
    sn_u8  active;
    sn_u16 ia_idx;
    sn_u8  state;   /* 0=solid, 1=shaking/countdown, 2=falling/broken, 3=offscreen_fallen */
    sn_u8  timer;
    sn_s16 fall_y;
    sn_s16 fall_vy;   /* Q8.8 vertical fall velocity (IA 104 SmallFallBlock) */
    sn_u8  fall_frac; /* fractional low byte of Q24.8 drop displacement (IA 104) */
    sn_u8  sag;       /* 0..16 visual sag phase (IA 104 unk4C >> 4) */
} SnPlatState;

typedef struct SnActiveEnemy {
    sn_u8  active;
    sn_u8  spawn_idx;
    sn_u8  type;
    sn_u8  facing_left;
    sn_s16 x;
    sn_s16 y;
    sn_s16 vx;
    sn_s16 vy;
    sn_s16 home_x;
    sn_s16 home_y;
    sn_s16 min_x;
    sn_s16 max_x;
    sn_s16 min_y;
    sn_s16 max_y;
    sn_u8  timer;
    sn_u8  state;
    sn_u8  sub;
} SnActiveEnemy;

typedef struct SnProj {
    /* Packed for RAM: 16-bit fields first, then bytes (velocities are whole px/frame, |v| < 128) */
    sn_u16 spr_id;
    sn_s16 x;
    sn_s16 y;
    sn_s8  vx;
    sn_s8  vy;
    sn_u8  active;
    sn_u8  gravity;
    sn_u8  timer;
} SnProj;

typedef struct SnScatterRing {
    sn_u8  active;
    sn_u16 timer;
    sn_s32 qx;
    sn_s32 qy;
    sn_s16 vx;
    sn_s16 vy;
} SnScatterRing;

typedef struct SnParticle {
    sn_u16 spr_id;
    sn_s16 x;
    sn_s16 y;
    sn_u8  active;
    sn_u8  timer;
} SnParticle;

typedef struct SnDrawObj {
    sn_s16 x;
    sn_s16 y;
    sn_u16 spr_id;
    sn_u8  hflip;
} SnDrawObj;

typedef struct SnEntityWorld {
    const SnActDesc *act;
    SnActiveEnemy enemies[SN_MAX_ACTIVE_ENEMIES];
    SnProj        projs[SN_MAX_PROJS];
    SnScatterRing scatter[SN_MAX_SCATTER_RINGS];
    SnParticle    particles[SN_MAX_PARTICLES];
    SnDrawObj     draw_objs[SN_MAX_DRAW_OBJS];
    SnPlatState   plats[SN_MAX_PLATS];
    sn_u8         scatter_active;     /* live count of active scattered rings for O(1) idle skip */
    sn_u8         enemy_active;       /* live count of active enemies for O(1) idle skip */
    sn_u8         proj_active;        /* live count of active enemy projectiles for O(1) idle skip */
    sn_u8         part_active;        /* live count of active particles for O(1) idle skip */
    sn_u8         plat_active;        /* live count of active dynamic platforms for O(1) idle skip */
    sn_u8         draw_count;
    sn_u8         prio_draw_count;    /* high-priority prefix (Boss) that never flickers */
    sn_u8         goal_spin_timer;    /* remaining signpost spin frames after act clear */

    sn_u8         item_broken[SN_ITEM_BITS_BYTES];    /* up to 32 itemboxes (Z6A2 has 30) */
    sn_u8         enemy_dead[SN_ENEMY_BITS_BYTES];    /* up to 64 enemies (Z6A2 has 63) */
    sn_u8         checkpoint_hit[SN_BITS_IA_BYTES];   /* up to 576 interactables (Z6A2 has 523) */
    sn_u16        anim_ia_idx;        /* last triggered spring/trampoline/bounce block IA index */
    sn_u8         anim_ia_timer;      /* remaining boing/recoil animation frames */
    sn_u8         anim_ia_flip;       /* H-flip direction for last triggered flipper kick */
    /* Compact Zone 2, Zone 3 & Zone 4 active ride/tube/steam/ferris state */
    sn_u32        stage_time;         /* SA1 gStageTime frame counter for periodic IAs (FerrisWheel) */
    sn_u16        sega_tick;          /* stage_time mod 6000 (LCM of 300,400,500) for SA1 SegaSonicLetters */
    sn_u16        ferris_idx;         /* IA idx of FerrisWheel Sonic is currently riding, or 0xFFFF */
    sn_s32        ferris_prev_a4;     /* SA1 wheel->unkA0 previous-frame SIN(ang)*radius */
    sn_u8         moving_spring_active; /* SA1 moving_spring.c:254 active IA 81 clears MOVESTATE_20 */
    sn_u8         steam_tick;         /* 0..159 ref: sa2-main sa1 160-frame steam cycle */
    sn_u16        steam_ride_idx;     /* IA idx holding SA1 SteamExhaust2 unk74 carry bit, or 0xFFFF */
    sn_u16        ride_ia_idx;
    sn_u8         ride_substate;
    sn_u8         ride_node_order;
    sn_u8         ride_timer;
    sn_u8         ride_cooldown;
    sn_s16        ride_ox;            /* anchor / origin X */
    sn_s16        ride_oy;            /* anchor / origin Y */
    sn_s16        ride_tx;            /* target X (pipe/crane) or rope right X */
    sn_s16        ride_ty;            /* target Y (pipe/crane) or exit vy */
    sn_s32        ride_qvel;          /* Q24.8 distance along hook rail */
    sn_s16        ride_qacc;          /* Q8.8 speed/accel for hook rail / rope / exit vx */
    /* Compact Zone 4 (IMZ) active skating stone (IA 84) state */
    sn_u16        stone_ia_idx;       /* 0xFFFF if none active */
    sn_u8         stone_state;        /* 0=idle, 1=ground slide, 2=airborne */
    sn_u8         stone_bounces;      /* remaining landings before shatter (d0) */
    sn_u8         stone_dir;          /* 0=right (+dv), 1=left (-dv) (d1) */
    sn_u8         stone_riding;       /* 1 if player is riding stone */
    sn_s32        stone_qx;           /* Q24.8 world X */
    sn_s32        stone_qy;           /* Q24.8 world Y */
    sn_s16        stone_qvx;          /* Q8.8 horizontal velocity */
    sn_s16        stone_qvy;          /* Q8.8 vertical velocity */
    /* Compact Zone 5 (AIZ) active run wheel (IA 86), boulder (IA 92), hiding spring (IA 108) state */
    sn_u16        wheel_ia_idx;       /* 0xFFFF if none active */
    sn_u8         wheel_riding;       /* 1 if player is standing on wheel */
    sn_u8         wheel_dir;          /* d0 & 7 */
    sn_s32        wheel_qmax;         /* u2 * 4320 (Q(16.875)) */
    sn_s32        wheel_qpos;         /* SA1 qUnk40 */
    sn_s32        wheel_qspd;         /* SA1 qUnk44 */
    sn_u16        boulder_ia_idx;     /* 0xFFFF if no active boulder */
    sn_u8         boulder_air;        /* SA1 unkB0: 0=ground, 1=air */
    sn_u8         boulder_bounces;    /* SA1 unkB1: remaining bounces */
    sn_u8         boulder_tick;       /* 0..119 mod-120 spawn counter (zero 32-bit div) */
    sn_u8         ride_kind;          /* 0=none, 1..9=Z1/Z2, 10=marble, 11=bowl, 12=ia107, 13=rod, 14=flipper, 15=carousel, 16=teleport, 17=hangbar, 18=lift */
    sn_s32        boulder_qx;         /* Q24.8 world X */
    sn_s32        boulder_qy;         /* Q24.8 world Y */
    sn_s16        boulder_qvx;        /* SA1 qUnkA0 */
    sn_s16        boulder_qvy;        /* SA1 qUnkA4 */
    sn_u16        hspring_ia_idx;     /* active IA 108 hiding spring idx or 0xFFFF */
    sn_u8         hspring_frame;      /* 0=v0 hitbox, 1..5=v1 anim steps */
    sn_u8         hspring_timer;      /* remaining frames in current v1 step */
    /* Compact Zone 6 (ERZ/CAZ) Egg Rocket cutscene & stage separation state */
    sn_u8         erz_state;          /* 0=idle, 1=launch_wait60, 2=launch_wait300, 3=sep_pan_down, 4=sep_wait4, 5=sep_wait40, 6=sep_fall, 7=sep_pan_up */
    sn_u8         erz_stage;          /* 1=launch(d0=1), 2=sep1(d0=2), 3=sep2(d0=3) */
    sn_u16        erz_timer;          /* frame counter within current ERZ phase */
    sn_s16        erz_sep_y;          /* worldY split line (58*96-1 or 34*96-1) */
    sn_u16        erz_q6;             /* SA1 shake->qUnk6 (u16 Q8.8) */
    sn_u16        erz_q8;             /* SA1 shake->qUnk8 (u16 Q8.8) */
    sn_s32        prev_px_q;          /* previous-frame player qWorldX for IA 109 ToggleGravity */
    sn_s32        prev_py_q;          /* previous-frame player qWorldY for IA 109 ToggleGravity */
    sn_u8         prev_pos_valid;     /* 1 once prev_px_q/prev_py_q initialized */
    sn_u16        fall_block_stood;   /* IA idx of IA 104 SmallFallBlock player stands on, or 0xFFFF */
    sn_u16        z7_fall_omitted_lo; /* X-Zone IA 104 bits 0..15 omitted from SCR1 (falling/fallen) */
    sn_u16        z7_fall_omitted_hi; /* X-Zone IA 104 bits 16..31 omitted from SCR1 (falling/fallen) */
    /* Shared SA1 PostBossEggMobile & BossCapsule state (bosses_egg_mobile.c / bosses_misc.c) */
    sn_u8         pb_egg_state;       /* 0=off, 1=ascent, 2=turn, 3=escape */
    sn_u8         pb_egg_timer;       /* stunDelay / turnaround timer */
    sn_s16        pb_egg_wx;          /* Eggmobile worldX */
    sn_s16        pb_egg_wy;          /* Eggmobile worldY */
    sn_s16        pb_egg_ox;          /* Eggmobile integer offsetX */
    sn_s16        pb_egg_oy;          /* Eggmobile Q8.8 offsetY (ascent) or integer offsetY (turn/esc) */
    sn_u8         pb_cap_state;       /* 0=off, 1=launch_up, 2=drop, 3=wait_switch, 4=open_anim, 5=opened */
    sn_u8         pb_cap_walk;        /* 0=off, 1=walk_to_edge, 2=pose_wait */
    sn_u16        pb_cap_timer;       /* open anim / clear pose timer */
    sn_s16        pb_cap_wx;          /* Capsule worldX */
    sn_s16        pb_cap_wy;          /* Capsule worldY */
    sn_s16        pb_cap_oy;          /* Capsule integer offsetY */
    sn_s16        pb_cap_qvy;         /* Capsule unk74 (initial 0x0800, -0x10/f) */
    /* SA1 Zone 1 Act 1 HalfPipe persistent task state (half_pipe.c, 800-px despawn span) */
    sn_u8         halfpipe_active;    /* 0=none, 1=Start (L->R), 2=End (R->L) */
    sn_s16        halfpipe_ref_x;     /* Start->right or End->left */
    sn_s16        halfpipe_wx;        /* anchor worldX for 800-px camera despawn */
    sn_s16        halfpipe_wy;        /* anchor worldY for 128-px camera despawn */
    sn_s32        halfpipe_qoff_y;    /* SA1 halfpipe->qOffsetY (Q24.8 floor anchor) */
} SnEntityWorld;

void sn_entities_init(SnEntityWorld *w, const SnActDesc *act);
void sn_entities_on_respawn(SnEntityWorld *w);
void sn_entities_begin_frame(SnEntityWorld *w);
void sn_entities_mark_prio_end(SnEntityWorld *w);
void sn_entities_promote_draws(SnEntityWorld *w, sn_u8 from_idx);
void sn_entities_add_draw(SnEntityWorld *w, sn_s16 x, sn_s16 y, sn_u16 spr_id, sn_u8 hflip);
void sn_entities_spawn_particle(SnEntityWorld *w, sn_s16 x, sn_s16 y, sn_u16 spr_id, sn_u8 life);
void sn_entities_spawn_boss_explosion(SnEntityWorld *w, SnPlayerState *p, sn_s16 x, sn_s16 y);
void sn_entities_spawn_scatter(SnEntityWorld *w, sn_s16 wx, sn_s16 wy, sn_u8 count);
void sn_entities_hurt_player(SnEntityWorld *w, SnPlayerState *p, sn_s16 hazard_x);
sn_u8 sn_entities_coll_platform(SnPlayerState *p, sn_s16 wx, sn_s16 wy,
                                sn_s8 hb_l, sn_s8 hb_t, sn_s8 hb_r, sn_s8 hb_b);
sn_u8 sn_entities_coll_crumbling_boss(SnPlayerState *p, sn_s16 wx, sn_s16 wy,
                                      sn_s8 hb_l, sn_s8 hb_t, sn_s8 hb_r, sn_s8 hb_b,
                                      sn_u8 was_stood);
void sn_entities_spawn_post_eggmobile(SnEntityWorld *w, sn_s16 wx, sn_s16 wy);
void sn_entities_spawn_boss_capsule(SnEntityWorld *w, sn_s16 wx, sn_s16 wy);
void sn_entities_step(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 anim_tick);
void sn_entities_step_post_player(SnEntityWorld *w, SnPlayerState *p);

#ifdef __cplusplus
}
#endif

#endif /* SN_ENTITIES_H */
