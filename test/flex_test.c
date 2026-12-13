/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
**
** Flex layout: a pure solver, so these checks need no context or frame.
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

static void expect_rects(const ta_Rect *got, const ta_Rect *want, int count,
  const char *what) {
  int i;
  for (i = 0; i < count; i++) {
    if (!same_rect(got[i], want[i])) {
      printf("flex_test: %s[%d] got (%d,%d %dx%d) want (%d,%d %dx%d)\n", what,
        i, got[i].x, got[i].y, got[i].w, got[i].h,
        want[i].x, want[i].y, want[i].w, want[i].h);
    }
    assert(same_rect(got[i], want[i]));
  }
}

static ta_FlexOptions row_options(void) {
  ta_FlexOptions options;
  memset(&options, 0, sizeof(options));
  options.direction = TA_FLEX_ROW;
  options.justify = TA_FLEX_START;
  options.align = TA_FLEX_ALIGN_START;
  return options;
}

static ta_FlexItem fixed_item(int basis) {
  ta_FlexItem item;
  memset(&item, 0, sizeof(item));
  item.basis = basis;
  return item;
}

static void test_fixed_row(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[3];
  ta_Rect rects[3];
  const ta_Rect want[3] = {
    { 0, 0, 100, 200 },
    { 104, 0, 50, 200 },
    { 158, 0, 20, 200 }
  };

  options.gap = 4;
  items[0] = fixed_item(100);
  items[1] = fixed_item(50);
  items[2] = fixed_item(20);
  assert(ta_flex_layout(ta_rect(0, 0, 400, 200), &options, items, 3, rects));
  /* Fixed items keep their size; leftover space stays at the end. */
  expect_rects(rects, want, 3, "fixed row");
}

static void test_padding_and_bounds_origin(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[2];
  ta_Rect rects[2];
  const ta_Rect want[2] = {
    { 110, 120, 40, 50 },
    { 160, 120, 40, 50 }
  };

  options.padding = 10;
  options.gap = 10;
  options.align = TA_FLEX_ALIGN_STRETCH;
  items[0] = fixed_item(40);
  items[1] = fixed_item(40);
  assert(ta_flex_layout(ta_rect(100, 110, 260, 70), &options, items, 2,
    rects));
  expect_rects(rects, want, 2, "padding");
}

static void test_grow(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[3];
  ta_Rect rects[3];
  const ta_Rect want[3] = {
    { 0, 0, 150, 100 },
    { 150, 0, 100, 100 },
    { 250, 0, 50, 100 }
  };

  items[0] = fixed_item(0);
  items[0].basis = 50;
  items[0].grow = 2;
  items[1] = fixed_item(0);
  items[1].basis = 50;
  items[1].grow = 1;
  items[2] = fixed_item(50);
  assert(ta_flex_layout(ta_rect(0, 0, 300, 100), &options, items, 3, rects));
  /* Free space is 150: two shares to the first item, one to the second. */
  expect_rects(rects, want, 3, "grow");
}

static void test_grow_respects_max(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[2];
  ta_Rect rects[2];
  const ta_Rect want[2] = {
    { 0, 0, 100, 50 },
    { 100, 0, 200, 50 }
  };

  items[0] = fixed_item(100);
  items[0].grow = 1;
  items[0].max = 100;
  items[1] = fixed_item(100);
  items[1].grow = 1;
  assert(ta_flex_layout(ta_rect(0, 0, 300, 50), &options, items, 2, rects));
  /* A capped item passes its share to the remaining grower. */
  expect_rects(rects, want, 2, "grow max");
}

static void test_shrink(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[2];
  ta_Rect rects[2];
  const ta_Rect want[2] = {
    { 0, 0, 67, 40 },
    { 67, 0, 133, 40 }
  };

  items[0] = fixed_item(200);
  items[0].shrink = 2;
  items[1] = fixed_item(200);
  items[1].shrink = 1;
  assert(ta_flex_layout(ta_rect(0, 0, 200, 40), &options, items, 2, rects));
  /* Overflow is 200, shaved 2:1: 133 and 67, with the odd pixel going to the
  ** larger remainder so the sizes still sum to the box. */
  expect_rects(rects, want, 2, "shrink");
}

