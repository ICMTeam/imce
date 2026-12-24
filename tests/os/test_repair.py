# SPDX-License-Identifier: Apache-2.0
"""Tests of the process repair of 23 December 2026 (P1 to P12 of
research/history/2026-12-23-lead-decision.md).

Each test fails without the item it is named after. Expected outcomes follow
from the lead's instruction and docs/OS.md, not from the code.
"""

from __future__ import annotations

import glob
import hashlib
import json
import os
import re
import subprocess
import sys
import time
import unittest
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from imce_os import model, ops, review  # noqa: E402
from imce_os.model import ABSENT  # noqa: E402
from test_imce_os import Fixture, FixtureCase, write  # noqa: E402


def git(root: Path, *args: str) -> str:
    return subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *args],
                          cwd=root, check=True, capture_output=True, text=True).stdout


def commit_all(root: Path, message: str) -> None:
    if not (root / ".git").exists():
        git(root, "init", "-q")
    git(root, "add", "-A")
    git(root, "commit", "-q", "--allow-empty", "-m", message)


def rewrite_manifest(root: Path, ctx_id: str, change) -> str:
    """Applies ``change`` to a glue manifest and re-hashes it as the tool
    does; returns the new manifest hash (a fixture of an earlier format)."""
    path = root / "research" / "glue" / f"{ctx_id}.json"
    data = json.loads(path.read_text())
    data.pop("manifest_hash")
    change(data)
    data["manifest_hash"] = pre_repair_tool()[0].canonical_hash(data)
    path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n")
    return data["manifest_hash"]


def to_legacy_manifest(root: Path, ctx_id: str, state) -> str:
    """The manifest as the tool wrote it before 2026-12-23: input manifest
    hashes, a structural context hash (scheduling included), no exports."""
    ctx = state.contexts[ctx_id]
    inputs = {d: json.loads((root / "research" / "glue" / f"{d}.json").read_text())
              ["manifest_hash"] for d in ctx.get("inputs", [])}

    def change(data):
        data.pop("exports", None)
        data.pop("input_exports", None)
        data["inputs"] = inputs
        data["context_hash"] = pre_repair_context_hash(state, ctx_id)
    return rewrite_manifest(root, ctx_id, change)


PRE_REPAIR = "29a22dbd6f8c6e219b002102e956c6e07870462f"  # main before the 2026-12-23 repair
_PRE_TOOL: list = []


def pre_repair_tool():
    """The tool as committed on main before the repair (its model and ops
    modules, read from Git history into a private package): it wrote the
    earlier records, so its digests are the expectations, independent of the
    code under test."""
    if not _PRE_TOOL:
        import importlib
        import tempfile
        tmp = tempfile.mkdtemp(prefix="imce-pre-repair-")
        pkg = Path(tmp) / "imce_os_pre_repair"
        pkg.mkdir()
        for name in ("__init__.py", "model.py", "ops.py", "review.py", "cli.py"):
            blob = subprocess.run(["git", "show", f"{PRE_REPAIR}:tools/imce_os/{name}"],
                                  cwd=ROOT, check=True, capture_output=True).stdout
            (pkg / name).write_bytes(blob)
        sys.path.insert(0, tmp)
        _PRE_TOOL.extend([importlib.import_module("imce_os_pre_repair.model"),
                          importlib.import_module("imce_os_pre_repair.ops")])
    return _PRE_TOOL


def pre_decision_records(root: Path, claims: set[str]) -> None:
    """Gives every record the form records had before the lead decision of
    2026-12-24 (third): a result file under research/evidence/files, without
    size or excerpt. Records of the earlier formats predate that decision,
    so the earlier tool sees them as it wrote them. Only the records about
    ``claims`` change."""
    for path in sorted((root / "research/evidence").glob("EVD-*.yaml")):
        data = yaml.safe_load(path.read_text())
        if not claims & set(data.get("supports") or []):
            continue
        moved = False
        for source in data.get("sources") or []:
            rel = source.get("path", "")
            if rel.startswith(".imce-evidence/"):
                old = "research/evidence/files/" + rel[len(".imce-evidence/"):]
                (root / old).parent.mkdir(parents=True, exist_ok=True)
                (root / rel).replace(root / old)
                source["path"] = old
                source.pop("size", None)
                source.pop("excerpt", None)
                moved = True
        if moved:
            path.write_text(yaml.safe_dump(data, sort_keys=False))
            # The migration inventory lists every raw output such a record names.
            inventory = root / model.RAW_MIGRATION
            listed = json.loads(inventory.read_text()) if inventory.is_file() else {}
            listed[data["id"]] = [{"path": x["path"], "sha256": x["sha256"]}
                                  for x in data["sources"]]
            inventory.parent.mkdir(parents=True, exist_ok=True)
            inventory.write_text(json.dumps(listed, sort_keys=True))


def legacy_review_subject(state, ctx_id: str) -> str:
    """The review subject as the tool recorded it before 2026-12-23,
    computed by that tool on the same files."""
    pre_decision_records(state.root, {c for c, v in state.claims.items()
                                      if v.get("context") == ctx_id})
    old_model, old_ops = pre_repair_tool()
    return old_ops.review_subject(old_model.load(state.root), ctx_id)


def pre_repair_fingerprint(state, claim_id: str) -> str:
    """The seal fingerprint the pre-repair tool computes for the same files."""
    pre_decision_records(state.root, {claim_id})
    old_model, old_ops = pre_repair_tool()
    return old_ops.claim_fingerprint(old_model.load(state.root), claim_id)


def pre_repair_context_hash(state, ctx_id: str) -> str:
    """The glue manifest's context hash as the pre-repair tool wrote it."""
    old_model, _ = pre_repair_tool()
    old = old_model.load(state.root)
    return old_model.canonical_hash(old_model.structural_context(old.contexts[ctx_id]))


def edit_yaml(path: Path, change) -> None:
    data = yaml.safe_load(path.read_text())
    change(data)
    path.write_text(yaml.safe_dump(data, sort_keys=False))


class P8FastBookkeeping(unittest.TestCase):
    """`status` and `validate` finish in under 60 seconds on this repository,
    with hashes equal to the uncached ones."""

    def run_tool(self, root: Path, *args: str) -> str:
        started = time.monotonic()
        done = subprocess.run([sys.executable, str(ROOT / "tools" / "imce-os"), "--root",
                               str(root), *args], capture_output=True, text=True, timeout=60)
        seconds = time.monotonic() - started
        self.assertEqual(done.returncode, 0, f"{args}: {done.stderr[-800:]}")
        self.assertLess(seconds, 60, f"{args} took {seconds:.0f} s")
        return done.stdout

    def test_status_validate_and_next_under_a_minute_on_the_repository(self) -> None:
        self.assertTrue(self.run_tool(ROOT, "validate").startswith("OK "))
        self.assertIsInstance(json.loads(self.run_tool(ROOT, "next", "--json")), list)
        self.assertTrue(self.run_tool(ROOT, "status").startswith("# IMCE progress\n"))

    def test_status_write_under_a_minute_in_a_checkout_of_head(self) -> None:
        holder = self.enterContext(__import__("tempfile").TemporaryDirectory())
        tree = Path(holder) / "head"
        subprocess.run(["git", "-C", str(ROOT), "worktree", "add", "-q", "--detach", str(tree),
                        "HEAD"], check=True, capture_output=True)
        try:
            self.assertEqual(self.run_tool(tree, "status", "--write").strip(),
                             "wrote docs/STATUS.md")
            self.assertTrue((tree / "docs/STATUS.md").read_text().startswith("# IMCE progress"))
        finally:
            subprocess.run(["git", "-C", str(ROOT), "worktree", "remove", "--force", str(tree)],
                           check=True, capture_output=True)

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



