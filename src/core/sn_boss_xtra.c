#include "sn_boss_xtra.h"
#include "sn_math.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Zone 7 Act 2: The Moon Zone (Extra Stage).
 * Super Sonic lunar physics + Extra Boss Super Egg Robot (18 articulated parts)
 * + Ring/Trap Capsules + Rock Barrage + Eye/Ground Lasers + Extra Stage Results.
 *
 * Lifted from GBA Sonic Advance (Europe, ASOP):
 *   - player_super_sonic.c + Player__sub_8049BAC.inc
 *   - boss_xtra_super_egg_robot.c + ALL 9 NONMATCH .inc fixes
 *     (including all 3 sub_8051604.inc fixes: integer pixel fist hitbox,
 *      rotation not overwriting y, and -strc2->unk70 parent angle in cases 8/9)
 *   - extra_stage_results.c + Task_8066520.inc + Task_8067C24.inc (tasks2C fix)
 */

#define SER_FLAG_AIR     0x00000002uL
#define SER_FLAG_DEAD    0x00000080uL
#define SER_FLAG_WAIT    0x00400000uL

#define MOON_SCROLL_MAX  2688
#define MOON_SCROLL_OFF  72
#define MOON_SCROLL_LIM  2760

/* SA1 10-bit trig to Q8.8 (matches SA1 trig.h SIN_24_8 / COS_24_8) */
#define XTRA_SIN_24_8(a10) ((sn_s16)(SN_SIN((sn_u16)(a10)) >> 6))
#define XTRA_COS_24_8(a10) ((sn_s16)(SN_COS((sn_u16)(a10)) >> 6))

/* SA1 Europe ROM 0x084AE560: front-side part flag (1=front arm/leg, 0=back) */
static const sn_u8 k_xtra_front[SN_XTRA_PARTS] = {
    0u, 0u, 1u, 1u, 1u, 1u, 1u, 0u, 0u, 0u, 0u, 0u, 1u, 1u, 1u, 0u, 0u, 0u
};

/* Parent part index for parts 0..17 (part 0 attaches to boss origin; exported for ASM kinematics) */
const sn_u8 g_xtra_parent[SN_XTRA_PARTS] = {
    0u, 0u, 0u, 2u, 3u, 4u, 5u, 0u, 7u, 8u, 9u, 10u, 0u, 12u, 13u, 0u, 15u, 16u
};

/* sub_80504DC local part offsets in pixels (multiples of Q(1); exported for ASM kinematics) */
const sn_s8 g_xtra_ox[SN_XTRA_PARTS] = {
     0,   4,  11,   0,   0,   0,   0,  -5,   0,   0,   0,   0,   2,  -9,   3,  -6,  -9,   3
};
const sn_s8 g_xtra_oy[SN_XTRA_PARTS] = {
     0, -28, -23,  20,  18,  18,   8, -25,  20,  18,  18,   8,   5,  12,  27,   5,  11,  27
};

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
extern void ngpc_xtra_kinematics(sn_u16 *part_u70, const sn_u16 *part_u76, sn_s32 *pqx, sn_s32 *pqy);
extern sn_s16 ngpc_probe_1tile_y(const SnCollisionMap *m, sn_s16 primary, sn_s16 secondary, sn_u16 flags, sn_s16 dir);
extern sn_s16 ngpc_dual_raycast_y_rot(SnTerrainCtx *ctx, sn_s16 y, sn_s16 x1, sn_s16 x2,
                                      sn_u16 flags, sn_s16 dir, sn_u8 *out_rot, sn_s32 *out_other);
#define XTRA_PROBE_1TILE_Y(tctx, py, rx, fl) ((sn_s32)ngpc_probe_1tile_y((tctx)->map, (sn_s16)(py), (sn_s16)(rx), (sn_u16)(fl), 8))
#else
#define XTRA_PROBE_1TILE_Y(tctx, py, rx, fl) sn_coll_probe_1tile((tctx), (sn_s32)(py), (sn_s32)(rx), (sn_u32)(fl), 8L, SN_PROBE_HEIGHT_Y)
#endif

/* Initial settled case-0 part angles (matches post-title-card GBA state) */
static const sn_u16 k_xtra_init_u76[SN_XTRA_PARTS] = {
    0x0800u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
    0x1000u, 0x2000u, 0xE000u,
    0x1000u, 0x2000u, 0xE000u
};

/* Ground laser hitbox per 3-frame anim step (anim_0672__v0_l0, 5 frames = 15f total) */
static const sn_s8 k_xtra_laser_l[5] = { -7, -7, -7, -6, -6 };
static const sn_s8 k_xtra_laser_t[5] = { -14, -46, -92, -92, -92 };
static const sn_s8 k_xtra_laser_r[5] = {  7,  7,  7,  6,  6 };
static const sn_s8 k_xtra_laser_b[5] = {  3,  2,  3, -30, -30 };

/* SA1 lunar scroll coordinate for any baseX (zero 32-bit div/mod) */
static sn_s16 xtra_scroll_coord(const SnBossXtra *b, sn_s16 base_x) {
    sn_s16 s = (sn_s16)(base_x + b->scroll_x);
    if (b->scroll_wrapped != 0u && s < MOON_SCROLL_OFF) {
        s = (sn_s16)(s + MOON_SCROLL_MAX);
    }
    if (s >= MOON_SCROLL_LIM) {
        s = (sn_s16)(s - MOON_SCROLL_MAX);
    }
    return s;
}

/* Fast inline target check avoids 12-15 function calls/frame when parts are settled */
#define XTRA_SLEW(b, idx, tgt, stp) (((b)->part_u76[(idx)] == (tgt)) ? 1 : xtra_slew_part((b), (idx), (tgt), (stp)))

/* SA1 sub_804CFE0 angular slew on b->part_u76[idx] (zero &local out-pointers) */
static int xtra_slew_part(SnBossXtra *b, sn_u8 idx, sn_u16 target, sn_u16 step) {
    sn_u32 u = (sn_u32)idx;
    sn_u16 cur;
    sn_s16 diff;
    sn_u16 next;
    sn_s16 diff2;

    if (u >= (sn_u32)SN_XTRA_PARTS) {
        return 1;
    }
    cur = b->part_u76[u];
    if (cur == target) {
        return 1;
    }
    diff = (sn_s16)(target - cur);
    if (diff >= 0) {
        next = (sn_u16)(cur + step);
        b->part_u76[u] = next;
        diff2 = (sn_s16)(target - next);
        if (diff2 < 0) {
            b->part_u76[u] = target;
            return 1;
        }
    } else {
        next = (sn_u16)(cur - step);
        b->part_u76[u] = next;
        diff2 = (sn_s16)(target - next);
        if (diff2 >= 0) {
            b->part_u76[u] = target;
            return 1;
        }
    }
    return 0;
}

/* SA1 Coll_DamageSuperSonic (collision_3.c:1061) */
static void xtra_damage_super_sonic(SnBossXtra *b, SnPlayerState *p) {
    if (p->invinc_timer > 0u || p->invuln_timer > 0u || p->dead_timer != 0u) {
        return;
    }
    p->invuln_timer = 30u;
    p->qSpeedAirX = -0x0300;   /* -Q(3) */
    p->qSpeedGround = -0x0300; /* -Q(3) */
    p->qSpeedAirY = 0;
    b->knock_spin = 24u;
    b->dash_cd = 0u;
    b->dash_active = 0u;
    sn_sfx_play(SN_SFX_HURT_SCATTER);
}

/* SA1 sub_800BFEC against Super Sonic hurtbox (X_FLIP active: left=-13, top=-10, right=14, bottom=6) */
static int xtra_hit_player_hurt(SnBossXtra *b, SnPlayerState *p,
                                sn_s16 hx, sn_s16 hy, sn_s8 hl, sn_s8 ht, sn_s8 hr, sn_s8 hb) {
    sn_s16 px;
    sn_s16 py;
    if (p->dead_timer != 0u) {
        return 0;
    }
    px = (sn_s16)(p->qWorldX >> 8);
    if ((sn_s16)(hx + (sn_s16)hl) > (sn_s16)(px + 14) ||
        (sn_s16)(px - 13) > (sn_s16)(hx + (sn_s16)hr)) {
        return 0;
    }
    py = (sn_s16)(p->qWorldY >> 8);
    if ((sn_s16)(hy + (sn_s16)ht) > (sn_s16)(py + 6) ||
        (sn_s16)(py - 10) > (sn_s16)(hy + (sn_s16)hb)) {
        return 0;
    }
    xtra_damage_super_sonic(b, p);
    return 1;
}

/* SA1 sub_800C0E0 against Super Sonic hitbox[1] (X_FLIP active):
 *   dash_active != 0 (anim_0399 v1): unflipped (-20,-15,3,11) -> X_FLIP (-3,-15,20,11)
 *   normal (anim_0399 v0):           unflipped (-14,-10,13,6) -> X_FLIP (-13,-10,14,6) */
static int xtra_hit_player_atk(const SnBossXtra *b, const SnPlayerState *p,
                               sn_s16 hx, sn_s16 hy, sn_s8 hl, sn_s8 ht, sn_s8 hr, sn_s8 hb) {
    sn_s16 px;
    sn_s16 py;
    sn_s16 pl;
    sn_s16 pr;
    sn_s16 pt;
    sn_s16 pb;
    if (p->dead_timer != 0u) {
        return 0;
    }
    if (b->dash_active != 0u) {
        pl = -3; pt = -15; pr = 20; pb = 11;
    } else {
        pl = -13; pt = -10; pr = 14; pb = 6;
    }
    px = (sn_s16)(p->qWorldX >> 8);
    if ((sn_s16)(hx + (sn_s16)hl) > (sn_s16)(px + pr) ||
        (sn_s16)(px + pl) > (sn_s16)(hx + (sn_s16)hr)) {
        return 0;
    }
    py = (sn_s16)(p->qWorldY >> 8);
    if ((sn_s16)(hy + (sn_s16)ht) > (sn_s16)(py + pb) ||
        (sn_s16)(py + pt) > (sn_s16)(hy + (sn_s16)hb)) {
        return 0;
    }
    return 1;
}

/* SA1 sub_804A8A8 rock spawner: always consumes PRNG calls even if pool is full */
static void xtra_spawn_rock(SnBossXtra *b, SnPlayerState *p, sn_s32 qx, sn_s32 qy, sn_u8 param2) {
    sn_u8 i;
    sn_u32 r;
    sn_s16 vx;
    sn_s16 vy;

    if (qx == SN_Q(512)) {
        r = sn_player_pseudo_random(p);
        vx = (sn_s16)(0 - (sn_s16)((r << 14) >> 22));
        r = sn_player_pseudo_random(p);
        vy = (sn_s16)((r & 0xFF00uL) >> 8);
    } else {
        r = sn_player_pseudo_random(p);
        vx = (sn_s16)((sn_s32)((r & 0x3FF00uL) >> 8) - 0x300L);
        r = sn_player_pseudo_random(p);
        vy = (sn_s16)(0 - (sn_s32)((r & 0x3FF00uL) >> 8) - 0x80L);
    }
    if (param2 == 2u) {
        vx = (sn_s16)(vx >> 2);
        vy = (sn_s16)(vy >> 2);
    }
    /* Consume same PRNG calls as SA1 sub_804A8A8 for angular/scale parity */
    (void)sn_player_pseudo_random(p);
    (void)sn_player_pseudo_random(p);
    if (param2 == 0u) {
        (void)sn_player_pseudo_random(p);
        (void)sn_player_pseudo_random(p);
    }
    (void)sn_player_pseudo_random(p);

    for (i = 0u; i < SN_XTRA_ROCKS; ++i) {
        sn_u32 ui = (sn_u32)i;
        if (b->rocks[ui].kind == 0u) {
            b->rocks[ui].kind = (sn_u8)(param2 + 1u);
            b->rocks[ui].ready = 0u;
            b->rocks[ui].qx = qx;
            b->rocks[ui].qy = qy;
            b->rocks[ui].qvx = vx;
            b->rocks[ui].qvy = vy;
            b->rocks_active = (sn_u8)(b->rocks_active + 1u);
            return;
        }
    }
}

/* SA1 player_super_sonic.c sub_804AFCC: 2 capsule debris halves consuming 2 * 3 = 6 PRNG calls */
static void xtra_spawn_capsule_debris(SnEntityWorld *w, SnPlayerState *p, sn_s16 cx, sn_s16 cy) {
    sn_u8 i;
    for (i = 0u; i < 2u; ++i) {
        (void)sn_player_pseudo_random(p);
        (void)sn_player_pseudo_random(p);
        (void)sn_player_pseudo_random(p);
    }
    sn_entities_spawn_particle(w, cx, cy, OBJ_SPR_XTRA_CAP_PART, 16u);
}

