/*
 * tcg_chao.h - Lifted EU Hand Cursor, Egg Lifecycle, and Chao AI core (w3a).
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 *
 * Covers EU functions:
 *   0x0200338C  GardenHandCursorTask
 *   0x02003868  HandTreeShakeTask
 *   0x0200399C  HandPettingTask
 *   0x02003A48  EggInitTask
 *   0x02003AF8  EggIdleTask
 *   0x02003BAC  EggHatchAnimTask
 *   0x02003D74  EggShellPieceTask
 *   0x02003FE8  ChaoMainBehaviorTask (split into <= 4 KiB helpers; includes
 *               internal Thumb long-branch blocks 0x02004C9E, 0x020051BA,
 *               0x020051D4, 0x02005204, 0x0200522A)
 *   0x02005248  ChaoMoveAndBounce
 */
#ifndef TCG_V2_CHAO_H
#define TCG_V2_CHAO_H

#include "tcg_core.h"

/* Canonical EU task / OAM / buffer VAs referenced by w3a */
#define TCG_VA_HAND_CURSOR        0x0200338Dul
#define TCG_VA_HAND_TREE_SHAKE    0x02003869ul
#define TCG_VA_HAND_PETTING       0x0200399Dul
#define TCG_VA_EGG_INIT           0x02003A49ul
#define TCG_VA_EGG_IDLE           0x02003AF9ul
#define TCG_VA_EGG_HATCH_ANIM     0x02003BADul
#define TCG_VA_EGG_SHELL_PIECE    0x02003D75ul
#define TCG_VA_CHAO_WAIT_INIT     0x02003E25ul
#define TCG_VA_CHAO_MAIN          0x02003FE9ul
#define TCG_VA_FRUIT_HELD         0x02006B05ul
#define TCG_VA_EGG_HELD           0x02006DADul
#define TCG_VA_TOY_HELD           0x02006EADul
#define TCG_VA_TOY_END            0x0200723Dul
#define TCG_VA_FRUIT_EAT_FX       0x02007569ul
#define TCG_VA_TASK_DESTROY       0x02000D91ul
#define TCG_VA_MINIGAME_MATCH     0x020091D5ul
#define TCG_VA_MINIGAME_RPS       0x0200B5CDul
#define TCG_VA_FADE_OUT_BLACK     0x02001A79ul

#define TCG_VA_OAM_EGG_IDLE       0x02018C88ul
#define TCG_VA_OAM_EGG_HATCH      0x02018C90ul
#define TCG_VA_SPEECH_TM_SRC      0x0203F800ul
#define TCG_VA_SPEECH_BG_BASE     0x0600E800ul
#define TCG_VA_SPEECH_BG_CENTER   0x0600E816ul

#define TCG_TASK_IDX_NONE         0xFFu

/* External downstream callbacks (wired by w3b/w4/w5 or oracle2 hooks_w3a.c) */
typedef struct TcgChaoEnv {
    void *user_ctx;
    void (*on_task_set_fn)(void *ctx, TcgTask *task, u32 fn_va);
    void (*on_task_set_oam)(void *ctx, TcgTask *task, u32 oam_va);
    void (*on_egg_destroy)(void *ctx, TcgCoreState *core, TcgTask *task);
    void (*on_chao_pick_next_action)(void *ctx, TcgCoreState *core, TcgTask *task);
    u8   (*on_render_speech_box)(void *ctx, u8 msg_id, u8 *out_w, u8 *out_h);
    void (*on_tm_queue_push_va)(
        void *ctx,
        TcgCoreState *core,
        u32 src_va,
        u32 dst_va,
        u8 w,
        u8 h,
        u16 tile_val
    );
    void (*on_obj_affine_set)(void *ctx, u8 affine_slot, u16 sx, u16 sy, u16 angle);
    void (*on_bgm_fade_out)(void *ctx, u16 speed);
    void (*on_song_start)(void *ctx, u16 song_id);
    void (*on_song_stop)(void *ctx, u16 song_id);
} TcgChaoEnv;

/* Compact Chao & Egg runtime state mirroring EU IWRAM 0x03000998..0x03000DD7 (36 B) */
typedef struct TcgChaoRuntime {
    s16 need_timers[6];      /* 0x030009A8..0x030009B3 */
    u16 pet_cooldown;        /* 0x030009B6 */
    u16 egg_affine_src[3];   /* 0x03000A30..0x03000A35 */
    u8  fruit_present[8];    /* 0x03000DD0..0x03000DD7 */
    u8  target_fruit_idx;    /* 0x03000998 */
    u8  chao_task_idx;       /* 0x030009A0 -> task index or 0xFF */
    u8  tv_task_idx;         /* 0x030009A4 -> task index or 0xFF */
    u8  pad0;
    const TcgChaoEnv *env;
} TcgChaoRuntime;

/* Compact global singleton for standalone NGPC build */
extern TcgChaoRuntime g_tcg_chao_rt;

/* @va 0x0200338C @status AB_PASS */
void tcg_v2_garden_hand_cursor_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
);

/* @va 0x02003868 @status AB_PASS */
void tcg_v2_hand_tree_shake_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
);

/* @va 0x0200399C @status AB_PASS */
void tcg_v2_hand_petting_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
);

/* @va 0x02003A48 @status AB_PASS */
void tcg_v2_egg_init_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
);

/* @va 0x02003AF8 @status AB_PASS */
void tcg_v2_egg_idle_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
);

/* @va 0x02003BAC @status AB_PASS */
void tcg_v2_egg_hatch_anim_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
);

/* @va 0x02003D74 @status AB_PASS */
void tcg_v2_egg_shell_piece_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
);

/* @va 0x02003FE8 @status AB_PASS */
void tcg_v2_chao_main_behavior_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
);

/* @va 0x02005248 @status AB_PASS */
void tcg_v2_chao_move_and_bounce(TcgTask *task);

#endif /* TCG_V2_CHAO_H */
