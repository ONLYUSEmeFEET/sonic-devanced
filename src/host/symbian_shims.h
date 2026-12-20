#ifndef SN_SYMBIAN_SHIMS_H
#define SN_SYMBIAN_SHIMS_H

#include "arm_cpu.h"
#include "e32_loader.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SN_SCREEN_W      176
#define SN_SCREEN_H      208
#define SN_MAX_FILES     64
#define SN_MAX_BITMAPS   128
#define SN_MAX_CLEANUP   256

typedef struct SnHeapBlock {
    uint32_t va;
    uint32_t size;
    bool     used;
} SnHeapBlock;

typedef struct SnGuestFile {
    bool     in_use;
    FILE    *fp;
    char     path[512];
} SnGuestFile;

typedef struct SnBitmap {
    bool     in_use;
    uint32_t obj_va;
    uint32_t data_va;
    uint32_t data_size;
    int32_t  width;
    int32_t  height;
    int32_t  display_mode; /* 0x0A = EColor4K, 1 = EGray2 */
    int32_t  stride;       /* bytes per scanline */
    int32_t  bpp;
} SnBitmap;

typedef struct SymbianHost {
    ArmCpu       *cpu;
    E32ImageInfo *img;

    char asset_dir[512];
    char save_dir[512];

    /* Deterministic heap */
    uint32_t     heap_cursor;
    SnHeapBlock *blocks;
    uint32_t     block_count;
    uint32_t     block_cap;

    /* Guest files */
    SnGuestFile  files[SN_MAX_FILES];

    /* Guest bitmaps */
    SnBitmap     bitmaps[SN_MAX_BITMAPS];
    uint32_t     gc_vtable_va;
    uint32_t     sys_gc_va;
    uint32_t     win_obj_va;
    uint32_t     win_vtable_va;
    uint32_t     audio_vtable_va;
    uint32_t     audio_pos_va;
    uint32_t     generic_vtable_va;
    uint32_t     bmp_vtable_va;

    /* Current GC brush color (12-bit 0x0RGB) and active offscreen target */
    uint16_t     gc_brush_rgb444;
    uint32_t     gc_target_bmp_va; /* 0 = screen */

    /* Presented 176x208 12-bit RGB444 screen buffer */
    uint16_t     screen_rgb444[SN_SCREEN_W * SN_SCREEN_H];
    uint32_t     present_count;

    /* Symbian CPeriodic main loop hook */
    uint32_t     periodic_obj_va;
    uint32_t     periodic_fn_va;
    uint32_t     periodic_arg_va;
    uint32_t     periodic_delay_us;
    uint32_t     periodic_interval_us;
    bool         periodic_has_timing;
    bool         periodic_active;

    /* CleanupStack */
    uint32_t     cleanup_stack[SN_MAX_CLEANUP];
    uint32_t     cleanup_top;

    /* Deterministic virtual time & RNG */
    bool         deterministic;
    uint64_t     virt_usec;
    uint32_t     virt_ticks;     /* Symbian 64 Hz ticks */
    uint32_t     frame_index;
    uint32_t     rng_state;
    bool         exit_requested;
    int          exit_code;

    /* Tracked Symbian app objects */
    uint32_t     app_va;
    uint32_t     doc_va;
    uint32_t     appui_va;
    uint32_t     appview_va;

    /* Unimplemented trap log deduplication */
    uint32_t     unimpl_seen[64];
    uint32_t     unimpl_count;
    bool         verbose;
} SymbianHost;

bool symbian_host_init(SymbianHost *sh, ArmCpu *cpu, E32ImageInfo *img,
                       const char *asset_dir, const char *save_dir,
                       bool deterministic, uint32_t rng_seed, bool verbose);
void symbian_host_destroy(SymbianHost *sh);

/* Guest allocator */
uint32_t symbian_guest_alloc(SymbianHost *sh, uint32_t size, bool zero_init);
void     symbian_guest_free(SymbianHost *sh, uint32_t va);

/* SWI callback wired into ArmCpu */
void symbian_swi_dispatch(ArmCpu *cpu, uint32_t imm24, void *user);

/* Convert screen_rgb444 (176x208 0x0RGB) to RGB24 or ARGB8888 */
void symbian_screen_to_rgb24(const SymbianHost *sh, uint8_t *out_rgb24);
void symbian_screen_to_argb8888(const SymbianHost *sh, uint32_t *out_argb);

/* Compute 64-bit FNV-1a hash of presented framebuffer and SonicN simulation state */
uint64_t symbian_hash_framebuffer(const SymbianHost *sh);
uint64_t symbian_hash_sim_state(const SymbianHost *sh);

#ifdef __cplusplus
}
#endif

#endif /* SN_SYMBIAN_SHIMS_H */
