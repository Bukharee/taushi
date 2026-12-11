#!/bin/sh
set -eu

ROOT=`CDPATH= cd -- "$(dirname "$0")/.." && pwd`
BUILD="${TAUSHI_BUILD_DIR:-$ROOT/build}"

cmake -S "$ROOT" -B "$BUILD" \
  -DTAUSHI_BUILD_TESTS=ON \
  -DTAUSHI_BUILD_DEMOS=ON
cmake --build "$BUILD" --parallel
ctest --test-dir "$BUILD" --output-on-failure
