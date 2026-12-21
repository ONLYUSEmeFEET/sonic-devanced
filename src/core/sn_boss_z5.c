#include "sn_boss_z5.h"
#include "sn_math.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 5 Boss: Mecha Knuckles (Angel Island Zone Act 2).
 * Lifted from GBA Sonic Advance (Europe, ASOP) ROM 0x084AE1C4 (sBoss5ProcData),
 * sa2-main boss_5_mecha_knuckles.c, and NONMATCH ASM (.inc) for
 * Task_MechaKnucklesInit and Task_MechaKnucklesRocketInit.
 *   - MapEntity region=(36,4), local=(5,18) -> spawn=(9256, 1168), floor=1154.
 *   - Spawns when virtual 240x160 camera reaches cam.x >= 8888 (9256 - 368).
 *   - MKSTATE_ACTIVATE: cam.max_x = 9496, min_x = cam.x, min_y/max_y slew to 1008..1168.
 *   - MKSTATE_B (p.x >= 9288): cutscene_lock = 1, pan min_x -> 9256.
 *   - MKSTATE_C (1f) -> ACTIVATE_2 (44f) -> IDLE/CHARSTATE_39 (66f) -> fight.
 *   - 8 HP (Phase 2 reveal at 4 HP), 32f invuln (ticks only outside HIT/HIT_2),
 *     grounded attacks blocked by MKSTATE_COVER during IDLE_2/COVER.
 */

#ifndef SN_ZONE_AIZ
#define SN_ZONE_AIZ 4u
#endif

#if defined(SN_BGM_BOSS_5)
#define SN_B5_PHASE2_BGM SN_BGM_BOSS_5
#elif defined(SN_BGM_BOSS_MECHA_KNUCKLES)
#define SN_B5_PHASE2_BGM SN_BGM_BOSS_MECHA_KNUCKLES
#elif defined(SN_BGM_AIZ_BOSS)
#define SN_B5_PHASE2_BGM SN_BGM_AIZ_BOSS
#else
#define SN_B5_PHASE2_BGM SN_BGM_BOSS_1
#endif

/* draw_flags bits */
#define SN_B5_DF_DRAW_MK    0x01u
#define SN_B5_DF_DRAW_EGG   0x02u
#define SN_B5_DF_NO_FLOOR   0x04u
#define SN_B5_DF_NO_WALL    0x08u

/* Parallel scalar tables extracted from SA1 Europe ROM 0x084AE1C4 (sBoss5ProcData[0..24]),
 * indexed by (state - 1u) for states SN_B5_ACTIVATE (1) .. SN_B5_EGGMOBILE_2 (24).
 * Parallel arrays avoid NgpCraft TLCS-900 struct-array stride hazards. */
static const sn_s16 k_b5_vx[24] = {
    0, 0, 0, 0, 0, 0, 0, 768,
    0, 0, 0, 0, 1152, 0, 0, 0,
    -1152, -384, 0, -384, 0, 0, 0, 0
};

static const sn_s16 k_b5_vy[24] = {
    0, 0, 0, 0, 0, 0, -1248, 384,
    0, 0, 0, 0, 0, 0, 0, 0,
    0, -768, 0, -768, 0, 0, 0, 0
};

static const sn_s16 k_b5_ax[24] = {
    0, 0, 0, 0, 0, 0, 0, 3,
    0, 0, 0, 0, 0, 0, 0, 0,
    96, 0, 0, 0, 0, 0, 0, 0
};

static const sn_s16 k_b5_ay[24] = {
    0, 0, 0, 0, 0, 0, 42, 0,
    42, 0, 0, 0, 0, 0, 0, 0,
    0, 42, 0, 21, 0, 0, 0, 0
};

static const sn_u16 k_b5_timer[24] = {
    0u, 0u, 0u, 44u, 66u, 90u, 0u, 0u,
    0u, 13u, 35u, 60u, 0u, 14u, 16u, 28u,
    36u, 0u, 18u, 0u, 120u, 120u, 0u, 10u
};

static const sn_u16 k_b5_flags_lo[24] = {
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0200u, 0x0210u, 0x1210u,
    0x0010u, 0x0000u, 0x1200u, 0x0900u, 0x2400u, 0x0200u, 0x0200u, 0x1200u,
    0x6400u, 0x1210u, 0x0000u, 0x1210u, 0x0000u, 0x0000u, 0x0000u, 0x0000u
};

/* High flags: bit 0 = 0x02000000 (skip floor), bit 1 = 0x04000000 (skip wall) */
static const sn_u8 k_b5_flags_hi[24] = {
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 3u, 3u
};

static const sn_u8 k_b5_hw[24] = {
    6u, 6u, 6u, 6u, 6u, 6u, 6u, 6u,
    6u, 6u, 6u, 6u, 6u, 6u, 6u, 6u,
    6u, 6u, 6u, 6u, 6u, 6u, 0u, 0u
};

static const sn_u8 k_b5_hh[24] = {
    14u, 14u, 14u, 14u, 14u, 14u, 9u, 6u,
    14u, 14u, 14u, 9u, 9u, 14u, 14u, 14u,
    14u, 9u, 9u, 9u, 9u, 14u, 0u, 0u
};

static sn_s16 s_b5_view_x;
static sn_s16 s_b5_view_y;

static sn_u16 b5_next_rng(SnBossZ5 *b) {
    sn_u16 x = b->rng;
    if (x == 0u) {
        x = 0xACE1u;
    }
    x = (sn_u16)(x ^ (sn_u16)(x << 7));
    x = (sn_u16)(x ^ (sn_u16)(x >> 9));
    x = (sn_u16)(x ^ (sn_u16)(x << 8));
    b->rng = x;
    return x;
}

static int b5_rect_overlap(sn_s16 x0, sn_s16 y0, sn_s8 l0, sn_s8 t0, sn_s8 r0, sn_s8 b0,
                           sn_s16 x1, sn_s16 y1, sn_s8 l1, sn_s8 t1, sn_s8 r1, sn_s8 b1) {
    sn_s16 ax0 = (sn_s16)(x0 + (sn_s16)l0);
    sn_s16 ax1 = (sn_s16)(x0 + (sn_s16)r0);
    sn_s16 bx0 = (sn_s16)(x1 + (sn_s16)l1);
    sn_s16 bx1 = (sn_s16)(x1 + (sn_s16)r1);
    sn_s16 ay0;
    sn_s16 ay1;
    sn_s16 by0;
    sn_s16 by1;
    if (ax0 > bx1 || bx0 > ax1) {
        return 0;
    }
    ay0 = (sn_s16)(y0 + (sn_s16)t0);
    ay1 = (sn_s16)(y0 + (sn_s16)b0);
    by0 = (sn_s16)(y1 + (sn_s16)t1);
    by1 = (sn_s16)(y1 + (sn_s16)b1);
    if (ay0 > by1 || by0 > ay1) {
        return 0;
    }
    return 1;
}

