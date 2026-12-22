#include "sn_trace_runner.h"

#if !SN_TRACE_BUILD
sn_u8 sn_trace_runner_unused(void) {
    return 0u;
}
#else

#include "../hw/ngpc_regs.h"
#include "../core/sn_act.h"
#include "sn_save_v2.h"
#include "../../build/gen_trace_corpus.h"

extern void ngpc_flash_program_bytes_asm(u32 abs_addr, const void *src, u16 len);

#define TRACE_CHIP1_BASE   0x8F0000UL
#define TRACE_DATA_START   0x8F1000UL
#define TRACE_DIR_ENTRY_SZ 32u
#define SNTR_MAX_OBJ_SLOTS 8u
#define SNTR_FIXED_BYTES   46u
#define SNTR_HASH_OFFSET   112u
#define SNTR_RECORD_SIZE   120u
#define SNTR_VERSION       1u
#define SNTD_VERSION       2u

/* Canonical SNTR input bitmask (matches tests/trace/pc_trace.c) */
#define SNTR_BTN_A       (1u << 0)
#define SNTR_BTN_B       (1u << 1)
#define SNTR_BTN_START   (1u << 3)
#define SNTR_BTN_RIGHT   (1u << 4)
#define SNTR_BTN_LEFT    (1u << 5)
#define SNTR_BTN_UP      (1u << 6)
#define SNTR_BTN_DOWN    (1u << 7)

/* Canonical SA1 MOVESTATE bit positions (matches tests/trace/pc_trace.c) */
#define MS_FACING_LEFT   0x00000001UL
#define MS_IN_AIR        0x00000002UL
#define MS_SPIN_ATTACK   0x00000004UL
#define MS_ON_OBJ        0x00000008UL
#define MS_PUSHING       0x00000020UL
#define MS_IN_WATER      0x00000040UL
#define MS_DEAD          0x00000080UL
#define MS_SPINDASH      0x00000400UL
#define MS_IA_OVERRIDE   0x00400000UL
#define MS_GOAL_REACHED  0x08000000UL
#define MS_SOME_ATTACK   0x20000000UL
#define MS_IN_SCRIPTED   0x40000000UL

static sn_u8 s_rec[SNTR_RECORD_SIZE];
static sn_u8 s_dir[TRACE_DIR_ENTRY_SZ];

static void wr_u16_le(sn_u8 *p, sn_u16 v) {
    p[0] = (sn_u8)(v & 0xFFu);
    p[1] = (sn_u8)((v >> 8) & 0xFFu);
}

static void wr_i16_le(sn_u8 *p, sn_s16 v) {
    wr_u16_le(p, (sn_u16)v);
}

static void wr_u32_le(sn_u8 *p, sn_u32 v) {
    p[0] = (sn_u8)(v & 0xFFu);
    p[1] = (sn_u8)((v >> 8) & 0xFFu);
    p[2] = (sn_u8)((v >> 16) & 0xFFu);
    p[3] = (sn_u8)((v >> 24) & 0xFFu);
}

static void wr_i32_le(sn_u8 *p, sn_s32 v) {
    wr_u32_le(p, (sn_u32)v);
}

/*
 * Write a fast device-side integrity tag into record bytes [112..119].
 * Avoids slow software 64-bit FNV-1a multiplies on the 6 MHz TLCS-900/H.
 * tools/extract_devtrace.py verifies this tag against bytes [0..111] and
 * then stamps the canonical 64-bit FNV-1a state_hash into [112..119].
 *
 * Layout of out8[0..7]:
 *   0..1 : 'D', 'V'
 *   2..3 : CRC-16-CCITT (init=0xFFFF, poly=0x1021) LE over buf[0..len-1]
 *   4..5 : frame (u16 LE)
 *   6..7 : 'O', 'K'
 */
