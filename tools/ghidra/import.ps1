# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Headless Ghidra over A00.BIN: import at the load address as SH-2, seed
# the entries the tracer knows, analyse, and export decompiled C plus a
# listing into build/decomp (gitignored).
#
# Ghidra and a JDK 21 are not part of this repository. Defaults look for
# them beside it (..\..\ghidra\ghidra_*, ..\..\jdk\jdk-*); override with
# -Ghidra / -Jdk or the GHIDRA_HOME / JAVA_HOME environment variables.
#
#   ./tools/ghidra/import.ps1            # first run: import + analyse + export
#   ./tools/ghidra/import.ps1 -Export    # rerun the export on the saved project
#
param(
    [string]$Ghidra = $env:GHIDRA_HOME,
    [string]$Jdk = $env:JAVA_HOME,
    [switch]$Export
)

$repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$work = Join-Path $repo ".."
if (-not $Ghidra) { $Ghidra = (Get-ChildItem (Join-Path $work "ghidra") -Directory -Filter "ghidra_*" | Select-Object -First 1).FullName }
if (-not $Jdk)    { $Jdk    = (Get-ChildItem (Join-Path $work "jdk")    -Directory -Filter "jdk-*"    | Select-Object -First 1).FullName }
if (-not (Test-Path (Join-Path $Ghidra "support\analyzeHeadless.bat"))) { Write-Error "Ghidra not found at '$Ghidra'"; exit 1 }
if (-not (Test-Path (Join-Path $Jdk "bin\java.exe"))) { Write-Error "JDK not found at '$Jdk'"; exit 1 }
$env:JAVA_HOME = $Jdk
$env:PATH = "$Jdk\bin;$env:PATH"

$bin = Join-Path $repo "build\disc\A00.BIN"
if (-not (Test-Path $bin)) {
    python (Join-Path $repo "tools\saturn_disc.py") --extract (Join-Path $repo "build\disc") A00.BIN | Out-Null
}
$proj = Join-Path $repo "build\ghidra"
New-Item -ItemType Directory -Force $proj | Out-Null
$decomp = Join-Path $repo "build\decomp"
$scripts = Join-Path $repo "tools\ghidra"
$entries = Join-Path $repo "tools\sh2_entries.txt"

Push-Location $repo
try {
    $headless = Join-Path $Ghidra "support\analyzeHeadless.bat"
    if ($Export) {
        & $headless $proj shanghai -process A00.BIN -noanalysis -scriptPath $scripts `
            -postScript ExportDecomp.java $decomp
    } else {
        & $headless $proj shanghai -import $bin -overwrite `
            -loader BinaryLoader -loader-baseAddr 0x06010000 `
            -processor "SuperH:BE:32:SH-2" -scriptPath $scripts `
            -preScript SeedEntries.java $entries `
            -postScript ExportDecomp.java $decomp
    }
} finally {
    Pop-Location
}
