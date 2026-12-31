"""Decision tests. These require neither Android nor private timing files."""
import copy
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

with patch.object(sys, "path", [str(Path(__file__).resolve().parents[1] / "tools"), *sys.path]):
    import qa


def sample():
    verified = dict(swaps=100, due=100, target=100, decisions=100, evictions=1,
                    same=1, checked=1, estimated=0, pictures=101, policy=19)
    trials = []
    for us, seed in qa.CASES:
        t = dict.fromkeys(qa.COMPARE, 0)
        t.update(us=us, seed=seed, served=100, drops=1)
        trials.append(t)
    return dict(experiment=qa.EXPERIMENT, policy=19,
                captures={"run": dict(recorded=verified, trials=trials)})


class ReplayTests(unittest.TestCase):
    def setUp(self):
        self.a = sample()
        self.b = copy.deepcopy(self.a)
        self.data = self.b["captures"]["run"]

    def test_repetition(self):
        block, review, summary = qa.compare(self.a, self.b)
        self.assertFalse(block or review)
        self.assertEqual(summary["drops"], (1, 1, 0, 0))

    def test_mismatch(self):
        for key in ("due", "target", "decisions", "same", "checked"):
            with self.subTest(key=key), patch.dict(self.data["recorded"], {key: 0}):
                with self.assertRaises(ValueError):
                    qa.compare(self.a, self.b)

    def test_missing_input(self):
        self.b["captures"]["other"] = self.data
        with self.assertRaisesRegex(ValueError, "recordings"):
            qa.compare(self.a, self.b)

    def test_wrong_seed(self):
        self.data["trials"][-1]["seed"] -= 1
        with self.assertRaisesRegex(ValueError, "Unpaired"):
            qa.compare(self.a, self.b)

    def test_short_run(self):
        self.data["trials"][0]["served"] -= 1
        with self.assertRaisesRegex(ValueError, "accounting"):
            qa.compare(self.a, self.b)

    def test_cannot_hide_severe_cut(self):
        self.data["trials"][0]["cut_severe"] += 1
        self.assertTrue(qa.compare(self.a, self.b)[0])

    def test_stress_regression(self):
        for t in self.data["trials"][1:17]:
            t["cut_excess_ns"] += 1
        block, review, summary = qa.compare(self.a, self.b)
        self.assertFalse(block)
        self.assertEqual(len(review), 1)
        self.assertEqual(summary["cut_excess_ns"], (0, 0, 0, 16))
