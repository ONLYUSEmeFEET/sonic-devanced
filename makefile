# Sonic Devanced - Neo Geo Pocket Color ROM build manifest for NgpCraft
# SN_DEBUG_BUILD is set by tools/build.ps1 -Debug via build/sn_build_config.h
NAME = sonic_devanced
OUTPUT_DIR = build
OBJ_DIR = build/obj
CDEFS = -DTCG_EMBEDDED=1

OBJS = \
    $(OBJ_DIR)/src/main.rel \
    $(OBJ_DIR)/src/ngpc/crt0.rel \
    $(OBJ_DIR)/src/audio/sn_sfx.rel \
    $(OBJ_DIR)/src/core/sn_math.rel \
    $(OBJ_DIR)/src/core/sn_terrain.rel \
    $(OBJ_DIR)/src/core/sn_camera.rel \
    $(OBJ_DIR)/src/core/sn_act.rel \
    $(OBJ_DIR)/src/core/sn_player.rel \
    $(OBJ_DIR)/src/core/sn_entities.rel \
    $(OBJ_DIR)/src/core/sn_boss_z1.rel \
    $(OBJ_DIR)/src/core/sn_boss_z2.rel \
    $(OBJ_DIR)/src/core/sn_boss_z3.rel \
    $(OBJ_DIR)/src/core/sn_boss_z4.rel \
    $(OBJ_DIR)/src/core/sn_boss_z5.rel \
    $(OBJ_DIR)/src/core/sn_boss_z6.rel \
    $(OBJ_DIR)/src/core/sn_boss_z7.rel \
    $(OBJ_DIR)/src/core/sn_boss_xtra.rel \
    $(OBJ_DIR)/src/ngpc/k2ge_stream.rel \
    $(OBJ_DIR)/src/ngpc/spr_render.rel \
    $(OBJ_DIR)/src/ngpc/ui_overlay.rel \
    $(OBJ_DIR)/src/ngpc/sn_menu_flow.rel \
    $(OBJ_DIR)/src/ngpc/sn_scenes.rel \
    $(OBJ_DIR)/build/gen_assets/nghz_act1_coll.rel \
    $(OBJ_DIR)/build/gen_assets/nghz_act1_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/nghz_act1_entities.rel \
    $(OBJ_DIR)/build/gen_assets/nghz_act2_coll.rel \
    $(OBJ_DIR)/build/gen_assets/nghz_act2_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/nghz_act2_entities.rel \
    $(OBJ_DIR)/build/gen_assets/sbz_act1_coll.rel \
    $(OBJ_DIR)/build/gen_assets/sbz_act1_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/sbz_act1_entities.rel \
    $(OBJ_DIR)/build/gen_assets/sbz_act2_coll.rel \
    $(OBJ_DIR)/build/gen_assets/sbz_act2_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/sbz_act2_entities.rel \
    $(OBJ_DIR)/build/gen_assets/cpz_act1_coll.rel \
    $(OBJ_DIR)/build/gen_assets/cpz_act1_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/cpz_act1_entities.rel \
    $(OBJ_DIR)/build/gen_assets/cpz_act2_coll.rel \
    $(OBJ_DIR)/build/gen_assets/cpz_act2_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/cpz_act2_entities.rel \
    $(OBJ_DIR)/build/gen_assets/imz_act1_coll.rel \
    $(OBJ_DIR)/build/gen_assets/imz_act1_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/imz_act1_entities.rel \
    $(OBJ_DIR)/build/gen_assets/imz_act2_coll.rel \
    $(OBJ_DIR)/build/gen_assets/imz_act2_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/imz_act2_entities.rel \
    $(OBJ_DIR)/build/gen_assets/aiz_act1_coll.rel \
    $(OBJ_DIR)/build/gen_assets/aiz_act1_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/aiz_act1_entities.rel \
    $(OBJ_DIR)/build/gen_assets/aiz_act2_coll.rel \
    $(OBJ_DIR)/build/gen_assets/aiz_act2_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/aiz_act2_entities.rel \
    $(OBJ_DIR)/build/gen_assets/z6_act1_coll.rel \
    $(OBJ_DIR)/build/gen_assets/z6_act1_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/z6_act1_entities.rel \
    $(OBJ_DIR)/build/gen_assets/z6_act2_coll.rel \
    $(OBJ_DIR)/build/gen_assets/z6_act2_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/z6_act2_entities.rel \
    $(OBJ_DIR)/build/gen_assets/z7_act1_coll.rel \
    $(OBJ_DIR)/build/gen_assets/z7_act1_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/z7_act1_entities.rel \
    $(OBJ_DIR)/build/gen_assets/z7_act2_coll.rel \
    $(OBJ_DIR)/build/gen_assets/z7_act2_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/z7_act2_entities.rel \
    $(OBJ_DIR)/build/gen_assets/z80_stereo_drv.rel \
    $(OBJ_DIR)/build/gen_assets/zone1_audio_bank.rel \
    $(OBJ_DIR)/build/gen_assets/imz_audio_bank.rel \
    $(OBJ_DIR)/build/gen_assets/aiz_audio_bank.rel \
    $(OBJ_DIR)/build/gen_assets/z6_audio_bank.rel \
    $(OBJ_DIR)/build/gen_assets/z7_audio_bank.rel \
    $(OBJ_DIR)/build/gen_assets/zone_parallax_bg.rel \
    $(OBJ_DIR)/build/gen_assets/title_screen_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/sa1_menu_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/sa1_ending_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/knuckles_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/tails_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/amy_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/boss_xtra_scr1.rel \
    $(OBJ_DIR)/src/ngpc/sn_save_v2.rel \
    $(OBJ_DIR)/src/ngpc/sn_tcg_bridge.rel \
    $(OBJ_DIR)/external/tcg_ngpc/src/tcg_core.rel \
    $(OBJ_DIR)/external/tcg_ngpc/src/tcg_render.rel \
    $(OBJ_DIR)/external/tcg_ngpc/src/tcg_audio.rel \
    $(OBJ_DIR)/external/tcg_ngpc/build/gen_assets/tcg_assets.rel \
    $(OBJ_DIR)/external/tcg_ngpc/build/gen_assets/tcg_tables.rel \
    $(OBJ_DIR)/src/ngpc/sn_trace_runner.rel \
    $(OBJ_DIR)/src/ngpc/ngpc_fast_asm.rel \
    $(OBJ_DIR)/src/ngpc/ngpc_flash_asm.rel
