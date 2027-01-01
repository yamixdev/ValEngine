// Background reading shares the machine with the game. A standalone run can use more cores.
static class WorkerBudget {
    public static int Count(int cores, int pending, bool background, string? requested, ulong freeBytes) {
        if (int.TryParse(requested, out var n) && n > 0) return Math.Min(pending, Math.Min(n, 16));
        // Above five automatic workers, require 2 GiB available per process. A failed query supplies zero.
        int memoryLimit = (int)Math.Clamp(freeBytes >> 31, 5UL, 12UL);
        int limit = background ? Math.Clamp(cores / 2, 1, 5) : Math.Clamp(cores - 1, 1, memoryLimit);
        // Each child is a process, not a cheap work item; it must own at least one queue entry.
        return Math.Min(pending, limit);
    }
}
