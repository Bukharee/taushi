#!/bin/bash
set -e

DIR=`cd "$(dirname "$0")/.." && pwd`
OUT=`mktemp -d`
trap 'rm -rf "$OUT"' EXIT

CC=${CC:-cc}
CFLAGS=(-I"$DIR/src/core" -I"$DIR/src/painter" -I"$DIR/src/backend/cpu" -I"$DIR/src/text" -std=c11 -pedantic -Wall -Wextra -Werror -O2 -g)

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

"$CC" "${CFLAGS[@]}" "$DIR/test/utf8_test.c" \
  "$DIR/src/text/taushi_utf8.c" \
  -o "$OUT/utf8_test"
"$OUT/utf8_test"

"$CC" "${CFLAGS[@]}" "$DIR/test/text_layout_test.c" \
  "$DIR/src/text/taushi_text.c" "$DIR/src/text/taushi_utf8.c" \
  "$DIR/src/core/taushi_memory.c" \
  -o "$OUT/text_layout_test"
"$OUT/text_layout_test"

"$CC" "${CFLAGS[@]}" "$DIR/test/glyph_cache_test.c" \
  "$DIR/src/text/taushi_text.c" "$DIR/src/text/taushi_utf8.c" \
  "$DIR/src/text/taushi_glyph_cache.c" "$DIR/src/core/taushi_memory.c" \
  -o "$OUT/glyph_cache_test"
"$OUT/glyph_cache_test"

HB_CFLAGS=
HB_LIBS=
if command -v pkg-config >/dev/null 2>&1 && \
    pkg-config --exists harfbuzz freetype2 2>/dev/null; then
  HB_CFLAGS="`pkg-config --cflags harfbuzz freetype2`"
  HB_LIBS="`pkg-config --libs harfbuzz freetype2`"
elif [ "`uname`" = "Darwin" ] && command -v brew >/dev/null 2>&1; then
  HB_PREFIX="`brew --prefix harfbuzz 2>/dev/null || true`"
  FT_PREFIX="`brew --prefix freetype 2>/dev/null || true`"
  if [ -n "$HB_PREFIX" ] && [ -n "$FT_PREFIX" ]; then
    HB_CFLAGS="-I$HB_PREFIX/include/harfbuzz -I$FT_PREFIX/include/freetype2"
    HB_LIBS="-L$HB_PREFIX/lib -lharfbuzz -L$FT_PREFIX/lib -lfreetype"
  fi
fi

if [ -n "$HB_CFLAGS" ]; then
  "$CC" "${CFLAGS[@]}" -I"$DIR/src/text/harfbuzz" $HB_CFLAGS \
    "$DIR/test/harfbuzz_text_test.c" \
    "$DIR/src/text/harfbuzz/taushi_text_harfbuzz.c" \
    "$DIR/src/core/taushi_memory.c" \
    $HB_LIBS -o "$OUT/harfbuzz_text_test"
  "$OUT/harfbuzz_text_test"

  "$CC" "${CFLAGS[@]}" -I"$DIR/src/text/harfbuzz" $HB_CFLAGS \
    "$DIR/test/text_engine_harfbuzz_test.c" \
    "$DIR/src/text/taushi_text.c" "$DIR/src/text/taushi_utf8.c" \
    "$DIR/src/text/taushi_glyph_cache.c" \
    "$DIR/src/text/harfbuzz/taushi_text_harfbuzz.c" \
    "$DIR/src/core/taushi_memory.c" \
    $HB_LIBS -o "$OUT/text_engine_harfbuzz_test"
  "$OUT/text_engine_harfbuzz_test"

  "$CC" "${CFLAGS[@]}" -I"$DIR/src/text/harfbuzz" $HB_CFLAGS \
    "$DIR/test/text_ui_test.c" \
    "$DIR/src/text/taushi_text.c" "$DIR/src/text/taushi_utf8.c" \
    "$DIR/src/text/taushi_glyph_cache.c" "$DIR/src/text/taushi_text_ui.c" \
    "$DIR/src/text/harfbuzz/taushi_text_harfbuzz.c" \
    "$DIR/src/core/taushi.c" "$DIR/src/core/taushi_memory.c" \
    "$DIR/src/core/taushi_cache.c" "$DIR/src/backend/cpu/taushi_cpu.c" \
    $HB_LIBS -o "$OUT/text_ui_test"
  "$OUT/text_ui_test"
else
  echo "skip: HarfBuzz/FreeType not installed"
fi

if [ "`uname`" = "Darwin" ]; then
  "$CC" -fobjc-arc -fmodules -O1 -g -Wall -Wextra -Werror \
    -I"$DIR/src/core" -I"$DIR/src/text" -I"$DIR/src/text/coretext" \
    "$DIR/test/coretext_text_test.m" \
    "$DIR/src/text/coretext/taushi_text_coretext.m" \
    "$DIR/src/core/taushi_memory.c" \
    -framework Cocoa -framework CoreText -framework CoreGraphics \
    -o "$OUT/coretext_text_test"
  "$OUT/coretext_text_test"

  "$CC" -fobjc-arc -fmodules -O1 -g -Wall -Wextra -Werror \
    -I"$DIR/src/core" -I"$DIR/src/painter" -I"$DIR/src/backend/cpu" \
    -I"$DIR/src/text" -I"$DIR/src/text/coretext" \
    "$DIR/test/text_ui_coretext_test.m" \
    "$DIR/src/text/taushi_text.c" "$DIR/src/text/taushi_utf8.c" \
    "$DIR/src/text/taushi_glyph_cache.c" "$DIR/src/text/taushi_text_ui.c" \
    "$DIR/src/text/coretext/taushi_text_coretext.m" \
    "$DIR/src/core/taushi.c" "$DIR/src/core/taushi_memory.c" \
    "$DIR/src/core/taushi_cache.c" "$DIR/src/backend/cpu/taushi_cpu.c" \
    -framework Cocoa -framework CoreText -framework CoreGraphics \
    -o "$OUT/text_ui_coretext_test"
  "$OUT/text_ui_coretext_test"
fi
