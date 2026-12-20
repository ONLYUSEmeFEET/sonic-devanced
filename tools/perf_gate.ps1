param(
    [string]$OutDir = "build\perf_gate",
    [string]$Tag = "baseline"
)

$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $RepoRoot

$RomPath = (Resolve-Path "build\sonic_devanced.ngc").Path
$EmuPath = (Resolve-Path "reference\ngpc\emulators\NgpCraftEmulator\NgpCraftEmulator.exe").Path
$TargetDir = Join-Path $RepoRoot (Join-Path $OutDir $Tag)
New-Item -ItemType Directory -Force -Path $TargetDir | Out-Null

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class PerfGateWin {
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdcBlt, uint nFlags);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int X, int Y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint dwFlags, int dx, int dy, uint dwData, UIntPtr dwExtraInfo);
    [DllImport("user32.dll")] public static extern void keybd_event(byte bVk, byte bScan, uint dwFlags, UIntPtr dwExtraInfo);
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
}
"@

function TapKey([byte]$vk, [byte]$sc) {
    $ext = if ($vk -ge 0x25 -and $vk -le 0x28) { 1 } else { 0 }
    [PerfGateWin]::keybd_event($vk, $sc, $ext, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds 120
    [PerfGateWin]::keybd_event($vk, $sc, ($ext -bor 2), [UIntPtr]::Zero)
    Start-Sleep -Milliseconds 150
}

function CaptureWin([IntPtr]$h, [string]$outPath) {
    $r = New-Object PerfGateWin+RECT
    [PerfGateWin]::GetWindowRect($h, [ref]$r) | Out-Null
    $b = New-Object System.Drawing.Bitmap(($r.Right - $r.Left), ($r.Bottom - $r.Top))
    $g = [System.Drawing.Graphics]::FromImage($b)
    $dc = $g.GetHdc()
    [PerfGateWin]::PrintWindow($h, $dc, 2) | Out-Null
    $g.ReleaseHdc($dc)
    $b.Save($outPath, [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose()
    $b.Dispose()
    Write-Host "[perf_gate] Saved $outPath"
}

function StartEmu([string]$emu, [string]$rom) {
    Get-Process -Name "NgpCraftEmulator" -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep -Milliseconds 1000
    Start-Process -FilePath $emu -ArgumentList "`"$rom`"" | Out-Null
    $h = [IntPtr]::Zero
    for ($t = 0; $t -lt 40; $t++) {
        Start-Sleep -Milliseconds 500
        $c = Get-Process -Name "NgpCraftEmulator" -ErrorAction SilentlyContinue |
            Where-Object { $_.MainWindowHandle -ne [IntPtr]::Zero } |
            Select-Object -First 1
        if ($c) { $h = $c.MainWindowHandle; break }
    }
    if ($h -ne [IntPtr]::Zero) {
        Start-Sleep -Seconds 3
        [PerfGateWin]::SetForegroundWindow($h) | Out-Null
        $r = New-Object PerfGateWin+RECT
        [PerfGateWin]::GetWindowRect($h, [ref]$r) | Out-Null
        [PerfGateWin]::SetCursorPos(($r.Left + $r.Right) / 2, ($r.Top + $r.Bottom) / 2) | Out-Null
        [PerfGateWin]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
        [PerfGateWin]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 350
    }
    return $h
}

# Toggle PERF HUD via Pause menu (OPTION=Enter 0x0D, Down x3, B=C 0x43, OPTION=Enter)
function EnablePerfHud() {
    TapKey 0x0D 0x1C
    TapKey 0x28 0x50
    TapKey 0x28 0x50
    TapKey 0x28 0x50
    TapKey 0x43 0x2E
    TapKey 0x0D 0x1C
    Start-Sleep -Milliseconds 250
}

$Scenes = @(
    @{ Name = "nghz1"; Nav = @(); RunEarlyMs = 2000; RunSteadyMs = 4000 },
    @{ Name = "imz1";  Nav = @(@(0x25, 0x4B)); RunEarlyMs = 2000; RunSteadyMs = 4000 }
)

foreach ($sc in $Scenes) {
    $h = StartEmu $EmuPath $RomPath
    if ($h -eq [IntPtr]::Zero) {
        Write-Error "Failed to launch NgpCraftEmulator for scene $($sc.Name)"
        exit 1
    }
    foreach ($k in $sc.Nav) {
        TapKey ([byte]$k[0]) ([byte]$k[1])
    }
    # Start Act 1 (B = C key)
    TapKey 0x43 0x2E
    Start-Sleep -Milliseconds 1200
    EnablePerfHud
    [PerfGateWin]::SetForegroundWindow($h) | Out-Null
    [PerfGateWin]::keybd_event(0x27, 0x4D, 1, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds $sc.RunEarlyMs
    CaptureWin $h (Join-Path $TargetDir "$($sc.Name)_early.png")
    Start-Sleep -Milliseconds $sc.RunSteadyMs
    CaptureWin $h (Join-Path $TargetDir "$($sc.Name)_steady.png")
    [PerfGateWin]::keybd_event(0x27, 0x4D, 3, [UIntPtr]::Zero)
}

Get-Process -Name "NgpCraftEmulator" -ErrorAction SilentlyContinue | Stop-Process -Force
Write-Host "[perf_gate] Completed capture set '$Tag' in $TargetDir"
exit 0
