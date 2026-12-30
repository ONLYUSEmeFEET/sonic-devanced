/*
 * tcg_mg_shared.h - Shared minigame state, math/LUT helpers, ring counter,
 * Chao OAM controller, pause dialog, and intro/result banner state machine.
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 *
 * RAM discipline:
 *   - Matching and RPS states live in a compact union inside TcgMgState
 *     (~236 bytes total) so BSS overhead stays minimal.
 */
#ifndef TCG_V2_MG_SHARED_H
#define TCG_V2_MG_SHARED_H

#include "tcg_core.h"

/* Canonical EU callback VAs for Matching and RPS main loops */
#define TCG_VA_MATCH_MAIN        0x020091D5ul
#define TCG_VA_RPS_MAIN          0x0200B5CDul

/* LZ77 asset identifiers used by Matching, RPS, and shared Pause dialog */
typedef enum TcgMgAssetId {
    TCG_MG_ASSET_PAUSE_MAP = 0,       /* EU 0x0200FEB8 -> WRAM */
    TCG_MG_ASSET_SHARED_BG_TILES,     /* EU 0x0200EA74 -> VRAM 0x06000000 */
    TCG_MG_ASSET_SHARED_FONT_JP,      /* EU 0x0200F514 -> VRAM 0x06000F00 */
    TCG_MG_ASSET_SHARED_FONT_EN,      /* EU 0x0200F694 -> VRAM 0x06000F00 */
    TCG_MG_ASSET_SHARED_OBJ_TILES,    /* EU 0x0200F7EC -> VRAM 0x06010000 */
    TCG_MG_ASSET_MATCH_BG_PAL,        /* EU 0x0200FF24 -> PAL  0x05000000 */
    TCG_MG_ASSET_MATCH_BG_TILES,      /* EU 0x0201001C -> VRAM 0x06001300 */
    TCG_MG_ASSET_MATCH_TXT_JP,        /* EU 0x0201021C -> VRAM 0x060019A0 */
    TCG_MG_ASSET_MATCH_TXT_EN,        /* EU 0x020103DC -> VRAM 0x060019A0 */
    TCG_MG_ASSET_MATCH_BG2_MAP,       /* EU 0x020105D4 -> WRAM -> 0x0600D030 */
    TCG_MG_ASSET_MATCH_BG1_MAP,       /* EU 0x02010644 -> WRAM -> 0x0600C830 */
    TCG_MG_ASSET_MATCH_OBJ_PAL,       /* EU 0x020106A4 -> PAL  0x05000240 */
    TCG_MG_ASSET_MATCH_OBJ_TILES,     /* EU 0x02010740 -> VRAM 0x06010DE0 */
    TCG_MG_ASSET_MATCH_OAM_INIT,      /* EU 0x02010F38 -> OAM  0x07000000 */
    TCG_MG_ASSET_RPS_BG_PAL,          /* EU 0x02010F80 -> PAL  0x05000000 */
    TCG_MG_ASSET_RPS_BG_TILES,        /* EU 0x02011090 -> VRAM 0x06001300 */
    TCG_MG_ASSET_RPS_TXT_JP,          /* EU 0x020112D8 -> VRAM 0x060019A0 */
    TCG_MG_ASSET_RPS_TXT_EN,          /* EU 0x020113E4 -> VRAM 0x060019A0 */
    TCG_MG_ASSET_RPS_BG3_MAP,         /* EU 0x02011510 -> VRAM 0x0600D800 */
    TCG_MG_ASSET_RPS_OBJ_PAL,         /* EU 0x02011664 -> PAL  0x05000220 */
    TCG_MG_ASSET_RPS_OBJ_TILES,       /* EU 0x020116CC -> VRAM 0x06010DE0 */
    TCG_MG_ASSET_RPS_OAM_INIT         /* EU 0x02011C98 -> OAM  0x07000000 */
} TcgMgAssetId;

/* Hardware / virtual surface abstraction (NULL pointers safe on NGPC) */
typedef struct TcgMgHw {
    void *ctx;
    u8   *vram;
    u16  *palette;
    u16  *oam;
    u16  *io;
    u8   *wram_tmp;
    void (*load_asset)(void *ctx, TcgMgAssetId asset_id, u8 *dst);
} TcgMgHw;

/* Matching selected card record (EU 0x03000E58, 8 bytes x 2) */
typedef struct TcgMatchPick {
    s8 card_id;
    s8 flip_frame;
    s8 col;
    s8 row;
    s8 score;
    u8 pad[3];
} TcgMatchPick;

