#include "sn_entities.h"
#include "sn_entity_tables.h"
#include "sn_math.h"
#include "../audio/sn_sfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * Portable fixed-RAM multi-act entity engine (Zone 1 Act 1 & Act 2):
 *   - Data-driven via SnActDesc (interactables, item boxes, Zone 1 badniks)
 *   - Supports Act 2 gimmicks (left/down springs, hiding spikes, water bridges,
 *     mini-loop boosters, left wall poles)
 *   - Physical bouncing scattered rings on damage + pop explosion VFX + PSG SFX
 */

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
typedef struct SnIaScanCtx {
    const sn_u16 *ia_x;
    const sn_u16 *ia_y;
    const sn_u8  *ia_type;
    const sn_u8  *ia_flags;
    sn_u16        ia_count;
    sn_s16        max_x_wide;
    sn_s16        min_x;
    sn_s16        max_x;
    sn_s16        min_y_n;
    sn_s16        max_y_n;
    sn_s16        min_y_w;
    sn_s16        max_y_w;
    sn_u8         has_boss;
    sn_u8         ride_kind;
} SnIaScanCtx;
static SnIaScanCtx s_ia_scan_ctx;
static const SnActDesc *s_ia_ctx_act;
extern sn_u16 ngpc_bsearch_u16(const sn_u16 *arr, sn_u16 count, sn_s16 key);
extern sn_s16 ngpc_muldiv_s16(sn_s16 a, sn_s16 b, sn_s16 den);
extern sn_u16 ngpc_next_active_ia(const SnIaScanCtx *ctx, sn_u16 idx);
#define bsearch_x(xs, count, target_x) ngpc_bsearch_u16((xs), (count), (target_x))
#define sn_muldiv_s16(a, b, den)       ngpc_muldiv_s16((a), (b), (den))
#else
static sn_u16 bsearch_x(const sn_u16 *xs, sn_u16 count, sn_s16 target_x) {
    sn_u16 lo = 0u;
    sn_u16 hi = count;
    sn_u16 mid;
    while (lo < hi) {
        mid = (sn_u16)((lo + hi) >> 1);
        if ((sn_s16)xs[mid] < target_x) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

static sn_s16 sn_muldiv_s16(sn_s16 a, sn_s16 b, sn_s16 den) {
    if (den == 0) {
        return 0;
    }
    return (sn_s16)(((sn_s32)a * (sn_s32)b) / (sn_s32)den);
}
#endif

static sn_s16 s_draw_min_x;
static sn_s16 s_draw_min_y;
static sn_u8  s_draw_cull_active;

/* Bit-exact IA/item/enemy window caches keyed by (act, cam_x, [cy_lo..cy_hi]) or empty
 * X-gap [cx_lo..cx_hi] to skip binary searches and scans in O(1) across boss & moving screens. */
#define SN_IA_WIN_CACHE_MAX 16u
static const SnActDesc *s_ia_win_act;
static sn_s16 s_ia_win_cx;
static sn_s16 s_ia_win_cy_lo;
static sn_s16 s_ia_win_cy_hi;
static sn_u8  s_ia_win_valid;
static sn_u8  s_ia_win_cnt;
static sn_u8  s_ia_win_z7_thin;
static sn_u16 s_ia_win_ids[SN_IA_WIN_CACHE_MAX];
static const SnActDesc *s_item_empty_act;
static sn_s16 s_item_empty_cx_lo;
static sn_s16 s_item_empty_cx_hi;
static sn_s16 s_item_empty_cy;
static sn_u8  s_item_empty_valid; /* 1=exact (cx,cy), 2=X-gap [cx_lo..cx_hi] any cy */
static const SnActDesc *s_en_empty_act;
static sn_s16 s_en_empty_cx_lo;
static sn_s16 s_en_empty_cx_hi;
static sn_s16 s_en_empty_cy;
static sn_u8  s_en_empty_valid; /* 1=exact (cx,cy), 2=X-gap [cx_lo..cx_hi] any cy */

static void clear_empty_window_caches(void) {
    s_ia_win_valid = 0u;
    s_ia_win_cnt = 0u;
    s_ia_win_z7_thin = 0u;
    s_item_empty_valid = 0u;
    s_en_empty_valid = 0u;
}

void sn_entities_begin_frame(SnEntityWorld *w) {
    sn_s16 vx = 0;
    sn_s16 vy = 0;
    w->draw_count = 0u;
    w->prio_draw_count = 0u;
    s_draw_cull_active = sn_camera_has_active_view();
    if (s_draw_cull_active) {
        sn_camera_get_active_view(&vx, &vy);
        s_draw_min_x = (sn_s16)(vx - 28);
        s_draw_min_y = (sn_s16)(vy - 28);
    }
}

void sn_entities_mark_prio_end(SnEntityWorld *w) {
    w->prio_draw_count = w->draw_count;
}

/* TD-27: promote boss/enemy draw objects in O(N) via 3-reversal rotate, preserving existing prio prefix.
 * On NGPC, use 32-bit register-swap ASM (avoids NgpCraft struct-copy XSP clobber and saves ~3-4 scanlines). */
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
extern void ngpc_reverse_draw_objs(SnDrawObj *arr, sn_u16 lo, sn_u16 hi);
#define reverse_draw_objs(arr, lo, hi) ngpc_reverse_draw_objs((arr), (sn_u16)(lo), (sn_u16)(hi))
#else
static void reverse_draw_objs(SnDrawObj *arr, sn_u8 lo, sn_u8 hi) {
    while (lo < hi) {
        SnDrawObj *a = &arr[lo];
        SnDrawObj *b = &arr[hi];
        sn_s16 tx = a->x;
        sn_s16 ty = a->y;
        sn_u16 ts = a->spr_id;
        sn_u8  tf = a->hflip;
        a->x = b->x;
        a->y = b->y;
        a->spr_id = b->spr_id;
        a->hflip = b->hflip;
        b->x = tx;
        b->y = ty;
        b->spr_id = ts;
        b->hflip = tf;
        lo++;
        hi--;
    }
}
#endif

void sn_entities_promote_draws(SnEntityWorld *w, sn_u8 from_idx) {
    sn_u8 total = w->draw_count;
    sn_u8 dst = w->prio_draw_count;
    sn_u8 count;
    if (from_idx >= total || dst >= total) {
        return;
    }
    count = (sn_u8)(total - from_idx);
    if (from_idx > dst) {
        reverse_draw_objs(w->draw_objs, dst, (sn_u8)(from_idx - 1u));
        reverse_draw_objs(w->draw_objs, from_idx, (sn_u8)(total - 1u));
        reverse_draw_objs(w->draw_objs, dst, (sn_u8)(total - 1u));
    }
    w->prio_draw_count = (sn_u8)(dst + count);
}

void sn_entities_add_draw(SnEntityWorld *w, sn_s16 x, sn_s16 y, sn_u16 spr_id, sn_u8 hflip) {
    SnDrawObj *d;
    if (s_draw_cull_active &&
        ((sn_u16)(x - s_draw_min_x) > 216u || (sn_u16)(y - s_draw_min_y) > 176u)) {
        return;
    }
    if (w->draw_count >= SN_MAX_DRAW_OBJS) {
        return;
    }
    d = &w->draw_objs[w->draw_count++];
    d->x = x;
    d->y = y;
    d->spr_id = spr_id;
    d->hflip = hflip;
}

static void sn_entities_add_draw_prio(SnEntityWorld *w, sn_s16 x, sn_s16 y, sn_u16 spr_id, sn_u8 hflip) {
    sn_u8 pos;
    sn_u8 i;
    SnDrawObj *d;
    if (s_draw_cull_active &&
        ((sn_u16)(x - s_draw_min_x) > 216u || (sn_u16)(y - s_draw_min_y) > 176u)) {
        return;
    }
    pos = w->prio_draw_count;
    if (pos >= SN_MAX_DRAW_OBJS) {
        return;
    }
    if (w->draw_count < SN_MAX_DRAW_OBJS) {
        i = w->draw_count;
        w->draw_count = (sn_u8)(w->draw_count + 1u);
    } else {
        i = (sn_u8)(SN_MAX_DRAW_OBJS - 1u);
    }
    while (i > pos) {
        w->draw_objs[i] = w->draw_objs[i - 1u];
        i--;
    }
    d = &w->draw_objs[pos];
    d->x = x;
    d->y = y;
    d->spr_id = spr_id;
    d->hflip = hflip;
    w->prio_draw_count = (sn_u8)(pos + 1u);
}

void sn_entities_spawn_particle(SnEntityWorld *w, sn_s16 x, sn_s16 y, sn_u16 spr_id, sn_u8 life) {
    sn_u8 i;
    for (i = 0u; i < SN_MAX_PARTICLES; ++i) {
        if (!w->particles[i].active) {
            w->particles[i].active = 1u;
            w->particles[i].spr_id = spr_id;
            w->particles[i].timer = life;
            w->particles[i].x = x;
            w->particles[i].y = y;
            w->part_active = (sn_u8)(w->part_active + 1u);
            return;
        }
    }
}

/* SA1 bosses_misc.c sub_8017540: spawns explosion sprite and consumes 1 PSEUDO_RANDOM_32() for flip flags */
void sn_entities_spawn_boss_explosion(SnEntityWorld *w, SnPlayerState *p, sn_s16 x, sn_s16 y) {
    (void)sn_player_pseudo_random(p);
    sn_entities_spawn_particle(w, x, y, OBJ_SPR_EXPLOSION, 14u);
}

static void spawn_proj(SnEntityWorld *w, sn_s16 x, sn_s16 y, sn_s16 vx, sn_s16 vy, sn_u16 spr_id, sn_u8 grav) {
    sn_u8 i;
    for (i = 0u; i < SN_MAX_PROJS; ++i) {
        if (!w->projs[i].active) {
            w->projs[i].active = 1u;
            w->projs[i].spr_id = spr_id;
            w->projs[i].gravity = grav;
            w->projs[i].timer = 110u;
            w->projs[i].x = x;
            w->projs[i].y = y;
            w->projs[i].vx = (sn_s8)vx;
            w->projs[i].vy = (sn_s8)vy;
            w->proj_active = (sn_u8)(w->proj_active + 1u);
            return;
        }
    }
}

void sn_entities_init(SnEntityWorld *w, const SnActDesc *act) {
    sn_u8 i;
    clear_empty_window_caches();
    w->act = act;
    for (i = 0u; i < SN_MAX_ACTIVE_ENEMIES; ++i) w->enemies[i].active = 0u;
    for (i = 0u; i < SN_MAX_PROJS; ++i)          w->projs[i].active = 0u;
    for (i = 0u; i < SN_MAX_SCATTER_RINGS; ++i)  w->scatter[i].active = 0u;
    for (i = 0u; i < SN_MAX_PARTICLES; ++i)      w->particles[i].active = 0u;
    for (i = 0u; i < SN_MAX_PLATS; ++i)          w->plats[i].active = 0u;
    w->scatter_active = 0u;
    w->enemy_active = 0u;
    w->proj_active = 0u;
    w->part_active = 0u;
    w->plat_active = 0u;
    for (i = 0u; i < SN_ITEM_BITS_BYTES; ++i)    w->item_broken[i] = 0u;
    for (i = 0u; i < SN_ENEMY_BITS_BYTES; ++i)   w->enemy_dead[i] = 0u;
    for (i = 0u; i < SN_BITS_IA_BYTES; ++i)      w->checkpoint_hit[i] = 0u;
    w->draw_count = 0u;
    w->prio_draw_count = 0u;
    w->anim_ia_idx = 0xFFFFu;
    w->anim_ia_timer = 0u;
    w->anim_ia_flip = 0u;
    w->goal_spin_timer = 0u;
    w->stage_time = 0UL;
    w->sega_tick = 0u;
    w->ferris_idx = 0xFFFFu;
    w->ferris_prev_a4 = 0;
    w->steam_tick = 0u;
    w->steam_ride_idx = 0xFFFFu;
    w->ride_kind = 0u;
    w->ride_ia_idx = 0xFFFFu;
    w->ride_substate = 0u;
    w->ride_node_order = 0u;
    w->ride_timer = 0u;
    w->ride_cooldown = 0u;
    w->ride_ox = 0;
    w->ride_oy = 0;
    w->ride_tx = 0;
    w->ride_ty = 0;
    w->ride_qvel = 0;
    w->ride_qacc = 0;
    w->stone_ia_idx = 0xFFFFu;
    w->stone_state = 0u;
    w->stone_bounces = 0u;
    w->stone_dir = 0u;
    w->stone_riding = 0u;
    w->stone_qx = 0;
    w->stone_qy = 0;
    w->stone_qvx = 0;
    w->stone_qvy = 0;
    w->wheel_ia_idx = 0xFFFFu;
    w->wheel_riding = 0u;
    w->wheel_dir = 0u;
    w->wheel_qmax = 0;
    w->wheel_qpos = 0;
    w->wheel_qspd = 0;
    w->boulder_ia_idx = 0xFFFFu;
    w->boulder_air = 0u;
    w->boulder_bounces = 0u;
    w->boulder_tick = 0u;
    w->boulder_qx = 0;
    w->boulder_qy = 0;
    w->boulder_qvx = 0;
    w->boulder_qvy = 0;
    w->hspring_ia_idx = 0xFFFFu;
    w->hspring_frame = 0u;
    w->hspring_timer = 0u;
    w->erz_state = 0u;
    w->erz_stage = 0u;
    w->erz_timer = 0u;
    w->erz_sep_y = 0;
    w->erz_q6 = 0;
    w->erz_q8 = 0;
    w->prev_px_q = 0;
    w->prev_py_q = 0;
    w->prev_pos_valid = 0u;
    w->fall_block_stood = 0xFFFFu;
    w->z7_fall_omitted_lo = 0u;
    w->z7_fall_omitted_hi = 0u;
    w->pb_egg_state = 0u;
    w->pb_egg_timer = 0u;
    w->pb_egg_wx = 0;
    w->pb_egg_wy = 0;
    w->pb_egg_ox = 0;
    w->pb_egg_oy = 0;
    w->pb_cap_state = 0u;
    w->pb_cap_walk = 0u;
    w->pb_cap_timer = 0u;
    w->pb_cap_wx = 0;
    w->pb_cap_wy = 0;
    w->pb_cap_oy = 0;
    w->pb_cap_qvy = 0;
    w->halfpipe_active = 0u;
    w->halfpipe_ref_x = 0;
    w->halfpipe_wx = 0;
    w->halfpipe_wy = 0;
    w->halfpipe_qoff_y = 0L;
}

/* Retail SA1 death respawn: restore enemies, itemboxes, platforms, and bonus pickups while keeping checkpoints lit */
void sn_entities_on_respawn(SnEntityWorld *w) {
    sn_u16 idx;
    sn_u8  i;
    clear_empty_window_caches();
    for (i = 0u; i < SN_MAX_ACTIVE_ENEMIES; ++i) w->enemies[i].active = 0u;
    for (i = 0u; i < SN_MAX_PROJS; ++i)          w->projs[i].active = 0u;
    for (i = 0u; i < SN_MAX_SCATTER_RINGS; ++i)  w->scatter[i].active = 0u;
    for (i = 0u; i < SN_MAX_PARTICLES; ++i)      w->particles[i].active = 0u;
    for (i = 0u; i < SN_MAX_PLATS; ++i)          w->plats[i].active = 0u;
    w->scatter_active = 0u;
    w->enemy_active = 0u;
    w->proj_active = 0u;
    w->part_active = 0u;
    w->plat_active = 0u;
    for (i = 0u; i < SN_ITEM_BITS_BYTES; ++i)    w->item_broken[i] = 0u;
    for (i = 0u; i < SN_ENEMY_BITS_BYTES; ++i)   w->enemy_dead[i] = 0u;
    if (w->act) {
        for (idx = 0u; idx < w->act->ia_count && (idx >> 3) < SN_BITS_IA_BYTES; ++idx) {
            if (w->act->ia_type[idx] != SN_IA_CHECKPOINT) {
                w->checkpoint_hit[idx >> 3] &= (sn_u8)(~(1u << (idx & 7u)));
            }
        }
    }
    w->erz_state = 0u;
    w->erz_timer = 0u;
    w->prev_pos_valid = 0u;
    w->goal_spin_timer = 0u;
    w->pb_egg_state = 0u;
    w->pb_egg_timer = 0u;
    w->pb_cap_state = 0u;
    w->pb_cap_walk = 0u;
    w->pb_cap_timer = 0u;
    w->anim_ia_idx = 0xFFFFu;
    w->anim_ia_timer = 0u;
    w->anim_ia_flip = 0u;
    w->ferris_idx = 0xFFFFu;
    w->ferris_prev_a4 = 0;
    w->steam_ride_idx = 0xFFFFu;
    w->ride_kind = 0u;
    w->ride_ia_idx = 0xFFFFu;
    w->ride_substate = 0u;
    w->ride_node_order = 0u;
    w->ride_timer = 0u;
    w->ride_cooldown = 0u;
    w->stone_ia_idx = 0xFFFFu;
    w->stone_state = 0u;
    w->stone_bounces = 0u;
    w->stone_dir = 0u;
    w->stone_riding = 0u;
    w->stone_qx = 0;
    w->stone_qy = 0;
    w->stone_qvx = 0;
    w->stone_qvy = 0;
    w->wheel_ia_idx = 0xFFFFu;
    w->wheel_riding = 0u;
    w->wheel_dir = 0u;
    w->wheel_qmax = 0;
    w->wheel_qpos = 0;
    w->wheel_qspd = 0;
    w->boulder_ia_idx = 0xFFFFu;
    w->boulder_air = 0u;
    w->boulder_bounces = 0u;
    w->boulder_tick = 0u;
    w->boulder_qx = 0;
    w->boulder_qy = 0;
    w->boulder_qvx = 0;
    w->boulder_qvy = 0;
    w->hspring_ia_idx = 0xFFFFu;
    w->hspring_frame = 0u;
    w->hspring_timer = 0u;
    w->erz_state = 0u;
    w->erz_stage = 0u;
    w->erz_timer = 0u;
    w->erz_sep_y = 0;
    w->erz_q6 = 0;
    w->erz_q8 = 0;
    w->prev_px_q = 0;
    w->prev_py_q = 0;
    w->prev_pos_valid = 0u;
    w->fall_block_stood = 0xFFFFu;
    w->z7_fall_omitted_lo = 0u;
    w->z7_fall_omitted_hi = 0u;
    w->pb_egg_state = 0u;
    w->pb_egg_timer = 0u;
    w->pb_egg_wx = 0;
    w->pb_egg_wy = 0;
    w->pb_egg_ox = 0;
    w->pb_egg_oy = 0;
    w->pb_cap_state = 0u;
    w->pb_cap_walk = 0u;
    w->pb_cap_timer = 0u;
    w->pb_cap_wx = 0;
    w->pb_cap_wy = 0;
    w->pb_cap_oy = 0;
    w->pb_cap_qvy = 0;
    w->halfpipe_active = 0u;
    w->halfpipe_ref_x = 0;
    w->halfpipe_wx = 0;
    w->halfpipe_wy = 0;
    w->halfpipe_qoff_y = 0L;
}

void sn_entities_spawn_scatter(SnEntityWorld *w, sn_s16 wx, sn_s16 wy, sn_u8 count) {
    sn_u8 i;
    sn_u8 ip = 0u;
    sn_u8 total = 0u;
    if (count > SN_MAX_SCATTER_RINGS) {
        count = SN_MAX_SCATTER_RINGS;
    }
    /* SA1 rings_scatter.c:171-251: allocate into free slots (unkC == 0), preserving active rings */
    for (i = 0u; i < SN_MAX_SCATTER_RINGS && ip < count; ++i) {
        if (!w->scatter[i].active) {
            w->scatter[i].active = 1u;
            w->scatter[i].timer = (sn_u16)SN_SCATTER_LIFETIME_SA1;
            w->scatter[i].qx = SN_Q(wx);
            w->scatter[i].qy = SN_Q(wy);
            w->scatter[i].vx = k_sn_scatter_vx[ip];
            w->scatter[i].vy = k_sn_scatter_vy[ip];
            ip++;
        }
    }
    for (i = 0u; i < SN_MAX_SCATTER_RINGS; ++i) {
        if (w->scatter[i].active) {
            total++;
        }
    }
    w->scatter_active = total;
}

void sn_entities_hurt_player(SnEntityWorld *w, SnPlayerState *p, sn_s16 hazard_x) {
    sn_u8 drop = sn_player_apply_damage(p, hazard_x);
    if (p->hurt_air || p->dead_timer > 0u) {
        w->halfpipe_active = 0u;
    }
    if (drop > 0u) {
        sn_entities_spawn_scatter(w, (sn_s16)(p->qWorldX >> 8), (sn_s16)(p->qWorldY >> 8), drop);
    }
}

/* ref: sa2-main SA1 (unverified) spring speed tiers (sData0Accel[4]: 7.5, 9.0, 10.5, 12.0 px/f) */
static sn_s16 spring_accel(sn_s8 d0, sn_s8 d1) {
    sn_u8 tier;
    if (d0 >= 4) {
        sn_s16 custom = (sn_s16)((sn_u16)(sn_u8)d1 << 4);
        if (custom >= 0x0400 && custom <= 0x0D00) {
            return custom;
        }
    }
    tier = (sn_u8)d0 & 3u;
    if (tier == 1u) return 0x0900;
    if (tier == 2u) return 0x0A80;
    if (tier == 3u) return 0x0C00;
    return 0x0780;
}

static void halfpipe_try_trigger(SnEntityWorld *w, SnPlayerState *p, sn_u8 is_start,
                                 sn_s16 ix, sn_s16 iy, sn_s16 bl, sn_s16 br) {
    sn_u8 enter_ok = 0u;
    if (is_start != 0u) {
        if (p->qSpeedAirX > 0x0240 && !p->in_air && !p->hurt_air) {
            enter_ok = 1u;
        }
    } else {
        if (p->qSpeedAirX < -0x0240 && !p->in_air && !p->hurt_air) {
            enter_ok = 2u;
        }
    }
    if (enter_ok != 0u) {
        sn_s32 off_q = SN_Q((sn_s32)p->off_y);
        sn_s32 qoff = p->qWorldY;
        qoff += off_q;
        p->halfpipe_mode = 1u;
        w->halfpipe_active = enter_ok;
        w->halfpipe_ref_x = (enter_ok == 1u) ? br : bl;
        w->halfpipe_wx = ix;
        w->halfpipe_wy = iy;
        w->halfpipe_qoff_y = qoff;
    } else {
        p->halfpipe_mode = 0u;
        p->halfpipe_stage = 0u;
        w->halfpipe_active = 0u;
    }
}

static SnPlatState *find_active_plat(SnEntityWorld *w, sn_u16 ia_idx) {
    sn_u8 i;
    if (w->plat_active == 0u) {
        return (SnPlatState *)0;
    }
    for (i = 0u; i < SN_MAX_PLATS; ++i) {
        if (w->plats[i].active && w->plats[i].ia_idx == ia_idx) {
            return &w->plats[i];
        }
    }
    return (SnPlatState *)0;
}

static SnPlatState *find_or_alloc_plat(SnEntityWorld *w, sn_u16 ia_idx) {
    sn_u8 i;
    sn_u8 free_slot = SN_MAX_PLATS;
    sn_u8 far_slot = 0u;
    sn_s16 far_dist = -1;
    sn_s16 ref_x = (w->act && ia_idx < w->act->ia_count) ? (sn_s16)w->act->ia_x[ia_idx] : 0;
    for (i = 0u; i < SN_MAX_PLATS; ++i) {
        if (w->plats[i].active) {
            if (w->plats[i].ia_idx == ia_idx) {
                return &w->plats[i];
            }
            if (w->act && w->plats[i].ia_idx < w->act->ia_count) {
                sn_s16 ox = (sn_s16)w->act->ia_x[w->plats[i].ia_idx];
                sn_s16 d = (ref_x >= ox) ? (sn_s16)(ref_x - ox) : (sn_s16)(ox - ref_x);
                if (d > far_dist) {
                    far_dist = d;
                    far_slot = i;
                }
            }
        } else if (free_slot == SN_MAX_PLATS) {
            free_slot = i;
        }
    }
    if (free_slot == SN_MAX_PLATS && far_dist > 180) {
        /* Recycle farthest off-screen slot so late-act platforms and air bubbles never starve */
        free_slot = far_slot;
    }
    if (free_slot < SN_MAX_PLATS) {
        SnPlatState *pl = &w->plats[free_slot];
        if (!pl->active) {
            w->plat_active = (sn_u8)(w->plat_active + 1u);
        }
        pl->active = 1u;
        pl->ia_idx = ia_idx;
        pl->state = 0u;
        pl->timer = 0u;
        pl->fall_y = 0;
        pl->fall_vy = 0;
        pl->fall_frac = 0u;
        pl->sag = 0u;
        return pl;
    }
    return (SnPlatState *)0;
}

/* ref: sa2-main sa1 steam_exhaust.c Task_SteamExhaust2 lid recurrence LUT */
static sn_s16 steam_lid_y(sn_u8 t) {
    return (t < SN_STEAM_LID_LUT_LEN) ? (sn_s16)k_sn_steam_lid_y[t] : 0;
}

static sn_s32 steam_lid_acc(sn_u8 t) {
    return (t < SN_STEAM_LID_LUT_LEN) ? (sn_s32)k_sn_steam_lid_acc[t] : 0;
}

/* ref: sa2-main (unverified) swinging_hook.c pendulum bob coordinates (48 px arc, d0 adds 180-deg phase) */
static sn_s16 swing_hook_x(sn_s16 ox, sn_u8 anim_tick, sn_u8 phase) {
    sn_u8 ang = (sn_u8)((anim_tick << 1) + phase);
    return (sn_s16)(ox + SN_MUL_S16_SHR8(44, SN_SIN_24_8(ang)));
}

static sn_s16 swing_hook_y(sn_s16 ox, sn_s16 oy, sn_s16 hx) {
    sn_s16 adx = (hx >= ox) ? (sn_s16)(hx - ox) : (sn_s16)(ox - hx);
    return (sn_s16)(oy + 48 - (sn_s16)(((sn_s32)adx * (sn_s32)adx) >> 6));
}

/* Exact signed 16x8->32 product without 32-bit C9H_mulls on TLCS-900/H */
static sn_s32 mul_s16_u8(sn_s16 s, sn_u8 r) {
    sn_s32 acc = 0;
    sn_s32 cur = (sn_s32)s;
    while (r != 0u) {
        if ((r & 1u) != 0u) {
            acc += cur;
        }
        cur += cur;
        r = (sn_u8)(r >> 1);
    }
    return acc;
}

static void set_shift_offsets(SnPlayerState *p, sn_s8 ox, sn_s8 oy) {
    sn_s8 cur_y = p->off_y ? p->off_y : 14;
    if (cur_y != oy) {
        p->qWorldY += SN_Q((sn_s32)cur_y - (sn_s32)oy);
        p->off_y = oy;
    }
    p->off_x = ox;
}

static void step_active_ride(SnEntityWorld *w, SnPlayerState *p, sn_u8 anim_tick) {
    sn_u8 jump_mask = p->control_swap ? SN_IN_A : SN_IN_B;
    sn_u8 pad_held = p->last_pad_held;
    sn_u8 pad_pressed = p->last_pad_pressed;
    sn_s16 rpx = (sn_s16)(p->qWorldX >> 8);
    sn_s16 rpy = (sn_s16)(p->qWorldY >> 8);

    if (p->dead_timer > 0u || p->hurt_air) {
        w->ride_kind = 0u;
        w->ride_cooldown = 30u;
        p->ia_override = 0u;
        p->hanging = 0u;
        p->in_air = 1u;
        return;
    }

    p->ia_override = 1u;
    p->on_platform = 0u;
    p->rotation = 0u;
    p->ground_mode = 0u;

    if (w->ride_kind == 1u) {
        /* ref: sa2-main sa1 hook_rail.c Task_HookRail_Type1_2: check >480 BEFORE advancing */
        if ((w->ride_qvel >> 8) > 480) {
            w->ride_kind = 0u;
            w->ride_cooldown = 20u;
            p->ia_override = 0u;
            p->on_platform = 0u;
            p->hanging = 0u;
            sn_player_clear_grinding(p);
            p->in_air = 0u;
            p->qWorldY -= SN_Q(10);
            p->qSpeedGround = w->ride_qacc;
            p->qSpeedAirX = w->ride_qacc;
            p->qSpeedAirY = 0;
            p->rotation = 0u;
            p->ground_mode = 0u;
        } else {
            w->ride_qacc = (sn_s16)(w->ride_qacc + 0x0010);
            w->ride_qvel += (sn_s32)w->ride_qacc;
            p->qWorldX = SN_Q(w->ride_ox - 6) + w->ride_qvel;
            p->qWorldY = SN_Q(w->ride_oy + 36) + (w->ride_qvel >> 1);
            p->qSpeedAirY = 0;
            p->facing_left = 0u;
            p->in_air = 0u;
            p->hanging = 0u;
            p->on_platform = 1u;
            sn_player_clear_grinding(p);
            p->rolling = 0u;
            /* SA1 hook_rail.c Task_HookRail_Type1_2: moveState is IA_OVERRIDE|STOOD_ON_OBJ (0x400008, no IN_SCRIPTED),
             * while visual charState is CHARSTATE_38 (hanging). Override anim_frame after sn_player_step. */
            p->anim_frame = ((anim_tick >> 3) & 1u) ? SN_FRAME_HANG1 : SN_FRAME_HANG0;
            sn_entities_add_draw(w, (sn_s16)((p->qWorldX >> 8) + 5), (sn_s16)((p->qWorldY >> 8) - 36), OBJ_SPR_SBZ_HOOK_RAIL, 0u);
        }
    } else if (w->ride_kind == 6u) {
        /* SA1 hook_rail.c Task_HookRail_Type0_2 (d0==0): momentum carries left past -244 before reversing right */
        if (w->ride_substate == 0u) {
            w->ride_qacc = (sn_s16)(w->ride_qacc - 0x0009);
            if (w->ride_qacc < -0x0600) w->ride_qacc = -0x0600;
            w->ride_qvel += (sn_s32)w->ride_qacc;
            p->qWorldX = SN_Q(w->ride_ox - 6) + w->ride_qvel;
            p->qWorldY = SN_Q(w->ride_oy + 38) - (w->ride_qvel >> 1);
            p->facing_left = 1u;
            if ((sn_s16)((w->ride_qvel >> 8) - 6) < -244) {
                w->ride_substate = 1u;
            }
        } else {
            w->ride_qacc = (sn_s16)(w->ride_qacc + 0x0014);
            w->ride_qvel += (sn_s32)w->ride_qacc;
            p->qWorldX = SN_Q(w->ride_ox - 6) + w->ride_qvel;
            p->qWorldY = SN_Q(w->ride_oy + 276) + (w->ride_qvel >> 1);
            p->facing_left = (w->ride_qacc < 0) ? 1u : 0u;
            if ((w->ride_qvel >> 8) > 2) {
                w->ride_kind = 0u;
                w->ride_cooldown = 20u;
                p->ia_override = 0u;
                p->hanging = 0u;
                sn_player_clear_grinding(p);
                p->in_air = 0u;
                p->qWorldY -= SN_Q(10);
                p->qSpeedGround = w->ride_qacc;
                p->qSpeedAirX = w->ride_qacc;
                p->qSpeedAirY = 0;
            }
        }
        p->qSpeedAirX = w->ride_qacc;
        p->qSpeedGround = w->ride_qacc;
        p->qSpeedAirY = 0;
        p->in_air = 0u;
        if (w->ride_kind == 6u) p->hanging = 1u;
        sn_player_clear_grinding(p);
        p->rolling = 0u;
        sn_entities_add_draw(w, (sn_s16)((p->qWorldX >> 8) + 5), (sn_s16)((p->qWorldY >> 8) - 36), OBJ_SPR_SBZ_HOOK_RAIL, 0u);
    } else if (w->ride_kind == 2u) {
        /* Retail swinging_hook.c: hangs on pendulum until Jump dismount (-Q(5.0) Y, +/-Q(2.0) X) */
        sn_s16 hx = swing_hook_x(w->ride_ox, anim_tick, w->ride_substate);
        sn_s16 hy = swing_hook_y(w->ride_ox, w->ride_oy, hx);
        p->qWorldX = SN_Q(hx);
        p->qWorldY = SN_Q(hy + 18);
        p->qSpeedAirX = 0;
        p->qSpeedAirY = 0;
        p->qSpeedGround = 0;
        p->in_air = 0u;
        p->hanging = 1u;
        sn_player_clear_grinding(p);
        p->rolling = 0u;
        sn_entities_add_draw(w, hx, hy, OBJ_SPR_SBZ_SWING_HOOK, 0u);
        if (pad_pressed & jump_mask) {
            w->ride_kind = 0u;
            w->ride_cooldown = 24u;
            p->ia_override = 0u;
            p->hanging = 0u;
            sn_player_clear_grinding(p);
            p->in_air = 1u;
            p->jumping = 0u;
            p->rolling = 1u;
            p->qSpeedAirY = -0x0500;
            if (pad_held & SN_IN_LEFT) {
                p->qSpeedAirX = -0x0200;
                p->facing_left = 1u;
            } else if (pad_held & SN_IN_RIGHT) {
                p->qSpeedAirX = 0x0200;
                p->facing_left = 0u;
            } else {
                p->qSpeedAirX = 0;
            }
            p->qSpeedGround = p->qSpeedAirX;
            sn_sfx_play(SN_SFX_JUMP);
        }
    } else if (w->ride_kind == 3u) {
        /* Retail crane_claw_and_lift.c: 4f snap -> 30f 48px vertical lift -> 2 px/f right carry -> drop */
        sn_s16 cx = rpx;
        sn_s16 cy = w->ride_oy;
        if (w->ride_substate == 0u) {
            cx = w->ride_ox;
            cy = (sn_s16)(w->ride_oy + 48);
            if (w->ride_timer > 0u) {
                w->ride_timer--;
            } else {
                w->ride_substate = 1u;
                w->ride_timer = 30u;
            }
        } else if (w->ride_substate == 1u) {
            cx = w->ride_ox;
            if (w->ride_timer > 0u) {
                w->ride_timer--;
            }
            cy = (sn_s16)(w->ride_oy + (sn_s16)(((sn_u16)w->ride_timer * 48u) / 30u));
            if (w->ride_timer == 0u) {
                w->ride_substate = 2u;
            }
        } else {
            cx = (sn_s16)(rpx + 2);
            cy = w->ride_oy;
            if (cx >= w->ride_tx) {
                cx = w->ride_tx;
                w->ride_kind = 0u;
                w->ride_cooldown = 36u;
                p->ia_override = 0u;
                p->hanging = 0u;
                sn_player_clear_grinding(p);
                p->in_air = 1u;
                p->jumping = 0u;
                p->qSpeedAirX = 0;
                p->qSpeedAirY = 0;
                p->qSpeedGround = 0;
            }
        }
        p->qWorldX = SN_Q(cx);
        p->qWorldY = SN_Q(cy + 56);
        p->qSpeedAirX = 0;
        p->qSpeedAirY = 0;
        p->qSpeedGround = 0;
        p->facing_left = 0u;
        if (w->ride_kind == 3u) {
            p->in_air = 0u;
            p->hanging = 1u;
            sn_player_clear_grinding(p);
            p->rolling = 0u;
        }
        sn_entities_add_draw(w, cx, (sn_s16)(cy + 40), OBJ_SPR_SBZ_CRANE_CLAW, 0u);
    } else if (w->ride_kind == 4u) {
        if (w->ride_substate == 2u) {
            /* SA1 pipe.c Task_8095D28 (Z6): 90f Q(1.5) centering glide into pipe mouth */
            if (w->ride_timer != 0u) {
                sn_s32 tx_q = SN_Q(w->ride_ox);
                sn_s32 ty_q = SN_Q(w->ride_oy);
                if (p->qWorldY != ty_q) {
                    if (p->qWorldY < ty_q) {
                        p->qWorldY += 0x0180;
                        if (p->qWorldY > ty_q) p->qWorldY = ty_q;
                    } else {
                        p->qWorldY -= 0x0180;
                        if (p->qWorldY < ty_q) p->qWorldY = ty_q;
                    }
                }
                if (p->qWorldX != tx_q) {
                    if (p->qWorldX < tx_q) {
                        p->qWorldX += 0x0180;
                        if (p->qWorldX > tx_q) p->qWorldX = tx_q;
                    } else {
                        p->qWorldX -= 0x0180;
                        if (p->qWorldX < tx_q) p->qWorldX = tx_q;
                    }
                }
                w->ride_timer--;
                if (w->ride_timer == 45u) {
                    sn_sfx_play(SN_SFX_SPINDASH_REL);
                }
            } else {
                w->ride_substate = 3u;
                w->ride_timer = 0u;
                p->on_platform = 0u;
            }
            p->rolling = 1u;
        } else if (w->ride_substate == 3u) {
            /* SA1 pipe.c Task_8095E90 (Z6): 20-step Div(d0*8*t, 20) pipe travel */
            sn_s16 t = (sn_s16)w->ride_timer;
            sn_s16 r6 = sn_muldiv_s16(w->ride_tx, t, 20);
            sn_s16 r2 = sn_muldiv_s16(w->ride_ty, t, 20);
            sn_s32 prev_qx = 0;
            sn_s32 prev_qy = 0;
            if (t > 0) {
                sn_s16 pr6 = sn_muldiv_s16(w->ride_tx, (sn_s16)(t - 1), 20);
                sn_s16 pr2 = sn_muldiv_s16(w->ride_ty, (sn_s16)(t - 1), 20);
                prev_qx = SN_Q((sn_s32)w->ride_ox + (sn_s32)pr6);
                prev_qy = SN_Q((sn_s32)w->ride_oy + (sn_s32)pr2);
            }
            p->qWorldX = SN_Q((sn_s32)w->ride_ox + (sn_s32)r6);
            p->qWorldY = SN_Q((sn_s32)w->ride_oy + (sn_s32)r2);
            p->qSpeedAirY = (sn_s16)(p->qWorldY - prev_qy);
            p->qSpeedGround = (sn_s16)(p->qWorldX - prev_qx);
            p->qSpeedAirX = p->qSpeedGround;
            w->ride_timer++;
            if ((sn_s16)(w->ride_ox + r6) == (sn_s16)(w->ride_ox + w->ride_tx) &&
                (sn_s16)(w->ride_oy + r2) == (sn_s16)(w->ride_oy + w->ride_ty)) {
                p->ia_override = 0u;
                w->ride_kind = 0u;
                w->ride_substate = 0u;
                w->ride_cooldown = 10u;
            } else {
                p->ia_override = 1u;
                p->rolling = 1u;
            }
        } else if (w->ride_substate == 1u) {
            /* ref: sa2-main (unverified) track.c (IA 106): parametric Div(t * d0*8, d2) transit for CPZ spiral tubes & SBZ pipes */
            sn_s16 dur = (w->ride_qacc > 0) ? w->ride_qacc : 1;
            sn_s32 prev_x = p->qWorldX;
            sn_s32 prev_y = p->qWorldY;
            sn_s16 nx;
            sn_s16 ny;
            sn_s32 dvx;
            sn_s32 dvy;
            w->ride_timer++;
            if (w->ride_timer > (sn_u8)dur) {
                w->ride_kind = 0u;
                w->ride_substate = 0u;
                w->ride_cooldown = 10u;
                p->ia_override = 0u;
            } else {
                nx = (sn_s16)(w->ride_ox + sn_muldiv_s16((sn_s16)w->ride_timer, w->ride_tx, dur));
                ny = (sn_s16)(w->ride_oy + sn_muldiv_s16((sn_s16)w->ride_timer, w->ride_ty, dur));
                p->qWorldX = SN_Q(nx);
                p->qWorldY = SN_Q(ny);
                dvx = p->qWorldX - prev_x;
                dvy = p->qWorldY - prev_y;
                if (dvx > 0x0800) dvx = 0x0800;
                else if (dvx < -0x0800) dvx = -0x0800;
                if (dvy > 0x0800) dvy = 0x0800;
                else if (dvy < -0x0800) dvy = -0x0800;
                p->qSpeedAirX = (sn_s16)dvx;
                p->qSpeedAirY = (sn_s16)dvy;
                p->qSpeedGround = p->qSpeedAirX;
                p->in_air = 1u;
                p->rolling = 1u;
                /* Keep ride_kind and ride_node_order active for 1 grace frame at w->ride_timer == dur */
            }
        } else {
            /* Retail pipe.c (IA 110): 8 px/f initial pipe-mouth glide into first IA 106 node */
            sn_s16 ddx = (sn_s16)(w->ride_tx - rpx);
            sn_s16 ddy = (sn_s16)(w->ride_ty - rpy);
            sn_s16 step = 8;
            if (ddx > step) rpx = (sn_s16)(rpx + step);
            else if (ddx < -step) rpx = (sn_s16)(rpx - step);
            else rpx = w->ride_tx;
            if (ddy > step) rpy = (sn_s16)(rpy + step);
            else if (ddy < -step) rpy = (sn_s16)(rpy - step);
            else rpy = w->ride_ty;
            p->qWorldX = SN_Q(rpx);
            p->qWorldY = SN_Q(rpy);
            p->qSpeedAirX = (ddx > 0) ? 0x0600 : ((ddx < 0) ? -0x0600 : 0);
            p->qSpeedAirY = (ddy > 0) ? 0x0600 : ((ddy < 0) ? -0x0600 : 0);
            p->qSpeedGround = p->qSpeedAirX;
            p->in_air = 1u;
            p->rolling = 1u;
            if (rpx == w->ride_tx && rpy == w->ride_ty) {
                w->ride_kind = 0u;
                w->ride_cooldown = 10u;
                p->ia_override = 0u;
            }
        }
    } else if (w->ride_kind == 5u) {
        /* Retail swing_rope.c: horizontal spinning trapeze bar with Jump +/-Q(6.75) launch */
        if (w->ride_qacc < 0x00E8) {
            w->ride_qacc = (sn_s16)(w->ride_qacc + 0x0010);
        }
        if (pad_held & SN_IN_RIGHT) {
            w->ride_qacc = (sn_s16)(w->ride_qacc + 0x0010);
        } else if ((pad_held & SN_IN_LEFT) && w->ride_qacc > 0x00E8) {
            w->ride_qacc = (sn_s16)(w->ride_qacc - 0x0010);
        }
        if (w->ride_qacc > 0x0900) w->ride_qacc = 0x0900;
        p->qWorldX += (sn_s32)w->ride_qacc;
        p->qWorldY = SN_Q(w->ride_oy + 1);
        p->qSpeedAirX = w->ride_qacc;
        p->qSpeedGround = w->ride_qacc;
        p->qSpeedAirY = 0;
        p->facing_left = 0u;
        p->in_air = 0u;
        p->rolling = 1u;
        sn_player_clear_grinding(p);
        w->ride_timer++;
        if (w->ride_timer >= 30u) {
            w->ride_timer = 0u;
        }
        if (pad_pressed & jump_mask) {
            w->ride_kind = 0u;
            w->ride_cooldown = 20u;
            p->ia_override = 0u;
            p->in_air = 1u;
            p->jumping = 0u;
            p->rolling = 1u;
            p->qWorldY = SN_Q(w->ride_oy + 9);
            p->qSpeedAirX = 0;
            p->qSpeedGround = 0;
            if (pad_held & SN_IN_UP) {
                p->qSpeedAirY = -0x06C0;
            } else if (pad_held & SN_IN_DOWN) {
                p->qSpeedAirY = 0x06C0;
            } else {
                p->qSpeedAirY = (w->ride_timer >= 15u) ? 0x06C0 : -0x06C0;
            }
            sn_sfx_play(SN_SFX_SPRING);
        } else if ((sn_s16)(p->qWorldX >> 8) > w->ride_tx) {
            w->ride_kind = 0u;
            w->ride_cooldown = 16u;
            p->ia_override = 0u;
            p->hidden = 0u;
            p->in_air = 1u;
            p->jumping = 0u;
            p->qSpeedAirX = w->ride_qacc;
            p->qSpeedGround = w->ride_qacc;
            p->qSpeedAirY = 0;
        }
    } else if (w->ride_kind == 7u) {
        /* Retail IA 66 SBZ Drop Chute: straight vertical descent through shaft */
        sn_s16 ny = (sn_s16)(rpy + 8);
        if (ny >= w->ride_ty) {
            ny = w->ride_ty;
            w->ride_kind = 0u;
            w->ride_cooldown = 16u;
            p->ia_override = 0u;
            p->hidden = 0u;
            p->in_air = 1u;
            p->rolling = 1u;
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0x0500;
            p->qSpeedGround = 0;
        }
        p->qWorldX = SN_Q(w->ride_tx);
        p->qWorldY = SN_Q(ny);
        p->rolling = 1u;
    } else if (w->ride_kind == 8u) {
        if (w->ride_substate == 1u) {
            /* SA1 pipe.c Task_809656C (Z6): 1-frame launch setup before 15f Task_8096724 */
            p->qSpeedAirX = w->ride_qacc;
            p->qSpeedAirY = w->ride_ty;
            p->qSpeedGround = w->ride_qacc;
            p->in_air = 1u;
            p->rolling = 1u;
            if (w->ride_qacc < 0) p->facing_left = 1u;
            else if (w->ride_qacc > 0) p->facing_left = 0u;
            w->ride_substate = 2u;
            w->ride_timer = 15u;
        } else if (w->ride_substate == 2u) {
            /* SA1 pipe.c Task_8096724 (Z6): 15-frame fixed velocity ejection */
            if (w->ride_timer > 0u) {
                w->ride_timer--;
                p->qWorldX += (sn_s32)p->qSpeedAirX;
                p->qWorldY += (sn_s32)p->qSpeedAirY;
                if (w->ride_timer == 0u) {
                    w->ride_kind = 0u;
                    w->ride_substate = 0u;
                    w->ride_cooldown = 20u;
                    p->ia_override = 0u;
                }
            } else {
                w->ride_kind = 0u;
                w->ride_substate = 0u;
                w->ride_cooldown = 20u;
                p->ia_override = 0u;
            }
        } else {
            /* Retail IA 111 Pipe Exit glide (SBZ): clears pipe mouth cleanly before restoring free collision */
            p->qWorldX += (sn_s32)w->ride_qacc;
            p->qWorldY += (sn_s32)w->ride_ty;
            p->qSpeedAirX = w->ride_qacc;
            p->qSpeedAirY = w->ride_ty;
            p->qSpeedGround = w->ride_qacc;
            p->in_air = 1u;
            p->rolling = 1u;
            if (w->ride_timer > 0u) {
                w->ride_timer--;
            } else {
                w->ride_kind = 0u;
                w->ride_cooldown = 20u;
                p->ia_override = 0u;
            }
        }
    } else if (w->ride_kind == 9u) {
        /* ref: sa2-main (unverified) red_flag_and_pole.c Task_8077D1C (WallPole / Bouncy Bar):
         *   Frames 0..6: bend down (+1 px/f)
         *   Frame 7: whip up -16 px; Frames 8..13: whip up -7 px/f (58 px total lift!)
         *   Frame 14: launch straight UP at -Q(7.5) (-0x0780) */
        sn_s16 bar_y = w->ride_oy;
        sn_s16 bar_x = (w->ride_substate != 0u) ? (sn_s16)(w->ride_ox - 14) : (sn_s16)(w->ride_ox + 14);
        if (w->ride_timer < 7u) {
            p->qWorldY += SN_Q(1);
            bar_y = (sn_s16)(w->ride_oy + (sn_s16)w->ride_timer);
        } else if (w->ride_timer == 7u) {
            p->qWorldY -= SN_Q(16);
            bar_y = (sn_s16)(w->ride_oy - 4);
        } else {
            p->qWorldY -= SN_Q(7);
            bar_y = (sn_s16)(w->ride_oy - 4);
        }
        p->qSpeedAirX = 0;
        p->qSpeedAirY = 0;
        p->qSpeedGround = 0;
        p->in_air = 0u;
        p->hanging = 1u;
        p->rolling = 0u;
        sn_player_clear_grinding(p);
        sn_entities_add_draw(w, bar_x, bar_y, OBJ_SPR_BOUNCY_BAR, w->ride_substate);
        w->ride_timer++;
        if (w->ride_timer >= 14u) {
            w->ride_kind = 0u;
            w->ride_cooldown = 16u;
            p->ia_override = 0u;
            p->hanging = 0u;
            p->in_air = 1u;
            p->jumping = 0u;
            p->on_platform = 0u;
            p->spring_state = 2u;
            p->rolling = 0u;
            p->air_roll_lock = 0u;
            p->qSpeedAirX = 0;
            p->qSpeedAirY = -0x0780;
            p->qSpeedGround = 0;
            sn_sfx_play(SN_SFX_SPRING);
        }
    } else if (w->ride_kind == 10u) {
        /* ref: sa2-main sa1 marble_track.c (IA 67 drop, IA 65 rail, IA 68 pop, IA 73 blue flipper, IA 66 drop chute) */
        if (w->ride_substate == 0u) {
            sn_s16 max_f = (w->ride_qacc > 0) ? w->ride_qacc : 60;
            sn_s16 nx;
            if (w->ride_qacc == -1) {
                w->ride_kind = 0u;
                w->ride_substate = 0u;
                w->ride_cooldown = 16u;
                p->ia_override = 0u;
                p->in_air = 1u;
            } else if (w->ride_timer >= (sn_u8)max_f || (sn_s16)(w->ride_qvel >> 8) > w->ride_ty) {
                /* Keep ride_kind and ride_node_order active for 1 grace frame */
                w->ride_qacc = -1;
            } else {
                p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + 0x002A);
                p->qWorldY += (sn_s32)p->qSpeedAirY;
                w->ride_qvel += (sn_s32)p->qSpeedAirY;
                w->ride_timer++;
                nx = (sn_s16)(w->ride_ox + sn_muldiv_s16(w->ride_tx, (sn_s16)w->ride_timer, max_f));
                p->qWorldX = SN_Q(nx);
                p->qSpeedAirX = 0;
                p->qSpeedGround = 0;
                p->in_air = 0u;
                p->rolling = 1u;
                sn_entities_add_draw(w, nx, (sn_s16)(p->qWorldY >> 8), OBJ_SPR_SHIELD, 0u);
            }
        } else if (w->ride_substate == 1u) {
            sn_s16 dur = (w->ride_qacc > 0) ? w->ride_qacc : 30;
            if (w->ride_qacc == -1) {
                w->ride_kind = 0u;
                w->ride_substate = 0u;
                w->ride_cooldown = 12u;
                p->ia_override = 0u;
                p->in_air = 1u;
            } else {
                sn_u8  t = w->ride_timer;
                sn_s32 prev_x = (t == 0u) ? 0L : p->qWorldX;
                sn_s32 prev_y = (t == 0u) ? 0L : p->qWorldY;
                sn_s16 nx = (sn_s16)(w->ride_ox + sn_muldiv_s16((sn_s16)t, w->ride_tx, dur));
                sn_s16 ny = (sn_s16)(w->ride_oy + sn_muldiv_s16((sn_s16)t, w->ride_ty, dur));
                p->qWorldX = SN_Q(nx);
                p->qWorldY = SN_Q(ny);
                p->qSpeedAirX = (sn_s16)(p->qWorldX - prev_x);
                p->qSpeedAirY = (sn_s16)(p->qWorldY - prev_y);
                p->qSpeedGround = 0;
                p->in_air = 0u;
                p->rolling = 1u;
                p->off_x = 6;
                p->off_y = 14;
                sn_entities_add_draw(w, nx, ny, OBJ_SPR_SHIELD, 0u);
                t = (sn_u8)(t + 1u);
                w->ride_timer = t;
                if (t >= (sn_u8)dur) {
                    /* SA1 Task_MarbleTrack_Dir: ++unk3E >= unk3D clears IA_OVERRIDE & speeds while keeping unk99 != 0x7F */
                    p->ia_override = 0u;
                    p->qSpeedAirX = 0;
                    p->qSpeedAirY = 0;
                    p->qSpeedGround = 0;
                    w->ride_qacc = -1;
                }
            }
        } else if (w->ride_substate == 3u) {
            /* SA1 flipper_small_blue.c:111-161: -Q(12.5625) launch, +0x2A gravity for d0 frames, 1 grace frame */
            sn_s16 max_f = (w->ride_qacc > 0) ? w->ride_qacc : 80;
            w->ride_timer++;
            if (w->ride_timer > (sn_u8)max_f) {
                w->ride_kind = 0u;
                w->ride_substate = 0u;
                w->ride_cooldown = 16u;
                p->ia_override = 0u;
            } else {
                p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + 0x002A);
                p->qWorldY += (sn_s32)p->qSpeedAirY;
                p->qWorldX = SN_Q(w->ride_ox);
                p->qSpeedAirX = 0;
                p->qSpeedGround = 0;
                p->in_air = 1u;
                p->rolling = 1u;
            }
        } else if (w->ride_substate == 4u) {
            /* SA1 marble_track.c Task_MarbleTrack_Unk (IA 66): +0x2A gravity, max_f=u2*3, max_d=d0*8;
             * the 0.5 px/f X centering runs ONLY in ZONE_2 (Secret Base), never in Casino Paradise. */
            sn_s16 max_f = (w->ride_qacc > 0) ? w->ride_qacc : 90;
            sn_s32 target_qx = SN_Q(w->ride_ox);
            if (max_f > 250) max_f = 250;
            if (w->ride_qacc == -1) {
                w->ride_kind = 0u;
                w->ride_substate = 0u;
                w->ride_cooldown = 16u;
                p->ia_override = 0u;
            } else if (w->ride_timer >= (sn_u8)max_f || (sn_s16)(w->ride_qvel >> 8) > w->ride_ty) {
                /* Keep ride_kind and ride_node_order active for 1 grace frame */
                w->ride_qacc = -1;
            } else {
                p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + 0x002A);
                p->qWorldY += (sn_s32)p->qSpeedAirY;
                w->ride_qvel += (sn_s32)p->qSpeedAirY;
                if (w->act->zone_id == SN_ZONE_SBZ) {
                    if (p->qWorldX < target_qx) {
                        p->qWorldX += 0x0080;
                        if (p->qWorldX > target_qx) p->qWorldX = target_qx;
                    } else if (p->qWorldX > target_qx) {
                        p->qWorldX -= 0x0080;
                        if (p->qWorldX < target_qx) p->qWorldX = target_qx;
                    }
                }
                p->qSpeedAirX = 0;
                p->qSpeedGround = 0;
                p->in_air = 1u;
                p->rolling = 1u;
                w->ride_timer++;
            }
        } else {
            /* Substate 2: IA 68 Exit vertical upward pop (-Q(5.0) + 0x2A/f gravity until apex) */
            p->qSpeedAirY = (sn_s16)(p->qSpeedAirY + 0x002A);
            p->qWorldY += (sn_s32)p->qSpeedAirY;
            p->qWorldX = SN_Q(w->ride_ox);
            p->qSpeedAirX = 0;
            p->qSpeedGround = 0;
            p->in_air = 1u;
            p->rolling = 1u;
            sn_entities_add_draw(w, w->ride_ox, (sn_s16)(p->qWorldY >> 8), OBJ_SPR_SHIELD, 0u);
            if (p->qSpeedAirY > 0) {
                w->ride_kind = 0u;
                w->ride_substate = 0u;
                w->ride_cooldown = 16u;
                p->ia_override = 0u;
            }
        }
    } else if (w->ride_kind == 11u) {
        /* ref: sa2-main (unverified) bowl.c (IA 62): accelerating 2-frame spinning teacup descends 108 px,
         * tightens Sonic smoothly into center funnel, and drops spinball out bottom spout! */
        sn_s16 cup_y;
        sn_u8  ang;
        sn_u8  cup_spr;
        if (w->ride_substate == 0u) {
            sn_s16 drop_px;
            if (w->ride_qacc < 0x0480) {
                w->ride_qacc = (sn_s16)(w->ride_qacc + 6);
            }
            w->ride_qvel += (sn_s32)(w->ride_qacc >> 1);
            drop_px = (sn_s16)(w->ride_qvel >> 8);
            if (drop_px >= 108) {
                drop_px = 108;
                w->ride_qvel = SN_Q(108);
                w->ride_substate = 1u;
                w->ride_timer = 0u;
            }
            w->ride_tx = (sn_s16)((w->ride_tx + (w->ride_qacc >> 5)) & 0xFF);
            ang = (sn_u8)w->ride_tx;
            cup_y = (sn_s16)(w->ride_oy + drop_px);
            if (w->act && w->act->zone_id == SN_ZONE_AIZ) {
                cup_spr = ((ang >> 5) & 1u) ? OBJ_SPR_AIZ_BOWL_1 : OBJ_SPR_AIZ_BOWL_0;
            } else {
                cup_spr = ((ang >> 5) & 1u) ? OBJ_SPR_CPZ_BOWL_1 : OBJ_SPR_CPZ_BOWL;
            }
            sn_entities_add_draw(w, w->ride_ox, cup_y, cup_spr, 0u);
            p->qWorldX = SN_Q(w->ride_ox + SN_MUL_S16_SHR8(18, SN_COS_24_8(ang)));
            p->qWorldY = SN_Q(cup_y - 12 + SN_MUL_S16_SHR8(4, SN_SIN_24_8(ang)));
            p->facing_left = (SN_SIN_24_8(ang) > 0) ? 1u : 0u;
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0;
            p->qSpeedGround = 0;
            p->in_air = 1u;
            p->rolling = 1u;
        } else {
            sn_s16 rad = (sn_s16)((18u * (sn_u16)(24u - w->ride_timer)) / 24u);
            sn_s16 y_ease = (sn_s16)((22u * (sn_u16)w->ride_timer) / 24u);
            w->ride_tx = (sn_s16)((w->ride_tx + 20) & 0xFF);
            ang = (sn_u8)w->ride_tx;
            cup_y = (sn_s16)(w->ride_oy + 108);
            if (w->act && w->act->zone_id == SN_ZONE_AIZ) {
                cup_spr = ((ang >> 5) & 1u) ? OBJ_SPR_AIZ_BOWL_1 : OBJ_SPR_AIZ_BOWL_0;
            } else {
                cup_spr = ((ang >> 5) & 1u) ? OBJ_SPR_CPZ_BOWL_1 : OBJ_SPR_CPZ_BOWL;
            }
            sn_entities_add_draw(w, w->ride_ox, cup_y, cup_spr, 0u);
            p->qWorldX = SN_Q(w->ride_ox + SN_MUL_S16_SHR8(rad, SN_COS_24_8(ang)));
            p->qWorldY = SN_Q(cup_y - 12 + y_ease);
            p->facing_left = (SN_SIN_24_8(ang) > 0) ? 1u : 0u;
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0;
            p->qSpeedGround = 0;
            p->in_air = 1u;
            p->rolling = 1u;
            w->ride_timer++;
            if (w->ride_timer >= 24u) {
                SnPlatState *pl = find_or_alloc_plat(w, w->ride_ia_idx);
                if (pl) {
                    pl->state = 2u;
                    pl->fall_y = 108;
                }
                w->ride_kind = 0u;
                w->ride_cooldown = 24u;
                p->ia_override = 0u;
                p->in_air = 1u;
                p->rolling = 1u;
                p->jumping = 0u;
                p->qWorldX = SN_Q(w->ride_ox);
                p->qWorldY = SN_Q(cup_y + 10);
                p->qSpeedAirX = 0;
                p->qSpeedAirY = 0x0500;
                p->qSpeedGround = 0;
                sn_sfx_play(SN_SFX_SPRING);
            }
        }
    } else if (w->ride_kind == 12u) {
        /* SA1 107.c:83-145 (IA 107): waits for DPAD input and fires SA1 Q velocities */
        sn_u8  ang = (sn_u8)(w->ride_timer * 8u);
        sn_u8  dpad = (sn_u8)(pad_held | pad_pressed);
        sn_s16 y_off = (w->ride_substate == 0u) ? 4 : 0;
        sn_s16 lvx = 0;
        sn_s16 lvy = 0;
        if (w->ride_substate == 0u) {
            if (dpad & SN_IN_RIGHT) { lvx = 0x0900; }
            else if (dpad & SN_IN_DOWN) { lvy = 0x0900; }
        } else if (w->ride_substate == 1u) {
            if (dpad & SN_IN_RIGHT) { lvx = 0x0700; lvy = 0x0800; }
            else if (dpad & SN_IN_LEFT) { lvx = -0x0900; lvy = 0x0700; }
        } else if (w->ride_substate == 2u) {
            if (dpad & SN_IN_RIGHT) { lvx = 0x0900; }
        } else if (w->ride_substate == 3u) {
            if (dpad & SN_IN_DOWN) { lvy = 0x0900; }
        }
        w->ride_timer++;
        p->qWorldX = SN_Q(w->ride_ox + SN_MUL_S16_SHR8(4, SN_COS_24_8(ang)));
        p->qWorldY = SN_Q((sn_s16)(w->ride_oy - y_off) + SN_MUL_S16_SHR8(4, SN_SIN_24_8(ang)));
        p->qSpeedAirX = 0;
        p->qSpeedAirY = 0;
        p->qSpeedGround = 0;
        p->in_air = 1u;
        p->rolling = 1u;
        if (lvx != 0 || lvy != 0) {
            w->ride_kind = 0u;
            w->ride_cooldown = 20u;
            p->ia_override = 0u;
            p->in_air = 1u;
            p->rolling = 1u;
            p->rotation = 0u;
            p->qWorldX = SN_Q(w->ride_ox);
            p->qWorldY = SN_Q(w->ride_oy);
            p->qSpeedAirX = lvx;
            p->qSpeedAirY = lvy;
            p->qSpeedGround = lvx;
            sn_sfx_play(SN_SFX_SPRING);
        }
    } else if (w->ride_kind == 13u) {
        /* SA1 red_flag_and_pole.c Task_8077760 (IA 42 vertical rod):
         *   Frames 0..6: spin in place at pole +/-15px
         *   Frame 7: shift +/-10px; Frames 8..13: shift +/-7.5px/f
         *   Frame 14: release and boost to +/-Q(10.5) (+/-0x0A80) */
        if (w->ride_timer > 6u) {
            if (w->ride_timer == 7u) {
                p->qWorldX += (w->ride_substate != 0u) ? -SN_Q(10) : SN_Q(10);
            } else {
                p->qWorldX += (w->ride_substate != 0u) ? -0x0780 : 0x0780;
            }
        }
        p->qSpeedAirY = 0;
        p->in_air = 0u;
        p->hanging = 1u;
        sn_player_clear_grinding(p);
        sn_entities_add_draw(w, w->ride_ox, w->ride_oy, OBJ_SPR_BOUNCY_BAR, w->ride_substate);
        w->ride_timer++;
        if (w->ride_timer >= 14u) {
            p->rolling = 0u;
            if (w->ride_substate == 0u) {
                if (p->qSpeedGround < 0x0A80) {
                    p->qSpeedGround = 0x0A80;
                    p->qSpeedAirX = 0x0A80;
                }
            } else {
                if (p->qSpeedGround > -0x0A80) {
                    p->qSpeedGround = -0x0A80;
                    p->qSpeedAirX = -0x0A80;
                }
            }
            p->ia_override = 0u;
            p->hanging = 0u;
            w->ride_kind = 0u;
            w->ride_cooldown = 20u;
            sn_sfx_play(SN_SFX_SPRING);
        }
    } else if (w->ride_kind == 14u) {
        /* SA1 flippers.c Task_Flipper_Horizontal: tight 32px NGPC visual tip (rel_x in [-8..28]),
         * scaling launch leverage by 3/2 so tip launches reach full SA1 pinball height. */
        sn_u8  flip = w->ride_substate;
        sn_u8  atk_mask = p->control_swap ? SN_IN_B : SN_IN_A;
        sn_s16 rel_x = flip ? (sn_s16)(w->ride_ox - rpx) : (sn_s16)(rpx - w->ride_ox);
        if (pad_pressed & (jump_mask | atk_mask)) {
            sn_s16 eff_x = (rel_x > 0) ? (sn_s16)(rel_x + (rel_x >> 1)) : rel_x;
            sn_s16 lvx = (sn_s16)(eff_x << 5);
            sn_s16 lvy = (sn_s16)(-0x07C0 - (eff_x << 4));
            if (flip) lvx = (sn_s16)(-lvx);
            if (pad_held & SN_IN_LEFT) {
                p->facing_left = 1u;
            } else if (pad_held & SN_IN_RIGHT) {
                p->facing_left = 0u;
            }
            w->anim_ia_idx = w->ride_ia_idx;
            w->anim_ia_timer = 8u;
            w->ride_kind = 0u;
            w->ride_cooldown = 8u;
            p->ia_override = 0u;
            p->on_platform = 0u;
            p->hanging = 0u;
            p->in_air = 1u;
            p->jumping = 0u;
            p->rolling = 1u;
            p->qSpeedAirX = lvx;
            p->qSpeedGround = lvx;
            p->qSpeedAirY = lvy;
            set_shift_offsets(p, 6, 9);
            sn_sfx_play(SN_SFX_SPRING);
        } else {
            p->qWorldX += flip ? -0x0050 : 0x0050;
            rpx = (sn_s16)(p->qWorldX >> 8);
            rel_x = flip ? (sn_s16)(w->ride_ox - rpx) : (sn_s16)(rpx - w->ride_ox);
            if (rel_x < -8 || rel_x > 28) {
                w->ride_kind = 0u;
                w->ride_cooldown = 8u;
                p->ia_override = 0u;
                p->on_platform = 0u;
                p->hanging = 0u;
                p->in_air = 1u;
                p->jumping = 0u;
                p->rolling = 1u;
                p->qSpeedAirX = flip ? -0x0100 : 0x0100;
                p->qSpeedGround = p->qSpeedAirX;
                p->qSpeedAirY = 0;
            } else {
                sn_s16 surf_y = (sn_s16)(w->ride_oy + (rel_x >> 1) - 17);
                p->qWorldY = SN_Q(surf_y) + 1;
                p->qSpeedAirX = flip ? -0x0050 : 0x0050;
                p->qSpeedGround = p->qSpeedAirX;
                p->qSpeedAirY = 0;
                p->in_air = 0u;
                p->on_platform = 1u;
                p->rolling = 1u;
                set_shift_offsets(p, 6, 9);
            }
        }
    } else if (w->ride_kind == 15u) {
        /* SA1 carousel.c Task_RidingCarousel (IA 74): spins around vertical pole while descending 481px
         * (unk70: 0..0x3C2A58, unk6E += 0x40 capped at 0x8000), then launches Left/Right at bottom. */
        sn_s16 half_spd = w->ride_qacc;
        sn_s16 disc_y;
        sn_u8  spin_flip;
        if (w->ride_qvel < 0x3C2A58L) {
            half_spd = (sn_s16)(half_spd + 0x0020);
            if (half_spd > 0x4000) {
                half_spd = 0x4000;
            }
            w->ride_qacc = half_spd;
            w->ride_qvel += ((sn_s32)half_spd << 1);
            if (w->ride_qvel > 0x3C2A58L) {
                w->ride_qvel = 0x3C2A58L;
            }
        }
        disc_y = (sn_s16)(w->ride_oy + (sn_s16)(w->ride_qvel >> 13));
        w->ride_timer++;
        spin_flip = (sn_u8)((w->ride_timer >> (half_spd >= 0x2000 ? 1u : 2u)) & 1u);
        p->qWorldX = SN_Q(w->ride_ox);
        p->qWorldY = SN_Q(disc_y);
        p->qSpeedAirX = 0;
        p->qSpeedAirY = 0;
        p->qSpeedGround = 0;
        p->in_air = 0u;
        p->rolling = 1u;
        p->facing_left = spin_flip;
        sn_player_clear_grinding(p);
        sn_entities_add_draw(w, w->ride_ox, (sn_s16)(disc_y + 10), OBJ_SPR_CPZ_CAROUSEL, spin_flip);
        if (w->ride_qvel >= 0x3C2A58L) {
            w->ride_tx = (sn_s16)(w->ride_tx + 1);
            if (w->ride_tx >= 300 || (pad_held & (SN_IN_LEFT | SN_IN_RIGHT))) {
                sn_s16 base_s = (sn_s16)((half_spd >> 1) - 0x07D0);
                sn_s16 lspd;
                sn_u8  go_left;
                SnPlatState *pl;
                if (base_s < 0x05A0) {
                    base_s = 0x05A0;
                }
                /* SA1 Div(((unk6E >> 2) - 0x7D0) << 1, 3) */
                lspd = (sn_s16)(((sn_u16)(base_s << 1)) / 3u);
                if (lspd > 0x0C00) {
                    lspd = 0x0C00;
                }
                if (pad_held & SN_IN_LEFT) {
                    go_left = 1u;
                } else if (pad_held & SN_IN_RIGHT) {
                    go_left = 0u;
                } else {
                    go_left = (w->ride_substate == 0u) ? 1u : 0u;
                }
                pl = find_or_alloc_plat(w, w->ride_ia_idx);
                if (pl) {
                    pl->state = 2u;
                    pl->fall_y = 481;
                }
                w->ride_kind = 0u;
                w->ride_cooldown = 24u;
                p->ia_override = 0u;
                p->on_platform = 0u;
                p->in_air = 1u;
                p->jumping = 0u;
                p->rolling = 1u;
                p->facing_left = go_left;
                p->qWorldX = SN_Q(w->ride_ox);
                p->qWorldY = SN_Q(disc_y);
                p->qSpeedAirX = go_left ? (sn_s16)(-lspd) : lspd;
                p->qSpeedGround = p->qSpeedAirX;
                p->qSpeedAirY = 0;
                set_shift_offsets(p, 6, 14);
                sn_sfx_play(SN_SFX_BOOSTER);
            }
        }
    } else if (w->ride_kind == 16u) {
        /* SA1 teleport_orb.c Task_TeleportOrb (IA 72): hold player at destination until camera settles */
        sn_s16 tx = w->ride_tx;
        sn_s16 ty = w->ride_ty;
        p->qWorldX = SN_Q(tx);
        p->qWorldY = SN_Q(ty);
        p->qSpeedAirX = 0;
        p->qSpeedAirY = 0;
        p->qSpeedGround = 0;
        p->in_air = 1u;
        p->rolling = 1u;
        w->ride_timer++;
        if ((p->cam_x == w->ride_ox && p->cam_y == w->ride_oy &&
             tx >= p->cam_x && tx <= (sn_s16)(p->cam_x + SN_VIRT_W) &&
             ty >= p->cam_y && ty <= (sn_s16)(p->cam_y + SN_VIRT_H)) ||
            w->ride_timer >= 90u) {
            w->ride_kind = 0u;
            w->ride_cooldown = 24u;
            p->ia_override = 0u;
            p->in_air = 1u;
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0;
            p->qSpeedGround = 0;
        } else {
            w->ride_ox = p->cam_x;
            w->ride_oy = p->cam_y;
        }
    } else if (w->ride_kind == 17u) {
        /* SA1 hang_bar.c (IA 83, priority 0x8000): hold IA_OVERRIDE here; movement & release run post-player. */
        p->ia_override = 1u;
        p->in_air = 0u;
        p->hanging = 0u;
        p->anim_frame = SN_FRAME_HANG0;
    } else if (w->ride_kind == 18u) {
        /* SA1 crane_claw_and_lift.c Task_Lift2/Task_Lift3 (IA 88): 65-frame 128px climb then jump release.
         * Keep p->in_air and p->rolling untouched (SA1 never clears MOVESTATE_IN_AIR on lift grab)
         * so jumping up to grab the lift launches upward at -0x0400 on jump release.
         * Visual charState is CHARSTATE_38 (hanging) without setting MOVESTATE_IN_SCRIPTED. */
        sn_s16 hy;
        sn_s16 min_x = (sn_s16)(p->cam_x - 32);
        sn_s16 max_x = (sn_s16)(p->cam_x + SN_VIRT_W + 32);
        sn_s16 min_y = (sn_s16)(p->cam_y - 32);
        sn_s16 max_y = (sn_s16)(p->cam_y + SN_VIRT_H + 32);
        if (w->ride_substate == 0u) {
            sn_s16 sp08 = (sn_s16)((sn_u16)w->ride_timer << 1);
            sn_u8 next_t;
            hy = (sn_s16)(w->ride_oy - sp08);
            p->qWorldX = SN_Q(w->ride_ox + (p->facing_left ? 8 : -3));
            p->qWorldY = SN_Q(hy + 26);
            p->qSpeedAirX = 0;
            p->qSpeedAirY = 0;
            p->qSpeedGround = 0;
            p->hanging = 0u;
            p->anim_frame = ((anim_tick >> 3) & 1u) ? SN_FRAME_HANG1 : SN_FRAME_HANG0;
            sn_player_clear_grinding(p);
            next_t = (sn_u8)(w->ride_timer + 1u);
            if (next_t > 64u) {
                w->ride_timer = 0u;
                w->ride_substate = 1u;
            } else {
                w->ride_timer = next_t;
            }
            if (w->ride_ox >= min_x && w->ride_ox <= max_x) {
                if (hy >= min_y && hy <= max_y) {
                    sn_entities_add_draw(w, w->ride_ox, hy, OBJ_SPR_AIZ_LIFT_HANDLE, 0u);
                }
                if ((sn_s16)(hy - 16) >= min_y && (sn_s16)(hy - 16) <= max_y) {
                    sn_entities_add_draw(w, w->ride_ox, (sn_s16)(hy - 16), OBJ_SPR_AIZ_LIFT_ROPE, 0u);
                }
            }
        } else {
            hy = (sn_s16)(w->ride_oy - 128);
            p->hanging = 0u;
            p->anim_frame = ((anim_tick >> 3) & 1u) ? SN_FRAME_HANG1 : SN_FRAME_HANG0;
            if (w->ride_ox >= min_x && w->ride_ox <= max_x) {
                if (hy >= min_y && hy <= max_y) {
                    sn_entities_add_draw(w, w->ride_ox, hy, OBJ_SPR_AIZ_LIFT_HANDLE, 0u);
                }
                if ((sn_s16)(hy - 16) >= min_y && (sn_s16)(hy - 16) <= max_y) {
                    sn_entities_add_draw(w, w->ride_ox, (sn_s16)(hy - 16), OBJ_SPR_AIZ_LIFT_ROPE, 0u);
                }
            }
            if (pad_pressed & jump_mask) {
                SnPlatState *pl = find_or_alloc_plat(w, w->ride_ia_idx);
                if (pl) {
                    pl->state = 1u;
                    pl->timer = 60u;
                    pl->fall_y = 0;
                }
                w->ride_kind = 0u;
                w->ride_ia_idx = 0xFFFFu;
                p->ia_override = 0u;
                p->jumping = 0u;
                p->qSpeedAirX = 0;
                p->qSpeedGround = 0;
                p->qSpeedAirY = -0x0400;
                p->anim_frame = SN_FRAME_SPIN0;
                sn_sfx_play(SN_SFX_JUMP);
            }
        }
    } else {
        w->ride_kind = 0u;
        p->ia_override = 0u;
    }
}

/* Compact helper: snap Sonic onto a moving Casino Paradise solid platform */
static sn_u8 stand_on_cpz_plat(SnPlayerState *p, sn_s16 px, sn_s16 py,
                               sn_s16 cur_x, sn_s16 cur_y, sn_s16 prev_x, sn_s16 prev_y,
                               sn_s16 hw, sn_s16 top_off) {
    sn_s16 pdx = (sn_s16)(px - cur_x);
    sn_s16 pdy = (sn_s16)(py - cur_y);
    sn_s16 prev_pdy = (sn_s16)(py - prev_y);
    sn_s16 prev_py = (sn_s16)(py - (p->in_air ? (p->qSpeedAirY >> 8) : 0));
    if (!p->ia_override && (!p->in_air || p->qSpeedAirY >= 0) &&
        pdx >= -hw && pdx <= hw &&
        ((pdy >= (sn_s16)(-top_off - 12) && pdy <= 4) ||
         (p->in_air && prev_py <= (sn_s16)(cur_y - top_off + 6) && py >= (sn_s16)(cur_y - top_off - 12)) ||
         (p->on_platform && prev_pdy >= (sn_s16)(-top_off - 14) && prev_pdy <= 8))) {
        p->qWorldX += SN_Q(cur_x - prev_x);
        p->qWorldY = SN_Q(cur_y - top_off);
        if (p->in_air) {
            p->qSpeedGround = p->qSpeedAirX;
            p->qSpeedAirY = 0;
            p->in_air = 0u;
            p->jumping = 0u;
            p->spring_state = 0u;
            p->rolling = 0u;
            p->air_roll_lock = 0u;
            p->hurt_air = 0u;
        }
        p->on_platform = 1u;
        p->rotation = 0u;
        p->ground_mode = 0u;
        return 1u;
    }
    return 0u;
}

/* Generalized weapon hitbox check (Amy Hammer, Knuckles Punch/Uppercut/Glide, Tails Swipe/Fly, Sonic Combo) */
static sn_u8 coll_player_hb1_rect(const SnPlayerState *p, sn_s16 sx, sn_s16 sy,
                                  sn_s8 l, sn_s8 t, sn_s8 r, sn_s8 b) {
    sn_s16 px;
    sn_s16 py;
    sn_s8 p1_l;
    sn_s8 p1_t;
    sn_s8 p1_r;
    sn_s8 p1_b;
    if (!sn_player_hb1_active(p)) {
        return 0u;
    }
    if ((p->attack_kind == SN_ATK_NONE || p->attack_kind == SN_ATK_INSTASHIELD || p->attack_kind == SN_ATK_ROLL) &&
        !(p->active_char == SN_CHAR_ID_KNUCKLES &&
          (p->knux_state == SN_KNUX_GLIDE || p->knux_state == SN_KNUX_GLIDE_SLIDE)) &&
        !(p->active_char == SN_CHAR_ID_TAILS && p->tails_fly_state != 0u &&
          p->tails_fly_timer > 0u && !p->underwater)) {
        return 0u;
    }
    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    p1_l = sn_player_hb1_l(p);
    p1_t = sn_player_hb1_t(p);
    p1_r = sn_player_hb1_r(p);
    p1_b = sn_player_hb1_b(p);
    return (sn_u8)((sn_s16)(px + p1_r) >= (sn_s16)(sx + l) &&
                   (sn_s16)(px + p1_l) <= (sn_s16)(sx + r) &&
                   (sn_s16)(py + p1_b) >= (sn_s16)(sy + t) &&
                   (sn_s16)(py + p1_t) <= (sn_s16)(sy + b));
}

/* Compact helper: radial pinball bumper impulse matching retail bumpers.c */
static sn_u8 coll_amy_hammer_rect(const SnPlayerState *p, sn_s16 sx, sn_s16 sy,
                                  sn_s8 l, sn_s8 t, sn_s8 r, sn_s8 b) {
    sn_s16 px;
    sn_s16 py;
    sn_s8 p1_l;
    sn_s8 p1_t;
    sn_s8 p1_r;
    sn_s8 p1_b;
    if (p->active_char != SN_CHAR_ID_AMY || !sn_player_hb1_active(p)) {
        return 0u;
    }
    if (p->attack_kind != SN_ATK_AMY_HAMMER1 && p->attack_kind != SN_ATK_AMY_HAMMER2 &&
        p->attack_kind != SN_ATK_AMY_AIR_HAMMER && p->attack_kind != SN_ATK_AMY_AIR_SWIRL) {
        return 0u;
    }
    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    p1_l = sn_player_hb1_l(p);
    p1_t = sn_player_hb1_t(p);
    p1_r = sn_player_hb1_r(p);
    p1_b = sn_player_hb1_b(p);
    return (sn_u8)((sn_s16)(px + p1_r) >= (sn_s16)(sx + l) &&
                   (sn_s16)(px + p1_l) <= (sn_s16)(sx + r) &&
                   (sn_s16)(py + p1_b) >= (sn_s16)(sy + t) &&
                   (sn_s16)(py + p1_t) <= (sn_s16)(sy + b));
}

/* 10-bit integer atan2 (0..1023, matching GBA ArcTan2(dx, dy) >> 6) using g_sn_sine_table.
 * Zero float, zero extra tables; used on bumper impact frames only. */
static sn_u16 sn_atan2_10bit(sn_s16 dy, sn_s16 dx) {
    sn_s32 adx = (dx < 0) ? (sn_s32)(-dx) : (sn_s32)dx;
    sn_s32 ady = (dy < 0) ? (sn_s32)(-dy) : (sn_s32)dy;
    sn_u16 lo = 0u;
    sn_u16 hi = 256u;
    sn_u16 ang;
    if (adx == 0L && ady == 0L) {
        return 0u;
    }
    while (lo < hi) {
        sn_u16 mid = (sn_u16)((lo + hi + 1u) >> 1);
        /* Compare tan(mid) = SIN(mid)/COS(mid) <= ady/adx  <=>  SIN(mid)*adx <= COS(mid)*ady */
        if ((sn_s32)SN_SIN(mid) * adx <= (sn_s32)SN_COS(mid) * ady) {
            lo = mid;
        } else {
            hi = (sn_u16)(mid - 1u);
        }
    }
    ang = lo;
    if (dx < 0) {
        ang = (sn_u16)(512u - ang);
    }
    if (dy < 0) {
        ang = (sn_u16)((1024u - ang) & 0x3FFu);
    }
    return ang;
}

static void apply_bumper_bounce(SnEntityWorld *w, SnPlayerState *p,
                                sn_s16 bx, sn_s16 by, sn_s16 px, sn_s16 py, sn_s16 spd) {
    sn_s16 vx;
    sn_s16 vy;
    (void)spd;
    /* SA1 bumpers.c:450-460: rot = atan2(py - by, px - bx); vx = COS(rot)/15; vy = SIN(rot)/15 */
    {
        sn_u16 rot = sn_atan2_10bit((sn_s16)(py - by), (sn_s16)(px - bx));
        vx = (sn_s16)(SN_COS(rot) / 15);
        vy = (sn_s16)(SN_SIN(rot) / 15);
        if (vx == 0) {
            vx = 8;
        }
    }
    p->qSpeedAirX = vx;
    p->qSpeedAirY = vy;
    p->qSpeedGround = vx;
    p->in_air = 1u;
    if (p->active_char == SN_CHAR_ID_TAILS && p->tails_fly_state != 0u) {
        p->tails_fly_state = 0u;
        p->tails_fly_timer = 0u;
        p->tails_turn_timer = 0u;
        p->rolling = 1u;
    } else if (p->active_char == SN_CHAR_ID_KNUCKLES && p->knux_state != SN_KNUX_NONE) {
        p->knux_state = SN_KNUX_NONE;
        p->knux_timer = 0u;
        p->rolling = 1u;
    } else if (p->active_char == SN_CHAR_ID_AMY) {
        p->amy_air_mode = SN_AMY_AIR_NONE;
        p->amy_step_stage = 0u;
    }
    p->jumping = 0u;
    p->on_platform = 0u;
    p->rolling = 1u;
    p->hurt_air = 0u;
    sn_player_add_score(p, 10u);
    sn_entities_spawn_particle(w, bx, by, OBJ_SPR_SHIELD, 8u);
    sn_sfx_play(SN_SFX_SPRING);
}

static int s16_range_overlap(sn_s16 a0, sn_s16 a1, sn_s16 b0, sn_s16 b1) {
    if (a0 > b1) return 0;
    if (a1 < b0) return 0;
    return 1;
}

/* SA1 Coll_Player_PlatformCrumbling with configurable hitbox (IA 104 SmallFallBlock, Z7 IA 21 PlatformThin) */
static sn_u8 coll_player_crumbling_hb(SnEntityWorld *w, SnPlayerState *p, sn_u16 idx,
                                      sn_s16 wx, sn_s16 wy,
                                      sn_s8 hb_l, sn_s8 hb_t, sn_s8 hb_r, sn_s8 hb_b) {
    sn_u8  ip = 0u;
    sn_u8  hit = 0u;

    if (p->dead_timer > 0u || p->ia_override) {
        return 0u;
    }
    if (p->on_platform == 1u && w->fall_block_stood == idx) {
        p->on_platform = 0u;
        w->fall_block_stood = 0xFFFFu;
        ip = 1u;
    }

    if (p->qSpeedAirY >= 0) {
        sn_s16 off_x = (sn_s16)(p->off_x ? p->off_x : 6);
        sn_s32 pqx = p->qWorldX;
        sn_s16 px_fl = (sn_s16)(pqx >> 8);
        sn_s16 px_cl = ((pqx & 0xFFL) != 0L) ? (sn_s16)(px_fl + 1) : px_fl;
        sn_s16 p_l = (sn_s16)(px_cl - off_x);
        sn_s16 p_r = (sn_s16)(px_fl + off_x);
        sn_s16 bx0 = (sn_s16)(wx + (sn_s16)hb_l);
        sn_s16 bx1 = (sn_s16)(wx + (sn_s16)hb_r);

        if (s16_range_overlap(bx0, bx1, p_l, p_r)) {
            sn_s16 off_y = (sn_s16)(p->off_y ? p->off_y : 14);
            sn_s32 pqy = p->qWorldY;
            sn_s16 py_fl = (sn_s16)(pqy >> 8);
            sn_s16 py_cl = ((pqy & 0xFFL) != 0L) ? (sn_s16)(py_fl + 1) : py_fl;
            sn_s16 p_t = (sn_s16)(py_cl - off_y);
            sn_s16 p_b = (sn_s16)(py_fl + off_y);
            sn_s16 by0 = (sn_s16)(wy + (sn_s16)hb_t);
            sn_s16 by1 = (sn_s16)(wy + (sn_s16)hb_b);

            if (s16_range_overlap(by0, by1, p_t, p_b)) {
                sn_s32 frac = pqy & 0xFFL;
                sn_s16 snap_y = (sn_s16)(by0 - off_y);
                sn_s32 new_qy = SN_Q((sn_s32)snap_y) + frac;

                p->on_platform = 1u;
                p->in_air = 0u;
                if (!ip) {
                    p->jumping = 0u;
                    p->spring_state = 0u;
                    p->rolling = 0u;
                    p->air_roll_lock = 0u;
                    p->hurt_air = 0u;
                    p->airdash_used = 0u;
                    p->enemy_chain = 0u;
                    p->off_x = 6;
                    p->off_y = 14;
                    p->qSpeedGround = p->qSpeedAirX;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                }
                w->fall_block_stood = idx;
                p->qSpeedAirY = 0;
                p->qWorldY = new_qy;
                hit = 1u;
            }
        }
    }

    if (hit) {
        return 1u;
    }
    if (ip && p->on_platform == 0u) {
        p->pushing = 0u;
        p->in_air = 1u;
    }
    return 0u;
}

static sn_u8 coll_player_small_fall_block(SnEntityWorld *w, SnPlayerState *p, sn_u16 idx,
                                          sn_s16 wx, sn_s16 wy) {
    return coll_player_crumbling_hb(w, p, idx, wx, wy, -8, -13, 8, 8);
}

/* SA1 Coll_Player_Platform (sa2-main collision_1.c:27-29, collision_2.c sub_800C934):
 * Uses two rects: rectPlayer (-ox,-oy,+ox,+oy) for top/bottom and
 * rectOffset (-(ox+5), 1-oy, +(ox+5), oy-1) for horizontal side push.
 * Returns bitmask: 1=stood on top, 2=hit bottom, 4=pushed left, 8=pushed right. */
static sn_u8 coll_player_platform(SnPlayerState *p, sn_s16 wx, sn_s16 wy,
                                  sn_s8 hb_l, sn_s8 hb_t, sn_s8 hb_r, sn_s8 hb_b) {
    sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
    sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
    sn_s16 ox_side = (sn_s16)(ox + 5);
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 sl = (sn_s16)(wx + hb_l);
    sn_s16 sr = (sn_s16)(wx + hb_r);
    sn_s16 st = (sn_s16)(wy + hb_t);
    sn_s16 sb = (sn_s16)(wy + hb_b);
    sn_s16 mid_y;
    sn_u8  grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);

    if (px + ox_side < sl || px - ox_side > sr || py + oy < st || py - oy > sb) {
        return 0u;
    }

    mid_y = (sn_s16)((st + sb) >> 1);
    {
        sn_s16 pen_l = (sn_s16)((px + ox_side) - sl);
        sn_s16 pen_r = (sn_s16)(sr - (px - ox_side));
        sn_s16 pen_x = (px < wx) ? pen_l : pen_r;
        if (!grav_inv) {
            sn_s16 pen_t = (sn_s16)((py + oy) - st);
            if (px + ox >= sl && px - ox <= sr && (py <= mid_y && p->qSpeedAirY >= 0) &&
                pen_t <= pen_x) {
                sn_s16 top_y = (sn_s16)(st - oy);
                p->qWorldY = (p->qWorldY & 0xFF) + SN_Q(top_y);
                p->qSpeedAirY = 0;
                if (p->in_air) {
                    p->qSpeedGround = p->qSpeedAirX;
                } else if (((p->rotation + 0x20u) & 0x40u) != 0u) {
                    p->qSpeedGround = 0;
                }
                p->on_platform = 1u;
                p->in_air = 0u;
                p->jumping = 0u;
                p->spring_state = 0u; /* SA1 sub_800C934 -> sub_8021BE0 resets charState on landing */
                p->rolling = 0u;
                p->air_roll_lock = 0u;
                p->hurt_air = 0u;
                return 1u;
            }
            if (px + ox >= sl && px - ox <= sr && py > mid_y && p->qSpeedAirY < 0) {
                sn_s16 bot_y = (sn_s16)(sb + oy);
                p->qWorldY = (p->qWorldY & 0xFF) + SN_Q(bot_y);
                p->qSpeedAirY = 0;
                return 2u;
            }
        } else {
            /* SA1 collision_2.c sub_800C934: inverted gravity stands on bottom (sb+oy) and bonks top (st-oy) */
            sn_s16 pen_b = (sn_s16)(sb - (py - oy));
            if (px + ox >= sl && px - ox <= sr && (py >= mid_y && p->qSpeedAirY >= 0) &&
                pen_b <= pen_x) {
                sn_s16 bot_y = (sn_s16)(sb + oy);
                p->qWorldY = (p->qWorldY & 0xFF) + SN_Q(bot_y);
                p->qSpeedAirY = 0;
                if (p->in_air) {
                    p->qSpeedGround = p->qSpeedAirX;
                } else if (((p->rotation + 0x20u) & 0x40u) != 0u) {
                    p->qSpeedGround = 0;
                }
                p->on_platform = 1u;
                p->in_air = 0u;
                p->jumping = 0u;
                p->spring_state = 0u; /* SA1 sub_800C934 -> sub_8021BE0 resets charState on landing */
                p->rolling = 0u;
                p->air_roll_lock = 0u;
                p->hurt_air = 0u;
                return 1u;
            }
            if (px + ox >= sl && px - ox <= sr && py < mid_y && p->qSpeedAirY < 0) {
                sn_s16 top_y = (sn_s16)(st - oy);
                p->qWorldY = (p->qWorldY & 0xFF) + SN_Q(top_y);
                p->qSpeedAirY = 0;
                return 2u;
            }
        }
    }

    /* SA1 collision__sub_800CBBC.inc: skip horizontal side push on wall quadrants,
     * push out to sl-ox_side (left) or sr+ox_side+1 (right), ignore retreat velocity,
     * and set MOVESTATE_20 (pushing) ONLY when moving into the object while grounded. */
    if ((((sn_u8)(p->rotation + 0x20u) & 0xC0u) >> 6) & 1u) {
        return 0u;
    }
    if (py + oy - 1 >= st && py - oy + 1 <= sb) {
        if (px < wx) {
            sn_s16 push_x = (sn_s16)(sl - ox_side);
            p->qWorldX = SN_Q(push_x);
            if (p->qSpeedAirX < 0) {
                return 0u;
            }
            if (p->in_air) {
                p->qSpeedAirX = 0;
            } else if (p->qSpeedAirX > 0) {
                p->pushing = 1u;
                p->rolling = 0u;
                p->facing_left = 0u;
                p->qSpeedGround = 0;
                p->qSpeedAirX = 0;
                p->off_x = 6;
                if (p->off_y != 14) {
                    sn_s8 cur_y = p->off_y ? p->off_y : 14;
                    p->qWorldY += grav_inv ? SN_Q(14 - (sn_s32)cur_y) : SN_Q((sn_s32)cur_y - 14);
                    p->off_y = 14;
                }
            }
            return 4u;
        } else {
            sn_s16 push_x = (sn_s16)(sr + ox_side + 1);
            p->qWorldX = SN_Q(push_x);
            if (p->qSpeedAirX > 0) {
                return 0u;
            }
            if (p->in_air) {
                p->qSpeedAirX = 0;
            } else if (p->qSpeedAirX < 0) {
                p->pushing = 1u;
                p->rolling = 0u;
                p->facing_left = 1u;
                p->qSpeedGround = 0;
                p->qSpeedAirX = 0;
                p->off_x = 6;
                if (p->off_y != 14) {
                    sn_s8 cur_y = p->off_y ? p->off_y : 14;
                    p->qWorldY += grav_inv ? SN_Q(14 - (sn_s32)cur_y) : SN_Q((sn_s32)cur_y - 14);
                    p->off_y = 14;
                }
            }
            return 8u;
        }
    }
    return 0u;
}

/* SA1 Coll_Player_Spring_Sideways (collision_3.c:760-831):
 * Uses rectB (-ox,-oy,+ox,+oy) for airborne top/bottom landing/bonk, and
 * rectA (-(ox+5), 1-oy, +(ox+5), oy-1) for left/right spring face trigger.
 * Returns bitmask: 1=stood on top, 2=hit bottom, 4=COLL_FLAG_20000 (left),
 * 8=COLL_FLAG_40000 (right), 0x20=pushing into face. */
static sn_u8 coll_player_spring_sideways(SnPlayerState *p, sn_s16 wx, sn_s16 wy,
                                         sn_s8 hb_l, sn_s8 hb_t, sn_s8 hb_r, sn_s8 hb_b) {
    sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
    sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
    sn_s16 ox_a = (sn_s16)(ox + 5);
    sn_s16 oy_a = (sn_s16)(oy - 1);
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 sl = (sn_s16)(wx + hb_l);
    sn_s16 sr = (sn_s16)(wx + hb_r);
    sn_s16 st = (sn_s16)(wy + hb_t);
    sn_s16 sb = (sn_s16)(wy + hb_b);
    sn_s16 mid_y = (sn_s16)((st + sb) >> 1);
    sn_u8  grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
    sn_u8  res = 0u;

    if (p->dead_timer > 0u) {
        return 0u;
    }

    if (p->in_air) {
        if (px + ox >= sl && px - ox <= sr && py + oy >= st && py - oy <= sb) {
            if (!grav_inv) {
                if (py <= mid_y && p->qSpeedAirY >= 0) {
                    sn_s16 top_y = (sn_s16)(st - oy);
                    p->qWorldY = (p->qWorldY & 0xFFL) + SN_Q(top_y);
                    p->qSpeedAirY = 0;
                    p->qSpeedGround = p->qSpeedAirX;
                    p->on_platform = 1u;
                    p->in_air = 0u;
                    p->jumping = 0u;
                    p->spring_state = 0u;
                    p->rolling = 0u;
                    p->air_roll_lock = 0u;
                    p->hurt_air = 0u;
                    return 1u;
                }
                if (py > mid_y && p->qSpeedAirY < 0) {
                    sn_s16 bot_y = (sn_s16)(sb + oy);
                    p->qWorldY = (p->qWorldY & 0xFFL) + SN_Q(bot_y);
                    p->qSpeedAirY = 0;
                    return 2u;
                }
            } else {
                if (py >= mid_y && p->qSpeedAirY >= 0) {
                    sn_s16 bot_y = (sn_s16)(sb + oy);
                    p->qWorldY = (p->qWorldY & 0xFFL) + SN_Q(bot_y);
                    p->qSpeedAirY = 0;
                    p->qSpeedGround = p->qSpeedAirX;
                    p->on_platform = 1u;
                    p->in_air = 0u;
                    p->jumping = 0u;
                    p->spring_state = 0u;
                    p->rolling = 0u;
                    p->air_roll_lock = 0u;
                    p->hurt_air = 0u;
                    return 1u;
                }
                if (py < mid_y && p->qSpeedAirY < 0) {
                    sn_s16 top_y = (sn_s16)(st - oy);
                    p->qWorldY = (p->qWorldY & 0xFFL) + SN_Q(top_y);
                    p->qSpeedAirY = 0;
                    return 2u;
                }
            }
        } else if (px + ox_a >= sl && px - ox_a <= sr && py + oy_a >= st && py - oy_a <= sb) {
            if (px <= wx) {
                if (p->qSpeedAirX >= 0) {
                    sn_s16 snap_l = (sn_s16)(sl - ox_a);
                    p->qSpeedAirX = 0;
                    p->qWorldX = SN_Q(snap_l);
                    res |= 4u;
                }
            } else if (p->qSpeedAirX <= 0) {
                sn_s16 snap_r = (sn_s16)(sr + ox_a + 1);
                p->qSpeedAirX = 0;
                p->qWorldX = SN_Q(snap_r);
                res |= 8u;
            }
        }
    }

    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    if (px + ox_a >= sl && px - ox_a <= sr && py + oy_a >= st && py - oy_a <= sb) {
        if (px <= wx) {
            if (p->qSpeedAirX >= 0) {
                res |= 4u;
                if (p->qSpeedAirX > 0) {
                    sn_s16 snap_l = (sn_s16)(sl - ox_a);
                    res |= 0x20u;
                    p->qWorldX = SN_Q(snap_l);
                }
            }
        } else {
            if (p->qSpeedAirX <= 0) {
                res |= 8u;
                if (p->qSpeedAirX < 0) {
                    sn_s16 snap_r = (sn_s16)(sr + ox_a + 1);
                    res |= 0x20u;
                    p->qWorldX = SN_Q(snap_r);
                }
            }
        }
    }
    return res;
}

/* Isolated Zone 3 (Casino Paradise) interactables dispatcher: keeps step_interactables compact & ngpcraft-safe */
static sn_u8 step_cpz_interactable(SnEntityWorld *w, SnPlayerState *p, sn_u16 idx,
                                   sn_u8 itype, sn_s16 ix, sn_s16 iy,
                                   sn_s16 px, sn_s16 py, sn_s16 dx, sn_s16 dy,
                                   sn_u8 on_screen, sn_u8 anim_tick) {
    const SnActDesc *act = w->act;
    sn_s16 min_x = (sn_s16)(p->cam_x - 32);
    sn_s16 max_x = (sn_s16)(p->cam_x + SN_VIRT_W + 32);
    sn_s16 min_y = (sn_s16)(p->cam_y - 32);
    sn_s16 max_y = (sn_s16)(p->cam_y + SN_VIRT_H + 32);

    switch (itype) {
        case SN_IA_RED_FLAG: {
            /* SA1 red_flag_and_pole.c (IA 42): vertical pole with grab, 14f spin, +/-Q(10.5) launch.
             * SA1 anim_0469 hitbox (-10, -24, 10, 2); d1!=0 X-flips and launches LEFT, d1==0 RIGHT. */
            sn_u8 d1 = (act->ia_d1[idx] != 0) ? 1u : 0u;
            if (on_screen && !(w->ride_kind == 13u && w->ride_ia_idx == idx)) {
                sn_entities_add_draw(w, ix, iy, OBJ_SPR_BOUNCY_BAR, d1);
            }
            if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air &&
                p->dead_timer == 0u && !p->in_air &&
                !(p->active_char == SN_CHAR_ID_TAILS && p->tails_fly_state != 0u) &&
                !(p->active_char == SN_CHAR_ID_KNUCKLES && p->knux_state != SN_KNUX_NONE)) {
                sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
                sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
                if (px + ox >= (sn_s16)(ix - 10) && px - ox <= (sn_s16)(ix + 10) &&
                    py + oy >= (sn_s16)(iy - 24) && py - oy <= (sn_s16)(iy + 2)) {
                    sn_u8 can_grab = 0u;
                    if (d1 != 0u) {
                        if (p->facing_left != 0u) {
                            if ((!p->rolling && p->qSpeedGround < -0x0300) ||
                                (p->rolling && p->qSpeedGround < -0x0540)) {
                                can_grab = 1u;
                            }
                        }
                    } else {
                        if (p->facing_left == 0u) {
                            if ((!p->rolling && p->qSpeedGround > 0x0300) ||
                                (p->rolling && p->qSpeedGround > 0x0540)) {
                                can_grab = 1u;
                            }
                        }
                    }
                    if (can_grab != 0u) {
                        w->ride_kind = 13u;
                        w->ride_ia_idx = idx;
                        w->ride_substate = d1;
                        w->ride_timer = 0u;
                        w->ride_ox = ix;
                        w->ride_oy = iy;
                        p->qWorldX = (d1 != 0u) ? SN_Q(ix + 15) : SN_Q(ix - 15);
                        p->ia_override = 1u;
                        p->hanging = 1u;
                        p->on_platform = 0u;
                        sn_player_clear_grinding(p);
                        sn_sfx_play(SN_SFX_SPRING);
                    }
                }
            }
            return 0u;
        }

        case SN_IA_BUMPER_HEX: {
            sn_s16 amp_x = (sn_s16)act->ia_d2[idx] * 4;
            sn_s16 cur_x = ix;
            if (amp_x > 8) {
                sn_s16 base_x = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8 + amp_x);
                cur_x = (sn_s16)(base_x + SN_MUL_S16_SHR8(amp_x, SN_SIN_24_8(anim_tick)));
            }
            if (cur_x >= min_x && cur_x <= max_x && iy >= min_y && iy <= max_y) {
                sn_entities_add_draw(w, cur_x, iy, OBJ_SPR_CPZ_BUMPER_HEX, 0u);
            }
            if (w->anim_ia_timer == 0u || w->anim_ia_idx != idx) {
                sn_s16 bdx = (sn_s16)(px - cur_x);
                if (bdx >= -20 && bdx <= 20 && dy >= -18 && dy <= 18) {
                    w->anim_ia_idx = idx;
                    w->anim_ia_timer = 8u;
                    apply_bumper_bounce(w, p, cur_x, iy, px, py, 0x0600);
                }
            }
            return 0u;
        }

        case SN_IA_BUMPER_ROUND_LIN: {
            /* SA1 bumpers.c:293-368 (IA 49): linear sine oscillation d2*8 (H) / d3*8 (V) */
            sn_u8  u2 = act->ia_d2[idx];
            sn_u8  u3 = act->ia_d3[idx];
            sn_s16 cur_x = ix;
            sn_s16 cur_y = iy;
            if (u2 > 0u || u3 > 0u) {
                if (u2 > u3) {
                    sn_s16 amp = (sn_s16)((sn_u16)u2 << 3);
                    if ((iy < min_y || iy > max_y) && (dy < -24 || dy > 24)) {
                        return 0u;
                    }
                    if ((sn_s16)(ix + amp) < min_x || (sn_s16)(ix - amp) > max_x) {
                        if ((sn_s16)(ix + amp + 24) < px || (sn_s16)(ix - amp - 24) > px) {
                            return 0u;
                        }
                    }
                    {
                        sn_u8 ph = (act->ia_d0[idx] < 0) ? 128u : 0u;
                        sn_u8 ang = (sn_u8)(w->stage_time + ph);
                        cur_x = (sn_s16)(ix + SN_MUL_S16_SHR8(amp, SN_SIN_24_8(ang)));
                    }
                } else {
                    sn_s16 amp = (sn_s16)((sn_u16)u3 << 3);
                    if ((ix < min_x || ix > max_x) && (dx < -24 || dx > 24)) {
                        return 0u;
                    }
                    if ((sn_s16)(iy + amp) < min_y || (sn_s16)(iy - amp) > max_y) {
                        if ((sn_s16)(iy + amp + 24) < py || (sn_s16)(iy - amp - 24) > py) {
                            return 0u;
                        }
                    }
                    {
                        sn_u8 ph = (act->ia_d1[idx] < 0) ? 128u : 0u;
                        sn_u8 ang = (sn_u8)(w->stage_time + ph);
                        cur_y = (sn_s16)(iy + SN_MUL_S16_SHR8(amp, SN_SIN_24_8(ang)));
                    }
                }
            }
            if (cur_x >= min_x && cur_x <= max_x && cur_y >= min_y && cur_y <= max_y) {
                sn_entities_add_draw(w, cur_x, cur_y, OBJ_SPR_CPZ_BUMPER_RND, 0u);
            }
            if (w->anim_ia_timer == 0u || w->anim_ia_idx != idx) {
                sn_s16 bdx = (sn_s16)(px - cur_x);
                sn_s16 bdy = (sn_s16)(py - cur_y);
                sn_s16 rx_lim = (sn_s16)(12 + (p->off_x ? p->off_x : 6));
                sn_s16 ry_lim = (sn_s16)(12 + (p->off_y ? p->off_y : 14));
                if (bdx >= (sn_s16)(-rx_lim) && bdx <= rx_lim && bdy >= (sn_s16)(-ry_lim) && bdy <= ry_lim) {
                    w->anim_ia_idx = idx;
                    w->anim_ia_timer = 8u;
                    apply_bumper_bounce(w, p, cur_x, cur_y, px, py, 0x0580);
                }
            }
            return 0u;
        }

        case SN_IA_BUMPER_ROUND_CIRC: {
            /* SA1 bumpers.c:494-551 (IA 50): radius max(d2,d3)*8, speed d1, 10-bit orbit (zero 32-bit C9H_mulls) */
            sn_u8  u2 = act->ia_d2[idx];
            sn_u8  u3 = act->ia_d3[idx];
            sn_u8  cw = (u2 > u3) ? 1u : 0u;
            sn_u8  rad8 = cw ? u2 : u3;
            sn_s16 rad_px = (sn_s16)((sn_u16)rad8 << 3);
            sn_s16 d1s;
            sn_u16 ph;
            sn_u16 t11;
            sn_u16 prod16;
            sn_u16 dir16;
            sn_u16 ang10;
            sn_s16 cur_x;
            sn_s16 cur_y;
            if ((sn_s16)(ix + rad_px) < min_x || (sn_s16)(ix - rad_px) > max_x ||
                (sn_s16)(iy + rad_px) < min_y || (sn_s16)(iy - rad_px) > max_y) {
                if ((sn_s16)(ix + rad_px + 24) < px || (sn_s16)(ix - rad_px - 24) > px ||
                    (sn_s16)(iy + rad_px + 24) < py || (sn_s16)(iy - rad_px - 24) > py) {
                    return 0u;
                }
            }
            d1s = (sn_s16)act->ia_d1[idx];
            ph = (sn_u16)(((sn_u16)(sn_u8)act->ia_d0[idx] & 7u) << 8);
            t11 = (sn_u16)(w->stage_time & 0x7FFUL);
            prod16 = (sn_u16)((sn_u16)d1s * t11);
            dir16 = cw ? prod16 : (sn_u16)(0u - prod16);
            ang10 = (sn_u16)(((dir16 + ph) & 0x7FFu) >> 1);
            cur_x = (sn_s16)(ix + (SN_MUL_S16_SHR8(SN_SIN(ang10), (sn_s16)rad8) >> 3));
            cur_y = (sn_s16)(iy + (SN_MUL_S16_SHR8(SN_COS(ang10), (sn_s16)rad8) >> 3));
            if (cur_x >= min_x && cur_x <= max_x && cur_y >= min_y && cur_y <= max_y) {
                sn_entities_add_draw(w, cur_x, cur_y, OBJ_SPR_CPZ_BUMPER_RND, 0u);
            }
            if (w->anim_ia_timer == 0u || w->anim_ia_idx != idx) {
                sn_s16 bdx = (sn_s16)(px - cur_x);
                sn_s16 bdy = (sn_s16)(py - cur_y);
                sn_s16 rx_lim = (sn_s16)(12 + (p->off_x ? p->off_x : 6));
                sn_s16 ry_lim = (sn_s16)(12 + (p->off_y ? p->off_y : 14));
                if (bdx >= (sn_s16)(-rx_lim) && bdx <= rx_lim && bdy >= (sn_s16)(-ry_lim) && bdy <= ry_lim) {
                    w->anim_ia_idx = idx;
                    w->anim_ia_timer = 8u;
                    apply_bumper_bounce(w, p, cur_x, cur_y, px, py, 0x0580);
                }
            }
            return 0u;
        }

        case SN_IA_BUMPER_TRI_H: {
            /* SA1 bumpers.c BumperCheckCollAndPosC1 (IA 51): d0==0 sets Y_FLIP; anim_0476 hb (-20,-4,20,8) */
            sn_u8  yflip = (act->ia_d0[idx] == 0) ? 0x02u : 0u;
            sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
            sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
            sn_s16 ht = yflip ? -8 : -4;
            sn_s16 hb = yflip ? 4 : 8;
            if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_CPZ_BUMPER_TH, yflip);
            if (!p->ia_override && (w->anim_ia_timer == 0u || w->anim_ia_idx != idx) &&
                px + ox >= (sn_s16)(ix - 20) && px - ox <= (sn_s16)(ix + 20) &&
                py + oy >= (sn_s16)(iy + ht) && py - oy <= (sn_s16)(iy + hb)) {
                w->anim_ia_idx = idx;
                w->anim_ia_timer = 8u;
                if (yflip) {
                    if (dy < 0) {
                        p->qSpeedAirY = -0x0666;
                    } else if (dx > 0) {
                        p->qSpeedAirX = 0x0297;
                        p->qSpeedAirY = 0x05D9;
                    } else {
                        p->qSpeedAirX = -0x0297;
                        p->qSpeedAirY = 0x05D9;
                    }
                } else {
                    if (dy < 0 || (dx > 0 && dx > (sn_s16)(dy * 7)) || (dx < 0 && -dx > (sn_s16)(dy * 9))) {
                        p->qSpeedAirX = (dx > 0) ? 0x0297 : -0x0297;
                        p->qSpeedAirY = -0x05D9;
                    } else {
                        p->qSpeedAirY = 0x0666;
                    }
                }
                p->qSpeedGround = p->qSpeedAirX;
                p->in_air = 1u;
                p->jumping = 0u;
                p->on_platform = 0u;
                p->rolling = 1u;
                p->hurt_air = 0u;
                set_shift_offsets(p, 6, 9);
                sn_player_add_score(p, 10u);
                sn_sfx_play(SN_SFX_SPRING);
            }
            return 0u;
        }

        case SN_IA_BUMPER_TRI_V: {
            /* SA1 bumpers.c BumperCheckCollAndPosC2 (IA 52): d0==0 sets X_FLIP; anim_0477 hb (-8,-18,4,18) */
            sn_u8  xflip = (act->ia_d0[idx] == 0) ? 0x01u : 0u;
            sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
            sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
            sn_s16 hl = xflip ? -4 : -8;
            sn_s16 hr = xflip ? 8 : 4;
            if (on_screen) sn_entities_add_draw(w, ix, iy, OBJ_SPR_CPZ_BUMPER_TV, xflip);
            if (!p->ia_override && (w->anim_ia_timer == 0u || w->anim_ia_idx != idx) &&
                px + ox >= (sn_s16)(ix + hl) && px - ox <= (sn_s16)(ix + hr) &&
                py + oy >= (sn_s16)(iy - 18) && py - oy <= (sn_s16)(iy + 18)) {
                w->anim_ia_idx = idx;
                w->anim_ia_timer = 8u;
                if (xflip) {
                    if (dx >= 0) {
                        p->qSpeedAirX = 0x0666;
                    } else if (dy < 0) {
                        p->qSpeedAirX = -0x05D9;
                        p->qSpeedAirY = -0x0297;
                    } else {
                        p->qSpeedAirX = -0x05D9;
                        p->qSpeedAirY = 0x0297;
                    }
                } else {
                    if (dx < 0) {
                        p->qSpeedAirX = -0x0666;
                    } else if (dy < 0) {
                        p->qSpeedAirX = 0x05D9;
                        p->qSpeedAirY = -0x0297;
                    } else {
                        p->qSpeedAirX = 0x05D9;
                        p->qSpeedAirY = 0x0297;
                    }
                }
                p->qSpeedGround = p->qSpeedAirX;
                p->in_air = 1u;
                p->jumping = 0u;
                p->on_platform = 0u;
                p->rolling = 1u;
                p->hurt_air = 0u;
                set_shift_offsets(p, 6, 9);
                sn_player_add_score(p, 10u);
                sn_sfx_play(SN_SFX_SPRING);
            }
            return 0u;
        }

        case SN_IA_BUMPER_TRI_BIG: {
            /* SA1 bumpers.c BumperCheckCollAndPosC3 (IA 53): d0==0 X_FLIP, d1==0 Y_FLIP;
             * anim_0475 hb (9,-39,39,-9) flipped + diagonal half-plane check, +/-Q(4.6875) bounce. */
            sn_u8  hflip = (act->ia_d0[idx] == 0) ? 0x01u : 0u;
            sn_u8  vflip = (act->ia_d1[idx] == 0) ? 0x02u : 0u;
            sn_u8  flip = (sn_u8)(hflip | vflip);
            sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
            sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
            sn_s16 hl = hflip ? -39 : 9;
            sn_s16 hr = hflip ? -9 : 39;
            sn_s16 ht = vflip ? 9 : -39;
            sn_s16 hb = vflip ? 39 : -9;
            if (on_screen) {
                sn_entities_add_draw(
                    w,
                    (sn_s16)(ix + (hflip ? -22 : 22)),
                    (sn_s16)(iy + (vflip ? 22 : -22)),
                    OBJ_SPR_CPZ_BUMPER_TB,
                    flip
                );
            }
            if (!p->ia_override && (w->anim_ia_timer == 0u || w->anim_ia_idx != idx) &&
                px + ox >= (sn_s16)(ix + hl) && px - ox <= (sn_s16)(ix + hr) &&
                py + oy >= (sn_s16)(iy + ht) && py - oy <= (sn_s16)(iy + hb)) {
                sn_u8 diag_ok = 0u;
                if (vflip) {
                    if (hflip) {
                        diag_ok = (sn_u8)(dy < (sn_s16)(65 + dx));
                    } else {
                        diag_ok = (sn_u8)(dy < (sn_s16)(65 - dx));
                    }
                } else {
                    if (hflip) {
                        diag_ok = (sn_u8)(dy > (sn_s16)(-dx - 60));
                    } else {
                        diag_ok = (sn_u8)(dy > (sn_s16)(dx - 60));
                    }
                }
                if (diag_ok != 0u) {
                    w->anim_ia_idx = idx;
                    w->anim_ia_timer = 8u;
                    p->qSpeedAirX = hflip ? -0x04B0 : 0x04B0;
                    p->qSpeedAirY = vflip ? 0x04B0 : -0x04B0;
                    p->qSpeedGround = p->qSpeedAirX;
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->on_platform = 0u;
                    p->rolling = 1u;
                    p->hurt_air = 0u;
                    set_shift_offsets(p, 6, 9);
                    sn_player_add_score(p, 10u);
                    sn_entities_spawn_particle(w, ix, iy, OBJ_SPR_SHIELD, 8u);
                    sn_sfx_play(SN_SFX_SPRING);
                }
            }
            return 0u;
        }

        case SN_IA_FLIPPER: {
            /* SA1 flippers.c (IA 54): pivot at (ix,iy), d0==0 sets X_FLIP.
             * NGPC OBJ_SPR_CPZ_FLIPPER is 32x16 centered [-16..15] with pivot pin at (-11,-3),
             * so drawing at (ix +/- 11, iy + 3) places pivot at (ix,iy) and tip at rel_x = +26.
             * Tight rel_x in [-8..28] matches the real orange tip while 3/2 launch scaling keeps SA1 jump height. */
            sn_u8  flip = (act->ia_d0[idx] == 0) ? 1u : 0u;
            if (on_screen) {
                sn_u8  up = (sn_u8)(w->anim_ia_timer > 0u && w->anim_ia_idx == idx);
                sn_s16 draw_x = flip ? (sn_s16)(ix - 11) : (sn_s16)(ix + 11);
                sn_s16 draw_y = up ? (sn_s16)(iy - 1) : (sn_s16)(iy + 3);
                sn_entities_add_draw(w, draw_x, draw_y, up ? OBJ_SPR_CPZ_FLIPPER_UP : OBJ_SPR_CPZ_FLIPPER, flip);
            }
            if (dx >= -28 && dx <= 28 && dy >= -22 && dy < 19 &&
                !p->ia_override && w->ride_kind == 0u && w->ride_cooldown == 0u &&
                !p->hurt_air && p->dead_timer == 0u && (!p->in_air || p->qSpeedAirY >= 0)) {
                sn_s16 rel_x = flip ? (sn_s16)(ix - px) : (sn_s16)(px - ix);
                if (rel_x >= -8 && rel_x <= 28) {
                    sn_s16 surf_y = (sn_s16)(iy + (rel_x >> 1) - 17);
                    if (py >= (sn_s16)(surf_y - 4)) {
                        sn_u8 jmask = p->control_swap ? SN_IN_A : SN_IN_B;
                        sn_u8 amask = p->control_swap ? SN_IN_B : SN_IN_A;
                        if (p->last_pad_pressed & (jmask | amask)) {
                            sn_s16 eff_x = (rel_x > 0) ? (sn_s16)(rel_x + (rel_x >> 1)) : rel_x;
                            sn_s16 lvx = (sn_s16)(eff_x << 5);
                            sn_s16 lvy = (sn_s16)(-0x07C0 - (eff_x << 4));
                            if (flip) lvx = (sn_s16)(-lvx);
                            w->anim_ia_idx = idx;
                            w->anim_ia_timer = 8u;
                            w->ride_cooldown = 8u;
                            p->qSpeedAirX = lvx;
                            p->qSpeedGround = lvx;
                            p->qSpeedAirY = lvy;
                            p->in_air = 1u;
                            p->jumping = 0u;
                            p->on_platform = 0u;
                            p->rolling = 1u;
                            set_shift_offsets(p, 6, 9);
                            sn_sfx_play(SN_SFX_SPRING);
                        } else {
                            w->ride_kind = 14u;
                            w->ride_ia_idx = idx;
                            w->ride_ox = ix;
                            w->ride_oy = iy;
                            w->ride_substate = flip;
                            p->ia_override = 1u;
                            p->qWorldY = SN_Q(surf_y) + 1;
                            p->qSpeedAirY = 0;
                            p->qSpeedAirX = flip ? -0x0050 : 0x0050;
                            p->qSpeedGround = p->qSpeedAirX;
                            p->in_air = 0u;
                            p->on_platform = 1u;
                            p->rolling = 1u;
                            p->rotation = 0u;
                            p->ground_mode = 0u;
                            set_shift_offsets(p, 6, 9);
                        }
                        return 0u;
                    }
                }
            }
            return 0u;
        }

        case SN_IA_FLIPPER_VERT: {
            /* SA1 flippers.c Task_Flipper_Vertical (IA 56): vertical hanging flipper
             * (SA1_ANIM_FLIPPER v2 idle / v3 side kick, hitbox [-8, -8, 9, 40]).
             * Airborne or standing on top: solid top platform; grounded below pivot:
             * kicks Sonic horizontally at -Q(10) (from left) or +Q(10) (from right). */
            sn_u8 kicked = (sn_u8)(w->anim_ia_timer > 0u && w->anim_ia_idx == idx);
            if (on_screen) {
                if (kicked) {
                    sn_u8 kfl = w->anim_ia_flip;
                    sn_s16 kx = kfl ? (sn_s16)(ix - 8) : (sn_s16)(ix + 8);
                    sn_entities_add_draw(w, kx, (sn_s16)(iy + 14), OBJ_SPR_CPZ_FLIPPER_V_KICK, kfl);
                } else {
                    sn_entities_add_draw(w, ix, (sn_s16)(iy + 16), OBJ_SPR_CPZ_FLIPPER_V, 0u);
                }
            }
            if (!kicked && !p->ia_override && p->dead_timer == 0u) {
                if (p->in_air || (p->on_platform == 1u && py <= iy)) {
                    if (coll_player_platform(p, ix, iy, -8, -8, 9, 40) & 1u) {
                        return 1u;
                    }
                } else if (!p->hurt_air && py > iy) {
                    sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
                    sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
                    if (py + oy >= (sn_s16)(iy - 8) && py - oy <= (sn_s16)(iy + 40)) {
                        if (px < ix) {
                            if (px + ox >= (sn_s16)(ix - 14) && px - ox <= (sn_s16)(ix + 3)) {
                                p->facing_left = 1u;
                                p->qSpeedAirX = -0x0A00;
                                p->qSpeedGround = -0x0A00;
                                w->anim_ia_idx = idx;
                                w->anim_ia_timer = 8u;
                                w->anim_ia_flip = 1u;
                                sn_sfx_play(SN_SFX_SPRING);
                            }
                        } else {
                            if (px + ox >= (sn_s16)(ix - 1) && px - ox <= (sn_s16)(ix + 16)) {
                                p->facing_left = 0u;
                                p->qSpeedAirX = 0x0A00;
                                p->qSpeedGround = 0x0A00;
                                w->anim_ia_idx = idx;
                                w->anim_ia_timer = 8u;
                                w->anim_ia_flip = 0u;
                                sn_sfx_play(SN_SFX_SPRING);
                            }
                        }
                    }
                }
            }
            return 0u;
        }

        case SN_IA_FLIPPER_BLUE: {
            /* SA1 flipper_small_blue.c:111-161 (IA 73): -Q(12.5625) vertical launch chained via ride_kind=10 */
            sn_u8 bflip = (act->ia_d2[idx] != 0u) ? 1u : 0u;
            sn_u8 node_ord = (sn_u8)act->ia_d1[idx];
            if (on_screen) {
                sn_entities_add_draw(w, (sn_s16)(ix + (bflip ? -6 : 6)), (sn_s16)(iy + 10), OBJ_SPR_CPZ_FLIPPER_BLU, bflip);
            }
            if (!p->hurt_air && p->dead_timer == 0u &&
                ((w->ride_kind == 10u && w->ride_ia_idx != idx && w->ride_node_order < node_ord) ||
                 (w->ride_kind == 0u && w->ride_cooldown == 0u && (!p->in_air || p->qSpeedAirY >= 0))) &&
                dx >= -18 && dx <= 18 && dy >= -20 && dy <= 14) {
                sn_s16 max_f = (act->ia_d0[idx] > 0) ? (sn_s16)act->ia_d0[idx] : 80;
                w->ride_kind = 10u;
                w->ride_substate = 3u;
                w->ride_ia_idx = idx;
                w->ride_node_order = node_ord;
                w->ride_ox = px;
                w->ride_oy = py;
                w->ride_qacc = max_f;
                w->ride_timer = 0u;
                p->qSpeedAirX = 0;
                p->qSpeedGround = 0;
                p->qSpeedAirY = -0x0C90;
                p->ia_override = 1u;
                p->in_air = 1u;
                p->jumping = 0u;
                p->on_platform = 0u;
                p->rolling = 1u;
                sn_player_clear_grinding(p);
                sn_sfx_play(SN_SFX_SPRING);
            }
            return 0u;
        }

        case SN_IA_PLATFORM_SQUARE: {
            sn_u8  u2 = act->ia_d2[idx];
            sn_u8  u3 = act->ia_d3[idx];
            sn_s16 amp_x = (u2 >= 4u) ? (sn_s16)(u2 * 4) : 0;
            sn_s16 amp_y = (u3 >= 4u) ? (sn_s16)(u3 * 4) : 0;
            sn_u8  pa = (sn_u8)(anim_tick - 1u);
            sn_s16 ox = (amp_x > 0) ? SN_MUL_S16_SHR8(amp_x, SN_SIN_24_8(anim_tick)) : 0;
            sn_s16 oy = (amp_y > 0) ? SN_MUL_S16_SHR8(amp_y, SN_SIN_24_8(anim_tick)) : 0;
            sn_s16 pox = (amp_x > 0) ? SN_MUL_S16_SHR8(amp_x, SN_SIN_24_8(pa)) : 0;
            sn_s16 poy = (amp_y > 0) ? SN_MUL_S16_SHR8(amp_y, SN_SIN_24_8(pa)) : 0;
            sn_s16 cx = (sn_s16)(ix + ox);
            sn_s16 cy = (sn_s16)(iy + oy);
            if (act->zone_id == SN_ZONE_AIZ) {
                sn_u8 is_h = (((u2 > u3) ? act->ia_d1[idx] : act->ia_d0[idx]) != 0) ? 1u : 0u;
                /* Visual-only draw Y alignment: scaled LONG_H (-8) / LONG_V (-20) aligned to physics feet surface (-13 / -36) */
                sn_s16 draw_y = is_h ? (sn_s16)(cy - 5) : (sn_s16)(cy - 16);
                if (cx >= min_x && cx <= max_x && draw_y >= min_y && draw_y <= max_y) {
                    sn_entities_add_draw(w, cx, draw_y, is_h ? OBJ_SPR_AIZ_PLAT_LONG_H : OBJ_SPR_AIZ_PLAT_LONG_V, 0u);
                }
                return stand_on_cpz_plat(p, px, py, cx, cy, (sn_s16)(ix + pox), (sn_s16)(iy + poy),
                                         is_h ? 40 : 16, is_h ? 28 : 51);
            }
            {
                sn_u8 sq_spr;
                sn_s16 draw_y;
                if (act->zone_id == SN_ZONE_Z6) {
                    sq_spr = (act->act_index == SN_ACT_Z6_1) ? OBJ_SPR_Z6_PLAT_SQ_A1 : OBJ_SPR_Z6_PLAT_SQ_A2;
                    draw_y = (sn_s16)(cy + 3);
                } else if (act->zone_id == SN_ZONE_IMZ) {
                    sq_spr = OBJ_SPR_IMZ_PLAT_SQ;
                    draw_y = (sn_s16)(cy + 3);
                } else {
                    sq_spr = OBJ_SPR_CPZ_PLAT_SQ;
                    draw_y = (sn_s16)(cy + 7);
                }
                if (cx >= min_x && cx <= max_x && draw_y >= min_y && draw_y <= max_y) {
                    sn_entities_add_draw(w, cx, draw_y, sq_spr, 0u);
                }
            }
            return stand_on_cpz_plat(p, px, py, cx, cy, (sn_s16)(ix + pox), (sn_s16)(iy + poy), 22, 24);
        }

        case SN_IA_PLATFORM_SPIKED: {
            sn_u8  u2 = act->ia_d2[idx];
            sn_s16 amp_x = (u2 >= 4u) ? (sn_s16)(u2 * 4) : 0;
            sn_u8  pa = (sn_u8)(anim_tick - 1u);
            sn_s16 ox = (amp_x > 0) ? SN_MUL_S16_SHR8(amp_x, SN_SIN_24_8(anim_tick)) : 0;
            sn_s16 pox = (amp_x > 0) ? SN_MUL_S16_SHR8(amp_x, SN_SIN_24_8(pa)) : 0;
            sn_s16 cx = (sn_s16)(ix + ox);
            if (cx >= min_x && cx <= max_x && iy >= min_y && iy <= max_y) {
                sn_u8 spk_spr;
                if (act->zone_id == SN_ZONE_AIZ) {
                    spk_spr = (act->ia_d0[idx] == 0) ? OBJ_SPR_AIZ_PLAT_SPK_UP : OBJ_SPR_AIZ_PLAT_SPK_DN;
                } else {
                    spk_spr = OBJ_SPR_CPZ_PLAT_SPK;
                }
                sn_entities_add_draw(w, cx, iy, spk_spr, 0u);
            }
            if (stand_on_cpz_plat(p, px, py, cx, iy, (sn_s16)(ix + pox), iy, 18, 22)) {
                return 1u;
            }
            if ((sn_s16)(px - cx) >= -14 && (sn_s16)(px - cx) <= 14 && dy > 2 && dy <= 22) {
                sn_entities_hurt_player(w, p, cx);
            }
            return 0u;
        }

        case SN_IA_BARREL_MINI: {
            sn_s16 oy = SN_MUL_S16_SHR8(16, SN_SIN_24_8((sn_u8)(anim_tick << 1)));
            sn_s16 poy = SN_MUL_S16_SHR8(16, SN_SIN_24_8((sn_u8)((anim_tick - 1u) << 1)));
            sn_s16 cy = (sn_s16)(iy + oy);
            if (on_screen) sn_entities_add_draw(w, ix, cy, OBJ_SPR_CPZ_BARREL, 0u);
            return stand_on_cpz_plat(p, px, py, ix, cy, ix, (sn_s16)(iy + poy), 18, 22);
        }

        case SN_IA_SEGA_LETTER: {
            /* SA1 sega_sonic_letters.c (IA 58): timed disappearing solid blocks (hitbox -12,-11,13,12),
             * period = {500, 400, 300} from (d1 & 3), phase offset d2. Zero 32-bit div via sega_tick (mod 6000). */
            static const sn_u16 k_sega_period[3] = { 500u, 400u, 300u };
            static const sn_u16 k_sega_solid_end[3] = { 331u, 281u, 231u };
            sn_u8  dur = (sn_u8)((sn_u8)act->ia_d1[idx] & 3u);
            sn_u16 period;
            sn_u16 solid_end;
            sn_u16 dly = (sn_u16)act->ia_d2[idx];
            sn_u16 r1 = w->sega_tick;
            sn_u8  solid;
            if (dur > 2u) {
                dur = 2u;
            }
            period = k_sega_period[dur];
            solid_end = k_sega_solid_end[dur];
            r1 = (r1 >= dly) ? (sn_u16)(r1 - dly) : (sn_u16)(r1 + 6000u - dly);
            if (r1 >= 3000u) r1 = (sn_u16)(r1 - 3000u);
            if (r1 >= 1500u) r1 = (sn_u16)(r1 - 1500u);
            while (r1 >= period) {
                r1 = (sn_u16)(r1 - period);
            }
            solid = (sn_u8)(r1 < solid_end);
            if (solid != 0u) {
                if (on_screen) {
                    /* Steady draw while solid; gentle 8-frame blink only in final 24 frames before vanish */
                    if (r1 < (sn_u16)(solid_end - 24u) || ((r1 & 4u) == 0u)) {
                        sn_entities_add_draw(w, ix, iy, OBJ_SPR_SHIELD, 0u);
                    }
                }
                if (!p->ia_override && r1 != 0u) {
                    sn_u8 hit = coll_player_platform(p, ix, iy, -12, -11, 13, 12);
                    if ((hit & 1u) != 0u) {
                        p->rotation = 0u;
                        p->ground_mode = 0u;
                        return 1u;
                    }
                }
            }
            return 0u;
        }

        case SN_IA_PARTY_BALLOON: {
            /* Retail party_balloon.c (IA 59): pop for high bounce & +100 pts */
            sn_u32 ibyte = (sn_u32)(idx >> 3);
            if (ibyte < (sn_u32)SN_BITS_IA_BYTES) {
                sn_u8 mask = (sn_u8)(1u << (idx & 7u));
                if ((w->checkpoint_hit[ibyte] & mask) == 0u) {
                    if (on_screen) {
                        sn_u8 col = (sn_u8)act->ia_d0[idx];
                        sn_u8 bspr;
                        while (col >= 3u) {
                            col = (sn_u8)(col - 3u);
                        }
                        bspr = (col == 1u) ? OBJ_SPR_CPZ_BALLOON_B
                             : ((col == 2u) ? OBJ_SPR_CPZ_BALLOON_Y : OBJ_SPR_CPZ_BALLOON_R);
                        sn_entities_add_draw(w, ix, iy, bspr, 0u);
                    }
                    if (dx >= -14 && dx <= 14 && dy >= -18 && dy <= 18) {
                        w->checkpoint_hit[ibyte] |= mask;
                        p->qSpeedAirY = -0x0680;
                        p->in_air = 1u; p->jumping = 0u; p->on_platform = 0u; p->rolling = 1u;
                        sn_player_add_score(p, 100u);
                        sn_entities_spawn_particle(w, ix, iy, OBJ_SPR_EXPLOSION, 12u);
                        sn_sfx_play(SN_SFX_POP);
                    }
                }
            }
            return 0u;
        }

        case SN_IA_SHIP_SWING: {
            /* Retail ship_swing.c (IA 60, aid 490/491): pendulum pirate ship platform */
            sn_u16 mod_res;
            sn_s16 r3;
            sn_s16 sin_res;
            sn_u16 theta;
            sn_s32 dir_x;
            sn_s32 dir_y;
            sn_s32 dt_x;
            sn_s32 dt_y;
            sn_s16 cx;
            sn_s16 cy;
            sn_u8 hit = 0u;
            if ((sn_s16)(ix + 112) < min_x || (sn_s16)(ix - 112) > max_x ||
                (sn_s16)(iy + 112) < min_y || (sn_s16)(iy - 32) > max_y) {
                if (dx < -136 || dx > 136 || dy < -48 || dy > 136) {
                    return 0u;
                }
            }
            mod_res = (sn_u16)((w->stage_time << 1) & 0x1FFUL);
            if (mod_res > 0x100u) {
                mod_res = (sn_u16)(0x200u - mod_res);
                r3 = (sn_s16)(SN_SIN((sn_u16)((mod_res << 1) & 0x3FFu)) >> 8);
            } else {
                r3 = (sn_s16)(-(SN_SIN((sn_u16)((mod_res << 1) & 0x3FFu)) >> 8));
            }
            sin_res = SN_SIN((sn_u16)((((mod_res - 0x7Eu) & 0x1FFu) << 1) & 0x3FFu));
            theta = (sn_u16)((((sn_u16)(sin_res >> 7)) & 0x1FFu) << 1);
            dir_x = (sn_s32)SN_SIN((sn_u16)(theta & 0x3FFu));
            dir_y = (sn_s32)SN_COS((sn_u16)(theta & 0x3FFu)) + (sn_s32)r3;
            dt_x = ((dir_x * 11L) / 10L) * 5L;
            dt_y = ((dir_y * 11L) / 10L) * 5L;
            cx = (sn_s16)(ix + (sn_s16)(dt_x >> 10));
            cy = (sn_s16)(iy + (sn_s16)(dt_y >> 10));
            if (cx >= min_x && cx <= max_x && cy >= min_y && cy <= max_y) {
                sn_entities_add_draw(w, cx, cy, OBJ_SPR_CPZ_SHIP, 0u);
            }
            if (p->dead_timer == 0u && !p->ia_override) {
                if (p->qWorldY < SN_Q((sn_s32)iy - 4L)) {
                    if (sn_entities_coll_crumbling_boss(p, ix, iy, -10, -10, 10, 10, 0u)) {
                        p->on_platform = 1u;
                        hit = 1u;
                    }
                }
                if (sn_entities_coll_crumbling_boss(p, cx, cy, -36, 0, 36, 13, 0u)) {
                    p->on_platform = 1u;
                    hit = 1u;
                }
            }
            return hit;
        }

        case SN_IA_BOWL: {
            /* ref: sa2-main (unverified) bowl.c (IA 62): spinning teacup descends 108 px and drains Sonic smoothly */
            SnPlatState *pl = (w->plat_active > 0u) ? find_active_plat(w, idx) : (SnPlatState *)0;
            if (w->ride_kind == 11u && w->ride_ia_idx == idx) {
                return 0u;
            }
            if (pl && pl->state == 2u) {
                sn_s16 by = (sn_s16)(iy + 108);
                if (ix >= min_x && ix <= max_x && by >= min_y && by <= max_y) {
                    sn_entities_add_draw(w, ix, by,
                        (act->zone_id == SN_ZONE_AIZ) ? OBJ_SPR_AIZ_BOWL_0 : OBJ_SPR_CPZ_BOWL, 0u);
                }
                return 0u;
            }
            if (on_screen) {
                sn_entities_add_draw(w, ix, iy,
                    (act->zone_id == SN_ZONE_AIZ) ? OBJ_SPR_AIZ_BOWL_0 : OBJ_SPR_CPZ_BOWL, 0u);
            }
            if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air &&
                dx >= -24 && dx <= 24 && dy >= -18 && dy <= 14) {
                sn_s16 ang0 = (sn_s16)(64 - (dx * 2));
                if (ang0 < 0) ang0 = 0;
                if (ang0 > 128) ang0 = 128;
                w->ride_kind = 11u;
                w->ride_ia_idx = idx;
                w->ride_substate = 0u;
                w->ride_ox = ix;
                w->ride_oy = iy;
                w->ride_tx = ang0;
                w->ride_qvel = 0;
                w->ride_qacc = 0x0180;
                w->ride_timer = 0u;
                p->ia_override = 1u;
                p->in_air = 1u;
                p->rolling = 1u;
                p->air_roll_lock = 1u;
                p->jumping = 0u;
                p->on_platform = 0u;
                sn_player_clear_grinding(p);
                sn_sfx_play(SN_SFX_BOOSTER);
            }
            return 0u;
        }

        case SN_IA_PANEL_GATE_V: {
            /* SA1 panel_gate.c:290-340 (IA 63): one-way vertical casino gate (check air X too) */
            sn_u8 flip = (sn_u8)(act->ia_d0[idx] != 0);
            sn_s16 cur_vx = p->in_air ? p->qSpeedAirX : p->qSpeedGround;
            if (on_screen) sn_entities_add_draw(w, ix, (sn_s16)(iy + 16), OBJ_SPR_CPZ_GATE_V, flip);
            if (dx >= -10 && dx <= 10 && dy >= -22 && dy <= 22) {
                if (!flip && cur_vx < 0 && dx > 0) {
                    p->qWorldX = SN_Q(ix + 10); p->qSpeedGround = 0; p->qSpeedAirX = 0;
                } else if (flip && cur_vx > 0 && dx < 0) {
                    p->qWorldX = SN_Q(ix - 10); p->qSpeedGround = 0; p->qSpeedAirX = 0;
                }
            }
            return 0u;
        }

        case SN_IA_PANEL_GATE_H: {
            /* SA1 panel_gate.c:356-395 (IA 64): one-way horizontal gate (d0!=0 blocks upward) */
            sn_u8 flip = (sn_u8)(act->ia_d0[idx] != 0);
            if (on_screen) sn_entities_add_draw(w, (sn_s16)(ix + 16), iy, OBJ_SPR_CPZ_GATE_H, flip ? 0x02u : 0u);
            if (!flip) {
                return stand_on_cpz_plat(p, px, py, ix, iy, ix, iy, 20, 16);
            }
            if (p->qSpeedAirY < 0 && dx >= -20 && dx <= 20 && dy >= 0 && dy <= 28) {
                p->qWorldY = SN_Q(iy + 28);
                p->qSpeedAirY = 0;
            }
            return 0u;
        }

        case SN_IA_MARBLE_TRACK_ENT: {
            /* SA1 marble_track.c:96-175 (IA 67, aid 488 hb -18,-40,18,16): solid entrance pipe;
             * top landing (Coll_Player_Platform & 0x8) enters marble drop, sides act as solid wall. */
            if (w->ride_kind == 10u && w->ride_substate == 0u && w->ride_ia_idx == idx) {
                return 0u;
            }
            if (!p->ia_override && p->dead_timer == 0u) {
                sn_s32 prev_qx = p->qWorldX;
                sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
                sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
                sn_u8  mr = 0u;
                if (p->in_air && px + ox >= (sn_s16)(ix - 18) && px - ox <= (sn_s16)(ix + 18) &&
                    py + oy >= (sn_s16)(iy - 40) && py <= (sn_s16)(iy - 12) && p->qSpeedAirY >= 0) {
                    p->qWorldY = (p->qWorldY & 0xFFL) + SN_Q((sn_s16)(iy - 40 - 14));
                    mr = 1u;
                } else {
                    mr = coll_player_platform(p, ix, iy, -18, -40, 18, 16);
                }
                if ((mr & 1u) != 0u && w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air) {
                    sn_s16 max_f = (act->ia_d0[idx] > 0) ? (sn_s16)act->ia_d0[idx] : 60;
                    sn_s16 drop_d = (act->ia_d2[idx] > 0u) ? (sn_s16)act->ia_d2[idx] : 56;
                    w->ride_kind = 10u;
                    w->ride_substate = 0u;
                    w->ride_ia_idx = idx;
                    w->ride_node_order = act->ia_d3[idx];
                    w->ride_ox = ix;
                    w->ride_oy = (sn_s16)(p->qWorldY >> 8);
                    w->ride_tx = (sn_s16)act->ia_d1[idx];
                    w->ride_ty = drop_d;
                    w->ride_qacc = max_f;
                    w->ride_qvel = 0;
                    w->ride_timer = 0u;
                    p->tails_fly_state = 0u;
                    p->knux_state = SN_KNUX_NONE;
                    p->attack_kind = SN_ATK_NONE;
                    p->attack_timer = 0u;
                    p->ia_override = 1u;
                    p->in_air = 0u;
                    p->rolling = 1u;
                    p->jumping = 0u;
                    p->on_platform = 0u;
                    p->off_x = 6;
                    p->off_y = 14;
                    sn_player_clear_grinding(p);
                    p->qWorldX = prev_qx;
                    p->qSpeedAirX = 0;
                    p->qSpeedAirY = 0;
                    p->qSpeedGround = 0;
                    sn_sfx_play(SN_SFX_SPRING);
                    return 0u;
                }
                return (mr & 1u) ? 1u : 0u;
            }
            return 0u;
        }

        case SN_IA_MARBLE_TRACK_DIR:
            /* SA1 marble_track.c:180-208 (IA 65): capture [-8..8] x [-10..10] when ia_override & unk99 < u3 (or u3 == 0),
             * anchoring interpolation origin (unk40, unk48) to (px, py) on capture frame without snapping position. */
            if (((p->ia_override && w->ride_kind == 10u && w->ride_substate != 2u && w->ride_node_order < act->ia_d3[idx]) ||
                 (act->ia_d3[idx] == 0u && !(w->ride_kind == 10u && w->ride_substate == 1u && w->ride_ia_idx == idx && w->ride_qacc != -1))) &&
                dx >= -8 && dx <= 8 && dy >= -10 && dy <= 10) {
                sn_s16 ddx = (sn_s16)act->ia_d0[idx] * 8;
                sn_s16 ddy = (sn_s16)act->ia_d1[idx] * 8;
                sn_u8  dur = act->ia_d2[idx];
                if (dur == 0u) dur = 30u;
                w->ride_kind = 10u;
                w->ride_substate = 1u;
                w->ride_ia_idx = idx;
                w->ride_node_order = act->ia_d3[idx];
                w->ride_ox = px;
                w->ride_oy = py;
                w->ride_tx = ddx;
                w->ride_ty = ddy;
                w->ride_qacc = (sn_s16)dur;
                w->ride_timer = 0u;
                p->ia_override = 1u;
                p->in_air = 0u;
                p->rolling = 1u;
                p->off_x = 6;
                p->off_y = 14;
                p->qSpeedAirX = 0;
                p->qSpeedAirY = 0;
                p->qSpeedGround = 0;
                sn_sfx_play(SN_SFX_SPRING);
            }
            return 0u;

        case SN_IA_MARBLE_TRACK_EXIT: {
            /* SA1 marble_track.c:350-445 (IA 68, aid 488 hb -18,-40,18,16): [sp0C..sp0C+24] x [-24..24] pops -Q(5.0) */
            sn_s16 sp0C = (act->ia_d2[idx] != 0u) ? -24 : 0;
            if (w->ride_kind == 10u && w->ride_substate != 2u &&
                px >= (sn_s16)(ix + sp0C) && px <= (sn_s16)(ix + sp0C + 24) &&
                dy >= -24 && dy <= 24) {
                w->ride_substate = 2u;
                w->ride_ia_idx = idx;
                w->ride_node_order = 127u;
                w->ride_ox = px;
                w->ride_timer = 0u;
                p->tails_fly_state = 0u;
                p->knux_state = SN_KNUX_NONE;
                p->attack_kind = SN_ATK_NONE;
                p->attack_timer = 0u;
                p->jumping = 0u;
                p->ia_override = 1u;
                p->in_air = 1u;
                p->rolling = 1u;
                p->air_roll_lock = 1u;
                p->off_x = 6;
                p->off_y = 14;
                p->qSpeedAirX = 0;
                p->qSpeedAirY = -0x0500;
                p->qSpeedGround = 0;
                sn_sfx_play(SN_SFX_SPRING);
                return 0u;
            }
            if (w->ride_kind != 10u && !p->ia_override && p->dead_timer == 0u) {
                return (coll_player_platform(p, ix, iy, -18, -40, 18, 16) & 1u) ? 1u : 0u;
            }
            return 0u;
        }

        case SN_IA_WALL_BUMPER: {
            /* SA1 wall_bumper.c:28-47 (IA 71): no cooldown, no rolling/groundSpeed mutation */
            sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
            sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
            if (p->dead_timer == 0u && px >= ix && px <= (sn_s16)(ix + bw) && py >= iy && py <= (sn_s16)(iy + bh)) {
                sn_s8 d0 = act->ia_d0[idx];
                p->qSpeedAirX = (d0 & 1) ? 0x0500 : -0x0500;
                p->qSpeedAirY = (d0 < 3) ? -0x0700 : 0x0600;
                p->in_air = 1u;
                p->jumping = 0u;
                p->air_roll_lock = 0u;
                if (p->active_char == SN_CHAR_ID_TAILS && p->tails_fly_state != 0u) {
                    p->tails_fly_state = 0u;
                    p->tails_fly_timer = 0u;
                    p->tails_turn_timer = 0u;
                    p->rolling = 1u;
                    set_shift_offsets(p, 6, 9);
                } else if (p->active_char == SN_CHAR_ID_KNUCKLES && p->knux_state != SN_KNUX_NONE) {
                    p->knux_state = SN_KNUX_NONE;
                    p->knux_timer = 0u;
                    p->rolling = 1u;
                    set_shift_offsets(p, 6, 9);
                }
                sn_sfx_play(SN_SFX_SPRING);
            }
            return 0u;
        }

        case SN_IA_TELEPORT_ORB: {
            /* SA1 teleport_orb.c (IA 72): orb graphic is in the FG tilemap (no sprite draw in SA1).
             * Dest = (u8)d0*256 + d2, (u8)d1*256 + d3; holds ia_override in ride_kind=16 until camera settles. */
            if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u &&
                dx >= -12 && dx <= 12 && dy >= -12 && dy <= 12) {
                sn_s16 tx = (sn_s16)(((sn_u16)(sn_u8)act->ia_d0[idx] << 8) | (sn_u16)act->ia_d2[idx]);
                sn_s16 ty = (sn_s16)(((sn_u16)(sn_u8)act->ia_d1[idx] << 8) | (sn_u16)act->ia_d3[idx]);
                if (tx > 16 && tx < (sn_s16)(act->coll_map->px_width - 16) &&
                    ty > 16 && ty < (sn_s16)(act->coll_map->px_height - 16)) {
                    w->ride_kind = 16u;
                    w->ride_ia_idx = idx;
                    w->ride_timer = 0u;
                    w->ride_ox = p->cam_x;
                    w->ride_oy = p->cam_y;
                    w->ride_tx = tx;
                    w->ride_ty = ty;
                    p->ia_override = 1u;
                    p->qWorldX = SN_Q(tx);
                    p->qWorldY = SN_Q(ty);
                    p->qSpeedAirX = 0;
                    p->qSpeedAirY = 0;
                    p->qSpeedGround = 0;
                    p->in_air = 1u;
                    p->rolling = 1u;
                    set_shift_offsets(p, 6, 14);
                    sn_entities_spawn_particle(w, tx, ty, OBJ_SPR_SHIELD, 12u);
                    sn_sfx_play(SN_SFX_SPRING);
                }
            }
            return 0u;
        }

        case SN_IA_CAROUSEL: {
            /* SA1 carousel.c (IA 74): stationary circular disc atop vertical pole; touching center pole
             * [ix-8..ix+8, iy-48..iy+12] grabs Sonic in ride_kind=15, spins down 481px shaft, and launches L/R. */
            SnPlatState *pl;
            if (w->ride_kind == 15u && w->ride_ia_idx == idx) {
                return 0u;
            }
            pl = find_active_plat(w, idx);
            if (pl && pl->state == 2u) {
                sn_s16 by = (sn_s16)(iy + pl->fall_y);
                if (ix >= min_x && ix <= max_x && (sn_s16)(by + 10) >= min_y && (sn_s16)(by + 10) <= max_y) {
                    sn_entities_add_draw(w, ix, (sn_s16)(by + 10), OBJ_SPR_CPZ_CAROUSEL, 0u);
                }
                return stand_on_cpz_plat(p, px, py, ix, (sn_s16)(by + 10), ix, (sn_s16)(by + 10), 24, 22);
            }
            if (on_screen) {
                sn_entities_add_draw(w, ix, (sn_s16)(iy + 10), OBJ_SPR_CPZ_CAROUSEL, 0u);
            }
            if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u) {
                sn_u8 stood_c = stand_on_cpz_plat(p, px, py, ix, (sn_s16)(iy + 10), ix, (sn_s16)(iy + 10), 24, 22);
                px = (sn_s16)(p->qWorldX >> 8);
                py = (sn_s16)(p->qWorldY >> 8);
                if (px >= (sn_s16)(ix - 8) && px <= (sn_s16)(ix + 8) &&
                    py >= (sn_s16)(iy - 48) && py <= (sn_s16)(iy + 12)) {
                    sn_s16 cur_vx = p->in_air ? p->qSpeedAirX : p->qSpeedGround;
                    sn_s16 abs_vx = (cur_vx < 0) ? (sn_s16)(-cur_vx) : cur_vx;
                    sn_s16 init_half = (sn_s16)(abs_vx << 1);
                    if (init_half > 0x4000) {
                        init_half = 0x4000;
                    }
                    w->ride_kind = 15u;
                    w->ride_ia_idx = idx;
                    w->ride_substate = (cur_vx > 0) ? 1u : 0u;
                    w->ride_ox = ix;
                    w->ride_oy = iy;
                    w->ride_tx = 0;
                    w->ride_qvel = 0;
                    w->ride_qacc = init_half;
                    w->ride_timer = 0u;
                    p->ia_override = 1u;
                    p->on_platform = 0u;
                    p->in_air = 0u;
                    p->rolling = 1u;
                    p->qWorldX = SN_Q(ix);
                    p->qWorldY = SN_Q(iy);
                    p->qSpeedAirX = 0;
                    p->qSpeedAirY = 0;
                    p->qSpeedGround = (cur_vx > 0) ? 0x0780 : -0x0780;
                    sn_player_clear_grinding(p);
                    sn_sfx_play(SN_SFX_BOOSTER);
                    return 0u;
                }
                return stood_c;
            }
            return 0u;
        }

        case SN_IA_FERRIS_WHEEL: {
            /* SA1 ferris_wheel.c (IA 91): Task_FerrisWheel 10-bit orbit and subpixel carry (zero C9H_mulls) */
            sn_u8  u2 = act->ia_d2[idx];
            sn_u8  u3 = act->ia_d3[idx];
            sn_u8  cw = (sn_u8)(u2 > u3 ? 1u : 0u);
            sn_u8  rad8 = cw ? u2 : u3;
            sn_s16 rad_px = (sn_s16)((sn_u16)rad8 << 3);
            sn_u8  was_on = (sn_u8)(w->ferris_idx == idx);
            sn_s16 d1s;
            sn_u16 phase;
            sn_u16 t11;
            sn_u16 prod16;
            sn_u16 dir16;
            sn_u16 ang10;
            sn_s16 s_val;
            sn_s16 c_val;
            sn_s16 sp14;
            sn_s16 sp18;
            sn_s16 cx;
            sn_s16 cy;
            sn_u8  pspr;
            sn_s16 top_off;
            sn_s16 ox;
            sn_s16 oy;
            sn_s32 a4 = 0;

            if (!was_on) {
                if ((sn_s16)(ix + rad_px) < min_x || (sn_s16)(ix - rad_px) > max_x ||
                    (sn_s16)(iy + rad_px) < min_y || (sn_s16)(iy - rad_px) > max_y) {
                    if ((sn_s16)(ix + rad_px + 32) < px || (sn_s16)(ix - rad_px - 32) > px ||
                        (sn_s16)(iy + rad_px + 32) < py || (sn_s16)(iy - rad_px - 32) > py) {
                        return 0u;
                    }
                }
            }
            d1s = (sn_s16)act->ia_d1[idx];
            phase = (sn_u16)(((sn_u16)(sn_u8)act->ia_d0[idx] & 0x0Fu) << 7);
            t11 = (sn_u16)(w->stage_time & 0x7FFUL);
            prod16 = (sn_u16)((sn_u16)d1s * t11);
            dir16 = cw ? prod16 : (sn_u16)(0u - prod16);
            ang10 = (sn_u16)(((dir16 + phase) & 0x7FFu) >> 1);
            s_val = SN_SIN(ang10);
            c_val = SN_COS(ang10);
            sp14 = (sn_s16)(SN_MUL_S16_SHR8(s_val, (sn_s16)rad8) >> 3);
            sp18 = (sn_s16)(SN_MUL_S16_SHR8(c_val, (sn_s16)rad8) >> 3);
            cx = (sn_s16)(ix + sp14);
            cy = (sn_s16)(iy + sp18);
            if (act->zone_id == SN_ZONE_Z6) {
                pspr = (act->act_index == SN_ACT_Z6_1) ? OBJ_SPR_Z6_PLAT_H_A1 : OBJ_SPR_Z6_PLAT_H_A2;
            } else if (act->zone_id == SN_ZONE_IMZ) {
                pspr = OBJ_SPR_IMZ_PLAT_HORZ;
            } else {
                pspr = OBJ_SPR_CPZ_PLAT_HORZ;
            }
            top_off = (p->rolling || p->spindashing) ? 15 : 20;
            ox = (sn_s16)(p->off_x ? p->off_x : 6);
            oy = (sn_s16)(p->off_y ? p->off_y : 14);

            if (was_on) {
                a4 = mul_s16_u8(s_val, rad8);
                p->qWorldX += ((a4 - w->ferris_prev_a4) >> 3) + (sn_s32)(w->stage_time & 1UL);
                px = (sn_s16)(p->qWorldX >> 8);
            }
            if (cx >= min_x && cx <= max_x && cy >= min_y && cy <= max_y) {
                sn_entities_add_draw(w, cx, cy, pspr, 0u);
            }
            /* SA1 Coll_Player_PlatformCrumbling + aid=523 hitbox (-24, -9, +24, -7) */
            if (!p->ia_override && p->qSpeedAirY >= 0 &&
                (sn_s16)(px + ox) > (sn_s16)(cx - 24) &&
                (sn_s16)(px - ox) < (sn_s16)(cx + 24) &&
                (sn_s16)(py + oy) >= (sn_s16)(cy - 9) &&
                (sn_s16)(py - oy) <= (sn_s16)(cy - 7)) {
                if (!was_on) {
                    a4 = mul_s16_u8(s_val, rad8);
                    p->qSpeedGround = p->qSpeedAirX;
                }
                p->qWorldY = SN_Q((sn_s32)cy - (sn_s32)top_off);
                p->qSpeedAirY = 0;
                p->in_air = 0u;
                p->jumping = 0u;
                p->spring_state = 0u;
                p->rolling = 0u;
                p->hurt_air = 0u;
                p->on_platform = 1u;
                p->rotation = 0u;
                p->ground_mode = 0u;
                w->ferris_idx = idx;
                w->ferris_prev_a4 = a4;
                return 1u;
            }
            if (was_on) {
                w->ferris_idx = 0xFFFFu;
                p->on_platform = 0u;
                p->pushing = 0u;
                p->in_air = 1u;
            }
            return 0u;
        }

        case SN_IA_LAUNCHER_107:
            /* SA1 107.c (IA 107): 4-way spin launcher (arch cavity is in FG tilemap, no sprite draw in SA1) */
            if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air &&
                dx >= -14 && dx <= 14 && dy >= -14 && dy <= 14) {
                w->ride_kind = 12u;
                w->ride_ia_idx = idx;
                w->ride_substate = (sn_u8)(act->ia_d0[idx] & 3u);
                w->ride_ox = ix;
                w->ride_oy = iy;
                w->ride_timer = 0u;
                p->ia_override = 1u;
                p->rolling = 1u;
                sn_sfx_play(SN_SFX_SPRING);
            }
            return 0u;

        case SN_IA_BREAKABLE_WALL:
            /* Retail breakable_wall.c (IA 114): top-left aligned 32x64 barrier shattered by spin/attack/hb1 */
            if ((idx >> 3) < SN_BITS_IA_BYTES) {
                sn_u8 mask = (sn_u8)(1u << (idx & 7u));
                if ((w->checkpoint_hit[idx >> 3] & mask) == 0u) {
                    sn_u8 bw_flip = (act->ia_d0[idx] != 0) ? 1u : 0u;
                    sn_s16 bw_cx = (sn_s16)(ix + (bw_flip ? -16 : 16));
                    sn_s16 bw_cy = (sn_s16)(iy + 32);
                    sn_s16 pox = (sn_s16)(p->off_x ? p->off_x : 6);
                    sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
                    sn_u8 bw_hb1 = coll_player_hb1_rect(p, bw_cx, bw_cy, -16, -32, 16, 32);
                    sn_u8 bw_body = (sn_u8)(px + pox >= (sn_s16)(bw_cx - 16) && px - pox <= (sn_s16)(bw_cx + 16) &&
                                            py + poy >= (sn_s16)(bw_cy - 32) && py - poy <= (sn_s16)(bw_cy + 32));
                    if (on_screen) {
                        sn_u8 bw_spr;
                        if (act->zone_id == SN_ZONE_Z6) bw_spr = OBJ_SPR_Z6_BREAK_WALL;
                        else if (act->zone_id == SN_ZONE_AIZ) bw_spr = OBJ_SPR_AIZ_BREAK_WALL;
                        else if (act->zone_id == SN_ZONE_IMZ) bw_spr = OBJ_SPR_IMZ_ICE_BLOCK;
                        else bw_spr = OBJ_SPR_CPZ_PLAT_SQ;
                        sn_entities_add_draw(w, bw_cx, bw_cy, bw_spr, bw_flip);
                    }
                    if (bw_hb1 || (bw_body && (sn_player_is_attacking(p) || p->qSpeedGround >= 0x0400 || p->qSpeedGround <= -0x0400))) {
                        w->checkpoint_hit[idx >> 3] |= mask;
                        sn_player_add_score(p, 100u);
                        sn_entities_spawn_particle(w, bw_cx, bw_cy, OBJ_SPR_EXPLOSION, 16u);
                        sn_sfx_play(SN_SFX_POP);
                    } else if (bw_body) {
                        if (px < bw_cx) {
                            p->qWorldX = SN_Q((sn_s32)(bw_cx - 16 - pox));
                            p->qSpeedGround = 0; p->qSpeedAirX = 0;
                        } else {
                            p->qWorldX = SN_Q((sn_s32)(bw_cx + 16 + pox));
                            p->qSpeedGround = 0; p->qSpeedAirX = 0;
                        }
                    }
                }
            }
            return 0u;

        default:
            return 0u;
    }
}

/*
 * ROM interactable attribute table (120 bytes):
 *   Bit 0 (IA_F_WIDE_X): needs extended X scan window (min_x-256 .. max_x+256)
 *   Bit 1 (IA_F_WIDE_Y): needs extended Y scan window (min_y-256 .. max_y+256)
 *   Bit 2 (IA_F_CPZ):    Zone 3 (Casino Paradise) direct dispatcher
 *   Bit 3 (IA_F_SBZ):    Zone 2 (Secret Base) & shared tube/track direct dispatcher
 * Future Zones 4-6 simply assign bits 4..6 and their own helpers with zero
 * linear switch overhead on earlier zones.
 */
/* k_ia_flags[120] and IA_F_* are generated by tools/gen_entity_tables.py in sn_entity_tables.h */

/* Isolated Zone 4 (Ice Mountain) interactable dispatcher
 * Lifted with extracted K2GE IMZ sprites (no placeholders). */
static sn_u8 step_imz_interactable(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx, sn_u16 idx,
                                   sn_u8 itype, sn_s16 ix, sn_s16 iy,
                                   sn_s16 px, sn_s16 py, sn_s16 dx, sn_s16 dy,
                                   sn_u8 on_screen, sn_u8 anim_tick) {
    const SnActDesc *act = w->act;
    sn_s16 min_x = (sn_s16)(p->cam_x - 32);
    sn_s16 max_x = (sn_s16)(p->cam_x + SN_VIRT_W + 32);
    sn_s16 min_y = (sn_s16)(p->cam_y - 32);
    sn_s16 max_y = (sn_s16)(p->cam_y + SN_VIRT_H + 32);
    (void)anim_tick;

    switch (itype) {
        case SN_IA_MOVING_SPRING: {
            /* SA1 moving_spring.c:61-285 (IA 81): solid platform lands player first, launches -Q(7.5) next frame */
            sn_u8  u2 = act->ia_d2[idx];
            sn_u8  u3 = act->ia_d3[idx];
            sn_s16 sx = ix;
            sn_s16 sy = iy;
            sn_u8  mext = (sn_u8)(w->anim_ia_timer > 0u && w->anim_ia_idx == idx);
            sn_s8  ht = (act->zone_id == SN_ZONE_Z6) ? (sn_s8)-12 : (sn_s8)-13;
            sn_s8  hb = (act->zone_id == SN_ZONE_Z6) ? (sn_s8)(mext ? 23 : 24) : (sn_s8)28;
            sn_u8  was_stood;
            sn_u8  amy_hit;
            sn_u8  stood_res = 0u;
            if (u2 > u3) {
                sn_s16 amp = (sn_s16)((sn_u16)u2 << 3);
                sn_u8  ph = (act->ia_d0[idx] < 0) ? 128u : 0u;
                sx = (sn_s16)(ix + SN_MUL_S16_SHR8(amp, SN_SIN_24_8((sn_u8)(w->stage_time + ph))));
            } else if (u3 > 0u) {
                sn_s16 amp = (sn_s16)((sn_u16)u3 << 3);
                sn_u8  ph = (act->ia_d1[idx] < 0) ? 128u : 0u;
                sy = (sn_s16)(iy + SN_MUL_S16_SHR8(amp, SN_SIN_24_8((sn_u8)(w->stage_time + ph))));
            }
            if (iy >= (sn_s16)(p->cam_y - 128) && iy <= (sn_s16)(p->cam_y + SN_VIRT_H + 128)) {
                w->moving_spring_active = 1u;
            }
            was_stood = (sn_u8)(p->on_platform == 1u && w->fall_block_stood == idx);
            amy_hit = coll_amy_hammer_rect(p, sx, sy, -13, ht, 13, hb);
            if (!p->ia_override && p->dead_timer == 0u) {
                if (was_stood || amy_hit) {
                    p->tails_fly_state = 0u;
                    p->knux_state = SN_KNUX_NONE;
                    p->attack_kind = SN_ATK_NONE;
                    p->attack_timer = 0u;
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->rolling = 0u;
                    p->spring_state = 1u;
                    p->on_platform = 0u;
                    if (w->fall_block_stood == idx) {
                        w->fall_block_stood = 0xFFFFu;
                    }
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    p->qSpeedAirY = (amy_hit && !was_stood) ? -0x0B40 : -0x0780;
                    w->anim_ia_idx = idx;
                    w->anim_ia_timer = 12u;
                    mext = 1u;
                    sn_sfx_play(SN_SFX_SPRING);
                } else {
                    /* sub_808BB44 side-edge push + SA1 Coll_Player_Platform (sub_800C934 before sub_800CBBC in air) */
                    sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
                    sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
                    sn_s16 ox_side = (sn_s16)(ox + 5);
                    sn_s16 cpx = (sn_s16)(p->qWorldX >> 8);
                    sn_s16 cpy = (sn_s16)(p->qWorldY >> 8);
                    if (cpx + ox_side >= (sn_s16)(sx - 13) && cpx - ox_side <= (sn_s16)(sx + 13) &&
                        cpy + oy - 1 >= (sn_s16)(sy + ht) && cpy - oy + 1 <= (sn_s16)(sy + hb)) {
                        sn_s16 v0_l = (sn_s16)(sx - 13 - ox_side);
                        sn_s16 v0_r = (sn_s16)(sx + 13 + ox_side);
                        sn_s16 snap_x = 0;
                        sn_u8  did_push = 0u;
                        if (cpx <= (sn_s16)(v0_l + 8)) {
                            snap_x = v0_l;
                            did_push = 1u;
                        } else if (cpx >= (sn_s16)(v0_r - 8)) {
                            snap_x = v0_r;
                            did_push = 1u;
                        }
                        if (did_push) {
                            sn_s32 d_dn;
                            sn_s32 d_up;
                            p->qWorldX = SN_Q(snap_x);
                            d_dn = sn_coll_probe_1tile(tctx, (sn_s32)cpy + 9L, (sn_s32)snap_x, (sn_u32)p->layer, 8, SN_PROBE_HEIGHT_Y);
                            if (d_dn < 0L) {
                                p->qWorldY += SN_Q(d_dn);
                            }
                            d_up = sn_coll_probe_1tile(tctx, p->qWorldY >> 8, (sn_s32)snap_x, (sn_u32)p->layer, -8, SN_PROBE_HEIGHT_Y);
                            if (d_up < 0L) {
                                p->qWorldY += SN_Q(d_up);
                            }
                            p->pushing = 0u;
                            p->on_platform = 0u;
                        }
                    }
                    cpx = (sn_s16)(p->qWorldX >> 8);
                    cpy = (sn_s16)(p->qWorldY >> 8);
                    {
                        sn_u8 grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
                        sn_s16 st = (sn_s16)(sy + ht);
                        sn_s16 sb = (sn_s16)(sy + hb);
                        sn_s16 mid_y = (sn_s16)((st + sb) >> 1);
                        if (p->in_air && cpx + ox >= (sn_s16)(sx - 13) && cpx - ox <= (sn_s16)(sx + 13) &&
                            cpy + oy >= st && cpy - oy <= sb &&
                            (grav_inv ? (cpy >= mid_y) : (cpy <= mid_y)) && p->qSpeedAirY >= 0) {
                            sn_s16 land_y = grav_inv ? (sn_s16)(sb + 14) : (sn_s16)(st - 14);
                            p->qWorldY = (p->qWorldY & 0xFFL) + SN_Q(land_y);
                            p->qSpeedAirY = 0;
                            p->qSpeedGround = p->qSpeedAirX;
                            p->on_platform = 1u;
                            p->in_air = 0u;
                            p->jumping = 0u;
                            p->rolling = 0u;
                            p->spring_state = 0u;
                            p->hurt_air = 0u;
                            p->airdash_used = 0u;
                            p->enemy_chain = 0u;
                            p->off_x = 6;
                            p->off_y = 14;
                            p->rotation = 0u;
                            p->ground_mode = 0u;
                            w->fall_block_stood = idx;
                            stood_res = 1u;
                        } else if (coll_player_platform(p, sx, sy, -13, ht, 13, hb) == 1u) {
                            p->off_x = 6;
                            p->off_y = 14;
                            w->fall_block_stood = idx;
                            stood_res = 1u;
                        }
                    }
                }
            }
            if (sx >= min_x && sx <= max_x && sy >= min_y && sy <= max_y) {
                sn_u16 mspr;
                sn_s16 ms_dy = 0;
                if (act->zone_id == SN_ZONE_Z6) {
                    mspr = mext ? OBJ_SPR_Z6_SPR_PLAT_EX : OBJ_SPR_Z6_SPR_PLAT;
                    ms_dy = 12;
                } else if (act->zone_id == SN_ZONE_AIZ) {
                    mspr = mext ? OBJ_SPR_AIZ_SPR_PLAT_EX : OBJ_SPR_AIZ_SPR_PLAT;
                    ms_dy = 14;
                } else {
                    mspr = mext ? OBJ_SPR_IMZ_SPR_PLAT_EX : OBJ_SPR_IMZ_SPR_PLAT;
                    ms_dy = 16;
                }
                sn_entities_add_draw(w, sx, (sn_s16)(sy + ms_dy), mspr, 0u);
            }
            return stood_res;
        }

        case SN_IA_SKATING_STONE: {
            /* SA1 skating_stone.c (IA 84): rideable downhill ice stone */
            sn_u32 ibyte = (sn_u32)(idx >> 3);
            sn_u8 mask = (sn_u8)(1u << (idx & 7u));
            if (ibyte < (sn_u32)SN_BITS_IA_BYTES && (w->checkpoint_hit[ibyte] & mask) != 0u) {
                return 0u;
            }
            if (w->stone_state != 0u && w->stone_ia_idx == idx) {
                return w->stone_riding ? 1u : 0u;
            }
            if (on_screen) {
                sn_entities_add_draw(w, ix, (sn_s16)(iy - 11),
                    (act->zone_id == SN_ZONE_AIZ) ? OBJ_SPR_AIZ_SKATING_STN : OBJ_SPR_IMZ_SKATING_STN, 0u);
            }
            if (w->stone_state == 0u && !p->ia_override && (!p->in_air || p->qSpeedAirY >= 0) &&
                dx >= -22 && dx <= 22 && dy >= -24 && dy <= 4) {
                w->stone_ia_idx = idx;
                w->stone_state = 1u;
                w->stone_bounces = (sn_u8)act->ia_d0[idx];
                w->stone_dir = (act->ia_d1[idx] != 0) ? 1u : 0u;
                w->stone_riding = 1u;
                w->stone_qx = SN_Q(ix);
                w->stone_qy = SN_Q(iy);
                w->stone_qvx = 0;
                w->stone_qvy = 0;
                p->qWorldY = SN_Q(iy - 22);
                p->qSpeedAirY = 0;
                p->qSpeedGround = p->qSpeedAirX;
                p->in_air = 0u;
                p->jumping = 0u;
                p->rolling = 0u;
                p->spring_state = 0u;
                p->hurt_air = 0u;
                p->on_platform = 1u;
                p->rotation = 0u;
                p->ground_mode = 0u;
                set_shift_offsets(p, 6, 14);
                return 1u;
            }
            return 0u;
        }

        case SN_IA_PLAT_85: {
            /* SA1 platforms_085_089.c (IA 85): descends +0.75 px/f while stood on until terrain, rises -0.75 px/f */
            SnPlatState *pl = find_active_plat(w, idx);
            sn_s16 off_y = pl ? (sn_s16)(pl->fall_y >> 2) : 0;
            sn_s16 sy = (sn_s16)(iy + off_y);
            sn_s16 sdy = (sn_s16)(py - sy);
            sn_u8  on_me = 0u;
            if (ix >= min_x && ix <= max_x && sy >= min_y && sy <= max_y) {
                /* Visual-only draw Y alignment: scaled AIZ_PLAT_ARROW (-12) / IMZ_PLAT_HORZ (-8) aligned to feet surface (sy - 1) */
                sn_s16 draw_y = (act->zone_id == SN_ZONE_AIZ) ? (sn_s16)(sy + 11) : (sn_s16)(sy + 7);
                sn_entities_add_draw(w, ix, draw_y,
                    (act->zone_id == SN_ZONE_AIZ) ? OBJ_SPR_AIZ_PLAT_ARROW : OBJ_SPR_IMZ_PLAT_HORZ, 0u);
            }
            if (!p->ia_override && (!p->in_air || p->qSpeedAirY >= 0) &&
                dx >= -20 && dx <= 20 && sdy >= -24 && sdy <= 4) {
                on_me = 1u;
                if (!pl) {
                    pl = find_or_alloc_plat(w, idx);
                }
                p->qWorldY = SN_Q(sy - 16);
                if (p->in_air) {
                    p->qSpeedGround = p->qSpeedAirX;
                    p->qSpeedAirY = 0;
                    p->in_air = 0u;
                    p->jumping = 0u;
                    p->rolling = 0u;
                    p->spring_state = 0u;
                    p->hurt_air = 0u;
                    set_shift_offsets(p, 6, 14);
                }
                p->on_platform = 1u;
                p->rotation = 0u;
                p->ground_mode = 0u;
            }
            if (pl) {
                if (on_me) {
                    sn_s32 fd = sn_coll_raycast_3tile_rot(tctx, (sn_s32)(sy + 22), (sn_s32)ix, (sn_u32)p->layer, 8, (sn_u8 *)0, SN_PROBE_HEIGHT_Y);
                    if (fd >= 0 && pl->fall_y < 1024) {
                        pl->fall_y = (sn_s16)(pl->fall_y + 3);
                    }
                } else if (pl->fall_y > 0) {
                    pl->fall_y = (sn_s16)(pl->fall_y - 3);
                    if (pl->fall_y < 0) pl->fall_y = 0;
                }
            }
            return on_me;
        }

        case SN_IA_PLAT_89: {
            /* SA1 platforms_085_089.c (IA 89): rises -0.75 px/f while stood on up to d3*8 px (crushes above) */
            SnPlatState *pl = find_active_plat(w, idx);
            sn_s16 max_h = (sn_s16)((sn_u16)act->ia_d3[idx] << 3);
            sn_s16 off_y = pl ? (sn_s16)(pl->fall_y >> 2) : 0;
            sn_s16 sy = (sn_s16)(iy - off_y);
            sn_s16 sdy = (sn_s16)(py - sy);
            sn_u8  on_me = 0u;
            if (ix >= min_x && ix <= max_x && sy >= min_y && sy <= max_y) {
                /* Visual-only draw Y alignment: scaled AIZ_PLAT_ARROW (-12) / IMZ_PLAT_HORZ (-8) aligned to feet surface (sy - 1) */
                sn_s16 draw_y = (act->zone_id == SN_ZONE_AIZ) ? (sn_s16)(sy + 11) : (sn_s16)(sy + 7);
                sn_entities_add_draw(w, ix, draw_y,
                    (act->zone_id == SN_ZONE_AIZ) ? OBJ_SPR_AIZ_PLAT_ARROW : OBJ_SPR_IMZ_PLAT_HORZ, 0u);
            }
            if (!p->ia_override && (!p->in_air || p->qSpeedAirY >= 0) &&
                dx >= -20 && dx <= 20 && sdy >= -24 && sdy <= 4) {
                on_me = 1u;
                if (!pl) {
                    pl = find_or_alloc_plat(w, idx);
                }
                if (pl) {
                    pl->fall_y = (sn_s16)(pl->fall_y + 3);
                    off_y = (sn_s16)(pl->fall_y >> 2);
                    sy = (sn_s16)(iy - off_y);
                    if (max_h > 0 && off_y > max_h) {
                        p->on_platform = 0u;
                        p->dead_timer = 1u;
                        return 0u;
                    }
                }
                p->qWorldY = SN_Q(sy - 16);
                if (p->in_air) {
                    p->qSpeedGround = p->qSpeedAirX;
                    p->qSpeedAirY = 0;
                    p->in_air = 0u;
                    p->jumping = 0u;
                    p->rolling = 0u;
                    p->spring_state = 0u;
                    p->hurt_air = 0u;
                    set_shift_offsets(p, 6, 14);
                }
                p->on_platform = 1u;
                p->rotation = 0u;
                p->ground_mode = 0u;
            } else if (pl && pl->fall_y > 0) {
                pl->fall_y = (sn_s16)(pl->fall_y - 3);
                if (pl->fall_y < 0) pl->fall_y = 0;
            }
            return on_me;
        }

        case SN_IA_UNDERWATER_LAVA_PLAT: {
            /* SA1 underwater_lava_platform.c (IA 98): shares 160f -Q(5)/+Q(37/256) recurrence with Steam Exhaust */
            sn_u8  st = (w->steam_tick == 0u) ? 159u : (sn_u8)(w->steam_tick - 1u);
            sn_s32 lid_acc = steam_lid_acc(st);
            sn_s16 lid_y = (sn_s16)(iy + steam_lid_y(st));
            sn_s16 pdy = (sn_s16)(py - lid_y);
            sn_u8  on_me = 0u;
            if (on_screen || (ix >= min_x && ix <= max_x && lid_y >= min_y && lid_y <= max_y)) {
                sn_entities_add_draw(w, ix, lid_y, OBJ_SPR_IMZ_PLAT_SQ, 0u);
            }
            if (!p->ia_override) {
                if (w->steam_ride_idx == idx) {
                    if (p->in_air) {
                        w->steam_ride_idx = 0xFFFFu;
                    } else {
                        p->qWorldY += lid_acc;
                        py = (sn_s16)(p->qWorldY >> 8);
                        pdy = (sn_s16)(py - lid_y);
                        if (dx < -20 || dx > 20 || pdy < -28 || pdy > 6) {
                            w->steam_ride_idx = 0xFFFFu;
                        }
                    }
                }
                if ((!p->in_air || p->qSpeedAirY >= 0) &&
                    dx >= -20 && dx <= 20 && pdy >= -28 && pdy <= 4) {
                    on_me = 1u;
                    p->qWorldY = SN_Q(lid_y - 20);
                    if (p->in_air) {
                        p->qSpeedGround = p->qSpeedAirX;
                        p->qSpeedAirY = 0;
                        p->in_air = 0u;
                        p->jumping = 0u;
                        p->rolling = 0u;
                        p->spring_state = 0u;
                        p->hurt_air = 0u;
                        set_shift_offsets(p, 6, 14);
                    }
                    w->steam_ride_idx = idx;
                    p->on_platform = 1u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                } else if (st >= 6u && st <= 52u && dx >= -16 && dx <= 16 &&
                           py > (sn_s16)(lid_y + 4) && py <= (sn_s16)(iy + 4)) {
                    sn_entities_hurt_player(w, p, ix);
                }
            }
            return on_me;
        }

        case SN_IA_AIR_BUBBLES: {
            /* SA1 air_bubbles.c (IA 94): rises 0.5px/f, resets on pickup / water_level / off-top-of-cam
             * (matching SA1 IS_OUT_OF_CAM_RANGE) so fresh bubbles keep spawning near the spawner. */
            SnPlatState *pl = find_or_alloc_plat(w, idx);
            if (!pl) {
                return 0u;
            }
            if (pl->state != 0u) {
                if (pl->timer > 0u) {
                    pl->timer--;
                } else {
                    pl->state = 0u;
                    pl->fall_y = 0;
                }
                return 0u;
            }
            {
                sn_u16 age = (sn_u16)pl->fall_y;
                sn_s16 bx = (sn_s16)(ix + (SN_SIN((sn_u16)((age * 3u) & 0x3FFu)) >> 11));
                sn_s16 by = (sn_s16)((iy - 4) - (sn_s16)(age >> 1));
                sn_s16 bdx = (sn_s16)(px - bx);
                sn_s16 bdy = (sn_s16)(py - by);
                if (p->water_level <= 0 || by < p->water_level || by < (sn_s16)(p->cam_y - 32)) {
                    pl->state = 1u;
                    pl->timer = 60u;
                    pl->fall_y = 0;
                    return 0u;
                }
                pl->fall_y = (sn_s16)(pl->fall_y + 1);
                if (bx >= min_x && bx <= max_x && by >= min_y && by <= max_y) {
                    sn_entities_add_draw(w, bx, by, OBJ_SPR_IMZ_AIR_BUBBLE, 0u);
                }
                if (age >= 80u && bdx >= -14 && bdx <= 14 && bdy >= -14 && bdy <= 14) {
                    if (p->underwater) {
                        pl->state = 1u;
                        pl->timer = 60u;
                        pl->fall_y = 0;
                        p->air_timer = 0u;
                        p->rolling = 0u;
                        p->pushing = 0u;
                        p->qSpeedAirX = 0;
                        p->qSpeedAirY = 0;
                        p->qSpeedGround = 0;
                        set_shift_offsets(p, 6, 14);
                        sn_entities_spawn_particle(w, bx, by, OBJ_SPR_EXPLOSION, 8u);
                        sn_sfx_play(SN_SFX_RING);
                    }
                }
            }
            return 0u;
        }

        case SN_IA_ICE_BLOCK: {
            /* SA1 ice_block.c:96-175 + aid 555 HB (-18,-38,18,1): solid ice block shattered by falling spinball or weapon HB[1] */
            sn_u32 ibyte = (sn_u32)(idx >> 3);
            if (ibyte < (sn_u32)SN_BITS_IA_BYTES) {
                sn_u8 mask = (sn_u8)(1u << (idx & 7u));
                if ((w->checkpoint_hit[ibyte] & mask) == 0u) {
                    if (on_screen) sn_entities_add_draw(w, ix, (sn_s16)(iy - 12), OBJ_SPR_IMZ_ICE_BLOCK, 0u);
                    if (!p->ia_override && p->dead_timer == 0u) {
                        sn_s16 pox = (sn_s16)(p->off_x ? p->off_x : 6);
                        sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
                        sn_u8  air_spin = (sn_u8)(p->in_air && p->rolling);
                        sn_u8  r8 = 0u;
                        sn_u8  c394;
                        sn_u8  e88;
                        if (p->rolling && !p->in_air && p->active_char != SN_CHAR_ID_AMY) {
                            if ((coll_player_platform(p, ix, iy, -18, -38, 18, 1) & 1u) != 0u) {
                                r8 = 1u;
                            }
                        }
                        c394 = (sn_u8)((air_spin && p->qSpeedAirY > 0 &&
                                        px + pox + 5 >= (sn_s16)(ix - 18) && px - pox - 5 <= (sn_s16)(ix + 18) &&
                                        py + poy + 1 >= (sn_s16)(iy - 38) && py - poy - 1 <= (sn_s16)(iy + 1)) ||
                                       (!air_spin && sn_player_hb1_active(p) &&
                                        (sn_s16)(px + sn_player_hb1_r(p)) >= (sn_s16)(ix - 18) &&
                                        (sn_s16)(px + sn_player_hb1_l(p)) <= (sn_s16)(ix + 18) &&
                                        (sn_s16)(py + sn_player_hb1_b(p)) >= (sn_s16)(iy - 38) &&
                                        (sn_s16)(py + sn_player_hb1_t(p)) <= (sn_s16)(iy + 1)));
                        e88 = coll_player_hb1_rect(p, ix, iy, -18, -38, 18, 1);
                        if (c394 || e88 || r8) {
                            w->checkpoint_hit[ibyte] |= mask;
                            if (r8) {
                                p->on_platform = 0u;
                                p->in_air = 1u;
                            }
                            if (p->in_air && p->qSpeedAirY > 0) {
                                p->qSpeedAirY = (sn_s16)(-p->qSpeedAirY);
                            }
                            sn_entities_spawn_particle(w, ix, iy, OBJ_SPR_EXPLOSION, 14u);
                            sn_sfx_play(SN_SFX_POP);
                            return 0u;
                        }
                        return (coll_player_platform(p, ix, iy, -18, -38, 18, 1) & 1u) ? 1u : 0u;
                    }
                }
            }
            return 0u;
        }

        default:
            return 0u;
    }
}

/* SA1 itembox.c:118-122: ITEM__ONE_UP selects the active character's head sprite. */
static sn_u16 itembox_1up_spr(sn_u8 active_char) {
    if (active_char == SN_CHAR_ID_TAILS) {
        return OBJ_SPR_ITEMBOX_1UP_TAILS;
    }
    if (active_char == SN_CHAR_ID_KNUCKLES) {
        return OBJ_SPR_ITEMBOX_1UP_KNUX;
    }
    if (active_char == SN_CHAR_ID_AMY) {
        return OBJ_SPR_ITEMBOX_1UP_AMY;
    }
    return OBJ_SPR_ITEMBOX_1UP;
}

/* Isolated DV-001 Hidden Chaos Emerald (IA 102) helper so step_sbz_interactable stays compact */
static void step_ia_hidden_emerald(SnEntityWorld *w, SnPlayerState *p, const SnActDesc *act,
                                   sn_u16 idx, sn_s16 ix, sn_s16 iy,
                                   sn_s16 px, sn_s16 py, sn_s16 dx, sn_s16 dy,
                                   sn_u8 on_screen, sn_u8 anim_tick) {
    sn_u32 byte_idx = (sn_u32)(idx >> 3);
    sn_u8  mask;
    sn_u16 act_bit;
    sn_u8  banked;

    if (byte_idx >= SN_BITS_IA_BYTES) {
        return;
    }
    /* Retail SA1 special_spring.c:29: IA 102 does not spawn in Time Attack */
    if (p->time_attack_mode != 0u) {
        return;
    }
    mask = (sn_u8)(1u << (idx & 7u));
    if ((w->checkpoint_hit[byte_idx] & mask) != 0u) {
        return;
    }
    act_bit = (act->act_index < 16u) ? (sn_u16)(1u << act->act_index) : 0u;
    banked = (sn_u8)((act->emerald_bit >= 7u) || ((p->act_emeralds_mask & act_bit) != 0u));
    if (banked) {
        sn_s16 pox = (sn_s16)(p->off_x ? p->off_x : 6);
        sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
        sn_s16 mdy = (sn_s16)(py - (iy - 14));
        sn_u8  hb_hit;
        sn_u8  atk_hit;
        sn_u8  air_stomp;

        if (on_screen) {
            sn_entities_add_draw(w, ix, (sn_s16)(iy + 4), itembox_1up_spr(p->active_char), 0u);
        }
        hb_hit = (sn_u8)(px + pox >= (sn_s16)(ix - 13) && px - pox <= (sn_s16)(ix + 13) &&
                         py + poy >= (sn_s16)(iy - 24) && py - poy <= (sn_s16)(iy + 4));
        atk_hit = (sn_u8)(sn_player_is_attacking(p) &&
                          ((!p->in_air && dx >= -24 && dx <= 24 && mdy >= -24 && mdy <= 18) ||
                           (p->in_air && (hb_hit || (dx >= -18 && dx <= 18 && mdy >= -22 && mdy <= 18)))));
        air_stomp = (sn_u8)(p->in_air && hb_hit && p->qSpeedAirY >= 0 && py <= (sn_s16)(iy - 10));
        if (!p->hurt_air && p->dead_timer == 0u && (atk_hit || air_stomp)) {
            w->checkpoint_hit[byte_idx] |= mask;
            sn_entities_spawn_particle(w, ix, (sn_s16)(iy - 12), OBJ_SPR_EXPLOSION, 16u);
            sn_sfx_play(SN_SFX_POP);
            if (p->in_air && p->qSpeedAirY > 0) {
                p->qSpeedAirY = (sn_s16)(-p->qSpeedAirY);
            }
            if (p->lives < 9u) {
                p->lives++;
            }
            sn_sfx_play(SN_SFX_1UP);
        }
    } else {
        sn_s16 bob = (sn_s16)(SN_SIN_24_8((sn_u8)(anim_tick << 2)) >> 7);
        sn_s16 ey = (sn_s16)(iy - 4 + bob);
        if (on_screen) {
            sn_entities_add_draw(w, ix, ey, OBJ_SPR_CHAOS_EMERALD, 0u);
            if ((anim_tick & 15u) == 0u) {
                sn_s16 spx = (sn_s16)(ix + ((anim_tick & 16u) ? 6 : -6));
                sn_entities_spawn_particle(w, spx, (sn_s16)(ey - 10), OBJ_SPR_SUPER_SPARKLE, 10u);
            }
        }
        if (!p->hurt_air && p->dead_timer == 0u &&
            dx >= -16 && dx <= 16 && dy >= -24 && dy <= 10) {
            w->checkpoint_hit[byte_idx] |= mask;
            (void)sn_player_collect_hidden_emerald(p, act->act_index, act->emerald_bit);
            sn_entities_spawn_particle(w, ix, (sn_s16)(ey - 8), OBJ_SPR_SUPER_SPARKLE, 16u);
            sn_entities_spawn_particle(w, (sn_s16)(ix - 8), (sn_s16)(ey - 12), OBJ_SPR_SUPER_SPARKLE, 14u);
            sn_entities_spawn_particle(w, (sn_s16)(ix + 8), (sn_s16)(ey - 12), OBJ_SPR_SUPER_SPARKLE, 14u);
            sn_sfx_play(SN_SFX_EMERALD);
        }
    }
}

/* Isolated Zone 2 (Secret Base) & shared tube/track interactable dispatcher */
static sn_u8 step_sbz_interactable(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx, sn_u16 idx,
                                   sn_u8 itype, sn_s16 ix, sn_s16 iy,
                                   sn_s16 px, sn_s16 py, sn_s16 dx, sn_s16 dy,
                                   sn_u8 on_screen, sn_u8 anim_tick) {
    const SnActDesc *act = w->act;
    sn_s16 min_x = (sn_s16)(p->cam_x - 32);
    sn_s16 max_x = (sn_s16)(p->cam_x + SN_VIRT_W + 32);
    sn_s16 min_y = (sn_s16)(p->cam_y - 32);
    sn_s16 max_y = (sn_s16)(p->cam_y + SN_VIRT_H + 32);
    sn_u8  stood = 0u;

    switch (itype) {
        case SN_IA_CONVEYOR_BELT: {
            /* SA1 conveyor_belt_movement.c:
             *   ZONE_4 (IMZ): Task_SlowingSnow reduces qSpeedGround by 5% each frame: Div(qSpeed * 95, 100)
             *   Other zones:  Task_ConveyorBeltMvt shifts +/-Q(0.625) with wall probe */
            sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
            sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
            if (act->zone_id == SN_ZONE_IMZ) {
                if (!p->in_air && !p->ia_override &&
                    px >= ix && px <= (sn_s16)(ix + bw) &&
                    py >= iy && py <= (sn_s16)(iy + bh)) {
                    sn_s16 gs = p->qSpeedGround;
                    sn_u16 ag = (gs < 0) ? (sn_u16)(-gs) : (sn_u16)gs;
                    sn_u16 ng = (sn_u16)(ag - (sn_u16)((ag + 19u) / 20u));
                    p->qSpeedGround = (gs < 0) ? (sn_s16)(0 - (sn_s16)ng) : (sn_s16)ng;
                }
            } else if (!p->in_air && !p->ia_override &&
                px >= ix && px <= (sn_s16)(ix + bw) &&
                py >= iy && py <= (sn_s16)(iy + bh)) {
                sn_s32 wd;
                sn_s32 cur_x;
                sn_s32 cur_y = (sn_s32)(p->qWorldY >> 8);
                if (act->ia_d0[idx] != 0) {
                    p->qWorldX += 0x00A0;
                    cur_x = (sn_s32)(p->qWorldX >> 8);
                    wd = sn_coll_probe_1tile(tctx, cur_x + 8, cur_y, (sn_u32)p->layer, 8, SN_PROBE_HEIGHT_X);
                    if (wd < 0) {
                        p->qWorldX += SN_Q(wd);
                    }
                } else {
                    p->qWorldX -= 0x00A0;
                }
                cur_x = (sn_s32)(p->qWorldX >> 8);
                wd = sn_coll_probe_1tile(tctx, cur_x - 8, cur_y, (sn_u32)p->layer, -8, SN_PROBE_HEIGHT_X);
                if (wd < 0) {
                    p->qWorldX -= SN_Q(wd);
                }
            }
            break;
        }

        case SN_IA_TOGGLE_VISIBILITY: {
            /* Retail toggle_player_visibility.c: hides Sonic behind SBZ FG drop tubes via K2GE SPR_BEHIND */
            sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
            sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
            if (bw < 8) bw = 24;
            if (bh < 8) bh = 32;
            if (px >= ix && px <= (sn_s16)(ix + bw) && py >= iy && py <= (sn_s16)(iy + bh)) {
                p->hidden = (act->ia_d0[idx] != 0) ? 1u : 0u;
            }
            break;
        }

        case SN_IA_HOOK_RAIL:
            /* Source: SA1 EU ROM Task_HookRail hitbox (-7, 12, 7, 42) */
            if (on_screen &&
                !((w->ride_kind == 1u || w->ride_kind == 6u) && w->ride_ia_idx == idx)) {
                sn_entities_add_draw(w, ix, iy, OBJ_SPR_SBZ_HOOK_RAIL, 0u);
            }
            if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u) {
                sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
                sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
                if (px + ox >= ix - 7 && px - ox <= ix + 7 &&
                    py + oy >= iy + 12 && py - oy <= iy + 42) {
                    sn_s16 spd = p->in_air ? p->qSpeedAirX : p->qSpeedGround;
                    sn_s16 abs_s = (spd < 0) ? (sn_s16)(-spd) : spd;
                    w->ride_ia_idx = idx;
                    w->ride_ox = ix;
                    w->ride_oy = iy;
                    w->ride_substate = 0u;
                    w->ride_qvel = 0;
                    p->ia_override = 1u;
                    p->in_air = 0u;
                    sn_player_clear_grinding(p);
                    p->rolling = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    set_shift_offsets(p, 6, 14);
                    p->anim_frame = ((anim_tick >> 3) & 1u) ? SN_FRAME_HANG1 : SN_FRAME_HANG0;
                    if (act->ia_d0[idx] == 0) {
                        w->ride_kind = 6u;
                        w->ride_qacc = (sn_s16)(-abs_s);
                        p->hanging = 1u;
                        p->on_platform = 0u;
                        p->facing_left = 1u;
                        p->qWorldX = SN_Q(ix);
                        p->qWorldY = SN_Q(iy + 36);
                    } else {
                        if (abs_s < 0x0100) abs_s = 0x0100;
                        w->ride_kind = 1u;
                        w->ride_qacc = abs_s;
                        p->hanging = 0u;
                        p->on_platform = 1u;
                        p->facing_left = 0u;
                        p->qWorldX = SN_Q(ix - 6);
                        p->qWorldY = SN_Q(iy + 36);
                    }
                    sn_sfx_play(SN_SFX_BOOSTER);
                }
            }
            break;

        case SN_IA_SWINGING_HOOK: {
            /* ref: sa2-main (unverified) swinging_hook.c: d0 adds 180-deg phase; hangs until Jump dismount */
            sn_u8  phase = (act->ia_d0[idx] != 0) ? 128u : 0u;
            sn_s16 hx = swing_hook_x(ix, anim_tick, phase);
            sn_s16 hy = swing_hook_y(ix, iy, hx);
            if (hx >= min_x && hx <= max_x && hy >= min_y && hy <= max_y &&
                (w->ride_kind != 2u || w->ride_ia_idx != idx)) {
                sn_entities_add_draw(w, hx, hy, OBJ_SPR_SBZ_SWING_HOOK, 0u);
            }
            if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u &&
                px >= (sn_s16)(hx - 18) && px <= (sn_s16)(hx + 18) &&
                py >= (sn_s16)(hy - 16) && py <= (sn_s16)(hy + 26)) {
                w->ride_kind = 2u;
                w->ride_ia_idx = idx;
                w->ride_ox = ix;
                w->ride_oy = iy;
                w->ride_substate = phase;
                p->ia_override = 1u;
                p->in_air = 0u;
                p->hanging = 1u;
                sn_player_clear_grinding(p);
                p->rolling = 0u;
                p->qWorldX = SN_Q(hx);
                p->qWorldY = SN_Q(hy + 18);
                sn_sfx_play(SN_SFX_SPRING);
            }
            break;
        }

        case SN_IA_SECURITY_GATE: {
            /* ref: sa2-main (unverified) security_gate.c: d0==1 triggers TO THE RIGHT after passing, slams 48px in 8f */
            SnPlatState *pl = find_or_alloc_plat(w, idx);
            sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
            sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
            sn_s16 unk3e = (act->ia_d0[idx] == 0) ? (sn_s16)(bw - 10) : -10;
            sn_s16 trig_l = (sn_s16)(ix - unk3e);
            sn_s16 trig_r = (sn_s16)(trig_l + bw);
            sn_s16 gy = iy;
            if (pl) {
                if (pl->state == 0u && px >= trig_l && px <= trig_r &&
                    py >= iy && py <= (sn_s16)(iy + bh)) {
                    pl->state = 1u;
                    pl->timer = 8u;
                    pl->fall_y = 0;
                } else if (pl->state == 1u) {
                    if (pl->timer > 0u) {
                        pl->timer--;
                        pl->fall_y = (sn_s16)(pl->fall_y + 6);
                    }
                    if (pl->timer == 0u || pl->fall_y >= 48) {
                        pl->fall_y = 48;
                        pl->state = 2u;
                    }
                }
                gy = (sn_s16)(iy + pl->fall_y);
            }
            if (on_screen) {
                sn_entities_add_draw(w, ix, gy, OBJ_SPR_SBZ_SEC_GATE, 0u);
            }
            /* Once closed (state 2), acts as a solid vertical barrier centered at ix */
            if (pl && pl->state == 2u && !p->ia_override &&
                py >= (sn_s16)(iy - 4) && py <= (sn_s16)(gy + 8)) {
                if (px >= (sn_s16)(ix - 14) && px < ix) {
                    p->qWorldX = SN_Q(ix - 14);
                    if (p->qSpeedGround > 0) p->qSpeedGround = 0;
                    if (p->qSpeedAirX > 0) p->qSpeedAirX = 0;
                } else if (px >= ix && px <= (sn_s16)(ix + 14)) {
                    p->qWorldX = SN_Q(ix + 14);
                    if (p->qSpeedGround < 0) p->qSpeedGround = 0;
                    if (p->qSpeedAirX < 0) p->qSpeedAirX = 0;
                }
            }
            break;
        }

        case SN_IA_SWING_ROPE: {
            /* ref: sa2-main (unverified) swing_rope.c: horizontal sliding trapeze bar with Jump +/-Q(6.75) launch */
            sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
            sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
            sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
            sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
            if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u &&
                px >= bl && px <= br && py >= bt && py <= bb) {
                sn_s16 init_v = (p->in_air ? p->qSpeedAirX : p->qSpeedGround) >> 1;
                if (init_v < 0x00E8) init_v = 0x00E8;
                w->ride_kind = 5u;
                w->ride_ia_idx = idx;
                w->ride_ox = bl;
                w->ride_tx = br;
                w->ride_oy = iy;
                w->ride_qacc = init_v;
                w->ride_timer = 0u;
                p->ia_override = 1u;
                p->in_air = 0u;
                p->rolling = 1u;
                sn_player_clear_grinding(p);
                p->qWorldY = SN_Q(iy + 1);
                sn_sfx_play(SN_SFX_BOOSTER);
            }
            break;
        }

        case SN_IA_STEAM_EXHAUST: {
            /* ref: sa2-main sa1 steam_exhaust.c: 160-frame cycle, -84 px lid lift + steam hazard.
             * w->steam_tick was already incremented for this frame at top of sn_entities_step(). */
            sn_u8  st = (w->steam_tick == 0u) ? 159u : (sn_u8)(w->steam_tick - 1u);
            sn_s32 lid_acc = steam_lid_acc(st);
            sn_s16 lid_y = (sn_s16)(iy + steam_lid_y(st));
            if (on_screen || (ix >= min_x && ix <= max_x && lid_y >= min_y && lid_y <= max_y)) {
                if (st >= 5u && st <= 52u) {
                    sn_entities_add_draw(w, ix, iy, OBJ_SPR_SBZ_STEAM_JET, 0u);
                }
                sn_entities_add_draw(w, ix, (sn_s16)(lid_y - 14), OBJ_SPR_SBZ_STEAM_LID, 0u);
            }
            if (!p->ia_override) {
                /* Source: SA1 EU ROM Task_SteamExhaust hitbox (-11, -8, 11, 0) */
                sn_u8 base_hit = coll_player_platform(p, ix, iy, -11, -8, 11, 0);
                if (base_hit & 1u) {
                    stood = 1u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                }
                if (!(base_hit & (4u | 8u)) && (!p->in_air || p->qSpeedAirY >= 0)) {
                    sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
                    sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
                    /* Source: SA1 EU ROM Task_SteamExhaust2 s2.hb0 (-10, -21, 10, -7); draw offset -14 aligns dy=[-7..0] sprite */
                    sn_s16 lid_top = (sn_s16)(lid_y - 21);
                    sn_s16 lid_bot = (sn_s16)(lid_y - 7);
                    /* SA1 steam_exhaust.c:193-207: carry riding player by qLidAcceleration while unk74 is set */
                    if (w->steam_ride_idx == idx) {
                        p->qWorldY += lid_acc;
                        py = (sn_s16)(p->qWorldY >> 8);
                        if (p->in_air ||
                            !(px + ox >= ix - 10 && px - ox <= ix + 10 &&
                              py + oy >= lid_top && py - oy <= lid_bot)) {
                            w->steam_ride_idx = 0xFFFFu;
                        }
                    }
                    if (px + ox > ix - 10 && px - ox < ix + 10 &&
                        py + oy >= lid_top && py - oy <= lid_bot && py <= lid_bot) {
                        p->qWorldY = (p->qWorldY & 0xFF) + SN_Q(lid_top - oy + 1);
                        if (p->in_air) {
                            p->qSpeedGround = p->qSpeedAirX;
                        }
                        w->steam_ride_idx = idx;
                        p->qSpeedAirY = 0;
                        p->on_platform = 1u;
                        p->in_air = 0u;
                        p->jumping = 0u;
                        p->rolling = 0u;
                        p->off_x = 6;
                        p->off_y = 14;
                        stood = 1u;
                        p->rotation = 0u;
                        p->ground_mode = 0u;
                    } else if (st >= 6u && st <= 52u && dx >= -16 && dx <= 16 &&
                               py > (sn_s16)(lid_y + 4) && py <= (sn_s16)(iy + 4)) {
                        sn_entities_hurt_player(w, p, ix);
                    }
                } else if (st >= 6u && st <= 52u && dx >= -16 && dx <= 16 &&
                           py > (sn_s16)(lid_y + 4) && py <= (sn_s16)(iy + 4)) {
                    sn_entities_hurt_player(w, p, ix);
                }
            }
            break;
        }

        case SN_IA_CRANE_CLAW: {
            /* SA1 crane_claw_and_lift.c + live GBA SA1 trace: claw hangs to iy+104 (grabs at py<=iy+104),
             * snaps to iy+104, lifts 48px to iy+56, carries d2*8 right */
            sn_s16 cy = (sn_s16)(iy + 48);
            sn_s16 claw_y = (sn_s16)(iy + 88);
            if (ix >= min_x && ix <= max_x && claw_y >= min_y && claw_y <= max_y &&
                (w->ride_kind != 3u || w->ride_ia_idx != idx)) {
                sn_entities_add_draw(w, ix, claw_y, OBJ_SPR_SBZ_CRANE_CLAW, 0u);
            }
            if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u &&
                dx >= -20 && dx <= 20 && py >= (sn_s16)(cy - 8) && py <= (sn_s16)(iy + 104)) {
                sn_s16 span = (sn_s16)act->ia_d2[idx] * 8;
                if (span < 64) span = 240;
                w->ride_kind = 3u;
                w->ride_ia_idx = idx;
                w->ride_substate = 0u;
                w->ride_timer = 4u;
                w->ride_ox = ix;
                w->ride_oy = iy;
                w->ride_tx = (sn_s16)(ix + span);
                p->ia_override = 1u;
                p->in_air = 0u;
                p->hanging = 1u;
                sn_player_clear_grinding(p);
                p->rolling = 0u;
                p->facing_left = 0u;
                p->qWorldX = SN_Q(ix);
                p->qWorldY = SN_Q(iy + 104);
                sn_sfx_play(SN_SFX_BOOSTER);
            }
            break;
        }

        case SN_IA_SBZ_FORCE_SPIN:
            /* SA1 096.c:30-41: +-8 box and rolling shift offsets (6, 9) */
            if (dx >= -8 && dx <= 8 && dy >= -8 && dy <= 8) {
                p->rolling = 1u;
                set_shift_offsets(p, 6, 9);
            }
            break;

        case SN_IA_HIDDEN_EMERALD:
            step_ia_hidden_emerald(w, p, act, idx, ix, iy, px, py, dx, dy, on_screen, anim_tick);
            break;

        case SN_IA_LAVA: {
            /* ref: sa2-main (unverified) lava.c: d0!=0 instant death, d0==0 normal damage unless invincible */
            sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
            sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
            if (w->ride_kind == 0u && !p->ia_override && px >= ix && px <= (sn_s16)(ix + bw) &&
                py >= iy && py <= (sn_s16)(iy + bh)) {
                if (act->ia_d0[idx] != 0) {
                    p->dead_timer = 1u;
                } else if (p->invinc_timer == 0u && !p->hurt_air) {
                    sn_entities_hurt_player(w, p, ix);
                    if (p->dead_timer == 0u && p->hurt_air) {
                        p->qSpeedAirY = -0x0580;
                        p->in_air = 1u;
                    }
                }
            }
            break;
        }

        case SN_IA_SBZ_DROP_PIPE: {
            /* SA1 marble_track.c:209-315 (IA 66): chains inside ride_kind=10 with +0x2A gravity & u2*3 frames */
            sn_u8 node_ord = (sn_u8)act->ia_d1[idx];
            sn_u8 enter_chain = (sn_u8)(w->ride_kind == 10u && w->ride_ia_idx != idx &&
                w->ride_node_order < node_ord && dx >= -12 && dx <= 12 && dy >= -12 && dy <= 12);
            sn_u8 enter_free = (sn_u8)(w->ride_kind == 0u && w->ride_cooldown == 0u &&
                node_ord == 0u && dx >= -18 && dx <= 18 && dy >= -36 && dy <= 16);
            if (!p->hurt_air && p->dead_timer == 0u && (enter_chain || enter_free)) {
                sn_s16 drop_h = (sn_s16)act->ia_d0[idx] * 8;
                sn_s16 max_f = (sn_s16)((sn_u16)act->ia_d2[idx] * 3u);
                if (drop_h < 32) drop_h = 128;
                if (max_f < 15) max_f = 90;
                if (max_f > 250) max_f = 250;
                w->ride_kind = 10u;
                w->ride_substate = 4u;
                w->ride_ia_idx = idx;
                w->ride_node_order = node_ord;
                w->ride_ox = ix;
                w->ride_oy = iy;
                w->ride_tx = 0;
                w->ride_ty = drop_h;
                w->ride_qacc = max_f;
                w->ride_qvel = 0;
                w->ride_timer = 0u;
                p->ia_override = 1u;
                p->in_air = 1u;
                p->rolling = 1u;
                p->jumping = 0u;
                p->on_platform = 0u;
                sn_player_clear_grinding(p);
                p->qWorldY = SN_Q(iy);
                p->qSpeedAirX = 0;
                p->qSpeedAirY = 0;
                p->qSpeedGround = 0;
                sn_sfx_play(SN_SFX_SPRING);
            }
            break;
        }

        case SN_IA_PIPE_ENTRANCE: {
            /* SA1 pipe.c (IA 110): enters pipe network with monotonic u3 order = 0 */
            sn_u8 u2 = act->ia_d2[idx];
            if (on_screen) {
                sn_u8 pspr;
                if (act->act_index == SN_ACT_Z6_1) {
                    pspr = (u2 >= 2u) ? OBJ_SPR_Z6_PIPE_A1_ENH : OBJ_SPR_Z6_PIPE_A1_ENV;
                } else if (act->act_index == SN_ACT_Z6_2) {
                    pspr = (u2 >= 2u) ? OBJ_SPR_Z6_PIPE_A2_ENH : OBJ_SPR_Z6_PIPE_A2_ENV;
                } else {
                    pspr = (act->ia_d0[idx] != 0) ? OBJ_SPR_SBZ_PIPE_H : OBJ_SPR_SBZ_PIPE_V;
                }
                sn_entities_add_draw(w, ix, iy, pspr, 0u);
            }
            if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u) {
                sn_u8 enter_ok = 0u;
                if (act->zone_id == SN_ZONE_Z6) {
                    /* SA1 pipe.c:100-338: exact ROM hitboxes + Coll_Player_Platform face mask + 90f Q(1.5) glide */
                    sn_u8 grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
                    sn_s32 save_qx = p->qWorldX;
                    sn_s32 save_qy = p->qWorldY;
                    sn_s8 hl, ht, hr, hb;
                    sn_u8 hit;
                    if (u2 == 0u || u2 == 1u) {
                        sn_u8 yflip;
                        sn_u8 want_top;
                        if (act->act_index == SN_ACT_Z6_2) {
                            hl = -27; ht = -44; hr = 27; hb = 45;
                            yflip = (u2 == 0u) ? 1u : 0u;
                            want_top = (u2 != 0u) ? grav_inv : (sn_u8)(!grav_inv);
                        } else {
                            hl = -19; ht = -27; hr = 21; hb = 46;
                            yflip = (u2 != 0u) ? 1u : 0u;
                            want_top = (u2 != 0u) ? (sn_u8)(!grav_inv) : grav_inv;
                        }
                        if (yflip) {
                            sn_s8 tmp = ht;
                            ht = (sn_s8)(-hb);
                            hb = (sn_s8)(-tmp);
                        }
                        hit = coll_player_platform(p, ix, iy, hl, ht, hr, hb);
                        if (want_top ? ((hit & 1u) != 0u) : ((hit & 2u) != 0u)) {
                            enter_ok = 1u;
                        }
                    } else {
                        if (act->act_index == SN_ACT_Z6_2) {
                            hl = -52; ht = -28; hr = 51; hb = 36;
                        } else {
                            hl = -26; ht = -19; hr = 47; hb = 21;
                        }
                        if ((u2 & 1u) != 0u) {
                            sn_s8 tmp = hl;
                            hl = (sn_s8)(-hr);
                            hr = (sn_s8)(-tmp);
                        }
                        hit = coll_player_platform(p, ix, iy, hl, ht, hr, hb);
                        if (((hit & 8u) != 0u && u2 == 2u) || ((hit & 4u) != 0u && u2 == 3u)) {
                            enter_ok = 1u;
                        }
                    }
                    if (enter_ok) {
                        w->ride_kind = 4u;
                        w->ride_substate = 2u;
                        w->ride_ia_idx = idx;
                        w->ride_node_order = 0u;
                        w->ride_timer = 90u;
                        w->ride_ox = ix;
                        w->ride_oy = iy;
                        w->ride_tx = (sn_s16)act->ia_d0[idx] * 8;
                        w->ride_ty = (sn_s16)act->ia_d1[idx] * 8;
                        p->ia_override = 1u;
                        p->on_platform = 0u;
                        p->pushing = 0u;
                        p->in_air = (u2 >= 2u) ? 1u : 0u;
                        p->rolling = 1u;
                        p->qWorldX = save_qx;
                        p->qWorldY = save_qy;
                        p->qSpeedAirX = 0;
                        p->qSpeedAirY = 0;
                        p->qSpeedGround = 0;
                        p->off_x = 6;
                        if (p->off_y != 14) {
                            sn_s8 cur_y = p->off_y ? p->off_y : 14;
                            p->qWorldY += grav_inv ? SN_Q(14 - (sn_s32)cur_y) : SN_Q((sn_s32)cur_y - 14);
                            p->off_y = 14;
                        }
                        sn_sfx_play(SN_SFX_BOOSTER);
                    }
                } else if (dx >= -20 && dx <= 20 && dy >= -52 && dy <= 24) {
                    w->ride_kind = 4u;
                    w->ride_substate = 0u;
                    w->ride_ia_idx = idx;
                    w->ride_node_order = 0u;
                    w->ride_tx = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                    w->ride_ty = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                    p->ia_override = 1u;
                    p->on_platform = 0u;
                    p->in_air = 0u;
                    p->rolling = 1u;
                    p->qWorldX = SN_Q(ix);
                    p->qWorldY = SN_Q(iy);
                    sn_sfx_play(SN_SFX_BOOSTER);
                }
            }
            break;
        }

        case SN_IA_TRACK:
            /* ref: sa2-main (unverified) track.c (IA 106): direct entry on u3==0 (CPZ spiral tubes) OR
             * monotonic u3 chaining while riding (CPZ spiral tubes & SBZ pipe bends). */
            if (!p->hurt_air && p->dead_timer == 0u &&
                ((w->ride_kind == 0u && w->ride_cooldown == 0u && act->ia_d3[idx] == 0u) ||
                 (w->ride_kind == 4u && w->ride_ia_idx != idx && w->ride_node_order < act->ia_d3[idx])) &&
                dx >= -12 && dx <= 12 && dy >= -12 && dy <= 12) {
                sn_u8 dur = act->ia_d2[idx];
                if (dur == 0u) dur = 10u;
                w->ride_kind = 4u;
                w->ride_substate = 1u;
                w->ride_ia_idx = idx;
                w->ride_node_order = act->ia_d3[idx];
                w->ride_ox = ix;
                w->ride_oy = iy;
                w->ride_tx = (sn_s16)act->ia_d0[idx] * 8;
                w->ride_ty = (sn_s16)act->ia_d1[idx] * 8;
                w->ride_qacc = (sn_s16)dur;
                w->ride_timer = 0u;
                p->ia_override = 1u;
                p->in_air = 1u;
                p->rolling = 1u;
                p->jumping = 0u;
                p->on_platform = 0u;
                sn_player_clear_grinding(p);
                p->qWorldX = SN_Q(ix);
                p->qWorldY = SN_Q(iy);
                p->qSpeedAirX = 0;
                p->qSpeedAirY = 0;
                p->qSpeedGround = 0;
                sn_sfx_play(SN_SFX_BOOSTER);
            }
            break;

        case SN_IA_PIPE_EXIT:
            /* ref: sa2-main (unverified) pipe.c (IA 111): direction from u2 (0=down, 1=up, 2=right, 3=left), speed d1*64 */
            if (on_screen) {
                sn_u8 pspr;
                if (act->act_index == SN_ACT_Z6_1) {
                    pspr = (act->ia_d2[idx] >= 2u) ? OBJ_SPR_Z6_PIPE_A1_EXH : OBJ_SPR_Z6_PIPE_A1_EXV;
                } else if (act->act_index == SN_ACT_Z6_2) {
                    pspr = (act->ia_d2[idx] >= 2u) ? OBJ_SPR_Z6_PIPE_A2_EXH : OBJ_SPR_Z6_PIPE_A2_EXV;
                } else {
                    pspr = (act->ia_d2[idx] >= 2u) ? OBJ_SPR_SBZ_PIPE_H : OBJ_SPR_SBZ_PIPE_V;
                }
                sn_entities_add_draw(w, ix, iy, pspr, 0u);
            }
            if (act->zone_id == SN_ZONE_Z6) {
                sn_u8 edir = act->ia_d2[idx];
                sn_s8 hl, ht, hr, hb;
                if (edir == 0u || edir == 1u) {
                    if (act->act_index == SN_ACT_Z6_2) {
                        hl = -27; ht = -44; hr = 27; hb = 45;
                    } else {
                        hl = -19; ht = -27; hr = 21; hb = 46;
                    }
                } else {
                    if (act->act_index == SN_ACT_Z6_2) {
                        hl = -52; ht = -28; hr = 51; hb = 36;
                    } else {
                        hl = -26; ht = -19; hr = 47; hb = 21;
                    }
                }
                if (w->ride_kind == 4u && w->ride_node_order < act->ia_d3[idx]) {
                    sn_s16 pox = (sn_s16)(p->off_x ? p->off_x : 6);
                    sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
                    if (px + pox >= (sn_s16)(ix + (sn_s16)hl) && px - pox <= (sn_s16)(ix + (sn_s16)hr) &&
                        py + poy >= (sn_s16)(iy + (sn_s16)ht) && py - poy <= (sn_s16)(iy + (sn_s16)hb)) {
                        sn_s16 espeed = (sn_s16)act->ia_d1[idx] * 64;
                        sn_s16 evx = 0;
                        sn_s16 evy = 0;
                        if (edir == 0u) evy = espeed;
                        else if (edir == 1u) evy = (sn_s16)(-espeed);
                        else if (edir == 3u) evx = (sn_s16)(-espeed);
                        else evx = espeed;
                        w->ride_kind = 8u;
                        w->ride_substate = 1u;
                        w->ride_ia_idx = idx;
                        w->ride_node_order = 0x7Fu;
                        w->ride_timer = 0u;
                        w->ride_qacc = evx;
                        w->ride_ty = evy;
                        p->ia_override = 1u;
                        p->on_platform = 0u;
                        p->in_air = 0u;
                        p->pushing = 0u;
                        p->rolling = 1u;
                        p->qWorldX = SN_Q(ix);
                        p->qWorldY = SN_Q(iy);
                        p->qSpeedAirX = 0;
                        p->qSpeedAirY = 0;
                        p->qSpeedGround = 0;
                        sn_sfx_play(SN_SFX_SPRING);
                    }
                } else if (!p->ia_override && p->dead_timer == 0u) {
                    coll_player_platform(p, ix, iy, hl, ht, hr, hb);
                }
            } else if (w->ride_kind == 4u &&
                (act->ia_d3[idx] == 0u || w->ride_node_order < act->ia_d3[idx]) &&
                dx >= -14 && dx <= 14 && dy >= -14 && dy <= 14) {
                sn_s16 espeed = (sn_s16)act->ia_d1[idx] * 64;
                sn_u8  edir = act->ia_d2[idx];
                sn_s16 evx = 0;
                sn_s16 evy = 0;
                if (espeed < 0x0500) espeed = 0x0600;
                if (espeed > 0x0900) espeed = 0x0900;
                if (edir == 0u) {
                    evy = espeed;
                } else if (edir == 1u) {
                    evy = (sn_s16)(-espeed);
                } else if (edir == 3u) {
                    evx = (sn_s16)(-espeed);
                    p->facing_left = 1u;
                } else {
                    evx = espeed;
                    p->facing_left = 0u;
                }
                w->ride_kind = 8u;
                w->ride_ia_idx = idx;
                w->ride_timer = 6u;
                w->ride_qacc = evx;
                w->ride_ty = evy;
                p->ia_override = 1u;
                p->in_air = 1u;
                p->rolling = 1u;
                p->qWorldX = SN_Q(ix);
                p->qWorldY = SN_Q(iy);
                p->qSpeedAirX = evx;
                p->qSpeedAirY = evy;
                p->qSpeedGround = evx;
                sn_sfx_play(SN_SFX_SPRING);
            }
            break;

        default:
            break;
    }
    return stood;
}

static void step_active_skating_stone(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx) {
    sn_s16 sx = (sn_s16)(w->stone_qx >> 8);
    sn_s16 sy = (sn_s16)(w->stone_qy >> 8);
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 min_x = (sn_s16)(p->cam_x - 32);
    sn_s16 max_x = (sn_s16)(p->cam_x + SN_VIRT_W + 32);
    sn_s16 min_y = (sn_s16)(p->cam_y - 32);
    sn_s16 max_y = (sn_s16)(p->cam_y + SN_VIRT_H + 32);
    sn_s32 prev_qx = w->stone_qx;
    sn_u8  rot = 0u;
    sn_s32 res;
    sn_s32 wres;
    sn_u8  shatter = 0u;
    sn_u8  jmask = p->control_swap ? SN_IN_A : SN_IN_B;

    if (p->dead_timer > 0u || p->hurt_air ||
        sx < (sn_s16)(p->cam_x - 160) || sx > (sn_s16)(p->cam_x + SN_VIRT_W + 160) ||
        sy < (sn_s16)(p->cam_y - 160) || sy > (sn_s16)(p->cam_y + SN_VIRT_H + 160)) {
        w->stone_state = 0u;
        w->stone_riding = 0u;
        w->stone_ia_idx = 0xFFFFu;
        return;
    }

    if (w->stone_state == 2u) {
        /* Airborne: SA1 Q(32/256) gravity */
        res = sn_coll_raycast_3tile_rot(tctx, (sn_s32)sy, (sn_s32)sx, (sn_u32)p->layer, 8, &rot, SN_PROBE_HEIGHT_Y_ROT);
        if (res >= 0) {
            w->stone_qvy = (sn_s16)(w->stone_qvy + 0x0020);
        } else {
            w->stone_qy += SN_Q(res);
            w->stone_qvy = 0;
            w->stone_state = 1u;
            if (w->stone_bounces > 0u) {
                w->stone_bounces--;
            } else {
                shatter = 1u;
            }
        }
    } else {
        /* Ground slide: slope accel COS(rot*4)/1440 */
        res = sn_coll_raycast_3tile_rot(tctx, (sn_s32)sy, (sn_s32)sx, (sn_u32)p->layer, 8, &rot, SN_PROBE_HEIGHT_Y_ROT);
        if (res > 5) {
            sn_s16 absv = (w->stone_qvx < 0) ? (sn_s16)(-w->stone_qvx) : w->stone_qvx;
            w->stone_qvy = (sn_s16)(w->stone_qvy + (sn_s16)(((sn_u16)absv << 1) / 5u));
            w->stone_state = 2u;
        } else {
            sn_s16 cv = SN_COS((sn_u16)(((sn_u16)rot << 2) & 0x3FFu));
            sn_s16 dv = (cv < 0)
                ? (sn_s16)(0 - (sn_s16)(((sn_u16)(-cv)) / 1440u))
                : (sn_s16)(((sn_u16)cv) / 1440u);
            if (w->stone_dir != 0u) {
                w->stone_qvx = (sn_s16)(w->stone_qvx - dv);
            } else {
                w->stone_qvx = (sn_s16)(w->stone_qvx + dv);
            }
            if (w->stone_qvx > 0x0600) w->stone_qvx = 0x0600;
            else if (w->stone_qvx < -0x0600) w->stone_qvx = -0x0600;
            w->stone_qy += SN_Q(res + 3);
        }
    }

    w->stone_qx += (sn_s32)w->stone_qvx * 2;
    w->stone_qy += (sn_s32)w->stone_qvy;
    sx = (sn_s16)(w->stone_qx >> 8);
    sy = (sn_s16)(w->stone_qy >> 8);

    /* Forward wall probe triggers shatter */
    wres = sn_coll_raycast_3tile_rot(tctx, (sn_s32)(sx + (w->stone_dir ? -18 : 18)), (sn_s32)(sy - 16),
                                      (sn_u32)p->layer, w->stone_dir ? -8 : 8, (sn_u8 *)0, SN_PROBE_HEIGHT_X);
    if (wres < 0) {
        shatter = 1u;
    }

    if (shatter) {
        sn_u16 sidx = w->stone_ia_idx;
        sn_u32 ibyte = (sn_u32)(sidx >> 3);
        if (ibyte < (sn_u32)SN_BITS_IA_BYTES) {
            sn_u8 mask = (sn_u8)(1u << (sidx & 7u));
            sn_u8 cur = w->checkpoint_hit[ibyte];
            w->checkpoint_hit[ibyte] = (sn_u8)(cur | mask);
        }
        if (w->stone_riding) {
            p->qSpeedAirY = -0x0300;
            p->qSpeedAirX = w->stone_qvx;
            p->qSpeedGround = w->stone_qvx;
            p->in_air = 1u;
            p->jumping = 0u;
            p->rolling = 1u;
            p->on_platform = 0u;
        }
        sn_entities_spawn_particle(w, sx, (sn_s16)(sy - 12), OBJ_SPR_EXPLOSION, 14u);
        sn_sfx_play(SN_SFX_POP);
        w->stone_state = 0u;
        w->stone_riding = 0u;
        w->stone_ia_idx = 0xFFFFu;
        return;
    }

    if (w->stone_riding) {
        sn_s16 dx = (sn_s16)(px - sx);
        if ((p->last_pad_pressed & jmask) || dx < -28 || dx > 28) {
            w->stone_riding = 0u;
            p->on_platform = 0u;
            p->in_air = 1u;
        } else {
            sn_s16 top_off = p->rolling ? 18 : 22;
            p->qWorldX += (w->stone_qx - prev_qx);
            p->qWorldY = w->stone_qy - SN_Q(top_off);
            p->qSpeedAirY = 0;
            p->qSpeedGround = w->stone_qvx;
            p->in_air = 0u;
            p->on_platform = 1u;
            p->rotation = 0u;
            p->ground_mode = 0u;
        }
    } else if (!p->ia_override && (!p->in_air || p->qSpeedAirY >= 0)) {
        sn_s16 dx = (sn_s16)(px - sx);
        sn_s16 dy = (sn_s16)(py - sy);
        if (dx >= -22 && dx <= 22 && dy >= -26 && dy <= 4) {
            w->stone_riding = 1u;
            p->qWorldY = w->stone_qy - SN_Q(22);
            p->qSpeedAirY = 0;
            p->qSpeedGround = w->stone_qvx;
            p->in_air = 0u;
            p->jumping = 0u;
            p->rolling = 0u;
            p->on_platform = 1u;
            p->rotation = 0u;
            p->ground_mode = 0u;
        }
    }

    if (sx >= min_x && sx <= max_x && sy >= min_y && sy <= max_y) {
        sn_entities_add_draw(w, sx, (sn_s16)(sy - 11),
            (w->act && w->act->zone_id == SN_ZONE_AIZ) ? OBJ_SPR_AIZ_SKATING_STN : OBJ_SPR_IMZ_SKATING_STN, 0u);
    }
}

/* Active Zone 5 Run Wheel (IA 86, SA1 run_wheel.c + run_wheel__sub_808EC84.inc) */
static sn_u8 step_active_run_wheel(SnEntityWorld *w, SnPlayerState *p, sn_u8 anim_tick) {
    static const sn_s8 k_rw_dx[8] = { 2, 1, 0, -1, -2, -1, 0, 1 };
    static const sn_s8 k_rw_dy[8] = { 0, 1, 2, 1, 0, -1, -2, -1 };
    const SnActDesc *act = w->act;
    sn_u16 idx = w->wheel_ia_idx;
    sn_s16 ix;
    sn_s16 iy;
    sn_s16 step;
    sn_s16 wx;
    sn_s16 wy;
    sn_s16 min_x = (sn_s16)(p->cam_x - 32);
    sn_s16 max_x = (sn_s16)(p->cam_x + SN_VIRT_W + 32);
    sn_s16 min_y = (sn_s16)(p->cam_y - 32);
    sn_s16 max_y = (sn_s16)(p->cam_y + SN_VIRT_H + 32);
    sn_u8  stood = 0u;
    sn_u8  wspr;

    if (!act || idx >= act->ia_count) {
        w->wheel_ia_idx = 0xFFFFu;
        w->wheel_riding = 0u;
        return 0u;
    }
    ix = (sn_s16)act->ia_x[idx];
    iy = (sn_s16)act->ia_y[idx];
    step = (w->wheel_qpos > 0) ? (sn_s16)(((sn_u16)(w->wheel_qpos >> 7)) / 25u) : 0;
    wx = (sn_s16)(ix + (sn_s16)k_rw_dx[w->wheel_dir] * step);
    wy = (sn_s16)(iy + (sn_s16)k_rw_dy[w->wheel_dir] * step);

    if (!w->wheel_riding && w->wheel_qpos == 0 && w->wheel_qspd == 0 &&
        (ix < (sn_s16)(p->cam_x - 160) || ix > (sn_s16)(p->cam_x + SN_VIRT_W + 160)) &&
        (wx < (sn_s16)(p->cam_x - 160) || wx > (sn_s16)(p->cam_x + SN_VIRT_W + 160))) {
        w->wheel_ia_idx = 0xFFFFu;
        return 0u;
    }

    if (w->wheel_riding) {
        if (p->dead_timer > 0u || p->hurt_air) {
            w->wheel_riding = 0u;
            p->on_platform = 0u;
        } else {
            sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
            p->qWorldY = SN_Q(wy - 13 - oy);
            if (p->in_air) {
                w->wheel_riding = 0u;
                p->on_platform = 0u;
                if (p->qSpeedAirX < -0x0120) {
                    p->qSpeedAirX = -0x0120;
                } else if (p->qSpeedAirX > 0x0120) {
                    p->qSpeedAirX = 0x0120;
                }
            } else {
                p->qWorldX = SN_Q(wx) - (sn_s32)p->qSpeedAirX;
                p->on_platform = 1u;
                p->rotation = 0u;
                p->ground_mode = 0u;
                stood = 1u;
            }
            /* SA1 run_wheel__sub_808EC84 wheel drive update */
            w->wheel_qspd = (sn_s32)p->qSpeedGround - 16L;
            if (w->wheel_qspd > 0L) {
                w->wheel_qspd += w->wheel_qspd;
            }
            if (w->wheel_qspd > 0x0B20L) {
                w->wheel_qspd = 0x0B20L;
            }
            w->wheel_qpos += w->wheel_qspd;
            if (w->wheel_qpos > w->wheel_qmax) {
                w->wheel_qpos = w->wheel_qmax;
                if (w->wheel_qspd < 0L) {
                    w->wheel_qspd = 0L;
                }
            }
            if (w->wheel_qspd < 0L && p->qSpeedGround <= 0) {
                p->qSpeedGround = (sn_s16)(p->qSpeedGround - 0x0040);
            }
            if (p->qSpeedGround < -0x0900) {
                p->qSpeedGround = -0x0900;
            } else if (p->qSpeedGround > 0x0480) {
                p->qSpeedGround = 0x0480;
            }
            if (w->wheel_qpos < 0L) {
                w->wheel_qpos = 0L;
                w->wheel_qspd = 0L;
                if (p->qSpeedGround < 0) {
                    p->qSpeedGround = 0;
                }
            }
        }
    } else {
        if (!p->ia_override && !p->hurt_air && p->dead_timer == 0u) {
            sn_u8 hit = coll_player_platform(p, wx, wy, -7, -13, 11, 18);
            if ((hit & 1u) != 0u) {
                w->wheel_riding = 1u;
                p->qSpeedGround = (sn_s16)w->wheel_qspd;
                p->ia_override = 0u;
                p->rotation = 0u;
                p->ground_mode = 0u;
                stood = 1u;
            }
        }
        w->wheel_qspd -= 12L;
        w->wheel_qpos += w->wheel_qspd;
        if (w->wheel_qpos > w->wheel_qmax) {
            w->wheel_qpos = w->wheel_qmax;
        }
        if (w->wheel_qpos < 0L) {
            w->wheel_qpos = 0L;
            w->wheel_qspd = 0L;
        }
    }

    if (wx >= min_x && wx <= max_x && wy >= min_y && wy <= max_y) {
        wspr = (w->wheel_qspd != 0L && (anim_tick & 4u)) ? OBJ_SPR_AIZ_RUN_WHEEL_1 : OBJ_SPR_AIZ_RUN_WHEEL_0;
        sn_entities_add_draw(w, wx, wy, wspr, 0u);
    }
    return stood;
}

/* Active Zone 5 Falling Boulder (IA 92, SA1 boulder_spawner.c Task_BoulderMain) */
static void step_active_boulder(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx) {
    sn_s16 bx = (sn_s16)(w->boulder_qx >> 8);
    sn_s16 by = (sn_s16)(w->boulder_qy >> 8);
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
    sn_s16 pox = (sn_s16)(p->off_x ? p->off_x : 6);
    sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
    sn_s16 min_x = (sn_s16)(p->cam_x - 32);
    sn_s16 max_x = (sn_s16)(p->cam_x + SN_VIRT_W + 32);
    sn_s16 min_y = (sn_s16)(p->cam_y - 32);
    sn_s16 max_y = (sn_s16)(p->cam_y + SN_VIRT_H + 32);
    sn_u8  rot = 0u;
    sn_s32 res;

    if (bx < (sn_s16)(p->cam_x - 160) || bx > (sn_s16)(p->cam_x + SN_VIRT_W + 160) ||
        by < (sn_s16)(p->cam_y - 160) || by > (sn_s16)(p->cam_y + SN_VIRT_H + 160)) {
        w->boulder_ia_idx = 0xFFFFu;
        return;
    }

    if (p->dead_timer == 0u && !p->hurt_air && p->invinc_timer == 0u) {
        if (px + pox >= (sn_s16)(bx - 14) && px - pox <= (sn_s16)(bx + 13) &&
            py + poy >= (sn_s16)(by - 30) && py - poy <= (sn_s16)(by - 2)) {
            sn_entities_hurt_player(w, p, bx);
        }
    }

    if (w->boulder_air != 0u) {
        res = sn_coll_raycast_3tile_rot(tctx, (sn_s32)by, (sn_s32)bx, 1u, 8, (sn_u8 *)0, SN_PROBE_HEIGHT_Y_ROT);
        if (res >= 0) {
            w->boulder_qvy = (sn_s16)(w->boulder_qvy + 32);
        } else {
            w->boulder_qvy = 0;
            w->boulder_air = 0u;
            if (w->boulder_bounces > 0u) {
                w->boulder_bounces--;
            } else {
                sn_entities_spawn_particle(w, bx, (sn_s16)(by - 14), OBJ_SPR_EXPLOSION, 14u);
                sn_sfx_play(SN_SFX_POP);
                w->boulder_ia_idx = 0xFFFFu;
                return;
            }
        }
    } else {
        res = sn_coll_raycast_3tile_rot(tctx, (sn_s32)by, (sn_s32)bx, 1u, 8, &rot, SN_PROBE_HEIGHT_Y_ROT);
        if (res > 5) {
            sn_s16 absv = (w->boulder_qvx < 0) ? (sn_s16)(-w->boulder_qvx) : w->boulder_qvx;
            w->boulder_qvy = (sn_s16)(w->boulder_qvy + (sn_s16)(((sn_u16)absv * 2u) / 5u));
            w->boulder_air = 1u;
        } else {
            sn_s16 c = SN_COS((sn_u16)(((sn_u16)rot << 2) & 0x3FFu));
            sn_s16 dv = (c < 0) ? (sn_s16)(-(((sn_u16)(-c)) / 1250u)) : (sn_s16)(((sn_u16)c) / 1250u);
            w->boulder_qvx = (sn_s16)(w->boulder_qvx + dv);
            w->boulder_qy += SN_Q(res + 2);
        }
    }

    w->boulder_qx += (sn_s32)w->boulder_qvx;
    w->boulder_qy += (sn_s32)w->boulder_qvy;
    bx = (sn_s16)(w->boulder_qx >> 8);
    by = (sn_s16)(w->boulder_qy >> 8);
    if (bx >= min_x && bx <= max_x && by >= min_y && by <= max_y) {
        sn_entities_add_draw(w, bx, (sn_s16)(by - 12), OBJ_SPR_AIZ_BOULDER, 0u);
    }
}

/* Isolated Zone 5 (Angel Island) interactable dispatcher */
static sn_u8 step_aiz_interactable(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx, sn_u16 idx,
                                   sn_u8 itype, sn_s16 ix, sn_s16 iy,
                                   sn_s16 px, sn_s16 py, sn_s16 dx, sn_s16 dy,
                                   sn_u8 on_screen, sn_u8 anim_tick) {
    const SnActDesc *act = w->act;
    sn_s16 min_x = (sn_s16)(p->cam_x - 32);
    sn_s16 max_x = (sn_s16)(p->cam_x + SN_VIRT_W + 32);
    sn_s16 min_y = (sn_s16)(p->cam_y - 32);
    sn_s16 max_y = (sn_s16)(p->cam_y + SN_VIRT_H + 32);

    switch (itype) {
        case SN_IA_IRON_BALL: {
            /* SA1 iron_ball.c (IA 82): sinusoidal H/V oscillation, hitbox (-20,-20,20,20) damages player */
            sn_u8  u2 = act->ia_d2[idx];
            sn_u8  u3 = act->ia_d3[idx];
            sn_s16 bx = ix;
            sn_s16 by = iy;
            sn_s16 pox = (sn_s16)(p->off_x ? p->off_x : 6);
            sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
            if (u2 > u3) {
                sn_u16 ph = (act->ia_d0[idx] < 0) ? 0x80u : 0u;
                sn_u16 ang = (sn_u16)((((sn_u16)w->stage_time + ph) & 0xFFu) << 2);
                bx = (sn_s16)(ix + (sn_s16)(mul_s16_u8(SN_SIN(ang), u2) >> 11));
            } else {
                sn_u16 ph = (act->ia_d1[idx] < 0) ? 0x80u : 0u;
                sn_u16 ang = (sn_u16)((((sn_u16)w->stage_time + ph) & 0xFFu) << 2);
                by = (sn_s16)(iy + (sn_s16)(mul_s16_u8(SN_SIN(ang), u3) >> 11));
            }
            if (bx >= min_x && bx <= max_x && by >= min_y && by <= max_y) {
                sn_u8 ib_spr = (act->zone_id == SN_ZONE_Z6) ? OBJ_SPR_Z6_IRON_BALL : OBJ_SPR_AIZ_IRON_BALL;
                sn_entities_add_draw(w, bx, by, ib_spr, 0u);
            }
            if (p->dead_timer == 0u && !p->hurt_air && p->invinc_timer == 0u) {
                if (px + pox >= (sn_s16)(bx - 20) && px - pox <= (sn_s16)(bx + 20) &&
                    py + poy >= (sn_s16)(by - 20) && py - poy <= (sn_s16)(by + 20)) {
                    sn_entities_hurt_player(w, p, bx);
                }
            }
            return 0u;
        }

        case SN_IA_HANG_BAR:
            /* Handled in sn_entities_step_post_player (SA1 priority 0x8000, after Player 0x3000) */
            return 0u;

        case SN_IA_RUN_WHEEL: {
            /* SA1 run_wheel.c (IA 86): hand off to active runner once player lands on wheel */
            if (w->wheel_ia_idx == idx) {
                return w->wheel_riding ? 1u : 0u;
            }
            if (on_screen) {
                sn_entities_add_draw(w, ix, iy, OBJ_SPR_AIZ_RUN_WHEEL_0, 0u);
            }
            if (!p->ia_override && !p->hurt_air && p->dead_timer == 0u) {
                sn_u8 hit = coll_player_platform(p, ix, iy, -7, -13, 11, 18);
                if ((hit & 1u) != 0u) {
                    sn_u8 u2 = act->ia_d2[idx];
                    w->wheel_ia_idx = idx;
                    w->wheel_riding = 1u;
                    w->wheel_dir = (sn_u8)((sn_u8)act->ia_d0[idx] & 7u);
                    w->wheel_qmax = ((sn_s32)u2 << 12) + ((sn_s32)u2 << 8) - ((sn_s32)u2 << 5);
                    w->wheel_qpos = 0L;
                    w->wheel_qspd = 0L;
                    p->qSpeedGround = 0;
                    p->ia_override = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    return 1u;
                }
            }
            return 0u;
        }

        case SN_IA_TORCH:
            /* SA1 torch.c (IA 87): decorative animated temple torch (AIZ) or antigrav emitter (Z6) */
            if (on_screen) {
                sn_u8 tspr;
                if (act->zone_id == SN_ZONE_Z6) {
                    tspr = OBJ_SPR_Z6_ANTIGRAV;
                    sn_entities_add_draw(w, ix, (sn_s16)(iy + 8), tspr, 0u);
                } else {
                    tspr = (anim_tick & 8u) ? OBJ_SPR_AIZ_TORCH_1 : OBJ_SPR_AIZ_TORCH_0;
                    sn_entities_add_draw(w, (sn_s16)(ix + 3), (sn_s16)(iy + 24), tspr, 0u);
                }
            }
            return 0u;

        case SN_IA_LIFT: {
            /* SA1 crane_claw_and_lift.c Task_LiftMain/Task_Lift4 (IA 88) */
            SnPlatState *pl;
            sn_s16 pox;
            sn_s16 poy;
            if (w->ride_kind == 18u && w->ride_ia_idx == idx) {
                return 0u;
            }
            pl = find_active_plat(w, idx);
            if (pl && pl->state != 0u) {
                sn_u8 step_i = (sn_u8)pl->fall_y;
                sn_s16 off_y = (step_i <= 30u) ? (sn_s16)((((sn_u16)(30u - step_i)) << 7) / 30u) : 0;
                sn_s16 hy = (sn_s16)(iy - off_y);
                if (pl->timer > 0u) {
                    pl->timer--;
                } else {
                    step_i++;
                    if (step_i > 30u) {
                        pl->state = 0u;
                        pl->fall_y = 0;
                    } else {
                        pl->fall_y = (sn_s16)step_i;
                    }
                }
                if (ix >= min_x && ix <= max_x && hy >= min_y && hy <= max_y) {
                    sn_entities_add_draw(w, ix, hy, OBJ_SPR_AIZ_LIFT_HANDLE, 0u);
                }
                return 0u;
            }
            if (on_screen) {
                sn_entities_add_draw(w, ix, iy, OBJ_SPR_AIZ_LIFT_HANDLE, 0u);
                if ((sn_s16)(iy - 16) >= min_y) {
                    sn_entities_add_draw(w, ix, (sn_s16)(iy - 16), OBJ_SPR_AIZ_LIFT_ROPE, 0u);
                }
            }
            pox = (sn_s16)(p->off_x ? p->off_x : 6);
            poy = (sn_s16)(p->off_y ? p->off_y : 14);
            if (w->ride_kind == 0u && p->dead_timer == 0u && !p->hurt_air && !p->ia_override &&
                px + pox >= (sn_s16)(ix - 5) && px - pox <= (sn_s16)(ix + 9) &&
                py + poy >= (sn_s16)(iy - 2) && py - poy <= (sn_s16)(iy + 10)) {
                w->ride_kind = 18u;
                w->ride_ia_idx = idx;
                w->ride_substate = 0u;
                w->ride_timer = 0u;
                w->ride_ox = ix;
                w->ride_oy = iy;
                p->ia_override = 1u;
                p->qSpeedAirX = 0;
                p->qSpeedAirY = 0;
                p->qSpeedGround = 0;
                p->hanging = 0u;
                p->anim_frame = ((anim_tick >> 3) & 1u) ? SN_FRAME_HANG1 : SN_FRAME_HANG0;
                sn_sfx_play(SN_SFX_BOOSTER);
            }
            return 0u;
        }

        case SN_IA_PLAYER_FLOAT: {
            /* SA1 toggle_player_float.c (IA 90): updraft acceleration -104/f capped at -Q(2.25) */
            sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
            sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
            if (p->dead_timer == 0u && px >= ix && px <= (sn_s16)(ix + bw) &&
                py >= iy && py <= (sn_s16)(iy + bh)) {
                sn_s32 res;
                p->qSpeedAirY = (sn_s16)(p->qSpeedAirY - 104);
                if (p->qSpeedAirY < -0x0240) {
                    p->qSpeedAirY = -0x0240;
                }
                p->in_air = 1u;
                res = sn_coll_raycast_3tile_rot(tctx, (sn_s32)py, (sn_s32)px, (sn_u32)p->layer, 8, (sn_u8 *)0, SN_PROBE_HEIGHT_Y);
                if (res > 4) {
                    p->in_air = 1u;
                    p->rolling = 0u;
                    p->jumping = 0u;
                }
            }
            return 0u;
        }

        case SN_IA_BOULDER_SPAWNER: {
            /* SA1 boulder_spawner.c (IA 92): spawns rolling boulder every 120 frames */
            if (w->boulder_tick == 0u && w->boulder_ia_idx == 0xFFFFu) {
                w->boulder_ia_idx = idx;
                w->boulder_air = 0u;
                w->boulder_bounces = (sn_u8)act->ia_d0[idx];
                w->boulder_qx = SN_Q(ix);
                w->boulder_qy = SN_Q(iy);
                w->boulder_qvx = 0x0040;
                w->boulder_qvy = 0;
            }
            return 0u;
        }

        case SN_IA_UPDRAFT_DEBRIS:
            /* SA1 updraft.c (IA 97): decorative updraft debris sprite */
            if (on_screen) {
                sn_entities_add_draw(w, ix, iy, OBJ_SPR_AIZ_DEBRIS, 0u);
            }
            return 0u;

        case SN_IA_BOOSTER_STEEP: {
            /* SA1 booster.c (IA 100): steep booster pad, hitbox (3,0,18,23) */
            sn_u8 b_left = (act->ia_d1[idx] != 0) ? 1u : 0u;
            if (on_screen) {
                sn_entities_add_draw(w, (sn_s16)(ix + (b_left ? -16 : 16)), (sn_s16)(iy + 11), OBJ_SPR_AIZ_BOOST_STEEP, b_left);
            }
            if (!p->in_air && dx >= -6 && dx <= 24 && dy >= -14 && dy <= 30) {
                if (b_left) {
                    if (p->qSpeedGround > -0x0900) {
                        p->qSpeedGround = -0x0C00;
                        sn_sfx_play(SN_SFX_BOOSTER);
                    }
                    p->qSpeedAirX = p->qSpeedGround;
                    p->facing_left = 1u;
                } else {
                    if (p->qSpeedGround < 0x0900) {
                        p->qSpeedGround = 0x0C00;
                        sn_sfx_play(SN_SFX_BOOSTER);
                    }
                    p->qSpeedAirX = p->qSpeedGround;
                    p->facing_left = 0u;
                }
            }
            return 0u;
        }

        case SN_IA_SPRING_HIDING: {
            /* SA1 spring_hiding.c + anim_0455 v0/v1 hitbox sequence */
            static const sn_s8 k_hs_top[6] = { -17, -19, -32, -28, -31, -28 };
            static const sn_u8 k_hs_dur[6] = { 0u, 1u, 2u, 1u, 5u, 3u };
            sn_s16 pox = (sn_s16)(p->off_x ? p->off_x : 6);
            sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
            if (w->hspring_ia_idx == idx) {
                sn_u8  f = w->hspring_frame;
                sn_s16 hl = (f == 0u) ? -12 : -13;
                sn_s16 hr = (f == 0u) ? 12 : 13;
                sn_s16 ht = (sn_s16)k_hs_top[(f < 6u) ? f : 0u];
                if (p->dead_timer == 0u && !p->ia_override &&
                    px + pox >= (sn_s16)(ix + hl) && px - pox <= (sn_s16)(ix + hr) &&
                    py + poy >= (sn_s16)(iy + ht) && py - poy <= (sn_s16)(iy - 1)) {
                    p->on_platform = 0u;
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->hurt_air = 0u;
                    p->rolling = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    p->spring_state = (act->ia_d0[idx] & 1) ? 2u : 1u;
                    p->qSpeedAirY = (sn_s16)(-((sn_s16)(sn_u8)act->ia_d1[idx] << 6));
                    set_shift_offsets(p, 6, 14);
                    w->hspring_frame = 0u;
                    w->hspring_timer = 0u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                if (w->hspring_frame == 0u) {
                    w->hspring_frame = 1u;
                    w->hspring_timer = k_hs_dur[1];
                } else {
                    sn_u8 rem = (sn_u8)(w->hspring_timer - 1u);
                    if (rem == 0u) {
                        sn_u8 nf = (sn_u8)(w->hspring_frame + 1u);
                        if (nf >= 6u) {
                            w->hspring_ia_idx = 0xFFFFu;
                            w->hspring_frame = 0u;
                            w->hspring_timer = 0u;
                        } else {
                            w->hspring_frame = nf;
                            w->hspring_timer = k_hs_dur[nf];
                        }
                    } else {
                        w->hspring_timer = rem;
                    }
                }
                if (on_screen) {
                    sn_entities_add_draw(w, ix, iy, OBJ_SPR_SPRING_UP_EXT, 0u);
                }
            } else {
                if (p->dead_timer == 0u && !p->ia_override &&
                    px + pox >= (sn_s16)(ix - 12) && px - pox <= (sn_s16)(ix + 12) &&
                    py + poy >= (sn_s16)(iy - 17) && py - poy <= (sn_s16)(iy - 1)) {
                    p->on_platform = 0u;
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->hurt_air = 0u;
                    p->rolling = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    p->spring_state = (act->ia_d0[idx] & 1) ? 2u : 1u;
                    p->qSpeedAirY = (sn_s16)(-((sn_s16)(sn_u8)act->ia_d1[idx] << 6));
                    set_shift_offsets(p, 6, 14);
                    w->hspring_ia_idx = idx;
                    w->hspring_frame = 0u;
                    w->hspring_timer = 0u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
            }
            return 0u;
        }

        default:
            return 0u;
    }
}

/* Isolated Zone 6 (Egg Rocket / Cosmic Angel) interactable dispatcher */
static sn_u8 step_z6_interactable(SnEntityWorld *w, SnPlayerState *p, sn_u16 idx,
                                  sn_u8 itype, sn_s16 ix, sn_s16 iy,
                                  sn_s16 px, sn_s16 py, sn_s16 dx, sn_s16 dy,
                                  sn_u8 on_screen, sn_u8 anim_tick) {
    const SnActDesc *act = w->act;
    sn_s16 min_x = (sn_s16)(p->cam_x - 32);
    sn_s16 max_x = (sn_s16)(p->cam_x + SN_VIRT_W + 32);
    sn_s16 min_y = (sn_s16)(p->cam_y - 32);
    sn_s16 max_y = (sn_s16)(p->cam_y + SN_VIRT_H + 32);

    (void)dx;
    (void)dy;
    switch (itype) {
        case SN_IA_BOOSTER_WALL: {
            /* SA1 booster.c (IA 47): anim 472, hb (-16,-8,0,8), grounded +/-Q(12) if |gs| < Q(9) */
            sn_u8 b_left = (act->ia_d1[idx] != 0) ? 1u : 0u;
            sn_s16 pox = (sn_s16)((p->off_x ? p->off_x : 6) + 5);
            sn_s16 poy = (sn_s16)((p->off_y ? p->off_y : 14) - 1);
            if (on_screen) {
                /* SA1 anim 472 hitbox is (-16,-8,0,8); sprite is centered at x=0, shift -8 to sit flush */
                sn_entities_add_draw(w, (sn_s16)(ix - 8), iy, OBJ_SPR_Z6_BOOST_VERT, b_left);
            }
            if (!p->in_air && p->dead_timer == 0u &&
                px + pox >= (sn_s16)(ix - 16) && px - pox <= ix &&
                py + poy >= (sn_s16)(iy - 8) && py - poy <= (sn_s16)(iy + 8)) {
                if (b_left) {
                    if (p->qSpeedGround > -0x0900) {
                        p->qSpeedGround = -0x0C00;
                        p->qSpeedAirX = -0x0C00;
                        sn_sfx_play(SN_SFX_BOOSTER);
                    }
                    p->facing_left = 1u;
                } else {
                    if (p->qSpeedGround < 0x0900) {
                        p->qSpeedGround = 0x0C00;
                        p->qSpeedAirX = 0x0C00;
                        sn_sfx_play(SN_SFX_BOOSTER);
                    }
                    p->facing_left = 0u;
                }
            }
            return 0u;
        }

        case SN_IA_SPIKED_BARREL: {
            /* SA1 spiked_barrel.c (IA 93): sinusoidal X/Y motion + 4-phase 128f spike cycle */
            SnPlatState *pl = find_or_alloc_plat(w, idx);
            sn_u8  u2 = act->ia_d2[idx];
            sn_u8  u3 = act->ia_d3[idx];
            sn_s32 cur_ox_q = 0;
            sn_s32 cur_oy_q = 0;
            sn_s32 prev_ox_q = 0;
            sn_s32 prev_oy_q = 0;
            sn_s16 cx;
            sn_s16 cy;
            sn_u8  b_phase = 0u;
            sn_u8  stood_b = 0u;
            sn_u32 t_now = w->stage_time;
            sn_u32 t_prev = (t_now > 0UL) ? (t_now - 1UL) : 0UL;

            if (pl) {
                if (pl->state == 0u && pl->timer == 0u) {
                    /* First frame spawned: SA1 CreateEntity_SpikedBarrel unk56=0, unk57=16 */
                    pl->timer = 16u;
                }
                b_phase = pl->state;
            }
            if (u2 > u3) {
                sn_u16 ph = (act->ia_d0[idx] < 0) ? 0x80u : 0u;
                sn_u16 ang = (sn_u16)((((sn_u16)t_now + ph) & 0xFFu) << 2);
                sn_u16 pang = (sn_u16)((((sn_u16)t_prev + ph) & 0xFFu) << 2);
                cur_ox_q = (mul_s16_u8(SN_SIN(ang), u2) >> 3);
                prev_ox_q = (t_now > 0UL) ? (mul_s16_u8(SN_SIN(pang), u2) >> 3) : 0;
            } else if (u3 > 0u) {
                sn_u16 ph = (act->ia_d1[idx] < 0) ? 0x80u : 0u;
                sn_u16 ang = (sn_u16)((((sn_u16)t_now + ph) & 0xFFu) << 2);
                sn_u16 pang = (sn_u16)((((sn_u16)t_prev + ph) & 0xFFu) << 2);
                cur_oy_q = (mul_s16_u8(SN_SIN(ang), u3) >> 3);
                prev_oy_q = (t_now > 0UL) ? (mul_s16_u8(SN_SIN(pang), u3) >> 3) : 0;
            }
            cx = (sn_s16)(ix + (sn_s16)(cur_ox_q >> 8));
            cy = (sn_s16)(iy + (sn_s16)(cur_oy_q >> 8));

            if (cx >= min_x && cx <= max_x && cy >= min_y && cy <= max_y) {
                sn_u8 bspr = (b_phase == 0u || b_phase == 2u) ? OBJ_SPR_Z6_SPKBAR_UP : OBJ_SPR_Z6_SPKBAR_MID;
                sn_u8 bflip = (b_phase == 2u) ? 0x02u : 0u;
                /* Visual-only draw-Y alignment (-6 px aligns SPKBAR_MID min_dy=-8 with solid top -14) */
                sn_entities_add_draw(w, cx, (sn_s16)(cy - 6), bspr, bflip);
            }

            if (p->dead_timer == 0u && !p->ia_override) {
                sn_s16 pox = (sn_s16)(p->off_x ? p->off_x : 6);
                sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
                /* SA1 ROM hitboxes for SA1_ANIM_SPIKED_BARREL (516):
                 * v0=(-24,-16,24,16), v1=(-24,-14,24,16), v2=(-24,-14,24,15), v3=(-24,-14,24,16) */
                sn_s16 hb_t = (b_phase == 0u) ? -16 : -14;
                sn_s16 hb_b = (b_phase == 2u) ? 15 : 16;
                sn_u8  grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
                sn_u8  was_on = (sn_u8)((p->on_platform == 1u && pl && pl->fall_y == 1) ? 1u : 0u);
                if (was_on) {
                    p->qWorldX += (cur_ox_q - prev_ox_q);
                    p->qWorldY += SN_Q(1) + (cur_oy_q - prev_oy_q);
                    px = (sn_s16)(p->qWorldX >> 8);
                    py = (sn_s16)(p->qWorldY >> 8);
                }
                /* SA1 spiked_barrel.c:167 Coll_Player_PlatformCrumbling (top-only platform, qSpeedAirY >= 0) */
                if (p->qSpeedAirY >= 0 &&
                    px + pox >= (sn_s16)(cx - 24) && px - pox <= (sn_s16)(cx + 24) &&
                    py + poy >= (sn_s16)(cy + hb_t) && py - poy <= (sn_s16)(cy + hb_b)) {
                    sn_s16 snap_y = grav_inv ? (sn_s16)(cy + hb_b + poy) : (sn_s16)(cy + hb_t - poy);
                    p->qWorldY = (p->qWorldY & 0xFF) + SN_Q(snap_y);
                    if (!was_on) {
                        p->qSpeedGround = p->qSpeedAirX;
                        p->rotation = 0u;
                        p->ground_mode = 0u;
                        p->off_x = 6;
                        if (p->off_y != 14) {
                            sn_s8 cur_y = p->off_y ? p->off_y : 14;
                            p->qWorldY += grav_inv ? SN_Q(14 - (sn_s32)cur_y) : SN_Q((sn_s32)cur_y - 14);
                            p->off_y = 14;
                        }
                    }
                    p->qSpeedAirY = 0;
                    p->on_platform = 1u;
                    p->in_air = 0u;
                    p->jumping = 0u;
                    p->rolling = 0u;
                    p->hurt_air = 0u;
                    stood_b = 1u;
                    if (pl) pl->fall_y = 1;
                } else {
                    if (was_on) {
                        p->on_platform = 0u;
                        p->pushing = 0u;
                        p->in_air = 1u;
                    }
                    if (pl) pl->fall_y = 0;
                }
                /* Spike hurtboxes on phase 0 (top) and phase 2 (bottom) */
                if (b_phase == 0u) {
                    if (px + pox >= (sn_s16)(cx - 20) && px - pox <= (sn_s16)(cx + 20) &&
                        py + poy >= (sn_s16)(cy - 22) && py - poy <= (sn_s16)(cy - 14)) {
                        sn_entities_hurt_player(w, p, cx);
                    }
                } else if (b_phase == 2u) {
                    if (px + pox >= (sn_s16)(cx - 21) && px - pox <= (sn_s16)(cx + 21) &&
                        py + poy >= (sn_s16)(cy + 15) && py - poy <= (sn_s16)(cy + 21)) {
                        sn_entities_hurt_player(w, p, cx);
                    }
                }
            }

            if (pl) {
                sn_u8 t_rem = pl->timer;
                if (t_rem > 0u) {
                    t_rem--;
                }
                if (t_rem == 0u) {
                    sn_u8 st = pl->state;
                    t_rem = (st == 0u || st == 2u) ? 48u : 16u;
                    st++;
                    if (st >= 4u) st = 0u;
                    pl->state = st;
                }
                pl->timer = t_rem;
            }
            return stood_b;
        }

        case SN_IA_CONVEYOR_BELT_OBJ: {
            /* SA1 conveyor_belt_object.c (IA 99): solid Coll_Player_Platform (ERZ anim 508/509) */
            sn_s8 d0 = act->ia_d0[idx];
            sn_s8 hb_l;
            sn_s8 hb_t;
            sn_s8 hb_r;
            sn_s8 hb_b;
            sn_u8 cspr;
            sn_s16 draw_y;
            if (d0 == 0 || d0 == 1) {
                hb_l = -44;
                hb_t = (d0 == 0) ? -5 : -3;
                hb_r = 44;
                hb_b = 8;
                cspr = OBJ_SPR_Z6_CONV_W;
                draw_y = (sn_s16)(iy + ((d0 == 0) ? 1 : 3));
            } else {
                hb_l = -32;
                hb_t = -7;
                hb_r = 32;
                hb_b = 6;
                cspr = OBJ_SPR_Z6_CONV_S;
                draw_y = (sn_s16)(iy - 1);
            }
            if (on_screen) {
                sn_entities_add_draw(w, ix, draw_y, cspr, 0u);
            }
            if (!p->ia_override && p->dead_timer == 0u) {
                sn_u8 hit = coll_player_platform(p, ix, iy, hb_l, hb_t, hb_r, hb_b);
                if ((hit & 1u) != 0u) {
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    return 1u;
                }
            }
            return 0u;
        }

        case SN_IA_PROPELLER:
            /* SA1 propeller.c (IA 103): purely decorative animated Egg Rocket propeller */
            if (on_screen) {
                sn_entities_add_draw(w, ix, iy, (anim_tick & 4u) ? OBJ_SPR_Z6_PROPELLER_1 : OBJ_SPR_Z6_PROPELLER_0, 0u);
            }
            return 0u;

        case SN_IA_TOGGLE_GRAVITY: {
            /* SA1 toggle_gravity.c (IA 109): horizontal (u2>u3) or vertical (u2<=u3) gravity flip line */
            if (p->dead_timer == 0u && w->prev_pos_valid) {
                sn_u8 u2 = act->ia_d2[idx];
                sn_u8 u3 = act->ia_d3[idx];
                sn_u8 kind;
                if (u2 > u3) {
                    sn_s16 left = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                    sn_s16 right = (sn_s16)(left + (sn_s16)u2 * 8);
                    kind = (sn_u8)act->ia_d1[idx];
                    if (px >= left && px <= right) {
                        sn_s32 qline = SN_Q(iy);
                        if ((w->prev_py_q > qline && p->qWorldY < qline) ||
                            (w->prev_py_q < qline && p->qWorldY > qline)) {
                            if (kind == 3u) {
                                p->stage_flags ^= SN_STG_GRAVITY_INV;
                            } else if (kind == 4u) {
                                p->stage_flags &= (sn_u16)(~SN_STG_GRAVITY_INV);
                            } else {
                                p->stage_flags |= SN_STG_GRAVITY_INV;
                            }
                        }
                    }
                } else {
                    sn_s16 top = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                    sn_s16 bot = (sn_s16)(top + (sn_s16)u3 * 8);
                    kind = (sn_u8)act->ia_d0[idx];
                    if (py >= top && py <= bot) {
                        sn_s32 qline = SN_Q(ix);
                        if ((w->prev_px_q > qline && p->qWorldX < qline) ||
                            (w->prev_px_q < qline && p->qWorldX > qline)) {
                            if (kind == 0u) {
                                p->stage_flags ^= SN_STG_GRAVITY_INV;
                            } else if (kind == 1u) {
                                p->stage_flags &= (sn_u16)(~SN_STG_GRAVITY_INV);
                            } else {
                                p->stage_flags |= SN_STG_GRAVITY_INV;
                            }
                        }
                    }
                }
            }
            return 0u;
        }

        case SN_IA_TRACK_AIR_CORNER: {
            /* SA1 maze_air_corner.c (IA 112): anim 592, hb (-16,-16,12,-8), d0=0..3 X/Y flip */
            sn_u8 flip = (sn_u8)(act->ia_d0[idx] & 3u);
            if (on_screen) {
                sn_entities_add_draw(w, ix, iy, OBJ_SPR_Z6_AIR_CORNER, flip);
            }
            if (!p->ia_override && p->dead_timer == 0u &&
                dx >= -36 && dx <= 32 && dy >= -40 && dy <= 32) {
                sn_u8 hit = coll_player_platform(p, ix, iy, -16, -16, 12, -8);
                if ((hit & 1u) != 0u) {
                    p->qWorldY += SN_Q(2);
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    return 1u;
                }
            }
            return 0u;
        }

        default:
            return 0u;
    }
}

static void step_interactables(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 anim_tick) {
    const SnActDesc *act = w->act;
    sn_s16 orig_cx = p->cam_x;
    sn_s16 orig_cy = p->cam_y;
    sn_u8  orig_ride = w->ride_kind;
    sn_s16 px;
    sn_s16 py;
    sn_s16 min_x = (sn_s16)(orig_cx - 32);
    sn_s16 max_x = (sn_s16)(orig_cx + SN_VIRT_W + 32);
    sn_s16 min_y = (sn_s16)(orig_cy - 32);
    sn_s16 max_y = (sn_s16)(orig_cy + SN_VIRT_H + 32);
    /* Asymmetric wide-IA X margins verified across all 14 acts (rightward triggers vs centered pads) */
    sn_s16 pad_l = 288;
    sn_s16 pad_r = 144;
    sn_s16 scan_lo;
    sn_u16 idx = 0u;
    sn_u16 start_idx = 0u;
    sn_u8  stood_on_any = 0u;
    sn_u8  ia_cache_hit = 0u;
    sn_u8  pi;

    if (orig_ride == 0u && s_ia_win_valid != 0u &&
        s_ia_win_act == act && s_ia_win_cx == orig_cx &&
        orig_cy >= s_ia_win_cy_lo && orig_cy <= s_ia_win_cy_hi) {
        ia_cache_hit = 1u;
    }

    if (w->anim_ia_timer > 0u) w->anim_ia_timer--;
    if (w->goal_spin_timer > 0u) w->goal_spin_timer--;

    /* Reset dynamic falling/crumbling platforms & gates once scrolled far off-screen */
    if (p->on_platform != 1u) {
        w->fall_block_stood = 0xFFFFu;
    }
    if (w->plat_active > 0u) {
        sn_u8 plat_rem = 0u;
        for (pi = 0u; pi < SN_MAX_PLATS; ++pi) {
            if (w->plats[pi].active) {
                sn_u16 iai = w->plats[pi].ia_idx;
                if (iai >= act->ia_count) {
                    w->plats[pi].active = 0u;
                } else {
                    sn_s16 plx = (sn_s16)act->ia_x[iai];
                    if (plx < orig_cx - 224 || plx > orig_cx + SN_VIRT_W + 224) {
                        w->plats[pi].active = 0u;
                        if (w->fall_block_stood == iai) {
                            w->fall_block_stood = 0xFFFFu;
                        }
                        if (act->act_index == SN_ACT_Z7_1 && iai < 32u) {
                            if (iai < 16u) {
                                w->z7_fall_omitted_lo &= (sn_u16)(~(1u << iai));
                            } else {
                                w->z7_fall_omitted_hi &= (sn_u16)(~(1u << (iai - 16u)));
                            }
                        }
                    } else {
                        plat_rem++;
                    }
                }
            }
        }
        w->plat_active = plat_rem;
    }

    /* Advance ref: sa2-main (unverified) 160-frame steam exhaust cycle */
    w->steam_tick++;
    if (w->steam_tick >= 160u) {
        w->steam_tick = 0u;
    }

    /* Update active Zone 2 ride / tube / crane / rope gimmick before scanning IAs */
    if (w->ride_cooldown > 0u) {
        w->ride_cooldown--;
    }
    if (w->ride_kind != 0u) {
        step_active_ride(w, p, anim_tick);
    } else {
        if (p->ia_override != 0u) p->ia_override = 0u;
        if (p->hanging != 0u) p->hanging = 0u;
    }

    if (w->stone_state != 0u) {
        step_active_skating_stone(w, p, tctx);
        if (w->stone_riding) {
            stood_on_any = 1u;
        }
    }

    if (w->wheel_ia_idx != 0xFFFFu) {
        if (step_active_run_wheel(w, p, anim_tick)) {
            stood_on_any = 1u;
        }
    }

    if (w->boulder_ia_idx != 0xFFFFu) {
        step_active_boulder(w, p, tctx);
    }

    if (!w->prev_pos_valid) {
        w->prev_px_q = p->qWorldX;
        w->prev_py_q = p->qWorldY;
        w->prev_pos_valid = 1u;
    }

    if (!ia_cache_hit || s_ia_win_cnt > 0u) {
        const sn_u16 *ia_x = act->ia_x;
        const sn_u16 *ia_y = act->ia_y;
        const sn_u8  *ia_type = act->ia_type;
        sn_u16 ia_count = act->ia_count;
        sn_s16 max_x_wide = 0;
        sn_s16 min_y_n = (sn_s16)(min_y - 32);
        sn_s16 max_y_n = (sn_s16)(max_y + 32);
        sn_s16 min_y_w = (sn_s16)(min_y - 256);
        sn_s16 max_y_w = (sn_s16)(max_y + 256);
        sn_u8  win_i = 0u;
        sn_u8  win_cnt = 0u;
        sn_u8  win_ovf = 0u;

        px = (sn_s16)(p->qWorldX >> 8);
        py = (sn_s16)(p->qWorldY >> 8);

        if (!ia_cache_hit) {
            if (act->zone_id == SN_ZONE_CPZ) {
                pad_l = 200;
                pad_r = 128;
            } else if (act->zone_id == SN_ZONE_IMZ) {
                pad_l = 184;
                pad_r = 184;
            } else if (act->zone_id == SN_ZONE_NGHZ) {
                pad_l = 224;
                pad_r = 224;
            } else if (act->zone_id == SN_ZONE_AIZ) {
                pad_l = 224;
                pad_r = 96;
            } else if (act->zone_id == SN_ZONE_Z6) {
                pad_l = (act->act_index == SN_ACT_Z6_2) ? 144 : 184;
                pad_r = 112;
            } else if (act->zone_id == SN_ZONE_Z7) {
                pad_l = 48;
                pad_r = 48;
            }
            scan_lo = (sn_s16)(min_x - pad_l);
            if (w->ride_kind != 0u && (sn_s16)(px - 64) < scan_lo) {
                scan_lo = (sn_s16)(px - 64);
            }
            idx = bsearch_x(ia_x, ia_count, scan_lo);
            start_idx = idx;
            max_x_wide = (sn_s16)(max_x + pad_r);
            if (w->ride_kind != 0u && (sn_s16)(px + 64) > max_x_wide) {
                max_x_wide = (sn_s16)(px + 64);
            }
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
            if (idx < ia_count && (sn_s16)ia_x[idx] <= max_x_wide) {
                if (s_ia_ctx_act != act) {
                    s_ia_ctx_act = act;
                    s_ia_scan_ctx.ia_x = ia_x;
                    s_ia_scan_ctx.ia_y = ia_y;
                    s_ia_scan_ctx.ia_type = ia_type;
                    s_ia_scan_ctx.ia_flags = k_ia_flags;
                    s_ia_scan_ctx.ia_count = ia_count;
                }
                s_ia_scan_ctx.max_x_wide = max_x_wide;
                s_ia_scan_ctx.min_x = min_x;
                s_ia_scan_ctx.max_x = max_x;
                s_ia_scan_ctx.min_y_n = min_y_n;
                s_ia_scan_ctx.max_y_n = max_y_n;
                s_ia_scan_ctx.min_y_w = min_y_w;
                s_ia_scan_ctx.max_y_w = max_y_w;
                s_ia_scan_ctx.has_boss = act->has_boss;
                s_ia_scan_ctx.ride_kind = w->ride_kind;
            } else {
                idx = ia_count;
            }
#endif
        }

    while (ia_cache_hit ? (win_i < s_ia_win_cnt) : (idx < ia_count)) {
        sn_s16 ix;
        sn_s16 iy;
        sn_u8  itype;
        sn_u8  flags;
        sn_s16 dx;
        sn_s16 dy;
        sn_u8  on_screen;

        if (ia_cache_hit) {
            idx = s_ia_win_ids[win_i++];
            ix = (sn_s16)ia_x[idx];
            iy = (sn_s16)ia_y[idx];
            itype = ia_type[idx];
            if (itype == SN_IA_PLATFORM_THIN && act->zone_id == SN_ZONE_Z7) {
                /* Ultra-fast Z7 stationary thin platform path (zero unused dx/dy/on_screen/u2/u3 work) */
                if (!s_draw_cull_active ||
                    ((sn_u16)(ix - (sn_s16)(s_draw_min_x + 12)) <= 191u &&
                     (sn_u16)(iy - s_draw_min_y) <= 176u)) {
                    if (w->draw_count < SN_MAX_DRAW_OBJS) {
                        SnDrawObj *d = &w->draw_objs[w->draw_count++];
                        d->x = ix;
                        d->y = iy;
                        d->spr_id = OBJ_SPR_PLATFORM;
                        d->hflip = 0u;
                    }
                }
                if (p->on_platform == 1u && w->fall_block_stood == idx) {
                    sn_s32 pqy_p = p->qWorldY;
                    pqy_p += SN_Q(1);
                    p->qWorldY = pqy_p;
                }
                if (w->fall_block_stood == idx ||
                    (p->qSpeedAirY >= 0 && p->dead_timer == 0u && !p->ia_override &&
                     px >= (sn_s16)(ix - 39) && px <= (sn_s16)(ix + 39) &&
                     py >= (sn_s16)(iy - 23) && py <= (sn_s16)(iy + 10))) {
                    if (coll_player_crumbling_hb(w, p, idx, ix, iy, -24, -7, 24, -5) & 1u) {
                        stood_on_any = 1u;
                    }
                }
                continue;
            }
            flags = 0u;
            on_screen = (sn_u8)(ix >= min_x && ix <= max_x && iy >= min_y && iy <= max_y);
        } else {
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
            idx = ngpc_next_active_ia(&s_ia_scan_ctx, idx);
            if (idx >= ia_count) {
                break;
            }
            ix = (sn_s16)ia_x[idx];
            iy = (sn_s16)ia_y[idx];
            itype = ia_type[idx];
            flags = (itype < 120u) ? k_ia_flags[itype] : 0u;
            on_screen = (sn_u8)(ix >= min_x && ix <= max_x && iy >= min_y && iy <= max_y);
#else
            ix = (sn_s16)ia_x[idx];
            if (ix > max_x_wide) {
                break;
            }
            itype = ia_type[idx];
            flags = (itype < 120u) ? k_ia_flags[itype] : 0u;
            /* Fast X-first cull: skip iy load and dx/dy math for non-wide IAs outside [min_x..max_x] */
            if (ix < min_x || ix > max_x) {
                if ((flags & IA_F_WX) == 0u) {
                    idx++;
                    continue;
                }
                iy = (sn_s16)ia_y[idx];
                if ((flags & IA_F_WY) == 0u) {
                    if (iy < min_y_n || iy > max_y_n) {
                        idx++;
                        continue;
                    }
                } else {
                    if (iy < min_y_w || iy > max_y_w) {
                        idx++;
                        continue;
                    }
                }
                on_screen = 0u;
            } else {
                iy = (sn_s16)ia_y[idx];
                if ((flags & IA_F_WY) == 0u) {
                    if (iy < min_y_n || iy > max_y_n) {
                        idx++;
                        continue;
                    }
                } else {
                    if (iy < min_y_w || iy > max_y_w) {
                        idx++;
                        continue;
                    }
                }
                on_screen = (sn_u8)(iy >= min_y && iy <= max_y);
            }
            if (itype == SN_IA_STAGE_GOAL && act->has_boss != 0u) {
                idx++;
                continue;
            }
#endif
            if ((flags & (IA_F_CPZ | IA_F_SBZ | IA_F_IMZ | IA_F_AIZ | IA_F_Z6)) != 0u) {
                win_ovf = 1u;
            } else if (win_cnt < SN_IA_WIN_CACHE_MAX) {
                s_ia_win_ids[win_cnt++] = idx;
            } else {
                win_ovf = 1u;
            }
        }
        dx = (sn_s16)(px - ix);
        dy = (sn_s16)(py - iy);

        if (!ia_cache_hit) {
        if (flags & IA_F_CPZ) {
            if (itype == SN_IA_MARBLE_TRACK_DIR) {
                if (w->ride_kind != 10u || dx < -24 || dx > 24 || dy < -24 || dy > 24) {
                    idx++;
                    continue;
                }
            } else if (!on_screen) {
                if ((itype == SN_IA_PARTY_BALLOON || itype == SN_IA_BUMPER_TRI_H ||
                     itype == SN_IA_BUMPER_TRI_V || itype == SN_IA_BUMPER_TRI_BIG ||
                     itype == SN_IA_FLIPPER) &&
                    (dx < -56 || dx > 56 || dy < -56 || dy > 56)) {
                    idx++;
                    continue;
                }
                if (itype == SN_IA_RED_FLAG &&
                    (dx < -24 || dx > 24 || dy < -40 || dy > 24)) {
                    idx++;
                    continue;
                }
                if (itype == SN_IA_BUMPER_ROUND_LIN &&
                    act->ia_d2[idx] == 0u && act->ia_d3[idx] == 0u &&
                    (dx < -18 || dx > 18 || dy < -18 || dy > 18)) {
                    idx++;
                    continue;
                }
            }
            if (step_cpz_interactable(w, p, idx, itype, ix, iy, px, py, dx, dy, on_screen, anim_tick)) {
                stood_on_any = 1u;
            }
            idx++;
            continue;
        }
        if (flags & IA_F_SBZ) {
            if (itype == SN_IA_TRACK) {
                if (dx < -12 || dx > 12 || dy < -12 || dy > 12) {
                    idx++;
                    continue;
                }
            } else if (itype == SN_IA_CONVEYOR_BELT) {
                if (p->in_air || p->ia_override || dx < 0 || dy < 0) {
                    idx++;
                    continue;
                }
            } else if (itype == SN_IA_MARBLE_TRACK_EXIT) {
                if (w->ride_kind != 10u || dx < -24 || dx > 24 || dy < -24 || dy > 24) {
                    idx++;
                    continue;
                }
            }
            if (step_sbz_interactable(w, p, tctx, idx, itype, ix, iy, px, py, dx, dy, on_screen, anim_tick)) {
                stood_on_any = 1u;
            }
            idx++;
            continue;
        }
        if (flags & IA_F_IMZ) {
            if (step_imz_interactable(w, p, tctx, idx, itype, ix, iy, px, py, dx, dy, on_screen, anim_tick)) {
                stood_on_any = 1u;
            }
            idx++;
            continue;
        }
        if (flags & IA_F_AIZ) {
            if (step_aiz_interactable(w, p, tctx, idx, itype, ix, iy, px, py, dx, dy, on_screen, anim_tick)) {
                stood_on_any = 1u;
            }
            idx++;
            continue;
        }
        if (flags & IA_F_Z6) {
            if (itype == SN_IA_TRACK_AIR_CORNER && !on_screen &&
                (dx < -36 || dx > 32 || dy < -40 || dy > 32)) {
                idx++;
                continue;
            }
            if (step_z6_interactable(w, p, idx, itype, ix, iy, px, py, dx, dy, on_screen, anim_tick)) {
                stood_on_any = 1u;
            }
            idx++;
            continue;
        }
        }

        /* Hot boss-arena fast dispatch (skips 15-branch linear switch in NgpCraft ASM) */
        if (itype == SN_IA_PLATFORM_THIN) {
            sn_u8  u2 = act->ia_d2[idx];
            sn_u8  u3 = act->ia_d3[idx];
            sn_s16 ox = 0;
            sn_s16 oy = 0;
            sn_s16 pox = 0;
            sn_s16 poy = 0;
            sn_s16 cur_x;
            sn_s16 cur_y;
            if (u2 > u3 && u2 > 2u) {
                sn_s16 amp = (sn_s16)((sn_u16)u2 << 3);
                sn_u8  ph  = (act->ia_d0[idx] < 0) ? 128u : 0u;
                sn_u8  ang = (sn_u8)(anim_tick + ph);
                sn_u8  pang = (sn_u8)((sn_u8)(anim_tick - 1u) + ph);
                ox = SN_MUL_S16_SHR8(amp, SN_SIN_24_8(ang));
                pox = SN_MUL_S16_SHR8(amp, SN_SIN_24_8(pang));
            } else if (u3 > 2u) {
                sn_s16 amp = (sn_s16)((sn_u16)u3 << 3);
                sn_u8  ph  = (act->ia_d1[idx] < 0) ? 128u : 0u;
                sn_u8  ang = (sn_u8)(anim_tick + ph);
                sn_u8  pang = (sn_u8)((sn_u8)(anim_tick - 1u) + ph);
                oy = SN_MUL_S16_SHR8(amp, SN_SIN_24_8(ang));
                poy = SN_MUL_S16_SHR8(amp, SN_SIN_24_8(pang));
            }
            cur_x = (sn_s16)(ix + ox);
            cur_y = (sn_s16)(iy + oy);
            if (cur_x >= min_x && cur_x <= max_x && cur_y >= min_y && cur_y <= max_y) {
                sn_u8 pspr;
                sn_s16 draw_y = cur_y;
                if (act->zone_id == SN_ZONE_Z7) {
                    pspr = OBJ_SPR_PLATFORM;
                } else if (act->zone_id == SN_ZONE_Z6) {
                    pspr = (act->act_index == SN_ACT_Z6_1) ? OBJ_SPR_Z6_PLAT_H_A1 : OBJ_SPR_Z6_PLAT_H_A2;
                    draw_y = (sn_s16)(cur_y + 6);
                } else if (act->zone_id == SN_ZONE_AIZ) { pspr = OBJ_SPR_AIZ_PLAT_HORZ; draw_y = (sn_s16)(cur_y + 7); }
                else if (act->zone_id == SN_ZONE_IMZ) { pspr = OBJ_SPR_IMZ_PLAT_HORZ; draw_y = (sn_s16)(cur_y + 7); }
                else if (act->zone_id == SN_ZONE_CPZ) { pspr = OBJ_SPR_CPZ_PLAT_HORZ; draw_y = (sn_s16)(cur_y + 7); }
                else if (act->zone_id == SN_ZONE_SBZ) { pspr = OBJ_SPR_SBZ_PLATFORM; draw_y = (sn_s16)(cur_y + 6); }
                else pspr = OBJ_SPR_PLATFORM;
                sn_entities_add_draw(w, cur_x, draw_y, pspr, 0u);
            }
            if (act->zone_id == SN_ZONE_Z7) {
                /* SA1 platform_thin.c + anim 605: +Q(1) carry while stood, HITBOX(0, -24, -7, 24, -5) */
                if (p->on_platform == 1u && w->fall_block_stood == idx) {
                    sn_s32 pqy_p = p->qWorldY;
                    pqy_p += SN_Q(1);
                    p->qWorldY = pqy_p;
                }
                if (w->fall_block_stood == idx ||
                    (p->qSpeedAirY >= 0 && p->dead_timer == 0u && !p->ia_override &&
                     px >= (sn_s16)(cur_x - 39) && px <= (sn_s16)(cur_x + 39) &&
                     py >= (sn_s16)(cur_y - 23) && py <= (sn_s16)(cur_y + 10))) {
                    if (coll_player_crumbling_hb(w, p, idx, cur_x, cur_y, -24, -7, 24, -5) & 1u) {
                        stood_on_any = 1u;
                    }
                }
            } else if (!p->ia_override && (!p->in_air || p->qSpeedAirY >= 0)) {
                sn_s16 pdx = (sn_s16)(px - cur_x);
                sn_s16 hw = (act->zone_id == SN_ZONE_NGHZ) ? 22 : 24;
                if (pdx >= -hw && pdx <= hw) {
                    sn_s16 pdy = (sn_s16)(py - cur_y);
                    sn_s16 prev_pdy = (sn_s16)(py - (iy + poy));
                    sn_u8  grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
                    sn_s16 snap_y = grav_inv
                        ? ((act->zone_id == SN_ZONE_NGHZ) ? (sn_s16)(cur_y + 22) : (sn_s16)(cur_y + 16))
                        : ((act->zone_id == SN_ZONE_NGHZ) ? (sn_s16)(cur_y - 22) : (sn_s16)(cur_y - 16));
                    sn_s16 prev_py = grav_inv
                        ? (sn_s16)(py + (p->in_air ? (p->qSpeedAirY >> 8) : 0))
                        : (sn_s16)(py - (p->in_air ? (p->qSpeedAirY >> 8) : 0));
                    sn_u8  in_band = grav_inv
                        ? (sn_u8)((pdy >= -4 && pdy <= 28) ||
                                  (p->in_air && prev_py >= (sn_s16)(cur_y + 10) && py <= (sn_s16)(cur_y + 24)) ||
                                  (p->on_platform && prev_pdy >= -4 && prev_pdy <= 28))
                        : (sn_u8)((pdy >= -28 && pdy <= 4) ||
                                  (p->in_air && prev_py <= (sn_s16)(cur_y - 10) && py >= (sn_s16)(cur_y - 24)) ||
                                  (p->on_platform && prev_pdy >= -28 && prev_pdy <= 4));
                    if (in_band) {
                        p->qWorldX += SN_Q(ox - pox);
                        p->qWorldY = SN_Q(snap_y);
                        if (p->in_air) {
                            p->qSpeedGround = p->qSpeedAirX;
                            p->qSpeedAirY = 0;
                            p->in_air = 0u;
                            p->jumping = 0u;
                            p->spring_state = 0u;
                            p->rolling = 0u;
                            p->hurt_air = 0u;
                        }
                        p->on_platform = 1u;
                        stood_on_any = 1u;
                        p->rotation = 0u;
                        p->ground_mode = 0u;
                    }
                }
            }
            if (!ia_cache_hit) idx++;
            continue;
        }

        switch (itype) {
            case SN_IA_DECORATION_ROCK: {
                /* SA1 decoration.c + anim_0458 (-16,-28,16,-2): breakable solid rock */
                sn_u8 r_broken = 0u;
                if ((idx >> 3) < SN_BITS_IA_BYTES) {
                    sn_u8 mask = (sn_u8)(1u << (idx & 7u));
                    r_broken = (sn_u8)((w->checkpoint_hit[idx >> 3] & mask) != 0u);
                    if (!r_broken) {
                        if (on_screen) {
                            sn_entities_add_draw(w, ix, (sn_s16)(iy - 2), OBJ_SPR_ROCK, 0u);
                        }
                        if (!p->ia_override && p->dead_timer == 0u) {
                            /* SA1 decoration.c:112 + sub_800C394 (collision_3.c:915-920):
                             * airborne spinball breaks Rock ONLY when falling (qSpeedAirY > 0). */
                            sn_s16 pox = (sn_s16)(p->off_x ? p->off_x : 6);
                            sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
                            sn_u8  air_spin = (sn_u8)(p->in_air && p->rolling);
                            sn_u8  jump_fall_hit = (sn_u8)(air_spin && p->qSpeedAirY > 0 &&
                                px + pox + 5 >= (sn_s16)(ix - 16) && px - pox - 5 <= (sn_s16)(ix + 16) &&
                                py + poy + 1 >= (sn_s16)(iy - 28) && py - poy - 1 <= (sn_s16)(iy - 2));
                            sn_u8  gnd_spin_hit = (sn_u8)(!p->in_air && !p->rolling && sn_player_hb1_active(p) &&
                                (sn_s16)(px + sn_player_hb1_r(p)) >= (sn_s16)(ix - 16) &&
                                (sn_s16)(px + sn_player_hb1_l(p)) <= (sn_s16)(ix + 16) &&
                                (sn_s16)(py + sn_player_hb1_b(p)) >= (sn_s16)(iy - 28) &&
                                (sn_s16)(py + sn_player_hb1_t(p)) <= (sn_s16)(iy - 2));
                            if (jump_fall_hit || gnd_spin_hit ||
                                coll_amy_hammer_rect(p, ix, iy, -16, -28, 16, -2)) {
                                w->checkpoint_hit[idx >> 3] |= mask;
                                sn_player_add_score(p, 100u);
                                sn_entities_spawn_particle(w, ix, (sn_s16)(iy - 12), OBJ_SPR_EXPLOSION, 16u);
                                sn_sfx_play(SN_SFX_POP);
                                if (p->qSpeedAirY > 0) {
                                    p->qSpeedAirY = (sn_s16)(-p->qSpeedAirY);
                                }
                            } else {
                                sn_u8 hit = coll_player_platform(p, ix, iy, -16, -28, 16, -2);
                                if ((hit & 1u) != 0u) {
                                    stood_on_any = 1u;
                                    p->rotation = 0u;
                                    p->ground_mode = 0u;
                                }
                            }
                        }
                    }
                }
                break;
            }

            case SN_IA_TOGGLE_LAYER_FRONT:
            case SN_IA_TOGGLE_LAYER_BACK: {
                /* SA1 toggle_player_layer.c:14-17,49-50: sData[0..1] are unused3/4 */
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                if (bw < 8) bw = 16;
                if (bh < 8) bh = 24;
                if (px >= ix && px <= (sn_s16)(ix + bw) && py >= iy && py <= (sn_s16)(iy + bh)) {
                    p->layer = (itype == SN_IA_TOGGLE_LAYER_FRONT) ? 0u : 1u;
                }
                break;
            }

            case SN_IA_SPRING_UP: {
                /* Source: SA1 EU ROM Task_Spring_Normal_Up (0x08021AE5) hb (-12, -17, 12, -1) */
                sn_u8 grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
                sn_u8 sp_hit = coll_player_platform(p, ix, iy, -12, -17, 12, -1);
                sn_u8 amy_sp = coll_amy_hammer_rect(p, ix, iy, -12, -17, 12, -1);
                if (amy_sp || (grav_inv ? ((sp_hit & 2u) != 0u) : ((sp_hit & 1u) != 0u))) {
                    sn_s16 acc = spring_accel(act->ia_d0[idx], act->ia_d1[idx]);
                    p->qSpeedAirY = grav_inv ? acc : (sn_s16)(-acc);
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->hurt_air = 0u;
                    p->on_platform = 0u;
                    p->spring_state = ((act->ia_d0[idx] & 1) != 0) ? 2u : 1u;
                    p->rolling = 0u;
                    p->air_roll_lock = 0u;
                    sn_player_clear_grinding(p);
                    set_shift_offsets(p, 6, 14);
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    w->anim_ia_idx = idx;
                    w->anim_ia_timer = 14u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                if (on_screen) {
                    sn_u8 ext = (sn_u8)(w->anim_ia_idx == idx &&
                        (w->anim_ia_timer >= 7u || (w->anim_ia_timer >= 2u && w->anim_ia_timer <= 4u)));
                    sn_entities_add_draw(w, ix, iy, ext ? OBJ_SPR_SPRING_UP_EXT : OBJ_SPR_SPRING_UP, 0u);
                }
                break;
            }

            case SN_IA_SPRING_DOWN: {
                sn_u8 grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
                if (dx >= -14 && dx <= 14 && dy >= -8 && dy <= 22) {
                    sn_s16 acc = spring_accel(act->ia_d0[idx], act->ia_d1[idx]);
                    p->qSpeedAirY = grav_inv ? (sn_s16)(-acc) : acc;
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->hurt_air = 0u;
                    p->on_platform = 0u;
                    p->spring_state = 0u;
                    p->rolling = 0u;
                    p->air_roll_lock = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    w->anim_ia_idx = idx;
                    w->anim_ia_timer = 14u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                if (on_screen) {
                    sn_u8 ext = (sn_u8)(w->anim_ia_idx == idx &&
                        (w->anim_ia_timer >= 7u || (w->anim_ia_timer >= 2u && w->anim_ia_timer <= 4u)));
                    sn_entities_add_draw(w, ix, iy, ext ? OBJ_SPR_SPRING_UP_EXT : OBJ_SPR_SPRING_UP, 0x02u);
                }
                break;
            }

            case SN_IA_SPRING_RIGHT: {
                /* SA1 spring.c sub_80228D0 + EU ROM 0x080EE858 anim_0455 v2 hb (-2, -29, 16, 0) */
                sn_u8 sp_res = (!p->ia_override) ? coll_player_spring_sideways(p, ix, iy, -2, -29, 16, 0) : 0u;
                if ((sp_res & 1u) != 0u) {
                    stood_on_any = 1u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                } else if ((sp_res & 8u) != 0u) {
                    sn_s16 acc = spring_accel(act->ia_d0[idx], act->ia_d1[idx]);
                    p->qSpeedGround = acc;
                    p->qSpeedAirX = acc;
                    p->pushing = 0u;
                    p->jumping = 0u;
                    p->spindashing = 0u;
                    p->tails_fly_state = 0u;
                    p->tails_fly_timer = 0u;
                    p->tails_turn_timer = 0u;
                    p->knux_state = SN_KNUX_NONE;
                    p->amy_air_mode = SN_AMY_AIR_NONE;
                    p->amy_step_stage = 0u;
                    p->attack_kind = SN_ATK_NONE;
                    p->attack_timer = 0u;
                    p->rotation = 0u;
                    p->facing_left = 0u;
                    w->anim_ia_idx = idx;
                    w->anim_ia_timer = 14u;
                    sn_sfx_play(SN_SFX_SPRING);
                } else if ((sp_res & 4u) != 0u) {
                    p->rolling = 0u;
                    p->air_roll_lock = 0u;
                    p->in_air = 0u;
                    p->jumping = 0u;
                    p->spindashing = 0u;
                    set_shift_offsets(p, 6, 14);
                    if ((sp_res & 0x20u) != 0u) {
                        p->pushing = 1u;
                        p->facing_left = 0u;
                        p->qSpeedAirX = 0;
                        p->qSpeedGround = 0;
                    }
                }
                if (on_screen) {
                    sn_u8 ext = (sn_u8)(w->anim_ia_idx == idx &&
                        (w->anim_ia_timer >= 7u || (w->anim_ia_timer >= 2u && w->anim_ia_timer <= 4u)));
                    sn_entities_add_draw(w, (sn_s16)(ix + (ext ? 14 : 7)), (sn_s16)(iy - 3), ext ? OBJ_SPR_SPRING_RIGHT_EXT : OBJ_SPR_SPRING_RIGHT, 0u);
                }
                break;
            }

            case SN_IA_SPRING_LEFT: {
                /* SA1 spring.c sub_80228D0 + EU ROM 0x080EE858 anim_0455 X-flipped v2 hb (-16, -29, 2, 0) */
                sn_u8 sp_res = (!p->ia_override) ? coll_player_spring_sideways(p, ix, iy, -16, -29, 2, 0) : 0u;
                if ((sp_res & 1u) != 0u) {
                    stood_on_any = 1u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                } else if ((sp_res & 4u) != 0u) {
                    sn_s16 acc = spring_accel(act->ia_d0[idx], act->ia_d1[idx]);
                    p->qSpeedGround = (sn_s16)(-acc);
                    p->qSpeedAirX = (sn_s16)(-acc);
                    p->pushing = 0u;
                    p->jumping = 0u;
                    p->spindashing = 0u;
                    p->tails_fly_state = 0u;
                    p->tails_fly_timer = 0u;
                    p->tails_turn_timer = 0u;
                    p->knux_state = SN_KNUX_NONE;
                    p->amy_air_mode = SN_AMY_AIR_NONE;
                    p->amy_step_stage = 0u;
                    p->attack_kind = SN_ATK_NONE;
                    p->attack_timer = 0u;
                    p->rotation = 0u;
                    p->facing_left = 1u;
                    w->anim_ia_idx = idx;
                    w->anim_ia_timer = 14u;
                    sn_sfx_play(SN_SFX_SPRING);
                } else if ((sp_res & 8u) != 0u) {
                    p->rolling = 0u;
                    p->air_roll_lock = 0u;
                    p->in_air = 0u;
                    p->jumping = 0u;
                    p->spindashing = 0u;
                    set_shift_offsets(p, 6, 14);
                    if ((sp_res & 0x20u) != 0u) {
                        p->pushing = 1u;
                        p->facing_left = 1u;
                        p->qSpeedAirX = 0;
                        p->qSpeedGround = 0;
                    }
                }
                if (on_screen) {
                    sn_u8 ext = (sn_u8)(w->anim_ia_idx == idx &&
                        (w->anim_ia_timer >= 7u || (w->anim_ia_timer >= 2u && w->anim_ia_timer <= 4u)));
                    sn_entities_add_draw(w, (sn_s16)(ix - (ext ? 14 : 7)), (sn_s16)(iy - 3), ext ? OBJ_SPR_SPRING_RIGHT_EXT : OBJ_SPR_SPRING_RIGHT, 1u);
                }
                break;
            }

            case SN_IA_SPRING_BIG_UPRIGHT:
            case SN_IA_SPRING_SMALL_UPRIGHT: {
                /* SA1 spring.c sub_8022AB4/sub_8022E14; anim_0455 v4 (0,-27,20,-4), v6 (0,-23,20,-9) */
                sn_s16 ox_s = (sn_s16)((p->off_x ? p->off_x : 6) + 6);
                if (px + ox_s >= ix && px - ox_s <= (sn_s16)(ix + 20)) {
                    sn_s16 oy_s = (sn_s16)((p->off_y ? p->off_y : 14) + 1);
                    sn_s16 hb_t = (itype == SN_IA_SPRING_BIG_UPRIGHT) ? -27 : -23;
                    sn_s16 hb_b = (itype == SN_IA_SPRING_BIG_UPRIGHT) ? -4 : -9;
                    if (py + oy_s >= (sn_s16)(iy + hb_t) && py - oy_s <= (sn_s16)(iy + hb_b)) {
                        sn_s16 acc = spring_accel(act->ia_d0[idx], act->ia_d1[idx]);
                        p->qSpeedAirX = acc;
                        p->qSpeedAirY = (sn_s16)(-acc);
                        p->in_air = 1u;
                        p->jumping = 0u;
                        p->hurt_air = 0u;
                        p->on_platform = 0u;
                        p->spring_state = ((act->ia_d0[idx] & 1) != 0) ? 2u : 3u;
                        p->rolling = 0u;
                        p->air_roll_lock = 0u;
                        p->facing_left = 0u;
                        p->off_x = 6;
                        p->off_y = 14;
                        p->rotation = 0u;
                        p->ground_mode = 0u;
                        w->anim_ia_idx = idx;
                        w->anim_ia_timer = 14u;
                        sn_sfx_play(SN_SFX_SPRING);
                    }
                }
                if (on_screen) {
                    sn_u8 ext = (sn_u8)(w->anim_ia_idx == idx &&
                        (w->anim_ia_timer >= 7u || (w->anim_ia_timer >= 2u && w->anim_ia_timer <= 4u)));
                    sn_entities_add_draw(w, (sn_s16)(ix + (ext ? 14 : 10)), (sn_s16)(iy - 4), ext ? OBJ_SPR_SPRING_DIAG_EXT : OBJ_SPR_SPRING_DIAG, 0u);
                }
                break;
            }

            case SN_IA_SPRING_BIG_UPLEFT:
            case SN_IA_SPRING_SMALL_UPLEFT: {
                /* SA1 spring.c sub_8022AB4/sub_8022E14; anim_0455 X-flipped v4 (-20,-27,0,-4), v6 (-20,-23,0,-9) */
                sn_s16 ox_s = (sn_s16)((p->off_x ? p->off_x : 6) + 6);
                if (px + ox_s >= (sn_s16)(ix - 20) && px - ox_s <= ix) {
                    sn_s16 oy_s = (sn_s16)((p->off_y ? p->off_y : 14) + 1);
                    sn_s16 hb_t = (itype == SN_IA_SPRING_BIG_UPLEFT) ? -27 : -23;
                    sn_s16 hb_b = (itype == SN_IA_SPRING_BIG_UPLEFT) ? -4 : -9;
                    if (py + oy_s >= (sn_s16)(iy + hb_t) && py - oy_s <= (sn_s16)(iy + hb_b)) {
                        sn_s16 acc = spring_accel(act->ia_d0[idx], act->ia_d1[idx]);
                        p->qSpeedAirX = (sn_s16)(-acc);
                        p->qSpeedAirY = (sn_s16)(-acc);
                        p->in_air = 1u;
                        p->jumping = 0u;
                        p->hurt_air = 0u;
                        p->on_platform = 0u;
                        p->spring_state = ((act->ia_d0[idx] & 1) != 0) ? 2u : 3u;
                        p->rolling = 0u;
                        p->air_roll_lock = 0u;
                        p->off_x = 6;
                        p->off_y = 14;
                        p->rotation = 0u;
                        p->ground_mode = 0u;
                        w->anim_ia_idx = idx;
                        w->anim_ia_timer = 14u;
                        sn_sfx_play(SN_SFX_SPRING);
                    }
                }
                if (on_screen) {
                    sn_u8 ext = (sn_u8)(w->anim_ia_idx == idx &&
                        (w->anim_ia_timer >= 7u || (w->anim_ia_timer >= 2u && w->anim_ia_timer <= 4u)));
                    sn_entities_add_draw(w, (sn_s16)(ix - (ext ? 14 : 10)), (sn_s16)(iy - 4), ext ? OBJ_SPR_SPRING_DIAG_EXT : OBJ_SPR_SPRING_DIAG, 1u);
                }
                break;
            }

            case SN_IA_BOOSTER:
            case SN_IA_BOOSTER_SLIGHT_LEFT:
            case SN_IA_BOOSTER_SLIGHT_RIGHT: {
                /* SA1 booster.c:216-265 + aid 471 v0 (-15,-6,7,0), v2 (-14,-6,9,1), v1 (-15,-9,6,2) */
                sn_u8  b_left = (act->ia_d1[idx] != 0) ? 1u : 0u;
                sn_s16 ox_s = (sn_s16)((p->off_x ? p->off_x : 6) + 5);
                sn_s16 oy_s = (sn_s16)((p->off_y ? p->off_y : 14) - 1);
                sn_s16 hl;
                sn_s16 hr;
                sn_s16 ht;
                sn_s16 hb;
                if (itype == SN_IA_BOOSTER_SLIGHT_LEFT) {
                    hl = b_left ? -9 : -14;
                    hr = b_left ? 14 : 9;
                    ht = -6;
                    hb = 1;
                } else if (itype == SN_IA_BOOSTER_SLIGHT_RIGHT) {
                    hl = b_left ? -6 : -15;
                    hr = b_left ? 15 : 6;
                    ht = -9;
                    hb = 2;
                } else {
                    hl = b_left ? -7 : -15;
                    hr = b_left ? 15 : 7;
                    ht = -6;
                    hb = 0;
                }
                if (on_screen) {
                    sn_u8 bt = (sn_u8)((anim_tick >> 2) & 3u);
                    sn_u8 bspr = (bt == 1u) ? OBJ_SPR_BOOSTER_1 : ((bt == 2u) ? OBJ_SPR_BOOSTER_2 : OBJ_SPR_BOOSTER);
                    sn_entities_add_draw(w, ix, (sn_s16)(iy + 2), bspr, b_left);
                }
                if (p->dead_timer == 0u && !p->in_air &&
                    px + ox_s >= (sn_s16)(ix + hl) && px - ox_s <= (sn_s16)(ix + hr) &&
                    py + oy_s >= (sn_s16)(iy + ht) && py - oy_s <= (sn_s16)(iy + hb)) {
                    p->tails_fly_state = 0u;
                    p->knux_state = SN_KNUX_NONE;
                    p->attack_kind = SN_ATK_NONE;
                    p->attack_timer = 0u;
                    p->combo_stage = 0u;
                    p->combo_next = 0u;
                    sn_sfx_play(SN_SFX_BOOSTER);
                    if (b_left) {
                        p->facing_left = 1u;
                        if (p->qSpeedGround > -0x0900) {
                            p->qSpeedGround = -0x0C00;
                            p->qSpeedAirX = -0x0C00;
                        }
                    } else {
                        p->facing_left = 0u;
                        if (p->qSpeedGround < 0x0900) {
                            p->qSpeedGround = 0x0C00;
                            p->qSpeedAirX = 0x0C00;
                        }
                    }
                }
                break;
            }

            case SN_IA_FORCE_SPIN: {
                /* SA1 034.c:44-65: allow airborne entry, shrink hitbox (6,9), lock input (cleared by IA 35), SFX */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= bl && px < br && py >= bt && py < bb) {
                    sn_u8 was_rolling = p->rolling;
                    p->halfpipe_mode = 0u;
                    p->halfpipe_stage = 0u;
                    w->halfpipe_active = 0u;
                    p->rolling = 1u;
                    p->control_lock = 30u;
                    set_shift_offsets(p, 6, 9);
                    if (!was_rolling) {
                        sn_sfx_play(SN_SFX_ATTACK);
                    }
                }
                break;
            }

            case SN_IA_MINILOOP_BASE: {
                /* ref: sa2-main (unverified) mini_loop_boost.c (IA 35): releases forced loop spin/lock on exit */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= bl && px <= br && py >= bt && py <= bb) {
                    p->control_lock = 0u;
                    p->halfpipe_mode = 0u;
                    p->halfpipe_stage = 0u;
                    w->halfpipe_active = 0u;
                }
                break;
            }

            case SN_IA_MINILOOP_START_BOOST: {
                /* ref: sa2-main (unverified) sa1/mini_loop.c: boost grounded floor entry speed to +Q(9.0) */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= bl && px <= br && py >= bt && py <= bb &&
                    !p->in_air && p->ground_mode == 0u && p->qSpeedGround >= 0) {
                    p->qSpeedGround = 0x0900;
                    p->rolling = 1u;
                    p->halfpipe_mode = 0u;
                    p->halfpipe_stage = 0u;
                    w->halfpipe_active = 0u;
                }
                break;
            }

            case SN_IA_MINILOOP_EXIT: {
                /* ref: sa2-main (unverified) sa1/mini_loop.c: grounded inside box -> -Q(7.25) (-0x0740) */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= bl && px <= br && py >= bt && py <= bb && !p->in_air) {
                    p->qSpeedGround = -0x0740;
                    p->halfpipe_mode = 0u;
                    p->halfpipe_stage = 0u;
                    w->halfpipe_active = 0u;
                }
                break;
            }

            case SN_IA_MINILOOP_ENTRANCE: {
                /* Flip entering floor runner onto ceiling (0x80) clockwise around mini-loop */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= bl && px <= br && py >= bt && py <= bb &&
                    !p->in_air && p->ground_mode == 0u && p->qSpeedGround > 0) {
                    p->rotation = 0x80u;
                    p->ground_mode = 2u;
                    p->qSpeedGround = (sn_s16)(-p->qSpeedGround);
                    p->halfpipe_mode = 0u;
                    p->halfpipe_stage = 0u;
                    w->halfpipe_active = 0u;
                }
                break;
            }

            case SN_IA_HALFPIPE_START:
            case SN_IA_HALFPIPE_END: {
                /* Extracted into standalone helper to prevent NgpCraft 0.1.0-alpha from clobbering
                 * br in HL during SN_Q(p->off_y) shift (observed in scen_z1_halfpipe device trace). */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= bl && px < br && py >= bt && py < bb) {
                    halfpipe_try_trigger(w, p, (sn_u8)(itype == SN_IA_HALFPIPE_START),
                                         ix, iy, bl, br);
                }
                break;
            }

            case SN_IA_FORCED_SLIDE: {
                /* ref: sa2-main (unverified) forced_slide.c: grounded-only, d0!=0 -> -Q(4.0) LEFT, d0==0 -> +Q(4.0) RIGHT */
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                if (!p->in_air && !p->on_platform &&
                    px >= ix && px <= (sn_s16)(ix + bw) && py >= iy && py <= (sn_s16)(iy + bh)) {
                    sn_s16 spd = (act->ia_d0[idx] != 0) ? -0x0400 : 0x0400;
                    p->facing_left = (act->ia_d0[idx] != 0) ? 1u : 0u;
                    p->qSpeedGround = spd;
                    p->qSpeedAirX = spd;
                    p->qSpeedAirY = 0;
                    p->rolling = 0u;
                    if (act->zone_id == SN_ZONE_AIZ) {
                        sn_entities_add_draw(w, px, (sn_s16)(py + 8), OBJ_SPR_AIZ_MUD_SPLASH, 0u);
                    }
                }
                break;
            }

            case SN_IA_TRAMPOLINE:
                if (on_screen) {
                    sn_u8 tspr;
                    if (act->zone_id == SN_ZONE_SBZ) {
                        tspr = OBJ_SPR_SBZ_TRAMPOLINE;
                    } else {
                        tspr = (w->anim_ia_timer > 0u && w->anim_ia_idx == idx)
                            ? OBJ_SPR_TRAMPOLINE_1 : OBJ_SPR_TRAMPOLINE;
                    }
                    sn_entities_add_draw(w, ix, (sn_s16)(iy + ((act->zone_id == SN_ZONE_NGHZ) ? 4 : 2)), tspr, 0u);
                }
                if (dx >= -24 && dx <= 24 && dy >= -22 && dy <= 8 && (!p->in_air || p->qSpeedAirY >= 0)) {
                    /* ref: sa2-main (unverified) trampoline.c: (vy >> 5) - (vy + (vy >> 2)) clamped [-Q(10.99), -Q(3.75)] */
                    sn_s32 vy = p->in_air ? (sn_s32)p->qSpeedAirY : 0;
                    sn_s32 bvy = (vy >> 5) - (vy + (vy >> 2));
                    if (bvy > -0x03C0) bvy = -0x03C0;
                    if (bvy < -0x0AFE) bvy = -0x0AFE;
                    p->qSpeedAirY = (sn_s16)bvy;
                    p->in_air = 1u;
                    p->jumping = 0u;
                    p->hurt_air = 0u;
                    p->on_platform = 0u;
                    p->spring_state = 2u;
                    p->rolling = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    w->anim_ia_idx = idx;
                    w->anim_ia_timer = 14u;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_BOUNCE_BLOCK: {
                /* SA1 bounce_block.c sub_80753D0: Coll_Player_Platform with zone anim hitbox + -Q(5.0) bounce */
                sn_s8 bb_t;
                sn_s8 bb_b;
                if (on_screen) {
                    sn_s16 by = iy;
                    sn_u8 bspr;
                    if (w->anim_ia_timer > 0u && w->anim_ia_idx == idx) {
                        if (w->anim_ia_timer > 9u) by = (sn_s16)(iy + 3);
                        else if (w->anim_ia_timer > 4u) by = (sn_s16)(iy - 2);
                        else by = (sn_s16)(iy + 1);
                    }
                    if (act->zone_id == SN_ZONE_Z6) {
                        bspr = (act->act_index == SN_ACT_Z6_1) ? OBJ_SPR_Z6_BOUNCE_A1 : OBJ_SPR_Z6_BOUNCE_A2;
                        by = (sn_s16)(by + 3);
                    } else if (act->zone_id == SN_ZONE_AIZ) bspr = OBJ_SPR_AIZ_BOUNCE_BLK;
                    else if (act->zone_id == SN_ZONE_SBZ) bspr = OBJ_SPR_SBZ_BOUNCE_BLK;
                    else bspr = OBJ_SPR_BOUNCE_BLOCK;
                    sn_entities_add_draw(w, ix, by, bspr, 0u);
                }
                if (act->zone_id == SN_ZONE_AIZ) {
                    bb_t = -6;
                    bb_b = 12;
                } else if (act->zone_id == SN_ZONE_SBZ) {
                    bb_t = -8;
                    bb_b = 9;
                } else {
                    bb_t = -5;
                    bb_b = 11;
                }
                if (!p->ia_override && p->dead_timer == 0u) {
                    sn_u8 hit = coll_player_platform(p, ix, iy, -15, bb_t, 15, bb_b);
                    if ((hit & 1u) != 0u) {
                        p->on_platform = 0u;
                        p->in_air = 1u;
                        p->jumping = 0u;
                        p->hurt_air = 0u;
                        p->rolling = 0u;
                        p->spring_state = 4u;
                        p->rotation = 0u;
                        p->ground_mode = 0u;
                        p->qSpeedAirY = -0x0500;
                        if (p->active_char == SN_CHAR_ID_AMY) {
                            p->amy_air_mode = SN_AMY_AIR_HAMMER_JUMP;
                            p->amy_step_stage = 0u;
                        }
                        set_shift_offsets(p, 6, 14);
                        w->anim_ia_idx = idx;
                        w->anim_ia_timer = 14u;
                        sn_sfx_play(SN_SFX_SPRING);
                    }
                }
                break;
            }

            case SN_IA_INCLINE_RAMP: {
                /* ref: sa2-main (unverified) incline_ramp.c: vy = -Q(8.0), vx += +/-Q(4.0) clamped to +/-Q(12.0) */
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                if (bw < 16) bw = 32;
                if (bh < 16) bh = 32;
                if (px >= ix && px <= (sn_s16)(ix + bw) && py >= iy && py <= (sn_s16)(iy + bh)) {
                    sn_s16 cur_vx = p->in_air ? p->qSpeedAirX : p->qSpeedGround;
                    if (act->ia_d0[idx] != 0) {
                        if (cur_vx > 0x0400) {
                            sn_s32 nvx = (sn_s32)cur_vx + 0x0400;
                            if (nvx > 0x0C00) nvx = 0x0C00;
                            p->qSpeedAirX = (sn_s16)nvx;
                            p->qSpeedAirY = -0x0800;
                            p->in_air = 1u;
                            p->jumping = 0u;
                            p->on_platform = 0u;
                            p->spring_state = 3u;
                            p->rotation = 0u;
                            p->ground_mode = 0u;
                            sn_sfx_play(SN_SFX_SPRING);
                        }
                    } else {
                        if (cur_vx < -0x0400) {
                            sn_s32 nvx = (sn_s32)cur_vx - 0x0400;
                            if (nvx < -0x0C00) nvx = -0x0C00;
                            p->qSpeedAirX = (sn_s16)nvx;
                            p->qSpeedAirY = -0x0800;
                            p->in_air = 1u;
                            p->jumping = 0u;
                            p->on_platform = 0u;
                            p->spring_state = 3u;
                            p->rotation = 0u;
                            p->ground_mode = 0u;
                            sn_sfx_play(SN_SFX_SPRING);
                        }
                    }
                }
                break;
            }

            case SN_IA_WATERFALL: {
                if (act->zone_id == SN_ZONE_AIZ) {
                    /* SA1 waterfall.c Task_WaterfallZone5: quicksand box [ix..ix+u2*8] x [iy+d1*8..iy+d1*8+u3*8] */
                    sn_s16 br = (sn_s16)(ix + (sn_s16)act->ia_d2[idx] * 8);
                    sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                    sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                    if (p->dead_timer == 0u && px >= ix && px <= br && py >= bt && py <= bb) {
                        if (p->qSpeedAirY >= 0) {
                            sn_u8 jmask = p->control_swap ? SN_IN_A : SN_IN_B;
                            if (p->last_pad_pressed & jmask) {
                                p->qSpeedAirY = -0x0270;
                                p->rolling = 1u;
                            } else {
                                p->in_air = 0u;
                                p->rolling = 0u;
                                p->qWorldY += 0x00B0L;
                                if (p->qSpeedAirY > 0) {
                                    p->qSpeedAirY = 0;
                                }
                                if (p->last_pad_held & SN_IN_LEFT) {
                                    p->qSpeedGround = (sn_s16)(p->qSpeedGround + 4);
                                } else if (p->last_pad_held & SN_IN_RIGHT) {
                                    p->qSpeedGround = (sn_s16)(p->qSpeedGround - 4);
                                } else {
                                    sn_s16 gs = p->qSpeedGround;
                                    sn_s16 drag = (gs < 0)
                                        ? (sn_s16)(-(((sn_u16)(-gs)) / 20u))
                                        : (sn_s16)(((sn_u16)gs) / 20u);
                                    p->qSpeedGround = (sn_s16)(gs - drag);
                                }
                            }
                        }
                        sn_entities_add_draw(
                            w, px, (sn_s16)(py + 10),
                            (anim_tick & 4u) ? OBJ_SPR_AIZ_WATER_SPL_1 : OBJ_SPR_AIZ_WATER_SPL_0, 0u
                        );
                    }
                } else {
                    /* Retail waterfall.c (Zone 1): foam splash when Sonic runs through */
                    sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                    sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                    sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                    sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                    if (px >= bl && px <= br && py >= bt && py <= bb) {
                        sn_u8 wspr = (anim_tick & 4u) ? OBJ_SPR_WATER_SPLASH1 : OBJ_SPR_WATER_SPLASH;
                        sn_entities_add_draw(w, px, py + 6, wspr, 0u);
                    }
                }
                break;
            }

            case SN_IA_SHRUBBERY: {
                /* Retail shrubbery.c (34 across Act 2 foliage): fluttering leaf burst */
                sn_s16 br = (sn_s16)(ix + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bb = (sn_s16)(iy + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= ix && px <= br && py >= iy && py <= bb && (anim_tick & 7u) == 0u) {
                    if (p->qSpeedGround != 0 || p->qSpeedAirX != 0) {
                        sn_entities_spawn_particle(w, px, py - 4, OBJ_SPR_SHRUB_LEAF, 14u);
                    }
                }
                break;
            }

            case SN_IA_WATER_BRIDGE: {
                /* ref: sa2-main (unverified) water_bridge.c: sinusoidal arching waterfall run (NOT flat platforms!) */
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                sn_s16 br = (sn_s16)(bl + bw);
                sn_s16 bb = (sn_s16)(bt + bh);
                sn_s16 pfeet = (sn_s16)(py + 14);
                if (bw > 0 && bh > 0 && px >= bl && px < (sn_s16)(br - 12) && pfeet >= bt - 16 && pfeet <= bb + 16) {
                    sn_s16 rel_x = (sn_s16)(px - bl);
                    sn_u8  theta = (sn_u8)sn_muldiv_s16(rel_x, 127, bw);
                    sn_s16 arch_y = (sn_s16)(bb - SN_MUL_S16_SHR8(SN_SIN_24_8(theta), bh));
                    if (pfeet >= arch_y - 16 && pfeet <= arch_y + 24) {
                        sn_s16 vx = p->in_air ? p->qSpeedAirX : p->qSpeedGround;
                        sn_s16 qcos = SN_COS_24_8(theta);
                        sn_s16 vy;
                        vx = (sn_s16)(vx + 0x0040);
                        if (vx < 0x0480) vx = 0x0480;
                        if (vx > 0x0800) vx = 0x0800;
                        p->qSpeedGround = vx;
                        p->qSpeedAirX = vx;
                        vy = (sn_s16)((-SN_MUL_S16_SHR8(SN_MUL_S16_SHR8(bh, qcos), vx)) - 42);
                        /* Smooth exit lift on final 28 px so Sonic clears the right grass ledge cleanly */
                        if (px >= (sn_s16)(br - 28) && vy > -0x0140) {
                            vy = -0x0140;
                        }
                        if (vy < -0x0800) vy = -0x0800;
                        if (vy > 0x0800) vy = 0x0800;
                        p->qWorldY = SN_Q(arch_y - 14);
                        p->qSpeedAirY = vy;
                        p->in_air = 1u;
                        p->jumping = 0u;
                        p->on_platform = 0u;
                        p->rolling = 0u;
                        p->facing_left = 0u;
                        p->rotation = 0u;
                        p->ground_mode = 0u;
                        sn_entities_add_draw(
                            w, px + 4, arch_y - 2,
                            (anim_tick & 4u) ? OBJ_SPR_WATER_SPLASH1 : OBJ_SPR_WATER_SPLASH,
                            0u
                        );
                    }
                }
                break;
            }

            case SN_IA_WATER_BRIDGE_SPLASH:
                /* Retail water_bridge_splash.c (IA 43): continuous foaming splash at arch landing */
                if (on_screen) {
                    sn_u8 aspr = (anim_tick & 4u) ? OBJ_SPR_WATER_ARCH1 : OBJ_SPR_WATER_ARCH;
                    sn_entities_add_draw(w, ix, iy + 8, aspr, 0u);
                }
                break;

            case SN_IA_PLATFORM_THIN:
                /* Handled by hot fast-dispatch before switch(itype) above */
                break;

            case SN_IA_SMALL_FALL_BLOCK: {
                /* SA1 small_fall_block.c (X-Zone, 27 instances):
                 * HITBOX(0, -8, -13, 8, 8) top-solid, 30f delay on stand, then gravity +0x2A,
                 * rides player downward while timer <= 32, detaches on timer > 32.
                 * Lazy SnPlatState allocation: intact (state 0) blocks do not occupy SN_MAX_PLATS
                 * until Sonic actually stands on them. */
                SnPlatState *pl = find_active_plat(w, idx);
                sn_s16 cur_y = iy;
                sn_u8  vis = 1u;
                sn_u8  res = 0u;

                if (pl) {
                    if (pl->state == 0u) {
                        if (w->fall_block_stood == idx ||
                            (p->qSpeedAirY >= 0 && p->dead_timer == 0u && !p->ia_override &&
                             dx >= -24 && dx <= 24 && dy >= -29 && dy <= 24)) {
                            res = coll_player_small_fall_block(w, p, idx, ix, iy);
                            if (res & 1u) {
                                stood_on_any = 1u;
                                if (w->fall_block_stood == idx) {
                                    pl->state = 1u;
                                    pl->timer = 30u;
                                }
                            }
                        }
                    } else if (pl->state == 1u) {
                        if (w->fall_block_stood == idx ||
                            (p->qSpeedAirY >= 0 && p->dead_timer == 0u && !p->ia_override &&
                             dx >= -24 && dx <= 24 && dy >= -29 && dy <= 24)) {
                            res = coll_player_small_fall_block(w, p, idx, ix, iy);
                            if (res & 1u) {
                                stood_on_any = 1u;
                            }
                        }
                        if (pl->timer > 0u) {
                            pl->timer--;
                        }
                        if (pl->timer == 0u) {
                            pl->state = 2u;
                            pl->timer = 0u;
                            pl->fall_y = 0;
                            pl->fall_frac = 0u;
                            pl->fall_vy = 0;
                        }
                    } else if (pl->state == 2u) {
                        sn_s32 q_drop;
                        sn_s16 sx;
                        sn_s16 sy;
                        pl->fall_vy = (sn_s16)(pl->fall_vy + 0x2A);
                        q_drop = ((sn_s32)pl->fall_y << 8) | (sn_s32)(sn_u32)pl->fall_frac;
                        q_drop += (sn_s32)pl->fall_vy;
                        pl->fall_y = (sn_s16)(q_drop >> 8);
                        pl->fall_frac = (sn_u8)(q_drop & 0xFFL);
                        if (pl->timer < 255u) {
                            pl->timer++;
                        }
                        cur_y = (sn_s16)(iy + pl->fall_y);

                        if (p->on_platform == 1u && w->fall_block_stood == idx) {
                            if (pl->timer > 32u) {
                                p->in_air = 1u;
                                p->on_platform = 0u;
                                p->qSpeedAirY = pl->fall_vy;
                                w->fall_block_stood = 0xFFFFu;
                            } else {
                                sn_s32 pqy_r = p->qWorldY;
                                pqy_r += SN_Q(1) + (sn_s32)pl->fall_vy;
                                p->qWorldY = pqy_r;
                                if (pl->timer == 32u) {
                                    stood_on_any = 1u;
                                }
                            }
                        }
                        if (pl->timer < 32u) {
                            if (w->fall_block_stood == idx ||
                                (p->qSpeedAirY >= 0 && p->dead_timer == 0u && !p->ia_override &&
                                 dx >= -24 && dx <= 24 &&
                                 py >= (sn_s16)(cur_y - 29) && py <= (sn_s16)(cur_y + 24))) {
                                res = coll_player_small_fall_block(w, p, idx, ix, cur_y);
                                if (res & 1u) {
                                    stood_on_any = 1u;
                                }
                            }
                        }

                        sx = (sn_s16)(ix - p->cam_x);
                        sy = (sn_s16)(cur_y - p->cam_y);
                        if (sx < -64 || sx > (SN_VIRT_W + 64) || sy < -64 || sy > (SN_VIRT_H + 64)) {
                            pl->state = 3u;
                            vis = 0u;
                            if (w->fall_block_stood == idx) {
                                w->fall_block_stood = 0xFFFFu;
                            }
                        }
                    } else {
                        vis = 0u;
                    }

                    if (act->act_index == SN_ACT_Z7_1 && idx < 32u) {
                        /* Render intact/waiting X-Zone fall blocks on SCR1 (0 OAM);
                         * switch to 6-cell OAM only while actively falling (state == 2). */
                        if (pl->state >= 2u) {
                            if (idx < 16u) {
                                w->z7_fall_omitted_lo |= (sn_u16)(1u << idx);
                            } else {
                                w->z7_fall_omitted_hi |= (sn_u16)(1u << (idx - 16u));
                            }
                        } else {
                            if (idx < 16u) {
                                w->z7_fall_omitted_lo &= (sn_u16)(~(1u << idx));
                            } else {
                                w->z7_fall_omitted_hi &= (sn_u16)(~(1u << (idx - 16u)));
                            }
                            vis = 0u;
                        }
                    }

                    if (vis) {
                        sn_u8 sag = pl->sag;
                        sn_s16 sag_dy;
                        if (p->on_platform == 1u && w->fall_block_stood == idx) {
                            if (sag < 16u) {
                                sag++;
                            }
                        } else if (sag > 0u) {
                            sag--;
                        }
                        pl->sag = sag;
                        sag_dy = (sn_s16)(SN_SIN((sn_u16)sag << 4) >> 12);
                        if (ix >= min_x && ix <= max_x && cur_y >= min_y && cur_y <= max_y) {
                            sn_entities_add_draw(w, ix, (sn_s16)(cur_y + sag_dy - 4), OBJ_SPR_Z7_FALL_BLOCK, 0u);
                        }
                    }
                } else {
                    if (w->fall_block_stood == idx ||
                        (p->qSpeedAirY >= 0 && p->dead_timer == 0u && !p->ia_override &&
                         dx >= -24 && dx <= 24 && dy >= -29 && dy <= 24)) {
                        res = coll_player_small_fall_block(w, p, idx, ix, iy);
                        if (res & 1u) {
                            stood_on_any = 1u;
                            if (w->fall_block_stood == idx) {
                                pl = find_or_alloc_plat(w, idx);
                                if (pl) {
                                    pl->state = 1u;
                                    pl->timer = 30u;
                                }
                            }
                        }
                    }
                    if (act->act_index == SN_ACT_Z7_1 && idx < 32u) {
                        if (idx < 16u) {
                            w->z7_fall_omitted_lo &= (sn_u16)(~(1u << idx));
                        } else {
                            w->z7_fall_omitted_hi &= (sn_u16)(~(1u << (idx - 16u)));
                        }
                    } else if (on_screen) {
                        sn_entities_add_draw(w, ix, (sn_s16)(iy - 4), OBJ_SPR_Z7_FALL_BLOCK, 0u);
                    }
                }
                break;
            }

            case SN_IA_PLATFORM_FALLING:
            case SN_IA_PLATFORM_CRUMBLING: {
                SnPlatState *pl = find_active_plat(w, idx);
                sn_s16 cur_y = iy;
                sn_u8  solid = 1u;
                sn_u8  vis = 1u;
                sn_s16 pdy;
                if (pl) {
                    if (pl->state == 1u) {
                        if (pl->timer > 0u) {
                            pl->timer--;
                        } else {
                            pl->state = 2u;
                            if (itype == SN_IA_PLATFORM_CRUMBLING) {
                                sn_entities_spawn_particle(w, ix, iy, OBJ_SPR_EXPLOSION, 12u);
                            }
                        }
                    } else if (pl->state == 2u) {
                        if (itype == SN_IA_PLATFORM_FALLING) {
                            if (pl->fall_y < 180) pl->fall_y = (sn_s16)(pl->fall_y + 3);
                            cur_y = (sn_s16)(iy + pl->fall_y);
                            if (pl->fall_y >= 160) vis = 0u;
                        } else {
                            vis = 0u;
                        }
                        solid = 0u;
                    }
                }
                if (vis && cur_y >= min_y && cur_y <= max_y && ix >= min_x && ix <= max_x) {
                    sn_s16 draw_x = (pl && pl->state == 1u && (pl->timer & 2u)) ? (sn_s16)(ix + 1) : ix;
                    sn_s16 draw_y = cur_y;
                    sn_u8 spr;
                    if (act->zone_id == SN_ZONE_Z6) {
                        if (itype == SN_IA_PLATFORM_CRUMBLING) {
                            spr = OBJ_SPR_Z6_CRUMBLE_A2;
                            draw_y = (sn_s16)(cur_y + 6);
                        } else {
                            spr = (act->act_index == SN_ACT_Z6_1) ? OBJ_SPR_Z6_PLAT_H_A1 : OBJ_SPR_Z6_PLAT_H_A2;
                            draw_y = cur_y;
                        }
                    } else if (act->zone_id == SN_ZONE_AIZ) {
                        spr = OBJ_SPR_AIZ_PLAT_HORZ;
                        draw_y = (sn_s16)(cur_y + 7);
                    } else if (act->zone_id == SN_ZONE_IMZ) {
                        spr = OBJ_SPR_IMZ_PLAT_HORZ;
                        draw_y = (sn_s16)(cur_y + 7);
                    } else if (act->zone_id == SN_ZONE_CPZ) {
                        spr = OBJ_SPR_CPZ_PLAT_HORZ;
                        draw_y = (sn_s16)(cur_y + 7);
                    } else if (act->zone_id == SN_ZONE_SBZ) {
                        spr = (itype == SN_IA_PLATFORM_CRUMBLING) ? OBJ_SPR_SBZ_CRUMBLE : OBJ_SPR_SBZ_PLATFORM;
                        draw_y = (itype == SN_IA_PLATFORM_CRUMBLING) ? (sn_s16)(cur_y + 7) : (sn_s16)(cur_y + 6);
                    } else {
                        spr = (itype == SN_IA_PLATFORM_CRUMBLING) ? OBJ_SPR_CRUMBLE : OBJ_SPR_PLATFORM;
                    }
                    sn_entities_add_draw(w, draw_x, draw_y, spr, 0u);
                }
                pdy = (sn_s16)(py - cur_y);
                {
                    sn_u8  grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
                    sn_s16 hw = (act->zone_id == SN_ZONE_NGHZ) ? 20
                        : ((itype == SN_IA_PLATFORM_CRUMBLING) ? 30
                           : ((act->zone_id == SN_ZONE_Z6) ? (sn_s16)(24 + (p->off_x ? p->off_x : 6)) : 24));
                    sn_s16 poy_p = (sn_s16)(p->off_y ? p->off_y : 14);
                    sn_s16 top_d = (act->zone_id == SN_ZONE_NGHZ || (act->zone_id == SN_ZONE_Z6 && itype == SN_IA_PLATFORM_FALLING)) ? 8 : 2;
                    sn_s16 snap_y = grav_inv
                        ? (sn_s16)(cur_y + top_d + poy_p)
                        : (sn_s16)(cur_y - top_d - poy_p);
                    sn_s16 prev_py = grav_inv
                        ? (sn_s16)(py + (p->in_air ? (p->qSpeedAirY >> 8) : 0))
                        : (sn_s16)(py - (p->in_air ? (p->qSpeedAirY >> 8) : 0));
                    sn_s16 min_pdy = (sn_s16)(-(top_d + poy_p));
                    sn_u8  in_band = grav_inv
                        ? (sn_u8)((pdy >= -4 && pdy <= (sn_s16)(-min_pdy)) ||
                                  (p->in_air && prev_py >= (sn_s16)(cur_y + 10) && py <= (sn_s16)(cur_y + top_d + poy_p + 2)))
                        : (sn_u8)((pdy >= min_pdy && pdy <= 4) ||
                                  (p->in_air && prev_py <= (sn_s16)(cur_y - 10) && py >= (sn_s16)(cur_y - top_d - poy_p - 2)));
                    if (solid && !p->ia_override && (!p->in_air || p->qSpeedAirY >= 0) &&
                        ((act->zone_id == SN_ZONE_Z6 && itype == SN_IA_PLATFORM_FALLING)
                             ? (dx > (sn_s16)(-hw) && dx < hw)
                             : (dx >= (sn_s16)(-hw) && dx <= hw)) &&
                        in_band) {
                        if (act->zone_id == SN_ZONE_Z6 && itype == SN_IA_PLATFORM_FALLING) {
                            p->qWorldY = (p->qWorldY & 0xFFL) + SN_Q(snap_y);
                        } else {
                            p->qWorldY = SN_Q(snap_y);
                        }
                        if (p->in_air) {
                            p->qSpeedGround = p->qSpeedAirX;
                            p->qSpeedAirY = 0;
                            p->in_air = 0u;
                            p->jumping = 0u;
                            p->spring_state = 0u;
                            p->rolling = 0u;
                            p->hurt_air = 0u;
                        }
                        p->on_platform = 1u;
                        stood_on_any = 1u;
                        p->rotation = 0u;
                        p->ground_mode = 0u;
                        if (!pl) {
                            pl = find_or_alloc_plat(w, idx);
                        }
                        if (pl && pl->state == 0u) {
                            pl->state = 1u;
                            pl->timer = 30u;
                        }
                    }
                }
                break;
            }

            case SN_IA_GRIND_RAIL_START: {
                /* SA1 grind_rail.c Task_GrindRailStart: Tails and Knuckles do not attach to grind rails;
                 * [ix..ix+u2*8] x [iy..iy+u3*8], flips layer ^= 1 onto the rail collision layer. */
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                sn_s16 cur_vx = p->in_air ? p->qSpeedAirX : p->qSpeedGround;
                if (p->active_char == SN_CHAR_ID_TAILS || p->active_char == SN_CHAR_ID_KNUCKLES) {
                    break;
                }
                if (bw < 16) bw = 24;
                if (bh < 16) bh = 16;
                if (!p->grinding && p->qSpeedAirY >= 0 && cur_vx > 0 &&
                    px >= ix && px <= (sn_s16)(ix + bw) && py >= iy && py <= (sn_s16)(iy + bh)) {
                    p->grinding = 1u;
                    p->layer ^= 1u;
                    p->rolling = 0u;
                    p->jumping = 0u;
                    p->facing_left = 0u;
                    if (p->qSpeedAirX < 0x0080) p->qSpeedAirX = 0x0080;
                    if (!p->in_air) {
                        if (p->qSpeedGround < 0x00C0) p->qSpeedGround = 0x00C0;
                        p->off_x = 6;
                        p->off_y = 14;
                    }
                }
                break;
            }

            case SN_IA_GRIND_RAIL_END: {
                /* ref: sa2-main (unverified) grind_rail.c: auto-jump -Q(4.0) past midpoint, or extra-jump -Q(6.0) on Jump */
                sn_s16 bw = (sn_s16)act->ia_d2[idx] * 8;
                sn_s16 bh = (sn_s16)act->ia_d3[idx] * 8;
                sn_u8  jmask = p->control_swap ? SN_IN_A : SN_IN_B;
                if (bw < 32) bw = 64;
                if (bh < 24) bh = 32;
                if (p->grinding &&
                    px >= ix && px <= (sn_s16)(ix + bw) && py >= (sn_s16)(iy - 16) && py <= (sn_s16)(iy + bh + 16)) {
                    if (px > (sn_s16)(ix + (bw >> 1))) {
                        sn_player_clear_grinding(p);
                        p->in_air = 1u;
                        p->jumping = 0u;
                        p->spring_state = 1u;
                        p->qSpeedAirX = (p->qSpeedGround > 0x0400) ? p->qSpeedGround : 0x0480;
                        p->qSpeedAirY = -0x0400;
                        sn_sfx_play(SN_SFX_JUMP);
                    } else if (p->last_pad_held & jmask) {
                        sn_player_clear_grinding(p);
                        p->in_air = 1u;
                        p->jumping = 0u;
                        p->spring_state = 3u;
                        p->qSpeedAirX = (p->qSpeedGround > 0x0400) ? p->qSpeedGround : 0x0480;
                        p->qSpeedAirY = -0x0600;
                        sn_sfx_play(SN_SFX_JUMP);
                    }
                }
                break;
            }

            case SN_IA_WALL_POLE_RIGHT:
                /* ref: sa2-main (unverified) red_flag_and_pole.c (IA 45): mounted on right wall, sticks LEFT.
                 * Grabs Sonic on ANY touch (even while rising/jumping up!), bends 7f, whips up 58px, launches -Q(7.5). */
                if (on_screen && !(w->ride_kind == 9u && w->ride_ia_idx == idx)) {
                    sn_entities_add_draw(w, (sn_s16)(ix - 10), iy, OBJ_SPR_BOUNCY_BAR, 1u);
                }
                if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u &&
                    dx >= -32 && dx <= 4 && dy >= -22 && dy <= 24) {
                    w->ride_kind = 9u;
                    w->ride_ia_idx = idx;
                    w->ride_substate = 1u;
                    w->ride_timer = 0u;
                    w->ride_ox = ix;
                    w->ride_oy = iy;
                    p->ia_override = 1u;
                    p->hanging = 1u;
                    p->in_air = 0u;
                    p->jumping = 0u;
                    p->on_platform = 0u;
                    p->rolling = 0u;
                    p->facing_left = 0u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    p->qWorldX = SN_Q(ix - 10);
                    p->qWorldY = SN_Q(iy + 16);
                    p->qSpeedAirX = 0;
                    p->qSpeedAirY = 0;
                    p->qSpeedGround = 0;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_WALL_POLE_LEFT:
                /* ref: sa2-main (unverified) red_flag_and_pole.c (IA 44): mounted on left wall, sticks RIGHT. */
                if (on_screen && !(w->ride_kind == 9u && w->ride_ia_idx == idx)) {
                    sn_entities_add_draw(w, (sn_s16)(ix + 10), iy, OBJ_SPR_BOUNCY_BAR, 0u);
                }
                if (w->ride_kind == 0u && w->ride_cooldown == 0u && !p->hurt_air && p->dead_timer == 0u &&
                    dx >= -4 && dx <= 32 && dy >= -22 && dy <= 24) {
                    w->ride_kind = 9u;
                    w->ride_ia_idx = idx;
                    w->ride_substate = 0u;
                    w->ride_timer = 0u;
                    w->ride_ox = ix;
                    w->ride_oy = iy;
                    p->ia_override = 1u;
                    p->hanging = 1u;
                    p->in_air = 0u;
                    p->jumping = 0u;
                    p->on_platform = 0u;
                    p->rolling = 0u;
                    p->facing_left = 1u;
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    p->qWorldX = SN_Q(ix + 10);
                    p->qWorldY = SN_Q(iy + 16);
                    p->qSpeedAirX = 0;
                    p->qSpeedAirY = 0;
                    p->qSpeedGround = 0;
                    sn_sfx_play(SN_SFX_SPRING);
                }
                break;

            case SN_IA_SPIKES_UP: {
                /* Source: SA1 EU ROM Task_Spikes_Up (0x08020191) hitbox (-16, -21, 15, 3) */
                if (on_screen) sn_entities_add_draw(w, ix, (sn_s16)(iy + 3), OBJ_SPR_SPIKES_UP, 0u);
                if (!p->ia_override) {
                    sn_u8 grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
                    sn_u8 sp_res = coll_player_platform(p, ix, iy, -16, -21, 15, 3);
                    if (sp_res & 1u) {
                        stood_on_any = 1u;
                    }
                    if (grav_inv ? ((sp_res & 2u) != 0u) : ((sp_res & 1u) != 0u)) {
                        sn_entities_hurt_player(w, p, ix);
                    }
                }
                break;
            }

            case SN_IA_SPIKES_DOWN: {
                /* SA1 spikes.c:76-114: V-flipped sprite + solid bottom hurt */
                if (on_screen) sn_entities_add_draw(w, ix, (sn_s16)(iy - 2), OBJ_SPR_SPIKES_UP, 0x02u);
                if (!p->ia_override) {
                    sn_u8 grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
                    sn_u8 sp_res = coll_player_platform(p, ix, iy, -16, -3, 15, 21);
                    if (sp_res & 1u) {
                        stood_on_any = 1u;
                    }
                    if (grav_inv ? ((sp_res & 1u) != 0u) : ((sp_res & 2u) != 0u)) {
                        sn_entities_hurt_player(w, p, ix);
                    }
                }
                break;
            }

            case SN_IA_SPIKES_HIDING_UP: {
                /* SA1 spikes.c sub_8020F2C: 128f cycle, visible 60..127, solid/damage variant 2 strictly 64..123 */
                sn_u8 sp0C = (sn_u8)(w->stage_time & 127u);
                if (sp0C >= 60u && on_screen) {
                    sn_entities_add_draw(w, ix, (sn_s16)(iy + 3), OBJ_SPR_SPIKES_UP, 0u);
                }
                if (sp0C >= 64u && sp0C < 124u) {
                    if (!p->ia_override) {
                        sn_u8 grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
                        sn_u8 sp_res = coll_player_platform(p, ix, iy, -16, -21, 15, 3);
                        if (sp_res & 1u) {
                            stood_on_any = 1u;
                        }
                        if (grav_inv ? ((sp_res & 2u) != 0u) : ((sp_res & 1u) != 0u)) {
                            sn_entities_hurt_player(w, p, ix);
                        }
                    }
                } else if (p->pushing && dx >= -30 && dx <= 29 && dy >= -35 && dy <= 17) {
                    p->pushing = 0u;
                }
                break;
            }

            case SN_IA_SPIKES_HIDING_DOWN: {
                /* SA1 spikes.c sub_8021208: 128f cycle, visible 60..127, solid/damage variant 2 strictly 64..123 */
                sn_u8 sp0C = (sn_u8)(w->stage_time & 127u);
                if (sp0C >= 60u && on_screen) {
                    sn_entities_add_draw(w, ix, (sn_s16)(iy - 2), OBJ_SPR_SPIKES_UP, 0x02u);
                }
                if (sp0C >= 64u && sp0C < 124u) {
                    if (!p->ia_override) {
                        sn_u8 grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
                        sn_u8 sp_res = coll_player_platform(p, ix, iy, -16, -3, 15, 21);
                        if (sp_res & 1u) {
                            stood_on_any = 1u;
                        }
                        if (grav_inv ? ((sp_res & 1u) != 0u) : ((sp_res & 2u) != 0u)) {
                            sn_entities_hurt_player(w, p, ix);
                        }
                    }
                } else if (p->pushing && dx >= -30 && dx <= 29 && dy >= -17 && dy <= 35) {
                    p->pushing = 0u;
                }
                break;
            }

            case SN_IA_SPIKES_LEFT: {
                /* SA1 spikes.c:255,291-295: index 3 (IA__SPIKES__NORMAL_LEFT) faces LEFT
                 * (OBJ_SPR_SPIKES_LEFT is pre-mirrored left -> flip=0) and hurts on 0x20000 (4u, left face). */
                if (on_screen) sn_entities_add_draw(w, (sn_s16)(ix - 11), (sn_s16)(iy - 15), OBJ_SPR_SPIKES_LEFT, 0u);
                if (!p->ia_override) {
                    sn_u8 sp_res = coll_player_platform(p, ix, iy, -21, -15, 3, 14);
                    if (sp_res & 4u) {
                        sn_entities_hurt_player(w, p, ix);
                    } else if (sp_res & 1u) {
                        stood_on_any = 1u;
                    }
                }
                break;
            }

            case SN_IA_SPIKES_RIGHT: {
                /* SA1 spikes.c:255,302-306: index 4 (IA__SPIKES__NORMAL_RIGHT) faces RIGHT
                 * (flip=1 mirrors OBJ_SPR_SPIKES_LEFT to face right) and hurts on 0x40000 (8u, right face). */
                if (on_screen) sn_entities_add_draw(w, (sn_s16)(ix + 11), (sn_s16)(iy - 15), OBJ_SPR_SPIKES_LEFT, 1u);
                if (!p->ia_override) {
                    sn_u8 sp_res = coll_player_platform(p, ix, iy, -3, -15, 21, 14);
                    if (sp_res & 8u) {
                        sn_entities_hurt_player(w, p, ix);
                    } else if (sp_res & 1u) {
                        stood_on_any = 1u;
                    }
                }
                break;
            }

            case SN_IA_CHECKPOINT: {
                sn_u8 cp_hit = 0u;
                if ((idx >> 3) < SN_BITS_IA_BYTES) {
                    sn_u8 mask = (sn_u8)(1u << (idx & 7u));
                    cp_hit = (sn_u8)((w->checkpoint_hit[idx >> 3] & mask) != 0u);
                    if (act->act_index == SN_ACT_Z6_1) {
                        /* SA1 checkpoint.c:87-123: invisible ERZ launch/stage-separation triggers */
                        sn_s8 d0 = act->ia_d0[idx];
                        sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
                        sn_u8 trig = 0u;
                        if (!cp_hit && (sn_u8)d0 > p->boss_index && !p->ia_override) {
                            if (d0 == 1) {
                                trig = (sn_u8)(px > ix);
                            } else {
                                trig = (sn_u8)((sn_s16)(py + poy) < (sn_s16)(iy + 4));
                            }
                        }
                        if (trig) {
                            w->checkpoint_hit[idx >> 3] |= mask;
                            cp_hit = 1u;
                            p->boss_index = (sn_u8)d0;
                            p->respawn_x = ix;
                            p->respawn_y = (sn_s16)(iy - poy);
                            p->respawn_layer = p->layer;
                            if (d0 == 1) {
                                p->qSpeedAirX = 0;
                                p->qSpeedGround = 0;
                                p->cam.min_x = 0x422;
                                p->cutscene_lock = 1u;
                                sn_player_start_shake(p, 0x800, 8, 16, 10, SN_SHAKE_VERT);
                                w->erz_state = 1u;
                                w->erz_stage = 1u;
                                w->erz_timer = 60u;
                            } else if (d0 == 2 || d0 == 3) {
                                sn_s16 sep_y = (d0 == 2) ? (sn_s16)(58 * 96 - 1) : (sn_s16)(34 * 96 - 1);
                                p->stage_flags |= SN_STG_ACT_START;
                                p->cutscene_lock = 1u;
                                p->qSpeedAirX = 0;
                                p->qSpeedGround = 0;
                                p->cam.max_y = (sn_s16)(sep_y + SN_VIRT_H);
                                w->erz_state = 3u;
                                w->erz_stage = (sn_u8)d0;
                                w->erz_sep_y = sep_y;
                                w->erz_q6 = 0;
                                w->erz_q8 = 0;
                                w->erz_timer = 0u;
                            }
                        }
                    } else if (!cp_hit && !p->ia_override && (sn_u8)act->ia_d0[idx] > p->boss_index &&
                               dx >= -7 && dx <= 8 && dy >= -44 && dy <= 5) {
                        /* SA1 checkpoint.c:77-92 + aid 452 HB (-7,-44,8,5): sets gBossIndex = sData[0] */
                        sn_s16 cp_poy = (sn_s16)(p->off_y ? p->off_y : 14);
                        w->checkpoint_hit[idx >> 3] |= mask;
                        cp_hit = 1u;
                        p->boss_index = (sn_u8)act->ia_d0[idx];
                        p->respawn_x = ix;
                        p->respawn_y = (sn_s16)(iy - cp_poy);
                        p->respawn_layer = p->layer;
                        sn_entities_spawn_particle(w, ix, iy - 28, OBJ_SPR_SHIELD, 16u);
                        sn_sfx_play(SN_SFX_CHECKPOINT);
                    }
                }
                if (on_screen && act->act_index != SN_ACT_Z6_1) {
                    sn_u8 cspr = OBJ_SPR_CHECKPOINT;
                    if (cp_hit) {
                        cspr = (anim_tick & 8u) ? OBJ_SPR_CHECKPOINT_ON1 : OBJ_SPR_CHECKPOINT_ON0;
                    }
                    sn_entities_add_draw(w, ix, (sn_s16)(iy + 4), cspr, 0u);
                }
                break;
            }

            case SN_IA_STAGE_GOAL:
                /* Boss acts clear on boss defeat, not by crossing an end-of-act goal marker */
                if (act->has_boss) {
                    break;
                }
                /* Draw signpost once (strictly the bottom-most goal entity in the sorted column) */
                if (on_screen && (idx + 1u == act->ia_count || act->ia_type[idx + 1u] != SN_IA_STAGE_GOAL)) {
                    sn_u8 gspr = p->act_cleared ? OBJ_SPR_GOAL_SONIC : OBJ_SPR_GOAL;
                    if (w->goal_spin_timer > 0u) {
                        sn_u8 ph = (sn_u8)((w->goal_spin_timer >> 2) & 3u);
                        if (ph == 1u || ph == 3u) gspr = OBJ_SPR_GOAL_SPIN1;
                        else if (ph == 2u) gspr = OBJ_SPR_GOAL_SPIN2;
                    }
                    sn_entities_add_draw(w, ix, (sn_s16)(iy + 2), gspr, 0u);
                }
                if (!p->act_cleared && px >= ix) {
                    p->act_cleared = 1u;
                    p->cutscene_lock = 1u;
                    p->rolling = 0u;
                    p->spindashing = 0u;
                    w->goal_spin_timer = 90u;
                    if (!p->in_air && p->qSpeedGround < 0x0280 && p->qSpeedGround > -0x0280) {
                        p->facing_left = 0u;
                        p->qSpeedGround = 0x0280;
                    }
                    sn_sfx_play(SN_SFX_GOAL_CLEAR);
                }
                break;

            default:
                break;
        }
        if (!ia_cache_hit) {
            idx++;
        }
    }
        if (!ia_cache_hit) {
            if (orig_ride == 0u && w->ride_kind == 0u && win_ovf == 0u &&
                p->cam_x == orig_cx && p->cam_y == orig_cy) {
                sn_s16 cy_lo = orig_cy;
                sn_s16 cy_hi = orig_cy;
                /* Compute exact safe [cy_lo..cy_hi] Y-slack only when cam_x stays locked on a
                 * small-IA zone (Z7 boss arenas) so horizontal pan frames in Z1-Z6 pay 0 cost. */
                if (act->zone_id == SN_ZONE_Z7 && s_ia_win_act == act && s_ia_win_cx == orig_cx) {
                    sn_u16 k = start_idx;
                    sn_u8  scanned = 0u;
                    sn_s16 sl_lo = -32000;
                    sn_s16 sl_hi = 32000;
                    sn_u8  ok = 1u;
                    while (k < ia_count && (sn_s16)ia_x[k] <= max_x_wide) {
                        sn_s16 kx;
                        sn_u8  kt;
                        sn_u8  kf;
                        if (scanned >= 16u) {
                            ok = 0u;
                            break;
                        }
                        scanned++;
                        kt = ia_type[k];
                        if (!(kt == SN_IA_STAGE_GOAL && act->has_boss != 0u)) {
                            kx = (sn_s16)ia_x[k];
                            kf = (kt < 120u) ? k_ia_flags[kt] : 0u;
                            if (!((kx < min_x || kx > max_x) && (kf & IA_F_WX) == 0u)) {
                                sn_s16 ky = (sn_s16)ia_y[k];
                                sn_s16 lo_acc = (kf & IA_F_WY) ? (sn_s16)(ky - 448) : (sn_s16)(ky - 224);
                                sn_s16 hi_acc = (kf & IA_F_WY) ? (sn_s16)(ky + 288) : (sn_s16)(ky + 64);
                                if (orig_cy >= lo_acc && orig_cy <= hi_acc) {
                                    if (lo_acc > sl_lo) sl_lo = lo_acc;
                                    if (hi_acc < sl_hi) sl_hi = hi_acc;
                                } else if (orig_cy < lo_acc) {
                                    if ((sn_s16)(lo_acc - 1) < sl_hi) sl_hi = (sn_s16)(lo_acc - 1);
                                } else {
                                    if ((sn_s16)(hi_acc + 1) > sl_lo) sl_lo = (sn_s16)(hi_acc + 1);
                                }
                            }
                        }
                        k++;
                    }
                    if (ok && sl_lo <= orig_cy && sl_hi >= orig_cy) {
                        cy_lo = sl_lo;
                        cy_hi = sl_hi;
                    }
                }
                s_ia_win_act = act;
                s_ia_win_cx = orig_cx;
                s_ia_win_cy_lo = cy_lo;
                s_ia_win_cy_hi = cy_hi;
                s_ia_win_cnt = win_cnt;
                s_ia_win_z7_thin = 0u;
                if (act->zone_id == SN_ZONE_Z7 && win_cnt > 0u) {
                    sn_u8 zti;
                    sn_u8 all_thin = 1u;
                    for (zti = 0u; zti < win_cnt; ++zti) {
                        if (ia_type[s_ia_win_ids[zti]] != SN_IA_PLATFORM_THIN) {
                            all_thin = 0u;
                            break;
                        }
                    }
                    s_ia_win_z7_thin = all_thin;
                }
                s_ia_win_valid = 1u;
            } else {
                s_ia_win_valid = 0u;
                s_ia_win_z7_thin = 0u;
            }
        } else if (w->ride_kind != 0u) {
            s_ia_win_valid = 0u;
            s_ia_win_z7_thin = 0u;
        }
    }

    /* Release entity floating-platform support once Sonic steps off the edge (2u is owned by boss platforms) */
    if (p->on_platform == 1u && !stood_on_any && !p->ia_override) {
        p->on_platform = 0u;
        p->in_air = 1u;
    }
    w->prev_px_q = p->qWorldX;
    w->prev_py_q = p->qWorldY;
}

static void step_itemboxes(SnEntityWorld *w, SnPlayerState *p, sn_u8 anim_tick) {
    const SnActDesc *act = w->act;
    sn_s16 px;
    sn_s16 py;
    sn_s16 min_x;
    sn_s16 max_x;
    sn_s16 min_y;
    sn_s16 max_y;
    sn_u16 idx;
    sn_u8  any_item = 0u;

    if (act->item_count == 0u) {
        return;
    }
    if (s_item_empty_valid != 0u && s_item_empty_act == act) {
        if (s_item_empty_valid == 2u) {
            if (p->cam_x >= s_item_empty_cx_lo && p->cam_x <= s_item_empty_cx_hi) {
                return;
            }
        } else if (s_item_empty_cx_lo == p->cam_x && s_item_empty_cy == p->cam_y) {
            return;
        }
    }
    min_x = p->cam_x - 24;
    max_x = p->cam_x + SN_VIRT_W + 24;
    if (max_x < (sn_s16)act->item_x[0]) {
        s_item_empty_act = act;
        s_item_empty_cx_lo = -32000;
        s_item_empty_cx_hi = (sn_s16)((sn_s16)act->item_x[0] - SN_VIRT_W - 25);
        s_item_empty_valid = 2u;
        return;
    }
    if (min_x > (sn_s16)act->item_x[act->item_count - 1u]) {
        s_item_empty_act = act;
        s_item_empty_cx_lo = (sn_s16)((sn_s16)act->item_x[act->item_count - 1u] + 25);
        s_item_empty_cx_hi = 32000;
        s_item_empty_valid = 2u;
        return;
    }
    idx = bsearch_x(act->item_x, act->item_count, min_x);
    if (idx >= act->item_count || (sn_s16)act->item_x[idx] > max_x) {
        s_item_empty_act = act;
        s_item_empty_cx_lo = (idx > 0u) ? (sn_s16)((sn_s16)act->item_x[idx - 1u] + 25) : -32000;
        s_item_empty_cx_hi = (idx < act->item_count) ? (sn_s16)((sn_s16)act->item_x[idx] - SN_VIRT_W - 25) : 32000;
        s_item_empty_valid = 2u;
        return;
    }
    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    min_y = p->cam_y - 32;
    max_y = p->cam_y + SN_VIRT_H + 32;

    while (idx < act->item_count) {
        sn_s16 ix = (sn_s16)act->item_x[idx];
        sn_s16 iy;
        sn_u8  mask;
        sn_s16 dx;
        sn_s16 dy;

        if (ix > max_x) {
            break;
        }
        if ((idx >> 3) >= 4u) {
            break;
        }
        mask = (sn_u8)(1u << (idx & 7u));
        if (!(w->item_broken[idx >> 3] & mask)) {
            iy = (sn_s16)act->item_y[idx];
            if (iy < min_y || iy > max_y) {
                idx++;
                continue;
            }
            any_item = 1u;
            {
                sn_u8 kind = act->item_type[idx];
                sn_u16 ispr = OBJ_SPR_ITEMBOX;
                if (kind == SN_ITEM_ONE_UP) ispr = itembox_1up_spr(p->active_char);
                else if (kind == SN_ITEM_SHIELD) ispr = OBJ_SPR_ITEMBOX_SHIELD;
                else if (kind == SN_ITEM_SHIELD_MAGNETIC) ispr = OBJ_SPR_ITEM_MAG_SHIELD;
                else if (kind == SN_ITEM_SPEED_UP) ispr = OBJ_SPR_ITEMBOX_SHOES;
                else if (kind == SN_ITEM_INVINCIBILITY) ispr = OBJ_SPR_ITEM_INVINC;
                else if (kind == SN_ITEM_RINGS_5) ispr = OBJ_SPR_ITEM_RINGS_5;
                else if (kind == SN_ITEM_RINGS_RANDOM) ispr = OBJ_SPR_ITEM_RINGS_RAND;
                sn_entities_add_draw(w, ix, (sn_s16)(iy + 4), ispr, 0u);
            }
            dx = px - ix;
            dy = py - (iy - 14);
            {
                sn_s16 pox = (sn_s16)(p->off_x ? p->off_x : 6);
                sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
                sn_u8  grav_inv = (sn_u8)((p->stage_flags & SN_STG_GRAVITY_INV) ? 1u : 0u);
                sn_s16 mid_y = (sn_s16)(iy - 10);
                sn_u8  hb_hit = (sn_u8)(px + pox >= (sn_s16)(ix - 13) && px - pox <= (sn_s16)(ix + 13) &&
                                        py + poy >= (sn_s16)(iy - 24) && py - poy <= (sn_s16)(iy + 4));
                sn_u8  atk_hit = (sn_u8)(coll_player_hb1_rect(p, ix, iy, -13, -24, 13, 4) ||
                                         (sn_player_is_attacking(p) &&
                                         ((!p->in_air && dx >= -24 && dx <= 24 && dy >= -24 && dy <= 18) ||
                                          (p->in_air && (hb_hit || (dx >= -18 && dx <= 18 && dy >= -22 && dy <= 18))))));
                sn_u8  air_stomp = (sn_u8)(p->in_air && hb_hit && p->qSpeedAirY >= 0 &&
                                           (grav_inv ? (py >= mid_y) : (py <= mid_y)));
                if (!p->hurt_air && p->dead_timer == 0u && (atk_hit || air_stomp)) {
                    sn_u8 kind = act->item_type[idx];
                    w->item_broken[idx >> 3] |= mask;
                    sn_entities_spawn_particle(w, ix, iy - 12, OBJ_SPR_EXPLOSION, 16u);
                    sn_sfx_play(SN_SFX_POP);
                    if (p->in_air && p->qSpeedAirY > 0) {
                        /* SA1 collision_3.c:170/189 Coll_Player_Itembox: negates downward qSpeedAirY */
                        p->qSpeedAirY = (sn_s16)(-p->qSpeedAirY);
                    }
                    switch (kind) {
                        case SN_ITEM_ONE_UP:
                            if (p->lives < 9u) p->lives++;
                            sn_sfx_play(SN_SFX_1UP);
                            break;
                        case SN_ITEM_SHIELD:
                            p->shield = SN_SHIELD_NORMAL;
                            break;
                        case SN_ITEM_SHIELD_MAGNETIC:
                            p->shield = SN_SHIELD_MAGNETIC;
                            break;
                        case SN_ITEM_INVINCIBILITY:
                            p->invinc_timer = 1200u;
                            sn_bgm_play(SN_BGM_INVINC);
                            break;
                        case SN_ITEM_SPEED_UP:
                            p->speed_timer = 1200u;
                            break;
                        case SN_ITEM_RINGS_RANDOM:
                            sn_player_add_rings(p, (sn_u16)(5u + ((anim_tick & 3u) * 5u)));
                            break;
                        case SN_ITEM_RINGS_5:
                            sn_player_add_rings(p, 5u);
                            break;
                        default:
                            sn_player_add_rings(p, 10u);
                            break;
                    }
                } else {
                    /* Solid itembox collision (SA1 EU ROM Task_ItemBox 0x0801E7C9 hb -13,-24,13,4) */
                    coll_player_platform(p, ix, iy, -13, -24, 13, 4);
                }
            }
        }
        idx++;
    }
    if (any_item == 0u) {
        s_item_empty_act = act;
        s_item_empty_cx_lo = p->cam_x;
        s_item_empty_cx_hi = p->cam_x;
        s_item_empty_cy = p->cam_y;
        s_item_empty_valid = 1u;
    } else {
        s_item_empty_valid = 0u;
    }
}

/* Dual-layer enemy floor snap using 3-tile raycast:
 *   - Treats d >= 16 as open air on layer 1 and checks layer 0 (fixes NGHZ Act 2 forest floor).
 *   - On initial spawn, probes down up to 72 px so ground badniks placed above terrain (e.g.
 *     NGHZ1/2 Gamigami) land flush on the ground instead of walking in mid-air.
 *   - During patrol, descends smoothly (+4 px/step) if a badnik walks off a step/ledge. */
static void snap_enemy_to_floor(SnTerrainCtx *tctx, SnActiveEnemy *e, sn_u8 initial_drop) {
    sn_s32 d = sn_coll_raycast_3tile_rot(tctx, e->y, e->x, 1u, 1, (sn_u8 *)0, SN_PROBE_HEIGHT_Y);
    if (d >= 16 || d < -16) {
        sn_s32 d0 = sn_coll_raycast_3tile_rot(tctx, e->y, e->x, 0u, 1, (sn_u8 *)0, SN_PROBE_HEIGHT_Y);
        if (d0 >= -16 && d0 < 16) {
            d = d0;
        }
    }
    if (d >= -16 && d < 16) {
        e->y = (sn_s16)(e->y + d);
        return;
    }
    if (d >= 16) {
        if (initial_drop) {
            sn_s16 probe_y = e->y;
            sn_s16 limit_y = (sn_s16)(e->y + 72);
            while (probe_y < limit_y) {
                sn_s32 fd1;
                sn_s32 fd0;
                probe_y = (sn_s16)(probe_y + 8);
                fd1 = sn_coll_raycast_3tile_rot(tctx, probe_y, e->x, 1u, 1, (sn_u8 *)0, SN_PROBE_HEIGHT_Y);
                if (fd1 >= -16 && fd1 < 16) {
                    e->y = (sn_s16)(probe_y + fd1);
                    e->home_y = e->y;
                    return;
                }
                fd0 = sn_coll_raycast_3tile_rot(tctx, probe_y, e->x, 0u, 1, (sn_u8 *)0, SN_PROBE_HEIGHT_Y);
                if (fd0 >= -16 && fd0 < 16) {
                    e->y = (sn_s16)(probe_y + fd0);
                    e->home_y = e->y;
                    return;
                }
            }
        } else if (e->y < (sn_s16)(e->home_y + 64)) {
            e->y = (sn_s16)(e->y + 4);
        }
    }
}

/* Isolated slot initializer: avoids ngpcraft 0.1.0-alpha XBC/XDE register clobber in spawn_nearby_enemies */
static void init_enemy_slot(SnActiveEnemy *e, SnTerrainCtx *tctx, sn_u8 spawn_idx, sn_u8 etype,
                            sn_s16 ex, sn_s16 ey, sn_s16 d0_px, sn_s16 d1_px,
                            sn_s16 u2_px, sn_s16 u3_px, sn_s16 px) {
    sn_s16 mn = (sn_s16)(ex + d0_px);
    sn_s16 mx = (sn_s16)(mn + u2_px);
    sn_s16 mny = (sn_s16)(ey + d1_px);
    sn_s16 mxy = (sn_s16)(mny + u3_px);
    if (mn >= mx) {
        mn = (sn_s16)(ex - 40);
        mx = (sn_s16)(ex + 40);
    }
    if (mny >= mxy) {
        mny = ey;
        mxy = (sn_s16)(ey + 40);
    }
    e->active = 1u;
    e->spawn_idx = spawn_idx;
    e->type = etype;
    e->facing_left = 1u;
    e->x = ex;
    e->y = ey;
    e->home_x = ex;
    e->home_y = ey;
    e->min_x = mn;
    e->max_x = mx;
    e->min_y = mny;
    e->max_y = mxy;
    e->vx = -1;
    e->vy = 0;
    e->timer = 0u;
    e->state = 0u;
    e->sub = 0u;

    if (etype == SN_ENEMY_BUZZER) {
        /* Retail buzzer.c: face player on spawn */
        if (px >= ex) {
            e->facing_left = 0u;
            e->vx = 1;
        }
    } else if (etype == SN_ENEMY_KIKI) {
        /* Retail kiki.c: starts climbing down from top of trunk */
        e->vy = 1;
        e->sub = 0u;
    } else if (etype == SN_ENEMY_TENTOU) {
        /* Retail tentou.c: store horizontal/vertical flight radii in min_x/min_y */
        e->min_x = (u2_px >= 8) ? u2_px : 32;
        e->min_y = (u3_px >= 8) ? u3_px : 16;
        e->sub = 0u;
    } else if (etype == SN_ENEMY_FIREBALL) {
        /* Retail fireball.c: 240-frame (4s) spawn period, stagger initial launch slightly */
        e->timer = 30u;
    } else if (etype == SN_ENEMY_MOLE) {
        /* SA1 mole.c: starts underground with frames=0 (pops up on frame 59) */
        e->timer = 0u;
    } else if (etype == SN_ENEMY_MIRROR) {
        /* SA1 mirror.c (EN 12): qUnk40 = -Q(0.625) = -160, qUnk3C = 0 (stored in min_y as Q8.8 offset from home_x) */
        e->min_x = (sn_s16)(ex + d0_px);
        e->max_x = (sn_s16)(ex + d0_px + u2_px);
        e->min_y = 0;      /* qUnk3C (Q8.8 relative to home_x) */
        e->max_y = 0;      /* unk46 cooldown */
        e->vx = -160;      /* -Q(0.625) */
        e->timer = 0u;     /* frames */
        e->state = 0u;     /* 0=patrol (invuln), 1=shoot (vuln) */
    } else if (etype == SN_ENEMY_OCT) {
        /* SA1 oct.c (EN 14): qUnk40 = -Q(0.75) = -192, qUnk3C = 0 */
        e->min_x = (sn_s16)(ex + d0_px);
        e->max_x = (sn_s16)(ex + d0_px + u2_px);
        e->min_y = 0;      /* qUnk3C (Q8.8 relative to home_x) */
        e->max_y = 0;      /* unk44 cooldown */
        e->vx = -192;      /* -Q(0.75) */
        e->timer = 0u;     /* unk42 frames */
        e->state = 0u;     /* 0=idle wait +/-120px, 1=patrol, 2=turn, 3=shoot */
        e->sub = 0u;       /* unk46 turned flag */
    } else if (etype == SN_ENEMY_YUKIMARU) {
        /* SA1 yukimaru.c:60-64, 134-165: Q8.8 patrol offset qUnk7A (min_y) at -Q(0.625) = -160;
         * starts at worldY - 6 and settles onto floor via post-collision sub_801F07C (+8). */
        e->min_x = d0_px;
        e->max_x = (sn_s16)(d0_px + u2_px);
        e->min_y = 0;
        e->max_y = 0;
        e->vx = -160;
        e->y = (sn_s16)(ey - 6);
    } else if (etype == SN_ENEMY_GAMIGAMI) {
        /* SA1 gamigami.c:46-104: Q8.8 patrol offset unk40 (min_y) truncated toward zero (/ 256);
         * starts at worldY - 6 and settles onto layer (meData3 != 0 ? 1 : 0) via sub_801F07C (+8). */
        e->min_x = d0_px;
        e->max_x = (sn_s16)(d0_px + u2_px);
        e->min_y = 0;
        e->y = (sn_s16)(ey - 6);
        e->sub = (u3_px != 0) ? 1u : 0u;
        if (px >= ex) {
            e->vx = 160;
            e->facing_left = 0u;
        } else {
            e->vx = -160;
            e->facing_left = 1u;
        }
    } else if (etype == SN_ENEMY_YUKIMARU_SIDEWAYS) {
        /* SA1 yukimaru.c wall variant: patrols vertically [min_y..max_y], d0!=0 faces left */
        e->vy = -1;
        e->facing_left = (d0_px != 0) ? 1u : 0u;
    } else if (etype == SN_ENEMY_DRISAME) {
        /* SA1 drisame.c: starts frozen inside ice block until Sonic enters 80 px horizontal cone */
        e->vx = 0;
        e->vy = 0;
        e->state = 0u;
    } else if (etype == SN_ENEMY_KURAA) {
        /* SA1 kuraa.c:40: patrols horizontally at Q(0.25), starts with unk46=0 */
        e->vx = -1;
        e->timer = 0u;
    } else if (etype == SN_ENEMY_PEN) {
        /* SA1 pen_mk1.c: patrols ground [min_x+8..max_x] at Q(0.625) */
        snap_enemy_to_floor(tctx, e, 1u);
    } else if (etype == SN_ENEMY_LEON) {
        /* SA1 leon.c (EN 11): min_y=qUnk44 (Q8.8 offset), max_y=unk4E (cooldown), vx=qUnk48 (-160) */
        e->min_y = 0;
        e->max_y = 0;
        e->vx = -160;
        snap_enemy_to_floor(tctx, e, 1u);
    } else if (etype == SN_ENEMY_RHINOTANK) {
        /* SA1 rhinotank.c (EN 3): min_y=qUnk40 (Q8.8 offset), max_y=doTackle, vx=qSpeedX (-160) */
        e->min_x = (sn_s16)(ex + d0_px + 8);
        e->max_x = (sn_s16)(ex + d0_px + u2_px - 8);
        e->min_y = 0;
        e->max_y = 0;
        e->vx = -160;
        snap_enemy_to_floor(tctx, e, 1u);
    } else if (etype == SN_ENEMY_WAMU) {
        /* SA1 wamu.c (EN 13): flying caterpillar with 5 segments, initial angle unkBC=100 */
        e->vy = 100;
        e->state = 1u;
        e->sub = 0u;
    } else if (etype == SN_ENEMY_KEROKERO || etype == SN_ENEMY_SENBON ||
               etype == SN_ENEMY_HANABII || etype == SN_ENEMY_PIERROT) {
        snap_enemy_to_floor(tctx, e, 1u);
    }
}

static void spawn_nearby_enemies(SnEntityWorld *w, SnTerrainCtx *tctx, sn_s16 cam_x, sn_s16 cam_y, sn_s16 px) {
    const SnActDesc *act = w->act;
    /* SA1 EntitiesManager Task_8008DCC spawn window: cam_x - 128 .. cam_x + DISPLAY_WIDTH + 128 */
    sn_s16 min_x = (sn_s16)(cam_x - 128);
    sn_s16 max_x = (sn_s16)(cam_x + SN_VIRT_W + 128);
    sn_s16 min_y = (sn_s16)(cam_y - 128);
    sn_s16 max_y = (sn_s16)(cam_y + SN_VIRT_H + 128);
    sn_u16 idx;
    sn_u8  any_en = 0u;
    if (w->enemy_active == 0u && s_en_empty_valid != 0u && s_en_empty_act == act) {
        if (s_en_empty_valid == 2u) {
            if (cam_x >= s_en_empty_cx_lo && cam_x <= s_en_empty_cx_hi) {
                return;
            }
        } else if (s_en_empty_cx_lo == cam_x && s_en_empty_cy == cam_y) {
            return;
        }
    }
    if (max_x < (sn_s16)act->enemy_x[0]) {
        if (w->enemy_active == 0u) {
            s_en_empty_act = act;
            s_en_empty_cx_lo = -32000;
            s_en_empty_cx_hi = (sn_s16)((sn_s16)act->enemy_x[0] - SN_VIRT_W - 129);
            s_en_empty_valid = 2u;
        }
        return;
    }
    if (min_x > (sn_s16)act->enemy_x[act->enemy_count - 1u]) {
        if (w->enemy_active == 0u) {
            s_en_empty_act = act;
            s_en_empty_cx_lo = (sn_s16)((sn_s16)act->enemy_x[act->enemy_count - 1u] + 129);
            s_en_empty_cx_hi = 32000;
            s_en_empty_valid = 2u;
        }
        return;
    }
    idx = bsearch_x(act->enemy_x, act->enemy_count, min_x);
    if (idx >= act->enemy_count || (sn_s16)act->enemy_x[idx] > max_x) {
        if (w->enemy_active == 0u) {
            s_en_empty_act = act;
            s_en_empty_cx_lo = (idx > 0u) ? (sn_s16)((sn_s16)act->enemy_x[idx - 1u] + 129) : -32000;
            s_en_empty_cx_hi = (idx < act->enemy_count) ? (sn_s16)((sn_s16)act->enemy_x[idx] - SN_VIRT_W - 129) : 32000;
            s_en_empty_valid = 2u;
        }
        return;
    }

    while (idx < act->enemy_count) {
        sn_s16 ex = (sn_s16)act->enemy_x[idx];
        sn_s16 ey;
        sn_u8  etype;
        sn_u8  mask;
        sn_u8  already = 0u;
        sn_u8  slot = SN_MAX_ACTIVE_ENEMIES;
        sn_u8  i;

        if (ex > max_x) {
            break;
        }
        if ((idx >> 3) >= SN_ENEMY_BITS_BYTES) {
            break;
        }
        ey = (sn_s16)act->enemy_y[idx];
        if (ey < min_y || ey > max_y) {
            idx++;
            continue;
        }
        etype = act->enemy_type[idx];
        if (etype >= SN_ENEMY_BOSS_1_INTRO && etype <= SN_ENEMY_SUPER_EGG_ROBOT) {
            idx++;
            continue;
        }
        mask = (sn_u8)(1u << (idx & 7u));
        if (!(w->enemy_dead[idx >> 3] & mask)) {
            any_en = 1u;
            for (i = 0u; i < SN_MAX_ACTIVE_ENEMIES; ++i) {
                if (w->enemies[i].active) {
                    if (w->enemies[i].spawn_idx == (sn_u8)idx) {
                        already = 1u;
                        break;
                    }
                } else if (slot == SN_MAX_ACTIVE_ENEMIES) {
                    slot = i;
                }
            }
            if (!already && slot < SN_MAX_ACTIVE_ENEMIES) {
                sn_s16 d0_px = (sn_s16)act->enemy_d0[idx] * 8;
                sn_s16 d1_px = (sn_s16)act->enemy_d1[idx] * 8;
                sn_s16 u2_px = (sn_s16)act->enemy_d2[idx] * 8;
                sn_s16 u3_px = (sn_s16)act->enemy_d3[idx] * 8;
                init_enemy_slot(&w->enemies[slot], tctx, (sn_u8)idx, etype, ex, ey, d0_px, d1_px, u2_px, u3_px, px);
                w->enemy_active = (sn_u8)(w->enemy_active + 1u);
            }
        }
        idx++;
    }
    if (any_en == 0u && w->enemy_active == 0u) {
        s_en_empty_act = act;
        s_en_empty_cx_lo = cam_x;
        s_en_empty_cx_hi = cam_x;
        s_en_empty_cy = cam_y;
        s_en_empty_valid = 1u;
    } else {
        s_en_empty_valid = 0u;
    }
}

/* ref: sa2-main (unverified) 0.625 px/f (5/8) subpixel horizontal step */
static sn_u8 enemy_step_0625(SnActiveEnemy *e) {
    e->sub = (sn_u8)(e->sub + 5u);
    if (e->sub >= 8u) {
        e->sub = (sn_u8)(e->sub - 8u);
        return 1u;
    }
    return 0u;
}

/* SA1 enemies/kiki.c:115-245 (EN 0): climbs palm tree [min_y..max_y] at +/-1 px/f, pauses 15f at top every 2nd climb & tosses bomb */
static sn_u8 step_enemy_kiki(SnEntityWorld *w, SnActiveEnemy *e, sn_s16 px) {
    e->facing_left = (px < e->x) ? 1u : 0u;
    if (e->state == 1u) {
        sn_u8 fr = (sn_u8)(e->timer + 1u);
        e->timer = fr;
        if (fr > 14u) {
            sn_s16 bx = e->facing_left ? (sn_s16)(e->x + 8) : (sn_s16)(e->x - 18);
            sn_s16 bvx = e->facing_left ? -2 : 2;
            e->state = 0u;
            e->timer = 0u;
            e->vy = 1;
            spawn_proj(w, bx, (sn_s16)(e->y - 8), bvx, -4, OBJ_SPR_PROJ_BOMB, 1u);
        }
        return OBJ_SPR_KIKI_1;
    }
    e->y = (sn_s16)(e->y + e->vy);
    if (e->y <= e->min_y) {
        e->y = e->min_y;
        e->vy = 1;
        e->sub ^= 1u;
        if (e->sub == 0u) {
            e->state = 1u;
            e->timer = 0u;
        }
    } else if (e->y >= e->max_y) {
        e->y = e->max_y;
        e->vy = -1;
    }
    return ((e->y & 4) != 0) ? OBJ_SPR_KIKI_1 : OBJ_SPR_KIKI;
}

/* Retail enemies/buzzer.c: patrols +/-1 px/f, pauses 10f & fires stinger when Sonic enters diagonal cone below */
static sn_u8 step_enemy_buzzer(SnEntityWorld *w, SnActiveEnemy *e, sn_s16 px, sn_s16 py, sn_u8 anim_tick) {
    if (e->state == 1u) {
        if (e->timer == 10u) {
            spawn_proj(w, e->x, (sn_s16)(e->y + 6), e->facing_left ? -2 : 2, 2, OBJ_SPR_PROJ_STING, 0u);
        }
        if (e->timer > 0u) {
            e->timer--;
        } else {
            e->state = 0u;
            e->timer = 64u;
        }
        return (anim_tick & 4u) ? OBJ_SPR_BUZZER_1 : OBJ_SPR_BUZZER;
    }
    e->x = (sn_s16)(e->x + e->vx);
    if (e->x <= e->min_x) { e->x = e->min_x; e->vx = 1; e->facing_left = 0u; }
    if (e->x >= e->max_x) { e->x = e->max_x; e->vx = -1; e->facing_left = 1u; }
    if (e->timer > 0u) {
        e->timer--;
    } else {
        sn_s16 dx = (sn_s16)(px - e->x);
        sn_s16 dy = (sn_s16)(py - e->y);
        sn_s16 adx = (dx < 0) ? (sn_s16)(-dx) : dx;
        if (dy > 0 && dy <= 96 && adx * 10 >= dy * 6 && adx * 10 <= dy * 17) {
            if ((e->facing_left && dx < 0) || (!e->facing_left && dx > 0)) {
                e->state = 1u;
                e->timer = 20u;
            }
        }
    }
    return (anim_tick & 4u) ? OBJ_SPR_BUZZER_1 : OBJ_SPR_BUZZER;
}

/* SA1 enemies/gamigami.c (EN 2): Q(0.625) patrol with truncation-toward-zero / 256, 19f endpoint pause & 2 shots on f=15 */
static sn_u8 step_enemy_gamigami(SnEntityWorld *w, SnActiveEnemy *e, sn_u8 anim_alt) {
    sn_s16 q = e->min_y;
    sn_s16 dx_off;
    if (e->state == 1u) {
        sn_u8 fr = (sn_u8)(e->timer + 1u);
        dx_off = (q < 0) ? (sn_s16)(-((-q) >> 8)) : (sn_s16)(q >> 8);
        e->x = (sn_s16)(e->home_x + dx_off);
        e->timer = fr;
        if (fr == 15u) {
            spawn_proj(w, (sn_s16)(e->x + 8), (sn_s16)(e->y - 20),  1, -2, OBJ_SPR_PROJ_CLAW, 1u);
            spawn_proj(w, (sn_s16)(e->x - 8), (sn_s16)(e->y - 20), -1, -2, OBJ_SPR_PROJ_CLAW, 1u);
        }
        if (fr > 18u) {
            e->state = 0u;
            e->timer = 0u;
        }
        return OBJ_SPR_GAMIGAMI_1;
    }
    q = (sn_s16)(q + e->vx);
    e->min_y = q;
    dx_off = (q < 0) ? (sn_s16)(-((-q) >> 8)) : (sn_s16)(q >> 8);
    e->x = (sn_s16)(e->home_x + dx_off);
    if (dx_off <= e->min_x) {
        if (e->facing_left) {
            e->vx = 160;
            e->facing_left = 0u;
            e->timer = 0u;
            e->state = 1u;
        }
    } else if (dx_off >= e->max_x) {
        if (!e->facing_left) {
            e->vx = -160;
            e->facing_left = 1u;
            e->timer = 0u;
            e->state = 1u;
        }
    }
    return anim_alt ? OBJ_SPR_GAMIGAMI_1 : OBJ_SPR_GAMIGAMI;
}

/* SA1 enemies/rhinotank.c (EN 3): Q(0.625) patrol, 24f turnaround (Task_806C9A0), 25f rev-up (Task_806CBD0), Q(3) tackle */
static sn_u8 step_enemy_rhinotank(SnActiveEnemy *e, SnTerrainCtx *tctx, sn_s16 px, sn_s16 py, sn_u8 anim_alt) {
    if (e->state == 3u) {
        /* Task_806C9A0: 24-frame turnaround deceleration + flip */
        sn_u16 ang = (sn_u16)(((sn_u16)e->timer * 21u) & 0x3FFu);
        sn_s16 delta = (sn_s16)(SN_COS(ang) >> (e->max_y ? 5 : 6));
        sn_u8 nt;
        if (!e->facing_left) {
            e->min_y = (sn_s16)(e->min_y + delta);
        } else {
            e->min_y = (sn_s16)(e->min_y - delta);
        }
        e->x = (sn_s16)(e->home_x + (e->min_y >> 8));
        snap_enemy_to_floor(tctx, e, 0u);
        nt = (sn_u8)(e->timer + 1u);
        if (nt >= 24u) {
            e->timer = 0u;
            e->min_y = (sn_s16)(e->min_y + e->vx);
            if (!e->facing_left) {
                e->vx = -160;
                e->facing_left = 1u;
            } else {
                e->vx = 160;
                e->facing_left = 0u;
            }
            e->max_y = 0;
            e->state = 0u;
        } else {
            e->timer = nt;
        }
        return OBJ_SPR_RHINOTANK_1;
    } else if (e->state == 1u) {
        /* Task_806CBD0: 25-frame rev-up telegraph before Q(3) tackle */
        sn_u8 nt = (sn_u8)(e->timer + 1u);
        snap_enemy_to_floor(tctx, e, 0u);
        if (nt >= 25u) {
            e->timer = 0u;
            e->state = 0u;
        } else {
            e->timer = nt;
        }
        return OBJ_SPR_RHINOTANK_1;
    }

    e->min_y = (sn_s16)(e->min_y + e->vx);
    e->x = (sn_s16)(e->home_x + (e->min_y >> 8));
    snap_enemy_to_floor(tctx, e, 0u);

    if (e->x <= e->min_x && e->facing_left) {
        if (e->max_y) {
            e->min_y = (sn_s16)(e->min_y + 0x0300);
        }
        e->vx = 160;
        e->timer = 0u;
        e->state = 3u;
    } else if (e->x >= e->max_x && !e->facing_left) {
        if (e->max_y) {
            e->min_y = (sn_s16)(e->min_y - 0x0300);
        }
        e->vx = -160;
        e->timer = 0u;
        e->state = 3u;
    } else if (!e->max_y && py <= (sn_s16)(e->y + 8) && py >= (sn_s16)(e->y - 32)) {
        if ((e->facing_left && px <= e->x && px >= (sn_s16)(e->x - 80)) ||
            (!e->facing_left && px >= e->x && px <= (sn_s16)(e->x + 80))) {
            e->max_y = 1;
            e->vx = e->facing_left ? -0x0300 : 0x0300;
            e->timer = 0u;
            e->state = 1u;
            return OBJ_SPR_RHINOTANK_1;
        }
    }
    return anim_alt ? OBJ_SPR_RHINOTANK_1 : OBJ_SPR_RHINOTANK;
}

/* Retail enemies/kerokero.c: sits facing Sonic; only leaps (-5 Y) when Sonic is within 80 px & inside bounds */
static sn_u8 step_enemy_kerokero(SnActiveEnemy *e, SnTerrainCtx *tctx, sn_s16 px) {
    if (e->state == 0u) {
        sn_s16 dx = (sn_s16)(px - e->x);
        e->facing_left = (dx < 0) ? 1u : 0u;
        if (e->timer > 0u) {
            e->timer--;
        } else if (dx >= -80 && dx <= 80) {
            sn_u8 can_leap = (sn_u8)(
                (e->facing_left && e->x > (sn_s16)(e->min_x + 8)) ||
                (!e->facing_left && e->x < (sn_s16)(e->max_x - 8))
            );
            if (can_leap) {
                e->state = 1u;
                e->vx = e->facing_left ? -1 : 1;
                e->vy = -5;
            }
        }
        return OBJ_SPR_KEROKERO;
    }
    e->x = (sn_s16)(e->x + e->vx);
    e->y = (sn_s16)(e->y + e->vy);
    if (e->x < e->min_x) e->x = e->min_x;
    if (e->x > e->max_x) e->x = e->max_x;
    e->vy++;
    if (e->vy > 0) {
        sn_s32 fd = sn_coll_raycast_3tile_rot(tctx, e->y, e->x, 1u, 1, (sn_u8 *)0, SN_PROBE_HEIGHT_Y);
        if (fd >= 24 || fd < -16) {
            fd = sn_coll_raycast_3tile_rot(tctx, e->y, e->x, 0u, 1, (sn_u8 *)0, SN_PROBE_HEIGHT_Y);
        }
        if ((fd >= -12 && fd <= 6) || e->y >= (sn_s16)(e->home_y + 24)) {
            if (fd >= -12 && fd <= 6) e->y = (sn_s16)(e->y + fd);
            else e->y = e->home_y;
            e->vy = 0;
            e->state = 0u;
            e->timer = 40u;
        }
    }
    return OBJ_SPR_KEROKERO_1;
}

/* Retail enemies/senbon.c: patrols 0.625 px/f inside [min_x+8..max_x-8], curls spiked 60f when Sonic <= 80px ahead */
static sn_u8 step_enemy_senbon(SnActiveEnemy *e, SnTerrainCtx *tctx, sn_s16 px, sn_u8 anim_alt) {
    if (e->state == 0u) {
        sn_s16 lo = (sn_s16)(e->min_x + 8);
        sn_s16 hi = (sn_s16)(e->max_x - 8);
        if (lo >= hi) { lo = e->min_x; hi = e->max_x; }
        if (enemy_step_0625(e)) {
            e->x = (sn_s16)(e->x + e->vx);
            if (e->x <= lo) { e->x = lo; e->vx = 1; e->facing_left = 0u; }
            if (e->x >= hi) { e->x = hi; e->vx = -1; e->facing_left = 1u; }
            snap_enemy_to_floor(tctx, e, 0u);
        }
        if (e->timer > 0u) {
            e->timer--;
        } else {
            sn_s16 dx = (sn_s16)(px - e->x);
            if ((e->facing_left && dx <= 0 && dx >= -80) ||
                (!e->facing_left && dx >= 0 && dx <= 80)) {
                e->state = 1u;
                e->timer = 60u;
            }
        }
        return anim_alt ? OBJ_SPR_SBZ_SENBON_1 : OBJ_SPR_SBZ_SENBON_0;
    }
    if (e->timer > 0u) {
        e->timer--;
    } else {
        e->state = 0u;
        e->timer = 120u;
    }
    return OBJ_SPR_SBZ_SENBON_SPK;
}

/* Retail enemies/tentou.c: figure-8 using exact u2*8 and u3*8 radii; pauses at endpoints & fires 2 arcing shots */
static sn_u8 step_enemy_tentou(SnEntityWorld *w, SnActiveEnemy *e, sn_s16 px, sn_s16 py, sn_u8 anim_tick) {
    if (e->state == 1u) {
        /* Waiting at endpoint: attack if Sonic is within 80 px, else resume after 60f */
        sn_s16 dx = (sn_s16)(px - e->x);
        sn_s16 dy = (sn_s16)(py - e->y);
        if ((sn_s32)dx * dx + (sn_s32)dy * dy < 6400) {
            e->state = 2u;
            e->timer = 32u;
        } else if (e->timer > 0u) {
            e->timer--;
        } else {
            e->state = 0u;
        }
        return OBJ_SPR_SBZ_TENTOU_0;
    } else if (e->state == 2u) {
        if (e->timer == 17u) {
            spawn_proj(w, (sn_s16)(e->x - 6), (sn_s16)(e->y - 5), -2, 0, OBJ_SPR_PROJ_CLAW, 1u);
            spawn_proj(w, (sn_s16)(e->x + 6), (sn_s16)(e->y - 5),  2, 0, OBJ_SPR_PROJ_CLAW, 1u);
        }
        if (e->timer > 0u) {
            e->timer--;
        } else {
            e->state = 0u;
        }
        return OBJ_SPR_SBZ_TENTOU_1;
    }
    e->sub = (sn_u8)((e->sub + 2u) & 0xFFu);
    e->x = (sn_s16)(e->home_x + SN_MUL_S16_SHR8(e->min_x, SN_SIN_24_8(e->sub)));
    e->y = (sn_s16)(e->home_y + SN_MUL_S16_SHR8(e->min_y, SN_COS_24_8((sn_u8)(e->sub << 1))));
    if (e->sub == 0x80u || e->sub == 0x00u) {
        e->state = 1u;
        e->timer = 60u;
    }
    return (anim_tick & 8u) ? OBJ_SPR_SBZ_TENTOU_1 : OBJ_SPR_SBZ_TENTOU_0;
}

/* SA1 enemies/hanabii.c:120-139 (EN 8): circular dx^2+dy^2 < 10000 trigger & min_x+8 clamp */
static sn_u8 step_enemy_hanabii(SnEntityWorld *w, SnActiveEnemy *e, SnTerrainCtx *tctx, sn_s16 px, sn_s16 py) {
    sn_s16 dx = (sn_s16)(px - e->x);
    sn_s16 dy = (sn_s16)(py - e->y);
    if (e->state == 1u) {
        if (e->timer > 0u) {
            e->timer--;
            if (e->timer == 14u) {
                spawn_proj(w, e->x, (sn_s16)(e->y - 22), 0, -4, OBJ_SPR_CPZ_HANABII_PRJ, 1u);
                sn_sfx_play(SN_SFX_POP);
            }
        } else {
            e->state = 0u;
            e->timer = 100u;
        }
        return OBJ_SPR_CPZ_HANABII_1;
    }
    if (e->timer > 0u) {
        e->timer--;
    } else if (dx > -100 && dx < 100 && dy > -100 && dy < 100 &&
               ((sn_u16)(dx * dx) + (sn_u16)(dy * dy)) < 10000u) {
        e->state = 1u;
        e->timer = 32u;
        return OBJ_SPR_CPZ_HANABII_1;
    }
    if (enemy_step_0625(e)) {
        sn_s16 lo = (sn_s16)(e->min_x + 8);
        if (lo >= e->max_x) lo = e->min_x;
        e->x = (sn_s16)(e->x + e->vx);
        if (e->x <= lo) { e->x = lo; e->vx = 1; e->facing_left = 0u; }
        else if (e->x >= e->max_x) { e->x = e->max_x; e->vx = -1; e->facing_left = 1u; }
        snap_enemy_to_floor(tctx, e, 0u);
    }
    return OBJ_SPR_CPZ_HANABII_0;
}

/* ref: sa2-main (unverified) enemies/slot.c (EN 9): flying casino bat hovers at 0.625 px/f with sine bob,
 * pauses 20f when Sonic passes within +/-16 px underneath and drops a casino bomb straight down! */
static sn_u8 step_enemy_slot(SnEntityWorld *w, SnActiveEnemy *e, sn_s16 px, sn_u8 anim_tick) {
    sn_s16 dx = (sn_s16)(px - e->x);
    if (e->state == 1u) {
        if (e->timer > 0u) {
            e->timer--;
        } else {
            e->state = 0u;
            e->timer = 100u;
        }
        return OBJ_SPR_CPZ_SLOT_1;
    }
    e->y = (sn_s16)(e->home_y - SN_MUL_S16_SHR8(5, SN_SIN_24_8((sn_u8)(anim_tick << 3))));
    if (enemy_step_0625(e)) {
        e->x = (sn_s16)(e->x + e->vx);
        if (e->x <= e->min_x) { e->x = e->min_x; e->vx = 1; e->facing_left = 0u; }
        else if (e->x >= e->max_x) { e->x = e->max_x; e->vx = -1; e->facing_left = 1u; }
    }
    if (e->timer > 0u) {
        e->timer--;
    } else if (dx >= -16 && dx <= 16) {
        e->state = 1u;
        e->timer = 20u;
        spawn_proj(w, e->x, (sn_s16)(e->y - 6), 0, 1, OBJ_SPR_CPZ_SLOT_PRJ, 1u);
        return OBJ_SPR_CPZ_SLOT_1;
    }
    return OBJ_SPR_CPZ_SLOT_0;
}

/* ref: sa2-main (unverified) enemies/pierrot.c (EN 10): rolling clown patrolling on ball at 0.625 px/f */
static sn_u8 step_enemy_pierrot(SnActiveEnemy *e, SnTerrainCtx *tctx, sn_u8 anim_alt) {
    if (enemy_step_0625(e)) {
        e->x = (sn_s16)(e->x + e->vx);
        if (e->x <= e->min_x) { e->x = e->min_x; e->vx = 1; e->facing_left = 0u; }
        else if (e->x >= e->max_x) { e->x = e->max_x; e->vx = -1; e->facing_left = 1u; }
        snap_enemy_to_floor(tctx, e, 0u);
    }
    return anim_alt ? OBJ_SPR_CPZ_PIERROT_1 : OBJ_SPR_CPZ_PIERROT_0;
}

/* SA1 enemies/yukimaru.c (EN 16): patrols ground at 0.625 px/f, fires upward snowball when Sonic passes above */
static sn_u8 step_enemy_yukimaru(SnEntityWorld *w, SnActiveEnemy *e, sn_s16 px, sn_s16 py) {
    if (e->state == 1u) {
        sn_u8 fr = (sn_u8)(e->timer + 1u);
        e->timer = fr;
        if (fr == 4u) {
            spawn_proj(w, e->x, (sn_s16)(e->y - 18), 0, -5, OBJ_SPR_IMZ_SNOWBALL, 1u);
        }
        if (fr >= 13u) {
            e->state = 0u;
            e->timer = 60u;
        }
        return OBJ_SPR_IMZ_YUKIMARU_1;
    }
    {
        sn_s16 dx_off;
        e->min_y = (sn_s16)(e->min_y + e->vx);
        dx_off = (sn_s16)(e->min_y >> 8);
        e->x = (sn_s16)(e->home_x + dx_off);
        if (dx_off <= e->min_x) {
            e->vx = 160;
            e->facing_left = 0u;
        } else if (dx_off >= e->max_x) {
            e->vx = -160;
            e->facing_left = 1u;
        } else if (e->timer > 0u) {
            e->timer--;
        } else if (py <= e->y && px >= (sn_s16)(e->x - 8) && px <= (sn_s16)(e->x + 8)) {
            e->state = 1u;
            e->timer = 0u;
            return OBJ_SPR_IMZ_YUKIMARU_1;
        }
    }
    return OBJ_SPR_IMZ_YUKIMARU_0;
}

/* SA1 enemies/yukimaru.c wall variant (EN 17): patrols vertically at 0.625 px/f, fires horizontal snowball */
static sn_u8 step_enemy_yukimaru_wall(SnEntityWorld *w, SnActiveEnemy *e, sn_s16 px, sn_s16 py) {
    if (e->state == 1u) {
        e->timer++;
        if (e->timer == 4u) {
            sn_s16 sx = e->facing_left ? (sn_s16)(e->x - 10) : (sn_s16)(e->x + 10);
            sn_s16 svx = e->facing_left ? -3 : 3;
            spawn_proj(w, sx, e->y, svx, 0, OBJ_SPR_IMZ_SNOWBALL, 1u);
        }
        if (e->timer >= 18u) {
            e->state = 0u;
            e->timer = 60u;
        }
        return OBJ_SPR_IMZ_YUKIMARU_W;
    }
    if (enemy_step_0625(e)) {
        e->y = (sn_s16)(e->y + e->vy);
        if (e->y <= e->min_y) { e->y = e->min_y; e->vy = 1; }
        else if (e->y >= e->max_y) { e->y = e->max_y; e->vy = -1; }
    }
    if (e->timer > 0u) {
        e->timer--;
    } else if (py >= (sn_s16)(e->y - 8) && py <= (sn_s16)(e->y + 8)) {
        if ((e->facing_left && px <= e->x) || (!e->facing_left && px >= e->x)) {
            e->state = 1u;
            e->timer = 0u;
        }
    }
    return OBJ_SPR_IMZ_YUKIMARU_W;
}

/* SA1 enemies/drisame.c (EN 18): frozen inside ice block until Sonic enters 80 px horizontal cone, then lunges */
static sn_u8 step_enemy_drisame(SnEntityWorld *w, SnActiveEnemy *e, sn_s16 px, sn_s16 py, sn_u8 anim_alt) {
    if (e->state == 0u) {
        sn_s16 dx = (sn_s16)(px - e->x);
        sn_s16 dy = (sn_s16)(py - e->y);
        sn_s16 adx = (dx < 0) ? (sn_s16)(-dx) : dx;
        sn_s16 ady = (dy < 0) ? (sn_s16)(-dy) : dy;
        sn_entities_add_draw(w, e->x, e->y, OBJ_SPR_IMZ_DRISAME_ICE, 0u);
        if (ady <= adx && ((sn_s32)dx * dx + (sn_s32)dy * dy) < 6400) {
            e->state = 1u;
            e->facing_left = (dx < 0) ? 1u : 0u;
            e->vx = (dx < 0) ? -2 : 2;
            e->vy = (dy > 16) ? 1 : ((dy < -16) ? -1 : 0);
            sn_entities_spawn_particle(w, e->x, e->y, OBJ_SPR_EXPLOSION, 10u);
        }
        return OBJ_SPR_IMZ_DRISAME_0;
    }
    e->x = (sn_s16)(e->x + e->vx);
    e->y = (sn_s16)(e->y + e->vy);
    return anim_alt ? OBJ_SPR_IMZ_DRISAME_1 : OBJ_SPR_IMZ_DRISAME_0;
}

/* SA1 enemies/kuraa.c (EN 19): 0.25 px/f patrol, 2x prescaler for exact 500-frame zap cadence */
static sn_u8 step_enemy_kuraa(SnActiveEnemy *e, sn_u8 anim_alt) {
    if (e->state == 1u) {
        e->timer++;
        if (e->timer >= 120u) {
            e->state = 0u;
            e->timer = 250u;
        }
        return OBJ_SPR_IMZ_KURAA_ZAP;
    }
    {
        /* Split byte RMW to avoid NgpCraft 0.1.0-alpha _assign_byte_rmw_chains crash */
        sn_u8 next_sub = (sn_u8)(e->sub + 1u);
        if (next_sub >= 4u) {
            next_sub = 0u;
        }
        e->sub = next_sub;
    }
    if (e->sub == 0u) {
        e->x = (sn_s16)(e->x + e->vx);
        if (e->x <= e->min_x) { e->x = e->min_x; e->vx = 1; }
        else if (e->x >= e->max_x) { e->x = e->max_x; e->vx = -1; }
    }
    if ((e->sub & 1u) == 0u) {
        if (e->timer > 0u) {
            e->timer--;
        } else {
            e->state = 1u;
            e->timer = 0u;
            return OBJ_SPR_IMZ_KURAA_ZAP;
        }
    }
    return anim_alt ? OBJ_SPR_IMZ_KURAA_1 : OBJ_SPR_IMZ_KURAA_0;
}

/* SA1 enemies/pen_mk1.c (EN 20): patrols ground at 0.625 px/f, stops within 80 px to launch rolling snowball */
static sn_u8 step_enemy_pen(SnEntityWorld *w, SnActiveEnemy *e, SnTerrainCtx *tctx, sn_s16 px, sn_s16 py) {
    if (e->state == 1u) {
        e->timer++;
        if (e->timer == 13u) {
            sn_s16 sx = e->facing_left ? (sn_s16)(e->x - 6) : (sn_s16)(e->x + 4);
            sn_s16 svx = e->facing_left ? -2 : 2;
            spawn_proj(w, sx, e->y, svx, 0, OBJ_SPR_IMZ_PEN_PROJ, 0u);
        }
        if (e->timer > 16u) {
            e->state = 0u;
            e->timer = 60u;
        }
        return OBJ_SPR_IMZ_PEN_1;
    }
    if (enemy_step_0625(e)) {
        sn_s16 lo = (sn_s16)(e->min_x + 8);
        if (lo >= e->max_x) lo = e->min_x;
        e->x = (sn_s16)(e->x + e->vx);
        if (e->x <= lo) { e->x = lo; e->vx = 1; e->facing_left = 0u; }
        else if (e->x >= e->max_x) { e->x = e->max_x; e->vx = -1; e->facing_left = 1u; }
        snap_enemy_to_floor(tctx, e, 0u);
    }
    if (e->timer > 0u) {
        e->timer--;
    } else {
        sn_s16 dx = (sn_s16)(px - e->x);
        sn_s16 dy = (sn_s16)(py - e->y);
        if (((sn_s32)dx * dx + (sn_s32)dy * dy) < 6400) {
            e->state = 1u;
            e->timer = 0u;
            return OBJ_SPR_IMZ_PEN_1;
        }
    }
    return OBJ_SPR_IMZ_PEN_0;
}

/* SA1 enemies/leon.c + Leon__Task_LeonInit.inc (EN 11): Q(0.625) patrol, 14f turn pause, 31f tongue lunge */
static sn_u8 step_enemy_leon(SnEntityWorld *w, SnActiveEnemy *e, SnPlayerState *p,
                             SnTerrainCtx *tctx, sn_s16 px, sn_s16 py, sn_u8 anim_alt) {
    if (e->state == 2u) {
        sn_u8 nt = (sn_u8)(e->timer + 1u);
        snap_enemy_to_floor(tctx, e, 0u);
        if (nt >= 14u) {
            e->state = 0u;
            e->timer = 0u;
        } else {
            e->timer = nt;
        }
        return OBJ_SPR_AIZ_LEON_0;
    } else if (e->state == 1u) {
        sn_u8 t = e->timer;
        sn_u8 nt = (sn_u8)(t + 1u);
        snap_enemy_to_floor(tctx, e, 0u);
        /* SA1 anim_0430 v1: SHOW_FRAME(13,3)+SHOW_FRAME(2,4) -> tongue hitbox active frames 15..26 */
        if (t >= 15u && t <= 26u && p->dead_timer == 0u && !p->hurt_air && p->invinc_timer == 0u) {
            sn_s16 pox = (sn_s16)(p->off_x ? p->off_x : 6);
            sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
            sn_s16 tl = e->facing_left ? (sn_s16)(e->x - 38) : (sn_s16)(e->x + 12);
            sn_s16 tr = e->facing_left ? (sn_s16)(e->x - 12) : (sn_s16)(e->x + 38);
            if (px + pox >= tl && px - pox <= tr &&
                py + poy >= (sn_s16)(e->y - 16) && py - poy <= (sn_s16)(e->y + 2)) {
                sn_entities_hurt_player(w, p, e->x);
            }
        }
        if (nt >= 31u) {
            e->state = 0u;
            e->timer = 0u;
        } else {
            e->timer = nt;
        }
        return (t >= 12u && t <= 27u) ? OBJ_SPR_AIZ_LEON_ATK : OBJ_SPR_AIZ_LEON_0;
    }

    e->min_y = (sn_s16)(e->min_y + e->vx);
    e->x = (sn_s16)(e->home_x + (e->min_y >> 8));
    snap_enemy_to_floor(tctx, e, 0u);

    if (e->x <= e->min_x) {
        if (e->facing_left) {
            e->vx = 160;
            e->facing_left = 0u;
            e->state = 2u;
            e->timer = 0u;
        }
    } else if (e->x >= e->max_x) {
        if (!e->facing_left) {
            e->vx = -160;
            e->facing_left = 1u;
            e->state = 2u;
            e->timer = 0u;
        }
    } else {
        if (e->max_y == 0) {
            if (py <= (sn_s16)(e->y + 8) && py >= (sn_s16)(e->y - 32)) {
                if ((e->facing_left && px <= e->x && px >= (sn_s16)(e->x - 80)) ||
                    (!e->facing_left && px >= e->x && px <= (sn_s16)(e->x + 80))) {
                    e->max_y = 60;
                    e->state = 1u;
                    e->timer = 0u;
                    return OBJ_SPR_AIZ_LEON_0;
                }
            }
        } else {
            e->max_y--;
        }
    }
    return anim_alt ? OBJ_SPR_AIZ_LEON_1 : OBJ_SPR_AIZ_LEON_0;
}

/* SA1 enemies/wamu.c (EN 13): wavy flying caterpillar with 4 trailing hazardous body/tail segments */
static sn_u8 step_enemy_wamu(SnEntityWorld *w, SnActiveEnemy *e, SnPlayerState *p,
                             sn_s16 px, sn_s16 py, sn_u8 anim_tick) {
    sn_u8  phase;
    sn_u8  hflip;
    sn_s16 seg_dx;
    sn_u8  si;
    sn_s16 pox = (sn_s16)(p->off_x ? p->off_x : 6);
    sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
    sn_s16 min_y = (sn_s16)(p->cam_y - 32);
    sn_s16 max_y = (sn_s16)(p->cam_y + SN_VIRT_H + 32);

    (void)anim_tick;
    if (enemy_step_0625(e)) {
        e->x = (sn_s16)(e->x + e->vx);
        if (e->x <= e->min_x) {
            e->x = e->min_x;
            e->vx = 1;
            e->facing_left = 0u;
        } else if (e->x >= e->max_x) {
            e->x = e->max_x;
            e->vx = -1;
            e->facing_left = 1u;
        }
    }
    e->vy = (sn_s16)((e->vy + 3) & 0xFF);
    phase = (sn_u8)e->vy;
    e->y = (sn_s16)(e->home_y + (SN_SIN_24_8(phase) >> 4));
    hflip = e->facing_left ? 0u : 1u;
    seg_dx = e->facing_left ? 10 : -10;

    /* Draw 2 body + 2 tail segments trailing behind head and check hazard overlap */
    for (si = 1u; si <= 4u; ++si) {
        sn_s16 sx = (sn_s16)(e->x + (sn_s16)((sn_s16)si * seg_dx));
        sn_u8  sph = (sn_u8)(phase - (sn_u8)(si * 20u));
        sn_s16 sy = (sn_s16)(e->home_y + (SN_SIN_24_8(sph) >> 4));
        sn_u8  sspr = (si <= 2u) ? OBJ_SPR_AIZ_WAMU_BODY : OBJ_SPR_AIZ_WAMU_TAIL;
        if (sy >= min_y && sy <= max_y) {
            sn_entities_add_draw(w, sx, sy, sspr, hflip);
        }
        if (p->dead_timer == 0u && !p->hurt_air && p->invinc_timer == 0u) {
            if (px + pox >= (sn_s16)(sx - 6) && px - pox <= (sn_s16)(sx + 6) &&
                py + poy >= (sn_s16)(sy - 6) && py - poy <= (sn_s16)(sy + 6)) {
                sn_entities_hurt_player(w, p, sx);
            }
        }
    }
    return OBJ_SPR_AIZ_WAMU_HEAD;
}

/* SA1 enemies/mirror.c (EN 12): patrols +/-Q(0.625) invulnerable, stops 60f vulnerable & fires laser at f=20 */
static sn_u8 step_enemy_mirror(SnEntityWorld *w, SnActiveEnemy *e, sn_s16 px, sn_u8 anim_alt) {
    if (e->state == 1u) {
        sn_u8 fr = e->timer;
        fr++;
        e->timer = fr;
        if (fr == 20u) {
            if (!e->facing_left) {
                spawn_proj(w, (sn_s16)(e->x + 8), (sn_s16)(e->y - 16), 2, 0, OBJ_SPR_Z6_PLASMA_0, 0u);
            } else {
                spawn_proj(w, (sn_s16)(e->x - 8), (sn_s16)(e->y - 16), -2, 0, OBJ_SPR_Z6_PLASMA_0, 0u);
            }
        }
        if (fr >= 60u) {
            e->state = 0u;
            e->timer = 0u;
        }
        return OBJ_SPR_Z6_MIRROR_ATK;
    }
    e->min_y = (sn_s16)(e->min_y + e->vx);
    e->x = (sn_s16)(e->home_x + (e->min_y >> 8));
    if (e->x <= e->min_x) {
        e->vx = 160;
    } else if (e->x >= e->max_x) {
        e->vx = -160;
    } else if (e->max_y > 0) {
        e->max_y--;
    } else {
        e->facing_left = (px > e->x) ? 0u : 1u;
        e->max_y = 90;
        e->timer = 0u;
        e->state = 1u;
        return OBJ_SPR_Z6_MIRROR_ATK;
    }
    return anim_alt ? OBJ_SPR_Z6_MIRROR_1 : OBJ_SPR_Z6_MIRROR_0;
}

/* SA1 enemies/oct.c (EN 14): activates +/-120px, patrols +/-Q(0.75), 30f sine turn, 26f shoot drop at f=20 */
static sn_u8 step_enemy_oct(SnEntityWorld *w, SnActiveEnemy *e, sn_s16 px) {
    if (e->state == 0u) {
        if (px > (sn_s16)(e->x - 120) && px < (sn_s16)(e->x + 120)) {
            e->state = 1u;
        }
        return OBJ_SPR_Z6_OCT_0;
    } else if (e->state == 2u) {
        sn_u16 ang = (sn_u16)((34u * (sn_u16)e->timer) & 0x3FFu);
        sn_s16 s = SN_SIN(ang);
        sn_s16 dv = (s < 0) ? (sn_s16)(-(((sn_u16)(-s)) / 55u)) : (sn_s16)(((sn_u16)s) / 55u);
        if (e->vx < 0) {
            e->min_y = (sn_s16)(e->min_y + dv);
        } else {
            e->min_y = (sn_s16)(e->min_y - dv);
        }
        e->x = (sn_s16)(e->home_x + (e->min_y >> 8));
        {
            sn_u8 fr = e->timer;
            fr++;
            e->timer = fr;
            if (fr >= 30u) {
                e->state = 1u;
                e->timer = 0u;
            }
        }
        return OBJ_SPR_Z6_OCT_0;
    } else if (e->state == 3u) {
        sn_u8 fr = e->timer;
        fr++;
        e->timer = fr;
        if (fr == 20u) {
            spawn_proj(w, e->x, (sn_s16)(e->y - 2), 0, 2, OBJ_SPR_Z6_PLASMA_1, 0u);
        }
        if (fr >= 26u) {
            e->state = 1u;
            e->timer = 0u;
        }
        return OBJ_SPR_Z6_OCT_ATK;
    }
    e->min_y = (sn_s16)(e->min_y + e->vx);
    e->x = (sn_s16)(e->home_x + (e->min_y >> 8));
    if (e->x <= e->min_x) {
        if (e->sub == 0u) {
            e->sub = 1u;
            e->vx = 192;
            e->timer = 0u;
            e->state = 2u;
        }
    } else if (e->x >= e->max_x) {
        if (e->sub == 0u) {
            e->sub = 1u;
            e->vx = -192;
            e->timer = 0u;
            e->state = 2u;
        }
    } else {
        e->sub = 0u;
        if (e->max_y > 0) {
            e->max_y--;
        } else {
            e->max_y = 60;
            e->timer = 0u;
            e->state = 3u;
            return OBJ_SPR_Z6_OCT_ATK;
        }
    }
    return OBJ_SPR_Z6_OCT_0;
}

/* Isolated badnik defeat helper: avoids ngpcraft 0.1.0-alpha register-allocator L/IY mismatch */
static void defeat_enemy_slot(SnEntityWorld *w, SnPlayerState *p, SnActiveEnemy *e) {
    static const sn_u16 k_chain_pts[4] = { 100u, 200u, 500u, 1000u };
    sn_u8 ci = (p->enemy_chain < 3u) ? p->enemy_chain : 3u;
    sn_u8 byte_idx = (sn_u8)(e->spawn_idx >> 3);
    sn_u8 bit_mask = (sn_u8)(1u << (e->spawn_idx & 7u));
    sn_s16 ex = e->x;
    sn_s16 ey = (sn_s16)(e->y - 12);

    if (byte_idx < SN_ENEMY_BITS_BYTES) {
        w->enemy_dead[byte_idx] |= bit_mask;
    }
    if (e->type == SN_ENEMY_MOLE) {
        /* SA1 mole.c:127-131: stays as permanent closed hatch (Task_Mole2) */
        e->state = 2u;
    } else {
        e->active = 0u;
    }
    sn_player_add_score(p, k_chain_pts[ci]);
    if (p->enemy_chain < 3u) {
        p->enemy_chain++;
    }
    sn_entities_spawn_particle(w, ex, ey, OBJ_SPR_EXPLOSION, 16u);
    sn_sfx_play(SN_SFX_POP);
    /* SA1 collision_3.c:501 Coll_Player_Enemy_Attack: invert downward air velocity (Amy halves airX) */
    if (p->in_air && p->qSpeedAirY > 0) {
        if (p->active_char == SN_CHAR_ID_AMY) {
            p->qSpeedAirX = (sn_s16)(p->qSpeedAirX >> 1);
        }
        p->qSpeedAirY = (sn_s16)(-p->qSpeedAirY);
    }
}

static void step_enemies(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 anim_tick) {
    sn_s16 px;
    sn_s16 py;
    sn_s16 min_y;
    sn_s16 max_y;
    sn_u8  i;
    sn_u8  anim_alt;

    if (w->act->enemy_count > 0u) {
        spawn_nearby_enemies(w, tctx, p->cam_x, p->cam_y, (sn_s16)(p->qWorldX >> 8));
    }
    if (w->enemy_active == 0u) {
        return;
    }

    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    min_y = (sn_s16)(p->cam_y - 32);
    max_y = (sn_s16)(p->cam_y + SN_VIRT_H + 32);
    anim_alt = (sn_u8)((anim_tick >> 3) & 1u);

    {
        sn_u8 en_rem = 0u;
        sn_u8 en_left = w->enemy_active;
    for (i = 0u; i < SN_MAX_ACTIVE_ENEMIES && en_left > 0u; ++i) {
        SnActiveEnemy *e = &w->enemies[i];
        sn_s16 dx;
        sn_s16 dy;
        sn_u8  spr_id;

        if (!e->active) {
            continue;
        }
        en_left--;
        /* SA1 IS_OUT_OF_DISPLAY_RANGE(home) && IS_OUT_OF_CAM_RANGE(cur): despawn only when BOTH spawn anchor and current pos exit +/-128 px */
        if ((e->home_x < p->cam_x - 128 || e->home_x > p->cam_x + SN_VIRT_W + 128 ||
             e->home_y < p->cam_y - 128 || e->home_y > p->cam_y + SN_VIRT_H + 128) &&
            (e->x < p->cam_x - 128 || e->x > p->cam_x + SN_VIRT_W + 128 ||
             e->y < p->cam_y - 128 || e->y > p->cam_y + SN_VIRT_H + 128)) {
            e->active = 0u;
            continue;
        }
        en_rem++;

        switch (e->type) {
            case SN_ENEMY_KIKI:
                spr_id = step_enemy_kiki(w, e, px);
                break;

            case SN_ENEMY_BUZZER:
                spr_id = step_enemy_buzzer(w, e, px, py, anim_tick);
                break;

            case SN_ENEMY_GAMIGAMI:
                spr_id = step_enemy_gamigami(w, e, anim_alt);
                break;

            case SN_ENEMY_KEROKERO:
                spr_id = step_enemy_kerokero(e, tctx, px);
                break;

            case SN_ENEMY_SENBON:
                spr_id = step_enemy_senbon(e, tctx, px, anim_alt);
                break;

            case SN_ENEMY_TENTOU:
                spr_id = step_enemy_tentou(w, e, px, py, anim_tick);
                break;

            case SN_ENEMY_FIREBALL:
                /* ref: sa2-main (unverified) enemies/fireball.c: 240f (4s) spawn period, -6 px/f rise, 2 sparks at apex */
                if (e->state == 0u) {
                    if (e->timer > 0u) {
                        e->timer--;
                    } else {
                        e->state = 1u;
                        e->x = e->home_x;
                        e->y = (sn_s16)(e->home_y + 24);
                        e->vy = -6;
                    }
                    continue;
                } else {
                    spr_id = (anim_tick & 4u) ? OBJ_SPR_SBZ_FIREBALL_1 : OBJ_SPR_SBZ_FIREBALL_0;
                    e->y = (sn_s16)(e->y + e->vy);
                    if ((anim_tick & 3u) == 0u) {
                        e->vy++;
                        if (e->vy == 0) {
                            spawn_proj(w, (sn_s16)(e->x - 6), (sn_s16)(e->y - 16), -2, -2, OBJ_SPR_SBZ_FIRE_SPARK, 1u);
                            spawn_proj(w, (sn_s16)(e->x + 6), (sn_s16)(e->y - 16),  2, -2, OBJ_SPR_SBZ_FIRE_SPARK, 1u);
                        }
                    }
                    if (e->vy >= 2) {
                        e->state = 0u;
                        e->timer = 208u;
                        continue;
                    }
                }
                break;

            case SN_ENEMY_MOLE:
                /* SA1 enemies/mole.c: 60f underground / 60f popped up; state=2 is permanent defeated hatch */
                if (e->state == 2u) {
                    spr_id = OBJ_SPR_SBZ_MOLE_HATCH;
                } else {
                    sn_u8 fr = e->timer;
                    fr++;
                    if (fr >= 60u) {
                        fr = 0u;
                        e->state = (e->state == 0u) ? 1u : 0u;
                        if (e->state == 1u) {
                            e->facing_left = (px < e->x) ? 1u : 0u;
                        }
                    }
                    e->timer = fr;
                    spr_id = (e->state == 1u) ? OBJ_SPR_SBZ_MOLE_UP : OBJ_SPR_SBZ_MOLE_HATCH;
                }
                break;

            case SN_ENEMY_MIRROR:
                spr_id = step_enemy_mirror(w, e, px, anim_alt);
                break;

            case SN_ENEMY_OCT:
                spr_id = step_enemy_oct(w, e, px);
                break;

            case SN_ENEMY_HANABII:
                spr_id = step_enemy_hanabii(w, e, tctx, px, py);
                break;

            case SN_ENEMY_SLOT:
                spr_id = step_enemy_slot(w, e, px, anim_tick);
                break;

            case SN_ENEMY_PIERROT:
                spr_id = step_enemy_pierrot(e, tctx, anim_alt);
                break;

            case SN_ENEMY_YUKIMARU:
                spr_id = step_enemy_yukimaru(w, e, px, py);
                break;

            case SN_ENEMY_YUKIMARU_SIDEWAYS:
                spr_id = step_enemy_yukimaru_wall(w, e, px, py);
                break;

            case SN_ENEMY_DRISAME:
                spr_id = step_enemy_drisame(w, e, px, py, anim_alt);
                break;

            case SN_ENEMY_KURAA:
                spr_id = step_enemy_kuraa(e, anim_alt);
                break;

            case SN_ENEMY_PEN:
                spr_id = step_enemy_pen(w, e, tctx, px, py);
                break;

            case SN_ENEMY_LEON:
                spr_id = step_enemy_leon(w, e, p, tctx, px, py, anim_alt);
                break;

            case SN_ENEMY_WAMU:
                spr_id = step_enemy_wamu(w, e, p, px, py, anim_tick);
                break;

            case SN_ENEMY_RHINOTANK:
            default:
                spr_id = step_enemy_rhinotank(e, tctx, px, py, anim_alt);
                break;
        }

        if (e->y >= min_y && e->y <= max_y) {
            /* Visual-only draw alignment to match SA1 GBA SpriteOffset ground/wall/air contact */
            sn_s16 en_dx = 0;
            sn_s16 en_dy = 0;
            switch (e->type) {
                case SN_ENEMY_KIKI:
                    en_dy = 11;
                    break;
                case SN_ENEMY_BUZZER:
                    en_dy = -19;
                    break;
                case SN_ENEMY_GAMIGAMI:
                case SN_ENEMY_KEROKERO:
                case SN_ENEMY_YUKIMARU:
                case SN_ENEMY_PEN:
                    en_dy = 1;
                    break;
                case SN_ENEMY_RHINOTANK:
                case SN_ENEMY_MOLE:
                case SN_ENEMY_HANABII:
                case SN_ENEMY_SLOT:
                case SN_ENEMY_PIERROT:
                case SN_ENEMY_LEON:
                    en_dy = 2;
                    break;
                case SN_ENEMY_SENBON:
                    if (spr_id == OBJ_SPR_SBZ_SENBON_SPK) en_dy = 4;
                    break;
                case SN_ENEMY_TENTOU:
                    en_dy = 7;
                    break;
                case SN_ENEMY_FIREBALL:
                    en_dy = -12;
                    break;
                case SN_ENEMY_YUKIMARU_SIDEWAYS:
                    en_dx = e->facing_left ? -11 : 11;
                    break;
                default:
                    break;
            }
            sn_entities_add_draw(w, (sn_s16)(e->x + en_dx), (sn_s16)(e->y + en_dy), spr_id, e->facing_left ? 0u : 1u);
        }

        /* Player vs Badnik hitbox (expanded slightly during Insta-Shield) */
        /* Hidden/defeated Mole hatch (and aid 434 var 1 startup ticks 1..5 before HB[0]) is harmless */
        if (e->type == SN_ENEMY_MOLE && (e->state != 1u || (e->timer > 0u && e->timer < 6u))) {
            continue;
        }
        dx = px - e->x;
        dy = py - (e->y - 12);
        {
            sn_u8 hit_en = 0u;
            sn_u8 hb1_hit = 0u;
            if (e->type == SN_ENEMY_LEON || e->type == SN_ENEMY_RHINOTANK ||
                e->type == SN_ENEMY_MIRROR || e->type == SN_ENEMY_OCT ||
                e->type == SN_ENEMY_MOLE || e->type == SN_ENEMY_YUKIMARU ||
                e->type == SN_ENEMY_GAMIGAMI || e->type == SN_ENEMY_KIKI) {
                sn_s16 pox = (sn_s16)(p->off_x ? p->off_x : 6);
                sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
                sn_s16 p0_l;
                sn_s16 p0_t;
                sn_s16 p0_r;
                sn_s16 p0_b;
                sn_s16 hl;
                sn_s16 hr;
                sn_s16 ht;
                sn_s16 hb;
                if (p->rolling) {
                    /* SA1 aid 8/107/207 (-8,-8,8,8) & aid 306 Amy spin (-8,-6,8,10) */
                    p0_l = -8;
                    p0_r = 8;
                    p0_t = (p->active_char == SN_CHAR_ID_AMY) ? -6 : -8;
                    p0_b = (p->active_char == SN_CHAR_ID_AMY) ? 10 : 8;
                } else {
                    p0_l = (sn_s16)(-pox);
                    p0_r = pox;
                    p0_t = (sn_s16)(-poy);
                    p0_b = poy;
                }
                if (e->type == SN_ENEMY_RHINOTANK) {
                    hl = -14; hr = 14; ht = -26; hb = 2;
                } else if (e->type == SN_ENEMY_MIRROR) {
                    hl = -10; hr = 10; ht = -26; hb = -6;
                } else if (e->type == SN_ENEMY_OCT) {
                    hl = -8; hr = 8; ht = -24; hb = -4;
                } else if (e->type == SN_ENEMY_MOLE) {
                    /* SA1 aid 434 var 1: (-7,-20,7,2) for 50f, then (-7,-13,7,2) */
                    hl = -7; hr = 7;
                    ht = (e->timer != 0u && e->timer < 56u) ? -20 : -13;
                    hb = 2;
                } else if (e->type == SN_ENEMY_YUKIMARU) {
                    /* SA1 aid 422 var 1: (-6,-20,6,1) */
                    hl = -6; hr = 6; ht = -20; hb = 1;
                } else if (e->type == SN_ENEMY_GAMIGAMI) {
                    /* SA1 aid 404 var 0/1: (-13,-21,13,-4) */
                    hl = -13; hr = 13; ht = -21; hb = -4;
                } else if (e->type == SN_ENEMY_KIKI) {
                    /* SA1 aid 401 var 1 (-13,-22,10,6), var 2 (-8,-20,7,3), X-flipped when !facing_left */
                    if (e->state == 1u) {
                        hl = e->facing_left ? -8 : -7;
                        hr = e->facing_left ? 7 : 8;
                        ht = -20;
                        hb = 3;
                    } else {
                        hl = e->facing_left ? -13 : -10;
                        hr = e->facing_left ? 10 : 13;
                        ht = -22;
                        hb = 6;
                    }
                } else {
                    hl = -12; hr = 12; ht = -16; hb = 2;
                }
                if (sn_player_hb1_active(p)) {
                    sn_s8 p1_l = sn_player_hb1_l(p);
                    sn_s8 p1_t = sn_player_hb1_t(p);
                    sn_s8 p1_r = sn_player_hb1_r(p);
                    sn_s8 p1_b = sn_player_hb1_b(p);
                    if ((sn_s16)(px + p1_r) >= (sn_s16)(e->x + hl) &&
                        (sn_s16)(px + p1_l) <= (sn_s16)(e->x + hr) &&
                        (sn_s16)(py + p1_b) >= (sn_s16)(e->y + ht) &&
                        (sn_s16)(py + p1_t) <= (sn_s16)(e->y + hb)) {
                        hb1_hit = 1u;
                        hit_en = 1u;
                    }
                }
                if (p->attack_kind == SN_ATK_INSTASHIELD) {
                    p0_l = (sn_s16)(p0_l - 8);
                    p0_r = (sn_s16)(p0_r + 8);
                    p0_t = (sn_s16)(p0_t - 8);
                    p0_b = (sn_s16)(p0_b + 8);
                }
                if (!hit_en && (sn_s16)(px + p0_r) >= (sn_s16)(e->x + hl) && (sn_s16)(px + p0_l) <= (sn_s16)(e->x + hr) &&
                    (sn_s16)(py + p0_b) >= (sn_s16)(e->y + ht) && (sn_s16)(py + p0_t) <= (sn_s16)(e->y + hb)) {
                    hit_en = 1u;
                }
            } else {
                sn_s16 reach = (p->attack_kind == SN_ATK_INSTASHIELD) ? 24 : 16;
                if (p->active_char == SN_CHAR_ID_AMY && sn_player_hb1_active(p)) {
                    sn_s8 p1_l = sn_player_hb1_l(p);
                    sn_s8 p1_t = sn_player_hb1_t(p);
                    sn_s8 p1_r = sn_player_hb1_r(p);
                    sn_s8 p1_b = sn_player_hb1_b(p);
                    if ((sn_s16)(px + p1_r) >= (sn_s16)(e->x - 12) &&
                        (sn_s16)(px + p1_l) <= (sn_s16)(e->x + 12) &&
                        (sn_s16)(py + p1_b) >= (sn_s16)(e->y - 24) &&
                        (sn_s16)(py + p1_t) <= (sn_s16)(e->y + 2)) {
                        hb1_hit = 1u;
                        hit_en = 1u;
                    }
                }
                if (!hit_en && dx >= -reach && dx <= reach && dy >= -reach && dy <= reach) {
                    hit_en = 1u;
                }
            }
            if (hit_en) {
                sn_u8 invuln_en = (sn_u8)(e->type == SN_ENEMY_FIREBALL ||
                    (e->type == SN_ENEMY_SENBON && e->state != 0u) ||
                    (e->type == SN_ENEMY_KURAA && e->state != 0u) ||
                    (e->type == SN_ENEMY_MIRROR && e->state == 0u));
                /* SA1 pierrot.c:98-127: spinning-ball shield hitbox (lower half) bounces spinning Sonic or hurts */
                if (e->type == SN_ENEMY_PIERROT && py >= (sn_s16)(e->y - 10)) {
                    if (hb1_hit || sn_player_is_attacking(p)) {
                        sn_s16 abs_gx = (p->qSpeedGround < 0) ? (sn_s16)(-p->qSpeedGround) : p->qSpeedGround;
                        if (p->facing_left) {
                            p->qWorldX += (sn_s32)abs_gx;
                            p->facing_left = 0u;
                        } else {
                            p->qWorldX -= (sn_s32)abs_gx;
                            p->facing_left = 1u;
                        }
                        p->qSpeedGround = (sn_s16)(-p->qSpeedGround);
                        p->qSpeedAirX = (sn_s16)(-p->qSpeedAirX);
                        sn_sfx_play(SN_SFX_SPRING);
                    } else if (p->invinc_timer == 0u) {
                        sn_entities_hurt_player(w, p, e->x);
                    }
                } else if ((hb1_hit || sn_player_is_attacking(p)) && !invuln_en) {
                    defeat_enemy_slot(w, p, e);
                    if (!e->active && en_rem > 0u) {
                        en_rem--;
                    }
                } else if (p->invinc_timer == 0u) {
                    sn_entities_hurt_player(w, p, e->x);
                }
            }
            /* SA1 yukimaru.c:160 / gamigami.c:94: post-collision sub_801F07C (+8) floor follow */
            if (e->active) {
                if (e->type == SN_ENEMY_YUKIMARU) {
                    e->y = (sn_s16)(e->y + (sn_s16)sn_coll_probe_1tile(tctx, (sn_s32)e->y, (sn_s32)e->x, 1u, 8, SN_PROBE_HEIGHT_Y));
                } else if (e->type == SN_ENEMY_GAMIGAMI) {
                    e->y = (sn_s16)(e->y + (sn_s16)sn_coll_probe_1tile(tctx, (sn_s32)e->y, (sn_s32)e->x, (sn_u32)(e->sub & 1u), 8, SN_PROBE_HEIGHT_Y));
                }
            }
        }
    }
    w->enemy_active = en_rem;
    }
}

static void detonate_kiki_bomb(SnEntityWorld *w, sn_s16 bx, sn_s16 by) {
    sn_entities_spawn_particle(w, bx, by, OBJ_SPR_EXPLOSION, 16u);
    spawn_proj(w, (sn_s16)(bx - 4), by, -2, -3, OBJ_SPR_PROJ_STING, 1u);
    spawn_proj(w, (sn_s16)(bx + 4), by,  2, -3, OBJ_SPR_PROJ_STING, 1u);
}

/* Isolated single-projectile stepper: avoids NgpCraft 0.1.0-alpha XIX/XIZ loop-pointer confusion */
static void step_one_enemy_proj(SnEntityWorld *w, SnProj *pr, SnPlayerState *p, SnTerrainCtx *tctx,
                                sn_s16 px, sn_s16 py) {
    sn_s16 dx;
    sn_s16 dy;
    sn_u8  hit_pr = 0u;

    pr->x = (sn_s16)(pr->x + pr->vx);
    pr->y = (sn_s16)(pr->y + pr->vy);
    if (pr->gravity && (pr->timer & 3u) == 0u) {
        pr->vy++;
    }
    /* Retail hanabii.c: firework projectile bursts into 2 sparks at apex (vy >= 0) */
    if (pr->spr_id == OBJ_SPR_CPZ_HANABII_PRJ && pr->vy >= 0) {
        sn_s16 bx = pr->x;
        sn_s16 by = pr->y;
        pr->active = 0u;
        sn_entities_spawn_particle(w, bx, by, OBJ_SPR_EXPLOSION, 14u);
        spawn_proj(w, (sn_s16)(bx - 6), by, -2, -1, OBJ_SPR_SBZ_FIRE_SPARK, 1u);
        spawn_proj(w, (sn_s16)(bx + 6), by,  2, -1, OBJ_SPR_SBZ_FIRE_SPARK, 1u);
        return;
    }
    /* Retail kiki.c: Kiki bomb detonates & splits into 2 shrapnel pieces on ground impact */
    if (pr->spr_id == OBJ_SPR_PROJ_BOMB && pr->vy > 0) {
        if (sn_coll_height_y(tctx, pr->y + 4, pr->x, (sn_u32)p->layer) > 0) {
            sn_s16 bx = pr->x;
            sn_s16 by = (sn_s16)(pr->y - 4);
            pr->active = 0u;
            detonate_kiki_bomb(w, bx, by);
            return;
        }
    }
    pr->timer--;
    if (pr->spr_id == OBJ_SPR_Z6_PLASMA_0 || pr->spr_id == OBJ_SPR_Z6_PLASMA_1) {
        sn_s16 sx = (sn_s16)(pr->x - p->cam_x);
        sn_s16 sy = (sn_s16)(pr->y - p->cam_y);
        if (pr->timer == 0u || sx < -20 || sx > 256 || sy < -20 || sy > 240) {
            pr->active = 0u;
            return;
        }
    } else if (pr->timer == 0u ||
               (s_draw_cull_active
                    ? ((sn_u16)(pr->x - (sn_s16)(s_draw_min_x - 20)) > 256u ||
                       (sn_u16)(pr->y - (sn_s16)(s_draw_min_y - 20)) > 216u)
                    : (pr->x < p->cam_x - 32 || pr->x > p->cam_x + SN_VIRT_W + 32))) {
        pr->active = 0u;
        return;
    }
    sn_entities_add_draw_prio(w, pr->x, pr->y, pr->spr_id, 0u);
    dx = (sn_s16)(px - pr->x);
    dy = (sn_s16)(py - pr->y);
    if (pr->spr_id == OBJ_SPR_Z6_PLASMA_0 || pr->spr_id == OBJ_SPR_Z6_PLASMA_1) {
        sn_s16 pox = (sn_s16)(p->off_x ? p->off_x : 6);
        sn_s16 poy = (sn_s16)(p->off_y ? p->off_y : 14);
        if (dx >= (sn_s16)(-(pox + 4)) && dx <= (sn_s16)(pox + 4) &&
            dy >= (sn_s16)(-(poy + 4)) && dy <= (sn_s16)(poy + 4)) {
            hit_pr = 1u;
        }
    } else if (dx >= -12 && dx <= 12 && dy >= -14 && dy <= 14) {
        hit_pr = 1u;
    }
    if (hit_pr) {
        if (p->attack_kind == SN_ATK_INSTASHIELD || p->invinc_timer > 0u) {
            pr->active = 0u;
            sn_entities_spawn_particle(w, pr->x, pr->y, OBJ_SPR_EXPLOSION, 10u);
            sn_sfx_play(SN_SFX_POP);
        } else {
            pr->active = 0u;
            sn_entities_hurt_player(w, p, pr->x);
        }
    }
}

static void step_enemy_projs(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx) {
    sn_s16 px;
    sn_s16 py;
    sn_u8 i;
    sn_u8 rem;

    if (w->proj_active == 0u) {
        return;
    }
    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    rem = 0u;
    for (i = 0u; i < SN_MAX_PROJS; ++i) {
        if (w->projs[i].active) {
            step_one_enemy_proj(w, &w->projs[i], p, tctx, px, py);
            if (w->projs[i].active) {
                rem++;
            }
        }
    }
    if (rem == 0u) {
        /* Re-check in case a bomb/hanabii split spawned into an earlier slot */
        for (i = 0u; i < SN_MAX_PROJS; ++i) {
            if (w->projs[i].active) {
                rem++;
            }
        }
    }
    w->proj_active = rem;
}

/* Isolated single-ring stepper: avoids ngpcraft 0.1.0-alpha uninitialized XIY loop-pointer bug */
static sn_u8 step_one_scatter_ring(SnScatterRing *sr, SnPlayerState *p, SnTerrainCtx *tctx,
                                   sn_u32 layer, sn_u8 can_collect,
                                   sn_s16 c_min_x, sn_s16 c_max_x, sn_s16 c_min_y, sn_s16 c_max_y) {
    sn_s16 rx;
    sn_s16 ry;
    sn_s32 h_raw;
    sn_s16 sub;
    sn_s16 h;

    /* Source: sa2-main rings_scatter.c RingsScatterSingleplayer_NormalGravity (SA1 grav=0x12, collect<=0xE0):
     * move -> collect check with PRE-decrement unkC -> floor bounce -> gravity -> unkC-- (expire at 0). */
    sr->qx += (sn_s32)sr->vx;
    sr->qy += (sn_s32)sr->vy;
    rx = (sn_s16)(sr->qx >> 8);
    ry = (sn_s16)(sr->qy >> 8);
    if (can_collect != 0u && sr->timer <= 0x00E0u) {
        if (rx >= c_min_x && rx <= c_max_x && ry >= c_min_y && ry <= c_max_y) {
            sr->active = 0u;
            sr->timer = 0u;
            sn_player_add_rings(p, 1u);
            return 1u;
        }
    }
    if (sr->vy > 0) {
        /* Direct sn_coll_height_y skips sn_coll_probe_1tile + dispatch_probe16 overhead,
         * and skips all distance math when h_raw == 0 (air). Matches sn_coll_probe_1tile floor math. */
        h_raw = sn_coll_height_y(tctx, (sn_s32)ry, (sn_s32)rx, layer);
        if (h_raw != 0) {
            sub = (sn_s16)(ry & 7);
            if (h_raw == 8) {
                h = (sn_s16)(-1 - sub);
            } else if (h_raw > 0) {
                h = (sn_s16)(((sn_s16)h_raw - 1) - sub);
            } else {
                h = (sn_s16)((sn_s16)h_raw + sub);
            }
            if (h <= 0) {
                sr->qy += SN_Q(h);
                sr->vy = (sn_s16)((sr->vy >> 2) - sr->vy);
            }
        }
    }
    sr->vy = (sn_s16)(sr->vy + 0x0012);
    if (sr->timer <= 1u) {
        sr->timer = 0u;
        sr->active = 0u;
        return 1u;
    }
    sr->timer--;
    return 0u;
}

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
typedef struct SnScatterCtx {
    const SnCollisionMap *map;
    sn_s16 c_min_x;
    sn_s16 c_max_x;
    sn_s16 c_min_y;
    sn_s16 c_max_y;
    sn_u16 layer;
    sn_u8  can_collect;
    sn_u8  remaining;
    sn_u8  expired;
    sn_u8  collected;
} SnScatterCtx;
extern void ngpc_step_scatter_rings(SnScatterRing *arr, SnScatterCtx *ctx);
/* File-scope BSS struct (0 B .data): NgpCraft 0.1.0-alpha narrows `sctx.map = tctx->map`
 * on stack-allocated value structs to a 16-bit `ld WA,(XWA); ld (XSP),WA` store. */
static SnScatterCtx s_sctx;
#endif

static void step_scatter_rings(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 anim_tick) {
    sn_s16 px;
    sn_s16 py;
    sn_s16 ox;
    sn_s16 oy;
    sn_s16 c_min_x;
    sn_s16 c_max_x;
    sn_s16 c_min_y;
    sn_s16 c_max_y;
    sn_u32 layer;
    sn_u8  can_collect;
    sn_u8  remaining;
    sn_u8  i;

    (void)anim_tick;
    if (w->scatter_active == 0u) {
        return;
    }
    px = (sn_s16)(p->qWorldX >> 8);
    py = (sn_s16)(p->qWorldY >> 8);
    ox = (sn_s16)(p->off_x ? p->off_x : 6);
    oy = (sn_s16)(p->off_y ? p->off_y : 14);
    /* ref: sa2-main rings_manager.h RECT_TOUCHING_RING (ring box [rx-8..rx+8, ry-16..ry], Sonic anim_0000 top=-13) */
    c_min_x = (sn_s16)(px - ox - 8);
    c_max_x = (sn_s16)(px + ox + 8);
    c_min_y = (sn_s16)(py - (p->rolling ? oy : (sn_s16)(oy - 1)));
    c_max_y = (sn_s16)(py + (p->rolling ? oy : (sn_s16)(oy + ((p->active_char == SN_CHAR_ID_SONIC) ? 2 : 1))) + 16);
    layer = (sn_u32)p->layer;
    can_collect = (sn_u8)(!p->hurt_air);
    remaining = w->scatter_active;

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
    {
        (void)i;
        s_sctx.map = tctx->map;
        s_sctx.c_min_x = c_min_x;
        s_sctx.c_max_x = c_max_x;
        s_sctx.c_min_y = c_min_y;
        s_sctx.c_max_y = c_max_y;
        s_sctx.layer = (sn_u16)layer;
        s_sctx.can_collect = can_collect;
        s_sctx.remaining = remaining;
        s_sctx.expired = 0u;
        s_sctx.collected = 0u;
        ngpc_step_scatter_rings(w->scatter, &s_sctx);
        if (s_sctx.expired >= w->scatter_active) {
            w->scatter_active = 0u;
        } else {
            w->scatter_active = (sn_u8)(w->scatter_active - s_sctx.expired);
        }
        if (s_sctx.collected > 0u) {
            sn_player_add_rings(p, (sn_u16)s_sctx.collected);
        }
    }
#else
    for (i = 0u; i < SN_MAX_SCATTER_RINGS && remaining > 0u; ++i) {
        if (w->scatter[i].active) {
            remaining--;
            if (step_one_scatter_ring(&w->scatter[i], p, tctx, layer, can_collect,
                                      c_min_x, c_max_x, c_min_y, c_max_y) != 0u) {
                if (w->scatter_active > 0u) {
                    w->scatter_active--;
                }
            }
        }
    }
#endif
}

/* Isolated particle stepper: avoids ngpcraft 0.1.0-alpha XIY/XIX clobber across sn_entities_add_draw */
static void step_particles_and_shield(SnEntityWorld *w, const SnPlayerState *p) {
    sn_u8 i;
    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
    sn_s16 py = (sn_s16)(p->qWorldY >> 8);

    if (w->part_active > 0u) {
        sn_u8 rem = 0u;
        for (i = 0u; i < SN_MAX_PARTICLES; ++i) {
            if (w->particles[i].active) {
                sn_u8 t = w->particles[i].timer;
                sn_u16 pspr = w->particles[i].spr_id;
                sn_s16 ptx = w->particles[i].x;
                sn_s16 pty = w->particles[i].y;
                if (pspr == OBJ_SPR_EXPLOSION) {
                    if (t > 12u) pspr = OBJ_SPR_EXPLOSION;
                    else if (t > 8u) pspr = OBJ_SPR_EXPLOSION_1;
                    else if (t > 4u) pspr = OBJ_SPR_EXPLOSION_2;
                    else pspr = OBJ_SPR_EXPLOSION_3;
                }
                if (t <= 1u) {
                    w->particles[i].timer = 0u;
                    w->particles[i].active = 0u;
                } else {
                    w->particles[i].timer = (sn_u8)(t - 1u);
                    rem++;
                }
                sn_entities_add_draw(w, ptx, pty, pspr, 0u);
            }
        }
        w->part_active = rem;
    }

    /* Active Normal / Magnetic Shield around player */
    if (p->shield == SN_SHIELD_MAGNETIC) {
        sn_entities_add_draw_prio(w, px, py, OBJ_SPR_MAG_SHIELD, 0u);
    } else if (p->shield != SN_SHIELD_NONE) {
        sn_entities_add_draw_prio(w, px, py, OBJ_SPR_SHIELD, 0u);
    }
    /* Sonic mid-air Insta-Shield attack flash (SA1_CHAR_ANIM_50 v1, 10f timer 10..1) */
    if (p->attack_kind == SN_ATK_INSTASHIELD) {
        sn_u16 ispr;
        sn_u8  ifl = p->facing_left ? 0u : 1u;
        if (p->attack_timer >= 8u) {
            ispr = OBJ_SPR_INSTASHIELD_0;
        } else if (p->attack_timer >= 6u) {
            ispr = OBJ_SPR_INSTASHIELD_1;
        } else if (p->attack_timer >= 3u) {
            ispr = OBJ_SPR_INSTASHIELD_2;
        } else {
            ispr = OBJ_SPR_INSTASHIELD_3;
        }
        sn_entities_add_draw_prio(w, px, py, ispr, ifl);
    }
    /* Invincibility orbiting crisp white sparkles (SA1 aid 775 v0 f1/f2, 1 OAM cell each) */
    if (p->invinc_timer > 0u) {
        sn_u8  ang_base = (sn_u8)((p->invinc_timer * 10u) & 0xFFu);
        sn_u8  phase = (sn_u8)((w->stage_time >> 2) & 1u);
        sn_u8  k;
        for (k = 0u; k < 4u; ++k) {
            sn_u8  a = (sn_u8)(ang_base + (sn_u8)(k << 6));
            sn_s16 sx = (sn_s16)(px + SN_MUL_S16_SHR8(14, SN_COS_24_8(a)));
            sn_s16 sy = (sn_s16)(py + SN_MUL_S16_SHR8(14, SN_SIN_24_8(a)));
            sn_u16 sp_id = (((k ^ phase) & 1u) != 0u) ? OBJ_SPR_INVINC_SPARKLE_1 : OBJ_SPR_INVINC_SPARKLE_0;
            sn_entities_add_draw(w, sx, sy, sp_id, 0u);
        }
    }
    /* SA1 spindash_dust.c: dust/sparks behind Sonic while charging spindash;
     * switches to tall sparks (aid 747) when charge > Q(2.0), plus extra burst at max rev (>= Q(6.0)). */
    if (p->spindashing && !p->in_air) {
        sn_u8  fl = p->facing_left ? 1u : 0u;
        sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 9);
        sn_s16 dx_s = p->facing_left ? 10 : -10;
        sn_s16 sy = (p->stage_flags & SN_STG_GRAVITY_INV) ? (sn_s16)(py - oy) : (sn_s16)(py + oy + 1);
        sn_u16 sd_spr;
        if (p->stage_flags & SN_STG_GRAVITY_INV) {
            fl = (sn_u8)(fl | 2u);
        }
        if (p->spindash_charge > 0x0200) {
            sn_u8 fast = (p->spindash_charge >= 0x0780) ? (sn_u8)(w->stage_time & 1u) : (sn_u8)((w->stage_time >> 1) & 1u);
            sd_spr = fast ? OBJ_SPR_SPINDASH_BIG_1 : OBJ_SPR_SPINDASH_BIG_0;
            sn_entities_add_draw(w, (sn_s16)(px + dx_s), sy, sd_spr, fl);
            if (p->spindash_charge >= 0x0780) {
                sn_s16 ex_dx = p->facing_left ? 18 : -18;
                sn_u16 ex_spr = ((w->stage_time & 2u) != 0u) ? OBJ_SPR_GRIND_SPARK_1 : OBJ_SPR_GRIND_SPARK_0;
                sn_entities_add_draw(w, (sn_s16)(px + ex_dx), (sn_s16)(sy - 2), ex_spr, fl);
            }
        } else {
            sd_spr = ((w->stage_time & 2u) != 0u) ? OBJ_SPR_SPINDASH_DUST_1 : OBJ_SPR_SPINDASH_DUST_0;
            sn_entities_add_draw(w, (sn_s16)(px + dx_s), sy, sd_spr, fl);
        }
    }
    /* SA1 grind_effect_1.c: spark spray under Sonic's shoes while grinding on rails */
    if (p->grinding && !p->in_air) {
        sn_u8  gfl = p->facing_left ? 1u : 0u;
        sn_s16 goy = (sn_s16)(p->off_y ? p->off_y : 14);
        sn_s16 gdx = p->facing_left ? 6 : -6;
        sn_u16 gspr = ((w->stage_time & 2u) != 0u) ? OBJ_SPR_GRIND_SPARK_1 : OBJ_SPR_GRIND_SPARK_0;
        sn_entities_add_draw(w, (sn_s16)(px + gdx), (sn_s16)(py + goy), gspr, gfl);
    }
}

/* Public wrapper for SA1 Coll_Player_Platform used by bosses (Boss 3 pipes, Boss Capsule) */
sn_u8 sn_entities_coll_platform(SnPlayerState *p, sn_s16 wx, sn_s16 wy,
                                sn_s8 hb_l, sn_s8 hb_t, sn_s8 hb_r, sn_s8 hb_b) {
    return coll_player_platform(p, wx, wy, hb_l, hb_t, hb_r, hb_b);
}

/* Public wrapper for SA1 Coll_Player_PlatformCrumbling used by bosses (Boss 4 icicles) */
sn_u8 sn_entities_coll_crumbling_boss(SnPlayerState *p, sn_s16 wx, sn_s16 wy,
                                      sn_s8 hb_l, sn_s8 hb_t, sn_s8 hb_r, sn_s8 hb_b,
                                      sn_u8 was_stood) {
    sn_u8 hit = 0u;
    if (p->dead_timer > 0u || p->ia_override) {
        return 0u;
    }
    if (p->on_platform == 2u && was_stood) {
        p->on_platform = 0u;
    }
    if (p->qSpeedAirY >= 0) {
        sn_s16 off_x = (sn_s16)(p->off_x ? p->off_x : 6);
        sn_s32 pqx = p->qWorldX;
        sn_s16 px_fl = (sn_s16)(pqx >> 8);
        sn_s16 px_cl = ((pqx & 0xFFL) != 0L) ? (sn_s16)(px_fl + 1) : px_fl;
        sn_s16 p_l = (sn_s16)(px_cl - off_x);
        sn_s16 p_r = (sn_s16)(px_fl + off_x);
        sn_s16 bx0 = (sn_s16)(wx + (sn_s16)hb_l);
        sn_s16 bx1 = (sn_s16)(wx + (sn_s16)hb_r);
        if (s16_range_overlap(bx0, bx1, p_l, p_r)) {
            sn_s16 off_y = (sn_s16)(p->off_y ? p->off_y : 14);
            sn_s32 pqy = p->qWorldY;
            sn_s16 py_fl = (sn_s16)(pqy >> 8);
            sn_s16 py_cl = ((pqy & 0xFFL) != 0L) ? (sn_s16)(py_fl + 1) : py_fl;
            sn_s16 p_t = (sn_s16)(py_cl - off_y);
            sn_s16 p_b = (sn_s16)(py_fl + off_y);
            sn_s16 by0 = (sn_s16)(wy + (sn_s16)hb_t);
            sn_s16 by1 = (sn_s16)(wy + (sn_s16)hb_b);
            if (s16_range_overlap(by0, by1, p_t, p_b)) {
                sn_s32 frac = pqy & 0xFFL;
                sn_s16 snap_y = (sn_s16)(by0 - off_y);
                sn_s32 new_qy = SN_Q((sn_s32)snap_y) + frac;
                p->on_platform = 2u;
                p->in_air = 0u;
                if (!was_stood) {
                    p->jumping = 0u;
                    p->spring_state = 0u;
                    p->rolling = 0u;
                    p->air_roll_lock = 0u;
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
                hit = 1u;
            }
        }
    }
    if (hit) {
        return 1u;
    }
    if (was_stood && p->on_platform == 0u) {
        p->pushing = 0u;
        p->in_air = 1u;
    }
    return 0u;
}

void sn_entities_spawn_post_eggmobile(SnEntityWorld *w, sn_s16 wx, sn_s16 wy) {
    w->pb_egg_state = 1u;
    w->pb_egg_timer = 0u;
    w->pb_egg_wx = wx;
    w->pb_egg_wy = wy;
    w->pb_egg_ox = 0;
    w->pb_egg_oy = 0;
}

void sn_entities_spawn_boss_capsule(SnEntityWorld *w, sn_s16 wx, sn_s16 wy) {
    w->pb_cap_state = 1u;
    w->pb_cap_walk = 0u;
    w->pb_cap_timer = 0u;
    w->pb_cap_wx = wx;
    w->pb_cap_wy = wy;
    w->pb_cap_oy = 0;
    w->pb_cap_qvy = 0x0800;
}

/* SA1 bosses_egg_mobile.c & bosses_misc.c: CreatePostBossEggMobile + CreateBossCapsule + sub_801766C */
static void step_post_boss(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx) {
    if (w->pb_egg_state != 0u) {
        sn_s16 ex;
        sn_s16 ey;
        sn_u8  hflip = 0u;
        if (w->pb_egg_state == 1u) {
            /* Task_EggMobileAscent: wait 46f (stunDelay > 45), then ascend -Q(1)/f to -Q(80) */
            ex = w->pb_egg_wx;
            ey = (sn_s16)(w->pb_egg_wy + (w->pb_egg_oy >> 8));
            sn_entities_add_draw_prio(w, ex, ey, OBJ_SPR_EGGMOBILE, 0u);
            sn_entities_add_draw_prio(w, ex, (sn_s16)(ey - 18), OBJ_SPR_EGGMAN_SHOCK, 0u);
            if (w->pb_egg_timer > 45u) {
                w->pb_egg_oy = (sn_s16)(w->pb_egg_oy - 256);
                if (w->pb_egg_oy <= -20480) {
                    w->pb_egg_oy = (sn_s16)(w->pb_egg_oy >> 8);
                    w->pb_egg_timer = 0u;
                    w->pb_egg_state = 2u;
                }
            } else {
                w->pb_egg_timer++;
            }
        } else if (w->pb_egg_state == 2u) {
            /* Task_EggMobileTurnAround: 10 frames */
            ex = w->pb_egg_wx;
            ey = (sn_s16)(w->pb_egg_wy + w->pb_egg_oy);
            sn_entities_add_draw_prio(w, ex, ey, OBJ_SPR_EGGMOBILE, 0u);
            sn_entities_add_draw_prio(w, ex, (sn_s16)(ey - 18), OBJ_SPR_EGGMAN_SHOCK, 0u);
            w->pb_egg_timer++;
            if (w->pb_egg_timer >= 10u) {
                w->pb_egg_state = 3u;
            }
        } else if (w->pb_egg_state == 3u) {
            /* Task_EggMobileEscape: +4 px/f until screenX > 360 */
            sn_s16 sx;
            w->pb_egg_ox = (sn_s16)(w->pb_egg_ox + 4);
            ex = (sn_s16)(w->pb_egg_wx + w->pb_egg_ox);
            ey = (sn_s16)(w->pb_egg_wy + w->pb_egg_oy);
            hflip = 1u;
            sn_entities_add_draw_prio(w, ex, ey, OBJ_SPR_EGGMOBILE, hflip);
            sn_entities_add_draw_prio(w, ex, (sn_s16)(ey - 18), OBJ_SPR_BOSS_EGGMAN, hflip);
            sx = (sn_s16)(ex - p->cam.x);
            if (sx > 360) {
                w->pb_egg_state = 0u;
            }
        }
    }

    if (w->pb_cap_state != 0u) {
        if (w->pb_cap_state == 1u) {
            /* Task_BossCapsuleInit: rise until offsetY > 0xE0 */
            sn_s16 cy = (sn_s16)(w->pb_cap_wy - w->pb_cap_oy);
            sn_entities_add_draw_prio(w, w->pb_cap_wx, cy, OBJ_SPR_CAPSULE, 0u);
            w->pb_cap_qvy = (sn_s16)(w->pb_cap_qvy - 0x10);
            w->pb_cap_oy = (sn_s16)(w->pb_cap_oy + (w->pb_cap_qvy >> 8));
            if (w->pb_cap_oy > 0xE0) {
                w->pb_cap_state = 2u;
            }
        } else if (w->pb_cap_state == 2u) {
            /* Task_801623C: fall at camera center (cam.x + 120) probing floor */
            sn_s16 sx = 120;
            sn_s16 cy = (sn_s16)(w->pb_cap_wy - w->pb_cap_oy);
            sn_s16 sy = (sn_s16)(cy - p->cam.y);
            sn_s16 cx = (sn_s16)(p->cam.x + sx);
            if (sy >= 0) {
                sn_entities_add_draw_prio(w, cx, (sn_s16)(cy + 8), OBJ_SPR_CAPSULE, 0u);
                sn_entities_add_draw_prio(w, cx, (sn_s16)(cy - 23), OBJ_SPR_CAPSULE_BTN, 0u);
            }
            w->pb_cap_qvy = (sn_s16)(w->pb_cap_qvy - 0x10);
            w->pb_cap_oy = (sn_s16)(w->pb_cap_oy + (w->pb_cap_qvy >> 8));
            if (sy >= 96 && tctx && tctx->map) {
                sn_s32 res = sn_coll_probe_1tile(tctx, (sn_s32)cy + 8L, (sn_s32)cx, 1u, 8, SN_PROBE_HEIGHT_Y);
                if (res <= 0L) {
                    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
                    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
                    w->pb_cap_wy = (sn_s16)(cy + (sn_s16)res);
                    w->pb_cap_wx = cx;
                    w->pb_cap_state = 3u;
                    sn_player_start_shake(p, 0x0800, 0x0040, 0x0100, -1, 0x80u);
                    sn_sfx_play(SN_SFX_BOSS_SLAM);
                    /* Knock player aside if underneath landing capsule (retail SA1 landing push) */
                    if (px + 8 >= w->pb_cap_wx - 28 && px - 8 <= w->pb_cap_wx + 29 &&
                        py + 14 >= w->pb_cap_wy - 76 && py - 14 <= w->pb_cap_wy) {
                        sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
                        p->invuln_timer = 120u;
                        if (px < w->pb_cap_wx) {
                            sn_s16 side_x = (sn_s16)((w->pb_cap_wx - 28) - ox);
                            p->qSpeedAirX = -SN_Q(2);
                            if (px > side_x) p->qWorldX = SN_Q((sn_s32)side_x);
                        } else {
                            sn_s16 side_x = (sn_s16)((w->pb_cap_wx + 29) + ox);
                            p->qSpeedAirX = SN_Q(2);
                            if (px < side_x) p->qWorldX = SN_Q((sn_s32)side_x);
                        }
                        p->qSpeedAirY = p->underwater ? -0x02A0 : -0x04E0;
                        p->on_platform = 0u;
                        p->pushing = 0u;
                        p->rolling = 0u;
                        p->in_air = 1u;
                        p->spindashing = 0u;
                        p->hurt_air = 1u;
                        p->off_x = 6;
                        p->off_y = 14;
                    }
                }
            }
        } else if (w->pb_cap_state == 3u) {
            /* Task_BossCapsuleUpdate: scaled NGPC capsule solid body [-18,-24,18,8] + top switch [-10,-33,10,-24] */
            sn_s16 prev_py = (sn_s16)(p->qWorldY >> 8);
            sn_u8  sw_hit = 0u;
            sn_entities_add_draw_prio(w, w->pb_cap_wx, (sn_s16)(w->pb_cap_wy + 8), OBJ_SPR_CAPSULE, 0u);
            sn_entities_add_draw_prio(w, w->pb_cap_wx, (sn_s16)(w->pb_cap_wy - 23), OBJ_SPR_CAPSULE_BTN, 0u);
            if (!p->hurt_air) {
                sn_u8 bh = coll_player_platform(p, w->pb_cap_wx, w->pb_cap_wy, -18, -24, 18, 8);
                if (bh & 1u) {
                    p->on_platform = 2u;
                }
                if (p->dead_timer == 0u) {
                    sn_s16 px = (sn_s16)(p->qWorldX >> 8);
                    sn_s16 py = (sn_s16)(p->qWorldY >> 8);
                    sn_s16 ox = (sn_s16)(p->off_x ? p->off_x : 6);
                    sn_s16 dx = (sn_s16)(px - w->pb_cap_wx);
                    if (dx < 0) dx = (sn_s16)(-dx);
                    if (dx < (sn_s16)(18 + ox) &&
                        (prev_py < py || (sn_s16)(w->pb_cap_wy + 8) < py)) {
                        sn_s16 oy = (sn_s16)(p->off_y ? p->off_y : 14);
                        p->qWorldX = SN_Q((sn_s32)((w->pb_cap_wx - 18) - ox));
                        p->qWorldY = SN_Q((sn_s32)((w->pb_cap_wy + 8) - oy));
                    }
                }
                sw_hit = coll_player_platform(p, w->pb_cap_wx, w->pb_cap_wy, -10, -33, 10, -24);
                if (sw_hit & 1u) {
                    p->on_platform = 2u;
                } else if (coll_amy_hammer_rect(p, w->pb_cap_wx, w->pb_cap_wy, -10, -33, 10, -24)) {
                    sw_hit = 1u;
                }
            }
            if (sw_hit & 1u) {
                w->pb_cap_state = 4u;
                w->pb_cap_timer = 0u;
                w->pb_cap_walk = 1u;
                p->stage_flags |= 3u;
                p->qSpeedGround = 0;
                p->cutscene_lock = 1u;
                sn_sfx_play(SN_SFX_POP);
            }
        } else if (w->pb_cap_state == 4u) {
            /* Task_8016650: capsule open anim (~20f), then pop top */
            sn_entities_add_draw_prio(w, w->pb_cap_wx, (sn_s16)(w->pb_cap_wy + 8), OBJ_SPR_CAPSULE, 0u);
            sn_entities_add_draw_prio(w, w->pb_cap_wx, (sn_s16)(w->pb_cap_wy - 19), OBJ_SPR_CAPSULE_BTN, 0u);
            if (!p->hurt_air) {
                if (coll_player_platform(p, w->pb_cap_wx, w->pb_cap_wy, -18, -24, 18, 8) & 1u) p->on_platform = 2u;
                if (coll_player_platform(p, w->pb_cap_wx, (sn_s16)(w->pb_cap_wy + 4), -10, -33, 10, -24) & 1u) p->on_platform = 2u;
            }
            w->pb_cap_timer++;
            if (w->pb_cap_timer >= 20u) {
                if (p->on_platform == 2u) {
                    p->on_platform = 0u;
                    p->in_air = 1u;
                }
                w->pb_cap_state = 5u;
                sn_entities_spawn_particle(w, w->pb_cap_wx, (sn_s16)(w->pb_cap_wy - 24), OBJ_SPR_EXPLOSION, 14u);
                sn_sfx_play(SN_SFX_BOSS_EXPLODE);
            }
        } else if (w->pb_cap_state == 5u) {
            /* Task_801685C: opened capsule solid body */
            sn_entities_add_draw_prio(w, w->pb_cap_wx, (sn_s16)(w->pb_cap_wy + 8), OBJ_SPR_CAPSULE_OPEN, 0u);
            if (!p->hurt_air) {
                if (coll_player_platform(p, w->pb_cap_wx, w->pb_cap_wy, -18, -24, 18, 8) & 1u) p->on_platform = 2u;
            }
        }
    }

    if (w->pb_cap_walk != 0u) {
        if (w->pb_cap_walk == 1u) {
            /* Task_8017334: walk Sonic to screenX > 200 (if > 120) or < 40 (if <= 120) */
            sn_s16 sx = (sn_s16)((sn_s16)(p->qWorldX >> 8) - p->cam.x);
            p->cutscene_lock = 1u;
            if (sx > 120) {
                p->facing_left = 0u;
                if (!p->in_air) {
                    p->qSpeedGround = SN_Q(2);
                } else {
                    p->qSpeedAirX = SN_Q(2);
                }
                if (sx > 200) {
                    p->qSpeedGround = 0;
                    p->qSpeedAirX = 0;
                    p->facing_left = 1u;
                    w->pb_cap_walk = 2u;
                    w->pb_cap_timer = 0u;
                }
            } else {
                p->facing_left = 1u;
                if (!p->in_air) {
                    p->qSpeedGround = -SN_Q(2);
                } else {
                    p->qSpeedAirX = -SN_Q(2);
                }
                if (sx < 40) {
                    p->qSpeedGround = 0;
                    p->qSpeedAirX = 0;
                    p->facing_left = 1u;
                    w->pb_cap_walk = 2u;
                    w->pb_cap_timer = 0u;
                }
            }
        } else if (w->pb_cap_walk == 2u) {
            /* Task_8017400: brief settle then enter full victory pose before results */
            p->qSpeedGround = 0;
            p->qSpeedAirX = 0;
            w->pb_cap_timer++;
            if (w->pb_cap_timer > 8u) {
                p->act_cleared = 1u;
                p->idle_timer = 0u;
                w->pb_cap_walk = 0u;
            }
        }
    }
}

/* Compact fast-path for cached empty IA windows (Z1-Z6 boss arenas) and cached Z7 thin-platform
 * windows (Z7-X1 boss arena): bypasses the large 100-byte stack frame of step_interactables(). */
static void step_ia_fast_cached(SnEntityWorld *w, SnPlayerState *p) {
    sn_u8 stood_on_any = 0u;

    if (w->anim_ia_timer > 0u) w->anim_ia_timer--;
    if (w->goal_spin_timer > 0u) w->goal_spin_timer--;
    if (p->on_platform != 1u) {
        w->fall_block_stood = 0xFFFFu;
    }
    w->steam_tick++;
    if (w->steam_tick >= 160u) {
        w->steam_tick = 0u;
    }
    if (w->ride_cooldown > 0u) {
        w->ride_cooldown--;
    }
    if (p->ia_override != 0u) p->ia_override = 0u;
    if (p->hanging != 0u) p->hanging = 0u;

    if (s_ia_win_cnt > 0u) {
        const SnActDesc *act = w->act;
        const sn_u16 *ia_x = act->ia_x;
        const sn_u16 *ia_y = act->ia_y;
        sn_s16 px = (sn_s16)(p->qWorldX >> 8);
        sn_s16 py = (sn_s16)(p->qWorldY >> 8);
        sn_u8  wi;
        for (wi = 0u; wi < s_ia_win_cnt; ++wi) {
            sn_u16 idx = s_ia_win_ids[wi];
            sn_s16 ix = (sn_s16)ia_x[idx];
            sn_s16 iy = (sn_s16)ia_y[idx];
            if (!s_draw_cull_active ||
                ((sn_u16)(ix - (sn_s16)(s_draw_min_x + 12)) <= 191u &&
                 (sn_u16)(iy - s_draw_min_y) <= 176u)) {
                if (w->draw_count < SN_MAX_DRAW_OBJS) {
                    SnDrawObj *d = &w->draw_objs[w->draw_count++];
                    d->x = ix;
                    d->y = iy;
                    d->spr_id = OBJ_SPR_PLATFORM;
                    d->hflip = 0u;
                }
            }
            if (p->on_platform == 1u && w->fall_block_stood == idx) {
                sn_s32 pqy_p = p->qWorldY;
                pqy_p += SN_Q(1);
                p->qWorldY = pqy_p;
            }
            if (w->fall_block_stood == idx ||
                (p->qSpeedAirY >= 0 && p->dead_timer == 0u && !p->ia_override &&
                 px >= (sn_s16)(ix - 39) && px <= (sn_s16)(ix + 39) &&
                 py >= (sn_s16)(iy - 23) && py <= (sn_s16)(iy + 10))) {
                if (coll_player_crumbling_hb(w, p, idx, ix, iy, -24, -7, 24, -5) & 1u) {
                    stood_on_any = 1u;
                }
            }
        }
    }

    if (p->on_platform == 1u && !stood_on_any && !p->ia_override) {
        p->on_platform = 0u;
        p->in_air = 1u;
    }
    w->prev_px_q = p->qWorldX;
    w->prev_py_q = p->qWorldY;
}

/* SA1 half_pipe.c sub_804D4A0 (verified bit-exact against half_pipe__sub_804D4A0.inc).
 * Uses pure 16-bit arithmetic (0/672 theta diffs vs __divsi3, zero 32-bit div/mul on TLCS-900). */
static void halfpipe_apply_curve(SnEntityWorld *w, sn_s16 param0, SnPlayerState *p) {
    sn_s16 r6;
    sn_s32 cur_y;
    sn_s32 off_q;
    sn_s32 target_y;
    sn_s32 delta_y;

    r6 = 0;
    if (param0 >= 0 && param0 < 672) {
        sn_s16 abs_vx;
        sn_s16 s_ang;
        sn_s16 r6_spd;
        sn_u16 theta;
        sn_s16 r1;
        sn_s32 r0_tmp;
        sn_s16 r0;

        abs_vx = (p->qSpeedAirX < 0) ? (sn_s16)(-p->qSpeedAirX) : p->qSpeedAirX;
        s_ang = (sn_s16)((abs_vx - 0x0240) >> 2);
        if (s_ang < 0) {
            s_ang = 0;
        } else if (s_ang > 256) {
            s_ang = 256;
        }
        r6_spd = (sn_s16)(SN_SIN(s_ang) >> 6);
        if (r6_spd > 256) {
            r6_spd = 256;
        }
        if (param0 < 336) {
            sn_u16 p0u = (sn_u16)param0;
            theta = (sn_u16)((p0u << 5) / 21u);
        } else {
            sn_u16 d = (sn_u16)(672u - (sn_u16)param0);
            theta = (sn_u16)((1024u - (((d << 5) + 20u) / 21u)) & 1023u);
        }
        r1 = (sn_s16)(-SN_COS(theta));
        r0_tmp = (sn_s32)r1;
        r0_tmp += ((sn_s32)r1 << 1);
        r0_tmp = (r0_tmp >> 2);
        r0_tmp += 0x3000L;
        r0 = (sn_s16)r0_tmp;
        r6 = SN_MUL_S16_SHR8(r6_spd, r0);
    }

    if (!p->rolling && !p->hurt_air) {
        if (r6 < 0x0800) {
            p->halfpipe_stage = 0u;
        } else if (r6 < 0x1800) {
            p->halfpipe_stage = 1u;
        } else if (r6 < 0x3000) {
            p->halfpipe_stage = 2u;
        } else {
            p->halfpipe_stage = 3u;
        }
    }

    p->in_air = 0u;
    p->qSpeedAirY = 0;

    cur_y = p->qWorldY;
    off_q = SN_Q((sn_s32)p->off_y);
    target_y = w->halfpipe_qoff_y;
    target_y -= (sn_s32)r6;
    target_y -= off_q;
    delta_y = target_y - cur_y;
    if (delta_y < -0x0600L) {
        delta_y = -0x0600L;
    } else if (delta_y > 0x0600L) {
        delta_y = 0x0600L;
    }
    cur_y += delta_y;
    p->qWorldY = cur_y;
}

static void step_active_halfpipe(SnEntityWorld *w, SnPlayerState *p) {
    sn_s16 px;
    sn_s16 cam_x;
    sn_s16 cam_y;
    sn_u8  jmask;

    if (w->halfpipe_active == 0u) {
        return;
    }
    if (p->halfpipe_mode == 0u) {
        w->halfpipe_active = 0u;
        p->halfpipe_stage = 0u;
        return;
    }

    cam_x = p->cam.x;
    cam_y = p->cam.y;
    if (w->halfpipe_active == 1u) {
        if (w->halfpipe_wx > (sn_s16)(cam_x + SN_VIRT_W + 128) ||
            w->halfpipe_wx < (sn_s16)(cam_x - 800) ||
            w->halfpipe_wy > (sn_s16)(cam_y + SN_VIRT_H + 128) ||
            w->halfpipe_wy < (sn_s16)(cam_y - 128)) {
            p->halfpipe_mode = 0u;
            p->halfpipe_stage = 0u;
            w->halfpipe_active = 0u;
            return;
        }
    } else {
        if (w->halfpipe_wx > (sn_s16)(cam_x + SN_VIRT_W + 800) ||
            w->halfpipe_wx < (sn_s16)(cam_x - 128) ||
            w->halfpipe_wy > (sn_s16)(cam_y + SN_VIRT_H + 128) ||
            w->halfpipe_wy < (sn_s16)(cam_y - 128)) {
            p->halfpipe_mode = 0u;
            p->halfpipe_stage = 0u;
            w->halfpipe_active = 0u;
            return;
        }
    }

    px = (sn_s16)(p->qWorldX >> 8);
    jmask = p->control_swap ? SN_IN_A : SN_IN_B;

    if (w->halfpipe_active == 1u) {
        if (px >= w->halfpipe_ref_x) {
            sn_s16 qs;
            if (p->dead_timer > 0u) {
                return;
            }
            qs = (sn_s16)(p->qSpeedAirX + 0x0240 - 1);
            if ((qs >= 0 && qs < 0x047F) || ((p->last_pad_pressed & jmask) != 0u)) {
                p->halfpipe_mode = 0u;
                p->halfpipe_stage = 0u;
                w->halfpipe_active = 0u;
            } else if (p->qSpeedAirX >= 0x0240) {
                sn_s16 p0 = (sn_s16)(px - w->halfpipe_ref_x);
                halfpipe_apply_curve(w, p0, p);
            }
        }
    } else {
        if (px < w->halfpipe_ref_x) {
            sn_s16 qs;
            if (p->dead_timer > 0u) {
                return;
            }
            qs = (sn_s16)(p->qSpeedAirX + 0x0240 - 1);
            if ((qs >= 0 && qs < 0x047F) || ((p->last_pad_pressed & jmask) != 0u)) {
                p->halfpipe_mode = 0u;
                p->halfpipe_stage = 0u;
                w->halfpipe_active = 0u;
            } else if (p->qSpeedAirX <= -0x0240) {
                sn_s16 p0 = (sn_s16)((px - w->halfpipe_ref_x) + 672);
                halfpipe_apply_curve(w, p0, p);
            }
        }
    }
}

void sn_entities_step(SnEntityWorld *w, SnPlayerState *p, SnTerrainCtx *tctx, sn_u8 anim_tick) {
    const SnActDesc *act = w->act;
    if (!act || p->dead_timer > 0u) {
        if (w->ride_kind != 0u) {
            w->ride_kind = 0u;
            p->ia_override = 0u;
            p->hanging = 0u;
        }
        return;
    }
    w->moving_spring_active = 0u;
    if (w->halfpipe_active != 0u) {
        step_active_halfpipe(w, p);
    }
    /* SA1 EntitiesManager 0x2000 execution order: Interactables -> Itemboxes -> Enemies,
     * while promoting badnik draws ahead of stage props for NGPC 64-sprite OAM priority. */
    {
        sn_u8 pre_en_draws;
        if (w->ride_kind == 0u && w->plat_active == 0u && w->stone_state == 0u &&
            w->wheel_ia_idx == 0xFFFFu && w->boulder_ia_idx == 0xFFFFu &&
            w->halfpipe_active == 0u &&
            w->prev_pos_valid != 0u && s_ia_win_valid != 0u &&
            s_ia_win_act == act && s_ia_win_cx == p->cam_x &&
            p->cam_y >= s_ia_win_cy_lo && p->cam_y <= s_ia_win_cy_hi &&
            (s_ia_win_cnt == 0u || s_ia_win_z7_thin != 0u)) {
            step_ia_fast_cached(w, p);
        } else {
            step_interactables(w, p, tctx, anim_tick);
        }
        if (act->item_count > 0u &&
            !(s_item_empty_valid == 2u && s_item_empty_act == act &&
              p->cam_x >= s_item_empty_cx_lo && p->cam_x <= s_item_empty_cx_hi)) {
            step_itemboxes(w, p, anim_tick);
        }
        if (w->moving_spring_active != 0u) {
            /* SA1 moving_spring.c:254-260 clears MOVESTATE_20 when active IA 81 is not pushed */
            p->pushing = 0u;
        }
        if (w->enemy_active > 0u ||
            (act->enemy_count > 0u &&
             !(s_en_empty_valid == 2u && s_en_empty_act == act &&
               p->cam_x >= s_en_empty_cx_lo && p->cam_x <= s_en_empty_cx_hi))) {
            pre_en_draws = w->draw_count;
            step_enemies(w, p, tctx, anim_tick);
            if (w->draw_count > pre_en_draws) {
                sn_entities_promote_draws(w, pre_en_draws);
            }
        }
    }
    if (w->proj_active != 0u) {
        step_enemy_projs(w, p, tctx);
    }
    if (w->scatter_active != 0u) {
        step_scatter_rings(w, p, tctx, anim_tick);
    }
    if (w->part_active != 0u || p->shield != SN_SHIELD_NONE ||
        p->attack_kind == SN_ATK_INSTASHIELD || p->attack_kind == SN_ATK_AIRDASH ||
        p->invinc_timer > 0u || p->spindashing || p->grinding) {
        step_particles_and_shield(w, p);
    }
    if (w->pb_egg_state != 0u || w->pb_cap_state != 0u || w->pb_cap_walk != 0u) {
        step_post_boss(w, p, tctx);
    }
    w->stage_time++;
    w->sega_tick++;
    if (w->sega_tick >= 6000u) {
        w->sega_tick = 0u;
    }
    w->boulder_tick++;
    if (w->boulder_tick >= 120u) {
        w->boulder_tick = 0u;
    }
}

/* SA1 egg_rocket_transitions.c (priority 0x4000, runs post-player) */
static void spawn_erz_debris_burst(SnEntityWorld *w, SnPlayerState *p) {
    sn_u8 di;
    sn_s16 cx = p->cam.x;
    sn_s16 cy = (sn_s16)(p->cam.y - 32);
    /* 6 NutsAndBolts x 3 PSEUDO_RANDOM_32() = 18 PRNG advances to stay synced with ScreenShake */
    for (di = 0u; di < 6u; ++di) {
        sn_u32 r0 = sn_player_pseudo_random(p);
        sn_u32 r1 = sn_player_pseudo_random(p);
        sn_u32 r2 = sn_player_pseudo_random(p);
        (void)r0;
        (void)r2;
        if (di < 2u) {
            sn_s16 dx = (sn_s16)(cx + (sn_s16)(r1 & 0xFFUL));
            sn_entities_spawn_particle(w, dx, (sn_s16)(cy + 40), OBJ_SPR_Z6_DEBRIS, 20u);
        }
    }
}

static void step_erz_transitions(SnEntityWorld *w, SnPlayerState *p) {
    if (w->erz_state == 0u) {
        return;
    }
    if (w->erz_state == 1u) {
        /* Task_80298C0: wait 60 frames, then start 300f random vertical shake */
        if (w->erz_timer > 0u) {
            w->erz_timer--;
        }
        if (w->erz_timer == 0u) {
            w->erz_timer = 300u;
            w->erz_state = 2u;
            sn_player_start_shake(p, 0x800, 8, 16, 300, (sn_u8)(SN_SHAKE_VERT | SN_SHAKE_RANDOM));
        }
        return;
    }
    if (w->erz_state == 2u) {
        /* Task_80297E8: 300f launch rumble, then start 5:00 reverse timer & unlock player */
        if ((w->erz_timer & 0x0Fu) == 0u) {
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
        }
        if (w->erz_timer > 0u) {
            w->erz_timer--;
        }
        if (w->erz_timer == 0u) {
            p->stage_flags |= SN_STG_TIMER_REVERSED;
            p->timer_secs = 300u;
            p->timer_sub = 0u;
            p->cutscene_lock = 0u;
            w->erz_state = 0u;
        }
        return;
    }
    if (w->erz_state == 3u) {
        /* Task_8028CE4: pan camera shift_y down to split line, spawn debris + 10f shake */
        p->cam.shift_y++;
        if (p->cam.shift_y >= (sn_s16)(w->erz_sep_y - p->cam.y + SN_VIRT_CENTER_Y)) {
            spawn_erz_debris_burst(w, p);
            sn_player_start_shake(p, 0x800, 8, 16, 10, SN_SHAKE_VERT);
            sn_sfx_play(SN_SFX_BOSS_SLAM);
            w->erz_state = 4u;
        }
        return;
    }
    if (w->erz_state == 4u) {
        /* Task_8028F20: advance split q6 += 8/256, q8 += 16/256 until q6 >= 4.0 */
        w->erz_q6 = (sn_u16)(w->erz_q6 + 8u);
        w->erz_q8 = (sn_u16)(w->erz_q8 + 16u);
        if (w->erz_q6 >= 0x0400u && (p->boss_index == 2u || (((sn_u16)(0u - (sn_u16)(w->stage_time << 1)) & 0x1FFu) == 0x102u))) {
            w->erz_state = 5u;
            w->erz_timer = 0u;
            /* SA1 tail-calls Task_8029070 on the same frame */
        } else {
            return;
        }
    }
    if (w->erz_state == 5u) {
        /* Task_8029070: hold 41 frames, then start infinite H+V random shake & drop lower stage */
        w->erz_q6 = (sn_u16)(w->erz_q6 + 8u);
        w->erz_q8 = (sn_u16)(w->erz_q8 + 16u);
        if (w->erz_timer++ > 40u) {
            w->erz_state = 6u;
            w->erz_timer = 0u;
            sn_player_start_shake(p, 0x800, 8, 16, -1, (sn_u8)(SN_SHAKE_HORIZ | SN_SHAKE_VERT | SN_SHAKE_RANDOM));
            /* SA1 tail-calls Task_8029194 on the same frame */
        } else {
            return;
        }
    }
    if (w->erz_state == 6u) {
        /* Task_8029194: drop lower stage at Q(2)/f until off-screen */
        sn_s16 r7;
        w->erz_q8 = (sn_u16)(w->erz_q8 + 0x0200u);
        w->erz_q6 = (sn_u16)(w->erz_q6 + 0x0100u);
        if ((w->erz_timer++ & 0x0Fu) == 0u) {
            spawn_erz_debris_burst(w, p);
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
        }
        r7 = (sn_s16)(w->erz_sep_y + (sn_s16)(w->erz_q8 >> 8) - p->cam.y);
        if (r7 > SN_VIRT_H) {
            w->erz_state = 7u;
            /* SA1 tail-calls Task_80294A8 on the same frame */
        } else {
            return;
        }
    }
    if (w->erz_state == 7u) {
        /* Task_80294A8: pan shift_y back up until cam.y <= sep_y - 160, then reset 5:00 timer & unlock */
        p->cam.shift_y--;
        if ((w->erz_timer++ & 0x0Fu) == 0u) {
            spawn_erz_debris_burst(w, p);
            sn_sfx_play(SN_SFX_BOSS_EXPLODE);
        }
        if (p->cam.y <= (sn_s16)(w->erz_sep_y - SN_VIRT_H)) {
            p->cam.shift_y = 0;
            if (p->boss_index > 1u) {
                p->cam.max_y = 5568; /* 58 * 96 */
                p->stage_flags &= (sn_u16)(~SN_STG_ACT_START);
                p->stage_flags |= SN_STG_TIMER_REVERSED;
                p->timer_secs = 300u;
                p->timer_sub = 0u;
            }
            if (p->boss_index > 2u) {
                p->cam.max_y = 3264; /* 34 * 96 */
                p->stage_flags &= (sn_u16)(~SN_STG_ACT_START);
                p->stage_flags |= SN_STG_TIMER_REVERSED;
                p->timer_secs = 300u;
                p->timer_sub = 0u;
            }
            p->cutscene_lock = 0u;
            w->erz_state = 0u;
        }
    }
}

/* Post-player entity hook for SA1 priority 0x4000 (ERZ launch/sep) & 0x8000 (Z5/Z6 IA 83 Hang Bar) */
void sn_entities_step_post_player(SnEntityWorld *w, SnPlayerState *p) {
    const SnActDesc *act = w->act;
    sn_u8 jump_mask;
    sn_u8 pad_held;
    sn_u8 pad_pressed;
    sn_s16 px;
    sn_s16 py;

    if (!act || p->dead_timer > 0u) {
        return;
    }
    if (act->act_index == SN_ACT_Z6_1 && w->erz_state != 0u) {
        step_erz_transitions(w, p);
    }
    /* SA1 player.c gCamera.minX..maxX arena wall clamp for Zone 7 boss chambers */
    if (act->zone_id == SN_ZONE_Z7 && act->coll_map) {
        sn_s32 prev_qx = p->qWorldX - (sn_s32)p->qSpeedAirX;
        sn_s32 cam_min = SN_Q((sn_s32)p->cam.min_x);
        sn_s32 cam_max = SN_Q((sn_s32)p->cam.max_x);
        if (p->cam.min_x > 0 && prev_qx < cam_min) {
            p->qWorldX = cam_min;
            p->qSpeedAirX = 0;
            p->qSpeedGround = 0;
        } else if (p->cam.max_x < (sn_s16)act->coll_map->px_width && prev_qx >= cam_max) {
            sn_s32 clamped = cam_max - 1L;
            p->qWorldX = clamped;
            p->qSpeedAirX = 0;
            p->qSpeedGround = 0;
        }
        return;
    }
    /* Only AIZ Act 2 and Z6 Act 1 (ERZ) contain IA 83 Hang Bars */
    if (act->act_index != SN_ACT_AIZ_2 && act->act_index != SN_ACT_Z6_1) {
        return;
    }
    jump_mask = p->control_swap ? SN_IN_A : SN_IN_B;
    pad_held = p->last_pad_held;
    pad_pressed = p->last_pad_pressed;

    if (w->ride_kind == 17u) {
        sn_s32 qx;
        if (p->hurt_air) {
            w->ride_kind = 0u;
            w->ride_ia_idx = 0xFFFFu;
            p->ia_override = 0u;
            return;
        }
        qx = w->ride_qvel;
        if (pad_held & SN_IN_RIGHT) {
            p->facing_left = 0u;
            qx = qx + 512L;
            p->anim_frame = ((qx >> 11) & 1L) ? SN_FRAME_HANG1 : SN_FRAME_HANG0;
        } else if (pad_held & SN_IN_LEFT) {
            p->facing_left = 1u;
            qx = qx - 512L;
            p->anim_frame = ((qx >> 11) & 1L) ? SN_FRAME_HANG1 : SN_FRAME_HANG0;
        } else {
            p->anim_frame = SN_FRAME_HANG0;
        }
        p->qWorldX = qx;
        p->qWorldY = SN_Q(w->ride_oy + 16);
        w->ride_qvel = qx;
        px = (sn_s16)(qx >> 8);
        p->ia_override = 1u;
        p->in_air = 0u;
        p->hanging = 0u;

        if ((pad_pressed & jump_mask) || px < w->ride_ox || px > w->ride_tx) {
            w->ride_kind = 0u;
            w->ride_ia_idx = 0xFFFFu;
            p->ia_override = 0u;
            p->rolling = 1u;
            p->in_air = 1u;
            p->jumping = 0u;
            p->hanging = 0u;
            p->anim_frame = SN_FRAME_SPIN0;
            p->qSpeedAirY = 0;
            p->qWorldY = SN_Q(w->ride_oy + 22);
            if (pad_held & SN_IN_RIGHT) {
                p->qSpeedGround = 0x0200;
                p->qSpeedAirX = 0x0200;
            } else if (pad_held & SN_IN_LEFT) {
                p->facing_left = 1u;
                p->qSpeedGround = -0x0200;
                p->qSpeedAirX = -0x0200;
            } else {
                p->qSpeedGround = 0;
                p->qSpeedAirX = 0;
            }
        }
    } else if (w->ride_kind == 0u && !p->hurt_air && p->qSpeedAirY > 0) {
        sn_u16 idx;
        sn_s16 max_x_w;
        px = (sn_s16)(p->qWorldX >> 8);
        py = (sn_s16)(p->qWorldY >> 8);
        {
            sn_s16 hpad = (act->zone_id == SN_ZONE_Z6) ? 640 : 288;
            max_x_w = (sn_s16)(px + hpad);
            idx = bsearch_x(act->ia_x, act->ia_count, (sn_s16)(px - hpad));
        }
        while (idx < act->ia_count) {
            sn_s16 ix = (sn_s16)act->ia_x[idx];
            if (ix > max_x_w) {
                break;
            }
            if (act->ia_type[idx] == SN_IA_HANG_BAR) {
                sn_s16 iy = (sn_s16)act->ia_y[idx];
                sn_s16 bl = (sn_s16)(ix + (sn_s16)act->ia_d0[idx] * 8);
                sn_s16 br = (sn_s16)(bl + (sn_s16)act->ia_d2[idx] * 8);
                sn_s16 bt = (sn_s16)(iy + (sn_s16)act->ia_d1[idx] * 8);
                sn_s16 bb = (sn_s16)(bt + (sn_s16)act->ia_d3[idx] * 8);
                if (px >= bl && px <= br && py >= bt && py <= bb) {
                    p->rotation = 0u;
                    p->ground_mode = 0u;
                    p->ia_override = 1u;
                    p->in_air = 0u;
                    p->hanging = 0u;
                    p->rolling = 0u;
                    p->jumping = 0u;
                    p->on_platform = 0u;
                    if (pad_held & SN_IN_RIGHT) {
                        p->facing_left = 0u;
                    } else if (pad_held & SN_IN_LEFT) {
                        p->facing_left = 1u;
                    }
                    p->qWorldY = SN_Q(iy + 18);
                    p->anim_frame = SN_FRAME_HANG0;
                    w->ride_kind = 17u;
                    w->ride_ia_idx = idx;
                    w->ride_ox = bl;
                    w->ride_tx = br;
                    w->ride_oy = iy;
                    w->ride_qvel = p->qWorldX;
                    set_shift_offsets(p, 6, 14);
                    break;
                }
            }
            idx++;
        }
    }
}
