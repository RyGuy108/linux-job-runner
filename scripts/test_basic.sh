#!/usr/bin/env bash
set -euo pipefail

runner=$1
workload=$2
output_root=$3/basic
mkdir -p "$output_root"

stdout_file=$output_root/stdout.txt
stderr_file=$output_root/stderr.txt
log_file=$output_root/run.log
json_file=$output_root/run.json

"$runner" --log "$log_file" --json-summary "$json_file" -- \
  "$workload" --stdout "hello from stdout" --stderr "hello from stderr" \
  >"$stdout_file" 2>"$stderr_file"

grep -q "hello from stdout" "$stdout_file"
grep -q "hello from stderr" "$stderr_file"
grep -q "hello from stdout" "$log_file"
grep -q "hello from stderr" "$log_file"
grep -q '"final_status": "succeeded"' "$json_file"
grep -q '"attempt_count": 1' "$json_file"

# More output than a pipe buffer exercises concurrent, nonblocking draining.
"$runner" --no-tee -- "$workload" --output-bytes 1048576 \
  >"$output_root/large.stdout" 2>"$output_root/large.stderr"
