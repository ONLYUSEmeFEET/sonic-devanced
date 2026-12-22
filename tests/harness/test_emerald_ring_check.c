#include <stdio.h>
#include <string.h>
#include "sn_types.h"
#include "sn_act.h"
#include "sn_terrain.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_boss_z1.h"
#include "sn_boss_z2.h"
#include "sn_save_v2.h"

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

static void init_act(sn_u8 act_id, const SnActDesc **out_act, SnTerrainCtx *tctx,
                     SnPlayerState *p, SnEntityWorld *w,
                     sn_u8 emeralds_mask, sn_u16 act_emeralds_mask) {
    memset(p, 0, sizeof(*p));
    *out_act = sn_act_get(act_id);
    tctx->map = (*out_act)->coll_map;
    p->emeralds_mask = emeralds_mask;
    p->act_emeralds_mask = act_emeralds_mask;
    sn_player_init(p, tctx, (*out_act)->spawn_x, (*out_act)->spawn_y);
    sn_entities_init(w, *out_act);
}

static int find_goal_idx(const SnActDesc *act) {
    sn_u16 i;
    for (i = 0u; i < act->ia_count; ++i) {
        if (act->ia_type[i] == SN_IA_STAGE_GOAL) {
            return (int)i;
        }
    }
    return -1;
}

