/*
 * test_aiz_regression.c - Zone 5 (Angel Island Zone) targeted regression suite:
 *   1. Act metadata, dedicated algorithmic palettes, and DV-001 IA 102 removal + ring check
 *   2. Mid/late-act Z5 gimmicks: updraft wind tunnel, quicksand, run wheel, lift,
 *      hang bar (post-player step), hiding spring, iron ball, and boulder spawner
 *   3. Z5 badniks: Leon (EN 11), Wamu (EN 13), and Mecha Knuckles (EN 26) spawn exclusion
 *   4. Boss 5 (Mecha Knuckles): intro lock, camera bounds, Phase 1 cover/hit,
 *      Phase 2 reveal + homing rocket, defeat -> Eggmobile -> capsule clear, OAM budget
 */
#include <stdio.h>
#include <string.h>
#include "sn_act.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_boss_z5.h"
#include "sn_sfx.h"
#include "nghz_act1_gfx.h"
#include "nghz_act1_entities.h"
#include "aiz_act1_gfx.h"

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
}

static void step_full_frame(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx,
                            const SnActDesc *act, sn_u8 held, sn_u8 pressed, sn_u8 tick) {
    sn_entities_begin_frame(w);
    sn_player_update_camera(p, tctx->map);
    sn_entities_step(w, p, tctx, tick);
    sn_player_step_after_cam(p, tctx, held, pressed, act->ring_x, act->ring_y, act->ring_count);
    sn_entities_step_post_player(w, p);
}

static void test_aiz_metadata_and_dv001(void) {
    const SnActDesc *a1 = sn_act_get(SN_ACT_AIZ_1);
    const SnActDesc *a2 = sn_act_get(SN_ACT_AIZ_2);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    sn_u16 i;
    sn_u16 found_102 = 0u;
    int goal_idx = -1;

    CHECK(a1->zone_id == SN_ZONE_AIZ && a2->zone_id == SN_ZONE_AIZ, "AIZ1/AIZ2 use SN_ZONE_AIZ");
    CHECK(a1->has_boss == 0u && a2->has_boss == 1u, "AIZ1 is non-boss act, AIZ2 is boss act");
    CHECK(a1->bgm_id == SN_BGM_AIZ_1 && a2->bgm_id == SN_BGM_AIZ_2, "AIZ1/AIZ2 map to SN_BGM_AIZ_1/2");
    CHECK(a1->scr1_pals == g_aiz_scr1_pals && a2->scr1_pals == g_aiz_scr1_pals, "AIZ acts use g_aiz_scr1_pals");
    CHECK(a1->spr_pals == g_aiz_spr_pals && a2->spr_pals == g_aiz_spr_pals, "AIZ acts use g_aiz_spr_pals");
    CHECK(a1->spawn_x == 104 && a1->spawn_y == 851, "AIZ1 spawn is (104, 851)");
    CHECK(a2->spawn_x == 104 && a2->spawn_y == 947, "AIZ2 spawn is (104, 947)");
    CHECK(a1->water_level == 0 && a2->water_level == 0, "AIZ acts are dry stages");
    CHECK(a2->boss_trigger_x == 8888 && a2->boss_cam_x == 9256 && a2->boss_cam_y == 1008 &&
          a2->boss_spawn_x == 9256 && a2->boss_floor_y == 1154,
          "AIZ2 Boss 5 descriptor bounds match verified SA1 values");

    for (i = 0u; i < a1->ia_count; ++i) {
        if (a1->ia_type[i] == SN_IA_SPECIAL_SPRING) found_102++;
        if (a1->ia_type[i] == SN_IA_STAGE_GOAL && goal_idx < 0) goal_idx = (int)i;
    }
    for (i = 0u; i < a2->ia_count; ++i) {
        if (a2->ia_type[i] == SN_IA_SPECIAL_SPRING) found_102++;
    }
    CHECK(found_102 == 0u, "DV-001: 0 IA 102 special-stage springs remain in AIZ1/AIZ2");
    CHECK(goal_idx >= 0, "AIZ1 contains SN_IA_STAGE_GOAL");

    if (goal_idx >= 0) {
        sn_s16 gx = (sn_s16)a1->ia_x[goal_idx];
        sn_s16 gy = (sn_s16)a1->ia_y[goal_idx];

        /* 49 rings at AIZ1 goal post: clears act, no emerald */
        setup_act(SN_ACT_AIZ_1, &a1, &tctx, &p, &w, (sn_s16)(gx + 2), gy);
        p.ring_count = 49u;
        p.qWorldX = SN_Q(gx + 2);
        p.qWorldY = SN_Q(gy);
        p.cam_x = (sn_s16)(gx - 80);
        p.cam_y = (sn_s16)(gy - 80);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        CHECK(p.act_cleared == 1u && p.emerald_awarded == 0u && p.emeralds_mask == 0u,
              "DV-001: AIZ1 goal with 49 rings clears act without awarding emerald");

        /* 50 rings at AIZ1 goal post: awards emerald bit 0 and marks SN_ACT_AIZ_1 bit */
        setup_act(SN_ACT_AIZ_1, &a1, &tctx, &p, &w, (sn_s16)(gx + 2), gy);
        p.ring_count = 50u;
        p.qWorldX = SN_Q(gx + 2);
        p.qWorldY = SN_Q(gy);
        p.cam_x = (sn_s16)(gx - 80);
        p.cam_y = (sn_s16)(gy - 80);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        CHECK(p.act_cleared == 1u && p.emerald_awarded == 1u &&
              p.emeralds_mask == 0x01u && p.act_emeralds_mask == (sn_u16)(1u << SN_ACT_AIZ_1),
              "DV-001: AIZ1 goal with 50 rings awards emerald and sets AIZ1 act bit");

        /* Repeat AIZ1 clear with 99 rings grants no duplicate emerald */
        setup_act(SN_ACT_AIZ_1, &a1, &tctx, &p, &w, (sn_s16)(gx + 2), gy);
        p.ring_count = 99u;
        p.emeralds_mask = 0x01u;
        p.act_emeralds_mask = (sn_u16)(1u << SN_ACT_AIZ_1);
        p.qWorldX = SN_Q(gx + 2);
        p.qWorldY = SN_Q(gy);
        p.cam_x = (sn_s16)(gx - 80);
        p.cam_y = (sn_s16)(gy - 80);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        CHECK(p.act_cleared == 1u && p.emerald_awarded == 0u && p.emeralds_mask == 0x01u,
              "DV-001: repeat AIZ1 clear grants no duplicate emerald");
    }

    /* AIZ2 is a boss act: never awards emerald */
    memset(&p, 0, sizeof(p));
    p.ring_count = 100u;
    CHECK(sn_player_try_award_act_emerald(&p, SN_ACT_AIZ_2, a2->has_boss) == 0u &&
          p.emerald_awarded == 0u && p.emeralds_mask == 0u,
          "DV-001: AIZ2 boss act rejects emerald award even with 100 rings");
}

