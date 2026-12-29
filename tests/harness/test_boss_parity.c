/*
 * test_boss_parity.c - Targeted regression tests for SA1 Europe boss parity fixes
 * across all 10 bosses (Boss 1-6, X1-X3, Extra Boss Super Egg Robo).
 */
#include <stdio.h>
#include <string.h>

#include "core/sn_act.h"
#include "core/sn_camera.h"
#include "core/sn_entities.h"
#include "core/sn_player.h"
#include "core/sn_terrain.h"
#include "core/sn_boss_z1.h"
#include "core/sn_boss_z2.h"
#include "core/sn_boss_z3.h"
#include "core/sn_boss_z4.h"
#include "core/sn_boss_z5.h"
#include "core/sn_boss_z6.h"
#include "core/sn_boss_z7.h"
#include "core/sn_boss_xtra.h"
#include "audio/sn_sfx.h"
#include "nghz_act1_entities.h"

void sn_sfx_play(sn_u8 sfx_id) { (void)sfx_id; }
void sn_bgm_play(sn_u8 bgm_id) { (void)bgm_id; }
void sn_bgm_stop(void) {}

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; printf("  [FAIL] %s (line %d)\n", (msg), __LINE__); } \
} while (0)

static sn_u16 count_draw_cells(const SnEntityWorld *w) {
    sn_u8 i;
    sn_u16 cells = 0u;
    for (i = 0u; i < w->draw_count; ++i) {
        sn_u16 sid = w->draw_objs[i].spr_id;
        if (sid < NGHZ1_OBJ_SPR_COUNT) {
            cells = (sn_u16)(cells + g_nghz1_obj_frame_count[sid]);
        }
    }
    return cells;
}

static void init_env(sn_u8 act_id, const SnActDesc **out_act, SnTerrainCtx *tctx,
                     SnPlayerState *p, SnEntityWorld *w, sn_s16 px, sn_s16 py) {
    const SnActDesc *act = sn_act_get(act_id);
    *out_act = act;
    memset(tctx, 0, sizeof(*tctx));
    memset(p, 0, sizeof(*p));
    memset(w, 0, sizeof(*w));
    tctx->map = act->coll_map;
    sn_div12_caches_clear(tctx);
    sn_player_init(p, tctx, act->spawn_x, act->spawn_y);
    p->water_level = act->water_level;
    p->qWorldX = SN_Q(px);
    p->qWorldY = SN_Q(py);
    sn_camera_init(&p->cam, act->coll_map, px, py, 14);
    p->cam_x = p->cam.x;
    p->cam_y = p->cam.y;
    sn_entities_init(w, act);
}

static void test_boss1_hub_and_phase2_oam(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ1 b1;
    sn_u16 cells;

    init_env(SN_ACT_NGHZ_2, &act, &tctx, &p, &w, 10800, 730);
    sn_boss_z1_init(&b1, act);
    b1.state = SN_BOSS_PHASE1;
    b1.hp = 8u;
    b1.hits = 0u;
    b1.invuln = 0u;
    b1.body_hb_ready = 1u;
    b1.qx = SN_Q(-100);
    b1.qy = 0;
    b1.x = 10868;
    b1.y = 752;
    b1.angle = -256;
    b1.ang_vel = -4;

    /* 1. Armored central hub HITBOX(1, -16,-36,16,-16) hurts even spinning Sonic */
    p.qWorldX = SN_Q(10868);
    p.qWorldY = SN_Q(752 - 26);
    p.in_air = 1u;
    p.rolling = 1u;
    p.ring_count = 10u;
    sn_entities_begin_frame(&w);
    sn_boss_z1_step(&b1, &p, &w, act);
    CHECK(b1.hp == 8u && p.hurt_air == 1u && p.ring_count == 0u,
          "Boss 1 armored central hub hurts spinning Sonic without taking damage");

    /* 2. 7th hit transitions to Phase 2 catapult with 64f invuln and <= 36 OAM cells */
    b1.hits = 6u;
    b1.hp = 2u;
    b1.invuln = 0u;
    p.hurt_air = 0u;
    p.invuln_timer = 0u;
    p.ring_count = 10u;
    p.qWorldX = SN_Q(10868);
    p.qWorldY = SN_Q(752 - 50);
    p.qSpeedAirX = 0x0200;
    p.qSpeedAirY = 0x0300;
    p.in_air = 1u;
    p.rolling = 1u;
    sn_entities_begin_frame(&w);
    sn_boss_z1_step(&b1, &p, &w, act);
    cells = count_draw_cells(&w);
    CHECK(b1.state == SN_BOSS_PHASE2 && b1.hp == 1u && b1.invuln == 63u &&
          p.qSpeedAirX == -0x0200 && p.qSpeedAirY == -0x0300 && cells <= 36u,
          "Boss 1 7th hit enters Phase 2 (invuln=64->63), negates velocity, and stays <= 36 OAM cells");
}

