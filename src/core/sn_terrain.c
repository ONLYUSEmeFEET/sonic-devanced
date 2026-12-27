#include "sn_terrain.h"

/*
 * Portable fixed-point SonicN / Sonic Advance 1 terrain collision engine.
 * Every branch matches retail sonicn.app (v1.0.14) VAs 0x1005FD58..0x10060A34.
 * Compiles cleanly for both x64 C11 (host C path partially A/B-exercised; device asm unverified) and NGPC TLCS-900/H C89.
 *
 * Hot-path helpers use 16-bit internal coordinates, O(1) ROM div12/rem12 LUTs,
 * and flattened macros to minimize TLCS-900/H call and stack-spill overhead.
 */

const sn_u8 g_sn_div12_lut256[256] = {
     0u,  0u,  0u,  0u,  0u,  0u,  0u,  0u,  0u,  0u,  0u,  0u,
     1u,  1u,  1u,  1u,  1u,  1u,  1u,  1u,  1u,  1u,  1u,  1u,
     2u,  2u,  2u,  2u,  2u,  2u,  2u,  2u,  2u,  2u,  2u,  2u,
     3u,  3u,  3u,  3u,  3u,  3u,  3u,  3u,  3u,  3u,  3u,  3u,
     4u,  4u,  4u,  4u,  4u,  4u,  4u,  4u,  4u,  4u,  4u,  4u,
     5u,  5u,  5u,  5u,  5u,  5u,  5u,  5u,  5u,  5u,  5u,  5u,
     6u,  6u,  6u,  6u,  6u,  6u,  6u,  6u,  6u,  6u,  6u,  6u,
     7u,  7u,  7u,  7u,  7u,  7u,  7u,  7u,  7u,  7u,  7u,  7u,
     8u,  8u,  8u,  8u,  8u,  8u,  8u,  8u,  8u,  8u,  8u,  8u,
     9u,  9u,  9u,  9u,  9u,  9u,  9u,  9u,  9u,  9u,  9u,  9u,
    10u, 10u, 10u, 10u, 10u, 10u, 10u, 10u, 10u, 10u, 10u, 10u,
    11u, 11u, 11u, 11u, 11u, 11u, 11u, 11u, 11u, 11u, 11u, 11u,
    12u, 12u, 12u, 12u, 12u, 12u, 12u, 12u, 12u, 12u, 12u, 12u,
    13u, 13u, 13u, 13u, 13u, 13u, 13u, 13u, 13u, 13u, 13u, 13u,
    14u, 14u, 14u, 14u, 14u, 14u, 14u, 14u, 14u, 14u, 14u, 14u,
    15u, 15u, 15u, 15u, 15u, 15u, 15u, 15u, 15u, 15u, 15u, 15u,
    16u, 16u, 16u, 16u, 16u, 16u, 16u, 16u, 16u, 16u, 16u, 16u,
    17u, 17u, 17u, 17u, 17u, 17u, 17u, 17u, 17u, 17u, 17u, 17u,
    18u, 18u, 18u, 18u, 18u, 18u, 18u, 18u, 18u, 18u, 18u, 18u,
    19u, 19u, 19u, 19u, 19u, 19u, 19u, 19u, 19u, 19u, 19u, 19u,
    20u, 20u, 20u, 20u, 20u, 20u, 20u, 20u, 20u, 20u, 20u, 20u,
    21u, 21u, 21u, 21u
};

const sn_u8 g_sn_rem12_lut256[256] = {
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u, 10u, 11u,
     0u,  1u,  2u,  3u
};

const sn_u8 g_sn_mul12_lut[12] = {
    0u, 12u, 24u, 36u, 48u, 60u, 72u, 84u, 96u, 108u, 120u, 132u
};

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#include "../../build/sn_build_config.h"
#ifndef SN_ASM_TERRAIN
#define SN_ASM_TERRAIN 1
#endif
#else
#ifndef SN_ASM_TERRAIN
#define SN_ASM_TERRAIN 0
#endif
#endif

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && SN_ASM_TERRAIN
extern sn_s16 ngpc_height_y_rot_16(const SnCollisionMap *m, sn_s16 y, sn_s16 x, sn_u16 flags, sn_u8 *out_rot);
extern sn_s16 ngpc_height_x_rot_16(const SnCollisionMap *m, sn_s16 x, sn_s16 y, sn_u16 flags, sn_u8 *out_rot);
extern sn_s16 ngpc_probe_1tile_y(const SnCollisionMap *m, sn_s16 primary, sn_s16 secondary, sn_u16 flags, sn_s16 dir);
extern sn_s16 ngpc_raycast_3tile_y_rot(SnTerrainCtx *ctx, sn_s16 primary, sn_s16 secondary, sn_u16 flags, sn_s16 dir, sn_u8 *out_rot);
extern sn_s16 ngpc_raycast_3tile_x_rot(SnTerrainCtx *ctx, sn_s16 primary, sn_s16 secondary, sn_u16 flags, sn_s16 dir, sn_u8 *out_rot);
#endif

#define SN_CLAMP16(v, lim, out) do { \
    sn_s16 _mv = (sn_s16)((lim) - 1u); \
    sn_s16 _cv = (sn_s16)(v); \
    if (_cv < 0) _cv = 0; \
    else if (_cv > _mv) _cv = _mv; \
    (out) = _cv; \
} while (0)

#define SN_SIGN_EXT4_16(nib) ((sn_s16)((sn_s8)((sn_u8)(nib) << 4)) >> 4)

#define SN_TILE_IS_SEMISOLID(m, tid) \
    (((((m)->flags[(tid) >> 3]) >> (((tid) & 7u) << 1)) & 1u) != 0u)

#define SN_PARTIAL_DIST16(h, sub) (((h) > 0) ? (sn_s16)(((h) - 1) - (sub)) : (sn_s16)((h) + (sub)))

