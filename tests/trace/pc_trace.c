/*
 * pc_trace.c - Headless PC core tracer for Sonic Devanced.
 * Compiles src/core (sn_act, sn_player, sn_terrain, sn_entities, sn_boss_z1..z4)
 * and emits compact binary SNTR v1 traces (.pctrace) matching trace_format.py
 * and tools/gba_oracle/trace.lua (120 bytes/frame, little-endian, FNV-1a 64-bit).
 *
 * Usage:
 *   pc_trace.exe <input.inputs> <output.pctrace> [frames_override] [act_override]
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sn_types.h"
#include "sn_act.h"
#include "sn_terrain.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_boss_z1.h"
#include "sn_boss_z2.h"
#include "sn_boss_z3.h"
#include "sn_boss_z4.h"

#define SNTR_MAX_OBJ_SLOTS 8u
#define SNTR_HASH_OFFSET   112u
#define SNTR_RECORD_SIZE   120u
#define SNTR_VERSION       1u

/* Canonical SNTR input bitmask (matches trace_format.py and GBA KEYINPUT) */
#define SNTR_BTN_A       (1u << 0)
#define SNTR_BTN_B       (1u << 1)
#define SNTR_BTN_SELECT  (1u << 2)
#define SNTR_BTN_START   (1u << 3)
#define SNTR_BTN_RIGHT   (1u << 4)
#define SNTR_BTN_LEFT    (1u << 5)
#define SNTR_BTN_UP      (1u << 6)
#define SNTR_BTN_DOWN    (1u << 7)
#define SNTR_BTN_R       (1u << 8)
#define SNTR_BTN_L       (1u << 9)

/* Canonical move_state bit positions packed from SnPlayerState */
#define MS_FACING_LEFT   (1u << 0)
#define MS_IN_AIR        (1u << 1)
#define MS_ROLLING       (1u << 2)
#define MS_ON_OBJ        (1u << 3)
#define MS_PUSHING       (1u << 4)
#define MS_DEAD          (1u << 5)
#define MS_SPINDASH      (1u << 6)
#define MS_CROUCHING     (1u << 7)
#define MS_HURT_AIR      (1u << 8)
#define MS_GRINDING      (1u << 9)
#define MS_HANGING       (1u << 10)
#define MS_JUMPING       (1u << 11)

typedef struct InputSeg {
    uint32_t start;
    uint32_t end;
    uint32_t mask;
} InputSeg;

#define MAX_SEGS 256

typedef struct ScriptCfg {
    InputSeg segs[MAX_SEGS];
    int      seg_count;
    uint16_t act_id;
    uint32_t frames;
    int      has_warp_x;
    int      has_warp_y;
    int32_t  warp_x;
    int32_t  warp_y;
    int      init_rings;
    int      trigger_hurt_frame;
} ScriptCfg;

static uint64_t fnv1a_64(const uint8_t *buf, size_t len) {
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < len; ++i) {
        h ^= (uint64_t)buf[i];
        h *= 1099511628211ull;
    }
    return h;
}

static void wr_u16_le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void wr_i16_le(uint8_t *p, int16_t v) {
    wr_u16_le(p, (uint16_t)v);
}

static void wr_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void wr_i32_le(uint8_t *p, int32_t v) {
    wr_u32_le(p, (uint32_t)v);
}

static void wr_u64_le(uint8_t *p, uint64_t v) {
    wr_u32_le(p, (uint32_t)(v & 0xFFFFFFFFu));
    wr_u32_le(p + 4, (uint32_t)(v >> 32));
}

static uint32_t parse_btn_tokens(const char *s) {
    uint32_t m = 0;
    char buf[128];
    snprintf(buf, sizeof(buf), "%.127s", s);
    char *p = buf;
    while (p && *p) {
        char *plus = strchr(p, '+');
        if (plus) *plus = '\0';
        if (strcmp(p, "A") == 0) m |= SNTR_BTN_A;
        else if (strcmp(p, "B") == 0) m |= SNTR_BTN_B;
        else if (strcmp(p, "SELECT") == 0 || strcmp(p, "SEL") == 0) m |= SNTR_BTN_SELECT;
        else if (strcmp(p, "START") == 0) m |= SNTR_BTN_START;
        else if (strcmp(p, "RIGHT") == 0) m |= SNTR_BTN_RIGHT;
        else if (strcmp(p, "LEFT") == 0) m |= SNTR_BTN_LEFT;
        else if (strcmp(p, "UP") == 0) m |= SNTR_BTN_UP;
        else if (strcmp(p, "DOWN") == 0) m |= SNTR_BTN_DOWN;
        else if (strcmp(p, "R") == 0) m |= SNTR_BTN_R;
        else if (strcmp(p, "L") == 0) m |= SNTR_BTN_L;
        p = plus ? (plus + 1) : NULL;
    }
    return m;
}

