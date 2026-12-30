/*
 * tcg_shop.c - Lifted EU Shop panel, shop items, garden fruits, eggs, toys,
 * arc toss, and Chao fruit-eating affine tasks (0x0200629C..0x020076C4).
 *
 * Verified against build/oracle/sa1eu_tcg.gba (Ghidra EU sa1eu-tcg).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 * Zero C string literals in src/v2/.
 */
#include "tcg_shop.h"
#include "tcg_gfx_core.h"
#include "tcg_menu.h"
#include "tcg_rng.h"
#include "tcg_task.h"

/* EU Garden pond/obstacle walkability map (20 rows x 22 cols @ 0x02019E3C) */
const u8 tcg_eu_walk_map[440] = {
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u
};

/* EU Fruit OBJ palettes @ 0x02018E20 */
const u8 tcg_eu_fruit_pal_tbl[7] = {
    2u, 3u, 5u, 4u, 3u, 4u, 2u
};

/* EU Toy OBJ palettes @ 0x02018E27 */
const u8 tcg_eu_toy_pal_tbl[3] = {
    5u, 7u, 6u
};

/* EU Shop fruit display order @ 0x0200E9F1 */
const u8 tcg_eu_shop_fruit_order[7] = {
    0u, 1u, 2u, 3u, 4u, 5u, 6u
};

/* EU Fruit prices @ 0x0200E9F8 */
const u32 tcg_eu_fruit_prices[7] = {
    30ul, 60ul, 55ul, 50ul, 30ul, 55ul, 70ul
};

/* EU Egg prices @ 0x0200EA14 */
const u32 tcg_eu_egg_prices[12] = {
    0ul, 1000ul, 500ul, 5000ul, 7000ul, 10000ul,
    8000ul, 14000ul, 12000ul, 20000ul, 16000ul, 18000ul
};

/* EU Toy prices @ 0x0200EA44 */
const u32 tcg_eu_toy_prices[3] = {
    1000ul, 2000ul, 8000ul
};

/* EU Fruit stat boosts (7 fruits x 7 bytes @ 0x0200E9C0) */
const s8 tcg_eu_fruit_stat_boosts[49] = {
     1, 2,  3, -2, -2,  3,  1,
     0, 1,  2,  5, -1, -1,  3,
     2, 2,  4, -3,  4, -3,  2,
    -1, 1,  0, -1,  3,  4,  2,
     1, 2, -2,  3,  3, -2,  1,
     2, 2, -3,  4, -3,  4,  2,
    -3, 0,  3,  1,  3,  2, -5
};

/* EU Toy OAM descriptor VAs @ 0x0200EA50 */
static const u32 k_eu_toy_oam_vas[3] = {
    TCG_VA_OAM_SHOP_ITEM_16X16,
    TCG_VA_OAM_TOY_DUCK,
    TCG_VA_OAM_TOY_TV_0
};

static void set_task_fn_va(const TcgShopWorldCtx *ctx, const TcgTask *t, u32 va) {
    if (ctx != 0 && ctx->task_fn_vas != 0 && t != 0 && t->self_idx < TCG_TASK_POOL_SIZE) {
        ctx->task_fn_vas[t->self_idx] = va;
    }
}

static void set_task_oam_va(const TcgShopWorldCtx *ctx, const TcgTask *t, u32 va) {
    if (ctx != 0 && ctx->task_oam_vas != 0 && t != 0 && t->self_idx < TCG_TASK_POOL_SIZE) {
        ctx->task_oam_vas[t->self_idx] = va;
    }
}

static void write_affine_scale(
    const TcgShopWorldCtx *ctx,
    u8 affine_slot,
    u16 scale
) {
    if (ctx != 0 && ctx->affine_scratch3 != 0) {
        ctx->affine_scratch3[0] = scale;
        ctx->affine_scratch3[1] = scale;
        ctx->affine_scratch3[2] = 0u;
    }
    if (ctx != 0 && ctx->oam_shadow != 0) {
        u8 base_entry = (u8)((affine_slot >> 1) * 4u);
        if ((u16)base_entry + 3u < TCG_OAM_COUNT) {
            /* ObjAffineSet with alpha=0 writes pa=sx, pb=0, pc=0, pd=sy */
            ctx->oam_shadow[base_entry + 0u].pad_affine = scale;
            ctx->oam_shadow[base_entry + 1u].pad_affine = 0u;
            ctx->oam_shadow[base_entry + 2u].pad_affine = 0u;
            ctx->oam_shadow[base_entry + 3u].pad_affine = scale;
        }
    }
}

static u16 walk_map_index(s16 x_int, s16 y_int) {
    s32 row = (s32)y_int >> 3;
    s32 col = (s32)x_int >> 3;
    return (u16)(((u32)(row * 0x16 + col)) & 0xFFFFu);
}

/*
 * @va 0x0200629C
 * @status AB_PASS
 * EU ShopPanelToggleTask: sole reader of L button (0x0200), slides shop panel
 * in/out, rolls normal/rare egg inventory, and spawns shop item tasks.
 */
