#include "sn_trace_runner.h"

#if !SN_TRACE_BUILD && !SN_FPS_SOAK_BUILD
sn_u8 sn_trace_runner_unused(void) {
    return 0u;
}
#elif SN_FPS_SOAK_BUILD

#include "../hw/ngpc_regs.h"
#include "../core/sn_act.h"
#include "../core/sn_boss_scr2.h"
#include "../audio/sn_sfx.h"
#include "k2ge_stream.h"
#include "spr_render.h"
#include "ui_overlay.h"
#include "../../build/gen_assets/zone_parallax_bg.h"
#include "../../build/gen_soak_corpus.h"

extern void ngpc_flash_program_bytes_asm(u32 abs_addr, const void *src, u16 len);

#define SOAK_CHIP1_BASE  0x930000UL
#define SOAK_DATA_START  0x931000UL
#define SOAK_REC_SIZE    64u
#define SOAK_MAX_SAMPLES 240u

#define SNTR_BTN_A       (1u << 0)
#define SNTR_BTN_B       (1u << 1)
#define SNTR_BTN_START   (1u << 3)
#define SNTR_BTN_RIGHT   (1u << 4)
#define SNTR_BTN_LEFT    (1u << 5)
#define SNTR_BTN_UP      (1u << 6)
#define SNTR_BTN_DOWN    (1u << 7)

static sn_u16 s_soak_ras[SOAK_MAX_SAMPLES];
static SnBossScr2View s_soak_scr2_view;
#define s_soak_hdr ((sn_u8 *)s_soak_ras)

static void soak_wr_u16(sn_u8 *p, sn_u16 v) {
    p[0] = (sn_u8)(v & 0xFFu);
    p[1] = (sn_u8)((v >> 8) & 0xFFu);
}

static void soak_wr_u32(sn_u8 *p, sn_u32 v) {
    p[0] = (sn_u8)(v & 0xFFu);
    p[1] = (sn_u8)((v >> 8) & 0xFFu);
    p[2] = (sn_u8)((v >> 16) & 0xFFu);
    p[3] = (sn_u8)((v >> 24) & 0xFFu);
}

static void soak_zero(sn_u8 *buf, sn_u16 len) {
    sn_u16 i;
    for (i = 0u; i < len; ++i) {
        buf[i] = 0u;
    }
}

static sn_u16 soak_mask_for_frame(const SnSoakCase *sc, sn_u16 frame) {
    sn_u16 m = 0u;
    sn_u16 i;
    for (i = 0u; i < sc->seg_count; ++i) {
        const SnSoakSeg *seg = &g_soak_segs[sc->seg_off + i];
        if (frame >= seg->start && frame <= seg->end) {
            m |= seg->mask;
        }
    }
    return m;
}

static sn_u8 soak_sntr_to_in(sn_u16 m) {
    sn_u8 p = 0u;
    if (m & SNTR_BTN_UP)    p |= SN_IN_UP;
    if (m & SNTR_BTN_DOWN)  p |= SN_IN_DOWN;
    if (m & SNTR_BTN_LEFT)  p |= SN_IN_LEFT;
    if (m & SNTR_BTN_RIGHT) p |= SN_IN_RIGHT;
    if (m & SNTR_BTN_A)     p |= SN_IN_B;
    if (m & SNTR_BTN_B)     p |= SN_IN_A;
    if (m & SNTR_BTN_START) p |= SN_IN_OPTION;
    return p;
}

static sn_u8 soak_erz_bg_id(sn_u8 phase) {
    if (phase == 1u) return SN_BG_Z6_ERZ_SUNSET;
    if (phase == 2u) return SN_BG_Z6_ERZ_CLOUDS;
    if (phase >= 3u) return SN_BG_Z6_ERZ_SPACE;
    return SN_BG_Z6_ERZ_LAUNCH;
}

static sn_u8 soak_erz_phase(sn_u8 boss_idx, sn_u8 erz_state) {
    if (boss_idx == 0u) return 0u;
    if (boss_idx == 1u) return (erz_state == 1u) ? 0u : 1u;
    if (boss_idx == 2u) return (erz_state == 0u) ? 2u : 1u;
    return (erz_state == 0u) ? 3u : 2u;
}

