# SPDX-License-Identifier: Apache-2.0
"""Tests of the remote test runner (lead decision of 2026-12-27: recorded
test runs execute on the remote test host through the runner).

The host is replaced by a fake ``ssh`` that runs the remote command in a
local shell, so a temporary directory plays the remote root and the real
``tools/imce-os`` computes the host's digest in the remote work tree.
Expected outcomes follow from the decision and docs/OS.md section 3: the
runner refuses before starting anything when its settings, tested paths,
log or begin digest are wrong; it runs exactly HEAD with the inputs that
``run begin`` digests locally, before and after the command; it exits with
the command's own status, and with 255 (a fixed protocol value written
here independently) when the runner itself fails; the record keeps the
command as given.
"""

from __future__ import annotations

import json
import os
import shlex
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools" / "imce-os"
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from imce_os import ops, remote  # noqa: E402
from imce_os.model import StateError  # noqa: E402
from test_imce_os import FixtureCase, write  # noqa: E402
from test_repair import commit_all, git  # noqa: E402

RUNNER_FAILURE = 255  # docs/OS.md section 3: the runner's own failure status
# Pins of the fixture, in the form the runner documents: the probe's
# standard output must hold the line exactly.
CC_PIN = {"version": "15.2.0", "probe": ["-dumpfullversion"], "line": "15.2.0"}
NVCC_PIN = {"version": "12.9.86", "probe": ["--version"],
            "line": "Cuda compilation tools, release 12.9, V12.9.86"}

FAKE_SSH = """#!/bin/sh
# Fake ssh: skip options, take the destination, run the rest locally.
while [ $# -gt 0 ]; do
  case "$1" in
    -o|-p|-l|-i|-F) shift 2 ;;
    -*) shift ;;
    *) break ;;
  esac
done
echo "$1 $*" | tr '\\n' ' ' >> "$FAKE_SSH_LOG"; echo >> "$FAKE_SSH_LOG"
shift
{body}
"""
RUN = 'exec sh -c "$*"'


class RemoteCase(FixtureCase):
    LOG = ".imce-evidence/CTX-CORE/remote-1.log"
    LOG2 = ".imce-evidence/CTX-CORE/remote-2.log"

    def setUp(self) -> None:
        super().setUp()
        self.fx.proposed_claim()
        write(self.fx.root, "core/api.json", '{"precision": "double"}')
        write(self.fx.root, "cmake/toolchain.json", json.dumps(
            {"host": {"imce-fake-cc": CC_PIN},
             "device": {"imce-fake-nvcc": NVCC_PIN}}))
        commit_all(self.fx.root, "fixture")
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.base = Path(self.tmp.name)
        # The pinned host tools: each prints its version as such tools do.
        self.pintools = self.base / "pinned"
        self.tool("imce-fake-cc", "imce-fake-cc (Fake 15.2.0-4fake4) 15.2.0")
        self.tool("imce-fake-nvcc", "Cuda compilation tools, release 12.9, V12.9.86")
        self.rroot = self.base / "remote-root"
        self.rcache = self.base / "remote-cache"
        self.lcache = self.base / "local-cache"
        self.sshlog = self.base / "ssh.log"
        self.env = {"IMCE_REMOTE_HOST": "testhost", "IMCE_REMOTE_ROOT": str(self.rroot),
                    "IMCE_REMOTE_SSH": str(self.fake_ssh("ok", RUN)),
                    "IMCE_REMOTE_OS": f"{sys.executable} {TOOL} --root .",
                    "IMCE_REMOTE_CACHE": str(self.rcache),
                    "IMCE_DEPENDENCY_CACHE": str(self.lcache),
                    "IMCE_REMOTE_PATH": str(self.pintools)}
        patch = mock.patch.dict(os.environ, {"FAKE_SSH_LOG": str(self.sshlog)})
        patch.start()
        self.addCleanup(patch.stop)

    def tool(self, name: str, version_line: str, folder: Path | None = None,
             dump: str | None = None) -> None:
        """A fake tool: --version prints version_line (on standard output),
        -dumpfullversion prints dump (default: the last word of it)."""
        folder = folder or self.pintools
        dump = version_line.split()[-1] if dump is None else dump
        write(folder, name, f'#!/bin/sh\n[ "$1" = --version ] && echo {version_line!r} && '
                            f'exit 0\n[ "$1" = -dumpfullversion ] && echo {dump!r} && exit 0\n'
                            'echo "ran $0 $*"\n')
        (folder / name).chmod(0o755)

    def fake_ssh(self, name: str, body: str) -> Path:
        folder = self.base / name
        folder.mkdir(parents=True, exist_ok=True)
        path = folder / "ssh"  # named ssh, so Git treats it as OpenSSH
        path.write_text(FAKE_SSH.replace("{body}", body))
        path.chmod(0o755)
        return path

    def run_remote(self, command: str, log: str | None = None, tested=("core",),
                   env: dict | None = None, begin: str | None = None, device: bool = False,
                   configure: list[str] | None = None, toolkit: bool = False) -> int:
        return remote.run(self.fx.root, command, log or self.LOG, list(tested), begin=begin,
                          env=self.env if env is None else env, echo=False, device=device,
                          configure=configure, toolkit=toolkit)

    def output(self, log: str | None = None) -> str:
        return (self.fx.root / (log or self.LOG)).read_text()

    def ssh_calls(self) -> str:
        return self.sshlog.read_text() if self.sshlog.exists() else ""


class Settings(RemoteCase):
    def test_host_and_root_are_required_and_malformed_values_refused(self) -> None:
        for env, word in (({}, "IMCE_REMOTE_HOST"),
                          ({"IMCE_REMOTE_HOST": "testhost"}, "IMCE_REMOTE_ROOT"),
                          ({"IMCE_REMOTE_HOST": "-oProxyCommand=x",
                            "IMCE_REMOTE_ROOT": "/r"}, "IMCE_REMOTE_HOST"),
                          ({"IMCE_REMOTE_HOST": "h", "IMCE_REMOTE_ROOT": "rel/dir"},
                           "IMCE_REMOTE_ROOT"),
                          ({"IMCE_REMOTE_HOST": "h", "IMCE_REMOTE_ROOT": "/a b"},
                           "IMCE_REMOTE_ROOT"),
                          ({"IMCE_REMOTE_HOST": "h", "IMCE_REMOTE_ROOT": "/r",
                            "IMCE_REMOTE_JOBS": "x"}, "IMCE_REMOTE_JOBS"),
                          ({"IMCE_REMOTE_HOST": "h", "IMCE_REMOTE_ROOT": "/r",
                            "IMCE_REMOTE_CACHE": "~/c"}, "IMCE_REMOTE_CACHE")):
            with self.subTest(env=env):
                with self.assertRaises(StateError) as caught:
                    self.run_remote("true", env={**env, "IMCE_REMOTE_SSH":
                                                 self.env["IMCE_REMOTE_SSH"]})
                self.assertIn(word, str(caught.exception))
                self.assertEqual(self.ssh_calls(), "")  # nothing started
                self.assertFalse((self.fx.root / self.LOG).exists())

    def test_parallelism_is_optional(self) -> None:
        conf = remote.settings(self.fx.root, {"IMCE_REMOTE_HOST": "h", "IMCE_REMOTE_ROOT": "/r"})
        self.assertNotIn("IMCE_REMOTE_JOBS", conf)
        self.assertEqual(self.run_remote("true"), 0)  # the fixture sets no jobs

    def test_the_untracked_file_is_read_and_the_environment_wins(self) -> None:
        write(self.fx.root, ".imce/remote.env",
              "# local only\nIMCE_REMOTE_HOST=filehost\nIMCE_REMOTE_ROOT=/srv/imce/\n")
        conf = remote.settings(self.fx.root, {})
        self.assertEqual((conf["IMCE_REMOTE_HOST"], conf["IMCE_REMOTE_ROOT"]),
                         ("filehost", "/srv/imce"))
        conf = remote.settings(self.fx.root, {"IMCE_REMOTE_HOST": "envhost"})
        self.assertEqual(conf["IMCE_REMOTE_HOST"], "envhost")
        write(self.fx.root, ".imce/remote.env", "HOST=x\n")
        with self.assertRaises(StateError):
            remote.settings(self.fx.root, {})


class Refusals(RemoteCase):
    def refused(self, word: str, log: str | None = None, **kw) -> None:
        before, path = self.ssh_calls(), self.fx.root / (log or self.LOG)
        old = path.read_bytes() if path.exists() else None
        with self.assertRaises(StateError) as caught:
            self.run_remote("true", log=log, **kw)
        self.assertIn(word, str(caught.exception))
        self.assertEqual(self.ssh_calls(), before)  # nothing started
        self.assertEqual(path.read_bytes() if path.exists() else None, old)

    def test_a_tested_path_that_differs_from_head_is_refused(self) -> None:
        for change in ("core/api.json", "core/new.txt"):  # modified, untracked
            with self.subTest(change=change):
                write(self.fx.root, change, '{"precision": "single"}')
                self.refused("differs from HEAD")
                self.assertFalse(self.rroot.exists())
                git(self.fx.root, "checkout", "-q", "--", ".")
                git(self.fx.root, "clean", "-qfd", "core")

    def test_a_change_outside_the_tested_paths_is_not_refused(self) -> None:
        write(self.fx.root, "time/scratch.txt", "x")
        self.assertEqual(self.run_remote("true"), 0)

    def test_the_tested_paths_are_required(self) -> None:
        self.refused("--tested", tested=())

    def test_the_log_is_a_new_ignored_file_under_the_raw_output_directory(self) -> None:
        for log in ("core/remote.log", "research/evidence/files/CTX-CORE/remote.log"):
            with self.subTest(log=log):
                self.refused("--log", log=log)
        self.assertEqual(self.run_remote("echo first"), 0)
        self.refused("never overwritten")  # the existing log keeps its bytes

    def test_a_begin_digest_of_other_inputs_is_refused(self) -> None:
        begin = ops.inputs_digest(self.fx.state(), ["core"])
        write(self.fx.root, "core/api.json", '{"precision": "single"}')
        commit_all(self.fx.root, "changed after run begin")
        self.refused("take run begin again", begin=begin)
        self.assertEqual(self.run_remote("true", begin=ops.inputs_digest(self.fx.state(),
                                                                         ["core"])), 0)