void tcg_v2_shop_panel_toggle_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    u8 flags;
    u32 shop_timer;
    u8 hand_flags;
    u8 i;
    s16 y_pos;
    TcgTask *child;

    flags = core->main.state_flags;
    if ((flags & 0x10u) != 0u) {
        return;
    }

    shop_timer = tcg_rd_u32_le(&core->save_sector[TCG_SAV_OFF_SHOP_TIMER]);
    if (shop_timer != 0ul) {
        shop_timer -= 1ul;
        tcg_wr_u32_le(&core->save_sector[TCG_SAV_OFF_SHOP_TIMER], shop_timer);
    }

    if ((flags & 0x80u) != 0u) {
        goto finish_panel;
    }

    hand_flags = (ctx != 0 && ctx->hand_task != 0) ? ctx->hand_task->flags : 0u;

    if (task->work[1] != 0u) {
        if (task->x_int < 0) {
            task->x_int = (s16)(task->x_int + 4);
        } else if ((core->input.new_pressed & TCG_BTN_L) != 0u ||
                   (flags & 0x24u) != 0u ||
                   hand_flags != 0u) {
            task->work[1] = 0u;
        }
        goto finish_panel;
    }

    if (task->x_int > -0x30) {
        task->x_int = (s16)(task->x_int - 4);
        goto finish_panel;
    }

    if ((core->input.new_pressed & TCG_BTN_L) == 0u ||
        (flags & 0x24u) != 0u ||
        hand_flags != 0u) {
        goto finish_panel;
    }

    /* Open shop panel */
    task->work[1] = 1u;
    task->x_int = (s16)(task->x_int + 4);
    if ((s8)core->save_sector[TCG_SAV_OFF_RARE_CYCLE] == (s8)-1) {
        s32 fc = (s32)core->main.frame_counter;
        s32 q = tcg_v2_sdiv(fc, 5);
        core->save_sector[TCG_SAV_OFF_RARE_CYCLE] = (u8)(fc - q * 5);
    }

    /* Spawn 7 shop fruits */
    y_pos = 0x1A;
    for (i = 0u; i < 7u; ++i) {
        child = tcg_v2_task_create(core, 0, task, 0u);
        if (child != 0) {
            set_task_fn_va(ctx, child, TCG_VA_SHOP_FRUIT_INIT);
            child->y_int = y_pos;
            child->param_a = tcg_eu_shop_fruit_order[i];
            child->param_b = task->self_idx;
        }
        y_pos = (s16)(y_pos + 0x10);
    }

    /* Spawn shop egg if no egg is already in garden */
    if ((s8)core->save_sector[TCG_SAV_OFF_EGG_STATE] == (s8)-1) {
        s8 egg_id;
        if ((s8)core->save_sector[TCG_SAV_OFF_CHAO_STATE] == (s8)-1) {
            egg_id = 0;
        } else {
            egg_id = core->garden.shop_rare_item;
            if (egg_id == (s8)-1) {
                if (core->save_sector[TCG_SAV_OFF_SHOP_RARE] == 0u &&
                    (s16)tcg_v2_rng_next(&core->rng_state) <= 0x1FFF) {
                    u8 perm[5];
                    u8 base_cyc = core->save_sector[TCG_SAV_OFF_RARE_CYCLE];
                    s16 r;
                    u8 pick;
                    for (i = 0u; i < 5u; ++i) {
                        u8 v = (u8)(i + base_cyc);
                        if (v > 4u) {
                            v = (u8)(v - 5u);
                        }
                        perm[i] = v;
                    }
                    r = (s16)tcg_v2_rng_next(&core->rng_state);
                    if (r <= 0x40A3) {
                        pick = 1u;
                    } else if (r <= 0x4147) {
                        pick = 0u;
                    } else if (r <= 0x4B84) {
                        pick = 3u;
                    } else if (r <= 0x65C1) {
                        pick = 4u;
                    } else {
                        pick = 2u;
                    }
                    egg_id = (s8)(perm[pick] + 7u);
                } else {
                    s16 r = (s16)tcg_v2_rng_next(&core->rng_state);
                    if (r <= 0x1999) {
                        egg_id = 0;
                    } else if (r <= 0x3332) {
                        egg_id = 2;
                    } else if (r <= 0x4665) {
                        egg_id = 1;
                    } else if (r <= 0x5998) {
                        egg_id = 3;
                    } else if (r <= 0x6665) {
                        egg_id = 4;
                    } else if (r <= 0x7332) {
                        egg_id = 6;
                    } else {
                        egg_id = 5;
                    }
                }
                core->garden.shop_rare_item = egg_id;
            }
        }
        child = tcg_v2_task_create(core, 0, task, 0u);
        if (child != 0) {
            set_task_fn_va(ctx, child, TCG_VA_SHOP_EGG_INIT);
            child->param_a = (u8)egg_id;
            child->param_b = task->self_idx;
        }
    }

    /* Spawn next unowned shop toy (Trumpet -> Duck -> TV when timer == 0) */
    if (core->save_sector[TCG_SAV_OFF_TOYS + 1u] == 0u) {
        child = tcg_v2_task_create(core, 0, task, 0u);
        if (child != 0) {
            set_task_fn_va(ctx, child, TCG_VA_SHOP_TOY_INIT);
            child->param_a = 0u;
            child->param_b = task->self_idx;
        }
    } else if (core->save_sector[TCG_SAV_OFF_TOYS + 3u] == 0u) {
        child = tcg_v2_task_create(core, 0, task, 0u);
        if (child != 0) {
            set_task_fn_va(ctx, child, TCG_VA_SHOP_TOY_INIT);
            child->param_a = 1u;
            child->param_b = task->self_idx;
        }
    } else if (core->save_sector[TCG_SAV_OFF_TOYS + 5u] == 0u &&
               tcg_rd_u32_le(&core->save_sector[TCG_SAV_OFF_SHOP_TIMER]) == 0ul) {
        child = tcg_v2_task_create(core, 0, task, 0u);
        if (child != 0) {
            set_task_fn_va(ctx, child, TCG_VA_SHOP_TOY_INIT);
            child->param_a = 2u;
            child->param_b = task->self_idx;
        }
    }

    core->save_sector[0xCEu] = 1u;

finish_panel:
    core->garden.shop_boundary_x = (s8)((s8)task->x_int + 0x3B);
    if (task->x_int > -0x30) {
        tcg_v2_ysort_add(core, task->self_idx, 0xA0u);
    }
}

/*
 * @va 0x02006A74
 * @status AB_PASS
 * EU ShopSpawnPriceLabel: spawns price tag task attached to shop item.
 */
void tcg_v2_shop_spawn_price_label(
    TcgCoreState *core,
    TcgTask *parent,
    u8 price_idx,
    const TcgShopWorldCtx *ctx
) {
    TcgTask *lbl;

    lbl = tcg_v2_task_create(core, 0, parent, 0u);
    if (lbl == 0) {
        return;
    }
    set_task_fn_va(ctx, lbl, TCG_VA_SHOP_PRICE_TICK);
    lbl->y_int = (s16)(parent->y_int - 10);
    set_task_oam_va(ctx, lbl, TCG_VA_PRICE_OAM_BASE + (u32)price_idx * 0x28ul);
    lbl->base_tile = 0x0141u;
    lbl->attr2_hi = 0x1Cu;
    lbl->param_b = parent->param_b;
}

