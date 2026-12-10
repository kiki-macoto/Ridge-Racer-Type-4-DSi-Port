param([string] $Addr, [int] $Count = 64, [string] $Xref, [string] $Callers, [string] $Func, [int] $Overlay = 0)
$ErrorActionPreference = 'Stop'
if (-not ('Rr4Dis' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'Disasm.cs') }
$disc = Join-Path $PSScriptRoot '..\disc'
function Hex($s) { [Convert]::ToUInt32(($s -replace '^0x', ''), 16) }

if ($Overlay) {
    $bin = [IO.File]::OpenRead((Join-Path $disc 'R4.BIN'))
    $h = [byte[]]::new(8); $bin.Position = 4 + 4 * $Overlay; $null = $bin.Read($h, 0, 8)
    $s = [BitConverter]::ToInt32($h, 0) * 2048; $e = [BitConverter]::ToInt32($h, 4) * 2048
    $text = [byte[]]::new($e - $s); $bin.Position = $s; $null = $bin.Read($text, 0, $text.Length); $bin.Dispose()
    $base = Hex '801146F0'
} else {
    $exe = [IO.File]::ReadAllBytes((Join-Path $disc 'SLPS_018.00'))
    $base = [BitConverter]::ToUInt32($exe, 0x18); $size = [BitConverter]::ToUInt32($exe, 0x1C)
    $text = [byte[]]::new($size); [Array]::Copy($exe, 0x800, $text, 0, $size)
}
$end = $base + [uint32]$text.Length
function W([uint32]$a) { [BitConverter]::ToUInt32($text, [int]($a - $base)) }

$starts = @()
$tab = Join-Path $PSScriptRoot '..\ds\source\gen\table.c'
if (Test-Path $tab) {
    $pre = if ($Overlay) { "O${Overlay}_" } else { 'F_' }
    $starts = Select-String -Path $tab -Pattern "\{ 0x([0-9A-F]+)u, $pre" | ForEach-Object { Hex $_.Matches[0].Groups[1].Value } | Sort-Object
}
function FuncOf([uint32]$a) { $f = $starts | Where-Object { $_ -le $a } | Select-Object -Last 1; if ($f) { '{0:X8}' -f $f } else { '?' } }

if ($Addr) {
    $a = Hex $Addr
    for ($i = 0; $i -lt $Count -and $a -lt $end; $i++) {
        if ($i) { $a += 4 }
        $mark = if ($starts -contains $a) { '>' } else { ' ' }
        '{0}{1:X8}: {2:X8}  {3}' -f $mark, $a, (W $a), [Rr4Dis]::One($a, (W $a))
    }
}
if ($Xref) { [Rr4Dis]::Xref($text, $base, (Hex $Xref)) | ForEach-Object { '{0:X8}  in {1}' -f $_, (FuncOf $_) } }
if ($Callers) {
    $t = Hex $Callers
    for ($a = $base; $a -lt $end; $a += 4) {
        $w = W $a
        if (($w -shr 26) -eq 3 -and ((($a + 4) -band 0xF0000000) -bor (($w -band 0x3FFFFFF) -shl 2)) -eq $t) { '{0:X8}  in {1}' -f $a, (FuncOf $a) }
    }
}
if ($Func) { FuncOf (Hex $Func) }
