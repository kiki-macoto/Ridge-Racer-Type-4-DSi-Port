using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

public static class Rr4Exe
{
    public class Result
    {
        public uint Pc, Gp, Sp, Base, Size;
        public bool IsExe;
        public SortedDictionary<uint, int> Calls = new SortedDictionary<uint, int>();
        public Dictionary<uint, string> Bios = new Dictionary<uint, string>();
        public SortedDictionary<string, int> Gte = new SortedDictionary<string, int>();
        public SortedDictionary<string, int> Hw = new SortedDictionary<string, int>();
        public Dictionary<uint, int> GteByFunc = new Dictionary<uint, int>();
        public Dictionary<uint, SortedSet<string>> HwByFunc = new Dictionary<uint, SortedSet<string>>();
        public List<uint> Funcs = new List<uint>();
        public List<KeyValuePair<uint, string>> Strings = new List<KeyValuePair<uint, string>>();
    }

    static readonly Dictionary<int, string> A0 = new Dictionary<int, string> {
        {0x13,"setjmp"},{0x14,"longjmp"},{0x17,"strcmp"},{0x19,"strcpy"},{0x1B,"strlen"},{0x25,"toupper"},
        {0x28,"bzero"},{0x2A,"memcpy"},{0x2B,"memset"},{0x2F,"rand"},{0x30,"srand"},{0x33,"malloc"},
        {0x34,"free"},{0x39,"InitHeap"},{0x3F,"printf"},{0x44,"FlushCache"},{0x49,"GPU_cw"},
        {0x70,"_bu_init"},{0x71,"_96_init"},{0x72,"_96_remove"},{0x96,"AddCDROMDevice"},
        {0x97,"AddMemCardDevice"},{0x99,"AddDummyTtyDevice"} };
    static readonly Dictionary<int, string> B0 = new Dictionary<int, string> {
        {0x00,"SysMalloc"},{0x07,"DeliverEvent"},{0x08,"OpenEvent"},{0x09,"CloseEvent"},{0x0A,"WaitEvent"},
        {0x0B,"TestEvent"},{0x0C,"EnableEvent"},{0x0D,"DisableEvent"},{0x0E,"OpenThread"},{0x0F,"CloseThread"},
        {0x10,"ChangeThread"},{0x12,"InitPad"},{0x13,"StartPad"},{0x14,"StopPad"},{0x17,"ReturnFromException"},
        {0x18,"SetDefaultExitFromException"},{0x19,"SetCustomExitFromException"},{0x20,"UnDeliverEvent"},
        {0x32,"open"},{0x33,"lseek"},{0x34,"read"},{0x35,"write"},{0x36,"close"},{0x3F,"puts"},
        {0x42,"firstfile"},{0x43,"nextfile"},{0x44,"rename"},{0x45,"erase"},{0x4A,"InitCard"},
        {0x4B,"StartCard"},{0x4C,"StopCard"},{0x4E,"write_card_sector"},{0x4F,"read_card_sector"},
        {0x50,"allow_new_card"},{0x56,"GetC0Table"},{0x57,"GetB0Table"},{0x5B,"ChangeClearPad"} };
    static readonly Dictionary<int, string> C0 = new Dictionary<int, string> {
        {0x00,"EnqueueTimerAndVblankIrqs"},{0x01,"EnqueueSyscallHandler"},{0x02,"SysEnqIntRP"},
        {0x03,"SysDeqIntRP"},{0x07,"InstallExceptionHandlers"},{0x08,"SysInitMemory"},
        {0x0A,"ChangeClearRCnt"},{0x0C,"InitDefInt"},{0x12,"InstallDevices"},{0x1C,"AdjustA0Table"} };
    static readonly Dictionary<int, string> GteOps = new Dictionary<int, string> {
        {0x01,"RTPS"},{0x06,"NCLIP"},{0x0C,"OP"},{0x10,"DPCS"},{0x11,"INTPL"},{0x12,"MVMVA"},{0x13,"NCDS"},
        {0x14,"CDP"},{0x16,"NCDT"},{0x1B,"NCCS"},{0x1C,"CC"},{0x1E,"NCS"},{0x20,"NCT"},{0x28,"SQR"},
        {0x29,"DCPL"},{0x2A,"DPCT"},{0x2D,"AVSZ3"},{0x2E,"AVSZ4"},{0x30,"RTPT"},{0x3D,"GPF"},{0x3E,"GPL"},{0x3F,"NCCT"} };

    static string HwArea(uint off)
    {
        if (off < 0x400) return "scratchpad";
        if (off >= 0x1000 && off < 0x1040) return "memctrl";
        if (off >= 0x1040 && off < 0x1060) return "pad/sio";
        if (off >= 0x1060 && off < 0x1070) return "memctrl2";
        if (off >= 0x1070 && off < 0x1078) return "irq";
        if (off >= 0x1080 && off < 0x1100) return "dma";
        if (off >= 0x1100 && off < 0x1130) return "timers";
        if (off >= 0x1800 && off < 0x1804) return "cdrom";
        if (off >= 0x1810 && off < 0x1818) return "gpu";
        if (off >= 0x1820 && off < 0x1828) return "mdec";
        if (off >= 0x1C00 && off < 0x2000) return "spu";
        return "hw_" + off.ToString("X4");
    }

    static string BiosName(int table, int n)
    {
        var t = table == 0xA0 ? A0 : table == 0xB0 ? B0 : C0;
        string nm;
        return string.Format("{0:X2}:{1:X2} {2}", table, n, t.TryGetValue(n, out nm) ? nm : "?");
    }

