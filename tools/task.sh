#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Run one work unit through the steps of PLAN.md section 9.1.
#
#   tools/task.sh status                        progress, what can start, what waits
#   tools/task.sh ready                         units that can start now
#   tools/task.sh workspace [DIR]               is it safe to switch or remove? exit 0 if so
#   tools/task.sh implement <ID> [claude opts]  check, branch, Claude Opus 5.5 implements
#   tools/task.sh commit <ID> "<summary>"       on the unit branch: check scope, commit
#   tools/task.sh review <ID> [codex opts]      Codex verifies the committed head, read-only
#   tools/task.sh record <ID> [claude opts]     after the merge: record branch, evidence record
#   tools/task.sh commit <ID>                   on the record branch: commit the record
#   tools/task.sh autopilot [N] [claude opts]   refused until S4.1 is Done (PLAN 9.2)
#   tools/task.sh autopilot --watched ID SHA    lead starts one supervised T9′ run
#   tools/task.sh self-test                     run the built-in tests
#
#   tools/task.sh start <ID>                    check and branch only, print the prompt
#   tools/task.sh prompt implement|review|record <ID>   print a prompt, change nothing
#
# The prompts carry no knowledge of their own. They point the assistant at
# the files in this repository (PLAN.md section 9.2, "No hidden context").
#
# IMCE_MODEL            model for implement and record (default: claude-opus-5-5)
# IMCE_PERMISSION_MODE  Claude Code permission mode (default: auto)
# IMCE_TASK_NOTE        one note from the lead, added to the prompt
# IMCE_FORCE=1          refused; checks apply to every caller
# IMCE_REPORTS          report folder outside the repository (default: ../imce-reports)
# IMCE_PREVIOUS_REVIEW  path of the previous review report: review only what it needs
#
# implement and record open a Claude Code session in auto mode: it does not
# ask before acting, and a classifier blocks what it judges risky. Options
# after the unit ID go to claude; add -p to run without a terminal.
set -euo pipefail

root="$(git rev-parse --show-toplevel 2>/dev/null ||
        git -C "$(dirname "${BASH_SOURCE[0]}")/.." rev-parse --show-toplevel)"
cd "$root"

model="${IMCE_MODEL:-claude-opus-5-5}"
permission_mode="${IMCE_PERMISSION_MODE:-auto}"

die() { echo "task.sh: $*" >&2; exit 2; }