static void test_shrink_respects_min(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[2];
  ta_Rect rects[2];
  const ta_Rect want[2] = {
    { 0, 0, 180, 40 },
    { 180, 0, 70, 40 }
  };

  /* The first item can only give up 20px, so the rest of the overflow lands
  ** on the second item. */
  items[0] = fixed_item(200);
  items[0].shrink = 3;
  items[0].min = 180;
  items[1] = fixed_item(100);
  items[1].shrink = 1;
  assert(ta_flex_layout(ta_rect(0, 0, 250, 40), &options, items, 2, rects));
  expect_rects(rects, want, 2, "shrink min");
}

static void test_justify(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[3];
  ta_Rect rects[3];
  ta_Rect want[3];
  int i;

  for (i = 0; i < 3; i++) { items[i] = fixed_item(50); }

  /* 100px of free space across three 50px items in a 250px row. */
  options.justify = TA_FLEX_CENTER;
  assert(ta_flex_layout(ta_rect(0, 0, 250, 40), &options, items, 3, rects));
  want[0] = ta_rect(50, 0, 50, 40);
  want[1] = ta_rect(100, 0, 50, 40);
  want[2] = ta_rect(150, 0, 50, 40);
  expect_rects(rects, want, 3, "justify center");

  options.justify = TA_FLEX_END;
  assert(ta_flex_layout(ta_rect(0, 0, 250, 40), &options, items, 3, rects));
  want[0] = ta_rect(100, 0, 50, 40);
  want[1] = ta_rect(150, 0, 50, 40);
  want[2] = ta_rect(200, 0, 50, 40);
  expect_rects(rects, want, 3, "justify end");

  options.justify = TA_FLEX_SPACE_BETWEEN;
  assert(ta_flex_layout(ta_rect(0, 0, 250, 40), &options, items, 3, rects));
  want[0] = ta_rect(0, 0, 50, 40);
  want[1] = ta_rect(100, 0, 50, 40);
  want[2] = ta_rect(200, 0, 50, 40);
  expect_rects(rects, want, 3, "justify between");

  options.justify = TA_FLEX_SPACE_AROUND;
  assert(ta_flex_layout(ta_rect(0, 0, 252, 40), &options, items, 3, rects));
  /* 102 free -> 34 between, 17 leading. */
  want[0] = ta_rect(17, 0, 50, 40);
  want[1] = ta_rect(101, 0, 50, 40);
  want[2] = ta_rect(185, 0, 50, 40);
  expect_rects(rects, want, 3, "justify around");
}

static void test_align(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[2];
  ta_Rect rects[2];
  const ta_Rect center[2] = {
    { 0, 40, 60, 20 },
    { 60, 40, 60, 20 }
  };
  const ta_Rect end[2] = {
    { 0, 80, 60, 20 },
    { 60, 80, 60, 20 }
  };
  const ta_Rect stretch[2] = {
    { 0, 0, 60, 100 },
    { 60, 0, 60, 100 }
  };

  items[0] = fixed_item(60);
  items[0].cross = 20;
  items[1] = fixed_item(60);
  items[1].cross = 20;

  options.align = TA_FLEX_ALIGN_CENTER;
  assert(ta_flex_layout(ta_rect(0, 0, 300, 100), &options, items, 2, rects));
  expect_rects(rects, center, 2, "align center");

  options.align = TA_FLEX_ALIGN_END;
  assert(ta_flex_layout(ta_rect(0, 0, 300, 100), &options, items, 2, rects));
  expect_rects(rects, end, 2, "align end");

  items[0].cross = 0;
  items[1].cross = 0;
  options.align = TA_FLEX_ALIGN_STRETCH;
  assert(ta_flex_layout(ta_rect(0, 0, 300, 100), &options, items, 2, rects));
  expect_rects(rects, stretch, 2, "align stretch");

  /* An oversized cross size is clamped to the line instead of overflowing. */
  items[0].cross = 500;
  assert(ta_flex_layout(ta_rect(0, 0, 300, 100), &options, items, 2, rects));
  assert(rects[0].h == 100);
}

static void test_column(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[3];
  ta_Rect rects[3];
  const ta_Rect want[3] = {
    { 10, 10, 180, 20 },
    { 10, 34, 180, 40 },
    { 10, 78, 180, 20 }
  };

  options.direction = TA_FLEX_COLUMN;
  options.padding = 10;
  options.gap = 4;
  options.align = TA_FLEX_ALIGN_STRETCH;
  items[0] = fixed_item(20);
  items[1] = fixed_item(40);
  items[2] = fixed_item(20);
  assert(ta_flex_layout(ta_rect(0, 0, 200, 200), &options, items, 3, rects));
  expect_rects(rects, want, 3, "column");
}