class P1BindInputExports(FixtureCase):
    """A consumer binds what its input exports, not the input's manifest."""

    def test_re_gluing_unchanged_content_leaves_consumers_sound(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-TIME")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-CORE")  # new glued_at, evidence and manifest hash
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-TIME"), [])

    def test_a_changed_export_reopens_consumers(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-TIME")
        write(self.fx.root, "core/more.h", "// new\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertIn("CTX-TIME: an input's exports changed since gluing (or it lost its "
                      "manifest)", ops.context_health(self.fx.state(), "CTX-TIME"))


class P2NarrowExports(FixtureCase):
    """A node may export only part of its outputs; CTX-OS exports only its
    binding rules and the coding standard."""

    def declare(self, entries: str) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text() + f"exports: {entries}\n")

    def test_a_change_outside_the_exports_leaves_consumers_sound(self) -> None:
        self.declare("[core/api.h]")
        write(self.fx.root, "core/api.h", "int f();\n")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-TIME")
        write(self.fx.root, "core/notes.md", "tools and plans\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-TIME"), [])
        write(self.fx.root, "core/api.h", "int f(int);\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="3")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertTrue(ops.context_health(self.fx.state(), "CTX-TIME"))

    def test_a_section_export_binds_only_that_section(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text().replace("paths: [core]", "paths: [core, docs/OS.md]")
                        + "exports: [docs/OS.md#binding-rules]\n")
        exported = ops.exports(self.fx.state(), "CTX-CORE")
        write(self.fx.root, "docs/OS.md", "# OS\n\nNew preface.\n\n## Binding rules\n\n"
                                          "- Rule one.\n")
        self.assertEqual(ops.exports(self.fx.state(), "CTX-CORE"), exported)
        write(self.fx.root, "docs/OS.md", "# OS\n\n## Binding rules\n\n- Rule two.\n")
        self.assertNotEqual(ops.exports(self.fx.state(), "CTX-CORE"), exported)

    def test_exports_must_lie_in_the_node_outputs(self) -> None:
        self.declare("[time/api.json, 'core#bad slug', core/api.json, core/api.json]")
        problems = model.validate(self.fx.state())
        self.assertIn("context CTX-CORE: export time/api.json is not inside an output of the "
                      "node", problems)
        self.assertTrue(any("core#bad slug" in p for p in problems), problems)
        self.assertIn("context CTX-CORE: exports are listed twice", problems)

    PREFACE = "# OS\n\nNew preface.\n\n## Binding rules\n\n- One.\n"
    RULES = "# OS\n\nNew preface.\n\n## Binding rules\n\n- Two.\n"

    def export_rules(self, docs: int = 1) -> list[str]:
        """CTX-CORE owns and exports the binding rules of ``docs`` pages."""
        commit_all(self.fx.root, "fixture")  # a checkout from the start
        pages = ["docs/OS.md"] + [f"docs/d{i}.md" for i in range(1, docs)]
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text().replace(
            "paths: [core]", f"paths: [core, {', '.join(pages)}]")
            + f"exports: [{', '.join(p + '#binding-rules' for p in pages)}]\n")
        for page in pages:
            write(self.fx.root, page, "# OS\n\nPreface.\n\n## Binding rules\n\n- One.\n")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                        reviewed=["core", *pages])
        ops.glue(self.fx.state(), "CTX-CORE")
        return pages

    def consumer(self, pages: list[str]) -> None:
        """CTX-TIME declares and tests the pages as claim inputs."""
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex",
                        tested=["time", *pages], inputs=["time", *pages],
                        reviewed=["time", *pages])

    def test_the_review_subject_binds_only_the_exported_sections(self) -> None:
        pages = self.export_rules()
        self.consumer(pages)
        subject = ops.review_subject(self.fx.state(), "CTX-TIME")
        write(self.fx.root, "docs/OS.md", self.PREFACE)
        self.assertEqual(ops.review_subject(self.fx.state(), "CTX-TIME"), subject)
        write(self.fx.root, "docs/OS.md", self.RULES)
        self.assertNotEqual(ops.review_subject(self.fx.state(), "CTX-TIME"), subject)

    def test_a_result_testing_an_exporting_file_survives_a_change_outside_the_exports(
            self) -> None:
        pages = self.export_rules()
        self.consumer(pages)
        ops.glue(self.fx.state(), "CTX-TIME")
        write(self.fx.root, "docs/OS.md", self.PREFACE)
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2",
                        reviewed=["core", "docs/OS.md"])
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-TIME"), [])
        write(self.fx.root, "docs/OS.md", self.RULES)
        self.assertTrue(ops.context_health(self.fx.state(), "CTX-TIME"))

    def test_an_earlier_whole_file_tested_hash_counts_while_the_exports_are_unchanged(
            self) -> None:
        pages = self.export_rules()
        self.consumer(pages)
        commit_all(self.fx.root, "consumer")
        whole = hashlib.sha256((self.fx.root / "docs/OS.md").read_bytes()).hexdigest()
        self.assertNotEqual(ops.tested_hash(self.fx.state(), "CTX-TIME", "docs/OS.md"), whole)
        write(self.fx.root, "docs/OS.md", self.PREFACE)
        self.assertTrue(ops.tested_matches(self.fx.state(), "CTX-TIME", "docs/OS.md", whole))
        self.assertFalse(ops.tested_matches(self.fx.state(), "CTX-TIME", "docs/OS.md",
                                            "0" * 64))  # no committed version has it
        write(self.fx.root, "docs/OS.md", self.RULES)
        self.assertFalse(ops.tested_matches(self.fx.state(), "CTX-TIME", "docs/OS.md", whole))

    def earlier_subject(self, pages: list[str]) -> tuple[str, str]:
        self.consumer(pages)
        commit_all(self.fx.root, "reviewed")
        commit = git(self.fx.root, "rev-parse", "HEAD").strip()
        return legacy_review_subject(self.fx.state(), "CTX-TIME"), commit

    def test_an_earlier_review_subject_survives_a_change_outside_the_exports(self) -> None:
        earlier, commit = self.earlier_subject(self.export_rules())
        accepted = lambda: ops.accepted_subjects(  # noqa: E731
            self.fx.state(), "CTX-TIME", "2099-01-01T00:00:00+00:00", commit)
        self.assertIn(earlier, accepted())
        write(self.fx.root, "docs/OS.md", self.PREFACE)
        self.assertNotEqual(legacy_review_subject(self.fx.state(), "CTX-TIME"), earlier)
        self.assertIn(earlier, accepted())
        self.assertNotIn(earlier, ops.accepted_subjects(self.fx.state(), "CTX-TIME"))
        write(self.fx.root, "docs/OS.md", self.RULES)
        self.assertNotIn(earlier, accepted())

    def test_many_exporting_pages_are_read_at_the_review_commit_without_a_search_limit(
            self) -> None:
        pages = self.export_rules(docs=8)  # 2**8 > 64 combinations of versions
        earlier, commit = self.earlier_subject(pages)
        for page in pages:
            write(self.fx.root, page, self.PREFACE)
        self.assertIn(earlier, ops.accepted_subjects(
            self.fx.state(), "CTX-TIME", "2099-01-01T00:00:00+00:00", commit))

    def test_an_extension_keeps_its_own_content_under_an_exporting_parent(self) -> None:
        for exported in ("[core]", "[core/api.h]"):
            with self.subTest(exports=exported):
                self.setUp()
                self.declare(exported)
                write(self.fx.root, "core/api.h", "int f();\n")
                path = self.fx.root / "research/contexts/CTX-TIME.yaml"
                path.write_text(path.read_text().replace("paths: [time]", "paths: [core/time]"))
                write(self.fx.root, "core/time/api.json", '{"precision": "double"}')
                state = self.fx.state()
                before = {p: ops.tested_hash(state, "CTX-TIME", p) for p in ("core", "core/time")}
                write(self.fx.root, "core/time/api.json", '{"precision": "single"}')
                state = self.fx.state()
                for p in ("core", "core/time"):
                    self.assertNotEqual(ops.tested_hash(state, "CTX-TIME", p), before[p], p)
                    self.assertFalse(ops.tested_matches(state, "CTX-TIME", p, before[p]), p)

    def test_a_missing_or_unexported_path_is_hashed_as_named(self) -> None:
        self.declare("[core/api.h]")
        write(self.fx.root, "core/api.h", "int f();\n")
        state = self.fx.state()
        self.assertEqual(ops.tested_hash(state, "CTX-TIME", "core/no-such-file"), ABSENT)
        (self.fx.root / "core/api.h").unlink()  # an exported path that is gone
        self.assertEqual(ops.tested_hash(self.fx.state(), "CTX-TIME", "core/api.h"), ABSENT)
        write(self.fx.root, "core/notes.md", "one\n")
        before = ops.tested_hash(self.fx.state(), "CTX-TIME", "core/notes.md")
        write(self.fx.root, "core/notes.md", "two\n")
        self.assertNotEqual(ops.tested_hash(self.fx.state(), "CTX-TIME", "core/notes.md"),
                            before)

    def test_ctx_os_exports_only_its_binding_rules_and_the_coding_standard(self) -> None:
        ctx = yaml.safe_load((ROOT / "research/contexts/CTX-OS.yaml").read_text())
        self.assertEqual(ctx["exports"], ["docs/OS.md#binding-rules", "docs/CODING_STANDARD.md"])


