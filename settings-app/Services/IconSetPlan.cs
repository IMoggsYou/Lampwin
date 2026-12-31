// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.IO;
using System.Runtime.InteropServices;
using System.Text.Json;

namespace MacWin.Settings;

/// <summary>Make replacements on the target volume. Keep the originals until settings.json
/// has also been saved. A second writer must never be undone by this process.</summary>
internal sealed class IconFileBatch : IDisposable
{
    private readonly List<(string Path, string? Original, DateTime? Written)> _changes = [];
    private bool _committed;

    public void Replace(string path, Action<string> write, DateTime? expected = null)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        string prefix = path + "." + Guid.NewGuid().ToString("N");
        string tmp = prefix + ".tmp";
        try
        {
            write(tmp);
            DateTime stamp = File.GetLastWriteTimeUtc(tmp);
            if (expected.HasValue && File.GetLastWriteTimeUtc(path) != expected.Value)
                throw new IOException("Icon target changed during import.");
            string? old = File.Exists(path) ? prefix + ".bak" : null;
            if (old is null) File.Move(tmp, path);
            else File.Replace(tmp, path, old);
            _changes.Add((path, old, stamp));
        }
        finally { File.Delete(tmp); }
    }

    public void Copy(string source, string target) => Replace(target, tmp => File.Copy(source, tmp));

    public void Remove(string path)
    {
        if (!File.Exists(path)) return;
        string old = path + "." + Guid.NewGuid().ToString("N") + ".bak";
        File.Move(path, old);
        _changes.Add((path, old, null));
    }

    public void Commit() => _committed = true;

    public void Dispose()
    {
        Exception? firstFailure = null;
        for (int i = _changes.Count - 1; i >= 0; --i)
        {
            var (path, old, written) = _changes[i];
            try
            {
                if (_committed)
                {
                    if (old is not null) File.Delete(old);
                    continue;
                }
                if (written.HasValue && File.Exists(path) && File.GetLastWriteTimeUtc(path) != written.Value)
                    throw new IOException("Another edit was made while applying the icon set.");
                if (old is null) File.Delete(path);
                else File.Move(old, path, overwrite: written.HasValue);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                // Leave the .bak available when restoring the original is impossible.
                firstFailure ??= ex;
            }
        }
        _changes.Clear();
        if (!_committed && firstFailure is not null)
            throw new IconRecoveryException(firstFailure);
    }
}

internal sealed class IconRecoveryException(Exception cause) : IOException("Icon rollback was incomplete.", cause);

internal sealed record IconChange(string Program, string? Before, string? After);

/// <summary>Only the validated private copy can be installed after the user reviews a set.</summary>
internal sealed class IconSetPlan : IDisposable
{
    private static readonly StringComparer IgnoreCase = StringComparer.OrdinalIgnoreCase;
    private readonly string _folder;
    private readonly List<LibraryIcon> _icons;
    public IReadOnlyDictionary<string, string> Apps { get; }
    public IReadOnlyList<IconChange> Changes { get; }
    public string[] Replaced { get; }
    internal string PreviewFolder => _folder;

    private IconSetPlan(string folder, List<LibraryIcon> icons, Dictionary<string, string> apps,
                        IReadOnlyDictionary<string, string> previous, string library)
    {
        _folder = folder;
        _icons = icons;
        Apps = apps;
        Changes = Compare(previous, apps);
        Replaced = icons.Where(i => File.Exists(Path.Combine(library, i.Id + ".ico")))
                        .Select(i => i.Id).Order(IgnoreCase).ToArray();
    }

    internal static IconChange[] Compare(IReadOnlyDictionary<string, string> before,
                                         IReadOnlyDictionary<string, string> after)
    {
        var old = new Dictionary<string, string>(before, IgnoreCase);
        var next = new Dictionary<string, string>(after, IgnoreCase);
        return old.Keys.Union(next.Keys, IgnoreCase).Order(IgnoreCase)
            .Select(exe => new IconChange(exe, old.GetValueOrDefault(exe), next.GetValueOrDefault(exe)))
            .Where(change => !IgnoreCase.Equals(change.Before, change.After)).ToArray();
    }