#define SN_DIV12_FAST16(cache, tval16, out_q, out_r) do { \
    SnDiv12Cache *_cp = &(cache); \
    sn_s32 _tv = (sn_s32)(tval16); \
    if (_cp->last_in == _tv) { \
        (out_q) = (sn_u16)_cp->last_quot; \
        (out_r) = (sn_u16)_cp->last_rem; \
    } else if ((sn_u16)(tval16) < 256u) { \
        (out_q) = (sn_u16)g_sn_div12_lut256[(sn_u8)(tval16)]; \
        (out_r) = (sn_u16)g_sn_rem12_lut256[(sn_u8)(tval16)]; \
        _cp->last_in   = _tv; \
        _cp->last_quot = (sn_s32)(out_q); \
        _cp->last_rem  = (sn_s32)(out_r); \
    } else if ((sn_u16)(tval16) < 1920u) { \
        sn_u16 _u = (sn_u16)(tval16); \
        sn_u16 _q = 0u; \
        if (_u >= 960u) { _u = (sn_u16)(_u - 960u); _q = (sn_u16)(_q + 80u); } \
        if (_u >= 480u) { _u = (sn_u16)(_u - 480u); _q = (sn_u16)(_q + 40u); } \
        if (_u >= 240u) { _u = (sn_u16)(_u - 240u); _q = (sn_u16)(_q + 20u); } \
        if (_u >= 240u) { _u = (sn_u16)(_u - 240u); _q = (sn_u16)(_q + 20u); } \
        (out_q) = (sn_u16)(_q + (sn_u16)g_sn_div12_lut256[_u]); \
        (out_r) = (sn_u16)g_sn_rem12_lut256[_u]; \
        _cp->last_in   = _tv; \
        _cp->last_quot = (sn_s32)(out_q); \
        _cp->last_rem  = (sn_s32)(out_r); \
    } else { \
        (out_q) = (sn_u16)sn_div_cached(_cp, _tv, 12, (sn_s32 *)0); \
        (out_r) = (sn_u16)_cp->last_rem; \
    } \
} while (0)

#define SN_GET_TILE_16(ctx, m, cx16, cy16, layer_bit, out_tile) do { \
    sn_u16 _tx = (sn_u16)((cx16) >> 3); \
    sn_u16 _ty = (sn_u16)((cy16) >> 3); \
    sn_u16 _mx, _rx, _my, _ry; \
    const sn_u8 *_grid; \
    sn_u32 _mid; \
    sn_u16 _sub; \
    SN_DIV12_FAST16((ctx)->cache_x, _tx, _mx, _rx); \
    SN_DIV12_FAST16((ctx)->cache_y, _ty, _my, _ry); \
    _grid = (layer_bit) ? (m)->map_back : (m)->map_front; \
    _mid = (sn_u32)_grid[(sn_u16)((sn_u16)(_my * (m)->level_w_meta) + _mx)]; \
    _sub = (sn_u16)((sn_u16)g_sn_mul12_lut[_ry] + _rx); \
    (out_tile) = (m)->metatiles[(_mid << 7) + (_mid << 4) + (sn_u32)_sub]; \
} while (0)

sn_u8 sn_fast_div12_q(sn_u16 v) {
    sn_u8 q = 0u;
    if (v >= 960u) { v = (sn_u16)(v - 960u); q = (sn_u8)(q + 80u); }
    if (v >= 480u) { v = (sn_u16)(v - 480u); q = (sn_u8)(q + 40u); }
    if (v >= 240u) { v = (sn_u16)(v - 240u); q = (sn_u8)(q + 20u); }
    if (v >= 240u) { v = (sn_u16)(v - 240u); q = (sn_u8)(q + 20u); }
    return (sn_u8)(q + g_sn_div12_lut256[v]);
}

sn_s32 sn_div_cached(SnDiv12Cache *cache, sn_s32 value, sn_s32 divisor, sn_s32 *out_rem) {
    if (cache->last_in == value) {
        if (out_rem) *out_rem = cache->last_rem;
        return cache->last_quot;
    } else {
        sn_s32 q;
        sn_s32 r;
        if (divisor == 12 && value >= 0 && value < 1920) {
            sn_u16 u = (sn_u16)value;
            sn_u16 q16 = (sn_u16)sn_fast_div12_q(u);
            q = (sn_s32)q16;
            r = (sn_s32)(sn_u16)(u - (sn_u16)((q16 << 3) + (q16 << 2)));
        } else {
            q = value / divisor;
            r = value - q * divisor;
        }
        cache->last_in   = value;
        cache->last_quot = q;
        cache->last_rem  = r;
        if (out_rem) *out_rem = r;
        return q;
    }
}

void sn_div12_caches_clear(SnTerrainCtx *ctx) {
    ctx->cache_x.last_in   = 0;
    ctx->cache_x.last_quot = 0;
    ctx->cache_x.last_rem  = 0;
    ctx->cache_y.last_in   = 0;
    ctx->cache_y.last_quot = 0;
    ctx->cache_y.last_rem  = 0;
    ctx->last_rot_valid    = 0u;
}

sn_u16 sn_coll_get_tile(SnTerrainCtx *ctx, sn_s32 x, sn_s32 y, sn_u32 layer) {
    const SnCollisionMap *m = ctx->map;
    sn_s32 tx = x >> 3;
    sn_s32 ty = y >> 3;
    sn_u16 mx, rx, my, ry;
    const sn_u8 *grid;
    sn_u32 mid;
    sn_u16 sub;
    if (tx >= 0 && tx < 1920) {
        SN_DIV12_FAST16(ctx->cache_x, (sn_u16)tx, mx, rx);
    } else {
        mx = (sn_u16)sn_div_cached(&ctx->cache_x, tx, 12, (sn_s32 *)0);
        rx = (sn_u16)ctx->cache_x.last_rem;
    }
    if (ty >= 0 && ty < 1920) {
        SN_DIV12_FAST16(ctx->cache_y, (sn_u16)ty, my, ry);
    } else {
        my = (sn_u16)sn_div_cached(&ctx->cache_y, ty, 12, (sn_s32 *)0);
        ry = (sn_u16)ctx->cache_y.last_rem;
    }
    grid = (layer & 1u) ? m->map_back : m->map_front;
    mid = (sn_u32)grid[(sn_u16)((sn_u16)(my * m->level_w_meta) + mx)];
    sub = (sn_u16)((sn_u16)g_sn_mul12_lut[ry] + rx);
    return m->metatiles[(mid << 7) + (mid << 4) + (sn_u32)sub];
}

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && SN_ASM_TERRAIN
#define height_x_16(ctx, x, y, fl)              ngpc_height_x_rot_16((ctx)->map, (x), (y), (sn_u16)(fl), (sn_u8 *)0)
#define height_y_16(ctx, y, x, fl)              ngpc_height_y_rot_16((ctx)->map, (y), (x), (sn_u16)(fl), (sn_u8 *)0)
#define height_x_rot_16(ctx, x, y, fl, out_rot) ngpc_height_x_rot_16((ctx)->map, (x), (y), (sn_u16)(fl), (out_rot))
#define height_y_rot_16(ctx, y, x, fl, out_rot) ngpc_height_y_rot_16((ctx)->map, (y), (x), (sn_u16)(fl), (out_rot))
#else
static sn_s16 height_x_16(SnTerrainCtx *ctx, sn_s16 x, sn_s16 y, sn_u8 flags) {
    const SnCollisionMap *m = ctx->map;
    sn_s16 cx;
    sn_s16 cy;
    sn_u16 tile;
    sn_u16 tile_id;
    sn_u16 row;
    sn_s16 h;

    SN_CLAMP16(x, m->px_width, cx);
    SN_CLAMP16(y, m->px_height, cy);
    SN_GET_TILE_16(ctx, m, cx, cy, (flags & 1u), tile);

    tile_id = (sn_u16)(tile & SN_TILE_MASK_ID);
    row = (tile & SN_TILE_FLAG_VFLIP) ? (sn_u16)(7u - ((sn_u16)cy & 7u)) : ((sn_u16)cy & 7u);
    h = SN_SIGN_EXT4_16(m->height_map[(tile_id << 3) + row]);
    if (h == -8) h = 8;
    if ((flags & 0x80u) && SN_TILE_IS_SEMISOLID(m, tile_id)) {
        return 0;
    }
    if ((tile & SN_TILE_FLAG_HFLIP) && h != 8 && h != 0) {
        h = (h > 0) ? (sn_s16)(h - 8) : (sn_s16)(h + 8);
    }
    return h;
}

