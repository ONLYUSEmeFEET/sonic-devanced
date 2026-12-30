/*
 * tcg_save_v2.h - Lifted EU save/load functions and NGPC 2-bank ping-pong
 * flash journal storing the verbatim 0x858-byte EU retail sector (Q7/Q20).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_SAVE_V2_H
#define TCG_V2_SAVE_V2_H

#include "tcg_core.h"

/*
 * NGPC 4 Mbit (512 KiB) Toshiba flash save banks (Q7/Q20):
 * Two 8 KiB erase blocks at cart offsets 0x078000 (0x278000) and 0x07A000 (0x27A000).
 * Each journal record is 9 x 256 B pages = 2,304 B (0x900 B):
 *   +0x000..+0x003 : Magic 'T','C','G','2' (0x54, 0x43, 0x47, 0x32)
 *   +0x004..+0x005 : Format version (0x0002, u16 LE)
 *   +0x006..+0x007 : Payload size (0x0858, u16 LE)
 *   +0x008..+0x00B : Monotonic journal sequence (u32 LE, >= 1)
 *   +0x00C..+0x00D : Header+payload CRC-16/X-25 (u16 LE)
 *   +0x00E         : Journal tag (0x4A)
 *   +0x00F         : Atomic commit byte (0x00; page 0 is written LAST)
 *   +0x010..+0x867 : Verbatim EU 0x858-byte retail save sector
 *   +0x868..+0x8FF : Reserved 0xFF padding (152 B, SNDV v4 embeddable)
 * 3 records per 8 KiB bank = 6 rotating slots across 2 banks.
 */
#define TCG_JRN_BANK0_OFF        0x078000ul
#define TCG_JRN_BANK1_OFF        0x07A000ul
#define TCG_JRN_BANK_BYTES       8192ul
#define TCG_JRN_PAGE_BYTES       256u
#define TCG_JRN_RECORD_PAGES     9u
#define TCG_JRN_RECORD_BYTES     2304u   /* 9 * 256 */
#define TCG_JRN_SLOTS_PER_BANK   3u
#define TCG_JRN_TOTAL_SLOTS      6u
#define TCG_JRN_HEADER_BYTES     16u
#define TCG_JRN_SLOT_NONE        0xFFu

#define TCG_JRN_MAGIC_0          0x54u   /* 'T' */
#define TCG_JRN_MAGIC_1          0x43u   /* 'C' */
#define TCG_JRN_MAGIC_2          0x47u   /* 'G' */
#define TCG_JRN_MAGIC_3          0x32u   /* '2' */
#define TCG_JRN_VERSION          0x0002u
#define TCG_JRN_TAG              0x4Au
#define TCG_JRN_COMMIT           0x00u

/* Legacy v1.0 save magic ('S','N','D','V') detected and erased on first boot */
#define TCG_V1_MAGIC_0           0x53u
#define TCG_V1_MAGIC_1           0x4Eu
#define TCG_V1_MAGIC_2           0x44u
#define TCG_V1_MAGIC_3           0x56u

/* @va 0x0200025C @status AB_PASS */
void tcg_v2_load_game_state(TcgCoreState *core, u32 cfg_score);

/* @va 0x020003C0 @status AB_PASS */
void tcg_v2_init_new_garden_save(TcgCoreState *core);

/* @va 0x02000404 @status AB_PASS */
void tcg_v2_save_game_state(TcgCoreState *core);

/* Standalone NGPC 2-bank ping-pong journal operations */
u8 tcg_save_v2_journal_load(TcgCoreState *core);
u8 tcg_save_v2_journal_write(TcgCoreState *core);
u8 tcg_save_v2_detect_v1_legacy(void);

#endif /* TCG_V2_SAVE_V2_H */
