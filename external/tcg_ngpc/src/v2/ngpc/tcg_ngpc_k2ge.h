/*
 * tcg_ngpc_k2ge.h - K2GE 2bpp direct-to-VRAM renderer, 2-sprite-layer emitter
 * (Chao, Hand Cursor, Egg per Q5), fade projector, speech bubble renderer,
 * and OPTION menu overlay using extracted EU retail graphics & charset glyphs.
 *
 * Zero static TcgRenderList or 128-entry GBA OAM shadow in NGPC BSS.
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 */
#ifndef TCG_NGPC_K2GE_H
#define TCG_NGPC_K2GE_H

#include "../tcg_core.h"
#include "tcg_ngpc_camera.h"

/* K2GE 512-tile VRAM partition for Garden / UI / 2-layer Sprites (0..511) */
#define TCG_VRAM_GARDEN_BG_BASE     0u    /* 0..119   : 120 Garden BG tiles */
#define TCG_VRAM_UI_POOL_BASE       120u  /* 120..255 : 136 streamed UI tiles */
#define TCG_VRAM_HAND_A_BASE        256u  /* 256..259 : 4 Hand layer A tiles (16x16) */
#define TCG_VRAM_HAND_B_BASE        260u  /* 260..263 : 4 Hand layer B tiles (16x16) */
#define TCG_VRAM_EGG_A_BASE         264u  /* 264..267 : 4 Egg layer A tiles (16x16) */
#define TCG_VRAM_EGG_B_BASE         268u  /* 268..271 : 4 Egg layer B tiles (16x16) */
#define TCG_VRAM_CHAO_A_BASE        272u  /* 272..280 : 9 Chao layer A tiles (24x24) */
#define TCG_VRAM_CHAO_B_BASE        281u  /* 281..289 : 9 Chao layer B tiles (24x24) */
#define TCG_VRAM_CHAO_BALL_A_BASE   290u  /* 290..291 : 2 Chao Emotiball A tiles */
#define TCG_VRAM_CHAO_BALL_B_BASE   292u  /* 292..293 : 2 Chao Emotiball B tiles */
#define TCG_VRAM_CHAO_EYE_A_BASE    294u  /* 294..295 : 2 Chao Eye Blink A tiles */
#define TCG_VRAM_CHAO_EYE_B_BASE    296u  /* 296..297 : 2 Chao Eye Blink B tiles */
#define TCG_VRAM_CHAO_SHAD_A_BASE   298u  /* 298..299 : 2 Chao Shadow A tiles */
#define TCG_VRAM_CHAO_SHAD_B_BASE   300u  /* 300..301 : 2 Chao Shadow B tiles */
#define TCG_VRAM_SOLID_FILL_TILE    302u  /* 302      : All-color-3 opaque fill tile */
#define TCG_VRAM_SOLID_BDR_TILE     303u  /* 303      : Solid framed border tile */
#define TCG_VRAM_FRUITS_BASE        304u  /* 304..331 : 28 Fruit OBJ tiles */
#define TCG_VRAM_MISC_OBJ_BASE      332u  /* 332..384 : 53 Active Misc OBJ tiles */
#define TCG_VRAM_NGPC_BLUE_BASE     385u  /* 385..390 : 6 Ocean Blue 24x16 NGPC icon tiles */
#define TCG_VRAM_NGPC_SILVER_BASE   391u  /* 391..396 : 6 Platinum Silver 24x16 NGPC icon tiles */
#define TCG_VRAM_SHOP_RING_TILE     397u  /* 397      : 8x8 Gold Ring HUD icon for Shop header */
#define TCG_VRAM_SHELL_A_BASE       401u  /* 401..408 : 8 Egg hatch shell A tiles */
#define TCG_VRAM_SHELL_B_BASE       409u  /* 409..416 : 8 Egg hatch shell B tiles */
#define TCG_VRAM_SPARKLE_BASE       417u  /* 417..422 : 6 Weed pull sparkle tiles */
#define TCG_VRAM_GLYPH_BASE         423u  /* 423..510 : 88 dynamic charset glyphs */
#define TCG_VRAM_EMPTY_TILE         511u  /* 511      : Dedicated all-zero transparent tile */

/* Rename-screen VRAM partition (160 UI + 256 charset + Chao/Hand/Ball + Cursor + Empty 511) */
#define TCG_VRAM_RENAME_GLYPH_BASE  160u /* 160..415 : 256 charset glyphs (0x00..0xFF) */
#define TCG_VRAM_RENAME_CHAO_A_BASE 416u /* 416..424 : 9 Chao preview A tiles (24x24) */
#define TCG_VRAM_RENAME_CHAO_B_BASE 425u /* 425..433 : 9 Chao preview B tiles (24x24) */
#define TCG_VRAM_RENAME_HAND_A_BASE 434u /* 434..437 : 4 Hand A tiles */
#define TCG_VRAM_RENAME_HAND_B_BASE 438u /* 438..441 : 4 Hand B tiles */
#define TCG_VRAM_RENAME_BALL_A_BASE 442u /* 442      : 1 Chao preview ball A tile */
#define TCG_VRAM_RENAME_BALL_B_BASE 443u /* 443      : 1 Chao preview ball B tile */
#define TCG_VRAM_RENAME_CUR_TILE    444u /* 444      : Visible underline cursor tile */
#define TCG_VRAM_RENAME_B_TOP_BASE  445u /* 445..446 : 2 crisp B-pill top tiles on SCR1 */

