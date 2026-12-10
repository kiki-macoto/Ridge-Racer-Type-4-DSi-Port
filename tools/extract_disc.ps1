param(
    [Parameter(Mandatory)] [string] $Image,
    [string] $Out = (Join-Path $PSScriptRoot '..\disc')
)
$ErrorActionPreference = 'Stop'
if (-not ('Rr4Disc' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'Disc.cs') }

$Image = (Resolve-Path -LiteralPath $Image).Path
$tracks = @()
if ($Image -match '\.cue$') {
    $dir = Split-Path $Image
    $file = $null
    foreach ($line in Get-Content -LiteralPath $Image) {
        if ($line -match '^\s*FILE\s+"(.+)"') { $file = Join-Path $dir $Matches[1] }
        elseif ($line -match '^\s*TRACK\s+(\d+)\s+(\S+)') { $tracks += [pscustomobject]@{ No = [int]$Matches[1]; Mode = $Matches[2]; File = $file } }
    }
    $data = $tracks | Where-Object Mode -ne 'AUDIO' | Select-Object -First 1
    if (-not $data) { throw 'The .cue has no data track.' }
    $bin = $data.File
    Write-Host ("Tracks: " + (($tracks | ForEach-Object { "$($_.No):$($_.Mode)" }) -join ', '))
}
else { $bin = $Image }

$Out = [IO.Path]::GetFullPath($Out)
New-Item -ItemType Directory -Force $Out | Out-Null
Write-Host "Extracting $bin -> $Out"
$list = [Rr4Disc]::Extract($bin, $Out)

$list | Sort-Object Lba | ForEach-Object {
    '{0,-32} lba {1,7}  {2,10:N0} B{3}' -f $_.Path, $_.Lba, $_.Size, $(if ($_.Form2) { '  [XA/STR form2 -> .raw2336]' } else { '' })
} | Tee-Object -FilePath (Join-Path $Out '_files.txt')
$tracks | Format-Table No, Mode, File -AutoSize | Out-String | Add-Content (Join-Path $Out '_files.txt')

$cnf = Join-Path $Out 'SYSTEM.CNF'
if (Test-Path $cnf) {
    $boot = (Get-Content $cnf | Where-Object { $_ -match '^\s*BOOT' }) -replace '.*cdrom:\\?', '' -replace ';1.*', ''
    Write-Host "`nSYSTEM.CNF boots: $boot" -ForegroundColor Green
    Write-Host "Next: ./tools/analyse_exe.ps1 -Exe `"$(Join-Path $Out $boot.Trim())`""
}