/*
 * @va 0x02006AB8
 * @status AB_PASS
 * EU ShopPriceLabelTask: follows shop panel x_int and destroys when closed.
 */
void tcg_v2_shop_price_label_task(
    TcgCoreState *core,
    TcgTask *task
) {
    TcgTask *panel;

    if ((core->main.state_flags & 0x10u) != 0u) {
        return;
    }
    panel = &core->tasks[task->param_b];
    if (panel->x_int < -0x2F) {
        tcg_v2_task_destroy(core, task);
    } else {
        task->x_int = panel->x_int;
        tcg_v2_ysort_add(core, task->self_idx, 0xA1u);
    }
}

/*
 * @va 0x0200657C
 * @status AB_PASS
 * EU ShopFruitInitTask: configures fruit sprite, spawns price label, switches
 * to ShopFruitTickTask.
 */
void tcg_v2_shop_fruit_init_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    u8 fruit_id = task->param_a;

    set_task_oam_va(ctx, task, TCG_VA_OAM_SHOP_ITEM_16X16);
    task->base_tile = (u16)((u16)fruit_id * 4u + 0x00BCu);
    task->attr2_hi = (u8)((tcg_eu_fruit_pal_tbl[fruit_id] << 4) | 0x0Cu);
    tcg_v2_shop_spawn_price_label(core, task, fruit_id, ctx);
    set_task_fn_va(ctx, task, TCG_VA_SHOP_FRUIT_TICK);
}

/*
 * @va 0x020065BC
 * @status AB_PASS
 * EU ShopFruitTickTask: slides with shop panel, handles hover blink and A buy.
 */
void tcg_v2_shop_fruit_tick_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    TcgTask *panel;
    s16 px;

    if ((core->main.state_flags & 0x10u) != 0u) {
        return;
    }
    panel = &core->tasks[task->param_b];
    px = panel->x_int;
    if (px < -0x2F) {
        tcg_v2_task_destroy(core, task);
        return;
    }

    if (px >= 0 &&
        ctx != 0 && ctx->hand_task != 0 &&
        ctx->hand_task->x_int < 0x34 &&
        ctx->hand_task->flags == 0u &&
        core->garden.cursor_lock == 0u &&
        (core->main.state_flags & 0x80u) == 0u) {
        s16 hy = (s16)(ctx->hand_task->y_int + 8);
        if (hy <= task->y_int && (s16)(task->y_int - 0x10) < hy) {
            u8 fid = task->param_a;
#ifdef TCG_NGPC_GAMEPLAY_EXT
            if (core->rings < tcg_eu_fruit_prices[fid] || core->garden.fruit_count > 3u) {
#else
            if (core->rings < tcg_eu_fruit_prices[fid] || core->garden.fruit_count > 7u) {
#endif
                if ((core->input.new_pressed & TCG_BTN_A) != 0u &&
                    (core->input.held & 0x00F0u) == 0u) {
                    m4aSongNumStart(TCG_SE_28);
                }
            } else {
                if ((core->input.new_pressed & TCG_BTN_A) != 0u &&
                    (core->input.held & 0x00F0u) == 0u) {
                    u8 slot = 0u;
                    m4aSongNumStart(TCG_SE_25);
                    while (slot < 8u &&
                           (s8)core->save_sector[TCG_SAV_OFF_FRUITS + slot] != (s8)-1) {
                        slot++;
                    }
                    core->save_sector[TCG_SAV_OFF_FRUITS + slot] = fid;
                    task->work0 = slot;
                    core->garden.fruit_count = (u8)(core->garden.fruit_count + 1u);
                    core->rings -= tcg_eu_fruit_prices[fid];
                    ctx->hand_task->flags = 1u;
                    core->garden.action_active = 1u;
                    tcg_v2_garden_fruit_hold_init(core, task, ctx);
                    return;
                }
                if ((core->main.frame_counter & 0x18ul) == 0ul) {
                    return;
                }
            }
        }
    }

    task->x_int = (s16)(px + 8);
    tcg_v2_ysort_add(core, task->self_idx, 0xA1u);
}

/*
 * @va 0x02006744
 * @status AB_PASS
 * EU ShopEggInitTask: sets egg sprite, spawns price label, requests egg pal.
 */
void tcg_v2_shop_egg_init_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    u8 egg_id = task->param_a;

    task->y_int = 0x8A;
    set_task_oam_va(ctx, task, TCG_VA_OAM_SHOP_ITEM_16X16);
    task->base_tile = (egg_id != 0u) ? 0x00DCu : 0x00D8u;
    task->attr2_hi = 0xECu;
    tcg_v2_shop_spawn_price_label(core, task, (u8)(egg_id + 7u), ctx);
    core->pal_req.egg_idx = egg_id;
    core->pal_req.egg_dirty = 1u;
    set_task_fn_va(ctx, task, TCG_VA_SHOP_EGG_TICK);
}

/*
 * @va 0x0200678C
 * @status AB_PASS
 * EU ShopEggTickTask: slides with shop panel, handles hover blink and A buy.
 */
