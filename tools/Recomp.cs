using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

public class RrModule
{
    public string Name, Prefix;
    public uint Base, Entry;
    public byte[] Text;
    public bool Overlay;
    public uint End { get { return Base + (uint)Text.Length; } }
    public bool In(uint a) { return a >= Base && a + 4 <= End; }
    public uint W(uint a) { return BitConverter.ToUInt32(Text, (int)(a - Base)); }
    public SortedSet<uint> Starts = new SortedSet<uint>();
}

public class RrFunc
{
    public uint Start;
    public SortedSet<uint> Code = new SortedSet<uint>();
    public HashSet<uint> Delay = new HashSet<uint>();
    public Dictionary<uint, List<uint>> Tables = new Dictionary<uint, List<uint>>();
    public HashSet<uint> Calls = new HashSet<uint>();

    public HashSet<uint> RaCopies = new HashSet<uint>();
}

public static class Rr4Recomp
{
    static uint Op(uint w) { return w >> 26; }
    static uint Rs(uint w) { return (w >> 21) & 31; }
    static uint Rt(uint w) { return (w >> 16) & 31; }
    static uint Rd(uint w) { return (w >> 11) & 31; }
    static uint Sa(uint w) { return (w >> 6) & 31; }
    static uint Fn(uint w) { return w & 63; }
    static int Imm(uint w) { return (short)(w & 0xFFFF); }

    static bool IsBranch(uint w) { uint o = Op(w); return (o >= 4 && o <= 7) || (o == 1 && (Rt(w) & 0xE) == 0) || (o == 1 && (Rt(w) == 16 || Rt(w) == 17)); }
    static bool IsJ(uint w) { return Op(w) == 2; }
    static bool IsJal(uint w) { return Op(w) == 3; }
    static bool IsJr(uint w) { return Op(w) == 0 && Fn(w) == 8; }
    static bool IsJalr(uint w) { return Op(w) == 0 && Fn(w) == 9; }
    static bool IsControl(uint w) { return IsBranch(w) || IsJ(w) || IsJal(w) || IsJr(w) || IsJalr(w); }
    static uint BTarget(uint a, uint w) { return (uint)(a + 4 + (Imm(w) << 2)); }
    static uint JTarget(uint a, uint w) { return ((a + 4) & 0xF0000000) | ((w & 0x03FFFFFF) << 2); }
    static bool Always(uint w) { return Op(w) == 4 && Rs(w) == 0 && Rt(w) == 0; }
    static bool IsPrologue(uint w) { return (w >> 16) == 0x27BD && (short)(w & 0xFFFF) < 0; }

    static long ConstBefore(RrModule m, uint at, uint reg, int depth)
    {
        if (reg == 0) return 0;
        if (depth > 3) return -1;
        for (int k = 1; k <= 16; k++)
        {
            uint a = at - (uint)(4 * k);
            if (!m.In(a)) return -1;
            uint w = m.W(a), op = Op(w);
            uint dst = op == 0 ? Rd(w) : Rt(w);
            bool writes = (op == 0 && Fn(w) != 8 && Fn(w) != 0x18 && Fn(w) != 0x19 && Fn(w) != 0x1A && Fn(w) != 0x1B)
                          || (op >= 0x08 && op <= 0x0F) || (op >= 0x20 && op <= 0x26);
            if (!writes || dst != reg) continue;
            if (op == 0x0F) return (long)((w & 0xFFFF) << 16);
            if (op == 0x09 || op == 0x0D)
            {
                long b = ConstBefore(m, a, Rs(w), depth + 1);
                if (b < 0) return -1;
                return op == 0x09 ? (long)(uint)(b + Imm(w)) : (long)((uint)b | (w & 0xFFFF));
            }
            return -1;
        }
        return -1;
    }