static sn_s16 height_y_16(SnTerrainCtx *ctx, sn_s16 y, sn_s16 x, sn_u8 flags) {
    const SnCollisionMap *m = ctx->map;
    sn_s16 cx;
    sn_s16 cy;
    sn_u16 tile;
    sn_u16 tile_id;
    sn_u16 col;
    sn_s16 h;

    SN_CLAMP16(x, m->px_width, cx);
    SN_CLAMP16(y, m->px_height, cy);
    SN_GET_TILE_16(ctx, m, cx, cy, (flags & 1u), tile);

    tile_id = (sn_u16)(tile & SN_TILE_MASK_ID);
    col = (tile & SN_TILE_FLAG_HFLIP) ? (sn_u16)(7u - ((sn_u16)cx & 7u)) : ((sn_u16)cx & 7u);
    h = (sn_s16)(m->height_map[(tile_id << 3) + col] >> 4);
    if (h == -8) h = 8;
    if ((flags & 0x80u) && SN_TILE_IS_SEMISOLID(m, tile_id)) {
        return 0;
    }
    if ((tile & SN_TILE_FLAG_VFLIP) && h != 8 && h != 0) {
        h = (h > 0) ? (sn_s16)(h - 8) : (sn_s16)(h + 8);
    }
    return h;
}

static sn_s16 height_x_rot_16(SnTerrainCtx *ctx, sn_s16 x, sn_s16 y, sn_u8 flags, sn_u8 *out_rot) {
    const SnCollisionMap *m = ctx->map;
    sn_s16 cx;
    sn_s16 cy;
    sn_u16 tile;
    sn_u16 tile_id;
    sn_u16 row;
    sn_s16 h;
    sn_u8  rot;

    SN_CLAMP16(x, m->px_width, cx);
    SN_CLAMP16(y, m->px_height, cy);
    SN_GET_TILE_16(ctx, m, cx, cy, (flags & 1u), tile);

    tile_id = (sn_u16)(tile & SN_TILE_MASK_ID);
    row = (tile & SN_TILE_FLAG_VFLIP) ? (sn_u16)(7u - ((sn_u16)cy & 7u)) : ((sn_u16)cy & 7u);
    h = SN_SIGN_EXT4_16(m->height_map[(tile_id << 3) + row]);
    if (h == -8) h = 8;
    if ((flags & 0x80u) && SN_TILE_IS_SEMISOLID(m, tile_id)) {
        h = 0;
    }
    if ((tile & SN_TILE_FLAG_HFLIP) && h != 8 && h != 0) {
        h = (h > 0) ? (sn_s16)(h - 8) : (sn_s16)(h + 8);
    }

    rot = m->tile_rot[tile_id];
    if (tile & SN_TILE_FLAG_VFLIP) {
        rot = (sn_u8)((0x80u - (sn_u16)rot) & 0xFFu);
    }
    if ((tile & SN_TILE_FLAG_HFLIP) && h != 0) {
        rot = (sn_u8)((0u - (sn_u16)rot) & 0xFFu);
    }
    if (out_rot) *out_rot = rot;
    return h;
}

static sn_s16 height_y_rot_16(SnTerrainCtx *ctx, sn_s16 y, sn_s16 x, sn_u8 flags, sn_u8 *out_rot) {
    const SnCollisionMap *m = ctx->map;
    sn_s16 cx;
    sn_s16 cy;
    sn_u16 tile;
    sn_u16 tile_id;
    sn_u16 col;
    sn_s16 h;
    sn_u8  rot;

    SN_CLAMP16(x, m->px_width, cx);
    SN_CLAMP16(y, m->px_height, cy);
    SN_GET_TILE_16(ctx, m, cx, cy, (flags & 1u), tile);

    tile_id = (sn_u16)(tile & SN_TILE_MASK_ID);
    col = (tile & SN_TILE_FLAG_HFLIP) ? (sn_u16)(7u - ((sn_u16)cx & 7u)) : ((sn_u16)cx & 7u);
    h = (sn_s16)(m->height_map[(tile_id << 3) + col] >> 4);
    if (h == -8) h = 8;
    if ((flags & 0x80u) && SN_TILE_IS_SEMISOLID(m, tile_id)) {
        h = 0;
    }
    if ((tile & SN_TILE_FLAG_VFLIP) && h != 8 && h != 0) {
        h = (h > 0) ? (sn_s16)(h - 8) : (sn_s16)(h + 8);
    }

    rot = m->tile_rot[tile_id];
    if (tile & SN_TILE_FLAG_HFLIP) {
        rot = (sn_u8)((0u - (sn_u16)rot) & 0xFFu);
    }
    if ((tile & SN_TILE_FLAG_VFLIP) && h != 0) {
        rot = (sn_u8)((0x80u - (sn_u16)rot) & 0xFFu);
    }
    if (out_rot) *out_rot = rot;
    return h;
}
#endif

sn_s32 sn_coll_height_x(SnTerrainCtx *ctx, sn_s32 x, sn_s32 y, sn_u32 flags) {
    return (sn_s32)height_x_16(ctx, (sn_s16)x, (sn_s16)y, (sn_u8)flags);
}

