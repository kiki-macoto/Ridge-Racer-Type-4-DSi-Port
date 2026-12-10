param(
    [string] $Disc = (Join-Path $PSScriptRoot '..\disc'),
    [int] $PerFile = 150,
    [switch] $NativeCheck
)
$ErrorActionPreference = 'Stop'
if (-not ('Rr4Recomp' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'Recomp.cs') }
$root = Split-Path $PSScriptRoot
$gen = Join-Path $root 'ds\source\gen'

$extra = @{ 'EXE' = @() }
$ef = Join-Path $PSScriptRoot 'extra_starts.txt'
if (Test-Path $ef) {
    foreach ($line in Get-Content $ef) {
        if ($line -notmatch '^\s*(?:(\d+):)?(?:0x)?([0-9A-Fa-f]{8})') { continue }
        $key = if ($Matches[1]) { "OVL$($Matches[1])" } else { 'EXE' }
        if (-not $extra[$key]) { $extra[$key] = @() }
        $extra[$key] += [Convert]::ToUInt32($Matches[2], 16)
    }
}

$exeBytes = [IO.File]::ReadAllBytes((Join-Path $Disc 'SLPS_018.00'))
$exe = [RrModule]::new()
$exe.Name = 'EXE'; $exe.Prefix = 'F_'
$exe.Entry = [BitConverter]::ToUInt32($exeBytes, 0x10)
$exe.Base = [BitConverter]::ToUInt32($exeBytes, 0x18)
$size = [BitConverter]::ToUInt32($exeBytes, 0x1C)
$exe.Text = [byte[]]::new($size); [Array]::Copy($exeBytes, 0x800, $exe.Text, 0, $size)

$pf = Join-Path $PSScriptRoot 'patches.txt'
if (Test-Path $pf) {
    foreach ($line in Get-Content $pf) {
        if ($line -notmatch '^\s*([0-9A-Fa-f]{8})\s+([0-9A-Fa-f]{8})\s+([0-9A-Fa-f]{8})') { continue }
        $a = [Convert]::ToUInt32($Matches[1], 16); $old = [Convert]::ToUInt32($Matches[2], 16); $new = [Convert]::ToUInt32($Matches[3], 16)
        $o = [int]($a - $exe.Base)
        $cur = [BitConverter]::ToUInt32($exe.Text, $o)
        if ($cur -ne $old) { throw ("patch {0:X8}: found {1:X8}, expected {2:X8}" -f $a, $cur, $old) }
        [BitConverter]::GetBytes($new).CopyTo($exe.Text, $o)
        Write-Host ("patch {0:X8}: {1:X8} -> {2:X8}" -f $a, $old, $new)
    }
}

$bin = [IO.File]::OpenRead((Join-Path $Disc 'R4.BIN'))
$hdr = [byte[]]::new(4 * 971); $null = $bin.Read($hdr, 0, $hdr.Length)
$mods = [Collections.Generic.List[RrModule]]::new()
$mods.Add($exe)
foreach ($i in 659, 660, 661, 662, 663, 665, 666, 667, 668) {
    $s = [BitConverter]::ToInt32($hdr, 4 + 4 * $i) * 2048; $e = [BitConverter]::ToInt32($hdr, 8 + 4 * $i) * 2048
    $m = [RrModule]::new()
    $m.Name = "OVL$i"; $m.Prefix = "O${i}_"; $m.Overlay = $true; $m.Base = [Convert]::ToUInt32('801146F0', 16)
    $m.Text = [byte[]]::new($e - $s); $bin.Position = $s; $null = $bin.Read($m.Text, 0, $m.Text.Length)
    $mods.Add($m)
}
$bin.Dispose()

foreach ($m in $mods) {

    if ($m.Overlay) {
        $m.Entry = 0
        [Rr4Recomp]::SeedFromJals($m, $m); [Rr4Recomp]::SeedFromJals($m, $exe); [Rr4Recomp]::SeedFromPointers($m, $exe)

        $w1 = [BitConverter]::ToUInt32($m.Text, 4)
        if ($w1 -ge $m.Base -and $w1 -lt $m.Base + $m.Text.Length) {
            for ($o = 4; $o -lt 64; $o += 4) {
                $v = [BitConverter]::ToUInt32($m.Text, $o)
                if ($v -ge $m.Base -and $v -lt $m.Base + $m.Text.Length) { $null = $m.Starts.Add($v) }
            }
        }
    }
    [Rr4Recomp]::Discover($m, [uint32[]]@($extra[$m.Name]))
}