/* Minigame VRAM partition (shared header 0..252, mode OBJ/Banners/Digits 253..503, Empty 511) */
#define TCG_VRAM_MG_BG_EXTRA_BASE   120u /* 120..172 : 53 mode-specific BG tiles */
#define TCG_VRAM_MG_DIGITS_BASE     173u /* 173..194 : 22 8x12 digit tiles */
#define TCG_VRAM_MG_PAUSE_BASE      195u /* 195..226 : Opaque Navy Pause dialog + Ring/Clock HUD icons */
#define TCG_VRAM_MG_SOLID_FILL      195u /* 195      : Solid navy fill tile */
#define TCG_VRAM_MG_SOLID_BDR       196u /* 196      : Solid framed border tile */
#define TCG_VRAM_MG_PAUSE_ARROW     197u /* 197      : '>' cursor glyph */
#define TCG_VRAM_MG_PAUSE_CONT_BASE 198u /* 198..205 : CONTINUE (8 glyphs) */
#define TCG_VRAM_MG_PAUSE_QUIT_BASE 206u /* 206..209 : QUIT (4 glyphs) */
#define TCG_VRAM_MG_ICON_RING       210u /* 210      : 8x8 Gold Ring HUD icon */
#define TCG_VRAM_MG_ICON_CLOCK      211u /* 211      : 8x8 Clock HUD icon */
#define TCG_VRAM_MG_ICON_HEART      212u /* 212      : 8x8 Red Heart Lives HUD icon */
#define TCG_VRAM_MG_HAND_A_BASE     227u /* 227..230 : 4 Hand A tiles */
#define TCG_VRAM_MG_HAND_B_BASE     231u /* 231..234 : 4 Hand B tiles */
#define TCG_VRAM_MG_CHAO_A_BASE     235u /* 235..243 : 9 Chao A tiles (24x24) */
#define TCG_VRAM_MG_CHAO_B_BASE     244u /* 244..252 : 9 Chao B tiles (24x24) */
#define TCG_VRAM_MATCH_OBJ_BASE     253u /* 253..456 : 204 Matching OBJ tiles */
#define TCG_VRAM_MATCH_BANNER_BASE  457u /* 457..489 : 33 Matching EN banner/sidebar tiles */
#define TCG_VRAM_MATCH_DIGITS_BASE  490u /* 490..499 : 10 opaque HUD digit glyphs */
#define TCG_VRAM_MATCH_BALL_A_BASE  500u /* 500..501 : 2 Chao ball A tiles */
#define TCG_VRAM_MATCH_BALL_B_BASE  502u /* 502..503 : 2 Chao ball B tiles */
#define TCG_VRAM_MATCH_HUD_GLYPH_BASE 504u /* 504..510 : 7 Matching hold-B peek glyphs */
#define TCG_VRAM_RPS_OBJ_BASE       253u /* 253..408 : 156 RPS OBJ tiles (incl. 16x16 sprites) */
#define TCG_VRAM_RPS_BANNER_BASE    409u /* 409..432 : 24 RPS EN banner/sidebar tiles */
#define TCG_VRAM_RPS_DIGITS_BASE    433u /* 433..442 : 10 opaque HUD digit glyphs */
#define TCG_VRAM_RPS_BALL_A_BASE    443u /* 443..444 : 2 Chao ball A tiles */
#define TCG_VRAM_RPS_BALL_B_BASE    445u /* 445..446 : 2 Chao ball B tiles */
#define TCG_VRAM_RPS_HUD_GLYPH_BASE 447u /* 447..458 : 12 compact RPS top HUD glyphs */

/* Fixed K2GE Garden Sprite Palette assignments (16 palettes x 4 colors) */
#define TCG_SPR_PAL_HAND_A          0u
#define TCG_SPR_PAL_HAND_B          1u
#define TCG_SPR_PAL_CHAO_A          2u
#define TCG_SPR_PAL_CHAO_B          3u
#define TCG_SPR_PAL_EGG_A           4u
#define TCG_SPR_PAL_EGG_B           5u
#define TCG_SPR_PAL_FRUIT_BASE      6u   /* 6..10  : 5 fruit palettes */
#define TCG_SPR_PAL_MISC_BASE       11u  /* 11..13 : 3 misc OBJ palettes (toys/weeds) */
#define TCG_SPR_PAL_NGPC_BLUE       14u
#define TCG_SPR_PAL_NGPC_SILVER     15u

