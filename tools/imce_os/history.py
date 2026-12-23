# SPDX-License-Identifier: Apache-2.0
"""Earlier versions of repository files, read from Git.

Records made before the repair of 23 December 2026 bind digests whose
formula has since changed (a context's hash with its scheduling fields, a
glue manifest's hash). The compatibility rules find the exact earlier
content behind such a digest in the history of HEAD and compare what
matters now. Nothing here is permissive: a digest that no version in the
history explains does not count.
"""

from __future__ import annotations

import subprocess
from pathlib import Path

from . import model

_CACHE: dict[tuple[str, str, str], list[tuple[str, bytes]]] = {}


def versions(root: Path, rel: str) -> list[tuple[str, bytes]]:
    """Every committed version of ``rel`` in the history of HEAD, newest
    first, as (commit, bytes); empty outside a Git checkout."""
    base = root.resolve()
    if not model._is_checkout_root(base):
        return []
    try:
        head = model._git(base, "rev-parse", "HEAD").decode().strip()
    except (OSError, subprocess.CalledProcessError):
        return []
    key = (str(base), rel, head)
    if key in _CACHE:
        return _CACHE[key]
    try:
        log = model._git(base, "log", "--no-renames", "--format=commit %H", "--raw",
                         "--no-abbrev", "HEAD", "--", rel).decode("utf-8", "surrogateescape")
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
    recorded it as executable, or None (missing, a link or a directory)."""
    base = root.resolve()
    try:
        entry = model._git(base, "ls-tree", "-z", commit, "--", rel).decode("utf-8")
        mode = entry.split(" ", 1)[0] if entry else ""
        if mode not in ("100644", "100755"):
            return None
        return model._git(base, "cat-file", "blob", f"{commit}:{rel}"), mode == "100755"
    except (OSError, subprocess.CalledProcessError):
        return None


def files_at(root: Path, commit: str, rels: list[str]) -> dict[str, bytes]:
    """The bytes of each of ``rels`` at ``commit`` that exists there (one
    Git call for all)."""
    base = root.resolve()
    if not model._is_checkout_root(base) or not rels:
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
