using System.Diagnostics;
using System.Text;
using SecretOfTheStars.Companion.Core;

namespace SecretOfTheStars.Companion;

/// <summary>
/// The setup folder of the Windows and Linux packages (tools/package_windows.py, tools/package_linux.py): pinned sources,
/// Python, compiler and analyzer. With it, Game setup needs nothing installed on the player's computer. The Linux package
/// itself may be read-only. Without it (a source checkout), setup uses the developer tools on PATH.
/// </summary>
internal static class SetupPackage
{
    public static void Use(string? folder = null)
    {
        folder ??= Path.Combine(AppContext.BaseDirectory, "setup");
        var manifest = Path.Combine(folder, "repository", "native", "foundation", "authored-files.json");
        if (!File.Exists(Path.Combine(folder, "bundle.json")) || !File.Exists(Python(folder)) || !File.Exists(manifest)) return;
        PublicSetupService.AuthoredManifest = manifest;
        PublicSetupService.BundledBuild = (root, rom) => Start(folder, root, rom);
    }

    static string Python(string folder) => Path.Combine(folder, "bin", OperatingSystem.IsWindows() ? "python.exe" : "python");

    internal static ProcessStartInfo Start(string folder, string root, string rom)
    {
        // Short names: Windows still limits most programs to 260 characters for a whole path.
        var work = Path.Combine(root, "local", "companion-public", "work");
        // Only one build runs at a time (build.lock), so anything here is left from one that was interrupted.
        if (Directory.Exists(work)) Directory.Delete(work, true);
        var name = DateTime.UtcNow.ToString("yyyyMMdd-HHmmss");
        var start = new ProcessStartInfo(Python(folder)) { WorkingDirectory = root, StandardOutputEncoding = Encoding.UTF8, StandardErrorEncoding = Encoding.UTF8 };
        foreach (var argument in new[] { "-I", Path.Combine(folder, "build_game.py"), "--rom", rom,
            "--output", Path.Combine(root, "local", "source-builds", name), "--work", Path.Combine(work, "b") }) start.ArgumentList.Add(argument);
        start.Environment["SOTS_PYTHON_HOME"] = Path.Combine(folder, "pyhome");
        foreach (var key in start.Environment.Keys.Where(key => key.StartsWith("SNESRECOMP_", StringComparison.OrdinalIgnoreCase)).ToArray()) start.Environment.Remove(key);
        return start;
    }
}
