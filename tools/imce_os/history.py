# SPDX-License-Identifier: Apache-2.0
"""Earlier versions of repository files, read from Git.

Records made before the repair of 23 December 2026 bind digests whose
formula has since changed (a context's hash with its scheduling fields, a
glue manifest's hash). The compatibility rules find the exact earlier
content behind such a digest in the history of HEAD and compare what
matters now. Nothing here is permissive: a digest that no version in the
history explains does not count.

Every answer depends only on the checked-out tree and on history reachable
from HEAD (lead decision of 23 December 2026, history repair): a commit
outside that history (a squash-merged and deleted branch) is answered by no
object, even where this clone still holds it. The few file digests the
compatibility rules need at such commits are kept in the tracked ledger
``research/history/unreachable-digests.json``, written by ``record`` from
the objects while they exist and recomputed by ``check``.
"""

from __future__ import annotations

import hashlib
import json
import re
import subprocess
from pathlib import Path
from typing import Any

from . import model

LEDGER = "research/history/unreachable-digests.json"
LEDGER_ABOUT = ("SHA-256 digests (an executable file folded as in hash_path) of files at "
                "commits outside the history of HEAD, which the compatibility rules for "
                "records made before 2026-12-23 read. Each entry carries the raw commit "
                "object, whose Git object ID is the entry's commit, so every clone can "
                "check that it names a commit. Written by `tools/imce-os history record` "
                "from the Git objects; `tools/imce-os history check` recomputes every "
                "entry from them. A missing entry means unknown.")
_OBJECT_ID = re.compile(r"[0-9a-f]{40}")  # used with fullmatch only
_DIGEST = re.compile(r"[0-9a-f]{64}")

_CACHE: dict[tuple[str, str, str, bool], list[tuple[str, bytes]]] = {}
_REACHABLE: dict[tuple[str, str, str], bool] = {}
_COMMIT_OBJECT: dict[tuple[str, str], bool] = {}
# While ``record`` runs: the digests read from objects outside the history
# of HEAD, keyed by (commit, path). None otherwise.
RECORDING: dict[tuple[str, str], str] | None = None
UNRECOVERABLE: set[tuple[str, str]] = set()  # asked while recording, no regular file here


def commit_object(root: Path, oid: Any) -> bool:
    """Whether ``oid`` is the full ID of an object of type commit that this
    clone holds (a tag object that Git would peel to a commit is not)."""
    if not isinstance(oid, str) or not _OBJECT_ID.fullmatch(oid):
        return False
    key = (str(root.resolve()), oid)
    if key not in _COMMIT_OBJECT:  # an object's type never changes
        done = subprocess.run(["git", "-C", key[0], "cat-file", "-t", oid],
                              capture_output=True, text=True)
        if done.returncode != 0:
            return False  # not here (yet): not cached
        _COMMIT_OBJECT[key] = done.stdout.strip() == "commit"
    return _COMMIT_OBJECT[key]


def reachable(root: Path, commit: Any) -> bool:
    """Whether ``commit`` is the full object ID of a commit object in the
    history of HEAD (HEAD included). Anything else, a name, an abbreviation
    or the ID of a tag object included, is not: names and the set of loose
    objects differ between clones."""
    base = root.resolve()
    if not isinstance(commit, str) or not _OBJECT_ID.fullmatch(commit) or \
            not model._is_checkout_root(base):
        return False
    try:
        head = model._git(base, "rev-parse", "HEAD").decode().strip()
    except (OSError, subprocess.CalledProcessError):
        return False
    key = (str(base), head, commit)
    if key not in _REACHABLE:
        done = subprocess.run(["git", "-C", str(base), "merge-base", "--is-ancestor",
                               commit, head], capture_output=True)
        _REACHABLE[key] = done.returncode == 0 and commit_object(base, commit)
    return _REACHABLE[key]


