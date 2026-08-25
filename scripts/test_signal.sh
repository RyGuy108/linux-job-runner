#!/usr/bin/env bash
set -euo pipefail

runner=$1
workload=$2
output_root=$3/signal
mkdir -p "$output_root"

json_file=$output_root/run.json
set +e
"$runner" --grace-period 0.1 --json-summary "$json_file" -- \
  "$workload" --sleep-ms 5000 \
  >"$output_root/stdout.txt" 2>"$output_root/stderr.txt" &
runner_pid=$!
sleep 0.2
kill -INT "$runner_pid"
wait "$runner_pid"
status=$?
set -e

test "$status" -eq 130
grep -q '"final_status": "interrupted"' "$json_file"
grep -q '"signal": 2' "$json_file"
grep -q "forwarding signal 2" "$output_root/stderr.txt"
