#!/usr/bin/env bash
set -euo pipefail

runner=$1
workload=$2
output_root=$3/restart
mkdir -p "$output_root"

state_file=$output_root/attempts.txt
json_file=$output_root/run.json
rm -f "$state_file"

"$runner" --restarts 2 --json-summary "$json_file" -- \
  "$workload" --state-file "$state_file" --fail-count 2 \
  >"$output_root/stdout.txt" 2>"$output_root/stderr.txt"

test "$(tr -d '[:space:]' < "$state_file")" = "3"
grep -q '"attempt_count": 3' "$json_file"
grep -q '"final_status": "succeeded"' "$json_file"
test "$(grep -c '"status": "failed"' "$json_file")" -eq 2
