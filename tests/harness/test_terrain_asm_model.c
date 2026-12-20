#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sn_act.h"
#include "sn_terrain.h"

extern const sn_u8 g_sn_div12_lut256[256];
extern const sn_u8 g_sn_rem12_lut256[256];
extern const sn_u8 g_sn_mul12_lut[12];

/*
 * Host differential model of src/ngpc/ngpc_fast_asm.asm:
 *   - gt_16_core (16-bit repeated-960 loop, safe for tx/ty in 0..4095)
 *   - _ngpc_height_y_rot_16 (no tile==0 early-out)
 *   - _ngpc_height_x_rot_16 (no tile==0 early-out)
 */
static sn_u16 model_gt_16_core(const SnCollisionMap *m, sn_u16 cx, sn_u16 cy, sn_u16 flags, int *oob_lut) {
    sn_u16 tx = (sn_u16)(cx >> 3);
    sn_u16 mx = 0u;
    sn_u16 rx;
    sn_u16 ty = (sn_u16)(cy >> 3);
    sn_u16 my = 0u;
    sn_u16 ry;
    const sn_u8 *grid;
    sn_u32 mid;
    sn_u32 sub;

    if (tx >= 256u) {
        while (tx >= 960u) { tx = (sn_u16)(tx - 960u); mx = (sn_u16)(mx + 80u); }
        if (tx >= 480u) { tx = (sn_u16)(tx - 480u); mx = (sn_u16)(mx + 40u); }
        if (tx >= 240u) { tx = (sn_u16)(tx - 240u); mx = (sn_u16)(mx + 20u); }
        if (tx >= 240u) { tx = (sn_u16)(tx - 240u); mx = (sn_u16)(mx + 20u); }
    }
    if (tx >= 256u) { (*oob_lut)++; return 0u; }
    mx = (sn_u16)(mx + g_sn_div12_lut256[tx]);
    rx = g_sn_rem12_lut256[tx];

    if (ty >= 256u) {
        while (ty >= 960u) { ty = (sn_u16)(ty - 960u); my = (sn_u16)(my + 80u); }
        if (ty >= 480u) { ty = (sn_u16)(ty - 480u); my = (sn_u16)(my + 40u); }
        if (ty >= 240u) { ty = (sn_u16)(ty - 240u); my = (sn_u16)(my + 20u); }
        if (ty >= 240u) { ty = (sn_u16)(ty - 240u); my = (sn_u16)(my + 20u); }
    }
    if (ty >= 256u) { (*oob_lut)++; return 0u; }
    my = (sn_u16)(my + g_sn_div12_lut256[ty]);
    ry = g_sn_rem12_lut256[ty];

    grid = (flags & 1u) ? m->map_back : m->map_front;
    mid = (sn_u32)grid[(sn_u32)my * (sn_u32)m->level_w_meta + (sn_u32)mx];
    sub = (sn_u32)g_sn_mul12_lut[ry] + (sn_u32)rx;
    return m->metatiles[(mid << 7) + (mid << 4) + sub];
}

static sn_s16 model_height_y_rot_16(const SnCollisionMap *m, sn_s16 y, sn_s16 x, sn_u16 flags, sn_u8 *out_rot, int *oob_lut) {
    sn_s16 cx = x;
    sn_s16 cy = y;
    sn_u16 tile, tid, col;
    sn_s16 h;
    sn_u8 rot;

    if (cx < 0) cx = 0;
    else if (cx > (sn_s16)(m->px_width - 1u)) cx = (sn_s16)(m->px_width - 1u);
    if (cy < 0) cy = 0;
    else if (cy > (sn_s16)(m->px_height - 1u)) cy = (sn_s16)(m->px_height - 1u);

    tile = model_gt_16_core(m, (sn_u16)cx, (sn_u16)cy, flags, oob_lut);
    tid = (sn_u16)(tile & SN_TILE_MASK_ID);
    col = (tile & SN_TILE_FLAG_HFLIP) ? (sn_u16)(7u - ((sn_u16)cx & 7u)) : ((sn_u16)cx & 7u);
    h = (sn_s16)(m->height_map[(tid << 3) + col] >> 4);
    if (h == -8) h = 8;
    if ((flags & 0x80u) && ((((m->flags[tid >> 3]) >> ((tid & 7u) << 1)) & 1u) != 0u)) {
        h = 0;
    }
    if ((tile & SN_TILE_FLAG_VFLIP) && h != 8 && h != 0) {
        h = (h > 0) ? (sn_s16)(h - 8) : (sn_s16)(h + 8);
    }
    rot = m->tile_rot[tid];
    if (tile & SN_TILE_FLAG_HFLIP) {
        rot = (sn_u8)((0u - (sn_u16)rot) & 0xFFu);
    }
    if ((tile & SN_TILE_FLAG_VFLIP) && h != 0) {
        rot = (sn_u8)((0x80u - (sn_u16)rot) & 0xFFu);
    }
    if (out_rot) *out_rot = rot;
    return h;
}