    static List<uint> JumpTable(RrModule m, uint jr, uint reg)
    {

        int count = -1; long tabL = -1;
        for (int k = 1; k <= 12 && tabL < 0; k++)
        {
            uint a = jr - (uint)(4 * k);
            if (!m.In(a)) break;
            uint w = m.W(a);
            if (Op(w) != 0x23 || Rt(w) != reg) continue;
            uint rb = Rs(w); int lo = Imm(w);

            long cb = ConstBefore(m, a, rb, 0);
            if (cb >= 0) { tabL = (uint)(cb + lo); break; }
            for (int j = 1; j <= 8; j++)
            {
                uint b = a - (uint)(4 * j);
                if (!m.In(b)) break;
                uint x = m.W(b);
                if (Op(x) == 0 && Fn(x) == 0x21 && Rd(x) == rb)
                {
                    long c1 = ConstBefore(m, b, Rs(x), 0), c2 = ConstBefore(m, b, Rt(x), 0);
                    long c0 = c1 >= 0x80000000L ? c1 : c2 >= 0x80000000L ? c2 : -1;
                    if (c0 >= 0) tabL = (uint)(c0 + lo);
                    break;
                }
            }
            break;
        }
        for (int k = 1; k <= 24 && count < 0; k++)
        {
            uint a = jr - (uint)(4 * k);
            if (m.In(a) && Op(m.W(a)) == 0x0B) count = (int)(m.W(a) & 0xFFFF);
        }
        var res = new List<uint>();
        if (tabL < 0) return res;
        uint tab = (uint)tabL;
        if (!m.In(tab)) return res;
        int max = count > 0 && count <= 1024 ? count : 256;
        for (int i = 0; i < max && m.In(tab + (uint)(4 * i)); i++)
        {
            uint t = m.W(tab + (uint)(4 * i));
            if (!m.In(t) || (t & 3) != 0) break;
            if (count < 0 && Math.Abs((long)t - jr) > 0x4000) break;
            res.Add(t);
        }
        return res;
    }

    static RrFunc Explore(RrModule m, uint s)
    {
        var f = new RrFunc { Start = s };
        var work = new Stack<uint>();
        work.Push(s);
        while (work.Count > 0)
        {
            uint a = work.Pop();
            while (true)
            {
                if (!m.In(a) || f.Code.Contains(a)) break;
                if (a != s && m.Starts.Contains(a)) break;
                f.Code.Add(a);
                uint w = m.W(a);
                if (IsBranch(w))
                {
                    if (m.In(a + 4)) f.Delay.Add(a + 4);
                    if (Rs(w) == 0 && Op(w) == 1 && Rt(w) >= 16) { }
                    work.Push(BTarget(a, w));
                    if (Always(w)) break;
                    a += 8; continue;
                }
                if (IsJ(w)) { if (m.In(a + 4)) f.Delay.Add(a + 4); work.Push(JTarget(a, w)); break; }
                if (IsJal(w)) { if (m.In(a + 4)) f.Delay.Add(a + 4); f.Calls.Add(JTarget(a, w)); a += 8; continue; }
                if (IsJalr(w)) { if (m.In(a + 4)) f.Delay.Add(a + 4); a += 8; continue; }
                if (IsJr(w))
                {
                    if (m.In(a + 4)) f.Delay.Add(a + 4);
                    if (Rs(w) != 31)
                    {
                        var t = JumpTable(m, a, Rs(w));
                        f.Tables[a] = t;
                        foreach (var x in t) work.Push(x);
                    }
                    break;
                }
                a += 4;
            }
        }
        FindRaCopies(m, f);
        return f;
    }

    static int Dest(uint w)
    {
        uint op = Op(w);
        if (op == 0)
        {
            uint fn = Fn(w);
            if (fn == 8 || fn == 12 || fn == 13 || (fn >= 0x18 && fn <= 0x1B) || fn == 0x11 || fn == 0x13) return -1;
            return (int)Rd(w);
        }
        if (op == 3) return 31;
        if (op == 1 && (Rt(w) == 16 || Rt(w) == 17)) return 31;
        if ((op >= 0x08 && op <= 0x0F) || (op >= 0x20 && op <= 0x26)) return (int)Rt(w);
        if (op == 0x10 && Rs(w) == 0) return (int)Rt(w);
        if (op == 0x12 && (Rs(w) == 0 || Rs(w) == 2)) return (int)Rt(w);
        return -1;
    }

    static void FindRaCopies(RrModule m, RrFunc f)
    {
        var copies = new Dictionary<uint, int>();
        var isCopy = new HashSet<uint>();
        foreach (var a in f.Code.Concat(f.Delay))
        {
            if (!m.In(a)) continue;
            uint w = m.W(a);
            int d = Dest(w);
            if (d <= 0 || d == 31) continue;
            int n; copies.TryGetValue((uint)d, out n); copies[(uint)d] = n + 1;
            bool move = Op(w) == 0 && (Fn(w) == 0x21 || Fn(w) == 0x25) &&
                        ((Rs(w) == 31 && Rt(w) == 0) || (Rs(w) == 0 && Rt(w) == 31));
            if (move) isCopy.Add((uint)d);
        }
        foreach (var r in isCopy) if (copies[r] == 1) f.RaCopies.Add(r);
    }