    internal static IconSetPlan Prepare(string archive, IReadOnlyDictionary<string, string> previous, string library,
                                         IProgress<(int Done, int Total)>? progress = null)
    {
        string folder = Directory.CreateTempSubdirectory("Lampwin-icons-").FullName;
        try
        {
            string source = Path.Combine(folder, "input");
            var apps = AppIconStore.ExtractSet(archive, source);
            var files = Directory.GetFiles(source, "*.ico");
            var icons = new List<LibraryIcon>(files.Length);
            foreach (string file in files)
            {
                string id = Path.GetFileNameWithoutExtension(file);
                var icon = new LibraryIcon(id, id, Path.Combine(folder, id + ".ico"), Path.Combine(folder, id + ".png"));
                IconImport.Convert(file, icon.IcoPath, icon.PreviewPath);
                icons.Add(icon);
                progress?.Report((icons.Count, files.Length));
            }
            return new IconSetPlan(folder, icons, apps, previous, library);
        }
        catch
        {
            Clean(folder);
            throw;
        }
    }

    internal void Apply(string library, string appsDir, string journal, IEnumerable<string> shortcuts,
                        bool enabled, Func<bool> save)
    {
        using var batch = new IconFileBatch();
        foreach (var icon in _icons)
        {
            batch.Copy(icon.IcoPath, Path.Combine(library, icon.Id + ".ico"));
            batch.Copy(icon.PreviewPath, Path.Combine(library, icon.Id + ".png"));
        }
        string Target(string exe) => Path.Combine(appsDir, Path.GetFileNameWithoutExtension(exe).ToLowerInvariant() + ".ico");
        foreach (var pair in Apps)
            batch.Copy(Path.Combine(_folder, pair.Value + ".ico"), Target(pair.Key));

        var removed = Changes.Where(c => c.After is null).Select(c => c.Program).ToHashSet(IgnoreCase);
        var backups = AppIconStore.LoadBackups(journal);
        var edits = new List<(string Path, string Original, string Wanted, DateTime Stamp, bool Restore)>();
        foreach (string path in shortcuts.Distinct(IgnoreCase))
        {
            string? program;
            string current, original;
            DateTime stamp;
            try
            {
                stamp = File.GetLastWriteTimeUtc(path);
                using var link = ShellLink.Open(path);
                program = AppIconStore.ProgramOf(link.Target, link.Arguments);
                if (program is null || (!removed.Contains(program) && !Apps.ContainsKey(program))) continue;
                current = link.IconLocation;
                original = AppIconStore.Original(link);
            }
            catch (Exception ex) when (ex is COMException or IOException or UnauthorizedAccessException)
            {
                // An unreadable shortcut is not ours to change. Its journal entry stays.
                continue;
            }

            string assigned = Target(program) + ",0";
            bool restore = !enabled || removed.Contains(program);
            if (restore && !IgnoreCase.Equals(current, assigned)) continue;
            string wanted = restore ? backups.GetValueOrDefault(path, original) : assigned;
            if (IgnoreCase.Equals(current, wanted)) continue;
            if (!restore) backups[path] = original;
            edits.Add((path, current, wanted, stamp, restore));
        }
        // Persist all originals before the first link is replaced. Scan the shell only once per set.
        void SaveJournal() => batch.Replace(journal, tmp => File.WriteAllBytes(tmp, JsonSerializer.SerializeToUtf8Bytes(backups)));
        if (edits.Any(e => !e.Restore)) SaveJournal();
        foreach (var edit in edits)
        {
            batch.Replace(edit.Path, tmp =>
            {
                using var link = ShellLink.Open(edit.Path);
                if (!IgnoreCase.Equals(link.IconLocation, edit.Original)) throw new IOException("Shortcut changed.");
                link.IconLocation = edit.Wanted;
                link.SaveCopy(tmp);
            }, edit.Stamp);
            if (edit.Restore) backups.Remove(edit.Path);
        }
        if (edits.Any(e => e.Restore)) SaveJournal();
        foreach (string exe in removed) batch.Remove(Target(exe));
        if (!save()) throw new IOException("Could not save icon assignments.");
        batch.Commit();
    }

    private static void Clean(string folder)
    {
        try { Directory.Delete(folder, recursive: true); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
    }

    public void Dispose() => Clean(_folder);
}
