/*
 * sn_tcg_bridge.c - Sonic Devanced <-> Tiny Chao Garden v2 Integration Bridge.
 *
 * Bridges Sonic Devanced's main loop, unified CS1 F16_B32/F16_B33 flash journal
 * (SNDV v4 + SNTA v1 + TCG2 v2), shared RAM overlay, K2GE VRAM, and Z80 audio
 * driver cleanly into the full Oracle-First Tiny Chao Garden v2 core.
 */
#include "sn_tcg_bridge.h"

#ifndef SN_HOST_TEST
#include "../hw/ngpc_regs.h"
#include "../audio/sn_sfx.h"
#include "k2ge_stream.h"
#include "spr_render.h"
#include "ui_overlay.h"

#include "../../external/tcg_ngpc/src/v2/tcg_core.h"
#include "../../external/tcg_ngpc/src/v2/tcg_host.h"
#include "../../external/tcg_ngpc/src/v2/tcg_main.h"
#include "../../external/tcg_ngpc/src/v2/tcg_save_v2.h"
#include "../../external/tcg_ngpc/src/v2/ngpc/tcg_ngpc_camera.h"
#include "../../external/tcg_ngpc/src/v2/ngpc/tcg_ngpc_pacer.h"
#include "../../external/tcg_ngpc/src/v2/ngpc/tcg_ngpc_input.h"
#include "../../external/tcg_ngpc/src/v2/ngpc/tcg_ngpc_k2ge.h"
#include "../../external/tcg_ngpc/src/v2/ngpc/tcg_ngpc_world.h"
#include "../../external/tcg_ngpc/include/tcg_garden_variant.h"
#endif

/* Verbatim EU sector byte offsets (matching external/tcg_ngpc/src/v2/tcg_core.h) */
#define EU_OFF_CHECKSUM     0x000u
#define EU_OFF_MAGIC        0x002u
#define EU_OFF_PREV_SCORE   0x008u
#define EU_OFF_RINGS        0x00Cu
#define EU_OFF_CHAO_STATE   0x058u
#define EU_OFF_EGG_STATE    0x059u
#define EU_OFF_RINGS_BE     0x064u
#define EU_OFF_CHAO_NAME    0x06Au
#define EU_OFF_CHAO_MOOD    0x073u
#define EU_OFF_CHAO_BELLY   0x074u
#define EU_OFF_CHAO_EXP     0x078u
#define EU_OFF_CHAO_GRADES  0x080u
#define EU_OFF_CHAO_LEVELS  0x088u
#define EU_OFF_CHAO_PTS_BE  0x090u
#define EU_OFF_CHAO_AGE     0x0D0u
#define EU_OFF_CHAO_TYPE    0x0D8u
#define EU_OFF_CHAO_GARDEN  0x0D9u
#define EU_OFF_CHAO_HAP_BE  0x0DAu
#define EU_OFF_CHAO_LIFE_BE 0x0E2u
#define EU_OFF_CHAO_RP_BE   0x100u
#define EU_OFF_CHAO_SF_BE   0x104u
#define EU_OFF_CHAO_ALN_BE  0x108u
#define EU_OFF_CHAO_MAG_BE  0x118u
#define EU_OFF_CHAO_COLOR   0x130u
#define EU_OFF_CHAO_MONO    0x131u
#define EU_OFF_CHAO_JEWEL   0x132u
#define EU_OFF_CHAO_SHINY   0x133u

static void wr16_le(sn_u8 *p, sn_u16 v) {
    p[0] = (sn_u8)(v & 0xFFu);
    p[1] = (sn_u8)(v >> 8);
}

static void wr32_le(sn_u8 *p, sn_u32 v) {
    p[0] = (sn_u8)(v & 0xFFUL);
    p[1] = (sn_u8)((v >> 8) & 0xFFUL);
    p[2] = (sn_u8)((v >> 16) & 0xFFUL);
    p[3] = (sn_u8)((v >> 24) & 0xFFUL);
}

