# Sonic Devanced - Neo Geo Pocket Color ROM build manifest for NgpCraft
NAME = sonic_devanced
OUTPUT_DIR = build
OBJ_DIR = build/obj

OBJS = \
    $(OBJ_DIR)/src/main.rel \
    $(OBJ_DIR)/src/core/sn_math.rel \
    $(OBJ_DIR)/src/core/sn_terrain.rel \
    $(OBJ_DIR)/src/core/sn_player.rel \
    $(OBJ_DIR)/src/core/sn_entities.rel \
    $(OBJ_DIR)/src/ngpc/k2ge_stream.rel \
    $(OBJ_DIR)/src/ngpc/spr_render.rel \
    $(OBJ_DIR)/src/ngpc/ui_overlay.rel \
    $(OBJ_DIR)/build/gen_assets/nghz_act1_coll.rel \
    $(OBJ_DIR)/build/gen_assets/nghz_act1_gfx.rel \
    $(OBJ_DIR)/build/gen_assets/nghz_act1_entities.rel
