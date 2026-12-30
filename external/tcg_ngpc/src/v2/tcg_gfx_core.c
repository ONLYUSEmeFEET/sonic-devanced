/*
 * tcg_gfx_core.c - Lifted EU OAM, affine, Y-sort, IO queue, tilemap queue,
 * decimal format, and trig utility functions (0x02000E6C-0x020014DC).
 * Verified against build/oracle/sa1eu_tcg.gba (Ghidra EU project sa1eu-tcg).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#include "tcg_gfx_core.h"
#include "tcg_task.h"
#include "tcg_rng.h"

/* Verbatim 256-entry Q8 cosine table from EU sa1eu_tcg.gba @ 0x02018260 */
static const s16 k_eu_cos_table[256] = {
     256,  255,  255,  255,  254,  254,  253,  252,
     251,  249,  248,  246,  244,  243,  241,  238,
     236,  234,  231,  228,  225,  222,  219,  216,
     212,  209,  205,  201,  197,  193,  189,  185,
     181,  176,  171,  167,  162,  157,  152,  147,
     142,  136,  131,  126,  120,  115,  109,  103,
      97,   92,   86,   80,   74,   68,   62,   56,
      49,   43,   37,   31,   25,   18,   12,    6,
       0,   -6,  -12,  -18,  -25,  -31,  -37,  -43,
     -49,  -56,  -62,  -68,  -74,  -80,  -86,  -92,
     -97, -103, -109, -115, -120, -126, -131, -136,
    -142, -147, -152, -157, -162, -167, -171, -176,
    -181, -185, -189, -193, -197, -201, -205, -209,
    -212, -216, -219, -222, -225, -228, -231, -234,
    -236, -238, -241, -243, -244, -246, -248, -249,
    -251, -252, -253, -254, -254, -255, -255, -255,
    -256, -255, -255, -255, -254, -254, -253, -252,
    -251, -249, -248, -246, -244, -243, -241, -238,
    -236, -234, -231, -228, -225, -222, -219, -216,
    -212, -209, -205, -201, -197, -193, -189, -185,
    -181, -176, -171, -167, -162, -157, -152, -147,
    -142, -136, -131, -126, -120, -115, -109, -103,
     -97,  -92,  -86,  -80,  -74,  -68,  -62,  -56,
     -49,  -43,  -37,  -31,  -25,  -18,  -12,   -6,
       0,    6,   12,   18,   25,   31,   37,   43,
      49,   56,   62,   68,   74,   80,   86,   92,
      97,  103,  109,  115,  120,  126,  131,  136,
     142,  147,  152,  157,  162,  167,  171,  176,
     181,  185,  189,  193,  197,  201,  205,  209,
     212,  216,  219,  222,  225,  228,  231,  234,
     236,  238,  241,  243,  244,  246,  248,  249,
     251,  252,  253,  254,  254,  255,  255,  255
};

/*
 * @va 0x02000E6C
 * @status AB_PASS
 * EU OamInit: hides all 128 OAM entries (attr0 = 0x0200) and initializes
 * the 32-entry affine parameter ring buffer with [0, 2, 4, ..., 62].
 */
void tcg_v2_oam_init(TcgCoreState *core, TcgOamEntry *oam_out) {
    s16 i;

    if (oam_out == 0 && core->render_out != 0) {
        oam_out = core->render_out->oam;
    }
    if (oam_out != 0) {
        for (i = (s16)(TCG_OAM_COUNT - 1u); i >= 0; --i) {
            oam_out[i].attr0 = 0x0200u;
        }
    }

    for (i = (s16)(TCG_AFFINE_POOL_SIZE - 1u); i >= 0; --i) {
        core->affine_free_queue[i] = (u8)((u8)i * 2u);
    }
    core->affine_tail = 0u;
    core->affine_head = 0u;
    core->affine_count = 0u;
}

/*
 * @va 0x02000EBC
 * @status AB_PASS
 * EU OamBuildFromDrawLists: walks priority buckets 0..3 and emits up to 128
 * GBA OAM entries into caller-provided oam_out (hiding any remaining slots).
 */