class P3SchedulingIsNotContent(FixtureCase):
    """Gate, days and title are left out of the content hash, the claim
    fingerprint and the review subject."""

    def test_rescheduling_a_glued_node_reopens_nothing(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        subject = ops.review_subject(self.fx.state(), "CTX-CORE")
        edit_yaml(self.fx.root / "research/contexts/CTX-CORE.yaml",
                  lambda d: d.update(title="Renamed", days=4, gate="M1"))
        state = self.fx.state()
        self.assertEqual(ops.review_subject(state, "CTX-CORE"), subject)
        self.assertEqual(ops.claim_staleness(state, "CLM-CORE"), [])
        self.assertEqual(ops.context_health(state, "CTX-CORE"), [])

    def test_a_content_change_still_reopens_the_node(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        edit_yaml(self.fx.root / "research/contexts/CTX-CORE.yaml",
                  lambda d: d.update(question="Something else?"))
        self.assertIn("CTX-CORE: context definition changed since gluing",
                      ops.context_health(self.fx.state(), "CTX-CORE"))


class P4EarlierRecordsStayValid(FixtureCase):
    """Records made before the repair keep counting exactly when the
    content they bound is unchanged."""

    def setUp(self) -> None:
        super().setUp()
        commit_all(self.fx.root, "fixture")  # a checkout from the start

    def test_an_earlier_binding_counts_while_the_input_exports_are_unchanged(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        old = to_legacy_manifest(self.fx.root, "CTX-CORE", self.fx.state())
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        record = self.fx.root / "research/evidence/EVD-TIME-TEST-1.yaml"
        edit_yaml(record, lambda d: (d.pop("input_exports"),
                                     d.update(context_inputs={"CTX-CORE": old})))
        commit_all(self.fx.root, "records of the earlier format")
        evd = lambda: self.fx.state().evidence["EVD-TIME-TEST-1"]  # noqa: E731
        self.assertTrue(ops.inputs_current(self.fx.state(), "CTX-TIME", evd()))
        # CTX-CORE re-glued in the new format with the same exports: the old
        # manifest is now found in the history and its exports compared.
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertTrue(ops.inputs_current(self.fx.state(), "CTX-TIME", evd()))
        # A manifest hash no committed version has does not count.
        edit_yaml(record, lambda d: d.update(context_inputs={"CTX-CORE": "0" * 64}))
        self.assertFalse(ops.inputs_current(self.fx.state(), "CTX-TIME", evd()))
        edit_yaml(record, lambda d: d.update(context_inputs={"CTX-CORE": old}))
        # Different exports now: the earlier binding no longer counts.
        write(self.fx.root, "core/more.h", "// new\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="3")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertFalse(ops.inputs_current(self.fx.state(), "CTX-TIME", evd()))

    def test_a_declared_export_of_an_earlier_manifest_is_read_at_its_commit(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text().replace("paths: [core]", "paths: [core, docs/api.md]")
                        + "exports: [docs/api.md]\n")
        write(self.fx.root, "docs/api.md", "# API\n")
        (self.fx.root / "docs/api.md").chmod(0o755)  # the bit is part of the output hash
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                        reviewed=["core", "docs/api.md"])
        ops.glue(self.fx.state(), "CTX-CORE")
        old = to_legacy_manifest(self.fx.root, "CTX-CORE", self.fx.state())
        commit_all(self.fx.root, "earlier manifest")
        now = ops.exports_digest(self.fx.state(), "CTX-CORE")  # derived from the old one
        self.assertIsNotNone(now)
        write(self.fx.root, "core/other.txt", "not exported\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2",
                        reviewed=["core", "docs/api.md"])
        ops.glue(self.fx.state(), "CTX-CORE")
        state = self.fx.state()
        self.assertEqual(ops.exports_digest(state, "CTX-CORE"), now)
        self.assertEqual(ops._legacy_export_digest(state, "CTX-CORE", old), now)  # in history
        # A file inside an output directory: earlier manifests recorded no
        # hash of it, so its export cannot be established and does not count.
        path.write_text(path.read_text().replace("exports: [docs/api.md]",
                                                 "exports: [core/api.json]"))
        self.assertIsNone(ops._legacy_export_digest(self.fx.state(), "CTX-CORE", old))

    def make_legacy_core(self, tested: list[str] | None = None) -> None:
        """CTX-CORE glued with records as the tool wrote them before
        2026-12-23, digests computed independently, and committed."""
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tested=tested)
        ops.glue(self.fx.state(), "CTX-CORE")
        state = self.fx.state()
        subject = legacy_review_subject(state, "CTX-CORE")
        report = "research/evidence/files/CTX-CORE/review-1.md"
        write(self.fx.root, report, f"Old.\n\nSUBJECT: {subject}\n\nVERDICT: accept\n")
        digest = model.sha256_bytes((self.fx.root / report).read_bytes())
        for evd in ("EVD-CORE-TEST-1", "EVD-CORE-REVIEW-1"):
            edit_yaml(self.fx.root / f"research/evidence/{evd}.yaml",
                      lambda d: (d.pop("input_exports"), d.update(context_inputs={})))
        edit_yaml(self.fx.root / "research/evidence/EVD-CORE-REVIEW-1.yaml",
                  lambda d: d.update(subject=subject, sources=[{"path": report,
                                                                "sha256": digest}]))
        fingerprint = pre_repair_fingerprint(self.fx.state(), "CLM-CORE")
        edit_yaml(self.fx.root / "research/claims/CLM-CORE.yaml",
                  lambda d: d["input_hashes"].update(claim=fingerprint))
        context_hash = pre_repair_context_hash(self.fx.state(), "CTX-CORE")
        claim = yaml.safe_load((self.fx.root / "research/claims/CLM-CORE.yaml").read_text())
        records = {e: yaml.safe_load((self.fx.root / f"research/evidence/{e}.yaml").read_text())
                   for e in ("EVD-CORE-TEST-1", "EVD-CORE-REVIEW-1")}

        def change(data):
            data.pop("exports")
            data.pop("input_exports")
            data["inputs"] = {}
            data["context_hash"] = context_hash
            data["claims"]["CLM-CORE"]["input_hashes"] = claim["input_hashes"]
            for e, rec in records.items():
                data["evidence"][e]["sources"] = [x["sha256"] for x in rec["sources"]]
        rewrite_manifest(self.fx.root, "CTX-CORE", change)
        commit_all(self.fx.root, "records of the earlier format")
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])

    def test_an_earlier_review_never_authorises_a_failure_retirement(self) -> None:
        # F17 of EVD-OS-REVIEW-73: no earlier subject formula held the
        # retirements, so only a review of the current subject counts.
        self.make_legacy_core()
        review = "no independent accepting review of the current subject"
        self.assertFalse(any(review in p for p in ops.acceptance_problems(
            self.fx.state(), "CTX-CORE")))
        for evd_id, verdict, command, stamp in (
                ("EVD-CORE-F", "fail", "old", "2030-01-01T00:00:01+00:00"),
                ("EVD-CORE-P", "pass", "new", "2030-01-01T00:00:02+00:00")):
            name = f".imce-evidence/CTX-CORE/{evd_id}.json"
            write(self.fx.root, name, "{}")
            ops.add_evidence(self.fx.state(), evd_id, "test", "ci", verdict, command, [name],
                             ["core"], ["CLM-CORE"])
            self.fx.stamp(evd_id, stamp)
        edit_yaml(self.fx.root / "research/claims/CLM-CORE.yaml",
                  lambda d: d.__setitem__("retired_failures", [
                      {"failure": "EVD-CORE-F", "successor": "EVD-CORE-P", "reason": "r"}]))
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        self.assertTrue(any(review in p for p in ops.acceptance_problems(
            self.fx.state(), "CTX-CORE")))
        subject = ops.review_subject(self.fx.state(), "CTX-CORE")
        report = "research/evidence/files/CTX-CORE/review-2.md"
        write(self.fx.root, report, f"Judged.\n\nSUBJECT: {subject}\n\nVERDICT: accept\n")
        ops.add_evidence(self.fx.state(), "EVD-CORE-REVIEW-2", "review", "codex", "pass",
                         "codex exec", [report], ["core"], ["CLM-CORE"])
        self.fx.stamp("EVD-CORE-REVIEW-2", "2030-01-01T00:00:03+00:00")
        self.assertFalse(any(review in p for p in ops.acceptance_problems(
            self.fx.state(), "CTX-CORE")))

    def test_an_earlier_context_hash_seal_and_subject_survive_rescheduling(self) -> None:
        self.make_legacy_core()
        edit_yaml(self.fx.root / "research/contexts/CTX-CORE.yaml",
                  lambda d: d.update(title="Moved", days=3))
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])

    def test_each_earlier_digest_is_refused_after_a_content_change(self) -> None:
        self.make_legacy_core()
        edit_yaml(self.fx.root / "research/contexts/CTX-CORE.yaml",
                  lambda d: d.update(question="Changed?"))
        health = ops.context_health(self.fx.state(), "CTX-CORE")
        self.assertIn("CTX-CORE: context definition changed since gluing", health)  # glue hash
        self.assertIn("CTX-CORE: claim CLM-CORE is stale: claim, context or evidence "
                      "definition", health)  # seal
        self.assertTrue(any("no independent accepting review" in h for h in health),
                        health)  # review subject

    def test_an_earlier_review_survives_a_rerun_on_unchanged_content(self) -> None:
        self.make_legacy_core()
        files = ".imce-evidence/CTX-CORE/"
        write(self.fx.root, files + "rerun.json", '{"passed": 3}')
        begin = ops.inputs_digest(self.fx.state(), ["core"])
        ops.add_evidence(self.fx.state(), "EVD-CORE-RERUN", "test", "ci", "pass", "ctest",
                         [files + "rerun.json"], ["core"], ["CLM-CORE"], begin=begin)
        self.fx.stamp("EVD-CORE-RERUN", "2099-01-01T00:00:00+00:00")  # after the review
        edit_yaml(self.fx.root / "research/claims/CLM-CORE.yaml",
                  lambda d: d["evidence"].append("EVD-CORE-RERUN"))
        self.assertFalse(any("no independent accepting review" in p for p in
                             ops.acceptance_problems(self.fx.state(), "CTX-CORE")))

    def rerun(self, when: str | None, replace: bool, extra: bool = True,
              again: tuple[str, ...] = ("core",)) -> list[str]:
        """CTX-CORE reviewed in the earlier format with a result that also
        tested docs/OS.md; then an equivalent passing rerun on unchanged
        content that tests only core is cited (appended, or in place of the
        reviewed result)."""
        self.make_legacy_core(tested=["core", "docs/OS.md"] if extra else None)
        files = ".imce-evidence/CTX-CORE/"
        write(self.fx.root, files + "rerun.json", '{"passed": 3}')
        begin = ops.inputs_digest(self.fx.state(), list(again))
        ops.add_evidence(self.fx.state(), "EVD-CORE-RERUN", "test", "ci", "pass", "ctest",
                         [files + "rerun.json"], list(again), ["CLM-CORE"], begin=begin)
        review = self.fx.state().evidence["EVD-CORE-REVIEW-1"]["recorded_at"]
        self.fx.stamp("EVD-CORE-RERUN", when or review)
        edit_yaml(self.fx.root / "research/claims/CLM-CORE.yaml", lambda d: d.update(
            evidence=(["EVD-CORE-RERUN", "EVD-CORE-REVIEW-1"] if replace
                      else d["evidence"] + ["EVD-CORE-RERUN"])))
        return [p for p in ops.acceptance_problems(self.fx.state(), "CTX-CORE")
                if "no independent accepting review" in p]

    def test_an_appended_later_rerun_keeps_the_earlier_review(self) -> None:
        self.assertEqual(self.rerun("2099-01-01T00:00:00+00:00", replace=False), [])

    def test_a_rerun_in_the_same_second_as_the_review_needs_a_new_review(self) -> None:
        # The one-second record time cannot order them: it counts as reviewed.
        self.assertTrue(self.rerun(None, replace=False))

    def test_replacing_a_reviewed_result_that_tested_only_declared_inputs_keeps_it(
            self) -> None:
        # The declared inputs alone reconstruct the material, and the result
        # records (all kept) are those the review saw, on unchanged content.
        self.assertEqual(self.rerun("2099-01-01T00:00:00+00:00", replace=True, extra=False),
                         [])

    def test_replacing_a_result_that_tested_more_needs_a_new_review_even_if_equivalent(
            self) -> None:
        # Narrowed (lead decision 2026-12-22): the material is reconstructed
        # only from citations recorded up to the review, so even a rerun that
        # tests the same extra path does not restore it.
        self.assertTrue(self.rerun("2099-01-01T00:00:00+00:00", replace=True,
                                   again=("core", "docs/OS.md")))

    def test_replacing_the_reviewed_result_needs_a_new_review(self) -> None:
        # docs/OS.md, tested only by the replaced result, drops out of the
        # material reconstructed from today's claim.
        self.assertTrue(self.rerun("2099-01-01T00:00:00+00:00", replace=True))

    def test_an_earlier_context_matching_only_by_python_equality_does_not_count(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text() + "excluded: [1]\n")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        context_hash = pre_repair_context_hash(self.fx.state(), "CTX-CORE")
        rewrite_manifest(self.fx.root, "CTX-CORE", lambda d: d.update(context_hash=context_hash))
        commit_all(self.fx.root, "excluded: [1]")
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])
        path.write_text(path.read_text().replace("excluded: [1]", "excluded: [true]")
                        .replace("days: 2", "days: 3"))
        self.assertIn("CTX-CORE: context definition changed since gluing",
                      ops.context_health(self.fx.state(), "CTX-CORE"))

    def test_an_altered_committed_manifest_explains_no_binding(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        old = to_legacy_manifest(self.fx.root, "CTX-CORE", self.fx.state())
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        record = self.fx.root / "research/evidence/EVD-TIME-TEST-1.yaml"
        edit_yaml(record, lambda d: (d.pop("input_exports"),
                                     d.update(context_inputs={"CTX-CORE": old})))
        commit_all(self.fx.root, "valid earlier manifest")
        write(self.fx.root, "core/more.h", "// new\n")
        new_core = ops.owned_hash(self.fx.state(), "CTX-CORE", "core")
        path = self.fx.root / "research/glue/CTX-CORE.json"
        data = json.loads(path.read_text())
        data["outputs"] = {"core": new_core}  # altered, keeping the old manifest_hash
        path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n")
        commit_all(self.fx.root, "altered manifest")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-CORE")
        commit_all(self.fx.root, "valid re-glue")
        evd = self.fx.state().evidence["EVD-TIME-TEST-1"]
        self.assertFalse(ops.inputs_current(self.fx.state(), "CTX-TIME", evd))

    def test_an_unchanged_directory_export_keeps_an_earlier_binding(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        old = to_legacy_manifest(self.fx.root, "CTX-CORE", self.fx.state())
        commit_all(self.fx.root, "earlier manifest")
        path.write_text(path.read_text() + "exports: [core]\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-CORE")
        state = self.fx.state()
        self.assertEqual(ops._legacy_export_digest(state, "CTX-CORE", old),
                         ops.exports_digest(state, "CTX-CORE"))
        write(self.fx.root, "core/more.h", "// new\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="3")
        ops.glue(self.fx.state(), "CTX-CORE")
        state = self.fx.state()
        self.assertNotEqual(ops._legacy_export_digest(state, "CTX-CORE", old),
                            ops.exports_digest(state, "CTX-CORE"))

    def test_an_earlier_context_hash_no_committed_version_explains_does_not_count(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        commit_all(self.fx.root, "glued")
        ctx = dict(self.fx.state().contexts["CTX-CORE"], days=5)  # never committed
        old_model = pre_repair_tool()[0]
        rewrite_manifest(self.fx.root, "CTX-CORE", lambda d: d.update(
            context_hash=old_model.canonical_hash(old_model.structural_context(ctx))))
        self.assertIn("CTX-CORE: context definition changed since gluing",
                      ops.context_health(self.fx.state(), "CTX-CORE"))


class P5GatesLatch(FixtureCase):
    """A whole-tree pass latches its gate (and earlier ones); `next` offers
    a run only for the earliest gate without a latch, once its members are
    glued and sound."""

    def test_a_pass_latches_and_a_new_member_needs_a_new_run(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.gate_result("M0")
        self.assertIsNotNone(ops.gate_latch(self.fx.state(), "M0"))
        write(self.fx.root, "core/changed.h", "// later\n")
        self.assertIsNotNone(ops.gate_latch(self.fx.state(), "M0"))  # stays passed
        cov = self.fx.root / "research/covers/COV-M0.yaml"
        cov.write_text(cov.read_text().replace("{core: [CTX-CORE]}",
                                               "{core: [CTX-CORE], time: [CTX-TIME]}"))
        self.assertIsNone(ops.gate_latch(self.fx.state(), "M0"))

    def test_an_earlier_record_latches_nothing(self) -> None:
        # Its members' soundness when it ran cannot be established (a glued
        # member may have had changed outputs at its commit): a new run is needed.
        commit_all(self.fx.root, "fixture")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        write(self.fx.root, "core/changed.h", "// unsound, lifecycle still glued\n")
        commit_all(self.fx.root, "glued, then changed")
        self.fx.gate_result("M0")
        evd_id = self.fx.gate_ids("M0")[0]
        self.assertNotIn("M0", yaml.safe_load((self.fx.root / f"research/evidence/{evd_id}.yaml")
                                              .read_text()).get("cover_members") or {})
        self.assertIsNone(ops.gate_latch(self.fx.state(), "M0"))
        (self.fx.root / "core/changed.h").unlink()  # repaired: the run still latches nothing
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])
        self.assertIsNone(ops.gate_latch(self.fx.state(), "M0"))
        edit_yaml(self.fx.root / f"research/evidence/{evd_id}.yaml",
                  lambda d: d.pop("cover_members", None))  # as recorded before 2026-12-23
        self.assertIsNone(ops.gate_latch(self.fx.state(), "M0"))

    def test_a_member_delivered_after_the_run_is_not_latched(self) -> None:
        self.fx.gate_result("M0")  # CTX-CORE is still planned, with no output
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertIsNone(ops.gate_latch(self.fx.state(), "M0"))

    def test_next_offers_only_the_earliest_unlatched_gate_once_its_members_are_sound(self):
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        actions = lambda: [(w["action"], w["context"])  # noqa: E731
                           for w in ops.ready_contexts(self.fx.state())]
        self.assertIn(("gate", "M0"), actions())
        self.fx.gate_result("M0")
        self.assertNotIn(("gate", "M0"), actions())
        self.assertNotIn(("gate", "M1"), actions())  # CTX-TIME is not glued yet
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-TIME")
        self.assertIn(("gate", "M1"), actions())
        self.assertNotIn(("gate", "M0"), actions())


class P6TrackedTreeDigest(FixtureCase):
    def test_an_untracked_file_does_not_change_the_whole_tree_digest(self) -> None:
        commit_all(self.fx.root, "fixture")
        before = ops.gate_tree_digest(self.fx.state())
        write(self.fx.root, ".agents/notes.md", "scratch\n")
        write(self.fx.root, "core/untracked.txt", "scratch\n")
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)
        with self.assertRaises(model.StateError):  # but a run still refuses them
            ops.gate_begin(self.fx.state())

    def test_untracked_content_behind_a_tracked_link_does_not_count(self) -> None:
        write(self.fx.root, "data/a.txt", "a\n")
        write(self.fx.root, "data/b.txt", "b\n")
        (self.fx.root / "alias").symlink_to("data")
        (self.fx.root / "one").symlink_to("data/b.txt")
        commit_all(self.fx.root, "fixture")
        git(self.fx.root, "rm", "-q", "--cached", "data/b.txt")
        git(self.fx.root, "commit", "-qm", "b untracked")
        before = ops.gate_tree_digest(self.fx.state())
        write(self.fx.root, "data/new.txt", "untracked\n")
        write(self.fx.root, "data/b.txt", "changed, untracked\n")
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)
        write(self.fx.root, "data/a.txt", "tracked change\n")
        self.assertNotEqual(ops.gate_tree_digest(self.fx.state()), before)

    def test_creating_changing_or_removing_an_untracked_link_target_changes_nothing(
            self) -> None:
        write(self.fx.root, "data/a.txt", "a\n")
        (self.fx.root / "one").symlink_to("data/b.txt")  # dangling when committed
        (self.fx.root / "two").symlink_to("via/b.txt")  # through an untracked link
        commit_all(self.fx.root, "fixture")
        before = ops.gate_tree_digest(self.fx.state())
        write(self.fx.root, "data/b.txt", "created, untracked\n")
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)  # creation
        write(self.fx.root, "data/b.txt", "changed, untracked\n")
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)  # change
        (self.fx.root / "via").symlink_to("data")
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)  # intermediate
        (self.fx.root / "via").unlink()
        (self.fx.root / "data/b.txt").unlink()
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)  # removal
        (self.fx.root / "three").symlink_to("into")  # dangling when committed
        commit_all(self.fx.root, "three")
        before = ops.gate_tree_digest(self.fx.state())
        write(self.fx.root, "docs/STATUS.md", "# Status\n")  # excluded from the digest
        (self.fx.root / "into").symlink_to("docs/STATUS.md")  # untracked, into an exclusion
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)  # creation
        (self.fx.root / "into").unlink()
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)  # removal
        write(self.fx.root, "data/b.txt", "tracked now\n")
        commit_all(self.fx.root, "b tracked")
        self.assertNotEqual(ops.gate_tree_digest(self.fx.state()), before)

    def test_a_link_counts_by_its_text_alone_in_the_whole_tree_digest(self) -> None:
        write(self.fx.root, "AGENTS.md", "agents\n")
        (self.fx.root / "abs").symlink_to(f"{self.fx.root}/scratch/../AGENTS.md")
        (self.fx.root / "receipt").symlink_to("research/evidence/files/gates/future.json")
        commit_all(self.fx.root, "fixture")
        before = ops.gate_tree_digest(self.fx.state())
        write(self.fx.root, "scratch", "an untracked file on the route\n")
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)  # creation
        (self.fx.root / "scratch").unlink()
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)  # removal
        write(self.fx.root, "research/evidence/files/gates/future.json", "{}")
        commit_all(self.fx.root, "an excluded target, now tracked")
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)
        (self.fx.root / "receipt").unlink()
        (self.fx.root / "receipt").symlink_to("AGENTS.md")
        commit_all(self.fx.root, "retargeted")
        self.assertNotEqual(ops.gate_tree_digest(self.fx.state()), before)  # the text counts

    def test_agents_directory_is_ignored(self) -> None:
        self.assertIn("/.agents/", (ROOT / ".gitignore").read_text().splitlines())


