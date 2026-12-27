; crt0.asm - Deterministic NGPC startup bootstrap (TD-03, TD-31)
;
; Runs before main() via cart_entry:
;   1. Disables interrupts, clears watchdog, sets XSP = _StackTop (0x6000)
;   2. Calls SNK SYS_PATCH (fixes early OS_VERSION == 0 shutdown bug)
;   3. Zeros .bss (_Bss_START .. _Bss_END) for battery-backed RAM determinism
;   4. Copies .data (_DataROM_START -> _DataRAM_START, _DataROM_SIZE bytes)
;   5. Jumps to _main

        $MAXIMUM
        module  crt0_asm
        public  _sn_crt0_start

        extern  large _main
        extern  large SYS_PATCH
        extern  large _Bss_START
        extern  large _Bss_SIZE
        extern  large _DataROM_START
        extern  large _DataRAM_START
        extern  large _DataROM_SIZE
        extern  large _StackTop

f_code  section code large align=2,2

_sn_crt0_start:
        di
        ld      (0x6F),0x4E             ; clear watchdog
        ld      XSP,_StackTop           ; deterministic user stack top

        call    SYS_PATCH               ; SNK early-BIOS system patch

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

        ld      (0x6F),0x4E             ; clear watchdog before entering C
        call    _main
_crt0_halt:
        ld      (0x6F),0x4E
        j       _crt0_halt

        end
