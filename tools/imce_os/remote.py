# SPDX-License-Identifier: Apache-2.0
"""Remote test runner (lead decision of 27 December 2026: recorded test
runs execute on the remote test host, not on the local machine).

``imce-os remote run --log .imce-evidence/<CTX>/<name> --tested <path>...
--cmd "<command>"`` runs one command on the test host at exactly the local
``HEAD``:

1. it refuses unless the local tree is clean at ``HEAD`` for the tested
   paths (the whole tree when none is given), so what runs is what the
   record's ``--begin`` digest binds;
2. it pushes ``HEAD`` over ssh to a bare repository on the host
   (``<root>/repo.git``, ref ``refs/imce/run``) and copies the downloaded
   dependency archives (``.imce/dependencies``) with rsync: the host holds
   no GitHub credentials;
3. under a lock on the host (one run per remote root) it checks out
   exactly that commit in a work tree (``<root>/work``), cleaned except for
   the build trees (``build/``) and the dependency cache (``.imce/``), puts
   the host's toolchain on ``PATH``, writes a header (host, commit,
   compiler, CMake and Doxygen versions, ``nvidia-smi`` and ``nvcc`` where
   present) and runs the command there with ``bash -c``;
4. it streams the output into the new local log file (ignored by Git) and
   returns the command's exit status. A failure of the runner itself
   (ssh, push, checkout) returns 255 and is not a result of the command.

The command is the same string as without the runner, so it is passed
unchanged to ``evidence add --cmd`` (with the same ``--config``): records
taken before and after the decision compare as the same command. The host
is named only in the untracked log header.

Settings come from the environment or the untracked file
``.imce/remote.env`` (``KEY=VALUE`` lines; the environment wins); nothing
host-specific is committed:

    IMCE_REMOTE_HOST   ssh destination (an alias of ~/.ssh/config), required
    IMCE_REMOTE_ROOT   absolute directory on the host, required
    IMCE_REMOTE_PATH   directories put first on PATH there (':'-separated)
    IMCE_REMOTE_JOBS   parallelism: CMAKE_BUILD_PARALLEL_LEVEL,
                       CTEST_PARALLEL_LEVEL and IMCE_TIDY_JOBS
    IMCE_REMOTE_SSH    ssh program (default ``ssh``; the tests use a fake)

In the local log the remote root is written ``<remote>``, so record
excerpts carry no remote path.
"""

from __future__ import annotations

import os
import re
import shlex
import subprocess
import sys
from pathlib import Path

from .model import StateError
from . import model, queue

CONFIG_FILE = ".imce/remote.env"
KEYS = ("IMCE_REMOTE_HOST", "IMCE_REMOTE_ROOT", "IMCE_REMOTE_PATH", "IMCE_REMOTE_JOBS",
        "IMCE_REMOTE_SSH")
REF = "refs/imce/run"
RUNNER_FAILURE = 255
_HOST = re.compile(r"^[A-Za-z0-9_][A-Za-z0-9._@-]{0,127}$")
_REMOTE_PATH = re.compile(r"^/[A-Za-z0-9._/+-]*$")
_END = "== remote exit status "
# Tools named in the header when the host has them (first output line).
_PROBES = ("c++", "g++", "clang++", "cmake", "ctest", "ninja", "doxygen", "python3")


def settings(root: Path, env: dict[str, str] | None = None) -> dict[str, str]:
    """The runner's settings: ``.imce/remote.env`` overridden by the
    environment, checked."""
    env = os.environ if env is None else env
    found: dict[str, str] = {}
    path = root / CONFIG_FILE
    if path.is_file():
        for n, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            key, sep, value = line.partition("=")
            if not sep or key.strip() not in KEYS:
                raise StateError(f"{CONFIG_FILE}:{n}: expected KEY=VALUE with KEY one of "
                                 + ", ".join(KEYS))
            found[key.strip()] = value.strip()
    for key in KEYS:
        if env.get(key):
            found[key] = env[key]
    host, rroot = found.get("IMCE_REMOTE_HOST", ""), found.get("IMCE_REMOTE_ROOT", "")
    if not _HOST.match(host):
        raise StateError("IMCE_REMOTE_HOST: set an ssh destination (an alias) in the "
                         f"environment or {CONFIG_FILE}")
    if not _REMOTE_PATH.match(rroot) or rroot.rstrip("/") == "" or "/../" in rroot + "/":
        raise StateError("IMCE_REMOTE_ROOT: an absolute directory on the host (letters, "
                         "digits, '.', '_', '+', '-', '/')")
    found["IMCE_REMOTE_ROOT"] = rroot.rstrip("/")
    for part in filter(None, found.get("IMCE_REMOTE_PATH", "").split(":")):
        if not _REMOTE_PATH.match(part):
            raise StateError(f"IMCE_REMOTE_PATH: {part!r} is not an absolute directory")
    jobs = found.get("IMCE_REMOTE_JOBS", "")
    if jobs and not (jobs.isdigit() and 0 < int(jobs) <= 1024):
        raise StateError("IMCE_REMOTE_JOBS: a positive integer")
    found.setdefault("IMCE_REMOTE_SSH", "ssh")
    return found


