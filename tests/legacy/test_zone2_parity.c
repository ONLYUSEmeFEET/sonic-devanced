#include <stdio.h>
#include <stdlib.h>
#include "src/core/sn_act.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"
#include "src/core/sn_boss_z1.h"
#include "src/core/sn_boss_z2.h"

static int g_fails = 0;

static void check(int cond, const char *msg) {
    if (!cond) {
        printf("[FAIL] %s\n", msg);
        g_fails++;
    } else {
        printf("[PASS] %s\n", msg);
    }
}

static void test_4act_spawns_and_floor_sweep(void) {
    sn_u8 a;
    for (a = 0u; a < SN_ACT_COUNT; ++a) {
        const SnActDesc *act = sn_act_get(a);
        SnTerrainCtx tctx;
        SnPlayerState p;
        int f;
        int x;
        int drops = 0;
        int falls = 0;
        char buf[128];

        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
        for (f = 0; f < 60; ++f) {
            sn_player_step(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
        }
        sprintf(buf, "Act %u spawn (%d,%d) settles cleanly on solid floor (y=%d in_air=%u dead=%u)",
                (unsigned)a, (int)act->spawn_x, (int)act->spawn_y, (int)(p.qWorldY >> 8),
                (unsigned)p.in_air, (unsigned)p.dead_timer);
        check(!p.in_air && p.dead_timer == 0u, buf);

        /* Sweep entire act every 64px with WRONG layer (layer=0) to confirm zero fall-throughs */
        for (x = 96; x < (int)act->coll_map->px_width - 96; x += 64) {
            int y;
            int solid_y = -1;
            for (y = 64; y < (int)act->coll_map->px_height - 96; y += 8) {
                sn_s32 h = sn_coll_height_y(&tctx, y, x, 1u);
                if (h > 0 && sn_coll_height_y(&tctx, y + 8, x, 1u) > 0 &&
                    sn_coll_height_y(&tctx, y - 24, x, 1u) == 0 &&
                    sn_coll_height_y(&tctx, y - 40, x, 1u) == 0) {
                    solid_y = y;
                    break;
                }
            }
            if (solid_y < 0) continue;
            drops++;
            sn_player_init(&p, &tctx, (sn_s16)x, (sn_s16)(solid_y - 28));
            p.layer = 0u; /* intentionally wrong layer! */
            for (f = 0; f < 50; ++f) {
                sn_player_step(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
                if (!p.in_air) break;
            }
            if ((p.qWorldY >> 8) > solid_y + 40 && p.in_air) {
                printf("  [diag] Act %u drop at x=%d solid_y=%d -> ended y=%d\n", (unsigned)a, x, solid_y, (int)(p.qWorldY >> 8));
                falls++;
            }
        }
        sprintf(buf, "Act %u wrong-layer floor drop sweep: %d/%d landed (falls=%d)",
                (unsigned)a, drops - falls, drops, falls);
        check(falls == 0 && drops > 20, buf);
    }
}

static void test_sbz2_boss_egg_press(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_2);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ2 b2;
    int f;
    int saw_high_jump = 0;
    int saw_shockwave_dmg = 0;
    int saw_escape = 0;
    int saw_capsule_wait = 0;
    int hits = 0;

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 8752, 1424);
    p.ring_count = 50u;
    sn_entities_init(&w, act);
    sn_boss_z2_init(&b2, act);

    /* Confirm boss shortcut spawn settles cleanly on floor y=1440 */
    for (f = 0; f < 20; ++f) {
        sn_player_step(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
    }
    check(!p.in_air && (p.qWorldY >> 8) >= 1418 && (p.qWorldY >> 8) <= 1434,
          "SBZ2 Boss 2 shortcut spawn (8752,1424) lands cleanly on arena floor y=1440");

    /* Walk right into locked boss chamber */
    for (f = 0; f < 160; ++f) {
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_begin_frame(&w);
        sn_boss_z2_step(&b2, &p, &w, act);
        sn_entities_mark_prio_end(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        if (b2.state == SN_B2_COIL) break;
    }
    check(p.cam_lock_active == 1u && b2.state >= SN_B2_COIL,
          "Boss 2 locks camera, drops into arena, laughs, and begins combat");

    /* Deal 4 hits to unlock High-Jump Shockwave Slam phase */
    for (f = 0; f < 400 && b2.hp > 4u; ++f) {
        if (b2.invuln == 0u && b2.state >= SN_B2_COIL && b2.state <= SN_B2_REST) {
            sn_u8 prev_hp = b2.hp;
            p.qWorldX = b2.qx;
            p.qWorldY = b2.qy - SN_Q(24);
            p.in_air = 1u;
            p.rolling = 1u;
            p.qSpeedAirY = 0x0200;
            sn_entities_begin_frame(&w);
            sn_boss_z2_step(&b2, &p, &w, act);
            if (b2.hp < prev_hp) hits++;
        } else {
            /* Keep Sonic safe away from boss while invuln ticks down */
            p.qWorldX = SN_Q(act->boss_cam_x + 20);
            p.qWorldY = SN_Q(act->boss_floor_y - 60);
            sn_entities_begin_frame(&w);
            sn_boss_z2_step(&b2, &p, &w, act);
        }
    }
    check(hits == 4 && b2.hp == 4u, "Boss 2 takes 4 hits cleanly and enters phase 2 (hp=4)");

    /* Stand grounded safely away from normal hops until High-Jump Shockwave Slam fires! */
    p.qWorldY = SN_Q(act->boss_floor_y - 16);
    p.in_air = 0u;
    p.rolling = 0u;
    p.invuln_timer = 0u;
    p.ring_count = 50u;
    for (f = 0; f < 600; ++f) {
        sn_u16 pre_rings;
        sn_s16 bx = (sn_s16)(b2.qx >> 8);
        /* Stay on opposite edge from boss body so ONLY the High-Jump shockwave hits Sonic */
        p.qWorldX = (bx > act->boss_cam_x + 80) ? SN_Q(act->boss_cam_x + 20) : SN_Q(act->boss_cam_x + 140);
        p.in_air = 0u;
        p.invuln_timer = 0u;
        pre_rings = p.ring_count;
        sn_entities_begin_frame(&w);
        sn_boss_z2_step(&b2, &p, &w, act);
        if (b2.state == SN_B2_HIGH_JUMP) {
            saw_high_jump = 1;
        }
        if (saw_high_jump && p.ring_count < pre_rings) {
            saw_shockwave_dmg = 1;
            break;
        }
    }
    check(saw_high_jump && saw_shockwave_dmg,
          "Boss 2 High-Jump Shockwave Slam triggers at <=4 HP and damages grounded Sonic");

    /* Restore 50 rings and deal remaining 4 hits to defeat Boss 2 */
    p.ring_count = 50u;
    p.invuln_timer = 0u;
    p.hurt_air = 0u;
    for (f = 0; f < 600 && b2.hp > 0u; ++f) {
        if (b2.invuln == 0u && b2.state >= SN_B2_COIL && b2.state <= SN_B2_REST) {
            p.qWorldX = b2.qx;
            p.qWorldY = b2.qy - SN_Q(24);
            p.in_air = 1u;
            p.rolling = 1u;
            p.qSpeedAirY = 0x0200;
        }
        sn_entities_begin_frame(&w);
        sn_boss_z2_step(&b2, &p, &w, act);
    }
    check(b2.hp == 0u && b2.state == SN_B2_EXPLODE, "Boss 2 defeated at 8 hits -> SN_B2_EXPLODE");

    /* Run through bounce-explode -> Egg Mobile escape -> Capsule drop -> Capsule wait -> Smash! */
    for (f = 0; f < 400; ++f) {
        sn_entities_begin_frame(&w);
        sn_boss_z2_step(&b2, &p, &w, act);
        if (b2.state == SN_B2_ESCAPE) saw_escape = 1;
        if (b2.state == SN_B2_CAPSULE_WAIT) {
            saw_capsule_wait = 1;
            p.qWorldX = b2.qx;
            p.qWorldY = b2.qy - SN_Q(28);
            p.in_air = 1u;
            p.rolling = 1u;
            p.qSpeedAirY = 0x0200;
        }
        if (b2.state == SN_B2_DONE) break;
    }
    check(saw_escape && saw_capsule_wait && p.act_cleared == 1u && (p.emeralds_mask & 0x08u),
          "Boss 2 escape -> Capsule smash -> Zone 2 Clear + Chaos Emerald #4 awarded");
}

static void test_sbz_gimmicks_and_badniks(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;
    sn_s32 x0;

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_entities_init(&w, act);

    /* 1. Test Conveyor Belt at (3840, 752) d0=1 (pushes left) */
    sn_player_init(&p, &tctx, 3880, 756);
    p.in_air = 0u;
    p.cam_x = 3800;
    p.cam_y = 700;
    x0 = p.qWorldX;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 10u);
    check(p.qWorldX < x0, "SBZ Conveyor Belt (IA 69) shifts grounded player leftward");

    /* 2. Test SBZ1 Pipe Entrance (5256, 512) -> Track chain -> exits at (5544, 224)! */
    sn_entities_init(&w, act);
    sn_player_init(&p, &tctx, 5256, 512);
    p.cam_x = 5180;
    p.cam_y = 440;
    for (f = 0; f < 170; ++f) {
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        p.cam_x = (sn_s16)((p.qWorldX >> 8) - 80);
        p.cam_y = (sn_s16)((p.qWorldY >> 8) - 76);
        if (f == 10 || f == 30 || f == 80 || f == 150) {
            printf("  [pipe f=%d] pos=(%d,%d) ride=%u ia=%u target=(%d,%d)\n",
                   f, (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8),
                   (unsigned)w.ride_kind, (unsigned)w.ride_ia_idx, (int)w.ride_tx, (int)w.ride_ty);
        }
    }
    check((p.qWorldX >> 8) >= 5500 && (p.qWorldY >> 8) <= 260,
          "SBZ Pipe Entrance (IA 110) -> Track chain (IA 106) -> Pipe Exit (IA 111) completes full tube");

    /* 3. Test Special Spring in SBZ2 at (3696, 296) gives +10 rings & high bounce */
    act = sn_act_get(SN_ACT_SBZ_2);
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_entities_init(&w, act);
    sn_player_init(&p, &tctx, 3696, 286);
    p.in_air = 1u;
    p.qSpeedAirY = 0x0100;
    p.cam_x = 3620;
    p.cam_y = 220;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.ring_count == 10u && p.qSpeedAirY == -0x0900,
          "SBZ2 Special Spring (IA 102) launches Sonic high and awards 10-Ring bonus");
}

int main(void) {
    printf("=== Sonic Devanced Zone 2 (Secret Base Zone) x64 Parity Test ===\n");
    test_4act_spawns_and_floor_sweep();
    test_sbz2_boss_egg_press();
    test_sbz_gimmicks_and_badniks();
    printf("\nResult: %d failures\n", g_fails);
    return g_fails ? 1 : 0;
}