static void test_aiz_mid_late_gimmicks(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;

    /* 1. AIZ1 Updraft wind tunnel (IA 90 at x=3072, y=1224..1480) + updraft debris (IA 97) */
    {
        sn_s16 min_y = 9999;
        int saw_debris = 0;
        setup_act(SN_ACT_AIZ_1, &act, &tctx, &p, &w, 3056, 1460);
        for (f = 0; f < 120; ++f) {
            sn_u8 di;
            sn_s16 py;
            sn_u8 held = (f < 80) ? SN_IN_RIGHT : SN_IN_LEFT;
            step_full_frame(&w, &p, &tctx, act, held, 0u, (sn_u8)f);
            py = (sn_s16)(p.qWorldY >> 8);
            if (py < min_y) min_y = py;
            for (di = 0u; di < w.draw_count; ++di) {
                if (w.draw_objs[di].spr_id == OBJ_SPR_AIZ_DEBRIS) {
                    saw_debris = 1;
                }
            }
        }
        CHECK(min_y <= 1360, "AIZ1 updraft wind tunnel (IA 90) lifts Sonic upward >= 100 px");
        CHECK(saw_debris, "AIZ1 updraft debris (IA 97) emits OBJ_SPR_AIZ_DEBRIS");
    }

    /* 2. AIZ1 Quicksand (IA 27 at 4416, 904) sinks and allows jump escape */
    {
        sn_s16 deepest_y = 0;
        sn_s16 post_jump_y = 9999;
        setup_act(SN_ACT_AIZ_1, &act, &tctx, &p, &w, 4448, 900);
        for (f = 0; f < 80; ++f) {
            sn_u8 held = (f >= 50 && f <= 62) ? SN_IN_B : 0u;
            sn_u8 pressed = (f == 50) ? SN_IN_B : 0u;
            sn_s16 py;
            step_full_frame(&w, &p, &tctx, act, held, pressed, (sn_u8)f);
            py = (sn_s16)(p.qWorldY >> 8);
            if (f < 50 && py > deepest_y) deepest_y = py;
            if (f >= 50 && py < post_jump_y) post_jump_y = py;
        }
        CHECK(deepest_y > 904, "AIZ1 quicksand (IA 27) sinks Sonic below surface y=904");
        CHECK(post_jump_y < deepest_y - 16, "AIZ1 quicksand lets Sonic jump upward out of sand");
    }

    /* 3. AIZ1 Run Wheel (IA 86 at 2704, 848) advances wheel_qpos and draws wheel sprite */
    {
        int rode_wheel = 0;
        int saw_wheel_spr = 0;
        sn_s32 max_qpos = 0;
        setup_act(SN_ACT_AIZ_1, &act, &tctx, &p, &w, 2704, 820);
        for (f = 0; f < 90; ++f) {
            sn_u8 di;
            step_full_frame(&w, &p, &tctx, act, SN_IN_RIGHT, 0u, (sn_u8)f);
            if (w.wheel_ia_idx != 0xFFFFu && w.wheel_riding) rode_wheel = 1;
            if (w.wheel_qpos > max_qpos) max_qpos = w.wheel_qpos;
            for (di = 0u; di < w.draw_count; ++di) {
                if (w.draw_objs[di].spr_id == OBJ_SPR_AIZ_RUN_WHEEL_0 ||
                    w.draw_objs[di].spr_id == OBJ_SPR_AIZ_RUN_WHEEL_1) {
                    saw_wheel_spr = 1;
                }
            }
        }
        CHECK(rode_wheel && max_qpos > 0, "AIZ1 Run Wheel (IA 86) catches Sonic and advances wheel_qpos");
        CHECK(saw_wheel_spr, "AIZ1 Run Wheel emits extracted OBJ_SPR_AIZ_RUN_WHEEL_0/1");
    }

    /* 4. AIZ1 Lift pulley (IA 88 at 2048, 1464) grabs, climbs, and dismounts cleanly on jump */
    {
        int grabbed = 0;
        int dismounted = 0;
        sn_s16 min_y = 9999;
        setup_act(SN_ACT_AIZ_1, &act, &tctx, &p, &w, 2046, 1462);
        for (f = 0; f < 110; ++f) {
            sn_u8 held = (f >= 80 && f <= 95) ? (SN_IN_RIGHT | SN_IN_B) : SN_IN_RIGHT;
            sn_u8 pressed = (f == 80) ? SN_IN_B : 0u;
            sn_s16 py;
            step_full_frame(&w, &p, &tctx, act, held, pressed, (sn_u8)f);
            py = (sn_s16)(p.qWorldY >> 8);
            if (w.ride_kind == 18u) {
                grabbed = 1;
                if (py < min_y) min_y = py;
            } else if (grabbed && p.ia_override == 0u) {
                dismounted = 1;
                break;
            }
        }
        CHECK(grabbed && min_y < 1410, "AIZ1 Lift (IA 88) grabs into ride_kind=18 and climbs upward");
        CHECK(dismounted, "AIZ1 Lift dismounts cleanly when Jump is pressed");
    }

    /* 5. AIZ2 Hang Bar (IA 83 at 2344, 1200) exercises post-player hook and jump release */
    {
        int grabbed = 0;
        int released = 0;
        sn_s16 max_x = 0;
        setup_act(SN_ACT_AIZ_2, &act, &tctx, &p, &w, 2320, 1185);
        for (f = 0; f < 130; ++f) {
            sn_u8 held = (f >= 101 && f <= 115) ? (SN_IN_RIGHT | SN_IN_B) : SN_IN_RIGHT;
            sn_u8 pressed = (f == 101) ? SN_IN_B : 0u;
            sn_s16 px;
            step_full_frame(&w, &p, &tctx, act, held, pressed, (sn_u8)f);
            px = (sn_s16)(p.qWorldX >> 8);
            if (w.ride_kind == 17u) {
                grabbed = 1;
                if (px > max_x) max_x = px;
            } else if (grabbed && p.ia_override == 0u) {
                released = 1;
                break;
            }
        }
        CHECK(grabbed && max_x > 2360, "AIZ2 Hang Bar (IA 83) grabs into ride_kind=17 and slides right");
        CHECK(released, "AIZ2 Hang Bar releases cleanly on Jump");
    }

    /* 6. AIZ2 late-act Hiding Spring (IA 108 at 7584, 1352) launches Sonic */
    {
        int launched = 0;
        int saw_hspring = 0;
        setup_act(SN_ACT_AIZ_2, &act, &tctx, &p, &w, 7540, 1330);
        for (f = 0; f < 90; ++f) {
            step_full_frame(&w, &p, &tctx, act, SN_IN_RIGHT, 0u, (sn_u8)f);
            if (w.hspring_ia_idx != 0xFFFFu) saw_hspring = 1;
            if (p.in_air && p.qSpeedAirY <= -0x0600) {
                launched = 1;
            }
        }
        CHECK(saw_hspring && launched, "AIZ2 late-act Hiding Spring (IA 108) triggers and launches Sonic");
    }

    /* 7. AIZ1 Iron Ball (IA 82 at 1352, 1232) emits sprite and damages Sonic with ring scatter */
    {
        int saw_ball = 0;
        int hurt_and_scattered = 0;
        setup_act(SN_ACT_AIZ_1, &act, &tctx, &p, &w, 1336, 1232);
        p.ring_count = 10u;
        for (f = 0; f < 100; ++f) {
            sn_u8 di;
            step_full_frame(&w, &p, &tctx, act, SN_IN_RIGHT, 0u, (sn_u8)f);
            for (di = 0u; di < w.draw_count; ++di) {
                if (w.draw_objs[di].spr_id == OBJ_SPR_AIZ_IRON_BALL) saw_ball = 1;
            }
            if (p.hurt_air && p.ring_count == 0u && w.scatter_active > 0u) {
                hurt_and_scattered = 1;
                break;
            }
        }
        CHECK(saw_ball, "AIZ1 Iron Ball (IA 82) emits OBJ_SPR_AIZ_IRON_BALL");
        CHECK(hurt_and_scattered, "AIZ1 Iron Ball damages Sonic and scatters rings");
    }

    /* 8. AIZ1 Boulder Spawner (IA 92 at 2944, 808) spawns active boulder and draws sprite */
    {
        int spawned_boulder = 0;
        int saw_boulder_spr = 0;
        setup_act(SN_ACT_AIZ_1, &act, &tctx, &p, &w, 2944, 808);
        for (f = 0; f < 130; ++f) {
            sn_u8 di;
            p.qWorldX = SN_Q(2944);
            p.qWorldY = SN_Q(808);
            p.cam_x = 2824;
            p.cam_y = 728;
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (w.boulder_ia_idx != 0xFFFFu) spawned_boulder = 1;
            for (di = 0u; di < w.draw_count; ++di) {
                if (w.draw_objs[di].spr_id == OBJ_SPR_AIZ_BOULDER) saw_boulder_spr = 1;
            }
        }
        CHECK(spawned_boulder && saw_boulder_spr, "AIZ1 Boulder Spawner (IA 92) spawns and draws OBJ_SPR_AIZ_BOULDER");
    }
}

