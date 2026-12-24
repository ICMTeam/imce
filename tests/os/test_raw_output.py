# SPDX-License-Identifier: Apache-2.0
"""Raw run output leaves the repository; one numeric domain for new nodes.

Acceptance tests for the CTX-OS repair carrying out the lead decision of
2026-12-24 (third, in research/runs/CTX-OS.jsonl). Expectations come from
that decision and docs/OS.md, not from the code:

1. A record of a non-review result keeps the command, configuration,
   verdict, commit and tested digests, and for the output its SHA-256, its
   size and a short excerpt (the lines that state the result, at most
   about 20). The output itself lies in an untracked, Git-ignored directory
   and may be deleted at any time: validate, glue, status, next and the
   gates do not need it. Review reports stay tracked. Records made before
   the decision stay valid by their recorded digest without the file.
2. The numeric domain rule is in docs/OS.md and in every brief, without
   changing the binding rules CTX-OS exports (glued nodes are not
   reopened for it).
"""

from __future__ import annotations

import datetime as dt
import hashlib
import json
import shutil
import subprocess
import sys
import unittest
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from imce_os import model, ops  # noqa: E402
from imce_os.model import StateError, validate  # noqa: E402
from test_imce_os import FixtureCase, write  # noqa: E402


def edit_yaml(path: Path, change) -> None:
    data = yaml.safe_load(path.read_text())
    change(data)
    path.write_text(yaml.safe_dump(data, sort_keys=False))


class RecordKeepsDigestSizeAndExcerpt(FixtureCase):
    def record(self, text: bytes, evd_id: str = "EVD-CORE-RAW") -> dict:
        write(self.fx.root, "core/api.json", "{}")
        self.fx.proposed_claim()
        path = self.fx.root / ".imce-evidence/CTX-CORE/out.log"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(text)
        ops.add_evidence(self.fx.state(), evd_id, "test", "claude", "fail", "ctest",
                         [".imce-evidence/CTX-CORE/out.log"], ["core"], ["CLM-CORE"])
        return self.fx.state().evidence[evd_id]["sources"][0]

    def test_digest_size_and_the_result_lines(self) -> None:
        lines = [f"building step {i}" for i in range(60)]
        lines[10] = f"\x1b[32m{self.fx.root.resolve()}/core/a.cc:3: warning\x1b[0m"
        lines += ["test_a ... ok", "Ran 12 tests in 0.5s", "", "FAILED (failures=1)",
                  "x" * 500 + " passed"]
        raw = ("\n".join(lines) + "\n").encode()
        source = self.record(raw)
        self.assertEqual(source["path"], ".imce-evidence/CTX-CORE/out.log")
        self.assertEqual(source["sha256"], hashlib.sha256(raw).hexdigest())
        self.assertEqual(source["size"], len(raw))
        excerpt = source["excerpt"].split("\n")
        self.assertLessEqual(len(excerpt), 20)
        self.assertEqual(excerpt[:3], ["test_a ... ok", "Ran 12 tests in 0.5s",
                                       "FAILED (failures=1)"])
        self.assertEqual(excerpt[3], "x" * 240)  # cut at 240 characters
        self.assertEqual(validate(self.fx.state()), [])

    def test_at_most_twenty_lines_terminal_codes_and_local_paths_removed(self) -> None:
        home = str(Path.home())
        lines = [f"\x1b[1mtest_{i} ... ok\x1b[0m {self.fx.root.resolve()}/t{i} {home}/x"
                 for i in range(40)]
        source = self.record("\n".join(lines).encode())
        excerpt = source["excerpt"].split("\n")
        self.assertEqual(len(excerpt), 20)
        self.assertEqual(excerpt[-1], "test_39 ... ok <repo>/t39 ~/x")
        self.assertNotIn("\x1b", source["excerpt"])
        self.assertNotIn(str(self.fx.root.resolve()), source["excerpt"])

    def test_without_a_result_word_the_last_lines_are_kept(self) -> None:
        source = self.record("\n".join(f"line {i}" for i in range(30)).encode())
        self.assertEqual(source["excerpt"].split("\n"), [f"line {i}" for i in range(10, 30)])

    def test_the_dry_run_prints_the_excerpt_for_the_secret_scan(self) -> None:
        write(self.fx.root, "core/api.json", "{}")
        self.fx.proposed_claim()
        write(self.fx.root, ".imce-evidence/CTX-CORE/out.log", "token=abc\nRan 1 test\nOK\n")
        text = ops.add_evidence(self.fx.state(), "EVD-CORE-DRY", "test", "claude", "fail",
                                "t", [".imce-evidence/CTX-CORE/out.log"], ["core"],
                                ["CLM-CORE"], dry_run=True)
        self.assertIn("Ran 1 test", text)
        self.assertNotIn("EVD-CORE-DRY", self.fx.state().evidence)


