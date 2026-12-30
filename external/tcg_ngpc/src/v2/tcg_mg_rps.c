/*
 * tcg_mg_rps.c - Lifted EU Rock-Paper-Scissors minigame routines
 * (0x0200A5D0-0x0200BA36).
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#include "tcg_mg_rps.h"
#include "tcg_rng.h"

/* Verbatim EU enemy card (pal, tile) table (EU 0x02012064) */
static const u8 k_eu_rps_enemy_card[3][2] = {
    { 1u, 111u },
    { 1u, 127u },
    { 2u, 143u }
};

/* Verbatim EU player card (pal, tile) table (EU 0x020120A0) */
static const u8 k_eu_rps_player_card[3][2] = {
    { 5u, 191u },
    { 5u, 207u },
    { 3u, 223u }
};

/* Verbatim EU circular collision half-width table (EU 0x02012070, 47 entries) */
static const s8 k_eu_rps_hit_half_w[47] = {
    12, 13, 14, 14, 15, 15, 16, 16,
    17, 17, 18, 18, 19, 19, 20, 20,
    21, 21, 22, 22, 23, 23, 24, 24,
    24, 24, 24, 24, 24, 24, 24, 24,
    24, 24, 24, 24, 24, 24, 24, 24,
    24, 24, 24, 24, 24, 24, 23
};

/* @va 0x0200A5D0 @status AB_PASS */
void tcg_v2_rps_chao_init(TcgMgState *mg, u16 *oam)
{
    TcgRpsState *r = &mg->u.rps;

    r->chao_x = 0x50;
    r->chao_timer = 0x3C;
    r->chao_state = 2;
    tcg_v2_mg_chao_set_oam_base(mg, 0l);
    tcg_v2_mg_chao_set_ball_tile(mg, 0x6Cl, oam);
    tcg_v2_mg_chao_set_body_tile(mg, 0l, oam);
    tcg_v2_mg_chao_set_flip(mg, 0l, oam);
    tcg_v2_mg_chao_set_pos(mg, 0x50l, 0x2Fl, oam);
}

/* @va 0x0200A614 @status AB_PASS */
void tcg_v2_rps_chao_update(TcgMgState *mg, u32 *rng_state, u16 *oam)
{
    TcgRpsState *r = &mg->u.rps;

    if ((s32)r->chao_state == 0l || (s32)r->chao_state == 1l) {
        s32 anim;
        s32 tile;
        if ((s32)r->chao_state == 0l) {
            r->chao_x = (s16)(r->chao_x - 1);
        } else {
            r->chao_x = (s16)(r->chao_x + 1);
        }
        tcg_v2_mg_chao_set_pos(mg, (s32)r->chao_x, 0x2Fl, oam);
        anim = ((s32)r->chao_timer >> 3) & 3l;
        if (anim == 1l) {
            tile = 0x3Fl;
        } else if (anim == 3l) {
            tile = 0x48l;
        } else {
            tile = 0x36l;
        }
        tcg_v2_mg_chao_set_body_tile(mg, tile, oam);
    }

    r->chao_timer = (s16)(r->chao_timer - 1);
    if (r->chao_timer != 0) {
        return;
    }

    r->chao_state = (s8)((s32)(s16)tcg_v2_rng_next(rng_state) / 0x1556l);
    switch ((s32)r->chao_state) {
    case 0:
    case 1: {
        s32 dst;
        do {
            dst = ((s32)(s16)tcg_v2_rng_next(rng_state) / 0x1C8l) + 0x2Cl;
        } while (dst == (s32)r->chao_x);
        if (dst < (s32)r->chao_x) {
            r->chao_state = 0;
            r->chao_timer = (s16)((s32)r->chao_x - dst);
            tcg_v2_mg_chao_set_flip(mg, 0l, oam);
        } else {
            r->chao_state = 1;
            r->chao_timer = (s16)(dst - (s32)r->chao_x);
            tcg_v2_mg_chao_set_flip(mg, 1l, oam);
        }
        break;
    }
    case 2:
        tcg_v2_mg_chao_set_body_tile(mg, 0l, oam);
        r->chao_timer = (s16)(((s32)(s16)tcg_v2_rng_next(rng_state) / 0xB6l) + 0x3Cl);
        break;
    case 3:
        tcg_v2_mg_chao_set_body_tile(mg, 0x1Bl, oam);
        r->chao_timer = (s16)(((s32)(s16)tcg_v2_rng_next(rng_state) / 0xB6l) + 0x3Cl);
        break;
    case 4:
        tcg_v2_mg_chao_set_body_tile(mg, 0x36l, oam);
        r->chao_timer = (s16)(((s32)(s16)tcg_v2_rng_next(rng_state) / 0xB6l) + 0x3Cl);
        break;
    case 5:
        tcg_v2_mg_chao_set_flip(mg, 1l, oam);
        tcg_v2_mg_chao_set_body_tile(mg, 0x36l, oam);
        r->chao_timer = (s16)(((s32)(s16)tcg_v2_rng_next(rng_state) / 0xB6l) + 0x3Cl);
        break;
    default:
        break;
    }
    tcg_v2_mg_chao_set_pos(mg, (s32)r->chao_x, 0x2Fl, oam);
}

/* @va 0x0200A78C @status AB_PASS */
void tcg_v2_rps_set_light_palette(s32 row, s32 pal, u8 *vram)
{
    u16 pal_bits;
    u32 r;
    u32 c;

    if (vram == 0) {
        return;
    }
    pal_bits = (u16)(((u32)pal) << 12);
    for (r = 0ul; r < 5ul; ++r) {
        u32 row_off = 0xD82Eul + (((u32)row + r) << 6);
        for (c = 0ul; c < 6ul; ++c) {
            u16 v = tcg_v2_mg_vram_read16(vram, row_off + (c << 1));
            tcg_v2_mg_vram_write16(vram, row_off + (c << 1), (u16)((v & 0x0FFFu) | pal_bits));
        }
    }
}

