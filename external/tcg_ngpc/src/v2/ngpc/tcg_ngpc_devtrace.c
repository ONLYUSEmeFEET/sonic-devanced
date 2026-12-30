/*
 * tcg_ngpc_devtrace.c - Canonical per-frame trace digest and NGPC on-device
 * trace/soak runner (writes TCGDT v1 to 0x240000..0x277FFF).
 *
 * Zero static trace buffers in BSS (all snapshot packing uses stack buffers).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 */
#include "tcg_ngpc_devtrace.h"
#include "../tcg_host.h"
#include "../tcg_main.h"

void tcg_trace_chain_init(TcgTraceChainHash *h) {
    if (h == 0) {
        return;
    }
    h->h_fnv = 2166136261ul;
    h->h_mix = 0x9E3779B9ul;
}

u16 tcg_trace_crc16_buf(const u8 *buf, u16 len) {
    u16 crc = 0xFFFFu;
    u16 i;
    u8 bit;

    for (i = 0u; i < len; ++i) {
        crc = (u16)(crc ^ (u16)buf[i]);
        for (bit = 0u; bit < 8u; ++bit) {
            if ((crc & 1u) != 0u) {
                crc = (u16)((crc >> 1) ^ 0x8408u);
            } else {
                crc = (u16)(crc >> 1);
            }
        }
    }
    return (u16)((~crc) & 0xFFFFu);
}

static u32 fnv1a_byte(u32 h, u8 b) {
    h = (u32)(h ^ (u32)b);
    h = (u32)(h * 16777619ul);
    return h;
}

static u32 mix_byte(u32 m, u8 b) {
    m = (u32)((m << 5) + m + (u32)b + 1ul);
    m = (u32)(m ^ (m >> 13));
    return m;
}

void tcg_trace_chain_step(
    TcgTraceChainHash *h,
    u32 frame,
    u16 buttons,
    const u8 *state221
) {
    u32 fnv;
    u32 mix;
    u16 i;

    if (h == 0 || state221 == 0) {
        return;
    }

    fnv = h->h_fnv;
    mix = h->h_mix;

    fnv = fnv1a_byte(fnv, (u8)(frame & 0xFFul));
    fnv = fnv1a_byte(fnv, (u8)((frame >> 8) & 0xFFul));
    fnv = fnv1a_byte(fnv, (u8)((frame >> 16) & 0xFFul));
    fnv = fnv1a_byte(fnv, (u8)((frame >> 24) & 0xFFul));
    fnv = fnv1a_byte(fnv, (u8)(buttons & 0xFFu));
    fnv = fnv1a_byte(fnv, (u8)((buttons >> 8) & 0xFFu));

    mix = mix_byte(mix, (u8)(frame & 0xFFul));
    mix = mix_byte(mix, (u8)((frame >> 8) & 0xFFul));
    mix = mix_byte(mix, (u8)(buttons & 0xFFu));
    mix = mix_byte(mix, (u8)((buttons >> 8) & 0xFFu));

    for (i = 0u; i < 221u; ++i) {
        u8 v = state221[i];
        fnv = fnv1a_byte(fnv, v);
        mix = mix_byte(mix, v);
    }

    h->h_fnv = fnv;
    h->h_mix = mix;
}

#ifdef TCG_DEVTRACE

#include "../../hw/ngpc_regs.h"
#include "../../../build/devtrace/gen_devtrace_script.h"

extern void tcg_ngpc_flash_program_bytes_asm(u32 abs_addr, const void *src, u16 len);

static void dt_zero_core(TcgCoreState *core) {
    u8 *p = (u8 *)core;
    u16 i;
    u16 sz = (u16)sizeof(TcgCoreState);
    for (i = 0u; i < sz; ++i) {
        p[i] = 0u;
    }
}

static u16 dt_buttons_for_frame(u16 seg_off, u16 seg_count, u32 frame) {
    u16 mask = 0u;
    u16 i;
    for (i = 0u; i < seg_count; ++i) {
        const TcgDevtraceSeg *seg = &g_tcg_dt_segs[seg_off + i];
        if (frame >= seg->start_frame && frame <= seg->end_frame) {
            mask = (u16)(mask | seg->buttons);
        }
    }
    return mask;
}