static void trim_line(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\r' || s[n - 1] == '\n' || s[n - 1] == ' ' || s[n - 1] == '\t')) {
        s[--n] = '\0';
    }
}

static int parse_inputs_file(const char *path, ScriptCfg *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->act_id = 0;
    cfg->frames = 300;
    cfg->trigger_hurt_frame = -1;

    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "[pc_trace] cannot open %s\n", path);
        return 0;
    }
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        trim_line(line);
        char *s = line;
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) continue;
        if (*s == '#') {
            const char *kv;
            if ((kv = strstr(s, "act=")) != NULL) cfg->act_id = (uint16_t)atoi(kv + 4);
            if ((kv = strstr(s, "frames=")) != NULL) cfg->frames = (uint32_t)atoi(kv + 7);
            if ((kv = strstr(s, "warp_x=")) != NULL) { cfg->has_warp_x = 1; cfg->warp_x = atoi(kv + 7); }
            if ((kv = strstr(s, "warp_y=")) != NULL) { cfg->has_warp_y = 1; cfg->warp_y = atoi(kv + 7); }
            if ((kv = strstr(s, "rings=")) != NULL) cfg->init_rings = atoi(kv + 6);
            if ((kv = strstr(s, "hurt_frame=")) != NULL) cfg->trigger_hurt_frame = atoi(kv + 11);
            continue;
        }
        char *tok = strtok(s, ",");
        while (tok && cfg->seg_count < MAX_SEGS) {
            while (*tok == ' ' || *tok == '\t') tok++;
            unsigned a = 0, b = 0;
            char btns[128] = {0};
            if (sscanf(tok, "%u-%u:%127s", &a, &b, btns) == 3) {
                cfg->segs[cfg->seg_count].start = a;
                cfg->segs[cfg->seg_count].end = b;
                cfg->segs[cfg->seg_count].mask = parse_btn_tokens(btns);
                cfg->seg_count++;
            } else if (sscanf(tok, "%u:%127s", &a, btns) == 2) {
                cfg->segs[cfg->seg_count].start = a;
                cfg->segs[cfg->seg_count].end = a + 2u;
                cfg->segs[cfg->seg_count].mask = parse_btn_tokens(btns);
                cfg->seg_count++;
            }
            tok = strtok(NULL, ",");
        }
    }
    fclose(f);
    return 1;
}

static uint32_t mask_for_frame(const ScriptCfg *cfg, uint32_t frame) {
    uint32_t m = 0;
    for (int i = 0; i < cfg->seg_count; ++i) {
        if (frame >= cfg->segs[i].start && frame <= cfg->segs[i].end) {
            m |= cfg->segs[i].mask;
        }
    }
    return m;
}

/* Map canonical SNTR input mask (A=Jump, B=Attack) to NGPC SN_IN_* (B=Jump, A=Attack). */
static sn_u8 sntr_to_sn_in(uint32_t m) {
    sn_u8 p = 0;
    if (m & SNTR_BTN_UP)    p |= SN_IN_UP;
    if (m & SNTR_BTN_DOWN)  p |= SN_IN_DOWN;
    if (m & SNTR_BTN_LEFT)  p |= SN_IN_LEFT;
    if (m & SNTR_BTN_RIGHT) p |= SN_IN_RIGHT;
    if (m & SNTR_BTN_A)     p |= SN_IN_B;      /* Jump */
    if (m & SNTR_BTN_B)     p |= SN_IN_A;      /* Attack / Action */
    if (m & SNTR_BTN_START) p |= SN_IN_OPTION;
    return p;
}