/* @va 0x0200A7CC @status AB_PASS */
void tcg_v2_rps_light_update(TcgRpsLight *light, u8 *vram)
{
    s32 on = 0l;

    light->counter = (s8)(light->counter + 1);
    if ((s32)light->counter >= (s32)light->period) {
        light->counter = 0;
    }
    if ((s32)light->counter >= (s32)light->duty) {
        on = 1l;
    }
    if ((s32)light->state != on) {
        light->state = (s8)on;
        tcg_v2_rps_set_light_palette((s32)light->row, (on != 0l) ? 8l : 1l, vram);
    }
}

/* @va 0x0200A814 @status AB_PASS */
void tcg_v2_rps_timer_render(const TcgMgState *mg, u8 *vram)
{
    const TcgRpsState *r = &mg->u.rps;
    s32 frame = (s32)r->timer_frame;
    s32 sec = (s32)r->timer_sec;
    s32 ones;
    s32 tens;
    s32 tens_scroll;

    if (frame > 11l) {
        frame = 0l;
        sec += 1l;
    }
    ones = sec % 10l;
    tens = sec / 10l;
    tens_scroll = (ones == 9l) ? frame : 0l;
    tcg_v2_mg_draw_drum_digit(0x9El, tens, tens_scroll, vram);
    tcg_v2_mg_draw_drum_digit(0x9Cl, ones, frame, vram);
}

/* @va 0x0200A864 @status AB_PASS */
void tcg_v2_rps_timer_noop(void)
{
}

/* @va 0x0200A868 @status AB_PASS */
void tcg_v2_rps_timer_set(TcgMgState *mg, s32 secs, u8 *vram)
{
    mg->u.rps.timer_sec = (s8)secs;
    mg->u.rps.timer_frame = 0;
    tcg_v2_rps_timer_render(mg, vram);
}

/* @va 0x0200A884 @status AB_PASS */
void tcg_v2_rps_timer_add(TcgMgState *mg, s32 delta, u8 *vram)
{
    TcgRpsState *r = &mg->u.rps;
    s32 ns = (s32)r->timer_sec + delta;

    if (ns > 98l) {
        ns = 99l;
        r->timer_frame = 0;
    }
    r->timer_sec = (s8)ns;
    tcg_v2_rps_timer_render(mg, vram);
}

/* @va 0x0200A8AC @status AB_PASS */
s32 tcg_v2_rps_timer_tick(TcgMgState *mg, u8 *vram)
{
    TcgRpsState *r = &mg->u.rps;
    s32 expired = 0l;

    r->timer_frame = (s8)(r->timer_frame - 1);
    if ((s32)r->timer_frame < 0l) {
        r->timer_frame = 59;
        r->timer_sec = (s8)(r->timer_sec - 1);
        if ((s32)r->timer_sec < 0l) {
            r->timer_frame = 0;
            r->timer_sec = 0;
            expired = 1l;
        }
    }
    tcg_v2_rps_timer_render(mg, vram);
    return expired;
}

/* @va 0x0200A8EC @status AB_PASS */
void tcg_v2_rps_wave_spawn(
    TcgMgState *mg,
    u32 *rng_state,
    u16 *oam,
    u8 *vram
)
{
    TcgRpsState *r = &mg->u.rps;
    s32 i;

    r->wave = (s8)(r->wave + 1);
    r->enemies_alive = 10;
    r->enemies_active = 10;

    for (i = 0l; i < 10l; ++i) {
        TcgRpsEnemy *e = &r->enemies[i];
        s32 hand;

        e->state = 0;
        e->path_pos = (s16)(-(i << 5) - (s32)r->conveyor_speed);
        hand = (s32)(s16)tcg_v2_rng_next(rng_state) / 0x2AABl;
        e->hand = (s8)hand;

        if (oam != 0) {
            u32 slot = 9ul + (u32)i;
            u32 a2_idx = slot * 4ul + 2ul;
            u16 a2 = (u16)((oam[a2_idx] & 0x0C00u)
                   | (((u16)k_eu_rps_enemy_card[hand][0]) << 12)
                   | ((u16)k_eu_rps_enemy_card[hand][1]));
            a2 = (u16)((a2 & 0xF3FFu) | 0x0800u);
            oam[a2_idx] = a2;
            oam[slot * 4ul] = (u16)(oam[slot * 4ul] | 0x0200u);
        }
    }

    if ((s32)r->wave == 0l) {
        tcg_v2_rps_timer_set(mg, 30l, vram);
    } else {
        tcg_v2_rps_timer_add(mg, 10l, vram);
#ifdef TCG_NGPC_GAMEPLAY_EXT
        /* NGPC standalone wave partial refresh (docs/divergences.md Section 12):
         * restore lives to at least 3 and refresh any vanished/mid-flight cards
         * so every new wave begins with all 3 bottom cards ready. */
        if ((s32)r->lives_target < 3l) {
            r->lives_target = 3;
            r->lives_shown = 3;
            r->lives_scroll = 0;
            r->lives_delay = 0;
            tcg_v2_rps_lives_render(mg, vram);
        }
        {
            s32 col;
            for (col = 0l; col < 3l; ++col) {
                TcgRpsPlayerCard *c = &r->cards[col];
                if ((s32)c->state == 9l || (s32)c->state == 1l) {
                    s32 nh = (s32)(s16)tcg_v2_rng_next(rng_state) / 0x2AABl;
                    c->state = 0;
                    c->y = 0x74;
                    c->timer = 0;
                    c->hand = (s8)nh;
                    if (oam != 0) {
                        u32 slot = 5ul + (u32)col;
                        u32 a2_idx = slot * 4ul + 2ul;
                        u32 x_pos = 0x0Cul + ((u32)col << 6);
                        u32 w = (tcg_v2_mg_oam_read32(oam, slot) & 0xFE00FF00ul)
                              | (x_pos << 16)
                              | (u32)(s32)c->y;
                        tcg_v2_mg_oam_write32(oam, slot, w & 0xC1FFFCFFul);
                        oam[a2_idx] = (u16)((oam[a2_idx] & 0x0C00u)
                                    | (((u16)k_eu_rps_player_card[nh][0]) << 12)
                                    | ((u16)k_eu_rps_player_card[nh][1]));
                    }
                }
            }
        }
#endif
    }
}

