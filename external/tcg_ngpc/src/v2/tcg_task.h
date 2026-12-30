/*
 * tcg_task.h - Lifted EU 70-slot task system and priority sprite draw list.
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_TASK_H
#define TCG_V2_TASK_H

#include "tcg_core.h"

/* @va 0x02000C44 @status AB_PASS */
void tcg_v2_task_system_init(TcgCoreState *core, TcgOamEntry *oam_out);

/* @va 0x02000CB8 @status AB_PASS */
void tcg_v2_tasks_run(TcgCoreState *core);

/* @va 0x02000CE0 @status AB_PASS */
void tcg_v2_task_null_fn(TcgCoreState *core, TcgTask *task);

/* @va 0x02000CE4 @status AB_PASS */
TcgTask *tcg_v2_task_create(
    TcgCoreState *core,
    TcgTaskFn fn,
    TcgTask *ref_task,
    u8 insert_before
);

/* @va 0x02000D90 @status AB_PASS */
void tcg_v2_task_destroy(TcgCoreState *core, TcgTask *task);

/* Task 0 sentinel callback (EU 0x02000DEC): resets priority draw lists */
void tcg_v2_sprite_draw_list_init(TcgCoreState *core, TcgTask *task);

/* @va 0x02000E30 @status AB_PASS */
void tcg_v2_sprite_draw_list_add(TcgCoreState *core, u8 task_idx, u8 prio);

#endif /* TCG_V2_TASK_H */