static void test_boss2_grounded_reject_and_oam(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ2 b2;
    SnBossScr2View v2;
    sn_u8 i;
    int saw_legacy_body_oam = 0;

    init_env(SN_ACT_SBZ_2, &act, &tctx, &p, &w, 8920, 1424);
    sn_boss_z2_init(&b2, act);
    b2.state = SN_B2_REST;
    b2.timer16 = 20u;
    b2.hp = 8u;
    b2.hits = 0u;
    b2.invuln = 0u;
    b2.hb_valid = 1u;
    b2.hb0_l = -19; b2.hb0_t = -65; b2.hb0_r = 20; b2.hb0_b = -30;
    b2.hb1_l = -16; b2.hb1_t = -30; b2.hb1_r = 16; b2.hb1_b = 2;
    b2.qdx = SN_Q(8920 - 9008);
    b2.qdy = 0;
    b2.qx = SN_Q(8920);
    b2.qy = SN_Q(1440);

    /* Grounded rolling Sonic must NOT damage Boss 2 (Coll_Player_Bosses_2_6 requires MOVESTATE_IN_AIR) */
    p.qWorldX = SN_Q(8920);
    p.qWorldY = SN_Q(1440 - 16);
    p.in_air = 0u;
    p.rolling = 1u;
    p.ring_count = 10u;
    sn_entities_begin_frame(&w);
    sn_boss_z2_step(&b2, &p, &w, act);
    sn_boss_z2_get_scr2_view(&b2, &v2);
    for (i = 0u; i < w.draw_count; ++i) {
        sn_u16 sid = w.draw_objs[i].spr_id;
        if (sid == OBJ_SPR_BOSS2_STAND || sid == OBJ_SPR_BOSS2_COIL ||
            sid == OBJ_SPR_BOSS2_JUMP || sid == OBJ_SPR_BOSS2_NOSPR) {
            saw_legacy_body_oam = 1;
        }
    }
    CHECK(b2.hp == 8u && p.hurt_air == 1u && !saw_legacy_body_oam &&
          v2.active == 1u && v2.boss_id == (sn_u8)SN_BOSS_SCR2_Z2 && v2.visible == 1u &&
          count_draw_cells(&w) <= 36u,
          "Boss 2 rejects grounded rolling attack, exposes SCR2 chassis (0 OAM body), and stays <= 36 OAM cells");
}