usage() { sed -n '4,32p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 2; }

[[ "${IMCE_FORCE:-0}" != 1 ]] || die "IMCE_FORCE cannot override checks"

unit_file() {
  local id="$1"
  [[ "$id" =~ ^[A-Z][0-9]+\.[0-9]+$ ]] || die "not a unit ID: $id (expected a form like S3.2)"
  [[ -f "docs/tasks/$id.md" ]] || die "no unit file docs/tasks/$id.md"
}

front() { # front <ID> <key>: a scalar front matter value
  sed -n '2,/^---$/p' "docs/tasks/$1.md" | sed -n "s/^$2:[[:space:]]*//p" | head -n 1
}

slug() {
  front "$1" title | tr '[:upper:]' '[:lower:]' \
    | sed -e 's/[^a-z0-9]\{1,\}/-/g' -e 's/^-//' -e 's/-$//' \
    | cut -c1-40 | sed 's/-$//'
}

branch_name() { echo "$(echo "$1" | tr '[:upper:]' '[:lower:]')-$(slug "$1")"; }

current_branch() { git branch --show-current; }

open_branches() { # local unit branches whose unit is in flight (Done counts only once merged into main)
  local name id flying
  flying="$(in_flight_units)"
  while IFS= read -r name; do
    [[ "$name" =~ ^([a-z][0-9]+\.[0-9]+)- ]] || continue
    id="$(echo "${BASH_REMATCH[1]}" | tr '[:lower:]' '[:upper:]')"
    grep -qx "$id" <<<"$flying" && echo "$name"
  done < <(git branch --format='%(refname:short)')
  return 0
}

# The lead invokes only an independently installed, approved dispatcher on
# the host. Fetch its policy from the real origin. Candidate tools are data.
refresh_policy() {
  git fetch -q origin refs/heads/main:refs/remotes/origin/main || die "cannot fetch trusted main"
  policy_base="$(git --no-replace-objects rev-parse --verify 'refs/remotes/origin/main^{commit}')"
}

trusted_tasks() {
  git --no-replace-objects cat-file blob "$policy_base:tools/check_tasks.py" |
    python3 -I -S - --workspace "$root" "$@"
}

base_scope() (
  set -eu
  local id="$1" tmp fork_point
  fork_point="$(git --no-replace-objects merge-base "$policy_base" HEAD)" || exit 1
  tmp="$(mktemp -d)" || exit 1
  trap 'rm -rf -- "$tmp"' EXIT
  git --no-replace-objects cat-file blob "$policy_base:docs/tasks/$id.md" > "$tmp/unit" || exit 1
  git --no-replace-objects cat-file blob "$policy_base:tools/check_scope.py" > "$tmp/policy.py" || exit 1
  git --no-replace-objects diff --no-ext-diff --no-textconv --no-renames --name-only -z "$fork_point" > "$tmp/paths" || exit 1
  git ls-files --others --exclude-standard -z >> "$tmp/paths" || exit 1
  python3 -I -S - "$tmp" <<'PYTHON'
import os
from pathlib import Path
import runpy
import sys

data = Path(sys.argv[1])
policy = runpy.run_path(str(data / "policy.py"))
allowed = policy["unit_paths"](data / "unit")
paths = (os.fsdecode(p) for p in (data / "paths").read_bytes().split(b"\0") if p)
outside = sorted({p for p in paths if not policy["in_scope"](p, allowed)})
for path in outside:
    print(f"OUT OF SCOPE: {path!r}", file=sys.stderr)
sys.exit(1 if outside or not allowed else 0)
PYTHON
)

in_flight_units() { # unit IDs in flight: by status and by open unit branch (check_tasks.py)
  trusted_tasks --in-flight
}

reports_dir() { # shared by every workspace, outside the repository (ADR 0010)
  local dir="${IMCE_REPORTS:-$root/../imce-reports}"
  mkdir -p "$dir"
  (cd "$dir" && pwd)
}

report_path() { # report_path <ID> <step>
  echo "$(reports_dir)/$1-$2-$(date +%Y%m%d-%H%M%S).md"
}

review_report_path() { # review_report_path <ID> <head>: reserve <ID>-<short head>-review[-N].md, never reused
  local dir base n=2 path
  dir="$(reports_dir)"
  base="$dir/$1-$(git rev-parse --short=7 "$2")-review"
  path="$base.md"
  # noclobber creates the file with O_EXCL, so two overlapping reviews never get one name.
  until (set -o noclobber; : > "$path") 2>/dev/null; do
    [[ -e "$path" ]] || die "cannot create a report in $dir"
    path="$base-$n.md"; n=$((n + 1))
  done
  echo "$path"
}

report_verdict() { # report_verdict <report>: print its verdict, or fail unless it ends with exactly one
  local report="$1" count last
  count="$(grep -cE '^[[:space:]>*_#-]*VERDICT[[:space:]]*:' "$report" || true)"
  [[ "$count" != "0" ]] || die "no VERDICT line in $report"
  [[ "$count" == "1" ]] || die "$count VERDICT lines in $report; a report has exactly one"
  last="$(grep -v '^[[:space:]]*$' "$report" | tail -n 1 | sed 's/[[:space:]]*$//')"
  [[ "$last" =~ ^VERDICT:\ (accept|return)$ ]] \
    || die "the last line of $report is not its verdict; it must be \"VERDICT: accept\" or \"VERDICT: return\""
  echo "$last"
}

workspace_problems() { # workspace_problems [DIR]: one line per reason it is unsafe to switch or remove
  local dir="${1:-$root}" branch upstream ahead
  git -C "$dir" rev-parse --is-inside-work-tree >/dev/null 2>&1 || { echo "$dir is not a Git working tree"; return; }
  if [[ -n "$(git -C "$dir" status --porcelain)" ]]; then
    echo "uncommitted or untracked changes in $dir"
  fi
  branch="$(git -C "$dir" branch --show-current)"
  if [[ -z "$branch" ]]; then  # detached HEAD: safe only if a remote branch already holds it
    if [[ -z "$(git -C "$dir" for-each-ref --contains HEAD --count=1 refs/remotes)" ]]; then
      echo "detached HEAD at $(git -C "$dir" rev-parse --short HEAD) is not on any remote branch"
    fi
    return 0
  fi
  upstream="$(git -C "$dir" rev-parse --abbrev-ref --symbolic-full-name '@{upstream}' 2>/dev/null || true)"
  if [[ -n "$upstream" ]]; then
    ahead="$(git -C "$dir" rev-list --count "$upstream..HEAD")"
  elif git -C "$dir" rev-parse -q --verify origin/main >/dev/null; then
    ahead="$(git -C "$dir" rev-list --count origin/main..HEAD)"
  else
    ahead="$(git -C "$dir" rev-list --count HEAD)"
  fi
  if [[ "$ahead" != "0" ]]; then
    echo "branch $branch has $ahead commit(s) not pushed${upstream:+ to $upstream}"
  fi
}

require_safe_workspace() { # require_safe_workspace <what>: refuse on uncommitted or unpublished work
  local problems
  problems="$(workspace_problems)"
  if [[ -n "$problems" ]]; then
    echo "$problems" | sed 's/^/task.sh: /' >&2
    die "the workspace is not safe $1; commit, push or hand over first"
  fi
}

require_safe_switch() { # require_safe_switch <target branch>: refuse to leave unsafe work behind
  [[ "$(current_branch)" == "$1" ]] && return 0
  require_safe_workspace "to switch to $1"
}

implement_prompt() {
  local id="$1" report="$2"
  cat <<PROMPT
You are the implementer (PLAN.md section 9.1, step 2) of IMCE work unit $id.

1. Read AGENTS.md or CLAUDE.md, then docs/PLAN.md sections 0, 2, 5 and 9, then docs/AGENT_GUIDE.md.
2. Read docs/CODING_STANDARD.md and docs/DOCUMENTATION_STANDARD.md.
3. Read docs/tasks/$id.md completely, and every file it lists under Context.
4. If the unit has a Lead inputs section and an authorisation needed before the unit is missing, stop and report it.
5. Set "status: In progress" in docs/tasks/$id.md and regenerate the index with the approved worker or update its row as data. Never execute checkout helpers on the GPU host.
6. Write the acceptance tests first, from the unit file. Then implement exactly the Specification.
7. Create or change only the paths listed in the unit's front matter. Compare the paths to the trusted base specification. Run candidate scope checks only inside the approved worker.
8. Run every command under Acceptance tests in authorised disposable CI or an independently approved worker (ADR 0015 B) and keep the decisive output.
9. Do not commit, push, merge or tag. Leave the change in the working tree.
10. Set "status: In review" in docs/tasks/$id.md and regenerate the index with the approved worker or update its row as data. Never execute checkout helpers on the GPU host.
11. Write the report, in the format of docs/AGENT_GUIDE.md section 6, to $report (the folder is ignored by git), then print it and stop.

Until ADR 0015 is effective on trusted main, apply the effective base governance and any explicit lead mandate. If delegated under it, decide a technical question by evidence and record it as docs/decisions/0015-delegated-technical-decisions.md says. Stop and ask only for a matter the lead owns or a permission, with the decided plan and the command.
PROMPT
}

review_prompt() { # review_prompt <ID> <base> <head> [previous report]
  local id="$1" base="$2" head="$3" previous="${4:-}"
  cat <<PROMPT
You are the verifier (PLAN.md section 9.1, step 3) of IMCE work unit $id. You did not write this change. Change no files.

Base: $base
Head: $head

1. Read AGENTS.md, then docs/PLAN.md sections 2, 5 and 9, then docs/AGENT_GUIDE.md sections 7 and 13.
2. Read docs/CODING_STANDARD.md and docs/DOCUMENTATION_STANDARD.md.
3. Read docs/tasks/$id.md completely before you look at the change.
4. Read the change: "git diff $base $head". Review exactly this head; do not review uncommitted work.
Use system Git to inspect the full base..head diff and the trusted base specification (or exact planning mandate). Record the independent scope result. The dispatcher has not run any candidate scope checker.
5. Go through the seven checks of AGENT_GUIDE.md section 7 in order. Rerun every acceptance test you can, only in the approved worker at the stated commit, and say which you could not run.
   Verify each material technical decision of the change against its evidence; you are its independent reviewer (ADR 0015).
6. For each acceptance test, state whether its expected values come from the unit file, an exact solution or reference data, or from the implementation.
7. Write the report in the format of AGENT_GUIDE.md section 7: scope, verification performed, Critical, Important and Optional findings (each with a file and a line, what is wrong, and what the unit file or the standard requires instead), unverified items.
8. End with exactly one line: "VERDICT: accept" or "VERDICT: return".

Report only what you checked in this session. Do not repeat the implementer's claims as findings.
PROMPT
  if [[ -n "$previous" ]]; then
    local previous_head
    previous_head="$(sed -n 's/^| Head | `\([0-9a-f]\{40\}\)` |$/\1/p' "$previous" | head -n 1)"
    cat <<PROMPT

This is a re-review (AGENT_GUIDE.md section 7). The previous report is $previous${previous_head:+, at head $previous_head}.
Check each of its Critical findings first and say for each whether it is resolved. Then read the corrections${previous_head:+ ("git diff $previous_head $head")}, the mathematical and engineering interfaces they touch, and the regression checks. Review the whole change again only if the corrections change the architecture or the previous base no longer applies, and say why.
PROMPT
  fi
}

record_prompt() {
  local id="$1"
  cat <<PROMPT
You are recording IMCE work unit $id (PLAN.md section 9.1, step 7). The lead has merged it.

1. Read AGENTS.md or CLAUDE.md, docs/AGENT_GUIDE.md section 8, and docs/tasks/$id.md.
2. Find the merged commit of $id: git log --oneline --grep "^$id:" origin/main
3. Rerun every acceptance test that can run here, in the approved worker at the exact tested commit. Take the others from the saved reports in $(reports_dir)/, the pull request's comments and the CI runs, and say for each which it was.
4. Write docs/evidence/$id.md from docs/evidence/TEMPLATE.md. Record deviations from the unit file and follow-ups.
5. Set "status: Done" in docs/tasks/$id.md and regenerate the index with the approved worker or update its row as data. Never execute checkout helpers on the GPU host.
6. Update the Status of the unit's package in docs/PLAN.md section 8 as AGENT_GUIDE.md section 8 says. Change nothing else in PLAN.md.
7. Do not commit. End with the list of files you changed.

For S4.2 verify the watched PR, its independent review and the lead's positive T9′ acceptance against the source records.
If an acceptance test did not pass or has no evidence, keep the unit In review and its slot occupied. Report it instead.
PROMPT
}

note() {
  if [[ -n "${IMCE_TASK_NOTE:-}" ]]; then
    printf '\nNote from the lead for this session: %s\n' "$IMCE_TASK_NOTE"
  fi
}

run_claude() { # run_claude <prompt> [claude options]
  local prompt="$1"; shift
  claude --model "$model" --permission-mode "$permission_mode" "$@" "$prompt"
}

decision() { trusted_tasks --decision "$1"; }

autopilot_prompt() { # the body of the autopilot skill, with its argument filled in
  local limit="$1" skill=".claude/skills/autopilot/SKILL.md"
  [[ -f "$skill" ]] || die "missing $skill"
  awk 'seen >= 2 { print } /^---$/ { seen++ }' "$skill" | sed '/./,$!d' \
    | sed "s/\$ARGUMENTS units started/${limit} units started/"
}

start_unit() { # checks, then creates or switches to the unit branch
  local id="$1" branch
  trusted_tasks >/dev/null || die "tools/check_tasks.py reports problems; fix them first"
  # Resuming on the unit's own branch may find unfinished work; leaving any other
  # branch requires a clean tree and no unpushed commits (AGENT_GUIDE section 13).
  require_safe_switch "$(branch_name "$id")"
  trusted_tasks --can-start "$id" || die "refusing to start $id"
  branch="$(branch_name "$id")"
  # In flight: started and not yet validly recorded (AGENT_GUIDE section 3), that is
  # every unit In progress or In review plus every open unit branch of a unit not
  # Done or Cut. PLAN.md 9.2 allows two at most.
  local open
  open="$(in_flight_units | grep -v -x "$id" || true)"
  if [[ -n "$open" && "$(echo "$open" | wc -l)" -ge 2 ]]; then
    die "two units are already in flight ($(echo "$open" | tr '\n' ' ')); record one, delete merged branches, or ask the lead"
  fi
  if git show-ref --verify --quiet "refs/heads/$branch"; then
    git switch "$branch" >&2
  else
    # A second working tree sits on a detached HEAD at main; that is fine.
    if [[ "$(current_branch)" != "main" && "$(git rev-parse HEAD)" != "$(git rev-parse main)" \
          && "$(git rev-parse HEAD)" != "$(git rev-parse -q --verify origin/main || true)" ]]; then
      die "create the unit branch from main (you are on $(current_branch), not at main)"
    fi
    git switch -c "$branch" >&2
  fi
  reports_dir >/dev/null
}

record_branch() { echo "$(echo "$1" | tr '[:upper:]' '[:lower:]')-record"; }

commit_unit() { # commit_unit <ID> [summary]
  local id="$1"; shift
  local summary="$*" file outside=0
  trusted_tasks >/dev/null || die "tools/check_tasks.py reports problems; fix them first"
  [[ -n "$(git status --porcelain)" ]] || die "nothing to commit"
  if [[ "$(current_branch)" == "$(record_branch "$id")" ]]; then
    if [[ "$id" == S4.2 && "$(front "$id" status)" != Done ]]; then
      die "S4.2 stays In review until the accepted T9′ Record"
    fi
    # The record step: only the evidence, the unit status and the plan status.
    while IFS= read -r file; do
      case "$file" in
        "docs/evidence/$id.md"|"docs/tasks/$id.md"|docs/tasks/README.md|docs/PLAN.md) ;;
        *) echo "OUT OF SCOPE for a record: $file" >&2; outside=1 ;;
      esac
    done < <(git status --porcelain | cut -c4-)
    if [[ $outside -eq 1 ]]; then
      die "a record commit may only touch the evidence, the unit file, the index and PLAN.md"
    fi
    git add -A
    git commit -m "$id: record"
  elif [[ "$(current_branch)" == "main" ]]; then
    die "never commit on main; a record goes on $(record_branch "$id") (tools/task.sh record $id)"
  else
    [[ -n "$summary" ]] || die "give a summary: tools/task.sh commit $id \"<summary>\""
    if ! base_scope "$id"; then
      die "the change leaves the paths of $id"
    fi
    git add -A
    git commit -m "$id: $summary"
  fi
}

