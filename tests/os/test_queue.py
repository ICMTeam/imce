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
        # The queue and the machine's runner lock live in one machine-wide
        # root; a private one keeps the tests apart from a runner on this
        # machine (which may be running these very tests).
        self.home = Path(self.qtmp.name) / "home"
        self.home.mkdir()
        self.qdir = Path(self.qtmp.name) / "queue-root"
        self.out = Path(self.qtmp.name) / "out"  # outside every tested path
        self.out.mkdir()
        patch = mock.patch.dict(os.environ, {"HOME": str(self.home),
                                             "IMCE_QUEUE_ROOT": str(self.qdir)})
        patch.start()
        self.addCleanup(patch.stop)

    def cli(self, *args: str, wait: bool = True, root: Path | None = None,
            home: Path | None = None):
        argv = [sys.executable, str(TOOL), "--root", str(root or self.fx.root), "queue", *args]
        env = {**os.environ, "HOME": str(home or self.home), "IMCE_QUEUE_ROOT": str(self.qdir)}
        if not wait:
            return subprocess.Popen(argv, env=env, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, text=True)
        return subprocess.run(argv, env=env, capture_output=True, text=True)

    def submit(self, *commands: str, tested: tuple[str, ...] = ("core",),
               root: Path | None = None) -> str:
        return queue.submit(root or self.fx.root, list(commands), list(tested), "gcc-15")

    def wait_for(self, path: Path, timeout: float = 60) -> None:
        deadline = time.monotonic() + timeout
        while not path.exists():
            self.assertLess(time.monotonic(), deadline, f"{path} did not appear")
            time.sleep(0.05)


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

    def test_the_recorded_command_is_exactly_what_ran(self) -> None:
        # Commands of a request run as one shell expression, the recorded one:
        # two requests with the same recorded command execute the same thing.
        split = self.submit("cd core", "test -f api.json")
        joined = self.submit("cd core && test -f api.json")
        queue.run(self.fx.root, once=True)
        a, b = (queue.wait(self.fx.root, r, timeout=1) for r in (split, joined))
        self.assertEqual(a["command"], b["command"])
        self.assertEqual((a["verdict"], b["verdict"]), ("pass", "pass"))
        log = (self.qdir / "results" / split / "output.log").read_text()
        self.assertIn("$ cd core && test -f api.json\n", log)

    def test_one_runner_and_one_queue_for_every_repository_on_the_machine(self) -> None:
        from test_imce_os import Fixture
        other = Fixture()
        self.addCleanup(other.tmp.cleanup)
        write(other.root, "marker-b", "b\n")
        commit_all(other.root, "other repository")
        log = self.out / "log"
        ids = [self.submit(f"test ! -e marker-b && echo a1 >> {log} && sleep 0.5"),
               self.submit(f"test -f marker-b && echo b1 >> {log}", root=other.root),
               self.submit(f"test ! -e marker-b && echo a2 >> {log}")]
        first = self.cli("run", "--once", wait=False)
        self.wait_for(self.qdir / "results" / ids[0] / "running.json")
        second = self.cli("run", "--once", root=other.root)
        self.assertEqual(second.returncode, 2, second.stdout + second.stderr)
        self.assertIn("already running on this machine", second.stderr)
        out, _ = first.communicate(timeout=120)
        self.assertEqual(first.returncode, 0, out)
        self.assertEqual(log.read_text().split(), ["a1", "b1", "a2"])
        self.assertEqual([r["verdict"] for r in queue.status(other.root)], ["pass"] * 3)

    def test_one_queue_and_runner_for_every_home_directory(self) -> None:
        other_home = Path(self.qtmp.name) / "home2"
        other_home.mkdir()
        log = self.out / "log"
        ids = []
        for n, home in enumerate((self.home, other_home, self.home, other_home)):
            done = self.cli("submit", "--config", "gcc-15", "--tested", "core", "--cmd",
                            f"echo {n} >> {log}; sleep 0.3", home=home)
            self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
            ids.append(done.stdout.strip())
        self.assertEqual(ids, ["000001", "000002", "000003", "000004"])
        first = self.cli("run", "--once", wait=False)
        self.wait_for(self.qdir / "results" / ids[0] / "running.json")
        second = self.cli("run", "--once", home=other_home)
        self.assertEqual(second.returncode, 2, second.stdout + second.stderr)
        self.assertIn("already running on this machine", second.stderr)
        out, _ = first.communicate(timeout=120)
        self.assertEqual(first.returncode, 0, out)
        self.assertEqual(log.read_text().split(), ["0", "1", "2", "3"])
        for home in (self.home, other_home):  # each home finds every result
            for n, req in enumerate(ids):
                done = self.cli("wait", req, "--timeout", "5", home=home)
                self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
                res = json.loads(done.stdout)
                self.assertEqual((res["id"], res["commands"], res["verdict"]),
                                 (req, [f"echo {n} >> {log}; sleep 0.3"], "pass"))
        with mock.patch.dict(os.environ, {"IMCE_QUEUE_ROOT": ""}):
            self.assertEqual(queue.runner_lock(), Path("/var/tmp/imce-queue/runner.lock"))
            self.assertEqual(queue.queue_dir(self.fx.root), Path("/var/tmp/imce-queue"))


