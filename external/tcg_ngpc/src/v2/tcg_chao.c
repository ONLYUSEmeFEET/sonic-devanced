/*
 * tcg_chao.c - Lifted EU Hand Cursor, Egg Lifecycle, and Chao AI core (w3a).
 *
 * Verified against build/oracle/sa1eu_tcg.gba (Ghidra EU project sa1eu-tcg).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 * Every function is decomposed so no single compiled function exceeds 4 KiB.
 */
#include "tcg_chao.h"
#include "tcg_task.h"
#include "tcg_gfx_core.h"
#include "tcg_rng.h"
#include "tcg_main.h"

TcgChaoRuntime g_tcg_chao_rt;

/* EU hitbox table @ 0x02018DA0 (8 interaction kinds x 4 signed bytes: x0, w, y0, h)
 * Flat 1D layout avoids NgpCraft 0.1.0-alpha 2D-array codegen hazards. */
static const s8 k_eu_hitboxes[32] = {
    -10, 21, -21, 22, /* 0: Chao */
     -8, 16, -14, 15, /* 1: Egg */
     -8, 16, -14, 15, /* 2: Fruit */
     -8, 16, -14, 15, /* 3: Tree */
    -12, 24, -13, 14, /* 4: Minigame icon */
     -8, 16, -14, 14, /* 5: Toy (small) */
    -12, 24, -23, 24, /* 6: Toy (medium) */
    -12, 24, -23, 24  /* 7: Toy (large) */
};

/* EU fruit stat delta table @ 0x0200E9C0 (7 fruits x 7 signed bytes: mood, belly, Swim, Fly, Run, Power, Stamina) */
static const s8 k_eu_fruit_stats[7][7] = {
    {  1, 2,  3, -2, -2,  3,  1 },
    {  0, 1,  2,  5, -1, -1,  3 },
    {  2, 2,  4, -3,  4, -3,  2 },
    { -1, 1,  0, -1,  3,  4,  2 },
    {  1, 2, -2,  3,  3, -2,  1 },
    {  2, 2, -3,  4, -3,  4,  2 },
    { -3, 0,  3,  1,  3,  2, -5 }
};

/* EU garden walkability/pond collision grid @ 0x02019E3C (20 rows x 22 cols, 1 = blocked) */
static const u8 k_eu_garden_coll[20][22] = {
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0,0,0,0 },
    { 1,1,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0,0 },
    { 1,1,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0,0 },
    { 1,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0,0,0 },
    { 1,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0,0,0 }
};

/* ---- Compact endian-safe task field helpers ---- */

static void task_add_x32(TcgTask *t, s32 delta) {
    u32 v = ((u32)(u16)t->x_int << 16) | (u32)t->x_frac;
    v = (v + (u32)delta) & 0xFFFFFFFFul;
    t->x_frac = (u16)(v & 0xFFFFu);
    t->x_int = (s16)((v >> 16) & 0xFFFFu);
}

static void task_add_y32(TcgTask *t, s32 delta) {
    u32 v = ((u32)(u16)t->y_int << 16) | (u32)t->y_frac;
    v = (v + (u32)delta) & 0xFFFFFFFFul;
    t->y_frac = (u16)(v & 0xFFFFu);
    t->y_int = (s16)((v >> 16) & 0xFFFFu);
}

static u16 task_rd_w20(const TcgTask *t) {
    return tcg_rd_u16_le(&t->work[3]);
}

static void task_wr_w20(TcgTask *t, u16 v) {
    tcg_wr_u16_le(&t->work[3], v);
}

static u16 task_rd_w22(const TcgTask *t) {
    return tcg_rd_u16_le(&t->work[5]);
}

static void task_wr_w22(TcgTask *t, u16 v) {
    tcg_wr_u16_le(&t->work[5], v);
}

static u8 garden_coll_at(s16 x, s16 y) {
    s16 col = (s16)(x >> 3);
    s16 row = (s16)(y >> 3);
    if (row < 14 || row >= 20 || col < 0 || col >= 22) {
        return 0u;
    }
    return k_eu_garden_coll[(u16)row][(u16)col];
}

static void env_set_task_fn(const TcgChaoRuntime *rt, TcgTask *t, u32 fn_va) {
    if (rt != 0 && rt->env != 0 && rt->env->on_task_set_fn != 0) {
        rt->env->on_task_set_fn(rt->env->user_ctx, t, fn_va);
    }
}

static void env_set_task_oam(const TcgChaoRuntime *rt, TcgTask *t, u32 oam_va) {
    if (rt != 0 && rt->env != 0 && rt->env->on_task_set_oam != 0) {
        rt->env->on_task_set_oam(rt->env->user_ctx, t, oam_va);
    }
}

static void env_song_start(const TcgChaoRuntime *rt, u16 song_id) {
    if (rt != 0 && rt->env != 0 && rt->env->on_song_start != 0) {
        rt->env->on_song_start(rt->env->user_ctx, song_id);
    } else {
        m4aSongNumStart(song_id);
    }
}

static void env_song_stop(const TcgChaoRuntime *rt, u16 song_id) {
    if (rt != 0 && rt->env != 0 && rt->env->on_song_stop != 0) {
        rt->env->on_song_stop(rt->env->user_ctx, song_id);
    } else {
        m4aSongNumStop(song_id);
    }
}

static void env_bgm_fade_out(const TcgChaoRuntime *rt, u16 speed) {
    if (rt != 0 && rt->env != 0 && rt->env->on_bgm_fade_out != 0) {
        rt->env->on_bgm_fade_out(rt->env->user_ctx, speed);
    } else {
        m4aMPlayFadeOut(&gMPlayInfo_BGM, speed);
    }
}

static void env_tm_push(
    const TcgChaoRuntime *rt,
    TcgCoreState *core,
    u32 src_va,
    u32 dst_va,
    u8 w,
    u8 h,
    u16 tile_val
) {
    if (rt != 0 && rt->env != 0 && rt->env->on_tm_queue_push_va != 0) {
        rt->env->on_tm_queue_push_va(rt->env->user_ctx, core, src_va, dst_va, w, h, tile_val);
    } else {
        tcg_v2_tilemap_queue_push(core, 0, 0, w, h, tile_val);
    }
}

static void env_pick_next_action(
    const TcgChaoRuntime *rt,
    TcgCoreState *core,
    TcgTask *task
) {
    if (rt != 0 && rt->env != 0 && rt->env->on_chao_pick_next_action != 0) {
        rt->env->on_chao_pick_next_action(rt->env->user_ctx, core, task);
    }
}

/* ---- Hand Cursor & Interaction Tasks ---- */

static void hand_move_with_dpad(TcgCoreState *core, TcgTask *task) {
    u8 held_obj;
    u16 spd_card;
    u16 spd_diag;
    s32 dx;
    s32 dy;
    u16 dpad;

    held_obj = task->flags;
    if (held_obj != 0u) {
        task->base_tile = 0x00B0u;
        core->garden.action_active = 1u;
    } else {
        task->base_tile = 0x00ACu;
    }

    spd_card = (u16)((((u32)task_rd_w22(task) * 0x105ul) >> 8) & 0xFFFFu);
    if (spd_card > 0x0380u) {
        spd_card = 0x0380u;
    }
    task_wr_w22(task, spd_card);

    spd_diag = (u16)((((u32)task_rd_w20(task) * 0x105ul) >> 8) & 0xFFFFu);
    if (spd_diag > 0x0279u) {
        spd_diag = 0x0279u;
    }
    task_wr_w20(task, spd_diag);

    dx = 0;
    dy = 0;
    dpad = (u16)(core->input.held & 0x00F0u);
    switch (dpad) {
    case 0x0040u: /* UP */
        dy = -(s32)spd_card;
        break;
    case 0x0080u: /* DOWN */
        dy = (s32)spd_card;
        break;
    case 0x0020u: /* LEFT */
        dx = -(s32)spd_card;
        break;
    case 0x0010u: /* RIGHT */
        dx = (s32)spd_card;
        break;
    case 0x0060u: /* UP + LEFT */
        dx = -(s32)spd_diag;
        dy = -(s32)spd_diag;
        break;
    case 0x0050u: /* UP + RIGHT */
        dx = (s32)spd_diag;
        dy = -(s32)spd_diag;
        break;
    case 0x00A0u: /* DOWN + LEFT */
        dx = -(s32)spd_diag;
        dy = (s32)spd_diag;
        break;
    case 0x0090u: /* DOWN + RIGHT */
        dx = (s32)spd_diag;
        dy = (s32)spd_diag;
        break;
    default:
        break;
    }

    task_add_x32(task, dx << 8);
    task_add_y32(task, dy << 8);

    if (task->x_int < 0x10) {
        task->x_int = 0x10;
    } else if (task->x_int > 0xDF) {
        task->x_int = 0xDF;
    }
    if (held_obj != 0u && task->x_int > 0xA0) {
        task->x_int = 0xA0;
    }

    if (task->y_int < 0x04) {
        task->y_int = 0x04;
    } else if (task->y_int > 0x8F) {
        task->y_int = 0x8F;
    }
    if (held_obj != 0u && task->y_int > 0x8C) {
        task->y_int = 0x8C;
    }
}

