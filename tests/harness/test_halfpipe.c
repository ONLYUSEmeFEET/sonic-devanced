#include <stdio.h>
#include <string.h>
#include "sn_types.h"
#include "sn_act.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "nghz_act1_gfx.h"
#include "tails_gfx.h"
#include "knuckles_gfx.h"
#include "amy_gfx.h"

static int g_pass = 0;
static int g_fail = 0;

static void check(int cond, const char *name) {
    if (cond) {
        g_pass++;
        printf("  [PASS] %s\n", name);
    } else {
        g_fail++;
        printf("  [FAIL] %s\n", name);
    }
}

static void step_sim(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx,
                     const SnActDesc *act, sn_u8 pad_held, sn_u8 pad_pressed, sn_u8 tick) {
    sn_entities_begin_frame(w);
    sn_entities_step(w, p, tctx, tick);
    sn_player_step(p, tctx, pad_held, pad_pressed, act->ring_x, act->ring_y, act->ring_count);
    sn_entities_step_post_player(w, p);
}

static void init_at(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx,
                    const SnActDesc *act, sn_u8 char_id, sn_s16 wx, sn_s16 wy) {
    memset(p, 0, sizeof(*p));
    memset(w, 0, sizeof(*w));
    memset(tctx, 0, sizeof(*tctx));
    tctx->map = act->coll_map;
    p->active_char = char_id;
    sn_player_init(p, tctx, wx, wy);
    p->active_char = char_id;
    sn_entities_init(w, act);
}