void tcg_v2_oam_build_from_draw_lists(TcgCoreState *core, TcgOamEntry *oam_out) {
    u8 prio;
    u8 rem;
    TcgOamEntry *out;

    if (oam_out == 0 && core->render_out != 0) {
        oam_out = core->render_out->oam;
    }
    if (oam_out == 0) {
        return;
    }

    out = oam_out;
    rem = (u8)TCG_OAM_COUNT;

    for (prio = 0u; prio < TCG_DRAW_PRIO_COUNT; ++prio) {
        u8 node = core->draw_nodes[prio].next;
        while (node != 0u) {
            const TcgTask *task = &core->tasks[core->draw_nodes[node].task_idx];
            const u8 *sub = task->oam_data;

            for (;;) {
                u16 attr0_hi;
                u16 attr1_hi;
                u16 attr2_hi;
                u16 y_val;
                u16 x_val;
                u16 tile_val;
                s8 dy;
                s8 dx;
                u16 sub_tile;

                attr0_hi = (u16)((u16)(task->attr0_hi | sub[2]) << 8);
                dy = (s8)sub[6];
                y_val = (u16)(((s16)dy + task->y_int) & 0x00FF);
                out->attr0 = (u16)(attr0_hi | y_val);

                attr1_hi = (u16)((u16)(task->attr1_hi | sub[3]) << 8);
                dx = (s8)sub[5];
                x_val = (u16)(((s16)dx + task->x_int) & 0x01FF);
                out->attr1 = (u16)(attr1_hi | x_val);

                attr2_hi = (u16)((u16)(task->attr2_hi | sub[4]) << 8);
                sub_tile = tcg_rd_u16_le(sub);
                tile_val = (u16)(task->base_tile + sub_tile);
                out->attr2 = (u16)(attr2_hi | tile_val);

                rem = (u8)(rem - 1u);
                if (rem == 0u) {
                    return;
                }
                out++;

                if (sub[7] == 0u) {
                    break;
                }
                sub += 8;
            }
            node = core->draw_nodes[node].next;
        }
    }

    while (rem > 0u) {
        out->attr0 = 0x0200u;
        out++;
        rem = (u8)(rem - 1u);
    }
}

/*
 * @va 0x02000FB0
 * @status AB_PASS
 * EU OamCopyToHw: transfers 128 OAM entries (1024 bytes) to hardware OAM or
 * platform commit sink.
 */
void tcg_v2_oam_copy_to_hw(
    const TcgOamEntry *oam_src,
    TcgOamEntry *oam_dst,
    void (*commit_cb)(void *ctx, const TcgOamEntry *oam, u16 count),
    void *ctx
) {
    u16 i;

    if (oam_src == 0) {
        return;
    }
    if (oam_dst != 0) {
        for (i = 0u; i < TCG_OAM_COUNT; ++i) {
            oam_dst[i] = oam_src[i];
        }
    }
    if (commit_cb != 0) {
        commit_cb(ctx, oam_src, (u16)TCG_OAM_COUNT);
    }
}

/*
 * @va 0x02000FC8
 * @status AB_PASS
 * EU AffineAlloc: allocates an affine matrix index (0, 2, ..., 62) or -1.
 */
s8 tcg_v2_affine_alloc(TcgCoreState *core) {
    u8 head;
    u8 val;

    if (core->affine_count > (u8)(TCG_AFFINE_POOL_SIZE - 1u)) {
        return (s8)-1;
    }
    head = core->affine_head;
    val = core->affine_free_queue[head];
    core->affine_head = (u8)((head + 1u) & 0x1Fu);
    core->affine_count = (u8)(core->affine_count + 1u);
    return (s8)val;
}

/*
 * @va 0x0200100C
 * @status AB_PASS
 * EU AffineFree: returns an affine matrix slot to the ring buffer.
 */
void tcg_v2_affine_free(TcgCoreState *core, u8 slot) {
    u8 tail;

    tail = core->affine_tail;
    core->affine_free_queue[tail] = slot;
    core->affine_tail = (u8)((tail + 1u) & 0x1Fu);
    core->affine_count = (u8)(core->affine_count - 1u);
}

/*
 * @va 0x02001044
 * @status AB_PASS
 * EU YSortReset: clears Y-sort count (and optional 162-byte bucket buffer).
 */
