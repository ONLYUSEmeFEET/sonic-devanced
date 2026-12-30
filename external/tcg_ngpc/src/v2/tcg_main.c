/*
 * tcg_main.c - Lifted EU Boot/IRQ, Main Loop, Garden Tick, Fade, Reset,
 * Hatch Init, and canonical logical-state serializer bridge.
 * Verified against build/oracle/sa1eu_tcg.gba (Ghidra EU project sa1eu-tcg).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#include "tcg_main.h"
#include "tcg_fields_port.h"
#include "tcg_host.h"
#include "tcg_input.h"
#include "tcg_save_v2.h"
#include "tcg_task.h"
#include "tcg_gfx_core.h"
#include "tcg_rng.h"

/* Single compact master runtime instance (overlaid with Sonic gameplay BSS when TCG_EMBEDDED) */
#if !defined(TCG_EMBEDDED) || defined(SN_HOST_TEST) || defined(SN_HOST_BUILD) || defined(__GNUC__) || defined(_MSC_VER)
TcgCoreState g_tcg_core;
#endif

/* Verbatim 20x7 Chao auto-name table from EU sa1eu_tcg.gba @ 0x020189A2
 * Indices 0..9: Japanese (lang == 0); Indices 10..19: Latin (lang != 0). */
static const u8 k_eu_chao_auto_names[20][7] = {
    { 192u, 226u, 195u, 214u,   0u,   0u,   0u },
    { 221u,  13u, 192u, 242u,   0u,   0u,   0u },
    { 223u, 234u, 234u,   0u,   0u,   0u,   0u },
    { 212u, 233u,  13u, 201u,   0u,   0u,   0u },
    { 220u, 165u, 220u, 178u,   0u,   0u,   0u },
    { 192u, 172u,   0u,   0u,   0u,   0u,   0u },
    { 194u,  13u, 170u, 199u,   0u,   0u,   0u },
    { 222u, 201u, 242u,   0u,   0u,   0u,   0u },
    { 182u, 228u,  13u, 214u,   0u,   0u,   0u },
    { 163u, 184u, 190u, 242u,   0u,   0u,   0u },
    {  35u,  72u,  65u,  80u,   0u,   0u,   0u },
    {  45u,  65u,  82u,  84u,  73u,  78u,   0u },
    {  45u,  85u,  82u,  85u,  82u,  85u,   0u },
    {  38u,  85u,  82u,  73u,  73u,  78u,  65u },
    {  48u,  79u,  85u,  80u,  79u,  75u,  79u },
    {  35u,  72u,  69u,  69u,  75u,  89u,   0u },
    {  52u,  87u,  79u,  13u,  67u,  85u,  84u },
    {  45u,  73u,  78u,  65u,  78u,   0u,   0u },
    {  51u,  72u,  65u,  80u,  69u,   0u,   0u },
    {  41u,  83u,  85u,  84u,  65u,  78u,   0u }
};

/* Verbatim EU IO init tables from sa1eu_tcg.gba @ 0x02018DC0 / 0x02018DF4 / 0x02018E00 */
static const u16 k_eu_io_garden_init[26] = {
    0x0000u, 0x0000u,
    0x0008u, 0x1C00u,
    0x0010u, 0x0000u,
    0x0012u, 0xFFC8u,
    0x000Au, 0x1D00u,
    0x0014u, 0x0000u,
    0x0016u, 0x0000u,
    0x000Cu, 0x1E02u,
    0x0018u, 0xFF55u,
    0x001Au, 0x0000u,
    0x000Eu, 0x1F83u,
    0x001Cu, 0x0000u,
    0x001Eu, 0x0000u
};

static const u16 k_eu_io_fade_black_init[6] = {
    0x0050u, 0x08BFu,
    0x0052u, 0x1010u,
    0x0054u, 0x0010u
};

static const u16 k_eu_io_fade_white_init[6] = {
    0x0050u, 0x08FFu,
    0x0052u, 0x0000u,
    0x0054u, 0x0010u
};

/* ---- Endian-safe byte helpers ---- */

u16 tcg_rd_u16_le(const u8 *p) {
    return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

u32 tcg_rd_u32_le(const u8 *p) {
    return (u32)p[0]
         | ((u32)p[1] << 8)
         | ((u32)p[2] << 16)
         | ((u32)p[3] << 24);
}

void tcg_wr_u16_le(u8 *p, u16 v) {
    p[0] = (u8)(v & 0xFFu);
    p[1] = (u8)((v >> 8) & 0xFFu);
}

void tcg_wr_u32_le(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xFFul);
    p[1] = (u8)((v >> 8) & 0xFFul);
    p[2] = (u8)((v >> 16) & 0xFFul);
    p[3] = (u8)((v >> 24) & 0xFFul);
}

u32 tcg_bswap32(u32 v) {
    return ((v & 0x000000FFul) << 24)
         | ((v & 0x0000FF00ul) << 8)
         | ((v & 0x00FF0000ul) >> 8)
         | ((v & 0xFF000000ul) >> 24);
}