class Interruption(QueueCase):
    def test_a_cut_off_request_is_run_again_from_the_start(self) -> None:
        count = self.out / "count"
        req = self.submit(f"echo run >> {count}; echo partial-$(wc -l < {count}); "
                          f"[ $(wc -l < {count}) -ge 2 ] || sleep 60")
        runner = self.cli("run", "--poll", "0.1", wait=False)
        self.wait_for(count)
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


class AbruptInterruption(QueueCase):
    def test_a_retry_never_overlaps_the_processes_of_a_killed_runner(self) -> None:
        log = self.out / "log"
        req = self.submit(f"echo start-$$ >> {log}; sleep 3; echo end-$$ >> {log}")
        runner = self.cli("run", "--poll", "0.1", wait=False)
        self.wait_for(log)
        runner.send_signal(signal.SIGKILL)  # no clean-up: its command keeps running
        runner.communicate(timeout=60)
        self.assertEqual(queue.status(self.fx.root)[0]["state"], "interrupted")
        self.assertEqual(queue.run(self.fx.root, once=True), 1)
        res = queue.wait(self.fx.root, req, timeout=1)
        self.assertEqual((res["verdict"], res["attempt"]), ("pass", 2))
        time.sleep(3.5)  # longer than the first attempt would have lasted
        lines = log.read_text().split()
        first, second = lines[0][len("start-"):], None
        for line in lines[1:]:
            if line.startswith("start-"):
                second = line[len("start-"):]
            elif second is not None:
                self.assertEqual(line, f"end-{second}", f"overlap: {lines}")
        self.assertIsNotNone(second)
        self.assertNotEqual(first, second)
        self.assertIn(f"end-{second}", lines)


class EscapingWorker(QueueCase):
    def test_a_retry_waits_for_a_worker_in_its_own_session_without_descriptors(self) -> None:
        # The first attempt's driver starts a worker in a new session with
        # the descriptors closed (Python's default), which keeps printing to
        # the attempt's output; the runner is then killed.
        o = self.out
        (o / "worker.py").write_text(
            "import os, sys, time\n"
            f"open('{o}/worker.pid', 'w').write(str(os.getpid()))\n"
            "while True:\n"
            f"    open('{o}/ticks', 'a').write('tick\\n')\n"
            "    print('first-attempt-output', flush=True)\n"
            "    time.sleep(0.02)\n")
        (o / "driver.py").write_text(
            "import subprocess, sys\n"
            f"subprocess.Popen([sys.executable, '{o}/worker.py'], start_new_session=True,"
            " close_fds=True).wait()\n")
        req = self.submit(f"if [ -e {o}/attempt1 ]; then ! kill -0 $(cat {o}/worker.pid) "
                          f"2>/dev/null && echo retry-found-no-worker; else touch {o}/attempt1; "
                          f"{sys.executable} {o}/driver.py; fi")
        runner = self.cli("run", "--poll", "0.1", wait=False)
        self.wait_for(o / "ticks")
        runner.send_signal(signal.SIGKILL)
        runner.communicate(timeout=60)
        pid = int((o / "worker.pid").read_text())
        os.kill(pid, 0)  # the worker survived its runner
        self.assertEqual(queue.run(self.fx.root, once=True), 1)
        res = queue.wait(self.fx.root, req, timeout=1)
        self.assertEqual((res["verdict"], res["attempt"]), ("pass", 2), res)
        output = (self.qdir / "results" / req / "output.log").read_text()
        self.assertIn("retry-found-no-worker", output)
        self.assertRegex(output, r"ended [1-9][0-9]* process\(es\) left by an earlier attempt")
        self.assertNotIn("first-attempt-output", output)
        self.assertEqual(model.sha256_bytes(output.encode()), res["output_sha256"])
        with self.assertRaises(ProcessLookupError):
            os.kill(pid, 0)
        size = (o / "ticks").stat().st_size
        time.sleep(0.3)
        self.assertEqual((o / "ticks").stat().st_size, size)

    def test_a_finished_command_leaves_no_process_behind(self) -> None:
        o = self.out
        req = self.submit(f"(setsid sleep 30 & echo $! > {o}/bg.pid); true")
        queue.run(self.fx.root, once=True)
        self.assertEqual(queue.wait(self.fx.root, req, timeout=1)["verdict"], "pass")
        with self.assertRaises(ProcessLookupError):
            os.kill(int((o / "bg.pid").read_text()), 0)


