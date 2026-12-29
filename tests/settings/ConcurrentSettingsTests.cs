// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Diagnostics;
using System.IO;
using System.Text.Json.Nodes;
using MacWin.Settings;

namespace MacWin.Settings.Tests;

// Two real writers, gated by pipes instead of timing. Only test binaries have a
// callback between closing a complete temporary file and replacing the original.
internal static class ConcurrentSettingsTests
{
    private const string Initial = """
        {"settingsVersion":2,"enabled":true,"future":{"id":17},
         "widgets":{"grid":"halves","items":[
           {"id":"w1","type":"notes","text":"start","col":2,"row":0,"unknown":"żółć"}]}}
        """;

    private static string DirectoryFor(string token) =>
        Path.Combine(Path.GetTempPath(), "MacWinWriters-" + Guid.ParseExact(token, "N").ToString("N"));

    private static void Require(bool ok, string detail)
    {
        if (!ok) throw new InvalidDataException(detail);
    }

    private static JsonObject Read(string path) => SettingsDocument.Read(path) ?? throw new FileNotFoundException(path);
    private static JsonNode Note(JsonObject document) => document["widgets"]!["items"]![0]!;

    private static void Save(string path, JsonObject before, string text)
    {
        var edit = (JsonObject)before.DeepClone();
        Note(edit)["text"] = text;
        using var guard = SettingsDocument.Lock(path);
        SettingsDocument.Write(path, SettingsDocument.Merge(before, edit, before, Read(path)), false);
    }

    private sealed class Child : IDisposable
    {
        private readonly Process process;
        public Child(string exe, string token)
        {
            process = Process.Start(new ProcessStartInfo(exe)
            {
                ArgumentList = { "--writer", token }, RedirectStandardInput = true,
                RedirectStandardOutput = true, UseShellExecute = false, CreateNoWindow = true
            }) ?? throw new IOException("Could not start test writer");
        }

        public void Step(string command, string expected)
        {
            process.StandardInput.WriteLine(command);
            string? reply = process.StandardOutput.ReadLineAsync().WaitAsync(TimeSpan.FromSeconds(10))
                                   .GetAwaiter().GetResult();
            Require(reply == expected, $"{command} expected {expected}, received {reply ?? "EOF"}");
        }

        public void Crash()
        {
            Require(!process.HasExited, "Writer exited before interruption");
            process.Kill();
            Require(process.WaitForExit(10000), "Test process did not exit");
        }

        public void Quit()
        {
            process.StandardInput.WriteLine("quit");
            Require(process.WaitForExit(10000) && process.ExitCode == 0, "Writer failed to shut down");
        }

        public void Dispose()
        {
            try { if (!process.HasExited) Crash(); }
            finally { process.Dispose(); }
        }
    }

    public static int Writer(string token)
    {
        string path = Path.Combine(DirectoryFor(token), "fixture.json");
        var before = Read(path);
        if (Console.ReadLine() != "stage") return 2;
        SettingsDocument.BeforeReplace = () =>
        {
            Console.WriteLine("staged");
            if (Console.ReadLine() != "publish") throw new IOException("Unexpected pipe command");
        };
        Save(path, before, "interrupted");
        return 3;
    }

    private static void Alternate(Child host, string path)
    {
        for (int i = 1; i <= 1000; ++i)
        {
            // Both processes start with the same revision, independently of who saves first.
            host.Step("load", "loaded");
            var before = Read(path);
            string text = "Zażółć " + i;
            if (i % 2 == 0)
            {
                using (SettingsDocument.Lock(path)) host.Step("save", "refused");
                Save(path, before, text);
                host.Step("save", "saved");
            }
            else
            {
                host.Step("stage", "staged");
                try { Save(path, before, text); throw new InvalidDataException("C# ignored the host lock"); }
                catch (IOException ex) when ((ex.HResult & 0xffff) is 32 or 33) { }
                host.Step("publish", "saved");
                Save(path, before, text);
            }
            var result = Read(path);
            var item = Note(result);
            Require(result["enabled"]!.GetValue<bool>() == (i % 2 == 0) &&
                    item["row"]!.GetValue<int>() == i % 2 && item["text"]!.GetValue<string>() == text &&
                    item["unknown"]!.GetValue<string>() == "żółć" && result["future"]!["id"]!.GetValue<int>() == 17,
                    $"A change or an unknown field was lost in round {i}: {result}");
        }
        Console.WriteLine("1000 interleavings passed, including 500 lock collisions per writer");
    }

    private static void Conflict(Child host, string path)
    {
        host.Step("load", "loaded");
        Save(path, Read(path), "settings");
        byte[] first = File.ReadAllBytes(path);
        host.Step("conflict", "refused");
        Require(first.SequenceEqual(File.ReadAllBytes(path)), "Host overwrote the settings app");
        var before = Read(path);
        host.Step("load", "loaded");
        host.Step("conflict", "saved");
        byte[] second = File.ReadAllBytes(path);
        try { Save(path, before, "stale"); throw new InvalidDataException("C# missed a conflict"); }
        catch (SettingsConflictException) { }
        Require(Note(Read(path))["text"]!.GetValue<string>() == "host" && second.SequenceEqual(File.ReadAllBytes(path)),
                "Settings app overwrote the host");
        Console.WriteLine("Both conflicting edits refused without changing the last good revision");
    }

    private static void Interrupt(string host, string token, string path, bool native)
    {
        var bytes = File.ReadAllBytes(path);
        var backup = File.ReadAllBytes(path + ".bak");
        using var writer = new Child(native ? host : Environment.ProcessPath!, token);
        if (native) writer.Step("load", "loaded");
        writer.Step("stage", "staged");
        var staged = Directory.GetFiles(DirectoryFor(token), "fixture.json.*.tmp").Single();
        Require(!JsonNode.DeepEquals(Read(path), Read(staged)), "Writer did not stage a change");
        writer.Crash();
        Require(bytes.SequenceEqual(File.ReadAllBytes(path)) && backup.SequenceEqual(File.ReadAllBytes(path + ".bak")),
                "Interruption damaged the original or its backup");
        // Leave the orphan in place until both actual writers have reopened the file and saved again.
        string edit = native ? "restored after host" : "restored after settings";
        Save(path, Read(path), edit);
        using var restart = new Child(host, token);
        restart.Step("load", "loaded");
        restart.Step("save", "saved");
        restart.Quit();
        Require(Note(Read(path))["text"]!.GetValue<string>() == edit, "Lost the first edit after restart");
        File.Delete(staged);
        Console.WriteLine($"Interrupted {(native ? "C++" : "C#")} before replacement, originals and restart verified");
    }

    public static int Run(string host)
    {
        string token = Guid.NewGuid().ToString("N");
        string dir = DirectoryFor(token);
        string path = Path.Combine(dir, "fixture.json");
        Directory.CreateDirectory(dir);
        try
        {
            File.WriteAllText(path, Initial);
            File.WriteAllText(path + ".bak", """{"language":"pl"}""");
            using (var child = new Child(host, token))
            {
                Alternate(child, path);
                Conflict(child, path);
                child.Quit();
            }
            Interrupt(host, token, path, true);
            Interrupt(host, token, path, false);
            return 0;
        }
        catch (Exception ex) { Console.Error.WriteLine(ex); return 1; }
        finally { Directory.Delete(dir, recursive: true); }
    }
}
