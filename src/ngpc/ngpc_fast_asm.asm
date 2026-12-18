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
        public  _ngpc_k2ge_release_col
        public  _ngpc_k2ge_release_row
        public  _ngpc_k2ge_draw_col_span
        public  _ngpc_k2ge_draw_row_span
        public  _ngpc_put_metacells
        public  _ngpc_put_ring16
        public  _ngpc_height_y_rot_16
        public  _ngpc_height_x_rot_16

        extern  _g_k2ge_rom_to_vram
        extern  _g_k2ge_slot_ref
        extern  _g_k2ge_free_slots
        extern  _g_k2ge_free_top
        extern  _k2ge_cache_load_miss
        extern  _g_sn_div12_lut256
        extern  _g_sn_rem12_lut256
        extern  _g_sn_mul12_lut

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
; Helper (internal): release old SCR1 tile slot in WA (clobbers XWA, XHL, XBC)
; ---------------------------------------------------------------------------
rel_slot_wa:
        and     wa,0x01FF
        cp      wa,0
        j       eq,rel_slot_ret
        cp      wa,0x0140
        j       uge,rel_slot_ret
        extz    xwa
        ld      xhl,xwa
        add     xhl,xhl
        ld      xbc,_g_k2ge_slot_ref
        add     xhl,xbc
        cpw     (xhl),0
        j       eq,rel_slot_ret
        decw    1,(xhl)
        cpw     (xhl),0
        j       ne,rel_slot_ret
        ld      bc,(_g_k2ge_free_top)
        cp      bc,0x013F
        j       uge,rel_slot_ret
        ld      hl,bc
        extz    xhl
        inc     1,bc
        ld      (_g_k2ge_free_top),bc
        add     xhl,xhl
        ld      xbc,_g_k2ge_free_slots
        add     xhl,xbc
        ld      (xhl),wa
rel_slot_ret:
        ret

; ---------------------------------------------------------------------------
; void ngpc_k2ge_release_col(sn_u16 map_x, sn_u16 map_y, sn_u16 rows)
; ---------------------------------------------------------------------------
_ngpc_k2ge_release_col:
        ld      ix,(xsp+8)
        cp      ix,0
        j       eq,rcol_done
        ld      de,(xsp+6)
        and     de,0x1F
        sll     6,de
        ld      wa,(xsp+4)
        and     wa,0x1F
        add     wa,wa
        or      de,wa
        extz    xde
        add     xde,0x9000
rcol_loop:
        ld      wa,(xde)
        cp      wa,0
        j       eq,rcol_next
        ldw     (xde),0
        and     wa,0x01FF
        cp      wa,0
        j       eq,rcol_next
        cp      wa,0x0140
        j       uge,rcol_next
        extz    xwa
        ld      xhl,xwa
        add     xhl,xhl
        ld      xbc,_g_k2ge_slot_ref
        add     xhl,xbc
        cpw     (xhl),0
        j       eq,rcol_next
        decw    1,(xhl)
        cpw     (xhl),0
        j       ne,rcol_next
        ld      bc,(_g_k2ge_free_top)
        cp      bc,0x013F
        j       uge,rcol_next
        ld      hl,bc
        extz    xhl
        inc     1,bc
        ld      (_g_k2ge_free_top),bc
        add     xhl,xhl
        ld      xbc,_g_k2ge_free_slots
        add     xhl,xbc
        ld      (xhl),wa
rcol_next:
        add     xde,0x40
        cp      xde,0x9800
        j       ult,rcol_nowrap
        sub     xde,0x0800
rcol_nowrap:
        dec     1,ix
        cp      ix,0
        j       ne,rcol_loop
rcol_done:
        ret