/* Internal IO write sink forwarding to platform ops and/or core->render_out */
static void core_io_write16(void *ctx, u16 reg_off, u16 value) {
    TcgCoreState *core = (TcgCoreState *)ctx;
    const TcgPlatformOps *ops = tcg_host_get_ops();

    if (core != 0 && core->render_out != 0) {
        TcgRenderList *rl = core->render_out;
        switch (reg_off) {
            case 0x00u: rl->dispcnt = value; break;
            case 0x08u: rl->bg[0].bgcnt = value; break;
            case 0x0Au: rl->bg[1].bgcnt = value; break;
            case 0x0Cu: rl->bg[2].bgcnt = value; break;
            case 0x0Eu: rl->bg[3].bgcnt = value; break;
            case 0x10u: rl->bg[0].hofs = value; break;
            case 0x12u: rl->bg[0].vofs = value; break;
            case 0x14u: rl->bg[1].hofs = value; break;
            case 0x16u: rl->bg[1].vofs = value; break;
            case 0x18u: rl->bg[2].hofs = value; break;
            case 0x1Au: rl->bg[2].vofs = value; break;
            case 0x1Cu: rl->bg[3].hofs = value; break;
            case 0x1Eu: rl->bg[3].vofs = value; break;
            case 0x50u: rl->bldcnt = value; break;
            case 0x52u: rl->bldalpha = value; break;
            case 0x54u: rl->bldy = value; break;
            default: break;
        }
    }
    if (ops->io_write16 != 0) {
        ops->io_write16(ops->user_ctx, reg_off, value);
    }
}

/* ---- Boot / Interrupts / Main Loop ---- */

/*
 * @va 0x02000258
 * @status AB_PASS
 * EU IntrDummy: empty interrupt handler stub.
 */
void tcg_v2_intr_dummy(void) {
}

/*
 * @va 0x020001DC
 * @status AB_PASS
 * EU InitInterrupts: clears interrupt callback slots to IntrDummy and enables
 * VBlank interrupt dispatch (REG_IE=0x2001, REG_DISPSTAT=0x0008, REG_IME=1).
 */
void tcg_v2_init_interrupts(TcgCoreState *core) {
    core->vblank_cb_va = TCG_VA_INTR_DUMMY;
    core->hooks.on_vblank = 0;
    core_io_write16(core, 0x200u, 0x2001u); /* REG_IE */
    core_io_write16(core, 0x004u, 0x0008u); /* REG_DISPSTAT */
    core_io_write16(core, 0x208u, 0x0001u); /* REG_IME */
}

/*
 * @va 0x02000240
 * @status AB_PASS
 * EU SetVBlankCallback: sets gIntrTable[1], substituting IntrDummy (0x02000259)
 * when cb_va == 0.
 */
void tcg_v2_set_vblank_callback(TcgCoreState *core, u32 cb_va) {
    if (cb_va == 0ul) {
        cb_va = TCG_VA_INTR_DUMMY;
    }
    core->vblank_cb_va = cb_va;
}

/*
 * Default VBlank callback (EU internal helper 0x0200153C).
 * Clears gMain.frame_done_flag after VBlank sound sync.
 */
void tcg_v2_default_vblank_cb(TcgCoreState *core) {
    core->main.frame_done_flag = 0u;
}

static void set_on_vblank_hook(TcgScreenHooks *h, TcgMainCallbackFn fn) {
    h->on_vblank = fn;
}

/*
 * @va 0x02001528
 * @status AB_PASS
 * EU AudioAndVBlankInit: initializes m4a audio and registers default VBlank cb.
 */
void tcg_v2_audio_and_vblank_init(TcgCoreState *core) {
    m4aSoundInit();
    tcg_v2_set_vblank_callback(core, TCG_VA_VBLANK_DEFAULT);
    set_on_vblank_hook(&core->hooks, tcg_v2_default_vblank_cb);
}

/*
 * @va 0x02000138
 * @status AB_PASS
 * EU GameInit: reads TinyChaoGardenConfig via tcg_host_config(), clamps
 * language (> 4 -> 1 EN), seeds RNG, initializes interrupts, loads save,
 * initializes input, audio, minigame slots, and clears main loop counters.
 * JoyBusInit (0x02000494) is compiled out per Q9.
 */
void tcg_v2_game_init(TcgCoreState *core) {
    TcgHostConfig cfg;

    tcg_host_config(&cfg);
    if (cfg.lang <= 4ul) {
        core->main.language = (u8)cfg.lang;
    } else {
        core->main.language = 1u;
    }

    tcg_v2_rng_seed(&core->rng_state, cfg.seed);
    tcg_v2_init_interrupts(core);
    tcg_v2_load_game_state(core, cfg.score);
    tcg_v2_init_key_input(&core->input);
    tcg_v2_audio_and_vblank_init(core);

    if (core->hooks.on_matching_init != 0) {
        core->hooks.on_matching_init(core);
    }
    if (core->hooks.on_rps_init != 0) {
        core->hooks.on_rps_init(core);
    }

    core->main.state_flags = 0u;
    core->main.fade_counter = 0u;
    core->main.frame_counter = 0ul;
    core->main.frame_done_flag = 0u;
    core->soft_reset_requested = 0u;
}

/*
 * @va 0x02000104
 * @status PORT_LIFT
 * EU AgbMain single-frame step: VBlank wait, ReadKeyInput (+ soft-reset),
 * invoke active mainCallback, m4aSoundMain, increment frameCounter, set
 * frameDoneFlag = 1.
 */
void tcg_v2_agb_main_step(TcgCoreState *core) {
    const TcgPlatformOps *ops;
    u16 raw_keys;

    ops = tcg_host_get_ops();
    ops->vblank_wait(ops->user_ctx);
    if (core->hooks.on_vblank != 0) {
        core->hooks.on_vblank(core);
    }

    raw_keys = ops->read_keyinput(ops->user_ctx);
    if (tcg_v2_read_key_input(&core->input, raw_keys,
                              core->main.state_flags, core->ngpc_mode) != 0u) {
        m4aMPlayAllStop();
        m4aSoundMain();
        ops->vblank_wait(ops->user_ctx);
        m4aSoundVSyncOff();
        ops->soft_reset(ops->user_ctx, 0x20u);
        return;
    }

    if (core->main.main_cb != 0) {
        core->main.main_cb(core);
    }

    m4aSoundMain();
    core->main.frame_counter = (core->main.frame_counter + 1ul) & 0xFFFFFFFFul;
    core->main.frame_done_flag = 1u;
}