static uint32_t pack_move_state(const SnPlayerState *p) {
    uint32_t ms = 0;
    if (p->facing_left)   ms |= MS_FACING_LEFT;
    if (p->in_air)        ms |= MS_IN_AIR;
    if (p->rolling)       ms |= MS_ROLLING;
    if (p->on_platform)   ms |= MS_ON_OBJ;
    if (p->pushing)       ms |= MS_PUSHING;
    if (p->dead_timer > 0) ms |= MS_DEAD;
    if (p->spindashing)   ms |= MS_SPINDASH;
    if (p->crouching)     ms |= MS_CROUCHING;
    if (p->hurt_air)      ms |= MS_HURT_AIR;
    if (p->grinding)      ms |= MS_GRINDING;
    if (p->hanging)       ms |= MS_HANGING;
    if (p->jumping)       ms |= MS_JUMPING;
    return ms;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <input.inputs> <output.pctrace> [frames] [act_id]\n", argv[0]);
        return 1;
    }
    const char *in_path = argv[1];
    const char *out_path = argv[2];

    ScriptCfg cfg;
    if (!parse_inputs_file(in_path, &cfg)) return 1;
    if (argc >= 4 && argv[3][0]) cfg.frames = (uint32_t)atoi(argv[3]);
    if (argc >= 5 && argv[4][0]) cfg.act_id = (uint16_t)atoi(argv[4]);
    if (cfg.act_id >= SN_ACT_COUNT) {
        fprintf(stderr, "[pc_trace] invalid act_id %u (must be 0..%u)\n", cfg.act_id, SN_ACT_COUNT - 1u);
        return 1;
    }

    const SnActDesc *act = sn_act_get((sn_u8)cfg.act_id);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ1 b1;
    SnBossZ2 b2;
    SnBossZ3 b3;
    SnBossZ4 b4;

    memset(&tctx, 0, sizeof(tctx));
    memset(&p, 0, sizeof(p));
    memset(&w, 0, sizeof(w));
    tctx.map = act->coll_map;
    p.control_swap = 0u;
    p.emeralds_mask = 0u;
    sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
    p.water_level = act->water_level;
    sn_entities_init(&w, act);

    if (cfg.has_warp_x) p.qWorldX = SN_Q(cfg.warp_x);
    if (cfg.has_warp_y) p.qWorldY = SN_Q(cfg.warp_y);
    if (cfg.has_warp_x || cfg.has_warp_y) {
        p.cam_x = (sn_s16)((p.qWorldX >> 8) - SN_CAM_ANCHOR_RIGHT);
        p.cam_y = (sn_s16)((p.qWorldY >> 8) - SN_CAM_ANCHOR_Y);
    }
    if (cfg.init_rings > 0) p.ring_count = (sn_u16)cfg.init_rings;

    if (act->zone_id == SN_ZONE_NGHZ) sn_boss_z1_init(&b1, act);
    else if (act->zone_id == SN_ZONE_SBZ) sn_boss_z2_init(&b2, act);
    else if (act->zone_id == SN_ZONE_CPZ) sn_boss_z3_init(&b3, act);
    else if (act->zone_id == SN_ZONE_IMZ) sn_boss_z4_init(&b4, act);

    FILE *out = fopen(out_path, "wb");
    if (!out) {
        fprintf(stderr, "[pc_trace] cannot write %s\n", out_path);
        return 1;
    }

    uint8_t hdr[24];
    memset(hdr, 0, sizeof(hdr));
    memcpy(hdr + 0, "SNTR", 4);
    wr_u16_le(hdr + 4, SNTR_VERSION);
    memcpy(hdr + 6, "PC\0\0", 4);
    wr_u16_le(hdr + 10, cfg.act_id);
    wr_u32_le(hdr + 12, cfg.frames);
    wr_u16_le(hdr + 16, SNTR_MAX_OBJ_SLOTS);
    wr_u16_le(hdr + 18, SNTR_RECORD_SIZE);
    wr_u32_le(hdr + 20, 0u);
    fwrite(hdr, 1, sizeof(hdr), out);

    sn_u8 prev_pad = 0u;
    for (uint32_t frame = 0; frame < cfg.frames; ++frame) {
        uint32_t sntr_mask = mask_for_frame(&cfg, frame);
        sn_u8 pad_held = sntr_to_sn_in(sntr_mask);
        sn_u8 pad_pressed = (sn_u8)(pad_held & (sn_u8)(~prev_pad));
        prev_pad = pad_held;

        sn_entities_begin_frame(&w);
        if (cfg.trigger_hurt_frame >= 0 && (int)frame == cfg.trigger_hurt_frame) {
            sn_entities_hurt_player(&w, &p, (sn_s16)((p.qWorldX >> 8) + 8));
        }

        sn_player_step(&p, &tctx, pad_held, pad_pressed,
                       act->ring_x, act->ring_y, act->ring_count);
        sn_entities_step(&w, &p, &tctx, (sn_u8)(frame & 0xFFu));

        uint8_t boss_hp = 0u;
        uint8_t boss_state = 0u;
        int16_t boss_x = 0;
        int16_t boss_y = 0;
        if (act->has_boss) {
            if (act->zone_id == SN_ZONE_NGHZ) {
                sn_boss_z1_step(&b1, &p, &w, act);
                boss_hp = b1.hp; boss_state = b1.state; boss_x = b1.x; boss_y = b1.y;
            } else if (act->zone_id == SN_ZONE_SBZ) {
                sn_boss_z2_step(&b2, &p, &w, act);
                boss_hp = b2.hp; boss_state = b2.state;
                boss_x = (int16_t)(b2.qx >> 8); boss_y = (int16_t)(b2.qy >> 8);
            } else if (act->zone_id == SN_ZONE_CPZ) {
                sn_boss_z3_step(&b3, &p, &w, act);
                boss_hp = b3.hp; boss_state = b3.state;
                boss_x = (int16_t)(b3.qx >> 8); boss_y = (int16_t)(b3.qy >> 8);
            } else if (act->zone_id == SN_ZONE_IMZ) {
                sn_boss_z4_step(&b4, &p, &w, act);
                boss_hp = b4.hp; boss_state = b4.state;
                boss_x = (int16_t)(b4.qx >> 8); boss_y = (int16_t)(b4.qy >> 8);
            }
        }

        uint16_t active_objs = 0u;
        uint16_t slot_kind[SNTR_MAX_OBJ_SLOTS] = {0};
        int16_t slot_x[SNTR_MAX_OBJ_SLOTS] = {0};
        int16_t slot_y[SNTR_MAX_OBJ_SLOTS] = {0};
        uint16_t slot_flags[SNTR_MAX_OBJ_SLOTS] = {0};

        for (unsigned i = 0; i < SN_MAX_ACTIVE_ENEMIES; ++i) {
            if (w.enemies[i].active) {
                if (active_objs < SNTR_MAX_OBJ_SLOTS) {
                    slot_kind[active_objs] = (uint16_t)(0x0100u | w.enemies[i].type);
                    slot_x[active_objs] = w.enemies[i].x;
                    slot_y[active_objs] = w.enemies[i].y;
                    slot_flags[active_objs] = w.enemies[i].state;
                }
                active_objs++;
            }
        }
        for (unsigned i = 0; i < SN_MAX_SCATTER_RINGS; ++i) {
            if (w.scatter[i].active) {
                if (active_objs < SNTR_MAX_OBJ_SLOTS) {
                    slot_kind[active_objs] = 0x0200u;
                    slot_x[active_objs] = (int16_t)(w.scatter[i].qx >> 8);
                    slot_y[active_objs] = (int16_t)(w.scatter[i].qy >> 8);
                    slot_flags[active_objs] = w.scatter[i].timer;
                }
                active_objs++;
            }
        }

        uint8_t rec[SNTR_RECORD_SIZE];
        memset(rec, 0, sizeof(rec));
        uint32_t timer_val = (uint32_t)p.timer_secs * 60u + (uint32_t)p.timer_sub;

        wr_u32_le(rec + 0,  frame);
        wr_u32_le(rec + 4,  sntr_mask);
        wr_i32_le(rec + 8,  p.qWorldX);
        wr_i32_le(rec + 12, p.qWorldY);
        wr_i16_le(rec + 16, p.qSpeedAirX);
        wr_i16_le(rec + 18, p.qSpeedAirY);
        wr_i16_le(rec + 20, p.qSpeedGround);
        rec[22] = p.layer;
        rec[23] = p.rotation;
        wr_u32_le(rec + 24, pack_move_state(&p));
        wr_i16_le(rec + 28, p.cam_x);
        wr_i16_le(rec + 30, p.cam_y);
        wr_u16_le(rec + 32, p.ring_count);
        wr_u32_le(rec + 34, timer_val);
        wr_u16_le(rec + 38, active_objs);
        rec[40] = boss_hp;
        rec[41] = boss_state;
        wr_i16_le(rec + 42, boss_x);
        wr_i16_le(rec + 44, boss_y);

        size_t off = 46;
        for (unsigned s = 0; s < SNTR_MAX_OBJ_SLOTS; ++s) {
            wr_u16_le(rec + off + 0, slot_kind[s]);
            wr_i16_le(rec + off + 2, slot_x[s]);
            wr_i16_le(rec + off + 4, slot_y[s]);
            wr_u16_le(rec + off + 6, slot_flags[s]);
            off += 8;
        }
        /* pad 2 bytes at offset 110..111 already zeroed */
        uint64_t h = fnv1a_64(rec, SNTR_HASH_OFFSET);
        wr_u64_le(rec + SNTR_HASH_OFFSET, h);

        if (fwrite(rec, 1, sizeof(rec), out) != sizeof(rec)) {
            fprintf(stderr, "[pc_trace] write error on frame %u\n", frame);
            fclose(out);
            return 1;
        }
    }

    fclose(out);
    printf("[pc_trace] wrote %u frames (act=%u) to %s\n", cfg.frames, cfg.act_id, out_path);
    return 0;
}