sn_s32 sn_coll_height_y(SnTerrainCtx *ctx, sn_s32 y, sn_s32 x, sn_u32 flags) {
    return (sn_s32)height_y_16(ctx, (sn_s16)y, (sn_s16)x, (sn_u8)flags);
}

sn_s32 sn_coll_height_x_rot(SnTerrainCtx *ctx, sn_s32 x, sn_s32 y, sn_u32 flags, sn_u8 *out_rot) {
    return (sn_s32)height_x_rot_16(ctx, (sn_s16)x, (sn_s16)y, (sn_u8)flags, out_rot);
}

sn_s32 sn_coll_height_y_rot(SnTerrainCtx *ctx, sn_s32 y, sn_s32 x, sn_u32 flags, sn_u8 *out_rot) {
    return (sn_s32)height_y_rot_16(ctx, (sn_s16)y, (sn_s16)x, (sn_u8)flags, out_rot);
}

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && SN_ASM_TERRAIN
extern sn_s16 ngpc_dual_raycast_y_rot(SnTerrainCtx *ctx, sn_s16 y, sn_s16 x1, sn_s16 x2,
                                      sn_u16 flags, sn_s16 dir, sn_u8 *out_rot, sn_s32 *out_other);
extern sn_s16 ngpc_dual_raycast_x_rot(SnTerrainCtx *ctx, sn_s16 x, sn_s16 y1, sn_s16 y2,
                                      sn_u16 flags, sn_s16 dir, sn_u8 *out_rot, sn_s32 *out_other);
#define raycast_3tile_y_rot(ctx, primary, secondary, flags, dir, out_rot) \
    ngpc_raycast_3tile_y_rot((ctx), (primary), (secondary), (sn_u16)(flags), (dir), (out_rot))
#define raycast_3tile_x_rot(ctx, primary, secondary, flags, dir, out_rot) \
    ngpc_raycast_3tile_x_rot((ctx), (primary), (secondary), (sn_u16)(flags), (dir), (out_rot))
#else
static sn_s16 raycast_3tile_y_rot(SnTerrainCtx *ctx, sn_s16 primary, sn_s16 secondary,
                                  sn_u8 flags, sn_s16 dir, sn_u8 *out_rot) {
    sn_u8 tmp_rot[1];
    sn_s16 sub = (sn_s16)(primary & 7);
    sn_s16 h;
    tmp_rot[0] = 0u;
    ctx->last_rot_valid = 1u;

    h = height_y_rot_16(ctx, primary, secondary, flags, tmp_rot);
    if (h == 0) {
        h = height_y_rot_16(ctx, (sn_s16)(primary + dir), secondary, flags, tmp_rot);
        if (h == 0) {
            h = height_y_rot_16(ctx, (sn_s16)(primary + (dir << 1)), secondary, flags, tmp_rot);
            if (h == 0) {
                ctx->last_rot_valid = 0u;
                return (dir > 0) ? (sn_s16)(24 - sub) : (sn_s16)(sub + 17);
            }
            if (out_rot) *out_rot = tmp_rot[0];
            if (h == 8) return (dir > 0) ? (sn_s16)(15 - sub) : (sn_s16)(sub + 8);
            return (sn_s16)(SN_PARTIAL_DIST16(h, sub) + 16);
        }
        if (out_rot) *out_rot = tmp_rot[0];
        if (h == 8) return (dir > 0) ? (sn_s16)(7 - sub) : sub;
        return (sn_s16)(SN_PARTIAL_DIST16(h, sub) + 8);
    }
    if (h == 8) {
        if (out_rot) *out_rot = tmp_rot[0];
        h = height_y_rot_16(ctx, (sn_s16)(primary - dir), secondary, flags, tmp_rot);
        if (h == 8) {
            if (out_rot) *out_rot = tmp_rot[0];
            h = height_y_rot_16(ctx, (sn_s16)(primary - (dir << 1)), secondary, flags, tmp_rot);
            if (h == 8) {
                if (out_rot) *out_rot = tmp_rot[0];
                return (dir > 0) ? (sn_s16)(-17 - sub) : (sn_s16)(sub - 24);
            }
            if (h == 0) return (dir > 0) ? (sn_s16)(-9 - sub) : (sn_s16)(sub - 16);
            if (out_rot) *out_rot = tmp_rot[0];
            return (sn_s16)(SN_PARTIAL_DIST16(h, sub) - 16);
        }
        if (h == 0) return (dir > 0) ? (sn_s16)(-1 - sub) : (sn_s16)(sub - 8);
        if (out_rot) *out_rot = tmp_rot[0];
        return (sn_s16)(SN_PARTIAL_DIST16(h, sub) - 8);
    }
    if (out_rot) *out_rot = tmp_rot[0];
    return SN_PARTIAL_DIST16(h, sub);
}

static sn_s16 raycast_3tile_x_rot(SnTerrainCtx *ctx, sn_s16 primary, sn_s16 secondary,
                                  sn_u8 flags, sn_s16 dir, sn_u8 *out_rot) {
    sn_u8 tmp_rot[1];
    sn_s16 sub = (sn_s16)(primary & 7);
    sn_s16 h;
    tmp_rot[0] = 0u;
    ctx->last_rot_valid = 1u;

    h = height_x_rot_16(ctx, primary, secondary, flags, tmp_rot);
    if (h == 0) {
        h = height_x_rot_16(ctx, (sn_s16)(primary + dir), secondary, flags, tmp_rot);
        if (h == 0) {
            h = height_x_rot_16(ctx, (sn_s16)(primary + (dir << 1)), secondary, flags, tmp_rot);
            if (h == 0) {
                ctx->last_rot_valid = 0u;
                return (dir > 0) ? (sn_s16)(24 - sub) : (sn_s16)(sub + 17);
            }
            if (out_rot) *out_rot = tmp_rot[0];
            if (h == 8) return (dir > 0) ? (sn_s16)(15 - sub) : (sn_s16)(sub + 8);
            return (sn_s16)(SN_PARTIAL_DIST16(h, sub) + 16);
        }
        if (out_rot) *out_rot = tmp_rot[0];
        if (h == 8) return (dir > 0) ? (sn_s16)(7 - sub) : sub;
        return (sn_s16)(SN_PARTIAL_DIST16(h, sub) + 8);
    }
    if (h == 8) {
        if (out_rot) *out_rot = tmp_rot[0];
        h = height_x_rot_16(ctx, (sn_s16)(primary - dir), secondary, flags, tmp_rot);
        if (h == 8) {
            if (out_rot) *out_rot = tmp_rot[0];
            h = height_x_rot_16(ctx, (sn_s16)(primary - (dir << 1)), secondary, flags, tmp_rot);
            if (h == 8) {
                if (out_rot) *out_rot = tmp_rot[0];
                return (dir > 0) ? (sn_s16)(-17 - sub) : (sn_s16)(sub - 24);
            }
            if (h == 0) return (dir > 0) ? (sn_s16)(-9 - sub) : (sn_s16)(sub - 16);
            if (out_rot) *out_rot = tmp_rot[0];
            return (sn_s16)(SN_PARTIAL_DIST16(h, sub) - 16);
        }
        if (h == 0) return (dir > 0) ? (sn_s16)(-1 - sub) : (sn_s16)(sub - 8);
        if (out_rot) *out_rot = tmp_rot[0];
        return (sn_s16)(SN_PARTIAL_DIST16(h, sub) - 8);
    }
    if (out_rot) *out_rot = tmp_rot[0];
    return SN_PARTIAL_DIST16(h, sub);
}
#endif

