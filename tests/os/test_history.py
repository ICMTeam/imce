# SPDX-License-Identifier: Apache-2.0
"""Tests of the history repair of 23 December 2026
(research/history/2026-12-23-lead-decision-history.md, items 2 and 3).

What the tool decides depends only on the checked-out tree and on history
reachable from HEAD. A commit of a squash-merged and deleted branch is not
read from objects, even where this clone still holds it; the digests the
compatibility rules need at such commits come from the tracked ledger
``research/history/unreachable-digests.json``. Expected outcomes follow from
the lead's instruction: a single-branch clone answers as the original does.
"""

from __future__ import annotations

import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from imce_os import cli, history, model, ops  # noqa: E402
from test_imce_os import FixtureCase, context, write  # noqa: E402
from test_repair import commit_all, edit_yaml, git, legacy_review_subject  # noqa: E402

PAGE = "# OS\n\nPreface.\n\n## Binding rules\n\n- One.\n"
PREFACE = "# OS\n\nNew preface.\n\n## Binding rules\n\n- One.\n"
REVIEW = "no independent accepting review"


def answers(root: Path) -> dict:
    """Everything status and next decide, as plain data."""
    model.invalidate()
    state = model.load(root)
    memo: dict[str, list[str]] = {}
    return {"health": {c: ops.context_health(state, c, memo) for c in sorted(state.contexts)},
            "next": ops.ready_contexts(state, []),
            "validate": model.validate(state)}


def run_cli(*argv: str) -> tuple[int, str]:
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = cli.main(list(argv))
    model.invalidate()
    return code, out.getvalue() + err.getvalue()