static void hand_handle_a_press(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    s16 cx;
    s16 cy;
    s16 i;

    if ((core->input.new_pressed & TCG_BTN_A) == 0u) {
        return;
    }
    if (task->x_int <= (s16)core->garden.shop_boundary_x) {
        return;
    }
    if (core->garden.active_sort_count == 0u) {
        return;
    }

    cx = (s16)(task->x_int - 8);
    cy = (s16)(task->y_int + 8);

    for (i = (s16)core->garden.active_sort_count - 1; i >= 0; --i) {
        TcgTask *target = &core->tasks[core->ysort_sorted[i]];
        u8 kind = target->affine_slot;
        s16 x0;
        s16 y0;

        if (kind == 0xFFu || kind > 7u) {
            continue;
        }
        {
            u8 hb = (u8)(kind << 2);
            x0 = (s16)(target->x_int + (s16)k_eu_hitboxes[hb]);
            if (cx < x0 || (s16)(x0 + (s16)k_eu_hitboxes[(u8)(hb + 1u)]) < cx) {
                continue;
            }
            y0 = (s16)(target->y_int + (s16)k_eu_hitboxes[(u8)(hb + 2u)]);
            if (cy < y0 || (s16)(y0 + (s16)k_eu_hitboxes[(u8)(hb + 3u)]) < cy) {
                continue;
            }
        }

        if (kind == 4u && ((core->main.state_flags & 4u) == 0u)) {
            env_bgm_fade_out(rt, 1u);
            env_song_start(rt, 0x0Cu);
            core->main.next_cb_va = (target->param_a != 0u)
                ? TCG_VA_MINIGAME_RPS
                : TCG_VA_MINIGAME_MATCH;
            core->main.main_cb_va = TCG_VA_FADE_OUT_BLACK;
            core->main.state_flags = (u8)(core->main.state_flags | 3u);
            return;
        }
        if (kind == 3u) {
            env_song_start(rt, 0x15u);
            task->x_int = target->x_int;
            task->y_int = (s16)(target->y_int - 0x10);
            task->work[0] = (u8)(target->work[0] + 1u);
            task->base_tile = 0x00B0u;
            task->param_a = 0u;
            task->work0 = 0u;
            task->param_b = target->self_idx;
            env_set_task_fn(rt, task, TCG_VA_HAND_TREE_SHAKE);
            core->garden.action_active = 1u;
            return;
        }
        if (kind >= 5u && kind <= 7u) {
            env_song_start(rt, 0x15u);
            task->flags = 1u;
            task->x_int = target->x_int;
            task->y_int = (s16)(target->y_int - 0x13);
            env_set_task_fn(rt, target, TCG_VA_TOY_HELD);
            core->garden.action_active = 1u;
            core->input.new_pressed = (u16)(core->input.new_pressed & 0xFFFEu);
            return;
        }
        if (kind == 2u) {
            env_song_start(rt, 0x15u);
            task->flags = 1u;
            task->x_int = target->x_int;
            task->y_int = (s16)(target->y_int - 0x13);
            env_set_task_fn(rt, target, TCG_VA_FRUIT_HELD);
            core->garden.action_active = 1u;
            core->input.new_pressed = (u16)(core->input.new_pressed & 0xFFFEu);
            return;
        }
        if (kind == 1u) {
            if (core->garden.chao_present != 0 &&
                core->save_sector[TCG_SAV_OFF_CHAO_STATE] != 0u) {
                task->x_int = target->x_int;
                task->work[2] = 0x11u;
                task->y_int = (s16)(target->y_int - 0x11);
                task->work[0] = (u8)(target->work[0] + 1u);
                task->base_tile = 0x00B8u;
                task->work[1] = 0u;
                task->param_a = 0u;
                task->work0 = 0u;
                task->param_b = target->self_idx;
                env_set_task_fn(rt, task, TCG_VA_HAND_PETTING);
                target->work0 = (u8)(target->work0 + 1u);
                core->garden.action_active = 1u;
                return;
            }
            env_song_start(rt, 0x15u);
            task->flags = 1u;
            task->x_int = target->x_int;
            task->y_int = (s16)(target->y_int - 0x13);
            env_set_task_fn(rt, target, TCG_VA_EGG_HELD);
            core->garden.action_active = 1u;
            core->input.new_pressed = (u16)(core->input.new_pressed & 0xFFFEu);
            return;
        }
        if (kind == 0u && rt->chao_task_idx < TCG_TASK_POOL_SIZE) {
            TcgTask *chao = &core->tasks[rt->chao_task_idx];
            if ((chao->work[1] & 2u) != 0u) {
                task->work[1] = 0u;
                task->work[2] = 0x17u;
                task->work[0] = (u8)(target->work[0] + 1u);
                task->base_tile = 0x00B8u;
                task->param_a = 0u;
                task->work0 = 0u;
                task->param_b = target->self_idx;
                env_set_task_fn(rt, task, TCG_VA_HAND_PETTING);
                if (chao->attr1_hi == 0x22u) {
                    chao->work0 = 0x3Cu;
                } else if (chao->attr1_hi == 0x17u) {
                    task->work[2] = 0x13u;
                    task->work[1] = ((chao->flags & 0x80u) != 0u) ? 2u : 0xFEu;
                    if (chao->work0 == 0u) {
                        chao->work0 = 0x3Cu;
                    }
                } else {
                    chao->flags = 0u;
                    chao->attr1_hi = 0x10u;
                }
                task->x_int = (s16)((s16)(s8)task->work[1] + target->x_int);
                task->y_int = (s16)(target->y_int - (s16)(s8)task->work[2]);
                core->garden.action_active = 1u;
                return;
            }
        }
    }
}

/*
 * @va 0x0200338C
 * @status AB_PASS
 * EU GardenHandCursorTask: 8-way accelerated D-pad movement and A-button
 * interaction dispatch against Y-sorted garden entities.
 */
void tcg_v2_garden_hand_cursor_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    u8 sf = core->main.state_flags;

    if ((sf & 0x50u) != 0u) {
        return;
    }
    if ((sf & 0x20u) != 0u && task->flags == 0u) {
        return;
    }
    if (core->garden.cursor_lock != 0u) {
        return;
    }

    task->attr2_hi = 0x14u;
    tcg_v2_sprite_draw_list_add(core, task->self_idx, 1u);

    if ((core->main.state_flags & 0x83u) != 0u) {
        return;
    }

    if ((core->input.held & 0x00F0u) != 0u) {
        hand_move_with_dpad(core, task);
        return;
    }

    task_wr_w22(task, 0x0180u);
    task_wr_w20(task, 0x010Fu);
    if (task->flags != 0u) {
        task->base_tile = 0x00B0u;
        core->garden.action_active = 1u;
        return;
    }

    hand_handle_a_press(core, rt, task);
}

/*
 * Extracted phase helper (avoids NgpCraft 0.1.0-alpha Pitfall #22 where
 * computing target before a switch jump table drops the XIZ pointer copy).
 */
