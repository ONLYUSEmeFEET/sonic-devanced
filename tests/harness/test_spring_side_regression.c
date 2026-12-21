/*
 * test_spring_side_regression.c - Targeted regression suite for spring side/proximity
 * collision and pushing state behavior (SA1 collision__sub_800CBBC.inc, player.c:4601,
 * and Spring__sub_8022640.inc).
 *
 * Verifies:
 *   1. Left-side push into red upward spring sets pushing while holding RIGHT, then
 *      clears pushing immediately on neutral release and allows clean leftward retreat.
 *   2. Right-side push into red upward spring clamps to sr+ox_side+1, clears pushing on
 *      idle, and allows immediate rightward walk-away without getting trapped in push pose.
 *   3. Standing idle directly beside either side of a spring never triggers pushing.
 *   4. Jumping onto the top of an upward spring launches cleanly and restores upright
 *      hitbox offsets (off_x=6, off_y=14) with pushing cleared.
 *   5. Zone 5 (AIZ1) live upward spring shows identical clean idle/retreat behavior.
 */
#include <stdio.h>
#include <string.h>
#include "sn_act.h"
#include "sn_player.h"
#include "sn_entities.h"

static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", (msg), __LINE__); \
        g_fail++; \
    } \
} while (0)

static void setup_act_at(sn_u8 act_id, const SnActDesc **out_act, SnTerrainCtx *tctx,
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

static void step_frame(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx,
                       const SnActDesc *act, sn_u8 held, sn_u8 pressed, sn_u8 tick) {
    sn_entities_begin_frame(w);
    sn_player_update_camera(p, tctx->map);
    sn_entities_step(w, p, tctx, tick);
    sn_player_step_after_cam(p, tctx, held, pressed, act->ring_x, act->ring_y, act->ring_count);
    sn_entities_step_post_player(w, p);
}

static int find_spring_up_near(const SnActDesc *act, sn_s16 target_x, sn_s16 target_y) {
    sn_u16 i;
    for (i = 0u; i < act->ia_count; ++i) {
        if (act->ia_type[i] == SN_IA_SPRING_UP &&
            act->ia_x[i] == target_x && act->ia_y[i] == target_y) {
            return (int)i;
        }
    }
    return -1;
}

static void test_nghz_spring_left_side_and_jump_bounce(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int sp_idx;
    int f;
    int saw_push_while_holding = 0;
    int saw_bounce = 0;
    sn_s16 x_before_retreat;

    /* NGHZ Act 1 red upward spring at (2704, 368), matches scen_spring_side.inputs */
    setup_act_at(SN_ACT_NGHZ_1, &act, &tctx, &p, &w, 2650, 354);
    sp_idx = find_spring_up_near(act, 2704, 368);
    CHECK(sp_idx >= 0, "NGHZ1 red upward spring exists at (2704, 368)");

    /* 1. Walk RIGHT into the left side of the spring (frames 0..69) */
    for (f = 0; f < 70; ++f) {
        step_frame(&w, &p, &tctx, act, SN_IN_RIGHT, 0u, (sn_u8)f);
        if (p.pushing) saw_push_while_holding = 1;
    }
    CHECK(saw_push_while_holding,
          "Left-side spring: actively pushing RIGHT into spring sets p.pushing");
    CHECK(SN_I(p.qWorldX) <= 2704 - 12 - 11,
          "Left-side spring: player stops at left solid boundary (sl - ox_side)");

    /* 2. Release input (idle for 40 frames): pushing MUST clear and stay 0 */
    for (f = 70; f < 110; ++f) {
        step_frame(&w, &p, &tctx, act, 0u, 0u, (sn_u8)f);
        CHECK(p.pushing == 0u,
              "Left-side spring: releasing input clears p.pushing immediately and never re-triggers");
    }

    /* 3. Walk LEFT away from the spring: must move left with pushing == 0.
     * With SA1 ground accel (12/256 px/frame^2), 25 frames from rest moves ~14 px. */
    x_before_retreat = SN_I(p.qWorldX);
    for (f = 110; f < 135; ++f) {
        step_frame(&w, &p, &tctx, act, SN_IN_LEFT, 0u, (sn_u8)f);
        CHECK(p.pushing == 0u,
              "Left-side spring: walking LEFT away from spring never sets p.pushing");
    }
    CHECK(SN_I(p.qWorldX) <= x_before_retreat - 10,
          "Left-side spring: player walks cleanly away to the left");

    /* 4. Run RIGHT and jump onto the spring top: must bounce with uncurled offsets */
    for (f = 135; f < 220; ++f) {
        sn_u8 held = (f < 175) ? SN_IN_RIGHT : 0u;
        sn_u8 pressed = (f == 155) ? SN_IN_B : 0u;
        if (f >= 155 && f < 170) held |= SN_IN_B;
        step_frame(&w, &p, &tctx, act, held, pressed, (sn_u8)f);
        if (p.spring_state != 0u && p.qSpeedAirY < -SN_Q(6)) {
            saw_bounce = 1;
            CHECK(p.rolling == 0u && p.off_x == 6 && p.off_y == 14 && p.pushing == 0u,
                  "Spring top bounce: uncurls to off_x=6, off_y=14 with pushing=0");
            break;
        }
    }
    CHECK(saw_bounce, "Spring top bounce: jumping onto upward spring launches Sonic upward");
}

static void test_nghz_spring_right_side_retreat(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;
    int saw_push = 0;
    sn_s16 x_at_contact;

    /* Start to the right of NGHZ1 spring (2704, 368) and walk LEFT into its right side */
    setup_act_at(SN_ACT_NGHZ_1, &act, &tctx, &p, &w, 2748, 354);

    for (f = 0; f < 60; ++f) {
        step_frame(&w, &p, &tctx, act, SN_IN_LEFT, 0u, (sn_u8)f);
        if (p.pushing) saw_push = 1;
    }
    CHECK(saw_push, "Right-side spring: actively walking LEFT into spring sets p.pushing");
    /* Idle release for 20 frames: pushing MUST be 0 on every frame and position
     * clears the sr + ox_side + 1 = 2728 boundary (NGHZ1 has a gentle rot=18 slope
     * immediately right of the spring, so Sonic settles at >= 2728 instead of trapping). */
    for (f = 60; f < 80; ++f) {
        step_frame(&w, &p, &tctx, act, 0u, 0u, (sn_u8)f);
        CHECK(p.pushing == 0u,
              "Right-side spring: idle release keeps p.pushing == 0");
    }
    x_at_contact = SN_I(p.qWorldX);
    CHECK(x_at_contact >= 2704 + 12 + 11 + 1,
          "Right-side spring: settled push-out clears sr + ox_side + 1 (>= 2728)");

    /* Walk RIGHT away immediately: must move right within 15 frames with zero pushing */
    for (f = 80; f < 95; ++f) {
        step_frame(&w, &p, &tctx, act, SN_IN_RIGHT, 0u, (sn_u8)f);
        CHECK(p.pushing == 0u,
              "Right-side spring: walking RIGHT away never traps player in p.pushing");
    }
    CHECK(SN_I(p.qWorldX) > x_at_contact + 4,
          "Right-side spring: player moves cleanly right within 15 frames (not trapped 32 frames)");
}

static void test_idle_adjacent_to_spring_never_pushes(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int side;
    int f;

    /* Test standing idle right against left edge (2704-12-11 = 2681) and right edge (2704+12+11+1 = 2728) */
    for (side = 0; side < 2; ++side) {
        sn_s16 start_x = (side == 0) ? (sn_s16)(2704 - 12 - 11) : (sn_s16)(2704 + 12 + 11 + 1);
        setup_act_at(SN_ACT_NGHZ_1, &act, &tctx, &p, &w, start_x, 354);
        for (f = 0; f < 30; ++f) {
            step_frame(&w, &p, &tctx, act, 0u, 0u, (sn_u8)f);
            CHECK(p.pushing == 0u,
                  "Idle adjacent to spring: standing still next to spring never sets p.pushing");
        }
    }
}

static void test_aiz1_spring_proximity_no_stuck_push(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_AIZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    sn_u16 i;
    int tested = 0;

    /* Find an AIZ1 grounded SN_IA_SPRING_UP and verify idle + walk-away never sticks in push pose */
    for (i = 0u; i < act->ia_count; ++i) {
        sn_s16 sx, sy;
        int f;
        int hit_side = 0;
        if (act->ia_type[i] != SN_IA_SPRING_UP) continue;
        sx = act->ia_x[i];
        sy = act->ia_y[i];
        if (sx < 80) continue;

        setup_act_at(SN_ACT_AIZ_1, &act, &tctx, &p, &w, (sn_s16)(sx - 36), (sn_s16)(sy - 14));
        /* Settle 10 frames */
        for (f = 0; f < 10; ++f) {
            step_frame(&w, &p, &tctx, act, 0u, 0u, (sn_u8)f);
        }
        if (p.in_air) continue;

        /* Walk RIGHT up to spring side */
        for (f = 10; f < 55; ++f) {
            step_frame(&w, &p, &tctx, act, SN_IN_RIGHT, 0u, (sn_u8)f);
            if (p.pushing) hit_side = 1;
        }
        if (!hit_side) continue;

        /* Release input: pushing MUST clear on idle */
        for (f = 55; f < 75; ++f) {
            step_frame(&w, &p, &tctx, act, 0u, 0u, (sn_u8)f);
            CHECK(p.pushing == 0u,
                  "AIZ1 spring: idle release next to spring clears p.pushing");
        }
        /* Walk LEFT away: pushing MUST remain 0 */
        for (f = 75; f < 95; ++f) {
            step_frame(&w, &p, &tctx, act, SN_IN_LEFT, 0u, (sn_u8)f);
            CHECK(p.pushing == 0u,
                  "AIZ1 spring: walking away from spring keeps p.pushing == 0");
        }
        tested = 1;
        break;
    }
    CHECK(tested, "AIZ1 spring: exercised at least one grounded Zone 5 SN_IA_SPRING_UP");
}

int main(void) {
    test_nghz_spring_left_side_and_jump_bounce();
    test_nghz_spring_right_side_retreat();
    test_idle_adjacent_to_spring_never_pushes();
    test_aiz1_spring_proximity_no_stuck_push();
    if (g_fail > 0) {
        fprintf(stderr, "test_spring_side_regression: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("test_spring_side_regression: PASS\n");
    return 0;
}
