/*
 * test_z7_regression.c - Zone 7 (X-Zone and The Moon Zone) targeted regression suite:
 *   1. Act metadata, dedicated X-Zone / Moon Zone palettes, DV-001 IA 102 exclusion, and boss emerald rules
 *   2. SN_IA_SMALL_FALL_BLOCK (IA 104): 30f landing delay, +0x2A gravity, <= 32f ride & frame-33 detach,
 *      OBJ_SPR_Z7_FALL_BLOCK (257u) draw emission
 *   3. X-Zone boss rush progression & 36-cell priority OAM caps:
 *      - Boss X1 Egg Wrecker (4 hits, defeat unlocks cam, <= 34 priority OAM cells)
 *      - Boss X2 Egg Drillster (gBossIndex != 0 checkpoint skip guard, 4 hits, defeat unlocks cam, <= 36 cells)
 *      - Boss X3 Egg X (rotary shield protection check, 8 hits, defeat sets act_cleared = 1, <= 34 cells)
 *   4. SN_FINAL_ZONE_CLEAR_BIT (0x40u), Moon Zone unlock/entry, and 256-byte SNDV v3 save contract
 *   5. Moon Zone Super Sonic (SN_ACT_Z7_2): 50 rings + is_super == 1, double-integration lunar movement,
 *      B-boost dash (qSpeedGround decay & vy == 0), 1-ring-per-60f drain, and 0-ring dead_timer > 0 death
 *   6. Extra Boss Super Egg Robo: WARNING unlock, capsule dash -> 8 scatter rings, head dash hits 8 -> 0,
 *      defeat stops ring drain and sets sn_boss_xtra_is_cleared == 1 & act_cleared == 1, <= 33 priority OAM cells
 *   7. Widened u16 spr_id >= 255 non-zero cell counts and distinct green Normal Shield (PAL 7) vs
 *      blue Magnetic Shield (PAL 5) palettes
 */
#include <stdio.h>
#include <string.h>
#include "sn_types.h"
#include "sn_math.h"
#include "sn_act.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_boss_z7.h"
#include "sn_boss_xtra.h"
#include "sn_scenes.h"
#include "sn_save_v2.h"
#include "sn_sfx.h"
#include "nghz_act1_gfx.h"
#include "nghz_act1_entities.h"
#include "z7_act1_gfx.h"
#include "z7_act2_gfx.h"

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

static sn_u16 sum_prio_oam_cells(const SnEntityWorld *w) {
    sn_u8 i;
    sn_u16 total = 0u;
    for (i = 0u; i < w->prio_draw_count && i < w->draw_count; ++i) {
        sn_u16 sid = w->draw_objs[i].spr_id;
        if (sid < NGHZ1_OBJ_SPR_COUNT) {
            total = (sn_u16)(total + g_nghz1_obj_frame_count[sid]);
        }
    }
    return total;
}

static SnPlatState *find_plat_by_ia(SnEntityWorld *w, sn_u16 ia_idx) {
    sn_u8 i;
    for (i = 0u; i < SN_MAX_PLATS; ++i) {
        if (w->plats[i].active && w->plats[i].ia_idx == ia_idx) {
            return &w->plats[i];
        }
    }
    return (SnPlatState *)0;
}

static void test_z7_metadata_and_dv001(void) {
    const SnActDesc *a1 = sn_act_get(SN_ACT_Z7_1);
    const SnActDesc *a2 = sn_act_get(SN_ACT_Z7_2);
    SnPlayerState p;
    sn_u16 i;
    sn_u16 found_102 = 0u;
    sn_u16 found_104 = 0u;

    CHECK(SN_ZONE_COUNT == 7u && SN_ACT_COUNT == 14u,
          "Zone 7 expands SN_ZONE_COUNT to 7 and SN_ACT_COUNT to 14");
    CHECK(a1->zone_id == SN_ZONE_Z7 && a2->zone_id == SN_ZONE_Z7,
          "Z7A1 and Z7A2 use SN_ZONE_Z7");
    CHECK(a1->has_boss == 1u && a2->has_boss == 1u,
          "Both X-Zone and The Moon Zone are boss acts");
    CHECK(a1->bgm_id == SN_BGM_Z7_1 && a2->bgm_id == SN_BGM_Z7_2,
          "Z7A1/Z7A2 map to SN_BGM_Z7_1 and SN_BGM_Z7_2");
    CHECK(a1->scr1_pals == g_z7_act1_scr1_pals && a2->scr1_pals == g_z7_act2_scr1_pals,
          "X-Zone and Moon Zone use distinct dedicated SCR1 palettes");
    CHECK(a1->spr_pals == g_z7_spr_pals && a2->spr_pals == g_moon_spr_pals,
          "X-Zone uses g_z7_spr_pals and Moon Zone uses g_moon_spr_pals");
    CHECK(a1->bg_color == 0x0410u && a2->bg_color == 0x0000u,
          "X-Zone backdrop is 0x0410 and Moon Zone backdrop is 0x0000");
    CHECK(a1->spawn_x == 104 && a1->spawn_y == 756,
          "Z7A1 X-Zone spawn is (104, 756)");
    CHECK(a2->spawn_x == 56 && a2->spawn_y == 224,
          "Z7A2 Moon Zone spawn is (56, 224)");
    CHECK(a1->water_level == 0 && a2->water_level == 0,
          "Zone 7 acts are dry stages");
    CHECK(a1->ia_count == 31u && a1->ring_count == 22u && a1->item_count == 0u && a1->enemy_count == 3u,
          "Z7A1 counts match manifest (31 IAs, 22 rings, 0 items, 3 bosses)");
    CHECK(a2->ia_count == 0u && a2->ring_count == 0u && a2->item_count == 0u && a2->enemy_count == 1u,
          "Z7A2 counts match manifest (0 IAs, 0 rings, 0 items, 1 extra boss)");

    for (i = 0u; i < a1->ia_count; ++i) {
        if (a1->ia_type[i] == SN_IA_SPECIAL_SPRING) found_102++;
        if (a1->ia_type[i] == SN_IA_SMALL_FALL_BLOCK) found_104++;
    }
    CHECK(found_102 == 0u && found_104 == 27u,
          "Z7A1 has 0 IA 102 special springs and 27 IA 104 small fall blocks");

    memset(&p, 0, sizeof(p));
    p.ring_count = 100u;
    CHECK(sn_player_try_award_act_emerald(&p, SN_ACT_Z7_1, a1->has_boss) == 0u &&
          sn_player_try_award_act_emerald(&p, SN_ACT_Z7_2, a2->has_boss) == 0u &&
          p.emeralds_mask == 0u,
          "DV-001: Zone 7 boss acts never award Chaos Emeralds");
}

