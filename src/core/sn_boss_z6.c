#include "sn_boss_z6.h"
#include "sn_math.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 6 Boss: Egg Snake (Cosmic Angel Zone Act 2).
 * Lifted from GBA Sonic Advance (Europe, ASOP) ROM tables:
 *   - 0x084ACEE4: post-hit rush angular speed cap[9]
 *   - 0x084ACEF6: laser volley cooldown[9]
 *   - 0x084ACF08: upright vulnerable window[4]
 *   - sa2-main boss_6_egg_snake.c + all 4 NONMATCH .inc ASM files
 *     (CreateEntity_EggSnake, Task_EggSnakeInit, Task_8032370, Task_8033AA0).
 *
 * Arena & Spawn:
 *   - MapEntity origin: (10112, 1920), trigger cam.x >= 9744.
 *   - Bosses_SetCamBounds(1792, 1952, 9968, 10288).
 *   - 9 bouncy bridge segments at X = 10000..10256 (32 px spacing), Y = 1920 + seg_y[i].
 *   - Lower defeat floor at Y = 2356 (act->boss_floor_y).
 *   - 8 hits Normal (hits 0 -> 8; defeated when hits > 7).
 */

#ifndef SN_ZONE_Z6
#define SN_ZONE_Z6 5u
#endif

#if defined(SN_BGM_BOSS_6)
#define SN_B6_BGM SN_BGM_BOSS_6
#else
#define SN_B6_BGM SN_BGM_BOSS_1
#endif

/* SA1 Europe ROM 0x084ACEE4: Q8.8 angular speed cap during 120f post-hit rush (hits 0..8) */
static const sn_s16 k_b6_speed_cap[9] = {
    512, 512, 512, 512, 563, 614, 1536, 2304, 2304
};

/* SA1 Europe ROM 0x084ACEF6: laser volley cooldown frames after 3-shot burst (hits 0..8) */
static const sn_u16 k_b6_laser_cd[9] = {
    600u, 600u, 600u, 600u, 499u, 428u, 375u, 300u, 300u
};

/* SA1 Europe ROM 0x084ACF08: upright vulnerable window durations (frames) */
static const sn_u16 k_b6_vuln_win[4] = {
    480u, 300u, 180u, 90u
};

/* 16-bit reciprocal table ceil(1024/d) for d=2..9 (avoids C9H_divls in bridge loop) */
static const sn_u16 k_b6_recip10[10] = {
    0u, 0u, 512u, 342u, 256u, 205u, 171u, 147u, 128u, 114u
};

/* SA1 sprite.c sub_8004418 octant base table */
static const sn_u8 k_b6_atan_oct[8] = {
    1u, 0u, 2u, 3u, 6u, 7u, 5u, 4u
};

/* SA1 sub_80327C4 4 flying defeat spike offsets and X velocities */
static const sn_s8 k_b6_spike_dx[4] = { 0, 16, -16, -16 };
static const sn_s8 k_b6_spike_dy[4] = { 0, 16, 16, 16 };
static const sn_s16 k_b6_spike_vx[4] = { -0x0100, -0x0400, 0x0200, 0x0080 };

/* SA1 Europe ROM anim durations (frames before ANIM_OVER 0x4000 fires on next call):
 *   Anim 662 (body):   var 0=8, var 1=8, var 2=5, var 3=5
 *   Anim 660 (eggman): var 0=1, var 1=36, var 2=24, var 3=1, var 4=36, var 5=24 */
static const sn_u8 k_b6_body_dur[4] = { 8u, 8u, 5u, 5u };
static const sn_u8 k_b6_egg_dur[6]  = { 1u, 36u, 24u, 1u, 36u, 24u };

/* Module-scope active 160x120 NGPC view coordinates (avoid &local out-pointers in large funcs) */
static sn_s16 s_b6_view_x;
static sn_s16 s_b6_view_y;

/* Inline truncating division num / den for |num| <= 256 and den in 1..9 (zero calls/C9H_divls) */
#define B6_DIV_BRIDGE(num, den) \
    (((den) <= 1u) ? (num) : \
     (((num) < 0) ? (sn_s16)(0 - (sn_s16)(((sn_u16)((sn_u16)(-(num)) * k_b6_recip10[(den)])) >> 10)) \
                  : (sn_s16)(((sn_u16)((sn_u16)(num) * k_b6_recip10[(den)])) >> 10)))

/* SA1 sprite.c sub_8004418: 10-bit vector-to-angle (0..1023, or -1 if 0,0) */
static sn_s16 b6_atan2(sn_s16 x, sn_s16 y) {
    sn_u8  idx = 0u;
    sn_u8  oct;
    sn_u16 ux;
    sn_u16 uy;
    sn_u16 frac;
    sn_u16 res;

    if ((x | y) == 0) {
        return -1;
    }
    if (x <= 0) {
        x = (sn_s16)(-x);
        idx = 4u;
    }
    if (y <= 0) {
        y = (sn_s16)(-y);
        idx = (sn_u8)(idx + 2u);
    }
    ux = (sn_u16)x;
    uy = (sn_u16)y;
    if (ux >= uy) {
        sn_u16 num = (sn_u16)(uy << 7);
        frac = (ux == 0u) ? num : (sn_u16)(num / ux);
    } else {
        sn_u16 num = (sn_u16)(ux << 7);
        idx = (sn_u8)(idx + 1u);
        frac = (uy == 0u) ? num : (sn_u16)(num / uy);
    }
    oct = k_b6_atan_oct[idx];
    if (oct & 1u) {
        frac = (sn_u16)(128u - frac);
    }
    res = (sn_u16)((frac + (sn_u16)((sn_u16)oct << 7)) & 0x03FFu);
    return (sn_s16)res;
}

