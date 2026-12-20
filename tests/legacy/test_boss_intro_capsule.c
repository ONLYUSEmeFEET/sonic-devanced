#include <stdio.h>
#include <string.h>
#include "src/core/sn_act.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"
#include "src/core/sn_boss_z1.h"
#include "src/audio/sn_sfx.h"
#include "gen_assets/nghz_act1_entities.h"

void sn_sfx_init(void) {}
void sn_sfx_play(sn_u8 id) { (void)id; }
void sn_sfx_step(void) {}
void sn_bgm_play(sn_u8 id) { (void)id; }
void sn_bgm_pause(sn_u8 paused) { (void)paused; }

static int g_fails = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("  [FAIL] %s\n", msg); g_fails++; } \
    else { printf("  [PASS] %s\n", msg); } \
} while (0)

int main(void) {
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ1 b;
    const SnActDesc *a2 = sn_act_get(SN_ACT_NGHZ_2);
    int f;
    int saw_idle_em = 0, saw_shock = 0, saw_flee = 0, saw_intro = 0, saw_patrol = 0;
    int saw_escape = 0, saw_cap_drop = 0, saw_cap_wait = 0, saw_cap_open = 0, saw_victory = 0;

    memset(&tctx, 0, sizeof(tctx));
    memset(&p, 0, sizeof(p));
    memset(&w, 0, sizeof(w));
    memset(&b, 0, sizeof(b));
    tctx.map = a2->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 10432, 730);
    p.ring_count = 50u;
    sn_entities_init(&w, a2);
    sn_boss_z1_init(&b, a2);

    /* 1. Approach & chase Eggman down the suspension bridge into Boss 1 arena */
    for (f = 0; f < 320; ++f) {
        sn_u8 d;
        sn_entities_begin_frame(&w);
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, a2->ring_x, a2->ring_y, a2->ring_count);
        sn_boss_z1_step(&b, &p, &w, a2);
        sn_entities_mark_prio_end(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        if (b.state == SN_BOSS_IDLE) {
            for (d = 0u; d < w.draw_count; ++d)
                if (w.draw_objs[d].spr_id == OBJ_SPR_EGGMOBILE) saw_idle_em = 1;
        }
        if (b.state == SN_BOSS_CHASE_SHOCK) {
            for (d = 0u; d < w.draw_count; ++d)
                if (w.draw_objs[d].spr_id == OBJ_SPR_EGGMAN_SHOCK) saw_shock = 1;
        }
        if (b.state == SN_BOSS_CHASE_FLEE) saw_flee = 1;
        if (b.state == SN_BOSS_INTRO) saw_intro = 1;
        if (b.state == SN_BOSS_PATROL) { saw_patrol = 1; break; }
    }

    CHECK(saw_idle_em || saw_shock, "Eggman hovers in Egg Mobile and reacts with startled shock (!)");
    CHECK(saw_shock && saw_flee, "Eggman turns and flies rightward fleeing from Sonic across bridge");
    CHECK(saw_intro && saw_patrol && p.cam_lock_active, "Egg Hammer Tank II descends after chase and locks arena");

    /* 2. Defeat Boss 1 -> Egg Mobile escape -> Boss Capsule drop -> Sonic smashes Capsule -> Victory */
    b.hp = 0u;
    b.state = SN_BOSS_EXPLODE;
    b.timer = 16u;
    for (f = 0; f < 460; ++f) {
        sn_u8 held = 0u, pressed = 0u;
        sn_u8 d;
        if (b.state == SN_BOSS_CAPSULE_WAIT) {
            sn_s16 px = (sn_s16)(p.qWorldX >> 8);
            if (px < b.x - 4) held = SN_IN_RIGHT;
            else if (px > b.x + 4) held = SN_IN_LEFT;
            if (!p.in_air && (f & 15) == 0) { held |= SN_IN_B; pressed = SN_IN_B; }
        }
        sn_entities_begin_frame(&w);
        sn_player_step(&p, &tctx, held, pressed, a2->ring_x, a2->ring_y, a2->ring_count);
        sn_boss_z1_step(&b, &p, &w, a2);
        sn_entities_mark_prio_end(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        if (b.state == SN_BOSS_ESCAPE) saw_escape = 1;
        if (b.state == SN_BOSS_CAPSULE_DROP) saw_cap_drop = 1;
        if (b.state == SN_BOSS_CAPSULE_WAIT) {
            for (d = 0u; d < w.draw_count; ++d)
                if (w.draw_objs[d].spr_id == OBJ_SPR_CAPSULE) saw_cap_wait = 1;
        }
        if (b.state == SN_BOSS_CAPSULE_OPEN) {
            for (d = 0u; d < w.draw_count; ++d)
                if (w.draw_objs[d].spr_id == OBJ_SPR_CAPSULE_OPEN) saw_cap_open = 1;
            if (p.anim_frame == SN_FRAME_VICTORY0 || p.anim_frame == SN_FRAME_VICTORY1) saw_victory = 1;
        }
        if (b.state == SN_BOSS_DONE) break;
    }

    CHECK(saw_escape && saw_cap_drop && saw_cap_wait, "Post-boss Egg Mobile flees off-screen and Boss Capsule drops onto bridge");
    printf("    cap flags: open=%d cleared=%d emerald=%d victory=%d state=%u sonic=(%d,%d) cap=(%d,%d)\n",
           saw_cap_open, p.act_cleared, p.emerald_awarded, saw_victory, b.state,
           (int)(p.qWorldX>>8), (int)(p.qWorldY>>8), b.x, b.y);
    CHECK(saw_cap_open && p.act_cleared && p.emerald_awarded && saw_victory && b.state == SN_BOSS_DONE,
          "Sonic smashes Capsule button, Capsule pops open, awards Emerald, plays Victory Pose, and finishes cleanly");

    printf("TOTAL FAILURES: %d\n", g_fails);
    return g_fails ? 1 : 0;
}