static void test_aiz_badniks(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;

    /* 1. Leon (EN 11 at 712, 752 in AIZ1): extends tongue attack and hurts standing Sonic */
    {
        int saw_leon_atk = 0;
        int hurt_by_leon = 0;
        setup_act(SN_ACT_AIZ_1, &act, &tctx, &p, &w, 660, 740);
        p.ring_count = 10u;
        for (f = 0; f < 90; ++f) {
            sn_u8 di;
            step_full_frame(&w, &p, &tctx, act, SN_IN_RIGHT, 0u, (sn_u8)f);
            for (di = 0u; di < w.draw_count; ++di) {
                if (w.draw_objs[di].spr_id == OBJ_SPR_AIZ_LEON_ATK) saw_leon_atk = 1;
            }
            if (p.hurt_air && p.ring_count == 0u) {
                hurt_by_leon = 1;
                break;
            }
        }
        CHECK(saw_leon_atk, "AIZ1 Leon (EN 11) enters tongue attack and emits OBJ_SPR_AIZ_LEON_ATK");
        CHECK(hurt_by_leon, "AIZ1 Leon tongue/body damages standing Sonic");
    }

    /* 2. Leon (EN 11) defeated by rolling attack awards +100 score */
    {
        setup_act(SN_ACT_AIZ_1, &act, &tctx, &p, &w, 712, 740);
        p.qWorldX = SN_Q(712);
        p.qWorldY = SN_Q(740);
        p.rolling = 1u;
        p.cam_x = 600;
        p.cam_y = 660;
        for (f = 0; f < 10; ++f) {
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (p.score >= 100UL) break;
        }
        CHECK(p.score >= 100UL, "AIZ1 Leon (EN 11) can be defeated by rolling Sonic (+100 score)");
    }

    /* 3. Wamu (EN 13 at 928, 872 in AIZ2): emits head, body, tail sprites and moves sinusoidally */
    {
        int saw_head = 0, saw_body = 0, saw_tail = 0;
        sn_s16 min_wy = 9999, max_wy = -9999;
        setup_act(SN_ACT_AIZ_2, &act, &tctx, &p, &w, 860, 872);
        for (f = 0; f < 40; ++f) {
            sn_u8 di;
            sn_u8 j;
            p.qWorldX = SN_Q(820);
            p.qWorldY = SN_Q(872);
            p.cam_x = 760;
            p.cam_y = 792;
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            for (di = 0u; di < w.draw_count; ++di) {
                sn_u16 sid = w.draw_objs[di].spr_id;
                if (sid == OBJ_SPR_AIZ_WAMU_HEAD) saw_head = 1;
                if (sid == OBJ_SPR_AIZ_WAMU_BODY) saw_body = 1;
                if (sid == OBJ_SPR_AIZ_WAMU_TAIL) saw_tail = 1;
            }
            for (j = 0u; j < SN_MAX_ACTIVE_ENEMIES; ++j) {
                if (w.enemies[j].active && w.enemies[j].type == SN_ENEMY_WAMU) {
                    if (w.enemies[j].y < min_wy) min_wy = w.enemies[j].y;
                    if (w.enemies[j].y > max_wy) max_wy = w.enemies[j].y;
                }
            }
        }
        CHECK(saw_head && saw_body && saw_tail, "AIZ2 Wamu (EN 13) emits head, body, and tail sprites");
        CHECK(max_wy > min_wy, "AIZ2 Wamu (EN 13) flies along sinusoidal Y path");
    }

    /* 4. EN 26 (SN_ENEMY_MECHA_KNUCKLES at 9256, 1168 in AIZ2) is NOT spawned as generic badnik */
    {
        int phantom_mk = 0;
        sn_u8 j;
        setup_act(SN_ACT_AIZ_2, &act, &tctx, &p, &w, 9200, 1140);
        p.cam_x = 9160;
        p.cam_y = 1008;
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        for (j = 0u; j < SN_MAX_ACTIVE_ENEMIES; ++j) {
            if (w.enemies[j].active && w.enemies[j].type == SN_ENEMY_MECHA_KNUCKLES) {
                phantom_mk = 1;
            }
        }
        CHECK(!phantom_mk, "AIZ2 EN 26 Mecha Knuckles is excluded from generic badnik spawn");
    }
}

