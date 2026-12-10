param([int] $Seconds = 60, [string] $Shots = '', [int] $ShotEvery = 30, [double] $Gain = 1.0)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
if (-not ('AutoDrv' -as [type])) {
    $null = [System.Drawing.Graphics]; $refs = [AppDomain]::CurrentDomain.GetAssemblies() | Where-Object { $_.Location -and $_.GetName().Name -match '^(System\.Drawing|System\.Private\.Windows|System\.Runtime|System\.Runtime\.InteropServices|System\.Primitives|netstandard|System\.ComponentModel\.Primitives)' } | ForEach-Object Location
    Add-Type -ReferencedAssemblies $refs @'
using System; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices;
public static class AutoDrv {
 [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L,T,R,B; }
 [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
 [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
 [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
 [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint code, uint type);
 public static Bitmap Grab(IntPtr h) {
  RECT r; GetWindowRect(h, out r);
  var bmp = new Bitmap(r.R - r.L, r.B - r.T);
  using (var g = Graphics.FromImage(bmp)) { IntPtr dc = g.GetHdc(); PrintWindow(h, dc, 2); g.ReleaseHdc(dc); }
  return bmp;
 }
 // steering from the top screen (window coordinates x0..x1, y0..y1): -1..1 toward the road
 // centroid, and the share of road pixels in the band
 public static double[] Steer(Bitmap b, int x0, int y0, int x1, int y1) {
  int h = y1 - y0, by0 = y0 + h * 50 / 100, by1 = y0 + h * 72 / 100;
  double sx = 0, n = 0, all = 0;
  var d = b.LockBits(new Rectangle(0, 0, b.Width, b.Height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
  try {
   int stride = d.Stride; byte[] row = new byte[stride];
   for (int y = by0; y < by1; y++) {
    Marshal.Copy(d.Scan0 + y * stride, row, 0, stride);
    for (int x = x0; x < x1; x++) {
     int bl = row[x * 4], gr = row[x * 4 + 1], rd = row[x * 4 + 2];
     int mx = Math.Max(rd, Math.Max(gr, bl)), mn = Math.Min(rd, Math.Min(gr, bl));
     all++;
     if (mx - mn < 22 && mx > 35 && mx < 150) { sx += x; n++; }
    }
   }
  } finally { b.UnlockBits(d); }
  double c = n > 0 ? sx / n : (x0 + x1) / 2.0;
  return new double[] { (c - (x0 + x1) / 2.0) / ((x1 - x0) / 2.0), n / Math.Max(1, all) };
 }
}
'@
}
[AutoDrv]::SetProcessDPIAware() | Out-Null
$p = Get-Process melonDS -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
if (-not $p) { throw 'melonDS is not running' }
$h = $p.MainWindowHandle
function Send-Key([byte] $vk, [bool] $down, [bool] $ext) {
    $sc = [byte][AutoDrv]::MapVirtualKey($vk, 0); $f = [uint32]($(if ($ext) { 1 } else { 0 }) -bor $(if ($down) { 0 } else { 2 }))
    [AutoDrv]::keybd_event($vk, $sc, $f, [UIntPtr]::Zero)
}
$B = [byte]0x5A; $LEFT = [byte]0x25; $RIGHT = [byte]0x27
[AutoDrv]::SetForegroundWindow($h) | Out-Null; Start-Sleep -Milliseconds 100

$b0 = [AutoDrv]::Grab($h); $W = $b0.Width; $b0.Dispose()
$x0 = 8; $x1 = $W - 8; $y0 = 52; $y1 = $y0 + [int](($x1 - $x0) * 192 / 256)
Send-Key $B $true $false
$t0 = Get-Date; $next = 0; $k = 0
try {
    while (((Get-Date) - $t0).TotalSeconds -lt $Seconds) {
        $bmp = [AutoDrv]::Grab($h)
        $s = [AutoDrv]::Steer($bmp, $x0, $y0, $x1, $y1)
        $el = ((Get-Date) - $t0).TotalSeconds
        if ($Shots -and $el -ge $next) { $bmp.Save([IO.Path]::GetFullPath("$Shots$k.png")); $k++; $next += $ShotEvery }
        $bmp.Dispose()
        $st = $s[0] * $Gain; $share = $s[1]
        if ($share -lt 0.05) { $st = 1 }
        $ms = [int]([Math]::Min(1, [Math]::Abs($st)) * 160)
        if ([Math]::Abs($st) -gt 0.08 -and $ms -gt 15) {
            $key = if ($st -lt 0) { $LEFT } else { $RIGHT }
            Send-Key $key $true $true; Start-Sleep -Milliseconds $ms; Send-Key $key $false $true
        }
        else { Start-Sleep -Milliseconds 60 }
    }
}
finally { Send-Key $B $false $false; Send-Key $LEFT $false $true; Send-Key $RIGHT $false $true }
"done $k shots"
