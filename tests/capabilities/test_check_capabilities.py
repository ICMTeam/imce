# SPDX-License-Identifier: Apache-2.0
"""Mutants of a small fixture that check_capabilities.py must refuse.

Each case alters one fact of a fixture that passes and expects the
failure message that names it. The expected outcomes are written from the
rules in the checker's docstring, not from its output.
"""

from __future__ import annotations

import copy
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import yaml

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_capabilities as cc  # noqa: E402

PLAN = """# Plan

### 3.3 Capability scope

Text.

| Gate | Layer | Capabilities |
|---|---|---|
| M0 | Foundation | Types and status; BLAS 1 to 3 with cuBLAS; status checks; release notes |
| M1 | Kernels I | 1D meshes, then geometry |

Rules.

## 4. Gates

| M0 | x | y |
"""

CONTEXTS = {
    "CTX-CORE": {"modules": ["foundation.core"], "outputs": ["foundation/core"]},
    "CTX-BLAS": {"modules": ["foundation.linalg"], "outputs": ["foundation/linalg/blas"],
                 "acceptance": "Levels 2 and 3 on host and through cuBLAS."},
    "CTX-LINALG": {"modules": ["foundation.linalg"], "outputs": ["foundation/linalg"]},
    "CTX-MESH": {"modules": ["kernels.mesh"], "outputs": ["kernels/mesh"]},
    "CTX-GEO": {"modules": ["kernels.mesh"], "outputs": ["kernels/mesh/geometry"],
                "acceptance": "Queries on host threads through OpenMP."},
    "CTX-DOC": {"modules": [], "outputs": ["docs/doc"]},
    "CTX-NOTES": {"modules": [], "outputs": ["docs/notes.md", "research/interfaces/notes.json"]},
}
STATUS = {"CTX-CORE": "glued", "CTX-LINALG": "glued", "CTX-MESH": "glued"}

ENTRIES = [
    {"id": "foundation.core", "gate": "M0", "item": "Types and status", "tier": "library",
     "dimensions": [], "scalars": ["double", "integer"], "backends": ["cpu"], "owner": "CTX-CORE",
     "tests": ["foundation/core/tests"]},
    {"id": "foundation.blas", "gate": "M0", "item": "BLAS 1 to 3 with cuBLAS", "tier": "library",
     "dimensions": [], "scalars": ["double", "float"], "backends": ["cpu", "cuda"],
     "providers": ["cublas"], "owner": "CTX-BLAS", "tests": ["foundation/linalg/blas"]},
    {"id": "foundation.blas1", "gate": "M0", "item": "BLAS 1", "tier": "library",
     "dimensions": [], "scalars": ["double"], "backends": ["cpu"], "owner": "CTX-LINALG",
     "tests": ["foundation/linalg/tests/blas1_test.cc"]},
    {"id": "foundation.status", "gate": "M0", "item": "status checks", "tier": "library",
     "dimensions": [], "scalars": [], "backends": ["cpu"], "owner": "CTX-LINALG",
     "tests": ["foundation/linalg/tests/status_test.cc"]},
    {"id": "kernels.mesh", "gate": "M1", "item": "1D meshes", "tier": "library",
     "dimensions": [1], "scalars": ["double"], "backends": ["cpu"], "owner": "CTX-MESH",
     "tests": ["kernels/mesh/tests"]},
    {"id": "kernels.geometry", "gate": "M1", "item": "geometry", "tier": "library",
     "dimensions": [1, 2, 3], "scalars": ["double"], "backends": ["cpu", "openmp"],
     "owner": "CTX-GEO", "tests": ["kernels/mesh/geometry"]},
    {"id": "release.notes", "gate": "M0", "item": "release notes", "tier": "engine",
     "dimensions": [], "scalars": [], "backends": ["cpu"], "owner": "CTX-NOTES", "tests": []},
]

FILES = [
    "foundation/core/tests/core_test.cc",
    "foundation/linalg/tests/blas1_test.cc",
    "foundation/linalg/tests/status_test.cc",
    "foundation/linalg/tests/support.h",
    "kernels/mesh/tests/mesh_test.cc",
    "kernels/mesh/tests/fixtures/data_test.cc",
    "kernels/mesh/geometry/geometry.cc",
    "docs/doc/doc.md",
]


