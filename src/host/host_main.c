#include "arm_cpu.h"
#include "e32_loader.h"
#include "symbian_shims.h"
#include "oracle.h"
#include "ab_verify.h"
#include "../reimpl/sn_reimpl.h"

#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define SN_MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define SN_MKDIR(p) mkdir(p, 0755)
#endif

/* Canonical retail SonicN v1.0.14 sonicn.app SHA-256 (pinned in manifests/canonical_sonicn_v1.0.14.sha256) */
static const char *k_expected_sha256 = "cd39a26ef1d077f2f9b76ca6e62c633b5310781d01f7a50fc72514d5f7a42a35";

/* Known retail SonicN v1.0.14 VAs (verified in docs/internals.md) */
#define VA_APPUI_CONSTRUCTL   0x100163FCu
#define VA_APPVIEW_OFFERKEY   0x100188C8u

/* Scripted key timeline entry: hold buttons during [start_frame, end_frame] */
typedef struct ScriptSeg {
    uint32_t start_frame;
    uint32_t end_frame;
    uint32_t buttons;
} ScriptSeg;

#define MAX_SCRIPT_SEGS 256

static uint32_t parse_btn_token(const char *s) {
    uint32_t m = 0;
    char buf[64];
    snprintf(buf, sizeof(buf), "%.63s", s);
    char *p = buf;
    while (p && *p) {
        char *plus = strchr(p, '+');
        if (plus) *plus = '\0';
        if (strcmp(p, "A") == 0 || strcmp(p, "5") == 0)            m |= SN_BTN_A;
        else if (strcmp(p, "B") == 0 || strcmp(p, "7") == 0)       m |= SN_BTN_B;
        else if (strcmp(p, "START") == 0)                          m |= SN_BTN_START;
        else if (strcmp(p, "SEL") == 0 || strcmp(p, "SELECT") == 0) m |= SN_BTN_SELECT;
        else if (strcmp(p, "RIGHT") == 0)                          m |= SN_BTN_RIGHT;
        else if (strcmp(p, "LEFT") == 0)                           m |= SN_BTN_LEFT;
        else if (strcmp(p, "UP") == 0)                             m |= SN_BTN_UP;
        else if (strcmp(p, "DOWN") == 0)                           m |= SN_BTN_DOWN;
        else if (strcmp(p, "L") == 0 || strcmp(p, "1") == 0)       m |= SN_BTN_L;
        else if (strcmp(p, "R") == 0 || strcmp(p, "3") == 0)       m |= SN_BTN_R;
        else if (strcmp(p, "MODE") == 0 || strcmp(p, "#") == 0)    m |= SN_BTN_MODE;
        else if (strcmp(p, "MUTE") == 0 || strcmp(p, "0") == 0)    m |= SN_BTN_MUTE;
        p = plus ? (plus + 1) : NULL;
    }
    return m;
}

/* Format: "start-end:BTN+BTN,start-end:BTN" e.g. "30-35:START,90-95:A,160-260:RIGHT" */
static int parse_script(const char *spec, ScriptSeg *segs, int max_segs) {
    if (!spec || !spec[0]) return 0;
    char *copy = strdup(spec);
    if (!copy) return 0;
    int count = 0;
    char *tok = strtok(copy, ",");
    while (tok && count < max_segs) {
        unsigned s = 0, e = 0;
        char btn[64] = {0};
        if (sscanf(tok, "%u-%u:%63s", &s, &e, btn) == 3) {
            segs[count].start_frame = s;
            segs[count].end_frame = e;
            segs[count].buttons = parse_btn_token(btn);
            count++;
        } else if (sscanf(tok, "%u:%63s", &s, btn) == 2) {
            segs[count].start_frame = s;
            segs[count].end_frame = s + 2u;
            segs[count].buttons = parse_btn_token(btn);
            count++;
        }
        tok = strtok(NULL, ",");
    }
    free(copy);
    return count;
}

