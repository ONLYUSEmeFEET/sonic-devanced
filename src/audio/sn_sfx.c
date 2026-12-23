#include "sn_sfx.h"

#if defined(SN_HOST_BUILD) || !SN_AUDIO_ENABLED

#if !defined(SN_HOST_BUILD)
#include "../hw/ngpc_regs.h"
#endif

sn_u8 g_sn_bgm_enabled = 1u;
static sn_u8 s_host_cur_bgm = SN_BGM_NONE;
static sn_u8 s_host_pending_bgm = SN_BGM_NONE;
static sn_u8 s_host_bgm_paused = 0u;

void sn_sfx_init(void) {
#if !defined(SN_HOST_BUILD)
    HW_SOUNDCPU_CTRL = Z80_STOP;
#endif
    g_sn_bgm_enabled = 1u;
    s_host_cur_bgm = SN_BGM_NONE;
    s_host_pending_bgm = SN_BGM_NONE;
    s_host_bgm_paused = 0u;
}
void sn_sfx_play(sn_u8 sfx_id) { (void)sfx_id; }
void sn_sfx_update(void) { }
void sn_sfx_mute(void) {
    s_host_cur_bgm = SN_BGM_NONE;
    s_host_pending_bgm = SN_BGM_NONE;
    s_host_bgm_paused = 0u;
}
void sn_bgm_stop(void) {
    s_host_cur_bgm = SN_BGM_NONE;
    s_host_pending_bgm = SN_BGM_NONE;
    s_host_bgm_paused = 0u;
}
void sn_bgm_play(sn_u8 bgm_id) {
    if (bgm_id == SN_BGM_NONE) {
        sn_bgm_stop();
        return;
    }
    s_host_pending_bgm = bgm_id;
    if (!g_sn_bgm_enabled) {
        return;
    }
    if (bgm_id == s_host_cur_bgm && !s_host_bgm_paused) {
        return;
    }
    s_host_cur_bgm = bgm_id;
    s_host_bgm_paused = 0u;
}
void sn_bgm_restart(sn_u8 bgm_id) {
    s_host_cur_bgm = SN_BGM_NONE;
    s_host_bgm_paused = 0u;
    sn_bgm_play(bgm_id);
}
void sn_bgm_set_enabled(sn_u8 enabled) {
    g_sn_bgm_enabled = enabled ? 1u : 0u;
    if (!g_sn_bgm_enabled) {
        s_host_cur_bgm = SN_BGM_NONE;
        s_host_bgm_paused = 0u;
    } else if (s_host_pending_bgm != SN_BGM_NONE) {
        sn_bgm_play(s_host_pending_bgm);
    }
}
void sn_bgm_pause(sn_u8 paused) {
    if (paused) {
        if (s_host_cur_bgm != SN_BGM_NONE) {
            s_host_bgm_paused = 1u;
        }
    } else {
        s_host_bgm_paused = 0u;
    }
}
sn_u8 sn_bgm_is_paused(void) { return s_host_bgm_paused; }
sn_u8 sn_bgm_current(void) { return s_host_cur_bgm; }

#else /* NGPC Hardware: True-Stereo Z80 T6W28 BGM + SFX Driver */

#include "../hw/ngpc_regs.h"
#include "../../build/gen_assets/z80_stereo_drv.h"
#include "../../build/gen_assets/zone1_audio_bank.h"
#include "../../build/gen_assets/imz_audio_bank.h"
#include "../../build/gen_assets/aiz_audio_bank.h"
#include "../../build/gen_assets/z6_audio_bank.h"
#include "../../build/gen_assets/z7_audio_bank.h"

