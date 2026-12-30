/*
 * tcg_core.h - Shared compact core runtime state for Tiny Chao Garden v2.
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 *
 * RAM discipline:
 *   - No static TcgRenderList (9,232 B) or static 128-entry OAM shadow in BSS.
 *   - Virtual OAM/BG render output is emitted to a caller-provided TcgOamEntry
 *     array or TcgRenderList pointer (or streamed to K2GE VRAM in w7).
 *   - Verbatim 0x858-byte EU save sector is retained in place per Q7/Q20.
 */
#ifndef TCG_V2_CORE_H
#define TCG_V2_CORE_H

#include <stddef.h>
#include "tcg_renderlist.h"
#include "tcg_sound.h"

struct TcgPortLogicalState;

/* ---- Canonical EU constants ---- */
#define TCG_SAVE_SECTOR_BYTES    0x0858u /* 2,136 bytes */
#define TCG_SAVE_CRC_LEN         0x0856u /* CRC-16 over offsets 0x002..0x857 */
#define TCG_SAVE_MAGIC           0x0817u /* EU sector magic at +0x002 */
#define TCG_SAVE_GBA_SLOTS       6u      /* GBA flash sectors 10..15 */
#define TCG_SAVE_GBA_FIRST_SEC   10u
#define TCG_RING_MAX             99999ul /* 0x0001869F */

#define TCG_TASK_POOL_SIZE       72u     /* Slots 0..1 sentinels, 2..71 user */
#define TCG_TASK_USER_MAX        70u
#define TCG_DRAW_PRIO_COUNT      4u
#define TCG_DRAW_NODE_COUNT      74u     /* 0..3 heads, 4..73 sprite nodes */
#define TCG_AFFINE_POOL_SIZE     32u
#define TCG_YSORT_MAX            70u
#define TCG_YSORT_Y_MAX          0xA1u   /* 161 */
#define TCG_YSORT_Y_WRAP         0xD0u   /* 208 */
#define TCG_IO_QUEUE_MAX         8u
#define TCG_TM_QUEUE_MAX         24u

/* GBA button bitmasks (active-high, matching EU REG_KEYINPUT ^ 0xFFFF) */
#define TCG_BTN_A                0x0001u
#define TCG_BTN_B                0x0002u
#define TCG_BTN_SELECT           0x0004u
#define TCG_BTN_START            0x0008u
#define TCG_BTN_RIGHT            0x0010u
#define TCG_BTN_LEFT             0x0020u
#define TCG_BTN_UP               0x0040u
#define TCG_BTN_DOWN             0x0080u
#define TCG_BTN_R                0x0100u
#define TCG_BTN_L                0x0200u
#define TCG_BTN_SOFT_RESET_GBA   0x000Fu /* A + B + SELECT + START */
#define TCG_BTN_SOFT_RESET_NGPC  0x000Bu /* A + B + OPTION (mapped to START) */

/* gMain.state_flags (EU 0x0300276F) */
#define TCG_MAIN_FLAG_FADING     0x01u
#define TCG_MAIN_FLAG_NO_RESET   0x40u
#define TCG_MAIN_FLAG_PAUSED     0x80u

/* Canonical EU callback VAs for logical-state serialization */
#define TCG_VA_GARDEN_INIT       0x02001551ul
#define TCG_VA_GARDEN_RESUME_RN  0x020017D1ul
#define TCG_VA_GARDEN_RESUME_MG  0x02001871ul
#define TCG_VA_GARDEN_TICK       0x020019E1ul
#define TCG_VA_FADE_OUT_RESET    0x02001A95ul
#define TCG_VA_FADE_OUT_WHITE    0x02001B25ul
#define TCG_VA_TASK_DRAW_INIT    0x02000DEDul
#define TCG_VA_TASK_NULL         0x02000CE1ul
#define TCG_VA_TASK_FADE_IN_BLK  0x02001D2Dul
#define TCG_VA_TASK_FADE_IN_WHT  0x02001D75ul
#define TCG_VA_VBLANK_DEFAULT    0x0200153Dul
#define TCG_VA_INTR_DUMMY        0x02000259ul

