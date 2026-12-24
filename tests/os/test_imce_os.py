# SPDX-License-Identifier: Apache-2.0
"""Tests of the IMCE development operating system on small fixture projects.

Expected outcomes follow from the rules in docs/OS.md, not from the code.
Expected digests are computed with hashlib, independently of the tool.
"""

from __future__ import annotations

import contextlib
import datetime as dt
import hashlib
import io
import json
import shutil
import subprocess
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

from imce_os import ops  # noqa: E402
from imce_os.cli import main  # noqa: E402
from imce_os import model  # noqa: E402
from imce_os.model import ABSENT, StateError, hash_path, load, validate  # noqa: E402

MODULES = """id,layer,tier,depends_on,responsibility
foundation.core,foundation,baseline,,Types
kernels.time,kernels,baseline,foundation.core,Steppers
"""
README = """<!-- BEGIN MODULE TABLES (kept equal to modules.csv) -->
### Foundation (1)

| Module | Tier | Depends on | Responsibility |
|---|---|---|---|
| `foundation.core` | baseline | none | Types |

### Kernels (1)

| Module | Tier | Depends on | Responsibility |
|---|---|---|---|
| `kernels.time` | baseline | `foundation.core` | Steppers |

### Solvers (0)

| Module | Tier | Depends on | Responsibility |
|---|---|---|---|

### Engine (0)

| Module | Tier | Depends on | Responsibility |
|---|---|---|---|
<!-- END MODULE TABLES -->
"""


def write(root: Path, rel: str, text: str) -> None:
    path = root / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(textwrap.dedent(text).lstrip(), encoding="utf-8")


def context(ctx_id: str, gate: str, modules: str, inputs: str = "[]",
            outputs: str = "[]") -> str:
    """A context manifest; its lifecycle lives in research/lifecycle/ (planned
    when absent)."""
    return f"""
    kind: Context
    id: {ctx_id}
    title: {ctx_id} title
    gate: {gate}
    days: 2
    modules: {modules}
    inputs: {inputs}
    question: What does {ctx_id} deliver?
    outputs:
      paths: {outputs}
    acceptance:
      - id: A1
        text: It works.
    """


def quiet(func, *args):
    with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
        return func(*args)


