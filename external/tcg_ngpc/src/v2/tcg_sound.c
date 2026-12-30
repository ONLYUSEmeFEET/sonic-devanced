/*
 * tcg_sound.c - Tiny Chao Garden (NGPC) Z80/T6W28 sound driver interface
 *
 * Implements the EU Sonic Advance Tiny Chao Garden (sa1eu_tcg.gba) m4a audio
 * API over NGPC's True-Stereo Z80 + T6W28 PSG driver, with a deterministic
 * host stub for PC A/B verification builds.
 *
 * All @va citations refer strictly to build/oracle/sa1eu_tcg.gba
 * (SHA-256: 75b03defcbfb6f56f1ce616fa3082e7059ccbea538f789a766927338a222a9fb).
 */

#include "../../include/tcg_sound.h"

/* Global player handles mirroring EU gMPlayInfo_BGM (0x03005800) and SE (0x03005880) */
TcgMPlayInfo gMPlayInfo_BGM;
TcgMPlayInfo gMPlayInfo_SE;

static u32 s_sound_main_ticks;
static u16 s_last_se_triggered;

/* Classify EU gSongTable (0x02012AF8) song ID: 1=BGM, 2=SE, 0=dummy/invalid */
static u8 tcg_song_kind(u16 n)
{
    if (n == TCG_MUS_GARDEN || n == TCG_MUS_GOODBYE_CHAO || n == TCG_MUS_MINIGAME) {
        return 1u;
    }
    if (n >= TCG_SE_MIN && n <= TCG_SE_MAX) {
        return 2u;
    }
    return 0u;
}

#if defined(TCG_HOST_BUILD) || defined(SN_HOST_BUILD) || defined(SN_HOST_TEST) || defined(__GNUC__) || defined(_MSC_VER)

/* =========================================================================
 * Host A/B & Unit-Test Stub Implementation (no NGPC MMIO access)
 * ========================================================================= */

static u8 s_vsync_enabled;

/* @va 0x0200C6F8 @status AUDIO_PORT_HOST_STUB */
void m4aSoundInit(void)
{
    gMPlayInfo_BGM.song_id = TCG_SONG_NONE;
    gMPlayInfo_BGM.status = 0u;
    gMPlayInfo_BGM.fade_frames = 0u;
    gMPlayInfo_BGM.player_idx = 0u;
    gMPlayInfo_BGM.reserved = 0u;

    gMPlayInfo_SE.song_id = TCG_SONG_NONE;
    gMPlayInfo_SE.status = 0u;
    gMPlayInfo_SE.fade_frames = 0u;
    gMPlayInfo_SE.player_idx = 2u;
    gMPlayInfo_SE.reserved = 0u;

    s_sound_main_ticks = 0UL;
    s_last_se_triggered = TCG_SONG_NONE;
    s_vsync_enabled = 1u;
}

/* @va 0x0200C770 @status AUDIO_PORT_HOST_STUB */
void m4aSoundMain(void)
{
    s_sound_main_ticks++;
    if (gMPlayInfo_BGM.fade_frames > 0u) {
        gMPlayInfo_BGM.fade_frames--;
        if (gMPlayInfo_BGM.fade_frames == 0u) {
            gMPlayInfo_BGM.song_id = TCG_SONG_NONE;
            gMPlayInfo_BGM.status = 0u;
        }
    }
}

/* @va 0x0200C77C @status AUDIO_PORT_HOST_STUB */
void m4aSongNumStart(u16 n)
{
    u8 kind = tcg_song_kind(n);
    if (kind == 1u) {
        gMPlayInfo_BGM.song_id = n;
        gMPlayInfo_BGM.status = TCG_MPLAY_STATUS_ACTIVE;
        gMPlayInfo_BGM.fade_frames = 0u;
    } else if (kind == 2u) {
        gMPlayInfo_SE.song_id = n;
        gMPlayInfo_SE.status = TCG_MPLAY_STATUS_ACTIVE;
        gMPlayInfo_SE.fade_frames = 0u;
        s_last_se_triggered = n;
    }
}

