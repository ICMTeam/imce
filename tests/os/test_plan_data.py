# SPDX-License-Identifier: Apache-2.0
"""Tests of the plan data decisions of 24 December 2026 (research/runs/CTX-OS.jsonl,
the two lead-decision events of that day).

(a) CTX-OS's own claims and evidence do not take plan data (research/contexts,
research/covers, research/project.yaml) as input, and an edit of plan data that
validate accepts leaves CTX-OS and its consumers sound.
(b) validate refuses any claim input, context reference, export or seal key
that resolves onto plan data, passes through a symbolic link, or is not in
normal form, with a test for each refusal.

The plan data paths are spelled out here independently of the code. Expected
outcomes follow from the lead's decisions and docs/OS.md, not from the code.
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

PLAN = ("research/contexts", "research/covers", "research/project.yaml")
PLAN_DATA = "is plan data, which validate checks on every change; a claim does not bind it"
LINKED = "is or lies behind a symbolic link"
NOT_NORMAL = "is not a repository path in normal form"


def edit_yaml(path: Path, change) -> None:
    data = yaml.safe_load(path.read_text())
    change(data)
    path.write_text(yaml.safe_dump(data, sort_keys=False))


class ValidPlanEditsReopenNothing(FixtureCase):
    """(a) CTX-CORE stands for CTX-OS (its results name only its own
    output), CTX-TIME for a consumer, CTX-EXTRA for the node whose plan entry
    is edited."""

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

    def test_a_directory_around_plan_data_binds_the_rest_of_it(self) -> None:
        # As for a shared path: a result naming ``research`` binds what is
        # inside it except the plan data.
        write(self.fx.root, "research/interfaces/core.json", "{}")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2",
                        tested=["core", "research"])
        edit_yaml(self.fx.root / "research/contexts/CTX-EXTRA.yaml",
                  lambda d: d["acceptance"][0].update(text="It works in 3D."))
        edit_yaml(self.fx.root / "research/covers/COV-M1.yaml",
                  lambda d: d.update(target="Time again"))
        edit_yaml(self.fx.root / "research/project.yaml",
                  lambda d: d["gates"][1].update(date="2027-01-04"))
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), [])
        write(self.fx.root, "research/interfaces/core.json", '{"changed": 1}')
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), ["research"])


class RefusalRule(FixtureCase):
    """(b) Each refusal, at validate (and, for what a record or seal would
    take, at evidence add and claim seal, which then write nothing)."""

    def setUp(self) -> None:
        super().setUp()
        root = self.fx.root
        write(root, "core/api.json", "{}")
        write(root, "core/stable/api.json", "{}")
        os.symlink("api.json", root / "core/alias.json")       # a direct link
        os.symlink("stable", root / "core/current")             # a linked parent
        os.symlink("../research/project.yaml", root / "core/plan")  # a link onto plan data
        self.ctx = root / "research/contexts/CTX-CORE.yaml"
        self.claim_path = root / "research/claims/CLM-CORE.yaml"
        absolute = str(root / "core/api.json")
        self.cases = {
            # path: the refusals it must receive
            **{p: [PLAN_DATA] for p in PLAN},
            "research/contexts/CTX-TIME.yaml": [PLAN_DATA],
            "core/alias.json": [LINKED],
            "core/current/api.json": [LINKED],
            "core/plan": [LINKED, PLAN_DATA],
            "./core/api.json": [NOT_NORMAL],
            "core//api.json": [NOT_NORMAL],
            "core/stable/../api.json": [NOT_NORMAL],
            absolute: [NOT_NORMAL],
            "./research/project.yaml": [NOT_NORMAL, PLAN_DATA],
        }

    def records(self) -> list[str]:
        return sorted(p.name for p in (self.fx.root / "research/evidence").glob("*.yaml"))

    def test_a_claim_input(self) -> None:
        self.fx.proposed_claim()
        for n, (rel, expected) in enumerate(self.cases.items()):
            with self.subTest(rel=rel):
                edit_yaml(self.claim_path, lambda d: d.update(inputs=["core", rel]))
                problems = validate(self.fx.state())
                if NOT_NORMAL in expected:
                    self.assertIn("claim CLM-CORE: inputs must be a list of repository paths "
                                  "in normal form", problems)
                if LINKED in expected:
                    self.assertIn(f"claim CLM-CORE: input {rel} is or lies behind a link; "
                                  "declare the path it names", problems)
                if PLAN_DATA in expected and NOT_NORMAL not in expected:
                    self.assertIn(f"claim CLM-CORE: input {rel} {PLAN_DATA}", problems)
                before = self.records()
                write(self.fx.root, f"research/evidence/files/CTX-CORE/i{n}.json", "{}")
                message = ("inputs must be a list of repository paths in normal form"
                           if NOT_NORMAL in expected else
                           f"input {rel} is or lies behind a link" if LINKED in expected else
                           f"input {rel} {PLAN_DATA}")
                with self.assertRaisesRegex(StateError, "CLM-CORE: .*" + re.escape(message)):
                    ops.add_evidence(self.fx.state(), f"EVD-CORE-I-{n}", "test", "ci", "pass",
                                     "t", [f"research/evidence/files/CTX-CORE/i{n}.json"],
                                     ["core"], ["CLM-CORE"])
                (self.fx.root / f"research/evidence/files/CTX-CORE/i{n}.json").unlink()
                self.assertEqual(self.records(), before)
                with self.assertRaisesRegex(StateError, "CLM-CORE: .*" + re.escape(message)):
                    ops.seal_claim(self.fx.state(), "CLM-CORE")
                self.assertNotIn("input_hashes", yaml.safe_load(self.claim_path.read_text()))

    def test_a_context_reference(self) -> None:
        # An otherwise deliverable claim: delivered, then reopened unsealed.
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        edit_yaml(self.claim_path, lambda d: (d.update(status="proposed"), d.pop("input_hashes")))
        cases = [([rel], [f"reference {rel} {p}" for p in expected])
                 for rel, expected in self.cases.items()]
        cases.append(({"research/project.yaml": True}, ["references must be a list of paths"]))
        for n, (refs, messages) in enumerate(cases):
            with self.subTest(refs=refs):
                edit_yaml(self.ctx, lambda d: d.update(references=refs))
                problems = validate(self.fx.state())
                for m in messages:
                    self.assertIn(f"context CTX-CORE: {m}", problems)
                before = self.records()
                write(self.fx.root, f"research/evidence/files/CTX-CORE/r{n}.json", "{}")
                with self.assertRaisesRegex(StateError, "CLM-CORE: its context: "
                                            + re.escape(messages[0])):
                    ops.add_evidence(self.fx.state(), f"EVD-CORE-R-{n}", "test", "ci", "pass",
                                     "t", [f"research/evidence/files/CTX-CORE/r{n}.json"],
                                     ["core"], ["CLM-CORE"])
                (self.fx.root / f"research/evidence/files/CTX-CORE/r{n}.json").unlink()
                self.assertEqual(self.records(), before)
                with self.assertRaisesRegex(StateError, "CLM-CORE: its context: "
                                            + re.escape(messages[0])):
                    ops.seal_claim(self.fx.state(), "CLM-CORE")
                self.assertNotIn("input_hashes", yaml.safe_load(self.claim_path.read_text()))
        # Positive control: a document section reference validates and seals
        # (evidence recorded against that reference).
        write(self.fx.root, "docs/guide.md", "# Guide\n\n## Rules\n\nText.\n")
        edit_yaml(self.ctx, lambda d: d.update(references=["docs/guide.md#rules"]))
        self.assertEqual(validate(self.fx.state()), [])
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")
        self.assertIn("input_hashes", yaml.safe_load(self.claim_path.read_text()))
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-CORE"), [])
        self.assertEqual(validate(self.fx.state()), [])

    def test_an_export_declared_or_by_default(self) -> None:
        for rel, expected in self.cases.items():
            with self.subTest(rel=rel, exports="declared"):
                edit_yaml(self.ctx, lambda d: d.update(exports=["core/api.json", rel]))
                problems = validate(self.fx.state())
                for p in expected:
                    self.assertIn(f"context CTX-CORE: export {rel} {p}", problems)
        edit_yaml(self.ctx, lambda d: d.update(exports=["core/api.json"]))
        self.assertEqual(validate(self.fx.state()), [])  # positive control
        # Without ``exports`` every output is exported, as written: a ``#`` in
        # its name is part of the path, not a section.
        os.symlink("../research/project.yaml", self.fx.root / "core/alias#plan")
        os.symlink("api.json", self.fx.root / "core/alias#current")
        os.symlink("stable", self.fx.root / "core/current#x")
        write(self.fx.root, "core/plain#name.json", "{}")
        for rel, expected in (("core/alias#plan", [LINKED, PLAN_DATA]),
                              ("core/alias#current", [LINKED]),
                              ("core/current#x/api.json", [LINKED])):
            with self.subTest(rel=rel, exports="default"):
                edit_yaml(self.ctx, lambda d: (d.pop("exports", None),
                                               d["outputs"].update(paths=["core", rel])))
                problems = validate(self.fx.state())
                for p in expected:
                    self.assertIn(f"context CTX-CORE: export {rel} {p}", problems)
        edit_yaml(self.ctx, lambda d: (d.pop("exports", None),
                                       d["outputs"].update(paths=["core", "core/plain#name.json"])))
        self.assertFalse([p for p in validate(self.fx.state()) if "export" in p])
        for rel in ("research/project.yaml", "core/alias.json"):
            with self.subTest(rel=rel, exports="default"):
                edit_yaml(self.ctx, lambda d: (d.pop("exports", None),
                                               d["outputs"].update(paths=["core", rel])))
                problems = validate(self.fx.state())
                expected = PLAN_DATA if rel.startswith("research") else LINKED
                self.assertIn(f"context CTX-CORE: export {rel} {expected}", problems)

    def test_a_seal_key_whatever_the_claim_status(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        self.assertEqual(validate(self.fx.state()), [])
        for status in ("verified", "proposed", "refuted"):
            for rel, expected in self.cases.items():
                with self.subTest(status=status, rel=rel):
                    edit_yaml(self.claim_path, lambda d: (
                        d.update(status=status), d["input_hashes"].update({rel: "0" * 64})))
                    problems = validate(self.fx.state())
                    for p in expected:
                        self.assertIn(f"claim CLM-CORE: input_hashes key {rel!r} {p}",
                                      problems)
                    edit_yaml(self.claim_path, lambda d: d["input_hashes"].pop(rel))
        edit_yaml(self.claim_path, lambda d: d.update(status="verified"))
        self.assertEqual(validate(self.fx.state()), [])

    def test_seal_refuses_what_the_seal_key_rule_would_refuse(self) -> None:
        # Sealing never writes a key validate refuses: a cited result that
        # tested such a path is refused at seal.
        os.symlink("research/covers", self.fx.root / "alias")
        for n, rel in enumerate((*PLAN, "core/alias.json", "core/current/api.json",
                                 "core/plan", "alias/COV-M0.yaml")):
            with self.subTest(rel=rel), self.assertRaisesRegex(
                    StateError, "CLM-CORE: cites results whose tested paths the plan-data "
                    "rule refuses"):
                self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                                tag=str(n), tested=["core", rel])
            self.assertNotIn("input_hashes", yaml.safe_load(self.claim_path.read_text()))


class CtxOsBindsNoPlanData(unittest.TestCase):
    """(a) on the repository: CTX-OS's outputs and declared claim inputs hold
    no plan data (its records are checked by validate's seal-key rule)."""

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
