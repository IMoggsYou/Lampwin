# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin
"""Fetch exactly the installer archive finalized by the upload step."""
import hashlib
import io
import os
from pathlib import Path
import re
import subprocess
import sys
import time
import zipfile


def download(artifact_id):
    if not re.fullmatch(r"[1-9][0-9]*", artifact_id):
        raise ValueError("Missing or invalid installer artifact ID")
    # Listing by name can miss an upload immediately after finalization. Use
    # its immutable ID and retry only transient service or propagation errors.
    endpoint = f"repos/{{owner}}/{{repo}}/actions/artifacts/{artifact_id}/zip"
    for attempt in range(5):
        result = subprocess.run(["gh", "api", endpoint], capture_output=True, timeout=90)
        if result.returncode == 0:
            return result.stdout
        error = re.search(rb"\bHTTP (\d{3})\b", result.stderr)
        if not error or error[1] not in (b"404", b"502", b"503", b"504") or attempt == 4:
            status = error[1].decode() if error else "unknown"
            raise RuntimeError(f"GitHub could not deliver artifact {artifact_id} (HTTP {status})")
        print(f"Artifact {artifact_id} not available yet, retrying", flush=True)
        time.sleep(2**attempt)


def unpack(data, digest, version, output):
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version):
        raise ValueError("Invalid installer version")
    if hashlib.sha256(data).hexdigest() != digest.removeprefix("sha256:").lower():
        raise ValueError("Installer archive SHA-256 differs from the upload step")
    name = f"MacWinSetup-{version}.exe"
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        if archive.namelist() != [name] or not 0 < archive.getinfo(name).file_size <= 256 * 1024 * 1024:
            raise ValueError(f"Expected a single {name} in the installer archive")
        contents = archive.read(name)
    output.mkdir(parents=True, exist_ok=True)
    with (output / name).open("xb") as file:
        file.write(contents)
    print(f"Verified installer archive and extracted {name} ({hashlib.sha256(contents).hexdigest()})")


if __name__ == "__main__":
    version = Path("VERSION").read_text(encoding="ascii").strip()
    unpack(download(os.environ["ARTIFACT_ID"]), os.environ["ARTIFACT_DIGEST"], version, Path(sys.argv[1]))