void sn_boss_z5_init(SnBossZ5 *b, const SnActDesc *act) {
    sn_u8 i;
    (void)act;
    b->state = SN_B5_IDLE;
    b->phase = 0u;
    b->hp = SN_BOSS_Z5_MAX_HP;
    b->invuln = 0u;
    b->facing_right = 0u;
    b->half_w = 0u;
    b->half_h = 0u;
    b->anim_tick = 0u;
    b->draw_flags = 0u;
    b->flags = 0u;
    b->timer = 0u;
    b->rng = 0x5A15u;
    b->qx = SN_Q(208);
    b->qy = -SN_Q(32);
    b->qvx = 0;
    b->qvy = 0;
    b->qax = 0;
    b->qay = 0;
    b->cap_x = 0;
    b->cap_qy = 0;
    for (i = 0u; i < SN_B5_MAX_ROCKETS; ++i) {
        b->rk_active[i] = 0u;
        b->rk_angle[i] = 0u;
        b->rk_accel[i] = 0x40u;
        b->rk_timer[i] = 0u;
        b->rk_qx[i] = 0;
        b->rk_qy[i] = 0;
        b->rk_qvx[i] = 0;
        b->rk_qvy[i] = 0;
    }
    for (i = 0u; i < SN_B5_MAX_PARTS; ++i) {
        b->pt_active[i] = 0u;
        b->pt_qx[i] = 0;
        b->pt_qy[i] = 0;
        b->pt_qvx[i] = 0;
        b->pt_qvy[i] = 0;
        b->pt_qay[i] = 32;
    }
}

static void b5_spawn_rocket(SnBossZ5 *b, sn_s16 ox, sn_s16 oy_spawn) {
    sn_u8 i;
    for (i = 0u; i < SN_B5_MAX_ROCKETS; ++i) {
        if (!b->rk_active[i]) {
            sn_u16 r = b5_next_rng(b);
            b->rk_active[i] = 1u;
            b->rk_qx[i] = SN_Q((sn_s32)ox) + b->qx;
            b->rk_qy[i] = SN_Q((sn_s32)oy_spawn) + b->qy - SN_Q(6);
            b->rk_qvx[i] = b->facing_right ? 0x0040 : -0x0040;
            b->rk_qvy[i] = 0;
            b->rk_accel[i] = (r & 0x1000u) ? 0x20u : 0x40u;
            b->rk_timer[i] = 0u;
            b->rk_angle[i] = b->facing_right ? 0u : 0x80u;
            sn_sfx_play(SN_SFX_BOSS_SLAM);
            return;
        }
    }
}

static void b5_spawn_parts(SnBossZ5 *b, sn_s16 ox, sn_s16 oy_spawn) {
    sn_u8 i;
    static const sn_s16 k_pt_vx[3] = { -0x0240, 0x0080, 0x0260 };
    static const sn_s16 k_pt_vy[3] = { -0x0380, -0x0440, -0x0320 };
    static const sn_s16 k_pt_ay[3] = { 30, 36, 28 };
    for (i = 0u; i < SN_B5_MAX_PARTS; ++i) {
        b->pt_active[i] = 1u;
        b->pt_qx[i] = SN_Q((sn_s32)ox) + b->qx;
        b->pt_qy[i] = SN_Q((sn_s32)oy_spawn) + b->qy;
        b->pt_qvx[i] = k_pt_vx[i];
        b->pt_qvy[i] = k_pt_vy[i];
        b->pt_qay[i] = k_pt_ay[i];
    }
}

static void b5_spawn_blast_particle(SnBossZ5 *b, SnEntityWorld *w, sn_s16 ox, sn_s16 oy_spawn) {
    if ((b->anim_tick & 7u) == 0u) {
        sn_s16 ex = (sn_s16)(ox + (sn_s16)(b->qx >> 8));
        sn_s16 ey = (sn_s16)(oy_spawn + (sn_s16)(b->qy >> 8));
        sn_s16 dx = (sn_s16)(((sn_u16)(b->anim_tick * 13u) & 31u) - 16);
        sn_s16 dy = (sn_s16)(((sn_u16)(b->anim_tick * 7u) & 31u) - 16);
        sn_entities_spawn_particle(w, (sn_s16)(ex + dx), (sn_s16)(ey + dy), OBJ_SPR_EXPLOSION, 16u);
        sn_sfx_play(SN_SFX_BOSS_EXPLODE);
    }
}

/* SA1 sub_804ED80: AI state picker for Phase A and Phase B */
static sn_u8 b5_pick_next_state(SnBossZ5 *b, const SnPlayerState *p, sn_s16 ox) {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 mk_x = (sn_s16)(ox + (sn_s16)(b->qx >> 8));
    sn_s16 diff_x = (sn_s16)(px - mk_x);
    sn_u16 rnd;

    if (diff_x < 0) {
        diff_x = (sn_s16)(-diff_x);
    }
    rnd = b5_next_rng(b);

    if (b->phase == 0u) {
        if (diff_x < 80) {
            if (diff_x < 32) {
                return p->in_air ? SN_B5_SPIN_JUMP : SN_B5_PUNCH;
            }
            if (rnd & 0x1000u) {
                return SN_B5_COMBAT_IDLE;
            }
            return (rnd & 0x0100u) ? SN_B5_SPINDASH : SN_B5_SPIN_JUMP;
        }
        return (rnd & 0x0100u) ? SN_B5_SPINDASH : SN_B5_SPIN_JUMP;
    }

    if (diff_x >= 80) {
        if (rnd & 0x3000u) {
            return SN_B5_LAUNCH_ROCKET;
        }
        return (rnd & 0x0100u) ? SN_B5_SPINDASH : SN_B5_SPIN_JUMP;
    }
    if (p->in_air) {
        return SN_B5_SPIN_JUMP;
    }
    return (rnd & 0x0100u) ? SN_B5_SPINDASH : SN_B5_SPIN_JUMP;
}

