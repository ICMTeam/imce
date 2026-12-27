# SPDX-License-Identifier: Apache-2.0
"""Serial test queue (lead decision of 23 December 2026, addition to the
history repair: research/history/2026-12-23-lead-decision-history.md).

Sessions may write code in parallel; builds and tests run strictly one at a
time on this machine. A lane submits a request (a commit, the commands of
one configuration and the paths the run tests); one runner per machine,
guarded by a lock that does not depend on the repository, takes the
requests of every repository on the machine in submission order and runs
each at low CPU and I/O priority in its own clean worktree of that
repository at exactly that commit, keeping the build directories
(``build/``) and the dependency cache (``.imce/``) of that worktree between
requests. The commands of a request run as one shell expression, the one
recorded as the result's command (joined with `` && ``). Before them the
runner takes the same digest ``run begin`` takes (``ops.inputs_digest``)
and after them checks that the run left it unchanged.

Every process a request starts inherits an environment variable that marks
it (``marker()``). Before an attempt, and after its shell has exited, the
runner ends every process that carries the mark and waits until none is
left, so a request cut off with its runner (killed, or the machine
restarted) runs again from the start only once no process of the earlier
attempt runs, even one that closed its descriptors or started its own
session. A process that replaces its whole environment escapes the mark,
and so does one that makes its environment unreadable
(``prctl(PR_SET_DUMPABLE, 0)``): the runner cannot see either. Each
attempt writes a new output file, published as ``output.log`` only after
its processes have ended.

The lane that submitted records the result with ``evidence add --begin``
and that digest: the record is refused when the tested content, claim
specifications or prerequisites in the lane's tree differ from what the
runner ran. The verdict is the commands' own outcome (all exited 0).

Everything lives outside the tracked tree, in one directory per machine
(``/var/tmp/imce-queue``, kept across restarts)::

    runner.lock                 one runner per machine
    submit.lock
    requests/<id>.json          the request, written once
    results/<id>/running.json   a run started (cut off when no runner holds the lock)
    results/<id>/output.log     the finished attempt's output
    results/<id>/result.json    the finished result
    worktrees/<repository key>/
"""

from __future__ import annotations

import datetime as dt
import fcntl
import hashlib
import json
import os
import re
import shutil
import signal
import subprocess
import time
from pathlib import Path
from typing import Any

from . import model
from .model import StateError

_CONFIG = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$")
_ID = re.compile(r"^[0-9]{6}$")
KEPT = ("/build", "/.imce")  # persistent between requests in the runner's worktree


def _now() -> str:
    return dt.datetime.now(dt.timezone.utc).replace(microsecond=0).isoformat()


def _git(cwd: Path, *args: str) -> str:
    return subprocess.run(["git", "-C", str(cwd), *args], check=True,
                          capture_output=True, text=True).stdout.strip()


def queue_root() -> Path:
    """The machine's queue root, the same for every session, home directory
    and repository, and kept across restarts (``/var/tmp/imce-queue``).
    ``IMCE_QUEUE_ROOT`` replaces it only to isolate the queue's own tests
    from a runner on the machine; sessions never set it."""
    return Path(os.environ.get("IMCE_QUEUE_ROOT") or "/var/tmp/imce-queue").resolve()


def lock_dir() -> Path:
    return queue_root()


def runner_lock() -> Path:
    """The machine's runner lock."""
    return queue_root() / "runner.lock"


def marker() -> str:
    """The environment variable every process of a running request inherits
    (one name per lock directory)."""
    key = hashlib.sha256(str(lock_dir()).encode("utf-8")).hexdigest()[:12]
    return f"IMCE_QUEUE_RUN_{key}"


def _marked(name: str) -> list[int]:
    """Processes (other than this one) whose environment carries ``name``."""
    key, me, found = b"\0" + name.encode("utf-8") + b"=", os.getpid(), []
    for entry in os.scandir("/proc"):
        if not entry.name.isdigit() or int(entry.name) == me:
            continue
        try:
            data = Path("/proc", entry.name, "environ").read_bytes()
        except OSError:
            continue
        if key in b"\0" + data:
            found.append(int(entry.name))
    return found


