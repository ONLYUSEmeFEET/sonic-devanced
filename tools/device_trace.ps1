param(
    [string]$Corpus = "tests\corpus",
    [string]$Script = "",
    [switch]$NoAsmTerrain,
    [int]$MaxFrames = 0,
    [int]$TimeoutSec = 120
)

$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $RepoRoot

$AresDir = Join-Path $RepoRoot "reference\ngpc\emulators\ares-v131"
$AresExe = Join-Path $AresDir "ares.exe"
$HeadlessExeCandidates = @(
    (Join-Path $RepoRoot "build\ngpc_headless\ares_ngpc_headless.exe"),
    (Join-Path (Split-Path -Parent $RepoRoot) "tcg_ngpc_remake\build\ngpc_headless\ares_ngpc_headless.exe")
)
$HeadlessExe = $HeadlessExeCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
$SysDir = Join-Path $AresDir "Systems\Neo Geo Pocket Color.sys"
$CpuRamPath = Join-Path $SysDir "cpu.ram"
$ApuRamPath = Join-Path $SysDir "apu.ram"
$SettingsPath = Join-Path $AresDir "settings.bml"
$BiosPath = (Join-Path $RepoRoot "reference\ngpc\roms\ngpcbios.rom") -replace '\\', '/'
$TraceRom = Join-Path $RepoRoot "build\sonic_devanced_trace.ngc"
$TraceSav = Join-Path $RepoRoot "build\sonic_devanced_trace.sav"
$PcDir = Join-Path $RepoRoot "build\traces\pc"
$DevDir = Join-Path $RepoRoot "build\traces\dev"
$SettingsBak = Join-Path $RepoRoot "build\ares_settings_backup.bml"

if (-not (Test-Path $AresExe)) {
    Write-Error "ares.exe not found at $AresExe"
    exit 1
}
if (-not (Test-Path $BiosPath)) {
    Write-Error "NGPC BIOS not found at $BiosPath"
    exit 1
}

Write-Host "=== Device Trace Gate (NoAsmTerrain=$NoAsmTerrain) ==="

# 1. Determine batch count required to fit Chip 1 flash buffer (0x930000..0x9EFFFF)
$BaseGenArgs = @("tools\gen_device_trace_script.py")
if ($Script -ne "") {
    $BaseGenArgs += @("--script", $Script)
} else {
    $BaseGenArgs += @("--corpus", $Corpus)
}
if ($MaxFrames -gt 0) {
    $BaseGenArgs += @("--max-frames", "$MaxFrames")
}
$BatchCountRaw = & python @BaseGenArgs --print-batch-count
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$BatchCount = [int](($BatchCountRaw | Select-Object -Last 1).Trim())
Write-Host "[device_trace] Corpus requires $BatchCount batch(es) in Chip 1 trace buffer."

# 2. Build pc_trace.exe and generate .pctrace baseline for all input scripts
& powershell -NoProfile -ExecutionPolicy Bypass -File "tests\trace\build_pc_trace.ps1"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