/* Matching minigame state (EU 0x03000E00-0x03000E68) */
typedef struct TcgMatchState {
    s8  board[5][6];
    s8  cursor_col;
    s8  cursor_row;
    s8  cursor_pressed;
    s8  mistakes;
    s16 cursor_x;
    s16 cursor_y;
    s8  chao_col;
    s8  chao_row;
    s8  chao_moves_left;
    s8  chao_steps_left;
    s16 chao_step_px;
    s8  chao_anim_cnt;
    s8  chao_peek_state;
    s32 chao_dir;
    s16 chao_x;
    s16 chao_y;
    s8  push_card;
    s8  push_timer;
    s16 push_x;
    s16 push_y;
    s32 push_dir;
    s8  paused;
    s8  can_pause;
    s8  pairs_found;
    u8  pad0;
    s32 phase;
    s32 turn_state;
    s32 sub_state;
    s32 timer;
    TcgMatchPick picks[2];
} TcgMatchState;

/* RPS enemy conveyor card (EU 0x03000E78, 12 bytes x 10) */
typedef struct TcgRpsEnemy {
    s8  state;
    s8  timer;
    s8  hand;
    s8  pad3;
    s16 path_pos;
    s16 x;
    s16 y;
    s8  vx;
    s8  vy;
} TcgRpsEnemy;

/* RPS player card (EU 0x03000EF8, 12 bytes x 3) */
typedef struct TcgRpsPlayerCard {
    s8  state;
    s8  timer;
    s8  hand;
    s8  pad3;
    s16 x;
    s16 y;
    s8  vx;
    s8  vy;
    u8  pad[2];
} TcgRpsPlayerCard;

/* RPS warning light state (EU 0x03000F30 / 0x03000F38, 8 bytes) */
typedef struct TcgRpsLight {
    s8 row;
    s8 duty;
    s8 period;
    s8 state;
    s8 counter;
    u8 pad[3];
} TcgRpsLight;

/* RPS minigame state (EU 0x03000E70-0x03000F3F) */
typedef struct TcgRpsState {
    s16 chao_x;
    s16 chao_timer;
    s8  chao_state;
    s8  timer_sec;
    s8  timer_frame;
    s8  timer_last_sec;
    TcgRpsEnemy enemies[10];
    s8  wave;
    s8  conveyor_speed;
    s8  enemies_alive;
    s8  enemies_active;
    TcgRpsPlayerCard cards[3];
    s8  lives_target;
    s8  lives_shown;
    s8  lives_scroll;
    s8  lives_delay;
    s8  cursor_idx;
    u8  cursor_x;
    s8  paused;
    s8  can_pause;
    s32 phase;
    s32 unk_0f28;
    s32 unk_0f2c;
    TcgRpsLight light_timer;
    TcgRpsLight light_lives;
} TcgRpsState;

/* Shared minigame scratchpad arena capacity (matches max(Matching, RPS) state) */
#define TCG_MG_ARENA_BYTES 224u

/* Compact shared minigame workspace (Matching, RPS, and custom plugins overlay in union) */
typedef struct TcgMgState {
    /* Shared ring drum counter (EU 0x03000DE0-0x03000DE3) */
    s8  ring_target;
    s8  ring_shown;
    s8  ring_delay;
    s8  ring_scroll;
    /* Shared Chao sprite controller (EU 0x03000DE4-0x03000DF3) */
    s32 chao_oam_base;
    s32 chao_flip;
    s32 chao_body_tile;
    s32 chao_ball_tile;
    /* Shared pause dialog & intro/result banner (EU 0x03000DF4-0x03000DF9) */
    s8  pause_blink;
    s8  pause_cursor;
    s8  banner_phase;
    s8  banner_subphase;
    s16 banner_timer;
    u16 pad_shared;
    union {
        TcgMatchState match;
        TcgRpsState   rps;
        u8            raw[TCG_MG_ARENA_BYTES];
    } u;
} TcgMgState;

/* Global compact minigame workspace for standalone build */
extern TcgMgState g_tcg_mg;

/* Shared EU card-flip scale LUT (65 entries, EU 0x02011CC8) */
extern const u16 k_tcg_mg_flip_scale[65];

