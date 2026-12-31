// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Buffers.Binary;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using MacWin.Settings;

namespace MacWin.Settings.Tests;

/// <summary>App icons: names, the program an icon is for, shortcuts' programs, and the
/// conversion of a macOS icon into a Windows one. Touches no real shortcut.</summary>
internal static class AppIconTests
{
    public static void RunAll(Action<string, Action> run, Action<bool, string> check, string temp)
    {
        run("ShortcutJournal", () =>
        {
            string path = Path.Combine(temp, "shortcut.lnk");
            string journal = Path.Combine(temp, "shortcuts.json");
            string exe = Path.GetFileName(Environment.ProcessPath!);
            string icon = AppIconStore.AppIconPath(exe);
            string original = Path.Combine(temp, "custom icon.dll") + ",17";
            ShellLink.CreateFixture(path, original);
            string Current()
            {
                using var link = ShellLink.Open(path);
                return link.IconLocation;
            }
            int Assign() => AppIconStore.SetShortcuts(exe, icon, journal, [path]);
            File.WriteAllText(journal, "{");
            try { Assign(); check(false, "bad journal must abort"); }
            catch (InvalidDataException) { }
            check(Current() == original && File.ReadAllText(journal) == "{", "both originals survive a bad journal");
            File.WriteAllText(journal, "{}");
            using (File.Open(journal, FileMode.Open, FileAccess.Read, FileShare.Read))
            {
                try { Assign(); check(false, "failed journal update must abort"); }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
                check(Current() == original, "shortcut still intact when journal replacement is refused");
            }
            check(Assign() == 1 && Assign() == 0, "only the first assignment changes the shortcut");
            check(AppIconStore.LoadBackups(journal)[path.ToUpperInvariant()] == original, "original path and index saved");
            AppIconStore.RestoreShortcuts(exe, journal, [path]);
            check(Current() == original && AppIconStore.LoadBackups(journal).Count == 0, "exact shortcut restoration");
            Assign();
            string manual = Path.Combine(temp, "manual.ico") + ",0";
            using (var link = ShellLink.Open(path, write: true))
            {
                link.IconLocation = manual;
                link.Save();
            }
            AppIconStore.RestoreShortcuts(exe, journal, [path]);
            check(Current() == manual, "a later manual choice wins");
            Assign();
            AppIconStore.RestoreShortcuts(exe, journal, [path]);
            check(Current() == manual, "the newer manual choice becomes the new original");
        });
        run("IconNamesAreCleaned", () =>
        {
            (string, string)[] cases =
            [
                ("Discord__Dark___macOS_26.2___VGpMiSdUqI_icns-f048a3f6c5", "Discord (Dark) macOS 26.2"),
                ("Brave_OATsGHKcn2_icns-4677622932", "Brave"),
                ("Figma_GdeyafL4j1-4a53dc97aa", "Figma"),
                ("Counter-Strike_2_qaj0ACp4Mz_icns-948f1629ba", "Counter-Strike 2"),
                ("Visual_Studio_Code_o1GFnO5Z5v_icns-e0787d4c80", "Visual Studio Code"),
                ("Terminal__MacOS_Tahoe__yqUGh6O6LH_icns-37f531ff27", "Terminal (MacOS Tahoe)"),
                ("Spotify", "Spotify"),
            ];
            foreach (var (file, name) in cases)
                check(IconNames.Clean(file) == name, $"Clean({file}) = '{IconNames.Clean(file)}', wanted '{name}'");
        });

        run("ProgramsAreMatched", () =>
        {
            KnownProgram[] pc =
            [
                new("discord.exe", "Discord"),
                new("chrome.exe", "Google Chrome"),
                new("olk.exe", "Outlook"),
                new("code.exe", "Visual Studio Code"),
                new("windowsterminal.exe", "Terminal"),
                new("firefox.exe", "Firefox"),
                new("spotify.exe", "Spotify"),
                new("cs2.exe", "Counter-Strike 2"),
                new("robloxplayerbeta.exe", "Roblox Player"),
                new("robloxstudiobeta.exe", "Roblox Studio"),
            ];
            (string Icon, string? Exe)[] cases =
            [
                ("Discord (Dark) macOS 26.2", "discord.exe"),
                ("low res Google Chrome", "chrome.exe"),
                ("Microsoft Outlook", "olk.exe"),
                ("Visual Studio Code", "code.exe"),
                ("Terminal (MacOS Tahoe)", "windowsterminal.exe"),
                ("Spotify Liquid Glass", "spotify.exe"),
                ("Counter-Strike 2", "cs2.exe"),
                ("Roblox macOS 27 Icon", "robloxplayerbeta.exe"),
                ("low res Roblox Studio", "robloxstudiobeta.exe"),
                ("Tor Browser", null),        // runs as firefox.exe: never guessed
                ("hermes", null),             // no such program here: the icon waits
                ("Proton VPN", null),         // not installed here
            ];
            foreach (var (icon, exe) in cases)
            {
                string? got = IconNames.Match(icon, pc);
                check(got == exe, $"Match({icon}) = {got ?? "none"}, wanted {exe ?? "none"}");
            }
            check(IconNames.IsLowQuality("low res Google Chrome") && !IconNames.IsLowQuality("Google Chrome"), "low res");
        });

        run("ShortcutProgramIsFound", () =>
        {
            check(AppIconStore.ProgramOf(@"C:\Apps\Brave\brave.exe", "") == "brave.exe", "plain target");
            check(AppIconStore.ProgramOf(@"C:\Users\u\AppData\Local\Discord\Update.exe", "--processStart Discord.exe") == "discord.exe",
                  "Squirrel target");
            check(AppIconStore.ProgramOf(@"C:\x\Update.exe", "--processStart \"Slack.exe\" --process-start-args x") == "slack.exe",
                  "Squirrel quoted");
            check(AppIconStore.ProgramOf(@"C:\x\Update.exe", "") is null, "Update.exe alone");
            check(AppIconStore.ProgramOf(@"C:\x\readme.txt", "") is null, "not a program");
        });

        run("BundledIconsComeOnce", () =>
        {
            // Icons that shipped as .icns and ship as .png now: one seen (or deleted) before
            // must not come back after the update; names with dots keep them.
            string dir = Path.Combine(temp, "bundled"), seen = Path.Combine(temp, "bundled.json");
            Directory.CreateDirectory(dir);
            foreach (string f in new[] { "Discord__Dark___macOS_26.2___VGpMiSdUqI_icns-f048a3f6c5.png", "Spotify_Z7.png", "notes.txt" })
                File.WriteAllText(Path.Combine(dir, f), "x");
            File.WriteAllText(seen, """["Discord__Dark___macOS_26.2___VGpMiSdUqI_icns-f048a3f6c5.icns"]""");
            var fresh = AppIconStore.NewBundledFiles(dir, seen).Select(Path.GetFileName).ToList();
            check(fresh.SequenceEqual(["Spotify_Z7.png"]), $"new: {string.Join(", ", fresh)}");
            AppIconStore.MarkSeen(fresh.Select(f => Path.Combine(dir, f!)), seen);
            check(AppIconStore.NewBundledFiles(dir, seen).Count == 0, "all seen after MarkSeen");
            File.Delete(seen);
            check(AppIconStore.NewBundledFiles(dir, seen).Count == 2, "no list: both icons are new");
        });

        run("SetIsReadSafely", () =>
        {
            string set = Path.Combine(temp, "test" + AppIconStore.SetExtension);
            using (var zip = System.IO.Compression.ZipFile.Open(set, System.IO.Compression.ZipArchiveMode.Create))
            {
                void Add(string name, string text)
                {
                    using var w = new StreamWriter(zip.CreateEntry(name).Open());
                    w.Write(text);
                }
                Add("icons/Discord.ico", "ico");
                Add("icons/../../evil.ico", "x");
                Add("other/Spotify.ico", "x");
                Add("set.json", """{"Version":1,"Apps":{"Discord.exe":"Discord","spotify.exe":"Spotify","..\\x.exe":"Discord","notes.txt":"Discord"}}""");
            }
            string folder = Path.Combine(temp, "set");
            var apps = AppIconStore.ExtractSet(set, folder, requireComplete: false);
            try
            {
                AppIconStore.ExtractSet(set, Path.Combine(temp, "incomplete"));
                check(false, "incomplete set must not replace assignments");
            }
            catch (InvalidDataException) { }
            check(apps.Count == 1 && apps.GetValueOrDefault("discord.exe") == "Discord", $"choices: {string.Join(", ", apps)}");
            var files = Directory.GetFiles(folder).Select(Path.GetFileName).ToList();
            check(files.SequenceEqual(["Discord.ico"]), $"files: {string.Join(", ", files)}");
            check(!File.Exists(Path.Combine(temp, "evil.ico")) && !File.Exists(Path.Combine(folder, "..", "..", "evil.ico")), "nothing outside");
        });

        run("IconSetReview", () =>
        {
            var previous = Enumerable.Range(0, 500).ToDictionary(i => $"tool{i}.exe", i => $"old{i}");
            var next = Enumerable.Range(1, 500).ToDictionary(i => $"Tool{i}.exe", i => i < 250 ? $"OLD{i}" : $"new{i}");
            var changes = IconSetPlan.Compare(previous, next);
            check(changes.Length == 252 && changes.Single(c => c.Before is null).Program == "Tool500.exe" &&
                  changes.Single(c => c.After is null).Program == "tool0.exe", "500 assignments including case and restoration");
        });

        run("IconBatchRollback", () => Sta(() =>
        {
            string root = Path.Combine(temp, "icon-batch");
            string library = Directory.CreateDirectory(Path.Combine(root, "library")).FullName;
            string apps = Directory.CreateDirectory(Path.Combine(root, "apps")).FullName;
            string exe = Path.GetFileName(Environment.ProcessPath!).ToLowerInvariant();
            string assigned = Path.Combine(apps, Path.GetFileNameWithoutExtension(exe) + ".ico");
            string journal = Path.Combine(root, "shortcuts.json");
            string linkPath = Path.Combine(root, "app.lnk");
            string original = Path.Combine(root, "old icon.dll") + ",7";
            ShellLink.CreateFixture(linkPath, original);
            string LinkIcon()
            {
                using var link = ShellLink.Open(linkPath);
                return link.IconLocation;
            }
            string input = Path.Combine(root, "set.macwinicons");
            string old = Path.Combine(library, "Paper.ico");
            string preview = Path.Combine(library, "Paper.png");
            File.WriteAllText(old, "old ico");
            File.WriteAllText(preview, "old preview");
            File.WriteAllText(assigned, "old app icon");
            using (var zip = System.IO.Compression.ZipFile.Open(input, System.IO.Compression.ZipArchiveMode.Create))
            {
                using (var icon = zip.CreateEntry("icons/Paper.ico").Open()) icon.Write(Png(64, 4));
                using var file = zip.CreateEntry("set.json").Open();
                System.Text.Json.JsonSerializer.Serialize(file, new AppIconStore.SetFile(1, new() { [exe] = "Paper" }));
            }
            using var plan = IconSetPlan.Prepare(input, new Dictionary<string, string> { [exe] = "Stone" }, library);
            check(plan.Replaced.SequenceEqual(["Paper"]) && plan.Changes.Single().Before == "Stone" &&
                  File.ReadAllText(old) == "old ico", "review leaves library untouched");
            File.Delete(input);   // The reviewed copy is the one installed.
            void Apply(Func<bool> save) => plan.Apply(library, apps, journal, [linkPath], true, save);
            void Intact() => check(File.ReadAllText(old) == "old ico" && File.ReadAllText(preview) == "old preview" &&
                File.ReadAllText(assigned) == "old app icon" && !File.Exists(journal) && LinkIcon() == original,
                "original library, shortcut, journal and program restored");
            using (File.Open(assigned, FileMode.Open, FileAccess.Read, FileShare.Read))
            {
                try { Apply(() => true); check(false, "locked app icon"); }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
            }
            Intact();
            bool reachedSave = false;
            try { Apply(() => { reachedSave = true; return false; }); check(false, "settings failure must undo edits"); }
            catch (IOException) { }
            check(reachedSave, "settings save reached after changing the shortcut");
            Intact();
            Apply(() => true);
            check(LinkIcon() == assigned + ",0" && AppIconStore.LoadBackups(journal)[linkPath] == original &&
                File.ReadAllBytes(assigned).SequenceEqual(File.ReadAllBytes(old)), "approved retry updates files and shortcut");
            check(!Directory.EnumerateFiles(root, "*.bak", SearchOption.AllDirectories).Any(), "committed backups removed");

            // Replacing a profile with no assignments should restore the exact original shortcut.
            using (var zip = System.IO.Compression.ZipFile.Open(input, System.IO.Compression.ZipArchiveMode.Create))
            using (var file = zip.CreateEntry("set.json").Open())
                System.Text.Json.JsonSerializer.Serialize(file, new AppIconStore.SetFile(1, new()));
            using var reset = IconSetPlan.Prepare(input, plan.Apps, library);
            try
            {
                reset.Apply(library, apps, journal, [linkPath], true, () => false);
                check(false, "refused removal must throw");
            }
            catch (IOException) { }
            check(File.Exists(assigned) && LinkIcon() == assigned + ",0" &&
                AppIconStore.LoadBackups(journal)[linkPath] == original, "removal can be undone");
            reset.Apply(library, apps, journal, [linkPath], true, () => true);
            check(!File.Exists(assigned) && File.Exists(old) && LinkIcon() == original &&
                AppIconStore.LoadBackups(journal).Count == 0, "return to exact original without deleting library");
        }));

        run("IconPairAndConcurrentEdit", () => Sta(() =>
        {
            string root = Directory.CreateDirectory(Path.Combine(temp, "pair")).FullName;
            string source = Path.Combine(root, "tile.png");
            string ico = Path.Combine(root, "out.ico");
            string preview = Path.Combine(root, "out.png");
            File.WriteAllBytes(source, Png(64, 3));
            File.WriteAllText(ico, "existing icon");
            File.WriteAllText(preview, "existing preview");
            using (File.Open(preview, FileMode.Open, FileAccess.Read, FileShare.Read))
            {
                try { IconImport.Convert(source, ico, preview); check(false, "locked preview"); }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
            }
            check(File.ReadAllText(ico) == "existing icon" && File.ReadAllText(preview) == "existing preview",
                  "both original files survive a rejected preview");
            try
            {
                using var batch = new IconFileBatch();
                batch.Copy(source, ico);
                File.WriteAllText(ico, "concurrent edit");
                File.SetLastWriteTimeUtc(ico, DateTime.UtcNow.AddMinutes(2));
            }
            catch (IconRecoveryException) { }
            check(File.ReadAllText(ico) == "concurrent edit" &&
                  File.ReadAllText(Directory.GetFiles(root, "*.bak").Single()) == "existing icon",
                  "a new edit is preserved and the original backup retained");
        }));

        run("IcnsBecomesIco", () => Sta(() =>
        {
            // A 512 px macOS-style icon: a square drawn in the middle 80 % of the canvas.
            byte[] png = Png(512, 52);
            byte[] icns = Icns(("ic07", Png(128, 13)), ("ic09", png), ("TOC ", new byte[8]));
            check(IconImport.LargestIcnsPng(icns) is byte[] best && best.SequenceEqual(png), "largest PNG picked");
            string source = Path.Combine(temp, "Test_App_aBcDeFgHiJ_icns-0123456789.icns");
            File.WriteAllBytes(source, icns);
            string ico = Path.Combine(temp, "test.ico"), preview = Path.Combine(temp, "test.png");
            IconImport.Convert(source, ico, preview);

            byte[] data = File.ReadAllBytes(ico);
            int count = BinaryPrimitives.ReadUInt16LittleEndian(data.AsSpan(4));
            check(count == IconImport.Sizes.Length, $"{count} images in the .ico");
            var frames = new IconBitmapDecoder(new MemoryStream(data), BitmapCreateOptions.None, BitmapCacheOption.OnLoad).Frames;
            check(frames.Max(f => f.PixelWidth) == 256, "a 256 px image");
            // Trimmed: the drawn square fills the whole icon (as Windows icons do), not 80 %.
            var big = frames.First(f => f.PixelWidth == 256);
            var pixels = new byte[256 * 256 * 4];
            new FormatConvertedBitmap(big, PixelFormats.Bgra32, null, 0).CopyPixels(pixels, 256 * 4, 0);
            int firstOpaque = Enumerable.Range(0, 256).First(x => pixels[(128 * 256 + x) * 4 + 3] > 128);
            check(firstOpaque <= 2, $"margin after trimming: {firstOpaque} px");
            check(File.Exists(preview), "preview written");
        }));
    }

