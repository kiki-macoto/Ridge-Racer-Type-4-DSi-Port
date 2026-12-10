param([Parameter(Position = 0)][string] $Cmd, [Parameter(Position = 1)][string] $Arg,
      [int] $Hold = 150, [int] $Gap = 350)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not ('MelonCtl' -as [type])) {
    Add-Type @'
using System; using System.Runtime.InteropServices;
public static class MelonCtl {
 [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L,T,R,B; }
 [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
 [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
 [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
 [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint code, uint type); }
'@
}
[MelonCtl]::SetProcessDPIAware() | Out-Null
$vk = @{ A = 0x58; B = 0x5A; X = 0x53; Y = 0x41; L = 0x51; R = 0x57; Start = 0x0D; Select = 0x08
         Up = 0x26; Down = 0x28; Left = 0x25; Right = 0x27 }
$ext = @('Up', 'Down', 'Left', 'Right')
function Get-Melon { Get-Process melonDS -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1 }
function Send-Button([string] $name) {
    $p = Get-Melon; if (-not $p) { throw 'melonDS is not running' }
    if (-not $vk.ContainsKey($name)) { throw "unknown button $name" }
    [MelonCtl]::SetForegroundWindow($p.MainWindowHandle) | Out-Null; Start-Sleep -Milliseconds 80
    $v = [byte]$vk[$name]; $sc = [byte][MelonCtl]::MapVirtualKey($v, 0); $f = if ($ext -contains $name) { 1 } else { 0 }
    [MelonCtl]::keybd_event($v, $sc, $f, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds $Hold
    [MelonCtl]::keybd_event($v, $sc, $f -bor 2, [UIntPtr]::Zero)
}
switch ($Cmd) {
    'start' {
        Get-Process melonDS -ErrorAction SilentlyContinue | Stop-Process -Force
        Start-Sleep -Milliseconds 300
        $melon = Join-Path $PSScriptRoot 'melonDS-dsi\melonDS.exe'
        $p = Start-Process $melon -WorkingDirectory (Split-Path $melon) -ArgumentList "`"$root\ds\rr4ds_dsi.nds`"" -PassThru
        $t = 0; while ($p.MainWindowHandle -eq 0 -and $t -lt 50) { Start-Sleep -Milliseconds 200; $p.Refresh(); $t++ }
        'started'
    }
    'key' { Send-Button $Arg }
    'keys' { foreach ($k in $Arg -split ',') { Send-Button $k.Trim(); Start-Sleep -Milliseconds $Gap } }
    'wait' { Start-Sleep -Seconds ([double]$Arg) }
    'shot' {
        Add-Type -AssemblyName System.Drawing
        $p = Get-Melon; if (-not $p) { throw 'melonDS is not running' }
        $r = New-Object MelonCtl+RECT; [MelonCtl]::GetWindowRect($p.MainWindowHandle, [ref]$r) | Out-Null
        $bmp = New-Object Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
        $g = [Drawing.Graphics]::FromImage($bmp); $hdc = $g.GetHdc()
        [MelonCtl]::PrintWindow($p.MainWindowHandle, $hdc, 2) | Out-Null
        $g.ReleaseHdc($hdc)
        $out = if ($Arg) { $Arg } else { Join-Path $root 'analysis\ctl.png' }
        $bmp.Save([IO.Path]::GetFullPath($out)); [IO.Path]::GetFullPath($out)
    }
    default { throw "unknown command $Cmd" }
}