/* @va 0x0200C7A8 @status AUDIO_PORT_HOST_STUB */
void m4aSongNumStartOrChange(u16 n)
{
    u8 kind = tcg_song_kind(n);
    if (kind == 1u) {
        if (gMPlayInfo_BGM.song_id != n ||
            (gMPlayInfo_BGM.status & TCG_MPLAY_STATUS_ACTIVE) == 0u ||
            (gMPlayInfo_BGM.status & TCG_MPLAY_STATUS_PAUSE) != 0u) {
            m4aSongNumStart(n);
        }
    } else if (kind == 2u) {
        if (gMPlayInfo_SE.song_id != n ||
            (gMPlayInfo_SE.status & TCG_MPLAY_STATUS_ACTIVE) == 0u ||
            (gMPlayInfo_SE.status & TCG_MPLAY_STATUS_PAUSE) != 0u) {
            m4aSongNumStart(n);
        }
    }
}

/* @va 0x0200C7F4 @status AUDIO_PORT_HOST_STUB */
void m4aSongNumStartOrContinue(u16 n)
{
    u8 kind = tcg_song_kind(n);
    if (kind == 1u) {
        if (gMPlayInfo_BGM.song_id != n ||
            (gMPlayInfo_BGM.status & TCG_MPLAY_STATUS_ACTIVE) == 0u) {
            m4aSongNumStart(n);
        } else if ((gMPlayInfo_BGM.status & TCG_MPLAY_STATUS_PAUSE) != 0u) {
            m4aMPlayContinue(&gMPlayInfo_BGM);
        }
    } else if (kind == 2u) {
        if (gMPlayInfo_SE.song_id != n ||
            (gMPlayInfo_SE.status & TCG_MPLAY_STATUS_ACTIVE) == 0u) {
            m4aSongNumStart(n);
        } else if ((gMPlayInfo_SE.status & TCG_MPLAY_STATUS_PAUSE) != 0u) {
            m4aMPlayContinue(&gMPlayInfo_SE);
        }
    }
}

/* @va 0x0200C848 @status AUDIO_PORT_HOST_STUB */
void m4aSongNumStop(u16 n)
{
    u8 kind = tcg_song_kind(n);
    if (kind == 1u && gMPlayInfo_BGM.song_id == n) {
        gMPlayInfo_BGM.status = (u16)(gMPlayInfo_BGM.status | TCG_MPLAY_STATUS_PAUSE);
        gMPlayInfo_BGM.fade_frames = 0u;
    } else if (kind == 2u && gMPlayInfo_SE.song_id == n) {
        gMPlayInfo_SE.status = 0u;
        gMPlayInfo_SE.song_id = TCG_SONG_NONE;
    }
}

/* @va 0x0200C87C @status AUDIO_PORT_HOST_STUB */
void m4aSongNumContinue(u16 n)
{
    u8 kind = tcg_song_kind(n);
    if (kind == 1u && gMPlayInfo_BGM.song_id == n) {
        m4aMPlayContinue(&gMPlayInfo_BGM);
    } else if (kind == 2u && gMPlayInfo_SE.song_id == n) {
        m4aMPlayContinue(&gMPlayInfo_SE);
    }
}

/* @va 0x0200C8B0 @status AUDIO_PORT_HOST_STUB */
void m4aMPlayAllStop(void)
{
    gMPlayInfo_BGM.status = (u16)(gMPlayInfo_BGM.status | TCG_MPLAY_STATUS_PAUSE);
    gMPlayInfo_BGM.fade_frames = 0u;
    gMPlayInfo_SE.status = 0u;
    gMPlayInfo_SE.song_id = TCG_SONG_NONE;
}

/* @va 0x0200C8DC @status AUDIO_PORT_HOST_STUB */
void m4aMPlayContinue(TcgMPlayInfo *mplayInfo)
{
    if (mplayInfo != 0) {
        mplayInfo->status = (u16)(mplayInfo->status & (u16)(~TCG_MPLAY_STATUS_PAUSE));
    }
}

/* @va 0x0200C8E8 @status AUDIO_PORT_HOST_STUB */
void m4aMPlayAllContinue(void)
{
    m4aMPlayContinue(&gMPlayInfo_BGM);
    m4aMPlayContinue(&gMPlayInfo_SE);
}

/* @va 0x0200C914 @status AUDIO_PORT_HOST_STUB */
void m4aMPlayFadeOut(TcgMPlayInfo *mplayInfo, u16 speed)
{
    if (mplayInfo != 0 && (mplayInfo->status & TCG_MPLAY_STATUS_ACTIVE) != 0u) {
        mplayInfo->fade_frames = (speed > 0u) ? (u16)(speed * 16u) : 1u;
    }
}

