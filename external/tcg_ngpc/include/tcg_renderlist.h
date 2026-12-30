/*
 * tcg_renderlist.h - Frozen 240x160 virtual render-list contract bridging
 * the lifted EU Tiny Chao Garden core (src/v2/) and NGPC/host renderers.
 *
 * Strict C89 compatible (-std=c89 -pedantic).
 * Virtual coordinate space matches GBA retail 240x160 output. The NGPC backend
 * projects a 1:1 160x152 camera window over this virtual frame centered on
 * camera_focus_x/y without re-laying out retail art.
 */
#ifndef TCG_RENDERLIST_H
#define TCG_RENDERLIST_H

#define TCG_VIRT_WIDTH       240u
#define TCG_VIRT_HEIGHT      160u
#define TCG_NGPC_VIEW_WIDTH  160u
#define TCG_NGPC_VIEW_HEIGHT 152u

#define TCG_OAM_COUNT        128u
#define TCG_BG_COUNT         4u
#define TCG_BG_MAP_TILES_W   32u
#define TCG_BG_MAP_TILES_H   32u
#define TCG_BG_MAP_ENTRIES   (TCG_BG_MAP_TILES_W * TCG_BG_MAP_TILES_H)

/* Raw GBA OAM attribute entry (matches 0x07000000 / shadow 0x030042B0). */
typedef struct TcgOamEntry {
    unsigned short attr0;
    unsigned short attr1;
    unsigned short attr2;
    unsigned short pad_affine;
} TcgOamEntry;

/* Per-layer BG control, scroll, and active 32x32 screenblock map snapshot. */
typedef struct TcgBgLayer {
    unsigned short bgcnt;
    unsigned short hofs;
    unsigned short vofs;
    unsigned short reserved;
    unsigned short map[TCG_BG_MAP_ENTRIES];
} TcgBgLayer;

/* Complete per-frame virtual render list emitted by lifted core or oracle. */
typedef struct TcgRenderList {
    unsigned short dispcnt;
    unsigned short bldcnt;
    unsigned short bldalpha;
    unsigned short bldy;

    /* Active cursor / camera focus in 240x160 virtual pixels. */
    short cursor_x;
    short cursor_y;
    short camera_x;
    short camera_y;

    /* 128 GBA OAM entries + 4 BG layers. */
    TcgOamEntry oam[TCG_OAM_COUNT];
    TcgBgLayer bg[TCG_BG_COUNT];
} TcgRenderList;

#endif /* TCG_RENDERLIST_H */
