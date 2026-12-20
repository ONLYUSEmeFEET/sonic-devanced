#include <stdio.h>
#include "sn_act.h"
#include "sn_player.h"
#include "sn_entities.h"

void sn_sfx_init(void) {}
void sn_sfx_play(sn_u8 id) { (void)id; }
void sn_sfx_update(void) {}
void sn_sfx_mute(void) {}
void sn_bgm_play(sn_u8 id) { (void)id; }
void sn_bgm_stop(void) {}
void sn_bgm_pause(sn_u8 p) { (void)p; }

int main(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_CPZ_1);
    SnTerrainCtx tctx = { act->coll_map };
    SnPlayerState p = {0};
    SnEntityWorld w = {0};
    int hill_flips = 0, wall_frames = 0;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
    sn_entities_init(&w, act);
    for (int f = 0; f < 520; ++f) {
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        sn_u8 hf = 0, vf = 0;
        if (!p.in_air && !p.rolling && p.ground_mode == 3u && p.rotation >= 0xA0u && p.rotation <= 0xD0u) {
            hf = 0u; vf = (p.qSpeedGround < 0) ? 1u : 0u;
        } else if (!p.in_air && !p.rolling && p.ground_mode == 1u && p.rotation >= 0x30u && p.rotation < 0x60u) {
            hf = 1u; vf = (p.qSpeedGround >= 0) ? 1u : 0u;
        } else if (!p.in_air && !p.rolling && p.ground_mode == 2u) {
            hf = p.facing_left ? 1u : 0u; vf = 1u;
        } else {
            hf = p.facing_left ? 0u : 1u; vf = 0u;
        }
        int x = (int)(p.qWorldX >> 8);
        if (x >= 180 && x <= 900) {
            if (vf != 0u || hf != 1u || (p.anim_frame >= SN_FRAME_WALL_RUN0 && p.anim_frame <= SN_FRAME_WALL_RUN0 + 3u)) {
                printf("HILL FLIP f=%d x=%d gm=%u rot=0x%02X frm=%u hf=%u vf=%u\n", f, x, p.ground_mode, p.rotation, p.anim_frame, hf, vf);
                hill_flips++;
            }
        }
        if (f >= 335 && f < 360) {
            printf("f=%d x=%d y=%d gm=%u rot=0x%02X frm=%u\n", f, x, (int)(p.qWorldY >> 8), p.ground_mode, p.rotation, p.anim_frame);
        }
        if (x >= 1365 && p.anim_frame >= SN_FRAME_WALL_RUN0 && p.anim_frame <= SN_FRAME_WALL_RUN0 + 3u) {
            wall_frames++;
        }
    }
    printf("CPZ1 HILL CHECK: hill_flips=%d (exp 0) | vertical_quarterpipe_wall_frames=%d (exp >0)\n", hill_flips, wall_frames);
    return (hill_flips == 0 && wall_frames > 0) ? 0 : 1;
}
