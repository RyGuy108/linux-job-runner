#!/usr/bin/env bash
set -euo pipefail

runner=$1
workload=$2
output_root=$3/memory-limit
mkdir -p "$output_root"

# A modest allocation succeeds under the address-space cap.
"$runner" --memory-limit-mb 128 -- "$workload" --allocate-mb 8 \
  >"$output_root/small.stdout" 2>"$output_root/small.stderr"

# A much larger allocation fails deterministically without exhausting the host.
set +e
"$runner" --memory-limit-mb 128 --json-summary "$output_root/large.json" -- \
  "$workload" --allocate-mb 512 \
  >"$output_root/large.stdout" 2>"$output_root/large.stderr"
status=$?
set -e

test "$status" -ne 0
grep -q '"final_status": "failed"' "$output_root/large.json"
grep -q "bad_alloc" "$output_root/large.stderr"
