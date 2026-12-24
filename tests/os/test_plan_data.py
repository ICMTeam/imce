# SPDX-License-Identifier: Apache-2.0
"""Tests of the plan data decision of 24 December 2026 (research/runs/CTX-OS.jsonl,
lead-decision event): a valid edit of the plan data (research/contexts,
research/covers, research/project.yaml) must not make the tool's claims stale,
because every glued node then counts as unsound; that the plan data is valid
is checked by validate on every change, not by a sealed claim.

Expected outcomes follow from the lead's decision and docs/OS.md, not from
the code.
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from imce_os import ops  # noqa: E402
from imce_os.model import PLAN_DATA, StateError, validate  # noqa: E402
from test_imce_os import FixtureCase, context, write  # noqa: E402


def edit_yaml(path: Path, change) -> None:
    data = yaml.safe_load(path.read_text())
    change(data)
    path.write_text(yaml.safe_dump(data, sort_keys=False))


class ValidPlanEditsReopenNothing(FixtureCase):
    """CTX-CORE stands for CTX-OS (claims bound to its own outputs), CTX-TIME
    for a consumer, CTX-EXTRA for the node whose plan entry is edited."""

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
        self.assertEqual(validate(self.fx.state()), [])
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

    def test_a_valid_edit_of_the_project_file_reopens_nothing(self) -> None:
        edit_yaml(self.fx.root / "research/project.yaml",
                  lambda d: d["gates"][1].update(date="2027-01-04"))
        self.assert_sound()

    def test_an_invalid_acceptance_edit_is_refused_by_validate(self) -> None:
        edit_yaml(self.fx.root / "research/contexts/CTX-EXTRA.yaml",
                  lambda d: d["acceptance"].append(dict(d["acceptance"][0])))
        self.assertIn("context CTX-EXTRA: duplicate acceptance ids", validate(self.fx.state()))

    def test_an_invalid_cover_edit_is_refused_by_validate(self) -> None:
        edit_yaml(self.fx.root / "research/covers/COV-M1.yaml",
                  lambda d: d["requirements"].update(extra=["CTX-NONE"]))
        self.assertIn("cover COV-M1: unknown context CTX-NONE", validate(self.fx.state()))

    def test_an_invalid_project_edit_is_refused_by_validate(self) -> None:
        edit_yaml(self.fx.root / "research/project.yaml",
                  lambda d: d["gates"][1].update(date="not a date"))
        self.assertIn("project.yaml gate M1: not an ISO date: 'not a date'",
                      validate(self.fx.state()))


class ClaimsDoNotBindPlanData(FixtureCase):
    def claim(self, inputs: str, status: str = "proposed", extra: str = "") -> Path:
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        write(self.fx.root, "research/claims/CLM-CORE.yaml", f"""
            kind: Claim
            id: CLM-CORE
            context: CTX-CORE
            acceptance: A1
            statement: CTX-CORE works.
            status: {status}
            inputs: {inputs}
            {extra}
            """)
        return path

    def test_validate_and_evidence_add_refuse_declared_plan_data(self) -> None:
        write(self.fx.root, "core/api.json", "{}")
        write(self.fx.root, "research/evidence/files/CTX-CORE/t.json", "{}")
        for rel in (*PLAN_DATA, "research/contexts/CTX-CORE.yaml"):
            self.claim(f"[core, '{rel}']")
            self.assertIn(f"claim CLM-CORE: input {rel} is plan "
                          "data, which validate checks on every change; a claim does not "
                          "bind it", validate(self.fx.state()), rel)
            with self.assertRaisesRegex(StateError, "plan data"):
                ops.add_evidence(self.fx.state(), "EVD-CORE-T", "test", "ci", "pass", "t",
                                 ["research/evidence/files/CTX-CORE/t.json"], ["core"],
                                 ["CLM-CORE"])

    def test_seal_refuses_a_claim_citing_a_result_that_tested_plan_data(self) -> None:
        for rel in ("research/covers", "research/contexts/CTX-CORE.yaml",
                    "research/project.yaml"):
            with self.subTest(rel=rel), self.assertRaisesRegex(
                    StateError, r"CLM-CORE: cites results that tested plan data \("
                    + rel.replace(".", r"\.") + r"\)"):
                self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                                tag=str(abs(hash(rel)) % 1000), tested=["core", rel])
            self.assertNotIn("input_hashes", yaml.safe_load(
                (self.fx.root / "research/claims/CLM-CORE.yaml").read_text()))

    def test_validate_refuses_a_claim_sealed_over_plan_data(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        path = self.fx.root / "research/claims/CLM-CORE.yaml"
        edit_yaml(path, lambda d: d["input_hashes"].update(
            {"research/project.yaml": "0" * 64}))
        self.assertIn("claim CLM-CORE: sealed over plan data "
                      "(research/project.yaml); a claim does not bind it",
                      validate(self.fx.state()))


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
        edit_yaml(self.fx.root / "research/project.yaml",
                  lambda d: d["gates"][1].update(date="2027-01-04"))
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), [])
        write(self.fx.root, "research/interfaces/core.json", '{"changed": 1}')
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), ["research"])


class CtxOsBindsNoPlanData(unittest.TestCase):
    def test_ctx_os_outputs_and_claim_inputs_hold_no_plan_data(self) -> None:
        ctx = yaml.safe_load((ROOT / "research/contexts/CTX-OS.yaml").read_text())
        for out in ctx["outputs"]["paths"]:
            self.assertFalse(any(out == p or out.startswith(p + "/") or p.startswith(out + "/")
                                 for p in PLAN_DATA), out)
        for name in ("CLM-OS-VALID", "CLM-OS-REFUSALS", "CLM-OS-CI"):
            claim = yaml.safe_load((ROOT / f"research/claims/{name}.yaml").read_text())
            for rel in claim["inputs"]:
                self.assertFalse(any(rel == p or rel.startswith(p + "/") or p.startswith(rel + "/")
                                     for p in PLAN_DATA), f"{name}: {rel}")


if __name__ == "__main__":
    unittest.main()