    static bool LooksLikeStart(RrModule m, uint v)
    {
        if ((v & 3) != 0 || !m.In(v)) return false;
        uint w = m.W(v);
        if (IsPrologue(w)) return true;
        if (w == 0 || (IsControl(w) && w != 0x03E00008)) return false;

        uint p = v - 4;
        for (int k = 0; k < 16 && m.In(p) && m.W(p) == 0; k++) p -= 4;
        if (!m.In(p)) return false;
        if (IsJr(m.W(p)) && (m.W(p) & 0x001FF7C0) == 0) return true;
        return m.In(p - 4) && IsJr(m.W(p - 4)) && (m.W(p - 4) & 0x001FF7C0) == 0;
    }

    public static void SeedFromPointers(RrModule target, RrModule source)
    {
        for (uint a = source.Base; source.In(a); a += 4)
        {
            uint v = source.W(a);
            if (LooksLikeStart(target, v)) target.Starts.Add(v);
        }
    }

    public static void SeedFromJals(RrModule target, RrModule source)
    {
        for (uint a = source.Base; source.In(a); a += 4)
        {
            uint w = source.W(a);
            if (!IsJal(w)) continue;
            uint t = JTarget(a, w);
            if (LooksLikeStart(target, t)) target.Starts.Add(t);
        }
    }

    static bool IsValid(uint w)
    {
        uint op = Op(w);
        switch (op)
        {
            case 0:
            {
                uint fn = Fn(w);
                return fn == 0 || fn == 2 || fn == 3 || fn == 4 || fn == 6 || fn == 7 || fn == 8 || fn == 9 ||
                       fn == 12 || fn == 13 || (fn >= 0x10 && fn <= 0x13) || (fn >= 0x18 && fn <= 0x1B) ||
                       (fn >= 0x20 && fn <= 0x27) || fn == 0x2A || fn == 0x2B;
            }
            case 1: { uint rt = Rt(w); return rt == 0 || rt == 1 || rt == 16 || rt == 17; }
            case 0x10: return Rs(w) == 0 || Rs(w) == 4 || (Rs(w) == 16 && Fn(w) == 0x10);
            case 0x12: return (Rs(w) & 0x10) != 0 || Rs(w) == 0 || Rs(w) == 2 || Rs(w) == 4 || Rs(w) == 6;
            case 0x32: case 0x3A: return true;
        }
        return (op >= 2 && op <= 0x0F) || (op >= 0x20 && op <= 0x26) || (op >= 0x28 && op <= 0x2B) || op == 0x2E;
    }

    static bool ReachesInvalid(RrModule m, uint s)
    {
        var f = Explore(m, s);
        foreach (var a in f.Code.Concat(f.Delay)) if (m.In(a) && !IsValid(m.W(a))) return true;
        return false;
    }

    public static void Discover(RrModule m, IEnumerable<uint> extra)
    {
        var trusted = new HashSet<uint>(m.Starts);
        if (m.In(m.Entry)) { m.Starts.Add(m.Entry); trusted.Add(m.Entry); }
        foreach (var e in extra) if (m.In(e)) { m.Starts.Add(e); trusted.Add(e); }

        for (uint a = m.Base; m.In(a); a += 4)
        {
            uint v = m.W(a);
            if (LooksLikeStart(m, v)) m.Starts.Add(v);
        }

        for (uint a = m.Base; m.In(a); a += 4)
        {
            uint w = m.W(a);
            if (Op(w) != 0x0F) continue;
            uint reg = Rt(w), hi = (w & 0xFFFF) << 16;
            for (uint k = 1; k <= 12 && m.In(a + 4 * k); k++)
            {
                uint x = m.W(a + 4 * k);
                if ((Op(x) == 0x09 || Op(x) == 0x0D) && Rs(x) == reg)
                {
                    uint v = Op(x) == 0x0D ? hi | (x & 0xFFFF) : (uint)(hi + Imm(x));

                    if (m.Overlay ? (m.In(v) && (v & 3) == 0 && IsPrologue(m.W(v))) : LooksLikeStart(m, v)) m.Starts.Add(v);
                    break;
                }
                if (Rt(x) == reg && Op(x) != 0 && !(Op(x) >= 0x28 && Op(x) <= 0x2E)) break;
                if (Op(x) == 0 && Rd(x) == reg) break;
            }
        }

        foreach (var s in m.Starts.ToList())
            if (!trusted.Contains(s) && ReachesInvalid(m, s)) m.Starts.Remove(s);

        var done = new HashSet<uint>();
        bool changed = true;
        while (changed)
        {
            changed = false;
            foreach (var s in m.Starts.ToList())
            {
                if (!done.Add(s)) continue;
                var f = Explore(m, s);
                foreach (var t in f.Calls) if (m.In(t) && m.Starts.Add(t)) changed = true;
            }
        }
    }

