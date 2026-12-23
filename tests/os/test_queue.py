# SPDX-License-Identifier: Apache-2.0
"""Tests of the serial test queue (research/history/2026-12-23-lead-decision-history.md,
addition "serial test queue", required items 1 to 7).

Expected outcomes follow from the lead's instruction: requests run in
submission order, one at a time, in a clean worktree at exactly the
requested commit; a run cut off is run again from the start; a result is
recorded only against the content the runner ran.
"""

from __future__ import annotations

import json
import os
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools" / "imce-os"
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from imce_os import model, ops, queue  # noqa: E402
from imce_os.model import StateError  # noqa: E402
from test_imce_os import FixtureCase, write  # noqa: E402
from test_repair import commit_all, git  # noqa: E402


class QueueCase(FixtureCase):
    def setUp(self) -> None:
        super().setUp()
        self.fx.proposed_claim()
        write(self.fx.root, "core/api.json", '{"precision": "double"}')
        commit_all(self.fx.root, "fixture")
        self.qtmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.qtmp.cleanup)
        self.qdir = Path(self.qtmp.name) / "queue"
        self.out = Path(self.qtmp.name) / "out"  # outside every tested path
        self.out.mkdir()
        patch = mock.patch.dict(os.environ, {"IMCE_QUEUE_DIR": str(self.qdir)})
        patch.start()
        self.addCleanup(patch.stop)
        self.addCleanup(self.remove_worktree)

    def remove_worktree(self) -> None:
        subprocess.run(["git", "-C", str(self.fx.root), "worktree", "remove", "--force",
                        str(self.qdir / "worktree")], capture_output=True)

    def cli(self, *args: str, wait: bool = True):
        argv = [sys.executable, str(TOOL), "--root", str(self.fx.root), "queue", *args]
        env = {**os.environ, "IMCE_QUEUE_DIR": str(self.qdir)}
        if not wait:
            return subprocess.Popen(argv, env=env, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, text=True)
        return subprocess.run(argv, env=env, capture_output=True, text=True)

    def submit(self, *commands: str, tested: tuple[str, ...] = ("core",)) -> str:
        return queue.submit(self.fx.root, list(commands), list(tested), "gcc-15")


class Order(QueueCase):
    def test_concurrent_submissions_run_in_order_one_at_a_time(self) -> None:
        log = self.out / "log"
        procs = []
        for i in range(6):
            cmd = f"echo start {i} >> {log}; sleep 0.2; echo end {i} >> {log}"
            procs.append(self.cli("submit", "--config", "gcc-15", "--tested", "core",
                                  "--cmd", cmd, wait=False))
        ids = {}
        for i, p in enumerate(procs):
            out, _ = p.communicate(timeout=60)
            self.assertEqual(p.returncode, 0, out)
            ids[out.strip()] = i
        self.assertEqual(sorted(ids), [f"{n:06d}" for n in range(1, 7)], "unique, dense IDs")
        first = self.cli("run", "--once", "--poll", "0.1", wait=False)
        deadline = time.monotonic() + 60
        while not list((self.qdir / "results").glob("*/running.json")) and \
                not list((self.qdir / "results").glob("*/result.json")):
            self.assertLess(time.monotonic(), deadline)
            time.sleep(0.05)
        second = self.cli("run", "--once")
        self.assertEqual(second.returncode, 2, second.stdout + second.stderr)
        self.assertIn("already running", second.stderr)
        out, _ = first.communicate(timeout=120)
        self.assertEqual(first.returncode, 0, out)
        expected = []
        for req in sorted(ids):  # submission order
            expected += [f"start {ids[req]}", f"end {ids[req]}"]
        self.assertEqual(log.read_text().split("\n")[:-1], expected)
        self.assertEqual([r["state"] for r in queue.status(self.fx.root)], ["done"] * 6)

    def test_the_worktree_is_clean_at_the_commit_and_keeps_build_directories(self) -> None:
        first = git(self.fx.root, "rev-parse", "HEAD").strip()
        write(self.fx.root, "core/new.h", "// uncommitted\n")
        a = self.submit("test ! -e core/new.h", f"git rev-parse HEAD > {self.out}/head",
                        "mkdir -p build && echo kept > build/cache && touch stray && "
                        "mkdir -p core/build && touch core/build/x")
        write(self.fx.root, "core/second.h", "// second\n")
        commit_all(self.fx.root, "second")
        b = self.submit("test -f core/second.h", "test -f build/cache", "test ! -e stray",
                        "test ! -e core/build")
        queue.run(self.fx.root, once=True)
        self.assertEqual((self.out / "head").read_text().strip(), first)
        for req in (a, b):
            res = queue.wait(self.fx.root, req, timeout=1)
            self.assertEqual((res["verdict"], res["exit_status"]), ("pass", 0), res)
        self.assertEqual(queue.wait(self.fx.root, a)["commit"], first)

    def test_the_verdict_is_the_commands_own_outcome(self) -> None:
        req = self.submit("true", "exit 3", f"touch {self.out}/never")
        queue.run(self.fx.root, once=True)
        res = queue.wait(self.fx.root, req, timeout=1)
        self.assertEqual((res["verdict"], res["exit_status"]), ("fail", 3))
        self.assertFalse((self.out / "never").exists(), "later commands do not run")
        self.assertTrue(res["begin"])
        self.assertIn("kernel", res["toolchain"])  # the toolchain is recorded
        self.assertEqual(res["command"], f"true && exit 3 && touch {self.out}/never")


