# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Launch LoopyMSE with a ROM, optionally drive it with the keyboard, and
# screenshot the emulator window. Useful for checking rendering changes
# without having to flash a cart. The shots are the window drawing itself
# (PrintWindow), so it may sit behind other windows; only keystrokes take
# the focus.
#
# LoopyMSE and the Casio Loopy BIOS are not part of this repository. Point
# -LoopyMSEPath at your own copy, or set the LOOPYMSE_PATH environment
# variable. The folder is expected to contain LoopyMSE.exe, its SDL DLLs, a
# loopymse.ini naming the BIOS files, and the BIOS images themselves
# (bios.bin + soundbios.bin).
#
# Usage:
#   ./scripts/capture.ps1 -Rom ..\LoopyAttorney.bin -Out title.png
#   ./scripts/capture.ps1 -Rom ..\LoopyAttorney.bin -Keys "ENTER,ENTER,W:3000,LEFT:900" -Shots 3
#
# The shots land in build/screenshots/ unless -Out carries a directory.
#
# Keys are comma separated, from: ENTER UP DOWN LEFT RIGHT Z X C V Q W
# (per the [keyboard-map] in the emulator's loopymse.ini: Enter=Start, Z=A,
# X=B, C=C, V=D, Q=L1, W=R1). Those letters belong to that file, not to this
# script: rebind a pad button there and the $vk table below has to follow, or
# the old letter is still accepted here and then does nothing in the
# emulator.
# Append ":milliseconds" to hold a key longer, e.g. "RIGHT:2000".

param(
    [Parameter(Mandatory = $true)]
    [string]$Rom,
    [string]$LoopyMSEPath = $env:LOOPYMSE_PATH,
    [int]$WaitSeconds = 8,
    [string]$Out = "shot.png",
    [string]$Keys = "",
    # Extra arguments for the emulator (the mouse fork's --autodrive).
    [string]$EmuArgs = "",
    # Take a burst of frames instead of one, so motion is visible. Files are
    # named <Out-basename>_1.png, _2.png, ...
    [int]$Shots = 1,
    [int]$ShotIntervalMs = 700,
    # A key to hold *down across the screenshots* and release afterwards.
    # -Keys runs to completion before any shot is taken, so it cannot capture
    # anything that only exists while a button is held -- a directional sprite,
    # for instance, or the fact that holding fire stops the player moving.
    [string]$HoldKey = "",
    # Let the emulator write the shots itself (its F10: the raw video buffer
    # to a loopymse_*.png beside the ROM, moved to -Out). Works with the
    # desktop session disconnected, where CopyFromScreen has no screen.
    [switch]$EmuShot,
    # Post the key messages to the emulator's window (WM_KEYDOWN / WM_KEYUP
    # with the scan code SDL reads) instead of injecting them into the
    # system input queue, which a disconnected desktop session drops.
    [switch]$PostKeys,
    # Shoot the raw VDP raster instead of the window as the user sees it.
    #
    # The default emulator settings are for looking, not for measuring: with
    # correct_aspect_ratio the horizontal scale is 4.57x against a vertical 4x,
    # antialias blends the seams, and crop_overscan shows only the 256x224
    # window of the 280x240 raster starting at (12, 8). Coordinates read off
    # such a shot are wrong by (12, 8) and drift by ~20px across the screen.
    #
    # -Native runs the emulator with those three off at int_scale = -NativeScale
    # and grabs the *client* rect (no title bar, no invisible Win11 border), so
    # at the default scale of 1 the PNG is the 280x240 raster pixel for pixel.
    # The port's 256x224 framebuffer is centred in that raster, so its pixel
    # (x, y) is PNG (x + 12, y + 8) -- measured twice against SNES captures,
    # once for the ceiling art and once for the ROUND card.
    # loopymse.ini is restored afterwards.
    [switch]$Native,
    [int]$NativeScale = 1,
    # Milliseconds to settle after -Keys before the first shot (default 2 s;
    # shorter to catch an effect the last key starts).
    [int]$SettleMs = 2000
)

Add-Type -AssemblyName System.Drawing

