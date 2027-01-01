# SPDX-License-Identifier: Apache-2.0
"""Remote test runner (lead decision of 27 December 2026: recorded test
runs execute on the remote test host, not on the local machine).

``imce-os remote run --log .imce-evidence/<CTX>/<name> --tested <path>...
[--begin <digest>] --cmd "<command>"`` runs one command on the test host
at exactly the local ``HEAD``:

1. it refuses unless the local tree is clean at ``HEAD`` for the tested
   paths, and takes the digest ``run begin`` takes for them
   (``ops.inputs_digest``: the tested bytes, every claim's specification
   and every node's prerequisites); with ``--begin`` that digest must be
   the one given;
2. it pushes ``HEAD`` over ssh to a bare repository on the host
   (``<root>/repo.git``, one ref per run) and stages the downloaded
   dependency archives for this run with rsync (the local cache the
   presets read, ``$IMCE_DEPENDENCY_CACHE`` or
   ``~/.cache/imce/dependencies``): the host holds no GitHub credentials
   and cannot download them reliably;
3. under a lock on the host (one run per remote root) it checks out
   exactly that commit in a work tree (``<root>/work``), cleaned except for
   the build trees (``build/``) and the dependency cache (``.imce/``),
   installs the staged archives (by content) into the host's cache the
   presets read (``~/.cache/imce/dependencies`` there), puts the
   host's toolchain on ``PATH``, writes a header (host, commit, compiler,
   CMake and Doxygen versions, ``nvidia-smi`` and ``nvcc`` where present)
   and computes the same digest in the work tree, which must equal the
   local one; it runs the command there with ``bash -c`` and computes the
   digest again, which must still be equal (a command that changed its
   own inputs gives nothing to record);
4. it streams the output into the new local log file (ignored by Git) and
   exits with the command's own status. The host closes the output with a
   line carrying a random per-run token and the status; a failure of the
   runner (settings, ssh, push, copy, checkout, a digest that differs, a
   missing closing line) exits 255 with a note in the log and is not a
   result of the command.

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
    IMCE_REMOTE_JOBS   parallelism (optional): CMAKE_BUILD_PARALLEL_LEVEL,
                       CTEST_PARALLEL_LEVEL and IMCE_TIDY_JOBS
    IMCE_REMOTE_SSH    ssh program (default ``ssh``; the tests use a fake)
    IMCE_REMOTE_OS     the digest command on the host, run in the work
                       tree (default ``python3 tools/imce-os --root .``)
    IMCE_REMOTE_CACHE  the host's dependency cache (an absolute directory;
                       default ``~/.cache/imce/dependencies`` there)
    IMCE_DEPENDENCY_CACHE  the local cache copied from (default
                       ``~/.cache/imce/dependencies``)
    IMCE_REMOTE_DEVICE_WRAPPER  the host's GPU wrapper (``--device`` only)
    IMCE_REMOTE_GPU    restricts device runs to this GPU index (which must
                       still be idle)
    IMCE_REMOTE_GPU_FREE_MIB  the most memory in use, in MiB, with which a
                       GPU counts as idle (default 512)

Three options shape a run (M1 layer-end change, 2027-01-01):

``--configure-env NAME=VALUE`` (repeat) exports ``CFLAGS``, ``CXXFLAGS``,
``CUDAFLAGS`` or ``LDFLAGS`` for the command, for example
``CXXFLAGS=-march=x86-64-v3`` to reproduce the CI image's instruction set.
A value is one or more options separated by single spaces, each a ``-``
followed by a letter or digit and then letters, digits and ``= , . _ : /
+ -``. CMake reads these variables only when it creates a cache, so the
command must be simple commands joined by ``&&`` (plain words: no
comments, quotes, expansions, redirections, other operators, ``eval``,
``env`` or nested shells), with at least one CMake configuration (a
``cmake`` invocation other than ``--build``, ``--install``, ``-E``, ``-P``,
``--workflow`` or a listing), each with the argument ``--fresh``; the
runner refuses it otherwise. The header names every such variable. The
command recorded is the command as given; the ``--config`` of the record
names the flags (for example ``gcc-release-x86-64-v3``).

Pinned tool versions: the file ``cmake/toolchain.json`` at the commit run
maps each tool to its pinned version, under ``host`` for every run and
under ``device`` for device runs (a name given twice at any level is
refused). On the host, before the command, the ``--version`` output of
every pinned tool the run uses must contain its pinned version as a whole
token (no digit or ``.`` next to it); a missing tool or another version is
a runner failure (exit 255), so no record carries a toolchain other than
the pinned one.

``--device`` runs the command, every header probe, the version checks and
``nvidia-smi`` through the host's GPU wrapper
(``IMCE_REMOTE_DEVICE_WRAPPER``, an absolute path on the host, written
``<gpu-wrapper>`` in the log), which makes the pinned CUDA toolkit, the
device nodes and the driver libraries visible. The runner samples every
GPU three times one second apart and takes the lowest index that is idle
in all three samples (utilisation 0 % and at most
``IMCE_REMOTE_GPU_FREE_MIB``, default 512, MiB of memory in use), among
``IMCE_REMOTE_GPU`` alone when that is set; a failing or malformed sample,
no idle GPU, or a failing identity query of the chosen GPU is a runner
failure (exit 255) before the command, so another user's job is never
shared. ``CUDA_VISIBLE_DEVICES`` is set to it and the header names the
GPU's index, name and driver.

In the local log the remote root is written ``<remote>``, so record
excerpts carry no remote path.
"""