static void test_boss4_ceiling_y_and_8_icicle_oam(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ4 b4;
    sn_u8 i;

    init_env(SN_ACT_IMZ_2, &act, &tctx, &p, &w, 8650, 1770);
    sn_boss_z4_init(&b4, act);
    b4.state = SN_B4_WALK;
    b4.hp = 8u;
    b4.qx = SN_Q(8650);
    b4.qy = SN_Q(1632);
    b4.qtarget_x = SN_Q(8650);
    /* Fill all 8 simulation icicle slots and verify OAM remains <= 36 cells */
    b4.ic_count = SN_B4_MAX_ICICLES;
    b4.stood_icicle = 0xFFu;
    for (i = 0u; i < SN_B4_MAX_ICICLES; ++i) {
        b4.ic_x[i] = (sn_s16)(8580 + (sn_s16)i * 16);
        b4.ic_qoff_y[i] = SN_Q(90);
        b4.ic_qvy[i] = 0;
        b4.ic_acc[i] = 12;
    }
    sn_camera_set_active_view(8570, 1620);
    sn_entities_begin_frame(&w);
    sn_boss_z4_step(&b4, &p, &w, act);
    CHECK((b4.qy >> 8) == 1632 && b4.ic_count == SN_B4_MAX_ICICLES && count_draw_cells(&w) <= 36u,
          "Boss 4 stays at retail ceiling y=1632, simulates 8 icicles, and caps OAM <= 36 cells");

    /* Underwater icicle tip hazard [-5,5,4,15] hurts Sonic even below water_level=1664 */
    b4.ic_count = 1u;
    b4.ic_x[0] = 8650;
    b4.ic_qoff_y[0] = SN_Q(1700 - 1616);
    b4.ic_qvy[0] = 0;
    p.underwater = 1u;
    p.water_level = 1664;
    p.qWorldX = SN_Q(8650);
    p.qWorldY = SN_Q(1712);
    p.ring_count = 10u;
    p.hurt_air = 0u;
    p.invuln_timer = 0u;
    sn_entities_begin_frame(&w);
    sn_boss_z4_step(&b4, &p, &w, act);
    CHECK(p.hurt_air == 1u && p.ring_count == 0u,
          "Boss 4 icicle tip hazard damages Sonic underwater");
}

static void test_boss5_p2_hit2_1frame(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ5 b5;

    init_env(SN_ACT_AIZ_2, &act, &tctx, &p, &w, 9300, 1140);
    sn_boss_z5_init(&b5, act);
    b5.state = SN_B5_HIT_2;
    b5.phase = 1u;
    b5.hp = 3u;
    b5.anim_over = 1u; /* Preserved across Phase 2 HIT -> HIT_2 unchanged (anim 646, var 0) */
    b5.qx = SN_Q(160);
    b5.qy = SN_Q(-14);
    sn_entities_begin_frame(&w);
    sn_boss_z5_step(&b5, &p, &w, act);
    CHECK(b5.state != SN_B5_HIT_2,
          "Boss 5 Phase 2 HIT_2 completes in 1 frame matching SA1 unchanged-anim behavior");
}