class SquashMergedReview(FixtureCase):
    """CTX-TIME was reviewed (in the format before the process repair) on a
    node branch at commit C, while the page CTX-CORE exports from read as at
    C, and glued; CTX-USE consumes it. The branch then changed the page
    outside its exported section (CTX-CORE re-glued with the same exports),
    was squash-merged and deleted. The review counts only through the P2
    rule (the page as committed at C), and C is no longer in the history of
    main."""

    def setUp(self) -> None:
        super().setUp()
        root = self.fx.root
        write(root, "research/contexts/CTX-USE.yaml",
              context("CTX-USE", "M1", "[]", inputs="[CTX-TIME]", outputs="[use]"))
        cover = root / "research/covers/COV-M1.yaml"
        cover.write_text(cover.read_text().replace("{time: [CTX-TIME]}",
                                                   "{time: [CTX-TIME], use: [CTX-USE]}"))
        commit_all(root, "fixture")
        git(root, "branch", "-M", "main")
        ctx = root / "research/contexts/CTX-CORE.yaml"
        ctx.write_text(ctx.read_text().replace("paths: [core]", "paths: [core, docs/OS.md]")
                       + "exports: [docs/OS.md#binding-rules]\n")
        write(root, "docs/OS.md", PAGE)
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                        reviewed=["core", "docs/OS.md"])
        ops.glue(self.fx.state(), "CTX-CORE")
        commit_all(root, "core glued")
        git(root, "switch", "-q", "-c", "ctx/ctx-time")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex",
                        tested=["time", "docs/OS.md"], inputs=["time", "docs/OS.md"],
                        reviewed=["time", "docs/OS.md"])
        commit_all(root, "time delivered")
        self.review_commit = git(root, "rev-parse", "HEAD").strip()
        subject = legacy_review_subject(self.fx.state(), "CTX-TIME")
        report = "research/evidence/files/CTX-TIME/review-1.md"
        write(root, report, f"Old.\n\nSUBJECT: {subject}\n\nVERDICT: accept\n")
        digest = model.sha256_bytes((root / report).read_bytes())
        edit_yaml(root / "research/evidence/EVD-TIME-REVIEW-1.yaml", lambda d: d.update(
            subject=subject, commit=self.review_commit,
            sources=[{"path": report, "sha256": digest}]))
        commit_all(root, "review in the earlier format")
        ops.seal_claim(self.fx.state(), "CLM-TIME")  # C is in the history here
        ops.glue(self.fx.state(), "CTX-TIME")
        commit_all(root, "time glued")
        self.fx.deliver("CTX-USE", "use", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-USE")
        commit_all(root, "use glued")
        write(root, "docs/OS.md", PREFACE)  # outside the exported section
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2",
                        reviewed=["core", "docs/OS.md"])
        ops.glue(self.fx.state(), "CTX-CORE")
        commit_all(root, "preface")
        self.assertFalse(self.review_problems(root), "on the branch the review counts")
        self.assertEqual(self.unsound(root), {}, "on the branch every node is sound")
        git(root, "switch", "-q", "main")
        git(root, "merge", "-q", "--squash", "ctx/ctx-time")
        commit_all(root, "ctx/ctx-time (#1)")
        git(root, "branch", "-q", "-D", "ctx/ctx-time")
        model.invalidate()

    def review_problems(self, root: Path) -> list[str]:
        model.invalidate()
        return [p for p in ops.acceptance_problems(model.load(root), "CTX-TIME") if REVIEW in p]

    def unsound(self, root: Path) -> dict[str, list[str]]:
        found = answers(root)
        return {c: h for c, h in found["health"].items() if h}

    def reverify(self, root: Path) -> list[str]:
        return [w["context"] for w in answers(root)["next"] if w.get("action") == "reverify"]

    def clone(self) -> Path:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        target = Path(tmp.name) / "clone"
        git(Path(tmp.name), "clone", "-q", "--no-local", "--single-branch", "-b", "main",
            str(self.fx.root), str(target))
        return target

    def test_a_commit_outside_the_history_of_head_is_not_read_from_objects(self) -> None:
        root, commit = self.fx.root, self.review_commit
        self.assertIsNotNone(history._object_file(root, commit, "docs/OS.md"),
                             "the object is still here")
        self.assertFalse(history.reachable(root, commit))
        self.assertIsNone(history.file_at(root, commit, "docs/OS.md"))
        self.assertEqual(history.files_at(root, commit, ["docs/OS.md"]), {})
        self.assertIsNone(history.digest_at(root, commit, "docs/OS.md"))
        head = git(root, "rev-parse", "HEAD").strip()
        self.assertTrue(history.reachable(root, head))
        for name in ("HEAD", head[:12], "main"):  # names and abbreviations vary by clone
            self.assertFalse(history.reachable(root, name), name)

    def test_a_single_branch_clone_gives_the_same_answers(self) -> None:
        root = self.fx.root
        self.assertTrue(self.review_problems(root),
                        "without the ledger the unreachable commit explains nothing")
        # The glued node and its consumer need re-verification, here as in
        # a clone that never held the commit.
        self.assertEqual(sorted(self.unsound(root)), ["CTX-TIME", "CTX-USE"])
        self.assertTrue(any(REVIEW in h for h in self.unsound(root)["CTX-TIME"]))
        self.assertEqual(self.reverify(root)[:1], ["CTX-TIME"])
        clone = self.clone()
        self.assertEqual(answers(clone), answers(root))

    def test_the_recorded_ledger_keeps_the_review_exactly_in_every_clone(self) -> None:
        root = self.fx.root
        code, out = run_cli("--root", str(root), "history", "record")
        self.assertEqual(code, 0, out)
        self.assertEqual(history.ledger(root), {
            (self.review_commit, "docs/OS.md"): model.sha256_bytes(PAGE.encode())})
        self.assertEqual(run_cli("--root", str(root), "history", "check")[0], 0)
        commit_all(root, "ledger")
        self.assertEqual(self.review_problems(root), [])
        self.assertEqual(self.unsound(root), {})
        self.assertEqual(self.reverify(root), [])
        clone = self.clone()
        self.assertEqual(self.review_problems(clone), [])
        self.assertEqual(self.unsound(clone), {})
        self.assertEqual(answers(clone), answers(root))
        # The check recomputes from objects: a clone without them cannot
        # confirm the entries, and says so.
        code, out = run_cli("--root", str(clone), "history", "check")
        self.assertEqual(code, 1)
        self.assertIn("commit object not in this clone", out)
        # Recording again changes nothing.
        before = (root / history.LEDGER).read_bytes()
        self.assertEqual(run_cli("--root", str(root), "history", "record")[0], 0)
        self.assertEqual((root / history.LEDGER).read_bytes(), before)

    def test_a_wrong_ledger_digest_counts_for_nothing_and_the_check_finds_it(self) -> None:
        root = self.fx.root
        self.assertEqual(run_cli("--root", str(root), "history", "record")[0], 0)
        path = root / history.LEDGER
        data = json.loads(path.read_text())
        data["entries"][0]["sha256"] = model.sha256_bytes(PREFACE.encode())
        path.write_text(json.dumps(data, indent=1) + "\n")
        model.invalidate()
        self.assertTrue(self.review_problems(root))
        code, out = run_cli("--root", str(root), "history", "check")
        self.assertEqual(code, 1)
        self.assertIn("recorded", out)
        # And a record that disagrees with the objects is refused.
        code, out = run_cli("--root", str(root), "history", "record")
        self.assertEqual(code, 2, out)
        self.assertIn("disagree", out)

    def test_the_ledger_format_is_checked_by_validate(self) -> None:
        root = self.fx.root
        head = git(root, "rev-parse", "HEAD").strip()
        text = history.commit_text(root, self.review_commit)
        good = {"commit": self.review_commit, "commit_object": text, "path": "docs/OS.md",
                "sha256": "a" * 64}
        cases = {
            "not an object": [],
            "extra key": {"about": history.LEDGER_ABOUT, "entries": [], "x": 1},
            "about": {"about": "other", "entries": []},
            "entry keys": {"about": history.LEDGER_ABOUT, "entries": [{**good, "x": 1}]},
            "short commit": {"about": history.LEDGER_ABOUT,
                             "entries": [{**good, "commit": self.review_commit[:12]}]},
            "reachable": {"about": history.LEDGER_ABOUT,
                          "entries": [{**good, "commit": head,
                                       "commit_object": history.commit_text(root, head)}]},
            "other commit object": {"about": history.LEDGER_ABOUT,
                                    "entries": [{**good, "commit_object": text + "x"}]},
            "no commit object": {"about": history.LEDGER_ABOUT,
                                 "entries": [{k: v for k, v in good.items()
                                              if k != "commit_object"}]},
            "path": {"about": history.LEDGER_ABOUT,
                     "entries": [{**good, "path": "../docs/OS.md"}]},
            "digest": {"about": history.LEDGER_ABOUT,
                       "entries": [{**good, "sha256": "A" * 64}]},
            "repeat": {"about": history.LEDGER_ABOUT, "entries": [good, good]},
            "null": None,
            "digest newline": {"about": history.LEDGER_ABOUT,
                               "entries": [{**good, "sha256": "a" * 64 + "\n"}]},
            "commit newline": {"about": history.LEDGER_ABOUT,
                               "entries": [{**good, "commit": self.review_commit + "\n"}]},
            "dot path": {"about": history.LEDGER_ABOUT, "entries": [{**good, "path": "."}]},
            "unpaired surrogate": {"about": history.LEDGER_ABOUT,
                                   "entries": [{**good, "commit_object": "\ud800"}]},
            "nul path": {"about": history.LEDGER_ABOUT,
                         "entries": [{**good, "path": "docs/\u0000OS.md"}]},
        }
        for name, data in cases.items():
            with self.subTest(name):
                write(root, history.LEDGER, json.dumps(data))
                model.invalidate()
                problems = model.validate(model.load(root))
                self.assertTrue(any(history.LEDGER in p for p in problems), problems)
                self.assertEqual(history.ledger(root), {})
                code, out = run_cli("--root", str(root), "history", "check")
                self.assertEqual(code, 1, out)  # a format error, not a crash
                self.assertIn(history.LEDGER, out)
        write(root, history.LEDGER, "{")
        self.assertTrue(any(history.LEDGER in p for p in model.validate(model.load(root))))
        write(root, history.LEDGER, json.dumps({"about": history.LEDGER_ABOUT,
                                                "entries": [good]}))
        model.invalidate()
        self.assertFalse([p for p in model.validate(model.load(root)) if history.LEDGER in p])


