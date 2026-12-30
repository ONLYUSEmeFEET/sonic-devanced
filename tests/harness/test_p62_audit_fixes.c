#include <stdio.h>
#include "src/core/sn_act.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"
#include "src/core/sn_boss_z1.h"
#include "src/core/sn_boss_z2.h"
#include "src/audio/sn_sfx.h"
#include "build/gen_assets/nghz_act1_entities.h"

/* Spy BGM/SFX hooks for host verification */
static sn_u8 g_last_bgm = 0u;
static int   g_saw_invinc_bgm = 0;
static int   g_saw_boss_intro_bgm = 0;
static int   g_saw_boss1_bgm = 0;

void sn_sfx_init(void) {}
void sn_sfx_play(sn_u8 sfx_id) { (void)sfx_id; }
void sn_sfx_update(void) {}
void sn_sfx_mute(void) {}
void sn_bgm_stop(void) { g_last_bgm = 0u; }
void sn_bgm_pause(sn_u8 paused) { (void)paused; }
void sn_bgm_play(sn_u8 bgm_id) {
    g_last_bgm = bgm_id;
    if (bgm_id == SN_BGM_INVINC) g_saw_invinc_bgm = 1;
    if (bgm_id == SN_BGM_BOSS_INTRO) g_saw_boss_intro_bgm = 1;
    if (bgm_id == SN_BGM_BOSS_1) g_saw_boss1_bgm = 1;
}

static int g_pass = 0;
static int g_fail = 0;
static void check(int cond, const char *name, const char *detail) {
    if (cond) { printf("[PASS] %s (%s)\n", name, detail); g_pass++; }
    else      { printf("[FAIL] %s (%s)\n", name, detail); g_fail++; }
}