void tcg_v2_ysort_reset(TcgCoreState *core, u8 *opt_buckets162) {
    s16 i;

    if (opt_buckets162 != 0) {
        for (i = (s16)TCG_YSORT_Y_MAX; i >= 0; --i) {
            opt_buckets162[i] = 0u;
        }
    }
    core->ysort_count = 0u;
}

/*
 * @va 0x02001064
 * @status AB_PASS
 * EU YSortAdd: clamps y (>0xD0 -> 0, >0xA1 -> 0xA1) and queues {y, task_idx}.
 */
void tcg_v2_ysort_add(TcgCoreState *core, u8 task_idx, u8 y) {
    u8 idx;

    if (y > TCG_YSORT_Y_WRAP) {
        y = 0u;
    } else if (y > TCG_YSORT_Y_MAX) {
        y = TCG_YSORT_Y_MAX;
    }

    idx = core->ysort_count;
    core->ysort_items[idx].y = y;
    core->ysort_items[idx].task_idx = task_idx;
    core->ysort_count = (u8)(idx + 1u);
}

static void ysort_insert_sort(TcgCoreState *core, u8 count) {
    u8 sy[TCG_YSORT_MAX];
    u8 *st = core->ysort_sorted;
    const TcgYSortItem *src = core->ysort_items;
    u8 ui;

    for (ui = 0u; ui < count; ++ui) {
        u8 y = src[ui].y;
        u8 tidx = src[ui].task_idx;
        u8 *py = sy + ui;
        u8 *pt = st + ui;
        u8 rem = ui;
        while (rem != 0u && *(py - 1) > y) {
            *py = *(py - 1);
            *pt = *(pt - 1);
            --py;
            --pt;
            --rem;
        }
        *py = y;
        *pt = tidx;
    }
}

static void ysort_append_draw_list(TcgCoreState *core, u8 count) {
    u8 tail_node = core->draw_list_tail[3u];
    u8 alloc = core->draw_list_alloc;
    TcgDrawNode *nodes = core->draw_nodes;
    const u8 *sp = core->ysort_sorted + count;
    u8 rem = count;

    while (rem != 0u) {
        --sp;
        nodes[tail_node].next = alloc;
        nodes[alloc].task_idx = *sp;
        tail_node = alloc;
        alloc = (u8)(alloc + 1u);
        --rem;
    }
    core->draw_list_tail[3u] = tail_node;
    core->draw_list_alloc = alloc;
}

/*
 * @va 0x020010A8
 * @status AB_PASS
 * EU YSortFlush: stable counting sort of queued sprites by clamped Y, then
 * inserts sorted task indices from highest Y to lowest into draw priority 3.
 * Uses stack-local histogram when opt_buckets162 is NULL (0 BSS overhead).
 */
void tcg_v2_ysort_flush(TcgCoreState *core, u8 *opt_buckets162) {
    u8 count;
    s16 i;

    count = core->ysort_count;
    core->garden.active_sort_count = count;
    if (count == 0u) {
        return;
    }

    if (opt_buckets162 != 0) {
        u8 *buckets = opt_buckets162;

        for (i = 0; i < (s16)count; ++i) {
            u8 y = core->ysort_items[i].y;
            buckets[y] = (u8)(buckets[y] + 1u);
        }
        for (i = 0; i < (s16)TCG_YSORT_Y_MAX; ++i) {
            buckets[i + 1] = (u8)(buckets[i + 1] + buckets[i]);
        }
        for (i = (s16)count - 1; i >= 0; --i) {
            u8 y = core->ysort_items[i].y;
            u8 pos = (u8)(buckets[y] - 1u);
            buckets[y] = pos;
            core->ysort_sorted[pos] = core->ysort_items[i].task_idx;
        }
    } else {
        ysort_insert_sort(core, count);
    }

    ysort_append_draw_list(core, count);
}

/*
 * @va 0x0200118C
 * @status AB_PASS
 * EU RngRange: returns RngNext() % max_val as signed 16-bit integer.
 */
s16 tcg_v2_rng_range(u32 *rng_state, u16 max_val) {
    s16 r;
    s32 rem;

    r = (s16)tcg_v2_rng_next(rng_state);
    if (max_val == 0u) {
        return 0;
    }
    rem = (s32)r % (s32)max_val;
    return (s16)rem;
}