class WhereFilesLie(FixtureCase):
    def setUp(self) -> None:
        super().setUp()
        write(self.fx.root, "core/api.json", "{}")
        self.fx.proposed_claim()

    def add(self, kind: str, rel: str, text: str = "OK\n", gate: str | None = None,
            by: str = "ci"):
        write(self.fx.root, rel, text)
        if gate:
            return ops.add_evidence(self.fx.state(), "EVD-GATE-M0-X", kind, by, "pass", "t",
                                    [rel], [], [], gate=gate,
                                    begin=ops.gate_begin(self.fx.state()), dry_run=True)
        return ops.add_evidence(self.fx.state(), "EVD-CORE-X", kind, by, "fail", "t", [rel],
                                ["core"], ["CLM-CORE"], dry_run=True)

    def test_a_result_inside_the_repository_is_refused(self) -> None:
        for rel in ("research/evidence/files/CTX-CORE/tests.json", "core/out.log",
                    ".imce-evidence"):
            with self.subTest(rel=rel), self.assertRaises(StateError) as caught:
                if rel == ".imce-evidence":
                    (self.fx.root / rel).mkdir(exist_ok=True)
                    ops.add_evidence(self.fx.state(), "EVD-CORE-X", "test", "ci", "fail", "t",
                                     [rel], ["core"], ["CLM-CORE"], dry_run=True)
                else:
                    self.add("test", rel)
            self.assertTrue("saved under .imce-evidence/" in str(caught.exception)
                            or "regular file" in str(caught.exception), caught.exception)

    def test_a_review_report_stays_in_the_repository(self) -> None:
        with self.assertRaises(StateError) as caught:
            self.add("review", ".imce-evidence/CTX-CORE/review.md",
                     f"SUBJECT: {'0' * 64}\nVERDICT: return\n", by="codex")
        self.assertIn("kept under research/evidence/files/", str(caught.exception))
        self.add("review", "research/evidence/files/CTX-CORE/review.md",
                 f"SUBJECT: {'0' * 64}\nVERDICT: return\n", by="codex")

    def test_a_decision_document_stays_in_the_repository(self) -> None:
        with self.assertRaises(StateError) as caught:
            self.add("decision", ".imce-evidence/CTX-CORE/decision.md", "Decided.\n",
                     by="lead")
        self.assertIn("kept under research/evidence/files/", str(caught.exception))
        self.add("decision", "research/evidence/files/CTX-CORE/decision.md", "Decided.\n",
                 by="lead")

    def test_a_whole_tree_run_saves_under_the_gates_directory(self) -> None:
        with self.assertRaises(StateError) as caught:
            self.add("test", ".imce-evidence/CTX-CORE/gate.json", gate="M0")
        self.assertIn(".imce-evidence/gates/", str(caught.exception))
        with self.assertRaises(StateError):
            self.add("test", "research/evidence/files/gates/gate.json", gate="M0")
        self.add("test", ".imce-evidence/gates/gate.json", gate="M0")

    def test_the_repository_ignores_raw_output_and_tracks_none(self) -> None:
        ignored = subprocess.run(["git", "-C", str(ROOT), "check-ignore", "-q", "--no-index",
                                  ".imce-evidence/CTX-OS/tests.txt"])
        self.assertEqual(ignored.returncode, 0)
        tracked = set(subprocess.run(
            ["git", "-C", str(ROOT), "ls-files", "-z", "research/evidence/files"],
            capture_output=True, text=True, check=True).stdout.split("\0")) - {""}
        reports = set()
        for path in (ROOT / "research/evidence").glob("EVD-*.yaml"):
            data = yaml.safe_load(path.read_text(encoding="utf-8"))
            if data.get("type") in ("review", "decision"):
                reports |= {s["path"] for s in data.get("sources") or []}
        self.assertEqual(sorted(tracked - reports), [])


