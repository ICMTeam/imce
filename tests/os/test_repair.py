# SPDX-License-Identifier: Apache-2.0
"""Tests of the process repair of 23 December 2026 (P1 to P12 of
research/history/2026-12-23-lead-decision.md).

Each test fails without the item it is named after. Expected outcomes follow
from the lead's instruction and docs/OS.md, not from the code.
"""

from __future__ import annotations

import glob
import json
import subprocess
import sys
import time
import unittest
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from imce_os import model, ops  # noqa: E402
from test_imce_os import Fixture, write  # noqa: E402


class P8FastBookkeeping(unittest.TestCase):
    """`status` and `validate` finish in under 60 seconds on this repository,
    with hashes equal to the uncached ones."""

    def test_status_and_validate_under_a_minute_on_the_repository(self) -> None:
        for args in (["validate"], ["status"], ["next", "--json"]):
            started = time.monotonic()
            done = subprocess.run([sys.executable, str(ROOT / "tools" / "imce-os"), "--root",
                                   str(ROOT), *args], capture_output=True, timeout=60)
            seconds = time.monotonic() - started
            # validate may fail on a branch in progress; the time is the point.
            self.assertIn(done.returncode, (0, 1), done.stderr.decode()[-500:])
            self.assertLess(seconds, 60, f"{args} took {seconds:.0f} s")

    def test_cached_hashes_equal_fresh_hashes(self) -> None:
        fx = Fixture()
        try:
            subprocess.run(["git", "init", "-q", str(fx.root)], check=True)
            write(fx.root, "core/a.txt", "a\n")
            write(fx.root, "core/sub/b.txt", "b\n")
            write(fx.root, "time/c.txt", "c\n")
            (fx.root / "core" / "link").symlink_to("sub")
            paths = [".", "core", "core/sub", "core/link", "time", "core/a.txt", "missing"]
            fresh = {(p, raw): model.hash_path(fx.root, p, ["core/sub"] if raw else [], raw=raw)
                     for p in paths for raw in (False, True)}
            with model.run_cache():
                cached = {(p, raw): model.hash_path(fx.root, p, ["core/sub"] if raw else [],
                                                    raw=raw)
                          for p in paths for raw in (False, True)}
                again = {k: model.hash_path(fx.root, k[0], ["core/sub"] if k[1] else [],
                                            raw=k[1]) for k in cached}
            self.assertEqual(cached, fresh)
            self.assertEqual(again, fresh)
        finally:
            fx.tmp.cleanup()

    def test_writes_inside_a_run_invalidate_the_cache(self) -> None:
        fx = Fixture()
        try:
            write(fx.root, "core/a.txt", "a\n")
            with model.run_cache():
                before = model.hash_path(fx.root, "core")
                write(fx.root, "core/a.txt", "changed\n")
                self.assertEqual(model.hash_path(fx.root, "core"), before)  # memoised
                ops._dump(fx.root / "research" / "lifecycle" / "CTX-CORE.yaml",
                          {"status": "planned"})
                self.assertNotEqual(model.hash_path(fx.root, "core"), before)
        finally:
            fx.tmp.cleanup()

    def test_c_loader_reads_the_research_files_like_the_python_loader(self) -> None:
        for name in sorted(glob.glob(str(ROOT / "research" / "**" / "*.yaml"),
                                     recursive=True)):
            text = Path(name).read_text(encoding="utf-8")
            self.assertEqual(model.safe_load(text), yaml.safe_load(text), name)


if __name__ == "__main__":
    unittest.main()