static void test_column_grow(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[2];
  ta_Rect rects[2];
  const ta_Rect want[2] = {
    { 0, 0, 100, 100 },
    { 0, 100, 100, 300 }
  };

  options.direction = TA_FLEX_COLUMN;
  options.align = TA_FLEX_ALIGN_STRETCH;
  items[0] = fixed_item(100);
  items[1] = fixed_item(100);
  items[1].grow = 1;
  assert(ta_flex_layout(ta_rect(0, 0, 100, 400), &options, items, 2, rects));
  expect_rects(rects, want, 2, "column grow");
}

static void test_wrap_rows(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[4];
  ta_Rect rects[4];
  const ta_Rect want[4] = {
    { 0, 0, 80, 20 },
    { 90, 0, 80, 20 },
    { 0, 30, 80, 20 },
    { 90, 30, 80, 20 }
  };
  int i;

  options.wrap = TA_FLEX_WRAP;
  options.gap = 10;
  options.line_gap = 10;
  options.align = TA_FLEX_ALIGN_START;
  for (i = 0; i < 4; i++) {
    items[i] = fixed_item(80);
    items[i].cross = 20;
  }
  /* 250 wide fits two 80px items plus the 10px gap per line. */
  assert(ta_flex_layout(ta_rect(0, 0, 250, 200), &options, items, 4, rects));
  expect_rects(rects, want, 4, "wrap rows");
}

static void test_wrap_justify_per_line(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[3];
  ta_Rect rects[3];
  const ta_Rect want[3] = {
    { 0, 0, 60, 20 },
    { 90, 0, 60, 20 },
    { 0, 20, 60, 20 }
  };
  int i;

  options.wrap = TA_FLEX_WRAP;
  options.justify = TA_FLEX_SPACE_BETWEEN;
  for (i = 0; i < 3; i++) {
    items[i] = fixed_item(60);
    items[i].cross = 20;
  }
  /* Two items fill the first 150px line and spread apart; the third wraps and
  ** justifies on its own line. */
  assert(ta_flex_layout(ta_rect(0, 0, 150, 100), &options, items, 3, rects));
  expect_rects(rects, want, 3, "wrap justify");
}

static void test_wrap_shares_cross_space(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[4];
  ta_Rect rects[4];
  int i;

  options.wrap = TA_FLEX_WRAP;
  options.align = TA_FLEX_ALIGN_STRETCH;
  for (i = 0; i < 4; i++) { items[i] = fixed_item(60); }
  /* No explicit cross sizes: the 100px height is split evenly between lines. */
  assert(ta_flex_layout(ta_rect(0, 0, 130, 100), &options, items, 4, rects));
  assert(rects[0].y == 0 && rects[0].h == 50);
  assert(rects[1].y == 0 && rects[1].h == 50);
  assert(rects[2].y == 50 && rects[2].h == 50);
  assert(rects[3].y == 50 && rects[3].h == 50);
  assert(rects[3].y + rects[3].h == 100);
}

static void test_wrap_column(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[3];
  ta_Rect rects[3];

  options.direction = TA_FLEX_COLUMN;
  options.wrap = TA_FLEX_WRAP;
  options.gap = 10;
  options.line_gap = 20;
  options.align = TA_FLEX_ALIGN_STRETCH;
  items[0] = fixed_item(40);
  items[1] = fixed_item(40);
  items[2] = fixed_item(40);
  /* A 90px tall box fits two 40px items plus the gap; the third wraps into a
  ** second column. */
  assert(ta_flex_layout(ta_rect(0, 0, 200, 90), &options, items, 3, rects));
  assert(rects[0].x == 0 && rects[0].y == 0);
  assert(rects[1].x == 0 && rects[1].y == 50);
  /* Stretching columns split the 200px width minus the 20px line gap: two
  ** 90px columns, so the second starts at 110. */
  assert(rects[0].w == 90);
  assert(rects[2].x == 110 && rects[2].y == 0);
  assert(rects[2].w == 90);
}

static void test_wrap_single_overwide_item(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[2];
  ta_Rect rects[2];

  options.wrap = TA_FLEX_WRAP;
  options.align = TA_FLEX_ALIGN_START;
  items[0] = fixed_item(500);
  items[0].shrink = 1;
  items[1] = fixed_item(50);
  items[1].cross = 10;
  /* An item wider than the line still occupies its own line and shrinks. */
  assert(ta_flex_layout(ta_rect(0, 0, 120, 60), &options, items, 2, rects));
  assert(rects[0].w == 120);
  assert(rects[1].y >= 10);
}

