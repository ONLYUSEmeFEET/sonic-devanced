#include <stdio.h>
#include "src/core/sn_terrain.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"
#include "build/gen_assets/nghz_act1_coll.h"
#include "build/gen_assets/nghz_act1_gfx.h"
#include "build/gen_assets/nghz_act1_entities.h"

int main(void) {
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;
    int saw_jump = 0, saw_somersault = 0, saw_instashield = 0;
    int saw_layer0 = 0, saw_mode_nonzero = 0, saw_item_break = 0, saw_enemy_kill = 0;
    int saw_scatter = 0, saw_emerald = 0;
    int max_x = 0;

    tctx.map = &g_nghz1_coll_map;
    sn_div12_caches_clear(&tctx);
    p.control_swap = 0u;
    p.emeralds_mask = 0u;
    sn_player_init(&p, &tctx, 112, 430);
    sn_entities_init(&w);

    /* Test 1: Physical NGPC ergonomics (B = Jump, A = Somersault/Insta-Shield) */
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, g_nghz1_ring_spawn_x, g_nghz1_ring_spawn_y, NGHZ1_RING_SPAWN_COUNT);
    if (p.in_air && p.qSpeedAirY < 0) saw_jump = 1;
    sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, g_nghz1_ring_spawn_x, g_nghz1_ring_spawn_y, NGHZ1_RING_SPAWN_COUNT);
    if (p.attack_kind == SN_ATK_INSTASHIELD) saw_instashield = 1;

    /* Land and test A = Somersault */
    for (f = 0; f < 60 && p.in_air; ++f) {
        sn_player_step(&p, &tctx, 0, 0, g_nghz1_ring_spawn_x, g_nghz1_ring_spawn_y, NGHZ1_RING_SPAWN_COUNT);
    }
    sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, g_nghz1_ring_spawn_x, g_nghz1_ring_spawn_y, NGHZ1_RING_SPAWN_COUNT);
    if (p.attack_kind == SN_ATK_SOMERSAULT) saw_somersault = 1;

    /* Test 2: Run 1,200 frames holding Right + periodic jumps/attacks across NGHZ Act 1 */
    sn_player_init(&p, &tctx, 112, 430);
    sn_entities_init(&w);
    for (f = 0; f < 1200; ++f) {
        sn_u8 held = SN_IN_RIGHT;
        sn_u8 press = 0u;
        if (f == 250 || f == 600) press = SN_IN_A;
        sn_player_step(&p, &tctx, held, press, g_nghz1_ring_spawn_x, g_nghz1_ring_spawn_y, NGHZ1_RING_SPAWN_COUNT);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        if ((int)(p.qWorldX >> 8) > max_x) max_x = (int)(p.qWorldX >> 8);
        if (p.layer == 0u) saw_layer0 = 1;
        if (p.ground_mode != 0u) saw_mode_nonzero = 1;
        if (w.item_broken[0] || w.item_broken[1]) saw_item_break = 1;
        if (w.enemy_dead[0] || w.enemy_dead[1] || w.enemy_dead[2] || w.enemy_dead[3]) saw_enemy_kill = 1;
    }

    /* Test 3: Damage ring scatter */
    p.ring_count = 20u;
    p.shield = SN_SHIELD_NONE;
    p.invuln_timer = 0u;
    p.invinc_timer = 0u;
    p.hurt_air = 0u;
    {
        sn_u8 drop = sn_player_apply_damage(&p, (sn_s16)(p.qWorldX >> 8) + 8);
        if (drop == 16u && p.ring_count == 0u && p.hurt_air == 1u) {
            sn_entities_spawn_scatter(&w, (sn_s16)(p.qWorldX >> 8), (sn_s16)(p.qWorldY >> 8), drop);
            saw_scatter = (w.scatter[0].active && w.scatter[15].active);
        }
    }

    /* Test 4: Goal Ring 50+ ring Chaos Emerald #1 award */
    p.qWorldX = SN_Q(12184);
    p.qWorldY = SN_Q(380);
    p.cam_x = 12184 - 48;
    p.ring_count = 55u;
    p.act_cleared = 0u;
    p.emerald_awarded = 0u;
    p.dead_timer = 0u;
    sn_entities_step(&w, &p, &tctx, 0u);
    if (p.act_cleared && p.emerald_awarded && (p.emeralds_mask & 1u)) {
        saw_emerald = 1;
    }

    printf("P4 Test Results:\n");
    printf("  B=Jump=%d A=Somersault=%d A-Air=InstaShield=%d\n", saw_jump, saw_somersault, saw_instashield);
    printf("  max_x=%d rings=%u layer0=%d loop_mode=%d item_break=%d enemy_kill=%d\n",
           max_x, p.ring_count, saw_layer0, saw_mode_nonzero, saw_item_break, saw_enemy_kill);
    printf("  scatter=%d goal_emerald=%d\n", saw_scatter, saw_emerald);

    if (!saw_jump || !saw_somersault || !saw_instashield || !saw_scatter || !saw_emerald || max_x < 2000) {
        return 1;
    }
    return 0;
}
