#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Runs the IMCE autonomous development loop (docs/OS.md section 4).
#
#   tools/autodev.sh                run until the last gate passes or .imce-stop exists
#   IMCE_LANES=1 tools/autodev.sh   one lane in this checkout
#
# Environment: IMCE_LANES (3), IMCE_MODEL (claude-opus-5-5),
# IMCE_PERMISSION_MODE (auto), IMCE_PAUSE seconds between iterations (20),
# IMCE_ITERATION_TIMEOUT seconds one iteration may take (28800),
# IMCE_KEEP_LOGS iteration logs kept per lane (40),
# IMCE_MAX_BUDGET_USD per iteration (unset: no limit), IMCE_TIDY_JOBS (passed
# to the test queue's runner, which this script starts and stops with the lanes),
# IMCE_FETCH_TIMEOUT seconds one fetch of origin may take (120; a hung
# transport, such as SSH on some hosts, then counts as a failed fetch).
set -uo pipefail

root="$(git rev-parse --show-toplevel)"
lanes="${IMCE_LANES:-3}"
model="${IMCE_MODEL:-claude-opus-5-5}"
mode="${IMCE_PERMISSION_MODE:-auto}"
pause="${IMCE_PAUSE:-20}"
limit="${IMCE_ITERATION_TIMEOUT:-28800}"
keep="${IMCE_KEEP_LOGS:-40}"
fetch_limit="${IMCE_FETCH_TIMEOUT:-120}"
[[ "$fetch_limit" =~ ^[1-9][0-9]*$ ]] || fetch_limit=120  # 0 would disable the bound
logs="$root/.imce-autodev"
mkdir -p "$logs"

# The last gate (the release) as research/project.yaml lists it.
last_gate() {
  python3 - "$1" <<'PY'
import sys, yaml
gates = (yaml.safe_load(open(f"{sys.argv[1]}/research/project.yaml", encoding="utf-8")) or {}).get("gates") or []
print(gates[-1]["id"] if gates else "")
PY
}

# Fetches origin/main into the checkout $1, bounded by $fetch_limit seconds.
fetch_main() {
  timeout --kill-after=10 "$fetch_limit" git -C "$1" fetch -q origin main
}

# Whether the last gate passes on origin/main, evaluated by the tool itself
# on a fresh export (never on a saved status page or a lane's working tree).
release_passed() {
  # A complete checkout (a release export omits research/), detached and
  # removed afterwards.
  local dir=$1 snap rc gate
  snap=$(mktemp -d) || return 1
  rmdir "$snap"
  if fetch_main "$dir" && (cd "$dir" && git worktree add -q --detach "$snap" origin/main); then
    gate=$(last_gate "$snap")
    if [[ -n "$gate" ]]; then
      python3 "$snap/tools/imce-os" --root "$snap" cover "$gate" >/dev/null 2>&1; rc=$?
    else
      rc=1
    fi
    (cd "$dir" && git worktree remove --force "$snap")  # always, once created
  else
    rc=1
  fi
  return "$rc"
}

# The serial test queue's runner (docs/OS.md section 4): one per machine; a
# second start finds its lock held and exits.
tool="$root/tools/imce-os"
start_runner() {
  python3 "$tool" --root "$root" queue run >>"$logs/queue-runner.log" 2>&1 &
  runner=$!
}

stop_runner() {
  if [[ -n "${runner:-}" ]]; then
    kill -TERM "$runner" 2>/dev/null
    wait "$runner" 2>/dev/null
    runner=""
  fi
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
    fetch_main "$root"
    git -C "$root" worktree add --detach "$dir" origin/main >/dev/null
  fi
}

# Keeps the newest $keep iteration logs of a lane and caps the summary log.
rotate_logs() {
  local n="$1" old
  # Names carry a UTC stamp, so the lexical order is the time order.
  mapfile -t old < <(find "$logs" -maxdepth 1 -name "lane$n-*.log" -printf '%f\n' | sort -r \
                     | tail -n +"$((keep + 1))")
  for name in "${old[@]}"; do rm -f -- "$logs/$name"; done
  if [[ -f "$logs/autodev.log" && $(stat -c %s "$logs/autodev.log") -gt 5000000 ]]; then
    mv -f "$logs/autodev.log" "$logs/autodev.log.1"
  fi
}

run_lane() {
  local n="$1" dir failures=0 extra=()
  dir="$(lane_dir "$n")"
  # One loop per lane: a second autodev on the same machine leaves it alone.
  exec {lock}>"$logs/lane$n.lock"
  if ! flock -n "$lock"; then
    echo "lane $n: already running (lock $logs/lane$n.lock); skipped" | tee -a "$logs/autodev.log"
    return 0
  fi
  prepare_lane "$dir"
  [[ -n "${IMCE_MAX_BUDGET_USD:-}" ]] && extra+=(--max-budget-usd "$IMCE_MAX_BUDGET_USD")
  while ! stop_requested; do
    local stamp log rc
    stamp="$(date -u +%Y%m%dT%H%M%SZ)"
    log="$logs/lane$n-$stamp.log"
    echo "[$stamp] lane $n: iteration start" | tee -a "$logs/autodev.log"
    (cd "$dir" && timeout --kill-after=120 "$limit" claude -p "/imce-dev lane $n" \
        --model "$model" --permission-mode "$mode" "${extra[@]}") >"$log" 2>&1
    rc=$?
    if [[ "$rc" -eq 0 ]]; then
      failures=0
    else
      [[ "$rc" -eq 124 || "$rc" -eq 137 ]] && \
        echo "lane $n: iteration stopped after ${limit}s" | tee -a "$logs/autodev.log"
      failures=$((failures + 1))
    fi
    tail -n 6 "$log" | sed "s/^/  lane $n | /" | tee -a "$logs/autodev.log"
    rotate_logs "$n"
    if release_passed "$dir"; then
      echo "lane $n: the last gate passed; stopping" | tee -a "$logs/autodev.log"
      return 0
    fi
    # Back off after consecutive failures (rate limits, outages), up to 15 min.
    local wait=$(( pause * (1 << (failures < 5 ? failures : 5)) ))
    (( wait > 900 )) && wait=900
    sleep "$wait"
  done
  echo "lane $n: stop requested" | tee -a "$logs/autodev.log"
}

echo "IMCE autodev: $lanes lane(s), model $model, permission mode $mode, last gate" \
     "$(last_gate "$root"), ${limit}s per iteration; logs in $logs"
echo "Stop with: touch $root/.imce-stop"
trap stop_runner EXIT
trap 'exit 130' INT TERM HUP
start_runner
lane_pids=()
for n in $(seq 1 "$lanes"); do
  run_lane "$n" &
  lane_pids+=($!)
  sleep 5
done
# Only the lanes: the runner polls until stop_runner (the EXIT trap) ends it.
wait "${lane_pids[@]}"