static int b6_hb_overlap(sn_s16 x0, sn_s16 y0, sn_s8 l0, sn_s8 t0, sn_s8 r0, sn_s8 b0,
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

static void b6_set_body_var(SnBossZ6 *b, sn_u8 v) {
    b->body_var = v;
    b->body_anim_t = 0u;
    b->body_anim_over = 0u;
}

static void b6_set_egg_var(SnBossZ6 *b, sn_u8 v) {
    b->egg_var = v;
    b->egg_anim_t = 0u;
    b->egg_anim_over = 0u;
}

static void b6_tick_body_anim(SnBossZ6 *b) {
    sn_u8 t;
    sn_u8 dur;
    if (b->body_anim_over) {
        return;
    }
    t = (sn_u8)(b->body_anim_t + 1u);
    b->body_anim_t = t;
    dur = (b->body_var < 4u) ? k_b6_body_dur[b->body_var] : 5u;
    if (t > dur) {
        b->body_anim_over = 1u;
    }
}

static void b6_tick_egg_anim(SnBossZ6 *b) {
    sn_u8 t;
    sn_u8 dur;
    if (b->egg_anim_over) {
        return;
    }
    t = (sn_u8)(b->egg_anim_t + 1u);
    b->egg_anim_t = t;
    dur = (b->egg_var < 6u) ? k_b6_egg_dur[b->egg_var] : 1u;
    if (t > dur) {
        b->egg_anim_over = 1u;
    }
}

static void b6_tick_outro_egg_anim(SnBossZ6 *b) {
    sn_u8 t;
    sn_u8 dur = 0u;
    if (b->egg_anim_over) {
        return;
    }
    /* SA1 anim 694: var 7 = 11f END, var 9 = 10f END; var 4/6 loop forever */
    if (b->egg_var == 7u) {
        dur = 11u;
    } else if (b->egg_var == 9u) {
        dur = 10u;
    } else {
        return;
    }
    t = (sn_u8)(b->egg_anim_t + 1u);
    b->egg_anim_t = t;
    if (t > dur) {
        b->egg_anim_over = 1u;
    }
}

void sn_boss_z6_init(SnBossZ6 *b, const SnActDesc *act) {
    sn_u8 i;
    (void)act;
    b->state = SN_B6_IDLE;
    b->sub = 0u;
    b->hits = 0u;
    b->hits_snap = 0u;
    b->invuln = 0u;
    b->combat_ready = 0u;
    b->hide_eggman = 0u;
    b->body_var = 3u;
    b->hb_body_var = 3u;
    b->body_anim_t = 0u;
    b->body_anim_over = 0u;
    b->egg_var = 3u;
    b->egg_anim_t = 0u;
    b->egg_anim_over = 0u;
    b->egg_hflip = 0u;
    b->anim_tick = 0u;
    b->stood_seg = 0xFFu;
    b->timer = 0x0078u;
    b->angle = 0;
    b->ang_spd = 0x0200;
    b->ang_acc = 0;
    b->ang_cap = 0x0200;
    b->rel_x = 0;
    b->rel_y = 0;
    b->outro_ox = 0;
    b->outro_oy = 0;
    b->qx = SN_Q(16);
    b->qy = 0;
    b->qvx = 0;
    b->qvy = 0;

    for (i = 0u; i < SN_B6_NUM_SEGS; ++i) {
        b->seg_y[i] = 0;
    }
    b->mgr_active = 0u;
    b->mgr_mode = 0u;
    b->mgr_slam_idx = 0u;
    b->mgr_stand_idx = 0u;
    b->mgr_slam_down = 0u;
    b->mgr_destroyed = 0u;
    b->mgr_blink = 0u;
    b->prev_in_air = 0u;
    b->mgr_max_dep = 0;
    b->mgr_vel = 0;
    b->prev_air_vy = 0;

    b->laser_cd = 600u;
    b->laser_cnt = 0u;
    b->laser_anim_t = 0u;
    b->laser_over = 0u;
    b->laser_vflip = 0u;
    b->pr_active_cnt = 0u;
    b->seg_nonzero = 0u;
    b->seg_settled = 0u;
    for (i = 0u; i < SN_B6_MAX_PROJS; ++i) {
        b->pr_active[i] = 0u;
        b->pr_qx[i] = 0;
        b->pr_qy[i] = 0;
        b->pr_qvx[i] = 0;
        b->pr_qvy[i] = 0;
    }
    b->scr2_wx = 0;
    b->scr2_wy = 0;
    b->scr2_frame = 0u;
    b->scr2_vflip = 0u;
    b->scr2_visible = 0u;
    b->scr2_active = 0u;
}

/*
 * SA1 Task_8033AA0 (.inc verified) + Task_8034098:
 * 9 bouncy bridge segments with both NONMATCH ASM fixes:
 *   (a) Rebound top clamp uses <= -(mgr_max_dep / 2) and checks seg_y[mgr_slam_idx] in !stood branch.
 *   (b) Standing depression neighbor loop keeps a separate denom temp without mutating stand_idx.
 * Uses boss grounding ownership p->on_platform = 2u so sn_entities_step never clobbers bridge standing.
 */
static void b6_step_bridge(SnBossZ6 *b, SnPlayerState *p, sn_s16 spawn_x, sn_s16 spawn_y) {
    sn_s16 prev_stand_y = 0;
    sn_u8  i;
    sn_u8  stood = 0u;
    sn_u8  stand_idx = 0u;
    sn_s16 max_dep;
    sn_s16 half_dep;

    if (b->mgr_active == 0u) {
        return;
    }
    if (b->mgr_active == 1u) {
        /* SA1 Task_8033924: init bridge and snapshot sPlayerSpeedState */
        b->mgr_active = 2u;
        b->prev_in_air = p->in_air;
        b->prev_air_vy = p->qSpeedAirY;
        return;
    }

    b->mgr_blink++;

    /* Fast-path untouched flat bridge when player cannot land this frame (bit-exact to full path) */
    if (b->mgr_destroyed == 0u && b->mgr_mode == 0u && b->seg_nonzero == 0u &&
        p->on_platform != 2u && (p->qSpeedAirY < 0 || p->dead_timer != 0u || p->ia_override != 0u)) {
        b->seg_settled = 0u;
        b->prev_in_air = p->in_air;
        b->prev_air_vy = p->qSpeedAirY;
        return;
    }

    if (b->mgr_destroyed == 0u) {
        if (p->dead_timer == 0u && !p->ia_override && p->qSpeedAirY >= 0) {
            sn_s32 pqy = p->qWorldY;
            sn_s16 py_fl = (sn_s16)(pqy >> 8);
            if (py_fl >= (sn_s16)(spawn_y - 48) && py_fl <= (sn_s16)(spawn_y + 64)) {
            sn_s16 off_x = 6;
            sn_s16 off_y = 14;
            sn_s32 pqx = p->qWorldX;
            sn_s16 px_fl = (sn_s16)(pqx >> 8);
            sn_s16 px_cl = px_fl;
            sn_s16 py_cl = py_fl;
            sn_s16 p_l_px;
            sn_s16 p_r_px;
            sn_s16 p_t_px;
            sn_s16 p_b_px;
            sn_s16 sx = (sn_s16)(spawn_x - 112);

            if ((pqx & 0xFFL) != 0L) {
                px_cl = (sn_s16)(px_cl + 1);
            }
            if ((pqy & 0xFFL) != 0L) {
                py_cl = (sn_s16)(py_cl + 1);
            }
            if (p->off_x != 0) {
                off_x = (sn_s16)p->off_x;
            }
            if (p->off_y != 0) {
                off_y = (sn_s16)p->off_y;
            }
            p_r_px = (sn_s16)(px_fl + off_x);
            p_l_px = (sn_s16)(px_cl - off_x);
            p_b_px = (sn_s16)(py_fl + off_y);
            p_t_px = (sn_s16)(py_cl - off_y);

            {
            sn_s16 rel_l = (sn_s16)(p_l_px - (sn_s16)(spawn_x - 99));
            i = (rel_l > 0) ? (sn_u8)(rel_l >> 5) : 0u;
            sx = (sn_s16)((spawn_x - 112) + (sn_s16)((sn_u16)i << 5));
            for (; i < SN_B6_NUM_SEGS; ++i, sx = (sn_s16)(sx + 32)) {
                sn_s16 sy;
                if ((sn_s16)(sx + 13) < p_l_px) {
                    continue;
                }
                if ((sn_s16)(sx - 13) > p_r_px) {
                    break;
                }
                sy = (sn_s16)(spawn_y + b->seg_y[i]);
                if ((sn_s16)(sy - 13) <= p_b_px && (sn_s16)(sy + 13) >= p_t_px) {
                    sn_u8 was_on = (sn_u8)(p->on_platform == 2u && b->stood_seg == i);
                    sn_s16 snap_off_y = off_y;
                    sn_s32 frac = pqy & 0xFFL;
                    sn_s32 new_qy = SN_Q((sn_s32)((sy - 13) - snap_off_y)) + frac;

                    p->on_platform = 2u;
                    p->in_air = 0u;
                    if (!was_on) {
                        /* SA1 sub_8021BE0: restore standing offsets after saving pre-land snap_off_y */
                        p->jumping = 0u;
                        p->spring_state = 0u;
                        p->rolling = 0u;
                        p->hurt_air = 0u;
                        p->airdash_used = 0u;
                        p->enemy_chain = 0u;
                        p->off_x = 6;
                        p->off_y = 14;
                        p->qSpeedGround = p->qSpeedAirX;
                        p->rotation = 0u;
                        p->ground_mode = 0u;
                    }
                    p->qSpeedAirY = 0;
                    p->qWorldY = new_qy;
                    b->stood_seg = i;
                    stood = 1u;
                    stand_idx = i;
                    prev_stand_y = b->seg_y[i];
                    break;
                }
            }
            }
            }
        }
        if (!stood && p->on_platform == 2u && !p->ia_override) {
            p->on_platform = 0u;
            p->pushing = 0u;
            p->in_air = 1u;
            b->stood_seg = 0xFFu;
        }
    } else {
        /* Bridge destroyed: stop once player lands on lower floor */
        if (p->on_platform == 2u && !p->ia_override) {
            p->on_platform = 0u;
            b->stood_seg = 0xFFu;
        }
        if (!p->in_air && p->on_platform == 0u) {
            b->mgr_active = 0u;
            return;
        }
    }

    if (stood) {
        sn_u8 prev_stand_idx = b->mgr_stand_idx;
        b->seg_nonzero = 1u;
        b->mgr_stand_idx = stand_idx;
        max_dep = (stand_idx == 0u || stand_idx == 8u) ? 8 : 16;

        if (b->prev_in_air && b->prev_air_vy > SN_Q(4)) {
            sn_s16 slam_v = (sn_s16)(b->prev_air_vy >> 8);
            b->seg_settled = 0u;
            b->mgr_mode = 2u;
            b->mgr_slam_idx = stand_idx;
            b->mgr_slam_down = 0xFFu;
            if (max_dep != 8) {
                max_dep = (sn_s16)(max_dep << 1);
            }
            b->mgr_max_dep = max_dep;
            for (i = 0u; i < SN_B6_NUM_SEGS; ++i) {
                if (i == stand_idx) {
                    sn_s16 v;
                    b->mgr_vel = slam_v;
                    v = (sn_s16)(b->seg_y[i] + slam_v);
                    if (v > max_dep) {
                        v = max_dep;
                    }
                    b->seg_y[i] = v;
                } else {
                    b->seg_y[i] = 0;
                }
            }
        } else if (b->mgr_mode == 2u) {
            sn_s16 vel = b->mgr_vel;
            sn_s16 cur = b->seg_y[stand_idx];
            sn_s16 cur1;
            sn_s16 cur2;
            b->seg_settled = 0u;
            cur = (sn_s16)(cur + vel);
            if (cur >= b->mgr_max_dep) {
                cur = b->mgr_max_dep;
                b->mgr_vel = (sn_s16)(1 - vel);
                b->mgr_slam_down = 0u;
            }
            half_dep = (sn_s16)(b->mgr_max_dep >> 1);
            /* NONMATCH fix (a): ARM cmn r0, r1 -> cur <= -half_dep */
            if (cur <= (sn_s16)(-half_dep)) {
                cur = (sn_s16)(-half_dep);
                b->mgr_mode = 1u;
            }
            b->seg_y[stand_idx] = cur;

            /* Only neighbors at distance d=1,2 are updated (lossless unroll of 9-iter loop) */
            cur1 = (sn_s16)(cur - B6_DIV_BRIDGE(cur, 3u));
            cur2 = (sn_s16)(cur - B6_DIV_BRIDGE((sn_s16)(cur + cur), 3u));
            if (stand_idx >= 1u) b->seg_y[stand_idx - 1u] = cur1;
            if (stand_idx >= 2u) b->seg_y[stand_idx - 2u] = cur2;
            if (stand_idx <= 7u) b->seg_y[stand_idx + 1u] = cur1;
            if (stand_idx <= 6u) b->seg_y[stand_idx + 2u] = cur2;
            if (b->seg_y[0] > 8) b->seg_y[0] = 8;
            if (b->seg_y[8] > 8) b->seg_y[8] = 8;
        } else if (b->mgr_mode == 1u && prev_stand_idx == stand_idx && b->seg_settled != 0u) {
            /* Bridge already at exact standing equilibrium for this segment (zero muls/loops) */
        } else {
            sn_s16 cur = b->seg_y[stand_idx];
            sn_u8  changed = 0u;
            b->mgr_mode = 1u;
            if (cur < 0) {
                cur = (sn_s16)(cur + 2);
            } else {
                cur = (sn_s16)(cur + 1);
            }
            if (cur > max_dep) {
                cur = max_dep;
            }
            if (cur != prev_stand_y) {
                changed = 1u;
            }
            b->seg_y[stand_idx] = cur;

            /* NONMATCH fix (b): keep separate denom temp without mutating stand_idx */
            {
            sn_s16 *seg_y = b->seg_y;
            sn_u16 acur = (sn_u16)((cur < 0) ? (sn_s16)(-cur) : cur);
            sn_u16 step_l = (sn_u16)(acur * k_b6_recip10[stand_idx + 1u]);
            sn_u16 step_r = (sn_u16)(acur * k_b6_recip10[9u - stand_idx]);
            sn_u16 acc = 0u;
            sn_u8  neg = (sn_u8)(cur < 0);
            i = stand_idx;
            while (i > 0u) {
                sn_s16 tgt = 0;
                sn_s16 sy_i;
                i--;
                sy_i = seg_y[i];
                if (acur != 0u) {
                    sn_s16 q;
                    acc = (sn_u16)(acc + step_l);
                    q = (sn_s16)(acc >> 10);
                    tgt = neg ? (sn_s16)(cur + q) : (sn_s16)(cur - q);
                }
                if (tgt > sy_i) {
                    seg_y[i] = (sn_s16)(sy_i + 1);
                    changed = 1u;
                } else if (tgt < sy_i) {
                    seg_y[i] = (sn_s16)(sy_i - 1);
                    changed = 1u;
                }
            }
            acc = 0u;
            for (i = (sn_u8)(stand_idx + 1u); i < SN_B6_NUM_SEGS; ++i) {
                sn_s16 tgt = 0;
                sn_s16 sy_i = seg_y[i];
                if (acur != 0u) {
                    sn_s16 q;
                    acc = (sn_u16)(acc + step_r);
                    q = (sn_s16)(acc >> 10);
                    tgt = neg ? (sn_s16)(cur + q) : (sn_s16)(cur - q);
                }
                if (tgt > sy_i) {
                    seg_y[i] = (sn_s16)(sy_i + 1);
                    changed = 1u;
                } else if (tgt < sy_i) {
                    seg_y[i] = (sn_s16)(sy_i - 1);
                    changed = 1u;
                }
            }
            }
            if (b->seg_y[0] > 8) {
                b->seg_y[0] = 8;
                changed = 1u;
            }
            if (b->seg_y[8] > 8) {
                b->seg_y[8] = 8;
                changed = 1u;
            }
            b->seg_settled = changed ? 0u : 1u;
        }

        {
            sn_s16 dy_seg = (sn_s16)(b->seg_y[stand_idx] - prev_stand_y);
            sn_s32 qy_p = p->qWorldY;
            qy_p = qy_p + SN_Q((sn_s32)(1 + dy_seg));
            p->qWorldY = qy_p;
        }
    } else {
        b->seg_settled = 0u;
        if (b->mgr_mode == 2u) {
            sn_u8 sidx = b->mgr_slam_idx;
            sn_s16 vel = b->mgr_vel;
            sn_s16 cur = b->seg_y[sidx];
            sn_s16 cur1;
            sn_s16 cur2;
            cur = (sn_s16)(cur + vel);
            if (cur >= b->mgr_max_dep) {
                cur = b->mgr_max_dep;
                b->mgr_vel = (sn_s16)(1 - vel);
                b->mgr_slam_down = 0u;
            }
            half_dep = (sn_s16)(b->mgr_max_dep >> 1);
            /* NONMATCH fix (a): check seg_y[sidx] <= -half_dep */
            if (cur <= (sn_s16)(-half_dep)) {
                cur = (sn_s16)(-half_dep);
                b->mgr_vel = 0;
                b->mgr_mode = 0u;
            }
            b->seg_y[sidx] = cur;

            cur1 = (sn_s16)(cur - B6_DIV_BRIDGE(cur, 3u));
            cur2 = (sn_s16)(cur - B6_DIV_BRIDGE((sn_s16)(cur + cur), 3u));
            if (sidx >= 1u) b->seg_y[sidx - 1u] = cur1;
            if (sidx >= 2u) b->seg_y[sidx - 2u] = cur2;
            if (sidx <= 7u) b->seg_y[sidx + 1u] = cur1;
            if (sidx <= 6u) b->seg_y[sidx + 2u] = cur2;
            if (b->seg_y[0] > 8) b->seg_y[0] = 8;
            if (b->seg_y[8] > 8) b->seg_y[8] = 8;
        } else if (b->seg_nonzero != 0u) {
            sn_u8 sidx = b->mgr_stand_idx;
            sn_s16 cur = b->seg_y[sidx];
            sn_u8 any_nz = 0u;
            b->mgr_mode = 0u;
            if (cur > 0) {
                cur = (sn_s16)(cur - 1);
            }
            if (cur < 0) {
                cur = (sn_s16)(cur + 2);
                if (cur > 0) {
                    cur = 0;
                }
            }
            b->seg_y[sidx] = cur;
            if (cur != 0) any_nz = 1u;

            {
            sn_s16 *seg_y = b->seg_y;
            sn_u16 acur = (sn_u16)((cur < 0) ? (sn_s16)(-cur) : cur);
            sn_u16 step_l = (sn_u16)(acur * k_b6_recip10[sidx + 1u]);
            sn_u16 step_r = (sn_u16)(acur * k_b6_recip10[9u - sidx]);
            sn_u16 acc = 0u;
            sn_u8  neg = (sn_u8)(cur < 0);
            i = sidx;
            while (i > 0u) {
                sn_s16 tgt = 0;
                sn_s16 sy_i;
                i--;
                sy_i = seg_y[i];
                if (acur != 0u) {
                    sn_s16 q;
                    acc = (sn_u16)(acc + step_l);
                    q = (sn_s16)(acc >> 10);
                    tgt = neg ? (sn_s16)(cur + q) : (sn_s16)(cur - q);
                }
                if (tgt > sy_i) {
                    sy_i = (sn_s16)(sy_i + 1);
                    seg_y[i] = sy_i;
                } else if (tgt < sy_i) {
                    sy_i = (sn_s16)(sy_i - 1);
                    seg_y[i] = sy_i;
                }
                if (i == 0u && sy_i > 8) {
                    sy_i = 8;
                    seg_y[0] = 8;
                }
                if (sy_i != 0) any_nz = 1u;
            }
            acc = 0u;
            for (i = (sn_u8)(sidx + 1u); i < SN_B6_NUM_SEGS; ++i) {
                sn_s16 tgt = 0;
                sn_s16 sy_i = seg_y[i];
                if (acur != 0u) {
                    sn_s16 q;
                    acc = (sn_u16)(acc + step_r);
                    q = (sn_s16)(acc >> 10);
                    tgt = neg ? (sn_s16)(cur + q) : (sn_s16)(cur - q);
                }
                if (tgt > sy_i) {
                    sy_i = (sn_s16)(sy_i + 1);
                    seg_y[i] = sy_i;
                } else if (tgt < sy_i) {
                    sy_i = (sn_s16)(sy_i - 1);
                    seg_y[i] = sy_i;
                }
                if (i == 8u && sy_i > 8) {
                    sy_i = 8;
                    seg_y[8] = 8;
                }
                if (sy_i != 0) any_nz = 1u;
            }
            }
            b->seg_nonzero = any_nz;
        }
    }

    b->prev_in_air = p->in_air;
    b->prev_air_vy = p->qSpeedAirY;
}

/* Emit ONLY visible bridge segments on 160x120 screen within remaining 36-cell OAM budget (O(1) bounds, 0 staging) */
static void b6_draw_bridge(const SnBossZ6 *b, SnEntityWorld *w, sn_s16 spawn_x, sn_s16 spawn_y,
                           sn_s16 focus_x, sn_u8 max_segs) {
    sn_u8 i;
    sn_u8 lo;
    sn_u8 hi;
    sn_s16 sx0;
    sn_s16 sx;
    sn_s16 vx_lo;
    sn_s16 vx_hi;
    sn_s16 vy_lo;
    sn_s16 vy_hi;

    if (b->mgr_active < 2u || max_segs == 0u) {
        return;
    }
    if (b->mgr_destroyed && (b->mgr_blink & 1u)) {
        return;
    }

    if (s_b6_view_x != 0) {
        vx_lo = (sn_s16)(s_b6_view_x - 8);
        vx_hi = (sn_s16)(s_b6_view_x + SN_VIEW_W + 8);
        vy_lo = (sn_s16)(s_b6_view_y - 16);
        vy_hi = (sn_s16)(s_b6_view_y + SN_VIEW_H + 16);
    } else {
        vx_lo = (sn_s16)(spawn_x - 79);
        vx_hi = (sn_s16)(spawn_x + 79);
        vy_lo = (sn_s16)(spawn_y - 120);
        vy_hi = (sn_s16)(spawn_y + 120);
    }

    /* Fast Y early-out: bridge segments only deviate [-16..+32] from spawn_y */
    if ((sn_s16)(spawn_y + 32) < vy_lo || (sn_s16)(spawn_y - 16) > vy_hi) {
        return;
    }

    sx0 = (sn_s16)(spawn_x - 112);
    {
        sn_s16 rel_l = (sn_s16)(vx_lo - sx0);
        sn_s16 rel_r = (sn_s16)(vx_hi - sx0);
        if (rel_r < 0) {
            return;
        }
        lo = (rel_l > 0) ? (sn_u8)((rel_l + 31) >> 5) : 0u;
        hi = (sn_u8)((rel_r >> 5) + 1);
        if (hi > SN_B6_NUM_SEGS) {
            hi = SN_B6_NUM_SEGS;
        }
    }
    if (lo >= hi) {
        return;
    }

    while ((sn_u8)(hi - lo) > max_segs) {
        sn_s16 dl = (sn_s16)((sn_s16)(sx0 + (sn_s16)((sn_u16)lo << 5)) - focus_x);
        sn_s16 dr = (sn_s16)((sn_s16)(sx0 + (sn_s16)((sn_u16)(hi - 1u) << 5)) - focus_x);
        if (dl < 0) dl = (sn_s16)(-dl);
        if (dr < 0) dr = (sn_s16)(-dr);
        if (dl > dr) {
            lo++;
        } else {
            hi--;
        }
    }

    sx = (sn_s16)(sx0 + (sn_s16)((sn_u16)lo << 5));
    for (i = lo; i < hi; ++i, sx = (sn_s16)(sx + 32)) {
        sn_s16 sy = (sn_s16)(spawn_y + b->seg_y[i]);
        if (sy >= vy_lo && sy <= vy_hi) {
            /* Align 16x16 sprite top (dy=-8) with physics standing top (-13): draw at sy - 5 */
            sn_entities_add_draw(w, sx, (sn_s16)(sy - 5), OBJ_SPR_BOSS6_SEG, 0u);
        }
    }
}

/* SA1 sub_8031D88 + Coll_Player_Bosses_2_6 */
static void b6_check_body_collision(SnBossZ6 *b, SnPlayerState *p, SnEntityWorld *w,
                                    sn_s16 wx, sn_s16 wy) {
    sn_s16 px;
    sn_s16 py;
    sn_s16 dx;
    sn_s16 dy;
    sn_s8  p0_l;
    sn_s8  p0_t;
    sn_s8  p0_r;
    sn_s8  p0_b;

    if (b->invuln != 0u || p->dead_timer > 0u) {
        return;
    }

    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    /* Lossless AABB early-out: max player hb1 is [-48..48, -42..33], boss is [-24..24, -32..24] */
    dx = (sn_s16)(px - wx);
    if (dx < -74 || dx > 74) {
        return;
    }
    dy = (sn_s16)(py - wy);
    if (dy < -72 || dy > 72) {
        return;
    }

    /* Weakpoint hb[0]=(-18,-32,18,-12) ACTIVE ONLY on latched hb_body_var == 2 during airborne attack */
    if (b->hb_body_var == 2u && p->in_air && sn_player_hb1_active(p)) {
        sn_s8 p1_l = sn_player_hb1_l(p);
        sn_s8 p1_t = sn_player_hb1_t(p);
        sn_s8 p1_r = sn_player_hb1_r(p);
        sn_s8 p1_b = sn_player_hb1_b(p);
        if (b6_hb_overlap(wx, wy, -18, -32, 18, -12, px, py, p1_l, p1_t, p1_r, p1_b)) {
            if (p->active_char == SN_CHAR_ID_AMY) {
                p->qSpeedAirX = (sn_s16)(p->qSpeedAirX >> 1);
            } else {
                p->qSpeedAirX = (sn_s16)(-p->qSpeedAirX);
            }
            p->qSpeedAirY = (sn_s16)(-p->qSpeedAirY);
            b->hits++;
            b->invuln = 32u;
            if (b->body_var == 2u) {
                b6_set_egg_var(b, 2u);
            } else if (b->body_var == 3u) {
                b6_set_egg_var(b, 5u);
            }
            sn_entities_spawn_particle(w, wx, (sn_s16)(wy - 16), OBJ_SPR_EXPLOSION, 14u);
            sn_sfx_play(SN_SFX_BOSS_HIT);
            return;
        }
    }

    p0_l = sn_player_hb0_l(p);
    p0_t = sn_player_hb0_t(p);
    p0_r = sn_player_hb0_r(p);
    p0_b = sn_player_hb0_b(p);

    /* Hurtbox: hb[0] on latched var 2, or hb[1]=(-24,-24,24,24) on all vars 0..3 */
    if ((b->hb_body_var == 2u && b6_hb_overlap(wx, wy, -18, -32, 18, -12, px, py, p0_l, p0_t, p0_r, p0_b)) ||
        b6_hb_overlap(wx, wy, -24, -24, 24, 24, px, py, p0_l, p0_t, p0_r, p0_b)) {
        sn_entities_hurt_player(w, p, wx);
        if (b->body_var == 2u) {
            b6_set_egg_var(b, 1u);
        } else if (b->body_var == 3u) {
            b6_set_egg_var(b, 4u);
        }
    }
}

/* SA1 CreateProjectile */
static void b6_spawn_proj(SnBossZ6 *b, const SnPlayerState *p, sn_s16 spawn_x, sn_s16 spawn_y) {
    sn_u8 i;
    for (i = 0u; i < SN_B6_MAX_PROJS; ++i) {
        if (b->pr_active[i] == 0u) {
            sn_s16 ox = (sn_s16)(b->rel_x + 16);
            sn_s16 oy = b->rel_y;
            sn_s16 dx = (sn_s16)((sn_s16)(p->qWorldX >> 8) - (sn_s16)(spawn_x + ox));
            sn_s16 dy = (sn_s16)((sn_s16)(p->qWorldY >> 8) - (sn_s16)(spawn_y + oy));
            sn_s16 hx = (dx < 0) ? (sn_s16)((dx + 1) >> 1) : (sn_s16)(dx >> 1);
            sn_s16 hy = (dy < 0) ? (sn_s16)((dy + 1) >> 1) : (sn_s16)(dy >> 1);
            sn_s16 ang = b6_atan2(hy, hx);
            sn_u16 a10 = (ang < 0) ? 0u : (sn_u16)(ang & 0x03FF);

            b->pr_active[i] = 1u; /* hitbox activates after first Task_8033730 UpdateSpriteAnimation */
            b->pr_active_cnt = (sn_u8)(b->pr_active_cnt + 1u);
            b->pr_qx[i] = SN_Q((sn_s32)ox);
            b->pr_qy[i] = SN_Q((sn_s32)oy);
            b->pr_qvx[i] = (sn_s16)(SN_COS(a10) >> 6);
            b->pr_qvy[i] = (sn_s16)(SN_SIN(a10) >> 6);
            sn_sfx_play(SN_SFX_BOSS_SLAM);
            return;
        }
    }
}

/* SA1 Task_8033480 (laser emitter) + Task_8033730 (projectiles); returns OAM cells emitted */
static sn_u8 b6_step_laser_and_projs(SnBossZ6 *b, SnPlayerState *p, SnEntityWorld *w,
                                     sn_s16 spawn_x, sn_s16 spawn_y, sn_s16 wx, sn_s16 wy) {
    sn_u8 i;
    sn_u8 cells = 0u;

    /* Task_8033480: runs whenever hits <= 7 and combat_ready != 0 */
    if (b->hits <= 7u && b->combat_ready != 0u) {
        if (b->laser_cd != 0u) {
            b->laser_cd--;
            if (b->laser_cd == 0u) {
                if (b->body_var == 2u || b->body_var == 3u) {
                    b->laser_vflip = (b->body_var == 3u) ? 0x02u : 0u;
                    b->laser_anim_t = 0u;
                    b->laser_over = 0u;
                    b->laser_cnt++;
                    b6_spawn_proj(b, p, spawn_x, spawn_y);
                } else {
                    b->laser_cd = 1u;
                }
            }
        } else {
            if (b->laser_over || (b->body_var != 2u && b->body_var != 3u)) {
                if (b->laser_cnt != 3u) {
                    b->laser_cd = 60u;
                } else {
                    sn_u8 hidx = (b->hits <= 8u) ? b->hits : 8u;
                    b->laser_cd = k_b6_laser_cd[hidx];
                    b->laser_cnt = 0u;
                }
            } else {
                sn_u8 lt = (sn_u8)(b->laser_anim_t + 1u);
                b->laser_anim_t = lt;
                if (lt > 8u) {
                    b->laser_over = 1u;
                }
                /* Draw single mirrored 24x8 laser emitter (3 cells) aligned with 1:1 SCR2 chassis Y */
                sn_entities_add_draw(w, wx, wy, OBJ_SPR_BOSS6_LASER, b->laser_vflip);
                cells = (sn_u8)(cells + 3u);
            }
        }
    }

    if (b->pr_active_cnt == 0u) {
        return cells;
    }

    /* Task_8033730: step active aimed projectiles */
    {
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_u8  pr_rem = 0u;
    for (i = 0u; i < SN_B6_MAX_PROJS; ++i) {
        sn_s32 pqx;
        sn_s32 pqy;
        sn_s16 pwx;
        sn_s16 pwy;
        sn_s16 sx;
        sn_s16 sy;

        if (b->pr_active[i] == 0u) {
            continue;
        }
        pqx = b->pr_qx[i] + (sn_s32)b->pr_qvx[i];
        pqy = b->pr_qy[i] + (sn_s32)b->pr_qvy[i];
        b->pr_qx[i] = pqx;
        b->pr_qy[i] = pqy;

        pwx = (sn_s16)(spawn_x + (sn_s16)(pqx >> 8));
        pwy = (sn_s16)(spawn_y + (sn_s16)(pqy >> 8));
        sx = (sn_s16)(pwx - p->cam.x);
        sy = (sn_s16)(pwy - p->cam.y);

        if (sy < -32 || sy > (SN_VIRT_H + 16)) {
            if (b->pr_qvx[i] >= 0) {
                if (sx > (SN_VIRT_W + 16)) {
                    b->pr_active[i] = 0u;
                    continue;
                }
            } else if (sx < -32) {
                b->pr_active[i] = 0u;
                continue;
            }
        }

        if (b->hits <= 7u) {
            if (b->pr_active[i] >= 2u && p->dead_timer == 0u) {
                sn_s16 pdx = (sn_s16)(pwx - px);
                sn_s16 pdy = (sn_s16)(pwy - py);
                if (pdx >= -12 && pdx <= 12 && pdy >= -20 && pdy <= 20) {
                    if (b6_hb_overlap(pwx, pwy, -3, -3, 3, 3, px, py,
                                      sn_player_hb0_l(p), sn_player_hb0_t(p),
                                      sn_player_hb0_r(p), sn_player_hb0_b(p))) {
                        sn_entities_hurt_player(w, p, pwx);
                        if (b->body_var == 2u) {
                            b6_set_egg_var(b, 1u);
                        } else if (b->body_var == 3u) {
                            b6_set_egg_var(b, 4u);
                        }
                    }
                }
            }
            if (b->pr_active[i] == 1u) {
                b->pr_active[i] = 2u;
            }
            pr_rem++;
            /* Cull outside active 160x120 NGPC view to preserve OAM budget */
            if (s_b6_view_x == 0 ||
                (pwx >= (sn_s16)(s_b6_view_x - 8) && pwx <= (sn_s16)(s_b6_view_x + SN_VIEW_W + 8) &&
                 pwy >= (sn_s16)(s_b6_view_y - 8) && pwy <= (sn_s16)(s_b6_view_y + SN_VIEW_H + 8))) {
                sn_u8 pspr = (b->anim_tick & 1u) ? OBJ_SPR_BOSS6_PROJ_1 : OBJ_SPR_BOSS6_PROJ_0;
                sn_entities_add_draw(w, pwx, pwy, pspr, 0u);
                cells++;
            }
        } else {
            sn_entities_spawn_boss_explosion(w, p, pwx, pwy);
            b->pr_active[i] = 0u;
        }
    }
    b->pr_active_cnt = pr_rem;
    }
    return cells;
}

/* Step 4 flying spikes (reusing pr_* slots 0..3 during DEFEAT_FALL / DEFEAT_WAIT); returns OAM cells emitted */
static sn_u8 b6_step_defeat_spikes(SnBossZ6 *b, SnEntityWorld *w) {
    sn_u8 i;
    sn_u8 cells = 0u;
    for (i = 0u; i < 4u; ++i) {
        sn_s16 sx;
        sn_s16 sy;
        sn_s32 qx;
        sn_s32 qy;
        if (b->pr_active[i] == 0u) {
            continue;
        }
        b->pr_active[i]--;
        if (b->pr_active[i] == 0u) {
            continue;
        }
        b->pr_qvy[i] = (sn_s16)(b->pr_qvy[i] + 40);
        qx = b->pr_qx[i] + SN_Q((sn_s32)(b->pr_qvx[i] >> 8));
        qy = b->pr_qy[i] + SN_Q((sn_s32)(b->pr_qvy[i] >> 8));
        b->pr_qx[i] = qx;
        b->pr_qy[i] = qy;
        sx = (sn_s16)(qx >> 8);
        sy = (sn_s16)(qy >> 8);
        if (s_b6_view_x == 0 ||
            (sx >= (sn_s16)(s_b6_view_x - 8) && sx <= (sn_s16)(s_b6_view_x + SN_VIEW_W + 8) &&
             sy >= (sn_s16)(s_b6_view_y - 8) && sy <= (sn_s16)(s_b6_view_y + SN_VIEW_H + 8))) {
            sn_u8 flip = (sn_u8)((i >= 2u ? 1u : 0u) | ((b->anim_tick & 4u) ? 2u : 0u));
            sn_entities_add_draw(w, sx, sy, OBJ_SPR_BOSS6_SPIKE, flip);
            cells++;
        }
    }
    return cells;
}

static sn_u8 b6_draw_boss(SnBossZ6 *b, SnEntityWorld *w, sn_s16 wx, sn_s16 wy) {
    sn_u8 frame;
    sn_u8 vflip = 0u;
    sn_u8 flash_hide;
    sn_u8 cells = 0u;

    /* SA1 sub_8031ED0: flash blink only during COMBAT (Task_8032AF8/sub_8032D44 never flash-hide) */
    flash_hide = (sn_u8)(b->state == SN_B6_COMBAT && b->invuln > 16u && ((b->invuln & 2u) == 0u));

    /* Map SA1 Anim 662 variant to SCR2 chassis frame (f0=v2 normal, f1=v0 flip_arm, f2=v1 flip_cock) */
    if (b->body_var == 0u) {
        frame = 1u;
    } else if (b->body_var == 1u) {
        frame = 2u;
    } else if (b->body_var == 2u) {
        frame = 0u;
        vflip = 0u;
    } else {
        frame = 0u;
        vflip = 1u; /* V-flip for spikes-up var 3 */
    }

    /* Update read-only SCR2 chassis view (0 OAM cells; 1:1 48x64 native SA1 geometry at (wx, wy)) */
    b->scr2_wx = wx;
    b->scr2_wy = wy;
    b->scr2_frame = frame;
    b->scr2_vflip = vflip;
    b->scr2_visible = flash_hide ? 0u : 1u;
    b->scr2_active = 1u;

    /* Emit upscaled 24x14 Eggman cockpit (6 OAM cells) at exact retail +/-20 px from 1:1 chassis center */
    if (b->hide_eggman == 0u) {
        sn_u8 egg_spr = OBJ_SPR_BOSS6_EGGMAN;
        sn_u8 egg_flip = (b->body_var == 3u) ? 0x02u : 0u;
        sn_s16 egg_y = (b->body_var == 2u) ? (sn_s16)(wy - 20) : (sn_s16)(wy + 20);
        if (b->egg_var == 1u || b->egg_var == 4u) {
            egg_spr = OBJ_SPR_BOSS6_EGG_LAUGH;
        } else if (b->egg_var == 2u || b->egg_var == 5u) {
            egg_spr = OBJ_SPR_BOSS6_EGG_HURT;
        }
        sn_entities_add_draw(w, wx, egg_y, egg_spr, egg_flip);
        cells = 6u;
    }

    return cells;
}

void sn_boss_z6_get_scr2_view(const SnBossZ6 *b, SnBossScr2View *out) {
    if (!b || !out) {
        return;
    }
    if (b->scr2_active == 0u) {
        out->wx = 0;
        out->wy = 0;
        out->boss_id = (sn_u8)SN_BOSS_SCR2_NONE;
        out->frame = 0u;
        out->hflip = 0u;
        out->vflip = 0u;
        out->visible = 0u;
        out->active = 0u;
        return;
    }
    out->wx = b->scr2_wx;
    out->wy = b->scr2_wy;
    out->boss_id = (sn_u8)SN_BOSS_SCR2_Z6;
    out->frame = b->scr2_frame;
    out->hflip = 0u;
    out->vflip = b->scr2_vflip;
    out->visible = b->scr2_visible;
    out->active = 1u;
}

static void b6_enter_defeat(SnBossZ6 *b, SnPlayerState *p, SnEntityWorld *w,
                            sn_s16 spawn_x, sn_s16 spawn_y) {
    sn_s32 qx;
    sn_s32 qy;
    sn_s16 wx;
    sn_s16 wy;
    sn_u8  i;

    qx = b->qx + SN_Q((sn_s32)b->rel_x);
    qy = b->qy + SN_Q((sn_s32)b->rel_y);
    b->qx = qx;
    b->qy = qy;
    wx = (sn_s16)(spawn_x + (sn_s16)(qx >> 8));
    wy = (sn_s16)(spawn_y + (sn_s16)(qy >> 8));

    b->invuln = 0u;
    b6_set_egg_var(b, 2u);
    b->hide_eggman = 0u;
    b->qvy = -0x0080;
    sn_sfx_play(SN_SFX_BOSS_EXPLODE);

    /* Destroy any active laser projectiles with explosions, then spawn 4 flying spikes (SA1 sub_80327C4) */
    for (i = 0u; i < SN_B6_MAX_PROJS; ++i) {
        if (b->pr_active[i] != 0u) {
            sn_s16 pwx = (sn_s16)(spawn_x + (sn_s16)(b->pr_qx[i] >> 8));
            sn_s16 pwy = (sn_s16)(spawn_y + (sn_s16)(b->pr_qy[i] >> 8));
            sn_entities_spawn_boss_explosion(w, p, pwx, pwy);
            b->pr_active[i] = 0u;
        }
    }
    for (i = 0u; i < 4u; ++i) {
        b->pr_active[i] = 60u;
        b->pr_qx[i] = SN_Q((sn_s32)wx + (sn_s32)k_b6_spike_dx[i]);
        b->pr_qy[i] = SN_Q((sn_s32)wy + (sn_s32)k_b6_spike_dy[i]);
        b->pr_qvx[i] = k_b6_spike_vx[i];
        b->pr_qvy[i] = -SN_Q(2);
    }

    p->cam.min_x = p->cam.x;
    p->cam.max_x = (sn_s16)(p->cam.x + SN_VIRT_W);
    sn_camera_pan_to(&p->cam, (sn_s16)(p->cam.max_y - SN_VIRT_H), (sn_s16)(p->cam.max_y + SN_VIRT_H));

    /* SA1 gStageFlags |= 3 (pauses stage timer without setting MOVESTATE_GOAL_REACHED) */
    p->stage_flags = (sn_u16)(p->stage_flags | SN_STG_ACT_START | 0x0002u);

    sn_player_add_score(p, 1000u);
    b->state = SN_B6_DEFEAT_FALL;
}

void sn_boss_z6_step(SnBossZ6 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act) {
    sn_s16 spawn_x;
    sn_s16 spawn_y;
    sn_s16 oy;
    sn_s16 fy;

    if (!act || !act->has_boss || act->zone_id != SN_ZONE_Z6) {
        return;
    }

    if (b->state == SN_B6_DONE) {
        b->scr2_active = 0u;
        b->scr2_visible = 0u;
        if (!p->act_cleared) {
            if (b->timer > 0u) {
                b->timer--;
            }
            if (b->timer == 0u) {
                p->cutscene_lock = 0u;
                p->act_cleared = 1u;
            }
        }
        return;
    }

    b->anim_tick++;
    spawn_x = act->boss_spawn_x;               /* 10112 */
    oy = act->boss_cam_y;                      /* 1792 */
    spawn_y = (sn_s16)(oy + 128);              /* 1920 */
    fy = act->boss_floor_y;                    /* 2356 */
    sn_camera_get_active_view(&s_b6_view_x, &s_b6_view_y);

    /* ---- IDLE: wait for virtual 240x160 camera to reach Boss 6 region ---- */
    if (b->state == SN_B6_IDLE) {
        if (p->cam.x >= act->boss_trigger_x &&
            p->cam.y >= (sn_s16)(oy - 160) &&
            p->cam.y <= (sn_s16)(spawn_y + 160)) {
            sn_boss_z6_init(b, act);
            b->hits = p->easy_mode ? 2u : 0u;
            b->state = SN_B6_INIT;
            sn_camera_set_boss_bounds(&p->cam, oy, (sn_s16)(spawn_y + 32),
                                      (sn_s16)(spawn_x - 144), (sn_s16)(spawn_x + 176));
            /* Fall through so Task_EggSnakeInit executes on the spawn frame (GBA parity) */
        } else {
            return;
        }
    }

    /* 1. Bridge SegmentManager runs first (SA1 priority 0x2000 < Boss 0x2100) */
    b6_step_bridge(b, p, spawn_x, spawn_y);

    /* 2. Boss 6 state machine (SA1 priority 0x2100) */
    if (b->state == SN_B6_INIT) {
        sn_s16 sinv;
        sn_s16 off_x;
        sn_s16 sidx_raw;
        sn_u8  sidx;
        sn_s16 wx;
        sn_s16 wy;

        if (b->timer == 0x0078u && b->sub == 0u) {
            b->mgr_active = 1u;
            b->laser_cd = 600u;
            b->laser_cnt = 0u;
        }

        sinv = SN_SIN((sn_u16)b->angle);
        off_x = (sn_s16)((((sn_s32)sinv << 4) - (sn_s32)sinv) >> 11);
        wx = (sn_s16)(spawn_x + (sn_s16)(b->qx >> 8) + off_x);

        /* Task_EggSnakeInit.inc verified: if (sidx_raw < 0) sidx_raw += 31; */
        sidx_raw = (sn_s16)(off_x + 0x90);
        if (sidx_raw < 0) {
            sidx_raw = (sn_s16)(sidx_raw + 31);
        }
        sidx = (sn_u8)(sidx_raw >> 5);
        if (sidx >= SN_B6_NUM_SEGS) {
            sidx = (sn_u8)(SN_B6_NUM_SEGS - 1u);
        }
        b->rel_x = off_x;
        b->rel_y = b->seg_y[sidx];
        wy = (sn_s16)(b->rel_y + spawn_y + (sn_s16)(b->qy >> 8));

        b6_tick_body_anim(b);
        b->hb_body_var = b->body_var;
        b6_tick_egg_anim(b);
        if (b->invuln > 0u) {
            b->invuln--;
        }

        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP), wx, spawn_y);
        {
            sn_u8 cells = b6_draw_boss(b, w, wx, wy);
            sn_u8 max_segs = (cells < 36u) ? (sn_u8)((36u - cells) >> 2) : 0u;
            b6_draw_bridge(b, w, spawn_x, spawn_y, (sn_s16)(p->qWorldX >> 8), max_segs);
        }

        if (b->sub == 0u) {
            b->timer--;
            if (b->timer == 0u) {
                sn_bgm_play(SN_B6_BGM);
                b->timer = 60u;
                b->sub = 1u;
            }
            return;
        } else if (b->sub == 1u) {
            b->timer--;
            if (b->timer == 0u) {
                b6_set_egg_var(b, 4u);
                b->sub = 2u;
            }
            return;
        } else if (b->sub == 2u) {
            if (b->egg_anim_over) {
                b6_set_egg_var(b, 3u);
                b->timer = 60u;
                b->sub = 3u;
            }
            return;
        } else if (b->sub == 3u) {
            b->timer--;
            if (b->timer == 0u) {
                b->combat_ready = 1u;
                b->sub = 0u;
                b->state = SN_B6_COMBAT;
                /* SA1 Task_8033480 (0x2200) runs on the same frame combat_ready becomes nonzero */
                (void)b6_step_laser_and_projs(b, p, w, spawn_x, spawn_y, wx, wy);
            }
            return;
        }
        return;
    } else if (b->state == SN_B6_COMBAT) {
        sn_s16 sinv;
        sn_s16 off_x;
        sn_s16 t3;
        sn_s16 qseg;
        sn_u8  sidx;
        sn_s16 rem;
        sn_s16 y0;
        sn_s16 y1;
        sn_s16 dy_prod;
        sn_s16 off_y;
        sn_s16 wx;
        sn_s16 wy;

        b->ang_spd = (sn_s16)(b->ang_spd + b->ang_acc);
        b->angle = (sn_s16)((b->angle - (sn_s16)(b->ang_spd >> 8)) & 0x03FF);
        sinv = SN_SIN((sn_u16)b->angle);
        off_x = (sn_s16)((((sn_s32)sinv << 4) - (sn_s32)sinv) >> 11);
        wx = (sn_s16)(spawn_x + (sn_s16)(b->qx >> 8) + off_x);

        t3 = (sn_s16)(off_x + 0x80);
        qseg = (t3 < 0) ? (sn_s16)((t3 + 31) >> 5) : (sn_s16)(t3 >> 5);
        sidx = (sn_u8)qseg;
        rem = (sn_s16)(t3 - (sn_s16)(qseg << 5));
        y0 = b->seg_y[sidx];
        y1 = (sidx < 8u) ? b->seg_y[sidx + 1u] : y0;
        dy_prod = (sn_s16)((sn_s16)(y1 - y0) * rem);
        if (dy_prod < 0) {
            dy_prod = (sn_s16)(dy_prod + 31);
        }
        off_y = (sn_s16)(y0 + (sn_s16)(dy_prod >> 5));
        wy = (sn_s16)(off_y + spawn_y + (sn_s16)(b->qy >> 8));

        b->rel_x = off_x;
        b->rel_y = off_y;

        b6_check_body_collision(b, p, w, wx, wy);

        if (b->hits > 7u) {
            sn_s32 dqy;
            sn_u8 cells;
            sn_u8 max_segs;
            b6_enter_defeat(b, p, w, spawn_x, spawn_y);
            /* SA1 sub_80327C4 calls Task_8032AF8() immediately on the defeat frame */
            b->qvy = (sn_s16)(b->qvy + 5);
            dqy = b->qy + (sn_s32)b->qvy;
            b->qy = dqy;
            wx = (sn_s16)(spawn_x + (sn_s16)(b->qx >> 8));
            wy = (sn_s16)(spawn_y + (sn_s16)(dqy >> 8));
            b->timer++;
            b6_tick_body_anim(b);
            b6_tick_egg_anim(b);
            sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP), wx, spawn_y);
            cells = b6_draw_boss(b, w, wx, wy);
            cells = (sn_u8)(cells + b6_step_defeat_spikes(b, w));
            max_segs = (cells < 36u) ? (sn_u8)((36u - cells) >> 2) : 0u;
            b6_draw_bridge(b, w, spawn_x, spawn_y, (sn_s16)(p->qWorldX >> 8), max_segs);
            return;
        }

        /* SA1 sub_8031F74: revert Eggman laugh/hurt animation back to idle when done */
        if (b->egg_var != 0u && b->egg_var != 3u && b->egg_anim_over) {
            if (b->body_var == 2u) {
                b6_set_egg_var(b, 0u);
            } else if (b->body_var == 3u) {
                b6_set_egg_var(b, 3u);
            }
        }

        b6_tick_body_anim(b);
        b->hb_body_var = b->body_var;
        if (b->hide_eggman == 0u) {
            b6_tick_egg_anim(b);
        }
        if (b->invuln > 0u) {
            b->invuln--;
        }

        /* Combat sub-state machine (SA1 Task_8032370.inc switch unkA9) */
        if (b->sub == 0u) {
            sn_s16 bseg_raw;
            sn_u8  bseg;
            sn_s8  diff;
            if (b->ang_spd < 0x0200) {
                b->ang_spd = 0x0200;
                b->ang_acc = 0;
            }
            bseg_raw = (sn_s16)(off_x + 0x90);
            if (bseg_raw < 0) {
                bseg_raw = (sn_s16)(bseg_raw + 31);
            }
            bseg = (sn_u8)(bseg_raw >> 5);
            diff = (sn_s8)((sn_s8)bseg - (sn_s8)b->mgr_slam_idx);
            if (bseg != 0u && bseg != 8u && b->mgr_slam_idx != 0u && b->mgr_slam_idx != 8u &&
                diff >= -2 && diff <= 2 && b->mgr_slam_down != 0u) {
                b->ang_spd = 0x0200;
                b->ang_acc = 0;
                b->sub = 1u;
            }
        } else if (b->sub == 1u) {
            if (b->body_var != 1u) {
                if (b->mgr_vel < 0) {
                    b6_set_body_var(b, 1u);
                    b->hide_eggman = 1u;
                }
            } else if (b->body_anim_over) {
                sn_u32 r = sn_player_pseudo_random(p);
                sn_u32 st = (w->stage_time > 0UL) ? (w->stage_time - 1UL) : 0UL;
                sn_u8 widx = (sn_u8)((r + st) & 3UL);
                b6_set_body_var(b, 2u);
                b6_set_egg_var(b, 0u);
                b->hide_eggman = 0u;
                b->timer = k_b6_vuln_win[widx];
                b->hits_snap = b->hits;
                b->sub = 2u;
            }
        } else if (b->sub == 2u) {
            if (b->invuln != 0u) {
                if (b->invuln <= 16u) {
                    b6_set_body_var(b, 0u);
                    b->hide_eggman = 1u;
                    b->sub = 3u;
                }
            } else {
                b->timer--;
                if (b->timer == 0u) {
                    b6_set_body_var(b, 0u);
                    b->hide_eggman = 1u;
                    b->sub = 3u;
                }
            }
        } else if (b->sub == 3u) {
            if (b->body_anim_over) {
                sn_u8 hidx = (b->hits <= 8u) ? b->hits : 8u;
                b6_set_body_var(b, 3u);
                b6_set_egg_var(b, 3u);
                b->hide_eggman = 0u;
                b->ang_acc = 0x0040;
                b->ang_cap = k_b6_speed_cap[hidx];
                b->timer = 120u;
                b->sub = (b->hits == b->hits_snap) ? 5u : 4u;
            }
        } else if (b->sub == 4u) {
            if (b->ang_spd >= b->ang_cap) {
                b->ang_spd = b->ang_cap;
                b->ang_acc = 0;
            }
            b->timer--;
            if (b->timer == 0u) {
                b->ang_acc = -0x0040;
                b->sub = 0u;
            }
        } else if (b->sub == 5u) {
            if (b->ang_spd >= 0x0200) {
                b->ang_spd = 0x0200;
                b->ang_acc = 0;
                b->sub = 0u;
            }
        }

        /* Draw boss, laser/projectiles, and visible bridge segments (<= 36 OAM cells) */
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP), wx, spawn_y);
        {
            sn_u8 cells = b6_draw_boss(b, w, wx, wy);
            sn_u8 max_segs;
            cells = (sn_u8)(cells + b6_step_laser_and_projs(b, p, w, spawn_x, spawn_y, wx, wy));
            max_segs = (cells < 36u) ? (sn_u8)((36u - cells) >> 2) : 0u;
            b6_draw_bridge(b, w, spawn_x, spawn_y, (sn_s16)(p->qWorldX >> 8), max_segs);
        }
        return;
    } else if (b->state == SN_B6_DEFEAT_FALL) {
        sn_s16 wx;
        sn_s16 wy;
        sn_s32 qy;
        sn_u8  cells;
        sn_u8  max_segs;

        b->qvy = (sn_s16)(b->qvy + 5);
        qy = b->qy + (sn_s32)b->qvy;

        wx = (sn_s16)(spawn_x + (sn_s16)(b->qx >> 8));
        wy = (sn_s16)(spawn_y + (sn_s16)(qy >> 8));

        /* SA1 Task_8032AF8: floor hit switches to sub_8032D44 without updating s->y on that frame */
        if (wy >= fy) {
            b->rel_y = (sn_s16)(qy >> 8);
            b->timer = 60u;
            b->state = SN_B6_DEFEAT_WAIT;
            cells = b6_step_defeat_spikes(b, w);
            max_segs = (cells < 36u) ? (sn_u8)((36u - cells) >> 2) : 0u;
            b6_draw_bridge(b, w, spawn_x, spawn_y, (sn_s16)(p->qWorldX >> 8), max_segs);
            return;
        }
        b->qy = qy;

        b->timer++;
        if ((b->timer & 7u) == 0u) {
            sn_u32 r;
            sn_s16 dx;
            sn_s16 dy;
            (void)sn_player_pseudo_random(p); /* SA1 rndIndex */
            (void)sn_player_pseudo_random(p); /* SA1 rndTheta */
            r = sn_player_pseudo_random(p);
            dx = (sn_s16)((sn_s16)(r & 63UL) - 32);
            dy = (sn_s16)(32 - (sn_s16)((r >> 16) & 63UL));
            sn_entities_spawn_boss_explosion(w, p, (sn_s16)(wx + dx), (sn_s16)(wy + dy));
            sn_entities_spawn_particle(w, wx, (sn_s16)(wy + 32), OBJ_SPR_Z6_DEBRIS, 16u);
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
        }

        b6_tick_body_anim(b);
        b6_tick_egg_anim(b);
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_ARENA_Y), wx, wy);
        cells = b6_draw_boss(b, w, wx, wy);
        cells = (sn_u8)(cells + b6_step_defeat_spikes(b, w));
        max_segs = (cells < 36u) ? (sn_u8)((36u - cells) >> 2) : 0u;
        b6_draw_bridge(b, w, spawn_x, spawn_y, (sn_s16)(p->qWorldX >> 8), max_segs);
        return;
    } else if (b->state == SN_B6_DEFEAT_WAIT) {
        sn_s16 wx;
        sn_s16 wy;
        sn_u8  cells;
        sn_u8  max_segs;

        /* Commit final floor Y on first DEFEAT_WAIT frame (matches SA1 sub_8032D44 s->y update) */
        if (b->timer == 60u) {
            b->qy = SN_Q((sn_s32)b->rel_y);
        }
        wx = (sn_s16)(spawn_x + (sn_s16)(b->qx >> 8));
        wy = (sn_s16)(spawn_y + (sn_s16)(b->qy >> 8));

        b->timer--;
        if (b->timer == 0u) {
            b->mgr_destroyed = 1u;
            if (p->on_platform == 2u) {
                /* SA1 boss_6_egg_snake.c:757 clears only MOVESTATE_STOOD_ON_OBJ; floor miss sets in_air */
                p->on_platform = 0u;
                b->stood_seg = 0xFFu;
            }
            p->cam.max_y = (sn_s16)(2208 + SN_VIRT_H);
            p->cam.pan_active = 0u;
            sn_bgm_play(SN_BGM_BOSS_CLEAR);

            b->outro_ox = wx;
            b->outro_oy = wy;
            b->qx = 0;
            b->qy = 0;
            b->qvx = 0;
            b->qvy = -0x0080;
            b->sub = 0u;
            b->egg_hflip = 0u;
            b->scr2_active = 0u;
            b->scr2_visible = 0u;
            b6_set_body_var(b, 0u);
            b6_set_egg_var(b, 4u);
            b->state = SN_B6_OUTRO;
            return;
        }

        b6_tick_body_anim(b);
        b6_tick_egg_anim(b);
        cells = b6_draw_boss(b, w, wx, wy);
        cells = (sn_u8)(cells + b6_step_defeat_spikes(b, w));
        max_segs = (cells < 36u) ? (sn_u8)((36u - cells) >> 2) : 0u;
        b6_draw_bridge(b, w, spawn_x, spawn_y, (sn_s16)(p->qWorldX >> 8), max_segs);
        return;
    } else if (b->state == SN_B6_OUTRO) {
        sn_s32 qx;
        sn_s32 qy;
        sn_s16 wx;
        sn_s16 wy;
        sn_s16 px = (sn_s16)(p->qWorldX >> 8);
        sn_u8  cells = 0u;
        sn_u8  max_segs;

        /* SA1 sub_8032F58 clamps qy to -Q(90) AFTER setting s->y on the transition frame */
        if (b->sub != 0u && b->qy < -SN_Q(90)) {
            b->qy = -SN_Q(90);
        }
        qx = b->qx + (sn_s32)b->qvx;
        qy = b->qy + (sn_s32)b->qvy;
        b->qx = qx;
        b->qy = qy;
        wx = (sn_s16)((sn_s16)(qx >> 8) + b->outro_ox);
        wy = (sn_s16)((sn_s16)(qy >> 8) + b->outro_oy);

        if (b->sub <= 4u) {
            b6_tick_outro_egg_anim(b);
            if (s_b6_view_x == 0 ||
                (wx >= (sn_s16)(s_b6_view_x - 24) && wx <= (sn_s16)(s_b6_view_x + SN_VIEW_W + 24))) {
                sn_u8 egg_spr = (b->egg_var == 7u || b->egg_var == 9u) ? OBJ_SPR_EGGMAN_SHOCK : OBJ_SPR_BOSS_EGGMAN;
                sn_s16 egg_body_y = (sn_s16)(wy + 15);
                if (egg_body_y > 2355) {
                    egg_body_y = 2355;
                }
                sn_entities_add_draw(w, wx, (sn_s16)(egg_body_y - 19), egg_spr, b->egg_hflip);
                sn_entities_add_draw(w, wx, egg_body_y, OBJ_SPR_EGGMOBILE, b->egg_hflip);
                cells = (sn_u8)(14u + ((egg_spr == OBJ_SPR_EGGMAN_SHOCK) ? 8u : 6u));
            }
        }
        max_segs = (cells < 36u) ? (sn_u8)((36u - cells) >> 2) : 0u;
        b6_draw_bridge(b, w, spawn_x, spawn_y, px, max_segs);
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_ARENA_Y), wx, wy);

        if (b->sub == 0u) {
            if (!p->in_air && p->on_platform == 0u) {
                if (p->cutscene_lock == 0u) {
                    p->qSpeedAirX = 0;
                    p->qSpeedAirY = 0;
                    p->qSpeedGround = 0;
                    p->cutscene_lock = (wx > px) ? (sn_u8)(1u | SN_IN_RIGHT) : (sn_u8)(1u | SN_IN_LEFT);
                    p->cam.max_dx = 0;
                    p->cam.max_x = (sn_s16)(p->cam.x + 480);
                } else {
                    p->cutscene_lock = 1u;
                }
            }
            if (b->qy < -SN_Q(90)) {
                b->qvy = 0;
            }
            if (b->qvy == 0 && p->cutscene_lock != 0u) {
                if (wx > px) {
                    b->sub = 2u;
                    b6_set_egg_var(b, 7u);
                    return;
                }
                b->sub = 1u;
                b6_set_body_var(b, 1u);
                b6_set_egg_var(b, 9u);
                return;
            }
            return;
        } else if (b->sub == 1u) {
            if (b->egg_anim_over) {
                b->sub = 2u;
                b->egg_hflip = 1u;
                b6_set_body_var(b, 0u);
                b6_set_egg_var(b, 7u);
            }
            return;
        } else if (b->sub == 2u) {
            if (b->egg_anim_over) {
                if (b->egg_hflip != 0u) {
                    b->sub = 4u;
                    b6_set_egg_var(b, 6u);
                    b->qvx = 0x0280;
                    return;
                }
                b->sub = 3u;
                b6_set_body_var(b, 1u);
                b6_set_egg_var(b, 9u);
                return;
            }
            return;
        } else if (b->sub == 3u) {
            if (b->egg_anim_over) {
                b->sub = 4u;
                b->egg_hflip = 1u;
                b6_set_body_var(b, 0u);
                b6_set_egg_var(b, 6u);
                b->qvx = 0x0280;
            }
            return;
        } else if (b->sub == 4u) {
            if (px < (sn_s16)(wx - 96)) {
                p->cutscene_lock = (sn_u8)(1u | SN_IN_RIGHT);
            }
            if (px > (sn_s16)(p->cam.x + SN_VIRT_W + 120)) {
                p->qSpeedAirX = 0;
                p->qSpeedAirY = 0;
                p->qSpeedGround = 0;
                p->cutscene_lock = 1u;
            }
            if ((sn_s16)(wx - p->cam.x) > (sn_s16)(SN_VIRT_W + 120)) {
                b->sub = 5u;
                b->timer = 180u;
                /* SA1 stops updating s->x once sub==5; freeze qx and track chase delta via timer */
                b->qvx = 0;
                sn_sfx_play(SN_SFX_GOAL_CLEAR);
            }
            return;
        } else if (b->sub == 5u) {
            sn_s16 chase_wx = (sn_s16)(wx + (sn_s16)(((sn_u16)(180u - b->timer) * 5u) >> 1));
            if (px < (sn_s16)(chase_wx - 96)) {
                p->cutscene_lock = (sn_u8)(1u | SN_IN_RIGHT);
            }
            if (px > (sn_s16)(p->cam.x + SN_VIRT_W + 120)) {
                p->qSpeedAirX = 0;
                p->qSpeedAirY = 0;
                p->qSpeedGround = 0;
                p->cutscene_lock = 1u;
            }
            b->timer--;
            if (b->timer == 0u) {
                /* SA1 TaskDestroy(gCurTask) at end of sub 5 while StageResults continues tally */
                b->timer = 60u;
                b->state = SN_B6_DONE;
            }
            return;
        }
    }
}