static uint32_t script_buttons_for_frame(const ScriptSeg *segs, int n, uint32_t frame) {
    uint32_t m = 0;
    for (int i = 0; i < n; ++i) {
        if (frame >= segs[i].start_frame && frame <= segs[i].end_frame) {
            m |= segs[i].buttons;
        }
    }
    return m;
}

/* Dispatch Symbian TKeyEvent to CSonicNAppView::OfferKeyEventL(const TKeyEvent&, TEventCode) */
static void send_symbian_key(ArmCpu *cpu, uint32_t appview_va, uint32_t scan_code, bool down) {
    uint32_t kev_va = SN_SHIM_BASE + 0x0B00u;
    arm_w32(cpu, kev_va + 0, scan_code); /* iCode */
    arm_w32(cpu, kev_va + 4, scan_code); /* iScanCode */
    arm_w32(cpu, kev_va + 8, 0);         /* iModifiers */
    arm_w32(cpu, kev_va + 12, 0);        /* iRepeats */
    /* Symbian TEventCode: EEventKeyDown = 3, EEventKeyUp = 2 */
    arm_call(cpu, VA_APPVIEW_OFFERKEY, appview_va, kev_va, down ? 3u : 2u, 0u);
}

static void sync_button_edges(ArmCpu *cpu, uint32_t appview_va, uint32_t prev, uint32_t curr) {
    static const struct { uint32_t bit; uint32_t scan; } k_map[] = {
        { SN_BTN_LEFT,   0x0Eu },
        { SN_BTN_RIGHT,  0x0Fu },
        { SN_BTN_UP,     0x10u },
        { SN_BTN_DOWN,   0x11u },
        { SN_BTN_A,      0x35u }, /* '5' */
        { SN_BTN_B,      0x37u }, /* '7' */
        { SN_BTN_L,      0x31u }, /* '1' */
        { SN_BTN_R,      0x33u }, /* '3' */
        { SN_BTN_START,  0xA4u }, /* Left Softkey */
        { SN_BTN_SELECT, 0xA5u }, /* Right Softkey */
        { SN_BTN_MODE,   0x7Fu }, /* '#' LetterBox/Zoom toggle */
        { SN_BTN_MUTE,   0x30u }, /* '0' Volume mute toggle */
    };
    uint32_t diff = prev ^ curr;
    if (!diff) return;
    for (size_t i = 0; i < sizeof(k_map) / sizeof(k_map[0]); ++i) {
        if (diff & k_map[i].bit) {
            bool down = (curr & k_map[i].bit) != 0u;
            send_symbian_key(cpu, appview_va, k_map[i].scan, down);
        }
    }
}

static uint32_t poll_sdl_buttons(bool *quit) {
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT) *quit = true;
        if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE) *quit = true;
    }
    const uint8_t *ks = SDL_GetKeyboardState(NULL);
    uint32_t m = 0;
    if (ks[SDL_SCANCODE_LEFT])      m |= SN_BTN_LEFT;
    if (ks[SDL_SCANCODE_RIGHT])     m |= SN_BTN_RIGHT;
    if (ks[SDL_SCANCODE_UP])        m |= SN_BTN_UP;
    if (ks[SDL_SCANCODE_DOWN])      m |= SN_BTN_DOWN;
    if (ks[SDL_SCANCODE_Z] || ks[SDL_SCANCODE_SPACE]) m |= SN_BTN_A;
    if (ks[SDL_SCANCODE_X])         m |= SN_BTN_B;
    if (ks[SDL_SCANCODE_RETURN])    m |= SN_BTN_START;
    if (ks[SDL_SCANCODE_BACKSPACE]) m |= SN_BTN_SELECT;
    if (ks[SDL_SCANCODE_A])         m |= SN_BTN_L;
    if (ks[SDL_SCANCODE_S])         m |= SN_BTN_R;
    if (ks[SDL_SCANCODE_TAB])       m |= SN_BTN_MODE;
    if (ks[SDL_SCANCODE_M] || ks[SDL_SCANCODE_0]) m |= SN_BTN_MUTE;
    return m;
}

