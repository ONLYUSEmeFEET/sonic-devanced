/*
 * test_save_emulators.c - Automated multi-emulator flash save regression suite.
 *
 * Executes the real on-device sn_save_v2.c journal state machine (SNDV v4 +
 * SNTA v1 + TCG2 v2) against 4 exact emulator/hardware flash models:
 *   1. Real NGPC BIOS (ares / real hardware): cs0=3, cs1=3, VECT_FLASHERS + NOR &=
 *   2. RetroArch / Beetle NeoPop / Mednafen HLE: cs0=1, cs1=1, VECT_FLASHERS no-op,
 *      AMD erase no-op, VECT_FLASHWRITE direct overwrite + .srm persistence replay
 *   3. Flashcart without BIOS VECT_FLASHERS: cs0=3, cs1=3, NOR &= + AMD erase stub
 *   4. CS0 fallback emulator: cs0=1, cs1=1, CS1 unwritable -> automatic CS0 2M tail
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sn_save_v2.h"
#include "sn_tcg_bridge.h"
#include "sn_rom_layout.h"

/* Alias hardware journal symbols so this test links alongside host sn_save_v2.o */
#define sn_save_v2_init       emu_sn_save_v2_init
#define sn_save_v2_is_ready   emu_sn_save_v2_is_ready
#define sn_save_v2_is_busy    emu_sn_save_v2_is_busy
#define sn_save_v2_write      emu_sn_save_v2_write
#define sn_tcg2_save_load     emu_sn_tcg2_save_load
#define sn_tcg2_save_write    emu_sn_tcg2_save_write
#define sn_ta_save_init       emu_sn_ta_save_init
#define sn_ta_save_write      emu_sn_ta_save_write

#define SN_MOCK_FLASH_TEST 1

typedef enum EmuProfile {
    EMU_REAL_BIOS = 0,
    EMU_BEETLE_NEOPOP = 1,
    EMU_FLASHCART_AMD = 2,
    EMU_CS0_FALLBACK = 3
} EmuProfile;

static EmuProfile g_profile;
static sn_u8 g_flash_cs0[SN_ROM_CHIP0_SIZE];
static sn_u8 g_flash_cs1[SN_ROM_CHIP1_SIZE];
static sn_u8 g_srm_dirty_cs0[SN_ROM_CHIP0_SIZE / 256u];
static sn_u8 g_srm_dirty_cs1[SN_ROM_CHIP1_SIZE / 256u];
static int   g_bios_erase_calls;
static int   g_amd_erase_calls;
static int   g_bios_write_calls;

volatile sn_u8 g_mock_hw_watchdog;
volatile sn_u8 g_mock_cs0_size;
volatile sn_u8 g_mock_cs1_size;
sn_u32         g_mock_rom_end_abs = 0x3D786DUL;
const sn_u8    ngpc_flash_rom_end[4] = { 0xFFu, 0xFFu, 0xFFu, 0xFFu };

volatile sn_u8 *mock_flash_ptr(sn_u32 abs_addr) {
    if (abs_addr >= SN_ROM_CHIP1_BASE && abs_addr < SN_ROM_CHIP1_END) {
        return &g_flash_cs1[abs_addr - SN_ROM_CHIP1_BASE];
    }
    if (abs_addr >= SN_ROM_CHIP0_BASE && abs_addr < SN_ROM_CHIP0_END) {
        return &g_flash_cs0[abs_addr - SN_ROM_CHIP0_BASE];
    }
    fprintf(stderr, "FATAL: out-of-range flash ptr 0x%06lX\n", (unsigned long)abs_addr);
    exit(1);
}

static void erase_8k_at(sn_u8 chip, sn_u32 off) {
    sn_u8 *base = (chip == SN_FLASH_CHIP1) ? g_flash_cs1 : g_flash_cs0;
    if (off != 0x1F8000UL && off != 0x1FA000UL) {
        fprintf(stderr, "FATAL: illegal erase offset 0x%06lX on chip %u!\n",
                (unsigned long)off, (unsigned)chip);
        exit(1);
    }
    memset(base + off, 0xFF, 8192u);
}

