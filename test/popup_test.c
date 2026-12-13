/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
**
** Popup placement: screen bounds and edge clamping. These are core-only checks
** so a host can rely on ta_clamp_popup_rect() without the themed kit.
*/

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "taushi.h"
#include "taushi_memory.h"

static int text_width(ta_Font font, const char *string, int length) {
  (void) font;
  if (length < 0) { length = (int) strlen(string); }
  return length * 8;
}

static int text_height(ta_Font font) {
  (void) font;
  return 16;
}

static int same_rect(ta_Rect a, ta_Rect b) {
  return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static void expect_rect(ta_Rect got, ta_Rect want, const char *what) {
  if (!same_rect(got, want)) {
    printf("popup_test: %s got (%d,%d %dx%d) want (%d,%d %dx%d)\n", what,
      got.x, got.y, got.w, got.h, want.x, want.y, want.w, want.h);
  }
  assert(same_rect(got, want));
}

int main(void) {
  _Alignas(16) unsigned char memory[1024 * 1024];
  ta_MemoryArena arena;
  ta_Context *ctx;
  ta_Rect screen = ta_rect(0, 0, 800, 600);
  ta_Rect anchor = ta_rect(100, 100, 120, 28);

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  ctx = ta_context_create(&arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;

  /* No viewport yet: placement is untouched. */
  expect_rect(ta_get_screen_bounds(ctx), ta_rect(0, 0, 0, 0), "empty bounds");
  {
    ta_Rect popup = ta_rect(100, 130, 120, 200);
    expect_rect(ta_clamp_popup_rect(ctx, popup, anchor), popup, "no bounds");
  }

  ta_set_screen_bounds(ctx, screen);
  expect_rect(ta_get_screen_bounds(ctx), screen, "stored bounds");

  /* A popup that already fits is unchanged. */
  {
    ta_Rect popup = ta_rect(100, 130, 120, 200);
    expect_rect(ta_clamp_popup_rect(ctx, popup, anchor), popup, "fits");
  }

  /* Overflowing the right edge shifts left just enough to fit. */
  {
    ta_Rect popup = ta_rect(750, 130, 120, 100);
    expect_rect(ta_clamp_popup_rect(ctx, popup, anchor),
      ta_rect(680, 130, 120, 100), "clamp right edge");
  }

  /* Overflowing the left edge shifts to the viewport's left edge. */
  {
    ta_Rect popup = ta_rect(-40, 130, 120, 100);
    expect_rect(ta_clamp_popup_rect(ctx, popup, anchor),
      ta_rect(0, 130, 120, 100), "clamp left edge");
  }

  /* Wider than the viewport: shrink to the viewport width at its left edge. */
  {
    ta_Rect popup = ta_rect(-40, 130, 900, 100);
    expect_rect(ta_clamp_popup_rect(ctx, popup, anchor),
      ta_rect(0, 130, 800, 100), "shrink width");
  }

  /* Overflowing the bottom with room above: flip above the anchor and mirror
  ** the caller's 2px gap. */
  {
    ta_Rect low_anchor = ta_rect(100, 520, 120, 28);
    ta_Rect popup = ta_rect(100, 550, 120, 200);
    /* gap was 2px below the anchor; flipped y = 520 - 2 - 200. */
    expect_rect(ta_clamp_popup_rect(ctx, popup, low_anchor),
      ta_rect(100, 318, 120, 200), "flip above");
  }

  /* Overflowing the bottom with no better room above: clamp to the bottom
  ** edge instead of flipping. */
  {
    ta_Rect high_anchor = ta_rect(100, 60, 120, 28);
    ta_Rect popup = ta_rect(100, 90, 120, 560);
    expect_rect(ta_clamp_popup_rect(ctx, popup, high_anchor),
      ta_rect(100, 40, 120, 560), "clamp bottom");
  }

  /* Taller than the viewport: start at the top edge, truncated to fit. */
  {
    ta_Rect popup = ta_rect(100, 130, 120, 900);
    expect_rect(ta_clamp_popup_rect(ctx, popup, anchor),
      ta_rect(100, 0, 120, 600), "taller than viewport");
  }

  /* A viewport that does not start at the origin is honoured. */
  {
    ta_Rect padded = ta_rect(40, 30, 700, 500);
    ta_Rect popup = ta_rect(10, 20, 120, 100);
    ta_Rect inside_anchor = ta_rect(60, 60, 120, 28);
    ta_set_screen_bounds(ctx, padded);
    expect_rect(ta_clamp_popup_rect(ctx, popup, inside_anchor),
      ta_rect(40, 30, 120, 100), "offset viewport");
  }

  printf("popup placement ok\n");
  return 0;
}
