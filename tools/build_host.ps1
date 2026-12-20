param(
    [switch]$Clean
)

$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
$BuildDir = Join-Path $RepoRoot "build"
$OutExe = Join-Path $BuildDir "sonicnhost.exe"

if ($Clean) {
    if (Test-Path $OutExe) { Remove-Item $OutExe -Force }
    exit 0
}

New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

$env:PATH = "C:\msys64\ucrt64\bin;C:\mingw64\bin;" + $env:PATH

$Sources = @(
    (Join-Path $RepoRoot "src\host\arm_cpu.c"),
    (Join-Path $RepoRoot "src\host\e32_loader.c"),
    (Join-Path $RepoRoot "src\host\symbian_shims.c"),
    (Join-Path $RepoRoot "src\host\oracle.c"),
    (Join-Path $RepoRoot "src\host\ab_verify.c"),
    (Join-Path $RepoRoot "src\core\sn_math.c"),
    (Join-Path $RepoRoot "src\core\sn_terrain.c"),
    (Join-Path $RepoRoot "src\core\sn_camera.c"),
    (Join-Path $RepoRoot "src\core\sn_player.c"),
    (Join-Path $RepoRoot "tests\harness\host_sfx_stub.c"),
    (Join-Path $RepoRoot "src\reimpl\reimpl_registry.c"),
    (Join-Path $RepoRoot "src\reimpl\reimpl_ppu.c"),
    (Join-Path $RepoRoot "src\reimpl\reimpl_sim.c"),
    (Join-Path $RepoRoot "src\reimpl\reimpl_player.c"),
    (Join-Path $RepoRoot "src\host\host_main.c")
)

$Flags = @(
    "-std=c11",
    "-O2",
    "-Wall",
    "-Wextra",
    "-DSDL_MAIN_HANDLED",
    "-I" + (Join-Path $RepoRoot "src\core"),
    "-I" + (Join-Path $RepoRoot "src\audio"),
    "-IC:\msys64\ucrt64\include",
    "-LC:\msys64\ucrt64\lib"
)

& gcc @Flags @Sources -o $OutExe -lSDL2 -lm
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# Copy SDL2.dll next to sonicnhost.exe for clean-PATH execution
$SdlDll = "C:\msys64\ucrt64\bin\SDL2.dll"
if (Test-Path $SdlDll) {
    Copy-Item $SdlDll (Join-Path $BuildDir "SDL2.dll") -Force
}

Write-Host "[build_host] Built $OutExe"
