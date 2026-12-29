// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Globalization;
using System.IO;
using System.Text.Json;
using System.Text.Json.Serialization;
using Microsoft.Win32;

namespace MacWin.Settings;

// The Privacy page's logic, without WPF and without the real registry, so the tests
// (tests/settings) can run it against a fake PC. PrivacySystem.cs has the real one.

public enum PrivacyHive { Machine, User }

/// <summary>A registry value: its kind and its data as text (numbers in decimal, binary in
/// base64, a multi-string joined with '\0').</summary>
public sealed record RegData(RegistryValueKind Kind, string Text)
{
    public static RegData Dword(int value) => new(RegistryValueKind.DWord, value.ToString(CultureInfo.InvariantCulture));

    public static RegData Sz(string value) => new(RegistryValueKind.String, value);
}

/// <summary>One thing a privacy switch changes.</summary>
public abstract record PrivacyAction
{
    /// <summary>The name of what it changes in the backup; unique in the catalogue.</summary>
    public abstract string BackupKey { get; }

    public abstract bool NeedsAdmin { get; }
}

/// <summary>A registry value: <see cref="Off"/> blocks the feature, <see cref="On"/> is
/// Windows' own behaviour (null: the value is deleted). With <see cref="OnlyIfKeyExists"/>
/// a missing key means "not on this PC" and is never created (services).</summary>
public sealed record RegistryAction(PrivacyHive Hive, string Key, string Name, RegData Off, RegData? On,
                                    bool OnlyIfKeyExists = false) : PrivacyAction
{
    public override string BackupKey => $"reg|{(Hive == PrivacyHive.Machine ? "HKLM" : "HKCU")}\\{Key}|{Name}";

    // HKCU\Software\Policies only takes changes from administrators.
    public override bool NeedsAdmin =>
        Hive == PrivacyHive.Machine || Key.StartsWith(@"Software\Policies\", StringComparison.OrdinalIgnoreCase);
}

/// <summary>An app of the user's (an MSIX package, by its family name) that is uninstalled to
/// block the feature, the way Settings → Apps does; back on opens its page in the Microsoft Store
/// (an app can't be put back silently). Never needs administrator rights, so it never runs in
/// the elevated helper (which may be another account).</summary>
public sealed record PackageAction(string Family, string StoreProductId) : PrivacyAction
{
    public override string BackupKey => "package|" + Family;

    public override bool NeedsAdmin => false;
}

/// <summary>A scheduled task that is disabled to block the feature.</summary>
public sealed record TaskAction(string Path) : PrivacyAction
{
    public override string BackupKey => "task|" + Path;

    public override bool NeedsAdmin => true;
}

/// <summary>What a switch is for, beyond its values existing: a Copilot+ PC's AI features, a lock
/// screen that shows Windows' tips (not Windows Spotlight, which has its own).</summary>
public enum PrivacyNeed { None, CopilotPlus, OwnLockScreenPicture }

/// <summary>One switch of the Privacy page (or of the Tweaks page). Its texts are
/// settings.&lt;texts&gt;.&lt;id&gt;.title and .description. <see cref="Service"/>: a service that is
/// stopped when the switch is turned off and started again when it is turned back on.
/// <see cref="Needs"/>: shown as not available where that is missing (unless MacWin already
/// changed it, so it can always be put back). <see cref="Explorer"/>: the taskbar, Start or
/// File Explorer only show the change once Explorer restarts.</summary>
public sealed record PrivacyTweak(string Id, string Group, PrivacyAction[] Actions, string? Service = null,
                                  string Texts = "privacy", PrivacyNeed Needs = PrivacyNeed.None, bool Explorer = false)
{
    public string TitleKey => $"settings.{Texts}.{Id}.title";

    public string DescriptionKey => $"settings.{Texts}.{Id}.description";

    public bool NeedsAdmin => Actions.Any(a => a.NeedsAdmin);
}

/// <summary>On: Windows does it (its default). Off: blocked. Unavailable: none of what the
/// switch changes exists on this PC, or what it is for (<see cref="PrivacyTweak.Needs"/>).
/// Denied: Windows doesn't let this app read it.</summary>
public enum TweakState { On, Off, Unavailable, Denied }

public sealed record PrivacyChange(PrivacyTweak Tweak, bool TurnOff);

/// <summary>What happened to one switch. Error is one of the codes in <see cref="PrivacyErrors"/>.</summary>
public sealed record PrivacyResult(string Id, bool Ok, string? Error = null, string? Detail = null,
                                   bool PendingInstallation = false);

public static class PrivacyErrors
{
    public const string Access = "access";       // Windows refused the change
    public const string NotKept = "notKept";     // written, but Windows reads something else back
    public const string Backup = "backup";       // no usable backup: nothing was changed
    public const string Cancelled = "cancelled"; // the administrator prompt was declined
    public const string Other = "other";
}

/// <summary>What the page reads and changes on the PC.</summary>
public interface IPrivacySystem
{
    /// <summary>Null when the value does not exist.</summary>
    RegData? ReadValue(PrivacyHive hive, string key, string name);

    bool KeyExists(PrivacyHive hive, string key);

    void WriteValue(PrivacyHive hive, string key, string name, RegData data);

    void DeleteValue(PrivacyHive hive, string key, string name);

    /// <summary>Null when there is no such task.</summary>
    bool? IsTaskEnabled(string path);

    void SetTaskEnabled(string path, bool enabled);

    /// <summary>Best effort: a service that doesn't stop or start is not an error (the
    /// start type decides after the next restart).</summary>
    void SetServiceRunning(string name, bool running);

    /// <summary>Whether the user has the app; null when that can't be told.</summary>
    bool? IsPackageInstalled(string family);

    void RemovePackage(string family);

    void OpenStore(string productId);

    bool Has(PrivacyNeed need);
}

/// <summary>The value or task state before MacWin first changed it.</summary>
public sealed class BackupEntry
{
    /// <summary>The registry value did not exist.</summary>
    [JsonPropertyName("absent")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool Absent { get; set; }

    [JsonPropertyName("kind")]
    public string? Kind { get; set; }

    [JsonPropertyName("data")]
    public string? Data { get; set; }

    /// <summary>Scheduled tasks: whether it was enabled.</summary>
    [JsonPropertyName("enabled")]
    public bool? Enabled { get; set; }

    /// <summary>Throws for a kind MacWin could not write back: such a value is never changed.</summary>
    public static BackupEntry FromValue(RegData? value)
    {
        if (value is null) return new BackupEntry { Absent = true };
        if (!PrivacyBackup.IsSupported(value.Kind)) throw new InvalidDataException($"Unsupported registry value kind {value.Kind}");
        return new BackupEntry { Kind = value.Kind.ToString(), Data = value.Text };
    }

    public static BackupEntry FromTask(bool enabled) => new() { Enabled = enabled };

    /// <summary>The value to write back; null: delete it. Throws on an entry that makes no sense.</summary>
    public RegData? ToValue()
    {
        if (Absent) return null;
        if (!Enum.TryParse(Kind, out RegistryValueKind kind) || Data is null || !PrivacyBackup.IsSupported(kind))
            throw new InvalidDataException("Bad registry entry in the privacy backup");
        return new RegData(kind, Data);
    }
}

/// <summary>The originals of everything MacWin changed, by <see cref="PrivacyAction.BackupKey"/>.
/// The first original wins: a value changed twice keeps the state from before MacWin.</summary>
public sealed class PrivacyBackup
{
    [JsonPropertyName("version")]
    public int Version { get; set; } = 1;

    [JsonPropertyName("entries")]
    public Dictionary<string, BackupEntry> Entries { get; set; } = new(StringComparer.Ordinal);

    public static bool IsSupported(RegistryValueKind kind) => kind is RegistryValueKind.DWord or RegistryValueKind.QWord or
        RegistryValueKind.String or RegistryValueKind.ExpandString or RegistryValueKind.MultiString or RegistryValueKind.Binary;
}

public static class TaskXml
{
    private static readonly System.Xml.Linq.XNamespace Ns = "http://schemas.microsoft.com/windows/2004/02/mit/task";

    /// <summary>Whether a task is enabled, from "schtasks /Query /XML": Task/Settings/Enabled,
    /// true when missing (triggers have Enabled elements of their own).</summary>
    public static bool IsEnabled(string xml)
    {
        int start = xml.IndexOf('<');
        var doc = System.Xml.Linq.XDocument.Parse(start > 0 ? xml[start..] : xml);
        string? enabled = doc.Root?.Element(Ns + "Settings")?.Element(Ns + "Enabled")?.Value;
        return enabled is null || !enabled.Trim().Equals("false", StringComparison.OrdinalIgnoreCase);
    }
}

/// <summary>The backup on disk (%LOCALAPPDATA%\MacWin\privacy\backup.json). It is replaced in
/// one step (write a copy, then rename), so a crash leaves the old or the new one, never half.</summary>
public sealed class PrivacyBackupFile(string path)
{
    private static readonly JsonSerializerOptions Options = new() { WriteIndented = true };

    public string Path { get; } = path;

    /// <summary>An empty backup when there is no file. Throws when the file can't be read or
    /// is damaged: then nothing may be changed, or its originals would be lost.</summary>
    public PrivacyBackup Load()
    {
        string text;
        try { text = File.ReadAllText(Path); }
        catch (FileNotFoundException) { return new PrivacyBackup(); }
        catch (DirectoryNotFoundException) { return new PrivacyBackup(); }
        var backup = JsonSerializer.Deserialize<PrivacyBackup>(text, Options)
                     ?? throw new InvalidDataException("Empty privacy backup");
        if (backup.Version != 1 || backup.Entries is null || backup.Entries.Values.Any(e => e is null))
            throw new InvalidDataException("Invalid privacy backup");
        backup.Entries = new Dictionary<string, BackupEntry>(backup.Entries, StringComparer.Ordinal);
        return backup;
    }

    /// <summary>Whether MacWin has anything to put back.</summary>
    public bool HasEntries()
    {
        try
        {
            return Load().Entries.Count > 0;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException or InvalidDataException)
        {
            return true;   // a damaged backup: restoring it reports the problem
        }
    }

    public void Save(PrivacyBackup backup)
    {
        Directory.CreateDirectory(System.IO.Path.GetDirectoryName(Path)!);
        string temp = Path + ".tmp";
        using (var stream = new FileStream(temp, FileMode.Create, FileAccess.Write, FileShare.None))
        {
            JsonSerializer.Serialize(stream, backup, Options);
            stream.Flush(flushToDisk: true);
        }
        File.Move(temp, Path, overwrite: true);
    }
}

/// <summary>Reads the switches' states and changes them. Every change is backed up before it is
/// made; a switch whose change fails half way is put back as it was.</summary>
public sealed class PrivacyEngine(IPrivacySystem system, PrivacyBackupFile backupFile)
{
    private enum ActionState { Applied, NotApplied, NotApplicable }

    public TweakState GetState(PrivacyTweak tweak)
    {
        bool any = false, allApplied = true, anyApplied = false;
        foreach (var action in tweak.Actions)
        {
            var state = GetState(action);
            if (state == ActionState.NotApplicable) continue;
            any = true;
            allApplied &= state == ActionState.Applied;
            anyApplied |= state == ActionState.Applied && action is not PackageAction;
        }
        // For a feature this PC doesn't have, a switch would only pretend; one MacWin already
        // turned stays, so it can be turned back.
        if (tweak.Needs != PrivacyNeed.None && !anyApplied && !system.Has(tweak.Needs)) return TweakState.Unavailable;
        return !any ? TweakState.Unavailable : allApplied ? TweakState.Off : TweakState.On;
    }

    private ActionState GetState(PrivacyAction action)
    {
        switch (action)
        {
            case RegistryAction reg:
                if (reg.OnlyIfKeyExists && !system.KeyExists(reg.Hive, reg.Key)) return ActionState.NotApplicable;
                return system.ReadValue(reg.Hive, reg.Key, reg.Name) == reg.Off ? ActionState.Applied : ActionState.NotApplied;
            case TaskAction task:
                return system.IsTaskEnabled(task.Path) switch
                {
                    null => ActionState.NotApplicable,
                    false => ActionState.Applied,
                    true => ActionState.NotApplied,
                };
            case PackageAction package:
                return system.IsPackageInstalled(package.Family) switch
                {
                    null => ActionState.NotApplicable,
                    false => ActionState.Applied,
                    true => ActionState.NotApplied,
                };
            default:
                return ActionState.NotApplicable;
        }
    }

    public IReadOnlyList<PrivacyResult> Apply(IReadOnlyList<PrivacyChange> changes)
    {
        // 1. The originals of everything that will change, saved before anything changes.
        PrivacyBackup backup;
        try
        {
            backup = backupFile.Load();
            bool added = false;
            foreach (var change in changes)
            {
                foreach (var action in ActionsToChange(change))
                {
                    if (backup.Entries.ContainsKey(action.BackupKey)) continue;
                    backup.Entries[action.BackupKey] = Capture(action);
                    added = true;
                }
            }
            if (added) backupFile.Save(backup);
        }
        catch (Exception ex) when (IsExpected(ex) || ex is JsonException)
        {
            return changes.Select(c => new PrivacyResult(c.Tweak.Id, false, PrivacyErrors.Backup, ex.Message)).ToList();
        }

        // 2. The changes, one switch at a time.
        var results = new List<PrivacyResult>();
        int originalCount = backup.Entries.Count;
        foreach (var change in changes)
        {
            var operation = change.TurnOff ? Operation.Off : Operation.On;
            results.Add(ChangeSwitch(change.Tweak, ActionsToChange(change), operation, backup));
        }
        bool backupChanged = backup.Entries.Count != originalCount;

        if (backupChanged)
        {
            try
            {
                backupFile.Save(backup);
            }
            catch (Exception ex) when (IsExpected(ex))
            {
                // The entries that stay behind hold the originals that are back now: restoring
                // them later writes the same values again.
            }
        }
        return results;
    }

    /// <summary>Puts back every original in the backup that belongs to a switch of
    /// <paramref name="catalog"/> (nothing else: the file is the user's, a restore with
    /// administrator rights must not write whatever it says).</summary>
    public IReadOnlyList<PrivacyResult> RestoreAll(IReadOnlyList<PrivacyTweak> catalog)
    {
        PrivacyBackup backup;
        try
        {
            backup = backupFile.Load();
        }
        catch (Exception ex) when (IsExpected(ex) || ex is JsonException)
        {
            return [new PrivacyResult("", false, PrivacyErrors.Backup, ex.Message)];
        }

        var results = new List<PrivacyResult>();
        foreach (var tweak in catalog)
        {
            var entries = tweak.Actions.Where(a => backup.Entries.ContainsKey(a.BackupKey)).ToList();
            if (entries.Count == 0) continue;
            results.Add(ChangeSwitch(tweak, entries, Operation.Restore, backup));
        }
        if (results.Count == 0) return results;

        try
        {
            backupFile.Save(backup);
        }
        catch (Exception ex) when (IsExpected(ex))
        {
            results.Add(new PrivacyResult("", false, PrivacyErrors.Backup, ex.Message));
        }
        return results;
    }

    private enum Operation { Off, On, Restore }

    // An On switch may be a mixture of values. Verify each write against its exact
    // target before consuming any original, even when restoring the whole catalogue.
    private PrivacyResult ChangeSwitch(PrivacyTweak tweak, IEnumerable<PrivacyAction> actions,
                                       Operation operation, PrivacyBackup backup)
    {
        var done = new List<(PrivacyAction Action, BackupEntry Before)>();
        var restored = new List<string>();
        bool pendingInstallation = false;
        try
        {
            foreach (var action in actions)
            {
                if (!backup.Entries.TryGetValue(action.BackupKey, out var original))
                    throw new InvalidDataException("Missing original for this action");
                bool restore = operation == Operation.Restore || (operation == Operation.On && !IsOff(action, original));
                done.Add((action, Capture(action)));
                if (restore) Restore(action, original);
                else if (operation == Operation.Off) WriteOff(action);
                else WriteOn(action);

                if (action is PackageAction package && operation != Operation.Off &&
                    original.Enabled == true && system.IsPackageInstalled(package.Family) == false)
                {
                    // Opening a Store page does not install a package. Keep its original until it returns.
                    pendingInstallation = true;
                    continue;
                }
                bool kept = action switch
                {
                    RegistryAction reg => system.ReadValue(reg.Hive, reg.Key, reg.Name) ==
                        (restore ? original.ToValue() : operation == Operation.Off ? reg.Off : reg.On),
                    TaskAction task => system.IsTaskEnabled(task.Path) ==
                        (restore ? original.Enabled : operation == Operation.On),
                    PackageAction app => system.IsPackageInstalled(app.Family) ==
                        (restore ? original.Enabled : operation == Operation.On),
                    _ => false,
                };
                if (!kept)
                {
                    RollBack(done);
                    return new PrivacyResult(tweak.Id, false, PrivacyErrors.NotKept);
                }
                if (restore) restored.Add(action.BackupKey);
            }
            if (tweak.Service is string service && done.Count > 0)
            {
                if (operation != Operation.Restore || GetState(tweak) == TweakState.On)
                    system.SetServiceRunning(service, operation != Operation.Off);
            }
            foreach (var key in restored) backup.Entries.Remove(key);
            return new PrivacyResult(tweak.Id, true, PendingInstallation: pendingInstallation);
        }
        catch (Exception ex) when (IsExpected(ex))
        {
            RollBack(done);
            return new PrivacyResult(tweak.Id, false, ex is InvalidDataException ? PrivacyErrors.Backup : ErrorCode(ex),
                                     ex.Message);
        }
    }

    private void RollBack(List<(PrivacyAction Action, BackupEntry Before)> done)
    {
        for (int i = done.Count - 1; i >= 0; i--)
        {
            if (done[i].Action is PackageAction) continue;
            try { Restore(done[i].Action, done[i].Before); }
            catch (Exception undo) when (IsExpected(undo))
            {
                // A failed rollback still leaves every original on disk for a later retry.
            }
        }
    }

    // What has to change for the switch to reach its new state: the actions that exist on
    // this PC and aren't there yet.
    private IEnumerable<PrivacyAction> ActionsToChange(PrivacyChange change) =>
        change.Tweak.Actions.Where(a => GetState(a) == (change.TurnOff ? ActionState.NotApplied : ActionState.Applied));

    private BackupEntry Capture(PrivacyAction action) => action switch
    {
        RegistryAction reg => BackupEntry.FromValue(system.ReadValue(reg.Hive, reg.Key, reg.Name)),
        TaskAction task => BackupEntry.FromTask(system.IsTaskEnabled(task.Path) ?? true),
        PackageAction package => BackupEntry.FromTask(system.IsPackageInstalled(package.Family) ?? true),
        _ => throw new NotSupportedException(action.GetType().Name),
    };

    private static bool IsOff(PrivacyAction action, BackupEntry original) => action switch
    {
        RegistryAction reg => !original.Absent && original.Kind == reg.Off.Kind.ToString() && original.Data == reg.Off.Text,
        TaskAction or PackageAction => original.Enabled == false,
        _ => false,
    };

    private void WriteOff(PrivacyAction action)
    {
        if (action is RegistryAction reg) system.WriteValue(reg.Hive, reg.Key, reg.Name, reg.Off);
        else if (action is TaskAction task) system.SetTaskEnabled(task.Path, false);
        else if (action is PackageAction package) system.RemovePackage(package.Family);
    }

    private void WriteOn(PrivacyAction action)
    {
        if (action is RegistryAction reg)
        {
            if (reg.On is null) system.DeleteValue(reg.Hive, reg.Key, reg.Name);
            else system.WriteValue(reg.Hive, reg.Key, reg.Name, reg.On);
        }
        else if (action is TaskAction task) system.SetTaskEnabled(task.Path, true);
        else if (action is PackageAction package) system.OpenStore(package.StoreProductId);
    }

    private void Restore(PrivacyAction action, BackupEntry entry)
    {
        if (action is RegistryAction reg)
        {
            // A service whose key is gone (uninstalled) is not created again.
            if (reg.OnlyIfKeyExists && !system.KeyExists(reg.Hive, reg.Key)) return;
            if (entry.ToValue() is RegData value) system.WriteValue(reg.Hive, reg.Key, reg.Name, value);
            else system.DeleteValue(reg.Hive, reg.Key, reg.Name);
        }
        else if (action is TaskAction task && system.IsTaskEnabled(task.Path) is not null)
        {
            system.SetTaskEnabled(task.Path, entry.Enabled ?? true);
        }
        else if (action is PackageAction package && entry.Enabled == true &&
                 system.IsPackageInstalled(package.Family) == false)
        {
            system.OpenStore(package.StoreProductId);
        }
    }

    // What the registry, the files and schtasks throw; anything else is a bug and is reported as one.
    private static bool IsExpected(Exception ex) => ex is IOException or UnauthorizedAccessException or
        System.Security.SecurityException or InvalidOperationException or ArgumentException or FormatException or
        InvalidDataException or TimeoutException or System.ComponentModel.Win32Exception;

    private static string ErrorCode(Exception ex) =>
        ex is UnauthorizedAccessException or System.Security.SecurityException ? PrivacyErrors.Access : PrivacyErrors.Other;
}