class P7ReviewsJudgeContent(FixtureCase):
    def test_results_are_not_part_of_the_review_subject(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        subject = ops.review_subject(self.fx.state(), "CTX-CORE")
        write(self.fx.root, ".imce-evidence/CTX-CORE/rerun.json", '{"passed": 3}')
        begin = ops.inputs_digest(self.fx.state(), ["core"])
        ops.add_evidence(self.fx.state(), "EVD-CORE-RERUN", "test", "ci", "pass", "ctest",
                         [".imce-evidence/CTX-CORE/rerun.json"], ["core"],
                         ["CLM-CORE"], begin=begin)
        self.assertEqual(ops.review_subject(self.fx.state(), "CTX-CORE"), subject)
        self.assertFalse(any(b.startswith("no independent accepting review")
                             for b in ops.glue_blockers(self.fx.state(), "CTX-CORE")))

    def test_the_prompt_comes_from_the_template(self) -> None:
        state = self.fx.state()
        self.assertEqual(review.default_effort(state, "CTX-CORE"), "high")
        first = review.build_prompt(state, "CTX-CORE", "a" * 64, "b" * 40)
        self.assertIn("first review", first)
        self.assertIn("SUBJECT: " + "a" * 64, first)
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        state = self.fx.state()
        self.assertEqual(review.default_effort(state, "CTX-CORE"), "medium")
        prompt = review.build_prompt(state, "CTX-CORE", "c" * 64, "d" * 40, "Fixed F1.",
                                     since="e" * 40)
        self.assertIn("findings ledger", prompt)
        self.assertIn("> Findings: none (round 1).", prompt)  # previous report, quoted
        self.assertIn(f"git diff {'e' * 12}..{'d' * 12}", prompt)
        self.assertIn("Fixed F1.", prompt)
        self.assertIn("Blocking bar.", prompt)
        lines = prompt.splitlines()
        self.assertFalse(any(l.startswith(("SUBJECT", "VERDICT")) for l in lines))


class P7IntegrationResultsAreFresh(FixtureCase):
    """With results out of the review subject, the integration requirement
    counts only results that verified, fresh claims cite for their current
    specification and input exports."""

    def setUp(self) -> None:
        super().setUp()
        path = self.fx.root / "research/contexts/CTX-TIME.yaml"
        path.write_text(path.read_text().replace("paths: [time]", "paths: [core/time]"))
        ovl = self.fx.root / "research/overlaps/OVL-CORE-TIME.yaml"
        ovl.write_text(ovl.read_text().replace("file: time/api.json", "file: core/time/api.json"))
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.blocker = ("output core/time extends core of CTX-CORE: cite a fresh passing "
                        "integration result with --tested core")

    def deliver_time(self) -> None:
        """CTX-TIME with a verified, sealed claim citing a passing aggregate
        result (tested core and core/time): the requirement is met."""
        self.fx.deliver("CTX-TIME", "core/time", "double", "claude", "codex",
                        tested=["core", "core/time"], reviewed=["core", "core/time"])
        self.assertNotIn(self.blocker, ops.glue_blockers(self.fx.state(), "CTX-TIME"))

    def only(self, *reasons: str) -> None:
        """Asserts the blocker, and that only the checks ``reasons`` fail."""
        state = self.fx.state()
        claim = state.claims["CLM-TIME"]
        evd = state.evidence["EVD-TIME-TEST-1"]
        checks = {
            "proposed": claim.get("status") == "verified",
            "stale": not ops.claim_staleness(state, "CLM-TIME"),
            "spec": evd["claim_specs"]["CLM-TIME"] == ops.claim_spec(state, "CLM-TIME"),
            "inputs": ops.inputs_current(state, "CTX-TIME", evd),
            "tested": all(ops.tested_matches(state, "CTX-TIME", r, d)
                          for r, d in evd["tested_inputs"].items()),
        }
        self.assertEqual([k for k, ok in checks.items() if not ok], list(reasons))
        self.assertIn(self.blocker, ops.glue_blockers(state, "CTX-TIME"))

    def test_a_proposed_claim_does_not_count(self) -> None:
        self.deliver_time()
        edit_yaml(self.fx.root / "research/claims/CLM-TIME.yaml",
                  lambda d: d.update(status="proposed"))
        self.only("proposed")

    def test_a_stale_claim_does_not_count(self) -> None:
        self.deliver_time()
        edit_yaml(self.fx.root / "research/evidence/EVD-TIME-REVIEW-1.yaml",
                  lambda d: d.update(note="edited after the seal"))
        self.only("stale")

    def test_a_result_for_an_obsolete_specification_does_not_count(self) -> None:
        self.deliver_time()
        path = self.fx.root / "research/claims/CLM-TIME.yaml"
        edit_yaml(path, lambda d: d.update(statement="Reworded."))
        fingerprint = ops.claim_fingerprint(self.fx.state(), "CLM-TIME")
        edit_yaml(path, lambda d: d["input_hashes"].update(claim=fingerprint))  # resealed
        # A seal over results for another specification is stale for that
        # reason alone (the seal itself is current).
        self.assertEqual(ops.claim_staleness(self.fx.state(), "CLM-TIME"),
                         ["specification since EVD-TIME-TEST-1",
                          "specification since EVD-TIME-REVIEW-1"])
        self.only("stale", "spec")

    def test_a_result_on_obsolete_input_exports_does_not_count(self) -> None:
        # CTX-CORE also outputs a page outside core: re-glued with a changed
        # page, its exports change while the bytes the aggregate tested do not.
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text().replace("paths: [core]", "paths: [core, docs/OS.md]"))
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2",
                        reviewed=["core", "docs/OS.md"])
        ops.glue(self.fx.state(), "CTX-CORE")
        self.deliver_time()
        write(self.fx.root, "docs/OS.md", "# OS\n\n## Binding rules\n\n- Changed.\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="3",
                        reviewed=["core", "docs/OS.md"])
        ops.glue(self.fx.state(), "CTX-CORE")
        self.only("inputs")