/*
 * Setter helper so NgpCraft TLCS-900 codegen does not self-clobber XIZ when
 * assigning a function symbol into TcgCoreState.main.main_cb (offset > 0x7F).
 */
static void set_main_cb(TcgMainState *m, TcgMainCallbackFn fn) {
    m->main_cb = fn;
}

/*
 * @va 0x02000104
 * @status PORT_LIFT
 * EU AgbMain entry: runs GameInit, sets mainCallback = GardenInit, and ticks
 * until a soft-reset is requested.
 */
void tcg_v2_agb_main(TcgCoreState *core) {
    tcg_v2_game_init(core);
    set_main_cb(&core->main, tcg_v2_garden_init);
    core->main.main_cb_va = TCG_VA_GARDEN_INIT;
    while (core->soft_reset_requested == 0u) {
        tcg_v2_agb_main_step(core);
    }
}

/* ---- Garden Init, VRAM Load, Frame Tick, Fades, Hatch Init ---- */

/*
 * @va 0x020018D8
 * @status AB_PASS
 * EU GardenLoadVram: applies garden IO/fade register pairs and delegates
 * backend tile/palette upload to registered w7/w3a hook when present.
 */
void tcg_v2_garden_load_vram(TcgCoreState *core) {
    tcg_v2_io_reg_apply_pairs(k_eu_io_garden_init, 13u, core_io_write16, core);
    tcg_v2_io_reg_apply_pairs(k_eu_io_fade_black_init, 3u, core_io_write16, core);
    if (core->hooks.on_garden_load_vram != 0) {
        core->hooks.on_garden_load_vram(core);
    }
}

static void garden_set_fn_va(const TcgGardenInitCtx *ctx, const TcgTask *t, u32 va) {
    if (ctx != 0 && ctx->task_fn_vas != 0 && t != 0 && t->self_idx < TCG_TASK_POOL_SIZE) {
        ctx->task_fn_vas[t->self_idx] = va;
    }
}

/*
 * @va 0x02001550
 * @status AB_PASS
 * EU GardenInit: initializes garden VRAM/BG tilemaps, clears tilemap queue
 * and palette dirty flags, resets 70-slot task system, spawns all garden
 * tasks in EU order, queues DISPCNT = 0x1F40, starts MUS_GARDEN, sets
 * state_flags = 1 and main_cb = GardenFrameTick.
 */