class LedgerRegeneration(SquashMergedReview):
    """``history record`` keeps a valid entry it cannot recompute, but never
    an entry that is malformed or ambiguous (its key listed twice)."""

    def ledger_with(self, root: Path, *entries: dict) -> None:
        write(root, history.LEDGER, json.dumps({"about": history.LEDGER_ABOUT,
                                                "entries": list(entries)}, indent=1) + "\n")
        model.invalidate()

    def entry(self, page: str) -> dict:
        return {"commit": self.review_commit,
                "commit_object": history.commit_text(self.fx.root, self.review_commit),
                "path": "docs/OS.md", "sha256": model.sha256_bytes(page.encode())}

    def test_conflicting_duplicates_are_dropped_in_either_order(self) -> None:
        clone = self.clone()  # without the reviewed commit's objects
        for first, second in ((PAGE, PREFACE), (PREFACE, PAGE)):
            with self.subTest(last=second[:12]):
                self.ledger_with(clone, self.entry(first), self.entry(second))
                self.assertTrue(any(history.LEDGER in p
                                    for p in model.validate(model.load(clone))))
                code, out = run_cli("--root", str(clone), "history", "record")
                self.assertEqual(code, 0, out)
                self.assertIn(f"left out {self.review_commit} docs/OS.md", out)
                self.assertEqual(history.ledger_problems(clone), [])
                self.assertEqual(history.ledger(clone), {})
                self.assertTrue(self.review_problems(clone))
                self.assertIn("CTX-TIME", self.unsound(clone))
        # Where the objects are, the digest is recomputed from them.
        root = self.fx.root
        self.ledger_with(root, self.entry(PREFACE), self.entry(PAGE))
        self.assertEqual(run_cli("--root", str(root), "history", "record")[0], 0)
        self.assertEqual(history.ledger(root), {
            (self.review_commit, "docs/OS.md"): model.sha256_bytes(PAGE.encode())})
        self.assertEqual(self.unsound(root), {})

    def test_a_key_repeated_by_a_malformed_entry_is_dropped_in_either_order(self) -> None:
        clone = self.clone()
        bad = {**self.entry(PREFACE), "commit_object": "\ud800"}
        for entries in ((self.entry(PAGE), bad), (bad, self.entry(PAGE))):
            with self.subTest(first=entries[0]["commit_object"][:6]):
                self.ledger_with(clone, *entries)
                code, out = run_cli("--root", str(clone), "history", "record")
                self.assertEqual(code, 0, out)
                self.assertEqual(history.ledger_problems(clone), [])
                self.assertEqual(history.ledger(clone), {})
                self.assertTrue(self.review_problems(clone))
                self.assertIn("CTX-TIME", self.unsound(clone))

    def test_an_entry_the_objects_here_disprove_is_refused(self) -> None:
        # A deleted branch commit whose tree has no docs/OS.md: a ledger
        # entry claiming a regular file there is disproved by the objects.
        root = self.fx.root
        git(root, "switch", "-q", "-c", "gone")
        git(root, "rm", "-q", "docs/OS.md")
        commit_all(root, "no page")
        gone = git(root, "rev-parse", "HEAD").strip()
        git(root, "switch", "-q", "main")
        git(root, "branch", "-q", "-D", "gone")
        edit_yaml(root / "research/evidence/EVD-TIME-REVIEW-1.yaml",
                  lambda d: d.update(commit=gone))
        entry = {**self.entry(PAGE), "commit": gone,
                 "commit_object": history.commit_text(root, gone)}
        self.ledger_with(root, entry)
        before = (root / history.LEDGER).read_bytes()
        code, out = run_cli("--root", str(root), "history", "check")
        self.assertEqual(code, 1, out)
        code, out = run_cli("--root", str(root), "history", "record")
        self.assertEqual(code, 2, out)
        self.assertIn(f"disagree with ledger entries (history check shows them): {gone}", out)
        self.assertEqual((root / history.LEDGER).read_bytes(), before)

    def test_a_valid_entry_is_kept_where_it_cannot_be_recomputed(self) -> None:
        clone = self.clone()
        self.ledger_with(clone, self.entry(PAGE))
        code, out = run_cli("--root", str(clone), "history", "record")
        self.assertEqual(code, 0, out)
        self.assertIn(f"kept {self.review_commit} docs/OS.md from the ledger", out)
        self.assertEqual(self.unsound(clone), {})

    def test_an_unencodable_commit_object_is_a_format_error_and_is_regenerated(self) -> None:
        root = self.fx.root
        self.ledger_with(root, {**self.entry(PAGE), "commit_object": "\ud800"})
        self.assertTrue(any(history.LEDGER in p for p in model.validate(model.load(root))))
        self.assertEqual(history.ledger(root), {})
        code, out = run_cli("--root", str(root), "history", "check")
        self.assertEqual(code, 1, out)
        self.assertEqual(run_cli("--root", str(root), "history", "record")[0], 0)
        self.assertEqual(history.ledger_problems(root), [])
        self.assertEqual(history.ledger(root), {
            (self.review_commit, "docs/OS.md"): model.sha256_bytes(PAGE.encode())})


