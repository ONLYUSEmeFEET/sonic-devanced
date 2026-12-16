#ifndef SN_TYPES_H
#define SN_TYPES_H

/*
 * Portable fixed-width types shared between:
 *   - Windows x64 Oracle / A/B Host (GCC C11)
 *   - Neo Geo Pocket Color ROM (Toshiba TLCS-900/H C89 via NgpCraft)
 */
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L
#include <stdint.h>
typedef int8_t   sn_s8;
typedef uint8_t  sn_u8;
typedef int16_t  sn_s16;
typedef uint16_t sn_u16;
typedef int32_t  sn_s32;
typedef uint32_t sn_u32;
#else
typedef signed char    sn_s8;
typedef unsigned char  sn_u8;
typedef signed short   sn_s16;
typedef unsigned short sn_u16;
typedef signed long    sn_s32;
typedef unsigned long  sn_u32;
#endif

/* Q24.8 / Q8.8 fixed-point helpers (exact SonicN / Sonic Advance 1 units).
 * Arithmetic right shift on negative sn_s32 matches ARM ASR on both GCC x64 and TLCS-900/H. */
#define SN_Q_SHIFT     8
#define SN_Q(n)        ((sn_s32)(n) * 256)
#define SN_I(q)        ((sn_s32)(q) >> SN_Q_SHIFT)

#define SN_TILE_WIDTH  8
#define SN_METATILE_DIM 12
#define SN_METATILE_PX  96

#define SN_TILE_MASK_ID    0x03FFu
#define SN_TILE_FLAG_HFLIP 0x0400u
#define SN_TILE_FLAG_VFLIP 0x0800u

#endif /* SN_TYPES_H */
