# SPDX-License-Identifier: Apache-2.0
"""The review runner's watchdog and report handling, with a fake codex."""

import os
import shutil
import sys
import tempfile
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))

from imce_os.model import StateError  # noqa: E402
from imce_os.review import Watchdog, free_report_path, report_problem, run_review  # noqa: E402

SUBJECT = "SUBJECT: " + "a" * 64

# Counts its invocations, emits events on stdout (as --json does) and
# writes the report named by -o. FAKE_MODES lists one mode per invocation
# (the last repeats): "silent" emits nothing, "stalls" one event and then
# nothing, "unfinished" omits the VERDICT line, "bad_subject" names no
# digest, "ok" finishes. Every invocation also floods standard error,
# more than a pipe holds.
FAKE_CODEX = f"""#!/usr/bin/env python3
import os, sys, time
from pathlib import Path
count = Path(os.environ["FAKE_COUNT"])
n = int(count.read_text()) if count.exists() else 0
count.write_text(str(n + 1))
modes = os.environ["FAKE_MODES"].split(",")
mode = modes[min(n, len(modes) - 1)]
sys.stderr.write("progress\\n" * 50000)
sys.stderr.flush()
if mode == "silent":
    time.sleep(60)
print('{{"type": "thread.started"}}', flush=True)
if mode == "stalls":
    time.sleep(60)
out = Path(sys.argv[sys.argv.index("-o") + 1])
root = sys.argv[sys.argv.index("-C") + 1]
subject = "SUBJECT: abc" if mode == "bad_subject" else "{SUBJECT}"
verdict = "" if mode == "unfinished" else "VERDICT: accept\\n"
out.write_text(f"{{subject}}\\n\\nChecked {{root}}/cmake and {{Path.home()}}/x.\\n\\n{{verdict}}")
"""


class ReviewTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp)
        self.codex = self.tmp / "codex"
        self.codex.write_text(FAKE_CODEX)
        self.codex.chmod(0o755)
        self.count = self.tmp / "count"
        os.environ["FAKE_COUNT"] = str(self.count)
        self.root = self.tmp / "repo"
        self.root.mkdir()
        self.out = self.root / "review.md"
        self.watchdog = Watchdog(start=1, idle=1, total=5, retries=1, poll=0.1)

    def review(self, modes: str) -> tuple[str, int]:
        os.environ["FAKE_MODES"] = modes
        return run_review(self.root, "prompt", self.out, codex=str(self.codex),
                          watchdog=self.watchdog)

    def review_fails(self, modes: str) -> None:
        with self.assertRaises(StateError):
            self.review(modes)
        self.assertFalse(self.out.exists())

    def invocations(self) -> int:
        return int(self.count.read_text())

    def test_report_is_finished_for_recording(self) -> None:
        verdict, _ = self.review("ok")
        self.assertEqual(verdict, "VERDICT: accept")
        lines = self.out.read_text().splitlines()
        self.assertEqual(lines[0], SUBJECT)
        self.assertTrue(lines[2].startswith("Reviewer: codex"))
        self.assertIn("Checked <repo>/cmake and <home>/x.", lines)
        self.assertEqual(self.invocations(), 1)

    def test_a_stalled_attempt_is_stopped_and_retried(self) -> None:
        for modes in ("silent,ok", "stalls,ok"):
            with self.subTest(modes=modes):
                self.count.unlink(missing_ok=True)
                self.out.unlink(missing_ok=True)
                started = time.monotonic()
                self.assertEqual(self.review(modes)[0], "VERDICT: accept")
                self.assertEqual(self.invocations(), 2)
                self.assertLess(time.monotonic() - started, 10)  # not the 60s sleep

    def test_every_attempt_stalling_fails(self) -> None:
        self.review_fails("stalls")
        self.assertEqual(self.invocations(), 2)  # one retry

    def test_reports_the_recorder_refuses_are_refused(self) -> None:
        for modes in ("unfinished", "bad_subject"):
            with self.subTest(modes=modes):
                self.count.unlink(missing_ok=True)
                self.review_fails(modes)
                self.assertEqual(self.invocations(), 2)
        self.assertIsNotNone(report_problem("SUBJECT: abc\n\nVERDICT: accept\n"))
        self.assertIsNone(report_problem(f"{SUBJECT}\n\nVERDICT: return\n"))

    def test_a_report_is_never_overwritten(self) -> None:
        self.out.write_text("recorded\n")
        with self.assertRaises(StateError):
            self.review("ok")
        self.assertEqual(self.out.read_text(), "recorded\n")
        self.assertEqual(free_report_path(self.root, "review"), self.root / "review-2.md")


if __name__ == "__main__":
    unittest.main()
