/*
 * test_z6_regression.c - Zone 6 (Egg Rocket / Cosmic Angel) targeted regression suite:
 *   1. Act metadata, dedicated ERZ/CAZ palettes, DV-001 IA 102 exclusion, and emerald rules
 *   2. Egg Rocket countdown timer (d0=1 launch -> 5:00 reverse tick -> time-up death + SFX
 *      + infinite H+V random shake -> StageInit_Zone6Act1 checkpoint respawn restoration)
 *   3. Egg Rocket stage separations (d0=2 maxY=5568, d0=3 maxY=3264, timer reset to 5:00)
 *   4. Cosmic Angel inverted gravity (IA 109 toggle on/off, ceiling walk/jump/land, pit death
 *      at minY, inverted camera offset, production spr_render_prepare SPR_VFLIP flag)
 *   5. Boss 6 Egg Snake (arena lock, bouncy bridge slam flip, weakpoint/hurtbox, 36-cell OAM
 *      budget, defeat -> bridge collapse -> Eggmobile outro)
 *   6. Visual-only scaled platform draw-Y alignment within <= 1 px of standing feet for Z6
 *      moving/falling/crumbling/square/conveyor platforms (IA 21, 22, 24, 55, 99) and bridge
 */
#include <stdio.h>
#include <string.h>
#include "sn_types.h"
#include "sn_math.h"
#include "sn_act.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_boss_z6.h"
#include "sn_sfx.h"
#include "nghz_act1_gfx.h"
#include "nghz_act1_entities.h"
#include "z6_act1_gfx.h"
#include "z6_act2_gfx.h"

/* Minimal K2GE register mocks so we can directly verify spr_render_prepare SPR_VFLIP output */
#define SONIC_DEVANCED_NGPC_REGS_H

typedef unsigned char  u8;
typedef signed char    s8;
typedef unsigned short u16;
typedef signed short   s16;
typedef unsigned long  u32;
typedef signed long    s32;

#define SCREEN_W        160
#define SCREEN_H        152
#define SPR_MAX         64
#define SPR_HIDE        0x00u
#define SPR_BEHIND      0x08u
#define SPR_MID         0x10u
#define SPR_FRONT       0x18u
#define SPR_VFLIP       0x40u
#define SPR_HFLIP       0x80u

static volatile u8  g_mock_spr_data[256];
static volatile u8  g_mock_spr_pal[64];
static volatile u16 g_mock_pal_spr[64];
static volatile u16 g_mock_tile_data[512 * 8];
static volatile u8  g_mock_spr_ofs_x;
static volatile u8  g_mock_spr_ofs_y;

#define HW_SPR_DATA     g_mock_spr_data
#define HW_SPR_PAL      g_mock_spr_pal
#define HW_PAL_SPR      g_mock_pal_spr
#define HW_TILE_DATA    g_mock_tile_data
#define HW_SPR_OFS_X    g_mock_spr_ofs_x
#define HW_SPR_OFS_Y    g_mock_spr_ofs_y

extern sn_u8 g_shadow_oam[256];
extern sn_u8 g_shadow_pal[64];

void ngpc_copy_words(volatile void *dst, const void *src, sn_u16 word_count) {
    volatile u16 *d = (volatile u16 *)dst;
    const u16 *s = (const u16 *)src;
    sn_u16 i;
    for (i = 0u; i < word_count; ++i) {
        d[i] = s[i];
    }
}

sn_u8 ngpc_put_metacells(sn_u16 spr_idx, sn_s16 ox, sn_s16 oy,
                         const sn_s8 *cdx, const sn_s8 *cdy, const sn_u8 *cpal,
                         sn_u16 count, sn_u16 vtile_fl1) {
    sn_u16 i;
    sn_u8 idx = (sn_u8)spr_idx;
    sn_u8 vtile = (sn_u8)(vtile_fl1 & 0xFFu);
    sn_u8 fl1 = (sn_u8)(vtile_fl1 >> 8);
    sn_u8 hf = (sn_u8)((fl1 & SPR_HFLIP) != 0u);
    for (i = 0u; i < count && idx < SPR_MAX; ++i) {
        sn_s16 px = hf ? (sn_s16)(ox - 8 - (sn_s16)cdx[i]) : (sn_s16)(ox + (sn_s16)cdx[i]);
        sn_s16 py = (sn_s16)(oy + (sn_s16)cdy[i]);
        if (px > -8 && px < 160 && py > -8 && py < 120) {
            sn_u16 off = (sn_u16)((sn_u16)idx << 2);
            g_shadow_oam[off + 0u] = vtile;
            g_shadow_oam[off + 1u] = fl1;
            g_shadow_oam[off + 2u] = (sn_u8)px;
            g_shadow_oam[off + 3u] = (sn_u8)py;
            g_shadow_pal[idx] = cpal[i];
            idx++;
        }
        vtile++;
    }
    return idx;
}

sn_u8 ngpc_put_ring16(sn_u16 idx, sn_s16 rsx, sn_s16 rsy, sn_u16 ring_tlo) {
    (void)rsx;
    (void)rsy;
    (void)ring_tlo;
    if (idx + 4u <= SPR_MAX) {
        return (sn_u8)(idx + 4u);
    }
    return (sn_u8)idx;
}

#include "spr_render.c"

/* Local SFX / BGM capture hooks (replaces host_sfx_stub.c via run_all.ps1 detection) */
static sn_u32 g_sfx_mask = 0UL;
static sn_u8  g_last_sfx = 0u;
static sn_u32 g_bgm_mask = 0UL;
static sn_u8  g_last_bgm = 0u;

void sn_sfx_play(sn_u8 id) {
    g_last_sfx = id;
    if (id < 32u) {
        g_sfx_mask |= (1UL << id);
    }
}

void sn_bgm_play(sn_u8 id) {
    g_last_bgm = id;
    if (id < 32u) {
        g_bgm_mask |= (1UL << id);
    }
}

static void reset_audio_log(void) {
    g_sfx_mask = 0UL;
    g_last_sfx = 0u;
    g_bgm_mask = 0UL;
    g_last_bgm = 0u;
}

static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", (msg), __LINE__); \
        g_fail++; \
    } \
} while (0)

static void setup_act(sn_u8 act_id, const SnActDesc **out_act, SnTerrainCtx *tctx,
                      SnPlayerState *p, SnEntityWorld *w, sn_s16 x, sn_s16 y) {
    const SnActDesc *act = sn_act_get(act_id);
    *out_act = act;
    memset(tctx, 0, sizeof(*tctx));
    memset(p, 0, sizeof(*p));
    memset(w, 0, sizeof(*w));
    tctx->map = act->coll_map;
    sn_div12_caches_clear(tctx);
    sn_player_init(p, tctx, x, y);
    p->water_level = act->water_level;
    sn_entities_init(w, act);
    reset_audio_log();
}

