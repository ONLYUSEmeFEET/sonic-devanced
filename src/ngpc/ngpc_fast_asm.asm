$MAXIMUM

;
; ngpc_fast_asm.asm - Fast TLCS-900/H hardware primitives for 60 FPS NGPC runtime
;
; ABI (Toshiba cc900 / NgpCraft):
;   - Caller-saved: XWA, XBC, XDE, XHL, XIX, XIY
;   - Callee-saved: XIZ (preserved via push/pop XIZ whenever used)
;   - Return u8 in L, u16/s16 in HL
;

        module  ngpc_fast_asm

        public  _sn_mul_s16_shr8
        public  _ngpc_copy_words
        public  _ngpc_copy_words_xor
        public  _ngpc_copy_words_rev_xor
        public  _ngpc_copy_bytes
        public  _ngpc_zero_bytes
        public  _ngpc_k2ge_clear_col
        public  _ngpc_k2ge_clear_row
        public  _ngpc_k2ge_draw_col_span
        public  _ngpc_k2ge_draw_row_span
        public  _ngpc_put_metacells
        public  _ngpc_put_ring16
        public  _ngpc_height_y_rot_16
        public  _ngpc_height_x_rot_16
        public  _ngpc_bsearch_u16
        public  _ngpc_muldiv_s16
        public  _ngpc_probe_1tile_y
        public  _ngpc_raycast_3tile_y_rot
        public  _ngpc_raycast_3tile_x_rot
        public  _ngpc_dual_raycast_y_rot
        public  _ngpc_dual_raycast_x_rot
        public  _ngpc_draw_obj_fast
        public  _ngpc_draw_obj_list
        public  _ngpc_draw_obj_list_rot
        public  _ngpc_spr_classify_objs
        public  _ngpc_emit_ring_span
        public  _ngpc_emit_hud_oam
        public  _ngpc_next_active_ia
        public  _ngpc_xtra_kinematics
        public  _ngpc_step_scatter_rings
        public  _ngpc_emit_scatter_rings
        public  _ngpc_prealloc_vis_list
        public  _ngpc_commit_pending_obj_tiles
        public  _ngpc_record_dpad_history
        public  _ngpc_reverse_draw_objs

        extern  _g_k2ge_slot_rom
        extern  _g_k2ge_rom_to_slot
        extern  _g_k2ge_rom_tiles
        extern  _g_shadow_oam
        extern  _g_shadow_pal
        extern  _g_sn_div12_lut256
        extern  _g_sn_rem12_lut256
        extern  _g_sn_mul12_lut
        extern  _g_sn_sine_table
        extern  _g_spr_obj_vram_base
        extern  _g_spr_cached_ids
        extern  _g_spr_pending_ids
        extern  _g_spr_vram_used
        extern  _g_spr_cached_cnt
        extern  _g_spr_pending_cnt
        extern  _g_spr_crit_bits
        extern  _g_spr_seen_stamp
        extern  _g_spr_vis_crit
        extern  _g_spr_vis_prio
        extern  _g_spr_vis_near
        extern  _g_spr_vis_far
        extern  _g_nghz1_obj_frame_count
        extern  _g_nghz1_obj_frame_start
        extern  _g_nghz1_obj_cell_dx
        extern  _g_nghz1_obj_cell_dy
        extern  _g_nghz1_obj_cell_pal
        extern  _g_nghz1_obj_tiles
        extern  _g_xtra_parent
        extern  _g_xtra_ox
        extern  _g_xtra_oy

FASTASM section code large

; ---------------------------------------------------------------------------
; sn_s16 sn_mul_s16_shr8(sn_s16 a, sn_s16 b)
;   (xsp+4) = a, (xsp+6) = b -> HL = (a * b) >> 8
; ---------------------------------------------------------------------------
_sn_mul_s16_shr8:
        ld      hl,(xsp+4)
        ld      wa,(xsp+6)
        muls    xhl,wa
        sra     8,xhl
        ret

; ---------------------------------------------------------------------------
; void ngpc_copy_words(volatile void *dst, const void *src, sn_u16 word_count)
;   (xsp+4) = dst, (xsp+8) = src, (xsp+12) = word_count
; ---------------------------------------------------------------------------
_ngpc_copy_words:
        ld      bc,(xsp+12)
        cp      bc,0
        j       eq,copy_done
        ld      xde,(xsp+4)
        ld      xhl,(xsp+8)
        ldirw
copy_done:
        ret

; ---------------------------------------------------------------------------
; void ngpc_copy_bytes(volatile void *dst, const void *src, sn_u16 byte_count)
;   (xsp+4)=dst, (xsp+8)=src, (xsp+12)=byte_count
; ---------------------------------------------------------------------------
_ngpc_copy_bytes:
        ld      bc,(xsp+12)
        cp      bc,0
        j       eq,cb_done
        ld      xde,(xsp+4)
        ld      xhl,(xsp+8)
        ldir
cb_done:
        ret

; ---------------------------------------------------------------------------
; void ngpc_zero_bytes(void *dst, sn_u16 byte_count)
;   (xsp+4) = dst, (xsp+8) = byte_count
; ---------------------------------------------------------------------------
_ngpc_zero_bytes:
        ld      bc,(xsp+8)
        cp      bc,0
        j       eq,zb_done
        ld      xde,(xsp+4)
        ldb     (xde),0
        dec     1,bc
        cp      bc,0
        j       eq,zb_done
        ld      xhl,xde
        inc     1,xde
        ldir
zb_done:
        ret

; ---------------------------------------------------------------------------
; void ngpc_k2ge_clear_col(sn_u16 map_x, sn_u16 map_y, sn_u16 rows)
; ---------------------------------------------------------------------------
_ngpc_k2ge_clear_col:
        ld      ix,(xsp+8)
        cp      ix,0
        j       eq,ccol_done
        ld      de,(xsp+6)
        and     de,0x1F
        sll     6,de
        ld      wa,(xsp+4)
        and     wa,0x1F
        add     wa,wa
        or      de,wa
        extz    xde
        add     xde,0x9000
ccol_loop:
        ldw     (xde),0
        add     xde,0x40
        cp      xde,0x9800
        j       ult,ccol_nowrap
        sub     xde,0x0800
ccol_nowrap:
        dec     1,ix
        cp      ix,0
        j       ne,ccol_loop
ccol_done:
        ret

; ---------------------------------------------------------------------------
; void ngpc_k2ge_clear_row(sn_u16 map_x, sn_u16 map_y, sn_u16 cols)
; ---------------------------------------------------------------------------
_ngpc_k2ge_clear_row:
        ld      ix,(xsp+8)
        cp      ix,0
        j       eq,crow_done
        ld      de,(xsp+6)
        and     de,0x1F
        sll     6,de
        extz    xde
        add     xde,0x9000
        ld      xiy,xde
        add     xiy,0x40
        ld      wa,(xsp+4)
        and     wa,0x1F
        add     wa,wa
        extz    xwa
        add     xde,xwa
crow_loop:
        ldw     (xde),0
        add     xde,2
        cp      xde,xiy
        j       ult,crow_nowrap
        sub     xde,0x40
crow_nowrap:
        dec     1,ix
        cp      ix,0
        j       ne,crow_loop
crow_done:
        ret

; ---------------------------------------------------------------------------
; void ngpc_k2ge_draw_col_span(map_x, map_y, mt_packed, count)
;   Offline-colored slot lookup + inline LDIRW tile upload on miss
; ---------------------------------------------------------------------------
_ngpc_k2ge_draw_col_span:
        push    xiz
        ld      iz,(xsp+16)
        cp      iz,0
        j       eq,dcol_done
        ld      de,(xsp+10)
        and     de,0x1F
        sll     6,de
        ld      wa,(xsp+8)
        and     wa,0x1F
        add     wa,wa
        or      de,wa
        extz    xde
        add     xde,0x9000
        ld      xix,(xsp+12)
        ld      xiy,(_g_k2ge_rom_to_slot)
dcol_loop:
        ld      bc,(xix)
        ld      wa,bc
        and     wa,0x03FF
        j       ne,dcol_solid
        ldw     (xde),0
        j       dcol_next
dcol_solid:
        ld      qiz,bc                  ; save packed u16 (HV[15:14] | pal[13:10])
        ld      bc,wa                   ; bc = rom_tid
        extz    xwa
        ld      xhl,xiy
        add     xhl,xwa
        ld      l,(xhl)                 ; l = offline-colored VRAM slot (1..255)
        ld      h,0
        extz    xhl                     ; xhl = slot
        ld      xwa,_g_k2ge_slot_rom
        add     xwa,xhl
        add     xwa,xhl
        cp      (xwa),bc
        j       eq,dcol_hit
        ld      (xwa),bc                ; update g_k2ge_slot_rom[slot] = rom_tid
        push    xde
        push    xhl
        ld      xde,xhl
        sll     4,xde
        add     xde,0xA000              ; dst = HW_TILE_DATA + (slot << 4)
        ld      hl,bc
        extz    xhl
        sll     4,xhl
        ld      xwa,(_g_k2ge_rom_tiles)
        add     xhl,xwa                 ; src = rom_fg_tiles + (rom_tid << 4)
        ld      bc,8
        ldirw
        pop     xhl
        pop     xde
dcol_hit:
        ld      bc,qiz
        ld      w,b
        and     w,0x3C
        srl     1,w                     ; pal bits 5..2 -> K2GE high-byte bits 4..1
        and     b,0xC0
        or      w,b
        ld      a,l                     ; low byte = slot (1..255)
        ld      (xde),wa
dcol_next:
        add     xix,0x18
        add     xde,0x40
        cp      xde,0x9800
        j       ult,dcol_nowrap
        sub     xde,0x0800
dcol_nowrap:
        dec     1,iz
        cp      iz,0
        j       ne,dcol_loop
dcol_done:
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; void ngpc_k2ge_draw_row_span(map_x, map_y, mt_packed, count)
;   Offline-colored slot lookup + inline LDIRW tile upload on miss
; ---------------------------------------------------------------------------
_ngpc_k2ge_draw_row_span:
        push    xiz
        ld      iz,(xsp+16)
        cp      iz,0
        j       eq,drow_done
        ld      de,(xsp+10)
        and     de,0x1F
        sll     6,de
        extz    xde
        add     xde,0x9000
        ld      wa,(xsp+8)
        and     wa,0x1F
        add     wa,wa
        extz    xwa
        add     xde,xwa
        ld      xix,(xsp+12)
        ld      xiy,(_g_k2ge_rom_to_slot)
drow_loop:
        ld      bc,(xix+)
        ld      wa,bc
        and     wa,0x03FF
        j       ne,drow_solid
        ldw     (xde),0
        j       drow_next
drow_solid:
        ld      qiz,bc
        ld      bc,wa
        extz    xwa
        ld      xhl,xiy
        add     xhl,xwa
        ld      l,(xhl)
        ld      h,0
        extz    xhl
        ld      xwa,_g_k2ge_slot_rom
        add     xwa,xhl
        add     xwa,xhl
        cp      (xwa),bc
        j       eq,drow_hit
        ld      (xwa),bc
        push    xde
        push    xhl
        ld      xde,xhl
        sll     4,xde
        add     xde,0xA000
        ld      hl,bc
        extz    xhl
        sll     4,xhl
        ld      xwa,(_g_k2ge_rom_tiles)
        add     xhl,xwa
        ld      bc,8
        ldirw
        pop     xhl
        pop     xde
drow_hit:
        ld      bc,qiz
        ld      w,b
        and     w,0x3C
        srl     1,w
        and     b,0xC0
        or      w,b
        ld      a,l
        ld      (xde),wa
drow_next:
        inc     2,xde
        ld      wa,de
        and     wa,0x3E
        j       ne,drow_nowrap
        sub     xde,0x40
drow_nowrap:
        dec     1,iz
        cp      iz,0
        j       ne,drow_loop
drow_done:
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; sn_u8 ngpc_put_metacells(spr_idx, ox, oy, cdx, cdy, cpal, count, vtile_fl1)
; ---------------------------------------------------------------------------
_ngpc_put_metacells:
        push    xiz
        ld      bc,(xsp+8)
        ld      b,(xsp+26)
        cp      b,0
        j       eq,pm_done
        cp      c,0x40
        j       uge,pm_done

        ld      a,c
        extz    wa
        extz    xwa
        ld      xhl,_g_shadow_pal
        add     xhl,xwa
        sll     2,xwa
        ld      xde,_g_shadow_oam
        add     xde,xwa

        ld      xix,(xsp+14)
        ld      xiy,(xsp+18)
        ld      xiz,(xsp+22)

        ld      a,(xsp+29)
        bit     6,a
        j       ne,pm_vflip_entry
        bit     7,a
        j       ne,pm_hflip_entry

        ; Fast-path: fully on-screen player (count high byte = char tag 0..3)
        ;   0=Sonic: cnt<=16 dx[-13..11] -> ox[6..148]; cnt>16 dx[-21..20] -> ox[14..139]
        ;   1=Knux:  dx[-22..19] -> ox[15..140], exact monotonic dy[0]..dy[b-1]
        ;   2=Tails: dx[-42..31] -> ox[35..128], exact monotonic dy[0]..dy[b-1]
        ;   3=Amy:   dx[-37..33], dy[-40..23] -> ox[30..124], oy[33..96]
        ld      a,c
        add     a,b
        cp      a,65
        j       uge,pm_norm_init
        ld      a,(xsp+27)
        cp      a,0
        j       ne,pm_norm_alt
        cp      b,16
        j       ugt,pm_norm_s_wide
        ld      wa,(xsp+10)
        sub     wa,6
        cp      wa,143
        j       uge,pm_norm_init
        j       pm_norm_yexact
pm_norm_s_wide:
        ld      wa,(xsp+10)
        sub     wa,14
        cp      wa,126
        j       uge,pm_norm_init
        j       pm_norm_yexact
pm_norm_alt:
        cp      a,1
        j       ne,pm_norm_ta
        ld      wa,(xsp+10)
        sub     wa,15
        cp      wa,126
        j       uge,pm_norm_init
        j       pm_norm_yexact
pm_norm_ta:
        cp      a,2
        j       ne,pm_norm_amy
        ld      wa,(xsp+10)
        sub     wa,35
        cp      wa,94
        j       uge,pm_norm_init
pm_norm_yexact:
        ld      a,(xiy)
        exts    wa
        add     wa,(xsp+12)
        cp      wa,-7
        j       lt,pm_norm_init
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+12)
        cp      wa,119
        j       gt,pm_norm_init
        j       pm_norm_fast_go
pm_norm_amy:
        ld      wa,(xsp+10)
        sub     wa,30
        cp      wa,95
        j       uge,pm_norm_init
        ld      wa,(xsp+12)
        sub     wa,33
        cp      wa,64
        j       uge,pm_norm_init
pm_norm_fast_go:
        ld      a,c
        add     a,b
        ld      (xsp+8),a               ; save final idx = idx + count
        ld      c,(xsp+10)              ; C = (u8)ox
        ld      a,(xsp+12)
        ld      qb,a                    ; QB = (u8)oy
        ld      a,(xsp+28)
        ld      qc,a                    ; QC = vtile
        ld      w,(xsp+29)              ; W = fl1
        srl     1,b
        j       nc,pm_fast_norm2
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        add     a,qb
        ld      (xde+3),a
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        cp      b,0
        j       eq,pm_fn_done
pm_fast_norm2:
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        add     a,qb
        ld      (xde+3),a
        ld      a,(xiz+)
        ld      (xhl+),a
        ld      a,qc
        ld      (xde+4),wa
        inc     1,qc
        ld      a,(xix+)
        add     a,c
        ld      (xde+6),a
        ld      a,(xiy+)
        add     a,qb
        ld      (xde+7),a
        inc     8,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        dec     1,b
        j       ne,pm_fast_norm2
pm_fn_done:
        ld      l,(xsp+8)
        pop     xiz
        ret

pm_norm_init:
        ld      wa,(xsp+28)
        ld      qbc,wa
        ld      wa,(xsp+10)
        ld      qwa,wa
pm_norm_loop:
        ld      a,(xix+)
        exts    wa
        add     wa,qwa
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,pm_norm_skip_x
        ld      a,(xiy+)
        exts    wa
        add     wa,(xsp+12)
        ld      (xde+3),a
        add     wa,7
        cp      wa,127
        j       uge,pm_norm_skip_y
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        inc     1,c
        cp      c,0x40
        j       uge,pm_done
        inc     1,qc
        dec     1,b
        j       ne,pm_norm_loop
        j       pm_done
pm_norm_skip_x:
        inc     1,xiy
pm_norm_skip_y:
        inc     1,xiz
        inc     1,qc
        dec     1,b
        j       ne,pm_norm_loop
        j       pm_done

pm_hflip_entry:
        ld      wa,(xsp+10)
        sub     wa,8
        ld      (xsp+10),wa

        ; Fast-path: fully on-screen player (HFLIP, count high byte = char tag 0..3)
        ;   0=Sonic: cnt<=16 ox_h[4..146]; cnt>16 ox_h[13..138], exact monotonic dy[0]..dy[b-1]
        ;   1=Knux:  ox_h[12..137], exact monotonic dy[0]..dy[b-1]
        ;   2=Tails: ox_h[24..117], exact monotonic dy[0]..dy[b-1]
        ;   3=Amy:   ox_h[28..122], oy[33..96]
        ld      a,c
        add     a,b
        cp      a,65
        j       uge,pm_hf_init
        ld      a,(xsp+27)
        cp      a,0
        j       ne,pm_hf_alt
        cp      b,16
        j       ugt,pm_hf_s_wide
        ld      wa,(xsp+10)
        sub     wa,4
        cp      wa,143
        j       uge,pm_hf_init
        j       pm_hf_yexact
pm_hf_s_wide:
        ld      wa,(xsp+10)
        sub     wa,13
        cp      wa,126
        j       uge,pm_hf_init
        j       pm_hf_yexact
pm_hf_alt:
        cp      a,1
        j       ne,pm_hf_ta
        ld      wa,(xsp+10)
        sub     wa,12
        cp      wa,126
        j       uge,pm_hf_init
        j       pm_hf_yexact
pm_hf_ta:
        cp      a,2
        j       ne,pm_hf_amy
        ld      wa,(xsp+10)
        sub     wa,24
        cp      wa,94
        j       uge,pm_hf_init
pm_hf_yexact:
        ld      a,(xiy)
        exts    wa
        add     wa,(xsp+12)
        cp      wa,-7
        j       lt,pm_hf_init
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+12)
        cp      wa,119
        j       gt,pm_hf_init
        j       pm_hf_fast_go
pm_hf_amy:
        ld      wa,(xsp+10)
        sub     wa,28
        cp      wa,95
        j       uge,pm_hf_init
        ld      wa,(xsp+12)
        sub     wa,33
        cp      wa,64
        j       uge,pm_hf_init
pm_hf_fast_go:
        ld      a,c
        add     a,b
        ld      (xsp+8),a               ; save final idx = idx + count
        ld      c,(xsp+10)              ; C = (u8)(ox - 8)
        ld      a,(xsp+12)
        ld      qb,a                    ; QB = (u8)oy
        ld      a,(xsp+28)
        ld      qc,a                    ; QC = vtile
        ld      w,(xsp+29)              ; W = fl1
        srl     1,b
        j       nc,pm_fast_hf2
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        neg     a
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        add     a,qb
        ld      (xde+3),a
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        cp      b,0
        j       eq,pm_fh_done
pm_fast_hf2:
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        neg     a
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        add     a,qb
        ld      (xde+3),a
        ld      a,(xiz+)
        ld      (xhl+),a
        ld      a,qc
        ld      (xde+4),wa
        inc     1,qc
        ld      a,(xix+)
        neg     a
        add     a,c
        ld      (xde+6),a
        ld      a,(xiy+)
        add     a,qb
        ld      (xde+7),a
        inc     8,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        dec     1,b
        j       ne,pm_fast_hf2
pm_fh_done:
        ld      l,(xsp+8)
        pop     xiz
        ret

pm_hf_init:
        ld      wa,(xsp+28)
        ld      qbc,wa
        ld      wa,(xsp+10)
        ld      qwa,wa
pm_hf_loop:
        ld      a,(xix+)
        exts    wa
        neg     wa
        add     wa,qwa
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,pm_hf_skip_x
        ld      a,(xiy+)
        exts    wa
        add     wa,(xsp+12)
        ld      (xde+3),a
        add     wa,7
        cp      wa,127
        j       uge,pm_hf_skip_y
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        inc     1,c
        cp      c,0x40
        j       uge,pm_done
        inc     1,qc
        dec     1,b
        j       ne,pm_hf_loop
        j       pm_done
pm_hf_skip_x:
        inc     1,xiy
pm_hf_skip_y:
        inc     1,xiz
        inc     1,qc
        dec     1,b
        j       ne,pm_hf_loop
        j       pm_done

pm_vflip_entry:
        ; Player VFLIP (steep walls/loops/ceiling or inverted gravity): oy_v = oy - 7
        ld      wa,(xsp+12)
        sub     wa,7
        ld      (xsp+12),wa
        bit     7,(xsp+29)
        j       ne,pm_vhf_entry

        ; (!HFLIP, VFLIP) fast-path: exact dy[0]..dy[b-1] for Sonic/Knux/Tails, worst-case for Amy
        ld      a,c
        add     a,b
        cp      a,65
        j       uge,pm_vf_init
        ld      a,(xsp+27)
        cp      a,0
        j       ne,pm_vf_alt
        ld      wa,(xsp+10)
        sub     wa,14
        cp      wa,126
        j       uge,pm_vf_init
        j       pm_vf_yexact
pm_vf_alt:
        cp      a,1
        j       ne,pm_vf_ta
        ld      wa,(xsp+10)
        sub     wa,15
        cp      wa,126
        j       uge,pm_vf_init
        j       pm_vf_yexact
pm_vf_ta:
        cp      a,2
        j       ne,pm_vf_amy
        ld      wa,(xsp+10)
        sub     wa,35
        cp      wa,94
        j       uge,pm_vf_init
pm_vf_yexact:
        ld      a,(xiy)
        exts    wa
        neg     wa
        add     wa,(xsp+12)
        cp      wa,119
        j       gt,pm_vf_init
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        neg     wa
        add     wa,(xsp+12)
        cp      wa,-7
        j       lt,pm_vf_init
        j       pm_vf_fast_go
pm_vf_amy:
        ld      wa,(xsp+10)
        sub     wa,30
        cp      wa,95
        j       uge,pm_vf_init
        ld      wa,(xsp+12)
        sub     wa,22
        cp      wa,58
        j       uge,pm_vf_init
pm_vf_fast_go:
        ld      a,c
        add     a,b
        ld      (xsp+8),a
        ld      c,(xsp+10)              ; C = (u8)ox
        ld      a,(xsp+12)
        ld      qb,a                    ; QB = (u8)(oy - 7)
        ld      a,(xsp+28)
        ld      qc,a                    ; QC = vtile
        ld      w,(xsp+29)              ; W = fl1
        srl     1,b
        j       nc,pm_fast_vf2
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        neg     a
        add     a,qb
        ld      (xde+3),a
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        cp      b,0
        j       eq,pm_fv_done
pm_fast_vf2:
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        neg     a
        add     a,qb
        ld      (xde+3),a
        ld      a,(xiz+)
        ld      (xhl+),a
        ld      a,qc
        ld      (xde+4),wa
        inc     1,qc
        ld      a,(xix+)
        add     a,c
        ld      (xde+6),a
        ld      a,(xiy+)
        neg     a
        add     a,qb
        ld      (xde+7),a
        inc     8,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        dec     1,b
        j       ne,pm_fast_vf2
pm_fv_done:
        ld      l,(xsp+8)
        pop     xiz
        ret

pm_vf_init:
        ld      wa,(xsp+28)
        ld      qbc,wa
        ld      wa,(xsp+10)
        ld      qwa,wa
pm_vf_loop:
        ld      a,(xix+)
        exts    wa
        add     wa,qwa
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,pm_vf_skip_x
        ld      a,(xiy+)
        exts    wa
        neg     wa
        add     wa,(xsp+12)
        ld      (xde+3),a
        add     wa,7
        cp      wa,127
        j       uge,pm_vf_skip_y
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        inc     1,c
        cp      c,0x40
        j       uge,pm_done
        inc     1,qc
        dec     1,b
        j       ne,pm_vf_loop
        j       pm_done
pm_vf_skip_x:
        inc     1,xiy
pm_vf_skip_y:
        inc     1,xiz
        inc     1,qc
        dec     1,b
        j       ne,pm_vf_loop
        j       pm_done

