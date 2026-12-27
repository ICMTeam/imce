# SPDX-License-Identifier: Apache-2.0
"""Loading, hashing and structural validation of the IMCE research state.

The authored state lives in ``research/`` as YAML manifests. Each manifest
has a ``kind`` and an ``id`` equal to its file stem. This module reads the
manifests, computes content hashes and reports every structural problem.
It never executes text found in a manifest.
"""

from __future__ import annotations

import bisect
import contextlib
import csv
import datetime as dt
import hashlib
import json
import errno
import os
import posixpath
import re
import subprocess
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import yaml

# The C loader parses the research files exactly as the pure-Python one
# (tests/os checks it on the repository) and is about ten times faster.
SAFE_LOADER = getattr(yaml, "CSafeLoader", yaml.SafeLoader)


def safe_load(text: Any) -> Any:
    """``yaml.safe_load`` with the C loader when it is present."""
    return yaml.load(text, Loader=SAFE_LOADER)


# Content hashes memoised for one command (``run_cache``): a command reads a
# tree that does not change under it, except through the tool's own writes,
# which call ``invalidate``. Library calls outside a run hash afresh.
_RUN: dict[Any, Any] | None = None


@contextlib.contextmanager
def run_cache():
    """Memoises file listings and content hashes until the block ends."""
    global _RUN
    outer = _RUN
    if outer is None:
        _RUN = {}
    try:
        yield
    finally:
        _RUN = outer


def invalidate() -> None:
    """Forgets memoised hashes after the tool wrote a file."""
    if _RUN is not None:
        _RUN.clear()


KINDS = {
    "contexts": "Context",
    "covers": "Cover",
    "overlaps": "Overlap",
    "claims": "Claim",
    "evidence": "Evidence",
}
CONTEXT_STATUSES = ("planned", "active", "review", "glued", "blocked")
VOLATILE_CONTEXT_KEYS = ("status", "blocked_reason", "implementer")
CLAIM_STATUSES = ("proposed", "verified", "refuted")
EVIDENCE_TYPES = (
    "test", "review", "derivation", "benchmark", "reference", "build",
    "device", "decision",
)
RESULT_TYPES = EVIDENCE_TYPES  # every passing record binds the content it is about
SHA256 = re.compile(r"[0-9a-f]{64}")
VERDICT_LINE = re.compile(r"^VERDICT: (accept|return)$")
SUBJECT_LINE = re.compile(r"^SUBJECT: ([0-9a-f]{64})$", re.M)
VERDICTS = ("pass", "fail")
CHECK_TYPES = (
    "value_equal", "value_is", "contains", "set_equal", "content_hash_equal",
    "digest_of", "file_exists", "claim_verified", "context_glued",
)
LAYERS = ("foundation", "kernels", "solvers", "engine")
TIERS = ("baseline", "extension")
# Pairs that must not depend on each other in either direction (architecture
# ownership rules: time/space and evolution/kinetic are usable alone).
INDEPENDENT_MODULES = (
    ("kernels.time", "kernels.space"),
    ("solvers.evolution", "solvers.kinetic"),
)
SKIP_PARTS = {".git", "__pycache__"}
# Generated trees skipped only at the repository root (see .gitignore).
SKIP_ROOTS = {"build", ".ai", ".imce-autodev", ".imce-evidence", ".venv", "node_modules"}
ID_PATTERN = {
    "Context": re.compile(r"^CTX-[A-Z0-9][A-Z0-9-]*$"),
    "Cover": re.compile(r"^COV-[A-Z0-9][A-Z0-9-]*$"),
    "Overlap": re.compile(r"^OVL-[A-Z0-9][A-Z0-9-]*$"),
    "Claim": re.compile(r"^CLM-[A-Z0-9][A-Z0-9-]*$"),
    "Evidence": re.compile(r"^EVD-[A-Z0-9][A-Z0-9-]*$"),
}


class StateError(Exception):
    """Raised when a command cannot proceed on the current state."""


def sha256_bytes(data: bytes) -> str:
    """Returns the hexadecimal SHA-256 digest of ``data``."""
    return hashlib.sha256(data).hexdigest()


def canonical_hash(value: Any) -> str:
    """Returns the SHA-256 of ``value`` as compact, key-sorted UTF-8 JSON."""
    text = json.dumps(value, sort_keys=True, separators=(",", ":"),
                      ensure_ascii=False, default=str)
    return sha256_bytes(text.encode("utf-8"))


def structural_context(data: dict[str, Any]) -> dict[str, Any]:
    """A context manifest without its lifecycle fields."""
    return {k: v for k, v in data.items() if k not in VOLATILE_CONTEXT_KEYS}


# Scheduling metadata: where and when a node is planned, not what it is.
# Moving a node to another gate, re-estimating it or retitling it reopens
# nothing (lead decision of 2026-12-23, P3).
SCHEDULING_CONTEXT_KEYS = ("gate", "days", "title")


def content_context(data: dict[str, Any]) -> dict[str, Any]:
    """A context manifest without lifecycle and scheduling fields: what its
    content hash, claim fingerprints and review subject bind."""
    return {k: v for k, v in structural_context(data).items()
            if k not in SCHEDULING_CONTEXT_KEYS}


ABSENT = hashlib.sha256(b"imce-os: verified absent").hexdigest()


CLAIM_BOOKKEEPING = ("status", "evidence", "input_hashes", "sealed_at", "sealed_commit")
# Files the tool itself rewrites as work proceeds; `validate` checks them on
# every command. They are not the content a result tests (a result must not
# be outdated by its own record, a glue or a status change); whole-tree
# digests (raw) include them, except gate receipts, glue manifests, run log, status.
# Evidence (records and the result files they pin by SHA-256) is append-only;
# `validate` checks every pinned hash, and glue and cover refuse unpinned
# result files.
# Claims are bookkeeping too: each is bound by its own specification hash
# (claim_spec in every record, the fingerprint in its seal), so another
# node's new or reworded claim does not outdate a result that tested a
# directory holding research/claims.
# Raw run output (``RAW_OUTPUT`` below) is reserved the same way: deletable at
# any time, it is never tested, bound by a claim or hashed through a link.
BOOKKEEPING = ("research/lifecycle", "research/glue", "research/runs", "research/evidence",
               "research/claims", "docs/STATUS.md", ".imce-evidence")


# Rules the tool's own bookkeeping depends on: content, owned by CTX-OS.
BOOKKEEPING_RULES = ("research/evidence/.gitattributes",)

# Raw run output (lead decision of 2026-12-24, third): written to this
# untracked, Git-ignored directory and deletable at any time. A record of a
# result keeps the output's SHA-256, size and a short excerpt; no check
# reads the file. Documents (review reports and recorded lead decisions,
# which later reviews and pages cite) stay tracked under
# research/evidence/files, which a record made before the decision may also
# name for a raw output that has since been removed.
DOCUMENT_TYPES = ("review", "decision")
RAW_OUTPUT = ".imce-evidence"
assert RAW_OUTPUT in BOOKKEEPING
EVIDENCE_FILES = "research/evidence/files"
# Raw outputs that records made before the decision name under
# research/evidence/files, removed by the migration: evidence ID -> list of
# {path, sha256}. Only these may name a raw output there.
RAW_MIGRATION = "research/history/raw-output-migration.json"
EXCERPT_LINES = 20
EXCERPT_WIDTH = 240
_RESULT_WORD = re.compile(
    r"(?i)\b(?:pass(?:ed|es)?|fail(?:ed|ures?|s)?|errors?|ok|tests?|summary|verdict"
    r"|exit(?:ed)?|status|skipped|ran|total)\b")
_CONTROL = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]|[\x00-\x08\x0b-\x1f\x7f]")


def output_excerpt(data: bytes, root: Path | None = None) -> str:
    """The lines of a run's output that state its result: the last
    ``EXCERPT_LINES`` non-blank lines naming a result word (all non-blank
    lines when none does), each cut at ``EXCERPT_WIDTH`` characters, with
    terminal control sequences removed and the repository and home
    directories shortened."""
    text = _CONTROL.sub("", data.decode("utf-8", errors="replace"))
    for prefix, short in ((str(root.resolve()) if root else None, "<repo>"),
                          (str(Path.home()), "~")):
        if prefix and prefix != "/":
            text = text.replace(prefix, short)
    lines = [line.rstrip() for line in text.splitlines() if line.strip()]
    chosen = [line for line in lines if _RESULT_WORD.search(line)] or lines
    return "\n".join(line[:EXCERPT_WIDTH] for line in chosen[-EXCERPT_LINES:])


def raw_source(evd: dict[str, Any]) -> bool:
    """Whether a record's sources are raw run output (every result but a
    review or a decision), which no check reads, rather than a tracked
    document."""
    return evd.get("type") not in DOCUMENT_TYPES


def git_tracks(root: Path, rel: str) -> bool:
    """Whether Git's index holds ``rel`` (or a path below it)."""
    out = subprocess.run(["git", "-C", str(root), "ls-files", "-z", "--", rel],
                         capture_output=True)
    return out.returncode == 0 and bool(out.stdout)