void tcg_v2_shop_egg_tick_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    TcgTask *panel;
    s16 px;

    if ((core->main.state_flags & 0x10u) != 0u) {
        return;
    }
    panel = &core->tasks[task->param_b];
    px = panel->x_int;
    if (px < -0x2F) {
        tcg_v2_task_destroy(core, task);
        return;
    }

    if (px >= 0 &&
        ctx != 0 && ctx->hand_task != 0 &&
        ctx->hand_task->x_int < 0x34 &&
        ctx->hand_task->flags == 0u &&
        core->garden.cursor_lock == 0u &&
        (core->main.state_flags & 0x80u) == 0u) {
        s16 hy = (s16)(ctx->hand_task->y_int + 8);
        if (hy <= task->y_int && (s16)(task->y_int - 0x10) < hy) {
            u8 eid = task->param_a;
            if (core->rings < tcg_eu_egg_prices[eid]) {
                if ((core->input.new_pressed & TCG_BTN_A) != 0u &&
                    (core->input.held & 0x00F0u) == 0u) {
                    m4aSongNumStart(TCG_SE_28);
                }
            } else {
                if ((core->input.new_pressed & TCG_BTN_A) != 0u &&
                    (core->input.held & 0x00F0u) == 0u) {
                    m4aSongNumStart(TCG_SE_25);
                    core->save_sector[TCG_SAV_OFF_EGG_STATE] = eid;
                    core->rings -= tcg_eu_egg_prices[eid];
                    ctx->hand_task->flags = 1u;
                    core->garden.action_active = 1u;
                    tcg_v2_garden_egg_hold_init(core, task, ctx);
                    return;
                }
                if ((core->main.frame_counter & 0x18ul) == 0ul) {
                    return;
                }
            }
        }
    }

    task->x_int = (s16)(px + 8);
    tcg_v2_ysort_add(core, task->self_idx, 0xA1u);
}

/* EU internal helper 0x020068D8: ShopToyInitTask */
void tcg_v2_shop_toy_init_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    u8 tid = task->param_a;

    task->y_int = 0x9A;
    set_task_oam_va(ctx, task, TCG_VA_OAM_SHOP_ITEM_16X16);
    task->base_tile = (u16)((u16)tid * 4u + 0x00E0u);
    task->attr2_hi = (u8)((tcg_eu_toy_pal_tbl[tid] << 4) | 0x0Cu);
    tcg_v2_shop_spawn_price_label(core, task, (u8)(tid + 0x13u), ctx);
    set_task_fn_va(ctx, task, TCG_VA_SHOP_TOY_TICK);
}

/*
 * @va 0x02006920
 * @status AB_PASS
 * EU ShopToyTickTask: slides with shop panel, handles hover blink and A buy.
 */
void tcg_v2_shop_toy_tick_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    TcgTask *panel;
    s16 px;

    if ((core->main.state_flags & 0x10u) != 0u) {
        return;
    }
    panel = &core->tasks[task->param_b];
    px = panel->x_int;
    if (px < -0x2F) {
        tcg_v2_task_destroy(core, task);
        return;
    }

    if (px >= 0 &&
        ctx != 0 && ctx->hand_task != 0 &&
        ctx->hand_task->x_int < 0x34 &&
        ctx->hand_task->flags == 0u &&
        core->garden.cursor_lock == 0u &&
        (core->main.state_flags & 0x80u) == 0u) {
        s16 hy = (s16)(ctx->hand_task->y_int + 8);
        if (hy <= task->y_int && (s16)(task->y_int - 0x10) < hy) {
            u8 tid = task->param_a;
            if (core->rings < tcg_eu_toy_prices[tid]) {
                if ((core->input.new_pressed & TCG_BTN_A) != 0u &&
                    (core->input.held & 0x00F0u) == 0u) {
                    m4aSongNumStart(TCG_SE_28);
                }
            } else {
                if ((core->input.new_pressed & TCG_BTN_A) != 0u &&
                    (core->input.held & 0x00F0u) == 0u) {
                    m4aSongNumStart(TCG_SE_25);
                    if (tid == 1u) {
                        tcg_wr_u32_le(&core->save_sector[TCG_SAV_OFF_SHOP_TIMER], 0x00034BC0ul);
                    }
                    core->rings -= tcg_eu_toy_prices[tid];
                    ctx->hand_task->flags = 1u;
                    core->garden.action_active = 1u;
                    tcg_v2_garden_toy_hold_init(core, task, ctx);
                    return;
                }
                if ((core->main.frame_counter & 0x18ul) == 0ul) {
                    return;
                }
            }
        }
    }

    task->x_int = (s16)(px + 8);
    tcg_v2_ysort_add(core, task->self_idx, 0xA1u);
}

/*
 * @va 0x02006B04
 * @status AB_PASS
 * EU GardenFruitHoldInit: configures held fruit OAM and invokes hold tick.
 */
void tcg_v2_garden_fruit_hold_init(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    u8 fid = task->param_a;

    set_task_oam_va(ctx, task, TCG_VA_OAM_SHOP_ITEM_16X16);
    task->base_tile = (u16)((u16)fid * 4u + 0x00BCu);
    task->attr2_hi = (u8)((tcg_eu_fruit_pal_tbl[fid] << 4) | 0x04u);
    set_task_fn_va(ctx, task, TCG_VA_FRUIT_HOLD_TICK);
    tcg_v2_garden_fruit_hold_task(core, task, ctx);
}

/*
 * @va 0x02006B3C
 * @status AB_PASS
 * EU GardenFruitHoldTask: moves fruit with hand cursor; on A press either
 * feeds Chao, bounces away if Chao is full, or drops onto walkable ground.
 */
