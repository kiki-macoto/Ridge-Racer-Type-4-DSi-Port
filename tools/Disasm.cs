using System;
using System.Collections.Generic;
using System.Text;

public static class Rr4Dis
{
    static readonly string[] Reg = { "zero","at","v0","v1","a0","a1","a2","a3","t0","t1","t2","t3","t4","t5","t6","t7",
        "s0","s1","s2","s3","s4","s5","s6","s7","t8","t9","k0","k1","gp","sp","fp","ra" };
    static string R(uint n) { return Reg[n & 31]; }

    public static string One(uint pc, uint w)
    {
        uint op = w >> 26, rs = (w >> 21) & 31, rt = (w >> 16) & 31, rd = (w >> 11) & 31, sa = (w >> 6) & 31, fn = w & 63;
        short imm = (short)(w & 0xFFFF); uint u = w & 0xFFFF;
        uint bt = (uint)(pc + 4 + (imm << 2)), jt = ((pc + 4) & 0xF0000000) | ((w & 0x3FFFFFF) << 2);
        string mem(string m) { return string.Format("{0} {1}, {2}({3})", m, R(rt), imm, R(rs)); }
        switch (op)
        {
            case 0:
                switch (fn)
                {
                    case 0: return w == 0 ? "nop" : string.Format("sll {0}, {1}, {2}", R(rd), R(rt), sa);
                    case 2: return string.Format("srl {0}, {1}, {2}", R(rd), R(rt), sa);
                    case 3: return string.Format("sra {0}, {1}, {2}", R(rd), R(rt), sa);
                    case 4: return string.Format("sllv {0}, {1}, {2}", R(rd), R(rt), R(rs));
                    case 6: return string.Format("srlv {0}, {1}, {2}", R(rd), R(rt), R(rs));
                    case 7: return string.Format("srav {0}, {1}, {2}", R(rd), R(rt), R(rs));
                    case 8: return "jr " + R(rs);
                    case 9: return string.Format("jalr {0}, {1}", R(rd), R(rs));
                    case 12: return "syscall";
                    case 13: return "break";
                    case 16: return "mfhi " + R(rd);
                    case 17: return "mthi " + R(rs);
                    case 18: return "mflo " + R(rd);
                    case 19: return "mtlo " + R(rs);
                    case 24: return string.Format("mult {0}, {1}", R(rs), R(rt));
                    case 25: return string.Format("multu {0}, {1}", R(rs), R(rt));
                    case 26: return string.Format("div {0}, {1}", R(rs), R(rt));
                    case 27: return string.Format("divu {0}, {1}", R(rs), R(rt));
                }
                string[] alu = { "add","addu","sub","subu","and","or","xor","nor",null,null,"slt","sltu" };
                if (fn >= 32 && fn < 44 && alu[fn - 32] != null) return string.Format("{0} {1}, {2}, {3}", alu[fn - 32], R(rd), R(rs), R(rt));
                break;
            case 1:
                string[] rn = { "bltz", "bgez" };
                if (rt == 16) return string.Format("bltzal {0}, {1:X8}", R(rs), bt);
                if (rt == 17) return string.Format("bgezal {0}, {1:X8}", R(rs), bt);
                return string.Format("{0} {1}, {2:X8}", rn[rt & 1], R(rs), bt);
            case 2: return string.Format("j {0:X8}", jt);
            case 3: return string.Format("jal {0:X8}", jt);
            case 4: return string.Format("beq {0}, {1}, {2:X8}", R(rs), R(rt), bt);
            case 5: return string.Format("bne {0}, {1}, {2:X8}", R(rs), R(rt), bt);
            case 6: return string.Format("blez {0}, {1:X8}", R(rs), bt);
            case 7: return string.Format("bgtz {0}, {1:X8}", R(rs), bt);
            case 8: case 9: return string.Format("addiu {0}, {1}, {2}", R(rt), R(rs), imm);
            case 10: return string.Format("slti {0}, {1}, {2}", R(rt), R(rs), imm);
            case 11: return string.Format("sltiu {0}, {1}, {2}", R(rt), R(rs), imm);
            case 12: return string.Format("andi {0}, {1}, 0x{2:X}", R(rt), R(rs), u);
            case 13: return string.Format("ori {0}, {1}, 0x{2:X}", R(rt), R(rs), u);
            case 14: return string.Format("xori {0}, {1}, 0x{2:X}", R(rt), R(rs), u);
            case 15: return string.Format("lui {0}, 0x{1:X4}", R(rt), u);
            case 16: return rs == 0 ? string.Format("mfc0 {0}, ${1}", R(rt), rd) : rs == 4 ? string.Format("mtc0 {0}, ${1}", R(rt), rd) : "cop0 " + w.ToString("X8");
            case 18: return (rs & 16) != 0 ? "gte 0x" + (w & 0x1FFFFFF).ToString("X") : string.Format("{0}c2 {1}, ${2}", rs == 0 ? "mf" : rs == 2 ? "cf" : rs == 4 ? "mt" : "ct", R(rt), rd);
            case 32: return mem("lb"); case 33: return mem("lh"); case 34: return mem("lwl"); case 35: return mem("lw");
            case 36: return mem("lbu"); case 37: return mem("lhu"); case 38: return mem("lwr");
            case 40: return mem("sb"); case 41: return mem("sh"); case 42: return mem("swl"); case 43: return mem("sw"); case 46: return mem("swr");
            case 50: return string.Format("lwc2 ${0}, {1}({2})", rt, imm, R(rs));
            case 58: return string.Format("swc2 ${0}, {1}({2})", rt, imm, R(rs));
        }
        return ".word 0x" + w.ToString("X8");
    }

    public static List<uint> Xref(byte[] text, uint b, uint target)
    {
        var res = new List<uint>();
        int n = text.Length / 4;
        for (int i = 0; i < n; i++)
        {
            uint w = BitConverter.ToUInt32(text, i * 4);
            if ((w >> 26) != 15) continue;
            uint reg = (w >> 16) & 31, hi = (w & 0xFFFF) << 16;
            for (int k = 1; k <= 16 && i + k < n; k++)
            {
                uint x = BitConverter.ToUInt32(text, (i + k) * 4);
                uint op = x >> 26, rs = (x >> 21) & 31, rt = (x >> 16) & 31;
                if (rs == reg && (op == 9 || op == 13 || (op >= 32 && op <= 46)))
                {
                    uint v = op == 13 ? hi | (x & 0xFFFF) : (uint)(hi + (short)(x & 0xFFFF));
                    if (v == target) res.Add(b + (uint)(i + k) * 4);
                }
                if (rt == reg && op != 0 && !(op >= 40 && op <= 46)) break;
            }
        }
        return res;
    }
}
