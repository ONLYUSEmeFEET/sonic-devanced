/*
 * ngpc_regs.h - Neo Geo Pocket Color hardware register definitions
 *
 * Shared register map matching sonic-devanced/src/hw/ngpc_regs.h.
 */

#ifndef NGPC_TCG_REGS_H
#define NGPC_TCG_REGS_H

#if defined(SN_HOST_TEST) || defined(SN_HOST_BUILD)
#ifndef SONIC_DEVANCED_NGPC_REGS_H
typedef unsigned char  u8;
typedef signed char    s8;
typedef unsigned short u16;
typedef signed short   s16;
typedef unsigned long  u32;
typedef signed long    s32;
#endif
#elif !defined(SONIC_DEVANCED_NGPC_REGS_H)

typedef unsigned char  u8;
typedef signed char    s8;
typedef unsigned short u16;
typedef signed short   s16;
typedef unsigned long  u32;
typedef signed long    s32;

typedef void __interrupt Isr(void);

#define SCREEN_W         160
#define SCREEN_H         152
#define SCREEN_TW        20
#define SCREEN_TH        19

#define HW_WATCHDOG      (*(volatile u8 *)0x006F)
#define WATCHDOG_CLEAR   0x4E

/* Timer 3 registers (drives Z80 IM 1 sound tick at SPA's exact 245 Hz rate) */
#define HW_TRUN          (*(volatile u8 *)0x0020)
#define HW_TFFCR         (*(volatile u8 *)0x0025)
#define HW_TREG3         (*(volatile u8 *)0x0027)
#define HW_T23MOD        (*(volatile u8 *)0x0028)

#define HW_SOUNDCPU_CTRL (*(volatile u16 *)0x00B8)
#define Z80_STOP         0xAAAA
#define Z80_START        0x5555
#define HW_Z80_NMI       (*(volatile u8 *)0x00BA)
#define HW_Z80_COMM      (*(volatile u8 *)0x00BC)
#define HW_Z80_RAM       ((volatile u8 *)0x7000)

/* Direct T6W28 PSG ports (accessible when Z80 is stopped or via Z80) */
#define HW_PSG_RIGHT     (*(volatile u8 *)0x00A0)
#define HW_PSG_LEFT      (*(volatile u8 *)0x00A1)

#define HW_JOYPAD        (*(volatile u8 *)0x6F82)
#define HW_USR_BOOT      (*(volatile u8 *)0x6F84)
#define HW_USR_SHUTDOWN  (*(volatile u8 *)0x6F85)
#define HW_USR_ANSWER    (*(volatile u8 *)0x6F86)

#define PAD_UP           0x01u
#define PAD_DOWN         0x02u
#define PAD_LEFT         0x04u
#define PAD_RIGHT        0x08u
#define PAD_A            0x10u
#define PAD_B            0x20u
#define PAD_OPTION       0x40u

#define HW_INT_VECTORS   ((Isr **)0x6FB8)
#define HW_INT_COUNT     18u
#define HW_VEC_VBLANK    5u

#define HW_INT_CTL       (*(volatile u8 *)0x8000)
#define HW_WIN_X         (*(volatile u8 *)0x8002)
#define HW_WIN_Y         (*(volatile u8 *)0x8003)
#define HW_WIN_W         (*(volatile u8 *)0x8004)
#define HW_WIN_H         (*(volatile u8 *)0x8005)
#define HW_RAS_V         (*(volatile u8 *)0x8009)
#define HW_STATUS        (*(volatile u8 *)0x8010)
#define HW_LCD_CTL       (*(volatile u8 *)0x8012)
#define HW_SPR_OFS_X     (*(volatile u8 *)0x8020)
#define HW_SPR_OFS_Y     (*(volatile u8 *)0x8021)
#define HW_SCR_PRIO      (*(volatile u8 *)0x8030)
#define HW_SCR1_OFS_X    (*(volatile u8 *)0x8032)
#define HW_SCR1_OFS_Y    (*(volatile u8 *)0x8033)
#define HW_SCR2_OFS_X    (*(volatile u8 *)0x8034)
#define HW_SCR2_OFS_Y    (*(volatile u8 *)0x8035)
#define HW_BG_CTL        (*(volatile u8 *)0x8118)

#define HW_PAL_SPR       ((volatile u16 *)0x8200)
#define HW_PAL_SCR1      ((volatile u16 *)0x8280)
#define HW_PAL_SCR2      ((volatile u16 *)0x8300)
#define HW_PAL_BG        ((volatile u16 *)0x83E0)
#define HW_PAL_WIN       ((volatile u16 *)0x83F0)

#define RGB(r, g, b) ((u16)(((u16)((r) & 0xFu)) \
                          | ((u16)((g) & 0xFu) << 4) \
                          | ((u16)((b) & 0xFu) << 8)))

#define HW_SPR_DATA      ((volatile u8  *)0x8800)
#define HW_SPR_PAL       ((volatile u8  *)0x8C00)
#define HW_SCR1_MAP      ((volatile u16 *)0x9000)
#define HW_SCR2_MAP      ((volatile u16 *)0x9800)
#define HW_TILE_DATA     ((volatile u16 *)0xA000)

#define SCR_MAP_W        32u
#define SCR_MAP_H        32u
#define SPR_MAX          64u
#define TILE_MAX         512u

#define SCR_ENTRY(tile, pal, hflip, vflip) \
    ((u16)((tile) & 0xFFu) | \
     (((u16)((hflip) & 1u)) << 15) | \
     (((u16)((vflip) & 1u)) << 14) | \
     (((u16)((pal) & 0xFu)) << 9) | \
     (((u16)(((tile) >> 8) & 1u)) << 8))

#define SCR_TILE(tile, pal) SCR_ENTRY((tile), (pal), 0, 0)

#define SPR_HIDE         0x00u
#define SPR_BEHIND       0x08u
#define SPR_MID          0x10u
#define SPR_FRONT        0x18u
#define SPR_VFLIP        0x40u
#define SPR_HFLIP        0x80u

#else
/* Host sonic-devanced/src/hw/ngpc_regs.h already defines shared NGPC registers */
#ifndef HW_PSG_RIGHT
#define HW_PSG_RIGHT     (*(volatile u8 *)0x00A0)
#define HW_PSG_LEFT      (*(volatile u8 *)0x00A1)
#endif
#endif

#endif /* NGPC_TCG_REGS_H */