int main(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int gi;

    printf("=== DV-001 Ring-Check Chaos Emerald Tests ===\n");

    check(SN_EMERALD_RING_REQ == 50u, "SN_EMERALD_RING_REQ is 50");

    /* 1. < 50 rings at non-boss goal post: act clears, no emerald awarded */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w, 0u, 0u);
    gi = find_goal_idx(act);
    check(gi >= 0, "NGHZ Act 1 has SN_IA_STAGE_GOAL");
    if (gi >= 0) {
        p.ring_count = 49u;
        p.qWorldX = SN_Q(act->ia_x[gi] + 2);
        p.qWorldY = SN_Q(act->ia_y[gi]);
        p.cam_x = (sn_s16)(act->ia_x[gi] - 80);
        p.cam_y = (sn_s16)(act->ia_y[gi] - 80);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        check(p.act_cleared == 1u && p.emerald_awarded == 0u &&
              p.emeralds_mask == 0u && p.act_emeralds_mask == 0u,
              "< 50 rings at NGHZ1 goal post awards no emerald");
    }

    /* 2. >= 50 rings at non-boss goal post: awards emerald bit 0 and marks act bit */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w, 0u, 0u);
    if (gi >= 0) {
        p.ring_count = 50u;
        p.qWorldX = SN_Q(act->ia_x[gi] + 2);
        p.qWorldY = SN_Q(act->ia_y[gi]);
        p.cam_x = (sn_s16)(act->ia_x[gi] - 80);
        p.cam_y = (sn_s16)(act->ia_y[gi] - 80);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        check(p.act_cleared == 1u && p.emerald_awarded == 1u &&
              p.emeralds_mask == 0x01u && p.act_emeralds_mask == (sn_u16)(1u << SN_ACT_NGHZ_1),
              ">= 50 rings at NGHZ1 goal post awards emerald 0 and sets act bit 0");
    }

    /* 3. Repeat clear of the same act with >= 50 rings awards NO duplicate emerald */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w, 0x01u, (sn_u16)(1u << SN_ACT_NGHZ_1));
    if (gi >= 0) {
        p.ring_count = 99u;
        p.qWorldX = SN_Q(act->ia_x[gi] + 2);
        p.qWorldY = SN_Q(act->ia_y[gi]);
        p.cam_x = (sn_s16)(act->ia_x[gi] - 80);
        p.cam_y = (sn_s16)(act->ia_y[gi] - 80);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        check(p.act_cleared == 1u && p.emerald_awarded == 0u &&
              p.emeralds_mask == 0x01u && p.act_emeralds_mask == (sn_u16)(1u << SN_ACT_NGHZ_1),
              "repeat clear of NGHZ1 with 99 rings grants no duplicate emerald");
    }

    /* 4. Boss act exclusion: helper, Boss 1 capsule, and Boss 2 capsule never award emeralds */
    memset(&p, 0, sizeof(p));
    p.ring_count = 100u;
    check(sn_player_try_award_act_emerald(&p, SN_ACT_NGHZ_2, 1u) == 0u &&
          p.emerald_awarded == 0u && p.emeralds_mask == 0u && p.act_emeralds_mask == 0u,
          "sn_player_try_award_act_emerald rejects boss act even with 100 rings");

    {
        int f;
        init_act(SN_ACT_NGHZ_2, &act, &tctx, &p, &w, 0u, 0u);
        w.pb_cap_state = 3u;
        w.pb_cap_wx = 10784;
        w.pb_cap_wy = 744;
        p.cam.min_x = 10544;
        p.cam.max_x = 10904;
        p.cam.x = 10664;
        p.ring_count = 80u;
        p.qWorldX = SN_Q(w.pb_cap_wx);
        p.qWorldY = SN_Q(w.pb_cap_wy - 76 - p.off_y + 2);
        p.in_air = 1u;
        p.rolling = 1u;
        p.qSpeedAirY = 0x0200;
        for (f = 0; f < 240 && !p.act_cleared; ++f) {
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)(f & 0xFFu));
            sn_player_step_after_cam(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
        }
        check(p.act_cleared == 1u && p.emerald_awarded == 0u &&
              p.emeralds_mask == 0u && p.act_emeralds_mask == 0u,
              "Boss 1 capsule clear with 80 rings awards no emerald");
    }

    {
        int f;
        init_act(SN_ACT_SBZ_2, &act, &tctx, &p, &w, 0u, 0u);
        w.pb_cap_state = 3u;
        w.pb_cap_wx = 8888;
        w.pb_cap_wy = 1440;
        p.cam.min_x = 8708;
        p.cam.max_x = 9008;
        p.cam.x = 8768;
        p.ring_count = 80u;
        p.qWorldX = SN_Q(w.pb_cap_wx);
        p.qWorldY = SN_Q(w.pb_cap_wy - 76 - p.off_y + 2);
        p.in_air = 1u;
        p.rolling = 1u;
        p.qSpeedAirY = 0x0200;
        for (f = 0; f < 240 && !p.act_cleared; ++f) {
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)(f & 0xFFu));
            sn_player_step_after_cam(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
        }
        check(p.act_cleared == 1u && p.emerald_awarded == 0u &&
              p.emeralds_mask == 0u && p.act_emeralds_mask == 0u,
              "Boss 2 capsule clear with 80 rings awards no emerald");
    }

    /* 5. Sequential 7-emerald cap across distinct non-boss acts (bits 0..6 only) */
    {
        sn_u8 seq_ok = 1u;
        sn_u8 k;
        memset(&p, 0, sizeof(p));
        p.ring_count = 50u;
        for (k = 0u; k < 7u; ++k) {
            sn_u8 act_id = (sn_u8)(k * 2u); /* 0, 2, 4, 6, 8, 10, 12 (non-boss acts) */
            sn_u8 expected_mask = (sn_u8)((1u << (k + 1u)) - 1u);
            p.emerald_awarded = 0u;
            if (sn_player_try_award_act_emerald(&p, act_id, 0u) != 1u ||
                p.emeralds_mask != expected_mask ||
                p.emerald_awarded != 1u) {
                seq_ok = 0u;
            }
        }
        check(seq_ok && p.emeralds_mask == 0x7Fu,
              "7 distinct non-boss acts award emeralds sequentially bits 0..6 (0x7F)");

        /* 8th distinct non-boss act cannot exceed 7 emeralds */
        p.emerald_awarded = 0u;
        check(sn_player_try_award_act_emerald(&p, 14u, 0u) == 0u &&
              p.emeralds_mask == 0x7Fu && p.emerald_awarded == 0u &&
              (p.act_emeralds_mask & (1u << 14u)) == 0u,
              "8th act after 7 emeralds does not exceed 7-emerald cap");
    }

    /* 6. SNDV v3 flash save round-trip preserves emeralds_mask and act_emeralds_mask */
    {
        SnSaveData s_in;
        SnSaveData s_out;
        sn_u8 rec[SN_SAVE_RECORD_SIZE];

        memset(&p, 0, sizeof(p));
        p.ring_count = 55u;
        sn_player_try_award_act_emerald(&p, SN_ACT_SBZ_1, 0u);
        sn_player_try_award_act_emerald(&p, SN_ACT_CPZ_1, 0u);

        sn_save_v2_defaults(&s_in);
        s_in.valid = 1u;
        s_in.emeralds_mask = p.emeralds_mask;
        s_in.act_emeralds_mask = p.act_emeralds_mask;
        sn_save_v2_pack(&s_in, 7u, rec);
        check(sn_save_v2_validate_record(rec) == 1u, "SNDV v3 record with emerald masks passes CRC");
        sn_save_v2_unpack(rec, &s_out);
        check(s_out.emeralds_mask == 0x03u &&
              s_out.act_emeralds_mask == (sn_u16)((1u << SN_ACT_SBZ_1) | (1u << SN_ACT_CPZ_1)),
              "SNDV v3 unpack round-trips emeralds_mask (0x03) and act_emeralds_mask");
    }

    /* 7. DV-001 layout check: 0 special-stage entry springs (IA 102) remain in Z1-Z4 */
    {
        sn_u8 a;
        sn_u16 found_102 = 0u;
        for (a = 0u; a < SN_ACT_COUNT; ++a) {
            const SnActDesc *ad = sn_act_get(a);
            sn_u16 i;
            for (i = 0u; i < ad->ia_count; ++i) {
                if (ad->ia_type[i] == SN_IA_SPECIAL_SPRING) {
                    found_102++;
                }
            }
        }
        check(found_102 == 0u, "DV-001: 0 IA__SPECIAL_SPRING (102) objects in Z1-Z4 NGPC layouts");
    }

    printf("Result: %d/%d passed\n", g_pass, g_pass + g_fail);
    return (g_fail == 0) ? 0 : 1;
}