def _end_marked(name: str, grace: float = 20.0) -> int:
    """Ends every process carrying ``name`` (TERM, then KILL after
    ``grace``) and returns once none is left; returns how many there were."""
    first = _marked(name)
    for pid in first:
        try:
            os.kill(pid, signal.SIGTERM)
        except (ProcessLookupError, PermissionError):
            pass
    end = time.monotonic() + grace
    while _marked(name) and time.monotonic() < end:
        time.sleep(0.1)
    while left := _marked(name):
        for pid in left:
            try:
                os.kill(pid, signal.SIGKILL)
            except (ProcessLookupError, PermissionError):
                pass
        time.sleep(0.1)
    return len(first)


def queue_dir(root: Path) -> Path:
    """The machine's queue: requests, results and worktrees of every
    repository and home directory. Never inside the checkout."""
    path = queue_root()
    top = root.resolve()
    if path == top or top in path.parents:
        raise StateError(f"the queue directory {path} lies inside the checkout {top}")
    return path


def _repository(root: Path) -> str:
    return str(Path(_git(root, "rev-parse", "--path-format=absolute",
                         "--git-common-dir")).resolve())


def _write_json(path: Path, data: Any) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(f".{path.name}.{os.getpid()}.tmp")
    tmp.write_text(json.dumps(data, indent=1, sort_keys=True) + "\n", encoding="utf-8")
    os.replace(tmp, path)


def _read_json(path: Path) -> Any:
    return json.loads(path.read_text(encoding="utf-8"))


