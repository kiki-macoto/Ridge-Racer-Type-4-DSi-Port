param([string]$Out, [double]$Seconds = 10, [string]$Plan = '', [long]$Addr = 0x106F60, [int]$Bytes = 0x320,
      [switch]$LoadState)
$ErrorActionPreference = 'Stop'
Add-Type -Path (Join-Path $PSScriptRoot 'psxmem.cs')
& (Join-Path $PSScriptRoot 'duck_ctl.ps1') shot $env:TEMP\x.png | Out-Null
$p = Get-Process duckstation* | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
$h = [PsxMem]::Open($p.Id)

$e = [IO.File]::ReadAllBytes((Join-Path (Split-Path $PSScriptRoot) 'disc\SLPS_018.00'))
$base = ([PsxMem]::Find($h, [byte[]]$e[0x4800..0x483F], 0x14000))[0]
$vk = @{ Z = 0x5A; X = 0x58; A = 0x41; S = 0x53; Q = 0x51; W = 0x57; Enter = 0x0D; Left = 0x25; Right = 0x27; Up = 0x26; Down = 0x28; F1 = 0x70 }
function KeyEv([int]$v, [bool]$up) {
    $f = 0; if ($v -ge 0x25 -and $v -le 0x28) { $f = 1 }; if ($up) { $f = $f -bor 2 }
    [DuckCtl]::keybd_event([byte]$v, [byte][DuckCtl]::MapVirtualKey($v, 0), $f, [UIntPtr]::Zero)
}
[DuckCtl]::SetForegroundWindow($p.MainWindowHandle) | Out-Null; Start-Sleep -Milliseconds 100
if ($LoadState) { KeyEv 0x70 $false; Start-Sleep -Milliseconds 80; KeyEv 0x70 $true; Start-Sleep -Milliseconds 1500 }
$ev = @(); if ($Plan) { foreach ($x in $Plan -split ',') { $a = $x -split ':'; $ev += [pscustomobject]@{ t = [double]$a[0]; k = $vk[$a[1]]; d = [double]$a[2]; st = 0 } } }
$off = $Addr -band 0x1FFFFF; $rows = New-Object System.Collections.Generic.List[string]
$sw = [Diagnostics.Stopwatch]::StartNew(); $lastv = -1
while ($sw.Elapsed.TotalSeconds -lt $Seconds) {
    $t = $sw.Elapsed.TotalSeconds
    foreach ($x in $ev) {
        if ($x.st -eq 0 -and $t -ge $x.t) { KeyEv $x.k $false; $x.st = 1 }
        elseif ($x.st -eq 1 -and $t -ge $x.t + $x.d) { KeyEv $x.k $true; $x.st = 2 }
    }
    $v = [BitConverter]::ToUInt32([PsxMem]::Read($h, $base + 0xA6178, 4), 0)
    if (($v -shr 1) -ne $lastv) {
        $lastv = $v -shr 1
        $b = [PsxMem]::Read($h, $base + $off, $Bytes)
        $w = for ($i = 0; $i -lt $Bytes; $i += 4) { [BitConverter]::ToInt32($b, $i) }
        $rows.Add(("{0:F3},{1}," -f $t, $v) + ($w -join ','))
    }
    Start-Sleep -Milliseconds 4
}
foreach ($x in $ev) { if ($x.st -eq 1) { KeyEv $x.k $true } }
$names = foreach ($i in 0..($Bytes / 4 - 1)) { 'w{0:X3}' -f ($i * 4) }
$hdr = 't,vs,' + ($names -join ',')
Set-Content $Out (@($hdr) + $rows)
"rows $($rows.Count)"
