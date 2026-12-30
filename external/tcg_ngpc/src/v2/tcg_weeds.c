/*
 * tcg_weeds.c - Lifted EU garden weed spawner, grow-in, and pull tasks.
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#include "tcg_weeds.h"
#include "tcg_task.h"
#include "tcg_gfx_core.h"
#include "tcg_rng.h"
#include "tcg_main.h"

/*
 * Compact 440-bit (55-byte) grass walkability bitmask extracted from EU garden
 * collision/BG tilemap at 0x02019ACC (20 rows x 22 cols; bit = 1 iff tile is
 * 0x0009 or 0x000D). Stored in ROM .rodata (0 BSS).
 */
static const u8 k_garden_grass_bits[55] = {
    0x00u, 0xE2u, 0x01u, 0x80u, 0x08u, 0x00u, 0x38u, 0x00u, 0x00u, 0x3Fu, 0x00u,
    0xC4u, 0x0Fu, 0x00u, 0xFFu, 0x03u, 0xFCu, 0xFFu, 0x80u, 0xFFu, 0xFFu, 0xF0u,
    0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xF3u, 0xFFu, 0xFFu,
    0xFCu, 0xFFu, 0x3Fu, 0x00u, 0xFFu, 0x0Fu, 0x00u, 0xFFu, 0x03u, 0x80u, 0xFFu,
    0x00u, 0xC0u, 0x3Fu, 0x00u, 0xE0u, 0x0Fu, 0x00u, 0xE0u, 0x03u, 0x00u, 0xF8u
};