static void wr32_be(sn_u8 *p, sn_u32 v) {
    p[0] = (sn_u8)((v >> 24) & 0xFFUL);
    p[1] = (sn_u8)((v >> 16) & 0xFFUL);
    p[2] = (sn_u8)((v >> 8) & 0xFFUL);
    p[3] = (sn_u8)(v & 0xFFUL);
}

/*
 * Normalize verbatim EU 0x858 save sector before flash commit:
 *   - Syncs prev_score = live_rings so future Sonic Devanced act clears add ONLY
 *     newly earned rings (never double-counting and never losing rings after spending)
 *   - Syncs both LE rings (+0x0C) and BE rings (+0x64)
 *   - Recomputes EU sector CRC-16/X-25 over offsets 0x002..0x857
 */
void sn_tcg_v2_prepare_sector_for_save(sn_u8 *sector, sn_u32 live_rings) {
    sn_u16 crc;
    if (!sector) {
        return;
    }
    if (live_rings > SN_SAVE_RING_BANK_MAX) {
        live_rings = SN_SAVE_RING_BANK_MAX;
    }
    wr16_le(sector + EU_OFF_MAGIC, SN_TCG2_EU_MAGIC);
    wr32_le(sector + EU_OFF_PREV_SCORE, live_rings);
    wr32_le(sector + EU_OFF_RINGS, live_rings);
    wr32_be(sector + EU_OFF_RINGS_BE, live_rings);
    crc = sn_tcg2_calc_sector_crc(sector);
    wr16_le(sector + EU_OFF_CHECKSUM, crc);
}

/*
 * Mirror live TCG v2 ring wallet and Chao/Egg summary fields into Sonic Devanced's
 * SNDV v4 SnSaveData record so both SNDV v4 and TCG2 v2 stay in exact lockstep.
 */
void sn_tcg_v2_sync_from_core(const sn_u8 *sector, sn_u32 live_rings, SnSaveData *dst) {
    sn_u8 flags = 0u;
    sn_u16 i;

    if (!sector || !dst) {
        return;
    }
    if (live_rings > SN_SAVE_RING_BANK_MAX) {
        live_rings = SN_SAVE_RING_BANK_MAX;
    }
    dst->ring_bank = live_rings;

    if (sector[EU_OFF_CHAO_STATE] != 0xFFu) {
        flags = (sn_u8)(flags | SN_SAVE_FLAG_CHAO_PRESENT);
    }
    if (sector[EU_OFF_EGG_STATE] != 0xFFu) {
        flags = (sn_u8)(flags | SN_SAVE_FLAG_EGG_PRESENT);
    }
    dst->chao_flags = flags;

    /* Mirror SNDV v4 Chao fields (matching chao-bridge/ngpc_tcg.py gba_sector_to_sndv_v4) */
    for (i = 0u; i < SN_SAVE_CHAO_BYTES; ++i) {
        dst->chao_raw[i] = 0u;
    }
    if ((flags & SN_SAVE_FLAG_CHAO_PRESENT) != 0u) {
        for (i = 0u; i < 7u; ++i) dst->chao_raw[0x00u + i] = sector[EU_OFF_CHAO_NAME + i];
        dst->chao_raw[0x07u] = sector[EU_OFF_CHAO_MOOD];
        dst->chao_raw[0x08u] = sector[EU_OFF_CHAO_BELLY];
        for (i = 0u; i < 5u; ++i) dst->chao_raw[0x09u + i] = sector[EU_OFF_CHAO_EXP + i];
        for (i = 0u; i < 5u; ++i) dst->chao_raw[0x0Eu + i] = sector[EU_OFF_CHAO_GRADES + i];
        for (i = 0u; i < 5u; ++i) dst->chao_raw[0x13u + i] = sector[EU_OFF_CHAO_LEVELS + i];
        for (i = 0u; i < 10u; ++i) dst->chao_raw[0x18u + i] = sector[EU_OFF_CHAO_PTS_BE + i];
        for (i = 0u; i < 4u; ++i) dst->chao_raw[0x22u + i] = sector[EU_OFF_CHAO_AGE + i];
        dst->chao_raw[0x26u] = sector[EU_OFF_CHAO_TYPE];
        dst->chao_raw[0x27u] = sector[EU_OFF_CHAO_GARDEN];
        dst->chao_raw[0x28u] = sector[EU_OFF_CHAO_HAP_BE + 0u];
        dst->chao_raw[0x29u] = sector[EU_OFF_CHAO_HAP_BE + 1u];
        for (i = 0u; i < 4u; ++i) dst->chao_raw[0x2Au + i] = sector[EU_OFF_CHAO_LIFE_BE + i];
        for (i = 0u; i < 4u; ++i) dst->chao_raw[0x2Eu + i] = sector[EU_OFF_CHAO_RP_BE + i];
        for (i = 0u; i < 4u; ++i) dst->chao_raw[0x32u + i] = sector[EU_OFF_CHAO_SF_BE + i];
        for (i = 0u; i < 4u; ++i) dst->chao_raw[0x36u + i] = sector[EU_OFF_CHAO_ALN_BE + i];
        for (i = 0u; i < 4u; ++i) dst->chao_raw[0x3Au + i] = sector[EU_OFF_CHAO_MAG_BE + i];
        dst->chao_raw[0x3Eu] = sector[EU_OFF_CHAO_COLOR];
        dst->chao_raw[0x3Fu] = sector[EU_OFF_CHAO_MONO];
        dst->chao_raw[0x40u] = sector[EU_OFF_CHAO_JEWEL];
        dst->chao_raw[0x41u] = sector[EU_OFF_CHAO_SHINY];
        dst->chao_raw[0x42u] = 0u; /* ORIGIN_NGPC */
    }
    dst->garden_raw[0x0Cu] = sector[EU_OFF_EGG_STATE];
}