/* @va 0x0200CAD0 @status AUDIO_PORT_HOST_STUB */
void m4aSoundVSyncOff(void)
{
    s_vsync_enabled = 0u;
}

/* @va 0x0200CAE4 @status AUDIO_PORT_HOST_STUB */
void m4aSoundVSyncOn(void)
{
    s_vsync_enabled = 1u;
}

#else

/* =========================================================================
 * NGPC Hardware Implementation: True-Stereo Z80 + T6W28 PSG Driver
 * ========================================================================= */

#include "../hw/ngpc_regs.h"
#include "../../build/gen_assets_v2/audio/tcg_z80_drv.h"
#include "../../build/gen_assets_v2/audio/tcg_audio_bank.h"

/*
 * Z80 Shared RAM Map (TLCS-900 view 0x7000..0x7FFF <-> Z80 0x0000..0x0FFF):
 *   0x7000..0x76FF : True-Stereo Z80 driver code (< 0x0700)
 *   0x7700..0x77B9 : Note divider (0x0700), Env (0x0780), Pan (0x07B0) LUTs
 *   0x7800..0x7BFF : Resident 26-SE bank (1,024 B, EU SE 11..36 -> IDs 1..26)
 *   0x7C00..0x7DFF : 4 x 128 B lock-free BGM ring buffers (Ch0..Ch3)
 *   0x7E00         : VAR_TICK_CNT   (incremented by 60.000 Hz Timer 3 IM 1 ISR)
 *   0x7E01         : VAR_BGM_ACTIVE (0=stopped/paused, 1=playing)
 *   0x7E02         : VAR_CMD_WR     (NMI command ring write index)
 *   0x7E03         : VAR_CMD_RD     (NMI command ring read index)
 *   0x7E04..0x7E07 : VAR_RING_RD[4] (Z80 consumer read index 0..127)
 *   0x7E08..0x7E0B : VAR_RING_WR[4] (TLCS-900 producer write index 0..127)
 *   0x7E20..0x7E9F : 4 BGM + 4 SFX channel state blocks
 *   0x7F00..0x7FFF : Z80 stack (SP = 0x1000)
 */
#define Z80_SFX_ADDR       ((volatile u8 *)(0x7000 + TCG_Z80_SFX_BASE))
#define Z80_RING_CH0       ((volatile u8 *)0x7C00)
#define Z80_BGM_ACTIVE     (*(volatile u8 *)0x7E01)
#define Z80_CMD_WR         (*(volatile u8 *)0x7E02)
#define Z80_CMD_RD         (*(volatile u8 *)0x7E03)
#define Z80_RING_RD        ((volatile u8 *)0x7E04)
#define Z80_RING_WR        ((volatile u8 *)0x7E08)
#define Z80_READY          (*(volatile u8 *)0x7E0C)

#define Z80_CMD_BGM_STOP   0x80u
#define Z80_CMD_BGM_START  0x81u
#define Z80_CMD_BGM_PAUSE  0x82u
#define Z80_CMD_BGM_RESUME 0x83u
#define Z80_CMD_MUTE_ALL   0x84u
#define Z80_CMD_SFX_STOP   0x85u
#define Z80_CMD_BGM_FADE   0x90u

#define Z80_RING_MASK      0x7Fu

/* Minimal BSS-only streaming state (~48 bytes total RAM) */
static u8  s_audio_ready;
static u8  s_bgm_streaming;
static u8  s_se30_active;
static u8  s_bgm_fade_last;
static u16 s_bgm_fade_total;
static u8  s_ch_done[4];
static u16 s_ch_base[4];
static u16 s_ch_len[4];
static u16 s_ch_loop[4];
static u16 s_ch_pos[4];

/* Atomic NMI command handshake: waits for Z80 NMI ISR to advance Z80_CMD_WR */
static void z80_send_cmd(u8 cmd)
{
    u8 prev_wr = Z80_CMD_WR;
    u16 wait;
    HW_Z80_COMM = cmd;
    HW_Z80_NMI = 1u;
    for (wait = 0u; wait < 2000u; ++wait) {
        if (Z80_CMD_WR != prev_wr) {
            break;
        }
    }
}