def versions(root: Path, rel: str, merges: bool = False) -> list[tuple[str, bytes]]:
    """Every committed version of ``rel`` in the history of HEAD, newest
    first, as (commit, bytes); empty outside a Git checkout. With
    ``merges`` a version that a merge commit introduced (a resolution
    present in no parent) is listed too."""
    base = root.resolve()
    if not model._is_checkout_root(base):
        return []
    try:
        head = model._git(base, "rev-parse", "HEAD").decode().strip()
    except (OSError, subprocess.CalledProcessError):
        return []
    key = (str(base), rel, head, merges)
    if key in _CACHE:
        return _CACHE[key]
    try:
        log = model._git(base, "log", "--no-renames", "--format=commit %H", "--raw",
                         *(["-m"] if merges else []), "--no-abbrev", "HEAD", "--",
                         rel).decode("utf-8", "surrogateescape")
    except (OSError, subprocess.CalledProcessError):
        return []
    found: list[tuple[str, str]] = []
    commit = ""
    for line in log.splitlines():
        if line.startswith("commit "):
            commit = line.split()[1]
        elif line.startswith(":"):
            meta = line.split("\t", 1)[0].split()
            blob = meta[3]
            if set(blob) != {"0"}:  # not a deletion
                found.append((commit, blob))
    blobs = _read_blobs(base, sorted({b for _, b in found}))
    _CACHE[key] = [(c, blobs[b]) for c, b in found if b in blobs]
    return _CACHE[key]


def file_at(root: Path, commit: str, rel: str) -> tuple[bytes, bool] | None:
    """The bytes of the regular file ``rel`` at ``commit`` and whether Git
    recorded it as executable, or None (missing, a link, a directory, or a
    commit outside the history of HEAD)."""
    if not reachable(root, commit):
        return None
    return _object_file(root, commit, rel)


def _object_file(root: Path, commit: str, rel: str) -> tuple[bytes, bool] | None:
    """``file_at`` from whatever objects this clone holds (``record`` and
    ``check`` only)."""
    base = root.resolve()
    if model._bad_path(rel) or not commit_object(base, commit):
        return None
    try:
        entry = model._git(base, "ls-tree", "-z", commit, "--", rel).decode("utf-8")
        mode = entry.split(" ", 1)[0] if entry else ""
        if mode not in ("100644", "100755"):
            return None
        return model._git(base, "cat-file", "blob", f"{commit}:{rel}"), mode == "100755"
    except (OSError, ValueError, subprocess.CalledProcessError):
        return None


def files_at(root: Path, commit: str, rels: list[str]) -> dict[str, bytes]:
    """The bytes of each of ``rels`` at ``commit`` that exists there (one
    Git call for all); empty for a commit outside the history of HEAD."""
    base = root.resolve()
    if not model._is_checkout_root(base) or not rels or not reachable(root, commit):
        return {}
    try:
        found = _read_blobs(base, [f"{commit}:{rel}" for rel in rels])
    except (OSError, subprocess.CalledProcessError):
        return {}
    return {key.split(":", 1)[1]: data for key, data in found.items()}


def _read_blobs(base: Path, blobs: list[str]) -> dict[str, bytes]:
    if not blobs:
        return {}
    done = subprocess.run(["git", "-C", str(base), "cat-file", "--batch"],
                          input=("\n".join(blobs) + "\n").encode(), capture_output=True,
                          check=True).stdout
    out: dict[str, bytes] = {}
    at = 0
    for blob in blobs:
        end = done.index(b"\n", at)
        header = done[at:end].split()
        at = end + 1
        if len(header) < 3 or header[1] == b"missing":
            continue
        size = int(header[2])
        out[blob] = done[at:at + size]
        at += size + 1
    return out


def _digest(found: tuple[bytes, bool]) -> str:
    data, executable = found
    digest = model.sha256_bytes(data)
    if executable:  # as ``hash_path`` hashes an executable file
        digest = model.sha256_bytes(f"{digest}\0executable".encode("utf-8"))
    return digest


