// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.IO;
using System.Text;
using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace MacWin.Settings;

/// <summary>Same size, encoding and nesting limits as the Windows host. A null result
/// means a missing file. An existing file that cannot be read is never a new profile.</summary>
internal static class SettingsDocument
{
    internal const int MaxBytes = 1 << 20;
    internal static bool ProgramListFits(IEnumerable<string> programs)
    {
        int remaining = 2048 - 1;   // MACWIN_LIST_CHARS includes the final empty entry
        foreach (string item in programs)
        {
            if (string.IsNullOrWhiteSpace(item) || item.Contains('\0') || item.Length >= remaining) return false;
            remaining -= item.Length + 1;
        }
        return true;
    }

    internal static bool ValidProgramLists(JsonObject root)
    {
        static bool Fits(JsonObject section, string key)
        {
            if (!section.ContainsKey(key)) return true;
            if (section[key] is not JsonArray list) return false;
            return ProgramListFits(list.Select(node =>
                node is JsonValue v && v.TryGetValue<string>(out string? item) ? item ?? "" : ""));
        }
        return Fits(root, "noInject") && Fits(root, "devAllowlist") &&
               (root["genie"] is not JsonObject genie || Fits(genie, "excludedPrograms"));
    }
    internal static FileStream Lock(string path) =>
        new(path + ".lock", FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);

    // The raw files can omit defaults. Compare projections for the user's edits
    // and raw documents for concurrent writes. Never mutate any caller's copy.
    public static JsonObject Merge(JsonObject before, JsonObject edited, JsonObject original, JsonObject disk)
    {
        var merged = (JsonObject)disk.DeepClone();
        MergeFields(before, edited, original, merged, "");
        return merged;
    }

    private static void MergeFields(JsonObject before, JsonObject edited, JsonObject original, JsonObject disk,
                                    string path)
    {
        foreach (var key in before.Select(p => p.Key).Union(edited.Select(p => p.Key)))
        {
            string field = path.Length == 0 ? key : path + "." + key;
            if (Same(before, edited, key) || Same(edited, disk, key)) continue;
            if (before[key] is JsonObject from && edited[key] is JsonObject to &&
                (disk[key] is JsonObject || (!disk.ContainsKey(key) && !original.ContainsKey(key))))
            {
                var target = disk[key] as JsonObject ?? new JsonObject();
                MergeFields(from, to, original[key] as JsonObject ?? new JsonObject(), target, field);
                disk[key] = target;
            }
            else if (field == "widgets.items" && before[key] is JsonArray previous && edited[key] is JsonArray next)
            {
                // A widget is identified by its id, even if its location and array index changed.
                var current = IndexWidgets(disk[key]);
                MergeFields(IndexWidgets(previous), IndexWidgets(next), IndexWidgets(original[key]), current, field);
                disk[key] = new JsonArray(current.Select(p => p.Value!.DeepClone()).ToArray());
            }
            else
            {
                if (!Same(original, disk, key)) throw new SettingsConflictException(field);
                if (edited.ContainsKey(key)) disk[key] = edited[key]?.DeepClone();
                else disk.Remove(key);
            }
        }
    }

    private static bool Same(JsonObject left, JsonObject right, string key) =>
        left.ContainsKey(key) == right.ContainsKey(key) && JsonNode.DeepEquals(left[key], right[key]);

    private static JsonObject IndexWidgets(JsonNode? list)
    {
        var result = new JsonObject();
        if (list is null) return result;
        if (list is not JsonArray items) throw new InvalidDataException("Invalid widget list");
        foreach (var item in items)
        {
            if (item is not JsonObject obj || obj["id"] is not JsonValue id ||
                !id.TryGetValue<string>(out string? name) || string.IsNullOrEmpty(name) || result.ContainsKey(name))
                throw new InvalidDataException("Invalid or duplicate widget id");
            result[name] = obj.DeepClone();
        }
        return result;
    }
    private static readonly UTF8Encoding Utf8 = new(false, true);
    private static readonly JsonSerializerOptions Formatting = new()
    {
        WriteIndented = true,
        Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
    };

    public static JsonObject? Read(string path)
    {
        try
        {
            using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read | FileShare.Delete);
            if (stream.Length > MaxBytes) throw new InvalidDataException("Settings file too large");
            var bytes = new byte[checked((int)stream.Length)];
            stream.ReadExactly(bytes);
            int skip = bytes.AsSpan().StartsWith(Encoding.UTF8.Preamble) ? 3 : 0;
            return Parse(Utf8.GetString(bytes.AsSpan(skip)));
        }
        catch (FileNotFoundException) { return null; }
        catch (DecoderFallbackException ex) { throw new InvalidDataException("Invalid UTF-8", ex); }
    }

    public static JsonObject Parse(string text)
    {
        if (Utf8.GetByteCount(text) > MaxBytes) throw new InvalidDataException("Settings file too large");
        try
        {
            var options = new JsonDocumentOptions { MaxDepth = 32, AllowDuplicateProperties = false };
            using var document = JsonDocument.Parse(text, options);
            Validate(document.RootElement);
            if (document.RootElement.ValueKind != JsonValueKind.Object)
                throw new InvalidDataException("Expected an object");
            return JsonObject.Create(document.RootElement.Clone())!;
        }
        catch (Exception ex) when (ex is JsonException or InvalidOperationException or ArgumentException)
        {
            throw new InvalidDataException("Invalid settings document", ex);
        }
    }

    private static void Validate(JsonElement element)
    {
        switch (element.ValueKind)
        {
            case JsonValueKind.Object:
                foreach (var member in element.EnumerateObject()) Validate(member.Value);
                break;
            case JsonValueKind.Array:
                foreach (var child in element.EnumerateArray()) Validate(child);
                break;
            case JsonValueKind.Number:
                if (!double.IsFinite(element.GetDouble())) throw new InvalidDataException("Invalid JSON number");
                break;
            case JsonValueKind.String:
                _ = element.GetString();  // Validate escaped UTF-16 as well as the bytes on disk.
                break;
        }
    }

    public static string Serialize(JsonObject root)
    {
        string text = root.ToJsonString(Formatting) + "\n";
        if (Utf8.GetByteCount(text) > MaxBytes) throw new InvalidDataException("Settings file too large");
        return text;
    }

#if MACWIN_SETTINGS_TEST
    internal static Action? BeforeReplace;
#endif
    public static void Write(string path, JsonObject root, bool create, string? backup = null)
    {
        if (!ValidProgramLists(root)) throw new InvalidDataException("Invalid program list");
        string text = Serialize(root);
        string tmp = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            using (var stream = new FileStream(tmp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                stream.Write(Utf8.GetBytes(text));
                stream.Flush(flushToDisk: true);
            }
#if MACWIN_SETTINGS_TEST
            BeforeReplace?.Invoke();
#endif
            if (create) File.Move(tmp, path);
            else File.Replace(tmp, path, backup);
        }
        finally { File.Delete(tmp); }
    }

    // Only after explicit confirmation. Keep both the source .bak and every byte
    // of the damaged file. Never replace a file fixed while the dialog was open.
    public static bool Recover(string path)
    {
        using var guard = Lock(path);
        var saved = Read(path + ".bak");
        if (saved is null) return false;
        try { _ = Read(path); return false; }
        catch (InvalidDataException)
        {
            Write(path, saved, false, path + "." + Guid.NewGuid().ToString("N") + ".damaged");
            return true;
        }
    }
}

internal sealed class SettingsConflictException(string field) : IOException("Conflicting change to " + field);