static sn_s16 dispatch_probe16(SnTerrainCtx *ctx, sn_s16 a, sn_s16 b, sn_u8 flags,
                               sn_u8 *out_rot, SnProbeKind kind) {
    if (kind == SN_PROBE_HEIGHT_Y_ROT) return height_y_rot_16(ctx, a, b, flags, out_rot);
    if (kind == SN_PROBE_HEIGHT_X_ROT) return height_x_rot_16(ctx, a, b, flags, out_rot);
    if (kind == SN_PROBE_HEIGHT_Y)     return height_y_16(ctx, a, b, flags);
    if (kind == SN_PROBE_HEIGHT_X)     return height_x_16(ctx, a, b, flags);
    return 0;
}

sn_s32 sn_coll_probe_1tile(SnTerrainCtx *ctx, sn_s32 primary, sn_s32 secondary,
                           sn_u32 flags, sn_s32 dir, SnProbeKind kind) {
    sn_s16 p16 = (sn_s16)primary;
    sn_s16 h;
    sn_s16 sub;
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && SN_ASM_TERRAIN
    if (kind == SN_PROBE_HEIGHT_Y) {
        return (sn_s32)ngpc_probe_1tile_y(ctx->map, p16, (sn_s16)secondary, (sn_u16)(flags & 0xFFu), (sn_s16)dir);
    }
#endif
    h = dispatch_probe16(ctx, p16, (sn_s16)secondary, (sn_u8)flags, (sn_u8 *)0, kind);
    sub = (sn_s16)(p16 & 7);
    if (h == 0) return (dir > 0) ? (sn_s32)(8 - sub) : (sn_s32)(sub + 1);
    if (h == 8) return (dir > 0) ? (sn_s32)(-1 - sub) : (sn_s32)(sub - 8);
    return (sn_s32)SN_PARTIAL_DIST16(h, sub);
}

sn_s32 sn_coll_probe_1tile_rot(SnTerrainCtx *ctx, sn_s32 primary, sn_s32 secondary,
                               sn_u32 flags, sn_s32 dir, sn_u8 *out_rot, SnProbeKind kind) {
    sn_u8 tmp_rot[1];
    sn_s16 p16 = (sn_s16)primary;
    sn_s16 h;
    sn_s16 sub;
    tmp_rot[0] = 0u;
    h = dispatch_probe16(ctx, p16, (sn_s16)secondary, (sn_u8)flags, tmp_rot, kind);
    sub = (sn_s16)(p16 & 7);
    if (h == 0) {
        ctx->last_rot_valid = 0u;
        return (dir > 0) ? (sn_s32)(8 - sub) : (sn_s32)(sub + 1);
    }
    ctx->last_rot_valid = 1u;
    if (out_rot) *out_rot = tmp_rot[0];
    if (h == 8) return (dir > 0) ? (sn_s32)(-1 - sub) : (sn_s32)(sub - 8);
    return (sn_s32)SN_PARTIAL_DIST16(h, sub);
}

sn_s16 sn_coll_ground_wall_probe16(SnTerrainCtx *ctx, sn_u8 quad, sn_s16 px, sn_s16 py,
                                   sn_s16 ox, sn_u8 layer) {
    sn_s16 off = (sn_s16)(ox + 2);
    if (quad == 3u) {
        return raycast_3tile_x_rot(ctx, (sn_s16)(px + off), py, layer, 8, (sn_u8 *)0);
    }
    if (quad == 1u) {
        return raycast_3tile_x_rot(ctx, (sn_s16)(px - off), py, layer, -8, (sn_u8 *)0);
    }
    if (quad == 0u) {
        return raycast_3tile_y_rot(ctx, (sn_s16)(py + off), px, layer, 8, (sn_u8 *)0);
    }
    if (quad == 2u) {
        return raycast_3tile_y_rot(ctx, (sn_s16)(py - off), px, layer, -8, (sn_u8 *)0);
    }
    return 0;
}

sn_s32 sn_coll_raycast_3tile_rot(SnTerrainCtx *ctx, sn_s32 primary, sn_s32 secondary,
                                 sn_u32 flags, sn_s32 dir, sn_u8 *out_rot, SnProbeKind kind) {
    sn_u8 tmp_rot[1];
    sn_s16 p16 = (sn_s16)primary;
    sn_s16 s16 = (sn_s16)secondary;
    sn_s16 d16 = (sn_s16)dir;
    sn_u8  f8  = (sn_u8)flags;
    sn_s16 sub;
    sn_s16 h;

    if (kind == SN_PROBE_HEIGHT_Y_ROT) {
        return (sn_s32)raycast_3tile_y_rot(ctx, p16, s16, f8, d16, out_rot);
    }
    if (kind == SN_PROBE_HEIGHT_X_ROT) {
        return (sn_s32)raycast_3tile_x_rot(ctx, p16, s16, f8, d16, out_rot);
    }

    sub = (sn_s16)(p16 & 7);
    tmp_rot[0] = 0u;
    ctx->last_rot_valid = 1u;

    h = dispatch_probe16(ctx, p16, s16, f8, tmp_rot, kind);
    if (h == 0) {
        h = dispatch_probe16(ctx, (sn_s16)(p16 + d16), s16, f8, tmp_rot, kind);
        if (h == 0) {
            h = dispatch_probe16(ctx, (sn_s16)(p16 + (d16 << 1)), s16, f8, tmp_rot, kind);
            if (h == 0) {
                ctx->last_rot_valid = 0u;
                return (d16 > 0) ? (sn_s32)(24 - sub) : (sn_s32)(sub + 17);
            }
            if (out_rot) *out_rot = tmp_rot[0];
            if (h == 8) return (d16 > 0) ? (sn_s32)(15 - sub) : (sn_s32)(sub + 8);
            return (sn_s32)(SN_PARTIAL_DIST16(h, sub) + 16);
        }
        if (out_rot) *out_rot = tmp_rot[0];
        if (h == 8) return (d16 > 0) ? (sn_s32)(7 - sub) : (sn_s32)sub;
        return (sn_s32)(SN_PARTIAL_DIST16(h, sub) + 8);
    }
    if (h == 8) {
        if (out_rot) *out_rot = tmp_rot[0];
        h = dispatch_probe16(ctx, (sn_s16)(p16 - d16), s16, f8, tmp_rot, kind);
        if (h == 8) {
            if (out_rot) *out_rot = tmp_rot[0];
            h = dispatch_probe16(ctx, (sn_s16)(p16 - (d16 << 1)), s16, f8, tmp_rot, kind);
            if (h == 8) {
                if (out_rot) *out_rot = tmp_rot[0];
                return (d16 > 0) ? (sn_s32)(-17 - sub) : (sn_s32)(sub - 24);
            }
            if (h == 0) return (d16 > 0) ? (sn_s32)(-9 - sub) : (sn_s32)(sub - 16);
            if (out_rot) *out_rot = tmp_rot[0];
            return (sn_s32)(SN_PARTIAL_DIST16(h, sub) - 16);
        }
        if (h == 0) return (d16 > 0) ? (sn_s32)(-1 - sub) : (sn_s32)(sub - 8);
        if (out_rot) *out_rot = tmp_rot[0];
        return (sn_s32)(SN_PARTIAL_DIST16(h, sub) - 8);
    }
    if (out_rot) *out_rot = tmp_rot[0];
    return (sn_s32)SN_PARTIAL_DIST16(h, sub);
}

