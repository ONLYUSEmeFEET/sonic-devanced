/*
 * tcg_standalone_main.c - Standalone 512 KiB NGPC Tiny Chao Garden entry point.
 *
 * Initializes NGPC hardware (K2GE, VBlank ISR, monochrome guard, Z80 sound via
 * m4aSoundInit, 2-bank 8 KiB flash at 0x278000-0x27FFFF, tcg_host_config),
 * wires lifted src/v2/ core callbacks, and executes the 60 Hz VBlank paced
 * simulation + cursor-follow 160x152 K2GE render loop.
 *
 * Under -DTCG_DEVTRACE=1, executes embedded corpus + soak verification and
 * writes canonical TCGDT v1 results into unused flash at 0x240000.
 *
 * Strict C89 compatible; zero C string literals inside src/v2/.
 */
#include "../../hw/ngpc_regs.h"
#include "../tcg_core.h"
#include "../tcg_host.h"
#include "../tcg_main.h"
#include "../tcg_save_v2.h"
#include "tcg_ngpc_camera.h"
#include "tcg_ngpc_pacer.h"
#include "tcg_ngpc_input.h"
#include "tcg_ngpc_flash.h"
#include "tcg_ngpc_k2ge.h"
#include "tcg_ngpc_world.h"
#include "tcg_ngpc_devtrace.h"
#include "../../../include/tcg_garden_variant.h"

#define HW_OS_VERSION (*(volatile u8 *)0x6F91)
#define HW_RTC_SEC    (*(volatile u8 *)0x0096)
#define HW_RTC_MIN    (*(volatile u8 *)0x0095)
#define HW_RTC_HOUR   (*(volatile u8 *)0x0094)
#define HW_RTC_DAY    (*(volatile u8 *)0x0093)

extern void tcg_hw_di(void);
extern void tcg_hw_ei(void);
extern void tcg_bios_shutdown(void);
extern void tcg_bios_sysfontset(void);

/* Ultra-lean NGPC backend BSS (< 270 bytes total) */
static volatile u32 s_vblank_count;
static volatile u8  s_shutdown_req;
static TcgNgpcCamera    s_camera;
static TcgNgpcPacer     s_pacer;
static TcgNgpcInputCtx  s_input;
static TcgNgpcK2geState s_k2ge;
static TcgNgpcWorld     s_world;

void __interrupt tcg_isr_none(void) {
}

void __interrupt tcg_isr_vblank(void) {
    HW_WATCHDOG = WATCHDOG_CLEAR;
    if (HW_USR_SHUTDOWN != 0u) {
        s_shutdown_req = 1u;
    }
    s_vblank_count = (u32)(s_vblank_count + 1ul);
}

static void check_power_shutdown(void) {
    if ((s_shutdown_req != 0u || HW_USR_SHUTDOWN != 0u) &&
        tcg_ngpc_flash_is_busy() == 0u) {
        m4aMPlayAllStop();
        tcg_bios_shutdown();
        for (;;) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
        }
    }
}

static u16 ngpc_read_keyinput(void *ctx) {
    (void)ctx;
    return tcg_ngpc_input_read_keyinput(&s_input, HW_JOYPAD);
}

static u32 ngpc_read_rtc_seed(void *ctx) {
    u32 seed;
    (void)ctx;
    seed = ((u32)HW_RTC_DAY << 24)
         | ((u32)HW_RTC_HOUR << 16)
         | ((u32)HW_RTC_MIN << 8)
         | (u32)HW_RTC_SEC;
    seed = (u32)(seed ^ ((u32)HW_RAS_V << 12) ^ s_vblank_count ^ 0x5A3C96A5ul);
    return seed;
}

static void ngpc_wait_one_vblank(void) {
    u32 start_vb = s_vblank_count;
    while (s_vblank_count == start_vb) {
        HW_WATCHDOG = WATCHDOG_CLEAR;
        check_power_shutdown();
    }
}

static void ngpc_vblank_wait(void *ctx) {
    (void)ctx;
    HW_WATCHDOG = WATCHDOG_CLEAR;
    check_power_shutdown();
}

