param(
    [Parameter(Position = 0)] [string] $Target = '',
    [switch] $Run,
    [switch] $DSi
)
$ErrorActionPreference = 'Stop'
$image = 'skylyrac/blocksds:slim-v1.24.0'
$ds = Join-Path $PSScriptRoot 'ds'

if (-not (Get-Command docker -ErrorAction SilentlyContinue)) { throw 'Docker Desktop is not installed.' }
docker info *> $null
if ($LASTEXITCODE -ne 0) { throw 'Docker is not running: start Docker Desktop, then run this again.' }

$makeArgs = @(if ($Target) { $Target }) + @(if ($DSi) { 'DSI=1' })
$rom = Join-Path $ds $(if ($DSi) { 'rr4ds_dsi.nds' } else { 'rr4ds.nds' })
docker run --rm -v "${ds}:/work" -w /work $image make @makeArgs
if ($LASTEXITCODE -ne 0) { throw "The build failed ($LASTEXITCODE)." }
if ($Target -eq 'clean') { exit 0 }
Write-Host "Done: $rom" -ForegroundColor Green

if ($Run) {

    $melon = if ($DSi) { Join-Path $PSScriptRoot 'tools\melonDS-dsi\melonDS.exe' } else { "$env:MELONDS" }
    if (Test-Path $melon) { Start-Process $melon -WorkingDirectory (Split-Path $melon) -ArgumentList "`"$rom`"" }
    else { Write-Host "melonDS not found at $melon" }
}
