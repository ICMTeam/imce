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

Every command process inherits an execution lock, so a request cut off with
its runner (killed, or the machine restarted) is run again from the start
only once every process of the earlier attempt has ended: a new runner
stops the process groups recorded for a cut-off attempt and then waits for
the lock.

The lane that submitted records the result with ``evidence add --begin``
and that digest: the record is refused when the tested content, claim
specifications or prerequisites in the lane's tree differ from what the
runner ran. The verdict is the commands' own outcome (all exited 0).

Everything lives outside the tracked tree, under ``~/.cache``::

    imce-queue-runner.lock     one runner per machine (per user's home)
    imce-queue-exec.lock       held by every process of the running request
    imce-queue/submit.lock
    imce-queue/requests/<id>.json         the request, written once
    imce-queue/results/<id>/running.json  a run started (cut off when no runner holds the lock)
    imce-queue/results/<id>/output.log    its output, rewritten by every attempt
    imce-queue/results/<id>/result.json   the finished result
    imce-queue/worktrees/<repository key>/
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


def _cache() -> Path:
    return (Path.home() / ".cache").resolve()


def runner_lock() -> Path:
    """The machine's runner lock: one path for every repository and checkout."""
    return _cache() / "imce-queue-runner.lock"


def exec_lock() -> Path:
    """Held through inherited descriptors by every process of a running request."""
    return _cache() / "imce-queue-exec.lock"


def queue_dir(root: Path) -> Path:
    """The machine's queue (``~/.cache/imce-queue``), shared by every
    repository and worktree. Never inside the checkout."""
    path = _cache() / "imce-queue"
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


def result(root: Path, req_id: str, save: str) -> dict[str, Any]:
    """Copies a finished request's output into the lane's tree at ``save``
    (a new file under research/evidence/files/) and returns the result with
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
    if model._bad_path(save) or not save.startswith("research/evidence/files/"):
        raise StateError("--save: a new repository path under research/evidence/files/")
    target = root / save
    if target.exists() or target.is_symlink():
        raise StateError(f"{save} exists; result files are never overwritten")
    data = (folder / "output.log").read_bytes()
    if model.sha256_bytes(data) != res["output_sha256"]:
        raise StateError(f"request {req_id}: output.log differs from its result")
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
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


def _kill_group(pgid: int, grace: float = 20.0) -> None:
    """Stops every process of a group: TERM, then KILL after ``grace``."""
    try:
        os.killpg(pgid, signal.SIGTERM)
    except (ProcessLookupError, PermissionError):
        return
    end = time.monotonic() + grace
    while time.monotonic() < end:
        try:
            os.killpg(pgid, 0)
        except (ProcessLookupError, PermissionError):
            return
        time.sleep(0.1)
    try:
        os.killpg(pgid, signal.SIGKILL)
    except (ProcessLookupError, PermissionError):
        pass


def _stop_child() -> None:
    for child in _CHILD:
        if child.poll() is None:
            _kill_group(child.pid)
            try:
                child.wait(timeout=5)
            except subprocess.TimeoutExpired:
                pass
    _CHILD.clear()


def _take_exec_lock(qdir: Path, note) -> int:
    """Opens and takes the execution lock. When processes of a cut-off
    attempt still hold it, stops their recorded process groups and waits
    until every holder has ended."""
    path = exec_lock()
    path.parent.mkdir(parents=True, exist_ok=True)
    fd = os.open(path, os.O_RDWR | os.O_CREAT, 0o600)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        return fd
    except BlockingIOError:
        pass
    note("# processes of a cut-off attempt are still running; stopping them\n")
    for marker in sorted((qdir / "results").glob("*/running.json")):
        try:
            data = _read_json(marker)
            groups = {int(data.get("pgid") or 0), int(data.get("previous_pgid") or 0)}
        except (OSError, ValueError):
            continue
        for pgid in groups - {0, 1}:
            _kill_group(pgid)
    fcntl.flock(fd, fcntl.LOCK_EX)  # every holder has ended
    note("# they have ended\n")
    return fd


def _execute(root: Path, qdir: Path, req: dict[str, Any]) -> dict[str, Any]:
    from . import ops  # ops imports this package's model; keep the import local
    folder = qdir / "results" / req["id"]
    folder.mkdir(parents=True, exist_ok=True)
    attempt, previous = 1, 0
    if (folder / "running.json").is_file():  # cut off: start again from the start
        marker = _read_json(folder / "running.json")
        attempt = int(marker.get("attempt", 1)) + 1
        previous = int(marker.get("pgid") or marker.get("previous_pgid") or 0)
    started = _now()
    _write_json(folder / "running.json", {"attempt": attempt, "started_at": started,
                                          "pid": os.getpid(), "previous_pgid": previous})
    out_path = folder / "output.log"
    exit_status, problem, begin = 0, None, None
    toolchain = _toolchain()
    command = " && ".join(req["commands"])
    exec_fd = -1
    with open(out_path, "wb") as out:
        def note(text: str) -> None:
            out.write(text.encode("utf-8"))
            out.flush()
        note(f"# imce-os queue request {req['id']} attempt {attempt}\n"
             f"# commit {req['commit']}\n# config {req['config']}\n"
             f"# IMCE_TIDY_JOBS={os.environ.get('IMCE_TIDY_JOBS', '')}\n")
        for name, line in toolchain.items():
            note(f"# {name}: {line}\n")
        try:
            exec_fd = _take_exec_lock(qdir, note)
            wt = _prepare_worktree(Path(req["repository"]), qdir, req["commit"])
            _seed_cache(Path(req.get("submitted_from") or req["repository"]), wt)
            model.invalidate()
            begin = ops.inputs_digest(model.load(wt), req["tested"])
        except (StateError, subprocess.CalledProcessError, OSError) as exc:
            exit_status, problem = 1, f"setup failed: {exc}"
            note(f"# {problem}\n")
        try:
            if problem is None:
                note(f"$ {command}\n")
                child = subprocess.Popen([*_priority(), "bash", "-c", command], cwd=wt,
                                         stdout=out, stderr=subprocess.STDOUT,
                                         start_new_session=True, pass_fds=(exec_fd,))
                _CHILD.append(child)
                _write_json(folder / "running.json", {
                    "attempt": attempt, "started_at": started, "pid": os.getpid(),
                    "pgid": child.pid})
                exit_status = child.wait()
                _stop_child()  # what the shell left behind in its group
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
        finally:
            if exec_fd >= 0:
                os.close(exec_fd)
    data = out_path.read_bytes()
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
