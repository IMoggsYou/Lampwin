# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from switch_trace import analyze, parse


class Switching(unittest.TestCase):
    def setUp(self):
        self.pids = {1: 11, 2: 22}
        self.events, self.inputs, self.cues = [], [], []
        for i in range(100):
            source = 1 + i % 2
            target = 3 - source
            self.events.append(dict(source=source, target=target, actual=target, ok=True))
            tick = (i + 1) * 100
            self.inputs.append(parse(f"input=switch hwnd={source:08x} qpc={tick} visible=1 iconic=0 cloak=0 focus=1"))
            prefix = f"trace=switch seq={i+5} pid={self.pids[target]} "
            end = "reverse" if i < 99 else "done"
            self.cues.extend([parse(prefix + f"result=focus qpc={tick+1} freq=1000"),
                              parse(prefix + f"result=start qpc={tick+4} freq=1000 lag_ms=0"),
                              parse(prefix + f"result={end} qpc={tick+102} frames=14")])

    def inspect(self, mode="on"):
        return analyze(self.events, self.pids, self.inputs, self.cues, mode)

    def test_previous_end_never_counts(self):
        self.cues.insert(0, parse("trace=switch seq=4 pid=11 result=cancel frames=4 qpc=101"))
        counts, rows, errors = self.inspect()
        self.assertEqual(errors, [])
        self.assertEqual((counts["started"], counts["ended"], counts["unmatchedEnds"]), (100, 100, 1))
        self.assertEqual(len(rows), 100)
        self.assertEqual(counts["inputToStartMs"]["p99"], 4)
        del self.cues[1:7]
        counts, _, errors = self.inspect()
        self.assertEqual((counts["confirmed"], counts["started"], counts["ended"]), (100, 98, 98))
        self.assertEqual(len(errors), 2)

    def test_correct_totals_do_not_hide_wrong_matches(self):
        for index, key, wrong in [(1, "qpc", "201"), (2, "pid", "11"), (2, "frames", "1"),
                                  (4, "seq", "5"), (2, "result", "map"), (-1, "result", "cancel")]:
            with self.subTest(key=key, value=wrong):
                old = self.cues[index][key]
                self.cues[index][key] = wrong
                self.assertTrue(self.inspect()[2])
                self.cues[index][key] = old
        self.cues.append(self.cues[-1])
        self.assertTrue(self.inspect()[2])

    def test_disabled_needs_a_decision_per_input(self):
        self.cues = [r for r in self.cues if "frames" not in r]
        for r in self.cues:
            if r["result"] == "start":
                r["result"] = "policy"
        self.assertEqual(self.inspect("off")[2], [])
        self.assertTrue(self.inspect("on")[2])
        self.cues.clear()
        self.assertTrue(self.inspect("off")[2])

    def test_native_switch_never_renders_a_highlight(self):
        self.assertTrue(self.inspect("native")[2])
        self.cues = [r for r in self.cues if r["result"] == "focus"]
        counts, _, errors = self.inspect("native")
        self.assertEqual(errors, [])
        self.assertEqual((counts["foreground"], counts["started"], counts["ended"]), (100, 0, 0))
        self.cues.append(parse("trace=switch seq=9 pid=22 result=start qpc=503 freq=1000"))
        self.assertTrue(self.inspect("native")[2])
        self.cues.pop()
        del self.cues[1]
        self.assertTrue(self.inspect("native")[2])

    def test_invalid_input_and_absent_clock(self):
        self.inputs[1]["focus"] = "0"
        self.assertTrue(self.inspect()[2])
        self.inputs[1]["focus"] = "1"
        del self.cues[0]["qpc"]
        self.assertTrue(self.inspect()[2])


if __name__ == "__main__":
    unittest.main()