/* SA1 sub_804E8D4: apply sBoss5ProcData[state] and state-entry hook */
static void b5_enter_state(SnBossZ5 *b, SnPlayerState *p, sn_u8 new_state, sn_s16 ox, sn_s16 oy_spawn) {
    sn_u8 idx;
    sn_u16 fl_src;
    sn_u16 fl;
    sn_u16 keep_face;
    sn_u16 keep_vel;
    sn_u8 hi_fl;
    sn_u8 new_hw;
    sn_u8 new_hh;
    sn_s16 vx;
    sn_s16 ax;
    sn_s16 rel_x;
    sn_s16 px;

    b->state = new_state;
    if (new_state < SN_B5_ACTIVATE || new_state > SN_B5_EGGMOBILE_2) {
        return;
    }

    idx = (sn_u8)(new_state - 1u);
    vx = k_b5_vx[idx];
    ax = k_b5_ax[idx];
    fl_src = k_b5_flags_lo[idx];
    hi_fl = k_b5_flags_hi[idx];
    fl = b->flags;

    keep_face = (sn_u16)(fl_src & 0x0400u);
    if (keep_face == 0u) {
        fl = (sn_u16)((fl & (sn_u16)(~0x0700u)) | (fl_src & 0x0300u));
    }
    keep_vel = (sn_u16)(fl_src & 0x2000u);
    if (keep_vel == 0u) {
        fl = (sn_u16)((fl & (sn_u16)(~0x3800u)) | (fl_src & 0x1800u));
    }
    fl = (sn_u16)(fl | keep_face | keep_vel);
    fl = (sn_u16)((fl & (sn_u16)(~0x0010u)) | (fl_src & 0x0010u));
    fl = (sn_u16)((fl & (sn_u16)(~0xC000u)) | (fl_src & 0xC000u));
    if (fl & 0x0010u) {
        fl = (sn_u16)(fl & (sn_u16)(~0x0001u));
    }
    b->flags = fl;

    {
        sn_u8 df = b->draw_flags;
        df = (sn_u8)(df & (sn_u8)(~(SN_B5_DF_NO_FLOOR | SN_B5_DF_NO_WALL)));
        if (hi_fl & 1u) {
            df = (sn_u8)(df | SN_B5_DF_NO_FLOOR);
        }
        if (hi_fl & 2u) {
            df = (sn_u8)(df | SN_B5_DF_NO_WALL);
        }
        b->draw_flags = df;
    }

    b->timer = k_b5_timer[idx];
    if (new_state == SN_B5_HIT_2 && b->phase != 0u) {
        /* Phase 2 HIT_2 uses anim_0646 (15f) instead of anim_0635 (18f) */
        b->timer = 15u;
    }

    new_hw = k_b5_hw[idx];
    if (new_hw != b->half_w) {
        b->half_w = new_hw;
    }
    new_hh = k_b5_hh[idx];
    if (new_hh != b->half_h) {
        b->qy -= SN_Q((sn_s32)b->half_h - (sn_s32)new_hh);
        b->half_h = new_hh;
    }

    rel_x = (sn_s16)(b->qx >> 8);
    px = (sn_s16)(p->qWorldX >> 8);

    if ((fl & 0x1800u) == 0x0800u) {
        if (rel_x > 0x77) {
            vx = (sn_s16)(-vx);
            ax = (sn_s16)(-ax);
        }
    } else if ((fl & 0x1800u) == 0x1000u) {
        if ((sn_s16)(rel_x + ox) >= px) {
            vx = (sn_s16)(-vx);
            ax = (sn_s16)(-ax);
        }
    }

    b->qvx = vx;
    b->qvy = k_b5_vy[idx];
    b->qax = ax;
    b->qay = k_b5_ay[idx];

    if ((fl & 0x0300u) == 0x0100u) {
        b->facing_right = (rel_x > 0x77) ? 0u : 1u;
    } else if ((fl & 0x0300u) == 0x0200u) {
        b->facing_right = ((sn_s16)(rel_x + ox) >= px) ? 0u : 1u;
    }

    /* Per-state entry actions (SA1 changeState callbacks) */
    if (new_state == SN_B5_ACTIVATE) {
        sn_u8 df = b->draw_flags;
        p->cam.max_x = (sn_s16)(ox + SN_VIRT_W);
        p->cam.min_y = p->cam.y;
        p->cam.max_y = (sn_s16)(p->cam.y + SN_VIRT_H);
        df = (sn_u8)(df | SN_B5_DF_DRAW_MK);
        b->draw_flags = df;
    } else if (new_state == SN_B5_INTRO_PAN) {
        p->cam.min_x = p->cam.x;
        p->qSpeedGround = 0;
        p->qSpeedAirX = 0;
        p->qSpeedAirY = 0;
        p->cutscene_lock = 1u;
        p->facing_left = 0u;
    } else if (new_state == SN_B5_INTRO_REACT) {
        sn_bgm_play(SN_BGM_BOSS_INTRO);
    } else if (new_state == SN_B5_SPIN_JUMP) {
        sn_sfx_play(SN_SFX_JUMP);
    } else if (new_state == SN_B5_SPINDASH) {
        sn_sfx_play(SN_SFX_SPINDASH_REV);
    } else if (new_state == SN_B5_SPIN_DASH_RUN) {
        sn_sfx_play(SN_SFX_SPINDASH_REL);
    } else if (new_state == SN_B5_LAUNCH_ROCKET_2) {
        b5_spawn_rocket(b, ox, oy_spawn);
    } else if (new_state == SN_B5_HIT) {
        if (b->hp == SN_BOSS_Z5_PHASE2_HP) {
            b->qax = (sn_s16)(b->qax >> 1);
            b->qay = (sn_s16)(b->qay >> 1);
        }
    } else if (new_state == SN_B5_HIT_2) {
        if (b->hp == SN_BOSS_Z5_PHASE2_HP && b->phase == 0u) {
            b->phase = 1u;
            sn_bgm_play(SN_B5_PHASE2_BGM);
        }
    } else if (new_state == SN_B5_DEFEATED) {
        sn_player_add_score(p, 1000u);
        sn_sfx_play(SN_SFX_BOSS_EXPLODE);
    } else if (new_state == SN_B5_EGGMOBILE) {
        sn_u8 df = b->draw_flags;
        b->qx = SN_Q(220);
        b->qy = -SN_Q(104);
        b->qvx = -0x0180;
        b->qvy = 0;
        df = (sn_u8)(df & (sn_u8)(~SN_B5_DF_DRAW_MK));
        df = (sn_u8)(df | SN_B5_DF_DRAW_EGG);
        b->draw_flags = df;
        sn_bgm_play(SN_BGM_BOSS_CLEAR);
    } else if (new_state == SN_B5_EGGMOBILE_2) {
        b->qvx = 0;
    }
}

