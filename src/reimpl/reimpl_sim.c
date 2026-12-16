#include "sn_reimpl.h"
#include "../core/sn_terrain.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/*
 * Batch 2: SonicN / Sonic Advance 1 Core Terrain Collision Engine
 *
 * Bridges guest GameContext / Collision* memory directly to our portable
 * fixed-point src/core/sn_terrain.c implementation (shared with NGPC ROM).
 */

#define OFF_COLL_PTR   0x3E414u
#define OFF_DIVCACHE_X 0x3E418u
#define OFF_DIVCACHE_Y 0x3E424u

#define VA_HEIGHT_X     0x100602C8u
#define VA_HEIGHT_Y     0x1006044Cu
#define VA_HEIGHT_X_ROT 0x100605CCu
#define VA_HEIGHT_Y_ROT 0x100607ACu

typedef struct GuestCollMirror {
    uint32_t       coll_va;
    uint32_t       hmap_va;
    uint32_t       rot_va;
    uint32_t       meta_va;
    uint32_t       front_va;
    uint32_t       back_va;
    uint32_t       flags_va;
    sn_s8          height_map[1024 * 8];
    sn_u8          tile_rot[1024];
    sn_u16         metatiles[256 * 144];
    sn_u16         flags[1024 / 8];
    sn_u8         *map_front;
    sn_u8         *map_back;
    uint32_t       map_cap;
    SnCollisionMap map;
} GuestCollMirror;

static GuestCollMirror g_coll;
static SnAbState      *g_sim_ab = NULL;

static bool sync_guest_coll(ArmCpu *cpu, uint32_t game_ctx_va, SnTerrainCtx *out_ctx) {
    uint32_t coll_va = arm_r32(cpu, game_ctx_va + OFF_COLL_PTR);
    if (!coll_va) return false;

    uint32_t hmap_va  = arm_r32(cpu, coll_va + 0x00u);
    uint32_t rot_va   = arm_r32(cpu, coll_va + 0x04u);
    uint32_t meta_va  = arm_r32(cpu, coll_va + 0x08u);
    uint32_t front_va = arm_r32(cpu, coll_va + 0x0Cu);
    uint32_t back_va  = arm_r32(cpu, coll_va + 0x10u);
    uint32_t flags_va = arm_r32(cpu, coll_va + 0x14u);
    uint16_t lw       = arm_r16(cpu, coll_va + 0x18u);
    uint16_t lh       = arm_r16(cpu, coll_va + 0x1Au);
    uint16_t pw       = arm_r16(cpu, coll_va + 0x1Cu);
    uint16_t ph       = arm_r16(cpu, coll_va + 0x1Eu);

    if (coll_va != g_coll.coll_va || hmap_va != g_coll.hmap_va ||
        rot_va != g_coll.rot_va || meta_va != g_coll.meta_va ||
        front_va != g_coll.front_va || back_va != g_coll.back_va ||
        flags_va != g_coll.flags_va || lw != g_coll.map.level_w_meta ||
        lh != g_coll.map.level_h_meta || pw != g_coll.map.px_width ||
        ph != g_coll.map.px_height) {

        uint32_t map_bytes = (uint32_t)lw * (uint32_t)lh;
        if (map_bytes > g_coll.map_cap) {
            sn_u8 *nf = (sn_u8 *)calloc(map_bytes, 1);
            sn_u8 *nb = (sn_u8 *)calloc(map_bytes, 1);
            if (!nf || !nb) {
                free(nf);
                free(nb);
                return false;
            }
            free(g_coll.map_front);
            free(g_coll.map_back);
            g_coll.map_front = nf;
            g_coll.map_back  = nb;
            g_coll.map_cap   = map_bytes;
        }
        if (!g_coll.map_front || !g_coll.map_back) return false;

        arm_memcpy_from_guest(cpu, g_coll.height_map, hmap_va, sizeof(g_coll.height_map));
        arm_memcpy_from_guest(cpu, g_coll.tile_rot,   rot_va,  sizeof(g_coll.tile_rot));
        arm_memcpy_from_guest(cpu, g_coll.metatiles,  meta_va, sizeof(g_coll.metatiles));
        arm_memcpy_from_guest(cpu, g_coll.flags,      flags_va, sizeof(g_coll.flags));
        if (front_va && map_bytes > 0) arm_memcpy_from_guest(cpu, g_coll.map_front, front_va, map_bytes);
        else if (map_bytes > 0) memset(g_coll.map_front, 0, map_bytes);
        if (back_va  && map_bytes > 0) arm_memcpy_from_guest(cpu, g_coll.map_back,  back_va,  map_bytes);
        else if (map_bytes > 0) memset(g_coll.map_back, 0, map_bytes);

        g_coll.coll_va  = coll_va;
        g_coll.hmap_va  = hmap_va;
        g_coll.rot_va   = rot_va;
        g_coll.meta_va  = meta_va;
        g_coll.front_va = front_va;
        g_coll.back_va  = back_va;
        g_coll.flags_va = flags_va;

        g_coll.map.height_map   = g_coll.height_map;
        g_coll.map.tile_rot     = g_coll.tile_rot;
        g_coll.map.metatiles    = g_coll.metatiles;
        g_coll.map.map_front    = g_coll.map_front;
        g_coll.map.map_back     = g_coll.map_back;
        g_coll.map.flags        = g_coll.flags;
        g_coll.map.level_w_meta = lw;
        g_coll.map.level_h_meta = lh;
        g_coll.map.px_width     = pw;
        g_coll.map.px_height    = ph;
    }

    out_ctx->map = &g_coll.map;
    out_ctx->cache_x.last_in   = (sn_s32)arm_r32(cpu, game_ctx_va + OFF_DIVCACHE_X + 0u);
    out_ctx->cache_x.last_quot = (sn_s32)arm_r32(cpu, game_ctx_va + OFF_DIVCACHE_X + 4u);
    out_ctx->cache_x.last_rem  = (sn_s32)arm_r32(cpu, game_ctx_va + OFF_DIVCACHE_X + 8u);
    out_ctx->cache_y.last_in   = (sn_s32)arm_r32(cpu, game_ctx_va + OFF_DIVCACHE_Y + 0u);
    out_ctx->cache_y.last_quot = (sn_s32)arm_r32(cpu, game_ctx_va + OFF_DIVCACHE_Y + 4u);
    out_ctx->cache_y.last_rem  = (sn_s32)arm_r32(cpu, game_ctx_va + OFF_DIVCACHE_Y + 8u);
    return true;
}

