#ifndef SN_TRACE_RUNNER_H
#define SN_TRACE_RUNNER_H

#include "../../build/sn_build_config.h"
#include "../core/sn_types.h"
#include "../core/sn_terrain.h"
#include "../core/sn_player.h"
#include "../core/sn_entities.h"
#include "../core/sn_boss_z1.h"
#include "../core/sn_boss_z2.h"
#include "../core/sn_boss_z3.h"
#include "../core/sn_boss_z4.h"
#include "../core/sn_boss_z5.h"
#include "../core/sn_boss_z6.h"
#include "../core/sn_boss_z7.h"
#include "../core/sn_boss_xtra.h"

#if SN_TRACE_BUILD
sn_u8 sn_trace_run_all(
    SnTerrainCtx *tctx,
    SnPlayerState *p,
    SnEntityWorld *w,
    SnBossZ1 *b1,
    SnBossZ2 *b2,
    SnBossZ3 *b3,
    SnBossZ4 *b4,
    SnBossZ5 *b5,
    SnBossZ6 *b6,
    SnBossZ7 *b7,
    SnBossXtra *bx
);
#elif SN_FPS_SOAK_BUILD
#include "../core/sn_camera.h"
sn_u8 sn_fps_soak_run_all(
    SnTerrainCtx *tctx,
    SnPlayerState *p,
    SnViewCam *vc,
    SnEntityWorld *w,
    SnBossZ1 *b1,
    SnBossZ2 *b2,
    SnBossZ3 *b3,
    SnBossZ4 *b4,
    SnBossZ5 *b5,
    SnBossZ6 *b6,
    SnBossZ7 *b7,
    SnBossXtra *bx,
    volatile sn_u8 *vblank_flag,
    volatile sn_u8 *vblank_ticks,
    volatile sn_u8 *vblank_ras
);
#else
sn_u8 sn_trace_runner_unused(void);
#endif

#endif /* SN_TRACE_RUNNER_H */