pm_vhf_entry:
        ld      wa,(xsp+10)
        sub     wa,8
        ld      (xsp+10),wa
        ; (HFLIP, VFLIP) fast-path: exact dy[0]..dy[b-1] for Sonic/Knux/Tails, worst-case for Amy
        ld      a,c
        add     a,b
        cp      a,65
        j       uge,pm_vhf_init
        ld      a,(xsp+27)
        cp      a,0
        j       ne,pm_vhf_alt
        ld      wa,(xsp+10)
        sub     wa,13
        cp      wa,126
        j       uge,pm_vhf_init
        j       pm_vhf_yexact
pm_vhf_alt:
        cp      a,1
        j       ne,pm_vhf_ta
        ld      wa,(xsp+10)
        sub     wa,12
        cp      wa,126
        j       uge,pm_vhf_init
        j       pm_vhf_yexact
pm_vhf_ta:
        cp      a,2
        j       ne,pm_vhf_amy
        ld      wa,(xsp+10)
        sub     wa,24
        cp      wa,94
        j       uge,pm_vhf_init
pm_vhf_yexact:
        ld      a,(xiy)
        exts    wa
        neg     wa
        add     wa,(xsp+12)
        cp      wa,119
        j       gt,pm_vhf_init
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        neg     wa
        add     wa,(xsp+12)
        cp      wa,-7
        j       lt,pm_vhf_init
        j       pm_vhf_fast_go
pm_vhf_amy:
        ld      wa,(xsp+10)
        sub     wa,28
        cp      wa,95
        j       uge,pm_vhf_init
        ld      wa,(xsp+12)
        sub     wa,22
        cp      wa,58
        j       uge,pm_vhf_init
pm_vhf_fast_go:
        ld      a,c
        add     a,b
        ld      (xsp+8),a
        ld      c,(xsp+10)              ; C = (u8)(ox - 8)
        ld      a,(xsp+12)
        ld      qb,a                    ; QB = (u8)(oy - 7)
        ld      a,(xsp+28)
        ld      qc,a                    ; QC = vtile
        ld      w,(xsp+29)              ; W = fl1
        srl     1,b
        j       nc,pm_fast_vhf2
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        neg     a
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        neg     a
        add     a,qb
        ld      (xde+3),a
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        cp      b,0
        j       eq,pm_fvh_done
pm_fast_vhf2:
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        neg     a
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        neg     a
        add     a,qb
        ld      (xde+3),a
        ld      a,(xiz+)
        ld      (xhl+),a
        ld      a,qc
        ld      (xde+4),wa
        inc     1,qc
        ld      a,(xix+)
        neg     a
        add     a,c
        ld      (xde+6),a
        ld      a,(xiy+)
        neg     a
        add     a,qb
        ld      (xde+7),a
        inc     8,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        dec     1,b
        j       ne,pm_fast_vhf2
pm_fvh_done:
        ld      l,(xsp+8)
        pop     xiz
        ret

pm_vhf_init:
        ld      wa,(xsp+28)
        ld      qbc,wa
        ld      wa,(xsp+10)
        ld      qwa,wa
pm_vhf_loop:
        ld      a,(xix+)
        exts    wa
        neg     wa
        add     wa,qwa
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,pm_vhf_skip_x
        ld      a,(xiy+)
        exts    wa
        neg     wa
        add     wa,(xsp+12)
        ld      (xde+3),a
        add     wa,7
        cp      wa,127
        j       uge,pm_vhf_skip_y
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        inc     1,c
        cp      c,0x40
        j       uge,pm_done
        inc     1,qc
        dec     1,b
        j       ne,pm_vhf_loop
        j       pm_done
pm_vhf_skip_x:
        inc     1,xiy
pm_vhf_skip_y:
        inc     1,xiz
        inc     1,qc
        dec     1,b
        j       ne,pm_vhf_loop

pm_done:
        ld      l,c
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; sn_u8 ngpc_put_ring16(sn_u16 idx, sn_s16 rsx, sn_s16 rsy, sn_u16 ring_tlo)
;   (xsp+4)=idx, (xsp+6)=rsx, (xsp+8)=rsy, (xsp+10)=ring_tlo -> L = new idx
;   Fast-paths fully on-screen 2x2 ring (0 <= rsx <= 144 && 0 <= rsy <= 136 && idx <= 60)
; ---------------------------------------------------------------------------
_ngpc_put_ring16:
        ld      bc,(xsp+4)              ; C = idx
        cp      c,0x40
        j       uge,pr_ret
        ld      ix,(xsp+6)              ; IX = rsx
        ld      iy,(xsp+8)              ; IY = rsy
        ; Coarse cull: rsx <= -16 || rsx >= 160 || rsy <= -16 || rsy >= 120
        ld      wa,ix
        add     wa,15
        cp      wa,175
        j       uge,pr_ret
        ld      wa,iy
        add     wa,15
        cp      wa,135
        j       uge,pr_ret

        ; XDE = HW_SPR_DATA + (idx << 2), XHL = HW_SPR_PAL + idx
        ld      a,c
        extz    wa
        extz    xwa
        ld      xhl,_g_shadow_pal
        add     xhl,xwa
        sll     2,xwa
        ld      xde,_g_shadow_oam
        add     xde,xwa

        ; Fast-path: fully on-screen (0 <= rsx <= 144, 0 <= rsy <= 104, idx <= 60)
        cp      c,61
        j       uge,pr_clip
        cp      ix,145
        j       uge,pr_clip
        cp      iy,105
        j       uge,pr_clip

        ; Emit all 4 tiles straight into OAM with zero branch checks!
        ld      b,(xsp+10)              ; B = ring_tlo
        ld      a,b
        ld      w,0x19                  ; SPR_FRONT | 1
        ld      (xde),wa
        ld      a,ixl
        ld      (xde+2),a
        ld      a,iyl
        ld      (xde+3),a
        ld      (xhl),2

        inc     1,b
        ld      a,b
        ld      (xde+4),wa
        ld      a,ixl
        add     a,8
        ld      (xde+6),a
        ld      a,iyl
        ld      (xde+7),a
        ld      (xhl+1),2

        inc     1,b
        ld      a,b
        ld      (xde+8),wa
        ld      a,ixl
        ld      (xde+10),a
        ld      a,iyl
        add     a,8
        ld      (xde+11),a
        ld      (xhl+2),2

        inc     1,b
        ld      a,b
        ld      (xde+12),wa
        ld      a,ixl
        add     a,8
        ld      (xde+14),a
        ld      a,iyl
        add     a,8
        ld      (xde+15),a
        ld      (xhl+3),2

        add     c,4
        ld      l,c
        ret

pr_clip:
        ld      b,(xsp+10)              ; B = ring_tlo
        ; Top row (rsy > -8 && rsy < 120)
        ld      wa,iy
        add     wa,7
        cp      wa,127
        j       uge,pr_bot
        ld      wa,ix
        add     wa,7
        cp      wa,167
        j       uge,pr_tr
        ld      a,b
        ld      w,0x19
        ld      (xde),wa
        ld      a,ixl
        ld      (xde+2),a
        ld      a,iyl
        ld      (xde+3),a
        add     xde,4
        ld      (xhl),2
        inc     1,xhl
        inc     1,c
        cp      c,0x40
        j       uge,pr_ret
pr_tr:
        ld      wa,ix
        add     wa,15
        cp      wa,167
        j       uge,pr_bot
        ld      a,b
        inc     1,a
        ld      w,0x19
        ld      (xde),wa
        ld      a,ixl
        add     a,8
        ld      (xde+2),a
        ld      a,iyl
        ld      (xde+3),a
        add     xde,4
        ld      (xhl),2
        inc     1,xhl
        inc     1,c
        cp      c,0x40
        j       uge,pr_ret
pr_bot:
        ld      wa,iy
        add     wa,15
        cp      wa,127
        j       uge,pr_ret
        ld      wa,ix
        add     wa,7
        cp      wa,167
        j       uge,pr_br
        ld      a,b
        add     a,2
        ld      w,0x19
        ld      (xde),wa
        ld      a,ixl
        ld      (xde+2),a
        ld      a,iyl
        add     a,8
        ld      (xde+3),a
        add     xde,4
        ld      (xhl),2
        inc     1,xhl
        inc     1,c
        cp      c,0x40
        j       uge,pr_ret
pr_br:
        ld      wa,ix
        add     wa,15
        cp      wa,167
        j       uge,pr_ret
        ld      a,b
        add     a,3
        ld      w,0x19
        ld      (xde),wa
        ld      a,ixl
        add     a,8
        ld      (xde+2),a
        ld      a,iyl
        add     a,8
        ld      (xde+3),a
        ld      (xhl),2
        inc     1,c
pr_ret:
        ld      l,c
        ret

; ---------------------------------------------------------------------------
; Internal tile lookup helper for terrain height probes:
;   Input: XIX = SnCollisionMap *m, WA = clamped cx, HL = clamped cy, IZ = flags (bit 0 = layer)
;   Output: HL = 16-bit tile entry (preserves XIX, IZ)
; ---------------------------------------------------------------------------
gt_16_core:
        ; Fast hardware div-by-12 (TLCS-900/H DIV XWA,BC -> WA=quot, QWA=rem)
        srl     3,wa                    ; WA = tx (0..4095)
        extz    xwa
        ld      bc,12
        div     xwa,bc                  ; WA = mx, QWA = rx (0..11)
        push    wa                      ; save mx
        ld      de,qwa                  ; E = rx (0..11)

        ld      wa,hl                   ; WA = cy
        srl     3,wa                    ; WA = ty (0..4095)
        extz    xwa
        div     xwa,bc                  ; WA = my, QWA = ry (0..11) (BC still 12)
        ld      hl,qwa                  ; L = ry (0..11)

        ld      bc,(xix+0x18)           ; BC = level_w_meta
        mul     xwa,bc                  ; XWA = my * level_w_meta
        pop     bc                      ; BC = mx (16-bit)
        extz    xbc
        add     xwa,xbc                 ; XWA = my * level_w_meta + mx
        ld      c,e                     ; C = rx (0..11)
        ld      e,l                     ; E = ry (0..11)

        ld      hl,iz
        and     hl,1
        j       eq,gtc_front
        ld      xiy,(xix+0x10)
        j       gtc_rd_meta
gtc_front:
        ld      xiy,(xix+0x0C)
gtc_rd_meta:
        add     xiy,xwa
        ld      a,(xiy)
        extz    wa
        extz    xwa
        ld      xhl,xwa
        sll     7,xhl
        sll     4,xwa
        add     xhl,xwa

        ; ry * 12 + rx in pure registers: ((ry*2 + ry) * 4) + rx
        ld      a,e
        add     a,a
        add     a,e
        add     a,a
        add     a,a
        add     a,c
        extz    wa
        extz    xwa
        add     xhl,xwa
        add     xhl,xhl
        ld      xwa,(xix+0x08)
        add     xhl,xwa
        ld      hl,(xhl)
        ret

; ---------------------------------------------------------------------------
; sn_s16 ngpc_height_y_rot_16(const SnCollisionMap *m, sn_s16 y, sn_s16 x,
;                             sn_u16 flags, sn_u8 *out_rot)
;   After push XIZ (+4):
;     (xsp+8)=m, (xsp+12)=y, (xsp+14)=x, (xsp+16)=flags, (xsp+18)=out_rot
; ---------------------------------------------------------------------------
_ngpc_height_y_rot_16:
        push    xiz
        ld      xix,(xsp+8)             ; m
        ; Clamp x -> WA
        ld      wa,(xsp+14)
        cp      wa,0
        j       ge,hy_x_ge0
        ld      wa,0
        j       hy_x_ok
hy_x_ge0:
        ld      hl,(xix+0x1C)
        dec     1,hl
        cp      wa,hl
        j       le,hy_x_ok
        ld      wa,hl
hy_x_ok:
        ld      (xsp+14),wa             ; save clamped cx

        ; Clamp y -> HL
        ld      hl,(xsp+12)
        cp      hl,0
        j       ge,hy_y_ge0
        ld      hl,0
        j       hy_y_ok
hy_y_ge0:
        ld      de,(xix+0x1E)
        dec     1,de
        cp      hl,de
        j       le,hy_y_ok
        ld      hl,de
hy_y_ok:
        ld      iz,(xsp+16)             ; IZ = flags
        cal     gt_16_core              ; HL = tile (preserves XIX, IZ)
        ; No tile==0 early-out: matches SA1 terrain_collision.c and sn_terrain.c
        ld      iz,hl                   ; IZ = tile
        ld      bc,hl
        and     bc,0x03FF               ; BC = tile_id
        ld      wa,(xsp+14)             ; cx
        and     wa,7
        ld      hl,iz
        and     hl,0x0400               ; HFLIP?
        j       eq,hy_col_ok
        ld      hl,7
        sub     hl,wa
        ld      wa,hl
hy_col_ok:
        ld      hl,bc
        sll     3,hl
        add     hl,wa
        extz    xhl
        ld      xde,(xix)               ; m->height_map
        add     xhl,xde
        ld      a,(xhl)
        sra     4,a
        exts    wa                      ; WA = h (-8..7)
        cp      wa,0xFFF8               ; h == -8?
        j       ne,hy_chk_ss
        ld      wa,8
hy_chk_ss:
        ld      l,(xsp+16)              ; flags low byte (preserve WA = h!)
        and     l,0x80
        cp      l,0
        j       eq,hy_chk_vf
        ; Semisolid check: (m->flags[tile_id >> 3] >> ((tile_id & 7) << 1)) & 1
        push    wa
        ld      hl,bc
        srl     3,hl
        extz    xhl
        add     xhl,xhl
        ld      xde,(xix+0x14)
        add     xhl,xde
        ld      de,(xhl)
        ld      a,c
        and     a,7
        add     a,a
        cp      a,0
        j       eq,hy_ss_nosft
        srl     a,de
hy_ss_nosft:
        pop     wa
        and     de,1
        cp      de,0
        j       eq,hy_chk_vf
        ld      wa,0
hy_chk_vf:
        ld      hl,iz
        and     hl,0x0800               ; VFLIP?
        j       eq,hy_do_rot
        cp      wa,8
        j       eq,hy_do_rot
        cp      wa,0
        j       eq,hy_do_rot
        cp      wa,0
        j       le,hy_vf_neg
        sub     wa,8
        j       hy_do_rot
hy_vf_neg:
        add     wa,8
hy_do_rot:
        ld      qiz,wa                  ; save h in QIZ
        ld      xde,(xsp+18)            ; out_rot
        or      xde,xde
        j       eq,hy_done
        ld      hl,bc
        extz    xhl
        ld      xiy,(xix+0x04)          ; m->tile_rot
        add     xhl,xiy
        ld      a,(xhl)                 ; rot
        ld      hl,iz
        and     hl,0x0400               ; HFLIP?
        j       eq,hy_rot_vf
        ld      l,0
        sub     l,a
        ld      a,l
hy_rot_vf:
        ld      hl,iz
        and     hl,0x0800               ; VFLIP?
        j       eq,hy_rot_st
        ld      hl,qiz
        cp      hl,0
        j       eq,hy_rot_st
        ld      l,0x80
        sub     l,a
        ld      a,l
hy_rot_st:
        ld      (xde),a
hy_done:
        ld      hl,qiz
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; sn_s16 ngpc_height_x_rot_16(const SnCollisionMap *m, sn_s16 x, sn_s16 y,
;                             sn_u16 flags, sn_u8 *out_rot)
;   After push XIZ (+4):
;     (xsp+8)=m, (xsp+12)=x, (xsp+14)=y, (xsp+16)=flags, (xsp+18)=out_rot
; ---------------------------------------------------------------------------
_ngpc_height_x_rot_16:
        push    xiz
        ld      xix,(xsp+8)             ; m
        ; Clamp x -> WA
        ld      wa,(xsp+12)
        cp      wa,0
        j       ge,hx_x_ge0
        ld      wa,0
        j       hx_x_ok
hx_x_ge0:
        ld      hl,(xix+0x1C)
        dec     1,hl
        cp      wa,hl
        j       le,hx_x_ok
        ld      wa,hl
hx_x_ok:
        ; Clamp y -> HL
        ld      hl,(xsp+14)
        cp      hl,0
        j       ge,hx_y_ge0
        ld      hl,0
        j       hx_y_ok
hx_y_ge0:
        ld      de,(xix+0x1E)
        dec     1,de
        cp      hl,de
        j       le,hx_y_ok
        ld      hl,de
hx_y_ok:
        ld      (xsp+14),hl             ; save clamped cy
        ld      iz,(xsp+16)             ; IZ = flags
        cal     gt_16_core              ; HL = tile
        ; No tile==0 early-out: matches SA1 terrain_collision.c and sn_terrain.c
        ld      iz,hl                   ; IZ = tile
        ld      bc,hl
        and     bc,0x03FF               ; BC = tile_id
        ld      wa,(xsp+14)             ; cy
        and     wa,7
        ld      hl,iz
        and     hl,0x0800               ; VFLIP?
        j       eq,hx_row_ok
        ld      hl,7
        sub     hl,wa
        ld      wa,hl
hx_row_ok:
        ld      hl,bc
        sll     3,hl
        add     hl,wa
        extz    xhl
        ld      xde,(xix)               ; m->height_map
        add     xhl,xde
        ld      a,(xhl)
        sll     4,a
        sra     4,a
        exts    wa                      ; WA = sign_ext4(lo nibble)
        cp      wa,0xFFF8
        j       ne,hx_chk_ss
        ld      wa,8
hx_chk_ss:
        ld      l,(xsp+16)              ; flags low byte (preserve WA = h!)
        and     l,0x80
        cp      l,0
        j       eq,hx_chk_hf
        push    wa
        ld      hl,bc
        srl     3,hl
        extz    xhl
        add     xhl,xhl
        ld      xde,(xix+0x14)
        add     xhl,xde
        ld      de,(xhl)
        ld      a,c
        and     a,7
        add     a,a
        cp      a,0
        j       eq,hx_ss_nosft
        srl     a,de
hx_ss_nosft:
        pop     wa
        and     de,1
        cp      de,0
        j       eq,hx_chk_hf
        ld      wa,0
hx_chk_hf:
        ld      hl,iz
        and     hl,0x0400               ; HFLIP?
        j       eq,hx_do_rot
        cp      wa,8
        j       eq,hx_do_rot
        cp      wa,0
        j       eq,hx_do_rot
        cp      wa,0
        j       le,hx_hf_neg
        sub     wa,8
        j       hx_do_rot
hx_hf_neg:
        add     wa,8
hx_do_rot:
        ld      qiz,wa
        ld      xde,(xsp+18)
        or      xde,xde
        j       eq,hx_done
        ld      hl,bc
        extz    xhl
        ld      xiy,(xix+0x04)          ; m->tile_rot
        add     xhl,xiy
        ld      a,(xhl)                 ; rot
        ld      hl,iz
        and     hl,0x0800               ; VFLIP?
        j       eq,hx_rot_hf
        ld      l,0x80
        sub     l,a
        ld      a,l
hx_rot_hf:
        ld      hl,iz
        and     hl,0x0400               ; HFLIP?
        j       eq,hx_rot_st
        ld      hl,qiz
        cp      hl,0
        j       eq,hx_rot_st
        ld      l,0
        sub     l,a
        ld      a,l
hx_rot_st:
        ld      (xde),a
hx_done:
        ld      hl,qiz
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; sn_u16 ngpc_bsearch_u16(const sn_u16 *arr, sn_u16 count, sn_s16 key)
;   (xsp+4)=arr, (xsp+8)=count, (xsp+10)=key -> HL = lower_bound index
; ---------------------------------------------------------------------------
_ngpc_bsearch_u16:
        ld      bc,(xsp+8)              ; hi = count
        ld      de,0                    ; lo = 0
        cp      bc,0
        j       eq,bs_done
        ld      xix,(xsp+4)             ; arr
        ld      iy,(xsp+10)             ; key (s16)
bs_loop:
        cp      de,bc
        j       uge,bs_done
        ld      wa,de
        add     wa,bc
        srl     1,wa                    ; mid = (lo + hi) >> 1
        ld      hl,wa
        extz    xhl
        add     xhl,xhl
        add     xhl,xix
        ld      hl,(xhl)                ; (s16)arr[mid]
        cp      hl,iy
        j       lt,bs_up
        ld      bc,wa                   ; hi = mid
        j       bs_loop
bs_up:
        inc     1,wa
        ld      de,wa                   ; lo = mid + 1
        j       bs_loop
bs_done:
        ld      hl,de
        ret

; ---------------------------------------------------------------------------
; sn_s16 ngpc_muldiv_s16(sn_s16 a, sn_s16 b, sn_s16 den)
;   (xsp+4)=a, (xsp+6)=b, (xsp+8)=den -> HL = (s16)(((s32)a * (s32)b) / (s32)den)
; ---------------------------------------------------------------------------
_ngpc_muldiv_s16:
        ld      bc,(xsp+8)
        cp      bc,0
        j       eq,md_zero
        ld      wa,(xsp+4)
        ld      hl,(xsp+6)
        muls    xwa,hl
        divs    xwa,bc
        ld      hl,wa
        ret
md_zero:
        ld      hl,0
        ret

; ---------------------------------------------------------------------------
; Internal helper: hy_eval_constx
;   Inputs:
;     XIX = SnCollisionMap *m
;     HL  = unclamped y (s16)
;     IZ  = flags (bit 0 = layer, bit 7 = semisolid)
;     (xsp+4) = mx (u16), (xsp+6) = rx (u8), (xsp+7) = col (u8 = cx & 7)
;   Outputs:
;     HL = h (-7..8), A = rot (0..255)
;   Preserves: XIX, IZ
; ---------------------------------------------------------------------------
; Fast same-metatile step (+8 or -8) for _ngpc_raycast_3tile_y_rot Probes 2 & 3
;   Inputs: HL = fallback y, WA = step (+8 or -8)
;   Cache in caller frame (+4 for ret): (xsp+8)=tile_ptr (4B), (xsp+12)=ry (u8, 0..11 or 0xFF)
hy_step_constx:
        cp      wa,8
        j       eq,hys_p8
        cp      wa,-8
        j       ne,hy_eval_constx
        ld      a,(xsp+12)
        dec     1,a
        cp      a,11
        j       uge,hy_eval_constx
        ld      (xsp+12),a
        ld      xhl,(xsp+8)
        sub     xhl,24
        ld      (xsp+8),xhl
        ld      de,(xhl)
        j       hyc_eval_tile
hys_p8:
        ld      a,(xsp+12)
        cp      a,11
        j       uge,hy_eval_constx
        inc     1,a
        ld      (xsp+12),a
        ld      xhl,(xsp+8)
        add     xhl,24
        ld      (xsp+8),xhl
        ld      de,(xhl)
        j       hyc_eval_tile

hy_eval_constx:
        ; Clamp y -> HL; mark (xsp+12)=0xFF if clamped, else cache ry & tile_ptr
        ldb     (xsp+12),0
        cp      hl,0
        j       ge,hyc_y_ge0
        ld      hl,0
        ldb     (xsp+12),0xFF
        j       hyc_y_ok
hyc_y_ge0:
        ld      de,(xix+0x1E)
        dec     1,de
        cp      hl,de
        j       le,hyc_y_ok
        ld      hl,de
        ldb     (xsp+12),0xFF
hyc_y_ok:
        ld      wa,hl
        srl     3,wa                    ; WA = ty
        cp      wa,256
        j       uge,hyc_div_slow
        extz    xwa
        ld      xhl,_g_sn_rem12_lut256
        add     xhl,xwa
        ld      d,(xhl)                 ; D = ry (0..11)
        ld      xhl,_g_sn_div12_lut256
        add     xhl,xwa
        ld      a,(xhl)
        extz    wa                      ; WA = my
        j       hyc_div_done
hyc_div_slow:
        extz    xwa
        ld      bc,12
        div     xwa,bc                  ; WA = my, QWA = ry (0..11)
        ld      hl,qwa
        ld      d,l                     ; D = ry (0..11)
hyc_div_done:

        ld      hl,(xix+0x18)           ; level_w_meta
        mul     xwa,hl                  ; XWA = my * level_w_meta
        ld      bc,(xsp+4)              ; mx
        extz    xbc
        add     xwa,xbc

        ld      hl,iz
        bit     0,l
        j       eq,hyc_front
        ld      xiy,(xix+0x10)
        j       hyc_rd_meta
hyc_front:
        ld      xiy,(xix+0x0C)
