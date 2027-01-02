using CUE4Parse.FileProvider;

// Reads again, one by one, files that are already there: what an update changed. The old one stays until the new one is whole, and for good if
// it cannot be read. The application follows the lines "REFRESHED" and "KEPT".
static class Refresh {
    public static int Files(DefaultFileProvider p, string data, IEnumerable<string> names) {
        data = Path.GetFullPath(data);
        // two processors, whatever each reading would take: the person is playing
        try { System.Diagnostics.Process.GetCurrentProcess().ProcessorAffinity = Environment.ProcessorCount > 2 ? 3 << Environment.ProcessorCount - 2 : 1; } catch (Exception) {}
        using var chunks = new Chunks.Writer();
        var failed = 0;
        foreach (var name in names)
            for (var turn = 0; ; turn++)
                try {
                    var file = Path.Combine(data, name.Replace('/', Path.DirectorySeparatorChar));
                    Console.WriteLine($"REFRESHING\t{name}");
                    if (One(p, data, file, name, chunks) != 0) throw new InvalidDataException("part of it could not be read");
                    Versions.Done(file);
                    Console.WriteLine($"REFRESHED\t{name}");
                    break;
                } catch (Exception e) when (turn < 2 && (e is IOException and not FileNotFoundException || e is UnauthorizedAccessException)) {
                    Thread.Sleep(500);  // the application was reading it at the time of the swap
                } catch (Exception e) {
                    failed++;
                    Console.WriteLine($"KEPT\t{name}\t{e.Message.ReplaceLineEndings(" ")}");
                    break;
                }
        return failed > 0 ? 1 : 0;
    }

    static int One(DefaultFileProvider p, string data, string file, string name, Chunks.Writer chunks) {
        var stem = Path.GetFileNameWithoutExtension(file);
        switch (name) {
            case "Game.hud": return Hud.Read(p, file);
            case "Sky.map": new Map(p, "Ascent").ConvertSky(file); return 0;
            case "Bot.bot": new Weapon(p).Bot(file); return 0;
            case "Spike.spike": new Weapon(p).Spike(file); return 0;
            case "Deathmatch.dm": new Weapon(p).Deathmatch(file); return 0;
            case "Impacts.fx": new Weapon(p).Impacts(file); return 0;
            case "Jett.abilities": new Weapon(p).Abilities("Wushu", file); return 0;
            case "WeaponStats.txt": return Stats.Table(p, file);
            case "surfaces/list.txt": return Weapon.Surfaces(p, data);
            case "banners/list.txt":
                KillBanners.Again = true;
                return KillBanners.Everything(p, data, null);
        }
        switch (name.Split('/')[0]) {
            case "hands": return Weapon.Hands(p, data, stem, true);
            case "agents": return Weapon.AgentBodies(p, data, stem, true);
            case "voices": return Weapon.Voices(p, data, stem, true);
            case "icons": return Icons.Everything(p, data, stem);
            case "skins":
                var l = Directory.GetFiles(data, "*.skins").SelectMany(File.ReadAllLines).Select(x => x.Split('\t'))
                    .FirstOrDefault(x => x.Length == 3 && x[1].EndsWith("/" + stem)) ?? throw new InvalidDataException("this skin is in no list");
                var wasSplit = Chunks.IsSplit(file);
                foreach (var q in Weapon.ConvertSkin(p, file, l[1], l[2])) if (wasSplit) chunks.Split(q, data);
                return 0;
        }
        if (name.EndsWith(".weapon")) {
            new Weapon(p, stem).ConvertAsset(file);
            new Weapon(p, stem).Catalog(Path.ChangeExtension(file, ".skins"));
        } else if (name.EndsWith(".map")) new Map(p, stem).ConvertAsset(file);
        else if (name.EndsWith(".amb")) new Map(p, stem).SaveAmbience(file);
        else throw new InvalidDataException("nothing reads this file");
        return 0;
    }
}
