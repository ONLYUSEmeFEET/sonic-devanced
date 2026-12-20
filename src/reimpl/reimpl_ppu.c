#include "sn_reimpl.h"

#include <stdint.h>

static inline uint16_t avg12_fast(uint16_t a, uint16_t b) {
    /* SonicN retail 12-bit RGB444 fast half-add (lint-claims: oracle-verified):
     *   ((a >> 1) & 0x0777) + ((b >> 1) & 0x0777)
     * (in ARM: lsr #1; bic #0x88; lsl #21; lsr #21) */
    uint16_t ha = (uint16_t)((a >> 1) & 0x0777u);
    uint16_t hb = (uint16_t)((b >> 1) & 0x0777u);
    return (uint16_t)(ha + hb);
}

static inline uint32_t get_bitmap_data_va(SymbianHost *sh, uint32_t bmp_obj_va) {
    if (!bmp_obj_va) return 0u;
    uint32_t idx = arm_r32(sh->cpu, bmp_obj_va + 4u);
    if (idx >= 1u && idx < SN_MAX_BITMAPS && sh->bitmaps[idx].in_use && sh->bitmaps[idx].obj_va == bmp_obj_va) {
        return sh->bitmaps[idx].data_va;
    }
    for (uint32_t i = 1u; i < SN_MAX_BITMAPS; ++i) {
        if (sh->bitmaps[i].in_use && sh->bitmaps[i].obj_va == bmp_obj_va) {
            return sh->bitmaps[i].data_va;
        }
    }
    return 0u;
}

/*
 * @va 0x10004498
 * @name sn_clear_display_fb
 * @status PENDING_AB
 */
static bool reimpl_clear_display_fb(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va;
    SymbianHost *sh = (SymbianHost *)user;
    uint32_t ppu = cpu->r[0];
    uint32_t flip = (arm_r32(cpu, ppu + 0x38u) + 1u) & 1u;
    uint32_t bmp_va = arm_r32(cpu, ppu + 0x30u + flip * 4u);
    uint32_t dst = get_bitmap_data_va(sh, bmp_va);
    if (!dst) return true;

    for (uint32_t y = 0; y < 208u; ++y) {
        arm_memset_guest(cpu, dst + y * 0x200u, 0, 176u * 2u);
    }
    cpu->r[0] = dst + 208u * 0x200u;
    return true;
}

/*
 * @va 0x10003248
 * @name sn_present_scale_frame
 * @status ORACLE_AB_PASS replays=1 calls=962 (modes=0,3)
 */
