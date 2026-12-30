/*
 * tcg_goodbye.c - Lifted EU JoyBusTransferOverlayTask (passive non-JoyBus
 * path, with ISR JoyBus branches isolated under #ifndef TCG_DISABLE_JOYBUS
 * per CHARTER Q9).
 *
 * Verified against build/oracle/sa1eu_tcg.gba (Ghidra EU sa1eu-tcg).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 * Zero C string literals in src/v2/.
 */
#include "tcg_goodbye.h"
#include "tcg_gfx_core.h"
#include "tcg_host.h"
#include "tcg_save_v2.h"
#include "tcg_task.h"

/*
 * @va 0x02002AE4
 * @status AB_PASS
 * EU JoyBusTransferOverlayTask: passive overlay task reacting only to
 * ISR-written JoyBus flags (compiled out under TCG_DISABLE_JOYBUS).
 * Always clears garden.action_active (0x030009BC) at end of tick and Y-sorts
 * transporter sprite when visible (y_int >= -0x2F).
 */
void tcg_v2_joybus_transfer_overlay_task(
    TcgCoreState *core,
    TcgTask *task,
    TcgJoyBusLinkState *link,
    const TcgJoyBusOverlayCtx *ctx
) {
    u8 flags;
    s16 cur_y;

    flags = core->main.state_flags;
    if ((flags & 0x93u) == 0u) {
#ifndef TCG_DISABLE_JOYBUS
        const TcgPlatformOps *ops = tcg_host_get_ops();
        u8 active = (link != 0) ? link->link_active : 0u;
        u8 xfer_type = (link != 0) ? link->transfer_type : 0u;
        u8 recv_st = (link != 0) ? link->recv_status : 0u;
        u8 send_st = (link != 0) ? link->send_status : 0u;
        u8 box_w;
        u8 box_h;
        u16 *bg1 = (ctx != 0) ? ctx->bg1_vram_base : 0;
        u16 *tbuf = (ctx != 0) ? ctx->tilemap_buf : 0;

        if (ops->io_write16 != 0) {
            ops->io_write16(ops->user_ctx, 0x208u, 0u);
            ops->io_write16(ops->user_ctx, 0x208u, 1u);
        }

        if (active != 0u) {
            if (task->work0 == 0u) {
                if ((flags & 0x40u) != 0u) {
                    if (xfer_type == 0u) {
                        if (task->work[1] == 0u) {
                            task->work[1] = 1u;
                            task->work[2] = 0u;
                            tcg_v2_msgbox_draw_system(
                                0x35u, core->main.language, &box_w, &box_h,
                                tbuf,
                                (ctx != 0) ? ctx->msg_lookup : 0,
                                (ctx != 0) ? ctx->msg_lookup_ctx : 0
                            );
                            tcg_v2_tilemap_queue_push(
                                core, tbuf,
                                (bg1 != 0)
                                    ? (bg1 + ((u32)(0x14u - (box_h & 0xFEu)) * 16u) +
                                       ((u32)(0x1Eu - (box_w & 0xFEu)) >> 1))
                                    : 0,
                                box_w, box_h, 0x5000u
                            );
                            tcg_v2_tilemap_queue_push(core, 0, bg1, 0xFFu, 0u, 0u);
                            tcg_v2_io_queue_push(core, 0u, core->garden.dispcnt_shadow);
                        }
                    } else if (task->work[2] == 0u) {
                        u32 row_off;
                        task->work[1] = 0u;
                        task->work[2] = 1u;
                        tcg_v2_msgbox_draw_frame(
                            0x38u, core->main.language, &box_w, &box_h,
                            tbuf,
                            (ctx != 0) ? ctx->msg_lookup : 0,
                            (ctx != 0) ? ctx->msg_lookup_ctx : 0
                        );
                        row_off = (u32)(0x14u - ((u8)(box_h + 6u) & 0xFEu));
                        tcg_v2_tilemap_queue_push(
                            core, tbuf,
                            (bg1 != 0)
                                ? (bg1 + row_off * 16u +
                                   ((u32)(0x1Eu - ((u8)(box_w - 1u) & 0xFEu)) >> 1))
                                : 0,
                            box_w, box_h, 0xD000u
                        );
                        tcg_v2_tilemap_queue_push(
                            core,
                            (ctx != 0) ? ctx->gc_icon_tiles : 0,
                            (bg1 != 0)
                                ? (bg1 + 0x0Fu + (((row_off >> 1) + (u32)box_h) * 32u))
                                : 0,
                            4u, 5u, 0xD1F1u
                        );
                        tcg_v2_tilemap_queue_push(core, 0, bg1, 0xFFu, 0u, 0u);
                        tcg_v2_io_queue_push(
                            core, 0u, (u16)(core->garden.dispcnt_shadow & 0xE2FFu)
                        );
                    }

                    if (ops->io_write16 != 0) {
                        ops->io_write16(ops->user_ctx, 0x208u, 0u);
                    }
                    if (link != 0 && link->send_status == 2u) {
                        link->send_status = 0u;
                    }
                    if (link != 0 && link->recv_status == 2u) {
                        u8 prev_chao_state = core->save_sector[TCG_SAV_OFF_CHAO_STATE];
                        u32 byte_len = (link->recv_len & 0x3FFFFFul);
                        u32 k;
                        if (link->recv_buf != 0) {
                            for (k = 0ul; k < byte_len && (TCG_SAV_OFF_CHAO_STATE + k) < TCG_SAVE_SECTOR_BYTES; ++k) {
                                core->save_sector[TCG_SAV_OFF_CHAO_STATE + k] = link->recv_buf[k];
                            }
                        }
                        link->recv_status = 0u;
                        if (ops->io_write16 != 0) {
                            ops->io_write16(ops->user_ctx, 0x208u, 1u);
                        }
                        core->save_sector[TCG_SAV_OFF_SHOP_RARE] = 0u;
                        core->rings = tcg_bswap32(
                            tcg_rd_u32_le(&core->save_sector[TCG_SAV_OFF_RINGS_BE])
                        );
                        if (prev_chao_state != 0u &&
                            core->save_sector[TCG_SAV_OFF_CHAO_STATE] == 0u) {
                            core->garden.chao_hatch_timer = 5u;
                            core->save_sector[TCG_SAV_OFF_CHAO_X] = 0x58u;
                            core->save_sector[TCG_SAV_OFF_CHAO_Y] = 0x68u;
                            tcg_wr_u32_le(&core->save_sector[TCG_SAV_OFF_CHAO_AGE], 0x00034BC0ul);
                        }
                        tcg_v2_save_game_state(core);
                    }
                    if (ops->io_write16 != 0) {
                        ops->io_write16(ops->user_ctx, 0x208u, 1u);
                    }
                }

                if (task->y_int < 0x10) {
                    if (task->y_int < -0x2F) {
                        u8 k;
                        for (k = 0u; k < 6u; ++k) {
                            if (ctx != 0 && ctx->on_spawn_sparkle != 0) {
                                ctx->on_spawn_sparkle(ctx->cb_ctx, task, k);
                            }
                        }
                        m4aSongNumStart(TCG_SE_34);
                    }
                    core->main.state_flags = (u8)(core->main.state_flags | 0x20u);
                    task->y_int = (s16)(task->y_int + 1);
                    if (task->y_int > 0x0F) {
                        if (core->garden.action_active == 0u) {
                            core->main.state_flags = (u8)(core->main.state_flags | 0x60u);
                            task->work[1] = 1u;
                            tcg_v2_msgbox_draw_system(
                                0x35u, core->main.language, &box_w, &box_h,
                                tbuf,
                                (ctx != 0) ? ctx->msg_lookup : 0,
                                (ctx != 0) ? ctx->msg_lookup_ctx : 0
                            );
                            tcg_v2_tilemap_queue_push(
                                core, tbuf,
                                (bg1 != 0)
                                    ? (bg1 + ((u32)(0x14u - (box_h & 0xFEu)) * 16u) +
                                       ((u32)(0x1Eu - (box_w & 0xFEu)) >> 1))
                                    : 0,
                                box_w, box_h, 0x5000u
                            );
                            m4aMPlayAllStop();
                            m4aSongNumStart(TCG_SE_14);
                            if (ctx != 0 && ctx->on_joybus_set_mode != 0) {
                                ctx->on_joybus_set_mode(ctx->cb_ctx, 5u);
                            }
                        } else {
                            task->y_int = (s16)(task->y_int - 1);
                        }
                    }
                }
            } else if ((core->input.new_pressed & TCG_BTN_A) != 0u) {
                task->work0 = 0u;
                task->y_int = 0x0F;
                tcg_v2_tilemap_queue_push(core, 0, bg1, 0xFFu, 0u, 0u);
                if (ops->io_write16 != 0) {
                    ops->io_write16(ops->user_ctx, 0x208u, 0u);
                }
                if (link != 0) {
                    link->send_status = 0u;
                    link->recv_status = 0u;
                }
                if (ops->io_write16 != 0) {
                    ops->io_write16(ops->user_ctx, 0x208u, 1u);
                }
            }
            cur_y = task->y_int;
            if (cur_y >= -0x2F) {
                tcg_v2_ysort_add(core, task->self_idx, 0xA0u);
            }
            core->garden.action_active = 0u;
            return;
        }

        if (recv_st == 1u || send_st == 1u) {
            if (task->work0 == 0u) {
                task->work0 = 1u;
                tcg_v2_msgbox_draw_system(
                    0x37u, core->main.language, &box_w, &box_h,
                    tbuf,
                    (ctx != 0) ? ctx->msg_lookup : 0,
                    (ctx != 0) ? ctx->msg_lookup_ctx : 0
                );
                tcg_v2_tilemap_queue_push(
                    core, tbuf,
                    (bg1 != 0)
                        ? (bg1 + ((u32)(0x14u - (box_h & 0xFEu)) * 16u) +
                           ((u32)(0x1Eu - (box_w & 0xFEu)) >> 1))
                        : 0,
                    box_w, box_h, 0x5000u
                );
                m4aSongNumStart(TCG_SE_14);
            } else if ((core->input.new_pressed & TCG_BTN_A) != 0u) {
                task->work[1] = 0u;
                task->work0 = 0u;
                core->main.state_flags = (u8)(flags & 0xBFu);
                tcg_v2_tilemap_queue_push(core, 0, bg1, 0xFFu, 0u, 0u);
                m4aSongNumStartOrContinue(TCG_MUS_GARDEN);
                if (ops->io_write16 != 0) {
                    ops->io_write16(ops->user_ctx, 0x208u, 0u);
                }
                if (link != 0) {
                    link->send_status = 0u;
                    link->recv_status = 0u;
                }
                if (ops->io_write16 != 0) {
                    ops->io_write16(ops->user_ctx, 0x208u, 1u);
                }
            }
            tcg_v2_ysort_add(core, task->self_idx, 0xA0u);
            core->garden.action_active = 0u;
            return;
        }

        if (task->work[1] != 0u || task->work[2] != 0u) {
            if (task->work[1] == 0u) {
                task->work[2] = 0u;
                tcg_v2_io_queue_push(core, 0u, core->garden.dispcnt_shadow);
            } else {
                task->work[1] = 0u;
            }
            core->main.state_flags = (u8)(core->main.state_flags & 0xBFu);
            tcg_v2_tilemap_queue_push(core, 0, bg1, 0xFFu, 0u, 0u);
            m4aSongNumStartOrContinue(TCG_MUS_GARDEN);
        }
#else
        (void)link;
        (void)ctx;
#endif /* TCG_DISABLE_JOYBUS */

        if (task->y_int < -0x2F) {
            core->garden.action_active = 0u;
            return;
        }
        if (task->y_int <= 0x0F || core->garden.action_active == 0u) {
            task->y_int = (s16)(task->y_int - 1);
            if (task->y_int < -0x2F) {
                core->main.state_flags = (u8)(core->main.state_flags & 0xDFu);
            }
        }
        cur_y = task->y_int;
    } else {
        cur_y = task->y_int;
    }

    if (cur_y >= -0x2F) {
        tcg_v2_ysort_add(core, task->self_idx, 0xA0u);
    }
    core->garden.action_active = 0u;
}