#define SN_DUAL_PICK_AND_NORM(ctx, d1, r1, v1, d2, r2, v2, grav_inv, out_rot, out_other, res_d) do { \
    sn_u8 _rot; \
    if ((d1) < (d2)) { \
        (ctx)->last_rot_valid = (v1); \
        (ctx)->last_other_dist = (sn_s32)(d2); \
        _rot = (r1); \
        if (out_other) *(out_other) = (sn_s32)(d2); \
        (res_d) = (sn_s32)(d1); \
    } else { \
        (ctx)->last_rot_valid = (v2); \
        (ctx)->last_other_dist = (sn_s32)(d1); \
        _rot = (r2); \
        if (out_other) *(out_other) = (sn_s32)(d1); \
        (res_d) = (sn_s32)(d2); \
    } \
    if ((_rot & 1u) != 0u) _rot = 0u; \
    else if (grav_inv) _rot = (sn_u8)((0x80u - (sn_u16)_rot) & 0xFFu); \
    if (out_rot) *(out_rot) = _rot; \
} while (0)

sn_s32 sn_player_sensor_left(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_s16 x = (sn_s16)((p->qWorldX >> 8) - 2 - (sn_s32)p->offX);
    sn_s16 y = (sn_s16)(p->qWorldY >> 8);
    sn_u8  flags = (sn_u8)(p->layer | ((p->qSpeedAirY <= 0x2FF) ? 0x80u : 0u));
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && SN_ASM_TERRAIN
    if (p->offY == 0) {
        sn_u8 rot1[1];
        sn_s16 d1;
        rot1[0] = 0u;
        d1 = ngpc_raycast_3tile_x_rot(ctx, x, y, (sn_u16)flags, -8, rot1);
        if (out_rot) *out_rot = rot1[0];
        if (out_other) *out_other = (sn_s32)d1;
        return (sn_s32)d1;
    }
    return (sn_s32)ngpc_dual_raycast_x_rot(
        ctx, x, (sn_s16)(y - (sn_s16)p->offY), (sn_s16)(y + (sn_s16)p->offY),
        (sn_u16)flags, -8, out_rot, out_other
    );
#else
    sn_u8 rots[2];
    sn_u8 v1, v2;
    sn_s16 d1, d2;
    rots[0] = 0u;
    rots[1] = 0u;
    d1 = raycast_3tile_x_rot(ctx, x, (sn_s16)(y - (sn_s16)p->offY), flags, -8, &rots[0]);
    v1 = ctx->last_rot_valid;
    if (p->offY == 0) {
        if (out_rot) *out_rot = rots[0];
        if (out_other) *out_other = (sn_s32)d1;
        return (sn_s32)d1;
    }
    d2 = raycast_3tile_x_rot(ctx, x, (sn_s16)(y + (sn_s16)p->offY), flags, -8, &rots[1]);
    v2 = ctx->last_rot_valid;
    if (d1 < d2) {
        ctx->last_rot_valid = v1;
        if (out_rot) *out_rot = rots[0];
        if (out_other) *out_other = (sn_s32)d2;
        return (sn_s32)d1;
    }
    ctx->last_rot_valid = v2;
    if (out_rot) *out_rot = rots[1];
    if (out_other) *out_other = (sn_s32)d1;
    return (sn_s32)d2;
#endif
}

sn_s32 sn_player_sensor_right(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_s16 x = (sn_s16)((p->qWorldX >> 8) + 2 + (sn_s32)p->offX);
    sn_s16 y = (sn_s16)(p->qWorldY >> 8);
    sn_u8  flags = (sn_u8)(p->layer | ((p->qSpeedAirY <= 0x2FF) ? 0x80u : 0u));
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && SN_ASM_TERRAIN
    if (p->offY == 0) {
        sn_u8 rot1[1];
        sn_s16 d1;
        rot1[0] = 0u;
        d1 = ngpc_raycast_3tile_x_rot(ctx, x, y, (sn_u16)flags, 8, rot1);
        if (out_rot) *out_rot = rot1[0];
        if (out_other) *out_other = (sn_s32)d1;
        return (sn_s32)d1;
    }
    return (sn_s32)ngpc_dual_raycast_x_rot(
        ctx, x, (sn_s16)(y - (sn_s16)p->offY), (sn_s16)(y + (sn_s16)p->offY),
        (sn_u16)flags, 8, out_rot, out_other
    );
#else
    sn_u8 rots[2];
    sn_u8 v1, v2;
    sn_s16 d1, d2;
    rots[0] = 0u;
    rots[1] = 0u;
    d1 = raycast_3tile_x_rot(ctx, x, (sn_s16)(y - (sn_s16)p->offY), flags, 8, &rots[0]);
    v1 = ctx->last_rot_valid;
    if (p->offY == 0) {
        if (out_rot) *out_rot = rots[0];
        if (out_other) *out_other = (sn_s32)d1;
        return (sn_s32)d1;
    }
    d2 = raycast_3tile_x_rot(ctx, x, (sn_s16)(y + (sn_s16)p->offY), flags, 8, &rots[1]);
    v2 = ctx->last_rot_valid;
    if (d1 < d2) {
        ctx->last_rot_valid = v1;
        if (out_rot) *out_rot = rots[0];
        if (out_other) *out_other = (sn_s32)d2;
        return (sn_s32)d1;
    }
    ctx->last_rot_valid = v2;
    if (out_rot) *out_rot = rots[1];
    if (out_other) *out_other = (sn_s32)d1;
    return (sn_s32)d2;
#endif
}

