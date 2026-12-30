/*
 * tcg_toys.h - Lifted EU garden orbit effect, static garden prop tasks,
 * and shop price OAM table initializer (0x02002FB8, 0x020060F4, 0x02006114).
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_TOYS_H
#define TCG_V2_TOYS_H

#include "tcg_core.h"

#define TCG_SHOP_ITEM_COUNT     22u
#define TCG_SHOP_FRUIT_COUNT    7u
#define TCG_SHOP_EGG_COUNT      12u
#define TCG_SHOP_TOY_COUNT      3u
#define TCG_SHOP_PRICE_OAM_SZ   40u
#define TCG_SHOP_PRICE_BUF_SZ   (TCG_SHOP_ITEM_COUNT * TCG_SHOP_PRICE_OAM_SZ)

/* @va 0x02002FB8 @status PORT_LIFT */
void tcg_v2_garden_orbit_star_task(TcgCoreState *core, TcgTask *task);

/* EU internal helper 0x020060B4: initializes static garden prop (toy/tree) */
void tcg_v2_garden_prop_init_task(TcgCoreState *core, TcgTask *task);

/* @va 0x020060F4 @status AB_PASS */
void tcg_v2_garden_prop_task(TcgCoreState *core, TcgTask *task);

/* @va 0x02006114 @status AB_PASS */
void tcg_v2_shop_price_init_task(
    TcgCoreState *core,
    TcgTask *task,
    u8 *price_oam_buf880,
    TcgTaskFn shop_panel_fn
);

/* Lookup canonical EU item price (index 0..6 fruits, 7..18 eggs, 19..21 toys) */
u32 tcg_v2_shop_item_price(u8 item_idx);

#endif /* TCG_V2_TOYS_H */
