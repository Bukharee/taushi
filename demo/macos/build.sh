#!/bin/bash
set -e

ROOT=`cd "$(dirname "$0")/../.." && pwd`
cd "$ROOT"

clang -fobjc-arc -fmodules -O2 -g \
  -Wall -Wextra -Werror \
  -I"$ROOT/src/core" -I"$ROOT/src/painter" \
  -I"$ROOT/src/backend/metal" -I"$ROOT/src/text" \
  -I"$ROOT/src/text/coretext" -I"$ROOT/src/components" \
  -I"$ROOT/src/platform/macos" \
  -I"$ROOT/demo" -I"$ROOT/demo/macos" \
  "$ROOT/demo/macos/main.m" \
  "$ROOT/demo/macos/editor_ui.c" \
  "$ROOT/demo/macos/sf_icons.m" \
  "$ROOT/src/core/taushi.c" \
  "$ROOT/src/core/taushi_accessibility.c" \
  "$ROOT/src/core/taushi_memory.c" \
  "$ROOT/src/core/taushi_cache.c" \
  "$ROOT/src/text/taushi_text.c" \
  "$ROOT/src/core/taushi_utf8.c" \
  "$ROOT/src/text/taushi_glyph_cache.c" \
  "$ROOT/src/text/taushi_text_ui.c" \
  "$ROOT/src/components/taushi_theme.c" \
  "$ROOT/src/components/taushi_ui.c" \
  "$ROOT/src/components/taushi_button.c" \
  "$ROOT/src/components/taushi_input.c" \
  "$ROOT/src/components/taushi_nav.c" \
  "$ROOT/src/components/taushi_select.c" \
  "$ROOT/src/components/taushi_menu.c" \
  "$ROOT/src/components/taushi_tooltip.c" \
  "$ROOT/src/platform/macos/taushi_spellcheck_macos.m" \
  "$ROOT/src/platform/macos/taushi_accessibility.m" \
  "$ROOT/src/text/coretext/taushi_text_coretext.m" \
  "$ROOT/src/backend/metal/taushi_metal.m" \
  -framework Cocoa -framework Metal -framework QuartzCore \
  -framework CoreText -framework CoreGraphics \
  -o "$ROOT/demo/macos/taushi-metal-demo"
