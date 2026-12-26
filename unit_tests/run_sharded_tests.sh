#!/bin/bash

# This script runs every test in its own process (own invocation of fome_test executable)
# This allows us to test for accidental cross-test leakage that fixes/breaks something

set -euo pipefail

export GTEST_TOTAL_SHARDS=1000

# Only a failed shard's output is shown: they run in parallel, so it would all be mixed together
run_shard() {
	local output
	if ! output=$(GTEST_SHARD_INDEX=$1 build/fome_test 2>&1); then
		printf 'Shard %s failed:\n%s\n' "$1" "$output"
		return 1
	fi
}
export -f run_shard

# One shard per core at a time. xargs runs them all even if one fails, then fails itself.
seq 0 $((GTEST_TOTAL_SHARDS - 1)) | xargs -P "$(getconf _NPROCESSORS_ONLN)" -I{} bash -c 'run_shard {}'

echo "All $GTEST_TOTAL_SHARDS shards passed"
