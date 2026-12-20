#include "ab_verify.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct SnAbHookCtx {
    SnAbState     *ab;
    SnReimplEntry *entry;
} SnAbHookCtx;

static SnAbHookCtx g_hook_ctxs[SN_MAX_REIMPLS];

typedef struct SavedDirtyPage {
    uint16_t page;
    uint8_t *data;
} SavedDirtyPage;

static bool ab_trampoline(ArmCpu *cpu, uint32_t va, void *user) {
    SnAbHookCtx *ctx = (SnAbHookCtx *)user;
    SnAbState *ab = ctx->ab;
    SnReimplEntry *e = ctx->entry;

    /* While executing original ARMv4 inside an A/B reference run, bypass ALL child hooks
     * so every nested callee executes 100% unmodified retail machine code. */
    if (ab->in_orig) {
        return false;
    }

    e->calls++;

    /* Fast path when --ab-verify is off or we are already inside a parent C verification run */
    if (!ab->enabled || ab->in_verify || e->ab_skip) {
        bool handled = e->fn(cpu, va, e->user);
        if (handled) cpu->r[15] = cpu->r[14] & ~3u;
        return handled;
    }

    ab->in_verify = true;
    e->ab_checks++;
    ab->total_checks++;

    /* 1. Snapshot pre-call CPU state (r0..r14, cpsr) */
    uint32_t pre_r[16];
    memcpy(pre_r, cpu->r, sizeof(pre_r));
    uint32_t pre_cpsr = cpu->cpsr;
    uint64_t pre_insns = cpu->insn_count;
    uint32_t caller_lr = cpu->hook_caller_lr;

    /* 2. Run ORIGINAL unmodified ARMv4 function (and all its callees) with CoW dirty-page backup */
    bool saved_profile = cpu->profile_core;
    cpu->profile_core = false;
    arm_dirty_begin(cpu, true);
    ab->in_orig = true;
    uint32_t orig_r[16];
    uint32_t orig_ret = arm_call_orig_regs(cpu, va, pre_r[0], pre_r[1], pre_r[2], pre_r[3], orig_r);
    ab->in_orig = false;
    cpu->profile_core = saved_profile;
    bool orig_faulted = cpu->faulted;

    /* Capture original dirty pages (fail closed on OOM) */
    uint32_t orig_dirty_cnt = cpu->dirty_count;
    SavedDirtyPage *orig_pages = NULL;
    bool oom_fail = false;
    if (orig_dirty_cnt > 0) {
        orig_pages = (SavedDirtyPage *)calloc(orig_dirty_cnt, sizeof(SavedDirtyPage));
        if (!orig_pages) {
            oom_fail = true;
        } else {
            for (uint32_t i = 0; i < orig_dirty_cnt; ++i) {
                uint16_t pg = cpu->dirty_list[i];
                orig_pages[i].page = pg;
                orig_pages[i].data = (uint8_t *)malloc(SN_PAGE_SIZE);
                if (!orig_pages[i].data) {
                    oom_fail = true;
                    break;
                }
                if (cpu->pages[pg]) {
                    memcpy(orig_pages[i].data, cpu->pages[pg], SN_PAGE_SIZE);
                }
            }
        }
    }

    /* 3. Restore guest RAM and CPU registers to exact pre-call snapshot */
    arm_dirty_restore_pre(cpu);
    arm_dirty_end(cpu);

    memcpy(cpu->r, pre_r, sizeof(pre_r));
    cpu->cpsr = pre_cpsr;
    cpu->insn_count = pre_insns;
    cpu->hook_caller_lr = caller_lr;
    cpu->faulted = false;
    cpu->halted = false;

    /* 4. Run C replacement with dirty-page tracking (save pre-image for byte-for-byte untouched-page check) */
    ab->ignore_uninit_byte_va = 0u;
    arm_dirty_begin(cpu, true);
    bool handled = e->fn(cpu, va, e->user);
    uint32_t c_ret = cpu->r[0];
    uint32_t c_r[16];
    memcpy(c_r, cpu->r, sizeof(c_r));
    uint32_t c_dirty_cnt = cpu->dirty_count;
    uint16_t c_dirty_list[SN_MAX_DIRTY_PAGES];
    uint8_t *c_pre_ptrs[SN_MAX_DIRTY_PAGES];
    if (c_dirty_cnt > 0) {
        memcpy(c_dirty_list, cpu->dirty_list, c_dirty_cnt * sizeof(uint16_t));
        memcpy(c_pre_ptrs, cpu->dirty_pre, c_dirty_cnt * sizeof(uint8_t *));
    }

    /* 5. Compare return value (r0 if non-void), callee-saved registers (r4..r13), LR (r14), and EVERY dirty page byte */
    bool mismatch = false;
    if (oom_fail || !handled || orig_faulted) {
        mismatch = true;
        fprintf(stderr, "[ab] MISMATCH %s @ 0x%08X: oom=%d handled=%d orig_faulted=%d\n",
                e->name, va, oom_fail ? 1 : 0, handled ? 1 : 0, orig_faulted ? 1 : 0);
    }
    if (!mismatch && !e->is_void && c_ret != orig_ret) {
        mismatch = true;
        fprintf(stderr, "[ab] MISMATCH %s @ 0x%08X: r0 orig=0x%08X c=0x%08X (call #%llu)\n",
                e->name, va, orig_ret, c_ret, (unsigned long long)e->calls);
    }
    for (int reg = 4; !mismatch && reg <= 13; ++reg) {
        if (reg == 12) continue; /* r12 (ip) is caller-saved scratch in ARM APCS/AAPCS */
        if (c_r[reg] != orig_r[reg]) {
            mismatch = true;
            fprintf(stderr, "[ab] MISMATCH %s @ 0x%08X: r%d orig=0x%08X c=0x%08X\n",
                    e->name, va, reg, orig_r[reg], c_r[reg]);
        }
    }
    if (!mismatch && c_r[14] != pre_r[14]) {
        mismatch = true;
        fprintf(stderr, "[ab] MISMATCH %s @ 0x%08X: lr clobbered pre=0x%08X c=0x%08X\n",
                e->name, va, pre_r[14], c_r[14]);
    }

    /* Diff every page touched by original (ignoring dead guest stack frame bytes below pre_r[13]) */
    uint32_t sp_live = pre_r[13];
    uint32_t stack_end = SN_STACK_BASE + SN_STACK_SIZE;
    if (sp_live > stack_end) sp_live = stack_end;
    for (uint32_t i = 0; !mismatch && i < orig_dirty_cnt; ++i) {
        uint16_t pg = orig_pages[i].page;
        if (!orig_pages[i].data || !cpu->pages[pg]) continue;
        if (memcmp(orig_pages[i].data, cpu->pages[pg], SN_PAGE_SIZE) != 0) {
            for (uint32_t off = 0; off < SN_PAGE_SIZE; ++off) {
                if (orig_pages[i].data[off] != cpu->pages[pg][off]) {
                    uint32_t bad_va = ((uint32_t)pg << SN_PAGE_SHIFT) | off;
                    if (bad_va >= SN_STACK_BASE && bad_va < sp_live) continue;
                    if (ab->ignore_uninit_byte_va && bad_va == ab->ignore_uninit_byte_va) continue;
                    fprintf(stderr, "[ab] MISMATCH %s @ 0x%08X: mem[0x%08X] orig=0x%02X c=0x%02X (call #%llu, r0=%d, sp=0x%08X, r2=0x%08X)\n",
                            e->name, va, bad_va, orig_pages[i].data[off], cpu->pages[pg][off],
                            (unsigned long long)e->calls, (int32_t)orig_ret, sp_live, pre_r[2]);
                    mismatch = true;
                    break;
                }
            }
        }
    }

    /* Check if C changed any live byte on a page that original did not touch */
    for (uint32_t i = 0; !mismatch && i < c_dirty_cnt; ++i) {
        uint16_t pg = c_dirty_list[i];
        bool in_orig = false;
        for (uint32_t j = 0; j < orig_dirty_cnt; ++j) {
            if (orig_pages[j].page == pg) { in_orig = true; break; }
        }
        if (!in_orig && c_pre_ptrs[i] && cpu->pages[pg]) {
            if (memcmp(c_pre_ptrs[i], cpu->pages[pg], SN_PAGE_SIZE) != 0) {
                for (uint32_t off = 0; off < SN_PAGE_SIZE; ++off) {
                    if (c_pre_ptrs[i][off] != cpu->pages[pg][off]) {
                        uint32_t bad_va = ((uint32_t)pg << SN_PAGE_SHIFT) | off;
                        if (bad_va >= SN_STACK_BASE && bad_va < sp_live) continue;
                        fprintf(stderr, "[ab] MISMATCH %s @ 0x%08X: C changed untouched mem[0x%08X] orig=0x%02X c=0x%02X (call #%llu)\n",
                                e->name, va, bad_va, c_pre_ptrs[i][off], cpu->pages[pg][off],
                                (unsigned long long)e->calls);
                        mismatch = true;
                        break;
                    }
                }
            }
        }
    }

    arm_dirty_end(cpu);

    if (orig_pages) {
        for (uint32_t i = 0; i < orig_dirty_cnt; ++i) free(orig_pages[i].data);
        free(orig_pages);
    }

    if (mismatch) {
        e->ab_mismatches++;
        ab->total_mismatches++;
        cpu->faulted = true;
        cpu->halted = true;
        snprintf(cpu->fault_msg, sizeof(cpu->fault_msg), "A/B mismatch in %s @ 0x%08X", e->name, va);
    } else {
        cpu->r[15] = cpu->r[14] & ~3u;
    }

    ab->ignore_uninit_byte_va = 0u;
    ab->in_verify = false;
    return true;
}

