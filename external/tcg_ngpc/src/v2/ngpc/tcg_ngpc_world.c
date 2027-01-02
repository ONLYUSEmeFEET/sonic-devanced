/*
 * tcg_ngpc_world.c - Full lifted EU Tiny Chao Garden gameplay wiring for
 * standalone 512 KiB NGPC ROM (w2 + w3a + w3b + w4 + w5 + w6a + w6b + w7).
 *
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 * Zero C string literals; all function-pointer stores routed via small setters
 * to prevent NgpCraft 0.1.0-alpha lda-store register self-clobbering.
 */
#include "tcg_ngpc_world.h"
#include "../tcg_main.h"
#include "../tcg_task.h"
#include "../tcg_gfx_core.h"
#include "../tcg_chao.h"
#include "../tcg_chao_life.h"
#include "../tcg_toys.h"
#include "../tcg_weeds.h"
#include "../tcg_menu.h"
#include "../tcg_goodbye.h"
#include "../tcg_shop.h"
#undef TCG_VA_TASK_DESTROY
#include "../tcg_rename.h"
#include "../tcg_mg_shared.h"
#include "../../../include/tcg_minigame_api.h"
#include "../../../build/gen_assets_v2/gfx/tcg_gfx_data.h"
#include "../../../build/gen_assets_v2/text/tcg_text_data.h"

/* Pointer to active world singleton for task/hook dispatch (4 bytes BSS) */
static TcgNgpcWorld *s_active_world;
/* Static out-param for pause menu transitions (avoids NgpCraft &local spill hazard) */
static u32 s_pause_next_va;
/* Compact VA mirror for shop child task dispatch (288 B BSS) */
static u32 s_shop_fn_vas[TCG_TASK_POOL_SIZE];
/* Compact mock IO buffer for minigame DISPCNT/BGxOFS/BLDCNT/BLDY (96 B BSS) */
static u16 s_mg_io[0x30];

/* Safe NgpCraft function-pointer setters (prevent lda XIZ self-clobber) */
static void world_set_main_cb(TcgMainState *m, TcgMainCallbackFn fn) {
    m->main_cb = fn;
}

static void world_set_task_fn(TcgTask *t, TcgTaskFn fn) {
    t->fn = fn;
}

static void world_set_task_oam(TcgTask *t, const u8 *oam_ptr) {
    t->oam_data = oam_ptr;
}

/* Forward declarations of screen & task bridges */
static void world_main_rename_init(TcgCoreState *core);
static void world_main_rename_tick(TcgCoreState *core);
static void world_main_garden_resume_from_rename(TcgCoreState *core);
static void world_main_garden_resume_from_minigame(TcgCoreState *core);
static void world_main_slot0_tick(TcgCoreState *core);
static void world_main_slot1_tick(TcgCoreState *core);

static void world_task_hand_init(TcgCoreState *core, TcgTask *task);
static void world_task_hand_cursor(TcgCoreState *core, TcgTask *task);
static void world_task_hand_tree_shake(TcgCoreState *core, TcgTask *task);
static void world_task_hand_petting(TcgCoreState *core, TcgTask *task);
static void world_task_egg_init(TcgCoreState *core, TcgTask *task);
static void world_task_egg_idle(TcgCoreState *core, TcgTask *task);
static void world_task_egg_hatch_anim(TcgCoreState *core, TcgTask *task);
static void world_task_egg_shell_piece(TcgCoreState *core, TcgTask *task);
static void world_task_chao_wait_init(TcgCoreState *core, TcgTask *task);
static void world_task_chao_main(TcgCoreState *core, TcgTask *task);
static void world_task_pause_idle(TcgCoreState *core, TcgTask *task);
static void world_task_pause_active(TcgCoreState *core, TcgTask *task);
static void world_task_pause_save_wait(TcgCoreState *core, TcgTask *task);
static void world_task_sidebar(TcgCoreState *core, TcgTask *task);
static void world_task_shop_price_init(TcgCoreState *core, TcgTask *task);
static void world_task_shop_panel(TcgCoreState *core, TcgTask *task);
static void world_task_shop_fruit_init(TcgCoreState *core, TcgTask *task);
static void world_task_shop_fruit_tick(TcgCoreState *core, TcgTask *task);
static void world_task_shop_egg_init(TcgCoreState *core, TcgTask *task);
static void world_task_shop_egg_tick(TcgCoreState *core, TcgTask *task);
static void world_task_shop_toy_init(TcgCoreState *core, TcgTask *task);
static void world_task_shop_toy_tick(TcgCoreState *core, TcgTask *task);
static void world_task_shop_price_label(TcgCoreState *core, TcgTask *task);
static void world_task_fruit_hold_init(TcgCoreState *core, TcgTask *task);
static void world_task_fruit_hold_tick(TcgCoreState *core, TcgTask *task);
static void world_task_egg_hold_init(TcgCoreState *core, TcgTask *task);
static void world_task_egg_hold_tick(TcgCoreState *core, TcgTask *task);
static void world_task_toy_hold_init(TcgCoreState *core, TcgTask *task);
static void world_task_toy_hold_tick(TcgCoreState *core, TcgTask *task);
static void world_task_fruit_ground_init(TcgCoreState *core, TcgTask *task);
static void world_task_fruit_ground_tick(TcgCoreState *core, TcgTask *task);
static void world_task_toy_ground_init(TcgCoreState *core, TcgTask *task);
static void world_task_toy_ground_tick(TcgCoreState *core, TcgTask *task);
static void world_task_item_arc_upper(TcgCoreState *core, TcgTask *task);
static void world_task_item_arc_lower(TcgCoreState *core, TcgTask *task);
static void world_task_eat_fruit_init(TcgCoreState *core, TcgTask *task);
static void world_task_eat_fruit_tick(TcgCoreState *core, TcgTask *task);
static void world_task_joybus_overlay(TcgCoreState *core, TcgTask *task);
static void world_task_rename_cursor_init(TcgCoreState *core, TcgTask *task);
static void world_task_rename_screen(TcgCoreState *core, TcgTask *task);
static void world_task_rename_preview_head(TcgCoreState *core, TcgTask *task);
static void world_task_rename_preview_body_init(TcgCoreState *core, TcgTask *task);
static void world_task_rename_preview_body(TcgCoreState *core, TcgTask *task);

/* ---- Shared cached ShopWorldCtx & SidebarGfxCtx (avoids per-frame struct rebuilds) ---- */
static TcgShopWorldCtx s_shop_ctx;
static TcgSidebarGfxCtx s_sb_gfx;
static TcgTask *s_shop_panel_ptr;
static TcgTask *s_hand_task_ptr;

static void world_on_egg_place(void *cb_ctx, TcgCoreState *core, TcgTask *task) {
    (void)cb_ctx;
    world_set_task_fn(task, world_task_egg_init);
    world_task_egg_init(core, task);
}

static void refresh_shop_ctx(TcgCoreState *core) {
    TcgNgpcWorld *w = s_active_world;
    s_shop_ctx.hand_task = 0;
    s_shop_ctx.chao_task = 0;
    s_shop_ctx.tv_task_idx_out = &g_tcg_chao_rt.tv_task_idx;
    s_shop_ctx.fruit_task_slots = g_tcg_chao_rt.fruit_present;
    s_shop_ctx.affine_scratch3 = (w != 0) ? w->affine_scratch3 : 0;
    s_shop_ctx.oam_shadow = 0;
    s_shop_ctx.task_fn_vas = s_shop_fn_vas;
    s_shop_ctx.task_oam_vas = 0;
    s_shop_ctx.on_egg_place = world_on_egg_place;
    s_shop_ctx.cb_ctx = w;

    if (w != 0 && w->hand_task_idx < (u8)TCG_TASK_POOL_SIZE) {
        s_shop_ctx.hand_task = &core->tasks[w->hand_task_idx];
    }
    if (g_tcg_chao_rt.chao_task_idx < (u8)TCG_TASK_POOL_SIZE) {
        s_shop_ctx.chao_task = &core->tasks[g_tcg_chao_rt.chao_task_idx];
    }
}