static sn_u8 soak_parallax_id(const SnActDesc *act, sn_u8 cav_loaded) {
    if (act->act_index == SN_ACT_SBZ_1) {
        return cav_loaded ? SN_BG_Z2_SBZ2 : SN_ZONE_SBZ;
    }
    if (act->act_index == SN_ACT_SBZ_2) return SN_BG_Z2_SBZ2;
    if (act->act_index == SN_ACT_IMZ_1 || act->act_index == SN_ACT_IMZ_2) {
        return cav_loaded ? SN_BG_Z4_IMZ_CAVERN : SN_ZONE_IMZ;
    }
    if (act->act_index == SN_ACT_Z7_1) return SN_BG_Z7_XZONE;
    if (act->act_index == SN_ACT_Z7_2) return SN_BG_Z7_MOON;
    if (act->act_index == SN_ACT_Z6_1) return soak_erz_bg_id(cav_loaded);
    if (act->act_index == SN_ACT_Z6_2) return SN_BG_Z6_CAZ;
    return act->zone_id;
}

static sn_u8 soak_sync_bg_and_water(const SnActDesc *act, const SnPlayerState *p,
                                    const SnEntityWorld *w, const SnBossZ4 *b4,
                                    sn_s16 vx, sn_s16 vy, sn_u8 *cav_loaded) {
    sn_u8 act_idx = act->act_index;
    sn_u8 in_water_bg = 0u;
    sn_u8 want_cav = 0u;
    sn_s16 wl;
    if (act_idx == SN_ACT_SBZ_1) {
        sn_u8 want_int = (vx >= 1488) ? 1u : 0u;
        if (want_int != *cav_loaded) {
            HW_WIN_W = 0u;
            HW_WIN_H = 0u;
            *cav_loaded = want_int;
            k2ge_stream_load_parallax(want_int ? SN_BG_Z2_SBZ2 : SN_ZONE_SBZ);
            return 1u;
        }
        return 0u;
    }
    if (act_idx == SN_ACT_Z6_1) {
        sn_u8 want_phase = soak_erz_phase(p->boss_index, w->erz_state);
        if (want_phase != *cav_loaded) {
            HW_WIN_W = 0u;
            HW_WIN_H = 0u;
            *cav_loaded = want_phase;
            k2ge_stream_load_parallax(soak_erz_bg_id(want_phase));
            return 1u;
        }
        k2ge_stream_tick_parallax(w->stage_time);
        return 0u;
    }
    if (act->water_level <= 0) {
        return 0u;
    }
    if (act_idx == SN_ACT_IMZ_2 && *cav_loaded != 0u && b4->state >= 2u) {
        return 0u;
    }
    wl = p->water_level;
    if (wl > 0) {
        if (p->underwater != 0u || (sn_s16)(vy + 60) > wl) {
            in_water_bg = 1u;
        }
    }
    if (act_idx == SN_ACT_IMZ_1 || act_idx == SN_ACT_IMZ_2) {
        want_cav = in_water_bg;
        if (act_idx == SN_ACT_IMZ_2 && b4->state >= 2u) {
            want_cav = 1u;
        }
        if (want_cav != *cav_loaded) {
            *cav_loaded = want_cav;
            if (k2ge_stream_boss_scr2_active_id() != (sn_u8)SN_BOSS_SCR2_NONE) {
                return 0u;
            }
            HW_WIN_W = 0u;
            HW_WIN_H = 0u;
            k2ge_stream_load_parallax(want_cav ? SN_BG_Z4_IMZ_CAVERN : act->zone_id);
            return 1u;
        }
    } else {
        HW_PAL_BG[0] = in_water_bg ? 0x0940u : act->bg_color;
    }
    return 0u;
}

static void soak_wait_vblank(volatile sn_u8 *vblank_flag) {
    *vblank_flag = 0u;
    while (!(*vblank_flag)) {
    }
}

static sn_u16 soak_ras_now(volatile sn_u8 *vblank_ticks, volatile sn_u8 *vblank_ras) {
    sn_u8 vb1;
    sn_u8 vb2;
    sn_u8 r;
    sn_u8 vbl;
    sn_u16 s;
    do {
        vb1 = *vblank_ticks;
        r = HW_RAS_V;
        vb2 = *vblank_ticks;
    } while (vb1 != vb2);
    vbl = *vblank_ras;
    if (vbl >= 199u) {
        vbl = (sn_u8)(VIEW_WIN_Y + VIEW_WIN_H);
    }
    s = (r >= vbl) ? (sn_u16)(r - vbl) : (sn_u16)(r + (sn_u8)(199u - vbl));
    return (sn_u16)(s + (sn_u16)vb1 * 199u);
}

static sn_u16 soak_delta(sn_u16 a, sn_u16 b) {
    return (b >= a) ? (sn_u16)(b - a) : 0u;
}