def raw_in_repository(root: Path, rel: str) -> bool:
    """Whether ``rel``, as spelled, once its links are resolved, or along the
    route of any linked component (a link that enters the raw-output
    directory and leaves it again included), lies in the raw-output
    directory."""
    if not isinstance(rel, str):
        return False
    if is_under(norm_path(rel), RAW_OUTPUT):
        return True
    real = _resolved(root, rel)
    if real is not None and is_under(norm_path(real), RAW_OUTPUT):
        return True
    base = root.resolve()
    here = base
    for part in norm_path(rel).split("/"):
        here = here / part
        if here.is_symlink():
            if _route_enters(base, here, (RAW_OUTPUT,)):
                return True
            try:
                here = here.resolve()
            except (OSError, RuntimeError):
                return False
    return False


def raw_migration(root: Path) -> tuple[dict[str, set[tuple[str, str]]], list[str]]:
    """The migration inventory (evidence ID -> {(path, sha256)}) and the
    problems with its form."""
    path = root / RAW_MIGRATION
    if not path.is_file():
        return {}, []
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except ValueError:
        return {}, [f"{RAW_MIGRATION}: not JSON"]
    if not isinstance(data, dict):
        return {}, [f"{RAW_MIGRATION}: must map evidence IDs to lists of sources"]
    found: dict[str, set[tuple[str, str]]] = {}
    problems = []
    for evd_id, entries in data.items():
        if not isinstance(entries, list) or not all(
                isinstance(e, dict) and set(e) == {"path", "sha256"}
                and isinstance(e["path"], str) and not _bad_path(e["path"])
                and is_under(e["path"], EVIDENCE_FILES)
                and isinstance(e["sha256"], str) and SHA256.fullmatch(e["sha256"])
                for e in entries):
            problems.append(f"{RAW_MIGRATION}: {evd_id}: each entry is "
                            "{path under research/evidence/files, sha256}")
            continue
        found[evd_id] = {(e["path"], e["sha256"]) for e in entries}
    return found, problems


def source_problem(root: Path, evd: dict[str, Any], source: dict[str, Any]) -> str | None:
    """A source a check reads that is missing or changed. Documents (review
    reports, decisions) must be present and unchanged. Raw output is not read, except that a
    file still tracked at a pre-decision path under research/evidence/files
    must keep its pinned bytes."""
    rel = str(source.get("path", ""))
    path = root / rel
    if raw_source(evd) and (not is_under(rel, EVIDENCE_FILES) or not path.is_file()):
        return None
    if not path.is_file():
        return f"missing source {rel}"
    if sha256_bytes(path.read_bytes()) != source.get("sha256"):
        return f"source {rel} changed"
    return None

# Plan data (lead decisions of 2026-12-24): validate checks it on every
# change (CI research-state), and each claim binds its own context through
# its fingerprint. One rule, applied at one point: a claim input, seal key,
# context reference or export is refused when it is not a repository path in
# normal form, passes through a symbolic link, or resolves onto plan data
# (``path_problems``). A directory around plan data leaves it out of its
# hash, as for a shared path.
PLAN_DATA = ("research/contexts", "research/covers", "research/project.yaml")


def _in_plan_data(rel: str) -> bool:
    return any(is_under(rel, p) for p in PLAN_DATA)


def is_plan_data(root: Path, rel: str) -> bool:
    """Whether ``rel`` resolves onto plan data (or inside it): resolve, then
    test, so neither a spelling nor a link reaches it unseen."""
    if not isinstance(rel, str) or not rel or "\0" in rel:
        return False
    real = _resolved(root, rel)
    return _in_plan_data(norm_path(rel)) or (real is not None and _in_plan_data(real))


def path_problems(root: Path, rel: Any) -> list[str]:
    """The refusal rule of the plan-data decision for one path: not a
    repository path in normal form, passing through a symbolic link, or
    resolving onto plan data. Empty when none applies."""
    problems = []
    if _bad_path(rel):
        problems.append("is not a repository path in normal form")
    elif _linked(root, rel):
        problems.append("is or lies behind a symbolic link")
    if isinstance(rel, str) and is_plan_data(root, rel):
        problems.append("is plan data, which validate checks on every change; a claim "
                        "does not bind it")
    if isinstance(rel, str) and raw_in_repository(root, rel):
        problems.append(f"lies in the raw output ({RAW_OUTPUT}), which may be deleted at "
                        "any time; nothing binds it")
    return problems


def reference_problems(root: Path, ctx: dict[str, Any]) -> list[str]:
    """The refusal rule for a context's ``references`` (the file part of
    each), which must be a list of strings. Validate, evidence add and
    claim seal all use it."""
    if "references" not in ctx:
        return []
    refs = ctx["references"]
    if not isinstance(refs, list) or not all(isinstance(r, str) for r in refs):
        return ["references must be a list of paths"]
    return [f"reference {ref} {p}" for ref in refs
            for p in path_problems(root, ref.partition("#")[0])]


def export_problems(root: Path, ctx: dict[str, Any]) -> list[str]:
    """The refusal rule for a context's effective exports: its ``exports``
    when given as a list, else every output (the default)."""
    if "exports" in ctx:  # declared: ``path#section`` names a section of the path
        exported = ctx["exports"]
        entries = [(e, e.partition("#")[0]) for e in exported if isinstance(e, str)] \
            if isinstance(exported, list) else []
    else:  # by default every output, a path as written (``#`` included)
        outputs = (ctx.get("outputs") or {}).get("paths", []) or []
        entries = [(o, o) for o in outputs if isinstance(o, str)]
    return [f"export {entry} {p}" for entry, rel in entries for p in path_problems(root, rel)]


def seal_key_problems(root: Path, hashes: Any) -> list[str]:
    """The refusal rule for the material keys of ``input_hashes`` (all but
    the fingerprint ``claim``), whatever the claim's status."""
    if not isinstance(hashes, dict):
        return []
    return [f"input_hashes key {key!r} {p}" for key in hashes if key != "claim"
            for p in path_problems(root, key)]


def context_inputs(ctx: dict[str, Any]) -> list[str]:
    """A context's prerequisite IDs; a malformed list (which validate
    reports, and run begin refuses) reads as none."""
    inputs = ctx.get("inputs", [])
    return list(inputs) if isinstance(inputs, list) and all(
        isinstance(d, str) for d in inputs) else []


def _bookkeeping(rel: str) -> bool:
    return rel not in BOOKKEEPING_RULES and any(is_under(rel, x) for x in BOOKKEEPING)


def _under_any(rel: str, parents: list[str] | tuple[str, ...]) -> bool:
    """``is_under(rel, p)`` for some ``p``, for a ``rel`` in normal form and
    parents already in normal form (the hot loop of directory hashes)."""
    for parent in parents:
        if rel == parent or rel.startswith(parent + "/"):
            return True
    return False


def _bookkeeping_fast(rel: str) -> bool:
    """``_bookkeeping`` for a path in normal form."""
    return rel not in BOOKKEEPING_RULES and _under_any(rel, BOOKKEEPING)


def _resolved(root: Path, rel: str) -> str | None:
    """``rel`` with its links resolved, relative to ``root``; None when it
    leaves the repository or cannot be resolved (a link loop)."""
    try:
        return (root / rel).resolve().relative_to(root.resolve()).as_posix()
    except (ValueError, OSError, RuntimeError):
        return None


def bookkeeping_route(root: Path, rel: str) -> bool:
    """Whether ``rel`` is bookkeeping as spelled or once its links are
    resolved (``research/link/X.yaml`` with ``link -> claims`` is a claim)."""
    if _bookkeeping(norm_path(rel)):
        return True
    real = _resolved(root, rel)
    return real is not None and _bookkeeping(norm_path(real))


def claim_input_problems(root: Path, claim: dict[str, Any]) -> list[str]:
    """Problems with a claim's declared inputs: when given, a list of
    repository paths in normal form, each reached without a link (a
    directory hash records a link, not its target, so a result could not
    bind the content), none of them bookkeeping (another claim is a
    dependency, ``depends_on``, bound by its seal) or plan data."""
    if "inputs" not in claim:
        return []
    inputs = claim["inputs"]
    if not isinstance(inputs, list) or any(_bad_path(rel) for rel in inputs):
        return ["inputs must be a list of repository paths in normal form"]
    problems = [f"input {rel} is plan data, which validate checks on every "
                "change; a claim does not bind it" for rel in inputs if is_plan_data(root, rel)]
    for rel in inputs:
        if bookkeeping_route(root, rel):
            problems.append(f"input {rel} is bookkeeping; use depends_on for another claim")
        elif _linked(root, rel):
            problems.append(f"input {rel} is or lies behind a link; declare the path "
                            "it names")
    return problems


def _linked(root: Path, rel: str) -> bool:
    """Whether ``rel`` or one of its parents is a link (dangling included)."""
    parts = rel.split("/")
    return any((root / "/".join(parts[:n])).is_symlink() for n in range(1, len(parts) + 1))


def _file_digest(root: Path, path: Path, raw: bool = False) -> str:
    if _RUN is not None:
        key = ("file", str(path), raw)
        if key not in _RUN:
            _RUN[key] = _file_digest_now(root, path, raw)
        return _RUN[key]
    return _file_digest_now(root, path, raw)