static sn_s16 model_height_x_rot_16(const SnCollisionMap *m, sn_s16 x, sn_s16 y, sn_u16 flags, sn_u8 *out_rot, int *oob_lut) {
    sn_s16 cx = x;
    sn_s16 cy = y;
    sn_u16 tile, tid, row;
    sn_s16 h;
    sn_u8 rot;

    if (cx < 0) cx = 0;
    else if (cx > (sn_s16)(m->px_width - 1u)) cx = (sn_s16)(m->px_width - 1u);
    if (cy < 0) cy = 0;
    else if (cy > (sn_s16)(m->px_height - 1u)) cy = (sn_s16)(m->px_height - 1u);

    tile = model_gt_16_core(m, (sn_u16)cx, (sn_u16)cy, flags, oob_lut);
    tid = (sn_u16)(tile & SN_TILE_MASK_ID);
    row = (tile & SN_TILE_FLAG_VFLIP) ? (sn_u16)(7u - ((sn_u16)cy & 7u)) : ((sn_u16)cy & 7u);
    h = (sn_s16)((sn_s8)((sn_u8)(m->height_map[(tid << 3) + row]) << 4)) >> 4;
    if (h == -8) h = 8;
    if ((flags & 0x80u) && ((((m->flags[tid >> 3]) >> ((tid & 7u) << 1)) & 1u) != 0u)) {
        h = 0;
    }
    if ((tile & SN_TILE_FLAG_HFLIP) && h != 8 && h != 0) {
        h = (h > 0) ? (sn_s16)(h - 8) : (sn_s16)(h + 8);
    }
    rot = m->tile_rot[tid];
    if (tile & SN_TILE_FLAG_VFLIP) {
        rot = (sn_u8)((0x80u - (sn_u16)rot) & 0xFFu);
    }
    if ((tile & SN_TILE_FLAG_HFLIP) && h != 0) {
        rot = (sn_u8)((0u - (sn_u16)rot) & 0xFFu);
    }
    if (out_rot) *out_rot = rot;
    return h;
}

