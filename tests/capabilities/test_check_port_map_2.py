# SPDX-License-Identifier: Apache-2.0
"""Mutants of a small fixture that check_port_map_2.py must refuse.

The fixture builds three tiny Git repositories standing in for the
references, a references.lock pinning them, a port map deciding part of
them and a second port map deciding the rest. Each case alters one fact
and expects the failure that names it; the unaltered fixture passes.
"""

from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_port_map_2 as pm  # noqa: E402

REPOS = {
    "asc-cpp": ["LICENSE", "src/core/a.cc", "src/core/b.cc", "src/sparse/s.cc",
                "data/random/LICENSE.joe-kuo", "data/random/table", "docs/provenance/review.md"],
    "MdeCpp": ["README.md", "mesh/grid.h", "mesh/indexer.cc"],
    "MdeMat": ["LICENSE", "toolbox/x.m", "third_party/lib/LICENSE", "third_party/lib/src/f.m",
               "tools/basis-provenance.json"],
}

PORT_MAP = """# Port map

## 4. Port map

| Module | Decision | asc-cpp at `{a}` | MdeCpp at `{m}` | Notes |
|---|---|---|---|---|
| `foundation.core` | port | port: `src/core/a.cc` | rewrite: `mesh/grid.h` | `Note` |

## 5. Rules

## 6. Reference code outside the baseline modules

| Source | Paths |
|---|---|
| asc-cpp | `data/random` |
"""

PORT_MAP_2 = """# Second port map

## 2. Licence findings

| Source | Path | Material | Licence found | Finding for IMCE |
|---|---|---|---|---|
| asc-cpp | `data/random` | numbers | BSD | finding |
| asc-cpp | `docs/provenance` | records | Apache-2.0 | finding |
| MdeMat | `third_party/lib` | lib | MIT | finding |
| MdeMat | `tools/basis-provenance.json` | record | MIT | finding |

## 3. Port map

### asc-cpp at `{a}`

| Paths | Decision | Nodes | Notes |
|---|---|---|---|
| `LICENSE`, `src/core/b.cc`, `docs` | drop | none | x |
| `src/sparse` | rewrite | CTX-A, CTX-B | y |

### MdeCpp at `{m}`

| Paths | Decision | Nodes | Notes |
|---|---|---|---|
| `README.md` | drop | none | |
| `mesh/indexer.cc` | rewrite | CTX-A | |

### MdeMat at `{t}`

| Paths | Decision | Nodes | Notes |
|---|---|---|---|
| `LICENSE`, `toolbox`, `tools` | drop | none | |
| `third_party/lib` | rewrite | CTX-B | |

## 4. Check
"""


def run(*args: str, cwd: Path) -> str:
    return subprocess.run(args, cwd=cwd, capture_output=True, check=True, text=True).stdout