void tcg_v2_garden_fruit_hold_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    TcgTask *hand;
    TcgTask *chao;
    u8 slot;

    if (core->garden.cursor_lock != 0u) {
        return;
    }
    if ((core->main.state_flags & 0x80u) != 0u) {
        tcg_v2_sprite_draw_list_add(core, task->self_idx, 1u);
        return;
    }

    hand = (ctx != 0) ? ctx->hand_task : 0;
    chao = (ctx != 0) ? ctx->chao_task : 0;
    slot = task->work0;

    if (hand != 0) {
        task->x_int = hand->x_int;
        core->save_sector[0x21u + (u16)slot * 2u] = (u8)hand->x_int;
        task->y_int = (s16)(hand->y_int + 0x13);
        core->save_sector[0x22u + (u16)slot * 2u] = (u8)task->y_int;
    }

    if (hand == 0 ||
        (core->input.new_pressed & TCG_BTN_A) == 0u ||
        (s32)hand->x_int <= (s32)core->garden.shop_boundary_x ||
        (core->input.held & 0x00F0u) != 0u) {
        tcg_v2_sprite_draw_list_add(core, task->self_idx, 1u);
        return;
    }

    /* Check feeding Chao */
    if (core->save_sector[TCG_SAV_OFF_CHAO_STATE] == 0u &&
        core->garden.chao_present == 0 &&
        chao != 0 && (chao->work[1] & 1u) != 0u) {
        if ((s32)task->x_int > (s32)chao->x_int - 0x0B &&
            (s32)task->x_int < (s32)chao->x_int + 0x0B &&
            (s32)task->y_int > (s32)chao->y_int - 0x12 &&
            (s32)task->y_int < (s32)chao->y_int + 10) {
            s32 belly_gain = (s32)tcg_eu_fruit_stat_boosts[(u16)task->param_a * 7u + 1u] * 10;
            s32 belly_room = 200 - (s32)core->save_sector[TCG_SAV_OFF_CHAO_BELLY];
            m4aSongNumStart(TCG_SE_22);
            hand->flags = 0u;
            hand->base_tile = 0x00B4u;

            if (belly_gain <= belly_room) {
                chao->attr1_hi = 0x0Du;
                chao->flags = 0x10u;
                chao->param_b = task->param_a;
                if (chao->x_int < task->x_int) {
                    chao->flags = (u8)(chao->flags | 0x80u);
                }
                core->save_sector[0x76u] = 0u;
                core->save_sector[TCG_SAV_OFF_FRUITS + slot] = 0xFFu;
                core->garden.fruit_count = (u8)(core->garden.fruit_count - 1u);
                tcg_v2_task_destroy(core, task);
                return;
            }

            /* Chao is full: reject fruit and place beside Chao */
            chao->flags = 8u;
            chao->attr1_hi = 0x0Bu;
            chao->base_tile = 0x0010u;
            {
                u8 drop_x;
                if (chao->y_int < 0x68) {
                    drop_x = (u8)((chao->x_int < 0x58) ? (chao->x_int + 0x10) : (chao->x_int - 0x10));
                } else {
                    drop_x = (u8)((chao->x_int > 0x8B) ? (chao->x_int - 0x10) : (chao->x_int + 0x10));
                }
                core->save_sector[0x21u + (u16)slot * 2u] = drop_x;
                core->save_sector[0x22u + (u16)slot * 2u] = (u8)(chao->y_int - 2);
            }
            tcg_v2_garden_fruit_ground_init(core, task, ctx);
            return;
        }
    }

    if (task->y_int > 0x9F) {
        task->y_int = 0x9F;
        core->save_sector[0x22u + (u16)slot * 2u] = 0x9Fu;
    }

    if (tcg_eu_walk_map[walk_map_index(task->x_int, task->y_int)] != 0u) {
        m4aSongNumStart(TCG_SE_28);
        tcg_v2_sprite_draw_list_add(core, task->self_idx, 1u);
        return;
    }

    m4aSongNumStart(TCG_SE_22);
    hand->flags = 0u;
    hand->base_tile = 0x00B4u;
    tcg_v2_garden_fruit_ground_init(core, task, ctx);
}

/*
 * @va 0x02006DAC
 * @status AB_PASS
 * EU GardenEggHoldInit: configures held egg OAM and invokes hold tick.
 */
void tcg_v2_garden_egg_hold_init(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    set_task_oam_va(ctx, task, TCG_VA_OAM_SHOP_ITEM_16X16);
    task->base_tile = (task->param_a != 0u) ? 0x00DCu : 0x00D8u;
    task->attr2_hi = 0xE4u;
    set_task_fn_va(ctx, task, TCG_VA_EGG_HOLD_TICK);
    tcg_v2_garden_egg_hold_task(core, task, ctx);
}

/*
 * @va 0x02006DDC
 * @status AB_PASS
 * EU GardenEggHoldTask: moves egg with hand cursor; places on walkable ground.
 */
void tcg_v2_garden_egg_hold_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    TcgTask *hand;

    if (core->garden.cursor_lock != 0u) {
        return;
    }
    if ((core->main.state_flags & 0x80u) == 0u) {
        hand = (ctx != 0) ? ctx->hand_task : 0;
        if (hand != 0) {
            s16 ey = (s16)(hand->y_int + 0x13);
            task->x_int = hand->x_int;
            core->save_sector[TCG_SAV_OFF_EGG_X] = (u8)hand->x_int;
            task->y_int = ey;
            core->save_sector[TCG_SAV_OFF_EGG_Y] = (u8)ey;

            if ((core->input.new_pressed & TCG_BTN_A) != 0u &&
                (s32)hand->x_int > (s32)core->garden.shop_boundary_x &&
                (core->input.held & 0x00F0u) == 0u) {
                if (ey > 0x9F) {
                    task->y_int = 0x9F;
                    core->save_sector[TCG_SAV_OFF_EGG_Y] = 0x9Fu;
                }
                if (tcg_eu_walk_map[walk_map_index(task->x_int, task->y_int)] == 0u) {
                    m4aSongNumStart(TCG_SE_22);
                    hand->flags = 0u;
                    hand->base_tile = 0x00B4u;
                    if (ctx != 0 && ctx->on_egg_place != 0) {
                        ctx->on_egg_place(ctx->cb_ctx, core, task);
                    }
                    return;
                }
                m4aSongNumStart(TCG_SE_28);
            }
        }
    }
    tcg_v2_sprite_draw_list_add(core, task->self_idx, 1u);
}

/*
 * @va 0x02006EAC
 * @status AB_PASS
 * EU GardenToyHoldInit: configures held toy OAM and invokes hold tick.
 */
void tcg_v2_garden_toy_hold_init(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    u8 tid = task->param_a;

    set_task_oam_va(ctx, task, TCG_VA_OAM_SHOP_ITEM_16X16);
    task->base_tile = (u16)((u16)tid * 4u + 0x00E0u);
    task->attr2_hi = (u8)((tcg_eu_toy_pal_tbl[tid] << 4) | 0x04u);
    set_task_fn_va(ctx, task, TCG_VA_TOY_HOLD_TICK);
    tcg_v2_garden_toy_hold_task(core, task, ctx);
}

/*
 * @va 0x02006EE4
 * @status AB_PASS
 * EU GardenToyHoldTask: moves toy with hand cursor; gives Trumpet to Chao or
 * places Trumpet/TV on land or Duck in pond.
 */