sn_s32 sn_player_sensor_ceil(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_s16 x = (sn_s16)(p->qWorldX >> 8);
    sn_s16 y = (sn_s16)((p->qWorldY >> 8) - (sn_s32)p->offY);
    sn_u8  flags = (sn_u8)(p->layer | ((p->qSpeedAirY <= 0x2FF) ? 0x80u : 0u));
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && SN_ASM_TERRAIN
    return (sn_s32)ngpc_dual_raycast_y_rot(
        ctx, y, (sn_s16)(x - 2 - (sn_s16)p->offX), (sn_s16)(x + 2 + (sn_s16)p->offX),
        (sn_u16)flags, -8, out_rot, out_other
    );
#else
    sn_u8 rots[2];
    sn_u8 v1, v2;
    sn_s16 d1, d2;
    rots[0] = 0u;
    rots[1] = 0u;
    d1 = raycast_3tile_y_rot(ctx, y, (sn_s16)(x - 2 - (sn_s16)p->offX), flags, -8, &rots[0]);
    v1 = ctx->last_rot_valid;
    d2 = raycast_3tile_y_rot(ctx, y, (sn_s16)(x + 2 + (sn_s16)p->offX), flags, -8, &rots[1]);
    v2 = ctx->last_rot_valid;
    if (d1 < d2) {
        ctx->last_rot_valid = v1;
        if (out_rot) *out_rot = rots[0];
        if (out_other) *out_other = (sn_s32)d2;
        return (sn_s32)d1;
    }
    ctx->last_rot_valid = v2;
    if (out_rot) *out_rot = rots[1];
    if (out_other) *out_other = (sn_s32)d1;
    return (sn_s32)d2;
#endif
}

sn_s32 sn_player_sensor_floor(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_s16 x = (sn_s16)(p->qWorldX >> 8);
    sn_s16 y = (sn_s16)((p->qWorldY >> 8) + (sn_s32)p->offY);
    sn_u8  flags = (sn_u8)(p->layer | (sn_u8)(((sn_u16)p->qSpeedAirY >> 8) & 0x80u));
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && SN_ASM_TERRAIN
    return (sn_s32)ngpc_dual_raycast_y_rot(
        ctx, y, (sn_s16)(x - 2 - (sn_s16)p->offX), (sn_s16)(x + 2 + (sn_s16)p->offX),
        (sn_u16)flags, 8, out_rot, out_other
    );
#else
    sn_u8 rots[2];
    sn_u8 v1, v2;
    sn_s16 d1, d2;
    rots[0] = 0u;
    rots[1] = 0u;
    d1 = raycast_3tile_y_rot(ctx, y, (sn_s16)(x - 2 - (sn_s16)p->offX), flags, 8, &rots[0]);
    v1 = ctx->last_rot_valid;
    d2 = raycast_3tile_y_rot(ctx, y, (sn_s16)(x + 2 + (sn_s16)p->offX), flags, 8, &rots[1]);
    v2 = ctx->last_rot_valid;
    if (d1 < d2) {
        ctx->last_rot_valid = v1;
        if (out_rot) *out_rot = rots[0];
        if (out_other) *out_other = (sn_s32)d2;
        return (sn_s32)d1;
    }
    ctx->last_rot_valid = v2;
    if (out_rot) *out_rot = rots[1];
    if (out_other) *out_other = (sn_s32)d1;
    return (sn_s32)d2;
#endif
}

sn_s32 sn_player_probe_left(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_s16 x = (sn_s16)((p->qWorldX >> 8) - 2 - (sn_s32)p->offX);
    sn_s16 y = (sn_s16)(p->qWorldY >> 8);
    sn_u8  flags = (sn_u8)(p->layer | ((!grav_inv && p->qSpeedAirY <= 0x2FF) ? 0x80u : 0u));
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && SN_ASM_TERRAIN
    sn_u8 rot1[1];
    sn_s16 d;
    sn_u8 r;
    rot1[0] = 0u;
    if (p->offY == 0) {
        d = ngpc_raycast_3tile_x_rot(ctx, x, y, (sn_u16)flags, -8, rot1);
        if (out_other) *out_other = (sn_s32)d;
    } else {
        d = ngpc_dual_raycast_x_rot(ctx, x, (sn_s16)(y - (sn_s16)p->offY), (sn_s16)(y + (sn_s16)p->offY),
                                    (sn_u16)flags, -8, rot1, out_other);
    }
    r = rot1[0];
    if ((r & 1u) != 0u) r = 0u;
    else if (grav_inv) r = (sn_u8)((0x80u - (sn_u16)r) & 0xFFu);
    if (out_rot) *out_rot = r;
    return (sn_s32)d;
#else
    sn_u8 rots[2];
    sn_u8 v1, v2;
    sn_s16 d1, d2;
    sn_s32 res;
    rots[0] = 0u;
    rots[1] = 0u;
    d1 = raycast_3tile_x_rot(ctx, x, (sn_s16)(y - (sn_s16)p->offY), flags, -8, &rots[0]);
    v1 = ctx->last_rot_valid;
    if (p->offY == 0) {
        sn_u8 r = rots[0];
        if ((r & 1u) != 0u) r = 0u;
        else if (grav_inv) r = (sn_u8)((0x80u - (sn_u16)r) & 0xFFu);
        if (out_rot) *out_rot = r;
        if (out_other) *out_other = (sn_s32)d1;
        return (sn_s32)d1;
    }
    d2 = raycast_3tile_x_rot(ctx, x, (sn_s16)(y + (sn_s16)p->offY), flags, -8, &rots[1]);
    v2 = ctx->last_rot_valid;
    SN_DUAL_PICK_AND_NORM(ctx, d1, rots[0], v1, d2, rots[1], v2, grav_inv, out_rot, out_other, res);
    return res;
#endif
}