    class Ctx { public RrModule M; public RrModule Exe; public StringBuilder Sb; public HashSet<uint> Refs; public RrFunc F; public int Dyn, Unk; }

    static bool HotRegs;
    static string SpillS = "", ReloadS = "";
    static string R(uint n) { return n == 0 ? "0u" : HotRegs ? "r" + n : "c->r[" + n + "]"; }
    static string Sr(uint n) { return "(int32_t)" + R(n); }
    static string Spill() { return HotRegs ? SpillS : ""; }
    static string Reload() { return HotRegs ? ReloadS : ""; }
    static string FastMem(string s)
    {
        if (!HotRegs) return s;
        return System.Text.RegularExpressions.Regex.Replace(s, @"\b(MR(?:32|16|8)S?|MW(?:32|16|8))\(", "$1F(");
    }
    static string H(uint v) { return "0x" + v.ToString("X") + "u"; }
    static string Addr(uint w) { return "(" + R(Rs(w)) + " + " + H((uint)Imm(w)) + ")"; }
    static string Set(uint rd, string e) { return rd == 0 ? "" : R(rd) + " = " + e + ";"; }

    public static string Name(RrModule m, uint a) { return m.Prefix + a.ToString("X8"); }

    static string GteRdData(uint r)
    {
        switch (r)
        {
            case 1: case 3: case 5: case 8: case 9: case 10: case 11:
                return "(uint32_t)(int32_t)(int16_t)c->gte_d[" + r + "]";
            case 7: case 16: case 17: case 18: case 19:
                return "(c->gte_d[" + r + "] & 0xFFFFu)";
            case 15: return "c->gte_d[14]";
            case 28: case 29: case 31: return "gte_read_data(c, " + r + ")";
        }
        return "c->gte_d[" + r + "]";
    }
    static string GteWrData(uint r, string v)
    {
        switch (r)
        {
            case 15: case 28: case 29: case 31: return "gte_write_data(c, " + r + ", " + v + ");";
            case 7: case 16: case 17: case 18: case 19: return "c->gte_d[" + r + "] = (" + v + ") & 0xFFFFu;";
        }
        return "c->gte_d[" + r + "] = " + v + ";";
    }
    static string GteRdCtrl(uint r)
    {
        switch (r)
        {
            case 4: case 12: case 20: case 26: case 27: case 29: case 30:
                return "(uint32_t)(int32_t)(int16_t)c->gte_c[" + r + "]";
        }
        return "c->gte_c[" + r + "]";
    }
    static string GteWrCtrl(uint r, string v)
    {
        if (r == 31) return "gte_write_ctrl(c, 31, " + v + ");";
        return "c->gte_c[" + r + "] = " + v + ";";
    }