def _file_digest_now(root: Path, path: Path, raw: bool = False) -> str:
    rel = path.relative_to(root).as_posix()
    if not raw and rel.startswith("research/claims/") and path.suffix == ".yaml":
        # A claim's bookkeeping (its cited evidence, status and seal) is
        # rewritten by the tool and checked by `validate` on every command;
        # citing a result must not outdate that result. Sealing rewrites the
        # file, so it carries no comments.
        try:
            data = safe_load(path.read_text(encoding="utf-8"))
        except yaml.YAMLError:
            data = None
        if isinstance(data, dict):
            return canonical_hash({"claim": {k: v for k, v in data.items()
                                             if k not in CLAIM_BOOKKEEPING},
                                   "executable": bool(path.stat().st_mode & 0o100)})
    digest = sha256_bytes(path.read_bytes())
    if path.stat().st_mode & 0o100:
        # The owner's executable bit is content (as Git records it): an entry
        # point that loses it breaks.
        return sha256_bytes(f"{digest}\0executable".encode("utf-8"))
    return digest


def _walk(path: Path) -> list[Path]:
    """Every entry below ``path`` without following directory links."""
    found = []
    for current, dirs, files in os.walk(path, followlinks=False):
        here = Path(current)
        found.extend(here / name for name in files)
        found.extend(here / name for name in dirs if (here / name).is_symlink())
    return found


def norm_path(rel: str) -> str:
    """Normal form of a repository-relative path (no ``./``, no trailing ``/``)."""
    return posixpath.normpath(str(rel)).strip("/") if rel else ""


def is_under(path: str, parent: str) -> bool:
    """Whether ``path`` equals ``parent`` or lies below it (normal forms)."""
    path, parent = norm_path(path), norm_path(parent)
    return path == parent or path.startswith(parent + "/")


_CHECKOUT_ROOTS: dict[Path, bool] = {}


def _git(base: Path, *args: str) -> bytes:
    return subprocess.run(["git", "--literal-pathspecs", "-C", str(base), *args],
                          capture_output=True, check=True).stdout


def _is_checkout_root(base: Path) -> bool:
    """Whether ``base`` is the top of a Git checkout (cached per process)."""
    if base not in _CHECKOUT_ROOTS:
        try:
            top = _git(base, "rev-parse", "--show-toplevel").decode("utf-8").strip()
            _CHECKOUT_ROOTS[base] = Path(top).resolve() == base
        except (OSError, subprocess.CalledProcessError):
            _CHECKOUT_ROOTS[base] = False
    return _CHECKOUT_ROOTS[base]


def _checkout_entries(base: Path, rel: str,
                      tracked_only: bool = False) -> dict[str, str | None]:
    """Files Git lists below ``rel``: tracked ones (a submodule maps to
    ``gitlink:<pinned commit>``) and, unless ``tracked_only``, untracked
    ones that are not ignored (mapped to None: hash what is on disk).
    Sparse checkouts are refused when the state is loaded. Within a run the
    whole checkout is listed once and filtered."""
    if _RUN is not None:
        key = ("ls", base, tracked_only)
        if key not in _RUN:
            listing = _checkout_entries_now(base, ".", tracked_only)
            _RUN[key] = (sorted(listing), listing)
        names, listing = _RUN[key]
        rel = norm_path(rel)
        if rel in ("", "."):
            return dict(listing)
        out = {rel: listing[rel]} if rel in listing else {}
        start = bisect.bisect_left(names, rel + "/")
        for name in names[start:]:
            if not name.startswith(rel + "/"):
                break
            out[name] = listing[name]
        return out
    return _checkout_entries_now(base, rel, tracked_only)


def _checkout_entries_now(base: Path, rel: str,
                          tracked_only: bool = False) -> dict[str, str | None]:
    entries: dict[str, str | None] = {}
    for line in _git(base, "ls-files", "-s", "-z", "--", rel).decode("utf-8").split("\0"):
        if line:
            meta, path = line.split("\t", 1)
            mode, obj = meta.split()[:2]
            entries[path] = f"gitlink:{obj}" if mode == "160000" else None
    if tracked_only:
        return entries
    for path in _git(base, "ls-files", "-o", "--exclude-standard", "-z", "--",
                     rel).decode("utf-8").split("\0"):
        if path:
            entries.setdefault(path.rstrip("/"), None)
    return entries


def _gitlinks(base: Path) -> dict[str, str]:
    """Submodule paths of the checkout at ``base`` and their pins."""
    out = {}
    for line in _git(base, "ls-files", "-s", "-z").decode("utf-8").split("\0"):
        if line:
            meta, path = line.split("\t", 1)
            mode, obj = meta.split()[:2]
            if mode == "160000":
                out[path] = obj
    return out


_FOLLOWING: set[Path] = set()


def _route_enters(base: Path, item: Path, exclude: list[str] | tuple[str, ...]) -> bool:
    """Whether resolving the link ``item`` step by step, as the kernel does,
    visits a path inside an excluded output (through an intermediate link
    too). Such a link counts by its text only, so another node's links can
    neither add to nor take from the hash."""
    parts, here, hops = list(Path(os.readlink(item)).parts), item.parent, 0
    while parts:
        part = parts.pop(0)
        if part in ("", "."):
            continue
        if part == "..":
            here = here.parent
            continue
        step = Path(part) if os.path.isabs(part) else here / part
        if (step == base or base in step.parents) and any(
                is_under(step.relative_to(base).as_posix(), x) for x in exclude):
            return True
        if step.is_symlink():
            hops += 1
            if hops > 40:  # the kernel's limit; the route is untraversable anyway
                return False
            parts = list(Path(os.readlink(step)).parts) + parts
        else:
            here = step
    return False


def _link_digest(base: Path, item: Path, raw: bool,
                 exclude: list[str] | tuple[str, ...] = (),
                 bookkeeping: bool | None = None, tracked_only: bool = False) -> str:
    """A link's target text and, for a target inside the repository, the
    resolved route and the target's content (so a change behind the link is
    a change); an excluded or bookkeeping target contributes the text only,
    and a route that cannot be traversed is marked ``untraversable``."""
    text = f"link:{os.readlink(item)}"
    if tracked_only:
        # A whole-tree digest hashes every tracked file itself, links and
        # their tracked targets alike: a link counts by its target text
        # alone, so nothing untracked or excluded behind it is looked at.
        return text
    if exclude and _route_enters(base, item, exclude):
        return text  # a route through another node's output counts by its text only
    try:
        loose = item.resolve()
    except (OSError, RuntimeError):
        return text
    if _route_enters(base, item, (RAW_OUTPUT,)):
        return text  # a route through the deletable raw output counts by its text only
    if (loose == base or base in loose.parents) and (
            is_under(loose.relative_to(base).as_posix(), RAW_OUTPUT)  # deletable: never read
            or any(is_under(loose.relative_to(base).as_posix(), x) for x in exclude)
            or (not (raw if bookkeeping is None else bookkeeping)
                and _bookkeeping(loose.relative_to(base).as_posix()))):
        return text  # an excluded or bookkeeping target counts by the link text only
    try:
        # The kernel walks the link text as written: ``v1/..`` fails when
        # ``v1`` is missing or not a directory, although it normalizes away.
        os.stat(item)
        target = item.resolve(strict=True)
    except OSError as error:
        return text + f"\0untraversable:{errno.errorcode.get(error.errno, error.errno)}"
    except RuntimeError:
        return text + "\0untraversable:ELOOP"
    inside = target == base or base in target.parents
    if inside:
        # The resolved route: retargeting an intermediate link is a change.
        text += f"\0to:{target.relative_to(base).as_posix() or '.'}"
    if inside and target.exists() and target not in _FOLLOWING:
        _FOLLOWING.add(target)
        try:
            inner = hash_path(base, target.relative_to(base).as_posix(), exclude, raw=raw,
                              bookkeeping=bookkeeping, tracked_only=tracked_only)
        finally:
            _FOLLOWING.discard(target)
        text += f":{inner}"
    return text


def _entry_line(base: Path, item: Path, raw: bool,
                exclude: list[str] | tuple[str, ...] = (),
                bookkeeping: bool | None = None, tracked_only: bool = False) -> str | None:
    item_rel = item.relative_to(base).as_posix()
    if item.is_symlink():
        # A link is content: its target text and in-repository target.
        return (f"{item_rel}\0"
                f"{_link_digest(base, item, raw, exclude, bookkeeping, tracked_only)}\n")
    if item.is_file():
        return f"{item_rel}\0{_file_digest(base, item, raw)}\n"
    return None