/* Module-scope active 160x120 NGPC view coordinates for presentation-only culling */
static sn_s16 s_xtra_view_x;
static sn_s16 s_xtra_view_y;
static sn_s16 s_xtra_draw_lo_x;
static sn_s16 s_xtra_draw_hi_x;
static sn_s16 s_xtra_foot_fl;
static sn_s16 s_xtra_f_sole;
static sn_s16 s_xtra_b_sole;

static void xtra_update_draw_x_bounds(const SnPlayerState *p) {
    sn_camera_get_active_view(&s_xtra_view_x, &s_xtra_view_y);
    if (s_xtra_view_y > 0) {
        s_xtra_draw_lo_x = (sn_s16)(s_xtra_view_x - 32);
        s_xtra_draw_hi_x = (sn_s16)(s_xtra_view_x + SN_VIEW_W + 32);
    } else {
        s_xtra_draw_lo_x = (sn_s16)(p->cam.x - 48);
        s_xtra_draw_hi_x = (sn_s16)(p->cam.x + SN_VIRT_W + 48);
    }
}

/* SA1 sub_804B2BC capsule spawner */
static void xtra_spawn_capsule(SnBossXtra *b, sn_s32 qx, sn_s32 qy) {
    sn_u8 i;
    for (i = 0u; i < SN_XTRA_CAPSULES; ++i) {
        sn_u32 ui = (sn_u32)i;
        if (b->caps[ui].state == 0u) {
            b->caps[ui].state = 1u;
            b->caps[ui].timer = 48;
            b->caps[ui].qx = qx;
            b->caps[ui].qy = qy;
            b->caps[ui].qvx = -0x0100;
            b->caps[ui].qvy = 0;
            b->caps[ui].shake_x = 0;
            b->caps_active = (sn_u8)(b->caps_active + 1u);
            return;
        }
    }
}

/* SA1 sub_804B570 ground laser spawner */
static void xtra_spawn_laser(SnBossXtra *b, sn_s32 qx, sn_s32 qy) {
    sn_u8 i;
    for (i = 0u; i < SN_XTRA_LASERS; ++i) {
        sn_u32 ui = (sn_u32)i;
        if (b->lasers[ui].active == 0u) {
            b->lasers[ui].active = 1u;
            b->lasers[ui].timer = 0u;
            b->lasers[ui].qx = qx;
            b->lasers[ui].qy = qy;
            b->lasers_active = (sn_u8)(b->lasers_active + 1u);
            return;
        }
    }
}

/* SA1 InitScatteringRings_ExtraBossCapsule (rings_scatter.c:261) */
static void xtra_scatter_capsule_rings(SnEntityWorld *w, SnPlayerState *p, sn_s16 wx, sn_s16 wy, sn_u8 count) {
    sn_u8 i;
    sn_u8 spawned = 0u;
    sn_u32 r7;
    sn_u8 sh;
    sn_u16 idx10;
    sn_s16 vx;
    sn_s16 vy;
    sn_s32 qx;
    sn_s32 qy;

    if (count == 0u) {
        return;
    }
    r7 = ((sn_player_pseudo_random(p) & 0xFF000uL) >> 12) | 0x10uL;
    qx = SN_Q(wx);
    qy = SN_Q(wy);

    for (i = 0u; i < SN_MAX_SCATTER_RINGS && spawned < count; ++i) {
        sn_u32 ui = (sn_u32)i;
        if (w->scatter[ui].active == 0u) {
            sh = (sn_u8)(((sn_player_pseudo_random(p) & 0x1000uL) >> 12) + 5uL);
            idx10 = (sn_u16)((r7 & 0xFFuL) << 2);
            vx = (sn_s16)(SN_SIN(idx10) >> sh);
            vy = (sn_s16)(SN_COS(idx10) >> sh);
            vx = (sn_s16)(vx - (vx >> 2));
            vy = (sn_s16)(vy - (vy >> 2));

            w->scatter[ui].active = 1u;
            w->scatter[ui].timer = 256u;
            w->scatter[ui].qx = qx;
            w->scatter[ui].qy = qy;
            w->scatter[ui].vx = vx;
            w->scatter[ui].vy = vy;
            w->scatter_active = (sn_u8)(w->scatter_active + 1u);

            r7 = (sn_u32)(r7 + ((sn_player_pseudo_random(p) & 0x3F000uL) >> 12) + 16uL);
            spawned = (sn_u8)(spawned + 1u);
        }
    }
}

/* SA1 sub_8050194: Super Egg Robo terrain probe on feet [14],[17] and torso [0] */
static sn_s32 xtra_boss_terrain_probe(SnBossXtra *b, SnPlayerState *p, SnTerrainCtx *tctx) {
    sn_s16 c;
    sn_s16 s;
    sn_s16 rx;
    sn_s16 dy0;
    sn_s16 dy1;
    sn_s16 py0;
    sn_s16 py1;
    sn_s32 d0;
    sn_s32 d1;
    sn_s32 d_front;
    sn_s32 d_back;
    sn_s32 d_torso;
    sn_u16 a10;

    /* Front foot part[14] (index 1 in probe_qx/qy) & shin part[13] */
    rx = xtra_scroll_coord(b, (sn_s16)(b->probe_qx[1] >> 8));
    a10 = (sn_u16)(b->part_u70[14] >> 6);
    c = XTRA_COS_24_8(a10);
    s = XTRA_SIN_24_8(a10);
    dy0 = (sn_s16)(((sn_s16)(c * 9 - s * 16) >> 8) + 6);
    py0 = (sn_s16)((b->probe_qy[1] >> 8) + dy0);
    d0 = XTRA_PROBE_1TILE_Y(tctx, py0, rx + 16, 1u);

    a10 = (sn_u16)(b->part_u70[13] >> 6);
    c = XTRA_COS_24_8(a10);
    s = XTRA_SIN_24_8(a10);
    dy1 = (sn_s16)(((sn_s16)(s * 21 + c * 8) >> 8) + 6);
    s_xtra_f_sole = (dy1 > dy0) ? dy1 : dy0;
    py1 = (sn_s16)((b->probe_qy[1] >> 8) + dy1);
    d1 = XTRA_PROBE_1TILE_Y(tctx, py1, rx + 21, 1u);
    /* Presentation-only lunar floor height cache from grounded foot probes (zero simulation effect) */
    if (d0 <= 0L) {
        s_xtra_foot_fl = (sn_s16)(py0 + (sn_s16)d0);
    } else if (d1 <= 0L) {
        s_xtra_foot_fl = (sn_s16)(py1 + (sn_s16)d1);
    }
    d_front = (d1 > d0) ? d0 : d1;
    if (d_front <= 0L && b->state != 1u && (b->stage_time & 1uL) != 0uL) {
        if ((sn_player_pseudo_random(p) & 0x30000uL) == 0uL) {
            (void)sn_player_pseudo_random(p); /* CreateBrakingDustEffect flip RNG */
        }
    }

    /* Back foot part[17] (index 2 in probe_qx/qy) & shin part[16] */
    rx = xtra_scroll_coord(b, (sn_s16)(b->probe_qx[2] >> 8));
    a10 = (sn_u16)(b->part_u70[17] >> 6);
    c = XTRA_COS_24_8(a10);
    s = XTRA_SIN_24_8(a10);
    dy0 = (sn_s16)(((sn_s16)(c * 9 - s * 16) >> 8) + 6);
    py0 = (sn_s16)((b->probe_qy[2] >> 8) + dy0);
    d0 = XTRA_PROBE_1TILE_Y(tctx, py0, rx + 16, 1u);

    a10 = (sn_u16)(b->part_u70[16] >> 6);
    c = XTRA_COS_24_8(a10);
    s = XTRA_SIN_24_8(a10);
    dy1 = (sn_s16)(((sn_s16)(s * 21 + c * 8) >> 8) + 6);
    s_xtra_b_sole = (dy1 > dy0) ? dy1 : dy0;
    py1 = (sn_s16)((b->probe_qy[2] >> 8) + dy1);
    d1 = XTRA_PROBE_1TILE_Y(tctx, py1, rx + 21, 1u);
    if (d_front > 0L) {
        if (d0 <= 0L) {
            s_xtra_foot_fl = (sn_s16)(py0 + (sn_s16)d0);
        } else if (d1 <= 0L) {
            s_xtra_foot_fl = (sn_s16)(py1 + (sn_s16)d1);
        }
    }
    d_back = (d1 > d0) ? d0 : d1;
    if (d_back <= 0L && b->state != 1u && (b->stage_time & 1uL) == 0uL) {
        if ((sn_player_pseudo_random(p) & 0x30000uL) == 0uL) {
            (void)sn_player_pseudo_random(p); /* CreateBrakingDustEffect flip RNG */
        }
    }

    /* Torso part[0] (index 0 in probe_qx/qy) */
    a10 = (sn_u16)(b->part_u70[0] >> 6);
    c = XTRA_COS_24_8(a10);
    s = XTRA_SIN_24_8(a10);
    py0 = (sn_s16)((b->probe_qy[0] >> 8) + ((sn_s16)(s * 27 - c * 22) >> 8));
    rx = xtra_scroll_coord(b, (sn_s16)((b->probe_qx[0] >> 8) + ((sn_s16)(c * 27 + s * 22) >> 8)));
    d_torso = XTRA_PROBE_1TILE_Y(tctx, py0, rx, 1u);

    if (d_back > d_front) {
        d_back = d_front;
    }
    if (d_torso > d_back) {
        d_torso = d_back;
    }
    return d_torso;
}

static sn_s32 xtra_root_qy(sn_s32 qy, sn_s16 base_y) {
    sn_s32 bq = (sn_s32)base_y;
    bq = bq << 8;
    return qy + bq;
}

/* Recompute initial cached probe positions from part angles */
static void xtra_recompute_probe_cache(SnBossXtra *b) {
    sn_s32 pqx[SN_XTRA_PARTS];
    sn_s32 pqy[SN_XTRA_PARTS];
    sn_u8 i;

    pqx[0] = b->qx;
    pqy[0] = xtra_root_qy(b->qy, b->base_y);
    b->part_u70[0] = b->part_u76[0];

    for (i = 1u; i < SN_XTRA_PARTS; ++i) {
        sn_u32 ui = (sn_u32)i;
        sn_u32 pi = (sn_u32)g_xtra_parent[ui];
        sn_u16 pa10 = (sn_u16)(b->part_u70[pi] >> 6);
        sn_s16 c = XTRA_COS_24_8(pa10);
        sn_s16 s = XTRA_SIN_24_8(pa10);
        sn_s16 ox = (sn_s16)g_xtra_ox[ui];
        sn_s16 oy = (sn_s16)g_xtra_oy[ui];
        sn_s16 dx = (sn_s16)(ox * c - oy * s);
        sn_s16 dy = (sn_s16)(ox * s + oy * c);
        sn_s32 nx = pqx[pi];
        sn_s32 ny = pqy[pi];
        nx = nx + (sn_s32)dx;
        ny = ny + (sn_s32)dy;
        pqx[ui] = nx;
        pqy[ui] = ny;
        b->part_u70[ui] = (sn_u16)(b->part_u76[ui] + b->part_u70[pi]);
    }
    b->probe_qx[0] = pqx[0];
    b->probe_qy[0] = pqy[0];
    b->probe_qx[1] = pqx[14];
    b->probe_qy[1] = pqy[14];
    b->probe_qx[2] = pqx[17];
    b->probe_qy[2] = pqy[17];
}