New-Item -ItemType Directory -Force -Path $PcDir | Out-Null
Get-ChildItem $PcDir -Filter "*.pctrace" -ErrorAction SilentlyContinue | Remove-Item -Force
$PcExe = Join-Path $RepoRoot "build\trace_bin\pc_trace.exe"
$InputFiles = if ($Script -ne "") { @(Get-Item $Script) } else { @(Get-ChildItem $Corpus -Filter "*.inputs" | Sort-Object Name) }
foreach ($sc in $InputFiles) {
    $outPc = Join-Path $PcDir ($sc.BaseName + ".pctrace")
    if ($MaxFrames -gt 0) {
        & $PcExe $sc.FullName $outPc "$MaxFrames"
    } else {
        & $PcExe $sc.FullName $outPc
    }
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

Add-Type -AssemblyName System.Drawing
$ProbeSrc = @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;

public class AresWinProbe {
    delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumWindowsProc lpEnumFunc, IntPtr lParam);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr hWnd);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr hWnd, StringBuilder lpString, int nMaxCount);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr hWnd, out RECT lpRect);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr hWnd, ref POINT lpPoint);
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr hWnd, IntPtr hdcBlt, uint nFlags);

    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }

    public class ProbeResult {
        public bool Found;
        public string Title = "";
        public int Width, Height;
        public int R, G, B;
        public string Mode = "";
    }

    public static ProbeResult Sample(uint targetPid) {
        ProbeResult best = new ProbeResult();
        EnumWindows((hWnd, lParam) => {
            uint pid;
            GetWindowThreadProcessId(hWnd, out pid);
            if (pid != targetPid || !IsWindowVisible(hWnd)) return true;
            StringBuilder sb = new StringBuilder(256);
            GetWindowText(hWnd, sb, sb.Capacity);
            string title = sb.ToString();
            if (string.IsNullOrEmpty(title) || title == "Configuration") return true;
            RECT rc;
            if (!GetClientRect(hWnd, out rc)) return true;
            int w = rc.Right - rc.Left;
            int h = rc.Bottom - rc.Top;
            if (w <= 50 || h <= 50) return true;

            best.Found = true;
            best.Title = title;
            best.Width = w;
            best.Height = h;

            try {
                using (Bitmap bmp = new Bitmap(w, h, PixelFormat.Format32bppArgb)) {
                    using (Graphics g = Graphics.FromImage(bmp)) {
                        IntPtr hdc = g.GetHdc();
                        bool ok = PrintWindow(hWnd, hdc, 2); // PW_RENDERFULLCONTENT
                        g.ReleaseHdc(hdc);
                        if (ok) {
                            Color c = bmp.GetPixel(w / 2, h / 2);
                            if (c.R != 0 || c.G != 0 || c.B != 0) {
                                best.R = c.R; best.G = c.G; best.B = c.B;
                                best.Mode = "PrintWindow";
                                return false;
                            }
                        }
                    }
                }
            } catch {}

            try {
                POINT pt = new POINT { X = w / 2, Y = h / 2 };
                ClientToScreen(hWnd, ref pt);
                using (Bitmap px = new Bitmap(1, 1, PixelFormat.Format32bppArgb)) {
                    using (Graphics g = Graphics.FromImage(px)) {
                        g.CopyFromScreen(pt.X, pt.Y, 0, 0, new Size(1, 1));
                    }
                    Color c = px.GetPixel(0, 0);
                    best.R = c.R; best.G = c.G; best.B = c.B;
                    best.Mode = "Screen";
                }
            } catch {}
            return false;
        }, IntPtr.Zero);
        return best;
    }
}
'@
if (-not ("AresWinProbe" -as [type])) {
    Add-Type -TypeDefinition $ProbeSrc -ReferencedAssemblies System.Drawing
}