/*
 * Z80 Shared RAM Map (TLCS-900 view 0x7000..0x7FFF <-> Z80 0x0000..0x0FFF):
 *   0x7000..0x76FF : True-Stereo Z80 driver code (< 0x0700)
 *   0x7700..0x77B9 : Note divider (0x0700), Env (0x0780), and Pan (0x07B0) LUTs
 *   0x7800..0x79FF : Resident 18-SFX bank (SN_Z80_SFX_LEN / 512 B)
 *   0x7A00..0x7DFF : 4 x 256 B page-aligned lock-free BGM ring buffers (Ch0..Ch3)
 *   0x7E00         : VAR_TICK_CNT   (incremented by 60.000 Hz Timer 3 IM 1 ISR)
 *   0x7E01         : VAR_BGM_ACTIVE (0=stopped/paused, 1=playing)
 *   0x7E02         : VAR_CMD_WR     (NMI command ring write index)
 *   0x7E04..0x7E07 : VAR_RING_RD[4] (Z80 consumer read index 0..255)
 *   0x7E08..0x7E0B : VAR_RING_WR[4] (TLCS-900 producer write index 0..255)
 *   0x7E20..0x7E9F : 4 BGM + 4 SFX channel state blocks
 *   0x7F00..0x7FFF : Z80 stack (SP = 0x1000)
 */
#define Z80_SFX_ADDR       ((volatile u8 *)0x7800)
#define Z80_RING_CH0       ((volatile u8 *)0x7A00)
#define Z80_BGM_ACTIVE     (*(volatile u8 *)0x7E01)
#define Z80_CMD_WR         (*(volatile u8 *)0x7E02)
#define Z80_CMD_RD         (*(volatile u8 *)0x7E03)
#define Z80_RING_RD        ((volatile u8 *)0x7E04)
#define Z80_RING_WR        ((volatile u8 *)0x7E08)

#define Z80_CMD_BGM_STOP   0x80u
#define Z80_CMD_BGM_START  0x81u
#define Z80_CMD_BGM_PAUSE  0x82u
#define Z80_CMD_BGM_RESUME 0x83u
#define Z80_CMD_MUTE_ALL   0x84u

/* BSS-only TLCS-900 stream cursors (zero .data, ~43 bytes total RAM!) */
extern void ngpc_copy_bytes(volatile void *dst, const void *src, sn_u16 byte_count);
sn_u8         g_sn_bgm_enabled;
static sn_u8  s_audio_ready;
static sn_u8  s_cur_bgm;
static sn_u8  s_pending_bgm;
static sn_u8  s_bgm_streaming;
static sn_u8  s_bgm_paused;
static sn_u8  s_bgm_rr;
static const sn_u8 *s_cur_blob;
static sn_u8  s_ch_done[4];
static sn_u16 s_ch_base[4];
static sn_u16 s_ch_len[4];
static sn_u16 s_ch_loop[4];
static sn_u16 s_ch_pos[4];

static void z80_send_cmd(sn_u8 cmd) {
    sn_u8 prev_wr = Z80_CMD_WR;
    sn_u16 wait;
    HW_Z80_COMM = cmd;
    HW_Z80_NMI = 1u;
    /* Wait until Z80 NMI ISR latches HW_Z80_COMM into VAR_CMD_Q */
    for (wait = 0u; wait < 2000u; ++wait) {
        if (Z80_CMD_WR != prev_wr) {
            break;
        }
    }
}

static void bgm_fill_channel_wrap(sn_u8 ch, sn_u8 count) {
    volatile u8 *ring_base = Z80_RING_CH0 + ((u16)ch << 8);
    const sn_u8 *src = s_cur_blob + s_ch_base[ch];
    sn_u16 len = s_ch_len[ch];
    sn_u16 loop_off = s_ch_loop[ch];
    sn_u16 pos = s_ch_pos[ch];
    sn_u8 wr = Z80_RING_WR[ch];
    sn_u8 i;

    for (i = 0u; i < count; ++i) {
        sn_u8 b;
        if (pos >= len) {
            if (loop_off != 0xFFFFu && loop_off < len) {
                pos = loop_off;
            } else {
                ring_base[wr] = 0x00u; /* OP_END for one-shot tracks */
                wr = (sn_u8)(wr + 1u);
                s_ch_done[ch] = 1u;
                break;
            }
        }
        b = src[pos];
        pos++;
        /* Never send trailing OP_END on looping channels; wrap immediately at loop_off */
        if (b == 0x00u && loop_off != 0xFFFFu && pos >= len) {
            pos = loop_off;
            b = src[pos];
            pos++;
        }
        ring_base[wr] = b;
        wr = (sn_u8)(wr + 1u);
    }

    s_ch_pos[ch] = pos;
    Z80_RING_WR[ch] = wr;
}

