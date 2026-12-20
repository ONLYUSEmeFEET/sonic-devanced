$MAXIMUM

;
; ngpc_flash_asm.asm - Hardware-validated Flash erase/write primitives
;
; Adapted from NgpCraft_base_template (MIT License).
; Three entry points, called only by sn_save_v2.c (never from an ISR):
;   _ngpc_flash_erase_asm(u32 abs_block)
;   _ngpc_flash_write_bios(const void *src, u32 offset, u32 pages)
;   _ngpc_flash_write_chip_bios(const void *src, u32 offset, u32 pages, u8 chip)
;

        module  ngpc_flash_asm

        public  _ngpc_flash_erase_asm
        public  _ngpc_flash_write_bios
        public  _ngpc_flash_write_chip_bios
        public  _ngpc_flash_rom_end

FLASH_RAM       equ     0x6E00
FLASH_WD        equ     0x6F
CART_BASE       equ     0x200000
CHIP1_BASE      equ     0x800000

FLASH   section code large

_ngpc_flash_erase_asm:

        di
        push    xix
        push    xiy

        push    xbc
        ld      xde,FLASH_RAM
        ld      xhl,_erase_stub
        ld      bc,0x65
        db      0x83,0x11
        pop     xbc

        ld      xde,(xsp+12)            ; return addr (4) + xix (4) + xiy (4) = +12
        ld      xix,CART_BASE
        cp      xde,CHIP1_BASE
        j       ult,erase_chip0
        ld      xix,CHIP1_BASE
erase_chip0:
        ld      xiy,0x0
        ld      a,0x0

        ld      (FLASH_WD),0x4E
        call    FLASH_RAM

        ld      (FLASH_WD),0x4E
        pop     xiy
        pop     xix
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

_ngpc_flash_rom_end:
        db      0xFF,0xFF,0xFF,0xFF

        end