void tcg_v2_garden_init_ex(
    TcgCoreState *core,
    TcgOamEntry *oam_shadow,
    const TcgGardenInitCtx *ctx
) {
    TcgTask *t;
    u8 i;

    tcg_v2_garden_load_vram(core);
    tcg_v2_tilemap_queue_reset(core);

    if (ctx != 0) {
        if (ctx->vram_bg_base != 0) {
            u16 k;
            for (k = 0u; k < 0x1000u; ++k) {
                ctx->vram_bg_base[k] = 0u;
            }
        }
        if (ctx->tilemap_buf != 0 && ctx->sidebar_lz77_src != 0 && ctx->lz77_uncomp != 0) {
            ctx->lz77_uncomp(ctx->sidebar_lz77_src, (u8 *)ctx->tilemap_buf);
            if (ctx->vram_bg_base != 0) {
                const u16 *sb_src = (core->main.language == 0u)
                                        ? ctx->tilemap_buf
                                        : (ctx->tilemap_buf + 0xB4u);
                tcg_v2_tilemap_blit_rect(sb_src, ctx->vram_bg_base + 0x800u, 9u, 20u, 0x00E0u);
            }
        }
        if (ctx->garden_bg_tiles != 0 && ctx->vram_bg_base != 0) {
            tcg_v2_tilemap_blit_rect(ctx->garden_bg_tiles, ctx->vram_bg_base + 0xC00u, 22u, 20u, 0x0200u);
        }
    }

    core->pal_req.egg_loaded = 0u;
    core->pal_req.chao_loaded = 0u;
    core->pal_req.egg_dirty = 0u;
    core->pal_req.chao_dirty = 0u;

    tcg_v2_task_system_init(core, oam_shadow);

    if (ctx != 0 && ctx->task_fn_vas != 0) {
        ctx->task_fn_vas[0] = TCG_VA_TASK_DRAW_INIT;
        ctx->task_fn_vas[1] = TCG_VA_TASK_NULL;
    }

    if (ctx != 0) {
        /* EU spawn order matching sa1eu_tcg.gba 0x020015DE..0x02001718 */
        t = tcg_v2_task_create(core, 0, &core->tasks[1], 1u);
        garden_set_fn_va(ctx, t, 0x02003051ul);

        core->garden.tree_count = 0u;
        for (i = 0u; i < 16u; ++i) {
            if (core->save_sector[0x37u + (u16)i * 2u] != 0u) {
                t = tcg_v2_task_create(core, 0, &core->tasks[1], 1u);
                if (t != 0) {
                    garden_set_fn_va(ctx, t, 0x020031E9ul);
                    t->param_a = i;
                }
                core->garden.tree_count = (u8)(core->garden.tree_count + 1u);
            }
        }

        core->garden.chao_present = (s8)core->save_sector[TCG_SAV_OFF_CHAO_STATE];

        t = tcg_v2_task_create(core, 0, &core->tasks[0], 0u);
        if (t != 0) {
            garden_set_fn_va(ctx, t, 0x020060B5ul);
            t->param_a = 1u;
        }
        t = tcg_v2_task_create(core, 0, &core->tasks[0], 0u);
        if (t != 0) {
            garden_set_fn_va(ctx, t, 0x020060B5ul);
            t->param_a = 0u;
        }

        core->garden.chao_hatch_timer = 0u;

        t = tcg_v2_task_create(core, 0, &core->tasks[0], 0u);
        if (t != 0) {
            garden_set_fn_va(ctx, t, 0x02003E25ul);
            if (ctx->out_chao_task_idx != 0) {
                *ctx->out_chao_task_idx = t->self_idx;
            }
        }

        t = tcg_v2_task_create(core, 0, &core->tasks[0], 0u);
        garden_set_fn_va(ctx, t, 0x02002531ul);

        for (i = 0u; i < 3u; ++i) {
            if (core->save_sector[0x31u + (u16)i * 2u] != 0u) {
                t = tcg_v2_task_create(core, 0, &core->tasks[0], 0u);
                if (t != 0) {
                    garden_set_fn_va(ctx, t, 0x0200723Dul);
                    t->param_a = i;
                }
            }
        }

        core->garden.fruit_count = 0u;
        for (i = 0u; i < 8u; ++i) {
            u8 fid = core->save_sector[TCG_SAV_OFF_FRUITS + i];
            if (fid != 0xFFu) {
                t = tcg_v2_task_create(core, 0, &core->tasks[0], 0u);
                if (t != 0) {
                    garden_set_fn_va(ctx, t, 0x02007129ul);
                    t->work0 = i;
                    t->param_a = fid;
                }
                core->garden.fruit_count = (u8)(core->garden.fruit_count + 1u);
            }
        }

        core->garden.shop_rare_item = (s8)-1;
        if (core->save_sector[TCG_SAV_OFF_EGG_STATE] != 0xFFu) {
            t = tcg_v2_task_create(core, 0, &core->tasks[0], 0u);
            if (t != 0) {
                garden_set_fn_va(ctx, t, 0x02003A49ul);
                t->param_a = core->save_sector[TCG_SAV_OFF_EGG_STATE];
            }
        }

        t = tcg_v2_task_create(core, 0, &core->tasks[0], 0u);
        garden_set_fn_va(ctx, t, 0x02006115ul);

        t = tcg_v2_task_create(core, 0, &core->tasks[0], 0u);
        if (t != 0) {
            garden_set_fn_va(ctx, t, 0x02003365ul);
            if (ctx->out_hand_task_idx != 0) {
                *ctx->out_hand_task_idx = t->self_idx;
            }
        }

        t = tcg_v2_task_create(core, 0, &core->tasks[0], 0u);
        garden_set_fn_va(ctx, t, 0x02001DBDul);

        t = tcg_v2_task_create(core, 0, &core->tasks[0], 0u);
        garden_set_fn_va(ctx, t, 0x02002AB5ul);

        t = tcg_v2_task_create(core, tcg_v2_fade_in_black_task, &core->tasks[0], 0u);
        if (t != 0) {
            garden_set_fn_va(ctx, t, TCG_VA_TASK_FADE_IN_BLK);
            t->param_a = 0x10u;
        }
    } else {
        core->garden.tree_count = 0u;
        core->garden.chao_present = (s8)core->save_sector[TCG_SAV_OFF_CHAO_STATE];
        core->garden.chao_hatch_timer = 0u;
        core->garden.fruit_count = 0u;
        core->garden.shop_rare_item = (s8)-1;

        if (core->hooks.on_garden_spawn_tasks != 0) {
            core->hooks.on_garden_spawn_tasks(core);
        } else {
            t = tcg_v2_task_create(core, tcg_v2_fade_in_black_task, &core->tasks[0], 0u);
            if (t != 0) {
                t->param_a = 0x10u;
            }
        }
    }

    core->garden.cursor_lock = 0u;
    core->garden.dispcnt_shadow = 0x1F40u; /* 8000 = DISPCNT_OBJ_1D|BG0..3|OBJ */
    tcg_v2_io_queue_set_single(core, 0x00u, core->garden.dispcnt_shadow);
    m4aSongNumStart(TCG_MUS_GARDEN);
    core->main.state_flags = TCG_MAIN_FLAG_FADING;
    set_main_cb(&core->main, tcg_v2_garden_frame_tick);
    core->main.main_cb_va = TCG_VA_GARDEN_TICK;
}

void tcg_v2_garden_init(TcgCoreState *core) {
    tcg_v2_garden_init_ex(core, 0, 0);
}

/*
 * @va 0x020017D0
 * @status AB_PASS
 * EU GardenResumeFromRename: restores garden IO registers and white fade-in
 * after exiting the rename screen.
 */