sn_s32 sn_player_probe_right(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_s16 x = (sn_s16)((p->qWorldX >> 8) + 2 + (sn_s32)p->offX);
    sn_s16 y = (sn_s16)(p->qWorldY >> 8);
    sn_u8  flags = (sn_u8)(p->layer | ((!grav_inv && p->qSpeedAirY <= 0x2FF) ? 0x80u : 0u));
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && SN_ASM_TERRAIN
    sn_u8 rot1[1];
    sn_s16 d;
    sn_u8 r;
    rot1[0] = 0u;
    if (p->offY == 0) {
        d = ngpc_raycast_3tile_x_rot(ctx, x, y, (sn_u16)flags, 8, rot1);
        if (out_other) *out_other = (sn_s32)d;
    } else {
        d = ngpc_dual_raycast_x_rot(ctx, x, (sn_s16)(y - (sn_s16)p->offY), (sn_s16)(y + (sn_s16)p->offY),
                                    (sn_u16)flags, 8, rot1, out_other);
    }
    r = rot1[0];
    if ((r & 1u) != 0u) r = 0u;
    else if (grav_inv) r = (sn_u8)((0x80u - (sn_u16)r) & 0xFFu);
    if (out_rot) *out_rot = r;
    return (sn_s32)d;
#else
    sn_u8 rots[2];
    sn_u8 v1, v2;
    sn_s16 d1, d2;
    sn_s32 res;
    rots[0] = 0u;
    rots[1] = 0u;
    d1 = raycast_3tile_x_rot(ctx, x, (sn_s16)(y - (sn_s16)p->offY), flags, 8, &rots[0]);
    v1 = ctx->last_rot_valid;
    if (p->offY == 0) {
        sn_u8 r = rots[0];
        if ((r & 1u) != 0u) r = 0u;
        else if (grav_inv) r = (sn_u8)((0x80u - (sn_u16)r) & 0xFFu);
        if (out_rot) *out_rot = r;
        if (out_other) *out_other = (sn_s32)d1;
        return (sn_s32)d1;
    }
    d2 = raycast_3tile_x_rot(ctx, x, (sn_s16)(y + (sn_s16)p->offY), flags, 8, &rots[1]);
    v2 = ctx->last_rot_valid;
    SN_DUAL_PICK_AND_NORM(ctx, d1, rots[0], v1, d2, rots[1], v2, grav_inv, out_rot, out_other, res);
    return res;
#endif
}

sn_s32 sn_player_probe_ceil(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_s16 x = (sn_s16)(p->qWorldX >> 8);
    sn_s16 y = (sn_s16)((p->qWorldY >> 8) - (sn_s32)p->offY);
    sn_u8  flags = (sn_u8)(p->layer | ((p->qSpeedAirY <= 0x2FF) ? 0x80u : 0u));
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && SN_ASM_TERRAIN
    sn_u8 rot1[1];
    sn_s16 d;
    sn_u8 r;
    rot1[0] = 0u;
    d = ngpc_dual_raycast_y_rot(ctx, y, (sn_s16)(x - 2 - (sn_s16)p->offX), (sn_s16)(x + 2 + (sn_s16)p->offX),
                                (sn_u16)flags, -8, rot1, out_other);
    r = rot1[0];
    if ((r & 1u) != 0u) r = 0u;
    else if (grav_inv) r = (sn_u8)((0x80u - (sn_u16)r) & 0xFFu);
    if (out_rot) *out_rot = r;
    return (sn_s32)d;
#else
    sn_u8 rots[2];
    sn_u8 v1, v2;
    sn_s16 d1, d2;
    sn_s32 res;
    rots[0] = 0u;
    rots[1] = 0u;
    d1 = raycast_3tile_y_rot(ctx, y, (sn_s16)(x - 2 - (sn_s16)p->offX), flags, -8, &rots[0]);
    v1 = ctx->last_rot_valid;
    d2 = raycast_3tile_y_rot(ctx, y, (sn_s16)(x + 2 + (sn_s16)p->offX), flags, -8, &rots[1]);
    v2 = ctx->last_rot_valid;
    SN_DUAL_PICK_AND_NORM(ctx, d1, rots[0], v1, d2, rots[1], v2, grav_inv, out_rot, out_other, res);
    return res;
#endif
}

sn_s32 sn_player_probe_floor(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_s16 x = (sn_s16)(p->qWorldX >> 8);
    sn_s16 y = (sn_s16)((p->qWorldY >> 8) + (sn_s32)p->offY);
    sn_u8  flags = (sn_u8)(p->layer | (sn_u8)(((sn_u16)p->qSpeedAirY >> 8) & 0x80u));
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && SN_ASM_TERRAIN
    sn_u8 rot1[1];
    sn_s16 d;
    sn_u8 r;
    rot1[0] = 0u;
    d = ngpc_dual_raycast_y_rot(ctx, y, (sn_s16)(x - 2 - (sn_s16)p->offX), (sn_s16)(x + 2 + (sn_s16)p->offX),
                                (sn_u16)flags, 8, rot1, out_other);
    r = rot1[0];
    if ((r & 1u) != 0u) r = 0u;
    else if (grav_inv) r = (sn_u8)((0x80u - (sn_u16)r) & 0xFFu);
    if (out_rot) *out_rot = r;
    return (sn_s32)d;
#else
    sn_u8 rots[2];
    sn_u8 v1, v2;
    sn_s16 d1, d2;
    sn_s32 res;
    rots[0] = 0u;
    rots[1] = 0u;
    d1 = raycast_3tile_y_rot(ctx, y, (sn_s16)(x - 2 - (sn_s16)p->offX), flags, 8, &rots[0]);
    v1 = ctx->last_rot_valid;
    d2 = raycast_3tile_y_rot(ctx, y, (sn_s16)(x + 2 + (sn_s16)p->offX), flags, 8, &rots[1]);
    v2 = ctx->last_rot_valid;
    SN_DUAL_PICK_AND_NORM(ctx, d1, rots[0], v1, d2, rots[1], v2, grav_inv, out_rot, out_other, res);
    return res;
#endif
}

sn_s32 sn_player_probe_up_grav(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other) {
    return grav_inv ? sn_player_probe_floor(ctx, p, grav_inv, out_rot, out_other)
                    : sn_player_probe_ceil(ctx, p, grav_inv, out_rot, out_other);
}

sn_s32 sn_player_probe_down_grav(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other) {
    return grav_inv ? sn_player_probe_ceil(ctx, p, grav_inv, out_rot, out_other)
                    : sn_player_probe_floor(ctx, p, grav_inv, out_rot, out_other);
}