self_test() { # throw-away repositories with stand-ins for codex and gh on PATH
  local tmp failures=0 out status
  tmp="$(mktemp -d)"
  trap 'rm -rf "$tmp"' RETURN
  check() { # check <label> <wanted exit> <fragment or ""> <command...>
    local label="$1" want="$2" fragment="$3"; shift 3
    set +e; out="$("$@" 2>&1)"; status=$?; set -e
    if [[ "$status" == "$want" && ( -z "$fragment" || "$out" == *"$fragment"* ) ]]; then
      echo "ok   $label"
    else
      echo "FAIL $label (exit $status, wanted $want${fragment:+ and \"$fragment\"}): $out"
      failures=$((failures + 1))
    fi
  }
  mkdir -p "$tmp/bin" "$tmp/reports"
  cat > "$tmp/bin/codex" <<'STANDIN'
#!/usr/bin/env bash
# Stand-in: read the prompt, write a report to the --output-last-message file.
out=""; while [[ $# -gt 0 ]]; do [[ "$1" == "--output-last-message" ]] && out="$2"; shift; done
prompt="$(cat)"
sleep "${CODEX_STANDIN_SLEEP:-0}"
printf 'Scope: %s\n\n%b\n' "$(grep -c '' <<<"$prompt") prompt lines" "${CODEX_STANDIN_VERDICT-VERDICT: accept}" > "$out"
STANDIN
  printf '#!/usr/bin/env bash\nexit 1\n' > "$tmp/bin/gh"
  # Stand-in for claude: count the sessions it was asked to start.
  cat > "$tmp/bin/claude" <<'STANDIN'
#!/usr/bin/env bash
echo call >> "$IMCE_REPORTS/../claude.calls"
printf '%s\n' "${!#}" > "$IMCE_REPORTS/../last-prompt"
echo "claude stand-in"
STANDIN
  chmod +x "$tmp/bin/codex" "$tmp/bin/gh" "$tmp/bin/claude"
  git init -q --bare -b main "$tmp/origin.git"
  git init -q -b main "$tmp/ws"
  git -C "$root" ls-files -z | (cd "$root" && xargs -0 cp --parents -t "$tmp/ws")
  cp "$root/tools/task.sh" "$root/tools/check_tasks.py" "$tmp/ws/tools/"
  git -C "$tmp/ws" config user.name t && git -C "$tmp/ws" config user.email t@example.invalid
  local g=(git -C "$tmp/ws")
  "${g[@]}" add -A && "${g[@]}" commit -q -m "base"
  "${g[@]}" remote add origin "$tmp/origin.git" && "${g[@]}" push -q -u origin main
  cd "$tmp/ws"
  local t=(env PATH="$tmp/bin:$PATH" IMCE_REPORTS="$tmp/reports" "$tmp/ws/tools/task.sh")

  check "clean pushed workspace is safe" 0 "safe to switch" "${t[@]}" workspace
  echo change >> "$tmp/ws/README.md"
  check "uncommitted change is not safe" 1 "uncommitted" "${t[@]}" workspace
  check "start refuses with uncommitted work" 2 "not safe to switch" "${t[@]}" start S1.3
  check "review refuses uncommitted work" 2 "commit first" "${t[@]}" review S0.2
  "${g[@]}" switch -q -c s0.2-x && "${g[@]}" commit -q -am "S0.2: local"
  check "unpushed commit is not safe" 1 "not pushed" "${t[@]}" workspace
  check "start refuses with unpushed commits" 2 "not pushed" "${t[@]}" start S1.3
  check "record refuses with unpushed commits" 2 "not pushed" "${t[@]}" record S0.2
  check "workspace checks another folder" 1 "not pushed" "${t[@]}" workspace "$tmp/ws"
  # A candidate checker must never be invoked to prepare a review.
  echo "open('$tmp/checkout-checker-ran', 'w').close()" > "$tmp/ws/tools/check_scope.py"
  "${g[@]}" commit -q -am "S0.2: scope fixture"
  # Both policy helpers in the checkout may be candidate code. Check through
  # production entry points with an actual out-of-scope change.
  echo "open('$tmp/checkout-checker-ran', 'w').close()" > "$tmp/ws/tools/check_tasks.py"
  check "status uses approved checker bytes" 0 "In flight" "${t[@]}" status
  echo "outside" > "$tmp/ws/LICENSE"
  check "commit reports the out-of-scope licence path" 2 "OUT OF SCOPE: 'LICENSE'" "${t[@]}" commit S0.2 bad
  check "neither candidate checker ran" 0 "" test ! -e "$tmp/checkout-checker-ran"
  "${g[@]}" restore tools/check_tasks.py LICENSE
  check "review names base and head" 0 "VERDICT: accept" "${t[@]}" review S0.2
  check "review leaves candidate checker inert" 0 "" test ! -e "$tmp/checkout-checker-ran"
  local head short first second
  head="$("${g[@]}" rev-parse HEAD)"; short="${head:0:7}"
  first="$tmp/reports/S0.2-$short-review.md"; second="$tmp/reports/S0.2-$short-review-2.md"
  check "report carries the head SHA" 0 "$head" cat "$first"
  check "report carries the base SHA" 0 "$("${g[@]}" rev-parse origin/main)" cat "$first"
  check "a second review keeps the first report" 0 "VERDICT: accept" "${t[@]}" review S0.2
  check "the second report has its own name" 0 "$head" cat "$second"
  check "re-review names the previous head" 0 "at head $head" \
    env IMCE_PREVIOUS_REVIEW="$first" "${t[@]}" prompt review S0.2
  check "missing verdict fails" 2 "no VERDICT line" env CODEX_STANDIN_VERDICT="" "${t[@]}" review S0.2
  check "the autopilot is paused until S4.1 is Done" 2 "paused" \
    bash -c "cd '$tmp/ws' && git switch -q main && '$tmp/ws/tools/task.sh' autopilot 1"
  check "commit on main is refused" 2 "never commit on main" \
    bash -c "cd '$tmp/ws' && git switch -q main && echo y >> README.md && '$tmp/ws/tools/task.sh' commit S0.2 x"
  "${g[@]}" restore README.md

  # A report ends with exactly one verdict (AGENT_GUIDE section 7).
  check "an earlier verdict before an unfinished ending fails" 2 "is not its verdict" \
    env CODEX_STANDIN_VERDICT='VERDICT: accept\n\nCurrent review incomplete.' "${t[@]}" review S0.2
  check "two verdicts fail" 2 "2 VERDICT lines" \
    env CODEX_STANDIN_VERDICT='VERDICT: accept\nVERDICT: return' "${t[@]}" review S0.2
  check "an invalid verdict fails" 2 "is not its verdict" \
    env CODEX_STANDIN_VERDICT='VERDICT: maybe' "${t[@]}" review S0.2
  check "a final verdict followed by blank lines passes" 0 "VERDICT: return" \
    env CODEX_STANDIN_VERDICT='VERDICT: return\n\n' "${t[@]}" review S0.2

  # Two reviews of one head that overlap keep two reports.
  local before after s1=0 s2=0 p1 p2
  short="$("${g[@]}" rev-parse --short=7 HEAD)"
  before="$(find "$tmp/reports" -name "S0.2-$short-review*.md" | wc -l)"
  env CODEX_STANDIN_SLEEP=1 "${t[@]}" review S0.2 > "$tmp/review-1.out" 2>&1 & p1=$!
  env CODEX_STANDIN_SLEEP=1 "${t[@]}" review S0.2 > "$tmp/review-2.out" 2>&1 & p2=$!
  wait "$p1" || s1=$?
  wait "$p2" || s2=$?
  after="$(find "$tmp/reports" -name "S0.2-$short-review*.md" | wc -l)"
  check "overlapping reviews both succeed" 0 "" test "$s1$s2" = 00
  check "overlapping reviews keep both reports" 0 "" test "$after" -eq $((before + 2))

  # The Record lifecycle through the dispatcher. The Records of S0.1 and S1.1
  # are merged, so S0.2 and S4.2 remain in flight.
  calls() { cat "$tmp/claude.calls" 2>/dev/null | wc -l; }
  local id
  mkdir -p "$tmp/ws/docs/evidence"
  for id in S0.1 S1.1; do
    sed -i 's/^status: .*/status: Done/' "$tmp/ws/docs/tasks/$id.md"
    echo "# $id evidence" > "$tmp/ws/docs/evidence/$id.md"
  done
  (cd "$tmp/ws" && python3 tools/check_tasks.py --write-index >/dev/null)
  "${g[@]}" add -A && "${g[@]}" commit -q -m "S0.1, S1.1: records" && "${g[@]}" push -q origin main
  check "the record prompt names step 7" 0 "step 7" "${t[@]}" prompt record S0.2
  check "record starts from a clean main" 0 "claude stand-in" "${t[@]}" record S0.2
  check "record is on its record branch" 0 "s0.2-record" "${g[@]}" branch --show-current
  echo "draft" >> "$tmp/ws/docs/tasks/S0.2.md"
  check "record refuses a dirty record branch" 2 "uncommitted" "${t[@]}" record S0.2
  "${g[@]}" commit -q -am "S0.2: record draft"
  check "record refuses an unpushed record branch" 2 "not pushed" "${t[@]}" record S0.2
  check "no assistant starts on an unsafe record branch" 0 "" test "$(calls)" -eq 1
  "${g[@]}" push -q -u origin s0.2-record
  check "record resumes on a clean published record branch" 0 "claude stand-in" "${t[@]}" record S0.2
  check "the resumed record starts the assistant" 0 "" test "$(calls)" -eq 2

  # A record commit takes only the record files; main takes none.
  sed -i 's/^status: .*/status: Done/' "$tmp/ws/docs/tasks/S0.2.md"
  echo "# S0.2 evidence" > "$tmp/ws/docs/evidence/S0.2.md"
  (cd "$tmp/ws" && python3 tools/check_tasks.py --write-index >/dev/null)
  echo "extra" > "$tmp/ws/tools/extra.txt"
  check "a record commit refuses another file" 2 "OUT OF SCOPE for a record: tools/extra.txt" \
    "${t[@]}" commit S0.2
  rm "$tmp/ws/tools/extra.txt"
  check "a record commit takes the record files" 0 "S0.2: record" "${t[@]}" commit S0.2
  "${g[@]}" push -q

  # The Record is published but not merged: S0.2 still holds its slot.
  check "a pending Record keeps its unit in flight" 0 "S0.2" \
    bash -c "cd '$tmp/ws' && python3 tools/check_tasks.py --in-flight"
  check "status shows the pending Record" 0 "S0.2  Done, Record not merged" "${t[@]}" status
  check "ready lists nothing while the Record is pending" 0 "" \
    bash -c "cd '$tmp/ws' && ! python3 tools/check_tasks.py --ready | grep -q '^S1.3 '"
  check "start refuses a third unit while the Record is pending" 2 "already in flight (S0.2, S4.2)" \
    "${t[@]}" start S1.3
  "${g[@]}" switch -q --detach origin/s0.2-record
  check "a checkout of the remote Record branch keeps the unit in flight" 0 "S0.2" \
    bash -c "cd '$tmp/ws' && python3 tools/check_tasks.py --in-flight"

  # The lead merges the Record: the slot is released.
  "${g[@]}" push -q origin refs/remotes/origin/s0.2-record:refs/heads/main
  "${g[@]}" fetch -q origin && "${g[@]}" switch -q main && "${g[@]}" merge -q --ff-only origin/main
  check "the merged Record releases the slot" 0 "" \
    bash -c "cd '$tmp/ws' && python3 tools/check_tasks.py --can-start S1.3"
  check "start admits the next unit after the merge" 0 "You are the implementer" "${t[@]}" start S1.3

  # A detached HEAD is safe only if a remote branch contains it.
  "${g[@]}" switch -q --detach origin/main
  check "a published detached HEAD is safe" 0 "safe to switch" "${t[@]}" workspace
  "${g[@]}" commit -q --allow-empty -m "detached work"
  check "an unpublished detached HEAD is not safe" 1 "not on any remote branch" "${t[@]}" workspace

  # Model the lead's main checkout and a detached development checkout in
  # the disposable test repository. Publish the decision and Record fixtures.
  "${g[@]}" switch -q main
  sed -i 's/^| Status | Proposed |/| Status | Accepted on merge |/' \
    docs/decisions/{0012-hybrid-execution,0015-delegated-technical-decisions}.md
  echo '| Status | Accepted on merge |' > docs/decisions/0003-fixture.md
  "${g[@]}" add docs/decisions && "${g[@]}" commit -qm decisions && "${g[@]}" push -q
  local prior watched
  prior="$("${g[@]}" rev-parse HEAD)"
  sed -i '/^hold:/d' docs/tasks/S0.3.md
  for id in S0.3 S1.2 S2.2 S3.1 S4.1; do
    sed -i 's/^status: .*/status: Done/' "docs/tasks/$id.md"
    echo "# $id fixture Record" > "docs/evidence/$id.md"
  done
  python3 tools/check_tasks.py --write-index >/dev/null
  "${g[@]}" add -A && "${g[@]}" commit -qm records && "${g[@]}" push -q
  watched="$("${g[@]}" rev-parse HEAD)"
  "${g[@]}" worktree add -q --detach "$tmp/imce-dev" "$prior"
  cd "$tmp/imce-dev"
  local watch=(autopilot --watched S3.2 "$watched")
  before="$(calls)"
  check "stale development checkout refuses T9′" 2 "fetched main" "${t[@]}" "${watch[@]}"
  git switch -q --detach "$watched"
  check "T9′ refuses a stale authorisation SHA" 2 "named SHA" "${t[@]}" autopilot --watched S3.2 "$prior"
  git switch -qc notes-watch
  check "T9′ refuses an attached branch at the same SHA" 2 "detached" "${t[@]}" "${watch[@]}"
  git switch -q --detach "$watched"
  touch dirty
  check "T9′ refuses a dirty checkout" 2 "not clean" "${t[@]}" "${watch[@]}"
  rm dirty
  check "T9′ refuses the extra in-flight branch" 2 "sole in-flight unit" "${t[@]}" "${watch[@]}"
  git branch -m "$(branch_name S1.3)" notes-prior
  check "ordinary run waits for accepted T9′ Record" 2 "watched run" "${t[@]}" autopilot 1
  check "T9′ refuses an ineligible unit" 2 "ready" "${t[@]}" autopilot --watched S3.3 "$watched"
  check "no refused run launched an assistant" 0 "" test "$(calls)" -eq "$before"
  check "one watched run at exact published SHA" 0 "claude stand-in" "${t[@]}" "${watch[@]}"
  check "T9′ launches once" 0 "" test "$(calls)" -eq "$((before + 1))"
  check "watched prompt names only the authorised unit" 0 "Start only S3.2" cat "$tmp/last-prompt"
  check "watched limit is one" 0 "Limit for this run: 1 units started" cat "$tmp/last-prompt"
  check "lead checkout stays on main" 0 main "${g[@]}" branch --show-current
  check "lead main stays at published SHA" 0 "$watched" "${g[@]}" rev-parse HEAD

  [[ "$failures" == 0 ]] && echo "self-test passed" || { echo "self-test FAILED"; return 1; }
}

[[ $# -ge 1 ]] || usage
command="$1"; shift

case "$command" in
  status|ready|start|implement|commit|autopilot|review) refresh_policy ;;
  prompt) if [[ ${1:-} == review ]]; then refresh_policy; fi ;;
esac

case "$command" in
  status)
    trusted_tasks --status
    echo
    echo "Units in flight (by status or open unit branch; at most two):"
    open="$(in_flight_units)"
    if [[ -n "$open" ]]; then echo "$open" | sed 's/^/  /'; else echo "  none"; fi
    echo "Open unit branches:"
    open="$(open_branches)"
    if [[ -n "$open" ]]; then echo "$open" | sed 's/^/  /'; else echo "  none"; fi
    ;;
  ready)
    trusted_tasks --ready
    ;;
  prompt)
    [[ $# -eq 2 ]] || usage
    unit_file "$2"
    case "$1" in
      implement) implement_prompt "$2" "$(report_path "$2" implement)" ;;
      review)
        git --no-replace-objects merge-base --is-ancestor "$policy_base" HEAD || die "review requires the current base"
        review_prompt "$2" "$policy_base" \
          "$(git rev-parse HEAD)" "${IMCE_PREVIOUS_REVIEW:-}"
        ;;
      record) record_prompt "$2" ;;
      *) usage ;;
    esac
    note
    ;;
  start)
    [[ $# -eq 1 ]] || usage
    unit_file "$1"
    start_unit "$1"
    implement_prompt "$1" "$(report_path "$1" implement)"
    note
    ;;
  implement)
    [[ $# -ge 1 ]] || usage
    id="$1"; shift
    unit_file "$id"
    start_unit "$id"
    report="$(report_path "$id" implement)"
    run_claude "$(implement_prompt "$id" "$report"; note)" "$@"
    echo "task.sh: the report should be in $report" >&2
    ;;
  commit)
    [[ $# -ge 1 ]] || usage
    id="$1"; shift
    unit_file "$id"
    commit_unit "$id" "$@"
    ;;
  review)
    [[ $# -ge 1 ]] || usage
    id="$1"; shift
    unit_file "$id"
    # A review binds to a committed head and its base (ADR 0010).
    [[ -z "$(git status --porcelain)" ]] || die "commit first: a review binds to a committed head"
    head="$(git rev-parse HEAD)"
    base="$policy_base"
    git --no-replace-objects merge-base --is-ancestor "$base" "$head" || die "review requires the current base"
    previous="${IMCE_PREVIOUS_REVIEW:-}"
    [[ -z "$previous" || -f "$previous" ]] || die "no previous review report $previous"
    pr="$(gh pr view --json number --jq .number 2>/dev/null || true)"
    report="$(review_report_path "$id" "$head")"
    body="$(mktemp)"
    codex_status=0
    { review_prompt "$id" "$base" "$head" "$previous"; note; } \
      | codex exec --sandbox read-only --cd "$root" --output-last-message "$body" "$@" - || codex_status=$?
    {
      echo "# Review of $id at ${head:0:7}"
      echo
      echo "| | |"
      echo "|---|---|"
      echo "| Repository | $(git remote get-url origin 2>/dev/null || echo "$root") |"
      echo "| Unit | $id |"
      echo "| Pull request | ${pr:-none} |"
      echo "| Base | \`$base\` |"
      echo "| Head | \`$head\` |"
      echo "| Reviewer | codex (codex exec, read-only sandbox) |"
      echo "| Date | $(date -u +%Y-%m-%dT%H:%MZ) |"
      echo "| Scope | ${previous:+re-review after $previous}${previous:-full change base..head} |"
      echo
      cat "$body"
    } > "$report"
    rm -f "$body"
    echo "task.sh: report saved to $report" >&2
    [[ "$codex_status" == 0 ]] || die "codex exited with $codex_status; $report has no valid review"
    report_verdict "$report"
    ;;
  autopilot)
    state="$(decision 0008)"
    [[ "$state" == "Accepted" ]] || die "decision 0008 (autonomous runs) is $state; the lead must accept it first"
    [[ "$(git rev-parse HEAD)" == "$policy_base" ]] || die "start at the exact fetched main commit"
    [[ -z "$(git status --porcelain)" ]] || die "the working tree is not clean"
    [[ "$(front S4.1 status)" == "Done" ]] \
      || die "the autopilot is paused (PLAN 9.2) until S4.1 is Done and the lead has accepted a watched run"
    trusted_tasks >/dev/null || die "tools/check_tasks.py reports problems; fix them first"
    watched_note=""
    if [[ ${1:-} == --watched ]]; then
      [[ $# == 3 ]] || die "T9′ requires --watched UNIT FULL_MAIN_SHA"
      [[ -z "$(current_branch)" ]] || die "T9′ needs a detached development checkout"
      [[ "$(git rev-parse --absolute-git-dir)" != "$(git rev-parse --path-format=absolute --git-common-dir)" ]] \
        || die "T9′ needs the linked development checkout"
      [[ "$3" == "$policy_base" ]] || die "the named SHA must equal fetched main"
      [[ "$(decision 0015)" == Accepted ]] || die "T9′ needs effective ADR 0015"
      [[ "$(front S4.2 status)" == "In review" && "$(in_flight_units)" == S4.2 ]] \
        || die "T9′ requires S4.2 as the sole in-flight unit"
      unit_file "$2"
      [[ "$(front "$2" status)" == "Not started" ]] && trusted_tasks --can-start "$2" \
        || die "the watched unit must be ready"
      watched_note="Lead-watched T9′ at $policy_base. Start only $2. Leave S4.2 In review."
      limit=1
      shift 3
    else
      [[ "$(front S4.2 status)" == Done ]] || die "unattended runs require the accepted watched run Record"
      [[ -z "$(current_branch)" || "$(current_branch)" == main ]] || die "start at main or its detached commit"
      limit="no fixed number of"
      if [[ $# -ge 1 && "$1" =~ ^[0-9]+$ ]]; then limit="$1"; shift; fi
    fi
    reports_dir >/dev/null
    run_claude "$(autopilot_prompt "$limit"; echo "$watched_note"; note)" "$@"
    ;;
  record)
    [[ $# -ge 1 ]] || usage
    id="$1"; shift
    unit_file "$id"
    # A record is its own pull request from a branch at the fetched main (ADR 0010).
    # The workspace check applies at every entry, on the record branch too
    # (AGENT_GUIDE section 13): no assistant starts on unsafe work.
    branch="$(record_branch "$id")"
    require_safe_workspace "to record $id on $(current_branch || true)"
    if [[ "$(current_branch)" != "$branch" ]]; then
      if git show-ref --verify --quiet "refs/heads/$branch"; then
        git switch "$branch" >&2
      else
        git fetch -q origin main || die "cannot fetch origin main"
        git switch --no-track -c "$branch" origin/main >&2
      fi
      require_safe_workspace "to record $id on $branch"
    fi
    run_claude "$(record_prompt "$id"; note)" "$@"
    ;;
  workspace)
    [[ $# -le 1 ]] || usage
    problems="$(workspace_problems "${1:-$root}")"
    dir="${1:-$root}"
    where="$(git -C "$dir" branch --show-current 2>/dev/null || true)"
    echo "Workspace $dir: ${where:-detached HEAD} at $(git -C "$dir" rev-parse --short HEAD 2>/dev/null || true)"
    if [[ -n "$problems" ]]; then
      echo "$problems" | sed 's/^/  not safe: /'
      exit 1
    fi
    echo "  safe to switch branches or remove"
    ;;
  self-test)
    self_test
    ;;
  *)
    usage
    ;;
esac