static void ngpc_soft_reset(void *ctx, u8 flags) {
    (void)ctx;
    (void)flags;
    g_tcg_core.soft_reset_requested = 1u;
}

static void ngpc_io_write16(void *ctx, u16 reg_off, u16 value) {
    (void)ctx;
    tcg_ngpc_k2ge_on_io_write(&s_k2ge, reg_off, value);
}

static void ngpc_pal_load_preset(void *ctx, u16 byte_off, u8 table_id, u8 pal_idx) {
    (void)ctx;
    (void)byte_off;
    if (table_id == 0u) {
        tcg_ngpc_k2ge_set_chao_pal(&s_k2ge, pal_idx);
    } else {
        u8 twotone = (pal_idx != 0u) ? 1u : 0u;
        tcg_ngpc_k2ge_set_egg_pal(&s_k2ge, pal_idx, twotone);
    }
}

static void handle_monochrome_ngp(void) {
    u16 i;
    tcg_bios_sysfontset();
    HW_WIN_X = 0u;
    HW_WIN_Y = 0u;
    HW_WIN_W = 160u;
    HW_WIN_H = 152u;
    for (i = 0u; i < 1024u; ++i) {
        HW_SCR1_MAP[i] = 0x20u;
        HW_SCR2_MAP[i] = 0x20u;
    }
    /* Display 'NGPC ONLY' via BIOS ASCII sysfont tile codes (zero string literals) */
    HW_SCR1_MAP[(9u << 5) + 5u] = 0x4Eu; /* N */
    HW_SCR1_MAP[(9u << 5) + 6u] = 0x47u; /* G */
    HW_SCR1_MAP[(9u << 5) + 7u] = 0x50u; /* P */
    HW_SCR1_MAP[(9u << 5) + 8u] = 0x43u; /* C */
    HW_SCR1_MAP[(9u << 5) + 10u] = 0x4Fu; /* O */
    HW_SCR1_MAP[(9u << 5) + 11u] = 0x4Eu; /* N */
    HW_SCR1_MAP[(9u << 5) + 12u] = 0x4Cu; /* L */
    HW_SCR1_MAP[(9u << 5) + 13u] = 0x59u; /* Y */
    for (;;) {
        HW_WATCHDOG = WATCHDOG_CLEAR;
        check_power_shutdown();
    }
}

static void bind_ngpc_platform_ops(void) {
    TcgPlatformOps ops;
    tcg_host_reset_ops();
    ops = *tcg_host_get_ops();
    ops.user_ctx = 0;
    ops.read_keyinput = ngpc_read_keyinput;
    ops.read_rtc_seed = ngpc_read_rtc_seed;
    ops.vblank_wait = ngpc_vblank_wait;
    ops.soft_reset = ngpc_soft_reset;
    ops.io_write16 = ngpc_io_write16;
    ops.pal_load_preset = ngpc_pal_load_preset;
    tcg_ngpc_flash_bind_ops(&ops);
    tcg_host_set_ops(&ops);
}

static void reset_core_state(void) {
    const TcgGardenVariant *gv = tcg_garden_variant_active();
    u8 *p = (u8 *)&g_tcg_core;
    u16 i;
    u16 sz = (u16)sizeof(TcgCoreState);
    for (i = 0u; i < sz; ++i) {
        p[i] = 0u;
    }
    g_tcg_core.ngpc_mode = 1u;
    tcg_ngpc_input_init(&s_input);
    if (gv != 0 && gv->init_world != 0) {
        gv->init_world(&s_world, &g_tcg_core, &s_input, &s_k2ge);
    }
}

