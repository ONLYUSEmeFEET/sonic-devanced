/*
 * tcg_chao_life.h - Lifted EU Chao lifecycle AI brain, walk direction,
 * body sprite animator, emotiball, eye blink, and ground shadow tasks
 * (0x020052E8, 0x02005904, 0x0200596C, 0x02005990, 0x02005E24, 0x02005F44,
 * 0x0200605C).
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_CHAO_LIFE_H
#define TCG_V2_CHAO_LIFE_H

#include "tcg_core.h"

#define TCG_CHAO_FRUIT_SLOTS        8u
#define TCG_CHAO_HEAD_TABLE_COUNT   67u
#define TCG_CHAO_BODY_BASE_TILE     0x01A4u

/* Output metadata from ChaoBodySpriteTask for OAM/host binding */
typedef struct TcgChaoSpriteOut {
    u8 updated;
    u8 oam_idx;
} TcgChaoSpriteOut;

/* @va 0x020052E8 @status AB_PASS */
void tcg_v2_chao_decide_action(
    TcgCoreState *core,
    TcgTask *chao,
    const u8 *fruit_active,
    u8 *opt_target_fruit_task
);

/* @va 0x02005904 @status AB_PASS */
void tcg_v2_chao_pick_walk_dir(TcgCoreState *core, TcgTask *chao);

/* @va 0x0200596C @status AB_PASS */
u8 tcg_v2_chao_dir12_to_dir4(u8 dir12);

/* @va 0x02005990 @status AB_PASS */
void tcg_v2_chao_body_sprite_task(TcgCoreState *core, TcgTask *task);
void tcg_v2_chao_body_sprite_task_ex(
    TcgCoreState *core,
    TcgTask *task,
    u8 chao_alive,
    const TcgTask *opt_aux_task,
    TcgChaoSpriteOut *opt_out
);

/* @va 0x02005E24 @status AB_PASS */
void tcg_v2_chao_emotiball_task(TcgCoreState *core, TcgTask *task);
void tcg_v2_chao_emotiball_task_ex(
    TcgCoreState *core,
    TcgTask *task,
    u8 chao_alive,
    TcgChaoSpriteOut *opt_out
);

/* @va 0x02005F44 @status AB_PASS */
void tcg_v2_chao_eye_blink_task(TcgCoreState *core, TcgTask *task);
void tcg_v2_chao_eye_blink_task_ex(
    TcgCoreState *core,
    TcgTask *task,
    u8 chao_alive,
    TcgChaoSpriteOut *opt_out
);

/* @va 0x0200605C @status AB_PASS */
void tcg_v2_chao_shadow_task(TcgCoreState *core, TcgTask *task);
void tcg_v2_chao_shadow_task_ex(
    TcgCoreState *core,
    TcgTask *task,
    u8 chao_alive
);

#endif /* TCG_V2_CHAO_LIFE_H */
