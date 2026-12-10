param([string]$Csv, [int]$Step = 2, [int]$Every = 5)
$rows = Import-Csv $Csv
function ang($d) { (($d % 4096) + 4096 + 2048) % 4096 - 2048 }
for ($i = $Step; $i -lt $rows.Count; $i += $Every) {
    $a = $rows[$i - $Step]; $b = $rows[$i]
    $dx = [double][int]$b.w028 - [int]$a.w028; $dz = [double][int]$b.w030 - [int]$a.w030
    $sp = [math]::Sqrt($dx * $dx + $dz * $dz) / $Step
    $tr = [math]::Atan2($dx, $dz) * 2048 / [math]::PI
    $h6c = ([int]$b.w06C) -band 0xFFFF; $h98 = (([int]$b.w098) -shr 16) -band 0xFFFF; $h1ec = (([int]$b.w1EC) -shr 16) -band 0xFFFF
    "{0,6:F2} sp {1,6:F0}  slip6C {2,6:F0}  slip98 {3,6:F0}  slip1EC {4,6:F0}" -f [double]$b.t, $sp, (ang ($h6c - $tr)), (ang ($h98 - $tr)), (ang ($h1ec - $tr))
}