static void hand_tree_shake_step(
    TcgChaoRuntime *rt,
    TcgTask *task,
    TcgTask *target
) {
    u8 phase = task->work0;

    if (phase == 0u || phase == 3u) {
        u8 pa = (u8)(task->param_a + 1u);
        task->param_a = pa;
        if (pa > 7u) {
            task->param_a = 0u;
            if (phase == 0u) {
                target->work0 = (u8)(target->work0 + 1u);
            }
            task->work0 = (u8)(phase + 1u);
        }
        return;
    }
    if (phase == 1u || phase == 4u) {
        u8 pa;
        task->y_int = (s16)(task->y_int - 1);
        target->y_int = (s16)(target->y_int - 1);
        pa = (u8)(task->param_a + 1u);
        task->param_a = pa;
        if (pa != 0u) {
            task->param_a = 0u;
            task->work0 = (u8)(phase + 1u);
        }
        return;
    }
    if (phase == 2u || phase == 5u) {
        u8 pa = (u8)(task->param_a + 1u);
        task->param_a = pa;
        if (pa > 0x0Fu) {
            task->param_a = 0u;
            if (phase == 2u) {
                task->y_int = (s16)(task->y_int + 1);
                target->y_int = (s16)(target->y_int + 1);
            } else {
                env_song_start(rt, 0x0Du);
                target->work0 = (u8)(target->work0 + 1u);
            }
            task->work0 = (u8)(phase + 1u);
        }
        return;
    }
    if (phase == 6u) {
        s16 s = tcg_v2_sin256(task->param_a);
        s16 ny = (s16)((s16)target->work[0] - (s16)(s >> 4));
        u8 pa;
        target->y_int = ny;
        task->y_int = (s16)(ny - 0x10);
        pa = (u8)(task->param_a + 5u);
        task->param_a = pa;
        if (pa > 0x3Fu) {
            task->param_a = 0u;
            task->base_tile = 0x00B4u;
            task->work0 = 7u;
        }
        return;
    }
    if (phase == 7u) {
        u8 pa = (u8)(task->param_a + 1u);
        task->param_a = pa;
        if (pa > 0x0Bu) {
            env_set_task_fn(rt, task, TCG_VA_HAND_CURSOR);
            target->flags = 1u;
        }
    }
}

/*
 * @va 0x02003868
 * @status AB_PASS
 * EU HandTreeShakeTask: multi-phase animation shaking a garden tree/weed.
 */
void tcg_v2_hand_tree_shake_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    core->garden.action_active = 1u;
    if ((core->main.state_flags & TCG_MAIN_FLAG_PAUSED) == 0u) {
        TcgTask *target = &core->tasks[task->param_b];
        hand_tree_shake_step(rt, task, target);
    }

    task->attr2_hi = 0x1Cu;
    tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
}

/*
 * @va 0x0200399C
 * @status AB_PASS
 * EU HandPettingTask: sinusoidal petting hand motion over Chao or Egg.
 */
void tcg_v2_hand_petting_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    core->garden.action_active = 1u;
    if ((core->main.state_flags & TCG_MAIN_FLAG_PAUSED) == 0u) {
        TcgTask *target;
        u8 step = task->param_a;
        s16 sx;
        s16 sy;

        if (step == 0u || step == 0x42u || step == 0x81u) {
            env_song_start(rt, 0x13u);
        }

        target = &core->tasks[task->param_b];
        sx = (s16)((s32)tcg_v2_sin256((u8)((step & 0x7Fu) << 1)) / 0x41);
        task->x_int = (s16)((s16)(s8)task->work[1] + (target->x_int - sx));

        sy = (s16)((s32)tcg_v2_cos256((u8)((step & 0x3Fu) << 2)) / 0xC0);
        task->y_int = (s16)((target->y_int - sy) - (s16)(s8)task->work[2]);

        step = (u8)(step + 3u);
        task->param_a = step;
        if (step > 0xBFu) {
            env_set_task_fn(rt, task, TCG_VA_HAND_CURSOR);
        }
    }

    task->attr2_hi = 0x1Cu;
    tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
}

/* ---- Egg Lifecycle Tasks ---- */

/*
 * @va 0x02003A48
 * @status AB_PASS
 * EU EggInitTask: initializes egg sprite/position from save_sector, pushes egg
 * upward out of pond collision tiles, queues egg palette load, and enters EggIdleTask.
 */
void tcg_v2_egg_init_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    u8 egg_y;
    u8 color_idx;
    u16 idx;

    task->x_int = (s16)core->save_sector[TCG_SAV_OFF_EGG_X];
    if (core->save_sector[TCG_SAV_OFF_EGG_Y] > 0x9Fu) {
        core->save_sector[TCG_SAV_OFF_EGG_Y] = 0x9Fu;
    }
    egg_y = core->save_sector[TCG_SAV_OFF_EGG_Y];
    task->work[0] = egg_y;
    task->y_int = (s16)egg_y;

    env_set_task_oam(rt, task, TCG_VA_OAM_EGG_IDLE);
    color_idx = task->param_a;
    task->base_tile = (color_idx != 0u) ? 0x00DCu : 0x00D8u;
    task->attr2_hi = 0xECu;
    task->affine_slot = 1u;

    idx = (u16)((u32)(egg_y >> 3) * 0x16u + (u32)(s32)(task->x_int >> 3));
    while (idx < 440u && k_eu_garden_coll[idx / 22u][idx % 22u] != 0u) {
        idx = (u16)(idx - 0x16u);
        task->y_int = (s16)(task->y_int - 8);
    }

    task->work[0] = (u8)(task->y_int & 0xFF);
    core->save_sector[TCG_SAV_OFF_EGG_Y] = task->work[0];
    task->work0 = 0u;
    task->x_frac = 0x0708u; /* 1800 frames = 30s */
    core->pal_req.egg_idx = color_idx;
    core->pal_req.egg_dirty = 1u;
    env_set_task_fn(rt, task, TCG_VA_EGG_IDLE);

    tcg_v2_egg_idle_task(core, rt, task);
}

/*
 * @va 0x02003AF8
 * @status AB_PASS
 * EU EggIdleTask: ticks hatch countdown when garden has no Chao, accelerates
 * to 60 frames after 3 pets, and transitions into EggHatchAnimTask.
 */
void tcg_v2_egg_idle_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    if ((core->main.state_flags & 0x10u) != 0u) {
        return;
    }
    if (core->save_sector[TCG_SAV_OFF_EGG_STATE] == 0xFFu) {
        if (rt != 0 && rt->env != 0 && rt->env->on_egg_destroy != 0) {
            rt->env->on_egg_destroy(rt->env->user_ctx, core, task);
        }
        return;
    }

    if (task->work0 > 2u && task->x_frac > 0x3Cu) {
        task->x_frac = 0x3Cu;
    }

    if ((core->main.state_flags & 0xE3u) == 0u) {
        if (core->garden.chao_present == 0 ||
            core->save_sector[TCG_SAV_OFF_CHAO_STATE] == 0u) {
            task->work0 = 0u;
            task->x_frac = 0x0708u;
        } else {
            task->x_frac = (u16)(task->x_frac - 1u);
            if (task->x_frac == 0u) {
                env_set_task_oam(rt, task, TCG_VA_OAM_EGG_HATCH);
                task->attr1_hi = (u8)tcg_v2_affine_alloc(core);
                task->work[2] = 0u;
                task->work[1] = 0u;
                task->work0 = 0u;
                task->affine_slot = 0xFFu;
                env_set_task_fn(rt, task, TCG_VA_EGG_HATCH_ANIM);
                tcg_v2_egg_hatch_anim_task(core, rt, task);
                env_song_start(rt, 0x21u);
                return;
            }
        }
    }

    tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
}

/*
 * @va 0x02003BAC
 * @status AB_PASS
 * EU EggHatchAnimTask: stretches egg with affine matrix via ObjAffineSet,
 * spawns two EggShellPieceTask halves and calls InitNewChaoFromEgg on burst.
 */