/* Shared GBA-compatible helpers (C89 strict, no MMIO assumptions) */
void tcg_v2_mg_oam_write32(u16 *oam, u32 slot_idx, u32 val);
u32  tcg_v2_mg_oam_read32(const u16 *oam, u32 slot_idx);
void tcg_v2_mg_io_write16(u16 *io, u16 reg_off, u16 val);
u16  tcg_v2_mg_io_read16(const u16 *io, u16 reg_off);
void tcg_v2_mg_vram_write16(u8 *vram, u32 byte_off, u16 val);
u16  tcg_v2_mg_vram_read16(const u8 *vram, u32 byte_off);
void tcg_v2_mg_lz77_uncomp(const u8 *src, u8 *dst);
u16  tcg_v2_mg_arctan2(s16 x, s16 y);

/* ---- Lifted EU Shared Minigame Functions (0x02008078-0x020088B8) ---- */

/* @va 0x02008078 @status AB_PASS */
void tcg_v2_mg_sprite_task(TcgCoreState *core, TcgTask *task, u32 *out_fn_va);

/* @va 0x020080A0 @status AB_PASS */
s16 tcg_v2_mg_cos_scaled(s32 angle, s32 period);

/* @va 0x02008100 @status AB_PASS */
void tcg_v2_mg_draw_drum_digit(s32 vram_tile, s32 digit, s32 scroll, u8 *vram);

/* @va 0x0200812C @status AB_PASS */
void tcg_v2_mg_rings_render(const TcgMgState *mg, u8 *vram);

/* @va 0x02008180 @status AB_PASS */
void tcg_v2_mg_rings_init(TcgMgState *mg, u8 *vram);

/* @va 0x020081AC @status AB_PASS */
void tcg_v2_mg_rings_tick(TcgMgState *mg, u8 *vram);

/* @va 0x02008214 @status AB_PASS */
void tcg_v2_mg_rings_add(TcgMgState *mg, s32 delta);

/* @va 0x02008230 @status AB_PASS */
void tcg_v2_mg_rings_add_immediate(TcgMgState *mg, s32 delta, u8 *vram);

/* @va 0x02008258 @status AB_PASS */
void tcg_v2_mg_rings_payout(const TcgMgState *mg, u32 *rings);

/* @va 0x0200827C @status AB_PASS */
void tcg_v2_mg_chao_set_oam_base(TcgMgState *mg, s32 base_slot);

/* @va 0x02008288 @status AB_PASS */
void tcg_v2_mg_chao_hide(const TcgMgState *mg, u16 *oam);

/* @va 0x020082F0 @status AB_PASS */
void tcg_v2_mg_chao_set_flip(TcgMgState *mg, s32 flip, u16 *oam);

/* @va 0x02008370 @status AB_PASS */
void tcg_v2_mg_chao_set_body_tile(TcgMgState *mg, s32 tile, u16 *oam);

/* @va 0x020083E8 @status AB_PASS */
void tcg_v2_mg_chao_set_ball_tile(TcgMgState *mg, s32 tile, u16 *oam);

/* @va 0x02008410 @status AB_PASS */
void tcg_v2_mg_chao_set_pos(const TcgMgState *mg, s32 x, s32 y, u16 *oam);

/* @va 0x020085AC @status AB_PASS */
void tcg_v2_mg_pause_draw_cursor(const TcgMgState *mg, u8 *vram);

/* @va 0x020086C8 @status AB_PASS */
void tcg_v2_mg_pause_open(TcgMgState *mg, const TcgMgHw *hw);

/* @va 0x02008764 @status AB_PASS */
s32 tcg_v2_mg_pause_update(
    TcgMgState *mg,
    const TcgInputState *in,
    const TcgMgHw *hw
);

/* @va 0x02008830 @status AB_PASS */
void tcg_v2_mg_banner_start_gameover(TcgMgState *mg);

/* Internal helper (EU 0x02008848): starts CLEAR banner sequence */
void tcg_v2_mg_banner_start_clear(TcgMgState *mg);

/* @va 0x02008860 @status AB_PASS */
void tcg_v2_mg_banner_start_wait(TcgMgState *mg);

/* @va 0x02008878 @status AB_PASS */
void tcg_v2_mg_banner_start_fade_in(TcgMgState *mg);

/* @va 0x02008890 @status AB_PASS */
void tcg_v2_mg_banner_start_fade_out(TcgMgState *mg);

/* @va 0x020088B8 @status AB_PASS */
s32 tcg_v2_mg_banner_update(
    TcgMgState *mg,
    const TcgInputState *in,
    const TcgMgHw *hw
);

#endif /* TCG_V2_MG_SHARED_H */