def hash_path(root: Path, rel: str, exclude: list[str] | tuple[str, ...] = (),
              raw: bool = False, bookkeeping: bool | None = None,
              tracked_only: bool = False) -> str | None:
    """Hashes a file or a directory tree below ``root``.

    A file hashes to the SHA-256 of its raw bytes (equal to ``sha256sum``),
    except a claim file, which hashes without its bookkeeping fields. A
    directory hashes to the SHA-256 of its sorted ``path\\0digest`` lines,
    without the subpaths in ``exclude``. At the top of a Git checkout the
    lines are the files Git lists (tracked ones, cache-named directories
    included, a submodule as its pinned commit, and untracked ones that are
    not ignored); elsewhere every file is walked, skipping cache directories,
    root build output and the root ``.git`` entry (a regular file is never
    skipped for its name). With ``raw`` a context manifest hashes to its
    bytes like any file. Bookkeeping (lifecycle, evidence, glue, run log,
    status page) is skipped unless ``bookkeeping`` is true; it defaults to
    ``raw``. With ``tracked_only`` (whole-tree digests) a directory in a
    checkout lists only the files Git tracks, so untracked files in a
    worktree do not change it, and a link in it counts by its target text
    alone (its tracked target is hashed as itself). A missing path returns
    ``None``.
    """
    if bookkeeping is None:
        bookkeeping = raw
    if _RUN is not None and not _FOLLOWING:
        # Memoised only outside a link's recursion, whose cycle guard makes
        # an inner result depend on the route that reached it.
        key = ("hash", str(root), rel, tuple(exclude), raw, bookkeeping, tracked_only)
        if key not in _RUN:
            _RUN[key] = _hash_path_now(root, rel, exclude, raw, bookkeeping, tracked_only)
        return _RUN[key]
    return _hash_path_now(root, rel, exclude, raw, bookkeeping, tracked_only)


def _hash_path_now(root: Path, rel: str, exclude: list[str] | tuple[str, ...],
                   raw: bool, bookkeeping: bool, tracked_only: bool) -> str | None:
    base = root.resolve()
    named = base / rel
    if named.is_symlink():
        # A named link is content too: its target text and in-repository
        # target, and where its parent directory really is (a parent that
        # became a link to a sibling moves the entry itself).
        parent_rel = posixpath.dirname(norm_path(rel)) or "."
        try:
            os.stat(named.parent)
            parent_real = named.parent.resolve(strict=True).relative_to(base).as_posix() or "."
        except (OSError, RuntimeError, ValueError):
            parent_real = "untraversable"
        route = "" if parent_real == parent_rel else f"parent\0{parent_rel}\0{parent_real}\n"
        return sha256_bytes((route + _link_digest(base, named, raw, exclude, bookkeeping,
                                                  tracked_only)).encode("utf-8"))
    try:
        os.stat(named)  # traversable as the kernel walks it
        path = named.resolve(strict=True)
    except FileNotFoundError:
        return None  # absent (ENOENT): the only verified absence
    except OSError as error:
        # ENOTDIR, ELOOP, ...: not absent, a different broken route.
        code = errno.errorcode.get(error.errno, str(error.errno))
        return sha256_bytes(f"untraversable:{code}".encode("utf-8"))
    except RuntimeError:
        return sha256_bytes(b"untraversable:ELOOP")
    if path != base and base not in path.parents:
        raise StateError(f"path escapes the repository: {rel}")
    if not path.is_file() and not path.is_dir():
        return None
    lines = []
    real = path.relative_to(base).as_posix() or "."
    if real != (norm_path(rel) or "."):
        # Reached through a linked parent: bind the route and list the target.
        lines.append(f"via\0{norm_path(rel)}\0{real}\n")
    checkout = _is_checkout_root(base)
    if path.is_file():
        digest = _file_digest(base, path, raw)
        if not lines:
            return digest  # a plain file: equal to `sha256sum` (claims aside)
        return sha256_bytes(("".join(lines) + f"file\0{digest}\n").encode("utf-8"))
    excluded = [norm_path(x) for x in exclude]
    if checkout:
        for item_rel, pin in sorted(_checkout_entries(base, real, tracked_only).items()):
            if _under_any(item_rel, excluded) or (
                    not bookkeeping and _bookkeeping_fast(item_rel)):
                continue
            if pin is not None:
                lines.append(f"{item_rel}\0{pin}\n")  # refused at load; never reached
            elif (line := _entry_line(base, base / item_rel, raw, exclude,
                                      bookkeeping, tracked_only)) is not None:
                lines.append(line)
    else:
        for item in sorted(_walk(path), key=lambda p: p.relative_to(base).as_posix()):
            item_rel = item.relative_to(base).as_posix()
            if any(is_under(item_rel, x) for x in exclude) or (
                    not bookkeeping and _bookkeeping(item_rel)):
                continue
            parts = item.relative_to(base).parts
            if (parts[0] == ".git" or SKIP_PARTS & set(parts[:-1])
                    or (len(parts) > 1 and parts[0] in SKIP_ROOTS)):
                continue
            if (line := _entry_line(base, item, raw, exclude, bookkeeping)) is not None:
                lines.append(line)
    return sha256_bytes("".join(lines).encode("utf-8"))


@dataclass
class Module:
    """One row of ``docs/architecture/modules.csv``."""

    id: str
    layer: str
    tier: str
    depends_on: list[str]
    responsibility: str


@dataclass
class State:
    """The loaded research state of one repository."""

    root: Path
    project: dict[str, Any] = field(default_factory=dict)
    items: dict[str, dict[str, dict[str, Any]]] = field(default_factory=dict)
    files: dict[str, Path] = field(default_factory=dict)
    modules: dict[str, Module] = field(default_factory=dict)
    problems: list[str] = field(default_factory=list)

    @property
    def contexts(self) -> dict[str, dict[str, Any]]:
        """Contexts by ID."""
        return self.items["Context"]

    @property
    def covers(self) -> dict[str, dict[str, Any]]:
        """Covers by ID."""
        return self.items["Cover"]

    @property
    def overlaps(self) -> dict[str, dict[str, Any]]:
        """Overlaps by ID."""
        return self.items["Overlap"]

    @property
    def claims(self) -> dict[str, dict[str, Any]]:
        """Claims by ID."""
        return self.items["Claim"]

    @property
    def evidence(self) -> dict[str, dict[str, Any]]:
        """Evidence records by ID."""
        return self.items["Evidence"]

    def gates(self) -> dict[str, dict[str, Any]]:
        """Gates of the project by ID, in date order."""
        return {g["id"]: g for g in self.project.get("gates", [])}

    def glue_manifest(self, ctx_id: str) -> Path:
        """Path of the gluing manifest of a context."""
        return self.root / "research" / "glue" / f"{ctx_id}.json"

    def rel(self, item_id: str) -> str:
        """Repository-relative path of a manifest."""
        return self.files[item_id].relative_to(self.root).as_posix()


def _load_yaml(path: Path) -> Any:
    with path.open(encoding="utf-8") as handle:
        return safe_load(handle)


def load(root: Path) -> State:
    """Loads every manifest below ``root/research`` and the module registry.

    Problems found while loading are collected in ``State.problems``; loading
    itself raises only when ``research/project.yaml`` is missing.
    """
    state = State(root=root)
    research = root / "research"
    if _is_checkout_root(root.resolve()):
        tags = _git(root.resolve(), "ls-files", "-v", "-z").decode("utf-8").split("\0")
        if any(t[:1] in ("S", "s") for t in tags if t):
            # An omitted file could hide a review or a shipped file.
            raise StateError("this is a sparse checkout; imce-os needs every tracked file "
                             "(run `git sparse-checkout disable`)")
        if _gitlinks(root.resolve()):
            # A submodule's pin does not fix its working files, links or
            # skipped checkouts; vendor a copy with attribution (notices/<CTX>.txt).
            raise StateError("submodules are not supported; vendor a copy with attribution "
                             "and a notice entry (notices/<CTX>.txt) instead: " + ", ".join(sorted(_gitlinks(
                                 root.resolve()))))
        if _git(root.resolve(), "rev-parse", "--is-shallow-repository").strip() == b"true":
            # History-dependent checks (scans of every commit) need all of it.
            raise StateError("this is a shallow clone; imce-os needs the full history "
                             "(run `git fetch --unshallow`)")
    project_file = research / "project.yaml"
    if not project_file.is_file():
        raise StateError(f"missing {project_file.relative_to(root)}")
    state.project = _load_yaml(project_file) or {}
    for folder, kind in KINDS.items():
        state.items[kind] = {}
        directory = research / folder
        files = sorted(directory.glob("*.yaml")) if directory.is_dir() else []
        for path in files:
            rel = path.relative_to(root).as_posix()
            try:
                data = _load_yaml(path)
            except yaml.YAMLError as error:
                state.problems.append(f"{rel}: invalid YAML: {error}")
                continue
            if not isinstance(data, dict):
                state.problems.append(f"{rel}: not a mapping")
                continue
            if data.get("kind") != kind:
                state.problems.append(f"{rel}: kind must be {kind}")
                continue
            item_id = data.get("id")
            if item_id != path.stem:
                state.problems.append(f"{rel}: id {item_id!r} must equal {path.stem!r}")
                continue
            if not ID_PATTERN[kind].fullmatch(item_id):
                state.problems.append(f"{rel}: malformed id {item_id}")
                continue
            state.items[kind][item_id] = data
            state.files[item_id] = path
    lifecycle = research / "lifecycle"
    for ctx_id, data in state.items.get("Context", {}).items():
        written = [k for k in VOLATILE_CONTEXT_KEYS if k in data]
        if written:
            state.problems.append(f"research/contexts/{ctx_id}.yaml: lifecycle fields "
                                  f"{', '.join(written)} belong in research/lifecycle/"
                                  f"{ctx_id}.yaml")
        path = lifecycle / f"{ctx_id}.yaml"
        fields: Any = {"status": "planned"}
        if path.is_file():
            try:
                fields = _load_yaml(path)
            except yaml.YAMLError as error:
                state.problems.append(f"research/lifecycle/{ctx_id}.yaml: invalid YAML: {error}")
                fields = {}
            if not isinstance(fields, dict) or set(fields) - set(VOLATILE_CONTEXT_KEYS):
                state.problems.append(f"research/lifecycle/{ctx_id}.yaml: only "
                                      f"{', '.join(VOLATILE_CONTEXT_KEYS)}")
                fields = fields if isinstance(fields, dict) else {}
        data.update({k: v for k, v in fields.items() if k in VOLATILE_CONTEXT_KEYS})
    if lifecycle.is_dir():
        for path in sorted(lifecycle.glob("*")):
            if path.stem not in state.items.get("Context", {}) or path.suffix != ".yaml":
                state.problems.append(f"research/lifecycle/{path.name}: no such context")
    modules_file = root / "docs" / "architecture" / "modules.csv"
    if modules_file.is_file():
        with modules_file.open(encoding="utf-8", newline="") as handle:
            reader = csv.DictReader(handle)
            columns = ["id", "layer", "tier", "depends_on", "responsibility"]
            if reader.fieldnames != columns:
                state.problems.append(f"modules.csv: columns must be {','.join(columns)}")
                return state
            for row in reader:
                if None in row or None in row.values():
                    state.problems.append(f"modules.csv:{reader.line_num}: expected {len(columns)} fields")
                    continue
                if row["id"] in state.modules:
                    state.problems.append(f"modules.csv: duplicate module {row['id']}")
                deps = [d for d in (row.get("depends_on") or "").split(";") if d]
                state.modules[row["id"]] = Module(
                    row["id"], row["layer"], row.get("tier", ""), deps,
                    row.get("responsibility", ""))
    else:
        state.problems.append("docs/architecture/modules.csv is missing")
    return state