from __future__ import annotations

import json
import os
import re
import secrets
import shlex
import subprocess
import sys
from pathlib import Path

from .model import StateError
from . import model, ops, queue

CONFIG_FILE = ".imce/remote.env"
KEYS = ("IMCE_REMOTE_HOST", "IMCE_REMOTE_ROOT", "IMCE_REMOTE_PATH", "IMCE_REMOTE_JOBS",
        "IMCE_REMOTE_SSH", "IMCE_REMOTE_OS", "IMCE_REMOTE_CACHE", "IMCE_DEPENDENCY_CACHE",
        "IMCE_REMOTE_DEVICE_WRAPPER", "IMCE_REMOTE_GPU",
        "IMCE_REMOTE_GPU_FREE_MIB")
PINS = "cmake/toolchain.json"
# Variables --configure-env may set: CMake reads them when it creates a cache.
CONFIGURE_ENV = ("CFLAGS", "CXXFLAGS", "CUDAFLAGS", "LDFLAGS")
_TOOL = re.compile(r"^[A-Za-z0-9][A-Za-z0-9+._-]{0,63}$")
_VERSION = re.compile(r"^[0-9]+(?:\.[0-9]+){1,3}$")
# A value --configure-env passes: options separated by single spaces.
_FLAG = r"-[A-Za-z0-9][A-Za-z0-9=,._:/+-]*"
_FLAGS = re.compile(rf"^{_FLAG}(?: {_FLAG})*$")
# CMake modes that do not configure a build tree.
_NOT_CONFIGURE = {"--build", "--install", "-E", "-P", "--workflow", "--open", "--help",
                  "-h", "--version", "--list-presets", "--system-information"}