class Inputs(RemoteCase):
    """The host runs only on the inputs the local digest binds."""

    def ran(self) -> str:
        """A command whose execution leaves a mark outside the tested tree."""
        return f"touch {self.base / 'ran'}"

    def assert_runner_failure(self, rc: int, word: str, log: str | None = None) -> None:
        self.assertEqual(rc, RUNNER_FAILURE)
        out = self.output(log)
        self.assertIn(word, out)
        self.assertNotIn("== command output", out)
        self.assertFalse((self.base / "ran").exists(), "the command ran")

    def assert_runs_once_matching(self, log: str) -> None:
        self.assertEqual(self.run_remote(self.ran(), log=log), 0)  # positive control
        self.assertTrue((self.base / "ran").exists())
        (self.base / "ran").unlink()

    def test_runs_exactly_head(self) -> None:
        head = git(self.fx.root, "rev-parse", "HEAD").strip()
        self.assertEqual(self.run_remote("cat core/api.json; git rev-parse HEAD"), 0)
        out = self.output()
        self.assertIn('{"precision": "double"}', out)
        self.assertIn(f"commit: {head}", out)
        self.assertRegex(out, r"\nhost: \S+\n")
        self.assertEqual(out.count(head + "\n"), 2)  # header and the command's own output
        self.assertIn("inputs digest: " + ops.inputs_digest(self.fx.state(), ["core"]), out)
        self.assertIn("command: cat core/api.json; git rev-parse HEAD\n", out)
        self.assertRegex(out, r"\n== imce-os remote [0-9a-f]{32} exit 0\n")

    def test_bytes_that_git_reports_clean_but_differ_are_not_run(self) -> None:
        # An assume-unchanged file with changed bytes.
        git(self.fx.root, "update-index", "--assume-unchanged", "core/api.json")
        write(self.fx.root, "core/api.json", '{"precision": "single"}')
        self.assertEqual(git(self.fx.root, "status", "--porcelain", "--", "core"), "")
        self.assert_runner_failure(self.run_remote(self.ran()), "inputs digest differs")
        git(self.fx.root, "update-index", "--no-assume-unchanged", "core/api.json")
        git(self.fx.root, "checkout", "-q", "--", "core")
        self.assert_runs_once_matching(".imce-evidence/CTX-CORE/remote-3.log")
        # An ignored file named directly.
        write(self.fx.root, ".gitignore", "/.imce-evidence/\n*.local\n")
        commit_all(self.fx.root, "ignore")
        write(self.fx.root, "core/site.local", "local only")
        self.assert_runner_failure(self.run_remote(self.ran(), log=self.LOG2,
                                                   tested=("core", "core/site.local")),
                                   "inputs digest differs", self.LOG2)

    def test_an_uncommitted_claim_or_prerequisite_change_is_not_run(self) -> None:
        claim = self.fx.root / "research/claims/CLM-CORE.yaml"
        claim.write_text(claim.read_text().replace("CTX-CORE works.", "CTX-CORE is fast."))
        self.assert_runner_failure(self.run_remote(self.ran()), "inputs digest differs")
        git(self.fx.root, "checkout", "-q", "--", "research")
        self.assert_runs_once_matching(".imce-evidence/CTX-CORE/remote-3.log")
        before = ops.inputs_digest(self.fx.state(), ["core"])
        subprocess.run([sys.executable, str(TOOL), "--root", str(self.fx.root), "context",
                        "blocked", "CTX-CORE", "--reason", "a prerequisite's health changes"],
                       check=True, capture_output=True)
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["core"]), before)
        self.assert_runner_failure(self.run_remote(self.ran(), log=self.LOG2),
                                   "inputs digest differs", self.LOG2)

    def test_a_command_that_changes_its_own_inputs_gives_no_result(self) -> None:
        rc = self.run_remote("echo '{}' > core/api.json && echo Ran 1 test && echo OK")
        self.assertEqual(rc, RUNNER_FAILURE)
        out = self.output()
        self.assertIn("changed its own inputs", out)
        self.assertNotRegex(out, r"== imce-os remote [0-9a-f]+ exit ")
        # Writing build output only is a result.
        self.assertEqual(self.run_remote("mkdir -p build && echo x > build/out", log=self.LOG2),
                         0)


class Status(RemoteCase):
    def test_the_command_status_is_returned(self) -> None:
        self.assertEqual(self.run_remote("echo failing; exit 3"), 3)
        self.assertRegex(self.output(), r"\nfailing\n\n== imce-os remote [0-9a-f]{32} exit 3\n")
        self.assertEqual(self.run_remote("printf OK", log=self.LOG2), 0)  # no final newline
        self.assertIn("OK\n", self.output(self.LOG2))
        self.assertEqual(self.run_remote("printf failed; exit 3",
                                         log=".imce-evidence/CTX-CORE/remote-3.log"), 3)
        self.assertIn("testhost", self.ssh_calls())

    def test_a_marker_shaped_line_from_the_command_is_not_the_closing_line(self) -> None:
        cut = self.fake_ssh("cut", 'case "$*" in *runner-failure*) sh -c "$*" | sed \'$d\'; '
                                   'exit 0 ;; esac\n' + RUN)
        rc = self.run_remote("echo '== imce-os remote 00000000000000000000000000000000 exit 0'",
                             env={**self.env, "IMCE_REMOTE_SSH": str(cut)})
        self.assertEqual(rc, RUNNER_FAILURE)
        self.assertIn("did not close with its status line", self.output())

    def test_runner_failures_exit_255(self) -> None:
        broken = self.fake_ssh("broken", 'echo "cannot reach $*" >&2; exit 3')
        self.assertEqual(self.run_remote("true", env={**self.env, "IMCE_REMOTE_SSH":
                                                     str(broken)}), 255)
        out = self.output()
        self.assertIn("setting up the remote root failed", out)
        self.assertNotIn(str(self.rroot), out)  # notes are shortened too
        missing = str(self.base / "nowhere" / "ssh")
        self.assertEqual(self.run_remote("true", log=self.LOG2,
                                         env={**self.env, "IMCE_REMOTE_SSH": missing}), 255)
        self.assertIn("could not start", self.output(self.LOG2))
        write(self.lcache, "lib-1.0.tar.gz", "archive")
        real = subprocess.run

        def no_rsync(argv, *a, **kw):
            if argv[0] == "rsync":
                raise FileNotFoundError(2, "No such file or directory", "rsync")
            return real(argv, *a, **kw)

        mark = self.base / "ran"
        with mock.patch.object(remote.subprocess, "run", no_rsync):
            rc = self.run_remote(f"touch {mark}", log=".imce-evidence/CTX-CORE/remote-3.log")
        self.assertEqual(rc, 255)
        self.assertIn("copying the dependency archives could not start",
                      self.output(".imce-evidence/CTX-CORE/remote-3.log"))
        self.assertFalse(mark.exists())

    def test_a_failing_copy_exits_255_and_runs_nothing(self) -> None:
        write(self.lcache, "lib-1.0.tar.gz", "archive")
        mark = self.base / "ran"
        real = subprocess.run

        def failing_rsync(argv, *a, **kw):
            if argv[0] == "rsync":
                return subprocess.CompletedProcess(argv, 23, b"", b"rsync error: some files")
            return real(argv, *a, **kw)

        with mock.patch.object(remote.subprocess, "run", failing_rsync):
            rc = self.run_remote(f"touch {mark}")
        self.assertEqual(rc, 255)
        self.assertIn("copying the dependency archives failed", self.output())
        self.assertFalse(mark.exists())
        # The installation into the host's cache fails (the cache is a file).
        self.rcache.write_text("not a directory")
        self.assertEqual(self.run_remote(f"touch {mark}", log=self.LOG2), 255)
        self.assertIn("installing the dependency archives failed", self.output(self.LOG2))
        self.assertFalse(mark.exists())

    def test_an_unstartable_copy_on_the_host_exits_255_and_runs_nothing(self) -> None:
        # The host's run sees a PATH holding every tool it needs but rsync.
        hostbin = self.base / "host-without-rsync"
        hostbin.mkdir()
        for tool in ("bash", "sh", "git", "flock", "hostname", "date", "uname", "mkdir", "rm",
                     "touch", "sed", "head", "tail", "cat", "env", "tr", "sleep", "test"):
            found = subprocess.run(["sh", "-c", f"command -v {tool}"], capture_output=True,
                                   text=True).stdout.strip()
            if found.startswith("/"):
                (hostbin / tool).symlink_to(found)
        self.assertFalse((hostbin / "rsync").exists())
        ssh = self.fake_ssh("norsync", f'case "$*" in *runner-failure*) PATH={hostbin} '
                                       f'exec sh -c "$*" ;; esac\n' + RUN)
        write(self.lcache, "lib-1.0.tar.gz", "archive")
        mark = self.base / "ran"
        self.assertEqual(self.run_remote(f"touch {mark}",
                                         env={**self.env, "IMCE_REMOTE_SSH": str(ssh)}), 255)
        out = self.output()
        self.assertIn("installing the dependency archives failed", out)
        self.assertFalse(mark.exists())
        self.assertFalse((self.rcache / "lib-1.0.tar.gz").exists())

    def test_an_undecodable_diagnostic_still_exits_255(self) -> None:
        bad = self.fake_ssh("bad", "printf 'broken \\377\\n' >&2; exit 3")
        self.assertEqual(self.run_remote("true", env={**self.env, "IMCE_REMOTE_SSH": str(bad)}),
                         255)
        out = self.output()
        self.assertIn("setting up the remote root failed", out)
        self.assertIn("runner failure (exit 255)", out)

    def test_the_cli_exits_with_the_command_or_runner_status(self) -> None:
        def cli(log: str, extra: dict) -> subprocess.CompletedProcess:
            return subprocess.run([sys.executable, str(TOOL), "--root", str(self.fx.root),
                                   "remote", "run", "--quiet", "--tested", "core", "--log", log,
                                   "--cmd", "exit 5"], env={**os.environ, **self.env, **extra},
                                  capture_output=True, text=True)
        res = cli(self.LOG, {})
        self.assertEqual(res.returncode, 5, res.stderr)
        res = cli(self.LOG2, {"IMCE_REMOTE_SSH": str(self.base / "nowhere" / "ssh")})
        self.assertEqual(res.returncode, 255, res.stderr)


