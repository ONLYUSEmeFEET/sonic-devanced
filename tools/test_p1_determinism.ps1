$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $RepoRoot

Write-Host "=== P1 EXIT GATE: 1. Retail Manifest Check ==="
python .\tools\retail_manifest.py
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "=== P1 EXIT GATE: 2. Build sonicnhost.exe ==="
& (Join-Path $PSScriptRoot "build_host.ps1")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# Test under clean Windows PATH (no MSYS2/MinGW DLL lookup shortcuts)
$SavedPath = $env:PATH
$env:PATH = "C:\WINDOWS\system32;C:\WINDOWS;C:\WINDOWS\System32\Wbem"

try {
    Write-Host "=== P1 EXIT GATE: 3. ARMv4 CPU Self-Test (Clean PATH) ==="
    & .\build\sonicnhost.exe --cpu-selftest
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $RecPath = "build\p1_nghz_letterbox.snrec"
    $SaveDir = "build\p1_det_save"
    $ShotDir = "build\p1_shots"
    $Script = "980-990:START,1080-1090:A,1200-1210:A,1320-1330:A,1440-1450:A,1560-1570:A,1680-1690:A,1820-2100:RIGHT,1940-1960:A+RIGHT"

    Write-Host "=== P1 EXIT GATE: 4. Record 2200-Frame NGHZ Act 1 LetterBox Trace ==="
    if (Test-Path $SaveDir) { Remove-Item -Path $SaveDir -Recurse -Force }
    if (Test-Path $ShotDir) { Remove-Item -Path $ShotDir -Recurse -Force }
    & .\build\sonicnhost.exe --headless --deterministic --save-dir $SaveDir --record $RecPath --exit-after 2200 --script $Script --shot-dir $ShotDir --shot-every 200
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "=== P1 EXIT GATE: 5. Independent Replay #1 (Clean PATH, Same SaveDir) ==="
    & .\build\sonicnhost.exe --headless --deterministic --save-dir $SaveDir --replay $RecPath
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "=== P1 EXIT GATE: 6. Independent Replay #2 (Clean PATH, Same SaveDir) ==="
    & .\build\sonicnhost.exe --headless --deterministic --save-dir $SaveDir --replay $RecPath
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "=== P1 EXIT GATE: ALL CHECKS PASSED (4400/4400 REPLAY FRAMES BIT-EXACT) ==="
} finally {
    $env:PATH = $SavedPath
}