int main(void) {
    const SnActDesc *nghz1 = sn_act_get(SN_ACT_NGHZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;
    sn_u8 ch;

    printf("=== NGHZ Act 1 HalfPipe Wall-Run & 4-Character Animation Tests ===\n");

    /* 1. Verify wall-run sprite frame counts & cell budgets across all 4 characters */
    {
        sn_u16 fi;
        int ok_s = 1, ok_t = 1, ok_k = 1, ok_a = 1;
        for (fi = SN_SFRAME_HP_INIT0; fi < (sn_u16)(SN_SFRAME_HP_INIT0 + 24u); ++fi) {
            if (g_nghz1_sonic_frame_count[fi] == 0u || g_nghz1_sonic_frame_count[fi] > 31u) ok_s = 0;
        }
        for (fi = SN_TFRAME_HP_INIT0; fi < (sn_u16)(SN_TFRAME_HP_INIT0 + 24u); ++fi) {
            if (g_tails_frame_count[fi] == 0u || g_tails_frame_count[fi] > 31u) ok_t = 0;
        }
        for (fi = SN_KFRAME_HP_INIT0; fi < (sn_u16)(SN_KFRAME_HP_INIT0 + 24u); ++fi) {
            if (g_knux_frame_count[fi] == 0u || g_knux_frame_count[fi] > 31u) ok_k = 0;
        }
        for (fi = SN_AFRAME_HP_INIT0; fi < (sn_u16)(SN_AFRAME_HP_INIT0 + 24u); ++fi) {
            if (g_amy_frame_count[fi] == 0u || g_amy_frame_count[fi] > 31u) ok_a = 0;
        }
        check(NGHZ1_SONIC_FRAME_COUNT == 122u && ok_s, "Sonic 24 HalfPipe frames (98..121) valid 1..31 cells");
        check(TAILS_FRAME_COUNT == 129u && ok_t,       "Tails 24 HalfPipe frames (105..128) valid 1..31 cells");
        check(KNUX_FRAME_COUNT == 127u && ok_k,        "Knuckles 24 HalfPipe frames (103..126) valid 1..31 cells");
        check(AMY_FRAME_COUNT == 144u && ok_a,         "Amy 24 HalfPipe frames (120..143) valid 1..31 cells");
    }

    /* 2. Full-speed HalfPipe run across all 4 characters: collects all 15 arching rings + all 3 tilt stages */
    for (ch = 0u; ch < 4u; ++ch) {
        sn_u8 stage_mask = 0u;
        sn_u8 anim_mask = 0u;
        sn_s16 min_y = 2000;
        int exited_cleanly = 0;
        sn_u8 base = (ch == SN_CHAR_ID_TAILS) ? SN_TFRAME_HP_INIT0 :
                     (ch == SN_CHAR_ID_KNUCKLES) ? SN_KFRAME_HP_INIT0 :
                     (ch == SN_CHAR_ID_AMY) ? SN_AFRAME_HP_INIT0 : SN_SFRAME_HP_INIT0;
        sn_u8 fmax = (ch == SN_CHAR_ID_TAILS) ? TAILS_FRAME_COUNT :
                     (ch == SN_CHAR_ID_KNUCKLES) ? KNUX_FRAME_COUNT :
                     (ch == SN_CHAR_ID_AMY) ? AMY_FRAME_COUNT : NGHZ1_SONIC_FRAME_COUNT;
        int frames_valid = 1;

        init_at(&w, &p, &tctx, nghz1, ch, 9880, 970);
        for (f = 0; f < 180; ++f) {
            sn_s16 px, py;
            step_sim(&w, &p, &tctx, nghz1, SN_IN_RIGHT, 0u, (sn_u8)(f & 0xFF));
            px = (sn_s16)(p.qWorldX >> 8);
            py = (sn_s16)(p.qWorldY >> 8);
            if (p.anim_frame >= fmax) {
                frames_valid = 0;
            }
            if (p.halfpipe_mode) {
                if (py < min_y) min_y = py;
                if (p.halfpipe_stage >= 1u && p.halfpipe_stage <= 3u) {
                    stage_mask |= (sn_u8)(1u << (p.halfpipe_stage - 1u));
                    if (p.anim_frame >= (sn_u8)(base + (p.halfpipe_stage - 1u) * 8u) &&
                        p.anim_frame <  (sn_u8)(base + p.halfpipe_stage * 8u)) {
                        anim_mask |= (sn_u8)(1u << (p.halfpipe_stage - 1u));
                    }
                }
            }
            if (px >= 10680 && !p.halfpipe_mode && !p.in_air && py < 1000) {
                exited_cleanly = 1;
            }
        }
        printf("    char=%u rings=%u min_y=%d stage_mask=0x%X anim_mask=0x%X final_x=%d final_y=%d\n",
               (unsigned)ch, (unsigned)p.ring_count, (int)min_y, (unsigned)stage_mask,
               (unsigned)anim_mask, (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8));
        check(frames_valid && stage_mask == 0x07u && anim_mask == 0x07u,
              "HalfPipe transitions all 3 tilt stages & emits valid wall-run sprites");
        check(min_y <= 890 && p.ring_count >= 18u && exited_cleanly,
              "HalfPipe reaches curved wall apex, collects all arching rings, and exits cleanly");
    }

    /* 3. Slow entry (speed <= Q(2.25)) must NOT engage HalfPipe and drops cleanly into lower route */
    {
        int dropped_below = 0;
        init_at(&w, &p, &tctx, nghz1, SN_CHAR_ID_SONIC, 9970, 970);
        p.qSpeedGround = 0x0180;
        p.qSpeedAirX = 0x0180;
        for (f = 0; f < 60; ++f) {
            step_sim(&w, &p, &tctx, nghz1, 0u, 0u, (sn_u8)(f & 0xFF));
            if ((p.qWorldY >> 8) > 1010) {
                dropped_below = 1;
            }
        }
        check(dropped_below && p.halfpipe_mode == 0u,
              "Slow entry drops cleanly into lower path without engaging HalfPipe");
    }

    /* 4. Mid-wall jump press exits HalfPipe cleanly into airborne jump (no softlock) */
    {
        int jumped_off = 0;
        init_at(&w, &p, &tctx, nghz1, SN_CHAR_ID_SONIC, 9880, 970);
        for (f = 0; f < 100; ++f) {
            sn_s16 px = (sn_s16)(p.qWorldX >> 8);
            sn_u8 press = 0u;
            sn_u8 held = SN_IN_RIGHT;
            if (!jumped_off && p.halfpipe_mode && px >= 10200) {
                press = SN_IN_B;
                held = (sn_u8)(SN_IN_RIGHT | SN_IN_B);
                jumped_off = 1;
            }
            step_sim(&w, &p, &tctx, nghz1, held, press, (sn_u8)(f & 0xFF));
            if (jumped_off == 1) {
                check(p.halfpipe_mode == 0u && p.in_air == 1u && p.qSpeedAirY < 0,
                      "Mid-wall jump exits HalfPipe immediately into normal airborne jump");
                jumped_off = 2;
            }
        }
        check(jumped_off == 2, "Mid-wall jump trigger reached during HalfPipe run");
    }

    /* 5. Reverse right-to-left entry through HALFPIPE_END rides arch back to x < 9968 */
    {
        sn_s16 min_y = 2000;
        int saw_hp_rev = 0;
        int exited_left = 0;
        init_at(&w, &p, &tctx, nghz1, SN_CHAR_ID_SONIC, 10700, 970);
        p.qSpeedGround = -0x0600;
        p.qSpeedAirX = -0x0600;
        p.facing_left = 1u;
        for (f = 0; f < 160; ++f) {
            sn_s16 px, py;
            step_sim(&w, &p, &tctx, nghz1, SN_IN_LEFT, 0u, (sn_u8)(f & 0xFF));
            px = (sn_s16)(p.qWorldX >> 8);
            py = (sn_s16)(p.qWorldY >> 8);
            if (p.halfpipe_mode) {
                saw_hp_rev = 1;
                if (py < min_y) min_y = py;
            }
            if (px <= 9960 && !p.halfpipe_mode && !p.in_air && py < 1000) {
                exited_left = 1;
            }
        }
        check(saw_hp_rev && min_y <= 895 && exited_left,
              "Reverse R->L HalfPipe run via HALFPIPE_END rides arch and exits cleanly on left ledge");
    }

    /* 6. Rolling across HalfPipe keeps Sonic curled while riding arch and collecting rings */
    {
        int stayed_rolling_on_arch = 0;
        sn_s16 min_y = 2000;
        init_at(&w, &p, &tctx, nghz1, SN_CHAR_ID_SONIC, 9880, 970);
        for (f = 0; f < 150; ++f) {
            sn_s16 px = (sn_s16)(p.qWorldX >> 8);
            sn_u8 held = (px >= 10020 && px <= 10550) ? SN_IN_DOWN : SN_IN_RIGHT;
            step_sim(&w, &p, &tctx, nghz1, held, 0u, (sn_u8)(f & 0xFF));
            if (p.halfpipe_mode && p.rolling && (p.qWorldY >> 8) < 920) {
                stayed_rolling_on_arch = 1;
            }
            if (p.halfpipe_mode && (p.qWorldY >> 8) < min_y) {
                min_y = (sn_s16)(p.qWorldY >> 8);
            }
        }
        check(stayed_rolling_on_arch && min_y <= 895 && p.ring_count >= 15u,
              "Rolling across HalfPipe stays curled while riding cosine arch and collecting rings");
    }

    printf("\nResult: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