class Fixture:
    """A two-context, two-gate project in a temporary directory."""

    def __init__(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        write(self.root, "docs/architecture/modules.csv", MODULES)
        write(self.root, "docs/architecture/README.md", README)
        write(self.root, "docs/OS.md", "# OS\n\n## Binding rules\n\n- Rule one.\n")
        # Raw run output stays out of the repository (lead decision of
        # 2026-12-24, third), as in the repository's own .gitignore.
        write(self.root, ".gitignore", "/.imce-evidence/\n")
        write(self.root, "research/project.yaml", """
            kind: Project
            id: TEST
            title: Test v1
            start: 2026-12-07
            end: 2027-03-07
            parallel_lanes: 2
            shared_paths: [NOTICE, .github/workflows]
            gates:
              - {id: M0, date: 2026-12-20, cover: COV-M0}
              - {id: M1, date: 2027-01-03, cover: COV-M1}
            """)
        write(self.root, "research/contexts/CTX-CORE.yaml",
              context("CTX-CORE", "M0", "[foundation.core]", outputs="[core]"))
        write(self.root, "research/contexts/CTX-TIME.yaml",
              context("CTX-TIME", "M1", "[kernels.time]", inputs="[CTX-CORE]",
                      outputs="[time]"))
        write(self.root, "research/covers/COV-M0.yaml", """
            kind: Cover
            id: COV-M0
            gate: M0
            target: Core
            requirements: {core: [CTX-CORE]}
            required_overlaps: []
            """)
        write(self.root, "research/covers/COV-M1.yaml", """
            kind: Cover
            id: COV-M1
            gate: M1
            target: Time
            requirements: {time: [CTX-TIME]}
            required_overlaps: [OVL-CORE-TIME]
            """)
        write(self.root, "research/overlaps/OVL-CORE-TIME.yaml", """
            kind: Overlap
            id: OVL-CORE-TIME
            left: CTX-CORE
            right: CTX-TIME
            checks:
              - id: precision
                type: value_equal
                left: {file: core/api.json, pointer: /precision}
                right: {file: time/api.json, pointer: /precision}
            """)

    def state(self):
        return load(self.root)

    def gate_result(self, gate: str, verdict: str = "pass") -> None:
        """Runs the 'full suite' on the current tree and records it for a gate."""
        name = f".imce-evidence/gates/gate-{gate}-{len(list(self.root.rglob('gate-*')))}.json"
        write(self.root, name, '{"suite": "all"}')
        begin = ops.gate_begin(self.state())
        ops.add_evidence(self.state(), f"EVD-GATE-{gate}-{abs(hash(name)) % 10**6}", "test", "ci",
                         verdict, "ctest --preset all", [name], [], [], gate=gate, begin=begin)

    def stamp(self, evd_id: str, when: str) -> None:
        """Sets the recording time of an evidence record (ordering tests)."""
        path = self.root / f"research/evidence/{evd_id}.yaml"
        data = yaml.safe_load(path.read_text())
        data["recorded_at"] = when
        path.write_text(yaml.safe_dump(data))

    def gate_ids(self, gate: str) -> list[str]:
        return sorted(e for e, v in self.state().evidence.items() if v.get("gate") == gate)

    def proposed_claim(self) -> None:
        """A proposed claim of CTX-CORE that evidence can name."""
        write(self.root, "research/claims/CLM-CORE.yaml", """
            kind: Claim
            id: CLM-CORE
            context: CTX-CORE
            acceptance: A1
            statement: CTX-CORE works.
            status: proposed
            inputs: [core]
            """)

    def deliver(self, ctx: str, folder: str, precision: str, implementer: str,
                reviewer: str, tag: str = "1", reviewed: list[str] | None = None,
                tested: list[str] | None = None, inputs: list[str] | None = None) -> None:
        """Writes outputs, runs 'tests', records test and review evidence
        through the tool, writes a claim (declared ``inputs``, default the
        folder) and seals it."""
        short = ctx[4:]
        write(self.root, f"{folder}/api.json", json.dumps({"precision": precision}))
        ops.set_status(self.state(), ctx, "active", implementer=implementer)
        claim = self.root / f"research/claims/CLM-{short}.yaml"
        write(self.root, f"research/claims/CLM-{short}.yaml", f"""
            kind: Claim
            id: CLM-{short}
            context: {ctx}
            acceptance: A1
            statement: {ctx} works.
            status: proposed
            inputs: [{", ".join(inputs or [folder])}]
            evidence: [EVD-{short}-TEST-{tag}, EVD-{short}-REVIEW-{tag}]
            """)
        write(self.root, f".imce-evidence/{ctx}/tests-{tag}.json", '{"passed": 3}')
        state = self.state()
        ops.add_evidence(state, f"EVD-{short}-TEST-{tag}", "test", "ci", "pass", "ctest",
                         [f".imce-evidence/{ctx}/tests-{tag}.json"], tested or [folder],
                         [f"CLM-{short}"])
        # The reviewer quotes the subject printed in the node's brief.
        subject = ops.review_subject(self.state(), ctx)
        write(self.root, f"research/evidence/files/{ctx}/review-{tag}.md",
              f"Findings: none (round {tag}).\n\nSUBJECT: {subject}\n\nVERDICT: accept\n")
        ops.add_evidence(state, f"EVD-{short}-REVIEW-{tag}", "review", reviewer, "pass",
                         "codex exec", [f"research/evidence/files/{ctx}/review-{tag}.md"],
                         reviewed or [folder], [f"CLM-{short}"])
        claim.write_text(claim.read_text().replace("status: proposed", "status: verified"))
        ops.seal_claim(self.state(), f"CLM-{short}")


class FixtureCase(unittest.TestCase):
    def setUp(self) -> None:
        self.fx = Fixture()

    def tearDown(self) -> None:
        self.fx.tmp.cleanup()


class ValidationTests(FixtureCase):
    def test_clean_fixture_is_valid(self) -> None:
        self.assertEqual(validate(self.fx.state()), [])

    def test_uncovered_module_is_reported(self) -> None:
        write(self.fx.root, "docs/architecture/modules.csv",
              MODULES + "engine.run,engine,baseline,kernels.time,Run\n")
        self.assertIn("modules.csv engine.run: no context builds this module",
                      validate(self.fx.state()))

    def test_unknown_layer_of_dependency_is_reported(self) -> None:
        write(self.fx.root, "docs/architecture/modules.csv",
              MODULES.replace("core,foundation,", "core,foundaton,"))
        self.assertIn("modules.csv foundation.core: unknown layer foundaton",
                      validate(self.fx.state()))

    def test_registry_requires_its_columns_and_named_modules(self) -> None:
        write(self.fx.root, "docs/architecture/modules.csv", MODULES.replace("id,layer", "key,layer"))
        self.assertTrue(any("columns" in p for p in validate(self.fx.state())))
        write(self.fx.root, "docs/architecture/modules.csv",
              MODULES + "foundation.,foundation,extension,,\n")
        problems = validate(self.fx.state())
        self.assertIn("modules.csv foundation.: id and layer disagree", problems)
        self.assertIn("modules.csv foundation.: responsibility is empty", problems)

    def test_registry_rows_must_be_in_their_layer_table(self) -> None:
        row = "| `foundation.core` | baseline | none | Types |"
        moved = README.replace(row + "\n", "").replace("<!-- END", row + "\n<!-- END")
        write(self.fx.root, "docs/architecture/README.md", moved)
        self.assertIn("docs/architecture/README.md: module tables differ from modules.csv",
                      validate(self.fx.state()))

    def test_upward_dependency_and_cycle_are_reported(self) -> None:
        write(self.fx.root, "docs/architecture/modules.csv",
              MODULES.replace("foundation.core,foundation,baseline,,",
                              "foundation.core,foundation,baseline,kernels.time,"))
        problems = validate(self.fx.state())
        self.assertTrue(any("upward dependency" in p for p in problems))
        self.assertTrue(any("dependency cycle" in p for p in problems))

    def test_architecture_independence_and_records_isolation(self) -> None:
        write(self.fx.root, "docs/architecture/modules.csv", MODULES
              + "kernels.space,kernels,baseline,kernels.time,Space\n"
              + "foundation.records,foundation,baseline,foundation.core,Records\n"
              + "foundation.io,foundation,baseline,foundation.records,IO\n"
              + "solvers.evolution,solvers,baseline,kernels.time,Evo\n"
              + "solvers.kinetic,solvers,baseline,solvers.evolution,Kin\n"
              + "engine.x,engine,unknown,,X\n")
        problems = validate(self.fx.state())
        self.assertIn("modules.csv: kernels.time and kernels.space must be independent", problems)
        self.assertIn("modules.csv: solvers.evolution and solvers.kinetic must be independent",
                      problems)
        self.assertIn("modules.csv foundation.io: foundation must not use records", problems)
        self.assertTrue(any("engine.x: tier must be" in p for p in problems))

    def test_architecture_table_must_match_registry(self) -> None:
        write(self.fx.root, "docs/architecture/README.md",
              README.replace("| Steppers |", "| Time steppers |"))
        self.assertIn("docs/architecture/README.md: table row of kernels.time differs "
                      "from modules.csv", validate(self.fx.state()))
        (self.fx.root / "docs/architecture/README.md").unlink()
        self.assertIn("docs/architecture/README.md is missing", validate(self.fx.state()))

    def test_shared_path_cannot_be_an_output(self) -> None:
        write(self.fx.root, "research/contexts/CTX-CORE.yaml",
              context("CTX-CORE", "M0", "[foundation.core]", outputs="[.github/workflows/ci.yml]"))
        self.assertIn("context CTX-CORE: output .github/workflows/ci.yml overlaps a shared path",
                      validate(self.fx.state()))

    def test_gate_must_use_its_own_cover(self) -> None:
        path = self.fx.root / "research/project.yaml"
        path.write_text(path.read_text().replace("cover: COV-M1}", "cover: COV-M0}"))
        self.assertIn("project.yaml gate M1: cover COV-M0 belongs to gate M0",
                      validate(self.fx.state()))

    def test_review_metadata_must_match_its_report(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "research/evidence/files/CTX-CORE/review-1.md", "VERDICT: return\n")
        evd = self.fx.root / "research/evidence/EVD-CORE-REVIEW-1.yaml"
        data = yaml.safe_load(evd.read_text())
        data["sources"][0]["sha256"] = hashlib.sha256(b"VERDICT: return\n").hexdigest()
        evd.write_text(yaml.safe_dump(data))
        self.assertIn("evidence EVD-CORE-REVIEW-1: verdict pass but the report says return",
                      validate(self.fx.state()))

    def test_evidence_must_support_the_claim_that_uses_it(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        evd = self.fx.root / "research/evidence/EVD-CORE-TEST-1.yaml"
        data = yaml.safe_load(evd.read_text())
        data["supports"] = []
        evd.write_text(yaml.safe_dump(data))
        self.assertIn("claim CLM-CORE: evidence EVD-CORE-TEST-1 does not support this claim",
                      validate(self.fx.state()))

    def test_context_outside_its_gate_cover_is_reported(self) -> None:
        write(self.fx.root, "research/contexts/CTX-EXTRA.yaml",
              context("CTX-EXTRA", "M1", "[kernels.time]"))
        self.assertIn("context CTX-EXTRA: not in the cover of gate M1",
                      validate(self.fx.state()))

    def test_input_from_later_gate_and_cycle_are_reported(self) -> None:
        write(self.fx.root, "research/contexts/CTX-CORE.yaml",
              context("CTX-CORE", "M0", "[foundation.core]", inputs="[CTX-TIME]"))
        problems = validate(self.fx.state())
        self.assertIn("context CTX-CORE: input CTX-TIME belongs to a later gate", problems)
        self.assertTrue(any("input cycle" in p for p in problems))

    def test_id_must_match_file(self) -> None:
        write(self.fx.root, "research/contexts/CTX-OTHER.yaml",
              context("CTX-WRONG", "M0", "[foundation.core]"))
        self.assertTrue(any("must equal 'CTX-OTHER'" in p for p in validate(self.fx.state())))

    def test_blocked_needs_reason_and_active_needs_implementer(self) -> None:
        with self.assertRaises(StateError):
            ops.set_status(self.fx.state(), "CTX-CORE", "blocked")
        ops.set_status(self.fx.state(), "CTX-CORE", "blocked", reason="waiting")
        self.assertEqual(self.fx.state().contexts["CTX-CORE"]["blocked_reason"], "waiting")
        self.assertEqual(validate(self.fx.state()), [])
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.assertIn("context CTX-CORE: active needs an implementer", validate(self.fx.state()))

    def test_evidence_without_sources_or_provenance_is_invalid(self) -> None:
        write(self.fx.root, "research/evidence/EVD-BARE.yaml", """
            kind: Evidence
            id: EVD-BARE
            type: review
            by: codex
            verdict: pass
            sources: []
            supports: []
            """)
        problems = validate(self.fx.state())
        for expected in ("needs at least one source file", "missing commit", "missing command",
                         "a passing review needs tested_inputs"):
            self.assertTrue(any(f"evidence EVD-BARE: {expected}" in p for p in problems), expected)

    def test_evidence_digest_is_sha256sum_of_raw_bytes(self) -> None:
        raw = b'{"passed": 3}\r\n'
        path = self.fx.root / ".imce-evidence/r.json"
        path.parent.mkdir(parents=True)
        path.write_bytes(raw)
        self.fx.proposed_claim()
        ops.add_evidence(self.fx.state(), "EVD-RAW", "build", "ci", "fail", "make",
                         [".imce-evidence/r.json"], [], ["CLM-CORE"])
        recorded = self.fx.state().evidence["EVD-RAW"]["sources"][0]["sha256"]
        self.assertEqual(recorded, hashlib.sha256(raw).hexdigest())
        self.assertEqual(validate(self.fx.state()), [])

    def test_changed_evidence_source_is_reported(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        report = self.fx.root / "research/evidence/files/CTX-CORE/review-1.md"
        original = report.read_text()
        report.write_text(original.replace("Findings: none", "Findings: one"))
        self.assertTrue(any("review-1.md changed" in p for p in validate(self.fx.state())))
        report.write_text(original)
        # Raw run output (lead decision of 2026-12-24, third) is never read:
        # changing or deleting it changes nothing.
        raw = self.fx.root / ".imce-evidence/CTX-CORE/tests-1.json"
        raw.write_text('{"passed": 2}')
        self.assertEqual(validate(self.fx.state()), [])
        raw.unlink()
        self.assertEqual(validate(self.fx.state()), [])

    def test_claim_dependencies_must_exist_and_be_acyclic(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        path.write_text(path.read_text() + "depends_on: [CLM-CORE, CLM-NONE]\n")
        problems = validate(self.fx.state())
        self.assertIn("claim CLM-CORE: unknown dependency CLM-NONE", problems)
        self.assertTrue(any("claims: dependency cycle" in p for p in problems))
        self.assertTrue(ops.claim_staleness(self.fx.state(), "CLM-CORE"))


class LifecycleTests(FixtureCase):
    def test_scheduler_starts_only_contexts_with_sound_inputs(self) -> None:
        work = ops.ready_contexts(self.fx.state())
        self.assertEqual([(w["action"], w["context"]) for w in work], [("start", "CTX-CORE")])

    def test_glue_refuses_without_claims(self) -> None:
        ops.set_status(self.fx.state(), "CTX-CORE", "active", implementer="claude")
        with self.assertRaises(StateError) as caught:
            ops.glue(self.fx.state(), "CTX-CORE")
        message = str(caught.exception)
        self.assertIn("acceptance A1 has no verified, fresh claim", message)
        self.assertIn("output core does not exist", message)
        self.assertIn("no passing review evidence", message)

    def test_review_is_required_even_if_not_listed(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text() + "required_evidence: [test]\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active", implementer="claude")
        self.assertIn("no passing review evidence", ops.glue_blockers(self.fx.state(), "CTX-CORE"))

    def test_changed_output_outside_claim_inputs_is_detected(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text().replace("paths: [core]", "paths: [core, core2]"))
        write(self.fx.root, "core2/x.h", "// a\n")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "core2/x.h", "// changed after the review\n")
        self.assertTrue(any(b.startswith("no independent accepting review of the current subject")
                            for b in ops.glue_blockers(self.fx.state(), "CTX-CORE")))
        for name in ("claims/CLM-CORE.yaml", "evidence/EVD-CORE-TEST-1.yaml",
                     "evidence/EVD-CORE-REVIEW-1.yaml", "evidence/files/CTX-CORE/review-1.md"):
            (self.fx.root / "research" / name).unlink()
        (self.fx.root / ".imce-evidence/CTX-CORE/tests-1.json").unlink()
        ops.set_status(self.fx.state(), "CTX-CORE", "planned")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2",
                        reviewed=["core", "core2"])
        ops.glue(self.fx.state(), "CTX-CORE")
        write(self.fx.root, "core2/x.h", "// b\n")
        self.assertIn("CTX-CORE: output core2 changed since gluing",
                      ops.context_health(self.fx.state(), "CTX-CORE"))
        self.assertNotIn("CTX-TIME", [w["context"] for w in ops.ready_contexts(self.fx.state())])

    def test_refuted_dependency_makes_claim_stale(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "research/claims/CLM-BASE.yaml", """
            kind: Claim
            id: CLM-BASE
            context: CTX-CORE
            acceptance: A1
            statement: Base.
            status: refuted
            """)
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        path.write_text(path.read_text() + "depends_on: [CLM-BASE]\n")
        self.assertIn("dependency CLM-BASE is refuted",
                      ops.claim_staleness(self.fx.state(), "CLM-CORE"))

    def test_empty_cover_never_passes(self) -> None:
        state = self.fx.state()
        state.covers["COV-M0"]["requirements"] = {}
        self.assertFalse(ops.cover_report(state, "COV-M0")["passed"])

    def test_lane_limit_stops_new_starts(self) -> None:
        write(self.fx.root, "research/contexts/CTX-B.yaml",
              context("CTX-B", "M0", "[foundation.core]", outputs="[b]"))
        write(self.fx.root, "research/contexts/CTX-C.yaml",
              context("CTX-C", "M0", "[foundation.core]", outputs="[c]"))
        cov = self.fx.root / "research/covers/COV-M0.yaml"
        cov.write_text(cov.read_text().replace("[CTX-CORE]", "[CTX-CORE, CTX-B, CTX-C]"))
        self.assertEqual({w["context"] for w in ops.ready_contexts(self.fx.state(), ["CTX-B"])},
                         {"CTX-C", "CTX-CORE"})
        self.assertEqual(ops.ready_contexts(self.fx.state(), ["CTX-B", "CTX-C"]), [])

    def test_self_review_is_refused(self) -> None:
        with self.assertRaises(StateError) as caught:
            self.fx.deliver("CTX-CORE", "core", "double", "claude", "claude")
        self.assertIn("by the implementer claude is not independent", str(caught.exception))

    def test_review_alone_cannot_discharge_an_acceptance_item(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(path.read_text())
        data["evidence"] = ["EVD-CORE-REVIEW-1"]
        path.write_text(yaml.safe_dump(data))
        self.assertIn("claim CLM-CORE: verified without passing non-review evidence",
                      validate(self.fx.state()))

    def test_full_lifecycle_and_cover(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        manifest = ops.glue(self.fx.state(), "CTX-CORE")
        data = json.loads(manifest.read_text(encoding="utf-8"))
        self.assertEqual(data["context"], "CTX-CORE")
        self.assertIn("CLM-CORE", data["claims"])
        state = self.fx.state()
        self.assertEqual(state.contexts["CTX-CORE"]["status"], "glued")
        self.assertEqual(validate(state), [])
        self.assertFalse(ops.cover_report(state, "COV-M0")["passed"])  # no whole-tree result
        self.fx.gate_result("M0")
        state = self.fx.state()
        self.assertTrue(ops.cover_report(state, "COV-M0")["passed"])
        self.assertFalse(ops.cover_report(state, "COV-M1")["passed"])
        self.assertEqual([w["context"] for w in ops.ready_contexts(state)], ["CTX-TIME"])

    def test_gate_fails_when_evidence_disappears(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        (self.fx.root / "research/claims/CLM-CORE.yaml").unlink()
        state = self.fx.state()
        report = ops.cover_report(state, "COV-M0")
        self.assertFalse(report["passed"])
        self.assertTrue(any("missing" in p for p in report["problems"]["CTX-CORE"]))
        self.assertEqual(ops.ready_contexts(state)[0]["action"], "reverify")
        self.assertNotIn("CTX-TIME", [w["context"] for w in ops.ready_contexts(state)])

    def test_altered_glue_manifest_is_invalid(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        path = ops.glue(self.fx.state(), "CTX-CORE")
        path.write_text(path.read_text().replace('"M0"', '"M1"'))
        self.assertIn("context CTX-CORE: research/glue/CTX-CORE.json was altered",
                      validate(self.fx.state()))

    def test_incompatible_overlap_blocks_glue(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "float", "claude", "codex")
        with self.assertRaises(StateError) as caught:
            ops.glue(self.fx.state(), "CTX-TIME")
        self.assertIn("overlap OVL-CORE-TIME", str(caught.exception))
        for name in ("CLM-TIME",):
            (self.fx.root / f"research/claims/{name}.yaml").unlink()
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-TIME")
        self.fx.gate_result("M0")
        self.fx.gate_result("M1")
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M1")["passed"])

    def test_changed_output_makes_claim_stale_and_reschedules(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        write(self.fx.root, "core/extra.h", "// changed\n")
        state = self.fx.state()
        self.assertEqual(ops.stale_claims(state), {"CLM-CORE": ["core"]})
        self.assertIn("CTX-CORE: output core changed since gluing",
                      ops.context_health(state, "CTX-CORE"))
        self.assertEqual(ops.ready_contexts(state)[0]["action"], "reverify")
        self.assertNotIn("CTX-TIME", [w["context"] for w in ops.ready_contexts(state)])
        self.assertFalse(ops.cover_report(state, "COV-M0")["passed"])

    def test_reseal_after_code_change_is_refused(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "core/extra.h", "// changed after the test run\n")
        with self.assertRaises(StateError) as caught:
            ops.seal_claim(self.fx.state(), "CLM-CORE")
        self.assertIn("changed since EVD-CORE-TEST-1", str(caught.exception))

    def test_changed_statement_acceptance_or_inputs_make_claim_stale(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        original = path.read_text()
        path.write_text(original.replace("CTX-CORE works.", "CTX-CORE works fast."))
        self.assertIn("claim, context or evidence definition",
                      ops.claim_staleness(self.fx.state(), "CLM-CORE"))
        path.write_text(original.replace("inputs:\n- core", "inputs: []"))
        self.assertTrue(ops.claim_staleness(self.fx.state(), "CLM-CORE"))

    def test_changed_context_definition_makes_claim_stale(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text().replace("It works.", "It works well."))
        self.assertIn("claim, context or evidence definition",
                      ops.claim_staleness(self.fx.state(), "CLM-CORE"))

    def test_status_change_changes_no_hash(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        before = hash_path(self.fx.root, "research/contexts")
        ops.set_status(self.fx.state(), "CTX-CORE", "review")
        self.assertEqual(hash_path(self.fx.root, "research/contexts"), before)
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), [])

    def test_taken_nodes_and_overlapping_outputs_are_skipped(self) -> None:
        write(self.fx.root, "research/contexts/CTX-CORE2.yaml",
              context("CTX-CORE2", "M0", "[foundation.core]", outputs="[core/sub]"))
        cov = self.fx.root / "research/covers/COV-M0.yaml"
        cov.write_text(cov.read_text().replace("[CTX-CORE]", "[CTX-CORE, CTX-CORE2]"))
        self.assertEqual(len(ops.ready_contexts(self.fx.state())), 2)
        self.assertEqual(ops.ready_contexts(self.fx.state(), ["CTX-CORE"]), [])

    def test_critical_path_and_status_page(self) -> None:
        days, chain, _ = ops.remaining_critical_path(self.fx.state())
        self.assertEqual((days, chain), (4.0, ["CTX-CORE", "CTX-TIME"]))
        page = ops.status_markdown(self.fx.state())
        self.assertIn("| M0  | 2026-12-20 | COV-M0 | 0/1 | no |", page)
        self.assertIn("CTX-CORE → CTX-TIME", page)


class RoundThreeTests(FixtureCase):
    """Regressions for the third independent review of CTX-OS."""

    def unlink(self, *names: str) -> None:
        for name in names:
            (self.fx.root / "research" / name).unlink()

    def test_later_return_blocks_glue(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        subject = ops.review_subject(self.fx.state(), "CTX-CORE")
        write(self.fx.root, "research/evidence/files/CTX-CORE/review-late.md",
              f"SUBJECT: {subject}\nFound a bug.\n\nVERDICT: return\n")
        ops.add_evidence(self.fx.state(), "EVD-CORE-REVIEW-LATE", "review", "codex", "fail",
                         "codex exec", ["research/evidence/files/CTX-CORE/review-late.md"],
                         ["core"], ["CLM-CORE"])
        self.assertIn("the latest review EVD-CORE-REVIEW-LATE returned the work",
                      ops.glue_blockers(self.fx.state(), "CTX-CORE"))

    def test_changed_acceptance_text_needs_new_evidence(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text().replace("It works.", "It works on the GPU."))
        self.assertIn("specification since EVD-CORE-TEST-1",
                      ops.claim_staleness(self.fx.state(), "CLM-CORE"))
        with self.assertRaises(StateError) as caught:
            ops.seal_claim(self.fx.state(), "CLM-CORE")
        self.assertIn("was produced for another statement", str(caught.exception))

    def test_review_report_cannot_be_a_test_result(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        evd = self.fx.root / "research/evidence/EVD-CORE-TEST-1.yaml"
        data = yaml.safe_load(evd.read_text())
        review = "research/evidence/files/CTX-CORE/review-1.md"
        data["sources"] = [{"path": review, "sha256": hash_path(self.fx.root, review)}]
        evd.write_text(yaml.safe_dump(data))
        self.assertIn(f"evidence EVD-CORE-TEST-1: cites review report {review} as a result",
                      validate(self.fx.state()))

    def test_resealed_claim_after_glue_is_detected(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(path.read_text())
        data["input_hashes"]["claim"] = "0" * 64
        path.write_text(yaml.safe_dump(data))
        self.assertIn("CTX-CORE: claim CLM-CORE changed since gluing",
                      ops.context_health(self.fx.state(), "CTX-CORE"))

    def test_reglued_prerequisite_needs_new_downstream_evidence(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-TIME")
        write(self.fx.root, "core/more.h", "// new\n")
        self.unlink("claims/CLM-CORE.yaml")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-CORE")
        state = self.fx.state()
        # The re-glue changed what CTX-CORE exports (core/more.h), so its
        # consumer must produce its results again (P1 keeps this).
        self.assertIn("CTX-TIME: an input's exports changed since gluing (or it lost its "
                      "manifest)", ops.context_health(state, "CTX-TIME"))
        ops.set_status(state, "CTX-TIME", "active")
        blockers = ops.glue_blockers(self.fx.state(), "CTX-TIME")
        self.assertTrue(any("other input exports" in b for b in blockers), blockers)

    def test_cover_needs_every_member_of_its_gate(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.gate_result("M0")
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M0")["passed"])
        write(self.fx.root, "research/contexts/CTX-B.yaml",
              context("CTX-B", "M0", "[foundation.core]", outputs="[b]"))
        report = ops.cover_report(self.fx.state(), "COV-M0")
        self.assertEqual(report["missing_members"], ["CTX-B"])
        self.assertFalse(report["passed"])
        root = ["--root", str(self.fx.root)]
        self.assertEqual(quiet(main, root + ["cover", "M0"]), 1)

    def test_unordered_overlapping_outputs_are_invalid(self) -> None:
        write(self.fx.root, "research/contexts/CTX-B.yaml",
              context("CTX-B", "M0", "[foundation.core]", outputs="[core/b]"))
        cov = self.fx.root / "research/covers/COV-M0.yaml"
        cov.write_text(cov.read_text().replace("[CTX-CORE]", "[CTX-CORE, CTX-B]"))
        self.assertIn("contexts CTX-CORE and CTX-B: outputs core and core/b overlap but "
                      "neither node is an input of the other", validate(self.fx.state()))

    def test_paths_must_be_in_normal_form(self) -> None:
        write(self.fx.root, "research/contexts/CTX-CORE.yaml",
              context("CTX-CORE", "M0", "[foundation.core]", outputs="[./NOTICE]"))
        self.assertIn("context CTX-CORE: path './NOTICE' must be repository-relative and "
                      "in normal form", validate(self.fx.state()))

    def test_rejected_evidence_leaves_no_record(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "research/evidence/files/r.md", "VERDICT: return\n")
        with self.assertRaises(StateError):
            ops.add_evidence(self.fx.state(), "EVD-X", "review", "codex", "pass", "codex",
                             ["research/evidence/files/r.md"], ["core"], ["CLM-CORE"])
        self.assertFalse((self.fx.root / "research/evidence/EVD-X.yaml").exists())

    def test_duplicate_module_and_unknown_table_row(self) -> None:
        write(self.fx.root, "docs/architecture/modules.csv",
              MODULES + "kernels.time,kernels,baseline,foundation.core,Steppers\n")
        write(self.fx.root, "docs/architecture/README.md",
              README + "| `engine.ghost` | baseline | none | Ghost |\n")
        problems = validate(self.fx.state())
        self.assertIn("modules.csv: duplicate module kernels.time", problems)
        self.assertIn("docs/architecture/README.md: module engine.ghost is not in modules.csv",
                      problems)


class RoundFourTests(FixtureCase):
    """Regressions for the fourth independent review of CTX-OS."""

    def glue_core(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")

    def test_passing_evidence_needs_sound_prerequisites(self) -> None:
        self.glue_core()
        write(self.fx.root, "core/api.json", '{"precision": "quad"}')  # uncommitted edit
        with self.assertRaises(StateError) as caught:
            self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        self.assertIn("input CTX-CORE: output core changed since gluing", str(caught.exception))

    def test_resealed_dependency_makes_consumer_stale(self) -> None:
        self.glue_core()
        write(self.fx.root, "time/api.json", '{"precision": "double"}')
        ops.set_status(self.fx.state(), "CTX-TIME", "active", implementer="claude")
        write(self.fx.root, "research/claims/CLM-TIME.yaml", """
            kind: Claim
            id: CLM-TIME
            context: CTX-TIME
            acceptance: A1
            statement: Time works.
            status: proposed
            inputs: [time]
            depends_on: [CLM-CORE]
            evidence: [EVD-TIME-TEST]
            """)
        write(self.fx.root, ".imce-evidence/t.json", '{"passed": 1}')
        ops.add_evidence(self.fx.state(), "EVD-TIME-TEST", "test", "ci", "pass", "ctest",
                         [".imce-evidence/t.json"], ["time"], ["CLM-TIME"])
        path = self.fx.root / "research/claims/CLM-TIME.yaml"
        path.write_text(path.read_text().replace("status: proposed", "status: verified"))
        ops.seal_claim(self.fx.state(), "CLM-TIME")
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-TIME"), [])
        dep = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(dep.read_text())
        data["input_hashes"]["core"] = "1" * 64
        dep.write_text(yaml.safe_dump(data))
        self.assertIn("specification since EVD-TIME-TEST",
                      ops.claim_staleness(self.fx.state(), "CLM-TIME"))

    def test_content_in_a_planned_later_path_blocks_glue(self) -> None:
        path = self.fx.root / "research/contexts/CTX-TIME.yaml"
        path.write_text(path.read_text().replace("paths: [time]", "paths: [core/time]"))
        write(self.fx.root, "core/time/early.h", "// written by the earlier node\n")
        with self.assertRaises(StateError) as caught:
            self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        expected = "output core has content in core/time, which belongs to the planned node CTX-TIME"
        self.assertIn(expected, str(caught.exception))
        self.assertIn(expected, ops.glue_blockers(self.fx.state(), "CTX-CORE"))

    def test_later_node_may_not_contain_an_earlier_output(self) -> None:
        path = self.fx.root / "research/contexts/CTX-TIME.yaml"
        path.write_text(path.read_text().replace("paths: [time]", "paths: [core, time]"))
        self.assertIn("context CTX-TIME: output core contains output core of the earlier node "
                      "CTX-CORE; extend it in a subdirectory", validate(self.fx.state()))

    def test_simultaneous_return_wins(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        subject = ops.review_subject(self.fx.state(), "CTX-CORE")
        write(self.fx.root, "research/evidence/files/late.md",
              f"SUBJECT: {subject}\nBug.\n\nVERDICT: return\n")
        ops.add_evidence(self.fx.state(), "EVD-A-RETURN", "review", "codex", "fail", "codex",
                         ["research/evidence/files/late.md"], ["core"], ["CLM-CORE"])
        stamp = self.fx.state().evidence["EVD-CORE-REVIEW-1"]["recorded_at"]
        evd = self.fx.root / "research/evidence/EVD-A-RETURN.yaml"
        data = yaml.safe_load(evd.read_text())
        data["recorded_at"] = stamp
        evd.write_text(yaml.safe_dump(data))
        self.assertIn("the latest review EVD-A-RETURN returned the work",
                      ops.glue_blockers(self.fx.state(), "CTX-CORE"))

    def test_acceptance_added_after_review_needs_a_new_review(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text() + "  - id: A2\n    text: It is fast.\n")
        blockers = ops.glue_blockers(self.fx.state(), "CTX-CORE")
        self.assertTrue(any(b.startswith("no independent accepting review") for b in blockers))

    def test_one_report_is_recorded_once_and_never_as_a_result(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        report = "research/evidence/files/CTX-CORE/review-1.md"
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-AGAIN", "review", "codex", "pass", "codex",
                             [report], ["core"], ["CLM-CORE"])
        self.assertIn("the same report is already recorded as EVD-CORE-REVIEW-1",
                      str(caught.exception))
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-FAKE", "test", "ci", "pass", "ctest",
                             ["./" + report], ["core"], ["CLM-CORE"])
        self.assertIn("cites review report", str(caught.exception))
        self.assertFalse((self.fx.root / "research/evidence/EVD-FAKE.yaml").exists())

    def test_release_cover_rechecks_earlier_gates(self) -> None:
        self.glue_core()
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-TIME")
        self.fx.gate_result("M0")
        self.fx.gate_result("M1")
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M1")["passed"])
        cov = self.fx.root / "research/covers/COV-M0.yaml"
        cov.write_text(cov.read_text().replace("required_overlaps: []",
                                               "required_overlaps: [OVL-CORE-TIME]"))
        write(self.fx.root, "research/overlaps/OVL-CORE-TIME.yaml", """
            kind: Overlap
            id: OVL-CORE-TIME
            left: CTX-CORE
            right: CTX-TIME
            checks:
              - {id: never, type: file_exists, file: missing.txt}
            """)
        report = ops.cover_report(self.fx.state(), "COV-M1")
        self.assertEqual(report["earlier_gates_failing"], ["M0"])
        self.assertFalse(report["passed"])

    def test_full_lanes_take_no_work_at_all(self) -> None:
        self.glue_core()
        write(self.fx.root, "core/more.h", "// change\n")
        state = self.fx.state()
        self.assertEqual(ops.ready_contexts(state)[0]["action"], "reverify")
        self.assertEqual(ops.ready_contexts(state, ["X1", "X2"]), [])

    def test_dot_output_and_duplicate_rows_are_invalid(self) -> None:
        write(self.fx.root, "research/contexts/CTX-CORE.yaml",
              context("CTX-CORE", "M0", "[foundation.core]", outputs="['.']"))
        write(self.fx.root, "docs/architecture/README.md",
              README + "| `kernels.time` | baseline | none | Other |\n")
        problems = validate(self.fx.state())
        self.assertIn("context CTX-CORE: path '.' must be repository-relative and in normal form",
                      problems)
        self.assertIn("docs/architecture/README.md: 2 table rows for kernels.time", problems)


class RoundFiveTests(FixtureCase):
    """Regressions for the fifth independent review of CTX-OS."""

    def test_passing_result_needs_fresh_claim_dependencies(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        write(self.fx.root, "time/api.json", '{"precision": "double"}')
        ops.set_status(self.fx.state(), "CTX-TIME", "active", implementer="claude")
        write(self.fx.root, "research/claims/CLM-TIME.yaml", """
            kind: Claim
            id: CLM-TIME
            context: CTX-TIME
            acceptance: A1
            statement: Time works.
            status: proposed
            inputs: [time]
            depends_on: [CLM-CORE]
            """)
        dep = self.fx.root / "research/claims/CLM-CORE.yaml"
        dep.write_text(dep.read_text().replace("statement: CTX-CORE works.",
                                               "statement: CTX-CORE works now."))
        write(self.fx.root, ".imce-evidence/t.json", '{"passed": 1}')
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-TIME-TEST", "test", "ci", "pass", "ctest",
                             [".imce-evidence/t.json"], ["time"], ["CLM-TIME"])
        self.assertIn("claim dependency CLM-CORE is not verified and fresh", str(caught.exception))

    def test_review_without_claims_is_refused(self) -> None:
        write(self.fx.root, "research/evidence/files/r.md", "VERDICT: return\n")
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-R", "review", "codex", "fail", "codex",
                             ["research/evidence/files/r.md"], ["core"], [])
        self.assertIn("must name the claims", str(caught.exception))

    def test_new_result_needs_a_new_review_only_when_the_content_changed(self) -> None:
        # P7 (lead decision of 2026-12-23): reviews judge content, not reruns.
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, ".imce-evidence/CTX-CORE/extra.json", '{"passed": 9}')
        ops.add_evidence(self.fx.state(), "EVD-CORE-EXTRA", "test", "ci", "pass", "ctest",
                         [".imce-evidence/CTX-CORE/extra.json"], ["core"], ["CLM-CORE"])
        blockers = ops.glue_blockers(self.fx.state(), "CTX-CORE")
        self.assertFalse(any(b.startswith("no independent accepting review") for b in blockers),
                         blockers)
        write(self.fx.root, "core/more.h", "// new\n")
        blockers = ops.glue_blockers(self.fx.state(), "CTX-CORE")
        self.assertTrue(any(b.startswith("no independent accepting review") for b in blockers))

    def test_review_must_cover_every_output(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text().replace("paths: [core]", "paths: [core, core2]"))
        write(self.fx.root, "core2/x.h", "// a\n")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        blockers = ops.glue_blockers(self.fx.state(), "CTX-CORE")
        self.assertTrue(any(b.startswith("no independent accepting review") for b in blockers))

    def test_later_failure_blocks_the_claim(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, ".imce-evidence/CTX-CORE/regression.json", '{"failed": 1}')
        ops.add_evidence(self.fx.state(), "EVD-CORE-REGRESSION", "test", "ci", "fail", "ctest",
                         [".imce-evidence/CTX-CORE/regression.json"], [], ["CLM-CORE"])
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"),
                         ["EVD-CORE-REGRESSION"])
        with self.assertRaises(StateError):
            ops.seal_claim(self.fx.state(), "CLM-CORE")
        self.assertTrue(any("unresolved failing results" in b
                            for b in ops.glue_blockers(self.fx.state(), "CTX-CORE")))

    def test_results_live_under_evidence_files(self) -> None:
        write(self.fx.root, "core/api.json", "{}")
        self.fx.proposed_claim()
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-SRC", "build", "ci", "fail", "make",
                             ["core/api.json"], [], ["CLM-CORE"])
        self.assertIn("raw output is saved under .imce-evidence/", str(caught.exception))

    def test_malformed_evidence_id_is_refused(self) -> None:
        write(self.fx.root, ".imce-evidence/x.txt", "x\n")
        self.fx.proposed_claim()
        for bad in ("evd-typo", "EVD-OK\n"):
            with self.assertRaises(StateError):
                ops.add_evidence(self.fx.state(), bad, "build", "ci", "fail", "make",
                                 [".imce-evidence/x.txt"], [], ["CLM-CORE"])

    def test_repairs_start_upstream(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-TIME")
        write(self.fx.root, "core/more.h", "// change\n")
        write(self.fx.root, "time/more.h", "// change\n")
        self.assertEqual([(w["action"], w["context"]) for w in ops.ready_contexts(self.fx.state())],
                         [("reverify", "CTX-CORE")])


class RoundSixTests(FixtureCase):
    """Regressions for the sixth independent review of CTX-OS."""

    def time_claim(self, depends: str = "[CLM-CORE]") -> None:
        write(self.fx.root, "time/api.json", '{"precision": "double"}')
        ops.set_status(self.fx.state(), "CTX-TIME", "active", implementer="claude")
        write(self.fx.root, "research/claims/CLM-TIME.yaml", f"""
            kind: Claim
            id: CLM-TIME
            context: CTX-TIME
            acceptance: A1
            statement: Time works.
            status: proposed
            inputs: [time]
            depends_on: {depends}
            evidence: [EVD-TIME-TEST]
            """)

    def test_failing_dependency_makes_consumer_stale(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.time_claim()
        write(self.fx.root, ".imce-evidence/t.json", '{"passed": 1}')
        ops.add_evidence(self.fx.state(), "EVD-TIME-TEST", "test", "ci", "pass", "ctest",
                         [".imce-evidence/t.json"], ["time"], ["CLM-TIME"])
        path = self.fx.root / "research/claims/CLM-TIME.yaml"
        path.write_text(path.read_text().replace("status: proposed", "status: verified"))
        ops.seal_claim(self.fx.state(), "CLM-TIME")
        write(self.fx.root, ".imce-evidence/CTX-CORE/bad.json", '{"failed": 1}')
        ops.add_evidence(self.fx.state(), "EVD-CORE-BAD", "test", "ci", "fail", "ctest -R x",
                         [".imce-evidence/CTX-CORE/bad.json"], [], ["CLM-CORE"])
        self.assertIn("dependency CLM-CORE has unresolved failing results",
                      ops.claim_staleness(self.fx.state(), "CLM-TIME"))

    def test_claim_dependency_must_come_from_an_input(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        write(self.fx.root, "research/claims/CLM-TIME.yaml", """
            kind: Claim
            id: CLM-TIME
            context: CTX-TIME
            acceptance: A1
            statement: Time works.
            status: proposed
            """)
        path.write_text(path.read_text() + "depends_on: [CLM-TIME]\n")
        self.assertIn("claim CLM-CORE: dependency CLM-TIME belongs to CTX-TIME, which is not an "
                      "input of CTX-CORE", validate(self.fx.state()))

    def test_only_a_rerun_of_the_same_command_resolves_a_failure(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        files = ".imce-evidence/CTX-CORE/"
        write(self.fx.root, files + "gpu.json", '{"failed": 1}')
        ops.add_evidence(self.fx.state(), "EVD-CORE-GPU", "device", "ci", "fail", "ctest -L gpu",
                         [files + "gpu.json"], [], ["CLM-CORE"])
        write(self.fx.root, files + "cpu.json", '{"passed": 4}')
        ops.add_evidence(self.fx.state(), "EVD-CORE-CPU", "test", "ci", "pass", "ctest",
                         [files + "cpu.json"], ["core"], ["CLM-CORE"])
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), ["EVD-CORE-GPU"])

    def test_executable_bit_is_content(self) -> None:
        write(self.fx.root, "core/run", "#!/bin/sh\n")
        before = hash_path(self.fx.root, "core")
        (self.fx.root / "core/run").chmod(0o755)
        self.assertNotEqual(hash_path(self.fx.root, "core"), before)

    def test_value_is_needs_a_defined_typed_value(self) -> None:
        for raw, expected in (("null", None), ("[]", []), ("[false]", [0])):
            write(self.fx.root, "a.json", f'{{"v": {raw}}}')
            self.assertEqual(ops.run_check(self.fx.state(), {
                "id": "v", "type": "value_is", "file": "a.json", "pointer": "/v",
                "value": expected})[0], "fail", raw)


class RoundSevenTests(FixtureCase):
    """Regressions for the seventh independent review of CTX-OS."""

    def test_failure_is_resolved_only_in_its_configuration(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        files = ".imce-evidence/CTX-CORE/"
        write(self.fx.root, files + "clang.json", '{"failed": 1}')
        ops.add_evidence(self.fx.state(), "EVD-CORE-CLANG", "build", "ci", "fail", "$CXX -c x.cc",
                         [files + "clang.json"], [], ["CLM-CORE"], config="clang-21")
        write(self.fx.root, files + "gcc.json", '{"passed": 1}')
        ops.add_evidence(self.fx.state(), "EVD-CORE-GCC", "build", "ci", "pass", "$CXX -c x.cc",
                         [files + "gcc.json"], ["core"], ["CLM-CORE"], config="gcc-15")
        self.fx.stamp("EVD-CORE-CLANG", "2026-01-01T00:00:01+00:00")
        self.fx.stamp("EVD-CORE-GCC", "2026-01-01T00:00:02+00:00")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"),
                         ["EVD-CORE-CLANG"])

    def test_nested_build_directories_and_links_are_content(self) -> None:
        write(self.fx.root, "core/tests/build/probe.h", "int a;\n")
        before = hash_path(self.fx.root, "core")
        write(self.fx.root, "core/tests/build/probe.h", "int b;\n")
        self.assertNotEqual(hash_path(self.fx.root, "core"), before)
        before = hash_path(self.fx.root, "core")
        (self.fx.root / "core/link").symlink_to("tests")
        self.assertNotEqual(hash_path(self.fx.root, "core"), before)

    def test_claims_of_one_node_do_not_depend_on_each_other(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "research/claims/CLM-CORE-B.yaml", """
            kind: Claim
            id: CLM-CORE-B
            context: CTX-CORE
            acceptance: A1
            statement: More.
            status: proposed
            depends_on: [CLM-CORE]
            """)
        self.assertIn("claim CLM-CORE-B: dependency CLM-CORE is a claim of the same node; "
                      "claims of one node are verified together", validate(self.fx.state()))

    def test_digest_syntax_is_exact(self) -> None:
        digest = "a" * 64
        write(self.fx.root, "a.json", json.dumps({"d": digest + "\n"}))
        write(self.fx.root, "b.json", json.dumps({"d": digest + "\n"}))
        self.assertEqual(ops.run_check(self.fx.state(), {
            "id": "d", "type": "value_equal", "format": "sha256",
            "left": {"file": "a.json", "pointer": "/d"},
            "right": {"file": "b.json", "pointer": "/d"}})[0], "fail")


class IntegrationTests(FixtureCase):
    """OS.md, ownership of outputs: an extension owns its subdirectory and
    must prove the aggregate with an integration result; the earlier node
    is not invalidated by its extensions."""

    def setUp(self) -> None:
        super().setUp()
        path = self.fx.root / "research/contexts/CTX-TIME.yaml"
        path.write_text(path.read_text().replace("paths: [time]", "paths: [core/time]"))
        ovl = self.fx.root / "research/overlaps/OVL-CORE-TIME.yaml"
        ovl.write_text(ovl.read_text().replace("file: time/api.json", "file: core/time/api.json"))
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")

    def test_earlier_node_stays_sound_when_extended(self) -> None:
        write(self.fx.root, "core/time/api.json", '{"precision": "double"}')
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])

    def test_extension_needs_an_integration_result(self) -> None:
        self.fx.deliver("CTX-TIME", "core/time", "double", "claude", "codex")
        self.assertIn("output core/time extends core of CTX-CORE: cite a fresh passing "
                      "integration result with --tested core",
                      ops.glue_blockers(self.fx.state(), "CTX-TIME"))

    def test_integration_result_glues_and_ignores_unrelated_siblings(self) -> None:
        self.fx.deliver("CTX-TIME", "core/time", "double", "claude", "codex",
                        tested=["core", "core/time"], reviewed=["core", "core/time"])
        ops.glue(self.fx.state(), "CTX-TIME")
        self.fx.gate_result("M0")
        self.fx.gate_result("M1")
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M1")["passed"])
        write(self.fx.root, "core/sibling/x.h", "// a sibling's later extension\n")
        write(self.fx.root, "research/contexts/CTX-SIB.yaml",
              context("CTX-SIB", "M1", "[kernels.time]", inputs="[CTX-CORE]",
                      outputs="[core/sibling]"))
        cov = self.fx.root / "research/covers/COV-M1.yaml"
        cov.write_text(cov.read_text().replace("[CTX-TIME]", "[CTX-TIME, CTX-SIB]"))
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-TIME"), [])
        write(self.fx.root, "core/api2.json", '{"x": 1}')  # the earlier node changes
        self.assertTrue(ops.claim_staleness(self.fx.state(), "CLM-TIME"))


class RoundEightTests(FixtureCase):
    """Regressions for the eighth independent review of CTX-OS."""

    def test_gate_latches_on_a_whole_tree_pass(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.gate_result("M0", verdict="fail")
        self.fx.stamp(self.fx.gate_ids("M0")[0], "2026-01-01T00:00:00+00:00")
        self.assertFalse(ops.cover_report(self.fx.state(), "COV-M0")["passed"])
        self.fx.gate_result("M0")
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M0")["passed"])
        # Since the repair of 2026-12-23 (P5) the pass latches M0: a later
        # change to the combined tree, here an extension that merges in,
        # leaves it passed; the next gate's whole-tree run, on the changed
        # tree, finds any regression.
        latch = ops.cover_report(self.fx.state(), "COV-M0")["integration"]
        write(self.fx.root, "core/ext/added.h", "// merged from a parallel branch\n")
        report = ops.cover_report(self.fx.state(), "COV-M0")
        self.assertEqual(report["integration"], latch)
        self.assertEqual(ops.gate_results(self.fx.state(), "M0"), [])  # none on this tree

    def test_scheduler_offers_the_gate_run_once_all_members_are_glued(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        work = ops.ready_contexts(self.fx.state())
        self.assertEqual((work[0]["action"], work[0]["context"]), ("gate", "M0"))
        self.fx.gate_result("M0")
        self.assertNotIn("gate", [w["action"] for w in ops.ready_contexts(self.fx.state())])

    def test_a_gate_result_names_no_claim(self) -> None:
        self.fx.proposed_claim()
        write(self.fx.root, ".imce-evidence/g.json", "{}")
        with self.assertRaises(StateError):
            ops.add_evidence(self.fx.state(), "EVD-G", "test", "ci", "pass", "ctest",
                             [".imce-evidence/g.json"], [], ["CLM-CORE"], gate="M0")

    def test_an_outdated_pass_does_not_resolve_a_failure(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        files = ".imce-evidence/CTX-CORE/"
        write(self.fx.root, files + "c1.json", '{"failed": 1}')
        ops.add_evidence(self.fx.state(), "EVD-CORE-C1", "build", "ci", "fail", "cc",
                         [files + "c1.json"], [], ["CLM-CORE"], config="clang-21")
        write(self.fx.root, files + "c2.json", '{"passed": 1}')
        ops.add_evidence(self.fx.state(), "EVD-CORE-C2", "build", "ci", "pass", "cc",
                         [files + "c2.json"], ["core"], ["CLM-CORE"], config="clang-21")
        for evd_id, stamp in (("EVD-CORE-C1", "2026-01-01T00:00:01+00:00"),
                              ("EVD-CORE-C2", "2026-01-01T00:00:02+00:00")):
            path = self.fx.root / f"research/evidence/{evd_id}.yaml"
            data = yaml.safe_load(path.read_text())
            data["recorded_at"] = stamp
            path.write_text(yaml.safe_dump(data))
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        write(self.fx.root, "core/api.json", '{"precision": "quad"}')
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), ["EVD-CORE-C1"])

    def test_a_named_link_is_hashed_as_a_link(self) -> None:
        write(self.fx.root, "core/run.py", "print(1)\n")
        (self.fx.root / "tool").symlink_to("core/run.py")
        self.assertNotEqual(hash_path(self.fx.root, "tool"), hash_path(self.fx.root, "core/run.py"))

    def test_nested_node_modules_fixture_is_content(self) -> None:
        write(self.fx.root, "core/tests/fixtures/node_modules/m.js", "1\n")
        before = hash_path(self.fx.root, "core")
        write(self.fx.root, "core/tests/fixtures/node_modules/m.js", "2\n")
        self.assertNotEqual(hash_path(self.fx.root, "core"), before)

    def test_failing_overlap_with_an_unglued_partner_does_not_block(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "single", "claude", "codex")
        write(self.fx.root, "time/api.json", '{"precision": "double"}')
        self.assertFalse(any(b.startswith("overlap") for b in
                             ops.glue_blockers(self.fx.state(), "CTX-CORE")))


class RoundNineTests(FixtureCase):
    """Regressions for the ninth independent review of CTX-OS."""

    def setUp(self) -> None:
        super().setUp()
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")

    def test_a_later_failure_does_not_reopen_a_latched_gate(self) -> None:
        # P5: a gate that passed stays passed; the next gate's run finds a
        # regression and `gate-repair` mends it there.
        self.fx.gate_result("M0")
        self.fx.stamp(self.fx.gate_ids("M0")[0], "2026-01-01T00:00:00+00:00")
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M0")["passed"])
        self.fx.gate_result("M0", verdict="fail")
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M0")["passed"])
        self.assertNotIn("M0", [w["context"] for w in ops.ready_contexts(self.fx.state())])
        self.fx.gate_result("M1", verdict="fail")
        work = ops.ready_contexts(self.fx.state())
        self.assertEqual((work[0]["action"], work[0]["context"]), ("gate-repair", "M1"))

    def test_a_same_second_failure_wins(self) -> None:
        # The last gate (the release) keeps the rule of the latest run.
        self.fx.gate_result("M1")
        self.fx.gate_result("M1", verdict="fail")
        for evd_id in self.fx.gate_ids("M1"):
            self.fx.stamp(evd_id, "2026-01-01T00:00:00+00:00")
        self.assertIsNone(ops.gate_integration(self.fx.state(), "M1"))

    def test_shared_packaging_inputs_belong_to_the_gate_tree(self) -> None:
        write(self.fx.root, "NOTICE", "v1\n")
        self.fx.gate_result("M1")
        self.assertIsNotNone(ops.gate_integration(self.fx.state(), "M1"))
        write(self.fx.root, "NOTICE", "v2\n")
        self.assertIsNone(ops.gate_integration(self.fx.state(), "M1"))

    def test_the_tree_must_not_change_during_the_run(self) -> None:
        begin = ops.gate_begin(self.fx.state())
        write(self.fx.root, ".imce-evidence/gates/g.json", "{}")
        self.assertEqual(ops.gate_begin(self.fx.state()), begin)  # receipts excluded
        write(self.fx.root, "core/generated.h", "// written by a check\n")
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-GATE-M0-X", "test", "ci", "pass", "ctest",
                             [".imce-evidence/gates/g.json"], [], [], gate="M0",
                             begin=begin)
        self.assertIn("changed since the run began", str(caught.exception))

    def test_a_taken_gate_is_not_offered_again(self) -> None:
        self.assertEqual(ops.ready_contexts(self.fx.state())[0]["context"], "M0")
        self.assertNotIn("M0", [w["context"] for w in ops.ready_contexts(self.fx.state(), ["M0"])])


class RoundTenTests(FixtureCase):
    """Regressions for the tenth independent review of CTX-OS."""

    def test_a_later_node_change_is_in_the_next_run_and_keeps_the_latch(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.gate_result("M0")
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M0")["passed"])
        before = ops.gate_tree_digest(self.fx.state())
        write(self.fx.root, "time/catalog.json", '{"ids": ["direct"]}')  # read by M0's suite
        # The change is in the whole tree the next gate's run tests; M0 stays
        # latched (P5).
        self.assertNotEqual(ops.gate_tree_digest(self.fx.state()), before)
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M0")["passed"])

    def test_one_whole_tree_run_speaks_for_every_gate(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-TIME")
        self.fx.gate_result("M1")
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M1")["passed"])

    def test_a_whole_tree_run_has_one_fixed_input_set(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        begin = ops.gate_begin(self.fx.state())
        write(self.fx.root, ".imce-evidence/gates/run.json", "{}")
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-GATE-M0-Y", "test", "ci", "pass", "ctest",
                             [".imce-evidence/gates/run.json"],
                             [".imce-evidence/gates"], [], gate="M0", begin=begin)
        self.assertIn("one fixed input set", str(caught.exception))

    def test_a_reserved_whole_tree_run_is_not_offered_under_another_gate(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.gate_result("M0", verdict="fail")
        actions = [w["action"] for w in ops.ready_contexts(self.fx.state(), ["M0"])]
        self.assertNotIn("gate-repair", actions)
        self.assertNotIn("gate", actions)


class RoundTwelveTests(FixtureCase):
    """Regressions for the twelfth independent review of CTX-OS."""

    def setUp(self) -> None:
        super().setUp()
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.gate_result("M0")

    def test_result_files_a_suite_reads_belong_to_the_tree(self) -> None:
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M0")["passed"])
        write(self.fx.root, ".imce-evidence/CTX-CORE/heldout.json", '{"group": 7}')
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M0")["passed"])  # raw output
        write(self.fx.root, "research/evidence/files/CTX-CORE/heldout.json", '{"group": 7}')
        self.assertFalse(ops.cover_report(self.fx.state(), "COV-M0")["passed"])

    def test_receipts_glue_manifests_and_logs_do_not_outdate_the_run(self) -> None:
        before = ops.gate_tree_digest(self.fx.state())
        self.fx.gate_result("M0")
        ops.log_event(self.fx.state(), "note", None, note="x")
        write(self.fx.root, "research/glue/CTX-OTHER.json", "{}")
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)


class RoundFourteenTests(FixtureCase):
    """Regressions for the fourteenth independent review of CTX-OS."""

    def test_any_shipped_file_belongs_to_the_tree(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.gate_result("M1")
        self.assertIsNotNone(ops.gate_integration(self.fx.state(), "M1"))  # the release
        write(self.fx.root, "docs/decisions/0099-new.md", "# New\n")  # owned by no node
        self.assertIsNone(ops.gate_integration(self.fx.state(), "M1"))

    def test_status_page_does_not_outdate_the_run(self) -> None:
        before = ops.gate_tree_digest(self.fx.state())
        write(self.fx.root, "docs/STATUS.md", "# Status\nchanged\n")
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)


class RoundFifteenTests(FixtureCase):
    """Regressions for the fifteenth independent review of CTX-OS."""

    def test_a_regular_file_named_like_a_cache_is_content(self) -> None:
        write(self.fx.root, "docs/fixtures/__pycache__", "a\n")
        before = ops.gate_tree_digest(self.fx.state())
        write(self.fx.root, "docs/fixtures/__pycache__", "b\n")
        self.assertNotEqual(ops.gate_tree_digest(self.fx.state()), before)

    def test_lifecycle_fields_belong_to_the_whole_tree(self) -> None:
        before = ops.gate_tree_digest(self.fx.state())
        ops.set_status(self.fx.state(), "CTX-TIME", "blocked", reason="waiting")
        self.assertNotEqual(ops.gate_tree_digest(self.fx.state()), before)


class RoundSixteenTests(FixtureCase):
    """Regressions for the sixteenth independent review of CTX-OS."""

    def git(self, *args: str, cwd: Path | None = None) -> None:
        subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *args],
                       cwd=cwd or self.fx.root, check=True, capture_output=True)

    def commit_fixture(self) -> None:
        self.git("init", "-q")
        self.git("add", "-A")
        self.git("commit", "-qm", "fixture")

    def test_every_worktree_of_the_same_content_has_one_digest(self) -> None:
        self.commit_fixture()
        holder = tempfile.TemporaryDirectory()
        self.addCleanup(holder.cleanup)
        other = Path(holder.name) / "lane-b"
        self.git("worktree", "add", "-q", "--detach", str(other))
        self.assertTrue((other / ".git").is_file())
        self.assertEqual(ops.gate_tree_digest(load(other)),
                         ops.gate_tree_digest(self.fx.state()))

    def test_a_tracked_file_under_a_cache_named_directory_is_content(self) -> None:
        write(self.fx.root, "tests/data/__pycache__/expected.json", "1\n")
        write(self.fx.root, ".gitignore", "/.imce-evidence/\n__pycache__/\n")
        self.commit_fixture()
        self.git("add", "-f", "tests/data/__pycache__/expected.json")
        self.git("commit", "-qm", "tracked")
        before = ops.gate_tree_digest(self.fx.state())
        write(self.fx.root, "tests/data/__pycache__/expected.json", "2\n")
        self.assertNotEqual(ops.gate_tree_digest(self.fx.state()), before)

    def test_the_root_git_entry_is_never_content(self) -> None:
        before = ops.gate_tree_digest(self.fx.state())
        write(self.fx.root, ".git", "gitdir: /elsewhere\n")
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)


class RoundSeventeenTests(RoundSixteenTests.__base__):
    """Regressions for the seventeenth independent review of CTX-OS."""

    git = RoundSixteenTests.git
    commit_fixture = RoundSixteenTests.commit_fixture

    def test_a_tracked_file_under_a_cache_directory_belongs_to_its_owner(self) -> None:
        write(self.fx.root, "core/__pycache__/groups.json", '{"train": [7]}')
        write(self.fx.root, ".gitignore", "/.imce-evidence/\n__pycache__/\n")
        self.commit_fixture()
        self.git("add", "-f", "core/__pycache__/groups.json")
        self.git("commit", "-qm", "tracked")
        self.assertTrue(model._is_checkout_root(self.fx.root.resolve()))
        before = hash_path(self.fx.root, "core")
        write(self.fx.root, "core/__pycache__/groups.json", '{"train": [8]}')
        self.assertNotEqual(hash_path(self.fx.root, "core"), before)
        write(self.fx.root, "core/__pycache__/x.pyc", "generated")  # ignored cache
        after = hash_path(self.fx.root, "core")
        (self.fx.root / "core/__pycache__/x.pyc").unlink()
        self.assertEqual(hash_path(self.fx.root, "core"), after)

    def test_a_submodule_pin_is_content(self) -> None:
        # Superseded in round 36: a repository with submodules is refused when
        # loaded (vendor a copy with attribution), so no pin, checkout or
        # link state of a submodule can hide a change.
        assert_submodule_refused(self)
    def test_a_review_records_the_subject_its_report_names(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        judged = ops.review_subject(self.fx.state(), "CTX-CORE")
        write(self.fx.root, "core/later.h", "// changed after the review\n")
        write(self.fx.root, "research/evidence/files/r-late.md",
              f"SUBJECT: {judged}\nVERDICT: return\n")
        ops.add_evidence(self.fx.state(), "EVD-CORE-LATE", "review", "codex", "fail", "codex",
                         ["research/evidence/files/r-late.md"], ["core"],
                         ["CLM-CORE"])
        self.assertEqual(self.fx.state().evidence["EVD-CORE-LATE"]["subject"], judged)


class RoundEighteenTests(RoundSixteenTests.__base__):
    """Regressions for the eighteenth independent review of CTX-OS."""

    git = RoundSixteenTests.git
    commit_fixture = RoundSixteenTests.commit_fixture

    def test_a_change_behind_an_in_repository_link_is_a_change(self) -> None:
        write(self.fx.root, "data/split-7.json", '{"train": [7]}')
        write(self.fx.root, "data/split-8.json", '{"train": [7]}')
        (self.fx.root / "core").mkdir(exist_ok=True)
        (self.fx.root / "core/split.json").symlink_to("../data/split-7.json")
        before = hash_path(self.fx.root, "core")
        write(self.fx.root, "data/split-7.json", '{"train": [8]}')
        self.assertNotEqual(hash_path(self.fx.root, "core"), before)

    def test_a_link_cycle_is_hashed_without_recursion(self) -> None:
        (self.fx.root / "core").mkdir(exist_ok=True)
        (self.fx.root / "core/loop").symlink_to(".")
        self.assertIsNotNone(hash_path(self.fx.root, "core"))

    def test_a_sparse_checkout_is_refused(self) -> None:
        # Supersedes the round-18 blob binding: round 19 showed that an
        # omitted file can also hide a mode change or a return review.
        write(self.fx.root, "packaging/MANIFEST", "a\n")
        self.commit_fixture()
        self.git("update-index", "--skip-worktree", "packaging/MANIFEST")
        (self.fx.root / "packaging/MANIFEST").unlink()
        with self.assertRaises(StateError) as caught:
            self.fx.state()
        self.assertIn("sparse checkout", str(caught.exception))

    def test_a_changed_reference_section_needs_new_evidence(self) -> None:
        write(self.fx.root, "docs/ref.md", "# Ref\n\n## Table\n\n0.72\n")
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text() + "references:\n- docs/ref.md#table\n")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), [])
        write(self.fx.root, "docs/ref.md", "# Ref\n\n## Table\n\n0.75\n")
        self.assertTrue(ops.claim_staleness(self.fx.state(), "CLM-CORE"))

    def test_a_review_report_without_a_subject_is_refused(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "research/evidence/files/r-none.md", "Bug.\n\nVERDICT: return\n")
        with self.assertRaises(StateError):
            ops.add_evidence(self.fx.state(), "EVD-CORE-NONE", "review", "codex", "fail",
                             "codex", ["research/evidence/files/r-none.md"], ["core"],
                             ["CLM-CORE"])

    def test_a_dry_run_returns_the_exact_record_and_keeps_nothing(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, ".imce-evidence/CTX-CORE/more.json", '{"passed": 1}')
        text = ops.add_evidence(self.fx.state(), "EVD-CORE-MORE", "test", "claude", "pass",
                                "ctest", [".imce-evidence/CTX-CORE/more.json"],
                                ["core"], ["CLM-CORE"], config="gcc-label", dry_run=True)
        self.assertIn("gcc-label", text)
        self.assertNotIn("EVD-CORE-MORE", self.fx.state().evidence)
        self.assertFalse((self.fx.root / "research/evidence/EVD-CORE-MORE.yaml").exists())


class RoundNineteenTests(FixtureCase):
    """Regressions for the nineteenth independent review of CTX-OS."""

    def test_a_directory_link_does_not_alias_excluded_receipts(self) -> None:
        (self.fx.root / "examples").mkdir(exist_ok=True)
        (self.fx.root / "examples/results").symlink_to("../research")
        before = ops.gate_tree_digest(self.fx.state())
        write(self.fx.root, "research/evidence/files/gates/run.json", "{}")
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)

    def test_a_report_with_two_subject_lines_is_refused(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        subject = ops.review_subject(self.fx.state(), "CTX-CORE")
        for name, text in (("twice", f"SUBJECT: {subject}\nSUBJECT: {subject}\n"),
                           ("malformed", f"SUBJECT: {subject}\nSubject: later\n")):
            write(self.fx.root, f"research/evidence/files/r-{name}.md",
                  text + "VERDICT: return\n")
            with self.assertRaises(StateError):
                ops.add_evidence(self.fx.state(), f"EVD-CORE-{name.upper()}", "review",
                                 "codex", "fail", "codex",
                                 [f"research/evidence/files/r-{name}.md"], ["core"],
                                 ["CLM-CORE"])

    def test_a_refused_record_never_touches_the_disk(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, ".imce-evidence/x.json", "{}")
        with self.assertRaises(StateError):
            ops.add_evidence(self.fx.state(), "EVD-CORE-X", "test", "claude", "pass", "ctest",
                             [".imce-evidence/x.json"], ["core"], ["CLM-NONE"])
        self.assertFalse((self.fx.root / "research/evidence/EVD-CORE-X.yaml").exists())

    def test_an_interrupted_final_validation_leaves_no_record(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, ".imce-evidence/CTX-CORE/y.json", '{"passed": 1}')
        calls = []
        real = ops.validate

        def interrupted(state):  # the second call checks the new record
            calls.append(1)
            if len(calls) == 2:
                self.assertFalse((self.fx.root / "research/evidence/EVD-CORE-Y.yaml").exists())
                raise KeyboardInterrupt
            return real(state)

        ops.validate = interrupted
        self.addCleanup(setattr, ops, "validate", real)
        with self.assertRaises(KeyboardInterrupt):
            ops.add_evidence(self.fx.state(), "EVD-CORE-Y", "test", "claude", "pass", "ctest",
                             [".imce-evidence/CTX-CORE/y.json"], ["core"],
                             ["CLM-CORE"])
        self.assertEqual(len(calls), 2)
        self.assertNotIn("EVD-CORE-Y", load(self.fx.root).evidence)


class RoundTwentyTests(RoundSixteenTests.__base__):
    """Regressions for the twentieth independent review of CTX-OS."""

    git = RoundSixteenTests.git
    commit_fixture = RoundSixteenTests.commit_fixture

    def test_losing_the_owner_execute_bit_is_a_change(self) -> None:
        write(self.fx.root, "core/run.sh", "#!/bin/sh\n")
        (self.fx.root / "core/run.sh").chmod(0o755)
        before = hash_path(self.fx.root, "core")
        (self.fx.root / "core/run.sh").chmod(0o655)
        self.assertNotEqual(hash_path(self.fx.root, "core"), before)

    def test_a_directory_below_a_linked_parent_hashes_its_files(self) -> None:
        write(self.fx.root, "data/real/split/groups.json", '{"train": [7]}')
        (self.fx.root / "data/alias").symlink_to("real")
        self.commit_fixture()
        self.assertTrue(model._is_checkout_root(self.fx.root.resolve()))
        before = hash_path(self.fx.root, "data/alias/split")
        write(self.fx.root, "data/real/split/groups.json", '{"train": [8]}')
        self.assertNotEqual(hash_path(self.fx.root, "data/alias/split"), before)

    def test_a_link_to_an_excluded_file_counts_by_its_text(self) -> None:
        (self.fx.root / "examples").mkdir(exist_ok=True)
        (self.fx.root / "examples/status").symlink_to("../docs/STATUS.md")
        before = ops.gate_tree_digest(self.fx.state())
        write(self.fx.root, "docs/STATUS.md", "# Status\nregenerated\n")
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)


class RoundTwentyOneTests(FixtureCase):
    """Regressions for the twenty-first independent review of CTX-OS."""

    def test_a_pass_on_other_prerequisites_does_not_resolve_a_failure(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        files = ".imce-evidence/CTX-TIME/"
        write(self.fx.root, files + "heldout-fail.json", '{"failed": 1}')
        ops.add_evidence(self.fx.state(), "EVD-TIME-HELD-F", "test", "ci", "fail", "heldout",
                         [files + "heldout-fail.json"], ["time"], ["CLM-TIME"])
        write(self.fx.root, files + "heldout-pass.json", '{"passed": 1}')
        ops.add_evidence(self.fx.state(), "EVD-TIME-HELD-P", "test", "ci", "pass", "heldout",
                         [files + "heldout-pass.json"], ["time"], ["CLM-TIME"])
        self.fx.stamp("EVD-TIME-HELD-F", "2026-01-01T00:00:01+00:00")
        self.fx.stamp("EVD-TIME-HELD-P", "2026-01-01T00:00:02+00:00")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-TIME"), [])
        # The same pass, merged from a branch that ran on another prerequisite.
        path = self.fx.root / "research/evidence/EVD-TIME-HELD-P.yaml"
        data = yaml.safe_load(path.read_text())
        data["input_exports"] = {"CTX-CORE": "0" * 64}
        path.write_text(yaml.safe_dump(data))
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-TIME"),
                         ["EVD-TIME-HELD-F"])

    def test_a_comment_in_a_code_fence_does_not_end_a_reference_section(self) -> None:
        doc = ("# Ref\n\n## Grid\n\n```sh\n# Regenerate the reference grid\nmake\n```\n\n"
               "| k | t |\n|---|---|\n| 1 | k/100 |\n\n## Next\n\nother\n")
        write(self.fx.root, "docs/ref.md", doc)
        section = ops._section(self.fx.root / "docs/ref.md", "grid")
        self.assertIn("k/100", section)
        self.assertNotIn("other", section)
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text() + "references:\n- docs/ref.md#grid\n")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "docs/ref.md", doc.replace("k/100", "k/200"))
        self.assertTrue(ops.claim_staleness(self.fx.state(), "CLM-CORE"))


class RoundTwentyTwoTests(FixtureCase):
    """Regressions for the twenty-second independent review of CTX-OS."""

    def test_a_tab_indented_fence_line_does_not_close_the_fence(self) -> None:
        for mark in ("```", "~~~"):
            doc = (f"# Ref\n\n## Grid\n\n{mark}sh\n\t{mark}\n# Regenerate\n{mark}\n\n"
                   "| k | t |\n|---|---|\n| 1 | k/100 |\n\n## Next\n\nother\n")
            write(self.fx.root, "docs/ref.md", doc)
            section = ops._section(self.fx.root / "docs/ref.md", "grid")
            self.assertIn("k/100", section, mark)
            self.assertNotIn("other", section, mark)

    def test_a_node_result_is_refused_when_the_run_changed_its_inputs(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        begin = ops.inputs_digest(self.fx.state(), ["core"])
        write(self.fx.root, "core/weights.json", '{"w": 2}')  # written back by cleanup
        write(self.fx.root, ".imce-evidence/CTX-CORE/bench.json", '{"passed": 1}')
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-CORE-BENCH", "test", "ci", "pass", "bench",
                             [".imce-evidence/CTX-CORE/bench.json"], ["core"],
                             ["CLM-CORE"], begin=begin)
        self.assertIn("changed since the run began", str(caught.exception))

    def test_the_command_line_requires_run_begin_for_a_node_result(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, ".imce-evidence/CTX-CORE/b.json", '{"passed": 1}')
        args = ["--root", str(self.fx.root), "evidence", "add", "EVD-CORE-B", "--type",
                "test", "--by", "ci", "--verdict", "pass", "--cmd", "bench", "--source",
                ".imce-evidence/CTX-CORE/b.json", "--tested", "core",
                "--supports", "CLM-CORE"]
        result = subprocess.run([sys.executable, str(ROOT / "tools/imce-os"), *args],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 2, result.stderr)
        self.assertIn("run begin", result.stderr)
        begin = subprocess.run([sys.executable, str(ROOT / "tools/imce-os"), "--root",
                                str(self.fx.root), "run", "begin", "--tested", "core"],
                               capture_output=True, text=True, check=True).stdout.strip()
        result = subprocess.run([sys.executable, str(ROOT / "tools/imce-os"), *args,
                                 "--begin", begin], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)


class RoundTwentyThreeTests(FixtureCase):
    """Regressions for the twenty-third independent review of CTX-OS."""

    def test_a_narrower_pass_does_not_resolve_a_wider_failure(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        files = ".imce-evidence/CTX-CORE/"
        write(self.fx.root, "core/held/a.json", '{"ids": [1]}')
        write(self.fx.root, "core/held/b.json", '{"ids": [1]}')
        write(self.fx.root, files + "ids-fail.json", '{"failed": 1}')
        ops.add_evidence(self.fx.state(), "EVD-CORE-IDS-F", "test", "ci", "fail", "check-ids",
                         [files + "ids-fail.json"], ["core/held/a.json", "core/held/b.json"],
                         ["CLM-CORE"])
        write(self.fx.root, files + "ids-pass.json", '{"passed": 1}')
        ops.add_evidence(self.fx.state(), "EVD-CORE-IDS-P", "test", "ci", "pass", "check-ids",
                         [files + "ids-pass.json"], ["core/held/a.json"], ["CLM-CORE"])
        self.fx.stamp("EVD-CORE-IDS-F", "2026-01-01T00:00:01+00:00")
        self.fx.stamp("EVD-CORE-IDS-P", "2026-01-01T00:00:02+00:00")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"),
                         ["EVD-CORE-IDS-F"])

    def test_run_begin_binds_the_raw_bytes_of_a_context_manifest(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text("# SPDX-License-Identifier: MIT\n" + path.read_text())
        begin = ops.inputs_digest(self.fx.state(), ["research/contexts/CTX-CORE.yaml"])
        path.write_text(path.read_text().split("\n", 1)[1])  # the run drops the header
        self.assertNotEqual(
            ops.inputs_digest(self.fx.state(), ["research/contexts/CTX-CORE.yaml"]), begin)

    def test_only_spaces_and_tabs_may_follow_a_closing_fence(self) -> None:
        doc = ("# Ref\n\n## Grid\n\n```sh\n```\u00a0\n# Regenerate\n```\n\n"
               "| k | t |\n|---|---|\n| 1 | k/100 |\n\n## Next\n\nother\n")
        write(self.fx.root, "docs/ref.md", doc)
        section = ops._section(self.fx.root / "docs/ref.md", "grid")
        self.assertIn("k/100", section)
        self.assertNotIn("other", section)


class RoundTwentyFourTests(FixtureCase):
    """Regressions for the twenty-fourth independent review of CTX-OS."""

    def record(self, evd_id: str, verdict: str, tested: list[str], stamp: str) -> None:
        name = f".imce-evidence/CTX-CORE/{evd_id}.json"
        write(self.fx.root, name, "{}")
        ops.add_evidence(self.fx.state(), evd_id, "test", "ci", verdict, "check-ids", [name],
                         tested, ["CLM-CORE"])
        self.fx.stamp(evd_id, stamp)

    def test_a_later_nested_output_is_the_extension_s_to_prove(self) -> None:
        # Revised after CTX-EXEC-MODEL (2026-12-11): the earlier node's failure
        # stays resolved in its own view (OS.md: extensions never invalidate
        # the earlier node); the extension cannot glue without a fresh
        # integration result that tests the earlier output as a whole.
        path = self.fx.root / "research/contexts/CTX-TIME.yaml"
        path.write_text(path.read_text().replace("paths: [time]", "paths: [core/time]"))
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        self.record("EVD-CORE-IDS-F", "fail", ["core"], "2026-01-01T00:00:01+00:00")
        self.record("EVD-CORE-IDS-P", "pass", ["core"], "2026-01-01T00:00:02+00:00")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        write(self.fx.root, "core/time/new.json", '{"ids": [1]}')  # the later node's output
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        self.assertTrue(any("extends core of CTX-CORE" in p for p in
                            ops.integration_problems(self.fx.state(), "CTX-TIME")))
        write(self.fx.root, "core/other.json", '{"ids": [1]}')  # the earlier node's own file
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"),
                         ["EVD-CORE-IDS-F"])

    def test_every_manifest_byte_but_lifecycle_fields_is_content(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text("# SPDX-License-Identifier: MIT\n" + path.read_text())
        with_header = hash_path(self.fx.root, "research/contexts/CTX-CORE.yaml")
        ops.set_status(self.fx.state(), "CTX-CORE", "blocked", reason="waiting\nfor input")
        self.assertEqual(hash_path(self.fx.root, "research/contexts/CTX-CORE.yaml"),
                         with_header)
        text = path.read_text()
        path.write_text(text.replace("# SPDX-License-Identifier: MIT\n", ""))
        self.assertNotEqual(hash_path(self.fx.root, "research/contexts/CTX-CORE.yaml"),
                            with_header)

    def test_a_result_can_prove_that_an_obsolete_path_is_gone(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "CONTRIBUTING.md", "old guide\n")
        self.record("EVD-CORE-OLD-F", "fail", ["CONTRIBUTING.md"], "2026-01-01T00:00:01+00:00")
        (self.fx.root / "CONTRIBUTING.md").unlink()
        self.record("EVD-CORE-OLD-P", "pass", ["CONTRIBUTING.md"], "2026-01-01T00:00:02+00:00")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        write(self.fx.root, "CONTRIBUTING.md", "back again\n")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"),
                         ["EVD-CORE-OLD-F"])

    def test_commonmark_lines_fences_and_headings_bound_a_section(self) -> None:
        tail = "\n\n| k | t |\n|---|---|\n| 1 | k/100 |\n\n## Next\n\nother\n"
        for middle in ("```sh\n```\u2028\n# Regenerate\n```",      # U+2028 is not a line end
                       "```sh `x`\n```\n# Regenerate\n```",          # first line is no fence
                       "#\u00a0not a heading"):                      # NBSP is not a space
            doc = "# Ref\n\n## Grid\n\n" + middle + tail
            write(self.fx.root, "docs/ref.md", doc)
            section = ops._section(self.fx.root / "docs/ref.md", "grid")
            self.assertIn("k/100", section, repr(middle))
            self.assertNotIn("other", section, repr(middle))


class RoundTwentyFiveTests(FixtureCase):
    """Regressions for the twenty-fifth independent review of CTX-OS."""

    record = RoundTwentyFourTests.record

    def test_every_byte_of_a_manifest_is_content(self) -> None:
        # Supersedes the round-25 comment test: since round 27 the lifecycle
        # lives in research/lifecycle/, so a manifest has no exempt bytes.
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        text = path.read_text()
        before = hash_path(self.fx.root, "research/contexts/CTX-CORE.yaml")
        for changed in ("# SPDX-License-Identifier: MIT\n" + text,
                        text.replace("gate: M0", "gate: M0  # SPDX"),
                        text.replace("\n", "\r", 1)):
            path.write_text(changed, newline="")
            self.assertNotEqual(hash_path(self.fx.root, "research/contexts/CTX-CORE.yaml"),
                                before, repr(changed[:40]))
        path.write_text(text)
        path.chmod(0o755)
        self.assertNotEqual(hash_path(self.fx.root, "research/contexts/CTX-CORE.yaml"), before)

    def test_gluing_does_not_reopen_a_resolved_failure(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        self.record("EVD-CORE-CAT-F", "fail", ["research/contexts"], "2026-01-01T00:00:01+00:00")
        self.record("EVD-CORE-CAT-P", "pass", ["research/contexts"], "2026-01-01T00:00:02+00:00")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        ops.set_status(self.fx.state(), "CTX-CORE", "glued")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])

    def test_a_claim_citing_a_verified_absence_can_be_sealed(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "CONTRIBUTING.md", "old guide\n")
        self.record("EVD-CORE-OLD-F", "fail", ["core", "CONTRIBUTING.md"], "2026-01-01T00:00:01+00:00")
        (self.fx.root / "CONTRIBUTING.md").unlink()
        self.record("EVD-CORE-OLD-P", "pass", ["core", "CONTRIBUTING.md"], "2026-01-01T00:00:02+00:00")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(path.read_text())
        data["evidence"] = list(data["evidence"]) + ["EVD-CORE-OLD-F", "EVD-CORE-OLD-P"]
        data["status"] = "verified"
        path.write_text(yaml.safe_dump(data))
        ops.seal_claim(self.fx.state(), "CLM-CORE")
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), [])
        write(self.fx.root, "CONTRIBUTING.md", "back again\n")
        self.assertTrue(ops.claim_staleness(self.fx.state(), "CLM-CORE"))