void tcg_v2_garden_resume_from_rename_ex(
    TcgCoreState *core,
    u16 *opt_name_tiles7,
    u16 *opt_bg_name_dst
) {
    TcgTask *fade_task;
    u16 local_tiles[7];
    u16 *tiles;
    u8 i;

    tcg_v2_io_reg_apply_pairs(k_eu_io_garden_init, 13u, core_io_write16, core);
    tcg_v2_io_reg_apply_pairs(k_eu_io_fade_white_init, 3u, core_io_write16, core);

    tiles = (opt_name_tiles7 != 0) ? opt_name_tiles7 : local_tiles;
    for (i = 0u; i < 7u; ++i) {
        tiles[i] = (u16)(0x02AFu + (u16)core->save_sector[TCG_SAV_OFF_CHAO_NAME + i]);
    }
    if (opt_bg_name_dst != 0) {
        tcg_v2_tilemap_blit_rect(tiles, opt_bg_name_dst, 7u, 1u, 0xA000u);
    }

    fade_task = tcg_v2_task_create(core, tcg_v2_fade_in_white_task, &core->tasks[0], 0u);
    if (fade_task != 0) {
        fade_task->param_a = 0x10u;
    }

    core->garden.dispcnt_shadow = 0x1F40u;
    tcg_v2_io_queue_set_single(core, 0x00u, core->garden.dispcnt_shadow);
    core->main.state_flags = TCG_MAIN_FLAG_FADING;
    set_main_cb(&core->main, tcg_v2_garden_frame_tick);
    core->main.main_cb_va = TCG_VA_GARDEN_TICK;
}

void tcg_v2_garden_resume_from_rename(TcgCoreState *core) {
    tcg_v2_garden_resume_from_rename_ex(core, 0, 0);
}

/*
 * EU internal helper 0x02001870: GardenResumeFromMinigame.
 * Restores garden VRAM/IO, re-queues loaded Chao/Egg palettes, resets
 * shop_rare_item to -1, spawns FadeInFromBlackTask (0x10), restarts
 * MUS_GARDEN, and resumes GardenFrameTick without wiping active tasks.
 */
void tcg_v2_garden_resume_from_minigame(TcgCoreState *core) {
    TcgTask *fade_task;

    tcg_v2_garden_load_vram(core);
    core->pal_req.chao_dirty = core->pal_req.chao_loaded;
    core->pal_req.egg_dirty = core->pal_req.egg_loaded;
    core->garden.shop_rare_item = (s8)-1;

    fade_task = tcg_v2_task_create(core, tcg_v2_fade_in_black_task, &core->tasks[0], 0u);
    if (fade_task != 0) {
        fade_task->param_a = 0x10u;
    }

    core->garden.dispcnt_shadow = 0x1F40u;
    tcg_v2_io_queue_set_single(core, 0x00u, core->garden.dispcnt_shadow);
    m4aSongNumStart(TCG_MUS_GARDEN);
    core->main.state_flags = TCG_MAIN_FLAG_FADING;
    set_main_cb(&core->main, tcg_v2_garden_frame_tick);
    core->main.main_cb_va = TCG_VA_GARDEN_TICK;
}

/*
 * @va 0x020019E0
 * @status AB_PASS
 * EU GardenFrameTick: flushes deferred IO/OAM/tilemap/palette updates, resets
 * Y-sort, executes active tasks, runs Y-sort flush, and rebuilds virtual OAM.
 * JoyBusWatchdog (0x02000618) is compiled out per Q9.
 */
void tcg_v2_garden_frame_tick_ex(
    TcgCoreState *core,
    TcgOamEntry *oam_shadow,
    TcgOamEntry *oam_hw_dst,
    u8 *opt_buckets162
) {
    const TcgPlatformOps *ops = tcg_host_get_ops();

    if (oam_shadow == 0 && core->render_out != 0) {
        oam_shadow = core->render_out->oam;
    }

    tcg_v2_io_queue_flush(core, core_io_write16, core);
    if (oam_shadow != 0) {
        tcg_v2_oam_copy_to_hw(oam_shadow, oam_hw_dst, ops->oam_commit, ops->user_ctx);
    }
    tcg_v2_tilemap_queue_flush(core, 0, core);

    if (core->pal_req.chao_dirty != 0u) {
        core->pal_req.chao_dirty = 0u;
        core->pal_req.chao_loaded = 1u;
        if (core->pal_req.chao_idx > 13u) {
            if (ops->pal_write_obj != 0) {
                ops->pal_write_obj(ops->user_ctx, 0x000u, core->pal_req.custom_chao_pal);
            }
        } else {
            if (ops->pal_load_preset != 0) {
                ops->pal_load_preset(ops->user_ctx, 0x000u, 0u, core->pal_req.chao_idx);
            }
        }
    }
    if (core->pal_req.egg_dirty != 0u) {
        core->pal_req.egg_dirty = 0u;
        core->pal_req.egg_loaded = 1u;
        if (ops->pal_load_preset != 0) {
            ops->pal_load_preset(ops->user_ctx, 0x1C0u, 1u, core->pal_req.egg_idx);
        }
    }

    tcg_v2_ysort_reset(core, opt_buckets162);
    tcg_v2_tasks_run(core);
    tcg_v2_ysort_flush(core, opt_buckets162);
    tcg_v2_oam_build_from_draw_lists(core, oam_shadow);
}

void tcg_v2_garden_frame_tick(TcgCoreState *core) {
    tcg_v2_garden_frame_tick_ex(core, 0, 0, 0);
}

/*
 * @va 0x02001A78
 * @status AB_PASS
 * EU StartFadeOutToBlack: zeroes fadeCounter, switches mainCallback to
 * FadeOutAndReset, and immediately ticks the first fade step.
 */
void tcg_v2_start_fade_out_black(TcgCoreState *core) {
    core->main.fade_counter = 0u;
    set_main_cb(&core->main, tcg_v2_fade_out_and_reset);
    core->main.main_cb_va = TCG_VA_FADE_OUT_RESET;
    tcg_v2_fade_out_and_reset(core);
}

/*
 * @va 0x02001A94
 * @status AB_PASS
 * EU FadeOutAndReset: steps black brightness/alpha fade (1..16); on completion
 * triggers SoftReset(0x20) when next_cb_va == 0, else transitions mainCallback
 * to nextCallback.
 */