/* SA1 sub_804EB04: integrate velocity & acceleration with zero-crossing clamp */
static void b5_integrate(SnBossZ5 *b) {
    sn_s16 vx = b->qvx;
    sn_s16 vy = b->qvy;
    sn_s16 nvx;
    sn_s16 nvy;

    b->qx += (sn_s32)vx;
    b->qy += (sn_s32)vy;

    nvx = (sn_s16)(vx + b->qax);
    if ((b->flags & 0x4000u) && ((vx < 0 && nvx >= 0) || (vx >= 0 && nvx < 0))) {
        nvx = 0;
        b->qax = 0;
    }
    b->qvx = nvx;

    nvy = (sn_s16)(vy + b->qay);
    if ((b->flags & 0x8000u) && ((vy < 0 && nvy >= 0) || (vy >= 0 && nvy < 0))) {
        nvy = 0;
        b->qay = 0;
    }
    b->qvy = nvy;
}

/* SA1 sub_804FDD4: horizontal arena wall clamp (rel_x in [6+hw .. 234-hw]) */
static void b5_clamp_walls(SnBossZ5 *b) {
    sn_s16 rx;
    sn_s16 diff;
    b->flags = (sn_u16)(b->flags & (sn_u16)(~0x000Cu));

    rx = (sn_s16)(b->qx >> 8);
    diff = (sn_s16)((rx - (sn_s16)b->half_w) - 6);
    if (diff < 0) {
        b->qx -= SN_Q((sn_s32)diff);
        b->flags = (sn_u16)(b->flags | 0x0004u);
    }

    rx = (sn_s16)(b->qx >> 8);
    diff = (sn_s16)((rx + (sn_s16)b->half_w) - 234);
    if (diff > 0) {
        b->qx -= SN_Q((sn_s32)diff);
        b->flags = (sn_u16)(b->flags | 0x0008u);
    }
}

/* SA1 sub_804EB90: flat boss arena floor snap (floor = act->boss_floor_y = 1154) */
static void b5_snap_floor(SnBossZ5 *b, sn_s16 oy_spawn, sn_s16 fy) {
    sn_s16 wy = (sn_s16)(oy_spawn + (sn_s16)(b->qy >> 8));
    sn_s16 res = (sn_s16)(fy - (sn_s16)(wy + (sn_s16)b->half_h));

    b->flags = (sn_u16)(b->flags & (sn_u16)(~0x0003u));
    if (b->flags & 0x0010u) {
        if (res < 0) {
            b->qy += SN_Q((sn_s32)res);
            b->flags = (sn_u16)(b->flags | 0x0001u);
        }
    } else if (res <= 10) {
        b->qy += SN_Q((sn_s32)res);
        b->flags = (sn_u16)(b->flags | 0x0001u);
    }
}

/* SA1 Task_MechaKnucklesRocketInit (.inc): homing steering, movement, hit check, 160x120 OAM culling */
static void b5_step_rockets(SnBossZ5 *b, SnPlayerState *p, SnEntityWorld *w) {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s8  p_l = p->rolling ? -8 : -6;
    sn_s8  p_t = p->rolling ? -8 : -13;
    sn_s8  p_r = p->rolling ? 8 : 6;
    sn_s8  p_b = p->rolling ? 8 : 16;
    sn_u8  i;

    for (i = 0u; i < SN_B5_MAX_ROCKETS; ++i) {
        sn_u8  ang;
        sn_s16 rx;
        sn_s16 ry;
        sn_s16 sx;
        sn_s16 sy;
        sn_u8  hflip;

        if (!b->rk_active[i]) {
            continue;
        }
        ang = b->rk_angle[i];
        rx = (sn_s16)(b->rk_qx[i] >> 8);
        ry = (sn_s16)(b->rk_qy[i] >> 8);

        /* Homing steer after 24 frames (zero 32-bit mul/div: cross-multiplied SN_MUL_S16_SHR8) */
        if (b->rk_timer[i] > 24u) {
            sn_s16 s8 = SN_SIN_24_8(ang);
            sn_s16 c8 = SN_COS_24_8(ang);
            sn_s16 pred_vy = (sn_s16)(b->rk_qvy[i] + (sn_s16)(s8 << 3));
            sn_s16 pred_vx = (sn_s16)(b->rk_qvx[i] + (sn_s16)(c8 << 3));
            sn_s16 abs_vx = (pred_vx < 0) ? (sn_s16)(-pred_vx) : pred_vx;
            sn_s16 dx_px = (sn_s16)(px - rx);
            sn_s16 dy_px = (sn_s16)(py - ry);
            sn_s16 lhs;
            sn_s16 rhs_lo;
            sn_s16 rhs_hi;
            if (dx_px < 0) {
                dx_px = (sn_s16)(-dx_px);
            }
            lhs = SN_MUL_S16_SHR8(pred_vy, dx_px);
            rhs_lo = SN_MUL_S16_SHR8(abs_vx, (sn_s16)(dy_px - 8));
            rhs_hi = SN_MUL_S16_SHR8(abs_vx, dy_px);
            if (lhs < rhs_lo) {
                ang = (b->rk_qvx[i] > 0) ? (sn_u8)(ang + 3u) : (sn_u8)(ang - 3u);
            } else if (lhs > rhs_hi) {
                ang = (b->rk_qvx[i] > 0) ? (sn_u8)(ang - 3u) : (sn_u8)(ang + 3u);
            }
            b->rk_angle[i] = ang;
        }

        b->rk_qx[i] += (sn_s32)b->rk_qvx[i];
        b->rk_qy[i] += (sn_s32)b->rk_qvy[i];

        if (b->rk_timer[i] > 16u) {
            b->rk_qvx[i] = (sn_s16)(b->rk_qvx[i] + SN_MUL_S16_SHR8((sn_s16)b->rk_accel[i], SN_COS_24_8(ang)));
            b->rk_qvy[i] = (sn_s16)(b->rk_qvy[i] + SN_MUL_S16_SHR8((sn_s16)b->rk_accel[i], SN_SIN_24_8(ang)));
        }

        rx = (sn_s16)(b->rk_qx[i] >> 8);
        ry = (sn_s16)(b->rk_qy[i] >> 8);

        /* SA1 anim_0656 HITBOX(0, -21, -5, 8, 5) mirrored when facing right */
        if (p->dead_timer == 0u) {
            sn_s8 r_l = (b->rk_qvx[i] >= 0) ? -8 : -21;
            sn_s8 r_r = (b->rk_qvx[i] >= 0) ? 21 : 8;
            if (b5_rect_overlap(rx, ry, r_l, -5, r_r, 5, px, py, p_l, p_t, p_r, p_b)) {
                sn_entities_hurt_player(w, p, rx);
                sn_entities_spawn_particle(w, rx, ry, OBJ_SPR_EXPLOSION, 16u);
                sn_sfx_play(SN_SFX_BOSS_EXPLODE);
                b->rk_active[i] = 0u;
                continue;
            }
        }

        /* Off-virtual-screen destroy (SA1 Task_MechaKnucklesRocketInit.inc: sx+32 > 303 || sy+64 > 287) */
        sx = (sn_s16)(rx - p->cam.x);
        sy = (sn_s16)(ry - p->cam.y);
        if (sx < -32 || sx >= (SN_VIRT_W + 32) || sy < -64 || sy >= (SN_VIRT_H + 64)) {
            b->rk_active[i] = 0u;
            continue;
        }

        b->rk_timer[i]++;
        hflip = (b->rk_qvx[i] >= 0) ? 1u : 0u;
        /* Cull rocket draw outside active 160x120 NGPC view to preserve OAM budget */
        if (s_b5_view_x == 0 ||
            (rx >= (sn_s16)(s_b5_view_x - 24) && rx <= (sn_s16)(s_b5_view_x + SN_VIEW_W + 24) &&
             ry >= (sn_s16)(s_b5_view_y - 16) && ry <= (sn_s16)(s_b5_view_y + SN_VIEW_H + 16))) {
            sn_entities_add_draw(w, rx, ry, OBJ_SPR_BOSS5_ROCKET, hflip);
        }
    }
}

