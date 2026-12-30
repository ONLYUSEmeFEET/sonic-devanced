/*
 * tcg_toys.c - Lifted EU garden orbit star task, static garden prop tasks,
 * and shop price OAM builder (0x02002FB8, 0x020060F4, 0x02006114).
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#include "tcg_toys.h"
#include "tcg_task.h"
#include "tcg_gfx_core.h"

/* Canonical EU fruit prices (0x0200E9F8, 7 entries) */
static const u32 k_eu_fruit_prices[TCG_SHOP_FRUIT_COUNT] = {
    30ul, 60ul, 55ul, 50ul, 30ul, 55ul, 70ul
};

/* Canonical EU egg prices (0x0200EA14, 12 entries) */
static const u32 k_eu_egg_prices[TCG_SHOP_EGG_COUNT] = {
    0ul, 1000ul, 500ul, 5000ul, 7000ul, 10000ul,
    8000ul, 14000ul, 12000ul, 20000ul, 16000ul, 18000ul
};

/* Canonical EU toy prices (0x0200EA44, 3 entries: trumpet, duck, TV) */
static const u32 k_eu_toy_prices[TCG_SHOP_TOY_COUNT] = {
    1000ul, 2000ul, 8000ul
};

/* Canonical EU 5-digit shop price OAM template (0x02018D40, 40 bytes) */
static const u8 k_eu_shop_price_tpl[TCG_SHOP_PRICE_OAM_SZ] = {
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x26u, 0x01u, 0x01u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x20u, 0x01u, 0x01u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x1Au, 0x01u, 0x01u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x14u, 0x01u, 0x01u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x0Eu, 0x01u, 0x00u
};

u32 tcg_v2_shop_item_price(u8 item_idx) {
    if (item_idx < TCG_SHOP_FRUIT_COUNT) {
        return k_eu_fruit_prices[item_idx];
    }
    if (item_idx < (u8)(TCG_SHOP_FRUIT_COUNT + TCG_SHOP_EGG_COUNT)) {
        return k_eu_egg_prices[item_idx - TCG_SHOP_FRUIT_COUNT];
    }
    if (item_idx < TCG_SHOP_ITEM_COUNT) {
        return k_eu_toy_prices[item_idx - (TCG_SHOP_FRUIT_COUNT + TCG_SHOP_EGG_COUNT)];
    }
    return 0ul;
}

/*
 * @va 0x02002FB8
 * @status PORT_LIFT
 * EU GardenOrbitStarTask: orbits around parent task (param_b) while
 * gMain.state_flags bit 0x20 is set, alternating palette and Y-sort depth.
 */
void tcg_v2_garden_orbit_star_task(TcgCoreState *core, TcgTask *task) {
    TcgTask *parent;
    u8 y_sort;
    s32 c;
    s32 s;
    u32 px;
    u32 nx;
    u32 ny;

    if ((core->main.state_flags & 0x20u) == 0u) {
        tcg_v2_task_destroy(core, task);
        return;
    }

    task->attr2_hi = ((core->main.frame_counter & 0x28ul) != 0ul) ? 0xACu : 0x8Cu;
    task->param_a = (u8)(task->param_a + 1u);
    y_sort = ((s8)task->param_a < 0) ? 0x9Fu : 0xA1u;

    parent = &core->tasks[task->param_b];

    c = (s32)tcg_v2_cos256(task->param_a);
    px = (u32)parent->x_frac | ((u32)(u16)parent->x_int << 16);
    nx = px + (u32)(((u32)(c * 5L)) << 10);
    task->x_frac = (u16)(nx & 0xFFFFul);
    task->x_int = (s16)(nx >> 16);

    s = (s32)tcg_v2_sin256(task->param_a);
    ny = (u32)(s * 2048L) + ((u32)(u16)(parent->y_int + 0x17) << 16);
    task->y_frac = (u16)(ny & 0xFFFFul);
    task->y_int = (s16)(ny >> 16);

    tcg_v2_ysort_add(core, task->self_idx, y_sort);
}

/* EU internal helper 0x020060B4: initializes static garden prop task */
void tcg_v2_garden_prop_init_task(TcgCoreState *core, TcgTask *task) {
    (void)core;
    task->work[0] = 0x13u;
    task->y_int = 0x13;
    task->base_tile = 0x010Du;
    if (task->param_a != 0u) {
        task->x_int = 0x7C;
        task->attr2_hi = 0xCCu;
    } else {
        task->x_int = 0x9C;
        task->attr2_hi = 0xBCu;
    }
    task->affine_slot = 4u;
    task->fn = tcg_v2_garden_prop_task;
}

/*
 * @va 0x020060F4
 * @status AB_PASS
 * EU GardenStaticPropTask: submits static garden prop to Y-sort when active.
 */
void tcg_v2_garden_prop_task(TcgCoreState *core, TcgTask *task) {
    if ((core->main.state_flags & 0x10u) == 0u) {
        tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
    }
}

/*
 * @va 0x02006114
 * @status AB_PASS
 * EU ShopPriceInitTask: initializes the 22x40-byte shop price OAM sprite
 * buffer (7 fruits, 12 eggs, 3 toys) from EU price tables and sets up the
 * slide-out shop panel task state.
 */
void tcg_v2_shop_price_init_task(
    TcgCoreState *core,
    TcgTask *task,
    u8 *price_oam_buf880,
    TcgTaskFn shop_panel_fn
) {
    u8 i;
    u8 k;

    (void)core;

    if (price_oam_buf880 != 0) {
        for (i = 0u; i < TCG_SHOP_ITEM_COUNT; ++i) {
            u8 *dst = price_oam_buf880 + (u32)i * TCG_SHOP_PRICE_OAM_SZ;
            for (k = 0u; k < TCG_SHOP_PRICE_OAM_SZ; ++k) {
                dst[k] = k_eu_shop_price_tpl[k];
            }
        }

        for (i = 0u; i < TCG_SHOP_ITEM_COUNT; ++i) {
            u8 digits[5];
            u8 *entry = price_oam_buf880 + (u32)i * TCG_SHOP_PRICE_OAM_SZ;
            u32 price = tcg_v2_shop_item_price(i);

            tcg_v2_format_decimal_with_base((s32)price, digits, 5u, 1u);
            for (k = 0u; k < 5u; ++k) {
                u8 d = digits[4u - k];
                if (d != 0u) {
                    tcg_wr_u16_le(entry + (u32)k * 8u, (u16)(d - 1u));
                } else if (k > 0u) {
                    entry[(u32)(k - 1u) * 8u + 7u] = 0u;
                }
            }
        }
    }

    task->x_int = (s16)-48;
    task->y_int = 0x50;
    task->base_tile = 0x0115u;
    task->attr2_hi = 0xFCu;
    task->work[1] = 0u;
    task->fn = shop_panel_fn;
}
