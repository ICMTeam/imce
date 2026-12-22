#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Runs the IMCE autonomous development loop (docs/OS.md section 4).
#
#   tools/autodev.sh            run until gate M8 passes or .imce-stop exists
#   IMCE_LANES=3 tools/autodev.sh   three parallel lanes, one worktree each
#
# Environment: IMCE_LANES (1), IMCE_MODEL (claude-opus-5-5),
# IMCE_PERMISSION_MODE (auto), IMCE_PAUSE seconds between iterations (20),
# IMCE_MAX_BUDGET_USD per iteration (unset: no limit).
set -uo pipefail

root="$(git rev-parse --show-toplevel)"
lanes="${IMCE_LANES:-1}"
model="${IMCE_MODEL:-claude-opus-5-5}"
mode="${IMCE_PERMISSION_MODE:-auto}"
pause="${IMCE_PAUSE:-20}"
logs="$root/.imce-autodev"
mkdir -p "$logs"

# Whether gate M8 passes on origin/main, evaluated by the tool itself on a
# fresh export (never on a saved status page or a lane's working tree).
m5_passed() {
  # A complete checkout (a release export omits research/), detached and
  # removed afterwards.
  local dir=$1 snap rc
  snap=$(mktemp -d) || return 1
  rmdir "$snap"
  if (cd "$dir" && git fetch -q origin main && git worktree add -q --detach "$snap" origin/main); then
    python3 "$snap/tools/imce-os" --root "$snap" cover M8 >/dev/null 2>&1; rc=$?
    (cd "$dir" && git worktree remove --force "$snap")  # always, once created
  else
    rc=1
  fi
  return "$rc"
}

stop_requested() { [[ -e "$root/.imce-stop" ]]; }

lane_dir() {
  local n="$1"
  if [[ "$n" -eq 1 && "$lanes" -eq 1 ]]; then echo "$root"; return; fi
  echo "$(dirname "$root")/imce-lanes/lane$n"
}

prepare_lane() {
  local dir="$1"
  if [[ "$dir" != "$root" && ! -d "$dir" ]]; then
    git -C "$root" fetch -q origin main
    git -C "$root" worktree add --detach "$dir" origin/main >/dev/null
  fi
}

run_lane() {
  local n="$1" dir failures=0 extra=()
  dir="$(lane_dir "$n")"
  prepare_lane "$dir"
  [[ -n "${IMCE_MAX_BUDGET_USD:-}" ]] && extra+=(--max-budget-usd "$IMCE_MAX_BUDGET_USD")
  while ! stop_requested; do
    local stamp log
    stamp="$(date -u +%Y%m%dT%H%M%SZ)"
    log="$logs/lane$n-$stamp.log"
    echo "[$stamp] lane $n: iteration start" | tee -a "$logs/autodev.log"
    if (cd "$dir" && claude -p "/imce-dev lane $n" --model "$model" \
          --permission-mode "$mode" "${extra[@]}") >"$log" 2>&1; then
      failures=0
    else
      failures=$((failures + 1))
    fi
    tail -n 6 "$log" | sed "s/^/  lane $n | /" | tee -a "$logs/autodev.log"
    if m5_passed "$dir"; then
      echo "lane $n: gate M8 passed; stopping" | tee -a "$logs/autodev.log"
      return 0
    fi
    # Back off after consecutive failures (rate limits, outages), up to 15 min.
    local wait=$(( pause * (1 << (failures < 5 ? failures : 5)) ))
    (( wait > 900 )) && wait=900
    sleep "$wait"
  done
  echo "lane $n: stop requested" | tee -a "$logs/autodev.log"
}

echo "IMCE autodev: $lanes lane(s), model $model, permission mode $mode; logs in $logs"
echo "Stop with: touch $root/.imce-stop"
for n in $(seq 1 "$lanes"); do
  run_lane "$n" &
  sleep 5
done
wait
