#include "sn_tcg_bridge.h"
#include "../audio/sn_sfx.h"
#include "../../external/tcg_ngpc/build/gen_assets/tcg_assets.h"

#ifndef SN_HOST_TEST
#include "../hw/ngpc_regs.h"
#include "k2ge_stream.h"
#include "spr_render.h"
#include "ui_overlay.h"
#endif

/*
 * Sonic Devanced <-> Tiny Chao Garden Seam Bridge (TD-05, TD-06, TD-17, TD-18, TD-30).
 *
 * Keeps permanent RAM cost to 8 bytes (two transient pointers active only while
 * inside sn_tcg_bridge_enter) by stack-allocating TcgSaveState (240 B).
 */

sn_u8 sn_tcg_map_bgm(sn_u8 spa_cmd) {
    if (spa_cmd == SPA_CMD_BGM_EMERALD) {
        return SN_BGM_NGHZ_1;
    }
    if (spa_cmd == SPA_CMD_BGM_1UP) {
        return SN_BGM_ACT_CLEAR;
    }
    return SN_BGM_NONE;
}

sn_u8 sn_tcg_map_sfx(sn_u8 spa_cmd) {
    if (spa_cmd == SPA_CMD_SFX_RING)        return SN_SFX_RING;
    if (spa_cmd == SPA_CMD_SFX_CASH_BUY)    return SN_SFX_RING;
    if (spa_cmd == SPA_CMD_SFX_MENU_OK)     return SN_SFX_MENU_SELECT;
    if (spa_cmd == SPA_CMD_SFX_MENU_BACK)   return SN_SFX_MENU_MOVE;
    if (spa_cmd == SPA_CMD_SFX_CURSOR)      return SN_SFX_MENU_MOVE;
    if (spa_cmd == SPA_CMD_SFX_PET)         return SN_SFX_CHECKPOINT;
    if (spa_cmd == SPA_CMD_SFX_GRAB)        return SN_SFX_JUMP;
    if (spa_cmd == SPA_CMD_SFX_DROP)        return SN_SFX_POP;
    if (spa_cmd == SPA_CMD_SFX_SPLASH)      return SN_SFX_SPRING;
    if (spa_cmd == SPA_CMD_SFX_LEVELUP)     return SN_SFX_EMERALD;
    if (spa_cmd == SPA_CMD_SFX_SAVE)        return SN_SFX_CHECKPOINT;
    if (spa_cmd == SPA_CMD_SFX_YUM)         return SN_SFX_1UP;
    if (spa_cmd == SPA_CMD_SFX_DENIED)      return SN_SFX_BOSS_HIT;
    if (spa_cmd == SPA_CMD_SFX_TRUMPET_NOV) return SN_SFX_BOOSTER;
    return SN_SFX_NONE;
}

void sn_tcg_marshal_to_tcg(const SnSaveData *src, TcgSaveState *dst) {
    sn_u16 i;
    const sn_u8 *c;
    const sn_u8 *g;

    if (!src || !dst) {
        return;
    }
    dst->valid = src->valid;
    for (i = 0u; i < 19u; ++i) {
        dst->main_game[i] = 0u;
    }
    dst->ring_bank = (src->ring_bank > TCG_RING_BANK_MAX) ? TCG_RING_BANK_MAX : src->ring_bank;
    dst->chao_flags = src->chao_flags;

    c = src->chao_raw;
    for (i = 0u; i < 7u; ++i) dst->chao.name[i] = c[i];
    dst->chao.chao_type   = c[7];
    dst->chao.color       = c[8];
    dst->chao.origin_tag  = c[9];
    dst->chao.alignment   = (s8)c[10];
    dst->chao.happiness   = c[11];
    dst->chao.belly       = c[12];
    dst->chao.swim_lvl    = c[13];
    dst->chao.fly_lvl     = c[14];
    dst->chao.run_lvl     = c[15];
    dst->chao.power_lvl   = c[16];
    dst->chao.stamina_lvl = c[17];
    dst->chao.swim_exp    = c[18];
    dst->chao.fly_exp     = c[19];
    dst->chao.run_exp     = c[20];
    dst->chao.power_exp   = c[21];
    dst->chao.stamina_exp = c[22];
    for (i = 0u; i < 5u; ++i) dst->chao.grades[i] = c[23u + i];
    dst->chao.shiny       = c[28];
    dst->chao.monotone    = c[29];
    dst->chao.jewel       = c[30];
    for (i = 0u; i < 97u; ++i) dst->chao.reserved[i] = c[31u + i];

    g = src->garden_raw;
    for (i = 0u; i < 5u; ++i) dst->garden.fruit_inv[i] = g[i];
    dst->garden.egg_color   = g[5];
    dst->garden.egg_timer   = g[6];
    dst->garden.theme_id    = g[7];
    dst->garden.total_feeds = g[8];
    dst->garden.total_pets  = g[9];
    for (i = 0u; i < 77u; ++i) dst->garden.reserved[i] = g[10u + i];
}