#ifndef SN_HOST_TEST

#define HW_RTC_SEC    (*(volatile u8 *)0x0096)
#define HW_RTC_MIN    (*(volatile u8 *)0x0095)
#define HW_RTC_HOUR   (*(volatile u8 *)0x0094)
#define HW_RTC_DAY    (*(volatile u8 *)0x0093)

/* Transient TCG bridge structs placed inside the 400 B tail of sn_ram_overlay.asm */
typedef struct SnTcgBridgeRam {
    TcgNgpcWorld     world;
    TcgNgpcK2geState k2ge;
    TcgNgpcCamera    camera;
    TcgNgpcPacer     pacer;
    TcgNgpcInputCtx  input;
} SnTcgBridgeRam;

extern sn_u8          g_sn_overlay_base[6400];
extern SnTcgBridgeRam g_tcg_bridge_ram;

/* Compile-time size proofs against sn_ram_overlay.asm slot budgets */
typedef char sn_chk_tcg_core_sz[(sizeof(TcgCoreState) <= 6000u) ? 1 : -1];
typedef char sn_chk_tcg_br_sz[(sizeof(SnTcgBridgeRam) <= 400u) ? 1 : -1];

static SnSaveData      *s_host_save;
static volatile sn_u32 *s_host_vblank_cnt;
static volatile sn_u8  *s_host_power_off;
static SnTcgShutdownFn  s_host_shutdown;
static sn_u8            s_tcg_active;
static sn_u8            s_tcg_in_shutdown;
static sn_u32           s_last_saved_rings;
static sn_u8            s_last_saved_chao;
static sn_u8            s_last_saved_egg;
static sn_u8            s_seen_chao_state;
static sn_u8            s_seen_egg_state;
static sn_u8            s_has_saved_once;
static sn_u32           s_jrn_io_seq;
static sn_u8            s_jrn_io_slot;
static s16              s_cam_fx;
static s16              s_cam_fy;
static u8               s_cam_mode;
static u8               s_pacer_render;

