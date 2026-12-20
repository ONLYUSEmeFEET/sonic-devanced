#include "symbian_shims.h"
#include "oracle.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define SN_MKDIR(p) _mkdir(p)
#else
#define SN_MKDIR(p) mkdir(p, 0755)
#endif

/* Synthetic vtable SWI IDs (above IAT traps 1..1024) */
#define SWI_NOP_RET0         0x10000u
#define SWI_NOP_RET1         0x10001u
#define SWI_OBJ_DTOR         0x10002u
#define SWI_GC_SET_BRUSH     0x10010u
#define SWI_GC_CLEAR         0x10011u
#define SWI_GC_CLEAR_RECT    0x10012u
#define SWI_GC_BITBLT_PT     0x10013u
#define SWI_GC_BITBLT_RECT   0x10014u
#define SWI_GC_BITBLT_MASKED 0x10015u
#define SWI_GC_ACTIVATE      0x10016u
#define SWI_GC_DEACTIVATE    0x10017u
#define SWI_GC_UNIMPL_BASE   0x11000u /* + slot index */
#define SWI_AUDIO_OPEN       0x12000u
#define SWI_AUDIO_POSITION   0x12001u
#define SWI_AUDIO_GENERIC    0x12002u
#define SWI_BMP_DTOR         0x12010u

/* ============================================================================
 * Deterministic Guest Allocator
 * ========================================================================== */

uint32_t symbian_guest_alloc(SymbianHost *sh, uint32_t size, bool zero_init) {
    if (size == 0) size = 16u;
    uint32_t aligned = (size + 15u) & ~15u;

    for (uint32_t i = 0; i < sh->block_count; ++i) {
        if (!sh->blocks[i].used && sh->blocks[i].size >= aligned) {
            sh->blocks[i].used = true;
            uint32_t va = sh->blocks[i].va;
            if (zero_init) arm_memset_guest(sh->cpu, va, 0, sh->blocks[i].size);
            return va;
        }
    }

    if (sh->heap_cursor + aligned > SN_HEAP_BASE + SN_HEAP_SIZE) {
        fprintf(stderr, "[heap] OUT OF GUEST MEMORY requesting %u bytes (used=%u)\n",
                aligned, sh->heap_cursor - SN_HEAP_BASE);
        return 0u;
    }

    if (sh->block_count >= sh->block_cap) {
        uint32_t new_cap = sh->block_cap ? (sh->block_cap * 2u) : 4096u;
        SnHeapBlock *nb = (SnHeapBlock *)realloc(sh->blocks, new_cap * sizeof(SnHeapBlock));
        if (!nb) return 0u;
        sh->blocks = nb;
        sh->block_cap = new_cap;
    }

    uint32_t va = sh->heap_cursor;
    sh->heap_cursor += aligned;
    sh->blocks[sh->block_count].va = va;
    sh->blocks[sh->block_count].size = aligned;
    sh->blocks[sh->block_count].used = true;
    sh->block_count++;

    if (zero_init) arm_memset_guest(sh->cpu, va, 0, aligned);
    return va;
}

void symbian_guest_free(SymbianHost *sh, uint32_t va) {
    if (va == 0u) return;
    for (uint32_t i = sh->block_count; i > 0; --i) {
        if (sh->blocks[i - 1u].va == va) {
            sh->blocks[i - 1u].used = false;
            return;
        }
    }
}

/* ============================================================================
 * Symbian Descriptor Helpers (TDesC8 / TDes8 / TDesC16 / TDes16)
 * ========================================================================== */

static bool des_get_info(ArmCpu *cpu, uint32_t des_va, uint32_t *out_ptr,
                         uint32_t *out_len, uint32_t *out_max) {
    if (!des_va || !arm_is_mapped(cpu, des_va)) return false;
    uint32_t hdr = arm_r32(cpu, des_va);
    uint32_t type = hdr >> 28;
    uint32_t len = hdr & 0x0FFFFFFFu;
    uint32_t ptr = 0, max_len = len;
    switch (type) {
        case 0: /* EBufC */
            ptr = des_va + 4u;
            break;
        case 1: /* EPtrC */
            ptr = arm_r32(cpu, des_va + 4u);
            break;
        case 2: /* EPtr */
            max_len = arm_r32(cpu, des_va + 4u);
            ptr = arm_r32(cpu, des_va + 8u);
            break;
        case 3: /* EBuf */
            max_len = arm_r32(cpu, des_va + 4u);
            ptr = des_va + 8u;
            break;
        case 4: { /* EBufCPtr */
            max_len = arm_r32(cpu, des_va + 4u);
            uint32_t hbuf = arm_r32(cpu, des_va + 8u);
            ptr = hbuf ? (hbuf + 4u) : 0u;
            break;
        }
        default:
            return false;
    }
    if (out_ptr) *out_ptr = ptr;
    if (out_len) *out_len = len;
    if (out_max) *out_max = max_len;
    return ptr != 0u;
}

static void des_set_len(ArmCpu *cpu, uint32_t des_va, uint32_t new_len) {
    uint32_t hdr = arm_r32(cpu, des_va);
    arm_w32(cpu, des_va, (hdr & 0xF0000000u) | (new_len & 0x0FFFFFFFu));
}

static void des16_read_ascii(ArmCpu *cpu, uint32_t des_va, char *out, size_t cap) {
    out[0] = '\0';
    uint32_t ptr = 0, len = 0;
    if (!des_get_info(cpu, des_va, &ptr, &len, NULL)) return;
    if (len >= cap) len = (uint32_t)(cap - 1u);
    for (uint32_t i = 0; i < len; ++i) {
        uint16_t ch = arm_r16(cpu, ptr + i * 2u);
        out[i] = (ch < 128u) ? (char)ch : '?';
    }
    out[len] = '\0';
}

/* ============================================================================
 * Host Path Mapping & File Handles (EFSRV)
 * ========================================================================== */

static void map_guest_path(SymbianHost *sh, const char *guest_path, bool for_write, char *out, size_t cap) {
    const char *p = guest_path;
    while (*p == '/' || *p == '\\') p++;
    if (p[0] && p[1] == ':') {
        p += 2;
        while (*p == '/' || *p == '\\') p++;
    }
    const char *base = p;
    for (const char *q = p; *q; ++q) {
        if (*q == '\\' || *q == '/') base = q + 1;
    }

    if (for_write) {
        SN_MKDIR(sh->save_dir);
        snprintf(out, cap, "%.380s/%.120s", sh->save_dir, base);
        return;
    }

    struct stat st;
    snprintf(out, cap, "%.380s/%.120s", sh->save_dir, base);
    if (stat(out, &st) == 0) return;

    snprintf(out, cap, "%.380s/%.120s", sh->asset_dir, base);
    if (stat(out, &st) == 0) return;

    char lower[128];
    size_t i = 0;
    for (; base[i] && i + 1 < sizeof(lower); ++i) lower[i] = (char)tolower((unsigned char)base[i]);
    lower[i] = '\0';
    snprintf(out, cap, "%.380s/%.120s", sh->asset_dir, lower);
}

static uint32_t alloc_file_handle(SymbianHost *sh, FILE *fp, const char *path) {
    for (uint32_t i = 1; i < SN_MAX_FILES; ++i) {
        if (!sh->files[i].in_use) {
            sh->files[i].in_use = true;
            sh->files[i].fp = fp;
            snprintf(sh->files[i].path, sizeof(sh->files[i].path), "%.510s", path);
            return 0x280F0000u + i * 16u;
        }
    }
    return 0u;
}

static SnGuestFile *lookup_file_handle(SymbianHost *sh, uint32_t handle) {
    if (handle < 0x280F0010u || handle >= 0x280F0000u + SN_MAX_FILES * 16u) return NULL;
    uint32_t idx = (handle - 0x280F0000u) / 16u;
    if (idx == 0 || idx >= SN_MAX_FILES || !sh->files[idx].in_use) return NULL;
    return &sh->files[idx];
}

/* ============================================================================
 * Bitmaps (FBSCLI / BITGDI) & Symbian MBM RLE Decoder
 * ========================================================================== */

static SnBitmap *find_bitmap_by_obj(SymbianHost *sh, uint32_t obj_va) {
    if (!obj_va || !arm_is_mapped(sh->cpu, obj_va + 4u)) return NULL;
    uint32_t idx = arm_r32(sh->cpu, obj_va + 4u);
    if (idx >= 1u && idx < SN_MAX_BITMAPS && sh->bitmaps[idx].in_use && sh->bitmaps[idx].obj_va == obj_va) {
        return &sh->bitmaps[idx];
    }
    for (uint32_t i = 1; i < SN_MAX_BITMAPS; ++i) {
        if (sh->bitmaps[i].in_use && sh->bitmaps[i].obj_va == obj_va) return &sh->bitmaps[i];
    }
    return NULL;
}

static SnBitmap *alloc_bitmap_slot(SymbianHost *sh, uint32_t obj_va) {
    SnBitmap *existing = find_bitmap_by_obj(sh, obj_va);
    if (existing) {
        if (existing->data_va) {
            symbian_guest_free(sh, existing->data_va);
            existing->data_va = 0;
        }
        return existing;
    }
    for (uint32_t i = 1; i < SN_MAX_BITMAPS; ++i) {
        if (!sh->bitmaps[i].in_use) {
            memset(&sh->bitmaps[i], 0, sizeof(sh->bitmaps[i]));
            sh->bitmaps[i].in_use = true;
            sh->bitmaps[i].obj_va = obj_va;
            arm_w32(sh->cpu, obj_va, sh->bmp_vtable_va);
            arm_w32(sh->cpu, obj_va + 4u, i);
            return &sh->bitmaps[i];
        }
    }
    return NULL;
}