/* SA1 Super Sonic lunar floor probe (Player_804A0B8) */
static void xtra_player_ground_snap(const SnBossXtra *b, SnPlayerState *p, SnTerrainCtx *tctx) {
    sn_s16 cam_x = p->cam.x;
    sn_s16 scroll_x = xtra_scroll_coord(b, cam_x);
    sn_s16 x_off = (sn_s16)(scroll_x - cam_x);
    sn_s16 px = (sn_s16)((p->qWorldX >> 8) + x_off);
    sn_s16 py = (sn_s16)((p->qWorldY >> 8) + (sn_s16)p->off_y);
    sn_s16 ox = (sn_s16)p->off_x;
    sn_s32 res1;
    sn_s32 qy;

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
    res1 = (sn_s32)ngpc_dual_raycast_y_rot(tctx, py, (sn_s16)(px - 2 - ox), (sn_s16)(px + 2 + ox),
                                           (sn_u16)p->layer, 8, (sn_u8 *)0, (sn_s32 *)0);
#else
    {
        sn_s32 res0 = sn_coll_raycast_3tile_rot(tctx, (sn_s32)py, (sn_s32)(px - 2 - ox),
                                                (sn_u32)p->layer, 8L, (sn_u8 *)0, SN_PROBE_HEIGHT_Y_ROT);
        res1 = sn_coll_raycast_3tile_rot(tctx, (sn_s32)py, (sn_s32)(px + 2 + ox),
                                         (sn_u32)p->layer, 8L, (sn_u8 *)0, SN_PROBE_HEIGHT_Y_ROT);
        if (res1 > res0) {
            res1 = res0;
        }
    }
#endif

    qy = p->qWorldY;
    if (res1 != 0L) {
        if (res1 < 0L) {
            if (res1 < -11L) {
                return;
            }
            qy = qy + (res1 << 8);
        } else {
            if (res1 > 11L) {
                if (b->captured == 0u) {
                    p->in_air = 1u;
                } else {
                    p->qWorldY = qy;
                }
                return;
            }
            qy = qy + (res1 << 8);
        }
    }
    p->qWorldY = qy;
}

/* SA1 Super Sonic lunar landing check (sub_8049FD0) */
static void xtra_player_air_land(SnBossXtra *b, SnPlayerState *p, SnTerrainCtx *tctx) {
    sn_s16 cam_x = p->cam.x;
    sn_s16 scroll_x = xtra_scroll_coord(b, cam_x);
    sn_s16 x_off = (sn_s16)(scroll_x - cam_x);
    sn_s16 px = (sn_s16)((p->qWorldX >> 8) + x_off);
    sn_s16 py = (sn_s16)((p->qWorldY >> 8) + (sn_s16)p->off_y);
    sn_s16 ox = (sn_s16)p->off_x;
    sn_s32 res1;
    sn_s32 qy;

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
    res1 = (sn_s32)ngpc_dual_raycast_y_rot(tctx, py, (sn_s16)(px - 2 - ox), (sn_s16)(px + 2 + ox),
                                           (sn_u16)p->layer, 8, (sn_u8 *)0, (sn_s32 *)0);
#else
    {
        sn_s32 res0 = sn_coll_raycast_3tile_rot(tctx, (sn_s32)py, (sn_s32)(px - 2 - ox),
                                                (sn_u32)p->layer, 8L, (sn_u8 *)0, SN_PROBE_HEIGHT_Y_ROT);
        res1 = sn_coll_raycast_3tile_rot(tctx, (sn_s32)py, (sn_s32)(px + 2 + ox),
                                         (sn_u32)p->layer, 8L, (sn_u8 *)0, SN_PROBE_HEIGHT_Y_ROT);
        if (res1 > res0) {
            res1 = res0;
        }
    }
#endif

    if (res1 < 0L) {
        qy = p->qWorldY;
        qy = qy + (res1 << 8);
        p->qWorldY = qy;
        p->qSpeedGround = p->qSpeedAirX;
        p->qSpeedAirY = 0;

        /* SA1 sub_8021BE0 preserving b->dash_cd (unk61) */
        p->in_air = 0u;
        p->jumping = 0u;
        p->pushing = 0u;
        p->spindashing = 0u;
        p->rolling = 0u;
        p->off_x = 6;
        p->off_y = 14;
        b->dash_active = 0u;
    }
}

/* Clamp Super Sonic X to [0, Q(480)] and zero horizontal velocity on clamp */
static void xtra_clamp_player_x(SnPlayerState *p) {
    sn_s32 orig = p->qWorldX;
    sn_s32 qx = orig;
    if (qx < 0L) {
        qx = 0L;
    } else if (qx > SN_Q(480)) {
        qx = SN_Q(480);
    }
    if (qx != orig) {
        if (p->in_air == 0u) {
            p->qSpeedGround = 0;
        }
        p->qSpeedAirX = 0;
    }
    p->qWorldX = qx;
}

/* Double Player_UpdatePosition per frame (player_super_sonic.c) */
static void xtra_integrate_player_2x(SnPlayerState *p) {
    sn_s32 qx = p->qWorldX;
    sn_s32 qy = p->qWorldY;
    sn_s32 dx = (sn_s32)p->qSpeedAirX;
    sn_s32 dy = (sn_s32)p->qSpeedAirY;
    qx = qx + dx + dx;
    qy = qy + dy + dy;
    p->qWorldX = qx;
    p->qWorldY = qy;
}

/* SA1 sub_8049BAC (Player__sub_8049BAC.inc) */
static int xtra_try_boost_dash(SnBossXtra *b, SnPlayerState *p, sn_u8 pad_pressed, sn_u8 btn_atk) {
    sn_u8 cd = b->dash_cd;
    int ready = 0;
    if (cd == 0u) {
        ready = 1;
    } else {
        cd = (sn_u8)(cd - 1u);
        b->dash_cd = cd;
        if (cd == 0u) {
            ready = 1;
        }
    }
    if (ready && (pad_pressed & btn_atk) != 0u) {
        b->dash_cd = 8u;
        b->dash_active = 1u;
        b->dash_aura_t = 16u;
        p->qSpeedGround = 0x0400; /* Q(4) */
        p->qSpeedAirX = 0;
        p->qSpeedAirY = 0;
        sn_sfx_play(SN_SFX_ATTACK);
        return 1;
    }
    return 0;
}

/* Step Super Egg Robot main body state machine (Task_SuperEggRobotInit) */
static void xtra_step_boss_main(SnBossXtra *b, SnPlayerState *p, SnEntityWorld *w, SnTerrainCtx *tctx) {
    sn_s32 res;
    sn_s32 qx;
    sn_s32 qy;
    sn_u8 st;

    if ((b->flags58 & SER_FLAG_WAIT) == 0uL) {
        if ((b->flags58 & SER_FLAG_AIR) != 0uL) {
            /* sub_8052424 + sub_8052468 + sub_80523F8 */
            qx = b->qx + (sn_s32)b->qvx;
            qy = b->qy + (sn_s32)b->qvy;
            b->qx = qx;
            b->qy = qy;
            b->qvx = (sn_s16)(b->qvx + b->qax);
            b->qvy = (sn_s16)(b->qvy + b->qay + 0x0010);
            res = xtra_boss_terrain_probe(b, p, tctx);
            if (res < 0L) {
                qy = b->qy + (res << 8);
                b->qy = qy;
                b->flags58 &= ~SER_FLAG_AIR;
                b->qvy = 0;
            }
        } else {
            /* sub_80523D4 + sub_8052424 */
            res = xtra_boss_terrain_probe(b, p, tctx);
            if (res <= 3L) {
                b->qvy = (sn_s16)(res << 8);
            } else {
                b->flags58 |= SER_FLAG_AIR;
            }
            qx = b->qx + (sn_s32)b->qvx;
            qy = b->qy + (sn_s32)b->qvy;
            b->qx = qx;
            b->qy = qy;
            b->qvx = (sn_s16)(b->qvx + b->qax);
            b->qvy = (sn_s16)(b->qvy + b->qay);
        }
    }

    st = b->state;
    if (st == 0u) {
        if (b->qx < SN_Q(416)) {
            b->qy = -SN_Q(128);
            b->qvy = 0;
            b->qvx = 0x0400; /* Q(4) */
        } else {
            b->qax = -0x0010;
            b->next_state = 1u;
        }
    } else if (st == 1u) {
        if (b->qx < SN_Q(416)) {
            b->qax = 0;
            b->qvx = 0;
            b->qx = SN_Q(416);
            b->next_state = 2u;
        } else if (b->qvx < -0x0200) {
            b->qvx = -0x0200;
        }
    } else if (st == 2u) {
        if ((b->flags58 & SER_FLAG_AIR) == 0uL) {
            b->next_state = (sn_u8)(b->next_state + 1u);
        }
    } else if (st == 3u) {
        sn_s16 t = b->state_timer;
        b->state_timer = (sn_s16)(t + 1);
        if (t >= 60) {
            b->next_state = (sn_u8)(b->next_state + 1u);
        }
    } else if (st == 9u) {
        sn_s16 t = b->state_timer;
        b->state_timer = (sn_s16)(t + 1);
        if (t >= 300) {
            b->laser_reps = 0;
            b->next_state = (sn_u8)(b->next_state + 1u);
        }
    } else if (st == 4u || st == 5u || st == 6u || st == 7u || st == 8u || st == 10u || st == 11u) {
        if (b->part_done_mask != 0uL) {
            b->next_state = (sn_u8)(b->next_state + 1u);
        }
    } else if (st == 12u) {
        if (b->part_done_mask != 0uL) {
            b->laser_reps = (sn_s16)(b->laser_reps + 1);
            if (b->laser_reps < 4) {
                b->next_state = 11u;
            } else {
                b->next_state = 3u;
            }
        }
    } else if (st == 13u) {
        if (b->part_done_mask != 0uL) {
            b->next_state = 14u;
        }
    } else if (st == 14u) {
        if ((b->flags58 & SER_FLAG_AIR) == 0uL) {
            b->qax = -0x0010;
            if (b->qvx < -0x0600) {
                b->qvx = -0x0600;
                b->qax = 0;
            }
            if (b->qx <= -SN_Q(120)) {
                b->qvx = 0;
            }
        }
    } else {
        b->qvx = 0;
        b->qax = 0;
    }

    if ((b->flags58 & SER_FLAG_DEAD) != 0uL) {
        sn_s16 fade = (sn_s16)(b->state_timer - 120);
        if (fade < 0) {
            fade = 0;
        }
        fade = (sn_s16)(fade >> 2);
        if (fade > 16) {
            fade = 16;
        }
        if (fade == 16) {
            if (b->cleared == 0u) {
                sn_u32 rc = (sn_u32)p->ring_count;
                sn_u32 rbonus = (rc << 6) + (rc << 5) + (rc << 2);
                sn_u32 tbonus = sn_calc_time_bonus(p->timer_secs);
                b->results_bonus = rbonus + tbonus;
                b->results_active = 1u;
                b->results_timer = 0u;
                b->cleared = 1u;
                p->act_cleared = 1u;
                sn_bgm_play(SN_BGM_EXTRA_CLEAR);
            }
            return;
        }
        /* Defeat explosions (sub_80520B8 -> sub_8017540) */
        if ((b->stage_time & 0x0FuL) == 0uL || (b->state == 14u && (b->stage_time & 7uL) == 0uL)) {
            sn_s32 rx = (sn_s32)((sn_player_pseudo_random(p) << 10) >> 18) - SN_Q(32);
            sn_s32 ry = (sn_s32)((sn_player_pseudo_random(p) << 9) >> 17) - SN_Q(64);
            sn_s16 ex = (sn_s16)((b->qx + rx) >> 8);
            sn_s16 ey = (sn_s16)((b->qy + SN_Q(b->base_y) + ry) >> 8);
            sn_entities_spawn_boss_explosion(w, p, ex, ey);
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
        }
        if (b->state_timer < 32766) {
            b->state_timer = (sn_s16)(b->state_timer + 1);
        }
    } else if (b->state > 1u) {
        b->cap_timer = (sn_s16)(b->cap_timer - 1);
        if (b->cap_timer <= 0) {
            sn_s32 cx;
            sn_s32 cy;
            b->cap_timer = 240;
            cx = b->qx - SN_Q(21);
            cy = b->qy + SN_Q(b->base_y) - SN_Q(10);
            xtra_spawn_capsule(b, cx, cy);
        }
    }

    if (b->state != b->next_state) {
        b->head_u4 = 0u;
        b->farm_u4 = 0u;
        b->barm_u4 = 0u;
        b->part_done_mask = 0uL;
        b->state_timer = 0;
        b->state = b->next_state;
    }
}

/* File-scope part coordinate scratch (avoids NgpCraft 16-bit narrowing on large stack s32 arrays) */
static sn_s32 s_xtra_pqx[SN_XTRA_PARTS];
static sn_s32 s_xtra_pqy[SN_XTRA_PARTS];

static sn_s32 xtra_add_s32_s16(sn_s32 base, sn_s16 delta) {
    return base + (sn_s32)delta;
}

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
/* Isolated wrapper avoids NgpCraft 0.1.0-alpha register-alias bug when passing two struct-member pointers */
static void xtra_run_kinematics(SnBossXtra *b) {
    sn_u16 *u70 = b->part_u70;
    const sn_u16 *u76 = b->part_u76;
    ngpc_xtra_kinematics(u70, u76, s_xtra_pqx, s_xtra_pqy);
}
#endif