static void writeback_caches(ArmCpu *cpu, uint32_t game_ctx_va, const SnTerrainCtx *ctx) {
    arm_w32(cpu, game_ctx_va + OFF_DIVCACHE_X + 0u, (uint32_t)ctx->cache_x.last_in);
    arm_w32(cpu, game_ctx_va + OFF_DIVCACHE_X + 4u, (uint32_t)ctx->cache_x.last_quot);
    arm_w32(cpu, game_ctx_va + OFF_DIVCACHE_X + 8u, (uint32_t)ctx->cache_x.last_rem);
    arm_w32(cpu, game_ctx_va + OFF_DIVCACHE_Y + 0u, (uint32_t)ctx->cache_y.last_in);
    arm_w32(cpu, game_ctx_va + OFF_DIVCACHE_Y + 4u, (uint32_t)ctx->cache_y.last_quot);
    arm_w32(cpu, game_ctx_va + OFF_DIVCACHE_Y + 8u, (uint32_t)ctx->cache_y.last_rem);
}

static bool probe_va_to_kind(uint32_t fn_va, SnProbeKind *out_kind) {
    switch (fn_va) {
        case VA_HEIGHT_X:     *out_kind = SN_PROBE_HEIGHT_X;     return true;
        case VA_HEIGHT_Y:     *out_kind = SN_PROBE_HEIGHT_Y;     return true;
        case VA_HEIGHT_X_ROT: *out_kind = SN_PROBE_HEIGHT_X_ROT; return true;
        case VA_HEIGHT_Y_ROT: *out_kind = SN_PROBE_HEIGHT_Y_ROT; return true;
        default: return false;
    }
}

/*
 * @va 0x1005FD58
 * @name sn_div12_cache_x
 * @status ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x1005FFA4 (abi_wrapper_calls=0)
 */
