#ifndef SN_ROM_LAYOUT_H
#define SN_ROM_LAYOUT_H

/*
 * 4 MB (32 Mbit) Dual-Chip Cartridge Layout for Sonic Devanced.
 *
 * Matches NgpCraft linker script tools/ngpcraft/toolchain/tools/ngpc.lcf:
 *   rom  : org = 0x200000, len = 0x200000   (Chip 0, CS0, 2 MiB)
 *   rom2 : org = 0x800000, len = 0x200000   (Chip 1, CS1, 2 MiB, data only via f_const2)
 *
 * Zone-to-chip placement:
 *   Chip 0 (0x200000..0x3FFFFF): Boot/header, engine code, audio, Z1-Z4 (NGHZ, SBZ, CPZ, IMZ)
 *   Chip 1 (0x800000..0x9FFFFF): Z5-Z8 + Moon Zone data (f_const2),
 *                               reserved 512 KiB Tiny Chao Garden (TCG) slice,
 *                               top 32 KiB flash save journal (Bank B + Bank A).
 */

/* Chip 0 (CS0): 2 MiB code + Z1-Z4 assets */
#define SN_ROM_CHIP0_BASE        0x200000UL
#define SN_ROM_CHIP0_SIZE        0x200000UL
#define SN_ROM_CHIP0_END         0x400000UL

/* Chip 1 (CS1): 2 MiB far constant data + reserved TCG slice + flash save */
#define SN_ROM_CHIP1_BASE        0x800000UL
#define SN_ROM_CHIP1_SIZE        0x200000UL
#define SN_ROM_CHIP1_END         0xA00000UL

/* Chip 1 reserved flash save area (top 32 KiB of 4 MiB dual-chip cart).
 * Both SNDV v3 Story and SNTA v1 Time Attack records share the 2-bank
 * ping-pong journal in F16_B32 (0x9F8000) and F16_B33 (0x9FA000).
 * CS1 Block 34 (F16_B34, 0x9FC000..0x9FFFFF) is SNK-prohibited (FlashMem.PDF p. 7)
 * and must never be written. */
#define SN_SAVE_CHIP1_RESERVED   0x008000UL  /* 32 KiB reserved at 0x9F8000..0x9FFFFF */
#define SN_SAVE_CHIP1_BANK_B_ABS 0x9F8000UL  /* Bank B (8 KiB, F16_B32) */
#define SN_SAVE_CHIP1_BANK_A_ABS 0x9FA000UL  /* Bank A (8 KiB, F16_B33) */
#define SN_SAVE_CHIP1_BANK_B_OFF 0x1F8000UL  /* Chip 1 relative offset for Bank B */
#define SN_SAVE_CHIP1_BANK_A_OFF 0x1FA000UL  /* Chip 1 relative offset for Bank A */
#define SN_SAVE_CHIP1_DATA_END   0x9F8000UL  /* Absolute ceiling before flash save */

/* Chip 1 reserved 512 KiB Tiny Chao Garden (TCG) slice */
#define SN_TCG_SLICE_RESERVE     0x080000UL  /* 512 KiB */
#define SN_ROM_CHIP1_DATA_LIMIT  (SN_SAVE_CHIP1_BANK_B_OFF - SN_TCG_SLICE_RESERVE) /* 0x178000 */

/* Legacy single-chip save offsets (CS0) */
#define SN_SAVE_CHIP0_512K_OFF   0x07A000UL  /* 4 Mbit (512 KiB): Bank B 0x278000, Bank A 0x27A000 */
#define SN_SAVE_CHIP0_1M_OFF     0x0FA000UL  /* 8 Mbit (1 MiB):   Bank B 0x2F8000, Bank A 0x2FA000 */
#define SN_SAVE_CHIP0_2M_OFF     0x1FA000UL  /* 16 Mbit (2 MiB):  Bank B 0x3F8000, Bank A 0x3FA000 */

/* Chip index constants passed to BIOS VECT_FLASHWRITE (ra3) */
#define SN_FLASH_CHIP0           0u
#define SN_FLASH_CHIP1           1u

/* Zone-to-chip assignment (0 = Chip 0 CS0, 1 = Chip 1 CS1 f_const2) */
#define SN_ZONE_CHIP_NGHZ        SN_FLASH_CHIP0
#define SN_ZONE_CHIP_SBZ         SN_FLASH_CHIP0
#define SN_ZONE_CHIP_CPZ         SN_FLASH_CHIP0
#define SN_ZONE_CHIP_IMZ         SN_FLASH_CHIP0
#define SN_ZONE_CHIP_Z5          SN_FLASH_CHIP1
#define SN_ZONE_CHIP_Z6          SN_FLASH_CHIP1
#define SN_ZONE_CHIP_Z7          SN_FLASH_CHIP1
#define SN_ZONE_CHIP_Z8          SN_FLASH_CHIP1
#define SN_ZONE_CHIP_MOON        SN_FLASH_CHIP1
#define SN_ZONE_CHIP_TCG         SN_FLASH_CHIP1

/*
 * Section placement marker for Chip 1 read-only data (f_const2).
 * With NgpCraft/cc900, wrap Chip 1 const arrays with:
 *   #pragma section const f_const2
 *   ...
 *   #pragma section const f_const
 * Note: Chip 1 (rom2) holds read-only data only; executable code stays on Chip 0.
 */
#define SN_ROM_CHIP1_SECTION_NAME "f_const2"

#endif /* SN_ROM_LAYOUT_H */