void sn_ab_init(SnAbState *ab, bool enabled) {
    memset(ab, 0, sizeof(*ab));
    ab->enabled = enabled;
}

bool sn_ab_register(SnAbState *ab, ArmCpu *cpu, uint32_t va, const char *name,
                    const char *module, ArmHookFn fn, void *user,
                    bool is_void, bool ab_skip) {
    if (ab->count >= SN_MAX_REIMPLS) return false;
    if ((va & 3u) != 0u || va < SN_CODE_BASE || va >= SN_CODE_BASE + SN_CODE_MAX_SIZE) {
        fprintf(stderr, "[ab] ERROR: invalid hook VA 0x%08X (%s)\n", va, name ? name : "?");
        return false;
    }
    for (uint32_t i = 0; i < ab->count; ++i) {
        if (ab->entries[i].va == va) {
            fprintf(stderr, "[ab] ERROR: duplicate hook VA 0x%08X (%s)\n", va, name ? name : "?");
            return false;
        }
    }
    uint32_t idx = ab->count++;
    SnReimplEntry *e = &ab->entries[idx];
    memset(e, 0, sizeof(*e));
    e->va = va;
    e->name = name;
    e->module = module;
    e->fn = fn;
    e->user = user;
    e->is_void = is_void;
    e->ab_skip = ab_skip;

    g_hook_ctxs[idx].ab = ab;
    g_hook_ctxs[idx].entry = e;
    arm_set_hook(cpu, va, ab_trampoline, &g_hook_ctxs[idx]);
    return true;
}

void sn_ab_print_summary(const SnAbState *ab) {
    printf("[ab] Registered functions: %u | total A/B checks: %llu | total mismatches: %llu\n",
           ab->count, (unsigned long long)ab->total_checks, (unsigned long long)ab->total_mismatches);
    for (uint32_t i = 0; i < ab->count; ++i) {
        const SnReimplEntry *e = &ab->entries[i];
        printf("  0x%08X %-32s calls=%-8llu ab=%-8llu mism=%llu\n",
               e->va, e->name, (unsigned long long)e->calls,
               (unsigned long long)e->ab_checks, (unsigned long long)e->ab_mismatches);
    }
}
