#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Run one work unit through the five steps of PLAN.md section 9.1.
#
#   tools/task.sh status                        progress, what can start, what waits
#   tools/task.sh ready                         units that can start now
#   tools/task.sh implement <ID> [claude opts]  check, branch, Claude Opus 5.5 implements
#   tools/task.sh commit <ID> "<summary>"       on the unit branch: check scope, commit
#   tools/task.sh review <ID> [codex opts]      Codex verifies, read-only
#   tools/task.sh record <ID> [claude opts]     on main after the merge: evidence record
#   tools/task.sh commit <ID>                   on main: commit the record
#   tools/task.sh autopilot [N] [claude opts]   Claude and Codex run units by themselves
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
# IMCE_FORCE=1          start or commit although a check refuses
#
# implement and record open a Claude Code session in auto mode: it does not
# ask before acting, and a classifier blocks what it judges risky. Options
# after the unit ID go to claude; add -p to run without a terminal.
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"

model="${IMCE_MODEL:-claude-opus-5-5}"
permission_mode="${IMCE_PERMISSION_MODE:-auto}"

die() { echo "task.sh: $*" >&2; exit 2; }

usage() { sed -n '4,29p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 2; }

forced() { [[ "${IMCE_FORCE:-0}" == "1" ]]; }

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

open_branches() { # local unit branches whose unit is not Done or Cut yet
  local name id status
  while IFS= read -r name; do
    [[ "$name" =~ ^([a-z][0-9]+\.[0-9]+)- ]] || continue
    id="$(echo "${BASH_REMATCH[1]}" | tr '[:lower:]' '[:upper:]')"
    [[ -f "docs/tasks/$id.md" ]] || continue
    status="$(front "$id" status)"
    [[ "$status" == "Done" || "$status" == "Cut" ]] || echo "$name"
  done < <(git branch --format='%(refname:short)')
}

in_flight_units() { # unit IDs in flight: by status, and by open unit branch
  {
    python3 tools/check_tasks.py --in-flight
    open_branches | sed -E 's/^([a-z][0-9]+\.[0-9]+)-.*/\1/' | tr '[:lower:]' '[:upper:]'
  } | sort -u
}

report_path() { # report_path <ID> <step>
  echo ".imce/reports/$1-$2-$(date +%Y%m%d-%H%M%S).md"
}

implement_prompt() {
  local id="$1" report="$2"
  cat <<PROMPT
You are the implementer (PLAN.md section 9.1, step 2) of IMCE work unit $id.

1. Read AGENTS.md or CLAUDE.md, then docs/PLAN.md sections 0, 2, 5 and 9, then docs/AGENT_GUIDE.md.
2. Read docs/CODING_STANDARD.md and docs/DOCUMENTATION_STANDARD.md.
3. Read docs/tasks/$id.md completely, and every file it lists under Context.
4. If the unit has a Lead inputs section and an input needed before the unit is missing, stop and report it.
5. Set "status: In progress" in docs/tasks/$id.md and run: python3 tools/check_tasks.py --write-index
6. Write the acceptance tests first, from the unit file. Then implement exactly the Specification.
7. Create or change only the paths listed in the unit's front matter. Check with: python3 tools/check_scope.py $id
8. Run every command under Acceptance tests and keep the decisive output.
9. Do not commit, push, merge or tag. Leave the change in the working tree.
10. Set "status: In review" in docs/tasks/$id.md and run: python3 tools/check_tasks.py --write-index
11. Write the report, in the format of docs/AGENT_GUIDE.md section 6, to $report (the folder is ignored by git), then print it and stop.

If the unit is ambiguous, contradicts the plan, or needs a decision that belongs to the lead, stop and ask instead of choosing.
PROMPT
}

review_prompt() {
  local id="$1"
  cat <<PROMPT
You are the verifier (PLAN.md section 9.1, step 3) of IMCE work unit $id. You did not write this change. Change no files.

1. Read AGENTS.md, then docs/PLAN.md sections 2, 5 and 9, then docs/AGENT_GUIDE.md section 7.
2. Read docs/CODING_STANDARD.md and docs/DOCUMENTATION_STANDARD.md.
3. Read docs/tasks/$id.md completely before you look at the change.
4. Read the change: run "git status --short" and "git diff main...HEAD", and "git diff" for uncommitted work.
5. Go through the six checks of AGENT_GUIDE.md section 7 in order. Rerun every acceptance test that can run in a read-only session, and say which you could not run.
6. For each acceptance test, state whether its expected values come from the unit file, an exact solution or reference data, or from the implementation.
7. List findings by severity. Give each a file and a line, what is wrong, and what the unit file or the standard requires instead.
8. End with exactly one line: "VERDICT: accept" or "VERDICT: return".

Report only what you checked in this session. Do not repeat the implementer's claims as findings.
PROMPT
}

record_prompt() {
  local id="$1"
  cat <<PROMPT
You are recording IMCE work unit $id (PLAN.md section 9.1, step 5). The lead has merged it.

1. Read AGENTS.md or CLAUDE.md, docs/AGENT_GUIDE.md section 8, and docs/tasks/$id.md.
2. Find the merged commit of $id on main: git log --oneline --grep "^$id:" main
3. Rerun every acceptance test that can run here. Take the others from the saved reports in .imce/reports/ and from the CI runs, and say for each which it was.
4. Write docs/evidence/$id.md from docs/evidence/TEMPLATE.md. Record deviations from the unit file and follow-ups.
5. Set "status: Done" in docs/tasks/$id.md and run: python3 tools/check_tasks.py --write-index
6. Update the Status of the unit's package in docs/PLAN.md section 8 as AGENT_GUIDE.md section 8 says. Change nothing else in PLAN.md.
7. Do not commit. End with the list of files you changed.

If an acceptance test did not pass or has no evidence, do not set Done. Report it instead.
PROMPT
}

note() {
  if [[ -n "${IMCE_TASK_NOTE:-}" ]]; then
    printf '\nNote from the lead for this session: %s\n' "$IMCE_TASK_NOTE"
  fi
}

scope_note() { # the result of the scope check, for the verifier
  local id="$1" result
  result="$(python3 tools/check_scope.py "$id" 2>&1 || true)"
  printf '\nScope check by tools/check_scope.py before this session:\n%s\n' "$result"
}

run_claude() { # run_claude <prompt> [claude options]
  local prompt="$1"; shift
  claude --model "$model" --permission-mode "$permission_mode" "$@" "$prompt"
}

decision() { # decision <NNNN>: the status of a decision record
  python3 -c "import sys; sys.path.insert(0, 'tools'); import check_tasks as c; print(c.decision_status(c.ROOT, sys.argv[1]))" "$1"
}

autopilot_prompt() { # the body of the autopilot skill, with its argument filled in
  local limit="$1" skill=".claude/skills/autopilot/SKILL.md"
  [[ -f "$skill" ]] || die "missing $skill"
  awk 'seen >= 2 { print } /^---$/ { seen++ }' "$skill" | sed '/./,$!d' \
    | sed "s/\$ARGUMENTS units started/${limit} units started/"
}

start_unit() { # checks, then creates or switches to the unit branch
  local id="$1" branch
  python3 tools/check_tasks.py >/dev/null || die "tools/check_tasks.py reports problems; fix them first"
  # Resuming on the unit's own branch may find unfinished work; anywhere else the tree must be clean.
  if [[ "$(current_branch)" != "$(branch_name "$id")" && -n "$(git status --porcelain)" ]]; then
    die "the working tree is not clean; commit or stash first"
  fi
  if ! python3 tools/check_tasks.py --can-start "$id"; then
    forced || die "refusing to start $id (set IMCE_FORCE=1 to start anyway)"
    echo "task.sh: starting $id although the check refuses, because IMCE_FORCE=1" >&2
  fi
  branch="$(branch_name "$id")"
  # In flight: started and not yet validly recorded (AGENT_GUIDE section 3), that is
  # every unit In progress or In review plus every open unit branch of a unit not
  # Done or Cut. PLAN.md 9.2 allows two at most.
  local open
  open="$(in_flight_units | grep -v -x "$id" || true)"
  if [[ -n "$open" && "$(echo "$open" | wc -l)" -ge 2 ]] && ! forced; then
    die "two units are already in flight ($(echo "$open" | tr '\n' ' ')); record one, delete merged branches, or ask the lead"
  fi
  if git show-ref --verify --quiet "refs/heads/$branch"; then
    git switch "$branch" >&2
  else
    # A second working tree sits on a detached HEAD at main; that is fine.
    if [[ "$(current_branch)" != "main" && "$(git rev-parse HEAD)" != "$(git rev-parse main)" \
          && "$(git rev-parse HEAD)" != "$(git rev-parse -q --verify origin/main || true)" ]] && ! forced; then
      die "create the unit branch from main (you are on $(current_branch), not at main)"
    fi
    git switch -c "$branch" >&2
  fi
  mkdir -p .imce/reports
}

commit_unit() { # commit_unit <ID> [summary]
  local id="$1"; shift
  local summary="$*" file outside=0
  python3 tools/check_tasks.py >/dev/null || die "tools/check_tasks.py reports problems; fix them first"
  [[ -n "$(git status --porcelain)" ]] || die "nothing to commit"
  if [[ "$(current_branch)" == "main" ]]; then
    # The record step: only the evidence, the unit status and the plan status.
    while IFS= read -r file; do
      case "$file" in
        "docs/evidence/$id.md"|"docs/tasks/$id.md"|docs/tasks/README.md|docs/PLAN.md) ;;
        *) echo "OUT OF SCOPE for a record: $file" >&2; outside=1 ;;
      esac
    done < <(git status --porcelain | cut -c4-)
    if [[ $outside -eq 1 ]] && ! forced; then
      die "a record commit on main may only touch the evidence, the unit file, the index and PLAN.md"
    fi
    git add -A
    git commit -m "$id: record"
  else
    [[ -n "$summary" ]] || die "give a summary: tools/task.sh commit $id \"<summary>\""
    if ! python3 tools/check_scope.py "$id"; then
      forced || die "the change leaves the paths of $id (set IMCE_FORCE=1 to commit anyway)"
    fi
    git add -A
    git commit -m "$id: $summary"
  fi
}