class P9NoBookkeepingConflicts(FixtureCase):
    def test_events_go_to_one_file_per_node_and_gate(self) -> None:
        ops.log_event(self.fx.state(), "status:active", "CTX-CORE")
        ops.log_event(self.fx.state(), "status:active", "CTX-TIME")
        ops.log_event(self.fx.state(), "evidence:pass", None, gate="M0")
        ops.log_event(self.fx.state(), "note", None)
        runs = self.fx.root / "research" / "runs"
        self.assertEqual(sorted(p.name for p in runs.glob("*.jsonl")),
                         ["CTX-CORE.jsonl", "CTX-TIME.jsonl", "gate-M0.jsonl", "other.jsonl"])
        events = ops.recent_events(self.fx.state())
        self.assertEqual(len(events), 4)
        self.assertEqual(events, sorted(events, key=lambda e: e["time"], reverse=True))

    def test_the_status_page_is_regenerated_on_main(self) -> None:
        flow = yaml.safe_load((ROOT / ".github/workflows/ci.yml").read_text())
        job = flow["jobs"]["status-page"]
        self.assertEqual(job["permissions"], {"contents": "write"})
        script = "\n".join(step.get("run", "") for step in job["steps"])
        self.assertIn("tools/imce-os status --write", script)
        self.assertIn("git push -q origin HEAD:main", script)
        skill = (ROOT / ".claude/skills/imce-dev/SKILL.md").read_text()
        self.assertFalse("Run `tools/imce-os status --write`, commit and push." in skill,
                         "the skill still commits the status page on node branches")