hyc_rd_meta:
        add     xiy,xwa
        ld      a,(xiy)                 ; mid
        extz    wa
        ld      hl,144
        mul     xhl,wa                  ; XHL = mid * 144 (u8 * 144 <= 36720)

        ld      a,d                     ; ry (0..11)
        add     a,a                     ; 2*ry
        add     a,d                     ; 3*ry
        sll     2,a                     ; 12*ry (0..132)
        add     a,(xsp+6)               ; + rx (0..143)
        extz    wa
        extz    xwa
        add     xhl,xwa
        add     xhl,xhl
        ld      xwa,(xix+0x08)          ; metatiles
        add     xhl,xwa
        cpb     (xsp+12),0xFF
        j       eq,hyc_no_cache
        ld      (xsp+8),xhl             ; cache tile_ptr
        ld      (xsp+12),d              ; cache ry (0..11)
hyc_no_cache:
        ld      de,(xhl)                ; DE = tile
hyc_eval_tile:

        ld      bc,de
        and     bc,0x03FF               ; BC = tile_id
        ld      a,(xsp+7)               ; col = cx & 7
        extz    wa
        bit     2,d                     ; HFLIP (0x0400)?
        j       eq,hyc_col_ok
        ld      hl,7
        sub     hl,wa
        ld      wa,hl
hyc_col_ok:
        ld      hl,bc
        sll     3,hl
        add     hl,wa
        extz    xhl
        ld      xiy,(xix)               ; m->height_map
        add     xhl,xiy
        ld      a,(xhl)
        and     a,0xF0
        j       eq,hyc_ret0             ; h==0: skip sra/exts, semisolid, VFLIP, and tile_rot!
        sra     4,a
        exts    wa                      ; WA = h
        cp      wa,0xFFF8
        j       ne,hyc_chk_ss
        ld      wa,8
hyc_chk_ss:
        ld      hl,iz
        bit     7,l
        j       eq,hyc_chk_vf
        push    wa
        push    de
        ld      hl,bc
        srl     3,hl
        extz    xhl
        add     xhl,xhl
        ld      xiy,(xix+0x14)
        add     xhl,xiy
        ld      de,(xhl)
        ld      a,c
        and     a,7
        add     a,a
        cp      a,0
        j       eq,hyc_ss_nosft
        srl     a,de
hyc_ss_nosft:
        and     de,1
        cp      de,0
        pop     de
        pop     wa
        j       eq,hyc_chk_vf
hyc_ret0:
        ld      hl,0
        ret
hyc_chk_vf:
        bit     3,d                     ; VFLIP (0x0800)?
        j       eq,hyc_do_rot
        cp      wa,8
        j       eq,hyc_do_rot
        cp      wa,0
        j       le,hyc_vf_neg
        sub     wa,8
        j       hyc_do_rot
hyc_vf_neg:
        add     wa,8
hyc_do_rot:
        ; Compute rot in A, return h in HL (h != 0 guaranteed here)
        ld      qiz,wa                  ; save h
        ld      hl,bc
        extz    xhl
        ld      xiy,(xix+0x04)          ; m->tile_rot
        add     xhl,xiy
        ld      a,(xhl)
        bit     2,d                     ; HFLIP (0x0400)?
        j       eq,hyc_rot_vf
        ld      l,0
        sub     l,a
        ld      a,l
hyc_rot_vf:
        bit     3,d                     ; VFLIP (0x0800)?
        j       eq,hyc_ret
        ld      l,0x80
        sub     l,a
        ld      a,l
hyc_ret:
        ld      hl,qiz
        ret

; ---------------------------------------------------------------------------
; sn_s16 ngpc_probe_1tile_y(const SnCollisionMap *m, sn_s16 primary,
;                           sn_s16 secondary, sn_u16 flags, sn_s16 dir)
;   After push XIZ (+4):
;     (xsp+8)=m, (xsp+12)=primary, (xsp+14)=secondary, (xsp+16)=flags, (xsp+18)=dir
; ---------------------------------------------------------------------------
_ngpc_probe_1tile_y:
        push    xiz
        ld      xix,(xsp+8)             ; m
        ; Clamp secondary (x) -> WA
        ld      wa,(xsp+14)
        cp      wa,0
        j       ge,p1y_x_ge0
        ld      wa,0
        j       p1y_x_ok
p1y_x_ge0:
        ld      hl,(xix+0x1C)
        dec     1,hl
        cp      wa,hl
        j       le,p1y_x_ok
        ld      wa,hl
p1y_x_ok:
        ld      (xsp+14),wa             ; save cx
        ; Clamp primary (y) -> HL
        ld      hl,(xsp+12)
        cp      hl,0
        j       ge,p1y_y_ge0
        ld      hl,0
        j       p1y_y_ok
p1y_y_ge0:
        ld      de,(xix+0x1E)
        dec     1,de
        cp      hl,de
        j       le,p1y_y_ok
        ld      hl,de
p1y_y_ok:
        ld      iz,(xsp+16)             ; flags
        cal     gt_16_core              ; HL = tile
        ld      iz,hl                   ; IZ = tile
        ld      bc,hl
        and     bc,0x03FF               ; BC = tile_id
        ld      wa,(xsp+14)             ; cx
        and     wa,7
        ld      hl,iz
        and     hl,0x0400               ; HFLIP?
        j       eq,p1y_col_ok
        ld      hl,7
        sub     hl,wa
        ld      wa,hl
p1y_col_ok:
        ld      hl,bc
        sll     3,hl
        add     hl,wa
        extz    xhl
        ld      xde,(xix)
        add     xhl,xde
        ld      a,(xhl)
        sra     4,a
        exts    wa                      ; WA = h
        cp      wa,0xFFF8
        j       ne,p1y_chk_ss
        ld      wa,8
p1y_chk_ss:
        ld      l,(xsp+16)
        and     l,0x80
        cp      l,0
        j       eq,p1y_chk_vf
        push    wa
        ld      hl,bc
        srl     3,hl
        extz    xhl
        add     xhl,xhl
        ld      xde,(xix+0x14)
        add     xhl,xde
        ld      de,(xhl)
        ld      a,c
        and     a,7
        add     a,a
        cp      a,0
        j       eq,p1y_ss_nosft
        srl     a,de
p1y_ss_nosft:
        pop     wa
        and     de,1
        cp      de,0
        j       eq,p1y_chk_vf
        ld      wa,0
p1y_chk_vf:
        ld      hl,iz
        and     hl,0x0800
        j       eq,p1y_dist
        cp      wa,8
        j       eq,p1y_dist
        cp      wa,0
        j       eq,p1y_dist
        cp      wa,0
        j       le,p1y_vf_neg
        sub     wa,8
        j       p1y_dist
p1y_vf_neg:
        add     wa,8
p1y_dist:
        ld      de,(xsp+12)             ; primary
        and     de,7                    ; sub = primary & 7
        cp      wa,0
        j       ne,p1y_not0
        ld      hl,(xsp+18)             ; dir
        cp      hl,0
        j       le,p1y_0_neg
        ld      hl,8
        sub     hl,de
        pop     xiz
        ret
p1y_0_neg:
        ld      hl,de
        inc     1,hl
        pop     xiz
        ret
p1y_not0:
        cp      wa,8
        j       ne,p1y_partial
        ld      hl,(xsp+18)
        cp      hl,0
        j       le,p1y_8_neg
        ld      hl,-1
        sub     hl,de
        pop     xiz
        ret
p1y_8_neg:
        ld      hl,de
        sub     hl,8
        pop     xiz
        ret
p1y_partial:
        cp      wa,0
        j       le,p1y_p_neg
        dec     1,wa
        sub     wa,de
        ld      hl,wa
        pop     xiz
        ret
p1y_p_neg:
        add     wa,de
        ld      hl,wa
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; sn_s16 ngpc_raycast_3tile_y_rot(SnTerrainCtx *ctx, sn_s16 primary,
;                                 sn_s16 secondary, sn_u16 flags,
;                                 sn_s16 dir, sn_u8 *out_rot)
;   After push XIZ (+4) + sub XSP,10 (+14):
;     (xsp+0)=mx (u16), (xsp+2)=rx (u8), (xsp+3)=col (u8),
;     (xsp+4)=cached_tile_ptr (4B), (xsp+8)=cached_ry (u8)
;     (xsp+18)=ctx, (xsp+22)=primary, (xsp+24)=secondary,
;     (xsp+26)=flags, (xsp+28)=dir, (xsp+30)=out_rot
; ---------------------------------------------------------------------------
_ngpc_raycast_3tile_y_rot:
        push    xiz
        lda     xsp,xsp-10
        ld      xde,(xsp+18)            ; ctx
        ldb     (xde+0x1C),1            ; ctx->last_rot_valid = 1
        ld      xix,(xde)               ; XIX = ctx->map

        ; Precompute clamped cx -> mx, rx, col ONCE for all 3 probes
        ld      wa,(xsp+24)             ; secondary (x)
        cp      wa,0
        j       ge,ry3_x_ge0
        ld      wa,0
        j       ry3_x_ok
ry3_x_ge0:
        ld      hl,(xix+0x1C)
        dec     1,hl
        cp      wa,hl
        j       le,ry3_x_ok
        ld      wa,hl
ry3_x_ok:
        ld      l,a
        and     l,7
        ld      (xsp+3),l               ; col = cx & 7
        srl     3,wa                    ; tx = cx >> 3
        cp      wa,256
        j       uge,ry3_div_slow
        extz    xwa
        ld      xhl,_g_sn_rem12_lut256
        add     xhl,xwa
        ld      c,(xhl)
        ld      (xsp+2),c               ; rx
        ld      xhl,_g_sn_div12_lut256
        add     xhl,xwa
        ld      a,(xhl)
        extz    wa
        ld      (xsp+0),wa              ; mx
        j       ry3_div_done
ry3_div_slow:
        extz    xwa
        ld      bc,12
        div     xwa,bc                  ; WA = mx, QWA = rx (0..11)
        ld      (xsp+0),wa              ; mx
        ld      hl,qwa
        ld      (xsp+2),l               ; rx
ry3_div_done:

        ld      iz,(xsp+26)             ; flags
        ; Probe 1: y = primary
        ld      hl,(xsp+22)
        cal     hy_eval_constx          ; HL = h, A = rot
        cp      hl,0
        j       eq,ry3_h0
        cp      hl,8
        j       eq,ry3_h8
        ; Partial at probe 1
        ld      xde,(xsp+30)
        or      xde,xde
        j       eq,ry3_p1_norot
        ld      (xde),a
ry3_p1_norot:
        ld      bc,0
        j       ry3_ret_partial

ry3_h0:
        ; Probe 2: y = primary + dir
        ld      wa,(xsp+28)
        ld      hl,(xsp+22)
        add     hl,wa
        cal     hy_step_constx
        cp      hl,0
        j       eq,ry3_h0_h0
        ld      xde,(xsp+30)
        or      xde,xde
        j       eq,ry3_h0_nr
        ld      (xde),a
ry3_h0_nr:
        cp      hl,8
        j       ne,ry3_h0_part
        ld      de,(xsp+22)
        and     de,7
        ld      hl,(xsp+28)
        cp      hl,0
        j       le,ry3_h0_8n
        ld      hl,7
        sub     hl,de
        j       ry3_done
ry3_h0_8n:
        ld      hl,de
        j       ry3_done
ry3_h0_part:
        ld      bc,8
        j       ry3_ret_partial

ry3_h0_h0:
        ; Probe 3: y = primary + 2*dir
        ld      wa,(xsp+28)
        ld      hl,wa
        add     hl,hl
        add     hl,(xsp+22)
        cal     hy_step_constx
        cp      hl,0
        j       ne,ry3_h0_h0_hit
        ld      xde,(xsp+18)
        ldb     (xde+0x1C),0            ; ctx->last_rot_valid = 0
        ld      de,(xsp+22)
        and     de,7
        ld      hl,(xsp+28)
        cp      hl,0
        j       le,ry3_miss_n
        ld      hl,24
        sub     hl,de
        j       ry3_done
ry3_miss_n:
        ld      hl,de
        add     hl,17
        j       ry3_done
ry3_h0_h0_hit:
        ld      xde,(xsp+30)
        or      xde,xde
        j       eq,ry3_h00_nr
        ld      (xde),a
ry3_h00_nr:
        cp      hl,8
        j       ne,ry3_h00_part
        ld      de,(xsp+22)
        and     de,7
        ld      hl,(xsp+28)
        cp      hl,0
        j       le,ry3_h00_8n
        ld      hl,15
        sub     hl,de
        j       ry3_done
ry3_h00_8n:
        ld      hl,de
        add     hl,8
        j       ry3_done
ry3_h00_part:
        ld      bc,16
        j       ry3_ret_partial

ry3_h8:
        ; Store rot1 before probe 2 (exact C semantics!)
        ld      xde,(xsp+30)
        or      xde,xde
        j       eq,ry3_h8_nr1
        ld      (xde),a
ry3_h8_nr1:
        ; Probe 2: y = primary - dir
        ld      wa,(xsp+28)
        ld      hl,(xsp+22)
        sub     hl,wa
        neg     wa
        cal     hy_step_constx
        cp      hl,8
        j       eq,ry3_h8_h8
        cp      hl,0
        j       ne,ry3_h8_part
        ld      de,(xsp+22)
        and     de,7
        ld      hl,(xsp+28)
        cp      hl,0
        j       le,ry3_h8_0n
        ld      hl,-1
        sub     hl,de
        j       ry3_done
ry3_h8_0n:
        ld      hl,de
        sub     hl,8
        j       ry3_done
ry3_h8_part:
        ld      xde,(xsp+30)
        or      xde,xde
        j       eq,ry3_h8_pnr
        ld      (xde),a
ry3_h8_pnr:
        ld      bc,-8
        j       ry3_ret_partial

ry3_h8_h8:
        ; Store rot2 before probe 3
        ld      xde,(xsp+30)
        or      xde,xde
        j       eq,ry3_h88_nr2
        ld      (xde),a
ry3_h88_nr2:
        ; Probe 3: y = primary - 2*dir
        ld      wa,(xsp+28)
        ld      hl,(xsp+22)
        sub     hl,wa
        sub     hl,wa
        neg     wa
        cal     hy_step_constx
        cp      hl,8
        j       ne,ry3_h88_not8
        ld      xde,(xsp+30)
        or      xde,xde
        j       eq,ry3_h88_nr3
        ld      (xde),a
ry3_h88_nr3:
        ld      de,(xsp+22)
        and     de,7
        ld      hl,(xsp+28)
        cp      hl,0
        j       le,ry3_h88_8n
        ld      hl,-17
        sub     hl,de
        j       ry3_done
ry3_h88_8n:
        ld      hl,de
        sub     hl,24
        j       ry3_done
ry3_h88_not8:
        cp      hl,0
        j       ne,ry3_h88_part
        ld      de,(xsp+22)
        and     de,7
        ld      hl,(xsp+28)
        cp      hl,0
        j       le,ry3_h88_0n
        ld      hl,-9
        sub     hl,de
        j       ry3_done
ry3_h88_0n:
        ld      hl,de
        sub     hl,16
        j       ry3_done
ry3_h88_part:
        ld      xde,(xsp+30)
        or      xde,xde
        j       eq,ry3_h88_pnr
        ld      (xde),a
ry3_h88_pnr:
        ld      bc,-16

ry3_ret_partial:
        ; HL = h (-7..7), BC = bias (-16, -8, 0, 8, 16)
        ld      de,(xsp+22)
        and     de,7                    ; sub = primary & 7
        cp      hl,0
        j       le,ry3_rp_neg
        dec     1,hl
        sub     hl,de
        add     hl,bc
        j       ry3_done
ry3_rp_neg:
        add     hl,de
        add     hl,bc
ry3_done:
        lda     xsp,xsp+10
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; Internal helper: hx_eval_consty
;   Inputs:
;     XIX = SnCollisionMap *m
;     WA  = unclamped x (s16)
;     IZ  = flags (bit 0 = layer, bit 7 = semisolid)
;     (xsp+4) = grid_row_ptr (4B), (xsp+8) = ry12 (u8), (xsp+9) = row (u8 = cy & 7)
;   Outputs:
;     HL = h (-7..8), A = rot (0..255)
;   Preserves: XIX, IZ
; ---------------------------------------------------------------------------
; Fast same-metatile step (+8 or -8) for _ngpc_raycast_3tile_x_rot Probes 2 & 3
;   Inputs: WA = fallback x, BC = step (+8 or -8)
;   Cache in caller frame (+4 for ret): (xsp+10)=tile_ptr (4B), (xsp+14)=rx (u8, 0..11 or 0xFF)
hx_step_consty:
        cp      bc,8
        j       eq,hxs_p8
        cp      bc,-8
        j       ne,hx_eval_consty
        ld      l,(xsp+14)
        dec     1,l
        cp      l,11
        j       uge,hx_eval_consty
        ld      (xsp+14),l
        ld      xhl,(xsp+10)
        sub     xhl,2
        ld      (xsp+10),xhl
        ld      de,(xhl)
        j       hxc_eval_tile
hxs_p8:
        ld      l,(xsp+14)
        cp      l,11
        j       uge,hx_eval_consty
        inc     1,l
        ld      (xsp+14),l
        ld      xhl,(xsp+10)
        add     xhl,2
        ld      (xsp+10),xhl
        ld      de,(xhl)
        j       hxc_eval_tile

hx_eval_consty:
        ldb     (xsp+14),0
        cp      wa,0
        j       ge,hxc_x_ge0
        ld      wa,0
        ldb     (xsp+14),0xFF
        j       hxc_x_ok
hxc_x_ge0:
        ld      hl,(xix+0x1C)
        dec     1,hl
        cp      wa,hl
        j       le,hxc_x_ok
        ld      wa,hl
        ldb     (xsp+14),0xFF
hxc_x_ok:
        srl     3,wa                    ; tx
        cp      wa,256
        j       uge,hxc_div_slow
        extz    xwa
        ld      xhl,_g_sn_rem12_lut256
        add     xhl,xwa
        ld      d,(xhl)                 ; D = rx (0..11)
        ld      xhl,_g_sn_div12_lut256
        add     xhl,xwa
        ld      a,(xhl)
        extz    wa                      ; WA = mx
        j       hxc_div_done
hxc_div_slow:
        extz    xwa
        ld      bc,12
        div     xwa,bc                  ; WA = mx, QWA = rx (0..11)
        ld      hl,qwa
        ld      d,l                     ; D = rx (0..11)
hxc_div_done:

        extz    xwa
        ld      xiy,(xsp+4)             ; grid_row_ptr (no multiply!)
        add     xiy,xwa
        ld      a,(xiy)                 ; mid
        extz    wa
        ld      hl,144
        mul     xhl,wa                  ; XHL = mid * 144

        ld      a,(xsp+8)               ; ry12
        add     a,d                     ; + rx
        extz    wa
        extz    xwa
        add     xhl,xwa
        add     xhl,xhl
        ld      xwa,(xix+0x08)
        add     xhl,xwa
        cpb     (xsp+14),0xFF
        j       eq,hxc_no_cache
        ld      (xsp+10),xhl            ; cache tile_ptr
        ld      (xsp+14),d              ; cache rx (0..11)
hxc_no_cache:
        ld      de,(xhl)                ; DE = tile
hxc_eval_tile:

        ld      bc,de
        and     bc,0x03FF               ; tile_id
        ld      a,(xsp+9)               ; row = cy & 7
        extz    wa
        bit     3,d                     ; VFLIP (0x0800)?
        j       eq,hxc_row_ok
        ld      hl,7
        sub     hl,wa
        ld      wa,hl
hxc_row_ok:
        ld      hl,bc
        sll     3,hl
        add     hl,wa
        extz    xhl
        ld      xiy,(xix)
        add     xhl,xiy
        ld      a,(xhl)
        and     a,0x0F
        j       eq,hxc_ret0             ; h==0: skip shifts/exts, semisolid, HFLIP, and tile_rot!
        sll     4,a
        sra     4,a
        exts    wa                      ; WA = sign_ext4(lo nibble)
        cp      wa,0xFFF8
        j       ne,hxc_chk_ss
        ld      wa,8
hxc_chk_ss:
        ld      hl,iz
        bit     7,l
        j       eq,hxc_chk_hf
        push    wa
        push    de
        ld      hl,bc
        srl     3,hl
        extz    xhl
        add     xhl,xhl
        ld      xiy,(xix+0x14)
        add     xhl,xiy
        ld      de,(xhl)
        ld      a,c
        and     a,7
        add     a,a
        cp      a,0
        j       eq,hxc_ss_nosft
        srl     a,de
hxc_ss_nosft:
        and     de,1
        cp      de,0
        pop     de
        pop     wa
        j       eq,hxc_chk_hf
hxc_ret0:
        ld      hl,0
        ret
hxc_chk_hf:
        bit     2,d                     ; HFLIP (0x0400)?
        j       eq,hxc_do_rot
        cp      wa,8
        j       eq,hxc_do_rot
        cp      wa,0
        j       le,hxc_hf_neg
        sub     wa,8
        j       hxc_do_rot
hxc_hf_neg:
        add     wa,8
hxc_do_rot:
        ld      qiz,wa
        ld      hl,bc
        extz    xhl
        ld      xiy,(xix+0x04)
        add     xhl,xiy
        ld      a,(xhl)
        bit     3,d                     ; VFLIP (0x0800)?
        j       eq,hxc_rot_hf
        ld      l,0x80
        sub     l,a
        ld      a,l
hxc_rot_hf:
        bit     2,d                     ; HFLIP (0x0400)?
        j       eq,hxc_ret
        ld      l,0
        sub     l,a
        ld      a,l
hxc_ret:
        ld      hl,qiz
        ret

; ---------------------------------------------------------------------------
; sn_s16 ngpc_raycast_3tile_x_rot(SnTerrainCtx *ctx, sn_s16 primary,
;                                 sn_s16 secondary, sn_u16 flags,
;                                 sn_s16 dir, sn_u8 *out_rot)
;   After push XIZ (+4) + sub XSP,12 (+16):
;     (xsp+0)=grid_row_ptr (4B), (xsp+4)=ry12 (u8), (xsp+5)=row (u8),
;     (xsp+6)=cached_tile_ptr (4B), (xsp+10)=cached_rx (u8)
;     (xsp+20)=ctx, (xsp+24)=primary, (xsp+26)=secondary,
;     (xsp+28)=flags, (xsp+30)=dir, (xsp+32)=out_rot
; ---------------------------------------------------------------------------
_ngpc_raycast_3tile_x_rot:
        push    xiz
        lda     xsp,xsp-12
        ld      xde,(xsp+20)            ; ctx
        ldb     (xde+0x1C),1            ; ctx->last_rot_valid = 1
        ld      xix,(xde)               ; XIX = ctx->map
        ld      iz,(xsp+28)             ; IZ = flags

        ; Precompute clamped cy -> grid_row_ptr, ry12, row ONCE
        ld      wa,(xsp+26)             ; secondary (y)
        cp      wa,0
        j       ge,rx3_y_ge0
        ld      wa,0
        j       rx3_y_ok
rx3_y_ge0:
        ld      hl,(xix+0x1E)
        dec     1,hl
        cp      wa,hl
        j       le,rx3_y_ok
        ld      wa,hl
rx3_y_ok:
        ld      l,a
        and     l,7
        ld      (xsp+5),l               ; row = cy & 7
        srl     3,wa                    ; ty
        cp      wa,256
        j       uge,rx3_div_slow
        extz    xwa
        ld      xhl,_g_sn_rem12_lut256
        add     xhl,xwa
        ld      e,(xhl)                 ; E = ry (0..11)
        ld      xhl,_g_sn_div12_lut256
        add     xhl,xwa
        ld      a,(xhl)
        extz    wa
        ld      bc,wa                   ; BC = my
        j       rx3_div_done
rx3_div_slow:
        extz    xwa
        ld      bc,12
        div     xwa,bc                  ; WA = my, QWA = ry (0..11)
        ld      bc,wa                   ; BC = my
        ld      hl,qwa
        ld      e,l                     ; E = ry (0..11)
rx3_div_done:
        ld      a,e
        add     a,a                     ; 2*ry
        add     a,e                     ; 3*ry
        sll     2,a                     ; 12*ry (0..132)
        ld      (xsp+4),a               ; ry12

        ld      wa,bc
        ld      hl,(xix+0x18)           ; level_w_meta
        mul     xwa,hl                  ; XWA = my * level_w_meta
        ld      hl,iz
        bit     0,l
        j       eq,rx3_front
        ld      xiy,(xix+0x10)
        j       rx3_grid_ok
rx3_front:
        ld      xiy,(xix+0x0C)
