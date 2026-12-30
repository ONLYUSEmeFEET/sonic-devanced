/*
 * tcg_api.h - Shared Save Contract & Handoff API for NGPC Tiny Chao Garden
 *             and Sonic Devanced (TLCS-900/H, Little-Endian)
 *
 * Matches chao-bridge/chao_bridge/ngpc_tcg.py byte-for-byte:
 *   Unified 256-byte dual-bank journal record ("SNDV" v2 + embedded "CHAO")
 *   so Sonic Devanced zones and Tiny Chao Garden share one atomic ring_bank
 *   and one hardware-tested wear-leveling flash driver.
 */

#ifndef TCG_API_H
#define TCG_API_H

#include "../src/hw/ngpc_regs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TCG_SAVE_MAGIC_0        'S'
#define TCG_SAVE_MAGIC_1        'N'
#define TCG_SAVE_MAGIC_2        'D'
#define TCG_SAVE_MAGIC_3        'V'
#define TCG_SAVE_VERSION_V2     2u
#define TCG_SAVE_VERSION_V3     3u
#define TCG_SAVE_VERSION_V4     4u

#define TCG_CHAO_MAGIC_0        'C'
#define TCG_CHAO_MAGIC_1        'H'
#define TCG_CHAO_MAGIC_2        'A'
#define TCG_CHAO_MAGIC_3        'O'

#define TCG_RING_BANK_MAX       99999UL

#ifndef TCG_DEBUG_CHEATS
#define TCG_DEBUG_CHEATS        0
#endif

#define TCG_FLAG_CHAO_PRESENT   0x01u
#define TCG_FLAG_EXPORT_PENDING 0x02u
#define TCG_FLAG_EGG_PRESENT    0x04u

/* Origin tags preserved across chao-bridge round-trips */
#define TCG_ORIGIN_NGPC         0u
#define TCG_ORIGIN_DC_SA1       1u
#define TCG_ORIGIN_DC_SA2       2u
#define TCG_ORIGIN_GBA_TCG      3u
#define TCG_ORIGIN_GC_TAILS     4u

/* Return codes from tcg_enter() */
#define TCG_EXIT_NORMAL         0u  /* Exited with no unsaved modifications */
#define TCG_EXIT_DIRTY          1u  /* Save block modified; host commits flash */
#define TCG_EXIT_ERROR          2u  /* Invalid save pointer */

/* 128-byte canonical Chao export block (offsets match ngpc_tcg.py exactly) */
typedef struct TcgChaoExport128 {
    u8 name[7];         /* 0x00: ASCII name, null-padded */
    u8 chao_type;       /* 0x07: 0x02=Child, 0x05..0x16=SA2 types */
    u8 color;           /* 0x08: Color ID (0..13) */
    u8 origin_tag;      /* 0x09: TCG_ORIGIN_* */
    s8 alignment;       /* 0x0A: -100 (Dark) .. +100 (Hero) */
    u8 happiness;       /* 0x0B: 0..200 (100 = neutral 0) */
    u8 belly;           /* 0x0C: 0..100 */
    u8 swim_lvl;        /* 0x0D: 0..99 internally (UI displays +1) */
    u8 fly_lvl;         /* 0x0E */
    u8 run_lvl;         /* 0x0F */
    u8 power_lvl;       /* 0x10 */
    u8 stamina_lvl;     /* 0x11 */
    u8 swim_exp;        /* 0x12: 0..99 */
    u8 fly_exp;         /* 0x13 */
    u8 run_exp;         /* 0x14 */
    u8 power_exp;       /* 0x15 */
    u8 stamina_exp;     /* 0x16 */
    u8 grades[5];       /* 0x17..0x1B: E..S (0..5) */
    u8 shiny;           /* 0x1C */
    u8 monotone;        /* 0x1D */
    u8 jewel;           /* 0x1E */
    u8 reserved[97];    /* 0x1F..0x7F: zero-padded for future hats/medals */
} TcgChaoExport128;

/* Local NGPC-only garden state (87 bytes, packed into 0xA1..0xF7 of journal) */
typedef struct TcgGardenLocal {
    u8 fruit_inv[5];    /* Counts of Swim/Fly/Run/Power/Stamina fruits */
    u8 egg_color;       /* Color of pending egg when FLAG_EGG_PRESENT set */
    u8 egg_timer;       /* Remaining ticks/interactions until hatch */
    u8 theme_id;        /* 0 = Neutral Meadow */
    u8 total_feeds;     /* Lifetime care counter */
    u8 total_pets;      /* Lifetime pet counter */
    u8 reserved[77];    /* Reserved for v2 minigame high scores & toys */
} TcgGardenLocal;

/* Full in-RAM shared save state (mirrors the 256-byte flash journal slot) */
typedef struct TcgSaveState {
    u8               valid;            /* 1 if loaded from flash */
    u8               main_game[19];    /* Preserved Sonic Devanced progression */
    u32              ring_bank;        /* Shared 0..99999 rings */
    u8               chao_flags;       /* TCG_FLAG_* bitmask */
    TcgChaoExport128 chao;             /* 128-byte canonical Chao record */
    TcgGardenLocal   garden;           /* 87-byte NGPC garden state */
} TcgSaveState;

/*
 * Host-provided hooks for embedding Tiny Chao Garden inside Sonic Devanced.
 * Pass NULL (or leave individual function pointers NULL) in standalone builds.
 *   - sfx / bgm   : route audio to host Z80 driver (skips SPA Z80 upload + Timer 3)
 *   - vblank_wait : host HALT-based VBlank wait (saves battery)
 *   - commit_save : host flash writer; if NULL in embedded mode, SAVE returns TCG_EXIT_DIRTY
 */
typedef struct TcgHostHooks {
    void (*sfx)(u8 id);
    void (*bgm)(u8 id);
    void (*vblank_wait)(void);
    u8   (*commit_save)(const TcgSaveState *save);
    u32  rng_seed;      /* D14: SA1 title_screen.c:879 (gFrameCount + save->checksum) */
    u8   language;      /* D14: SA1 title_screen.c:877 (1u = English) */
} TcgHostHooks;

/*
 * Enters the Tiny Chao Garden sub-mode.
 * Caller guarantees zone sprites/HUD are unloaded before calling.
 * Returns TCG_EXIT_DIRTY if `save` was modified and should be flushed to flash.
 */
u8   tcg_enter(TcgSaveState *save, const TcgHostHooks *hooks);

/*
 * Tears down Tiny Chao Garden VRAM, sprites, and audio cleanly so either
 * standalone main() or Sonic Devanced can resume immediately.
 */
void tcg_exit(void);

#ifdef __cplusplus
}
#endif

#endif /* TCG_API_H */
