#ifndef SN_TERRAIN_H
#define SN_TERRAIN_H

#include "sn_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * SonicN (Retail v1.0.14) / Sonic Advance 1 terrain collision structures (ref, partially A/B-exercised).
 * Layout verified against sonicn.app VAs 0x1005FD58..0x10060A34.
 */
typedef struct SnDiv12Cache {
    sn_s32 last_in;
    sn_s32 last_quot;
    sn_s32 last_rem;
} SnDiv12Cache;

typedef struct SnCollisionMap {
    const sn_s8  *height_map;       /* 8 bytes/tile: lo nibble = X width, hi nibble = Y height */
    const sn_u8  *tile_rot;         /* 1 byte/tile: surface angle 0..255 */
    const sn_u16 *metatiles;        /* 12x12 u16 tile indices per metatile (288 bytes each) */
    const sn_u8  *map_front;        /* layer 0 metatile grid (level_w * level_h bytes) */
    const sn_u8  *map_back;         /* layer 1 metatile grid (level_w * level_h bytes) */
    const sn_u16 *flags;            /* 2 bits per tile (bit 0 = semi-solid platform) */
    sn_u16        level_w_meta;     /* map width in 96x96 metatiles */
    sn_u16        level_h_meta;     /* map height in 96x96 metatiles */
    sn_u16        px_width;         /* map width in pixels */
    sn_u16        px_height;        /* map height in pixels */
} SnCollisionMap;

typedef struct SnTerrainCtx {
    const SnCollisionMap *map;
    SnDiv12Cache          cache_x;
    SnDiv12Cache          cache_y;
    sn_u8                 last_rot_valid;  /* 1 if last probe/sensor hit solid/partial tile, 0 on 3-tile air miss */
    sn_s32                last_other_dist; /* TD-04: secondary sensor distance (avoids &local stack out-pointer) */
} SnTerrainCtx;

typedef enum SnProbeKind {
    SN_PROBE_HEIGHT_X     = 0, /* 0x100602C8: horizontal width, no rot */
    SN_PROBE_HEIGHT_Y     = 1, /* 0x1006044C: vertical height, no rot */
    SN_PROBE_HEIGHT_X_ROT = 2, /* 0x100605CC: horizontal width + rot */
    SN_PROBE_HEIGHT_Y_ROT = 3  /* 0x100607AC: vertical height + rot */
} SnProbeKind;

/* Cached division by divisor (used with divisor = 12 for 12x12 metatiles) */
sn_s32 sn_div_cached(SnDiv12Cache *cache, sn_s32 value, sn_s32 divisor, sn_s32 *out_rem);
void   sn_div12_caches_clear(SnTerrainCtx *ctx);
sn_u8  sn_fast_div12_q(sn_u16 v);

/* Metatile lookup: returns 16-bit tile entry (bits 0..9 id, bit 10 H-flip, bit 11 V-flip) */
sn_u16 sn_coll_get_tile(SnTerrainCtx *ctx, sn_s32 x, sn_s32 y, sn_u32 layer);

/* Single-tile height/width lookups (ref: sonicn.app 0x100602C8..0x10060980) */
sn_s32 sn_coll_height_x(SnTerrainCtx *ctx, sn_s32 x, sn_s32 y, sn_u32 flags);
sn_s32 sn_coll_height_y(SnTerrainCtx *ctx, sn_s32 y, sn_s32 x, sn_u32 flags);
sn_s32 sn_coll_height_x_rot(SnTerrainCtx *ctx, sn_s32 x, sn_s32 y, sn_u32 flags, sn_u8 *out_rot);
sn_s32 sn_coll_height_y_rot(SnTerrainCtx *ctx, sn_s32 y, sn_s32 x, sn_u32 flags, sn_u8 *out_rot);

/* 1-tile and 3-tile axis raycasts (ref: sonicn.app 0x1005FE74..0x100602C4) */
sn_s32 sn_coll_probe_1tile(SnTerrainCtx *ctx, sn_s32 primary, sn_s32 secondary,
                           sn_u32 flags, sn_s32 dir, SnProbeKind kind);
sn_s32 sn_coll_probe_1tile_rot(SnTerrainCtx *ctx, sn_s32 primary, sn_s32 secondary,
                               sn_u32 flags, sn_s32 dir, sn_u8 *out_rot, SnProbeKind kind);
sn_s32 sn_coll_raycast_3tile_rot(SnTerrainCtx *ctx, sn_s32 primary, sn_s32 secondary,
                                 sn_u32 flags, sn_s32 dir, sn_u8 *out_rot, SnProbeKind kind);
sn_s16 sn_coll_ground_wall_probe16(SnTerrainCtx *ctx, sn_u8 quad, sn_s16 px, sn_s16 py,
                                   sn_s16 ox, sn_u8 layer);

/* Player dual-sensor terrain probes (ref: sonicn.app 0x100B7400..0x100B7B3C) */
typedef struct SnPlayerProbeBox {
    sn_s32 qWorldX;
    sn_s32 qWorldY;
    sn_s16 qSpeedAirY;
    sn_s8  offX;
    sn_s8  offY;
    sn_u8  layer;
} SnPlayerProbeBox;

sn_s32 sn_player_sensor_left(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, sn_u8 *out_rot, sn_s32 *out_other);
sn_s32 sn_player_sensor_right(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, sn_u8 *out_rot, sn_s32 *out_other);
sn_s32 sn_player_sensor_ceil(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, sn_u8 *out_rot, sn_s32 *out_other);
sn_s32 sn_player_sensor_floor(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, sn_u8 *out_rot, sn_s32 *out_other);

sn_s32 sn_player_probe_left(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other);
sn_s32 sn_player_probe_right(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other);
sn_s32 sn_player_probe_ceil(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other);
sn_s32 sn_player_probe_floor(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other);
sn_s32 sn_player_probe_up_grav(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other);
sn_s32 sn_player_probe_down_grav(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other);

#ifdef __cplusplus
}
#endif

#endif /* SN_TERRAIN_H */
