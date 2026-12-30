$MAXIMUM

;
; tcg_ngpc_flash_asm.asm - Standalone 512 KiB NGPC Chip 0 Flash primitives.
;
; Stack-resident RAM stubs execute strictly on user stack XSP (never BIOS RAM
; 0x6E00). Placed LAST in makefile.tcg_standalone so ROMEND lands at the true
; physical end of Chip 0 ROM below the 0x278000 save banks.
;
; Entry points (never called from an ISR):
;   void tcg_ngpc_flash_erase_asm(u32 abs_block);
;   void tcg_ngpc_flash_write_bios(const void *src, u32 offset, u32 pages);
;   void tcg_ngpc_flash_program_bytes_asm(u32 abs_addr, const void *src, u16 len);
;

        module  tcg_ngpc_flash_asm

        public  _tcg_ngpc_flash_erase_asm
        public  _tcg_ngpc_flash_write_bios
        public  _tcg_ngpc_flash_program_bytes_asm
        public  _tcg_ngpc_flash_rom_end

FLASH_STUB_SIZE equ     0x68            ; 104 bytes on XSP (>= 101-byte erase stub)
FLASH_WD        equ     0x6F
CART_BASE       equ     0x200000

FLASH   section code large

; ---------------------------------------------------------------------------
; void tcg_ngpc_flash_erase_asm(u32 abs_block)
;   After push xix (+4), push xiy (+4), push xiz (+4):
;     (xsp+16) = abs_block (u32, e.g. 0x278000 or 0x27A000)
; ---------------------------------------------------------------------------
_tcg_ngpc_flash_erase_asm:

        di
        push    xix
        push    xiy
        push    xiz

        ld      xde,(xsp+16)
        lda     xsp,xsp-FLASH_STUB_SIZE

        ; Copy 101-byte position-independent erase stub onto user stack XSP
        push    xde
        lda     xde,xsp+4
        ld      xhl,_tcg_erase_stub
        ld      bc,0x65
        ldir    (xde+),(xhl+)
        pop     xde

        ld      xix,CART_BASE
        ld      xiz,xsp
        ld      xiy,0x0
        ld      a,0x0

        ld      (FLASH_WD),0x4E
        call    xiz
        ld      (FLASH_WD),0x4E

        lda     xsp,xsp+FLASH_STUB_SIZE
        pop     xiz
        pop     xiy
        pop     xix
        ei      0
        ret

; ---------------------------------------------------------------------------
; void tcg_ngpc_flash_write_bios(const void *src, u32 offset, u32 pages)
;   Invokes NGPC BIOS VECT_FLASHWRITE (rw3 = 0x0006, ra3 = 0 = Chip 0).
; ---------------------------------------------------------------------------
_tcg_ngpc_flash_write_bios:

        di
        ld      xhl,(xsp+4)
        ld      xde,(xsp+8)
        ld      xbc,(xsp+12)
        ld      xhl3,xhl
        ld      xde3,xde
        ld      xbc3,xbc
        ld      ra3,0
        ld      rw3,0x0006
        ld      (FLASH_WD),0x4E
        swi     1
        ld      (FLASH_WD),0x4E
        ei      0
        ret

; ---------------------------------------------------------------------------
; void tcg_ngpc_flash_program_bytes_asm(u32 abs_addr, const void *src, u16 len)
;   Byte-level AMD flash programming from user stack XSP (used by devtrace).
;   After push xix (+4), push xiy (+4), push xiz (+4):
;     (xsp+16) = abs_addr (u32)
;     (xsp+20) = src (const void *)
;     (xsp+24) = len (u16)
; ---------------------------------------------------------------------------
_tcg_ngpc_flash_program_bytes_asm:

        di
        push    xix
        push    xiy
        push    xiz

        ld      bc,(xsp+24)
        cp      bc,0
        j       eq,tcg_fpb_done

        ld      xde,(xsp+16)
        ld      xhl,(xsp+20)
        lda     xsp,xsp-FLASH_STUB_SIZE

        push    xde
        push    xhl
        push    xbc
        lda     xde,xsp+12
        ld      xhl,_tcg_prog_stub
        ld      bc,0x60
        ldir    (xde+),(xhl+)
        pop     xbc
        pop     xhl
        pop     xde

        ld      xix,CART_BASE
        ld      xiz,xsp
        ld      (FLASH_WD),0x4E
        call    xiz
        ld      (FLASH_WD),0x4E

        lda     xsp,xsp+FLASH_STUB_SIZE

tcg_fpb_done:
        pop     xiz
        pop     xiy
        pop     xix
        ei      0
        ret

; Position-independent AMD byte-program loop stub (runs from user stack XSP)
;   Input: XIX = 0x200000, XDE = dest, XHL = src, BC = len (> 0)
_tcg_prog_stub:
tcg_ps_loop:
        db      0x08,0x6F,0x4E
        db      0xF3,0xF1,0x55,0x55,0x00,0xAA
        db      0xF3,0xF1,0xAA,0x2A,0x00,0x55
        db      0xF3,0xF1,0x55,0x55,0x00,0xA0
        ld      a,(xhl+)
        ld      (xde),a
        and     a,0x80
        ld      iy,0x0FFF
tcg_ps_poll:
        db      0x08,0x6F,0x4E
        ld      w,(xde)
        and     w,0x80
        cp      w,a
        jr      eq,tcg_ps_ok
        dec     1,iy
        cp      iy,0
        jr      ne,tcg_ps_poll
tcg_ps_ok:
        inc     1,xde
        dec     1,bc
        cp      bc,0
        jr      ne,tcg_ps_loop
        db      0xF3,0xF1,0x55,0x55,0x00,0xF0
        db      0x0E

; Position-independent AMD sector erase stub with watchdog refresh (101 bytes)
_tcg_erase_stub:
        db      0xF3,0xF1,0x55,0x55,0x00,0xAA,0xF3,0xF1,0xAA,0x2A,0x00,0x55
        db      0xF3,0xF1,0x55,0x55,0x00,0xF0,0x00,0x00,0xF3,0xF1,0x55,0x55
        db      0x00,0xAA,0xF3,0xF1,0xAA,0x2A,0x00,0x55,0xF3,0xF1,0x55,0x55
        db      0x00,0x80,0xF3,0xF1,0x55,0x55,0x00,0xAA,0xF3,0xF1,0xAA,0x2A
        db      0x00,0x55,0xB2,0x00,0x30,0x08,0x6F,0x4E,0x82,0x3F,0xFF,0x66
        db      0x15,0xED,0x61,0xED,0xCF,0xFF,0xFF,0x1F,0x00,0x66,0x09,0xB2
        db      0xCD,0x66,0xEA,0x82,0x3F,0xFF,0x66,0x02,0x21,0xFF,0xF3,0xF1
        db      0x55,0x55,0x00,0xAA,0xF3,0xF1,0xAA,0x2A,0x00,0x55,0xF3,0xF1
        db      0x55,0x55,0x00,0xF0,0x0E

; Dedicated trailing section so _tcg_ngpc_flash_rom_end sits at true physical ROM end
ROMEND  section code large

_tcg_ngpc_flash_rom_end:
        db      0xFF,0xFF,0xFF,0xFF

        end