class Fixture:
    def __init__(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.plan = PLAN
        self.contexts = copy.deepcopy(CONTEXTS)
        self.status = dict(STATUS)
        self.entries = copy.deepcopy(ENTRIES)
        self.files = list(FILES)

    def run(self) -> list[str]:
        (self.root / "docs").mkdir(exist_ok=True)
        (self.root / "docs/PLAN.md").write_text(self.plan, encoding="utf-8")
        for d in ("research/contexts", "research/lifecycle"):
            (self.root / d).mkdir(parents=True, exist_ok=True)
            for f in (self.root / d).glob("*.yaml"):
                f.unlink()
        for cid, c in self.contexts.items():
            data = {"kind": "Context", "id": cid, "modules": c["modules"],
                    "outputs": {"paths": c["outputs"]},
                    "acceptance": [{"id": "A1", "text": c.get("acceptance", "Text.")}]}
            (self.root / f"research/contexts/{cid}.yaml").write_text(yaml.safe_dump(data))
        for cid, st in self.status.items():
            (self.root / f"research/lifecycle/{cid}.yaml").write_text(
                yaml.safe_dump({"status": st, "implementer": "claude"}))
        (self.root / "docs/capabilities.yaml").write_text(yaml.safe_dump(
            {"plan": cc.PLAN_ANCHOR, "capabilities": self.entries}, sort_keys=False))
        failures, _ = cc.check(self.root, self.files)
        return failures


class CapabilityCheckTests(unittest.TestCase):
    def setUp(self) -> None:
        self.fx = Fixture()
        self.addCleanup(self.fx.tmp.cleanup)

    def assertFails(self, needle: str) -> None:
        failures = self.fx.run()
        self.assertTrue(any(needle in f for f in failures), f"{needle!r} not in {failures}")

    def entry(self, cid: str) -> dict:
        return next(e for e in self.fx.entries if e["id"] == cid)

    def test_fixture_passes(self) -> None:
        self.assertEqual(self.fx.run(), [])

    def test_plan_section_is_read_only_up_to_the_next_heading(self) -> None:
        # The "| M0 | x | y |" row under section 4 is not part of 3.3.
        self.assertEqual(cc.plan_rows(PLAN)["M0"],
                         "Types and status; BLAS 1 to 3 with cuBLAS; status checks; release notes")

    def test_unlisted_plan_capability(self) -> None:
        self.fx.entries = [e for e in self.fx.entries if e["id"] != "kernels.geometry"]
        self.fx.contexts["CTX-GEO"]["modules"] = []
        self.assertFails("PLAN M1: 'geometry'")

    def test_connectives_need_no_entry_but_words_do(self) -> None:
        self.entry("foundation.core")["item"] = "Types"
        self.assertFails("PLAN M0: 'status'")

    def test_item_must_be_verbatim(self) -> None:
        self.entry("kernels.mesh")["item"] = "1D Meshes"
        self.assertFails("capability kernels.mesh: item is not verbatim")

    def test_item_of_another_gate(self) -> None:
        self.entry("kernels.mesh")["gate"] = "M0"
        self.assertFails("capability kernels.mesh: item is not verbatim text of the M0 row")

    def test_unknown_gate(self) -> None:
        self.entry("kernels.mesh")["gate"] = "M9"
        self.assertFails("gate M9 is not a row")

    def test_tier(self) -> None:
        self.entry("kernels.mesh")["tier"] = "kernel"
        self.assertFails("capability kernels.mesh: tier")

    def test_dimensions(self) -> None:
        for bad in ([4], [2, 1], [1, 1], ["1"], "1"):
            with self.subTest(bad=bad):
                self.entry("kernels.mesh")["dimensions"] = bad
                self.assertFails("capability kernels.mesh: dimensions")

    def test_scalars(self) -> None:
        for bad in (["real"], ["float", "double"], "double"):
            with self.subTest(bad=bad):
                self.entry("kernels.mesh")["scalars"] = bad
                self.assertFails("capability kernels.mesh: scalars")

    def test_backends_need_cpu(self) -> None:
        for bad in (["cuda"], ["cuda", "cpu"], ["cpu", "hip"], []):
            with self.subTest(bad=bad):
                self.entry("kernels.mesh")["backends"] = bad
                self.assertFails("capability kernels.mesh: backends")

    def test_providers(self) -> None:
        self.entry("foundation.blas")["providers"] = ["mkl"]
        self.assertFails("capability foundation.blas: providers")
        self.entry("foundation.blas")["providers"] = ["cublas"]
        self.entry("foundation.blas")["backends"] = ["cpu"]
        self.assertFails("capability foundation.blas: a device provider needs the cuda backend")

    def test_unknown_owner(self) -> None:
        self.entry("kernels.mesh")["owner"] = "CTX-NONE"
        self.assertFails("owner CTX-NONE is not a context")

    def test_duplicate_id_and_keys(self) -> None:
        self.entry("kernels.geometry")["id"] = "kernels.mesh"
        self.assertFails("capability kernels.mesh: duplicate id")
        self.fx.entries = copy.deepcopy(ENTRIES)
        self.entry("kernels.mesh")["notes"] = ["x"]
        self.assertFails("capability kernels.mesh: keys")
        self.fx.entries = copy.deepcopy(ENTRIES)
        del self.entry("kernels.mesh")["owner"]
        self.assertFails("capability kernels.mesh: keys")

    def test_module_builder_without_capability(self) -> None:
        self.fx.entries = [e for e in self.fx.entries if e["owner"] != "CTX-LINALG"]
        self.assertFails("CTX-LINALG: builds foundation.linalg but owns no capability")

    def test_implemented_but_unlisted(self) -> None:
        self.fx.files.append("docs/doc/test_doc.py")  # a test source of CTX-DOC
        self.assertFails("docs/doc/test_doc.py: test of CTX-DOC in no tests path")

    def test_test_outside_every_tests_path_of_its_owner(self) -> None:
        # CTX-LINALG owns entries, but this source lies in none of their paths.
        self.fx.files.append("foundation/linalg/tests/solve_test.cc")
        self.assertFails("foundation/linalg/tests/solve_test.cc: test of CTX-LINALG in no tests path")

    def test_test_file_outside_outputs(self) -> None:
        self.fx.files.append("tools/tests/x_test.py")
        self.assertFails("tools/tests/x_test.py: test source outside every context's outputs")

    def test_glued_owner_without_test(self) -> None:
        self.fx.files.remove("kernels/mesh/tests/mesh_test.cc")
        # kernels/mesh/tests still exists (its fixture), but holds no test source.
        self.assertFails("capability kernels.mesh: CTX-MESH is glued but no test source")

    def test_a_listed_test_file_must_stay(self) -> None:
        # Review 9, finding 1: removing a capability's own test fails even when
        # another test source of the owner remains.
        self.fx.files.remove("foundation/linalg/tests/status_test.cc")
        self.fx.files.append("foundation/linalg/tests/other_test.cc")
        self.entry("foundation.blas1")["tests"].append("foundation/linalg/tests/other_test.cc")
        self.assertFails("capability foundation.status: CTX-LINALG is glued but its tests path "
                         "foundation/linalg/tests/status_test.cc does not exist")

    def test_a_listed_file_must_be_a_test_source(self) -> None:
        self.entry("foundation.blas1")["tests"].append("foundation/linalg/tests/support.h")
        self.assertFails("capability foundation.blas1: tests file "
                         "foundation/linalg/tests/support.h is not a test source")

    def test_cuda_backend_follows_the_acceptance(self) -> None:
        # Review 9, finding 3: a device requirement in the acceptance needs cuda.
        self.entry("foundation.blas")["backends"] = ["cpu"]
        self.entry("foundation.blas")["providers"] = []
        self.assertFails("capability foundation.blas: backend cuda must be listed exactly when")
        self.fx.entries = copy.deepcopy(ENTRIES)
        self.entry("kernels.mesh")["backends"] = ["cpu", "cuda"]
        self.assertFails("capability kernels.mesh: backend cuda must be listed exactly when")
        # Krylov's acceptance: "Device-resident PCG" (case-insensitive match).
        self.assertTrue(cc.DEVICE.search("Device-resident PCG"))

    def test_openmp_backend_follows_the_acceptance(self) -> None:
        self.entry("kernels.geometry")["backends"] = ["cpu"]
        self.assertFails("capability kernels.geometry: backend openmp must be listed exactly when")
        self.fx.entries = copy.deepcopy(ENTRIES)
        self.entry("kernels.mesh")["backends"] = ["cpu", "openmp"]
        self.assertFails("capability kernels.mesh: backend openmp must be listed exactly when")

    def test_each_capability_of_an_owner_needs_its_own_test(self) -> None:
        # Review finding F1: another capability's test does not count.
        self.fx.files.remove("foundation/linalg/tests/status_test.cc")
        self.assertFails("capability foundation.status: CTX-LINALG is glued but no test source")

    def test_a_header_is_not_a_test(self) -> None:
        self.fx.files.remove("foundation/linalg/tests/blas1_test.cc")
        self.entry("foundation.blas1")["tests"] = ["foundation/linalg/tests/support.h"]
        self.assertFails("capability foundation.blas1: CTX-LINALG is glued but no test source")

    def test_cmake_lists_counts_only_when_it_registers_tests(self) -> None:
        self.fx.files.remove("kernels/mesh/tests/mesh_test.cc")
        self.fx.files.append("kernels/mesh/tests/CMakeLists.txt")
        cm = self.fx.root / "kernels/mesh/tests/CMakeLists.txt"
        cm.parent.mkdir(parents=True)
        for text in ("add_subdirectory(x)\n", "# add_test(NAME m COMMAND m)\n",
                     "my_add_test(NAME m)\n", "set(x add_test)\n",
                     # Review 17: an escaped quote opens no quoted argument.
                     'set(x \\")\n# add_test(NAME m COMMAND m)\n',
                     # A name in a string or in another command's arguments.
                     'set(x "\nadd_test(NAME m COMMAND m)\n")\n',
                     "foo(\nadd_test(NAME m COMMAND m)\n)\n"):
            with self.subTest(text=text):
                cm.write_text(text)
                self.assertFails("capability kernels.mesh: CTX-MESH is glued but no test source")
        # Constructs outside the subset the check reads are refused, whatever follows
        # (reviews 13, 17 and 18).
        refused = {
            "#[[\nadd_test(NAME m COMMAND m)\n]]\n": "a bracket comment",
            "# Example of the opener #[[\n#[=[\n]]\nadd_test(NAME m COMMAND m)\n]=]\n":
                "a bracket comment",
            "set(x [[\nadd_test(NAME m COMMAND m)\n]])\n": "a bracket argument",
            "set(x a[[)\nadd_test(NAME m COMMAND m)\n": "a bracket argument",
            "set(x a$(v)[[)\n#[=[\n]])\nadd_test(NAME m COMMAND m)\n]=]\n":
                "a make-style reference",
            "set(x a\u00a0b)\nadd_test(NAME m COMMAND m)\n": "character U+00A0",
            "# ignored\radd_test(NAME m COMMAND m)\n": "a carriage return not followed",
            'set(x "y)\nadd_test(NAME m COMMAND m)\n': "an unterminated quoted argument",
            "add_test(NAME m COMMAND m\n": "an unterminated invocation of add_test",
            "x add_test(NAME m COMMAND m)\n": "'x' at the top level",
        }
        for text, why in refused.items():
            with self.subTest(text=text):
                cm.write_bytes(text.encode("utf-8"))
                self.assertFails(f"kernels/mesh/tests/CMakeLists.txt: {why}")
        for text in ("  add_test(NAME m COMMAND m)  # registered\n",
                     "# see #[[ above\nadd_test(NAME m COMMAND m)\n",
                     'set(x "#[[ $(v)")\nadd_test(NAME m COMMAND m)\n',
                     # Review 17: an escaped '#' opens no comment.
                     "set(x \\#)\nadd_test(NAME m COMMAND m)\n",
                     "if(X)\r\n  ADD_TEST (NAME m COMMAND m)\r\nendif()\r\n"):
            with self.subTest(text=text):
                cm.write_bytes(text.encode("utf-8"))
                self.assertEqual(self.fx.run(), [])

    def test_git_inventory_omits_unstaged_deletions(self) -> None:
        # Review 13, finding 1: an indexed file deleted from the working tree,
        # the deletion not staged, is absent.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            git = ["git", "-C", tmp, "-c", "user.name=t", "-c", "user.email=t@t"]
            subprocess.run(git + ["init", "-q"], check=True)
            (root / "a").mkdir()
            for name in ("a/kept_test.cc", "a/gone_test.cc"):
                (root / name).write_text("x\n")
            subprocess.run(git + ["add", "-A"], check=True)
            subprocess.run(git + ["commit", "-qm", "x"], check=True)
            (root / "a/gone_test.cc").unlink()
            (root / "a/new_test.cc").write_text("x\n")
            self.assertEqual(cc.list_files(root, None), ["a/kept_test.cc", "a/new_test.cc"])

    def test_tests_path_must_be_the_owners(self) -> None:
        self.entry("kernels.mesh")["tests"] = ["foundation/core/tests"]
        self.assertFails("capability kernels.mesh: tests path foundation/core/tests is not in CTX-MESH")
        # Inside the owner's output but inside a later node's nested output.
        self.entry("kernels.mesh")["tests"] = ["kernels/mesh/geometry/tests"]
        self.assertFails("tests path kernels/mesh/geometry/tests is not in CTX-MESH's own outputs")

    def test_tests_paths_must_be_canonical(self) -> None:
        self.entry("kernels.mesh")["tests"] = ["kernels/mesh/tests/"]
        self.assertFails("capability kernels.mesh: tests must be distinct canonical")

    def test_tests_of_one_owner_must_not_overlap(self) -> None:
        self.entry("foundation.status")["tests"] = ["foundation/linalg/tests"]
        self.assertFails("tests paths foundation/linalg/tests/blas1_test.cc and foundation/linalg/tests overlap")

    def test_empty_tests_only_for_document_owners(self) -> None:
        self.assertEqual(self.entry("release.notes")["tests"], [])
        self.assertEqual(self.fx.run(), [])
        self.entry("kernels.geometry")["tests"] = []
        self.assertFails("capability kernels.geometry: tests is empty although CTX-GEO's outputs")

    def test_a_word_must_lie_in_one_item(self) -> None:
        # Review finding F4: "BLAS" split across two items is not covered.
        self.entry("foundation.blas")["item"] = "BL"
        self.entry("foundation.blas1")["item"] = "AS 1 to 3 with cuBLAS"
        self.assertFails("PLAN M0: 'BLAS'")

    def test_planned_owner_needs_no_test_yet(self) -> None:
        self.assertNotIn("CTX-GEO", self.fx.status)
        self.assertEqual(self.fx.run(), [])
        self.fx.status["CTX-GEO"] = "glued"
        self.assertFails("capability kernels.geometry: CTX-GEO is glued but no test source")
        self.fx.files.append("kernels/mesh/geometry/tests/geometry_test.cc")
        self.assertEqual(self.fx.run(), [])

    def test_fixture_data_is_not_a_test(self) -> None:
        self.fx.files.remove("kernels/mesh/tests/mesh_test.cc")
        self.assertIn("kernels/mesh/tests/fixtures/data_test.cc", self.fx.files)
        self.assertFails("capability kernels.mesh: CTX-MESH is glued but no test source")

    def test_deepest_output_owns_a_test(self) -> None:
        # A test under foundation/linalg/blas belongs to CTX-BLAS, not CTX-LINALG,
        # even if a CTX-LINALG entry names a path around it.
        self.fx.files.remove("foundation/linalg/tests/blas1_test.cc")
        self.fx.files.append("foundation/linalg/blas/tests/blas_test.cc")
        self.entry("foundation.blas1")["tests"] = ["foundation/linalg/tests/blas1_test.cc",
                                                    "foundation/linalg/blas/tests"]
        self.assertFails("tests path foundation/linalg/blas/tests is not in CTX-LINALG's own outputs")
        self.entry("foundation.blas1")["tests"] = ["foundation/linalg/tests/blas1_test.cc"]
        self.assertFails("capability foundation.blas1: CTX-LINALG is glued but no test source")

    def test_test_file_names(self) -> None:
        for name, expected in (("a/test_x.py", True), ("a/x_test.py", True), ("a/x_test.cc", True),
                               ("a/x_test.cu", True), ("a/x.test.ts", True), ("a/tests/x.h", False),
                               ("a/x.py", False), ("a/testing.cc", False),
                               ("a/tests/fixtures/x.py", False), ("a/fixtures/test_x.py", False)):
            with self.subTest(name=name):
                self.assertEqual(cc.is_test_source(self.fx.root, name), expected)


if __name__ == "__main__":
    unittest.main()
