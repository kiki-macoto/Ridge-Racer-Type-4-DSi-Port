param([Parameter(Mandatory)][string]$Out)
Set-Location (Split-Path $PSScriptRoot)
if (-not ('PsxMem' -as [type])) { Add-Type -Path tools\psxmem.cs }
$p = Get-Process "melonDS*" | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
$h = [PsxMem]::Open($p.Id)
$exe = [IO.File]::ReadAllBytes((Resolve-Path 'ds\nitrofs\SLPS_018.00'))
$t = [BitConverter]::ToUInt32($exe, 0x18) -band 0x1FFFFF
$sig = [byte[]]$exe[0x800..(0x800 + 31)]
$base = $null
foreach ($hit in [PsxMem]::Find($h, $sig, 0)) {
    $b = $hit - $t
    $back = [PsxMem]::Read($h, $hit, 32)
    if ([BitConverter]::ToString($back) -ne [BitConverter]::ToString($sig)) { continue }
    $mode = [BitConverter]::ToUInt16([PsxMem]::Read($h, $b + 0xF4A4A, 2), 0)
    if ($mode -lt 16) { $base = $b; break }
}
if ($null -eq $base) { throw 'PS1 RAM not found' }
$buf = New-Object byte[] 0x200000
for ($o = 0; $o -lt 0x200000; $o += 0x1000) { [Array]::Copy([PsxMem]::Read($h, $base + $o, 0x1000), 0, $buf, $o, 0x1000) }
[IO.File]::WriteAllBytes($Out, $buf)
"PS1 RAM at host {0:X} (mode {1}), saved to $Out" -f $base, $mode
