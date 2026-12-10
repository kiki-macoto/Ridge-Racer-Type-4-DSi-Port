using System; using System.Runtime.InteropServices; using System.Collections.Generic;
public static class PsxMem {
    [StructLayout(LayoutKind.Sequential)] public struct MBI {
        public IntPtr BaseAddress, AllocationBase; public uint AllocationProtect; public IntPtr RegionSize;
        public uint State, Protect, Type; }
    [DllImport("kernel32.dll")] static extern IntPtr OpenProcess(uint a, bool i, int pid);
    [DllImport("kernel32.dll")] static extern bool ReadProcessMemory(IntPtr h, IntPtr a, byte[] b, IntPtr n, out IntPtr r);
    [DllImport("kernel32.dll")] static extern IntPtr VirtualQueryEx(IntPtr h, IntPtr a, out MBI m, IntPtr len);
    public static IntPtr Open(int pid) { return OpenProcess(0x0410, false, pid); }

    public static List<long> Find(IntPtr h, byte[] sig, long ramOffset) {
        var res = new List<long>(); long a = 0x10000; MBI m;
        while (VirtualQueryEx(h, (IntPtr)a, out m, (IntPtr)Marshal.SizeOf(typeof(MBI))) != IntPtr.Zero) {
            long b = (long)m.BaseAddress, n = (long)m.RegionSize;
            if (m.State == 0x1000 && (m.Protect & 0x66) != 0 && (m.Protect & 0x100) == 0 && n <= (64L << 20)) {
                var buf = new byte[n]; IntPtr r;
                if (ReadProcessMemory(h, (IntPtr)b, buf, (IntPtr)n, out r)) {
                    long got = (long)r;
                    for (long i = 0; i + sig.Length <= got; i += 4) {
                        int k = 0; while (k < sig.Length && buf[i + k] == sig[k]) k++;
                        if (k == sig.Length) res.Add(b + i - ramOffset);
                    }
                }
            }
            a = b + n; if (a <= b || a > 0x7FFFFFFFFFFFL) break;
        }
        return res;
    }
    public static byte[] Read(IntPtr h, long addr, int n) {
        var buf = new byte[n]; IntPtr r; ReadProcessMemory(h, (IntPtr)addr, buf, (IntPtr)n, out r); return buf; }
}
