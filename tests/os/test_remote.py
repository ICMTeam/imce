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
        write(self.fx.root, remote.PINS, json.dumps(
            {"host": {"imce-fake-cc": "15.2.0"},
             "device": {"imce-fake-nvcc": "12.9.86", "imce-fake-cc": "15.2.0"}}))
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

    def tool(self, name: str, version_line: str, folder: Path | None = None) -> None:
        folder = folder or self.pintools
        write(folder, name, f'#!/bin/sh\n[ "$1" = --version ] && echo {version_line!r} && '
                            'exit 0\necho "ran $0 $*"\n')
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
                   configure: list[str] | None = None) -> int:
        return remote.run(self.fx.root, command, log or self.LOG, list(tested), begin=begin,
                          env=self.env if env is None else env, echo=False, device=device,
                          configure=configure)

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
        write(tools, "g++-99", '#!/bin/sh\nif [ "$1" = --version ]; then echo "g++-99 (fake) '
                               '99.1"; else echo "compiled by fake g++-99"; fi\n')
        (tools / "g++-99").chmod(0o755)
        env = {**self.env, "IMCE_REMOTE_PATH": f"{tools}:{self.pintools}",
               "IMCE_REMOTE_JOBS": "7"}
        self.assertEqual(self.run_remote(
            'export CXX=g++-99 && "$CXX" -c x.cc && '
            'echo "jobs $CMAKE_BUILD_PARALLEL_LEVEL $CTEST_PARALLEL_LEVEL $IMCE_TIDY_JOBS"',
            env=env), 0)
        header, _, command_output = self.output().partition("== command output")
        self.assertIn("g++-99: g++-99 (fake) 99.1", header)  # a compiler the command names
        self.assertIn("compiled by fake g++-99", command_output)
        self.assertIn("jobs 7 7 7", command_output)


class ConfigureEnvironment(RemoteCase):
    """--configure-env exports compiler flags for a --fresh configure."""

    def test_flags_reach_the_command_and_the_header(self) -> None:
        self.assertEqual(self.run_remote('echo "flags $CXXFLAGS|$CFLAGS" # --fresh',
                                         configure=["CXXFLAGS=-march=x86-64-v3 -O2"]), 0)
        header, _, out = self.output().partition("== command output")
        self.assertIn("configure environment: CXXFLAGS=-march=x86-64-v3 -O2", header)
        self.assertIn("flags -march=x86-64-v3 -O2|\n", out)

    def test_refusals(self) -> None:
        for command, configure, word in (
                ("cmake --preset x", ["CXXFLAGS=-O2"], "--fresh"),
                ("cmake --preset x --fresh", ["CC=gcc"], "NAME=VALUE"),
                ("cmake --preset x --fresh", ["CXXFLAGS"], "NAME=VALUE"),
                ("cmake --preset x --fresh", ["CXXFLAGS=-O2;rm -rf x"], "compiler flags only"),
                ("cmake --preset x --fresh", ["CXXFLAGS=$(id)"], "compiler flags only"),
                ("cmake --preset x --fresh", ["CXXFLAGS=-O1", "CXXFLAGS=-O2"], "twice")):
            with self.subTest(configure=configure):
                with self.assertRaises(StateError) as caught:
                    self.run_remote(command, configure=configure)
                self.assertIn(word, str(caught.exception))
                self.assertEqual(self.ssh_calls(), "")
                self.assertFalse((self.fx.root / self.LOG).exists())


class PinnedTools(RemoteCase):
    """The host's tools must be the versions pinned at the commit run."""

    def test_pinned_versions_are_checked_and_named(self) -> None:
        self.assertEqual(self.run_remote("echo ran"), 0)
        header = self.output().partition("== command output")[0]
        self.assertIn("pinned: imce-fake-cc 15.2.0", header)
        self.assertNotIn("imce-fake-nvcc", header)  # device pins only for device runs

    def test_another_version_or_a_missing_tool_is_a_runner_failure(self) -> None:
        other = self.base / "other"
        for line, word in (("imce-fake-cc (Fake 15.2.1) 15.2.1", "not the pinned version"),
                           ("imce-fake-cc 115.2.0", "not the pinned version"),
                           ("imce-fake-cc 15.2.0.1", "not the pinned version")):
            with self.subTest(line=line):
                self.tool("imce-fake-cc", line, other)
                mark = self.base / "ran"
                log = f".imce-evidence/CTX-CORE/pin-{abs(hash(line))}.log"
                self.assertEqual(self.run_remote(f"touch {mark}", log=log, env={
                    **self.env, "IMCE_REMOTE_PATH": str(other)}), RUNNER_FAILURE)
                self.assertIn(word, self.output(log))
                self.assertFalse(mark.exists())
        empty = self.base / "empty"
        empty.mkdir()
        self.assertEqual(self.run_remote("true", log=self.LOG2, env={
            **self.env, "IMCE_REMOTE_PATH": str(empty)}), RUNNER_FAILURE)
        self.assertIn("pinned tool imce-fake-cc is missing", self.output(self.LOG2))

    def test_a_missing_or_malformed_pin_file_is_refused_before_anything_starts(self) -> None:
        for content in (None, "not json", '{"host": {}}', '{"host": {"cc": "fifteen"}}',
                        '{"host": {"a b": "1.2"}}', '{"device": {"nvcc": "12.9"}}'):
            with self.subTest(content=content):
                path = self.fx.root / remote.PINS
                if content is None:
                    path.unlink()
                else:
                    path.write_text(content)
                commit_all(self.fx.root, f"pins {content}")
                with self.assertRaises(StateError) as caught:
                    self.run_remote("true")
                self.assertIn(remote.PINS, str(caught.exception))
                self.assertEqual(self.ssh_calls(), "")

    def test_pins_are_read_at_the_commit_run_not_from_the_work_tree(self) -> None:
        (self.fx.root / remote.PINS).write_text('{"host": {"imce-fake-cc": "9.9.9"}}')
        self.assertEqual(self.run_remote("true"), 0)  # HEAD pins 15.2.0; untested change