class ValidateChecksTheRecordForm(FixtureCase):
    def setUp(self) -> None:
        super().setUp()
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        self.path = self.fx.root / "research/evidence/EVD-CORE-TEST-1.yaml"

    def problems_after(self, change) -> list[str]:
        edit_yaml(self.path, lambda d: change(d["sources"][0]))
        return [p for p in validate(self.fx.state()) if self.path.stem in p]

    def test_size_and_excerpt_are_required_for_raw_output(self) -> None:
        self.assertEqual(self.problems_after(lambda s: None), [])
        self.assertTrue(any("needs its size" in p
                            for p in self.problems_after(lambda s: s.pop("size"))))

    def test_the_excerpt_is_short(self) -> None:
        self.assertTrue(any("excerpt of at most 20 lines" in p for p in self.problems_after(
            lambda s: s.update(excerpt="\n".join(["ok"] * 21)))))

    def test_an_excerpt_line_is_short(self) -> None:
        self.assertTrue(any("excerpt of at most 20 lines" in p for p in self.problems_after(
            lambda s: s.update(excerpt="ok " + "x" * 240))))

    def test_a_result_path_outside_both_directories_is_refused(self) -> None:
        self.assertTrue(any("must lie under .imce-evidence" in p for p in self.problems_after(
            lambda s: s.update(path="core/out.log"))))

    def test_an_unlisted_result_under_the_evidence_files_is_refused(self) -> None:
        # F52 of EVD-OS-REVIEW-109: only records the migration inventory
        # lists may name a raw output under research/evidence/files.
        problems = self.problems_after(lambda s: (
            s.update(path="research/evidence/files/CTX-CORE/never-existed.log"),
            s.pop("size"), s.pop("excerpt")))
        self.assertTrue(any("migration inventory" in p for p in problems), problems)

    def test_the_raw_directory_itself_or_a_redundant_spelling_is_refused(self) -> None:
        for rel in (".imce-evidence", ".imce-evidence/./CTX-CORE/tests-1.json",
                    ".imce-evidence/CTX-CORE/../CTX-CORE/tests-1.json"):
            with self.subTest(rel=rel):
                self.assertTrue(any("must lie under .imce-evidence/" in p or
                                    "not in normal form" in p
                                    for p in self.problems_after(
                                        lambda s, r=rel: s.update(path=r))))

    def test_a_gate_result_naming_the_gate_directory_itself_is_refused(self) -> None:
        # F59 of EVD-OS-REVIEW-112.
        self.fx.gate_result("M0")
        (gate_id,) = self.fx.gate_ids("M0")
        self.path = self.fx.root / f"research/evidence/{gate_id}.yaml"
        self.assertEqual(self.problems_after(lambda s: None), [])
        problems = self.problems_after(lambda s: s.update(path=".imce-evidence/gates"))
        self.assertTrue(any("whole-tree run's output lies under" in p
                            or "output lies under .imce-evidence/gates" in p
                            for p in problems), problems)

    def test_a_malformed_migration_inventory_is_refused(self) -> None:
        inventory = self.fx.root / model.RAW_MIGRATION
        inventory.parent.mkdir(parents=True, exist_ok=True)
        for text in ("[", "[]", json.dumps({"EVD-X": [{"path": "core/a.log",
                                                       "sha256": "0" * 64}]}),
                     json.dumps({"EVD-X": [{"path": "research/evidence/files/a.log",
                                            "sha256": "abc"}]})):
            with self.subTest(text=text):
                inventory.write_text(text)
                self.assertTrue(any(model.RAW_MIGRATION in p for p in validate(self.fx.state())))

    def test_the_digest_must_be_a_sha256(self) -> None:
        self.assertTrue(any("needs its SHA-256" in p for p in self.problems_after(
            lambda s: s.update(sha256="abc"))))

    def test_a_review_report_outside_the_evidence_files_is_refused(self) -> None:
        self.path = self.fx.root / "research/evidence/EVD-CORE-REVIEW-1.yaml"
        self.assertTrue(any("review report" in p and "must lie under" in p
                            for p in self.problems_after(
                                lambda s: s.update(path=".imce-evidence/CTX-CORE/r.md"))))


