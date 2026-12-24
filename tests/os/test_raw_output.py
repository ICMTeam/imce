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

import hashlib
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

    def test_the_digest_must_be_a_sha256(self) -> None:
        self.assertTrue(any("needs its SHA-256" in p for p in self.problems_after(
            lambda s: s.update(sha256="abc"))))

    def test_a_review_report_outside_the_evidence_files_is_refused(self) -> None:
        self.path = self.fx.root / "research/evidence/EVD-CORE-REVIEW-1.yaml"
        self.assertTrue(any("review report" in p and "must lie under" in p
                            for p in self.problems_after(
                                lambda s: s.update(path=".imce-evidence/CTX-CORE/r.md"))))


class NothingNeedsTheRawOutput(FixtureCase):
    """validate, glue, status, next and the gates without the raw output."""

    def test_deleting_every_raw_output_changes_nothing(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.gate_result("M0")
        state = self.fx.state()
        before = (validate(state), ops.context_health(state, "CTX-CORE"),
                  ops.cover_report(state, "COV-M0")["passed"],
                  ops.ready_contexts(state), ops.inputs_digest(state, ["time"]),
                  ops.gate_tree_digest(state), ops.review_subject(state, "CTX-CORE"))
        shutil.rmtree(self.fx.root / ".imce-evidence")
        state = self.fx.state()
        after = (validate(state), ops.context_health(state, "CTX-CORE"),
                 ops.cover_report(state, "COV-M0")["passed"],
                 ops.ready_contexts(state), ops.inputs_digest(state, ["time"]),
                 ops.gate_tree_digest(state), ops.review_subject(state, "CTX-CORE"))
        self.assertEqual(after, before)
        self.assertEqual(after[0], [])
        self.assertTrue(after[2])
        self.assertIn("CTX-CORE", ops.status_markdown(state))
        ops.seal_claim(state, "CLM-CORE")  # sealing again needs no file either
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        shutil.rmtree(self.fx.root / ".imce-evidence")
        ops.glue(self.fx.state(), "CTX-TIME")
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-TIME"), [])

    def test_a_changed_raw_output_is_not_read(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        write(self.fx.root, ".imce-evidence/CTX-CORE/tests-1.json", '{"passed": 0}')
        self.assertEqual(validate(self.fx.state()), [])
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])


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
        ops.seal_claim(self.fx.state(), "CLM-CORE")  # the record's form changed
        ops.glue(self.fx.state(), "CTX-CORE")

    def test_the_removed_file_is_not_needed(self) -> None:
        self.assertEqual(validate(self.fx.state()), [])
        self.old.unlink()
        self.assertEqual(validate(self.fx.state()), [])
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])
        ops.seal_claim(self.fx.state(), "CLM-CORE")
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M0") is not None)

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
            self.assertIn("## Numeric domain", text)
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