static bool reimpl_div12_cache_x(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va; (void)user;
    uint32_t ctx_va = cpu->r[0];
    sn_s32 val = (sn_s32)cpu->r[1];
    sn_s32 div = (sn_s32)cpu->r[2];
    uint32_t rem_va = cpu->r[3];

    SnDiv12Cache c;
    c.last_in   = (sn_s32)arm_r32(cpu, ctx_va + OFF_DIVCACHE_X + 0u);
    c.last_quot = (sn_s32)arm_r32(cpu, ctx_va + OFF_DIVCACHE_X + 4u);
    c.last_rem  = (sn_s32)arm_r32(cpu, ctx_va + OFF_DIVCACHE_X + 8u);
    sn_s32 rem = 0;
    sn_s32 q = sn_div_cached(&c, val, div, &rem);
    arm_w32(cpu, ctx_va + OFF_DIVCACHE_X + 0u, (uint32_t)c.last_in);
    arm_w32(cpu, ctx_va + OFF_DIVCACHE_X + 4u, (uint32_t)c.last_quot);
    arm_w32(cpu, ctx_va + OFF_DIVCACHE_X + 8u, (uint32_t)c.last_rem);
    if (rem_va) arm_w32(cpu, rem_va, (uint32_t)rem);
    cpu->r[0] = (uint32_t)q;
    return true;
}

/*
 * @va 0x1005FDBC
 * @name sn_div12_cache_y
 * @status ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x1005FFA4 (abi_wrapper_calls=0)
 */
static bool reimpl_div12_cache_y(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va; (void)user;
    uint32_t ctx_va = cpu->r[0];
    sn_s32 val = (sn_s32)cpu->r[1];
    sn_s32 div = (sn_s32)cpu->r[2];
    uint32_t rem_va = cpu->r[3];

    SnDiv12Cache c;
    c.last_in   = (sn_s32)arm_r32(cpu, ctx_va + OFF_DIVCACHE_Y + 0u);
    c.last_quot = (sn_s32)arm_r32(cpu, ctx_va + OFF_DIVCACHE_Y + 4u);
    c.last_rem  = (sn_s32)arm_r32(cpu, ctx_va + OFF_DIVCACHE_Y + 8u);
    sn_s32 rem = 0;
    sn_s32 q = sn_div_cached(&c, val, div, &rem);
    arm_w32(cpu, ctx_va + OFF_DIVCACHE_Y + 0u, (uint32_t)c.last_in);
    arm_w32(cpu, ctx_va + OFF_DIVCACHE_Y + 4u, (uint32_t)c.last_quot);
    arm_w32(cpu, ctx_va + OFF_DIVCACHE_Y + 8u, (uint32_t)c.last_rem);
    if (rem_va) arm_w32(cpu, rem_va, (uint32_t)rem);
    cpu->r[0] = (uint32_t)q;
    return true;
}

/*
 * @va 0x1005FE20
 * @name sn_div12_caches_clear
 * @status ORACLE_AB_PASS replays=1 calls=1
 */
static bool reimpl_div12_caches_clear(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va; (void)user;
    uint32_t ctx_va = cpu->r[0];
    SnTerrainCtx tctx;
    memset(&tctx, 0, sizeof(tctx));
    sn_div12_caches_clear(&tctx);
    writeback_caches(cpu, ctx_va, &tctx);
    return true;
}

/*
 * @va 0x10060984
 * @name sn_coll_get_tile
 * @status ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x1005FFA4 (abi_wrapper_calls=0)
 */
static bool reimpl_coll_get_tile(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va; (void)user;
    uint32_t ctx_va = cpu->r[0];
    sn_s32 x = (sn_s32)cpu->r[1];
    sn_s32 y = (sn_s32)cpu->r[2];
    sn_u32 layer = cpu->r[3];
    SnTerrainCtx tctx;
    if (!sync_guest_coll(cpu, ctx_va, &tctx)) return false;
    sn_u16 tile = sn_coll_get_tile(&tctx, x, y, layer);
    writeback_caches(cpu, ctx_va, &tctx);
    cpu->r[0] = (uint32_t)tile;
    return true;
}

/*
 * @va 0x100602C8
 * @name sn_coll_height_x
 * @status PENDING_AB
 */
static bool reimpl_coll_height_x(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va; (void)user;
    uint32_t ctx_va = cpu->r[0];
    SnTerrainCtx tctx;
    if (!sync_guest_coll(cpu, ctx_va, &tctx)) return false;
    sn_s32 h = sn_coll_height_x(&tctx, (sn_s32)cpu->r[1], (sn_s32)cpu->r[2], cpu->r[3]);
    writeback_caches(cpu, ctx_va, &tctx);
    cpu->r[0] = (uint32_t)h;
    return true;
}

