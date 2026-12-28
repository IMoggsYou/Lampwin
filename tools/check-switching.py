# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin
"""Alternate two already open test clients, stopping if another app gets focus."""
import argparse
import ctypes
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import subprocess
import time
from switch_trace import analyze, parse

user = ctypes.windll.user32
user.GetForegroundWindow.restype = w.HWND
user.GetWindowThreadProcessId.argtypes = [w.HWND, ctypes.POINTER(w.DWORD)]
user.PostMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]


def owner(hwnd):
    pid = w.DWORD()
    user.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
    return pid.value


def available(hwnd):
    cloak = w.DWORD()
    hr = ctypes.windll.dwmapi.DwmGetWindowAttribute(w.HWND(hwnd), 14, ctypes.byref(cloak), ctypes.sizeof(cloak))
    return hr == 0 and not cloak.value and user.IsWindowVisible(hwnd) and not user.IsIconic(hwnd)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--bin", type=Path, default=Path("build/x64/bin"))
    cli.add_argument("--output", type=Path, required=True)
    cli.add_argument("--rounds", type=int, default=100)
    cli.add_argument("--interval-ms", type=int, default=90)
    cli.add_argument("--expect", choices=("on", "off", "observe"), default="observe")
    cli.add_argument("--wait-focus", type=int, default=0, help="Seconds to allow for activating a test client")
    args = cli.parse_args()
    if args.rounds < 1 or args.interval_ms < 1:
        cli.error("Use positive rounds and interval.")
    args.output.mkdir(parents=True, exist_ok=False)
    log = Path(os.environ["LOCALAPPDATA"]) / "MacWin" / "host.log"
    if not user.FindWindowW("MacWinHost_v1", None):
        cli.error("Start one MacWin host before the test.")
    clients = {}
    events = []
    try:
        for arch, name in (("x64", "MacWinTestWindow.exe"), ("x86", "MacWinTestWindow32.exe")):
            path = args.output.resolve() / (arch + ".txt")
            proc = subprocess.Popen([args.bin / name, "--switch-test"], env=dict(os.environ, MACWIN_TEST_TRACE=str(path)))
            limit = time.monotonic() + 6
            while time.monotonic() < limit and proc.poll() is None:
                if path.exists() and b"\n" in path.read_bytes():
                    hwnd = int(path.read_text().split("hwnd=")[1].split()[0], 16)
                    if owner(hwnd) == proc.pid:
                        clients[hwnd] = proc
                        break
                time.sleep(.02)
            else:
                if proc.poll() is None:
                    proc.terminate()
                raise RuntimeError(f"No {arch} test window")
        # Fixtures must finish their initial launch before the first activation.
        time.sleep(1.5)
        limit = time.monotonic() + args.wait_focus
        while user.GetForegroundWindow() not in clients and time.monotonic() < limit:
            time.sleep(.05)
        if args.wait_focus and user.GetForegroundWindow() in clients:
            # Keep the transition from an external app outside the measured interval.
            time.sleep(.3)
        initial = log.stat()
        for _ in range(args.rounds):
            source = user.GetForegroundWindow()
            if source not in clients:
                print("Stopped: another application has focus.")
                break
            if any(owner(h) != p.pid or not available(h) for h, p in clients.items()):
                print("Stopped: a fixture is no longer visible.")
                break
            target = next(h for h in clients if h != source)
            start = time.perf_counter_ns()
            accepted = bool(user.PostMessageW(source, 0x8001, clients[target].pid, target))
            time.sleep(args.interval_ms / 1000)
            actual = user.GetForegroundWindow()
            ok = accepted and actual == target and all(available(h) for h in clients)
            events.append(dict(start_ns=start, source=source, target=target, actual=actual, ok=ok))
            if not ok:
                break
        time.sleep(.25)  # collect the final cue's end record as well as its start
        with log.open("rb") as stream:
            stream.seek(initial.st_size)
            lines = stream.read().decode("utf-8", errors="replace").splitlines()
        pids = {h: p.pid for h, p in clients.items()}
        requests = [s for s in lines if "request for" in s and any(
            f"(pid {pid}," in s or f"(pid {pid})" in s for pid in pids.values())]
        cues = [parse(s) for s in lines if "trace=switch " in s and any(f"pid={pid} " in s for pid in pids.values())]
        inputs = [parse(s) for arch in ("x64", "x86")
                  for s in (args.output / (arch + ".txt")).read_text().splitlines() if s.startswith("input=switch ")]
        counts, matched, errors = analyze(events, pids, inputs, cues, args.expect)
        current = log.stat()
        if current.st_ino != initial.st_ino or current.st_size < initial.st_size:
            errors.append("The host log rotated during the test")
        if counts["confirmed"] != args.rounds:
            errors.append("The switch series was interrupted")
        if requests:
            errors.append("Unexpected lifecycle requests")
        summary = dict(route="SetForegroundWindow", intervalMs=args.interval_ms, requested=args.rounds,
                       lifecycleRequests=len(requests), expected=args.expect, **counts)
        result = dict(**summary, errors=errors, matched=matched, events=events, requests=requests, cues=cues)
        (args.output / "result.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
        print(summary, errors[:4])
        return int(bool(errors))
    finally:
        for hwnd, proc in clients.items():
            if proc.poll() is None and owner(hwnd) == proc.pid:
                user.PostMessageW(hwnd, 0x0010, 0, 0)
        for proc in clients.values():
            proc.wait(timeout=8)


if __name__ == "__main__":
    raise SystemExit(main())