void main(void) {
    u8 i;

    HW_USR_ANSWER = (u8)(HW_USR_ANSWER & 0x80u);
    s_vblank_count = 0ul;
    s_shutdown_req = 0u;

    tcg_hw_di();
    for (i = 0u; i < (u8)HW_INT_COUNT; ++i) {
        HW_INT_VECTORS[i] = tcg_isr_none;
    }
    HW_INT_VECTORS[HW_VEC_VBLANK] = tcg_isr_vblank;
    tcg_hw_ei();

    if (HW_OS_VERSION == 0x00u) {
        handle_monochrome_ngp();
    }

    (void)tcg_ngpc_flash_init();
    tcg_ngpc_input_init(&s_input);
    tcg_ngpc_camera_init(&s_camera);
    tcg_ngpc_k2ge_init(&s_k2ge);
    bind_ngpc_platform_ops();

#ifdef TCG_DEVTRACE
    {
        u8 pass;
        HW_PAL_BG[0] = RGB(0u, 0u, 15u); /* Blue = trace running */
        pass = tcg_ngpc_devtrace_run(
            &g_tcg_core, &s_world, &s_camera, &s_input, &s_k2ge, &s_pacer, &s_vblank_count
        );
        tcg_ngpc_k2ge_init(&s_k2ge);
        HW_PAL_BG[0] = (pass != 0u) ? RGB(15u, 0u, 15u) : RGB(15u, 0u, 0u);
        for (;;) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
            check_power_shutdown();
        }
    }
#else
    for (;;) {
        /* Wait until A+B+OPTION soft-reset combo is released before cold boot */
        while ((HW_JOYPAD & (TCG_NGPC_PAD_A | TCG_NGPC_PAD_B | TCG_NGPC_PAD_OPTION)) ==
               (TCG_NGPC_PAD_A | TCG_NGPC_PAD_B | TCG_NGPC_PAD_OPTION)) {
            ngpc_wait_one_vblank();
        }
        reset_core_state();
        tcg_ngpc_camera_init(&s_camera);
        tcg_ngpc_k2ge_init(&s_k2ge);
        tcg_v2_game_init(&g_tcg_core);
        g_tcg_core.main.main_cb = tcg_v2_garden_init;
        g_tcg_core.main.main_cb_va = TCG_VA_GARDEN_INIT;
        {
            const TcgGardenVariant *gv = tcg_garden_variant_active();
            gv->sync_screen(&s_world, &g_tcg_core);
            tcg_v2_agb_main_step(&g_tcg_core);
            gv->sync_screen(&s_world, &g_tcg_core);
            tcg_ngpc_pacer_init(&s_pacer, s_vblank_count);

            while (g_tcg_core.soft_reset_requested == 0u) {
                u32 cur_vb = s_vblank_count;
                u8 do_render;

                HW_WATCHDOG = WATCHDOG_CLEAR;
                check_power_shutdown();
                if (cur_vb == s_pacer.last_vblank) {
                    continue;
                }
                tcg_ngpc_k2ge_vblank_commit();

                (void)tcg_ngpc_pacer_latch(&s_pacer, cur_vb);
                while (g_tcg_core.soft_reset_requested == 0u &&
                       tcg_ngpc_pacer_consume(&s_pacer, &do_render) != 0u) {
                    s16 fx;
                    s16 fy;
                    u8 mode;
                    u8 opt_open;
                    u8 opt_cur;
                    u32 prev_va = g_tcg_core.main.main_cb_va;

                    gv->sync_screen(&s_world, &g_tcg_core);
                    tcg_v2_agb_main_step(&g_tcg_core);
                    if (g_tcg_core.main.main_cb_va != prev_va) {
                        gv->sync_screen(&s_world, &g_tcg_core);
                    }
                    gv->get_camera_focus(&s_world, &g_tcg_core, &fx, &fy, &mode);
                    tcg_ngpc_camera_update(&s_camera, fx, fy, mode, g_tcg_core.garden.shop_boundary_x);
                    opt_open = gv->opt_is_open(&s_world);
                    opt_cur = gv->opt_cursor(&s_world);

                    if (do_render != 0u) {
                        tcg_ngpc_k2ge_set_overlays(
                            &s_k2ge,
                            gv->stats_is_open(&s_world),
                            gv->minigame_peek(&s_world, &g_tcg_core)
                        );
                        tcg_ngpc_k2ge_render_frame(&s_k2ge, &g_tcg_core, &s_camera, opt_open, opt_cur);
                        tcg_ngpc_pacer_record_scanline(&s_pacer, HW_RAS_V);
                    }
                }
            }
        }
    }
#endif
}