class RoundTwentySixTests(FixtureCase):
    """Regressions for the twenty-sixth independent review of CTX-OS."""

    def test_a_status_change_changes_no_manifest_byte(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        text = path.read_text()
        ops.set_status(self.fx.state(), "CTX-CORE", "blocked", reason="waiting")
        self.assertEqual(path.read_text(), text)
        self.assertEqual(self.fx.state().contexts["CTX-CORE"]["status"], "blocked")

    def test_lifecycle_fields_in_a_manifest_are_invalid(self) -> None:
        # Supersedes the round-26 single-line rule.
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text() + "status: active  # SPDX\n")
        self.assertTrue(any("belong in research/lifecycle" in p
                            for p in validate(self.fx.state())))

    def test_citing_a_result_does_not_outdate_it(self) -> None:
        # Claims are bookkeeping: naming them is refused, and a result that
        # tested their parent directory is not outdated by being cited.
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        record = RoundTwentyFourTests.record
        with self.assertRaises(StateError):
            record(self, "EVD-CORE-CAT-X", "fail", ["core", "research/claims"],
                   "2026-01-01T00:00:00+00:00")
        (self.fx.root / ".imce-evidence/CTX-CORE/EVD-CORE-CAT-X.json").unlink()
        record(self, "EVD-CORE-CAT-F", "fail", ["core", "research"],
               "2026-01-01T00:00:01+00:00")
        record(self, "EVD-CORE-CAT-P", "pass", ["core", "research"],
               "2026-01-01T00:00:02+00:00")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(path.read_text())
        data["evidence"] = list(data["evidence"]) + ["EVD-CORE-CAT-F", "EVD-CORE-CAT-P"]
        path.write_text(yaml.safe_dump(data))
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        ops.seal_claim(self.fx.state(), "CLM-CORE")
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), [])

    def test_a_result_is_not_outdated_by_its_own_record(self) -> None:
        # Since round 28 evidence is bookkeeping: naming it is refused, and a
        # result naming its parent is not outdated by its own record.
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        record = RoundTwentyFourTests.record
        with self.assertRaises(StateError):
            record(self, "EVD-CORE-EV-X", "fail", ["core", "research/evidence"],
                   "2026-01-01T00:00:00+00:00")
        (self.fx.root / ".imce-evidence/CTX-CORE/EVD-CORE-EV-X.json").unlink()
        record(self, "EVD-CORE-EV-F", "fail", ["core", "research"], "2026-01-01T00:00:01+00:00")
        record(self, "EVD-CORE-EV-P", "pass", ["core", "research"], "2026-01-01T00:00:02+00:00")
        write(self.fx.root, "research/evidence/files/CTX-CORE/review-2.md", "SUBJECT: x\n")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])