/* ---- EU VA -> C TaskFn / OAM pointer dispatch (for w3a/w4) ---- */

static TcgTaskFn resolve_task_fn_va(u32 fn_va) {
    switch (fn_va) {
        case TCG_VA_HAND_CURSOR:       return world_task_hand_cursor;
        case TCG_VA_HAND_TREE_SHAKE:   return world_task_hand_tree_shake;
        case TCG_VA_HAND_PETTING:      return world_task_hand_petting;
        case TCG_VA_EGG_INIT:          return world_task_egg_init;
        case TCG_VA_EGG_IDLE:          return world_task_egg_idle;
        case TCG_VA_EGG_HATCH_ANIM:    return world_task_egg_hatch_anim;
        case TCG_VA_EGG_SHELL_PIECE:   return world_task_egg_shell_piece;
        case TCG_VA_CHAO_WAIT_INIT:    return world_task_chao_wait_init;
        case TCG_VA_CHAO_MAIN:         return world_task_chao_main;
        case TCG_VA_FRUIT_HELD:        return world_task_fruit_hold_init;
        case TCG_VA_EGG_HELD:          return world_task_egg_hold_init;
        case TCG_VA_TOY_HELD:          return world_task_toy_hold_init;
        case TCG_VA_TOY_END:           return world_task_toy_ground_init;
        case TCG_VA_FRUIT_EAT_FX:      return world_task_eat_fruit_init;
        case TCG_VA_SHOP_FRUIT_INIT:   return world_task_shop_fruit_init;
        case TCG_VA_SHOP_FRUIT_TICK:   return world_task_shop_fruit_tick;
        case TCG_VA_SHOP_EGG_INIT:     return world_task_shop_egg_init;
        case TCG_VA_SHOP_EGG_TICK:     return world_task_shop_egg_tick;
        case TCG_VA_SHOP_TOY_INIT:     return world_task_shop_toy_init;
        case TCG_VA_SHOP_TOY_TICK:     return world_task_shop_toy_tick;
        case TCG_VA_SHOP_PRICE_TICK:   return world_task_shop_price_label;
        case TCG_VA_FRUIT_HOLD_TICK:   return world_task_fruit_hold_tick;
        case TCG_VA_EGG_HOLD_TICK:     return world_task_egg_hold_tick;
        case TCG_VA_TOY_HOLD_TICK:     return world_task_toy_hold_tick;
        case TCG_VA_FRUIT_GROUND_INIT: return world_task_fruit_ground_init;
        case TCG_VA_FRUIT_GROUND_TICK: return world_task_fruit_ground_tick;
        case TCG_VA_TOY_GROUND_TICK:   return world_task_toy_ground_tick;
        case TCG_VA_ITEM_ARC_UPPER:    return world_task_item_arc_upper;
        case TCG_VA_ITEM_ARC_LOWER:    return world_task_item_arc_lower;
        case TCG_VA_EAT_FRUIT_TICK:    return world_task_eat_fruit_tick;
        case TCG_VA_TOY_STATIC_DRAW:   return tcg_v2_garden_toy_static_draw_task;
        case TCG_VA_RENAME_CURSOR_INIT: return world_task_rename_cursor_init;
        case TCG_VA_RENAME_SCREEN_TASK: return world_task_rename_screen;
        case TCG_VA_RENAME_FADEIN_TASK: return tcg_v2_rename_fade_in_task;
        case TCG_VA_RENAME_HEAD_TASK:   return world_task_rename_preview_head;
        case TCG_VA_RENAME_BODY_INIT:   return world_task_rename_preview_body_init;
        case TCG_VA_RENAME_BODY_TASK:   return world_task_rename_preview_body;
        case TCG_VA_TASK_DESTROY:      return tcg_v2_task_destroy;
        default:                       return tcg_v2_task_null_fn;
    }
}

/* ---- TcgChaoEnv callbacks (binds w3a Chao/Egg/Hand to w3b/w4/w6b) ---- */

static void chao_env_set_fn(void *ctx, TcgTask *task, u32 fn_va) {
    (void)ctx;
    if (task != 0) {
        world_set_task_fn(task, resolve_task_fn_va(fn_va));
    }
}

static void chao_env_set_oam(void *ctx, TcgTask *task, u32 oam_va) {
    (void)ctx;
    if (task == 0) {
        return;
    }
    if (oam_va == 0ul) {
        world_set_task_oam(task, 0);
    } else {
        world_set_task_oam(task, tcg_garden_oam_templates_a);
    }
}

static void chao_env_egg_destroy(void *ctx, TcgCoreState *core, TcgTask *task) {
    (void)ctx;
    if (core != 0 && task != 0) {
        tcg_v2_task_destroy(core, task);
    }
}

static void chao_env_pick_next_action(void *ctx, TcgCoreState *core, TcgTask *task) {
    (void)ctx;
    tcg_v2_chao_decide_action(
        core, task, g_tcg_chao_rt.fruit_present, &g_tcg_chao_rt.target_fruit_idx
    );
}

static u8 s_pending_speech_idx = 0xFFu;
static u32 s_speech_show_frame = 0xFFFFFFFFul;

static u8 chao_env_render_speech(void *ctx, u8 msg_id, u8 *out_w, u8 *out_h) {
    u8 idx;
    (void)ctx;
    for (idx = 0u; idx < (u8)TCG_GARDEN_MSG_COUNT; ++idx) {
        if (tcg_garden_msg_en_ids[idx] == msg_id) {
            s_pending_speech_idx = idx;
            if (out_w != 0) *out_w = tcg_garden_msg_en_widths[idx];
            if (out_h != 0) *out_h = tcg_garden_msg_en_heights[idx];
            return 1u;
        }
    }
    s_pending_speech_idx = 0xFFu;
    if (out_w != 0) *out_w = 10u;
    if (out_h != 0) *out_h = 3u;
    return 0u;
}

static void chao_env_tm_push(
    void *ctx,
    TcgCoreState *core,
    u32 src_va,
    u32 dst_va,
    u8 w,
    u8 h,
    u16 tile_val
) {
    TcgNgpcWorld *world = s_active_world;
    (void)ctx;
    (void)dst_va;
    (void)tile_val;
    if (world == 0 || world->k2ge == 0) {
        return;
    }
    if (src_va == TCG_VA_SPEECH_TM_SRC && s_pending_speech_idx != 0xFFu) {
        s_speech_show_frame = (core != 0) ? core->main.frame_counter : 0xFFFFFFFFul;
        tcg_ngpc_k2ge_speech_show(world->k2ge, s_pending_speech_idx, w, h);
    } else if (src_va == 0ul && w == 0xFFu) {
        if (core == 0 || s_speech_show_frame != core->main.frame_counter) {
            tcg_ngpc_k2ge_speech_clear(world->k2ge);
        }
    }
}

static void chao_env_affine_set(void *ctx, u8 slot, u16 sx, u16 sy, u16 angle) {
    (void)ctx;
    (void)slot;
    (void)sx;
    (void)sy;
    (void)angle;
}

static void chao_env_bgm_fade(void *ctx, u16 speed) {
    (void)ctx;
    m4aMPlayFadeOut(&gMPlayInfo_BGM, speed);
}

static void chao_env_song_start(void *ctx, u16 song_id) {
    (void)ctx;
    m4aSongNumStart(song_id);
}

static void chao_env_song_stop(void *ctx, u16 song_id) {
    (void)ctx;
    m4aSongNumStop(song_id);
}

