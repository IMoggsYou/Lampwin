# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin
"""Verify that only the exact installer uploaded by this build can be published."""
import hashlib
import io
from pathlib import Path
import runpy
import subprocess
import tempfile
import unittest
from unittest.mock import patch
import zipfile

fetch = runpy.run_path(str(Path(__file__).resolve().parents[1] / "tools/ci/fetch-installer.py"))
NAME = "MacWinSetup-1.2.3.exe"


def package(*names, payload=b"fixture"):
    data = io.BytesIO()
    with zipfile.ZipFile(data, "w") as archive:
        for name in names:
            archive.writestr(name, payload)
    return data.getvalue()


class ArchiveTest(unittest.TestCase):
    def test_digest_and_existing_file(self):
        data = package(NAME)
        digest = hashlib.sha256(data).hexdigest()
        with tempfile.TemporaryDirectory() as folder:
            target = Path(folder)
            for changed in [data[:-1], data + b"x"]:
                with self.assertRaises(ValueError):
                    fetch["unpack"](changed, digest, "1.2.3", target)
            self.assertFalse(any(target.iterdir()))
            fetch["unpack"](data, "sha256:" + digest, "1.2.3", target)
            self.assertEqual((target / NAME).read_bytes(), b"fixture")
            with self.assertRaises(FileExistsError):
                fetch["unpack"](data, digest, "1.2.3", target)

    def test_wrong_payload(self):
        with tempfile.TemporaryDirectory() as folder:
            target = Path(folder) / "dist"
            for data in [package(), package(NAME, payload=b""), package("MacWinSetup-1.2.4.exe"),
                         package("sub/" + NAME), package(NAME, "other.txt")]:
                with self.assertRaises(ValueError):
                    fetch["unpack"](data, hashlib.sha256(data).hexdigest(), "1.2.3", target)
                self.assertFalse(target.exists())

    @patch("time.sleep")
    @patch("subprocess.run")
    def test_retry(self, run, sleep):
        with self.assertRaises(ValueError):
            fetch["download"]("0")
        run.assert_not_called()
        run.side_effect = [subprocess.CompletedProcess([], 1, stderr=b"gh: Not Found (HTTP 404)"),
                           subprocess.CompletedProcess([], 0, stdout=b"package")]
        self.assertEqual(fetch["download"]("42"), b"package")
        sleep.assert_called_once_with(1)
        self.assertEqual(run.call_args.args[0][-1], "repos/{owner}/{repo}/actions/artifacts/42/zip")
        run.side_effect = [subprocess.CompletedProcess([], 1, stderr=b"gh: Forbidden (HTTP 403)")]
        with self.assertRaisesRegex(RuntimeError, "403"):
            fetch["download"]("42")
        sleep.assert_called_once()


if __name__ == "__main__":
    unittest.main()