/*
 * @va 0x1006044C
 * @name sn_coll_height_y
 * @status PENDING_AB
 */
static bool reimpl_coll_height_y(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va; (void)user;
    uint32_t ctx_va = cpu->r[0];
    SnTerrainCtx tctx;
    if (!sync_guest_coll(cpu, ctx_va, &tctx)) return false;
    sn_s32 h = sn_coll_height_y(&tctx, (sn_s32)cpu->r[1], (sn_s32)cpu->r[2], cpu->r[3]);
    writeback_caches(cpu, ctx_va, &tctx);
    cpu->r[0] = (uint32_t)h;
    return true;
}

/*
 * @va 0x100605CC
 * @name sn_coll_height_x_rot
 * @status ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x1005FFA4 (abi_wrapper_calls=0)
 */
static bool reimpl_coll_height_x_rot(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va; (void)user;
    uint32_t ctx_va = cpu->r[0];
    uint32_t rot_va = arm_r32(cpu, cpu->r[13]); /* 5th arg on stack */
    SnTerrainCtx tctx;
    if (!sync_guest_coll(cpu, ctx_va, &tctx)) return false;
    sn_u8 rot = 0;
    sn_s32 h = sn_coll_height_x_rot(&tctx, (sn_s32)cpu->r[1], (sn_s32)cpu->r[2], cpu->r[3], &rot);
    writeback_caches(cpu, ctx_va, &tctx);
    if (rot_va) arm_w8(cpu, rot_va, rot);
    cpu->r[0] = (uint32_t)h;
    return true;
}

/*
 * @va 0x100607AC
 * @name sn_coll_height_y_rot
 * @status ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x1005FFA4 (abi_wrapper_calls=0)
 */
static bool reimpl_coll_height_y_rot(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va; (void)user;
    uint32_t ctx_va = cpu->r[0];
    uint32_t rot_va = arm_r32(cpu, cpu->r[13]); /* 5th arg on stack */
    SnTerrainCtx tctx;
    if (!sync_guest_coll(cpu, ctx_va, &tctx)) return false;
    sn_u8 rot = 0;
    sn_s32 h = sn_coll_height_y_rot(&tctx, (sn_s32)cpu->r[1], (sn_s32)cpu->r[2], cpu->r[3], &rot);
    writeback_caches(cpu, ctx_va, &tctx);
    if (rot_va) arm_w8(cpu, rot_va, rot);
    cpu->r[0] = (uint32_t)h;
    return true;
}

/*
 * @va 0x1005FE74
 * @name sn_coll_probe_1tile
 * @status PENDING_AB
 */
static bool reimpl_coll_probe_1tile(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va; (void)user;
    uint32_t ctx_va  = cpu->r[0];
    sn_s32   primary = (sn_s32)cpu->r[1];
    sn_s32   sec     = (sn_s32)cpu->r[2];
    sn_u32   flags   = cpu->r[3];
    sn_s32   dir     = (sn_s32)arm_r32(cpu, cpu->r[13] + 0u);
    uint32_t fn_va   = arm_r32(cpu, cpu->r[13] + 4u);
    SnProbeKind kind;
    SnTerrainCtx tctx;
    if (!probe_va_to_kind(fn_va, &kind) || !sync_guest_coll(cpu, ctx_va, &tctx)) return false;
    sn_s32 res = sn_coll_probe_1tile(&tctx, primary, sec, flags, dir, kind);
    writeback_caches(cpu, ctx_va, &tctx);
    cpu->r[0] = (uint32_t)res;
    return true;
}

/*
 * @va 0x1005FEF4
 * @name sn_coll_probe_1tile_rot
 * @status ORACLE_AB_PASS replays=1 calls=25
 */