class NothingNeedsTheRawOutput(FixtureCase):
    """validate, glue, status, next, the gates and the seal without the raw
    output, or with other bytes in it."""

    DAY = dt.date(2026, 12, 25)

    def answers(self) -> tuple:
        state = self.fx.state()
        return (validate(state), ops.context_health(state, "CTX-CORE"),
                ops.cover_report(state, "COV-M0"), ops.gate_latch(state, "M0"),
                ops.gate_integration(state, "M0"), ops.ready_contexts(state),
                ops.inputs_digest(state, ["time"]), ops.gate_tree_digest(state),
                ops.review_subject(state, "CTX-CORE"), ops.stale_claims(state),
                ops.status_markdown(state, self.DAY))

    def glued_core_with_a_gate_pass(self) -> tuple:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.gate_result("M0")
        before = self.answers()
        self.assertEqual(before[0], [])
        self.assertTrue(before[2]["passed"])
        self.assertIsNotNone(before[3])
        return before

    def reseal_and_glue_time(self, delete: bool) -> None:
        claim = self.fx.root / "research/claims/CLM-CORE.yaml"
        sealed = yaml.safe_load(claim.read_text())["input_hashes"]
        ops.seal_claim(self.fx.state(), "CLM-CORE")
        self.assertEqual(yaml.safe_load(claim.read_text())["input_hashes"], sealed)
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        own = self.fx.root / ".imce-evidence/CTX-TIME/tests-1.json"
        self.assertTrue(own.is_file())
        if delete:  # the node's own output too, just before its glue
            shutil.rmtree(self.fx.root / ".imce-evidence")
            self.assertFalse((self.fx.root / ".imce-evidence").exists())
        else:
            for raw in (self.fx.root / ".imce-evidence").rglob("*.json"):
                raw.write_text('{"passed": 0}')
            self.assertEqual(own.read_text(), '{"passed": 0}')
        ops.glue(self.fx.state(), "CTX-TIME")
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-TIME"), [])

    def test_deleting_every_raw_output_changes_no_answer(self) -> None:
        before = self.glued_core_with_a_gate_pass()
        shutil.rmtree(self.fx.root / ".imce-evidence")
        self.assertEqual(self.answers(), before)
        self.reseal_and_glue_time(delete=True)

    def test_changing_every_raw_output_changes_no_answer(self) -> None:
        before = self.glued_core_with_a_gate_pass()
        for raw in (self.fx.root / ".imce-evidence").rglob("*.json"):
            raw.write_text('{"passed": 0, "changed": true}')
        self.assertEqual(self.answers(), before)
        self.reseal_and_glue_time(delete=False)