static bool bitmap_create_pixels(SymbianHost *sh, SnBitmap *bm, int32_t w, int32_t h, int32_t mode) {
    if (w <= 0 || h <= 0 || w > 1024 || h > 1024) return false;
    int32_t bpp = 16;
    if (mode == 1) bpp = 1;        /* EGray2 */
    else if (mode == 2) bpp = 2;   /* EGray4 */
    else if (mode == 3) bpp = 4;   /* EGray16 */
    else if (mode == 4) bpp = 8;   /* EGray256 */
    else if (mode == 5) bpp = 4;   /* EColor16 */
    else if (mode == 6) bpp = 8;   /* EColor256 */
    else if (mode == 7) bpp = 16;  /* EColor64K */
    else if (mode == 8) bpp = 24;  /* EColor16M */
    else if (mode == 10) bpp = 16; /* EColor4K (12-bit stored in 16-bit word) */

    int32_t stride = ((w * bpp + 31) / 32) * 4;
    uint32_t sz = (uint32_t)stride * (uint32_t)h;
    uint32_t va = symbian_guest_alloc(sh, sz, true);
    if (!va) return false;

    bm->width = w;
    bm->height = h;
    bm->display_mode = mode;
    bm->bpp = bpp;
    bm->stride = stride;
    bm->data_va = va;
    bm->data_size = sz;
    return true;
}

static void rle24_decode(const uint8_t *src, size_t src_len, uint8_t *dst, size_t dst_len) {
    size_t sp = 0, dp = 0;
    while (sp < src_len && dp < dst_len) {
        int8_t ctrl = (int8_t)src[sp++];
        if (ctrl >= 0) {
            /* Repeat next 3-byte pixel (ctrl + 1) times */
            size_t cnt = (size_t)ctrl + 1u;
            if (sp + 3u > src_len) break;
            uint8_t b0 = src[sp], b1 = src[sp + 1], b2 = src[sp + 2];
            sp += 3u;
            for (size_t i = 0; i < cnt && dp + 3u <= dst_len; ++i) {
                dst[dp++] = b0; dst[dp++] = b1; dst[dp++] = b2;
            }
        } else {
            /* Copy (-ctrl) literal 3-byte pixels */
            size_t cnt = (size_t)(-ctrl);
            size_t bytes = cnt * 3u;
            if (sp + bytes > src_len) bytes = src_len - sp;
            if (dp + bytes > dst_len) bytes = dst_len - dp;
            memcpy(dst + dp, src + sp, bytes);
            sp += bytes;
            dp += bytes;
        }
    }
}

static void rle8_decode(const uint8_t *src, size_t src_len, uint8_t *dst, size_t dst_len) {
    size_t sp = 0, dp = 0;
    while (sp < src_len && dp < dst_len) {
        int8_t ctrl = (int8_t)src[sp++];
        if (ctrl >= 0) {
            size_t cnt = (size_t)ctrl + 1u;
            if (sp >= src_len) break;
            uint8_t val = src[sp++];
            for (size_t i = 0; i < cnt && dp < dst_len; ++i) dst[dp++] = val;
        } else {
            size_t cnt = (size_t)(-ctrl);
            if (sp + cnt > src_len) cnt = src_len - sp;
            if (dp + cnt > dst_len) cnt = dst_len - dp;
            memcpy(dst + dp, src + sp, cnt);
            sp += cnt;
            dp += cnt;
        }
    }
}

static int bitmap_load_mbm(SymbianHost *sh, SnBitmap *bm, const char *guest_path, uint32_t bmp_id) {
    char host_path[512];
    map_guest_path(sh, guest_path, false, host_path, sizeof(host_path));
    FILE *f = fopen(host_path, "rb");
    if (!f) {
        if (sh->verbose) fprintf(stderr, "[mbm] failed to open %s (from %s)\n", host_path, guest_path);
        return -1; /* KErrNotFound */
    }
    fseek(f, 0, SEEK_END);
    long fsz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsz < 24) { fclose(f); return -1; }
    uint8_t *buf = (uint8_t *)malloc((size_t)fsz);
    if (!buf) { fclose(f); return -4; }
    fread(buf, 1, (size_t)fsz, f);
    fclose(f);

    uint32_t trail_off;
    memcpy(&trail_off, buf + 16, 4);
    if (trail_off + 4u > (uint32_t)fsz) { free(buf); return -6; }
    uint32_t cnt;
    memcpy(&cnt, buf + trail_off, 4);
    if (bmp_id >= cnt || trail_off + 4u + (bmp_id + 1u) * 4u > (uint32_t)fsz) {
        free(buf);
        return -1;
    }
    uint32_t bo;
    memcpy(&bo, buf + trail_off + 4u + bmp_id * 4u, 4);
    if (bo + 40u > (uint32_t)fsz) { free(buf); return -6; }

    uint32_t hdr[10];
    memcpy(hdr, buf + bo, 40);
    uint32_t bsz = hdr[0], ssz = hdr[1], w = hdr[2], h = hdr[3];
    uint32_t bpp = hdr[6], comp = hdr[9];
    size_t pay_off = bo + ssz;
    size_t pay_len = (bsz > ssz && pay_off + (bsz - ssz) <= (size_t)fsz) ? (bsz - ssz) : ((size_t)fsz - pay_off);

    if (bpp == 24) {
        /* Decode 24-bit BGR into EColor4K (12-bit 0x0RGB) */
        size_t raw_stride = ((w * 3u + 3u) & ~3u);
        size_t raw_sz = raw_stride * h;
        uint8_t *raw = (uint8_t *)calloc(1, raw_sz);
        if (!raw) { free(buf); return -4; }
        if (comp == 4) {
            /* Symbian 24-bit RLE stores tightly packed BGR triplets without row padding or with row padding */
            rle24_decode(buf + pay_off, pay_len, raw, w * 3u * h);
            if (!bitmap_create_pixels(sh, bm, (int32_t)w, (int32_t)h, 10)) {
                free(raw); free(buf); return -4;
            }
            for (uint32_t y = 0; y < h; ++y) {
                for (uint32_t x = 0; x < w; ++x) {
                    const uint8_t *px = raw + (y * w + x) * 3u;
                    uint16_t b = px[0] >> 4;
                    uint16_t g = px[1] >> 4;
                    uint16_t r = px[2] >> 4;
                    uint16_t c4k = (uint16_t)((r << 8) | (g << 4) | b);
                    arm_w16(sh->cpu, bm->data_va + y * (uint32_t)bm->stride + x * 2u, c4k);
                }
            }
        } else {
            if (pay_len > raw_sz) pay_len = raw_sz;
            memcpy(raw, buf + pay_off, pay_len);
            if (!bitmap_create_pixels(sh, bm, (int32_t)w, (int32_t)h, 10)) {
                free(raw); free(buf); return -4;
            }
            for (uint32_t y = 0; y < h; ++y) {
                for (uint32_t x = 0; x < w; ++x) {
                    const uint8_t *px = raw + y * raw_stride + x * 3u;
                    uint16_t c4k = (uint16_t)(((px[2] >> 4) << 8) | ((px[1] >> 4) << 4) | (px[0] >> 4));
                    arm_w16(sh->cpu, bm->data_va + y * (uint32_t)bm->stride + x * 2u, c4k);
                }
            }
        }
        free(raw);
    } else if (bpp == 1) {
        if (!bitmap_create_pixels(sh, bm, (int32_t)w, (int32_t)h, 1)) { free(buf); return -4; }
        size_t copy_sz = pay_len < bm->data_size ? pay_len : bm->data_size;
        arm_memcpy_to_guest(sh->cpu, bm->data_va, buf + pay_off, copy_sz);
    } else if (bpp == 4) {
        size_t raw_stride = ((w * 4u + 31u) / 32u) * 4u;
        size_t raw_sz = raw_stride * h;
        uint8_t *raw = (uint8_t *)calloc(1, raw_sz);
        if (!raw) { free(buf); return -4; }
        if (comp == 1) rle8_decode(buf + pay_off, pay_len, raw, raw_sz);
        else memcpy(raw, buf + pay_off, pay_len < raw_sz ? pay_len : raw_sz);
        /* Standard EGA 16-color palette -> EColor4K */
        static const uint16_t ega4k[16] = {
            0x000,0x008,0x080,0x088,0x800,0x808,0x880,0xAAA,
            0x555,0x00F,0x0F0,0x0FF,0xF00,0xF0F,0xFF0,0xFFF
        };
        if (!bitmap_create_pixels(sh, bm, (int32_t)w, (int32_t)h, 10)) { free(raw); free(buf); return -4; }
        for (uint32_t y = 0; y < h; ++y) {
            for (uint32_t x = 0; x < w; ++x) {
                uint8_t b = raw[y * raw_stride + (x >> 1)];
                uint8_t idx = (x & 1u) ? (b >> 4) : (b & 0xFu);
                arm_w16(sh->cpu, bm->data_va + y * (uint32_t)bm->stride + x * 2u, ega4k[idx]);
            }
        }
        free(raw);
    } else {
        if (!bitmap_create_pixels(sh, bm, (int32_t)w, (int32_t)h, 10)) { free(buf); return -4; }
    }

    free(buf);
    return 0; /* KErrNone */
}