class RoundTwentyEightTests(FixtureCase):
    """Regressions for the twenty-eighth independent review of CTX-OS."""

    def test_a_blocked_extension_in_a_covered_build_fails_the_gate(self) -> None:
        path = self.fx.root / "research/contexts/CTX-TIME.yaml"
        path.write_text(path.read_text().replace("paths: [time]", "paths: [core/time]"))
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        write(self.fx.root, "core/time/ode.h", "// returned twice by review\n")
        ops.set_status(self.fx.state(), "CTX-TIME", "blocked", reason="returned")
        self.fx.gate_result("M0")  # a fresh, passing whole-tree run
        report = ops.cover_report(self.fx.state(), "COV-M0")
        self.assertFalse(report["passed"])
        self.assertEqual(report["unreviewed_extensions"], ["CTX-TIME"])

    def test_an_unpinned_result_file_blocks_glue_and_gates(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "research/evidence/files/CTX-CORE/loose.json", "{}")
        self.assertEqual(validate(self.fx.state()), [])  # a report before recording
        self.assertTrue(any("not pinned by any evidence record" in b
                            for b in ops.glue_blockers(self.fx.state(), "CTX-CORE")))
        (self.fx.root / "research/evidence/files/CTX-CORE/loose.json").unlink()
        write(self.fx.root, ".imce-evidence/CTX-CORE/loose.json", "{}")  # raw output
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.gate_result("M0")
        self.assertTrue(ops.cover_report(self.fx.state(), "COV-M0")["passed"])
        write(self.fx.root, "research/evidence/files/CTX-CORE/loose.json", "{}")
        report = ops.cover_report(self.fx.state(), "COV-M0")
        self.assertFalse(report["passed"])
        self.assertEqual(report["unpinned_result_files"],
                         ["research/evidence/files/CTX-CORE/loose.json"])