class RawOutputIsNeverBound(FixtureCase):
    """F53 of EVD-OS-REVIEW-109: nothing binds the deletable directory."""

    def setUp(self) -> None:
        super().setUp()
        write(self.fx.root, ".imce-evidence/CTX-CORE/previous.log", "Ran 1 test\nOK\n")

    def test_a_result_cannot_test_raw_output(self) -> None:
        self.fx.proposed_claim()
        write(self.fx.root, "core/api.json", "{}")
        write(self.fx.root, ".imce-evidence/CTX-CORE/out.log", "OK\n")
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-CORE-X", "test", "ci", "pass", "t",
                             [".imce-evidence/CTX-CORE/out.log"],
                             ["core", ".imce-evidence/CTX-CORE/previous.log"], ["CLM-CORE"],
                             dry_run=True)
        self.assertIn("bookkeeping", str(caught.exception))
        self.assertNotIn("EVD-CORE-X", self.fx.state().evidence)

    def test_a_claim_input_reference_or_export_in_raw_output_is_refused(self) -> None:
        self.fx.proposed_claim()
        claim = self.fx.root / "research/claims/CLM-CORE.yaml"
        claim.write_text(claim.read_text().replace("inputs: [core]",
                                                   "inputs: [core, .imce-evidence/CTX-CORE]"))
        self.assertTrue(any("CLM-CORE" in p and ".imce-evidence" in p
                            for p in validate(self.fx.state())))
        claim.write_text(claim.read_text().replace(", .imce-evidence/CTX-CORE", ""))
        ctx = self.fx.root / "research/contexts/CTX-CORE.yaml"
        ctx.write_text(ctx.read_text() + "references: ['.imce-evidence/CTX-CORE/previous.log']\n")
        self.assertTrue(any("lies in the raw output" in p for p in validate(self.fx.state())))
        self.assertEqual(model.path_problems(self.fx.root, "core"), [])

    def test_a_declared_or_default_export_in_raw_output_is_refused(self) -> None:
        ctx = self.fx.root / "research/contexts/CTX-CORE.yaml"
        base = ctx.read_text()
        # Declared: the output itself is refused too (F53), the export names it.
        ctx.write_text(base.replace("paths: [core]",
                                    "paths: [core, .imce-evidence/CTX-CORE/previous.log]")
                       + "exports: [.imce-evidence/CTX-CORE/previous.log]\n")
        problems = validate(self.fx.state())
        self.assertTrue(any("export .imce-evidence/CTX-CORE/previous.log lies in the raw "
                            "output" in p for p in problems), problems)
        # By default every output is exported.
        ctx.write_text(base.replace("paths: [core]",
                                    "paths: [core, .imce-evidence/CTX-CORE/previous.log]"))
        problems = validate(self.fx.state())
        self.assertTrue(any("export .imce-evidence/CTX-CORE/previous.log lies in the raw "
                            "output" in p for p in problems), problems)
        ctx.write_text(base + "exports: [core]\n")
        self.assertFalse(any("raw output" in p for p in validate(self.fx.state())))

    def test_an_output_in_raw_output_is_refused_even_when_not_exported(self) -> None:
        ctx = self.fx.root / "research/contexts/CTX-CORE.yaml"
        ctx.write_text(ctx.read_text().replace(
            "paths: [core]", "paths: [core, .imce-evidence/CTX-CORE/previous.log]")
            + "exports: [core]\n")
        self.assertTrue(any("output .imce-evidence/CTX-CORE/previous.log lies in the raw "
                            "output" in p for p in validate(self.fx.state())))

    RAW_LOG = b'{"p": "double", "ok": true}'

    def overlap_cases(self) -> tuple[Path, str]:
        ovl = self.fx.root / "research/overlaps/OVL-CORE-TIME.yaml"
        write(self.fx.root, "time/api.json", json.dumps({"precision": "double"}))
        # Expected digests come from hashlib on the bytes (a plain file hashes
        # to its sha256sum, docs/OS.md), not from the tool under test.
        write(self.fx.root, "core/api.json", json.dumps({
            "precision": "double", "ok": True,
            "digest": hashlib.sha256((self.fx.root / "time/api.json").read_bytes()).hexdigest(),
            "raw_digest": hashlib.sha256(self.RAW_LOG).hexdigest()}))
        return ovl, ovl.read_text()

    def check_refused(self, ovl: Path, base: str, check: str, reason: str) -> None:
        for present in (True, False):
            with self.subTest(check=check, raw_present=present):
                if present:
                    path = self.fx.root / ".imce-evidence/CTX-CORE/previous.log"
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.write_bytes(self.RAW_LOG)
                else:
                    shutil.rmtree(self.fx.root / ".imce-evidence", ignore_errors=True)
                ovl.write_text(base + check)
                self.assertTrue(any("check extra reads" in p and reason in p
                                    for p in validate(self.fx.state())), check)
                data = yaml.safe_load(ovl.read_text())["checks"][-1]
                result, detail = ops.run_check(self.fx.state(), data)
                self.assertEqual(result, ops.FAIL)
                self.assertIn(reason, detail)  # refused, not merely unequal

    def test_an_overlap_operand_in_raw_output_is_refused(self) -> None:
        ovl, base = self.overlap_cases()
        reason = "lies in the raw output"
        raw = ".imce-evidence/CTX-CORE/previous.log"
        for check in (
                f"  - id: extra\n    type: file_exists\n    file: {raw}\n",
                # The stored digest equals the raw bytes' digest: only the
                # refusal can make this check fail.
                f"  - id: extra\n    type: digest_of\n    file: core/api.json\n"
                f"    pointer: /raw_digest\n    path: {raw}\n",
                f"  - id: extra\n    type: value_is\n    file: {raw}\n"
                f"    pointer: /ok\n    value: true\n",
                f"  - id: extra\n    type: value_equal\n    left: {{file: {raw}, pointer: /p}}\n"
                f"    right: {{file: time/api.json, pointer: /precision}}\n"):
            self.check_refused(ovl, base, check, reason)
        controls = (  # the same check types on interface files validate and pass
            "  - id: extra\n    type: file_exists\n    file: core/api.json\n",
            "  - id: extra\n    type: digest_of\n    file: core/api.json\n"
            "    pointer: /digest\n    path: time/api.json\n",
            "  - id: extra\n    type: value_is\n    file: core/api.json\n"
            "    pointer: /ok\n    value: true\n")
        for check in controls:
            with self.subTest(control=check):
                ovl.write_text(base + check)
                self.assertFalse(any("check extra" in p for p in validate(self.fx.state())))
                data = yaml.safe_load(ovl.read_text())["checks"][-1]
                self.assertEqual(ops.run_check(self.fx.state(), data)[0], ops.PASS, data)
        ovl.write_text(base)
        self.assertFalse(any("check extra" in p for p in validate(self.fx.state())))

    def test_a_non_normal_overlap_operand_is_refused(self) -> None:
        ovl, base = self.overlap_cases()
        for right in ("./core/api.json", "core/../core/api.json", "/core/api.json"):
            self.check_refused(ovl, base, (
                "  - id: extra\n    type: value_equal\n"
                "    left: {file: time/api.json, pointer: /precision}\n"
                f"    right: {{file: '{right}', pointer: /precision}}\n"), "normal form")

    def test_a_linked_overlap_operand_is_refused(self) -> None:
        # Narrowed after three returns on link routes (EVD-OS-REVIEW-109,
        # -112, -115, -118; lead decision of 2026-12-22): an operand that is
        # or lies behind a link is refused, so no route can hide entry into
        # the raw output. A link to an ordinary interface file is refused too.
        ovl, base = self.overlap_cases()
        (self.fx.root / "core/log").symlink_to("../.imce-evidence/CTX-CORE")
        (self.fx.root / "core/route").symlink_to("../.imce-evidence/../core/api.json")
        (self.fx.root / "alias").symlink_to(".")
        (self.fx.root / ".imce-evidence").mkdir(exist_ok=True)
        (self.fx.root / "core/plain").symlink_to("api.json")
        reason = "symbolic link"
        for right in ("core/log/previous.log", "core/route", "alias/.imce-evidence/exit",
                      "alias/core/api.json", "core/plain"):
            exit_link = self.fx.root / ".imce-evidence/exit"
            if right.endswith("exit"):
                (self.fx.root / ".imce-evidence").mkdir(exist_ok=True)
                if not exit_link.is_symlink():
                    exit_link.symlink_to("../core/api.json")
            self.check_refused(ovl, base, (
                "  - id: extra\n    type: value_equal\n"
                "    left: {file: time/api.json, pointer: /precision}\n"
                f"    right: {{file: {right}, pointer: /precision}}\n"), reason)

    def test_a_link_into_raw_output_counts_by_its_text_alone(self) -> None:
        write(self.fx.root, "core/api.json", "{}")
        (self.fx.root / "core/result").symlink_to("../.imce-evidence/CTX-CORE/previous.log")
        state = self.fx.state()
        before = (ops.inputs_digest(state, ["core"]), ops.tested_hash(state, "CTX-CORE", "core"),
                  model.hash_path(self.fx.root, "core"),
                  model.hash_path(self.fx.root, "core", raw=True))
        raw = self.fx.root / ".imce-evidence/CTX-CORE/previous.log"
        raw.write_text("other bytes\n")
        state = self.fx.state()
        self.assertEqual((ops.inputs_digest(state, ["core"]),
                          ops.tested_hash(state, "CTX-CORE", "core"),
                          model.hash_path(self.fx.root, "core"),
                          model.hash_path(self.fx.root, "core", raw=True)), before)
        raw.unlink()
        state = self.fx.state()
        self.assertEqual((ops.inputs_digest(state, ["core"]),
                          ops.tested_hash(state, "CTX-CORE", "core"),
                          model.hash_path(self.fx.root, "core"),
                          model.hash_path(self.fx.root, "core", raw=True)), before)

    def test_the_link_text_counts(self) -> None:
        # F62 of EVD-OS-REVIEW-109: retargeting a link into raw output, to a
        # target with the same bytes or to another missing one, is a change.
        write(self.fx.root, "core/api.json", "{}")
        write(self.fx.root, ".imce-evidence/CTX-CORE/same.log", "Ran 1 test\nOK\n")
        link = self.fx.root / "core/result"

        def hashes() -> tuple:
            state = self.fx.state()
            return (ops.inputs_digest(state, ["core"]),
                    ops.tested_hash(state, "CTX-CORE", "core"),
                    model.hash_path(self.fx.root, "core"),
                    model.hash_path(self.fx.root, "core", raw=True))
        seen = []
        for target in ("../.imce-evidence/CTX-CORE/previous.log",
                       "../.imce-evidence/CTX-CORE/same.log",
                       "../.imce-evidence/CTX-CORE/missing-a.log",
                       "../.imce-evidence/CTX-CORE/missing-b.log"):
            if link.is_symlink():
                link.unlink()
            link.symlink_to(target)
            seen.append(hashes())
        for i in range(len(seen)):
            for j in range(i + 1, len(seen)):
                for k in range(4):
                    self.assertNotEqual(seen[i][k], seen[j][k], (i, j, k))

    def test_a_route_through_raw_output_counts_by_its_text_alone(self) -> None:
        # F53 of EVD-OS-REVIEW-112: the route, not only the target, decides.
        write(self.fx.root, "core/api.json", "{}")
        (self.fx.root / "core/result").symlink_to("../.imce-evidence/../core/api.json")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        state = self.fx.state()
        before = (ops.inputs_digest(state, ["core"]), ops.tested_hash(state, "CTX-CORE", "core"),
                  ops.review_subject(state, "CTX-CORE"))
        shutil.rmtree(self.fx.root / ".imce-evidence")
        state = self.fx.state()
        self.assertEqual((ops.inputs_digest(state, ["core"]),
                          ops.tested_hash(state, "CTX-CORE", "core"),
                          ops.review_subject(state, "CTX-CORE")), before)
        self.assertEqual(ops.context_health(state, "CTX-CORE"), [])
        self.assertEqual(ops.claim_staleness(state, "CLM-CORE"), [])

    def test_a_glued_node_with_such_a_link_stays_sound_when_the_output_goes(self) -> None:
        write(self.fx.root, "core/api.json", "{}")
        (self.fx.root / "core/result").symlink_to("../.imce-evidence/CTX-CORE/previous.log")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        shutil.rmtree(self.fx.root / ".imce-evidence")
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), [])