rx3_grid_ok:
        add     xiy,xwa
        ld      (xsp+0),xiy             ; grid_row_ptr

        ; Probe 1: x = primary
        ld      wa,(xsp+24)
        cal     hx_eval_consty
        cp      hl,0
        j       eq,rx3_h0
        cp      hl,8
        j       eq,rx3_h8
        ld      xde,(xsp+32)
        or      xde,xde
        j       eq,rx3_p1_nr
        ld      (xde),a
rx3_p1_nr:
        ld      bc,0
        j       rx3_ret_partial

rx3_h0:
        ld      bc,(xsp+30)
        ld      wa,(xsp+24)
        add     wa,bc
        cal     hx_step_consty
        cp      hl,0
        j       eq,rx3_h0_h0
        ld      xde,(xsp+32)
        or      xde,xde
        j       eq,rx3_h0_nr
        ld      (xde),a
rx3_h0_nr:
        cp      hl,8
        j       ne,rx3_h0_part
        ld      de,(xsp+24)
        and     de,7
        ld      hl,(xsp+30)
        cp      hl,0
        j       le,rx3_h0_8n
        ld      hl,7
        sub     hl,de
        j       rx3_done
rx3_h0_8n:
        ld      hl,de
        j       rx3_done
rx3_h0_part:
        ld      bc,8
        j       rx3_ret_partial

rx3_h0_h0:
        ld      bc,(xsp+30)
        ld      wa,bc
        add     wa,wa
        add     wa,(xsp+24)
        cal     hx_step_consty
        cp      hl,0
        j       ne,rx3_h00_hit
        ld      xde,(xsp+20)
        ldb     (xde+0x1C),0
        ld      de,(xsp+24)
        and     de,7
        ld      hl,(xsp+30)
        cp      hl,0
        j       le,rx3_miss_n
        ld      hl,24
        sub     hl,de
        j       rx3_done
rx3_miss_n:
        ld      hl,de
        add     hl,17
        j       rx3_done
rx3_h00_hit:
        ld      xde,(xsp+32)
        or      xde,xde
        j       eq,rx3_h00_nr
        ld      (xde),a
rx3_h00_nr:
        cp      hl,8
        j       ne,rx3_h00_part
        ld      de,(xsp+24)
        and     de,7
        ld      hl,(xsp+30)
        cp      hl,0
        j       le,rx3_h00_8n
        ld      hl,15
        sub     hl,de
        j       rx3_done
rx3_h00_8n:
        ld      hl,de
        add     hl,8
        j       rx3_done
rx3_h00_part:
        ld      bc,16
        j       rx3_ret_partial

rx3_h8:
        ld      xde,(xsp+32)
        or      xde,xde
        j       eq,rx3_h8_nr1
        ld      (xde),a
rx3_h8_nr1:
        ld      bc,(xsp+30)
        ld      wa,(xsp+24)
        sub     wa,bc
        neg     bc
        cal     hx_step_consty
        cp      hl,8
        j       eq,rx3_h8_h8
        cp      hl,0
        j       ne,rx3_h8_part
        ld      de,(xsp+24)
        and     de,7
        ld      hl,(xsp+30)
        cp      hl,0
        j       le,rx3_h8_0n
        ld      hl,-1
        sub     hl,de
        j       rx3_done
rx3_h8_0n:
        ld      hl,de
        sub     hl,8
        j       rx3_done
rx3_h8_part:
        ld      xde,(xsp+32)
        or      xde,xde
        j       eq,rx3_h8_pnr
        ld      (xde),a
rx3_h8_pnr:
        ld      bc,-8
        j       rx3_ret_partial

rx3_h8_h8:
        ld      xde,(xsp+32)
        or      xde,xde
        j       eq,rx3_h88_nr2
        ld      (xde),a
rx3_h88_nr2:
        ld      bc,(xsp+30)
        ld      wa,(xsp+24)
        sub     wa,bc
        sub     wa,bc
        neg     bc
        cal     hx_step_consty
        cp      hl,8
        j       ne,rx3_h88_not8
        ld      xde,(xsp+32)
        or      xde,xde
        j       eq,rx3_h88_nr3
        ld      (xde),a
rx3_h88_nr3:
        ld      de,(xsp+24)
        and     de,7
        ld      hl,(xsp+30)
        cp      hl,0
        j       le,rx3_h88_8n
        ld      hl,-17
        sub     hl,de
        j       rx3_done
rx3_h88_8n:
        ld      hl,de
        sub     hl,24
        j       rx3_done
rx3_h88_not8:
        cp      hl,0
        j       ne,rx3_h88_part
        ld      de,(xsp+24)
        and     de,7
        ld      hl,(xsp+30)
        cp      hl,0
        j       le,rx3_h88_0n
        ld      hl,-9
        sub     hl,de
        j       rx3_done
rx3_h88_0n:
        ld      hl,de
        sub     hl,16
        j       rx3_done
rx3_h88_part:
        ld      xde,(xsp+32)
        or      xde,xde
        j       eq,rx3_h88_pnr
        ld      (xde),a
rx3_h88_pnr:
        ld      bc,-16

rx3_ret_partial:
        ld      de,(xsp+24)
        and     de,7
        cp      hl,0
        j       le,rx3_rp_neg
        dec     1,hl
        sub     hl,de
        add     hl,bc
        j       rx3_done
rx3_rp_neg:
        add     hl,de
        add     hl,bc
rx3_done:
        lda     xsp,xsp+12
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; Internal register helper: dof_emit_cells
;   Inputs:
;     (xsp+4) = ox (s16), (xsp+6) = oy (s16) [scratch, may be overwritten]
;     B = ocnt (1..64), C = idx (0..63), QB = fl1, QC = vtile
;     XDE = &g_shadow_oam[idx*4], XHL = &g_shadow_pal[idx]
;     XIX = cell_dx, XIY = cell_dy, XIZ = cell_pal
;   Outputs:
;     C = updated idx, XDE/XHL updated in lockstep
; ---------------------------------------------------------------------------
dof_emit_cells:
        ld      a,qb                    ; fl1
        bit     6,a                     ; VFLIP?
        j       ne,dof_vf_dispatch
        bit     7,a                     ; HFLIP?
        j       ne,dof_hf_entry

        ; Single-cell fast path (!HFLIP, !VFLIP, ocnt == 1): skips tier checks & loop overhead
        cp      b,1
        j       ne,dof_fn_multi
        ld      a,(xix)
        exts    wa
        add     wa,(xsp+4)
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,dof_s1_ret
        ld      a,(xiy)
        exts    wa
        add     wa,(xsp+6)
        ld      (xde+3),a
        add     wa,7
        cp      wa,127
        j       uge,dof_s1_ret
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz)
        ld      (xhl+),a
        inc     1,c
dof_s1_ret:
        ret

dof_fn_multi:
        ; Fast-path (!HFLIP, !VFLIP): exact per-sprite Y endpoints + verified X tiers
        ;   ocnt<=6:  dx[-16..12] -> on-screen ox[9..147], total-off ox[-19..175]
        ;   ocnt<=9:  dx[-24..16] -> on-screen ox[17..143], total-off ox[-23..183]
        ;   ocnt>9:   dx[-24..18] -> on-screen ox[17..141], total-off ox[-25..183]
        ;   Y check: ocnt<=9 exact monotonic dy[0]..dy[b-1] -> on-screen oy+dy[0]>=-7 && oy+dy[b-1]<=119
        ;                                                      total-off oy+dy[0]>119 || oy+dy[b-1]<-7
        ;            ocnt>9 overshoot (14, 1)               -> on-screen oy+dy[0]>=7 && oy+dy[b-1]<=118
        ;                                                      total-off oy+dy[0]>133 || oy+dy[b-1]<-8
        cp      b,6
        j       ugt,dof_fn_gt6
        ld      wa,(xsp+4)
        sub     wa,9
        cp      wa,139
        j       ult,dof_fn_y9_xok
        ld      wa,(xsp+4)
        add     wa,19
        cp      wa,195
        j       uge,dof_ret
        j       dof_fn_y9_xclip
dof_fn_gt6:
        cp      b,9
        j       ugt,dof_fn_gt9
        ld      wa,(xsp+4)
        sub     wa,17
        cp      wa,127
        j       ult,dof_fn_y9_xok
        ld      wa,(xsp+4)
        add     wa,23
        cp      wa,207
        j       uge,dof_ret
dof_fn_y9_xclip:
        ; X partially clips; check Y total-offscreen or Y fully on-screen (X-clip-only loop!)
        ld      a,(xiy)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,119
        j       gt,dof_ret
        cp      wa,-7
        j       lt,dof_fn_y9_xc_chk_top
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,119
        j       le,dof_nx_init
        j       dof_norm_init
dof_fn_y9_xc_chk_top:
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,-7
        j       lt,dof_ret
        j       dof_norm_init
dof_fn_y9_xok:
        ; X guaranteed on-screen; check Y total-offscreen, fully on-screen, or Y-clip-only!
        ld      a,(xiy)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,119
        j       gt,dof_ret
        cp      wa,-7
        j       lt,dof_fn_y9_xo_chk_top
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,119
        j       le,dof_fn_go
        j       dof_ny_init
dof_fn_y9_xo_chk_top:
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,-7
        j       lt,dof_ret
        j       dof_ny_init
dof_fn_gt9:
        ld      wa,(xsp+4)
        sub     wa,17
        cp      wa,125
        j       ult,dof_fn_gt9_xok
        ld      wa,(xsp+4)
        add     wa,25
        cp      wa,209
        j       uge,dof_ret
        ; X partially clips (ocnt>9): check Y total-offscreen or Y fully on-screen
        ld      a,(xiy)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,133
        j       gt,dof_ret
        cp      wa,7
        j       lt,dof_fn_gt9_xc_top
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,118
        j       le,dof_nx_init
        j       dof_norm_init
dof_fn_gt9_xc_top:
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,-8
        j       lt,dof_ret
        j       dof_norm_init
dof_fn_gt9_xok:
        ; X guaranteed on-screen (ocnt>9): check Y total-offscreen, fully on-screen, or Y-clip-only!
        ld      a,(xiy)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,133
        j       gt,dof_ret
        cp      wa,7
        j       lt,dof_fn_gt9_xo_top
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,118
        j       le,dof_fn_go
        j       dof_ny_init
dof_fn_gt9_xo_top:
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,-8
        j       lt,dof_ret
        j       dof_ny_init
dof_fn_go:
        ld      a,c
        add     a,b
        cp      a,65
        j       ult,dof_fn_nc
        ld      b,64
        sub     b,c
        ld      a,64
dof_fn_nc:
        ld      c,(xsp+4)               ; C = (u8)ox
        ld      (xsp+4),a               ; save final idx = min(64, old_c + ocnt)
        ld      a,qb
        ld      w,a                     ; W = fl1
        ld      a,(xsp+6)
        ld      qb,a                    ; QB = (u8)oy
        srl     1,b
        j       nc,dof_fast_norm2
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        add     a,qb
        ld      (xde+3),a
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        cp      b,0
        j       eq,dof_fn_done
dof_fast_norm2:
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        add     a,qb
        ld      (xde+3),a
        ld      a,(xiz+)
        ld      (xhl+),a
        ld      a,qc
        ld      (xde+4),wa
        inc     1,qc
        ld      a,(xix+)
        add     a,c
        ld      (xde+6),a
        ld      a,(xiy+)
        add     a,qb
        ld      (xde+7),a
        inc     8,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        dec     1,b
        j       ne,dof_fast_norm2
dof_fn_done:
        ld      c,(xsp+4)
        ret

dof_ny_init:
        ; (!HF, !VF) Y-clip-only loop (X guaranteed on-screen for all cells)
        ld      wa,(xsp+6)
        ld      qwa,wa                  ; QWA = oy
        ld      a,c
        add     a,b
        cp      a,65
        j       uge,dof_ny_loop
dof_ny_nc_loop:
        ld      a,(xiy+)
        exts    wa
        add     wa,qwa
        ld      (xde+3),a
        add     wa,7
        cp      wa,127
        j       uge,dof_ny_nc_skip
        ld      a,(xix+)
        add     a,(xsp+4)
        ld      (xde+2),a
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        inc     1,c
        inc     1,qc
        dec     1,b
        j       ne,dof_ny_nc_loop
        ret
dof_ny_nc_skip:
        inc     1,xix
        inc     1,xiz
        inc     1,qc
        dec     1,b
        j       ne,dof_ny_nc_loop
        ret
dof_ny_loop:
        ld      a,(xiy+)
        exts    wa
        add     wa,qwa
        ld      (xde+3),a
        add     wa,7
        cp      wa,127
        j       uge,dof_ny_skip
        ld      a,(xix+)
        add     a,(xsp+4)
        ld      (xde+2),a
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        inc     1,c
        cp      c,0x40
        j       uge,dof_ret
        inc     1,qc
        dec     1,b
        j       ne,dof_ny_loop
        ret
dof_ny_skip:
        inc     1,xix
        inc     1,xiz
        inc     1,qc
        dec     1,b
        j       ne,dof_ny_loop
        ret

dof_nx_init:
        ; (!HF, !VF) X-clip-only loop (Y guaranteed on-screen for all cells)
        ld      wa,(xsp+4)
        ld      qwa,wa                  ; QWA = ox
        ld      a,c
        add     a,b
        cp      a,65
        j       uge,dof_nx_loop
dof_nx_nc_loop:
        ld      a,(xix+)
        exts    wa
        add     wa,qwa
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,dof_nx_nc_skip
        ld      a,(xiy+)
        add     a,(xsp+6)
        ld      (xde+3),a
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        inc     1,c
        inc     1,qc
        dec     1,b
        j       ne,dof_nx_nc_loop
        ret
dof_nx_nc_skip:
        inc     1,xiy
        inc     1,xiz
        inc     1,qc
        dec     1,b
        j       ne,dof_nx_nc_loop
        ret
dof_nx_loop:
        ld      a,(xix+)
        exts    wa
        add     wa,qwa
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,dof_nx_skip
        ld      a,(xiy+)
        add     a,(xsp+6)
        ld      (xde+3),a
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        inc     1,c
        cp      c,0x40
        j       uge,dof_ret
        inc     1,qc
        dec     1,b
        j       ne,dof_nx_loop
        ret
dof_nx_skip:
        inc     1,xiy
        inc     1,xiz
        inc     1,qc
        dec     1,b
        j       ne,dof_nx_loop
        ret

dof_norm_init:
        ld      wa,(xsp+4)
        ld      qwa,wa                  ; QWA = ox
dof_norm_loop:
        ld      a,(xix+)
        exts    wa
        add     wa,qwa
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,dof_norm_skip_x
        ld      a,(xiy+)
        exts    wa
        add     wa,(xsp+6)
        ld      (xde+3),a
        add     wa,7
        cp      wa,127
        j       uge,dof_norm_skip_y
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        inc     1,c
        cp      c,0x40
        j       uge,dof_ret
        inc     1,qc
        dec     1,b
        j       ne,dof_norm_loop
        ret
dof_norm_skip_x:
        inc     1,xiy
dof_norm_skip_y:
        inc     1,xiz
        inc     1,qc
        dec     1,b
        j       ne,dof_norm_loop
dof_ret:
        ret

dof_hf_entry:
        ld      wa,(xsp+4)
        sub     wa,8
        ld      (xsp+4),wa

        ; Single-cell fast path (HFLIP, !VFLIP, ocnt == 1)
        cp      b,1
        j       ne,dof_fh_multi
        ld      a,(xix)
        exts    wa
        neg     wa
        add     wa,(xsp+4)
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,dof_sh1_ret
        ld      a,(xiy)
        exts    wa
        add     wa,(xsp+6)
        ld      (xde+3),a
        add     wa,7
        cp      wa,127
        j       uge,dof_sh1_ret
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz)
        ld      (xhl+),a
        inc     1,c
dof_sh1_ret:
        ret

dof_fh_multi:
        ; Fast-path (HFLIP, !VFLIP): ox_h = ox - 8, exact per-sprite Y endpoints + verified X tiers
        ;   ocnt<=6: on-screen ox_h[5..143],  total-off ox_h[-23..171]
        ;   ocnt<=9: on-screen ox_h[9..135],  total-off ox_h[-31..175]
        ;   ocnt>9:  on-screen ox_h[11..135], total-off ox_h[-31..177]
        cp      b,6
        j       ugt,dof_fh_gt6
        ld      wa,(xsp+4)
        sub     wa,5
        cp      wa,139
        j       ult,dof_fh_y9_xok
        ld      wa,(xsp+4)
        add     wa,23
        cp      wa,195
        j       uge,dof_ret
        j       dof_fh_y9_xclip
dof_fh_gt6:
        cp      b,9
        j       ugt,dof_fh_gt9
        ld      wa,(xsp+4)
        sub     wa,9
        cp      wa,127
        j       ult,dof_fh_y9_xok
        ld      wa,(xsp+4)
        add     wa,31
        cp      wa,207
        j       uge,dof_ret
dof_fh_y9_xclip:
        ld      a,(xiy)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,119
        j       gt,dof_ret
        cp      wa,-7
        j       lt,dof_fh_y9_xc_top
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,119
        j       le,dof_hx_init
        j       dof_hf_init
dof_fh_y9_xc_top:
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,-7
        j       lt,dof_ret
        j       dof_hf_init
dof_fh_y9_xok:
        ld      a,(xiy)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,119
        j       gt,dof_ret
        cp      wa,-7
        j       lt,dof_fh_y9_xo_top
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,119
        j       le,dof_fh_go
        j       dof_hy_init
dof_fh_y9_xo_top:
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,-7
        j       lt,dof_ret
        j       dof_hy_init
dof_fh_gt9:
        ld      wa,(xsp+4)
        sub     wa,11
        cp      wa,125
        j       ult,dof_fh_gt9_xok
        ld      wa,(xsp+4)
        add     wa,31
        cp      wa,209
        j       uge,dof_ret
        ld      a,(xiy)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,133
        j       gt,dof_ret
        cp      wa,7
        j       lt,dof_fh_gt9_xc_top
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,118
        j       le,dof_hx_init
        j       dof_hf_init
dof_fh_gt9_xc_top:
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,-8
        j       lt,dof_ret
        j       dof_hf_init
dof_fh_gt9_xok:
        ld      a,(xiy)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,133
        j       gt,dof_ret
        cp      wa,7
        j       lt,dof_fh_gt9_xo_top
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,118
        j       le,dof_fh_go
        j       dof_hy_init
dof_fh_gt9_xo_top:
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        add     wa,(xsp+6)
        cp      wa,-8
        j       lt,dof_ret
        j       dof_hy_init
dof_fh_go:
        ld      a,c
        add     a,b
        cp      a,65
        j       ult,dof_fh_nc
        ld      b,64
        sub     b,c
        ld      a,64
dof_fh_nc:
        ld      c,(xsp+4)               ; C = (u8)(ox - 8)
        ld      (xsp+4),a               ; save final idx = min(64, old_c + ocnt)
        ld      a,qb
        ld      w,a                     ; W = fl1
        ld      a,(xsp+6)
        ld      qb,a                    ; QB = (u8)oy
        srl     1,b
        j       nc,dof_fast_hf2
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        neg     a
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        add     a,qb
        ld      (xde+3),a
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        cp      b,0
        j       eq,dof_fh_done
dof_fast_hf2:
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        neg     a
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        add     a,qb
        ld      (xde+3),a
        ld      a,(xiz+)
        ld      (xhl+),a
        ld      a,qc
        ld      (xde+4),wa
        inc     1,qc
        ld      a,(xix+)
        neg     a
        add     a,c
        ld      (xde+6),a
        ld      a,(xiy+)
        add     a,qb
        ld      (xde+7),a
        inc     8,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        dec     1,b
        j       ne,dof_fast_hf2
dof_fh_done:
        ld      c,(xsp+4)
        ret

dof_hy_init:
        ; (HF, !VF) Y-clip-only loop (X guaranteed on-screen)
        ld      wa,(xsp+6)
        ld      qwa,wa                  ; QWA = oy
dof_hy_loop:
        ld      a,(xiy+)
        exts    wa
        add     wa,qwa
        ld      (xde+3),a
        add     wa,7
        cp      wa,127
        j       uge,dof_hy_skip
        ld      a,(xix+)
        neg     a
        add     a,(xsp+4)
        ld      (xde+2),a
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        inc     1,c
        cp      c,0x40
        j       uge,dof_ret
        inc     1,qc
        dec     1,b
        j       ne,dof_hy_loop
        ret
dof_hy_skip:
        inc     1,xix
        inc     1,xiz
        inc     1,qc
        dec     1,b
        j       ne,dof_hy_loop
        ret

dof_hx_init:
        ; (HF, !VF) X-clip-only loop (Y guaranteed on-screen)
        ld      wa,(xsp+4)
        ld      qwa,wa                  ; QWA = ox_h
dof_hx_loop:
        ld      a,(xix+)
        exts    wa
        neg     wa
        add     wa,qwa
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,dof_hx_skip
        ld      a,(xiy+)
        add     a,(xsp+6)
        ld      (xde+3),a
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        inc     1,c
        cp      c,0x40
        j       uge,dof_ret
        inc     1,qc
        dec     1,b
        j       ne,dof_hx_loop
        ret
dof_hx_skip:
        inc     1,xiy
        inc     1,xiz
        inc     1,qc
        dec     1,b
        j       ne,dof_hx_loop
        ret

dof_hf_init:
        ld      wa,(xsp+4)
        ld      qwa,wa                  ; QWA = ox_h
dof_hf_loop:
        ld      a,(xix+)
        exts    wa
        neg     wa
        add     wa,qwa
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,dof_hf_skip_x
        ld      a,(xiy+)
        exts    wa
        add     wa,(xsp+6)
        ld      (xde+3),a
        add     wa,7
        cp      wa,127
        j       uge,dof_hf_skip_y
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        inc     1,c
        cp      c,0x40
        j       uge,dof_ret
        inc     1,qc
        dec     1,b
        j       ne,dof_hf_loop
        ret
dof_hf_skip_x:
        inc     1,xiy
dof_hf_skip_y:
        inc     1,xiz
        inc     1,qc
        dec     1,b
        j       ne,dof_hf_loop
        ret

dof_vf_dispatch:
        ld      wa,(xsp+6)
        sub     wa,8
        ld      (xsp+6),wa
        ld      a,qb
        bit     7,a
        j       ne,dof_vhf_entry

        ; Fast-path (!HFLIP, VFLIP): oy_v = oy - 8, exact per-sprite Y endpoints + total-offscreen reject
        cp      b,6
        j       ugt,dof_fv_gt6
        ld      wa,(xsp+4)
        sub     wa,9
        cp      wa,139
        j       uge,dof_fv_y9_rej
        j       dof_fv_y9
dof_fv_gt6:
        cp      b,9
        j       ugt,dof_fv_gt9
        ld      wa,(xsp+4)
        sub     wa,17
        cp      wa,127
        j       uge,dof_fv_y9_rej
dof_fv_y9:
        ld      a,(xiy)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        cp      wa,-7
        j       lt,dof_ret
        cp      wa,119
        j       gt,dof_fv_y9_bot
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        cp      wa,-7
        j       lt,dof_vf_init
        j       dof_fv_go
dof_fv_y9_bot:
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        cp      wa,119
        j       gt,dof_ret
        j       dof_vf_init
dof_fv_y9_rej:
        ld      a,(xiy)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        cp      wa,-7
        j       lt,dof_ret
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        cp      wa,119
        j       gt,dof_ret
        j       dof_vf_init
dof_fv_gt9:
        ld      wa,(xsp+4)
        sub     wa,17
        cp      wa,125
        j       uge,dof_vf_init
        ld      a,(xiy)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        cp      wa,-21
        j       lt,dof_ret
        cp      wa,105
        j       gt,dof_fv_gt9_bot
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        cp      wa,-6
        j       lt,dof_vf_init
        j       dof_fv_go
dof_fv_gt9_bot:
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        cp      wa,120
        j       gt,dof_ret
        j       dof_vf_init
dof_fv_go:
        ld      a,c
        add     a,b
        cp      a,65
        j       ult,dof_fv_nc
        ld      b,64
        sub     b,c
        ld      a,64
dof_fv_nc:
        ld      c,(xsp+4)               ; C = (u8)ox
        ld      (xsp+4),a               ; save final idx = min(64, old_c + ocnt)
        ld      a,qb
        ld      w,a                     ; W = fl1
        ld      a,(xsp+6)
        ld      qb,a                    ; QB = (u8)(oy - 8)
        srl     1,b
        j       nc,dof_fast_vf2
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        neg     a
        add     a,qb
        ld      (xde+3),a
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        cp      b,0
        j       eq,dof_fv_done