foreach ($m in $mods) { if ($m.Overlay) { [Rr4Recomp]::SeedFromJals($exe, $m) } }
[Rr4Recomp]::Discover($exe, [uint32[]]@($extra['EXE']))

[Rr4Recomp]::Hooks.Clear()
[Rr4Recomp]::HookKeep.Clear()
Get-Content (Join-Path $PSScriptRoot 'hooks.txt') | Where-Object { $_ -match '^\s*(?:(\d+):)?([0-9A-Fa-f]{8})\s+(\w+)(\s+keep\b)?' } | ForEach-Object {
    $name = if ($Matches[1]) { "OVL$($Matches[1])" } else { 'EXE' }
    $a = [Convert]::ToUInt32($Matches[2], 16)
    [Rr4Recomp]::Hooks["${name}:$($Matches[2].ToUpper())"] = $Matches[3]
    if ($Matches[4]) { $null = [Rr4Recomp]::HookKeep.Add("${name}:$($Matches[2].ToUpper())") }
    $null = ($mods | Where-Object Name -eq $name | Select-Object -First 1).Starts.Add($a)
}
[Rr4Recomp]::Hot.Clear(); [Rr4Recomp]::HotArm.Clear(); [Rr4Recomp]::HotNative.Clear(); [Rr4Recomp]::HotMram.Clear(); [Rr4Recomp]::HotNw.Clear()
$hotFile = Join-Path $PSScriptRoot 'hot.txt'
if (Test-Path $hotFile) {
    Get-Content $hotFile | Where-Object { $_ -match '^\s*([0-9A-Fa-f]{8})((?:\s+(?:arm|native|mram|nw)\b)*)' } | ForEach-Object {
        $a = [Convert]::ToUInt32($Matches[1], 16)
        $null = [Rr4Recomp]::Hot.Add($a)
        $fl = $Matches[2]
        if ($fl -match '\barm\b') { $null = [Rr4Recomp]::HotArm.Add($a) }
        if ($fl -match '\bnative\b') { $null = [Rr4Recomp]::HotNative.Add($a) }
        if ($fl -match '\bmram\b') { $null = [Rr4Recomp]::HotMram.Add($a) }
        if ($fl -match '\bnw\b') { $null = [Rr4Recomp]::HotNw.Add($a) }
    }
}
[Rr4Recomp]::NativeCheck = [bool]$NativeCheck
[Rr4Recomp]::Timed.Clear()
$timedFile = Join-Path $PSScriptRoot 'timed.txt'
if (Test-Path $timedFile) {
    Get-Content $timedFile | Where-Object { $_ -match '^\s*([0-9A-Fa-f]{8})' } | ForEach-Object { [Rr4Recomp]::Timed.Add([Convert]::ToUInt32($Matches[1], 16)) }
}
$rep = [Rr4Recomp]::Generate($mods, $gen, $PerFile)

$files = Get-Content (Join-Path $Disc '_files.txt') | Where-Object { $_ -match '^(\S+)\s+lba\s+(\d+)\s+([\d,]+) B(.*)$' } | ForEach-Object {
    '    {{ "{0}", {1}, {2}u, {3} }},' -f $Matches[1], $Matches[2], ($Matches[3] -replace ',', ''), $(if ($Matches[4] -match 'form2') { 1 } else { 0 })
}
@('// Generated by tools/recompile.ps1 from disc/_files.txt. Do not edit.',
  '#include "../rt/cd.h"', 'const cd_file cd_files[] = {') + $files + @('};', "const int cd_file_count = $(@($files).Count);") |
    Set-Content (Join-Path $gen 'disc_files.c')
$rep | Set-Content (Join-Path $root 'analysis\recomp_report.txt')
Write-Host $rep

New-Item -ItemType Directory -Force (Join-Path $root 'ds\nitrofs') | Out-Null
Copy-Item (Join-Path $Disc 'SLPS_018.00') (Join-Path $root 'ds\nitrofs\SLPS_018.00') -Force

$dst = Join-Path $root 'ds\nitrofs\R4.BIN'
if (-not (Test-Path $dst) -or (Get-Item $dst).Length -ne (Get-Item (Join-Path $Disc 'R4.BIN')).Length) { Copy-Item (Join-Path $Disc 'R4.BIN') $dst -Force }
$files = Get-ChildItem $gen -Filter *.c
Write-Host ("Wrote {0} files, {1:N1} MB of C to {2}" -f $files.Count, (($files | Measure-Object Length -Sum).Sum / 1MB), $gen) -ForegroundColor Green