static void bgm_fill_channel(sn_u8 ch, sn_u8 count) {
    sn_u8 wr;
    sn_u16 pos;
    sn_u16 next_pos;

    if (s_ch_done[ch]) {
        return;
    }

    wr = Z80_RING_WR[ch];
    pos = s_ch_pos[ch];
    next_pos = (sn_u16)(pos + (sn_u16)count);

    /* Fast hardware LDIR path when contiguous inside both track and 256-byte page ring */
    if (next_pos < s_ch_len[ch] && ((sn_u16)wr + (sn_u16)count) <= 256u) {
        const sn_u8 *src = s_cur_blob + s_ch_base[ch] + pos;
        volatile u8 *dst = (volatile u8 *)(0x7A00UL + ((u32)ch << 8) + (u32)wr);
        ngpc_copy_bytes(dst, src, (sn_u16)count);
        s_ch_pos[ch] = next_pos;
        Z80_RING_WR[ch] = (sn_u8)(wr + count);
        return;
    }

    bgm_fill_channel_wrap(ch, count);
}

void sn_sfx_init(void) {
    sn_u16 i;

    s_audio_ready = 0u;
    g_sn_bgm_enabled = 1u;
    s_cur_bgm = SN_BGM_NONE;
    s_pending_bgm = SN_BGM_NONE;
    s_bgm_streaming = 0u;
    s_bgm_paused = 0u;
    s_cur_blob = g_z1_bgm_blob;
    for (i = 0u; i < 4u; ++i) {
        s_ch_done[i] = 1u;
        s_ch_base[i] = 0u;
        s_ch_len[i] = 0u;
        s_ch_loop[i] = 0xFFFFu;
        s_ch_pos[i] = 0u;
    }

    /* 1. Halt Z80 cleanly before loading shared RAM */
    HW_SOUNDCPU_CTRL = Z80_STOP;

    /* 2. Zero Z80 shared RAM (4 KB) so no stale state survives warm resets */
    for (i = 0u; i < 4096u; ++i) {
        HW_Z80_RAM[i] = 0u;
    }

    /* 3. Upload True-Stereo Z80 T6W28 driver + LUTs (0x7000..0x77B9) */
    for (i = 0u; i < Z80_STEREO_DRV_LEN; ++i) {
        HW_Z80_RAM[i] = g_z80_stereo_drv[i];
    }

    /* 4. Upload resident 18-SFX PSG bank (0x7800..0x79FF) */
    for (i = 0u; i < SN_Z80_SFX_LEN; ++i) {
        Z80_SFX_ADDR[i] = g_z1_sfx_z80_blob[i];
    }

    /*
     * 5. Configure Timer 3 -> exact 60.000 Hz Z80 IM 1 clock:
     *    Prescaler T16 (t3.mode = 2 -> bits 3..2 = 10 -> 0x08) = 6,144,000 / 2048 = 3,000 Hz.
     *    TREG3 = 25 -> 120.000 Hz compare -> TO3 flip-flop rising edges = 60.000 Hz exact!
     *    Prescaler bit 7 in HW_TRUN is kept set (never stop prescaler!).
     */
    HW_T23MOD = (u8)((HW_T23MOD & 0x33u) | 0x08u);
    HW_TFFCR  = (u8)((HW_TFFCR  & 0x0Fu) | 0xB0u);
    HW_TREG3  = 25u;
    HW_TRUN  |= 0x88u;

    /* 6. Enable T6W28 PSG + release Z80 from reset */
    HW_SOUNDCPU_CTRL = Z80_START;
    s_audio_ready = 1u;
}