void tcg_v2_egg_hatch_anim_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    u8 sf = core->main.state_flags;
    u16 sx;
    u16 sy;

    if ((sf & 0x60u) != 0u) {
        if (task->flags == 0u) {
            task->flags = 1u;
            env_song_stop(rt, 0x21u);
        }
        if ((s8)task->work[1] != 0) {
            task->work[1] = (u8)(task->work[1] - 1u);
        }
        if ((s8)task->work[2] != 0) {
            task->work[2] = (u8)(task->work[2] - 1u);
        }
        if ((task->work[1] | task->work[2]) == 0u) {
            tcg_v2_affine_free(core, task->attr1_hi);
            task->y_int = (s16)task->work[0];
            env_set_task_oam(rt, task, TCG_VA_OAM_EGG_IDLE);
            task->work0 = 0u;
            task->attr1_hi = 0u;
            task->flags = 0u;
            task->x_frac = 0x0708u;
            task->affine_slot = 1u;
            env_set_task_fn(rt, task, TCG_VA_EGG_IDLE);
            tcg_v2_egg_idle_task(core, rt, task);
            return;
        }
    } else if ((sf & 0x83u) == 0u) {
        if ((task->work0 & 1u) == 0u) {
            if ((core->main.frame_counter & 1ul) != 0ul) {
                s8 v = (s8)(task->work[1] + 1u);
                task->work[1] = (u8)v;
                if (v == 8 || v == 16) {
                    task->work0 = (u8)(task->work0 + 1u);
                }
            }
        } else {
            if ((core->main.frame_counter & 1ul) != 0ul) {
                s8 v = (s8)(task->work[2] + 1u);
                task->work[2] = (u8)v;
                if (v == 8) {
                    task->work0 = (u8)(task->work0 + 1u);
                } else if (v == 17) {
                    TcgTask *top_half;
                    TcgTask *bot_half;
                    u16 base_t;

                    top_half = tcg_v2_task_create(core, 0, task, 0u);
                    bot_half = tcg_v2_task_create(core, 0, task, 0u);
                    env_set_task_fn(rt, top_half, TCG_VA_EGG_SHELL_PIECE);
                    env_set_task_fn(rt, bot_half, TCG_VA_EGG_SHELL_PIECE);

                    top_half->flags = 1u;
                    top_half->x_int = task->x_int;
                    bot_half->x_int = task->x_int;
                    bot_half->y_int = (s16)((s16)task->work[0] - 6);
                    top_half->y_int = (s16)((s16)task->work[0] - 8);
                    top_half->work[0] = task->work[0];
                    bot_half->work[0] = task->work[0];
                    top_half->oam_data = task->oam_data;
                    bot_half->oam_data = task->oam_data;
                    env_set_task_oam(rt, top_half, TCG_VA_OAM_EGG_HATCH);
                    env_set_task_oam(rt, bot_half, TCG_VA_OAM_EGG_HATCH);
                    top_half->attr1_hi = task->attr1_hi;
                    bot_half->attr1_hi = task->attr1_hi;
                    top_half->attr2_hi = task->attr2_hi;
                    bot_half->attr2_hi = task->attr2_hi;
                    top_half->work[1] = 0x14u;
                    bot_half->work[1] = 0x14u;
                    top_half->work[2] = 6u;
                    bot_half->work[2] = 6u;
                    task_wr_w22(top_half, 0x01C0u);
                    task_wr_w20(top_half, 0x0010u);

                    base_t = (core->save_sector[TCG_SAV_OFF_EGG_STATE] != 0u) ? 0x019Cu : 0x0194u;
                    bot_half->base_tile = (u16)(base_t + 4u);
                    top_half->base_tile = base_t;

                    core->save_sector[TCG_SAV_OFF_CHAO_X] = (u8)(task->x_int & 0xFF);
                    core->save_sector[TCG_SAV_OFF_CHAO_Y] = (u8)(task->work[0] - 1u);
                    tcg_v2_init_new_chao_from_egg(core);
                    tcg_v2_task_destroy(core, task);
                    return;
                }
            }
        }
    }

    sx = (u16)(0x1000 / ((s32)(s8)task->work[1] + 0x10));
    sy = (u16)(0x1000 / ((s32)(s8)task->work[2] + 0x10));
    if (rt != 0) {
        rt->egg_affine_src[0] = sx;
        rt->egg_affine_src[1] = sy;
        rt->egg_affine_src[2] = 0u;
        if (rt->env != 0 && rt->env->on_obj_affine_set != 0) {
            rt->env->on_obj_affine_set(rt->env->user_ctx, task->attr1_hi, sx, sy, 0u);
        }
    }

    task->y_int = (s16)((s16)task->work[0] - (s16)((s8)task->work[2] >> 1));
    tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
}

/*
 * @va 0x02003D74
 * @status AB_PASS
 * EU EggShellPieceTask: animates top shell arc + blinking disappear, frees
 * shared affine slot and clears egg_state on completion.
 */
void tcg_v2_egg_shell_piece_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    (void)rt;
    if ((core->main.state_flags & 0x10u) != 0u) {
        return;
    }
    if ((core->main.state_flags & TCG_MAIN_FLAG_PAUSED) == 0u) {
        u8 is_top = task->flags;
        u8 timer;

        if (is_top != 0u) {
            s16 vy = (s16)task_rd_w22(task);
            s16 grav = (s16)task_rd_w20(task);
            task_add_y32(task, -((s32)vy << 8));
            task_wr_w22(task, (u16)(vy - grav));
        }

        timer = (u8)(task->work[1] - 1u);
        task->work[1] = timer;

        if (task->work0 == 0u) {
            if (timer == 0u) {
                u8 period = task->work[2];
                task->work[1] = period;
                period = (u8)(period - 2u);
                task->work[2] = period;
                if (period == 0u) {
                    task->work0 = 1u;
                    task->work[2] = 1u;
                    task->work[1] = 1u;
                }
                return;
            }
        } else {
            if (timer != 0u) {
                return;
            }
            {
                u8 period = task->work[2];
                task->work[1] = period;
                period = (u8)(period + 2u);
                task->work[2] = period;
                if ((s8)period > 9) {
                    if (is_top != 0u) {
                        tcg_v2_affine_free(core, task->attr1_hi);
                        core->save_sector[TCG_SAV_OFF_EGG_STATE] = 0xFFu;
                    }
                    tcg_v2_task_destroy(core, task);
                    return;
                }
            }
            tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
            return;
        }
    }

    tcg_v2_ysort_add(core, task->self_idx, task->work[0]);
}

/* ---- Chao Movement & Behavior Helpers (each <= 4 KiB) ---- */

/*
 * @va 0x02005248
 * @status AB_PASS
 * EU ChaoMoveAndBounce: integrates 16.16 fixed-point velocity and reflects
 * direction (0..11) at garden X [0x14..0x9C] and Y [0x20..0x98] borders.
 */
void tcg_v2_chao_move_and_bounce(TcgTask *task) {
    s16 vx = (s16)task_rd_w22(task);
    s16 vy = (s16)task_rd_w20(task);
    s16 x;
    s16 y;

    task_add_x32(task, (s32)vx);
    task_add_y32(task, (s32)vy);

    x = task->x_int;
    if ((u16)((u16)x - 0x14u) > 0x88u) {
        s8 dir;
        task->x_int = (x < 0x14) ? (s16)(x + 1) : (s16)(x - 1);
        task_wr_w22(task, (u16)(-vx));
        dir = (s8)(6 - (s32)task->attr0_hi);
        if (dir < 0) {
            dir = (s8)(dir + 12);
        } else if (dir > 11) {
            dir = (s8)(dir - 12);
        }
        task->attr0_hi = (u8)dir;
    }

    y = task->y_int;
    if ((u16)((u16)y - 0x20u) > 0x78u) {
        s8 dir;
        task->y_int = (y < 0x20) ? (s16)(y + 1) : (s16)(y - 1);
        task_wr_w20(task, (u16)(-vy));
        dir = (s8)(12 - (s32)task->attr0_hi);
        if (dir < 0) {
            dir = (s8)(dir + 12);
        } else if (dir > 11) {
            dir = (s8)(dir - 12);
        }
        task->attr0_hi = (u8)dir;
    }
}

static s16 chao_belly_mood_interval(u8 belly) {
    u16 q = 4u;
    while (belly >= 20u) {
        belly = (u8)(belly - 20u);
        q = (u16)(q + 1u);
    }
    return (s16)(q * 60u);
}

