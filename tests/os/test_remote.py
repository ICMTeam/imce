# SPDX-License-Identifier: Apache-2.0
"""Tests of the remote test runner (lead decision of 2026-12-27: recorded
test runs execute on the remote test host through the runner).

The host is replaced by a fake ``ssh`` that runs the remote command in a
local shell, so a temporary directory plays the remote root. Expected
outcomes follow from the decision: the runner refuses a tree that differs
from HEAD for the tested paths, runs exactly HEAD in a clean work tree
(build trees and the dependency cache kept), streams the output into a new
ignored log, returns the command's own exit status, and the record keeps
the command as given, so it compares with records taken without the runner.
"""

from __future__ import annotations

import io
import os
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools" / "imce-os"
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from imce_os import ops, remote  # noqa: E402
from imce_os.model import StateError  # noqa: E402
from test_imce_os import FixtureCase, write  # noqa: E402
from test_repair import commit_all, git  # noqa: E402

FAKE_SSH = """#!/bin/sh
# Fake ssh: skip options, take the destination, run the rest locally.
while [ $# -gt 0 ]; do
  case "$1" in
    -o|-p|-l|-i|-F) shift 2 ;;
    -*) shift ;;
    *) break ;;
  esac
done
echo "$1" >> "$FAKE_SSH_LOG"
shift
{drop}exec sh -c "$*"
"""


class RemoteCase(FixtureCase):
    LOG = ".imce-evidence/CTX-CORE/remote-1.log"

    def setUp(self) -> None:
        super().setUp()
        self.fx.proposed_claim()
        write(self.fx.root, "core/api.json", '{"precision": "double"}')
        commit_all(self.fx.root, "fixture")
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        base = Path(self.tmp.name)
        self.rroot = base / "remote-root"
        self.ssh = self.fake_ssh(base / "bin", drop="")
        self.env = {"IMCE_REMOTE_HOST": "testhost", "IMCE_REMOTE_ROOT": str(self.rroot),
                    "IMCE_REMOTE_SSH": str(self.ssh)}
        os.environ["FAKE_SSH_LOG"] = str(base / "ssh.log")
        self.addCleanup(os.environ.pop, "FAKE_SSH_LOG", None)

    def fake_ssh(self, folder: Path, drop: str) -> Path:
        folder.mkdir(parents=True, exist_ok=True)
        path = folder / "ssh"  # named ssh, so Git treats it as OpenSSH
        path.write_text(FAKE_SSH.replace("{drop}", drop))
        path.chmod(0o755)
        return path

    def run_remote(self, command: str, log: str | None = None, tested=("core",),
                   env: dict | None = None) -> int:
        with redirect_stdout(io.StringIO()):
            return remote.run(self.fx.root, command, log or self.LOG, list(tested),
                              env=env or self.env, echo=False)

    def output(self, log: str | None = None) -> str:
        return (self.fx.root / (log or self.LOG)).read_text()


class Settings(RemoteCase):
    def test_host_and_root_are_required_and_checked(self) -> None:
        for env, word in (({}, "IMCE_REMOTE_HOST"),
                          ({"IMCE_REMOTE_HOST": "testhost"}, "IMCE_REMOTE_ROOT"),
                          ({"IMCE_REMOTE_HOST": "-oProxyCommand=x",
                            "IMCE_REMOTE_ROOT": "/r"}, "IMCE_REMOTE_HOST"),
                          ({"IMCE_REMOTE_HOST": "h", "IMCE_REMOTE_ROOT": "rel/dir"},
                           "IMCE_REMOTE_ROOT"),
                          ({"IMCE_REMOTE_HOST": "h", "IMCE_REMOTE_ROOT": "/a b"},
                           "IMCE_REMOTE_ROOT"),
                          ({"IMCE_REMOTE_HOST": "h", "IMCE_REMOTE_ROOT": "/r",
                            "IMCE_REMOTE_JOBS": "x"}, "IMCE_REMOTE_JOBS")):
            with self.subTest(env=env), self.assertRaises(StateError) as caught:
                remote.settings(self.fx.root, env)
            self.assertIn(word, str(caught.exception))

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


class Clean(RemoteCase):
    def test_a_tested_path_that_differs_from_head_is_refused(self) -> None:
        for change in ("core/api.json", "core/new.txt"):  # modified, untracked
            with self.subTest(change=change):
                write(self.fx.root, change, '{"precision": "single"}')
                with self.assertRaises(StateError) as caught:
                    self.run_remote("true")
                self.assertIn("differs from HEAD", str(caught.exception))
                self.assertFalse((self.fx.root / self.LOG).exists())
                self.assertFalse(self.rroot.exists())
                git(self.fx.root, "checkout", "-q", "--", ".")
                git(self.fx.root, "clean", "-qfd", "core")

    def test_a_change_outside_the_tested_paths_is_not_refused_but_is_without_them(self) -> None:
        write(self.fx.root, "time/scratch.txt", "x")
        self.assertEqual(self.run_remote("true"), 0)
        with self.assertRaises(StateError):
            self.run_remote("true", log=".imce-evidence/CTX-CORE/remote-2.log", tested=())

    def test_the_log_is_a_new_ignored_file_under_the_raw_output_directory(self) -> None:
        for log in ("core/remote.log", "research/evidence/files/CTX-CORE/remote.log"):
            with self.subTest(log=log), self.assertRaises(StateError):
                self.run_remote("true", log=log)
        self.assertFalse(self.rroot.exists())  # refused before anything started
        self.assertEqual(self.run_remote("true"), 0)
        with self.assertRaises(StateError) as caught:
            self.run_remote("true")
        self.assertIn("never overwritten", str(caught.exception))


