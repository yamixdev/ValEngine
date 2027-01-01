// Background reading shares the machine with the game. A standalone run can use more cores.
static class WorkerBudget {
    public static int Count(int cores, int pending, bool background, string? requested) {
        var limit = int.TryParse(requested, out var n) && n > 0 ? Math.Clamp(n, 1, 16)
            : background ? Math.Clamp(cores / 2, 1, 5) : Math.Clamp(cores - 1, 1, 12);
        // Each child is a process, not a cheap work item; it must own at least one queue entry.
        return Math.Min(pending, limit);
    }
}