/* EU gSaveGameState byte offsets (base 0x03002FC0) */
#define TCG_SAV_OFF_CHECKSUM     0x000u
#define TCG_SAV_OFF_MAGIC        0x002u
#define TCG_SAV_OFF_SAVE_COUNT   0x004u
#define TCG_SAV_OFF_PREV_SCORE   0x008u
#define TCG_SAV_OFF_RINGS        0x00Cu
#define TCG_SAV_OFF_WEED_TIMER   0x010u
#define TCG_SAV_OFF_SHOP_TIMER   0x014u
#define TCG_SAV_OFF_RNG_SEED     0x018u
#define TCG_SAV_OFF_RARE_CYCLE   0x01Cu
#define TCG_SAV_OFF_CHAO_X       0x01Du
#define TCG_SAV_OFF_CHAO_Y       0x01Eu
#define TCG_SAV_OFF_EGG_X        0x01Fu
#define TCG_SAV_OFF_EGG_Y        0x020u
#define TCG_SAV_OFF_TOYS         0x030u
#define TCG_SAV_OFF_TREES        0x036u
#define TCG_SAV_OFF_CHAO_STATE   0x058u
#define TCG_SAV_OFF_EGG_STATE    0x059u
#define TCG_SAV_OFF_FRUITS       0x05Au
#define TCG_SAV_OFF_RINGS_BE     0x064u
#define TCG_SAV_OFF_SHOP_RARE    0x068u
#define TCG_SAV_OFF_CHAO_NAME    0x06Au
#define TCG_SAV_OFF_CHAO_EGG_CLR 0x072u
#define TCG_SAV_OFF_CHAO_MOOD    0x073u
#define TCG_SAV_OFF_CHAO_BELLY   0x074u
#define TCG_SAV_OFF_CHAO_EXP     0x078u
#define TCG_SAV_OFF_CHAO_GRADES  0x080u
#define TCG_SAV_OFF_CHAO_LEVELS  0x088u
#define TCG_SAV_OFF_CHAO_PTS_BE  0x090u
#define TCG_SAV_OFF_CHAO_AGE     0x0D0u
#define TCG_SAV_OFF_CHAO_TYPE    0x0D8u
#define TCG_SAV_OFF_CHAO_GARDEN  0x0D9u
#define TCG_SAV_OFF_CHAO_HAP_BE  0x0DAu
#define TCG_SAV_OFF_CHAO_LIFE_BE 0x0E2u
#define TCG_SAV_OFF_CHAO_RP_BE   0x100u
#define TCG_SAV_OFF_CHAO_SF_BE   0x104u
#define TCG_SAV_OFF_CHAO_ALN_BE  0x108u
#define TCG_SAV_OFF_CHAO_MAG_BE  0x118u
#define TCG_SAV_OFF_CHAO_COLOR   0x130u
#define TCG_SAV_OFF_CHAO_MONO    0x131u
#define TCG_SAV_OFF_CHAO_JEWEL   0x132u
#define TCG_SAV_OFF_CHAO_SHINY   0x133u

/* Forward declarations */
struct TcgCoreState;
struct TcgTask;

typedef void (*TcgMainCallbackFn)(struct TcgCoreState *core);
typedef void (*TcgTaskFn)(struct TcgCoreState *core, struct TcgTask *task);

/* ---- EU gMain @ 0x03002760 ---- */
typedef struct TcgMainState {
    TcgMainCallbackFn main_cb;
    TcgMainCallbackFn next_cb;
    u32 main_cb_va;
    u32 next_cb_va;
    u32 frame_counter;
    u16 fade_counter;
    u8  frame_done_flag;
    u8  state_flags;
    u8  language;
    u8  pad[3];
} TcgMainState;

/* ---- EU gInput @ 0x03003830 (11 bytes) ---- */
typedef struct TcgInputState {
    u16 held;
    u16 prev_raw;
    u16 new_pressed;
    u16 repeat;
    u8  rep_timer;
    u8  rep_initial_delay;
    u8  rep_interval;
    u8  pad;
} TcgInputState;