static bool reimpl_present_scale_frame(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va;
    SymbianHost *sh = (SymbianHost *)user;
    uint32_t ppu = cpu->r[0];
    uint32_t mode = cpu->r[1];

    uint32_t src_bmp = arm_r32(cpu, ppu + 0x3Cu);
    uint32_t flip = arm_r32(cpu, ppu + 0x38u);
    uint32_t dst_bmp = arm_r32(cpu, ppu + 0x30u + flip * 4u);

    uint32_t src_base = get_bitmap_data_va(sh, src_bmp) + 0x1010u;
    uint32_t dst_base = get_bitmap_data_va(sh, dst_bmp);

    if (mode == 0u) {
        /* Mode 0 (LetterBox): exact 3/4 scale (240x160 -> 180x120) at Y = 44 (dst + 0x5800) */
        uint32_t srow = src_base;
        uint32_t drow = dst_base + 0x5800u;
        for (uint32_t g = 0; g < 40u; ++g) {
            /* 2 vertically unblended rows */
            for (uint32_t r = 0; r < 2u; ++r) {
                uint32_t ip = srow;
                uint32_t lr = drow;
                for (uint32_t x = 0; x < 15u; ++x) {
                    for (uint32_t q = 0; q < 4u; ++q) {
                        uint16_t p0 = arm_r16(cpu, ip + q * 8u + 0u) & 0x0FFFu;
                        uint16_t p1 = arm_r16(cpu, ip + q * 8u + 2u) & 0x0FFFu;
                        uint16_t raw2 = arm_r16(cpu, ip + q * 8u + 4u);
                        uint16_t raw3 = arm_r16(cpu, ip + q * 8u + 6u);
                        uint16_t p2 = ((raw2 & 0x0FFFu) == (raw3 & 0x0FFFu))
                                      ? (uint16_t)(raw2 & 0x0FFFu)
                                      : avg12_fast(raw2, raw3);
                        arm_w16(cpu, lr + q * 6u + 0u, p0);
                        arm_w16(cpu, lr + q * 6u + 2u, p1);
                        arm_w16(cpu, lr + q * 6u + 4u, p2);
                    }
                    ip += 0x20u;
                    lr += 0x18u;
                }
                srow += 0x200u;
                drow += 0x200u;
            }
            /* 1 vertically blended row combining srow and srow + 0x200 */
            {
                uint32_t ip = srow;
                uint32_t ip2 = srow + 0x200u;
                uint32_t lr = drow;
                for (uint32_t x = 0; x < 15u; ++x) {
                    for (uint32_t q = 0; q < 4u; ++q) {
                        uint16_t a0 = arm_r16(cpu, ip + q * 8u + 0u);
                        uint16_t b0 = arm_r16(cpu, ip2 + q * 8u + 0u);
                        uint16_t d0 = (a0 == b0) ? a0 : avg12_fast(a0, b0);

                        uint16_t a1 = arm_r16(cpu, ip + q * 8u + 2u);
                        uint16_t b1 = arm_r16(cpu, ip2 + q * 8u + 2u);
                        uint16_t d1 = (a1 == b1) ? a1 : avg12_fast(a1, b1);

                        uint16_t a2 = arm_r16(cpu, ip + q * 8u + 4u);
                        uint16_t b2 = arm_r16(cpu, ip2 + q * 8u + 4u);
                        uint16_t t2 = (a2 == b2) ? a2 : avg12_fast(a2, b2);
                        uint16_t a3 = arm_r16(cpu, ip + q * 8u + 6u);
                        uint16_t d2 = (t2 == a3) ? t2 : avg12_fast(t2, a3);

                        arm_w16(cpu, lr + q * 6u + 0u, d0);
                        arm_w16(cpu, lr + q * 6u + 2u, d1);
                        arm_w16(cpu, lr + q * 6u + 4u, d2);
                    }
                    ip += 0x20u;
                    ip2 += 0x20u;
                    lr += 0x18u;
                }
                srow += 0x400u;
                drow += 0x200u;
            }
        }
    } else if (mode == 1u) {
        /* Mode 1 (Zoom 1:1): centered 176xH crop (skip 32 px left) at Y = 24 (dst + 0x3000) */
        uint32_t hw_ctx = arm_r32(cpu, ppu + 0x60u);
        uint32_t active_h = arm_r32(cpu, hw_ctx + 0x3Cu);
        uint32_t srow = src_base;
        uint32_t drow = dst_base + 0x3000u;
        for (uint32_t y = 0; y < active_h; ++y) {
            uint32_t ip = srow + 0x40u;
            uint32_t lr = drow;
            for (uint32_t x = 0; x < 176u; ++x) {
                arm_w16(cpu, lr + x * 2u, arm_r16(cpu, ip + x * 2u) & 0x0FFFu);
            }
            srow += 0x200u;
            drow += 0x200u;
        }
    } else if (mode == 3u) {
        /* Mode 3 (Menu 1:1): top-left 176xH copy at Y = 0 */
        uint32_t hw_ctx = arm_r32(cpu, ppu + 0x60u);
        uint32_t active_h = arm_r32(cpu, hw_ctx + 0x3Cu);
        uint32_t srow = src_base;
        uint32_t drow = dst_base;
        for (uint32_t y = 0; y < active_h; ++y) {
            for (uint32_t x = 0; x < 176u; ++x) {
                arm_w16(cpu, drow + x * 2u, arm_r16(cpu, srow + x * 2u) & 0x0FFFu);
            }
            srow += 0x200u;
            drow += 0x200u;
        }
    } else {
        /* Mode 2 (and retail default for mode > 3): Stretch 3/4 X, 1:1 Y at Y = 24 (dst + 0x3000) */
        uint32_t hw_ctx = arm_r32(cpu, ppu + 0x60u);
        uint32_t active_h = arm_r32(cpu, hw_ctx + 0x3Cu);
        uint32_t srow = src_base;
        uint32_t drow = dst_base + 0x3000u;
        for (uint32_t y = 0; y < active_h; ++y) {
            uint32_t ip = srow;
            uint32_t lr = drow;
            for (uint32_t x = 0; x < 15u; ++x) {
                for (uint32_t q = 0; q < 4u; ++q) {
                    uint16_t p0 = arm_r16(cpu, ip + q * 8u + 0u) & 0x0FFFu;
                    uint16_t p1 = arm_r16(cpu, ip + q * 8u + 2u) & 0x0FFFu;
                    uint16_t raw2 = arm_r16(cpu, ip + q * 8u + 4u);
                    uint16_t raw3 = arm_r16(cpu, ip + q * 8u + 6u);
                    uint16_t p2 = ((raw2 & 0x0FFFu) == (raw3 & 0x0FFFu))
                                  ? (uint16_t)(raw2 & 0x0FFFu)
                                  : avg12_fast(raw2, raw3);
                    arm_w16(cpu, lr + q * 6u + 0u, p0);
                    arm_w16(cpu, lr + q * 6u + 2u, p1);
                    arm_w16(cpu, lr + q * 6u + 4u, p2);
                }
                ip += 0x20u;
                lr += 0x18u;
            }
            srow += 0x200u;
            drow += 0x200u;
        }
    }
    return true;
}