def _date(value: Any, where: str, problems: list[str]) -> dt.date | None:
    if isinstance(value, dt.date):
        return value
    try:
        return dt.date.fromisoformat(str(value))
    except ValueError:
        problems.append(f"{where}: not an ISO date: {value!r}")
        return None


def topological_order(nodes: dict[str, list[str]]) -> tuple[list[str], list[str]]:
    """Orders ``nodes`` (id -> prerequisites) so prerequisites come first.

    Returns the order and the IDs left on a cycle (empty when acyclic).
    """
    remaining = {k: set(v) & set(nodes) for k, v in nodes.items()}
    order: list[str] = []
    ready = sorted(k for k, v in remaining.items() if not v)
    while ready:
        node = ready.pop(0)
        order.append(node)
        for other in sorted(remaining):
            if node in remaining[other]:
                remaining[other].discard(node)
                if not remaining[other] and other not in order and other not in ready:
                    ready.append(other)
        ready.sort()
    cyclic = sorted(k for k in nodes if k not in order)
    return order, cyclic


def is_shared(state: State, rel: str) -> bool:
    """Whether ``rel`` lies in (or contains) a shared path of the project."""
    return any(is_under(rel, p) or is_under(p, rel)
               for p in state.project.get("shared_paths", []) or [])


def dependents(state: State) -> dict[str, set[str]]:
    """Maps each context to every context that has it as a transitive input."""
    direct: dict[str, set[str]] = {k: set() for k in state.contexts}
    for ctx_id, ctx in state.contexts.items():
        for dep in context_inputs(ctx):
            if dep in direct:
                direct[dep].add(ctx_id)
    result: dict[str, set[str]] = {}
    for start in direct:
        seen: set[str] = set()
        todo = list(direct[start])
        while todo:
            node = todo.pop()
            if node not in seen:
                seen.add(node)
                todo.extend(direct.get(node, ()))
        result[start] = seen
    return result


def _bad_path(rel: Any) -> bool:
    return (not isinstance(rel, str) or not rel or rel.startswith("/") or rel == "."
            or "\0" in rel or norm_path(rel) != rel or rel == ".." or rel.startswith("../"))


def review_verdict(state: State, evd: dict[str, Any]) -> str | None:
    """The verdict on the last non-blank line of a review's first source."""
    sources = evd.get("sources") or []
    if not sources:
        return None
    path = state.root / sources[0].get("path", "")
    if not path.is_file():
        return None
    return _report_verdict(path.read_text(encoding="utf-8", errors="replace"))


def _report_verdict(text: str) -> str | None:
    """``accept`` or ``return`` when the report's one VERDICT line is last."""
    lines = [l.strip() for l in text.split("\n") if l.strip()]  # newlines only
    verdicts = [l for l in lines if VERDICT_LINE.match(l)]
    if len(verdicts) != 1 or lines[-1] != verdicts[0]:
        return None
    return VERDICT_LINE.match(lines[-1]).group(1)


def review_report_problem(text: str) -> str | None:
    """Why a new review report is refused, or None. Shared by ``evidence
    add`` and ``imce-os review``: one SUBJECT line naming a digest, and one
    VERDICT declaration, the last line, exactly ``VERDICT: accept|return``."""
    # Lines end at a newline only (not at a form feed or other separator).
    lines = (text[:-1] if text.endswith("\n") else text).split("\n")
    if len(SUBJECT_LINE.findall(text)) != 1 or \
            sum(1 for l in lines if l.lstrip().upper().startswith("SUBJECT")) != 1:
        return ("a review report names exactly one `SUBJECT: <digest>` (the subject the "
                "reviewer judged)")
    # The last line verbatim, ended by at most one newline.
    if sum(1 for l in lines if l.lstrip().upper().startswith("VERDICT")) != 1 \
            or not VERDICT_LINE.fullmatch(lines[-1]):
        return "the report must end with its one line `VERDICT: accept` or `VERDICT: return`"
    return None


def manifest_problems(state: State, ctx_id: str) -> list[str]:
    """Checks that a glue manifest exists, is intact and names this node."""
    path = state.glue_manifest(ctx_id)
    if not path.is_file():
        return [f"glued without research/glue/{ctx_id}.json"]
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except json.JSONDecodeError:
        return [f"research/glue/{ctx_id}.json is not JSON"]
    recorded = data.pop("manifest_hash", None)
    problems = []
    if recorded != canonical_hash(data):
        problems.append(f"research/glue/{ctx_id}.json was altered")
    if data.get("context") != ctx_id:
        problems.append(f"research/glue/{ctx_id}.json names {data.get('context')}")
    return problems


def validate(state: State) -> list[str]:
    """Returns every structural problem of the state; empty when valid."""
    problems = list(state.problems)
    _validate_project(state, problems)
    _validate_modules(state, problems)
    _validate_contexts(state, problems)
    _validate_claims_and_evidence(state, problems)
    _validate_overlaps(state, problems)
    _validate_covers(state, problems)
    _validate_repository_files(state, problems)
    _validate_dependency_record(state, problems)
    from . import history  # history imports this module
    problems.extend(history.ledger_problems(state.root))
    return problems


DEPENDENCY_RECORD = "docs/dependencies.json"
# A whole context ID token (the grammar of ID_PATTERN["Context"]), not a
# prefix of a longer one.
CONTEXT_ID = re.compile(r"(?<![A-Za-z0-9-])CTX-[A-Z0-9][A-Z0-9-]*(?![A-Za-z0-9-])")


def declared_providers(data: Any) -> list[tuple[Any, list[str]]] | None:
    """(entry, context IDs its ``consumer`` names) for each entry of the
    ``providers`` list of a parsed dependency record, or None when the
    record is not an object whose ``providers`` (if present) is a list. An
    entry declares the nodes it names (lead decision of 2026-12-27)."""
    if not isinstance(data, dict):
        return None
    providers = data.get("providers", [])
    if not isinstance(providers, list):
        return None
    return [(e, CONTEXT_ID.findall(e["consumer"]) if isinstance(e, dict)
             and isinstance(e.get("consumer"), str) else []) for e in providers]


def _validate_dependency_record(state: State, problems: list[str]) -> None:
    """``docs/dependencies.json`` is a JSON object with a ``providers``
    list, neither it nor its directory is a symbolic link, and every provider entry names in its ``consumer`` at least one
    context, each of which exists: only the nodes an entry names are bound
    by it (lead decision of 2026-12-27)."""
    path = state.root / DEPENDENCY_RECORD
    if any(p.is_symlink() for p in (path, path.parent)):
        # Checked before anything follows the route, so no link (dangling
        # or into raw output) makes the answer depend on its target.
        problems.append(f"{DEPENDENCY_RECORD}: is or lies behind a symbolic link")
        return
    if not path.is_file():
        return
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (UnicodeDecodeError, ValueError):
        data = None
    entries = declared_providers(data) if isinstance(data, dict) and "providers" in data \
        else None
    if entries is None:
        problems.append(f"{DEPENDENCY_RECORD}: not a JSON object with a list of providers")
        return
    for index, (entry, ids) in enumerate(entries):
        name = entry.get("name") if isinstance(entry, dict) else None
        where = f"{DEPENDENCY_RECORD}: provider {name or index}"
        if not ids:
            problems.append(f"{where} names no context (CTX-...) in its consumer")
        for ctx_id in ids:
            if ctx_id not in state.contexts:
                problems.append(f"{where} names {ctx_id}, which is not a context")


