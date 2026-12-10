Set-Location (Split-Path $PSScriptRoot)
if (-not ('PsxMem' -as [type])) { Add-Type -Path tools\psxmem.cs }
$p = Get-Process "melonDS*" | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
$h = [PsxMem]::Open($p.Id)
$f = @([PsxMem]::Find($h, [byte[]](0x43,0x4F,0x4E,0x4D,0x4D,0x50,0x30,0x31), 0))
foreach ($a in $f) {
    $b = [PsxMem]::Read($h, $a + 8, 2048)
    $rows = for ($r = 0; $r -lt 24; $r++) {
        -join (0..31 | ForEach-Object { $v = [BitConverter]::ToUInt16($b, ($r * 32 + $_) * 2) -band 0x3FF; $c = $v + 32; if ($c -ge 32 -and $c -lt 127) { [char]$c } else { ' ' } })
    }
    if (($rows -join '').Trim().Length -gt 20) { $rows; break }
}