class Binding(QueueCase):
    SAVE = ".imce-evidence/CTX-CORE/queue-1.log"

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

    def test_the_output_is_saved_outside_the_repository(self) -> None:
        # Lead decision of 2026-12-24 (third): raw output is not tracked.
        req = self.submit("echo Ran 3 tests; echo OK")
        queue.run(self.fx.root, once=True)
        for save in ("research/evidence/files/CTX-CORE/queue-1.log", "core/queue-1.log"):
            with self.subTest(save=save), self.assertRaises(StateError) as caught:
                queue.result(self.fx.root, req, save)
            self.assertIn("under .imce-evidence/", str(caught.exception))
            self.assertFalse((self.fx.root / save).exists())
        res = queue.result(self.fx.root, req, self.SAVE)
        self.record(res)
        source = self.fx.state().evidence["EVD-CORE-Q"]["sources"][0]
        self.assertEqual(source["path"], self.SAVE)
        self.assertTrue(source["excerpt"].endswith("\nRan 3 tests\nOK"), source["excerpt"])

    def test_the_output_never_lands_outside_the_ignored_directory(self) -> None:
        # F54 of EVD-OS-REVIEW-109: a linked parent, or a checkout without
        # the ignore rule, is refused before anything is written.
        req = self.submit("echo OK")
        queue.run(self.fx.root, once=True)
        (self.fx.root / ".imce-evidence").mkdir(exist_ok=True)
        (self.fx.root / ".imce-evidence/CTX-CORE").symlink_to("../core")
        with self.assertRaises(StateError) as caught:
            queue.result(self.fx.root, req, self.SAVE)
        self.assertIn("is a link or not a directory", str(caught.exception))
        self.assertFalse((self.fx.root / "core/queue-1.log").exists())
        (self.fx.root / ".imce-evidence/CTX-CORE").unlink()
        ignore = self.fx.root / ".gitignore"
        ignore.write_text("")
        with self.assertRaises(StateError) as caught:
            queue.result(self.fx.root, req, self.SAVE)
        self.assertIn("must be ignored and untracked", str(caught.exception))
        self.assertFalse((self.fx.root / self.SAVE).exists())
        ignore.write_text("/.imce-evidence/\n")
        queue.result(self.fx.root, req, self.SAVE)
        self.assertTrue((self.fx.root / self.SAVE).is_file())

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
        self.assertEqual(queue.queue_dir(self.fx.root), self.qdir.resolve())
        self.assertNotIn(self.fx.root.resolve(), queue.runner_lock().parents)
        with mock.patch.dict(os.environ, {"IMCE_QUEUE_ROOT": str(self.fx.root / "q")}):
            with self.assertRaises(StateError):
                queue.queue_dir(self.fx.root)

    def test_the_request_names_commit_commands_and_tested_paths(self) -> None:
        req = self.submit("cmake --preset x", "ctest --preset x", tested=("core", "core"))
        data = json.loads((self.qdir / "requests" / f"{req}.json").read_text())
        self.assertEqual(data["commit"], git(self.fx.root, "rev-parse", "HEAD").strip())
        self.assertEqual(data["commands"], ["cmake --preset x", "ctest --preset x"])
        self.assertEqual(data["tested"], ["core"])
        self.assertEqual(data["config"], "gcc-15")


class Loop(QueueCase):
    def test_autodev_starts_the_runner_and_stops_it_when_the_lanes_end(self) -> None:
        import shutil
        root = self.fx.root
        shutil.copytree(ROOT / "tools" / "imce_os", root / "tools" / "imce_os",
                        ignore=shutil.ignore_patterns("__pycache__"))
        for name in ("imce-os", "autodev.sh"):
            shutil.copy2(ROOT / "tools" / name, root / "tools" / name)
        commit_all(root, "tools")
        req = self.submit(f"echo ran >> {self.out}/log")
        (root / ".imce-stop").write_text("")  # every lane returns at once
        done = subprocess.run(["bash", "tools/autodev.sh"], cwd=root, capture_output=True,
                              text=True, timeout=120,
                              env={**os.environ, "HOME": str(self.home), "IMCE_LANES": "1",
                                   "IMCE_QUEUE_ROOT": str(self.qdir)})
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertIn("stop requested", done.stdout)
        # The runner it started ran the pending request and was stopped with
        # the lanes: the machine's runner lock is free again.
        self.assertEqual(queue.wait(root, req, timeout=1)["verdict"], "pass")
        self.assertEqual(queue.run(root, once=True), 0)
        self.assertFalse(any(r["state"] == "running" for r in queue.status(root)))


if __name__ == "__main__":
    unittest.main()