_ALLOW_RULE = re.compile(r"^Bash\((?:python3 )?(tools/[^ )]*)")
_DECISION_FILE = re.compile(r"^\d{4}-[a-z0-9-]+\.md$")
_DECISION_LINK = re.compile(r"\]\((\d{4}-[a-z0-9-]+\.md)\)")


def _validate_repository_files(state: State, problems: list[str]) -> None:
    """Stale files (lead decision of 2026-12-23, P12): every allow rule of
    ``.claude/settings.json`` that names a script under ``tools/`` names one
    that exists (a pattern matches at least one), and the decision index
    ``docs/decisions/README.md`` links exactly the decision records present."""
    if _is_checkout_root(state.root.resolve()) and git_tracks(state.root, RAW_OUTPUT):
        problems.append(f"{RAW_OUTPUT}: Git tracks raw output; it never enters the "
                        "repository (lead decision of 2026-12-24, third)")
    settings = state.root / ".claude" / "settings.json"
    if settings.is_file():
        try:
            rules = (json.loads(settings.read_text(encoding="utf-8")).get("permissions")
                     or {}).get("allow") or []
        except (ValueError, AttributeError):
            rules = None
            problems.append(".claude/settings.json: not a JSON settings object")
        for rule in rules or []:
            match = _ALLOW_RULE.match(str(rule))
            if match and not list(state.root.glob(match.group(1))):
                problems.append(f".claude/settings.json: allow rule {rule} names no file")
    index = state.root / "docs" / "decisions" / "README.md"
    if index.is_file():
        linked = set(_DECISION_LINK.findall(index.read_text(encoding="utf-8")))
        present = {p.name for p in index.parent.iterdir() if _DECISION_FILE.match(p.name)}
        for name in sorted(linked - present):
            problems.append(f"docs/decisions/README.md: links {name}, which does not exist")
        for name in sorted(present - linked):
            problems.append(f"docs/decisions/README.md: does not list the record {name}")


def _raw_entry_problems(source: dict[str, Any]) -> list[str]:
    """Form of a raw-output source entry: its size and its excerpt."""
    problems = []
    size = source.get("size")
    if not isinstance(size, int) or isinstance(size, bool) or size < 0:
        problems.append(f"raw output {source.get('path')} needs its size in bytes")
    excerpt = source.get("excerpt")
    if not isinstance(excerpt, str) or len(excerpt.split("\n")) > EXCERPT_LINES or any(
            len(line) > EXCERPT_WIDTH for line in excerpt.split("\n")):
        problems.append(f"raw output {source.get('path')} needs an excerpt of at most "
                        f"{EXCERPT_LINES} lines of {EXCERPT_WIDTH} characters")
    return problems


def unpinned_result_files(state: State) -> list[str]:
    """Files under research/evidence/files that no evidence record pins.
    Results never re-hash result files (they are bookkeeping), so a gate or
    a glue refuses while any is unpinned; a run's output is unpinned only
    until it is recorded."""
    files = state.root / "research" / "evidence" / "files"
    if not files.is_dir():
        return []
    pinned = {str(x.get("path")) for e in state.evidence.values()
              for x in e.get("sources", []) or []}
    return [rel for rel in sorted(p.relative_to(state.root).as_posix() for p in _walk(files))
            if rel not in pinned]


def _validate_project(state: State, problems: list[str]) -> None:
    project = state.project
    for key in ("id", "title", "start", "end", "gates"):
        if key not in project:
            problems.append(f"project.yaml: missing {key}")
    start = _date(project.get("start"), "project.yaml start", problems)
    end = _date(project.get("end"), "project.yaml end", problems)
    previous = start
    for gate in project.get("gates", []):
        where = f"project.yaml gate {gate.get('id')}"
        day = _date(gate.get("date"), where, problems)
        if day and previous and day < previous:
            problems.append(f"{where}: dates must not decrease")
        if day and end and day > end:
            problems.append(f"{where}: after the project end")
        previous = day or previous
        if gate.get("cover") not in state.covers:
            problems.append(f"{where}: unknown cover {gate.get('cover')}")
        elif state.covers[gate["cover"]].get("gate") != gate.get("id"):
            problems.append(f"{where}: cover {gate['cover']} belongs to gate "
                            f"{state.covers[gate['cover']].get('gate')}")


def _module_closure(state: State, module_id: str) -> set[str]:
    seen: set[str] = set()
    stack = list(state.modules[module_id].depends_on)
    while stack:
        dep = stack.pop()
        if dep in seen or dep not in state.modules:
            continue
        seen.add(dep)
        stack.extend(state.modules[dep].depends_on)
    return seen


def _validate_modules(state: State, problems: list[str]) -> None:
    for module in state.modules.values():
        if module.layer not in LAYERS:
            problems.append(f"modules.csv {module.id}: unknown layer {module.layer}")
            continue
        if module.tier not in TIERS:
            problems.append(f"modules.csv {module.id}: tier must be one of {TIERS}")
        layer, _, name = module.id.partition(".")
        if layer != module.layer or not name:
            problems.append(f"modules.csv {module.id}: id and layer disagree")
        if not module.responsibility.strip():
            problems.append(f"modules.csv {module.id}: responsibility is empty")
        for dep in module.depends_on:
            target = state.modules.get(dep)
            if target is None:
                problems.append(f"modules.csv {module.id}: unknown dependency {dep}")
            elif target.layer in LAYERS and LAYERS.index(target.layer) > LAYERS.index(module.layer):
                problems.append(f"modules.csv {module.id}: upward dependency on {dep}")
            elif (dep == "foundation.records" and module.layer == "foundation"):
                problems.append(f"modules.csv {module.id}: foundation must not use records")
    _, cyclic = topological_order({m.id: m.depends_on for m in state.modules.values()})
    if cyclic:
        problems.append(f"modules.csv: dependency cycle among {', '.join(cyclic)}")
    else:
        for left, right in INDEPENDENT_MODULES:
            if left in state.modules and right in state.modules:
                if right in _module_closure(state, left) or left in _module_closure(state, right):
                    problems.append(f"modules.csv: {left} and {right} must be independent")
    covered = {m for c in state.contexts.values() for m in c.get("modules", []) or []}
    for module_id in sorted(set(state.modules) - covered):
        if state.modules[module_id].tier == "baseline":
            problems.append(f"modules.csv {module_id}: no context builds this module")
    readme = state.root / "docs" / "architecture" / "README.md"
    if not readme.is_file():
        if state.modules:
            problems.append("docs/architecture/README.md is missing")
        return
    page = readme.read_text(encoding="utf-8")
    lines = page.splitlines()
    rows: dict[str, int] = {}
    for line in lines:
        match = re.match(r"^\| `([a-z_]+\.[a-z_]+)` \|", line)
        if match:
            rows[match.group(1)] = rows.get(match.group(1), 0) + 1
    for module_id, count in sorted(rows.items()):
        if count > 1:
            problems.append(f"docs/architecture/README.md: {count} table rows for {module_id}")
        if module_id not in state.modules:
            problems.append(f"docs/architecture/README.md: module {module_id} "
                            "is not in modules.csv")
    expected = ["<!-- BEGIN MODULE TABLES (kept equal to modules.csv) -->"]
    for layer in LAYERS:
        modules = [m for m in state.modules.values() if m.layer == layer]
        expected.extend([f"### {layer.capitalize()} ({len(modules)})", "",
                         "| Module | Tier | Depends on | Responsibility |", "|---|---|---|---|"])
        for module in modules:
            deps = ", ".join(f"`{d}`" for d in module.depends_on) or "none"
            row = f"| `{module.id}` | {module.tier} | {deps} | {module.responsibility} |"
            expected.append(row)
            if row not in lines:
                problems.append(f"docs/architecture/README.md: table row of {module.id} "
                                "differs from modules.csv")
        expected.append("")
    expected[-1] = "<!-- END MODULE TABLES -->"
    if (lines.count(expected[0]) != 1 or lines.count(expected[-1]) != 1
            or lines[lines.index(expected[0]):lines.index(expected[-1]) + 1] != expected):
        problems.append("docs/architecture/README.md: module tables differ from modules.csv")


def _reference_section(path: Path, anchor: str) -> str | None:
    """The section ``anchor`` of the Markdown file ``path``, read as the brief
    reads it, or ``None`` when the path is not a regular file or has no such
    section."""
    if not path.is_file() or path.is_symlink():
        return None
    from .ops import _section  # ops imports this module
    return _section(path, anchor)