/* Dedicated SCR1 palettes for Shop hover blink, minigame icons, and OPTION menu */
#define TCG_SCR1_PAL_SHOP_HL        11u
#define TCG_SCR1_PAL_NGPC_BLUE      12u
#define TCG_SCR1_PAL_NGPC_SILVER    13u
#define TCG_SCR1_PAL_OPT_DIM        14u
#define TCG_SCR1_PAL_OPT_MENU       15u

/* Compact runtime renderer state (< 96 bytes BSS) */
typedef struct TcgNgpcK2geState {
    u16 dispcnt;
    u16 bldcnt;
    u16 bldy;
    u16 bg0_hofs;
    u16 bg0_vofs;
    u16 bg1_hofs;
    u16 bg1_vofs;
    u16 bg2_hofs;
    u16 bg2_vofs;
    u16 bg3_hofs;
    u16 bg3_vofs;
    u8  vram_loaded;
    u8  chao_pal_idx;
    u8  chao_monotone;
    u8  egg_pal_idx;
    u8  egg_twotone;
    u8  last_fade_level;
    u8  last_fade_white;
    u8  opt_drawn;
    u8  opt_last_cursor;
    u8  oam_used;
    u8  prev_oam_used;
    u8  screen_mode;
    u8  loaded_hand_frame;
    u8  loaded_egg_twotone;
    u8  loaded_ball_kind;
    u8  loaded_shell_twotone;
    u8  rename_task_idx;
    u8  rename_last_col;
    u8  rename_last_row;
    u8  rename_last_btn;
    u8  garden_last_chao_state;
    u8  shop_drawn_cols;
    u8  mg_pause_drawn;
    u8  mg_banner_kind;
    u8  mg_banner_drawn;
    u8  speech_active;
    u8  speech_msg_idx;
    u8  speech_w;
    u8  speech_h;
    u8  speech_drawn;
    u8  rps_last_l0;
    u8  rps_last_l1;
    u8  stats_open;
    u8  stats_drawn;
    u8  match_peek;
    u8  match_peek_drawn;
    u8  shop_scr2_pal5_swapped;
    u16 chao_pose_tile;
    u16 chao_mask_a;
    u16 chao_mask_b;
    u32 frame_render_hash;
} TcgNgpcK2geState;

void tcg_ngpc_k2ge_init(TcgNgpcK2geState *st);
void tcg_ngpc_k2ge_load_garden_vram(TcgNgpcK2geState *st, const TcgCoreState *core);
void tcg_ngpc_k2ge_load_rename_vram(TcgNgpcK2geState *st, const TcgCoreState *core);
void tcg_ngpc_k2ge_load_minigame_vram(TcgNgpcK2geState *st, const TcgCoreState *core, u8 is_rps);
void tcg_ngpc_k2ge_on_io_write(TcgNgpcK2geState *st, u16 reg_off, u16 value);
#define TCG_CHAO_PAL_TOTAL_COUNT 19u /* 0..13 retail + 14..18 presentation-only Jewel palettes */

u8 tcg_ngpc_resolve_chao_pal(u8 egg_clr, u8 jewel);
u8 tcg_ngpc_resolve_chao_pal_ex(u8 egg_clr, u8 jewel, u8 chao_type);
const u16 *tcg_ngpc_chao_pal_a(u8 pal_idx);
const u16 *tcg_ngpc_chao_pal_b(u8 pal_idx);
void tcg_ngpc_k2ge_set_chao_pal(TcgNgpcK2geState *st, u8 pal_idx);
void tcg_ngpc_k2ge_set_egg_pal(TcgNgpcK2geState *st, u8 pal_idx, u8 twotone);
void tcg_ngpc_k2ge_speech_show(TcgNgpcK2geState *st, u8 msg_idx, u8 w, u8 h);
void tcg_ngpc_k2ge_speech_clear(TcgNgpcK2geState *st);
void tcg_ngpc_k2ge_set_overlays(TcgNgpcK2geState *st, u8 stats_open, u8 match_peek);
void tcg_ngpc_k2ge_vblank_commit(void);

/*
 * Direct-to-VRAM per-frame render commit:
 *   - Syncs K2GE scroll registers from camera (160x152 over 240x160)
 *   - Applies GBA BLDY/BLDCNT fade to K2GE palettes when changed
 *   - Streams 2-sprite-layer Chao, Hand Cursor, Egg OAM + draw-list sprites
 *   - Draws OPTION menu, Shop panel, Speech bubbles, and Minigame HUD on SCR1
 *   - Updates st->frame_render_hash for devtrace telemetry
 */
void tcg_ngpc_k2ge_render_frame(
    TcgNgpcK2geState *st,
    const TcgCoreState *core,
    const TcgNgpcCamera *cam,
    u8 opt_open,
    u8 opt_cursor
);

/* Pure K2GE color fade helper (exposed for host unit tests) */
u16  tcg_ngpc_k2ge_fade_color(u16 k2ge_bgr444, u8 fade_level, u8 to_white);

#endif /* TCG_NGPC_K2GE_H */
