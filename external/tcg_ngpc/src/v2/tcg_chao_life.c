/*
 * tcg_chao_life.c - Lifted EU Chao lifecycle AI brain, walk heading picker,
 * body sprite animator, emotiball, eye blink, and shadow tasks.
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#include "tcg_chao_life.h"
#include "tcg_task.h"
#include "tcg_gfx_core.h"
#include "tcg_rng.h"

/* Canonical EU 12-direction angle LUT (0x02018E2A, 12 bytes) */
static const u8 k_chao_dir12_angles[12] = {
    0u, 21u, 43u, 64u, 85u, 107u, 128u, 149u, 171u, 192u, 213u, 235u
};

/* Canonical EU 4-step walk frame cycle (0x02018E36, 4 bytes) */
static const u8 k_chao_walk_cycle[4] = {
    0u, 1u, 0u, 2u
};

/*
 * Canonical EU Chao emotiball & eye-blink offset LUT (0x02018B38, 67 x 5 bytes):
 *   [0] = emotiball dx, [1] = emotiball dy,
 *   [2] = eye dx (0 = no blink), [3] = eye dy, [4] = eye OAM index.
 */
static const s8 k_chao_head_offsets[TCG_CHAO_HEAD_TABLE_COUNT][5] = {
    {  1, -23, -5, -15, 0 }, {  1, -24, -5, -16, 0 }, {  1, -24, -5, -16, 0 },
    {  1, -23, -5, -15, 2 }, {  1, -24, -5, -16, 2 }, {  1, -24, -5, -16, 2 },
    { -7, -23,  0,   0, 0 }, { -7, -24,  0,   0, 0 }, { -7, -24,  0,   0, 0 },
    {  0,   0,  0,   0, 0 }, {  0,   0,  0,   0, 0 }, {  0,   0,  0,   0, 0 },
    {  0,   0,  0,   0, 0 }, {  0,   0,  0,   0, 0 }, {  0,   0,  0,   0, 0 },
    {  0,   0,  0,   0, 0 }, {  0,   0,  0,   0, 0 }, {  0,   0,  0,   0, 0 },
    {  0,   0,  0,   0, 0 }, {  0,   0,  0,   0, 0 }, {  0,   0,  0,   0, 0 },
    {  0,   0,  0,   0, 0 }, {  0,   0,  0,   0, 0 }, {  0,   0,  0,   0, 0 },
    {  0,   0,  0,   0, 0 }, {  0,   0,  0,   0, 0 }, {  0,   0,  0,   0, 0 },
    {  1, -23, -5, -15, 0 }, {  1, -22, -5, -14, 2 }, {  1, -23,  0,   0, 0 },
    {  1, -23,  0,   0, 0 }, {  1, -23,  0,   0, 0 }, {  1, -23,  0,   0, 0 },
    {  1, -22,  0,   0, 0 }, {  0,   0,  0,   0, 0 }, {  0,   0,  0,   0, 0 },
    {  1, -23,  0,   0, 0 }, {  1, -22,  0,   0, 0 }, { -1, -22,  0,   0, 0 },
    {  1, -23,  0,   0, 0 }, {  1, -23,  0,   0, 0 }, {  1, -24,  0,   0, 0 },
    {  1, -23,  0,   0, 0 }, {  1, -23,  0,   0, 0 }, {  1, -23,  0,   0, 0 },
    {  1, -23,  0,   0, 0 }, { -8, -23,  0,   0, 0 }, {  2, -23,  0,   0, 0 },
    {  1, -23, -5, -15, 0 }, {  1, -23,  0,   0, 0 }, {  0, -23,  0,   0, 0 },
    {  2, -23,  0,   0, 0 }, {  1, -23,  0,   0, 0 }, {-12, -19,  0,   0, 0 },
    {-12, -18,  0,   0, 0 }, {  0,   0,  0,   0, 0 }, {  0,   0,  0,   0, 0 },
    {  0,   0,  0,   0, 0 }, {  4, -22,  0,   0, 0 }, {  3, -22,  0,   0, 0 },
    {  1, -23,  0,   0, 0 }, {  1, -23,  0,   0, 0 }, {  1, -23,  0,   0, 0 },
    {  1, -23,  0,   0, 0 }, {  1, -23,  0,   0, 0 }, {  1, -23,  0,   0, 0 },
    {  1, -23,  0,   0, 0 }
};

/* ---- Portable GBA BIOS math helpers (SWI 6 Div, SWI 8 Sqrt, SWI 0xA ArcTan2) ---- */

static s32 chao_asr32(s32 v, u8 sh) {
    if (v >= 0) {
        return (s32)((u32)v >> sh);
    }
    return (s32)(~((~(u32)v) >> sh));
}