static bool reimpl_coll_probe_1tile_rot(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va; (void)user;
    uint32_t ctx_va  = cpu->r[0];
    sn_s32   primary = (sn_s32)cpu->r[1];
    sn_s32   sec     = (sn_s32)cpu->r[2];
    sn_u32   flags   = cpu->r[3];
    sn_s32   dir     = (sn_s32)arm_r32(cpu, cpu->r[13] + 0u);
    uint32_t rot_va  = arm_r32(cpu, cpu->r[13] + 4u);
    uint32_t fn_va   = arm_r32(cpu, cpu->r[13] + 8u);
    SnProbeKind kind;
    SnTerrainCtx tctx;
    if (!probe_va_to_kind(fn_va, &kind) || !sync_guest_coll(cpu, ctx_va, &tctx)) return false;
    sn_u8 rot = rot_va ? arm_r8(cpu, rot_va) : 0u;
    sn_s32 res = sn_coll_probe_1tile_rot(&tctx, primary, sec, flags, dir, &rot, kind);
    writeback_caches(cpu, ctx_va, &tctx);
    if (rot_va && tctx.last_rot_valid) arm_w8(cpu, rot_va, rot);
    cpu->r[0] = (uint32_t)res;
    return true;
}

/*
 * @va 0x1005FFA4
 * @name sn_coll_raycast_3tile_rot
 * @status ORACLE_AB_PASS replays=1 calls=1942
 */
static bool reimpl_coll_raycast_3tile_rot(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va; (void)user;
    uint32_t ctx_va  = cpu->r[0];
    sn_s32   primary = (sn_s32)cpu->r[1];
    sn_s32   sec     = (sn_s32)cpu->r[2];
    sn_u32   flags   = cpu->r[3];
    sn_s32   dir     = (sn_s32)arm_r32(cpu, cpu->r[13] + 0u);
    uint32_t rot_va  = arm_r32(cpu, cpu->r[13] + 4u);
    uint32_t fn_va   = arm_r32(cpu, cpu->r[13] + 8u);
    SnProbeKind kind;
    SnTerrainCtx tctx;
    if (!probe_va_to_kind(fn_va, &kind) || !sync_guest_coll(cpu, ctx_va, &tctx)) return false;
    sn_u8 rot = rot_va ? arm_r8(cpu, rot_va) : 0u;
    sn_s32 res = sn_coll_raycast_3tile_rot(&tctx, primary, sec, flags, dir, &rot, kind);
    writeback_caches(cpu, ctx_va, &tctx);
    if (rot_va && tctx.last_rot_valid) arm_w8(cpu, rot_va, rot);
    cpu->r[0] = (uint32_t)res;
    return true;
}

static void read_player_box(ArmCpu *cpu, uint32_t player_va, SnPlayerProbeBox *out_p) {
    out_p->qWorldX    = (sn_s32)arm_r32(cpu, player_va + 0x00u);
    out_p->qWorldY    = (sn_s32)arm_r32(cpu, player_va + 0x04u);
    out_p->qSpeedAirY = (sn_s16)arm_r16(cpu, player_va + 0x0Au);
    out_p->offX       = (sn_s8)arm_r8(cpu, player_va + 0x0Eu);
    out_p->offY       = (sn_s8)arm_r8(cpu, player_va + 0x0Fu);
    out_p->layer      = (sn_u8)arm_r8(cpu, player_va + 0x27u);
}

#define OFF_STAGE_FLAGS 0x3F580u

#define DEF_PLAYER_SENSOR_HOOK(VA_HEX, NAME, CORE_FN, HAS_GRAV)                           \
static bool reimpl_##NAME(ArmCpu *cpu, uint32_t va, void *user) {                         \
    (void)va; (void)user;                                                                 \
    uint32_t ctx_va   = cpu->r[0];                                                        \
    uint32_t p_va     = cpu->r[1];                                                        \
    uint32_t rot_va   = cpu->r[2];                                                        \
    uint32_t other_va = cpu->r[3];                                                        \
    SnTerrainCtx tctx;                                                                    \
    if (!sync_guest_coll(cpu, ctx_va, &tctx)) return false;                               \
    SnPlayerProbeBox p;                                                                   \
    read_player_box(cpu, p_va, &p);                                                       \
    sn_u8 rot = rot_va ? arm_r8(cpu, rot_va) : 0u;                                        \
    sn_s32 other = 0;                                                                     \
    sn_s32 res;                                                                           \
    if (HAS_GRAV) {                                                                       \
        int grav_inv = (arm_r8(cpu, ctx_va + OFF_STAGE_FLAGS) & 0x80u) != 0u;             \
        res = CORE_FN(&tctx, &p, grav_inv, &rot, &other);                                 \
    } else {                                                                              \
        res = CORE_FN(&tctx, &p, 0, &rot, &other);                                        \
    }                                                                                     \
    writeback_caches(cpu, ctx_va, &tctx);                                                 \
    if (rot_va) {                                                                         \
        arm_w8(cpu, rot_va, rot);                                                         \
        if (!tctx.last_rot_valid && g_sim_ab && g_sim_ab->in_verify &&                    \
            g_sim_ab->ignore_uninit_byte_va == 0u) {                                      \
            g_sim_ab->ignore_uninit_byte_va = rot_va;                                     \
        }                                                                                 \
    }                                                                                     \
    if (other_va) arm_w32(cpu, other_va, (uint32_t)other);                                \
    cpu->r[0] = (uint32_t)res;                                                            \
    return true;                                                                          \
}