class TrackedRawOutput(FixtureCase):
    """F55 of EVD-OS-REVIEW-109: an ignore rule does not keep a file Git
    already tracks out of the repository."""

    def git(self, *args: str) -> None:
        subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *args],
                       cwd=self.fx.root, check=True, capture_output=True)

    def test_a_force_added_raw_output_is_refused(self) -> None:
        self.git("init", "-q")
        self.git("add", "-A")
        self.git("commit", "-qm", "fixture")
        write(self.fx.root, "core/api.json", "{}")
        self.fx.proposed_claim()
        write(self.fx.root, ".imce-evidence/CTX-CORE/out.log", "OK\n")
        self.git("add", "-f", ".imce-evidence/CTX-CORE/out.log")
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-CORE-X", "test", "ci", "fail", "t",
                             [".imce-evidence/CTX-CORE/out.log"], ["core"], ["CLM-CORE"],
                             dry_run=True)
        self.assertIn("raw output is tracked by Git", str(caught.exception))
        self.assertTrue(any("Git tracks raw output" in p for p in validate(self.fx.state())))
        self.git("rm", "-q", "--cached", ".imce-evidence/CTX-CORE/out.log")
        self.assertFalse(any("Git tracks raw output" in p for p in validate(self.fx.state())))
        ops.add_evidence(self.fx.state(), "EVD-CORE-X", "test", "ci", "fail", "t",
                         [".imce-evidence/CTX-CORE/out.log"], ["core"], ["CLM-CORE"],
                         dry_run=True)

    def test_the_repository_tracks_nothing_under_the_raw_output(self) -> None:
        tracked = subprocess.run(["git", "-C", str(ROOT), "ls-files", "--", ".imce-evidence"],
                                 capture_output=True, text=True, check=True).stdout
        self.assertEqual(tracked, "")


