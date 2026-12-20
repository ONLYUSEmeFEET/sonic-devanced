#include "oracle.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint64_t sn_fnv1a_init(void) {
    return 14695981039346656037ull;
}

uint64_t sn_fnv1a_update(uint64_t h, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; ++i) {
        h ^= (uint64_t)p[i];
        h *= 1099511628211ull;
    }
    return h;
}

void sn_oracle_init(SnOracle *o, uint32_t rng_seed) {
    memset(o, 0, sizeof(*o));
    o->rng_seed = rng_seed;
}

void sn_oracle_destroy(SnOracle *o) {
    free(o->frames);
    o->frames = NULL;
    o->frame_count = 0;
    o->frame_cap = 0;
}

bool sn_oracle_start_record(SnOracle *o, const char *path) {
    o->recording = true;
    o->replaying = false;
    snprintf(o->record_path, sizeof(o->record_path), "%s", path);
    return true;
}

void sn_oracle_set_periodic(SnOracle *o, uint32_t delay_us, uint32_t interval_us) {
    o->has_periodic = true;
    o->periodic_delay_us = delay_us;
    o->periodic_interval_us = interval_us;
}

bool sn_oracle_load_replay(SnOracle *o, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "[oracle] cannot open replay %s\n", path);
        return false;
    }
    SnRecHeader hdr;
    if (fread(&hdr, sizeof(hdr), 1, f) != 1 || hdr.magic != SNREC_MAGIC || hdr.version != SNREC_VERSION) {
        fprintf(stderr, "[oracle] invalid .snrec header in %s\n", path);
        fclose(f);
        return false;
    }
    if (hdr.flags & SNREC_FLAG_HAS_PERIODIC) {
        uint32_t ext[2] = {0, 0};
        if (fread(ext, sizeof(ext), 1, f) != 1) {
            fprintf(stderr, "[oracle] truncated periodic metadata in %s\n", path);
            fclose(f);
            return false;
        }
        o->has_periodic = true;
        o->periodic_delay_us = ext[0];
        o->periodic_interval_us = ext[1];
    } else {
        o->has_periodic = false;
        o->periodic_delay_us = 0;
        o->periodic_interval_us = 0;
    }
    o->frames = (SnRecFrame *)calloc(hdr.frame_count ? hdr.frame_count : 1u, sizeof(SnRecFrame));
    if (!o->frames) { fclose(f); return false; }
    if (hdr.frame_count > 0 && fread(o->frames, sizeof(SnRecFrame), hdr.frame_count, f) != hdr.frame_count) {
        fprintf(stderr, "[oracle] truncated .snrec file %s\n", path);
        fclose(f);
        return false;
    }
    fclose(f);
    o->replaying = true;
    o->recording = false;
    o->rng_seed = hdr.rng_seed;
    o->frame_count = hdr.frame_count;
    o->frame_cap = hdr.frame_count;
    o->replay_mismatches_sim = 0;
    o->replay_mismatches_fb = 0;
    return true;
}

bool sn_oracle_save_record(const SnOracle *o) {
    if (!o->recording || !o->record_path[0]) return true;
    FILE *f = fopen(o->record_path, "wb");
    if (!f) {
        fprintf(stderr, "[oracle] failed to write %s\n", o->record_path);
        return false;
    }
    SnRecHeader hdr;
    hdr.magic = SNREC_MAGIC;
    hdr.version = SNREC_VERSION;
    hdr.flags = o->has_periodic ? SNREC_FLAG_HAS_PERIODIC : 0u;
    hdr.rng_seed = o->rng_seed;
    hdr.frame_count = o->frame_count;
    hdr.reserved = 0;
    if (fwrite(&hdr, sizeof(hdr), 1, f) != 1) {
        fprintf(stderr, "[oracle] failed writing header to %s\n", o->record_path);
        fclose(f);
        return false;
    }
    if (o->has_periodic) {
        uint32_t ext[2] = { o->periodic_delay_us, o->periodic_interval_us };
        if (fwrite(ext, sizeof(ext), 1, f) != 1) {
            fprintf(stderr, "[oracle] failed writing periodic metadata to %s\n", o->record_path);
            fclose(f);
            return false;
        }
    }
    if (o->frame_count > 0 && fwrite(o->frames, sizeof(SnRecFrame), o->frame_count, f) != o->frame_count) {
        fprintf(stderr, "[oracle] failed writing frames to %s\n", o->record_path);
        fclose(f);
        return false;
    }
    fclose(f);
    if (o->has_periodic) {
        printf("[oracle] saved %u frames to %s (periodic_delay_us=%u, periodic_interval_us=%u)\n",
               o->frame_count, o->record_path, o->periodic_delay_us, o->periodic_interval_us);
    } else {
        printf("[oracle] saved %u frames to %s\n", o->frame_count, o->record_path);
    }
    return true;
}

uint32_t sn_oracle_replay_buttons(const SnOracle *o, uint32_t frame_idx) {
    if (!o->replaying || frame_idx >= o->frame_count) return 0u;
    return o->frames[frame_idx].buttons;
}