static void bgm_stop_hw(void) {
    sn_u16 wait;
    if (!s_audio_ready) {
        return;
    }
    s_bgm_streaming = 0u;
    s_bgm_paused = 0u;
    s_cur_bgm = SN_BGM_NONE;
    z80_send_cmd(Z80_CMD_BGM_STOP);
    for (wait = 0u; wait < 24000u; ++wait) {
        if (Z80_BGM_ACTIVE == 0u && Z80_CMD_RD == Z80_CMD_WR) {
            break;
        }
        if ((wait & 0x00FFu) == 0u) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
        }
    }
}

void sn_bgm_stop(void) {
    s_pending_bgm = SN_BGM_NONE;
    bgm_stop_hw();
}

void sn_bgm_set_enabled(sn_u8 enabled) {
    g_sn_bgm_enabled = enabled ? 1u : 0u;
    if (!g_sn_bgm_enabled) {
        if (s_bgm_streaming || s_bgm_paused || s_cur_bgm != SN_BGM_NONE) {
            bgm_stop_hw();
        }
    } else if (s_pending_bgm != SN_BGM_NONE) {
        sn_bgm_play(s_pending_bgm);
    }
}

void sn_bgm_play(sn_u8 bgm_id) {
    const SnBgmSongDesc *song;
    sn_u8 ch;
    sn_u16 wait;

    if (!s_audio_ready) {
        return;
    }
    if (bgm_id == SN_BGM_NONE || bgm_id > (sn_u8)(SN_BGM_COUNT + SN_IMZ_BGM_COUNT + SN_AIZ_BGM_COUNT + SN_Z6_BGM_COUNT + SN_Z7_BGM_COUNT)) {
        sn_bgm_stop();
        return;
    }
    s_pending_bgm = bgm_id;
    if (!g_sn_bgm_enabled) {
        return;
    }
    if (bgm_id == s_cur_bgm && s_bgm_streaming && !s_bgm_paused) {
        return;
    }

    /* Stop any running/paused BGM cleanly and wait for Z80 ack before ring refill */
    s_bgm_streaming = 0u;
    s_bgm_paused = 0u;
    z80_send_cmd(Z80_CMD_BGM_STOP);
    for (wait = 0u; wait < 24000u; ++wait) {
        if (Z80_BGM_ACTIVE == 0u && Z80_CMD_RD == Z80_CMD_WR) {
            break;
        }
        if ((wait & 0x00FFu) == 0u) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
        }
    }

    /* Load ROM cursors and pre-fill 192 bytes into each 256-byte page ring */
    if (bgm_id <= SN_BGM_COUNT) {
        s_cur_blob = g_z1_bgm_blob;
        song = &g_z1_bgm_songs[(sn_u8)(bgm_id - 1u)];
    } else if (bgm_id <= (sn_u8)(SN_BGM_COUNT + SN_IMZ_BGM_COUNT)) {
        s_cur_blob = g_imz_bgm_blob;
        song = &g_imz_bgm_songs[(sn_u8)(bgm_id - SN_BGM_COUNT - 1u)];
    } else if (bgm_id <= (sn_u8)(SN_BGM_COUNT + SN_IMZ_BGM_COUNT + SN_AIZ_BGM_COUNT)) {
        s_cur_blob = g_aiz_bgm_blob;
        song = &g_aiz_bgm_songs[(sn_u8)(bgm_id - SN_BGM_COUNT - SN_IMZ_BGM_COUNT - 1u)];
    } else if (bgm_id <= (sn_u8)(SN_BGM_COUNT + SN_IMZ_BGM_COUNT + SN_AIZ_BGM_COUNT + SN_Z6_BGM_COUNT)) {
        s_cur_blob = g_z6_bgm_blob;
        song = &g_z6_bgm_songs[(sn_u8)(bgm_id - SN_BGM_COUNT - SN_IMZ_BGM_COUNT - SN_AIZ_BGM_COUNT - 1u)];
    } else {
        s_cur_blob = g_z7_bgm_blob;
        song = &g_z7_bgm_songs[(sn_u8)(bgm_id - SN_BGM_COUNT - SN_IMZ_BGM_COUNT - SN_AIZ_BGM_COUNT - SN_Z6_BGM_COUNT - 1u)];
    }
    for (ch = 0u; ch < 4u; ++ch) {
        s_ch_base[ch] = song->ch[ch].off;
        s_ch_len[ch]  = song->ch[ch].len;
        s_ch_loop[ch] = song->ch[ch].loop_off;
        s_ch_pos[ch]  = 0u;
        s_ch_done[ch] = 0u;
        Z80_RING_RD[ch] = 0u;
        Z80_RING_WR[ch] = 0u;
        bgm_fill_channel(ch, 192u);
    }

    s_cur_bgm = bgm_id;
    s_bgm_streaming = 1u;
    s_bgm_paused = 0u;
    z80_send_cmd(Z80_CMD_BGM_START);
}

