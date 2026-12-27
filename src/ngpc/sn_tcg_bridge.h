#ifndef SN_TCG_BRIDGE_H
#define SN_TCG_BRIDGE_H

#include "../core/sn_types.h"
#include "sn_save_v2.h"
#include "../../external/tcg_ngpc/include/tcg_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Pure translation & save-marshal helpers (unit-tested on host GCC) */
sn_u8 sn_tcg_map_bgm(sn_u8 spa_cmd);
sn_u8 sn_tcg_map_sfx(sn_u8 spa_cmd);
void  sn_tcg_marshal_to_tcg(const SnSaveData *src, TcgSaveState *dst);
void  sn_tcg_marshal_from_tcg(const TcgSaveState *src, SnSaveData *dst);

#ifndef SN_HOST_TEST
typedef void (*SnTcgVblankFn)(void);

/*
 * Enter Tiny Chao Garden from Sonic Devanced Main Menu:
 *   - Stack-allocates TcgSaveState (240 B) to keep permanent .bss minimal
 *   - Auto-seeds untouched v3 saves (chao_flags == 0 && zero garden_raw)
 *   - Blanks K2GE display window on entry and exit (HW_WIN_W = HW_WIN_H = 0)
 *   - Translates SPA_CMD audio IDs into SN_BGM and SN_SFX IDs and pumps sn_sfx_update()
 *     every frame inside hooks.vblank_wait so Z80 ring buffers never starve
 *   - Routes flash saves through sn_save_v2_write() (CS1 0x9F8000/0x9FA000)
 *   - Restores k2ge_stream_init(), spr_render_init(), ui_overlay_init(),
 *     ui_overlay_clear(), and waits for button release before returning
 */
void sn_tcg_bridge_enter(SnSaveData *save, SnTcgVblankFn vblank_wait_fn);
#endif

#ifdef __cplusplus
}
#endif

#endif /* SN_TCG_BRIDGE_H */