/* @va 0x0200A9B4 @status AB_PASS */
void tcg_v2_rps_waves_init(
    TcgMgState *mg,
    u32 *rng_state,
    u16 *oam,
    u8 *vram
)
{
    mg->u.rps.wave = -1;
    mg->u.rps.conveyor_speed = 2;
    tcg_v2_rps_wave_spawn(mg, rng_state, oam, vram);
}

/* @va 0x0200A9D8 @status AB_PASS */
void tcg_v2_rps_enemies_update(
    TcgMgState *mg,
    u32 *rng_state,
    u16 *oam,
    u8 *vram
)
{
    TcgRpsState *r = &mg->u.rps;
    s32 i;

    for (i = 0l; i < 10l; ++i) {
        TcgRpsEnemy *e = &r->enemies[i];
        u32 slot = 9ul + (u32)i;
        s32 old_timer = (s32)e->timer;
        s32 st = (s32)e->state;

        e->timer = (s8)(old_timer + 1l);
        if (st == 2l) {
            if (old_timer == 0l && oam != 0) {
                u32 a2_idx = slot * 4ul + 2ul;
                oam[a2_idx] = (u16)((oam[a2_idx] & 0xF3FFu) | 0x0400u);
            }
            if (old_timer > 29l) {
                if (oam != 0) {
                    u32 a2_idx = slot * 4ul + 2ul;
                    oam[a2_idx] = (u16)((oam[a2_idx] & 0xF3FFu) | 0x0800u);
                    oam[slot * 4ul] = (u16)(oam[slot * 4ul] | 0x0200u);
                }
                e->state = 4;
                r->enemies_alive = (s8)(r->enemies_alive - 1);
                tcg_v2_mg_rings_add(mg, ((s32)r->wave / 2l) + 1l);
                m4aSongNumStart(0x18u);
            }
            if ((u32)((s32)e->x + 32l) <= 0x10Ful &&
                (s32)e->y >= -32l &&
                (s32)e->y <= 0x9Fl) {
                e->x = (s16)((s32)e->x + (s32)e->vx);
                e->y = (s16)((s32)e->y + (s32)e->vy);
                if (oam != 0) {
                    u32 w = (tcg_v2_mg_oam_read32(oam, slot) & 0xFE00FF00ul)
                          | (((u32)(s32)e->x & 0x1FFul) << 16)
                          | ((u32)(s32)e->y & 0xFFul);
                    tcg_v2_mg_oam_write32(oam, slot, w);
                }
            }
        } else if (st == 3l) {
            if (old_timer == 0l && oam != 0) {
                u32 a2_idx = slot * 4ul + 2ul;
                oam[a2_idx] = (u16)((oam[a2_idx] & 0xF3FFu) | 0x0400u);
            }
            if (old_timer > 29l) {
                if (oam != 0) {
                    u32 a2_idx = slot * 4ul + 2ul;
                    oam[a2_idx] = (u16)((oam[a2_idx] & 0xF3FFu) | 0x0800u);
                    oam[slot * 4ul] = (u16)(oam[slot * 4ul] | 0x0200u);
                }
                e->state = 4;
                r->enemies_alive = (s8)(r->enemies_alive - 1);
            }
            if ((old_timer & 7l) == 0l) {
                if (oam != 0) {
                    oam[slot * 4ul] = (u16)(oam[slot * 4ul] | 0x0200u);
                }
            } else if ((old_timer & 7l) == 3l) {
                if (oam != 0) {
                    tcg_v2_mg_oam_write32(oam, slot,
                        tcg_v2_mg_oam_read32(oam, slot) & 0xC1FFFCFFul);
                }
            }
        } else if (st != 4l) {
            s32 spd = (s32)r->conveyor_speed;
            if ((s32)e->path_pos < 0l && ((s32)e->path_pos + spd) >= 0l) {
                m4aSongNumStart(0x1Du);
                if (oam != 0) {
                    tcg_v2_mg_oam_write32(oam, slot,
                        tcg_v2_mg_oam_read32(oam, slot) & 0xC1FFFCFFul);
                }
            }
            e->path_pos = (s16)((s32)e->path_pos + spd);
            if ((s32)e->path_pos < 0l) {
                if (oam != 0) {
                    oam[slot * 4ul] = (u16)(oam[slot * 4ul] | 0x0200u);
                }
            } else {
                s32 p;
                s32 ex;
                s32 ey;
                if ((s32)e->path_pos > 392l) {
                    e->path_pos = (s16)((s32)e->path_pos - 392l);
                }
                p = (s32)e->path_pos;
                if (p <= 63l) {
                    ex = 10l;
                    ey = p + 8l;
                } else if (p <= 195l) {
                    ex = p - 54l;
                    ey = 72l;
                } else if (p <= 259l) {
                    ex = 142l;
                    ey = 268l - p;
                } else {
                    ex = 402l - p;
                    ey = 8l;
                }
                e->x = (s16)ex;
                e->y = (s16)ey;
                if (oam != 0) {
                    u32 w = (tcg_v2_mg_oam_read32(oam, slot) & 0xFE00FF00ul)
                          | (((u32)ex) << 16)
                          | ((u32)ey);
                    tcg_v2_mg_oam_write32(oam, slot, w);
                }
            }
        }
    }

    if ((s32)r->enemies_alive == 0l) {
        tcg_v2_rps_wave_spawn(mg, rng_state, oam, vram);
    }
    if ((s32)r->enemies_active <= 1l) {
        r->conveyor_speed = 4;
    } else {
        r->conveyor_speed = 2;
    }
}

/* @va 0x0200AC40 @status AB_PASS */
void tcg_v2_rps_lives_render(const TcgMgState *mg, u8 *vram)
{
    const TcgRpsState *r = &mg->u.rps;
    s32 digit = (s32)(s8)((s32)r->lives_shown % 10l);
    tcg_v2_mg_draw_drum_digit(0x98l, digit, (s32)r->lives_scroll, vram);
}