/* Tick Chao need timers, mood decay/recovery, pet cooldown, and runaway age timer */
static void chao_tick_needs(TcgCoreState *core, TcgChaoRuntime *rt) {
    u8 *sav = core->save_sector;

    rt->need_timers[0] = (s16)(rt->need_timers[0] - 1);
    if (rt->need_timers[0] == 0) {
        rt->need_timers[0] = 0x00B4;
        if (sav[0x76u] < 200u) {
            sav[0x76u] = (u8)(sav[0x76u] + 1u);
        }
    }

    rt->need_timers[1] = (s16)(rt->need_timers[1] - 1);
    if (rt->need_timers[1] == 0) {
        rt->need_timers[1] = 0x003C;
        if (sav[0x75u] < 200u) {
            sav[0x75u] = (u8)(sav[0x75u] + 1u);
        }
    }

    rt->need_timers[2] = (s16)(rt->need_timers[2] - 1);
    if (rt->need_timers[2] == 0) {
        rt->need_timers[2] = 0x00B4;
        if (sav[TCG_SAV_OFF_CHAO_BELLY] != 0u) {
            sav[TCG_SAV_OFF_CHAO_BELLY] = (u8)(sav[TCG_SAV_OFF_CHAO_BELLY] - 1u);
        }
    }

    if (sav[TCG_SAV_OFF_CHAO_BELLY] > 0xBDu) {
        rt->need_timers[3] = (s16)(rt->need_timers[3] - 1);
        if (rt->need_timers[3] == 0) {
            rt->need_timers[3] = 0x0168;
            if (sav[TCG_SAV_OFF_CHAO_MOOD] < 200u) {
                sav[TCG_SAV_OFF_CHAO_MOOD] = (u8)(sav[TCG_SAV_OFF_CHAO_MOOD] + 1u);
            }
        }
    }

    if (sav[TCG_SAV_OFF_CHAO_BELLY] <= 0x6Du) {
        rt->need_timers[4] = (s16)(rt->need_timers[4] - 1);
        if (rt->need_timers[4] == 0) {
            rt->need_timers[4] = chao_belly_mood_interval(sav[TCG_SAV_OFF_CHAO_BELLY]);
            if (sav[TCG_SAV_OFF_CHAO_MOOD] != 0u) {
                sav[TCG_SAV_OFF_CHAO_MOOD] = (u8)(sav[TCG_SAV_OFF_CHAO_MOOD] - 1u);
            }
        }
        if (core->garden.tree_count > 3u) {
            rt->need_timers[5] = (s16)(rt->need_timers[5] - 1);
            if (rt->need_timers[5] == 0) {
                rt->need_timers[5] = (s16)((12 - (s16)(core->garden.tree_count >> 1)) * 60);
                if (sav[TCG_SAV_OFF_CHAO_MOOD] != 0u) {
                    sav[TCG_SAV_OFF_CHAO_MOOD] = (u8)(sav[TCG_SAV_OFF_CHAO_MOOD] - 1u);
                }
            }
        }
    } else if (core->garden.tree_count > 3u) {
        rt->need_timers[5] = (s16)(rt->need_timers[5] - 1);
        if (rt->need_timers[5] == 0) {
            rt->need_timers[5] = (s16)((12 - (s16)(core->garden.tree_count >> 1)) * 60);
            if (sav[TCG_SAV_OFF_CHAO_MOOD] != 0u) {
                sav[TCG_SAV_OFF_CHAO_MOOD] = (u8)(sav[TCG_SAV_OFF_CHAO_MOOD] - 1u);
            }
        }
    } else {
        rt->need_timers[4] = chao_belly_mood_interval(sav[TCG_SAV_OFF_CHAO_BELLY]);
        rt->need_timers[5] = (s16)((12 - (s16)(core->garden.tree_count >> 1)) * 60);
    }

    if (rt->pet_cooldown != 0u) {
        rt->pet_cooldown = (u16)(rt->pet_cooldown - 1u);
    }

    if (sav[TCG_SAV_OFF_CHAO_MOOD] == 0u) {
        u32 age = tcg_rd_u32_le(sav + TCG_SAV_OFF_CHAO_AGE);
        if (age != 0ul) {
            tcg_wr_u32_le(sav + TCG_SAV_OFF_CHAO_AGE, age - 1ul);
        }
    } else {
        tcg_wr_u32_le(sav + TCG_SAV_OFF_CHAO_AGE, 0x00034BC0ul);
    }
}

/*
 * Internal epilogue of ChaoMainBehaviorTask (covers EU internal long-branch
 * targets @va 0x02004C9E, @va 0x020051BA, @va 0x020051D4, @va 0x02005204,
 * @va 0x0200522A).
 */
static void chao_epilogue(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    u8 y_lo = (u8)(task->y_int & 0xFF);
    u8 i;

    task->attr2_hi = (u8)(y_lo - task->work[2]);
    task->work[0] = y_lo;
    core->save_sector[TCG_SAV_OFF_CHAO_X] = (u8)(task->x_int & 0xFF);
    core->save_sector[TCG_SAV_OFF_CHAO_Y] = y_lo;
    for (i = 0u; i < 8u; ++i) {
        rt->fruit_present[i] = 0u;
    }
    rt->tv_task_idx = TCG_TASK_IDX_NONE;
}

/* States 0..10: default, idle, JoyBus transfer arc, drop-in bounce, hatched pause.
 * Returns 1 if caller must return immediately (skipping chao_epilogue). */
static u8 chao_state_transfer_and_hatch(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    if (task->attr1_hi == 0u || task->attr1_hi > 10u) {
        task->flags = 0u;
        task->base_tile = 0x005Au;
        task->attr1_hi = 2u;
    }

    switch (task->attr1_hi) {
    case 1u:
    case 2u:
        if ((core->main.state_flags & 0x20u) == 0u) {
            task->base_tile = (u16)(task->base_tile - 1u);
            if (task->base_tile == 0u) {
                env_pick_next_action(rt, core, task);
            }
            return 0u;
        }
        if (core->save_sector[TCG_SAV_OFF_CHAO_STATE] != 0xFFu) {
            return 0u;
        }
        task_wr_w22(task, (u16)((((s32)task->x_int - 0x58) << 8) / 0x40));
        if (task->y_int < 0x68) {
            task->y_frac = (u16)task->y_int;
            task_wr_w20(task, (u16)(0x68 - task->y_int));
            task->param_a = 0u;
            task->attr1_hi = 3u;
        } else {
            task_wr_w20(task, (u16)(task->y_int - 0x2E));
            task->param_a = 0x40u;
            task->attr1_hi = 4u;
        }
        env_song_start(rt, 0x20u);
        core->garden.action_active = 1u;
        return 0u;

    case 3u: {
        u8 step = (u8)(task->param_a + 2u);
        task->param_a = step;
        if (step > 0x80u) {
            core->garden.chao_present = (s8)-1;
            env_set_task_fn(rt, task, TCG_VA_CHAO_WAIT_INIT);
            return 1u;
        }
        task_add_x32(task, -((s32)(s16)task_rd_w22(task) << 8));
        if (step <= 0x40u) {
            s16 s = tcg_v2_sin256(step);
            s16 dy = (s16)(((s32)(s16)task_rd_w20(task) * (s32)s) / 0x100);
            task->y_int = (s16)((s16)task->y_frac + dy);
        } else {
            s16 s = tcg_v2_sin256(step);
            s32 d = ((s32)s * 0x3A) / 0x100;
            task->work[2] = (u8)(0x3A - d);
        }
        core->garden.action_active = 1u;
        return 0u;
    }

    case 4u: {
        u8 step = (u8)(task->param_a + 1u);
        task->param_a = step;
        if (step > 0x80u) {
            core->garden.chao_present = (s8)-1;
            env_set_task_fn(rt, task, TCG_VA_CHAO_WAIT_INIT);
            return 1u;
        }
        task_add_x32(task, -((s32)(s16)task_rd_w22(task) << 8));
        {
            s16 s = tcg_v2_sin256(step);
            s16 h = (s16)task_rd_w20(task);
            s32 d = ((s32)h * (s32)s) / 0x100;
            task->work[2] = (u8)((s32)h - d);
        }
        core->garden.action_active = 1u;
        return 0u;
    }

    case 5u:
        env_song_start(rt, 0x21u);
        task->flags = 1u;
        task->x_int = 0x58;
        task->work[0] = 0x68u;
        task->y_int = 0x68;
        task->param_a = 0x46u;
        task->work[2] = 0x3Au;
        task->attr1_hi = (u8)(task->attr1_hi + 1u);
        /* fall through */
    case 6u:
        core->garden.action_active = 1u;
        task->param_a = (u8)(task->param_a - 1u);
        if (task->param_a != 0u) {
            return 0u;
        }
        task->flags = 0u;
        task->attr1_hi = (u8)(task->attr1_hi + 1u);
        /* fall through */
    case 7u: {
        s16 c = tcg_v2_cos256(task->param_a);
        task->work[2] = (u8)((s32)((s32)c * 0x3A) >> 8);
        task->param_a = (u8)(task->param_a + 2u);
        if (task->param_a <= 0x3Fu) {
            return 0u;
        }
        task->flags = 0x40u;
        task->param_a = 1u;
        task->attr1_hi = (u8)(task->attr1_hi + 1u);
    }
    /* fall through */
    case 8u: {
        u16 s = (u16)tcg_v2_sin256(task->param_a);
        task->work[2] = (u8)((u32)s >> 6);
        task->param_a = (u8)(task->param_a + 8u);
        if ((s8)task->param_a >= 0) {
            return 0u;
        }
        task->work[2] = 0u;
        core->garden.chao_present = 0;
        task->attr1_hi = 0u;
        return 0u;
    }

    case 9u:
        task->flags = 0u;
        task->base_tile = 0x005Au;
        task->attr1_hi = (u8)(task->attr1_hi + 1u);
        /* fall through */
    case 10u:
        core->garden.action_active = 1u;
        task->work[1] = 0u;
        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile == 0u) {
            task->attr1_hi = 0u;
        }
        return 0u;

    default:
        return 0u;
    }
}

