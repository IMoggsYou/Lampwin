# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin
"""Join real switch inputs, WinEvents and rendering by QPC and sequence."""
from collections import defaultdict
from math import ceil, inf
import re


def parse(line):
    return dict(re.findall(r"(\w+)=(\w+)", line))


def analyze(events, pids, inputs, cues, mode):
    errors = []
    matched = []
    delays = []
    successes = [e for e in events if e["ok"]]
    actions = sorted(inputs, key=lambda a: int(a["qpc"]))
    if len(actions) != len(successes):
        errors.append(f"{len(actions)} fixture inputs for {len(successes)} confirmed switches")
    if not successes:
        errors.append("No confirmed switches")
    if any("qpc" not in r for r in cues):
        errors.append("Missing QPC timestamps in the host trace")
    records = sorted((r for r in cues if "qpc" in r), key=lambda r: int(r["qpc"]))
    first = int(actions[0]["qpc"]) if actions else inf
    by_sequence = defaultdict(list)
    for r in records:
        if int(r["qpc"]) >= first:
            by_sequence[r["seq"]].append(r)
    # A previous animation may end after the first input. Do not let its end
    # complete another animation, even if they target the same process.
    warmup = [seq for seq, group in by_sequence.items() if all("frames" in r for r in group)]
    for seq in warmup:
        del by_sequence[seq]
    used = set()
    for index, (event, action) in enumerate(zip(successes, actions)):
        tick = int(action["qpc"])
        until = int(actions[index + 1]["qpc"]) if index + 1 < len(actions) else inf
        pid = pids[event["target"]]
        row = dict(round=index + 1, inputQpc=tick, targetPid=pid)
        matched.append(row)
        if (int(action["hwnd"], 16) != event["source"] or action["focus"] != "1" or
                action["visible"] != "1" or action["iconic"] != "0" or action["cloak"] != "0"):
            errors.append(f"Round {index + 1}: invalid source window")
        if mode == "observe":
            continue
        focus = [r for r in records if r["result"] in ("initial", "focus") and tick <= int(r["qpc"]) < until]
        if len(focus) != 1 or int(focus[0]["pid"]) != pid:
            errors.append(f"Round {index + 1}: expected one foreground event for PID {pid}, found {len(focus)}")
            continue
        seq = focus[0]["seq"]
        row["sequence"] = seq
        used.add(seq)
        group = by_sequence[seq]
        results = [r["result"] for r in group]
        row["results"] = results
        valid = all(int(r["pid"]) == pid for r in group)
        if mode == "native":
            valid &= results == ["focus"] and "frames" not in group[0]
        elif mode == "off":
            valid &= results == ["focus", "policy"] and int(group[-1]["qpc"]) < until
        else:
            valid &= (len(group) == 3 and results[:2] == ["focus", "start"] and
                      int(group[1]["qpc"]) < until and int(group[1].get("freq", 0)) > 0 and
                      int(group[-1].get("frames", 0)) > 1 and
                      (results[-1] == "done" or (until != inf and results[-1] in ("reverse", "replace", "cancel")
                                                and int(group[-1]["qpc"]) >= until)))
            if valid:
                row["startMs"] = (int(group[1]["qpc"]) - tick) * 1000 / int(group[1]["freq"])
                delays.append(row["startMs"])
        if not valid:
            errors.append(f"Round {index + 1}: invalid sequence {seq} ({', '.join(results)})")
    extra = set(by_sequence) - used
    if mode == "native" and warmup:
        errors.append("Unexpected legacy highlight frames")
    if mode != "observe" and extra:
        errors.append(f"Unexpected sequences: {sorted(extra)}")
    measured = [r for group in by_sequence.values() for r in group]
    delays.sort()
    latency = {f"p{p}": round(delays[ceil(len(delays) * p / 100) - 1], 3) for p in (50, 95, 99)} if delays else {}
    summary = dict(confirmed=len(successes), foreground=sum(r["result"] == "focus" for r in measured),
                   started=sum(r["result"] == "start" for r in measured),
                   ended=sum("frames" in r for r in measured), completed=sum(r["result"] == "done" for r in measured),
                   unmatchedEnds=len(warmup), inputToStartMs=latency)
    return summary, matched, errors
