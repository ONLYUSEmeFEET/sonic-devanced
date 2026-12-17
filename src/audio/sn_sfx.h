#ifndef SN_SFX_H
#define SN_SFX_H

#include "../core/sn_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Audio is deferred to a dedicated post-parity phase; set to 1 to re-enable Z80 PSG SFX */
#ifndef SN_AUDIO_ENABLED
#define SN_AUDIO_ENABLED 0
#endif

/* Phase 5 T6W28 PSG Sound Effects (SFX-only; BGM deferred to dedicated audio phase) */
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

#ifdef __cplusplus
}
#endif

#endif /* SN_SFX_H */