static void b5_step_parts(SnBossZ5 *b, const SnPlayerState *p, SnEntityWorld *w) {
    sn_u8 i;
    for (i = 0u; i < SN_B5_MAX_PARTS; ++i) {
        sn_s16 rx;
        sn_s16 ry;
        sn_s16 sx;
        sn_s16 sy;
        if (!b->pt_active[i]) {
            continue;
        }
        b->pt_qx[i] += (sn_s32)b->pt_qvx[i];
        b->pt_qy[i] += (sn_s32)b->pt_qvy[i];
        b->pt_qvy[i] = (sn_s16)(b->pt_qvy[i] + b->pt_qay[i]);
        rx = (sn_s16)(b->pt_qx[i] >> 8);
        ry = (sn_s16)(b->pt_qy[i] >> 8);
        sx = (sn_s16)(rx - p->cam.x);
        sy = (sn_s16)(ry - p->cam.y);
        if (sx < -32 || sx >= (SN_VIRT_W + 32) || sy > (SN_VIRT_H + 64)) {
            b->pt_active[i] = 0u;
            continue;
        }
        if (s_b5_view_x == 0 ||
            (rx >= (sn_s16)(s_b5_view_x - 16) && rx <= (sn_s16)(s_b5_view_x + SN_VIEW_W + 16) &&
             ry >= (sn_s16)(s_b5_view_y - 16) && ry <= (sn_s16)(s_b5_view_y + SN_VIEW_H + 16))) {
            sn_entities_add_draw(w, rx, ry, OBJ_SPR_BOSS5_PART, (sn_u8)(i & 1u));
        }
    }
}

static void b5_draw_boss(const SnBossZ5 *b, SnEntityWorld *w, sn_s16 ox, sn_s16 oy_spawn) {
    sn_s16 wx = (sn_s16)(ox + (sn_s16)(b->qx >> 8));
    sn_s16 wy = (sn_s16)(oy_spawn + (sn_s16)(b->qy >> 8));
    sn_s16 feet_y = (sn_s16)(wy + (sn_s16)b->half_h);
    sn_u8  flash_hide;

    if (b->draw_flags & SN_B5_DF_DRAW_EGG) {
        sn_entities_add_draw(w, wx, (sn_s16)(wy - 10), OBJ_SPR_BOSS_EGGMAN, 0u);
        sn_entities_add_draw(w, wx, wy, OBJ_SPR_EGGMOBILE, 0u);
        return;
    }

    if (!(b->draw_flags & SN_B5_DF_DRAW_MK)) {
        return;
    }

    flash_hide = (sn_u8)(b->invuln > 0u && ((b->anim_tick >> 1) & 1u));
    if (flash_hide) {
        return;
    }

    if (b->state == SN_B5_ACTIVATE || b->state == SN_B5_INTRO_PAN ||
        b->state == SN_B5_INTRO_READY || b->state == SN_B5_ACTIVATE_2) {
        sn_entities_add_draw(w, wx, feet_y, OBJ_SPR_BOSS5_P1_ACT, b->facing_right);
    } else if (b->state == SN_B5_SPIN_JUMP || b->state == SN_B5_SPINDASH || b->state == SN_B5_SPIN_DASH_RUN) {
        sn_u8 spr = b->phase ? OBJ_SPR_BOSS5_P2_SPIN : OBJ_SPR_BOSS5_P1_SPIN;
        sn_entities_add_draw(w, wx, wy, spr, b->facing_right);
    } else if (b->state == SN_B5_GLIDE) {
        sn_u8 spr = b->phase ? OBJ_SPR_BOSS5_P2_GLIDE : OBJ_SPR_BOSS5_P1_GLIDE;
        sn_entities_add_draw(w, wx, wy, spr, b->facing_right);
    } else if (b->state == SN_B5_COVER) {
        sn_u8 spr = b->phase ? OBJ_SPR_BOSS5_P2_COVER : OBJ_SPR_BOSS5_P1_COVER;
        sn_entities_add_draw(w, wx, feet_y, spr, b->facing_right);
    } else if (b->state == SN_B5_PUNCH || b->state == SN_B5_PUNCH_2) {
        sn_entities_add_draw(w, wx, feet_y, OBJ_SPR_BOSS5_P1_PUNCH, b->facing_right);
    } else if (b->state == SN_B5_LAUNCH_ROCKET || b->state == SN_B5_LAUNCH_ROCKET_2) {
        sn_entities_add_draw(w, wx, feet_y, OBJ_SPR_BOSS5_P2_LAUNCH, b->facing_right);
    } else if (b->state == SN_B5_HIT) {
        sn_u8 spr = b->phase ? OBJ_SPR_BOSS5_P2_HIT : OBJ_SPR_BOSS5_P1_HIT;
        sn_entities_add_draw(w, wx, feet_y, spr, b->facing_right);
    } else if (b->state == SN_B5_HIT_2) {
        sn_u8 spr = b->phase ? OBJ_SPR_BOSS5_P2_HIT : OBJ_SPR_BOSS5_P1_GROUND;
        sn_entities_add_draw(w, wx, feet_y, spr, b->facing_right);
    } else if (b->state == SN_B5_DEFEATED) {
        sn_entities_add_draw(w, wx, feet_y, OBJ_SPR_BOSS5_P2_DEF0, b->facing_right);
    } else if (b->state == SN_B5_DEFEATED_2 || b->state == SN_B5_DEFEATED_3) {
        sn_entities_add_draw(w, wx, feet_y, OBJ_SPR_BOSS5_P2_DEF1, b->facing_right);
    } else {
        sn_u8 spr = b->phase ? OBJ_SPR_BOSS5_P2_IDLE : OBJ_SPR_BOSS5_P1_IDLE;
        sn_entities_add_draw(w, wx, feet_y, spr, b->facing_right);
    }
}