def _ssh(conf: dict[str, str]) -> list[str]:
    return [*shlex.split(conf["IMCE_REMOTE_SSH"]), "-o", "BatchMode=yes"]


def _remote(conf: dict[str, str], script: str, **kw) -> subprocess.CompletedProcess:
    return subprocess.run([*_ssh(conf), conf["IMCE_REMOTE_HOST"],
                           "bash -c " + shlex.quote(script)], **kw)


def check_clean(root: Path, tested: list[str]) -> str:
    """Refuses unless the tree is clean at HEAD for ``tested`` (the whole
    tree when empty), untracked files that Git does not ignore included;
    returns the full HEAD commit."""
    for rel in tested:
        if model._bad_path(rel):
            raise StateError(f"--tested {rel!r}: give a repository path in normal form")
    head = subprocess.run(["git", "-C", str(root), "rev-parse", "--verify", "HEAD^{commit}"],
                          capture_output=True, text=True)
    if head.returncode:
        raise StateError("no HEAD commit to run")
    out = subprocess.run(["git", "-C", str(root), "status", "--porcelain",
                          "--untracked-files=all", "--", *(tested or ["."])],
                         capture_output=True, text=True, check=True).stdout
    if out.strip():
        raise StateError("the tree differs from HEAD for the tested paths; commit first:\n"
                         + out.rstrip())
    return head.stdout.strip()


def _run_script(conf: dict[str, str], commit: str, command: str) -> str:
    """The script the host runs under its lock: check out ``commit``
    clean, write the header, run ``command``, end with its exit status."""
    r = conf["IMCE_REMOTE_ROOT"]
    q = shlex.quote
    tools = sorted(set(_PROBES) | set(re.findall(
        r"(?<![\w/.-])((?:g\+\+|gcc|clang\+\+|clang|clang-tidy)-[0-9]+)(?![\w.-])", command)))
    lines = [
        "set -u",
        f"exec 9>{q(r + '/run.lock')} && flock 9 || exit {RUNNER_FAILURE}",
        f"cd {q(r + '/work')} || exit {RUNNER_FAILURE}",
        f"git fetch -q {q(r + '/repo.git')} +{REF}:{REF} || exit {RUNNER_FAILURE}",
        f"git checkout -q -f --detach {commit} || exit {RUNNER_FAILURE}",
        f"git clean -q -ffdx -e /build -e /.imce || exit {RUNNER_FAILURE}",
        f'[ "$(git rev-parse HEAD)" = {commit} ] && [ -z "$(git status --porcelain '
        f"--untracked-files=all -- . ':(exclude,top)build' ':(exclude,top).imce')\" ] || "
        f"{{ echo 'imce-os remote: the work tree is not clean at {commit}'; "
        f"exit {RUNNER_FAILURE}; }}",
    ]
    if conf.get("IMCE_REMOTE_PATH"):
        lines.append(f"export PATH={q(conf['IMCE_REMOTE_PATH'])}:\"$PATH\"")
    if conf.get("IMCE_REMOTE_JOBS"):
        j = conf["IMCE_REMOTE_JOBS"]
        lines.append(f"export CMAKE_BUILD_PARALLEL_LEVEL={j} CTEST_PARALLEL_LEVEL={j} "
                     f"IMCE_TIDY_JOBS={j}")
    lines += [
        "echo '== imce-os remote run'",
        'echo "host: $(hostname)"',
        f"echo 'commit: {commit}'",
        "echo \"date: $(date -u +%Y-%m-%dT%H:%M:%SZ)\"",
        "echo \"system: $(uname -srm)\"",
        f"for t in {' '.join(q(t) for t in tools)}; do",
        "  command -v \"$t\" >/dev/null 2>&1 && echo \"$t: $(\"$t\" --version 2>&1 | head -n 1)\"",
        "done",
        "command -v nvcc >/dev/null 2>&1 && echo \"nvcc: $(nvcc --version 2>&1 | tail -n 1)\"",
        "command -v nvidia-smi >/dev/null 2>&1 && nvidia-smi --query-gpu=index,name,"
        "driver_version --format=csv,noheader 2>&1 | sed 's/^/gpu: /'",
        f"echo {q('command: ' + command)}",
        "echo '== command output'",
        f"bash -c {q(command)} 9>&-",
        "rc=$?",
        f"echo \"{_END}$rc\"",
        "exit $rc",
    ]
    return "\n".join(lines) + "\n"