void tcg_v2_garden_toy_hold_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    TcgTask *hand;
    TcgTask *chao;
    u8 tid;
    u8 blocked;

    tid = task->param_a;
    if (tid == 1u) {
        core->save_sector[0xCFu] = 0u;
    }
    if (core->garden.cursor_lock != 0u) {
        return;
    }
    if ((core->main.state_flags & 0x80u) != 0u) {
        tcg_v2_sprite_draw_list_add(core, task->self_idx, 1u);
        return;
    }

    hand = (ctx != 0) ? ctx->hand_task : 0;
    chao = (ctx != 0) ? ctx->chao_task : 0;

    if (hand != 0) {
        task->x_int = hand->x_int;
        core->save_sector[0x31u + (u16)tid * 2u] = (u8)hand->x_int;
        task->y_int = (s16)(hand->y_int + 0x13);
        core->save_sector[0x32u + (u16)tid * 2u] = (u8)task->y_int;
    }

    if (hand == 0 ||
        (core->input.new_pressed & TCG_BTN_A) == 0u ||
        (s32)hand->x_int <= (s32)core->garden.shop_boundary_x ||
        (core->input.held & 0x00F0u) != 0u) {
        tcg_v2_sprite_draw_list_add(core, task->self_idx, 1u);
        return;
    }

    /* Giving Trumpet (tid == 0) directly to Chao */
    if (tid == 0u &&
        core->save_sector[TCG_SAV_OFF_CHAO_STATE] == 0u &&
        core->garden.chao_present == 0 &&
        chao != 0 && (chao->work[1] & 1u) != 0u) {
        if ((s32)task->x_int > (s32)chao->x_int - 0x0B &&
            (s32)task->x_int < (s32)chao->x_int + 0x0B &&
            (s32)task->y_int > (s32)chao->y_int - 0x12 &&
            (s32)task->y_int < (s32)chao->y_int + 10) {
            u8 drop_x;
            u8 chao_dir;

            m4aSongNumStart(TCG_SE_22);
            hand->flags = 0u;
            hand->base_tile = 0x00B4u;

            if (chao->y_int < 0x68) {
                if (chao->x_int > 0x57) {
                    drop_x = (u8)(chao->x_int - 0x10);
                    chao_dir = 0u;
                } else {
                    drop_x = (u8)(chao->x_int + 0x10);
                    chao_dir = 0x80u;
                }
            } else {
                if (chao->x_int < 0x8C) {
                    drop_x = (u8)(chao->x_int + 0x10);
                    chao_dir = 0x80u;
                } else {
                    drop_x = (u8)(chao->x_int - 0x10);
                    chao_dir = 0u;
                }
            }
            core->save_sector[0x31u + (u16)tid * 2u] = drop_x;
            core->save_sector[0x32u + (u16)tid * 2u] = (u8)(chao->y_int - 2);

            if (core->save_sector[TCG_SAV_OFF_CHAO_MOOD] > 0x31u) {
                chao->attr1_hi = 0x14u;
                chao->param_b = task->self_idx;
                chao->flags = chao_dir;
                task->work[0] = (u8)(chao->work[0] - 1u);
                task->attr2_hi = (u8)((tcg_eu_toy_pal_tbl[tid] << 4) | 0x0Cu);
                task->affine_slot = 0xFFu;
                set_task_fn_va(ctx, task, TCG_VA_TOY_STATIC_DRAW);
                tcg_v2_garden_toy_static_draw_task(core, task);
                return;
            }
            tcg_v2_garden_toy_ground_init(core, task, ctx);
            return;
        }
    }

    if (task->y_int > 0x9F) {
        task->y_int = 0x9F;
        core->save_sector[0x32u + (u16)tid * 2u] = 0x9Fu;
    }

    blocked = tcg_eu_walk_map[walk_map_index(task->x_int, task->y_int)];
    if (tid == 1u) {
        blocked = (blocked == 0u) ? 1u : 0u;
    }
    if (blocked != 0u) {
        m4aSongNumStart(TCG_SE_28);
        tcg_v2_sprite_draw_list_add(core, task->self_idx, 1u);
        return;
    }

    m4aSongNumStart(TCG_SE_22);
    hand->flags = 0u;
    hand->base_tile = 0x00B4u;
    tcg_v2_garden_toy_ground_init(core, task, ctx);
}

/*
 * @va 0x02007128
 * @status AB_PASS
 * EU GardenFruitGroundInit: places fruit on ground, snaps up out of water,
 * and invokes ground tick.
 */
void tcg_v2_garden_fruit_ground_init(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    u8 slot = task->work0;
    u8 fid = task->param_a;
    u8 y_byte;
    u16 map_idx;

    task->x_int = (s16)core->save_sector[0x21u + (u16)slot * 2u];
    y_byte = core->save_sector[0x22u + (u16)slot * 2u];
    if (y_byte > 0x9Fu) {
        y_byte = 0x9Fu;
        core->save_sector[0x22u + (u16)slot * 2u] = 0x9Fu;
    }
    task->work[0] = y_byte;
    task->y_int = (s16)y_byte;
    set_task_oam_va(ctx, task, TCG_VA_OAM_SHOP_ITEM_16X16);
    task->base_tile = (u16)((u16)fid * 4u + 0x00BCu);
    task->attr2_hi = (u8)((tcg_eu_fruit_pal_tbl[fid] << 4) | 0x0Cu);
    task->affine_slot = 2u;

    map_idx = (u16)((((u32)(y_byte >> 3) * 0x16u) + (u32)((s32)task->x_int >> 3)) & 0xFFFFu);
    while (tcg_eu_walk_map[map_idx] != 0u) {
        map_idx = (u16)((map_idx - 0x16u) & 0xFFFFu);
        task->y_int = (s16)(task->y_int - 8);
    }
    task->work[0] = (u8)task->y_int;
    core->save_sector[0x22u + (u16)slot * 2u] = (u8)task->y_int;

    set_task_fn_va(ctx, task, TCG_VA_FRUIT_GROUND_TICK);
    tcg_v2_garden_fruit_ground_task(core, task, ctx);
}