; ---------------------------------------------------------------------------
; void ngpc_k2ge_release_row(sn_u16 map_x, sn_u16 map_y, sn_u16 cols)
; ---------------------------------------------------------------------------
_ngpc_k2ge_release_row:
        ld      ix,(xsp+8)
        cp      ix,0
        j       eq,rrow_done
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
rrow_loop:
        ld      wa,(xde)
        cp      wa,0
        j       eq,rrow_next
        ldw     (xde),0
        and     wa,0x01FF
        cp      wa,0
        j       eq,rrow_next
        cp      wa,0x0140
        j       uge,rrow_next
        extz    xwa
        ld      xhl,xwa
        add     xhl,xhl
        ld      xbc,_g_k2ge_slot_ref
        add     xhl,xbc
        cpw     (xhl),0
        j       eq,rrow_next
        decw    1,(xhl)
        cpw     (xhl),0
        j       ne,rrow_next
        ld      bc,(_g_k2ge_free_top)
        cp      bc,0x013F
        j       uge,rrow_next
        ld      hl,bc
        extz    xhl
        inc     1,bc
        ld      (_g_k2ge_free_top),bc
        add     xhl,xhl
        ld      xbc,_g_k2ge_free_slots
        add     xhl,xbc
        ld      (xhl),wa
rrow_next:
        add     xde,2
        cp      xde,xiy
        j       ult,rrow_nowrap
        sub     xde,0x40
rrow_nowrap:
        dec     1,ix
        cp      ix,0
        j       ne,rrow_loop
rrow_done:
        ret

; ---------------------------------------------------------------------------
; void ngpc_k2ge_draw_col_span(map_x, map_y, mt_tid, mt_pal, count)
; ---------------------------------------------------------------------------
_ngpc_k2ge_draw_col_span:
        push    xiz
        ld      iz,(xsp+20)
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
        ld      xiy,(xsp+16)
dcol_loop:
        ld      bc,(xix)
        ld      wa,bc
        and     wa,0x0FFF
        cp      wa,0
        j       ne,dcol_solid
        ld      wa,(xde)
        cp      wa,0
        j       eq,dcol_next
        ldw     (xde),0
        cal     rel_slot_wa
        j       dcol_next
dcol_solid:
        ld      qiz,bc
        ld      bc,wa
        ld      wa,(xde)
        cp      wa,0
        j       eq,dcol_no_old
        push    bc
        cal     rel_slot_wa
        pop     bc
dcol_no_old:
        cp      bc,0x0400
        j       uge,dcol_zero_slot
        ld      hl,bc
        extz    xhl
        add     xhl,xhl
        ld      xwa,_g_k2ge_rom_to_vram
        add     xhl,xwa
        ld      hl,(xhl)
        cp      hl,0
        j       ne,dcol_have_slot
        push    xde
        push    xix
        push    xiy
        push    bc
        cal     _k2ge_cache_load_miss
        inc     2,xsp
        pop     xiy
        pop     xix
        pop     xde
        j       dcol_have_slot
dcol_zero_slot:
        ld      hl,0
dcol_have_slot:
        ld      wa,hl
        extz    xwa
        add     xwa,xwa
        ld      xbc,_g_k2ge_slot_ref
        add     xwa,xbc
        incw    1,(xwa)
        ld      a,(xiy)
        add     a,a
        ld      w,a
        ld      a,0
        ld      bc,qiz
        and     bc,0xC000
        or      wa,bc
        or      wa,hl
        ld      (xde),wa
dcol_next:
        add     xix,0x18
        add     xiy,0x0C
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
; void ngpc_k2ge_draw_row_span(map_x, map_y, mt_tid, mt_pal, count)
; ---------------------------------------------------------------------------
_ngpc_k2ge_draw_row_span:
        push    xiz
        ld      iz,(xsp+20)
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
        ld      xiy,(xsp+16)
drow_loop:
        ld      bc,(xix)
        ld      wa,bc
        and     wa,0x0FFF
        cp      wa,0
        j       ne,drow_solid
        ld      wa,(xde)
        cp      wa,0
        j       eq,drow_next
        ldw     (xde),0
        cal     rel_slot_wa
        j       drow_next
