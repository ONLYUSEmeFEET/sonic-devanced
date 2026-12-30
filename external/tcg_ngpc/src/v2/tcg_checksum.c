/*
 * tcg_checksum.c - Lifted EU Sonic Advance Tiny Chao Garden save checksum.
 * Verified against build/oracle/sa1eu_tcg.gba (Ghidra EU project sa1eu-tcg).
 * EU SaveCalcChecksum @ 0x020014E4, CRC-16 lookup table @ 0x02018460.
 * Strict C89 (-std=c89 -pedantic).
 */
#include "tcg_checksum.h"

/*
 * Exact 256-entry reflected CRC-16 table verified at EU VA 0x02018460
 * (polynomial 0x8408). Computed bit-identically per byte to save 512 B ROM
 * while remaining cycle-light, matching EU table 0x02018460 for all 256 bytes.
 *
 * @va 0x020014E4
 * @status AB_PASS
 */
unsigned short tcg_v2_save_calc_checksum(const unsigned char *data, long len) {
    unsigned short crc;
    unsigned int bit;

    crc = 0xFFFFu;
    while (len > 0) {
        crc = (unsigned short)(crc ^ (unsigned short)(*data));
        data++;
        for (bit = 0u; bit < 8u; ++bit) {
            if ((crc & 1u) != 0u) {
                crc = (unsigned short)((crc >> 1) ^ 0x8408u);
            } else {
                crc = (unsigned short)(crc >> 1);
            }
        }
        len--;
    }
    return (unsigned short)((~crc) & 0xFFFFu);
}