static void step_full_frame(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx,
                            const SnActDesc *act, sn_u8 held, sn_u8 pressed, sn_u8 tick) {
    sn_entities_begin_frame(w);
    sn_player_update_camera(p, tctx->map);
    sn_entities_step(w, p, tctx, tick);
    sn_player_step_after_cam(p, tctx, held, pressed, act->ring_x, act->ring_y, act->ring_count);
    sn_entities_step_post_player(w, p);
}

static sn_s16 sprite_min_dy(sn_u16 spr_id) {
    sn_u16 start = g_nghz1_obj_frame_start[spr_id];
    sn_u8 count = g_nghz1_obj_frame_count[spr_id];
    sn_s16 min_dy = 127;
    sn_u8 i;
    for (i = 0u; i < count; ++i) {
        sn_s16 dy = (sn_s16)g_nghz1_obj_cell_dy[start + i];
        if (dy < min_dy) min_dy = dy;
    }
    return min_dy;
}

static void test_z6_metadata_and_dv001(void) {
    const SnActDesc *a1 = sn_act_get(SN_ACT_Z6_1);
    const SnActDesc *a2 = sn_act_get(SN_ACT_Z6_2);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    sn_u16 i;
    sn_u16 found_102 = 0u;
    int goal_idx = -1;

    CHECK(a1->zone_id == SN_ZONE_Z6 && a2->zone_id == SN_ZONE_Z6,
          "Z6A1/Z6A2 use SN_ZONE_Z6");
    CHECK(a1->has_boss == 0u && a2->has_boss == 1u,
          "Z6A1 is non-boss act, Z6A2 is boss act");
    CHECK(a1->bgm_id == SN_BGM_Z6_1 && a2->bgm_id == SN_BGM_Z6_2,
          "Z6A1/Z6A2 map to SN_BGM_Z6_1 and SN_BGM_Z6_2");
    CHECK(a1->scr1_pals == g_z6_act1_scr1_pals && a2->scr1_pals == g_z6_act2_scr1_pals,
          "ERZ and CAZ use distinct dedicated SCR1 palettes");
    CHECK(a1->spr_pals == g_z6_spr_pals && a2->spr_pals == g_z6_spr_pals,
          "Z6 acts use g_z6_spr_pals");
    CHECK(a1->bg_color == 0x0410u && a2->bg_color == 0x0323u,
          "ERZ backdrop is 0x0410 and CAZ backdrop is 0x0323");
    CHECK(a1->spawn_x == 104 && a1->spawn_y == 6972,
          "Z6A1 spawn is (104, 6972)");
    CHECK(a2->spawn_x == 104 && a2->spawn_y == 1716,
          "Z6A2 spawn is (104, 1716)");
    CHECK(a1->water_level == 0 && a2->water_level == 0,
          "Z6 acts are dry stages");
    CHECK(a2->boss_trigger_x == 9744 && a2->boss_cam_x == 9968 && a2->boss_cam_y == 1792 &&
          a2->boss_spawn_x == 10112 && a2->boss_floor_y == 2356,
          "Z6A2 Boss 6 descriptor bounds match verified SA1 values");
    CHECK(a1->ia_count == 382u && a2->ia_count == 523u,
          "Z6A1 has 382 IAs and Z6A2 has 523 IAs after DV-001 IA 102 removal");

    for (i = 0u; i < a1->ia_count; ++i) {
        if (a1->ia_type[i] == SN_IA_SPECIAL_SPRING) found_102++;
        if (a1->ia_type[i] == SN_IA_STAGE_GOAL && goal_idx < 0) goal_idx = (int)i;
    }
    for (i = 0u; i < a2->ia_count; ++i) {
        if (a2->ia_type[i] == SN_IA_SPECIAL_SPRING) found_102++;
    }
    CHECK(found_102 == 0u,
          "DV-001: 0 IA 102 special-stage springs remain in Z6A1/Z6A2");
    CHECK(goal_idx >= 0, "Z6A1 contains SN_IA_STAGE_GOAL");

    if (goal_idx >= 0) {
        sn_s16 gx = (sn_s16)a1->ia_x[goal_idx];
        sn_s16 gy = (sn_s16)a1->ia_y[goal_idx];

        /* 49 rings at Z6A1 goal: clears act, no emerald */
        setup_act(SN_ACT_Z6_1, &a1, &tctx, &p, &w, (sn_s16)(gx + 2), gy);
        p.ring_count = 49u;
        p.qWorldX = SN_Q(gx + 2);
        p.qWorldY = SN_Q(gy);
        p.cam_x = (sn_s16)(gx - 80);
        p.cam_y = (sn_s16)(gy - 80);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        CHECK(p.act_cleared == 1u && p.emerald_awarded == 0u && p.emeralds_mask == 0u,
              "DV-001: Z6A1 goal with 49 rings clears act without awarding emerald");

        /* 50 rings at Z6A1 goal: awards emerald bit 0 and marks SN_ACT_Z6_1 bit */
        setup_act(SN_ACT_Z6_1, &a1, &tctx, &p, &w, (sn_s16)(gx + 2), gy);
        p.ring_count = 50u;
        p.qWorldX = SN_Q(gx + 2);
        p.qWorldY = SN_Q(gy);
        p.cam_x = (sn_s16)(gx - 80);
        p.cam_y = (sn_s16)(gy - 80);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        CHECK(p.act_cleared == 1u && p.emerald_awarded == 1u &&
              p.emeralds_mask == 0x01u && p.act_emeralds_mask == (sn_u16)(1u << SN_ACT_Z6_1),
              "DV-001: Z6A1 goal with 50 rings awards emerald and sets Z6A1 act bit");

        /* Repeat Z6A1 clear with 99 rings grants no duplicate emerald */
        setup_act(SN_ACT_Z6_1, &a1, &tctx, &p, &w, (sn_s16)(gx + 2), gy);
        p.ring_count = 99u;
        p.emeralds_mask = 0x01u;
        p.act_emeralds_mask = (sn_u16)(1u << SN_ACT_Z6_1);
        p.qWorldX = SN_Q(gx + 2);
        p.qWorldY = SN_Q(gy);
        p.cam_x = (sn_s16)(gx - 80);
        p.cam_y = (sn_s16)(gy - 80);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        CHECK(p.act_cleared == 1u && p.emerald_awarded == 0u && p.emeralds_mask == 0x01u,
              "DV-001: repeat Z6A1 clear grants no duplicate emerald");
    }

    /* Z6A2 is a boss act: never awards emerald */
    memset(&p, 0, sizeof(p));
    p.ring_count = 100u;
    CHECK(sn_player_try_award_act_emerald(&p, SN_ACT_Z6_2, a2->has_boss) == 0u &&
          p.emerald_awarded == 0u && p.emeralds_mask == 0u,
          "DV-001: Z6A2 boss act rejects emerald award even with 100 rings");
}