    private static void Sta(Action work)
    {
        Exception? error = null;
        var thread = new Thread(() =>
        {
            try { work(); } catch (Exception ex) { error = ex; }
        });
        thread.SetApartmentState(ApartmentState.STA);
        thread.Start();
        thread.Join();
        if (error is not null) throw error;
    }

    private static byte[] Png(int size, int margin)
    {
        var visual = new DrawingVisual();
        using (var dc = visual.RenderOpen())
            dc.DrawRectangle(Brushes.MediumPurple, null, new Rect(margin, margin, size - 2 * margin, size - 2 * margin));
        var bitmap = new RenderTargetBitmap(size, size, 96, 96, PixelFormats.Pbgra32);
        bitmap.Render(visual);
        var encoder = new PngBitmapEncoder();
        encoder.Frames.Add(BitmapFrame.Create(bitmap));
        using var stream = new MemoryStream();
        encoder.Save(stream);
        return stream.ToArray();
    }

    private static byte[] Icns(params (string Type, byte[] Data)[] entries)
    {
        using var stream = new MemoryStream();
        void Be(uint v)
        {
            Span<byte> b = stackalloc byte[4];
            BinaryPrimitives.WriteUInt32BigEndian(b, v);
            stream.Write(b);
        }
        stream.Write("icns"u8);
        Be((uint)(8 + entries.Sum(e => 8 + e.Data.Length)));
        foreach (var (type, data) in entries)
        {
            stream.Write(System.Text.Encoding.ASCII.GetBytes(type));
            Be((uint)(8 + data.Length));
            stream.Write(data);
        }
        return stream.ToArray();
    }
}
