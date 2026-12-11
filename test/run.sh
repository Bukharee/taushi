#!/bin/bash
set -e

DIR=`cd "$(dirname "$0")/.." && pwd`
OUT=`mktemp -d`
trap 'rm -rf "$OUT"' EXIT

CC=${CC:-cc}
CFLAGS=(-I"$DIR/src/core" -I"$DIR/src/painter" -I"$DIR/src/backend/cpu" -std=c11 -pedantic -Wall -Wextra -Werror -O2 -g)

"$CC" "${CFLAGS[@]}" "$DIR/test/memory_test.c" \
  "$DIR/src/core/taushi_memory.c" \
  -o "$OUT/memory_test"
"$OUT/memory_test"

"$CC" "${CFLAGS[@]}" "$DIR/test/context_test.c" \
  "$DIR/src/core/taushi.c" "$DIR/src/core/taushi_memory.c" \
  -o "$OUT/context_test"
"$OUT/context_test"

"$CC" "${CFLAGS[@]}" "$DIR/test/cache_test.c" \
  "$DIR/src/core/taushi.c" "$DIR/src/core/taushi_memory.c" \
  "$DIR/src/core/taushi_cache.c" \
  -o "$OUT/cache_test"
"$OUT/cache_test"

"$CC" "${CFLAGS[@]}" "$DIR/test/cache_render_test.c" \
  "$DIR/src/core/taushi.c" "$DIR/src/core/taushi_memory.c" \
  "$DIR/src/core/taushi_cache.c" \
  "$DIR/src/backend/cpu/taushi_cpu.c" \
  -o "$OUT/cache_render_test"
"$OUT/cache_render_test"

"$CC" "${CFLAGS[@]}" "$DIR/test/cache_fuzz_test.c" \
  "$DIR/src/core/taushi.c" "$DIR/src/core/taushi_memory.c" \
  "$DIR/src/core/taushi_cache.c" \
  "$DIR/src/backend/cpu/taushi_cpu.c" \
  -o "$OUT/cache_fuzz_test"
"$OUT/cache_fuzz_test" 1 300

"$CC" "${CFLAGS[@]}" "$DIR/test/gpu_test.c" \
  "$DIR/src/painter/taushi_gpu.c" \
  -o "$OUT/gpu_test"
"$OUT/gpu_test"

if [ "`uname`" = "Darwin" ]; then
  "$CC" -fobjc-arc -fmodules -O1 -g -Wall -Wextra -Werror \
    -I"$DIR/src/core" -I"$DIR/src/painter" -I"$DIR/src/backend/cpu" \
    -I"$DIR/demo" -I"$DIR/demo/macos" \
    "$DIR/test/macos_text_test.m" "$DIR/demo/macos/coretext_text.m" \
    "$DIR/src/core/taushi.c" "$DIR/src/core/taushi_memory.c" \
    "$DIR/src/core/taushi_cache.c" "$DIR/src/backend/cpu/taushi_cpu.c" \
    -framework Cocoa -framework CoreText -framework CoreGraphics \
    -o "$OUT/macos_text_test"
  "$OUT/macos_text_test"
fi
