# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Headless Ghidra over one of the game's programs: import at the load
# address, map what a flat import lacks, seed the known entries, analyse,
# and export decompiled C, a listing and the routine list into
# build/decomp/<target> (gitignored: all of it is derived from the game).
#
#   -Target arm9   the DS game itself (ARM946E-S, v5t). The source for
#                  everything the port does. Default.
#   -Target arm7   the DS sound/IO processor's program (v4t): only to confirm
#                  it is the stock driver.
#   -Target gba    the Game Boy Advance original (v4t), a developer-side
#                  reference for single-screen behaviour. Not needed to
#                  build the port; pass its path with -GbaRom.
#
# Ghidra and a JDK 21 are not part of this repository. Defaults look for
# them beside it (..\..\ghidra\ghidra_*, ..\..\jdk\jdk-*); override with
# -Ghidra / -Jdk or the GHIDRA_HOME / JAVA_HOME environment variables.
#
#   ./tools/ghidra/import.ps1                 # import + analyse + export
#   ./tools/ghidra/import.ps1 -Export         # rerun the export on the saved project
#   ./tools/ghidra/import.ps1 -Calls 020209F8 # every call to a routine, with the
#                                             # arguments that are constants, into
#                                             # build/decomp/<target>/calls_<addr>.txt
#
param(
    [ValidateSet("arm9", "arm7", "gba")]
    [string]$Target = "arm9",
    [string]$GbaRom = "",
    [string]$Ghidra = $env:GHIDRA_HOME,
    [string]$Jdk = $env:JAVA_HOME,
    [switch]$Export,
    [string]$Calls = ""
)

$repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$work = Join-Path $repo ".."
if (-not $Ghidra) { $Ghidra = (Get-ChildItem (Join-Path $work "ghidra") -Directory -Filter "ghidra_*" | Select-Object -First 1).FullName }
if (-not $Jdk)    { $Jdk    = (Get-ChildItem (Join-Path $work "jdk")    -Directory -Filter "jdk-*"    | Select-Object -First 1).FullName }
if (-not (Test-Path (Join-Path $Ghidra "support\analyzeHeadless.bat"))) { Write-Error "Ghidra not found at '$Ghidra'"; exit 1 }
if (-not (Test-Path (Join-Path $Jdk "bin\java.exe"))) { Write-Error "JDK not found at '$Jdk'"; exit 1 }
$env:JAVA_HOME = $Jdk
$env:PATH = "$Jdk\bin;$env:PATH"

$nds     = Join-Path $repo "build\nds"
$proj    = Join-Path $repo "build\ghidra"
$decomp  = Join-Path $repo "build\decomp\$Target"
$scripts = Join-Path $repo "tools\ghidra"
$entries = Join-Path $repo "tools\${Target}_entries.txt"
New-Item -ItemType Directory -Force $proj, $decomp | Out-Null

# The program segments, from the user's ROM (SHA-1 checked by aa_rom.py).
if ($Target -ne "gba" -and -not (Test-Path (Join-Path $nds "arm9.bin"))) {
    python (Join-Path $repo "tools\aa_rom.py") --extract $nds
    if ($LASTEXITCODE -ne 0) { exit 1 }
}

$pre = @()
switch ($Target) {
    "arm9" {
        $bin = Join-Path $nds "arm9.bin"
        $base = "0x02000000"; $cpu = "ARM:LE:32:v5t"
        # What the startup code sets up and a flat import lacks: the blocks
        # it copies into ITCM and DTCM, and the BSS it clears. The BSS range
        # is the module parameters' (aa_rom.py --info).
        $info = python (Join-Path $repo "tools\aa_rom.py") --info
        $bss = ($info | Select-String 'bss (0x[0-9a-f]+)\.\.(0x[0-9a-f]+)').Matches[0]
        $mapArgs = @()
        foreach ($f in Get-ChildItem $nds -Filter "arm9_autoload_*.bin") {
            $addr = $f.BaseName -replace '^arm9_autoload_', ''
            $mapArgs += "$addr@$($f.FullName)"
        }
        $mapArgs += ("bss@" + $bss.Groups[1].Value.Substring(2) + ":" + $bss.Groups[2].Value.Substring(2))
        $pre = @("-preScript", "MapAutoload.java") + $mapArgs
    }
    "arm7" {
        $bin = Join-Path $nds "arm7.bin"
        $base = "0x02380000"; $cpu = "ARM:LE:32:v4t"
    }
    "gba" {
        if (-not $GbaRom -or -not (Test-Path -LiteralPath $GbaRom)) { Write-Error "-Target gba needs -GbaRom <path to the GBA ROM>"; exit 1 }
        # Ghidra is launched through analyzeHeadless.bat, and cmd.exe cannot
        # be talked into a path with brackets in it -- which every No-Intro
        # name has. Stage the ROM under build\ with a plain name, as the DS
        # targets already do with arm9.bin and arm7.bin.
        $gbadir = Join-Path $repo "build\gba"
        New-Item -ItemType Directory -Force -Path $gbadir | Out-Null
        $bin = Join-Path $gbadir "rom.gba"
        Copy-Item -LiteralPath (Resolve-Path -LiteralPath $GbaRom).Path -Destination $bin -Force
        $base = "0x08000000"; $cpu = "ARM:LE:32:v4t"
    }
}
if (Test-Path $entries) { $pre += @("-preScript", "SeedEntries.java", $entries) }

Push-Location $repo
try {
    $headless = Join-Path $Ghidra "support\analyzeHeadless.bat"
    $post = @("-postScript", "ExportDecomp.java", $decomp,
              "-postScript", "ExportRoutines.java", (Join-Path $decomp "routines.txt"))
    if ($Calls) {
        & $headless $proj $Target -process (Split-Path -Leaf $bin) -noanalysis -scriptPath $scripts `
            -postScript ExportCalls.java $Calls (Join-Path $decomp "calls_$Calls.txt")
    } elseif ($Export) {
        & $headless $proj $Target -process (Split-Path -Leaf $bin) -noanalysis -scriptPath $scripts @post
    } else {
        & $headless $proj $Target -import $bin -overwrite `
            -loader BinaryLoader -loader-baseAddr $base `
            -processor $cpu -scriptPath $scripts @pre @post
    }
} finally {
    Pop-Location
}