static void test_measure(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[3];
  int main_size = -1;
  int cross_size = -1;

  options.gap = 8;
  options.padding = 6;
  options.align = TA_FLEX_ALIGN_START;
  items[0] = fixed_item(40);
  items[0].cross = 20;
  items[1] = fixed_item(30);
  items[1].cross = 32;
  items[2] = fixed_item(50);
  items[2].cross = 12;
  /* Grow must not affect the measured requirement. */
  items[0].grow = 1;

  ta_flex_measure(ta_rect(0, 0, 0, 0), &options, items, 3, &main_size,
    &cross_size);
  assert(main_size == 40 + 30 + 50 + 8 * 2 + 6 * 2);
  assert(cross_size == 32 + 6 * 2);

  /* A zero rect means one line, so wrapping never happens. */
  options.wrap = TA_FLEX_WRAP;
  ta_flex_measure(ta_rect(0, 0, 0, 0), &options, items, 3, &main_size, NULL);
  assert(main_size == 148);

  /* With room to wrap, the widest line drives the main size. */
  ta_flex_measure(ta_rect(0, 0, 100, 0), &options, items, 3, &main_size,
    &cross_size);
  assert(main_size == 40 + 30 + 8 + 12);
  assert(cross_size == 32 + 12 + 6 * 2);

  /* NULL outputs and empty input are accepted. */
  ta_flex_measure(ta_rect(0, 0, 0, 0), &options, items, 3, NULL, NULL);
  ta_flex_measure(ta_rect(0, 0, 0, 0), &options, items, 0, &main_size, NULL);
  assert(main_size == 0);
}

static void test_edge_cases(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[2];
  ta_Rect rects[2];

  /* Zero items and empty bounds are valid, not errors. */
  assert(ta_flex_layout(ta_rect(0, 0, 100, 100), &options, items, 0, rects));
  items[0] = fixed_item(50);
  assert(ta_flex_layout(ta_rect(0, 0, 0, 0), &options, items, 1, rects));
  assert(rects[0].x == 0 && rects[0].w == 50);

  /* Negative padding and gap are treated as zero, not as subtraction. */
  options.padding = -20;
  options.gap = -5;
  items[1] = fixed_item(50);
  assert(ta_flex_layout(ta_rect(0, 0, 200, 100), &options, items, 2, rects));
  assert(rects[0].x == 0 && rects[0].w == 50);
  assert(rects[1].x == 50 && rects[1].w == 50);

  /* A padding larger than the box collapses the content area to zero. */
  options.padding = 200;
  assert(ta_flex_layout(ta_rect(0, 0, 100, 100), &options, items, 2, rects));
  assert(rects[0].w >= 0 && rects[1].w >= 0);

  /* Missing pointers are rejected rather than dereferenced. */
  assert(!ta_flex_layout(ta_rect(0, 0, 10, 10), NULL, items, 1, rects));
  assert(!ta_flex_layout(ta_rect(0, 0, 10, 10), &options, NULL, 1, rects));
  assert(!ta_flex_layout(ta_rect(0, 0, 10, 10), &options, items, 1, NULL));
  assert(!ta_flex_layout(ta_rect(0, 0, 10, 10), &options, items, -1, rects));
}

/* The solver must not depend on hidden state: repeated calls with the same
** input produce the same output, and it never reads outside the arrays. */
static void test_deterministic(void) {
  ta_FlexOptions options = row_options();
  ta_FlexItem items[4];
  ta_Rect first[4];
  ta_Rect second[4];
  int i;

  options.gap = 6;
  options.justify = TA_FLEX_SPACE_BETWEEN;
  for (i = 0; i < 4; i++) {
    items[i] = fixed_item(30);
    items[i].grow = i + 1;
    items[i].shrink = i + 1;
  }
  assert(ta_flex_layout(ta_rect(5, 7, 301, 77), &options, items, 4, first));
  assert(ta_flex_layout(ta_rect(5, 7, 301, 77), &options, items, 4, second));
  expect_rects(second, first, 4, "deterministic");

  /* Items fit exactly: no growth, no shrink, no rounding drift. */
  for (i = 0; i < 4; i++) {
    items[i] = fixed_item(50);
  }
  options.gap = 10;
  assert(ta_flex_layout(ta_rect(0, 0, 230, 40), &options, items, 4, first));
  assert(first[0].x == 0 && first[1].x == 60 && first[2].x == 120 &&
    first[3].x == 180);
  assert(first[3].x + first[3].w == 230);
}