static void test_erz_launch_countdown_and_respawn(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;
    int saw_launch_lock = 0;
    int saw_launch_shake = 0;
    int saw_timer_start = 0;
    sn_u16 secs_after_start = 0u;
    sn_u16 secs_after_tick = 0u;

    /* 1. d0=1 launch trigger at (1176, 6984) -> 360f launch -> 5:00 reverse timer */
    setup_act(SN_ACT_Z6_1, &act, &tctx, &p, &w, 1110, 6970);
    p.ring_count = 10u;
    for (f = 0; f < 460; ++f) {
        step_full_frame(&w, &p, &tctx, act, SN_IN_RIGHT, 0u, (sn_u8)f);
        if (p.boss_index == 1u && p.cutscene_lock == 1u) {
            saw_launch_lock = 1;
        }
        if (saw_launch_lock && p.shake_active) {
            saw_launch_shake = 1;
        }
        if (saw_launch_lock && !saw_timer_start &&
            (p.stage_flags & SN_STG_TIMER_REVERSED) != 0u && p.cutscene_lock == 0u) {
            saw_timer_start = 1;
            secs_after_start = p.timer_secs;
            break;
        }
    }
    CHECK(saw_launch_lock && saw_launch_shake,
          "ERZ d0=1 trigger sets boss_index=1, cutscene_lock=1, and launch screen shake");
    CHECK(p.cam.min_x == 0x422,
          "ERZ d0=1 launch clamps cam.min_x to 0x422 (1058)");
    CHECK(saw_timer_start && secs_after_start == 300u && w.erz_state == 0u,
          "ERZ launch completion enables SN_STG_TIMER_REVERSED with 5:00 (300s) and unlocks");

    /* 2. Reverse countdown ticks down each second */
    for (f = 0; f < 65; ++f) {
        step_full_frame(&w, &p, &tctx, act, 0u, 0u, (sn_u8)f);
    }
    secs_after_tick = p.timer_secs;
    CHECK(secs_after_tick == 298u,
          "ERZ reverse timer counts down from 300s to 298s over 65 frames");

    /* 3. Time-up death triggers SE_TIME_UP SFX, infinite H+V random shake, and death arc */
    reset_audio_log();
    p.timer_secs = 0u;
    p.timer_sub = 2u;
    p.lives = 3u;
    step_full_frame(&w, &p, &tctx, act, 0u, 0u, 0u);
    CHECK(p.dead_timer == 0u && p.timer_sub == 1u,
          "ERZ countdown decrements timer_sub 2 -> 1 without premature time-up");
    step_full_frame(&w, &p, &tctx, act, 0u, 0u, 1u);
    CHECK(p.time_over == 1u && p.dead_timer == 131u &&
          (p.stage_flags & SN_STG_ACT_START) != 0u &&
          p.qSpeedAirY == -0x04E0 && p.anim_frame == SN_FRAME_DEATH,
          "ERZ time-up sets time_over, dead_timer=131, ACT_START, death jump -0x04E0, DEATH frame");
    CHECK(p.shake_active == 1u && p.shake_p3 == -1 &&
          p.shake_flags == (sn_u8)(SN_SHAKE_VERT | SN_SHAKE_HORIZ | SN_SHAKE_RANDOM),
          "ERZ time-up starts infinite random H+V screen shake");
    CHECK((g_sfx_mask & (1UL << SN_SFX_HURT_SCATTER)) != 0UL,
          "ERZ time-up plays mapped time-up death SFX (SN_SFX_HURT_SCATTER)");

    /* 4. Step through death timer to checkpoint respawn -> StageInit_Zone6Act1 restoration */
    for (f = 0; f < 140; ++f) {
        step_full_frame(&w, &p, &tctx, act, 0u, 0u, (sn_u8)f);
        if (p.dead_timer == 0u) break;
    }
    CHECK(p.dead_timer == 0u && p.lives == 2u && p.time_over == 0u,
          "ERZ time-up death respawns Sonic with lives 3 -> 2 and time_over cleared");
    CHECK(p.cam.min_x == 0x422 &&
          (p.stage_flags & SN_STG_TIMER_REVERSED) != 0u &&
          (p.stage_flags & SN_STG_ACT_START) == 0u &&
          p.timer_secs == 300u && p.timer_sub == 0u && p.shake_active == 0u,
          "StageInit_Zone6Act1 respawn restores min_x=0x422, 5:00 reverse timer, and clears shake");
}