void tcg_v2_fade_out_and_reset(TcgCoreState *core) {
    const TcgPlatformOps *ops = tcg_host_get_ops();
    u16 cnt;
    u16 alpha;

    core_io_write16(core, 0x50u, 0x08BFu);
    cnt = (u16)(core->main.fade_counter + 1u);
    core->main.fade_counter = cnt;
    core_io_write16(core, 0x54u, cnt);

    alpha = (u16)((((16u - cnt) & 0xFEu) << 7) | cnt);
    core_io_write16(core, 0x52u, alpha);

    if ((s16)cnt > 15) {
        if (core->main.next_cb == 0 && core->main.next_cb_va == 0ul) {
            m4aMPlayAllStop();
            m4aSoundMain();
            ops->vblank_wait(ops->user_ctx);
            m4aSoundVSyncOff();
            ops->soft_reset(ops->user_ctx, 0x20u);
        } else {
            core->main.main_cb = core->main.next_cb;
            core->main.main_cb_va = core->main.next_cb_va;
        }
    }
}

/*
 * @va 0x02001B08
 * @status AB_PASS
 * EU StartFadeOutToWhite: zeroes fadeCounter, switches mainCallback to
 * FadeOutToWhite, and immediately ticks the first fade step.
 */
void tcg_v2_start_fade_out_white(TcgCoreState *core) {
    core->main.fade_counter = 0u;
    set_main_cb(&core->main, tcg_v2_fade_out_white);
    core->main.main_cb_va = TCG_VA_FADE_OUT_WHITE;
    tcg_v2_fade_out_white(core);
}

/*
 * @va 0x02001B24
 * @status AB_PASS
 * EU FadeOutToWhite: steps white brightness/alpha fade (1..16), then switches
 * mainCallback to nextCallback.
 */
void tcg_v2_fade_out_white(TcgCoreState *core) {
    u16 cnt;
    u16 alpha;

    core_io_write16(core, 0x50u, 0x08FFu);
    cnt = (u16)(core->main.fade_counter + 1u);
    core->main.fade_counter = cnt;
    core_io_write16(core, 0x54u, cnt);

    alpha = (u16)(((16u - cnt) & 0xFEu) << 7);
    core_io_write16(core, 0x52u, alpha);

    if ((s16)cnt > 15) {
        core->main.main_cb = core->main.next_cb;
        core->main.main_cb_va = core->main.next_cb_va;
    }
}

static void init_chao_grades_mode1(u32 *rng, u8 *grades) {
    u8 k;
    for (k = 0u; k < 5u; ++k) {
        s16 r = tcg_v2_rng_range(rng, 3u);
        grades[k] = (u8)(r + 1);
    }
}

static void init_chao_grades_mode2(u32 *rng, u8 *grades) {
    u8 k;
    u8 points;
    u8 done;
    for (k = 0u; k < 5u; ++k) {
        grades[k] = 0u;
    }
    points = 12u;
    done = 0u;
    while (done == 0u) {
        for (k = 0u; k < 5u; ++k) {
            u8 cur = grades[k];
            if (cur <= 4u) {
                u16 lim = (points > 4u) ? 6u : (u16)(points + 1u);
                s16 add = tcg_v2_rng_range(rng, lim);
                if ((s16)cur + add <= 5) {
                    grades[k] = (u8)((s16)cur + add);
                    points = (u8)((s16)points - add);
                    if (points == 0u) {
                        done = 1u;
                        break;
                    }
                }
            }
        }
    }
}

/*
 * @va 0x02001B70
 * @status AB_PASS
 * EU InitNewChaoFromEgg: initializes hatched Chao data in save_sector[0x6A..0x857],
 * rolls language-matched auto-name from EU 0x020189A2, sets mood/belly=100,
 * rolls Swim/Fly/Run/Power/Stamina grades via the 3-mode RNG distribution, and
 * sets initial stat levels to 1.
 */
void tcg_v2_init_new_chao_from_egg(TcgCoreState *core) {
    u16 i;
    u8 lang_is_en;
    s16 name_idx;
    s16 grade_mode;
    u8 *chao;

    chao = core->save_sector + TCG_SAV_OFF_CHAO_NAME;
    for (i = 0u; i < 0x7EEu; ++i) {
        chao[i] = 0u;
    }

    core->save_sector[TCG_SAV_OFF_CHAO_EGG_CLR] = core->save_sector[TCG_SAV_OFF_EGG_STATE];
    core->save_sector[0x69u] = 0u;
    core->save_sector[0x62u] = 0u;
    core->garden.chao_present = 0;
    core->save_sector[TCG_SAV_OFF_CHAO_STATE] = 0u;
    core->garden.chao_hatch_timer = 9u;

    lang_is_en = (core->main.language != 0u) ? 1u : 0u;
    name_idx = tcg_v2_rng_range(&core->rng_state, 10u);
    for (i = 0u; i < 7u; ++i) {
        core->save_sector[TCG_SAV_OFF_CHAO_NAME + i] =
            k_eu_chao_auto_names[(u8)(lang_is_en * 10u) + (u8)name_idx][i];
    }

    core->save_sector[TCG_SAV_OFF_CHAO_BELLY] = 100u;
    core->save_sector[TCG_SAV_OFF_CHAO_MOOD] = 100u;

    grade_mode = tcg_v2_rng_range(&core->rng_state, 3u);
    if (grade_mode == 0) {
        u8 pool[5];
        u8 k;
        for (k = 0u; k < 5u; ++k) {
            pool[k] = k;
        }
        for (k = 0u; k < 4u; ++k) {
            s16 r = tcg_v2_rng_range(&core->rng_state, (u16)(5u - k));
            s16 j;
            core->save_sector[TCG_SAV_OFF_CHAO_GRADES + k] = pool[r];
            for (j = r; j <= 3; ++j) {
                pool[j] = pool[j + 1];
            }
        }
        core->save_sector[TCG_SAV_OFF_CHAO_GRADES + 4u] = pool[0];
    } else if (grade_mode == 1) {
        init_chao_grades_mode1(&core->rng_state, core->save_sector + TCG_SAV_OFF_CHAO_GRADES);
    } else if (grade_mode == 2) {
        init_chao_grades_mode2(&core->rng_state, core->save_sector + TCG_SAV_OFF_CHAO_GRADES);
    }

    for (i = 0u; i < 3u; ++i) {
        core->save_sector[0x85u + i] = 0xFFu;
    }
    for (i = 0u; i < 8u; ++i) {
        core->save_sector[TCG_SAV_OFF_CHAO_LEVELS + i] = 1u;
    }
}

