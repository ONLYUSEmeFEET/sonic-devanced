#include "sn_sfx.h"

#if defined(SN_HOST_BUILD) || !SN_AUDIO_ENABLED

#if !defined(SN_HOST_BUILD)
#include "../hw/ngpc_regs.h"
#endif

void sn_sfx_init(void) {
#if !defined(SN_HOST_BUILD)
    /* Keep Z80 cleanly halted while audio is deferred */
    HW_SOUNDCPU_CTRL = Z80_STOP;
#endif
}
void sn_sfx_play(sn_u8 sfx_id) { (void)sfx_id; }
void sn_sfx_update(void) { }
void sn_sfx_mute(void) { }

#else /* NGPC hardware Z80 + T6W28 PSG */

#include "../hw/ngpc_regs.h"

/*
 * Minimal MIT-licensed Z80 polling driver (65 bytes, from NgpCraft_base_template).
 * Shared RAM (Z80 0x0003..0x0012 / Main CPU 0x7003..0x7012):
 *   0x7003 = command count (1..5), cleared to 0 by Z80 after flushing to T6W28
 *   0x7004 = 3-byte T6W28 packets written to both left (0x4001) and right (0x4000)
 */
static const sn_u8 s_z80_psg_drv[65] = {
    0xC3u, 0x13u, 0x00u,        /* jp 0x0013           */
    0x00u,                      /* count               */
    0x00u, 0x00u, 0x00u,        /* buf[0..2]           */
    0x00u, 0x00u, 0x00u,        /* buf[3..5]           */
    0x00u, 0x00u, 0x00u,        /* buf[6..8]           */
    0x00u, 0x00u, 0x00u,        /* buf[9..11]          */
    0x00u, 0x00u, 0x00u,        /* buf[12..14]         */
    0xF3u,                      /* di                  */
    0x31u, 0x00u, 0x10u,        /* ld sp, 0x1000       */
    0x3Au, 0x03u, 0x00u,        /* ld a, (0x0003)      */
    0xB7u,                      /* or a                */
    0x28u, 0xFAu,               /* jr z, -6            */
    0x47u,                      /* ld b, a             */
    0x21u, 0x04u, 0x00u,        /* ld hl, 0x0004       */
    0x7Eu,                      /* ld a, (hl)          */
    0x32u, 0x01u, 0x40u,        /* ld (0x4001), a      */
    0x32u, 0x00u, 0x40u,        /* ld (0x4000), a      */
    0x23u,                      /* inc hl              */
    0x7Eu,                      /* ld a, (hl)          */
    0x32u, 0x01u, 0x40u,        /* ld (0x4001), a      */
    0x32u, 0x00u, 0x40u,        /* ld (0x4000), a      */
    0x23u,                      /* inc hl              */
    0x7Eu,                      /* ld a, (hl)          */
    0x32u, 0x01u, 0x40u,        /* ld (0x4001), a      */
    0x32u, 0x00u, 0x40u,        /* ld (0x4000), a      */
    0x23u,                      /* inc hl              */
    0x10u, 0xE6u,               /* djnz -26            */
    0xAFu,                      /* xor a               */
    0x32u, 0x03u, 0x00u,        /* ld (0x0003), a      */
    0x18u, 0xD6u                /* jr -42              */
};

#define SN_SND_COUNT (*(volatile u8 *)0x7003)
#define SN_SND_BUF   ((volatile u8 *)0x7004)

/* T6W28 divider = 96000 / Hz (3072000 / (32 * n)) */
typedef struct SnSfxVoice {
    sn_u8  active;
    sn_u8  timer;
    sn_u16 div;
    sn_s16 div_step;
    sn_u8  attn;
    sn_u8  decay_rate;
    sn_u8  decay_cnt;
    sn_u8  noise_cfg;
    sn_u8  seq_kind;
    sn_u8  seq_step;
    sn_u8  dirty;
} SnSfxVoice;

/* 0..2 = Tone channels 0..2, 3 = Noise channel (zero-initialized in BSS) */
static SnSfxVoice s_voices[4];
static sn_u8      s_ring_alt;
static sn_u8      s_spindash_pitch;

static void start_tone(sn_u8 ch, sn_u16 div, sn_s16 step, sn_u8 attn, sn_u8 dur, sn_u8 decay_rate, sn_u8 seq_kind) {
    SnSfxVoice *v = &s_voices[ch];
    v->active = 1u;
    v->timer = dur;
    v->div = div;
    v->div_step = step;
    v->attn = attn;
    v->decay_rate = decay_rate;
    v->decay_cnt = decay_rate;
    v->noise_cfg = 0u;
    v->seq_kind = seq_kind;
    v->seq_step = 0u;
    v->dirty = 1u;
}