static void test_erz_stage_separations(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;

    /* 1. Stage 1 separation (d0=2 at (1280, 5536)) -> maxY=5568 and timer reset to 5:00 */
    {
        int saw_sep = 0;
        int saw_debris = 0;
        int finished = 0;
        setup_act(SN_ACT_Z6_1, &act, &tctx, &p, &w, 1410, 5533);
        p.boss_index = 1u;
        p.cam.min_x = 0x422;
        p.stage_flags = SN_STG_TIMER_REVERSED;
        p.prev_stage_flags = p.stage_flags;
        p.timer_secs = 123u;
        p.timer_sub = 45u;
        for (f = 0; f < 600; ++f) {
            sn_u8 di;
            step_full_frame(&w, &p, &tctx, act, SN_IN_RIGHT, 0u, (sn_u8)f);
            if (p.boss_index == 2u && w.erz_state >= 3u) {
                saw_sep = 1;
            }
            for (di = 0u; di < w.draw_count; ++di) {
                if (w.draw_objs[di].spr_id == OBJ_SPR_Z6_DEBRIS) {
                    saw_debris = 1;
                }
            }
            if (saw_sep && w.erz_state == 0u) {
                finished = 1;
                break;
            }
        }
        CHECK(saw_sep && finished,
              "ERZ d0=2 separation triggers and completes state machine (3..7 -> 0)");
        CHECK(saw_debris, "ERZ d0=2 separation spawns OBJ_SPR_Z6_DEBRIS particles");
        CHECK(p.cam.max_y == 5568 && p.cam.shift_y == 0 && p.cutscene_lock == 0u,
              "ERZ d0=2 separation locks cam.max_y=5568, zeroes shift_y, and unlocks input");
        CHECK((p.stage_flags & SN_STG_TIMER_REVERSED) != 0u &&
              (p.stage_flags & SN_STG_ACT_START) == 0u &&
              p.timer_secs == 300u && p.timer_sub == 0u,
              "ERZ d0=2 separation resets reverse countdown timer to 5:00 (300s)");

        /* Respawn after d0=2 restores max_y=5568 */
        p.timer_secs = 42u;
        sn_player_respawn(&p, &tctx);
        CHECK(p.cam.min_x == 0x422 && p.cam.max_y == 5568 && p.timer_secs == 300u,
              "StageInit_Zone6Act1 respawn at boss_index=2 restores max_y=5568 and 5:00 timer");
    }

    /* 2. Stage 2 separation (d0=3 at (3328, 3232)) -> maxY=3264 and timer reset to 5:00 */
    {
        int saw_sep = 0;
        int finished = 0;
        /* Stand on solid slope at (3246, 3221) where py+14=3235 < 3232+4 and d0=3 is in view */
        setup_act(SN_ACT_Z6_1, &act, &tctx, &p, &w, 3246, 3221);
        p.boss_index = 2u;
        p.cam.min_x = 0x422;
        p.cam.max_y = 5568;
        p.stage_flags = SN_STG_TIMER_REVERSED;
        p.prev_stage_flags = p.stage_flags;
        p.timer_secs = 99u;
        p.timer_sub = 12u;
        for (f = 0; f < 950; ++f) {
            step_full_frame(&w, &p, &tctx, act, 0u, 0u, (sn_u8)f);
            if (p.boss_index == 3u && w.erz_state >= 3u) {
                saw_sep = 1;
            }
            if (saw_sep && w.erz_state == 0u) {
                finished = 1;
                break;
            }
        }
        CHECK(saw_sep && finished,
              "ERZ d0=3 separation triggers and completes state machine (3..7 -> 0)");
        CHECK(p.cam.max_y == 3264 && p.cam.shift_y == 0 && p.cutscene_lock == 0u,
              "ERZ d0=3 separation locks cam.max_y=3264, zeroes shift_y, and unlocks input");
        CHECK((p.stage_flags & SN_STG_TIMER_REVERSED) != 0u &&
              (p.stage_flags & SN_STG_ACT_START) == 0u &&
              p.timer_secs == 300u && p.timer_sub == 0u,
              "ERZ d0=3 separation resets reverse countdown timer to 5:00 (300s)");

        /* Respawn after d0=3 restores max_y=3264 */
        p.timer_secs = 15u;
        sn_player_respawn(&p, &tctx);
        CHECK(p.cam.min_x == 0x422 && p.cam.max_y == 3264 && p.timer_secs == 300u,
              "StageInit_Zone6Act1 respawn at boss_index=3 restores max_y=3264 and 5:00 timer");
    }
}

static void test_caz_inverted_gravity(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;
    int inverted_on = 0;
    int walked_on_ceiling = 0;
    int jumped_from_ceiling = 0;
    int landed_on_ceiling = 0;
    int restored_off = 0;
    int landed_on_floor = 0;
    sn_s16 inv_cam_offset = 0;
    sn_s16 norm_cam_offset = 0;
    sn_s16 ceil_y = 0;

    /* 1. IA 109 roundtrip matching scen_z6_gravity.inputs: invert -> ceiling walk/jump/land -> restore */
    setup_act(SN_ACT_Z6_2, &act, &tctx, &p, &w, 3540, 680);
    p.ring_count = 10u;
    for (f = 0; f < 280; ++f) {
        sn_u8 held = 0u;
        sn_u8 pressed = 0u;
        if (f <= 94) {
            held = SN_IN_RIGHT;
        } else if (f >= 96 && f <= 99) {
            held = SN_IN_LEFT | SN_IN_B;
            pressed = (f == 96) ? SN_IN_B : 0u;
        } else if (f >= 100 && f <= 115) {
            held = SN_IN_LEFT;
        } else if (f >= 155 && f <= 222) {
            held = SN_IN_LEFT;
        } else if (f >= 223 && f <= 250) {
            held = SN_IN_RIGHT;
        }
        step_full_frame(&w, &p, &tctx, act, held, pressed, (sn_u8)f);

        if ((p.stage_flags & SN_STG_GRAVITY_INV) != 0u) {
            inverted_on = 1;
            if (!p.in_air && !jumped_from_ceiling && f >= 70 && f < 96) {
                walked_on_ceiling = 1;
                ceil_y = (sn_s16)(p.qWorldY >> 8);
                inv_cam_offset = p.cam.offset_y_cur;
            }
            if (walked_on_ceiling && p.in_air && f >= 96 && (sn_s16)(p.qWorldY >> 8) > (sn_s16)(ceil_y + 12)) {
                jumped_from_ceiling = 1;
            }
            if (jumped_from_ceiling && !p.in_air && f > 105 && f < 200) {
                landed_on_ceiling = 1;
            }
        } else if (inverted_on) {
            restored_off = 1;
            if (!p.in_air && f >= 235) {
                landed_on_floor = 1;
                norm_cam_offset = p.cam.offset_y_cur;
            }
        }
    }
    CHECK(inverted_on && walked_on_ceiling,
          "CAZ IA 109 toggles SN_STG_GRAVITY_INV on and Sonic lands/walks on ceiling");
    CHECK(jumped_from_ceiling && landed_on_ceiling,
          "CAZ inverted gravity supports ceiling jump (downward in world Y) and ceiling re-landing");
    CHECK(restored_off && landed_on_floor && p.hurt_air == 0u && p.dead_timer == 0u,
          "CAZ IA 109 toggles SN_STG_GRAVITY_INV off and Sonic lands safely on floor");
    CHECK(inv_cam_offset == -10 && norm_cam_offset == 10,
          "CAZ inverted gravity negates virtual camera offset_y_cur (-10 inverted vs +10 normal)");

    /* 2. Pit death at cam.min_y while inverted */
    setup_act(SN_ACT_Z6_2, &act, &tctx, &p, &w, 3600, 650);
    p.stage_flags |= SN_STG_GRAVITY_INV;
    p.prev_stage_flags = p.stage_flags;
    p.cam.min_y = 200;
    p.qWorldY = SN_Q(202);
    p.in_air = 1u;
    p.qSpeedAirY = 0x0400; /* moves qWorldY upward past min_y under inverted gravity */
    step_full_frame(&w, &p, &tctx, act, 0u, 0u, 0u);
    CHECK(p.dead_timer > 0u,
          "CAZ inverted gravity triggers pit death when qWorldY <= cam.min_y");

    /* 3. Production spr_render_prepare sets SPR_VFLIP on Sonic OAM when SN_STG_GRAVITY_INV is active */
    {
        sn_u8 first_sonic_slot = 0u;
        sn_u8 sonic_cnt;
        sn_u8 i;
        int norm_has_vflip = 0;
        int inv_all_vflip = 1;
        int inv_seen_sonic = 0;

        setup_act(SN_ACT_Z6_2, &act, &tctx, &p, &w, 3540, 680);
        spr_render_init();
        p.anim_frame = SN_FRAME_IDLE;
        p.in_air = 0u;
        p.ground_mode = 0u;
        p.ring_count = 0u;
        sn_camera_set_active_view(3460, 620);
        p.cam_x = 3460;
        p.cam_y = 620;

        /* Normal gravity: HUD emits 12 sprites (1 ring icon + 1 digit + 4 time + 5 life + 1 life digit) */
        first_sonic_slot = 12u;
        sonic_cnt = g_nghz1_sonic_frame_count[SN_FRAME_IDLE];
        spr_render_prepare(&p, &w, act, 0u);
        for (i = 0u; i < sonic_cnt; ++i) {
            sn_u8 fl1 = g_shadow_oam[((sn_u16)(first_sonic_slot + i) << 2) + 1u];
            if ((fl1 & SPR_VFLIP) != 0u) {
                norm_has_vflip = 1;
            }
        }

        /* Inverted gravity: every Sonic metacell must carry SPR_VFLIP */
        p.stage_flags |= SN_STG_GRAVITY_INV;
        spr_render_prepare(&p, &w, act, 1u);
        for (i = 0u; i < sonic_cnt; ++i) {
            sn_u8 fl1 = g_shadow_oam[((sn_u16)(first_sonic_slot + i) << 2) + 1u];
            if (fl1 != 0u) {
                inv_seen_sonic = 1;
                if ((fl1 & SPR_VFLIP) == 0u) {
                    inv_all_vflip = 0;
                }
            }
        }
        CHECK(!norm_has_vflip && inv_seen_sonic && inv_all_vflip,
              "CAZ spr_render_prepare sets SPR_VFLIP on Sonic OAM iff SN_STG_GRAVITY_INV is active");
    }
}