class Interruption(QueueCase):
    def test_a_cut_off_request_is_run_again_from_the_start(self) -> None:
        count = self.out / "count"
        req = self.submit(f"echo run >> {count}; echo partial-$(wc -l < {count}); "
                          f"[ $(wc -l < {count}) -ge 2 ] || sleep 60")
        runner = self.cli("run", "--poll", "0.1", wait=False)
        deadline = time.monotonic() + 60
        while not count.exists():
            self.assertLess(time.monotonic(), deadline)
            time.sleep(0.05)
        runner.send_signal(signal.SIGTERM)
        runner.communicate(timeout=60)
        self.assertEqual([r["state"] for r in queue.status(self.fx.root)], ["interrupted"])
        time.sleep(0.5)
        self.assertEqual(count.read_text(), "run\n", "the cut-off command was stopped")
        self.assertEqual(queue.run(self.fx.root, once=True), 1)
        res = queue.wait(self.fx.root, req, timeout=1)
        self.assertEqual((res["verdict"], res["attempt"]), ("pass", 2))
        output = (self.qdir / "results" / req / "output.log").read_text()
        self.assertIn("attempt 2", output)
        self.assertNotIn("attempt 1", output)
        self.assertNotIn("partial-1", output)
        self.assertIn("partial-2", output)


class Binding(QueueCase):
    SAVE = "research/evidence/files/CTX-CORE/queue-1.log"

    def record(self, res: dict, evd: str = "EVD-CORE-Q") -> None:
        ops.add_evidence(self.fx.state(), evd, "test", "claude", res["verdict"],
                         res["command"], [res["saved"]], res["tested"], ["CLM-CORE"],
                         config=res["config"], begin=res["begin"])

    def test_the_runner_digest_is_the_run_begin_digest_of_the_same_content(self) -> None:
        req = self.submit("true")
        queue.run(self.fx.root, once=True)
        res = queue.result(self.fx.root, req, self.SAVE)
        self.assertEqual(res["begin"], ops.inputs_digest(self.fx.state(), ["core"]))
        self.assertIn("--begin", res["evidence_add_args"])
        self.record(res)
        self.assertIn("EVD-CORE-Q", self.fx.state().evidence)

    def test_a_result_is_refused_when_the_lane_content_differs(self) -> None:
        req = self.submit("true")
        queue.run(self.fx.root, once=True)
        res = queue.result(self.fx.root, req, self.SAVE)
        write(self.fx.root, "core/api.json", '{"precision": "single"}')
        with self.assertRaises(StateError):
            self.record(res)
        write(self.fx.root, "core/api.json", '{"precision": "double"}')
        claim = self.fx.root / "research/claims/CLM-CORE.yaml"
        claim.write_text(claim.read_text().replace("CTX-CORE works.", "CTX-CORE works well."))
        with self.assertRaises(StateError):  # another claim specification
            self.record(res)
        claim.write_text(claim.read_text().replace("CTX-CORE works well.", "CTX-CORE works."))
        self.record(res)

    def test_a_run_that_changes_its_own_inputs_gives_nothing_to_record(self) -> None:
        req = self.submit("echo '// edited' >> core/api.json")
        queue.run(self.fx.root, once=True)
        res = queue.wait(self.fx.root, req, timeout=1)
        self.assertIsNone(res["begin"])
        self.assertIn("changed its own inputs", res["problem"])
        with self.assertRaises(StateError):
            queue.result(self.fx.root, req, self.SAVE)

    def test_result_files_are_new_and_intact(self) -> None:
        req = self.submit("true")
        queue.run(self.fx.root, once=True)
        with self.assertRaises(StateError):
            queue.result(self.fx.root, req, "core/out.log")  # not an evidence file
        log = self.qdir / "results" / req / "output.log"
        log.write_bytes(log.read_bytes() + b"tampered\n")
        with self.assertRaises(StateError):
            queue.result(self.fx.root, req, self.SAVE)


