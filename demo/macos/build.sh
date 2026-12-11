#!/bin/bash
set -e

ROOT=`cd "$(dirname "$0")/../.." && pwd`
cd "$ROOT"

clang -fobjc-arc -fmodules -O2 -g \
  -Wall -Wextra -Werror \
  -I"$ROOT/src/core" -I"$ROOT/src/painter" \
  -I"$ROOT/src/backend/metal" -I"$ROOT/demo" \
  "$ROOT/demo/macos/main.m" \
  "$ROOT/demo/macos/coretext_text.m" \
  "$ROOT/src/core/taushi.c" \
  "$ROOT/src/core/taushi_memory.c" \
  "$ROOT/src/core/taushi_cache.c" \
  "$ROOT/src/backend/metal/taushi_metal.m" \
  -framework Cocoa -framework Metal -framework QuartzCore \
  -framework CoreText -framework CoreGraphics \
  -o "$ROOT/demo/macos/taushi-metal-demo"