class TagObjectInTheLedger(SquashMergedReview):
    """A ledger entry keyed by an annotated tag's object ID (peeled by Git
    to the reviewed commit) is no commit: it is refused and explains
    nothing, in every clone, and recording drops it."""

    def test_a_tag_keyed_entry_counts_for_nothing_and_is_dropped(self) -> None:
        root = self.fx.root
        git(root, "tag", "-a", "-m", "reviewed", "gone", self.review_commit)
        tag = git(root, "rev-parse", "gone").strip()
        git(root, "tag", "-d", "gone")
        # The review names the tag's ID; the ledger has a matching digest
        # for it, with the commit object of the commit the tag points to.
        edit_yaml(root / "research/evidence/EVD-TIME-REVIEW-1.yaml",
                  lambda d: d.update(commit=tag))
        entry = {"commit": tag, "commit_object": history.commit_text(root, self.review_commit),
                 "path": "docs/OS.md", "sha256": model.sha256_bytes(PAGE.encode())}
        write(root, history.LEDGER, json.dumps({"about": history.LEDGER_ABOUT,
                                                "entries": [entry]}, indent=1) + "\n")
        commit_all(root, "tag-keyed ledger entry")
        clone = self.clone()
        for repo in (root, clone):
            with self.subTest(repo=repo.name):
                model.invalidate()
                self.assertTrue(any(history.LEDGER in p
                                    for p in model.validate(model.load(repo))))
                self.assertIsNone(history.digest_at(repo, tag, "docs/OS.md"))
                self.assertTrue(self.review_problems(repo))
                self.assertIn("CTX-TIME", self.unsound(repo))
        self.assertEqual(answers(clone), answers(root))
        code, out = run_cli("--root", str(root), "history", "record")
        self.assertEqual(code, 0, out)
        self.assertIn(f"left out {tag} docs/OS.md", out)
        self.assertEqual(history.ledger_problems(root), [])
        self.assertEqual(history.ledger(root), {})  # the entry is gone


