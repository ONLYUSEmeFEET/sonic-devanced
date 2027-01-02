; tcg_ngpc_crt0.asm - Standalone NGPC Tiny Chao Garden cartridge header,
; deterministic CRT0 startup, and low-level BIOS/IRQ helpers.
;
; Keeps the 64-byte SNK cartridge header at 0x200000 (f_header) without
; placing C string literals inside src/v2/.
;
; Entry sequence (_tcg_crt0_start):
;   1. Disables interrupts, clears watchdog, sets XSP = _StackTop
;   2. Calls SNK SYS_PATCH (fixes early OS_VERSION == 0 shutdown quirk)
;   3. Zeros .bss (_Bss_START .. _Bss_START + _Bss_SIZE)
;   4. Copies .data (_DataROM_START -> _DataRAM_START, _DataROM_SIZE bytes)
;   5. Calls _main

        $MAXIMUM
        module  tcg_ngpc_crt0

        public  _tcg_crt0_start
        public  _tcg_hw_di
        public  _tcg_hw_ei
        public  _tcg_bios_shutdown
        public  _tcg_bios_sysfontset
        public  _tcg_ngpc_flash_erase_block_bios

        extern  large _main
        extern  large SYS_PATCH
        extern  large _Bss_START
        extern  large _Bss_SIZE
        extern  large _DataROM_START
        extern  large _DataRAM_START
        extern  large _DataROM_SIZE
        extern  large _StackTop

; 64-byte SNK NGPC cartridge header placed at 0x200000 by ngpc.lcf (far_startup)
f_header section code large align=2,2
        ; 0x00..0x1B: " LICENSED BY SNK CORPORATION" (28 bytes)
        db      0x20,0x4C,0x49,0x43,0x45,0x4E,0x53,0x45
        db      0x44,0x20,0x42,0x59,0x20,0x53,0x4E,0x4B
        db      0x20,0x43,0x4F,0x52,0x50,0x4F,0x52,0x41
        db      0x54,0x49,0x4F,0x4E
        ; 0x1C..0x1F: Entry point pointer
        dd      _tcg_crt0_start
        ; 0x20..0x21: Cart ID (0x0000)
        dw      0x0000
        ; 0x22..0x23: System code (0x00 subcode, 0x10 = NGPC color mode)
        dw      0x1000
        ; 0x24..0x2F: Cart title "TINY CHAO   " (12 bytes)
        db      0x54,0x49,0x4E,0x59,0x20,0x43,0x48,0x41
        db      0x4F,0x20,0x20,0x20
        ; 0x30..0x3F: Reserved (16 bytes)
        dd      0,0,0,0

f_code  section code large align=2,2

_tcg_crt0_start:
        di
        ld      (0x6F),0x4E
        ld      XSP,_StackTop

        call    SYS_PATCH

        ; Zero .bss (_Bss_START .. _Bss_START + _Bss_SIZE)
        ld      XBC,_Bss_SIZE
        or      BC,BC
        j       z,_crt0_bss_done
        ld      XDE,_Bss_START
        ld      A,0
_crt0_bss_loop:
        ld      (XDE+),A
        dec     1,BC
        or      BC,BC
        j       nz,_crt0_bss_loop
_crt0_bss_done:

        ; Copy .data (_DataROM_START -> _DataRAM_START, _DataROM_SIZE bytes)
        ld      XBC,_DataROM_SIZE
        or      BC,BC
        j       z,_crt0_data_done
        ld      XHL,_DataROM_START
        ld      XDE,_DataRAM_START
        ldir    (XDE+),(XHL+)
_crt0_data_done:

        ld      (0x6F),0x4E
        call    _main
_crt0_halt:
        ld      (0x6F),0x4E
        j       _crt0_halt

_tcg_hw_di:
        di
        ret

_tcg_hw_ei:
        ei      0
        ret

_tcg_bios_shutdown:
        ld      ra3,3
        ld      rw3,0
        swi     1
        ret

_tcg_bios_sysfontset:
        ld      ra3,3
        ld      rw3,5
        swi     1
        ret

_tcg_ngpc_flash_erase_block_bios:
        di
        ld      a,(xsp+4)
        ld      b,(xsp+6)
        ld      ra3,a
        ld      rb3,b
        ld      rw3,0x0008
        ld      (0x6F),0x4E
        swi     1
        ld      (0x6F),0x4E
        ei      0
        ret

        end