/* ---- EU Task Pool entry @ 0x03003840 (36 bytes on 32-bit NGPC) ---- */
typedef struct TcgTask {
    TcgTaskFn fn;            /* +0x00 */
    u8  self_idx;            /* +0x04 */
    u8  prev_idx;            /* +0x05 */
    u8  next_idx;            /* +0x06 */
    u8  flags;               /* +0x07 */
    u16 x_frac;              /* +0x08 */
    s16 x_int;               /* +0x0A */
    u16 y_frac;              /* +0x0C */
    s16 y_int;               /* +0x0E */
    const u8 *oam_data;      /* +0x10 */
    u16 base_tile;           /* +0x14 */
    u8  attr0_hi;            /* +0x16 */
    u8  attr1_hi;            /* +0x17 */
    u8  attr2_hi;            /* +0x18 */
    u8  work0;               /* +0x19 */
    u8  param_a;             /* +0x1A */
    u8  param_b;             /* +0x1B */
    u8  affine_slot;         /* +0x1C */
    u8  work[7];             /* +0x1D..+0x23 */
} TcgTask;

/* ---- Priority sprite draw list node (EU 0x03000648, 2 bytes) ---- */
typedef struct TcgDrawNode {
    u8 next;
    u8 task_idx;
} TcgDrawNode;

/* ---- Y-sort item (EU 0x03000708, 2 bytes) ---- */
typedef struct TcgYSortItem {
    u8 y;
    u8 task_idx;
} TcgYSortItem;

/* ---- Deferred IO write queue entry (EU 0x03000848, 4 bytes) ---- */
typedef struct TcgIoQueueEntry {
    u16 reg_off;
    u16 value;
} TcgIoQueueEntry;

/* ---- Deferred tilemap write queue entry (EU 0x03000870, 12 bytes on 32-bit) ---- */
typedef struct TcgTmQueueEntry {
    const u16 *src;
    u16 *dst;
    u8  w;
    u8  h;
    u16 tile_val;
} TcgTmQueueEntry;

/* ---- Palette dirty request block (EU 0x03000A38 + 0x03000A40) ---- */
typedef struct TcgPalReqState {
    u8  chao_dirty;
    u8  chao_idx;
    u8  chao_loaded;
    u8  pad0;
    u8  egg_dirty;
    u8  egg_idx;
    u8  egg_loaded;
    u8  pad1;
    u16 custom_chao_pal[16];
} TcgPalReqState;

/* ---- Garden & downstream screen mirrors matching spec/tcg_fields.json ---- */
typedef struct TcgGardenCoreState {
    u8  cursor_lock;          /* 0x03000999 */
    s8  shop_boundary_x;      /* 0x030009B8 */
    u16 dispcnt_shadow;       /* 0x030009BA (canonical garden_autosave_timer) */
    u8  action_active;        /* 0x030009BC */
    u8  chao_hatch_timer;     /* 0x030009BD */
    u8  chao_alive_flag;      /* 0x030009BE */
    s8  chao_present;         /* 0x030009BF */
    s8  shop_rare_item;       /* 0x030009C0 */
    u8  fruit_count;          /* 0x03000A2A */
    u8  tree_count;           /* 0x03000A2B */
    u8  active_sort_count;    /* 0x030046B0 */
    u8  rename_buffer[7];     /* 0x03000DD8 */
    u8  mg_pause_state;       /* 0x03000DF4 */
    u8  mg_pause_cursor;      /* 0x03000DF5 */
    u8  mg_intro_phase;       /* 0x03000DF6 */
    u8  mg_match_phase;       /* 0x03000E48 */
    u8  mg_match_substate;    /* 0x03000E50 */
    s8  mg_rps_cursor_idx;    /* 0x03000F20 */
    u8  mg_rps_cursor_x;      /* 0x03000F21 */
    u8  mg_rps_phase;         /* 0x03000F24 */
    u8  mg_rps_round;         /* 0x03000EF0 */
    u32 mg_rps_state;         /* 0x03000F24 */
} TcgGardenCoreState;