dof_fast_vf2:
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        neg     a
        add     a,qb
        ld      (xde+3),a
        ld      a,(xiz+)
        ld      (xhl+),a
        ld      a,qc
        ld      (xde+4),wa
        inc     1,qc
        ld      a,(xix+)
        add     a,c
        ld      (xde+6),a
        ld      a,(xiy+)
        neg     a
        add     a,qb
        ld      (xde+7),a
        inc     8,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        dec     1,b
        j       ne,dof_fast_vf2
dof_fv_done:
        ld      c,(xsp+4)
        ret

dof_vf_init:
        ld      wa,(xsp+4)
        ld      qwa,wa                  ; QWA = ox
dof_vf_loop:
        ld      a,(xix+)
        exts    wa
        add     wa,qwa
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,dof_vf_skip_x
        ld      a,(xiy+)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        ld      (xde+3),a
        add     wa,7
        cp      wa,127
        j       uge,dof_vf_skip_y
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        inc     1,c
        cp      c,0x40
        j       uge,dof_ret
        inc     1,qc
        dec     1,b
        j       ne,dof_vf_loop
        ret
dof_vf_skip_x:
        inc     1,xiy
dof_vf_skip_y:
        inc     1,xiz
        inc     1,qc
        dec     1,b
        j       ne,dof_vf_loop
        ret

dof_vhf_entry:
        ld      wa,(xsp+4)
        sub     wa,8
        ld      (xsp+4),wa
        ; Fast-path (HFLIP, VFLIP): ox_h = ox - 8, oy_v = oy - 8
        cp      b,6
        j       ugt,dof_fvh_gt6
        ld      wa,(xsp+4)
        sub     wa,5
        cp      wa,139
        j       uge,dof_fvh_y9_rej
        j       dof_fvh_y9
dof_fvh_gt6:
        cp      b,9
        j       ugt,dof_vhf_init
        ld      wa,(xsp+4)
        sub     wa,9
        cp      wa,127
        j       uge,dof_fvh_y9_rej
dof_fvh_y9:
        ld      a,(xiy)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        cp      wa,-7
        j       lt,dof_ret
        cp      wa,119
        j       gt,dof_fvh_y9_bot
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        cp      wa,-7
        j       lt,dof_vhf_init
        j       dof_fvh_go
dof_fvh_y9_bot:
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        cp      wa,119
        j       gt,dof_ret
        j       dof_vhf_init
dof_fvh_y9_rej:
        ld      a,(xiy)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        cp      wa,-7
        j       lt,dof_ret
        ld      a,b
        dec     1,a
        extz    wa
        extz    xwa
        add     xwa,xiy
        ld      a,(xwa)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        cp      wa,119
        j       gt,dof_ret
        j       dof_vhf_init
dof_fvh_go:
        ld      a,c
        add     a,b
        cp      a,65
        j       ult,dof_fvh_nc
        ld      b,64
        sub     b,c
        ld      a,64
dof_fvh_nc:
        ld      c,(xsp+4)               ; C = (u8)(ox - 8)
        ld      (xsp+4),a               ; save final idx = min(64, old_c + ocnt)
        ld      a,qb
        ld      w,a                     ; W = fl1
        ld      a,(xsp+6)
        ld      qb,a                    ; QB = (u8)(oy - 8)
        srl     1,b
        j       nc,dof_fast_vhf2
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        neg     a
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        neg     a
        add     a,qb
        ld      (xde+3),a
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        cp      b,0
        j       eq,dof_fvh_done
dof_fast_vhf2:
        ld      a,qc
        ld      (xde),wa
        inc     1,qc
        ld      a,(xix+)
        neg     a
        add     a,c
        ld      (xde+2),a
        ld      a,(xiy+)
        neg     a
        add     a,qb
        ld      (xde+3),a
        ld      a,(xiz+)
        ld      (xhl+),a
        ld      a,qc
        ld      (xde+4),wa
        inc     1,qc
        ld      a,(xix+)
        neg     a
        add     a,c
        ld      (xde+6),a
        ld      a,(xiy+)
        neg     a
        add     a,qb
        ld      (xde+7),a
        inc     8,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        dec     1,b
        j       ne,dof_fast_vhf2
dof_fvh_done:
        ld      c,(xsp+4)
        ret

dof_vhf_init:
        ld      wa,(xsp+4)
        ld      qwa,wa                  ; QWA = ox_h
dof_vhf_loop:
        ld      a,(xix+)
        exts    wa
        neg     wa
        add     wa,qwa
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,dof_vhf_skip_x
        ld      a,(xiy+)
        exts    wa
        neg     wa
        add     wa,(xsp+6)
        ld      (xde+3),a
        add     wa,7
        cp      wa,127
        j       uge,dof_vhf_skip_y
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      a,(xiz+)
        ld      (xhl+),a
        inc     1,c
        cp      c,0x40
        j       uge,dof_ret
        inc     1,qc
        dec     1,b
        j       ne,dof_vhf_loop
        ret
dof_vhf_skip_x:
        inc     1,xiy
dof_vhf_skip_y:
        inc     1,xiz
        inc     1,qc
        dec     1,b
        j       ne,dof_vhf_loop
        ret

; ---------------------------------------------------------------------------
; sn_u8 ngpc_draw_obj_fast(sn_u16 idx, const SnDrawObj *obj,
;                          sn_s16 cam_x, sn_s16 cam_y, sn_u16 no_partial)
;   Thin public wrapper around dof_emit_cells.
;   After push XIZ (+4) and lda xsp,xsp-4 (+4 -> +8):
;     (xsp+0)=ox, (xsp+2)=oy
;     (xsp+12)=idx, (xsp+14)=obj, (xsp+18)=cam_x, (xsp+20)=cam_y, (xsp+22)=no_partial
; ---------------------------------------------------------------------------
_ngpc_draw_obj_fast:
        push    xiz
        lda     xsp,xsp-4
        ld      bc,(xsp+12)             ; C = idx
        cp      c,0x40
        j       uge,dof_pub_ret
        ld      xix,(xsp+14)            ; obj
        ld      iy,(xix+4)              ; sid
        cp      iy,357                  ; sid >= NGHZ1_OBJ_SPR_COUNT?
        j       uge,dof_pub_ret
        extz    xiy
        ld      xiz,_g_spr_obj_vram_base
        add     xiz,xiy
        add     xiz,xiy
        ld      wa,(xiz)
        cp      wa,0
        j       eq,dof_pub_miss
        ld      qc,a                    ; QC = vtile
        ld      xiz,_g_nghz1_obj_frame_count
        add     xiz,xiy
        ld      b,(xiz)
        cp      b,0
        j       eq,dof_pub_ret
        ld      wa,(xix+0)
        sub     wa,(xsp+18)
        ld      (xsp+0),wa
        ld      wa,(xix+2)
        sub     wa,(xsp+20)
        ld      (xsp+2),wa
        ld      wa,(xsp+22)
        cp      wa,0
        j       eq,dof_pub_emit
        ld      a,c
        add     a,b
        cp      a,65
        j       ult,dof_pub_emit
        ld      wa,(xsp+0)
        cp      wa,12
        j       lt,dof_pub_emit
        cp      wa,148
        j       gt,dof_pub_emit
        ld      wa,(xsp+2)
        cp      wa,12
        j       lt,dof_pub_emit
        cp      wa,108
        j       gt,dof_pub_emit
        j       dof_pub_ret
dof_pub_emit:
        ld      w,(xix+6)
        ld      a,0x19
        bit     0,w
        j       eq,dof_p_nh
        or      a,0x80
dof_p_nh:
        bit     1,w
        j       eq,dof_p_nv
        or      a,0x40
dof_p_nv:
        ld      qb,a
        ld      xiz,_g_nghz1_obj_frame_start
        add     xiz,xiy
        add     xiz,xiy
        ld      wa,(xiz)
        extz    xwa
        ld      xix,_g_nghz1_obj_cell_dx
        add     xix,xwa
        ld      xiy,_g_nghz1_obj_cell_dy
        add     xiy,xwa
        ld      xiz,_g_nghz1_obj_cell_pal
        add     xiz,xwa
        ld      a,c
        extz    wa
        extz    xwa
        ld      xhl,_g_shadow_pal
        add     xhl,xwa
        sll     2,xwa
        ld      xde,_g_shadow_oam
        add     xde,xwa
        cal     dof_emit_cells
dof_pub_ret:
        ld      l,c
        lda     xsp,xsp+4
        pop     xiz
        ret
dof_pub_miss:
        ld      l,0xFF
        lda     xsp,xsp+4
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; sn_u8 ngpc_draw_obj_list(sn_u16 idx, const SnDrawObj *objs,
;                          const sn_u8 *vis_list, sn_u16 vis_cnt,
;                          sn_s16 cam_x, sn_s16 cam_y)
;   Inlined register-pipelined object list drawer (XDE=oam, XHL=pal, C=idx live).
;   After push XIZ (+4) and lda xsp,xsp-6 (+6 -> +10):
;     (xsp+0)=ox, (xsp+2)=oy, (xsp+4)=rem
;     (xsp+14)=idx, (xsp+16)=objs, (xsp+20)=vis_list, (xsp+24)=vis_cnt,
;     (xsp+26)=cam_x, (xsp+28)=cam_y
; ---------------------------------------------------------------------------
_ngpc_draw_obj_list:
        push    xiz
        lda     xsp,xsp-6
        ld      bc,(xsp+14)             ; C = idx
        ld      wa,(xsp+24)             ; vis_cnt
        cp      wa,0
        j       eq,dol_done
        cp      c,0x40
        j       uge,dol_done
        ld      (xsp+4),wa              ; rem = vis_cnt

        ; Compute XDE = g_shadow_oam + (idx << 2), XHL = g_shadow_pal + idx ONCE
        ld      a,c
        extz    wa
        extz    xwa
        ld      xhl,_g_shadow_pal
        add     xhl,xwa
        sll     2,xwa
        ld      xde,_g_shadow_oam
        add     xde,xwa

dol_loop:
        cp      c,0x40
        j       uge,dol_done
        ld      xix,(xsp+20)            ; vis_list
        ld      a,(xix+)                ; oidx = *vis_list++
        ld      (xsp+20),xix
        extz    wa
        extz    xwa
        sll     3,xwa                   ; oidx * sizeof(SnDrawObj) == oidx * 8
        ld      xix,(xsp+16)            ; objs
        add     xix,xwa                 ; XIX = &objs[oidx]

        ld      iy,(xix+4)              ; sid
        extz    xiy
        ld      xiz,_g_spr_obj_vram_base
        add     xiz,xiy
        add     xiz,xiy
        ld      wa,(xiz)                ; vbase
        cp      wa,0
        j       eq,dol_next
        ld      qc,a                    ; QC = vtile
        ld      xiz,_g_nghz1_obj_frame_count
        add     xiz,xiy
        ld      b,(xiz)                 ; B = ocnt
        cp      b,0
        j       eq,dol_next
        cp      b,1
        j       ne,dol_multi

        ; Ultra-fast inline 1-cell (!VFLIP) path: zero stack stores, zero cal/ret (Z7-X1 chains/thrust, Z1 arm)
        ld      w,(xix+6)
        bit     1,w
        j       ne,dol_multi
        ld      xiz,_g_nghz1_obj_frame_start
        add     xiz,xiy
        add     xiz,xiy
        ld      iy,(xiz)                ; IY = ostart
        extz    xiy
        ld      wa,(xix+0)
        sub     wa,(xsp+26)             ; WA = ox
        bit     0,(xix+6)
        j       ne,dol_s1_hf
        ld      qwa,wa
        ld      xiz,_g_nghz1_obj_cell_dx
        add     xiz,xiy
        ld      a,(xiz)
        exts    wa
        add     wa,qwa
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,dol_next
        ld      a,0x19
        j       dol_s1_y
dol_s1_hf:
        sub     wa,8
        ld      qwa,wa
        ld      xiz,_g_nghz1_obj_cell_dx
        add     xiz,xiy
        ld      a,(xiz)
        exts    wa
        neg     wa
        add     wa,qwa
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,dol_next
        ld      a,0x99
dol_s1_y:
        ld      qb,a                    ; QB = fl1
        ld      wa,(xix+2)
        sub     wa,(xsp+28)             ; WA = oy
        ld      qwa,wa
        ld      xiz,_g_nghz1_obj_cell_dy
        add     xiz,xiy
        ld      a,(xiz)
        exts    wa
        add     wa,qwa
        ld      (xde+3),a
        add     wa,7
        cp      wa,127
        j       uge,dol_next
        ld      wa,qbc
        ld      (xde),wa
        inc     4,xde
        ld      xiz,_g_nghz1_obj_cell_pal
        add     xiz,xiy
        ld      a,(xiz)
        ld      (xhl+),a
        inc     1,c
        j       dol_next

dol_multi:
        ; Compute ox, oy into (xsp+0), (xsp+2)
        ld      wa,(xix+0)
        sub     wa,(xsp+26)
        ld      (xsp+0),wa
        ld      wa,(xix+2)
        sub     wa,(xsp+28)
        ld      (xsp+2),wa

        ; Build fl1 into QB
        ld      w,(xix+6)
        ld      a,0x19
        bit     0,w
        j       eq,dol_no_hf
        or      a,0x80
dol_no_hf:
        bit     1,w
        j       eq,dol_no_vf
        or      a,0x40
dol_no_vf:
        ld      qb,a

        ; Load cell pointers from ostart = g_nghz1_obj_frame_start[sid]
        ld      xiz,_g_nghz1_obj_frame_start
        add     xiz,xiy
        add     xiz,xiy
        ld      wa,(xiz)
        extz    xwa
        ld      xix,_g_nghz1_obj_cell_dx
        add     xix,xwa
        ld      xiy,_g_nghz1_obj_cell_dy
        add     xiy,xwa
        ld      xiz,_g_nghz1_obj_cell_pal
        add     xiz,xwa

        cal     dof_emit_cells

dol_next:
        decb    1,(xsp+4)
        j       ne,dol_loop
dol_done:
        ld      l,c
        lda     xsp,xsp+6
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; sn_u8 ngpc_draw_obj_list_rot(sn_u16 idx, const SnDrawObj *objs,
;                              const sn_u8 *vis_list, sn_u16 vis_cnt,
;                              sn_u16 rot_off, sn_s16 cam_x, sn_s16 cam_y,
;                              sn_u16 dyn_start_idx)
;   Inlined register-pipelined rotated OAM-overflow drawer.
;   After push XIZ (+4) and lda xsp,xsp-6 (+6 -> +10):
;     (xsp+0)=ox, (xsp+2)=oy, (xsp+4)=rem
;     (xsp+14)=idx, (xsp+16)=objs, (xsp+20)=vis_list, (xsp+24)=vis_cnt,
;     (xsp+26)=rot_off, (xsp+28)=cam_x, (xsp+30)=cam_y, (xsp+32)=dyn_start_idx
; ---------------------------------------------------------------------------
_ngpc_draw_obj_list_rot:
        push    xiz
        lda     xsp,xsp-6
        ld      bc,(xsp+14)             ; C = idx
        ld      wa,(xsp+24)             ; vis_cnt
        cp      wa,0
        j       eq,dolr_done
        cp      c,0x40
        j       uge,dolr_done
        ld      (xsp+4),wa              ; rem = vis_cnt

        ; Compute XDE = g_shadow_oam + (idx << 2), XHL = g_shadow_pal + idx ONCE
        ld      a,c
        extz    wa
        extz    xwa
        ld      xhl,_g_shadow_pal
        add     xhl,xwa
        sll     2,xwa
        ld      xde,_g_shadow_oam
        add     xde,xwa

dolr_loop:
        cp      c,0x40
        j       uge,dolr_done
        ; oidx = vis_list[rot_off]; advance rot_off mod vis_cnt
        ld      wa,(xsp+26)             ; rot_off
        ld      iy,wa
        inc     1,wa
        cp      wa,(xsp+24)
        j       ult,dolr_ro_ok
        ld      wa,0
dolr_ro_ok:
        ld      (xsp+26),wa
        extz    xiy
        ld      xix,(xsp+20)            ; vis_list
        add     xix,xiy
        ld      a,(xix)                 ; oidx
        extz    wa
        extz    xwa
        sll     3,xwa                   ; oidx * 8
        ld      xix,(xsp+16)            ; objs
        add     xix,xwa                 ; XIX = &objs[oidx]

        ld      iy,(xix+4)              ; sid
        extz    xiy
        ld      xiz,_g_spr_obj_vram_base
        add     xiz,xiy
        add     xiz,xiy
        ld      wa,(xiz)                ; vbase
        cp      wa,0
        j       eq,dolr_next
        ld      qc,a                    ; QC = vtile
        ld      xiz,_g_nghz1_obj_frame_count
        add     xiz,xiy
        ld      b,(xiz)                 ; B = ocnt
        cp      b,0
        j       eq,dolr_next

        ; Compute ox, oy into (xsp+0), (xsp+2)
        ld      wa,(xix+0)
        sub     wa,(xsp+28)
        ld      (xsp+0),wa
        ld      wa,(xix+2)
        sub     wa,(xsp+30)
        ld      (xsp+2),wa

        ; no_partial check when idx > dyn_start_idx
        ld      a,c
        extz    wa
        cp      wa,(xsp+32)
        j       ule,dolr_emit
        ld      a,c
        add     a,b
        cp      a,65
        j       ult,dolr_emit
        ld      wa,(xsp+0)
        cp      wa,12
        j       lt,dolr_emit
        cp      wa,148
        j       gt,dolr_emit
        ld      wa,(xsp+2)
        cp      wa,12
        j       lt,dolr_emit
        cp      wa,108
        j       gt,dolr_emit
        j       dolr_next

dolr_emit:
        ld      w,(xix+6)
        ld      a,0x19
        bit     0,w
        j       eq,dolr_no_hf
        or      a,0x80
dolr_no_hf:
        bit     1,w
        j       eq,dolr_no_vf
        or      a,0x40
dolr_no_vf:
        ld      qb,a

        ld      xiz,_g_nghz1_obj_frame_start
        add     xiz,xiy
        add     xiz,xiy
        ld      wa,(xiz)
        extz    xwa
        ld      xix,_g_nghz1_obj_cell_dx
        add     xix,xwa
        ld      xiy,_g_nghz1_obj_cell_dy
        add     xiy,xwa
        ld      xiz,_g_nghz1_obj_cell_pal
        add     xiz,xwa

        cal     dof_emit_cells

dolr_next:
        ld      wa,(xsp+4)
        dec     1,wa
        ld      (xsp+4),wa
        cp      wa,0
        j       ne,dolr_loop
dolr_done:
        ld      l,c
        lda     xsp,xsp+6
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; void ngpc_spr_classify_objs(const SnDrawObj *objs, SnSprClassCtx *ctx)
;   Executes spr_render_prepare Step 3 Pass 1 in pure registers.
;   After push XIZ (+4):
;     (xsp+8)=objs, (xsp+12)=ctx
;   SnSprClassCtx offsets:
;     +0:cam_x, +2:cam_y, +4:sonic_wx, +6:sonic_wy,
;     +8:draw_cnt, +9:prio_cnt, +10:gen, +11:vis_crit_cnt,
;     +12:vis_prio_cnt, +13:near_cnt, +14:far_cnt, +15:pad,
;     +16:vis_unique_tiles, +18:miss_tiles, +20:crit_prio_miss_tiles,
;     +22:miss_cnt, +24:crit_oam_total, +26:near_oam_total,
;     +28:dyn_oam_total, +30:spr_count_lim
; ---------------------------------------------------------------------------
_ngpc_spr_classify_objs:
        push    xiz
        ld      xix,(xsp+8)             ; obj ptr
        ld      xiy,(xsp+12)            ; ctx ptr
        ; Zero ctx->vis_crit_cnt..dyn_oam_total (offsets +11..+29, 19 bytes) in registers
        ld      wa,0
        ld      (xiy+11),a
        ld      (xiy+12),wa
        ld      (xiy+14),wa
        ld      (xiy+16),wa
        ld      (xiy+18),wa
        ld      (xiy+20),wa
        ld      (xiy+22),wa
        ld      (xiy+24),wa
        ld      (xiy+26),wa
        ld      (xiy+28),wa
        ld      b,(xiy+8)               ; B = draw_cnt
        cp      b,0
        j       eq,sco_done
        ld      c,0                     ; C = i = 0
        ld      a,(xiy+10)
        ld      qb,a                    ; QB = gen (hoisted once)
        ld      a,(xiy+9)
        ld      qc,a                    ; QC = prio_cnt (hoisted once)
sco_loop:
        ; ox = obj->x - cam_x; cull if ox < -26 || ox > 186 -> (u16)(ox + 26) > 212
        ld      wa,(xix+0)
        sub     wa,(xiy+0)
        add     wa,26
        cp      wa,213
        j       uge,sco_next

        ; oy = obj->y - cam_y; min_oy = (hflip & 2) ? -40 : -24
        ld      wa,(xix+2)
        sub     wa,(xiy+2)
        bit     1,(xix+6)
        j       ne,sco_vf_y
        add     wa,24
        cp      wa,193                  ; 120 + 48 + 24 + 1 = 193 (tall bottom-anchored sprites)
        j       uge,sco_next
        j       sco_y_ok
sco_vf_y:
        add     wa,40
        cp      wa,209                  ; 120 + 48 + 40 + 1 = 209 (tall VFLIP sprites)
        j       uge,sco_next
sco_y_ok:
        ld      de,(xix+4)              ; DE = sid
        cp      de,(xiy+30)             ; sid >= NGHZ1_OBJ_SPR_COUNT?
        j       uge,sco_next
        extz    xde
        ld      xhl,_g_nghz1_obj_frame_count
        add     xhl,xde
        ld      a,(xhl)                 ; A = ocnt
        cp      a,0
        j       eq,sco_next
        extz    wa
        ld      iz,wa                   ; IZ = ocnt (u16)

        ; Seen stamp check first (on cache-hit frames, avoids computing is_crit twice!)
        ld      xhl,_g_spr_seen_stamp
        add     xhl,xde
        ld      a,qb                    ; A = gen
        cp      (xhl),a
        j       eq,sco_seen
        ld      (xhl),a
        ld      wa,(xiy+16)             ; vis_unique_tiles += ocnt
        add     wa,iz
        ld      (xiy+16),wa

        ld      xhl,_g_spr_obj_vram_base
        add     xhl,xde
        add     xhl,xde
        ld      wa,(xhl)
        cp      wa,0
        j       ne,sco_seen
        ; Cache miss: record miss_tiles, miss_cnt, and crit_prio_miss_tiles
        ld      wa,(xiy+18)
        add     wa,iz
        ld      (xiy+18),wa
        incw    1,(xiy+22)
        cp      c,qc                    ; i < prio_cnt?
        j       ult,sco_cp_miss
        ; Check if critical hazard sprite (byte == 0 fast early-out)
        ld      wa,de
        srl     3,wa
        extz    xwa
        ld      xhl,_g_spr_crit_bits
        add     xhl,xwa
        ld      l,(xhl)
        cp      l,0
        j       eq,sco_not_crit
        ld      a,e
        and     a,7
        cp      a,0
        j       eq,sco_cm1_ok
        srl     a,l
sco_cm1_ok:
        bit     0,l
        j       eq,sco_not_crit
sco_cp_miss:
        ld      wa,(xiy+20)
        add     wa,iz
        ld      (xiy+20),wa

sco_seen:
        ; Fast critical check: ~85% of sprites have g_spr_crit_bits[sid >> 3] == 0
        ld      wa,de
        srl     3,wa
        extz    xwa
        ld      xhl,_g_spr_crit_bits
        add     xhl,xwa
        ld      l,(xhl)
        cp      l,0
        j       eq,sco_not_crit
        ld      a,e
        and     a,7
        cp      a,0
        j       eq,sco_cm2_ok
        srl     a,l
sco_cm2_ok:
        bit     0,l
        j       eq,sco_not_crit
        ; Critical bucket
        ld      a,(xiy+11)              ; vis_crit_cnt
        extz    wa
        extz    xwa
        ld      xhl,_g_spr_vis_crit
        add     xhl,xwa
        ld      (xhl),c
        incb    1,(xiy+11)
        ld      wa,(xiy+24)             ; crit_oam_total += ocnt
        add     wa,iz
        ld      (xiy+24),wa
        j       sco_next

sco_not_crit:
        cp      c,qc                    ; i < prio_cnt?
        j       uge,sco_dyn
        ld      a,(xiy+12)              ; vis_prio_cnt
        extz    wa
        extz    xwa
        ld      xhl,_g_spr_vis_prio
        add     xhl,xwa
        ld      (xhl),c
        incb    1,(xiy+12)
        j       sco_next