drow_solid:
        ld      qiz,bc
        ld      bc,wa
        ld      wa,(xde)
        cp      wa,0
        j       eq,drow_no_old
        push    bc
        cal     rel_slot_wa
        pop     bc
drow_no_old:
        cp      bc,0x0400
        j       uge,drow_zero_slot
        ld      hl,bc
        extz    xhl
        add     xhl,xhl
        ld      xwa,_g_k2ge_rom_to_vram
        add     xhl,xwa
        ld      hl,(xhl)
        cp      hl,0
        j       ne,drow_have_slot
        push    xde
        push    xix
        push    xiy
        push    bc
        cal     _k2ge_cache_load_miss
        inc     2,xsp
        pop     xiy
        pop     xix
        pop     xde
        j       drow_have_slot
drow_zero_slot:
        ld      hl,0
drow_have_slot:
        ld      wa,hl
        extz    xwa
        add     xwa,xwa
        ld      xbc,_g_k2ge_slot_ref
        add     xwa,xbc
        incw    1,(xwa)
        ld      a,(xiy)
        add     a,a
        ld      w,a
        ld      a,0
        ld      bc,qiz
        and     bc,0xC000
        or      wa,bc
        or      wa,hl
        ld      (xde),wa
drow_next:
        add     xix,2
        inc     1,xiy
        add     xde,2
        ld      wa,de
        and     wa,0x3E
        cp      wa,0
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
        ld      xhl,0x8C00
        add     xhl,xwa
        sll     2,xwa
        ld      xde,0x8800
        add     xde,xwa

        ld      xix,(xsp+14)
        ld      xiy,(xsp+18)
        ld      xiz,(xsp+22)

        ld      a,(xsp+29)
        and     a,0x80
        cp      a,0
        j       ne,pm_hflip_entry

pm_norm_loop:
        ld      a,(xix)
        exts    wa
        add     wa,(xsp+10)
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,pm_norm_adv
        ld      a,(xiy)
        exts    wa
        add     wa,(xsp+12)
        ld      (xde+3),a
        add     wa,7
        cp      wa,159
        j       uge,pm_norm_adv
        ld      wa,(xsp+28)
        ld      (xde),wa
        add     xde,4
        ld      a,(xiz)
        ld      (xhl),a
        inc     1,xhl
        inc     1,c
        cp      c,0x40
        j       uge,pm_done
pm_norm_adv:
        inc     1,xix
        inc     1,xiy
        inc     1,xiz
        incb    1,(xsp+28)
        dec     1,b
        cp      b,0
        j       ne,pm_norm_loop
        j       pm_done

pm_hflip_entry:
        ld      wa,(xsp+10)
        sub     wa,8
        ld      (xsp+10),wa
pm_hf_loop:
        ld      a,(xix)
        exts    wa
        neg     wa
        add     wa,(xsp+10)
        ld      (xde+2),a
        add     wa,7
        cp      wa,167
        j       uge,pm_hf_adv
        ld      a,(xiy)
        exts    wa
        add     wa,(xsp+12)
        ld      (xde+3),a
        add     wa,7
        cp      wa,159
        j       uge,pm_hf_adv
        ld      wa,(xsp+28)
        ld      (xde),wa
        add     xde,4
        ld      a,(xiz)
        ld      (xhl),a
        inc     1,xhl
        inc     1,c
        cp      c,0x40
        j       uge,pm_done
