param(
    [string]$Filter = "test_*.c",
    [switch]$RebuildObjs
)

$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $RepoRoot

$env:PATH = "C:\msys64\ucrt64\bin;C:\mingw64\bin;" + $env:PATH

$ObjDir = Join-Path $RepoRoot "build\test_obj"
$BinDir = Join-Path $RepoRoot "build\test_bin"
New-Item -ItemType Directory -Force -Path $ObjDir, $BinDir | Out-Null

$CoreSources = @(
    "src/core/sn_math.c",
    "src/core/sn_terrain.c",
    "src/core/sn_act.c",
    "src/core/sn_player.c",
    "src/core/sn_entities.c",
    "src/core/sn_boss_z1.c",
    "src/core/sn_boss_z2.c",
    "src/core/sn_boss_z3.c",
    "src/core/sn_boss_z4.c",
    "src/ngpc/sn_save_v2.c",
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
    "build/gen_assets/imz_act2_entities.c"
)

$IncFlags = @("-I.", "-Isrc", "-Isrc/core", "-Isrc/audio", "-Isrc/ngpc", "-Ibuild", "-Ibuild/gen_assets")
$CommonFlags = @("-std=c11", "-O2", "-DSN_HOST_TEST", "-Wall", "-Wno-unused-function", "-Wno-unused-variable") + $IncFlags

$CoreObjs = @()
foreach ($src in $CoreSources) {
    $objName = ($src -replace '[/\\]', '_') -replace '\.c$', '.o'
    $objPath = Join-Path $ObjDir $objName
    $CoreObjs += $objPath
    if ($RebuildObjs -or -not (Test-Path $objPath) -or ((Get-Item $src).LastWriteTime -gt (Get-Item $objPath).LastWriteTime)) {
        & gcc @CommonFlags -c $src -o $objPath
        if ($LASTEXITCODE -ne 0) {
            Write-Error "Failed to compile core object: $src"
            exit 1
        }
    }
}

$StubObj = Join-Path $ObjDir "host_sfx_stub.o"
if ($RebuildObjs -or -not (Test-Path $StubObj)) {
    & gcc @CommonFlags -c "tests/harness/host_sfx_stub.c" -o $StubObj
    if ($LASTEXITCODE -ne 0) { exit 1 }
}

$Tests = Get-ChildItem (Join-Path $RepoRoot "tests\harness") -Filter $Filter |
    Where-Object { $_.Name -notin @("test_stubs_cpz.c") } |
    Sort-Object Name

$Passed = 0
$Failed = 0
$FailedNames = @()

foreach ($t in $Tests) {
    $raw = Get-Content $t.FullName -Raw
    $hasSfx = $raw -match 'void\s+sn_sfx_play'
    $exePath = Join-Path $BinDir ($t.BaseName + ".exe")
    $linkObjs = @($t.FullName) + $CoreObjs
    if (-not $hasSfx) {
        $linkObjs += $StubObj
    }

    $ErrorActionPreference = "Continue"
    $buildOut = & gcc @CommonFlags @linkObjs -o $exePath -lm 2>&1
    $buildRc = $LASTEXITCODE
    $ErrorActionPreference = "Stop"
    if ($buildRc -ne 0) {
        Write-Host ("[BUILD FAIL] " + $t.Name) -ForegroundColor Red
        $buildOut | Select-Object -First 4 | ForEach-Object { Write-Host ("       " + $_) }
        $Failed++
        $FailedNames += ($t.Name + " (build)")
        continue
    }

    $ErrorActionPreference = "Continue"
    $out = & $exePath 2>&1
    $rc = $LASTEXITCODE
    $ErrorActionPreference = "Stop"
    if ($rc -eq 0) {
        Write-Host ("[PASS] " + $t.Name) -ForegroundColor Green
        $Passed++
    } else {
        Write-Host ("[FAIL] " + $t.Name + " (exit $rc)") -ForegroundColor Red
        $out | Select-Object -Last 8 | ForEach-Object { Write-Host ("       " + $_) }
        $Failed++
        $FailedNames += $t.Name
    }
}

Write-Host ""
Write-Host ("Summary: $Passed passed, $Failed failed (out of $($Passed + $Failed))")
if ($Failed -gt 0) {
    Write-Host ("Failed: " + ($FailedNames -join ", ")) -ForegroundColor Red
    exit 1
}
exit 0
