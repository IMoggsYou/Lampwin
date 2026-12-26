# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin
"""Exercise the actual Git hook only in a disposable repository."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

TOOL = Path(__file__).resolve().parents[1] / "tools" / "coauthors.py"
CREDIT = "Co-authored-by: Codex <267193182+codex@users.noreply.github.com>"


class CreditTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        (self.root / "tools").mkdir()
        shutil.copy(TOOL, self.root / "tools")
        self.call("git", "init", "-q")
        self.call("git", "config", "user.name", "Test Author")
        self.call("git", "config", "user.email", "test@example.invalid")
        self.call(sys.executable, TOOL, "install")

    def call(self, *args, **env):
        clean = {k: v for k, v in os.environ.items() if not k.startswith(("GIT_", "CODEX_", "LAMPWIN_"))}
        clean.update(GIT_CONFIG_NOSYSTEM="1", GIT_CONFIG_GLOBAL=os.devnull, **env)
        return subprocess.check_output(args, cwd=self.root, env=clean, text=True, encoding="utf-8")

    def commit(self, msg, **env):
        self.call("git", "commit", "-qs", "--allow-empty", "-m", msg, **env)
        return self.call("git", "show", "-s", "--format=%B").strip()

    def test_mixed_squash(self):
        self.assertNotIn(CREDIT, self.commit("Human"))
        self.assertNotIn(CREDIT, self.commit("Manual", CODEX_THREAD_ID="test", LAMPWIN_CODEX="0"))
        self.assertEqual(self.commit("One", CODEX_THREAD_ID="test").count(CREDIT), 1)
        other = "Co-authored-by: Other <other@example.invalid>"
        for initial in (CREDIT, CREDIT + "\n" + CREDIT.upper()):
            msg = self.commit(f"Two\n\n{other}\n{initial}", LAMPWIN_CODEX="1")
            self.assertEqual(msg.lower().count(CREDIT.lower()), 1)
            self.assertIn(CREDIT, msg)
            self.assertIn(other, msg)
            self.assertIn("Signed-off-by: Test Author", msg)
        self.call(sys.executable, TOOL, "check", "HEAD~4..HEAD", REQUIRE_CODEX="1")
        body = self.root / "body.txt"
        body.write_text("Summary\n\nWhy this matters.\n", encoding="utf-8")
        for _ in range(2):
            self.call(sys.executable, TOOL, "squash", "HEAD~4..HEAD", body)
            result = body.read_text(encoding="utf-8")
            for value in (CREDIT, other, "Signed-off-by: Test Author", "Why this matters."):
                self.assertEqual(result.count(value), 1)

    def test_example_in_body(self):
        msg = self.commit(f"Example\n\n{CREDIT}\n\nThis line ends the example.", LAMPWIN_CODEX="1")
        self.assertEqual(msg.count(CREDIT), 2)
        self.assertIn(CREDIT + "\n\nThis line", msg)


if __name__ == "__main__":
    unittest.main()