static const TcgChaoEnv k_ngpc_chao_env = {
    0,
    chao_env_set_fn,
    chao_env_set_oam,
    chao_env_egg_destroy,
    chao_env_pick_next_action,
    chao_env_render_speech,
    chao_env_tm_push,
    chao_env_affine_set,
    chao_env_bgm_fade,
    chao_env_song_start,
    chao_env_song_stop
};

/* ---- Garden Task Bridge Implementations ---- */

static void world_task_hand_init(TcgCoreState *core, TcgTask *task) {
    /* Retail EU 0x02003364: x_int=0x5F, y_int=0x3A, base_tile=0x00AC, w22=0x0180, w20=0x010F */
    (void)core;
    task->x_int = 0x5F;
    task->y_int = 0x3A;
    task->base_tile = 0x00ACu;
    tcg_wr_u16_le(&task->work[3], 0x010Fu);
    tcg_wr_u16_le(&task->work[5], 0x0180u);
    world_set_task_oam(task, tcg_garden_oam_templates_a);
    world_set_task_fn(task, world_task_hand_cursor);
}

static void world_task_hand_cursor(TcgCoreState *core, TcgTask *task) {
#ifdef TCG_NGPC_MENU_EXT
    TcgNgpcWorld *w = s_active_world;
    if (w != 0 && w->stats_open != 0u) {
        if ((core->input.new_pressed & (TCG_BTN_B | TCG_BTN_A | TCG_BTN_START)) != 0u) {
            w->stats_open = 0u;
            m4aSongNumStart(TCG_SE_12);
            core->input.new_pressed = 0u;
        }
        return;
    }
    if (w != 0 && w->opt_open == 0u &&
        core->garden.cursor_lock == 0u &&
        task->flags == 0u &&
        (core->main.state_flags & 0xF3u) == 0u &&
        (core->input.new_pressed & TCG_BTN_B) != 0u) {
        if (core->garden.shop_boundary_x > 11) {
            if (w->in_ctx != 0) {
                w->in_ctx->injected_mask = (u16)(w->in_ctx->injected_mask | TCG_BTN_L);
            }
            m4aSongNumStart(TCG_SE_13);
            return;
        }
        w->stats_open = 1u;
        m4aSongNumStart(TCG_SE_11);
        return;
    }
#endif
    tcg_v2_garden_hand_cursor_task(core, &g_tcg_chao_rt, task);
#ifdef TCG_NGPC_MENU_EXT
    /* Keep NGPC hand cursor inside playable 22-tile Garden (no off-screen right sidebar) */
    if (task->x_int > 0xAD) {
        task->x_int = 0xAD;
    }
#endif
}

static void world_task_hand_tree_shake(TcgCoreState *core, TcgTask *task) {
    tcg_v2_hand_tree_shake_task(core, &g_tcg_chao_rt, task);
}

static void world_task_hand_petting(TcgCoreState *core, TcgTask *task) {
    tcg_v2_hand_petting_task(core, &g_tcg_chao_rt, task);
}

static void world_task_egg_init(TcgCoreState *core, TcgTask *task) {
    tcg_v2_egg_init_task(core, &g_tcg_chao_rt, task);
}

static void world_task_egg_idle(TcgCoreState *core, TcgTask *task) {
    tcg_v2_egg_idle_task(core, &g_tcg_chao_rt, task);
}

static void world_task_egg_hatch_anim(TcgCoreState *core, TcgTask *task) {
    tcg_v2_egg_hatch_anim_task(core, &g_tcg_chao_rt, task);
}

static void world_task_egg_shell_piece(TcgCoreState *core, TcgTask *task) {
    tcg_v2_egg_shell_piece_task(core, &g_tcg_chao_rt, task);
}

static void world_task_chao_wait_init(TcgCoreState *core, TcgTask *task) {
    if (core->save_sector[TCG_SAV_OFF_CHAO_STATE] == 0xFFu) {
        core->garden.chao_alive_flag = 0u;
        return;
    }
    {
        TcgTask *shadow;
        TcgTask *emoti;
        TcgTask *eyes;
        TcgTask *body;
        u8 body_idx;
        u8 cx = core->save_sector[TCG_SAV_OFF_CHAO_X];
        u8 cy = core->save_sector[TCG_SAV_OFF_CHAO_Y];

        if (cx == 0u && cy == 0u) {
            cx = core->save_sector[TCG_SAV_OFF_EGG_X];
            cy = core->save_sector[TCG_SAV_OFF_EGG_Y];
            if (cx == 0u && cy == 0u) {
                cx = 0x58u;
                cy = 0x68u;
            }
            core->save_sector[TCG_SAV_OFF_CHAO_X] = cx;
            core->save_sector[TCG_SAV_OFF_CHAO_Y] = cy;
        }

        core->garden.chao_alive_flag = 1u;

        /* Spawn in retail EU 0x02003E52..0x02003EA8 order (insert-after task) so
         * execution runs task -> body -> eye_blink -> emotiball -> shadow. */
        shadow = tcg_v2_task_create(core, tcg_v2_chao_shadow_task, task, 0u);
        emoti  = tcg_v2_task_create(core, tcg_v2_chao_emotiball_task, task, 0u);
        eyes   = tcg_v2_task_create(core, tcg_v2_chao_eye_blink_task, task, 0u);
        body   = tcg_v2_task_create(core, tcg_v2_chao_body_sprite_task, task, 0u);
        body_idx = (body != 0) ? body->self_idx : task->self_idx;

        if (body != 0) {
            body->param_b = task->self_idx;
            body->affine_slot = 0u; /* Kind 0 = pettable Chao hitbox for hand_handle_a_press */
        }
        if (emoti != 0) {
            emoti->param_b = body_idx;
            emoti->base_tile = 0x016Eu;
            world_set_task_oam(emoti, tcg_garden_oam_templates_a);
        }
        if (eyes != 0) {
            eyes->param_b = body_idx;
            eyes->base_tile = 0x0177u;
            world_set_task_oam(eyes, tcg_garden_oam_templates_a);
        }
        if (shadow != 0) {
            shadow->param_b = body_idx;
            shadow->base_tile = 0x016Cu;
            world_set_task_oam(shadow, tcg_garden_oam_templates_a);
        }

        task->x_int = (s16)cx;
        task->y_int = (s16)cy;
        task->work[0] = cy;
        task->attr2_hi = cy;
        task->attr0_hi = (u8)tcg_v2_rng_range(&core->rng_state, 12u);
        task->attr1_hi = core->garden.chao_hatch_timer;
        task->work[2] = 0u;
        g_tcg_chao_rt.need_timers[0] = 0x00B4;
        g_tcg_chao_rt.need_timers[1] = 0x003C;
        g_tcg_chao_rt.need_timers[2] = 0x00B4;
        g_tcg_chao_rt.need_timers[3] = 0x0168;
        g_tcg_chao_rt.need_timers[4] = (s16)(((s32)core->save_sector[TCG_SAV_OFF_CHAO_BELLY] / 20 + 4) * 60);
        g_tcg_chao_rt.need_timers[5] = (s16)((12 - (s32)(core->garden.tree_count >> 1)) * 60);
        g_tcg_chao_rt.chao_task_idx = task->self_idx;
        core->garden.chao_present = (s8)core->save_sector[TCG_SAV_OFF_CHAO_STATE];
        {
            u8 ccol = core->save_sector[TCG_SAV_OFF_CHAO_EGG_CLR];
            u8 cbase = core->save_sector[TCG_SAV_OFF_CHAO_COLOR];
            u8 cjewel = core->save_sector[TCG_SAV_OFF_CHAO_COLOR + 2u];
            u8 ctype = core->save_sector[TCG_SAV_OFF_CHAO_STATE + 0x80u];
            if (ctype != 0u && cbase == 0u && cjewel == 0u) {
                ccol = 0u;
            }
            core->pal_req.chao_idx = tcg_ngpc_resolve_chao_pal_ex(ccol, cjewel, ctype);
        }
        core->pal_req.chao_dirty = 1u;

        world_set_task_fn(task, world_task_chao_main);
        world_task_chao_main(core, task);
    }
}