/* Called by external/tcg_ngpc/src/v2/tcg_save_v2.c under -DTCG_EMBEDDED=1 */
u8 sn_tcg_embedded_journal_load(TcgCoreState *core) {
    s_jrn_io_seq = 0UL;
    s_jrn_io_slot = 0xFFu;

    core->journal.sequence = 0ul;
    core->journal.current_slot = TCG_JRN_SLOT_NONE;
    core->journal.legacy_erased = 0u;
    core->journal.ready = 1u;

    if (sn_tcg2_save_load(core->save_sector, &s_jrn_io_seq, &s_jrn_io_slot) != 0u) {
        core->journal.sequence = s_jrn_io_seq;
        core->journal.current_slot = s_jrn_io_slot;
        core->save_slot = s_jrn_io_slot;
        core->save_count = tcg_rd_u32_le(core->save_sector + TCG_SAV_OFF_SAVE_COUNT);
        return 1u;
    }
    return 0u;
}

/* Called by external/tcg_ngpc/src/v2/tcg_save_v2.c under -DTCG_EMBEDDED=1 */
u8 sn_tcg_embedded_journal_write(TcgCoreState *core) {
    sn_u8 ok;

    s_jrn_io_seq = core->journal.sequence;
    s_jrn_io_slot = core->journal.current_slot;

    sn_tcg_v2_prepare_sector_for_save(core->save_sector, core->rings);
    ok = sn_tcg2_save_write(core->save_sector, &s_jrn_io_seq, &s_jrn_io_slot);
    if (ok != 0u) {
        core->journal.sequence = s_jrn_io_seq;
        core->journal.current_slot = s_jrn_io_slot;
        core->save_slot = s_jrn_io_slot;
        s_last_saved_rings = core->rings;
        s_last_saved_chao = core->save_sector[TCG_SAV_OFF_CHAO_STATE];
        s_last_saved_egg = core->save_sector[TCG_SAV_OFF_EGG_STATE];
        s_has_saved_once = 1u;
        if (s_host_save != 0) {
            s_host_save->valid = 1u;
            sn_tcg_v2_sync_from_core(core->save_sector, core->rings, s_host_save);
            (void)sn_save_v2_write(s_host_save);
        }
    }
    return ok;
}

static u8 bridge_journal_load(void *ctx, TcgCoreState *core) {
    (void)ctx;
    return sn_tcg_embedded_journal_load(core);
}

static u8 bridge_journal_write(void *ctx, TcgCoreState *core) {
    (void)ctx;
    return sn_tcg_embedded_journal_write(core);
}

static void bridge_check_power_shutdown(void) {
    if (s_tcg_in_shutdown != 0u) {
        return;
    }
    if (((s_host_power_off != 0 && *s_host_power_off != 0u) || HW_USR_SHUTDOWN != 0u) &&
        sn_save_v2_is_busy() == 0u) {
        s_tcg_in_shutdown = 1u;
        __asm(" di");
        HW_USR_SHUTDOWN = 0u;
        HW_WATCHDOG = WATCHDOG_CLEAR;
        if (s_tcg_active != 0u) {
            /* Commit live Chao Garden + ring wallet safely before powering off */
            HW_SOUNDCPU_CTRL = Z80_STOP;
            g_tcg_core.save_count = (g_tcg_core.save_count + 1ul) & 0xFFFFFFFFul;
            tcg_wr_u32_le(g_tcg_core.save_sector + TCG_SAV_OFF_SAVE_COUNT, g_tcg_core.save_count);
            tcg_wr_u32_le(g_tcg_core.save_sector + TCG_SAV_OFF_RNG_SEED, g_tcg_core.rng_state);
            (void)sn_tcg_embedded_journal_write(&g_tcg_core);
        }
        if (s_host_shutdown != 0) {
            s_host_shutdown();
        }
        for (;;) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
        }
    }
}

