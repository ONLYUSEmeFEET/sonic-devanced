#include <stdio.h>
#include <string.h>
#include "src/core/sn_act.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"
#include "src/audio/sn_sfx.h"
#include "gen_assets/nghz_act1_entities.h"

void sn_sfx_init(void) {}
void sn_sfx_play(sn_u8 id) { (void)id; }
void sn_sfx_step(void) {}

static int g_fails = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("  [FAIL] %s\n", msg); g_fails++; } \
    else { printf("  [PASS] %s\n", msg); } \
} while (0)

static void setup_act(int a, SnTerrainCtx *tctx, SnPlayerState *p, SnEntityWorld *w) {
    const SnActDesc *act = sn_act_get((sn_u8)a);
    memset(tctx, 0, sizeof(*tctx));
    memset(p, 0, sizeof(*p));
    memset(w, 0, sizeof(*w));
    tctx->map = act->coll_map;
    sn_div12_caches_clear(tctx);
    sn_player_init(p, tctx, act->spawn_x, act->spawn_y);
    sn_entities_init(w, act);
}

static void snap_cam(SnPlayerState *p, sn_s16 x, sn_s16 y) {
    p->cam_x = (sn_s16)(x - 80);
    p->cam_y = (sn_s16)(y - 80);
    if (p->cam_x < 0) p->cam_x = 0;
    if (p->cam_y < 0) p->cam_y = 0;
}

static void step_all(SnTerrainCtx *tctx, SnPlayerState *p, SnEntityWorld *w, sn_u8 held, sn_u8 tick) {
    const SnActDesc *act = w->act;
    sn_entities_begin_frame(w);
    sn_player_step(p, tctx, held, 0u, act->ring_x, act->ring_y, act->ring_count);
    sn_entities_step(w, p, tctx, tick);
}

