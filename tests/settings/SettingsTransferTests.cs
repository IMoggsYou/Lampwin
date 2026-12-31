// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Text.Json.Nodes;
using MacWin.Settings;

namespace MacWin.Settings.Tests;

/// <summary>General → Your settings: export, import and restore defaults, on JSON only.</summary>
internal static class SettingsTransferTests
{
    private const string Current = """
        {
          "settingsVersion": 3, "enabled": true, "language": "pl",
          "genie": {"style": "classic", "durationMs": 700, "switchAnimations": true, "excludedPrograms": ["game.exe"]},
          "appIcons": {"enabled": true, "apps": {"discord.exe": "discord"}},
          "widgets": {"show": true, "items": [{"id": "w1", "type": "notes", "text": "milk"}]},
          "updates": {"check": false}
        }
        """;

    public static void RunAll(Action<string, Action> run, Action<bool, string> check)
    {
        run("PageCombinationsRoundTrip", () =>
        {
            static JsonObject? RoundTrip(string section, JsonObject options)
            {
                var root = new JsonObject { [section] = options };
                return SettingsTransfer.Import(new JsonObject(), SettingsTransfer.Export(root, "1.0.0"));
            }

            string[] effects = ["system", "genie", "shatter", "fragments", "zoom"];
            foreach (string open in effects)
            foreach (string close in effects)
            {
                var section = new JsonObject
                {
                    ["openAnimation"] = open, ["closeAnimation"] = close,
                    ["openDurationMs"] = 100, ["closeDurationMs"] = 1500,
                };
                check(JsonNode.DeepEquals(RoundTrip("genie", section)?["genie"], section), $"{open} / {close}");
            }
            foreach (int radius in new[] { 0, 1, 8, 15, 40 })
            foreach (int smoothing in new[] { 0, 35, 100 })
            {
                var section = new JsonObject { ["cornerRadius"] = radius, ["cornerSmoothing"] = smoothing };
                check(JsonNode.DeepEquals(RoundTrip("genie", section)?["genie"], section), $"corners {radius}/{smoothing}");
            }
            foreach (string corner in new[] { "topLeft", "topRight", "bottomLeft", "bottomRight" })
            foreach (string action in new[] { "none", "overview", "desktop", "taskView", "start", "notifications",
                                             "lock", "displayOff", "screenSaver" })
            {
                var section = new JsonObject { ["hotCorners"] = new JsonObject { [corner] = action } };
                check(JsonNode.DeepEquals(RoundTrip("desktop", section)?["desktop"], section), $"{corner} / {action}");
            }
            foreach (string type in new[] { "clock", "calendar", "weather", "system", "battery", "network",
                                           "notes", "photo", "countdown", "nowPlaying" })
            foreach (string size in new[] { "small", "medium", "large" })
            {
                if (size == "large" && type is not ("calendar" or "weather" or "notes" or "photo")) continue;
                var entry = new JsonObject { ["id"] = "w1", ["type"] = type, ["size"] = size };
                var section = new JsonObject { ["items"] = new JsonArray(entry) };
                check(JsonNode.DeepEquals(RoundTrip("widgets", section)?["widgets"], section), $"{type} / {size}");
            }
            foreach (bool checkDaily in new[] { false, true })
            foreach (bool autoInstall in new[] { false, true })
            foreach (bool prompt in new[] { false, true })
            {
                var section = new JsonObject { ["check"] = checkDaily, ["autoInstall"] = autoInstall, ["prompt"] = prompt };
                check(JsonNode.DeepEquals(RoundTrip("updates", section)?["updates"], section), "update choices");
            }
            foreach (var date in new[] { "2028-02-29", "2027-02-29" })
            {
                var row = new JsonObject { ["id"] = "w2", ["type"] = "countdown", ["date"] = date };
                var result = RoundTrip("widgets", new JsonObject { ["items"] = new JsonArray(row) });
                check((result is not null) == date.StartsWith("2028", StringComparison.Ordinal), date);
            }
            foreach (var time in new[] { "7:5", "00:00", "23:59", "24:00", "19:60" })
                check((RoundTrip("appearance", new JsonObject { ["dayStart"] = time }) is not null) ==
                      (time is not ("24:00" or "19:60")), time);
        });

        run("ListBoundaries", () =>
        {
            check(SettingsDocument.ProgramListFits([]), "empty user list preserved");
            check(SettingsDocument.ProgramListFits([new string('ą', 2046)]), "full list fits");
            check(!SettingsDocument.ProgramListFits([new string('a', 2047)]), "overflow refused");
            check(SettingsDocument.ProgramListFits([new string('a', 2043), "🔐"]), "two-unit Unicode scalar fits");
            check(!SettingsDocument.ProgramListFits([new string('a', 2044), "🔐"]), "UTF-16 units counted");
        });

        run("SettingsWritersMergeById", () =>
        {
            var before = Parse(Current);
            var edit = Parse(Current);
            edit["widgets"]!["items"]![0]!["text"] = "bread";
            var disk = Parse(Current);
            disk["enabled"] = false;
            disk["widgets"]!["items"]![0]!["row"] = 5;
            disk["widgets"]!["items"]!.AsArray().Insert(0, new JsonObject { ["id"] = "w2", ["type"] = "clock" });
            disk["future"] = 42;
            var merged = SettingsDocument.Merge(before, edit, before, disk);
            check(merged["enabled"]!.GetValue<bool>() == false && merged["future"]!.GetValue<int>() == 42,
                  "tray setting and unknown keys survive");
            var note = merged["widgets"]!["items"]![1]!;
            check(note["row"]!.GetValue<int>() == 5 && note["text"]!.GetValue<string>() == "bread",
                  "new location and edited note survive reordering");
            foreach (var conflict in new[] { "other edit", "delete" })
            {
                if (conflict == "delete") disk["widgets"]!["items"]!.AsArray().RemoveAt(1);
                else disk["widgets"]!["items"]![1]!["text"] = conflict;
                string original = disk.ToJsonString();
                try
                {
                    SettingsDocument.Merge(before, edit, before, disk);
                    check(false, "expected a conflict for " + conflict);
                }
                catch (SettingsConflictException) { }
                check(original == disk.ToJsonString(), "conflict preserves the more recent file");
            }
        });
        run("ExportKeepsSettingsNotIcons", () =>
        {
            var file = JsonNode.Parse(SettingsTransfer.Export(Parse(Current), "1.5.0"))!.AsObject();
            check(file[SettingsTransfer.Marker]?.GetValue<int>() == 1, "export has the marker");
            check(file["genie"]?["style"]?.GetValue<string>() == "classic", "export has the animations");
            check(file["widgets"]?["items"]?.AsArray().Count == 1, "export has the widgets");
            check(file["appIcons"] is null, "export leaves the app icons (files on this PC) out");
        });

        run("ImportReplacesWhatTheFileHas", () =>
        {
            var exported = Parse(SettingsTransfer.Export(Parse(Current), "1.5.0"));
            exported["genie"] = new JsonObject { ["style"] = "scale" };
            exported.Remove("widgets");
            var mine = Parse(Current);
            mine["genie"]!["style"] = "modern";
            var result = SettingsTransfer.Import(mine, exported.ToJsonString());
            check(result?["genie"]?["style"]?.GetValue<string>() == "scale", "import takes the file's animations");
            check(result?["widgets"]?["items"]?.AsArray().Count == 1, "import keeps widgets the file doesn't have");
            check(result?["appIcons"]?["apps"]?["discord.exe"]?.GetValue<string>() == "discord",
                  "import keeps this PC's app icons");
        });

        run("ImportRejectsOtherFiles", () =>
        {
            var mine = Parse(Current);
            check(SettingsTransfer.Import(mine, Current) is null, "a settings.json without the marker");
            check(SettingsTransfer.Import(mine, "not json") is null, "not JSON");
            check(SettingsTransfer.Import(mine, "[1, 2]") is null, "not an object");
            check(SettingsTransfer.Import(mine, """{"lampwinSettings": "yes"}""") is null, "a marker that isn't 1+");
        });

        run("ImportChecksNestedFields", () =>
        {
            string[] bad = [
                """{"lampwinSettings":2,"enabled":false}""",
                """{"lampwinSettings":1,"genie":{"durationMs":"50"}}""",
                """{"lampwinSettings":1,"genie":{"cornerRadius":41}}""",
                """{"lampwinSettings":1,"genie":{"openAnimation":"mystery"}}""",
                """{"lampwinSettings":1,"widgets":{"items":[{"id":"x","type":"notes"},{"id":"x","type":"clock"}]}}""",
                """{"lampwinSettings":1,"widgets":{"place":{"name":"x","latitude":-91,"longitude":1}}}""",
                """{"lampwinSettings":1,"updates":{"autoInstall":0}}""",
                """{"lampwinSettings":1,"desktop":{"hotCorners":{"bottomLeft":"bad"}}}""",
                """{"lampwinSettings":1,"appearance":{"nightStart":"23:00oops"}}""",
                """{"lampwinSettings":1,"island":{"enabled":null}}""",
                """{"lampwinSettings":1,"noInject":["foo\u0000bar"]}""",
                "{\"lampwinSettings\":1,\"noInject\":[\"" + new string('a', 2047) + "\"]}",
            ];
            var input = Parse(Current);
            foreach (string text in bad)
                check(SettingsTransfer.Import(input, text) is null, "reject malformed import " + text[..30]);
            check(JsonNode.DeepEquals(input, Parse(Current)), "bad imports have no side effects");
            var merged = SettingsTransfer.Import(input,
                """{"lampwinSettings":1,"updates":{"prompt":false},"genie":{"future":42}}""")!;
            check(!merged["updates"]!["check"]!.GetValue<bool>() && !merged["updates"]!["prompt"]!.GetValue<bool>(),
                  "partial section keeps the prior update preference");
            check(merged["genie"]!["future"]!.GetValue<int>() == 42 &&
                  merged["genie"]!["durationMs"]!.GetValue<int>() == 700, "known settings and extensions survive");
        });

        run("ImportSkipsWrongShapes", () =>
        {
            var result = SettingsTransfer.Import(Parse(Current),
                """{"lampwinSettings": 1, "genie": "broken", "enabled": "no", "language": "fr", "evil": {"x": 1}}""");
            check(result?["genie"]?["style"]?.GetValue<string>() == "classic", "a genie that isn't an object is skipped");
            check(result?["enabled"]?.GetValue<bool>() == true, "an enabled that isn't true/false is skipped");
            check(result?["language"]?.GetValue<string>() == "fr", "a good value next to them comes in");
            check(result?["evil"] is null, "keys MacWin doesn't know stay out");
        });

        run("DefaultsKeepWidgetsIconsLanguage", () =>
        {
            var result = SettingsTransfer.Defaults(Parse(Current));
            check(result["genie"] is null && result["updates"] is null && result["enabled"] is null,
                  "animations, exclusions and updates go back to the defaults");
            check(result["widgets"]?["items"]?.AsArray().Count == 1, "widgets stay");
            check(result["appIcons"]?["apps"] is JsonObject, "app icons stay");
            check(result["language"]?.GetValue<string>() == "pl", "the language stays");
        });
    }

    private static JsonObject Parse(string json) => JsonNode.Parse(json)!.AsObject();
}