    static string Simple(Ctx x, uint a, uint w)
    {
        uint rs = Rs(w), rt = Rt(w), rd = Rd(w), sa = Sa(w);
        int imm = Imm(w); uint uimm = w & 0xFFFF;
        switch (Op(w))
        {
            case 0x00:
                switch (Fn(w))
                {
                    case 0x00: return w == 0 ? "" : Set(rd, R(rt) + " << " + sa);
                    case 0x02: return Set(rd, R(rt) + " >> " + sa);
                    case 0x03: return Set(rd, "(uint32_t)(" + Sr(rt) + " >> " + sa + ")");
                    case 0x04: return Set(rd, R(rt) + " << (" + R(rs) + " & 31)");
                    case 0x06: return Set(rd, R(rt) + " >> (" + R(rs) + " & 31)");
                    case 0x07: return Set(rd, "(uint32_t)(" + Sr(rt) + " >> (" + R(rs) + " & 31))");
                    case 0x0C: return Spill() + "rr_syscall(c, " + H(a) + ");" + Reload();
                    case 0x0D: return Spill() + "rr_break(c, " + H(a) + ");";
                    case 0x10: return Set(rd, "c->hi");
                    case 0x11: return "c->hi = " + R(rs) + ";";
                    case 0x12: return Set(rd, "c->lo");
                    case 0x13: return "c->lo = " + R(rs) + ";";
                    case 0x18: return "{ int64_t p = (int64_t)" + Sr(rs) + " * " + Sr(rt) + "; c->lo = (uint32_t)p; c->hi = (uint32_t)(p >> 32); }";
                    case 0x19: return "{ uint64_t p = (uint64_t)" + R(rs) + " * " + R(rt) + "; c->lo = (uint32_t)p; c->hi = (uint32_t)(p >> 32); }";
                    case 0x1A: return "rr_div(c, " + R(rs) + ", " + R(rt) + ");";
                    case 0x1B: return "rr_divu(c, " + R(rs) + ", " + R(rt) + ");";
                    case 0x20: case 0x21: return Set(rd, R(rs) + " + " + R(rt));
                    case 0x22: case 0x23: return Set(rd, R(rs) + " - " + R(rt));
                    case 0x24: return Set(rd, R(rs) + " & " + R(rt));
                    case 0x25: return Set(rd, R(rs) + " | " + R(rt));
                    case 0x26: return Set(rd, R(rs) + " ^ " + R(rt));
                    case 0x27: return Set(rd, "~(" + R(rs) + " | " + R(rt) + ")");
                    case 0x2A: return Set(rd, "(" + Sr(rs) + " < " + Sr(rt) + ")");
                    case 0x2B: return Set(rd, "(" + R(rs) + " < " + R(rt) + ")");
                }
                break;
            case 0x08: case 0x09: return Set(rt, R(rs) + " + " + H((uint)imm));
            case 0x0A: return Set(rt, "(" + Sr(rs) + " < " + imm + ")");
            case 0x0B: return Set(rt, "(" + R(rs) + " < " + H((uint)imm) + ")");
            case 0x0C: return Set(rt, R(rs) + " & " + H(uimm));
            case 0x0D: return Set(rt, R(rs) + " | " + H(uimm));
            case 0x0E: return Set(rt, R(rs) + " ^ " + H(uimm));
            case 0x0F: return Set(rt, H(uimm << 16));
            case 0x10:
                if (rs == 0) return Set(rt, "rr_cop0_read(c, " + rd + ")");
                if (rs == 4) return "rr_cop0_write(c, " + rd + ", " + R(rt) + ");";
                if (rs == 16 && Fn(w) == 0x10) return "rr_rfe(c);";
                break;
            case 0x12:
                if ((rs & 0x10) != 0) return "gte_cmd(c, " + H(w & 0x1FFFFFF) + ");";
                if (rs == 0) return Set(rt, GteRdData(rd));
                if (rs == 2) return Set(rt, GteRdCtrl(rd));
                if (rs == 4) return GteWrData(rd, R(rt));
                if (rs == 6) return GteWrCtrl(rd, R(rt));
                break;
            case 0x20: return rt == 0 ? "(void)MR8S(" + Addr(w) + ");" : Set(rt, "(uint32_t)MR8S(" + Addr(w) + ")");
            case 0x21: return rt == 0 ? "(void)MR16S(" + Addr(w) + ");" : Set(rt, "(uint32_t)MR16S(" + Addr(w) + ")");
            case 0x22: return Set(rt, "rr_lwl(" + R(rt) + ", " + Addr(w) + ")");
            case 0x23: return rt == 0 ? "(void)MR32(" + Addr(w) + ");" : Set(rt, "MR32(" + Addr(w) + ")");
            case 0x24: return rt == 0 ? "(void)MR8(" + Addr(w) + ");" : Set(rt, "MR8(" + Addr(w) + ")");
            case 0x25: return rt == 0 ? "(void)MR16(" + Addr(w) + ");" : Set(rt, "MR16(" + Addr(w) + ")");
            case 0x26: return Set(rt, "rr_lwr(" + R(rt) + ", " + Addr(w) + ")");
            case 0x28: return "MW8(" + Addr(w) + ", " + R(rt) + ");";
            case 0x29: return "MW16(" + Addr(w) + ", " + R(rt) + ");";
            case 0x2A: return "rr_swl(" + R(rt) + ", " + Addr(w) + ");";
            case 0x2B: return "MW32(" + Addr(w) + ", " + R(rt) + ");";
            case 0x2E: return "rr_swr(" + R(rt) + ", " + Addr(w) + ");";
            case 0x32: return GteWrData(rt, "MR32(" + Addr(w) + ")");
            case 0x3A: return "MW32(" + Addr(w) + ", " + GteRdData(rt) + ");";
        }
        x.Unk++;
        return Spill() + "rr_unknown(c, " + H(a) + ", " + H(w) + ");";
    }

    static uint CurPc;
    static string Go(Ctx x, uint t)
    {
        if (x.F.Code.Contains(t)) { x.Refs.Add(t); return (t <= CurPc ? "RR_LOOP_CHECK(" + H(CurPc) + "); " : "") + "goto L_" + t.ToString("X8") + ";"; }
        if (x.M.Starts.Contains(t)) return Spill() + Name(x.M, t) + "(c); return;";
        if (x.M.Overlay && x.Exe.Starts.Contains(t)) return Spill() + Name(x.Exe, t) + "(c); return;";
        x.Dyn++;
        return Spill() + "rr_jump(c, " + H(t) + "); return;";
    }

