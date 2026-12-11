# SPDX-License-Identifier: Apache-2.0
"""The review runner's watchdog and report handling, with a fake codex."""

import contextlib
import io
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

# Counts its invocations, floods standard error (more than a pipe holds),
# emits one event on standard output (as --json does) and writes the report
# named by -o. FAKE_MODES lists one mode per invocation (the last repeats):
#   silent       no event, then hangs        stalls      one event, then hangs
#   no_event     a good report, no event     unfinished  no VERDICT line
#   blank, partial, nan  a good report, but only a blank line, an unfinished
#                event or a line that is not JSON (NaN) on stdout
#   indented     the only VERDICT line indented
#   pending      a VERDICT: pending line before the last line
#   minimal_indented  only the SUBJECT and an indented VERDICT line
#   bad_subject  SUBJECT: abc                two_subjects  a second "Subject:" line
#   two_verdicts an indented VERDICT: return before the last line
#   ok           a good report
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
if mode == "blank":
    print("", flush=True)
elif mode == "nan":
    print('{{"type": "progress", "elapsed": NaN}}', flush=True)
elif mode == "partial":
    sys.stdout.write('{{"type":')
    sys.stdout.flush()
elif mode != "no_event":
    print('{{"type": "thread.started"}}', flush=True)
if mode == "stalls":
    time.sleep(60)
out = Path(sys.argv[sys.argv.index("-o") + 1])
root = sys.argv[sys.argv.index("-C") + 1]
head = "SUBJECT: abc" if mode == "bad_subject" else "{SUBJECT}"
body = {{"two_subjects": "  Subject: previous round\\n",
         "two_verdicts": "  VERDICT: return\\n",
         "pending": "VERDICT: pending\\n"}}.get(mode, "")
tail = {{"unfinished": "", "indented": "    VERDICT: accept\\n"}}.get(mode, "VERDICT: accept\\n")
if mode == "minimal_indented":  # nothing between the SUBJECT and the verdict
    out.write_text(f"{{head}}\\n\\n    VERDICT: accept\\n")
else:
    out.write_text(f"{{head}}\\n\\nChecked {{root}}/cmake and {{Path.home()}}/x.\\n{{body}}\\n{{tail}}")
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
        # total is far above the run times, so only start and idle can stop
        # an attempt here.
        self.watchdog = Watchdog(start=1, idle=1, total=30, retries=1, poll=0.1)

    def review(self, modes: str) -> tuple[str, str]:
        """Runs the runner; returns (verdict line, what it reported)."""
        self.count.unlink(missing_ok=True)
        self.out.unlink(missing_ok=True)
        os.environ["FAKE_MODES"] = modes
        self.log = io.StringIO()  # kept when the runner raises
        with contextlib.redirect_stderr(self.log):
            verdict, _ = run_review(self.root, "prompt", self.out, codex=str(self.codex),
                                    watchdog=self.watchdog)
        return verdict, self.log.getvalue()

    def review_fails(self, modes: str) -> str:
        with self.assertRaises(StateError):
            self.review(modes)
        self.assertFalse(self.out.exists())
        self.assertEqual(self.invocations(), 2)  # one retry
        return self.log.getvalue()

    def invocations(self) -> int:
        return int(self.count.read_text())

    def test_report_is_finished_for_recording(self) -> None:
        verdict, log = self.review("ok")
        self.assertEqual((verdict, log), ("VERDICT: accept", ""))
        lines = self.out.read_text().splitlines()
        self.assertEqual(lines[0], SUBJECT)
        self.assertTrue(lines[2].startswith("Reviewer: codex"))
        self.assertIn("Checked <repo>/cmake and <home>/x.", lines)
        self.assertEqual(self.invocations(), 1)

    def test_each_deadline_stops_an_attempt_that_is_retried(self) -> None:
        for modes, reason in (("silent,ok", "no event after 1s"),
                              ("stalls,ok", "no event for 1s")):
            with self.subTest(modes=modes):
                started = time.monotonic()
                verdict, log = self.review(modes)
                self.assertEqual(verdict, "VERDICT: accept")
                self.assertIn("attempt 0 ", log)
                self.assertIn(reason, log)
                self.assertEqual(self.invocations(), 2)
                self.assertLess(time.monotonic() - started, 10)  # not the 60s sleep

    def test_every_attempt_stalling_fails(self) -> None:
        self.assertIn("no event for", self.review_fails("stalls"))

    def test_a_report_without_a_complete_event_is_not_trusted(self) -> None:
        for modes in ("no_event", "blank", "partial", "nan"):
            with self.subTest(modes=modes):
                self.assertIn("no complete event", self.review_fails(modes))

    def test_reports_the_recorder_refuses_are_refused(self) -> None:
        for modes in ("unfinished", "bad_subject", "two_subjects", "two_verdicts",
                      "indented", "pending", "minimal_indented"):
            with self.subTest(modes=modes):
                self.review_fails(modes)
        self.assertIsNotNone(report_problem(f"  \n{SUBJECT}\n\nVERDICT: accept\n"))
        self.assertIsNone(report_problem(f"{SUBJECT}\n\nVERDICT: return\n"))

    def test_a_report_is_never_overwritten(self) -> None:
        self.out.write_text("recorded\n")
        os.environ["FAKE_MODES"] = "ok"
        with self.assertRaises(StateError):
            run_review(self.root, "prompt", self.out, codex=str(self.codex),
                       watchdog=self.watchdog)
        self.assertEqual(self.out.read_text(), "recorded\n")
        self.assertEqual(free_report_path(self.root, "review"), self.root / "review-2.md")


if __name__ == "__main__":
    unittest.main()
