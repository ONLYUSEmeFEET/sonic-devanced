#include <stdio.h>
#include "src/core/sn_terrain.h"
#include "src/core/sn_act.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"
#include "src/core/sn_boss_z1.h"

int main(void) {
    SnTerrainCtx  tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ1      boss;
    const SnActDesc *act1 = sn_act_get(SN_ACT_NGHZ_1);
    const SnActDesc *act2 = sn_act_get(SN_ACT_NGHZ_2);
    int f;
    int saw_windup = 0;
    int saw_slam = 0;
    int hits = 0;

    /* 1. Test Act 1 boot + Goal Ring + Emerald #1 */
    p.control_swap = 0u;
    p.emeralds_mask = 0u;
    tctx.map = act1->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, act1->spawn_x, act1->spawn_y);
    sn_entities_init(&w, act1);
    sn_boss_z1_init(&boss, act1);

    /* Teleport near Goal Ring (x = 12184) with 55 rings and cross it */
    p.ring_count = 55u;
    p.qWorldX = SN_Q(12140);
    p.qWorldY = SN_Q(960);
    for (f = 0; f < 40 && !p.act_cleared; ++f) {
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, act1->ring_x, act1->ring_y, act1->ring_count);
        sn_entities_begin_frame(&w);
        sn_boss_z1_step(&boss, &p, &w, act1);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
    }
    printf("Act1 clear=%u emerald=%u mask=0x%02X\n", p.act_cleared, p.emerald_awarded, p.emeralds_mask);
    if (!p.act_cleared || !p.emerald_awarded || (p.emeralds_mask & 0x01u) == 0u) {
        printf("FAIL: Act 1 goal/emerald check\n");
        return 1;
    }

    /* 2. Test Act 2 boot, terrain adhesion, ring pickup */
    tctx.map = act2->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, act2->spawn_x, act2->spawn_y);
    sn_entities_init(&w, act2);
    sn_boss_z1_init(&boss, act2);

    for (f = 0; f < 180; ++f) {
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, act2->ring_x, act2->ring_y, act2->ring_count);
        sn_entities_begin_frame(&w);
        sn_boss_z1_step(&boss, &p, &w, act2);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
    }
    printf("Act2 run: x=%d y=%d rings=%u in_air=%u\n",
           (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8), p.ring_count, p.in_air);
    if ((p.qWorldX >> 8) < 400 || p.ring_count == 0u) {
        printf("FAIL: Act 2 run/rings check\n");
        return 2;
    }

    /* 3. Test Egg Hammer Tank II trigger, arena lock, attack cycle, 8 hits -> defeat + Emerald #2 */
    p.ring_count = 60u;
    p.qWorldX = SN_Q(10560);
    p.qWorldY = SN_Q(730);
    p.qSpeedGround = 0x0380;
    p.qSpeedAirX = 0x0380;
    p.qSpeedAirY = 0;
    p.in_air = 0u;

    for (f = 0; f < 1400 && !p.act_cleared; ++f) {
        sn_u8 held = 0u;
        sn_u8 pressed = 0u;

        if (!p.cam_lock_active) {
            held = SN_IN_RIGHT;
            if ((p.qWorldX >> 8) >= 10790) {
                held = 0u;
            }
        } else if (boss.state == SN_BOSS_INTRO) {
            if ((p.qWorldX >> 8) > 10836) held = SN_IN_LEFT;
        } else if (boss.state >= SN_BOSS_PATROL && boss.state <= SN_BOSS_RECOVER) {
            if (boss.state == SN_BOSS_WINDUP) saw_windup = 1;
            if (boss.state == SN_BOSS_SLAM)   saw_slam = 1;
            /* After observing one full slam cycle, stay airborne/curled when approaching boss */
            if (saw_slam && boss.invuln == 0u && boss.state != SN_BOSS_SLAM) {
                sn_s16 px = (sn_s16)(p.qWorldX >> 8);
                sn_s16 d = boss.x - px;
                if (d < -6) held = SN_IN_LEFT;
                else if (d > 6) held = SN_IN_RIGHT;
                if (!p.in_air && d > -38 && d < 38) {
                    pressed = SN_IN_B;
                    held |= SN_IN_B;
                }
                if (p.in_air && p.attack_kind == SN_ATK_NONE && d > -28 && d < 28) {
                    pressed |= SN_IN_A; /* Insta-Shield! */
                }
            } else {
                sn_s16 px = (sn_s16)(p.qWorldX >> 8);
                /* Keep safe distance while boss is invulnerable or slamming */
                if (px < boss.x) {
                    if (boss.x - px < 54) held = SN_IN_LEFT;
                } else {
                    if (px - boss.x < 54) held = SN_IN_RIGHT;
                }
                if (((boss.state == SN_BOSS_WINDUP && boss.timer <= 6u) || boss.state == SN_BOSS_SLAM) && !p.in_air) {
                    pressed = SN_IN_B;
                    held |= SN_IN_B;
                }
                if (p.in_air && p.qSpeedAirY < 0) {
                    held |= SN_IN_B;
                }
            }
        }

        {
            sn_u8 prev_hp = boss.hp;
            sn_u16 prev_r = p.ring_count;
            sn_player_step(&p, &tctx, held, pressed, act2->ring_x, act2->ring_y, act2->ring_count);
            sn_entities_begin_frame(&w);
            sn_boss_z1_step(&boss, &p, &w, act2);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (p.ring_count < prev_r) {
                printf("  damage at f=%d boss_state=%u px=%d py=%d bx=%d by=%d hx=%d hy=%d in_air=%u roll=%u\n",
                       f, boss.state, (int)(p.qWorldX>>8), (int)(p.qWorldY>>8),
                       boss.x, boss.y, boss.ham_x, boss.ham_y, p.in_air, p.rolling);
            }
            if (boss.hp < prev_hp) {
                hits++;
            }
        }
    }

    printf("BossZ1: lock=%u cam=(%d,%d) windup=%d slam=%d hits=%d hp=%u state=%u clear=%u em=%u mask=0x%02X\n",
           p.cam_lock_active, p.cam_x, p.cam_y, saw_windup, saw_slam, hits,
           boss.hp, boss.state, p.act_cleared, p.emerald_awarded, p.emeralds_mask);
    if (!p.cam_lock_active || !saw_windup || !saw_slam || hits != 8 ||
        boss.state != SN_BOSS_DONE || !p.act_cleared || p.emeralds_mask != 0x03u) {
        printf("FAIL: Boss 1 fight verification failed\n");
        return 3;
    }

    printf("PASS: Phase 5 Zone 1 Vertical Slice (Act 1 + Act 2 + Egg Hammer Tank II + Emeralds #1/#2)\n");
    return 0;
}
