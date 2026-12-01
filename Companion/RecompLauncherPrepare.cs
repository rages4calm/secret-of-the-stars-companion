using System.Diagnostics;
using SecretOfTheStars.Companion.Core;

namespace SecretOfTheStars.Companion;

/// <summary>
/// RecompLauncher's headless setup step (recomplauncher.json "prepare"). It runs without a window,
/// reads lines from standard output ("progress &lt;0..1&gt; &lt;text&gt;") and shows the last ten lines when
/// it fails, so the reason is always printed last. The work is the same as the Setup page: build the
/// native game from the player's ROM with the public helper and select it. It is skipped when the
/// selected profile was already built from this release's authored source.
/// </summary>
internal static class RecompLauncherPrepare
{
    static readonly string[] Tools = ["git", "python", "cargo", "cmake", "ninja", "clang"];
    static readonly TimeSpan Expected = TimeSpan.FromMinutes(30);

    public static int Run(string root, string? rom)
    {
        try
        {
            Report(0.01, "Checking your ROM");
            if (string.IsNullOrWhiteSpace(rom)) return Fail("No ROM was given. Choose your clean, unheadered Secret of the Stars (USA) ROM.");
            rom = PublicSetupService.ValidateRom(rom);

            var current = Current(root);
            if (current is not null && SameRom(current, rom)) { Report(1, "Already built"); return 0; }

            var selectedProfile = PublicSetupService.GetSelectedProfile(root);
            var previous = current ?? (selectedProfile is null ? null : TryLoad(root, selectedProfile));
            var existing = PublicSetupService.DiscoverBuilds(root).FirstOrDefault(b => PublicSetupService.MatchesCurrentSource(root, b.ReceiptPath));
            string receipt;
            if (existing is not null) { Report(0.9, "Using the build already in this folder"); receipt = existing.ReceiptPath; }
            else
            {
                var missing = Tools.Where(tool => FindOnPath(tool) is null).ToArray();
                if (missing.Length > 0)
                    return Fail("Missing build tools: " + string.Join(", ", missing) + ". Install Git, Python 3.11+, Rust (rustup), CMake, Ninja and LLVM Clang, add them to PATH, then run setup again. See BUILDING.md.");
                Report(0.03, "Building the game from your ROM. This takes 15 to 30 minutes the first time.");
                var started = Stopwatch.StartNew();
                var lines = new Progress<string>(line =>
                {
                    var fraction = 0.03 + 0.9 * Math.Min(1.0, started.Elapsed / Expected);
                    var text = line.Length > 110 ? line[..110] + "..." : line;
                    Report(Math.Min(0.93, fraction), text);
                });
                receipt = PublicSetupService.CompileAsync(root, rom, lines).GetAwaiter().GetResult();
            }

            Report(0.95, "Selecting the new build");
            var selected = Select(root, receipt, rom, previous);
            Report(1, "Ready: " + Path.GetFileName(selected));
            return 0;
        }
        catch (Exception error) { return Fail(error.Message); }
    }

    /// <summary>The selected profile when it is ready and built from this folder's authored source.</summary>
    static ProfileSnapshot? Current(string root)
    {
        var profile = PublicSetupService.GetSelectedProfile(root);
        if (profile is null) return null;
        try
        {
            var snapshot = ProfileService.Load(root, profile);
            if (!snapshot.Readiness.Ready) return null;
            var source = PublicSetupService.ReadProfile(profile);
            return PublicSetupService.MatchesCurrentSource(root, source.ReceiptPath) ? snapshot : null;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidOperationException or System.Text.Json.JsonException) { return null; }
    }

    static bool SameRom(ProfileSnapshot snapshot, string rom) =>
        string.Equals(Path.GetFullPath(PublicSetupService.ReadProfile(snapshot.ProfileDirectory).RomPath), rom, StringComparison.OrdinalIgnoreCase);

    /// <summary>Carries settings and saves forward from the previous profile when its checkpoints are declared
    /// compatible; otherwise starts a fresh profile and leaves the previous one in place.</summary>
    static string Select(string root, string receipt, string rom, ProfileSnapshot? previous)
    {
        if (previous is not null && SameRom(previous, rom))
        {
            try { return ProfileUpdateService.Update(previous, receipt); }
            catch (Exception error) when (error is IOException or InvalidOperationException)
            { Console.WriteLine("Saves were not carried over (" + error.Message + "). The previous profile stays in local/companion-public/profiles."); }
        }
        return PublicSetupService.AdoptBuild(root, receipt, rom);
    }

    static ProfileSnapshot? TryLoad(string root, string profile)
    {
        try { var s = ProfileService.Load(root, profile); return s.Readiness.Ready ? s : null; }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidOperationException or System.Text.Json.JsonException) { return null; }
    }

    static string? FindOnPath(string tool)
    {
        foreach (var folder in (Environment.GetEnvironmentVariable("PATH") ?? "").Split(Path.PathSeparator, StringSplitOptions.RemoveEmptyEntries))
            foreach (var extension in new[] { ".exe", ".cmd", ".bat", "" })
            {
                try { var candidate = Path.Combine(folder.Trim('"'), tool + extension); if (File.Exists(candidate)) return candidate; }
                catch (ArgumentException) { }
            }
        return null;
    }

    static void Report(double fraction, string text) =>
        Console.WriteLine("progress " + fraction.ToString("0.00", System.Globalization.CultureInfo.InvariantCulture) + " " + text.Replace('\r', ' ').Replace('\n', ' '));

    static int Fail(string message) { Console.WriteLine(message); return 1; }
}