/*
 * SA1 Task_MechaKnucklesInit.inc collision priority:
 *   1. sub_800BFEC (boss attack hb1 vs player hurtbox hb0) -> damages player & skips step 2.
 *   2. If invuln == 0: sub_800C0E0 (boss hurtbox hb0 vs player attack hb1) -> rebounds player,
 *      triggers MKSTATE_COVER on grounded attack during IDLE_2/COVER, else MKSTATE_HIT / DEFEATED.
 * Returns 1 if collision triggered a state transition (out_next_state valid), else 0.
 */
static sn_u8 b5_check_collision(SnBossZ5 *b, SnPlayerState *p, SnEntityWorld *w,
                                sn_s16 ox, sn_s16 oy_spawn, sn_u8 *out_next) {
    sn_s16 mk_x = (sn_s16)(ox + (sn_s16)(b->qx >> 8));
    sn_s16 mk_y = (sn_s16)(oy_spawn + (sn_s16)(b->qy >> 8));
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s8  p0_l;
    sn_s8  p0_t;
    sn_s8  p0_r;
    sn_s8  p0_b;
    sn_u8  has_hb1 = 0u;
    sn_s8  b1_l = 0;
    sn_s8  b1_t = 0;
    sn_s8  b1_r = 0;
    sn_s8  b1_b = 0;
    sn_u8  has_hb0 = 0u;
    sn_s8  b0_l = 0;
    sn_s8  b0_t = 0;
    sn_s8  b0_r = 0;
    sn_s8  b0_b = 0;

    if (p->dead_timer > 0u) {
        return 0u;
    }

    p0_l = p->rolling ? -8 : -6;
    p0_t = p->rolling ? -8 : -13;
    p0_r = p->rolling ? 8 : 6;
    p0_b = p->rolling ? 8 : 16;

    /* Determine active SA1 hitboxes[0] and hitboxes[1] for current state */
    if (b->state == SN_B5_COMBAT_IDLE || b->state == SN_B5_LAUNCH_ROCKET || b->state == SN_B5_LAUNCH_ROCKET_2) {
        has_hb0 = 1u;
        b0_l = -6; b0_t = -14; b0_r = 6; b0_b = 16;
    } else if (b->state == SN_B5_SPIN_JUMP || b->state == SN_B5_SPINDASH || b->state == SN_B5_SPIN_DASH_RUN) {
        has_hb0 = 1u;
        b0_l = -8; b0_t = -8; b0_r = 8; b0_b = 8;
        has_hb1 = 1u;
        b1_l = -8; b1_t = -8; b1_r = 8; b1_b = 8;
    } else if (b->state == SN_B5_GLIDE) {
        has_hb0 = 1u;
        has_hb1 = 1u;
        if (b->facing_right) {
            b0_l = -10; b0_t = -8; b0_r = 12; b0_b = 6;
            b1_l = 0;   b1_t = -10; b1_r = 24; b1_b = 13;
        } else {
            b0_l = -12; b0_t = -8; b0_r = 10; b0_b = 6;
            b1_l = -24; b1_t = -10; b1_r = 0; b1_b = 13;
        }
    } else if (b->state == SN_B5_LAND || b->state == SN_B5_LAND_2) {
        has_hb0 = 1u;
        b0_l = -6; b0_t = -16; b0_r = 6; b0_b = 14;
    } else if (b->state == SN_B5_COVER) {
        has_hb0 = 1u;
        b0_l = -8; b0_t = -6; b0_r = 8; b0_b = 16;
    } else if (b->state == SN_B5_PUNCH || b->state == SN_B5_PUNCH_2) {
        sn_u16 max_t = (b->state == SN_B5_PUNCH) ? 14u : 16u;
        sn_u16 elapsed = (b->timer <= max_t) ? (sn_u16)(max_t - b->timer) : 0u;
        has_hb0 = 1u;
        b0_l = -6; b0_t = -14; b0_r = 6; b0_b = 16;
        /* SA1 anim_0643: frame 2 (elapsed 4..5) activates punch attack hitbox[1] */
        if (elapsed >= 4u && elapsed < 6u) {
            has_hb1 = 1u;
            if (b->facing_right) {
                b0_l = 0; b0_r = 16;
                b1_l = 4; b1_t = -12; b1_r = 32; b1_b = 16;
            } else {
                b0_l = -16; b0_r = 0;
                b1_l = -32; b1_t = -12; b1_r = -4; b1_b = 16;
            }
        }
    }

    /* Step 1: sub_800BFEC (boss attack hitbox[1] hurts player) */
    if (has_hb1) {
        if (b5_rect_overlap(mk_x, mk_y, b1_l, b1_t, b1_r, b1_b, px, py, p0_l, p0_t, p0_r, p0_b)) {
            sn_entities_hurt_player(w, p, mk_x);
            return 0u;
        }
    }

    /* Step 2: sub_800C0E0 (player attack hitbox[1] hits boss hitbox[0]) */
    if (has_hb0 && b->invuln == 0u && sn_player_is_attacking(p)) {
        if (b5_rect_overlap(mk_x, mk_y, b0_l, b0_t, b0_r, b0_b, px, py, -8, -8, 8, 8)) {
            p->qSpeedAirX = (sn_s16)(-p->qSpeedAirX);
            p->qSpeedAirY = (sn_s16)(-p->qSpeedAirY);
            if ((b->state == SN_B5_COMBAT_IDLE || b->state == SN_B5_COVER) && !p->in_air) {
                if (b->state != SN_B5_COVER) {
                    /* Match Task_MechaKnucklesInit.inc _0804E794: reverse ground & re-negate airX */
                    p->qSpeedAirX = (sn_s16)(-p->qSpeedAirX);
                    p->qSpeedGround = (sn_s16)(-p->qSpeedGround);
                    sn_sfx_play(SN_SFX_BOSS_SLAM);
                    *out_next = SN_B5_COVER;
                    return 1u;
                }
                return 0u;
            }
            if (b->hp > 0u) {
                b->hp--;
            }
            b->invuln = 32u;
            sn_entities_spawn_particle(w, mk_x, mk_y, OBJ_SPR_EXPLOSION, 16u);
            if (b->hp == 0u) {
                *out_next = SN_B5_DEFEATED;
            } else {
                sn_sfx_play(SN_SFX_BOSS_HIT);
                *out_next = SN_B5_HIT;
            }
            return 1u;
        }
    }

    return 0u;
}

