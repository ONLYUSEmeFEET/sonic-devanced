/*
 * tcg_sound.h - Tiny Chao Garden (NGPC) m4a-compatible Z80/T6W28 sound interface
 *
 * Matches EU Sonic Advance Tiny Chao Garden (sa1eu_tcg.gba) m4a call contract:
 *   - gMPlayTable @ EU VA 0x02012AC8 (file 0x12AC8, 4 players)
 *   - gSongTable  @ EU VA 0x02012AF8 (file 0x12AF8, 37 entries: 0..36)
 *   - BGM songs   : 1 (MUS_GARDEN), 2 (MUS_GOODBYE_CHAO), 4 (MUS_MINIGAME)
 *   - SE entries  : 11..36 (26 CGB square/noise sound effects)
 *
 * Strict C89 compatible for both host GCC (-std=c89 -pedantic) and NgpCraft TLCS-900.
 */

#ifndef TCG_SOUND_H
#define TCG_SOUND_H

#if defined(TCG_HOST_BUILD) || defined(SN_HOST_BUILD) || defined(SN_HOST_TEST) || defined(__GNUC__) || defined(_MSC_VER)
#ifndef TCG_SOUND_HOST_TYPES_DEFINED
#define TCG_SOUND_HOST_TYPES_DEFINED
#ifndef SONIC_DEVANCED_NGPC_REGS_H
#ifndef NGPC_TCG_REGS_H
typedef unsigned char  u8;
typedef signed char    s8;
typedef unsigned short u16;
typedef signed short   s16;
typedef unsigned long  u32;
typedef signed long    s32;
#endif
#endif
#endif
#else
#include "../src/hw/ngpc_regs.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Canonical EU gSongTable (0x02012AF8) song IDs */
#define TCG_SONG_NONE           0u
#define TCG_MUS_GARDEN          1u   /* EU hdr 0x02016C50 (ms=0) */
#define TCG_MUS_GOODBYE_CHAO    2u   /* EU hdr 0x02016F24 (ms=0) */
#define TCG_MUS_MINIGAME        4u   /* EU hdr 0x02017778 (ms=0) */

#define TCG_SE_MIN              11u
#define TCG_SE_MAX              36u
#define TCG_SONG_TABLE_COUNT    37u

#define TCG_SE_11               11u  /* EU hdr 0x020177A8 (ms=2) */
#define TCG_SE_12               12u  /* EU hdr 0x02017808 (ms=2) */
#define TCG_SE_13               13u  /* EU hdr 0x02017838 (ms=2) */
#define TCG_SE_14               14u  /* EU hdr 0x02017858 (ms=2) */
#define TCG_SE_15               15u  /* EU hdr 0x0201788C (ms=2) */
#define TCG_SE_16               16u  /* EU hdr 0x020178DC (ms=2) */
#define TCG_SE_17               17u  /* EU hdr 0x02017900 (ms=2) */
#define TCG_SE_18               18u  /* EU hdr 0x02017974 (ms=2) */
#define TCG_SE_19               19u  /* EU hdr 0x020179B4 (ms=2) */
#define TCG_SE_20               20u  /* EU hdr 0x02017A30 (ms=2) */
#define TCG_SE_21               21u  /* EU hdr 0x02017A50 (ms=2) */
#define TCG_SE_22               22u  /* EU hdr 0x02017A74 (ms=2) */
#define TCG_SE_23               23u  /* EU hdr 0x02017B30 (ms=2) */
#define TCG_SE_24               24u  /* EU hdr 0x02017B78 (ms=2) */
#define TCG_SE_25               25u  /* EU hdr 0x02017BC4 (ms=2) */
#define TCG_SE_26               26u  /* EU hdr 0x02017BF8 (ms=2) */
#define TCG_SE_27               27u  /* EU hdr 0x02017C1C (ms=2) */
#define TCG_SE_28               28u  /* EU hdr 0x02017C40 (ms=2) */
#define TCG_SE_29               29u  /* EU hdr 0x02017C7C (ms=2) */
#define TCG_SE_30               30u  /* EU hdr 0x02017CA4 (ms=2) */
#define TCG_SE_31               31u  /* EU hdr 0x02017D18 (ms=2) */
#define TCG_SE_32               32u  /* EU hdr 0x02017DA4 (ms=2) */
#define TCG_SE_33               33u  /* EU hdr 0x02017E34 (ms=2) */
#define TCG_SE_34               34u  /* EU hdr 0x02017E64 (ms=2) */
#define TCG_SE_35               35u  /* EU hdr 0x02017EA8 (ms=2) */
#define TCG_SE_36               36u  /* EU hdr 0x02017EDC (ms=2) */

/* Music player status flags mirroring GBA m4a MusicPlayerInfo.status */
#define TCG_MPLAY_STATUS_ACTIVE 0x0001u
#define TCG_MPLAY_STATUS_PAUSE  0x8000u

/* Compact MusicPlayerInfo handle matching EU gMPlayTable[0..3] */
typedef struct TcgMPlayInfo {
    u16 song_id;
    u16 status;
    u16 fade_frames;
    u8  player_idx;
    u8  reserved;
} TcgMPlayInfo;

/* Global music player handles (EU: gMPlayInfo_BGM @ 0x03005800, SE @ 0x03005880) */
extern TcgMPlayInfo gMPlayInfo_BGM;
extern TcgMPlayInfo gMPlayInfo_SE;

/* EU m4a API call contract (tagged with EU @va in src/v2/tcg_sound.c) */
void m4aSoundInit(void);                                     /* @va 0x0200C6F8 */
void m4aSoundMain(void);                                     /* @va 0x0200C770 */
void m4aSongNumStart(u16 n);                                 /* @va 0x0200C77C */
void m4aSongNumStartOrChange(u16 n);                         /* @va 0x0200C7A8 */
void m4aSongNumStartOrContinue(u16 n);                       /* @va 0x0200C7F4 */
void m4aSongNumStop(u16 n);                                  /* @va 0x0200C848 */
void m4aSongNumContinue(u16 n);                              /* @va 0x0200C87C */
void m4aMPlayAllStop(void);                                  /* @va 0x0200C8B0 */
void m4aMPlayContinue(TcgMPlayInfo *mplayInfo);              /* @va 0x0200C8DC */
void m4aMPlayAllContinue(void);                              /* @va 0x0200C8E8 */
void m4aMPlayFadeOut(TcgMPlayInfo *mplayInfo, u16 speed);    /* @va 0x0200C914 */
void m4aSoundVSyncOff(void);                                 /* @va 0x0200CAD0 */
void m4aSoundVSyncOn(void);                                  /* @va 0x0200CAE4 */

/* Diagnostic getters for host A/B and unit tests */
u16  tcg_sound_current_bgm(void);
u16  tcg_sound_last_se(void);
u32  tcg_sound_main_ticks(void);

#ifdef __cplusplus
}
#endif

#endif /* TCG_SOUND_H */