class Device(RemoteCase):
    """--device: wrapper, idle GPU, device pins."""

    def setUp(self) -> None:
        super().setUp()
        wrapper = self.base / "gpuwrap"
        write(wrapper.parent, wrapper.name, '#!/bin/sh\necho "$*" >> "$FAKE_WRAP_LOG"\n'
                                            'IMCE_IN_WRAPPER=1 exec "$@"\n')
        wrapper.chmod(0o755)
        self.wraplog = self.base / "wrap.log"
        self.gpus("0, 100, 30000\n1, 0, 3\n2, 0, 2")
        self.denv = {**self.env, "IMCE_REMOTE_DEVICE_WRAPPER": str(wrapper)}
        patch = mock.patch.dict(os.environ, {"FAKE_WRAP_LOG": str(self.wraplog)})
        patch.start()
        self.addCleanup(patch.stop)

    def gpus(self, table: str) -> None:
        write(self.pintools, "nvidia-smi",
              '#!/bin/sh\ncase "$*" in *utilization*) printf "' + table.replace("\n", "\\n")
              + '\\n" ;; *) echo "$CUDA_VISIBLE_DEVICES-ish, Fake GPU, 550.67" ;; esac\n')
        (self.pintools / "nvidia-smi").chmod(0o755)

    def test_runs_in_the_wrapper_on_the_first_idle_gpu(self) -> None:
        self.assertEqual(self.run_remote('echo "in=$IMCE_IN_WRAPPER gpu=$CUDA_VISIBLE_DEVICES"',
                                         env=self.denv, device=True), 0)
        header, _, out = self.output().partition("== command output")
        self.assertIn("in=1 gpu=1", out)
        self.assertIn("device: GPU 1:", header)
        self.assertIn("pinned: imce-fake-nvcc 12.9.86", header)
        self.assertIn("pinned: imce-fake-cc 15.2.0", header)
        self.assertIn("imce-fake-nvcc --version", self.wraplog.read_text())  # probed inside
        self.assertNotIn(str(self.base / "gpuwrap"), self.output())  # wrapper path not logged

    def test_a_named_gpu_is_used(self) -> None:
        self.assertEqual(self.run_remote('echo "gpu=$CUDA_VISIBLE_DEVICES"', device=True,
                                         env={**self.denv, "IMCE_REMOTE_GPU": "2"}), 0)
        self.assertIn("gpu=2", self.output())

    def test_no_idle_gpu_is_a_runner_failure(self) -> None:
        self.gpus("0, 100, 30000\n1, 0, 900")  # 1 holds memory above the default 512 MiB
        mark = self.base / "ran"
        self.assertEqual(self.run_remote(f"touch {mark}", env=self.denv, device=True),
                         RUNNER_FAILURE)
        self.assertIn("no idle GPU", self.output())
        self.assertFalse(mark.exists())

    def test_device_pins_are_checked(self) -> None:
        self.tool("imce-fake-nvcc", "Cuda compilation tools, release 13.3, V13.3.73")
        self.assertEqual(self.run_remote("true", env=self.denv, device=True), RUNNER_FAILURE)
        self.assertIn("imce-fake-nvcc on the host is not the pinned version 12.9.86",
                      self.output())

    def test_without_a_wrapper_setting_the_run_is_refused(self) -> None:
        with self.assertRaises(StateError) as caught:
            self.run_remote("true", device=True)
        self.assertIn("IMCE_REMOTE_DEVICE_WRAPPER", str(caught.exception))
        self.assertEqual(self.ssh_calls(), "")
        for key, value in (("IMCE_REMOTE_DEVICE_WRAPPER", "rel/wrap"),
                           ("IMCE_REMOTE_GPU", "x"), ("IMCE_REMOTE_GPU_FREE_MIB", "-1")):
            with self.subTest(key=key), self.assertRaises(StateError) as caught:
                self.run_remote("true", device=True, env={**self.denv, key: value})
            self.assertIn(key, str(caught.exception))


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