sco_dyn:
        ld      wa,(xiy+28)             ; dyn_oam_total += ocnt
        add     wa,iz
        ld      (xiy+28),wa
        ; Near Sonic check: |obj->x - sonic_wx| <= 56 && |obj->y - sonic_wy| <= 48
        ld      wa,(xix+0)
        sub     wa,(xiy+4)
        add     wa,56
        cp      wa,113
        j       uge,sco_far
        ld      wa,(xix+2)
        sub     wa,(xiy+6)
        add     wa,48
        cp      wa,97
        j       uge,sco_far
        ld      a,(xiy+13)              ; near_cnt
        extz    wa
        extz    xwa
        ld      xhl,_g_spr_vis_near
        add     xhl,xwa
        ld      (xhl),c
        incb    1,(xiy+13)
        ld      wa,(xiy+26)             ; near_oam_total += ocnt
        add     wa,iz
        ld      (xiy+26),wa
        j       sco_next

sco_far:
        ld      a,(xiy+14)              ; far_cnt
        extz    wa
        extz    xwa
        ld      xhl,_g_spr_vis_far
        add     xhl,xwa
        ld      (xhl),c
        incb    1,(xiy+14)

sco_next:
        inc     8,xix
        inc     1,c
        cp      c,b
        j       ult,sco_loop
sco_done:
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; sn_u16 ngpc_next_active_ia(const SnIaScanCtx *ctx, sn_u16 idx)
;   Fast pure-register IA window scanner matching step_interactables X/Y cull.
;   (xsp+4)=ctx, (xsp+8)=idx -> HL = next active idx (or ia_count if done)
;   SnIaScanCtx offsets:
;     +0:ia_x, +4:ia_y, +8:ia_type, +12:ia_flags, +16:ia_count,
;     +18:max_x_wide, +20:min_x, +22:max_x, +24:min_y_n, +26:max_y_n,
;     +28:min_y_w, +30:max_y_w
; ---------------------------------------------------------------------------
_ngpc_next_active_ia:
        push    xiz
        ld      xiy,(xsp+8)             ; ctx
        ld      iz,(xsp+12)             ; IZ = idx
        cp      iz,(xiy+16)             ; idx >= ia_count?
        j       uge,nia_end
        ; Running pointers: XHL = &ia_x[idx], XDE = &ia_y[idx]; IX = max_x_wide, QIZ = min_y_w
        ld      wa,iz
        extz    xwa
        add     xwa,xwa
        ld      xhl,(xiy+0)
        add     xhl,xwa                 ; XHL = &ia_x[idx]
        ld      xde,(xiy+4)
        add     xde,xwa                 ; XDE = &ia_y[idx]
        ld      wa,(xiy+28)
        ld      qiz,wa                  ; QIZ = min_y_w
        ld      ix,(xiy+18)             ; IX = max_x_wide
nia_loop:
        ld      wa,(xhl+)               ; WA = ix = ia_x[idx], XHL += 2
        cp      wa,ix                   ; ix > max_x_wide?
        j       gt,nia_end
        ld      bc,(xde+)               ; BC = iy_val = ia_y[idx], XDE += 2
        ; Fast wide-Y rejection in registers
        cp      bc,qiz                  ; iy_val < min_y_w?
        j       lt,nia_next
        cp      bc,(xiy+30)             ; iy_val > max_y_w?
        j       gt,nia_next

        ; Fast-path: if inside narrow [min_x..max_x] AND [min_y_n..max_y_n], always active!
        cp      wa,(xiy+20)             ; ix < min_x?
        j       lt,nia_need_fl
        cp      wa,(xiy+22)             ; ix > max_x?
        j       gt,nia_need_fl
        cp      bc,(xiy+24)             ; iy < min_y_n?
        j       lt,nia_need_fl
        cp      bc,(xiy+26)             ; iy <= max_y_n?
        j       le,nia_found

nia_need_fl:
        ; Failed narrow box -> must have wide flag (IA_F_WX/IA_F_WY)
        ld      wa,iz
        extz    xwa
        ld      xbc,(xiy+8)             ; ia_type
        add     xbc,xwa
        ld      a,(xbc)                 ; A = itype
        cp      a,120
        j       uge,nia_next
        extz    wa
        extz    xwa
        ld      xbc,(xiy+12)            ; k_ia_flags
        add     xbc,xwa
        ld      a,(xbc)                 ; A = flags
        cp      a,0
        j       eq,nia_next             ; non-wide IA outside narrow box -> reject!
        ld      bc,(xhl-2)              ; reload ix
        cp      bc,(xiy+20)
        j       lt,nia_outx
        cp      bc,(xiy+22)
        j       le,nia_chky
nia_outx:
        bit     0,a                     ; IA_F_WX?
        j       eq,nia_next
nia_chky:
        bit     1,a                     ; IA_F_WY?
        j       ne,nia_found            ; already passed [min_y_w..max_y_w]!
        ld      bc,(xde-2)              ; reload iy_val
        cp      bc,(xiy+24)
        j       lt,nia_next
        cp      bc,(xiy+26)
        j       le,nia_found
nia_next:
        inc     1,iz
        cp      iz,(xiy+16)
        j       ult,nia_loop
nia_end:
        ld      hl,(xiy+16)
        pop     xiz
        ret
nia_found:
        ; Fast no-op filter before returning to large C switch:
        ;   - SN_IA_STAGE_GOAL (0) when ctx->has_boss (+32) != 0
        ;   - SN_IA_MARBLE_TRACK_DIR/EXIT (65, 66) when ctx->ride_kind (+33) != 10
        ld      wa,iz
        extz    xwa
        ld      xbc,(xiy+8)             ; ia_type
        add     xbc,xwa
        ld      a,(xbc)
        cp      a,0
        j       ne,nia_chk_marble
        cpb     (xiy+32),0
        j       ne,nia_next
        j       nia_ret_idx
nia_chk_marble:
        sub     a,65
        cp      a,2
        j       uge,nia_ret_idx
        cpb     (xiy+33),10
        j       ne,nia_next
nia_ret_idx:
        ld      hl,iz
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; sn_u8 ngpc_emit_hud_oam(const sn_u8 *hud_vals)
;   Emits the fixed 12..14-sprite Essential HUD directly to g_shadow_oam/pal[0..].
;   hud_vals[0..7] = { hud_base, r2, r1, r0, m, s10, s1, lives_d }
;   Returns final sprite idx (12, 13, or 14) in L.
; ---------------------------------------------------------------------------
_ngpc_emit_hud_oam:
        ld      xix,(xsp+4)             ; hud_vals
        ld      xde,_g_shadow_oam
        ld      xhl,_g_shadow_pal
        ld      b,(xix+0)               ; B = hud_base (0xE0)
        ld      w,0x19                  ; fl1 = SPR_FRONT | 1
        ld      c,0                     ; idx

        ; Mini ring icon at (6, 4), tile hud_base+11, pal 3
        ld      a,b
        add     a,11
        ld      (xde),wa
        ld      (xde+2),6
        ld      (xde+3),4
        inc     4,xde
        ld      (xhl),3
        inc     1,xhl
        inc     1,c

        ; Ring digits (1, 2, or 3 digits at x=16, 24, 32, y=4)
        ld      a,(xix+1)               ; r2
        cp      a,0
        j       eq,eh_r_no2
        add     a,b
        ld      (xde),wa
        ld      (xde+2),16
        ld      (xde+3),4
        inc     4,xde
        ld      (xhl),3
        inc     1,xhl
        inc     1,c
        ld      a,(xix+2)               ; r1
        add     a,b
        ld      (xde),wa
        ld      (xde+2),24
        ld      (xde+3),4
        inc     4,xde
        ld      (xhl),3
        inc     1,xhl
        inc     1,c
        ld      a,(xix+3)               ; r0
        add     a,b
        ld      (xde),wa
        ld      (xde+2),32
        ld      (xde+3),4
        inc     4,xde
        ld      (xhl),3
        inc     1,xhl
        inc     1,c
        j       eh_time
eh_r_no2:
        ld      a,(xix+2)               ; r1
        cp      a,0
        j       eq,eh_r_1dig
        add     a,b
        ld      (xde),wa
        ld      (xde+2),16
        ld      (xde+3),4
        inc     4,xde
        ld      (xhl),3
        inc     1,xhl
        inc     1,c
        ld      a,(xix+3)               ; r0
        add     a,b
        ld      (xde),wa
        ld      (xde+2),24
        ld      (xde+3),4
        inc     4,xde
        ld      (xhl),3
        inc     1,xhl
        inc     1,c
        j       eh_time
eh_r_1dig:
        ld      a,(xix+3)               ; r0
        add     a,b
        ld      (xde),wa
        ld      (xde+2),16
        ld      (xde+3),4
        inc     4,xde
        ld      (xhl),3
        inc     1,xhl
        inc     1,c

eh_time:
        ; Timer M:SS at (122,4), (130,4), (138,4), (146,4), pal 3
        ld      a,(xix+4)               ; m
        add     a,b
        ld      (xde),wa
        ld      (xde+2),122
        ld      (xde+3),4
        ld      a,b
        add     a,10                    ; ':'
        ld      (xde+4),wa
        ld      (xde+6),130
        ld      (xde+7),4
        ld      a,(xix+5)               ; s10
        add     a,b
        ld      (xde+8),wa
        ld      (xde+10),138
        ld      (xde+11),4
        ld      a,(xix+6)               ; s1
        add     a,b
        ld      (xde+12),wa
        ld      (xde+14),146
        ld      (xde+15),4
        ld      (xhl),3
        ld      (xhl+1),3
        ld      (xhl+2),3
        ld      (xhl+3),3

        ; 5-tile Sonic life icon (tiles 0xCB..0xCF) + lives digit
        ld      a,0xCB
        ld      (xde+16),wa
        ld      (xde+18),4
        ld      (xde+19),100
        ld      a,0xCC
        ld      (xde+20),wa
        ld      (xde+22),12
        ld      (xde+23),100
        ld      a,0xCD
        ld      (xde+24),wa
        ld      (xde+26),4
        ld      (xde+27),108
        ld      a,0xCE
        ld      (xde+28),wa
        ld      (xde+30),12
        ld      (xde+31),108
        ld      a,0xCF
        ld      (xde+32),wa
        ld      (xde+34),10
        ld      (xde+35),108
        ld      a,(xix+7)               ; lives_d
        add     a,b
        ld      (xde+36),wa
        ld      (xde+38),22
        ld      (xde+39),106
        ld      (xhl+4),0
        ld      (xhl+5),0
        ld      (xhl+6),0
        ld      (xhl+7),0
        ld      (xhl+8),1
        ld      (xhl+9),3

        add     c,10
        ld      l,c
        ret

; ---------------------------------------------------------------------------
; void ngpc_xtra_kinematics(sn_u16 *part_u70, const sn_u16 *part_u76,
;                           sn_s32 *pqx, sn_s32 *pqy)
;   Forward kinematics for Super Egg Robo parts 1..17 in pure registers.
;   After push XIZ (+4):
;     (xsp+8)=part_u70, (xsp+12)=part_u76, (xsp+16)=pqx, (xsp+20)=pqy
; ---------------------------------------------------------------------------
_ngpc_xtra_kinematics:
        push    xiz
        ld      iz,1                    ; i = 1..17
xk_loop:
        ; pi = g_xtra_parent[i] -> QIZ (u16)
        ld      hl,iz
        extz    xhl
        ld      xwa,_g_xtra_parent
        add     xhl,xwa
        ld      a,(xhl)
        extz    wa
        ld      qiz,wa                  ; QIZ = pi

        ; parent_u70 = part_u70[pi] -> DE; pa10 = parent_u70 >> 6
        extz    xwa
        add     xwa,xwa
        ld      xhl,(xsp+8)             ; part_u70
        add     xhl,xwa
        ld      de,(xhl)                ; DE = parent_u70

        ; Update part_u70[i] = part_u76[i] + parent_u70
        ld      wa,iz
        extz    xwa
        add     xwa,xwa
        ld      xhl,(xsp+12)            ; part_u76
        add     xhl,xwa
        ld      bc,(xhl)
        add     bc,de                   ; BC = part_u76[i] + parent_u70
        ld      xhl,(xsp+8)             ; part_u70
        add     xhl,xwa
        ld      (xhl),bc

        ; Lookup s = SIN(pa10) >> 6 (in IX), c = COS(pa10) >> 6 (in IY)
        srl     6,de
        and     de,0x03FF
        extz    xde
        add     xde,xde
        ld      xhl,_g_sn_sine_table
        add     xhl,xde
        ld      ix,(xhl)
        sra     6,ix                    ; IX = s
        add     xhl,512
        ld      iy,(xhl)
        sra     6,iy                    ; IY = c

        ; Load ox = (s8)g_xtra_ox[i], oy = (s8)g_xtra_oy[i]
        ld      hl,iz
        extz    xhl
        ld      xwa,_g_xtra_oy
        add     xwa,xhl
        ld      a,(xwa)
        exts    wa
        ld      bc,wa                   ; BC = oy
        ld      xwa,_g_xtra_ox
        add     xwa,xhl
        ld      a,(xwa)
        exts    wa                      ; WA = ox

        cp      wa,0
        j       ne,xk_full_rot
        ; Fast path (12 of 17 parts have ox == 0): dx = -(oy * s), dy = oy * c
        ld      hl,bc
        muls    xhl,ix                  ; HL = oy * s
        neg     hl
        ld      de,hl                   ; DE = dx
        ld      hl,bc
        muls    xhl,iy                  ; HL = oy * c (HL = dy)
        j       xk_store_pos

xk_full_rot:
        ; dx = ox * c - oy * s, dy = ox * s + oy * c
        push    wa                      ; save ox
        ld      hl,wa
        muls    xhl,iy                  ; HL = ox * c
        ld      de,hl
        ld      hl,bc
        muls    xhl,ix                  ; HL = oy * s
        sub     de,hl                   ; DE = dx
        pop     wa                      ; restore ox
        ld      hl,wa
        muls    xhl,ix                  ; HL = ox * s
        push    hl
        ld      hl,bc
        muls    xhl,iy                  ; HL = oy * c
        pop     wa
        add     hl,wa                   ; HL = dy

xk_store_pos:
        ; DE = dx (s16), HL = dy (s16); compute pqx[i] = pqx[pi] + dx, pqy[i] = pqy[pi] + dy
        push    hl                      ; save dy (+2 bytes on stack!)
        ld      wa,qiz                  ; pi
        extz    xwa
        sll     2,xwa
        ld      xbc,(xsp+18)            ; pqx (+2 after push hl)
        add     xbc,xwa
        ld      xhl,(xbc)               ; pqx[pi]
        exts    xde                     ; (s32)dx
        add     xhl,xde
        ld      wa,iz                   ; i
        extz    xwa
        sll     2,xwa
        ld      xbc,(xsp+18)            ; pqx
        add     xbc,xwa
        ld      (xbc),xhl               ; pqx[i]

        pop     de                      ; DE = dy (s16) (back to +0)
        ld      wa,qiz                  ; pi
        extz    xwa
        sll     2,xwa
        ld      xbc,(xsp+20)            ; pqy (no push now)
        add     xbc,xwa
        ld      xhl,(xbc)               ; pqy[pi]
        exts    xde                     ; (s32)dy
        add     xhl,xde
        ld      wa,iz                   ; i
        extz    xwa
        sll     2,xwa
        ld      xbc,(xsp+20)            ; pqy
        add     xbc,xwa
        ld      (xbc),xhl               ; pqy[i]

        inc     1,iz
        cp      iz,18
        j       ult,xk_loop
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; sn_u8 ngpc_emit_ring_span(sn_u16 idx, const sn_u16 *ring_x,
;                           const sn_u16 *ring_y, const sn_u8 *rbits,
;                           sn_u16 first, sn_u16 vis_count, sn_u16 cur_off,
;                           sn_s16 cam_x, sn_s16 cam_y, sn_u16 ring_tlo)
;   After push XIZ (+4):
;     (xsp+8)=idx, (xsp+10)=ring_x, (xsp+14)=ring_y, (xsp+18)=rbits,
;     (xsp+22)=first, (xsp+24)=vis_count, (xsp+26)=cur_off,
;     (xsp+28)=cam_x, (xsp+30)=cam_y, (xsp+32)=ring_tlo
; ---------------------------------------------------------------------------
_ngpc_emit_ring_span:
        push    xiz
        ld      bc,(xsp+8)              ; C = idx
        ld      iz,(xsp+24)             ; IZ = remaining step count = vis_count
        cp      iz,0
        j       eq,ers_done
ers_loop:
        cp      c,61
        j       uge,ers_done
        ; ridx = first + cur_off; advance cur_off mod vis_count
        ld      wa,(xsp+26)             ; cur_off
        ld      hl,wa
        add     hl,(xsp+22)             ; HL = ridx
        inc     1,wa
        cp      wa,(xsp+24)
        j       ult,ers_off_ok
        ld      wa,0
ers_off_ok:
        ld      (xsp+26),wa
        ld      qiz,hl                  ; save ridx in QIZ

        ; Check Y bounds: ry = ring_y[ridx], rsy = ry - cam_y - 16; visible iff -15 <= rsy <= 119 -> (rsy+15) < 135
        extz    xhl
        add     xhl,xhl
        ld      xde,(xsp+14)            ; ring_y
        add     xhl,xde
        ld      iy,(xhl)                ; ry
        sub     iy,(xsp+30)             ; ry - cam_y
        sub     iy,16                   ; rsy = ry - cam_y - 16
        ld      wa,iy
        add     wa,15
        cp      wa,135
        j       uge,ers_next

        ; Check ring_bits[ridx >> 3] & (1 << (ridx & 7))
        ld      wa,qiz                  ; ridx
        ld      d,a
        and     d,7                     ; bit index 0..7
        srl     3,wa                    ; rbyte = ridx >> 3
        cp      wa,72                   ; SN_RING_BITS_BYTES (TD-19: covers Z6A2 549 rings)
        j       uge,ers_not_col
        extz    xwa
        ld      xhl,(xsp+18)            ; rbits
        add     xhl,xwa
        ld      l,(xhl)
        ld      a,d
        cp      a,0
        j       eq,ers_m_ok
        srl     a,l
ers_m_ok:
        bit     0,l
        j       ne,ers_next
ers_not_col:
        ; Load rsx = ring_x[ridx] - cam_x - 8
        ld      hl,qiz
        extz    xhl
        add     xhl,xhl
        ld      xde,(xsp+10)            ; ring_x
        add     xhl,xde
        ld      ix,(xhl)
        sub     ix,(xsp+28)
        sub     ix,8                    ; IX = rsx

        ; Fast-path: fully on-screen 16x16 ring (0 <= rsx < 152 && 0 <= rsy < 112)
        cp      ix,152
        j       uge,ers_slow_ring
        cp      iy,112
        j       uge,ers_slow_ring
        ld      a,c
        extz    wa
        extz    xwa
        ld      xhl,_g_shadow_pal
        add     xhl,xwa
        sll     2,xwa
        ld      xde,_g_shadow_oam
        add     xde,xwa
        ld      wa,0x0303
        ld      (xhl),wa
        ld      (xhl+2),wa
        ; XHL is now free; XDE = &g_shadow_oam[idx*4], C = idx (keep XDE and C intact!)
        ld      hl,ix                   ; L = rsx
        ld      b,l                     ; B = rsx
        ld      h,l
        add     h,8                     ; H = rsx + 8
        ld      wa,iy                   ; A = rsy
        ld      l,a                     ; L = rsy
        ld      a,(xsp+32)              ; A = ring_tlo
        ld      w,0x19                  ; W = SPR_FRONT | 1
        ld      (xde),wa
        ld      (xde+2),b
        ld      (xde+3),l
        inc     1,a
        ld      (xde+4),wa
        ld      (xde+6),h
        ld      (xde+7),l
        add     l,8                     ; L = rsy + 8
        inc     1,a
        ld      (xde+8),wa
        ld      (xde+10),b
        ld      (xde+11),l
        inc     1,a
        ld      (xde+12),wa
        ld      (xde+14),h
        ld      (xde+15),l
        add     c,4
        j       ers_next

ers_slow_ring:
        ; Edge-clipped ring fallback: call _ngpc_put_ring16(idx, rsx, rsy, ring_tlo)
        push    xiz
        ld      wa,(xsp+36)             ; ring_tlo (+4 after push xiz)
        push    wa
        push    iy                      ; rsy
        push    ix                      ; rsx
        ld      a,c
        extz    wa
        push    wa                      ; idx
        cal     _ngpc_put_ring16
        lda     xsp,xsp+8
        pop     xiz
        ld      c,l                     ; update idx
ers_next:
        dec     1,iz
        cp      iz,0
        j       ne,ers_loop
ers_done:
        ld      l,c
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; sn_s16 ngpc_dual_raycast_y_rot(SnTerrainCtx *ctx, sn_s16 y, sn_s16 x1, sn_s16 x2,
;                                sn_u16 flags, sn_s16 dir, sn_u8 *out_rot, sn_s32 *out_other)
;   Shared Probe-1 y clamp/div12/grid_row_ptr + same-metatile row_base1 reuse between x1 and x2.
;   After push XIZ (+4) + sub XSP,28 (+32):
;     (xsp+0)=mx (u16), (xsp+2)=rx (u8), (xsp+3)=col (u8),
;     (xsp+4)=cached_tile_ptr (4B), (xsp+8)=cached_ry (u8),
;     (xsp+9)=y_ry_init (u8), (xsp+10)=ry12 (u8), (xsp+11)=rot1 (u8),
;     (xsp+12)=rot2 (u8), (xsp+13)=v1 (u8), (xsp+14)=d1 (s16),
;     (xsp+16)=grid_row_ptr (4B), (xsp+20)=row_base1 (4B),
;     (xsp+24)=mx1 (u16), (xsp+26)=ray (u8), (xsp+27)=cur_rot (u8)
;     (xsp+36)=ctx, (xsp+40)=y, (xsp+42)=x1, (xsp+44)=x2,
;     (xsp+46)=flags, (xsp+48)=dir, (xsp+50)=out_rot, (xsp+54)=out_other
; ---------------------------------------------------------------------------
_ngpc_dual_raycast_y_rot:
        push    xiz
        lda     xsp,xsp-28
        ld      xde,(xsp+36)            ; ctx
        ld      xix,(xde)               ; XIX = ctx->map
        ld      iz,(xsp+46)             ; IZ = flags
        ldb     (xsp+26),0              ; ray = 0

        ; Precompute shared Probe-1 y -> (y_ry_init, ry12, grid_row_ptr) ONCE for both x1 and x2
        ldb     (xsp+9),0
        ld      hl,(xsp+40)             ; y
        cp      hl,0
        j       ge,dry_y_ge0
        ld      hl,0
        ldb     (xsp+9),0xFF
        j       dry_y_ok
dry_y_ge0:
        ld      de,(xix+0x1E)
        dec     1,de
        cp      hl,de
        j       le,dry_y_ok
        ld      hl,de
        ldb     (xsp+9),0xFF
dry_y_ok:
        ld      wa,hl
        srl     3,wa                    ; ty
        cp      wa,256
        j       uge,dry_y_div_slow
        extz    xwa
        ld      xhl,_g_sn_rem12_lut256
        add     xhl,xwa
        ld      d,(xhl)                 ; D = ry (0..11)
        ld      xhl,_g_sn_div12_lut256
        add     xhl,xwa
        ld      a,(xhl)
        extz    wa                      ; WA = my
        j       dry_y_div_done
dry_y_div_slow:
        extz    xwa
        ld      bc,12
        div     xwa,bc                  ; WA = my, QWA = ry
        ld      hl,qwa
        ld      d,l
dry_y_div_done:
        ld      bc,wa                   ; preserve BC = my across A/ry12 math
        cpb     (xsp+9),0xFF
        j       eq,dry_y_ry_done
        ld      (xsp+9),d               ; y_ry_init = ry (0..11)
dry_y_ry_done:
        ld      a,d
        add     a,a
        add     a,d
        sll     2,a
        ld      (xsp+10),a              ; ry12 = 12 * ry

        ld      wa,bc                   ; WA = my
        ld      hl,(xix+0x18)           ; level_w_meta
        mul     xwa,hl                  ; XWA = my * level_w_meta
        ld      hl,iz
        bit     0,l
        j       eq,dry_front
        ld      xiy,(xix+0x10)
        j       dry_gptr
dry_front:
        ld      xiy,(xix+0x0C)
dry_gptr:
        add     xiy,xwa
        ld      (xsp+16),xiy            ; grid_row_ptr