/* The integrated row: ta_layout_flex() feeds ta_layout_next(), which offsets
** the solved rects into the layout body like every other layout call. */
static void test_layout_integration(void) {
  _Alignas(16) unsigned char memory[1024 * 1024];
  ta_MemoryArena arena;
  ta_Context *ctx;
  ta_FlexOptions options = row_options();
  ta_FlexItem items[3];
  ta_Rect got[3];
  ta_Rect body;
  int i;

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  ctx = ta_context_create(&arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;

  ta_begin(ctx);
  assert(ta_begin_window(ctx, "flex", ta_rect(20, 30, 300, 200)));
  body = ta_get_current_container(ctx)->body;

  options.gap = 10;
  options.align = TA_FLEX_ALIGN_STRETCH;
  items[0] = fixed_item(0);
  items[0].grow = 1;
  items[1] = fixed_item(0);
  items[1].grow = 1;
  items[2] = fixed_item(60);

  ta_layout_flex(ctx, 3, items, 40, &options);
  for (i = 0; i < 3; i++) { got[i] = ta_layout_next(ctx); }

  /* The row occupies the layout body, which is the container body inset by
  ** the style padding: 290px wide. Two equal growers share what the fixed 60px
  ** item and the 10px gaps leave, so 105 each. */
  {
    int left = body.x + ctx->style->padding;
    int width = body.w - ctx->style->padding * 2;
    assert(got[0].x == left && got[0].w == 105);
    assert(got[1].x == left + 105 + 10 && got[1].w == 105);
    assert(got[2].x == left + 105 + 10 + 105 + 10 && got[2].w == 60);
    assert(got[2].x + got[2].w == left + width);
    for (i = 0; i < 3; i++) {
      assert(got[i].y == body.y + ctx->style->padding && got[i].h == 40);
    }
  }

  /* A zero height sizes the row to its content. */
  {
    ta_FlexItem tall[2];
    ta_Rect rects[2];
    tall[0] = fixed_item(50);
    tall[0].cross = 24;
    tall[1] = fixed_item(50);
    tall[1].cross = 32;
    ta_layout_flex(ctx, 2, tall, 0, NULL);
    rects[0] = ta_layout_next(ctx);
    rects[1] = ta_layout_next(ctx);
    /* The row is as tall as its tallest item, but with START alignment each
    ** item keeps its own cross size. */
    assert(rects[0].h == 24);
    assert(rects[1].h == 32);
    assert(rects[0].y == got[0].y + 40 + ctx->style->spacing);
    assert(rects[1].y == rects[0].y);
  }

  /* Consumption past the end yields an empty rect instead of reading on. */
  {
    ta_Rect extra = ta_layout_next(ctx);
    assert(extra.w == 0);
  }

  /* A plain row after a flex row goes back to the row rules. */
  {
    int widths[1] = { 90 };
    ta_Rect plain;
    ta_layout_row(ctx, 1, widths, 20);
    plain = ta_layout_next(ctx);
    assert(plain.w == 90 && plain.h == 20);
  }

  /* More items than the fixed storage holds is refused, not silently laid out
  ** with different geometry. The plain fallback keeps the layout usable. */
  {
    ta_FlexItem many[TA_MAX_WIDTHS + 4];
    ta_Rect rects[TA_MAX_WIDTHS + 4];
    int count = TA_MAX_WIDTHS + 4;
    for (i = 0; i < count; i++) { many[i] = fixed_item(10); }
    assert(!ta_layout_flex(ctx, count, many, 20, NULL));
    for (i = 0; i < TA_MAX_WIDTHS; i++) { rects[i] = ta_layout_next(ctx); }
    assert(rects[0].w > 0);
    assert(rects[0].h == 20);
  }

  ta_end_window(ctx);
  ta_end(ctx);
  printf("flex test: layout integration ok\n");
}

int main(void) {
  test_fixed_row();
  test_padding_and_bounds_origin();
  test_grow();
  test_grow_respects_max();
  test_shrink();
  test_shrink_respects_min();
  test_justify();
  test_align();
  test_column();
  test_column_grow();
  test_wrap_rows();
  test_wrap_justify_per_line();
  test_wrap_shares_cross_space();
  test_wrap_column();
  test_wrap_single_overwide_item();
  test_measure();
  test_edge_cases();
  test_deterministic();
  test_layout_integration();
  printf("flex layout ok\n");
  return 0;
}
