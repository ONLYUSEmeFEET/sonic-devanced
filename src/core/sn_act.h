#ifndef SN_ACT_H
#define SN_ACT_H

#include "sn_types.h"
#include "sn_terrain.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SN_ACT_NGHZ_1 0u
#define SN_ACT_NGHZ_2 1u
#define SN_ACT_SBZ_1  2u
#define SN_ACT_SBZ_2  3u
#define SN_ACT_CPZ_1  4u
#define SN_ACT_CPZ_2  5u
#define SN_ACT_IMZ_1  6u
#define SN_ACT_IMZ_2  7u
#define SN_ACT_AIZ_1  8u
#define SN_ACT_AIZ_2  9u
#define SN_ACT_Z6_1   10u
#define SN_ACT_Z6_2   11u
#define SN_ACT_Z7_1   12u
#define SN_ACT_Z7_2   13u
#define SN_ACT_COUNT  14u

#define SN_ZONE_NGHZ  0u
#define SN_ZONE_SBZ   1u
#define SN_ZONE_CPZ   2u
#define SN_ZONE_IMZ   3u
#define SN_ZONE_AIZ   4u
#define SN_ZONE_Z6    5u
#define SN_ZONE_Z7    6u
#define SN_ZONE_COUNT 7u

typedef struct SnActDesc {
    sn_u8  act_index;
    sn_u8  zone_id;
    sn_u8  emerald_bit;
    sn_u8  has_boss;
    sn_u8  bgm_id;
    sn_u16 bg_color;
    const sn_u16 *scr1_pals;
    const sn_u16 *spr_pals;
    sn_s16 spawn_x;
    sn_s16 spawn_y;
    sn_s16 boss_trigger_x;
    sn_s16 boss_cam_x;
    sn_s16 boss_cam_y;
    sn_s16 boss_spawn_x;
    sn_s16 boss_floor_y;
    sn_s16 water_level;   /* 0 = dry stage, else initial water Y (IMZ1=1546, IMZ2=1664) */

    const SnCollisionMap *coll_map;

    const sn_u16 *rom_fg_tiles;
    sn_u16        rom_fg_tile_count;
    const sn_u16 *fg_meta_tid;   /* packed: HV[15:14] | pal[13:10] | rom_tid[9:0] */
    const sn_u8  *rom_to_slot;   /* offline-colored VRAM slot 1..255 per rom_tid */
    const sn_u16 *comp_map;
    sn_u16        map_w_meta;
    sn_u16        map_h_meta;

    const sn_u16 *ring_x;
    const sn_u16 *ring_y;
    sn_u16        ring_count;

    const sn_u16 *ia_x;
    const sn_u16 *ia_y;
    const sn_u8  *ia_type;
    const sn_s8  *ia_d0;
    const sn_s8  *ia_d1;
    const sn_u8  *ia_d2;
    const sn_u8  *ia_d3;
    sn_u16        ia_count;

    const sn_u16 *item_x;
    const sn_u16 *item_y;
    const sn_u8  *item_type;
    sn_u16        item_count;

    const sn_u16 *enemy_x;
    const sn_u16 *enemy_y;
    const sn_u8  *enemy_type;
    const sn_s8  *enemy_d0;
    const sn_s8  *enemy_d1;
    const sn_u8  *enemy_d2;
    const sn_u8  *enemy_d3;
    sn_u16        enemy_count;
} SnActDesc;

extern const SnActDesc g_sn_acts[SN_ACT_COUNT];

const SnActDesc *sn_act_get(sn_u8 act_index);

#ifdef __cplusplus
}
#endif

#endif /* SN_ACT_H */