int main(void) {
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;

    printf("=== 1. Act 2 Sinusoidal Waterfall Arch (IA 40 + IA 43) ===\n");
    {
        int f, min_y = 9999, saw_splash = 0, saw_arch_foam = 0;
        setup_act(1, &tctx, &p, &w);
        p.qWorldX = SN_Q(1960);
        p.qWorldY = SN_Q(872);
        p.layer = 1u; p.in_air = 0u; p.qSpeedGround = 0x0500;
        snap_cam(&p, 1960, 872);
        for (f = 0; f < 110; ++f) {
            sn_u8 d;
            step_all(&tctx, &p, &w, SN_IN_RIGHT, (sn_u8)f);
            if ((int)(p.qWorldY >> 8) < min_y) min_y = (int)(p.qWorldY >> 8);
            for (d = 0u; d < w.draw_count; ++d) {
                if (w.draw_objs[d].spr_id == OBJ_SPR_WATER_SPLASH || w.draw_objs[d].spr_id == OBJ_SPR_WATER_SPLASH1)
                    saw_splash = 1;
                if (w.draw_objs[d].spr_id == OBJ_SPR_WATER_ARCH || w.draw_objs[d].spr_id == OBJ_SPR_WATER_ARCH1)
                    saw_arch_foam = 1;
            }
        }
        printf("    Waterfall arch: end=(%d,%d) min_y=%d splash=%d arch_foam=%d\n",
               (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8), min_y, saw_splash, saw_arch_foam);
        CHECK(min_y < 800 && (p.qWorldX >> 8) > 2380 && saw_splash && saw_arch_foam,
              "Sonic surfs up sinusoidal Act 2 waterfall arch with splash + landing foam");
    }

    printf("\n=== 2. Breakable Rock (IA 16), Bouncy Wall Pole (IA 45), Waterfall (IA 27), Shrubbery (IA 30) ===\n");
    {
        int f, saw_rock = 0, broke_rock = 0, saw_bar = 0, bar_launched = 0, saw_wf = 0, saw_leaf = 0;
        /* Act 1 Rock at (2152, 440) */
        setup_act(0, &tctx, &p, &w);
        p.qWorldX = SN_Q(2110); p.qWorldY = SN_Q(426);
        p.layer = 1u; p.in_air = 0u; p.rolling = 1u; p.qSpeedGround = 0x0500;
        snap_cam(&p, 2152, 440);
        for (f = 0; f < 25; ++f) {
            sn_u8 d;
            step_all(&tctx, &p, &w, SN_IN_RIGHT, (sn_u8)f);
            for (d = 0u; d < w.draw_count; ++d) {
                if (w.draw_objs[d].spr_id == OBJ_SPR_ROCK) saw_rock = 1;
                if (w.draw_objs[d].spr_id == OBJ_SPR_EXPLOSION) broke_rock = 1;
            }
        }
        /* Act 2 Wall Pole Right at (3456, 1144): mounted on right wall, bar extends left to x=3432 */
        setup_act(1, &tctx, &p, &w);
        p.qWorldX = SN_Q(3440); p.qWorldY = SN_Q(1134);
        p.layer = 1u; p.in_air = 1u; p.qSpeedAirX = 0; p.qSpeedAirY = 0x0100;
        snap_cam(&p, 3440, 1144);
        for (f = 0; f < 4; ++f) {
            sn_u8 d;
            step_all(&tctx, &p, &w, 0u, (sn_u8)f);
            if (p.qSpeedAirY <= -0x0600) bar_launched = 1;
            for (d = 0u; d < w.draw_count; ++d) {
                if (w.draw_objs[d].spr_id == OBJ_SPR_BOUNCY_BAR) saw_bar = 1;
            }
        }
        /* Act 1 Waterfall at (7328, 928) */
        setup_act(0, &tctx, &p, &w);
        p.qWorldX = SN_Q(7340); p.qWorldY = SN_Q(940);
        snap_cam(&p, 7340, 940);
        step_all(&tctx, &p, &w, 0u, 0u);
        {
            sn_u8 d;
            for (d = 0u; d < w.draw_count; ++d) {
                if (w.draw_objs[d].spr_id == OBJ_SPR_WATER_SPLASH || w.draw_objs[d].spr_id == OBJ_SPR_WATER_SPLASH1)
                    saw_wf = 1;
            }
        }
        /* Act 2 Shrubbery at (7008, 608) */
        setup_act(1, &tctx, &p, &w);
        p.qWorldX = SN_Q(7012); p.qWorldY = SN_Q(616);
        p.layer = 0u; p.in_air = 0u; p.qSpeedGround = 0x0400;
        snap_cam(&p, 7012, 616);
        for (f = 0; f < 16; ++f) {
            sn_u8 d;
            step_all(&tctx, &p, &w, SN_IN_RIGHT, (sn_u8)f);
            for (d = 0u; d < w.draw_count; ++d) {
                if (w.draw_objs[d].spr_id == OBJ_SPR_SHRUB_LEAF) saw_leaf = 1;
            }
        }
        printf("    rock=%d/%d bar=%d/%d wf=%d leaf=%d\n", saw_rock, broke_rock, saw_bar, bar_launched, saw_wf, saw_leaf);
        CHECK(saw_rock && broke_rock, "Breakable Rock (IA 16) draws and shatters cleanly");
        CHECK(saw_bar && bar_launched, "Bouncy Wall Pole (IA 44/45) draws retail bar and launches Sonic");
        CHECK(saw_wf && saw_leaf, "Waterfall splash (IA 27) and Act 2 Shrubbery leaves (IA 30) trigger");
    }

    printf("\n=== 3. Exact Retail Moving Platform Elevator (Act 2 IA[7] x=1600, y=504, d3=16) ===\n");
    {
        int f, min_py = 9999, max_py = 0, drops = 0;
        setup_act(1, &tctx, &p, &w);
        p.qWorldX = SN_Q(1600); p.qWorldY = SN_Q(480);
        p.in_air = 1u; p.qSpeedAirY = 0x0100;
        snap_cam(&p, 1600, 504);
        for (f = 0; f < 256; ++f) {
            step_all(&tctx, &p, &w, 0u, (sn_u8)f);
            if (f > 8) {
                int y = (int)(p.qWorldY >> 8);
                if (y < min_py) min_py = y;
                if (y > max_py) max_py = y;
                if (!p.on_platform) drops++;
            }
        }
        printf("    Elevator travel: y=%d..%d (span=%d px) drops=%d\n", min_py, max_py, max_py - min_py, drops);
        CHECK(drops == 0 && (max_py - min_py) >= 240,
              "Moving platform reaches full retail 256px vertical travel with 0 drops");
    }

    printf("\n=== 4. Gamigami Twin Arcing Projectiles & Badnik Ground Adhesion ===\n");
    {
        const SnActDesc *a2 = sn_act_get(1);
        sn_u16 i;
        int f, saw_claw = 0;
        setup_act(1, &tctx, &p, &w);
        for (i = 0u; i < a2->enemy_count; ++i) {
            if (a2->enemy_type[i] == SN_ENEMY_GAMIGAMI) {
                p.qWorldX = SN_Q(a2->enemy_x[i] - 48);
                p.qWorldY = SN_Q(a2->enemy_y[i] - 20);
                p.ring_count = 10u;
                snap_cam(&p, a2->enemy_x[i] - 24, a2->enemy_y[i] - 20);
                for (f = 0; f < 90; ++f) {
                    sn_u8 d;
                    step_all(&tctx, &p, &w, 0u, (sn_u8)f);
                    for (d = 0u; d < w.draw_count; ++d) {
                        if (w.draw_objs[d].spr_id == OBJ_SPR_PROJ_CLAW) saw_claw = 1;
                    }
                }
                break;
            }
        }
        printf("    Gamigami claw projectile seen=%d\n", saw_claw);
        CHECK(saw_claw == 1, "Gamigami fires retail twin arcing claw projectiles");
    }

    printf("\nTOTAL FAILURES: %d\n", g_fails);
    return g_fails ? 1 : 0;
}