    static string Call(Ctx x, uint t, uint ret)
    {

        string after = " RR_AFTER_CALL(" + H(ret) + ");" + FnPcBack(x) + Reload();
        if (x.M.Starts.Contains(t)) return Spill() + Name(x.M, t) + "(c);" + after;
        if (x.M.Overlay && x.Exe.Starts.Contains(t)) return Spill() + Name(x.Exe, t) + "(c);" + after;
        x.Dyn++;
        return Spill() + "rr_call(c, " + H(t) + ");" + after;
    }

    static string FnPcBack(Ctx x) { return " rr_fn_pc = " + H(x.F.Start) + ";"; }

    static string Ret(string reg) { return Spill() + "if (" + reg + " != ra0) c->ret_to = " + reg + "; return;"; }

    static string DelaySlot(Ctx x, uint a)
    {
        if (!x.M.In(a)) return "";
        uint w = x.M.W(a);
        if (IsControl(w)) { x.Unk++; return "rr_unknown(c, " + H(a) + ", " + H(w) + "); /* branch in delay slot */"; }
        return FastMem(Simple(x, a, w));
    }

    static string Cond(uint w)
    {
        uint rs = Rs(w), rt = Rt(w);
        switch (Op(w))
        {
            case 4: return R(rs) + " == " + R(rt);
            case 5: return R(rs) + " != " + R(rt);
            case 6: return Sr(rs) + " <= 0";
            case 7: return Sr(rs) + " > 0";
            case 1: return (rt & 1) == 0 ? Sr(rs) + " < 0" : Sr(rs) + " >= 0";
        }
        throw new Exception("not a branch");
    }

    static uint Emit(Ctx x, uint a, List<string> o)
    {
        CurPc = a;
        uint w = x.M.W(a);
        string pc = H(a);
        if (IsBranch(w))
        {
            uint t = BTarget(a, w);
            bool link = Op(w) == 1 && Rt(w) >= 16;
            if (Always(w)) { o.Add(DelaySlot(x, a + 4)); o.Add(Go(x, t)); return 0; }
            o.Add("b = " + Cond(w) + ";");
            if (link) o.Add(Set(31, H(a + 8)));
            o.Add(DelaySlot(x, a + 4));
            if (link) o.Add("if (b) { " + Call(x, t, a + 8) + " }");
            else o.Add("if (b) { " + Go(x, t) + " }");
            return a + 8;
        }
        if (IsJ(w)) { o.Add(DelaySlot(x, a + 4)); o.Add(Go(x, JTarget(a, w))); return 0; }
        if (IsJal(w))
        {
            o.Add(DelaySlot(x, a + 4));
            o.Add(Set(31, H(a + 8)) + " " + Call(x, JTarget(a, w), a + 8));
            return a + 8;
        }
        if (IsJalr(w))
        {
            o.Add("t = " + R(Rs(w)) + ";");
            o.Add(DelaySlot(x, a + 4));
            if (Rd(w) != 0) o.Add(Set(Rd(w), H(a + 8)));
            o.Add(Spill() + "rr_call(c, t); RR_AFTER_CALL(" + H(a + 8) + ");" + FnPcBack(x) + Reload());
            x.Dyn++;
            return a + 8;
        }
        if (IsJr(w))
        {
            if (Rs(w) == 31 || x.F.RaCopies.Contains(Rs(w)))
            {
                o.Add("t = " + R(Rs(w)) + ";");
                o.Add(DelaySlot(x, a + 4));
                o.Add(Ret("t"));
                return 0;
            }
            o.Add("t = " + R(Rs(w)) + ";");
            o.Add(DelaySlot(x, a + 4));
            List<uint> tab;
            if (x.F.Tables.TryGetValue(a, out tab) && tab.Count > 0)
            {
                o.Add("switch (t) {");
                foreach (var tt in tab.Distinct()) o.Add("case " + H(tt) + ": " + Go(x, tt));
                o.Add("}");
            }
            o.Add(Spill() + "rr_jump(c, t); return;");
            x.Dyn++;
            return 0;
        }
        o.Add(FastMem(Simple(x, a, w)));
        return a + 4;
    }