/* @va 0x0200AC70 @status AB_PASS */
void tcg_v2_rps_lives_tick(TcgMgState *mg, u8 *vram)
{
    TcgRpsState *r = &mg->u.rps;

    if ((s32)r->lives_shown == (s32)r->lives_target && (s32)r->lives_scroll == 0l) {
        return;
    }
    r->lives_delay = (s8)(r->lives_delay + 1);
    if ((s32)r->lives_delay == 2l) {
        r->lives_delay = 0;
        r->lives_scroll = (s8)(r->lives_scroll - 1);
        if ((s32)r->lives_scroll < 0l) {
            r->lives_scroll = 11;
            r->lives_shown = (s8)(r->lives_shown - 1);
        }
        tcg_v2_rps_lives_render(mg, vram);
    }
}

/* @va 0x0200ACD4 @status AB_PASS */
void tcg_v2_rps_player_cards_init(
    TcgMgState *mg,
    u32 *rng_state,
    u16 *oam,
    u8 *vram
)
{
    TcgRpsState *r = &mg->u.rps;
    s32 i;

    for (i = 0l; i < 3l; ++i) {
        TcgRpsPlayerCard *c = &r->cards[i];
        s32 hand;

        c->state = 0;
        c->y = 0x74;
        hand = (s32)(s16)tcg_v2_rng_next(rng_state) / 0x2AABl;
        c->hand = (s8)hand;

        if (oam != 0) {
            u32 slot = 5ul + (u32)i;
            u32 a2_idx = slot * 4ul + 2ul;
            u32 x_pos = 0x0Cul + ((u32)i << 6);
            u32 w = (tcg_v2_mg_oam_read32(oam, slot) & 0xFE00FF00ul)
                  | (x_pos << 16)
                  | (u32)(s32)c->y;
            tcg_v2_mg_oam_write32(oam, slot, w);
            oam[a2_idx] = (u16)((oam[a2_idx] & 0x0C00u)
                        | (((u16)k_eu_rps_player_card[hand][0]) << 12)
                        | ((u16)k_eu_rps_player_card[hand][1]));
            tcg_v2_mg_oam_write32(oam, slot, w & 0xC1FFFCFFul);

            oam[(u32)i * 16ul + 3ul] = 0x0100u;
            oam[(u32)i * 16ul + 7ul] = 0x0000u;
            oam[(u32)i * 16ul + 11ul] = 0x0000u;
            oam[(u32)i * 16ul + 15ul] = 0x0100u;
        }
    }

    r->lives_target = 5;
    r->lives_shown = 5;
    r->lives_scroll = 0;
    r->lives_delay = 0;
    tcg_v2_rps_lives_render(mg, vram);
}

/* ---- RPS Player Card State Helpers (keeps 0x0200ADB8 well under 4 KiB) ---- */

static void rps_card_resolve_hit(
    TcgRpsState *r,
    TcgRpsPlayerCard *c,
    TcgRpsEnemy *e,
    s32 dx,
    s32 dy,
    s32 cx
)
{
    s32 diff = ((s32)c->hand + 2l) - (s32)e->hand;

    if (diff == 1l || diff == 4l) {
        u16 ang = tcg_v2_mg_arctan2((s16)dx, (s16)dy);
        c->state = 2;
        e->state = 2;
        r->enemies_active = (s8)(r->enemies_active - 1);
        e->vx = (s8)((s32)tcg_v2_mg_cos_scaled((s32)(u32)ang, 0x4000l) / 2048l);
        e->vy = (s8)((s32)tcg_v2_mg_cos_scaled((s32)(u32)ang + 0xC000l, 0x4000l) / 2048l);
        m4aSongNumStart(12u);
    } else if (diff == 2l) {
        c->state = 2;
        e->state = 3;
        r->enemies_active = (s8)(r->enemies_active - 1);
        m4aSongNumStart(0x14u);
    } else {
        u16 ang = (u16)(tcg_v2_mg_arctan2((s16)dx, (s16)dy) ^ 0x8000u);
        c->state = 5;
        c->vx = (s8)((s32)tcg_v2_mg_cos_scaled((s32)(u32)ang, 0x4000l) / 2048l);
        c->vy = (s8)((s32)tcg_v2_mg_cos_scaled((s32)(u32)ang + 0xC000l, 0x4000l) / 2048l);
        c->x = (s16)cx;
        m4aSongNumStart(13u);
    }
    c->timer = 0;
    e->timer = 0;
}

static void rps_card_state1_launch(
    TcgRpsState *r,
    TcgRpsPlayerCard *c,
    s32 col,
    u16 *oam
)
{
    u32 slot = 5ul + (u32)col;
    s32 cx;
    s32 cy;
    s32 e_idx;

    c->y = (s16)(c->y - 4);
    if (oam != 0) {
        oam[slot * 4ul] = (u16)((oam[slot * 4ul] & 0xFF00u) | ((u16)c->y & 0x00FFu));
    }
    if ((s32)c->y < -32l) {
        r->lives_target = (s8)(r->lives_target - 1);
        if ((s32)r->lives_target > 2l) {
            c->state = 7;
        } else {
            c->state = 9;
            if (oam != 0) {
                oam[slot * 4ul] = (u16)(oam[slot * 4ul] | 0x0200u);
            }
        }
        c->timer = 0;
        return;
    }

    cx = (col << 6) + 12l;
    cy = (s32)c->y;
    for (e_idx = 0l; e_idx < 10l; ++e_idx) {
        TcgRpsEnemy *e = &r->enemies[e_idx];
        if ((s32)e->state == 0l && (s32)e->path_pos >= 0l) {
            s32 dy = (s32)e->y - cy;
            if ((u32)(dy + 25l) <= 46ul) {
                s32 hw = (s32)k_eu_rps_hit_half_w[dy + 25l];
                s32 dx = (s32)e->x - cx;
                if (dx >= -hw && dx < hw) {
                    rps_card_resolve_hit(r, c, e, dx, dy, cx);
                    break;
                }
            }
        }
    }
}