static void test_boss5_mecha_knuckles(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ5 b5;
    int f;
    int saw_intro_lock = 0;
    int intro_unlocked = 0;
    int saw_p1_spr = 0;
    int saw_cover = 0;
    int saw_p2_reveal = 0;
    int saw_p2_spr = 0;
    int saw_rocket_spr = 0;
    sn_u16 max_boss_cells = 0u;

    /* 1. Trigger Boss 5 intro, verify bounds, cutscene lock/unlock, and P1 sprites */
    setup_act(SN_ACT_AIZ_2, &act, &tctx, &p, &w, 9000, 1140);
    sn_boss_z5_init(&b5, act);
    p.ring_count = 10u;

    for (f = 0; f < 360; ++f) {
        sn_u8 held = (f < 140) ? SN_IN_RIGHT : 0u;
        sn_u8 di;
        sn_u16 boss_cells = 0u;
        sn_entities_begin_frame(&w);
        sn_player_update_camera(&p, tctx.map);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        sn_boss_z5_step(&b5, &p, &w, act);
        sn_player_step_after_cam(&p, &tctx, held, 0u, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_step_post_player(&w, &p);

        if (p.cutscene_lock) saw_intro_lock = 1;
        if (saw_intro_lock && !p.cutscene_lock && b5.state == SN_B5_COMBAT_IDLE) {
            intro_unlocked = 1;
        }
        for (di = 0u; di < w.draw_count; ++di) {
            sn_u16 sid = w.draw_objs[di].spr_id;
            if (sid >= OBJ_SPR_BOSS5_P1_ACT && sid <= OBJ_SPR_BOSS5_PART) {
                boss_cells = (sn_u16)(boss_cells + g_nghz1_obj_frame_count[sid]);
                if (sid >= OBJ_SPR_BOSS5_P1_ACT && sid <= OBJ_SPR_BOSS5_P1_GROUND) {
                    saw_p1_spr = 1;
                }
            }
        }
        if (boss_cells > max_boss_cells) max_boss_cells = boss_cells;
        if (intro_unlocked) break;
    }
    CHECK(saw_intro_lock && intro_unlocked, "Boss 5 intro engages cutscene_lock and unlocks into SN_B5_COMBAT_IDLE");
    CHECK(p.cam.min_x == 9256 && p.cam.max_x == 9496 && p.cam.min_y == 1008 && p.cam.max_y == 1168,
          "Boss 5 locks SA1 arena camera bounds (9256..9496, 1008..1168)");
    CHECK(saw_p1_spr, "Boss 5 Phase 1 emits real extracted OBJ_SPR_BOSS5_P1_* sprites");

    /* 2. Grounded roll attack into standing COMBAT_IDLE triggers SN_B5_COVER without HP loss */
    b5.state = SN_B5_COMBAT_IDLE;
    b5.invuln = 0u;
    b5.hp = SN_BOSS_Z5_MAX_HP;
    b5.qx = SN_Q(208);
    b5.qy = SN_Q(-28);
    p.cutscene_lock = 0u;
    p.in_air = 0u;
    p.rolling = 1u;
    p.qWorldX = SN_Q(act->boss_spawn_x + 204);
    p.qWorldY = SN_Q(act->boss_floor_y - 14);
    p.qSpeedGround = 0x0500;
    p.qSpeedAirX = 0x0500;
    p.qSpeedAirY = 0;
    sn_entities_begin_frame(&w);
    sn_boss_z5_step(&b5, &p, &w, act);
    if (b5.state == SN_B5_COVER && b5.hp == SN_BOSS_Z5_MAX_HP) {
        saw_cover = 1;
    }
    CHECK(saw_cover, "Boss 5 blocks grounded rolling attack into SN_B5_COVER without losing HP");

    /* 3. Airborne jump-attack hits Boss 5 (hp 5 -> 4 -> Phase 2 reveal on ground recovery) */
    b5.state = SN_B5_COMBAT_IDLE;
    b5.hb_ready = 1u;
    b5.phase = 0u;
    b5.invuln = 0u;
    b5.hp = (sn_u8)(SN_BOSS_Z5_PHASE2_HP + 1u);
    b5.qx = SN_Q(200);
    b5.qy = SN_Q(-28);
    p.in_air = 1u;
    p.rolling = 1u;
    p.qWorldX = SN_Q(act->boss_spawn_x + 200);
    p.qWorldY = SN_Q(act->boss_floor_y - 28);
    p.qSpeedAirX = 0x0300;
    p.qSpeedAirY = -0x0200;
    sn_entities_begin_frame(&w);
    sn_boss_z5_step(&b5, &p, &w, act);
    CHECK(b5.hp == SN_BOSS_Z5_PHASE2_HP && b5.invuln == 32u && b5.state == SN_B5_HIT,
          "Airborne attack damages Boss 5 to HP=4, sets invuln=32, enters SN_B5_HIT");

    /* Step until Boss 5 lands and reveals Phase 2 (Mecha Knuckles) */
    p.qWorldX = SN_Q(act->boss_spawn_x + 40);
    p.qWorldY = SN_Q(act->boss_floor_y - 14);
    p.in_air = 0u;
    p.rolling = 0u;
    for (f = 0; f < 160; ++f) {
        sn_u8 di;
        sn_entities_begin_frame(&w);
        sn_boss_z5_step(&b5, &p, &w, act);
        sn_entities_step(&w, &p, &tctx, (sn_u8)(f & 0xFFu));
        if (b5.phase == 1u) saw_p2_reveal = 1;
        for (di = 0u; di < w.draw_count; ++di) {
            sn_u16 sid = w.draw_objs[di].spr_id;
            if (sid >= OBJ_SPR_BOSS5_P2_IDLE && sid <= OBJ_SPR_BOSS5_P2_DEF1) saw_p2_spr = 1;
        }
        if (saw_p2_reveal && saw_p2_spr) break;
    }
    CHECK(saw_p2_reveal && saw_p2_spr, "Boss 5 transitions to Phase 2 (phase=1) at HP=4 and emits P2 sprites");

    /* 4. Phase 2 rocket launch emits OBJ_SPR_BOSS5_ROCKET and stays within 36-cell dynamic OAM budget */
    b5.phase = 1u;
    b5.state = SN_B5_LAUNCH_ROCKET;
    b5.timer = 2u;
    b5.qx = SN_Q(200);
    b5.qy = SN_Q(-28);
    b5.facing_right = 0u;
    for (f = 0; f < 60; ++f) {
        sn_u8 di;
        sn_u16 boss_cells = 0u;
        sn_entities_begin_frame(&w);
        sn_boss_z5_step(&b5, &p, &w, act);
        for (di = 0u; di < w.draw_count; ++di) {
            sn_u16 sid = w.draw_objs[di].spr_id;
            if (sid == OBJ_SPR_BOSS5_ROCKET) saw_rocket_spr = 1;
            if (sid >= OBJ_SPR_BOSS5_P1_ACT && sid <= OBJ_SPR_BOSS5_PART) {
                boss_cells = (sn_u16)(boss_cells + g_nghz1_obj_frame_count[sid]);
            }
        }
        if (boss_cells > max_boss_cells) max_boss_cells = boss_cells;
    }
    CHECK(saw_rocket_spr, "Boss 5 Phase 2 fires homing rocket and emits OBJ_SPR_BOSS5_ROCKET");
    CHECK(max_boss_cells <= 36u, "Boss 5 simultaneous OAM cell count stays within 36-cell budget");

    /* 5. Defeat -> Eggmobile -> Capsule drop/wait -> break clears AIZ2 with 0 emerald awarded */
    b5.state = SN_B5_COMBAT_IDLE;
    b5.hb_ready = 1u;
    b5.phase = 1u;
    b5.invuln = 0u;
    b5.hp = 1u;
    b5.timer = 90u;
    b5.flags = 0u;
    b5.half_w = 10u;
    b5.half_h = 14u;
    b5.qx = SN_Q(180);
    b5.qy = SN_Q(-28);
    b5.qvx = 0;
    b5.qvy = 0;
    b5.qax = 0;
    b5.qay = 0;
    b5.rk_active[0] = 0u;
    b5.rk_active[1] = 0u;
    p.hurt_air = 0u;
    p.invuln_timer = 0u;
    p.ring_count = 80u;
    p.emeralds_mask = 0u;
    p.act_emeralds_mask = 0u;
    p.emerald_awarded = 0u;
    p.in_air = 1u;
    p.rolling = 1u;
    p.qWorldX = SN_Q(act->boss_spawn_x + 180);
    p.qWorldY = SN_Q(act->boss_floor_y - 28);
    p.qSpeedAirX = 0x0200;
    p.qSpeedAirY = -0x0200;
    sn_entities_begin_frame(&w);
    sn_boss_z5_step(&b5, &p, &w, act);
    CHECK(b5.hp == 0u && b5.state == SN_B5_DEFEATED, "Final airborne hit reduces Boss 5 HP to 0 -> SN_B5_DEFEATED");

    p.qWorldX = SN_Q(act->boss_spawn_x + 40);
    p.qWorldY = SN_Q(act->boss_floor_y - 14);
    p.in_air = 0u;
    p.rolling = 0u;
    for (f = 0; f < 600; ++f) {
        sn_entities_begin_frame(&w);
        sn_player_update_camera(&p, act->coll_map);
        sn_boss_z5_step(&b5, &p, &w, act);
        sn_entities_step(&w, &p, &tctx, (sn_u8)(f & 0xFFu));
        if (w.pb_cap_state == 3u) break;
    }
    CHECK(w.pb_cap_state == 3u, "Boss 5 defeat sequence advances through Eggmobile to shared BossCapsule wait");

    /* Land on Boss Capsule top switch with 80 rings: clears act after walk+pose, awards 0 emeralds (DV-001) */
    p.qWorldX = SN_Q(w.pb_cap_wx);
    p.qWorldY = SN_Q(w.pb_cap_wy - 76 - p.off_y + 2);
    p.in_air = 1u;
    p.rolling = 1u;
    p.qSpeedAirY = 0x0200;
    for (f = 0; f < 240 && !p.act_cleared; ++f) {
        sn_entities_begin_frame(&w);
        sn_player_update_camera(&p, act->coll_map);
        sn_entities_step(&w, &p, &tctx, (sn_u8)(f & 0xFFu));
        sn_player_step_after_cam(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
    }
    CHECK(p.act_cleared == 1u && p.emerald_awarded == 0u && p.emeralds_mask == 0u,
          "Boss 5 capsule break clears AIZ2 with 0 emeralds awarded (DV-001)");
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

static void test_aiz_playtest_bugfixes(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;

    /* Bug 3: Moving platform visual draw top aligns flush with Sonic's standing feet (<= 1 px, zero hover) */
    {
        /* AIZ1 IA 55 H (3832, 1992), IA 55 V (4880, 1664), IA 21 (1384, 664), IA 85 (1408, 1600) */
        static const sn_s16 k_cases[4][4] = {
            /* { x, start_y, spr_id, ia_type } */
            { 3832, 1962, OBJ_SPR_AIZ_PLAT_LONG_H, 55 },
            { 4880, 1612, OBJ_SPR_AIZ_PLAT_LONG_V, 55 },
            { 1384,  646, OBJ_SPR_AIZ_PLAT_HORZ,   21 },
            { 1408, 1580, OBJ_SPR_AIZ_PLAT_ARROW,  85 }
        };
        int c;
        for (c = 0; c < 4; ++c) {
            sn_s16 tx = k_cases[c][0];
            sn_s16 ty = k_cases[c][1];
            sn_u16 exp_spr = (sn_u16)k_cases[c][2];
            int checked = 0;
            sn_s16 max_gap = 99;
            setup_act(SN_ACT_AIZ_1, &act, &tctx, &p, &w, tx, ty);
            p.in_air = 1u;
            p.qSpeedAirX = 0;
            p.qSpeedAirY = 0x0100;
            for (f = 0; f < 30; ++f) {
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
                        if (w.draw_objs[di].spr_id == exp_spr) {
                            sn_s16 dx = (sn_s16)(w.draw_objs[di].x - px);
                            if (dx < 0) dx = (sn_s16)(-dx);
                            if (dx < best_dist) {
                                best_dist = dx;
                                best_draw_y = w.draw_objs[di].y;
                            }
                        }
                    }
                    if (best_dist < 64) {
                        sn_s16 vis_top = (sn_s16)(best_draw_y + sprite_min_dy(exp_spr));
                        sn_s16 gap = (sn_s16)(vis_top - feet_y);
                        if (gap < 0) gap = (sn_s16)(-gap);
                        max_gap = gap;
                        checked = 1;
                        break;
                    }
                }
                sn_player_step_after_cam(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            }
            CHECK(checked && max_gap <= 1,
                  "Bug 3: AIZ moving platform visual top aligns flush with Sonic standing feet (<= 1 px gap)");
        }
    }

    /* Bug 4: Hang Bar (IA 83 at AIZ2 2344, 1200) uses HANG0/HANG1 pose (never RUN) and Y=bar_y+16 */
    {
        int grabbed = 0;
        int idle_hang_ok = 0;
        int saw_hang0 = 0;
        int saw_hang1 = 0;
        int saw_run_on_bar = 0;
        int y_aligned = 1;
        int released_spin = 0;
        setup_act(SN_ACT_AIZ_2, &act, &tctx, &p, &w, 2320, 1185);
        for (f = 0; f < 140; ++f) {
            sn_u8 held = 0u;
            sn_u8 pressed = 0u;
            if (!grabbed) {
                held = SN_IN_RIGHT;
            } else if (f < 45) {
                held = 0u; /* idle hang */
            } else if (f < 95) {
                held = SN_IN_RIGHT; /* hand-over-hand shimmy */
            } else {
                held = SN_IN_RIGHT | SN_IN_B;
                pressed = (f == 95) ? SN_IN_B : 0u;
            }
            step_full_frame(&w, &p, &tctx, act, held, pressed, (sn_u8)f);
            if (w.ride_kind == 17u) {
                sn_s16 py = (sn_s16)(p.qWorldY >> 8);
                if (!grabbed) {
                    grabbed = 1;
                } else {
                    if (py != 1216) y_aligned = 0;
                    if (held == 0u && p.anim_frame == SN_FRAME_HANG0 && p.hanging == 0u) {
                        idle_hang_ok = 1;
                    }
                    if (held == SN_IN_RIGHT) {
                        if (p.anim_frame == SN_FRAME_HANG0) saw_hang0 = 1;
                        if (p.anim_frame == SN_FRAME_HANG1) saw_hang1 = 1;
                    }
                }
                if (p.anim_frame >= SN_FRAME_RUN0 && p.anim_frame <= (SN_FRAME_RUN0 + 3u)) {
                    saw_run_on_bar = 1;
                }
            } else if (grabbed && p.ia_override == 0u) {
                if (p.anim_frame == SN_FRAME_SPIN0) {
                    released_spin = 1;
                }
                break;
            }
        }
        CHECK(grabbed && y_aligned, "Bug 4: IA 83 Hang Bar grabs cleanly at Y = bar_y + 16");
        CHECK(idle_hang_ok, "Bug 4: IA 83 idle hang uses SN_FRAME_HANG0 with hanging=0 (oracle parity)");
        CHECK(saw_hang0 && saw_hang1 && !saw_run_on_bar,
              "Bug 4: IA 83 shimmy alternates SN_FRAME_HANG0/HANG1 and never plays RUN frames");
        CHECK(released_spin, "Bug 4: IA 83 Jump release dismounts into SN_FRAME_SPIN0");
    }

    /* Bug 5: AIZ2 Claw Lift (IA 88 at 3712, 1336) airborne grab -> climb -> upward jump-off (-0x0400) -> upper ledge */
    {
        int grabbed_air = 0;
        int hang_pose_ok = 1;
        int jumped_up = 0;
        int regrabbed = 0;
        int reached_ledge = 0;
        sn_s16 hold_y = 9999;
        sn_s16 peak_y = 9999;
        setup_act(SN_ACT_AIZ_2, &act, &tctx, &p, &w, act->spawn_x, act->spawn_y);
        /* Mirror main.c live gameplay loop order: sn_player_step -> sn_entities_step -> post_player */
        p.qWorldX = SN_Q(3696);
        p.qWorldY = SN_Q(1370);
        p.in_air = 0u;
        sn_camera_init(&p.cam, tctx.map, 3696, 1370, 14);
        p.cam_x = p.cam.x;
        p.cam_y = p.cam.y;
        for (f = 0; f < 180; ++f) {
            sn_u8 held = 0u;
            sn_u8 pressed = 0u;
            sn_s16 px, py;
            if (f <= 12) {
                held = SN_IN_RIGHT | SN_IN_B;
                pressed = (f == 0) ? SN_IN_B : 0u;
            } else if (f >= 120 && f <= 140) {
                held = SN_IN_RIGHT | SN_IN_B;
                pressed = (f == 120) ? SN_IN_B : 0u;
            } else if (f > 140 && f <= 175) {
                held = SN_IN_RIGHT;
            }
            sn_player_step(&p, &tctx, held, pressed, act->ring_x, act->ring_y, act->ring_count);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            sn_entities_step_post_player(&w, &p);
            px = (sn_s16)(p.qWorldX >> 8);
            py = (sn_s16)(p.qWorldY >> 8);
            if (w.ride_kind == 18u) {
                if (jumped_up) {
                    regrabbed = 1;
                } else {
                    if (p.in_air == 1u) grabbed_air = 1;
                    if (p.anim_frame != SN_FRAME_HANG0 && p.anim_frame != SN_FRAME_HANG1) {
                        hang_pose_ok = 0;
                    }
                    hold_y = py;
                }
            } else if (grabbed_air && !jumped_up && f >= 120) {
                if (p.ia_override == 0u && p.jumping == 0u &&
                    p.qSpeedAirY == -0x0400 && p.anim_frame == SN_FRAME_SPIN0) {
                    jumped_up = 1;
                }
            }
            if (jumped_up) {
                if (py < peak_y) peak_y = py;
                if (p.in_air == 0u && px >= 3770 && py <= 1250) {
                    reached_ledge = 1;
                }
            }
        }
        CHECK(grabbed_air && hang_pose_ok,
              "Bug 5: AIZ2 Claw Lift (IA 88) preserves in_air=1 on airborne grab and displays HANG0/1 pose");
        CHECK(jumped_up && peak_y <= (sn_s16)(hold_y - 40),
              "Bug 5: Claw Lift Jump press launches Sonic upwards (-0x0400, rising >= 40 px above hold height)");
        CHECK(!regrabbed, "Bug 5: Claw Lift cooldown prevents immediate re-grab after jumping off");
        CHECK(reached_ledge, "Bug 5: Sonic lands cleanly on the upper AIZ2 ledge after jumping off Claw Lift");
    }
}

int main(void) {
    test_aiz_metadata_and_dv001();
    test_aiz_mid_late_gimmicks();
    test_aiz_badniks();
    test_boss5_mecha_knuckles();
    test_aiz_playtest_bugfixes();
    if (g_fail > 0) {
        fprintf(stderr, "test_aiz_regression: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("test_aiz_regression: PASS\n");
    return 0;
}