int main(int argc, char **argv) {
    const char *asset_dir = "reference/sonicn/retail_v1.0.14/system/apps/sonicn";
    const char *save_dir = "build/sonicn_save";
    const char *record_path = NULL;
    const char *replay_path = NULL;
    const char *script_spec = NULL;
    const char *shot_dir = NULL;
    uint32_t shot_every = 0;
    uint32_t exit_after = 0;
    uint32_t rng_seed = 0x504E4943u;
    bool deterministic = false;
    bool headless = false;
    bool verbose = false;
    bool cpu_selftest = false;
    bool ab_verify = false;
    bool no_reimpl = false;
    bool profile_core = false;
    uint32_t dump_frame = 0xFFFFFFFFu;
    const char *dump_dir = NULL;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--asset-dir") == 0 && i + 1 < argc)      asset_dir = argv[++i];
        else if (strcmp(argv[i], "--save-dir") == 0 && i + 1 < argc)  save_dir = argv[++i];
        else if (strcmp(argv[i], "--record") == 0 && i + 1 < argc)    record_path = argv[++i];
        else if (strcmp(argv[i], "--replay") == 0 && i + 1 < argc)    replay_path = argv[++i];
        else if (strcmp(argv[i], "--script") == 0 && i + 1 < argc)    script_spec = argv[++i];
        else if (strcmp(argv[i], "--shot-dir") == 0 && i + 1 < argc)  shot_dir = argv[++i];
        else if (strcmp(argv[i], "--shot-every") == 0 && i + 1 < argc) shot_every = (uint32_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--exit-after") == 0 && i + 1 < argc) exit_after = (uint32_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc)      rng_seed = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--dump-frame") == 0 && i + 2 < argc) {
            dump_frame = (uint32_t)atoi(argv[++i]);
            dump_dir = argv[++i];
        }
        else if (strcmp(argv[i], "--deterministic") == 0)             deterministic = true;
        else if (strcmp(argv[i], "--headless") == 0)                  headless = true;
        else if (strcmp(argv[i], "--verbose") == 0)                   verbose = true;
        else if (strcmp(argv[i], "--cpu-selftest") == 0)              cpu_selftest = true;
        else if (strcmp(argv[i], "--ab-verify") == 0)                 ab_verify = true;
        else if (strcmp(argv[i], "--no-reimpl") == 0)                 no_reimpl = true;
        else if (strcmp(argv[i], "--profile-core") == 0)              profile_core = true;
    }

    if (cpu_selftest) {
        bool ok = arm_cpu_selftest();
        printf("[selftest] ARMv4 CPU self-test: %s\n", ok ? "PASS" : "FAIL");
        return ok ? 0 : 1;
    }

    if (record_path || replay_path) deterministic = true;

    /* Isolate deterministic runs from stale persistent save files */
    if (deterministic) {
        char p0[512], p1[512];
        SN_MKDIR(save_dir);
        snprintf(p0, sizeof(p0), "%.480s/sonic.da0", save_dir);
        snprintf(p1, sizeof(p1), "%.480s/sonic.da1", save_dir);
        remove(p0);
        remove(p1);
    }

    ArmCpu *cpu = (ArmCpu *)calloc(1, sizeof(ArmCpu));
    E32ImageInfo *img = (E32ImageInfo *)calloc(1, sizeof(E32ImageInfo));
    SymbianHost *sh = (SymbianHost *)calloc(1, sizeof(SymbianHost));
    if (!cpu || !img || !sh) return 1;

    if (!arm_cpu_init(cpu)) {
        fprintf(stderr, "[host] arm_cpu_init failed\n");
        return 1;
    }

    char app_path[512];
    snprintf(app_path, sizeof(app_path), "%s/sonicn.app", asset_dir);
    if (!e32_load_sonicn(cpu, app_path, k_expected_sha256, img)) {
        fprintf(stderr, "[host] failed to load %s\n", app_path);
        return 1;
    }
    printf("[host] Loaded %s (SHA-256: %s)\n", app_path, img->sha256_hex);
    printf("[host] code_size=0x%X text_size=0x%X imports=%u NewApplication=0x%08X\n",
           img->code_size, img->text_size, img->num_imports, img->export_newapp_va);

    SnOracle oracle;
    sn_oracle_init(&oracle, rng_seed);
    if (replay_path) {
        if (!sn_oracle_load_replay(&oracle, replay_path)) return 1;
        rng_seed = oracle.rng_seed;
        if (exit_after == 0) exit_after = oracle.frame_count;
    } else if (record_path) {
        sn_oracle_start_record(&oracle, record_path);
    }

    ScriptSeg segs[MAX_SCRIPT_SEGS];
    int nsegs = parse_script(script_spec, segs, MAX_SCRIPT_SEGS);

    if (!symbian_host_init(sh, cpu, img, asset_dir, save_dir, deterministic, rng_seed, verbose)) {
        fprintf(stderr, "[host] symbian_host_init failed\n");
        return 1;
    }

    SnAbState ab;
    sn_ab_init(&ab, ab_verify);
    if (!no_reimpl) {
        sn_reimpl_register_all(&ab, cpu, sh);
    }
    if (profile_core) {
        cpu->core_call_counts = (uint32_t *)calloc(0x150000u >> 2, sizeof(uint32_t));
        cpu->profile_core = (cpu->core_call_counts != NULL);
    }

    /* ----------------------------------------------------------------------
     * Symbian OS 6.1 App Boot Sequence:
     *   1. NewApplication() -> CSonicNApplication*
     *   2. Allocate CSonicNAppUi (0x100 bytes), call CSonicNAppUi::ConstructL()
     *      which initializes NOKIAFC, allocates CSonicNAppView (0x86920 bytes),
     *      calls CSonicNAppView::ConstructL(), and starts CPeriodic timer!
     * -------------------------------------------------------------------- */
    sh->app_va = arm_call(cpu, img->export_newapp_va, 0, 0, 0, 0);
    if (cpu->faulted) {
        fprintf(stderr, "[boot] fault in NewApplication: %s (PC=0x%08X LR=0x%08X addr=0x%08X)\n",
                cpu->fault_msg, cpu->fault_pc, cpu->fault_lr, cpu->fault_addr);
        return 2;
    }

    sh->appui_va = symbian_guest_alloc(sh, 0x100u, true);
    arm_w32(cpu, sh->appui_va, 0x1014EF88u); /* CSonicNAppUi vtable */
    arm_call(cpu, VA_APPUI_CONSTRUCTL, sh->appui_va, 0, 0, 0);
    if (cpu->faulted) {
        fprintf(stderr, "[boot] fault in AppUi::ConstructL: %s (PC=0x%08X LR=0x%08X addr=0x%08X)\n",
                cpu->fault_msg, cpu->fault_pc, cpu->fault_lr, cpu->fault_addr);
        return 2;
    }

    sh->appview_va = arm_r32(cpu, sh->appui_va + 0x60u);
    printf("[boot] App=0x%08X AppUi=0x%08X AppView=0x%08X CPeriodicFn=0x%08X active=%d delay_us=%u interval_us=%u\n",
           sh->app_va, sh->appui_va, sh->appview_va, sh->periodic_fn_va, sh->periodic_active ? 1 : 0,
           sh->periodic_delay_us, sh->periodic_interval_us);
    if (oracle.recording && sh->periodic_has_timing) {
        sn_oracle_set_periodic(&oracle, sh->periodic_delay_us, sh->periodic_interval_us);
    }

    if (!sh->periodic_fn_va || !sh->appview_va) {
        fprintf(stderr, "[boot] ERROR: CPeriodic callback or AppView not initialized!\n");
        return 3;
    }

    if (shot_dir) SN_MKDIR(shot_dir);

    /* Optional SDL2 window */
    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;
    SDL_Texture *tex = NULL;
    uint32_t argb_buf[SN_SCREEN_W * SN_SCREEN_H];
    uint8_t rgb24_buf[SN_SCREEN_W * SN_SCREEN_H * 3];

    if (!headless) {
        if (SDL_Init(SDL_INIT_VIDEO) == 0) {
            win = SDL_CreateWindow("SonicN v1.0.14 Oracle Host",
                                   SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                   SN_SCREEN_W * 3, SN_SCREEN_H * 3, SDL_WINDOW_SHOWN);
            if (win) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
            if (ren) tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                             SN_SCREEN_W, SN_SCREEN_H);
        }
    }

    uint32_t prev_buttons = 0;
    bool quit = false;
    uint32_t frame = 0;

    while (!quit && !sh->exit_requested && !cpu->faulted) {
        if (exit_after > 0 && frame >= exit_after) break;

        uint32_t buttons = 0;
        if (oracle.replaying) {
            buttons = sn_oracle_replay_buttons(&oracle, frame);
        } else {
            if (!headless) buttons |= poll_sdl_buttons(&quit);
            buttons |= script_buttons_for_frame(segs, nsegs, frame);
        }

        sync_button_edges(cpu, sh->appview_va, prev_buttons, buttons);
        prev_buttons = buttons;

        /* Advance deterministic virtual time (60 Hz frame step) */
        sh->frame_index = frame;
        sh->virt_usec += 16667ull;
        sh->virt_ticks = (uint32_t)((frame * 64u) / 60u) + 64u;

        if (sh->periodic_active && sh->periodic_fn_va) {
            arm_call(cpu, sh->periodic_fn_va, sh->periodic_arg_va, 0, 0, 0);
        }
        if (cpu->faulted) {
            fprintf(stderr, "[run] fault on frame %u: %s (PC=0x%08X LR=0x%08X addr=0x%08X)\n",
                    frame, cpu->fault_msg, cpu->fault_pc, cpu->fault_lr, cpu->fault_addr);
            break;
        }

        uint64_t sim_h = symbian_hash_sim_state(sh);
        uint64_t fb_h = symbian_hash_framebuffer(sh);
        sn_oracle_commit_frame(&oracle, frame, buttons, sim_h, fb_h);

        if (shot_dir && shot_every > 0 && (frame % shot_every == 0)) {
            char spath[512];
            snprintf(spath, sizeof(spath), "%s/frame_%05u.png", shot_dir, frame);
            symbian_screen_to_rgb24(sh, rgb24_buf);
            sn_write_png_rgb24(spath, SN_SCREEN_W, SN_SCREEN_H, rgb24_buf);
        }

        if (dump_dir && frame == dump_frame && sh->appview_va) {
            SN_MKDIR(dump_dir);
            char dpath[512];
            /* Dump entire 551,200-byte CSonicNAppView (contains virtual GBA HW/PAL/VRAM/OAM/RAM) */
            snprintf(dpath, sizeof(dpath), "%.450s/appview_f%05u.bin", dump_dir, frame);
            FILE *df = fopen(dpath, "wb");
            if (df) {
                uint8_t *tmp = (uint8_t *)malloc(0x86920u);
                if (tmp) {
                    arm_memcpy_from_guest(cpu, tmp, sh->appview_va, 0x86920u);
                    fwrite(tmp, 1, 0x86920u, df);
                    free(tmp);
                }
                fclose(df);
                printf("[dump] wrote %s (appview=0x%08X)\n", dpath, sh->appview_va);
            }
            /* Also dump raw 176x208 RGB444 screen and PNG */
            snprintf(dpath, sizeof(dpath), "%.450s/screen_f%05u.png", dump_dir, frame);
            symbian_screen_to_rgb24(sh, rgb24_buf);
            sn_write_png_rgb24(dpath, SN_SCREEN_W, SN_SCREEN_H, rgb24_buf);
        }

        if (tex && ren) {
            symbian_screen_to_argb8888(sh, argb_buf);
            SDL_UpdateTexture(tex, NULL, argb_buf, SN_SCREEN_W * 4);
            SDL_RenderClear(ren);
            SDL_RenderCopy(ren, tex, NULL, NULL);
            SDL_RenderPresent(ren);
        }

        if (verbose && (frame % 60 == 0)) {
            printf("[frame %4u] presents=%u sim=0x%016llX fb=0x%016llX insns=%llu\n",
                   frame, sh->present_count, (unsigned long long)sim_h,
                   (unsigned long long)fb_h, (unsigned long long)cpu->insn_count);
        }
        frame++;
    }

    printf("[host] Completed %u frames (presents=%u, insns=%llu)\n",
           frame, sh->present_count, (unsigned long long)cpu->insn_count);

    int rc = (cpu->faulted || (sh->exit_requested && sh->exit_code != 0)) ? 2 : 0;
    if (oracle.recording) {
        if (!sn_oracle_save_record(&oracle)) rc = 3;
    } else if (oracle.replaying) {
        bool complete = (frame == oracle.frame_count) && !cpu->faulted && !sh->exit_requested;
        bool pass = complete && (oracle.replay_mismatches_sim == 0 && oracle.replay_mismatches_fb == 0);
        printf("[oracle] Replay check (%u/%u frames): sim_mismatches=%u fb_mismatches=%u -> %s\n",
               frame, oracle.frame_count, oracle.replay_mismatches_sim, oracle.replay_mismatches_fb,
               pass ? "PASS" : "FAIL");
        if (oracle.has_periodic) {
            printf("[oracle] Replay header periodic_delay_us=%u periodic_interval_us=%u\n",
                   oracle.periodic_delay_us, oracle.periodic_interval_us);
        }
        if (!pass) rc = 4;
    }

    if (!no_reimpl) {
        sn_ab_print_summary(&ab);
        if (ab.total_mismatches > 0) rc = 5;
    }
    if (profile_core && cpu->core_call_counts) {
        uint32_t nslots = 0x150000u >> 2;
        uint32_t game_start = 0x02C000u >> 2;
        uint32_t game_end   = 0x138000u >> 2;
        printf("[profile] Top 30 game-core functions in 0x1002C000..0x10138000:\n");
        for (int k = 0; k < 30; ++k) {
            uint32_t best_i = 0, best_c = 0;
            for (uint32_t i = game_start; i < game_end; ++i) {
                if (cpu->core_call_counts[i] > best_c) {
                    best_c = cpu->core_call_counts[i];
                    best_i = i;
                }
            }
            if (best_c == 0) break;
            printf("  #%2d: 0x%08X  calls=%u\n", k + 1, SN_CODE_BASE + best_i * 4u, best_c);
            cpu->core_call_counts[best_i] = 0;
        }
        printf("[profile] Top 15 engine functions in 0x10000000..0x1002C000:\n");
        for (int k = 0; k < 15; ++k) {
            uint32_t best_i = 0, best_c = 0;
            for (uint32_t i = 0; i < game_start && i < nslots; ++i) {
                if (cpu->core_call_counts[i] > best_c) {
                    best_c = cpu->core_call_counts[i];
                    best_i = i;
                }
            }
            if (best_c == 0) break;
            printf("  #%2d: 0x%08X  calls=%u\n", k + 1, SN_CODE_BASE + best_i * 4u, best_c);
            cpu->core_call_counts[best_i] = 0;
        }
    }
    if (tex) SDL_DestroyTexture(tex);
    if (ren) SDL_DestroyRenderer(ren);
    if (win) SDL_DestroyWindow(win);
    if (!headless) SDL_Quit();

    sn_oracle_destroy(&oracle);
    symbian_host_destroy(sh);
    arm_cpu_destroy(cpu);
    free(sh);
    free(img);
    free(cpu);
    return rc;
}