static void world_task_chao_main(TcgCoreState *core, TcgTask *task) {
    tcg_v2_chao_main_behavior_task(core, &g_tcg_chao_rt, task);
}

static void world_task_sidebar(TcgCoreState *core, TcgTask *task) {
    TcgNgpcWorld *w = s_active_world;

    if (w == 0) {
        return;
    }
    if (s_hand_task_ptr != 0) {
        s_sb_gfx.hand_x = s_hand_task_ptr->x_int;
        s_sb_gfx.hand_y = s_hand_task_ptr->y_int;
    } else if (w->hand_task_idx < (u8)TCG_TASK_POOL_SIZE) {
        s_hand_task_ptr = &core->tasks[w->hand_task_idx];
        s_sb_gfx.hand_x = s_hand_task_ptr->x_int;
        s_sb_gfx.hand_y = s_hand_task_ptr->y_int;
    } else {
        s_sb_gfx.hand_x = 88;
        s_sb_gfx.hand_y = 80;
    }

    tcg_v2_garden_sidebar_task(core, task, &w->sidebar, &s_sb_gfx);
}

#ifdef TCG_NGPC_MENU_EXT
static void world_opt_toggle_shop(TcgCoreState *core, void *ctx) {
    TcgNgpcWorld *w = (TcgNgpcWorld *)ctx;
    (void)core;
    if (w != 0 && w->in_ctx != 0) {
        w->in_ctx->injected_mask = (u16)(w->in_ctx->injected_mask | TCG_BTN_L);
    }
}

static void world_opt_open_rename(TcgCoreState *core, void *ctx) {
    (void)ctx;
    if (core != 0) {
        core->main.next_cb_va = TCG_VA_RENAME_SCREEN_INIT;
    }
}
#endif

static void world_task_pause_idle(TcgCoreState *core, TcgTask *task) {
    TcgNgpcWorld *w = s_active_world;

#ifdef TCG_NGPC_MENU_EXT
    /* Do not open OPTION while Chao speech bubble or Stats overlay owns focus */
    if (core->garden.cursor_lock != 0u || (w != 0 && w->stats_open != 0u)) {
        return;
    }
    /* When Shop is open, OPTION closes the Shop instead of overlapping the Pause menu */
    if (core->garden.shop_boundary_x > 11) {
        if ((core->input.new_pressed & TCG_BTN_START) != 0u) {
            if (w != 0 && w->in_ctx != 0) {
                w->in_ctx->injected_mask = (u16)(w->in_ctx->injected_mask | TCG_BTN_L);
            }
            m4aSongNumStart(TCG_SE_13);
        }
        return;
    }
#endif
    s_pause_next_va = 0ul;
    tcg_v2_garden_pause_menu_task(core, task, &s_pause_next_va);
    if (s_pause_next_va == TCG_VA_PAUSE_ACTIVE) {
        world_set_task_fn(task, world_task_pause_active);
        if (w != 0) {
            w->opt_open = 1u;
            w->opt_cursor = 0u;
        }
    }
}

static void world_task_pause_active(TcgCoreState *core, TcgTask *task) {
    TcgNgpcWorld *w = s_active_world;
#ifdef TCG_NGPC_MENU_EXT
    TcgNgpcMenuExtCallbacks cbs;
    u8 act;

    cbs.on_toggle_shop = world_opt_toggle_shop;
    cbs.on_open_rename = world_opt_open_rename;
    cbs.ctx = w;

    act = tcg_ngpc_menu_ext_step(core, task, 0, &cbs);
    if (w != 0) {
        w->opt_cursor = (u8)(task->y_int & 3);
    }
    if (act == TCG_NGPC_MENU_ACT_SAVE_EXIT) {
        /* Keep OPTION menu visible during 45-frame save-wait blink */
        world_set_task_fn(task, world_task_pause_save_wait);
    } else if (act == TCG_NGPC_MENU_ACT_CONTINUE ||
               act == TCG_NGPC_MENU_ACT_SHOP ||
               act == TCG_NGPC_MENU_ACT_RENAME) {
        if (w != 0) {
            w->opt_open = 0u;
        }
        world_set_task_fn(task, world_task_pause_idle);
    }
#else
    TcgMenuGfxCtx gfx;

    s_pause_next_va = 0ul;
    gfx.pause_bg_jp = tcg_start_menu_box_map_en;
    gfx.pause_bg_en = tcg_start_menu_box_map_en;
    gfx.pause_hl_jp0 = tcg_start_menu_items_map_en;
    gfx.pause_hl_jp1 = tcg_start_menu_items_map_en;
    gfx.pause_hl_en0 = tcg_start_menu_items_map_en;
    gfx.pause_hl_en1 = tcg_start_menu_items_map_en;
    gfx.pause_cursor = tcg_start_menu_cursor_map;
    gfx.bg0_vram_base = 0;
    gfx.out_task_fn_va = &s_pause_next_va;

    tcg_v2_garden_pause_menu_active_task(core, task, &gfx);
    if (w != 0) {
        w->opt_cursor = (u8)(task->y_int & 1);
    }
    if (s_pause_next_va == TCG_VA_PAUSE_SAVE_WAIT) {
        world_set_task_fn(task, world_task_pause_save_wait);
    } else if (s_pause_next_va == TCG_VA_PAUSE_IDLE) {
        if (w != 0) w->opt_open = 0u;
        world_set_task_fn(task, world_task_pause_idle);
    }
#endif
}

static void world_task_pause_save_wait(TcgCoreState *core, TcgTask *task) {
    TcgNgpcWorld *w = s_active_world;
    TcgMenuGfxCtx gfx;

    gfx.pause_bg_jp = tcg_start_menu_box_map_en;
    gfx.pause_bg_en = tcg_start_menu_box_map_en;
    gfx.pause_hl_jp0 = tcg_start_menu_items_map_en;
    gfx.pause_hl_jp1 = tcg_start_menu_items_map_en;
    gfx.pause_hl_en0 = tcg_start_menu_items_map_en;
    gfx.pause_hl_en1 = tcg_start_menu_items_map_en;
    gfx.pause_cursor = tcg_start_menu_cursor_map;
    gfx.bg0_vram_base = 0;
    gfx.out_task_fn_va = 0;

    tcg_v2_garden_pause_save_wait_task(core, task, &gfx);
    if (w != 0 && task->work0 == 0u) {
        w->opt_open = 0u;
    }
}

static void flush_shop_fn_vas(TcgCoreState *core) {
    u8 i;
    for (i = 0u; i < (u8)TCG_TASK_POOL_SIZE; ++i) {
        u32 va = s_shop_fn_vas[i];
        if (va != 0ul) {
            s_shop_fn_vas[i] = 0ul;
            world_set_task_fn(&core->tasks[i], resolve_task_fn_va(va));
        }
    }
}

static void flush_one_shop_fn_va(TcgCoreState *core, u8 idx) {
    if (idx < (u8)TCG_TASK_POOL_SIZE) {
        u32 va = s_shop_fn_vas[idx];
        if (va != 0ul) {
            s_shop_fn_vas[idx] = 0ul;
            world_set_task_fn(&core->tasks[idx], resolve_task_fn_va(va));
        }
    }
}

static void world_task_shop_price_init(TcgCoreState *core, TcgTask *task) {
    tcg_v2_shop_price_init_task(core, task, 0, world_task_shop_panel);
}

static void world_task_shop_panel(TcgCoreState *core, TcgTask *task) {
    u8 prev_open = task->work[1];
    s_shop_panel_ptr = task;
    refresh_shop_ctx(core);
    tcg_v2_shop_panel_toggle_task(core, task, &s_shop_ctx);
    if (prev_open == 0u && task->work[1] != 0u) {
        flush_shop_fn_vas(core);
    }
}