class Environment(RemoteCase):
    def test_a_new_commit_is_checked_out_and_only_build_trees_and_cache_survive(self) -> None:
        self.assertEqual(self.run_remote(
            "mkdir -p build .imce && echo kept > build/b && echo kept > .imce/c && echo x > stray"),
            0)
        write(self.fx.root, "core/api.json", '{"precision": "single"}')
        commit_all(self.fx.root, "second")
        self.assertEqual(self.run_remote("cat core/api.json build/b .imce/c && test ! -e stray",
                                         log=self.LOG2), 0)
        out = self.output(self.LOG2)
        self.assertIn('{"precision": "single"}', out)
        self.assertEqual(out.count("kept"), 2)

    def test_dependency_archives_reach_the_host_cache_by_content(self) -> None:
        archive = self.lcache / "lib-1.0.tar.gz"
        write(self.lcache, "lib-1.0.tar.gz", "archive-A")
        os.utime(archive, (1_000_000_000, 1_000_000_000))
        self.assertEqual(self.run_remote(f"cat {self.rcache}/lib-1.0.tar.gz; echo; pwd"), 0)
        out = self.output()
        self.assertIn("archive-A", out)
        self.assertIn("<remote>/work", out)
        self.assertNotIn(str(self.rroot), out)
        # Same size and modification time, other content.
        write(self.lcache, "lib-1.0.tar.gz", "archive-B")
        os.utime(archive, (1_000_000_000, 1_000_000_000))
        self.assertEqual(self.run_remote(f"cat {self.rcache}/lib-1.0.tar.gz", log=self.LOG2), 0)
        self.assertIn("archive-B", self.output(self.LOG2))

    def test_a_waiting_run_does_not_change_the_cache_of_the_running_one(self) -> None:
        write(self.lcache, "lib-1.0.tar.gz", "archive-A")
        go, started = self.base / "go", self.base / "started"
        workers: list[threading.Thread] = []

        def release() -> None:  # before the directories go, also when an assertion fails
            go.touch()
            for worker in workers:
                worker.join(60)

        self.addCleanup(release)
        results: dict[str, int] = {}
        first = threading.Thread(target=lambda: results.__setitem__("A", self.run_remote(
            f"touch {started}; while [ ! -e {go} ]; do sleep 0.05; done; "
            f"cat {self.rcache}/lib-1.0.tar.gz")))
        workers.append(first)
        first.start()
        deadline = time.monotonic() + 60
        while not started.exists():
            self.assertLess(time.monotonic(), deadline)
            time.sleep(0.05)
        write(self.lcache, "lib-1.0.tar.gz", "archive-B")
        calls = self.ssh_calls().count("\n")
        second = threading.Thread(target=lambda: results.__setitem__("B", self.run_remote(
            f"cat {self.rcache}/lib-1.0.tar.gz", log=self.LOG2)))
        workers.append(second)
        second.start()
        while self.ssh_calls().count("\n") < calls + 4:  # setup, push, copy, run (waiting)
            self.assertLess(time.monotonic(), deadline)
            time.sleep(0.05)
        time.sleep(0.5)
        go.touch()
        first.join(60)
        second.join(60)
        self.assertEqual(results, {"A": 0, "B": 0})
        self.assertIn("archive-A", self.output())
        self.assertNotIn("archive-B", self.output())
        self.assertIn("archive-B", self.output(self.LOG2))

    def test_path_and_parallelism_reach_the_command(self) -> None:
        tools = self.base / "hosttools"
        sentinel = self.base / "probed-g++-99"  # left by the --version branch only
        write(tools, "g++-99", f'#!/bin/sh\nif [ "$1" = --version ]; then touch {sentinel}; '
                               'echo "g++-99 (fake) 99.1"; else echo "compiled by fake g++-99"; '
                               'fi\n')
        (tools / "g++-99").chmod(0o755)
        env = {**self.env, "IMCE_REMOTE_PATH": f"{tools}:{self.pintools}",
               "IMCE_REMOTE_JOBS": "7"}
        self.assertEqual(self.run_remote(
            'export CXX=g++-99 && "$CXX" -c x.cc && '
            'echo "jobs $CMAKE_BUILD_PARALLEL_LEVEL $CTEST_PARALLEL_LEVEL $IMCE_TIDY_JOBS"',
            env=env), 0)
        header, _, command_output = self.output().partition("== command output")
        # A compiler the command names is not probed: the header's probe
        # list is fixed (review 148, F108); the pins name the compilers.
        self.assertNotIn("g++-99: g++-99 (fake) 99.1", header)
        self.assertFalse(sentinel.exists())  # never probed (F110)
        self.assertIn("compiled by fake g++-99", command_output)
        self.assertIn("jobs 7 7 7", command_output)


class ConfigureEnvironment(RemoteCase):
    """--configure-env exports compiler flags for a --fresh configure."""

    def setUp(self) -> None:
        super().setUp()
        # A fake cmake that records its arguments and the four variables.
        self.cmakelog = self.base / "cmake.log"
        write(self.pintools, "cmake",
              '#!/bin/sh\n[ "$1" = --version ] && echo "cmake version 4.4.4" && exit 0\n'
              f'echo "args: $*" >> {self.cmakelog}\n'
              f'echo "CFLAGS=$CFLAGS|CXXFLAGS=$CXXFLAGS|CUDAFLAGS=$CUDAFLAGS|LDFLAGS=$LDFLAGS" '
              f'>> {self.cmakelog}\n')
        (self.pintools / "cmake").chmod(0o755)

    def test_every_variable_reaches_the_configuration_and_the_header(self) -> None:
        given = ["CFLAGS=-O1 -g", "CXXFLAGS=-march=x86-64-v3", "CUDAFLAGS=-Xcompiler=-Wall",
                 "LDFLAGS=-Wl,--as-needed"]
        self.assertEqual(self.run_remote("cmake --preset gcc-release --fresh && cmake --build "
                                         "--preset gcc-release", configure=given), 0)
        self.assertEqual(self.cmakelog.read_text().splitlines(), [
            "args: --preset gcc-release --fresh",
            "CFLAGS=-O1 -g|CXXFLAGS=-march=x86-64-v3|CUDAFLAGS=-Xcompiler=-Wall|"
            "LDFLAGS=-Wl,--as-needed",
            "args: --build --preset gcc-release",
            "CFLAGS=-O1 -g|CXXFLAGS=-march=x86-64-v3|CUDAFLAGS=-Xcompiler=-Wall|"
            "LDFLAGS=-Wl,--as-needed"])
        header = self.output().partition("== command output")[0]
        for item in given:
            self.assertIn(f"configure environment: {item}\n", header)

    def test_malformed_assignments_are_refused_before_anything_starts(self) -> None:
        fresh = "cmake --preset x --fresh"
        for configure, word in (
                (["CC=gcc"], "NAME=VALUE"),
                (["CXXFLAGS"], "NAME=VALUE"),
                (["CXXFLAGS="], "options separated"),
                (["CFLAGS=ordinary text"], "options separated"),
                (["LDFLAGS=somefile.o"], "options separated"),
                (["CXXFLAGS=-O2  -g"], "options separated"),
                (["CXXFLAGS=-O2 "], "options separated"),
                (["CXXFLAGS=-O2;rm"], "options separated"),
                (["CXXFLAGS=$(id)"], "options separated"),
                (["CXXFLAGS=-O1", "CXXFLAGS=-O2"], "twice")):
            with self.subTest(configure=configure):
                with self.assertRaises(StateError) as caught:
                    self.run_remote(fresh, configure=configure)
                self.assertIn(word, str(caught.exception))
                self.assertEqual(self.ssh_calls(), "")
                self.assertFalse((self.fx.root / self.LOG).exists())
                self.assertFalse(self.cmakelog.exists())

    def test_the_command_is_not_checked(self) -> None:
        # The contract leaves a fresh configuration to the command: a command
        # without --fresh runs, and the header still names the variables.
        self.assertEqual(self.run_remote("cmake --preset x", configure=["CXXFLAGS=-O2"]), 0)
        self.assertIn("configure environment: CXXFLAGS=-O2", self.output())
        self.assertEqual(self.cmakelog.read_text().splitlines()[0], "args: --preset x")

    def test_without_the_option_the_command_is_not_restricted(self) -> None:
        self.assertEqual(self.run_remote("echo plain # comment; cmake --preset x"), 0)
        self.assertNotIn("configure environment", self.output())


# The pin file's path, from the specification (docs/OS.md section 3), not
# from the implementation.
PIN_FILE = "cmake/toolchain.json"