/* States 0x0B..0x0F: fruit consumption stats/levels/points and eat animations */
static u8 chao_state_eat_fruit(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    u8 *sav = core->save_sector;

    switch (task->attr1_hi) {
    case 0x0Bu:
        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        task->work[1] = 2u;
        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile == 0u) {
            task->base_tile = 0x0054u;
            task->attr1_hi = (u8)(task->attr1_hi + 1u);
        }
        return 0u;

    case 0x0Cu:
        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        task->work[1] = 2u;
        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile == 0u) {
            env_pick_next_action(rt, core, task);
        }
        return 0u;

    case 0x0Du: {
        u8 fruit_id = task->param_b;
        u8 i;
        TcgTask *fx;

        for (i = 0u; i < 2u; ++i) {
            s32 v = (s32)k_eu_fruit_stats[fruit_id][i] * 20 + (s32)sav[TCG_SAV_OFF_CHAO_MOOD + i];
            if (v < 0) {
                v = 0;
            } else if (v > 200) {
                v = 200;
            }
            sav[TCG_SAV_OFF_CHAO_MOOD + i] = (u8)v;
        }

        for (i = 0u; i < 5u; ++i) {
            s32 exp_v = (s32)k_eu_fruit_stats[fruit_id][2u + i] * 10 + (s32)sav[TCG_SAV_OFF_CHAO_EXP + i];
            if (exp_v < 0) {
                exp_v = 0;
            } else if (exp_v > 99) {
                exp_v -= 100;
                if (sav[TCG_SAV_OFF_CHAO_LEVELS + i] < 99u) {
                    u8 *pt_p = sav + TCG_SAV_OFF_CHAO_PTS_BE + ((u16)i << 1);
                    s32 pts = (s32)(((u16)pt_p[0] << 8) | (u16)pt_p[1]);
                    s16 r = tcg_v2_rng_range(&core->rng_state, 5u);
                    s32 add = (s32)r + (s32)sav[TCG_SAV_OFF_CHAO_GRADES + i] * 3 + 11;

                    sav[TCG_SAV_OFF_CHAO_LEVELS + i] = (u8)(sav[TCG_SAV_OFF_CHAO_LEVELS + i] + 1u);
                    if (sav[TCG_SAV_OFF_CHAO_MOOD] > 0xB4u) {
                        pts = pts + 1 + add;
                    } else {
                        pts = pts + add;
                    }
                    if (pts > 0x270F) {
                        pts = 0x270F;
                    }
                    pt_p[0] = (u8)(((u16)pts >> 8) & 0xFFu);
                    pt_p[1] = (u8)((u16)pts & 0xFFu);
                } else {
                    exp_v = 99;
                }
            }
            sav[TCG_SAV_OFF_CHAO_EXP + i] = (u8)exp_v;
        }

        fx = tcg_v2_task_create(core, 0, task, 0u);
        env_set_task_fn(rt, fx, TCG_VA_FRUIT_EAT_FX);
        fx->param_a = task->param_b;
        fx->param_b = task->self_idx;
        task->base_tile = 0x0010u;
        task->attr1_hi = (u8)(task->attr1_hi + 1u);
    }
    /* fall through */
    case 0x0Eu:
        core->garden.action_active = 1u;
        task->work[1] = 0u;
        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile == 0u) {
            task->base_tile = 0x00F0u;
            task->attr1_hi = (u8)(task->attr1_hi + 1u);
        }
        return 0u;

    case 0x0Fu:
        core->garden.action_active = 1u;
        task->work[1] = 0u;
        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile == 0u) {
            env_pick_next_action(rt, core, task);
        }
        return 0u;

    default:
        return 0u;
    }
}

/* States 0x10..0x1D: petting, toy play, wander/bounce, sleep/wake, emotes */
static u8 chao_state_pet_and_actions(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    u8 *sav = core->save_sector;

    switch (task->attr1_hi) {
    case 0x10u:
        task->base_tile = 0x003Fu;
        task->attr1_hi = (u8)(task->attr1_hi + 1u);
        /* fall through */
    case 0x11u:
        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        task->work[1] = 0u;
        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile != 0u) {
            return 0u;
        }
        sav[0x76u] = 0u;
        if (rt->pet_cooldown == 0u) {
            u8 mood = (u8)(sav[TCG_SAV_OFF_CHAO_MOOD] + 0x14u);
            if (mood > 200u) {
                mood = 200u;
            }
            sav[TCG_SAV_OFF_CHAO_MOOD] = mood;
            task->attr1_hi = 0x12u;
        } else {
            env_pick_next_action(rt, core, task);
        }
        rt->pet_cooldown = 0x0708u;
        return 0u;

    case 0x12u:
        task->work0 = 0u;
        task->param_a = 0x14u;
        task->attr1_hi = (u8)(task->attr1_hi + 1u);
        /* fall through */
    case 0x13u:
        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        task->param_a = (u8)(task->param_a - 1u);
        if (task->param_a != 0u) {
            return 0u;
        }
        task->param_a = 0x14u;
        task->work0 = (u8)(task->work0 + 1u);
        if (task->work0 > 5u) {
            env_pick_next_action(rt, core, task);
        }
        return 0u;

    case 0x14u:
        if (sav[0x62u] > 3u) {
            sav[0x62u] = 0u;
        }
        if (sav[0x62u] == 3u) {
            task->base_tile = 0x0090u;
        } else {
            task->base_tile = 0x0050u;
            sav[0x62u] = (u8)(sav[0x62u] + 1u);
        }
        task->work0 = 0u;
        task->param_a = 0x10u;
        task->attr1_hi = (u8)(task->attr1_hi + 1u);
        /* fall through */
    case 0x15u: {
        TcgTask *toy;
        u8 off_x;

        core->garden.action_active = 1u;
        task->work[1] = 0u;
        task->param_a = (u8)(task->param_a - 1u);
        if (task->param_a == 0u) {
            task->param_a = 0x14u;
            task->work0 = (u8)(task->work0 + 1u);
            if (task->work0 == 2u) {
                env_song_start(rt, (task->base_tile <= 0x0050u) ? 0x24u : 0x1Au);
            }
        }

        toy = &core->tasks[task->param_b];
        if (task->work0 == 0u) {
            toy->y_int = (s16)(task->y_int - 1);
            off_x = 0x0Fu;
        } else if (((u8)(task->work0 - 1u) & 1u) == 0u) {
            toy->y_int = (s16)(task->y_int - 3);
            off_x = 0x0Eu;
        } else {
            toy->y_int = (s16)(task->y_int - 3);
            off_x = 0x0Fu;
        }
        task->work[6] = off_x;
        if ((task->flags & 0x80u) != 0u) {
            toy->x_int = (s16)(task->x_int + (s16)off_x);
            toy->attr1_hi = 0x10u;
        } else {
            toy->x_int = (s16)(task->x_int - (s16)off_x);
            toy->attr1_hi = 0u;
        }

        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile == 0u) {
            env_set_task_fn(rt, toy, TCG_VA_TOY_END);
            env_pick_next_action(rt, core, task);
        }
        return 0u;
    }

    case 0x16u:
        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        tcg_v2_chao_move_and_bounce(task);
        if (garden_coll_at(task->x_int, task->y_int) != 0u) {
            s16 vx = (s16)task_rd_w22(task);
            s16 vy = (s16)task_rd_w20(task);
            u8 dir;
            task_add_x32(task, -(s32)vx);
            task_add_y32(task, -(s32)vy);
            task_wr_w22(task, (u16)(-vx));
            task_wr_w20(task, (u16)(-vy));
            dir = (u8)(task->attr0_hi + 6u);
            if (dir > 11u) {
                dir = (u8)(task->attr0_hi - 6u);
            }
            task->attr0_hi = dir;
        }
        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile == 0u) {
            env_pick_next_action(rt, core, task);
        }
        return 0u;

    case 0x17u:
        task->work[1] = 2u;
        if ((core->main.state_flags & 0x20u) != 0u) {
            task->base_tile = 1u;
            task->attr1_hi = 1u;
            return 0u;
        }
        if (task->work0 == 0u) {
            if ((core->main.frame_counter & 3ul) != 0ul) {
                return 0u;
            }
            sav[0x75u] = (u8)(sav[0x75u] - 1u);
            if (sav[0x75u] == 0u) {
                env_pick_next_action(rt, core, task);
            }
            return 0u;
        }
        task->work0 = (u8)(task->work0 - 1u);
        if (task->work0 != 0u) {
            return 0u;
        }
        if (sav[0x75u] < 0x28u) {
            env_pick_next_action(rt, core, task);
            return 0u;
        }
        sav[TCG_SAV_OFF_CHAO_MOOD] = (u8)(
            (s32)sav[TCG_SAV_OFF_CHAO_MOOD] - ((s32)sav[TCG_SAV_OFF_CHAO_MOOD] / 5)
        );
        task->base_tile = 0x005Au;
        task->attr1_hi = 0x18u;
        task->flags = 0x0Cu;
        return 0u;

    case 0x18u:
    case 0x19u:
    case 0x1Au:
    case 0x1Bu:
        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile == 0u) {
            env_pick_next_action(rt, core, task);
        }
        return 0u;

    case 0x1Cu:
        task->work0 = 0u;
        task->param_a = 0x3Cu;
        task->attr1_hi = (u8)(task->attr1_hi + 1u);
        /* fall through */
    case 0x1Du:
        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        if (task->param_a != 0u) {
            task->param_a = (u8)(task->param_a - 1u);
            if (task->param_a == 0u) {
                task->work0 = 1u;
                task->flags = (u8)(task->flags | 0x20u);
            }
        }
        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile == 0u) {
            env_pick_next_action(rt, core, task);
        }
        return 0u;

    default:
        return 0u;
    }
}