static u8 dt_should_snap(u32 frame, u32 total_frames, u8 mode_stride) {
    if (frame == 0ul || (frame + 1ul) == total_frames) {
        return 1u;
    }
    if (frame == 119ul || frame == 3599ul) {
        return 1u;
    }
    if (mode_stride == 1u) {
        return 1u;
    }
    if (mode_stride > 1u && (frame % (u32)mode_stride) == 0ul) {
        return 1u;
    }
    return 0u;
}

static u32 s_dt_cursor;

static u8 dt_write_flash(const u8 *src, u16 len) {
    u32 abs_addr = TCG_DEVTRACE_FLASH_BASE + s_dt_cursor;
    if ((abs_addr + (u32)len) > TCG_DEVTRACE_FLASH_LIMIT) {
        return 0u;
    }
    tcg_ngpc_flash_program_bytes_asm(abs_addr, src, len);
    s_dt_cursor = (u32)(s_dt_cursor + (u32)len);
    return 1u;
}

static u8 dt_pack_and_write_snap(
    u32 frame,
    u16 buttons,
    const u8 *state221
) {
    u8 rec[TCG_DEVTRACE_SNAP_BYTES];
    u16 crc;
    u16 i;

    crc = tcg_trace_crc16_buf(state221, 221u);
    tcg_wr_u32_le(rec + 0u, frame);
    tcg_wr_u16_le(rec + 4u, buttons);
    tcg_wr_u16_le(rec + 6u, crc);
    for (i = 0u; i < 221u; ++i) {
        rec[8u + i] = state221[i];
    }
    rec[229u] = 0u;
    rec[230u] = 0u;
    rec[231u] = 0u;
    return dt_write_flash(rec, TCG_DEVTRACE_SNAP_BYTES);
}

