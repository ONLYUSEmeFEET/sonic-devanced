#ifndef SN_SFX_H
#define SN_SFX_H

#include "../core/sn_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* True-Stereo Z80 T6W28 BGM + SFX Driver (Smart Hybrid SonicN KCMA port) */
#ifndef SN_AUDIO_ENABLED
#define SN_AUDIO_ENABLED 1
#endif

/* Zone 1 Smart Hybrid BGM tracks (matches build/gen_assets/zone1_audio_bank.h) */
#define SN_BGM_NONE          0u
#define SN_BGM_TITLE         1u
#define SN_BGM_NGHZ_1        2u
#define SN_BGM_NGHZ_2        3u
#define SN_BGM_BOSS_1        4u
#define SN_BGM_INVINC        5u
#define SN_BGM_ACT_CLEAR     6u
#define SN_BGM_BOSS_CLEAR    7u
#define SN_BGM_SBZ_1         8u
#define SN_BGM_SBZ_2         9u
#define SN_BGM_BOSS_INTRO    10u
#define SN_BGM_GAME_OVER     11u
#define SN_BGM_CPZ_1         12u
#define SN_BGM_CPZ_2         13u
#define SN_BGM_IMZ_1         14u
#define SN_BGM_IMZ_2         15u
#define SN_BGM_AIZ_1         16u
#define SN_BGM_AIZ_2         17u
#define SN_BGM_BOSS_5        18u
#define SN_BGM_Z6_1           19u
#define SN_BGM_Z6_2           20u
#define SN_BGM_BOSS_6         21u
#define SN_BGM_Z7_1           22u
#define SN_BGM_BOSS_7         23u
#define SN_BGM_Z7_2           24u
#define SN_BGM_FINAL_CLEAR    25u
#define SN_BGM_EXTRA_CLEAR    26u
#define SN_BGM_BOSS_WRECKER   27u
#define SN_BGM_BOSS_DRILLSTER 28u
#define SN_BGM_ENDING_TORNADO 29u
#define SN_BGM_ENDING_DAYS    30u
#define SN_BGM_STAFF_CREDITS  31u

/* Resident Z80 T6W28 PSG Sound Effects (1..18) */
#define SN_SFX_NONE          0u
#define SN_SFX_JUMP          1u
#define SN_SFX_ATTACK        2u
#define SN_SFX_RING          3u
#define SN_SFX_SPINDASH_REV  4u
#define SN_SFX_SPINDASH_REL  5u
#define SN_SFX_SPRING        6u
#define SN_SFX_BOOSTER       7u
#define SN_SFX_POP           8u
#define SN_SFX_HURT_SCATTER  9u
#define SN_SFX_CHECKPOINT    10u
#define SN_SFX_GOAL_CLEAR    11u
#define SN_SFX_EMERALD       12u
#define SN_SFX_1UP           13u
#define SN_SFX_BOSS_HIT      14u
#define SN_SFX_BOSS_SLAM     15u
#define SN_SFX_BOSS_EXPLODE  16u
#define SN_SFX_MENU_MOVE     17u
#define SN_SFX_MENU_SELECT   18u

void sn_sfx_init(void);
void sn_sfx_play(sn_u8 sfx_id);
void sn_sfx_update(void);
void sn_sfx_mute(void);

extern sn_u8 g_sn_bgm_enabled;

void sn_bgm_set_enabled(sn_u8 enabled);
void sn_bgm_play(sn_u8 bgm_id);
void sn_bgm_restart(sn_u8 bgm_id);
void sn_bgm_stop(void);
void sn_bgm_pause(sn_u8 paused);
sn_u8 sn_bgm_is_paused(void);
sn_u8 sn_bgm_current(void);

#ifdef __cplusplus
}
#endif

#endif /* SN_SFX_H */