static void z80_wait_bgm_stopped(void)
{
    u16 wait;
    for (wait = 0u; wait < 24000u; ++wait) {
        if (Z80_BGM_ACTIVE == 0u && Z80_CMD_RD == Z80_CMD_WR) {
            break;
        }
        if ((wait & 0x00FFu) == 0u) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
        }
    }
}

/* Fill up to `count` bytes into 128-byte channel ring (hoisted pointer for NgpCraft codegen) */
static void bgm_fill_channel(u8 ch, u8 count)
{
    volatile u8 *ring_base;
    const u8 *src;
    u16 len;
    u16 loop_off;
    u16 pos;
    u8 wr;
    u8 i;

    if (s_ch_done[ch]) {
        return;
    }

    ring_base = Z80_RING_CH0 + ((u16)ch << 7);
    src = g_tcg_bgm_blob + s_ch_base[ch];
    len = s_ch_len[ch];
    loop_off = s_ch_loop[ch];
    pos = s_ch_pos[ch];
    wr = (u8)(Z80_RING_WR[ch] & Z80_RING_MASK);

    for (i = 0u; i < count; ++i) {
        u8 b;
        if (pos >= len) {
            if (loop_off != 0xFFFFu && loop_off < len) {
                pos = loop_off;
            } else {
                ring_base[wr] = 0x00u;
                wr = (u8)((wr + 1u) & Z80_RING_MASK);
                s_ch_done[ch] = 1u;
                break;
            }
        }
        b = src[pos];
        pos++;
        if (b == 0x00u && loop_off != 0xFFFFu && pos >= len) {
            pos = loop_off;
            b = src[pos];
            pos++;
        }
        ring_base[wr] = b;
        wr = (u8)((wr + 1u) & Z80_RING_MASK);
    }

    s_ch_pos[ch] = pos;
    Z80_RING_WR[ch] = wr;
}

static const TcgBgmSongDesc *find_bgm_desc(u16 eu_song_id)
{
    u8 i;
    for (i = 0u; i < TCG_BGM_SLOT_COUNT; ++i) {
        if (g_tcg_bgm_songs[i].eu_song_id == eu_song_id) {
            return &g_tcg_bgm_songs[i];
        }
    }
    return 0;
}

/* @va 0x0200C6F8 @status AUDIO_PORT_NGPC_Z80 */
void m4aSoundInit(void)
{
    u16 i;

    s_audio_ready = 0u;
    s_bgm_streaming = 0u;
    s_se30_active = 0u;
    s_bgm_fade_last = 0u;
    s_bgm_fade_total = 0u;
    s_sound_main_ticks = 0UL;
    s_last_se_triggered = TCG_SONG_NONE;

    gMPlayInfo_BGM.song_id = TCG_SONG_NONE;
    gMPlayInfo_BGM.status = 0u;
    gMPlayInfo_BGM.fade_frames = 0u;
    gMPlayInfo_BGM.player_idx = 0u;
    gMPlayInfo_BGM.reserved = 0u;

    gMPlayInfo_SE.song_id = TCG_SONG_NONE;
    gMPlayInfo_SE.status = 0u;
    gMPlayInfo_SE.fade_frames = 0u;
    gMPlayInfo_SE.player_idx = 2u;
    gMPlayInfo_SE.reserved = 0u;

    for (i = 0u; i < 4u; ++i) {
        s_ch_done[i] = 1u;
        s_ch_base[i] = 0u;
        s_ch_len[i] = 0u;
        s_ch_loop[i] = 0xFFFFu;
        s_ch_pos[i] = 0u;
    }

    /* 1. Halt Z80 and stop Timer 3 cleanly before writing shared RAM */
    HW_SOUNDCPU_CTRL = Z80_STOP;
    HW_TRUN = (u8)(HW_TRUN & (u8)(~0x08u));

    /* 2. Zero 4 KB Z80 RAM so no stale state survives warm resets */
    for (i = 0u; i < 4096u; ++i) {
        HW_Z80_RAM[i] = 0u;
        if ((i & 0x00FFu) == 0u) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
        }
    }

    /* 3. Upload True-Stereo Z80 T6W28 driver + LUTs (0x7000..0x77B9) */
    for (i = 0u; i < TCG_Z80_DRV_LEN; ++i) {
        HW_Z80_RAM[i] = g_tcg_z80_drv[i];
        if ((i & 0x00FFu) == 0u) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
        }
    }

    /* 4. Upload resident 26-SE bank (0x7800..0x7BFF) */
    for (i = 0u; i < TCG_Z80_SFX_BLOB_LEN; ++i) {
        Z80_SFX_ADDR[i] = g_tcg_sfx_z80_blob[i];
        if ((i & 0x00FFu) == 0u) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
        }
    }

    /*
     * 5. Configure Timer 3 -> 60.000 Hz Z80 IM 1 clock:
     *    Prescaler T16 (t3.mode = 2 -> 0x08) = 6,144,000 / 2048 = 3,000 Hz.
     *    TREG3 = 25 -> 120.000 Hz compare -> TO3 rising edge = 60.000 Hz.
     */
    HW_T23MOD = (u8)((HW_T23MOD & 0x33u) | 0x08u);
    HW_TFFCR  = (u8)((HW_TFFCR  & 0x0Fu) | 0xB0u);
    HW_TREG3  = 25u;
    HW_TRUN  |= 0x88u;

    /* 6. Enable T6W28 PSG, release Z80 from reset, and wait for Z80 cold-init ready flag */
    HW_SOUNDCPU_CTRL = Z80_START;
    for (i = 0u; i < 24000u; ++i) {
        if (Z80_READY == 0xA5u) {
            break;
        }
        if ((i & 0x00FFu) == 0u) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
        }
    }
    s_audio_ready = 1u;
}