/*
 * @va 0x10016234
 * @name sn_bitmap_fade_rgb444
 * @status ORACLE_AB_PASS replays=1 calls=137
 */
static bool reimpl_bitmap_fade_rgb444(ArmCpu *cpu, uint32_t va, void *user) {
    (void)va;
    SymbianHost *sh = (SymbianHost *)user;
    uint32_t self = cpu->r[0];
    uint32_t level = cpu->r[1] & 0xFFu;
    uint32_t to_white = cpu->r[2] & 0xFFu;

    uint32_t src_va = get_bitmap_data_va(sh, arm_r32(cpu, self + 0x34u));
    uint32_t dst_va = get_bitmap_data_va(sh, arm_r32(cpu, self + 0x38u));
    int32_t w = (int32_t)arm_r32(cpu, self + 0x3Cu);
    int32_t h = (int32_t)arm_r32(cpu, self + 0x40u);
    if (!src_va || !dst_va || w <= 0 || h <= 0) {
        cpu->r[0] = dst_va;
        return true;
    }

    uint32_t sp = src_va, dp = dst_va;
    for (int32_t y = 0; y < h; ++y) {
        for (int32_t x = 0; x < w; ++x) {
            uint16_t c = arm_r16(cpu, sp);
            sp += 2u;
            uint16_t out;
            if (to_white) {
                uint32_t r0 = c & 0x00Fu;
                uint32_t r1 = c & 0x0F0u;
                uint32_t r2 = c & 0xF00u;
                uint32_t add0 = (((0x00Fu - r0) * level) >> 4) & 0x00Fu;
                uint32_t add1 = (((0x0F0u - r1) * level) >> 4) & 0x0F0u;
                uint32_t add2 = (((0xF00u - r2) * level) >> 4) & 0xF00u;
                out = (uint16_t)(c + (add0 | add1 | add2));
            } else {
                uint32_t o0 = (((c & 0x00Fu) * level) >> 4) & 0x00Fu;
                uint32_t o1 = (((c & 0x0F0u) * level) >> 4) & 0x0F0u;
                uint32_t o2 = (((c & 0xF00u) * level) >> 4) & 0xF00u;
                out = (uint16_t)(o0 | o1 | o2);
            }
            arm_w16(cpu, dp, out);
            dp += 2u;
        }
    }
    cpu->r[0] = dp;
    return true;
}

void sn_reimpl_register_ppu(SnAbState *ab, ArmCpu *cpu, SymbianHost *sh) {
    sn_ab_register(ab, cpu, 0x10004498u, "sn_clear_display_fb",    "reimpl_ppu.c", reimpl_clear_display_fb,    sh, true, false);
    sn_ab_register(ab, cpu, 0x10003248u, "sn_present_scale_frame", "reimpl_ppu.c", reimpl_present_scale_frame, sh, true, false);
    sn_ab_register(ab, cpu, 0x10016234u, "sn_bitmap_fade_rgb444",  "reimpl_ppu.c", reimpl_bitmap_fade_rgb444,  sh, true, false);
}