class P11Loop(unittest.TestCase):
    SCRIPT = ROOT / "tools" / "autodev.sh"

    def function(self, name: str) -> str:
        text = self.SCRIPT.read_text()
        start = text.index(f"{name}() {{")
        return text[start:text.index("\n}\n", start) + 3]

    def test_the_last_gate_comes_from_the_project(self) -> None:
        gates = yaml.safe_load((ROOT / "research/project.yaml").read_text())["gates"]
        out = subprocess.run(["bash", "-c", self.function("last_gate") + f'last_gate "{ROOT}"'],
                             capture_output=True, text=True, check=True).stdout.strip()
        self.assertEqual(out, gates[-1]["id"])
        self.assertNotIn("M5", self.SCRIPT.read_text())

    def test_defaults_limit_lock_and_rotation(self) -> None:
        text = self.SCRIPT.read_text()
        self.assertIn('lanes="${IMCE_LANES:-3}"', text)
        self.assertIn('timeout --kill-after=120 "$limit" claude', text)
        self.assertIn('flock -n "$lock"', text)
        logs = Path(self.enterContext(__import__("tempfile").TemporaryDirectory()))
        for i in range(5):
            (logs / f"lane2-2026010{i}T000000Z.log").write_text("x")
        (logs / "lane1-20260101T000000Z.log").write_text("x")
        subprocess.run(["bash", "-c", f'logs="{logs}"; keep=2; ' + self.function("rotate_logs")
                        + "rotate_logs 2"], check=True)
        self.assertEqual(sorted(p.name for p in logs.iterdir()),
                         ["lane1-20260101T000000Z.log", "lane2-20260103T000000Z.log",
                          "lane2-20260104T000000Z.log"])


