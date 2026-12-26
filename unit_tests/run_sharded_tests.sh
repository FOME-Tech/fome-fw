#!/bin/bash

# This script splits the tests between many processes (invocations of the fome_test executable), one per core at a time.
# By default there are so many that nearly every test gets its own, which allows us to test for accidental cross-test
# leakage that fixes/breaks something
#
# usage: run_sharded_tests.sh [shard count] [command to run fome_test under, such as valgrind and its options]

set -euo pipefail

export GTEST_TOTAL_SHARDS=${1:-1000}
shift || true

# Only a failed shard's output is shown: they run in parallel, so it would all be mixed together
run_shard() {
	local index=$1
	shift
	local output
	if ! output=$(GTEST_SHARD_INDEX=$index "$@" build/fome_test 2>&1); then
		printf 'Shard %s failed:\n%s\n' "$index" "$output"
		return 1
	fi
}
export -f run_shard

# xargs runs every shard even if one fails, then fails itself
seq 0 $((GTEST_TOTAL_SHARDS - 1)) \
	| xargs -P "$(getconf _NPROCESSORS_ONLN)" -I{} bash -c 'run_shard "$@"' _ {} "$@"

echo "All $GTEST_TOTAL_SHARDS shards passed"
