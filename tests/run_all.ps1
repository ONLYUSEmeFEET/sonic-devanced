param(
    [ValidateSet("regression", "trace", "device", "save")]
    [string]$Category = "regression",
    [string]$Filter = "test_*.c",
    [switch]$RebuildObjs
)

$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $RepoRoot

if ($Category -eq "trace") {
    $BuildPcTrace = Join-Path $RepoRoot "tests\trace\build_pc_trace.ps1"
    $TraceDiff = Join-Path $RepoRoot "tools\trace_diff.py"
    $CorpusDir = Join-Path $RepoRoot "tests\corpus"
    $PcOutDir = Join-Path $RepoRoot "build\traces\pc"
    $GbaDir = Join-Path $RepoRoot "build\traces\gba"
    $PcExe = Join-Path $RepoRoot "build\trace_bin\pc_trace.exe"

    if (-not (Test-Path $BuildPcTrace) -or -not (Test-Path $TraceDiff)) {
        Write-Host "[SKIP/UNAVAILABLE] Trace category (GBA vs PC) is not populated yet (Phase 2)." -ForegroundColor Yellow
        exit 2
    }

    Write-Host "[INFO] Building pc_trace.exe..."
    & $BuildPcTrace
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    New-Item -ItemType Directory -Force -Path $PcOutDir | Out-Null
    $Scripts = Get-ChildItem $CorpusDir -Filter "*.inputs" | Sort-Object Name
    if ($Scripts.Count -eq 0) {
        Write-Host "[FAIL] No .inputs scripts found in $CorpusDir" -ForegroundColor Red
        exit 1
    }

    foreach ($sc in $Scripts) {
        $outTrace = Join-Path $PcOutDir ($sc.BaseName + ".pctrace")
        & $PcExe $sc.FullName $outTrace
        if ($LASTEXITCODE -ne 0) {
            Write-Host ("[FAIL] pc_trace failed on " + $sc.Name) -ForegroundColor Red
            exit $LASTEXITCODE
        }
    }

    $GbaFiles = @()
    if (Test-Path $GbaDir) {
        $GbaFiles = @(Get-ChildItem $GbaDir -Filter "*.gbatrace")
    }
    if ($GbaFiles.Count -eq 0) {
        Write-Host ("[FAIL] Missing .gbatrace oracle traces in $GbaDir. " +
                    "Generated $($Scripts.Count) PC traces in $PcOutDir. " +
                    "Capture GBA oracle traces via tools/gba_oracle/trace.lua in mGBA before running trace diff.") -ForegroundColor Red
        exit 1
    }

    python $TraceDiff --corpus-a $PcOutDir --corpus-b $GbaDir
    exit $LASTEXITCODE
}

if ($Category -eq "save") {
    python (Join-Path $RepoRoot "tests\test_save_tcg_e2e.py")
    exit $LASTEXITCODE
}

if ($Category -eq "device") {
    $DevTrace = Join-Path $RepoRoot "tools\device_trace.ps1"
    if (-not (Test-Path $DevTrace)) {
        Write-Host "[SKIP/UNAVAILABLE] Device trace category (PC vs NGPC) is not populated yet (Phase 3)." -ForegroundColor Yellow
        exit 2
    }
    & $DevTrace
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    python (Join-Path $RepoRoot "tools\check_tlcs900_asm.py") --since-minutes 15
    exit $LASTEXITCODE
}

$env:PATH = "C:\msys64\ucrt64\bin;C:\mingw64\bin;" + $env:PATH

$ObjDir = Join-Path $RepoRoot "build\test_obj"
$BinDir = Join-Path $RepoRoot "build\test_bin"
New-Item -ItemType Directory -Force -Path $ObjDir, $BinDir | Out-Null

$CoreSources = @(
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
    "src/ngpc/sn_save_v2.c",
    "src/ngpc/sn_tcg_bridge.c",
    "src/ngpc/sn_menu_flow.c",
    "src/ngpc/sn_scenes.c",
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
    "build/gen_assets/z7_act2_entities.c",
    "build/gen_assets/sa1_menu_gfx.c",
    "build/gen_assets/sa1_ending_gfx.c",
    "build/gen_assets/knuckles_gfx.c",
    "build/gen_assets/tails_gfx.c",
    "build/gen_assets/amy_gfx.c"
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
    if ($raw -notmatch '(\bassert\b|\bFAIL\b|\bexit\s*\(\s*1\s*\)|\breturn\s+1\b|\breturn\s+[^;]*\?\s*1\s*:\s*0|\breturn\s+[A-Za-z_]\w*\s*!=|\bg_fail\b|\bfailed\b)') {
        Write-Host ("[NO-ASSERT FAIL] " + $t.Name + " contains no assertion or failure return") -ForegroundColor Red
        $Failed++
        $FailedNames += ($t.Name + " (no-assert)")
        continue
    }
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
if ($Filter -eq "test_*.c") {
    Write-Host ""
    Write-Host "[INFO] Running all-zones SA1 object parity & systemic anomaly auditors..."
    python (Join-Path $RepoRoot "tools\verify_all_zones_objects.py")
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    python (Join-Path $RepoRoot "tools\audit_level_anomalies.py")
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
exit 0