static sn_u8 s_b5_next_state;

void sn_boss_z5_step(SnBossZ5 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 ox;
    sn_s16 oy;
    sn_s16 oy_spawn;
    sn_s16 fy;
    sn_s16 px;
    sn_u8  do_trans = 0u;

    if (!act || !act->has_boss || act->zone_id != SN_ZONE_AIZ || b->state == SN_B5_DONE) {
        return;
    }

    b->anim_tick++;
    ox = act->boss_spawn_x;               /* 9256 */
    oy = act->boss_cam_y;                 /* 1008 */
    oy_spawn = (sn_s16)(oy + SN_VIRT_H);  /* 1168 */
    fy = act->boss_floor_y;               /* 1154 */
    px = (sn_s16)(p->qWorldX >> 8);
    sn_camera_get_active_view(&s_b5_view_x, &s_b5_view_y);

    if (b->state == SN_B5_IDLE) {
        /* SA1 entities_manager spawns region-36 MechaKnuckles (x=9256) at cam.x >= 8888 (9256-368) */
        if (p->cam.x >= act->boss_trigger_x) {
            b->qx = SN_Q(208);
            b->qy = -SN_Q(32);
            b->half_w = 0u;
            b->half_h = 0u;
            b5_enter_state(b, p, SN_B5_ACTIVATE, ox, oy_spawn);
            /* Fall through so Task_MechaKnucklesInit also executes on the spawn frame (GBA parity) */
        } else {
            return;
        }
    }

    /* Post-defeat capsule states (reuse shared SA1 Boss Capsule pattern) */
    if (b->state == SN_B5_CAPSULE_DROP) {
        b5_step_rockets(b, p, w);
        b5_step_parts(b, p, w);
        b->cap_qy += SN_Q(3);
        if ((sn_s16)(b->cap_qy >> 8) >= fy) {
            b->cap_qy = SN_Q((sn_s32)fy);
            b->state = SN_B5_CAPSULE_WAIT;
            sn_sfx_play(SN_SFX_BOSS_SLAM);
        }
        sn_entities_add_draw(w, b->cap_x, (sn_s16)(b->cap_qy >> 8), OBJ_SPR_CAPSULE, 0u);
        sn_entities_add_draw(w, b->cap_x, (sn_s16)((b->cap_qy >> 8) - 24), OBJ_SPR_CAPSULE_BTN, 0u);
        return;
    } else if (b->state == SN_B5_CAPSULE_WAIT) {
        sn_s16 cap_y = (sn_s16)(b->cap_qy >> 8);
        sn_s16 dx = (sn_s16)(px - b->cap_x);
        sn_s16 dy = (sn_s16)((sn_s16)(p->qWorldY >> 8) - (sn_s16)(cap_y - 18));
        b5_step_rockets(b, p, w);
        b5_step_parts(b, p, w);
        sn_entities_add_draw(w, b->cap_x, cap_y, OBJ_SPR_CAPSULE, 0u);
        sn_entities_add_draw(w, b->cap_x, (sn_s16)(cap_y - 24), OBJ_SPR_CAPSULE_BTN, 0u);
        if (dx >= -24 && dx <= 24 && dy >= -26 && dy <= 24) {
            b->state = SN_B5_DONE;
            p->act_cleared = 1u;
            p->qSpeedAirY = -0x0400;
            sn_entities_spawn_particle(w, b->cap_x, (sn_s16)(cap_y - 20), OBJ_SPR_EXPLOSION, 16u);
            sn_sfx_play(SN_SFX_GOAL_CLEAR);
        }
        return;
    }

    s_b5_next_state = b->state;

    /* 1. Per-state update function (sBoss5ProcData[state].knuxPlayerFn) */
    if (b->state == SN_B5_ACTIVATE) {
        p->cam.min_x = p->cam.x;
        if (p->cam.max_y > oy_spawn) {
            p->cam.max_y--;
        } else if (p->cam.max_y < oy_spawn) {
            p->cam.max_y++;
        }
        if (p->cam.min_y > oy) {
            p->cam.min_y--;
        } else if (p->cam.min_y < oy) {
            p->cam.min_y++;
        }
        if (px >= (sn_s16)(ox + 32)) {
            s_b5_next_state = SN_B5_INTRO_PAN;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_INTRO_PAN) {
        if (p->cam.min_x < ox) {
            p->cam.min_x++;
        }
        if (p->cam.max_y > oy_spawn) {
            p->cam.max_y--;
        } else if (p->cam.max_y < oy_spawn) {
            p->cam.max_y++;
        }
        if (p->cam.min_y > oy) {
            p->cam.min_y--;
        } else if (p->cam.min_y < oy) {
            p->cam.min_y++;
        }
        if (p->cam.min_x >= ox && p->cam.max_y <= oy_spawn) {
            s_b5_next_state = SN_B5_INTRO_READY;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_INTRO_READY) {
        s_b5_next_state = SN_B5_ACTIVATE_2;
        do_trans = 1u;
    } else if (b->state == SN_B5_ACTIVATE_2) {
        if (b->timer > 0u) {
            b->timer--;
        }
        if (b->timer == 0u) {
            s_b5_next_state = SN_B5_INTRO_REACT;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_INTRO_REACT) {
        if (b->timer > 0u) {
            b->timer--;
        }
        if (b->timer == 0u) {
            p->cutscene_lock = 0u;
            s_b5_next_state = SN_B5_COMBAT_IDLE;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_COMBAT_IDLE) {
        sn_s16 t = (sn_s16)b->timer;
        b->timer--;
        if (t <= 0) {
            s_b5_next_state = b5_pick_next_state(b, p, ox);
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_SPIN_JUMP) {
        if (b->qvy >= 0) {
            s_b5_next_state = SN_B5_GLIDE;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_GLIDE) {
        sn_s16 mk_x = (sn_s16)(ox + (sn_s16)(b->qx >> 8));
        sn_s16 dx = (sn_s16)(px - mk_x);
        if (b->qvy < 0x0080) {
            b->qvy = (sn_s16)(b->qvy + 0x0018);
        } else {
            b->qvy = (sn_s16)(b->qvy - 0x0018);
        }
        if ((b->flags & 0x000Cu) != 0u ||
            (b->qvx < 0 && dx > 32) ||
            (b->qvx > 0 && dx < -32)) {
            s_b5_next_state = SN_B5_LAND;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_LAND) {
        if (b->flags & 0x0001u) {
            s_b5_next_state = SN_B5_LAND_2;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_LAND_2 || b->state == SN_B5_COVER ||
               b->state == SN_B5_PUNCH_2 || b->state == SN_B5_LAUNCH_ROCKET_2) {
        if (b->timer > 0u) {
            b->timer--;
        }
        if (b->timer == 0u) {
            s_b5_next_state = b5_pick_next_state(b, p, ox);
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_SPINDASH) {
        sn_s16 t = (sn_s16)b->timer;
        b->timer--;
        if (t <= 0) {
            s_b5_next_state = SN_B5_SPIN_DASH_RUN;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_SPIN_DASH_RUN) {
        if ((b->flags & 0x000Cu) != 0u) {
            s_b5_next_state = SN_B5_COMBAT_IDLE;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_PUNCH) {
        if (b->timer > 0u) {
            b->timer--;
        }
        if (b->timer == 0u) {
            s_b5_next_state = SN_B5_PUNCH_2;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_LAUNCH_ROCKET) {
        if (b->timer > 0u) {
            b->timer--;
        }
        if (b->timer == 0u) {
            s_b5_next_state = SN_B5_LAUNCH_ROCKET_2;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_HIT) {
        if (b->hp == SN_BOSS_Z5_PHASE2_HP) {
            b5_spawn_blast_particle(b, w, ox, oy_spawn);
        }
        if (b->flags & 0x0001u) {
            s_b5_next_state = SN_B5_HIT_2;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_HIT_2) {
        if (b->hp == SN_BOSS_Z5_PHASE2_HP) {
            b5_spawn_blast_particle(b, w, ox, oy_spawn);
        }
        if (b->timer > 0u) {
            b->timer--;
        }
        if (b->timer == 0u) {
            s_b5_next_state = b5_pick_next_state(b, p, ox);
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_DEFEATED) {
        b5_spawn_blast_particle(b, w, ox, oy_spawn);
        if (b->flags & 0x0004u) {
            b->qvx = (sn_s16)(-b->qvx);
        }
        if (b->flags & 0x0008u) {
            b->qvx = (sn_s16)(-b->qvx);
        }
        if (b->flags & 0x0001u) {
            s_b5_next_state = SN_B5_DEFEATED_2;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_DEFEATED_2) {
        sn_s16 t = (sn_s16)b->timer;
        b5_spawn_blast_particle(b, w, ox, oy_spawn);
        b->timer--;
        if (t <= 0) {
            s_b5_next_state = SN_B5_DEFEATED_3;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_DEFEATED_3) {
        b5_spawn_blast_particle(b, w, ox, oy_spawn);
        if ((b->anim_tick & 7u) == 0u) {
            b5_spawn_parts(b, ox, oy_spawn);
            s_b5_next_state = SN_B5_EGGMOBILE;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_EGGMOBILE) {
        if ((sn_s16)(b->qx >> 8) <= 120) {
            b->qx = SN_Q(120);
            s_b5_next_state = SN_B5_EGGMOBILE_2;
            do_trans = 1u;
        }
    } else if (b->state == SN_B5_EGGMOBILE_2) {
        if (b->timer > 0u) {
            b->timer--;
        }
        if (b->timer == 0u) {
            sn_u8 df = b->draw_flags;
            b->cap_x = (sn_s16)(ox + 120);
            b->cap_qy = SN_Q((sn_s32)oy + 8);
            df = (sn_u8)(df & (sn_u8)(~SN_B5_DF_DRAW_EGG));
            b->draw_flags = df;
            b->state = SN_B5_CAPSULE_DROP;
            b5_step_rockets(b, p, w);
            b5_step_parts(b, p, w);
            return;
        }
    }

    /* 2. Integrate, wall clamp, floor snap (Task_MechaKnucklesInit.inc order) */
    b5_integrate(b);
    if (!(b->draw_flags & SN_B5_DF_NO_WALL)) {
        b5_clamp_walls(b);
    }
    if (!(b->draw_flags & SN_B5_DF_NO_FLOOR)) {
        b5_snap_floor(b, oy_spawn, fy);
    }

    /* 3. Player collision (sub_800BFEC then sub_800C0E0) */
    if (b5_check_collision(b, p, w, ox, oy_spawn, &s_b5_next_state)) {
        do_trans = 1u;
    }

    /* 4. Invuln countdown (only ticks when next_state is NOT HIT or HIT_2, per .inc ASM) */
    if (b->invuln > 0u && s_b5_next_state != SN_B5_HIT && s_b5_next_state != SN_B5_HIT_2) {
        b->invuln--;
    }

    /* 5. Presentation camera framing + sprite draw + rockets/debris */
    if (b->state >= SN_B5_INTRO_PAN && b->state <= SN_B5_EGGMOBILE_2) {
        sn_s16 mk_x = (sn_s16)(ox + (sn_s16)(b->qx >> 8));
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP), mk_x, fy);
    }
    b5_draw_boss(b, w, ox, oy_spawn);
    b5_step_rockets(b, p, w);
    b5_step_parts(b, p, w);

    /* 6. Commit state transition at end of frame (SA1 Task_MechaKnucklesInit order) */
    if (do_trans) {
        b5_enter_state(b, p, s_b5_next_state, ox, oy_spawn);
    }
}