def digest_at_objects(root: Path, commit: str, rel: str) -> str | None:
    """The digest of the regular file ``rel`` at the commit object
    ``commit`` from whatever objects this clone holds (``record`` only)."""
    found = _object_file(root, commit, model.norm_path(rel))
    return None if found is None else _digest(found)


def digest_at(root: Path, commit: Any, rel: str) -> str | None:
    """The digest of the regular file ``rel`` at ``commit``: from the Git
    objects for a commit in the history of HEAD, otherwise from the ledger.
    None when neither establishes it."""
    rel = model.norm_path(rel)
    if reachable(root, commit):
        found = _object_file(root, commit, rel)
        return None if found is None else _digest(found)
    if RECORDING is not None and isinstance(commit, str) and _OBJECT_ID.fullmatch(commit):
        found = _object_file(root, commit, rel)
        if found is not None:
            RECORDING[(commit, rel)] = _digest(found)
            return RECORDING[(commit, rel)]
        UNRECOVERABLE.add((commit, rel))
        return None
    return ledger(root).get((commit, rel)) if isinstance(commit, str) else None


_ABSENT = object()  # no ledger file (JSON null is a malformed ledger, not an absent one)


def _ledger_data(root: Path) -> Any:
    path = root / LEDGER
    if not path.exists() and not path.is_symlink():
        return _ABSENT
    if not path.is_file() or path.is_symlink():
        return {"malformed": "not a regular file"}
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError, UnicodeDecodeError):
        return {"malformed": True}


def commit_text(root: Path, commit: str) -> str | None:
    """The raw commit object of ``commit`` as text, or None (not a commit
    object here, or not UTF-8)."""
    if not commit_object(root, commit):
        return None
    try:
        return model._git(root.resolve(), "cat-file", "commit", commit).decode("utf-8")
    except (OSError, UnicodeDecodeError, subprocess.CalledProcessError):
        return None


def _commit_id(text: str) -> str | None:
    """The Git (SHA-1) object ID of a commit object with content ``text``;
    None when ``text`` cannot be encoded (an unpaired surrogate)."""
    try:
        raw = text.encode("utf-8")
    except UnicodeEncodeError:
        return None
    return hashlib.sha1(b"commit %d\0" % len(raw) + raw).hexdigest()


def _entry_problems(root: Path, entry: Any, i: int) -> list[str]:
    where = f"{LEDGER}: entry {i}"
    keys = {"commit", "commit_object", "path", "sha256"}
    if not isinstance(entry, dict) or set(entry) != keys:
        return [f"{where} must have exactly commit, commit_object, path and sha256"]
    commit, text = entry["commit"], entry["commit_object"]
    rel, digest = entry["path"], entry["sha256"]
    problems = []
    if not isinstance(commit, str) or not _OBJECT_ID.fullmatch(commit):
        problems.append(f"{where}: commit must be a full object ID")
    elif not isinstance(text, str) or _commit_id(text) != commit:
        problems.append(f"{where}: commit_object is not the commit object {commit}")
    elif reachable(root, commit):
        problems.append(f"{where}: {commit} is in the history of HEAD; Git answers for it, "
                        "remove the entry")
    if model._bad_path(rel):
        problems.append(f"{where}: path must be a normal repository path")
    if not isinstance(digest, str) or not _DIGEST.fullmatch(digest):
        problems.append(f"{where}: sha256 must be 64 lower-case hex digits")
    return problems


