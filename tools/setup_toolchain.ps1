param(
    [switch]$Update
)

$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
$ToolchainDir = Join-Path $RepoRoot "tools\ngpcraft"
$ToolchainUrl = "https://github.com/Tixul/NgpCraft_Toolchain.git"

if (Test-Path (Join-Path $ToolchainDir "ngpcraft.py")) {
    if ($Update) {
        Write-Host "Updating NgpCraft Toolchain in $ToolchainDir..."
        git -C $ToolchainDir pull --ff-only
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    } else {
        Write-Host "NgpCraft Toolchain already installed at $ToolchainDir (pass -Update to pull latest)."
    }
} else {
    Write-Host "Cloning NgpCraft Toolchain into $ToolchainDir..."
    git clone --depth 1 $ToolchainUrl $ToolchainDir
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

python (Join-Path $ToolchainDir "ngpcraft.py") --version
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