class DocumentsAreNoWholeTreeRun(FixtureCase):
    """F56 of EVD-OS-REVIEW-109."""

    def test_a_decision_cannot_stand_in_for_a_whole_tree_run(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertEqual(ops.cover_report(self.fx.state(), "COV-M0")["passed"], False)
        report = "research/evidence/files/gates/decision.md"
        write(self.fx.root, report, "Decided.\n")
        for kind in ("decision", "review"):
            with self.subTest(kind=kind), self.assertRaises(StateError) as caught:
                ops.add_evidence(self.fx.state(), "EVD-GATE-M0-D", kind, "lead", "pass", "d",
                                 [report], [], [], gate="M0",
                                 begin=ops.gate_begin(self.fx.state()))
            self.assertIn("not a review or a decision", str(caught.exception))
        self.assertNotIn("EVD-GATE-M0-D", self.fx.state().evidence)
        self.assertIsNone(ops.gate_latch(self.fx.state(), "M0"))
        # A record turned into a decision by hand neither latches nor counts.
        self.fx.gate_result("M0")
        (gate_id,) = self.fx.gate_ids("M0")
        path = self.fx.root / f"research/evidence/{gate_id}.yaml"
        edit_yaml(path, lambda d: d.update(type="decision"))
        self.assertTrue(any(gate_id in p and "not a whole-tree run" in p
                            for p in validate(self.fx.state())))
        self.assertIsNone(ops.gate_latch(self.fx.state(), "M0"))
        self.assertIsNone(ops.gate_integration(self.fx.state(), "M0"))
        self.assertEqual(ops.gate_results(self.fx.state(), "M0"), [])


class RecordsBeforeTheDecision(FixtureCase):
    """A record made before the decision names its output under
    research/evidence/files, without size or excerpt; it stays valid by its
    digest once the file is removed, while a file still tracked there keeps
    its pinned bytes."""

    def setUp(self) -> None:
        super().setUp()
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        old = "research/evidence/files/CTX-CORE/tests-1.json"
        (self.fx.root / old).parent.mkdir(parents=True, exist_ok=True)
        (self.fx.root / ".imce-evidence/CTX-CORE/tests-1.json").replace(self.fx.root / old)
        edit_yaml(self.fx.root / "research/evidence/EVD-CORE-TEST-1.yaml",
                  lambda d: d.update(sources=[{"path": old,
                                               "sha256": d["sources"][0]["sha256"]}]))
        self.old = self.fx.root / old
        record = yaml.safe_load(
            (self.fx.root / "research/evidence/EVD-CORE-TEST-1.yaml").read_text())
        inventory = self.fx.root / model.RAW_MIGRATION
        inventory.parent.mkdir(parents=True, exist_ok=True)
        inventory.write_text(json.dumps({"EVD-CORE-TEST-1": [
            {"path": old, "sha256": record["sources"][0]["sha256"]}]}))
        ops.seal_claim(self.fx.state(), "CLM-CORE")  # the record's form changed
        ops.glue(self.fx.state(), "CTX-CORE")

    def test_the_removed_file_is_not_needed(self) -> None:
        self.fx.gate_result("M0")
        self.assertEqual(validate(self.fx.state()), [])
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M0")["passed"])
        self.old.unlink()
        self.assertEqual(validate(self.fx.state()), [])
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])
        ops.seal_claim(self.fx.state(), "CLM-CORE")
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M0")["passed"])

    def test_the_inventory_binds_path_and_digest(self) -> None:
        inventory = self.fx.root / model.RAW_MIGRATION
        data = json.loads(inventory.read_text())
        data["EVD-CORE-TEST-1"][0]["sha256"] = "1" * 64
        inventory.write_text(json.dumps(data))
        self.assertTrue(any("EVD-CORE-TEST-1" in p and "migration inventory" in p
                            for p in validate(self.fx.state())))

    def test_a_file_still_tracked_keeps_its_bytes(self) -> None:
        self.old.write_text('{"passed": 0}')
        self.assertTrue(any("tests-1.json changed" in p for p in validate(self.fx.state())))
        self.assertTrue(any("tests-1.json changed" in p
                            for p in ops.context_health(self.fx.state(), "CTX-CORE")))


