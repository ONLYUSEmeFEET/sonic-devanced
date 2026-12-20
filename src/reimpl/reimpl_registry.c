#include "sn_reimpl.h"

void sn_reimpl_register_all(SnAbState *ab, ArmCpu *cpu, SymbianHost *sh) {
    sn_reimpl_register_ppu(ab, cpu, sh);
    sn_reimpl_register_sim(ab, cpu, sh);
    sn_reimpl_register_player(ab, cpu, sh);
}