# 4. Run SN_TRACE_BUILD ROM in ares-v131 across all batches (backing up settings.bml cleanly)
Copy-Item -Path $SettingsPath -Destination $SettingsBak -Force
try {
    $txt = Get-Content -Path $SettingsPath -Raw
    $txt = $txt -replace '(?m)^  Fast: .*$', '  Fast: true'
    $txt = $txt -replace '(?m)^  Mute: .*$', '  Mute: true'
    $txt = $txt -replace '(?m)^  Blocking: .*$', '  Blocking: false'
    $txt = $txt -replace '(?m)^  Defocus: .*$', '  Defocus: Allow'
    $txt = $txt -replace '(?m)^  AutoSaveMemory: .*$', '  AutoSaveMemory: true'
    # Preserve user Path, controls, and BIOS.World; only fill BIOS.World if blank
    if ($txt -notmatch '(?ms)^NeoGeoPocketColor\r?\n(?:  [^\r\n]*\r?\n)*?    BIOS\.World:\s*\S+') {
        $txt = [regex]::Replace(
            $txt,
            '(?ms)(^NeoGeoPocketColor\r?\n(?:  [^\r\n]*\r?\n)*?    BIOS\.World)(:[^\r\n]*)?',
            "`$1: $BiosPath"
        )
    }
    Set-Content -Path $SettingsPath -Value $txt -Encoding Ascii

    for ($b = 0; $b -lt $BatchCount; $b++) {
        Write-Host "[device_trace] === Batch $($b + 1)/$BatchCount ==="
        $GenArgs = $BaseGenArgs + @("--batch", "$b")
        & python @GenArgs
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        $BuildArgs = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "tools\build.ps1", "-Size", "4M", "-Trace")
        if ($NoAsmTerrain) {
            $BuildArgs += "-NoAsmTerrain"
        }
        & powershell @BuildArgs
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        if (Test-Path $TraceSav) { Remove-Item -Path $TraceSav -Force }

        if ($HeadlessExe -and (Test-Path $CpuRamPath)) {
            Write-Host "[device_trace] Running ares_ngpc_headless batch $($b + 1)/$BatchCount (zero-GUI)..."
            $HlArgs = @(
                "--rom", $TraceRom,
                "--bios", $BiosPath,
                "--cpu-ram", $CpuRamPath,
                "--fast-boot",
                "--frames", "24000",
                "--stop-on-flash", "33000c:DONE",
                "--sav-out", $TraceSav
            )
            if (Test-Path $ApuRamPath) {
                $HlArgs += @("--apu-ram", $ApuRamPath)
            }
            & $HeadlessExe @HlArgs
            if ($LASTEXITCODE -ne 0) {
                Write-Host "[FAIL] Headless batch $($b + 1)/$BatchCount exited with $LASTEXITCODE" -ForegroundColor Red
                exit $LASTEXITCODE
            }
            $status = "HEADLESS_DONE"
        } else {
            Get-Process -Name "ares" -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
            Start-Sleep -Milliseconds 500

            Write-Host "[device_trace] Launching ares-v131 batch $($b + 1)/$BatchCount (Fast=true, Audio.Blocking=false, timeout=${TimeoutSec}s)..."
            $proc = Start-Process -FilePath $AresExe -ArgumentList @("--system", "`"Neo Geo Pocket Color`"", "`"$TraceRom`"") -WorkingDirectory $AresDir -PassThru

            $status = "TIMEOUT"
            $redStreak = 0
            for ($t = 1; $t -le $TimeoutSec; $t++) {
                Start-Sleep -Seconds 1
                if ($proc.HasExited) {
                    $status = "EXITED"
                    break
                }
                $pr = [AresWinProbe]::Sample([uint32]$proc.Id)
                if ($pr.Found) {
                    $r = $pr.R; $g = $pr.G; $bcol = $pr.B
                    if (($t % 5) -eq 0 -or ($g -gt 200 -and $r -lt 40 -and $bcol -lt 40) -or ($r -gt 200 -and $g -lt 40 -and $bcol -lt 40)) {
                        Write-Host ("[device_trace] t=${t}s [{0}] {1}x{2} RGB=({3},{4},{5}) title='{6}'" -f $pr.Mode, $pr.Width, $pr.Height, $r, $g, $bcol, $pr.Title)
                    }
                    if ($g -gt 200 -and $r -lt 40 -and $bcol -lt 40) {
                        $status = "DONE"
                        break
                    }
                    if ($r -gt 200 -and $g -lt 40 -and $bcol -lt 40) {
                        $redStreak++
                        if ($redStreak -ge 2) {
                            $status = "RED_FAIL"
                            break
                        }
                    } else {
                        $redStreak = 0
                    }
                } elseif (($t % 5) -eq 0) {
                    Write-Host "[device_trace] t=${t}s waiting for game window..."
                }
            }

            if (-not $proc.HasExited) {
                [void]$proc.CloseMainWindow()
                if (-not $proc.WaitForExit(8000)) {
                    $proc | Stop-Process -Force -ErrorAction SilentlyContinue
                    Start-Sleep -Milliseconds 500
                }
            }
            Start-Sleep -Milliseconds 500

            if ($status -eq "RED_FAIL") {
                Write-Host "[FAIL] Trace ROM batch $($b + 1)/$BatchCount signaled RED failure status." -ForegroundColor Red
                exit 1
            }
            if ($status -eq "TIMEOUT") {
                Write-Host "[FAIL] Trace ROM batch $($b + 1)/$BatchCount did not reach GREEN completion within ${TimeoutSec}s." -ForegroundColor Red
            }
        }

        if (-not (Test-Path $TraceSav)) {
            Write-Host "[FAIL] Save file not written: $TraceSav (status=$status)" -ForegroundColor Red
            exit 2
        }
        $ExtArgs = @("tools\extract_devtrace.py", "--sav", $TraceSav, "--out", $DevDir)
        if ($b -gt 0) {
            $ExtArgs += "--keep-existing"
        }
        $ErrorActionPreference = "Continue"
        & python @ExtArgs
        $extractRc = $LASTEXITCODE
        $ErrorActionPreference = "Stop"

        if ($extractRc -ne 0) {
            Write-Host "[FAIL] Failed to extract completed SNTD/DONE device trace from $TraceSav (batch $($b + 1)/$BatchCount, status=$status, rc=$extractRc)" -ForegroundColor Red
            exit $extractRc
        }
    }
} finally {
    if (Test-Path $SettingsBak) {
        Copy-Item -Path $SettingsBak -Destination $SettingsPath -Force
        Remove-Item -Path $SettingsBak -Force
    }
}

# 5. Diff PC traces vs NGPC device traces (exact frame-for-frame gate)
$DiffPassed = 0
$DiffFailed = 0
foreach ($sc in $InputFiles) {
    $pcTrace = Join-Path $PcDir ($sc.BaseName + ".pctrace")
    $devTrace = Join-Path $DevDir ($sc.BaseName + ".devtrace")
    if (-not (Test-Path $devTrace)) {
        Write-Host "[FAIL] Missing device trace: $devTrace" -ForegroundColor Red
        $DiffFailed++
        continue
    }
    $ErrorActionPreference = "Continue"
    & python "tools\trace_diff.py" $pcTrace $devTrace
    $rc = $LASTEXITCODE
    $ErrorActionPreference = "Stop"
    if ($rc -eq 0) {
        $DiffPassed++
    } else {
        $DiffFailed++
    }
}

Write-Host "=== Device Trace Summary (NoAsmTerrain=$NoAsmTerrain): $DiffPassed passed, $DiffFailed failed ==="
if ($DiffFailed -gt 0) {
    exit 1
}
exit 0