/* @va 0x0200C770 @status AUDIO_PORT_NGPC_Z80 */
void m4aSoundMain(void)
{
    u8 ch;
    s_sound_main_ticks++;

    if (!s_audio_ready) {
        return;
    }

    if (gMPlayInfo_BGM.fade_frames > 0u) {
        gMPlayInfo_BGM.fade_frames--;
        if (gMPlayInfo_BGM.fade_frames == 0u) {
            s_bgm_streaming = 0u;
            s_bgm_fade_last = 0u;
            s_bgm_fade_total = 0u;
            gMPlayInfo_BGM.song_id = TCG_SONG_NONE;
            gMPlayInfo_BGM.status = 0u;
            z80_send_cmd(Z80_CMD_BGM_STOP);
            return;
        } else if (s_bgm_fade_total > 0u) {
            u16 elapsed = (u16)(s_bgm_fade_total - gMPlayInfo_BGM.fade_frames);
            u16 num = (u16)(elapsed * 15u);
            u8 att = 0u;
            while (num >= s_bgm_fade_total && att < 15u) {
                num = (u16)(num - s_bgm_fade_total);
                att = (u8)(att + 1u);
            }
            if (att != s_bgm_fade_last) {
                s_bgm_fade_last = att;
                z80_send_cmd((u8)(Z80_CMD_BGM_FADE | att));
            }
        }
    }

    if (!s_bgm_streaming || (gMPlayInfo_BGM.status & TCG_MPLAY_STATUS_PAUSE) != 0u) {
        return;
    }

    /* Refill each 128-byte BGM ring buffer whenever >= 32 bytes are free */
    for (ch = 0u; ch < 4u; ++ch) {
        u8 rd;
        u8 wr;
        u8 used;
        u8 free_b;
        if (s_ch_done[ch]) {
            continue;
        }
        rd = (u8)(Z80_RING_RD[ch] & Z80_RING_MASK);
        wr = (u8)(Z80_RING_WR[ch] & Z80_RING_MASK);
        used = (u8)((wr - rd) & Z80_RING_MASK);
        free_b = (u8)(127u - used);
        if (free_b >= 32u) {
            u8 to_write = (free_b > 48u) ? 48u : free_b;
            bgm_fill_channel(ch, to_write);
        }
    }
}