void sn_bgm_restart(sn_u8 bgm_id) {
    if (!s_audio_ready) {
        return;
    }
    s_bgm_streaming = 0u;
    s_bgm_paused = 0u;
    s_cur_bgm = SN_BGM_NONE;
    sn_bgm_play(bgm_id);
}

void sn_bgm_pause(sn_u8 paused) {
    if (!s_audio_ready) {
        return;
    }
    if (!paused) {
        s_bgm_paused = 0u;
        if (s_cur_bgm != SN_BGM_NONE && g_sn_bgm_enabled) {
            z80_send_cmd(Z80_CMD_BGM_RESUME);
        }
        return;
    }
    if (s_cur_bgm == SN_BGM_NONE) {
        return;
    }
    s_bgm_paused = 1u;
    z80_send_cmd(Z80_CMD_BGM_PAUSE);
}

sn_u8 sn_bgm_is_paused(void) {
    return s_bgm_paused;
}

sn_u8 sn_bgm_current(void) {
    return s_cur_bgm;
}

void sn_sfx_play(sn_u8 sfx_id) {
    if (!s_audio_ready || sfx_id == SN_SFX_NONE || sfx_id > SN_SFX_MENU_SELECT) {
        return;
    }
    z80_send_cmd(sfx_id);
}

void sn_sfx_mute(void) {
    if (!s_audio_ready) {
        return;
    }
    s_bgm_streaming = 0u;
    s_bgm_paused = 0u;
    s_cur_bgm = SN_BGM_NONE;
    s_pending_bgm = SN_BGM_NONE;
    z80_send_cmd(Z80_CMD_MUTE_ALL);
}

/*
 * Called once per VBlank (~< 0.01% TLCS-900 CPU):
 * Tops up at most 1 Z80 ring buffer per VBlank (round-robin) using hardware LDIR so
 * 4-channel refills never stack into a single VBlank raster spike.
 */
void sn_sfx_update(void) {
    sn_u8 k;
    sn_u8 ch;
    if (!s_audio_ready || !s_bgm_streaming || s_bgm_paused) {
        return;
    }
    ch = s_bgm_rr;
    for (k = 0u; k < 4u; ++k) {
        if (!s_ch_done[ch]) {
            sn_u8 rd = Z80_RING_RD[ch];
            sn_u8 wr = Z80_RING_WR[ch];
            sn_u8 free_b = (sn_u8)(rd - wr - 1u);
            if (free_b >= 48u) {
                bgm_fill_channel(ch, 32u);
                s_bgm_rr = (sn_u8)((ch + 1u) & 3u);
                return;
            }
        }
        ch = (sn_u8)((ch + 1u) & 3u);
    }
}

#endif /* NGPC Hardware */