static void test_z7_small_fall_block(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnPlatState *pl = (SnPlatState *)0;
    sn_s16 bx;
    sn_s16 by;
    sn_s32 qy_before_fall;
    int f;
    int landed = 0;
    int saw_intact_draw = 0;
    int saw_fall_draw = 0;
    int rode_32_ok = 1;
    int detached_at_33 = 0;
    sn_s16 detach_vy = 0;
    sn_s16 expected_detach_vy = 0;

    /* First SN_IA_SMALL_FALL_BLOCK in Z7A1 is index 0 at (392, 784) */
    act = sn_act_get(SN_ACT_Z7_1);
    CHECK(act->ia_type[0] == SN_IA_SMALL_FALL_BLOCK,
          "Z7A1 IA 0 is SN_IA_SMALL_FALL_BLOCK (IA 104)");
    bx = (sn_s16)act->ia_x[0];
    by = (sn_s16)act->ia_y[0];

    setup_act(SN_ACT_Z7_1, &act, &tctx, &p, &w, bx, (sn_s16)(by - 20));
    p.in_air = 1u;
    p.qSpeedAirX = 0;
    p.qSpeedAirY = 0x0100;

    /* 1. Land on IA 104 block -> triggers 30f delay (state=1, timer=30) and draws OBJ_SPR_Z7_FALL_BLOCK */
    for (f = 0; f < 30; ++f) {
        sn_u8 di;
        sn_entities_begin_frame(&w);
        sn_player_update_camera(&p, tctx.map);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        for (di = 0u; di < w.draw_count; ++di) {
            if (w.draw_objs[di].spr_id == OBJ_SPR_Z7_FALL_BLOCK) {
                saw_intact_draw = 1;
            }
        }
        pl = find_plat_by_ia(&w, 0u);
        if (pl && pl->state == 1u && p.on_platform == 1u && w.fall_block_stood == 0u) {
            landed = 1;
            break;
        }
        sn_player_step_after_cam(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_step_post_player(&w, &p);
    }
    CHECK(landed && pl != (SnPlatState *)0 && pl->state == 1u && pl->timer == 30u,
          "IA 104 landing sets pl->state=1 with 30-frame countdown delay");
    CHECK(saw_intact_draw == 0 && (w.z7_fall_omitted_lo & 1u) == 0u,
          "Intact/waiting X-Zone IA 104 renders via SCR1 (0 OAM, omitted bit 0 clear)");
    if (!landed || !pl) {
        return;
    }

    /* Finish the landing frame player/post step */
    sn_player_step_after_cam(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
    sn_entities_step_post_player(&w, &p);

    /* 2. Countdown 30 frames (frames 1..29 stay state==1, frame 30 transitions to state==2) */
    for (f = 1; f <= 30; ++f) {
        sn_entities_begin_frame(&w);
        sn_player_update_camera(&p, tctx.map);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        if (f == 29) {
            CHECK(pl->state == 1u && pl->timer == 1u && p.on_platform == 1u,
                  "IA 104 remains in state=1 with timer=1 on delay frame 29");
        }
        if (f == 30) {
            CHECK(pl->state == 2u && pl->timer == 0u && pl->fall_vy == 0,
                  "IA 104 transitions to falling state=2 at end of 30f delay");
        }
        sn_player_step_after_cam(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_step_post_player(&w, &p);
    }

    /* 3. Falling phase: +0x2A gravity per frame, player rides downward for <= 32 frames, detaches at frame 33 */
    qy_before_fall = p.qWorldY;
    for (f = 1; f <= 33; ++f) {
        sn_s16 expect_vy = (sn_s16)(f * 0x2A);
        sn_entities_begin_frame(&w);
        /* Keep camera centered near the falling block so offscreen cull does not hide it early */
        p.cam.x = (sn_s16)(bx - 120);
        p.cam.y = (sn_s16)((p.qWorldY >> 8) - 80);
        p.cam_x = p.cam.x;
        p.cam_y = p.cam.y;
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        {
            sn_u8 di;
            for (di = 0u; di < w.draw_count; ++di) {
                if (w.draw_objs[di].spr_id == OBJ_SPR_Z7_FALL_BLOCK) {
                    saw_fall_draw = 1;
                }
            }
        }

        if (f == 1) {
            CHECK(pl->fall_vy == 0x2A && p.on_platform == 1u && p.in_air == 0u &&
                  (w.z7_fall_omitted_lo & 1u) != 0u,
                  "IA 104 applies +0x2A fall gravity and switches from SCR1 to OAM on fall frame 1");
        } else if (f == 2) {
            CHECK(pl->fall_vy == 0x54,
                  "IA 104 accumulates +0x2A gravity on fall frame 2 (0x54)");
        }

        if (f <= 32) {
            if (p.on_platform != 1u || p.in_air != 0u || w.fall_block_stood != 0u || pl->fall_vy != expect_vy) {
                rode_32_ok = 0;
            }
        } else {
            /* Frame 33: player detaches into air with qSpeedAirY == pl->fall_vy */
            expected_detach_vy = expect_vy;
            detach_vy = p.qSpeedAirY;
            if (p.in_air == 1u && p.on_platform == 0u && w.fall_block_stood == 0xFFFFu &&
                pl->timer == 33u && p.qSpeedAirY == pl->fall_vy) {
                detached_at_33 = 1;
            }
        }
        sn_player_step_after_cam(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_step_post_player(&w, &p);
    }

    CHECK(saw_fall_draw,
          "Falling X-Zone IA 104 emits OBJ_SPR_Z7_FALL_BLOCK (257u) OAM draw object");
    CHECK(rode_32_ok && p.qWorldY > (qy_before_fall + SN_Q(50)),
          "IA 104 carries player downward for all <= 32 falling frames");
    CHECK(detached_at_33 && detach_vy == expected_detach_vy,
          "IA 104 detaches player on fall frame 33 with qSpeedAirY == pl->fall_vy (33 * 0x2A)");
}

static void test_xzone_boss_rush_and_oam(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ7 b;
    int f;
    sn_u8 h;

    /* ===== 1. Boss X1 Egg Wrecker (864, 624, 4 hits, <= 34 priority OAM cells) ===== */
    {
        int x1_combat = 0;
        int x1_done = 0;
        sn_u16 max_x1_cells = 0u;
        sn_u32 score_before;

        setup_act(SN_ACT_Z7_1, &act, &tctx, &p, &w, 770, 756);
        sn_boss_z7_init(&b, act);
        p.cam.x = 744;
        p.cam.y = 624;
        p.cam_x = 744;
        p.cam_y = 624;
        p.ring_count = 10u;

        /* Spawn and complete Boss X1 intro */
        for (f = 0; f < 300; ++f) {
            sn_u16 cells;
            sn_entities_begin_frame(&w);
            sn_boss_z7_step(&b, &p, &w, act, &tctx);
            if (p.cam.pan_active) {
                sn_camera_update(&p.cam, (sn_s16)(p.qWorldX >> 8), (sn_s16)(p.qWorldY >> 8), p.off_y, 0u, 0u);
                p.cam_x = p.cam.x;
                p.cam_y = p.cam.y;
            }
            cells = sum_prio_oam_cells(&w);
            if (cells > max_x1_cells) max_x1_cells = cells;
            if (b.active_boss == SN_BZ7_X1 && b.state == SN_BZ7_COMBAT && b.combat_ready == 1u) {
                x1_combat = 1;
                break;
            }
        }
        CHECK(x1_combat && (g_bgm_mask & (1UL << SN_BGM_BOSS_WRECKER)) != 0UL,
              "Boss X1 spawns, plays SN_BGM_BOSS_WRECKER, and enters SN_BZ7_COMBAT");
        CHECK(p.cam.min_x == 744 && p.cam.max_x == 984,
              "Boss X1 locks horizontal arena camera to 744..984");

        /* Sample active combat frames (eggman 6 + mount 2 + 4 chains 4 + native 30x32 ball 16 + thrust 1 = 29/36; SCR2 chassis 0) */
        {
            SnBossScr2View v7;
            for (f = 0; f < 160; ++f) {
                sn_u16 cells;
                p.qWorldX = SN_Q(756);
                p.qWorldY = SN_Q(760);
                p.in_air = 0u;
                p.rolling = 0u;
                sn_entities_begin_frame(&w);
                sn_boss_z7_step(&b, &p, &w, act, &tctx);
                cells = sum_prio_oam_cells(&w);
                if (cells > max_x1_cells) max_x1_cells = cells;
            }
            sn_boss_z7_get_scr2_view(&b, &v7);
            CHECK(max_x1_cells <= 36u && max_x1_cells == 29u &&
                  v7.active == 1u && v7.boss_id == (sn_u8)SN_BOSS_SCR2_Z7_X1 && v7.visible == 1u,
                  "Boss X1 priority OAM uses 29/36 cells (native 30x32 ball + thrust + chains) and exposes SCR2 chassis");
        }

        /* Deliver 4 hits -> defeat -> camera unlock */
        score_before = p.score;
        reset_audio_log();
        for (h = 0u; h < 4u; ++h) {
            b.invuln = 0u;
            p.in_air = 1u;
            p.rolling = 1u;
            p.hurt_air = 0u;
            p.dead_timer = 0u;
            p.qWorldX = SN_Q(b.cur_x);
            p.qWorldY = SN_Q(b.cur_y);
            p.qSpeedAirX = 0x0200;
            p.qSpeedAirY = 0x0200;
            sn_entities_begin_frame(&w);
            sn_boss_z7_step(&b, &p, &w, act, &tctx);
            CHECK(b.hits == (sn_u8)(h + 1u), "Boss X1 accepts hit");
        }
        CHECK(b.state == SN_BZ7_DEFEAT && p.score == score_before + 1000UL &&
              (g_sfx_mask & (1UL << SN_SFX_BOSS_EXPLODE)) != 0UL,
              "Boss X1 4th hit enters SN_BZ7_DEFEAT, awards +1000 score, plays BOSS_EXPLODE");

        for (f = 0; f < 400; ++f) {
            sn_entities_begin_frame(&w);
            sn_boss_z7_step(&b, &p, &w, act, &tctx);
            if (b.x1_done == 1u && b.active_boss == SN_BZ7_NONE) {
                x1_done = 1;
                break;
            }
        }
        CHECK(x1_done && p.cam.min_y == 0 && p.cam.max_y == (sn_s16)act->coll_map->px_height &&
              p.cam.max_x == (sn_s16)act->coll_map->px_width &&
              (g_bgm_mask & (1UL << SN_BGM_Z7_1)) != 0UL,
              "Boss X1 defeat sets x1_done=1, unlocks camera bounds, and resumes SN_BGM_Z7_1");
    }

    /* ===== 2. Boss X2 Egg Drillster (gBossIndex skip guard, 4 hits, <= 36 cells) ===== */
    {
        int x2_combat = 0;
        int x2_done = 0;
        sn_u16 max_x2_cells = 0u;
        sn_u32 score_before;
        sn_u16 i;
        sn_s16 cpx = 0, cpy = 0;
        int found_cp = 0;

        /* Verify Z7 checkpoint (IA 7, d0==1 at (1864, 424)) sets p.boss_index = 1u */
        setup_act(SN_ACT_Z7_1, &act, &tctx, &p, &w, 1864, 424);
        for (i = 0u; i < act->ia_count; ++i) {
            if (act->ia_type[i] == SN_IA_CHECKPOINT && act->ia_d0[i] == 1) {
                cpx = (sn_s16)act->ia_x[i];
                cpy = (sn_s16)act->ia_y[i];
                found_cp = 1;
                break;
            }
        }
        CHECK(found_cp, "Z7A1 contains checkpoint with d0 == 1");
        if (found_cp) {
            p.qWorldX = SN_Q(cpx);
            p.qWorldY = SN_Q(cpy);
            p.cam_x = (sn_s16)(cpx - 80);
            p.cam_y = (sn_s16)(cpy - 80);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, 0u);
            CHECK(p.boss_index == 1u,
                  "Z7A1 checkpoint (d0==1) sets p.boss_index = 1 for Boss X2 skip guard");
        }

        /* Verify Boss X2 is skipped when p.boss_index != 0 */
        sn_boss_z7_init(&b, act);
        b.x1_done = 1u;
        p.boss_index = 1u;
        p.cam.x = 1512;
        p.cam.y = 528;
        p.cam_x = 1512;
        p.cam_y = 528;
        sn_entities_begin_frame(&w);
        sn_boss_z7_step(&b, &p, &w, act, &tctx);
        CHECK(b.active_boss == SN_BZ7_NONE,
              "Boss X2 Egg Drillster skips spawning when p.boss_index != 0");

        /* Normal progression (p.boss_index == 0) spawns and runs Boss X2 */
        p.boss_index = 0u;
        p.qWorldX = SN_Q(1500);
        p.qWorldY = SN_Q(560);
        p.ring_count = 10u;
        reset_audio_log();

        for (f = 0; f < 300; ++f) {
            sn_u16 cells;
            sn_entities_begin_frame(&w);
            sn_boss_z7_step(&b, &p, &w, act, &tctx);
            if (p.cam.pan_active) {
                sn_camera_update(&p.cam, (sn_s16)(p.qWorldX >> 8), (sn_s16)(p.qWorldY >> 8), p.off_y, 0u, 0u);
                p.cam_x = p.cam.x;
                p.cam_y = p.cam.y;
            }
            cells = sum_prio_oam_cells(&w);
            if (cells > max_x2_cells) max_x2_cells = cells;
            if (b.active_boss == SN_BZ7_X2 && b.state == SN_BZ7_COMBAT && b.combat_ready == 1u) {
                x2_combat = 1;
                break;
            }
        }
        CHECK(x2_combat && (g_bgm_mask & (1UL << SN_BGM_BOSS_DRILLSTER)) != 0UL,
              "Boss X2 spawns, plays SN_BGM_BOSS_DRILLSTER, and enters SN_BZ7_COMBAT");
        CHECK(p.cam.min_x == 1480 && p.cam.max_x == 1784,
              "Boss X2 locks horizontal arena camera to 1480..1784");

        /* Sample combat frames (2 near wheels 18 + native drill 11 + eggman 6 = 35/36; SCR2 chassis 0) */
        {
            SnBossScr2View v7;
            for (f = 0; f < 40; ++f) {
                sn_u16 cells;
                p.qWorldX = SN_Q(1500);
                p.qWorldY = SN_Q(540);
                sn_entities_begin_frame(&w);
                sn_boss_z7_step(&b, &p, &w, act, &tctx);
                cells = sum_prio_oam_cells(&w);
                if (cells > max_x2_cells) max_x2_cells = cells;
            }
            sn_boss_z7_get_scr2_view(&b, &v7);
            CHECK(max_x2_cells <= 36u && max_x2_cells == 35u &&
                  v7.active == 1u && v7.boss_id == (sn_u8)SN_BOSS_SCR2_Z7_X2 && v7.visible == 1u,
                  "Boss X2 priority OAM uses 35/36 cells in combat and exposes active SCR2 chassis");
        }

        /* Deliver 4 hits -> defeat -> camera unlock */
        score_before = p.score;
        reset_audio_log();
        for (h = 0u; h < 4u; ++h) {
            b.invuln = 0u;
            p.in_air = 1u;
            p.rolling = 1u;
            p.hurt_air = 0u;
            p.dead_timer = 0u;
            p.qWorldX = SN_Q(b.cur_x);
            p.qWorldY = SN_Q(b.cur_y);
            p.qSpeedAirX = 0x0200;
            p.qSpeedAirY = 0x0200;
            sn_entities_begin_frame(&w);
            sn_boss_z7_step(&b, &p, &w, act, &tctx);
            CHECK(b.hits == (sn_u8)(h + 1u), "Boss X2 accepts hit");
        }
        CHECK(b.state == SN_BZ7_DEFEAT && p.score == score_before + 1000UL &&
              (g_sfx_mask & (1UL << SN_SFX_BOSS_EXPLODE)) != 0UL,
              "Boss X2 4th hit enters SN_BZ7_DEFEAT, awards +1000 score, plays BOSS_EXPLODE");

        for (f = 0; f < 700; ++f) {
            sn_entities_begin_frame(&w);
            sn_boss_z7_step(&b, &p, &w, act, &tctx);
            if (b.x2_done == 1u && b.active_boss == SN_BZ7_NONE) {
                x2_done = 1;
                break;
            }
        }
        CHECK(x2_done && p.cam.min_y == 0 && p.cam.max_y == (sn_s16)act->coll_map->px_height &&
              p.cam.max_x == (sn_s16)act->coll_map->px_width &&
              (g_bgm_mask & (1UL << SN_BGM_Z7_1)) != 0UL,
              "Boss X2 defeat sets x2_done=1, unlocks camera bounds, and resumes SN_BGM_Z7_1");
    }

    /* ===== 3. Boss X3 Egg X (2504, 280, 8 hits, rotary shield guard, <= 34 cells, act_cleared=1) ===== */
    {
        int x3_combat = 0;
        int x3_lowered = 0;
        int x3_done = 0;
        sn_u16 max_x3_cells = 0u;
        sn_u32 score_before;

        setup_act(SN_ACT_Z7_1, &act, &tctx, &p, &w, 2390, 400);
        sn_boss_z7_init(&b, act);
        b.x1_done = 1u;
        b.x2_done = 1u;
        p.cam.x = 2384;
        p.cam.y = 240;
        p.cam_x = 2384;
        p.cam_y = 240;
        p.ring_count = 10u;

        for (f = 0; f < 500; ++f) {
            sn_u16 cells;
            sn_entities_begin_frame(&w);
            sn_boss_z7_step(&b, &p, &w, act, &tctx);
            if (p.cam.pan_active) {
                sn_camera_update(&p.cam, (sn_s16)(p.qWorldX >> 8), (sn_s16)(p.qWorldY >> 8), p.off_y, 0u, 0u);
                p.cam_x = p.cam.x;
                p.cam_y = p.cam.y;
            }
            cells = sum_prio_oam_cells(&w);
            if (cells > max_x3_cells) max_x3_cells = cells;
            if (b.active_boss == SN_BZ7_X3 && b.state == SN_BZ7_COMBAT && b.combat_ready == 1u) {
                x3_combat = 1;
                break;
            }
        }
        CHECK(x3_combat && (g_bgm_mask & (1UL << SN_BGM_BOSS_7)) != 0UL,
              "Boss X3 spawns, plays SN_BGM_BOSS_7, and enters SN_BZ7_COMBAT");
        CHECK(p.cam.min_x == 2360 && p.cam.max_x == 2648,
              "Boss X3 locks horizontal arena camera to 2360..2648");

        /* Rotary shield raised check: bslot[4] bit 4 set -> cockpit top cannot be damaged */
        CHECK((b.bslot[4] & 4u) != 0u,
              "Boss X3 enters combat with rotary shield raised (rot_flags & 4)");
        b.invuln = 0u;
        p.in_air = 1u;
        p.rolling = 1u;
        p.hurt_air = 0u;
        p.dead_timer = 0u;
        p.qWorldX = SN_Q(b.cur_x);
        p.qWorldY = SN_Q(b.cur_y - 20);
        p.qSpeedAirX = 0x0200;
        p.qSpeedAirY = 0x0200;
        sn_entities_begin_frame(&w);
        sn_boss_z7_step(&b, &p, &w, act, &tctx);
        CHECK(b.hits == 0u,
              "Boss X3 rotary shield protects cockpit top from hits while raised");

        /* Step until rotary shield lowers naturally during an attack, tracking peak OAM cells */
        for (f = 0; f < 400; ++f) {
            sn_u16 cells;
            p.qWorldX = SN_Q(2380);
            p.qWorldY = SN_Q(400);
            p.in_air = 0u;
            p.rolling = 0u;
            p.hurt_air = 0u;
            p.invuln_timer = 0u;
            sn_entities_begin_frame(&w);
            sn_boss_z7_step(&b, &p, &w, act, &tctx);
            cells = sum_prio_oam_cells(&w);
            if (cells > max_x3_cells) max_x3_cells = cells;
            if ((b.bslot[4] & 4u) == 0u) {
                x3_lowered = 1;
                break;
            }
        }
        CHECK(x3_lowered, "Boss X3 lowers rotary shield during attack cycle");

        /* Exercise grapple claw attack with 4 visible rings to verify worst-case OAM <= 36 and SCR2 active */
        {
            SnBossScr2View v7;
            b.sub = 0x30u;
            for (f = 0; f < 220; ++f) {
                sn_u16 cells;
                p.qWorldX = SN_Q(2380);
                p.qWorldY = SN_Q(400);
                p.in_air = 0u;
                p.rolling = 0u;
                p.hurt_air = 0u;
                p.invuln_timer = 10u; /* prevent grab so claw extends fully */
                sn_entities_begin_frame(&w);
                sn_boss_z7_step(&b, &p, &w, act, &tctx);
                cells = sum_prio_oam_cells(&w);
                if (cells > max_x3_cells) max_x3_cells = cells;
            }
            sn_boss_z7_get_scr2_view(&b, &v7);
            CHECK(max_x3_cells <= 36u && max_x3_cells >= 24u &&
                  v7.active == 1u && v7.boss_id == (sn_u8)SN_BOSS_SCR2_Z7_X3,
                  "Boss X3 priority OAM stays within <= 36/36 cells even with claw & 4 rings and exposes SCR2 chassis");
        }

        /* Deliver 8 hits while rotary shield is lowered -> defeat -> act_cleared = 1 */
        score_before = p.score;
        reset_audio_log();
        for (h = 0u; h < 8u; ++h) {
            b.invuln = 0u;
            b.qslot[1] = 0L;             /* rotary lowered (rqy == 0) */
            b.bslot[4] &= (sn_u8)(~4u);  /* clear raised flag */
            p.in_air = 1u;
            p.rolling = 1u;
            p.hurt_air = 0u;
            p.dead_timer = 0u;
            p.qWorldX = SN_Q(b.cur_x);
            p.qWorldY = SN_Q(b.cur_y - 20);
            p.qSpeedAirX = 0x0200;
            p.qSpeedAirY = 0x0200;
            sn_entities_begin_frame(&w);
            sn_boss_z7_step(&b, &p, &w, act, &tctx);
            CHECK(b.hits == (sn_u8)(h + 1u), "Boss X3 accepts hit when rotary shield is lowered");
        }
        CHECK(b.state == SN_BZ7_DEFEAT && p.cutscene_lock == 1u &&
              p.score == score_before + 1000UL &&
              (g_sfx_mask & (1UL << SN_SFX_BOSS_EXPLODE)) != 0UL,
              "Boss X3 8th hit enters SN_BZ7_DEFEAT, sets cutscene_lock, awards +1000, plays BOSS_EXPLODE");

        for (f = 0; f < 500; ++f) {
            sn_entities_begin_frame(&w);
            sn_boss_z7_step(&b, &p, &w, act, &tctx);
            if (b.x3_done == 1u && b.active_boss == SN_BZ7_NONE) {
                x3_done = 1;
                break;
            }
        }
        CHECK(x3_done && p.act_cleared == 1u && (g_bgm_mask & (1UL << SN_BGM_FINAL_CLEAR)) != 0UL,
              "Boss X3 defeat sets p.act_cleared=1, x3_done=1, and plays SN_BGM_FINAL_CLEAR");
    }
}

static void test_moon_unlock_and_save_v3_size(void) {
    SnSaveData s1;
    SnSaveData s2;
    sn_u8 rec[SN_SAVE_RECORD_SIZE];

    /* 1. SN_FINAL_ZONE_CLEAR_BIT (0x40u) + Moon Zone unlock/entry */
    CHECK(SN_FINAL_ZONE_CLEAR_BIT == 0x40u,
          "SN_FINAL_ZONE_CLEAR_BIT equals 0x40u");
    CHECK(sn_moon_zone_is_unlocked(0x7Fu, 0x38u) == 0u,
          "Moon Zone locked without SN_FINAL_ZONE_CLEAR_BIT even with 7 emeralds");
    CHECK(sn_moon_zone_is_unlocked(0x3Fu, SN_FINAL_ZONE_CLEAR_BIT) == 0u,
          "Moon Zone locked with 6/7 emeralds even with SN_FINAL_ZONE_CLEAR_BIT");
    CHECK(sn_moon_zone_is_unlocked(0x7Fu, SN_FINAL_ZONE_CLEAR_BIT) == 1u,
          "Moon Zone unlocked with 7 emeralds (0x7F) and SN_FINAL_ZONE_CLEAR_BIT (0x40)");

    sn_scene_reset_stats();
    CHECK(sn_moon_zone_try_enter(0x7Fu, 0x00u) == 0u && sn_scene_play_count() == 0u,
          "sn_moon_zone_try_enter rejects entry when locked");
    CHECK(sn_moon_zone_try_enter(0x7Fu, SN_FINAL_ZONE_CLEAR_BIT) == 1u &&
          sn_scene_play_count() == 1u &&
          sn_scene_last_played() == SN_SCENE_MOON_ZONE_ENTER,
          "sn_moon_zone_try_enter succeeds when unlocked and records SN_SCENE_MOON_ZONE_ENTER");

    /* 2. 256-byte SNDV v3 save struct binary contract */
    CHECK(SN_SAVE_RECORD_SIZE == 256u && sizeof(rec) == 256u,
          "SNDV v3 serialized flash record size is strictly 256 bytes");
    CHECK(sizeof(SnSaveData) <= 256u,
          "SnSaveData in-memory struct fits within 256 bytes");

    sn_save_v2_defaults(&s1);
    s1.valid = 1u;
    s1.unlocked_act = SN_ACT_Z7_2;
    s1.zone1_cleared = 1u;
    s1.zone2_cleared = 1u;
    s1.zone3_cleared = 1u;
    s1.zones_cleared_hi = (sn_u8)(0x38u | SN_FINAL_ZONE_CLEAR_BIT);
    s1.emeralds_mask = SN_EMERALD_ALL_MASK;
    s1.act_emeralds_mask = 0x0555u;

    sn_save_v2_pack(&s1, 42UL, rec);
    CHECK(rec[4] == SN_SAVE_VERSION_V4 && rec[254] == SN_SAVE_TAG && rec[255] == SN_SAVE_COMMIT &&
          sn_save_v2_validate_record(rec) == 1u,
          "Packed SNDV v3 Zone 7 record passes CRC-16 and tag/commit validation");

    sn_save_v2_unpack(rec, &s2);
    CHECK(s2.valid == 1u && s2.unlocked_act == SN_ACT_Z7_2 &&
          s2.emeralds_mask == 0x7Fu &&
          (s2.zones_cleared_hi & SN_FINAL_ZONE_CLEAR_BIT) != 0u &&
          sn_moon_zone_is_unlocked(s2.emeralds_mask, s2.zones_cleared_hi) == 1u,
          "Unpacked SNDV v3 record preserves Zone 7 unlock and Moon Zone gate state");
}

static void test_moon_super_sonic(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossXtra bx;
    sn_s32 qx0;
    sn_s16 sc0;
    int f;
    int decay_ok = 1;

    /* 1. Initial Moon Zone Super Sonic state */
    act = sn_act_get(SN_ACT_Z7_2);
    setup_act(SN_ACT_Z7_2, &act, &tctx, &p, &w, act->spawn_x, act->spawn_y);
    sn_boss_xtra_init(&bx, &p, act);
    CHECK(p.ring_count == 50u && p.is_super == 1u && p.anim_frame == SN_FRAME_SUPER_FLY0,
          "Moon Zone starts Super Sonic at 50 rings, is_super=1, and SN_FRAME_SUPER_FLY0");

    /* 2. Double-integration lunar movement (+0x24 ground accel integrated 2x -> +0x48 qWorldX) */
    qx0 = p.qWorldX;
    sc0 = sn_boss_xtra_scroll_x(&bx);
    sn_entities_begin_frame(&w);
    sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, SN_IN_RIGHT, 0u);
    CHECK(p.qSpeedGround == 0x0024 && p.qSpeedAirX == 0x0024 && (p.qWorldX - qx0) == 0x0048,
          "Super Sonic ground acceleration integrates position twice per frame (+0x24 -> +0x48)");
    CHECK(sn_boss_xtra_scroll_x(&bx) == (sn_s16)(sc0 + 8),
          "Moon Zone lunar floor scroll advances +8 px per frame");

    /* 3. B-boost dash (control_swap=1 -> SN_IN_B = boost): qSpeedGround=Q(4) decay -0x40/f & vy==0 */
    p.control_swap = 1u;
    p.in_air = 1u;
    p.qSpeedAirY = -0x0200;
    reset_audio_log();
    sn_entities_begin_frame(&w);
    sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, SN_IN_B, SN_IN_B);
    CHECK(bx.dash_active == 1u && bx.dash_cd == 8u &&
          p.qSpeedGround == 0x0400 && p.qSpeedAirY == 0 &&
          (g_sfx_mask & (1UL << SN_SFX_ATTACK)) != 0UL,
          "Super Sonic B-boost dash sets dash_active=1, qSpeedGround=Q(4), vy=0, and plays ATTACK SFX");

    for (f = 1; f <= 16; ++f) {
        sn_s16 expect_spd = (sn_s16)(0x0400 - (f * 0x0040));
        sn_entities_begin_frame(&w);
        sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
        if (p.qSpeedGround != expect_spd || p.qSpeedAirY != 0) {
            decay_ok = 0;
        }
        if (f < 16 && bx.dash_active != 1u) {
            decay_ok = 0;
        }
        if (f == 16 && bx.dash_active != 0u) {
            decay_ok = 0;
        }
    }
    CHECK(decay_ok,
          "Super Sonic B-boost dash decays qSpeedGround by 0x40/f for 16 frames with vy == 0");

    /* 4. 1-ring-per-60f drain (ring_timer starts at 1 -> first tick at frame 59, next at 119) */
    setup_act(SN_ACT_Z7_2, &act, &tctx, &p, &w, act->spawn_x, act->spawn_y);
    sn_boss_xtra_init(&bx, &p, act);
    for (f = 0; f < 58; ++f) {
        sn_entities_begin_frame(&w);
        sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
    }
    CHECK(p.ring_count == 50u,
          "Super Sonic retains 50 rings before 60th drain tick");
    sn_entities_begin_frame(&w);
    sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
    CHECK(p.ring_count == 49u,
          "Super Sonic drains 1 ring at 60f boundary (50 -> 49)");
    for (f = 0; f < 60; ++f) {
        sn_entities_begin_frame(&w);
        sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
    }
    CHECK(p.ring_count == 48u,
          "Super Sonic drains 1 ring every 60 frames (49 -> 48)");

    /* 5. 0-ring death sets dead_timer > 0 and enters dead_phase */
    p.ring_count = 1u;
    bx.ring_timer = 59u;
    p.dead_timer = 0u;
    sn_entities_begin_frame(&w);
    sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
    CHECK(p.ring_count == 0u && p.dead_timer > 0u,
          "Super Sonic hitting 0 rings sets dead_timer > 0");
    sn_entities_begin_frame(&w);
    sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
    CHECK(bx.dead_phase == 1u && p.anim_frame == SN_FRAME_DEATH,
          "Super Sonic 0-ring death transitions to dead_phase=1 and SN_FRAME_DEATH");
}

static void test_boss_xtra_super_egg_robo_and_oam(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossXtra bx;
    sn_u16 max_xtra_cells = 0u;
    int f;
    int landed = 0;
    int cap_spawned = 0;
    sn_u8 h;
    sn_u16 rings_at_defeat;

    act = sn_act_get(SN_ACT_Z7_2);
    setup_act(SN_ACT_Z7_2, &act, &tctx, &p, &w, act->spawn_x, act->spawn_y);
    sn_boss_xtra_init(&bx, &p, act);

    /* 1. WARNING banner unlock after 128 frames (clears SER_FLAG_WAIT 0x00400000) */
    CHECK((bx.flags58 & 0x00400000UL) != 0UL,
          "Super Egg Robo starts locked behind WARNING flag (0x00400000)");
    for (f = 0; f < 128; ++f) {
        sn_entities_begin_frame(&w);
        sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
    }
    CHECK((bx.flags58 & 0x00400000UL) != 0UL && bx.warn_timer == 128u,
          "Super Egg Robo stays locked for the first 128 WARNING frames");
    sn_entities_begin_frame(&w);
    sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
    CHECK((bx.flags58 & 0x00400000UL) == 0UL,
          "Super Egg Robo clears WARNING wait flag at warn_timer == 128");

    /* 2. Fly-in and lunar landing into state 3 + priority OAM cap measurement (<= 33) */
    for (f = 0; f < 400; ++f) {
        sn_u16 cells;
        p.ring_count = 50u;
        p.qWorldX = SN_Q(80);
        p.qWorldY = SN_Q(180);
        sn_entities_begin_frame(&w);
        sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
        cells = sum_prio_oam_cells(&w);
        if (cells > max_xtra_cells) max_xtra_cells = cells;
        if (bx.state == 3u) {
            landed = 1;
            break;
        }
    }
    CHECK(landed, "Super Egg Robo flies in and lands into combat state 3");

    /* Step until a capsule spawns & enters tracking state (state >= 2), sampling combat OAM across states */
    for (f = 0; f < 360; ++f) {
        sn_u16 cells;
        p.ring_count = 50u;
        p.qWorldX = SN_Q(80);
        p.qWorldY = SN_Q(180);
        p.invuln_timer = 10u;
        sn_entities_begin_frame(&w);
        sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
        cells = sum_prio_oam_cells(&w);
        if (cells > max_xtra_cells) max_xtra_cells = cells;
        if (bx.caps[0].state >= 2u && bx.caps[0].state <= 3u) {
            cap_spawned = 1;
            break;
        }
    }
    CHECK(cap_spawned, "Super Egg Robo spawns ring/trap capsule after 240f interval");

    /* Sample state 6/7 (both fists drawn) priority OAM as well */
    {
        sn_u8 saved_st = bx.state;
        sn_u8 saved_nst = bx.next_state;
        sn_u16 cells;
        bx.state = 6u;
        bx.next_state = 6u;
        p.qWorldX = SN_Q(300);
        p.qWorldY = SN_Q(180);
        sn_entities_begin_frame(&w);
        sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
        cells = sum_prio_oam_cells(&w);
        if (cells > max_xtra_cells) max_xtra_cells = cells;
        bx.state = saved_st;
        bx.next_state = saved_nst;
    }
    CHECK(max_xtra_cells <= 12u && max_xtra_cells >= 4u,
          "Super Egg Robo OAM drops to 4..12 cells (body/head/legs on SCR1, >=20 OAM sprites freed)");

    /* 2b. Verify SCR1 Giant Boss getters and SN_BV_MOON_FRAMING dual-BG midpoint camera */
    {
        SnViewCam vc;
        SnCamera moon_cam = p.cam;
        sn_s16 tx = sn_boss_xtra_torso_x(&bx);
        sn_s16 ty = sn_boss_xtra_torso_y(&bx);
        sn_s16 saved_cam_x;
        sn_s16 saved_cam_y;
        sn_s16 px_test;
        sn_s16 py_test = ty;
        /* Place virtual 240x160 GBA camera in standard combat framing (boss ~192 px right of cam.x) */
        moon_cam.x = (tx > 192) ? (sn_s16)(tx - 192) : 0;
        moon_cam.y = (ty > 80) ? (sn_s16)(ty - 80) : 0;
        saved_cam_x = moon_cam.x;
        saved_cam_y = moon_cam.y;
        px_test = (sn_s16)(moon_cam.x + 80);
        sn_view_cam_reset(&vc);
        sn_camera_set_boss_view(SN_BV_MOON_FRAMING, tx, ty);
        sn_view_cam_update(&vc, &moon_cam, px_test, py_test, 0u, 1u);
        CHECK(moon_cam.x == saved_cam_x && moon_cam.y == saved_cam_y,
              "SN_BV_MOON_FRAMING never mutates virtual SnCamera simulation bounds");
        CHECK(px_test >= (sn_s16)(vc.vx + 14) && px_test <= (sn_s16)(vc.vx + SN_VIEW_W - 14),
              "SN_BV_MOON_FRAMING keeps Super Sonic inside 160x120 with >=14px horizontal margin");
        CHECK(tx >= vc.vx && tx <= (sn_s16)(vc.vx + SN_VIEW_W),
              "SN_BV_MOON_FRAMING frames SCR1 Giant Super Egg Robo inside 160x120");
        CHECK(sn_boss_xtra_is_visible(&bx) == 1u && sn_boss_xtra_is_hurt_flash(&bx) == 0u,
              "SCR1 Giant Super Egg Robo reports visible=1 and hurt_flash=0 during active combat");
        bx.invuln = 16u;
        bx.stage_time = 2uL;
        CHECK(sn_boss_xtra_is_hurt_flash(&bx) == 1u,
              "SCR1 Giant Super Egg Robo reports hurt_flash=1 on invuln flash ticks");
        bx.invuln = 0u;
    }

    /* 3. Capsule dash destroys capsule and spawns 8 scattered rings */
    if (cap_spawned) {
        reset_audio_log();
        w.scatter_active = 0u;
        memset(w.scatter, 0, sizeof(w.scatter));
        p.qWorldX = bx.caps[0].qx;
        p.qWorldY = bx.caps[0].qy;
        p.dead_timer = 0u;
        bx.captured = 0u;
        bx.dash_active = 1u;
        p.qSpeedGround = 0x0400;
        sn_entities_begin_frame(&w);
        sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
        CHECK(bx.caps[0].state == 0u && w.scatter_active == 8u &&
              (g_sfx_mask & (1UL << SN_SFX_POP)) != 0UL,
              "Dashing into Extra Boss capsule destroys it and spawns 8 scattered rings");
    }

    /* 4. Head dash vulnerability (hp 8 -> 0) and defeat sequence */
    w.scatter_active = 0u;
    memset(w.scatter, 0, sizeof(w.scatter));
    bx.state = 3u;
    bx.next_state = 3u;
    bx.hp = 8u;
    bx.flags58 &= ~0x00000080UL;
    bx.part_u76[0] = 0u;
    bx.part_u70[0] = 0u;
    p.ring_count = 35u;
    p.dead_timer = 0u;
    reset_audio_log();

    for (h = 0u; h < 8u; ++h) {
        sn_s16 hx = (sn_s16)((bx.qx >> 8) + 4);
        sn_s16 hy = (sn_s16)((bx.qy >> 8) + bx.base_y - 28);
        bx.invuln = 0u;
        bx.dash_active = 1u;
        bx.knock_spin = 0u;
        bx.part_u76[0] = 0u;
        bx.part_u70[0] = 0u;
        p.qWorldX = SN_Q(hx);
        p.qWorldY = SN_Q(hy - 12);
        p.qSpeedGround = 0x0400;
        p.qSpeedAirX = 0x0400;
        p.qSpeedAirY = 0;
        p.invuln_timer = 0u;
        p.dead_timer = 0u;
        sn_entities_begin_frame(&w);
        sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
        CHECK(bx.hp == (sn_u8)(7u - h), "Super Egg Robo head dash decrements hp (8 -> 0)");
    }

    CHECK(bx.hp == 0u && bx.state == 13u && (bx.flags58 & 0x00000080UL) != 0UL &&
          (p.stage_flags & SN_STG_ACT_START) != 0u &&
          (g_sfx_mask & (1UL << SN_SFX_BOSS_HIT)) != 0UL &&
          (g_sfx_mask & (1UL << SN_SFX_BOSS_EXPLODE)) != 0UL,
          "Super Egg Robo 8th hit triggers defeat state 13, pauses timer, plays BOSS_EXPLODE");

    /* 5. Defeat stops ring drain and completes fade -> cleared=1, act_cleared=1, EXTRA_CLEAR */
    rings_at_defeat = p.ring_count;
    reset_audio_log();
    for (f = 0; f < 240; ++f) {
        sn_entities_begin_frame(&w);
        sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
    }
    CHECK(p.ring_count == rings_at_defeat,
          "Super Egg Robo defeat stops Super Sonic ring drain");
    CHECK(sn_boss_xtra_is_cleared(&bx) == 1u && p.act_cleared == 1u &&
          sn_boss_xtra_results_bonus(&bx) > 0UL &&
          (g_bgm_mask & (1UL << SN_BGM_EXTRA_CLEAR)) != 0UL,
          "Super Egg Robo defeat fade sets cleared=1, act_cleared=1, results bonus, and plays EXTRA_CLEAR");
}

static void test_u16_spr_ids_and_shield_palettes(void) {
    sn_u16 sid;
    int all_high_nonzero = 1;
    sn_u8 pal_norm_shield;
    sn_u8 pal_mag_shield;
    sn_u8 pal_norm_item;
    sn_u8 pal_mag_item;

    CHECK(NGHZ1_OBJ_SPR_COUNT == 357u && NGHZ1_SONIC_FRAME_COUNT == 122u,
          "Widened tables contain 357 object sprites and 122 Sonic/Super Sonic/HalfPipe frames");
    {
        /* Guard against OAM script truncation clamping Sonic aid 0 heel-kick (idle10..12) to idle5 */
        int heel_distinct = 0;
        sn_u16 s5 = g_nghz1_sonic_frame_start[SN_SFRAME_IDLE5];
        sn_u16 s11 = g_nghz1_sonic_frame_start[SN_SFRAME_IDLE11];
        sn_u8 c5 = g_nghz1_sonic_frame_count[SN_SFRAME_IDLE5];
        sn_u8 c11 = g_nghz1_sonic_frame_count[SN_SFRAME_IDLE11];
        if (c5 != c11) {
            heel_distinct = 1;
        } else {
            sn_u16 ci;
            for (ci = 0u; ci < (sn_u16)c5 * 8u; ++ci) {
                if (g_nghz1_sonic_tiles[s5 * 8u + ci] != g_nghz1_sonic_tiles[s11 * 8u + ci]) {
                    heel_distinct = 1;
                    break;
                }
            }
        }
        CHECK(heel_distinct,
              "Sonic aid 0 heel-kick idle11 has distinct tile data from idle5 (not script-truncated)");
    }
    CHECK(OBJ_SPR_ITEM_MAG_SHIELD == 255u && OBJ_SPR_ITEM_INVINC == 256u &&
          OBJ_SPR_Z7_FALL_BLOCK == 257u && OBJ_SPR_XTRA_TORSO_0 == 293u &&
          OBJ_SPR_CHAOS_EMERALD == 309u && OBJ_SPR_SPINDASH_DUST_0 == 310u &&
          OBJ_SPR_GRIND_SPARK_1 == 315u && OBJ_SPR_INVINC_SPARKLE_0 == 316u &&
          OBJ_SPR_CPZ_FLIPPER_V == 318u && OBJ_SPR_CPZ_FLIPPER_V_KICK == 319u &&
          OBJ_SPR_ITEMBOX_1UP_TAILS == 346u && OBJ_SPR_ITEMBOX_1UP_KNUX == 347u &&
          OBJ_SPR_ITEMBOX_1UP_AMY == 348u && OBJ_SPR_IMZ_SPR_PLAT == 349u &&
          OBJ_SPR_IMZ_SPR_PLAT_EX == 350u,
          "Key Zone 7, monitor, Chaos Emerald, VFX, CPZ flipper, char 1-UP, and IMZ spring plat IDs match");

    CHECK(g_nghz1_obj_frame_count[OBJ_SPR_ITEM_MAG_SHIELD] > 0u &&
          g_nghz1_obj_frame_count[OBJ_SPR_ITEM_INVINC] > 0u &&
          g_nghz1_obj_frame_count[OBJ_SPR_Z7_FALL_BLOCK] > 0u &&
          g_nghz1_obj_frame_count[OBJ_SPR_XTRA_TORSO_0] > 0u &&
          g_nghz1_obj_frame_count[OBJ_SPR_CHAOS_EMERALD] == 4u &&
          g_nghz1_obj_frame_count[OBJ_SPR_SPINDASH_DUST_0] > 0u &&
          g_nghz1_obj_frame_count[OBJ_SPR_SPINDASH_BIG_0] > 0u &&
          g_nghz1_obj_frame_count[OBJ_SPR_GRIND_SPARK_0] > 0u &&
          g_nghz1_obj_frame_count[OBJ_SPR_INVINC_SPARKLE_0] == 1u &&
          g_nghz1_obj_frame_count[OBJ_SPR_INVINC_SPARKLE_1] == 1u &&
          g_nghz1_obj_frame_count[OBJ_SPR_CPZ_FLIPPER_V] > 0u &&
          g_nghz1_obj_frame_count[OBJ_SPR_CPZ_FLIPPER_V_KICK] > 0u,
          "Key spr_id >= 255 entries have non-zero K2GE cell counts (sparkles = 1 cell each)");

    for (sid = 255u; sid < NGHZ1_OBJ_SPR_COUNT; ++sid) {
        if (g_nghz1_obj_frame_count[sid] == 0u) {
            all_high_nonzero = 0;
        }
    }
    CHECK(all_high_nonzero, "All 65 widened sprites (255..319) have non-zero cell counts");
    CHECK(g_nghz1_obj_cell_pal[g_nghz1_obj_frame_start[OBJ_SPR_SPINDASH_DUST_0]] == 8u &&
          g_nghz1_obj_cell_pal[g_nghz1_obj_frame_start[OBJ_SPR_SPINDASH_BIG_0]] == 8u &&
          g_nghz1_obj_cell_pal[g_nghz1_obj_frame_start[OBJ_SPR_GRIND_SPARK_0]] == 8u &&
          g_nghz1_obj_cell_pal[g_nghz1_obj_frame_start[OBJ_SPR_INVINC_SPARKLE_0]] == 3u &&
          g_nghz1_obj_cell_pal[g_nghz1_obj_frame_start[OBJ_SPR_INVINC_SPARKLE_1]] == 3u,
          "Spindash/grind VFX use shared PAL 8 and Invincibility white sparkles use shared PAL 3");

    pal_norm_shield = g_nghz1_obj_cell_pal[g_nghz1_obj_frame_start[OBJ_SPR_SHIELD]];
    pal_mag_shield  = g_nghz1_obj_cell_pal[g_nghz1_obj_frame_start[OBJ_SPR_MAG_SHIELD]];
    pal_norm_item   = g_nghz1_obj_cell_pal[g_nghz1_obj_frame_start[OBJ_SPR_ITEMBOX_SHIELD]];
    pal_mag_item    = g_nghz1_obj_cell_pal[g_nghz1_obj_frame_start[OBJ_SPR_ITEM_MAG_SHIELD]];

    CHECK(pal_norm_shield == 7u && pal_mag_shield == 5u && pal_norm_shield != pal_mag_shield,
          "Normal Shield uses PAL 7 distinct from Magnetic Shield PAL 5");
    CHECK(pal_norm_item == 7u && pal_mag_item == 5u,
          "Normal Shield monitor uses PAL 7 and Magnetic Shield monitor uses PAL 5");

    /* Verify actual K2GE BGR444 colors: green PAL 7 (0x00A0) vs blue PAL 5 (0x0D74) across Z1/Z7/Moon */
    CHECK(g_nghz1_spr_pals[7u * 4u + 2u] == 0x00A0u &&
          g_z7_spr_pals[7u * 4u + 2u] == 0x00A0u &&
          g_moon_spr_pals[7u * 4u + 2u] == 0x00A0u,
          "Green Normal Shield PAL 7 (0x00A0) is shared across NGHZ, Z7, and Moon sprite palettes");
    CHECK(g_nghz1_spr_pals[5u * 4u + 2u] != g_nghz1_spr_pals[7u * 4u + 2u] &&
          g_z7_spr_pals[5u * 4u + 2u] != g_z7_spr_pals[7u * 4u + 2u] &&
          g_moon_spr_pals[5u * 4u + 2u] != g_moon_spr_pals[7u * 4u + 2u],
          "Blue Magnetic Shield PAL 5 color differs from green Normal Shield PAL 7 across palettes");
}

int main(void) {
    test_z7_metadata_and_dv001();
    test_z7_small_fall_block();
    test_xzone_boss_rush_and_oam();
    test_moon_unlock_and_save_v3_size();
    test_moon_super_sonic();
    test_boss_xtra_super_egg_robo_and_oam();
    test_u16_spr_ids_and_shield_palettes();
    if (g_fail > 0) {
        fprintf(stderr, "test_z7_regression: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("test_z7_regression: PASS\n");
    return 0;
}