/* @va 0x0200C77C @status AUDIO_PORT_NGPC_Z80 */
void m4aSongNumStart(u16 n)
{
    u8 kind;
    if (!s_audio_ready) {
        return;
    }

    kind = tcg_song_kind(n);
    if (kind == 1u) {
        const TcgBgmSongDesc *song = find_bgm_desc(n);
        u8 ch;
        if (song == 0) {
            return;
        }
        s_bgm_streaming = 0u;
        z80_send_cmd(Z80_CMD_BGM_STOP);
        z80_wait_bgm_stopped();

        for (ch = 0u; ch < 4u; ++ch) {
            s_ch_base[ch] = song->ch[ch].off;
            s_ch_len[ch]  = song->ch[ch].len;
            s_ch_loop[ch] = song->ch[ch].loop_off;
            s_ch_pos[ch]  = 0u;
            s_ch_done[ch] = 0u;
            Z80_RING_RD[ch] = 0u;
            Z80_RING_WR[ch] = 0u;
            bgm_fill_channel(ch, 96u);
        }

        gMPlayInfo_BGM.song_id = n;
        gMPlayInfo_BGM.status = TCG_MPLAY_STATUS_ACTIVE;
        gMPlayInfo_BGM.fade_frames = 0u;
        s_bgm_fade_last = 0u;
        s_bgm_fade_total = 0u;
        s_bgm_streaming = 1u;
        z80_send_cmd(Z80_CMD_BGM_START);
    } else if (kind == 2u) {
        u8 sfx_cmd = (u8)(n - (TCG_SE_MIN - 1u)); /* SE 11..36 -> Z80 cmd 1..26 */
        gMPlayInfo_SE.song_id = n;
        gMPlayInfo_SE.status = TCG_MPLAY_STATUS_ACTIVE;
        gMPlayInfo_SE.fade_frames = 0u;
        s_last_se_triggered = n;
        if (n == TCG_SE_30) {
            s_se30_active = 1u;
        }
        z80_send_cmd(sfx_cmd);
    }
}

/* @va 0x0200C7A8 @status AUDIO_PORT_NGPC_Z80 */
void m4aSongNumStartOrChange(u16 n)
{
    u8 kind = tcg_song_kind(n);
    if (kind == 1u) {
        if (gMPlayInfo_BGM.song_id != n ||
            (gMPlayInfo_BGM.status & TCG_MPLAY_STATUS_ACTIVE) == 0u ||
            (gMPlayInfo_BGM.status & TCG_MPLAY_STATUS_PAUSE) != 0u) {
            m4aSongNumStart(n);
        }
    } else if (kind == 2u) {
        if (gMPlayInfo_SE.song_id != n ||
            (gMPlayInfo_SE.status & TCG_MPLAY_STATUS_ACTIVE) == 0u ||
            (gMPlayInfo_SE.status & TCG_MPLAY_STATUS_PAUSE) != 0u) {
            m4aSongNumStart(n);
        }
    }
}

/* @va 0x0200C7F4 @status AUDIO_PORT_NGPC_Z80 */
void m4aSongNumStartOrContinue(u16 n)
{
    u8 kind = tcg_song_kind(n);
    if (kind == 1u) {
        if (gMPlayInfo_BGM.song_id != n ||
            (gMPlayInfo_BGM.status & TCG_MPLAY_STATUS_ACTIVE) == 0u) {
            m4aSongNumStart(n);
        } else if ((gMPlayInfo_BGM.status & TCG_MPLAY_STATUS_PAUSE) != 0u) {
            m4aMPlayContinue(&gMPlayInfo_BGM);
        }
    } else if (kind == 2u) {
        if (gMPlayInfo_SE.song_id != n ||
            (gMPlayInfo_SE.status & TCG_MPLAY_STATUS_ACTIVE) == 0u) {
            m4aSongNumStart(n);
        } else if ((gMPlayInfo_SE.status & TCG_MPLAY_STATUS_PAUSE) != 0u) {
            m4aMPlayContinue(&gMPlayInfo_SE);
        }
    }
}

/* @va 0x0200C848 @status AUDIO_PORT_NGPC_Z80 */
void m4aSongNumStop(u16 n)
{
    u8 kind;
    if (!s_audio_ready) {
        return;
    }
    kind = tcg_song_kind(n);
    if (kind == 1u && gMPlayInfo_BGM.song_id == n) {
        gMPlayInfo_BGM.status = (u16)(gMPlayInfo_BGM.status | TCG_MPLAY_STATUS_PAUSE);
        gMPlayInfo_BGM.fade_frames = 0u;
        z80_send_cmd(Z80_CMD_BGM_PAUSE);
    } else if (kind == 2u && (gMPlayInfo_SE.song_id == n || (n == TCG_SE_30 && s_se30_active != 0u))) {
        gMPlayInfo_SE.status = 0u;
        gMPlayInfo_SE.song_id = TCG_SONG_NONE;
        if (n == TCG_SE_30) {
            s_se30_active = 0u;
        }
        z80_send_cmd(Z80_CMD_SFX_STOP);
    }
}