static void test_boss6_visible_defeat_and_vflip_eggman(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ6 b6;
    SnBossScr2View v6;
    sn_u8 i;
    int saw_legacy_body_oam = 0;
    int saw_vflip_eggman = 0;

    init_env(SN_ACT_Z6_2, &act, &tctx, &p, &w, 10050, 1893);
    sn_boss_z6_init(&b6, act);
    /* Upside-down combat (body_var == 3) must V-flip Eggman cockpit (hflip & 0x02u) and SCR2 chassis */
    b6.state = SN_B6_COMBAT;
    b6.combat_ready = 1u;
    b6.body_var = 3u;
    b6.hb_body_var = 3u;
    b6.hide_eggman = 0u;
    b6.invuln = 0u;
    b6.mgr_active = 2u;
    sn_camera_set_active_view(10048, 1820);
    sn_entities_begin_frame(&w);
    sn_boss_z6_step(&b6, &p, &w, act);
    sn_boss_z6_get_scr2_view(&b6, &v6);
    for (i = 0u; i < w.draw_count; ++i) {
        sn_u16 sid = w.draw_objs[i].spr_id;
        if ((sid == OBJ_SPR_BOSS6_EGGMAN || sid == OBJ_SPR_BOSS6_EGG_LAUGH || sid == OBJ_SPR_BOSS6_EGG_HURT) &&
            (w.draw_objs[i].hflip & 0x02u) != 0u) {
            saw_vflip_eggman = 1;
        }
    }
    CHECK(saw_vflip_eggman && v6.active == 1u && v6.boss_id == (sn_u8)SN_BOSS_SCR2_Z6 &&
          v6.vflip == 1u && v6.visible == 1u && count_draw_cells(&w) <= 36u,
          "Boss 6 upside-down Eggman and SCR2 chassis are V-flipped and combat OAM stays <= 36 cells");

    /* Defeat fall must stay visible on SCR2 (not hidden by flash_hide) with zero OAM chassis draw */
    b6.state = SN_B6_DEFEAT_FALL;
    b6.invuln = 32u;
    b6.hits = 8u;
    b6.qvy = -0x0080;
    sn_entities_begin_frame(&w);
    sn_boss_z6_step(&b6, &p, &w, act);
    sn_boss_z6_get_scr2_view(&b6, &v6);
    for (i = 0u; i < w.draw_count; ++i) {
        if (w.draw_objs[i].spr_id == OBJ_SPR_BOSS6_BODY ||
            w.draw_objs[i].spr_id == OBJ_SPR_BOSS6_FLIP_ARM ||
            w.draw_objs[i].spr_id == OBJ_SPR_BOSS6_FLIP_COCK) {
            saw_legacy_body_oam = 1;
        }
    }
    CHECK(!saw_legacy_body_oam && v6.active == 1u && v6.boss_id == (sn_u8)SN_BOSS_SCR2_Z6 &&
          v6.visible == 1u && SN_B6_MAX_PROJS >= 8u,
          "Boss 6 stays visible on SCR2 during defeat fall (0 OAM chassis) and supports >= 8 laser projectiles");
}

static void test_moon_zone_ring0_death_and_rock_pool(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossXtra bx;
    int f;
    int saw_respawn = 0;
    int saw_game_over = 0;

    /* 1. Ring-0 death with 2 lives decrements lives and clears dead_timer (no softlock) */
    init_env(SN_ACT_Z7_2, &act, &tctx, &p, &w, 56, 224);
    sn_boss_xtra_init(&bx, &p, act);
    p.lives = 2u;
    p.ring_count = 1u;
    bx.warn_timer = 192u;
    bx.ring_timer = 60u;
    for (f = 0; f < 300; ++f) {
        sn_u8 was_dead = p.dead_timer;
        sn_entities_begin_frame(&w);
        sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
        if (was_dead > 0u && p.dead_timer == 0u && p.lives == 1u && !p.game_over) {
            saw_respawn = 1;
            break;
        }
    }
    CHECK(saw_respawn, "Moon Zone ring-0 death with lives=2 completes countdown and respawns with lives=1");

    /* 2. Ring-0 death with 1 life triggers Game Over (no softlock) */
    init_env(SN_ACT_Z7_2, &act, &tctx, &p, &w, 56, 224);
    sn_boss_xtra_init(&bx, &p, act);
    p.lives = 1u;
    p.ring_count = 1u;
    bx.warn_timer = 192u;
    bx.ring_timer = 60u;
    for (f = 0; f < 300; ++f) {
        sn_entities_begin_frame(&w);
        sn_boss_xtra_frame(&bx, &p, &w, &tctx, act, 0u, 0u);
        if (p.game_over == 1u && p.lives == 0u) {
            saw_game_over = 1;
            break;
        }
    }
    CHECK(saw_game_over && SN_XTRA_ROCKS >= 16u,
          "Moon Zone ring-0 death with lives=1 triggers Game Over and SN_XTRA_ROCKS >= 16");
}

int main(void) {
    printf("=== test_boss_parity ===\n");
    test_boss1_hub_and_phase2_oam();
    test_boss2_grounded_reject_and_oam();
    test_boss4_ceiling_y_and_8_icicle_oam();
    test_boss5_p2_hit2_1frame();
    test_boss6_visible_defeat_and_vflip_eggman();
    test_moon_zone_ring0_death_and_rock_pool();
    printf("Result: %d/%d passed\n", g_pass, g_pass + g_fail);
    return (g_fail == 0) ? 0 : 1;
}
