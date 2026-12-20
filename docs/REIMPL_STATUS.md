# SonicN Retail v1.0.14 Reimplementation Status

Generated strictly by `tools/gen_status.py` from live `sonicnhost.exe --ab-verify` execution output against `build/p1_nghz_letterbox.snrec` (never from hand-typed comments).

- **Registered lifted functions:** 24
- **Directly A/B-verified (0 mismatches):** 8 (3,210 per-call A/B checks, 0 mismatches)
- **Registered, not hit in current replay corpus:** 16

| Retail VA | Function | Module | Live A/B Result |
|---|---|---|---|
| `0x10003248` | `sn_present_scale_frame` | `src/reimpl/reimpl_ppu.c` | `ORACLE_AB_PASS calls=962 ab=962 mism=0` |
| `0x10004498` | `sn_clear_display_fb` | `src/reimpl/reimpl_ppu.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x10016234` | `sn_bitmap_fade_rgb444` | `src/reimpl/reimpl_ppu.c` | `ORACLE_AB_PASS calls=137 ab=137 mism=0` |
| `0x1005FD58` | `sn_div12_cache_x` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x1005FDBC` | `sn_div12_cache_y` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x1005FE20` | `sn_div12_caches_clear` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_PASS calls=1 ab=1 mism=0` |
| `0x1005FE74` | `sn_coll_probe_1tile` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x1005FEF4` | `sn_coll_probe_1tile_rot` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_PASS calls=25 ab=25 mism=0` |
| `0x1005FFA4` | `sn_coll_raycast_3tile_rot` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_PASS calls=1942 ab=1942 mism=0` |
| `0x100602C8` | `sn_coll_height_x` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x1006044C` | `sn_coll_height_y` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x100605CC` | `sn_coll_height_x_rot` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x100607AC` | `sn_coll_height_y_rot` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x10060984` | `sn_coll_get_tile` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x100B7400` | `sn_player_probe_up_grav` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_PASS calls=83 ab=83 mism=0` |
| `0x100B7438` | `sn_player_probe_down_grav` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_PASS calls=58 ab=58 mism=0` |
| `0x100B7470` | `sn_player_probe_left` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x100B74E4` | `sn_player_probe_right` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x100B7558` | `sn_player_probe_ceil` | `src/reimpl/reimpl_sim.c` | `ORACLE_AB_PASS calls=2 ab=2 mism=0` |
| `0x100B75CC` | `sn_player_probe_floor` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x100B7640` | `sn_player_sensor_left` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x100B778C` | `sn_player_sensor_right` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x100B78D8` | `sn_player_sensor_ceil` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |
| `0x100B7A24` | `sn_player_sensor_floor` | `src/reimpl/reimpl_sim.c` | `UNEXERCISED_IN_REPLAY calls=0` |

## NGPC Gameplay Core Coverage Note

`src/core/sn_terrain.c` and `src/core/sn_math.c` are directly A/B-verified in `sonicnhost.exe` above. `src/core/sn_player.c`, `src/core/sn_entities.c`, and `src/core/sn_boss_z1..z3.c` are verified by the portable PC regression and determinism suite (`tests/run_all.ps1`) and remain candidates for direct VA detour lifting in future phases.