def run(root: Path, command: str, log: str, tested: list[str],
        env: dict[str, str] | None = None, echo: bool = True) -> int:
    """Runs ``command`` on the test host at HEAD; returns its exit status,
    or 255 when the runner failed before or around it."""
    if not isinstance(command, str) or not command.strip():
        raise StateError("--cmd: the command to run")
    conf = settings(root, env)
    commit = check_clean(root, tested)
    target = queue.raw_destination(root, log, "--log")
    host, r = conf["IMCE_REMOTE_HOST"], conf["IMCE_REMOTE_ROOT"]
    q = shlex.quote
    with open(target, "xb") as out:
        def note(text: str) -> None:
            out.write(text.encode("utf-8") + b"\n")
            out.flush()
            if echo:
                print(text, flush=True)

        note(f"== imce-os remote: commit {commit}, tested {' '.join(sorted(tested)) or '(all)'}")
        setup = _remote(conf, f"set -e; mkdir -p {q(r)} {q(r + '/work/.imce')}; "
                        f"[ -d {q(r + '/repo.git')} ] || git init -q --bare {q(r + '/repo.git')}; "
                        f"[ -d {q(r + '/work/.git')} ] || git init -q {q(r + '/work')}",
                        capture_output=True, text=True)
        if setup.returncode:
            note(f"imce-os remote: setting up the remote root failed:\n{setup.stderr.strip()}")
            return RUNNER_FAILURE
        push_env = {**os.environ, "GIT_SSH_COMMAND": " ".join(q(a) for a in _ssh(conf))}
        push = subprocess.run(["git", "-C", str(root), "push", "-q", "--no-verify", "-f",
                               f"{host}:{r}/repo.git", f"{commit}:{REF}"],
                              capture_output=True, text=True, env=push_env)
        if push.returncode:
            note(f"imce-os remote: push failed:\n{push.stderr.strip()}")
            return RUNNER_FAILURE
        deps = root / ".imce" / "dependencies"
        if deps.is_dir():
            sync = subprocess.run(["rsync", "-a", "-e", " ".join(q(a) for a in _ssh(conf)),
                                   f"{deps}/", f"{host}:{r}/work/.imce/dependencies/"],
                                  capture_output=True, text=True)
            if sync.returncode:
                note(f"imce-os remote: copying .imce/dependencies failed:\n"
                     f"{sync.stderr.strip()}")
                return RUNNER_FAILURE
        proc = subprocess.Popen([*_ssh(conf), host,
                                 "bash -c " + q(_run_script(conf, commit, command))],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                stdin=subprocess.DEVNULL)
        last = b""
        assert proc.stdout is not None
        try:
            with proc.stdout:
                for raw in proc.stdout:
                    line = raw.replace(r.encode("utf-8"), b"<remote>")
                    out.write(line)
                    out.flush()
                    if echo:
                        sys.stdout.buffer.write(line)
                        sys.stdout.buffer.flush()
                    if line.strip():
                        last = line.strip()
        except BaseException:
            proc.terminate()  # interrupted: end the ssh session
            proc.wait()
            raise
        status = proc.wait()
        if last != f"{_END}{status}".encode("utf-8"):
            note(f"imce-os remote: the run did not report its exit status (ssh exit {status}); "
                 "this is a runner failure, not a result of the command")
            return RUNNER_FAILURE
    return status