class RoundTwentyNineTests(FixtureCase):
    """Regressions for the twenty-ninth independent review of CTX-OS."""

    def nest_time(self) -> None:
        path = self.fx.root / "research/contexts/CTX-TIME.yaml"
        path.write_text(path.read_text().replace("paths: [time]", "paths: [core/time]"))

    def test_a_dangling_link_of_an_extension_fails_the_gate(self) -> None:
        self.nest_time()
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        (self.fx.root / "core/time").symlink_to("../renamed")  # target gone
        ops.set_status(self.fx.state(), "CTX-TIME", "blocked", reason="returned")
        self.fx.gate_result("M0")
        self.assertEqual(ops.cover_report(self.fx.state(), "COV-M0")["unreviewed_extensions"],
                         ["CTX-TIME"])
        self.assertNotIn("gate", [w["action"] for w in ops.ready_contexts(self.fx.state())])

    def test_a_dangling_link_counts_as_planned_successor_content(self) -> None:
        self.nest_time()
        (self.fx.root / "core").mkdir(exist_ok=True)
        (self.fx.root / "core/time").symlink_to("../renamed")
        self.assertTrue(ops.successor_content(self.fx.state(), "CTX-CORE"))

    def test_run_begin_ignores_a_new_result_file(self) -> None:
        begin = ops.inputs_digest(self.fx.state(), ["research"])
        write(self.fx.root, "research/evidence/files/CTX-CORE/validate-9.txt", "OK\n")
        self.assertEqual(ops.inputs_digest(self.fx.state(), ["research"]), begin)
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text("# header\n" + path.read_text())
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["research"]), begin)

    def test_a_result_file_mode_does_not_change_the_review_subject(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        before = ops.review_subject(self.fx.state(), "CTX-CORE")
        (self.fx.root / "research/evidence/files/CTX-CORE/review-1.md").chmod(0o755)
        self.assertEqual(ops.review_subject(self.fx.state(), "CTX-CORE"), before)


class RoundThirtyTests(FixtureCase):
    """Regressions for the thirtieth independent review of CTX-OS."""

    git = RoundSixteenTests.git
    commit_fixture = RoundSixteenTests.commit_fixture

    def test_a_shallow_clone_is_refused(self) -> None:
        self.commit_fixture()
        write(self.fx.root, "core/b.h", "// second\n")
        self.git("add", "-A")
        self.git("commit", "-qm", "second")
        holder = tempfile.TemporaryDirectory()
        self.addCleanup(holder.cleanup)
        clone = Path(holder.name) / "shallow"
        self.git("clone", "-q", "--depth", "1", f"file://{self.fx.root}", str(clone))
        with self.assertRaises(StateError) as caught:
            load(clone)
        self.assertIn("shallow", str(caught.exception))

    def test_an_unpopulated_submodule_changes_the_whole_tree_digest(self) -> None:
        # Superseded in round 36: a repository with submodules is refused when
        # loaded (vendor a copy with attribution), so no pin, checkout or
        # link state of a submodule can hide a change.
        assert_submodule_refused(self)
    def test_run_begin_ignores_a_result_file_behind_a_link(self) -> None:
        (self.fx.root / "catalog").mkdir()
        (self.fx.root / "catalog/research").symlink_to("../research")
        begin = ops.inputs_digest(self.fx.state(), ["catalog"])
        write(self.fx.root, "research/evidence/files/CTX-CORE/validate-9.txt", "OK\n")
        self.assertEqual(ops.inputs_digest(self.fx.state(), ["catalog"]), begin)

    def test_a_result_file_mode_does_not_stale_a_sealed_claim(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.seal_claim(self.fx.state(), "CLM-CORE")
        (self.fx.root / "research/evidence/files/CTX-CORE/review-1.md").chmod(0o755)
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), [])


