#ifndef SN_REIMPL_H
#define SN_REIMPL_H

#include "../host/arm_cpu.h"
#include "../host/ab_verify.h"
#include "../host/symbian_shims.h"

#ifdef __cplusplus
extern "C" {
#endif

void sn_reimpl_register_all(SnAbState *ab, ArmCpu *cpu, SymbianHost *sh);

/* Batch 1: PPU & Display Scaler (reimpl_ppu.c) */
void sn_reimpl_register_ppu(SnAbState *ab, ArmCpu *cpu, SymbianHost *sh);

/* Batch 2: Core Math, Physics & Stage Helpers (reimpl_sim.c) */
void sn_reimpl_register_sim(SnAbState *ab, ArmCpu *cpu, SymbianHost *sh);

/* Batch 3: Camera, Slope Gravity & Brake Helpers (reimpl_player.c) */
void sn_reimpl_register_player(SnAbState *ab, ArmCpu *cpu, SymbianHost *sh);

#ifdef __cplusplus
}
#endif

#endif /* SN_REIMPL_H */