static u8 dt_run_case(
    u16 case_idx,
    TcgCoreState *core,
    TcgNgpcWorld *world,
    TcgNgpcCamera *cam,
    TcgNgpcInputCtx *in_ctx,
    TcgNgpcK2geState *k2ge
) {
    const TcgDevtraceCase *sc = &g_tcg_dt_cases[case_idx];
    TcgTraceChainHash ch;
    u8 state_buf[221];
    u8 dir_entry[TCG_DEVTRACE_DIR_ENTRY_B];
    u32 start_off = s_dt_cursor;
    u32 snaps = 0ul;
    u32 golden_120 = 0ul;
    u32 golden_3600 = 0ul;
    u32 fr;
    u16 i;

    dt_zero_core(core);
    core->ngpc_mode = 1u; /* Exercise real standalone NGPC save/input path */
    tcg_host_set_config_override(sc->rings, sc->lang, sc->seed);
    tcg_ngpc_input_init(in_ctx);
    tcg_ngpc_camera_init(cam);
    tcg_ngpc_k2ge_init(k2ge);
    tcg_ngpc_world_init(world, core, in_ctx, k2ge);
    tcg_v2_game_init(core);
    core->main.main_cb = tcg_v2_garden_init;
    core->main.main_cb_va = TCG_VA_GARDEN_INIT;

    tcg_trace_chain_init(&ch);

    for (fr = 0ul; fr < sc->frames; ++fr) {
        u16 btns = dt_buttons_for_frame(sc->seg_off, sc->seg_count, fr);
        s16 fx = 88;
        s16 fy = 80;
        u8 mode = TCG_CAM_MODE_GARDEN;

        if ((fr & 15ul) == 0ul) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
        }

        tcg_ngpc_input_set_override(in_ctx, btns);
        tcg_ngpc_world_sync_screen(world, core);
        tcg_v2_agb_main_step(core);
        tcg_ngpc_world_sync_screen(world, core);
        tcg_ngpc_world_get_camera_focus(world, core, &fx, &fy, &mode);
        tcg_ngpc_camera_update(cam, fx, fy, mode, core->garden.shop_boundary_x);

        if (core->main.frame_counter == 120ul || core->main.frame_counter == 3600ul) {
            tcg_ngpc_k2ge_render_frame(
                k2ge, core, cam,
                tcg_ngpc_world_opt_is_open(world),
                tcg_ngpc_world_opt_cursor(world)
            );
            if (core->main.frame_counter == 120ul) {
                golden_120 = k2ge->frame_render_hash;
            } else {
                golden_3600 = k2ge->frame_render_hash;
            }
        }

        tcg_v2_serialize_logical_state(core, state_buf);
        tcg_trace_chain_step(&ch, fr, btns, state_buf);

        if (dt_should_snap(fr, sc->frames, sc->snap_stride) != 0u) {
            if (!dt_pack_and_write_snap(fr, btns, state_buf)) {
                return 0u;
            }
            snaps = (u32)(snaps + 1ul);
        }
    }

    tcg_ngpc_input_clear_override(in_ctx);
    tcg_host_clear_config_override();

    for (i = 0u; i < TCG_DEVTRACE_DIR_ENTRY_B; ++i) {
        dir_entry[i] = 0u;
    }
    tcg_wr_u32_le(dir_entry + 0u, (u32)sc->case_id);
    tcg_wr_u32_le(dir_entry + 4u, sc->frames);
    tcg_wr_u32_le(dir_entry + 8u, start_off);
    tcg_wr_u32_le(dir_entry + 12u, snaps);
    tcg_wr_u32_le(dir_entry + 16u, ch.h_fnv);
    tcg_wr_u32_le(dir_entry + 20u, ch.h_mix);
    tcg_wr_u32_le(dir_entry + 24u, golden_120);
    tcg_wr_u32_le(dir_entry + 28u, golden_3600);

    tcg_ngpc_flash_program_bytes_asm(
        TCG_DEVTRACE_FLASH_BASE + TCG_DEVTRACE_HDR_BYTES +
            ((u32)case_idx * (u32)TCG_DEVTRACE_DIR_ENTRY_B),
        dir_entry,
        TCG_DEVTRACE_DIR_ENTRY_B
    );
    return 1u;
}

static u8 dt_run_soak(
    TcgCoreState *core,
    TcgNgpcWorld *world,
    TcgNgpcCamera *cam,
    TcgNgpcInputCtx *in_ctx,
    TcgNgpcK2geState *k2ge,
    TcgNgpcPacer *pacer,
    volatile u32 *vblank_counter,
    u32 soak_frames
) {
    u32 done = 0ul;
    u8 do_render;

    if (soak_frames == 0ul) {
        return 1u;
    }

    dt_zero_core(core);
    core->ngpc_mode = 1u;
    tcg_host_set_config_override(0ul, 1ul, 0x12345678ul);
    tcg_ngpc_input_init(in_ctx);
    tcg_ngpc_camera_init(cam);
    tcg_ngpc_k2ge_init(k2ge);
    tcg_ngpc_world_init(world, core, in_ctx, k2ge);
    tcg_v2_game_init(core);
    core->main.main_cb = tcg_v2_garden_init;
    core->main.main_cb_va = TCG_VA_GARDEN_INIT;
    /* Execute one-time Garden VRAM upload & initial fade setup before steady-state pacer */
    tcg_ngpc_input_set_override(in_ctx, 0u);
    tcg_ngpc_world_sync_screen(world, core);
    tcg_v2_agb_main_step(core);
    tcg_ngpc_world_sync_screen(world, core);

    tcg_ngpc_pacer_init(pacer, *vblank_counter);

    while (done < soak_frames) {
        u32 cur_vb = *vblank_counter;
        HW_WATCHDOG = WATCHDOG_CLEAR;
        if (cur_vb == pacer->last_vblank) {
            continue;
        }
        (void)tcg_ngpc_pacer_latch(pacer, cur_vb);
        while (done < soak_frames && tcg_ngpc_pacer_consume(pacer, &do_render) != 0u) {
            s16 fx = 88;
            s16 fy = 80;
            u8 mode = TCG_CAM_MODE_GARDEN;

            tcg_ngpc_input_set_override(in_ctx, 0u);
            tcg_ngpc_world_sync_screen(world, core);
            tcg_v2_agb_main_step(core);
            tcg_ngpc_world_sync_screen(world, core);
            tcg_ngpc_world_get_camera_focus(world, core, &fx, &fy, &mode);
            tcg_ngpc_camera_update(cam, fx, fy, mode, core->garden.shop_boundary_x);
            if (do_render != 0u) {
                tcg_ngpc_k2ge_render_frame(
                    k2ge, core, cam,
                    tcg_ngpc_world_opt_is_open(world),
                    tcg_ngpc_world_opt_cursor(world)
                );
                tcg_ngpc_pacer_record_scanline(pacer, HW_RAS_V);
            }
            done = (u32)(done + 1ul);
        }
    }

    tcg_ngpc_input_clear_override(in_ctx);
    tcg_host_clear_config_override();
    return (pacer->dropped_sim_ticks == 0ul) ? 1u : 0u;
}