static s32 chao_sdiv32(s32 num, s32 denom) {
    u32 un;
    u32 ud;
    u32 q;
    int neg = 0;

    if (denom == 0) {
        return 0;
    }
    if (num < 0) {
        neg = !neg;
        un = (u32)(-(num + 1)) + 1ul;
    } else {
        un = (u32)num;
    }
    if (denom < 0) {
        neg = !neg;
        ud = (u32)(-(denom + 1)) + 1ul;
    } else {
        ud = (u32)denom;
    }
    q = un / ud;
    return neg ? -(s32)q : (s32)q;
}

static u16 chao_bios_sqrt(u32 x) {
    u32 res = 0ul;
    u32 bit = 0x40000000ul;

    while (bit > x) {
        bit >>= 2;
    }
    while (bit != 0ul) {
        if (x >= res + bit) {
            x -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return (u16)res;
}

static s16 chao_bios_arctan(s32 i) {
    s32 a = -chao_asr32(i * i, 14u);
    s32 b = chao_asr32(0xA9L * a, 14u) + 0x390L;
    b = chao_asr32(b * a, 14u) + 0x91CL;
    b = chao_asr32(b * a, 14u) + 0xFB6L;
    b = chao_asr32(b * a, 14u) + 0x16AAL;
    b = chao_asr32(b * a, 14u) + 0x2081L;
    b = chao_asr32(b * a, 14u) + 0x3651L;
    b = chao_asr32(b * a, 14u) + 0xA2F9L;
    return (s16)chao_asr32(i * b, 16u);
}

static u16 chao_bios_arctan2(s32 x, s32 y) {
    s32 res;

    if (y == 0) {
        return (x >= 0) ? 0x0000u : 0x8000u;
    }
    if (x == 0) {
        return (y >= 0) ? 0x4000u : 0xC000u;
    }
    if (y >= 0) {
        if (x >= 0) {
            if (x >= y) {
                res = (s32)chao_bios_arctan(chao_sdiv32(y * 16384L, x));
                return (u16)res;
            }
        } else if (-x >= y) {
            res = (s32)chao_bios_arctan(chao_sdiv32(y * 16384L, x)) + 0x8000L;
            return (u16)res;
        }
        res = 0x4000L - (s32)chao_bios_arctan(chao_sdiv32(x * 16384L, y));
        return (u16)res;
    }
    if (x <= 0) {
        if (-x > -y) {
            res = (s32)chao_bios_arctan(chao_sdiv32(y * 16384L, x)) + 0x8000L;
            return (u16)res;
        }
    } else if (x >= -y) {
        res = (s32)chao_bios_arctan(chao_sdiv32(y * 16384L, x)) + 0x10000L;
        return (u16)res;
    }
    res = 0xC000L - (s32)chao_bios_arctan(chao_sdiv32(x * 16384L, y));
    return (u16)res;
}

static u16 chao_rng_next(TcgCoreState *core) {
    return tcg_v2_rng_next(&core->rng_state);
}

typedef struct ChaoFovCone {
    s16 cx;
    s16 cy;
    s16 p1x;
    s16 p1y;
    s16 p2x;
    s16 p2y;
} ChaoFovCone;

static void chao_build_fov_cone(const TcgTask *chao, ChaoFovCone *cone) {
    s16 d_min = (s16)chao->attr0_hi - 2;
    s16 d_max = (s16)chao->attr0_hi + 2;
    u8 ang_min;
    u8 ang_max;

    if (d_min < 0) {
        d_min = (s16)(d_min + 12);
    }
    if (d_max > 11) {
        d_max = (s16)(d_max - 12);
    }
    ang_min = (u8)((d_min * 21) & 0xFF);
    ang_max = (u8)((d_max * 21) & 0xFF);

    cone->cx = chao->x_int;
    cone->cy = chao->y_int;
    cone->p1x = (s16)(cone->cx + tcg_v2_cos256(ang_min));
    cone->p1y = (s16)(cone->cy + tcg_v2_sin256(ang_min));
    cone->p2x = (s16)(cone->cx + tcg_v2_cos256(ang_max));
    cone->p2y = (s16)(cone->cy + tcg_v2_sin256(ang_max));
}

static u8 chao_point_in_fov(
    const ChaoFovCone *cone,
    s16 tx,
    s16 ty,
    u16 *out_dist,
    s16 *out_dx,
    s16 *out_dy
) {
    s32 dy = (s32)ty - (s32)cone->cy;
    s32 rx = (s32)cone->cx - (s32)tx;
    s32 c1 = ((s32)cone->cx - (s32)cone->p1x) * dy + ((s32)cone->cy - (s32)cone->p1y) * rx;
    s32 c2;
    s16 dx16;
    s16 dy16;
    u16 dist;

    if (c1 > 0) {
        return 0u;
    }
    c2 = ((s32)cone->cx - (s32)cone->p2x) * dy + ((s32)cone->cy - (s32)cone->p2y) * rx;
    if (c2 < 0) {
        return 0u;
    }
    dx16 = (s16)(tx - cone->cx);
    dy16 = (s16)(ty - cone->cy);
    dist = chao_bios_sqrt((u32)((s32)dx16 * (s32)dx16 + (s32)dy16 * (s32)dy16));
    if (dist > 0x27u) {
        return 0u;
    }
    *out_dist = dist;
    *out_dx = dx16;
    *out_dy = dy16;
    return 1u;
}

static void chao_start_walk_to_target(TcgTask *chao, u8 state, u16 dist, s16 dx, s16 dy) {
    u16 ang16;
    s16 vx;
    s16 vy;

    chao->attr1_hi = state;
    chao->flags = 0x40u;
    chao->base_tile = (u16)chao_sdiv32((s32)((u32)dist << 16), 0x3000L);
    ang16 = chao_bios_arctan2((s32)dx, (s32)dy);
    chao->param_a = (u8)(ang16 >> 8);
    chao->work0 = 0x3Cu;
    vx = (s16)((s32)tcg_v2_cos256(chao->param_a) * 48L);
    vy = (s16)((s32)tcg_v2_sin256(chao->param_a) * 48L);
    tcg_wr_u16_le(chao->work + 5u, (u16)vx);
    tcg_wr_u16_le(chao->work + 3u, (u16)vy);
}

/*
 * @va 0x020052E8
 * @status AB_PASS
 * EU ChaoDecideAction: selects the Chao's next AI state (216k runaway when
 * age == 0, wake/sleep, fruit sight, TV sight, idle emotes, hunger/sleepiness/
 * mood/weed-disgust reactions, thought bubbles, or random 12-way walk).
 */
void tcg_v2_chao_decide_action(
    TcgCoreState *core,
    TcgTask *chao,
    const u8 *fruit_active,
    u8 *opt_target_fruit_task
) {
    const u8 *save = core->save_sector;
    s16 r;
    u8 cur_state;
    u8 slot;
    ChaoFovCone cone;
    u16 dist;
    s16 dx;
    s16 dy;

    chao->flags = 0u;

    /* 216k runaway / farewell trigger when Chao age counter reaches 0 */
    if (tcg_rd_u32_le(save + TCG_SAV_OFF_CHAO_AGE) == 0ul) {
        chao->attr1_hi = 0x20u;
        return;
    }

    r = tcg_v2_rng_range(&core->rng_state, 3u);
    chao->base_tile = (u16)((s32)(r + 3) * 60L);

    cur_state = chao->attr1_hi;
    if (cur_state == 0x17u) {
        chao->attr1_hi = 0x19u;
        return;
    }
    if (cur_state != 0x16u) {
        tcg_v2_chao_pick_walk_dir(core, chao);
        chao->attr1_hi = 0x16u;
        return;
    }

    /* 30% chance to continue walking in a newly chosen heading */
    if ((s16)(chao_rng_next(core) - 0x2666u) < 0) {
        tcg_v2_chao_pick_walk_dir(core, chao);
        chao->attr1_hi = 0x16u;
        return;
    }

    /* Sleepiness threshold */
    if (save[0x75u] > 0xC7u) {
        chao->work0 = 0u;
        chao->attr1_hi = 0x17u;
        return;
    }

    /* Hungry (belly <= 66): scan visible fruits within FOV cone and 39 px */
    if (save[TCG_SAV_OFF_CHAO_BELLY] <= 0x42u && fruit_active != 0) {
        chao_build_fov_cone(chao, &cone);
        for (slot = 0u; slot < TCG_CHAO_FRUIT_SLOTS; ++slot) {
            s16 fx;
            s16 fy;
            if (fruit_active[slot] == 0u) {
                continue;
            }
            fx = (s16)(u16)save[0x21u + (u32)slot * 2u];
            fy = (s16)(u16)save[0x22u + (u32)slot * 2u];
            if (chao_point_in_fov(&cone, fx, fy, &dist, &dx, &dy) != 0u) {
                chao_start_walk_to_target(chao, 0x24u, dist, dx, dy);
                chao->param_b = slot;
                if (opt_target_fruit_task != 0) {
                    *opt_target_fruit_task = fruit_active[slot];
                }
                return;
            }
        }
    }

    /* Check placed TV (save[0x35] != 0, save[0x36] <= 0x8F) in FOV cone */
    if (save[0x35u] != 0u && save[0x36u] <= 0x8Fu) {
        s16 tv_x = (s16)(u16)save[0x35u];
        s16 tv_y = (s16)((u16)save[0x36u] + 4u);
        s16 target_x = (s16)(tv_x + ((chao->x_int >= tv_x) ? 8 : -8));

        chao_build_fov_cone(chao, &cone);
        if (chao_point_in_fov(&cone, target_x, tv_y, &dist, &dx, &dy) != 0u) {
            chao_start_walk_to_target(chao, 0x25u, dist, dx, dy);
            return;
        }
    }

    /* Idle animation roll (10% / 5% / 5% / 5% / 5%) */
    r = (s16)chao_rng_next(core);
    r = (s16)(r - 0x0CCC);
    if (r < 0) {
        chao->attr1_hi = 0x1Eu;
        return;
    }
    r = (s16)(r - 0x0666);
    if (r < 0) {
        chao->attr1_hi = 0x1Bu;
        return;
    }
    r = (s16)(r - 0x0666);
    if (r < 0) {
        chao->attr1_hi = 0x1Au;
        return;
    }
    r = (s16)(r - 0x0666);
    if (r < 0) {
        chao->attr1_hi = 0x19u;
        return;
    }
    r = (s16)(r - 0x0666);
    if (r < 0) {
        chao->attr1_hi = 0x1Cu;
        return;
    }

    /* Needs / mood / weed-count emote roll */
    r = (s16)chao_rng_next(core);
    r = (s16)(r - 0x1FFF);
    if (r < 0) {
        u8 belly = save[TCG_SAV_OFF_CHAO_BELLY];
        if (belly == 0u) {
            chao->attr1_hi = 0x2Bu;
            chao->base_tile = 0x78u;
            return;
        }
        if (belly <= 0x42u) {
            chao->attr1_hi = 0x2Du;
            chao->param_a = 0x14u;
            chao->work0 = 0u;
            return;
        }
        tcg_v2_chao_pick_walk_dir(core, chao);
        chao->attr1_hi = 0x16u;
        return;
    }
    r = (s16)(r - 0x1FFF);
    if (r < 0) {
        if (save[0x75u] > 0x95u) {
            chao->attr1_hi = 0x2Eu;
            chao->param_a = 0x0Fu;
            chao->work0 = 0u;
            return;
        }
        tcg_v2_chao_pick_walk_dir(core, chao);
        chao->attr1_hi = 0x16u;
        return;
    }
    r = (s16)(r - 0x1FFF);
    if (r < 0) {
        u8 mood = save[TCG_SAV_OFF_CHAO_MOOD];
        if (mood > 0xBDu) {
            chao->attr1_hi = 0x30u;
            chao->param_a = 0x1Eu;
            chao->work0 = 0u;
            return;
        }
        if (mood > 0xA5u) {
            chao->attr1_hi = 0x12u;
            return;
        }
        if (mood == 0u) {
            chao->attr1_hi = 0x31u;
            chao->param_a = 0x1Eu;
            chao->work0 = 0u;
            return;
        }
#ifdef TCG_NGPC_GAMEPLAY_EXT
        if (mood <= 0x32u && core->garden.tree_count > 3u) {
#else
        if (mood <= 0x32u && core->garden.tree_count > 9u) {
#endif
            chao->attr1_hi = 0x2Fu;
            chao->param_a = 0x0Fu;
            chao->work0 = 0u;
            return;
        }
        tcg_v2_chao_pick_walk_dir(core, chao);
        chao->attr1_hi = 0x16u;
        return;
    }
    r = (s16)(r - 0x1999);
    if (r < 0) {
        u8 boredom = save[0x76u];
        if (boredom > 0x84u) {
            chao->attr1_hi = 0x2Cu;
            chao->base_tile = 0x78u;
            return;
        }
        if (boredom > 0x63u) {
            chao->attr1_hi = 0x32u;
            chao->base_tile = 0x78u;
            return;
        }
        tcg_v2_chao_pick_walk_dir(core, chao);
        chao->attr1_hi = 0x16u;
        return;
    }

    /* Thought bubble roll */
    r = (s16)chao_rng_next(core);
    r = (s16)(r - 0x1333);
    if (r < 0) {
        if (save[0xCDu] != 0u) {
            chao->work0 = 0x65u;
        } else {
            chao->work0 = (chao_rng_next(core) <= 0x3FFFu) ? 0x63u : 0x61u;
        }
        chao->attr1_hi = 0x27u;
        return;
    }
    r = (s16)(r - 0x0CCC);
    if (r < 0) {
        chao->work0 = (save[0xCEu] != 0u) ? 0x77u : 0x67u;
        chao->attr1_hi = 0x27u;
        return;
    }
    r = (s16)(r - 0x1333);
    if (r < 0) {
        chao->work0 = (chao_rng_next(core) <= 0x3FFFu) ? 0x69u : 0x6Bu;
        chao->attr1_hi = 0x27u;
        return;
    }
    r = (s16)(r - 0x3FFF);
    if (r < 0) {
        u8 belly = save[TCG_SAV_OFF_CHAO_BELLY];
        if (belly == 0u) {
            chao->work0 = 0x75u;
            chao->attr1_hi = 0x29u;
            return;
        }
        if (belly <= 0x10u) {
            chao->work0 = 0x73u;
            chao->attr1_hi = 0x29u;
            return;
        }
        if (belly <= 0x21u) {
            chao->work0 = 0x71u;
            chao->attr1_hi = 0x29u;
            return;
        }
        if (belly <= 0x32u) {
            chao->work0 = 0x6Fu;
            chao->attr1_hi = 0x29u;
            return;
        }
        if (belly <= 0x42u) {
            chao->work0 = 0x6Du;
            chao->attr1_hi = 0x27u;
            return;
        }
        tcg_v2_chao_pick_walk_dir(core, chao);
        chao->attr1_hi = 0x16u;
        return;
    }

    if (save[0xCFu] != 0u) {
        chao->work0 = 0x81u;
        chao->attr1_hi = 0x27u;
        return;
    }

    tcg_v2_chao_pick_walk_dir(core, chao);
    chao->attr1_hi = 0x16u;
}

/*
 * @va 0x02005904
 * @status AB_PASS
 * EU ChaoPickWalkDir: jitters 12-way heading by -2..+2 (mod 12), computes
 * fixed-point velocity (cos/sin * 48), and resets fractional position.
 */
void tcg_v2_chao_pick_walk_dir(TcgCoreState *core, TcgTask *chao) {
    s16 r = tcg_v2_rng_range(&core->rng_state, 5u);
    s8 dir = (s8)((u8)(r + (s16)chao->attr0_hi - 2));
    u8 ang;
    s16 vx;
    s16 vy;

    if (dir > 11) {
        dir = (s8)(dir - 12);
    } else if (dir < 0) {
        dir = (s8)(dir + 12);
    }

    chao->attr0_hi = (u8)dir;
    ang = k_chao_dir12_angles[(u8)dir];
    vx = (s16)((s32)tcg_v2_cos256(ang) * 48L);
    vy = (s16)((s32)tcg_v2_sin256(ang) * 48L);
    tcg_wr_u16_le(chao->work + 5u, (u16)vx);
    tcg_wr_u16_le(chao->work + 3u, (u16)vy);
    chao->y_frac = 0u;
    chao->x_frac = 0u;
}

/*
 * @va 0x0200596C
 * @status AB_PASS
 * EU ChaoDir12ToDir4: maps 12-way direction 0..11 to 4-way facing 0..3.
 */
u8 tcg_v2_chao_dir12_to_dir4(u8 dir12) {
    if (dir12 <= 1u) {
        return 0u;
    }
    if (dir12 <= 4u) {
        return 1u;
    }
    if (dir12 <= 7u) {
        return 2u;
    }
    if (dir12 <= 10u) {
        return 3u;
    }
    return 0u;
}

/*
 * @va 0x02005990
 * @status AB_PASS
 * EU ChaoBodySpriteTask: synchronizes Chao body sprite to parent Chao task,
 * selects animation frame and facing flip across all 50 Chao states, emits
 * footstep (SE 15) and snore (SE 20) cues, and submits to Y-sort.
 */
/* Isolated helper so NgpCraft 0.1.0-alpha never clobbers XIY (parent) with IY (x_int). */
static u8 chao_body_sync_from_parent(TcgTask *task, const TcgTask *parent) {
    u8 pf = parent->flags;
    s16 px = parent->x_int;
    u8 py = parent->attr2_hi;
    u8 pw0 = parent->work[0];
    u8 pst = parent->attr1_hi;

    task->flags = pf;
    task->x_int = px;
    task->y_int = (s16)(u16)py;
    task->work[0] = pw0;
    return pst;
}

void tcg_v2_chao_body_sprite_task_ex(
    TcgCoreState *core,
    TcgTask *task,
    u8 chao_alive,
    const TcgTask *opt_aux_task,
    TcgChaoSpriteOut *opt_out
) {
    u8 sf = core->main.state_flags;

    if (opt_out != 0) {
        opt_out->updated = 0u;
        opt_out->oam_idx = 0u;
    }

    if ((sf & 0x10u) != 0u) {
        return;
    }
    if (chao_alive == 0u) {
        tcg_v2_task_destroy(core, task);
        return;
    }

    if ((sf & 0x80u) == 0u) {
        TcgTask *parent = &core->tasks[task->param_b];
        u8 flip = 1u;
        u8 frame = 0x1Bu;
        u8 d4;
        u8 p_state = chao_body_sync_from_parent(task, parent);

        switch (p_state) {
        case 0x01u:
        case 0x17u:
            if (tcg_v2_chao_dir12_to_dir4(parent->attr0_hi) == 0u) {
                flip = 0u;
                parent->flags = (u8)(parent->flags | 0x80u);
            } else {
                parent->flags = (u8)(parent->flags & 0x7Fu);
            }
            frame = ((core->main.frame_counter & 0x60ul) != 0ul) ? 0x36u : 0x35u;
            if ((core->main.frame_counter & 0x7Ful) == 0x20ul &&
                (core->main.state_flags & 3u) == 0u) {
                m4aSongNumStart(TCG_SE_20);
            }
            break;

        case 0x0Au:
            frame = 0x28u;
            break;

        case 0x0Bu:
            task->work[6] = 0u;
            task->work[5] = 0u;
            frame = 0u;
            break;

        case 0x0Cu:
            task->work[5] = (u8)(task->work[5] + 1u);
            if (task->work[5] > 0x0Bu) {
                task->work[5] = 0u;
                task->work[6] = (u8)(task->work[6] + 1u);
            }
            frame = (u8)(k_chao_walk_cycle[task->work[6] & 3u] + 0x2Du);
            break;

        case 0x0Eu:
            if ((parent->flags & 0x80u) != 0u) {
                flip = 0u;
            }
            frame = 0x24u;
            task->work[5] = 0x30u;
            break;

        case 0x0Fu:
            if ((parent->flags & 0x80u) != 0u) {
                flip = 0u;
            }
            task->work[5] = (u8)(task->work[5] + 1u);
            frame = ((task->work[5] & 0x30u) == 0u) ? 0x26u : 0x25u;
            break;

        case 0x11u: {
            u8 val = (opt_aux_task != 0) ? opt_aux_task->param_a : 0u;
            u8 idx = (u8)((((s32)val + 0x10L) >> 5) & 3L);
            frame = (u8)(k_chao_walk_cycle[idx] + 0x31u);
            break;
        }

        case 0x13u:
            frame = (u8)((parent->work0 & 1u) + 0x27u);
            break;

        case 0x15u:
            if ((task->flags & 0x80u) != 0u) {
                flip = 0u;
            }
            if (parent->work0 == 0u) {
                frame = 0x25u;
            } else {
                frame = (u8)(((parent->work0 - 1u) & 1u) + 0x3Au);
            }
            break;

        case 0x16u:
        case 0x20u:
        case 0x22u:
            task->work[5] = (u8)(task->work[5] + 1u);
            if (task->work[5] > 0x11u) {
                task->work[5] = 0u;
                task->work[6] = (u8)(task->work[6] + 1u);
                if ((task->work[6] & 3u) == 0u &&
                    (core->main.state_flags & 3u) == 0u) {
                    m4aSongNumStart(TCG_SE_15);
                }
            }
            d4 = tcg_v2_chao_dir12_to_dir4(parent->attr0_hi);
            if (d4 == 0u) {
                flip = 0u;
                d4 = 2u;
            }
            frame = (u8)((u8)((d4 - 1u) * 3u) + k_chao_walk_cycle[task->work[6] & 3u]);
            break;

        case 0x19u:
            d4 = tcg_v2_chao_dir12_to_dir4(parent->attr0_hi);
            if (d4 == 0u) {
                flip = 0u;
                d4 = 2u;
            } else if (d4 == 3u) {
                d4 = 1u;
            }
            frame = (u8)(d4 + 0x1Au);
            break;

        case 0x1Au:
        case 0x21u:
        case 0x23u:
            d4 = tcg_v2_chao_dir12_to_dir4(parent->attr0_hi);
            if (d4 == 0u) {
                flip = 0u;
                d4 = 2u;
            }
            frame = (u8)((d4 - 1u) * 3u);
            break;

        case 0x1Bu:
            frame = 0x30u;
            break;

        case 0x1Du:
            frame = (parent->work0 == 0u) ? 0x30u : 0x42u;
            break;

        case 0x1Fu:
        case 0x27u:
        case 0x28u:
            frame = 0u;
            break;

        case 0x24u:
        case 0x25u:
            task->work[5] = (u8)(task->work[5] + 1u);
            if (task->work[5] > 0x11u) {
                task->work[5] = 0u;
                task->work[6] = (u8)(task->work[6] + 1u);
                if ((task->work[6] & 3u) == 0u &&
                    (core->main.state_flags & 3u) == 0u) {
                    m4aSongNumStart(TCG_SE_15);
                }
            }
            d4 = (u8)(((u8)(parent->param_a + 0x20u)) >> 6);
            if (d4 == 0u) {
                flip = 0u;
                d4 = 2u;
            }
            frame = (u8)((u8)((d4 - 1u) * 3u) + k_chao_walk_cycle[task->work[6] & 3u]);
            break;

        case 0x26u:
            if ((parent->flags & 0x80u) != 0u) {
                flip = 0u;
            }
            frame = 0x1Cu;
            break;

        case 0x29u:
        case 0x2Au:
            frame = 0x2Cu;
            break;

        case 0x2Bu:
            frame = ((core->main.frame_counter & 0x18ul) == 0ul) ? 0x3Eu : 0x3Fu;
            break;

        case 0x2Cu:
            frame = ((core->main.frame_counter & 0x18ul) == 0ul) ? 0x40u : 0x41u;
            break;

        case 0x2Du:
            frame = (parent->work0 == 0u) ? 0u : (u8)((parent->work0 & 1u) + 0x2Bu);
            break;

        case 0x2Eu:
            switch (parent->work0) {
            case 1u:
            case 6u:
            case 7u:
                frame = 0x3Cu;
                break;
            case 2u:
            case 3u:
            case 4u:
            case 5u:
                frame = 0x3Du;
                break;
            default:
                frame = 0u;
                break;
            }
            break;

        case 0x2Fu:
            switch (parent->work0) {
            case 3u:
            case 5u:
            case 7u:
                frame = 0x1Eu;
                break;
            case 4u:
            case 6u:
                frame = 0x1Fu;
                break;
            default:
                frame = 0x1Du;
                break;
            }
            break;

        case 0x30u:
            if (parent->work0 == 1u) {
                frame = 0x29u;
            } else if (parent->work0 >= 2u && parent->work0 <= 3u) {
                frame = 0x2Au;
            } else {
                frame = 0u;
            }
            break;

        case 0x31u:
            if (parent->work0 == 1u) {
                frame = 0x20u;
            } else if (parent->work0 >= 2u && parent->work0 <= 3u) {
                frame = 0x21u;
            } else {
                frame = 0u;
            }
            break;

        case 0x32u:
            frame = 0x34u;
            break;

        default:
            frame = 0x1Bu;
            break;
        }

        task->base_tile = (u16)((u16)frame * 9u + TCG_CHAO_BODY_BASE_TILE);
        task->work0 = frame;
        task->work[1] = flip;
        if (opt_out != 0) {
            opt_out->updated = 1u;
            opt_out->oam_idx = flip;
        }
    }

    if ((task->flags & 1u) == 0u) {
        tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
    }
}

void tcg_v2_chao_body_sprite_task(TcgCoreState *core, TcgTask *task) {
    tcg_v2_chao_body_sprite_task_ex(
        core,
        task,
        core->garden.chao_alive_flag,
        0,
        0
    );
}

/*
 * @va 0x02005E24
 * @status AB_PASS
 * EU ChaoEmotionBallTask: tracks the Chao head position with spring smoothing
 * and sine bobbing, selects emotion OAM shape from parent flags & 0x78.
 */
void tcg_v2_chao_emotiball_task_ex(
    TcgCoreState *core,
    TcgTask *task,
    u8 chao_alive,
    TcgChaoSpriteOut *opt_out
) {
    u8 sf = core->main.state_flags;
    TcgTask *body;

    if (opt_out != 0) {
        opt_out->updated = 0u;
        opt_out->oam_idx = 0u;
    }

    if ((sf & 0x10u) != 0u) {
        return;
    }
    if (chao_alive == 0u) {
        tcg_v2_task_destroy(core, task);
        return;
    }

    body = &core->tasks[task->param_b];
    if ((sf & 0x80u) == 0u) {
        u8 emo = (u8)(body->flags & 0x78u);
        u8 oam_idx;
        u8 frame = body->work0;
        s8 dx = 0;
        s8 dy = 0;
        s16 err_x;
        s16 err_y;
        u32 x32;
        u32 by32;
        s16 bob;

        if (emo == 0x40u) {
            oam_idx = 1u;
        } else if (emo == 0x20u) {
            oam_idx = 2u;
        } else if (emo == 0x10u) {
            oam_idx = ((core->main.frame_counter & 0x10ul) != 0ul) ? 3u : 4u;
        } else if (emo == 0x08u) {
            oam_idx = ((core->main.frame_counter & 0x08ul) != 0ul) ? 5u : 6u;
        } else {
            oam_idx = 0u;
        }

        if (opt_out != 0) {
            opt_out->updated = 1u;
            opt_out->oam_idx = oam_idx;
        }

        if (frame < TCG_CHAO_HEAD_TABLE_COUNT) {
            dx = k_chao_head_offsets[frame][0];
            dy = k_chao_head_offsets[frame][1];
        }
        if ((s8)body->work[1] == 0) {
            dx = (s8)(-(s32)dx - 6L);
        }

        err_x = (s16)((s32)dx + (s32)body->x_int - (s32)task->x_int);
        x32 = ((u32)task->x_frac | ((u32)(u16)task->x_int << 16)) +
              (u32)((u32)(s32)err_x << 13);
        task->x_frac = (u16)(x32 & 0xFFFFul);
        task->x_int = (s16)(x32 >> 16);

        by32 = tcg_rd_u32_le(task->work + 3u);
        err_y = (s16)((s32)dy + (s32)body->y_int - (s32)(s16)(by32 >> 16));
        by32 = by32 + (u32)((u32)(s32)err_y << 14);
        tcg_wr_u32_le(task->work + 3u, by32);

        {
            s16 sv = tcg_v2_sin256(task->work0);
            bob = (sv >= 0) ? (s16)(sv >> 7) : (s16)(-((s16)(-sv) >> 7));
        }
        /* Reload high 16 bits from task->work+5 after calls so NgpCraft does not clobber by32 in XIZ */
        task->y_int = (s16)((s16)tcg_rd_u16_le(task->work + 5u) + bob);
        task->work0 = (u8)(task->work0 + 4u);
    }

    if ((body->flags & 1u) == 0u) {
        tcg_v2_ysort_add(core, task->self_idx, body->work[0]);
    }
}

void tcg_v2_chao_emotiball_task(TcgCoreState *core, TcgTask *task) {
    tcg_v2_chao_emotiball_task_ex(
        core,
        task,
        core->garden.chao_alive_flag,
        0
    );
}

/*
 * @va 0x02005F44
 * @status AB_PASS
 * EU ChaoEyeBlinkTask: drives Chao periodic double-blink timing (180/11 open,
 * 5 closed) and positions the closed-eye overlay sprite from k_chao_head_offsets.
 */
void tcg_v2_chao_eye_blink_task_ex(
    TcgCoreState *core,
    TcgTask *task,
    u8 chao_alive,
    TcgChaoSpriteOut *opt_out
) {
    u8 sf = core->main.state_flags;
    TcgTask *body;
    u8 frame;
    s8 ex = 0;
    s8 ey = 0;
    u8 eye_oam = 0u;

    if (opt_out != 0) {
        opt_out->updated = 0u;
        opt_out->oam_idx = 0u;
    }

    if ((sf & 0x10u) != 0u) {
        return;
    }
    if (chao_alive == 0u) {
        tcg_v2_task_destroy(core, task);
        return;
    }

    body = &core->tasks[task->param_b];
    if ((sf & 0x80u) == 0u) {
        if ((body->flags & 4u) != 0u) {
            task->flags = 1u;
        } else if (task->flags == 0u) {
            u8 limit = ((task->work0 & 1u) != 0u) ? 0x0Bu : 0xB4u;
            task->param_a = (u8)(task->param_a + 1u);
            if (task->param_a < limit) {
                return;
            }
            task->param_a = 0u;
            task->flags = 1u;
            return;
        } else {
            task->param_a = (u8)(task->param_a + 1u);
            if (task->param_a > 4u) {
                task->param_a = 0u;
                task->flags = 0u;
                task->work0 = (u8)(task->work0 + 1u);
            }
        }
    }

    frame = body->work0;
    if (frame < TCG_CHAO_HEAD_TABLE_COUNT) {
        ex = k_chao_head_offsets[frame][2];
        ey = k_chao_head_offsets[frame][3];
        eye_oam = (u8)k_chao_head_offsets[frame][4];
    }
    if (ex == 0) {
        return;
    }
    if ((s8)body->work[1] == 0) {
        ex = (s8)(-(s32)ex);
        if (eye_oam != 0u) {
            eye_oam = 1u;
        }
    }

    task->x_int = (s16)((s32)ex + (s32)body->x_int);
    task->y_int = (s16)((s32)ey + (s32)body->y_int);
    if (opt_out != 0) {
        opt_out->updated = 1u;
        opt_out->oam_idx = eye_oam;
    }

    if (task->flags != 0u && (body->flags & 1u) == 0u) {
        tcg_v2_ysort_add(core, task->self_idx, body->work[0]);
    }
}

void tcg_v2_chao_eye_blink_task(TcgCoreState *core, TcgTask *task) {
    tcg_v2_chao_eye_blink_task_ex(
        core,
        task,
        core->garden.chao_alive_flag,
        0
    );
}

/*
 * @va 0x0200605C
 * @status AB_PASS
 * EU ChaoShadowTask: tracks parent Chao X and ground Y, submitting shadow at Y=0.
 */
void tcg_v2_chao_shadow_task_ex(
    TcgCoreState *core,
    TcgTask *task,
    u8 chao_alive
) {
    TcgTask *body;

    if ((core->main.state_flags & 0x10u) != 0u) {
        return;
    }
    if (chao_alive == 0u) {
        tcg_v2_task_destroy(core, task);
        return;
    }

    body = &core->tasks[task->param_b];
    task->x_int = body->x_int;
    task->y_int = (s16)(u16)body->work[0];
    if ((body->flags & 1u) == 0u) {
        tcg_v2_ysort_add(core, task->self_idx, 0u);
    }
}

void tcg_v2_chao_shadow_task(TcgCoreState *core, TcgTask *task) {
    tcg_v2_chao_shadow_task_ex(
        core,
        task,
        core->garden.chao_alive_flag
    );
}