class Fixture:
    def __init__(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        base = Path(self.tmp.name)
        self.refs, self.root = base / "refs", base / "imce"
        self.commits: dict[str, str] = {}
        for name, files in REPOS.items():
            repo = self.refs / name
            repo.mkdir(parents=True)
            run("git", "init", "-q", cwd=repo)
            for f in files:
                (repo / f).parent.mkdir(parents=True, exist_ok=True)
                (repo / f).write_text(f + "\n")
            run("git", "add", "-A", cwd=repo)
            run("git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", "commit", "-qm",
                "fixture", cwd=repo)
            self.commits[name] = run("git", "rev-parse", "HEAD", cwd=repo).strip()
        (self.root / "docs").mkdir(parents=True)
        (self.root / "research/contexts").mkdir(parents=True)
        for c in ("CTX-A", "CTX-B"):
            (self.root / f"research/contexts/{c}.yaml").write_text(f"id: {c}\n")
        (self.root / "docs/references.lock").write_text(
            "# pins\n" + "".join(f"{n} https://example.invalid/{n}.git {c}\n"
                                 for n, c in self.commits.items()))
        self.port_map = PORT_MAP.format(a=self.commits["asc-cpp"], m=self.commits["MdeCpp"])
        self.map2 = PORT_MAP_2.format(a=self.commits["asc-cpp"], m=self.commits["MdeCpp"],
                                      t=self.commits["MdeMat"])

    def run(self) -> list[str]:
        (self.root / "docs/port-map.md").write_text(self.port_map)
        (self.root / "docs/port-map-2.md").write_text(self.map2)
        return pm.check(self.root, self.refs)


class PortMap2CheckTests(unittest.TestCase):
    def setUp(self) -> None:
        self.fx = Fixture()
        self.addCleanup(self.fx.tmp.cleanup)

    def assertFails(self, needle: str) -> None:
        failures = self.fx.run()
        self.assertTrue(any(needle in f for f in failures), f"{needle!r} not in {failures}")

    def edit(self, old: str, new: str) -> None:
        self.assertIn(old, self.fx.map2)
        self.fx.map2 = self.fx.map2.replace(old, new, 1)

    def test_fixture_passes(self) -> None:
        self.assertEqual(self.fx.run(), [])

    def test_undecided_file(self) -> None:
        self.edit("`LICENSE`, `src/core/b.cc`, `docs`", "`LICENSE`, `docs`")
        self.assertFails("asc-cpp: src/core/b.cc has no decision")

    def test_missing_path(self) -> None:
        self.edit("`README.md`", "`README.md`, `docs/x.md`")
        self.assertFails("MdeCpp: path docs/x.md does not exist")

    def test_non_canonical_path(self) -> None:
        self.edit("`src/sparse`", "`src/sparse/`")
        self.assertFails("path 'src/sparse/' is not canonical")
        self.fx.map2 = self.fx.map2.replace("`src/sparse/`", "`src/./sparse`")
        self.assertFails("path 'src/./sparse' is not canonical")

    def test_overlap_with_port_map(self) -> None:
        self.edit("`LICENSE`, `src/core/b.cc`", "`LICENSE`, `src/core`")
        self.assertFails("asc-cpp: src/core overlaps src/core/a.cc, decided in docs/port-map.md")

    def test_overlap_with_section_6(self) -> None:
        self.edit("`LICENSE`, `src/core/b.cc`", "`LICENSE`, `src/core/b.cc`, `data/random/table`")
        self.assertFails("overlaps data/random, decided in docs/port-map.md")

    def test_overlap_within_page(self) -> None:
        self.edit("`LICENSE`, `toolbox`", "`LICENSE`, `toolbox`, `toolbox/x.m`")
        self.assertFails("MdeMat: toolbox and toolbox/x.m overlap in this page")

    def test_decision(self) -> None:
        self.edit("| `README.md` | drop |", "| `README.md` | port |")
        self.assertFails("decision 'port' is not rewrite or drop")

    def test_nodes(self) -> None:
        self.edit("| rewrite | CTX-A, CTX-B |", "| rewrite | CTX-A, CTX-NONE |")
        self.assertFails("CTX-NONE is not a context")
        self.fx.map2 = self.fx.map2.replace("| rewrite | CTX-A, CTX-NONE |", "| rewrite | none |")
        self.assertFails("a rewrite row names contexts")
        self.fx.map2 = self.fx.map2.replace("| rewrite | none |", "| rewrite | CTX-A, CTX-B |")
        self.edit("| `README.md` | drop | none |", "| `README.md` | drop | CTX-A |")
        self.assertFails("a drop row names none")

    def test_wrong_commit(self) -> None:
        self.edit(f"### MdeMat at `{self.fx.commits['MdeMat']}`", f"### MdeMat at `{'0' * 40}`")
        self.assertFails("MdeMat: heading names")

    def test_missing_table(self) -> None:
        start = self.fx.map2.index("### MdeMat")
        self.fx.map2 = self.fx.map2[:start] + "## 4. Check\n"
        self.assertFails("section 3: tables")

    def test_licence_file_without_finding(self) -> None:
        self.edit("| MdeMat | `third_party/lib` | lib | MIT | finding |\n", "")
        self.assertFails("MdeMat: third_party/lib/LICENSE lies in no licence finding")

    def test_provenance_record_without_finding(self) -> None:
        # Review finding F5: provenance records other than provenance.json.
        self.edit("| asc-cpp | `docs/provenance` | records | Apache-2.0 | finding |\n", "")
        self.assertFails("asc-cpp: docs/provenance/review.md lies in no licence finding")
        self.fx.map2 = self.fx.map2.replace("| MdeMat | `third_party/lib` |",
                                            "| asc-cpp | `docs/provenance` | records | A | f |\n"
                                            "| MdeMat | `third_party/lib` |")
        self.edit("| MdeMat | `tools/basis-provenance.json` | record | MIT | finding |\n", "")
        self.assertFails("MdeMat: tools/basis-provenance.json lies in no licence finding")

    def test_needs_finding(self) -> None:
        for path, expected in (("LICENSE", False), ("a/LICENSE", True), ("a/NOTICE.md", True),
                               ("provenance.json", True), ("a/basis-provenance.json", True),
                               ("a/provenance/x.md", True), ("a/x.md", False)):
            with self.subTest(path=path):
                self.assertEqual(pm.needs_finding(path), expected)

    def test_finding_path_must_exist(self) -> None:
        self.edit("| MdeMat | `third_party/lib` |", "| MdeMat | `third_party/gone` |")
        self.assertFails("MdeMat: licence finding path 'third_party/gone' missing")

    def test_root_licence_needs_no_finding(self) -> None:
        # LICENSE at a reference's root is the reference's own licence (NOTICE).
        self.assertFalse(any("lies in no licence finding" in f and f.endswith(" LICENSE ")
                             for f in self.fx.run()))
        self.assertEqual(self.fx.run(), [])


if __name__ == "__main__":
    unittest.main()
