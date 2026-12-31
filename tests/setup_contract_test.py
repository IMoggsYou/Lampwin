# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

"""Release contracts that can be checked without running an elevated installer."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]
SETUP = (ROOT / "installer/MacWin.iss").read_text(encoding="utf-8-sig")
RECOVERY = (ROOT / "installer/Maintenance.iss").read_text(encoding="utf-8-sig")


class SetupContract(unittest.TestCase):
    def test_recovery_and_installed_digests_cover_same_binaries(self):
        packaged = set(re.findall(r'^Source: "\{#Bin\}\\(MacWin[^"]*)";', SETUP, re.M))
        self.assertIn("MacWinHelper32.exe", packaged)
        self.assertIn("MacWin.Settings.dll", packaged)
        backed_up = set(re.findall(r"SavePrevious\('(MacWin[^']+)'\)", RECOVERY))
        self.assertEqual(packaged, backed_up)
        checks = re.findall(r"SameDigest\(ExpandConstant\('\{app\}\\([^']+)'\),.*AddBackslash\(Bin\) \+ " +
                            r'"([^"]+)"', SETUP)
        self.assertCountEqual(checks, [(name, name) for name in packaged])

    def test_localized_messages(self):
        used = set(re.findall(r"CustomMessage\('([A-Za-z0-9_]+)'\)", SETUP))
        used.update(re.findall(r"\{cm:([A-Za-z0-9_]+)\}", SETUP))
        files = list((ROOT / "installer/languages").glob("*.isl"))
        self.assertEqual(len(files), 11)
        placeholders = {}
        for file in files:
            text = file.read_text(encoding="utf-8-sig").split("[CustomMessages]", 1)[1]
            pairs = re.findall(r"^([A-Za-z0-9_]+)=(.*)$", text, re.M)
            messages = dict(pairs)
            self.assertEqual(len(pairs), len(messages), file.name)
            self.assertFalse(used - messages.keys(), file.name)
            for key, value in pairs:
                self.assertTrue(value.strip(), (file.name, key))
                args = sorted(re.findall(r"%[1-9]", value))
                self.assertEqual(placeholders.setdefault(key, args), args, (file.name, key))

    def test_settings_views_have_localized_labels(self):
        import json
        english = json.loads((ROOT / "i18n/en.json").read_text(encoding="utf-8-sig"))
        for file in (ROOT / "settings-app").rglob("*.xaml"):
            if "obj" in file.parts or "bin" in file.parts:
                continue
            keys = set(re.findall(r"\{l:Tr (settings\.[\w.]+)\}", file.read_text(encoding="utf-8-sig")))
            self.assertFalse(keys - english.keys(), (file.name, sorted(keys - english.keys())))


if __name__ == "__main__":
    unittest.main()