def _validate_contexts(state: State, problems: list[str]) -> None:
    gates = state.gates()
    for ctx_id, ctx in state.contexts.items():
        where = f"context {ctx_id}"
        for key in ("title", "status", "gate", "days", "question", "outputs",
                    "acceptance"):
            if key not in ctx:
                problems.append(f"{where}: missing {key}")
        status = ctx.get("status")
        if status not in CONTEXT_STATUSES:
            problems.append(f"{where}: status must be one of {CONTEXT_STATUSES}")
        if ctx.get("gate") not in gates:
            problems.append(f"{where}: unknown gate {ctx.get('gate')}")
        days = ctx.get("days")
        if not isinstance(days, (int, float)) or not 0 < days <= 5:
            problems.append(f"{where}: days must be in (0, 5]")
        inputs = ctx.get("inputs", [])
        if not isinstance(inputs, list) or not all(isinstance(d, str) for d in inputs):
            problems.append(f"{where}: inputs must be a list of context IDs")
            inputs = []
        for dep in inputs:
            if dep not in state.contexts:
                problems.append(f"{where}: unknown input context {dep}")
            elif _gate_index(state, state.contexts[dep]) > _gate_index(state, ctx):
                problems.append(f"{where}: input {dep} belongs to a later gate")
        for module in ctx.get("modules", []) or []:
            if module not in state.modules:
                problems.append(f"{where}: unknown module {module}")
        for rel in ((ctx.get("outputs") or {}).get("paths", []) or []) + list(
                ctx.get("migration", []) or []):
            if _bad_path(rel):
                problems.append(f"{where}: path {rel!r} must be repository-relative "
                                "and in normal form")
        for rel in (ctx.get("outputs") or {}).get("paths", []) or []:
            if is_shared(state, rel):
                problems.append(f"{where}: output {rel} overlaps a shared path")
            if isinstance(rel, str) and raw_in_repository(state.root, rel):
                problems.append(f"{where}: output {rel} lies in the raw output "
                                f"({RAW_OUTPUT}), which may be deleted at any time")
        if not isinstance(ctx.get("migration", []) or [], list):
            problems.append(f"{where}: migration must be a list of paths")
        problems.extend(f"{where}: {p}" for p in exports_problems(ctx))
        acceptance = ctx.get("acceptance") or []
        ids = [a.get("id") for a in acceptance if isinstance(a, dict) and a.get("text")]
        if len(ids) != len(acceptance) or not all(ids):
            problems.append(f"{where}: every acceptance item needs an id and text")
        if len(set(ids)) != len(ids):
            problems.append(f"{where}: duplicate acceptance ids")
        if status == "blocked" and not ctx.get("blocked_reason"):
            problems.append(f"{where}: blocked needs blocked_reason")
        if status in ("active", "review", "glued") and not ctx.get("implementer"):
            problems.append(f"{where}: {status} needs an implementer")
        if status == "glued":
            problems.extend(f"{where}: {p}" for p in manifest_problems(state, ctx_id))
        refs_bad = reference_problems(state.root, ctx)
        problems.extend(f"{where}: {p}" for p in refs_bad)
        problems.extend(f"{where}: {p}" for p in export_problems(state.root, ctx))
        for ref in ctx.get("references", []) if not refs_bad else []:
            rel, _, anchor = str(ref).partition("#")
            if not (state.root / rel).exists():
                problems.append(f"{where}: missing reference {ref}")
            elif anchor and _reference_section(state.root / rel, anchor) is None:
                # The brief and every claim specification read this section:
                # a node whose section is missing could not be briefed.
                problems.append(f"{where}: missing reference section {ref}")
    _, cyclic = topological_order(
        {k: context_inputs(v) for k, v in state.contexts.items()})
    if cyclic:
        problems.append(f"contexts: input cycle among {', '.join(cyclic)}")
        return
    after = dependents(state)
    owners = sorted((p, c) for c, ctx in state.contexts.items()
                    for p in (ctx.get("outputs") or {}).get("paths", []) or [])
    for i, (p1, c1) in enumerate(owners):
        for p2, c2 in owners[i + 1:]:
            if c1 == c2 or not (is_under(p1, p2) or is_under(p2, p1)):
                continue
            if c2 not in after[c1] and c1 not in after[c2]:
                problems.append(f"contexts {c1} and {c2}: outputs {p1} and {p2} overlap "
                                "but neither node is an input of the other")
                continue
            early, late, p_early, p_late = (c1, c2, p1, p2) if c2 in after[c1] \
                else (c2, c1, p2, p1)
            if is_under(p_early, p_late):
                problems.append(f"context {late}: output {p_late} contains output {p_early} "
                                f"of the earlier node {early}; extend it in a subdirectory")


def exports_problems(ctx: dict[str, Any]) -> list[str]:
    """Problems with a context's ``exports``: when given, a non-empty list
    of its own output paths (or paths inside them), each optionally with a
    ``#section`` slug naming one Markdown section of a file."""
    if "exports" not in ctx:
        return []
    declared = ctx["exports"]
    if not isinstance(declared, list) or not declared or not all(
            isinstance(e, str) for e in declared):
        return ["exports must be a non-empty list of output paths or path#section entries"]
    outputs = [p for p in (ctx.get("outputs") or {}).get("paths", []) or []
               if isinstance(p, str)]
    problems = []
    for entry in declared:
        rel, _, anchor = entry.partition("#")
        if _bad_path(rel) or ("#" in entry and not re.fullmatch(r"[\w-]+", anchor)):
            problems.append(f"export {entry!r} must be a path in normal form, optionally "
                            "with a #section slug")
        elif not any(is_under(rel, out) for out in outputs):
            problems.append(f"export {entry} is not inside an output of the node")
    if len(set(declared)) != len(declared):
        problems.append("exports are listed twice")
    return problems


def _gate_index(state: State, ctx: dict[str, Any]) -> int:
    order = list(state.gates())
    return order.index(ctx["gate"]) if ctx.get("gate") in order else -1


def _retired_failure_problems(state: State, claim_id: str, claim: dict[str, Any]) -> list[str]:
    """``retired_failures`` names, for a failing result whose command the node
    replaced, a passing successor of the same type about the same claim and
    the reason, each failure once."""
    entries = claim.get("retired_failures")
    if entries is None:
        return []
    if not isinstance(entries, list) or not entries:
        return ["retired_failures must be a non-empty list"]
    problems, seen = [], set()
    for entry in entries:
        if not (isinstance(entry, dict) and set(entry) == {"failure", "successor", "reason"}
                and all(isinstance(entry[k], str) and entry[k].strip() for k in entry)):
            problems.append("each retired failure needs exactly failure, successor and reason")
            continue
        fail, succ = state.evidence.get(entry["failure"]), state.evidence.get(entry["successor"])
        if entry["failure"] in seen:
            problems.append(f"retired failure {entry['failure']} is named twice")
        seen.add(entry["failure"])
        if fail is None or fail.get("verdict") != "fail" or fail.get("type") == "review" \
                or claim_id not in (fail.get("supports") or []):
            problems.append(f"retired failure {entry['failure']} is not a failing result "
                            "about this claim")
        if succ is None or succ.get("verdict") != "pass" or claim_id not in (
                succ.get("supports") or []) or (fail and succ.get("type") != fail.get("type")):
            problems.append(f"successor {entry['successor']} is not a passing result of the "
                            "same type about this claim")
    return problems


