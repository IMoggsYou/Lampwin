// SPDX-License-Identifier: GPL-3.0-or-later
// MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

using System.Globalization;
using System.Text;

namespace MacWin.Settings;

internal sealed record SearchHit(string Page, string Title, string Section, string Key);

/// <summary>Lightweight metadata. Searching must never create a page or read Windows preferences.</summary>
internal sealed class SettingsSearch
{
    // Wire order of SettingsShow_v1. A new menu arrangement must not change these numbers.
    internal static readonly string[] Pages =
        ["animations", "corners", "widgets", "island", "desktop", "icons", "general", "exclusions", "privacy",
         "tweaks", "about"];

    private readonly List<(SearchHit Hit, string Title, string Terms)> _entries = [];

    internal SettingsSearch(IEnumerable<string> keys, Func<string, string> local, Func<string, string> english)
    {
        foreach (string page in Pages)
        {
            string section = "settings.nav." + page;
            string prefix = "settings." + page + ".";
            string caption = local(section);
            void Add(string key, string words)
            {
                string title = local(key);
                if (title == key || title.Contains('{')) return;
                _entries.Add((new(page, title, caption, key), Fold(title), Fold(english(key) + " " + words)));
            }
            Add(section, page + " " + local(section + ".keywords") + " " + english(section + ".keywords"));
            foreach (string key in keys.Where(k => k.StartsWith(prefix, StringComparison.Ordinal) &&
                (k.EndsWith(".title", StringComparison.Ordinal) || k.EndsWith(".header", StringComparison.Ordinal) ||
                 k.StartsWith("settings.desktop.corners.", StringComparison.Ordinal) ||
                 k.StartsWith("settings.widgets.kind.", StringComparison.Ordinal))))
            {
                string desc = key.EndsWith(".title", StringComparison.Ordinal) ? key[..^5] + "description" : "";
                string terms = desc != "" && local(desc) != desc ? local(desc) : "";
                if (key == "settings.widgets.seconds.title") terms += " " + local("settings.tweaks.clockSeconds.title");
                if (key == "settings.icons.sets.title") terms += " " + local("settings.nav.icons.keywords");
                Add(key, terms);
            }
            if (page is "privacy" or "tweaks")
                foreach (string group in keys.Where(k => k.StartsWith(prefix + "group.", StringComparison.Ordinal)))
                    Add(group, "");
        }
    }

    private static string Fold(string value)
    {
        var result = new StringBuilder();
        foreach (char ch in value.ToLowerInvariant().Normalize(NormalizationForm.FormD))
        {
            if (CharUnicodeInfo.GetUnicodeCategory(ch) == UnicodeCategory.NonSpacingMark) continue;
            result.Append(ch == 'ł' ? 'l' : ch);
        }
        return result.ToString();
    }

    internal SearchHit[] Find(string query)
    {
        string q = Fold(query.Trim());
        if (q.Length == 0) return [];
        return _entries.Where(e => e.Title.Contains(q) || e.Terms.Contains(q))
            .OrderBy(e => e.Title == q ? 0 : e.Title.StartsWith(q, StringComparison.Ordinal) ? 1 :
                          e.Title.Contains(q) ? 2 : 3)
            .Select(e => e.Hit).ToArray();
    }
}