/* Step all 18 articulated parts in SA1 creation order (parts[0..17]) and draw priority sprites */
static void xtra_step_boss_parts(SnBossXtra *b, SnPlayerState *p, SnEntityWorld *w) {
    sn_u8 st = b->state;
    sn_u8 dead = (sn_u8)(((b->flags58 & SER_FLAG_DEAD) != 0uL) ? 1u : 0u);
    sn_s32 base_qy = SN_Q(b->base_y);
    sn_s32 qx0 = b->qx;
    sn_s32 qy0 = xtra_root_qy(b->qy, b->base_y);
    sn_s16 front_fx = 0;
    sn_s16 front_fy = 0;
    sn_s16 back_fx = 0;
    sn_s16 back_fy = 0;

    /* Part 0: Torso (sub_8050888) */
    {
        sn_s16 px0 = (sn_s16)(p->qWorldX >> 8);
        sn_s16 tx0 = (sn_s16)(qx0 >> 8);
        s_xtra_pqx[0] = qx0;
        s_xtra_pqy[0] = qy0;
        b->part_u70[0] = b->part_u76[0];
        if (p->invuln_timer == 0u && dead == 0u &&
            px0 >= (sn_s16)(tx0 - 40) && px0 <= (sn_s16)(tx0 + 40)) {
            (void)xtra_hit_player_hurt(b, p, tx0, (sn_s16)(qy0 >> 8), -24, -28, 24, 44);
        }
    }
    if (st == 4u || st == 5u) {
        sn_s16 tv = (sn_s16)(b->part_u76[2] - 0x4000u);
        tv = (sn_s16)(tv >> 2);
        if (st == 4u) {
            (void)XTRA_SLEW(b, 0u, (sn_u16)tv, 64u);
        } else {
            b->part_u76[0] = (sn_u16)tv;
        }
    } else if (st == 6u || st == 7u) {
        sn_s16 tv = (sn_s16)(b->part_u76[7] - 0x4000u);
        tv = (sn_s16)(tv >> 2);
        if (st == 6u) {
            (void)XTRA_SLEW(b, 0u, (sn_u16)tv, 64u);
        } else {
            b->part_u76[0] = (sn_u16)tv;
        }
    } else if (st == 0u) {
        (void)XTRA_SLEW(b, 0u, 0x0800u, 0x0080u);
    } else if (st == 1u) {
        (void)XTRA_SLEW(b, 0u, 0xF800u, 0x0080u);
    } else if (st == 13u) {
        (void)XTRA_SLEW(b, 0u, 0x0000u, 0x0080u);
    } else if (st == 14u) {
        (void)XTRA_SLEW(b, 0u, 0x4000u, 0x0200u);
    } else {
        (void)XTRA_SLEW(b, 0u, 0x0000u, 0x0080u);
    }

    /* Compute all 17 child transforms in strict topological order (pure-register ASM on NGPC) */
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
    xtra_run_kinematics(b);
#else
    {
        sn_u8 i;
        for (i = 1u; i < SN_XTRA_PARTS; ++i) {
            sn_u32 ui = (sn_u32)i;
            sn_u32 pi = (sn_u32)g_xtra_parent[ui];
            sn_u16 pa10 = (sn_u16)(b->part_u70[pi] >> 6);
            sn_s16 c = XTRA_COS_24_8(pa10);
            sn_s16 s = XTRA_SIN_24_8(pa10);
            sn_s16 ox = (sn_s16)g_xtra_ox[ui];
            sn_s16 oy = (sn_s16)g_xtra_oy[ui];
            sn_s16 dx = (ox != 0) ? (sn_s16)(ox * c - oy * s) : (sn_s16)(0 - oy * s);
            sn_s16 dy = (ox != 0) ? (sn_s16)(ox * s + oy * c) : (sn_s16)(oy * c);
            sn_s32 nx = s_xtra_pqx[pi] + (sn_s32)dx;
            sn_s32 ny = s_xtra_pqy[pi] + (sn_s32)dy;
            s_xtra_pqx[ui] = nx;
            s_xtra_pqy[ui] = ny;
            b->part_u70[ui] = (sn_u16)(b->part_u76[ui] + b->part_u70[pi]);
        }
    }
#endif

    /* Parts 1..17 state & hitbox updates unrolled in strict SA1 creation order (zero 17x if-chain) */
    /* Part 1: Head (sub_8050A88 + boss_xtra__sub_8050A88.inc) */
    {
        sn_s16 hx = (sn_s16)(s_xtra_pqx[1] >> 8);
        sn_s16 hy = (sn_s16)(s_xtra_pqy[1] >> 8);
        sn_s16 px1 = (sn_s16)(p->qWorldX >> 8);
        if (px1 >= (sn_s16)(hx - 40) && px1 <= (sn_s16)(hx + 32)) {
        if (b->dash_active != 0u && xtra_hit_player_atk(b, p, hx, hy, -16, -24, 12, -4)) {
            if (dead == 0u && b->invuln == 0u) {
                b->invuln = 0x20u;
                b->dash_active = 0u;
                p->invuln_timer = 8u;
                p->qSpeedAirX = -0x0200;
                p->qSpeedGround = -0x0200;
                sn_sfx_play(SN_SFX_BOSS_HIT);
                if (b->hp > 0u) {
                    sn_u8 nhp = (sn_u8)(b->hp - 1u);
                    b->hp = nhp;
                    if (nhp == 0u) {
                        b->state = 13u;
                        b->next_state = 13u;
                        st = 13u;
                        b->qvx = 0x0180;
                        b->qvy = -0x0100;
                        b->flags58 |= SER_FLAG_DEAD;
                        dead = 1u;
                        b->state_timer = 0;
                        p->stage_flags |= SN_STG_ACT_START;
                        sn_player_add_score(p, 1000u);
                        sn_sfx_play(SN_SFX_BOSS_EXPLODE);
                    }
                }
            }
        } else if (p->invuln_timer == 0u && dead == 0u) {
            (void)xtra_hit_player_hurt(b, p, hx, hy, -16, -24, 12, 12);
        }
        }
        if (b->invuln != 0u) {
            b->invuln = (sn_u8)(b->invuln - 1u);
        }
        if (st == 2u || st == 3u) {
            (void)XTRA_SLEW(b, 1u, 0x0000u, 0x0200u);
        } else if (st == 10u) {
            if (XTRA_SLEW(b, 1u, 0xF000u, 0x0200u)) {
                b->part_done_mask |= (1uL << 1);
            }
        } else if (st == 11u) {
            if (b->head_u4 == 0u) sn_sfx_play(SN_SFX_BOSS_SLAM);
            if (b->head_u4 > 15u) {
                b->part_done_mask |= (1uL << 1);
            } else {
                b->head_u4 = (sn_u16)(b->head_u4 + 1u);
            }
        } else if (st == 12u) {
            if ((b->head_u4 & 7u) == 0u) {
                sn_s32 lx = s_xtra_pqx[1] - ((sn_s32)b->head_u4 << 10) - SN_Q(100);
                if (lx < -SN_Q(32)) {
                    b->part_done_mask |= (1uL << 1);
                } else {
                    xtra_spawn_laser(b, lx, base_qy);
                }
            }
            b->head_u4 = (sn_u16)(b->head_u4 + 1u);
        } else if (st == 13u) {
            (void)XTRA_SLEW(b, 1u, 0x1800u, 0x0100u);
        } else if (st == 14u) {
            (void)XTRA_SLEW(b, 1u, 0x2000u, 0x0100u);
        } else {
            (void)XTRA_SLEW(b, 1u, 0x0000u, 0x0100u);
        }
    }

    /* Part 2: Front shoulder */
    if (st == 2u) {
        (void)XTRA_SLEW(b, 2u, 0x0000u, 0x0100u);
    } else if (st == 3u) {
        (void)XTRA_SLEW(b, 2u, 0x1000u, 0x0200u);
    } else if (st == 4u) {
        (void)XTRA_SLEW(b, 2u, 0x6000u, 0x0100u);
        if (b->part_u76[2] == 0x6000u) {
            sn_u16 u4 = b->farm_u4;
            b->farm_u4 = (sn_u16)(u4 + 1u);
            if (u4 >= 30u) b->part_done_mask |= (1uL << 2);
        }
    } else if (st == 5u) {
        sn_u16 u4 = b->farm_u4;
        sn_u16 cl = (u4 > 16u) ? 16u : u4;
        sn_u16 ca = (sn_u16)((cl << 4) & 0x03FFu);
        sn_u16 sub_v = (sn_u16)((sn_u16)(0x0100 - XTRA_COS_24_8(ca)) << 6);
        (void)XTRA_SLEW(b, 2u, (sn_u16)(0x5800u - sub_v), 0x0800u);
        b->farm_u4 = (sn_u16)(u4 + 1u);
        if (u4 >= 76u) b->part_done_mask |= (1uL << 2);
    } else if (st == 6u || st == 7u) {
        /* hold */
    } else if (st == 8u || st == 9u) {
        if (XTRA_SLEW(b, 2u, 0xF000u, 0x0100u)) {
            sn_s16 t = b->state_timer;
            b->state_timer = (sn_s16)(t + 1);
            if (t >= 60) b->part_done_mask |= (1uL << 2);
        }
    } else if (st == 13u) {
        (void)XTRA_SLEW(b, 2u, 0xD000u, 0x0400u);
    } else if (st == 14u) {
        (void)XTRA_SLEW(b, 2u, 0xF000u, 0x0100u);
    } else {
        (void)XTRA_SLEW(b, 2u, 0x0000u, 0x0100u);
    }

    /* Part 3: Front arm link 1 */
    (void)XTRA_SLEW(b, 3u, 0x0000u, 0x0100u);

    /* Part 4: Front elbow */
    if (st == 2u)      (void)XTRA_SLEW(b, 4u, 0x0000u, 0x0100u);
    else if (st == 3u) (void)XTRA_SLEW(b, 4u, 0x6000u, 0x0200u);
    else if (st == 4u) (void)XTRA_SLEW(b, 4u, 0x6000u, 0x0100u);
    else if (st == 5u) (void)XTRA_SLEW(b, 4u, 0x1000u, 0x0400u);
    else if (st == 6u || st == 7u) { /* hold */ }
    else if (st == 8u) (void)XTRA_SLEW(b, 4u, 0x4000u, 0x0200u);
    else if (st == 9u) {
        sn_u32 r = sn_player_pseudo_random(p);
        (void)XTRA_SLEW(b, 4u, (sn_u16)(0x4000u - (sn_u16)((r << 12) >> 20)), 0x1000u);
    } else if (st == 13u) (void)XTRA_SLEW(b, 4u, 0x2000u, 0x0400u);
    else if (st == 14u) (void)XTRA_SLEW(b, 4u, 0x1000u, 0x0100u);
    else (void)XTRA_SLEW(b, 4u, 0x0000u, 0x0100u);

    /* Part 5: Front arm link 2 */
    (void)XTRA_SLEW(b, 5u, 0x0000u, 0x0100u);

    /* Part 6: Front fist */
    {
        sn_u16 fa10 = (sn_u16)(((sn_u16)(b->part_u70[6] - 0x4000u) >> 6) & 0x03FFu);
        sn_s16 fc = XTRA_COS_24_8(fa10);
        sn_s16 fs = XTRA_SIN_24_8(fa10);
        sn_s16 fx = (sn_s16)((s_xtra_pqx[6] >> 8) + ((sn_s16)((0 - fc) * 23) >> 8));
        sn_s16 fy = (sn_s16)((s_xtra_pqy[6] >> 8) + ((sn_s16)((0 - fs) * 23) >> 8));
        front_fx = fx;
        front_fy = fy;
        if (p->invuln_timer == 0u && dead == 0u) {
            sn_s16 px6 = (sn_s16)(p->qWorldX >> 8);
            if (px6 >= (sn_s16)(fx - 24) && px6 <= (sn_s16)(fx + 24)) {
                (void)xtra_hit_player_hurt(b, p, fx, fy, -7, -7, 7, 7);
            }
        }
        if (st == 2u)      (void)XTRA_SLEW(b, 6u, 0x4000u, 0x0200u);
        else if (st == 3u) (void)XTRA_SLEW(b, 6u, 0x0000u, 0x0200u);
        else if (st == 8u) (void)XTRA_SLEW(b, 6u, (sn_u16)(0u - b->part_u70[5]), 0x0200u);
        else if (st == 9u) {
            (void)XTRA_SLEW(b, 6u, (sn_u16)(0u - b->part_u70[5]), 0x0200u);
            if ((b->stage_time & 0x1FuL) == 0uL) {
                sn_u8 rkind = ((sn_player_pseudo_random(p) & 0x30000uL) == 0uL) ? 1u : 0u;
                xtra_spawn_rock(b, p, s_xtra_pqx[6], xtra_add_s32_s16(s_xtra_pqy[6], 0x1700), rkind);
            }
        } else if (st == 13u) (void)XTRA_SLEW(b, 6u, 0xB000u, 0x0400u);
        else (void)XTRA_SLEW(b, 6u, 0x0000u, 0x0100u);
    }

    /* Part 7: Back shoulder */
    if (st == 2u) {
        (void)XTRA_SLEW(b, 7u, 0x0000u, 0x0100u);
    } else if (st == 3u) {
        (void)XTRA_SLEW(b, 7u, 0x2000u, 0x0200u);
    } else if (st == 4u || st == 5u) {
        /* hold */
    } else if (st == 6u) {
        (void)XTRA_SLEW(b, 7u, 0x6000u, 0x0100u);
        if (b->part_u76[7] == 0x6000u) {
            sn_u16 u4 = b->barm_u4;
            b->barm_u4 = (sn_u16)(u4 + 1u);
            if (u4 >= 30u) b->part_done_mask |= (1uL << 7);
        }
    } else if (st == 7u) {
        sn_u16 u4 = b->barm_u4;
        sn_u16 cl = (u4 > 16u) ? 16u : u4;
        sn_u16 ca = (sn_u16)((cl << 4) & 0x03FFu);
        sn_u16 sub_v = (sn_u16)((sn_u16)(0x0100 - XTRA_COS_24_8(ca)) << 6);
        (void)XTRA_SLEW(b, 7u, (sn_u16)(0x6000u - sub_v), 0x0800u);
        b->barm_u4 = (sn_u16)(u4 + 1u);
        if (u4 >= 76u) b->part_done_mask |= (1uL << 7);
    } else if (st == 8u || st == 9u) {
        if (XTRA_SLEW(b, 7u, 0xF000u, 0x0100u)) {
            sn_s16 t = b->state_timer;
            b->state_timer = (sn_s16)(t + 1);
            if (t >= 60) b->part_done_mask |= (1uL << 7);
        }
    } else if (st == 13u) {
        (void)XTRA_SLEW(b, 7u, 0xD000u, 0x0400u);
    } else if (st == 14u) {
        (void)XTRA_SLEW(b, 7u, 0xF000u, 0x0100u);
    } else {
        (void)XTRA_SLEW(b, 7u, 0x0000u, 0x0100u);
    }

    /* Part 8: Back arm link 1 */
    (void)XTRA_SLEW(b, 8u, 0x0000u, 0x0100u);

    /* Part 9: Back elbow */
    if (st == 2u)      (void)XTRA_SLEW(b, 9u, 0x0000u, 0x0100u);
    else if (st == 3u) (void)XTRA_SLEW(b, 9u, 0x6800u, 0x0200u);
    else if (st == 4u || st == 5u) { /* hold */ }
    else if (st == 6u) (void)XTRA_SLEW(b, 9u, 0x6000u, 0x0100u);
    else if (st == 7u) (void)XTRA_SLEW(b, 9u, 0x1000u, 0x0400u);
    else if (st == 8u) (void)XTRA_SLEW(b, 9u, 0x4000u, 0x0200u);
    else if (st == 9u) {
        sn_u32 r = sn_player_pseudo_random(p);
        (void)XTRA_SLEW(b, 9u, (sn_u16)(0x4000u - (sn_u16)((r << 12) >> 20)), 0x1000u);
    } else if (st == 13u) (void)XTRA_SLEW(b, 9u, 0x2000u, 0x0400u);
    else if (st == 14u) (void)XTRA_SLEW(b, 9u, 0x1000u, 0x0100u);
    else (void)XTRA_SLEW(b, 9u, 0x0000u, 0x0100u);

    /* Part 10: Back arm link 2 */
    (void)XTRA_SLEW(b, 10u, 0x0000u, 0x0100u);

    /* Part 11: Back fist */
    {
        sn_u16 fa10 = (sn_u16)(((sn_u16)(b->part_u70[11] - 0x4000u) >> 6) & 0x03FFu);
        sn_s16 fc = XTRA_COS_24_8(fa10);
        sn_s16 fs = XTRA_SIN_24_8(fa10);
        sn_s16 fx = (sn_s16)((s_xtra_pqx[11] >> 8) + ((sn_s16)((0 - fc) * 23) >> 8));
        sn_s16 fy = (sn_s16)((s_xtra_pqy[11] >> 8) + ((sn_s16)((0 - fs) * 23) >> 8));
        back_fx = fx;
        back_fy = fy;
        if (p->invuln_timer == 0u && dead == 0u) {
            sn_s16 px11 = (sn_s16)(p->qWorldX >> 8);
            if (px11 >= (sn_s16)(fx - 24) && px11 <= (sn_s16)(fx + 24)) {
                (void)xtra_hit_player_hurt(b, p, fx, fy, -7, -7, 7, 7);
            }
        }
        if (st == 2u)      (void)XTRA_SLEW(b, 11u, 0x4000u, 0x0200u);
        else if (st == 3u) (void)XTRA_SLEW(b, 11u, 0x0000u, 0x0200u);
        else if (st == 8u) (void)XTRA_SLEW(b, 11u, (sn_u16)(0u - b->part_u70[10]), 0x0200u);
        else if (st == 9u) {
            (void)XTRA_SLEW(b, 11u, (sn_u16)(0u - b->part_u70[10]), 0x0200u);
            if ((b->stage_time & 0x1FuL) == 0uL) {
                sn_u8 rkind = ((sn_player_pseudo_random(p) & 0x30000uL) == 0uL) ? 1u : 0u;
                xtra_spawn_rock(b, p, s_xtra_pqx[11], xtra_add_s32_s16(s_xtra_pqy[11], 0x1700), rkind);
            }
        } else if (st == 13u) (void)XTRA_SLEW(b, 11u, 0xB000u, 0x0400u);
        else (void)XTRA_SLEW(b, 11u, 0x0000u, 0x0100u);
    }

    /* Parts 12 & 15: Thighs */
    if (st == 2u || st == 3u) {
        (void)XTRA_SLEW(b, 12u, 0x0000u, 0x0200u);
        (void)XTRA_SLEW(b, 15u, 0x0000u, 0x0200u);
    } else if (st == 4u) {
        (void)XTRA_SLEW(b, 12u, b->part_u76[0], 0x0100u);
        (void)XTRA_SLEW(b, 15u, b->part_u76[0], 0x0100u);
    } else if (st == 5u) {
        (void)XTRA_SLEW(b, 15u, 0xE800u, 0x0200u);
    } else if (st == 6u) {
        /* hold */
    } else if (st == 7u) {
        (void)XTRA_SLEW(b, 12u, 0xE800u, 0x0200u);
    } else if (st == 0u) {
        (void)XTRA_SLEW(b, 12u, 0x1000u, 0x0080u);
        (void)XTRA_SLEW(b, 15u, 0x1000u, 0x0080u);
    } else if (st == 13u) {
        (void)XTRA_SLEW(b, 12u, 0x4000u, 0x0200u);
        if (b->invuln == 0u && b->part_u76[12] == 0x4000u) b->part_done_mask |= (1uL << 12);
        (void)XTRA_SLEW(b, 15u, 0x4000u, 0x0200u);
        if (b->invuln == 0u && b->part_u76[15] == 0x4000u) b->part_done_mask |= (1uL << 15);
    } else if (st == 14u) {
        (void)XTRA_SLEW(b, 12u, 0xE800u, 0x0100u);
        (void)XTRA_SLEW(b, 15u, 0xE800u, 0x0100u);
    } else {
        (void)XTRA_SLEW(b, 12u, 0x0000u, 0x0080u);
        (void)XTRA_SLEW(b, 15u, 0x0000u, 0x0080u);
    }

    /* Parts 13 & 16: Shins */
    if (st == 2u || st == 8u || st == 9u) {
        (void)XTRA_SLEW(b, 13u, 0x0000u, 0x0200u);
        (void)XTRA_SLEW(b, 16u, 0x0000u, 0x0200u);
    } else if (st == 0u) {
        (void)XTRA_SLEW(b, 13u, 0x2000u, 0x0080u);
        (void)XTRA_SLEW(b, 16u, 0x2000u, 0x0080u);
    } else if (st == 1u) {
        (void)XTRA_SLEW(b, 13u, 0xE000u, 0x0080u);
        (void)XTRA_SLEW(b, 16u, 0xE000u, 0x0080u);
    } else if (st == 13u) {
        (void)XTRA_SLEW(b, 13u, 0x0000u, 0x0400u);
        (void)XTRA_SLEW(b, 16u, 0x0000u, 0x0400u);
    } else if (st == 14u) {
        (void)XTRA_SLEW(b, 13u, 0x1800u, 0x0100u);
        (void)XTRA_SLEW(b, 16u, 0x1800u, 0x0100u);
    } else {
        (void)XTRA_SLEW(b, 13u, 0x2000u, 0x0100u);
        (void)XTRA_SLEW(b, 16u, 0x2000u, 0x0100u);
    }

    /* Parts 14 & 17: Feet */
    if (st == 2u || st == 3u) {
        /* hold */
    } else if (st >= 4u && st <= 7u) {
        (void)XTRA_SLEW(b, 14u, (b->part_u70[14] < 0x1000u) ? (sn_u16)(0u - b->part_u70[14]) : 0x0000u, 0x0100u);
        (void)XTRA_SLEW(b, 17u, (b->part_u70[17] < 0x1000u) ? (sn_u16)(0u - b->part_u70[17]) : 0x0000u, 0x0100u);
    } else if (st == 0u || st == 11u || st == 12u) {
        (void)XTRA_SLEW(b, 14u, 0xE000u, 0x0100u);
        (void)XTRA_SLEW(b, 17u, 0xE000u, 0x0100u);
    } else if (st == 13u) {
        (void)XTRA_SLEW(b, 14u, 0xF800u, 0x0400u);
        (void)XTRA_SLEW(b, 17u, 0xF800u, 0x0400u);
    } else {
        (void)XTRA_SLEW(b, 14u, 0x0000u, 0x0100u);
        (void)XTRA_SLEW(b, 17u, 0x0000u, 0x0100u);
    }

    /* Update terrain probe cache for next frame's sub_8050194 */
    b->probe_qx[0] = s_xtra_pqx[0];
    b->probe_qy[0] = s_xtra_pqy[0];
    b->probe_qx[1] = s_xtra_pqx[14];
    b->probe_qy[1] = s_xtra_pqy[14];
    b->probe_qx[2] = s_xtra_pqx[17];
    b->probe_qy[2] = s_xtra_pqy[17];

    /* Emit priority boss core (Head weakpoint + Torso + Active attacking Fist <= 23 cells)
     * so HUD + Super Sonic + Boss Core + incoming hazards stay inside the 64-sprite K2GE OAM cap.
     * Secondary limbs and joints follow prio_end so they never evict weakpoints, lasers, rocks, or rings. */
    {
        sn_s16 tx = (sn_s16)(s_xtra_pqx[0] >> 8);
        xtra_update_draw_x_bounds(p);
        if (tx >= s_xtra_draw_lo_x && tx <= s_xtra_draw_hi_x) {
            sn_u16 torso_spr = ((b->stage_time & 4uL) != 0uL) ? OBJ_SPR_XTRA_TORSO_1 : OBJ_SPR_XTRA_TORSO_0;
            sn_u16 head_spr = (st == 11u) ? OBJ_SPR_XTRA_HEAD_1 : OBJ_SPR_XTRA_HEAD_0;
            sn_u16 arm_spr = ((b->stage_time & 4uL) != 0uL) ? OBJ_SPR_XTRA_ARM_1 : OBJ_SPR_XTRA_ARM_0;
            sn_u8 flash_hide = (sn_u8)((b->invuln != 0u && (b->stage_time & 2uL) == 0uL) ? 1u : 0u);
            sn_u8 back_arm_active = (sn_u8)((st == 6u || st == 7u) ? 1u : 0u);
            sn_s16 fl_y = (s_xtra_foot_fl > 200) ? s_xtra_foot_fl : (sn_s16)(b->base_y + 6);
            sn_s16 max_arm_y = (sn_s16)(fl_y - 7);
            sn_s16 max_leg_y = (sn_s16)(fl_y - 8);
            sn_s16 f_arm_y = (front_fy > max_arm_y) ? max_arm_y : front_fy;
            sn_s16 b_arm_y = (back_fy > max_arm_y) ? max_arm_y : back_fy;
            sn_s16 f_leg_y = (sn_s16)((s_xtra_pqy[14] >> 8) + s_xtra_f_sole - 8);
            sn_s16 b_leg_y = (sn_s16)((s_xtra_pqy[17] >> 8) + s_xtra_b_sole - 8);
            if (f_leg_y > max_leg_y) f_leg_y = max_leg_y;
            if (b_leg_y > max_leg_y) b_leg_y = max_leg_y;

            /* Priority core: weakpoint head, main torso, and active attacking fist */
            if (flash_hide == 0u) {
                sn_entities_add_draw(w, (sn_s16)(s_xtra_pqx[1] >> 8), (sn_s16)(s_xtra_pqy[1] >> 8), head_spr, 0u);
            }
            sn_entities_add_draw(w, tx, (sn_s16)(s_xtra_pqy[0] >> 8), torso_spr, 0u);
            if (back_arm_active != 0u) {
                sn_entities_add_draw(w, back_fx, b_arm_y, arm_spr, 0u);
            } else {
                sn_entities_add_draw(w, front_fx, f_arm_y, arm_spr, 0u);
            }
            sn_entities_mark_prio_end(w);

            /* Eye charge telegraph during state 11 (1 cell, promoted to critical tier by spr_render) */
            if (st == 11u) {
                sn_entities_add_draw(w, (sn_s16)((s_xtra_pqx[1] >> 8) - 14), (sn_s16)((s_xtra_pqy[1] >> 8) - 8), OBJ_SPR_XTRA_CHARGE, 0u);
            }

            /* Secondary limbs: draw thruster feet at foot joints [14]/[17] flush with lunar surface */
            sn_entities_add_draw(w, (sn_s16)(s_xtra_pqx[14] >> 8), f_leg_y, OBJ_SPR_XTRA_LEG, 0u);
            if (st == 8u || st == 9u) {
                sn_entities_add_draw(w, back_fx, b_arm_y, arm_spr, 0u);
            } else if (back_arm_active != 0u) {
                sn_entities_add_draw(w, front_fx, f_arm_y, arm_spr, 0u);
            } else {
                sn_entities_add_draw(w, (sn_s16)(s_xtra_pqx[17] >> 8), b_leg_y, OBJ_SPR_XTRA_LEG, 0u);
            }
        } else {
            sn_entities_mark_prio_end(w);
        }
    }
}

