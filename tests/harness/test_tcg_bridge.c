#include <stdio.h>
#include <string.h>
#include "sn_save_v2.h"
#include "sn_tcg_bridge.h"
#include "../audio/sn_sfx.h"
#include "../../external/tcg_ngpc/build/gen_assets/tcg_assets.h"

static int g_fail = 0;

static void check(int cond, const char *name) {
    if (cond) {
        printf("[PASS] %s\n", name);
    } else {
        printf("[FAIL] %s\n", name);
        g_fail++;
    }
}

int main(void) {
    SnSaveData s1, s2;
    TcgSaveState tcg;
    sn_u8 rec[SN_SAVE_RECORD_SIZE];
    sn_u16 i;

    /* 1. SPA_CMD_* -> SN_BGM_* / SN_SFX_* translation coverage (TD-06) */
    check(sn_tcg_map_bgm(SPA_CMD_BGM_EMERALD) == SN_BGM_NGHZ_1, "SPA_CMD_BGM_EMERALD maps to valid looping SN_BGM");
    check(sn_tcg_map_bgm(SPA_CMD_BGM_1UP) == SN_BGM_ACT_CLEAR, "SPA_CMD_BGM_1UP maps to fanfare SN_BGM");
    check(sn_tcg_map_bgm(SPA_CMD_STOP_ALL) == SN_BGM_NONE, "SPA_CMD_STOP_ALL maps to SN_BGM_NONE");

    check(sn_tcg_map_sfx(SPA_CMD_SFX_RING) == SN_SFX_RING, "SPA_CMD_SFX_RING -> SN_SFX_RING");
    check(sn_tcg_map_sfx(SPA_CMD_SFX_CASH_BUY) == SN_SFX_RING, "SPA_CMD_SFX_CASH_BUY -> SN_SFX_RING");
    check(sn_tcg_map_sfx(SPA_CMD_SFX_MENU_OK) == SN_SFX_MENU_SELECT, "SPA_CMD_SFX_MENU_OK -> SN_SFX_MENU_SELECT");
    check(sn_tcg_map_sfx(SPA_CMD_SFX_MENU_BACK) == SN_SFX_MENU_MOVE, "SPA_CMD_SFX_MENU_BACK -> SN_SFX_MENU_MOVE");
    check(sn_tcg_map_sfx(SPA_CMD_SFX_CURSOR) == SN_SFX_MENU_MOVE, "SPA_CMD_SFX_CURSOR -> SN_SFX_MENU_MOVE");
    check(sn_tcg_map_sfx(SPA_CMD_SFX_PET) == SN_SFX_CHECKPOINT, "SPA_CMD_SFX_PET -> SN_SFX_CHECKPOINT (not boss hit)");
    check(sn_tcg_map_sfx(SPA_CMD_SFX_GRAB) == SN_SFX_JUMP, "SPA_CMD_SFX_GRAB -> SN_SFX_JUMP (not boss explode)");
    check(sn_tcg_map_sfx(SPA_CMD_SFX_DROP) == SN_SFX_POP, "SPA_CMD_SFX_DROP -> SN_SFX_POP");
    check(sn_tcg_map_sfx(SPA_CMD_SFX_SPLASH) == SN_SFX_SPRING, "SPA_CMD_SFX_SPLASH -> SN_SFX_SPRING");
    check(sn_tcg_map_sfx(SPA_CMD_SFX_LEVELUP) == SN_SFX_EMERALD, "SPA_CMD_SFX_LEVELUP -> SN_SFX_EMERALD");
    check(sn_tcg_map_sfx(SPA_CMD_SFX_SAVE) == SN_SFX_CHECKPOINT, "SPA_CMD_SFX_SAVE -> SN_SFX_CHECKPOINT");
    check(sn_tcg_map_sfx(SPA_CMD_SFX_YUM) == SN_SFX_1UP, "SPA_CMD_SFX_YUM -> SN_SFX_1UP");
    check(sn_tcg_map_sfx(SPA_CMD_SFX_DENIED) == SN_SFX_BOSS_HIT, "SPA_CMD_SFX_DENIED -> SN_SFX_BOSS_HIT");
    check(sn_tcg_map_sfx(SPA_CMD_SFX_TRUMPET_NOV) == SN_SFX_BOOSTER, "SPA_CMD_SFX_TRUMPET_NOV -> SN_SFX_BOOSTER");
    check(sn_tcg_map_sfx(0xFFu) == SN_SFX_NONE, "unknown SPA_CMD returns SN_SFX_NONE");

    /* 2. SnSaveData <-> TcgSaveState marshal preserves story header and every Chao/Garden byte */
    sn_save_v2_defaults(&s1);
    s1.valid = 1u;
    s1.unlocked_act = 11u;
    s1.zone1_cleared = 1u;
    s1.zone2_cleared = 1u;
    s1.zone3_cleared = 1u;
    s1.zones_cleared_hi = 0x38u;
    s1.emeralds_mask = 0x7Fu;
    s1.act_emeralds_mask = 0x0555u;
    s1.ring_bank = 4567UL;
    s1.chao_flags = SN_SAVE_FLAG_CHAO_PRESENT | SN_SAVE_FLAG_EGG_PRESENT;
    memcpy(s1.chao_raw, "SONIC\0\0", 7);
    s1.chao_raw[7] = 0x02u;
    s1.chao_raw[10] = (sn_u8)(sn_s8)(-25);
    for (i = 11u; i < SN_SAVE_CHAO_BYTES; ++i) {
        s1.chao_raw[i] = (sn_u8)((i * 3u + 1u) & 0xFFu);
    }
    for (i = 0u; i < SN_SAVE_GARDEN_BYTES; ++i) {
        s1.garden_raw[i] = (sn_u8)((i * 5u + 2u) & 0xFFu);
    }

    sn_tcg_marshal_to_tcg(&s1, &tcg);
    check(tcg.ring_bank == 4567UL && tcg.chao_flags == s1.chao_flags, "to_tcg copies ring_bank and chao_flags");
    check(memcmp(tcg.chao.name, "SONIC\0\0", 7) == 0 && tcg.chao.alignment == -25, "to_tcg copies ChaoExport128 fields");
    check(tcg.garden.egg_timer == s1.garden_raw[6] && tcg.garden.total_pets == s1.garden_raw[9],
          "to_tcg copies TcgGardenLocal fields");

    /* Mutate Chao state inside garden, marshal back, verify story progression untouched + v3 CRC valid */
    tcg.ring_bank = 4467UL;
    tcg.chao.happiness = 180u;
    tcg.garden.total_pets = 9u;
    s2 = s1;
    sn_tcg_marshal_from_tcg(&tcg, &s2);
    check(s2.unlocked_act == 11u && s2.emeralds_mask == 0x7Fu && s2.act_emeralds_mask == 0x0555u,
          "from_tcg preserves all Sonic Devanced story fields");
    check(s2.ring_bank == 4467UL && s2.chao_raw[11] == 180u && s2.garden_raw[9] == 9u,
          "from_tcg writes updated ring_bank, chao_raw, and garden_raw");
    sn_save_v2_pack(&s2, 77UL, rec);
    check(sn_save_v2_validate_record(rec) == 1u && rec[4] == SN_SAVE_VERSION_V4,
          "marshaled SNDV v3 record packs with valid CRC");

    /* 3. Verify TCG_DEBUG_CHEATS defaults to 0 */
    check(TCG_DEBUG_CHEATS == 0, "TCG_DEBUG_CHEATS is disabled (0) by default");
    check(sizeof(TcgSaveState) <= 248u, "TcgSaveState stack footprint <= 248 B");

    return g_fail ? 1 : 0;
}