static void test_boss6_egg_snake(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ6 b6;
    int f;
    int entered_combat = 0;
    int saw_slam_flip = 0;
    int saw_hurt_on_spikes = 0;
    int saw_bridge_collapse = 0;
    int saw_outro_clear = 0;
    sn_u16 max_boss_cells = 0u;

    /* 1. Arena lock, intro sequence, Boss 6 BGM, and entry into SN_B6_COMBAT */
    setup_act(SN_ACT_Z6_2, &act, &tctx, &p, &w, 9980, 1890);
    sn_boss_z6_init(&b6, act);
    p.ring_count = 10u;
    p.cam.x = 9744;
    p.cam.y = 1792;
    p.cam_x = 9744;
    p.cam_y = 1792;

    for (f = 0; f < 320; ++f) {
        sn_u8 di;
        sn_u16 boss_cells = 0u;
        sn_entities_begin_frame(&w);
        sn_player_update_camera(&p, tctx.map);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        sn_boss_z6_step(&b6, &p, &w, act);
        sn_player_step_after_cam(&p, &tctx, (f < 20) ? SN_IN_RIGHT : 0u, 0u,
                                 act->ring_x, act->ring_y, act->ring_count);
        sn_entities_step_post_player(&w, &p);
        for (di = 0u; di < w.draw_count; ++di) {
            sn_u16 sid = w.draw_objs[di].spr_id;
            if (sid >= OBJ_SPR_BOSS6_BODY && sid <= OBJ_SPR_BOSS6_PROJ_1) {
                boss_cells = (sn_u16)(boss_cells + g_nghz1_obj_frame_count[sid]);
            }
        }
        if (boss_cells > max_boss_cells) max_boss_cells = boss_cells;
        if (b6.state == SN_B6_COMBAT && b6.combat_ready == 1u) {
            entered_combat = 1;
            break;
        }
    }
    CHECK(entered_combat, "Boss 6 intro completes into SN_B6_COMBAT with combat_ready=1");
    CHECK((g_bgm_mask & (1UL << SN_BGM_BOSS_6)) != 0UL,
          "Boss 6 intro starts SN_BGM_BOSS_6");
    CHECK(p.cam.min_x == 9968 && p.cam.max_x == 10288 && p.cam.min_y == 1792 && p.cam.max_y == 1952,
          "Boss 6 locks arena camera bounds (9968..10288, 1792..1952)");

    /* 2. Spikes-up (body_var=3) hurtbox damages Sonic without incrementing hits */
    {
        sn_s16 bwx = (sn_s16)(act->boss_spawn_x + (sn_s16)(b6.qx >> 8) + b6.rel_x);
        sn_s16 bwy = (sn_s16)(1920 + (sn_s16)(b6.qy >> 8) + b6.rel_y);
        b6.body_var = 3u;
        b6.invuln = 0u;
        b6.hits = 0u;
        p.ring_count = 10u;
        p.invuln_timer = 0u;
        p.hurt_air = 0u;
        p.in_air = 1u;
        p.rolling = 1u;
        p.qWorldX = SN_Q(bwx);
        p.qWorldY = SN_Q(bwy - 10);
        p.qSpeedAirX = 0x0200;
        p.qSpeedAirY = 0x0200;
        sn_entities_begin_frame(&w);
        sn_boss_z6_step(&b6, &p, &w, act);
        if (b6.hits == 0u && p.hurt_air == 1u && p.ring_count == 0u) {
            saw_hurt_on_spikes = 1;
        }
    }
    CHECK(saw_hurt_on_spikes,
          "Boss 6 spikes-up (body_var=3) hurts attacking Sonic and takes 0 damage");

    /* 3. Bouncy bridge slam near Egg Snake flips it upright (body_var 3 -> 1 -> 2, sub=2) */
    b6.state = SN_B6_COMBAT;
    b6.sub = 0u;
    b6.body_var = 3u;
    b6.angle = 0; /* sin=0 -> off_x=0 -> center segment 4 at x=10128 */
    b6.ang_spd = 0x0200;
    b6.ang_acc = 0;
    b6.mgr_active = 2u;
    b6.mgr_mode = 0u;
    b6.mgr_slam_down = 0u;
    b6.prev_in_air = 1u;
    b6.prev_air_vy = SN_Q(6);
    p.hurt_air = 0u;
    p.invuln_timer = 0u;
    p.dead_timer = 0u;
    p.ring_count = 10u;
    p.on_platform = 0u;
    p.in_air = 1u;
    p.rolling = 0u;
    p.off_x = 6;
    p.off_y = 14;
    /* Bridge segment 3 sits at x = 10000 + 3*32 = 10096 (diff=1 from boss seg 4, outside hurtbox) */
    p.qWorldX = SN_Q(10096);
    p.qWorldY = SN_Q(1920 - 20);
    p.qSpeedAirX = 0;
    p.qSpeedAirY = SN_Q(6);
    for (f = 0; f < 40; ++f) {
        sn_entities_begin_frame(&w);
        sn_boss_z6_step(&b6, &p, &w, act);
        /* Keep Sonic airborne away from boss once slam is triggered so bridge rebounds cleanly */
        if (f == 1) {
            p.qWorldX = SN_Q(10004);
            p.qWorldY = SN_Q(1850);
            p.in_air = 1u;
            p.qSpeedAirY = -0x0200;
        }
        if (b6.body_var == 2u && b6.sub == 2u) {
            saw_slam_flip = 1;
            break;
        }
    }
    CHECK(saw_slam_flip,
          "Boss 6 bouncy bridge slam (qSpeedAirY > Q(4)) rebounds and flips Egg Snake upright (body_var=2)");

    /* 4. Weakpoint hit on upright Egg Snake (body_var=2) reflects velocity, increments hits, plays SFX */
    {
        sn_u8 si;
        sn_s16 bwx;
        sn_s16 bwy;
        sn_s16 next_ang;
        sn_s16 sinv;
        sn_s16 off_x;
        for (si = 0u; si < SN_B6_NUM_SEGS; ++si) {
            b6.seg_y[si] = 0;
        }
        b6.mgr_mode = 0u;
        next_ang = (sn_s16)((b6.angle - (sn_s16)(b6.ang_spd >> 8)) & 0x03FF);
        sinv = SN_SIN((sn_u16)next_ang);
        off_x = (sn_s16)((((sn_s32)sinv << 4) - (sn_s32)sinv) >> 11);
        bwx = (sn_s16)(act->boss_spawn_x + (sn_s16)(b6.qx >> 8) + off_x);
        bwy = (sn_s16)(1920 + (sn_s16)(b6.qy >> 8));
        reset_audio_log();
        b6.invuln = 0u;
        b6.hits = 0u;
        b6.hb_body_var = 2u; /* Previous-frame hitbox latch for SA1 1-frame weakpoint timing */
        p.in_air = 1u;
        p.rolling = 1u;
        p.off_y = 9;
        p.on_platform = 0u;
        p.hurt_air = 0u;
        p.dead_timer = 0u;
        /* Attack weakpoint hb[0]=(-18,-32,18,-12) while above bridge surface (1920-13=1907) */
        p.qWorldX = SN_Q(bwx);
        p.qWorldY = SN_Q(bwy - 26);
        p.qSpeedAirX = 0x0200;
        p.qSpeedAirY = -0x0200;
        sn_entities_begin_frame(&w);
        sn_boss_z6_step(&b6, &p, &w, act);
        CHECK(b6.hits == 1u && b6.invuln == 31u &&
              p.qSpeedAirX == -0x0200 && p.qSpeedAirY == 0x0200 &&
              (g_sfx_mask & (1UL << SN_SFX_BOSS_HIT)) != 0UL,
              "Boss 6 upright weakpoint hit increments hits, sets invuln=32->31, reflects velocity, plays BOSS_HIT");
    }

    /* 5. Peak OAM cell budget with body + eggman + laser + 5 visible bridge segments <= 36 cells */
    {
        sn_u8 di;
        sn_u16 peak_cells = 0u;
        b6.state = SN_B6_COMBAT;
        b6.body_var = 2u;
        b6.hide_eggman = 0u;
        b6.invuln = 0u;
        b6.combat_ready = 1u;
        b6.laser_cd = 0u;
        b6.laser_over = 0u;
        b6.laser_anim_t = 0u;
        b6.mgr_active = 2u;
        b6.mgr_destroyed = 0u;
        p.qWorldX = SN_Q(10004);
        p.qWorldY = SN_Q(1893);
        p.in_air = 0u;
        p.rolling = 0u;
        p.dead_timer = 0u;
        sn_camera_set_active_view(10048, 1820);
        sn_entities_begin_frame(&w);
        sn_boss_z6_step(&b6, &p, &w, act);
        for (di = 0u; di < w.draw_count; ++di) {
            sn_u16 sid = w.draw_objs[di].spr_id;
            if (sid >= OBJ_SPR_BOSS6_BODY && sid <= OBJ_SPR_BOSS6_PROJ_1) {
                peak_cells = (sn_u16)(peak_cells + g_nghz1_obj_frame_count[sid]);
            }
        }
        if (peak_cells > max_boss_cells) max_boss_cells = peak_cells;
        CHECK(max_boss_cells <= 36u && peak_cells >= 20u,
              "Boss 6 simultaneous OAM stays strictly within 36-cell budget");
    }

    /* 6. Final 8th hit -> DEFEAT_FALL -> DEFEAT_WAIT -> bridge collapse -> Eggmobile outro -> act_cleared */
    {
        sn_u8 si;
        sn_s16 next_ang;
        sn_s16 sinv;
        sn_s16 off_x;
        sn_s16 bwx;
        sn_s16 bwy;
        sn_u32 score_before = p.score;
        for (si = 0u; si < SN_B6_NUM_SEGS; ++si) {
            b6.seg_y[si] = 0;
        }
        b6.mgr_mode = 0u;
        next_ang = (sn_s16)((b6.angle - (sn_s16)(b6.ang_spd >> 8)) & 0x03FF);
        sinv = SN_SIN((sn_u16)next_ang);
        off_x = (sn_s16)((((sn_s32)sinv << 4) - (sn_s32)sinv) >> 11);
        bwx = (sn_s16)(act->boss_spawn_x + (sn_s16)(b6.qx >> 8) + off_x);
        bwy = (sn_s16)(1920 + (sn_s16)(b6.qy >> 8));
        reset_audio_log();
        b6.state = SN_B6_COMBAT;
        b6.sub = 2u;
        b6.body_var = 2u;
        b6.invuln = 0u;
        b6.hits = 7u;
        p.ring_count = 80u;
        p.emeralds_mask = 0u;
        p.act_emeralds_mask = 0u;
        p.emerald_awarded = 0u;
        p.in_air = 1u;
        p.rolling = 1u;
        p.off_y = 9;
        p.on_platform = 0u;
        p.hurt_air = 0u;
        p.dead_timer = 0u;
        p.qWorldX = SN_Q(bwx);
        p.qWorldY = SN_Q(bwy - 26);
        p.qSpeedAirX = 0x0100;
        p.qSpeedAirY = -0x0200;
        sn_entities_begin_frame(&w);
        sn_boss_z6_step(&b6, &p, &w, act);
        CHECK(b6.hits == 8u && b6.state == SN_B6_DEFEAT_FALL && p.score == score_before + 1000UL &&
              (p.stage_flags & SN_STG_ACT_START) != 0u,
              "Boss 6 8th hit enters SN_B6_DEFEAT_FALL, awards +1000 score, and pauses stage timer");

        /* Place Sonic on bridge so we observe bridge collapse drop and Eggmobile outro chase */
        p.qWorldX = SN_Q(10040);
        p.qWorldY = SN_Q(1893);
        p.qSpeedAirX = 0;
        p.qSpeedAirY = 0;
        p.in_air = 0u;
        p.rolling = 0u;
        p.on_platform = 2u;

        for (f = 0; f < 900; ++f) {
            sn_entities_begin_frame(&w);
            sn_player_update_camera(&p, tctx.map);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            sn_boss_z6_step(&b6, &p, &w, act);
            sn_player_step_after_cam(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
            sn_entities_step_post_player(&w, &p);

            if (b6.mgr_destroyed == 1u && b6.state == SN_B6_OUTRO && p.cam.max_y == 2368) {
                saw_bridge_collapse = 1;
            }
            if (b6.state == SN_B6_DONE && p.act_cleared == 1u) {
                saw_outro_clear = 1;
                break;
            }
        }
        CHECK(saw_bridge_collapse && (g_bgm_mask & (1UL << SN_BGM_BOSS_CLEAR)) != 0UL,
              "Boss 6 defeat collapses bridge (mgr_destroyed=1, max_y=2368) and plays BOSS_CLEAR");
        CHECK(saw_outro_clear && (g_sfx_mask & (1UL << SN_SFX_GOAL_CLEAR)) != 0UL &&
              p.emerald_awarded == 0u && p.emeralds_mask == 0u,
              "Boss 6 Eggmobile outro completes with GOAL_CLEAR, act_cleared=1, and 0 emerald (DV-001)");
    }
}

static void test_z6_platform_draw_y_alignment(void) {
    /*
     * Verify visual-only scaled platform draw-Y alignment <= 1 px against Sonic standing feet
     * across Z6 moving/falling/crumbling/square/conveyor platforms (IA 21, 22, 24, 55, 99).
     */
    static const struct {
        sn_u8  act_id;
        sn_s16 x;
        sn_s16 start_y;
        sn_u16 spr_id;
        const char *label;
    } k_cases[9] = {
        { SN_ACT_Z6_1, 1512, 6548, OBJ_SPR_Z6_PLAT_H_A1,  "Z6A1 IA 21 thin platform" },
        { SN_ACT_Z6_1, 1560, 6908, OBJ_SPR_Z6_PLAT_H_A1,  "Z6A1 IA 22 falling platform" },
        { SN_ACT_Z6_1, 1648, 6442, OBJ_SPR_Z6_PLAT_SQ_A1, "Z6A1 IA 55 square platform" },
        { SN_ACT_Z6_1, 1328, 5142, OBJ_SPR_Z6_CONV_W,     "Z6A1 IA 99 wide conveyor (d0=0)" },
        { SN_ACT_Z6_1, 1296, 5240, OBJ_SPR_Z6_CONV_W,     "Z6A1 IA 99 wide conveyor (d0=1)" },
        { SN_ACT_Z6_1, 1520, 5380, OBJ_SPR_Z6_CONV_S,     "Z6A1 IA 99 slim conveyor (d0=2)" },
        { SN_ACT_Z6_2, 3360, 1740, OBJ_SPR_Z6_PLAT_H_A2,  "Z6A2 IA 21 thin platform" },
        { SN_ACT_Z6_2, 6240,  844, OBJ_SPR_Z6_CRUMBLE_A2, "Z6A2 IA 24 crumbling platform" },
        { SN_ACT_Z6_2, 1440, 2090, OBJ_SPR_Z6_PLAT_SQ_A2, "Z6A2 IA 55 square platform" }
    };
    int c;

    for (c = 0; c < 9; ++c) {
        const SnActDesc *act;
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;
        int f;
        int checked = 0;
        sn_s16 max_gap = 99;

        setup_act(k_cases[c].act_id, &act, &tctx, &p, &w, k_cases[c].x, k_cases[c].start_y);
        p.in_air = 1u;
        p.qSpeedAirX = 0;
        p.qSpeedAirY = 0x0100;

        for (f = 0; f < 40; ++f) {
            sn_u8 di;
            sn_s16 best_dist = 9999;
            sn_s16 best_draw_y = 0;
            sn_player_update_camera(&p, tctx.map);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (p.on_platform == 1u && p.in_air == 0u) {
                sn_s16 px = (sn_s16)(p.qWorldX >> 8);
                sn_s16 feet_y = (sn_s16)((p.qWorldY >> 8) + 15);
                for (di = 0u; di < w.draw_count; ++di) {
                    if (w.draw_objs[di].spr_id == k_cases[c].spr_id) {
                        sn_s16 dx = (sn_s16)(w.draw_objs[di].x - px);
                        sn_s16 dy = (sn_s16)(w.draw_objs[di].y - feet_y);
                        sn_s16 dist;
                        if (dx < 0) dx = (sn_s16)(-dx);
                        if (dy < 0) dy = (sn_s16)(-dy);
                        dist = (sn_s16)(dx + dy);
                        if (dist < best_dist) {
                            best_dist = dist;
                            best_draw_y = w.draw_objs[di].y;
                        }
                    }
                }
                if (best_dist < 80) {
                    sn_s16 vis_top = (sn_s16)(best_draw_y + sprite_min_dy(k_cases[c].spr_id));
                    sn_s16 gap = (sn_s16)(vis_top - feet_y);
                    if (gap < 0) gap = (sn_s16)(-gap);
                    max_gap = gap;
                    checked = 1;
                    break;
                }
            }
            sn_player_step_after_cam(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
        }
        if (!checked || max_gap > 1) {
            fprintf(stderr, "  platform alignment detail: %s checked=%d gap=%d\n",
                    k_cases[c].label, checked, (int)max_gap);
        }
        CHECK(checked && max_gap <= 1,
              "Z6 scaled platform visual top aligns flush with Sonic standing feet (<= 1 px gap)");
    }

    /* Also check Boss 6 bouncy bridge segment visual top alignment (<= 1 px of standing feet) */
    {
        const SnActDesc *act;
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;
        SnBossZ6 b6;
        sn_u8 di;
        int checked = 0;
        sn_s16 gap = 99;

        /* Stand on segment 1 (x=10032) while Egg Snake is at right side (angle=256 -> off_x=+120) */
        setup_act(SN_ACT_Z6_2, &act, &tctx, &p, &w, 10032, 1893);
        sn_boss_z6_init(&b6, act);
        b6.state = SN_B6_COMBAT;
        b6.angle = 256;
        b6.mgr_active = 2u;
        p.in_air = 1u;
        p.qSpeedAirY = 0x0100;
        sn_camera_set_active_view(9984, 1820);
        sn_entities_begin_frame(&w);
        sn_boss_z6_step(&b6, &p, &w, act);
        if (p.on_platform == 2u && p.in_air == 0u) {
            sn_s16 feet_y = (sn_s16)((p.qWorldY >> 8) + (sn_s16)p.off_y);
            for (di = 0u; di < w.draw_count; ++di) {
                if (w.draw_objs[di].spr_id == OBJ_SPR_BOSS6_SEG && w.draw_objs[di].x == 10032) {
                    sn_s16 vis_top = (sn_s16)(w.draw_objs[di].y + sprite_min_dy(OBJ_SPR_BOSS6_SEG));
                    gap = (sn_s16)(vis_top - feet_y);
                    if (gap < 0) gap = (sn_s16)(-gap);
                    checked = 1;
                    break;
                }
            }
        }
        CHECK(checked && gap <= 1,
              "Boss 6 bridge segment visual top aligns within <= 1 px of Sonic standing feet");
    }
}

static void test_erz_trampoline_and_offsets(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    sn_u16 i;
    sn_s16 tx = 0, ty = 0;
    sn_s16 bx = 0, by = 0;
    sn_s16 bbx = 0, bby = 0;
    int found_tramp = 0, found_bw = 0, found_bb = 0;
    int draw_bw_ok = 0, draw_bb_ok = 0;

    setup_act(SN_ACT_Z6_1, &act, &tctx, &p, &w, 1224, 6504);
    for (i = 0u; i < act->ia_count; ++i) {
        if (!found_tramp && act->ia_type[i] == SN_IA_TRAMPOLINE) {
            tx = act->ia_x[i]; ty = act->ia_y[i]; found_tramp = 1;
        } else if (!found_bw && act->ia_type[i] == SN_IA_BOOSTER_WALL) {
            bx = act->ia_x[i]; by = act->ia_y[i]; found_bw = 1;
        } else if (!found_bb && act->ia_type[i] == SN_IA_BOUNCE_BLOCK) {
            bbx = act->ia_x[i]; bby = act->ia_y[i]; found_bb = 1;
        }
    }
    CHECK(found_tramp && found_bw && found_bb,
          "Z6A1 contains trampoline, wall booster, and bounce block IAs");

    /* 1. Damaged Sonic landing on trampoline clears hurt_air (no softlock) */
    if (found_tramp) {
        setup_act(SN_ACT_Z6_1, &act, &tctx, &p, &w, tx, (sn_s16)(ty - 10));
        p.in_air = 1u;
        p.hurt_air = 1u;
        p.invuln_timer = 120u;
        p.qSpeedAirY = 0x0200;
        p.qSpeedAirX = 0x0080;
        p.cam_x = (sn_s16)(tx - 120);
        p.cam_y = (sn_s16)(ty - 80);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        CHECK(p.hurt_air == 0u && p.spring_state == 2u && p.qSpeedAirY <= -0x03C0,
              "Damaged Sonic bouncing on SN_IA_TRAMPOLINE clears hurt_air and bounces upward");
    }

    /* 2. IA 47 BOOSTER_WALL draws OBJ_SPR_Z6_BOOST_VERT at ix - 8 */
    if (found_bw) {
        sn_u8 di;
        setup_act(SN_ACT_Z6_1, &act, &tctx, &p, &w, (sn_s16)(bx + 80), by);
        p.cam_x = (sn_s16)(bx - 120);
        p.cam_y = (sn_s16)(by - 80);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        for (di = 0u; di < w.draw_count; ++di) {
            if (w.draw_objs[di].spr_id == OBJ_SPR_Z6_BOOST_VERT &&
                w.draw_objs[di].x == (sn_s16)(bx - 8) && w.draw_objs[di].y == by) {
                draw_bw_ok = 1;
            }
        }
        CHECK(draw_bw_ok, "Z6A1 IA 47 BOOSTER_WALL draws OBJ_SPR_Z6_BOOST_VERT shifted -8 px");
    }

    /* 3. Z6A1 IA 25 BOUNCE_BLOCK draws OBJ_SPR_Z6_BOUNCE_A1 at iy + 3 */
    if (found_bb) {
        sn_u8 di;
        setup_act(SN_ACT_Z6_1, &act, &tctx, &p, &w, (sn_s16)(bbx + 80), bby);
        p.cam_x = (sn_s16)(bbx - 120);
        p.cam_y = (sn_s16)(bby - 80);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        for (di = 0u; di < w.draw_count; ++di) {
            if (w.draw_objs[di].spr_id == OBJ_SPR_Z6_BOUNCE_A1 &&
                w.draw_objs[di].x == bbx && w.draw_objs[di].y == (sn_s16)(bby + 3)) {
                draw_bb_ok = 1;
            }
        }
        CHECK(draw_bb_ok, "Z6A1 IA 25 BOUNCE_BLOCK draws OBJ_SPR_Z6_BOUNCE_A1 shifted +3 px");
    }
}

int main(void) {
    test_z6_metadata_and_dv001();
    test_erz_launch_countdown_and_respawn();
    test_erz_stage_separations();
    test_caz_inverted_gravity();
    test_boss6_egg_snake();
    test_z6_platform_draw_y_alignment();
    test_erz_trampoline_and_offsets();
    if (g_fail > 0) {
        fprintf(stderr, "test_z6_regression: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("test_z6_regression: PASS\n");
    return 0;
}
