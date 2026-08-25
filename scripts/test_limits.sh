#!/usr/bin/env bash
set -euo pipefail

runner=$1
workload=$2
output_root=$3/limits
mkdir -p "$output_root"

set +e
"$runner" --cpu-limit 1 --json-summary "$output_root/cpu.json" -- \
  "$workload" --busy-ms 5000 \
  >"$output_root/cpu.stdout" 2>"$output_root/cpu.stderr"
status=$?
set -e

# SIGXCPU is 24 on the Linux and macOS targets supported by this project.
test "$status" -eq 152
grep -q '"final_status": "signaled"' "$output_root/cpu.json"
grep -q '"signal": 24' "$output_root/cpu.json"
grep -Eq '"user_cpu_seconds": (0\.[5-9]|[1-9])' "$output_root/cpu.json"