static void start_noise(sn_u8 cfg, sn_u8 attn, sn_u8 dur, sn_u8 decay_rate) {
    SnSfxVoice *v = &s_voices[3];
    v->active = 1u;
    v->timer = dur;
    v->div = 0u;
    v->div_step = 0;
    v->attn = attn;
    v->decay_rate = decay_rate;
    v->decay_cnt = decay_rate;
    v->noise_cfg = (sn_u8)(cfg & 7u);
    v->seq_kind = 0u;
    v->seq_step = 1u; /* trigger noise LFSR once on first frame */
    v->dirty = 1u;
}

void sn_sfx_mute(void) {
    sn_u8 ch;
    for (ch = 0u; ch < 4u; ++ch) {
        s_voices[ch].active = 0u;
        s_voices[ch].timer = 0u;
        s_voices[ch].attn = 15u;
        s_voices[ch].dirty = 1u;
    }
}

void sn_sfx_init(void) {
    sn_u16 i;
    sn_u8  ch;
    volatile u8 *ram = HW_Z80_RAM;

    HW_SOUNDCPU_CTRL = Z80_STOP;
    for (i = 0u; i < 65u; ++i) {
        ram[i] = s_z80_psg_drv[i];
    }
    SN_SND_COUNT = 0u;
    HW_SOUNDCPU_CTRL = Z80_START;

    for (ch = 0u; ch < 4u; ++ch) {
        s_voices[ch].active = 0u;
        s_voices[ch].timer = 0u;
        s_voices[ch].div = 128u;
        s_voices[ch].div_step = 0;
        s_voices[ch].attn = 15u;
        s_voices[ch].decay_rate = 0u;
        s_voices[ch].decay_cnt = 0u;
        s_voices[ch].noise_cfg = 4u;
        s_voices[ch].seq_kind = 0u;
        s_voices[ch].seq_step = 0u;
        s_voices[ch].dirty = 1u;
    }

    s_ring_alt = 0u;
    s_spindash_pitch = 0u;
    sn_sfx_update();
}

void sn_sfx_play(sn_u8 sfx_id) {
    switch (sfx_id) {
        case SN_SFX_JUMP:
            /* Classic rising Sonic jump sweep (~260 Hz -> 900 Hz) */
            start_tone(0u, 360u, -16, 2u, 15u, 4u, 0u);
            break;

        case SN_SFX_ATTACK:
            /* Crisp somersault / insta-shield whoosh */
            start_tone(0u, 220u, -10, 3u, 10u, 3u, 0u);
            start_noise(4u, 5u, 8u, 2u);
            break;

        case SN_SFX_RING:
            /* High metallic 2-note ring chime (alternates slight pitch on consecutive rings) */
            s_ring_alt = (sn_u8)(s_ring_alt ^ 1u);
            start_tone(1u, s_ring_alt ? 48u : 52u, 0, 2u, 16u, 3u, 1u);
            break;

        case SN_SFX_SPINDASH_REV:
            if (s_spindash_pitch < 6u) {
                s_spindash_pitch++;
            }
            start_tone(0u, (sn_u16)(260u - (sn_u16)s_spindash_pitch * 24u), -8, 2u, 10u, 3u, 0u);
            break;

        case SN_SFX_SPINDASH_REL:
            s_spindash_pitch = 0u;
            start_tone(0u, 160u, 14, 1u, 18u, 3u, 0u);
            start_noise(5u, 3u, 14u, 2u);
            break;

        case SN_SFX_SPRING:
            /* Boing upward pitch bounce */
            start_tone(0u, 380u, -24, 1u, 18u, 4u, 2u);
            break;

        case SN_SFX_BOOSTER:
            /* Dash panel bright zip */
            start_tone(0u, 180u, -10, 1u, 14u, 3u, 0u);
            start_noise(4u, 4u, 10u, 2u);
            break;

        case SN_SFX_POP:
            /* Badnik / itembox pop */
            start_tone(2u, 140u, 20, 2u, 10u, 2u, 0u);
            start_noise(5u, 2u, 12u, 2u);
            break;

        case SN_SFX_HURT_SCATTER:
            /* Ring scatter descending warble + noise hit */
            start_tone(2u, 96u, 22, 1u, 24u, 3u, 0u);
            start_noise(6u, 2u, 16u, 2u);
            break;

        case SN_SFX_CHECKPOINT:
            /* Star post 2-note ding-dong */
            start_tone(1u, 120u, 0, 2u, 20u, 4u, 3u);
            break;

        case SN_SFX_GOAL_CLEAR:
            /* 4-note victory chime */
            start_tone(1u, 182u, 0, 1u, 36u, 8u, 4u);
            break;

        case SN_SFX_EMERALD:
            /* Rising Chaos Emerald shimmer */
            start_tone(1u, 144u, 0, 1u, 42u, 9u, 5u);
            start_tone(2u, 288u, -3, 4u, 36u, 6u, 0u);
            break;

        case SN_SFX_1UP:
            start_tone(1u, 160u, 0, 1u, 30u, 7u, 4u);
            break;

        case SN_SFX_BOSS_HIT:
            /* Metallic clang on Egg Hammer Tank II */
            start_tone(2u, 110u, 18, 1u, 18u, 3u, 0u);
            start_noise(5u, 1u, 16u, 3u);
            break;

        case SN_SFX_BOSS_SLAM:
            /* Heavy hammer ground thud */
            start_tone(2u, 440u, 28, 1u, 16u, 3u, 0u);
            start_noise(6u, 1u, 20u, 3u);
            break;

        case SN_SFX_BOSS_EXPLODE:
            /* Deep boss explosion rumble */
            start_tone(2u, 320u, 24, 1u, 26u, 4u, 0u);
            start_noise(6u, 0u, 28u, 4u);
            break;

        case SN_SFX_MENU_MOVE:
            start_tone(0u, 90u, 0, 4u, 4u, 2u, 0u);
            break;

        case SN_SFX_MENU_SELECT:
            start_tone(1u, 80u, -6, 2u, 10u, 3u, 0u);
            break;

        default:
            break;
    }
}