class RoundThirtyOneTests(FixtureCase):
    """Regressions for the thirty-first independent review of CTX-OS."""

    git = RoundSixteenTests.git
    commit_fixture = RoundSixteenTests.commit_fixture

    def test_a_release_pass_on_another_history_does_not_count(self) -> None:
        self.commit_fixture()
        self.fx.gate_result("M1")
        self.assertIsNotNone(ops.gate_integration(self.fx.state(), "M1"))
        self.git("add", "-A")
        self.git("commit", "-qm", "receipt")  # touches only receipts: still covered
        self.assertIsNotNone(ops.gate_integration(self.fx.state(), "M1"))
        self.git("commit", "-q", "--allow-empty", "-m", "same tree, new history")
        self.assertIsNone(ops.gate_integration(self.fx.state(), "M1"))
        # No member of M0 was glued during the run: it latches nothing (P5).
        self.assertIsNone(ops.gate_integration(self.fx.state(), "M0"))

    def test_an_off_pin_submodule_differs_from_an_empty_one(self) -> None:
        # Superseded in round 36: a repository with submodules is refused when
        # loaded (vendor a copy with attribution), so no pin, checkout or
        # link state of a submodule can hide a change.
        assert_submodule_refused(self)
    def test_a_link_to_a_result_file_is_bookkeeping(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        (self.fx.root / "core/result.json").symlink_to(
            "../research/evidence/files/CTX-CORE/review-1.md")
        begin = ops.inputs_digest(self.fx.state(), ["core"])
        owned = ops.tested_hash(self.fx.state(), "CTX-CORE", "core")  # what resolution reads
        (self.fx.root / "research/evidence/files/CTX-CORE/review-1.md").chmod(0o755)
        self.assertEqual(ops.inputs_digest(self.fx.state(), ["core"]), begin)
        self.assertEqual(ops.tested_hash(self.fx.state(), "CTX-CORE", "core"), owned)


class RoundThirtyTwoTests(FixtureCase):
    """Regressions for the thirty-second independent review of CTX-OS."""

    git = RoundSixteenTests.git
    commit_fixture = RoundSixteenTests.commit_fixture

    def test_an_earlier_gate_pass_does_not_clear_a_release_failure(self) -> None:
        self.commit_fixture()
        self.fx.gate_result("M1", "fail")  # the release history scan failed
        self.fx.stamp(self.fx.gate_ids("M1")[0], "2026-01-01T00:00:00+00:00")
        self.fx.gate_result("M0")          # later honest pass of the earlier gate
        # CTX-CORE was not glued during that run, so it latches nothing (P5).
        self.assertIsNone(ops.gate_integration(self.fx.state(), "M0"))
        self.assertIsNone(ops.gate_integration(self.fx.state(), "M1"))

    def test_a_latching_earlier_gate_pass_does_not_clear_a_release_failure(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.commit_fixture()
        self.fx.gate_result("M1", "fail")  # the release history scan failed
        self.fx.stamp(self.fx.gate_ids("M1")[0], "2026-01-01T00:00:00+00:00")
        self.fx.gate_result("M0")          # later pass with every M0 member sound
        self.assertIsNotNone(ops.gate_integration(self.fx.state(), "M0"))  # it latches M0
        self.assertIsNone(ops.gate_integration(self.fx.state(), "M1"))

    def test_an_earlier_gate_pass_does_not_open_the_release(self) -> None:
        self.commit_fixture()
        self.fx.gate_result("M0")
        self.assertIsNone(ops.gate_integration(self.fx.state(), "M1"))

    def test_a_release_run_cannot_record_another_commit(self) -> None:
        self.commit_fixture()
        begin = ops.gate_begin(self.fx.state())
        self.git("commit", "-q", "--allow-empty", "-m", "same tree, other commit")
        write(self.fx.root, ".imce-evidence/gates/r.json", "{}")
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-GATE-M1-X", "test", "ci", "pass", "scan",
                             [".imce-evidence/gates/r.json"], [], [], gate="M1",
                             begin=begin)
        self.assertIn("commit changed since the run began", str(caught.exception))


class RoundThirtyThreeTests(FixtureCase):
    """Regressions for the thirty-third independent review of CTX-OS."""

    git = RoundSixteenTests.git
    commit_fixture = RoundSixteenTests.commit_fixture

    def test_a_skipped_submodule_refuses_a_gate_pass_and_fails_covers(self) -> None:
        # Superseded in round 36: a repository with submodules is refused when
        # loaded (vendor a copy with attribution), so no pin, checkout or
        # link state of a submodule can hide a change.
        assert_submodule_refused(self)


class RoundThirtyFourTests(FixtureCase):
    """Regressions for the thirty-fourth independent review of CTX-OS."""

    git = RoundSixteenTests.git
    commit_fixture = RoundSixteenTests.commit_fixture

    def test_a_directory_inside_a_submodule_binds_its_pin(self) -> None:
        # Superseded in round 36: a repository with submodules is refused when
        # loaded (vendor a copy with attribution), so no pin, checkout or
        # link state of a submodule can hide a change.
        assert_submodule_refused(self)


class RoundThirtyFiveTests(FixtureCase):
    """Regressions for the thirty-fifth independent review of CTX-OS."""

    git = RoundSixteenTests.git
    commit_fixture = RoundSixteenTests.commit_fixture

    def test_a_named_file_binds_the_route_through_a_linked_parent(self) -> None:
        write(self.fx.root, "stable/api.h", "int f();\n")
        write(self.fx.root, "legacy/api.h", "int f();\n")  # byte-identical copy
        (self.fx.root / "include").symlink_to("stable")
        via_stable = ops.inputs_digest(self.fx.state(), ["include/api.h"])
        (self.fx.root / "include").unlink()
        (self.fx.root / "include").symlink_to("legacy")
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["include/api.h"]), via_stable)
        self.assertEqual(hash_path(self.fx.root, "stable/api.h"),
                         hashlib.sha256(b"int f();\n").hexdigest())  # plain files unchanged

    def test_a_named_file_inside_a_submodule_binds_its_pin(self) -> None:
        # Superseded in round 36: a repository with submodules is refused when
        # loaded (vendor a copy with attribution), so no pin, checkout or
        # link state of a submodule can hide a change.
        assert_submodule_refused(self)
    def test_a_submodule_link_to_a_superproject_file_is_content(self) -> None:
        # Superseded in round 36: a repository with submodules is refused when
        # loaded (vendor a copy with attribution), so no pin, checkout or
        # link state of a submodule can hide a change.
        assert_submodule_refused(self)


class RoundThirtySixTests(FixtureCase):
    """Regressions for the thirty-sixth independent review of CTX-OS."""

    git = RoundSixteenTests.git
    commit_fixture = RoundSixteenTests.commit_fixture

    def test_retargeting_an_intermediate_link_is_a_change(self) -> None:
        write(self.fx.root, "canonical/api.h", "int f();\n")
        write(self.fx.root, "copy/api.h", "int f();\n")  # byte-identical
        (self.fx.root / "current").symlink_to("canonical")
        write(self.fx.root, "core/x.h", "// core\n")
        (self.fx.root / "core/api.h").symlink_to("../current/api.h")
        named = ops.inputs_digest(self.fx.state(), ["core/api.h"])
        listed = ops.inputs_digest(self.fx.state(), ["core"])
        (self.fx.root / "current").unlink()
        (self.fx.root / "current").symlink_to("copy")
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["core/api.h"]), named)
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["core"]), listed)

    def test_a_repository_with_a_submodule_is_refused(self) -> None:
        assert_submodule_refused(self)


class RoundThirtySevenTests(FixtureCase):
    """Regressions for the thirty-seventh independent review of CTX-OS."""

    git = RoundSixteenTests.git
    commit_fixture = RoundSixteenTests.commit_fixture

    def test_a_link_through_a_removed_directory_is_a_change(self) -> None:
        write(self.fx.root, "time/api.h", "int f();\n")
        write(self.fx.root, "time/v1/keep", "\n")
        write(self.fx.root, "core/x.h", "// core\n")
        (self.fx.root / "core/public.h").symlink_to("../time/v1/../api.h")
        named = ops.inputs_digest(self.fx.state(), ["core/public.h"])
        listed = ops.inputs_digest(self.fx.state(), ["core"])
        shutil.rmtree(self.fx.root / "time/v1")  # the header no longer opens
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["core/public.h"]), named)
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["core"]), listed)

    def test_a_whole_tree_run_needs_a_committed_tree(self) -> None:
        self.commit_fixture()
        write(self.fx.root, "core/new.h", "// not committed\n")
        with self.assertRaises(StateError) as caught:
            ops.gate_begin(self.fx.state())
        self.assertIn("core/new.h", str(caught.exception))
        self.git("add", "-A")
        self.git("commit", "-qm", "candidate")
        write(self.fx.root, "research/evidence/files/gates/g.json", "{}")  # receipts allowed
        ops.gate_begin(self.fx.state())


class RoundThirtyEightTests(FixtureCase):
    """Regressions for the thirty-eighth independent review of CTX-OS."""

    git = RoundSixteenTests.git
    commit_fixture = RoundSixteenTests.commit_fixture

    def test_a_link_through_a_file_is_untraversable(self) -> None:
        write(self.fx.root, "time/api.h", "int f();\n")
        write(self.fx.root, "time/v1/keep", "\n")
        write(self.fx.root, "core/x.h", "// core\n")
        (self.fx.root / "core/public.h").symlink_to("../time/v1/../api.h")
        named = ops.inputs_digest(self.fx.state(), ["core/public.h"])
        listed = ops.inputs_digest(self.fx.state(), ["core"])
        shutil.rmtree(self.fx.root / "time/v1")
        write(self.fx.root, "time/v1", "now a file\n")  # opening the header: ENOTDIR
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["core/public.h"]), named)
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["core"]), listed)

    def test_a_staged_move_into_the_run_log_is_not_a_clean_tree(self) -> None:
        write(self.fx.root, "examples/sample.jsonl", "{}\n")
        self.commit_fixture()
        (self.fx.root / "research/runs").mkdir(parents=True, exist_ok=True)
        self.git("mv", "examples/sample.jsonl", "research/runs/sample.jsonl")
        with self.assertRaises(StateError) as caught:
            ops.gate_begin(self.fx.state())
        self.assertIn("examples/sample.jsonl", str(caught.exception))

    def test_history_keeps_names_byte_for_byte(self) -> None:
        self.commit_fixture()
        self.fx.gate_result("M1")
        self.git("add", "-A")
        self.git("commit", "-qm", "receipt")
        self.assertIsNotNone(ops.gate_integration(self.fx.state(), "M1"))
        odd = self.fx.root / "docs/STATUS.md\n"
        odd.parent.mkdir(exist_ok=True)
        odd.write_text("material\n")
        self.git("add", "-A")
        self.git("commit", "-qm", "add")
        odd.unlink()
        self.git("add", "-A")
        self.git("commit", "-qm", "remove")  # same tree as the scanned one
        self.assertIsNone(ops.gate_integration(self.fx.state(), "M1"))

    def test_a_result_file_git_would_rewrite_is_refused(self) -> None:
        write(self.fx.root, ".gitattributes", "* text=auto eol=lf\n")
        self.commit_fixture()
        self.fx.proposed_claim()
        report = "research/evidence/files/CTX-CORE/review-crlf.md"
        write(self.fx.root, report,
              f"Findings: one.\r\nSUBJECT: {'0' * 64}\r\nVERDICT: return\r\n")
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-CORE-CRLF", "review", "codex", "fail", "t",
                             [report], ["core"], ["CLM-CORE"], dry_run=True)
        self.assertIn("line endings", str(caught.exception))
        write(self.fx.root, "research/evidence/.gitattributes", "files/** -text\n")
        ops.add_evidence(self.fx.state(), "EVD-CORE-CRLF", "review", "codex", "fail", "t",
                         [report], ["core"], ["CLM-CORE"], dry_run=True)
        # Raw output is never committed, so Git cannot rewrite it.
        write(self.fx.root, ".imce-evidence/CTX-CORE/out.txt", "OK\r\n")
        ops.add_evidence(self.fx.state(), "EVD-CORE-RAW", "test", "claude", "fail", "t",
                         [".imce-evidence/CTX-CORE/out.txt"], ["core"], ["CLM-CORE"],
                         dry_run=True)


