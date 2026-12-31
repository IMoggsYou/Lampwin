# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

"""Offline checks for the project's Markdown links, translations and release history."""
from datetime import date
from pathlib import Path
import hashlib
import json
import posixpath
import re
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[2]
REPO = "https://github.com/IMoggsYou/Lampwin"
VERSION = re.compile(r"(?:0|[1-9][0-9]*)(?:\.(?:0|[1-9][0-9]*)){2}")
LINK = re.compile(r"""(?:\]\(|(?:href|src)=["']|^\[[^\]]+\]:\s+)([^)\s"'>]+)""", re.M)


def check(ok, message):
    if not ok:
        raise SystemExit(message)


def number(version):
    check(VERSION.fullmatch(version), f"Invalid version {version!r}")
    parts = tuple(map(int, version.split(".")))
    check(max(parts) <= 65535, f"Version exceeds Windows resource limits: {version}")
    return parts


def links(path):
    text = path.read_text(encoding="utf-8-sig")
    text = re.sub(r"^```.*?^```\s*$", "", text, flags=re.M | re.S)
    images = []
    for match in LINK.finditer(text):
        url = urlsplit(match[1])
        if url.scheme or url.netloc or not url.path:
            continue
        target = posixpath.normpath(posixpath.join(path.parent.relative_to(ROOT).as_posix(), unquote(url.path)))
        check(not target.startswith(("/", "../")) and target != "..", f"{path.name}: outside repository: {target}")
        current = ROOT
        for part in Path(target).parts:
            check(part in {child.name for child in current.iterdir()}, f"{path.name}: missing or mis-cased {target}")
            current = current / part
        if target.startswith("docs/media/"):
            images.append(target)
    return images


def gallery(images):
    media = ROOT / "docs/media"
    record = json.loads((media / "gallery.json").read_text(encoding="utf-8"))
    # Patch releases may reuse a reviewed gallery from the same feature line.
    version = number((ROOT / "VERSION").read_text(encoding="ascii").strip())
    captured = number(record["version"])
    check(captured <= version and captured[:2] == version[:2], "Review screenshots for the new version")
    check(hashlib.sha256((ROOT / "assets/MacWin.ico").read_bytes()).hexdigest() == record["icon"],
          "Regenerate the gallery for the new application icon")
    expected = {Path(path).name for path in images} | {"icon.png", "social-preview.png"}
    check(set(record["outputs"]) == expected, "Gallery manifest and README media differ")
    for name in sorted(expected):
        digest = hashlib.sha256((media / name).read_bytes()).hexdigest()
        check(digest == record["outputs"][name], f"Regenerate or review docs/media/{name}")
    check("en-dark/icon-review.png" in record["inputs"], "Missing icon comparison from the README gallery")
    frames = {f"modern/frame{i:04d}.png" for i in range(207)}
    check(frames == {p for p in record["inputs"] if p.startswith("modern/")}, "Incomplete preview input list")
    check(all(re.fullmatch(r"[a-f0-9]{64}", digest) for digest in record["inputs"].values()),
          "Invalid snapshot hash")
    return len(expected)


def history():
    version = number((ROOT / "VERSION").read_text(encoding="ascii").strip())
    text = (ROOT / "CHANGELOG.md").read_text(encoding="utf-8-sig")
    headings = re.findall(r"^## \[([^]]+)\](.*)$", text, re.M)
    check(len(headings) > 1 and headings[0] == ("Unreleased", ""), "Missing Unreleased section")
    latest = headings[1][0]
    check(version >= number(latest), "VERSION is older than the last release")
    for i, (name, suffix) in enumerate(headings[1:], 1):
        number(name)
        check(suffix.startswith(" - "), f"Missing date for {name}")
        date.fromisoformat(suffix[3:])
        if i + 1 < len(headings):
            previous = headings[i + 1][0]
            check(number(previous) < number(name), f"Releases out of order at {name}")
            target = f"compare/v{previous}...v{name}"
        else:
            target = f"releases/tag/v{name}"
        check(text.splitlines().count(f"[{name}]: {REPO}/{target}") == 1, f"Check comparison link for {name}")
    check(text.splitlines().count(f"[Unreleased]: {REPO}/compare/v{latest}...HEAD") == 1, "Stale Unreleased link")
    return len(headings) - 1


if __name__ == "__main__":
    pages = sorted(ROOT.glob("*.md")) + sorted((ROOT / "docs").rglob("*.md"))
    pages.extend([ROOT / "i18n/GLOSSARY.md", ROOT / ".github/PULL_REQUEST_TEMPLATE.md"])
    images = {path.name: links(path) for path in pages}
    check(images["README.md"] and images["README.md"] == images["README.pl.md"],
          "English and Polish screenshots differ")
    assets = gallery(images["README.md"])
    print(f"Checked local links in {len(pages)} documents, {assets} media files and {history()} release entries.")