# A plain word of a command --configure-env accepts: no shell syntax.
_WORD = re.compile(r"^[A-Za-z0-9_@%+=:,./^-]+$")
REF = "refs/imce/run-"
RUNNER_FAILURE = 255
_HOST = re.compile(r"^[A-Za-z0-9_][A-Za-z0-9._@-]{0,127}$")
_REMOTE_PATH = re.compile(r"^/[A-Za-z0-9._/+-]*$")
_DIGEST = re.compile(r"^[0-9a-f]{64}$")
# Tools named in the header when the host has them (first output line).
_PROBES = ("c++", "g++", "clang++", "cmake", "ctest", "ninja", "doxygen", "python3")
_PROBE_SCRIPT = ('for t in "$@"; do command -v "$t" >/dev/null 2>&1 && '
                 'echo "$t: $("$t" --version 2>&1 | head -n 1)"; done; '
                 'command -v nvcc >/dev/null 2>&1 && echo "nvcc: $(nvcc --version 2>&1 | '
                 'tail -n 1)"; true')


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
    if not _HOST.fullmatch(host):
        raise StateError("IMCE_REMOTE_HOST: set an ssh destination (an alias) in the "
                         f"environment or {CONFIG_FILE}")
    if not _REMOTE_PATH.fullmatch(rroot) or rroot.rstrip("/") == "" or "/../" in rroot + "/":
        raise StateError("IMCE_REMOTE_ROOT: an absolute directory on the host (letters, "
                         "digits, '.', '_', '+', '-', '/')")
    found["IMCE_REMOTE_ROOT"] = rroot.rstrip("/")
    for part in filter(None, found.get("IMCE_REMOTE_PATH", "").split(":")):
        if not _REMOTE_PATH.fullmatch(part):
            raise StateError(f"IMCE_REMOTE_PATH: {part!r} is not an absolute directory")
    jobs = found.get("IMCE_REMOTE_JOBS", "")
    if jobs and not re.fullmatch(r"[1-9][0-9]{0,3}", jobs):
        raise StateError("IMCE_REMOTE_JOBS: a positive integer")
    cache = found.get("IMCE_REMOTE_CACHE", "")
    if cache and not _REMOTE_PATH.fullmatch(cache):
        raise StateError("IMCE_REMOTE_CACHE: an absolute directory on the host")
    found.setdefault("IMCE_DEPENDENCY_CACHE",
                     str(Path.home() / ".cache" / "imce" / "dependencies"))
    wrapper = found.get("IMCE_REMOTE_DEVICE_WRAPPER", "")
    if wrapper and not _REMOTE_PATH.fullmatch(wrapper):
        raise StateError("IMCE_REMOTE_DEVICE_WRAPPER: an absolute path on the host")
    gpu = found.get("IMCE_REMOTE_GPU", "")
    if gpu and not re.fullmatch(r"[0-9]{1,2}", gpu):
        raise StateError("IMCE_REMOTE_GPU: a GPU index")
    free = found.get("IMCE_REMOTE_GPU_FREE_MIB", "")
    if free and not re.fullmatch(r"[0-9]{1,6}", free):
        raise StateError("IMCE_REMOTE_GPU_FREE_MIB: a number of MiB")
    found.setdefault("IMCE_REMOTE_GPU_FREE_MIB", "512")
    found.setdefault("IMCE_REMOTE_SSH", "ssh")
    found.setdefault("IMCE_REMOTE_OS", "python3 tools/imce-os --root .")
    return found


def _ssh(conf: dict[str, str]) -> list[str]:
    return [*shlex.split(conf["IMCE_REMOTE_SSH"]), "-o", "BatchMode=yes"]


def check_clean(root: Path, tested: list[str]) -> str:
    """Refuses unless the tree is clean at HEAD for ``tested``, untracked
    files that Git does not ignore included; returns the full HEAD commit.
    A quick first check: the digest comparison on the host decides."""
    if not tested:
        raise StateError("--tested: name the paths the run tests (as for run begin)")
    for rel in tested:
        if model._bad_path(rel):
            raise StateError(f"--tested {rel!r}: give a repository path in normal form")
    head = subprocess.run(["git", "-C", str(root), "rev-parse", "--verify", "HEAD^{commit}"],
                          capture_output=True, text=True)
    if head.returncode:
        raise StateError("no HEAD commit to run")
    out = subprocess.run(["git", "-C", str(root), "status", "--porcelain",
                          "--untracked-files=all", "--", *tested],
                         capture_output=True, text=True, check=True).stdout
    if out.strip():
        raise StateError("the tree differs from HEAD for the tested paths; commit first:\n"
                         + out.rstrip())
    return head.stdout.strip()


def _no_duplicates(pairs: list[tuple[str, object]]) -> dict[str, object]:
    names = [name for name, _ in pairs]
    if len(set(names)) != len(names):
        raise ValueError("a name is given twice: " + ", ".join(
            sorted({n for n in names if names.count(n) > 1})))
    return dict(pairs)