static sn_s32 wrap_sensor_left(SnTerrainCtx *c, const SnPlayerProbeBox *p, int g, sn_u8 *r, sn_s32 *o)  { (void)g; return sn_player_sensor_left(c, p, r, o); }
static sn_s32 wrap_sensor_right(SnTerrainCtx *c, const SnPlayerProbeBox *p, int g, sn_u8 *r, sn_s32 *o) { (void)g; return sn_player_sensor_right(c, p, r, o); }
static sn_s32 wrap_sensor_ceil(SnTerrainCtx *c, const SnPlayerProbeBox *p, int g, sn_u8 *r, sn_s32 *o)  { (void)g; return sn_player_sensor_ceil(c, p, r, o); }
static sn_s32 wrap_sensor_floor(SnTerrainCtx *c, const SnPlayerProbeBox *p, int g, sn_u8 *r, sn_s32 *o) { (void)g; return sn_player_sensor_floor(c, p, r, o); }

/*
 * @va 0x100B7400
 * @name sn_player_probe_up_grav
 * @status ORACLE_AB_PASS replays=1 calls=83
 */
DEF_PLAYER_SENSOR_HOOK(0x100B7400, player_probe_up_grav,   sn_player_probe_up_grav,   1)

/*
 * @va 0x100B7438
 * @name sn_player_probe_down_grav
 * @status ORACLE_AB_PASS replays=1 calls=58
 */
DEF_PLAYER_SENSOR_HOOK(0x100B7438, player_probe_down_grav, sn_player_probe_down_grav, 1)

/*
 * @va 0x100B7470
 * @name sn_player_probe_left
 * @status PENDING_AB
 */
DEF_PLAYER_SENSOR_HOOK(0x100B7470, player_probe_left,      sn_player_probe_left,      1)

/*
 * @va 0x100B74E4
 * @name sn_player_probe_right
 * @status PENDING_AB
 */
DEF_PLAYER_SENSOR_HOOK(0x100B74E4, player_probe_right,     sn_player_probe_right,     1)

/*
 * @va 0x100B7558
 * @name sn_player_probe_ceil
 * @status ORACLE_AB_PASS replays=1 calls=2
 */
DEF_PLAYER_SENSOR_HOOK(0x100B7558, player_probe_ceil,      sn_player_probe_ceil,      1)

/*
 * @va 0x100B75CC
 * @name sn_player_probe_floor
 * @status ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x100B7438 (abi_wrapper_calls=0)
 */
DEF_PLAYER_SENSOR_HOOK(0x100B75CC, player_probe_floor,     sn_player_probe_floor,     1)

/*
 * @va 0x100B7640
 * @name sn_player_sensor_left
 * @status PENDING_AB
 */
DEF_PLAYER_SENSOR_HOOK(0x100B7640, player_sensor_left,     wrap_sensor_left,          0)

/*
 * @va 0x100B778C
 * @name sn_player_sensor_right
 * @status PENDING_AB
 */
DEF_PLAYER_SENSOR_HOOK(0x100B778C, player_sensor_right,    wrap_sensor_right,         0)

/*
 * @va 0x100B78D8
 * @name sn_player_sensor_ceil
 * @status ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x100B7400 (abi_wrapper_calls=0)
 */
DEF_PLAYER_SENSOR_HOOK(0x100B78D8, player_sensor_ceil,     wrap_sensor_ceil,          0)