class PinnedTools(RemoteCase):
    """The host's tools must print the pinned lines at the commit run."""

    def refused_before_start(self, word: str, device: bool = False) -> None:
        with self.assertRaises(StateError) as caught:
            self.run_remote("true", device=device, env=self.denv if device else self.env)
        self.assertIn(word, str(caught.exception))
        self.assertEqual(self.ssh_calls(), "")
        self.assertFalse((self.fx.root / self.LOG).exists())

    def test_pinned_lines_are_checked_and_named(self) -> None:
        self.assertEqual(self.run_remote("echo ran"), 0)
        header = self.output().partition("== command output")[0]
        self.assertIn("pinned: imce-fake-cc: 15.2.0\n", header)
        self.assertNotIn("imce-fake-nvcc", header)  # device pins only for device runs

    def test_another_output_or_a_missing_tool_is_a_runner_failure(self) -> None:
        other = self.base / "other"
        for n, dump in enumerate(("15.2.1", "115.2.0", "15.2.0.1", " 15.2.0", "15.2.0 ",
                                  "15.2", "")):
            with self.subTest(dump=dump):
                self.tool("imce-fake-cc", "x", other, dump=dump)
                mark = self.base / f"ran-{n}"
                log = f".imce-evidence/CTX-CORE/pin-{n}.log"
                self.assertEqual(self.run_remote(f"touch {mark}", log=log, env={
                    **self.env, "IMCE_REMOTE_PATH": str(other)}), RUNNER_FAILURE)
                self.assertIn("does not print the pinned line '15.2.0'", self.output(log))
                self.assertNotIn("== command output", self.output(log))
                self.assertFalse(mark.exists())
        # A NUL byte in the output is refused by name (F109), inside the
        # version, right after it, and followed by more text.
        for n, (fmt, data) in enumerate((("15.2.\\0000\\n", b"15.2.\x000\n"),
                                         ("15.2.0\\000\\n", b"15.2.0\x00\n"),
                                         ("15.2.0\\000other\\n", b"15.2.0\x00other\n"))):
            with self.subTest(nul=data):
                write(other, "imce-fake-cc", f"#!/bin/sh\nprintf '{fmt}'\n")
                (other / "imce-fake-cc").chmod(0o755)
                self.assertEqual(subprocess.run([str(other / "imce-fake-cc")],
                                                capture_output=True).stdout, data)
                mark = self.base / f"ran-nul-{n}"
                log = f".imce-evidence/CTX-CORE/pin-nul-{n}.log"
                self.assertEqual(self.run_remote(f"touch {mark}", log=log, env={
                    **self.env, "IMCE_REMOTE_PATH": str(other)}), RUNNER_FAILURE)
                self.assertIn(f"imce-fake-cc on the host printed: byte 0x00 at offset "
                              f"{data.index(0)}", self.output(log))
                self.assertNotIn("== command output", self.output(log))
                self.assertFalse(mark.exists())
        # Several lines, one of them the pin, and much output after it: passes.
        write(other, "imce-fake-cc", "#!/bin/sh\necho banner\necho 15.2.0\n"
                                     "seq 1 200000\n")
        (other / "imce-fake-cc").chmod(0o755)
        self.assertEqual(self.run_remote("true", log=".imce-evidence/CTX-CORE/pin-multi.log",
                                         env={**self.env, "IMCE_REMOTE_PATH": str(other)}), 0)
        # No output at all (the blank-line case is above).
        write(other, "imce-fake-cc", '#!/bin/sh\nexit 0\n')
        mark = self.base / "ran-nothing"
        log = ".imce-evidence/CTX-CORE/pin-nothing.log"
        self.assertEqual(self.run_remote(f"touch {mark}", log=log, env={
            **self.env, "IMCE_REMOTE_PATH": str(other)}), RUNNER_FAILURE)
        self.assertIn("imce-fake-cc on the host printed nothing", self.output(log))
        self.assertNotIn("== command output", self.output(log))
        self.assertFalse(mark.exists())
        # Standard error never satisfies a pin.
        write(other, "imce-fake-cc", '#!/bin/sh\necho 15.2.0 >&2\necho 14.1.0\n')
        mark = self.base / "ran-stderr"
        self.assertEqual(self.run_remote(f"touch {mark}", log=self.LOG2, env={
            **self.env, "IMCE_REMOTE_PATH": str(other)}), RUNNER_FAILURE)
        self.assertIn("does not print the pinned line", self.output(self.LOG2))
        self.assertFalse(mark.exists())
        # A failing probe, even one printing the line, and a missing tool.
        for n, (body, word) in enumerate((
                ('#!/bin/sh\necho 15.2.0\nexit 3\n', "imce-fake-cc failed on the host (exit 3)"),
                (None, "pinned tool imce-fake-cc is missing on the host"))):
            tool = other / "imce-fake-cc"
            if body is None:
                tool.unlink()
            else:
                write(other, "imce-fake-cc", body)
                tool.chmod(0o755)
            mark = self.base / f"ran-fail-{n}"
            log = f".imce-evidence/CTX-CORE/pin-fail-{n}.log"
            self.assertEqual(self.run_remote(f"touch {mark}", log=log, env={
                **self.env, "IMCE_REMOTE_PATH": str(other)}), RUNNER_FAILURE)
            self.assertIn(word, self.output(log))
            self.assertNotIn("== command output", self.output(log))
            self.assertFalse(mark.exists())

    def test_a_missing_or_malformed_pin_file_is_refused_before_anything_starts(self) -> None:
        path = self.fx.root / PIN_FILE
        cc, nvcc = json.dumps(CC_PIN), json.dumps(NVCC_PIN)
        cases = [(None, False), ("not json", False), ('{"host": {}}', False),
                 ('{"host": {"imce-fake-cc": "15.2.0"}}', False),
                 ('{"host": {"imce-fake-cc": {"version": "15.2.0", "probe": ["-v"]}}}', False),
                 ('{"host": {"imce-fake-cc": {"version": "fifteen", "probe": ["-v"], '
                  '"line": "fifteen"}}}', False),
                 ('{"host": {"imce-fake-cc": {"version": "15.2.0", "probe": [], '
                  '"line": "15.2.0"}}}', False),
                 ('{"host": {"imce-fake-cc": {"version": "15.2.0", "probe": ["; rm"], '
                  '"line": "15.2.0"}}}', False),
                 ('{"host": {"imce-fake-cc": {"version": "15.2.0", "probe": ["-v"], '
                  '"line": "14.1.0"}}}', False),
                 ('{"host": {"imce-fake-cc": {"version": "15.2.0", "probe": ["-v"], '
                  '"line": "15.2.0", "extra": 1}}}', False),
                 (f'{{"host": {{"a b": {cc}}}}}', False),
                 (f'{{"host": {{"imce-fake-cc": {cc}, "imce-fake-cc": {cc}}}}}', False),
                 (f'{{"host": {{"x": {cc}}}, "host": {{"imce-fake-cc": {cc}}}}}', False),
                 ('{"host": {"imce-fake-cc": {"version": "15.2.0", "version": "14.1.0", '
                  '"probe": ["-v"], "line": "15.2.0"}}}', False),
                 (f'{{"host": {{"imce-fake-cc": {cc}}}}}', True),
                 (f'{{"host": {{"imce-fake-cc": {cc}}}, "device": {{}}}}', True),
                 (f'{{"host": {{"imce-fake-cc": {cc}}}, "device": {{"nvcc": "12.9.86"}}}}',
                  True),
                 (f'{{"host": {{"imce-fake-cc": {cc}}}, "device": {{"nvcc": {nvcc}, '
                  f'"nvcc": {nvcc}}}}}', True)]
        self.denv = {**self.env, "IMCE_REMOTE_DEVICE_WRAPPER": "/nowhere/wrap"}
        for n, (content, device) in enumerate(cases):
            with self.subTest(content=content, device=device):
                if content is None:
                    path.unlink()
                else:
                    path.write_text(content)
                commit_all(self.fx.root, f"pins {n}")
                self.refused_before_start(PIN_FILE, device=device)
        # A name given twice, each case valid once the repetition is read as
        # one value: only duplicate detection refuses it, by name.
        other = json.dumps({**CC_PIN, "version": "14.1.0", "line": "14.1.0"})
        twice = [
            (f'{{"host": {{"imce-fake-cc": {cc}}}, "host": {{"imce-fake-cc": {cc}}}}}', False,
             "host"),
            (f'{{"host": {{"imce-fake-cc": {cc}, "imce-fake-cc": {other}}}}}', False,
             "imce-fake-cc"),
            (f'{{"host": {{"imce-fake-cc": {other}, "imce-fake-cc": {cc}}}}}', False,
             "imce-fake-cc")]
        for field in ("version", "probe", "line"):
            value = json.dumps(CC_PIN[field])
            twice.append(('{"host": {"imce-fake-cc": ' + json.dumps(CC_PIN)[:-1]
                          + f', "{field}": {value}}}}}}}', False, field))
        twice.append((f'{{"host": {{"imce-fake-cc": {cc}}}, "device": {{"imce-fake-nvcc": '
                       f'{nvcc}}}, "device": {{"imce-fake-nvcc": {nvcc}}}}}', True, "device"))
        for n, (content, device, name) in enumerate(twice):
            with self.subTest(twice=content, device=device):
                self.assertEqual(json.loads(content)["host"]["imce-fake-cc"]["probe"],
                                 CC_PIN["probe"])
                path.write_text(content)
                commit_all(self.fx.root, f"pins twice {n}")
                self.refused_before_start(f"a name is given twice: {name}", device=device)

    def test_the_command_text_adds_no_header_probe(self) -> None:
        # The fake compiler's --version branch leaves a sentinel; its other
        # branch compiles (prints). Neither a command that names it nor one
        # that runs it makes the runner probe it (F110).
        sentinel = self.base / "probed-clang++-77"
        write(self.pintools, "clang++-77",
              f'#!/bin/sh\n[ "$1" = --version ] && touch {sentinel} && '
              'echo "clang version 77.0.0" && exit 0\necho "compiled by clang++-77"\n')
        (self.pintools / "clang++-77").chmod(0o755)
        self.assertEqual(self.run_remote("clang++-77 -c x.cc", log=self.LOG2), 0)
        self.assertIn("compiled by clang++-77", self.output(self.LOG2))
        self.assertFalse(sentinel.exists())
        self.assertEqual(self.run_remote("echo clang++-77 g++-77"), 0)
        self.assertFalse(sentinel.exists())
        header = self.output().partition("== command output")[0]
        probes = header.partition("command: ")[0]
        self.assertIn("echo clang++-77 g++-77", header)  # the command line itself
        self.assertNotIn("clang++-77", probes)
        self.assertNotIn("77.0.0", header)

    def test_pins_are_read_at_the_commit_run_not_from_the_work_tree(self) -> None:
        (self.fx.root / PIN_FILE).write_text(json.dumps(
            {"host": {"imce-fake-cc": {**CC_PIN, "version": "9.9.9", "line": "9.9.9"}}}))
        self.assertEqual(self.run_remote("true"), 0)  # HEAD pins 15.2.0; untested change

    def test_no_other_pin_file_is_read(self) -> None:
        # A committed alternate file and a variable naming it change nothing.
        write(self.fx.root, "fixtures/alternate.json", json.dumps(
            {"host": {"imce-fake-cc": {**CC_PIN, "version": "14.1.0", "line": "14.1.0"}}}))
        commit_all(self.fx.root, "alternate pins")
        other = self.base / "other"
        self.tool("imce-fake-cc", "x", other, dump="14.1.0")
        mark = self.base / "ran"
        env = {**self.env, "IMCE_REMOTE_PATH": str(other),
               "IMCE_REMOTE_PINS": "fixtures/alternate.json"}  # not a setting: ignored
        self.assertEqual(self.run_remote(f"touch {mark}", env=env), RUNNER_FAILURE)
        self.assertIn("does not print the pinned line '15.2.0'", self.output())
        self.assertFalse(mark.exists())