/* @va 0x0200C87C @status AUDIO_PORT_NGPC_Z80 */
void m4aSongNumContinue(u16 n)
{
    u8 kind = tcg_song_kind(n);
    if (kind == 1u && gMPlayInfo_BGM.song_id == n) {
        m4aMPlayContinue(&gMPlayInfo_BGM);
    } else if (kind == 2u && gMPlayInfo_SE.song_id == n) {
        m4aMPlayContinue(&gMPlayInfo_SE);
    }
}

/* @va 0x0200C8B0 @status AUDIO_PORT_NGPC_Z80 */
void m4aMPlayAllStop(void)
{
    if (!s_audio_ready) {
        return;
    }
    gMPlayInfo_BGM.status = (u16)(gMPlayInfo_BGM.status | TCG_MPLAY_STATUS_PAUSE);
    gMPlayInfo_BGM.fade_frames = 0u;
    gMPlayInfo_SE.status = 0u;
    gMPlayInfo_SE.song_id = TCG_SONG_NONE;
    s_se30_active = 0u;
    s_bgm_fade_last = 0u;
    s_bgm_fade_total = 0u;
    z80_send_cmd(Z80_CMD_BGM_PAUSE);
    z80_send_cmd(Z80_CMD_SFX_STOP);
}

/* @va 0x0200C8DC @status AUDIO_PORT_NGPC_Z80 */
void m4aMPlayContinue(TcgMPlayInfo *mplayInfo)
{
    if (!s_audio_ready || mplayInfo == 0) {
        return;
    }
    if ((mplayInfo->status & TCG_MPLAY_STATUS_PAUSE) != 0u) {
        mplayInfo->status = (u16)(mplayInfo->status & (u16)(~TCG_MPLAY_STATUS_PAUSE));
        if (mplayInfo == &gMPlayInfo_BGM && s_bgm_streaming) {
            z80_send_cmd(Z80_CMD_BGM_RESUME);
        }
    }
}

/* @va 0x0200C8E8 @status AUDIO_PORT_NGPC_Z80 */
void m4aMPlayAllContinue(void)
{
    m4aMPlayContinue(&gMPlayInfo_BGM);
    m4aMPlayContinue(&gMPlayInfo_SE);
}

/* @va 0x0200C914 @status AUDIO_PORT_NGPC_Z80 */
void m4aMPlayFadeOut(TcgMPlayInfo *mplayInfo, u16 speed)
{
    u16 frames;
    if (!s_audio_ready || mplayInfo == 0) {
        return;
    }
    if ((mplayInfo->status & TCG_MPLAY_STATUS_ACTIVE) != 0u) {
        frames = (speed > 0u) ? (u16)(speed * 16u) : 1u;
        mplayInfo->fade_frames = frames;
        if (mplayInfo == &gMPlayInfo_BGM) {
            s_bgm_fade_total = frames;
            s_bgm_fade_last = 0u;
        }
    }
}

/* @va 0x0200CAD0 @status AUDIO_PORT_NGPC_Z80 */
void m4aSoundVSyncOff(void)
{
    if (!s_audio_ready) {
        return;
    }
    z80_send_cmd(Z80_CMD_BGM_PAUSE);
}

/* @va 0x0200CAE4 @status AUDIO_PORT_NGPC_Z80 */
void m4aSoundVSyncOn(void)
{
    if (!s_audio_ready) {
        return;
    }
    if (s_bgm_streaming && (gMPlayInfo_BGM.status & TCG_MPLAY_STATUS_PAUSE) == 0u) {
        z80_send_cmd(Z80_CMD_BGM_RESUME);
    }
}

#endif

u16 tcg_sound_current_bgm(void)
{
    return gMPlayInfo_BGM.song_id;
}

u16 tcg_sound_last_se(void)
{
    return s_last_se_triggered;
}

u32 tcg_sound_main_ticks(void)
{
    return s_sound_main_ticks;
}
