$MAXIMUM

;
; ngpc_flash_asm.asm - Hardware-validated Flash erase/write primitives
;
; Adapted from NgpCraft_base_template (MIT License).
; Four entry points (never called from an ISR):
;   _ngpc_flash_erase_asm(u32 abs_block)
;   _ngpc_flash_write_bios(const void *src, u32 offset, u32 pages)
;   _ngpc_flash_write_chip_bios(const void *src, u32 offset, u32 pages, u8 chip)
;   _ngpc_flash_program_bytes_asm(u32 abs_addr, const void *src, u16 len)
;
; TD-02: RAM-resident flash stubs execute from user stack XSP (never BIOS RAM 0x6E00).
;

        module  ngpc_flash_asm

        public  _ngpc_flash_erase_asm
        public  _ngpc_flash_erase_block_bios
        public  _ngpc_flash_write_bios
        public  _ngpc_flash_write_chip_bios
        public  _ngpc_flash_program_bytes_asm
        public  _ngpc_flash_rom_end

FLASH_STUB_SIZE equ     0x68            ; 104 bytes on XSP (>= 101-byte erase stub)
FLASH_WD        equ     0x6F
CART_BASE       equ     0x200000
CHIP1_BASE      equ     0x800000

FLASH   section code large

; ---------------------------------------------------------------------------
; void ngpc_flash_erase_asm(u32 abs_block)
;   After push xix (+4), push xiy (+4), push xiz (+4):
;     (xsp+16) = abs_block (u32)
; ---------------------------------------------------------------------------
_ngpc_flash_erase_asm:

        di
        push    xix
        push    xiy
        push    xiz

        ld      xde,(xsp+16)            ; abs_block
        lda     xsp,xsp-FLASH_STUB_SIZE

        ; Copy 101-byte position-independent erase stub onto user stack XSP
        push    xde
        lda     xde,xsp+4
        ld      xhl,_erase_stub
        ld      bc,0x65
        ldir    (xde+),(xhl+)
        pop     xde

        ld      xix,CART_BASE
        cp      xde,CHIP1_BASE
        j       ult,erase_chip0
        ld      xix,CHIP1_BASE
erase_chip0:
        ld      xiz,xsp                 ; stub entry on user stack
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

_ngpc_flash_erase_block_bios:

        di
        ld      a,(xsp+4)
        ld      b,(xsp+6)
        ld      ra3,a
        ld      rb3,b
        ld      rw3,0x0008
        ld      (FLASH_WD),0x4E
        swi     1
        ld      (FLASH_WD),0x4E
        ei      0
        ret

_ngpc_flash_write_bios:

        di
        ld      xhl,(xsp+4)
        ld      xde,(xsp+8)
        ld      xbc,(xsp+12)
        ld      a,0
        j       flash_write_common

_ngpc_flash_write_chip_bios:

        di
        ld      xhl,(xsp+4)
        ld      xde,(xsp+8)
        ld      xbc,(xsp+12)
        ld      a,(xsp+16)
flash_write_common:
        ld      xhl3,xhl
        ld      xde3,xde
        ld      xbc3,xbc
        ld      ra3,a
        ld      rw3,0x0006
        ld      (FLASH_WD),0x4E
        swi     1
        ld      (FLASH_WD),0x4E
        ei      0
        ret

; ---------------------------------------------------------------------------
; void ngpc_flash_program_bytes_asm(u32 abs_addr, const void *src, u16 len)
;   After push xix (+4), push xiy (+4), push xiz (+4):
;     (xsp+16) = abs_addr (u32)
;     (xsp+20) = src (const void *)
;     (xsp+24) = len (u16)
; ---------------------------------------------------------------------------
_ngpc_flash_program_bytes_asm:

        di
        push    xix
        push    xiy
        push    xiz

        ld      bc,(xsp+24)             ; len
        cp      bc,0
        j       eq,fpb_done

        ld      xde,(xsp+16)            ; abs_addr
        ld      xhl,(xsp+20)            ; src
        lda     xsp,xsp-FLASH_STUB_SIZE

        ; Copy position-independent byte-program stub onto user stack XSP
        push    xde
        push    xhl
        push    xbc
        lda     xde,xsp+12
        ld      xhl,_prog_stub
        ld      bc,0x60
        ldir    (xde+),(xhl+)
        pop     xbc
        pop     xhl
        pop     xde

        ld      xix,CART_BASE
        cp      xde,CHIP1_BASE
        j       ult,fpb_chip0
        ld      xix,CHIP1_BASE
fpb_chip0:
        ld      xiz,xsp                 ; stub entry on user stack
        ld      (FLASH_WD),0x4E
        call    xiz
        ld      (FLASH_WD),0x4E

        lda     xsp,xsp+FLASH_STUB_SIZE

fpb_done:
        pop     xiz
        pop     xiy
        pop     xix
        ei      0
        ret

; Position-independent AMD byte-program loop stub (runs from user stack XSP)
;   Input: XIX = chip base (0x200000 or 0x800000), XDE = dest, XHL = src, BC = len (> 0)
_prog_stub:
ps_loop:
        db      0x08,0x6F,0x4E          ; ld (FLASH_WD),0x4E
        db      0xF3,0xF1,0x55,0x55,0x00,0xAA  ; ld (xix+0x5555),0xAA
        db      0xF3,0xF1,0xAA,0x2A,0x00,0x55  ; ld (xix+0x2AAA),0x55
        db      0xF3,0xF1,0x55,0x55,0x00,0xA0  ; ld (xix+0x5555),0xA0
        ld      a,(xhl+)
        ld      (xde),a
        and     a,0x80
        ld      iy,0x0200
ps_poll:
        db      0x08,0x6F,0x4E          ; ld (FLASH_WD),0x4E
        ld      w,(xde)
        and     w,0x80
        cp      w,a
        jr      eq,ps_ok
        dec     1,iy
        cp      iy,0
        jr      ne,ps_poll
ps_ok:
        inc     1,xde
        dec     1,bc
        cp      bc,0
        jr      ne,ps_loop
        db      0xF3,0xF1,0x55,0x55,0x00,0xF0  ; ld (xix+0x5555),0xF0 (read mode)
        db      0x0E                           ; ret
_prog_stub_end:

; Position-independent AMD sector erase stub with watchdog refresh (101 bytes)
_erase_stub:
        db      0xF3,0xF1,0x55,0x55,0x00,0xAA,0xF3,0xF1,0xAA,0x2A,0x00,0x55
        db      0xF3,0xF1,0x55,0x55,0x00,0xF0,0x00,0x00,0xF3,0xF1,0x55,0x55
        db      0x00,0xAA,0xF3,0xF1,0xAA,0x2A,0x00,0x55,0xF3,0xF1,0x55,0x55
        db      0x00,0x80,0xF3,0xF1,0x55,0x55,0x00,0xAA,0xF3,0xF1,0xAA,0x2A
        db      0x00,0x55,0xB2,0x00,0x30,0x08,0x6F,0x4E,0x82,0x3F,0xFF,0x66
        db      0x15,0xED,0x61,0xED,0xCF,0xFF,0xFF,0x1F,0x00,0x66,0x09,0xB2
        db      0xCD,0x66,0xEA,0x82,0x3F,0xFF,0x66,0x02,0x21,0xFF,0xF3,0xF1
        db      0x55,0x55,0x00,0xAA,0xF3,0xF1,0xAA,0x2A,0x00,0x55,0xF3,0xF1
        db      0x55,0x55,0x00,0xF0,0x0E

ROMEND  section code large

_ngpc_flash_rom_end:
        db      0xFF,0xFF,0xFF,0xFF

        end