class ReleaseHistory(SquashMergedReview):
    """The release history check (``history_covered``) reads only full
    commit IDs in the history of HEAD, like every other historical read."""

    def test_names_abbreviations_and_unreachable_commits_do_not_count(self) -> None:
        root = self.fx.root
        head = git(root, "rev-parse", "HEAD").strip()
        parent = git(root, "rev-parse", "HEAD~1").strip()
        git(root, "branch", "local-only", "HEAD")
        clone = self.clone()
        for repo in (root, clone):
            model.invalidate()
            state = model.load(repo)
            with self.subTest(repo=repo.name):
                self.assertTrue(ops.history_covered(state, head))
                for name in ("HEAD", "local-only", head[:12], parent[:12], "main",
                             self.review_commit):
                    self.assertFalse(ops.history_covered(state, name), name)
        # The full ID of a tag object whose reference was deleted: Git would
        # peel it to HEAD here, but it is no commit, and a clone lacks it.
        git(root, "tag", "-a", "-m", "release", "gone", "HEAD")
        tag = git(root, "rev-parse", "gone").strip()
        git(root, "tag", "-d", "gone")
        self.assertNotEqual(tag, head)
        history._REACHABLE.clear()
        for repo in (root, clone):
            model.invalidate()
            self.assertFalse(history.reachable(repo, tag))
            self.assertFalse(ops.history_covered(model.load(repo), tag))
            self.assertIsNone(history.file_at(repo, tag, "docs/OS.md"))
            self.assertTrue(ops.history_covered(model.load(repo), head))
        # The full ID of an ancestor is judged by its later commits (the
        # squash commit changes more than receipts), in both alike.
        self.assertEqual(ops.history_covered(model.load(root), parent),
                         ops.history_covered(model.load(clone), parent))


class RepositoryLedger(unittest.TestCase):
    """The ledger committed on this branch has the format the tool writes."""

    def test_the_committed_ledger_is_well_formed(self) -> None:
        self.assertEqual(history.ledger_problems(ROOT), [])
        data = json.loads((ROOT / history.LEDGER).read_text())
        rewritten = json.dumps(data, indent=1) + "\n"
        self.assertEqual((ROOT / history.LEDGER).read_text(), rewritten)


if __name__ == "__main__":
    unittest.main()
