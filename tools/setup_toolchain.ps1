param(
    [switch]$Update,
    [switch]$InstallMgba,
    [string]$MgbaVersion = "0.10.5"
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

if ($InstallMgba) {
    $MgbaRoot = Join-Path $RepoRoot "tools\emulator\mgba"
    $MgbaExe = Join-Path $MgbaRoot "mGBA.exe"
    $MgbaSdlExe = Join-Path $MgbaRoot "mgba-sdl.exe"
    if ((Test-Path $MgbaExe) -or (Test-Path $MgbaSdlExe)) {
        Write-Host "mGBA already installed at $MgbaRoot."
    } else {
        $SevenZip = (Get-Command 7z -ErrorAction SilentlyContinue).Source
        if (-not $SevenZip -and (Test-Path "C:\Program Files\7-Zip\7z.exe")) {
            $SevenZip = "C:\Program Files\7-Zip\7z.exe"
        }
        if (-not $SevenZip) {
            throw "7-Zip (7z.exe) is required to extract mGBA-$MgbaVersion-win64.7z."
        }

        New-Item -ItemType Directory -Force -Path $MgbaRoot | Out-Null
        $ArchiveName = "mGBA-$MgbaVersion-win64.7z"
        $DownloadUrl = "https://github.com/mgba-emu/mgba/releases/download/$MgbaVersion/$ArchiveName"
        $TmpDir = Join-Path $RepoRoot "build\tmp_mgba"
        New-Item -ItemType Directory -Force -Path $TmpDir | Out-Null
        $ArchivePath = Join-Path $TmpDir $ArchiveName
        $ExtractDir = Join-Path $TmpDir "extracted"
        if (Test-Path $ExtractDir) { Remove-Item -Recurse -Force $ExtractDir }

        Write-Host "Downloading pinned portable mGBA $MgbaVersion from $DownloadUrl..."
        curl.exe -fsSL -o $ArchivePath $DownloadUrl
        if ($LASTEXITCODE -ne 0) {
            throw "Failed to download mGBA archive from $DownloadUrl (exit $LASTEXITCODE)"
        }

        $ArchiveHash = (Get-FileHash -Algorithm SHA256 $ArchivePath).Hash.ToLower()
        Write-Host "Downloaded $ArchiveName (SHA-256: $ArchiveHash)"

        Write-Host "Extracting mGBA into $MgbaRoot..."
        & $SevenZip x -y "-o$ExtractDir" $ArchivePath | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw "7-Zip extraction failed (exit $LASTEXITCODE)"
        }

        $InnerDir = Get-ChildItem $ExtractDir -Directory | Select-Object -First 1
        $SrcDir = if ($InnerDir) { $InnerDir.FullName } else { $ExtractDir }
        Copy-Item -Path (Join-Path $SrcDir "*") -Destination $MgbaRoot -Recurse -Force
        Remove-Item -Recurse -Force $TmpDir
        Set-Content -Path (Join-Path $MgbaRoot "version.txt") -Value "$MgbaVersion`nsha256=$ArchiveHash" -Encoding ASCII
        Write-Host "Installed portable mGBA $MgbaVersion at $MgbaRoot"
    }
}