def submit(root: Path, commands: list[str], tested: list[str], config: str,
           commit: str = "HEAD") -> str:
    """Queues one configuration's commands at ``commit``; returns the
    request ID (submission order)."""
    if not commands or any(not isinstance(c, str) or not c.strip() for c in commands):
        raise StateError("a request needs at least one non-empty --cmd")
    if not tested:
        raise StateError("a request needs the paths it tests (--tested)")
    for rel in tested:
        if model._bad_path(rel):
            raise StateError(f"--tested {rel!r}: give a repository path in normal form")
    if not _CONFIG.match(config or ""):
        raise StateError(f"--config {config!r}: letters, digits, '.', '_' or '-'")
    try:
        full = _git(root, "rev-parse", "--verify", "--end-of-options", f"{commit}^{{commit}}")
    except subprocess.CalledProcessError:
        raise StateError(f"--commit {commit!r} is not a commit") from None
    qdir = queue_dir(root)
    (qdir / "requests").mkdir(parents=True, exist_ok=True)
    with open(qdir / "submit.lock", "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        ids = [int(p.stem) for p in (qdir / "requests").glob("*.json") if _ID.match(p.stem)]
        req_id = f"{max(ids, default=0) + 1:06d}"
        _write_json(qdir / "requests" / f"{req_id}.json", {
            "id": req_id, "commit": full, "config": config, "commands": list(commands),
            "tested": sorted(set(tested)), "submitted_at": _now(),
            "repository": _repository(root), "submitted_from": str(root.resolve())})
    return req_id


def _requests(qdir: Path) -> list[dict[str, Any]]:
    folder = qdir / "requests"
    if not folder.is_dir():
        return []
    return [_read_json(p) for p in sorted(folder.glob("*.json")) if _ID.match(p.stem)]


def _runner_active() -> bool:
    path = runner_lock()
    if not path.exists():
        return False
    with open(path, "a") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            return True
        fcntl.flock(lock, fcntl.LOCK_UN)
        return False


def status(root: Path) -> list[dict[str, Any]]:
    """Every request with its state: pending, running, interrupted (cut off;
    the next runner runs it again from the start) or done."""
    qdir = queue_dir(root)
    active = _runner_active()
    rows = []
    for req in _requests(qdir):
        res = qdir / "results" / req["id"]
        row = {k: req[k] for k in ("id", "commit", "config", "submitted_at")}
        if (res / "result.json").is_file():
            result = _read_json(res / "result.json")
            row.update(state="done", verdict=result["verdict"],
                       exit_status=result["exit_status"])
        elif (res / "running.json").is_file():
            row["state"] = "running" if active else "interrupted"
        else:
            row["state"] = "pending"
        rows.append(row)
    return rows


def wait(root: Path, req_id: str, timeout: float | None = None,
         poll: float = 5.0) -> dict[str, Any]:
    """Blocks until the request has a result and returns it."""
    qdir = queue_dir(root)
    if not (qdir / "requests" / f"{req_id}.json").is_file():
        raise StateError(f"no queued request {req_id}")
    path = qdir / "results" / req_id / "result.json"
    start = time.monotonic()
    while not path.is_file():
        if timeout is not None and time.monotonic() - start >= timeout:
            raise TimeoutError(f"request {req_id} has no result after {timeout:g} s")
        time.sleep(poll)
    return _read_json(path)


def raw_destination(root: Path, save: str, option: str = "--save") -> Path:
    """Checks that ``save`` is a new file under .imce-evidence/ (untracked
    and ignored by Git, no linked or non-directory component), creates its
    directory and returns its path; the caller opens it exclusively."""
    if model._bad_path(save) or not save.startswith(model.RAW_OUTPUT + "/"):
        raise StateError(f"{option}: a new path under {model.RAW_OUTPUT}/ (raw output is not "
                         "kept in the repository)")
    target = root / save
    if target.exists() or target.is_symlink():
        raise StateError(f"{save} exists; result files are never overwritten")
    parts = save.split("/")
    for n in range(1, len(parts)):  # no linked or non-directory component
        part = root.joinpath(*parts[:n])
        if part.is_symlink() or (part.exists() and not part.is_dir()):
            raise StateError(f"{option}: {'/'.join(parts[:n])} is a link or not a directory; "
                             f"save under a plain {model.RAW_OUTPUT}/ directory")
    if model._is_checkout_root(root.resolve()):
        ignored = subprocess.run(["git", "-C", str(root), "check-ignore", "-q", "--no-index",
                                  "--", save], capture_output=True).returncode == 0
        if not ignored or model.git_tracks(root, save):
            raise StateError(f"{option}: {save} must be ignored and untracked by Git (add "
                             f"/{model.RAW_OUTPUT}/ to .gitignore)")
    target.parent.mkdir(parents=True, exist_ok=True)
    if target.parent.resolve() != (root.resolve() / "/".join(parts[:-1])):
        raise StateError(f"{option}: {save} leaves {model.RAW_OUTPUT}/")
    return target


def result(root: Path, req_id: str, save: str) -> dict[str, Any]:
    """Copies a finished request's output into the lane's tree at ``save``
    (a new file under .imce-evidence/, untracked and ignored by Git: raw
    output stays out of the repository) and returns the result with
    the ``evidence add`` arguments that bind it. Refused for a run that
    changed its own inputs: it has no begin digest to give."""
    qdir = queue_dir(root)
    folder = qdir / "results" / req_id
    if not _ID.match(req_id) or not (folder / "result.json").is_file():
        raise StateError(f"request {req_id} has no result yet")
    res = _read_json(folder / "result.json")
    if not res.get("begin"):
        raise StateError(f"request {req_id}: {res.get('problem') or 'no begin digest'}; "
                         "nothing to record, submit it again")
    target = raw_destination(root, save)
    data = (folder / "output.log").read_bytes()
    if model.sha256_bytes(data) != res["output_sha256"]:
        raise StateError(f"request {req_id}: output.log differs from its result")
    with open(target, "xb") as out:  # exclusive: never over an existing file
        out.write(data)
    args = ["--type", "test", "--verdict", res["verdict"], "--cmd", res["command"],
            "--source", save]
    for rel in res["tested"]:
        args += ["--tested", rel]
    args += ["--config", res["config"], "--begin", res["begin"]]
    return {**res, "saved": save, "evidence_add_args": args}


def _toolchain() -> dict[str, str]:
    probes = {"cmake": ["cmake", "--version"], "c++": ["c++", "--version"],
              "nvcc": ["nvcc", "--version"],
              "gpu": ["nvidia-smi", "--query-gpu=name,driver_version", "--format=csv,noheader"],
              "kernel": ["uname", "-srm"]}
    found = {}
    for name, argv in probes.items():
        if shutil.which(argv[0]) is None:
            continue
        try:
            out = subprocess.run(argv, capture_output=True, text=True, timeout=30).stdout
        except (OSError, subprocess.SubprocessError):
            continue
        lines = [ln.strip() for ln in out.splitlines() if ln.strip()]
        if lines:
            found[name] = lines[-1] if name == "nvcc" else lines[0]
    return found


def _prepare_worktree(repo: Path, qdir: Path, commit: str) -> Path:
    """The runner's worktree of the repository whose Git directory is
    ``repo``, checked out clean at exactly ``commit``; the build directories
    and the dependency cache are kept."""
    key = hashlib.sha256(str(repo).encode("utf-8")).hexdigest()[:12]
    wt = qdir / "worktrees" / key
    root = repo
    if wt.exists():
        try:
            gitdir = Path(_git(wt, "rev-parse", "--absolute-git-dir"))
            (gitdir / "index.lock").unlink(missing_ok=True)  # left by a cut-off run
            _git(wt, "checkout", "-q", "-f", "--detach", commit)
        except (subprocess.CalledProcessError, OSError):
            shutil.rmtree(wt, ignore_errors=True)
            _git(root, "worktree", "prune")
    if not wt.exists():
        wt.parent.mkdir(parents=True, exist_ok=True)
        _git(root, "worktree", "add", "-q", "-f", "--detach", str(wt), commit)
    args = ["clean", "-q", "-ffdx"]
    for kept in KEPT:
        args += ["-e", kept]
    _git(wt, *args)
    kept = [f":(exclude,top){k.lstrip('/')}" for k in KEPT]
    if _git(wt, "rev-parse", "HEAD") != commit or \
            _git(wt, "status", "--porcelain", "--ignored=no", "--", ".", *kept):
        raise StateError(f"the runner's worktree is not clean at {commit}")
    return wt


def _seed_cache(source: Path, wt: Path) -> None:
    """Copies the submitter's downloaded dependencies (``.imce/``, Git-ignored)
    into a new worktree once, so a configure does not download them again."""
    src, dst = source / ".imce" / "dependencies", wt / ".imce" / "dependencies"
    if src.is_dir() and not dst.exists():
        shutil.copytree(src, dst, symlinks=True)


def _priority() -> list[str]:
    prefix = ["nice", "-n", "19"] if shutil.which("nice") else []
    if shutil.which("ionice"):
        prefix += ["ionice", "-c", "3"]
    return prefix


_CHILD: list[subprocess.Popen] = []


def _stop_child() -> None:
    """Ends the running request's processes, wherever they went."""
    for child in _CHILD:
        if child.poll() is None:
            try:
                os.killpg(child.pid, signal.SIGTERM)
            except (ProcessLookupError, PermissionError):
                pass
    _CHILD.clear()
    _end_marked(marker())


def _execute(root: Path, qdir: Path, req: dict[str, Any]) -> dict[str, Any]:
    from . import ops  # ops imports this package's model; keep the import local
    folder = qdir / "results" / req["id"]
    folder.mkdir(parents=True, exist_ok=True)
    attempt = 1
    if (folder / "running.json").is_file():  # cut off: start again from the start
        attempt = int(_read_json(folder / "running.json").get("attempt", 1)) + 1
    # Own the execution before anything else: no process of an earlier
    # attempt (of any request) may still run, or write, when this one starts.
    name = marker()
    leftover = _end_marked(name)
    for old in folder.glob("output*.log"):
        old.unlink()
    started = _now()
    _write_json(folder / "running.json", {"attempt": attempt, "started_at": started,
                                          "pid": os.getpid()})
    out_path = folder / f"output-{attempt}.log"  # a new file for every attempt
    exit_status, problem, begin = 0, None, None
    toolchain = _toolchain()
    command = " && ".join(req["commands"])
    with open(out_path, "xb") as out:
        def note(text: str) -> None:
            out.write(text.encode("utf-8"))
            out.flush()
        note(f"# imce-os queue request {req['id']} attempt {attempt}\n"
             f"# commit {req['commit']}\n# config {req['config']}\n"
             f"# IMCE_TIDY_JOBS={os.environ.get('IMCE_TIDY_JOBS', '')}\n")
        if leftover:
            note(f"# ended {leftover} process(es) left by an earlier attempt\n")
        for tool, line in toolchain.items():
            note(f"# {tool}: {line}\n")
        try:
            wt = _prepare_worktree(Path(req["repository"]), qdir, req["commit"])
            _seed_cache(Path(req.get("submitted_from") or req["repository"]), wt)
            model.invalidate()
            begin = ops.inputs_digest(model.load(wt), req["tested"])
        except (StateError, subprocess.CalledProcessError, OSError) as exc:
            exit_status, problem = 1, f"setup failed: {exc}"
            note(f"# {problem}\n")
        if problem is None:
            note(f"$ {command}\n")
            child = subprocess.Popen([*_priority(), "bash", "-c", command], cwd=wt,
                                     stdout=out, stderr=subprocess.STDOUT,
                                     start_new_session=True,
                                     env={**os.environ, name: f"{req['id']}-{attempt}"})
            _CHILD.append(child)
            exit_status = child.wait()
            _CHILD.clear()
            _end_marked(name)  # whatever the command left running
            if exit_status != 0:
                note(f"# exit status {exit_status}\n")
            model.invalidate()
            try:
                after = ops.inputs_digest(model.load(wt), req["tested"])
            except StateError as exc:
                after = f"unreadable: {exc}"
            if after != begin:
                problem = ("the run changed its own inputs (tested paths, claims or "
                           "prerequisites)")
                note(f"# {problem}\n")
                begin = None
    # Published only now, when no process of the attempt can write to it.
    os.replace(out_path, folder / "output.log")
    data = (folder / "output.log").read_bytes()
    res = {"id": req["id"], "commit": req["commit"], "config": req["config"],
           "commands": req["commands"], "command": command, "tested": req["tested"],
           "exit_status": exit_status, "verdict": "pass" if exit_status == 0 else "fail",
           "begin": begin, "problem": problem, "toolchain": toolchain,
           "imce_tidy_jobs": os.environ.get("IMCE_TIDY_JOBS"), "attempt": attempt,
           "started_at": started, "finished_at": _now(),
           "output_sha256": model.sha256_bytes(data)}
    _write_json(folder / "result.json", res)
    (folder / "running.json").unlink(missing_ok=True)
    return res


def _terminate(signum, frame) -> None:  # noqa: ARG001
    raise SystemExit(128 + signum)


def run(root: Path, once: bool = False, poll: float = 5.0) -> int:
    """The runner: takes the machine's runner lock and runs the requests one
    at a time in submission order (a cut-off one again from the start).
    With ``once`` it returns when no request is pending; otherwise it polls
    until stopped. Returns the number of requests it ran."""
    qdir = queue_dir(root)
    qdir.mkdir(parents=True, exist_ok=True)
    if not Path("/proc/self/environ").is_file():
        raise StateError("the runner needs Linux /proc to supervise the processes it starts")
    runner_lock().parent.mkdir(parents=True, exist_ok=True)
    lock = open(runner_lock(), "a")
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        lock.close()
        raise StateError(f"a runner is already running on this machine ({runner_lock()})") \
            from None
    previous = {s: signal.signal(s, _terminate) for s in (signal.SIGTERM, signal.SIGHUP)}
    done = 0
    try:
        while True:
            pending = [r for r in _requests(qdir)
                       if not (qdir / "results" / r["id"] / "result.json").is_file()]
            if not pending:
                if once:
                    return done
                time.sleep(poll)
                continue
            _execute(root, qdir, pending[0])
            done += 1
    finally:
        _stop_child()
        for s, handler in previous.items():
            signal.signal(s, handler)
        lock.close()