def pins(root: Path, commit: str, device: bool) -> list[tuple[str, str]]:
    """The pinned ``(tool, version)`` pairs a run checks, read from
    ``cmake/toolchain.json`` at ``commit``: every ``host`` entry, and the
    ``device`` entries for a device run. Refuses a missing or malformed
    file, a name given twice included."""
    path = PINS
    shown = subprocess.run(["git", "-C", str(root), "show", f"{commit}:{path}"],
                           capture_output=True)
    if shown.returncode:
        raise StateError(f"{path}: no pinned tool versions at {commit[:12]}")
    try:
        data = json.loads(shown.stdout.decode("utf-8"), object_pairs_hook=_no_duplicates)
    except (UnicodeDecodeError, ValueError) as error:
        raise StateError(f"{path}: not valid JSON ({error})") from None
    out: list[tuple[str, str]] = []
    for part in ("host", "device") if device else ("host",):
        table = data.get(part) if isinstance(data, dict) else None
        if not isinstance(table, dict) or not table:
            raise StateError(f"{path}: {part!r} must map each tool to its pinned version")
        for tool, version in table.items():
            if not (isinstance(tool, str) and _TOOL.fullmatch(tool)
                    and isinstance(version, str) and _VERSION.fullmatch(version)):
                raise StateError(f"{path}: {part}.{tool}: a tool name and a version such as "
                                 "'15.2.0'")
            out.append((tool, version))
    return out


def configure_env(command: str, assignments: list[str]) -> list[tuple[str, str]]:
    """Checks the ``--configure-env`` assignments; the command must
    configure with ``--fresh`` so CMake reads them."""
    out: list[tuple[str, str]] = []
    for item in assignments:
        name, sep, value = item.partition("=")
        if not sep or name not in CONFIGURE_ENV:
            raise StateError(f"--configure-env {item!r}: NAME=VALUE with NAME one of "
                             + ", ".join(CONFIGURE_ENV))
        if len(value) > 1024 or not _FLAGS.fullmatch(value):
            raise StateError(f"--configure-env {item!r}: options separated by single spaces, "
                             "each '-' and a letter or digit, then letters, digits and "
                             "= , . _ : / + -")
        if name in dict(out):
            raise StateError(f"--configure-env {name}: given twice")
        out.append((name, value))
    if out:
        _require_fresh_configure(command)
    return out


def _require_fresh_configure(command: str) -> None:
    """Refuses unless ``command`` is simple commands of plain words joined
    by ``&&``, with at least one CMake configuration and ``--fresh`` as an
    argument of each."""
    why = ("--configure-env: CMake reads these variables only when it creates a cache; the "
           "command must be simple commands of plain words joined by && whose every CMake "
           "configuration has the argument --fresh")
    parts: list[list[str]] = [[]]
    for word in command.split():
        if word == "&&":
            parts.append([])
        elif not _WORD.fullmatch(word):
            raise StateError(why + f" (not a plain word: {word!r})")
        else:
            parts[-1].append(word)
    configures = 0
    for part in parts:
        argv = list(part)
        while argv and re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*=.*", argv[0]):
            argv.pop(0)  # VAR=value prefixes
        if not argv:
            raise StateError(why + " (an empty command)")
        if Path(argv[0]).name in {"eval", "exec", "sh", "bash", "zsh", "dash", "env",
                                  "command", "xargs", "source", ".", "nohup", "time",
                                  "timeout", "nice", "setsid", "builtin"}:
            raise StateError(why + f" ({argv[0]} is not accepted)")
        if Path(argv[0]).name != "cmake" or any(a in _NOT_CONFIGURE for a in argv[1:]):
            continue
        configures += 1
        if "--fresh" not in argv[1:]:
            raise StateError(why + f" (no --fresh in: {' '.join(part)})")
    if not configures:
        raise StateError(why + " (no CMake configuration)")