class FetchBound(unittest.TestCase):
    """A fetch of origin that hangs (SSH on some hosts) is cut off after
    IMCE_FETCH_TIMEOUT seconds, and release_passed then reports no pass."""

    SCRIPT = P11Loop.SCRIPT
    function = P11Loop.function

    def test_every_fetch_is_bounded(self) -> None:
        text = self.SCRIPT.read_text()
        self.assertIn('fetch_limit="${IMCE_FETCH_TIMEOUT:-120}"', text)
        fetches = [line for line in text.splitlines()
                   if re.search(r"\bgit\b.*\bfetch\b", line) and not line.lstrip().startswith("#")]
        self.assertEqual(len(fetches), 1, fetches)
        self.assertIn('timeout --kill-after=10 "$fetch_limit" git', fetches[0])

    def test_a_hung_fetch_is_cut_off_and_counts_as_no_pass(self) -> None:
        bin_dir = Path(self.enterContext(__import__("tempfile").TemporaryDirectory()))
        fake = bin_dir / "git"
        fake.write_text("#!/bin/sh\ncase \" $* \" in *\" fetch \"*) exec sleep 30;; esac\n"
                        "echo unexpected git \"$@\" >&2; exit 3\n")
        fake.chmod(0o755)
        env = dict(os.environ, PATH=f"{bin_dir}:{os.environ['PATH']}")
        script = ('fetch_limit=1\n' + self.function("fetch_main")
                  + self.function("last_gate") + self.function("release_passed")
                  + f'release_passed "{bin_dir}"; echo "rc=$?"')
        start = time.monotonic()
        out = subprocess.run(["bash", "-c", script], capture_output=True, text=True,
                             env=env, timeout=25)
        self.assertLess(time.monotonic() - start, 20)
        self.assertEqual(out.stdout.strip(), "rc=1", out.stderr)
        self.assertNotIn("unexpected git", out.stderr)  # no worktree after a failed fetch


class P12StaleFiles(FixtureCase):
    def test_a_rule_for_a_missing_tool_and_an_unlisted_decision_are_refused(self) -> None:
        write(self.fx.root, ".claude/settings.json", json.dumps({"permissions": {"allow": [
            "Bash(tools/task.sh *)", "Bash(python3 tools/*)", "Bash(git *)"]}}))
        write(self.fx.root, "docs/decisions/README.md", "| [0001](0001-first.md) First |\n"
                                                        "| [0002](0002-gone.md) Gone |\n")
        write(self.fx.root, "docs/decisions/0001-first.md", "# 1\n")
        write(self.fx.root, "docs/decisions/0003-unlisted.md", "# 3\n")
        write(self.fx.root, "tools/run.py", "")
        problems = model.validate(self.fx.state())
        self.assertIn(".claude/settings.json: allow rule Bash(tools/task.sh *) names no file",
                      problems)
        self.assertFalse(any("python3 tools/*" in p for p in problems), problems)
        self.assertIn("docs/decisions/README.md: links 0002-gone.md, which does not exist",
                      problems)
        self.assertIn("docs/decisions/README.md: does not list the record 0003-unlisted.md",
                      problems)