class Requests(QueueCase):
    def test_malformed_requests_are_refused(self) -> None:
        for commands, tested, config, commit in (
                ([], ["core"], "gcc", "HEAD"), ([" "], ["core"], "gcc", "HEAD"),
                (["true"], [], "gcc", "HEAD"), (["true"], ["./core"], "gcc", "HEAD"),
                (["true"], ["core"], "bad name", "HEAD"),
                (["true"], ["core"], "gcc", "0" * 40), (["true"], ["core"], "gcc", "--all")):
            with self.subTest(commands=commands, tested=tested, config=config, commit=commit):
                with self.assertRaises(StateError):
                    queue.submit(self.fx.root, commands, tested, config, commit)
        self.assertEqual(queue.status(self.fx.root), [])

    def test_the_queue_lives_outside_the_checkout(self) -> None:
        with mock.patch.dict(os.environ, {"IMCE_QUEUE_DIR": str(self.fx.root / "q")}):
            with self.assertRaises(StateError):
                queue.queue_dir(self.fx.root)
        with mock.patch.dict(os.environ, {"IMCE_QUEUE_DIR": ""}):
            default = queue.queue_dir(self.fx.root)
        self.assertNotIn(self.fx.root.resolve(), default.parents)
        self.assertIn(".cache", default.parts)

    def test_the_request_names_commit_commands_and_tested_paths(self) -> None:
        req = self.submit("cmake --preset x", "ctest --preset x", tested=("core", "core"))
        data = json.loads((self.qdir / "requests" / f"{req}.json").read_text())
        self.assertEqual(data["commit"], git(self.fx.root, "rev-parse", "HEAD").strip())
        self.assertEqual(data["commands"], ["cmake --preset x", "ctest --preset x"])
        self.assertEqual(data["tested"], ["core"])
        self.assertEqual(data["config"], "gcc-15")


class Loop(QueueCase):
    SCRIPT = ROOT / "tools" / "autodev.sh"

    def function(self, name: str) -> str:
        text = self.SCRIPT.read_text()
        start = text.index(f"{name}() {{")
        return text[start:text.index("\n}\n", start) + 3]

    def test_autodev_starts_the_runner_and_stops_it_with_the_lanes(self) -> None:
        logs = Path(self.qtmp.name) / "logs"
        logs.mkdir()
        script = (f'root="{self.fx.root}"; tool="{TOOL}"; logs="{logs}"; '
                  + self.function("start_runner") + self.function("stop_runner")
                  + f'start_runner; for i in $(seq 100); do [ -s "{self.qdir}/runner.lock" ] '
                  f'|| [ -e "{self.qdir}/runner.lock" ] && break; sleep 0.1; done; sleep 1; '
                  f'"{sys.executable}" "{TOOL}" --root "$root" queue run --once; '
                  'echo second=$?; stop_runner; echo stopped')
        done = subprocess.run(["bash", "-c", script], capture_output=True, text=True,
                              timeout=120, env={**os.environ, "IMCE_QUEUE_DIR": str(self.qdir)})
        self.assertIn("second=2", done.stdout, done.stdout + done.stderr)
        self.assertIn("stopped", done.stdout)
        self.assertEqual(queue.run(self.fx.root, once=True), 0, "the lock was released")
        text = self.SCRIPT.read_text()
        self.assertLess(text.index("start_runner\n"), text.index('run_lane "$n" &'))
        self.assertIn("trap stop_runner EXIT", text)


if __name__ == "__main__":
    unittest.main()