def _run_script(conf: dict[str, str], commit: str, command: str, tested: list[str],
                digest: str, token: str, pinned: list[tuple[str, str]] = (),
                envs: list[tuple[str, str]] = (), device: bool = False) -> str:
    """The script the host runs under its lock: check out ``commit`` clean,
    install the staged archives, write the header, compare the digest, run
    ``command``, compare the digest again, close with the token line."""
    r = conf["IMCE_REMOTE_ROOT"]
    q = shlex.quote
    stage = f"{r}/stage/{token}"
    cache = (q(conf["IMCE_REMOTE_CACHE"]) if conf.get("IMCE_REMOTE_CACHE")
             else '"$HOME/.cache/imce/dependencies"')
    begin = (f"{conf['IMCE_REMOTE_OS']} run begin "
             + " ".join(f"--tested {q(t)}" for t in sorted(set(tested))))
    tools = sorted(set(_PROBES) | set(re.findall(
        r"(?<![\w/.-])((?:g\+\+|gcc|clang\+\+|clang|clang-tidy)-[0-9]+)(?![\w.-])", command)))
    lines = [
        "set -u",
        # A runner failure: a note, then a closing line that is not a status.
        f"fail() {{ echo; echo \"imce-os remote: $1\"; "
        f"echo '== imce-os remote {token} runner-failure'; exit {RUNNER_FAILURE}; }}",
        f"exec 9>{q(r + '/run.lock')} && flock 9 || fail 'no lock'",
        f"cd {q(r + '/work')} || fail 'no work tree'",
        f"git fetch -q {q(r + '/repo.git')} +{REF}{token}:{REF}{token} || fail 'fetch failed'",
        f"git --git-dir={q(r + '/repo.git')} update-ref -d {REF}{token}",
        f"git checkout -q -f --detach {commit} || fail 'checkout failed'",
        f"git update-ref -d {REF}{token}",
        "git clean -q -ffdx -e /build -e /.imce || fail 'clean failed'",
        f'[ "$(git rev-parse HEAD)" = {commit} ] && [ -z "$(git status --porcelain '
        f"--untracked-files=all -- . ':(exclude,top)build' ':(exclude,top).imce')\" ] || "
        f"fail 'the work tree is not clean at {commit}'",
        f"if [ -d {q(stage)} ]; then",
        f"  mkdir -p {cache} &&",
        f"  rsync -a --checksum {q(stage + '/')} {cache}/ &&",
        f"  rm -rf {q(stage)} || fail 'installing the dependency archives failed'",
        "fi",
    ]
    if conf.get("IMCE_REMOTE_PATH"):
        lines.append(f"export PATH={q(conf['IMCE_REMOTE_PATH'])}:\"$PATH\"")
    if conf.get("IMCE_REMOTE_JOBS"):
        j = conf["IMCE_REMOTE_JOBS"]
        lines.append(f"export CMAKE_BUILD_PARALLEL_LEVEL={j} CTEST_PARALLEL_LEVEL={j} "
                     f"IMCE_TIDY_JOBS={j}")
    wrap = ""
    if device:
        wrap = q(conf["IMCE_REMOTE_DEVICE_WRAPPER"]) + " "
        free = conf["IMCE_REMOTE_GPU_FREE_MIB"]
        only = conf.get("IMCE_REMOTE_GPU", "")
        lines += [
            f"[ -x {wrap.strip()} ] || fail 'no GPU wrapper on the host'",
            # Three samples a second apart, each checked: status and row form
            # (the rows are standard output; diagnostics go to the log).
            "idle=''",
            "for s in 1 2 3; do",
            f"  raw=$({wrap}nvidia-smi --query-gpu=index,utilization.gpu,memory.used "
            "--format=csv,noheader,nounits </dev/null 9>&-) || "
            "fail \"GPU sample $s: nvidia-smi failed\"",
            "  [ -n \"$raw\" ] || fail \"GPU sample $s: no GPU\"",
            "  printf '%s\\n' \"$raw\" | grep -Evq '^[0-9]+, [0-9]+, [0-9]+$' && "
            "fail \"GPU sample $s: a malformed row\"",
            "  now=$(printf '%s\\n' \"$raw\" | awk -F', ' "
            f"'$2 == 0 && $3 <= {free} {{print $1}}')",
            "  if [ $s = 1 ]; then idle=$now; else idle=$(printf '%s\\n' \"$idle\" | "
            "grep -Fx -f <(printf '%s\\n' \"$now\") || true); fi",
            "  [ $s = 3 ] || sleep 1",
            "done",
        ]
        if only:
            lines.append(f"idle=$(printf '%s\\n' \"$idle\" | grep -Fx {q(only)} || true)")
        lines += [
            "gpu=$(printf '%s\\n' \"$idle\" | grep . | sort -n | head -n 1)",
            "[ -n \"$gpu\" ] || fail 'no idle GPU (utilisation 0 % and at most "
            f"{free} MiB in use in each of three samples); try again later'",
            f"ident=$({wrap}nvidia-smi -i \"$gpu\" --query-gpu=index,name,driver_version "
            "--format=csv,noheader </dev/null 9>&-) || fail \"the identity query of GPU "
            "$gpu failed\"",
            "printf '%s\\n' \"$ident\" | grep -Eqx \"$gpu, [^,]+, [0-9][0-9.]*\" || "
            "fail \"the identity query of GPU $gpu gave no index, name and driver\"",
            "export CUDA_VISIBLE_DEVICES=$gpu",
        ]
    for name, value in envs:
        lines.append(f"export {name}={q(value)}")
    lines += [
        "echo '== imce-os remote run'",
        'echo "host: $(hostname)"',
        f"echo 'commit: {commit}'",
        "echo \"date: $(date -u +%Y-%m-%dT%H:%M:%SZ)\"",
        "echo \"system: $(uname -srm)\"",
        # The probes run where the command runs (inside the wrapper for a
        # device run), so the header names the tools the command sees.
        f"{wrap}bash -c {q(_PROBE_SCRIPT)} probe {' '.join(q(t) for t in tools)} "
        "</dev/null 9>&-",
    ]
    if device:
        lines.append("echo \"device: GPU $ident\"")
    else:
        lines.append("command -v nvidia-smi >/dev/null 2>&1 && nvidia-smi --query-gpu=index,"
                     "name,driver_version --format=csv,noheader 2>&1 | sed 's/^/gpu: /'")
    for name, value in envs:
        lines.append(f"echo {q(f'configure environment: {name}={value}')}")
    for tool, version in pinned:
        # The pinned version as a whole token of the tool's --version output.
        pattern = "(^|[^0-9.])" + re.escape(version) + "([^0-9.]|$)"
        lines += [
            f"v=$({wrap}{q(tool)} --version 2>&1 </dev/null 9>&-) || "
            f"fail {q(f'pinned tool {tool} is missing or failed on the host')}",
            f"printf '%s\\n' \"$v\" | grep -Eq {q(pattern)} || "
            f"fail {q(f'{tool} on the host is not the pinned version {version}: ')}"
            "\"$(printf '%s\\n' \"$v\" | head -n 1)\"",
            f"echo {q(f'pinned: {tool} {version}')}",
        ]
    lines += [
        f"d=$({begin} 2>&1 9>&-)",
        f"[ \"$d\" = {digest} ] || fail \"the host's inputs digest differs from the local "
        f"tree's {digest}: $d\"",
        f"echo 'inputs digest: {digest}'",
        f"echo {q('command: ' + command)}",
        "echo '== command output'",
        f"{wrap}bash -c {q(command)} 9>&- </dev/null",
        "rc=$?",
        "echo",
        f"d=$({begin} 2>&1 9>&-)",
        f"[ \"$d\" = {digest} ] || fail \"the command changed its own inputs (digest now $d); "
        "nothing to record\"",
        f"echo \"== imce-os remote {token} exit $rc\"",
        "exit $rc",
    ]
    return "\n".join(lines) + "\n"


