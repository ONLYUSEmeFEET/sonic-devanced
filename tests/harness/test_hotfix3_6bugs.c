#include <stdio.h>
#include <stdlib.h>
#include "src/core/sn_act.h"
#include "src/core/sn_terrain.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"
#include "src/core/sn_boss_z1.h"
#include "src/core/sn_boss_z2.h"
#include "src/core/sn_boss_z3.h"
#include "build/gen_assets/nghz_act1_entities.h"
void sn_sfx_play(sn_u8 id) { (void)id; }
void sn_bgm_play(sn_u8 id) { (void)id; }

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { printf("[PASS] %s\n", msg); g_pass++; } else { printf("[FAIL] %s\n", msg); g_fail++; } } while (0)

int main(void) {
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;

    /* 1. Slope & terrain transition sticking (CPZ1 steep quarter-pipe slide-back + NGHZ1 mild hill climb + downhill wall) */
    {
        const SnActDesc *cpz1 = sn_act_get(SN_ACT_CPZ_1);
        tctx.map = cpz1->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 1348, 465);
        int slid_back = 0;
        for (int f = 0; f < 120; f++) {
            sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, NULL, NULL, 0);
            if (f > 95 && p.qSpeedGround < 0 && !p.pushing && !p.balancing) slid_back = 1;
        }
        printf("  [Info] CPZ1 steep quarter-pipe: end=(%d,%d) vg=%d slid_back=%d\n",
               (int)(p.qWorldX>>8), (int)(p.qWorldY>>8), p.qSpeedGround, slid_back);
        CHECK(slid_back && !p.pushing && !p.balancing, "Bug1a: Steep quarter-pipe slides Sonic back cleanly without sticking");

        const SnActDesc *nghz1 = sn_act_get(SN_ACT_NGHZ_1);
        tctx.map = nghz1->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 350, 430);
        for (int f = 0; f < 120; f++) {
            sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, NULL, NULL, 0);
        }
        printf("  [Info] NGHZ1 mild 0xF0 hill climb from standstill: 350 -> %d (GBA oracle=375)\n", (int)(p.qWorldX>>8));
        CHECK((p.qWorldX>>8) == 375, "Bug1b: NGHZ1 mild uphill slope matches live GBA oracle (375)");

        /* Steep curve / downhill->wall (NGHZ1): must NOT erroneously run up vertical wall */
        sn_player_init(&p, &tctx, 2720, 350);
        int ran_up_wall = 0;
        for (int f = 0; f < 100; f++) {
            sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, NULL, NULL, 0);
            if (p.ground_mode == 3 && p.qSpeedAirY < -0x0300) ran_up_wall++;
        }
        printf("  [Info] NGHZ1 downhill->wall @2863: end=(%d,%d) gm=%u ran_up_wall=%d\n",
               (int)(p.qWorldX>>8), (int)(p.qWorldY>>8), p.ground_mode, ran_up_wall);
        CHECK(ran_up_wall == 0, "Bug1c: Sonic does not erroneously climb vertical wall from downhill slope");
    }

    /* 2. Ground enemy floor snap (NGHZ1 idx=2 Gamigami & NGHZ2 idx=12 Gamigami) */
    {
        const SnActDesc *nghz1 = sn_act_get(SN_ACT_NGHZ_1);
        tctx.map = nghz1->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 2200, 420);
        sn_entities_init(&w, nghz1);
        /* SA1 gamigami.c: spawns at worldY-6 and settles via post-collision sub_801F07C (+8/frame) */
        for (int sf = 0; sf < 4; sf++) {
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)sf);
        }
        int crab_y1 = -1;
        for (unsigned i = 0; i < SN_MAX_ACTIVE_ENEMIES; i++) {
            if (w.enemies[i].active && w.enemies[i].type == SN_ENEMY_GAMIGAMI) crab_y1 = w.enemies[i].y;
        }
        printf("  [Info] NGHZ1 Gamigami idx=2 spawned at y=%d (raw=416, real floor=437)\n", crab_y1);
        CHECK(crab_y1 >= 434 && crab_y1 <= 440, "Bug2a: NGHZ1 Gamigami idx=2 snaps flush onto grass (no mid-air hovering)");

        const SnActDesc *nghz2 = sn_act_get(SN_ACT_NGHZ_2);
        tctx.map = nghz2->coll_map;
        sn_div12_caches_clear(&tctx);
        /* Stand Sonic clear of the crab so the contact does not kill him before it settles */
        sn_player_init(&p, &tctx, 5300, 880);
        sn_entities_init(&w, nghz2);
        for (int sf = 0; sf < 4; sf++) {
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)sf);
        }
        int crab_y2 = -1;
        for (unsigned i = 0; i < SN_MAX_ACTIVE_ENEMIES; i++) {
            if (w.enemies[i].active && w.enemies[i].type == SN_ENEMY_GAMIGAMI) crab_y2 = w.enemies[i].y;
        }
        printf("  [Info] NGHZ2 Gamigami idx=12 spawned at y=%d (raw=872, real floor=891)\n", crab_y2);
        CHECK(crab_y2 >= 888 && crab_y2 <= 894, "Bug2b: NGHZ2 Gamigami idx=12 snaps flush onto grass beside spring");
    }

    /* 3. Ring respawn on death */
    {
        const SnActDesc *nghz1 = sn_act_get(SN_ACT_NGHZ_1);
        tctx.map = nghz1->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
        /* Run right to collect initial rings */
        for (int f = 0; f < 180; f++) {
            sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, nghz1->ring_x, nghz1->ring_y, nghz1->ring_count);
        }
        int rings_before = p.ring_count;
        /* Kill Sonic (0 rings + damage) and let death timer finish respawn */
        p.ring_count = 0;
        sn_player_apply_damage(&p, (sn_s16)(p.qWorldX >> 8));
        for (int f = 0; f < 140; f++) {
            sn_player_step(&p, &tctx, 0, 0, nghz1->ring_x, nghz1->ring_y, nghz1->ring_count);
        }
        int bits_left = 0;
        for (int i = 0; i < 40; i++) if (p.ring_bits[i]) bits_left++;
        /* Run right again to verify rings re-collect! */
        for (int f = 0; f < 180; f++) {
            sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, nghz1->ring_x, nghz1->ring_y, nghz1->ring_count);
        }
        int rings_after = p.ring_count;
        printf("  [Info] Ring respawn: before=%d bits_after_respawn=%d recollected=%d\n",
               rings_before, bits_left, rings_after);
        CHECK(rings_before > 0 && bits_left == 0 && rings_after == rings_before,
              "Bug3: All stage rings respawn cleanly upon death");
    }

    /* 4. CPZ1 Marble Track (IA 67 @1512,416 -> IA 65 -> IA 68 @2136,704) */
    {
        const SnActDesc *cpz1 = sn_act_get(SN_ACT_CPZ_1);
        tctx.map = cpz1->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 1512, 400);
        sn_entities_init(&w, cpz1);
        /* SA1 Task_MarbleTrack_Entrance enters on Coll_Player_Platform & 0x8 (landing on top);
         * a grounded spawn inside the 36x56 body is side-pushed by sub_800CBBC, so drop in from above. */
        p.qWorldY = SN_Q(340); p.in_air = 1u; p.qSpeedAirY = 0;
        int entered = 0, hit_dir = 0, hit_exit = 0, saw_marble_orb = 0;
        for (int f = 0; f < 220; f++) {
            sn_player_step(&p, &tctx, 0, 0, cpz1->ring_x, cpz1->ring_y, cpz1->ring_count);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (w.ride_kind == 10u) {
                entered = 1;
                if (w.ride_substate == 1u) hit_dir = 1;
                if (w.ride_substate == 2u) hit_exit = 1;
                for (int d = 0; d < w.draw_count; d++) {
                    if (w.draw_objs[d].spr_id == OBJ_SPR_SHIELD) saw_marble_orb = 1;
                }
            }
        }
        printf("  [Info] CPZ1 Marble Track #1: entered=%d dir=%d exit=%d orb=%d end=(%d,%d)\n",
               entered, hit_dir, hit_exit, saw_marble_orb, (int)(p.qWorldX>>8), (int)(p.qWorldY>>8));
        CHECK(entered && hit_dir && hit_exit && saw_marble_orb && (p.qWorldX>>8) > 2100,
              "Bug4: CPZ1 green arrow pad drops Sonic as marble ball through full track to exit pop");
    }

    /* 5. CPZ1 Bat (Slot EN 9) hovers in air without floor-snapping & drops downward bomb */
    {
        const SnActDesc *cpz1 = sn_act_get(SN_ACT_CPZ_1);
        tctx.map = cpz1->coll_map;
        sn_div12_caches_clear(&tctx);
        int sx = -1, sy = -1;
        for (int i = 0; i < cpz1->enemy_count; i++) {
            if (cpz1->enemy_type[i] == SN_ENEMY_SLOT) { sx = cpz1->enemy_x[i]; sy = cpz1->enemy_y[i]; break; }
        }
        sn_player_init(&p, &tctx, (sn_s16)sx, (sn_s16)(sy + 48));
        sn_entities_init(&w, cpz1);
        int bat_y_ok = 0, dropped_bomb = 0;
        for (int f = 0; f < 40; f++) {
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            for (unsigned i = 0; i < SN_MAX_ACTIVE_ENEMIES; i++) {
                if (w.enemies[i].active && w.enemies[i].type == SN_ENEMY_SLOT) {
                    if (abs(w.enemies[i].y - sy) <= 8) bat_y_ok = 1;
                }
            }
            for (unsigned j = 0; j < SN_MAX_PROJS; j++) {
                if (w.projs[j].active && w.projs[j].spr_id == OBJ_SPR_CPZ_SLOT_PRJ) dropped_bomb = 1;
            }
        }
        printf("  [Info] CPZ1 Slot Bat @(%d,%d): hovers=%d dropped_bomb=%d\n", sx, sy, bat_y_ok, dropped_bomb);
        CHECK(bat_y_ok && dropped_bomb, "Bug5: CPZ1 Slot Bat hovers cleanly and drops downward casino bomb");
    }

    /* 6. CPZ1 Spiral Tube (IA 106 @1920,304 -> all 24 turns -> exits @1936,944!) */
    {
        const SnActDesc *cpz1 = sn_act_get(SN_ACT_CPZ_1);
        tctx.map = cpz1->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 1916, 308);
        sn_entities_init(&w, cpz1);
        int entered_tube = 0, max_order = 0;
        for (int f = 0; f < 300; f++) {
            sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, cpz1->ring_x, cpz1->ring_y, cpz1->ring_count);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (w.ride_kind == 4u) {
                entered_tube = 1;
                if (w.ride_node_order > max_order) max_order = w.ride_node_order;
            }
        }
        printf("  [Info] CPZ1 Spiral Tube #1: entered=%d max_order=%d end=(%d,%d)\n",
               entered_tube, max_order, (int)(p.qWorldX>>8), (int)(p.qWorldY>>8));
        CHECK(entered_tube && max_order == 127 && (p.qWorldY>>8) >= 920,
              "Bug6: CPZ1 spiral tube chains all 24 turns (order 0..127) and exits cleanly at bottom");
    }

    printf("\n=== Hotfix 6-Bug Suite: %d PASS, %d FAIL ===\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}



