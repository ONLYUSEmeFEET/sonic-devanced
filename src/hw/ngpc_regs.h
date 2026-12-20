/*
 * ngpc_regs.h - Neo Geo Pocket Color hardware register definitions
 *
 * Verified against the public NGPC hardware specification (ngpcspec.txt)
 * and NgpCraft_base_template (MIT).
 */

#ifndef SONIC_DEVANCED_NGPC_REGS_H
#define SONIC_DEVANCED_NGPC_REGS_H

typedef unsigned char  u8;
typedef signed char    s8;
typedef unsigned short u16;
typedef signed short   s16;
typedef unsigned long  u32;
typedef signed long    s32;

typedef void __interrupt Isr(void);

/* Screen dimensions (K2GE native visible area) */
#define SCREEN_W        160
#define SCREEN_H        152
#define SCREEN_TW       20
#define SCREEN_TH       19
/* Gameplay 160x120 LetterBox hardware window (16 px black bars top & bottom) */
#define VIEW_WIN_Y      16u
#define VIEW_WIN_H      120u

/* Watchdog timer: write 0x4E at least every ~100 ms or the CPU resets */
#define HW_WATCHDOG     (*(volatile u8 *)0x006F)
#define WATCHDOG_CLEAR  0x4E

/* Internal 8-bit timer registers (Timer 3 drives Z80 IM 1 60.000 Hz audio clock) */
#define HW_TRUN         (*(volatile u8 *)0x0020)
#define HW_TFFCR        (*(volatile u8 *)0x0025)
#define HW_TREG3        (*(volatile u8 *)0x0027)
#define HW_T23MOD       (*(volatile u8 *)0x0028)

/* MicroDMA start vector registers */
#define HW_DMA0V        (*(volatile u8 *)0x007C)
#define HW_DMA1V        (*(volatile u8 *)0x007D)
#define HW_DMA2V        (*(volatile u8 *)0x007E)
#define HW_DMA3V        (*(volatile u8 *)0x007F)

#define HW_DMA_STOP_ALL do { \
    HW_DMA0V = 0; HW_DMA1V = 0; HW_DMA2V = 0; HW_DMA3V = 0; \
} while (0)

/* Z80 sound CPU control and shared RAM */
#define HW_SOUNDCPU_CTRL (*(volatile u16 *)0x00B8)
#define Z80_STOP         0xAAAA
#define Z80_START        0x5555
#define HW_Z80_NMI       (*(volatile u8 *)0x00BA)
#define HW_Z80_COMM      (*(volatile u8 *)0x00BC)
#define HW_Z80_RAM       ((volatile u8 *)0x7000)

/* BIOS system work RAM */
#define HW_JOYPAD        (*(volatile u8 *)0x6F82)
#define HW_USR_BOOT      (*(volatile u8 *)0x6F84)
#define HW_USR_SHUTDOWN  (*(volatile u8 *)0x6F85)
#define HW_USR_ANSWER    (*(volatile u8 *)0x6F86)
#define HW_LANGUAGE      (*(volatile u8 *)0x6F87)
#define HW_OS_VERSION    (*(volatile u8 *)0x6F91)

/* Joypad bits (HW_JOYPAD at 0x6F82) */
#define PAD_UP           0x01
#define PAD_DOWN         0x02
#define PAD_LEFT         0x04
#define PAD_RIGHT        0x08
#define PAD_A            0x10
#define PAD_B            0x20
#define PAD_OPTION       0x40

/* User interrupt vector table (18 entries starting at 0x6FB8) */
#define HW_INT_VECTORS   ((Isr **)0x6FB8)
#define HW_INT_COUNT     18
#define HW_VEC_VBLANK    5

