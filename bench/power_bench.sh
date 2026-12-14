#!/bin/sh
#
# Sample GPU power while the Metal paint benchmark runs.
#
#   sudo bench/power_bench.sh [benchmark] [output] [benchmark arguments...]
#
# The benchmark prints cached, local-change and forced-repaint timings. The
# powermetrics file is the external power record; compare its steady-state
# windows against the phase boundaries printed by the benchmark.

set -eu

BENCH=${1:-./build/taushi-metal-paint-bench}
OUTPUT=${2:-/tmp/taushi-powermetrics.txt}
# Optional arguments after the output path go to the benchmark, so a single
# phase can be sampled in a steady state (for example --only-phase=forced).
if [ "$#" -ge 2 ]; then
  shift 2
else
  shift "$#"
fi

if [ "$(uname -s)" != "Darwin" ]; then
  echo "power_bench.sh: this harness samples macOS GPU power" >&2
  exit 1
fi

if [ "$(id -u)" -ne 0 ]; then
  echo "power_bench.sh: powermetrics needs root; rerun with sudo" >&2
  exit 1
fi

if [ ! -x "$BENCH" "$@" ]; then
  echo "power_bench.sh: benchmark not found or not executable: $BENCH" >&2
  exit 1
fi

powermetrics --samplers gpu_power -i 500 -o "$OUTPUT" &
SAMPLER=$!
trap 'kill "$SAMPLER" 2>/dev/null || true' EXIT INT TERM

"$BENCH" "$@"

kill "$SAMPLER" 2>/dev/null || true
wait "$SAMPLER" 2>/dev/null || true
trap - EXIT INT TERM
echo "power samples written to $OUTPUT"