#define SOAK_BOSS_MAY_USE_SCR2(act, b1, b2, b3, b4, b6, b7) \
    (g_k2ge_boss_scr2_id != (sn_u8)SN_BOSS_SCR2_NONE || \
     (((act)->act_index == SN_ACT_Z7_1) ? ((b7)->active_boss != 0u) : \
      ((act)->zone_id == SN_ZONE_Z6)    ? ((b6)->state != 0u) : \
      ((act)->zone_id == SN_ZONE_IMZ)   ? ((b4)->state != 0u) : \
      ((act)->zone_id == SN_ZONE_CPZ)   ? ((b3)->state != 0u) : \
      ((act)->zone_id == SN_ZONE_SBZ)   ? ((b2)->state != 0u) : \
      ((act)->zone_id == SN_ZONE_NGHZ)  ? ((b1)->state != 0u) : 0u))

static sn_u8 soak_sync_boss_scr2(
    const SnActDesc *act,
    const SnBossZ1 *b1,
    const SnBossZ2 *b2,
    const SnBossZ3 *b3,
    const SnBossZ4 *b4,
    const SnBossZ6 *b6,
    const SnBossZ7 *b7,
    sn_s16 vx,
    sn_s16 vy,
    sn_u8 cav_loaded
) {
    sn_u8 cur_id = k2ge_stream_boss_scr2_active_id();
    sn_u8 blanked = 0u;

    if (!act || !act->has_boss) {
        s_soak_scr2_view.boss_id = (sn_u8)SN_BOSS_SCR2_NONE;
        s_soak_scr2_view.active = 0u;
    } else if (act->act_index == SN_ACT_Z7_1) {
        sn_boss_z7_get_scr2_view(b7, &s_soak_scr2_view);
    } else if (act->zone_id == SN_ZONE_Z6) {
        sn_boss_z6_get_scr2_view(b6, &s_soak_scr2_view);
    } else if (act->zone_id == SN_ZONE_IMZ) {
        sn_boss_z4_get_scr2_view(b4, &s_soak_scr2_view);
    } else if (act->zone_id == SN_ZONE_CPZ) {
        sn_boss_z3_get_scr2_view(b3, &s_soak_scr2_view);
    } else if (act->zone_id == SN_ZONE_SBZ) {
        sn_boss_z2_get_scr2_view(b2, &s_soak_scr2_view);
    } else if (act->zone_id == SN_ZONE_NGHZ) {
        sn_boss_z1_get_scr2_view(b1, &s_soak_scr2_view);
    } else {
        s_soak_scr2_view.boss_id = (sn_u8)SN_BOSS_SCR2_NONE;
        s_soak_scr2_view.active = 0u;
    }

    if (s_soak_scr2_view.active != 0u &&
        s_soak_scr2_view.boss_id < (sn_u8)SN_BOSS_SCR2_COUNT) {
        if (cur_id != s_soak_scr2_view.boss_id) {
            HW_WIN_W = 0u;
            HW_WIN_H = 0u;
            k2ge_stream_boss_scr2_load(s_soak_scr2_view.boss_id);
            blanked = 1u;
        }
        if (k2ge_stream_boss_scr2_active_id() == s_soak_scr2_view.boss_id) {
            k2ge_stream_boss_scr2_update(
                (sn_s16)(s_soak_scr2_view.wx - vx),
                (sn_s16)(s_soak_scr2_view.wy - vy),
                s_soak_scr2_view.frame,
                s_soak_scr2_view.hflip,
                s_soak_scr2_view.vflip,
                s_soak_scr2_view.visible
            );
        }
    } else if (cur_id != (sn_u8)SN_BOSS_SCR2_NONE) {
        HW_WIN_W = 0u;
        HW_WIN_H = 0u;
        k2ge_stream_boss_scr2_unload();
        k2ge_stream_load_parallax(soak_parallax_id(act, cav_loaded));
        k2ge_stream_sync_parallax_ofs(vx, vy);
        blanked = 1u;
    }
    return blanked;
}

static void soak_step_boss(
    const SnActDesc *act,
    SnTerrainCtx *tctx,
    SnPlayerState *p,
    SnEntityWorld *w,
    SnBossZ1 *b1,
    SnBossZ2 *b2,
    SnBossZ3 *b3,
    SnBossZ4 *b4,
    SnBossZ5 *b5,
    SnBossZ6 *b6,
    SnBossZ7 *b7
) {
    if (!act->has_boss) return;
    if (act->act_index == SN_ACT_Z7_1) sn_boss_z7_step(b7, p, w, act, tctx);
    else if (act->zone_id == SN_ZONE_Z6) sn_boss_z6_step(b6, p, w, act);
    else if (act->zone_id == SN_ZONE_AIZ) sn_boss_z5_step(b5, p, w, act);
    else if (act->zone_id == SN_ZONE_IMZ) sn_boss_z4_step(b4, p, w, act);
    else if (act->zone_id == SN_ZONE_CPZ) sn_boss_z3_step(b3, p, w, act);
    else if (act->zone_id == SN_ZONE_SBZ) sn_boss_z2_step(b2, p, w, act);
    else sn_boss_z1_step(b1, p, w, act);
}

