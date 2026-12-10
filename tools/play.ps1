$root = Split-Path $PSScriptRoot
if (-not $env:MELONDS) { throw 'Set $env:MELONDS to the path of melonDS.exe first.' }
$melonDir = Split-Path $env:MELONDS
$log = Join-Path $root 'analysis\melon_log.txt'
New-Item -ItemType Directory -Force (Split-Path $log) | Out-Null
Get-Process melonDS -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Process (Join-Path $melonDir 'melonDS.exe') -WorkingDirectory $melonDir `
    -ArgumentList "`"$root\ds\rr4ds.nds`"" -RedirectStandardOutput $log -RedirectStandardError "$log.err"
Write-Host "melonDS started; log: $log"
