# SonicN Retail v1.0.14 Reimplementation Status

Generated strictly by `tools/gen_status.py` from `@va` / `@name` / `@status` annotations in `src/reimpl/*.c`.

Total registered lifted functions: **24**

| Retail VA | Function | Module | Verification Status |
|---|---|---|---|
| `0x10003248` | `sn_present_scale_frame` | `src/reimpl/reimpl_ppu.c` | `ORACLE_AB_PASS replays=1 calls=962 (modes=0,3)` |
| `0x10004498` | `sn_clear_display_fb` | `src/reimpl/reimpl_ppu.c` | `PENDING_AB` |
| `0x10016234` | `sn_bitmap_fade_rgb444` | `src/reimpl/reimpl_ppu.c` | `ORACLE_AB_PASS replays=1 calls=137` |
| `0x1005FD58` | `sn_div12_cache_x` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x1005FFA4 (abi_wrapper_calls=0)` |
| `0x1005FDBC` | `sn_div12_cache_y` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x1005FFA4 (abi_wrapper_calls=0)` |
| `0x1005FE20` | `sn_div12_caches_clear` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_PASS replays=1 calls=1` |
| `0x1005FE74` | `sn_coll_probe_1tile` | `src/reimpl/reimpl_sim.c` | `PENDING_AB` |
| `0x1005FEF4` | `sn_coll_probe_1tile_rot` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_PASS replays=1 calls=25` |
| `0x1005FFA4` | `sn_coll_raycast_3tile_rot` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_PASS replays=1 calls=1942` |
| `0x100602C8` | `sn_coll_height_x` | `src/reimpl/reimpl_sim.c` | `PENDING_AB` |
| `0x1006044C` | `sn_coll_height_y` | `src/reimpl/reimpl_sim.c` | `PENDING_AB` |
| `0x100605CC` | `sn_coll_height_x_rot` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x1005FFA4 (abi_wrapper_calls=0)` |
| `0x100607AC` | `sn_coll_height_y_rot` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x1005FFA4 (abi_wrapper_calls=0)` |
| `0x10060984` | `sn_coll_get_tile` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x1005FFA4 (abi_wrapper_calls=0)` |
| `0x100B7400` | `sn_player_probe_up_grav` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_PASS replays=1 calls=83` |
| `0x100B7438` | `sn_player_probe_down_grav` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_PASS replays=1 calls=58` |
| `0x100B7470` | `sn_player_probe_left` | `src/reimpl/reimpl_sim.c` | `PENDING_AB` |
| `0x100B74E4` | `sn_player_probe_right` | `src/reimpl/reimpl_sim.c` | `PENDING_AB` |
| `0x100B7558` | `sn_player_probe_ceil` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_PASS replays=1 calls=2` |
| `0x100B75CC` | `sn_player_probe_floor` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x100B7438 (abi_wrapper_calls=0)` |
| `0x100B7640` | `sn_player_sensor_left` | `src/reimpl/reimpl_sim.c` | `PENDING_AB` |
| `0x100B778C` | `sn_player_sensor_right` | `src/reimpl/reimpl_sim.c` | `PENDING_AB` |
| `0x100B78D8` | `sn_player_sensor_ceil` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x100B7400 (abi_wrapper_calls=0)` |
| `0x100B7A24` | `sn_player_sensor_floor` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_CORE_TRANSITIVE replays=1 via=0x100B7438 (abi_wrapper_calls=0)` |