sn_u8 sn_fps_soak_run_all(
    SnTerrainCtx *tctx,
    SnPlayerState *p,
    SnViewCam *vc,
    SnEntityWorld *w,
    SnBossZ1 *b1,
    SnBossZ2 *b2,
    SnBossZ3 *b3,
    SnBossZ4 *b4,
    SnBossZ5 *b5,
    SnBossZ6 *b6,
    SnBossZ7 *b7,
    SnBossXtra *bx,
    volatile sn_u8 *vblank_flag,
    volatile sn_u8 *vblank_ticks,
    volatile sn_u8 *vblank_ras
) {
    u32 flash_pos = SOAK_DATA_START;
    sn_u16 ci;
    volatile u8 *hdr_chk = (volatile u8 *)SOAK_CHIP1_BASE;

    for (ci = 0u; ci < SN_SOAK_CASE_COUNT; ++ci) {
        const SnSoakCase *sc = &g_soak_cases[ci];
        const SnActDesc *act;
        sn_u16 total_frames;
        sn_u16 measure_cnt;
        sn_u16 f;
        sn_u8 prev_pad = 0u;
        sn_u8 anim_tick = 0u;
        sn_u16 m_idx = 0u;
        sn_u16 missed_norm = 0u;
        sn_u16 missed_all = 0u;
        sn_u16 peak_norm = 0u;
        sn_u16 peak_all = 0u;
        sn_u32 sum_norm = 0UL;
        sn_u16 norm_frames = 0u;
        sn_u32 sum_vbl = 0UL;
        sn_u32 sum_pr = 0UL;
        sn_u32 sum_boss = 0UL;
        sn_u32 sum_ent = 0UL;
        sn_u32 sum_spr = 0UL;
        sn_u16 pk_vbl = 0u;
        sn_u16 pk_pr = 0u;
        sn_u16 pk_boss = 0u;
        sn_u16 pk_ent = 0u;
        sn_u16 pk_spr = 0u;
        sn_u8  pkf_idx = 0u;
        sn_u8  pkf_vbl = 0u;
        sn_u8  pkf_pr  = 0u;
        sn_u8  pkf_bos = 0u;
        sn_u8  pkf_ent = 0u;
        sn_u8  pkf_spr = 0u;
        sn_u16 k;
        u32 sample_flash_off;
        sn_u8 cav_loaded = 0u;

        if (sc->act_id >= SN_ACT_COUNT) return 0u;
        act = sn_act_get(sc->act_id);

        measure_cnt = sc->measure_frames;
        if (measure_cnt > SOAK_MAX_SAMPLES) measure_cnt = SOAK_MAX_SAMPLES;
        total_frames = (sn_u16)(sc->warmup_frames + measure_cnt);

        soak_zero((sn_u8 *)tctx, (sn_u16)sizeof(*tctx));
        soak_zero((sn_u8 *)p, (sn_u16)sizeof(*p));
        soak_zero((sn_u8 *)w, (sn_u16)sizeof(*w));
        tctx->map = act->coll_map;
        sn_div12_caches_clear(tctx);
        p->active_char = (act->act_index == SN_ACT_Z7_2) ? SN_CHAR_ID_SONIC : sc->char_id;
        sn_player_init(p, tctx, act->spawn_x, act->spawn_y);
        p->water_level = act->water_level;
        spr_render_set_char(p->active_char);
        sn_entities_init(w, act);

        if (sc->has_warp_x) p->qWorldX = SN_Q(sc->warp_x);
        if (sc->has_warp_y) p->qWorldY = SN_Q(sc->warp_y);
        if (sc->has_warp_x || sc->has_warp_y) {
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0;
            p->qSpeedGround = 0;
            sn_camera_init(&p->cam, tctx->map, (sn_s16)(p->qWorldX >> 8), (sn_s16)(p->qWorldY >> 8), 14);
            p->cam_x = p->cam.x;
            p->cam_y = p->cam.y;
        }
        if (sc->init_rings > 0u) p->ring_count = sc->init_rings;

        if (act->zone_id == SN_ZONE_NGHZ) sn_boss_z1_init(b1, act);
        else if (act->zone_id == SN_ZONE_SBZ) sn_boss_z2_init(b2, act);
        else if (act->zone_id == SN_ZONE_CPZ) sn_boss_z3_init(b3, act);
        else if (act->zone_id == SN_ZONE_IMZ) sn_boss_z4_init(b4, act);
        else if (act->zone_id == SN_ZONE_AIZ) sn_boss_z5_init(b5, act);
        else if (act->zone_id == SN_ZONE_Z6) sn_boss_z6_init(b6, act);
        else if (act->act_index == SN_ACT_Z7_1) sn_boss_z7_init(b7, act);
        if (act->act_index == SN_ACT_Z7_2) {
            sn_boss_xtra_init(bx, p, act);
            if (sc->init_rings > 0u) p->ring_count = sc->init_rings;
            spr_render_set_super(1u);
        } else {
            p->is_super = 0u;
            spr_render_set_super(0u);
        }

        /* Fast-forward warmup frames without VBlank so boss fights enter active combat quickly */
        sn_view_cam_reset(vc);
        for (f = 0u; f < sc->warmup_frames; ++f) {
            sn_u16 sm = soak_mask_for_frame(sc, f);
            sn_u8 pad_h = soak_sntr_to_in(sm);
            sn_u8 pad_p = (sn_u8)(pad_h & (sn_u8)(~prev_pad));
            prev_pad = pad_h;
            HW_WATCHDOG = WATCHDOG_CLEAR;
            if (act->act_index == SN_ACT_Z7_2) {
                sn_entities_begin_frame(w);
                sn_boss_xtra_frame(bx, p, w, tctx, act, pad_h, pad_p);
            } else {
                sn_entities_begin_frame(w);
                sn_player_update_camera(p, tctx->map);
                sn_player_collect_rings(p, act->ring_x, act->ring_y, act->ring_count);
                sn_entities_step(w, p, tctx, anim_tick);
                {
                    sn_u8 pre_boss = w->draw_count;
                    soak_step_boss(act, tctx, p, w, b1, b2, b3, b4, b5, b6, b7);
                    if (w->draw_count > pre_boss) {
                        if (pre_boss == w->prio_draw_count) {
                            w->prio_draw_count = w->draw_count;
                        } else {
                            sn_entities_promote_draws(w, pre_boss);
                        }
                    }
                }
                sn_player_step_after_cam(p, tctx, pad_h, pad_p, (const sn_u16 *)0, (const sn_u16 *)0, 0u);
                sn_entities_step_post_player(w, p);
            }
            sn_view_cam_update(vc, &p->cam, (sn_s16)(p->qWorldX >> 8), (sn_s16)(p->qWorldY >> 8), p->facing_left, p->in_air);
            sn_camera_set_active_view(vc->vx, vc->vy);
            anim_tick++;
        }

        /* Initialize K2GE, sprites, and BGM identically to main.c start_act_at */
        sn_bgm_restart(act->bgm_id);
        soak_wait_vblank(vblank_flag);
        HW_WIN_W = 0u;
        HW_WIN_H = 0u;
        HW_WIN_Y = VIEW_WIN_Y;
        HW_SPR_OFS_Y = VIEW_WIN_Y;
        ui_overlay_clear();
        spr_render_hide_all();
        spr_render_invalidate_obj_cache();
        k2ge_stream_set_act(act);
        if (!vc->initialized) {
            sn_view_cam_update(vc, &p->cam, (sn_s16)(p->qWorldX >> 8), (sn_s16)(p->qWorldY >> 8), p->facing_left, p->in_air);
            sn_camera_set_active_view(vc->vx, vc->vy);
        }
        if (act->act_index == SN_ACT_Z7_2) {
            k2ge_stream_init_moon_boss();
            k2ge_stream_update_moon_boss(
                (sn_s16)(sn_boss_xtra_torso_x(bx) - vc->vx),
                (sn_s16)(sn_boss_xtra_torso_y(bx) - vc->vy),
                sn_boss_xtra_scroll_x(bx),
                vc->vy,
                sn_boss_xtra_is_hurt_flash(bx),
                sn_boss_xtra_is_visible(bx)
            );
        } else {
            if (act->act_index == SN_ACT_SBZ_1) {
                cav_loaded = (vc->vx >= 1488) ? 1u : 0u;
            } else if (act->act_index == SN_ACT_Z6_1) {
                cav_loaded = soak_erz_phase(p->boss_index, w->erz_state);
            }
            k2ge_stream_load_parallax(soak_parallax_id(act, cav_loaded));
            k2ge_stream_reset_view(vc->vx, vc->vy);
            if (act->act_index == SN_ACT_Z7_1) {
                k2ge_stream_sync_z7_fall_blocks(
                    vc->vx, vc->vy,
                    w->z7_fall_omitted_lo, w->z7_fall_omitted_hi
                );
            } else if (act->act_index == SN_ACT_CPZ_2) {
                k2ge_stream_sync_boss3_pipes(vc->vx, vc->vy, b3->pipe_ext);
            }
            if (act->has_boss) {
                (void)soak_sync_boss_scr2(act, b1, b2, b3, b4, b6, b7, vc->vx, vc->vy, cav_loaded);
            }
        }
        spr_render_frame(p, w, act, anim_tick);
        sn_sfx_update();
        soak_wait_vblank(vblank_flag);
        HW_WIN_W = SCREEN_W;
        HW_WIN_H = VIEW_WIN_H;
        *vblank_ticks = 0u;

        /* Measure real VBlank-synchronized frames */
        for (f = sc->warmup_frames; f < total_frames; ++f) {
            sn_u16 sm = soak_mask_for_frame(sc, f);
            sn_u8 pad_h = soak_sntr_to_in(sm);
            sn_u8 pad_p = (sn_u8)(pad_h & (sn_u8)(~prev_pad));
            sn_u16 t0, t1, t2, t3, t4, t5, t6, t_end;
            sn_u16 d_vbl, d_pr, d_boss, d_ent, d_spr;
            sn_u8 vb_missed;
            sn_u8 is_scatter;
            sn_s16 fg_vx;

            prev_pad = pad_h;
            HW_WATCHDOG = WATCHDOG_CLEAR;

            /* VBlank commit phase (mirrors main.c right after wait_vblank) */
            t0 = soak_ras_now(vblank_ticks, vblank_ras);
            {
                sn_u8 blank_reset = 0u;
                if (act->water_level > 0 || act->act_index == SN_ACT_SBZ_1 || act->act_index == SN_ACT_Z6_1) {
                    blank_reset = soak_sync_bg_and_water(act, p, w, b4, vc->vx, vc->vy, &cav_loaded);
                }
                spr_render_commit();
                if (act->act_index == SN_ACT_Z7_2) {
                    k2ge_stream_update_moon_boss(
                        (sn_s16)(sn_boss_xtra_torso_x(bx) - vc->vx),
                        (sn_s16)(sn_boss_xtra_torso_y(bx) - vc->vy),
                        sn_boss_xtra_scroll_x(bx),
                        vc->vy,
                        sn_boss_xtra_is_hurt_flash(bx),
                        sn_boss_xtra_is_visible(bx)
                    );
                } else {
                    if (k2ge_stream_update(vc->vx, vc->vy)) {
                        blank_reset = 1u;
                    }
                    if (act->act_index == SN_ACT_Z7_1) {
                        k2ge_stream_sync_z7_fall_blocks(
                            vc->vx, vc->vy,
                            w->z7_fall_omitted_lo, w->z7_fall_omitted_hi
                        );
                    } else if (act->act_index == SN_ACT_CPZ_2) {
                        k2ge_stream_sync_boss3_pipes(vc->vx, vc->vy, b3->pipe_ext);
                    }
                    if (act->has_boss &&
                        SOAK_BOSS_MAY_USE_SCR2(act, b1, b2, b3, b4, b6, b7)) {
                        if (soak_sync_boss_scr2(act, b1, b2, b3, b4, b6, b7, vc->vx, vc->vy, cav_loaded)) {
                            blank_reset = 1u;
                        }
                    }
                }
                sn_sfx_update();
                if (blank_reset) {
                    soak_wait_vblank(vblank_flag);
                    HW_WIN_W = SCREEN_W;
                    HW_WIN_H = VIEW_WIN_H;
                    *vblank_ticks = 0u;
                    t0 = soak_ras_now(vblank_ticks, vblank_ras);
                }
            }
            t1 = soak_ras_now(vblank_ticks, vblank_ras);

            /* Active gameplay step */
            if (act->act_index == SN_ACT_Z7_2) {
                sn_entities_begin_frame(w);
                sn_boss_xtra_frame(bx, p, w, tctx, act, pad_h, pad_p);
                t2 = soak_ras_now(vblank_ticks, vblank_ras);
                d_pr = 0u;
                d_boss = soak_delta(t1, t2);
                d_ent = 0u;
                t5 = t2;
            } else {
                sn_entities_begin_frame(w);
                sn_player_update_camera(p, tctx->map);
                sn_player_collect_rings(p, act->ring_x, act->ring_y, act->ring_count);
                t2 = soak_ras_now(vblank_ticks, vblank_ras);
                sn_entities_step(w, p, tctx, anim_tick);
                t3 = soak_ras_now(vblank_ticks, vblank_ras);
                {
                    sn_u8 pre_boss = w->draw_count;
                    soak_step_boss(act, tctx, p, w, b1, b2, b3, b4, b5, b6, b7);
                    if (w->draw_count > pre_boss) {
                        if (pre_boss == w->prio_draw_count) {
                            w->prio_draw_count = w->draw_count;
                        } else {
                            sn_entities_promote_draws(w, pre_boss);
                        }
                    }
                }
                t4 = soak_ras_now(vblank_ticks, vblank_ras);
                sn_player_step_after_cam(p, tctx, pad_h, pad_p, (const sn_u16 *)0, (const sn_u16 *)0, 0u);
                t5 = soak_ras_now(vblank_ticks, vblank_ras);
                sn_entities_step_post_player(w, p);
                t6 = soak_ras_now(vblank_ticks, vblank_ras);
                d_pr = (sn_u16)(soak_delta(t1, t2) + soak_delta(t4, t5));
                d_ent = (sn_u16)(soak_delta(t2, t3) + soak_delta(t5, t6));
                d_boss = soak_delta(t3, t4);
                t5 = t6;
            }

            sn_view_cam_update(vc, &p->cam, (sn_s16)(p->qWorldX >> 8), (sn_s16)(p->qWorldY >> 8), p->facing_left, p->in_air);
            sn_camera_set_active_view(vc->vx, vc->vy);
            spr_render_prepare(p, w, act, anim_tick);
            t_end = soak_ras_now(vblank_ticks, vblank_ras);
            vb_missed = *vblank_ticks;
            anim_tick++;

            d_vbl = soak_delta(t0, t1);
            d_spr = soak_delta(t5, t_end);
            is_scatter = (sn_u8)(w->scatter_active > 0u ? 1u : 0u);

            if (m_idx < SOAK_MAX_SAMPLES) {
                s_soak_ras[m_idx] = (sn_u16)((t_end & 0x7FFFu) | (is_scatter ? 0x8000u : 0u));
                m_idx++;
            }
            if (t_end > peak_all) peak_all = t_end;
            if (vb_missed > 0u || t_end >= 199u) missed_all++;

            if (!is_scatter) {
                norm_frames++;
                sum_norm += (sn_u32)t_end;
                if (t_end > peak_norm) {
                    peak_norm = t_end;
                    pkf_idx = (sn_u8)((m_idx > 0u) ? (m_idx - 1u) : 0u);
                    pkf_vbl = (d_vbl <= 255u) ? (sn_u8)d_vbl : 255u;
                    pkf_pr  = (d_pr  <= 255u) ? (sn_u8)d_pr  : 255u;
                    pkf_bos = (d_boss<= 255u) ? (sn_u8)d_boss: 255u;
                    pkf_ent = (d_ent <= 255u) ? (sn_u8)d_ent : 255u;
                    pkf_spr = (d_spr <= 255u) ? (sn_u8)d_spr : 255u;
                }
                if (vb_missed > 0u || t_end >= 199u) missed_norm++;
                sum_vbl += (sn_u32)d_vbl;
                sum_pr += (sn_u32)d_pr;
                sum_boss += (sn_u32)d_boss;
                sum_ent += (sn_u32)d_ent;
                sum_spr += (sn_u32)d_spr;
                if (d_vbl > pk_vbl) pk_vbl = d_vbl;
                if (d_pr > pk_pr) pk_pr = d_pr;
                if (d_boss > pk_boss) pk_boss = d_boss;
                if (d_ent > pk_ent) pk_ent = d_ent;
                if (d_spr > pk_spr) pk_spr = d_spr;
            }

            soak_wait_vblank(vblank_flag);
            *vblank_ticks = 0u;
        }

        /* Program per-frame samples and 64-byte summary record to Chip 1 flash */
        sample_flash_off = flash_pos - SOAK_CHIP1_BASE;
        if (m_idx > 0u) {
            ngpc_flash_program_bytes_asm(flash_pos, s_soak_ras, (u16)(m_idx << 1));
            flash_pos += (u32)(m_idx << 1);
        }

        soak_zero(s_soak_hdr, SOAK_REC_SIZE);
        for (k = 0u; k < 15u && sc->name[k] != '\0'; ++k) {
            s_soak_hdr[k] = (sn_u8)sc->name[k];
        }
        s_soak_hdr[16] = sc->act_id;
        s_soak_hdr[17] = 0u;
        soak_wr_u16(s_soak_hdr + 18u, m_idx);
        soak_wr_u16(s_soak_hdr + 20u, norm_frames);
        soak_wr_u16(s_soak_hdr + 22u, missed_norm);
        soak_wr_u16(s_soak_hdr + 24u, missed_all);
        soak_wr_u16(s_soak_hdr + 26u, peak_norm);
        soak_wr_u16(s_soak_hdr + 28u, peak_all);
        soak_wr_u32(s_soak_hdr + 30u, sum_norm);
        soak_wr_u32(s_soak_hdr + 34u, sample_flash_off);
        soak_wr_u16(s_soak_hdr + 38u, (sn_u16)(norm_frames ? (sum_vbl / (sn_u32)norm_frames) : 0UL));
        soak_wr_u16(s_soak_hdr + 40u, (sn_u16)(norm_frames ? (sum_pr / (sn_u32)norm_frames) : 0UL));
        soak_wr_u16(s_soak_hdr + 42u, (sn_u16)(norm_frames ? (sum_boss / (sn_u32)norm_frames) : 0UL));
        soak_wr_u16(s_soak_hdr + 44u, (sn_u16)(norm_frames ? (sum_ent / (sn_u32)norm_frames) : 0UL));
        soak_wr_u16(s_soak_hdr + 46u, (sn_u16)(norm_frames ? (sum_spr / (sn_u32)norm_frames) : 0UL));
        soak_wr_u16(s_soak_hdr + 48u, pk_vbl);
        soak_wr_u16(s_soak_hdr + 50u, pk_pr);
        soak_wr_u16(s_soak_hdr + 52u, pk_boss);
        soak_wr_u16(s_soak_hdr + 54u, pk_ent);
        soak_wr_u16(s_soak_hdr + 56u, pk_spr);
        s_soak_hdr[58] = pkf_idx;
        s_soak_hdr[59] = pkf_vbl;
        s_soak_hdr[60] = pkf_pr;
        s_soak_hdr[61] = pkf_bos;
        s_soak_hdr[62] = pkf_ent;
        s_soak_hdr[63] = pkf_spr;
        ngpc_flash_program_bytes_asm(SOAK_CHIP1_BASE + 16UL + (u32)ci * SOAK_REC_SIZE, s_soak_hdr, SOAK_REC_SIZE);
    }

    soak_zero(s_soak_hdr, 16u);
    s_soak_hdr[0] = (sn_u8)'S';
    s_soak_hdr[1] = (sn_u8)'N';
    s_soak_hdr[2] = (sn_u8)'F';
    s_soak_hdr[3] = (sn_u8)'P';
    soak_wr_u16(s_soak_hdr + 4u, 1u);
    soak_wr_u16(s_soak_hdr + 6u, SN_SOAK_CASE_COUNT);
    soak_wr_u32(s_soak_hdr + 8u, flash_pos - SOAK_CHIP1_BASE);
    s_soak_hdr[12] = (sn_u8)'D';
    s_soak_hdr[13] = (sn_u8)'O';
    s_soak_hdr[14] = (sn_u8)'N';
    s_soak_hdr[15] = (sn_u8)'E';
    ngpc_flash_program_bytes_asm(SOAK_CHIP1_BASE, s_soak_hdr, 16u);

    if (hdr_chk[0] == (u8)'S' && hdr_chk[1] == (u8)'N' &&
        hdr_chk[2] == (u8)'F' && hdr_chk[3] == (u8)'P' &&
        hdr_chk[12] == (u8)'D' && hdr_chk[13] == (u8)'O' &&
        hdr_chk[14] == (u8)'N' && hdr_chk[15] == (u8)'E') {
        return 1u;
    }
    return 0u;
}

#else

#include "../hw/ngpc_regs.h"
#include "../core/sn_act.h"
#include "sn_save_v2.h"
#include "../../build/gen_trace_corpus.h"

extern void ngpc_flash_program_bytes_asm(u32 abs_addr, const void *src, u16 len);

#define TRACE_CHIP1_BASE   0x930000UL
#define TRACE_DATA_START   0x931000UL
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
    if (p->attack_kind != SN_ATK_NONE && p->attack_kind != SN_ATK_INSTASHIELD &&
        p->attack_kind != SN_ATK_TAILS_SWIPE && p->attack_kind < SN_ATK_AMY_HAMMER1) ms |= MS_SOME_ATTACK;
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
        p->active_char = tc->char_id;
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
                } else if (!act->has_boss) {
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
            if (!act->has_boss) {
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

    /* Program 16-byte SNTD v2 DONE header at TRACE_CHIP1_BASE (0x930000) */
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