static void rps_card_state3_flip_back(
    TcgRpsPlayerCard *c,
    s32 col,
    s32 old_timer,
    u16 *oam
)
{
    u32 slot = 5ul + (u32)col;

    if (old_timer <= 9l) {
        if (oam != 0) {
            if (old_timer == 0l) {
                u32 w = (tcg_v2_mg_oam_read32(oam, slot) & 0xC1FFFCFFul)
                      | 0x00000100ul
                      | (((u32)col) << 25);
                tcg_v2_mg_oam_write32(oam, slot, w);
            }
            {
                s32 sc_idx = ((old_timer << 7) + 10l) / 20l;
                oam[(u32)col * 16ul + 3ul] = k_tcg_mg_flip_scale[sc_idx];
            }
        }
    } else if (old_timer <= 19l) {
        if (oam != 0) {
            if (old_timer == 10l) {
                u32 a2_idx = slot * 4ul + 2ul;
                oam[a2_idx] = (u16)((oam[a2_idx] & 0x0C00u) | 0x30AFu);
            }
            {
                s32 sc_idx = (((19l - old_timer) << 7) + 10l) / 20l;
                oam[(u32)col * 16ul + 3ul] = k_tcg_mg_flip_scale[sc_idx];
            }
        }
    } else {
        c->state = 4;
        c->timer = 0;
    }
}

static void rps_card_state4_or_7_slide(
    TcgRpsPlayerCard *c,
    s32 col,
    s32 old_timer,
    s32 is_return,
    u16 *oam
)
{
    u32 slot = 5ul + (u32)col;

    if (is_return != 0l && old_timer == 0l && oam != 0) {
        u32 a2_idx = slot * 4ul + 2ul;
        u32 w;
        oam[a2_idx] = (u16)((oam[a2_idx] & 0x0C00u) | 0x30AFu);
        w = (tcg_v2_mg_oam_read32(oam, slot) & 0xC1FFFCFFul)
          | 0x00000100ul
          | (((u32)col) << 25);
        tcg_v2_mg_oam_write32(oam, slot, w);
    }

    if (oam != 0) {
        s32 denom = (is_return != 0l)
            ? (((old_timer << 7) / 20l) + 0x80l)
            : (0x100l - ((old_timer << 7) / 20l));
        u16 sc = (u16)(0x10000l / denom);
        s32 dx_base = (col << 6) - 0xABl;
        s32 ox;
        s32 oy;
        u32 w;

        oam[(u32)col * 16ul + 3ul] = sc;
        oam[(u32)col * 16ul + 15ul] = sc;
        if (is_return != 0l) {
            ox = ((dx_base * old_timer) / 20l) + 0xB7l;
            oy = ((-5l * old_timer) / 20l) + 0x79l;
            w = (tcg_v2_mg_oam_read32(oam, slot) & 0xFE00FF00ul)
              | (((u32)ox) << 16)
              | ((u32)oy);
        } else {
            s32 rem = 20l - old_timer;
            ox = ((dx_base * rem) / 20l) + 0xB7l;
            oy = ((((s32)c->y - 0x79l) * rem) / 20l) + 0x79l;
            w = (tcg_v2_mg_oam_read32(oam, slot) & 0xFE00FF00ul)
              | (((u32)ox) << 16)
              | ((u32)oy & 0xFFul);
        }
        tcg_v2_mg_oam_write32(oam, slot, w);
    }

    if (old_timer == 20l) {
        c->state = (is_return != 0l) ? 8 : 7;
        c->timer = 0;
    }
}

static void rps_card_state8_redealt(
    TcgRpsState *r,
    s32 col,
    s32 old_timer,
    u32 *rng_state,
    u16 *oam
)
{
    TcgRpsPlayerCard *c = &r->cards[col];
    u32 slot = 5ul + (u32)col;

    if (old_timer <= 9l) {
        if (oam != 0) {
            s32 sc_idx = ((old_timer << 7) + 10l) / 20l;
            oam[(u32)col * 16ul + 3ul] = k_tcg_mg_flip_scale[sc_idx];
        }
    } else if (old_timer <= 19l) {
        if (old_timer == 10l) {
            s32 hand = (s32)(s16)tcg_v2_rng_next(rng_state) / 0x2AABl;
            s32 roll = (s32)(s16)tcg_v2_rng_next(rng_state);
            if (roll <= 0x1FFFl) {
                s8 active[10];
                s32 n = 0l;
                s32 e_idx;
                for (e_idx = 0l; e_idx < 10l; ++e_idx) {
                    if ((s32)r->enemies[e_idx].state == 0l) {
                        active[n++] = (s8)e_idx;
                    }
                }
                if (n > 0l) {
                    s32 rv = (s32)(s16)tcg_v2_rng_next(rng_state);
                    s32 step = (n + 0x7FFEl) / n;
                    s32 pick = rv / step;
                    s32 eh = (s32)r->enemies[(s32)active[pick]].hand;
                    hand = eh + 2l;
                    if (hand > 2l) {
                        hand = eh - 1l;
                    }
                }
            }
            c->hand = (s8)hand;
            if (oam != 0) {
                u32 a2_idx = slot * 4ul + 2ul;
                oam[a2_idx] = (u16)((oam[a2_idx] & 0x0C00u)
                            | (((u16)k_eu_rps_player_card[hand][0]) << 12)
                            | ((u16)k_eu_rps_player_card[hand][1]));
            }
        }
        if (oam != 0) {
            s32 sc_idx = (((19l - old_timer) << 7) + 10l) / 20l;
            oam[(u32)col * 16ul + 3ul] = k_tcg_mg_flip_scale[sc_idx];
        }
    } else {
        c->state = 0;
        c->y = 0x74;
        if (oam != 0) {
            tcg_v2_mg_oam_write32(oam, slot,
                tcg_v2_mg_oam_read32(oam, slot) & 0xC1FFFCFFul);
        }
    }
}