static void gc_blit_bitmap_masked(SymbianHost *sh, uint32_t gc_va, int32_t dst_x, int32_t dst_y,
                                  uint32_t src_bmp_va, int32_t sx, int32_t sy, int32_t sw, int32_t sh_h,
                                  uint32_t mask_bmp_va, bool invert_mask) {
    SnBitmap *src = find_bitmap_by_obj(sh, src_bmp_va);
    SnBitmap *msk = mask_bmp_va ? find_bitmap_by_obj(sh, mask_bmp_va) : NULL;
    if (!src || !src->data_va) return;
    if (sw <= 0) sw = src->width;
    if (sh_h <= 0) sh_h = src->height;

    SnBitmap *dst_bmp = (gc_va == sh->sys_gc_va) ? NULL : find_bitmap_by_obj(sh, sh->gc_target_bmp_va);
    int32_t dst_w = dst_bmp ? dst_bmp->width : SN_SCREEN_W;
    int32_t dst_h = dst_bmp ? dst_bmp->height : SN_SCREEN_H;

    for (int32_t y = 0; y < sh_h; ++y) {
        int32_t dy = dst_y + y;
        int32_t ry = sy + y;
        if (dy < 0 || dy >= dst_h || ry < 0 || ry >= src->height) continue;
        for (int32_t x = 0; x < sw; ++x) {
            int32_t dx = dst_x + x;
            int32_t rx = sx + x;
            if (dx < 0 || dx >= dst_w || rx < 0 || rx >= src->width) continue;
            if (msk && msk->data_va && rx < msk->width && ry < msk->height && msk->bpp == 1) {
                uint8_t mb = arm_r8(sh->cpu, msk->data_va + (uint32_t)ry * (uint32_t)msk->stride + (uint32_t)(rx >> 3));
                bool bit = ((mb >> (rx & 7)) & 1u) != 0u;
                bool opaque = invert_mask ? bit : !bit;
                if (!opaque) continue;
            }
            uint16_t px = arm_r16(sh->cpu, src->data_va + (uint32_t)ry * (uint32_t)src->stride + (uint32_t)rx * 2u) & 0x0FFFu;
            if (dst_bmp) {
                arm_w16(sh->cpu, dst_bmp->data_va + (uint32_t)dy * (uint32_t)dst_bmp->stride + (uint32_t)dx * 2u, px);
            } else {
                sh->screen_rgb444[dy * SN_SCREEN_W + dx] = px;
            }
        }
    }
    if (!dst_bmp) sh->present_count++;
}

static void gc_blit_bitmap(SymbianHost *sh, uint32_t gc_va, int32_t dst_x, int32_t dst_y,
                           uint32_t src_bmp_va, int32_t sx, int32_t sy, int32_t sw, int32_t sh_h) {
    gc_blit_bitmap_masked(sh, gc_va, dst_x, dst_y, src_bmp_va, sx, sy, sw, sh_h, 0u, false);
}

/* ============================================================================
 * FPA Mixed-Endian Double Helpers (GCC 2.9 arm-epoc-pe ABI)
 * ========================================================================== */

static double fpa_to_double(uint32_t hi, uint32_t lo) {
    uint64_t u = ((uint64_t)hi << 32) | (uint64_t)lo;
    double d;
    memcpy(&d, &u, 8);
    return d;
}

static void double_to_fpa(double d, uint32_t *hi, uint32_t *lo) {
    uint64_t u;
    memcpy(&u, &d, 8);
    *hi = (uint32_t)(u >> 32);
    *lo = (uint32_t)(u & 0xFFFFFFFFu);
}

