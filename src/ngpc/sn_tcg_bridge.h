#ifndef SN_TCG_BRIDGE_H
#define SN_TCG_BRIDGE_H

#include "../core/sn_types.h"
#include "sn_save_v2.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Pure v2 EU sector <-> Sonic Devanced SnSaveData sync helpers (unit-tested on host GCC) */
void sn_tcg_v2_prepare_sector_for_save(sn_u8 *sector, sn_u32 live_rings);
void sn_tcg_v2_sync_from_core(const sn_u8 *sector, sn_u32 live_rings, SnSaveData *dst);

#ifndef SN_HOST_TEST
typedef void (*SnTcgShutdownFn)(void);

/*
 * Enter full Oracle-First Tiny Chao Garden v2 from Sonic Devanced Main Menu:
 *   - Uses the shared mutually exclusive RAM overlay (g_tcg_core + g_tcg_bridge_ram)
 *   - Transfers Sonic Devanced ring_bank cleanly into TCG v2 (lossless delta sync)
 *   - Hands off Z80 RAM to TCG v2 True-Stereo PSG driver and restores Sonic Z80 on exit
 *   - Routes TCG2 (0x858 B EU sector) + SNDV v4 ring sync through the unified CS1 journal
 *   - Auto-saves frequently (minigame/rename return, hatch, shop/ring delta, exit, power-off)
 *   - Restores K2GE, spr_render, ui_overlay, and waits for button release on return
 */
void sn_tcg_bridge_enter(
    SnSaveData *save,
    volatile sn_u32 *vblank_count,
    volatile sn_u8 *power_off_req,
    SnTcgShutdownFn shutdown_fn
);
#endif

#ifdef __cplusplus
}
#endif

#endif /* SN_TCG_BRIDGE_H */