/*
 * @va 0x020011AC
 * @status AB_PASS
 * EU FormatDecimalDigits: writes base-10 digits right-aligned into dst[0..width-1]
 * with leading 0 bytes, returning the count of leading zero bytes.
 */
u8 tcg_v2_format_decimal_digits(s32 val, u8 *dst, u8 width) {
    u8 *p;
    s32 rem;
    u8 leading_zeros;

    p = dst + width;
    rem = (s32)width;

    while (rem > 0 && val > 9) {
        s32 q = val / 10;
        s32 r = val % 10;
        val = q;
        p--;
        *p = (u8)r;
        rem--;
    }
    if (rem > 0) {
        p--;
        *p = (u8)val;
    }

    leading_zeros = 0u;
    while (rem > 1) {
        p--;
        *p = 0u;
        leading_zeros = (u8)(leading_zeros + 1u);
        rem--;
    }

    return leading_zeros;
}

/*
 * @va 0x020011F0
 * @status AB_PASS
 * EU FormatDecimalWithBase: formats decimal digits and adds base_char to all
 * non-leading-zero digits (dst[lz..width-1]).
 */
void tcg_v2_format_decimal_with_base(s32 val, u8 *dst, u8 width, u8 base_char) {
    u8 lz;
    s32 count;
    u8 *p;

    lz = tcg_v2_format_decimal_digits(val, dst, width);
    p = dst + lz;
    count = (s32)width - (s32)lz;
    while (count > 0) {
        *p = (u8)(*p + base_char);
        p++;
        count--;
    }
}

/*
 * @va 0x02001224
 * @status AB_PASS
 * EU IoRegApplyPairs: writes count {reg_off, value} pairs via io_write.
 */
void tcg_v2_io_reg_apply_pairs(
    const u16 *pairs,
    u8 count,
    TcgIoWriteFn io_write,
    void *ctx
) {
    u8 rem;

    if (pairs == 0 || io_write == 0) {
        return;
    }
    rem = count;
    while (rem > 0u) {
        u16 off = pairs[0];
        u16 val = pairs[1];
        io_write(ctx, off, val);
        pairs += 2;
        rem = (u8)(rem - 1u);
    }
}

/*
 * @va 0x02001258
 * @status AB_PASS
 * EU IoQueueReset: clears deferred IO register queue count.
 */
void tcg_v2_io_queue_reset(TcgCoreState *core) {
    core->io_queue_count = 0u;
}

/*
 * @va 0x02001264
 * @status AB_PASS
 * EU IoQueueSetSingle: resets IO queue and pushes one {reg_off, value} entry.
 */
u8 tcg_v2_io_queue_set_single(TcgCoreState *core, u16 reg_off, u16 value) {
    tcg_v2_io_queue_reset(core);
    return tcg_v2_io_queue_push(core, reg_off, value);
}

/*
 * @va 0x02001284
 * @status AB_PASS
 * EU IoQueuePush: appends {reg_off, value} if count <= 7; returns 1 or 0.
 */
u8 tcg_v2_io_queue_push(TcgCoreState *core, u16 reg_off, u16 value) {
    u8 idx;

    idx = core->io_queue_count;
    if (idx > (u8)(TCG_IO_QUEUE_MAX - 1u)) {
        return 0u;
    }
    core->io_queue[idx].reg_off = reg_off;
    core->io_queue[idx].value = value;
    core->io_queue_count = (u8)(idx + 1u);
    return 1u;
}

/*
 * @va 0x020012C4
 * @status AB_PASS
 * EU IoQueueFlush: pops and applies deferred IO register writes in LIFO order.
 */
void tcg_v2_io_queue_flush(
    TcgCoreState *core,
    TcgIoWriteFn io_write,
    void *ctx
) {
    while (core->io_queue_count != 0u) {
        u8 idx = (u8)(core->io_queue_count - 1u);
        core->io_queue_count = idx;
        if (io_write != 0) {
            io_write(ctx, core->io_queue[idx].reg_off, core->io_queue[idx].value);
        }
    }
}