pm_hf_adv:
        inc     1,xix
        inc     1,xiy
        inc     1,xiz
        incb    1,(xsp+28)
        dec     1,b
        cp      b,0
        j       ne,pm_hf_loop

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
        ; Coarse cull: rsx <= -16 || rsx >= 160 || rsy <= -16 || rsy >= 152
        ld      wa,ix
        add     wa,15
        cp      wa,175
        j       uge,pr_ret
        ld      wa,iy
        add     wa,15
        cp      wa,167
        j       uge,pr_ret

        ; XDE = HW_SPR_DATA + (idx << 2), XHL = HW_SPR_PAL + idx
        ld      a,c
        extz    wa
        extz    xwa
        ld      xhl,0x8C00
        add     xhl,xwa
        sll     2,xwa
        ld      xde,0x8800
        add     xde,xwa

        ; Fast-path: fully on-screen (0 <= rsx <= 144, 0 <= rsy <= 136, idx <= 60)
        cp      c,61
        j       uge,pr_clip
        cp      ix,145
        j       uge,pr_clip
        cp      iy,137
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
        ; Top row (rsy > -8 && rsy < 152)
        ld      wa,iy
        add     wa,7
        cp      wa,159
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
        cp      wa,159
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
        push    hl                      ; save cy
        srl     3,wa                    ; tx
        ld      b,0
        cp      wa,0x0100
        j       ult,gtc_tx_lut
        cp      wa,0x03C0
        j       ult,gtc_tx_480
        sub     wa,0x03C0
        add     b,80
gtc_tx_480:
        cp      wa,0x01E0
        j       ult,gtc_tx_240a
        sub     wa,0x01E0
        add     b,40
gtc_tx_240a:
        cp      wa,0x00F0
        j       ult,gtc_tx_240b
        sub     wa,0x00F0
        add     b,20
gtc_tx_240b:
        cp      wa,0x00F0
        j       ult,gtc_tx_lut
        sub     wa,0x00F0
        add     b,20
gtc_tx_lut:
        extz    xwa
        ld      xhl,_g_sn_div12_lut256
        add     xhl,xwa
        ld      e,(xhl)
        add     b,e                     ; B = mx
        ld      xhl,_g_sn_rem12_lut256
        add     xhl,xwa
        ld      c,(xhl)                 ; C = rx

        pop     wa                      ; restore cy
        srl     3,wa                    ; ty
        ld      d,0
        cp      wa,0x0100
        j       ult,gtc_ty_lut
        cp      wa,0x03C0
        j       ult,gtc_ty_480
        sub     wa,0x03C0
        add     d,80
gtc_ty_480:
        cp      wa,0x01E0
        j       ult,gtc_ty_240a
        sub     wa,0x01E0
        add     d,40
gtc_ty_240a:
        cp      wa,0x00F0
        j       ult,gtc_ty_240b
        sub     wa,0x00F0
        add     d,20
gtc_ty_240b:
        cp      wa,0x00F0
        j       ult,gtc_ty_lut
        sub     wa,0x00F0
        add     d,20
gtc_ty_lut:
        extz    xwa
        ld      xhl,_g_sn_div12_lut256
        add     xhl,xwa
        ld      e,(xhl)
        add     d,e                     ; D = my
        ld      xhl,_g_sn_rem12_lut256
        add     xhl,xwa
        ld      e,(xhl)                 ; E = ry

        ld      a,d
        extz    wa
        ld      hl,(xix+0x18)
        mul     xwa,hl
        ld      l,b
        ld      h,0
        add     wa,hl
        extz    xwa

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

        ld      a,e
        extz    wa
        extz    xwa
        ld      xiy,_g_sn_mul12_lut
        add     xiy,xwa
        ld      a,(xiy)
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
        cp      hl,0
        j       ne,hy_nonzero
        ld      xde,(xsp+18)
        or      xde,xde
        j       eq,hy_ret0
        ld      a,0
        ld      (xde),a
hy_ret0:
        ld      hl,0
        pop     xiz
        ret

hy_nonzero:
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
        cp      hl,0
        j       ne,hx_nonzero
        ld      xde,(xsp+18)
        or      xde,xde
        j       eq,hx_ret0
        ld      a,0
        ld      (xde),a
hx_ret0:
        ld      hl,0
        pop     xiz
        ret

hx_nonzero:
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

        end