dry_ray_start:
        ld      xde,(xsp+36)            ; ctx
        ldb     (xde+0x1C),1            ; ctx->last_rot_valid = 1
        ldb     (xsp+27),0              ; cur_rot = 0

        cpb     (xsp+26),0
        j       ne,dry_ld_x2
        ld      wa,(xsp+42)             ; x1
        j       dry_clamp_x
dry_ld_x2:
        ld      wa,(xsp+44)             ; x2
dry_clamp_x:
        cp      wa,0
        j       ge,dry_x_ge0
        ld      wa,0
        j       dry_x_ok
dry_x_ge0:
        ld      hl,(xix+0x1C)
        dec     1,hl
        cp      wa,hl
        j       le,dry_x_ok
        ld      wa,hl
dry_x_ok:
        ld      l,a
        and     l,7
        ld      (xsp+3),l               ; col = cx & 7
        srl     3,wa                    ; tx
        cp      wa,256
        j       uge,dry_x_div_slow
        extz    xwa
        ld      xhl,_g_sn_rem12_lut256
        add     xhl,xwa
        ld      c,(xhl)                 ; C = rx
        ld      xhl,_g_sn_div12_lut256
        add     xhl,xwa
        ld      a,(xhl)
        extz    wa                      ; WA = mx
        j       dry_x_div_done
dry_x_div_slow:
        extz    xwa
        ld      bc,12
        div     xwa,bc                  ; WA = mx, QWA = rx
        ld      hl,qwa
        ld      c,l
dry_x_div_done:
        ld      (xsp+0),wa              ; mx
        ld      (xsp+2),c               ; rx
        ld      l,(xsp+9)               ; preserve WA = mx!
        ld      (xsp+8),l               ; cached_ry = y_ry_init

        ; Probe 1: reuse row_base1 if ray==1 && mx2==mx1 (~81% hit rate)
        cpb     (xsp+26),0
        j       eq,dry_p1_lookup
        cp      wa,(xsp+24)
        j       ne,dry_p1_lookup
        ld      xhl,(xsp+20)            ; row_base1
        j       dry_p1_add_rx
dry_p1_lookup:
        extz    xwa
        ld      xiy,(xsp+16)            ; grid_row_ptr
        add     xiy,xwa
        ld      a,(xiy)                 ; mid
        extz    wa
        ld      hl,144
        mul     xhl,wa                  ; XHL = mid * 144
        ld      a,(xsp+10)              ; ry12
        extz    wa
        extz    xwa
        add     xhl,xwa
        add     xhl,xhl
        add     xhl,(xix+0x08)          ; XHL = meta_tiles + ((mid*144 + ry12) << 1)
        cpb     (xsp+26),0
        j       ne,dry_p1_add_rx
        ld      (xsp+20),xhl            ; save row_base1
        ld      wa,(xsp+0)
        ld      (xsp+24),wa             ; save mx1
dry_p1_add_rx:
        ld      a,c                     ; rx
        extz    wa
        extz    xwa
        add     xwa,xwa
        add     xhl,xwa                 ; tile_ptr = row_base + (rx << 1)
        ld      (xsp+4),xhl             ; cached_tile_ptr
        ld      de,(xhl)                ; DE = tile
        cal     hyc_eval_tile           ; HL = h, A = rot

        cp      hl,0
        j       eq,dry_h0
        cp      hl,8
        j       eq,dry_h8
        ld      (xsp+27),a
        ld      bc,0
        j       dry_ret_partial

dry_h0:
        ld      wa,(xsp+48)             ; dir
        ld      hl,(xsp+40)             ; y
        add     hl,wa
        cal     hy_step_constx
        cp      hl,0
        j       eq,dry_h0_h0
        ld      (xsp+27),a
        cp      hl,8
        j       ne,dry_h0_part
        ld      de,(xsp+40)
        and     de,7
        ld      hl,(xsp+48)
        cp      hl,0
        j       le,dry_h0_8n
        ld      hl,7
        sub     hl,de
        j       dry_ray_done
dry_h0_8n:
        ld      hl,de
        j       dry_ray_done
dry_h0_part:
        ld      bc,8
        j       dry_ret_partial

dry_h0_h0:
        ld      wa,(xsp+48)
        ld      hl,wa
        add     hl,hl
        add     hl,(xsp+40)
        cal     hy_step_constx
        cp      hl,0
        j       ne,dry_h00_hit
        ld      xde,(xsp+36)
        ldb     (xde+0x1C),0            ; ctx->last_rot_valid = 0
        ld      de,(xsp+40)
        and     de,7
        ld      hl,(xsp+48)
        cp      hl,0
        j       le,dry_miss_n
        ld      hl,24
        sub     hl,de
        j       dry_ray_done
dry_miss_n:
        ld      hl,de
        add     hl,17
        j       dry_ray_done
dry_h00_hit:
        ld      (xsp+27),a
        cp      hl,8
        j       ne,dry_h00_part
        ld      de,(xsp+40)
        and     de,7
        ld      hl,(xsp+48)
        cp      hl,0
        j       le,dry_h00_8n
        ld      hl,15
        sub     hl,de
        j       dry_ray_done
dry_h00_8n:
        ld      hl,de
        add     hl,8
        j       dry_ray_done
dry_h00_part:
        ld      bc,16
        j       dry_ret_partial

dry_h8:
        ld      (xsp+27),a
        ld      wa,(xsp+48)
        ld      hl,(xsp+40)
        sub     hl,wa
        neg     wa
        cal     hy_step_constx
        cp      hl,8
        j       eq,dry_h8_h8
        cp      hl,0
        j       ne,dry_h8_part
        ld      de,(xsp+40)
        and     de,7
        ld      hl,(xsp+48)
        cp      hl,0
        j       le,dry_h8_0n
        ld      hl,-1
        sub     hl,de
        j       dry_ray_done
dry_h8_0n:
        ld      hl,de
        sub     hl,8
        j       dry_ray_done
dry_h8_part:
        ld      (xsp+27),a
        ld      bc,-8
        j       dry_ret_partial

dry_h8_h8:
        ld      (xsp+27),a
        ld      wa,(xsp+48)
        ld      hl,(xsp+40)
        sub     hl,wa
        sub     hl,wa
        neg     wa
        cal     hy_step_constx
        cp      hl,8
        j       ne,dry_h88_not8
        ld      (xsp+27),a
        ld      de,(xsp+40)
        and     de,7
        ld      hl,(xsp+48)
        cp      hl,0
        j       le,dry_h88_8n
        ld      hl,-17
        sub     hl,de
        j       dry_ray_done
dry_h88_8n:
        ld      hl,de
        sub     hl,24
        j       dry_ray_done
dry_h88_not8:
        cp      hl,0
        j       ne,dry_h88_part
        ld      de,(xsp+40)
        and     de,7
        ld      hl,(xsp+48)
        cp      hl,0
        j       le,dry_h88_0n
        ld      hl,-9
        sub     hl,de
        j       dry_ray_done
dry_h88_0n:
        ld      hl,de
        sub     hl,16
        j       dry_ray_done
dry_h88_part:
        ld      (xsp+27),a
        ld      bc,-16

dry_ret_partial:
        ld      de,(xsp+40)
        and     de,7
        cp      hl,0
        j       le,dry_rp_neg
        dec     1,hl
        sub     hl,de
        add     hl,bc
        j       dry_ray_done
dry_rp_neg:
        add     hl,de
        add     hl,bc

dry_ray_done:
        cpb     (xsp+26),0
        j       ne,dry_both_done
        ld      (xsp+14),hl             ; d1 = HL
        ld      a,(xsp+27)
        ld      (xsp+11),a              ; rot1 = cur_rot
        ld      xde,(xsp+36)
        ld      a,(xde+0x1C)
        ld      (xsp+13),a              ; v1 = ctx->last_rot_valid
        ldb     (xsp+26),1
        j       dry_ray_start

dry_both_done:
        ld      iz,(xsp+14)             ; IZ = d1, HL = d2
        cp      iz,hl
        j       ge,dry_pick2
        ld      xde,(xsp+36)
        ld      a,(xsp+13)
        ld      (xde+0x1C),a
        exts    xhl
        ld      (xde+0x1E),xhl
        ld      xde,(xsp+50)
        or      xde,xde
        j       eq,dry_1_no
        ld      a,(xsp+11)
        ld      (xde),a
dry_1_no:
        ld      xde,(xsp+54)
        or      xde,xde
        j       eq,dry_1_ret
        ld      (xde),xhl
dry_1_ret:
        ld      hl,iz
        lda     xsp,xsp+28
        pop     xiz
        ret

dry_pick2:
        ld      xde,(xsp+36)
        ld      wa,iz
        exts    xwa
        ld      (xde+0x1E),xwa
        ld      xde,(xsp+50)
        or      xde,xde
        j       eq,dry_2_no
        ld      a,(xsp+27)
        ld      (xde),a
dry_2_no:
        ld      xde,(xsp+54)
        or      xde,xde
        j       eq,dry_2_ret
        ld      wa,iz
        exts    xwa
        ld      (xde),xwa
dry_2_ret:
        lda     xsp,xsp+28
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; sn_s16 ngpc_dual_raycast_x_rot(SnTerrainCtx *ctx, sn_s16 x, sn_s16 y1, sn_s16 y2,
;                                sn_u16 flags, sn_s16 dir, sn_u8 *out_rot, sn_s32 *out_other)
;   Shared Probe-1 x clamp/div12 + same-metatile grid_row_ptr/meta_ptr1 reuse between y1 and y2.
;   After push XIZ (+4) + sub XSP,32 (+36):
;     (xsp+0)=grid_row_ptr (4B), (xsp+4)=ry12 (u8), (xsp+5)=row (u8),
;     (xsp+6)=cached_tile_ptr (4B), (xsp+10)=cached_rx (u8),
;     (xsp+11)=x_rx_init (u8), (xsp+12)=mx (u16), (xsp+14)=rx (u8),
;     (xsp+15)=rot1 (u8), (xsp+16)=v1 (u8), (xsp+17)=ray (u8),
;     (xsp+18)=cur_rot (u8), (xsp+20)=d1 (s16), (xsp+22)=my1 (u16),
;     (xsp+24)=meta_ptr1 (4B), (xsp+28)=grid_row_ptr1 (4B)
;     (xsp+40)=ctx, (xsp+44)=x, (xsp+46)=y1, (xsp+48)=y2,
;     (xsp+50)=flags, (xsp+52)=dir, (xsp+54)=out_rot, (xsp+58)=out_other
; ---------------------------------------------------------------------------
_ngpc_dual_raycast_x_rot:
        push    xiz
        lda     xsp,xsp-32
        ld      xde,(xsp+40)            ; ctx
        ld      xix,(xde)               ; XIX = ctx->map
        ld      iz,(xsp+50)             ; IZ = flags
        ldb     (xsp+17),0              ; ray = 0

        ; Precompute shared Probe-1 x -> (x_rx_init, mx, rx) ONCE for both y1 and y2
        ldb     (xsp+11),0
        ld      wa,(xsp+44)             ; x
        cp      wa,0
        j       ge,drx_x_ge0
        ld      wa,0
        ldb     (xsp+11),0xFF
        j       drx_x_ok
drx_x_ge0:
        ld      hl,(xix+0x1C)
        dec     1,hl
        cp      wa,hl
        j       le,drx_x_ok
        ld      wa,hl
        ldb     (xsp+11),0xFF
drx_x_ok:
        srl     3,wa                    ; tx
        cp      wa,256
        j       uge,drx_x_div_slow
        extz    xwa
        ld      xhl,_g_sn_rem12_lut256
        add     xhl,xwa
        ld      d,(xhl)                 ; D = rx (0..11)
        ld      xhl,_g_sn_div12_lut256
        add     xhl,xwa
        ld      a,(xhl)
        extz    wa                      ; WA = mx
        j       drx_x_div_done
drx_x_div_slow:
        extz    xwa
        ld      bc,12
        div     xwa,bc                  ; WA = mx, QWA = rx
        ld      hl,qwa
        ld      d,l
drx_x_div_done:
        ld      (xsp+12),wa             ; mx
        ld      (xsp+14),d              ; rx
        cpb     (xsp+11),0xFF
        j       eq,drx_ray_start
        ld      (xsp+11),d              ; x_rx_init = rx (0..11)

drx_ray_start:
        ld      xde,(xsp+40)            ; ctx
        ldb     (xde+0x1C),1            ; ctx->last_rot_valid = 1
        ldb     (xsp+18),0              ; cur_rot = 0

        cpb     (xsp+17),0
        j       ne,drx_ld_y2
        ld      wa,(xsp+46)             ; y1
        j       drx_clamp_y
drx_ld_y2:
        ld      wa,(xsp+48)             ; y2
drx_clamp_y:
        cp      wa,0
        j       ge,drx_y_ge0
        ld      wa,0
        j       drx_y_ok
drx_y_ge0:
        ld      hl,(xix+0x1E)
        dec     1,hl
        cp      wa,hl
        j       le,drx_y_ok
        ld      wa,hl
drx_y_ok:
        ld      l,a
        and     l,7
        ld      (xsp+5),l               ; row = cy & 7
        srl     3,wa                    ; ty
        cp      wa,256
        j       uge,drx_y_div_slow
        extz    xwa
        ld      xhl,_g_sn_rem12_lut256
        add     xhl,xwa
        ld      e,(xhl)                 ; E = ry
        ld      xhl,_g_sn_div12_lut256
        add     xhl,xwa
        ld      a,(xhl)
        extz    wa                      ; WA = my
        j       drx_y_div_done
drx_y_div_slow:
        extz    xwa
        ld      bc,12
        div     xwa,bc                  ; WA = my, QWA = ry
        ld      hl,qwa
        ld      e,l
drx_y_div_done:
        ld      bc,wa                   ; preserve BC = my across A/ry12 math
        ld      a,e
        add     a,a
        add     a,e
        sll     2,a
        ld      (xsp+4),a               ; ry12 = 12 * ry
        ld      a,(xsp+11)
        ld      (xsp+10),a              ; cached_rx = x_rx_init
        ld      wa,bc                   ; WA = my

        ; Probe 1: reuse grid_row_ptr1 + meta_ptr1 if ray==1 && my2==my1 (~81% hit rate)
        cpb     (xsp+17),0
        j       eq,drx_p1_lookup
        cp      wa,(xsp+22)
        j       ne,drx_p1_lookup
        ld      xhl,(xsp+28)
        ld      (xsp+0),xhl             ; grid_row_ptr = grid_row_ptr1
        ld      xhl,(xsp+24)            ; meta_ptr1
        j       drx_p1_add_off
drx_p1_lookup:
        ld      hl,(xix+0x18)           ; level_w_meta
        mul     xwa,hl                  ; XWA = my * level_w_meta
        ld      hl,iz
        bit     0,l
        j       eq,drx_front
        ld      xiy,(xix+0x10)
        j       drx_gptr
drx_front:
        ld      xiy,(xix+0x0C)
drx_gptr:
        add     xiy,xwa
        ld      (xsp+0),xiy             ; grid_row_ptr
        ld      wa,(xsp+12)             ; mx
        extz    xwa
        add     xiy,xwa
        ld      a,(xiy)                 ; mid
        extz    wa
        ld      hl,144
        mul     xhl,wa                  ; XHL = mid * 144
        add     xhl,xhl
        add     xhl,(xix+0x08)          ; XHL = meta_tiles + ((mid*144) << 1)
        cpb     (xsp+17),0
        j       ne,drx_p1_add_off
        ld      (xsp+22),bc             ; save my1
        ld      (xsp+24),xhl            ; save meta_ptr1
        ld      xwa,(xsp+0)
        ld      (xsp+28),xwa            ; save grid_row_ptr1
drx_p1_add_off:
        ld      a,(xsp+4)               ; ry12
        add     a,(xsp+14)              ; + rx
        extz    wa
        extz    xwa
        add     xwa,xwa
        add     xhl,xwa                 ; tile_ptr = meta_ptr + ((ry12 + rx) << 1)
        ld      (xsp+6),xhl             ; cached_tile_ptr
        ld      de,(xhl)                ; DE = tile
        cal     hxc_eval_tile           ; HL = h, A = rot

        cp      hl,0
        j       eq,drx_h0
        cp      hl,8
        j       eq,drx_h8
        ld      (xsp+18),a
        ld      bc,0
        j       drx_ret_partial

drx_h0:
        ld      bc,(xsp+52)             ; dir
        ld      wa,(xsp+44)             ; x
        add     wa,bc
        cal     hx_step_consty
        cp      hl,0
        j       eq,drx_h0_h0
        ld      (xsp+18),a
        cp      hl,8
        j       ne,drx_h0_part
        ld      de,(xsp+44)
        and     de,7
        ld      hl,(xsp+52)
        cp      hl,0
        j       le,drx_h0_8n
        ld      hl,7
        sub     hl,de
        j       drx_ray_done
drx_h0_8n:
        ld      hl,de
        j       drx_ray_done
drx_h0_part:
        ld      bc,8
        j       drx_ret_partial

drx_h0_h0:
        ld      bc,(xsp+52)
        ld      wa,bc
        add     wa,wa
        add     wa,(xsp+44)
        cal     hx_step_consty
        cp      hl,0
        j       ne,drx_h00_hit
        ld      xde,(xsp+40)
        ldb     (xde+0x1C),0
        ld      de,(xsp+44)
        and     de,7
        ld      hl,(xsp+52)
        cp      hl,0
        j       le,drx_miss_n
        ld      hl,24
        sub     hl,de
        j       drx_ray_done
drx_miss_n:
        ld      hl,de
        add     hl,17
        j       drx_ray_done
drx_h00_hit:
        ld      (xsp+18),a
        cp      hl,8
        j       ne,drx_h00_part
        ld      de,(xsp+44)
        and     de,7
        ld      hl,(xsp+52)
        cp      hl,0
        j       le,drx_h00_8n
        ld      hl,15
        sub     hl,de
        j       drx_ray_done
drx_h00_8n:
        ld      hl,de
        add     hl,8
        j       drx_ray_done
drx_h00_part:
        ld      bc,16
        j       drx_ret_partial

drx_h8:
        ld      (xsp+18),a
        ld      bc,(xsp+52)
        ld      wa,(xsp+44)
        sub     wa,bc
        neg     bc
        cal     hx_step_consty
        cp      hl,8
        j       eq,drx_h8_h8
        cp      hl,0
        j       ne,drx_h8_part
        ld      de,(xsp+44)
        and     de,7
        ld      hl,(xsp+52)
        cp      hl,0
        j       le,drx_h8_0n
        ld      hl,-1
        sub     hl,de
        j       drx_ray_done
drx_h8_0n:
        ld      hl,de
        sub     hl,8
        j       drx_ray_done
drx_h8_part:
        ld      (xsp+18),a
        ld      bc,-8
        j       drx_ret_partial

drx_h8_h8:
        ld      (xsp+18),a
        ld      bc,(xsp+52)
        ld      wa,(xsp+44)
        sub     wa,bc
        sub     wa,bc
        neg     bc
        cal     hx_step_consty
        cp      hl,8
        j       ne,drx_h88_not8
        ld      (xsp+18),a
        ld      de,(xsp+44)
        and     de,7
        ld      hl,(xsp+52)
        cp      hl,0
        j       le,drx_h88_8n
        ld      hl,-17
        sub     hl,de
        j       drx_ray_done
drx_h88_8n:
        ld      hl,de
        sub     hl,24
        j       drx_ray_done
drx_h88_not8:
        cp      hl,0
        j       ne,drx_h88_part
        ld      de,(xsp+44)
        and     de,7
        ld      hl,(xsp+52)
        cp      hl,0
        j       le,drx_h88_0n
        ld      hl,-9
        sub     hl,de
        j       drx_ray_done
drx_h88_0n:
        ld      hl,de
        sub     hl,16
        j       drx_ray_done
drx_h88_part:
        ld      (xsp+18),a
        ld      bc,-16

drx_ret_partial:
        ld      de,(xsp+44)
        and     de,7
        cp      hl,0
        j       le,drx_rp_neg
        dec     1,hl
        sub     hl,de
        add     hl,bc
        j       drx_ray_done
drx_rp_neg:
        add     hl,de
        add     hl,bc

drx_ray_done:
        cpb     (xsp+17),0
        j       ne,drx_both_done
        ld      (xsp+20),hl             ; d1 = HL
        ld      a,(xsp+18)
        ld      (xsp+15),a              ; rot1 = cur_rot
        ld      xde,(xsp+40)
        ld      a,(xde+0x1C)
        ld      (xsp+16),a              ; v1 = ctx->last_rot_valid
        ldb     (xsp+17),1
        j       drx_ray_start

drx_both_done:
        ld      iz,(xsp+20)             ; IZ = d1, HL = d2
        cp      iz,hl
        j       ge,drx_pick2
        ld      xde,(xsp+40)
        ld      a,(xsp+16)
        ld      (xde+0x1C),a
        ld      xde,(xsp+54)
        or      xde,xde
        j       eq,drx_1_no
        ld      a,(xsp+15)
        ld      (xde),a
drx_1_no:
        ld      xde,(xsp+58)
        or      xde,xde
        j       eq,drx_1_ret
        exts    xhl
        ld      (xde),xhl
drx_1_ret:
        ld      hl,iz
        lda     xsp,xsp+32
        pop     xiz
        ret

drx_pick2:
        ld      xde,(xsp+54)
        or      xde,xde
        j       eq,drx_2_no
        ld      a,(xsp+18)
        ld      (xde),a
drx_2_no:
        ld      xde,(xsp+58)
        or      xde,xde
        j       eq,drx_2_ret
        ld      wa,iz
        exts    xwa
        ld      (xde),xwa
drx_2_ret:
        lda     xsp,xsp+32
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; void ngpc_step_scatter_rings(SnScatterRing *arr, SnScatterCtx *ctx)
;   Steps all active scattered rings in registers, calling _ngpc_height_y_rot_16
;   directly without C wrapper overhead (bit-exact with step_one_scatter_ring).
;   SnScatterRing (16 B): +0 active, +2 timer, +4 qx, +8 qy, +12 vx, +14 vy
;   SnScatterCtx: +0 map, +4 c_min_x, +6 c_max_x, +8 c_min_y, +10 c_max_y,
;                 +12 layer, +14 can_collect, +15 remaining, +16 expired, +17 collected
;   After push xiz (+4) & lda xsp,xsp-6 (+6):
;     (xsp+0)=rx, (xsp+2)=ry, (xsp+4)=slots_left(32), (xsp+5)=rem
;     (xsp+14)=arr, (xsp+18)=ctx
; ---------------------------------------------------------------------------
_ngpc_step_scatter_rings:
        push    xiz
        lda     xsp,xsp-32
        ; After push xiz (+4) and lda xsp,xsp-32 (+32 -> +36):
        ;   (xsp+40)=arr, (xsp+44)=ctx
        ;   Locals:
        ;     +0:rx, +2:ry, +4:slots_left, +5:rem,
        ;     +6:px_max_x, +8:px_max_y, +10:w_meta,
        ;     +12:c_mx12, +14:c_my12, +16:c_mx, +18:c_my,
        ;     +20:c_meta_ptr, +24:layer_map, +28:hmap
        ld      xiz,(xsp+40)            ; XIZ = arr
        ld      xiy,(xsp+44)            ; XIY = ctx
        ld      a,(xiy+15)              ; remaining
        cp      a,0
        j       eq,ssr_done
        ld      (xsp+5),a               ; rem
        ldb     (xsp+4),32              ; slots_left = 32

        ; Hoist map metadata & metatile cache ONCE before the 32-ring loop (100% bit-exact)
        ld      xix,(xiy+0)             ; XIX = m (SnCollisionMap *)
        ld      wa,(xix+0x1C)           ; m->px_width
        dec     1,wa
        ld      (xsp+6),wa              ; px_max_x
        ld      wa,(xix+0x1E)           ; m->px_height
        dec     1,wa
        ld      (xsp+8),wa              ; px_max_y
        ld      wa,(xix+0x18)           ; m->level_w_meta
        ld      (xsp+10),wa             ; w_meta
        ld      wa,0x8000               ; sentinel: (u16)(tx - 0x8000) >= 12 for all tx <= 4095
        ld      (xsp+12),wa             ; c_mx12
        ld      (xsp+14),wa             ; c_my12
        ld      xwa,(xix+0x00)          ; m->height_map
        ld      (xsp+28),xwa            ; hmap
        ld      wa,(xiy+12)             ; ctx->layer
        bit     0,a
        j       ne,ssr_init_back
        ld      xwa,(xix+0x0C)          ; m->front
        j       ssr_init_lm
ssr_init_back:
        ld      xwa,(xix+0x10)          ; m->back