/*
 * @va 0x02001304
 * @status AB_PASS
 * EU TilemapBlitRect: copies h rows of w u16 tiles from src to 32-wide dst,
 * adding tile_offset to each entry.
 */
void tcg_v2_tilemap_blit_rect(
    const u16 *src,
    u16 *dst,
    u8 w,
    u8 h,
    u16 tile_offset
) {
    u8 row;
    u8 col;

    if (src == 0 || dst == 0) {
        return;
    }

    for (row = h; row > 0u; --row) {
        u16 *next_row = dst + 32u;
        for (col = w; col > 0u; --col) {
            *dst = (u16)(*src + tile_offset);
            src++;
            dst++;
        }
        dst = next_row;
    }
}

/*
 * @va 0x0200134C
 * @status AB_PASS
 * EU TilemapFillRect: fills h rows of w u16 tiles in 32-wide dst with tile_val.
 */
void tcg_v2_tilemap_fill_rect(
    u16 *dst,
    u8 w,
    u8 h,
    u16 tile_val
) {
    u8 row;
    u8 col;

    if (dst == 0) {
        return;
    }

    for (row = h; row > 0u; --row) {
        u16 *next_row = dst + 32u;
        for (col = w; col > 0u; --col) {
            *dst = tile_val;
            dst++;
        }
        dst = next_row;
    }
}

/*
 * @va 0x02001390
 * @status AB_PASS
 * EU TilemapQueueReset: clears deferred tilemap update queue count.
 */
void tcg_v2_tilemap_queue_reset(TcgCoreState *core) {
    core->tm_queue_count = 0u;
}

/*
 * @va 0x0200139C
 * @status AB_PASS
 * EU TilemapQueuePush: enqueues a deferred tilemap blit/fill (max 24 entries).
 */
u8 tcg_v2_tilemap_queue_push(
    TcgCoreState *core,
    const u16 *src,
    u16 *dst,
    u8 w,
    u8 h,
    u16 tile_val
) {
    u8 idx;

    idx = core->tm_queue_count;
    if (idx > (u8)(TCG_TM_QUEUE_MAX - 1u)) {
        return 0u;
    }
    core->tm_queue[idx].src = src;
    core->tm_queue[idx].dst = dst;
    core->tm_queue[idx].w = w;
    core->tm_queue[idx].h = h;
    core->tm_queue[idx].tile_val = tile_val;
    core->tm_queue_count = (u8)(idx + 1u);
    return 1u;
}

/*
 * @va 0x02001418
 * @status AB_PASS
 * EU TilemapQueueFlush: pops and executes deferred tilemap entries LIFO.
 */
void tcg_v2_tilemap_queue_flush(
    TcgCoreState *core,
    TcgVramFillScreenblockFn fill_sb,
    void *ctx
) {
    while (core->tm_queue_count != 0u) {
        u8 idx = (u8)(core->tm_queue_count - 1u);
        const TcgTmQueueEntry *e = &core->tm_queue[idx];
        core->tm_queue_count = idx;

        if (e->src != 0) {
            tcg_v2_tilemap_blit_rect(e->src, e->dst, e->w, e->h, e->tile_val);
        } else if (e->w == 0xFFu) {
            if (fill_sb != 0) {
                fill_sb(ctx, e->dst, (u32)e->tile_val);
            } else if (e->dst != 0) {
                u16 i;
                for (i = 0u; i < 1024u; i = (u16)(i + 2u)) {
                    e->dst[i] = e->tile_val;
                    e->dst[i + 1u] = 0u;
                }
            }
        } else {
            tcg_v2_tilemap_fill_rect(e->dst, e->w, e->h, e->tile_val);
        }
    }
}

/*
 * @va 0x020014B4
 * @status AB_PASS
 * EU Cos256: looks up Q8 cosine value for angle 0..255 from EU 0x02018260.
 */
s16 tcg_v2_cos256(u8 angle) {
    return k_eu_cos_table[angle];
}

/*
 * @va 0x020014C8
 * @status AB_PASS
 * EU Sin256: looks up Q8 sine via Cos256((angle + 0xC0) & 0xFF).
 */
s16 tcg_v2_sin256(u8 angle) {
    return k_eu_cos_table[(u8)((angle + 0xC0u) & 0xFFu)];
}