static s32 weed_sdiv32(s32 num, s32 denom) {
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

u8 tcg_v2_garden_tile_is_grass(u16 row, u16 col) {
    u16 idx;

    if (row >= 20u || col >= 22u) {
        return 0u;
    }
    idx = (u16)(row * 22u + col);
    return (u8)((k_garden_grass_bits[idx >> 3] >> (idx & 7u)) & 1u);
}

/*
 * @va 0x02003050
 * @status AB_PASS
 * EU WeedSpawnerTask: decrements save weed timer, picks a random grass tile
 * from 0x02019ACC, claims the first empty weed slot, and spawns WeedGrowTask.
 * Returns the newly spawned weed task (or NULL if no weed spawned).
 */
TcgTask *tcg_v2_weed_spawner_task_ex(TcgCoreState *core, TcgTask *task) {
    u32 timer;
    u16 wx;
    u16 wy;
    u8 slot;
    TcgTask *weed;

    if ((core->main.state_flags & 0xF3u) != 0u) {
        return 0;
    }
#ifdef TCG_NGPC_GAMEPLAY_EXT
    if (core->garden.tree_count > 3u) {
        return 0;
    }
#else
    if (core->garden.tree_count > 15u) {
        return 0;
    }
#endif

    timer = tcg_rd_u32_le(core->save_sector + TCG_SAV_OFF_WEED_TIMER);
    timer = (u32)(timer - 1ul);
    tcg_wr_u32_le(core->save_sector + TCG_SAV_OFF_WEED_TIMER, timer);
    if (timer != 0ul) {
        return 0;
    }

    timer = tcg_v2_roll_garden_weed_timer(&core->rng_state);
    tcg_wr_u32_le(core->save_sector + TCG_SAV_OFF_WEED_TIMER, timer);

    for (;;) {
        s16 rx = tcg_v2_rng_range(&core->rng_state, 0xA0u);
        s16 ry;
        wx = (u16)((u16)rx + 8u);
        ry = tcg_v2_rng_range(&core->rng_state, 0x88u);
        wy = (u16)((u16)ry + 0x18u);
        if (tcg_v2_garden_tile_is_grass((u16)(wy >> 3), (u16)(wx >> 3)) != 0u) {
            break;
        }
        (void)tcg_v2_rng_next(&core->rng_state);
    }

    slot = 0u;
    while (core->save_sector[TCG_WEED_SAV_BASE_OFF + (u32)slot * 2u] != 0u) {
        slot = (u8)(slot + 1u);
        if (slot > 15u) {
            break;
        }
    }

    weed = tcg_v2_task_create(core, tcg_v2_weed_grow_task, task, 0u);
    if (weed == 0) {
        return 0;
    }

    core->save_sector[TCG_WEED_SAV_BASE_OFF + (u32)slot * 2u] = (u8)(wx & 0xFFu);
    weed->x_int = (s16)(wx & 0xFFu);
    core->save_sector[TCG_WEED_SAV_BASE_OFF + 1u + (u32)slot * 2u] = (u8)(wy & 0xFFu);
    weed->work[0] = (u8)(wy & 0xFFu);
    weed->base_tile = TCG_WEED_TILE_ID;
    weed->attr0_hi = 1u;
    weed->attr1_hi = (u8)tcg_v2_affine_alloc(core);
    weed->attr2_hi = 0x1Cu;
    weed->param_a = slot;
    weed->work[2] = 0u;
    core->garden.tree_count = (u8)(core->garden.tree_count + 1u);

    return weed;
}

void tcg_v2_weed_spawner_task(TcgCoreState *core, TcgTask *task) {
    (void)tcg_v2_weed_spawner_task_ex(core, task);
}

/*
 * @va 0x02003150
 * @status AB_PASS
 * EU WeedGrowTask: scales newly spawned weed in over 64 frames via OAM affine
 * matrix (SWI 0x0F with angle = 0), then releases the affine slot and hands
 * off to WeedTask (0x02003230). Returns 1 if transitioned to WeedTask, else 0.
 */
u8 tcg_v2_weed_grow_task_ex(
    TcgCoreState *core,
    TcgTask *task,
    TcgOamEntry *oam_shadow,
    u16 *opt_affine_src3
) {
    u8 sf = core->main.state_flags;
    u8 transitioned = 0u;

    if ((sf & 0x10u) != 0u) {
        return 0u;
    }

    if ((sf & 0x80u) == 0u) {
        s8 timer;
        task->work[2] = (u8)(task->work[2] + 1u);
        timer = (s8)task->work[2];
        if (timer > 0x3F) {
            tcg_v2_affine_free(core, task->attr1_hi);
            task->y_int = (s16)(u16)task->work[0];
            task->attr1_hi = 0u;
            task->attr0_hi = 0u;
            task->affine_slot = 3u;
            task->fn = tcg_v2_weed_task;
            transitioned = 1u;
        } else {
            s32 y_off = (0x40 - (s32)timer) >> 3;
            s16 scale = (s16)weed_sdiv32(0x4000L, (s32)timer);

            task->y_int = (s16)(y_off + (s32)task->work[0]);
            if (opt_affine_src3 != 0) {
                opt_affine_src3[0] = (u16)scale;
                opt_affine_src3[1] = (u16)scale;
                opt_affine_src3[2] = 0u;
            }
            if (oam_shadow != 0) {
                u16 base_oam = (u16)((u16)task->attr1_hi << 1);
                if (base_oam + 3u < TCG_OAM_COUNT) {
                    oam_shadow[base_oam + 0u].pad_affine = (u16)scale;
                    oam_shadow[base_oam + 1u].pad_affine = 0u;
                    oam_shadow[base_oam + 2u].pad_affine = 0u;
                    oam_shadow[base_oam + 3u].pad_affine = (u16)scale;
                }
            }
        }
    }

    tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
    return transitioned;
}

void tcg_v2_weed_grow_task(TcgCoreState *core, TcgTask *task) {
    (void)tcg_v2_weed_grow_task_ex(core, task, 0, 0);
}

/* EU internal helper 0x020031E8: restores existing weed from save slot */
void tcg_v2_weed_restore_task(TcgCoreState *core, TcgTask *task) {
    u32 off = (u32)task->param_a * 2u;
    u8 wy = core->save_sector[TCG_WEED_SAV_BASE_OFF + 1u + off];

    task->x_int = (s16)(u16)core->save_sector[TCG_WEED_SAV_BASE_OFF + off];
    task->work[0] = wy;
    task->y_int = (s16)(u16)wy;
    task->base_tile = TCG_WEED_TILE_ID;
    task->attr2_hi = 0x1Cu;
    task->affine_slot = 3u;
    task->fn = tcg_v2_weed_task;
}

/*
 * @va 0x02003230
 * @status AB_PASS
 * EU WeedTask: 5-state weed idle / pull handler (work0 = 0..4). Spawns
 * sparkle task in state 1, activates sparkle in state 3 (falling through to
 * state 4), and clears save slot + destroys self when flags != 0 in state 4.
 * Returns spawned sparkle task when state 1 runs, else NULL.
 */
TcgTask *tcg_v2_weed_task_ex(TcgCoreState *core, TcgTask *task) {
    u8 sf = core->main.state_flags;
    TcgTask *sparkle = 0;

    if ((sf & 0x10u) != 0u) {
        return 0;
    }

    if (task->work0 == 0u) {
        tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
        return 0;
    }

    if ((sf & 0x80u) == 0u) {
        if (task->work0 == 1u) {
            sparkle = tcg_v2_task_create(core, tcg_v2_weed_sparkle_task, task, 0u);
            if (sparkle != 0) {
                u8 y_lo = (u8)((u16)task->y_int & 0xFFu);
                sparkle->x_int = task->x_int;
                sparkle->work[0] = y_lo;
                sparkle->y_int = (s16)(u16)y_lo;
                sparkle->base_tile = TCG_WEED_SPARKLE_TILE;
                sparkle->attr2_hi = 0x8Cu;
                task->param_b = sparkle->self_idx;
            }
            task->work0 = (u8)(task->work0 + 1u);
        } else if (task->work0 == 3u || task->work0 == 4u) {
            if (task->work0 == 3u) {
                core->tasks[task->param_b].flags = 1u;
                task->work0 = (u8)(task->work0 + 1u);
            }
            if (task->flags != 0u) {
                core->save_sector[TCG_WEED_SAV_BASE_OFF + (u32)task->param_a * 2u] = 0u;
                core->garden.tree_count = (u8)(core->garden.tree_count - 1u);
                tcg_v2_task_destroy(core, task);
                return 0;
            }
        }
    }

    tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
    return sparkle;
}

void tcg_v2_weed_task(TcgCoreState *core, TcgTask *task) {
    if ((core->main.state_flags & 0x10u) != 0u) {
        return;
    }
    if (task->work0 == 0u) {
        u8 y = task->work[0];
        u8 idx = core->ysort_count;
        if (y > TCG_YSORT_Y_WRAP) {
            y = 0u;
        } else if (y > TCG_YSORT_Y_MAX) {
            y = TCG_YSORT_Y_MAX;
        }
        core->ysort_items[idx].y = y;
        core->ysort_items[idx].task_idx = task->self_idx;
        core->ysort_count = (u8)(idx + 1u);
        return;
    }
    (void)tcg_v2_weed_task_ex(core, task);
}

/* EU internal helper 0x02003308: weed pull sparkle animation task */
void tcg_v2_weed_sparkle_task(TcgCoreState *core, TcgTask *task) {
    u8 sf = core->main.state_flags;

    if ((sf & 0x10u) != 0u) {
        return;
    }

    if ((sf & 0x80u) == 0u && task->flags != 0u) {
        task->work0 = (u8)(task->work0 + 1u);
        if (task->work0 > 9u) {
            task->work0 = 0u;
            task->base_tile = (u16)(task->base_tile + 2u);
            if (task->base_tile > 0x0193u) {
                tcg_v2_task_destroy(core, task);
                return;
            }
        }
    }

    tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
}
