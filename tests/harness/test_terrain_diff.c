#include <stdio.h>
#include <stdlib.h>
#include "sn_act.h"

#define sn_fast_div12_q old_sn_fast_div12_q
#define sn_div_cached old_sn_div_cached
#define sn_div12_caches_clear old_sn_div12_caches_clear
#define sn_coll_get_tile old_sn_coll_get_tile
#define sn_coll_height_x old_sn_coll_height_x
#define sn_coll_height_y old_sn_coll_height_y
#define sn_coll_height_x_rot old_sn_coll_height_x_rot
#define sn_coll_height_y_rot old_sn_coll_height_y_rot
#define sn_coll_probe_1tile old_sn_coll_probe_1tile
#define sn_coll_probe_1tile_rot old_sn_coll_probe_1tile_rot
#define sn_coll_raycast_3tile_rot old_sn_coll_raycast_3tile_rot
#define sn_player_sensor_left old_sn_player_sensor_left
#define sn_player_sensor_right old_sn_player_sensor_right
#define sn_player_sensor_ceil old_sn_player_sensor_ceil
#define sn_player_sensor_floor old_sn_player_sensor_floor
#define sn_player_probe_left old_sn_player_probe_left
#define sn_player_probe_right old_sn_player_probe_right
#define sn_player_probe_ceil old_sn_player_probe_ceil
#define sn_player_probe_floor old_sn_player_probe_floor
#define sn_player_probe_up_grav old_sn_player_probe_up_grav
#define sn_player_probe_down_grav old_sn_player_probe_down_grav
#include "tests/reference/old_terrain.c"
#undef sn_fast_div12_q
#undef sn_div_cached
#undef sn_div12_caches_clear
#undef sn_coll_get_tile
#undef sn_coll_height_x
#undef sn_coll_height_y
#undef sn_coll_height_x_rot
#undef sn_coll_height_y_rot
#undef sn_coll_probe_1tile
#undef sn_coll_probe_1tile_rot
#undef sn_coll_raycast_3tile_rot
#undef sn_player_sensor_left
#undef sn_player_sensor_right
#undef sn_player_sensor_ceil
#undef sn_player_sensor_floor
#undef sn_player_probe_left
#undef sn_player_probe_right
#undef sn_player_probe_ceil
#undef sn_player_probe_floor
#undef sn_player_probe_up_grav
#undef sn_player_probe_down_grav

int main(void) {
    int diffs = 0, checks = 0;
    for (sn_u8 a = 0; a < SN_ACT_COUNT; ++a) {
        const SnActDesc *act = sn_act_get(a);
        SnTerrainCtx t_old = { act->coll_map }, t_new = { act->coll_map };
        old_sn_div12_caches_clear(&t_old);
        sn_div12_caches_clear(&t_new);
        int pw = act->coll_map->px_width, ph = act->coll_map->px_height;
        for (int x = -8; x < pw + 8; x += 67) {
            for (int y = -8; y < ph + 8; y += 53) {
                for (sn_u32 f = 0; f < 4; ++f) {
                    sn_u32 fl = (f & 1u) | ((f & 2u) ? 0x80u : 0u);
                    sn_u8 ro = 0xAA, rn = 0xAA;
                    sn_s32 ho = old_sn_coll_height_y_rot(&t_old, y, x, fl, &ro);
                    sn_s32 hn = sn_coll_height_y_rot(&t_new, y, x, fl, &rn);
                    if (ho != hn || ro != rn) { if (diffs < 10) printf("HYR diff act=%u (%d,%d) fl=%u: old=(%d,%u) new=(%d,%u)\n", a, x, y, fl, ho, ro, hn, rn); diffs++; }
                    ro = 0x55; rn = 0x55;
                    ho = old_sn_coll_height_x_rot(&t_old, x, y, fl, &ro);
                    hn = sn_coll_height_x_rot(&t_new, x, y, fl, &rn);
                    if (ho != hn || ro != rn) { if (diffs < 10) printf("HXR diff act=%u (%d,%d) fl=%u: old=(%d,%u) new=(%d,%u)\n", a, x, y, fl, ho, ro, hn, rn); diffs++; }
                    SnPlayerProbeBox box = { SN_Q(x), SN_Q(y), (f & 2u) ? -0x200 : 0x200, 6, 14, (sn_u8)(f & 1u) };
                    sn_s32 oo = 0, on = 0; ro = 0; rn = 0;
                    sn_s32 do1 = old_sn_player_probe_floor(&t_old, &box, 0, &ro, &oo);
                    sn_s32 dn1 = sn_player_probe_floor(&t_new, &box, 0, &rn, &on);
                    if (do1 != dn1 || ro != rn || oo != on || t_old.last_rot_valid != t_new.last_rot_valid) { if (diffs < 10) printf("FLR diff act=%u (%d,%d) fl=%u: old=(%d,%u,%d,%u) new=(%d,%u,%d,%u)\n", a, x, y, fl, do1, ro, oo, t_old.last_rot_valid, dn1, rn, on, t_new.last_rot_valid); diffs++; }
                    do1 = old_sn_player_probe_right(&t_old, &box, 0, &ro, &oo);
                    dn1 = sn_player_probe_right(&t_new, &box, 0, &rn, &on);
                    if (do1 != dn1 || ro != rn || oo != on || t_old.last_rot_valid != t_new.last_rot_valid) { if (diffs < 10) printf("RGT diff act=%u (%d,%d) fl=%u: old=(%d,%u,%d,%u) new=(%d,%u,%d,%u)\n", a, x, y, fl, do1, ro, oo, t_old.last_rot_valid, dn1, rn, on, t_new.last_rot_valid); diffs++; }
                    checks += 4;
                }
            }
        }
    }
    printf("TERRAIN BIT-EXACT DIFF: %d diffs / %d checks across all 6 acts!\n", diffs, checks);
    return diffs ? 1 : 0;
}
