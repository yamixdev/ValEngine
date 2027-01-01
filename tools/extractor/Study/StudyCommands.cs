using FStructFallback = CUE4Parse.UE4.Assets.Objects.FStructFallback;
using CUE4Parse.UE4.Assets.Exports.Engine;
using CUE4Parse.UE4.Objects.Engine;
using CUE4Parse.FileProvider;

// Commands to study the game files; the application does not use them.
static class StudyCommands {
    public static int Run(DefaultFileProvider p, string[] args) {
        if (args[0] == "search")
            foreach (var f in p.Files.Keys.Where(k => args.Skip(1).All(a => k.Contains(a, StringComparison.OrdinalIgnoreCase)))
                .OrderBy(k => k).Take(200000))
                Console.WriteLine(f);
        if (args[0] == "types") {
            // study: fields of each engine type. types <expression> [fields]
            var rt = new System.Text.RegularExpressions.Regex(args[1], System.Text.RegularExpressions.RegexOptions.IgnoreCase);
            foreach (var (k, v) in p.MappingsContainer!.MappingsForGame.Types) {
                var l = v.Properties.Values.Select(x => x.Name + ":" + x.MappingType.Type).Distinct().ToArray();
                if (rt.IsMatch(k)) Console.WriteLine($"TYPE {k} < {v.SuperType}: {string.Join(" ", l)}");
                else if (args.Length > 2)
                    foreach (var x in l.Where(x => rt.IsMatch(x))) Console.WriteLine($"FIELD {k}.{x}");
            }
            return 0;
        }
        if (args[0] == "blends")
            // study: blend in and out times of each montage, without opening weapon by weapon. blends <expression>
            {
                var rm = new System.Text.RegularExpressions.Regex(args[1], System.Text.RegularExpressions.RegexOptions.IgnoreCase);
                var ms = new System.Collections.Concurrent.ConcurrentBag<string>();
                Parallel.ForEach(p.Files.Keys.Where(k => k.EndsWith("_Montage.uasset", StringComparison.OrdinalIgnoreCase)
                    && rm.IsMatch(k)), new ParallelOptions { MaxDegreeOfParallelism = 4 }, k => {
                    try {
                        foreach (var e in p.LoadPackage(k).GetExports().Where(e => e.ExportType == "AnimMontage")) {
                            float T(string n) => e.GetOrDefault<FStructFallback>(n)?.GetOrDefault("BlendTime", .25f) ?? .25f;
                            ms.Add(
                                $"{T("BlendIn"):0.###}/{T("BlendOut"):0.###}/{e.GetOrDefault("BlendOutTriggerTime", -1f):0.###}\t{e.Name}");
                        }
                    } catch (Exception x) { ms.Add("FAILED\t" + k + " " + x.Message); }
                });
                foreach (var m in ms.Order()) Console.WriteLine(m);
                return 0;
            }
        if (args[0] == "priorities")
            // study: drawing priority and depth mode each material declares itself. priorities <expression>
            {
                var rm = new System.Text.RegularExpressions.Regex(args[1], System.Text.RegularExpressions.RegexOptions.IgnoreCase);
                var ms = new System.Collections.Concurrent.ConcurrentBag<string>();
                Parallel.ForEach(p.Files.Keys.Where(k => k.EndsWith(".uasset") && rm.IsMatch(k)),
                    new ParallelOptions { MaxDegreeOfParallelism = 6 }, k => {
                    try {
                        foreach (var m in p.LoadPackage(k).GetExports().OfType<CUE4Parse.UE4.Assets.Exports.Material.UMaterialInterface>()) {
                            var o = m.GetOrDefault<FStructFallback>("BasePropertyOverrides") ?? (CUE4Parse.UE4.Assets.Exports.IPropertyHolder)m;
                            var l = o.Properties.Where(x => x.Name.Text.Contains("SortPriority") || x.Name.Text.Contains("DepthMode")
                                || x.Name.Text == "BlendMode").Select(x => $"{x.Name.Text}={x.Tag?.GenericValue}").ToArray();
                            if (l.Length > 0) ms.Add($"{k.Split('/')[^1][..^7]}\t{string.Join(" ", l)}\t{k}");
                        }
                    } catch {}
                });
                foreach (var m in ms.Order()) Console.WriteLine(m);
                return 0;
            }
        if (args[0] == "banners")
            // study: notify types of the montages and their fields. notifies <expression> [type: shows one by one]
            {
                var rm = new System.Text.RegularExpressions.Regex(args[1], System.Text.RegularExpressions.RegexOptions.IgnoreCase);
                var ms = new System.Collections.Concurrent.ConcurrentBag<(string C, string L)>();
                Parallel.ForEach(p.Files.Keys.Where(k => k.EndsWith("_Montage.uasset", StringComparison.OrdinalIgnoreCase)
                    && rm.IsMatch(k)), new ParallelOptions { MaxDegreeOfParallelism = 4 }, k => {
                    try {
                        foreach (var e in p.LoadPackage(k).GetExports().Where(e => e.ExportType == "AnimMontage"))
                            foreach (var n in e.GetOrDefault<FStructFallback[]>("Notifies", [])) {
                                var no = n.GetOrDefault<CUE4Parse.UE4.Objects.UObject.FPackageIndex>("NotifyStateClass") is {
                                    IsNull: false } q ? q : n.GetOrDefault<CUE4Parse.UE4.Objects.UObject.FPackageIndex>("Notify");
                                var ob = no?.Load();
                                ms.Add((ob?.ExportType ?? "name:" + n.GetOrDefault<CUE4Parse.UE4.Objects.UObject.FName>("NotifyName")
                                    .Text, $"{e.Name} {n.GetOrDefault<float>("LinkValue"):0.00}+{n.GetOrDefault<float>("Duration"):0.00} "
                                    + string.Join(" ", ob?.Properties.Select(x => x.Name.Text + "=" + x.Tag?.GenericValue) ?? [])));
                            }
                    } catch {}
                });
                if (args.Length > 2)
                    foreach (var m in ms.Where(x => x.C.Contains(args[2], StringComparison.OrdinalIgnoreCase)).Select(x => x.L).Order())
                        Console.WriteLine(m);
                else
                    foreach (var g in ms.GroupBy(x => x.C).OrderByDescending(g => g.Count()))
                        Console.WriteLine($"{g.Count()}\t{g.Key}\t{g.First().L}");
                return 0;
            }
        if (args[0] == "fields")
            // study: which fields the main files declare. fields <expression> [field: shows the values]
            {
                var rm = new System.Text.RegularExpressions.Regex(args[1], System.Text.RegularExpressions.RegexOptions.IgnoreCase);
                var ms = new System.Collections.Concurrent.ConcurrentBag<(string C, string A, string V)>();
                string Ver(object? v) => v switch { CUE4Parse.UE4.Assets.Objects.UScriptArray l => "[" + string.Join(", ",
                    l.Properties.Select(x => Ver(x.GenericValue))) + "]", CUE4Parse.UE4.Objects.UObject.FPackageIndex i => i.IsNull
                    ? "nothing" : i.ResolvedObject?.Name.Text ?? "?", CUE4Parse.UE4.Objects.UObject.FSoftObjectPath f =>
                    f.AssetPathName.Text.Split('.')[^1], null => "nothing", _ => v.ToString() ?? "" };
                Parallel.ForEach(p.Files.Keys.Where(k => k.EndsWith(".uasset") && rm.IsMatch(k)),
                    new ParallelOptions { MaxDegreeOfParallelism = 4 }, k => {
                    try {
                        foreach (var e in p.LoadPackage(k).GetExports().Where(e => e.Name.StartsWith("Default__")))
                            foreach (var x in e.Properties)
                                ms.Add((x.Name.Text, k.Split('/')[^1][..^7], Ver(x.Tag?.GenericValue)));
                    } catch {}
                });
                if (args.Length > 2)
                    foreach (var m in ms.Where(x => x.C.Contains(args[2], StringComparison.OrdinalIgnoreCase)).OrderBy(x => x.A))
                        Console.WriteLine($"{m.A}\t{m.C}\t{m.V}");
                else
                    foreach (var g in ms.GroupBy(x => x.C).OrderByDescending(g => g.Count()))
                        Console.WriteLine($"{g.Count()}\t{g.Key}\t{g.First().A}: {g.First().V}");
                return 0;
            }
        if (args[0] == "components") {
            // study: component classes of the effects whose path matches, with one example of each. components <expression>
            var rc = new System.Text.RegularExpressions.Regex(args[1], System.Text.RegularExpressions.RegexOptions.IgnoreCase);
            var cs = new System.Collections.Concurrent.ConcurrentBag<(string C, string A)>();
            Parallel.ForEach(p.Files.Keys.Where(k => k.EndsWith(".uasset") && rc.IsMatch(k)),
                new ParallelOptions { MaxDegreeOfParallelism = 4 }, k => {
                try {
                    foreach (var e in p.LoadPackage(k).GetExports().Where(e => e.Name.EndsWith("_GEN_VARIABLE")))
                        cs.Add((e.ExportType, k.Split('/')[^1][..^7]));
                } catch {}
            });
            foreach (var g in cs.GroupBy(x => x.C).OrderByDescending(g => g.Count()))
                Console.WriteLine($"{g.Count()}\t{g.Key}\t{string.Join(' ', g.Select(x => x.A).Distinct().Order().Take(4))}");
            return 0;
        }
        if (args[0] == "parents")
            foreach (var a in args.Skip(1)) {
                // study: inheritance of a main file
                var o = p.LoadPackage(a).GetExports().First(e => e.Name.StartsWith("Default__"));
                for (CUE4Parse.UE4.Assets.Exports.UObject? q = o; q != null; q = q.Template?.Load())
                    Console.WriteLine($"{q.Owner?.Name}: {string.Join(", ", q.Properties.Select(x => x.Name.Text))}");
                Console.WriteLine("--");
            }
        if (args[0] == "enum")
            foreach (var a in args.Skip(1))
                foreach (var (k, v) in p.MappingsContainer!.MappingsForGame.Enums)
                    if (k.Contains(a, StringComparison.OrdinalIgnoreCase))
                        // study: names of an engine list. enum <part of the name>
                        Console.WriteLine($"{k}: {string.Join(" ", v.Select(x => $"{x.Key}={x.Value}"))}");
        if (args[0] == "unmirrored") {
            // study: effects that the left hand does not mirror, or mirrors back. unmirrored <part of the path>
            foreach (var k in p.Files.Keys.Where(k => k.EndsWith(".uasset") && k.Contains(args[1], StringComparison.OrdinalIgnoreCase)
                && k.Contains("FXC_", StringComparison.OrdinalIgnoreCase)).AsParallel().WithDegreeOfParallelism(6))
                try {
                    foreach (var e in p.LoadPackage(k).GetExports())
                        if (e.Properties.FirstOrDefault(x => x.Name.Text == "IgnoreLeftHandedModeMirroring") is { } q)
                            Console.WriteLine($"{q.Tag?.GenericValue} {e.Name} {Stats.Package(e.GetOrDefault<object>("Template1P"))} <- {k}");
                } catch {}
            return 0;
        }
        if (args[0] == "probes")
            foreach (var a in args.Skip(1))
                Study.Probes(p, a);  // study: light recorded in the map's air, the one that lights weapons and people
        if (args[0] == "swaps")
            // study: effects each skin puts in place of the common ones, with the parts of each. swaps <skin>...
            foreach (var s in args.Skip(1)) {
                Console.WriteLine("## " + s);
                var already = new HashSet<string>();
                foreach (var o in Stats.Inheritance(Stats.Standard(p, s)))
                    if (o.TryGetValue<CUE4Parse.UE4.Assets.Objects.UScriptMap>(out var map, "EffectContainerOverrides"))
                        foreach (var (k, v) in map.Properties)
                            if (v?.GenericValue is CUE4Parse.UE4.Objects.UObject.FPackageIndex fx
                                && fx.ResolvedObject?.Package?.Name is {} where && already.Add(k.GenericValue?.ToString() ?? ""))
                                Console.WriteLine($"{Study.Text(k.GenericValue).Split('.')[0]} -> {where}");
            }
        if (args[0] == "parts")
            // study: parts of each effect, with inheritance up to the common effect. parts <effect>...
            foreach (var a in args.Skip(1)) {
                Console.WriteLine("== " + a);
                var vi = new HashSet<string>();
                foreach (var o in Stats.Inheritance(Stats.Standard(p, a)))
                    foreach (var e in o.Owner?.GetExports() ?? [])
                        if (
                            e.ExportType is not (
                            "Function" or "SCS_Node" or "BlueprintGeneratedClass" or "SimpleConstructionScript" or "InheritableComponentHandler" or "TimelineTemplate")
                            && vi.Add(e.Name))
                            Console.WriteLine(
                                $"  {o.Owner!.Name[(o.Owner.Name.LastIndexOf('/') + 1)..]}: {e.ExportType} {e.Name}: {string.Join(", ", e.Properties.Take(9).Select(q => q.Name.Text + "=" + Study.Text(q.Tag?.GenericValue)))}");
            }
        if (args[0] == "summary")
            foreach (var a in args.Skip(1)) Types.Summarize(p, a);
        if (args[0] == "json" && Environment.GetEnvironmentVariable("EXTRACTOR_LOGIC") == "1")
            p.ReadScriptData = true;  // study: also shows the blueprints' logic
        if (args[0] == "json")
            foreach (var e in p.LoadPackage(args[1]).GetExports())
                Console.WriteLine(Newtonsoft.Json.JsonConvert.SerializeObject(e, Newtonsoft.Json.Formatting.Indented));
        if (args[0] == "sounds") new Sounds(p).ListAll(args.Skip(2), args[1]);
        if (args[0] == "arms") Weapon.StudyArms(p);  // study: what moves on the arms of each agent
        if (args[0] == "nodes")  // study: every node of an animation program, with what feeds it
            foreach (var a in args.Skip(1)) {
                var g = new Graph(p, a);
                for (var i = 0; i < g.Nodes.Count; i++)
                    if (g.Nodes[i] is {} n) Console.WriteLine($"{i} {n.Name} {string.Join(" ", n.Data.Properties.Select(q => $"{q.Name.Text}={Study.T(q.Tag?.GenericValue)}"))}");
            }
        if (args[0] == "graphs")
            // study: how each skin (.skins lists) assembles the weapon's animation
            {
                var seen = new Dictionary<string, string>();
                foreach (var skin in Directory.GetFiles(args[1], "*.skins").SelectMany(File.ReadAllLines).Select(l => l.Split('\t')[2])
                    .Distinct())
                    try {
                        var c = Stats.Inheritance(Stats.Standard(p, skin));
                        string C(string n) => Stats.Package(Stats.Value(c, n)) is {} x ? x[(x.LastIndexOf('/') + 1)..] : "-";
                        var g = Stats.Package(Stats.Value(c, "Weapon Cosmetic AnimGraph"));
                        var g1 = Stats.Package(Stats.Value(c, "Weapon AnimGraph"));
                        foreach (var q in new[] { g, g1 })
                            if (q != null && !seen.ContainsKey(q))
                                try {
                                    var gr = new Graph(p, q);
                                    seen[q] = gr.Show(gr.Nodes.FindIndex(n => n?.Type == "Root"));
                                } catch (Exception e) { seen[q] = "FAILED " + e.Message; }
                        Console.WriteLine(
                            $"SKIN\t{skin[(skin.LastIndexOf('/') + 1)..]}\t{C("Weapon 1P")}\t{C("Weapon 1P Cosmetic")}\t{C("Weapon AnimGraph")}\t{C("Weapon Cosmetic AnimGraph")}\t{string.Join(",", c.SelectMany(o => o.Properties).Select(x => x.Name.Text).Distinct().Where(x => x.Contains("nim")))}");
                        foreach (var m in new[] { "Character 1P AnimationOverridesMap", "Character 1P Animation Altmode Overrides Map",
                            "Gun 1P Animation Overrides Map", "Cosmetic Gun 1P Animation Overrides Map",
                            "Cosmetic Gun 1P Animation Altmode Overrides Map" })
                            if (Stats.Value(c, m) is CUE4Parse.UE4.Assets.Objects.UScriptMap mp)
                                Console.WriteLine(
                                    $"MAP\t{skin[(skin.LastIndexOf('/') + 1)..]}\t{m}\t{string.Join(" ", mp.Properties.Select(x => x.Key.GenericValue + "=" + (Stats.Package(x.Value?.GenericValue) is { } y ? y[(y.LastIndexOf('/') + 1)..] : x.Value?.GenericValue)))}");
                    } catch (Exception e) { Console.WriteLine($"SKIN\t{skin}\tFALHA {e.Message}"); }
                foreach (var (k, v) in seen) Console.WriteLine($"GRAPH\t{k[(k.LastIndexOf('/') + 1)..]}\t{v}");
            }
        if (args[0] == "lines") {
            if (args[1].StartsWith("/"))
                foreach (var a in args.Skip(1)) {
                    Console.WriteLine("+ " + a);
                    foreach (var m in new Lines(p).Read(a))
                        Console.WriteLine(
                            $"  {m.Who}:{m.Material} {m.Parameter} {m.Duration:0.00}s 0={string.Join(",", m.Value(0))} middle={string.Join(",", m.Value(m.Duration / 2))} end={string.Join(",", m.Value(m.Duration))}");
                }
            else new Lines(p).Count(int.Parse(args[1]), int.Parse(args[2]));
        }
        if (args[0] == "effects") new Effects(p).Count();
        if (args[0] == "vertsm") {
            // study: vertices of an effect model
            var sm = p.LoadPackageObject<CUE4Parse.UE4.Assets.Exports.StaticMesh.UStaticMesh>(args[1]).RenderData!.LODs![0];
            for (var i = 0; i < sm.PositionVertexBuffer!.Verts.Length; i++)
                Console.WriteLine(
                    $"{i} {sm.PositionVertexBuffer.Verts[i]} uv {string.Join(" ", sm.VertexBuffer!.UV[i].UV.Select(u => $"{u.U:0.###},{u.V:0.###}"))} color {(sm.ColorVertexBuffer?.Data is { Length: > 0 } cd && i < cd.Length ? cd[i].ToString() : "-")}");
            return 0;
        }
        if (args[0] == "places") {
            // study: where and how the effects of an FXC spawn, with EXTRACTOR_LOGIC=3
            var fxl = new Effects(p);
            foreach (var a in args.Skip(1)) fxl.Read("sight", a);
            using var nothing = new BinaryWriter(Stream.Null);
            fxl.Write(nothing, (_, _) => {}, (_, _, _) => 0, (_, _, _) => {});
            return 0;
        }
        if (args[0] == "meshes") new Effects(p).Meshes(args.Skip(1));
        if (args[0] == "programs")
            foreach (var m in args.Skip(2)) new Paints(p, new Materials(p) { OfWeapon = true }).StudyMeshes(args[1], m);
        if (args[0] == "equipped")
            foreach (var k in p.Files.Keys.Where(k => k.Contains("/Equippables/Guns/", StringComparison.OrdinalIgnoreCase)
                && k.EndsWith(".uasset") && k.Contains("WhileEquipped", StringComparison.OrdinalIgnoreCase)).AsParallel()
                .WithDegreeOfParallelism(4))
                try {
                    var pk = p.LoadPackage("/Game" + k["ShooterGame/Content".Length..^7]);
                    foreach (var e in pk.GetExports().Where(e => e.ExportType.Contains("PlayAnimation")))
                        Console.WriteLine(
                            $"PLAYS {pk.Name[(pk.Name.LastIndexOf('/') + 1)..]} {e.ExportType} {string.Join(" ", e.Properties.Select(x => x.Name.Text + "=" + (Stats.Package(x.Tag?.GenericValue) is { } y ? y[(y.LastIndexOf('/') + 1)..] : x.Tag?.GenericValue)))}");
                    Console.WriteLine(
                        $"TYPES {string.Join(",", pk.GetExports().Select(e => e.ExportType).Where(t => t.StartsWith("Comp_")).Distinct().Order())}");
                } catch (Exception e) { Console.WriteLine("FAILED " + k + e.Message); }
        if (args[0] == "natives") {
            // study: the game's own functions that the blueprints call (they do not appear in the name list)
            var rx = new System.Text.RegularExpressions.Regex(args[1], System.Text.RegularExpressions.RegexOptions.IgnoreCase);
            var folder = Environment.GetEnvironmentVariable("EXTRACTOR_FOLDER") ?? "/Equippables/";
            var from = new System.Collections.Concurrent.ConcurrentDictionary<string,
                System.Collections.Concurrent.ConcurrentBag<string>>();
            foreach (var k in p.Files.Keys.Where(k => k.Contains(folder, StringComparison.OrdinalIgnoreCase) && k.EndsWith(".uasset"))
                .AsParallel().WithDegreeOfParallelism(6))
                try {
                    if (p.TryLoadPackage(k[..^7], out var pk) && pk is CUE4Parse.UE4.Assets.IoPackage io)
                        foreach (var i in io.ImportMap)
                            if (i.IsScriptImport && io.ResolveObjectIndex(i)?.Name.Text is {} n && rx.IsMatch(n))
                                from.GetOrAdd(n, _ => []).Add(k.Split('/')[^1][..^7]);
                } catch {}
            foreach (var (n, l) in from.OrderBy(x => x.Key))
                Console.WriteLine(
                    $"{n} ({l.Count}): {string.Join(' ', l.Order().Take(int.TryParse(args.ElementAtOrDefault(2), out var count) ? count : 9))}");
            return 0;
        }
        if (args[0] == "whosays") {
            // study: packages that mention a name (parameter, function)
            var al = args.Skip(1).ToHashSet(StringComparer.OrdinalIgnoreCase);
            var folder = Environment.GetEnvironmentVariable("EXTRACTOR_FOLDER") ?? "/Equippables/";
            foreach (var k in p.Files.Keys.Where(k => k.Contains(folder, StringComparison.OrdinalIgnoreCase) && k.EndsWith(".uasset"))
                .AsParallel().WithDegreeOfParallelism(6))
                try {
                    if (p.TryLoadPackage("/Game" + k["ShooterGame/Content".Length..^7], out var pk))
                        foreach (var q in pk.NameMap)
                            if (q.Name is {} n && al.Contains(n)) Console.WriteLine($"{n} <- {pk.Name}");
                } catch {}
            return 0;
        }
        if (args[0] == "whouses") {
            var al = args.Skip(1).ToHashSet(StringComparer.OrdinalIgnoreCase);
            var folder = Environment.GetEnvironmentVariable("EXTRACTOR_FOLDER") ?? "/Equippables/Guns/";
            foreach (var k in p.Files.Keys.Where(k => k.Contains(folder, StringComparison.OrdinalIgnoreCase) && k.EndsWith(".uasset"))
                .AsParallel().WithDegreeOfParallelism(4))
                try {
                    if (p.TryLoadPackage("/Game" + k["ShooterGame/Content".Length..^7], out var pk)
                        && pk is CUE4Parse.UE4.Assets.IoPackage io)
                        foreach (var q in io.ImportedPackages.Value)
                            if (q?.Name is {} n && al.Contains(n[(n.LastIndexOf('/') + 1)..]))
                                Console.WriteLine($"{n[(n.LastIndexOf('/') + 1)..]} <- {io.Name}");
                } catch {}
        }
        if (args[0] == "curves")
            // study: which first person animations bring curves that turn off sway, springs or arm
            {
                var found = new System.Collections.Concurrent.ConcurrentBag<string>();
                var rx = new System.Text.RegularExpressions.Regex(args[1], System.Text.RegularExpressions.RegexOptions.IgnoreCase);
                var total = 0;
                Parallel.ForEach(p.Files.Keys.Where(k => k.EndsWith(".uasset") && rx.IsMatch(k)),
                    new ParallelOptions { MaxDegreeOfParallelism = 4 }, k => {
                    try {
                        foreach (var e in p.LoadPackage(k).GetExports()) {
                            var l = new List<string>();
                            if (e.ExportType == "AnimSequence" && e is CUE4Parse.UE4.Assets.Exports.Animation.UAnimSequence s) {
                                Interlocked.Increment(ref total);
                                l.AddRange(s.CompressedCurveNames?.Select(c => c.DisplayName.Text) ?? []);
                            } else if (e.ExportType == "AnimMontage") {
                                Interlocked.Increment(ref total);
                                foreach (var c in e.GetOrDefault<FStructFallback>("RawCurveData")?.GetOrDefault<FStructFallback[]>(
                                    "FloatCurves", []) ?? [])
                                    l.Add(c.GetOrDefault<CUE4Parse.UE4.Objects.UObject.FName>("CurveName").Text + "[" + string.Join(" ",
                                        (c.GetOrDefault<FStructFallback>(
                                        "FloatCurve")?.GetOrDefault<CUE4Parse.UE4.Objects.Engine.Curves.FRichCurveKey[]>("Keys", [])
                                        ?? []).Select(q => $"{q.Time:0.##}={q.Value:0.##}")) + "]");
                            }
                            if (l.Count > 0)
                                found.Add(e.ExportType[4..] + " " + e.Name + ": " + string.Join(", ", l.Distinct()));
                        }
                    } catch {}
                });
                Console.WriteLine("total " + total);
                foreach (var l in found.Order()) Console.WriteLine(l);
                return 0;
            }
        if (args[0] == "nodes")
            foreach (var k in p.Files.Keys.Where(k => k.EndsWith(".uasset")
                && args.Skip(1).Any(a => k.EndsWith("/" + a + ".uasset", StringComparison.OrdinalIgnoreCase)))) {
                var g = new Graph(p, "/Game" + k["ShooterGame/Content".Length..^7]);
                Console.WriteLine("== " + g.Name + " " + g.Show(g.Nodes.FindIndex(n => n?.Type == "Root")));
                foreach (var n in g.Nodes)
                    if (n != null
                        && n.Type is "ModifyBone" or "RigidBody" or "KawaiiPhysics" or "ApplyAdditive" or "SequencePlayer" or "SequenceEvaluator" or "BlendListByBool")
                        Console.WriteLine("  " + n!.Type + " " + string.Join(" ",
                            n.Data.Properties.Select(x => x.Name.Text + "="
                            + (x.Tag?.GenericValue is CUE4Parse.UE4.Assets.Objects.FScriptStruct { StructType: FStructFallback q }
                            ? "{" + string.Join(",", q.Properties.Select(y => y.Name.Text + ":" + y.Tag?.GenericValue)) + "}"
                            : x.Tag?.GenericValue))));
            }
        if (args[0] == "tracers")
            // study: every tracer, with its numbers and the emitters of its effect. tracers <expression>
            foreach (var k in p.Files.Keys.Where(k => k.EndsWith(".uasset") && k.Contains("/Equippables/")
                && System.Text.RegularExpressions.Regex.IsMatch(k, args[1])).Order())
                try {
                    var c = Stats.Inheritance(Stats.Standard(p, k[..^7]));
                    if (Tracers.Read(c) is not {} t) continue;
                    var root = c[^1].Class?.Name;
                    Console.WriteLine($"TRACER {k[(k.LastIndexOf('/') + 1)..^7]} root {root} {string.Join(" ", t.Effects)} {t} [{string.Join(";", t.Cycle)}] comps {string.Join(",", c[0].Owner!.GetExports().Select(e => e.ExportType).Where(e => e.StartsWith("Comp_")))}");
                    foreach (var e in t.Effects.SelectMany(x => p.LoadPackage(x).GetExports()).Where(e => e.ExportType is "ParticleModuleRequired"
                        || e.ExportType.Contains("Parameter") || e.ExportType.Contains("TypeData") || e.ExportType.Contains("Beam") || e.ExportType == "ParticleSpriteEmitter"))
                        Console.WriteLine("   " + e.ExportType + " " + e.Outer?.Name + " " + string.Join(" ", e.Properties.Select(q => q.Name.Text + "="
                            + (q.Tag?.GenericValue is CUE4Parse.UE4.Assets.Objects.FScriptStruct or CUE4Parse.UE4.Assets.Objects.UScriptArray ? "." : q.Tag?.GenericValue))));
                } catch (Exception x) { Console.WriteLine("FAIL " + k + " " + x.Message); }
        if (args[0] == "tracers-of-skins")
            // which tracer each skin puts in the place of the common one
            foreach (var k in Directory.GetFiles(args[1], "*.skins").SelectMany(File.ReadLines).SelectMany(l => l.Split('\t')[1..])
                .Where(l => l.StartsWith("/Game/Equippables/Guns/")).Distinct().Order())
                try {
                    foreach (var o in Stats.Inheritance(Stats.Standard(p, k)))
                        if (o.TryGetValue<CUE4Parse.UE4.Assets.Objects.UScriptMap>(out var map, "EffectContainerOverrides", "EffectOverrides"))
                            foreach (var (n, v) in map.Properties)
                                if (n.GenericValue?.ToString()?.Contains("Tracer") == true)
                                    Console.WriteLine($"{k[(k.LastIndexOf('/') + 1)..]} {n.GenericValue} -> {v?.GenericValue}");
                } catch (Exception x) { Console.WriteLine("FAIL " + k + " " + x.Message); }
        if (args[0] == "uses")
            foreach (var a in args.Skip(1)) {
                Console.WriteLine("== " + a);
                foreach (var q in ((CUE4Parse.UE4.Assets.IoPackage)p.LoadPackage(a)).ImportedPackages.Value)
                    Console.WriteLine("  " + q?.Name);
            }
        if (args[0] == "reflection") {
            // study: the weapon's reflection in numbers
            var r = Reflection.IsReady(p, "/Game/Maps/Ascent/Ascent_BuiltData", new(0xAC0AE733, 0x4E00461A, 0xA46D84A4, 0x0C651FAC));
            using var w = new BinaryWriter(File.Create(args[1]));
            foreach (var q in r!)
                foreach (var z in q) w.Write(z);
            Console.WriteLine($"AVERAGE {Reflection.Average} GLOW {Reflection.Glow}");
            return 0;
        }
        if (args[0] == "dds")
            // study: saves game textures to look at. dds <folder> <texture>...
            {
                foreach (var a in args.Skip(2))
                    if (p.LoadPackageObject<CUE4Parse.UE4.Assets.Exports.Texture.UTexture2D>(a) is {} t
                        && t.PlatformData.Mips.FirstOrDefault(m => m.BulkData?.Data != null && m.SizeX <= 2048) is {} m) {
                        var fm = t.Format.ToString() switch { "PF_DXT1" => 71, "PF_DXT5" => 77, "PF_BC5" => 83, "PF_BC7" => 98,
                            "PF_BC4" => 80, "PF_G8" => 61, "PF_B8G8R8A8" => 87, "PF_BC6H" => 95, _ => 0 };
                        Console.WriteLine($"TEX {t.Name} {t.Format} {m.SizeX}x{m.SizeY} srgb {t.SRGB}");
                        if (fm == 0) continue;
                        using var w = new BinaryWriter(File.Create($"{args[1]}/{t.Name}.dds"));
                        w.Write(0x20534444);
                        foreach (var x in new[] { 124, 0x1007, m.SizeY, m.SizeX, 0, 0, 1 }) w.Write(x);
                        w.Write(new byte[44]);
                        w.Write(32);
                        w.Write(4);
                        w.Write(0x30315844);
                        w.Write(new byte[20]);
                        w.Write(0x1000);
                        w.Write(new byte[16]);
                        foreach (var x in new[] { fm, 3, 0, 1, 0 }) w.Write(x);
                        w.Write(m.BulkData!.Data!);
                    }
                return 0;
            }
        if (args[0] == "verts")
            // study: triangles of a skinned model, by material: position, uv and tone. verts <model> <output>; the last column is the
            // bone with the most weight
            {
                var sk = p.LoadPackageObject<CUE4Parse.UE4.Assets.Exports.SkeletalMesh.USkeletalMesh>(args[1]);
                var l0 = sk.LODModels!.First(x => !x.SkipLod);
                dynamic vb = l0.VertexBufferGPUSkin.VertsFloat.Length > 0 ? l0.VertexBufferGPUSkin.VertsFloat
                    : l0.VertexBufferGPUSkin.VertsHalf;
                var tn = l0.ColorVertexBuffer?.Data ?? [];
                foreach (var se in l0.Sections)
                    Console.WriteLine(
                        $"part {se.MaterialIndex}: bones {string.Join(" ", se.BoneMap.Select(b => sk.ReferenceSkeleton.FinalRefBoneInfo[b].Name.Text))}; used {string.Join(" ", Enumerable.Range((int)se.BaseVertexIndex, (int)se.NumVertices).SelectMany(j => { CUE4Parse.UE4.Assets.Exports.SkeletalMesh.FSkinWeightInfo g = vb[j].Infs; return g.BoneIndex.Zip(g.BoneWeight).Where(x => x.Second > 0).Select(x => (int)x.First); }).GroupBy(x => x).Select(x => $"{x.Key}:{x.Count()}"))}");
                using var w = new StreamWriter(args[2]);
                var ix = l0.Indices!.Buffer!;
                foreach (var se in l0.Sections)
                    for (var i = 0; i < se.NumTriangles * 3; i++) {
                        var j = (int)ix[(int)se.BaseIndex + i];
                        var q = vb[j];
                        float px = (float)q.Pos.X, py = (float)q.Pos.Y, pz = (float)q.Pos.Z, pu = (float)q.UVs[0].U,
                            pv = (float)q.UVs[0].V;
                        w.WriteLine(
                            FormattableString.Invariant(
                            $"{se.MaterialIndex} {px:0.00} {py:0.00} {pz:0.00} {pu:0.0000} {pv:0.0000} {(j < tn.Length ? tn[j].ToString() : "-")} {Bone(se, j)}{Second(q.UVs)}"));
                    }
                static string Second(dynamic uvs) => uvs.Length > 1
                    ? FormattableString.Invariant($" {(float)uvs[1].U:0.0000} {(float)uvs[1].V:0.0000}") : "";
                string Bone(CUE4Parse.UE4.Assets.Exports.SkeletalMesh.FSkelMeshSection se, int j) {
                    CUE4Parse.UE4.Assets.Exports.SkeletalMesh.FSkinWeightInfo g = vb[j].Infs;
                    var k = 0;
                    for (var i = 1; i < g.BoneWeight.Length; i++)
                        if (g.BoneWeight[i] > g.BoneWeight[k]) k = i;
                    return sk.ReferenceSkeleton.FinalRefBoneInfo[se.BoneMap[g.BoneIndex[k]]].Name.Text;
                }
                return 0;
            }
        if (args[0] == "emptyswap")
            // study: skins where a level empties the material swap of the level below
            {
                p.Files.Keys.Where(k => k.Contains("/Equippables/") && k.Contains("/Levels/") && k.EndsWith("_Skin.uasset")).AsParallel()
                    .WithDegreeOfParallelism(6).ForAll(k => {
                    try {
                        var o = p.LoadPackage(k).GetExports().First(e => e.Name.StartsWith("Default__"));
                        int N(CUE4Parse.UE4.Assets.Exports.UObject x) =>
                            x.Properties.FirstOrDefault(q => q.Name.Text
                            == "1p MaterialOverrides")?.Tag?.GenericValue is CUE4Parse.UE4.Assets.Objects.UScriptArray a
                            ? a.Properties.Count : -1;
                        if (N(o) != 0) return;
                        for (var q = o.Template?.Load(); q != null; q = q.Template?.Load())
                            if (N(q) is var n && n >= 0) {
                                if (n > 0) Console.WriteLine("EMPTY " + k.Split('/')[^1]);
                                return;
                            }
                    } catch {}
                });
                return 0;
            }
        if (args[0] == "blooms")
            // study: bloom, exposure and tone curve numbers of each post-processing volume. blooms <part of the path>
            {
                p.Files.Keys.Where(k => k.EndsWith(".umap") && args.Skip(1).Any(a => k.Contains(a, StringComparison.OrdinalIgnoreCase)))
                    .AsParallel().WithDegreeOfParallelism(6).ForAll(k => {
                    try {
                        foreach (var e in p.LoadPackage(k).GetExports().Where(e => e.ExportType.Contains("PostProcess")
                            || e.ExportType.Contains("CameraComponent")))
                            if (e.GetOrDefault<CUE4Parse.UE4.Assets.Objects.FStructFallback?>("Settings") is {} c
                                || (c = e.GetOrDefault<CUE4Parse.UE4.Assets.Objects.FStructFallback?>("PostProcessSettings")) != null)
                                lock (args) {
                                    Console.WriteLine(
                                        $"VOLUME {k.Split('/')[^1]} {e.Name} without limit {e.GetOrDefault("bUnbound", false)} prioridade {e.GetOrDefault("Priority", 0f)} on {e.GetOrDefault("bEnabled", true)}");
                                    foreach (var q in c.Properties.Where(q => !q.Name.Text.StartsWith("bOverride_")))
                                        Console.WriteLine(
                                            $"   {q.Name.Text} = {q.Tag?.GenericValue}  {(c.Properties.FirstOrDefault(z => z.Name.Text == "bOverride_" + q.Name.Text)?.Tag?.GenericValue)}");
                                }
                    } catch (Exception ex) { Console.WriteLine($"ERROR {k} {ex.Message}"); }
                });
                return 0;
            }
        if (args[0] == "spins")
            // study: effect models with base rotation, with the sizes and the offset, to check the axis order
            p.Files.Keys.Where(k => k.Contains("/Equippables/Guns/") && k.EndsWith(".uasset") && k.Contains("VFX")).AsParallel()
                .WithDegreeOfParallelism(6).ForAll(k => {
                try {
                    foreach (var t in p.LoadPackage(k).GetExports().Where(x => x.ExportType == "ParticleModuleTypeDataMesh")) {
                        var g = t.GetOrDefault<CUE4Parse.UE4.Assets.Objects.FStructFallback?>(
                            "RollPitchYawRange")?.GetOrDefault<CUE4Parse.UE4.Objects.Core.Math.FVector>("MinValueVec");
                        if (g is not {} v || (v.X == 0 && v.Y == 0 && v.Z == 0)) continue;
                        var me = t.GetOrDefault<CUE4Parse.UE4.Assets.Exports.StaticMesh.UStaticMesh?>("Mesh");
                        var b = me?.RenderData?.Bounds;
                        Console.WriteLine(
                            $"SPIN {v.X:0} {v.Y:0} {v.Z:0} {k.Split('/')[^1]} {me?.Name} center {b?.Origin} half {b?.BoxExtent}");
                    }
                } catch {}
            });
        if (args[0] == "whereissound") new Sounds(p).Where([.. args.Skip(1).Select(uint.Parse)]);
        if (args[0] == "volumes")
            foreach (var e in args.Skip(1)) new Sounds(p).Volumes(e);
        if (args[0] == "sound-effects")
            foreach (var e in args.Skip(1)) new Sounds(p) { Surface = 0 }.Effects(e);
        if (args[0] == "tree")
            foreach (var e in args.Skip(1)) new Sounds(p).Tree(e);
        if (args[0] == "wav")
            foreach (var f in Directory.GetFiles(args[1], "*.wem")) {
                var (pcm, c, t) = WwiseVorbis.Read(File.ReadAllBytes(f));
                using var w = new BinaryWriter(File.Create(Path.ChangeExtension(f, "wav")));
                w.Write("RIFF"u8);
                w.Write(36 + pcm.Length * 2);
                w.Write("WAVEfmt "u8);
                w.Write(16);
                w.Write((short)1);
                w.Write((short)c);
                w.Write(t);
                w.Write(t * c * 2);
                w.Write((short)(c * 2));
                w.Write((short)16);
                w.Write("data"u8);
                w.Write(pcm.Length * 2);
                foreach (var x in pcm) w.Write(x);
            }
        if (args[0] == "size")
            foreach (var a in args.Skip(1))
                // study: how much a game folder takes
                Console.WriteLine(
                    $"{a}: {p.Files.Values.Where(f => f.Path.Contains(a, StringComparison.OrdinalIgnoreCase)).Sum(f => f.Size) / 1e9:0.00} GB");
        if (args[0] == "split") {
            using var chunks = new Chunks.Writer();
            foreach (var a in args.Skip(2)) chunks.Split(a, args[1]);
            return 0;
        }
        if (args[0] == "looks") {
            // study: look poses of each weapon
            foreach (var a in Weapon.All) {
                List<CUE4Parse.UE4.Assets.Exports.UObject> cl = [.. new Stats(p, "/Game/Equippables/Guns/" + a.Primary).Category];
                Console.WriteLine($"{a.Name}: " + string.Join(" | ", new[] { ("CharacterAnims1P", "Look"), ("CharacterAnims1P", "Look2"),
                    ("CharacterAnimsAltmode1P", "Look"), ("CharacterAnimsAltmode1P", "Look2") }.Select(x =>
                    (Stats.Animation(cl, x.Item1, x.Item2) ?? "-").Split('/')[^1])));
            }
            return 0;
        }
        if (args[0] == "stats")
            foreach (var a in args.Skip(1)) {
                Console.WriteLine("== " + a);
                foreach (var (k, v) in a == "Knife" ? new Stats(p, Weapon.Knife).ReadKnife().Everything
                    : new Stats(p, Weapon.All.FirstOrDefault(t => t.Name == a).Primary is {} q ? "/Game/Equippables/Guns/" + q : a)
                    .Read(null).Everything)
                    Console.WriteLine(k + "\t" + string.Join(" ", v.Select(x => x.ToString("0.#####",
                        System.Globalization.CultureInfo.InvariantCulture))));
            }
        if (args[0] == "field")
            foreach (var a in args.Skip(2)) {
                var v = Stats.Value(Stats.Inheritance(Stats.Standard(p, a)), args[1]);
                Console.WriteLine($"{a}: {v?.GetType()} {v}");
                if (v is CUE4Parse.UE4.Assets.Objects.UScriptArray l)
                    foreach (var x in l.Properties)
                        Console.WriteLine(
                            $"   {x.GetType().Name} {x.GenericValue?.GetType()} {x.GenericValue} -> {Stats.Package(x.GenericValue)}");
            }
        if (args[0] == "inherits") {
            // study: fields of a part (or of the object itself, with -) at each step of the inheritance. inherits <part or ->
            // <blueprint>...
            static object? Compact(object? v, int f = 0) => f > 16 ? "..."
                : v switch { CUE4Parse.UE4.Assets.Objects.FScriptStruct s => Compact(s.StructType, f + 1),
                CUE4Parse.UE4.Objects.Engine.Curves.FRichCurveKey k =>
                $"{k.InterpMode} t{k.Time:0.####} v{k.Value:0.####} {k.ArriveTangent:0.###}/{k.LeaveTangent:0.###}",
                CUE4Parse.UE4.Assets.Exports.IPropertyHolder h => string.Join("; ",
                h.Properties.Select(x =>
                $"{x.Name.Text}{(x.ArrayIndex > 0 ? "[" + x.ArrayIndex + "]" : "")}={Compact(x.Tag?.GenericValue, f + 1)}")) is var t
                ? "{" + t + "}" : "", CUE4Parse.UE4.Assets.Objects.UScriptArray a => "[" + string.Join(", ",
                a.Properties.Select(x => Compact(x.GenericValue, f + 1))) + "]", CUE4Parse.UE4.Assets.Objects.UScriptMap m => "<"
                + string.Join(", ", m.Properties.Select(x => Compact(x.Key.GenericValue, f + 1) + ":" + Compact(x.Value?.GenericValue,
                f + 1))) + ">", CUE4Parse.UE4.Objects.UObject.FPackageIndex i => i.IsNull ? "null" : i.ResolvedObject?.GetPathName(),
                null => "null", _ => v };
            foreach (var a in args.Skip(2)) {
                var cl = Stats.Inheritance(Stats.Standard(p, a));
                var l = args[1] == "-" ? cl : Stats.Component(cl, args[1]);
                if (l.Count == 0) l = Stats.Inner(cl, args[1]);
                Console.WriteLine($"== {a} {args[1]}: {string.Join(" < ", l.Select(o => o.Owner?.Name.Split('/')[^1]))}");
                foreach (var o in l) {
                    Console.WriteLine($" -- {o.Owner?.Name} ({o.ExportType})");
                    foreach (var x in o.Properties)
                        Console.WriteLine(
                            $"    {x.Name.Text}{(x.ArrayIndex > 0 ? "[" + x.ArrayIndex + "]" : "")} = {Compact(x.Tag?.GenericValue)}");
                }
            }
            return 0;
        }
        if (args[0] == "partsof") {
            // study: names of a blueprint's parts
            foreach (var a in args.Skip(1))
                for (CUE4Parse.UE4.Assets.Exports.UObject? q = Stats.Standard(p, a); q != null; q = q.Template?.Load())
                    Console.WriteLine(
                        $"{q.Owner?.Name}: {string.Join(" ", q.Owner?.GetExports().Select(e => e.Name).Where(e => e.EndsWith("_GEN_VARIABLE") || q.Properties.Any(x => x.Tag?.GenericValue is CUE4Parse.UE4.Objects.UObject.FPackageIndex i && i.Name == e)).Select(e => e.Replace("_GEN_VARIABLE", "")) ?? [])}");
            return 0;
        }
        if (args[0] == "raw" && p.TrySaveAsset(args[1], out var raw)) File.WriteAllBytes(args[2], raw);
        if (args[0] == "shaderglobal")
            Shaders.Search(p, args[1], args.Skip(2).Select(v => float.Parse(v, System.Globalization.CultureInfo.InvariantCulture))
                .ToArray());
        if (args[0] == "shader") Shaders.Save(p, args[1], args.Skip(2));
        if (args[0] == "paint") {
            // study: a single material, with EXTRACTOR_DUMP and EXTRACTOR_DUMP_NAME
            var ptx = new Paints(p, new Materials(p) { OfWeapon = true });
            foreach (var m in args.Skip(1))
                foreach (var tp in new[] { Paints.FromMesh, Paints.OfSheet })
                    Console.WriteLine($"{m}: {(ptx.Read(m, tp) is { } lida ? "read" : "not read")}");
            return 0;
        }
        if (args[0] == "expressions") Expressions.Show(p, args.Skip(1));
        if (args[0] == "survey") Survey.Make(p, args[1]);
        if (args[0] == "paints")
            new Paints(p, new Materials(p) { OfWeapon = true }).RunStudy(args[1], File.ReadAllLines(args[2]));
        if (args[0] == "panels") {
            // study: at which angle each sight hangs its panel, and which side of the model is thin
            Study.Panels(p);
            return 0;
        }
        if (args[0] == "weights") {
            // study: which bone holds each island of the model. weights <model>
            new Weapon(p).Weights(args[1]);
            return 0;
        }
        if (args[0] == "bones") {
            // study: pose of each bone in the model and at the end of each animation. bones <model> <animation>...
            new Weapon(p).Bones(args[1], args.Skip(2));
            return 0;
        }
        if (args[0] == "heights")
            new Weapon(p).ShowHeights(args[1], args[2..]);  // study: height of the body's bones on the first frame. heights <model> <animation>...
        if (args[0] == "listen")
            foreach (var e in args.Skip(1))
                foreach (var v in new Sounds(p).Voices(e).DefaultIfEmpty())
                    // study: what each sound event plays
                    Console.WriteLine(v == null ? $"{e}: NOTHING"
                        : $"{e}: {v.Variants.Count} variations, {v.Db:0.0} dB, delay {v.Lag:0.00}: " + string.Join(" ",
                        v.Variants.Select(x =>
                        $"{x.Pcm.Length / Math.Max(1, x.Channels) / (float)x.Rate:0.00}s peak {(x.Pcm.Length == 0 ? 0 : x.Pcm.Max(q => Math.Abs((int)q)) / 32768f):0.00}")));
        // Automatic check: reads each skin whole, without sounds and without saving anything, and shows what the extractor could not
        // interpret. check <data> <part> <of how many> [filter]
        if (args[0] == "check")
            foreach (var l in Directory.GetFiles(args[1], "*.skins").Order().SelectMany(File.ReadAllLines).Select(x => x.Split((char)9))
                .Where(x => x.Length == 3 && System.Text.RegularExpressions.Regex.IsMatch(x[1], args.Length > 4 ? args[4]
                : "_Standard_Chroma$")).DistinctBy(x => x[2]).Where((_, i) => i % int.Parse(args[3]) == int.Parse(args[2]))) {
                Console.WriteLine($"SKIN\t{l[0]}\t{l[1]}");
                try { new Weapon(p, Weapon.Holder(l[2])) { Check = true }.ConvertAsset("", l[1], l[2]); } catch (Exception e) {
                    Console.WriteLine($"FAILED\t{l[0]}\t{e.GetType().Name} {e.Message}");
                }
                GC.Collect();
            }
        if (args[0] == "misfits")
            // study: animations of each skin, with the ones left out for belonging to another skeleton. misfits <folder> <expression>
            foreach (var l in Directory.GetFiles(args[1], "*.skins").SelectMany(File.ReadAllLines).Select(x => x.Split('\t'))
                .Where(x => x.Length == 3 && System.Text.RegularExpressions.Regex.IsMatch(x[1], args[2])).DistinctBy(x => x[2])) {
                Console.WriteLine($"SKIN\t{l[1]}");
                try { new Weapon(p, Weapon.Holder(l[2])) { AnimationsOnly = true }.ConvertAsset("", l[1], l[2]); }
                catch (Exception e) { Console.WriteLine($"FAILED\t{l[0]}\t{e.Message}"); }
            }
        if (args[0] == "dress")
            // study: which materials each skin ends up wearing, by the game's rule
            Parallel.ForEach(Directory.GetFiles(args[1], "*.skins").SelectMany(File.ReadAllLines).Select(x => x.Split((char)9))
                .Where(x => x.Length == 3 && (args.Length < 3 || System.Text.RegularExpressions.Regex.IsMatch(x[1], args[2]))).ToArray(),
                new ParallelOptions { MaxDegreeOfParallelism = 4 }, l => {
                try { new Weapon(p, Weapon.Holder(l[2])) { Dress = true }.ConvertAsset("", l[1], l[2]); } catch (Exception e) {
                    Console.WriteLine($"FAILED\t{l[0]}\t{e.Message}");
                }
            });
        if (args[0] == "scan")
            foreach (var l in Directory.GetFiles(args[1], "*.skins").SelectMany(File.ReadAllLines).Select(x => x.Split('\t'))
                .Where(x => x.Length == 3))
                try { new Weapon(p, Weapon.Holder(l[2])) { Survey = true }.ConvertAsset("", l[1], l[2]); } catch (Exception e) {
                    Console.WriteLine($"FAILED\t{l[0]}\t{e.Message}");
                }
        if (args[0] == "actors") Types.ListAll(p, args[1]);
        if (args[0] == "levels") {
            var cod = args[1];
            foreach (var f in p.Files.Values.Where(f => f.Path.Contains($"/Maps/{cod}/", StringComparison.OrdinalIgnoreCase)
                && f.Extension == "umap").OrderBy(f => f.Path))
                Console.WriteLine($"{f.Size,12} {f.Path}");
            var world = p.LoadPackageObject<UWorld>($"/Game/Maps/{cod}/{cod}.{cod}");
            foreach (var s in world.StreamingLevels ?? []) {
                var o = s.Load();
                if (o == null) {
                    Console.WriteLine("? level without object");
                    continue;
                }
                Console.WriteLine($"{o.ExportType} " + string.Join(" ", o.Properties.Select(q => $"{q.Name}={q.Tag?.GenericValue}")));
            }
            var level = world.PersistentLevel.Load<ULevel>()!;
            var ws = level.WorldSettings.Load();
            Console.WriteLine("WorldSettings " + ws?.ExportType + " " + string.Join(" ",
                ws?.Properties.Select(q => $"{q.Name}={q.Tag?.GenericValue}") ?? []));
            foreach (var g in level.Owner!.GetExports().GroupBy(e => e.ExportType).OrderByDescending(g => g.Count()).Take(25))
                Console.WriteLine($"{g.Count()} {g.Key}");
        }
        if (args[0] == "clips")
            // study: length and kind of each animation. clips <expression>
            foreach (var k in p.Files.Keys.Where(k => k.EndsWith(".uasset")
                && System.Text.RegularExpressions.Regex.IsMatch(k, args[1])).Order())
                foreach (var a in p.LoadPackage(k).GetExports().OfType<CUE4Parse.UE4.Assets.Exports.Animation.UAnimSequence>())
                    Console.WriteLine($"{a.Name}: {a.NumFrames} frames {a.SequenceLength:0.000}s {a.AdditiveAnimType} {a.RefPoseType} "
                        + $"{a.RefPoseSeq?.Name}@{a.RefFrameIndex} root {a.GetOrDefault("bEnableRootMotion", false)} rate {a.RateScale} "
                        + $"tracks {a.GetTrackMap().Length} curves {string.Join(' ', a.CompressedCurveNames?.Select(c => c.DisplayName.Text) ?? [])}");
        if (args[0] == "rates")
            // study: montages, and the animations in them, that do not play at rate 1. rates <expression>
            Parallel.ForEach(p.Files.Keys.Where(k => k.EndsWith("_Montage.uasset")
                && System.Text.RegularExpressions.Regex.IsMatch(k, args[1])), new ParallelOptions { MaxDegreeOfParallelism = 4 }, k => {
                try {
                    foreach (var m in p.LoadPackage(k).GetExports().Where(e => e.ExportType == "AnimMontage")) {
                        var l = m.GetOrDefault<CUE4Parse.UE4.Assets.Objects.FStructFallback[]>("SlotAnimTracks", []).SelectMany(t =>
                            t.GetOrDefault<CUE4Parse.UE4.Assets.Objects.FStructFallback>("AnimTrack")?
                            .GetOrDefault<CUE4Parse.UE4.Assets.Objects.FStructFallback[]>("AnimSegments", []) ?? [])
                            .Select(s => s.GetOrDefault<CUE4Parse.UE4.Objects.UObject.FPackageIndex>("AnimReference")?
                            .Load<CUE4Parse.UE4.Assets.Exports.Animation.UAnimSequence>()).Where(a => a is { RateScale: not 1 }).ToArray();
                        var r = m.GetOrDefault("RateScale", 1f);
                        if (r != 1 || l.Length > 0)
                            Console.WriteLine($"{m.Name} {r} {string.Join(' ', l.Select(a => $"{a!.Name}={a.RateScale}"))}");
                    }
                } catch {}
            });
        if (args[0] == "animations")
            foreach (var g in Directory.GetFiles(args[1], "*.skins").SelectMany(File.ReadAllLines).Select(x => x.Split('\t'))
                .Where(x => x.Length == 3).GroupBy(x => x[2]).Where(g => !g.Key.EndsWith("Lv1_Skin")))
                try {
                    new Weapon(p, Weapon.Holder(g.Key)) { AnimationsOnly = true }.ConvertAsset("", g.First()[1], g.Key);
                } catch (Exception e) { Console.WriteLine($"FAILED\t{g.Key}\t{e.Message}"); }
        if (args[0] == "mesh")
            foreach (var a in args.Skip(1)) Sights.Mesh(p, a);
        if (args[0] == "reticles") Sights.Reticles(p);
        if (args[0] == "roots") Weapon.ShowRoots(p, args[1]);
        if (args[0] == "piecemats")
            foreach (var f in File.ReadLines(args[1]))
                try {
                    foreach (var x in Script.MaterialsForSkin(p, f, null).Distinct()) Console.WriteLine($"{f}: {x}");
                } catch (Exception e) { Console.WriteLine($"{f}: {e.Message}"); }
        if (args[0] == "moves") Weapon.ShowMoves(p);
        if (args[0] == "find")
            foreach (var k in p.Files.Keys.Where(k => k.EndsWith(".uasset")
                && args.Skip(1).Any(a => k.Contains(a, StringComparison.OrdinalIgnoreCase))))
                Console.WriteLine("/Game" + k["ShooterGame/Content".Length..^7]);
        if (args[0] == "studyskins") Study.Skins(p, args[1], args.ElementAtOrDefault(2) ?? "");
        if (args[0] == "studyswaps") Study.Swaps(p);
        if (args[0] == "widget")
            // study: a panel of the interface, with its animations. widget <panel>...
            foreach (var a in args.Skip(1)) Widgets.Show(p, a);
        if (args[0] == "logic")
            foreach (var a in args.Skip(1)) Study.Logic(p, a);
        if (args[0] == "studypieces") Study.Pieces(p);
        if (args[0] == "sights") Sights.ListAll(p);
        if (args[0] == "parameters") Sights.Parameters(p);
        if (args[0] == "panels") {
            // study: at which angle each sight hangs its panel, and which side of the model is thin
            Study.Panels(p);
            return 0;
        }
        if (args[0] == "tracks") new Weapon(p, args[1]).ShowBones(args[2], args[3] == "arms", args[4..]);
        if (args[0] == "montages")
            foreach (var a in Weapon.All.Where(x => args.Length < 2 || args.Skip(1).Contains(x.Name))) {
                Console.WriteLine("== " + a.Name);
                var g = new Weapon(p, a.Name) { Montages = true, AnimationsOnly = true };
                g.ShowState("ReadyingState");
                try { g.ConvertAsset(""); } catch (Exception e) { Console.WriteLine("FAILED " + e.Message); }
            }
        if (args[0] == "script")
            // study: what an effect's logic changes in the materials. script <skin> <color or -> <action=effect>... EXTRACTOR_ALWAYS:
            // permanent effects
            {
                var ro = new Script(p, args[1], args[2] == "-" ? null : args[2], 3,
                    int.Parse(Environment.GetEnvironmentVariable("EXTRACTOR_STATE") ?? "0"));
                foreach (var (k, v) in ro.Equip((Environment.GetEnvironmentVariable("EXTRACTOR_ALWAYS") ?? "").Split(' ',
                    StringSplitOptions.RemoveEmptyEntries)))
                    Console.WriteLine(
                        $"NORMAL {k} {string.Join(" ", v.E.Select(x => x.Key + "=" + x.Value))} {string.Join(" ", v.C.Select(x => x.Key + "=" + x.Value))}");
                if (Environment.GetEnvironmentVariable("EXTRACTOR_SPAWN") is {} nf) {
                    ro.Marks = _ => [.5f, 1f];
                    var (nl, nv) = ro.Spawn(nf.Split('=')[1], nf.Split('=')[0], 7);
                    Console.WriteLine($"SPAWN {nv} rolls");
                    foreach (var x in nl)
                        Console.WriteLine(
                            $"SPAWN {x.Turn} {x.T:0.00} {x.FilePath} {x.Body} {x.Point} {string.Join(",", x.Pos)} {string.Join(",", x.Spin)} {string.Join(",", x.Scale)}");
                    foreach (var (nk, nn) in ro.SpawnOnKill(6).Select((x, i) => (x, i)))
                        foreach (var x in nk) Console.WriteLine($"SPAWNS kill {nn + 1} {x.FilePath} {x.Point}");
                }
                foreach (var (cq, cl, cqs, cm) in ro.Cycle)
                    Console.WriteLine(
                        $"CYCLE {(cq == -1 ? ro.Globals[cl] : $"{cq}:{cl}")} {(cqs.Count - 1) / 30f:0.0}s {string.Join(" ", cm.E.Keys.Select(k => $"{k}={cqs.Min(e => e.E[k]):0.##}..{cqs.Max(e => e.E[k]):0.##}").Concat(cm.C.Keys))}");
                foreach (var l in ro.On) Console.WriteLine("LINK " + l);
                foreach (var (k, v) in ro.Swaps) Console.WriteLine($"PAINT {k} {v}");
                foreach (var f in args.Skip(3)) {
                    var (vs, n) = ro.Play(f.Split('=')[^1], 10, true, f.Contains('=') ? f.Split('=')[0] : "",
                        [.. (Environment.GetEnvironmentVariable("EXTRACTOR_NOTIFIES") ?? "").Split(' ',
                        StringSplitOptions.RemoveEmptyEntries).Select(x => x.Split('@')).Where(x => f.StartsWith(x[0] + "="))
                        .Select(x => (float.Parse(x[1], System.Globalization.CultureInfo.InvariantCulture), x[2]))]);
                    Console.WriteLine($"== {f}: {n} possible laps");
                    foreach (var x in ro.Stances)
                        Console.WriteLine(
                            $" swaps at {x.When:0.00}s material {x.Who}:{x.Place} {(x.Layer < 0 ? "come back" : $"layer {100 + x.Layer} " + ro.Layers[x.Layer].FilePath.Split('/')[^1])}");
                    if (f.StartsWith(Names.Equip))
                        foreach (var v in vs.Where(v => v.Turn == 0)) ro.Steady(v);
                    foreach (var v in vs) {
                        string S(State e) => string.Join(" ", e.E.Select(x => $"{x.Key}={x.Value:0.##}")
                            .Concat(e.C.Select(x => $"{x.Key}=({x.Value.R:0.##},{x.Value.G:0.##},{x.Value.B:0.##})")));
                        Console.WriteLine(
                            $" turn {v.Turn} material {v.Who}:{v.Place} {v.Frames.Count} frames, new color at {v.Cuts}\n    ini {S(v.Frames[0])}\n    middle {S(v.Frames[v.Frames.Count / 2])}\n    end {S(v.End)}");
                        if (Environment.GetEnvironmentVariable("EXTRACTOR_CURVE") is {} cv)
                            Console.WriteLine(
                                $"    curve {string.Join(" ", v.Frames.Select(e => e.E.FirstOrDefault(x => x.Key.Contains(cv)).Value.ToString("G7")))}");
                    }
                }
                if (int.TryParse(Environment.GetEnvironmentVariable("EXTRACTOR_KILLS"), out var na))
                    foreach (var (m, i) in ro.Kill(na).Select((x, i) => (x, i)))
                        for (var c = 0; c < 4; c++)
                            foreach (var (k, v) in m[c])
                                if (v.E.Count > 0)
                                    Console.WriteLine(
                                        $"KILL {i} case {c} {k} {string.Join(" ", v.E.Select(x => $"{x.Key}={x.Value:0.###}"))}");
                foreach (var (k, n) in ro.Outside) Console.WriteLine($"OUTSIDE {n} {k}");
            }
        if (args[0] == "variantcolor")
            // study: in each emitter with a variant color module, the base color, variant 2's and which color parameters its material
            // has. variantcolor <part of the path>
            {
                foreach (var f in p.Files.Values.Where(f => f.Extension == "uasset" && f.Path.Contains("/Equippables/")
                    && f.Path.Contains(args[1], StringComparison.OrdinalIgnoreCase)).OrderBy(f => f.Path)) {
                    CUE4Parse.UE4.Assets.Exports.UObject[] es;
                    try { es = [.. p.LoadPackage(f.Path).GetExports()]; } catch { continue; }
                    if (!es.Any(e => e.ExportType == "AresParticleModuleVariantColor")) continue;
                    foreach (var lod in es.Where(e => e.ExportType == "ParticleLODLevel" && e.GetOrDefault<int>("Level") == 0)) {
                        var ms = lod.GetOrDefault<CUE4Parse.UE4.Objects.UObject.FPackageIndex[]>("Modules", []).Select(x => x.Load())
                            .Where(x => x != null).ToArray();
                        var v = ms.FirstOrDefault(m => m!.ExportType == "AresParticleModuleVariantColor");
                        if (v == null) continue;
                        var req = lod.GetOrDefault<CUE4Parse.UE4.Objects.UObject.FPackageIndex>("RequiredModule")?.Load();
                        if (req?.GetOrDefault("bEnabled", true) == false) continue;
                        var mat = req?.GetOrDefault<CUE4Parse.UE4.Objects.UObject.FPackageIndex>(
                            "Material")?.Load<CUE4Parse.UE4.Assets.Exports.Material.UMaterialInterface>();
                        var u = mat;
                        while (u is CUE4Parse.UE4.Assets.Exports.Material.UMaterialInstance mi
                            && mi.Parent?.Load<CUE4Parse.UE4.Assets.Exports.Material.UMaterialInterface>() is {} parent)
                            u = parent;
                        var names = (u?.LoadedMaterialResources ?? []).Select(r => r.LoadedShaderMap?.Content)
                            .OfType<CUE4Parse.UE4.Assets.Exports.Material.FMaterialShaderMapContent>()
                            .SelectMany(c => c.MaterialCompilationOutput.UniformExpressionSet.UniformNumericParameters.Select(q =>
                            q.ParameterInfo.Name.Text)).Where(n => n.Contains("ariant")).Distinct();
                        string C(string n) => v.TryGetValue<CUE4Parse.UE4.Objects.Core.Math.FLinearColor>(out var c, n)
                            ? $"({c.R:0.##},{c.G:0.##},{c.B:0.##},{c.A:0.##})" : "-";
                        Console.WriteLine(
                            $"CV\t{f.NameWithoutExtension}\t{mat?.Name}\t{u?.Name}\t[{string.Join(",", names)}]\t{C("BaseColor")} {C("Variant1Color")} {C("Variant2Color")} {C("Variant3Color")}\t{string.Join(" ", v.Properties.Select(q => q.Name.Text).Where(n => !n.EndsWith("Color")))}");
                    }
                }
            }
        return 0;
    }
}
