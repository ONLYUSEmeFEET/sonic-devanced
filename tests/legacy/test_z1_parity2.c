#include <stdio.h>
#include <assert.h>
#include "core/sn_types.h"
#include "core/sn_terrain.h"
#include "core/sn_player.h"
#include "core/sn_entities.h"
#include "core/sn_act.h"

void sn_sfx_play(sn_u8 id) { (void)id; }
void sn_bgm_play(sn_u8 id) { (void)id; }

static void setup(sn_u8 act_id, sn_s16 sx, sn_s16 sy, SnTerrainCtx *tctx, SnPlayerState *p, SnEntityWorld *es) {
    const SnActDesc *act = sn_act_get(act_id);
    tctx->map = act->coll_map;
    sn_div12_caches_clear(tctx);
    p->control_swap = 0u;
    p->emeralds_mask = 0u;
    sn_player_init(p, tctx, sx, sy);
    sn_entities_init(es, act);
}

int main(void) {
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld es;
    const SnActDesc *act;

    /* 1. Spring height WITHOUT holding Jump (Act 2 IA[14] pos=(2568,848) d0=1 -> -0x0900!) */
    setup(1, 2568, 840, &tctx, &p, &es);
    act = sn_act_get(1);
    sn_s16 start_y = SN_I(p.qWorldY);
    sn_s16 min_y = start_y;
    int saw_spring_anim = 0;
    for (int f = 0; f < 80; f++) {
        sn_entities_begin_frame(&es);
        sn_player_step(&p, &tctx, 0, 0, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_step(&es, &p, &tctx, (sn_u8)f);
        if (SN_I(p.qWorldY) < min_y) min_y = SN_I(p.qWorldY);
        if (p.anim_frame == SN_FRAME_SPRING_UP0 || p.anim_frame == SN_FRAME_SPRING_UP1 ||
            p.anim_frame == SN_FRAME_SPRING_SPIN0 || p.anim_frame == SN_FRAME_SPRING_SPIN1) {
            saw_spring_anim = 1;
        }
    }
    int rise = start_y - min_y;
    printf("[1] Act 2 Spring d0=1 (no jump held): startY=%d minY=%d rise=%d px spring_anim=%d\n",
           start_y, min_y, rise, saw_spring_anim);
    assert(rise >= 200); /* 9.0^2 / (2 * 42/256) ~ 246 px! Previously cut to ~19 px! */
    assert(saw_spring_anim == 1);

    /* 2. Floating Bounce Block (Act 1 IA[45] type=25 pos=(7112,1000)) draws OBJ_SPR_BOUNCE_BLOCK & bounces! */
    setup(0, 7112, 974, &tctx, &p, &es);
    act = sn_act_get(0);
    p.in_air = 1u; p.qSpeedAirY = 0x0200;
    int saw_bb_spr = 0;
    min_y = 9999;
    for (int f = 0; f < 50; f++) {
        sn_entities_begin_frame(&es);
        sn_player_step(&p, &tctx, 0, 0, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_step(&es, &p, &tctx, (sn_u8)f);
        for (sn_u8 di = 0; di < es.draw_count; di++) {
            if (es.draw_objs[di].spr_id == 27u) saw_bb_spr = 1; /* OBJ_SPR_BOUNCE_BLOCK */
        }
        if (SN_I(p.qWorldY) < min_y) min_y = SN_I(p.qWorldY);
    }
    printf("[2] Act 1 BounceBlock (7112,1000): minY=%d rise=%d px saw_bb_spr=%d\n", min_y, 978 - min_y, saw_bb_spr);
    assert(saw_bb_spr == 1);
    assert(978 - min_y >= 80);

    /* 3. Floating Platform Continuous Support (Act 2 IA[15] type=22 pos=(2632,848)) */
    setup(1, 2632, 822, &tctx, &p, &es);
    act = sn_act_get(1);
    p.in_air = 1u; p.qSpeedAirY = 0x0100;
    int grounded_frames = 0;
    for (int f = 0; f < 25; f++) {
        sn_entities_begin_frame(&es);
        sn_player_step(&p, &tctx, 0, 0, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_step(&es, &p, &tctx, (sn_u8)f);
        if (!p.in_air && p.on_platform) grounded_frames++;
    }
    printf("[3] Act 2 Floating Platform standing frames: %d / 25 (y=%d)\n", grounded_frames, SN_I(p.qWorldY));
    assert(grounded_frames >= 20);

    /* 4. Act 1 Quarterpipe vertical launch (x=2350..2700) without Jump held! */
    setup(0, 2350, 430, &tctx, &p, &es);
    act = sn_act_get(0);
    p.qSpeedGround = 0x0480; p.qSpeedAirX = 0x0480; p.in_air = 0u;
    min_y = 9999;
    for (int f = 0; f < 130; f++) {
        sn_entities_begin_frame(&es);
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_step(&es, &p, &tctx, (sn_u8)f);
        if (SN_I(p.qWorldY) < min_y) min_y = SN_I(p.qWorldY);
    }
    printf("[4] Act 1 Quarterpipe launch minY=%d (previously chopped to 342!)\n", min_y);
    assert(min_y <= 310);

    /* 5. All Round Loops in Act 1 & Act 2 (including wall-run anim!) */
    struct { const char *name; sn_u8 act; sn_s16 sx, sy; } loops[] = {
        {"ACT1 Loop1", 0, 2740, 390},
        {"ACT1 Loop2", 0, 3160, 560},
        {"ACT1 Loop3", 0, 7180, 660},
        {"ACT1 Loop4", 0, 8420, 850},
        {"ACT1 Loop5", 0, 8800, 950},
        {"ACT2 Loop1", 1, 1220, 640},
        {"ACT2 Loop2", 1, 4000, 320},
        {"ACT2 Loop3", 1, 4300, 420},
        {"ACT2 Loop4", 1, 5060, 1280},
        {"ACT2 Loop5", 1, 6200, 510},
    };
    for (int li = 0; li < 10; li++) {
        setup(loops[li].act, loops[li].sx, loops[li].sy, &tctx, &p, &es);
        act = sn_act_get(loops[li].act);
        p.qSpeedGround = 0x0480; p.qSpeedAirX = 0x0480; p.in_air = 0u;
        int m3 = 0, m2 = 0, m1 = 0, wall_anim = 0;
        for (int f = 0; f < 150; f++) {
            sn_entities_begin_frame(&es);
            sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, act->ring_x, act->ring_y, act->ring_count);
            sn_entities_step(&es, &p, &tctx, (sn_u8)f);
            if (p.ground_mode == 3u) m3 = 1;
            if (p.ground_mode == 2u) m2 = 1;
            if (p.ground_mode == 1u) m1 = 1;
            if (p.anim_frame >= SN_FRAME_WALL_RUN0 && p.anim_frame <= SN_FRAME_WALL_RUN0 + 3u) wall_anim = 1;
        }
        printf("[5] %-10s: m3=%d m2=%d m1=%d wall_anim=%d end=(%5d,%4d)\n",
               loops[li].name, m3, m2, m1, wall_anim, SN_I(p.qWorldX), SN_I(p.qWorldY));
        assert(m3 && m2 && m1 && wall_anim);
    }

    /* 6. Badnik Spawning in Act 2 (Kiki at 536,568 & Buzzer at 1032,560) */
    setup(1, 480, 580, &tctx, &p, &es);
    act = sn_act_get(1);
    int spawned_kiki = 0, spawned_buzzer = 0;
    for (int f = 0; f < 160; f++) {
        sn_entities_begin_frame(&es);
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_step(&es, &p, &tctx, (sn_u8)f);
        for (sn_u8 ei = 0; ei < SN_MAX_ACTIVE_ENEMIES; ei++) {
            if (es.enemies[ei].active) {
                if (es.enemies[ei].type == SN_ENEMY_KIKI) spawned_kiki = 1;
                if (es.enemies[ei].type == SN_ENEMY_BUZZER) spawned_buzzer = 1;
            }
        }
    }
    printf("[6] Act 2 Badniks spawned: Kiki=%d Buzzer=%d\n", spawned_kiki, spawned_buzzer);
    assert(spawned_kiki && spawned_buzzer);

    printf("ALL ZONE 1 PARITY PASS #2 ASSERTIONS PASSED!\n");
    return 0;
}
