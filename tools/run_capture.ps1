param([int] $Seconds = 4, [string] $Out = (Join-Path $PSScriptRoot '..\analysis\screen.png'), [switch] $NoBuild, [switch] $DSi)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not $NoBuild) {
    $makeArgs = @(if ($DSi) { 'DSI=1' })
    docker run --rm -v "$root\ds:/work" -w /work skylyrac/blocksds:slim-v1.24.0 make @makeArgs 2>&1 | Select-String -Pattern 'error' | ForEach-Object Line
    if ($LASTEXITCODE -ne 0) { throw 'build failed' }
}
Add-Type -AssemblyName System.Drawing
if (-not ('Win32Cap' -as [type])) {
    Add-Type @'
using System; using System.Runtime.InteropServices;
public static class Win32Cap { [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L,T,R,B; }
 [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
 [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags); }
'@
}
[Win32Cap]::SetProcessDPIAware() | Out-Null
Get-Process melonDS -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 300
$melon = if ($DSi) { Join-Path $PSScriptRoot 'melonDS-dsi\melonDS.exe' } else { "$env:MELONDS" }
$rom = if ($DSi) { "$root\ds\rr4ds_dsi.nds" } else { "$root\ds\rr4ds.nds" }
$p = Start-Process $melon -WorkingDirectory (Split-Path $melon) -ArgumentList "`"$rom`"" -PassThru
$t = 0; while ($p.MainWindowHandle -eq 0 -and $t -lt 50) { Start-Sleep -Milliseconds 200; $p.Refresh(); $t++ }
Start-Sleep -Seconds $Seconds
[Win32Cap]::SetForegroundWindow($p.MainWindowHandle) | Out-Null; Start-Sleep -Milliseconds 300
$r = New-Object Win32Cap+RECT; [Win32Cap]::GetWindowRect($p.MainWindowHandle, [ref]$r) | Out-Null
$bmp = New-Object Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)

$g = [Drawing.Graphics]::FromImage($bmp); $hdc = $g.GetHdc()
$ok = [Win32Cap]::PrintWindow($p.MainWindowHandle, $hdc, 2)
$g.ReleaseHdc($hdc)
if (-not $ok) { $g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size) }
if ($p.HasExited) { Write-Host 'melonDS has exited' }
New-Item -ItemType Directory -Force (Split-Path $Out) | Out-Null
$bmp.Save([IO.Path]::GetFullPath($Out)); [IO.Path]::GetFullPath($Out)
