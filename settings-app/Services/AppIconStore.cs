// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace MacWin.Settings;

/// <summary>One icon in the library: library\&lt;Id&gt;.ico and its preview .png.</summary>
public sealed record LibraryIcon(string Id, string Name, string IcoPath, string PreviewPath);

/// <summary>A program on this PC that can get an icon (from a Start menu or desktop
/// shortcut, or running with a window).</summary>
public sealed record KnownProgram(string Exe, string Name);

/// <summary>
/// App icons on disk, in %LOCALAPPDATA%\MacWin\icons:
///   library\   the icons the user imported (.ico + .png preview);
///   apps\      &lt;program&gt;.ico for each program that has one - what MacWin's DLL shows on
///              that program's windows (see src/hook/effects/icons.cpp);
///   shortcuts.json   the original icon of every shortcut MacWin changed, to give it back.
/// Shortcuts (Start menu, desktop, taskbar pins) get the same icon, since the taskbar shows
/// a pinned program's shortcut icon rather than its window's.
/// </summary>
public static class AppIconStore
{
    public static string Root { get; } = Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "MacWin", "icons");
    public static string LibraryDir => Path.Combine(Root, "library");
    public static string AppsDir => Path.Combine(Root, "apps");
    private static string ShortcutsFile => Path.Combine(Root, "shortcuts.json");

    // Icons that come with MacWin (installed next to the settings app), and the ones of them
    // already offered once: each is imported a single time, so one the user deleted stays gone.
    public static string BundledDir => Path.Combine(AppContext.BaseDirectory, "app-icons");
    private static string SeenFile => Path.Combine(Root, "bundled.json");

    /// <summary>The bundled icons not imported yet.</summary>
    public static List<string> NewBundledFiles() => NewBundledFiles(BundledDir, SeenFile);

    public static void MarkSeen(IEnumerable<string> files) => MarkSeen(files, SeenFile);

    internal static List<string> NewBundledFiles(string dir, string seenFile)
    {
        if (!Directory.Exists(dir)) return [];
        var seen = Seen(seenFile);
        return Directory.EnumerateFiles(dir)
            .Where(f => IconImport.IsSupported(f) && !seen.Contains(BundleKey(f)))
            .ToList();
    }

    internal static void MarkSeen(IEnumerable<string> files, string seenFile)
    {
        var seen = Seen(seenFile);
        foreach (string f in files) seen.Add(BundleKey(f));
        Directory.CreateDirectory(Path.GetDirectoryName(seenFile)!);
        File.WriteAllText(seenFile + ".tmp", JsonSerializer.Serialize(seen.Order(StringComparer.OrdinalIgnoreCase)));
        File.Move(seenFile + ".tmp", seenFile, overwrite: true);
    }

    // An icon is known by its name without the file type: one that shipped as .icns and
    // now ships as .png is the same icon (and stays gone if the user deleted it). Only an
    // icon file type is cut off - names like "macOS_26.2_..." have dots of their own.
    private static string BundleKey(string file)
    {
        string name = Path.GetFileName(file);
        return IconImport.IsSupported(name) ? Path.GetFileNameWithoutExtension(name) : name;
    }

    private static HashSet<string> Seen(string seenFile)
    {
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        try
        {
            foreach (string name in JsonSerializer.Deserialize<List<string>>(File.ReadAllText(seenFile)) ?? [])
                seen.Add(BundleKey(name));
        }
        catch (Exception ex) when (ex is IOException or JsonException or UnauthorizedAccessException)
        {
            // Nothing offered yet (or an unreadable list): every bundled icon is new.
        }
        return seen;
    }

    public static string AppIconPath(string exe) => Path.Combine(AppsDir, Path.GetFileNameWithoutExtension(exe).ToLowerInvariant() + ".ico");

    // ---- library -----------------------------------------------------------------------

    public static List<LibraryIcon> Library()
    {
        if (!Directory.Exists(LibraryDir)) return [];
        return Directory.GetFiles(LibraryDir, "*.ico")
            .Select(ico => Path.GetFileNameWithoutExtension(ico))
            .Select(id => new LibraryIcon(id, id, Path.Combine(LibraryDir, id + ".ico"), Path.Combine(LibraryDir, id + ".png")))
            .OrderBy(i => i.Name, StringComparer.CurrentCultureIgnoreCase)
            .ToList();
    }

    /// <summary>Converts the file into the library; returns its entry. The name comes from
    /// the file's unless given. An icon of the same name is replaced (a newer version of it).</summary>
    public static LibraryIcon Import(string source, string? name = null)
    {
        Directory.CreateDirectory(LibraryDir);
        name = name is null ? ImportName(source) : SafeFileName(name);
        if (name.Length == 0) name = "Icon";
        var icon = new LibraryIcon(name, name, Path.Combine(LibraryDir, name + ".ico"), Path.Combine(LibraryDir, name + ".png"));
        IconImport.Convert(source, icon.IcoPath, icon.PreviewPath);
        return icon;
    }

    internal static string ImportName(string path)
    {
        string id = SafeFileName(IconNames.Clean(Path.GetFileNameWithoutExtension(path)));
        return id.Length == 0 ? "Icon" : id;
    }

    public static void Delete(LibraryIcon icon)
    {
        File.Delete(icon.IcoPath);
        File.Delete(icon.PreviewPath);
    }

    /// <summary>Empties the library and what the DLL shows. The icons that come with MacWin
    /// count as offered, so they don't come back at the next start.</summary>
    public static void DeleteAll()
    {
        foreach (string dir in new[] { LibraryDir, AppsDir })
        {
            if (!Directory.Exists(dir)) continue;
            foreach (string file in Directory.EnumerateFiles(dir).ToList())
            {
                try
                {
                    File.Delete(file);
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
                {
                    // In use for a moment (a preview being read): left for the next clean-up.
                }
            }
        }
        if (Directory.Exists(BundledDir)) MarkSeen(Directory.EnumerateFiles(BundledDir));
    }

    // ---- sets --------------------------------------------------------------------------

    /// <summary>A set: every library icon and the program each one is given to, in one
    /// zip file (icons\&lt;id&gt;.ico + set.json), to keep, switch between or move to another PC.</summary>
    public const string SetExtension = ".macwinicons";

    internal sealed record SetFile(int Version, Dictionary<string, string> Apps);

    public static void SaveSet(string path, IReadOnlyDictionary<string, string> apps)
    {
        string tmp = $"{path}.{Guid.NewGuid():N}.tmp";
        using (var zip = ZipFile.Open(tmp, ZipArchiveMode.Create))
        {
            // The icons are PNG inside already: stored, not compressed again.
            foreach (var icon in Library())
                zip.CreateEntryFromFile(icon.IcoPath, "icons/" + icon.Id + ".ico", CompressionLevel.NoCompression);
            using var json = zip.CreateEntry("set.json").Open();
            JsonSerializer.Serialize(json, new SetFile(1, new Dictionary<string, string>(apps)));
        }
        File.Move(tmp, path, overwrite: true);
    }

    /// <summary>Unpacks a set's icons into `folder` as &lt;id&gt;.ico (they are converted again
    /// on import, like any file: nothing from the set reaches the DLL unchecked) and returns
    /// its choices, program -> icon id.</summary>
    public static Dictionary<string, string> ExtractSet(string path, string folder, bool requireComplete = true)
    {
        using var zip = ZipFile.OpenRead(path);
        var entry = zip.GetEntry("set.json") ?? throw new InvalidDataException("Not a MacWin icon set.");
        if (zip.Entries.Count(e => string.Equals(e.FullName, "set.json", StringComparison.OrdinalIgnoreCase)) != 1)
            throw new InvalidDataException("Ambiguous icon set index.");
        if (entry.Length > SettingsDocument.MaxBytes) throw new InvalidDataException("Icon set index is too large.");
        SetFile set;
        using (var json = entry.Open())
            set = JsonSerializer.Deserialize<SetFile>(json, new JsonSerializerOptions { AllowDuplicateProperties = false }) ?? throw new InvalidDataException("Not a MacWin icon set.");
        if (set.Version != 1 || set.Apps is null) throw new InvalidDataException("Unsupported icon set.");
        Directory.CreateDirectory(folder);
        var ids = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var e in zip.Entries)
        {
            // Only the name is used: an entry can't reach outside the folder.
            string id = Path.GetFileNameWithoutExtension(e.Name);
            if (!e.Name.EndsWith(".ico", StringComparison.OrdinalIgnoreCase)) continue;
            if (e.FullName != "icons/" + e.Name || id.Length == 0 || SafeFileName(id) != id ||
                e.Length > IconImport.MaxBytes)
            {
                if (requireComplete) throw new InvalidDataException("Invalid icon entry.");
                continue;
            }
            if (!ids.Add(id)) throw new InvalidDataException("Duplicate icon name.");
            e.ExtractToFile(Path.Combine(folder, id + ".ico"), overwrite: false);
        }
        var assignments = set.Apps
            .Where(kv => ids.Contains(kv.Value) && kv.Key.Length > 4 &&
                         kv.Key.EndsWith(".exe", StringComparison.OrdinalIgnoreCase) && SafeFileName(kv.Key) == kv.Key)
            .GroupBy(kv => kv.Key.ToLowerInvariant())
            .ToDictionary(g => g.Key, g => g.First().Value);
        // A partial manifest must never be treated as a request to unassign programs.
        if (requireComplete && (assignments.Count != set.Apps.Count ||
            assignments.Values.Distinct(StringComparer.OrdinalIgnoreCase).Count() != assignments.Count))
            throw new InvalidDataException("Incomplete icon set.");
        return assignments;
    }

    internal static void ApplySet(IconSetPlan plan, bool enabled, Func<bool> save)
    {
        lock (ShortcutLock)
            plan.Apply(LibraryDir, AppsDir, ShortcutsFile, Shortcuts(ShortcutFolders()), enabled, save);
        Native.SHChangeNotify(Native.SHCNE_ASSOCCHANGED, Native.SHCNF_IDLIST, IntPtr.Zero, IntPtr.Zero);
    }

    private static string SafeFileName(string name)
    {
        foreach (char c in Path.GetInvalidFileNameChars()) name = name.Replace(c, ' ');
        return name.Trim().TrimEnd('.');
    }

    // ---- what the DLL shows ------------------------------------------------------------

    /// <summary>The program shows `icon` from now on (its own windows, its shortcuts).</summary>
    public static void Assign(string exe, LibraryIcon icon, bool shortcuts)
    {
        Directory.CreateDirectory(AppsDir);
        string target = AppIconPath(exe);
        File.Copy(icon.IcoPath, target + ".tmp", overwrite: true);
        File.Move(target + ".tmp", target, overwrite: true);
        if (shortcuts) SetShortcuts(exe, target);
    }

    public static void Unassign(string exe)
    {
        RestoreShortcuts(exe);
        File.Delete(AppIconPath(exe));
    }

    // ---- shortcuts ---------------------------------------------------------------------

    private static IEnumerable<string> ShortcutFolders()
    {
        string appData = Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData);
        yield return Path.Combine(appData, @"Microsoft\Internet Explorer\Quick Launch\User Pinned\TaskBar");
        yield return Environment.GetFolderPath(Environment.SpecialFolder.StartMenu);
        yield return Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
    }

    private static IEnumerable<string> Shortcuts(IEnumerable<string> folders)
    {
        // A subfolder that can't be opened is skipped on its own, not the whole folder with it.
        var options = new EnumerationOptions { RecurseSubdirectories = true, IgnoreInaccessible = true };
        foreach (string folder in folders)
        {
            if (!Directory.Exists(folder)) continue;
            IEnumerable<string> files;
            try
            {
                files = Directory.EnumerateFiles(folder, "*.lnk", options).ToList();
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                continue;
            }
            foreach (string f in files) yield return f;
        }
    }

    /// <summary>The program a shortcut starts: its target, or for Squirrel installs
    /// (Discord, Slack, ...) the "--processStart X.exe" its Update.exe is given.</summary>
    internal static string? ProgramOf(string target, string arguments)
    {
        string exe = Path.GetFileName(target).ToLowerInvariant();
        if (exe == "update.exe")
        {
            const string flag = "--processstart";
            int i = arguments.ToLowerInvariant().IndexOf(flag, StringComparison.Ordinal);
            if (i < 0) return null;
            string rest = arguments[(i + flag.Length)..].Trim().Trim('"');
            int end = rest.IndexOfAny([' ', '"']);
            return (end < 0 ? rest : rest[..end]).ToLowerInvariant();
        }
        return exe.EndsWith(".exe", StringComparison.Ordinal) ? exe : null;
    }

    private static readonly object ShortcutLock = new();

    internal static Dictionary<string, string> LoadBackups(string path)
    {
        try
        {
            var entries = JsonSerializer.Deserialize<Dictionary<string, string>>(File.ReadAllText(path),
                new JsonSerializerOptions { AllowDuplicateProperties = false });
            if (entries is null || entries.Any(e => string.IsNullOrWhiteSpace(e.Key) || e.Value is null))
                throw new InvalidDataException("Invalid shortcut backup");
            return new Dictionary<string, string>(entries, StringComparer.OrdinalIgnoreCase);
        }
        catch (FileNotFoundException) { return new(StringComparer.OrdinalIgnoreCase); }
        catch (DirectoryNotFoundException) { return new(StringComparer.OrdinalIgnoreCase); }
        catch (Exception ex) when (ex is JsonException or ArgumentException)
        {
            throw new InvalidDataException("Invalid shortcut backup", ex);
        }
    }

    private static void SaveBackups(string path, Dictionary<string, string> backups)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        string tmp = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            using (var stream = new FileStream(tmp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                JsonSerializer.Serialize(stream, backups, new JsonSerializerOptions { WriteIndented = true });
                stream.Flush(flushToDisk: true);
            }
            File.Move(tmp, path, overwrite: true);
        }
        finally { File.Delete(tmp); }
    }

    /// <summary>Persist each original before touching the shortcut. If a link is changed by
    /// its owner between assignments, the owner's new icon becomes the one to restore.</summary>
    public static int SetShortcuts(string exe, string icoPath)
    {
        lock (ShortcutLock)
            return SetShortcuts(exe, icoPath, ShortcutsFile, Shortcuts(ShortcutFolders()));
    }

    internal static int SetShortcuts(string exe, string icoPath, string path, IEnumerable<string> shortcuts)
    {
        var backups = LoadBackups(path);
        string wanted = icoPath + ",0";
        int changed = 0;
        foreach (string lnk in shortcuts)
        {
            bool writingBackup = false;
            try
            {
                using var link = ShellLink.Open(lnk, write: true);
                if (ProgramOf(link.Target, link.Arguments) != exe.ToLowerInvariant()) continue;
                string current = link.IconLocation;
                if (string.Equals(current, wanted, StringComparison.OrdinalIgnoreCase)) continue;
                if (!backups.ContainsKey(lnk) || !IsAppIcon(current))
                {
                    backups[lnk] = Original(link);
                    writingBackup = true;
                    SaveBackups(path, backups);
                    writingBackup = false;
                }
                link.IconLocation = wanted;
                link.Save();
                if (path == ShortcutsFile)
                    Native.SHChangeNotify(Native.SHCNE_UPDATEITEM, Native.SHCNF_PATHW, lnk, IntPtr.Zero);
                changed++;
            }
            catch (Exception ex) when (!writingBackup && ex is COMException or IOException or UnauthorizedAccessException)
            {
                // Inaccessible shortcuts are skipped. A failed journal write stops the operation.
            }
        }
        if (changed > 0 && path == ShortcutsFile)
            Native.SHChangeNotify(Native.SHCNE_ASSOCCHANGED, Native.SHCNF_IDLIST, IntPtr.Zero, IntPtr.Zero);
        return changed;
    }

    private static bool IsAppIcon(string location) =>
        location.StartsWith(AppsDir + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase) &&
        location.EndsWith(".ico,0", StringComparison.OrdinalIgnoreCase);

    public static void RestoreShortcuts(string? exe)
    {
        lock (ShortcutLock)
            RestoreShortcuts(exe, ShortcutsFile, Shortcuts(ShortcutFolders()));
    }

    internal static void RestoreShortcuts(string? exe, string path, IEnumerable<string> shortcuts)
    {
        var backups = LoadBackups(path);
        // Only restore an icon still assigned to the shortcut's current program. Never
        // discard an original just because the folder or link is temporarily inaccessible.
        bool changed = false;
        foreach (string lnk in shortcuts)
        {
            try
            {
                using var link = ShellLink.Open(lnk, write: true);
                string? program = ProgramOf(link.Target, link.Arguments);
                if (program is null || (exe is not null && !program.Equals(exe, StringComparison.OrdinalIgnoreCase)))
                    continue;
                if (!link.IconLocation.Equals(AppIconPath(program) + ",0", StringComparison.OrdinalIgnoreCase)) continue;
                // Old copies could assign an icon without recording the shortcut at all.
                link.IconLocation = backups.TryGetValue(lnk, out string? original) ? original : DefaultIcon(link);
                link.Save();
                changed |= backups.Remove(lnk);
                if (path == ShortcutsFile)
                    Native.SHChangeNotify(Native.SHCNE_UPDATEITEM, Native.SHCNF_PATHW, lnk, IntPtr.Zero);
            }
            catch (Exception ex) when (ex is COMException or IOException or UnauthorizedAccessException)
            {
                // Keep the entry for a later retry.
            }
        }
        if (changed) SaveBackups(path, backups);
        if (path == ShortcutsFile)
            Native.SHChangeNotify(Native.SHCNE_ASSOCCHANGED, Native.SHCNF_IDLIST, IntPtr.Zero, IntPtr.Zero);
    }

    /// <summary>What a shortcut showed before any MacWin icon: its own setting, or - when it
    /// already points into MacWin's folder - the program's icon.</summary>
    internal static string Original(ShellLink link) =>
        IsAppIcon(link.IconLocation) ? DefaultIcon(link) : link.IconLocation;

    private static string DefaultIcon(ShellLink link)
    {
        // Squirrel installs (Discord, Slack, ...) keep their icon next to Update.exe.
        if (Path.GetFileName(link.Target).Equals("update.exe", StringComparison.OrdinalIgnoreCase))
        {
            string ico = Path.Combine(Path.GetDirectoryName(link.Target) ?? "", "app.ico");
            if (File.Exists(ico)) return ico + ",0";
        }
        return "";   // the target's own icon
    }


    // ---- programs on this PC -----------------------------------------------------------

    /// <summary>Programs with a Start menu or desktop shortcut, and those running with a
    /// window, by file name.</summary>
    public static List<KnownProgram> Programs()
    {
        var found = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var folders = ShortcutFolders().Concat(
        [
            Environment.GetFolderPath(Environment.SpecialFolder.CommonStartMenu),
            Environment.GetFolderPath(Environment.SpecialFolder.CommonDesktopDirectory),
        ]);
        foreach (string lnk in Shortcuts(folders))
        {
            try
            {
                using var link = ShellLink.Open(lnk);
                if (ProgramOf(link.Target, link.Arguments) is string exe && !found.ContainsKey(exe) && !IsSetupTool(exe))
                    found[exe] = Path.GetFileNameWithoutExtension(lnk);
            }
            catch (Exception ex) when (ex is COMException or IOException or UnauthorizedAccessException)
            {
            }
        }
        foreach (var p in Process.GetProcesses())
        {
            try
            {
                if (p.MainWindowHandle == IntPtr.Zero) continue;
                string exe = p.ProcessName.ToLowerInvariant() + ".exe";
                if (found.ContainsKey(exe)) continue;
                string? description = null;
                try
                {
                    description = p.MainModule?.FileVersionInfo.FileDescription;
                }
                catch (Exception ex) when (ex is System.ComponentModel.Win32Exception or InvalidOperationException)
                {
                    // An elevated program: its file can't be read from here, its name will do.
                }
                found[exe] = string.IsNullOrWhiteSpace(description) ? p.ProcessName : description.Trim();
            }
            catch (Exception ex) when (ex is InvalidOperationException or System.ComponentModel.Win32Exception)
            {
            }
            finally
            {
                p.Dispose();
            }
        }
        return found.Select(kv => new KnownProgram(kv.Key.ToLowerInvariant(), kv.Value))
            .OrderBy(p => p.Name, StringComparer.CurrentCultureIgnoreCase).ToList();
    }

    // Uninstallers and the like have shortcuts too; nobody gives them an icon.
    private static bool IsSetupTool(string exe) =>
        exe.StartsWith("unins", StringComparison.Ordinal) || exe.Contains("uninstall", StringComparison.Ordinal) ||
        exe is "msiexec.exe" or "rundll32.exe";
}
