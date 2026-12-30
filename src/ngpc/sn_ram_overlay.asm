; sn_ram_overlay.asm - Shared mutually exclusive BSS overlay (Sonic Gameplay <-> Tiny Chao Garden v2)
;
; Sonic gameplay structs (g_terrain, g_player, g_view_cam, g_world, g_boss, g_ending,
; k2ge_stream slot table, spr_render OAM/VRAM cache arrays) and Tiny Chao Garden v2
; runtime structs (g_tcg_core, g_tcg_bridge_ram) NEVER execute simultaneously.
; Overlaying them saves ~4.7 KiB of NGPC user RAM so the combined 4 MiB ROM keeps
; > 2.0 KiB free stack below _StackTop (0x6C00) with zero runtime indirection.

        $MAXIMUM
        module  sn_ram_overlay

        public  _g_sn_overlay_base
        public  _g_tcg_core
        public  _g_sn_main_overlay
        public  _g_k2ge_slot_rom
        public  _g_shadow_oam
        public  _g_shadow_pal
        public  _g_spr_obj_vram_base
        public  _g_spr_seen_stamp
        public  _g_spr_cached_ids
        public  _g_spr_pending_ids
        public  _g_spr_crit_bits
        public  _g_spr_vis_crit
        public  _g_spr_vis_prio
        public  _g_spr_vis_near
        public  _g_spr_vis_far
        public  _g_tcg_bridge_ram

f_area  section data large align=2,2
        align   2
_g_sn_overlay_base:
_g_tcg_core:
_g_sn_main_overlay:
        dsb     3200            ; +0..+3199    : SnMainOverlay (<= 3200 B)
_g_k2ge_slot_rom:
        dsb     512             ; +3200..+3711 : sn_u16[256]
_g_shadow_oam:
        dsb     256             ; +3712..+3967 : sn_u8[256]
_g_shadow_pal:
        dsb     64              ; +3968..+4031 : sn_u8[64]
_g_spr_obj_vram_base:
        dsb     768             ; +4032..+4799 : sn_u16[NGHZ1_OBJ_SPR_COUNT] (<= 384)
_g_spr_seen_stamp:
        dsb     384             ; +4800..+5183 : sn_u8[NGHZ1_OBJ_SPR_COUNT]  (<= 384)
_g_spr_cached_ids:
        dsb     128             ; +5184..+5311 : sn_u16[64]
_g_spr_pending_ids:
        dsb     48              ; +5312..+5359 : sn_u16[24]
_g_spr_crit_bits:
        dsb     48              ; +5360..+5407 : sn_u8[(NGHZ1_OBJ_SPR_COUNT+7)>>3] (<= 48)
_g_spr_vis_crit:
        dsb     32              ; +5408..+5439 : sn_u8[SN_MAX_DRAW_OBJS] (<= 32)
_g_spr_vis_prio:
        dsb     32              ; +5440..+5471 : sn_u8[SN_MAX_DRAW_OBJS] (<= 32)
_g_spr_vis_near:
        dsb     32              ; +5472..+5503 : sn_u8[SN_MAX_DRAW_OBJS] (<= 32)
_g_spr_vis_far:
        dsb     32              ; +5504..+5535 : sn_u8[SN_MAX_DRAW_OBJS] (<= 32)
        dsb     464             ; +5536..+5999 : pad so _g_tcg_core has 6000 B (>= 5924 B)
_g_tcg_bridge_ram:
        dsb     400             ; +6000..+6399 : SnTcgBridgeRam (<= 400 B)

        end