int main(void) {
    int diffs = 0;
    int checks = 0;
    int oob_lut = 0;
    int tile0_nonzero = 0;

    /* 1. Sweep all 8 acts (including explicit tile-0 cells in SBZ/CPZ/IMZ) */
    for (sn_u8 a = 0; a < SN_ACT_COUNT; ++a) {
        const SnActDesc *act = sn_act_get(a);
        const SnCollisionMap *m = act->coll_map;
        SnTerrainCtx ctx;
        ctx.map = m;
        sn_div12_caches_clear(&ctx);
        for (int x = -8; x < (int)m->px_width + 8; x += 63) {
            for (int y = -8; y < (int)m->px_height + 8; y += 59) {
                for (sn_u32 f = 0; f < 4u; ++f) {
                    sn_u32 fl = (f & 1u) | ((f & 2u) ? 0x80u : 0u);
                    sn_u8 rc = 0xAAu, rm = 0xAAu;
                    sn_s32 hc = sn_coll_height_y_rot(&ctx, y, x, fl, &rc);
                    sn_s16 hm = model_height_y_rot_16(m, (sn_s16)y, (sn_s16)x, (sn_u16)fl, &rm, &oob_lut);
                    if (hc != hm || rc != rm) {
                        if (diffs < 10) printf("HY diff act=%u (%d,%d) fl=%u c=(%d,%u) m=(%d,%u)\n", a, x, y, fl, hc, rc, hm, rm);
                        diffs++;
                    }
                    if (sn_coll_get_tile(&ctx, x, y, fl & 1u) == 0u && hc != 0) tile0_nonzero++;
                    rc = 0x55u; rm = 0x55u;
                    hc = sn_coll_height_x_rot(&ctx, x, y, fl, &rc);
                    hm = model_height_x_rot_16(m, (sn_s16)x, (sn_s16)y, (sn_u16)fl, &rm, &oob_lut);
                    if (hc != hm || rc != rm) {
                        if (diffs < 10) printf("HX diff act=%u (%d,%d) fl=%u c=(%d,%u) m=(%d,%u)\n", a, x, y, fl, hc, rc, hm, rm);
                        diffs++;
                    }
                    checks += 2;
                }
            }
        }
    }

    /* 2. Large-map synthetic test (tx up to 3499 >= 1920, ty up to 2499 >= 1920) */
    {
        static sn_s8 hm[8 * 1024];
        static sn_u8 rot[1024];
        static sn_u16 meta[144 * 256];
        static sn_u16 flags[128];
        static sn_u8 mf[300 * 210];
        static sn_u8 mb[300 * 210];
        SnCollisionMap big;
        SnTerrainCtx ctx;

        memset(hm, 0, sizeof(hm));
        memset(rot, 0, sizeof(rot));
        memset(meta, 0, sizeof(meta));
        memset(flags, 0, sizeof(flags));
        memset(mf, 0, sizeof(mf));
        memset(mb, 0, sizeof(mb));

        /* Tile 0 has non-zero solid heights (like IMZ) */
        for (int i = 0; i < 8; ++i) hm[i] = -120;
        hm[8 + 3] = (sn_s8)0x53; /* tile 1 sample */
        rot[1] = 0x20u;
        meta[144 * 1 + 0] = 1u;
        meta[144 * 2 + 12 * 5 + 7] = 1u | SN_TILE_FLAG_HFLIP;
        mf[208 * 300 + 291] = 1u;
        mb[208 * 300 + 291] = 2u;

        big.height_map = hm;
        big.tile_rot = rot;
        big.metatiles = meta;
        big.map_front = mf;
        big.map_back = mb;
        big.flags = flags;
        big.level_w_meta = 300u;
        big.level_h_meta = 210u;
        big.px_width = 28000u;
        big.px_height = 20000u;

        ctx.map = &big;
        sn_div12_caches_clear(&ctx);
        const int xs[] = { 0, 15360, 16000, 20000, 27936, 27999 };
        const int ys[] = { 0, 15360, 16000, 19968, 19999 };
        for (unsigned xi = 0; xi < sizeof(xs)/sizeof(xs[0]); ++xi) {
            for (unsigned yi = 0; yi < sizeof(ys)/sizeof(ys[0]); ++yi) {
                for (sn_u32 f = 0; f < 4u; ++f) {
                    sn_u32 fl = (f & 1u) | ((f & 2u) ? 0x80u : 0u);
                    sn_u8 rc = 0u, rm = 0u;
                    sn_s32 hc = sn_coll_height_y_rot(&ctx, ys[yi], xs[xi], fl, &rc);
                    sn_s16 hm_v = model_height_y_rot_16(&big, (sn_s16)ys[yi], (sn_s16)xs[xi], (sn_u16)fl, &rm, &oob_lut);
                    if (hc != hm_v || rc != rm) { diffs++; printf("BIG HY diff (%d,%d) fl=%u\n", xs[xi], ys[yi], fl); }
                    hc = sn_coll_height_x_rot(&ctx, xs[xi], ys[yi], fl, &rc);
                    hm_v = model_height_x_rot_16(&big, (sn_s16)xs[xi], (sn_s16)ys[yi], (sn_u16)fl, &rm, &oob_lut);
                    if (hc != hm_v || rc != rm) { diffs++; printf("BIG HX diff (%d,%d) fl=%u\n", xs[xi], ys[yi], fl); }
                    checks += 2;
                }
            }
        }
    }

    printf("TERRAIN ASM MODEL DIFF: %d diffs, %d oob_lut, %d tile0_nonzero / %d checks\n",
           diffs, oob_lut, tile0_nonzero, checks);
    if (diffs != 0 || oob_lut != 0 || tile0_nonzero == 0) {
        printf("[FAIL] C1 terrain asm model check failed\n");
        return 1;
    }
    printf("[PASS] C1 terrain asm model matches sn_terrain.c (including tile 0 and tx/ty >= 1920)\n");
    return 0;
}
