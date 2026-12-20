#ifndef SN_ORACLE_H
#define SN_ORACLE_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SNREC_MAGIC             0x524E5331u /* "1SNR" */
#define SNREC_VERSION           1u
#define SNREC_FLAG_HAS_PERIODIC (1u << 0)

/* Standardized input bitmask for deterministic .snrec recordings */
#define SN_BTN_A       (1u << 0)  /* N-Gage '5' / Jump */
#define SN_BTN_B       (1u << 1)  /* N-Gage '7' / Action */
#define SN_BTN_SELECT  (1u << 2)  /* N-Gage Right Softkey (0xA5) / Select */
#define SN_BTN_START   (1u << 3)  /* N-Gage Left Softkey (0xA4) / Start */
#define SN_BTN_RIGHT   (1u << 4)
#define SN_BTN_LEFT    (1u << 5)
#define SN_BTN_UP      (1u << 6)
#define SN_BTN_DOWN    (1u << 7)
#define SN_BTN_R       (1u << 8)  /* N-Gage '3' */
#define SN_BTN_L       (1u << 9)  /* N-Gage '1' */
#define SN_BTN_MODE    (1u << 10) /* N-Gage '#' (0x7F) / LetterBox-Zoom toggle */
#define SN_BTN_MUTE    (1u << 11) /* N-Gage '0' (0x30) / Volume mute toggle */

typedef struct SnRecHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t flags;
    uint32_t rng_seed;
    uint32_t frame_count;
    uint32_t reserved;
} SnRecHeader;

typedef struct SnRecFrame {
    uint32_t frame_index;
    uint32_t buttons;
    uint64_t sim_hash;
    uint64_t fb_hash;
} SnRecFrame;

typedef struct SnOracle {
    bool        recording;
    bool        replaying;
    uint32_t    rng_seed;
    SnRecFrame *frames;
    uint32_t    frame_count;
    uint32_t    frame_cap;
    uint32_t    replay_mismatches_sim;
    uint32_t    replay_mismatches_fb;
    bool        has_periodic;
    uint32_t    periodic_delay_us;
    uint32_t    periodic_interval_us;
    char        record_path[512];
} SnOracle;

/* 64-bit FNV-1a hash helpers */
uint64_t sn_fnv1a_init(void);
uint64_t sn_fnv1a_update(uint64_t h, const void *data, size_t len);

/* Record / Replay lifecycle */
void sn_oracle_init(SnOracle *o, uint32_t rng_seed);
void sn_oracle_destroy(SnOracle *o);
bool sn_oracle_start_record(SnOracle *o, const char *path);
void sn_oracle_set_periodic(SnOracle *o, uint32_t delay_us, uint32_t interval_us);
bool sn_oracle_load_replay(SnOracle *o, const char *path);
bool sn_oracle_save_record(const SnOracle *o);

/* Per-frame record / verify */
uint32_t sn_oracle_replay_buttons(const SnOracle *o, uint32_t frame_idx);
void sn_oracle_commit_frame(SnOracle *o, uint32_t frame_idx, uint32_t buttons,
                            uint64_t sim_hash, uint64_t fb_hash);

/* Zero-dependency PNG screenshot writer (RGB888 top-to-bottom) */
bool sn_write_png_rgb24(const char *path, int width, int height, const uint8_t *rgb24);

#ifdef __cplusplus
}
#endif

#endif /* SN_ORACLE_H */
