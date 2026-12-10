param(
    [Parameter(Mandatory)] [string] $Exe,
    [string] $Base = '0',
    [string] $Out = (Join-Path $PSScriptRoot '..\analysis')
)
$ErrorActionPreference = 'Stop'
if (-not ('Rr4Exe' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'PsxExe.cs') }

$bytes = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $Exe).Path)
$r = [Rr4Exe]::Analyse($bytes, [Convert]::ToUInt32(($Base -replace '^0x', ''), 16))
$dir = Join-Path ([IO.Path]::GetFullPath($Out)) ([IO.Path]::GetFileName($Exe) -replace '[^\w.-]', '_')
New-Item -ItemType Directory -Force $dir | Out-Null
$h = { param($v) '0x{0:X8}' -f $v }

$rep = [Collections.Generic.List[string]]::new()
$rep.Add("File      : $Exe ($($bytes.Length) bytes)")
if ($r.IsExe) { $rep.Add("PS-X EXE  : pc $(& $h $r.Pc)  gp $(& $h $r.Gp)  sp $(& $h $r.Sp)") }
$rep.Add("Text      : $(& $h $r.Base) .. $(& $h ($r.Base + $r.Size)) ($($r.Size) bytes)")
$rep.Add("Functions : $($r.Funcs.Count) (jal targets + entry + BIOS stubs)")
$rep.Add('')
$rep.Add("BIOS stubs ($($r.Bios.Count)):")
$r.Bios.GetEnumerator() | Sort-Object Key | ForEach-Object { $rep.Add("  $(& $h $_.Key)  $($_.Value)") }
$rep.Add('')
$rep.Add('GTE use:')
$r.Gte.GetEnumerator() | ForEach-Object { $rep.Add(('  {0,-6} {1,6}' -f $_.Key, $_.Value)) }
$rep.Add('')
$rep.Add('Hardware register access (0x1F80xxxx):')
$r.Hw.GetEnumerator() | ForEach-Object { $rep.Add(('  {0,-10} {1,6}' -f $_.Key, $_.Value)) }
$rep.Add('')
$rep.Add('Top 25 GTE-heavy functions:')
$r.GteByFunc.GetEnumerator() | Sort-Object Value -Descending | Select-Object -First 25 |
    ForEach-Object { $rep.Add(('  {0}  {1,5} GTE ops' -f (& $h $_.Key), $_.Value)) }
$rep.Add('')
$rep.Add('Most-called functions:')
$r.Calls.GetEnumerator() | Sort-Object Value -Descending | Select-Object -First 25 |
    ForEach-Object { $rep.Add(('  {0}  {1,5} calls  {2}' -f (& $h $_.Key), $_.Value, $r.Bios[$_.Key])) }
$rep | Set-Content (Join-Path $dir 'report.txt')

$f = $r.Funcs
$rows = for ($i = 0; $i -lt $f.Count; $i++) {
    $a = $f[$i]; $next = if ($i + 1 -lt $f.Count) { $f[$i + 1] } else { $r.Base + $r.Size }
    $calls = 0; $null = $r.Calls.TryGetValue($a, [ref]$calls)
    $gte = 0; $null = $r.GteByFunc.TryGetValue($a, [ref]$gte)
    $hw = $null; $null = $r.HwByFunc.TryGetValue($a, [ref]$hw)
    [pscustomobject]@{
        addr = & $h $a; size = $next - $a; calls = $calls; gte = $gte
        hw = if ($hw) { $hw -join ' ' } else { '' }; bios = $r.Bios[$a]
    }
}
$rows | Export-Csv (Join-Path $dir 'functions.csv') -NoTypeInformation
$r.Strings | ForEach-Object { '{0}  {1}' -f (& $h $_.Key), $_.Value } | Set-Content (Join-Path $dir 'strings.txt')

$rep | Select-Object -First 60 | Write-Host
Write-Host "`nWritten: $dir" -ForegroundColor Green