/*
 * @va 0x100B7A24
 * @name sn_player_sensor_floor
 * @status ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x100B7438 (abi_wrapper_calls=0)
 */
DEF_PLAYER_SENSOR_HOOK(0x100B7A24, player_sensor_floor,    wrap_sensor_floor,         0)

void sn_reimpl_register_sim(SnAbState *ab, ArmCpu *cpu, SymbianHost *sh) {
    g_sim_ab = ab;
    sn_ab_register(ab, cpu, 0x1005FD58u, "sn_div12_cache_x",          "reimpl_sim.c", reimpl_div12_cache_x,          sh, false, false);
    sn_ab_register(ab, cpu, 0x1005FDBCu, "sn_div12_cache_y",          "reimpl_sim.c", reimpl_div12_cache_y,          sh, false, false);
    sn_ab_register(ab, cpu, 0x1005FE20u, "sn_div12_caches_clear",     "reimpl_sim.c", reimpl_div12_caches_clear,     sh, true,  false);
    sn_ab_register(ab, cpu, 0x1005FE74u, "sn_coll_probe_1tile",       "reimpl_sim.c", reimpl_coll_probe_1tile,       sh, false, false);
    sn_ab_register(ab, cpu, 0x1005FEF4u, "sn_coll_probe_1tile_rot",   "reimpl_sim.c", reimpl_coll_probe_1tile_rot,   sh, false, false);
    sn_ab_register(ab, cpu, 0x1005FFA4u, "sn_coll_raycast_3tile_rot", "reimpl_sim.c", reimpl_coll_raycast_3tile_rot, sh, false, false);
    sn_ab_register(ab, cpu, 0x100602C8u, "sn_coll_height_x",          "reimpl_sim.c", reimpl_coll_height_x,          sh, false, false);
    sn_ab_register(ab, cpu, 0x1006044Cu, "sn_coll_height_y",          "reimpl_sim.c", reimpl_coll_height_y,          sh, false, false);
    sn_ab_register(ab, cpu, 0x100605CCu, "sn_coll_height_x_rot",      "reimpl_sim.c", reimpl_coll_height_x_rot,      sh, false, false);
    sn_ab_register(ab, cpu, 0x100607ACu, "sn_coll_height_y_rot",      "reimpl_sim.c", reimpl_coll_height_y_rot,      sh, false, false);
    sn_ab_register(ab, cpu, 0x10060984u, "sn_coll_get_tile",          "reimpl_sim.c", reimpl_coll_get_tile,          sh, false, false);

    sn_ab_register(ab, cpu, 0x100B7400u, "sn_player_probe_up_grav",   "reimpl_sim.c", reimpl_player_probe_up_grav,   sh, false, false);
    sn_ab_register(ab, cpu, 0x100B7438u, "sn_player_probe_down_grav", "reimpl_sim.c", reimpl_player_probe_down_grav, sh, false, false);
    sn_ab_register(ab, cpu, 0x100B7470u, "sn_player_probe_left",      "reimpl_sim.c", reimpl_player_probe_left,      sh, false, false);
    sn_ab_register(ab, cpu, 0x100B74E4u, "sn_player_probe_right",     "reimpl_sim.c", reimpl_player_probe_right,     sh, false, false);
    sn_ab_register(ab, cpu, 0x100B7558u, "sn_player_probe_ceil",      "reimpl_sim.c", reimpl_player_probe_ceil,      sh, false, false);
    sn_ab_register(ab, cpu, 0x100B75CCu, "sn_player_probe_floor",     "reimpl_sim.c", reimpl_player_probe_floor,     sh, false, false);
    sn_ab_register(ab, cpu, 0x100B7640u, "sn_player_sensor_left",     "reimpl_sim.c", reimpl_player_sensor_left,     sh, false, false);
    sn_ab_register(ab, cpu, 0x100B778Cu, "sn_player_sensor_right",    "reimpl_sim.c", reimpl_player_sensor_right,    sh, false, false);
    sn_ab_register(ab, cpu, 0x100B78D8u, "sn_player_sensor_ceil",     "reimpl_sim.c", reimpl_player_sensor_ceil,     sh, false, false);
    sn_ab_register(ab, cpu, 0x100B7A24u, "sn_player_sensor_floor",    "reimpl_sim.c", reimpl_player_sensor_floor,    sh, false, false);
}