/*
 * @va 0x020071E8
 * @status AB_PASS
 * EU GardenFruitGroundTask: tracks fruit task index and Y-sorts, or launches
 * arc toss if fruit slot was cleared.
 */
void tcg_v2_garden_fruit_ground_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    u8 slot;

    if ((core->main.state_flags & 0x10u) != 0u) {
        return;
    }
    slot = task->work0;
    if ((s8)core->save_sector[TCG_SAV_OFF_FRUITS + slot] == (s8)-1) {
        core->garden.fruit_count = (u8)(core->garden.fruit_count - 1u);
        tcg_v2_garden_item_arc_toss_init(core, task, ctx);
    } else {
        if (ctx != 0 && ctx->fruit_task_slots != 0) {
            ctx->fruit_task_slots[slot] = task->self_idx;
        }
        tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
    }
}

/*
 * @va 0x0200723C
 * @status AB_PASS
 * EU GardenToyGroundInit: places toy on ground/water and invokes toy tick.
 */
void tcg_v2_garden_toy_ground_init(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    u8 tid = task->param_a;
    u8 y_byte;
    u16 map_idx;

    task->x_int = (s16)core->save_sector[0x31u + (u16)tid * 2u];
    y_byte = core->save_sector[0x32u + (u16)tid * 2u];
    if (y_byte > 0x9Fu) {
        y_byte = 0x9Fu;
        core->save_sector[0x32u + (u16)tid * 2u] = 0x9Fu;
    }
    task->work[0] = y_byte;
    task->y_int = (s16)y_byte;
    set_task_oam_va(ctx, task, k_eu_toy_oam_vas[tid]);
    task->base_tile = 0x00E0u;
    task->attr2_hi = (u8)((tcg_eu_toy_pal_tbl[tid] << 4) | 0x0Cu);
    task->affine_slot = (u8)(tid + 5u);

    map_idx = (u16)((((u32)(y_byte >> 3) * 0x16u) + (u32)((s32)task->x_int >> 3)) & 0xFFFFu);
    if (tid == 1u) {
        if (tcg_eu_walk_map[map_idx] == 0u) {
            core->save_sector[0x33u] = 0x40u;
            task->x_int = 0x40;
            core->save_sector[0x34u] = 0x9Fu;
            task->work[0] = 0x9Fu;
            task->y_int = 0x9F;
        }
        tcg_wr_u16_le(&task->work[5], (u16)task->x_int);
    } else {
        while (tcg_eu_walk_map[map_idx] != 0u) {
            map_idx = (u16)((map_idx - 0x16u) & 0xFFFFu);
            task->y_int = (s16)(task->y_int - 8);
        }
        task->work[0] = (u8)task->y_int;
        core->save_sector[0x32u + (u16)tid * 2u] = (u8)task->y_int;
    }

    set_task_fn_va(ctx, task, TCG_VA_TOY_GROUND_TICK);
    tcg_v2_garden_toy_ground_task(core, task, ctx);
}

static s16 div_by_129(s16 v) {
    if (v >= 129) {
        return 1;
    }
    if (v <= -129) {
        return -1;
    }
    return 0;
}

/*
 * @va 0x02007344
 * @status AB_PASS
 * EU GardenToyGroundTask: animates Duck bobbing in pond and TV screen blink.
 */
void tcg_v2_garden_toy_ground_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    if ((core->main.state_flags & 0x10u) != 0u) {
        return;
    }
    if ((core->main.state_flags & 0x80u) == 0u) {
        if (task->param_a == 1u) {
            s16 base_x = (s16)tcg_rd_u16_le(&task->work[5]);
            u32 fc = core->main.frame_counter;
            s16 dx;
            s16 dy;

            if (base_x != 0x40 && ((fc + 0x39ul) & 0x7Ful) == 0ul) {
                base_x = (s16)(base_x + ((base_x < 0x41) ? 1 : -1));
                tcg_wr_u16_le(&task->work[5], (u16)base_x);
                core->save_sector[0x33u] = (u8)base_x;
            }
            if (task->work[0] != 0x9Fu && ((fc + 0x9Bul) & 0x3Ful) == 0ul) {
                task->work[0] = (u8)(task->work[0] + ((task->work[0] < 0xA0u) ? 1u : (u8)-1));
                core->save_sector[0x34u] = task->work[0];
            }
            dx = div_by_129(tcg_v2_cos256((u8)fc));
            task->x_int = (s16)(base_x + dx);
            dy = div_by_129(tcg_v2_sin256((u8)((fc & 0x7Ful) << 1)));
            task->y_int = (s16)((u16)task->work[0] + (u16)dy);
            core->save_sector[0xCFu] = 1u;
        } else if (task->param_a == 2u) {
            if (ctx != 0 && ctx->tv_task_idx_out != 0) {
                *ctx->tv_task_idx_out = task->self_idx;
            }
            set_task_oam_va(
                ctx,
                task,
                ((core->main.frame_counter & 8ul) == 0ul)
                    ? TCG_VA_OAM_TOY_TV_1
                    : TCG_VA_OAM_TOY_TV_0
            );
        }
    }
    tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
}

/*
 * @va 0x02007438
 * @status PORT_LIFT
 * EU GardenItemArcTossInit: initializes parabolic toss arc and plays SE 0x20.
 */
void tcg_v2_garden_item_arc_toss_init(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    s16 vx;
    s16 start_y;

    task->affine_slot = 0xFFu;
    task->work[0] = 0x9Fu;
    vx = (s16)tcg_v2_sdiv(((s32)task->x_int - 0x58) * 0x100, 0x40);
    tcg_wr_u16_le(&task->work[5], (u16)vx);

    start_y = task->y_int;
    if (start_y < 0x68) {
        task->y_frac = (u16)start_y;
        tcg_wr_u16_le(&task->work[3], (u16)(0x68 - start_y));
        task->param_a = 0u;
        set_task_fn_va(ctx, task, TCG_VA_ITEM_ARC_UPPER);
        tcg_v2_garden_item_arc_toss_upper(core, task);
    } else {
        tcg_wr_u16_le(&task->work[3], (u16)(start_y - 0x2E));
        task->param_a = 0x40u;
        set_task_fn_va(ctx, task, TCG_VA_ITEM_ARC_LOWER);
        tcg_v2_garden_item_arc_toss_lower(core, task);
    }
    m4aSongNumStart(TCG_SE_32);
}

