/*
 * tcg_task.c - Lifted EU 70-slot task system and priority sprite draw list.
 * Verified against build/oracle/sa1eu_tcg.gba (Ghidra EU project sa1eu-tcg).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#include "tcg_task.h"
#include "tcg_gfx_core.h"

/*
 * Task 0 sentinel callback (EU internal helper 0x02000DEC).
 * Resets 4 priority draw-list tails to 0..3, clears all node next pointers,
 * and sets draw_list_alloc = 4.
 */
void tcg_v2_sprite_draw_list_init(TcgCoreState *core, TcgTask *task) {
    u8 i;
    (void)task;

    for (i = 0u; i < TCG_DRAW_PRIO_COUNT; ++i) {
        core->draw_list_tail[i] = i;
        core->draw_nodes[i].next = 0u;
    }
    core->draw_list_alloc = TCG_DRAW_PRIO_COUNT;
    for (i = TCG_DRAW_PRIO_COUNT; i < TCG_DRAW_NODE_COUNT; ++i) {
        core->draw_nodes[i].next = 0u;
    }
}

/*
 * @va 0x02000CE0
 * @status AB_PASS
 * EU TaskTailSentinel: no-op tail sentinel (slot 1).
 */
void tcg_v2_task_null_fn(TcgCoreState *core, TcgTask *task) {
    (void)core;
    (void)task;
}

/*
 * Setter helper so NgpCraft TLCS-900 codegen does not self-clobber XIZ when
 * assigning a function symbol to a struct field at offset > 0x7F.
 */
static void set_task_fn(TcgTask *t, TcgTaskFn fn) {
    t->fn = fn;
}

/*
 * @va 0x02000C44
 * @status AB_PASS
 * EU TaskSystemInit: calls OamInit, initializes sentinel slots 0 and 1,
 * populates 70-slot free ring queue [2..71], and zeroes task counters and
 * active_sort_count (0x030046B0).
 */
void tcg_v2_task_system_init(TcgCoreState *core, TcgOamEntry *oam_out) {
    s16 i;

    tcg_v2_oam_init(core, oam_out);

    /* Slot 0: head sentinel -> SpriteDrawListInit */
    set_task_fn(&core->tasks[0], tcg_v2_sprite_draw_list_init);
    core->tasks[0].self_idx = 0u;
    core->tasks[0].prev_idx = 0u;
    core->tasks[0].next_idx = 1u;

    /* Slot 1: tail sentinel -> TaskNullFn */
    set_task_fn(&core->tasks[1], tcg_v2_task_null_fn);
    core->tasks[1].self_idx = 1u;
    core->tasks[1].prev_idx = 0u;
    core->tasks[1].next_idx = 0u;

    /* Free queue slots 0..69 hold task indices 2..71 */
    for (i = (s16)(TCG_TASK_USER_MAX - 1u); i >= 0; --i) {
        core->task_free_queue[i] = (u8)(i + 2);
    }

    core->garden.active_sort_count = 0u;
    core->task_free_tail = 0u;
    core->task_free_head = 0u;
    core->task_used_count = 0u;
}

/*
 * @va 0x02000CB8
 * @status AB_PASS
 * EU TasksRun: walks active doubly-linked task list from slot 0 until next==0.
 */
void tcg_v2_tasks_run(TcgCoreState *core) {
    TcgTask *tasks = core->tasks;
    u8 idx = 0u;
    TcgTask *task;

    do {
        task = &tasks[idx];
        if (task->fn != 0) {
            task->fn(core, task);
        }
        idx = task->next_idx;
    } while (idx != 0u);
}

/*
 * @va 0x02000CE4
 * @status AB_PASS
 * EU TaskCreate: allocates a slot from the 70-entry ring buffer, links it
 * before (insert_before != 0) or after (insert_before == 0) ref_task, and
 * clears the EU-initialized fields (preserving x_int/y_int/work[1..]).
 */
TcgTask *tcg_v2_task_create(
    TcgCoreState *core,
    TcgTaskFn fn,
    TcgTask *ref_task,
    u8 insert_before
) {
    u8 head;
    u8 idx;
    TcgTask *task;

    if (core->task_used_count > (u8)(TCG_TASK_USER_MAX - 1u)) {
        return 0;
    }

    head = core->task_free_head;
    idx = core->task_free_queue[head];
    head = (u8)(head + 1u);
    if (head > (u8)(TCG_TASK_USER_MAX - 1u)) {
        head = 0u;
    }
    core->task_free_head = head;

    task = &core->tasks[idx];
    task->fn = fn;
    task->self_idx = idx;

    if (insert_before != 0u) {
        u8 prev = ref_task->prev_idx;
        task->prev_idx = prev;
        task->next_idx = ref_task->self_idx;
        core->tasks[prev].next_idx = idx;
        ref_task->prev_idx = idx;
    } else {
        u8 next = ref_task->next_idx;
        task->prev_idx = ref_task->self_idx;
        task->next_idx = next;
        core->tasks[next].prev_idx = idx;
        ref_task->next_idx = idx;
    }

    task->work0 = 0u;
    task->attr2_hi = 0u;
    task->attr1_hi = 0u;
    task->attr0_hi = 0u;
    task->y_frac = 0u;
    task->x_frac = 0u;
    task->flags = 0u;
    task->affine_slot = 0xFFu;

    core->task_used_count = (u8)(core->task_used_count + 1u);
    return task;
}

/*
 * @va 0x02000D90
 * @status AB_PASS
 * EU TaskDestroy: unlinks task from doubly-linked list and returns its slot
 * to the free ring buffer.
 */
void tcg_v2_task_destroy(TcgCoreState *core, TcgTask *task) {
    u8 prev;
    u8 next;
    u8 tail;

    prev = task->prev_idx;
    next = task->next_idx;
    core->tasks[prev].next_idx = next;
    core->tasks[next].prev_idx = prev;

    tail = core->task_free_tail;
    core->task_free_queue[tail] = task->self_idx;
    tail = (u8)(tail + 1u);
    if (tail > (u8)(TCG_TASK_USER_MAX - 1u)) {
        tail = 0u;
    }
    core->task_free_tail = tail;

    core->task_used_count = (u8)(core->task_used_count - 1u);
}

/*
 * @va 0x02000E30
 * @status AB_PASS
 * EU SpriteDrawListAdd: appends task_idx to priority bucket prio (0..3).
 */
void tcg_v2_sprite_draw_list_add(TcgCoreState *core, u8 task_idx, u8 prio) {
    u8 tail_node;
    u8 alloc;

    tail_node = core->draw_list_tail[prio];
    alloc = core->draw_list_alloc;
    core->draw_nodes[tail_node].next = alloc;
    core->draw_nodes[alloc].task_idx = task_idx;
    core->draw_list_alloc = (u8)(alloc + 1u);
    core->draw_list_tail[prio] = alloc;
}