static u16 bridge_read_keyinput(void *ctx) {
    (void)ctx;
    return tcg_ngpc_input_read_keyinput(&g_tcg_bridge_ram.input, HW_JOYPAD);
}

static u32 bridge_read_rtc_seed(void *ctx) {
    u32 seed;
    u32 vb = (s_host_vblank_cnt != 0) ? *s_host_vblank_cnt : 0ul;
    (void)ctx;
    seed = ((u32)HW_RTC_DAY << 24)
         | ((u32)HW_RTC_HOUR << 16)
         | ((u32)HW_RTC_MIN << 8)
         | (u32)HW_RTC_SEC;
    seed = (u32)(seed ^ ((u32)HW_RAS_V << 12) ^ vb ^ 0x5A3C96A5ul);
    return seed;
}

static void bridge_vblank_wait(void *ctx) {
    (void)ctx;
    HW_WATCHDOG = WATCHDOG_CLEAR;
    bridge_check_power_shutdown();
}

static void bridge_soft_reset(void *ctx, u8 flags) {
    (void)ctx;
    (void)flags;
    g_tcg_core.soft_reset_requested = 1u;
}

static void bridge_io_write16(void *ctx, u16 reg_off, u16 value) {
    (void)ctx;
    tcg_ngpc_k2ge_on_io_write(&g_tcg_bridge_ram.k2ge, reg_off, value);
}

static void bridge_pal_load_preset(void *ctx, u16 byte_off, u8 table_id, u8 pal_idx) {
    (void)ctx;
    (void)byte_off;
    if (table_id == 0u) {
        tcg_ngpc_k2ge_set_chao_pal(&g_tcg_bridge_ram.k2ge, pal_idx);
    } else {
        u8 twotone = (pal_idx != 0u) ? 1u : 0u;
        tcg_ngpc_k2ge_set_egg_pal(&g_tcg_bridge_ram.k2ge, pal_idx, twotone);
    }
}

static void bridge_wait_one_vblank(void) {
    u32 start_vb = (s_host_vblank_cnt != 0) ? *s_host_vblank_cnt : 0ul;
    while (s_host_vblank_cnt != 0 && *s_host_vblank_cnt == start_vb) {
        HW_WATCHDOG = WATCHDOG_CLEAR;
        bridge_check_power_shutdown();
    }
}

static void bridge_zero_overlay(void) {
    sn_u16 i;
    for (i = 0u; i < 6400u; ++i) {
        if ((i & 0x01FFu) == 0u) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
        }
        g_sn_overlay_base[i] = 0u;
    }
}

/* Frequent silent flash commit for transitions (hatch, shop buy, minigame/rename return)
 * Uses m4aSoundVSyncOff/On (without m4aMPlayAllStop) so Garden BGM resumes seamlessly. */
static void bridge_autosave_if_needed(TcgCoreState *core, sn_u8 force) {
    sn_u8 cur_chao = core->save_sector[TCG_SAV_OFF_CHAO_STATE];
    sn_u8 cur_egg = core->save_sector[TCG_SAV_OFF_EGG_STATE];
    if (force == 0u &&
        s_has_saved_once != 0u &&
        core->rings == s_last_saved_rings &&
        cur_chao == s_last_saved_chao &&
        cur_egg == s_last_saved_egg) {
        return;
    }
    core->save_count = (core->save_count + 1ul) & 0xFFFFFFFFul;
    tcg_wr_u32_le(core->save_sector + TCG_SAV_OFF_SAVE_COUNT, core->save_count);
    tcg_wr_u32_le(core->save_sector + TCG_SAV_OFF_RNG_SEED, core->rng_state);
    m4aSoundVSyncOff();
    (void)sn_tcg_embedded_journal_write(core);
    m4aSoundVSyncOn();
}