def run(root: Path, command: str, log: str, tested: list[str], begin: str | None = None,
        env: dict[str, str] | None = None, echo: bool = True, device: bool = False,
        configure: list[str] | None = None) -> int:
    """Runs ``command`` on the test host at HEAD; returns its exit status,
    or 255 when the runner failed before, around or after it."""
    if not isinstance(command, str) or not command.strip():
        raise StateError("--cmd: the command to run")
    conf = settings(root, env)
    if device and not conf.get("IMCE_REMOTE_DEVICE_WRAPPER"):
        raise StateError("--device: set IMCE_REMOTE_DEVICE_WRAPPER (the host's GPU wrapper) in "
                         f"the environment or {CONFIG_FILE}")
    envs = configure_env(command, list(configure or []))
    commit = check_clean(root, tested)
    pinned = pins(root, commit, device)
    digest = ops.inputs_digest(model.load(root), tested)
    if begin is not None and begin != digest:
        raise StateError(f"--begin {begin}: the tested inputs now digest to {digest}; take "
                         "run begin again")
    target = queue.raw_destination(root, log, "--log")
    host, r = conf["IMCE_REMOTE_HOST"], conf["IMCE_REMOTE_ROOT"]
    token = secrets.token_hex(16)
    q = shlex.quote
    rb = r.encode("utf-8")
    wb = conf.get("IMCE_REMOTE_DEVICE_WRAPPER", "").encode("utf-8")
    with open(target, "xb") as out:
        def write(data: bytes) -> None:
            if wb:
                data = data.replace(wb, b"<gpu-wrapper>")
            data = data.replace(rb, b"<remote>")
            out.write(data)
            out.flush()
            if echo:
                sys.stdout.buffer.write(data)
                sys.stdout.buffer.flush()

        def failure(what: str, detail: str = "") -> int:
            write((f"imce-os remote: {what}" + (f":\n{detail.strip()}" if detail.strip() else "")
                   + "\nimce-os remote: runner failure (exit 255), not a result of the command\n")
                  .encode("utf-8"))
            return RUNNER_FAILURE

        def call(argv: list[str], what: str, **kw) -> int | None:
            try:
                res = subprocess.run(argv, capture_output=True, stdin=subprocess.DEVNULL, **kw)
            except OSError as error:
                return failure(f"{what} could not start", str(error))
            if res.returncode:  # diagnostics are bytes: decode without failing
                return failure(f"{what} failed",
                               bytes(res.stderr or b"").decode("utf-8", errors="replace"))
            return None

        write(f"== imce-os remote: commit {commit}, tested {' '.join(sorted(set(tested)))}, "
              f"inputs digest {digest}\n".encode("utf-8"))
        ssh = _ssh(conf)
        if (rc := call([*ssh, host, "bash -c " + q(
                f"set -e; mkdir -p {q(r + '/stage')} {q(r + '/work/.imce')}; "
                f"[ -d {q(r + '/repo.git')} ] || git init -q --bare {q(r + '/repo.git')}; "
                f"[ -d {q(r + '/work/.git')} ] || git init -q {q(r + '/work')}")],
                "setting up the remote root")) is not None:
            return rc
        push_env = {**os.environ, "GIT_SSH_COMMAND": " ".join(q(a) for a in ssh)}
        if (rc := call(["git", "-C", str(root), "push", "-q", "--no-verify", "-f",
                        f"{host}:{r}/repo.git", f"{commit}:{REF}{token}"], "the push",
                       env=push_env)) is not None:
            return rc
        deps = Path(conf["IMCE_DEPENDENCY_CACHE"]).expanduser()
        if deps.is_dir() and (rc := call(
                ["rsync", "-a", "--checksum", "-e", " ".join(q(a) for a in ssh),
                 f"{deps}/", f"{host}:{r}/stage/{token}/"],
                "copying the dependency archives")) is not None:
            return rc
        try:
            proc = subprocess.Popen(
                [*ssh, host, "bash -c " + q(_run_script(conf, commit, command, tested,
                                                        digest, token, pinned, envs,
                                                        device))],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
        except OSError as error:
            return failure("the run could not start", str(error))
        last = b""
        assert proc.stdout is not None
        try:
            with proc.stdout:
                for raw in proc.stdout:
                    write(raw)
                    if raw.strip():
                        last = raw.strip()
        except BaseException:
            proc.terminate()  # interrupted: end the ssh session
            proc.wait()
            raise
        status = proc.wait()
        if last != f"== imce-os remote {token} exit {status}".encode("utf-8"):
            return failure(f"the run did not close with its status line (ssh exit {status})")
        write(f"== imce-os remote: exit status {status}, inputs digest {digest} on the host "
              "before and after\n".encode("utf-8"))
    return status