/*
 * @va 0x020074A0
 * @status PORT_LIFT
 * EU GardenItemArcTossUpper: sinusoidal arc for objects tossed from y < 0x68.
 */
void tcg_v2_garden_item_arc_toss_upper(
    TcgCoreState *core,
    TcgTask *task
) {
    u8 phase = (u8)(task->param_a + 2u);
    task->param_a = phase;

    if (phase <= 0x80u) {
        u32 x_fixed = ((u32)(u16)task->x_int << 16) | (u32)task->x_frac;
        s16 vx = (s16)tcg_rd_u16_le(&task->work[5]);
        s16 amp = (s16)tcg_rd_u16_le(&task->work[3]);
        s16 sy;

        x_fixed = (u32)((s32)x_fixed + (s32)vx * -0x100);
        task->x_frac = (u16)(x_fixed & 0xFFFFul);
        task->x_int = (s16)(x_fixed >> 16);

        sy = (s16)tcg_v2_sdiv((s32)amp * (s32)tcg_v2_sin256(phase), 0x100);
        task->y_int = (s16)((s16)task->y_frac + sy);

        if (phase == 0x40u) {
            task->y_frac = 0x002Eu;
            tcg_wr_u16_le(&task->work[3], 0x003Au);
        }
        tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
        core->garden.action_active = 1u;
    } else {
        tcg_v2_task_destroy(core, task);
    }
}

/*
 * @va 0x0200750C
 * @status PORT_LIFT
 * EU GardenItemArcTossLower: sinusoidal arc for objects tossed from y >= 0x68.
 */
void tcg_v2_garden_item_arc_toss_lower(
    TcgCoreState *core,
    TcgTask *task
) {
    u8 phase = (u8)(task->param_a + 1u);
    task->param_a = phase;

    if (phase <= 0x80u) {
        u32 x_fixed = ((u32)(u16)task->x_int << 16) | (u32)task->x_frac;
        s16 vx = (s16)tcg_rd_u16_le(&task->work[5]);
        s16 amp = (s16)tcg_rd_u16_le(&task->work[3]);
        s16 sy;

        x_fixed = (u32)((s32)x_fixed + (s32)vx * -0x100);
        task->x_frac = (u16)(x_fixed & 0xFFFFul);
        task->x_int = (s16)(x_fixed >> 16);

        sy = (s16)tcg_v2_sdiv((s32)amp * (s32)tcg_v2_sin256(phase), 0x100);
        task->y_int = (s16)(sy + 0x2E);

        tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
        core->garden.action_active = 1u;
    } else {
        tcg_v2_task_destroy(core, task);
    }
}

/*
 * @va 0x02007568
 * @status AB_PASS
 * EU ChaoEatFruitInit: spawns affine-scaled fruit next to Chao and sets
 * initial 1.0x (0x0100) scale matrix.
 */
void tcg_v2_chao_eat_fruit_init(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    TcgTask *chao = &core->tasks[task->param_b];
    u8 fid = task->param_a;
    u8 y_byte;

    if ((chao->flags & 0x80u) == 0u) {
        task->x_int = (s16)(chao->x_int - 0x0C);
    } else {
        task->x_int = (s16)(chao->x_int + 0x0C);
    }
    y_byte = (u8)((u8)chao->y_int - 1u);
    task->work[0] = y_byte;
    task->y_int = (s16)y_byte;
    set_task_oam_va(ctx, task, TCG_VA_OAM_SHOP_ITEM_16X16);
    task->base_tile = (u16)((u16)fid * 4u + 0x00BCu);
    task->attr0_hi = 1u;
    task->attr1_hi = (u8)tcg_v2_affine_alloc(core);
    task->attr2_hi = (u8)((tcg_eu_fruit_pal_tbl[fid] << 4) | 0x0Cu);
    task->param_a = 0x20u;

    write_affine_scale(ctx, task->attr1_hi, 0x0100u);
    set_task_fn_va(ctx, task, TCG_VA_EAT_FRUIT_TICK);
    tcg_v2_chao_eat_fruit_task(core, task, ctx);
}

/*
 * @va 0x0200760C
 * @status AB_PASS
 * EU ChaoEatFruitTask: shrinks fruit across 4 bites via affine matrix scale,
 * then frees affine slot and destroys task.
 */
void tcg_v2_chao_eat_fruit_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
) {
    if ((core->main.state_flags & 0x10u) != 0u) {
        return;
    }
    if ((core->main.state_flags & 0x80u) == 0u) {
        task->param_a = (u8)(task->param_a - 1u);
        if (task->param_a == 0u) {
            TcgTask *chao;
            u16 inv_scale;

            task->param_a = 0x40u;
            task->work0 = (u8)(task->work0 + 1u);
            if (task->work0 > 3u) {
                tcg_v2_affine_free(core, task->attr1_hi);
                tcg_v2_task_destroy(core, task);
                return;
            }
            chao = &core->tasks[task->param_b];
            if ((chao->flags & 0x80u) == 0u) {
                task->x_int = (s16)(task->x_int + 1);
            } else {
                task->x_int = (s16)(task->x_int - 1);
            }
            task->y_int = (s16)(task->y_int + 1);
            inv_scale = (u16)tcg_v2_sdiv(0x0400, (s32)(4u - task->work0));
            write_affine_scale(ctx, task->attr1_hi, inv_scale);
        }
    }
    tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
}

/*
 * @va 0x020076C4
 * @status AB_PASS
 * EU GardenToyStaticDrawTask: draws static toy while Chao plays with it.
 */
void tcg_v2_garden_toy_static_draw_task(
    TcgCoreState *core,
    TcgTask *task
) {
    if ((core->main.state_flags & 0x10u) == 0u) {
        tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
    }
}