class Run(RemoteCase):
    def test_runs_exactly_head_and_returns_the_command_status(self) -> None:
        head = git(self.fx.root, "rev-parse", "HEAD").strip()
        self.assertEqual(self.run_remote("cat core/api.json; git rev-parse HEAD; echo Ran 3 tests"),
                         0)
        out = self.output()
        self.assertIn('{"precision": "double"}', out)
        self.assertIn(f"commit: {head}", out)
        self.assertIn("host: ", out)
        self.assertIn("command: cat core/api.json", out)
        self.assertEqual(out.count(head + "\n"), 2)  # header and the command's own output
        self.assertTrue(out.rstrip().endswith("== remote exit status 0"))
        self.assertEqual(self.run_remote("echo failing; exit 3",
                                         log=".imce-evidence/CTX-CORE/remote-2.log"), 3)
        self.assertIn("== remote exit status 3",
                      self.output(".imce-evidence/CTX-CORE/remote-2.log"))
        self.assertIn("testhost", (Path(self.tmp.name) / "ssh.log").read_text())

    def test_a_new_commit_is_checked_out_and_only_build_trees_and_cache_survive(self) -> None:
        self.assertEqual(self.run_remote(
            "mkdir -p build .imce && echo kept > build/b && echo kept > .imce/c && echo x > stray"),
            0)
        write(self.fx.root, "core/api.json", '{"precision": "single"}')
        commit_all(self.fx.root, "second")
        self.assertEqual(self.run_remote(
            "cat core/api.json build/b .imce/c && test ! -e stray",
            log=".imce-evidence/CTX-CORE/remote-2.log"), 0)
        out = self.output(".imce-evidence/CTX-CORE/remote-2.log")
        self.assertIn('{"precision": "single"}', out)
        self.assertEqual(out.count("kept"), 2)

    def test_dependency_archives_are_copied_and_the_remote_root_is_not_written(self) -> None:
        write(self.fx.root, ".imce/dependencies/lib-1.0.tar.gz", "archive")
        self.assertEqual(self.run_remote("cat .imce/dependencies/lib-1.0.tar.gz; pwd"), 0)
        out = self.output()
        self.assertIn("archive", out)
        self.assertIn("<remote>/work", out)
        self.assertNotIn(str(self.rroot), out)

    def test_path_and_parallelism_reach_the_command(self) -> None:
        tools = Path(self.tmp.name) / "hosttools"
        write(tools, "g++-99", "#!/bin/sh\necho 'g++-99 (fake) 99.1'\n")
        (tools / "g++-99").chmod(0o755)
        env = {**self.env, "IMCE_REMOTE_PATH": str(tools), "IMCE_REMOTE_JOBS": "7"}
        self.assertEqual(self.run_remote(
            'export CXX=g++-99 && echo "jobs $CMAKE_BUILD_PARALLEL_LEVEL $CTEST_PARALLEL_LEVEL"',
            env=env), 0)
        out = self.output()
        self.assertIn("jobs 7 7", out)
        self.assertIn("g++-99: g++-99 (fake) 99.1", out)  # a compiler the command names

    def test_a_runner_failure_is_not_a_command_result(self) -> None:
        broken = self.fake_ssh(Path(self.tmp.name) / "broken", drop="exit 3\n")
        self.assertEqual(self.run_remote("true", env={**self.env, "IMCE_REMOTE_SSH":
                                                     str(broken)}), remote.RUNNER_FAILURE)
        self.assertIn("setting up the remote root failed", self.output())
        # The output stops before the runner's last line: not a result either.
        cut = self.fake_ssh(Path(self.tmp.name) / "cut", drop="")
        cut.write_text(cut.read_text().replace(
            'exec sh -c "$*"',
            'case "$*" in *"remote exit status"*) sh -c "$*" | grep -v "remote exit status";'
            ' exit 0 ;; esac\nexec sh -c "$*"'))
        self.assertEqual(self.run_remote("true", log=".imce-evidence/CTX-CORE/remote-2.log",
                                         env={**self.env, "IMCE_REMOTE_SSH": str(cut)}),
                         remote.RUNNER_FAILURE)
        self.assertIn("did not report its exit status",
                      self.output(".imce-evidence/CTX-CORE/remote-2.log"))


class Record(RemoteCase):
    def test_the_record_keeps_the_command_as_given(self) -> None:
        command = "echo Ran 3 tests && echo OK"
        begin = ops.inputs_digest(self.fx.state(), ["core"])
        self.assertEqual(self.run_remote(command), 0)
        ops.add_evidence(self.fx.state(), "EVD-CORE-REMOTE", "test", "claude", "pass", command,
                         [self.LOG], ["core"], ["CLM-CORE"], config="gcc-15", begin=begin)
        evd = self.fx.state().evidence["EVD-CORE-REMOTE"]
        self.assertEqual((evd["command"], evd["config"]), (command, "gcc-15"))
        self.assertNotIn(str(self.rroot), evd["sources"][0]["excerpt"])

    def test_the_cli_exits_with_the_command_status(self) -> None:
        env = {**os.environ, **self.env}
        res = subprocess.run([sys.executable, str(TOOL), "--root", str(self.fx.root), "remote",
                              "run", "--quiet", "--tested", "core", "--log", self.LOG,
                              "--cmd", "exit 5"], env=env, capture_output=True, text=True)
        self.assertEqual(res.returncode, 5, res.stderr)


if __name__ == "__main__":
    unittest.main()