void ngpc_flash_erase_block_bios(sn_u8 chip, sn_u8 block_num) {
    g_bios_erase_calls++;
    if (g_profile == EMU_REAL_BIOS) {
        if (block_num == 32u) erase_8k_at(chip, 0x1F8000UL);
        else if (block_num == 33u) erase_8k_at(chip, 0x1FA000UL);
    }
    /* EMU_BEETLE_NEOPOP and EMU_FLASHCART_AMD: VECT_FLASHERS is a no-op stub! */
}

void ngpc_flash_erase_asm(sn_u32 abs_block) {
    g_amd_erase_calls++;
    if (g_profile == EMU_REAL_BIOS || g_profile == EMU_FLASHCART_AMD) {
        if (abs_block >= SN_ROM_CHIP1_BASE) {
            erase_8k_at(SN_FLASH_CHIP1, abs_block - SN_ROM_CHIP1_BASE);
        } else if (abs_block >= SN_ROM_CHIP0_BASE) {
            erase_8k_at(SN_FLASH_CHIP0, abs_block - SN_ROM_CHIP0_BASE);
        }
    }
    /* EMU_BEETLE_NEOPOP: raw AMD erase is ignored (memory_unlock_flash_write == FALSE) */
}

void ngpc_flash_write_chip_bios(const void *src, sn_u32 offset, sn_u32 pages, sn_u8 chip) {
    const sn_u8 *s = (const sn_u8 *)src;
    sn_u32 len = pages * 256UL;
    sn_u32 i;
    g_bios_write_calls++;

    if (g_profile == EMU_CS0_FALLBACK && chip == SN_FLASH_CHIP1) {
        return; /* Simulate CS1 unwritable */
    }
    if (offset >= 0x1FC000UL) {
        fprintf(stderr, "FATAL: attempted write to PROHIBITED Block 34 (0x%06lX)!\n",
                (unsigned long)offset);
        exit(1);
    }
    for (i = 0UL; i < len; ++i) {
        sn_u8 *dst = (chip == SN_FLASH_CHIP1) ? &g_flash_cs1[offset + i] : &g_flash_cs0[offset + i];
        if (g_profile == EMU_BEETLE_NEOPOP || g_profile == EMU_CS0_FALLBACK) {
            /* Beetle NeoPop biosHLE.cpp directly overwrites ROM + logs flash_write() */
            *dst = s[i];
        } else {
            /* Real NOR flash: programming can only clear 1 -> 0 bits */
            *dst = (sn_u8)(*dst & s[i]);
        }
    }
    for (i = 0UL; i < pages; ++i) {
        sn_u32 pg = (offset >> 8) + i;
        if (chip == SN_FLASH_CHIP1) g_srm_dirty_cs1[pg] = 1u;
        else                        g_srm_dirty_cs0[pg] = 1u;
    }
}

void ngpc_flash_program_bytes_asm(sn_u32 abs_addr, const void *src, sn_u16 len) {
    const sn_u8 *s = (const sn_u8 *)src;
    sn_u16 i;
    if (g_profile == EMU_BEETLE_NEOPOP || g_profile == EMU_CS0_FALLBACK) {
        return; /* Ignored in HLE without unlock */
    }
    for (i = 0u; i < len; ++i) {
        volatile sn_u8 *dst = mock_flash_ptr(abs_addr + i);
        *dst = (sn_u8)(*dst & s[i]);
    }
}

#include "../../src/ngpc/sn_save_v2.c"

static int g_fail = 0;

static void check(int cond, const char *msg) {
    if (!cond) {
        fprintf(stderr, "  [FAIL] %s\n", msg);
        g_fail++;
    }
}

static void reset_flash_media(EmuProfile prof) {
    g_profile = prof;
    memset(g_flash_cs0, 0xFF, sizeof(g_flash_cs0));
    memset(g_flash_cs1, 0xFF, sizeof(g_flash_cs1));
    memset(g_srm_dirty_cs0, 0, sizeof(g_srm_dirty_cs0));
    memset(g_srm_dirty_cs1, 0, sizeof(g_srm_dirty_cs1));
    g_bios_erase_calls = 0;
    g_amd_erase_calls = 0;
    g_bios_write_calls = 0;
    if (prof == EMU_BEETLE_NEOPOP || prof == EMU_CS0_FALLBACK) {
        g_mock_cs0_size = 1u;
        g_mock_cs1_size = 1u;
    } else {
        g_mock_cs0_size = 3u;
        g_mock_cs1_size = 3u;
    }
}

