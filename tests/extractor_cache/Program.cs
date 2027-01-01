using System.Runtime.InteropServices;
using System.Security.Cryptography;

static class Program {
    [DllImport("cabinet.dll", SetLastError = true)]
    static extern bool CreateDecompressor(uint type, IntPtr nothing, out IntPtr h);
    [DllImport("cabinet.dll", SetLastError = true)]
    static extern bool Decompress(IntPtr h, byte[] input, nuint length, [Out] byte[] output, nuint capacity, out nuint gave);
    [DllImport("cabinet.dll")]
    static extern bool CloseDecompressor(IntPtr h);

    static void Check(bool condition, string message) {
        if (!condition) throw new Exception(message);
    }

    static (HashSet<string> Ids, bool Compressed, bool Raw) RoundTrip(string file, string cache, byte[] original) {
        using var r = new BinaryReader(File.OpenRead(file));
        Check(r.ReadBytes(4).AsSpan().SequenceEqual(original.AsSpan(0, 4)), "Original header");
        Check(r.ReadBytes(4).AsSpan().SequenceEqual("JUNT"u8), "JUNT tag");
        int count = r.ReadInt32();
        Check(count > 0 && r.BaseStream.Length == 20L + 20L * count, "Exact manifest size");
        Check(r.ReadInt64() == original.Length, "Original length");

        int pos = 4;
        bool compressed = false, raw = false;
        var ids = new HashSet<string>();
        for (int i = 0; i < count; i++) {
            byte[] id = r.ReadBytes(16);
            int size = r.ReadInt32();
            Check(size > 0 && size <= (1 << 20) && size <= original.Length - pos, "Chunk bounds");
            string name = Convert.ToHexStringLower(id);
            ids.Add(name);
            byte[] stored = File.ReadAllBytes(Path.Combine(cache, "chunks", name[..2], name));
            byte[] decoded;
            if (stored.Length == size) {
                raw = true;
                decoded = stored;
            } else {
                compressed = true;
                Check(stored.Length > 0 && stored.Length < size, "Compressed chunk size");
                decoded = new byte[size];
                Check(CreateDecompressor(4, IntPtr.Zero, out var h), "CreateDecompressor");
                try {
                    // Independent decoder, fresh per chunk: chunk output cannot depend on earlier compressor use.
                    Check(Decompress(h, stored, (nuint)stored.Length, decoded, (nuint)decoded.Length, out var gave)
                          && gave == (nuint)size, "Independent Cabinet round-trip");
                } finally { CloseDecompressor(h); }
            }
            Check(SHA256.HashData(decoded).AsSpan(0, 16).SequenceEqual(id), "Content hash");
            Check(decoded.AsSpan().SequenceEqual(original.AsSpan(pos, size)), "Exact chunk data");
            pos += size;
        }
        Check(pos == original.Length && r.BaseStream.Position == r.BaseStream.Length, "Complete original contents");
        return (ids, compressed, raw);
    }

    static void CheckWorkerBudgets() {
        const ulong gib = 1UL << 30, ample = 32 * gib;
        Check(WorkerBudget.Count(32, 100, false, null, 0) == 5, "Memory query unavailable");
        Check(WorkerBudget.Count(32, 100, false, null, 12 * gib - 1) == 5, "Below sixth worker threshold");
        Check(WorkerBudget.Count(32, 100, false, null, 12 * gib) == 6, "Two GiB per worker");
        Check(WorkerBudget.Count(32, 100, false, null, ample) == 12, "Standalone CPU cap");
        Check(WorkerBudget.Count(32, 100, false, "7", 0) == 7, "Explicit override of automatic budget");
        Check(WorkerBudget.Count(12, 0, true, null, ample) == 0, "Empty queue");
        Check(WorkerBudget.Count(12, 1, false, null, ample) == 1, "Single task");
        Check(WorkerBudget.Count(1, 100, false, null, ample) == 1, "Single CPU");
        Check(WorkerBudget.Count(12, 100, true, null, ample) == 5, "12 CPUs background");
        Check(WorkerBudget.Count(12, 100, false, null, ample) == 11, "12 CPUs foreground");
        Check(WorkerBudget.Count(12, 100, false, "3", ample) == 3, "Explicit override");
        Check(WorkerBudget.Count(12, 100, true, "7", ample) == 7, "Explicit background override");
        Check(WorkerBudget.Count(32, 100, false, "99", ample) == 16, "Explicit override limit");
        Check(WorkerBudget.Count(12, 2, false, "16", ample) == 2, "Override capped by tasks");
        Check(WorkerBudget.Count(12, 100, false, "0", ample) == 11, "Invalid zero override");
        Check(WorkerBudget.Count(12, 100, false, "invalid", ample) == 11, "Non-numeric override");
    }