    static void EmitFunc(Ctx x, RrFunc f)
    {
        x.F = f; x.Refs = new HashSet<uint>();

        HotRegs = !x.M.Overlay && HotArm.Contains(f.Start) && HotNative.Contains(f.Start);
        var used = new SortedSet<uint>();
        if (HotRegs)
        {
            var written = new SortedSet<uint>();
            foreach (var a in f.Code.Concat(f.Delay))
            {
                if (!x.M.In(a)) continue;
                uint w = x.M.W(a);
                foreach (var r in new[] { Rs(w), Rt(w), Rd(w), 31u }) if (r != 0) used.Add(r);
                int d = Dest(w);
                if (d > 0) written.Add((uint)d);
                if (IsJal(w) || IsJalr(w) || (Op(w) == 1 && Rt(w) >= 16)) written.Add(31);
            }
            SpillS = string.Concat(written.Select(r => "c->r[" + r + "] = r" + r + "; "));
            ReloadS = " " + string.Concat(used.Select(r => "r" + r + " = c->r[" + r + "]; "));
        }
        var body = new List<KeyValuePair<uint, List<string>>>();
        var addrs = f.Code.Where(a => !f.Delay.Contains(a) || IsTargetOfSomething(f, a)).ToList();
        for (int i = 0; i < addrs.Count; i++)
        {
            uint a = addrs[i];
            var o = new List<string>();
            uint next = Emit(x, a, o);
            uint nextEmitted = i + 1 < addrs.Count ? addrs[i + 1] : 0;
            if (next != 0 && next != nextEmitted) o.Add(Go(x, next));
            body.Add(new KeyValuePair<uint, List<string>>(a, o));
        }

        bool entryNotFirst = body.Count > 0 && body[0].Key != f.Start;
        if (entryNotFirst) x.Refs.Add(f.Start);
        var sb = x.Sb;
        int timed = x.M.Overlay ? -1 : Timed.IndexOf(f.Start);
        if (NameSuffix.Length > 0) timed = -1;
        string fname = Name(x.M, f.Start) + NameSuffix + (timed >= 0 ? "_body" : "");
        if (timed >= 0) sb.Append("static ");
        sb.Append(HotAttr(x.M, f.Start));

        sb.Append("void ").Append(fname).Append("(R3K *c)\n{\n    uint32_t t; int b; (void)t; (void)b;\n    const uint32_t ra0 = c->r[31]; (void)ra0;\n    rr_fn_pc = ")
          .Append(H(f.Start)).Append(";\n");
        if (HotRegs && used.Count > 0)
            sb.Append("    uint32_t ").Append(string.Join(", ", used.Select(r => "r" + r + " = c->r[" + r + "]"))).Append(";\n");
        if (entryNotFirst) sb.Append("    goto L_").Append(f.Start.ToString("X8")).Append(";\n");
        foreach (var kv in body)
        {
            if (x.Refs.Contains(kv.Key)) sb.Append("L_").Append(kv.Key.ToString("X8")).Append(":;\n");
            foreach (var s in kv.Value) if (s.Length > 0) sb.Append("    ").Append(s).Append('\n');
        }
        sb.Append("}\n\n");
        if (timed >= 0)
            sb.Append("void ").Append(Name(x.M, f.Start)).Append("(R3K *c) { uint32_t t0 = hw_sysclk(); ")
              .Append(fname).Append("(c); rr_timed[").Append(timed).Append("] += hw_sysclk() - t0; }\n\n");
        HotRegs = false;
    }

    static bool IsTargetOfSomething(RrFunc f, uint a)
    {

        return true;
    }

    public static HashSet<uint> Hot = new HashSet<uint>();
    public static HashSet<uint> HotArm = new HashSet<uint>();

    public static HashSet<uint> HotNative = new HashSet<uint>();

    public static HashSet<uint> HotMram = new HashSet<uint>();

    public static HashSet<uint> HotNw = new HashSet<uint>();

    public static bool NativeCheck;

    public static List<uint> Timed = new List<uint>();

    public static HashSet<string> HookKeep = new HashSet<string>();
    static string NameSuffix = "";
    static string HotAttr(RrModule m, uint s)
    {
        if (m.Overlay || !Hot.Contains(s) || NameSuffix.Length > 0) return "";
        if (HotMram.Contains(s)) return "RR_MRAM_ARM ";
        if (HotNw.Contains(s)) return HotArm.Contains(s) ? "RR_NWGEN_ARM " : "RR_NWGEN ";
        return HotArm.Contains(s) ? "RR_HOT_ARM " : "RR_HOT ";
    }

    public static Dictionary<string, string> Hooks = new Dictionary<string, string>();
    static string HookKey(RrModule m, uint a) { return m.Name + ":" + a.ToString("X8"); }