/* Push a Chao speech bubble tilemap rect above or below the Chao */
static void chao_push_speech_box(
    TcgCoreState *core,
    const TcgChaoRuntime *rt,
    const TcgTask *task,
    u8 w,
    u8 h
) {
    s32 row = (s32)(task->y_int >> 3);
    u32 dst;

    if (task->y_int <= 0x5F) {
        row = row + 1;
    } else {
        row = row - ((s32)h + 3);
    }
    dst = (u32)((s32)(TCG_VA_SPEECH_BG_CENTER - (u32)(w & 0xFEu)) + (row << 6));
    env_tm_push(rt, core, TCG_VA_SPEECH_TM_SRC, dst, w, h, 0xC000u);
}

/* States 0x1E..0x23: Chao speech bubbles and runaway goodbye sequence */
static u8 chao_state_speech_and_runaway(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    u8 *sav = core->save_sector;
    u8 w = 0u;
    u8 h = 0u;

    switch (task->attr1_hi) {
    case 0x1Eu: {
        u8 msg;
        u8 wraps = 0u;

        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        if (sav[0xCCu] > 0x5Du) {
            s16 k;
            for (k = 12; k >= 0; --k) {
                sav[0xC0u + (u16)k] = 0u;
            }
        }
        sav[0xC3u] = (u8)(sav[0xC3u] | 0x20u);
        msg = (u8)tcg_v2_rng_range(&core->rng_state, 0x5Eu);
        if (msg > 0x1Cu) {
            msg = (u8)(msg + 1u);
        }

        if (((sav[0xC0u + (msg >> 3)] >> (msg & 7u)) & 1u) != 0u) {
            u8 bi = (u8)(msg >> 3);
            u8 bt = (u8)(msg & 7u);
            for (;;) {
                if (((sav[0xC0u + bi] >> bt) & 1u) == 0u) {
                    msg = (u8)((bi << 3) | bt);
                    wraps = 0u;
                    break;
                }
                bt = (u8)(bt + 1u);
                if (bt > 7u) {
                    bt = 0u;
                    bi = (u8)(bi + 1u);
                    if (bi > 11u) {
                        bi = 0u;
                    }
                }
                if (bi == 11u && bt == 7u) {
                    bt = 0u;
                    bi = 0u;
                    wraps = (u8)(wraps + 1u);
                    if (wraps > 2u) {
                        break;
                    }
                }
            }
        }

        if (wraps != 0u) {
            sav[0xCCu] = 0x5Eu;
            env_pick_next_action(rt, core, task);
            return 0u;
        }

        sav[0xC0u + (msg >> 3)] = (u8)(sav[0xC0u + (msg >> 3)] | (u8)(1u << (msg & 7u)));
        sav[0xCCu] = (u8)(sav[0xCCu] + 1u);
        if (rt != 0 && rt->env != 0 && rt->env->on_render_speech_box != 0 &&
            rt->env->on_render_speech_box(rt->env->user_ctx, (u8)(msg + 0x39u), &w, &h) != 0u) {
            chao_push_speech_box(core, rt, task, w, h);
            env_song_start(rt, 0x1Fu);
            task->base_tile = 0x001Eu;
            task->attr1_hi = (u8)(task->attr1_hi + 1u);
        } else {
            env_pick_next_action(rt, core, task);
            return 0u;
        }
    }
    /* fall through */
    case 0x1Fu:
    case 0x28u:
    case 0x2Au:
        core->garden.action_active = 1u;
        task->work[1] = 0u;
        core->garden.cursor_lock = 1u;
        if (task->base_tile != 0u) {
            task->base_tile = (u16)(task->base_tile - 1u);
        }
        if ((core->input.new_pressed & TCG_BTN_A) == 0u || task->base_tile != 0u) {
            return 0u;
        }
        env_tm_push(rt, core, 0ul, TCG_VA_SPEECH_BG_BASE, 0xFFu, 0u, 0u);
        core->garden.cursor_lock = 0u;
        env_pick_next_action(rt, core, task);
        return 0u;

    case 0x20u:
        core->garden.action_active = 1u;
        task->work[1] = 2u;
        if (task->y_int != 0x57) {
            if (task->y_int <= 0x57) {
                task->attr0_hi = 3u;
                task_add_y32(task, 0x3000);
            } else {
                task->attr0_hi = 9u;
                task_add_y32(task, -0x3000);
            }
            return 0u;
        }
        if (task->x_int != 0x58) {
            if (task->x_int <= 0x58) {
                task->attr0_hi = 0u;
                task_add_x32(task, 0x3000);
            } else {
                task->attr0_hi = 6u;
                task_add_x32(task, -0x3000);
            }
            return 0u;
        }
        task->attr0_hi = 3u;
        if (rt != 0 && rt->env != 0 && rt->env->on_render_speech_box != 0) {
            (void)rt->env->on_render_speech_box(rt->env->user_ctx, 0xBCu, &w, &h);
        }
        {
            s32 row = (s32)(task->y_int >> 3) + 1;
            u32 dst = (u32)((s32)(TCG_VA_SPEECH_BG_CENTER - (u32)(w & 0xFEu)) + (row << 6));
            env_tm_push(rt, core, TCG_VA_SPEECH_TM_SRC, dst, w, h, 0xC000u);
        }
        task->base_tile = 0x003Cu;
        env_song_start(rt, TCG_MUS_GOODBYE_CHAO);
        env_song_start(rt, 0x1Fu);
        core->main.state_flags = (u8)(core->main.state_flags | 4u);
        task->attr1_hi = (u8)(task->attr1_hi + 1u);
        return 0u;

    case 0x21u:
        core->garden.action_active = 1u;
        task->work[1] = 0u;
        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile == 0u) {
            task->attr0_hi = 6u;
            task->work0 = 0u;
            task->attr1_hi = 0x22u;
        }
        return 0u;

    case 0x22u:
        core->garden.action_active = 1u;
        task->work[1] = 2u;
        if (task->work0 == 0u) {
            task_add_x32(task, -0x1400);
            if (task->x_int < -12) {
                core->garden.chao_present = (s8)-1;
                sav[TCG_SAV_OFF_CHAO_STATE] = 0xFFu;
                env_set_task_fn(rt, task, TCG_VA_CHAO_WAIT_INIT);
                core->main.state_flags = (u8)(core->main.state_flags & 0xFBu);
                env_song_start(rt, TCG_MUS_GARDEN);
                env_tm_push(rt, core, 0ul, TCG_VA_SPEECH_BG_BASE, 0xFFu, 0u, 0u);
                core->pal_req.chao_idx = 0u;
                core->pal_req.chao_dirty = 1u;
            }
        } else {
            s32 row;
            u32 dst;
            task->attr0_hi = 3u;
            if (rt != 0 && rt->env != 0 && rt->env->on_render_speech_box != 0) {
                (void)rt->env->on_render_speech_box(rt->env->user_ctx, 0xC0u, &w, &h);
            }
            row = (s32)(task->y_int >> 3) + 1;
            dst = (u32)((s32)(TCG_VA_SPEECH_BG_BASE + (0x16u - (u32)(w & 0xFEu))) + (row << 6));
            env_tm_push(rt, core, TCG_VA_SPEECH_TM_SRC, dst, w, h, 0xC000u);
            env_tm_push(rt, core, 0ul, TCG_VA_SPEECH_BG_BASE, 0xFFu, 0u, 0u);
            task->base_tile = 0x001Eu;
            task->attr1_hi = 0x23u;
            env_song_start(rt, TCG_MUS_GARDEN);
        }
        return 0u;

    case 0x23u:
        core->garden.action_active = 1u;
        task->work[1] = 0u;
        if (task->base_tile != 0u) {
            task->base_tile = (u16)(task->base_tile - 1u);
        }
        if ((core->input.new_pressed & TCG_BTN_A) == 0u || task->base_tile != 0u) {
            return 0u;
        }
        env_tm_push(rt, core, 0ul, TCG_VA_SPEECH_BG_BASE, 0xFFu, 0u, 0u);
        core->main.state_flags = (u8)(core->main.state_flags & 0xFBu);
        tcg_wr_u32_le(sav + TCG_SAV_OFF_CHAO_AGE, 0x00034BC0ul);
        task->attr0_hi = 0u;
        env_pick_next_action(rt, core, task);
        return 0u;

    default:
        return 0u;
    }
}

