param(
    [switch]$Update,
    [switch]$InstallMgba,
    [switch]$InstallMgbaLibretro,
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

if ($InstallMgba -or $InstallMgbaLibretro) {
    $MgbaRoot = Join-Path $RepoRoot "tools\emulator\mgba"
    $LibretroDll = Join-Path $MgbaRoot "mgba_libretro.dll"
    if (Test-Path $LibretroDll) {
        Write-Host "mGBA libretro core already installed at $LibretroDll."
    } else {
        New-Item -ItemType Directory -Force -Path $MgbaRoot | Out-Null
        $TmpDir = Join-Path $RepoRoot "build\tmp_mgba_libretro"
        New-Item -ItemType Directory -Force -Path $TmpDir | Out-Null
        $ZipPath = Join-Path $TmpDir "mgba_libretro.dll.zip"
        $LibretroUrl = "https://buildbot.libretro.com/nightly/windows/x86_64/latest/mgba_libretro.dll.zip"
        Write-Host "Downloading mGBA libretro core from $LibretroUrl..."
        curl.exe -fsSL -o $ZipPath $LibretroUrl
        if ($LASTEXITCODE -ne 0) {
            throw "Failed to download mGBA libretro core from $LibretroUrl (exit $LASTEXITCODE)"
        }
        $ZipHash = (Get-FileHash -Algorithm SHA256 $ZipPath).Hash.ToLower()
        Expand-Archive -Path $ZipPath -DestinationPath $TmpDir -Force
        $ExtractedDll = Join-Path $TmpDir "mgba_libretro.dll"
        if (-not (Test-Path $ExtractedDll)) {
            throw "mgba_libretro.dll missing inside downloaded archive."
        }
        Copy-Item -Path $ExtractedDll -Destination $LibretroDll -Force
        $DllHash = (Get-FileHash -Algorithm SHA256 $LibretroDll).Hash.ToLower()
        Remove-Item -Recurse -Force $TmpDir
        $VersionFile = Join-Path $MgbaRoot "version.txt"
        $Entry = "libretro_zip_sha256=$ZipHash`nlibretro_dll_sha256=$DllHash"
        if (Test-Path $VersionFile) {
            $Existing = Get-Content -Path $VersionFile -Raw
            $Existing = $Existing -replace '(?m)^libretro_(?:zip|dll)_sha256=.*\r?\n?', ''
            Set-Content -Path $VersionFile -Value ($Existing.TrimEnd() + "`n" + $Entry) -Encoding ASCII
        } else {
            Set-Content -Path $VersionFile -Value $Entry -Encoding ASCII
        }
        Write-Host "Installed mGBA libretro core at $LibretroDll (SHA-256: $DllHash)"
    }
}
