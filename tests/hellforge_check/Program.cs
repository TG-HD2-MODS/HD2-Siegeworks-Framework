// Runs HellForge's own readers over the mods: manifest, data spec and every model through to a finished unit.
using System.Text.Json;
using HellForge.Core;
using HellForge.Core.GameData;
foreach (var folder in args)
{
    var mod = ModCatalog.Parse(folder, EntityProfile.Current);
    if (!mod.NeedsLoader && mod.CodeDll == null) throw new Exception($"{mod.Id}: HellForge would not show it to other mods");
    using var doc = JsonDocument.Parse(File.ReadAllText(Path.Combine(folder, "hellforge-data.json")));
    var units = 0; long bytes = 0;
    foreach (var r in doc.RootElement.GetProperty("patches").EnumerateArray().SelectMany(p => p.GetProperty("resources").EnumerateArray()))
    {
        if (!r.TryGetProperty("model", out var model)) continue;
        var nodes = Gltf.Read(File.ReadAllBytes(Path.Combine(folder, model.GetString()!)), _ => throw new Exception("an outside file"));
        var materials = r.GetProperty("materials").EnumerateObject().ToDictionary(p => p.Name, p => EngineHash.Murmur64A(System.Text.Encoding.UTF8.GetBytes(p.Value.GetString()!)));
        var (main, gpu) = UnitWriter.Write(ModelUnit.Build(nodes, materials, null));
        units++; bytes += main.Length + gpu.Length;
    }
    Console.WriteLine($"{mod.Id}: ok, {units} units of {bytes / 1024} KB");
}