class RoundThirtyNineTests(FixtureCase):
    """Regressions for the thirty-ninth independent review of CTX-OS."""

    git = RoundSixteenTests.git
    commit_fixture = RoundSixteenTests.commit_fixture

    def test_a_path_under_a_file_is_not_a_verified_absence(self) -> None:
        absent = ops.tested_hash(self.fx.state(), "CTX-CORE", "time/options/defaults.json")
        self.assertEqual(absent, ABSENT)
        write(self.fx.root, "time/options", "now a file\n")  # open() gives ENOTDIR
        broken = ops.tested_hash(self.fx.state(), "CTX-CORE", "time/options/defaults.json")
        self.assertNotEqual(broken, ABSENT)
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["time/options/defaults.json"]),
                            ops.inputs_digest(self.fx.state(), ["time/missing/defaults.json"]))

    def test_a_source_must_be_a_committed_regular_file(self) -> None:
        self.commit_fixture()
        self.fx.proposed_claim()
        write(self.fx.root, "docs/log.txt", "OK\n")
        (self.fx.root / ".imce-evidence/CTX-CORE").mkdir(parents=True, exist_ok=True)
        (self.fx.root / ".imce-evidence/CTX-CORE/log.txt").symlink_to(
            "../../docs/log.txt")
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-CORE-LNK", "test", "claude", "fail", "t",
                             [".imce-evidence/CTX-CORE/log.txt"], ["core"],
                             ["CLM-CORE"], dry_run=True)
        self.assertIn("regular file", str(caught.exception))
        (self.fx.root / ".imce-evidence/CTX-CORE/log.txt").unlink()
        write(self.fx.root, ".gitignore", "*.ignored\n")
        report = "research/evidence/files/CTX-CORE/review.ignored"
        write(self.fx.root, report, "VERDICT: return\n")
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-CORE-IGN", "review", "codex", "fail", "t",
                             [report], ["core"], ["CLM-CORE"], dry_run=True)
        self.assertIn("ignored by Git and would not be committed", str(caught.exception))
        # Raw output, the other way round, must be ignored by Git.
        write(self.fx.root, ".imce-evidence/CTX-CORE/out.txt", "OK\n")
        with self.assertRaises(StateError) as caught:
            ops.add_evidence(self.fx.state(), "EVD-CORE-RAW", "test", "claude", "fail", "t",
                             [".imce-evidence/CTX-CORE/out.txt"], ["core"],
                             ["CLM-CORE"], dry_run=True)
        self.assertIn("raw output must be ignored by Git", str(caught.exception))

    def test_the_evidence_attributes_are_content(self) -> None:
        self.assertFalse(model._bookkeeping("research/evidence/.gitattributes"))
        self.assertTrue(model._bookkeeping("research/evidence/EVD-X.yaml"))

    def test_a_claim_edited_during_a_run_changes_the_begin_digest(self) -> None:
        # Claims are not hashed as tested content, so `run begin` binds every
        # claim specification: a result is recorded against the claims as
        # they were when it ran.
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        begin = ops.inputs_digest(self.fx.state(), ["core", "research"])
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(path.read_text())
        data["statement"] = f"{data['statement']} Strengthened after the run began."
        path.write_text(yaml.safe_dump(data))
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["core", "research"]), begin)

    def test_a_claim_cannot_declare_bookkeeping_as_input(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(path.read_text())
        data["inputs"] = list(data.get("inputs") or []) + ["research/claims/CLM-OTHER.yaml"]
        path.write_text(yaml.safe_dump(data))
        self.assertTrue(any("is bookkeeping; use depends_on" in p
                            for p in validate(self.fx.state())))

    def test_a_prerequisite_changed_during_a_run_changes_the_begin_digest(self) -> None:
        # The recorder takes each node's prerequisites (their IDs and glue
        # manifests); `run begin` binds them, so dropping or re-gluing one
        # after the run began refuses the result.
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        begin = ops.inputs_digest(self.fx.state(), ["time"])
        path = self.fx.root / "research/contexts/CTX-TIME.yaml"
        data = yaml.safe_load(path.read_text())
        data["inputs"] = []
        path.write_text(yaml.safe_dump(data))
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["time"]), begin)

    def test_a_link_into_bookkeeping_is_bookkeeping(self) -> None:
        # Spelled through a directory link, a claim file is still a claim:
        # validate, the recorder and the seal all refuse it as an input.
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        (self.fx.root / "research/current-claims").symlink_to("claims")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(path.read_text())
        data["inputs"] = list(data["inputs"]) + ["research/current-claims/CLM-CORE.yaml"]
        path.write_text(yaml.safe_dump(data))
        self.assertTrue(model.bookkeeping_route(self.fx.root,
                                                "research/current-claims/CLM-CORE.yaml"))
        self.assertTrue(any("is bookkeeping" in p for p in validate(self.fx.state())))
        with self.assertRaisesRegex(StateError, "is bookkeeping"):
            ops.seal_claim(self.fx.state(), "CLM-CORE")
        source = ".imce-evidence/CTX-CORE/link.txt"
        write(self.fx.root, source, "ok\n")
        with self.assertRaisesRegex(StateError, "is bookkeeping"):
            ops.add_evidence(self.fx.state(), "EVD-CORE-LINK", "test", "claude", "pass", "x",
                             [source], ["core"], ["CLM-CORE"])
        data["inputs"] = data["inputs"][:-1]  # a result cannot test it through the link
        path.write_text(yaml.safe_dump(data))
        with self.assertRaisesRegex(StateError, "is bookkeeping"):
            ops.add_evidence(self.fx.state(), "EVD-CORE-LINK", "test", "claude", "pass", "x",
                             [source], ["core", "research/current-claims"], ["CLM-CORE"])

    def test_a_claim_moved_or_a_prerequisite_reglued_changes_the_begin_digest(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        begin = ops.inputs_digest(self.fx.state(), ["time"])
        # The same claim under another owner.
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        original = path.read_text()
        path.write_text(original.replace("context: CTX-CORE", "context: CTX-TIME"))
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["time"]), begin)
        path.write_text(original)
        self.assertEqual(ops.inputs_digest(self.fx.state(), ["time"]), begin)
        # The prerequisite's output edited (it is no longer sound), then
        # restored and glued again under the same ID.
        api = self.fx.root / "core/api.json"
        api.write_text('{"precision": "single"}')
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["time"]), begin)
        self.fx.deliver("CTX-CORE", "core", "single", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["time"]), begin)

    def test_a_claim_input_reached_through_a_link_is_refused(self) -> None:
        # A directory hash records the link, not the file behind it.
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        (self.fx.root / "core/receipts").symlink_to("../research/evidence")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(path.read_text())
        data["inputs"] = ["core", "core/receipts/.gitattributes"]
        write(self.fx.root, "research/evidence/.gitattributes", "* -text\n")
        path.write_text(yaml.safe_dump(data))
        self.assertTrue(any("behind a link" in p for p in validate(self.fx.state())))
        with self.assertRaisesRegex(StateError, "behind a link"):
            ops.seal_claim(self.fx.state(), "CLM-CORE")

    def test_tested_paths_must_be_repository_paths(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        absolute = str(self.fx.root / "core")
        for bad in (absolute, "../outside", ".", "core/", "co\0re"):
            with self.subTest(bad=bad):
                with self.assertRaisesRegex(StateError, "normal form"):
                    ops.inputs_digest(self.fx.state(), [bad])
                with self.assertRaisesRegex(StateError, "normal form"):
                    ops.add_evidence(self.fx.state(), "EVD-CORE-BAD", "test", "claude",
                                     "fail", "x", [".imce-evidence/CTX-CORE/tests-1.json"],
                                     [bad], ["CLM-CORE"])

    def test_a_claims_owner_is_part_of_its_specification(self) -> None:
        # Moved to a node with the same acceptance text and references, a
        # claim cannot keep a result recorded for its old owner.
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        state = self.fx.state()
        before = ops.claim_spec(state, "CLM-CORE")
        for key in ("acceptance", "references"):
            state.contexts["CTX-TIME"][key] = state.contexts["CTX-CORE"].get(key)
        state.claims["CLM-CORE"]["context"] = "CTX-TIME"
        self.assertNotEqual(ops.claim_spec(state, "CLM-CORE"), before)
        # Inputs count as written: correcting /core or 7 is a new claim.
        state = self.fx.state()
        state.claims["CLM-CORE"]["inputs"] = ["/core"]
        self.assertNotEqual(ops.claim_spec(state, "CLM-CORE"), before)
        state.claims["CLM-CORE"]["inputs"] = 7
        scalar = ops.claim_spec(state, "CLM-CORE")
        state.claims["CLM-CORE"]["inputs"] = [7]
        seven = ops.claim_spec(state, "CLM-CORE")
        self.assertNotEqual(seven, scalar)
        state.claims["CLM-CORE"]["inputs"] = {}
        empty = ops.claim_spec(state, "CLM-CORE")
        state.claims["CLM-CORE"]["inputs"] = ["dict", "{}"]
        self.assertNotEqual(ops.claim_spec(state, "CLM-CORE"), empty)
        state.claims["CLM-CORE"]["inputs"] = ["7"]
        self.assertNotEqual(ops.claim_spec(state, "CLM-CORE"), seven)
        state.claims["CLM-CORE"]["inputs"] = [dt.date(2026, 12, 11)]
        day = ops.claim_spec(state, "CLM-CORE")
        state.claims["CLM-CORE"]["inputs"] = ["2026-12-11"]
        self.assertNotEqual(ops.claim_spec(state, "CLM-CORE"), day)

    def test_a_prerequisite_with_a_changed_source_is_unsound(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        begin = ops.inputs_digest(self.fx.state(), ["time"])
        source = self.fx.root / "research/evidence/files/CTX-CORE/review-1.md"
        original = source.read_text()
        source.write_text(original.replace("Findings: none", "Findings: one"))
        self.assertTrue(any("review-1.md changed" in p
                            for p in ops.context_health(self.fx.state(), "CTX-CORE")))
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["time"]), begin)
        source.write_text(original)
        self.assertEqual(ops.inputs_digest(self.fx.state(), ["time"]), begin)
        raw = self.fx.root / ".imce-evidence/CTX-CORE/tests-1.json"
        raw.write_text('{"passed": 0}')  # raw output is never read
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])
        self.assertEqual(ops.inputs_digest(self.fx.state(), ["time"]), begin)
        raw.unlink()
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])
        self.assertEqual(ops.inputs_digest(self.fx.state(), ["time"]), begin)

    def test_malformed_prerequisites_are_refused_at_begin(self) -> None:
        path = self.fx.root / "research/contexts/CTX-TIME.yaml"
        data = yaml.safe_load(path.read_text())
        for inputs in ("CTX-CORE", 7, [7], None):
            with self.subTest(inputs=inputs):
                data["inputs"] = inputs
                path.write_text(yaml.safe_dump(data))
                self.assertTrue(any("inputs must be a list of context IDs" in p
                                    for p in validate(self.fx.state())))
                with self.assertRaisesRegex(StateError, "inputs must be a list of context IDs"):
                    ops.inputs_digest(self.fx.state(), ["time"])

    def test_a_dangling_link_input_is_refused(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        (self.fx.root / "core/obsolete").symlink_to("missing")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(path.read_text())
        data["inputs"] = ["core", "core/obsolete"]
        path.write_text(yaml.safe_dump(data))
        self.assertTrue(any("behind a link" in p for p in validate(self.fx.state())))

    def test_every_record_about_a_prerequisite_keeps_its_source(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        write(self.fx.root, ".imce-evidence/CTX-CORE/rerun.json", '{"passed": 3}')
        ops.add_evidence(self.fx.state(), "EVD-CORE-RERUN", "test", "ci", "pass", "ctest",
                         [".imce-evidence/CTX-CORE/rerun.json"], ["core"],
                         ["CLM-CORE"])
        self.assertFalse(any("rerun.json" in p
                             for p in ops.context_health(self.fx.state(), "CTX-CORE")))
        write(self.fx.root, ".imce-evidence/CTX-CORE/rerun.json", '{"passed": 0}')
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])  # not read
        report = "research/evidence/files/CTX-CORE/review-late.md"
        write(self.fx.root, report, f"Findings: one.\nSUBJECT: {'0' * 64}\nVERDICT: return\n")
        ops.add_evidence(self.fx.state(), "EVD-CORE-LATE", "review", "codex", "fail", "codex",
                         [report], ["core"], ["CLM-CORE"])
        write(self.fx.root, report, f"Findings: two.\nSUBJECT: {'0' * 64}\nVERDICT: return\n")
        self.assertTrue(any("review-late.md changed" in p
                            for p in ops.context_health(self.fx.state(), "CTX-CORE")))

    def test_a_seal_needs_each_input_tested_by_name(self) -> None:
        # A directory's hash need not bind a path below it as that path's
        # own hash does (Git-ignored files, links, deletions), so a result
        # on core does not cover the declared input core/src.
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "core/src/a.cc", "int a;\n")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(path.read_text())
        data.update(inputs=["core/src"], evidence=["EVD-CORE-TEST-9"])
        path.write_text(yaml.safe_dump(data))
        source = [".imce-evidence/CTX-CORE/tests-1.json"]
        ops.add_evidence(self.fx.state(), "EVD-CORE-TEST-9", "test", "ci", "pass", "ctest",
                         source, ["core"], ["CLM-CORE"])
        with self.assertRaisesRegex(StateError, "did not test core/src"):
            ops.seal_claim(self.fx.state(), "CLM-CORE")
        ops.add_evidence(self.fx.state(), "EVD-CORE-TEST-10", "test", "ci", "pass", "ctest",
                         source, ["core", "core/src"], ["CLM-CORE"])
        data["evidence"] = ["EVD-CORE-TEST-10"]
        path.write_text(yaml.safe_dump(data))
        ops.seal_claim(self.fx.state(), "CLM-CORE")

    def test_a_seal_whose_result_did_not_name_an_input_is_stale(self) -> None:
        # A legacy seal: the claim declares core/api.json, its results
        # tested the parent core, and an older tool sealed it. That missing
        # name is the only reason it is stale.
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(path.read_text())
        data["inputs"] = ["core/api.json"]
        path.write_text(yaml.safe_dump(data))
        state = self.fx.state()
        spec = ops.claim_spec(state, "CLM-CORE")
        for evd_id in data["evidence"]:
            record = self.fx.root / f"research/evidence/{evd_id}.yaml"
            evd = yaml.safe_load(record.read_text())
            evd["claim_specs"]["CLM-CORE"] = spec
            record.write_text(yaml.safe_dump(evd))
        state = self.fx.state()
        claim = state.claims["CLM-CORE"]
        data["input_hashes"] = {"claim": ops.claim_fingerprint(state, "CLM-CORE"), **{
            rel: ops.tested_hash(state, "CTX-CORE", rel) for rel in ops.claim_inputs(state, claim)}}
        path.write_text(yaml.safe_dump(data))
        self.assertEqual(sorted(ops.claim_staleness(self.fx.state(), "CLM-CORE")),
                         sorted(f"{e} does not test core/api.json by name" for e in data["evidence"]))

    def test_a_failure_is_resolved_only_by_a_pass_naming_its_paths(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "core/kept.txt", "kept\n")
        source = [".imce-evidence/CTX-CORE/tests-1.json"]
        ops.add_evidence(self.fx.state(), "EVD-CORE-FAIL", "test", "ci", "fail", "ctest",
                         source, ["core/kept.txt"], ["CLM-CORE"])
        path = self.fx.root / "research/evidence/EVD-CORE-FAIL.yaml"
        data = yaml.safe_load(path.read_text())
        data["recorded_at"] = "2000-01-01T00:00:00+00:00"  # before the passes
        path.write_text(yaml.safe_dump(data))
        ops.add_evidence(self.fx.state(), "EVD-CORE-PASS-DIR", "test", "ci", "pass", "ctest",
                         source, ["core"], ["CLM-CORE"])
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), ["EVD-CORE-FAIL"])
        ops.add_evidence(self.fx.state(), "EVD-CORE-PASS-NAMED", "test", "ci", "pass", "ctest",
                         source, ["core", "core/kept.txt"], ["CLM-CORE"])
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])

    def test_the_report_rule_reads_the_last_line_verbatim(self) -> None:
        subject = "SUBJECT: " + "a" * 64
        self.assertIsNone(model.review_report_problem(f"{subject}\n\nVERDICT: accept\n"))
        self.assertIsNone(model.review_report_problem(f"{subject}\n\nVERDICT: accept"))
        for tail in ("VERDICT: accept   \n", "VERDICT: accept\n\n", "  VERDICT: accept\n",
                     "VERDICT: pending\nVERDICT: accept\n", "Checked.\fVERDICT: accept\n"):
            with self.subTest(tail=tail):
                self.assertIsNotNone(model.review_report_problem(f"{subject}\n\n{tail}"))

    def test_malformed_claim_inputs_are_problems(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(path.read_text())
        for inputs in ("research/claims/CLM-CORE.yaml", 7, None, ["./core"], [None],
                       ["../outside"], ["."], ["/core"], ["co\0re"]):
            with self.subTest(inputs=inputs):
                data["inputs"] = inputs
                path.write_text(yaml.safe_dump(data))
                self.assertTrue(any("inputs must be a list of repository paths" in p
                                    for p in validate(self.fx.state())))

    def test_another_nodes_claim_does_not_outdate_a_result(self) -> None:
        # A whole-directory result (research) is not outdated when a later
        # node adds or rewords its claim: claims are bound by their specs.
        self.assertTrue(model._bookkeeping("research/claims/CLM-X.yaml"))
        before = model.hash_path(self.fx.root, "research")
        write(self.fx.root, "research/claims/CLM-LATER.yaml",
              "kind: Claim\nid: CLM-LATER\nstatement: first wording\n")
        self.assertEqual(model.hash_path(self.fx.root, "research"), before)
        write(self.fx.root, "research/claims/CLM-LATER.yaml",
              "kind: Claim\nid: CLM-LATER\nstatement: second wording\n")
        self.assertEqual(model.hash_path(self.fx.root, "research"), before)


class RoundFortyTests(FixtureCase):
    """Regressions for the fortieth independent review of CTX-OS."""

    def test_a_named_link_binds_where_its_parent_is(self) -> None:
        write(self.fx.root, "headers/v2/target.h", "int f();\n")
        (self.fx.root / "headers/public").mkdir(parents=True)
        (self.fx.root / "headers/public/api.h").symlink_to("../v2/target.h")
        (self.fx.root / "headers/v2/api.h").symlink_to("../v2/target.h")  # same text
        before = ops.inputs_digest(self.fx.state(), ["headers/public/api.h"])
        shutil.rmtree(self.fx.root / "headers/public")
        (self.fx.root / "headers/public").symlink_to("v2")
        self.assertNotEqual(ops.inputs_digest(self.fx.state(), ["headers/public/api.h"]),
                            before)

    def test_the_scheduler_withholds_a_gate_with_an_unpinned_result(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        offered = lambda: [w["context"] for w in ops.ready_contexts(self.fx.state())
                           if w["action"] == "gate"]
        self.assertEqual(offered(), ["M0"])  # no receipt yet
        write(self.fx.root, ".imce-evidence/CTX-CORE/loose.json", "{}")
        self.assertEqual(offered(), ["M0"])  # raw output is outside the repository
        write(self.fx.root, "research/evidence/files/CTX-CORE/loose.json", "{}")
        self.assertEqual(offered(), [])

    def test_a_review_report_lives_under_evidence_files(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        subject = ops.review_subject(self.fx.state(), "CTX-CORE")
        write(self.fx.root, "docs/reviews/r.md", f"SUBJECT: {subject}\nVERDICT: return\n")
        with self.assertRaises(StateError):
            ops.add_evidence(self.fx.state(), "EVD-CORE-RV-OUT", "review", "codex", "fail",
                             "codex", ["docs/reviews/r.md"], ["core"], ["CLM-CORE"])


def assert_submodule_refused(case: "FixtureCase") -> None:
    """Commits the fixture, adds a submodule and expects loading to refuse."""
    RoundSixteenTests.commit_fixture(case)
    sub = case.fx.root / "vendor/ref"
    sub.mkdir(parents=True)
    RoundSixteenTests.git(case, "init", "-q", cwd=sub)
    write(sub, "api.h", "int f();\n")
    RoundSixteenTests.git(case, "add", "-A", cwd=sub)
    RoundSixteenTests.git(case, "commit", "-qm", "one", cwd=sub)
    RoundSixteenTests.git(case, "add", "vendor/ref")
    with case.assertRaises(StateError) as caught:
        case.fx.state()
    case.assertIn("submodule", str(caught.exception))


class CheckTests(FixtureCase):
    def check(self, spec: dict) -> str:
        return ops.run_check(self.fx.state(), spec)[0]

    def test_value_is_rejects_two_failures(self) -> None:
        write(self.fx.root, "a.json", '{"ok": false}')
        write(self.fx.root, "b.json", '{"ok": false}')
        equal = {"id": "x", "type": "value_equal", "left": {"file": "a.json", "pointer": "/ok"},
                 "right": {"file": "b.json", "pointer": "/ok"}}
        self.assertEqual(self.check(equal), "pass")
        self.assertEqual(self.check({"id": "y", "type": "value_is", "file": "a.json",
                                     "pointer": "/ok", "value": True}), "fail")
        self.assertEqual(self.check({"id": "z", "type": "value_is", "file": "a.json",
                                     "pointer": "/ok", "value": 0}), "fail")

    def test_null_never_equals(self) -> None:
        write(self.fx.root, "a.json", '{"c": null}')
        write(self.fx.root, "b.json", '{"c": null}')
        self.assertEqual(self.check({"id": "n", "type": "value_equal",
                                     "left": {"file": "a.json", "pointer": "/c"},
                                     "right": {"file": "b.json", "pointer": "/c"}}), "fail")

    def test_equality_is_typed_and_needs_a_value(self) -> None:
        for left, right in (("false", "0"), ('""', '""'), ("true", "1"), ("[]", "[]"),
                            ("{}", "{}"), ("[false]", "[0]"), ('{"a": 1}', '{"a": true}')):
            write(self.fx.root, "a.json", f'{{"c": {left}}}')
            write(self.fx.root, "b.json", f'{{"c": {right}}}')
            self.assertEqual(self.check({"id": "t", "type": "value_equal",
                                         "left": {"file": "a.json", "pointer": "/c"},
                                         "right": {"file": "b.json", "pointer": "/c"}}),
                             "fail", (left, right))

    def test_set_equal_compares_lists_only(self) -> None:
        write(self.fx.root, "a.json", '{"o": {"x": 1}}')
        write(self.fx.root, "b.json", '{"o": {"x": 2}}')
        self.assertEqual(self.check({"id": "s", "type": "set_equal",
                                     "left": {"file": "a.json", "pointer": "/o"},
                                     "right": {"file": "b.json", "pointer": "/o"}}), "fail")

    def test_contains_supports_several_versions(self) -> None:
        write(self.fx.root, "c.json", '{"version": "0.2.0"}')
        write(self.fx.root, "r.json", '{"versions": ["0.1.0", "0.2.0"]}')
        spec = {"id": "v", "type": "contains", "left": {"file": "c.json", "pointer": "/version"},
                "right": {"file": "r.json", "pointer": "/versions"}}
        self.assertEqual(self.check(spec), "pass")
        write(self.fx.root, "c.json", '{"version": "0.3.0"}')
        self.assertEqual(self.check(spec), "fail")

    def test_digest_checks_reject_null_and_wrong_digests(self) -> None:
        write(self.fx.root, "ref/data.txt", "reference\n")
        write(self.fx.root, "a.json", '{"sha256": null}')
        write(self.fx.root, "b.json", '{"sha256": null}')
        equal = {"id": "d", "type": "value_equal", "format": "sha256",
                 "left": {"file": "a.json", "pointer": "/sha256"},
                 "right": {"file": "b.json", "pointer": "/sha256"}}
        self.assertEqual(self.check(equal), "fail")
        digest = hashlib.sha256(b"reference\n").hexdigest()
        write(self.fx.root, "a.json", json.dumps({"sha256": digest}))
        of = {"id": "o", "type": "digest_of", "file": "a.json", "pointer": "/sha256",
              "path": "ref/data.txt"}
        self.assertEqual(self.check(of), "pass")
        write(self.fx.root, "ref/data.txt", "changed\n")
        self.assertEqual(self.check(of), "fail")

    def test_missing_operand_is_pending(self) -> None:
        self.assertEqual(self.check({"id": "p", "type": "value_is", "file": "none.json",
                                     "pointer": "/ok", "value": True}), "pending")


class RestrictionTests(FixtureCase):
    def test_brief_holds_only_the_relevant_state(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        text, sources = ops.build_context(self.fx.state(), "CTX-TIME")
        self.assertIn("Rule one.", text)
        self.assertIn("Input CTX-CORE", text)
        self.assertIn("Overlap OVL-CORE-TIME", text)
        self.assertIn("`kernels.time`", text)
        self.assertNotIn("COV-M0", text)
        self.assertIn("research/contexts/CTX-TIME.yaml", sources)
        self.assertIn("research/claims/CLM-CORE.yaml", sources)

    def test_oversized_brief_fails_without_truncation(self) -> None:
        with self.assertRaises(StateError) as caught:
            ops.build_context(self.fx.state(), "CTX-TIME", limit=200)
        self.assertIn("largest sections", str(caught.exception))

    def test_missing_reference_section_fails(self) -> None:
        path = self.fx.root / "research/contexts/CTX-TIME.yaml"
        path.write_text(path.read_text() + "references: ['docs/OS.md#no-such-section']\n")
        with self.assertRaises(StateError):
            ops.build_context(self.fx.state(), "CTX-TIME")

    def test_validate_reports_a_missing_reference_section(self) -> None:
        # Repair 2026-12-23-refs: many contexts cited a PLAN section by an
        # anchor no heading had; validate saw only that the file existed.
        path = self.fx.root / "research/contexts/CTX-TIME.yaml"
        base = path.read_text()
        path.write_text(base + "references: ['docs/OS.md#no-such-section']\n")
        self.assertIn("context CTX-TIME: missing reference section docs/OS.md#no-such-section",
                      validate(self.fx.state()))
        path.write_text(base + "references: ['docs/OS.md#binding-rules']\n")
        self.assertEqual(validate(self.fx.state()), [])
        path.write_text(base + "references: ['docs/OS.md']\n")
        self.assertEqual(validate(self.fx.state()), [])
        path.write_text(base + "references: ['docs#binding-rules']\n")
        self.assertTrue(any("missing reference section docs#binding-rules" in p
                            for p in validate(self.fx.state())))


class CommandLineTests(FixtureCase):
    def test_commands_exit_codes(self) -> None:
        root = ["--root", str(self.fx.root)]
        self.assertEqual(quiet(main, root + ["validate"]), 0)
        self.assertEqual(quiet(main, root + ["cover", "M0"]), 1)
        self.assertEqual(quiet(main, root + ["glue", "CTX-CORE"]), 2)
        self.assertEqual(quiet(main, root + ["context", "active", "CTX-CORE",
                                             "--implementer", "claude"]), 0)
        self.assertEqual(quiet(main, root + ["status", "--write"]), 0)
        self.assertTrue((self.fx.root / "docs/STATUS.md").is_file())
        self.assertEqual(quiet(main, root + ["context", "build", "CTX-CORE"]), 0)
        self.assertTrue((self.fx.root / ".ai/generated/CTX-CORE.md").is_file())

    def test_stale_claims_exit_with_their_own_code(self) -> None:
        root = ["--root", str(self.fx.root)]
        self.assertEqual(quiet(main, root + ["claim", "stale"]), 0)
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "core/extra.h", "// changed\n")
        self.assertEqual(quiet(main, root + ["claim", "stale"]), 3)

    def test_stdout_brief_writes_nothing(self) -> None:
        root = ["--root", str(self.fx.root)]
        self.assertEqual(quiet(main, root + ["context", "build", "CTX-TIME", "--stdout"]), 0)
        self.assertFalse((self.fx.root / ".ai").exists())

    def test_evidence_command(self) -> None:
        write(self.fx.root, ".imce-evidence/x.txt", "ok\n")
        self.fx.proposed_claim()
        root = ["--root", str(self.fx.root)]
        begin = ops.inputs_digest(self.fx.state(), [])  # `run begin` with no --tested
        args = root + ["evidence", "add", "EVD-X", "--type", "build", "--by", "ci",
                       "--verdict", "fail", "--cmd", "make", "--source",
                       ".imce-evidence/x.txt", "--supports", "CLM-CORE",
                       "--begin", begin]
        self.assertEqual(quiet(main, args), 0)
        self.assertEqual(quiet(main, args), 2)  # evidence is never overwritten

    def test_repository_state_is_valid(self) -> None:
        result = subprocess.run([sys.executable, str(ROOT / "tools/imce-os"), "validate"],
                                capture_output=True, text=True, check=False)
        self.assertEqual(result.returncode, 0, result.stderr)


class ExtensionResolutionTests(FixtureCase):
    """Failure resolution in the node's own view (2026-12-11): an extension's
    content never reopens the earlier node's failures; the extension proves
    the aggregate, by name, with a result bound to its own content."""

    record = RoundTwentyFourTests.record

    def nest(self, core: str, time: str) -> None:
        for name, old, new in (("contexts/CTX-CORE.yaml", "paths: [core]", f"paths: [{core}]"),
                               ("contexts/CTX-TIME.yaml", "paths: [time]", f"paths: [{time}]"),
                               ("overlaps/OVL-CORE-TIME.yaml", "file: core/api.json",
                                f"file: {core}/api.json"),
                               ("overlaps/OVL-CORE-TIME.yaml", "file: time/api.json",
                                f"file: {time}/api.json")):
            path = self.fx.root / "research" / name
            path.write_text(path.read_text().replace(old, new))

    def test_an_integration_result_names_the_earlier_output_itself(self) -> None:
        self.nest("lib/core", "lib/core/time")
        self.fx.deliver("CTX-CORE", "lib/core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "lib/core/time", "double", "claude", "codex",
                        tested=["lib", "lib/core/time"], reviewed=["lib/core/time"])
        self.assertIn("output lib/core/time extends lib/core of CTX-CORE: cite a fresh "
                      "passing integration result with --tested lib/core",
                      ops.glue_blockers(self.fx.state(), "CTX-TIME"))

    def test_a_pass_made_with_the_extension_present_hands_its_changes_on(self) -> None:
        # The earlier node's pass was made with the extension present; the
        # extension then changes (here: its content is reverted). The earlier
        # failure stays resolved, and the extension must integrate again.
        self.nest("core", "core/time")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        self.record("EVD-CORE-B-F", "fail", ["core"], "2026-01-01T00:00:01+00:00")
        ops.set_status(self.fx.state(), "CTX-TIME", "active", implementer="claude")
        write(self.fx.root, "core/time/api.json", '{"precision": "double"}')
        self.record("EVD-CORE-B-P", "pass", ["core"], "2026-01-01T00:00:02+00:00")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")  # re-review
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "core/time", "double", "claude", "codex",
                        tested=["core", "core/time"], reviewed=["core", "core/time"])
        self.assertEqual(ops.integration_problems(self.fx.state(), "CTX-TIME"), [])
        (self.fx.root / "core/time/api.json").unlink()
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        self.assertTrue(ops.integration_problems(self.fx.state(), "CTX-TIME"))


    def test_a_route_through_the_extension_counts_by_link_text(self) -> None:
        # The earlier node's link leads through the extension's link back to
        # its own file; the extension's link appearing or going away changes
        # nothing the earlier node hashes.
        self.nest("core", "core/time")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "core/f.json", "{}")
        (self.fx.root / "core/a").symlink_to("time/b")
        self.record("EVD-CORE-L-F", "fail", ["core"], "2026-01-01T00:00:01+00:00")
        ops.set_status(self.fx.state(), "CTX-TIME", "active", implementer="claude")
        write(self.fx.root, "core/time/api.json", '{"precision": "double"}')
        (self.fx.root / "core/time/b").symlink_to("../f.json")
        self.record("EVD-CORE-L-P", "pass", ["core"], "2026-01-01T00:00:02+00:00")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        (self.fx.root / "core/time/b").unlink()
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])


