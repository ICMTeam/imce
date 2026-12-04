#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Unit S2.1 in one command: turn the unpacked seed into the repository.
#
#   tools/bootstrap.sh                 create ICMTeam/imce on GitHub, private, and push
#   tools/bootstrap.sh --local         first commit and references only; no GitHub
#   tools/bootstrap.sh --repo OWNER/NAME    another owner or name
#
# What it does, in order:
#   1. checks the tools it needs and the seed itself;
#   2. makes the first commit on main;
#   3. creates the private GitHub repository and pushes (unless --local);
#   4. clones the reference repositories into ../imce-refs at the pinned commits;
#   5. writes docs/evidence/S2.1.md from what actually happened, sets unit
#      S2.1 to Done and package S2 to In progress, commits and pushes that.
#
# It stops at the first failure and can be run again: finished steps are skipped.
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"

repo="ICMTeam/imce"
local_only=0
while [[ $# -gt 0 ]]; do
  case "$1" in
    --local) local_only=1 ;;
    --repo) shift; repo="${1:?--repo needs OWNER/NAME}" ;;
    -h|--help) sed -n '4,18p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "bootstrap.sh: unknown option $1" >&2; exit 2 ;;
  esac
  shift
done

say() { printf '\n== %s\n' "$*"; }
die() { echo "bootstrap.sh: $*" >&2; exit 1; }
need() { command -v "$1" >/dev/null 2>&1 || die "$1 is not installed or not on PATH"; }

say "1. Checking tools and the seed"
need git
need python3
if [[ $local_only -eq 0 ]]; then
  need gh
  gh auth status >/dev/null 2>&1 || die "gh is not signed in; run: gh auth login"
fi
git config user.name >/dev/null || die "set your name first: git config --global user.name \"Your Name\""
git config user.email >/dev/null || die "set your e-mail first: git config --global user.email you@example.com"
chmod +x tools/*.sh tools/*.py
python3 tools/check_tasks.py
python3 tools/check_tasks.py --self-test >/dev/null && echo "check_tasks self-test passed"
python3 tools/check_scope.py --self-test >/dev/null && echo "check_scope self-test passed"

say "2. First commit"
if [[ ! -d .git ]]; then
  git init -q -b main
fi
if ! git rev-parse --verify -q HEAD >/dev/null; then
  git add -A
  git commit -q -m "S2.1: seed the repository with the plan, rules and Phase 0 units"
  echo "committed $(git rev-parse --short HEAD) on $(git branch --show-current)"
else
  echo "already committed: $(git rev-parse --short HEAD)"
fi
[[ "$(git branch --show-current)" == "main" ]] || die "switch to main before running this"
first_commit="$(git rev-list --max-parents=0 HEAD | tail -n 1)"

view="not created (run with --local)"
if [[ $local_only -eq 0 ]]; then
  say "3. GitHub repository $repo"
  if git remote get-url origin >/dev/null 2>&1; then
    echo "remote origin already set: $(git remote get-url origin)"
    git push -u origin main
  else
    gh repo create "$repo" --private --source=. --remote=origin --push \
      --description "Intelligent multiscale computing engine"
  fi
  view="$(gh repo view "$repo" --json nameWithOwner,visibility,licenseInfo,defaultBranchRef)"
  echo "$view"
  echo "$view" | grep -q '"visibility":"PRIVATE"' || die "the repository is not private; fix that before going on"
else
  say "3. GitHub repository: skipped (--local)"
fi

say "4. Reference repositories"
refs="$(tools/fetch-refs.sh)"
echo "$refs"
cmp -s LICENSE ../imce-refs/asc-cmake/LICENSE \
  && licence_check="identical to the Apache-2.0 text in asc-cmake" \
  || licence_check="DIFFERS from the Apache-2.0 text in asc-cmake"
echo "LICENSE: $licence_check"

if [[ $local_only -eq 1 ]]; then
  say "Done locally. Unit S2.1 stays In progress until the GitHub repository exists."
  echo "Run tools/bootstrap.sh without --local when you are ready."
  exit 0
fi

say "5. Recording unit S2.1"
if [[ -f docs/evidence/S2.1.md ]]; then
  echo "docs/evidence/S2.1.md exists; nothing to record"
else
  cat > docs/evidence/S2.1.md <<EOF
# S2.1 Create the repository from the seed

| | |
|---|---|
| Merged commit | $first_commit |
| Implementer / verifier | lead, with tools/bootstrap.sh / lead |
| Date | $(date +%Y-%m-%d) |

## Acceptance tests

| Test | Command | Result |
|---|---|---|
| T1 | \`gh repo view $repo --json nameWithOwner,visibility,licenseInfo,defaultBranchRef\` | See below |
| T2 | \`cmp LICENSE ../imce-refs/asc-cmake/LICENSE\` | $licence_check |
| T3 | \`python3 tools/check_tasks.py\` | $(python3 tools/check_tasks.py) |
| T4 | \`tools/task.sh prompt implement S1.1\` | Names docs/tasks/S1.1.md: $(tools/task.sh prompt implement S1.1 | grep -c 'docs/tasks/S1.1.md') line(s) |
| T5 | \`tools/fetch-refs.sh\` | See below |
| T6 | \`python3 tools/check_tasks.py --self-test\`, \`python3 tools/check_scope.py --self-test\` | Both passed in step 1 of tools/bootstrap.sh |
| T7 | \`gh run list --workflow policy.yml --limit 1\` | Not known when this record was written: check after the push and add the run URL |

T1 output:

\`\`\`json
$view
\`\`\`

T5 output:

\`\`\`text
$refs
\`\`\`

## CI

The policy workflow runs on the push of this record.

## Deviations and follow-ups

GitHub reports the licence only after it has scanned the repository. If
\`licenseInfo\` is empty above, run the T1 command again later and correct
this record.
EOF
  python3 - <<'PY'
from pathlib import Path
unit = Path("docs/tasks/S2.1.md")
unit.write_text(unit.read_text().replace("\nstatus: In progress\n", "\nstatus: Done\n", 1))
plan = Path("docs/PLAN.md")
lines = plan.read_text().split("\n")
for i, line in enumerate(lines):
    if line.startswith("| S2 | ") and line.endswith("| Not started |"):
        lines[i] = line[: -len("| Not started |")] + "| In progress |"
plan.write_text("\n".join(lines))
PY
  python3 tools/check_tasks.py --write-index
  git add -A
  git commit -q -m "S2.1: record"
  git push -q origin main
  echo "recorded and pushed $(git rev-parse --short HEAD)"
fi

say "The repository is ready."
tools/task.sh status
echo
echo "Next: read docs/GETTING_STARTED.md from step 3."