/* K2GE display window registers (hardware viewport clipping) */
#define HW_INT_CTL       (*(volatile u8 *)0x8000)  /* K2GE VBlank/HBlank interrupt control */
#define HW_WIN_X         (*(volatile u8 *)0x8002)
#define HW_WIN_Y         (*(volatile u8 *)0x8003)
#define HW_WIN_W         (*(volatile u8 *)0x8004)
#define HW_WIN_H         (*(volatile u8 *)0x8005)
#define HW_RAS_H         (*(volatile u8 *)0x8008)
#define HW_RAS_V         (*(volatile u8 *)0x8009)
#define HW_STATUS        (*(volatile u8 *)0x8010)
#define STATUS_CHAR_OVR  0x80
#define STATUS_VBLANK    0x40

/* 2D control: bit 7 = NEG, bits 2..0 = OOWC (outside-of-window palette index) */
#define HW_LCD_CTL       (*(volatile u8 *)0x8012)

/* Sprite global position offsets */
#define HW_SPR_OFS_X     (*(volatile u8 *)0x8020)
#define HW_SPR_OFS_Y     (*(volatile u8 *)0x8021)

/* Scroll plane priority and scroll offsets */
#define HW_SCR_PRIO      (*(volatile u8 *)0x8030)
#define HW_SCR1_OFS_X    (*(volatile u8 *)0x8032)
#define HW_SCR1_OFS_Y    (*(volatile u8 *)0x8033)
#define HW_SCR2_OFS_X    (*(volatile u8 *)0x8034)
#define HW_SCR2_OFS_Y    (*(volatile u8 *)0x8035)

/* Background color control: bits 7..6 = 10 (enable), bits 2..0 = palette index */
#define HW_BG_CTL        (*(volatile u8 *)0x8118)

/* K2GE 12-bit color palette RAM (16-bit accesses only, format 0x0BGR) */
#define HW_PAL_SPR       ((volatile u16 *)0x8200)
#define HW_PAL_SCR1      ((volatile u16 *)0x8280)
#define HW_PAL_SCR2      ((volatile u16 *)0x8300)
#define HW_PAL_BG        ((volatile u16 *)0x83E0)
#define HW_PAL_WIN       ((volatile u16 *)0x83F0)

/* Widen each 4-bit channel to u16 before shifting (TLCS-900/H C89 quirk) */
#define RGB(r, g, b) ((u16)(((u16)((r) & 0xFu)) \
                          | ((u16)((g) & 0xFu) << 4) \
                          | ((u16)((b) & 0xFu) << 8)))

/* Sprite, scroll plane, and tile VRAM */
#define HW_SPR_DATA      ((volatile u8  *)0x8800)
#define HW_SPR_PAL       ((volatile u8  *)0x8C00)
#define HW_SCR1_MAP      ((volatile u16 *)0x9000)
#define HW_SCR2_MAP      ((volatile u16 *)0x9800)
#define HW_TILE_DATA     ((volatile u16 *)0xA000)

#define SCR_MAP_W        32
#define SCR_MAP_H        32
#define SPR_MAX          64
#define TILE_MAX         512

#define SCR_ENTRY(tile, pal, hflip, vflip) \
    ((u16)((tile) & 0xFFu) | \
     (((u16)((hflip) & 1u)) << 15) | \
     (((u16)((vflip) & 1u)) << 14) | \
     (((u16)((pal) & 0xFu)) << 9) | \
     (((u16)(((tile) >> 8) & 1u)) << 8))

#define SCR_TILE(tile, pal) SCR_ENTRY((tile), (pal), 0, 0)

/* Sprite attribute flags (byte 1 of HW_SPR_DATA[id * 4]) */
#define SPR_HIDE         0x00u
#define SPR_BEHIND       0x08u
#define SPR_MID          0x10u
#define SPR_FRONT        0x18u
#define SPR_HCHAIN       0x04u
#define SPR_VCHAIN       0x02u
#define SPR_VFLIP        0x40u
#define SPR_HFLIP        0x80u

#endif /* SONIC_DEVANCED_NGPC_REGS_H */