/* Step active scattered rings (priority 0x2001, created on stage init before capsules),
 * then capsules, rocks, and ground lasers */
static void xtra_step_hazards(SnBossXtra *b, SnPlayerState *p, SnEntityWorld *w,
                              SnTerrainCtx *tctx, sn_u8 pad_pressed) {
    sn_u8 i;
    sn_u8 dead = (sn_u8)(((b->flags58 & SER_FLAG_DEAD) != 0uL) ? 1u : 0u);
    sn_s16 view_lo;
    sn_s16 view_hi;

    /* Reuse draw bounds already computed by xtra_step_boss_parts on this frame */
    view_lo = s_xtra_draw_lo_x;
    view_hi = s_xtra_draw_hi_x;

    /* RingsScatterSingleplayer_NormalGravity (rings_scatter.c:131-132, 525-660):
     * runs before newly spawned capsules so rings born this frame stay at timer=256 until next frame */
    if (w->scatter_active > 0u) {
        SnScatterRing *sr = w->scatter;
        sn_s16 px = (sn_s16)(p->qWorldX >> 8);
        sn_s16 py = (sn_s16)(p->qWorldY >> 8);
        sn_u8 rem = 0u;
        sn_u8 left = w->scatter_active;
        for (i = 0u; i < SN_MAX_SCATTER_RINGS && left > 0u; ++i, ++sr) {
            sn_s16 rx;
            sn_s16 ry;
            sn_u16 rt;
            sn_s16 rvy;
            if (sr->active == 0u) {
                continue;
            }
            left--;
            sr->qx = sr->qx + (sn_s32)sr->vx;
            sr->qy = sr->qy + (sn_s32)sr->vy;
            rx = (sn_s16)(sr->qx >> 8);
            ry = (sn_s16)(sr->qy >> 8);
            rt = sr->timer;
            if (p->dead_timer == 0u && rt <= 224u) {
                if ((sn_s16)(rx - 8) <= (sn_s16)(px + 14) && (sn_s16)(px - 13) <= (sn_s16)(rx + 8) &&
                    (sn_s16)(ry - 16) <= (sn_s16)(py + 6) && (sn_s16)(py - 10) <= ry) {
                    sr->active = 0u;
                    sr->timer = 0u;
                    sn_player_add_rings(p, 1u);
                    sn_sfx_play(SN_SFX_RING);
                    continue;
                }
            }
            rvy = sr->vy;
            if (rvy > 0) {
                sn_s16 adj_x = xtra_scroll_coord(b, rx);
                sn_s32 res = XTRA_PROBE_1TILE_Y(tctx, ry, adj_x, p->layer);
                if (res <= 0L) {
                    sr->qy = sr->qy + (res << 8);
                    rvy = (sn_s16)((rvy >> 2) - rvy);
                }
            }
            sr->vy = (sn_s16)(rvy + 7);
            if (rt <= 1u) {
                sr->active = 0u;
                sr->timer = 0u;
            } else {
                sr->timer = (sn_u16)(rt - 1u);
                rem = (sn_u8)(rem + 1u);
            }
        }
        w->scatter_active = rem;
    }

    /* Capsules (Task_804AC4C -> Task_804AD0C -> Task_804B370 -> Task_804AE14 -> Task_804AF00) */
    if (b->caps_active > 0u) {
        SnXtraCapsule *cp = b->caps;
        sn_u8 cap_rem = 0u;
        sn_u8 cap_left = b->caps_active;
        for (i = 0u; i < SN_XTRA_CAPSULES && cap_left > 0u; ++i, ++cp) {
            sn_u8 cst = cp->state;
            if (cst == 0u) {
                continue;
            }
            cap_left--;
            if (cst <= 3u) {
                if (cp->qx < -SN_Q(32) || cp->qx > SN_Q(480)) {
                    cp->state = 0u;
                    continue;
                }
                if (cst >= 2u && b->captured == 0u) {
                    sn_s16 cx = (sn_s16)(cp->qx >> 8);
                    sn_s16 cy = (sn_s16)(cp->qy >> 8);
                    if (xtra_hit_player_atk(b, p, cx, cy, 0, -8, 8, 8)) {
                        if (b->dash_active != 0u) {
                            sn_sfx_play(SN_SFX_POP);
                            xtra_scatter_capsule_rings(w, p, cx, cy, 8u);
                            xtra_spawn_capsule_debris(w, p, cx, cy);
                            cp->state = 0u;
                            continue;
                        } else if (p->invuln_timer == 0u && dead == 0u) {
                            b->captured = 1u;
                            cp->state = 4u;
                            cp->timer = 16; /* anim_0670 v3 = 4*4 frames */
                            sn_entities_add_draw(w, cx, cy, OBJ_SPR_XTRA_CAP_OPEN, 0u);
                            cap_rem++;
                            continue;
                        }
                    }
                }
                {
                    sn_s16 cap_dx = (sn_s16)(cp->qx >> 8);
                    if (cap_dx >= view_lo && cap_dx <= view_hi) {
                        sn_entities_add_draw(w, cap_dx, (sn_s16)(cp->qy >> 8),
                                             (cst == 1u) ? OBJ_SPR_XTRA_CAPSULE : OBJ_SPR_XTRA_CAP_OPEN, 0u);
                    }
                }
                cp->qx = cp->qx + (sn_s32)cp->qvx;
                cp->qy = cp->qy + (sn_s32)cp->qvy;
                if (cst == 1u) {
                    cp->timer = (sn_s16)(cp->timer - 1);
                    if (cp->timer <= 0) {
                        cp->qvx = 0;
                        cp->qvy = 0;
                        cp->state = 2u;
                    }
                } else if (cst == 2u) {
                    sn_s32 dy = p->qWorldY - cp->qy;
                    if (dy < -SN_Q(8)) {
                        cp->qvy = -0x0100;
                    } else if (dy > SN_Q(8)) {
                        cp->qvy = 0x0100;
                    } else {
                        cp->qvx = -0x0300;
                        cp->qvy = 0;
                        cp->state = 3u;
                    }
                }
                cap_rem++;
            } else if (cst == 4u) {
                /* Task_804AE14 capture closing animation */
                if (p->invuln_timer != 0u) {
                    sn_s16 cx = (sn_s16)(cp->qx >> 8);
                    sn_s16 cy = (sn_s16)(cp->qy >> 8);
                    b->captured = 0u;
                    xtra_spawn_capsule_debris(w, p, cx, cy);
                    cp->state = 0u;
                    continue;
                }
                cp->qx = p->qWorldX;
                cp->qy = p->qWorldY;
                sn_entities_add_draw(w, (sn_s16)(cp->qx >> 8), (sn_s16)(cp->qy >> 8),
                                     OBJ_SPR_XTRA_CAP_OPEN, 0u);
                cp->timer = (sn_s16)(cp->timer - 1);
                if (cp->timer <= 0) {
                    cp->timer = 240;
                    p->qSpeedGround = 0;
                    p->qSpeedAirX = 0;
                    p->qSpeedAirY = 0;
                    b->dash_active = 0u;
                    p->ia_override = 1u;
                    p->hidden = 1u;
                    cp->state = 5u;
                }
                cap_rem++;
            } else {
                /* Task_804AF00 trapped mash Left/Right (-20f per press) */
                cp->timer = (sn_s16)(cp->timer - 1);
                if (p->invuln_timer != 0u || cp->timer < 0) {
                    sn_s16 cx = (sn_s16)(cp->qx >> 8);
                    sn_s16 cy = (sn_s16)(cp->qy >> 8);
                    b->captured = 0u;
                    p->ia_override = 0u;
                    p->hidden = 0u;
                    xtra_spawn_capsule_debris(w, p, cx, cy);
                    cp->state = 0u;
                    continue;
                }
                if ((pad_pressed & (SN_IN_LEFT | SN_IN_RIGHT)) != 0u) {
                    cp->timer = (sn_s16)(cp->timer - 20);
                }
                xtra_player_ground_snap(b, p, tctx);
                cp->qx = p->qWorldX + (sn_s32)cp->shake_x;
                cp->qy = p->qWorldY;
                cp->shake_x = (sn_s16)(cp->shake_x - (cp->shake_x >> 2));
                if ((pad_pressed & SN_IN_RIGHT) != 0u) {
                    cp->shake_x = 0x0400;
                } else if ((pad_pressed & SN_IN_LEFT) != 0u) {
                    cp->shake_x = -0x0400;
                }
                sn_entities_add_draw(w, (sn_s16)(cp->qx >> 8), (sn_s16)(cp->qy >> 8),
                                     OBJ_SPR_XTRA_CAPSULE, 0u);
                cap_rem++;
            }
        }
        b->caps_active = cap_rem;
    }

    /* Rocks (Task_804AAC4): simulate all 16 slots; draw on-screen damaging rocks first, shards only with spare slots */
    if (b->rocks_active > 0u) {
        SnXtraRock *rk = b->rocks;
        sn_s16 px = (sn_s16)(p->qWorldX >> 8);
        sn_s16 py = (sn_s16)(p->qWorldY >> 8);
        sn_u8 dmg_drawn = 0u;
        sn_u8 shard_cnt = 0u;
        sn_u8 rk_rem = 0u;
        sn_u8 rk_left = b->rocks_active;
        sn_u8 spawned_shards = 0u;
        sn_s16 shard_x[2];
        sn_s16 shard_y[2];
        for (i = 0u; i < SN_XTRA_ROCKS && rk_left > 0u; ++i, ++rk) {
            sn_u8 rkind = rk->kind;
            sn_s16 rx;
            sn_s16 ry;
            sn_u16 spr;
            if (rkind == 0u) {
                continue;
            }
            rk_left--;
            if (rk->qx < -SN_Q(32) || rk->qx > SN_Q(512) ||
                rk->qy < -SN_Q(32) || rk->qy > SN_Q(320)) {
                rk->kind = 0u;
                rk->ready = 0u;
                continue;
            }
            rx = (sn_s16)(rk->qx >> 8);
            ry = (sn_s16)(rk->qy >> 8);
            /* CreateSomeTaskManager_7C_Task leaves hitboxes inactive until first UpdateSpriteAnimation */
            if (rk->ready != 0u && rkind <= 2u &&
                rx >= (sn_s16)(px - 36) && rx <= (sn_s16)(px + 36) &&
                ry >= (sn_s16)(py - 32) && ry <= (sn_s16)(py + 32)) {
                sn_s8 hl = (rkind == 1u) ? -10 : -6;
                sn_s8 hr = (rkind == 1u) ?  10 :  6;
                sn_s8 dl = (rkind == 1u) ? -12 : -6;
                sn_s8 dr = (rkind == 1u) ?  12 :  6;
                if (b->dash_active != 0u) {
                    if (xtra_hit_player_atk(b, p, rx, ry, hl, hl, hr, hr)) {
                        sn_s32 sqx = rk->qx;
                        sn_s32 sqy = rk->qy;
                        sn_u8 shards = (sn_u8)(4u - rkind);
                        sn_u8 k;
                        rk->kind = 0u;
                        rk->ready = 0u;
                        for (k = 0u; k < shards; ++k) {
                            xtra_spawn_rock(b, p, sqx, sqy, 2u);
                        }
                        spawned_shards = 1u;
                        sn_sfx_play(SN_SFX_POP);
                        continue;
                    }
                } else if (p->invuln_timer == 0u && dead == 0u) {
                    (void)xtra_hit_player_hurt(b, p, rx, ry, dl, dl, dr, dr);
                }
            }
            rk->ready = 1u;
            if (rx >= view_lo && rx <= view_hi) {
                if (rkind <= 2u) {
                    if (dmg_drawn < 4u) {
                        spr = (rkind == 1u) ? OBJ_SPR_XTRA_ROCK_LG : OBJ_SPR_XTRA_ROCK_MD;
                        sn_entities_add_draw(w, rx, ry, spr, 0u);
                        dmg_drawn = (sn_u8)(dmg_drawn + 1u);
                    }
                } else if (shard_cnt < 2u) {
                    shard_x[shard_cnt] = rx;
                    shard_y[shard_cnt] = ry;
                    shard_cnt = (sn_u8)(shard_cnt + 1u);
                }
            }
            rk->qx = rk->qx + (sn_s32)rk->qvx;
            rk->qy = rk->qy + (sn_s32)rk->qvy;
            rk->qvy = (sn_s16)(rk->qvy + 7);
            rk_rem++;
        }
        /* Recompute exact active rock count if shards were spawned during this loop */
        if (spawned_shards != 0u) {
            sn_u8 j;
            rk_rem = 0u;
            for (j = 0u; j < SN_XTRA_ROCKS; ++j) {
                if (b->rocks[j].kind != 0u) {
                    rk_rem++;
                }
            }
        }
        b->rocks_active = rk_rem;
        for (i = 0u; i < shard_cnt && (sn_u8)(dmg_drawn + i) < 4u; ++i) {
            sn_entities_add_draw(w, shard_x[i], shard_y[i], OBJ_SPR_XTRA_ROCK_SM, 0u);
        }
    }

    /* Ground Lasers (Task_804B420): frame 0 has inactive hitboxes, steps 0..4 span lt=1..15 */
    if (b->lasers_active > 0u) {
        SnXtraLaser *ls = b->lasers;
        sn_s16 cam_x = p->cam.x;
        sn_s16 x_off = (sn_s16)(xtra_scroll_coord(b, cam_x) - cam_x);
        sn_u8 laser_segs = 0u;
        sn_u8 ls_rem = 0u;
        sn_u8 ls_left = b->lasers_active;
        for (i = 0u; i < SN_XTRA_LASERS && ls_left > 0u; ++i, ++ls) {
            sn_u8 lt;
            sn_s32 res;
            sn_s16 lx;
            sn_s16 ly;
            if (ls->active == 0u) {
                continue;
            }
            ls_left--;
            lt = ls->timer;
            if (lt >= 16u || ls->qx < -SN_Q(32) || ls->qx > SN_Q(512)) {
                ls->active = 0u;
                continue;
            }
            lx = (sn_s16)(ls->qx >> 8);
            ly = (sn_s16)(ls->qy >> 8);
            res = XTRA_PROBE_1TILE_Y(tctx, ly, lx + x_off, 1u);
            ls->qy = ls->qy + (res << 8);
            ly = (sn_s16)(ls->qy >> 8);

            if (lt >= 1u && b->dash_active == 0u && p->invuln_timer == 0u && dead == 0u) {
                sn_u8 lstep = (sn_u8)(lt - 1u);
                sn_u8 frame_idx = (sn_u8)((lstep < 3u) ? 0u : ((lstep < 6u) ? 1u : ((lstep < 9u) ? 2u : ((lstep < 12u) ? 3u : 4u))));
                sn_u32 fi = (sn_u32)frame_idx;
                (void)xtra_hit_player_hurt(b, p, lx, ly,
                                           k_xtra_laser_l[fi], k_xtra_laser_t[fi],
                                           k_xtra_laser_r[fi], k_xtra_laser_b[fi]);
            }
            /* Draw compact on-screen laser columns (<= 2 segments/laser, <= 4 total) with base flush at ly-1 */
            if (lx >= view_lo && lx <= view_hi && laser_segs < 4u) {
                if (lt < 3u) {
                    sn_entities_add_draw(w, lx, (sn_s16)(ly - 12), OBJ_SPR_XTRA_LASER, 0u);
                    laser_segs = (sn_u8)(laser_segs + 1u);
                } else if (lt < 6u) {
                    sn_entities_add_draw(w, lx, (sn_s16)(ly - 12), OBJ_SPR_XTRA_LASER, 0u);
                    laser_segs = (sn_u8)(laser_segs + 1u);
                    if (laser_segs < 4u) {
                        sn_entities_add_draw(w, lx, (sn_s16)(ly - 36), OBJ_SPR_XTRA_LASER, 0u);
                        laser_segs = (sn_u8)(laser_segs + 1u);
                    }
                } else if (lt < 9u) {
                    sn_entities_add_draw(w, lx, (sn_s16)(ly - 12), OBJ_SPR_XTRA_LASER, 0u);
                    laser_segs = (sn_u8)(laser_segs + 1u);
                    if (laser_segs < 4u) {
                        sn_entities_add_draw(w, lx, (sn_s16)(ly - 44), OBJ_SPR_XTRA_LASER, 0u);
                        laser_segs = (sn_u8)(laser_segs + 1u);
                    }
                } else {
                    sn_entities_add_draw(w, lx, (sn_s16)(ly - 42), OBJ_SPR_XTRA_LASER, 0u);
                    laser_segs = (sn_u8)(laser_segs + 1u);
                    if (laser_segs < 4u) {
                        sn_entities_add_draw(w, lx, (sn_s16)(ly - 66), OBJ_SPR_XTRA_LASER, 0u);
                        laser_segs = (sn_u8)(laser_segs + 1u);
                    }
                }
            }
            ls->timer = (sn_u8)(lt + 1u);
            ls_rem++;
        }
        b->lasers_active = ls_rem;
    }
}