class NumericDomain(FixtureCase):
    SECTION = ("\n## Numeric domain\n\nFinite inputs, zero or of magnitude in "
               "[2^-500, 2^500].\n")

    def test_the_rule_is_in_every_brief(self) -> None:
        page = self.fx.root / "docs/OS.md"
        page.write_text(page.read_text() + self.SECTION)
        for ctx in ("CTX-CORE", "CTX-TIME"):
            text, sources = ops.build_context(self.fx.state(), ctx)
            self.assertEqual(text.count("## Numeric domain"), 1)
            self.assertIn("[2^-500, 2^500]", text)
            self.assertIn("docs/OS.md#numeric-domain", sources)
            self.assertIn("Rule one.", text)

    def test_adding_the_rule_reopens_no_consumer_of_the_binding_rules(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text().replace("paths: [core]", "paths: [core, docs/OS.md]")
                        + "exports: [docs/OS.md#binding-rules]\n")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                        reviewed=["core", "docs/OS.md"])
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex",
                        tested=["time", "docs/OS.md"])
        ops.glue(self.fx.state(), "CTX-TIME")
        exported = ops.exports(self.fx.state(), "CTX-CORE")
        page = self.fx.root / "docs/OS.md"
        page.write_text(page.read_text() + self.SECTION)
        self.assertEqual(ops.exports(self.fx.state(), "CTX-CORE"), exported)
        # The owner re-verifies its changed page and glues again with the
        # same exports: its consumer stays sound, its results unchanged.
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2",
                        reviewed=["core", "docs/OS.md"])
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-TIME"), [])

    def test_the_review_prompt_makes_out_of_domain_counterexamples_non_blocking(
            self) -> None:
        from imce_os import review
        self.fx.proposed_claim()
        prompt = review.build_prompt(self.fx.state(), "CTX-CORE",
                                     ops.review_subject(self.fx.state(), "CTX-CORE"),
                                     "0" * 40, "", None)
        self.assertIn("counterexample outside the numeric domain of docs/OS.md", prompt)
        self.assertIn("is non-blocking", review.BLOCKING_BAR)

    def test_the_repository_states_the_rule_outside_the_binding_rules(self) -> None:
        text = (ROOT / "docs/OS.md").read_text(encoding="utf-8")
        section = ops._section_text(text, "numeric-domain")
        self.assertIsNotNone(section)
        for phrase in ("[2^-500, 2^500]", "[2^-60, 2^60]", "unless the node's acceptance",
                       "refuses with a", "not scanned", "backward stable",
                       "counterexample outside the domain is non-blocking",
                       "not reopened"):
            self.assertIn(phrase, " ".join(section.split()))
        self.assertNotIn("2^500", ops._section_text(text, "binding-rules"))


if __name__ == "__main__":
    unittest.main()
