using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

public static class Rr4Disc
{
    public class Entry { public string Path; public int Lba; public int Size; public bool Form2; }

    static FileStream img;
    static int secSize;
    static int dataOff;

    static byte[] Sector(int lba)
    {
        var b = new byte[secSize];
        img.Position = (long)lba * secSize;
        int n = img.Read(b, 0, secSize);
        if (n < secSize) Array.Clear(b, n, secSize - n);
        return b;
    }

    static byte[] User(int lba)
    {
        var s = Sector(lba);
        var u = new byte[2048];
        Buffer.BlockCopy(s, dataOff, u, 0, 2048);
        return u;
    }

    static bool IsForm2(byte[] raw) => secSize == 2352 && raw[15] == 2 && (raw[18] & 0x20) != 0;

    static void Open(string path)
    {
        img = File.OpenRead(path);
        var head = new byte[16];
        img.Read(head, 0, 16);
        bool sync = head[0] == 0 && head[11] == 0;
        for (int i = 1; i < 11; i++) sync &= head[i] == 0xFF;
        if (sync) { secSize = 2352; dataOff = head[15] == 2 ? 24 : 16; }
        else { secSize = 2048; dataOff = 0; }
    }

    public static List<Entry> List(string path)
    {
        Open(path);
        try
        {
            var pvd = User(16);
            if (Encoding.ASCII.GetString(pvd, 1, 5) != "CD001") throw new Exception("No ISO 9660 volume at sector 16 (not a PS1 data track?)");
            var list = new List<Entry>();
            int rootLba = BitConverter.ToInt32(pvd, 156 + 2);
            int rootSize = BitConverter.ToInt32(pvd, 156 + 10);
            Walk(rootLba, rootSize, "", list, new HashSet<int>());
            return list;
        }
        finally { img.Dispose(); }
    }

    static void Walk(int lba, int size, string prefix, List<Entry> list, HashSet<int> seen)
    {
        if (!seen.Add(lba)) return;
        int sectors = (size + 2047) / 2048;
        for (int s = 0; s < sectors; s++)
        {
            var d = User(lba + s);
            int p = 0;
            while (p < 2048 && d[p] != 0)
            {
                int len = d[p];
                int eLba = BitConverter.ToInt32(d, p + 2);
                int eSize = BitConverter.ToInt32(d, p + 10);
                byte flags = d[p + 25];
                int nameLen = d[p + 32];
                string name = Encoding.ASCII.GetString(d, p + 33, nameLen);
                p += len;
                if (nameLen == 1 && (name[0] == '\0' || name[0] == '\x01')) continue;
                int semi = name.IndexOf(';');
                if (semi >= 0) name = name.Substring(0, semi);
                string full = prefix + name;
                if ((flags & 2) != 0) Walk(eLba, eSize, full + "/", list, seen);
                else
                {
                    bool f2 = secSize == 2352 && eSize > 0 && IsForm2(Sector(eLba));
                    list.Add(new Entry { Path = full, Lba = eLba, Size = eSize, Form2 = f2 });
                }
            }
        }
    }

    public static List<Entry> Extract(string path, string outDir)
    {
        var list = List(path);
        Open(path);
        try
        {
            foreach (var e in list)
            {
                string dst = Path.Combine(outDir, e.Path.Replace('/', Path.DirectorySeparatorChar));
                Directory.CreateDirectory(Path.GetDirectoryName(dst));
                int sectors = (e.Size + 2047) / 2048;
                if (e.Form2)
                {
                    using (var o = File.Create(dst + ".raw2336"))
                        for (int i = 0; i < sectors; i++) o.Write(Sector(e.Lba + i), 16, 2336);
                }
                else
                {
                    using (var o = File.Create(dst))
                    {
                        int left = e.Size;
                        for (int i = 0; i < sectors; i++)
                        {
                            var u = User(e.Lba + i);
                            int n = Math.Min(2048, left);
                            o.Write(u, 0, n);
                            left -= n;
                        }
                    }
                }
            }
            return list;
        }
        finally { img.Dispose(); }
    }
}