/*
 * @va 0x02001D10
 * @status AB_PASS
 * EU RollGardenWeedTimer: returns (RngRange(30) + 60) * 60 (3600..5340 frames).
 */
u32 tcg_v2_roll_garden_weed_timer(u32 *rng_state) {
    s32 secs;

    secs = (s32)tcg_v2_rng_range(rng_state, 30u) + 60;
    return (u32)(secs * 60);
}

/*
 * Fade-in from black task (EU internal helper 0x02001D2C).
 */
void tcg_v2_fade_in_black_task(TcgCoreState *core, TcgTask *task) {
    u8 val;
    u16 alpha;

    val = (u8)(task->param_a - 1u);
    task->param_a = val;
    tcg_v2_io_queue_push(core, 0x54u, (u16)val);
    alpha = (u16)((((16u - (u16)val) & 0xFEu) << 7) | (u16)val);
    tcg_v2_io_queue_push(core, 0x52u, alpha);
    if (task->param_a == 0u) {
        tcg_v2_task_destroy(core, task);
        core->main.state_flags = (u8)(core->main.state_flags & (u8)(~TCG_MAIN_FLAG_FADING));
    }
}

/*
 * @va 0x02001D74
 * @status AB_PASS
 * EU FadeInFromWhiteTask: decrements task->param_a, queues BLDY/BLDALPHA, and
 * destroys self + clears fading flag on reaching 0.
 */
void tcg_v2_fade_in_white_task(TcgCoreState *core, TcgTask *task) {
    u8 val;
    u16 alpha;

    val = (u8)(task->param_a - 1u);
    task->param_a = val;
    tcg_v2_io_queue_push(core, 0x54u, (u16)val);
    alpha = (u16)(((16u - (u16)val) & 0xFEu) << 7);
    tcg_v2_io_queue_push(core, 0x52u, alpha);
    if (task->param_a == 0u) {
        tcg_v2_task_destroy(core, task);
        core->main.state_flags = (u8)(core->main.state_flags & (u8)(~TCG_MAIN_FLAG_FADING));
    }
}

/* ---- Canonical logical-state export bridge ---- */

static void copy_bytes(u8 *dst, const u8 *src, u16 n) {
    u16 i;
    for (i = 0u; i < n; ++i) {
        dst[i] = src[i];
    }
}