void sn_tcg_bridge_enter(
    SnSaveData *save,
    volatile sn_u32 *vblank_count,
    volatile sn_u8 *power_off_req,
    SnTcgShutdownFn shutdown_fn
) {
    TcgPlatformOps ops;
    const TcgGardenVariant *gv;
    u32 seed;
    u32 prev_rings_on_load;
    u8  prev_screen;
    u8  prev_shop_open;

    if (!save || !vblank_count) {
        return;
    }

    s_host_save = save;
    s_host_vblank_cnt = vblank_count;
    s_host_power_off = power_off_req;
    s_host_shutdown = shutdown_fn;
    s_tcg_active = 0u;
    s_tcg_in_shutdown = 0u;
    s_has_saved_once = 0u;

    /* 1. Stop Sonic Devanced Z80 audio and blank display before swapping VRAM/RAM */
    sn_bgm_stop();
    sn_sfx_mute();
    HW_SOUNDCPU_CTRL = Z80_STOP;

    bridge_wait_one_vblank();
    HW_WIN_W = 0u;
    HW_WIN_H = 0u;
    HW_WIN_X = 0u;
    HW_WIN_Y = 0u;
    HW_SPR_OFS_X = 0u;
    HW_SPR_OFS_Y = 0u;
    spr_render_hide_all();
    ui_overlay_clear();
    k2ge_stream_clear_scr1();

    /* Wait until Confirm button is released so Garden does not click immediately on entry */
    while ((HW_JOYPAD & (PAD_A | PAD_B | PAD_OPTION)) != 0u) {
        bridge_wait_one_vblank();
    }

    /* 2. Zero shared RAM overlay and initialize TCG v2 runtime + NGPC backend */
    bridge_zero_overlay();
    g_tcg_core.ngpc_mode = 1u;

    tcg_host_reset_ops();
    ops = *tcg_host_get_ops();
    ops.user_ctx = 0;
    ops.read_keyinput = bridge_read_keyinput;
    ops.read_rtc_seed = bridge_read_rtc_seed;
    ops.vblank_wait = bridge_vblank_wait;
    ops.soft_reset = bridge_soft_reset;
    ops.io_write16 = bridge_io_write16;
    ops.pal_load_preset = bridge_pal_load_preset;
    ops.journal_load = bridge_journal_load;
    ops.journal_write = bridge_journal_write;
    tcg_host_set_ops(&ops);

    seed = bridge_read_rtc_seed(0);
    tcg_host_set_config_override(save->ring_bank, 1ul, seed);

    tcg_ngpc_input_init(&g_tcg_bridge_ram.input);
    tcg_ngpc_camera_init(&g_tcg_bridge_ram.camera);
    tcg_ngpc_k2ge_init(&g_tcg_bridge_ram.k2ge);

    gv = tcg_garden_variant_active();
    if (gv != 0 && gv->init_world != 0) {
        gv->init_world(
            &g_tcg_bridge_ram.world,
            &g_tcg_core,
            &g_tcg_bridge_ram.input,
            &g_tcg_bridge_ram.k2ge
        );
    }

    /* 3. Boot TCG v2 core (loads TCG2 flash, adds Sonic ring_bank delta, starts TCG Z80 audio) */
    tcg_v2_game_init(&g_tcg_core);
    prev_rings_on_load = tcg_rd_u32_le(g_tcg_core.save_sector + TCG_SAV_OFF_RINGS);
    s_last_saved_rings = prev_rings_on_load;
    s_last_saved_chao = g_tcg_core.save_sector[TCG_SAV_OFF_CHAO_STATE];
    s_last_saved_egg = g_tcg_core.save_sector[TCG_SAV_OFF_EGG_STATE];
    s_seen_chao_state = s_last_saved_chao;
    s_seen_egg_state = s_last_saved_egg;
    s_has_saved_once = (g_tcg_core.journal.current_slot != TCG_JRN_SLOT_NONE) ? 1u : 0u;
    s_tcg_active = 1u;

    /* If Sonic transferred new rings into the garden (or brand-new garden), commit immediately
     * so even an immediate power-off preserves the transferred rings and initial egg. */
    if (s_has_saved_once == 0u || g_tcg_core.rings != prev_rings_on_load) {
        bridge_autosave_if_needed(&g_tcg_core, 1u);
    }

    g_tcg_core.main.main_cb = tcg_v2_garden_init;
    g_tcg_core.main.main_cb_va = TCG_VA_GARDEN_INIT;
    gv->sync_screen(&g_tcg_bridge_ram.world, &g_tcg_core);
    tcg_v2_agb_main_step(&g_tcg_core);
    gv->sync_screen(&g_tcg_bridge_ram.world, &g_tcg_core);

    /* Open full 160x152 K2GE window for Tiny Chao Garden */
    bridge_wait_one_vblank();
    HW_WIN_X = 0u;
    HW_WIN_Y = 0u;
    HW_WIN_W = 160u;
    HW_WIN_H = 152u;
    tcg_ngpc_pacer_init(&g_tcg_bridge_ram.pacer, *s_host_vblank_cnt);

    prev_screen = g_tcg_bridge_ram.world.active_screen;
    prev_shop_open = 0u;

    /* 4. Main 60 Hz TCG v2 loop until SAVE & EXIT or A+B+OPTION soft-reset */
    while (g_tcg_core.soft_reset_requested == 0u) {
        u32 cur_vb = *s_host_vblank_cnt;

        HW_WATCHDOG = WATCHDOG_CLEAR;
        bridge_check_power_shutdown();
        if (cur_vb == g_tcg_bridge_ram.pacer.last_vblank) {
            continue;
        }
        tcg_ngpc_k2ge_vblank_commit();

        (void)tcg_ngpc_pacer_latch(&g_tcg_bridge_ram.pacer, cur_vb);
        while (g_tcg_core.soft_reset_requested == 0u &&
               tcg_ngpc_pacer_consume(&g_tcg_bridge_ram.pacer, &s_pacer_render) != 0u) {
            u8 opt_open;
            u8 opt_cur;
            u32 prev_va = g_tcg_core.main.main_cb_va;
            u8 cur_screen;
            u8 cur_shop_open;

            gv->sync_screen(&g_tcg_bridge_ram.world, &g_tcg_core);
            tcg_v2_agb_main_step(&g_tcg_core);
            if (g_tcg_core.main.main_cb_va != prev_va) {
                gv->sync_screen(&g_tcg_bridge_ram.world, &g_tcg_core);
            }

            /* Edge-triggered auto-save on minigame/rename return, completed hatch, or shop close.
             * Always advance s_seen_* on the edge so a flash error can NEVER cause a per-frame retry loop. */
            cur_screen = g_tcg_bridge_ram.world.active_screen;
            cur_shop_open = (g_tcg_core.garden.shop_boundary_x > 11) ? 1u : 0u;
            if (g_tcg_core.soft_reset_requested == 0u) {
                if (prev_screen != TCG_WORLD_SCR_GARDEN && cur_screen == TCG_WORLD_SCR_GARDEN) {
                    s_seen_chao_state = g_tcg_core.save_sector[TCG_SAV_OFF_CHAO_STATE];
                    s_seen_egg_state = g_tcg_core.save_sector[TCG_SAV_OFF_EGG_STATE];
                    bridge_autosave_if_needed(&g_tcg_core, 1u);
                } else if (cur_screen == TCG_WORLD_SCR_GARDEN &&
                           (g_tcg_core.main.state_flags & TCG_MAIN_FLAG_FADING) == 0u) {
                    sn_u8 cur_chao = g_tcg_core.save_sector[TCG_SAV_OFF_CHAO_STATE];
                    sn_u8 cur_egg = g_tcg_core.save_sector[TCG_SAV_OFF_EGG_STATE];
                    sn_u8 hatch_done = (sn_u8)(cur_egg == 0xFFu &&
                                               (s_seen_egg_state != 0xFFu || cur_chao != s_seen_chao_state));
                    sn_u8 egg_bought = (sn_u8)(cur_egg != 0xFFu && cur_egg != s_seen_egg_state);
                    sn_u8 shop_spent = (sn_u8)(prev_shop_open != 0u && cur_shop_open == 0u &&
                                               g_tcg_core.rings != s_last_saved_rings);
                    if (hatch_done != 0u || egg_bought != 0u) {
                        s_seen_chao_state = cur_chao;
                        s_seen_egg_state = cur_egg;
                        bridge_autosave_if_needed(&g_tcg_core, 0u);
                    } else if (shop_spent != 0u) {
                        s_seen_chao_state = cur_chao;
                        s_seen_egg_state = cur_egg;
                        bridge_autosave_if_needed(&g_tcg_core, 0u);
                    }
                }
            }
            prev_screen = cur_screen;
            prev_shop_open = cur_shop_open;

            gv->get_camera_focus(&g_tcg_bridge_ram.world, &g_tcg_core, &s_cam_fx, &s_cam_fy, &s_cam_mode);
            tcg_ngpc_camera_update(
                &g_tcg_bridge_ram.camera,
                s_cam_fx,
                s_cam_fy,
                s_cam_mode,
                g_tcg_core.garden.shop_boundary_x
            );
            opt_open = gv->opt_is_open(&g_tcg_bridge_ram.world);
            opt_cur = gv->opt_cursor(&g_tcg_bridge_ram.world);

            if (s_pacer_render != 0u) {
                tcg_ngpc_k2ge_set_overlays(
                    &g_tcg_bridge_ram.k2ge,
                    gv->stats_is_open(&g_tcg_bridge_ram.world),
                    gv->minigame_peek(&g_tcg_bridge_ram.world, &g_tcg_core)
                );
                tcg_ngpc_k2ge_render_frame(
                    &g_tcg_bridge_ram.k2ge,
                    &g_tcg_core,
                    &g_tcg_bridge_ram.camera,
                    opt_open,
                    opt_cur
                );
                tcg_ngpc_pacer_record_scanline(&g_tcg_bridge_ram.pacer, HW_RAS_V);
            }
        }
    }

    /* 5. Final save on exit if anything changed since last commit (covers A+B+OPTION exit too) */
    bridge_autosave_if_needed(&g_tcg_core, 0u);
    s_tcg_active = 0u;

    /* 6. Tear down TCG audio & VRAM cleanly, zero shared overlay, restore Sonic Devanced */
    m4aMPlayAllStop();
    HW_SOUNDCPU_CTRL = Z80_STOP;
    tcg_host_clear_config_override();

    bridge_wait_one_vblank();
    HW_WIN_W = 0u;
    HW_WIN_H = 0u;
    HW_WIN_X = 0u;
    HW_WIN_Y = 0u;
    HW_SPR_OFS_X = 0u;
    HW_SPR_OFS_Y = 0u;
    HW_SCR1_OFS_X = 0u;
    HW_SCR1_OFS_Y = 0u;
    HW_SCR2_OFS_X = 0u;
    HW_SCR2_OFS_Y = 0u;

    bridge_zero_overlay();

    sn_sfx_init();
    sn_bgm_set_enabled((sn_u8)(!save->bgm_off));
    k2ge_stream_init();
    spr_render_init();
    ui_overlay_init();
    ui_overlay_clear();

    while ((HW_JOYPAD & (PAD_A | PAD_B | PAD_OPTION)) != 0u) {
        bridge_wait_one_vblank();
    }

    s_host_save = (SnSaveData *)0;
    s_host_vblank_cnt = (volatile sn_u32 *)0;
    s_host_power_off = (volatile sn_u8 *)0;
    s_host_shutdown = (SnTcgShutdownFn)0;
}

#endif /* !SN_HOST_TEST */
