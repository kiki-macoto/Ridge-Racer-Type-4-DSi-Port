$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @'
using System; using System.IO; using System.Collections.Generic;
public static class MovieExtract {
  public static string Run(string src, string bin, string idx) {
    var fs = new FileStream(src, FileMode.Open, FileAccess.Read);
    long n = fs.Length / 2336; var b = new byte[2336];
    var movies = new List<uint[]>(); var recs = new List<uint[]>();
    var ob = new FileStream(bin, FileMode.Create);
    var frame = new byte[16 * 2016]; int fnum = -1, fsec = 0, flen = 0; long mstart = -1, last = -1;
    Action flush = () => {
      if (fnum < 0) return;
      int len = flen; while (len >= 4 && frame[len - 1] == 0 && frame[len - 2] == 0 && frame[len - 3] == 0 && frame[len - 4] == 0) len -= 4;
      len = (len + 3) & ~3;
      recs.Add(new uint[] { (uint)ob.Position, (uint)len }); ob.Write(frame, 0, len);
      fnum = -1;
    };
    for (long i = 0; i <= n; i++) {
      bool v = false;
      if (i < n) {
        fs.Position = i * 2336; fs.Read(b, 0, 2336);
        v = (b[2] & 8) != 0 && b[1] == 1 && b[8] == 0x60 && b[9] == 1 && b[10] == 1 && b[11] == 0x80;
      }
      if (mstart >= 0 && (i == n || (v && i - last > 16) || (!v && i - last > 16))) {   // movie ends
        flush();
        var m = movies[movies.Count - 1]; m[1] = (uint)(last + 1); m[3] = (uint)(recs.Count - m[2]);
        mstart = -1;
      }
      if (!v) continue;
      if (mstart < 0) { mstart = i; movies.Add(new uint[] { (uint)i, 0, (uint)recs.Count, 0 }); }
      int sec = BitConverter.ToUInt16(b, 12), fr = BitConverter.ToInt32(b, 16);
      if (fr != fnum) { flush(); fnum = fr; fsec = 0; flen = 0; Array.Clear(frame, 0, frame.Length); }
      if (sec < 16) { Array.Copy(b, 8 + 32, frame, sec * 2016, 2016); if ((sec + 1) * 2016 > flen) flen = (sec + 1) * 2016; }
      fsec++; last = i;
    }
    ob.Close(); fs.Close();
    var oi = new BinaryWriter(new FileStream(idx, FileMode.Create));
    oi.Write(0x31564F4Du); oi.Write((uint)movies.Count);
    foreach (var m in movies) foreach (var x in m) oi.Write(x);
    foreach (var r in recs) { oi.Write(r[0]); oi.Write(r[1]); }
    oi.Close();
    var s = "";
    foreach (var m in movies) s += string.Format("movie at sector {0}..{1}: {2} frames\n", m[0], m[1], m[3]);
    return s + string.Format("MOVIE.BIN {0} bytes", new FileInfo(bin).Length);
  }
}
'@
$root = Split-Path $PSScriptRoot
[MovieExtract]::Run("$root\disc\R4.STR.raw2336", "$root\ds\nitrofs\zmovie\MOVIE.BIN", "$root\ds\nitrofs\zmovie\MOVIE.IDX")