/* @va 0x0200ADB8 @status AB_PASS */
void tcg_v2_rps_player_cards_update(
    TcgMgState *mg,
    u32 *rng_state,
    u16 *oam
)
{
    TcgRpsState *r = &mg->u.rps;
    s32 col;

    for (col = 0l; col < 3l; ++col) {
        TcgRpsPlayerCard *c = &r->cards[col];
        u32 slot = 5ul + (u32)col;
        s32 old_timer = (s32)c->timer;
        s32 st = (s32)c->state;

        c->timer = (s8)(old_timer + 1l);
        switch (st) {
        case 1:
            rps_card_state1_launch(r, c, col, oam);
            break;
        case 2:
            if (old_timer == 30l) {
                c->state = 3;
                c->timer = 0;
            }
            break;
        case 3:
            rps_card_state3_flip_back(c, col, old_timer, oam);
            break;
        case 4:
            rps_card_state4_or_7_slide(c, col, old_timer, 0l, oam);
            break;
        case 5:
            if ((u32)((s32)c->x + 32l) <= 0x10Ful &&
                (s32)c->y >= -32l &&
                (s32)c->y <= 0x9Fl) {
                c->x = (s16)((s32)c->x + (s32)c->vx);
                c->y = (s16)((s32)c->y + (s32)c->vy);
                if (oam != 0) {
                    u32 w = (tcg_v2_mg_oam_read32(oam, slot) & 0xFE00FF00ul)
                          | (((u32)(s32)c->x & 0x1FFul) << 16)
                          | ((u32)(s32)c->y & 0xFFul);
                    tcg_v2_mg_oam_write32(oam, slot, w);
                }
            }
            if (old_timer == 30l) {
                r->lives_target = (s8)(r->lives_target - 1);
                if ((s32)r->lives_target > 2l) {
                    c->state = 7;
                } else {
                    c->state = 9;
                    if (oam != 0) {
                        oam[slot * 4ul] = (u16)(oam[slot * 4ul] | 0x0200u);
                    }
                }
                c->timer = 0;
            }
            break;
        case 6:
            if ((old_timer & 7l) == 0l) {
                if (oam != 0) {
                    oam[slot * 4ul] = (u16)(oam[slot * 4ul] | 0x0200u);
                }
            } else if ((old_timer & 7l) == 3l) {
                if (oam != 0) {
                    tcg_v2_mg_oam_write32(oam, slot,
                        tcg_v2_mg_oam_read32(oam, slot) & 0xC1FFFCFFul);
                }
            }
            if (old_timer == 30l) {
                r->lives_target = (s8)(r->lives_target - 1);
                if ((s32)r->lives_target > 2l) {
                    c->state = 7;
                } else {
                    c->state = 9;
                    if (oam != 0) {
                        oam[slot * 4ul] = (u16)(oam[slot * 4ul] | 0x0200u);
                    }
                }
                c->timer = 0;
            }
            break;
        case 7:
            rps_card_state4_or_7_slide(c, col, old_timer, 1l, oam);
            break;
        case 8:
            rps_card_state8_redealt(r, col, old_timer, rng_state, oam);
            break;
        case 0:
        case 9:
        default:
            break;
        }
    }
}

/* @va 0x0200B4A0 @status AB_PASS */
void tcg_v2_rps_cursor_init(TcgMgState *mg, u16 *oam)
{
    mg->u.rps.cursor_idx = 1;
    mg->u.rps.cursor_x = 0x4Cu;
    if (oam != 0) {
        u32 w = (tcg_v2_mg_oam_read32(oam, 8ul) & 0xFE00FF00ul) | 0x004C0074ul;
        w &= 0xC1FFFCFFul;
        tcg_v2_mg_oam_write32(oam, 8ul, w);
    }
}

/* @va 0x0200B4D8 @status AB_PASS */
void tcg_v2_rps_cursor_update(
    TcgMgState *mg,
    const TcgInputState *in,
    u16 *oam
)
{
    TcgRpsState *r = &mg->u.rps;
    s32 idx = (s32)r->cursor_idx;
    s32 cur_x;
    s32 dst_x;
    s32 diff;

    if ((in->new_pressed & TCG_BTN_LEFT) != 0u && idx > 0l) {
        idx -= 1l;
#ifdef TCG_NGPC_GAMEPLAY_EXT
        while (idx > 0l && (s32)r->cards[idx].state == 9l) {
            idx -= 1l;
        }
        if ((s32)r->cards[idx].state == 9l) {
            idx = (s32)r->cursor_idx;
        }
#endif
    }
    if ((in->new_pressed & TCG_BTN_RIGHT) != 0u && idx <= 1l) {
        idx += 1l;
#ifdef TCG_NGPC_GAMEPLAY_EXT
        while (idx < 2l && (s32)r->cards[idx].state == 9l) {
            idx += 1l;
        }
        if ((s32)r->cards[idx].state == 9l) {
            idx = (s32)r->cursor_idx;
        }
#endif
    }
#ifdef TCG_NGPC_GAMEPLAY_EXT
    if ((s32)r->cards[idx].state == 9l) {
        s32 scan;
        for (scan = 0l; scan < 3l; ++scan) {
            if ((s32)r->cards[scan].state != 9l) {
                idx = scan;
                break;
            }
        }
    }
#endif
    r->cursor_idx = (s8)idx;

    cur_x = (s32)(u32)r->cursor_x;
    dst_x = (idx << 6) + 12l;
    diff = cur_x - dst_x;
    if (diff != 0l) {
        if ((u32)(diff + 2l) <= 4ul) {
            cur_x = dst_x;
        } else if (diff > 32l) {
            cur_x -= 16l;
        } else if (diff < -32l) {
            cur_x += 16l;
        } else {
            cur_x = (cur_x + dst_x) / 2l;
        }
    }
    r->cursor_x = (u8)cur_x;

    if (oam != 0) {
        u32 a1_idx = 8ul * 4ul + 1ul;
        oam[a1_idx] = (u16)((oam[a1_idx] & 0xFE00u) | (u16)(cur_x & 0x1FFl));
    }

    if ((in->new_pressed & TCG_BTN_A) != 0u) {
        if ((s32)r->cards[idx].state == 0l) {
            r->cards[idx].state = 1;
            m4aSongNumStart(0x1Du);
        }
    }
}