void tcg_v2_export_logical_state(const TcgCoreState *core, TcgPortLogicalState *out) {
    const u8 *s = core->save_sector;

    out->main_callback = (unsigned long)core->main.main_cb_va;
    out->next_callback = (unsigned long)core->main.next_cb_va;
    out->frame_counter = (unsigned long)core->main.frame_counter;
    out->fade_counter = (unsigned short)core->main.fade_counter;
    out->frame_done_flag = (unsigned char)core->main.frame_done_flag;
    out->state_flags = (unsigned char)core->main.state_flags;
    out->language = (unsigned char)core->main.language;
    out->rng_state = (unsigned long)core->rng_state;
    out->save_slot = (unsigned char)core->save_slot;
    out->save_count = (unsigned long)core->save_count;
    out->rings = (unsigned long)core->rings;
    out->input_held = (unsigned short)core->input.held;
    out->input_prev_raw = (unsigned short)core->input.prev_raw;
    out->input_new = (unsigned short)core->input.new_pressed;
    out->input_repeat = (unsigned short)core->input.repeat;
    out->input_rep_timer = (unsigned char)core->input.rep_timer;

    out->save_checksum = (unsigned short)tcg_rd_u16_le(s + TCG_SAV_OFF_CHECKSUM);
    out->save_magic = (unsigned short)tcg_rd_u16_le(s + TCG_SAV_OFF_MAGIC);
    out->save_seq = (unsigned long)tcg_rd_u32_le(s + TCG_SAV_OFF_SAVE_COUNT);
    out->save_prev_score = (unsigned long)tcg_rd_u32_le(s + TCG_SAV_OFF_PREV_SCORE);
    out->save_unkC = (unsigned long)tcg_rd_u32_le(s + TCG_SAV_OFF_RINGS);
    out->save_unk10 = (unsigned long)tcg_rd_u32_le(s + TCG_SAV_OFF_WEED_TIMER);
    out->save_shop_special_timer = (unsigned long)tcg_rd_u32_le(s + TCG_SAV_OFF_SHOP_TIMER);
    out->save_rng_seed = (unsigned long)tcg_rd_u32_le(s + TCG_SAV_OFF_RNG_SEED);
    out->save_rare_egg_cycle = (unsigned char)s[TCG_SAV_OFF_RARE_CYCLE];
    out->save_chao_x = (unsigned char)s[TCG_SAV_OFF_CHAO_X];
    out->save_chao_y = (unsigned char)s[TCG_SAV_OFF_CHAO_Y];
    out->save_egg_x = (unsigned char)s[TCG_SAV_OFF_EGG_X];
    out->save_egg_y = (unsigned char)s[TCG_SAV_OFF_EGG_Y];
    copy_bytes(out->save_toys, s + TCG_SAV_OFF_TOYS, 6u);
    copy_bytes(out->save_trees, s + TCG_SAV_OFF_TREES, 32u);
    out->save_chao_state = (signed char)s[TCG_SAV_OFF_CHAO_STATE];
    out->save_egg_state = (signed char)s[TCG_SAV_OFF_EGG_STATE];
    copy_bytes(out->save_fruits, s + TCG_SAV_OFF_FRUITS, 8u);
    out->save_rings_be = (unsigned long)tcg_rd_u32_le(s + TCG_SAV_OFF_RINGS_BE);
    out->save_shop_rare_flag = (unsigned char)s[TCG_SAV_OFF_SHOP_RARE];
    copy_bytes(out->save_chao_name, s + TCG_SAV_OFF_CHAO_NAME, 7u);
    out->save_chao_mood = (unsigned char)s[TCG_SAV_OFF_CHAO_MOOD];
    out->save_chao_belly = (unsigned char)s[TCG_SAV_OFF_CHAO_BELLY];
    copy_bytes(out->save_chao_exp, s + TCG_SAV_OFF_CHAO_EXP, 5u);
    copy_bytes(out->save_chao_grades, s + TCG_SAV_OFF_CHAO_GRADES, 5u);
    copy_bytes(out->save_chao_levels, s + TCG_SAV_OFF_CHAO_LEVELS, 5u);
    copy_bytes(out->save_chao_points_be, s + TCG_SAV_OFF_CHAO_PTS_BE, 10u);
    out->save_chao_age_frames = (unsigned long)tcg_rd_u32_le(s + TCG_SAV_OFF_CHAO_AGE);
    out->save_chao_type = (unsigned char)s[TCG_SAV_OFF_CHAO_TYPE];
    out->save_chao_garden = (unsigned char)s[TCG_SAV_OFF_CHAO_GARDEN];
    copy_bytes(out->save_chao_happiness_be, s + TCG_SAV_OFF_CHAO_HAP_BE, 2u);
    copy_bytes(out->save_chao_lifespan_be, s + TCG_SAV_OFF_CHAO_LIFE_BE, 4u);
    copy_bytes(out->save_chao_run_power_be, s + TCG_SAV_OFF_CHAO_RP_BE, 4u);
    copy_bytes(out->save_chao_swim_fly_be, s + TCG_SAV_OFF_CHAO_SF_BE, 4u);
    copy_bytes(out->save_chao_alignment_be, s + TCG_SAV_OFF_CHAO_ALN_BE, 4u);
    copy_bytes(out->save_chao_magnitude_be, s + TCG_SAV_OFF_CHAO_MAG_BE, 4u);
    out->save_chao_color = (unsigned char)s[TCG_SAV_OFF_CHAO_COLOR];
    out->save_chao_monotone = (unsigned char)s[TCG_SAV_OFF_CHAO_MONO];
    out->save_chao_jewel = (unsigned char)s[TCG_SAV_OFF_CHAO_JEWEL];
    out->save_chao_shiny = (unsigned char)s[TCG_SAV_OFF_CHAO_SHINY];

    out->garden_cursor_lock = (unsigned char)core->garden.cursor_lock;
    out->garden_shop_boundary_x = (signed char)core->garden.shop_boundary_x;
    out->garden_autosave_timer = (unsigned short)core->garden.dispcnt_shadow;
    out->garden_action_active = (unsigned char)core->garden.action_active;
    out->garden_chao_present = (signed char)core->garden.chao_present;
    out->garden_shop_rare_item = (signed char)core->garden.shop_rare_item;
    out->garden_fruit_count = (unsigned char)core->garden.fruit_count;
    out->garden_tree_count = (unsigned char)core->garden.tree_count;
    out->garden_sort_count = (unsigned char)core->garden.active_sort_count;
    copy_bytes(out->rename_buffer, core->garden.rename_buffer, 7u);
    out->mg_pause_state = (unsigned char)core->garden.mg_pause_state;
    out->mg_pause_cursor = (unsigned char)core->garden.mg_pause_cursor;
    out->mg_intro_phase = (unsigned char)core->garden.mg_intro_phase;
    out->mg_match_phase = (unsigned char)core->garden.mg_match_phase;
    out->mg_match_substate = (unsigned char)core->garden.mg_match_substate;
    out->mg_rps_cursor_idx = (signed char)core->garden.mg_rps_cursor_idx;
    out->mg_rps_cursor_x = (unsigned char)core->garden.mg_rps_cursor_x;
    out->mg_rps_phase = (unsigned char)core->garden.mg_rps_phase;
    out->mg_rps_round = (unsigned char)core->garden.mg_rps_round;
    out->mg_rps_state = (unsigned long)core->garden.mg_rps_state;
}

void tcg_v2_serialize_logical_state(const TcgCoreState *core, u8 out_buf[221]) {
    TcgPortLogicalState ls;
    tcg_v2_export_logical_state(core, &ls);
    tcg_fields_serialize_port(&ls, out_buf);
}
