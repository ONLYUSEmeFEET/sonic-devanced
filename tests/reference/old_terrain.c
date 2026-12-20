#include "sn_terrain.h"

/*
 * Portable fixed-point SonicN / Sonic Advance 1 terrain collision engine.
 * Every branch matches retail sonicn.app (v1.0.14) VAs 0x1005FD58..0x10060A34.
 * Compiles cleanly for both x64 C11 (A/B verified) and NGPC TLCS-900/H C89.
 */

static sn_s32 clamp_coord(sn_s32 v, sn_u16 limit) {
    sn_s32 max_v = (sn_s32)limit - 1;
    if (v < 0) return 0;
    if (v > max_v) return max_v;
    return v;
}

static sn_s32 sign_ext4(sn_s32 nibble) {
    sn_s32 v = nibble & 0x0F;
    if (v & 8) v -= 16;
    return v;
}

/*
 * Fast O(1) division-by-12 helper for non-negative tile coordinates (0..2047).
 * Uses a 256-byte ROM quotient LUT for 0..255 plus repeated 240 (=20*12) folding
 * so every metatile lookup avoids ~350-cycle 32-bit C9H_divls on TLCS-900/H
 * while staying 100% bit-exact for P2 Oracle A/B parity.
 */
static const sn_u8 s_div12_lut256[256] = {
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

sn_u8 sn_fast_div12_q(sn_u16 v) {
    sn_u8 q = 0u;
    if (v >= 960u) { v = (sn_u16)(v - 960u); q = (sn_u8)(q + 80u); }
    if (v >= 480u) { v = (sn_u16)(v - 480u); q = (sn_u8)(q + 40u); }
    if (v >= 240u) { v = (sn_u16)(v - 240u); q = (sn_u8)(q + 20u); }
    if (v >= 240u) { v = (sn_u16)(v - 240u); q = (sn_u8)(q + 20u); }
    return (sn_u8)(q + s_div12_lut256[v]);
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
    sn_s32 meta_x = sn_div_cached(&ctx->cache_x, x >> 3, 12, (sn_s32 *)0);
    sn_s32 rem_x  = ctx->cache_x.last_rem;
    sn_s32 meta_y = sn_div_cached(&ctx->cache_y, y >> 3, 12, (sn_s32 *)0);
    sn_s32 rem_y  = ctx->cache_y.last_rem;
    const sn_u8 *grid = (layer & 1u) ? m->map_back : m->map_front;
    sn_u32 row_off = (sn_u32)((sn_u16)meta_y) * (sn_u32)m->level_w_meta;
    sn_u32 meta_id = (sn_u32)grid[row_off + (sn_u32)((sn_u16)meta_x)];
    sn_u32 sub_idx = (sn_u32)(((sn_u16)rem_y << 3) + ((sn_u16)rem_y << 2) + (sn_u16)rem_x);
    const sn_u16 *mt = m->metatiles + ((meta_id << 7) + (meta_id << 4));
    return mt[sub_idx];
}

static int tile_is_semisolid(const SnCollisionMap *m, sn_u32 tile_id) {
    sn_u16 word = m->flags[tile_id >> 3];
    sn_u32 shift = (tile_id & 7u) * 2u;
    return ((word >> shift) & 1u) != 0u;
}

sn_s32 sn_coll_height_x(SnTerrainCtx *ctx, sn_s32 x, sn_s32 y, sn_u32 flags) {
    const SnCollisionMap *m = ctx->map;
    sn_s32 cx = clamp_coord(x, m->px_width);
    sn_s32 cy = clamp_coord(y, m->px_height);
    sn_u16 tile = sn_coll_get_tile(ctx, cx, cy, flags & 1u);
    sn_u32 tile_id = (sn_u32)(tile & SN_TILE_MASK_ID);
    sn_s32 row = (tile & SN_TILE_FLAG_VFLIP) ? (7 - (cy & 7)) : (cy & 7);
    sn_s32 h = sign_ext4((sn_s32)m->height_map[tile_id * 8u + (sn_u32)row]);
    if (h == -8) h = 8;

    if ((flags & 0x80u) && tile_is_semisolid(m, tile_id)) {
        h = 0;
    }
    if ((tile & SN_TILE_FLAG_HFLIP) && h != 8 && h != 0) {
        h = (h > 0) ? (h - 8) : (h + 8);
    }
    return h;
}

sn_s32 sn_coll_height_y(SnTerrainCtx *ctx, sn_s32 y, sn_s32 x, sn_u32 flags) {
    const SnCollisionMap *m = ctx->map;
    sn_s32 cx = clamp_coord(x, m->px_width);
    sn_s32 cy = clamp_coord(y, m->px_height);
    sn_u16 tile = sn_coll_get_tile(ctx, cx, cy, flags & 1u);
    sn_u32 tile_id = (sn_u32)(tile & SN_TILE_MASK_ID);
    sn_s32 col = (tile & SN_TILE_FLAG_HFLIP) ? (7 - (cx & 7)) : (cx & 7);
    sn_s32 h = (sn_s32)m->height_map[tile_id * 8u + (sn_u32)col] >> 4;
    if (h == -8) h = 8;

    if ((flags & 0x80u) && tile_is_semisolid(m, tile_id)) {
        h = 0;
    }
    if ((tile & SN_TILE_FLAG_VFLIP) && h != 8 && h != 0) {
        h = (h > 0) ? (h - 8) : (h + 8);
    }
    return h;
}

sn_s32 sn_coll_height_x_rot(SnTerrainCtx *ctx, sn_s32 x, sn_s32 y, sn_u32 flags, sn_u8 *out_rot) {
    const SnCollisionMap *m = ctx->map;
    sn_s32 cx = clamp_coord(x, m->px_width);
    sn_s32 cy = clamp_coord(y, m->px_height);
    sn_u16 tile = sn_coll_get_tile(ctx, cx, cy, flags & 1u);
    sn_u32 tile_id = (sn_u32)(tile & SN_TILE_MASK_ID);
    sn_s32 row = (tile & SN_TILE_FLAG_VFLIP) ? (7 - (cy & 7)) : (cy & 7);
    sn_s32 h = sign_ext4((sn_s32)m->height_map[tile_id * 8u + (sn_u32)row]);
    sn_u8 rot;
    if (h == -8) h = 8;

    if ((flags & 0x80u) && tile_is_semisolid(m, tile_id)) {
        h = 0;
    }
    if ((tile & SN_TILE_FLAG_HFLIP) && h != 8 && h != 0) {
        h = (h > 0) ? (h - 8) : (h + 8);
    }

    rot = m->tile_rot[tile_id];
    if (tile & SN_TILE_FLAG_VFLIP) {
        rot = (sn_u8)((0x80u - (sn_u32)rot) & 0xFFu);
    }
    if ((tile & SN_TILE_FLAG_HFLIP) && h != 0) {
        rot = (sn_u8)((0u - (sn_u32)rot) & 0xFFu);
    }
    if (out_rot) *out_rot = rot;
    return h;
}

sn_s32 sn_coll_height_y_rot(SnTerrainCtx *ctx, sn_s32 y, sn_s32 x, sn_u32 flags, sn_u8 *out_rot) {
    const SnCollisionMap *m = ctx->map;
    sn_s32 cx = clamp_coord(x, m->px_width);
    sn_s32 cy = clamp_coord(y, m->px_height);
    sn_u16 tile = sn_coll_get_tile(ctx, cx, cy, flags & 1u);
    sn_u32 tile_id = (sn_u32)(tile & SN_TILE_MASK_ID);
    sn_s32 col = (tile & SN_TILE_FLAG_HFLIP) ? (7 - (cx & 7)) : (cx & 7);
    sn_s32 h = (sn_s32)m->height_map[tile_id * 8u + (sn_u32)col] >> 4;
    sn_u8 rot;
    if (h == -8) h = 8;

    if ((flags & 0x80u) && tile_is_semisolid(m, tile_id)) {
        h = 0;
    }
    if ((tile & SN_TILE_FLAG_VFLIP) && h != 8 && h != 0) {
        h = (h > 0) ? (h - 8) : (h + 8);
    }

    rot = m->tile_rot[tile_id];
    if (tile & SN_TILE_FLAG_HFLIP) {
        rot = (sn_u8)((0u - (sn_u32)rot) & 0xFFu);
    }
    if ((tile & SN_TILE_FLAG_VFLIP) && h != 0) {
        rot = (sn_u8)((0x80u - (sn_u32)rot) & 0xFFu);
    }
    if (out_rot) *out_rot = rot;
    return h;
}

static sn_s32 dispatch_probe(SnTerrainCtx *ctx, sn_s32 a, sn_s32 b, sn_u32 flags,
                             sn_u8 *out_rot, SnProbeKind kind) {
    switch (kind) {
        case SN_PROBE_HEIGHT_X:     return sn_coll_height_x(ctx, a, b, flags);
        case SN_PROBE_HEIGHT_Y:     return sn_coll_height_y(ctx, a, b, flags);
        case SN_PROBE_HEIGHT_X_ROT: return sn_coll_height_x_rot(ctx, a, b, flags, out_rot);
        case SN_PROBE_HEIGHT_Y_ROT: return sn_coll_height_y_rot(ctx, a, b, flags, out_rot);
        default: return 0;
    }
}

static sn_s32 partial_tile_dist(sn_s32 h, sn_s32 primary) {
    sn_s32 sub = primary & 7;
    if (h > 0) return (h - 1) - sub;
    return h + sub;
}

sn_s32 sn_coll_probe_1tile(SnTerrainCtx *ctx, sn_s32 primary, sn_s32 secondary,
                           sn_u32 flags, sn_s32 dir, SnProbeKind kind) {
    sn_s32 h = dispatch_probe(ctx, primary, secondary, flags, (sn_u8 *)0, kind);
    sn_s32 sub = primary & 7;
    if (h == 0) {
        return (dir > 0) ? (8 - sub) : (sub + 1);
    }
    if (h == 8) {
        return (dir > 0) ? (-1 - sub) : (sub - 8);
    }
    return partial_tile_dist(h, primary);
}

static void write_rot_opt(sn_u8 *out_rot, sn_u8 val) {
    if (out_rot) {
        *out_rot = val;
    }
}

sn_s32 sn_coll_probe_1tile_rot(SnTerrainCtx *ctx, sn_s32 primary, sn_s32 secondary,
                               sn_u32 flags, sn_s32 dir, sn_u8 *out_rot, SnProbeKind kind) {
    sn_u8 tmp_rot[1];
    sn_s32 h;
    sn_s32 sub;
    tmp_rot[0] = 0u;
    h = dispatch_probe(ctx, primary, secondary, flags, tmp_rot, kind);
    sub = primary & 7;
    if (h == 0) {
        ctx->last_rot_valid = 0u;
        return (dir > 0) ? (8 - sub) : (sub + 1);
    }
    ctx->last_rot_valid = 1u;
    if (h == 8) {
        write_rot_opt(out_rot, tmp_rot[0]);
        return (dir > 0) ? (-1 - sub) : (sub - 8);
    }
    write_rot_opt(out_rot, tmp_rot[0]);
    return partial_tile_dist(h, primary);
}

sn_s32 sn_coll_raycast_3tile_rot(SnTerrainCtx *ctx, sn_s32 primary, sn_s32 secondary,
                                 sn_u32 flags, sn_s32 dir, sn_u8 *out_rot, SnProbeKind kind) {
    sn_u8 tmp_rot[1];
    sn_s32 sub = primary & 7;
    sn_s32 h;
    tmp_rot[0] = 0u;
    ctx->last_rot_valid = 1u;

    h = dispatch_probe(ctx, primary, secondary, flags, tmp_rot, kind);
    if (h == 0) {
        /* Step +dir (1 tile forward) */
        h = dispatch_probe(ctx, primary + dir, secondary, flags, tmp_rot, kind);
        if (h == 0) {
            /* Step +2*dir (2 tiles forward) */
            h = dispatch_probe(ctx, primary + dir * 2, secondary, flags, tmp_rot, kind);
            if (h == 0) {
                ctx->last_rot_valid = 0u;
                return (dir > 0) ? (24 - sub) : (sub + 17);
            }
            if (h == 8) {
                write_rot_opt(out_rot, tmp_rot[0]);
                return (dir > 0) ? (15 - sub) : (sub + 8);
            }
            write_rot_opt(out_rot, tmp_rot[0]);
            return partial_tile_dist(h, primary) + 16;
        }
        if (h == 8) {
            write_rot_opt(out_rot, tmp_rot[0]);
            return (dir > 0) ? (7 - sub) : sub;
        }
        write_rot_opt(out_rot, tmp_rot[0]);
        return partial_tile_dist(h, primary) + 8;
    }

    if (h == 8) {
        /* Solid tile: step backward -dir to find surface */
        write_rot_opt(out_rot, tmp_rot[0]);
        h = dispatch_probe(ctx, primary - dir, secondary, flags, tmp_rot, kind);
        if (h == 8) {
            write_rot_opt(out_rot, tmp_rot[0]);
            h = dispatch_probe(ctx, primary - dir * 2, secondary, flags, tmp_rot, kind);
            if (h == 8) {
                write_rot_opt(out_rot, tmp_rot[0]);
                return (dir > 0) ? (-17 - sub) : (sub - 24);
            }
            if (h == 0) {
                return (dir > 0) ? (-9 - sub) : (sub - 16);
            }
            write_rot_opt(out_rot, tmp_rot[0]);
            return partial_tile_dist(h, primary) - 16;
        }
        if (h == 0) {
            return (dir > 0) ? (-1 - sub) : (sub - 8);
        }
        write_rot_opt(out_rot, tmp_rot[0]);
        return partial_tile_dist(h, primary) - 8;
    }

    write_rot_opt(out_rot, tmp_rot[0]);
    return partial_tile_dist(h, primary);
}

static sn_s32 dual_sensor_pick(SnTerrainCtx *ctx, sn_s32 d1, sn_u8 rot1, sn_u8 v1,
                               sn_s32 d2, sn_u8 rot2, sn_u8 v2,
                               sn_u8 *out_rot, sn_s32 *out_other) {
    if (d1 < d2) {
        ctx->last_rot_valid = v1;
        if (out_rot)   *out_rot   = rot1;
        if (out_other) *out_other = d2;
        return d1;
    } else {
        ctx->last_rot_valid = v2;
        if (out_rot)   *out_rot   = rot2;
        if (out_other) *out_other = d1;
        return d2;
    }
}

sn_s32 sn_player_sensor_left(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_s32 x = (p->qWorldX >> 8) - 2 - (sn_s32)p->offX;
    sn_s32 y = (p->qWorldY >> 8);
    sn_u32 flags = (sn_u32)p->layer | ((p->qSpeedAirY <= 0x2FF) ? 0x80u : 0u);
    sn_u8 rots[2];
    sn_u8 v1, v2;
    sn_s32 d1, d2;
    rots[0] = 0u;
    rots[1] = 0u;
    d1 = sn_coll_raycast_3tile_rot(ctx, x, y - (sn_s32)p->offY, flags, -8, &rots[0], SN_PROBE_HEIGHT_X_ROT);
    v1 = ctx->last_rot_valid;
    d2 = sn_coll_raycast_3tile_rot(ctx, x, y + (sn_s32)p->offY, flags, -8, &rots[1], SN_PROBE_HEIGHT_X_ROT);
    v2 = ctx->last_rot_valid;
    return dual_sensor_pick(ctx, d1, rots[0], v1, d2, rots[1], v2, out_rot, out_other);
}

sn_s32 sn_player_sensor_right(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_s32 x = (p->qWorldX >> 8) + 2 + (sn_s32)p->offX;
    sn_s32 y = (p->qWorldY >> 8);
    sn_u32 flags = (sn_u32)p->layer | ((p->qSpeedAirY <= 0x2FF) ? 0x80u : 0u);
    sn_u8 rots[2];
    sn_u8 v1, v2;
    sn_s32 d1, d2;
    rots[0] = 0u;
    rots[1] = 0u;
    d1 = sn_coll_raycast_3tile_rot(ctx, x, y - (sn_s32)p->offY, flags, 8, &rots[0], SN_PROBE_HEIGHT_X_ROT);
    v1 = ctx->last_rot_valid;
    d2 = sn_coll_raycast_3tile_rot(ctx, x, y + (sn_s32)p->offY, flags, 8, &rots[1], SN_PROBE_HEIGHT_X_ROT);
    v2 = ctx->last_rot_valid;
    return dual_sensor_pick(ctx, d1, rots[0], v1, d2, rots[1], v2, out_rot, out_other);
}

sn_s32 sn_player_sensor_ceil(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_s32 x = (p->qWorldX >> 8);
    sn_s32 y = (p->qWorldY >> 8) - (sn_s32)p->offY;
    sn_u32 flags = (sn_u32)p->layer | ((p->qSpeedAirY <= 0x2FF) ? 0x80u : 0u);
    sn_u8 rots[2];
    sn_u8 v1, v2;
    sn_s32 d1, d2;
    rots[0] = 0u;
    rots[1] = 0u;
    d1 = sn_coll_raycast_3tile_rot(ctx, y, x - 2 - (sn_s32)p->offX, flags, -8, &rots[0], SN_PROBE_HEIGHT_Y_ROT);
    v1 = ctx->last_rot_valid;
    d2 = sn_coll_raycast_3tile_rot(ctx, y, x + 2 + (sn_s32)p->offX, flags, -8, &rots[1], SN_PROBE_HEIGHT_Y_ROT);
    v2 = ctx->last_rot_valid;
    return dual_sensor_pick(ctx, d1, rots[0], v1, d2, rots[1], v2, out_rot, out_other);
}

sn_s32 sn_player_sensor_floor(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_s32 x = (p->qWorldX >> 8);
    sn_s32 y = (p->qWorldY >> 8) + (sn_s32)p->offY;
    sn_u32 flags = (sn_u32)p->layer | (((sn_u32)(sn_u16)p->qSpeedAirY >> 8) & 0x80u);
    sn_u8 rots[2];
    sn_u8 v1, v2;
    sn_s32 d1, d2;
    rots[0] = 0u;
    rots[1] = 0u;
    d1 = sn_coll_raycast_3tile_rot(ctx, y, x - 2 - (sn_s32)p->offX, flags, 8, &rots[0], SN_PROBE_HEIGHT_Y_ROT);
    v1 = ctx->last_rot_valid;
    d2 = sn_coll_raycast_3tile_rot(ctx, y, x + 2 + (sn_s32)p->offX, flags, 8, &rots[1], SN_PROBE_HEIGHT_Y_ROT);
    v2 = ctx->last_rot_valid;
    return dual_sensor_pick(ctx, d1, rots[0], v1, d2, rots[1], v2, out_rot, out_other);
}

static void normalize_player_rot(sn_u8 *rot, int grav_inv) {
    if ((*rot & 1u) != 0u) {
        *rot = 0u;
    } else if (grav_inv) {
        *rot = (sn_u8)((0x80u - (sn_u32)(*rot)) & 0xFFu);
    }
}

sn_s32 sn_player_probe_left(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_u8 rot[1];
    sn_s32 d;
    rot[0] = 0u;
    d = sn_player_sensor_left(ctx, p, rot, out_other);
    normalize_player_rot(rot, grav_inv);
    if (out_rot) *out_rot = rot[0];
    return d;
}

sn_s32 sn_player_probe_right(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_u8 rot[1];
    sn_s32 d;
    rot[0] = 0u;
    d = sn_player_sensor_right(ctx, p, rot, out_other);
    normalize_player_rot(rot, grav_inv);
    if (out_rot) *out_rot = rot[0];
    return d;
}

sn_s32 sn_player_probe_ceil(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_u8 rot[1];
    sn_s32 d;
    rot[0] = 0u;
    d = sn_player_sensor_ceil(ctx, p, rot, out_other);
    normalize_player_rot(rot, grav_inv);
    if (out_rot) *out_rot = rot[0];
    return d;
}

sn_s32 sn_player_probe_floor(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other) {
    sn_u8 rot[1];
    sn_s32 d;
    rot[0] = 0u;
    d = sn_player_sensor_floor(ctx, p, rot, out_other);
    normalize_player_rot(rot, grav_inv);
    if (out_rot) *out_rot = rot[0];
    return d;
}

sn_s32 sn_player_probe_up_grav(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other) {
    return grav_inv ? sn_player_probe_floor(ctx, p, grav_inv, out_rot, out_other)
                    : sn_player_probe_ceil(ctx, p, grav_inv, out_rot, out_other);
}

sn_s32 sn_player_probe_down_grav(SnTerrainCtx *ctx, const SnPlayerProbeBox *p, int grav_inv, sn_u8 *out_rot, sn_s32 *out_other) {
    return grav_inv ? sn_player_probe_ceil(ctx, p, grav_inv, out_rot, out_other)
                    : sn_player_probe_floor(ctx, p, grav_inv, out_rot, out_other);
}