/* @va 0x0200B58C @status AB_PASS */
void tcg_v2_rps_reset_state(TcgMgState *mg)
{
    mg->u.rps.paused = 0;
    mg->u.rps.phase = 0l;
}

/* @va 0x0200B5A4 @status AB_PASS */
void tcg_v2_rps_exit_to_garden(TcgMgState *mg, TcgCoreState *core)
{
    tcg_v2_mg_rings_payout(mg, &core->rings);
    tcg_v2_rps_reset_state(mg);
    core->main.main_cb_va = TCG_VA_GARDEN_RESUME_MG;
}

/* @va 0x0200B5C0 @status AB_PASS */
void tcg_v2_rps_init(TcgMgState *mg)
{
    tcg_v2_rps_reset_state(mg);
}

/* ---- RPS Phase 0 Init Helper ---- */

static void rps_phase0_init(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
)
{
    TcgRpsState *r = &mg->u.rps;
    u32 i;

    if (hw != 0 && hw->io != 0) {
        tcg_v2_mg_io_write16(hw->io, 0x0000u, 0x1C40u);
    }
    if (hw != 0 && hw->vram != 0) {
        for (i = 0ul; i < 0x2000ul; ++i) {
            hw->vram[0xC000ul + i] = 0u;
        }
    }
    if (hw != 0 && hw->io != 0) {
        tcg_v2_mg_io_write16(hw->io, 0x0054u, 0x0010u);
        tcg_v2_mg_io_write16(hw->io, 0x0050u, 0x00BFu);
    }
    if (hw != 0 && hw->load_asset != 0) {
        if (hw->palette != 0) {
            hw->load_asset(hw->ctx, TCG_MG_ASSET_RPS_BG_PAL, (u8 *)hw->palette);
        }
        if (hw->vram != 0) {
            hw->load_asset(hw->ctx, TCG_MG_ASSET_SHARED_BG_TILES, hw->vram);
            hw->load_asset(hw->ctx, TCG_MG_ASSET_RPS_BG_TILES, hw->vram + 0x1300ul);
            if (core->main.language != 0u) {
                hw->load_asset(hw->ctx, TCG_MG_ASSET_SHARED_FONT_EN, hw->vram + 0x0F00ul);
                hw->load_asset(hw->ctx, TCG_MG_ASSET_RPS_TXT_EN, hw->vram + 0x19A0ul);
            } else {
                hw->load_asset(hw->ctx, TCG_MG_ASSET_SHARED_FONT_JP, hw->vram + 0x0F00ul);
                hw->load_asset(hw->ctx, TCG_MG_ASSET_RPS_TXT_JP, hw->vram + 0x19A0ul);
            }
        }
    }

    if (hw != 0 && hw->io != 0) {
        tcg_v2_mg_io_write16(hw->io, 0x000Eu, 0x1B03u);
        tcg_v2_mg_io_write16(hw->io, 0x001Cu, 0u);
        tcg_v2_mg_io_write16(hw->io, 0x001Eu, 0u);
    }
    if (hw != 0 && hw->load_asset != 0 && hw->vram != 0) {
        hw->load_asset(hw->ctx, TCG_MG_ASSET_RPS_BG3_MAP, hw->vram + 0xD800ul);
    }

    if (hw != 0 && hw->io != 0) {
        tcg_v2_mg_io_write16(hw->io, 0x000Cu, 0x1A02u);
        tcg_v2_mg_io_write16(hw->io, 0x0018u, 0u);
        tcg_v2_mg_io_write16(hw->io, 0x001Au, 0u);
    }
    if (hw != 0 && hw->vram != 0) {
        /* BG2 sidebar icons & drum placeholders (EU 0x0200B712-0x0200B7C0) */
        tcg_v2_mg_vram_write16(hw->vram, 0xD0F0ul, 0x7005u);
        tcg_v2_mg_vram_write16(hw->vram, 0xD0F2ul, 0x7006u);
        tcg_v2_mg_vram_write16(hw->vram, 0xD130ul, 0x7007u);
        tcg_v2_mg_vram_write16(hw->vram, 0xD132ul, 0x7008u);
        tcg_v2_mg_vram_write16(hw->vram, 0xD0F6ul, 0x2001u);
        tcg_v2_mg_vram_write16(hw->vram, 0xD136ul, 0x2002u);
        tcg_v2_mg_vram_write16(hw->vram, 0xD0F4ul, 0x2003u);
        tcg_v2_mg_vram_write16(hw->vram, 0xD134ul, 0x2004u);

        tcg_v2_mg_vram_write16(hw->vram, 0xD270ul, 0x10C9u);
        tcg_v2_mg_vram_write16(hw->vram, 0xD272ul, 0x10CAu);
        tcg_v2_mg_vram_write16(hw->vram, 0xD2B0ul, 0x10CBu);
        tcg_v2_mg_vram_write16(hw->vram, 0xD2B2ul, 0x10CCu);
        tcg_v2_mg_vram_write16(hw->vram, 0xD276ul, 0x209Cu);
        tcg_v2_mg_vram_write16(hw->vram, 0xD2B6ul, 0x209Du);
        tcg_v2_mg_vram_write16(hw->vram, 0xD274ul, 0x209Eu);
        tcg_v2_mg_vram_write16(hw->vram, 0xD2B4ul, 0x209Fu);

        tcg_v2_mg_vram_write16(hw->vram, 0xD430ul, 0x10C5u);
        tcg_v2_mg_vram_write16(hw->vram, 0xD432ul, 0x10C6u);
        tcg_v2_mg_vram_write16(hw->vram, 0xD470ul, 0x10C7u);
        tcg_v2_mg_vram_write16(hw->vram, 0xD472ul, 0x10C8u);
        tcg_v2_mg_vram_write16(hw->vram, 0xD436ul, 0x2098u);
        tcg_v2_mg_vram_write16(hw->vram, 0xD476ul, 0x2099u);
    }

    if (hw != 0 && hw->load_asset != 0) {
        if (hw->palette != 0) {
            hw->load_asset(hw->ctx, TCG_MG_ASSET_RPS_OBJ_PAL, (u8 *)hw->palette + 0x220ul);
        }
        if (hw->vram != 0) {
            hw->load_asset(hw->ctx, TCG_MG_ASSET_SHARED_OBJ_TILES, hw->vram + 0x10000ul);
            hw->load_asset(hw->ctx, TCG_MG_ASSET_RPS_OBJ_TILES, hw->vram + 0x10DE0ul);
        }
    }
    if (hw != 0 && hw->oam != 0) {
        for (i = 0ul; i < 512ul; ++i) {
            hw->oam[i] = 0x02A0u;
        }
        if (hw->load_asset != 0) {
            hw->load_asset(hw->ctx, TCG_MG_ASSET_RPS_OAM_INIT, (u8 *)hw->oam);
        }
    }

    r->phase = 1l;
    r->unk_0f2c = 0l;
    r->can_pause = 0;
    r->light_timer.row = 7;
    r->light_timer.state = 0;
    r->light_lives.row = 14;
    r->light_lives.state = 0;

    tcg_v2_mg_rings_init(mg, (hw != 0) ? hw->vram : 0);
    tcg_v2_mg_banner_start_fade_in(mg);
    tcg_v2_rps_chao_init(mg, (hw != 0) ? hw->oam : 0);
    tcg_v2_rps_timer_noop();
    tcg_v2_rps_waves_init(mg, &core->rng_state,
                          (hw != 0) ? hw->oam : 0,
                          (hw != 0) ? hw->vram : 0);
    tcg_v2_rps_player_cards_init(mg, &core->rng_state,
                                 (hw != 0) ? hw->oam : 0,
                                 (hw != 0) ? hw->vram : 0);
    tcg_v2_rps_cursor_init(mg, (hw != 0) ? hw->oam : 0);
    m4aSongNumStart(4u);
}

