#ifndef SN_NGPC_SAVE_H
#define SN_NGPC_SAVE_H

#include "../core/sn_types.h"

typedef struct SnSaveData {
    sn_u8  valid;           /* 1 if loaded from flash */
    sn_u8  unlocked_act;    /* 0=Z1A1, 1=Z1A2, 2=Z2A1, 3=Z2A2, 4=Z3A1, 5=Z3A2 */
    sn_u8  zone1_cleared;   /* 1 if Egg Hammer Tank II defeated */
    sn_u8  zone2_cleared;   /* 1 if Egg Press defeated */
    sn_u8  zone3_cleared;   /* 1 if Egg Ball defeated */
    sn_u8  emeralds_mask;   /* bits 0..6 = Chaos Emeralds */
    sn_u8  control_swap;    /* 0 = B-Jump/A-Attack, 1 = A-Jump/B-Attack */
    sn_u16 best_time_act1;  /* seconds, 0xFFFF = not cleared */
    sn_u16 best_time_act2;  /* seconds, 0xFFFF = not cleared */
    sn_u16 best_time_sbz1;  /* seconds, 0xFFFF = not cleared */
    sn_u16 best_time_sbz2;  /* seconds, 0xFFFF = not cleared */
    sn_u16 best_time_cpz1;  /* seconds, 0xFFFF = not cleared */
    sn_u16 best_time_cpz2;  /* seconds, 0xFFFF = not cleared */
} SnSaveData;

void  ngpc_save_init(SnSaveData *out);
sn_u8 ngpc_save_write(const SnSaveData *in);
sn_u8 ngpc_save_is_ready(void);

#endif /* SN_NGPC_SAVE_H */