/* Step Super Sonic (Task_8049898 / Task_PlayerDied) */
static void xtra_step_player(SnBossXtra *b, SnPlayerState *p, SnEntityWorld *w,
                             SnTerrainCtx *tctx, sn_u8 pad_held, sn_u8 pad_pressed) {
    sn_u8 btn_jump = p->control_swap ? SN_IN_A : SN_IN_B;
    sn_u8 btn_atk = p->control_swap ? SN_IN_B : SN_IN_A;
    sn_u8 lr = (sn_u8)(pad_held & (SN_IN_LEFT | SN_IN_RIGHT));

    /* Enforce Moon Zone camera bounds every frame (Task_8049898:64-67) */
    if (tctx != (SnTerrainCtx *)0 && tctx->map != (const SnCollisionMap *)0) {
        p->cam.min_y = (sn_s16)(tctx->map->px_height - 200);
    } else {
        p->cam.min_y = 88;
    }
    p->cam.max_x = 480;
    p->cam.shift_x = 64;
    p->cam.shift_y = 0;

    p->last_pad_held = pad_held;
    p->last_pad_pressed = pad_pressed;

    if (p->game_over != 0u) {
        p->anim_frame = SN_FRAME_DEATH;
        return;
    }

    /* Task_PlayerDied active */
    if (b->dead_phase == 1u) {
        sn_s32 qy = p->qWorldY;
        sn_s32 lim = SN_Q(p->cam.y) + SN_Q(SN_VIRT_H + 80) - 1L;
        if (qy >= lim) {
            b->dead_phase = 2u;
            p->dead_timer = 61u; /* SA1 Task_PlayerHandleDeath: 60 decrements + 1 fire frame */
            return;
        }
        p->qWorldX = xtra_add_s32_s16(p->qWorldX, p->qSpeedAirX);
        p->qWorldY = xtra_add_s32_s16(qy, p->qSpeedAirY);
        p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + 0x002A);
        p->anim_frame = SN_FRAME_DEATH;
        return;
    } else if (b->dead_phase == 2u) {
        if (p->dead_timer > 0u) {
            sn_u8 dt = (sn_u8)(p->dead_timer - 1u);
            p->dead_timer = dt;
        }
        p->anim_frame = SN_FRAME_DEATH;
        if (p->dead_timer == 0u) {
            if (p->lives > 1u) {
                p->lives = (sn_u8)(p->lives - 1u);
                if (p->time_over != 0u) {
                    p->time_over = 0u;
                    p->timer_sub = 0u;
                    p->timer_secs = 0u;
                }
                sn_player_respawn(p, tctx);
                b->dead_phase = 0u;
                p->invuln_timer = 0u;
                p->cam.flags &= (sn_u8)(~3u);
            } else {
                p->lives = 0u;
                p->game_over = 1u;
            }
        }
        return;
    }

    /* Check transition into Task_PlayerDied (Task_8049898:71-92) */
    if (p->dead_timer != 0u) {
        b->dead_phase = 1u;
        p->qSpeedAirX = 0;
        p->invuln_timer = 2u;
        p->cam.flags |= 3u;
        p->stage_flags |= SN_STG_ACT_START;
        p->anim_frame = SN_FRAME_DEATH;
    } else if (p->ia_override == 0u) {
        /* sub_8049D7C */
        if (b->knock_spin != 0u) {
            p->rotation = (sn_u8)(p->rotation - 12u);
            xtra_integrate_player_2x(p);
            xtra_player_ground_snap(b, p, tctx);
            p->anim_frame = SN_FRAME_SUPER_HURT;
        } else {
            if (p->in_air != 0u) {
                /* Player_SuperSonic_8049C0C */
                if (b->dash_active == 0u) {
                    if (!xtra_try_boost_dash(b, p, pad_pressed, btn_atk)) {
                        sn_s8 rot;
                        if ((pad_held & btn_jump) == 0u && p->jumping != 0u) {
                            if (p->qSpeedAirY < -0x0180) {
                                p->qSpeedAirY = -0x0180;
                            }
                        }
                        if (lr == SN_IN_LEFT) {
                            p->qSpeedAirX = (sn_s16)(p->qSpeedAirX - 0x0048);
                            if (p->qSpeedAirX < -0x0200) {
                                p->qSpeedAirX = -0x0200;
                            }
                        } else if (lr == SN_IN_RIGHT) {
                            p->qSpeedAirX = (sn_s16)(p->qSpeedAirX + 0x0048);
                            if (p->qSpeedAirX > 0x0200) {
                                p->qSpeedAirX = 0x0200;
                            }
                        }
                        xtra_clamp_player_x(p);
                        xtra_integrate_player_2x(p);
                        p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + 0x0020);
                        rot = (sn_s8)p->rotation;
                        if (rot < 0) {
                            rot = (sn_s8)(rot + 2);
                            if (rot > 0) rot = 0;
                        } else if (rot > 0) {
                            rot = (sn_s8)(rot - 2);
                            if (rot < 0) rot = 0;
                        }
                        p->rotation = (sn_u8)rot;
                        if (p->qSpeedAirY >= 0) {
                            xtra_player_air_land(b, p, tctx);
                        }
                    }
                } else {
                    /* Active air dash */
                    p->qSpeedGround = (sn_s16)(p->qSpeedGround - 0x0040);
                    if (p->qSpeedGround <= 0) {
                        b->dash_active = 0u;
                        p->qSpeedAirX = 0;
                        p->qSpeedAirY = 0;
                    } else {
                        p->qSpeedAirX = p->qSpeedGround;
                    }
                    xtra_clamp_player_x(p);
                    xtra_integrate_player_2x(p);
                    xtra_player_ground_snap(b, p, tctx);
                }
            } else {
                /* Player_SuperSonic_8049AB8 */
                if (b->dash_active == 0u) {
                    if (!xtra_try_boost_dash(b, p, pad_pressed, btn_atk)) {
                        if ((pad_pressed & btn_jump) != 0u) {
                            p->in_air = 1u;
                            p->jumping = 1u;
                            p->qSpeedAirY = (sn_s16)(p->qSpeedAirY - 0x0440);
                            sn_sfx_play(SN_SFX_JUMP);
                        } else {
                            /* Player_SuperSonic_8049A34 */
                            if (lr == 0u) {
                                if (p->qSpeedGround > 0) {
                                    p->qSpeedGround = (sn_s16)(p->qSpeedGround - 0x0060);
                                    if (p->qSpeedGround < 0) p->qSpeedGround = 0;
                                } else if (p->qSpeedGround < 0) {
                                    p->qSpeedGround = (sn_s16)(p->qSpeedGround + 0x0060);
                                    if (p->qSpeedGround > 0) p->qSpeedGround = 0;
                                }
                            } else if (lr == SN_IN_LEFT) {
                                p->qSpeedGround = (sn_s16)(p->qSpeedGround - 0x0024);
                                if (p->qSpeedGround < -0x0200) p->qSpeedGround = -0x0200;
                            } else if (lr == SN_IN_RIGHT) {
                                p->qSpeedGround = (sn_s16)(p->qSpeedGround + 0x0024);
                                if (p->qSpeedGround > 0x0200) p->qSpeedGround = 0x0200;
                            }
                            p->qSpeedAirX = p->qSpeedGround;
                            xtra_clamp_player_x(p);
                            xtra_integrate_player_2x(p);
                            xtra_player_ground_snap(b, p, tctx);
                        }
                    }
                } else {
                    /* Active ground dash (sub_804A2FC) */
                    p->qSpeedGround = (sn_s16)(p->qSpeedGround - 0x0040);
                    if (p->qSpeedGround <= 0) {
                        b->dash_active = 0u;
                        p->qSpeedAirX = 0;
                        p->qSpeedAirY = 0;
                    } else {
                        p->qSpeedAirX = p->qSpeedGround;
                    }
                    xtra_clamp_player_x(p);
                    xtra_integrate_player_2x(p);
                    xtra_player_ground_snap(b, p, tctx);
                }
            }

            /* Super Sonic sparkle RNG (sub_8049D7C:436-446) */
            if ((b->stage_time & 3uL) == 0uL) {
                if ((sn_player_pseudo_random(p) & 0x10000uL) != 0uL) {
                    sn_s32 sx = p->qWorldX + (sn_s32)((sn_player_pseudo_random(p) & 0xF0000uL) >> 8);
                    sn_s32 sy = p->qWorldY + (sn_s32)((sn_player_pseudo_random(p) & 0xF0000uL) >> 8) - SN_Q(8);
                    (void)sn_player_pseudo_random(p);
                    sn_entities_spawn_particle(w, (sn_s16)(sx >> 8), (sn_s16)(sy >> 8),
                                               OBJ_SPR_SUPER_SPARKLE, 8u);
                }
            }
        }
    }

    /* Super Sonic golden flight / boost dash animation & aura sprite */
    {
        sn_u8 tick = (sn_u8)(b->anim_tick + 1u);
        b->anim_tick = tick;
        p->facing_left = 0u;
        if (p->dead_timer != 0u) {
            p->anim_frame = SN_FRAME_DEATH;
        } else if (b->knock_spin != 0u) {
            p->anim_frame = SN_FRAME_SUPER_HURT;
        } else if (b->dash_active != 0u) {
            p->anim_frame = (sn_u8)(SN_FRAME_SUPER_FAST0 + ((tick >> 1) & 3u));
            /* Emit dash aura after priority boss/hazards so decorative aura never evicts gameplay objects */
            sn_entities_add_draw(w, (sn_s16)(p->qWorldX >> 8), (sn_s16)(p->qWorldY >> 8),
                                 ((tick & 2u) != 0u) ? OBJ_SPR_SUPER_DASH_1 : OBJ_SPR_SUPER_DASH_0, 0u);
        } else {
            p->anim_frame = (sn_u8)(SN_FRAME_SUPER_FLY0 + ((tick >> 1) & 3u));
        }
    }

    /* Post-step timers (Task_8049898:109-113) */
    if (b->knock_spin != 0u) {
        sn_u8 ks = (sn_u8)(b->knock_spin - 1u);
        b->knock_spin = ks;
    } else if (p->invuln_timer > 0u) {
        sn_u8 iv = (sn_u8)(p->invuln_timer - 1u);
        p->invuln_timer = iv;
    }

    /* 1-ring-per-60f drain (Player_SuperSonic_80499CC) */
    if ((p->stage_flags & SN_STG_ACT_START) == 0u && (b->flags58 & SER_FLAG_DEAD) == 0uL) {
        sn_u8 rt = (sn_u8)(b->ring_timer + 1u);
        if (rt >= 60u) {
            rt = (sn_u8)(rt - 60u);
            if (p->ring_count > 0u) {
                p->ring_count = (sn_u16)(p->ring_count - 1u);
            }
            if (p->ring_count <= 10u) {
                sn_sfx_play(SN_SFX_MENU_MOVE);
            }
            if (p->ring_count == 0u) {
                p->dead_timer = 1u;
            }
        }
        b->ring_timer = rt;
    }
}