    static void Main() {
        CheckWorkerBudgets();
        Check(OperatingSystem.IsWindows(), "Cabinet tests require Windows");
        string cache = Path.Combine(Path.GetTempPath(), "valengine-cache-tests-" + Guid.NewGuid().ToString("N"));
        string skins = Path.Combine(cache, "skins");
        Directory.CreateDirectory(skins);
        try {
            var repeated = new byte[(2 << 20) + 37];
            "TEST"u8.CopyTo(repeated);
            repeated.AsSpan(4).Fill(42);
            var random = new byte[(2 << 20) + 91];
            new Random(412).NextBytes(random);
            "TEST"u8.CopyTo(random);

            string first = Path.Combine(skins, "first.weapon");
            string second = Path.Combine(skins, "second.weapon");
            File.WriteAllBytes(first, repeated);
            File.WriteAllBytes(second, random);
            using (var chunks = new Chunks.Writer()) {
                chunks.Split(first, cache);
                chunks.Split(second, cache);
                var manifest = File.ReadAllBytes(first);
                chunks.Split(first, cache);
                Check(File.ReadAllBytes(first).AsSpan().SequenceEqual(manifest), "Idempotent split");
            }
            var a = RoundTrip(first, cache, repeated);
            var b = RoundTrip(second, cache, random);
            Check(a.Compressed, "Repeated data compressed");
            Check(b.Raw, "Incompressible data stored raw");

            // Two independent sequential writers share a fresh set of chunk IDs simultaneously.
            var shared = (byte[])random.Clone();
            shared.AsSpan(4).Fill(57);
            var twin = (byte[])shared.Clone();
            "COPY"u8.CopyTo(twin);
            string third = Path.Combine(skins, "third.weapon");
            string fourth = Path.Combine(skins, "fourth.weapon");
            File.WriteAllBytes(third, shared);
            File.WriteAllBytes(fourth, twin);
            using var start = new Barrier(2);
            void Split(string file) {
                using var writer = new Chunks.Writer();
                Check(start.SignalAndWait(TimeSpan.FromSeconds(15)), "Concurrent writers started");
                writer.Split(file, cache);
            }
            Task.WaitAll(Task.Factory.StartNew(() => Split(third), TaskCreationOptions.LongRunning),
                Task.Factory.StartNew(() => Split(fourth), TaskCreationOptions.LongRunning));
            var c = RoundTrip(third, cache, shared);
            var d = RoundTrip(fourth, cache, twin);
            Check(c.Ids.SetEquals(d.Ids), "Identical payloads deduplicate regardless of header");
            var expected = a.Ids.Union(b.Ids).Union(c.Ids).ToHashSet();
            var actual = Directory.GetFiles(Path.Combine(cache, "chunks"), "*", SearchOption.AllDirectories)
                .Select(path => Path.GetFileName(path)!).ToArray();
            Check(actual.Length == expected.Count && expected.SetEquals(actual), "Unique chunks, no temporary files");
            Check(Directory.GetFiles(skins).Length == 4, "No temporary manifests");
            Console.WriteLine("Extractor cache and worker budget checks passed.");
        } finally { Directory.Delete(cache, true); }
    }
}
