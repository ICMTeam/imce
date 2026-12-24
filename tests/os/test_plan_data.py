# SPDX-License-Identifier: Apache-2.0
"""Tests of the plan data decision of 24 December 2026 (research/runs/CTX-OS.jsonl,
lead-decision event): a valid edit of the plan data must not make the tool's
claims stale, because every glued node then counts as unsound; that the plan
data is valid is checked by validate on every change, not by a sealed claim.

Plan data, spelled out here independently of the code: research/contexts,
research/covers and research/project.yaml (named by the lead) and
research/overlaps (by the same reasoning: validate and the overlap checks
cover it on every change).

Expected outcomes follow from the lead's decision and docs/OS.md, not from
the code.
"""

from __future__ import annotations

import os
import re
import sys
import unittest
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from imce_os import ops  # noqa: E402
from imce_os.model import StateError, validate  # noqa: E402
from test_imce_os import FixtureCase, context, write  # noqa: E402

PLAN = ("research/contexts", "research/covers", "research/overlaps", "research/project.yaml")
DECLARED = "is plan data, which validate checks on every change; a claim does not bind it"


def edit_yaml(path: Path, change) -> None:
    data = yaml.safe_load(path.read_text())
    change(data)
    path.write_text(yaml.safe_dump(data, sort_keys=False))


class ValidPlanEditsReopenNothing(FixtureCase):
    """CTX-CORE stands for CTX-OS (its results name only its own output),
    CTX-TIME for a consumer, CTX-EXTRA for the node whose plan entry is
    edited."""

    def setUp(self) -> None:
        super().setUp()
        root = self.fx.root
        write(root, "research/contexts/CTX-EXTRA.yaml",
              context("CTX-EXTRA", "M1", "[]", inputs="[CTX-CORE]", outputs="[extra]"))
        edit_yaml(root / "research/covers/COV-M1.yaml",
                  lambda d: d["requirements"].update(extra=["CTX-EXTRA"]))
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-TIME")
        self.assert_sound()

    def assert_sound(self) -> None:
        state = self.fx.state()
        self.assertEqual(validate(state), [])
        for ctx in ("CTX-CORE", "CTX-TIME"):
            self.assertEqual(ops.context_health(state, ctx), [], ctx)
        offered = {(i["action"], i["context"]) for i in ops.ready_contexts(state)}
        self.assertFalse({a for a in offered if a[1] in ("CTX-CORE", "CTX-TIME")}, offered)
        self.assertEqual(ops.stale_claims(state), {})

    def test_a_valid_edit_of_another_nodes_acceptance_text_reopens_nothing(self) -> None:
        edit_yaml(self.fx.root / "research/contexts/CTX-EXTRA.yaml",
                  lambda d: d["acceptance"][0].update(text="It works in 3D."))
        self.assert_sound()

    def test_a_valid_edit_of_a_cover_reopens_nothing(self) -> None:
        edit_yaml(self.fx.root / "research/covers/COV-M1.yaml",
                  lambda d: d.update(target="Time and extras"))
        self.assert_sound()

    def test_a_valid_edit_of_an_overlap_reopens_nothing(self) -> None:
        edit_yaml(self.fx.root / "research/overlaps/OVL-CORE-TIME.yaml",
                  lambda d: d["checks"][0].update(id="working-precision"))
        self.assert_sound()

    def test_a_valid_edit_of_the_project_file_reopens_nothing(self) -> None:
        edit_yaml(self.fx.root / "research/project.yaml",
                  lambda d: d["gates"][1].update(date="2027-01-04"))
        self.assert_sound()
        write(self.fx.root, "docs/new-shared.md", "Shared.\n")
        edit_yaml(self.fx.root / "research/project.yaml",
                  lambda d: d["shared_paths"].append("docs/new-shared.md"))
        self.assert_sound()

    def test_an_invalid_acceptance_edit_is_refused_by_validate(self) -> None:
        edit_yaml(self.fx.root / "research/contexts/CTX-EXTRA.yaml",
                  lambda d: d["acceptance"].append(dict(d["acceptance"][0])))
        self.assertIn("context CTX-EXTRA: duplicate acceptance ids", validate(self.fx.state()))

    def test_an_invalid_cover_edit_is_refused_by_validate(self) -> None:
        edit_yaml(self.fx.root / "research/covers/COV-M1.yaml",
                  lambda d: d["requirements"].update(extra=["CTX-NONE"]))
        self.assertIn("cover COV-M1: unknown context CTX-NONE", validate(self.fx.state()))

    def test_an_invalid_overlap_edit_is_refused_by_validate(self) -> None:
        edit_yaml(self.fx.root / "research/overlaps/OVL-CORE-TIME.yaml",
                  lambda d: d["checks"][0].update(type="roughly_equal"))
        self.assertIn("overlap OVL-CORE-TIME: unknown check type roughly_equal",
                      validate(self.fx.state()))

    def test_an_invalid_project_edit_is_refused_by_validate(self) -> None:
        edit_yaml(self.fx.root / "research/project.yaml",
                  lambda d: d["gates"][1].update(date="not a date"))
        self.assertIn("project.yaml gate M1: not an ISO date: 'not a date'",
                      validate(self.fx.state()))

    def test_a_shared_path_inside_a_nodes_output_is_refused_by_validate(self) -> None:
        # The one shared-path edit that would change what a result naming
        # only its node's outputs binds.
        edit_yaml(self.fx.root / "research/project.yaml",
                  lambda d: d["shared_paths"].append("core/api.json"))
        self.assertIn("context CTX-CORE: output core overlaps a shared path",
                      validate(self.fx.state()))


