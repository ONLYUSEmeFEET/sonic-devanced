param(
    [string]$Size = "2M",
    [switch]$DebugInfo,
    [switch]$Clean
)

$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
$BuildDir = Join-Path $RepoRoot "build"
$OutRom = Join-Path $BuildDir "sonic_devanced.ngc"

if ($Clean) {
    if (Test-Path $BuildDir) {
        Remove-Item -Path $BuildDir -Recurse -Force
        Write-Host "Cleaned $BuildDir"
    }
    exit 0
}

$ToolchainCandidates = @(
    (Join-Path $RepoRoot "tools\ngpcraft\ngpcraft.py")
)
if ($env:NGPCRAFT_HOME) {
    $ToolchainCandidates += (Join-Path $env:NGPCRAFT_HOME "ngpcraft.py")
}

$NgpCraftPy = $ToolchainCandidates | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
if (-not $NgpCraftPy) {
    Write-Error "NgpCraft Toolchain not found. Run .\tools\setup_toolchain.ps1 first."
    exit 1
}

$ArgsList = @($NgpCraftPy, "build", $RepoRoot, "-o", $OutRom)
if ($Size -ne "") {
    $ArgsList += @("--size", $Size)
}
if ($DebugInfo) {
    $ArgsList += "-g"
}

& python @ArgsList
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

$BudgetScript = Join-Path $PSScriptRoot "check_budget.py"
$MapFile = Join-Path $BuildDir "ngpcraft\sonic_devanced.map"
if ((Test-Path $BudgetScript) -and (Test-Path $MapFile)) {
    $BudgetArgs = @($BudgetScript, "--map", $MapFile, "--rom", $OutRom, "--mode", "devanced")
    $NgdbgFile = Join-Path $BuildDir "sonic_devanced.ngdbg"
    if (Test-Path $NgdbgFile) {
        $BudgetArgs += @("--ngdbg", $NgdbgFile)
    }
    & python @BudgetArgs
    exit $LASTEXITCODE
}
exit 0
