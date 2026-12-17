#include "sn_act.h"
#include "../../build/gen_assets/nghz_act1_coll.h"
#include "../../build/gen_assets/nghz_act1_gfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"
#include "../../build/gen_assets/nghz_act2_coll.h"
#include "../../build/gen_assets/nghz_act2_gfx.h"
#include "../../build/gen_assets/nghz_act2_entities.h"

const SnActDesc g_sn_acts[SN_ACT_COUNT] = {
    /* Neo Green Hill Zone Act 1 */
    {
        SN_ACT_NGHZ_1,
        0x01u,
        0u,
        112, 430,
        0, 0, 0, 0, 0,
        &g_nghz1_coll_map,
        g_nghz1_rom_fg_tiles,
        NGHZ1_ROM_FG_TILE_COUNT,
        g_nghz1_fg_meta_tid,
        g_nghz1_fg_meta_pal,
        g_nghz1_comp_map,
        NGHZ1_MAP_W_META,
        NGHZ1_MAP_H_META,
        g_nghz1_ring_spawn_x,
        g_nghz1_ring_spawn_y,
        NGHZ1_RING_SPAWN_COUNT,
        g_nghz1_ia_x,
        g_nghz1_ia_y,
        g_nghz1_ia_type,
        g_nghz1_ia_d0,
        g_nghz1_ia_d1,
        g_nghz1_ia_d2,
        g_nghz1_ia_d3,
        NGHZ1_IA_COUNT,
        g_nghz1_item_x,
        g_nghz1_item_y,
        g_nghz1_item_type,
        NGHZ1_ITEMBOX_COUNT,
        g_nghz1_enemy_x,
        g_nghz1_enemy_y,
        g_nghz1_enemy_type,
        g_nghz1_enemy_d0,
        g_nghz1_enemy_d2,
        NGHZ1_ENEMY_COUNT
    },
    /* Neo Green Hill Zone Act 2 (with Egg Hammer Tank II arena at x = 10816..10976, floor y = 744) */
    {
        SN_ACT_NGHZ_2,
        0x02u,
        1u,
        112, 680,
        10544, 10816, 624, 10944, 744,
        &g_nghz2_coll_map,
        g_nghz2_rom_fg_tiles,
        NGHZ2_ROM_FG_TILE_COUNT,
        g_nghz2_fg_meta_tid,
        g_nghz2_fg_meta_pal,
        g_nghz2_comp_map,
        NGHZ2_MAP_W_META,
        NGHZ2_MAP_H_META,
        g_nghz2_ring_spawn_x,
        g_nghz2_ring_spawn_y,
        NGHZ2_RING_SPAWN_COUNT,
        g_nghz2_ia_x,
        g_nghz2_ia_y,
        g_nghz2_ia_type,
        g_nghz2_ia_d0,
        g_nghz2_ia_d1,
        g_nghz2_ia_d2,
        g_nghz2_ia_d3,
        NGHZ2_IA_COUNT,
        g_nghz2_item_x,
        g_nghz2_item_y,
        g_nghz2_item_type,
        NGHZ2_ITEMBOX_COUNT,
        g_nghz2_enemy_x,
        g_nghz2_enemy_y,
        g_nghz2_enemy_type,
        g_nghz2_enemy_d0,
        g_nghz2_enemy_d2,
        NGHZ2_ENEMY_COUNT
    }
};

const SnActDesc *sn_act_get(sn_u8 act_index) {
    if (act_index >= SN_ACT_COUNT) {
        act_index = 0u;
    }
    return &g_sn_acts[act_index];
}