class ClaimsDoNotBindPlanData(FixtureCase):
    def claim(self, inputs: str) -> None:
        write(self.fx.root, "research/claims/CLM-CORE.yaml", f"""
            kind: Claim
            id: CLM-CORE
            context: CTX-CORE
            acceptance: A1
            statement: CTX-CORE works.
            status: proposed
            inputs: {inputs}
            """)

    def record(self, evd_id: str) -> None:
        write(self.fx.root, f"research/evidence/files/CTX-CORE/{evd_id}.json", "{}")
        ops.add_evidence(self.fx.state(), evd_id, "test", "ci", "pass", "t",
                         [f"research/evidence/files/CTX-CORE/{evd_id}.json"], ["core"],
                         ["CLM-CORE"])

    def test_validate_and_evidence_add_refuse_declared_plan_data(self) -> None:
        write(self.fx.root, "core/api.json", "{}")
        for n, rel in enumerate((*PLAN, "research/contexts/CTX-CORE.yaml",
                                 "research/overlaps/OVL-CORE-TIME.yaml")):
            with self.subTest(rel=rel):
                self.claim(f"[core, '{rel}']")
                self.assertIn(f"claim CLM-CORE: input {rel} {DECLARED}",
                              validate(self.fx.state()))
                with self.assertRaisesRegex(StateError, f"input {rel} is plan data"):
                    self.record(f"EVD-CORE-T-{n}")

    def test_a_declared_link_into_plan_data_is_refused(self) -> None:
        write(self.fx.root, "core/api.json", "{}")
        os.symlink("../research/project.yaml", self.fx.root / "core/plan")
        self.claim("[core, core/plan]")
        self.assertIn(f"claim CLM-CORE: input core/plan {DECLARED}", validate(self.fx.state()))

    def test_seal_refuses_a_claim_citing_a_result_that_tested_plan_data(self) -> None:
        write(self.fx.root, "core/api.json", "{}")
        os.symlink("../research/project.yaml", self.fx.root / "core/plan")
        os.symlink("research/covers", self.fx.root / "alias")
        cases = ("research/covers", "research/overlaps", "research/contexts/CTX-CORE.yaml",
                 "research/project.yaml", "core/plan", "alias/COV-M0.yaml")
        for n, rel in enumerate(cases):
            with self.subTest(rel=rel), self.assertRaisesRegex(
                    StateError, r"CLM-CORE: cites results that tested plan data \("
                    + rel.replace(".", r"\.") + r"\)"):
                self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                                tag=str(n), tested=["core", rel])
            self.assertNotIn("input_hashes", yaml.safe_load(
                (self.fx.root / "research/claims/CLM-CORE.yaml").read_text()))

    def test_validate_refuses_a_claim_sealed_over_plan_data(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        os.symlink("../research/covers", self.fx.root / "core/plan")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        for key in ("research/project.yaml", "core/plan"):
            with self.subTest(key=key):
                edit_yaml(path, lambda d: d["input_hashes"].update({key: "0" * 64}))
                self.assertIn(f"claim CLM-CORE: sealed over plan data ({key}); a claim "
                              "does not bind it", validate(self.fx.state()))
                edit_yaml(path, lambda d: d["input_hashes"].pop(key))
        self.assertEqual(validate(self.fx.state()), [])

    def test_validate_refuses_non_normal_seal_keys_and_their_plan_data(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        for key in ("./research/project.yaml", "research//covers",
                    "core/../research/project.yaml"):
            with self.subTest(key=key):
                edit_yaml(path, lambda d: d["input_hashes"].update({key: "0" * 64}))
                problems = validate(self.fx.state())
                self.assertIn(f"claim CLM-CORE: input_hashes key {key!r} is not a repository "
                              "path in normal form", problems)
                self.assertIn(f"claim CLM-CORE: sealed over plan data ({key}); a claim "
                              "does not bind it", problems)
                edit_yaml(path, lambda d: d["input_hashes"].pop(key))
        self.assertEqual(validate(self.fx.state()), [])

    def test_a_non_normal_or_linked_reference_to_plan_data_is_refused(self) -> None:
        write(self.fx.root, "core/api.json", "{}")
        os.symlink("../research/project.yaml", self.fx.root / "core/plan")
        self.fx.proposed_claim()
        ctx = self.fx.root / "research/contexts/CTX-CORE.yaml"
        for n, ref in enumerate(("./research/project.yaml", "research//project.yaml",
                                 "core/../research/project.yaml", "core/plan")):
            with self.subTest(ref=ref):
                edit_yaml(ctx, lambda d: d.update(references=[ref]))
                problems = validate(self.fx.state())
                self.assertIn(f"context CTX-CORE: reference {ref} {DECLARED}", problems)
                if ref != "core/plan":
                    self.assertIn(f"context CTX-CORE: reference {ref} must name a repository "
                                  "path in normal form", problems)
                with self.assertRaisesRegex(StateError, "is plan data"):
                    self.record(f"EVD-CORE-N-{n}")
        # A legitimate document reference stays accepted.
        write(self.fx.root, "docs/guide.md", "# Guide\n\n## Rules\n\nText.\n")
        edit_yaml(ctx, lambda d: d.update(references=["docs/guide.md#rules"]))
        self.assertEqual(validate(self.fx.state()), [])

    def test_an_export_through_a_linked_parent_into_plan_data(self) -> None:
        # Refused by validate, and in any case it binds the route, not the
        # plan data, for the producer's exports and a consumer's result.
        write(self.fx.root, "core/api.json", "{}")
        os.symlink("../research", self.fx.root / "core/plan")
        ctx = self.fx.root / "research/contexts/CTX-CORE.yaml"
        edit_yaml(ctx, lambda d: d.update(exports=["core/api.json", "core/plan/project.yaml"]))
        self.assertIn("context CTX-CORE: export core/plan/project.yaml is plan data, which "
                      "validate checks on every change; a claim does not bind it",
                      validate(self.fx.state()))
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        state = self.fx.state()
        before = (ops.exports(state, "CTX-CORE"), ops.tested_hash(state, "CTX-TIME", "core"))
        edit_yaml(self.fx.root / "research/project.yaml",
                  lambda d: d["gates"][1].update(date="2027-01-04"))
        state = self.fx.state()
        self.assertEqual((ops.exports(state, "CTX-CORE"),
                          ops.tested_hash(state, "CTX-TIME", "core")), before)
        self.assertEqual(ops.claim_staleness(state, "CLM-CORE"), [])
        write(self.fx.root, "core/api.json", '{"changed": 1}')  # still bound
        self.assertNotEqual(ops.tested_hash(self.fx.state(), "CTX-TIME", "core"), before[1])
        # The route is bound: the same spelling led to another plan-data file
        # with identical bytes is a change for producer and consumer alike.
        state = self.fx.state()
        before = (ops.exports(state, "CTX-CORE"), ops.tested_hash(state, "CTX-TIME", "core"))
        twin = self.fx.root / "research/covers/twin/project.yaml"
        twin.parent.mkdir()
        twin.write_bytes((self.fx.root / "research/project.yaml").read_bytes())
        (self.fx.root / "core/plan").unlink()
        os.symlink("../research/covers/twin", self.fx.root / "core/plan")
        state = self.fx.state()
        after = (ops.exports(state, "CTX-CORE"), ops.tested_hash(state, "CTX-TIME", "core"))
        self.assertNotEqual(after[0]["core/plan/project.yaml"],
                            before[0]["core/plan/project.yaml"])
        self.assertEqual(after[0]["core/api.json"], before[0]["core/api.json"])
        self.assertNotEqual(after[1], before[1])

    def test_references_must_be_a_list_of_plain_paths_at_every_boundary(self) -> None:
        # A mapping, an absolute spelling, and a route through a link (here
        # through a plan-data file that is itself a link) are refused by
        # validate, evidence add and claim seal; nothing is recorded or sealed.
        write(self.fx.root, "core/api.json", "{}")
        write(self.fx.root, "plans/first.yaml",
              (self.fx.root / "research/project.yaml").read_text())
        (self.fx.root / "research/project.yaml").unlink()
        os.symlink("../plans/first.yaml", self.fx.root / "research/project.yaml")
        os.symlink("../research", self.fx.root / "core/plan")
        self.assertEqual(validate(self.fx.state()), [])
        ctx = self.fx.root / "research/contexts/CTX-CORE.yaml"
        absolute = str(self.fx.root / "research/project.yaml")
        cases = (({"research/project.yaml": True}, "references must be a list of paths"),
                 ([absolute], f"reference {absolute} {DECLARED}"),
                 ([absolute], f"reference {absolute} must name a repository path in normal "
                              "form"),
                 (["core/plan/project.yaml"], f"reference core/plan/project.yaml {DECLARED}"),
                 (["core/plan/project.yaml"], "reference core/plan/project.yaml is or lies "
                                              "behind a link; name the file itself"))
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        claim = self.fx.root / "research/claims/CLM-CORE.yaml"
        edit_yaml(claim, lambda d: (d.update(status="proposed"), d.pop("input_hashes"),
                                    d.pop("sealed_at"), d.pop("sealed_commit")))
        records = sorted(p.name for p in (self.fx.root / "research/evidence").glob("*.yaml"))
        for n, (refs, message) in enumerate(cases):
            with self.subTest(refs=refs, message=message):
                edit_yaml(ctx, lambda d: d.update(references=refs))
                self.assertIn(f"context CTX-CORE: {message}", validate(self.fx.state()))
                with self.assertRaisesRegex(StateError, re.escape(message)):
                    self.record(f"EVD-CORE-L-{n}")
                with self.assertRaisesRegex(StateError, re.escape(message)):
                    ops.seal_claim(self.fx.state(), "CLM-CORE")
                self.assertEqual(sorted(p.name for p in (
                    self.fx.root / "research/evidence").glob("*.yaml")), records)
                self.assertNotIn("input_hashes", yaml.safe_load(claim.read_text()))
                for f in (self.fx.root / "research/evidence/files/CTX-CORE").glob("EVD-*"):
                    f.unlink()
        # The same route as a tested path is refused at seal.
        edit_yaml(ctx, lambda d: d.pop("references"))
        with self.assertRaisesRegex(StateError, r"tested plan data \(core/plan/project\.yaml\)"):
            self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="L",
                            tested=["core", "core/plan/project.yaml"])

    def test_a_context_reference_to_plan_data_is_refused(self) -> None:
        refs = ("research/project.yaml", "research/contexts/CTX-TIME.yaml",
                "research/covers/COV-M0.yaml", "research/overlaps/OVL-CORE-TIME.yaml#x")
        ctx = self.fx.root / "research/contexts/CTX-CORE.yaml"
        self.fx.proposed_claim()
        write(self.fx.root, "core/api.json", "{}")
        for n, ref in enumerate(refs):
            with self.subTest(ref=ref):
                edit_yaml(ctx, lambda d: d.update(references=[ref]))
                self.assertIn(f"context CTX-CORE: reference {ref} {DECLARED}",
                              validate(self.fx.state()))
                with self.assertRaisesRegex(StateError, f"its context: reference {ref} is "
                                            "plan data"):
                    self.record(f"EVD-CORE-R-{n}")
        # A reference added after the evidence was recorded is refused at seal.
        edit_yaml(ctx, lambda d: d.pop("references"))
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        edit_yaml(path, lambda d: d.update(status="proposed"))
        edit_yaml(ctx, lambda d: d.update(references=["research/project.yaml"]))
        with self.assertRaisesRegex(StateError, r"CLM-CORE: its context: reference "
                                    r"research/project\.yaml is plan data"):
            ops.seal_claim(self.fx.state(), "CLM-CORE")

    def test_a_directory_around_plan_data_binds_the_rest_of_it(self) -> None:
        # As for a shared path: a result naming ``research`` binds what is
        # inside it except the plan data, which it cannot bind.
        write(self.fx.root, "research/interfaces/core.json", "{}")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                        tested=["core", "research"])
        edit_yaml(self.fx.root / "research/contexts/CTX-TIME.yaml",
                  lambda d: d["acceptance"][0].update(text="It works in 3D."))
        edit_yaml(self.fx.root / "research/covers/COV-M1.yaml",
                  lambda d: d.update(target="Time again"))
        edit_yaml(self.fx.root / "research/overlaps/OVL-CORE-TIME.yaml",
                  lambda d: d["checks"][0].update(id="working-precision"))
        edit_yaml(self.fx.root / "research/project.yaml",
                  lambda d: d["gates"][1].update(date="2027-01-04"))
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), [])
        write(self.fx.root, "research/interfaces/core.json", '{"changed": 1}')
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), ["research"])

    def test_a_link_into_plan_data_counts_by_its_text(self) -> None:
        write(self.fx.root, "core/api.json", "{}")
        os.symlink("../research/project.yaml", self.fx.root / "core/plan")
        os.makedirs(self.fx.root / "core/sub")
        os.symlink("../../research", self.fx.root / "core/sub/research")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        edit_yaml(self.fx.root / "research/project.yaml",
                  lambda d: d["gates"][1].update(date="2027-01-04"))
        edit_yaml(self.fx.root / "research/covers/COV-M1.yaml",
                  lambda d: d.update(target="Time again"))
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), [])
        (self.fx.root / "core/plan").unlink()
        os.symlink("../research/covers", self.fx.root / "core/plan")
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), ["core"])


class CtxOsBindsNoPlanData(unittest.TestCase):
    @staticmethod
    def touches_plan(rel: str) -> bool:
        return any(rel == p or rel.startswith(p + "/") or p.startswith(rel + "/") for p in PLAN)

    def test_ctx_os_outputs_and_claim_inputs_hold_no_plan_data(self) -> None:
        ctx = yaml.safe_load((ROOT / "research/contexts/CTX-OS.yaml").read_text())
        for out in ctx["outputs"]["paths"]:
            self.assertFalse(self.touches_plan(out), out)
        for name in ("CLM-OS-VALID", "CLM-OS-REFUSALS", "CLM-OS-CI"):
            claim = yaml.safe_load((ROOT / f"research/claims/{name}.yaml").read_text())
            for rel in claim["inputs"]:
                self.assertFalse(self.touches_plan(rel), f"{name}: {rel}")


if __name__ == "__main__":
    unittest.main()