    public static string Generate(List<RrModule> mods, string outDir, int perFile)
    {
        var exe = mods.First(m => !m.Overlay);
        Directory.CreateDirectory(outDir);
        foreach (var old in Directory.GetFiles(outDir, "*.c")) File.Delete(old);
        var rep = new StringBuilder();
        var proto = new StringBuilder("// Generated by tools/Recomp.cs. Do not edit.\n#pragma once\n#include \"../rt/rr.h\"\n\n");
        foreach (var h in Hooks.Values.Distinct()) proto.Append("void ").Append(h).Append("(R3K *c);\n");
        foreach (var hk in Hooks.Keys)
        {
            var parts = hk.Split(':');
            var hm = mods.FirstOrDefault(mm => mm.Name == parts[0]);
            if (hm == null || !hm.Starts.Contains(Convert.ToUInt32(parts[1], 16)))
                throw new Exception("hook " + hk + " is not a function start");
        }
        var table = new StringBuilder("// Generated by tools/Recomp.cs. Do not edit.\n#include \"funcs.h\"\n\n");
        int fileNo = 0;
        foreach (var m in mods)
        {
            var x = new Ctx { M = m, Exe = exe };
            var starts = m.Starts.ToList();
            long insns = 0;
            for (int i = 0; i < starts.Count; i += perFile)
            {

                x.Sb = new StringBuilder("// Generated by tools/Recomp.cs. Do not edit.\n#pragma GCC optimize (\"Os\")\n#define RR_GEN 1\n#include \"funcs.h\"\n\n");
                foreach (var s in starts.Skip(i).Take(perFile))
                {
                    string hook;
                    if (Hooks.TryGetValue(HookKey(m, s), out hook))
                    {
                        x.Sb.Append("void ").Append(Name(m, s)).Append("(R3K *c) { rr_fn_pc = ").Append(H(s)).Append("; ").Append(hook).Append("(c); }\n\n");
                        if (HookKeep.Contains(HookKey(m, s)))
                        {
                            NameSuffix = "_orig";
                            EmitFunc(x, Explore(m, s));
                            NameSuffix = "";
                            proto.Append("void ").Append(Name(m, s)).Append("_orig(R3K *c);\n");
                        }
                        continue;
                    }
                    var f = Explore(m, s);
                    insns += f.Code.Count;
                    if (NativeCheck && !m.Overlay && HotArm.Contains(s) && HotNative.Contains(s) && HotNw.Contains(s))
                    {

                        NameSuffix = "_nat"; EmitFunc(x, f);
                        HotNative.Remove(s); NameSuffix = "_ref"; EmitFunc(x, Explore(m, s)); HotNative.Add(s);
                        NameSuffix = "";
                        x.Sb.Append("void ").Append(Name(m, s)).Append("(R3K *c) { rr_ncheck(c, ").Append(Name(m, s)).Append("_ref, ")
                            .Append(Name(m, s)).Append("_nat, ").Append(H(s)).Append("); }\n\n");
                        proto.Append("void ").Append(Name(m, s)).Append("_ref(R3K *c);\nvoid ").Append(Name(m, s)).Append("_nat(R3K *c);\n");
                        continue;
                    }
                    EmitFunc(x, f);
                }
                File.WriteAllText(Path.Combine(outDir, string.Format("code_{0:D3}.c", fileNo++)), x.Sb.ToString());
            }
            foreach (var s in starts)
                proto.Append(HotAttr(m, s)).Append("void ").Append(Name(m, s)).Append("(R3K *c);\n");
            string tab = "rr_tab_" + m.Prefix.TrimEnd('_').ToLowerInvariant();
            table.Append("static const rr_entry ").Append(tab).Append("[] = {\n");
            foreach (var s in starts) table.Append("    { ").Append(H(s)).Append(", ").Append(Name(m, s)).Append(" },\n");
            table.Append("};\n\n");
            rep.AppendFormat("{0,-10} base 0x{1:X8} size {2,7}  functions {3,5}  instructions {4,7}  dynamic jumps/calls {5,5}  unknown ops {6}\n",
                m.Name, m.Base, m.Text.Length, starts.Count, insns, x.Dyn, x.Unk);
        }
        table.Append("const rr_module rr_modules[] = {\n");
        foreach (var m in mods)
        {
            string tab = "rr_tab_" + m.Prefix.TrimEnd('_').ToLowerInvariant();
            table.AppendFormat("    {{ {0}, {1}, {{ {2}, {3}, {4}, {5} }}, {6}, sizeof {6} / sizeof {6}[0] }},\n",
                H(m.Base), H(m.End), H(m.W(m.Base)), H(m.W(m.Base + 4)), H(m.W(m.Base + 8)), H(m.W(m.Base + 12)), tab);
        }
        table.Append("};\nconst int rr_module_count = " + mods.Count + ";\n");
        table.Append("const int rr_overlay_first = 1;\n");
        File.WriteAllText(Path.Combine(outDir, "funcs.h"), proto.ToString());
        File.WriteAllText(Path.Combine(outDir, "table.c"), table.ToString());
        return rep.ToString();
    }
}