void sn_boss_xtra_init(SnBossXtra *b, SnPlayerState *p, const SnActDesc *act) {
    sn_u8 i;

    b->state = 0u;
    b->next_state = 0u;
    b->hp = 8u;
    b->invuln = 0u;
    b->cleared = 0u;
    b->dead_phase = 0u;
    b->warn_timer = 0u;
    b->scroll_wrapped = 0u;
    b->ring_timer = 1u; /* matches GBA timerSpeedup=1 right after stage title card */
    b->dash_cd = 0u;
    b->dash_active = 0u;
    b->knock_spin = 0u;
    b->captured = 0u;
    b->dash_aura_t = 0u;
    b->results_active = 0u;
    b->anim_tick = 0u;
    b->caps_active = 0u;
    b->rocks_active = 0u;
    b->lasers_active = 0u;

    b->scroll_x = 0;
    b->qx = -SN_Q(256);
    b->qy = -SN_Q(128);
    b->qvx = 0x0400;
    b->qvy = 0;
    b->qax = 0;
    b->qay = 0;
    b->base_y = (act != (const SnActDesc *)0 && act->boss_floor_y > 0) ? act->boss_floor_y : 248;
    s_xtra_foot_fl = (sn_s16)(b->base_y + 6);
    b->state_timer = 0;
    b->laser_reps = 0;
    b->cap_timer = 240;
    b->head_u4 = 0u;
    b->farm_u4 = 0u;
    b->barm_u4 = 0u;
    b->results_timer = 0u;
    b->stage_time = 0uL;
    b->flags58 = SER_FLAG_WAIT | SER_FLAG_AIR;
    b->part_done_mask = 0uL;
    b->results_bonus = 0uL;

    for (i = 0u; i < SN_XTRA_PARTS; ++i) {
        sn_u32 ui = (sn_u32)i;
        b->part_u76[ui] = k_xtra_init_u76[ui];
        b->part_u70[ui] = 0u;
    }
    xtra_recompute_probe_cache(b);

    for (i = 0u; i < SN_XTRA_CAPSULES; ++i) {
        sn_u32 ui = (sn_u32)i;
        b->caps[ui].state = 0u;
        b->caps[ui].timer = 0;
        b->caps[ui].qx = 0L;
        b->caps[ui].qy = 0L;
        b->caps[ui].qvx = 0;
        b->caps[ui].qvy = 0;
        b->caps[ui].shake_x = 0;
    }
    for (i = 0u; i < SN_XTRA_ROCKS; ++i) {
        sn_u32 ui = (sn_u32)i;
        b->rocks[ui].kind = 0u;
        b->rocks[ui].ready = 0u;
        b->rocks[ui].qx = 0L;
        b->rocks[ui].qy = 0L;
        b->rocks[ui].qvx = 0;
        b->rocks[ui].qvy = 0;
    }
    for (i = 0u; i < SN_XTRA_LASERS; ++i) {
        sn_u32 ui = (sn_u32)i;
        b->lasers[ui].active = 0u;
        b->lasers[ui].timer = 0u;
        b->lasers[ui].qx = 0L;
        b->lasers[ui].qy = 0L;
    }

    /* Super Sonic Moon Zone init (player_super_sonic.c sub_804A1B8 + post-title-card state) */
    p->is_super = 1u;
    p->ring_count = 50u;
    p->facing_left = 0u;
    p->off_x = 6;
    p->off_y = 14;
    p->anim_frame = SN_FRAME_SUPER_FLY0;

    if (p->qWorldX == SN_Q(56)) {
        p->qWorldY = 55168L; /* 215.5 px: SA1 post-title-card lunar elevation */
    }
    p->cam.flags &= (sn_u8)(~3u);
    p->cam.min_y = 88;
    p->cam.max_x = 480;
    p->cam.shift_x = 64;
    p->cam.shift_y = 0;
    p->cam.x = 0;
    p->cam.y = 128;
    p->cam.dead_y = 0;
    p->cam.offset_y_cur = 10;
    p->cam_x = 0;
    p->cam_y = 128;
}