static void write_dev_tag(const sn_u8 *buf, sn_u16 len, sn_u16 frame, sn_u8 out8[8]) {
    sn_u16 crc = sn_save_v2_crc16(buf, len);
    out8[0] = (sn_u8)'D';
    out8[1] = (sn_u8)'V';
    wr_u16_le(out8 + 2u, crc);
    wr_u16_le(out8 + 4u, frame);
    out8[6] = (sn_u8)'O';
    out8[7] = (sn_u8)'K';
}

static sn_u16 mask_for_frame(const SnTraceCase *tc, sn_u16 frame) {
    sn_u16 m = 0u;
    sn_u16 i;
    for (i = 0u; i < tc->seg_count; ++i) {
        const SnTraceSeg *seg = &g_trace_segs[tc->seg_off + i];
        if (frame >= seg->start && frame <= seg->end) {
            m |= seg->mask;
        }
    }
    return m;
}

static sn_u8 sntr_to_sn_in(sn_u16 m) {
    sn_u8 p = 0u;
    if (m & SNTR_BTN_UP)    p |= SN_IN_UP;
    if (m & SNTR_BTN_DOWN)  p |= SN_IN_DOWN;
    if (m & SNTR_BTN_LEFT)  p |= SN_IN_LEFT;
    if (m & SNTR_BTN_RIGHT) p |= SN_IN_RIGHT;
    if (m & SNTR_BTN_A)     p |= SN_IN_B;      /* Jump */
    if (m & SNTR_BTN_B)     p |= SN_IN_A;      /* Attack / Action */
    if (m & SNTR_BTN_START) p |= SN_IN_OPTION;
    return p;
}

static sn_u32 pack_move_state(const SnPlayerState *p) {
    sn_u32 ms = 0UL;
    if (p->facing_left)     ms |= MS_FACING_LEFT;
    if (p->in_air)          ms |= MS_IN_AIR;
    if (p->rolling)         ms |= MS_SPIN_ATTACK;
    if (p->on_platform)     ms |= MS_ON_OBJ;
    if (p->pushing)         ms |= MS_PUSHING;
    if (p->underwater)      ms |= MS_IN_WATER;
    if (p->dead_timer > 0)  ms |= MS_DEAD;
    if (p->spindashing)     ms |= MS_SPINDASH;
    if (p->ia_override)     ms |= MS_IA_OVERRIDE;
    if (p->act_cleared)     ms |= MS_GOAL_REACHED;
    if (p->attack_kind != SN_ATK_NONE && p->attack_kind != SN_ATK_INSTASHIELD) ms |= MS_SOME_ATTACK;
    if (p->hanging)         ms |= MS_IN_SCRIPTED;
    return ms;
}

static void zero_buf(sn_u8 *buf, sn_u16 len) {
    sn_u16 i;
    for (i = 0u; i < len; ++i) {
        buf[i] = 0u;
    }
}