ssr_init_lm:
        ld      (xsp+24),xwa            ; layer_map

ssr_loop:
        cpb     (xiz+0),0
        j       eq,ssr_next
        decb    1,(xsp+5)               ; rem--
        ld      wa,(xiz+12)             ; vx
        exts    xwa
        add     (xiz+4),xwa             ; qx += (s32)vx
        ld      wa,(xiz+14)             ; vy
        exts    xwa
        add     (xiz+8),xwa             ; qy += (s32)vy
        ld      de,(xiz+5)              ; rx = (s16)(qx >> 8)
        ld      (xsp+0),de
        ld      hl,(xiz+9)              ; ry = (s16)(qy >> 8)
        ld      (xsp+2),hl
        ; SA1 RingsScatterSingleplayer_NormalGravity: collect check uses PRE-decrement unkC
        ld      xiy,(xsp+44)
        cpb     (xiy+14),0              ; can_collect?
        j       eq,ssr_no_collect
        cpw     (xiz+2),0x00E0          ; timer <= 0xE0 (unsigned)?
        j       ugt,ssr_no_collect
        cp      de,(xiy+4)              ; c_min_x
        j       lt,ssr_no_collect
        cp      de,(xiy+6)              ; c_max_x
        j       gt,ssr_no_collect
        cp      hl,(xiy+8)              ; c_min_y
        j       lt,ssr_no_collect
        cp      hl,(xiy+10)             ; c_max_y
        j       gt,ssr_no_collect
        ldw     (xiz+2),0
        ldb     (xiz+0),0
        incb    1,(xiy+16)              ; ctx->expired++
        incb    1,(xiy+17)              ; ctx->collected++
        j       ssr_next
ssr_no_collect:
        cpw     (xiz+14),0              ; vy > 0?
        j       le,ssr_no_floor

        ; Inline metatile-cached height_y probe (100% bit-exact with _ngpc_height_y_rot_16, out_rot=NULL)
        ; Clamp cx -> IX
        ld      ix,(xsp+0)              ; rx
        cp      ix,0
        j       ge,ssr_cx_ge0
        ld      ix,0
        j       ssr_cx_ok
ssr_cx_ge0:
        ld      wa,(xsp+6)              ; px_max_x
        cp      ix,wa
        j       le,ssr_cx_ok
        ld      ix,wa
ssr_cx_ok:
        ; Clamp cy -> IY
        ld      iy,(xsp+2)              ; ry
        cp      iy,0
        j       ge,ssr_cy_ge0
        ld      iy,0
        j       ssr_cy_ok
ssr_cy_ge0:
        ld      wa,(xsp+8)              ; px_max_y
        cp      iy,wa
        j       le,ssr_cy_ok
        ld      iy,wa
ssr_cy_ok:
        ; Metatile X cache: hit iff (u16)(tx - c_mx12) < 12 -> C = rx, B = meta_dirty
        ld      wa,ix
        srl     3,wa                    ; WA = tx
        ld      bc,wa
        sub     bc,(xsp+12)
        cp      bc,12
        j       ult,ssr_mx_hit
        extz    xwa
        ld      bc,12
        div     xwa,bc                  ; WA = mx, QWA = rx
        ld      (xsp+16),wa             ; c_mx
        ld      bc,qwa                  ; C = rx (0..11)
        ld      wa,ix
        srl     3,wa
        sub     wa,bc
        ld      (xsp+12),wa             ; c_mx12 = tx - rx
        ld      b,1                     ; meta_dirty = 1
        j       ssr_chk_my
ssr_mx_hit:
        ld      b,0                     ; meta_dirty = 0
ssr_chk_my:
        ; Metatile Y cache: hit iff (u16)(ty - c_my12) < 12 -> E = ry
        ld      wa,iy
        srl     3,wa                    ; WA = ty
        ld      de,wa
        sub     de,(xsp+14)
        cp      de,12
        j       ult,ssr_my_hit
        push    bc                      ; save B=dirty, C=rx (+2 on stack)
        extz    xwa
        ld      bc,12
        div     xwa,bc                  ; WA = my, QWA = ry
        ld      (xsp+20),wa             ; c_my (18+2)
        ld      de,qwa                  ; E = ry (0..11)
        ld      wa,iy
        srl     3,wa
        sub     wa,de
        ld      (xsp+16),wa             ; c_my12 = ty - ry (14+2)
        pop     bc
        ld      b,1                     ; meta_dirty = 1
ssr_my_hit:
        cp      b,0
        j       eq,ssr_meta_ok
        ; Recompute c_meta_ptr = m->meta_tiles + (layer_map[c_my * w_meta + c_mx] * 144) * 2
        ld      wa,(xsp+18)             ; c_my
        ld      hl,(xsp+10)             ; w_meta
        mul     xwa,hl                  ; XWA = c_my * w_meta
        ld      hl,(xsp+16)             ; c_mx
        extz    xhl
        add     xwa,xhl
        ld      xhl,(xsp+24)            ; layer_map
        add     xhl,xwa
        ld      a,(xhl)                 ; meta_id
        extz    wa
        extz    xwa
        ld      xhl,xwa
        sll     7,xhl
        sll     4,xwa
        add     xhl,xwa                 ; XHL = meta_id * 144
        add     xhl,xhl                 ; * 2 bytes per u16
        ld      xwa,(xsp+44)            ; ctx
        ld      xwa,(xwa+0)             ; m
        add     xhl,(xwa+0x08)          ; + m->meta_tiles
        ld      (xsp+20),xhl            ; c_meta_ptr
ssr_meta_ok:
        ; tile = c_meta_ptr[ry * 12 + rx] (C = rx, E = ry, IX = cx)
        ld      a,e
        add     a,a
        add     a,e
        add     a,a
        add     a,a
        add     a,c
        extz    wa
        extz    xwa
        add     xwa,xwa
        add     xwa,(xsp+20)
        ld      de,(xwa)                ; DE = tile
        ld      bc,de
        and     bc,0x03FF               ; BC = tile_id
        ld      wa,ix
        and     wa,7                    ; WA = cx & 7
        ld      hl,de
        and     hl,0x0400               ; HFLIP?
        j       eq,ssr_col_ok
        ld      hl,7
        sub     hl,wa
        ld      wa,hl
ssr_col_ok:
        ld      hl,bc
        sll     3,hl
        add     hl,wa
        extz    xhl
        add     xhl,(xsp+28)            ; + hmap
        ld      a,(xhl)
        sra     4,a
        ; Fast mid-air early-out: raw height nibble 0 stays 0 through -8->8, semisolid, and VFLIP
        cp      a,0
        j       eq,ssr_no_floor
        exts    wa                      ; WA = h (-8..-1 or 1..7)
        cp      wa,0xFFF8               ; h == -8?
        j       ne,ssr_chk_ss
        ld      wa,8
ssr_chk_ss:
        ld      xhl,(xsp+44)
        ld      l,(xhl+12)              ; ctx->layer low byte
        bit     7,l
        j       eq,ssr_chk_vf
        ; Semisolid check (only when layer & 0x80)
        push    wa
        ld      hl,bc
        srl     3,hl
        extz    xhl
        add     xhl,xhl
        ld      xiy,(xsp+46)            ; ctx (44+2)
        ld      xiy,(xiy+0)             ; m
        add     xhl,(xiy+0x14)          ; m->flags
        ld      hl,(xhl)
        ld      a,c
        and     a,7
        add     a,a
        cp      a,0
        j       eq,ssr_ss_ns
        srl     a,hl
ssr_ss_ns:
        pop     wa
        and     hl,1
        cp      hl,0
        j       eq,ssr_chk_vf
        j       ssr_no_floor
ssr_chk_vf:
        ld      hl,de
        and     hl,0x0800               ; VFLIP?
        j       eq,ssr_have_h
        cp      wa,8
        j       eq,ssr_have_h
        cp      wa,0
        j       le,ssr_vf_neg
        sub     wa,8
        j       ssr_have_h
ssr_vf_neg:
        add     wa,8
ssr_have_h:
        ld      hl,wa                   ; HL = height (-7..-1 or 1..8)
        ld      de,(xsp+2)              ; ry
        and     de,7                    ; sub = ry & 7
        cp      hl,8
        j       ne,ssr_h_ne8
        ld      wa,-1
        sub     wa,de
        j       ssr_h_chk
ssr_h_ne8:
        cp      hl,0
        j       le,ssr_h_le0
        ld      wa,hl
        dec     1,wa
        sub     wa,de
        j       ssr_h_chk
ssr_h_le0:
        ld      wa,hl
        add     wa,de
ssr_h_chk:
        cp      wa,0
        j       gt,ssr_no_floor
        exts    xwa
        sll     8,xwa
        add     (xiz+8),xwa             ; qy += SN_Q(h)
        ld      wa,(xiz+14)             ; vy
        ld      bc,wa
        sra     2,wa
        sub     wa,bc
        ld      (xiz+14),wa             ; vy = (vy >> 2) - vy
ssr_no_floor:
        addw    (xiz+14),0x0012         ; vy += 0x0012
        ld      wa,(xiz+2)              ; timer
        cp      wa,1
        j       ugt,ssr_alive
        ldw     (xiz+2),0
        ldb     (xiz+0),0
        ld      xiy,(xsp+44)
        incb    1,(xiy+16)              ; ctx->expired++
        j       ssr_next
ssr_alive:
        dec     1,wa
        ld      (xiz+2),wa
ssr_next:
        cpb     (xsp+5),0
        j       eq,ssr_done
        add     xiz,16
        decb    1,(xsp+4)
        j       ne,ssr_loop
ssr_done:
        lda     xsp,xsp+32
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; sn_u8 ngpc_emit_scatter_rings(sn_u16 idx, const SnScatterRing *arr,
;                               sn_u16 rem_sc, sn_u16 sc_off,
;                               sn_s16 cam_x, sn_s16 cam_y, sn_u16 ring_tlo)
;   Emits up to rem_sc active scattered rings starting at sc_off (mod 32).
;   Inlines 4-cell OAM writes for fully on-screen rings (0 <= rsx < 152 && 0 <= rsy < 112).
;   After push xiz (+4) & lda xsp,xsp-4 (+4):
;     (xsp+0)=idx(u8), (xsp+1)=rem_sc(u8), (xsp+2)=slots_left(u8), (xsp+3)=cur_i(u8)
;     (xsp+12)=idx, (xsp+14)=arr, (xsp+18)=rem_sc, (xsp+20)=sc_off,
;     (xsp+22)=cam_x, (xsp+24)=cam_y, (xsp+26)=ring_tlo
; ---------------------------------------------------------------------------
_ngpc_emit_scatter_rings:
        push    xiz
        lda     xsp,xsp-4
        ld      a,(xsp+12)              ; idx
        ld      (xsp+0),a
        cp      a,61
        j       uge,esr_done
        ld      a,(xsp+18)              ; rem_sc
        cp      a,0
        j       eq,esr_done
        ld      (xsp+1),a
        ldb     (xsp+2),32              ; slots_left
        ld      a,(xsp+20)              ; sc_off
        and     a,31
        ld      (xsp+3),a
        ld      xiz,(xsp+14)            ; arr base
esr_loop:
        ld      a,(xsp+3)
        extz    wa
        sll     4,wa                    ; * 16 (sizeof(SnScatterRing))
        extz    xwa
        ld      xiy,xiz
        add     xiy,xwa                 ; XIY = &arr[cur_i]
        cpb     (xiy+0),0
        j       eq,esr_next
        decb    1,(xsp+1)               ; rem_sc--
        ld      wa,(xiy+2)              ; timer
        cp      wa,60
        j       uge,esr_vis
        bit     2,a                     ; (timer & 4)?
        j       ne,esr_next
esr_vis:
        ld      de,(xiy+5)              ; rx = (s16)(qx >> 8)
        sub     de,(xsp+22)             ; - cam_x
        sub     de,8                    ; rsx = rx - cam_x - 8
        ld      wa,de
        add     wa,15
        cp      wa,175
        j       uge,esr_next
        ld      hl,(xiy+9)              ; ry = (s16)(qy >> 8)
        sub     hl,(xsp+24)             ; - cam_y
        sub     hl,16                   ; rsy = ry - cam_y - 16
        ld      wa,hl
        add     wa,15
        cp      wa,135
        j       uge,esr_next
        ; Fast-path: fully on-screen 16x16 ring (0 <= rsx < 152 && 0 <= rsy < 112)
        cp      de,152
        j       uge,esr_slow
        cp      hl,112
        j       uge,esr_slow
        ld      a,(xsp+0)               ; idx
        ld      c,a
        extz    wa
        extz    xwa
        ld      xix,_g_shadow_pal
        add     xix,xwa
        sll     2,xwa
        ld      xiy,_g_shadow_oam
        add     xiy,xwa
        ld      wa,0x0303
        ld      (xix),wa
        ld      (xix+2),wa
        ld      b,e                     ; B = rsx
        ld      h,e
        add     h,8                     ; H = rsx + 8
        ; L = rsy (already in L!)
        ld      a,(xsp+26)              ; A = ring_tlo
        ld      w,0x19                  ; W = SPR_FRONT | 1
        ld      (xiy),wa
        ld      (xiy+2),b
        ld      (xiy+3),l
        inc     1,a
        ld      (xiy+4),wa
        ld      (xiy+6),h
        ld      (xiy+7),l
        add     l,8                     ; L = rsy + 8
        inc     1,a
        ld      (xiy+8),wa
        ld      (xiy+10),b
        ld      (xiy+11),l
        inc     1,a
        ld      (xiy+12),wa
        ld      (xiy+14),h
        ld      (xiy+15),l
        add     c,4
        ld      (xsp+0),c
        cp      c,61
        j       uge,esr_done
        j       esr_next
esr_slow:
        ; Edge-clipped fallback: call _ngpc_put_ring16(idx, rsx, rsy, ring_tlo)
        ld      wa,(xsp+26)             ; ring_tlo
        push    wa                      ; +2
        push    hl                      ; +4 rsy
        push    de                      ; +6 rsx
        ld      a,(xsp+6)               ; idx (0+6)
        extz    wa
        push    wa                      ; +8 idx
        cal     _ngpc_put_ring16
        lda     xsp,xsp+8
        ld      (xsp+0),l               ; idx = return L
        cp      l,61
        j       uge,esr_done
esr_next:
        cpb     (xsp+1),0
        j       eq,esr_done
        ld      a,(xsp+3)
        inc     1,a
        and     a,31
        ld      (xsp+3),a
        decb    1,(xsp+2)
        j       ne,esr_loop
esr_done:
        ld      l,(xsp+0)
        lda     xsp,xsp+4
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; sn_u8 ngpc_prealloc_vis_list(const SnDrawObj *objs, const sn_u8 *vis, sn_u16 cnt,
;                              sn_u16 vram_base, sn_u16 vram_cap, sn_u16 spr_cnt_lim)
;   Allocates dynamic VRAM slots for uncached sprites in vis[0..cnt-1].
;   Returns 1 in L if any new sprite was queued, 0 otherwise.
;   After push XIZ (+4):
;     (xsp+8)=objs, (xsp+12)=vis, (xsp+16)=cnt,
;     (xsp+18)=vram_base, (xsp+20)=vram_cap, (xsp+22)=spr_cnt_lim
; ---------------------------------------------------------------------------
_ngpc_prealloc_vis_list:
        push    xiz
        ld      a,(xsp+16)              ; cnt (low byte, <= 28)
        cp      a,0
        j       eq,pvl_zero
        ld      b,a                     ; B = loop counter
        ld      xiy,(xsp+12)            ; XIY = vis ptr
        ld      xix,_g_spr_vram_used
        ld      c,(xix)                 ; C = used
        ld      xix,_g_spr_cached_cnt
        ld      a,(xix)
        ld      qb,a                    ; QB = ccnt
        ld      xix,_g_spr_pending_cnt
        ld      a,(xix)
        ld      qc,a                    ; QC = pcnt
        ld      iz,0                    ; IZ = changed flag (0 or 1)
pvl_loop:
        ld      a,(xiy+)                ; oidx = *vis++
        extz    wa
        extz    xwa
        sll     3,xwa                   ; oidx * 8
        ld      xhl,(xsp+8)             ; objs
        add     xhl,xwa
        ld      de,(xhl+4)              ; DE = sid
        cp      de,(xsp+22)             ; sid >= spr_cnt_lim?
        j       uge,pvl_next
        extz    xde
        ld      xhl,_g_spr_obj_vram_base
        add     xhl,xde
        add     xhl,xde
        ld      wa,(xhl)
        cp      wa,0
        j       ne,pvl_next             ; already cached
        ; Load oc = g_nghz1_obj_frame_count[sid]
        ld      xix,_g_nghz1_obj_frame_count
        add     xix,xde
        ld      a,(xix)                 ; A = oc
        cp      a,0
        j       eq,pvl_next
        ; Check pcnt < 24 && ccnt < 64 && used + oc <= vram_cap
        cp      qc,24
        j       uge,pvl_next
        cp      qb,64
        j       uge,pvl_next
        extz    wa                      ; WA = oc
        ld      ix,wa                   ; IX = oc
        ld      a,c
        extz    wa
        add     wa,ix                   ; WA = used + oc
        cp      wa,(xsp+20)             ; > vram_cap?
        j       ugt,pvl_next
        ; Allocate slot: g_spr_obj_vram_base[sid] = vram_base + used
        ld      a,c
        extz    wa
        add     wa,(xsp+18)
        ld      (xhl),wa
        ; g_spr_cached_ids[ccnt++] = sid
        ld      a,qb
        extz    wa
        extz    xwa
        add     xwa,xwa
        ld      xhl,_g_spr_cached_ids
        add     xhl,xwa
        ld      (xhl),de
        inc     1,qb
        ; used += oc
        ld      wa,ix
        add     c,a
        ; g_spr_pending_ids[pcnt++] = sid
        ld      a,qc
        extz    wa
        extz    xwa
        add     xwa,xwa
        ld      xhl,_g_spr_pending_ids
        add     xhl,xwa
        ld      (xhl),de
        inc     1,qc
        ld      iz,1
pvl_next:
        dec     1,b
        j       ne,pvl_loop
        cp      iz,0
        j       eq,pvl_zero
        ld      xix,_g_spr_vram_used
        ld      (xix),c
        ld      xix,_g_spr_cached_cnt
        ld      a,qb
        ld      (xix),a
        ld      xix,_g_spr_pending_cnt
        ld      a,qc
        ld      (xix),a
        ld      l,1
        pop     xiz
        ret
pvl_zero:
        ld      l,0
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; void ngpc_copy_words_xor(volatile void *dst, const void *src, sn_u16 count, sn_u16 xor_mask)
;   Copies count u16 words, XORing non-zero words with xor_mask (zero stays 0).
;   (xsp+4)=dst, (xsp+8)=src, (xsp+12)=count, (xsp+14)=xor_mask
; ---------------------------------------------------------------------------
_ngpc_copy_words_xor:
        ld      bc,(xsp+12)
        cp      bc,0
        j       eq,cwx_done
        ld      xde,(xsp+4)
        ld      xhl,(xsp+8)
        ld      ix,(xsp+14)
cwx_loop:
        ld      wa,(xhl+)
        cp      wa,0
        j       eq,cwx_zero
        xor     wa,ix
cwx_zero:
        ld      (xde),wa
        inc     2,xde
        dec     1,bc
        or      bc,bc
        j       nz,cwx_loop
cwx_done:
        ret

; ---------------------------------------------------------------------------
; void ngpc_copy_words_rev_xor(volatile void *dst, const void *src_first, sn_u16 count, sn_u16 xor_mask)
;   Copies count u16 words in reverse from src_first downwards (src_first, src_first-1, ...),
;   XORing non-zero words with xor_mask (zero stays 0).
;   (xsp+4)=dst, (xsp+8)=src_first, (xsp+12)=count, (xsp+14)=xor_mask
; ---------------------------------------------------------------------------
_ngpc_copy_words_rev_xor:
        ld      bc,(xsp+12)
        cp      bc,0
        j       eq,cwrx_done
        ld      xde,(xsp+4)
        ld      xhl,(xsp+8)
        ld      ix,(xsp+14)
cwrx_loop:
        ld      wa,(xhl)
        dec     2,xhl
        cp      wa,0
        j       eq,cwrx_zero
        xor     wa,ix
cwrx_zero:
        ld      (xde),wa
        inc     2,xde
        dec     1,bc
        or      bc,bc
        j       nz,cwrx_loop
cwrx_done:
        ret

; ---------------------------------------------------------------------------
; void ngpc_commit_pending_obj_tiles(void)
;   Inline LDIRW upload of all g_spr_pending_ids[0..g_spr_pending_cnt-1] to VRAM.
; ---------------------------------------------------------------------------
_ngpc_commit_pending_obj_tiles:
        push    xiz
        ld      xix,_g_spr_pending_cnt
        ld      a,(xix)
        cp      a,0
        j       eq,cpot_done
        ldb     (xix),0                 ; g_spr_pending_cnt = 0
        extz    wa
        ld      iz,wa                   ; IZ = count (1..24)
        ld      xix,_g_spr_pending_ids
cpot_loop:
        ld      iy,(xix+)               ; IY = spr_id (u16), XIX += 2
        extz    xiy
        ld      xde,_g_spr_obj_vram_base
        add     xde,xiy
        add     xde,xiy
        ld      de,(xde)                ; DE = base
        cp      de,0
        j       eq,cpot_next
        ld      xhl,_g_nghz1_obj_frame_count
        add     xhl,xiy
        ld      c,(xhl)                 ; C = count (u8)
        cp      c,0
        j       eq,cpot_next
        ; BC = count << 3 (words)
        ld      a,c
        extz    wa
        sll     3,wa
        ld      bc,wa
        ; XDE = 0xA000 + (base << 4)
        extz    xde
        sll     4,xde
        add     xde,0xA000
        ; XHL = _g_nghz1_obj_tiles + (g_nghz1_obj_frame_start[spr_id] << 4)
        ld      xhl,_g_nghz1_obj_frame_start
        add     xhl,xiy
        add     xhl,xiy
        ld      hl,(xhl)
        extz    xhl
        sll     4,xhl
        add     xhl,_g_nghz1_obj_tiles
        ldirw
cpot_next:
        dec     1,iz
        cp      iz,0
        j       ne,cpot_loop
cpot_done:
        pop     xiz
        ret

; ---------------------------------------------------------------------------
; void ngpc_record_dpad_history(sn_u8 *held, sn_u8 *press, sn_u16 dpad_held)
;   Shifts 11-frame rolling D-pad held & press history in 18 register ops.
;   (xsp+4)=held, (xsp+8)=press, (xsp+12)=dpad_held
; ---------------------------------------------------------------------------
_ngpc_record_dpad_history:
        ld      xhl,(xsp+4)
        ld      xde,(xsp+8)
        ld      c,(xsp+12)
        and     c,0x0F
        ld      xwa,(xhl+6)
        ld      (xhl+7),xwa
        ld      xwa,(xhl+2)
        ld      (xhl+3),xwa
        ld      wa,(xhl)
        ld      (xhl+1),wa
        ld      (xhl),c
        cpl     a
        and     c,a
        ld      xwa,(xde+6)
        ld      (xde+7),xwa
        ld      xwa,(xde+2)
        ld      (xde+3),xwa
        ld      wa,(xde)
        ld      (xde+1),wa
        ld      (xde),c
        ret

; ---------------------------------------------------------------------------
; void ngpc_reverse_draw_objs(SnDrawObj *arr, sn_u16 lo, sn_u16 hi)
;   In-place 8-byte SnDrawObj reversal using 32-bit register swaps (zero stack frame).
;   (xsp+4)=arr, (xsp+8)=lo, (xsp+10)=hi
; ---------------------------------------------------------------------------
_ngpc_reverse_draw_objs:
        ld      wa,(xsp+8)              ; lo
        ld      bc,(xsp+10)             ; hi
        cp      wa,bc
        j       uge,rdo_done
        ld      xhl,(xsp+4)             ; arr
        extz    xwa
        sll     3,xwa
        ld      xde,xhl
        add     xde,xwa                 ; XDE = &arr[lo]
        extz    xbc
        sll     3,xbc
        ld      xix,xhl
        add     xix,xbc                 ; XIX = &arr[hi]
rdo_loop:
        ld      xwa,(xde)
        ld      xbc,(xix)
        ld      (xde),xbc
        ld      (xix),xwa
        ld      xwa,(xde+4)
        ld      xbc,(xix+4)
        ld      (xde+4),xbc
        ld      (xix+4),xwa
        add     xde,8
        sub     xix,8
        cp      xde,xix
        j       ult,rdo_loop
rdo_done:
        ret

        end