void sn_boss_xtra_frame(SnBossXtra *b, SnPlayerState *p, SnEntityWorld *w,
                        SnTerrainCtx *tctx, const SnActDesc *act,
                        sn_u8 pad_held, sn_u8 pad_pressed) {
    (void)act;

    /* Extra Stage Results pacing after defeat white fade completes (extra_stage_results.c) */
    if (b->results_active != 0u) {
        /* Mirrors Task_8067C24.inc (tasks2C fix): 400f fade/palette lerp + 400f CONGRATULATIONS */
        if (b->results_timer < 800u) {
            b->results_timer = (sn_u16)(b->results_timer + 1u);
        }
        return;
    }

    /* 1. Task_UpdateCamera (priority 0x0F00) */
    sn_camera_update(&p->cam, (sn_s16)(p->qWorldX >> 8), (sn_s16)(p->qWorldY >> 8),
                     p->off_y, p->in_air, 0u);
    p->cam_x = p->cam.x;
    p->cam_y = p->cam.y;

    /* 2. Task_SuperEggRobotInit (priority 0x2000) */
    xtra_step_boss_main(b, p, w, tctx);
    if (b->results_active != 0u) {
        return;
    }

    /* 3. Boss 18 parts (priority 0x2001) + priority boss sprites */
    xtra_step_boss_parts(b, p, w);

    /* 4. Capsules, rocks, ground lasers, scattered rings (priority 0x2001..0x2002) */
    xtra_step_hazards(b, p, w, tctx, pad_pressed);

    /* 5. WARNING banner unlock timer (Task_804A71C, priority 0x2101) */
    if (b->warn_timer < 192u) {
        sn_u8 wt = b->warn_timer;
        if (wt == 128u) {
            b->flags58 &= ~SER_FLAG_WAIT;
        }
        b->warn_timer = (sn_u8)(wt + 1u);
    }

    /* 6. Super Sonic physics, animation, and ring drain (Task_8049898, priority 0x3000) */
    xtra_step_player(b, p, w, tctx, pad_held, pad_pressed);

    /* 7. Task_GameStage (priority 0xFF00): advance gStageTime, incremental scroll_x, and course timer */
    b->stage_time = b->stage_time + 1uL;
    {
        sn_s16 sc = (sn_s16)(b->scroll_x + 8);
        if (sc >= MOON_SCROLL_MAX) {
            sc = (sn_s16)(sc - MOON_SCROLL_MAX);
            b->scroll_wrapped = 1u;
        }
        b->scroll_x = sc;
    }
    if ((p->stage_flags & SN_STG_ACT_START) == 0u) {
        sn_u8 ts = (sn_u8)(p->timer_sub + 1u);
        if (ts >= 60u) {
            ts = 0u;
            p->timer_secs = (sn_u16)(p->timer_secs + 1u);
        }
        p->timer_sub = ts;
    }
}

sn_u8 sn_boss_xtra_is_cleared(const SnBossXtra *b) {
    return b->cleared;
}

sn_s16 sn_boss_xtra_scroll_x(const SnBossXtra *b) {
    return b->scroll_x;
}

sn_u32 sn_boss_xtra_results_bonus(const SnBossXtra *b) {
    return b->results_bonus;
}

sn_u16 sn_boss_xtra_results_timer(const SnBossXtra *b) {
    return b->results_timer;
}
