/*
 * tcg_checksum.h - Lifted EU Sonic Advance Tiny Chao Garden save checksum.
 * Strict C89 (-std=c89 -pedantic).
 */
#ifndef TCG_V2_CHECKSUM_H
#define TCG_V2_CHECKSUM_H

/* @va 0x020014E4 @status AB_PASS */
unsigned short tcg_v2_save_calc_checksum(const unsigned char *data, long len);

#endif /* TCG_V2_CHECKSUM_H */