class P2FailureRetestScope(FixtureCase):
    """A failure is re-tested on what its claim is about: the paths it tested
    inside the claim's declared inputs and the node's outputs. A command the
    node replaced is resolved only by a successor the claim names, which the
    review subject holds (CTX-BUILD's F11, 2026-12-23)."""

    def setUp(self) -> None:
        super().setUp()
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        write(self.fx.root, "tools/run.py", "print(1)\n")

    def record(self, evd_id: str, verdict: str, tested: list[str], stamp: str,
               command: str = "check", config: str | None = None, kind: str = "test") -> None:
        name = f".imce-evidence/CTX-CORE/{evd_id}.json"
        write(self.fx.root, name, "{}")
        ops.add_evidence(self.fx.state(), evd_id, kind, "ci", verdict, command, [name],
                         tested, ["CLM-CORE"], config=config)
        self.fx.stamp(evd_id, stamp)

    def retire(self, entries: object) -> None:
        edit_yaml(self.fx.root / "research/claims/CLM-CORE.yaml",
                  lambda d: d.__setitem__("retired_failures", entries))

    def test_a_path_outside_the_claim_is_not_re_tested(self) -> None:
        self.record("EVD-CORE-F", "fail", ["core", "tools"], "2026-01-01T00:00:01+00:00")
        self.record("EVD-CORE-P", "pass", ["core"], "2026-01-01T00:00:02+00:00")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        write(self.fx.root, "tools/run.py", "print(2)\n")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])

    def test_every_tested_path_in_the_scope_is_still_re_tested(self) -> None:
        write(self.fx.root, "core/a.json", "1")
        self.record("EVD-CORE-F", "fail", ["core/a.json", "core/api.json", "tools"],
                    "2026-01-01T00:00:01+00:00")
        self.record("EVD-CORE-P", "pass", ["core/a.json"], "2026-01-01T00:00:02+00:00")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), ["EVD-CORE-F"])

    def test_a_scope_path_inside_a_tested_directory_is_re_tested_by_name(self) -> None:
        write(self.fx.root, "docs/OS.md", "# OS\n")
        edit_yaml(self.fx.root / "research/claims/CLM-CORE.yaml",
                  lambda d: d.__setitem__("inputs", ["core", "docs/OS.md"]))
        self.record("EVD-CORE-F", "fail", ["core", "docs"], "2026-01-01T00:00:01+00:00")
        self.record("EVD-CORE-P", "pass", ["core"], "2026-01-01T00:00:02+00:00")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), ["EVD-CORE-F"])
        self.record("EVD-CORE-P2", "pass", ["core", "docs/OS.md"], "2026-01-01T00:00:03+00:00")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])

    def test_another_command_resolves_only_as_a_named_successor(self) -> None:
        self.record("EVD-CORE-F", "fail", ["core", "tools"], "2026-01-01T00:00:01+00:00",
                    command="old workflow", config="cpu")
        self.record("EVD-CORE-P", "pass", ["core"], "2026-01-01T00:00:02+00:00",
                    command="new workflow", config="gcc")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), ["EVD-CORE-F"])
        subject = ops.review_subject(self.fx.state(), "CTX-CORE")
        self.retire([{"failure": "EVD-CORE-F", "successor": "EVD-CORE-P",
                      "reason": "the node replaced the old workflow"}])
        self.assertEqual(model.validate(self.fx.state()), [])
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        # The review judges the naming, and a glued manifest binds it.
        self.assertNotEqual(ops.review_subject(self.fx.state(), "CTX-CORE"), subject)
        write(self.fx.root, "core/api.json", '{"precision": "quad"}')  # successor outdated
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), ["EVD-CORE-F"])

    def test_a_successor_must_be_a_later_pass_of_the_same_type_covering_the_scope(self) -> None:
        write(self.fx.root, "core/a.json", "1")
        self.record("EVD-CORE-F", "fail", ["core/a.json"], "2026-01-01T00:00:02+00:00",
                    command="old")
        self.record("EVD-CORE-EARLY", "pass", ["core/a.json"], "2026-01-01T00:00:01+00:00",
                    command="new")
        self.record("EVD-CORE-NARROW", "pass", ["core/api.json"], "2026-01-01T00:00:03+00:00",
                    command="new")
        self.record("EVD-CORE-BUILD", "pass", ["core/a.json"], "2026-01-01T00:00:04+00:00",
                    command="new", kind="build")
        for successor in ("EVD-CORE-EARLY", "EVD-CORE-NARROW"):
            self.retire([{"failure": "EVD-CORE-F", "successor": successor, "reason": "replaced"}])
            self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"),
                             ["EVD-CORE-F"], successor)
        self.retire([{"failure": "EVD-CORE-F", "successor": "EVD-CORE-BUILD", "reason": "r"}])
        self.assertIn("claim CLM-CORE: successor EVD-CORE-BUILD is not a passing result of "
                      "the same type about this claim", model.validate(self.fx.state()))
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), ["EVD-CORE-F"])

    def test_a_named_successor_must_qualify_even_when_an_ordinary_rerun_exists(self) -> None:
        # F18 of EVD-OS-REVIEW-73.
        write(self.fx.root, "core/a.json", "1")
        self.record("EVD-CORE-EARLY", "pass", ["core"], "2026-01-01T00:00:01+00:00",
                    command="new")
        self.record("EVD-CORE-F", "fail", ["core"], "2026-01-01T00:00:02+00:00")
        self.record("EVD-CORE-NARROW", "pass", ["core/a.json"], "2026-01-01T00:00:03+00:00",
                    command="new")
        self.record("EVD-CORE-RERUN", "pass", ["core"], "2026-01-01T00:00:04+00:00")
        self.record("EVD-CORE-GOOD", "pass", ["core"], "2026-01-01T00:00:05+00:00",
                    command="new")
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        for successor in ("EVD-CORE-EARLY", "EVD-CORE-NARROW"):
            self.retire([{"failure": "EVD-CORE-F", "successor": successor, "reason": "r"}])
            self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"),
                             ["EVD-CORE-F"], successor)
        self.retire([{"failure": "EVD-CORE-F", "successor": "EVD-CORE-GOOD", "reason": "r"}])
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        write(self.fx.root, "core/a.json", "2")  # the named successor is stale
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), ["EVD-CORE-F"])

    def test_malformed_retirements_are_refused(self) -> None:
        self.record("EVD-CORE-F", "fail", ["core"], "2026-01-01T00:00:01+00:00")
        self.record("EVD-CORE-P", "pass", ["core"], "2026-01-01T00:00:02+00:00")
        cases = {
            "[]": "claim CLM-CORE: retired_failures must be a non-empty list",
            "[{failure: EVD-CORE-F, successor: EVD-CORE-P}]":
                "claim CLM-CORE: each retired failure needs exactly failure, successor and reason",
            "[{failure: EVD-CORE-P, successor: EVD-CORE-P, reason: r}]":
                "claim CLM-CORE: retired failure EVD-CORE-P is not a failing result about this "
                "claim",
            "[{failure: EVD-CORE-F, successor: EVD-CORE-F, reason: r}]":
                "claim CLM-CORE: successor EVD-CORE-F is not a passing result of the same type "
                "about this claim",
            "[{failure: EVD-CORE-F, successor: EVD-CORE-P, reason: r},"
            " {failure: EVD-CORE-F, successor: EVD-CORE-P, reason: s}]":
                "claim CLM-CORE: retired failure EVD-CORE-F is named twice",
        }
        for text, problem in cases.items():
            self.retire(yaml.safe_load(text))
            self.assertIn(problem, model.validate(self.fx.state()), text)

    def test_a_retirement_added_after_gluing_makes_the_node_unsound(self) -> None:
        ops.glue(self.fx.state(), "CTX-CORE")
        self.record("EVD-CORE-F", "fail", ["core"], "2026-01-01T00:00:01+00:00", command="old")
        self.record("EVD-CORE-P", "pass", ["core"], "2026-01-01T00:00:02+00:00", command="new")
        self.assertTrue(ops.context_health(self.fx.state(), "CTX-CORE"))  # unresolved
        self.retire([{"failure": "EVD-CORE-F", "successor": "EVD-CORE-P", "reason": "r"}])
        self.assertEqual(ops.unresolved_failures(self.fx.state(), "CLM-CORE"), [])
        self.assertIn("CTX-CORE: claim CLM-CORE changed since gluing",
                      ops.context_health(self.fx.state(), "CTX-CORE"))


if __name__ == "__main__":
    unittest.main()