/* RPS minigame per-frame main callback (EU entry 0x0200B5CC) */
void tcg_v2_rps_main(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
)
{
    TcgRpsState *r = &mg->u.rps;
    u16 *oam = (hw != 0) ? hw->oam : 0;
    u8 *vram = (hw != 0) ? hw->vram : 0;

    if ((s32)r->paused != 0l) {
        s32 res = tcg_v2_mg_pause_update(mg, &core->input, hw);
        if (res == 1l) {
            r->paused = 0;
            r->can_pause = 0;
            r->phase = 5l;
            tcg_v2_mg_banner_start_fade_out(mg);
        } else if (res == 2l) {
            r->paused = 0;
            m4aMPlayAllContinue();
        }
        return;
    }

    switch (r->phase) {
    case 0:
        rps_phase0_init(mg, core, hw);
        break;
    case 1:
        if (tcg_v2_mg_banner_update(mg, &core->input, hw) != 0l) {
            r->can_pause = 1;
            r->phase = 2l;
            r->unk_0f28 = 0l;
            r->unk_0f2c = 0l;
        }
        break;
    case 2:
        tcg_v2_rps_chao_update(mg, &core->rng_state, oam);
        tcg_v2_rps_enemies_update(mg, &core->rng_state, oam, vram);
        tcg_v2_rps_player_cards_update(mg, &core->rng_state, oam);
        tcg_v2_rps_cursor_update(mg, &core->input, oam);
        if ((s32)r->lives_target == 0l ||
            (tcg_v2_rps_timer_tick(mg, vram) != 0l && (s32)r->enemies_active > 0l)) {
            r->phase = 3l;
        }
        break;
    case 3:
        tcg_v2_mg_banner_start_gameover(mg);
        r->phase = 5l;
        r->can_pause = 0;
        /* Falls through into case 5 matching EU 0x0200B93C -> 0x0200B94C */
        tcg_v2_rps_enemies_update(mg, &core->rng_state, oam, vram);
        if (tcg_v2_mg_banner_update(mg, &core->input, hw) != 0l) {
            tcg_v2_rps_exit_to_garden(mg, core);
        }
        break;
    case 5:
        tcg_v2_rps_enemies_update(mg, &core->rng_state, oam, vram);
        if (tcg_v2_mg_banner_update(mg, &core->input, hw) != 0l) {
            tcg_v2_rps_exit_to_garden(mg, core);
        }
        break;
    case 4:
    default:
        break;
    }

    if ((s32)r->can_pause != 0l && (core->input.new_pressed & TCG_BTN_START) != 0u) {
        r->paused = 1;
        tcg_v2_mg_pause_open(mg, hw);
    }

    tcg_v2_mg_rings_tick(mg, vram);
    tcg_v2_rps_lives_tick(mg, vram);

    if ((s32)r->timer_last_sec != (s32)r->timer_sec) {
        r->timer_last_sec = r->timer_sec;
        if ((s32)r->timer_sec <= 2l) {
            m4aSongNumStart(0x1Fu);
        }
    }

    if ((s32)r->timer_sec == 0l && (s32)r->timer_frame == 0l) {
        r->light_timer.duty = 6;
        r->light_timer.period = 12;
    } else if ((s32)r->timer_sec <= 2l) {
        r->light_timer.duty = 15;
        r->light_timer.period = 30;
    } else {
        r->light_timer.duty = 1;
        r->light_timer.period = 1;
    }
    tcg_v2_rps_light_update(&r->light_timer, vram);

    if ((s32)r->lives_target == 0l) {
        r->light_lives.duty = 6;
        r->light_lives.period = 12;
    } else {
        r->light_lives.duty = 1;
        r->light_lives.period = 1;
    }
    tcg_v2_rps_light_update(&r->light_lives, vram);
}
