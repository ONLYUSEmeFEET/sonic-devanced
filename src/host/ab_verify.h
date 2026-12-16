#ifndef SN_AB_VERIFY_H
#define SN_AB_VERIFY_H

#include "arm_cpu.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SnReimplEntry {
    uint32_t    va;
    const char *name;
    const char *module;
    ArmHookFn   fn;
    void       *user;
    bool        is_void;        /* true for void functions (r0 is caller-saved scratch on exit) */
    bool        ab_skip;        /* true for functions calling SWIs with side effects if needed */
    uint64_t    calls;
    uint64_t    ab_checks;
    uint64_t    ab_mismatches;
} SnReimplEntry;

#define SN_MAX_REIMPLS 1024

typedef struct SnAbState {
    bool          enabled;
    bool          in_verify;
    bool          in_orig;
    uint32_t      ignore_uninit_byte_va; /* 1-byte opt-out for proven uninit stack copy in retail callee */
    uint32_t      count;
    uint64_t      total_checks;
    uint64_t      total_mismatches;
    SnReimplEntry entries[SN_MAX_REIMPLS];
} SnAbState;

void sn_ab_init(SnAbState *ab, bool enabled);
bool sn_ab_register(SnAbState *ab, ArmCpu *cpu, uint32_t va, const char *name,
                    const char *module, ArmHookFn fn, void *user,
                    bool is_void, bool ab_skip);
void sn_ab_print_summary(const SnAbState *ab);

#ifdef __cplusplus
}
#endif

#endif /* SN_AB_VERIFY_H */
