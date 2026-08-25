#!/usr/bin/env bash
set -euo pipefail

runner=$1
workload=$2
output_root=$3/timeout
mkdir -p "$output_root"

set +e
"$runner" --timeout 0.15 --grace-period 0.1 \
  --json-summary "$output_root/graceful.json" -- \
  "$workload" --sleep-ms 5000 \
  >"$output_root/graceful.stdout" 2>"$output_root/graceful.stderr"
graceful_status=$?

"$runner" --timeout 0.15 --grace-period 0.1 \
  --json-summary "$output_root/forced.json" -- \
  "$workload" --ignore-term --sleep-ms 5000 \
  >"$output_root/forced.stdout" 2>"$output_root/forced.stderr"
forced_status=$?
set -e

test "$graceful_status" -eq 143
test "$forced_status" -eq 137
grep -q '"final_status": "timed_out"' "$output_root/graceful.json"
grep -q '"signal": 15' "$output_root/graceful.json"
grep -q '"final_status": "timed_out"' "$output_root/forced.json"
grep -q '"signal": 9' "$output_root/forced.json"
grep -q "grace period expired" "$output_root/forced.stderr"

# The process-group escalation must continue if the direct child accepts TERM
# but one of its descendants ignores it.
set +e
"$runner" --timeout 0.15 --grace-period 0.2 \
  --json-summary "$output_root/tree.json" -- \
  "$workload" --spawn-ignore-term-child --sleep-ms 5000 \
  >"$output_root/tree.stdout" 2>"$output_root/tree.stderr"
tree_status=$?
set -e

test "$tree_status" -eq 143
grep -q '"final_status": "timed_out"' "$output_root/tree.json"
grep -q "grace period expired" "$output_root/tree.stderr"

descendant_pid=$(sed -n 's/^descendant_pid=//p' "$output_root/tree.stdout")
test -n "$descendant_pid"
for _ in $(seq 1 20); do
  if ! kill -0 "$descendant_pid" 2>/dev/null; then
    exit 0
  fi
  sleep 0.05
done
echo "descendant process $descendant_pid survived timeout escalation" >&2
exit 1