void sn_oracle_commit_frame(SnOracle *o, uint32_t frame_idx, uint32_t buttons,
                            uint64_t sim_hash, uint64_t fb_hash) {
    if (o->replaying) {
        if (frame_idx < o->frame_count) {
            const SnRecFrame *exp = &o->frames[frame_idx];
            if (exp->sim_hash != sim_hash) {
                if (o->replay_mismatches_sim < 10) {
                    fprintf(stderr, "[oracle] SIM MISMATCH frame %u: expected 0x%016llX got 0x%016llX\n",
                            frame_idx, (unsigned long long)exp->sim_hash, (unsigned long long)sim_hash);
                }
                o->replay_mismatches_sim++;
            }
            if (exp->fb_hash != fb_hash) {
                if (o->replay_mismatches_fb < 10) {
                    fprintf(stderr, "[oracle] FB  MISMATCH frame %u: expected 0x%016llX got 0x%016llX\n",
                            frame_idx, (unsigned long long)exp->fb_hash, (unsigned long long)fb_hash);
                }
                o->replay_mismatches_fb++;
            }
        }
        return;
    }
    if (!o->recording) return;
    if (o->frame_count >= o->frame_cap) {
        uint32_t ncap = o->frame_cap ? o->frame_cap * 2u : 1024u;
        SnRecFrame *nf = (SnRecFrame *)realloc(o->frames, ncap * sizeof(SnRecFrame));
        if (!nf) return;
        o->frames = nf;
        o->frame_cap = ncap;
    }
    o->frames[o->frame_count].frame_index = frame_idx;
    o->frames[o->frame_count].buttons = buttons;
    o->frames[o->frame_count].sim_hash = sim_hash;
    o->frames[o->frame_count].fb_hash = fb_hash;
    o->frame_count++;
}

/* ============================================================================
 * Minimal Uncompressed PNG Writer (stored zlib blocks, zero dependencies)
 * ========================================================================== */

static uint32_t crc32_ieee(const uint8_t *buf, size_t len) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        c ^= buf[i];
        for (int b = 0; b < 8; ++b) {
            c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
    }
    return ~c;
}

static void wr32be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)(v);
}

static bool write_png_chunk(FILE *f, const char tag[4], const uint8_t *data, size_t len) {
    uint8_t hdr[8];
    wr32be(hdr, (uint32_t)len);
    memcpy(hdr + 4, tag, 4);
    uint8_t *crcbuf = (uint8_t *)malloc(4 + len);
    if (!crcbuf) return false;
    memcpy(crcbuf, tag, 4);
    if (len) memcpy(crcbuf + 4, data, len);
    uint32_t crc = crc32_ieee(crcbuf, 4 + len);
    free(crcbuf);
    uint8_t crcbe[4];
    wr32be(crcbe, crc);
    fwrite(hdr, 1, 8, f);
    if (len) fwrite(data, 1, len, f);
    fwrite(crcbe, 1, 4, f);
    return true;
}

bool sn_write_png_rgb24(const char *path, int width, int height, const uint8_t *rgb24) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;

    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    fwrite(sig, 1, 8, f);

    uint8_t ihdr[13];
    wr32be(ihdr + 0, (uint32_t)width);
    wr32be(ihdr + 4, (uint32_t)height);
    ihdr[8] = 8;  /* bit depth */
    ihdr[9] = 2;  /* RGB */
    ihdr[10] = 0; /* deflate */
    ihdr[11] = 0; /* filter */
    ihdr[12] = 0; /* no interlace */
    write_png_chunk(f, "IHDR", ihdr, 13);

    size_t row_bytes = (size_t)width * 3u;
    size_t raw_len = (row_bytes + 1u) * (size_t)height;
    uint8_t *raw = (uint8_t *)malloc(raw_len);
    if (!raw) { fclose(f); return false; }

    uint32_t s1 = 1, s2 = 0;
    for (int y = 0; y < height; ++y) {
        uint8_t *dst = raw + (size_t)y * (row_bytes + 1u);
        dst[0] = 0; /* filter type None */
        memcpy(dst + 1, rgb24 + (size_t)y * row_bytes, row_bytes);
        for (size_t i = 0; i < row_bytes + 1u; ++i) {
            s1 = (s1 + dst[i]) % 65521u;
            s2 = (s2 + s1) % 65521u;
        }
    }
    uint32_t adler = (s2 << 16) | s1;

    /* Wrap raw bytes in zlib stream of stored (non-compressed) deflate blocks */
    size_t max_blocks = (raw_len / 65535u) + 1u;
    size_t zcap = 2u + raw_len + max_blocks * 5u + 4u;
    uint8_t *zbuf = (uint8_t *)malloc(zcap);
    if (!zbuf) { free(raw); fclose(f); return false; }

    size_t zp = 0;
    zbuf[zp++] = 0x78; /* CMF */
    zbuf[zp++] = 0x01; /* FLG */
    size_t pos = 0;
    while (pos < raw_len) {
        size_t chunk = raw_len - pos;
        if (chunk > 65535u) chunk = 65535u;
        bool last = (pos + chunk == raw_len);
        zbuf[zp++] = last ? 0x01u : 0x00u;
        uint16_t len16 = (uint16_t)chunk;
        uint16_t nlen16 = (uint16_t)(~len16);
        zbuf[zp++] = (uint8_t)(len16 & 0xFFu);
        zbuf[zp++] = (uint8_t)(len16 >> 8);
        zbuf[zp++] = (uint8_t)(nlen16 & 0xFFu);
        zbuf[zp++] = (uint8_t)(nlen16 >> 8);
        memcpy(zbuf + zp, raw + pos, chunk);
        zp += chunk;
        pos += chunk;
    }
    wr32be(zbuf + zp, adler);
    zp += 4;

    write_png_chunk(f, "IDAT", zbuf, zp);
    write_png_chunk(f, "IEND", NULL, 0);

    free(zbuf);
    free(raw);
    fclose(f);
    return true;
}