$sig = @'
[DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT lpRect);
[DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hWnd, out RECT lpRect);
[DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr hWnd, ref POINT lpPoint);
[DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr after, int x, int y, int cx, int cy, uint flags);
[DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
[DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdcBlt, uint nFlags);
[DllImport("user32.dll")] public static extern bool IsIconic(IntPtr hWnd);
[DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int nCmdShow);
[DllImport("user32.dll")] public static extern void keybd_event(byte bVk, byte bScan, uint dwFlags, UIntPtr dwExtraInfo);
[DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hWnd, uint msg, UIntPtr wParam, IntPtr lParam);
[DllImport("user32.dll")] public static extern uint MapVirtualKey(uint uCode, uint uMapType);
[StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
[StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
'@
if (-not ("Win32Cap" -as [type])) {
    Add-Type -MemberDefinition $sig -Name Win32Cap -Namespace ""
}

# Resolve the ROM before changing directory, so relative paths work.
$romFull = (Resolve-Path -LiteralPath $Rom -ErrorAction Stop).Path

if (-not $LoopyMSEPath) { $LoopyMSEPath = Join-Path $PSScriptRoot "..\..\emu" }
if (-not (Test-Path (Join-Path $LoopyMSEPath "LoopyMSE.exe"))) {
    Write-Error "LoopyMSE.exe not found in '$LoopyMSEPath'. Pass -LoopyMSEPath or set LOOPYMSE_PATH."
    exit 1
}

# A bare file name lands in build/screenshots/ (created on demand); a name
# with a directory part is taken relative to the caller's directory, an
# absolute one as given. No extension means .png.
if ([System.IO.Path]::GetExtension($Out) -eq "") { $Out = "$Out.png" }
$outDir = (Get-Location).Path
if (-not [System.IO.Path]::IsPathRooted($Out) -and (Split-Path -Parent $Out) -eq "") {
    $outDir = Join-Path (Split-Path -Parent $PSScriptRoot) "build\screenshots"
    New-Item -ItemType Directory -Force $outDir | Out-Null
}
Set-Location $LoopyMSEPath

# -Native: swap in measuring settings for the run, restore them afterwards.
$iniPath = Join-Path $LoopyMSEPath "loopymse.ini"
$iniSaved = $null
if ($Native) {
    $iniSaved = Get-Content $iniPath -Raw
    ($iniSaved `
        -replace '(?m)^correct_aspect_ratio\s*=.*$', 'correct_aspect_ratio=false' `
        -replace '(?m)^antialias\s*=.*$', 'antialias=false' `
        -replace '(?m)^crop_overscan\s*=.*$', 'crop_overscan=false' `
        -replace '(?m)^int_scale\s*=.*$', "int_scale=$NativeScale") |
        Set-Content $iniPath -NoNewline
}

try {

$p = Start-Process -FilePath .\LoopyMSE.exe `
    -ArgumentList "`"$romFull`" $EmuArgs" `
    -RedirectStandardOutput cap_out.txt -RedirectStandardError cap_err.txt `
    -PassThru -NoNewWindow

Start-Sleep -Seconds 3
try { $p.WaitForInputIdle(3000) | Out-Null } catch {}

# Give the ROM time to boot and draw.
Start-Sleep -Seconds $WaitSeconds

if ($p.HasExited) {
    Write-Output "EMULATOR EXITED EARLY code=$($p.ExitCode)"
    Get-Content cap_err.txt -ErrorAction SilentlyContinue | Select-Object -First 10
    Set-Location $outDir
    exit 1
}

$p.Refresh()
$h = $p.MainWindowHandle
if ($h -eq [IntPtr]::Zero) {
    Write-Output "NO WINDOW HANDLE"
    $p.Kill(); Set-Location $outDir; exit 1
}

# Focus only for keys that need it: keybd_event goes to whatever has
# focus. A run with no keys (or with -PostKeys) leaves the desktop alone.
if (($Keys -or $HoldKey -or $EmuShot) -and -not $PostKeys) {
    Write-Output "sending keystrokes: the emulator takes focus for them"
    [Win32Cap]::SetForegroundWindow($h) | Out-Null
    Start-Sleep -Milliseconds 700
}

# SDL reads the keyboard from the low-level input queue, which SendKeys does
# not reach reliably, so synthesise real key events with keybd_event. The game
# samples the pad once per field, so hold each key long enough to be seen.
$vk = @{
    'ENTER' = 0x0D; 'UP' = 0x26; 'DOWN' = 0x28; 'LEFT' = 0x25; 'RIGHT' = 0x27
    'Z' = 0x5A; 'X' = 0x58; 'C' = 0x43; 'V' = 0x56; 'Q' = 0x51; 'W' = 0x57
}
$KEYEVENTF_KEYUP = 0x2
$KEYEVENTF_EXTENDEDKEY = 0x1

# One key transition, by either route. $sys: F10 and Alt combinations
# arrive as WM_SYSKEYDOWN / WM_SYSKEYUP.
function Key-Down([int]$code, [bool]$sys = $false) {
    $scan = [Win32Cap]::MapVirtualKey([uint32]$code, 0)
    $isExt = $code -in 0x25, 0x26, 0x27, 0x28
    if ($PostKeys) {
        $lp = [int64](1 -bor ($scan -shl 16))
        if ($isExt) { $lp = $lp -bor (1 -shl 24) }
        $msg = if ($sys) { 0x104 } else { 0x100 }
        [Win32Cap]::PostMessage($script:h, [uint32]$msg, [UIntPtr]$code, [IntPtr]$lp) | Out-Null
    } else {
        $ext = 0
        if ($isExt) { $ext = $KEYEVENTF_EXTENDEDKEY }
        [Win32Cap]::keybd_event([byte]$code, [byte]$scan, [uint32]$ext, [UIntPtr]::Zero)
    }
}
function Key-Up([int]$code, [bool]$sys = $false) {
    $scan = [Win32Cap]::MapVirtualKey([uint32]$code, 0)
    $isExt = $code -in 0x25, 0x26, 0x27, 0x28
    if ($PostKeys) {
        $lp = [int64](1 -bor ($scan -shl 16) -bor 0xC0000000)
        if ($isExt) { $lp = $lp -bor (1 -shl 24) }
        $msg = if ($sys) { 0x105 } else { 0x101 }
        [Win32Cap]::PostMessage($script:h, [uint32]$msg, [UIntPtr]$code, [IntPtr]$lp) | Out-Null
    } else {
        $ext = $KEYEVENTF_KEYUP
        if ($isExt) { $ext = $ext -bor $KEYEVENTF_EXTENDEDKEY }
        [Win32Cap]::keybd_event([byte]$code, [byte]$scan, [uint32]$ext, [UIntPtr]::Zero)
    }
}

function Send-Key([int]$code, [int]$holdMs) {
    Key-Down $code
    Start-Sleep -Milliseconds $holdMs
    Key-Up $code
    Start-Sleep -Milliseconds 250
}

$script:comboHeld = @()
if ($Keys -ne "") {
    foreach ($k in $Keys.Split(',')) {
        $name = $k.Trim().ToUpper()
        $hold = 200
        if ($name -match '^(.*):(\d+)$') { $name = $Matches[1]; $hold = [int]$Matches[2] }
        # "A+B:ms": A pressed, 300 ms later B too, both held ms, released
        # together (a drag with a button held: Beijing's slides). "A+B+:ms"
        # keeps both down through the shots (released after the last).
        if ($name -match '^([A-Z]+)\+([A-Z]+)(\+?)$' -and $vk.ContainsKey($Matches[1]) -and $vk.ContainsKey($Matches[2])) {
            $a = $vk[$Matches[1]]; $b = $vk[$Matches[2]]; $keep = $Matches[3] -eq '+'
            Key-Down $a
            Start-Sleep -Milliseconds 300
            Key-Down $b
            Start-Sleep -Milliseconds $hold
            if ($keep) {
                $script:comboHeld += @($b, $a)
            } else {
                Key-Up $b
                Key-Up $a
                Start-Sleep -Milliseconds 250
            }
            continue
        }
        if ($vk.ContainsKey($name)) {
            Send-Key $vk[$name] $hold
        } else {
            Write-Output "unknown key: $name"
        }
    }
    # Settle before shooting. Kept short when a key is being held for the
    # capture: the game is running the whole time and the player is mortal,
    # so every idle second is a chance to die and end up back on the title --
    # which is what a "the input did not register" capture usually really is.
    if ($HoldKey -ne "") { Start-Sleep -Milliseconds 300 }
    else { Start-Sleep -Milliseconds $SettleMs }
}

# Press and keep pressed. Released after the last shot.
$holdCode = 0
if ($HoldKey -ne "") {
    $hk = $HoldKey.Trim().ToUpper()
    if ($vk.ContainsKey($hk)) {
        $holdCode = $vk[$hk]
        $hscan = [Win32Cap]::MapVirtualKey([uint32]$holdCode, 0)
        $hext = 0
        if ($holdCode -in 0x25, 0x26, 0x27, 0x28) { $hext = $KEYEVENTF_EXTENDEDKEY }
        Key-Down $holdCode
        # The pad is sampled once a field, so give it a few fields to register
        # and for the game to redraw at the new facing.
        Start-Sleep -Milliseconds 500
    } else {
        Write-Output "unknown hold key: $hk"
    }
}

# A minimized window draws nothing (and measures 160 x 28 at -32000):
# restore it without activating it (SW_SHOWNOACTIVATE) and send it to the
# bottom of the stack (HWND_BOTTOM; SWP_NOMOVE | SWP_NOSIZE |
# SWP_NOACTIVATE), behind whatever the user is working in.
if ([Win32Cap]::IsIconic($h)) {
    Write-Output "the emulator's window was minimized: restored behind the other windows"
    [Win32Cap]::ShowWindow($h, 4) | Out-Null
    [Win32Cap]::SetWindowPos($h, [IntPtr]1, 0, 0, 0, 0, 0x13) | Out-Null
    Start-Sleep -Milliseconds 500
}

$r = New-Object Win32Cap+RECT
[Win32Cap]::GetWindowRect($h, [ref]$r) | Out-Null
$w = $r.Right - $r.Left
$ht = $r.Bottom - $r.Top
Write-Output "window ${w}x${ht} at $($r.Left),$($r.Top)"

if ($Native) {
    # Client rect, converted to screen coordinates: the raster and nothing else.
    $c = New-Object Win32Cap+RECT
    [Win32Cap]::GetClientRect($h, [ref]$c) | Out-Null
    $o = New-Object Win32Cap+POINT
    [Win32Cap]::ClientToScreen($h, [ref]$o) | Out-Null
    $r.Left = $o.X; $r.Top = $o.Y
    $w = $c.Right - $c.Left
    $ht = $c.Bottom - $c.Top
    Write-Output "client ${w}x${ht} at $($r.Left),$($r.Top) (raster $($w / $NativeScale)x$($ht / $NativeScale) at ${NativeScale}x)"
}

# The shots ask the window to draw itself (PrintWindow with
# PW_RENDERFULLCONTENT), which ignores whatever is in front of it, so the
# desktop stays the user's. Client area only with -Native (PW_CLIENTONLY),
# the whole window otherwise, as the screen copy took them.
$pwFlags = if ($Native) { 3 } else { 2 }

# Distinct colours in a coarse sample: a draw that failed comes back flat.
function Get-Variety($bitmap) {
    $seen = @{}
    for ($y = 0; $y -lt $bitmap.Height; $y += 8) {
        for ($x = 0; $x -lt $bitmap.Width; $x += 8) {
            $seen[$bitmap.GetPixel($x, $y).ToArgb()] = $true
        }
    }
    return $seen.Count
}

function Shoot-Window([int]$bw, [int]$bh, [uint32]$flags) {
    $bmp = New-Object System.Drawing.Bitmap $bw, $bh
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $hdc = $g.GetHdc()
    $ok = [Win32Cap]::PrintWindow($h, $hdc, $flags)
    $g.ReleaseHdc($hdc)
    $g.Dispose()
    if (-not $ok) { $bmp.Dispose(); return $null }
    return $bmp
}

# A renderer that does not answer PrintWindow gives a blank bitmap. The
# test draw takes the whole window, title bar and all, so a game screen
# that is black (a fade) still shows colours; a flat one means the draw
# failed. The screen copy is not the fallback: it would shoot whatever
# the user has in front. Stop instead, and say so.
if (-not $EmuShot) {
    $wr = New-Object Win32Cap+RECT
    [Win32Cap]::GetWindowRect($h, [ref]$wr) | Out-Null
    $probe = Shoot-Window ($wr.Right - $wr.Left) ($wr.Bottom - $wr.Top) 2
    $flat = $probe -eq $null -or (Get-Variety $probe) -le 2
    if ($probe -ne $null) { $probe.Dispose() }
    if ($flat) {
        Write-Output "PrintWindow gave nothing for the emulator's window: no shots taken (a screen copy would photograph whatever is in front of it)"
        foreach ($code in $script:comboHeld) { Key-Up $code }
        if ($holdCode -ne 0) { Key-Up $holdCode }
        $p.Kill()
        exit 1
    }
}
if ($EmuShot) {
    # The emulator's own F10 shot is a keystroke, so it needs the focus.
    [Win32Cap]::SetWindowPos($h, [IntPtr](-1), 0, 0, 0, 0, 0x3) | Out-Null
    [Win32Cap]::SetForegroundWindow($h) | Out-Null
    Start-Sleep -Milliseconds 400
}

$base = [System.IO.Path]::GetFileNameWithoutExtension($Out)
$ext = [System.IO.Path]::GetExtension($Out)

$romDir = Split-Path -Parent $romFull
# The shots go beside -Out (which may be absolute), numbered when several.
$outBaseDir = $outDir
if ([System.IO.Path]::IsPathRooted($Out)) { $outBaseDir = Split-Path -Parent $Out }
elseif ((Split-Path -Parent $Out) -ne "") { $outBaseDir = Join-Path $outDir (Split-Path -Parent $Out) }
for ($s = 1; $s -le $Shots; $s++) {
    $name = if ($Shots -eq 1) { [System.IO.Path]::GetFileName($Out) } else { "${base}_${s}${ext}" }
    $outDir = $outBaseDir
    if ($EmuShot) {
        $before = Get-Date
        Key-Down 0x79 $true
        Start-Sleep -Milliseconds 60
        Key-Up 0x79 $true
        $got = $null
        for ($t = 0; $t -lt 20 -and $got -eq $null; $t++) {
            Start-Sleep -Milliseconds 100
            $got = Get-ChildItem -Path $romDir -Filter "loopymse_*.png" -ErrorAction SilentlyContinue |
                Where-Object { $_.LastWriteTime -ge $before.AddSeconds(-1) } |
                Sort-Object LastWriteTime -Descending | Select-Object -First 1
        }
        if ($got -eq $null) { Write-Output "NO EMULATOR SHOT (F10 not seen)"; continue }
        Move-Item -Force $got.FullName (Join-Path $outDir $name)
    } else {
        $bmp = Shoot-Window $w $ht $pwFlags
        if ($bmp -eq $null) {
            # Not the screen copy instead: it would shoot what is in front.
            Write-Output "NO SHOT for ${name} (PrintWindow failed)"
            if ($s -lt $Shots) { Start-Sleep -Milliseconds $ShotIntervalMs }
            continue
        }
        $bmp.Save((Join-Path $outDir $name), [System.Drawing.Imaging.ImageFormat]::Png)
        $bmp.Dispose()
    }
    Write-Output "saved $name"

    if ($s -lt $Shots) { Start-Sleep -Milliseconds $ShotIntervalMs }
}

foreach ($code in $script:comboHeld) { Key-Up $code }
if ($holdCode -ne 0) {
    Key-Up $holdCode
}

$p.Kill()

} finally {
    # An error part-way must not leave the emulator running.
    if ($p -and -not $p.HasExited) { $p.Kill() }
    if ($iniSaved -ne $null) { Set-Content $iniPath $iniSaved -NoNewline }
    Set-Location $outDir
}
