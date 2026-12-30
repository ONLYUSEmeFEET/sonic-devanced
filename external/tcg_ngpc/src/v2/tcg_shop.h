/*
 * tcg_shop.h - Lifted EU Shop panel, shop item purchase tasks, held/ground
 * garden fruits, eggs, toys, arc toss, and Chao fruit-eating affine tasks.
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_SHOP_H
#define TCG_V2_SHOP_H

#include "tcg_core.h"

/* Canonical EU callback VAs for shop & garden item state transitions */
#define TCG_VA_SHOP_PANEL_TOGGLE     0x0200629DUL
#define TCG_VA_SHOP_FRUIT_INIT       0x0200657DUL
#define TCG_VA_SHOP_FRUIT_TICK       0x020065BDUL
#define TCG_VA_SHOP_EGG_INIT         0x02006745UL
#define TCG_VA_SHOP_EGG_TICK         0x0200678DUL
#define TCG_VA_SHOP_TOY_INIT         0x020068D9UL
#define TCG_VA_SHOP_TOY_TICK         0x02006921UL
#define TCG_VA_SHOP_PRICE_TICK       0x02006AB9UL
#define TCG_VA_FRUIT_HOLD_INIT       0x02006B05UL
#define TCG_VA_FRUIT_HOLD_TICK       0x02006B3DUL
#define TCG_VA_EGG_HOLD_INIT         0x02006DADUL
#define TCG_VA_EGG_HOLD_TICK         0x02006DDDUL
#define TCG_VA_TOY_HOLD_INIT         0x02006EADUL
#define TCG_VA_TOY_HOLD_TICK         0x02006EE5UL
#define TCG_VA_FRUIT_GROUND_INIT     0x02007129UL
#define TCG_VA_FRUIT_GROUND_TICK     0x020071E9UL
#define TCG_VA_TOY_GROUND_INIT       0x0200723DUL
#define TCG_VA_TOY_GROUND_TICK       0x02007345UL
#define TCG_VA_ITEM_ARC_INIT         0x02007439UL
#define TCG_VA_ITEM_ARC_UPPER        0x020074A1UL
#define TCG_VA_ITEM_ARC_LOWER        0x0200750DUL
#define TCG_VA_EAT_FRUIT_INIT        0x02007569UL
#define TCG_VA_EAT_FRUIT_TICK        0x0200760DUL
#define TCG_VA_TOY_STATIC_DRAW       0x020076C5UL

/* EU ROM OAM descriptor VAs */
#define TCG_VA_OAM_SHOP_ITEM_16X16   0x02018C88UL
#define TCG_VA_OAM_TOY_DUCK          0x02018CA8UL
#define TCG_VA_OAM_TOY_TV_0          0x02018CB0UL
#define TCG_VA_OAM_TOY_TV_1          0x02018CB8UL
#define TCG_VA_PRICE_OAM_BASE        0x03000A60UL

/*
 * Context linking shop/item tasks to sibling garden entities (hand, chao,
 * TV pointer, fruit task slots, affine scratch, and optional GBA OAM/VA mirrors).
 */
typedef struct TcgShopWorldCtx {
    TcgTask *hand_task;           /* *(0x0300099C) */
    TcgTask *chao_task;           /* *(0x030009A0) */
    u8      *tv_task_idx_out;     /* Mirrors *(0x030009A4) task index */
    u8      *fruit_task_slots;    /* 8-byte array at EU 0x03000DD0 */
    u16     *affine_scratch3;     /* 3 x u16 at EU 0x03000A30 (sx, sy, alpha) */
    TcgOamEntry *oam_shadow;      /* 128-entry OAM shadow at EU 0x030042B0 */
    u32     *task_fn_vas;         /* Optional 72-entry VA mirror for A/B hooks */
    u32     *task_oam_vas;        /* Optional 72-entry OAM VA mirror */
    void    (*on_egg_place)(void *cb_ctx, TcgCoreState *core, TcgTask *task);
    void    *cb_ctx;
} TcgShopWorldCtx;

/* Shared EU tables (read-only) */
extern const u8  tcg_eu_walk_map[440];
extern const u8  tcg_eu_fruit_pal_tbl[7];
extern const u8  tcg_eu_toy_pal_tbl[3];
extern const u8  tcg_eu_shop_fruit_order[7];
extern const u32 tcg_eu_fruit_prices[7];
extern const u32 tcg_eu_egg_prices[12];
extern const u32 tcg_eu_toy_prices[3];
extern const s8  tcg_eu_fruit_stat_boosts[49];

/* @va 0x0200629C @status AB_PASS */
void tcg_v2_shop_panel_toggle_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x0200657C @status AB_PASS */
void tcg_v2_shop_fruit_init_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x020065BC @status AB_PASS */
void tcg_v2_shop_fruit_tick_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x02006744 @status AB_PASS */
void tcg_v2_shop_egg_init_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x0200678C @status AB_PASS */
void tcg_v2_shop_egg_tick_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* EU internal helper 0x020068D8: ShopToyInitTask */
void tcg_v2_shop_toy_init_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x02006920 @status AB_PASS */
void tcg_v2_shop_toy_tick_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x02006A74 @status AB_PASS */
void tcg_v2_shop_spawn_price_label(
    TcgCoreState *core,
    TcgTask *parent,
    u8 price_idx,
    const TcgShopWorldCtx *ctx
);

/* @va 0x02006AB8 @status AB_PASS */
void tcg_v2_shop_price_label_task(
    TcgCoreState *core,
    TcgTask *task
);

/* @va 0x02006B04 @status AB_PASS */
void tcg_v2_garden_fruit_hold_init(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x02006B3C @status AB_PASS */
void tcg_v2_garden_fruit_hold_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x02006DAC @status AB_PASS */
void tcg_v2_garden_egg_hold_init(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x02006DDC @status AB_PASS */
void tcg_v2_garden_egg_hold_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x02006EAC @status AB_PASS */
void tcg_v2_garden_toy_hold_init(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x02006EE4 @status AB_PASS */
void tcg_v2_garden_toy_hold_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x02007128 @status AB_PASS */
void tcg_v2_garden_fruit_ground_init(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x020071E8 @status AB_PASS */
void tcg_v2_garden_fruit_ground_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x0200723C @status AB_PASS */
void tcg_v2_garden_toy_ground_init(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x02007344 @status AB_PASS */
void tcg_v2_garden_toy_ground_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x02007438 @status PORT_LIFT */
void tcg_v2_garden_item_arc_toss_init(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x020074A0 @status PORT_LIFT */
void tcg_v2_garden_item_arc_toss_upper(
    TcgCoreState *core,
    TcgTask *task
);

/* @va 0x0200750C @status PORT_LIFT */
void tcg_v2_garden_item_arc_toss_lower(
    TcgCoreState *core,
    TcgTask *task
);

/* @va 0x02007568 @status AB_PASS */
void tcg_v2_chao_eat_fruit_init(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x0200760C @status AB_PASS */
void tcg_v2_chao_eat_fruit_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgShopWorldCtx *ctx
);

/* @va 0x020076C4 @status AB_PASS */
void tcg_v2_garden_toy_static_draw_task(
    TcgCoreState *core,
    TcgTask *task
);

#endif /* TCG_V2_SHOP_H */