class PinVerdict(unittest.TestCase):
    """remote.pin_verdict on hand-written captured bytes: the closed byte
    set (printable ASCII, tab, LF), exit 0, one LF-separated line equal to
    the pinned line."""

    def test_table(self) -> None:
        line = "15.2.0"
        cases = (  # output, status, None for a pass or the refusal's words
            (b"15.2.0\n", "0", None),
            (b"15.2.0", "0", None),  # a last line without LF
            (b"banner\n15.2.0\nmore\n", "0", None),
            (b"a\tb\n15.2.0\n", "0", None),
            (b"15.2.0\n", "3", "failed on the host (exit 3)"),
            (b"15.2.0\n", "missing", "is missing on the host"),
            (b"15.2.0\n", "", "no exit status captured"),
            (b"15.2.0\n", "0\n", "no exit status captured"),
            (b"", "0", "printed nothing"),
            (b"\n", "0", "does not print the pinned line '15.2.0'"),
            (b"15.2.1\n", "0", "does not print the pinned line"),
            (b" 15.2.0\n", "0", "does not print the pinned line"),
            (b"15.2.0 \n", "0", "does not print the pinned line"),
            (b"15.2.0\x00other\n", "0", "byte 0x00 at offset 6"),
            (b"15.2.\x000\n", "0", "byte 0x00 at offset 5"),
            (b"15.2.0\x00\n", "0", "byte 0x00 at offset 6"),
            (b"15.2.0\r\n", "0", "byte 0x0d at offset 6"),
            (b"x\x1b[0m\n15.2.0\n", "0", "byte 0x1b at offset 1"),
            (b"15.2.0\n\xc3\xa9\n", "0", "byte 0xc3 at offset 7"),
            (b"15.2.0\n\x7f\n", "0", "byte 0x7f at offset 7"))
        for output, status, word in cases:
            with self.subTest(output=output, status=status):
                if word is None:
                    remote.pin_verdict("imce-fake-cc", line, output, status)
                    continue
                with self.assertRaises(StateError) as caught:
                    remote.pin_verdict("imce-fake-cc", line, output, status)
                self.assertIn(word, str(caught.exception))

    def test_the_cli_reads_the_files_and_decodes_the_line(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out, st = Path(tmp) / "o", Path(tmp) / "s"
            out.write_bytes(b"15.2.0\x00\n")
            st.write_text("0")
            args = ["imce-fake-cc", "15.2.0".encode().hex(), str(out), str(st)]
            self.assertEqual(remote.gpu_command("pin-check", args), 1)
            out.write_bytes(b"x\n15.2.0\n")
            self.assertEqual(remote.gpu_command("pin-check", args), 0)
            for bad in (["imce-fake-cc", "-x", str(out), str(st)],
                        ["imce-fake-cc", "3g", str(out), str(st)],
                        ["imce-fake-cc", "31", "o", str(st)],
                        ["imce-fake-cc", "31", str(out)]):
                with self.subTest(args=bad):
                    self.assertEqual(remote.gpu_command("pin-check", bad), 1)


def rows(*table: tuple[int, int, int]) -> str:
    return "".join(f"{i}, {u}, {m}\n" for i, u, m in table)


class GpuSelection(unittest.TestCase):
    """remote.select_gpu and remote.gpu_identity on hand-written samples:
    three samples, every row parsed, the same GPUs, idle = utilisation 0
    and at most 512 MiB in use in every sample, lowest index."""

    def test_choices(self) -> None:
        idle2 = rows((0, 0, 0), (1, 0, 0))
        cases = (
            ("all idle: the lowest index", [idle2] * 3, None, 0),
            ("GPU 0 busy in sample 1 only", [rows((0, 3, 0), (1, 0, 0)), idle2, idle2], None, 1),
            ("GPU 0 busy in sample 2 only", [idle2, rows((0, 3, 0), (1, 0, 0)), idle2], None, 1),
            ("GPU 0 busy in sample 3 only", [idle2, idle2, rows((0, 3, 0), (1, 0, 0))], None, 1),
            ("memory in sample 3 only", [idle2, idle2, rows((0, 0, 513), (1, 0, 0))], None, 1),
            ("the limit itself is idle", [rows((0, 0, 512), (1, 0, 0))] * 3, None, 0),
            ("utilisation with no memory is busy", [rows((0, 1, 0), (1, 0, 9))] * 3, None, 1),
            ("rows out of order, numeric index", [rows((10, 0, 0), (2, 0, 0), (11, 0, 0))] * 3,
             None, 2),
            ("restricted to GPU 1", [idle2] * 3, "1", 1),
            ("no final newline", [idle2.rstrip("\n")] * 3, None, 0))
        for name, samples, only, expected in cases:
            with self.subTest(name):
                self.assertEqual(remote.select_gpu(samples, only), expected)

    def test_refusals(self) -> None:
        idle = rows((0, 0, 0), (1, 0, 0))
        busy_each = [rows((0, 0, 0), (1, 9, 0)), rows((0, 9, 0), (1, 0, 0)),
                     rows((0, 0, 0), (1, 9, 0))]
        cases = (
            ("two samples", [idle] * 2, None, "2 GPU samples, not 3"),
            ("four samples", [idle] * 4, None, "4 GPU samples, not 3"),
            ("no GPU idle in all three, one idle in each", busy_each, None, "no idle GPU"),
            ("all busy", [rows((0, 100, 30000), (1, 0, 900))] * 3, None, "no idle GPU"),
            ("named GPU busy", [rows((0, 0, 0), (1, 50, 0))] * 3, "1", "no idle GPU"),
            ("named GPU absent", [idle] * 3, "9", "no GPU 9 on the host"),
            ("empty sample", [idle, "", idle], None, "GPU sample 2: no GPU"),
            ("blank line", [idle, idle, idle + "\n"], None, "GPU sample 3: a malformed row"),
            ("missing field", [idle, rows((0, 0, 0)) + "1, 0\n", idle], None, "malformed row"),
            ("text row", [idle + "No devices were found\n"] * 3, None, "malformed row"),
            ("N/A field", ["0, [N/A], 0\n"] * 3, None, "malformed row"),
            ("spaces", ["0,0,0\n"] * 3, None, "malformed row"),
            ("contradictory rows", [rows((0, 100, 30000), (0, 0, 0))] * 3, None,
             "GPU 0 given twice"),
            ("a GPU missing in one sample", [idle, rows((0, 0, 0)), idle], None,
             "GPU sample 2: other GPUs than sample 1"),
            ("an extra GPU in one sample", [idle, idle, rows((0, 0, 0), (1, 0, 0), (2, 0, 0))],
             None, "GPU sample 3: other GPUs than sample 1"))
        for name, samples, only, word in cases:
            with self.subTest(name):
                with self.assertRaises(StateError) as caught:
                    remote.select_gpu(samples, only)
                self.assertIn(word, str(caught.exception))

    def test_bytes(self) -> None:
        idle = rows((0, 0, 0), (1, 0, 0)).encode()
        self.assertEqual(remote.select_gpu([idle] * 3), 0)
        for samples, word in (([idle, idle, idle + b"\n"], "GPU sample 3: a malformed row"),
                              ([idle, b"0, 0, \xff\n", idle],
                               "GPU sample 2: byte 0xff at offset 6"),
                              ([idle, b"0, 0, 0\r\n", idle],
                               "GPU sample 2: byte 0x0d at offset 7"),
                              ([idle, b"0, 0, 0\x00\n", idle],
                               "GPU sample 2: byte 0x00 at offset 7")):
            with self.subTest(word=word), self.assertRaises(StateError) as caught:
                remote.select_gpu(samples)
            self.assertIn(word, str(caught.exception))
        self.assertEqual(remote.gpu_identity(b"0, Fake GPU, 550.67\n", 0),
                         "0, Fake GPU, 550.67")
        for output in (b"0, Fake GPU, 550.67\n\n", b"--help\n", b"0, Fake \xff, 550.67\n"):
            with self.subTest(output=output), self.assertRaises(StateError):
                remote.gpu_identity(output, 0)
        # Each refused byte inside an otherwise valid name, by value and offset.
        for output, expected in ((b"0, Fake\x00 GPU, 550.67\n", "byte 0x00 at offset 7"),
                                 (b"0, Fake\r GPU, 550.67\n", "byte 0x0d at offset 7"),
                                 (b"0, Fake\xff GPU, 550.67\n", "byte 0xff at offset 7")):
            with self.subTest(output=output), self.assertRaises(StateError) as caught:
                remote.gpu_identity(output, 0)
            self.assertIn(f"the identity query of GPU 0: {expected}", str(caught.exception))

    def test_identity(self) -> None:
        self.assertEqual(remote.gpu_identity("0, NVIDIA RTX A6000, 550.67\n", 0),
                         "0, NVIDIA RTX A6000, 550.67")
        self.assertEqual(remote.gpu_identity("3, Fake GPU, 550.67.01", 3),
                         "3, Fake GPU, 550.67.01")
        for output, gpu in (("0, Fake GPU", 0), ("0,  , 550.67", 0), ("0, , 550.67", 0),
                            ("0, Fake GPU, 550.", 0), ("0, Fake GPU, 550", 0),
                            ("0, Fake GPU, 550.67\n0, Other, 1.0", 0),
                            ("1, Fake GPU, 550.67", 0), ("", 0), ("\n", 0),
                            ("0, Fake, GPU, 550.67", 0)):
            with self.subTest(output=output), self.assertRaises(StateError) as caught:
                remote.gpu_identity(output, gpu)
            self.assertIn("no single row of index, name and driver", str(caught.exception))


def rows4(*table: tuple[int, int, int, int]) -> str:
    return "".join(f"{i}, {u}, {m}, {t}\n" for i, u, m, t in table)


class SharedGpuSelection(unittest.TestCase):
    """The shared-GPU rule (user decision 2027-01-03): with a shared list,
    rows carry the total memory; an idle GPU is preferred; otherwise the
    lowest listed GPU with utilisation 0 and at least 16384 MiB free in
    every sample. Expectations are written out, not taken from the code."""

    IDLE_RULE = "device rule: idle (utilisation 0 % and at most 512 MiB in use in 3 samples)"

    def test_choices(self) -> None:
        forgotten = [rows4((0, 0, 6685, 49140), (1, 0, 7564, 49140), (2, 100, 1725, 49140)),
                     rows4((0, 0, 6685, 49140), (1, 0, 7564, 49140), (2, 100, 1725, 49140)),
                     rows4((0, 0, 6690, 49140), (1, 0, 7564, 49140), (2, 97, 1725, 49140))]
        cases = (
            ("an idle GPU is preferred to a shared one",
             [rows4((0, 0, 6685, 49140), (1, 0, 512, 49140))] * 3, (0,), None,
             (1, self.IDLE_RULE)),
            ("no idle GPU: the lowest listed one", forgotten, (1, 0), None,
             (0, "device: GPU 0, shared with other processes: 6685, 6685, 6690 MiB in use, "
                 "utilisation 0 % in 3 samples")),
            ("only a listed GPU is shared", forgotten, (1,), None,
             (1, "device: GPU 1, shared with other processes: 7564, 7564, 7564 MiB in use, "
                 "utilisation 0 % in 3 samples")),
            ("restricted to GPU 1", forgotten, (0, 1), "1",
             (1, "device: GPU 1, shared with other processes: 7564, 7564, 7564 MiB in use, "
                 "utilisation 0 % in 3 samples")),
            ("exactly 16384 MiB free is enough",
             [rows4((0, 0, 32756, 49140))] * 3, (0,), None,
             (0, "device: GPU 0, shared with other processes: 32756, 32756, 32756 MiB in use, "
                 "utilisation 0 % in 3 samples")),
            ("another total: 16384 MiB free of 24564",
             [rows4((0, 0, 40000, 49140), (1, 0, 8180, 24564))] * 3, (0, 1), None,
             (1, "device: GPU 1, shared with other processes: 8180, 8180, 8180 MiB in use, "
                 "utilisation 0 % in 3 samples")),
            ("idle by the old rule with the list set", [rows4((0, 0, 0, 49140))] * 3, (0,),
             None, (0, self.IDLE_RULE)))
        for name, samples, shared, only, expected in cases:
            with self.subTest(name):
                self.assertEqual(remote.choose_gpu(samples, only, shared), expected)
                self.assertEqual(remote.select_gpu(samples, only, shared), expected[0])
                self.assertEqual(remote.select_gpu([s.encode() for s in samples], only,
                                                   shared), expected[0])

    def test_refusals(self) -> None:
        cases = (
            ("listed GPU computing in one sample",
             [rows4((0, 0, 6685, 49140)), rows4((0, 1, 6685, 49140)),
              rows4((0, 0, 6685, 49140))], (0,), None,
             "no idle GPU (utilisation 0 % and at most 512 MiB in use in each of 3 samples) "
             "and no shared GPU (0) with utilisation 0 % and at least 16384 MiB free in each; "
             "try again later"),
            ("listed GPU with 16383 MiB free in one sample",
             [rows4((0, 0, 6685, 49140)), rows4((0, 0, 32757, 49140)),
              rows4((0, 0, 6685, 49140))], (0,), None, "and no shared GPU (0)"),
            ("another total: 16383 MiB free of 24564 in one sample",
             [rows4((0, 0, 8180, 24564)), rows4((0, 0, 8181, 24564)),
              rows4((0, 0, 8180, 24564))], (0,), None, "and no shared GPU (0)"),
            ("listed GPU with more in use than its total",
             [rows4((0, 0, 50000, 49140))] * 3, (0,), None, "and no shared GPU (0)"),
            ("an unlisted GPU with memory in use stays busy",
             [rows4((0, 0, 6685, 49140), (1, 100, 1725, 49140))] * 3, (1,), None,
             "and no shared GPU (1)"),
            ("restricted to an unlisted busy GPU",
             [rows4((0, 0, 6685, 49140), (1, 0, 7564, 49140))] * 3, (1,), "0",
             "and no shared GPU (1)"),
            ("a listed GPU absent from the host", [rows4((0, 0, 6685, 49140))] * 3, (3,), None,
             "and no shared GPU (3)"),
            ("three-field rows with the list set", [rows((0, 0, 6685))] * 3, (0,), None,
             "GPU sample 1: a malformed row"),
            ("four-field rows without the list", [rows4((0, 0, 0, 49140))] * 3, (), None,
             "GPU sample 1: a malformed row"))
        for name, samples, shared, only, word in cases:
            with self.subTest(name):
                with self.assertRaises(StateError) as caught:
                    remote.choose_gpu(samples, only, shared)
                self.assertIn(word, str(caught.exception))
        # Without a list the refusal text is the old one, word for word.
        with self.assertRaises(StateError) as caught:
            remote.select_gpu([rows((0, 0, 6685))] * 3)
        self.assertEqual(str(caught.exception),
                         "no idle GPU (utilisation 0 % and at most 512 MiB in use in each of "
                         "3 samples); try again later")

    def test_list_syntax(self) -> None:
        self.assertEqual(remote.shared_list("0,1"), (0, 1))
        self.assertEqual(remote.shared_list("5"), (5,))
        self.assertEqual(remote.shared_list("10,2"), (10, 2))
        for text in ("", "0, 1", " 0", "0,", ",0", "0,,1", "a", "0;1", "1234", "0,0", "-1",
                     "0x1", "1\n"):
            with self.subTest(text=text), self.assertRaises(StateError) as caught:
                remote.shared_list(text)
            self.assertIn("IMCE_REMOTE_GPU_SHARED", str(caught.exception))

    def test_host_command(self) -> None:
        import contextlib
        import io
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            files = []
            for n, row in enumerate(("0, 0, 6685, 49140\n", "0, 0, 6685, 49140\n",
                                     "0, 0, 6700, 49140\n"), 1):
                f = Path(tmp) / f"s{n}"
                f.write_text(row)
                files.append(str(f))
            for shared, describe, rc, expected in (
                    ("0", False, 0, "0\n"),
                    ("0", True, 0, "device: GPU 0, shared with other processes: 6685, 6685, "
                                   "6700 MiB in use, utilisation 0 % in 3 samples\n"),
                    (None, False, 1, "malformed row"),
                    ("0,0", False, 1, "given twice")):
                with self.subTest(shared=shared, describe=describe):
                    out, err = io.StringIO(), io.StringIO()
                    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                        got = remote.gpu_command("select-gpu", files, None, shared, describe)
                    self.assertEqual(got, rc)
                    if rc == 0:
                        self.assertEqual(out.getvalue(), expected)
                    else:
                        self.assertIn(expected, err.getvalue())


class WrapperCase(RemoteCase):
    """The host's GPU wrapper, fake GPUs and tools inside and outside it."""

    SECRET = "host-secret-dir-5b1c"  # a recognisable host path component

    def setUp(self) -> None:
        super().setUp()
        self.wrapper = self.base / self.SECRET / "gpuwrap"
        self.wraplog = self.base / "wrap.log"
        # Inside the wrapper the tools of self.inside come first, so a probe
        # that runs outside it sees other versions.
        self.inside = self.base / "inside"
        self.tool("imce-fake-cc", "imce-fake-cc (Fake) 15.2.0", self.inside)
        self.tool("imce-fake-nvcc", "Cuda compilation tools, release 12.9, V12.9.86",
                  self.inside)
        self.tool("g++", "g++ (inside) 14.3.0", self.inside)
        self.tool("nvcc", "Cuda compilation tools, release 12.9, V12.9.86 (inside)", self.inside)
        self.tool("g++", "g++ (outside) 99.9.9")
        self.tool("nvcc", "Cuda compilation tools, release 13.3, V13.3.73 (outside)")
        # The host pin holds inside the wrapper only (F105).
        self.tool("imce-fake-cc", "imce-fake-cc (outside) 99.9.9", dump="99.9.9")
        self.tool("imce-fake-nvcc", "Cuda compilation tools, release 13.3, V13.3.73")
        self.wrap_body = ""
        self.write_wrapper()
        self.samples([rows((0, 100, 30000), (1, 0, 3), (2, 0, 2))] * 3)
        self.denv = {**self.env, "IMCE_REMOTE_DEVICE_WRAPPER": str(self.wrapper)}

    def write_wrapper(self) -> None:
        write(self.wrapper.parent, self.wrapper.name,
              f'#!/bin/sh\necho "$*" >> {self.wraplog}\n{self.wrap_body}'
              f'PATH={self.inside}:$PATH IMCE_IN_WRAPPER=1 exec "$@"\n')
        self.wrapper.chmod(0o755)

    def samples(self, tables: list[str], status: int = 0, ident: str | None = None,
                ident_status: int = 0) -> None:
        """A fake nvidia-smi inside the wrapper: the n-th utilisation query
        prints tables[n-1] (the last one after that), counted in a file."""
        self.count = self.base / "samples.count"
        if self.count.exists():
            self.count.unlink()
        data = self.base / "samples"
        data.mkdir(exist_ok=True)
        for n, table in enumerate(tables, 1):
            (data / str(n)).write_text(table)
        ident_line = (f"printf '%s\\n' {shlex.quote(ident)}" if ident is not None
                      else 'echo "$2, Fake GPU $2, 550.67"')
        write(self.inside, "nvidia-smi",
              '#!/bin/sh\ncase "$*" in\n*utilization*)\n'
              f'  n=$(( $(cat {self.count} 2>/dev/null || echo 0) + 1 )); '
              f'echo $n > {self.count}\n'
              f'  f={data}/$n; [ -f "$f" ] || f={data}/{len(tables)}; cat "$f"\n'
              f'  exit {status} ;;\n'
              f'*) {ident_line}; exit {ident_status} ;;\nesac\n')
        (self.inside / "nvidia-smi").chmod(0o755)

    def device_run(self, env: dict | None = None, log: str | None = None) -> tuple[int, Path]:
        mark = self.base / f"ran-{len(list(self.base.glob('ran-*')))}"
        cmd = f'touch {mark} && echo "in=$IMCE_IN_WRAPPER gpu=$CUDA_VISIBLE_DEVICES"'
        return self.run_remote(cmd, env=env or self.denv, device=True, log=log), mark


class Device(WrapperCase):
    """--device: wrapper, GPU selection on the host, device pins."""

    def test_runs_in_the_wrapper_on_the_chosen_gpu(self) -> None:
        rc, mark = self.device_run()
        self.assertEqual(rc, 0, self.output())
        header, _, out = self.output().partition("== command output")
        self.assertIn("in=1 gpu=1", out)
        self.assertTrue(mark.exists())
        self.assertIn("device: GPU 1, Fake GPU 1, 550.67\n", header)
        self.assertEqual(self.count.read_text().strip(), "3")  # three samples
        self.assertIn("pinned: imce-fake-nvcc: Cuda compilation tools, release 12.9, V12.9.86",
                      header)
        self.assertIn("pinned: imce-fake-cc: 15.2.0", header)
        # The host pin ran inside the wrapper (outside it prints 99.9.9).
        self.assertIn("imce-fake-cc -dumpfullversion", self.wraplog.read_text())
        # The toolchain probes ran inside the wrapper: the inside tools.
        self.assertIn("g++: g++ (inside) 14.3.0", header)
        self.assertIn("nvcc: Cuda compilation tools, release 12.9, V12.9.86 (inside)", header)
        self.assertNotIn("outside", header)

    def test_the_host_choice_follows_select_gpu(self) -> None:
        idle2 = rows((0, 0, 0), (1, 0, 0))
        for n, (tables, extra, expected) in enumerate((
                ([idle2, idle2, rows((0, 7, 0), (1, 0, 0))], {}, "1"),
                ([rows((0, 7, 0), (1, 0, 0)), idle2, idle2], {}, "1"),
                ([rows((10, 0, 0), (2, 0, 0))] * 3, {}, "2"),
                ([rows((0, 0, 0), (1, 0, 0), (2, 0, 0))] * 3, {"IMCE_REMOTE_GPU": "2"}, "2"))):
            with self.subTest(n=n):
                self.samples(tables)
                log = f".imce-evidence/CTX-CORE/sel-{n}.log"
                rc, mark = self.device_run(env={**self.denv, **extra}, log=log)
                self.assertEqual(rc, 0, self.output(log))
                self.assertIn(f"gpu={expected}\n", self.output(log))
                self.assertEqual(self.count.read_text().strip(), "3")
                self.assertTrue(mark.exists())

    def test_a_refused_choice_or_failed_query_is_a_runner_failure(self) -> None:
        for n, (spec, extra, word) in enumerate((
                (dict(tables=[rows((0, 0, 0), (1, 9, 0)), rows((0, 9, 0), (1, 0, 0)),
                              rows((0, 0, 0), (1, 9, 0))]), {}, "no idle GPU"),
                (dict(tables=[rows((0, 0, 0), (1, 50, 0))] * 3), {"IMCE_REMOTE_GPU": "1"},
                 "no idle GPU"),
                (dict(tables=[rows((0, 0, 0))] * 3), {"IMCE_REMOTE_GPU": "9"}, "no GPU 9"),
                (dict(tables=[rows((0, 0, 0))] * 3, status=3), {},
                 "GPU sample 1: nvidia-smi failed"),
                (dict(tables=[rows((0, 100, 30000), (0, 0, 0))] * 3), {}, "GPU 0 given twice"),
                (dict(tables=[rows((0, 0, 0)), rows((0, 0, 0)) + "1, 0\n",
                              rows((0, 0, 0))]), {}, "malformed row"),
                (dict(tables=[rows((0, 0, 0))] * 3, ident_status=6, ident="0, Fake, 550.67"),
                 {}, "identity query of GPU 0 failed"),
                (dict(tables=[rows((0, 0, 0))] * 3, ident="0, Fake GPU, 550."), {},
                 "no single row"),
                # The query output reaches the check byte for byte (F104).
                (dict(tables=[rows((0, 0, 0)), rows((0, 0, 0)), rows((0, 0, 0)) + "\n"]), {},
                 "GPU sample 3: a malformed row"),
                (dict(tables=[rows((0, 0, 0))] * 3, ident="0, Fake GPU, 550.67\n"), {},
                 "no single row"),
                (dict(tables=[rows((0, 0, 0))] * 3, ident="--help"), {}, "no single row"))):
            with self.subTest(n=n, word=word):
                self.samples(**spec)
                log = f".imce-evidence/CTX-CORE/busy-{n}.log"
                rc, mark = self.device_run(env={**self.denv, **extra}, log=log)
                self.assertEqual(rc, RUNNER_FAILURE)
                self.assertIn(word, self.output(log))
                self.assertNotIn("== command output", self.output(log))
                self.assertFalse(mark.exists())

    def test_no_setting_admits_a_busy_gpu(self) -> None:
        self.samples([rows((0, 0, 900))] * 3)
        for key, value in (("IMCE_REMOTE_GPU_FREE_MIB", "100000"), ("IMCE_REMOTE_GPU", "0")):
            with self.subTest(key=key):
                rc, mark = self.device_run(env={**self.denv, key: value},
                                           log=f".imce-evidence/CTX-CORE/share-{key}.log")
                self.assertEqual(rc, RUNNER_FAILURE)
                self.assertFalse(mark.exists())

    def test_device_pins_are_checked(self) -> None:
        self.tool("imce-fake-nvcc", "Cuda compilation tools, release 13.3, V13.3.73",
                  self.inside)
        rc, mark = self.device_run()
        self.assertEqual(rc, RUNNER_FAILURE)
        self.assertIn("imce-fake-nvcc on the host does not print the pinned line", self.output())
        self.assertFalse(mark.exists())
        (self.inside / "imce-fake-nvcc").unlink()
        (self.pintools / "imce-fake-nvcc").unlink()
        rc, mark = self.device_run(log=self.LOG2)
        self.assertEqual(rc, RUNNER_FAILURE)
        self.assertIn("pinned tool imce-fake-nvcc is missing", self.output(self.LOG2))
        self.assertFalse(mark.exists())

    def test_host_pins_run_inside_the_wrapper(self) -> None:
        # Inside wrong, outside right: refused.
        self.tool("imce-fake-cc", "imce-fake-cc (inside) 14.1.0", self.inside, dump="14.1.0")
        self.tool("imce-fake-cc", "imce-fake-cc (outside) 15.2.0", dump="15.2.0")
        rc, mark = self.device_run()
        self.assertEqual(rc, RUNNER_FAILURE)
        self.assertIn("imce-fake-cc on the host does not print the pinned line '15.2.0'",
                      self.output())
        self.assertNotIn("== command output", self.output())
        self.assertFalse(mark.exists())

    def test_wrapper_output_does_not_satisfy_a_pin(self) -> None:
        # The wrapper prints the pinned line on standard output, only when it
        # starts the nvcc pin check; the tool inside prints another version.
        self.wrap_body = ('case "$*" in *imce-fake-nvcc*) '
                          'echo "Cuda compilation tools, release 12.9, V12.9.86" ;; esac\n')
        self.write_wrapper()
        self.tool("imce-fake-nvcc", "Cuda compilation tools, release 13.3, V13.3.73",
                  self.inside)
        rc, mark = self.device_run()
        self.assertEqual(rc, RUNNER_FAILURE)
        self.assertIn("imce-fake-nvcc on the host does not print the pinned line", self.output())
        self.assertNotIn("== command output", self.output())
        self.assertFalse(mark.exists())

    def test_wrapper_diagnostics_do_not_satisfy_a_pin(self) -> None:
        self.wrap_body = 'echo "Cuda compilation tools, release 12.9, V12.9.86" >&2\n'
        self.write_wrapper()
        self.tool("imce-fake-nvcc", "Cuda compilation tools, release 13.3, V13.3.73",
                  self.inside)
        rc, mark = self.device_run()
        self.assertEqual(rc, RUNNER_FAILURE)
        self.assertIn("imce-fake-nvcc on the host does not print the pinned line", self.output())
        self.assertFalse(mark.exists())

    def test_no_host_path_reaches_the_log(self) -> None:
        # A wrapper that prints its own path, its directory and the remote
        # root on every call, in successful and refused runs alike.
        self.wrap_body = f'echo "$0 in $(dirname $0) under {self.rroot}" >&2\n'
        self.write_wrapper()
        logs = []
        rc, _ = self.device_run()
        self.assertEqual(rc, 0, self.output())
        logs.append(self.LOG)
        for n, spec in enumerate((dict(tables=[rows((0, 9, 0))] * 3),
                                  dict(tables=[rows((0, 0, 0))] * 3, ident_status=6,
                                       ident=f"{self.wrapper}: failed"),
                                  dict(tables=[f"{self.wrapper}\n"] * 3))):
            self.samples(**spec)
            log = f".imce-evidence/CTX-CORE/paths-{n}.log"
            self.assertEqual(self.device_run(log=log)[0], RUNNER_FAILURE)
            logs.append(log)
        for log in logs:
            with self.subTest(log=log):
                text = self.output(log)
                self.assertNotIn(self.SECRET, text)
                self.assertNotIn(str(self.rroot), text)
        self.assertIn("<gpu-wrapper-dir>/gpuwrap in <gpu-wrapper-dir>", self.output())

    def test_without_a_wrapper_setting_the_run_is_refused(self) -> None:
        with self.assertRaises(StateError) as caught:
            self.run_remote("true", device=True)
        self.assertIn("IMCE_REMOTE_DEVICE_WRAPPER", str(caught.exception))
        self.assertEqual(self.ssh_calls(), "")
        for key, value in (("IMCE_REMOTE_DEVICE_WRAPPER", "rel/wrap"),
                           ("IMCE_REMOTE_GPU", "x")):
            with self.subTest(key=key), self.assertRaises(StateError) as caught:
                self.run_remote("true", device=True, env={**self.denv, key: value})
            self.assertIn(key, str(caught.exception))
            self.assertEqual(self.ssh_calls(), "")
        self.assertFalse((self.fx.root / self.LOG).exists())


class SharedDevice(WrapperCase):
    """--device with IMCE_REMOTE_GPU_SHARED: the query asks for the total
    memory, the host chooses by the shared rule, the header says so."""

    FORGOTTEN = rows4((0, 0, 6685, 49140), (1, 0, 7564, 49140), (2, 100, 1725, 49140))

    def test_a_listed_gpu_is_shared_and_the_header_says_so(self) -> None:
        self.samples([self.FORGOTTEN] * 3)
        rc, mark = self.device_run(env={**self.denv, "IMCE_REMOTE_GPU_SHARED": "0,1"})
        self.assertEqual(rc, 0, self.output())
        header, _, out = self.output().partition("== command output")
        self.assertIn("in=1 gpu=0", out)
        self.assertTrue(mark.exists())
        self.assertIn("device: GPU 0, Fake GPU 0, 550.67\n"
                      "device: GPU 0, shared with other processes: 6685, 6685, 6685 MiB in "
                      "use, utilisation 0 % in 3 samples\n", header)
        self.assertEqual(self.count.read_text().strip(), "3")
        self.assertIn("--query-gpu=index,utilization.gpu,memory.used,memory.total ",
                      self.wraplog.read_text())

    def test_an_idle_gpu_is_still_preferred(self) -> None:
        self.samples([rows4((0, 0, 6685, 49140), (1, 0, 3, 49140))] * 3)
        rc, _ = self.device_run(env={**self.denv, "IMCE_REMOTE_GPU_SHARED": "0"})
        self.assertEqual(rc, 0, self.output())
        header, _, out = self.output().partition("== command output")
        self.assertIn("in=1 gpu=1", out)
        self.assertIn("device: GPU 1, Fake GPU 1, 550.67\ndevice rule: idle (utilisation 0 % "
                      "and at most 512 MiB in use in 3 samples)\n", header)
        self.assertNotIn("shared with other processes", header)

    def test_without_the_setting_nothing_changes(self) -> None:
        rc, _ = self.device_run()
        self.assertEqual(rc, 0, self.output())
        header = self.output().partition("== command output")[0]
        self.assertNotIn("device rule", header)
        self.assertNotIn("shared", header)
        self.assertNotIn("memory.total", self.wraplog.read_text())
        self.assertIn("--query-gpu=index,utilization.gpu,memory.used ",
                      self.wraplog.read_text())

    def test_refusals_are_runner_failures(self) -> None:
        computing = [self.FORGOTTEN,
                     rows4((0, 4, 6685, 49140), (1, 0, 7564, 49140), (2, 100, 1725, 49140)),
                     self.FORGOTTEN]
        for n, (tables, extra, word) in enumerate((
                (computing, {"IMCE_REMOTE_GPU_SHARED": "0"}, "and no shared GPU (0)"),
                ([rows4((0, 0, 40000, 49140))] * 3, {"IMCE_REMOTE_GPU_SHARED": "0"},
                 "at least 16384 MiB free"),
                ([self.FORGOTTEN] * 3, {"IMCE_REMOTE_GPU_SHARED": "2"},
                 "and no shared GPU (2)"),
                ([self.FORGOTTEN] * 3, {"IMCE_REMOTE_GPU_SHARED": "1", "IMCE_REMOTE_GPU": "0"},
                 "and no shared GPU (1)"),
                ([rows((0, 0, 6685))] * 3, {"IMCE_REMOTE_GPU_SHARED": "0"},
                 "GPU sample 1: a malformed row"))):
            with self.subTest(n=n, word=word):
                self.samples(tables)
                log = f".imce-evidence/CTX-CORE/shared-{n}.log"
                rc, mark = self.device_run(env={**self.denv, **extra}, log=log)
                self.assertEqual(rc, RUNNER_FAILURE)
                self.assertIn(word, self.output(log))
                self.assertNotIn("== command output", self.output(log))
                self.assertFalse(mark.exists())

    def test_an_empty_environment_value_clears_the_files_list(self) -> None:
        write(self.fx.root, ".imce/remote.env", "IMCE_REMOTE_GPU_SHARED=0,1\n")
        self.samples([self.FORGOTTEN] * 3)
        # Positive control: the file's list alone enables sharing.
        rc, mark = self.device_run(log=".imce-evidence/CTX-CORE/file-list.log")
        self.assertEqual(rc, 0, self.output(".imce-evidence/CTX-CORE/file-list.log"))
        self.assertIn("in=1 gpu=0", self.output(".imce-evidence/CTX-CORE/file-list.log"))
        self.assertTrue(mark.exists())
        # An empty environment value withdraws it: the old query, refused.
        self.samples([rows((0, 0, 6685), (1, 0, 7564), (2, 100, 1725))] * 3)
        self.wraplog.write_text("")
        log = ".imce-evidence/CTX-CORE/env-empty.log"
        rc, mark = self.device_run(env={**self.denv, "IMCE_REMOTE_GPU_SHARED": ""}, log=log)
        self.assertEqual(rc, RUNNER_FAILURE)
        self.assertFalse(mark.exists())
        self.assertNotIn("== command output", self.output(log))
        self.assertIn("no idle GPU (utilisation 0 % and at most 512 MiB in use in each of 3 "
                      "samples); try again later", self.output(log))
        self.assertNotIn("shared", self.output(log))
        self.assertNotIn("memory.total", self.wraplog.read_text())
        self.assertIn("--query-gpu=index,utilization.gpu,memory.used ", self.wraplog.read_text())
        self.assertEqual(remote.settings(self.fx.root, {**self.denv,
                                                        "IMCE_REMOTE_GPU_SHARED": ""})
                         ["IMCE_REMOTE_GPU_SHARED"], "")

    def test_a_malformed_list_is_refused_before_anything_starts(self) -> None:
        for value in ("0, 1", "0,0", "x", "0,", "0;1"):
            with self.subTest(value=value), self.assertRaises(StateError) as caught:
                self.run_remote("true", device=True,
                                env={**self.denv, "IMCE_REMOTE_GPU_SHARED": value})
            self.assertIn("IMCE_REMOTE_GPU_SHARED", str(caught.exception))
            self.assertEqual(self.ssh_calls(), "")
        self.assertFalse((self.fx.root / self.LOG).exists())


class Toolkit(WrapperCase):
    """--toolkit: the GPU wrapper and the device pins, no GPU visible."""

    # The header line the claim states, written out here (not the runner's
    # constant), so a change of the runner's line fails these tests.
    MODE = "device: none, toolkit only (CUDA_VISIBLE_DEVICES is empty)"

    def toolkit_run(self, env: dict | None = None, log: str | None = None) -> tuple[int, Path]:
        mark = self.base / f"ran-{len(list(self.base.glob('ran-*')))}"
        cmd = (f'touch {mark} && echo "in=$IMCE_IN_WRAPPER '
               'gpu=${CUDA_VISIBLE_DEVICES-unset}."')
        return self.run_remote(cmd, env=env or self.denv, toolkit=True, log=log), mark

    def header_lines(self, log: str | None = None) -> list[str]:
        return self.output(log).partition("\n== command output\n")[0].split("\n")

    def spy_nvidia_smi(self) -> tuple[Path, Path]:
        """nvidia-smi inside and outside the wrapper, each leaving a marker
        on any call, whatever its arguments."""
        marks = (self.base / "smi-inside", self.base / "smi-outside")
        for folder, mark in zip((self.inside, self.pintools), marks):
            write(folder, "nvidia-smi", f"#!/bin/sh\ntouch {mark}\necho '0, 100, 30000'\n")
            (folder / "nvidia-smi").chmod(0o755)
        return marks

    def seen_tools(self) -> Path:
        """Replaces the tools inside the wrapper (the header probes' g++ and
        nvcc, the pinned imce-fake-cc and imce-fake-nvcc) by ones that also
        append the CUDA_VISIBLE_DEVICES they receive to a file."""
        seen = self.base / "seen.log"
        for name, line in (("g++", "g++ (inside) 14.3.0"),
                           ("nvcc", "Cuda compilation tools, release 12.9, V12.9.86 (inside)"),
                           ("imce-fake-cc", "imce-fake-cc (Fake) 15.2.0"),
                           ("imce-fake-nvcc", "Cuda compilation tools, release 12.9, V12.9.86")):
            write(self.inside, name,
                  f'#!/bin/sh\necho "{name} cvd=${{CUDA_VISIBLE_DEVICES-unset}}." >> {seen}\n'
                  f'[ "$1" = --version ] && echo {line!r} && exit 0\n'
                  f'[ "$1" = -dumpfullversion ] && echo {line.split()[-1]!r} && exit 0\n'
                  'echo "ran $0 $*"\n')
            (self.inside / name).chmod(0o755)
        return seen

    def test_runs_in_the_wrapper_with_no_gpu_visible_and_no_gpu_queried(self) -> None:
        # Every GPU busy, and a GPU set in the caller's environment: the
        # command still runs, in the wrapper, with CUDA_VISIBLE_DEVICES set
        # and empty, and nvidia-smi is called neither inside nor outside
        # the wrapper.
        inside, outside = self.spy_nvidia_smi()
        with mock.patch.dict(os.environ, {"CUDA_VISIBLE_DEVICES": "0"}):
            rc, mark = self.toolkit_run()
        self.assertEqual(rc, 0, self.output())
        header, _, out = self.output().partition("== command output")
        self.assertIn("in=1 gpu=.\n", out)
        self.assertTrue(mark.exists())
        self.assertFalse(inside.exists())
        self.assertFalse(outside.exists())
        self.assertIn(self.MODE, self.header_lines())
        self.assertNotIn("device: GPU", header)
        self.assertIn("pinned: imce-fake-nvcc: Cuda compilation tools, release 12.9, V12.9.86",
                      header)
        self.assertIn("pinned: imce-fake-cc: 15.2.0", header)
        self.assertIn("nvcc: Cuda compilation tools, release 12.9, V12.9.86 (inside)", header)
        self.assertNotIn("outside", header)

    def test_a_wrapper_defaulting_to_a_gpu_cannot_make_one_visible(self) -> None:
        # The wrapper gives GPU 0 to an empty or missing incoming setting.
        self.wrap_body = 'export CUDA_VISIBLE_DEVICES="${CUDA_VISIBLE_DEVICES:-0}"\n'
        self.write_wrapper()
        seen = self.seen_tools()
        rc, mark = self.toolkit_run()
        self.assertEqual(rc, 0, self.output())
        self.assertIn("in=1 gpu=.\n", self.output().partition("== command output")[2])
        self.assertTrue(mark.exists())
        # The probes of g++ and nvcc and both pin captures saw it set and
        # empty.
        lines = seen.read_text().splitlines()
        for name in ("g++", "nvcc", "imce-fake-cc", "imce-fake-nvcc"):
            self.assertIn(f"{name} cvd=.", lines)
        self.assertEqual([x for x in lines if not x.endswith(" cvd=.")], [])

    def test_wrapper_diagnostics_cannot_join_the_mode_line(self) -> None:
        # A wrapper that runs its arguments, then writes a diagnostic with no
        # line end to standard error and exits with their status.
        write(self.wrapper.parent, self.wrapper.name,
              f'#!/bin/sh\necho "$*" >> {self.wraplog}\n'
              f'PATH={self.inside}:$PATH IMCE_IN_WRAPPER=1 "$@"\nst=$?\n'
              "printf 'wrapper finished' >&2\nexit $st\n")
        self.wrapper.chmod(0o755)
        begin = ops.inputs_digest(self.fx.state(), ["core"])
        rc, mark = self.toolkit_run()
        self.assertEqual(rc, 0, self.output())
        self.assertTrue(mark.exists())
        self.assertIn(self.MODE, self.header_lines())
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-CORE-TOOLKIT", "device", "claude", "pass",
                             "true", [self.LOG], ["core"], ["CLM-CORE"], begin=begin)
        self.assertIn("is not device evidence", str(caught.exception))

    def test_device_pins_are_checked_inside_the_wrapper(self) -> None:
        self.tool("imce-fake-nvcc", "Cuda compilation tools, release 13.3, V13.3.73",
                  self.inside)
        rc, mark = self.toolkit_run()
        self.assertEqual(rc, RUNNER_FAILURE)
        self.assertIn("imce-fake-nvcc on the host does not print the pinned line", self.output())
        self.assertNotIn("== command output", self.output())
        self.assertFalse(mark.exists())

    def test_refused_without_a_wrapper_or_together_with_device(self) -> None:
        with self.assertRaises(StateError) as caught:
            self.run_remote("true", toolkit=True)
        self.assertIn("--toolkit: set IMCE_REMOTE_DEVICE_WRAPPER", str(caught.exception))
        with self.assertRaises(StateError) as caught:
            self.run_remote("true", toolkit=True, device=True, env=self.denv)
        self.assertIn("--device and --toolkit exclude each other", str(caught.exception))
        self.assertEqual(self.ssh_calls(), "")
        self.assertFalse((self.fx.root / self.LOG).exists())

    def test_a_toolkit_log_is_not_device_evidence(self) -> None:
        begin = ops.inputs_digest(self.fx.state(), ["core"])
        rc, _ = self.toolkit_run()
        self.assertEqual(rc, 0, self.output())
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-CORE-TOOLKIT", "device", "claude", "pass",
                             "true", [self.LOG], ["core"], ["CLM-CORE"], begin=begin)
        self.assertIn("is not device evidence", str(caught.exception))
        self.assertNotIn("EVD-CORE-TOOLKIT", self.fx.state().evidence)
        # A log written here with the stated line in its header is refused
        # the same way; the same line after the command output is not a
        # header line.
        written = ".imce-evidence/CTX-CORE/written.log"
        write(self.fx.root, written, f"== imce-os remote run\n{self.MODE}\n"
                                     "== command output\nok\n")
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-CORE-WRITTEN", "device", "claude", "pass",
                             "true", [written], ["core"], ["CLM-CORE"], begin=begin)
        self.assertIn("is not device evidence", str(caught.exception))
        quoted = ".imce-evidence/CTX-CORE/quoted.log"
        write(self.fx.root, quoted, f"== imce-os remote run\n== command output\n{self.MODE}\n")
        ops.add_evidence(self.fx.state(), "EVD-CORE-QUOTED", "device", "claude", "pass",
                         "true", [quoted], ["core"], ["CLM-CORE"], begin=begin)
        # The toolkit log is a test result, and a device run's log is device
        # evidence.
        ops.add_evidence(self.fx.state(), "EVD-CORE-TOOLKIT", "test", "claude", "pass",
                         "true", [self.LOG], ["core"], ["CLM-CORE"], begin=begin)
        rc, _ = self.device_run(log=self.LOG2)
        self.assertEqual(rc, 0, self.output(self.LOG2))
        ops.add_evidence(self.fx.state(), "EVD-CORE-DEVICE", "device", "claude", "pass",
                         "true", [self.LOG2], ["core"], ["CLM-CORE"], begin=begin)
        self.assertEqual(self.fx.state().evidence["EVD-CORE-DEVICE"]["type"], "device")


class Record(RemoteCase):
    def test_the_record_keeps_the_command_as_given(self) -> None:
        command = "echo Ran 3 tests && echo OK"
        begin = ops.inputs_digest(self.fx.state(), ["core"])
        self.assertEqual(self.run_remote(command, begin=begin), 0)
        ops.add_evidence(self.fx.state(), "EVD-CORE-REMOTE", "test", "claude", "pass", command,
                         [self.LOG], ["core"], ["CLM-CORE"], config="gcc-15", begin=begin)
        evd = self.fx.state().evidence["EVD-CORE-REMOTE"]
        self.assertEqual((evd["command"], evd["config"]), (command, "gcc-15"))
        self.assertNotIn(str(self.rroot), evd["sources"][0]["excerpt"])


if __name__ == "__main__":
    unittest.main()
