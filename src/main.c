/*
 * Sonic Devanced - Neo Geo Pocket Color starter ROM
 *
 * Verifies the NgpCraft TLCS-900/H build pipeline and demonstrates the K2GE
 * hardware viewport window registers (OPTION toggles a 3:2 letterbox frame).
 */

#include "hw/ngpc_regs.h"

/* --------------------------------------------------------------------------
 * Cartridge header (must remain the first constants in the first object)
 * -------------------------------------------------------------------------- */
extern void main(void);
typedef void (*Entry)(void);

const char  cart_licensed[28] = " LICENSED BY SNK CORPORATION";
const Entry cart_entry        = main;
const short cart_id           = 0;
const short cart_system       = 0x1000;          /* 0x10 = NGPC color mode */
const char  cart_title[12]    = "SONIC DEVANC";  /* exactly 12 characters  */
const long  cart_reserved[4]  = { 0, 0, 0, 0 };

/* --------------------------------------------------------------------------
 * State
 * -------------------------------------------------------------------------- */
static volatile u8 g_vblank_flag = 0;

/* --------------------------------------------------------------------------
 * BIOS calls
 * -------------------------------------------------------------------------- */
static void bios_shutdown(void)
{
    __asm(" ld rw3,0");            /* VECT_SHUTDOWN */
    __asm(" ldf 3");
    __asm(" add w,w");
    __asm(" add w,w");
    __asm(" ld xix,0xfffe00");
    __asm(" ld xix,(xix+w)");
    __asm(" call xix");
}

static void bios_load_font(void)
{
    __asm(" ld ra3,3");
    __asm(" ld rw3,5");            /* VECT_SYSFONTSET */
    __asm(" ldf 3");
    __asm(" add w,w");
    __asm(" add w,w");
    __asm(" ld xix,0xfffe00");
    __asm(" ld xix,(xix+w)");
    __asm(" call xix");
}

/* --------------------------------------------------------------------------
 * Interrupt handlers
 * -------------------------------------------------------------------------- */
void __interrupt isr_none(void)
{
}

void __interrupt isr_vblank(void)
{
    HW_WATCHDOG = WATCHDOG_CLEAR;
    if (HW_USR_SHUTDOWN) {
        bios_shutdown();
        for (;;) {
        }
    }
    g_vblank_flag = 1;
}

/* --------------------------------------------------------------------------
 * Helpers
 * -------------------------------------------------------------------------- */
static void wait_vblank(void)
{
    g_vblank_flag = 0;
    while (!g_vblank_flag) {
    }
}

static void clear_plane1(void)
{
    u16 i;
    volatile u16 *map = HW_SCR1_MAP;
    for (i = 0; i < (u16)(SCR_MAP_W * SCR_MAP_H); i++) {
        map[i] = 0;
    }
}

static void print_text(u8 x, u8 y, u8 pal, const char *text)
{
    volatile u16 *cell = HW_SCR1_MAP + (u16)y * SCR_MAP_W + x;
    while (*text) {
        *cell++ = SCR_TILE((u8)*text++, pal);
    }
}

static void apply_viewport(u8 letterbox)
{
    if (letterbox) {
        /* 160x120 centered inside 160x152 (exact SonicN 3/4 LetterBox height) */
        HW_WIN_X = 0;
        HW_WIN_Y = 16;
        HW_WIN_W = SCREEN_W;
        HW_WIN_H = 120;
    } else {
        HW_WIN_X = 0;
        HW_WIN_Y = 0;
        HW_WIN_W = SCREEN_W;
        HW_WIN_H = SCREEN_H;
    }
}

/* --------------------------------------------------------------------------
 * Entry point
 * -------------------------------------------------------------------------- */
void main(void)
{
    u8 i;
    u8 letterbox = 1;
    u8 prev_pad = 0;
    u8 pad;
    u8 pressed;

    /* Clear BIOS ten-minute idle auto-off bit while keeping shutdown active */
    HW_USR_ANSWER &= (u8)0x9F;

    __asm(" di");
    for (i = 0; i < HW_INT_COUNT; i++) {
        HW_INT_VECTORS[i] = isr_none;
    }
    HW_INT_VECTORS[HW_VEC_VBLANK] = isr_vblank;
    __asm(" ei");

    /* Black outside-of-window border for hardware letterbox bars */
    HW_PAL_WIN[0] = RGB(0, 0, 0);
    HW_LCD_CTL = 0x00;

    /* Deep Sonic-blue background inside the active viewport */
    HW_PAL_BG[0] = RGB(1, 3, 10);
    HW_BG_CTL = 0x80;

    bios_load_font();
    clear_plane1();

    /* Palette 0: white text; Palette 1: gold accent text */
    HW_PAL_SCR1[1] = RGB(15, 15, 15);
    HW_PAL_SCR1[2] = RGB(15, 15, 15);
    HW_PAL_SCR1[3] = RGB(15, 15, 15);

    HW_PAL_SCR1[5] = RGB(15, 13, 2);
    HW_PAL_SCR1[6] = RGB(15, 13, 2);
    HW_PAL_SCR1[7] = RGB(15, 13, 2);

    apply_viewport(letterbox);

    print_text(3, 6, 1, "SONIC DEVANCED");
    print_text(2, 8, 0, "NGPC LETTERBOX");
    print_text(1, 10, 0, "OPTION: VIEW MODE");
    print_text(3, 12, 1, "MODE: LETTERBOX");

    for (;;) {
        wait_vblank();
        pad = HW_JOYPAD;
        pressed = (u8)(pad & (u8)(~prev_pad));
        prev_pad = pad;

        if (pressed & PAD_OPTION) {
            letterbox = (u8)!letterbox;
            apply_viewport(letterbox);
            if (letterbox) {
                print_text(3, 12, 1, "MODE: LETTERBOX");
            } else {
                print_text(3, 12, 1, "MODE: FULL 152P");
            }
        }
    }
}