/* States 0x24..0x32: seek fruit, seek/watch TV, TV speech, remaining emotes */
static u8 chao_state_seek_and_tv(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    u8 *sav = core->save_sector;

    switch (task->attr1_hi) {
    case 0x24u: {
        s16 vx;
        s16 vy;

        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        if (rt->fruit_present[task->param_b & 7u] == 0u) {
            task->flags = (u8)((task->flags & 0xBFu) | 0x20u);
            task->attr1_hi = 0x1Au;
            task->base_tile = 0x003Cu;
            return 0u;
        }
        vx = (s16)task_rd_w22(task);
        vy = (s16)task_rd_w20(task);
        task_add_x32(task, (s32)vx);
        task_add_y32(task, (s32)vy);
        if (garden_coll_at(task->x_int, task->y_int) != 0u) {
            task_add_x32(task, -(s32)vx);
            task_add_y32(task, -(s32)vy);
            env_pick_next_action(rt, core, task);
            return 0u;
        }
        if (task->work0 != 0u) {
            task->work0 = (u8)(task->work0 - 1u);
            if (task->work0 == 0u) {
                task->flags = (u8)(task->flags & 0xBFu);
            }
        }
        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile == 0u) {
            TcgTask *ft = &core->tasks[rt->target_fruit_idx];
            task->attr1_hi = 0x0Du;
            task->flags = ((s8)(task->param_a - 0x40u) < 0) ? 0x90u : 0x10u;
            task->param_b = ft->param_a;
            sav[TCG_SAV_OFF_FRUITS + ft->work0] = 0xFFu;
            core->garden.fruit_count = (u8)(core->garden.fruit_count - 1u);
            env_set_task_fn(rt, ft, TCG_VA_TASK_DESTROY);
        }
        return 0u;
    }

    case 0x25u: {
        s16 vx;
        s16 vy;

        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        if (rt->tv_task_idx >= TCG_TASK_POOL_SIZE) {
            task->flags = (u8)((task->flags & 0xBFu) | 0x20u);
            task->attr1_hi = 0x1Au;
            task->base_tile = 0x003Cu;
            return 0u;
        }
        vx = (s16)task_rd_w22(task);
        vy = (s16)task_rd_w20(task);
        task_add_x32(task, (s32)vx);
        task_add_y32(task, (s32)vy);
        if (garden_coll_at(task->x_int, task->y_int) != 0u) {
            task_add_x32(task, -(s32)vx);
            task_add_y32(task, -(s32)vy);
            env_pick_next_action(rt, core, task);
            return 0u;
        }
        if (task->work0 != 0u) {
            task->work0 = (u8)(task->work0 - 1u);
            if (task->work0 == 0u) {
                task->flags = (u8)(task->flags & 0xBFu);
            }
        }
        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile == 0u) {
            s16 r = tcg_v2_rng_range(&core->rng_state, 3u);
            task->attr1_hi = 0x26u;
            task->base_tile = (u16)(((s32)r + 3) * 60);
            task->flags = (task->x_int < core->tasks[rt->tv_task_idx].x_int) ? 0x80u : 0u;
        }
        return 0u;
    }

    case 0x26u: {
        s32 r;
        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        if (rt->tv_task_idx >= TCG_TASK_POOL_SIZE) {
            task->attr1_hi = 0x2Fu;
            task->param_a = 0x0Fu;
            task->work0 = 0u;
            return 0u;
        }
        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile != 0u) {
            return 0u;
        }
        r = (s32)(s16)tcg_v2_rng_next(&core->rng_state);
        r -= 3276;
        if (r < 0) {
            task->work0 = 0u;
            task->attr1_hi = 0x17u;
            if (sav[0x75u] < 0x5Au) {
                sav[0x75u] = 0x5Au;
            }
            return 0u;
        }
        r -= 3276;
        if (r < 0) {
            task->work0 = 0x79u;
        } else {
            r -= 3276;
            if (r < 0) {
                task->work0 = 0x7Bu;
            } else {
                r -= 3276;
                if (r < 0) {
                    task->work0 = 0x7Du;
                } else {
                    r -= 3276;
                    if (r < 0) {
                        task->work0 = 0x7Fu;
                    } else {
                        env_pick_next_action(rt, core, task);
                        return 0u;
                    }
                }
            }
        }
        task->attr1_hi = 0x27u;
        return 0u;
    }

    case 0x27u:
    case 0x29u: {
        u8 w = 0u;
        u8 h = 0u;
        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        if (rt != 0 && rt->env != 0 && rt->env->on_render_speech_box != 0) {
            (void)rt->env->on_render_speech_box(
                rt->env->user_ctx,
                (u8)(task->work0 + 0x39u),
                &w,
                &h
            );
        }
        chao_push_speech_box(core, rt, task, w, h);
        env_song_start(rt, 0x1Fu);
        task->base_tile = 0x001Eu;
        task->attr1_hi = (task->attr1_hi == 0x27u) ? 0x28u : 0x2Au;
        return 0u;
    }

    case 0x2Bu:
    case 0x2Cu:
    case 0x32u:
        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        task->base_tile = (u16)(task->base_tile - 1u);
        if (task->base_tile == 0u) {
            env_pick_next_action(rt, core, task);
        }
        return 0u;

    case 0x2Du:
        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        task->param_a = (u8)(task->param_a - 1u);
        if (task->param_a == 0u) {
            task->param_a = 0x14u;
            task->work0 = (u8)(task->work0 + 1u);
            if (task->work0 > 5u) {
                env_pick_next_action(rt, core, task);
            }
        }
        return 0u;

    case 0x2Eu:
    case 0x2Fu:
        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        task->param_a = (u8)(task->param_a - 1u);
        if (task->param_a == 0u) {
            task->param_a = 0x0Fu;
            task->work0 = (u8)(task->work0 + 1u);
            if (task->work0 > 7u) {
                env_pick_next_action(rt, core, task);
            }
        }
        return 0u;

    case 0x30u:
    case 0x31u:
        if ((core->main.state_flags & 0x20u) != 0u) {
            task->attr1_hi = 0u;
            return 0u;
        }
        task->param_a = (u8)(task->param_a - 1u);
        if (task->param_a == 0u) {
            task->param_a = 0x1Eu;
            task->work0 = (u8)(task->work0 + 1u);
            if (task->work0 > 3u) {
                env_pick_next_action(rt, core, task);
            }
        }
        return 0u;

    default:
        return 0u;
    }
}

typedef u8 (*TcgChaoPhaseFn)(TcgCoreState *core, TcgChaoRuntime *rt, TcgTask *task);

static const TcgChaoPhaseFn k_chao_phase_fns[5] = {
    chao_state_transfer_and_hatch,
    chao_state_eat_fruit,
    chao_state_pet_and_actions,
    chao_state_speech_and_runaway,
    chao_state_seek_and_tv
};

/*
 * @va 0x02003FE8
 * @status AB_PASS
 * EU ChaoMainBehaviorTask: ticks Chao needs, mood/runaway timers, and runs
 * the 51-state Chao behavior machine via 5 compact phase handlers (each <= 4 KiB).
 */
void tcg_v2_chao_main_behavior_task(
    TcgCoreState *core,
    TcgChaoRuntime *rt,
    TcgTask *task
) {
    u8 sf = core->main.state_flags;
    u8 state;
    u8 phase;

    if ((sf & 0x92u) != 0u) {
        return;
    }
    if ((sf & 0x20u) == 0u) {
        chao_tick_needs(core, rt);
    }

    task->work[1] = 3u;
    state = task->attr1_hi;

    if (state <= 10u || state > 0x32u) {
        phase = 0u;
    } else if (state <= 0x0Fu) {
        phase = 1u;
    } else if (state <= 0x1Du) {
        phase = 2u;
    } else if (state <= 0x23u || state == 0x28u || state == 0x2Au) {
        phase = 3u;
    } else {
        phase = 4u;
    }

    if (k_chao_phase_fns[phase](core, rt, task) != 0u) {
        return;
    }

    chao_epilogue(core, rt, task);
}
