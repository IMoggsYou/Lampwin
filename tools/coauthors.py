# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin
"""Prepare local commit messages and the body of an approved squash without changing Git history."""
import argparse
import os
from pathlib import Path
import re
import subprocess

CODEX = b"Co-authored-by: Codex <267193182+codex@users.noreply.github.com>"
IDENTITY = re.compile(rb"^(co-authored-by|signed-off-by)\s*:\s*[^<>\n]*<([^<>\s]+)>\s*$", re.I)
HOOK = b"""#!/bin/sh
# Lampwin co-authorship. Leave unrelated commits alone even on branches without this tool.
case "${LAMPWIN_CODEX-${CODEX_THREAD_ID:+1}}" in
    1) exec python tools/coauthors.py commit "$1" ;;
esac
"""


def git(*args, data=b""):
    return subprocess.check_output(["git", *args], input=data)


def key(line):
    match = IDENTITY.fullmatch(line)
    return tuple(part.lower() for part in match.groups()) if match else None


def trailers(message):
    return git("interpret-trailers", "--parse", data=message).splitlines()


def prepare(message, additions):
    # Git decides what belongs to the trailer block. A quoted example in the body
    # must never count as a signature or be removed from the author's explanation.
    existing = [line for line in trailers(message) if key(line)]
    keep = {}
    for line in existing + list(additions):
        identity = key(line)
        if identity:
            keep.setdefault(identity, CODEX if identity == key(CODEX) else line)
    lines = message.splitlines(keepends=True)
    pending = [key(line) for line in existing]
    for index in reversed(range(len(lines))):
        if not pending:
            break
        if key(lines[index]) == pending[-1]:
            del lines[index]
            pending.pop()
    if pending:
        raise SystemExit("Cannot safely identify the trailer block. Review the message.")
    if not keep:
        return message
    # git commit -s can append a sign-off after an existing co-author. Squashing
    # can also bring in further authors after the first assisted commit.
    if key(CODEX) in keep:
        keep.pop(key(CODEX))
        keep[key(CODEX)] = CODEX
    args = ["interpret-trailers", "--if-exists", "add", "--where", "end"]
    for line in keep.values():
        args.extend(["--trailer", line.decode("utf-8")])
    return git(*args, data=b"".join(lines))


def install():
    if subprocess.run(["git", "config", "--get", "core.hooksPath"], stdout=subprocess.DEVNULL).returncode == 0:
        raise SystemExit("Custom core.hooksPath in use. Integrate the commit command manually.")
    path = Path(git("rev-parse", "--git-path", "hooks/commit-msg").decode().strip())
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.exists() and path.read_bytes() == HOOK:
        return
    with path.open("xb") as stream:
        stream.write(HOOK)
    path.chmod(0o755)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cmds = cli.add_subparsers(dest="action", required=True)
    cmds.add_parser("install")
    cmds.add_parser("commit").add_argument("file", type=Path)
    for action in ("squash", "check"):
        sub = cmds.add_parser(action)
        sub.add_argument("revision_range")
        if action == "squash":
            sub.add_argument("file", type=Path)
        else:
            sub.add_argument("--every-commit", action="store_true",
                             help="Require a final Codex credit on each non-merge commit in an assisted-only range")
    args = cli.parse_args()
    if args.action == "install":
        return install()
    if args.action == "commit":
        additions = [CODEX]
    else:
        additions = []
        commits = git("rev-list", "--reverse", "--no-merges", "--end-of-options", args.revision_range, "--").splitlines()
        if args.action == "check" and args.every_commit and not commits:
            raise SystemExit("No non-merge commits to check.")
        for sha in commits:
            lines = trailers(git("show", "-s", "--format=%B", sha.decode()))
            if args.action == "check":
                credit = [line for line in lines if key(line) == key(CODEX)]
                if credit and credit != [CODEX]:
                    raise SystemExit(f"Duplicate or incorrect Codex credit in {sha.decode()}")
                if args.every_commit and lines[-1:] != [CODEX]:
                    raise SystemExit(f"Missing final Codex credit in {sha.decode()}")
            additions.extend(lines)
        if args.action == "check":
            if os.environ.get("REQUIRE_CODEX") == "1" and CODEX not in additions:
                raise SystemExit("PR declares Codex changes but has no Codex co-author.")
            return
    original = args.file.read_bytes()
    updated = prepare(original, additions)
    if updated != original:
        args.file.write_bytes(updated)


if __name__ == "__main__":
    main()
