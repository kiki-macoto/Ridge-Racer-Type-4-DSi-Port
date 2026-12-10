$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @'
using System; using System.IO;
public static class XaExtract {
  static readonly int[] K0 = { 0, 60, 115, 98 }, K1 = { 0, 0, -52, -55 };
  static int Clamp16(int s) { return s > 32767 ? 32767 : s < -32768 ? -32768 : s; }
  public static string Run(string src, string bin, string idx, string dat) {
    var fs = new FileStream(src, FileMode.Open, FileAccess.Read);
    long n = fs.Length / 2336; var sub = new byte[8]; var chOf = new int[n]; var count = new int[8];
    for (long i = 0; i < n; i++) {
      fs.Position = i * 2336; fs.Read(sub, 0, 8);
      if ((sub[2] & 4) != 0 && sub[3] == 1 && sub[1] < 8) { chOf[i] = sub[1]; count[sub[1]]++; }
      else if ((sub[2] & 8) != 0 && sub[0] == 1 && sub[1] == 7) chOf[i] = -2;   // music data sector
      else chOf[i] = -1;
    }
    var start = new int[8]; for (int c = 1; c < 8; c++) start[c] = start[c - 1] + count[c - 1];
    var next = (int[])start.Clone(); var sect = new byte[2304]; var pcm = new int[2, 2016]; var outb = new byte[2016];
    var ob = new FileStream(bin, FileMode.Create); var oi = new BinaryWriter(new FileStream(idx, FileMode.Create));
    for (int c = 0; c < 8; c++) {
      if (count[c] == 0) continue;
      var hist = new int[2, 2]; var prev = new int[2];   // decoder history; last sample of the previous sector (filter)
      for (long i = 0; i < n; i++) {
        if (chOf[i] != c) continue;
        fs.Position = i * 2336 + 8; fs.Read(sect, 0, 2304);
        for (int g = 0; g < 18; g++) for (int u = 0; u < 8; u++) {
          int ch = u & 1, hdr = sect[g * 128 + 4 + u], sh = hdr & 15, f = (hdr >> 4) & 3; if (sh > 12) sh = 9;
          for (int j = 0; j < 28; j++) {
            int nib = (sect[g * 128 + 16 + j * 4 + (u >> 1)] >> ((u & 1) * 4)) & 15;
            int s = Clamp16(((nib << 28) >> 16 >> sh) + ((hist[ch, 0] * K0[f] + hist[ch, 1] * K1[f] + 32) >> 6));
            hist[ch, 1] = hist[ch, 0]; hist[ch, 0] = s; pcm[ch, g * 112 + (u >> 1) * 28 + j] = s;
          }
        }
        for (int ch = 0; ch < 2; ch++) {
          for (int k = 0; k < 1008; k++) {
            int a = k == 0 ? prev[ch] : pcm[ch, 2 * k - 1], b = pcm[ch, 2 * k], d = pcm[ch, 2 * k + 1];
            int y = (a + 2 * b + d + 512) >> 10;   // 1-2-1 low-pass, 16 -> 8 bits
            outb[ch * 1008 + k] = (byte)(sbyte)(y > 127 ? 127 : y < -128 ? -128 : y);
          }
          prev[ch] = pcm[ch, 2015];
        }
        ob.Write(outb, 0, 2016);
      }
    }
    var od = new FileStream(dat, FileMode.Create); var rec = new byte[64]; uint nd = 0;
    for (long i = 0; i < n; i++) {
      int c = chOf[i];
      if (c == -2) { fs.Position = i * 2336 + 8; fs.Read(rec, 0, 64); od.Write(rec, 0, 64); oi.Write(0x80000000u | nd++); }
      else oi.Write(c < 0 ? 0xFFFFFFFFu : (uint)(c << 24 | next[c]++));
    }
    od.Close();
    for (int c = 0; c < 8; c++) oi.Write((uint)(start[c] + count[c]));
    ob.Close(); oi.Close(); fs.Close();
    return string.Format("{0} sectors, audio per channel: {1}, music data sectors {2}", n, string.Join(" ", count), nd);
  }
}
'@
$root = Split-Path $PSScriptRoot
if (Test-Path "$root\ds\nitrofs\XA.BIN") { Remove-Item "$root\ds\nitrofs\XA.BIN" }
[XaExtract]::Run("$root\disc\R4.STR.raw2336", "$root\ds\nitrofs\XA8.BIN", "$root\ds\nitrofs\XA.IDX", "$root\ds\nitrofs\XAD.BIN")