/* Simulate hard reset on RetroArch/Beetle NeoPop: wipe non-persisted RAM, keep ONLY
 * flash pages that Beetle NeoPop recorded via VECT_FLASHWRITE -> flash_write()! */
static void simulate_beetle_hard_reset(void) {
    sn_u32 pg;
    for (pg = 0UL; pg < (SN_ROM_CHIP0_SIZE / 256u); ++pg) {
        if (!g_srm_dirty_cs0[pg]) memset(g_flash_cs0 + (pg << 8), 0xFF, 256u);
    }
    for (pg = 0UL; pg < (SN_ROM_CHIP1_SIZE / 256u); ++pg) {
        if (!g_srm_dirty_cs1[pg]) memset(g_flash_cs1 + (pg << 8), 0xFF, 256u);
    }
}

static void verify_block34_clean(const char *label) {
    sn_u32 i;
    int bad = 0;
    for (i = 0x1FC000UL; i < 0x200000UL; ++i) {
        if (g_flash_cs1[i] != 0xFFu || g_flash_cs0[i] != 0xFFu) {
            bad++;
        }
    }
    if (bad != 0) {
        fprintf(stderr, "  [FAIL] %s: Block 34 modified (%d bytes)!\n", label, bad);
        g_fail++;
    }
}

static void run_profile_test(EmuProfile prof, const char *label) {
    SnSaveData sav;
    SnSaveData rel;
    SnTimeAttackSave ta;
    SnTimeAttackSave ta_rel;
    sn_u8 sec[SN_TCG2_SECTOR_BYTES];
    sn_u8 sec_rel[SN_TCG2_SECTOR_BYTES];
    sn_u32 seq = 0UL;
    sn_u8 slot = 0xFFu;
    int cycle;

    reset_flash_media(prof);

    /* Boot 1: Fresh cart -> clear Act 1 + earn 15 rings + toggle option + Time Attack */
    emu_sn_save_v2_init(&sav);
    emu_sn_ta_save_init(&ta);
    check(emu_sn_save_v2_is_ready() == 1u, label);

    sav.valid = 1u;
    sav.unlocked_act = 1u;
    sav.difficulty_easy = 1u;
    sn_save_v2_deposit_rings(&sav, 15u);
    check(emu_sn_save_v2_write(&sav) == 1u, "Boot 1 Act 1 clear SNDV write");
    check(sn_ta_save_submit(&ta, 0u, 42u, 37u) == 1u, "Boot 1 TA submit");
    check(emu_sn_ta_save_write(&ta) == 1u, "Boot 1 SNTA write");

    /* Boot 2: Hard reset -> verify Sonic Act 1 clear + rings survived -> enter Chao Garden,
     * hatch Chao, rename to "Martin", buy fruit, and run 12 SAVE & EXIT cycles to force
     * multiple Bank A <-> Bank B erase rollovers! */
    if (prof == EMU_BEETLE_NEOPOP) simulate_beetle_hard_reset();
    emu_sn_save_v2_init(&rel);
    emu_sn_ta_save_init(&ta_rel);
    check(rel.valid == 1u && rel.unlocked_act == 1u && rel.ring_bank == 15UL && rel.difficulty_easy == 1u,
          "Boot 2 Sonic progression + rings survived hard reset");
    check(ta_rel.valid == 1u && ta_rel.best_secs[0] == 42u && ta_rel.best_cs[0] == 37u,
          "Boot 2 Time Attack record survived hard reset");

    /* Build verbatim EU TCG2 sector: hatched Chao named "Martin", egg cleared, 15 rings */
    memset(sec, 0, sizeof(sec));
    sec[0x58] = 0x00u; /* CHAO_STATE = present */
    sec[0x59] = 0xFFu; /* EGG_STATE = hatched/gone */
    sec[0x6A] = 0x2Du; sec[0x6B] = 0x41u; sec[0x6C] = 0x52u; /* "Mar..." */
    sec[0x6D] = 0x54u; sec[0x6E] = 0x49u; sec[0x6F] = 0x4Eu; sec[0x70] = 0x00u;
    sec[0x73] = 0x80u; /* mood */
    sec[0x74] = 0x64u; /* belly */

    for (cycle = 0; cycle < 12; ++cycle) {
        sn_u32 rings_now = (sn_u32)(15u + cycle * 3u);
        sec[0x04] = (sn_u8)(cycle + 1);
        sn_tcg_v2_prepare_sector_for_save(sec, rings_now);
        check(emu_sn_tcg2_save_write(sec, &seq, &slot) == 1u, "TCG2 save across multi-bank rollovers");
        sn_tcg_v2_sync_from_core(sec, rings_now, &rel);
        check(emu_sn_save_v2_write(&rel) == 1u, "SNDV lockstep mirror across rollovers");
    }

    /* Boot 3: Hard reset after 12 multi-bank rollovers -> verify EVERY record type survived! */
    if (prof == EMU_BEETLE_NEOPOP) simulate_beetle_hard_reset();
    memset(&rel, 0, sizeof(rel));
    memset(&ta_rel, 0, sizeof(ta_rel));
    memset(sec_rel, 0, sizeof(sec_rel));
    emu_sn_save_v2_init(&rel);
    emu_sn_ta_save_init(&ta_rel);
    check(rel.valid == 1u && rel.unlocked_act == 1u && rel.difficulty_easy == 1u,
          "Boot 3 Sonic progression survived 12 rollovers");
    check(rel.ring_bank == 48UL && rel.chao_flags == SN_SAVE_FLAG_CHAO_PRESENT,
          "Boot 3 rings + chao_flags survived 12 rollovers");
    check(ta_rel.valid == 1u && ta_rel.best_secs[0] == 42u && ta_rel.best_cs[0] == 37u,
          "Boot 3 Time Attack sibling preserved across 12 rollovers");
    check(emu_sn_tcg2_save_load(sec_rel, &seq, &slot) == 1u, "Boot 3 TCG2 reload after 12 rollovers");
    check(sec_rel[0x58] == 0x00u && sec_rel[0x59] == 0xFFu && sec_rel[0x6A] == 0x2Du && sec_rel[0x6F] == 0x4Eu,
          "Boot 3 hatched + named Chao survived hard reset");
    check(sec_rel[0x04] == 12u, "Boot 3 latest save_count == 12");

    if (prof == EMU_BEETLE_NEOPOP) {
        check(g_amd_erase_calls == 0, "Beetle NeoPop never stalls on AMD erase stub");
    } else if (prof == EMU_REAL_BIOS) {
        check(g_bios_erase_calls >= 2 && g_amd_erase_calls == 0, "Real BIOS uses VECT_FLASHERS cleanly");
    } else if (prof == EMU_FLASHCART_AMD) {
        check(g_amd_erase_calls >= 2, "Flashcart without BIOS erase falls back to AMD erase stub");
    }

    verify_block34_clean(label);
    printf("  [OK] %-26s (bios_wr=%d bios_ers=%d amd_ers=%d seq=%lu)\n",
           label, g_bios_write_calls, g_bios_erase_calls, g_amd_erase_calls, (unsigned long)seq);
}

int main(void) {
    printf("=== Multi-Emulator Flash Save Suite (SNDV + SNTA + TCG2) ===\n");
    run_profile_test(EMU_REAL_BIOS,     "Real BIOS (ares / HW)");
    run_profile_test(EMU_BEETLE_NEOPOP, "RetroArch / Beetle NeoPop");
    run_profile_test(EMU_FLASHCART_AMD, "Flashcart (AMD erase)");
    run_profile_test(EMU_CS0_FALLBACK,  "CS0-only HLE fallback");
    if (g_fail != 0) {
        fprintf(stderr, "FAILED: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("ALL 4 EMULATOR FLASH PROFILES PASSED.\n");
    return 0;
}