u8 tcg_ngpc_devtrace_run(
    TcgCoreState *core,
    TcgNgpcWorld *world,
    TcgNgpcCamera *cam,
    TcgNgpcInputCtx *in_ctx,
    TcgNgpcK2geState *k2ge,
    TcgNgpcPacer *pacer,
    volatile u32 *vblank_counter
) {
    u16 ci;
    u8 ok = 1u;
    u8 hdr[TCG_DEVTRACE_HDR_BYTES];

    s_dt_cursor = TCG_DEVTRACE_DATA_OFF;
    tcg_ngpc_pacer_init(pacer, *vblank_counter);

    for (ci = 0u; ci < (u16)TCG_DEVTRACE_CASE_COUNT && ci < (u16)TCG_DEVTRACE_MAX_CASES; ++ci) {
        if (!dt_run_case(ci, core, world, cam, in_ctx, k2ge)) {
            ok = 0u;
            break;
        }
    }

    if (ok != 0u && TCG_DEVTRACE_SOAK_FRAMES > 0ul) {
        if (!dt_run_soak(core, world, cam, in_ctx, k2ge, pacer, vblank_counter, TCG_DEVTRACE_SOAK_FRAMES)) {
            ok = 0u;
        }
    }

    /* Commit container header LAST with magic 'T','C','G','D' and marker 'D','O','N','E' */
    hdr[0] = 0x54u; /* 'T' */
    hdr[1] = 0x43u; /* 'C' */
    hdr[2] = 0x47u; /* 'G' */
    hdr[3] = 0x44u; /* 'D' */
    tcg_wr_u16_le(hdr + 4u, 1u);
    tcg_wr_u16_le(hdr + 6u, (u16)TCG_DEVTRACE_CASE_COUNT);
    tcg_wr_u32_le(hdr + 8u, s_dt_cursor);
    tcg_wr_u32_le(hdr + 12u, (u32)TCG_DEVTRACE_SOAK_FRAMES);
    tcg_wr_u32_le(hdr + 16u, pacer->dropped_sim_ticks);
    tcg_wr_u32_le(hdr + 20u, pacer->skipped_renders);
    tcg_wr_u16_le(hdr + 24u, (u16)pacer->max_scanline);
    tcg_wr_u16_le(hdr + 26u, (u16)pacer->max_backlog);
    hdr[28] = (ok != 0u) ? 0x44u : 0x46u; /* 'D' or 'F' */
    hdr[29] = (ok != 0u) ? 0x4Fu : 0x41u; /* 'O' or 'A' */
    hdr[30] = (ok != 0u) ? 0x4Eu : 0x49u; /* 'N' or 'I' */
    hdr[31] = (ok != 0u) ? 0x45u : 0x4Cu; /* 'E' or 'L' */

    tcg_ngpc_flash_program_bytes_asm(TCG_DEVTRACE_FLASH_BASE, hdr, TCG_DEVTRACE_HDR_BYTES);
    return ok;
}

#endif /* TCG_DEVTRACE */