sn_u8 sn_trace_run_all(
    SnTerrainCtx *tctx,
    SnPlayerState *p,
    SnEntityWorld *w,
    SnBossZ1 *b1,
    SnBossZ2 *b2,
    SnBossZ3 *b3,
    SnBossZ4 *b4,
    SnBossZ5 *b5,
    SnBossZ6 *b6,
    SnBossZ7 *b7,
    SnBossXtra *bx
) {
    u32 flash_pos = TRACE_DATA_START;
    sn_u16 ci;
    volatile u8 *hdr_chk = (volatile u8 *)TRACE_CHIP1_BASE;

    for (ci = 0u; ci < SN_TRACE_CASE_COUNT; ++ci) {
        const SnTraceCase *tc = &g_trace_cases[ci];
        const SnActDesc *act;
        u32 case_start = flash_pos;
        sn_u16 frame;
        sn_u8 prev_pad = 0u;
        sn_u16 k;

        if (tc->act_id >= SN_ACT_COUNT) {
            return 0u;
        }
        act = sn_act_get(tc->act_id);

        /* Initialize core state identically to tests/trace/pc_trace.c */
        zero_buf((sn_u8 *)tctx, (sn_u16)sizeof(*tctx));
        zero_buf((sn_u8 *)p, (sn_u16)sizeof(*p));
        zero_buf((sn_u8 *)w, (sn_u16)sizeof(*w));
        tctx->map = act->coll_map;
        p->control_swap = 0u;
        p->emeralds_mask = 0u;
        sn_player_init(p, tctx, act->spawn_x, act->spawn_y);
        p->water_level = act->water_level;
        sn_entities_init(w, act);

        if (tc->has_warp_x) p->qWorldX = SN_Q(tc->warp_x);
        if (tc->has_warp_y) p->qWorldY = SN_Q(tc->warp_y);
        if (tc->has_warp_x || tc->has_warp_y) {
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0;
            p->qSpeedGround = 0;
            sn_camera_init(&p->cam, tctx->map, (sn_s16)(p->qWorldX >> 8), (sn_s16)(p->qWorldY >> 8), 14);
            p->cam_x = p->cam.x;
            p->cam_y = p->cam.y;
        }
        if (tc->init_rings > 0u) p->ring_count = tc->init_rings;

        if (act->zone_id == SN_ZONE_NGHZ) sn_boss_z1_init(b1, act);
        else if (act->zone_id == SN_ZONE_SBZ) sn_boss_z2_init(b2, act);
        else if (act->zone_id == SN_ZONE_CPZ) sn_boss_z3_init(b3, act);
        else if (act->zone_id == SN_ZONE_IMZ) sn_boss_z4_init(b4, act);
        else if (act->zone_id == SN_ZONE_AIZ) sn_boss_z5_init(b5, act);
        else if (act->zone_id == SN_ZONE_Z6) sn_boss_z6_init(b6, act);
        else if (act->act_index == SN_ACT_Z7_1) sn_boss_z7_init(b7, act);
        else if (act->act_index == SN_ACT_Z7_2) {
            sn_boss_xtra_init(bx, p, act);
            if (tc->init_rings > 0u) p->ring_count = tc->init_rings;
        }

        /* Write 24-byte SNTR v1 header */
        zero_buf(s_rec, 24u);
        s_rec[0] = (sn_u8)'S';
        s_rec[1] = (sn_u8)'N';
        s_rec[2] = (sn_u8)'T';
        s_rec[3] = (sn_u8)'R';
        wr_u16_le(s_rec + 4u, SNTR_VERSION);
        s_rec[6] = (sn_u8)'D';
        s_rec[7] = (sn_u8)'E';
        s_rec[8] = (sn_u8)'V';
        s_rec[9] = 0u;
        wr_u16_le(s_rec + 10u, (sn_u16)tc->act_id);
        wr_u32_le(s_rec + 12u, (sn_u32)tc->frames);
        wr_u16_le(s_rec + 16u, SNTR_MAX_OBJ_SLOTS);
        wr_u16_le(s_rec + 18u, SNTR_RECORD_SIZE);
        wr_u32_le(s_rec + 20u, 0UL);
        ngpc_flash_program_bytes_asm(flash_pos, s_rec, 24u);
        flash_pos += 24UL;

        for (frame = 0u; frame < tc->frames; ++frame) {
            sn_u16 sntr_mask = mask_for_frame(tc, frame);
            sn_u8 pad_held = sntr_to_sn_in(sntr_mask);
            sn_u8 pad_pressed = (sn_u8)(pad_held & (sn_u8)(~prev_pad));
            sn_u8 boss_hp = 0u;
            sn_u8 boss_state = 0u;
            sn_s16 boss_x = 0;
            sn_s16 boss_y = 0;
            sn_u16 active_objs = 0u;
            sn_u16 slot_off = 46u;
            sn_u16 ei;
            sn_u32 timer_val;

            prev_pad = pad_held;
            HW_WATCHDOG = WATCHDOG_CLEAR;

            if (act->act_index == SN_ACT_Z7_2) {
                sn_entities_begin_frame(w);
                sn_boss_xtra_frame(bx, p, w, tctx, act, pad_held, pad_pressed);
                boss_hp = bx->hp;
                boss_state = bx->state;
                boss_x = (sn_s16)(bx->qx >> 8);
                boss_y = (sn_s16)(bx->base_y + (sn_s16)(bx->qy >> 8));
            } else {
                sn_entities_begin_frame(w);
                if (tc->hurt_frame >= 0 && (sn_s16)frame == tc->hurt_frame) {
                    sn_entities_hurt_player(w, p, (sn_s16)((p->qWorldX >> 8) + 8));
                }
                /* SA1 task priority: camera (0xF00) -> rings/entities/boss (0x2000/0x2001) -> player (0x3000) */
                sn_player_update_camera(p, tctx->map);
                sn_player_collect_rings(p, act->ring_x, act->ring_y, act->ring_count);
                sn_entities_step(w, p, tctx, (sn_u8)(frame & 0xFFu));

                if (act->has_boss) {
                    if (act->zone_id == SN_ZONE_NGHZ) {
                        sn_boss_z1_step(b1, p, w, act);
                        if (b1->state != SN_BOSS_IDLE && b1->state != SN_BOSS_DONE) {
                            boss_hp = b1->hp; boss_state = b1->state; boss_x = b1->x; boss_y = b1->y;
                        }
                    } else if (act->zone_id == SN_ZONE_SBZ) {
                        sn_boss_z2_step(b2, p, w, act);
                        if (b2->state != SN_B2_IDLE && b2->state != SN_B2_DONE) {
                            boss_hp = b2->hp; boss_state = b2->state;
                            boss_x = (sn_s16)(b2->qx >> 8); boss_y = (sn_s16)(b2->qy >> 8);
                        }
                    } else if (act->zone_id == SN_ZONE_CPZ) {
                        sn_boss_z3_step(b3, p, w, act);
                        if (b3->state != SN_B3_IDLE && b3->state != SN_B3_DONE) {
                            boss_hp = b3->hp; boss_state = b3->state;
                            boss_x = (sn_s16)(b3->qx >> 8); boss_y = (sn_s16)(b3->qy >> 8);
                        }
                    } else if (act->zone_id == SN_ZONE_IMZ) {
                        sn_boss_z4_step(b4, p, w, act);
                        if (b4->state != SN_B4_IDLE && b4->state != SN_B4_DONE) {
                            boss_hp = b4->hp; boss_state = b4->state;
                            boss_x = (sn_s16)(b4->qx >> 8); boss_y = (sn_s16)(b4->qy >> 8);
                        }
                    } else if (act->zone_id == SN_ZONE_AIZ) {
                        sn_boss_z5_step(b5, p, w, act);
                        if (b5->state != SN_B5_IDLE && b5->state <= SN_B5_EGGMOBILE_3) {
                            boss_hp = b5->hp;
                            boss_state = b5->state;
                            boss_x = (sn_s16)(act->boss_spawn_x + (sn_s16)(b5->qx >> 8));
                            boss_y = (sn_s16)((sn_s16)(act->boss_floor_y + 14) + (sn_s16)(b5->qy >> 8));
                        }
                    } else if (act->zone_id == SN_ZONE_Z6) {
                        sn_boss_z6_step(b6, p, w, act);
                        if (b6->state >= SN_B6_INIT && b6->state <= SN_B6_OUTRO) {
                            boss_hp = (b6->hits < SN_BOSS_Z6_MAX_HP) ? (sn_u8)(SN_BOSS_Z6_MAX_HP - b6->hits) : 0u;
                            boss_state = (sn_u8)((sn_u8)(b6->state << 4) | (b6->sub & 0x0Fu));
                            if (b6->state == SN_B6_INIT || b6->state == SN_B6_COMBAT) {
                                boss_x = (sn_s16)(act->boss_spawn_x + (sn_s16)(b6->qx >> 8) + b6->rel_x);
                                boss_y = (sn_s16)(1920 + (sn_s16)(b6->qy >> 8) + b6->rel_y);
                            } else if (b6->state == SN_B6_DEFEAT_FALL || b6->state == SN_B6_DEFEAT_WAIT) {
                                boss_x = (sn_s16)(act->boss_spawn_x + (sn_s16)(b6->qx >> 8));
                                boss_y = (sn_s16)(1920 + (sn_s16)(b6->qy >> 8));
                            } else {
                                boss_x = (sn_s16)(b6->outro_ox + (sn_s16)(b6->qx >> 8));
                                boss_y = (sn_s16)(b6->outro_oy + (sn_s16)(b6->qy >> 8));
                            }
                        }
                    } else if (act->act_index == SN_ACT_Z7_1) {
                        sn_boss_z7_step(b7, p, w, act, tctx);
                        if (b7->active_boss != SN_BZ7_NONE) {
                            sn_u8 max_hp = (b7->active_boss == SN_BZ7_X3) ? 8u : 4u;
                            sn_s16 ox = (b7->active_boss == SN_BZ7_X1) ? 864 : ((b7->active_boss == SN_BZ7_X2) ? 1632 : 2504);
                            sn_s16 oy = (b7->active_boss == SN_BZ7_X1) ? 624 : ((b7->active_boss == SN_BZ7_X2) ? 688 : 280);
                            boss_hp = (b7->hits < max_hp) ? (sn_u8)(max_hp - b7->hits) : 0u;
                            boss_x = (sn_s16)(ox + (sn_s16)(b7->qx >> 8));
                            boss_y = (sn_s16)(oy + (sn_s16)(b7->qy >> 8));
                            if (b7->active_boss == SN_BZ7_X1) {
                                boss_state = (sn_u8)(0x40u | (sn_u8)(b7->state << 4) | (b7->sub & 0x0Fu));
                            } else if (b7->active_boss == SN_BZ7_X2) {
                                boss_state = (sn_u8)(0x80u | (sn_u8)(b7->state << 4) | (b7->sub & 0x0Fu));
                            } else {
                                if (b7->state == SN_BZ7_COMBAT) {
                                    boss_state = (sn_u8)(0xD0u + (sn_u8)((b7->sub >> 4) * 6u) + (b7->sub & 0x07u));
                                } else if (b7->state == SN_BZ7_DEFEAT) {
                                    boss_state = (sn_u8)(0xC8u + (b7->sub & 0x03u));
                                } else {
                                    boss_state = (sn_u8)(0xC0u + (sn_u8)(b7->state << 2) + (b7->sub & 0x03u));
                                }
                            }
                        } else {
                            boss_state = p->boss_index;
                        }
                    }
                } else if (act->act_index == SN_ACT_Z6_1) {
                    boss_state = p->boss_index;
                }

                sn_player_step_after_cam(p, tctx, pad_held, pad_pressed, (const sn_u16 *)0, (const sn_u16 *)0, 0u);
                sn_entities_step_post_player(w, p);
            }

            zero_buf(s_rec, SNTR_RECORD_SIZE);
            timer_val = (sn_u32)p->timer_secs * 60UL + (sn_u32)p->timer_sub;
            if ((p->stage_flags & SN_STG_TIMER_REVERSED) != 0u) {
                timer_val = (timer_val >= 2UL) ? (timer_val - 2UL) : 0UL;
            }
            if (act->act_index == SN_ACT_Z6_1) {
                boss_state = p->boss_index;
            }

            wr_u32_le(s_rec + 0u,  (sn_u32)frame);
            wr_u32_le(s_rec + 4u,  (sn_u32)sntr_mask);
            wr_i32_le(s_rec + 8u,  p->qWorldX);
            wr_i32_le(s_rec + 12u, p->qWorldY);
            wr_i16_le(s_rec + 16u, p->qSpeedAirX);
            wr_i16_le(s_rec + 18u, p->qSpeedAirY);
            wr_i16_le(s_rec + 20u, p->qSpeedGround);
            s_rec[22] = p->layer;
            s_rec[23] = p->rotation;
            wr_u32_le(s_rec + 24u, pack_move_state(p));
            wr_i16_le(s_rec + 28u, p->cam_x);
            wr_i16_le(s_rec + 30u, p->cam_y);
            wr_u16_le(s_rec + 32u, p->ring_count);
            wr_u32_le(s_rec + 34u, timer_val);
            s_rec[40] = boss_hp;
            s_rec[41] = boss_state;
            wr_i16_le(s_rec + 42u, boss_x);
            wr_i16_le(s_rec + 44u, boss_y);

            for (ei = 0u; ei < SN_MAX_SCATTER_RINGS; ++ei) {
                if (w->scatter[ei].active) {
                    if (active_objs < SNTR_MAX_OBJ_SLOTS) {
                        wr_u16_le(s_rec + slot_off + 0u, 0x0200u);
                        wr_i16_le(s_rec + slot_off + 2u, (sn_s16)(w->scatter[ei].qx >> 8));
                        wr_i16_le(s_rec + slot_off + 4u, (sn_s16)(w->scatter[ei].qy >> 8));
                        wr_u16_le(s_rec + slot_off + 6u, (sn_u16)w->scatter[ei].timer);
                        slot_off = (sn_u16)(slot_off + 8u);
                    }
                    active_objs++;
                }
            }
            wr_u16_le(s_rec + 38u, active_objs);
            {
                sn_u8  tag8[8];
                sn_u16 stored = (active_objs < SNTR_MAX_OBJ_SLOTS) ? active_objs : SNTR_MAX_OBJ_SLOTS;
                sn_u16 compact_off = (sn_u16)(SNTR_FIXED_BYTES + (sn_u16)(stored << 3));
                sn_u16 compact_len = (sn_u16)(compact_off + 8u);
                sn_u8  ti;
                write_dev_tag(s_rec, SNTR_HASH_OFFSET, frame, tag8);
                for (ti = 0u; ti < 8u; ++ti) {
                    s_rec[compact_off + ti] = tag8[ti];
                }
                ngpc_flash_program_bytes_asm(flash_pos, s_rec, compact_len);
                flash_pos += (u32)compact_len;
            }
        }

        /* Program 32-byte directory entry */
        zero_buf(s_dir, TRACE_DIR_ENTRY_SZ);
        for (k = 0u; k < 23u && tc->name[k] != '\0'; ++k) {
            s_dir[k] = (sn_u8)tc->name[k];
        }
        wr_u32_le(s_dir + 24u, case_start - TRACE_CHIP1_BASE);
        wr_u32_le(s_dir + 28u, flash_pos - case_start);
        ngpc_flash_program_bytes_asm(TRACE_CHIP1_BASE + 16UL + (u32)ci * 32UL, s_dir, TRACE_DIR_ENTRY_SZ);
    }

    /* Program 16-byte SNTD v2 DONE header at TRACE_CHIP1_BASE (0x8F0000) */
    zero_buf(s_dir, 16u);
    s_dir[0] = (sn_u8)'S';
    s_dir[1] = (sn_u8)'N';
    s_dir[2] = (sn_u8)'T';
    s_dir[3] = (sn_u8)'D';
    wr_u16_le(s_dir + 4u, SNTD_VERSION);
    wr_u16_le(s_dir + 6u, SN_TRACE_CASE_COUNT);
    wr_u32_le(s_dir + 8u, flash_pos - TRACE_CHIP1_BASE);
    s_dir[12] = (sn_u8)'D';
    s_dir[13] = (sn_u8)'O';
    s_dir[14] = (sn_u8)'N';
    s_dir[15] = (sn_u8)'E';
    ngpc_flash_program_bytes_asm(TRACE_CHIP1_BASE, s_dir, 16u);

    if (hdr_chk[0] == (u8)'S' && hdr_chk[1] == (u8)'N' &&
        hdr_chk[2] == (u8)'T' && hdr_chk[3] == (u8)'D' &&
        hdr_chk[12] == (u8)'D' && hdr_chk[13] == (u8)'O' &&
        hdr_chk[14] == (u8)'N' && hdr_chk[15] == (u8)'E') {
        return 1u;
    }
    return 0u;
}

#endif /* SN_TRACE_BUILD */