    public static Result Analyse(byte[] file, uint rawBase)
    {
        var r = new Result();
        byte[] text;
        if (file.Length >= 0x800 && Encoding.ASCII.GetString(file, 0, 8) == "PS-X EXE")
        {
            r.IsExe = true;
            r.Pc = BitConverter.ToUInt32(file, 0x10);
            r.Gp = BitConverter.ToUInt32(file, 0x14);
            r.Base = BitConverter.ToUInt32(file, 0x18);
            r.Size = BitConverter.ToUInt32(file, 0x1C);
            r.Sp = BitConverter.ToUInt32(file, 0x30) + BitConverter.ToUInt32(file, 0x34);
            int n = (int)Math.Min(r.Size, (uint)(file.Length - 0x800));
            text = new byte[n];
            Buffer.BlockCopy(file, 0x800, text, 0, n);
        }
        else { r.Base = rawBase; r.Size = (uint)file.Length; text = file; }

        int words = text.Length / 4;
        uint end = r.Base + (uint)(words * 4);
        Func<int, uint> W = i => BitConverter.ToUInt32(text, i * 4);

        for (int i = 0; i + 2 < words; i++)
        {
            uint a = W(i), b = W(i + 1), c = W(i + 2);
            if ((a == 0x240A00A0 || a == 0x240A00B0 || a == 0x240A00C0) && b == 0x01400008 && (c & 0xFFFF0000) == 0x24090000)
                r.Bios[r.Base + (uint)i * 4] = BiosName((int)(a & 0xFF), (int)(c & 0xFFFF));
        }

        for (int i = 0; i < words; i++)
        {
            uint w = W(i);
            if ((w >> 26) == 3)
            {
                uint pc = r.Base + (uint)i * 4;
                uint t = ((pc + 4) & 0xF0000000) | ((w & 0x03FFFFFF) << 2);
                if (t >= r.Base && t < end) { int c; r.Calls.TryGetValue(t, out c); r.Calls[t] = c + 1; }
            }
        }
        var fs = new SortedSet<uint>(r.Calls.Keys);
        if (r.IsExe && r.Pc >= r.Base && r.Pc < end) fs.Add(r.Pc);
        foreach (var k in r.Bios.Keys) fs.Add(k);
        r.Funcs = fs.ToList();

        Func<uint, uint> FuncOf = pc =>
        {
            int lo = 0, hi = r.Funcs.Count - 1, best = -1;
            while (lo <= hi) { int m = (lo + hi) / 2; if (r.Funcs[m] <= pc) { best = m; lo = m + 1; } else hi = m - 1; }
            return best < 0 ? 0 : r.Funcs[best];
        };

        var luiAt = new int[32];
        for (int k = 0; k < 32; k++) luiAt[k] = -100;
        for (int i = 0; i < words; i++)
        {
            uint w = W(i), op = w >> 26;
            uint pc = r.Base + (uint)i * 4;
            string g = null;
            if (op == 0x12)
            {
                uint rs = (w >> 21) & 0x1F;
                if ((rs & 0x10) != 0) { string nm; g = GteOps.TryGetValue((int)(w & 0x3F), out nm) ? nm : "cop2_" + (w & 0x3F).ToString("X2"); }
                else if (rs == 0) g = "mfc2"; else if (rs == 2) g = "cfc2"; else if (rs == 4) g = "mtc2"; else if (rs == 6) g = "ctc2";
            }
            else if (op == 0x32) g = "lwc2";
            else if (op == 0x3A) g = "swc2";
            if (g != null)
            {
                int c; r.Gte.TryGetValue(g, out c); r.Gte[g] = c + 1;
                uint f = FuncOf(pc); r.GteByFunc.TryGetValue(f, out c); r.GteByFunc[f] = c + 1;
            }

            uint rsr = (w >> 21) & 0x1F, rt = (w >> 16) & 0x1F;
            if (op == 0x0F) { if ((w & 0xFFFF) == 0x1F80) luiAt[rt] = i; else luiAt[rt] = -100; continue; }
            bool mem = (op >= 0x20 && op <= 0x26) || (op >= 0x28 && op <= 0x2E);
            if (mem && i - luiAt[rsr] <= 12)
            {
                uint off = (uint)(short)(w & 0xFFFF) & 0xFFFF;
                string area = HwArea(off);
                int c; r.Hw.TryGetValue(area, out c); r.Hw[area] = c + 1;
                uint f = FuncOf(pc);
                SortedSet<string> set;
                if (!r.HwByFunc.TryGetValue(f, out set)) r.HwByFunc[f] = set = new SortedSet<string>();
                set.Add(area);
            }

            if (op == 0 || (op >= 0x08 && op <= 0x0E)) { uint rd = op == 0 ? (w >> 11) & 0x1F : rt; if (luiAt[rd] != i) luiAt[rd] = -100; }
            if (mem && op < 0x28) luiAt[rt] = -100;
        }

        int s0 = -1;
        for (int i = 0; i <= text.Length; i++)
        {
            bool ok = i < text.Length && text[i] >= 0x20 && text[i] < 0x7F;
            if (ok) { if (s0 < 0) s0 = i; }
            else
            {
                if (s0 >= 0 && i - s0 >= 8) r.Strings.Add(new KeyValuePair<uint, string>(r.Base + (uint)s0, Encoding.ASCII.GetString(text, s0, i - s0)));
                s0 = -1;
            }
        }
        return r;
    }
}