static float u32_to_float(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t float_to_u32(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

/* ============================================================================
 * Host Initialization & Synthetic VTables
 * ========================================================================== */

static uint32_t emit_swi_stub(ArmCpu *cpu, uint32_t *cursor, uint32_t swi_id) {
    uint32_t va = *cursor;
    arm_w32(cpu, va, 0xEF000000u | (swi_id & 0x00FFFFFFu));
    arm_w32(cpu, va + 4u, 0xE12FFF1Eu);
    *cursor += 8u;
    return va;
}

bool symbian_host_init(SymbianHost *sh, ArmCpu *cpu, E32ImageInfo *img,
                       const char *asset_dir, const char *save_dir,
                       bool deterministic, uint32_t rng_seed, bool verbose) {
    memset(sh, 0, sizeof(*sh));
    sh->cpu = cpu;
    sh->img = img;
    sh->heap_cursor = SN_HEAP_BASE;
    sh->deterministic = deterministic;
    sh->rng_state = rng_seed ? rng_seed : 0x504E4943u;
    sh->virt_usec = 1000000ull + (uint64_t)(sh->rng_state & 0xFFFFu); /* deterministic seed-derived start */
    sh->virt_ticks = 64u;
    sh->verbose = verbose;
    snprintf(sh->asset_dir, sizeof(sh->asset_dir), "%s", asset_dir);
    snprintf(sh->save_dir, sizeof(sh->save_dir), "%s", save_dir);

    /* Emit synthetic SWI stubs in upper trap region (SN_TRAP_BASE + 0x4000) */
    uint32_t sc = SN_TRAP_BASE + 0x4000u;
    uint32_t stub_ret0       = emit_swi_stub(cpu, &sc, SWI_NOP_RET0);
    uint32_t stub_dtor       = emit_swi_stub(cpu, &sc, SWI_OBJ_DTOR);
    uint32_t stub_bmp_dtor   = emit_swi_stub(cpu, &sc, SWI_BMP_DTOR);
    uint32_t stub_gc_brush   = emit_swi_stub(cpu, &sc, SWI_GC_SET_BRUSH);
    uint32_t stub_gc_clear   = emit_swi_stub(cpu, &sc, SWI_GC_CLEAR);
    uint32_t stub_gc_clear_r = emit_swi_stub(cpu, &sc, SWI_GC_CLEAR_RECT);
    uint32_t stub_gc_blt_pt  = emit_swi_stub(cpu, &sc, SWI_GC_BITBLT_PT);
    uint32_t stub_gc_blt_rc  = emit_swi_stub(cpu, &sc, SWI_GC_BITBLT_RECT);
    uint32_t stub_gc_blt_msk = emit_swi_stub(cpu, &sc, SWI_GC_BITBLT_MASKED);
    uint32_t stub_gc_act     = emit_swi_stub(cpu, &sc, SWI_GC_ACTIVATE);
    uint32_t stub_gc_deact   = emit_swi_stub(cpu, &sc, SWI_GC_DEACTIVATE);
    uint32_t stub_aud_open   = emit_swi_stub(cpu, &sc, SWI_AUDIO_OPEN);
    uint32_t stub_aud_pos    = emit_swi_stub(cpu, &sc, SWI_AUDIO_POSITION);
    uint32_t stub_aud_gen    = emit_swi_stub(cpu, &sc, SWI_AUDIO_GENERIC);

    /* Generic dummy vtable (64 slots -> ret 0, slot +8 = dtor) */
    sh->generic_vtable_va = SN_SHIM_BASE + 0x0100u;
    for (uint32_t i = 0; i < 64u; ++i) arm_w32(cpu, sh->generic_vtable_va + i * 4u, stub_ret0);
    arm_w32(cpu, sh->generic_vtable_va + 0x08u, stub_dtor);

    /* CFbsBitmap vtable */
    sh->bmp_vtable_va = SN_SHIM_BASE + 0x0300u;
    for (uint32_t i = 0; i < 16u; ++i) arm_w32(cpu, sh->bmp_vtable_va + i * 4u, stub_ret0);
    arm_w32(cpu, sh->bmp_vtable_va + 0x08u, stub_bmp_dtor);

    /* CWindowGc / CFbsBitGc vtable (slots 0..0xF0) */
    sh->gc_vtable_va = SN_SHIM_BASE + 0x0400u;
    for (uint32_t i = 0; i < 64u; ++i) {
        uint32_t s = emit_swi_stub(cpu, &sc, SWI_GC_UNIMPL_BASE + i);
        arm_w32(cpu, sh->gc_vtable_va + i * 4u, s);
    }
    arm_w32(cpu, sh->gc_vtable_va + 0x08u, stub_dtor);
    arm_w32(cpu, sh->gc_vtable_va + 0x48u, stub_gc_brush);
    arm_w32(cpu, sh->gc_vtable_va + 0xB4u, stub_gc_clear);
    arm_w32(cpu, sh->gc_vtable_va + 0xB8u, stub_gc_clear_r);
    arm_w32(cpu, sh->gc_vtable_va + 0xC0u, stub_gc_blt_pt);
    arm_w32(cpu, sh->gc_vtable_va + 0xC4u, stub_gc_blt_rc);
    arm_w32(cpu, sh->gc_vtable_va + 0xC8u, stub_gc_blt_msk);
    arm_w32(cpu, sh->gc_vtable_va + 0xD8u, stub_gc_act);
    arm_w32(cpu, sh->gc_vtable_va + 0xDCu, stub_gc_deact);

    /* SystemGc singleton object & dummy RWindow */
    sh->sys_gc_va = SN_SHIM_BASE + 0x0800u;
    arm_w32(cpu, sh->sys_gc_va, sh->gc_vtable_va);

    sh->win_vtable_va = sh->generic_vtable_va;
    sh->win_obj_va = SN_SHIM_BASE + 0x0840u;
    arm_w32(cpu, sh->win_obj_va, sh->win_vtable_va);

    /* CMdaAudioOutputStream vtable + TInt64 position cell */
    sh->audio_vtable_va = SN_SHIM_BASE + 0x0900u;
    for (uint32_t i = 0; i < 32u; ++i) arm_w32(cpu, sh->audio_vtable_va + i * 4u, stub_aud_gen);
    arm_w32(cpu, sh->audio_vtable_va + 0x08u, stub_dtor);
    arm_w32(cpu, sh->audio_vtable_va + 0x10u, stub_aud_open);
    arm_w32(cpu, sh->audio_vtable_va + 0x2Cu, stub_aud_pos);
    sh->audio_pos_va = SN_SHIM_BASE + 0x0A00u;
    arm_w32(cpu, sh->audio_pos_va, 0);
    arm_w32(cpu, sh->audio_pos_va + 4u, 0);

    cpu->swi_fn = symbian_swi_dispatch;
    cpu->swi_user = sh;
    return true;
}

void symbian_host_destroy(SymbianHost *sh) {
    for (uint32_t i = 1; i < SN_MAX_FILES; ++i) {
        if (sh->files[i].in_use && sh->files[i].fp) {
            fclose(sh->files[i].fp);
            sh->files[i].fp = NULL;
            sh->files[i].in_use = false;
        }
    }
    free(sh->blocks);
    sh->blocks = NULL;
    sh->block_count = 0;
    sh->block_cap = 0;
}

/* ============================================================================
 * SWI Dispatch (IAT Traps + Synthetic VTable Stubs)
 * ========================================================================== */

static void log_unimpl_once(SymbianHost *sh, uint32_t key, const char *fmt, const char *s, uint32_t v) {
    for (uint32_t i = 0; i < sh->unimpl_count; ++i) {
        if (sh->unimpl_seen[i] == key) return;
    }
    if (sh->unimpl_count < 64u) sh->unimpl_seen[sh->unimpl_count++] = key;
    if (sh->verbose) fprintf(stderr, fmt, s, v);
}

static void handle_euser(SymbianHost *sh, ArmCpu *cpu, uint32_t ord) {
    switch (ord) {
        case 1: { /* memset(dst, val, len) */
            uint32_t dst = cpu->r[0], val = cpu->r[1] & 0xFFu, len = cpu->r[2];
            if (dst && len) arm_memset_guest(cpu, dst, (uint8_t)val, len);
            cpu->r[0] = dst;
            return;
        }
        case 2: { /* memcpy(dst, src, len) */
            uint32_t dst = cpu->r[0], src = cpu->r[1], len = cpu->r[2];
            if (dst && src && len) {
                uint8_t *tmp = (uint8_t *)malloc(len);
                if (tmp) {
                    arm_memcpy_from_guest(cpu, tmp, src, len);
                    arm_memcpy_to_guest(cpu, dst, tmp, len);
                    free(tmp);
                }
            }
            cpu->r[0] = dst;
            return;
        }
        case 3:    /* CBase::newL(unsigned int) */
        case 1582: /* CBase::operator new(unsigned int) */
            cpu->r[0] = symbian_guest_alloc(sh, cpu->r[0], true);
            return;
        case 35:   /* User::AllocL(int) */
        case 1507: /* __builtin_vec_new(unsigned int) */
            cpu->r[0] = symbian_guest_alloc(sh, cpu->r[0], true);
            return;
        case 1504: /* __builtin_delete */
        case 1506: /* __builtin_vec_delete */
            symbian_guest_free(sh, cpu->r[0]);
            return;
        case 411: /* Mem::FillZ(void*, int) */
            if (cpu->r[0] && cpu->r[1]) arm_memset_guest(cpu, cpu->r[0], 0, cpu->r[1]);
            return;
        case 13:  /* CActiveScheduler::Add(CActive*) */
        case 21:  /* User::After(usec) */
        case 151: /* RTimer::Cancel() */
        case 172: /* RHandleBase::Close() */
        case 284: /* RTimer::CreateLocal() */
        case 962: /* CActive::RunError(int) */
        case 1164:/* TTrap::UnTrap() */
        case 1262:/* CBase::~CBase() */
        case 1265:/* CActive::~CActive() */
        case 1359:/* CBase::CBase() */
        case 1395:/* CActive::CActive(int) */
            if (ord == 284 || ord == 962) cpu->r[0] = 0;
            return;
        case 23: { /* RTimer::After(TRequestStatus& aStatus, TTimeIntervalMicroSeconds32) */
            uint32_t st = cpu->r[1];
            if (st && arm_is_mapped(cpu, st)) arm_w32(cpu, st, 0); /* KErrNone */
            return;
        }
        case 152: { /* CActive::Cancel() */
            uint32_t obj = cpu->r[0];
            if (obj && arm_is_mapped(cpu, obj + 8u)) arm_w32(cpu, obj + 8u, 0);
            if (obj == sh->periodic_obj_va) sh->periodic_active = false;
            return;
        }
        case 979: { /* CActive::SetActive() */
            uint32_t obj = cpu->r[0];
            if (obj && arm_is_mapped(cpu, obj + 8u)) arm_w32(cpu, obj + 8u, 1);
            return;
        }
        case 397: /* User::Exit(int) */
            sh->exit_requested = true;
            sh->exit_code = (int)cpu->r[0];
            cpu->halted = true;
            return;
        case 809: { /* User::Panic(const TDesC16&, int) */
            char msg[128];
            des16_read_ascii(cpu, cpu->r[0], msg, sizeof(msg));
            fprintf(stderr, "[symbian] User::Panic(\"%s\", %d) at LR=0x%08X\n", msg, (int)cpu->r[1], cpu->r[14]);
            sh->exit_requested = true;
            sh->exit_code = (int)cpu->r[1] ? (int)cpu->r[1] : -1;
            cpu->faulted = true;
            cpu->fault_pc = cpu->r[14];
            cpu->fault_lr = cpu->r[14];
            snprintf(cpu->fault_msg, sizeof(cpu->fault_msg), "User::Panic(%.96s, %d)", msg, (int)cpu->r[1]);
            cpu->halted = true;
            return;
        }
        case 625: /* User::Language() -> 1 (ELangEnglish) */
            cpu->r[0] = 1u;
            return;
        case 627: /* User::LeaveIfError(int) */
            if ((int32_t)cpu->r[0] < 0 && sh->verbose) {
                fprintf(stderr, "[symbian] User::LeaveIfError(%d) at LR=0x%08X\n", (int32_t)cpu->r[0], cpu->r[14]);
            }
            return;
        case 531: { /* TTime::HomeTime() -> writes 64-bit usec to [r0] */
            uint32_t dst = cpu->r[0];
            if (dst && arm_is_mapped(cpu, dst)) {
                arm_w32(cpu, dst, (uint32_t)(sh->virt_usec & 0xFFFFFFFFu));
                arm_w32(cpu, dst + 4u, (uint32_t)(sh->virt_usec >> 32));
            }
            return;
        }
        case 1137: /* User::TickCount() -> 64 Hz deterministic tick count */
            cpu->r[0] = sh->virt_ticks;
            return;
        case 738: { /* CPeriodic::NewL(int aPriority) */
            uint32_t obj = symbian_guest_alloc(sh, 0x40u, true);
            arm_w32(cpu, obj, sh->generic_vtable_va);
            sh->periodic_obj_va = obj;
            cpu->r[0] = obj;
            return;
        }
        case 1111: { /* CPeriodic::Start(delay, interval, TCallBack{fn=r3, ptr=[sp]}) */
            uint32_t obj = cpu->r[0];
            sh->periodic_obj_va = obj;
            sh->periodic_delay_us = cpu->r[1];
            sh->periodic_interval_us = cpu->r[2];
            sh->periodic_has_timing = true;
            sh->periodic_fn_va = cpu->r[3];
            sh->periodic_arg_va = arm_r32(cpu, cpu->r[13]);
            sh->periodic_active = true;
            if (obj && arm_is_mapped(cpu, obj + 8u)) arm_w32(cpu, obj + 8u, 1u);
            if (sh->verbose && sh->frame_index == 0) {
                printf("[symbian] CPeriodic::Start(obj=0x%08X, delay_us=%u, interval_us=%u, fn=0x%08X, arg=0x%08X)\n",
                       obj, sh->periodic_delay_us, sh->periodic_interval_us,
                       sh->periodic_fn_va, sh->periodic_arg_va);
            }
            return;
        }
        case 1148: { /* TTrap::Trap(int& aResult) -> returns 0 (normal path), sets *aResult = 0 */
            uint32_t res_va = cpu->r[1];
            if (res_va && arm_is_mapped(cpu, res_va)) arm_w32(cpu, res_va, 0);
            cpu->r[0] = 0;
            return;
        }
        case 858: /* CleanupStack::PushL(CBase*) */
            if (sh->cleanup_top < SN_MAX_CLEANUP) sh->cleanup_stack[sh->cleanup_top++] = cpu->r[0];
            return;
        case 828: /* CleanupStack::Pop() */
            if (sh->cleanup_top > 0) sh->cleanup_top--;
            return;
        case 824: /* CleanupStack::PopAndDestroy() */
            if (sh->cleanup_top > 0) sh->cleanup_top--;
            return;
        case 825: { /* CleanupStack::PopAndDestroy(int count) */
            uint32_t cnt = cpu->r[0];
            if (cnt > sh->cleanup_top) sh->cleanup_top = 0;
            else sh->cleanup_top -= cnt;
            return;
        }
        case 1373: { /* TRect::TRect(int x1, int y1, int x2, int y2) -> r0=this, r1..r3, [sp] */
            uint32_t r = cpu->r[0];
            arm_w32(cpu, r + 0, cpu->r[1]);
            arm_w32(cpu, r + 4, cpu->r[2]);
            arm_w32(cpu, r + 8, cpu->r[3]);
            arm_w32(cpu, r + 12, arm_r32(cpu, cpu->r[13]));
            cpu->r[0] = r;
            return;
        }
        case 1370: { /* TRect::TRect(const TSize&) */
            uint32_t r = cpu->r[0], sz = cpu->r[1];
            arm_w32(cpu, r + 0, 0);
            arm_w32(cpu, r + 4, 0);
            arm_w32(cpu, r + 8, arm_r32(cpu, sz));
            arm_w32(cpu, r + 12, arm_r32(cpu, sz + 4));
            cpu->r[0] = r;
            return;
        }
        case 711: { /* TRect::Move(int dx, int dy) */
            uint32_t r = cpu->r[0];
            int32_t dx = (int32_t)cpu->r[1], dy = (int32_t)cpu->r[2];
            arm_w32(cpu, r + 0, (uint32_t)((int32_t)arm_r32(cpu, r + 0) + dx));
            arm_w32(cpu, r + 4, (uint32_t)((int32_t)arm_r32(cpu, r + 4) + dy));
            arm_w32(cpu, r + 8, (uint32_t)((int32_t)arm_r32(cpu, r + 8) + dx));
            arm_w32(cpu, r + 12, (uint32_t)((int32_t)arm_r32(cpu, r + 12) + dy));
            return;
        }
        /* Descriptors */
        case 1366: { /* TPtr8::TPtr8(u8* buf, int maxLen) */
            uint32_t self = cpu->r[0];
            arm_w32(cpu, self + 0, (2u << 28) | 0u);
            arm_w32(cpu, self + 4, cpu->r[2]);
            arm_w32(cpu, self + 8, cpu->r[1]);
            cpu->r[0] = self;
            return;
        }
        case 1367: { /* TPtr8::TPtr8(u8* buf, int len, int maxLen) */
            uint32_t self = cpu->r[0];
            arm_w32(cpu, self + 0, (2u << 28) | (cpu->r[2] & 0x0FFFFFFFu));
            arm_w32(cpu, self + 4, cpu->r[3]);
            arm_w32(cpu, self + 8, cpu->r[1]);
            cpu->r[0] = self;
            return;
        }
        case 1381: { /* TPtr16::TPtr16(u16* buf, int maxLen) */
            uint32_t self = cpu->r[0];
            arm_w32(cpu, self + 0, (2u << 28) | 0u);
            arm_w32(cpu, self + 4, cpu->r[2]);
            arm_w32(cpu, self + 8, cpu->r[1]);
            cpu->r[0] = self;
            return;
        }
        case 1382: { /* TPtr16::TPtr16(u16* buf, int len, int maxLen) */
            uint32_t self = cpu->r[0];
            arm_w32(cpu, self + 0, (2u << 28) | (cpu->r[2] & 0x0FFFFFFFu));
            arm_w32(cpu, self + 4, cpu->r[3]);
            arm_w32(cpu, self + 8, cpu->r[1]);
            cpu->r[0] = self;
            return;
        }
        case 1407: { /* TPtrC16::TPtrC16(const u16* zstr) */
            uint32_t self = cpu->r[0], str = cpu->r[1];
            uint32_t len = 0;
            while (str && len < 4096u && arm_r16(cpu, str + len * 2u) != 0) len++;
            arm_w32(cpu, self + 0, (1u << 28) | len);
            arm_w32(cpu, self + 4, str);
            cpu->r[0] = self;
            return;
        }
        case 1283: /* TBufBase16::TBufBase16(int maxLen) */
        case 1431: { /* TBufBase8::TBufBase8(int maxLen) */
            uint32_t self = cpu->r[0];
            arm_w32(cpu, self + 0, (3u << 28) | 0u);
            arm_w32(cpu, self + 4, cpu->r[1]);
            cpu->r[0] = self;
            return;
        }
        case 998: /* TDes8::SetLength(int) */
            des_set_len(cpu, cpu->r[0], cpu->r[1]);
            return;
        case 851: { /* TDes8::PtrZ() */
            uint32_t ptr = 0, len = 0;
            if (des_get_info(cpu, cpu->r[0], &ptr, &len, NULL)) {
                arm_w8(cpu, ptr + len, 0);
            }
            cpu->r[0] = ptr;
            return;
        }
        case 467: /* TDes16::Format(...) */
            des_set_len(cpu, cpu->r[0], 0);
            return;
        /* TInt64 */
        case 1379: { /* TInt64::TInt64(int) */
            int64_t v = (int64_t)(int32_t)cpu->r[1];
            arm_w32(cpu, cpu->r[0], (uint32_t)((uint64_t)v & 0xFFFFFFFFu));
            arm_w32(cpu, cpu->r[0] + 4u, (uint32_t)((uint64_t)v >> 32));
            return;
        }
        case 501: /* TInt64::GetTInt() const */
            cpu->r[0] = arm_r32(cpu, cpu->r[0]);
            return;
        case 1515: { /* TInt64::operator/(const TInt64&) const -> sret in r0, this in r1, rhs in r2 */
            uint32_t sret = cpu->r[0], a_va = cpu->r[1], b_va = cpu->r[2];
            int64_t a = (int64_t)(((uint64_t)arm_r32(cpu, a_va + 4u) << 32) | arm_r32(cpu, a_va));
            int64_t b = (int64_t)(((uint64_t)arm_r32(cpu, b_va + 4u) << 32) | arm_r32(cpu, b_va));
            int64_t q = 0;
            if (b != 0) {
                if (a == INT64_MIN && b == -1) q = INT64_MIN;
                else q = a / b;
            }
            arm_w32(cpu, sret, (uint32_t)((uint64_t)q & 0xFFFFFFFFu));
            arm_w32(cpu, sret + 4u, (uint32_t)((uint64_t)q >> 32));
            cpu->r[0] = sret;
            return;
        }
        case 1575: { /* TInt64::operator!=(const TInt64&) const */
            uint32_t a_va = cpu->r[0], b_va = cpu->r[1];
            bool neq = (arm_r32(cpu, a_va) != arm_r32(cpu, b_va)) ||
                       (arm_r32(cpu, a_va + 4u) != arm_r32(cpu, b_va + 4u));
            cpu->r[0] = neq ? 1u : 0u;
            return;
        }
        /* Math & deterministic RNG */
        case 869: { /* Math::Rand(TInt64& aSeed) */
            uint32_t seed_va = cpu->r[0];
            uint64_t s = ((uint64_t)arm_r32(cpu, seed_va + 4u) << 32) | arm_r32(cpu, seed_va);
            s = s * 6364136223846793005ull + 1442695040888963407ull;
            arm_w32(cpu, seed_va, (uint32_t)(s & 0xFFFFFFFFu));
            arm_w32(cpu, seed_va + 4u, (uint32_t)(s >> 32));
            cpu->r[0] = (uint32_t)((s >> 32) & 0x7FFFFFFFu);
            return;
        }
        case 1082: { /* Math::Sin(double& aTrg, const double& aSrc) */
            uint32_t trg = cpu->r[0], src = cpu->r[1];
            double x = fpa_to_double(arm_r32(cpu, src), arm_r32(cpu, src + 4u));
            double res = sin(x);
            uint32_t hi, lo;
            double_to_fpa(res, &hi, &lo);
            arm_w32(cpu, trg, hi);
            arm_w32(cpu, trg + 4u, lo);
            cpu->r[0] = 0;
            return;
        }
        /* Integer & Soft-Float GCC 2.9 helpers */
        case 1514: { /* __divsi3 */
            int32_t a = (int32_t)cpu->r[0], b = (int32_t)cpu->r[1];
            if (b == 0) cpu->r[0] = 0u;
            else if (a == INT32_MIN && b == -1) cpu->r[0] = (uint32_t)INT32_MIN;
            else cpu->r[0] = (uint32_t)(a / b);
            return;
        }
        case 1569: { /* __modsi3 */
            int32_t a = (int32_t)cpu->r[0], b = (int32_t)cpu->r[1];
            if (b == 0 || (a == INT32_MIN && b == -1)) cpu->r[0] = 0u;
            else cpu->r[0] = (uint32_t)(a % b);
            return;
        }
        case 1616: { /* __udivsi3 */
            uint32_t a = cpu->r[0], b = cpu->r[1];
            cpu->r[0] = (b != 0) ? (a / b) : 0u;
            return;
        }
        case 1454: double_to_fpa(fpa_to_double(cpu->r[0], cpu->r[1]) + fpa_to_double(cpu->r[2], cpu->r[3]), &cpu->r[0], &cpu->r[1]); return;
        case 1613: double_to_fpa(fpa_to_double(cpu->r[0], cpu->r[1]) - fpa_to_double(cpu->r[2], cpu->r[3]), &cpu->r[0], &cpu->r[1]); return;
        case 1570: double_to_fpa(fpa_to_double(cpu->r[0], cpu->r[1]) * fpa_to_double(cpu->r[2], cpu->r[3]), &cpu->r[0], &cpu->r[1]); return;
        case 1512: double_to_fpa(fpa_to_double(cpu->r[0], cpu->r[1]) / fpa_to_double(cpu->r[2], cpu->r[3]), &cpu->r[0], &cpu->r[1]); return;
        case 1579: double_to_fpa(-fpa_to_double(cpu->r[0], cpu->r[1]), &cpu->r[0], &cpu->r[1]); return;
        case 1526: cpu->r[0] = (uint32_t)(int32_t)fpa_to_double(cpu->r[0], cpu->r[1]); return;
        case 1528: double_to_fpa((double)(int32_t)cpu->r[0], &cpu->r[0], &cpu->r[1]); return;
        case 1531: /* __gedf2 (NaN -> -1) */
        case 1534: { /* __gtdf2 (NaN -> -1) */
            double a = fpa_to_double(cpu->r[0], cpu->r[1]);
            double b = fpa_to_double(cpu->r[2], cpu->r[3]);
            if (isnan(a) || isnan(b)) cpu->r[0] = (uint32_t)-1;
            else cpu->r[0] = (a < b) ? (uint32_t)-1 : ((a > b) ? 1u : 0u);
            return;
        }
        case 1537: /* __ledf2 (NaN -> +1) */
        case 1541: /* __ltdf2 (NaN -> +1) */
        case 1578: { /* __nedf2 (NaN -> +1) */
            double a = fpa_to_double(cpu->r[0], cpu->r[1]);
            double b = fpa_to_double(cpu->r[2], cpu->r[3]);
            if (isnan(a) || isnan(b)) cpu->r[0] = 1u;
            else cpu->r[0] = (a < b) ? (uint32_t)-1 : ((a > b) ? 1u : 0u);
            return;
        }
        case 1455: cpu->r[0] = float_to_u32(u32_to_float(cpu->r[0]) + u32_to_float(cpu->r[1])); return;
        case 1614: cpu->r[0] = float_to_u32(u32_to_float(cpu->r[0]) - u32_to_float(cpu->r[1])); return;
        case 1571: cpu->r[0] = float_to_u32(u32_to_float(cpu->r[0]) * u32_to_float(cpu->r[1])); return;
        case 1527: cpu->r[0] = (uint32_t)(int32_t)u32_to_float(cpu->r[0]); return;
        case 1529: cpu->r[0] = float_to_u32((float)(int32_t)cpu->r[0]); return;
        case 1535: { /* __gtsf2 (NaN -> -1) */
            float a = u32_to_float(cpu->r[0]), b = u32_to_float(cpu->r[1]);
            if (isnan(a) || isnan(b)) cpu->r[0] = (uint32_t)-1;
            else cpu->r[0] = (a < b) ? (uint32_t)-1 : ((a > b) ? 1u : 0u);
            return;
        }
        case 1538: { /* __lesf2 (NaN -> +1) */
            float a = u32_to_float(cpu->r[0]), b = u32_to_float(cpu->r[1]);
            if (isnan(a) || isnan(b)) cpu->r[0] = 1u;
            else cpu->r[0] = (a < b) ? (uint32_t)-1 : ((a > b) ? 1u : 0u);
            return;
        }
        case 1611: /* __pure_virtual */
            fprintf(stderr, "[symbian] __pure_virtual called at LR=0x%08X\n", cpu->r[14]);
            cpu->halted = true;
            return;
        default:
            log_unimpl_once(sh, (1u << 16) | ord, "[shim] unimplemented %s ord %u\n", "EUSER", ord);
            cpu->r[0] = 0;
            return;
    }
}

static void handle_efsrv(SymbianHost *sh, ArmCpu *cpu, uint32_t ord) {
    switch (ord) {
        case 18: /* RFs::Connect(int) */
            arm_w32(cpu, cpu->r[0], 0x280E0001u);
            cpu->r[0] = 0;
            return;
        case 15: { /* RFsBase::Close() */
            uint32_t h = arm_r32(cpu, cpu->r[0]);
            SnGuestFile *gf = lookup_file_handle(sh, h);
            if (gf) {
                if (gf->fp) fclose(gf->fp);
                gf->fp = NULL;
                gf->in_use = false;
            }
            arm_w32(cpu, cpu->r[0], 0);
            return;
        }
        case 86: { /* RFs::MkDir */
            SN_MKDIR(sh->save_dir);
            cpu->r[0] = 0;
            return;
        }
        case 29: { /* RFs::Delete */
            char gpath[256], hpath[512];
            des16_read_ascii(cpu, cpu->r[1], gpath, sizeof(gpath));
            map_guest_path(sh, gpath, true, hpath, sizeof(hpath));
            remove(hpath);
            cpu->r[0] = 0;
            return;
        }
        case 121: /* RFile::Open(RFs&, const TDesC16&, unsigned int mode) */
        case 25: { /* RFile::Create(RFs&, const TDesC16&, unsigned int mode) */
            uint32_t rfile_va = cpu->r[0];
            uint32_t mode = cpu->r[3];
            char gpath[256], hpath[512];
            des16_read_ascii(cpu, cpu->r[2], gpath, sizeof(gpath));
            bool is_create = (ord == 25);
            bool is_write = is_create || ((mode & 0x200u) != 0u); /* EFileWrite = 0x200 */
            map_guest_path(sh, gpath, is_write, hpath, sizeof(hpath));
            FILE *fp = fopen(hpath, is_create ? "w+b" : (is_write ? "r+b" : "rb"));
            if (!fp) {
                if (sh->verbose) fprintf(stderr, "[efsrv] %s FAILED: '%s' -> '%s'\n", is_create ? "Create" : "Open", gpath, hpath);
                cpu->r[0] = (uint32_t)-1; /* KErrNotFound */
                return;
            }
            uint32_t h = alloc_file_handle(sh, fp, hpath);
            if (h == 0u) {
                fclose(fp);
                cpu->r[0] = (uint32_t)-4; /* KErrNoMemory */
                return;
            }
            arm_w32(cpu, rfile_va, h);
            if (sh->verbose) printf("[efsrv] %s OK: '%s' -> '%s'\n", is_create ? "Create" : "Open", gpath, hpath);
            cpu->r[0] = 0;
            return;
        }
        case 136: /* RFile::Read(TDes8&) */
        case 138: { /* RFile::Read(TDes8&, int len) */
            SnGuestFile *gf = lookup_file_handle(sh, arm_r32(cpu, cpu->r[0]));
            if (!gf || !gf->fp) { cpu->r[0] = (uint32_t)-9; return; }
            uint32_t ptr = 0, len = 0, max_len = 0;
            if (!des_get_info(cpu, cpu->r[1], &ptr, &len, &max_len)) { cpu->r[0] = (uint32_t)-6; return; }
            uint32_t want = (ord == 138) ? cpu->r[2] : max_len;
            if (want > max_len) want = max_len;
            uint8_t *tmp = want ? (uint8_t *)malloc(want) : NULL;
            size_t got = (want && tmp) ? fread(tmp, 1, want, gf->fp) : 0;
            if (got && tmp) arm_memcpy_to_guest(cpu, ptr, tmp, got);
            free(tmp);
            des_set_len(cpu, cpu->r[1], (uint32_t)got);
            cpu->r[0] = 0;
            return;
        }
        case 196: { /* RFile::Write(const TDesC8&, int len) */
            SnGuestFile *gf = lookup_file_handle(sh, arm_r32(cpu, cpu->r[0]));
            if (!gf || !gf->fp) { cpu->r[0] = (uint32_t)-9; return; }
            uint32_t ptr = 0, len = 0;
            if (!des_get_info(cpu, cpu->r[1], &ptr, &len, NULL)) { cpu->r[0] = (uint32_t)-6; return; }
            uint32_t want = cpu->r[2];
            if (want > len) want = len;
            uint8_t *tmp = want ? (uint8_t *)malloc(want) : NULL;
            if (want && tmp) {
                arm_memcpy_from_guest(cpu, tmp, ptr, want);
                fwrite(tmp, 1, want, gf->fp);
            }
            free(tmp);
            cpu->r[0] = 0;
            return;
        }
        case 162: { /* RFile::Seek(TSeek aMode, TInt& aPos) - f32file.h: ESeekStart=1, ESeekCurrent=2, ESeekEnd=3 */
            SnGuestFile *gf = lookup_file_handle(sh, arm_r32(cpu, cpu->r[0]));
            if (!gf || !gf->fp) { cpu->r[0] = (uint32_t)-9; return; }
            uint32_t mode = cpu->r[1];
            uint32_t pos_va = cpu->r[2];
            int32_t off = (int32_t)arm_r32(cpu, pos_va);
            int whence = (mode == 2) ? SEEK_CUR : ((mode == 3) ? SEEK_END : SEEK_SET);
            fseek(gf->fp, off, whence);
            long cur = ftell(gf->fp);
            arm_w32(cpu, pos_va, (uint32_t)cur);
            cpu->r[0] = 0;
            return;
        }
        case 185: { /* RFile::Size(TInt& aSize) */
            SnGuestFile *gf = lookup_file_handle(sh, arm_r32(cpu, cpu->r[0]));
            if (!gf || !gf->fp) { cpu->r[0] = (uint32_t)-9; return; }
            long cur = ftell(gf->fp);
            fseek(gf->fp, 0, SEEK_END);
            long sz = ftell(gf->fp);
            fseek(gf->fp, cur, SEEK_SET);
            arm_w32(cpu, cpu->r[1], (uint32_t)sz);
            cpu->r[0] = 0;
            return;
        }
        case 50: { /* RFile::Flush() */
            SnGuestFile *gf = lookup_file_handle(sh, arm_r32(cpu, cpu->r[0]));
            if (gf && gf->fp) fflush(gf->fp);
            cpu->r[0] = 0;
            return;
        }
        case 179: /* RFile::SetSize(int) */
            cpu->r[0] = 0;
            return;
        default:
            log_unimpl_once(sh, (2u << 16) | ord, "[shim] unimplemented %s ord %u\n", "EFSRV", ord);
            cpu->r[0] = 0;
            return;
    }
}

static void handle_fbscli(SymbianHost *sh, ArmCpu *cpu, uint32_t ord) {
    switch (ord) {
        case 135: { /* CFbsBitmap::CFbsBitmap() */
            uint32_t obj = cpu->r[0];
            alloc_bitmap_slot(sh, obj);
            cpu->r[0] = obj;
            return;
        }
        case 16: { /* CFbsBitmap::Create(const TSize&, TDisplayMode) */
            SnBitmap *bm = alloc_bitmap_slot(sh, cpu->r[0]);
            int32_t w = (int32_t)arm_r32(cpu, cpu->r[1]);
            int32_t h = (int32_t)arm_r32(cpu, cpu->r[1] + 4u);
            int32_t mode = (int32_t)cpu->r[2];
            cpu->r[0] = (bm && bitmap_create_pixels(sh, bm, w, h, mode)) ? 0u : (uint32_t)-4;
            return;
        }
        case 17: { /* CFbsBitmap::DataAddress() const */
            SnBitmap *bm = find_bitmap_by_obj(sh, cpu->r[0]);
            cpu->r[0] = bm ? bm->data_va : 0u;
            return;
        }
        case 21: { /* CFbsBitmap::DisplayMode() const */
            SnBitmap *bm = find_bitmap_by_obj(sh, cpu->r[0]);
            cpu->r[0] = bm ? (uint32_t)bm->display_mode : 10u;
            return;
        }
        case 55: { /* CFbsBitmap::Header() const -> sret in r0, this in r1 */
            uint32_t sret = cpu->r[0];
            SnBitmap *bm = find_bitmap_by_obj(sh, cpu->r[1]);
            arm_memset_guest(cpu, sret, 0, 40u);
            if (bm) {
                arm_w32(cpu, sret + 0, bm->data_size + 40u);
                arm_w32(cpu, sret + 4, 40u);
                arm_w32(cpu, sret + 8, (uint32_t)bm->width);
                arm_w32(cpu, sret + 12, (uint32_t)bm->height);
                arm_w32(cpu, sret + 24, (uint32_t)bm->bpp);
                arm_w32(cpu, sret + 28, (bm->display_mode >= 5) ? 1u : 0u);
            }
            cpu->r[0] = sret;
            return;
        }
        case 110: { /* CFbsBitmap::SizeInPixels() const -> sret in r0, this in r1 */
            uint32_t sret = cpu->r[0];
            SnBitmap *bm = find_bitmap_by_obj(sh, cpu->r[1]);
            arm_w32(cpu, sret + 0, bm ? (uint32_t)bm->width : 0u);
            arm_w32(cpu, sret + 4, bm ? (uint32_t)bm->height : 0u);
            cpu->r[0] = sret;
            return;
        }
        case 156: { /* CFbsBitmap::Load(const TDesC16& file, TInt32 id, TBool share) */
            SnBitmap *bm = alloc_bitmap_slot(sh, cpu->r[0]);
            char gpath[256];
            des16_read_ascii(cpu, cpu->r[1], gpath, sizeof(gpath));
            uint32_t id = cpu->r[2];
            int err = bm ? bitmap_load_mbm(sh, bm, gpath, id) : -4;
            if (sh->verbose) {
                printf("[fbs] Load('%s', id=%u) -> err=%d (%dx%d)\n",
                       gpath, id, err, bm ? bm->width : 0, bm ? bm->height : 0);
            }
            cpu->r[0] = (uint32_t)err;
            return;
        }
        default:
            log_unimpl_once(sh, (3u << 16) | ord, "[shim] unimplemented %s ord %u\n", "FBSCLI", ord);
            cpu->r[0] = 0;
            return;
    }
}

static void handle_bitgdi(SymbianHost *sh, ArmCpu *cpu, uint32_t ord) {
    switch (ord) {
        case 170: { /* CFbsBitmapDevice::NewL(CFbsBitmap*) */
            uint32_t dev = symbian_guest_alloc(sh, 0x20u, true);
            arm_w32(cpu, dev, sh->generic_vtable_va);
            arm_w32(cpu, dev + 4u, cpu->r[0]); /* store target CFbsBitmap* */
            cpu->r[0] = dev;
            return;
        }
        case 23: { /* CFbsDevice::CreateContext(CFbsBitGc*& aGc) */
            uint32_t dev = cpu->r[0];
            uint32_t out_gc_ptr = cpu->r[1];
            uint32_t gc = symbian_guest_alloc(sh, 0x20u, true);
            arm_w32(cpu, gc, sh->gc_vtable_va);
            uint32_t bmp_va = dev ? arm_r32(cpu, dev + 4u) : 0u;
            arm_w32(cpu, gc + 4u, bmp_va);
            sh->gc_target_bmp_va = bmp_va;
            if (out_gc_ptr) arm_w32(cpu, out_gc_ptr, gc);
            cpu->r[0] = 0;
            return;
        }
        case 2: { /* CFbsBitGc::Activate(CFbsDevice*) */
            uint32_t gc = cpu->r[0], dev = cpu->r[1];
            uint32_t bmp_va = dev ? arm_r32(cpu, dev + 4u) : 0u;
            if (gc) arm_w32(cpu, gc + 4u, bmp_va);
            sh->gc_target_bmp_va = bmp_va;
            return;
        }
        case 112: /* SetDitherOrigin */
        case 120: /* SetShadowMode */
        case 123: /* SetUserDisplayMode */
            return;
        default:
            log_unimpl_once(sh, (4u << 16) | ord, "[shim] unimplemented %s ord %u\n", "BITGDI", ord);
            cpu->r[0] = 0;
            return;
    }
}

static void handle_estlib(SymbianHost *sh, ArmCpu *cpu, uint32_t ord) {
    (void)sh;
    switch (ord) {
        case 9: { /* strlen */
            uint32_t s = cpu->r[0], n = 0;
            while (s && arm_r8(cpu, s + n) != 0) n++;
            cpu->r[0] = n;
            return;
        }
        case 181: { /* strcpy */
            uint32_t dst = cpu->r[0], src = cpu->r[1], n = 0;
            while (1) {
                uint8_t c = arm_r8(cpu, src + n);
                arm_w8(cpu, dst + n, c);
                if (c == 0) break;
                n++;
            }
            cpu->r[0] = dst;
            return;
        }
        case 40: { /* sqrt(double) */
            double x = fpa_to_double(cpu->r[0], cpu->r[1]);
            double_to_fpa(sqrt(x), &cpu->r[0], &cpu->r[1]);
            return;
        }
        default:
            cpu->r[0] = 0;
            return;
    }
}

static void handle_ui(SymbianHost *sh, ArmCpu *cpu, const char *stem, uint32_t ord) {
    if (strcmp(stem, "CONE") == 0) {
        switch (ord) {
            case 226: /* CCoeControl::SystemGc() const */
                sh->gc_target_bmp_va = 0u;
                cpu->r[0] = sh->sys_gc_va;
                return;
            case 55:  /* CCoeControl::DrawableWindow() const */
                cpu->r[0] = sh->win_obj_va;
                return;
            case 236: /* CCoeControl::CCoeControl() */
                cpu->r[0] = cpu->r[0];
                return;
            case 3:   /* ActivateL */
            case 12:  /* AddToStackL */
            case 40:  /* CreateWindowL */
            case 167: /* RemoveFromStack */
            case 232: /* ~CCoeControl */
            case 315: /* SetMopParent */
            case 318: /* SetExtentToWholeScreen */
                return;
            default:
                cpu->r[0] = 0;
                return;
        }
    }
    if (strcmp(stem, "EIKCORE") == 0) {
        switch (ord) {
            case 233: { /* CEikAppUi::ApplicationRect() const -> sret in r0 */
                uint32_t sret = cpu->r[0];
                arm_w32(cpu, sret + 0, 0);
                arm_w32(cpu, sret + 4, 0);
                arm_w32(cpu, sret + 8, SN_SCREEN_W);
                arm_w32(cpu, sret + 12, SN_SCREEN_H);
                cpu->r[0] = sret;
                return;
            }
            case 67: /* CEikAppUi::Exit() */
                sh->exit_requested = true;
                cpu->halted = true;
                return;
            case 222: /* CEikApplication::CEikApplication() */
            case 224: /* CEikAppUi::CEikAppUi() */
                return;
            default:
                cpu->r[0] = 0;
                return;
        }
    }
    if (strcmp(stem, "AVKON") == 0) {
        switch (ord) {
            case 63:   /* CAknAppUi::BaseConstructL(int) */
            case 1529: /* SetKeyBlockMode */
            case 2048: /* ~CAknAppUi */
            case 2053: /* CAknDocument::CAknDocument */
                return;
            default:
                cpu->r[0] = 0;
                return;
        }
    }
    if (strcmp(stem, "MEDIACLIENTAUDIOSTREAM") == 0) {
        /* ord 2: CMdaAudioOutputStream::NewLegacyL(callback&, server*) */
        uint32_t obj = symbian_guest_alloc(sh, 0x40u, true);
        arm_w32(cpu, obj, sh->audio_vtable_va);
        arm_w32(cpu, obj + 4u, cpu->r[0]); /* callback */
        cpu->r[0] = obj;
        return;
    }
    if (strcmp(stem, "NOKIAFC") == 0) {
        /* ord 1: N-Gage retail MMC check -> 0 (OK) */
        cpu->r[0] = 0;
        return;
    }
    cpu->r[0] = 0;
}

void symbian_swi_dispatch(ArmCpu *cpu, uint32_t imm24, void *user) {
    SymbianHost *sh = (SymbianHost *)user;

    /* Synthetic vtable SWIs */
    if (imm24 >= 0x10000u) {
        switch (imm24) {
            case SWI_NOP_RET0: cpu->r[0] = 0; return;
            case SWI_NOP_RET1: cpu->r[0] = 1; return;
            case SWI_OBJ_DTOR:
                if (cpu->r[1] & 1u) symbian_guest_free(sh, cpu->r[0]);
                return;
            case SWI_BMP_DTOR: {
                SnBitmap *bm = find_bitmap_by_obj(sh, cpu->r[0]);
                if (bm) {
                    if (bm->data_va) symbian_guest_free(sh, bm->data_va);
                    bm->in_use = false;
                }
                if (cpu->r[1] & 1u) symbian_guest_free(sh, cpu->r[0]);
                return;
            }
            case SWI_GC_SET_BRUSH: {
                uint32_t rgb = arm_r32(cpu, cpu->r[1]); /* Symbian TRgb: 0x00BBGGRR */
                uint16_t r4 = (uint16_t)((rgb >> 4) & 0xFu);
                uint16_t g4 = (uint16_t)((rgb >> 12) & 0xFu);
                uint16_t b4 = (uint16_t)((rgb >> 20) & 0xFu);
                sh->gc_brush_rgb444 = (uint16_t)((r4 << 8) | (g4 << 4) | b4);
                return;
            }
            case SWI_GC_CLEAR: {
                if (cpu->r[0] == sh->sys_gc_va) {
                    for (int i = 0; i < SN_SCREEN_W * SN_SCREEN_H; ++i) {
                        sh->screen_rgb444[i] = sh->gc_brush_rgb444;
                    }
                }
                return;
            }
            case SWI_GC_CLEAR_RECT: {
                if (cpu->r[0] == sh->sys_gc_va) {
                    int32_t x1 = (int32_t)arm_r32(cpu, cpu->r[1]);
                    int32_t y1 = (int32_t)arm_r32(cpu, cpu->r[1] + 4u);
                    int32_t x2 = (int32_t)arm_r32(cpu, cpu->r[1] + 8u);
                    int32_t y2 = (int32_t)arm_r32(cpu, cpu->r[1] + 12u);
                    if (x1 < 0) x1 = 0;
                    if (y1 < 0) y1 = 0;
                    if (x2 > SN_SCREEN_W) x2 = SN_SCREEN_W;
                    if (y2 > SN_SCREEN_H) y2 = SN_SCREEN_H;
                    for (int32_t y = y1; y < y2; ++y) {
                        for (int32_t x = x1; x < x2; ++x) {
                            sh->screen_rgb444[y * SN_SCREEN_W + x] = sh->gc_brush_rgb444;
                        }
                    }
                }
                return;
            }
            case SWI_GC_BITBLT_PT: {
                uint32_t gc = cpu->r[0];
                int32_t dx = (int32_t)arm_r32(cpu, cpu->r[1]);
                int32_t dy = (int32_t)arm_r32(cpu, cpu->r[1] + 4u);
                uint32_t bmp = cpu->r[2];
                if (gc != sh->sys_gc_va) sh->gc_target_bmp_va = arm_r32(cpu, gc + 4u);
                gc_blit_bitmap(sh, gc, dx, dy, bmp, 0, 0, 0, 0);
                return;
            }
            case SWI_GC_BITBLT_RECT: {
                uint32_t gc = cpu->r[0];
                int32_t dx = (int32_t)arm_r32(cpu, cpu->r[1]);
                int32_t dy = (int32_t)arm_r32(cpu, cpu->r[1] + 4u);
                uint32_t bmp = cpu->r[2];
                int32_t sx = (int32_t)arm_r32(cpu, cpu->r[3]);
                int32_t sy = (int32_t)arm_r32(cpu, cpu->r[3] + 4u);
                int32_t sx2 = (int32_t)arm_r32(cpu, cpu->r[3] + 8u);
                int32_t sy2 = (int32_t)arm_r32(cpu, cpu->r[3] + 12u);
                if (gc != sh->sys_gc_va) sh->gc_target_bmp_va = arm_r32(cpu, gc + 4u);
                gc_blit_bitmap(sh, gc, dx, dy, bmp, sx, sy, sx2 - sx, sy2 - sy);
                return;
            }
            case SWI_GC_BITBLT_MASKED: {
                uint32_t gc = cpu->r[0];
                int32_t dx = (int32_t)arm_r32(cpu, cpu->r[1]);
                int32_t dy = (int32_t)arm_r32(cpu, cpu->r[1] + 4u);
                uint32_t bmp = cpu->r[2];
                int32_t sx = (int32_t)arm_r32(cpu, cpu->r[3]);
                int32_t sy = (int32_t)arm_r32(cpu, cpu->r[3] + 4u);
                int32_t sx2 = (int32_t)arm_r32(cpu, cpu->r[3] + 8u);
                int32_t sy2 = (int32_t)arm_r32(cpu, cpu->r[3] + 12u);
                uint32_t mask_bmp = arm_r32(cpu, cpu->r[13]);
                bool invert_mask = arm_r32(cpu, cpu->r[13] + 4u) != 0u;
                if (gc != sh->sys_gc_va) sh->gc_target_bmp_va = arm_r32(cpu, gc + 4u);
                gc_blit_bitmap_masked(sh, gc, dx, dy, bmp, sx, sy, sx2 - sx, sy2 - sy, mask_bmp, invert_mask);
                return;
            }
            case SWI_GC_ACTIVATE:
            case SWI_GC_DEACTIVATE:
            case SWI_AUDIO_OPEN:
            case SWI_AUDIO_GENERIC:
                cpu->r[0] = 0;
                return;
            case SWI_AUDIO_POSITION: {
                arm_w32(cpu, sh->audio_pos_va, (uint32_t)(sh->virt_usec & 0xFFFFFFFFu));
                arm_w32(cpu, sh->audio_pos_va + 4u, (uint32_t)(sh->virt_usec >> 32));
                cpu->r[0] = sh->audio_pos_va;
                return;
            }
            default:
                if (imm24 >= SWI_GC_UNIMPL_BASE && imm24 < SWI_GC_UNIMPL_BASE + 64u) {
                    uint32_t slot = (imm24 - SWI_GC_UNIMPL_BASE) * 4u;
                    log_unimpl_once(sh, imm24, "[gc] unimplemented %s vtable +0x%X\n", "GC", slot);
                }
                cpu->r[0] = 0;
                return;
        }
    }

    /* IAT trap IDs 1..num_imports */
    if (imm24 == 0 || imm24 > sh->img->num_imports) {
        fprintf(stderr, "[swi] unknown SWI 0x%X at LR=0x%08X\n", imm24, cpu->r[14]);
        cpu->r[0] = 0;
        return;
    }

    const E32ImportSlot *slot = &sh->img->imports[imm24 - 1u];
    if (strcmp(slot->dll_stem, "EUSER") == 0)       handle_euser(sh, cpu, slot->ordinal);
    else if (strcmp(slot->dll_stem, "EFSRV") == 0)  handle_efsrv(sh, cpu, slot->ordinal);
    else if (strcmp(slot->dll_stem, "FBSCLI") == 0) handle_fbscli(sh, cpu, slot->ordinal);
    else if (strcmp(slot->dll_stem, "BITGDI") == 0) handle_bitgdi(sh, cpu, slot->ordinal);
    else if (strcmp(slot->dll_stem, "ESTLIB") == 0) handle_estlib(sh, cpu, slot->ordinal);
    else handle_ui(sh, cpu, slot->dll_stem, slot->ordinal);
}

/* ============================================================================
 * Screen Conversion & Deterministic Oracle Hashing
 * ========================================================================== */

void symbian_screen_to_rgb24(const SymbianHost *sh, uint8_t *out_rgb24) {
    for (int i = 0; i < SN_SCREEN_W * SN_SCREEN_H; ++i) {
        uint16_t c = sh->screen_rgb444[i];
        uint8_t r = (uint8_t)(((c >> 8) & 0xFu) * 17u);
        uint8_t g = (uint8_t)(((c >> 4) & 0xFu) * 17u);
        uint8_t b = (uint8_t)((c & 0xFu) * 17u);
        out_rgb24[i * 3 + 0] = r;
        out_rgb24[i * 3 + 1] = g;
        out_rgb24[i * 3 + 2] = b;
    }
}

void symbian_screen_to_argb8888(const SymbianHost *sh, uint32_t *out_argb) {
    for (int i = 0; i < SN_SCREEN_W * SN_SCREEN_H; ++i) {
        uint16_t c = sh->screen_rgb444[i];
        uint32_t r = ((c >> 8) & 0xFu) * 17u;
        uint32_t g = ((c >> 4) & 0xFu) * 17u;
        uint32_t b = (c & 0xFu) * 17u;
        out_argb[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
}

uint64_t symbian_hash_framebuffer(const SymbianHost *sh) {
    return sn_fnv1a_update(sn_fnv1a_init(), sh->screen_rgb444, sizeof(sh->screen_rgb444));
}

uint64_t symbian_hash_sim_state(const SymbianHost *sh) {
    uint64_t h = sn_fnv1a_init();
    if (!sh->appview_va) return h;
    /* Hash the 551,200-byte CSonicNAppView object (contains virtual GBA RAM + engine state) */
    const uint32_t total = 0x86920u;
    uint32_t off = 0;
    while (off < total) {
        uint32_t va = sh->appview_va + off;
        uint8_t *p = arm_host_ptr(sh->cpu, va);
        uint32_t pg_rem = SN_PAGE_SIZE - (va & SN_PAGE_MASK);
        uint32_t chunk = total - off;
        if (chunk > pg_rem) chunk = pg_rem;
        if (p) h = sn_fnv1a_update(h, p, chunk);
        off += chunk;
    }
    return h;
}