void sn_sfx_update(void) {
    sn_u8 ch;
    sn_u8 cmd_cnt = 0u;
    volatile u8 *buf = SN_SND_BUF;

    if (SN_SND_COUNT != 0u) {
        return;
    }

    for (ch = 0u; ch < 4u; ++ch) {
        SnSfxVoice *v = &s_voices[ch];
        if (v->active) {
            /* Handle multi-note chimes on tone channels */
            if (v->seq_kind == 1u && v->timer == 11u) {
                /* Ring 2nd harmonic jump */
                v->div = 36u;
                v->dirty = 1u;
            } else if (v->seq_kind == 2u && (v->timer == 12u || v->timer == 6u)) {
                /* Spring pitch bounce */
                v->div = (sn_u16)(v->div + 90u);
                v->dirty = 1u;
            } else if (v->seq_kind == 3u && v->timer == 11u) {
                /* Checkpoint 2nd tone */
                v->div = 80u;
                v->attn = 2u;
                v->dirty = 1u;
            } else if (v->seq_kind == 4u) {
                /* Goal Clear / 1-Up 4-note arpeggio (C5-E5-G5-C6) */
                if (v->timer == 28u) { v->div = 145u; v->attn = 1u; v->dirty = 1u; }
                else if (v->timer == 20u) { v->div = 122u; v->attn = 1u; v->dirty = 1u; }
                else if (v->timer == 12u) { v->div = 91u;  v->attn = 1u; v->dirty = 1u; }
            } else if (v->seq_kind == 5u) {
                /* Chaos Emerald 5-note rising sparkle */
                if (v->timer == 34u) { v->div = 121u; v->attn = 1u; v->dirty = 1u; }
                else if (v->timer == 26u) { v->div = 96u;  v->attn = 1u; v->dirty = 1u; }
                else if (v->timer == 18u) { v->div = 72u;  v->attn = 1u; v->dirty = 1u; }
                else if (v->timer == 10u) { v->div = 54u;  v->attn = 1u; v->dirty = 1u; }
            }

            if (v->div_step != 0 && ch < 3u) {
                sn_s16 nd = (sn_s16)v->div + v->div_step;
                if (nd < 24) nd = 24;
                if (nd > 1000) nd = 1000;
                v->div = (sn_u16)nd;
                v->dirty = 1u;
            }

            if (v->decay_rate > 0u) {
                if (v->decay_cnt > 0u) {
                    v->decay_cnt--;
                } else {
                    v->decay_cnt = v->decay_rate;
                    if (v->attn < 15u) {
                        v->attn++;
                        v->dirty = 1u;
                    }
                }
            }

            if (v->timer > 0u) {
                v->timer--;
            }
            if (v->timer == 0u || v->attn >= 15u) {
                v->active = 0u;
                v->attn = 15u;
                v->dirty = 1u;
            }
        }

        if (v->dirty && cmd_cnt < 5u) {
            sn_u8 off = (sn_u8)(cmd_cnt * 3u);
            if (ch < 3u) {
                sn_u8 reg = (sn_u8)(ch << 5);
                sn_u16 d = v->div;
                if (d < 16u) d = 16u;
                if (d > 1023u) d = 1023u;
                buf[off + 0u] = (sn_u8)(0x80u | reg | (sn_u8)(d & 0x0Fu));
                buf[off + 1u] = (sn_u8)((d >> 4) & 0x3Fu);
                buf[off + 2u] = (sn_u8)(0x90u | reg | (sn_u8)(v->attn & 0x0Fu));
            } else {
                sn_u8 natt = (sn_u8)(0xF0u | (v->attn & 0x0Fu));
                if (v->seq_step != 0u) {
                    buf[off + 0u] = (sn_u8)(0xE0u | (v->noise_cfg & 7u));
                    v->seq_step = 0u;
                } else {
                    buf[off + 0u] = natt;
                }
                buf[off + 1u] = natt;
                buf[off + 2u] = natt;
            }
            cmd_cnt++;
            v->dirty = 0u;
        }
    }

    if (cmd_cnt > 0u) {
        SN_SND_COUNT = cmd_cnt;
    }
}

#endif /* SN_HOST_BUILD */
