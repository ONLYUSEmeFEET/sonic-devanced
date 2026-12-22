param(
    [switch]$Clean
)

$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$OutDir = Join-Path $RepoRoot "build\trace_bin"
$OutExe = Join-Path $OutDir "pc_trace.exe"

if ($Clean) {
    if (Test-Path $OutExe) { Remove-Item -Force $OutExe }
    exit 0
}

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$env:PATH = "C:\msys64\ucrt64\bin;C:\mingw64\bin;" + $env:PATH

$Sources = @(
    "tests/trace/pc_trace.c",
    "tests/harness/host_sfx_stub.c",
    "src/core/sn_math.c",
    "src/core/sn_terrain.c",
    "src/core/sn_camera.c",
    "src/core/sn_act.c",
    "src/core/sn_player.c",
    "src/core/sn_entities.c",
    "src/core/sn_boss_z1.c",
    "src/core/sn_boss_z2.c",
    "src/core/sn_boss_z3.c",
    "src/core/sn_boss_z4.c",
    "src/core/sn_boss_z5.c",
    "src/core/sn_boss_z6.c",
    "src/core/sn_boss_z7.c",
    "src/core/sn_boss_xtra.c",
    "build/gen_assets/nghz_act1_coll.c",
    "build/gen_assets/nghz_act1_gfx.c",
    "build/gen_assets/nghz_act1_entities.c",
    "build/gen_assets/nghz_act2_coll.c",
    "build/gen_assets/nghz_act2_gfx.c",
    "build/gen_assets/nghz_act2_entities.c",
    "build/gen_assets/sbz_act1_coll.c",
    "build/gen_assets/sbz_act1_gfx.c",
    "build/gen_assets/sbz_act1_entities.c",
    "build/gen_assets/sbz_act2_coll.c",
    "build/gen_assets/sbz_act2_gfx.c",
    "build/gen_assets/sbz_act2_entities.c",
    "build/gen_assets/cpz_act1_coll.c",
    "build/gen_assets/cpz_act1_gfx.c",
    "build/gen_assets/cpz_act1_entities.c",
    "build/gen_assets/cpz_act2_coll.c",
    "build/gen_assets/cpz_act2_gfx.c",
    "build/gen_assets/cpz_act2_entities.c",
    "build/gen_assets/imz_act1_coll.c",
    "build/gen_assets/imz_act1_gfx.c",
    "build/gen_assets/imz_act1_entities.c",
    "build/gen_assets/imz_act2_coll.c",
    "build/gen_assets/imz_act2_gfx.c",
    "build/gen_assets/imz_act2_entities.c",
    "build/gen_assets/aiz_act1_coll.c",
    "build/gen_assets/aiz_act1_gfx.c",
    "build/gen_assets/aiz_act1_entities.c",
    "build/gen_assets/aiz_act2_coll.c",
    "build/gen_assets/aiz_act2_gfx.c",
    "build/gen_assets/aiz_act2_entities.c",
    "build/gen_assets/z6_act1_coll.c",
    "build/gen_assets/z6_act1_gfx.c",
    "build/gen_assets/z6_act1_entities.c",
    "build/gen_assets/z6_act2_coll.c",
    "build/gen_assets/z6_act2_gfx.c",
    "build/gen_assets/z6_act2_entities.c",
    "build/gen_assets/z7_act1_coll.c",
    "build/gen_assets/z7_act1_gfx.c",
    "build/gen_assets/z7_act1_entities.c",
    "build/gen_assets/z7_act2_coll.c",
    "build/gen_assets/z7_act2_gfx.c",
    "build/gen_assets/z7_act2_entities.c"
) | ForEach-Object { Join-Path $RepoRoot $_ }

$Flags = @(
    "-std=c11",
    "-O2",
    "-DSN_HOST_TEST",
    "-Wall",
    "-Wno-unused-function",
    "-Wno-unused-variable",
    "-I$RepoRoot",
    "-I$RepoRoot\src",
    "-I$RepoRoot\src\core",
    "-I$RepoRoot\src\audio",
    "-I$RepoRoot\src\ngpc",
    "-I$RepoRoot\build",
    "-I$RepoRoot\build\gen_assets"
)

& gcc @Flags @Sources -o $OutExe -lm
if ($LASTEXITCODE -ne 0) {
    Write-Error "Failed to build pc_trace.exe"
    exit $LASTEXITCODE
}

Write-Host "[build_pc_trace] Built $OutExe"