int main(void) {
    SnTerrainCtx tctx = {0};
    SnPlayerState p = {0};
    SnEntityWorld w = {0};
    char buf[128];

    /* 1. Retail PHYS_JUMP_CUT = -0x0300 (-3.0 px/f) */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_NGHZ_1);
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
        sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, act->ring_x, act->ring_y, act->ring_count);
        sn_player_step(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
        snprintf(buf, sizeof(buf), "vy=%d (exp -726 = -0x300 + 0x2A)", (int)p.qSpeedAirY);
        check(p.qSpeedAirY == (-0x0300 + 0x002A), "Retail_JumpCut_Minus3", buf);
    }

    /* 2. IA 70 TOGGLE_VISIBILITY hides Sonic (hidden=1) and restores (hidden=0) */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 5816, 360);
        p.qWorldX = SN_Q(5816);
        p.qWorldY = SN_Q(364);
        sn_entities_init(&w, act);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        {
            sn_u8 h1 = p.hidden;
            p.qWorldX = SN_Q(5816);
            p.qWorldY = SN_Q(608);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, 1u);
            snprintf(buf, sizeof(buf), "top_hidden=%u exit_hidden=%u", (unsigned)h1, (unsigned)p.hidden);
            check(h1 == 1u && p.hidden == 0u, "IA70_ToggleVisibility", buf);
        }
    }

    /* 3. Sonic Hanging Animation (SN_FRAME_HANG0/1) on Swinging Hook */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
        int f, ia_idx = -1, saw_hang_frame = 0;
        for (f = 0; f < (int)act->ia_count; ++f) {
            if (act->ia_type[f] == SN_IA_SWINGING_HOOK) { ia_idx = f; break; }
        }
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, (sn_s16)act->ia_x[ia_idx], (sn_s16)(act->ia_y[ia_idx] + 48));
        sn_entities_init(&w, act);
        for (f = 0; f < 10; ++f) {
            sn_player_step(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (p.hanging && (p.anim_frame == SN_FRAME_HANG0 || p.anim_frame == SN_FRAME_HANG1)) {
                saw_hang_frame = 1;
            }
        }
        snprintf(buf, sizeof(buf), "ia_idx=%d hanging=%u frame=%u", ia_idx, (unsigned)p.hanging, (unsigned)p.anim_frame);
        check(ia_idx >= 0 && saw_hang_frame, "Sonic_HangFrame_CHARSTATE38", buf);
    }

    /* 4. Magnetic Shield draws OBJ_SPR_MAG_SHIELD (91u), Normal Shield draws OBJ_SPR_SHIELD (17u) */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_NGHZ_1);
        int i, saw_mag = 0, saw_norm = 0;
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
        sn_entities_init(&w, act);
        p.shield = SN_SHIELD_MAGNETIC;
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        for (i = 0; i < w.draw_count; ++i) if (w.draw_objs[i].spr_id == OBJ_SPR_MAG_SHIELD) saw_mag = 1;
        p.shield = SN_SHIELD_NORMAL;
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 1u);
        for (i = 0; i < w.draw_count; ++i) if (w.draw_objs[i].spr_id == OBJ_SPR_SHIELD) saw_norm = 1;
        snprintf(buf, sizeof(buf), "mag=%d norm=%d", saw_mag, saw_norm);
        check(saw_mag && saw_norm, "MagneticShield_DistinctSprite", buf);
    }

    /* 5. Invincibility ItemBox triggers SN_BGM_INVINC */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_NGHZ_1);
        int idx, found = -1;
        for (idx = 0; idx < (int)act->item_count; ++idx) {
            if (act->item_type[idx] == SN_ITEM_INVINCIBILITY) { found = idx; break; }
        }
        if (found >= 0) {
            tctx.map = act->coll_map;
            sn_div12_caches_clear(&tctx);
            sn_player_init(&p, &tctx, (sn_s16)act->item_x[found], (sn_s16)(act->item_y[found] - 14));
            p.rolling = 1u;
            sn_entities_init(&w, act);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, 0u);
        }
        snprintf(buf, sizeof(buf), "idx=%d invinc_timer=%u bgm=%u", found, (unsigned)p.invinc_timer, (unsigned)g_last_bgm);
        check(found >= 0 && p.invinc_timer == 1200u && g_saw_invinc_bgm, "Invincibility_BGM_Trigger", buf);
    }

    /* 6. Score + 50,000-pt 1-UP + Time Over + Game Over */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_NGHZ_1);
        int f;
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
        sn_player_add_score(&p, 50000u);
        snprintf(buf, sizeof(buf), "score=%lu lives=%u", (unsigned long)p.score, (unsigned)p.lives);
        check(p.score == 50000u && p.lives == 4u, "Score_50K_1UP", buf);

        /* Trigger 10:00 Time Over on last life -> must reach game_over=1 */
        p.lives = 1u;
        p.timer_secs = 599u;
        p.timer_sub = 59u;
        sn_player_step(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
        {
            sn_u8 to_set = p.time_over;
            for (f = 0; f < 95; ++f) {
                sn_player_step(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
            }
            snprintf(buf, sizeof(buf), "time_over=%u game_over=%u lives=%u",
                     (unsigned)to_set, (unsigned)p.game_over, (unsigned)p.lives);
            check(to_set == 1u && p.game_over == 1u && p.lives == 0u, "TimeOver_And_GameOver", buf);
        }
    }

    /* 7. Boss 1 Rotating 96px Hammer + Boss Intro BGM -> Boss Fight BGM */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_NGHZ_2);
        SnBossZ1 b1;
        int f, saw_back = 0, saw_slam = 0;
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 10420, 730);
        sn_entities_init(&w, act);
        sn_boss_z1_init(&b1, act);
        g_saw_boss_intro_bgm = 0;
        g_saw_boss1_bgm = 0;
        for (f = 0; f < 700; ++f) {
            if (!p.cutscene_lock && p.qWorldX < SN_Q(10800)) p.qWorldX += SN_Q(4);
            sn_player_update_camera(&p, act->coll_map);
            sn_entities_begin_frame(&w);
            sn_boss_z1_step(&b1, &p, &w, act);
            if (b1.state == SN_BOSS_PHASE1 && b1.angle <= -560) saw_back = 1;
            if (b1.state == SN_BOSS_PHASE1 && b1.angle >= 50) saw_slam = 1;
        }
        snprintf(buf, sizeof(buf), "intro_bgm=%d boss_bgm=%d back=%d slam=%d",
                 g_saw_boss_intro_bgm, g_saw_boss1_bgm, saw_back, saw_slam);
        check(g_saw_boss_intro_bgm && g_saw_boss1_bgm && saw_back && saw_slam,
              "Boss1_SwingingArm_And_IntroBGM", buf);
    }

    /* 8. Boss 2 Underside Spring-Piston Hazard hurts curled Sonic from below */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_SBZ_2);
        SnBossZ2 b2;
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 8920, 1410);
        p.qWorldY = SN_Q(1410);
        p.ring_count = 10u;
        p.rolling = 1u;
        p.in_air = 1u;
        sn_entities_init(&w, act);
        sn_boss_z2_init(&b2, act);
        b2.state = SN_B2_HOP;
        b2.qdx = SN_Q(8920 - 9008);
        b2.qdy = SN_Q(1412 - 1440);
        b2.qx = SN_Q(8920);
        b2.qy = SN_Q(1412); /* hb1 underside piston at [1382..1414]; Sonic curled at 1410 */
        b2.qvy = 0x0100;
        b2.invuln = 0u;
        b2.hb_valid = 1u;
        b2.hb0_l = -19; b2.hb0_t = -65; b2.hb0_r = 20; b2.hb0_b = -30;
        b2.hb1_l = -16; b2.hb1_t = -30; b2.hb1_r = 16; b2.hb1_b = 2;
        sn_entities_begin_frame(&w);
        sn_boss_z2_step(&b2, &p, &w, act);
        snprintf(buf, sizeof(buf), "boss_hp=%u hurt_air=%u rings=%u",
                 (unsigned)b2.hp, (unsigned)p.hurt_air, (unsigned)p.ring_count);
        check(b2.hp == SN_BOSS_Z2_MAX_HP && p.hurt_air == 1u && p.ring_count == 0u,
              "Boss2_UndersideSpringHazard", buf);
    }

    /* 9. Double-Jump Mid-Air B triggers retail SonicN 0x100BA9E4 -> 0x100C864C Insta-Shield (curled Spin Ball + burst ring, NO Knuckles horizontal lunge) */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_NGHZ_1);
        int i, f, saw_ring = 0;
        sn_s16 vx_before, vy_before;
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
        sn_entities_init(&w, act);
        /* Jump with B and rise until vy >= -0x0300 */
        sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, act->ring_x, act->ring_y, act->ring_count);
        for (f = 0; f < 14; ++f) {
            sn_player_step(&p, &tctx, SN_IN_B, 0u, act->ring_x, act->ring_y, act->ring_count);
        }
        vx_before = p.qSpeedAirX;
        vy_before = p.qSpeedAirY;
        /* Press B again in mid-air -> retail Insta-Shield (preserves vx, no horizontal glide!) */
        sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 20u);
        int saw_shield = 0;
        for (i = 0; i < w.draw_count; ++i) {
            if (w.draw_objs[i].spr_id >= OBJ_SPR_INSTASHIELD_0 &&
                w.draw_objs[i].spr_id <= OBJ_SPR_INSTASHIELD_3) {
                saw_ring = 1;
            }
            if (w.draw_objs[i].spr_id == OBJ_SPR_SHIELD) {
                saw_shield = 1;
            }
        }
        snprintf(buf, sizeof(buf), "atk=%u roll=%u vx=%d(was %d) vy=%d(was %d) frame=%u flash=%d shield=%d",
                 (unsigned)p.attack_kind, (unsigned)p.rolling, (int)p.qSpeedAirX, (int)vx_before,
                 (int)p.qSpeedAirY, (int)vy_before, (unsigned)p.anim_frame, saw_ring, saw_shield);
        check(p.attack_kind == SN_ATK_INSTASHIELD && p.rolling == 1u &&
              p.qSpeedAirX == vx_before &&
              p.anim_frame >= SN_FRAME_SPIN0 && p.anim_frame <= (SN_FRAME_SPIN0 + 3u) &&
              saw_ring && !saw_shield,
              "AirInstaShield_NoGlide_BallAndFlash", buf);
    }

    /* 12. Retail SonicN 0x100BA3A8 Jump (-0x04E0) + 0x100BA168 Spindash 10f Camera Lag + 0x100A8FA8 24px Air Deadzone */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_NGHZ_1);
        int f;
        sn_s16 jump_vy;
        sn_u8 sd_delay, air_dead;
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
        sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, act->ring_x, act->ring_y, act->ring_count);
        jump_vy = p.qSpeedAirY; /* SA1 does not apply gravity on takeoff frame: -0x04E0 */
        for (f = 0; f < 8; ++f) {
            sn_player_step(&p, &tctx, SN_IN_B, 0u, act->ring_x, act->ring_y, act->ring_count);
        }
        air_dead = p.cam_air_dead_y;
        /* Reset and test spindash release 10-frame camera lag */
        sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
        sn_player_step(&p, &tctx, SN_IN_DOWN | SN_IN_B, SN_IN_B, act->ring_x, act->ring_y, act->ring_count);
        sn_player_step(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
        sd_delay = p.cam_delay; /* camera runs before player in SA1 task order -> 10 */
        snprintf(buf, sizeof(buf), "jump_vy=%d(exp -1248) air_dead=%u(exp 24) sd_delay=%u(exp 10)",
                 (int)jump_vy, (unsigned)air_dead, (unsigned)sd_delay);
        check(jump_vy == -0x04E0 && air_dead == 24u && sd_delay == 10u,
              "SonicN_RetailJump_And_CameraMechanics", buf);
    }

    /* 10. Swing Rope (IA 78) Hurt Recovery: never traps hurt Sonic in infinite stun loop */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
        int ia_idx = -1, f, saw_regrab_while_hurt = 0;
        sn_u8 cd_after_hurt = 0u;
        for (f = 0; f < (int)act->ia_count; ++f) {
            if (act->ia_type[f] == SN_IA_SWING_ROPE) { ia_idx = f; break; }
        }
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, (sn_s16)act->ia_x[ia_idx], (sn_s16)(act->ia_y[ia_idx] + 6));
        p.qWorldX = SN_Q(act->ia_x[ia_idx]);
        p.qWorldY = SN_Q(act->ia_y[ia_idx] + 6);
        p.in_air = 1u;
        sn_entities_init(&w, act);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        {
            sn_u8 grabbed = (w.ride_kind == 5u);
            /* Inflict hurt while riding */
            p.hurt_air = 1u;
            p.qSpeedAirY = -0x0380;
            p.qSpeedAirX = -0x0200;
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, 1u);
            cd_after_hurt = w.ride_cooldown;
            /* Run 450 frames: Sonic flies off hurt arc without re-grabbing, recovers on IA 18 spring,
             * rides Swing Rope past right exit (x > 3448), and lands cleanly with ride_kind == 0. */
            for (f = 0; f < 450; ++f) {
                sn_player_step(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
                sn_entities_begin_frame(&w);
                sn_entities_step(&w, &p, &tctx, (sn_u8)(f + 2));
                if (p.hurt_air && w.ride_kind != 0u) saw_regrab_while_hurt = 1;
            }
            snprintf(buf, sizeof(buf), "grabbed=%u cd=%u regrab=%d end_hurt=%u end_ride=%u end_y=%d",
                     (unsigned)grabbed, (unsigned)cd_after_hurt, saw_regrab_while_hurt,
                     (unsigned)p.hurt_air, (unsigned)w.ride_kind, (int)(p.qWorldY >> 8));
            check(grabbed && cd_after_hurt == 30u && !saw_regrab_while_hurt && p.hurt_air == 0u && w.ride_kind == 0u,
                  "SwingRope_HurtRecovery_NoStunLoop", buf);
        }
    }

    /* 11. Act 1 Badnik Defeat & 16-Frame Explosion Expiry (no stale particles, no warp) */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_NGHZ_1);
        int f, i, active_after_16 = 0, expl_draws_after_16 = 0;
        sn_s16 ex = (sn_s16)act->enemy_x[0];
        sn_s16 ey = (sn_s16)act->enemy_y[0];
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, ex, (sn_s16)(ey - 16));
        p.qWorldX = SN_Q(ex);
        p.qWorldY = SN_Q(ey - 16);
        p.in_air = 1u;
        p.rolling = 1u;
        p.qSpeedAirY = 0x0200;
        sn_entities_init(&w, act);
        /* Step once to spawn and hit first Gamigami crab */
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        {
            sn_u8 dead_bit = (sn_u8)(w.enemy_dead[0] & 1u);
            sn_u8 spawned_active = w.particles[0].active;
            sn_u8 spawned_timer = w.particles[0].timer;
            sn_u32 score_after = p.score;
            sn_s16 px_after = (sn_s16)(p.qWorldX >> 8);
            /* Tick 16 more frames; explosion must expire completely by frame 17 */
            for (f = 0; f < 17; ++f) {
                sn_entities_begin_frame(&w);
                sn_entities_step(&w, &p, &tctx, (sn_u8)(f + 1));
            }
            for (i = 0; i < (int)SN_MAX_PARTICLES; ++i) {
                if (w.particles[i].active) active_after_16++;
            }
            for (i = 0; i < w.draw_count; ++i) {
                sn_u16 s = w.draw_objs[i].spr_id;
                if (s == OBJ_SPR_EXPLOSION || s == OBJ_SPR_EXPLOSION_1 ||
                    s == OBJ_SPR_EXPLOSION_2 || s == OBJ_SPR_EXPLOSION_3) {
                    expl_draws_after_16++;
                }
            }
            snprintf(buf, sizeof(buf), "dead=%u score=%lu px=%d(exp %d) p0=%u(t=%u) rem=%d draws=%d",
                     (unsigned)dead_bit, (unsigned long)score_after, (int)px_after, (int)ex,
                     (unsigned)spawned_active, (unsigned)spawned_timer, active_after_16, expl_draws_after_16);
            check(dead_bit == 1u && score_after == 100u && px_after == ex &&
                  spawned_active == 1u && spawned_timer == 15u &&
                  active_after_16 == 0 && expl_draws_after_16 == 0,
                  "BadnikDefeat_And_ExplosionExpiry", buf);
        }
    }

    printf("\nSUMMARY: %d PASS, %d FAIL\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