static void world_task_shop_fruit_init(TcgCoreState *core, TcgTask *task) {
    tcg_v2_shop_fruit_init_task(core, task, &s_shop_ctx);
    flush_shop_fn_vas(core);
    world_set_task_fn(task, world_task_shop_fruit_tick);
}

static void world_task_shop_fruit_tick(TcgCoreState *core, TcgTask *task) {
#if defined(NGPC) && !defined(TCG_DEVTRACE)
    /* NGPC SCR1 renders stationary Shop fruits at 0 OAM: skip Y-sort when not hovered */
    if ((core->main.state_flags & 0x10u) == 0u &&
        s_shop_panel_ptr != 0 &&
        s_shop_panel_ptr->x_int >= 0) {
        const TcgTask *ht = s_hand_task_ptr;
        u8 hovered = 0u;
        if (ht != 0 && ht->x_int < 0x34 && ht->flags == 0u &&
            core->garden.cursor_lock == 0u && (core->main.state_flags & 0x80u) == 0u) {
            s16 hy = (s16)(ht->y_int + 8);
            if (hy <= task->y_int && (s16)(task->y_int - 0x10) < hy) {
                hovered = 1u;
            }
        }
        if (hovered == 0u) {
            task->x_int = (s16)(s_shop_panel_ptr->x_int + 8);
            return;
        }
    }
#endif
    tcg_v2_shop_fruit_tick_task(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

static void world_task_shop_egg_init(TcgCoreState *core, TcgTask *task) {
    tcg_v2_shop_egg_init_task(core, task, &s_shop_ctx);
    flush_shop_fn_vas(core);
    world_set_task_fn(task, world_task_shop_egg_tick);
}

static void world_task_shop_egg_tick(TcgCoreState *core, TcgTask *task) {
    tcg_v2_shop_egg_tick_task(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

static void world_task_shop_toy_init(TcgCoreState *core, TcgTask *task) {
    tcg_v2_shop_toy_init_task(core, task, &s_shop_ctx);
    flush_shop_fn_vas(core);
    world_set_task_fn(task, world_task_shop_toy_tick);
}

static void world_task_shop_toy_tick(TcgCoreState *core, TcgTask *task) {
    tcg_v2_shop_toy_tick_task(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

static void world_task_shop_price_label(TcgCoreState *core, TcgTask *task) {
#if defined(NGPC) && !defined(TCG_DEVTRACE)
    /* NGPC renders Shop prices on SCR1 (0 OAM): track lifecycle without flooding Y-sort */
    if ((core->main.state_flags & 0x10u) != 0u) {
        return;
    }
    if (s_shop_panel_ptr != 0) {
        if (s_shop_panel_ptr->x_int < -0x2F) {
            tcg_v2_task_destroy(core, task);
        } else {
            task->x_int = s_shop_panel_ptr->x_int;
        }
        return;
    }
#endif
    tcg_v2_shop_price_label_task(core, task);
}

static void world_task_fruit_hold_init(TcgCoreState *core, TcgTask *task) {
    refresh_shop_ctx(core);
    tcg_v2_garden_fruit_hold_init(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

static void world_task_fruit_hold_tick(TcgCoreState *core, TcgTask *task) {
    tcg_v2_garden_fruit_hold_task(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

static void world_task_egg_hold_init(TcgCoreState *core, TcgTask *task) {
    refresh_shop_ctx(core);
    tcg_v2_garden_egg_hold_init(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

#ifdef TCG_NGPC_GAMEPLAY_EXT
static u8 world_pond_egg_discard_step(TcgCoreState *core, TcgTask *task) {
    TcgNgpcWorld *w = s_active_world;
    TcgTask *hand = s_shop_ctx.hand_task;

    if (w == 0 || hand == 0) {
        return 0u;
    }

    if (w->opt_open == 2u) {
        u16 np = core->input.new_pressed;
        if ((np & (TCG_BTN_UP | TCG_BTN_DOWN)) != 0u) {
            w->opt_cursor = (w->opt_cursor == 0u) ? 1u : 0u;
            m4aSongNumStart(TCG_SE_11);
        } else if ((np & (TCG_BTN_B | TCG_BTN_START)) != 0u ||
                   ((np & TCG_BTN_A) != 0u && w->opt_cursor == 0u)) {
            w->opt_open = 0u;
            w->opt_cursor = 0u;
            core->garden.cursor_lock = 0u;
            m4aSongNumStart(TCG_SE_14);
        } else if ((np & TCG_BTN_A) != 0u && w->opt_cursor != 0u) {
            w->opt_open = 0u;
            w->opt_cursor = 0u;
            core->garden.cursor_lock = 0u;
            core->save_sector[TCG_SAV_OFF_EGG_STATE] = 0xFFu;
            hand->flags = 0u;
            hand->base_tile = 0x00B4u;
            m4aSongNumStart(32u); /* Splash / vanish sound (TCG_SE_32) */
            tcg_v2_task_destroy(core, task);
            return 1u;
        }
        tcg_v2_sprite_draw_list_add(core, task->self_idx, 1u);
        return 1u;
    }

    /* Dropping a held extra egg into the pond opens DISCARD EGG? confirmation
     * (blocked when no active Chao is hatched so the initial starting egg stays safe) */
    if (w->opt_open == 0u &&
        core->garden.cursor_lock == 0u &&
        (core->main.state_flags & 0x80u) == 0u &&
        core->save_sector[TCG_SAV_OFF_CHAO_STATE] != 0xFFu &&
        (core->input.new_pressed & TCG_BTN_A) != 0u &&
        (core->input.held & 0x00F0u) == 0u &&
        (s32)hand->x_int > (s32)core->garden.shop_boundary_x) {
        s16 ey = (s16)(hand->y_int + 0x13);
        s32 row;
        s32 col;
        u16 widx;
        if (ey > 0x9F) {
            ey = 0x9F;
        }
        row = (s32)ey >> 3;
        col = (s32)hand->x_int >> 3;
        if (row >= 0l && row < 20l && col >= 0l && col < 22l) {
            widx = (u16)(row * 22l + col);
            if (tcg_eu_walk_map[widx] != 0u) {
                w->opt_open = 2u;
                w->opt_cursor = 0u; /* Default to NO */
                core->garden.cursor_lock = 1u;
                m4aSongNumStart(TCG_SE_12);
                tcg_v2_sprite_draw_list_add(core, task->self_idx, 1u);
                return 1u;
            }
        }
    }
    return 0u;
}
#endif

static void world_task_egg_hold_tick(TcgCoreState *core, TcgTask *task) {
#ifdef TCG_NGPC_GAMEPLAY_EXT
    if (world_pond_egg_discard_step(core, task) != 0u) {
        return;
    }
#endif
    tcg_v2_garden_egg_hold_task(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

static void world_task_toy_hold_init(TcgCoreState *core, TcgTask *task) {
    refresh_shop_ctx(core);
    tcg_v2_garden_toy_hold_init(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

static void world_task_toy_hold_tick(TcgCoreState *core, TcgTask *task) {
    tcg_v2_garden_toy_hold_task(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

static void world_task_fruit_ground_init(TcgCoreState *core, TcgTask *task) {
    refresh_shop_ctx(core);
    tcg_v2_garden_fruit_ground_init(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

static void world_task_fruit_ground_tick(TcgCoreState *core, TcgTask *task) {
    tcg_v2_garden_fruit_ground_task(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

static void world_task_toy_ground_init(TcgCoreState *core, TcgTask *task) {
    refresh_shop_ctx(core);
    tcg_v2_garden_toy_ground_init(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

static void world_task_toy_ground_tick(TcgCoreState *core, TcgTask *task) {
    tcg_v2_garden_toy_ground_task(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

static void world_task_item_arc_upper(TcgCoreState *core, TcgTask *task) {
    tcg_v2_garden_item_arc_toss_upper(core, task);
}

static void world_task_item_arc_lower(TcgCoreState *core, TcgTask *task) {
    tcg_v2_garden_item_arc_toss_lower(core, task);
}

static void world_task_eat_fruit_init(TcgCoreState *core, TcgTask *task) {
    refresh_shop_ctx(core);
    tcg_v2_chao_eat_fruit_init(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

static void world_task_eat_fruit_tick(TcgCoreState *core, TcgTask *task) {
    tcg_v2_chao_eat_fruit_task(core, task, &s_shop_ctx);
    flush_one_shop_fn_va(core, task->self_idx);
}

static void world_task_joybus_overlay(TcgCoreState *core, TcgTask *task) {
    tcg_v2_joybus_transfer_overlay_task(core, task, 0, 0);
}

/* ---- Rename Screen Main & Task Bridges ---- */

static void world_task_rename_cursor_init(TcgCoreState *core, TcgTask *task) {
    tcg_v2_rename_cursor_init_task(core, task, s_shop_fn_vas);
    flush_shop_fn_vas(core);
    world_set_task_fn(task, world_task_rename_screen);
}

static void world_task_rename_screen(TcgCoreState *core, TcgTask *task) {
    tcg_v2_rename_screen_task(core, task, 0);
}

static void world_task_rename_preview_head(TcgCoreState *core, TcgTask *task) {
    tcg_v2_rename_preview_head_task(core, task, s_shop_fn_vas, 0);
    flush_shop_fn_vas(core);
}

static void world_task_rename_preview_body_init(TcgCoreState *core, TcgTask *task) {
    tcg_v2_rename_preview_body_init_task(core, task, s_shop_fn_vas, 0);
    flush_shop_fn_vas(core);
}

static void world_task_rename_preview_body(TcgCoreState *core, TcgTask *task) {
    tcg_v2_rename_preview_body_task(core, task, s_shop_fn_vas, 0);
    flush_shop_fn_vas(core);
}

static void world_main_rename_init(TcgCoreState *core) {
    TcgNgpcWorld *w = s_active_world;
    TcgRenameInitCtx rctx;
    u8 cur_idx = 0xFFu;
    u8 i;

    for (i = 0u; i < (u8)TCG_TASK_POOL_SIZE; ++i) {
        s_shop_fn_vas[i] = 0ul;
    }

    rctx.bg_lz77_src = 0;
    rctx.box_frame_tiles = tcg_rename_patch_chao_box;
    rctx.name_bar_tiles = tcg_rename_patch_name_bar;
    rctx.btn_del_tiles = tcg_rename_patch_btn_del;
    rctx.btn_sp_tiles = tcg_rename_patch_btn_sp;
    rctx.btn_ok_tiles = tcg_rename_patch_btn_ok;
    rctx.btn_cancel_jp = tcg_rename_patch_btn_cancel_en;
    rctx.hints_jp = tcg_rename_patch_hints_en;
    rctx.btn_cancel_en = tcg_rename_patch_btn_cancel_en;
    rctx.hints_en = tcg_rename_patch_hints_en;
    rctx.tilemap_buf = 0;
    rctx.task_fn_vas = s_shop_fn_vas;
    rctx.task_oam_vas = 0;

    tcg_v2_rename_screen_init(core, &rctx);
    for (i = 0u; i < (u8)TCG_TASK_POOL_SIZE; ++i) {
        if (s_shop_fn_vas[i] == TCG_VA_RENAME_CURSOR_INIT) {
            cur_idx = i;
        }
    }
    flush_shop_fn_vas(core);

    if (w != 0) {
        w->active_screen = TCG_WORLD_SCR_RENAME;
        w->opt_open = 0u;
        w->stats_open = 0u;
        w->rename_task_idx = cur_idx;
        if (w->k2ge != 0) {
            w->k2ge->rename_task_idx = w->rename_task_idx;
            tcg_ngpc_k2ge_load_rename_vram(w->k2ge, core);
        }
    }
    world_set_main_cb(&core->main, world_main_rename_tick);
}

static void world_main_garden_resume_from_rename(TcgCoreState *core) {
    TcgNgpcWorld *w = s_active_world;
    tcg_v2_garden_resume_from_rename(core);
    if (w != 0) {
        w->active_screen = TCG_WORLD_SCR_GARDEN;
        w->opt_open = 0u;
        w->stats_open = 0u;
        w->rename_task_idx = 0xFFu;
        if (w->k2ge != 0) {
            w->k2ge->rename_task_idx = 0xFFu;
            tcg_ngpc_k2ge_load_garden_vram(w->k2ge, core);
        }
    }
}

static void world_main_garden_resume_from_minigame(TcgCoreState *core) {
    TcgNgpcWorld *w = s_active_world;
    tcg_v2_garden_resume_from_minigame(core);
    if (w != 0) {
        w->active_screen = TCG_WORLD_SCR_GARDEN;
        w->opt_open = 0u;
        w->stats_open = 0u;
    }
}

static void world_main_rename_tick(TcgCoreState *core) {
    if (core->main.main_cb_va == TCG_VA_RENAME_FADEOUT_TICK) {
        tcg_v2_rename_fade_out_tick(core);
        return;
    }
    tcg_v2_rename_main_tick(core, 0, 0, 0, 0);
}

/* ---- Minigame Main Bridges (Matching & RPS) ---- */

static void world_mg_load_asset(void *ctx, TcgMgAssetId asset_id, u8 *dst) {
    (void)ctx;
    (void)asset_id;
    (void)dst;
}

static void world_reset_mg_io(void) {
    u8 i;
    for (i = 0u; i < 0x30u; ++i) {
        s_mg_io[i] = 0u;
    }
    s_mg_io[0x50u >> 1] = 0x00BFu;
    s_mg_io[0x54u >> 1] = 0x0010u;
}

static void world_sync_mg_io_to_k2ge(TcgNgpcWorld *w) {
    if (w != 0 && w->k2ge != 0) {
        tcg_ngpc_k2ge_on_io_write(w->k2ge, 0x50u, s_mg_io[0x50u >> 1]);
        tcg_ngpc_k2ge_on_io_write(w->k2ge, 0x54u, s_mg_io[0x54u >> 1]);
    }
}

static void world_run_minigame_slot(TcgCoreState *core, u8 slot_id) {
    TcgNgpcWorld *w = s_active_world;
    const TcgMinigameModule *mg = tcg_minigame_get(slot_id);
    u8 target_scr = (u8)(TCG_WORLD_SCR_MATCH + slot_id);
    TcgMgHw hw;

    if (mg == 0) {
        return;
    }
    hw.ctx = w;
    hw.vram = 0;
    hw.palette = 0;
    hw.oam = 0;
    hw.io = s_mg_io;
    hw.wram_tmp = 0;
    hw.load_asset = world_mg_load_asset;

    if (w != 0 && w->active_screen != target_scr) {
        w->active_screen = target_scr;
        w->opt_open = 0u;
        w->stats_open = 0u;
        tcg_minigame_scrub_arena(&g_tcg_mg, mg->state_bytes);
        world_reset_mg_io();
        world_sync_mg_io_to_k2ge(w);
        if (mg->init != 0) {
            mg->init(&g_tcg_mg);
        }
        if (w->k2ge != 0) {
            tcg_ngpc_k2ge_load_minigame_vram(w->k2ge, core, mg->k2ge_renderer_id);
        }
    }
    if (mg->tick != 0) {
        mg->tick(&g_tcg_mg, core, &hw);
    }
    world_sync_mg_io_to_k2ge(w);
    if (mg->sync_garden_mirror != 0) {
        mg->sync_garden_mirror(&g_tcg_mg, core);
    }
}

static void world_main_slot0_tick(TcgCoreState *core) {
    world_run_minigame_slot(core, 0u);
}

static void world_main_slot1_tick(TcgCoreState *core) {
    world_run_minigame_slot(core, 1u);
}

/* ---- Core Lifecycle Hooks (called by tcg_v2_game_init / tcg_v2_garden_init) ---- */

static void world_on_matching_init(TcgCoreState *core) {
    const TcgMinigameModule *mg = tcg_minigame_get(0u);
    (void)core;
    if (mg != 0 && mg->init != 0) {
        mg->init(&g_tcg_mg);
    }
}

static void world_on_rps_init(TcgCoreState *core) {
    const TcgMinigameModule *mg = tcg_minigame_get(1u);
    (void)core;
    if (mg != 0 && mg->init != 0) {
        mg->init(&g_tcg_mg);
    }
}

static void world_on_rename_enter(TcgCoreState *core) {
    if (core != 0) {
        core->main.next_cb_va = TCG_VA_RENAME_SCREEN_INIT;
        world_set_main_cb(&core->main, world_main_rename_init);
        core->main.main_cb_va = TCG_VA_RENAME_SCREEN_INIT;
    }
}

static void world_on_garden_load_vram(TcgCoreState *core) {
    TcgNgpcWorld *w = s_active_world;
    if (w != 0 && w->k2ge != 0) {
        tcg_ngpc_k2ge_load_garden_vram(w->k2ge, core);
    }
}

static void world_on_garden_spawn_tasks(TcgCoreState *core) {
    TcgNgpcWorld *w = s_active_world;
    TcgTask *t;
    u8 i;

    if (w != 0) {
        w->active_screen = TCG_WORLD_SCR_GARDEN;
        w->opt_open = 0u;
        w->opt_cursor = 0u;
        w->stats_open = 0u;
        w->hand_task_idx = 0xFFu;
        w->shop_task_idx = 0xFFu;
        w->pause_task_idx = 0xFFu;
        w->rename_task_idx = 0xFFu;
    }

    /* Reset Chao runtime pointers */
    core->garden.chao_alive_flag = 0u;
    for (i = 0u; i < 6u; ++i) {
        g_tcg_chao_rt.need_timers[i] = 0;
    }
    for (i = 0u; i < 8u; ++i) {
        g_tcg_chao_rt.fruit_present[i] = 0u;
    }
    g_tcg_chao_rt.pet_cooldown = 0u;
    g_tcg_chao_rt.target_fruit_idx = 0xFFu;
    g_tcg_chao_rt.chao_task_idx = TCG_TASK_IDX_NONE;
    g_tcg_chao_rt.tv_task_idx = TCG_TASK_IDX_NONE;
    g_tcg_chao_rt.env = &k_ngpc_chao_env;

    /* 1. Weed spawner + restore saved weeds matching retail GardenInit order */
    (void)tcg_v2_task_create(core, tcg_v2_weed_spawner_task, &core->tasks[1], 1u);
    for (i = 0u; i < 16u; ++i) {
        if (core->save_sector[0x37u + (u16)i * 2u] != 0u) {
            t = tcg_v2_task_create(core, tcg_v2_weed_restore_task, &core->tasks[1], 1u);
            if (t != 0) {
                t->param_a = i;
            }
            core->garden.tree_count = (u8)(core->garden.tree_count + 1u);
        }
    }

    /* 2. Two minigame entrance props (RPS=1 at 0x7C,0x13; Matching=0 at 0x9C,0x13) */
    t = tcg_v2_task_create(core, tcg_v2_garden_prop_init_task, &core->tasks[0], 0u);
    if (t != 0) {
        t->param_a = 1u;
    }
    t = tcg_v2_task_create(core, tcg_v2_garden_prop_init_task, &core->tasks[0], 0u);
    if (t != 0) {
        t->param_a = 0u;
    }

    /* 3. Chao controller (runs on tick 1 matching retail GardenInit) */
    t = tcg_v2_task_create(core, world_task_chao_wait_init, &core->tasks[0], 0u);
    if (t != 0) {
        g_tcg_chao_rt.chao_task_idx = t->self_idx;
    }

    /* 4. Sidebar stats / ring / name HUD controller */
    t = tcg_v2_task_create(core, world_task_sidebar, &core->tasks[0], 0u);
    if (t != 0) {
        t->param_a = 1u;
        t->flags = 0xFFu;
    }

    /* 5. Restore saved toys */
    for (i = 0u; i < 3u; ++i) {
        if (core->save_sector[0x31u + (u16)i * 2u] != 0u) {
            t = tcg_v2_task_create(core, world_task_toy_ground_init, &core->tasks[0], 0u);
            if (t != 0) {
                t->param_a = i;
            }
        }
    }

    /* 6. Restore saved ground fruits */
    for (i = 0u; i < 8u; ++i) {
        u8 ftype = core->save_sector[TCG_SAV_OFF_FRUITS + i];
        if (ftype != 0xFFu) {
            t = tcg_v2_task_create(core, world_task_fruit_ground_init, &core->tasks[0], 0u);
            if (t != 0) {
                t->param_a = ftype;
                t->work0 = i;
                g_tcg_chao_rt.fruit_present[i] = t->self_idx;
                core->garden.fruit_count = (u8)(core->garden.fruit_count + 1u);
            }
        }
    }

    /* 7. Egg entity from verbatim EU save_sector */
    if (core->save_sector[TCG_SAV_OFF_EGG_STATE] != 0xFFu) {
        t = tcg_v2_task_create(core, world_task_egg_init, &core->tasks[0], 0u);
        if (t != 0) {
            t->x_int = (s16)core->save_sector[TCG_SAV_OFF_EGG_X];
            t->y_int = (s16)core->save_sector[TCG_SAV_OFF_EGG_Y];
            t->param_a = core->save_sector[TCG_SAV_OFF_EGG_STATE];
        }
    }

    /* 8. Shop slide-out panel controller (deferred to tick 1 via ShopPriceInitTask) */
    s_shop_panel_ptr = 0;
    s_hand_task_ptr = 0;
    t = tcg_v2_task_create(core, world_task_shop_price_init, &core->tasks[0], 0u);
    if (t != 0 && w != 0) {
        w->shop_task_idx = t->self_idx;
        s_shop_panel_ptr = t;
    }

    /* 9. Hand cursor (deferred init matching retail 0x02003365 on tick 1) */
    t = tcg_v2_task_create(core, world_task_hand_init, &core->tasks[0], 0u);
    if (t != 0 && w != 0) {
        w->hand_task_idx = t->self_idx;
        s_hand_task_ptr = t;
    }

    /* 10. Pause / OPTION menu controller */
    t = tcg_v2_task_create(core, world_task_pause_idle, &core->tasks[0], 0u);
    if (t != 0 && w != 0) {
        w->pause_task_idx = t->self_idx;
    }

    /* 11. JoyBus passive overlay (y_int=-0x30 parked offscreen matching 0x02002AB5; clears action_active) */
    t = tcg_v2_task_create(core, world_task_joybus_overlay, &core->tasks[0], 0u);
    if (t != 0) {
        t->y_int = -0x30;
    }

    /* 12. Fade-in from black */
    t = tcg_v2_task_create(core, tcg_v2_fade_in_black_task, &core->tasks[0], 0u);
    if (t != 0) {
        t->param_a = 0x10u;
    }
}

static void clear_shop_fn_vas(void) {
    u8 i;
    for (i = 0u; i < (u8)TCG_TASK_POOL_SIZE; ++i) {
        s_shop_fn_vas[i] = 0ul;
    }
}

static void world_set_core_hook(TcgCoreState *core, u8 slot, TcgMainCallbackFn fn) {
    if (slot == 0u) core->hooks.on_garden_load_vram = fn;
    else if (slot == 1u) core->hooks.on_matching_init = fn;
    else if (slot == 2u) core->hooks.on_rps_init = fn;
    else if (slot == 3u) core->hooks.on_garden_spawn_tasks = fn;
    else if (slot == 4u) core->hooks.on_rename_enter = fn;
}

static void world_bind_hooks(TcgCoreState *core) {
    world_set_core_hook(core, 0u, world_on_garden_load_vram);
    world_set_core_hook(core, 1u, world_on_matching_init);
    world_set_core_hook(core, 2u, world_on_rps_init);
    world_set_core_hook(core, 3u, world_on_garden_spawn_tasks);
    world_set_core_hook(core, 4u, world_on_rename_enter);
}

void tcg_ngpc_world_init(
    TcgNgpcWorld *w,
    TcgCoreState *core,
    TcgNgpcInputCtx *in_ctx,
    TcgNgpcK2geState *k2ge
) {
    u8 *raw;
    u16 i;

    if (w == 0 || core == 0) {
        return;
    }
    raw = (u8 *)w;
    for (i = 0u; i < (u16)sizeof(TcgNgpcWorld); ++i) {
        raw[i] = 0u;
    }
    clear_shop_fn_vas();
    w->hand_task_idx = 0xFFu;
    w->shop_task_idx = 0xFFu;
    w->pause_task_idx = 0xFFu;
    w->rename_task_idx = 0xFFu;
    w->active_screen = TCG_WORLD_SCR_GARDEN;
    w->in_ctx = in_ctx;
    w->k2ge = k2ge;
    s_active_world = w;
    s_shop_panel_ptr = 0;
    s_hand_task_ptr = 0;
    s_pending_speech_idx = 0xFFu;
    s_speech_show_frame = 0xFFFFFFFFul;

    s_sb_gfx.ring_anim_tiles = tcg_ring_anim_map;
    s_sb_gfx.stat_bar_tiles = tcg_stat_gauge_map;
    s_sb_gfx.name_buf_ptr = w->sidebar.name_tiles;
    s_sb_gfx.type_buf_ptr = w->sidebar.type_tiles;
    s_sb_gfx.ring_buf_ptr = w->sidebar.ring_tiles;
    for (i = 0u; i < 7u; ++i) {
        s_sb_gfx.stat_level_ptrs[i] = &w->sidebar.stats[i].level;
    }
    s_sb_gfx.bg3_vram_base = 0;
    s_sb_gfx.hand_x = 88;
    s_sb_gfx.hand_y = 80;

    g_tcg_chao_rt.env = &k_ngpc_chao_env;
    world_bind_hooks(core);
}

void tcg_ngpc_world_sync_screen(TcgNgpcWorld *w, TcgCoreState *core) {
    u32 va;

    if (w == 0 || core == 0) {
        return;
    }
    va = core->main.main_cb_va;
    if (va == TCG_VA_FADE_OUT_BLACK && core->main.main_cb != tcg_v2_start_fade_out_black) {
        world_set_main_cb(&core->main, tcg_v2_start_fade_out_black);
    } else if (va == TCG_VA_FADE_OUT_RESET && core->main.main_cb != tcg_v2_fade_out_and_reset) {
        world_set_main_cb(&core->main, tcg_v2_fade_out_and_reset);
    } else if (va == TCG_VA_RENAME_SCREEN_INIT && core->main.main_cb != world_main_rename_init) {
        world_set_main_cb(&core->main, world_main_rename_init);
    } else if (va == TCG_VA_GARDEN_INIT && core->main.main_cb != tcg_v2_garden_init) {
        world_set_main_cb(&core->main, tcg_v2_garden_init);
    } else if (va == TCG_VA_GARDEN_RESUME_MG && core->main.main_cb != world_main_garden_resume_from_minigame) {
        world_set_main_cb(&core->main, world_main_garden_resume_from_minigame);
    } else if (va == TCG_VA_GARDEN_RESUME_RN && core->main.main_cb != world_main_garden_resume_from_rename) {
        world_set_main_cb(&core->main, world_main_garden_resume_from_rename);
    } else {
        const TcgMinigameModule *mg = tcg_minigame_find_by_va(va);
        if (mg != 0) {
            TcgMainCallbackFn cb = (mg->slot_id == 0u) ? world_main_slot0_tick : world_main_slot1_tick;
            if (core->main.main_cb != cb) {
                world_set_main_cb(&core->main, cb);
            }
        }
    }
}

void tcg_ngpc_world_get_camera_focus(
    const TcgNgpcWorld *w,
    const TcgCoreState *core,
    s16 *out_x,
    s16 *out_y,
    u8 *out_mode
) {
    s16 fx = 88;
    s16 fy = 80;
    u8 mode = TCG_CAM_MODE_GARDEN;

    if (w != 0 && core != 0) {
        if (w->active_screen == TCG_WORLD_SCR_RENAME) {
            mode = TCG_CAM_MODE_RENAME;
            if (w->rename_task_idx < (u8)TCG_TASK_POOL_SIZE) {
                const TcgTask *rt = &core->tasks[w->rename_task_idx];
                if (rt->fn == world_task_rename_cursor_init) {
                    /* Frame 1 before RenameCursorInitTask places cursor on CANCEL */
                    fx = 212;
                    fy = 104;
                } else if (rt->x_int == 0) {
                    fx = (s16)((((s16)rt->x_frac + 2) * 8) + 4);
                    fy = (s16)((((s16)rt->y_frac + 3) * 8) + 4);
                } else {
                    fx = (rt->x_int == 1) ? 172 : 212;
                    fy = (rt->y_int == 0) ? 88 : 104;
                }
            } else {
                fx = 120;
                fy = 80;
            }
        } else if (w->active_screen >= TCG_WORLD_SCR_MATCH &&
                   w->active_screen < (u8)(TCG_WORLD_SCR_MATCH + TCG_MINIGAME_SLOT_COUNT)) {
            const TcgMinigameModule *mg = tcg_minigame_get((u8)(w->active_screen - TCG_WORLD_SCR_MATCH));
            if (mg != 0) {
                mode = mg->cam_mode;
                if (mg->get_camera_focus != 0) {
                    mg->get_camera_focus(&g_tcg_mg, &fx, &fy);
                }
            }
        } else if (w->hand_task_idx < (u8)TCG_TASK_POOL_SIZE) {
            const TcgTask *ht = &core->tasks[w->hand_task_idx];
            fx = ht->x_int;
            fy = ht->y_int;
            if (core->garden.shop_boundary_x > 20 && fx < 168) {
                /* Auto-frame open shop panel on left unless player moves into right sidebar */
                mode = TCG_CAM_MODE_SHOP;
            }
        } else {
            tcg_ngpc_camera_derive_focus(core, &fx, &fy, &mode);
        }
    } else {
        tcg_ngpc_camera_derive_focus(core, &fx, &fy, &mode);
    }

    if (out_x != 0) *out_x = fx;
    if (out_y != 0) *out_y = fy;
    if (out_mode != 0) *out_mode = mode;
}

u8 tcg_ngpc_world_opt_is_open(const TcgNgpcWorld *w) {
    return (w != 0) ? w->opt_open : 0u;
}

u8 tcg_ngpc_world_opt_cursor(const TcgNgpcWorld *w) {
    return (w != 0) ? w->opt_cursor : 0u;
}

u8 tcg_ngpc_world_stats_is_open(const TcgNgpcWorld *w) {
    return (w != 0) ? w->stats_open : 0u;
}

u8 tcg_ngpc_world_match_peek(const TcgNgpcWorld *w, const TcgCoreState *core) {
    const TcgMinigameModule *mg;
    if (w == 0 || core == 0 ||
        w->active_screen < TCG_WORLD_SCR_MATCH ||
        w->active_screen >= (u8)(TCG_WORLD_SCR_MATCH + TCG_MINIGAME_SLOT_COUNT)) {
        return 0u;
    }
    mg = tcg_minigame_get((u8)(w->active_screen - TCG_WORLD_SCR_MATCH));
    if (mg != 0 && mg->get_peek_flag != 0) {
        return mg->get_peek_flag(&g_tcg_mg, core);
    }
    return 0u;
}
