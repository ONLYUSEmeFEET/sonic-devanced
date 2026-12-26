#include <stdio.h>
#include <string.h>
#include "sn_types.h"
#include "sn_act.h"
#include "sn_terrain.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_save_v2.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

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

static int find_ia_idx(const SnActDesc *act, sn_u8 target_type) {
    sn_u16 i;
    for (i = 0u; i < act->ia_count; ++i) {
        if (act->ia_type[i] == target_type) {
            return (int)i;
        }
    }
    return -1;
}

static int draw_list_has(const SnEntityWorld *w, sn_u16 spr_id) {
    sn_u8 i;
    for (i = 0u; i < w->draw_count; ++i) {
        if (w->draw_objs[i].spr_id == spr_id) {
            return 1;
        }
    }
    return 0;
}

int main(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;

    static const sn_u8  k_em_acts[7] = {
        SN_ACT_NGHZ_1, SN_ACT_SBZ_2, SN_ACT_CPZ_1, SN_ACT_IMZ_1,
        SN_ACT_IMZ_2, SN_ACT_AIZ_2, SN_ACT_Z6_2
    };
    static const sn_u16 k_em_x[7] = { 10912u, 3696u, 5104u, 3040u, 6032u, 6800u, 6216u };
    static const sn_u16 k_em_y[7] = {   488u,  296u,  296u,  584u,  728u,  200u,  248u };

    printf("=== DV-001 Direct Collectible Hidden Chaos Emerald Tests ===\n");

    /* 1. Verify exact 7 retail SA1 IA 102 placements and emerald_bit 0..6 mapping */
    {
        sn_u8 a;
        sn_u8 total_102 = 0u;
        int coords_ok = 1;
        int bits_ok = 1;
        sn_u8 seen_bits = 0u;

        for (a = 0u; a < SN_ACT_COUNT; ++a) {
            const SnActDesc *ad = sn_act_get(a);
            sn_u16 i;
            sn_u8 cnt = 0u;
            for (i = 0u; i < ad->ia_count; ++i) {
                if (ad->ia_type[i] == SN_IA_HIDDEN_EMERALD) {
                    cnt++;
                    total_102++;
                }
            }
            if (cnt > 0u) {
                if (ad->emerald_bit >= 7u) {
                    bits_ok = 0;
                } else {
                    seen_bits |= (sn_u8)(1u << ad->emerald_bit);
                }
            } else {
                if (ad->emerald_bit != 0xFFu) {
                    bits_ok = 0;
                }
            }
        }
        for (a = 0u; a < 7u; ++a) {
            const SnActDesc *ad = sn_act_get(k_em_acts[a]);
            int ei = find_ia_idx(ad, SN_IA_HIDDEN_EMERALD);
            if (ei < 0 || ad->ia_x[ei] != k_em_x[a] || ad->ia_y[ei] != k_em_y[a] || ad->emerald_bit != a) {
                coords_ok = 0;
            }
        }
        check(total_102 == 7u && coords_ok && bits_ok && seen_bits == 0x7Fu,
              "All 7 retail SA1 IA 102 coordinates restored with exact emerald_bit 0..6 mapping");
    }

    /* 2. Touch pickup with 0 rings on all 7 emerald acts earns bits 0..6 -> 0x7F */
    {
        sn_u8 k;
        sn_u8 acc_em = 0u;
        sn_u16 acc_act = 0u;
        int all_ok = 1;

        for (k = 0u; k < 7u; ++k) {
            int ei;
            init_act(k_em_acts[k], &act, &tctx, &p, &w, acc_em, acc_act);
            ei = find_ia_idx(act, SN_IA_HIDDEN_EMERALD);
            if (ei < 0) {
                all_ok = 0;
                break;
            }
            p.ring_count = 0u; /* Zero rings required */
            p.cam_x = (sn_s16)(act->ia_x[ei] - 80);
            p.cam_y = (sn_s16)(act->ia_y[ei] - 60);
            /* First observe sprite drawn before touching (40 px left) */
            p.qWorldX = SN_Q(act->ia_x[ei] - 40);
            p.qWorldY = SN_Q(act->ia_y[ei] - 8);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, 0u);
            if (!draw_list_has(&w, OBJ_SPR_CHAOS_EMERALD)) {
                all_ok = 0;
            }
            /* Touch emerald directly with 0 rings */
            p.qWorldX = SN_Q(act->ia_x[ei]);
            p.qWorldY = SN_Q(act->ia_y[ei] - 8);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, 1u);
            if (p.emerald_awarded != 1u ||
                (p.emeralds_mask & (sn_u8)(1u << k)) == 0u ||
                (p.act_emeralds_mask & (sn_u16)(1u << k_em_acts[k])) == 0u) {
                all_ok = 0;
            }
            acc_em = p.emeralds_mask;
            acc_act = p.act_emeralds_mask;
        }
        check(all_ok && acc_em == 0x7Fu,
              "All 7 Hidden Chaos Emeralds render OBJ_SPR_CHAOS_EMERALD and collect with 0 rings (0x7F)");
    }

    /* 3. Legacy 50-ring goal-post trigger is retired (99 rings at goal post awards 0 emeralds) */
    {
        int gi;
        init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w, 0u, 0u);
        gi = find_ia_idx(act, SN_IA_STAGE_GOAL);
        check(gi >= 0, "NGHZ Act 1 has SN_IA_STAGE_GOAL");
        if (gi >= 0) {
            p.ring_count = 99u;
            p.qWorldX = SN_Q(act->ia_x[gi] + 2);
            p.qWorldY = SN_Q(act->ia_y[gi]);
            p.cam_x = (sn_s16)(act->ia_x[gi] - 80);
            p.cam_y = (sn_s16)(act->ia_y[gi] - 80);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, 0u);
            check(p.act_cleared == 1u && p.emerald_awarded == 0u &&
                  p.emeralds_mask == 0u && p.act_emeralds_mask == 0u,
                  "Goal post clear with 99 rings no longer awards emerald (retired 50-ring rule)");
        }
    }

    /* 4. Unbanked emerald respawn resets cleanly on death before act clear */
    {
        int ei;
        init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w, 0u, 0u);
        ei = find_ia_idx(act, SN_IA_HIDDEN_EMERALD);
        p.cam_x = (sn_s16)(act->ia_x[ei] - 80);
        p.cam_y = (sn_s16)(act->ia_y[ei] - 60);
        p.qWorldX = SN_Q(act->ia_x[ei]);
        p.qWorldY = SN_Q(act->ia_y[ei] - 8);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 2u);
        check(p.emerald_awarded == 1u && p.emeralds_mask == 0x01u,
              "Pending emerald set on pickup before act clear");

        /* Simulate death respawn before act clear: restore saved mask + sn_entities_on_respawn */
        p.emeralds_mask = 0u;
        p.act_emeralds_mask = 0u;
        p.emerald_awarded = 0u;
        sn_entities_on_respawn(&w);
        p.qWorldX = SN_Q(act->ia_x[ei] - 40);
        p.qWorldY = SN_Q(act->ia_y[ei] - 8);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 3u);
        check(draw_list_has(&w, OBJ_SPR_CHAOS_EMERALD) && p.emeralds_mask == 0u,
              "Death before act clear restores unbanked mask and respawns Hidden Chaos Emerald");
    }

    /* 5. Revisit once banked: emerald is replaced by breakable 1-UP monitor granting +1 life */
    {
        int ei;
        sn_u8 start_lives;
        init_act(SN_ACT_SBZ_2, &act, &tctx, &p, &w, 0x02u, (sn_u16)(1u << SN_ACT_SBZ_2));
        ei = find_ia_idx(act, SN_IA_HIDDEN_EMERALD);
        start_lives = p.lives;
        p.cam_x = (sn_s16)(act->ia_x[ei] - 80);
        p.cam_y = (sn_s16)(act->ia_y[ei] - 60);
        p.qWorldX = SN_Q(act->ia_x[ei] - 40);
        p.qWorldY = SN_Q(act->ia_y[ei] - 14);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        check(draw_list_has(&w, OBJ_SPR_ITEMBOX_1UP) && !draw_list_has(&w, OBJ_SPR_CHAOS_EMERALD),
              "Revisit after banking renders 1-UP monitor instead of Chaos Emerald");

        /* Attack-break the revisit 1-UP monitor */
        p.qWorldX = SN_Q(act->ia_x[ei]);
        p.qWorldY = SN_Q(act->ia_y[ei] - 14);
        p.in_air = 1u;
        p.rolling = 1u;
        p.qSpeedAirY = 0x0200;
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 1u);
        check(p.lives == (sn_u8)(start_lives + 1u) && p.emerald_awarded == 0u && p.qSpeedAirY == -0x0200,
              "Breaking revisit 1-UP monitor grants +1 life, bounces Sonic, and awards no duplicate emerald");
    }

    /* 6. SNDV v3 flash save round-trip preserves all 7 banked emerald bits and act_emeralds_mask */
    {
        SnSaveData s_in;
        SnSaveData s_out;
        sn_u8 rec[SN_SAVE_RECORD_SIZE];
        sn_u16 expected_act_mask = (sn_u16)(
            (1u << SN_ACT_NGHZ_1) | (1u << SN_ACT_SBZ_2) | (1u << SN_ACT_CPZ_1) |
            (1u << SN_ACT_IMZ_1)  | (1u << SN_ACT_IMZ_2) | (1u << SN_ACT_AIZ_2) |
            (1u << SN_ACT_Z6_2)
        );

        sn_save_v2_defaults(&s_in);
        s_in.valid = 1u;
        s_in.emeralds_mask = 0x7Fu;
        s_in.act_emeralds_mask = expected_act_mask;
        sn_save_v2_pack(&s_in, 7u, rec);
        check(sn_save_v2_validate_record(rec) == 1u, "SNDV v3 record with all 7 emerald bits passes CRC");
        sn_save_v2_unpack(rec, &s_out);
        check(s_out.emeralds_mask == 0x7Fu && s_out.act_emeralds_mask == expected_act_mask,
              "SNDV v3 unpack round-trips emeralds_mask (0x7F) and all 7 act_emeralds_mask bits");
    }

    /* 7. Time Attack mode hides IA 102 completely (no emerald and no 1-UP monitor, matching SA1 special_spring.c:29) */
    {
        int ei;
        sn_u8 start_lives;

        /* 7a. Unbanked emerald in Time Attack: hidden and non-collectible */
        init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w, 0u, 0u);
        p.time_attack_mode = 1u;
        ei = find_ia_idx(act, SN_IA_HIDDEN_EMERALD);
        p.cam_x = (sn_s16)(act->ia_x[ei] - 80);
        p.cam_y = (sn_s16)(act->ia_y[ei] - 60);
        p.qWorldX = SN_Q(act->ia_x[ei]);
        p.qWorldY = SN_Q(act->ia_y[ei] - 8);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        check(!draw_list_has(&w, OBJ_SPR_CHAOS_EMERALD) &&
              !draw_list_has(&w, OBJ_SPR_ITEMBOX_1UP) &&
              p.emerald_awarded == 0u && p.emeralds_mask == 0u,
              "Time Attack hides unbanked Hidden Chaos Emerald and prevents pickup");

        /* 7b. Already-banked emerald in Time Attack: no revisit 1-UP monitor either */
        init_act(SN_ACT_SBZ_2, &act, &tctx, &p, &w, 0x02u, (sn_u16)(1u << SN_ACT_SBZ_2));
        p.time_attack_mode = 1u;
        start_lives = p.lives;
        ei = find_ia_idx(act, SN_IA_HIDDEN_EMERALD);
        p.cam_x = (sn_s16)(act->ia_x[ei] - 80);
        p.cam_y = (sn_s16)(act->ia_y[ei] - 60);
        p.qWorldX = SN_Q(act->ia_x[ei]);
        p.qWorldY = SN_Q(act->ia_y[ei] - 14);
        p.in_air = 1u;
        p.rolling = 1u;
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 1u);
        check(!draw_list_has(&w, OBJ_SPR_ITEMBOX_1UP) &&
              !draw_list_has(&w, OBJ_SPR_CHAOS_EMERALD) &&
              p.lives == start_lives,
              "Time Attack hides banked IA 102 revisit 1-UP monitor");
    }

    /* 8. Character-specific 1-UP monitors (SA1 itembox.c:118-122) for both regular itemboxes
     * and banked IA 102 replacement monitors across all 4 playable characters */
    {
        static const sn_u8 k_chars[4] = {
            SN_CHAR_ID_SONIC, SN_CHAR_ID_TAILS, SN_CHAR_ID_KNUCKLES, SN_CHAR_ID_AMY
        };
        static const sn_u16 k_expected_spr[4] = {
            OBJ_SPR_ITEMBOX_1UP, OBJ_SPR_ITEMBOX_1UP_TAILS,
            OBJ_SPR_ITEMBOX_1UP_KNUX, OBJ_SPR_ITEMBOX_1UP_AMY
        };
        int ci;
        int item_idx = -1;
        int ei;
        int reg_ok = 1;
        int banked_ok = 1;

        init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w, 0u, 0u);
        for (ci = 0; ci < (int)act->item_count; ++ci) {
            if (act->item_type[ci] == SN_ITEM_ONE_UP) {
                item_idx = ci;
                break;
            }
        }
        check(item_idx >= 0, "NGHZ Act 1 has at least one regular 1-UP itembox");
        if (item_idx >= 0) {
            for (ci = 0; ci < 4; ++ci) {
                init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w, 0u, 0u);
                p.active_char = k_chars[ci];
                p.cam_x = (sn_s16)(act->item_x[item_idx] - 80);
                p.cam_y = (sn_s16)(act->item_y[item_idx] - 60);
                p.qWorldX = SN_Q(act->item_x[item_idx] - 48);
                p.qWorldY = SN_Q(act->item_y[item_idx] - 14);
                sn_entities_begin_frame(&w);
                sn_entities_step(&w, &p, &tctx, 0u);
                if (!draw_list_has(&w, k_expected_spr[ci])) {
                    reg_ok = 0;
                }
            }
        }
        check(reg_ok, "Regular 1-UP itembox emits active character head sprite for Sonic/Tails/Knuckles/Amy");

        for (ci = 0; ci < 4; ++ci) {
            init_act(SN_ACT_SBZ_2, &act, &tctx, &p, &w, 0x02u, (sn_u16)(1u << SN_ACT_SBZ_2));
            p.active_char = k_chars[ci];
            ei = find_ia_idx(act, SN_IA_HIDDEN_EMERALD);
            p.cam_x = (sn_s16)(act->ia_x[ei] - 80);
            p.cam_y = (sn_s16)(act->ia_y[ei] - 60);
            p.qWorldX = SN_Q(act->ia_x[ei] - 48);
            p.qWorldY = SN_Q(act->ia_y[ei] - 14);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, 0u);
            if (!draw_list_has(&w, k_expected_spr[ci])) {
                banked_ok = 0;
            }
        }
        check(banked_ok, "Banked IA 102 revisit 1-UP monitor emits active character head sprite for Sonic/Tails/Knuckles/Amy");
    }

    printf("Result: %d/%d passed\n", g_pass, g_pass + g_fail);
    return (g_fail == 0) ? 0 : 1;
}