[[ $# -ge 1 ]] || usage
command="$1"; shift

case "$command" in
  status)
    python3 tools/check_tasks.py --status
    echo
    echo "Units in flight (by status or open unit branch; at most two):"
    open="$(in_flight_units)"
    if [[ -n "$open" ]]; then echo "$open" | sed 's/^/  /'; else echo "  none"; fi
    echo "Open unit branches:"
    open="$(open_branches)"
    if [[ -n "$open" ]]; then echo "$open" | sed 's/^/  /'; else echo "  none"; fi
    ;;
  ready)
    exec python3 tools/check_tasks.py --ready
    ;;
  prompt)
    [[ $# -eq 2 ]] || usage
    unit_file "$2"
    case "$1" in
      implement) implement_prompt "$2" "$(report_path "$2" implement)" ;;
      review) review_prompt "$2" ;;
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
    mkdir -p .imce/reports
    report="$(report_path "$id" review)"
    { review_prompt "$id"; scope_note "$id"; note; } | codex exec -o "$report" "$@" -
    echo "task.sh: report saved to $report" >&2
    if [[ -f "$report" ]]; then
      grep -E '^VERDICT: (accept|return)$' "$report" | tail -n 1 || echo "task.sh: no VERDICT line in $report" >&2
    fi
    ;;
  autopilot)
    limit="no fixed number of"
    if [[ $# -ge 1 && "$1" =~ ^[0-9]+$ ]]; then limit="$1"; shift; fi
    state="$(decision 0008)"
    [[ "$state" == "Accepted" ]] || die "decision 0008 (autonomous runs) is $state; the lead must accept it first"
    [[ "$(current_branch)" == "main" ]] || die "start the autopilot on main"
    [[ -z "$(git status --porcelain)" ]] || die "the working tree is not clean; commit or stash first"
    python3 tools/check_tasks.py >/dev/null || die "tools/check_tasks.py reports problems; fix them first"
    mkdir -p .imce/reports
    run_claude "$(autopilot_prompt "$limit"; note)" "$@"
    ;;
  record)
    [[ $# -ge 1 ]] || usage
    id="$1"; shift
    unit_file "$id"
    [[ "$(current_branch)" == "main" ]] || die "record runs on main, after the merge"
    run_claude "$(record_prompt "$id"; note)" "$@"
    ;;
  *)
    usage
    ;;
esac