void sn_tcg_marshal_from_tcg(const TcgSaveState *src, SnSaveData *dst) {
    sn_u16 i;
    sn_u8 *c;
    sn_u8 *g;

    if (!src || !dst) {
        return;
    }
    dst->ring_bank = (src->ring_bank > SN_SAVE_RING_BANK_MAX) ? SN_SAVE_RING_BANK_MAX : src->ring_bank;
    dst->chao_flags = src->chao_flags;

    c = dst->chao_raw;
    for (i = 0u; i < 7u; ++i) c[i] = src->chao.name[i];
    c[7]  = src->chao.chao_type;
    c[8]  = src->chao.color;
    c[9]  = src->chao.origin_tag;
    c[10] = (sn_u8)src->chao.alignment;
    c[11] = src->chao.happiness;
    c[12] = src->chao.belly;
    c[13] = src->chao.swim_lvl;
    c[14] = src->chao.fly_lvl;
    c[15] = src->chao.run_lvl;
    c[16] = src->chao.power_lvl;
    c[17] = src->chao.stamina_lvl;
    c[18] = src->chao.swim_exp;
    c[19] = src->chao.fly_exp;
    c[20] = src->chao.run_exp;
    c[21] = src->chao.power_exp;
    c[22] = src->chao.stamina_exp;
    for (i = 0u; i < 5u; ++i) c[23u + i] = src->chao.grades[i];
    c[28] = src->chao.shiny;
    c[29] = src->chao.monotone;
    c[30] = src->chao.jewel;
    for (i = 0u; i < 97u; ++i) c[31u + i] = src->chao.reserved[i];

    g = dst->garden_raw;
    for (i = 0u; i < 5u; ++i) g[i] = src->garden.fruit_inv[i];
    g[5] = src->garden.egg_color;
    g[6] = src->garden.egg_timer;
    g[7] = src->garden.theme_id;
    g[8] = src->garden.total_feeds;
    g[9] = src->garden.total_pets;
    for (i = 0u; i < 77u; ++i) g[10u + i] = src->garden.reserved[i];
}

#ifndef SN_HOST_TEST

static SnSaveData *s_host_save;
static SnTcgVblankFn s_host_vblank;

static void tcg_bridge_sfx(u8 spa_cmd) {
    sn_u8 sid = sn_tcg_map_sfx(spa_cmd);
    if (sid != SN_SFX_NONE) {
        sn_sfx_play(sid);
    }
}

static void tcg_bridge_bgm(u8 spa_cmd) {
    sn_u8 bid;
    if (spa_cmd == SPA_CMD_STOP_ALL) {
        sn_bgm_stop();
        return;
    }
    bid = sn_tcg_map_bgm(spa_cmd);
    if (bid == SN_BGM_NONE) {
        sn_bgm_stop();
    } else if (spa_cmd == SPA_CMD_BGM_1UP) {
        sn_bgm_restart(bid);
    } else {
        sn_bgm_play(bid);
    }
}

static void tcg_bridge_vblank_wait(void) {
    if (s_host_vblank) {
        s_host_vblank();
    }
    /* TD-06: Pump Z80 BGM ring buffers every VBlank so 256-byte rings never starve */
    sn_sfx_update();
}

static u8 tcg_bridge_commit_save(const TcgSaveState *tcg_save) {
    if (!s_host_save || !tcg_save) {
        return 0u;
    }
    sn_tcg_marshal_from_tcg(tcg_save, s_host_save);
    s_host_save->valid = 1u;
    return sn_save_v2_write(s_host_save);
}

void sn_tcg_bridge_enter(SnSaveData *save, SnTcgVblankFn vblank_wait_fn) {
    TcgSaveState tcg_save;
    TcgHostHooks hooks;
    sn_u8 seeded;
    u8 status;

    if (!save || !vblank_wait_fn) {
        return;
    }

    s_host_save = save;
    s_host_vblank = vblank_wait_fn;

    /* TD-18: Auto-seed untouched v3 saves on first garden entry */
    seeded = sn_save_v2_seed_garden_if_untouched(save);
    sn_tcg_marshal_to_tcg(save, &tcg_save);

    hooks.sfx = tcg_bridge_sfx;
    hooks.bgm = tcg_bridge_bgm;
    hooks.vblank_wait = tcg_bridge_vblank_wait;
    hooks.commit_save = tcg_bridge_commit_save;
    /* D14: Mirror SA1 title_screen.c:876-879 handoff (ring total, English=1, frame_count + save CRC seed) */
    hooks.language = 1u;
    hooks.rng_seed = (u32)HW_RAS_V + (u32)sn_save_v2_crc16(save->chao_raw, SN_SAVE_CHAO_BYTES);

    /* TD-17: Blank K2GE display window before handing VRAM/palettes to TCG */
    tcg_bridge_vblank_wait();
    HW_WIN_W = 0u;
    HW_WIN_H = 0u;
    HW_WIN_X = 0u;
    HW_WIN_Y = 0u;
    HW_SPR_OFS_X = 0u;
    HW_SPR_OFS_Y = 0u;
    spr_render_hide_all();
    ui_overlay_clear();
    k2ge_stream_clear_scr1();

    status = tcg_enter(&tcg_save, &hooks);

    /* Commit dirty or newly seeded Chao Garden state back through SNDV v3 CS1 flash */
    sn_tcg_marshal_from_tcg(&tcg_save, save);
    if (status == TCG_EXIT_DIRTY || seeded) {
        save->valid = 1u;
        sn_save_v2_write(save);
    }

    /* TD-17: Keep display blanked across full K2GE + OAM + UI restoration */
    tcg_bridge_vblank_wait();
    HW_WIN_W = 0u;
    HW_WIN_H = 0u;
    HW_WIN_X = 0u;
    HW_WIN_Y = 0u;
    HW_SPR_OFS_X = 0u;
    HW_SPR_OFS_Y = 0u;
    k2ge_stream_init();
    spr_render_init();
    ui_overlay_init();
    ui_overlay_clear();

    /* TD-30: Wait for action buttons to release before returning to Main Menu */
    while ((HW_JOYPAD & (PAD_A | PAD_B | PAD_OPTION)) != 0u) {
        HW_WATCHDOG = WATCHDOG_CLEAR;
        tcg_bridge_vblank_wait();
    }

    s_host_save = (SnSaveData *)0;
    s_host_vblank = (SnTcgVblankFn)0;
}

#endif /* !SN_HOST_TEST */
