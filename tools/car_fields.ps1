param([string]$Csv, [int]$Step = 3)
$rows = Import-Csv $Csv
$n = $rows.Count
$X = $rows | ForEach-Object { [double][int]$_.w028 }; $Z = $rows | ForEach-Object { [double][int]$_.w030 }
$cols = $rows[0].PSObject.Properties.Name | Where-Object { $_ -like 'w*' }
$best = @()
foreach ($c in $cols) {
    $v = $rows | ForEach-Object { [int]$_.$c }
    foreach ($half in 0, 1) {
        foreach ($conv in 0..3) {
            $err = 0.0; $m = 0
            for ($i = $Step; $i -lt $n; $i++) {
                $dx = $X[$i] - $X[$i - $Step]; $dz = $Z[$i] - $Z[$i - $Step]
                if ([math]::Abs($dx) + [math]::Abs($dz) -lt 200) { continue }
                $tr = switch ($conv) { 0 { [math]::Atan2($dx, $dz) } 1 { [math]::Atan2(-$dx, $dz) } 2 { [math]::Atan2($dz, $dx) } 3 { [math]::Atan2(-$dz, $dx) } }
                $tr = $tr * 2048 / [math]::PI
                $h = ($v[$i] -shr (16 * $half)) -band 0xFFFF
                $d = (($h - $tr) % 4096 + 4096 + 2048) % 4096 - 2048
                $err += [math]::Abs($d); $m++
            }
            if ($m -gt 20) { $best += [pscustomobject]@{ col = $c; half = $half; conv = $conv; err = $err / $m; n = $m } }
        }
    }
}
$best | Sort-Object err | Select-Object -First 12 | Format-Table -AutoSize | Out-String