/* ---- Registration hooks for downstream workstreams (w3a, w3b, w4, w5) ---- */
typedef struct TcgScreenHooks {
    void (*on_matching_init)(struct TcgCoreState *core);
    void (*on_rps_init)(struct TcgCoreState *core);
    void (*on_garden_spawn_tasks)(struct TcgCoreState *core);
    void (*on_garden_load_vram)(struct TcgCoreState *core);
    void (*on_rename_enter)(struct TcgCoreState *core);
    void (*on_vblank)(struct TcgCoreState *core);
} TcgScreenHooks;

/* ---- NGPC 2-bank ping-pong journal tracking (8 bytes) ---- */
typedef struct TcgJournalState {
    u32 sequence;
    u8  current_slot;   /* 0..5, or 0xFF none */
    u8  legacy_erased;  /* 1 if legacy v1.0 SNDV save was detected & erased */
    u8  ready;
    u8  pad;
} TcgJournalState;

/* ---- Master compact v2 runtime state ---- */
typedef struct TcgCoreState {
    /* Verbatim EU 0x858-byte save sector (0x03002FC0) */
    u8 save_sector[TCG_SAVE_SECTOR_BYTES];

    /* 72-slot task pool (0..1 sentinels, 2..71 user tasks) */
    TcgTask tasks[TCG_TASK_POOL_SIZE];
    u8 task_free_queue[TCG_TASK_USER_MAX];
    u8 task_used_count;
    u8 task_free_head;
    u8 task_free_tail;

    /* 4-priority sprite draw list */
    u8 draw_list_tail[TCG_DRAW_PRIO_COUNT];
    TcgDrawNode draw_nodes[TCG_DRAW_NODE_COUNT];
    u8 draw_list_alloc;

    /* 32-slot affine matrix allocator */
    u8 affine_free_queue[TCG_AFFINE_POOL_SIZE];
    u8 affine_count;
    u8 affine_head;
    u8 affine_tail;

    /* Y-sort queue and sorted output (histogram lives on stack during flush) */
    TcgYSortItem ysort_items[TCG_YSORT_MAX];
    u8 ysort_sorted[TCG_YSORT_MAX];
    u8 ysort_count;

    /* Deferred IO and tilemap queues */
    TcgIoQueueEntry io_queue[TCG_IO_QUEUE_MAX];
    u8 io_queue_count;
    TcgTmQueueEntry tm_queue[TCG_TM_QUEUE_MAX];
    u8 tm_queue_count;

    /* Core globals */
    TcgMainState main;
    TcgInputState input;
    u32 rng_state;            /* 0x03000840 */
    u32 rings;                /* 0x030046B4 */
    u32 save_count;           /* 0x030000B4 */
    u8  save_slot;            /* 0x030000B0 */
    u8  ngpc_mode;            /* 0 = retail GBA A/B mode, 1 = NGPC standalone */
    u8  soft_reset_requested;
    u8  pad_core;
    u32 vblank_cb_va;         /* gIntrTable[1] mirror */

    TcgPalReqState pal_req;
    TcgGardenCoreState garden;
    TcgJournalState journal;
    TcgScreenHooks hooks;

    /* Optional caller-provided virtual render list (NULL on NGPC hardware) */
    TcgRenderList *render_out;
} TcgCoreState;

/* Global singleton for standalone NGPC build */
extern TcgCoreState g_tcg_core;

/* ---- Endian-safe sector byte helpers (no unaligned accesses, C89 strict) ---- */
u16 tcg_rd_u16_le(const u8 *p);
u32 tcg_rd_u32_le(const u8 *p);
void tcg_wr_u16_le(u8 *p, u16 v);
void tcg_wr_u32_le(u8 *p, u32 v);
u32 tcg_bswap32(u32 v);

/* ---- Canonical logical-state export for oracle v2 / device traces ---- */
void tcg_v2_export_logical_state(
    const TcgCoreState *core,
    struct TcgPortLogicalState *out
);
void tcg_v2_serialize_logical_state(
    const TcgCoreState *core,
    u8 out_buf[221]
);

#endif /* TCG_V2_CORE_H */