class SharedPathTests(FixtureCase):
    """Shared paths in a node's view (2026-12-12, OS.md "Shared paths"): a
    result binds a shared path only when it names it, so another node's
    entry in a shared file does not reopen a node that tested the directory
    around it. The fixture's shared paths are NOTICE and .github/workflows."""

    record = RoundTwentyFourTests.record

    def setUp(self) -> None:
        super().setUp()
        write(self.fx.root, ".github/dependabot.yml", "version: 2\n")
        write(self.fx.root, ".github/workflows/ci.yml", "on: push\n")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")

    def test_a_shared_path_inside_a_tested_directory_is_not_bound(self) -> None:
        self.record("EVD-CORE-GH-F", "fail", [".github"], "2026-01-01T00:00:01+00:00")
        self.record("EVD-CORE-GH-P", "pass", [".github"], "2026-01-01T00:00:02+00:00")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        write(self.fx.root, ".github/workflows/ci.yml", "on: pull_request\n")
        write(self.fx.root, ".github/workflows/new.yml", "on: push\n")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        write(self.fx.root, ".github/dependabot.yml", "version: 3\n")  # not shared
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"),
                         ["EVD-CORE-GH-F"])

    def test_a_named_shared_path_is_bound(self) -> None:
        for tag, tested in (("WF", [".github/workflows"]), ("CI", [".github/workflows/ci.yml"]),
                            ("NOTICE", ["NOTICE"])):
            with self.subTest(tested=tested):
                write(self.fx.root, "NOTICE", "Notice\n")
                write(self.fx.root, ".github/workflows/ci.yml", "on: push\n")
                self.record(f"EVD-CORE-{tag}-F", "fail", tested, "2026-01-01T00:00:01+00:00")
                self.record(f"EVD-CORE-{tag}-P", "pass", tested, "2026-01-01T00:00:02+00:00")
                self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
                write(self.fx.root, "NOTICE", "Notice\nEntry\n")
                write(self.fx.root, ".github/workflows/ci.yml", "on: pull_request\n")
                self.assertIn(f"EVD-CORE-{tag}-F",
                              ops.unresolved_failures(self.fx.state(), "CLM-CORE"))

    def test_the_plain_content_hash_keeps_shared_paths(self) -> None:
        before = ops.owned_hash(self.fx.state(), None, ".github")
        view = ops.owned_hash(self.fx.state(), "CTX-CORE", ".github")
        write(self.fx.root, ".github/workflows/ci.yml", "on: pull_request\n")
        self.assertNotEqual(ops.owned_hash(self.fx.state(), None, ".github"), before)
        self.assertEqual(ops.owned_hash(self.fx.state(), "CTX-CORE", ".github"), view)


class WorkflowTriggerTests(unittest.TestCase):
    """CLM-OS-CI: CI runs only at milestones (docs/OS.md section 3). Reads the
    repository's own workflows; a check of their configuration, not of
    GitHub's behaviour, which the recorded CI runs show."""

    def test_ci_and_build_run_only_at_milestones(self) -> None:
        for name in ("ci", "build"):
            flow = yaml.safe_load((ROOT / f".github/workflows/{name}.yml").read_text())
            on = flow[True]  # YAML 1.1 reads the key `on` as true
            self.assertEqual(on["push"], {"branches": ["main"]}, name)
            self.assertEqual(set(on["pull_request"]), {"types"}, name)  # no path or branch filter
            self.assertEqual(sorted(on["pull_request"]["types"]),
                             ["opened", "ready_for_review", "reopened", "synchronize"], name)
            self.assertIsNone(on["workflow_dispatch"], name)
            self.assertEqual(set(on), {"push", "pull_request", "workflow_dispatch"}, name)
            self.assertEqual(flow["concurrency"], {
                "group": "${{ github.workflow }}-"
                         "${{ github.event.pull_request.number || github.run_id }}",
                "cancel-in-progress": True}, name)
            for job_id, job in flow["jobs"].items():
                expected = "${{ !github.event.pull_request.draft }}"
                if (name, job_id) == ("ci", "status-page"):
                    # P9: the status page is regenerated on main after a merge.
                    expected = ("${{ github.event_name == 'push' && "
                                "github.ref == 'refs/heads/main' }}")
                self.assertEqual(job.get("if"), expected, f"{name}/{job_id}")


if __name__ == "__main__":
    unittest.main()