def _validate_claims_and_evidence(state: State, problems: list[str]) -> None:
    for claim_id, claim in state.claims.items():
        where = f"claim {claim_id}"
        ctx = state.contexts.get(claim.get("context"))
        if ctx is None:
            problems.append(f"{where}: unknown context {claim.get('context')}")
        else:
            accepted = {a.get("id") for a in ctx.get("acceptance") or []}
            if claim.get("acceptance") not in accepted:
                problems.append(f"{where}: unknown acceptance {claim.get('acceptance')}")
        if claim.get("status") not in CLAIM_STATUSES:
            problems.append(f"{where}: status must be one of {CLAIM_STATUSES}")
        if not claim.get("statement"):
            problems.append(f"{where}: missing statement")
        for evd in claim.get("evidence", []) or []:
            if evd not in state.evidence:
                problems.append(f"{where}: unknown evidence {evd}")
            elif claim_id not in (state.evidence[evd].get("supports") or []):
                problems.append(f"{where}: evidence {evd} does not support this claim")
        problems += [f"{where}: {p}" for p in _retired_failure_problems(state, claim_id, claim)]
        hashes = claim.get("input_hashes")
        if hashes is not None and not (isinstance(hashes, dict) and all(
                isinstance(k, str) and isinstance(v, str) and SHA256.fullmatch(v)
                for k, v in hashes.items())):
            problems.append(f"{where}: input_hashes must map paths to SHA-256 digests")
        problems += [f"{where}: {p}" for p in claim_input_problems(state.root, claim)]
        problems += [f"{where}: {p}" for p in seal_key_problems(state.root, hashes)]
        for dep in claim.get("depends_on", []) or []:
            if dep not in state.claims:
                problems.append(f"{where}: unknown dependency {dep}")
                continue
            own, other = claim.get("context"), state.claims[dep].get("context")
            if own == other:
                problems.append(f"{where}: dependency {dep} is a claim of the same node; "
                                "claims of one node are verified together")
            elif own in state.contexts and \
                    own not in dependents(state).get(other, set()):
                problems.append(f"{where}: dependency {dep} belongs to {other}, which is not "
                                f"an input of {own}")
        if claim.get("status") == "verified":
            if not claim.get("inputs"):
                problems.append(f"{where}: verified without declared inputs")
            if not claim.get("input_hashes"):
                problems.append(f"{where}: verified but not sealed (claim seal)")
            if not any(state.evidence.get(e, {}).get("verdict") == "pass"
                       and state.evidence.get(e, {}).get("type") != "review"
                       for e in claim.get("evidence", []) or []):
                problems.append(f"{where}: verified without passing non-review evidence")
    _, cyclic = topological_order(
        {k: list(v.get("depends_on", []) or []) for k, v in state.claims.items()})
    if cyclic:
        problems.append(f"claims: dependency cycle among {', '.join(cyclic)}")
    migrated, inventory_problems = raw_migration(state.root)
    problems.extend(inventory_problems)
    for evd_id, evd in state.evidence.items():
        where = f"evidence {evd_id}"
        if evd.get("type") not in EVIDENCE_TYPES:
            problems.append(f"{where}: type must be one of {EVIDENCE_TYPES}")
        if evd.get("verdict") not in VERDICTS:
            problems.append(f"{where}: verdict must be pass or fail")
        for key in ("by", "commit", "command"):
            if not evd.get(key):
                problems.append(f"{where}: missing {key}")
        if not evd.get("sources"):
            problems.append(f"{where}: needs at least one source file")
        if not evd.get("supports") and not evd.get("gate"):
            problems.append(f"{where}: evidence must support at least one claim")
        for source in evd.get("sources", []) or []:  # results and review reports
            rel = str(source.get("path", ""))
            if raw_source(evd):
                if is_under(rel, EVIDENCE_FILES):
                    if (rel, source.get("sha256")) not in migrated.get(evd_id, set()):
                        problems.append(f"{where}: result {rel} under {EVIDENCE_FILES} is not "
                                        f"a raw output the migration inventory "
                                        f"({RAW_MIGRATION}) lists for this record")
                elif is_under(rel, RAW_OUTPUT) and rel != RAW_OUTPUT and not _bad_path(rel):
                    problems += [f"{where}: {p}" for p in _raw_entry_problems(source)]
                else:
                    problems.append(f"{where}: result {source.get('path')} must lie under "
                                    f"{RAW_OUTPUT}/")
            elif evd.get("gate"):
                problems.append(f"{where}: a {evd.get('type')} is not a whole-tree run")
            elif not is_under(rel, EVIDENCE_FILES):
                problems.append(f"{where}: {evd.get('type')} report {source.get('path')} must "
                                f"lie under {EVIDENCE_FILES}")
            if not (isinstance(source.get("sha256"), str) and SHA256.fullmatch(source["sha256"])):
                problems.append(f"{where}: source {source.get('path')} needs its SHA-256")
        tested = evd.get("tested_inputs")
        if evd.get("gate") and not all(
                is_under(str(x.get("path", "")), f"{EVIDENCE_FILES}/gates")
                or (is_under(str(x.get("path", "")), f"{RAW_OUTPUT}/gates")
                    and str(x.get("path", "")) != f"{RAW_OUTPUT}/gates")
                for x in evd.get("sources", []) or []):
            problems.append(f"{where}: a gate result's output lies under {RAW_OUTPUT}/gates "
                            f"(or {EVIDENCE_FILES}/gates for a record made before 2026-12-24)")
        if evd.get("gate") and not (isinstance(evd.get("tree_digest"), str)
                                    and SHA256.fullmatch(evd["tree_digest"])):
            problems.append(f"{where}: a gate result needs its tree_digest")
        if evd.get("verdict") == "pass" and not tested and not evd.get("gate"):
            problems.append(f"{where}: a passing {evd.get('type')} needs tested_inputs")
        # tested_plain: unfiltered hashes that records made up to 2026-12-11
        # carry; still checked for form, no longer read.
        for field_name in ("tested_inputs", "tested_plain"):
            value = evd.get(field_name)
            if value is not None and not (isinstance(value, dict) and all(
                    isinstance(v, str) and SHA256.fullmatch(v) for v in value.values())):
                problems.append(f"{where}: {field_name} must map paths to SHA-256 digests")
        if evd.get("type") == "review" and evd.get("sources"):
            verdict = review_verdict(state, evd)
            expected = {"pass": "accept", "fail": "return"}.get(evd.get("verdict"))
            if verdict is None:
                problems.append(f"{where}: the report must end with one VERDICT line")
            elif verdict != expected:
                problems.append(f"{where}: verdict {evd.get('verdict')} but the report says "
                                f"{verdict}")
        supports = evd.get("supports", []) or []
        for claim in supports:
            if claim not in state.claims:
                problems.append(f"{where}: supports unknown claim {claim}")
        if len({state.claims[c].get("context") for c in supports if c in state.claims}) > 1:
            problems.append(f"{where}: supports claims of more than one context")
        if evd.get("verdict") == "pass":
            specs = evd.get("claim_specs") or {}
            for claim in supports:
                if claim not in specs:
                    problems.append(f"{where}: no recorded specification of {claim}")
        for field_name in ("tested_inputs", "tested_plain"):
            paths = evd.get(field_name)
            for rel in paths if isinstance(paths, dict) else ():
                if _bad_path(rel):
                    problems.append(f"{where}: {field_name} path {rel!r} is not in normal form")
        for source in evd.get("sources", []) or []:
            problem = source_problem(state.root, evd, source)
            if problem:
                problems.append(f"{where}: {problem}")


    review_digests = {s.get("sha256") for e in state.evidence.values()
                      if e.get("type") == "review" for s in e.get("sources", []) or []}
    seen_reports: dict[str, str] = {}
    for evd_id, evd in sorted(state.evidence.items(),
                              key=lambda kv: (str(kv[1].get("recorded_at", "")), kv[0])):
        for source in evd.get("sources", []) or []:
            if _bad_path(source.get("path")):
                problems.append(f"evidence {evd_id}: source path {source.get('path')!r} "
                                "is not in normal form")
            if evd.get("type") != "review" and source.get("sha256") in review_digests:
                problems.append(f"evidence {evd_id}: cites review report "
                                f"{source.get('path')} as a result")
            if evd.get("type") == "review":
                other = seen_reports.setdefault(source.get("sha256"), evd_id)
                if other != evd_id:
                    problems.append(f"evidence {evd_id}: the same report is already "
                                    f"recorded as {other}")


def operand_problems(root: Path, rel: str) -> list[str]:
    """Why an overlap operand may not be read (lead decision of 2026-12-24,
    third, narrowed as on 2026-12-22): it is not in normal form, it is or
    lies behind a symbolic link
    (a route cannot then hide entry into the raw output), or it lies in the
    raw output, which may be deleted at any time."""
    problems = []
    if _bad_path(rel):
        problems.append("is not a repository path in normal form")
    elif _linked(root, rel):
        problems.append("is or lies behind a symbolic link; name the file itself")
    if raw_in_repository(root, rel):
        problems.append(f"lies in the raw output ({RAW_OUTPUT}) and may be deleted at any time")
    return problems


def _operand_paths(node: Any) -> list[str]:
    """Every ``file`` or ``path`` operand of an overlap check, at any depth
    (``left.file``, ``right.file``, a top-level ``path``)."""
    found = []
    if isinstance(node, dict):
        for key, value in node.items():
            if key in ("file", "path") and isinstance(value, str):
                found.append(value)
            else:
                found.extend(_operand_paths(value))
    elif isinstance(node, list):
        for value in node:
            found.extend(_operand_paths(value))
    return found


def _validate_overlaps(state: State, problems: list[str]) -> None:
    for ovl_id, ovl in state.overlaps.items():
        where = f"overlap {ovl_id}"
        for side in ("left", "right"):
            if ovl.get(side) not in state.contexts:
                problems.append(f"{where}: unknown {side} context {ovl.get(side)}")
        checks = ovl.get("checks") or []
        if not checks:
            problems.append(f"{where}: needs at least one check")
        for check in checks:
            if check.get("type") not in CHECK_TYPES:
                problems.append(f"{where}: unknown check type {check.get('type')}")
            for rel in _operand_paths(check):
                problems.extend(f"{where}: check {check.get('id')} reads {rel}, which {p}"
                                for p in operand_problems(state.root, rel))
            if not check.get("id"):
                problems.append(f"{where}: every check needs an id")


def _validate_covers(state: State, problems: list[str]) -> None:
    members_by_gate: dict[str, set[str]] = {}
    for cov_id, cov in state.covers.items():
        where = f"cover {cov_id}"
        gate = cov.get("gate")
        if gate not in state.gates():
            problems.append(f"{where}: unknown gate {gate}")
        elif state.gates()[gate].get("cover") != cov_id:
            problems.append(f"{where}: gate {gate} uses cover {state.gates()[gate].get('cover')}")
        requirements = cov.get("requirements") or {}
        if not requirements:
            problems.append(f"{where}: no requirements")
        members: set[str] = set()
        for key, ctx_ids in requirements.items():
            if not ctx_ids:
                problems.append(f"{where}: requirement {key} has no context")
            for ctx_id in ctx_ids or []:
                if ctx_id not in state.contexts:
                    problems.append(f"{where}: unknown context {ctx_id}")
                members.add(ctx_id)
        for ovl in cov.get("required_overlaps", []) or []:
            if ovl not in state.overlaps:
                problems.append(f"{where}: unknown overlap {ovl}")
        members_by_gate.setdefault(gate, set()).update(members)
    for ctx_id, ctx in state.contexts.items():
        if ctx_id not in members_by_gate.get(ctx.get("gate"), set()):
            problems.append(
                f"context {ctx_id}: not in the cover of gate {ctx.get('gate')}")
