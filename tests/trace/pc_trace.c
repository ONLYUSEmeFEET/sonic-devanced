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
#include "sn_boss_z5.h"
#include "sn_boss_z6.h"
#include "sn_boss_z7.h"
#include "sn_boss_xtra.h"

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

/* Canonical SA1 MOVESTATE bit positions (sa2-main/include/constants/sa1/move_states.h) */
#define MS_FACING_LEFT   0x00000001u /* MOVESTATE_FACING_LEFT */
#define MS_IN_AIR        0x00000002u /* MOVESTATE_IN_AIR */
#define MS_SPIN_ATTACK   0x00000004u /* MOVESTATE_SPIN_ATTACK */
#define MS_ON_OBJ        0x00000008u /* MOVESTATE_STOOD_ON_OBJ */
#define MS_PUSHING       0x00000020u /* MOVESTATE_20 */
#define MS_IN_WATER      0x00000040u /* MOVESTATE_IN_WATER */
#define MS_DEAD          0x00000080u /* MOVESTATE_DEAD */
#define MS_SPINDASH      0x00000400u /* MOVESTATE_SPINDASH */
#define MS_IA_OVERRIDE   0x00400000u /* MOVESTATE_IA_OVERRIDE */
#define MS_GOAL_REACHED  0x08000000u /* MOVESTATE_GOAL_REACHED */
#define MS_SOME_ATTACK   0x20000000u /* MOVESTATE_SOME_ATTACK */
#define MS_IN_SCRIPTED   0x40000000u /* MOVESTATE_IN_SCRIPTED */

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
    uint8_t  char_id;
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
            if ((kv = strstr(s, "char=")) != NULL) cfg->char_id = (uint8_t)atoi(kv + 5);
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
    if (p->facing_left)     ms |= MS_FACING_LEFT;
    if (p->in_air)          ms |= MS_IN_AIR;
    if (p->rolling)         ms |= MS_SPIN_ATTACK;
    if (p->on_platform)     ms |= MS_ON_OBJ;
    if (p->pushing)         ms |= MS_PUSHING;
    if (p->underwater)      ms |= MS_IN_WATER;
    if (p->dead_timer > 0)  ms |= MS_DEAD;
    if (p->spindashing)     ms |= MS_SPINDASH;
    if (p->ia_override)     ms |= MS_IA_OVERRIDE;
    if (p->act_cleared)     ms |= MS_GOAL_REACHED;
    if (p->attack_kind != SN_ATK_NONE && p->attack_kind != SN_ATK_INSTASHIELD &&
        p->attack_kind != SN_ATK_TAILS_SWIPE && p->attack_kind < SN_ATK_AMY_HAMMER1) ms |= MS_SOME_ATTACK;
    if (p->hanging)         ms |= MS_IN_SCRIPTED;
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
    SnBossZ5 b5;
    SnBossZ6 b6;
    SnBossZ7 b7;
    SnBossXtra bx;

    memset(&tctx, 0, sizeof(tctx));
    memset(&p, 0, sizeof(p));
    memset(&w, 0, sizeof(w));
    tctx.map = act->coll_map;
    p.control_swap = 0u;
    p.active_char = (sn_u8)cfg.char_id;
    p.emeralds_mask = 0u;
    sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
    p.water_level = act->water_level;
    sn_entities_init(&w, act);

    if (cfg.has_warp_x) p.qWorldX = SN_Q(cfg.warp_x);
    if (cfg.has_warp_y) p.qWorldY = SN_Q(cfg.warp_y);
    if (cfg.has_warp_x || cfg.has_warp_y) {
        p.qSpeedAirX = 0;
        p.qSpeedAirY = 0;
        p.qSpeedGround = 0;
        sn_camera_init(&p.cam, tctx.map, (sn_s16)(p.qWorldX >> 8), (sn_s16)(p.qWorldY >> 8), 14);
        p.cam_x = p.cam.x;
        p.cam_y = p.cam.y;
    }
    if (cfg.init_rings > 0) p.ring_count = (sn_u16)cfg.init_rings;

    if (act->zone_id == SN_ZONE_NGHZ) sn_boss_z1_init(&b1, act);
    else if (act->zone_id == SN_ZONE_SBZ) sn_boss_z2_init(&b2, act);
    else if (act->zone_id == SN_ZONE_CPZ) sn_boss_z3_init(&b3, act);
    else if (act->zone_id == SN_ZONE_IMZ) sn_boss_z4_init(&b4, act);
    else if (act->zone_id == SN_ZONE_AIZ) sn_boss_z5_init(&b5, act);
    else if (act->zone_id == SN_ZONE_Z6) sn_boss_z6_init(&b6, act);
    else if (act->act_index == SN_ACT_Z7_1) sn_boss_z7_init(&b7, act);
    else if (act->act_index == SN_ACT_Z7_2) {
        sn_boss_xtra_init(&bx, &p, act);
        if (cfg.init_rings > 0) p.ring_count = (sn_u16)cfg.init_rings;
    }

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

        uint8_t boss_hp = 0u;
        uint8_t boss_state = 0u;
        int16_t boss_x = 0;
        int16_t boss_y = 0;

        if (act->act_index == SN_ACT_Z7_2) {
            sn_entities_begin_frame(&w);
            sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, pad_held, pad_pressed);
            boss_hp = bx.hp;
            boss_state = bx.state;
            boss_x = (int16_t)(bx.qx >> 8);
            boss_y = (int16_t)(bx.base_y + (bx.qy >> 8));
        } else {
            sn_entities_begin_frame(&w);
            if (cfg.trigger_hurt_frame >= 0 && (int)frame == cfg.trigger_hurt_frame) {
                sn_entities_hurt_player(&w, &p, (sn_s16)((p.qWorldX >> 8) + 8));
            }

            /* SA1 task priority: camera (0xF00) -> rings/entities/boss (0x2000/0x2001) -> player (0x3000) */
            sn_player_update_camera(&p, tctx.map);
            sn_player_collect_rings(&p, act->ring_x, act->ring_y, act->ring_count);
            sn_entities_step(&w, &p, &tctx, (sn_u8)(frame & 0xFFu));

            if (act->has_boss) {
                if (act->zone_id == SN_ZONE_NGHZ) {
                    sn_boss_z1_step(&b1, &p, &w, act);
                    if (b1.state != SN_BOSS_IDLE && b1.state != SN_BOSS_DONE) {
                        boss_hp = b1.hp; boss_state = b1.state; boss_x = b1.x; boss_y = b1.y;
                    }
                } else if (act->zone_id == SN_ZONE_SBZ) {
                    sn_boss_z2_step(&b2, &p, &w, act);
                    if (b2.state != SN_B2_IDLE && b2.state != SN_B2_DONE) {
                        boss_hp = b2.hp; boss_state = b2.state;
                        boss_x = (int16_t)(b2.qx >> 8); boss_y = (int16_t)(b2.qy >> 8);
                    }
                } else if (act->zone_id == SN_ZONE_CPZ) {
                    sn_boss_z3_step(&b3, &p, &w, act);
                    if (b3.state != SN_B3_IDLE && b3.state != SN_B3_DONE) {
                        boss_hp = b3.hp; boss_state = b3.state;
                        boss_x = (int16_t)(b3.qx >> 8); boss_y = (int16_t)(b3.qy >> 8);
                    }
                } else if (act->zone_id == SN_ZONE_IMZ) {
                    sn_boss_z4_step(&b4, &p, &w, act);
                    if (b4.state != SN_B4_IDLE && b4.state != SN_B4_DONE) {
                        boss_hp = b4.hp; boss_state = b4.state;
                        boss_x = (int16_t)(b4.qx >> 8); boss_y = (int16_t)(b4.qy >> 8);
                    }
                } else if (act->zone_id == SN_ZONE_AIZ) {
                    sn_boss_z5_step(&b5, &p, &w, act);
                    if (b5.state != SN_B5_IDLE && b5.state <= SN_B5_EGGMOBILE_3) {
                        boss_hp = b5.hp;
                        boss_state = b5.state;
                        boss_x = (int16_t)(act->boss_spawn_x + (b5.qx >> 8));
                        boss_y = (int16_t)((act->boss_floor_y + 14) + (b5.qy >> 8));
                    }
                } else if (act->zone_id == SN_ZONE_Z6) {
                    sn_boss_z6_step(&b6, &p, &w, act);
                    if (b6.state >= SN_B6_INIT && b6.state <= SN_B6_OUTRO) {
                        boss_hp = (b6.hits < SN_BOSS_Z6_MAX_HP) ? (uint8_t)(SN_BOSS_Z6_MAX_HP - b6.hits) : 0u;
                        boss_state = (uint8_t)((b6.state << 4) | (b6.sub & 0x0Fu));
                        if (b6.state == SN_B6_INIT || b6.state == SN_B6_COMBAT) {
                            boss_x = (int16_t)(act->boss_spawn_x + (b6.qx >> 8) + b6.rel_x);
                            boss_y = (int16_t)(1920 + (b6.qy >> 8) + b6.rel_y);
                        } else if (b6.state == SN_B6_DEFEAT_FALL || b6.state == SN_B6_DEFEAT_WAIT) {
                            boss_x = (int16_t)(act->boss_spawn_x + (b6.qx >> 8));
                            boss_y = (int16_t)(1920 + (b6.qy >> 8));
                        } else {
                            boss_x = (int16_t)(b6.outro_ox + (b6.qx >> 8));
                            boss_y = (int16_t)(b6.outro_oy + (b6.qy >> 8));
                        }
                    }
                } else if (act->act_index == SN_ACT_Z7_1) {
                    sn_boss_z7_step(&b7, &p, &w, act, &tctx);
                    if (b7.active_boss != SN_BZ7_NONE) {
                        uint8_t max_hp = (b7.active_boss == SN_BZ7_X3) ? 8u : 4u;
                        int16_t ox = (b7.active_boss == SN_BZ7_X1) ? 864 : ((b7.active_boss == SN_BZ7_X2) ? 1632 : 2504);
                        int16_t oy = (b7.active_boss == SN_BZ7_X1) ? 624 : ((b7.active_boss == SN_BZ7_X2) ? 688 : 280);
                        boss_hp = (b7.hits < max_hp) ? (uint8_t)(max_hp - b7.hits) : 0u;
                        boss_x = (int16_t)(ox + (b7.qx >> 8));
                        boss_y = (int16_t)(oy + (b7.qy >> 8));
                        if (b7.active_boss == SN_BZ7_X1) {
                            boss_state = (uint8_t)(0x40u | (b7.state << 4) | (b7.sub & 0x0Fu));
                        } else if (b7.active_boss == SN_BZ7_X2) {
                            boss_state = (uint8_t)(0x80u | (b7.state << 4) | (b7.sub & 0x0Fu));
                        } else {
                            if (b7.state == SN_BZ7_COMBAT) {
                                boss_state = (uint8_t)(0xD0u + ((b7.sub >> 4) * 6u) + (b7.sub & 0x07u));
                            } else if (b7.state == SN_BZ7_DEFEAT) {
                                boss_state = (uint8_t)(0xC8u + (b7.sub & 0x03u));
                            } else {
                                boss_state = (uint8_t)(0xC0u + (b7.state << 2) + (b7.sub & 0x03u));
                            }
                        }
                    } else {
                        boss_state = p.boss_index;
                    }
                }
            } else if (!act->has_boss) {
                /* Non-boss Act 1 stages record gBossIndex (checkpoint progress) in trace boss_state */
                boss_state = p.boss_index;
            }

            sn_player_step_after_cam(&p, &tctx, pad_held, pad_pressed,
                                     (const sn_u16 *)0, (const sn_u16 *)0, 0u);
            sn_entities_step_post_player(&w, &p);
        }

        uint16_t active_objs = 0u;
        uint16_t slot_kind[SNTR_MAX_OBJ_SLOTS] = {0};
        int16_t slot_x[SNTR_MAX_OBJ_SLOTS] = {0};
        int16_t slot_y[SNTR_MAX_OBJ_SLOTS] = {0};
        uint16_t slot_flags[SNTR_MAX_OBJ_SLOTS] = {0};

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
        if ((p.stage_flags & SN_STG_TIMER_REVERSED) != 0u) {
            /* Mirror run_trace.py ct - ct0 (ct0=2 warmup frames in GBA _enter_act(10)) */
            timer_val = (timer_val >= 2u) ? (timer_val - 2u) : 0u;
        }
        if (!act->has_boss) {
            boss_state = p.boss_index;
        }

        wr_u32_le(rec + 0,  frame);
        wr_u32_le(rec + 4,  sntr_mask);
        wr_i32_le(rec + 8,  p.qWorldX);
        wr_i32_le(rec + 12, p.qWorldY);
        wr_i16_le(rec + 16, p.qSpeedAirX);
        wr_i16_le(rec + 18, p.qSpeedAirY);
        wr_i16_le(rec + 20, p.qSpeedGround);
        rec[22] = p.layer;
        rec[23] = p.rotation;
        uint32_t ms_packed = pack_move_state(&p);
        if (act->act_index == SN_ACT_Z7_2 && bx.captured) {
            /* SA1 player_super_sonic.c:1517 reuses MOVESTATE_GOAL_REACHED for capsule capture */
            ms_packed |= MS_GOAL_REACHED;
        }
        wr_u32_le(rec + 24, ms_packed);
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
