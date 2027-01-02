using CUE4Parse.UE4.Assets.Objects;

// What only the deathmatch has: where people start on each map, and what is seen and heard of the health a dead one leaves. Goes only to
// the local data folder.
sealed partial class Weapon {
    // "TRD2"; textures; materials; paints; maps: code and starts, each one with its feet, whether the match begins there and the ways it may
    // face; the paint of who has just come back: material, seconds it takes to come in and its numbers along them; effects; sounds, each voice
    // with how much its volume varies and its volume by distance, the ones of who comes back as another player hears them.
    static readonly string[] DeathmatchMaps = ["Ascent", "Bonsai", "Canyon", "Duality", "Foxtrot", "Infinity", "Jam", "Juliett", "Pitt", "Plummet",
        "Port", "Rook", "Triad"];
    static readonly string[] PackSounds = ["Play_Health_Pack_Creation", "Play_Health_Pack_Loop", "Play_Health_Pack_Pickup"];
    static readonly string[] BackSounds = ["Play_Respawn", "Play_Respawn_Invul_Loop", "Stop_Respawn_Invul_Loop"];

    public void Deathmatch(string output) {
        mats.Largest = 1024;
        const string mode = "/Game/GameModes/Deathmatch/";
        using var body = new MemoryStream();
        using var w = new BinaryWriter(body);
        w.Write(DeathmatchMaps.Length);
        foreach (var map in DeathmatchMaps) {
            var starts = new Map(game, map).FreeForAll();
            if (starts.Count(s => s.IsInitial) == 0) throw new InvalidDataException($"no deathmatch starts in {map}");
            Text(w, map);
            w.Write(starts.Count);
            foreach (var s in starts) {
                w.Write(s.Feet.X);
                w.Write(s.Feet.Y);
                w.Write(s.Feet.Z);
                w.Write(s.IsInitial ? 1 : 0);
                w.Write(s.Yaws.Length);
                foreach (var y in s.Yaws) w.Write(y);
            }
            Log.Step("Deathmatch starts", $"{map}: {starts.Count}, {starts.Count(s => s.IsInitial)} of them for the beginning");
        }
        WriteProtection(w, mode);
        var part = new Effects(game);
        void Add(string action, string from, string name, string point) {
            if (ParticleOf(from, name) is {} file) part.Newer(action, file, point, [0, 0, 0], [0, 0, 0, 1], [1, 1, 1], 0, 0);
            else throw new InvalidDataException($"effect of the health pack not found: {name} in {Brief(from)}");
        }
        Add("pack", mode + "GameObject_HealthPack", "VFX_HealthPack", "Root");
        w.Write(0);
        part.Write(w, Text, OfParticle, WriteMesh);
        w.Write(0);
        w.Write(0);
        w.Write(PackSounds.Length + BackSounds.Length);
        foreach (var name in PackSounds.Concat(BackSounds)) {
            var voices = new Sounds(game) { Surface = 0, Enemy = BackSounds.Contains(name) }.Voices(name).Where(v => v.Variants.Count > 0).ToList();
            if (voices.Count == 0) throw new InvalidDataException($"sound not found: {name}");
            Text(w, name);
            WriteVoices(w, voices);
            foreach (var v in voices) {
                w.Write(v.Quieter);
                w.Write(v.Louder);
                foreach (var g in v.Curve) w.Write(g);
            }
            Log.Step("Sound of the deathmatch", $"{name}: {string.Join(", ", voices.Select(v => $"{v.Variants.Max(x => x.Pcm.Length / (float)(x.Channels * x.Rate)):0.0} s at {v.Db:0.0} dB"))}");
        }
        var tmp = output + ".partial";
        using (var o = new BinaryWriter(File.Create(tmp))) {
            o.Write("TRD2"u8);
            Map.WriteMaterials(o, mats.Textures, allReady);
            Paints.Write(o, paints);
            o.Write(body.ToArray());
        }
        File.Move(tmp, output, true);
        foreach (var (k, n) in mats.Notices.Concat(original.Notices)) Log.Step("Notice", $"{k}: {n}");
        Log.Step("Deathmatch ready", $"{new FileInfo(output).Length / 1048576.0:0.0} MB in {output}");
    }

    // FXC_Spawn_Invulnerability: the whole body wears another material, whose Dissolve follows the curve of its timeline.
    void WriteProtection(BinaryWriter w, string mode) {
        const int frames = 31;
        var exports = game.LoadPackage(mode + "FXC_Spawn_Invulnerability").GetExports().ToArray();
        var lasts = exports.First(e => e.ExportType == "TimelineTemplate").GetOrDefault("TimelineLength", 0f);
        var keys = exports.First(e => e.ExportType == "CurveFloat").GetOrDefault<FStructFallback>("FloatCurve")
            .GetOrDefault<CUE4Parse.UE4.Objects.Engine.Curves.FRichCurveKey[]>("Keys", []);
        if (lasts <= 0 || keys.Length != 2) throw new InvalidDataException("the protection of who comes back changed");
        float Dissolve(float t) {
            var (a, b) = (keys[0], keys[1]);
            float all = b.Time - a.Time, x = Math.Clamp((t - a.Time) / all, 0, 1), y = 1 - x;
            return y * y * (1 + 2 * x) * a.Value + x * y * y * all * a.LeaveTangent + x * x * (3 - 2 * x) * b.Value - x * x * y * all * b.ArriveTangent;
        }
        var mat = allReady.Count;
        Material(mode + "mi_invulnerability_01.mi_invulnerability_01");
        if (paints[mat]?.Rebuild is not {} numbers) throw new InvalidDataException("the material of who comes back was not read");
        w.Write(mat);
        w.Write(lasts);
        w.Write(frames);
        w.Write(paints[mat]!.Stats.Length);
        foreach (var k in Enumerable.Range(0, frames))
            foreach (var n in numbers(new() { ["Dissolve"] = Dissolve(lasts * k / (frames - 1)) }, [])) w.Write(n);
        Log.Step("Protection of who comes back", $"{lasts} s, {paints[mat]!.Stats.Length} numbers");
    }
}
