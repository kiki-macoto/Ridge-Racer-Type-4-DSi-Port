param([Parameter(Position = 0)][string] $Cmd, [Parameter(Position = 1)][string] $Arg,
      [Parameter(Position = 2)][string] $Arg2, [int] $Hold = 150)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$disc = $env:RR4_CUE
if (-not $disc) { throw 'Set $env:RR4_CUE to your disc image (.cue) first.' }
$exe = Join-Path $PSScriptRoot 'duckstation\duckstation-qt-x64-ReleaseLTCG.exe'
if (-not ('DuckCtl' -as [type])) {
    Add-Type @'
using System; using System.Runtime.InteropServices;
public static class DuckCtl {
 [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L,T,R,B; }
 [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
 [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
 [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
 [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint code, uint type);
 [DllImport("kernel32.dll")] public static extern IntPtr OpenProcess(uint access, bool inherit, int pid);
 [DllImport("kernel32.dll")] public static extern bool ReadProcessMemory(IntPtr h, IntPtr a, byte[] b, IntPtr n, out IntPtr r);
}
'@
}
[DuckCtl]::SetProcessDPIAware() | Out-Null
function Get-Duck { Get-Process duckstation* -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1 }
switch ($Cmd) {
    'start' {
        Get-Process duckstation* -ErrorAction SilentlyContinue | Stop-Process -Force
        Start-Sleep -Milliseconds 300
        $p = Start-Process $exe -WorkingDirectory (Split-Path $exe) -ArgumentList "-fastboot -batch `"$disc`"" -PassThru
        $t = 0; while ($p.MainWindowHandle -eq 0 -and $t -lt 50) { Start-Sleep -Milliseconds 200; $p.Refresh(); $t++ }
        "started $($p.Id)"
    }
    'key' {
        $p = Get-Duck; [DuckCtl]::SetForegroundWindow($p.MainWindowHandle) | Out-Null; Start-Sleep -Milliseconds 80
        $v = [byte][Convert]::ToInt32($Arg, 16); $sc = [byte][DuckCtl]::MapVirtualKey($v, 0)
        $f = if ($v -ge 0x25 -and $v -le 0x28) { 1 } else { 0 }
        [DuckCtl]::keybd_event($v, $sc, $f, [UIntPtr]::Zero); Start-Sleep -Milliseconds $Hold
        [DuckCtl]::keybd_event($v, $sc, $f -bor 2, [UIntPtr]::Zero)
    }
    'shot' {
        Add-Type -AssemblyName System.Drawing
        $p = Get-Duck; if (-not $p) { throw 'DuckStation is not running' }
        $r = New-Object DuckCtl+RECT; [DuckCtl]::GetWindowRect($p.MainWindowHandle, [ref]$r) | Out-Null
        $bmp = New-Object Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
        $g = [Drawing.Graphics]::FromImage($bmp); $hdc = $g.GetHdc()
        [DuckCtl]::PrintWindow($p.MainWindowHandle, $hdc, 2) | Out-Null
        $g.ReleaseHdc($hdc)
        $bmp.Save([IO.Path]::GetFullPath($Arg)); [IO.Path]::GetFullPath($Arg)
    }
    default { throw "unknown command $Cmd" }
}