def ledger_entries(root: Path, valid_only: bool = False) -> dict[tuple[str, str], dict]:
    """The ledger's entries as {(commit, path): {sha256, commit_object}}:
    empty when the ledger is missing or has any problem, or with
    ``valid_only`` the entries without a problem of their own."""
    data = _ledger_data(root)
    if data is _ABSENT:
        return {}
    if not valid_only:
        if ledger_problems(root, data):
            return {}
        entries = data["entries"]
    else:
        entries = data.get("entries") if isinstance(data, dict) else None
        entries = entries if isinstance(entries, list) else []
        # A key listed more than once, by any entry, valid or not, is
        # ambiguous: none of its entries counts.
        seen: dict[tuple[str, str], int] = {}
        for e in entries:
            if isinstance(e, dict):
                key = (str(e.get("commit")), str(e.get("path")))
                seen[key] = seen.get(key, 0) + 1
        entries = [e for i, e in enumerate(entries) if not _entry_problems(root, e, i)
                   and seen[(e["commit"], e["path"])] == 1]
    return {(e["commit"], e["path"]): {"sha256": e["sha256"],
                                        "commit_object": e["commit_object"]}
            for e in entries}


def ledger(root: Path) -> dict[tuple[str, str], str]:
    """The ledger's digests as {(commit, path): digest}; empty when it is
    missing or malformed (``ledger_problems`` reports the latter)."""
    return {k: v["sha256"] for k, v in ledger_entries(root).items()}


def ledger_problems(root: Path, data: Any = ...) -> list[str]:
    """Format problems of the ledger (none when it is absent): an object with
    exactly ``about`` (the fixed text) and ``entries``, each entry exactly a
    full commit ID, the raw commit object whose ID it is (so a tag or any
    other object cannot be named), a normal repository path and a SHA-256,
    sorted by (commit, path) without repeats, and no commit in the history
    of HEAD (Git answers for those)."""
    if data is ...:
        data = _ledger_data(root)
    if data is _ABSENT:
        return []
    if not isinstance(data, dict) or set(data) != {"about", "entries"}:
        return [f"{LEDGER}: must be a JSON object with exactly 'about' and 'entries'"]
    problems = []
    if data["about"] != LEDGER_ABOUT:
        problems.append(f"{LEDGER}: 'about' must be the text the tool writes")
    entries = data["entries"]
    if not isinstance(entries, list):
        return problems + [f"{LEDGER}: 'entries' must be a list"]
    keys = []
    for i, entry in enumerate(entries):
        problems += _entry_problems(root, entry, i)
        if isinstance(entry, dict):
            keys.append((str(entry.get("commit")), str(entry.get("path"))))
    if keys != sorted(keys) or len(set(keys)) != len(keys):
        problems.append(f"{LEDGER}: entries must be sorted by commit and path, without repeats")
    return problems


def write_ledger(root: Path, entries: dict[tuple[str, str], dict]) -> None:
    data = {"about": LEDGER_ABOUT,
            "entries": [{"commit": c, "commit_object": e["commit_object"], "path": p,
                         "sha256": e["sha256"]} for (c, p), e in sorted(entries.items())]}
    path = root / LEDGER
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=1) + "\n", encoding="utf-8")
    model.invalidate()


def commit_present(root: Path, commit: str) -> bool:
    """Whether this clone holds the object ``commit`` (of any type)."""
    return subprocess.run(["git", "-C", str(root.resolve()), "cat-file", "-e", commit],
                          capture_output=True).returncode == 0


def check_ledger(root: Path) -> tuple[list[str], list[str]]:
    """Recomputes every ledger entry from the Git objects this clone holds:
    (entries whose digest differs or whose file is not a regular file there,
    entries whose commit object is missing here)."""
    wrong, missing = [], []
    for (commit, rel), digest in sorted(ledger(root).items()):
        if not commit_present(root, commit):
            missing.append(f"{commit} {rel}: commit object not in this clone")
            continue
        if not commit_object(root, commit):
            wrong.append(f"{commit} {rel}: not a commit object")
            continue
        found = _object_file(root, commit, rel)
        if found is None or _digest(found) != digest:
            wrong.append(f"{commit} {rel}: recorded {digest[:12]}, objects give "
                         f"{'no regular file' if found is None else _digest(found)[:12]}")
    return wrong, missing
