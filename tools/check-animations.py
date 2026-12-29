# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin
"""Correlate a test client's input with a running MacWin.exe --trace-animations."""
import argparse
import ctypes
import json
import math
import os
from pathlib import Path
import subprocess
import time

KINDS = ("minimize", "restore", "open", "close")


def parse(line):
    fields = dict(pair.split("=", 1) for pair in line.split())
    return {k: (int(v, 16) if k == "hwnd" else int(v) if v.lstrip("-").isdigit() else v)
            for k, v in fields.items()}


def percentiles(values):
    if not values:
        return None
    ordered = sorted(values)
    return {f"p{p}": round(ordered[math.ceil(p * len(values) / 100) - 1], 3) for p in (50, 95, 99)}


def evaluate(inputs, jobs, mode, rounds, expect):
    errors = []
    events = [e for e in inputs if e["input"] in KINDS]
    sequence = (["open", "close"] * rounds if mode == "open-close" else
                ["open"] + ["minimize", "restore"] * rounds * (2 if mode == "cycle" else 4))
    if [e["input"] for e in events] != sequence:
        errors.append("Unexpected input sequence")
    if sum(e["input"] == "destroy" for e in inputs) != (rounds if mode == "open-close" else 1):
        errors.append("Missing destruction")
    for e in inputs:
        if e["input"] in ("check", "close") and (not e["visible"] or e["iconic"] or e["cloak"]):
            errors.append(f"Unsettled window at {e['qpc']}")
    if expect == "system":
        if any(j["count"] or j["decision"] != "rejected" for j in jobs):
            errors.append("Unexpected custom animation")
        return errors, [], []
    latency, ipc = [], []
    for index, event in enumerate(events):
        end = events[index + 1]["qpc"] if index + 1 < len(events) else math.inf
        matching = [j for j in jobs if j["hwnd"] == event["hwnd"] and KINDS[j["kind"]] == event["input"]
                    and event["qpc"] <= j["ipc"] < end]
        label = f"{index + 1} {event['input']}"
        if len(matching) != 1:
            errors.append(f"{label} expected one request, found {len(matching)}")
            continue
        job = matching[0]
        if job["decision"] == "rejected" or not job["count"]:
            errors.append(f"{label} no successful Present")
            continue
        clock = [job[k] for k in ("ipc", "queue", "start", "draw", "present", "end")]
        if clock != sorted(clock) or job["freq"] <= 0:
            errors.append(f"{label} incomplete timeline")
            continue
        if event["input"] in ("open", "restore") and not job["reveal"] and (mode != "rapid" or end == math.inf):
            errors.append(f"{label} missing reveal signal")
        latency.append((job["present"] - event["qpc"]) * 1000 / job["freq"])
        ipc.append((job["present"] - job["ipc"]) * 1000 / job["freq"])
    return errors, latency, ipc


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("mode", choices=["cycle", "rapid", "open-close"])
    cli.add_argument("--rounds", type=int, default=1)
    cli.add_argument("--arch", choices=["x64", "x86"], default="x64")
    cli.add_argument("--bin", type=Path, default=Path("build/x64/bin"))
    cli.add_argument("--output", type=Path, required=True)
    cli.add_argument("--expect", choices=["custom", "system"], default="custom")
    cli.add_argument("--log", type=Path, default=Path(os.environ["LOCALAPPDATA"]) / "MacWin" / "host.log")
    args = cli.parse_args()
    if args.rounds < 1:
        cli.error("--rounds must be positive")
    args.output.mkdir(parents=True, exist_ok=False)
    path = args.output.resolve() / "input.txt"
    exe = args.bin / ("MacWinTestWindow32.exe" if args.arch == "x86" else "MacWinTestWindow.exe")
    offset = args.log.stat().st_size if args.log.exists() else 0
    proc = subprocess.Popen([exe, "--" + args.mode, str(args.rounds)], env=dict(os.environ, MACWIN_TEST_TRACE=str(path)))
    jobs = []
    requests = []
    expired = time.monotonic() + 15 + args.rounds * 10
    done = None
    while True:
        if args.log.exists():
            with args.log.open("rb") as stream:
                stream.seek(0, 2)
                if stream.tell() < offset:
                    offset = 0
                stream.seek(offset)
                for raw in stream:
                    if not raw.endswith(b"\n"):
                        break
                    offset += len(raw)
                    line = raw.decode("utf-8", errors="replace").strip()
                    if f"trace=anim pid={proc.pid} " in line:
                        jobs.append(parse(line[line.index("trace=anim"):]))
                    if "ipc:" in line and f"(pid {proc.pid}," in line and "request for" in line:
                        requests.append(line)
        if proc.poll() is not None:
            # A close outlives the process. Observe its completion, or report a missing sample.
            if done is None:
                done = time.monotonic()
            if (jobs and len(jobs) >= len(requests)) or time.monotonic() - done > 4:
                break
        if time.monotonic() > expired:
            proc.kill()
            proc.wait()
            break
        time.sleep(0.05)
    inputs = [parse(line) for line in path.read_text().splitlines()] if path.exists() else []
    errors, latency, ipc = evaluate(inputs, jobs, args.mode, args.rounds, args.expect)
    if proc.returncode:
        errors.append(f"Test window exited with {proc.returncode}")
    if args.expect == "system" and requests and not jobs:
        errors.append("IPC received but trace missing. Check --trace-animations.")
    host = "MacWinHost_Dev_v1" if args.log.name == "host-dev.log" else "MacWinHost_v1"
    if args.expect == "system" and not ctypes.windll.user32.FindWindowW(host, None):
        errors.append("No running host to verify the system fallback")
    summary = dict(mode=args.mode, arch=args.arch, rounds=args.rounds, expect=args.expect, pid=proc.pid,
                   clientExit=proc.returncode, samples=len(latency), inputToPresentMs=percentiles(latency),
                   ipcToPresentMs=percentiles(ipc), displayedFrames=None, visualQuality=None, errors=errors)
    (args.output / "result.json").write_text(json.dumps(dict(**summary, inputs=inputs, jobs=jobs, requests=requests),
                                                        indent=2), encoding="utf-8")
    print(json.dumps(summary))
    return int(bool(errors))


if __name__ == "__main__":
    raise SystemExit(main())
