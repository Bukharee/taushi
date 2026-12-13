/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT License. See `LICENSE` for details.
**
** Grid layout: a pure solver, so these checks need no context or frame.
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
      printf("grid_test: %s[%d] got (%d,%d %dx%d) want (%d,%d %dx%d)\n", what,
        i, got[i].x, got[i].y, got[i].w, got[i].h,
        want[i].x, want[i].y, want[i].w, want[i].h);
    }
    assert(same_rect(got[i], want[i]));
  }
}

static ta_GridOptions grid_options(void) {
  ta_GridOptions options;
  memset(&options, 0, sizeof(options));
  return options;
}

static ta_GridTrack fixed_track(int size) {
  ta_GridTrack track;
  track.fixed = size;
  track.weight = 0;
  return track;
}

static ta_GridTrack weight_track(int weight) {
  ta_GridTrack track;
  track.fixed = 0;
  track.weight = weight;
  return track;
}

static ta_GridPlacement cell(int column, int row) {
  ta_GridPlacement placement;
  placement.column = column;
  placement.row = row;
  placement.column_span = 1;
  placement.row_span = 1;
  return placement;
}

static void test_fixed_grid(void) {
  ta_GridOptions options = grid_options();
  ta_GridTrack columns[2] = { fixed_track(100), fixed_track(50) };
  ta_GridTrack rows[2] = { fixed_track(20), fixed_track(30) };
  ta_GridPlacement cells[4];
  ta_Rect rects[4];
  const ta_Rect want[4] = {
    { 0, 0, 100, 20 },
    { 100, 0, 50, 20 },
    { 0, 20, 100, 30 },
    { 100, 20, 50, 30 }
  };

  cells[0] = cell(0, 0);
  cells[1] = cell(1, 0);
  cells[2] = cell(0, 1);
  cells[3] = cell(1, 1);
  assert(ta_grid_layout(ta_rect(0, 0, 150, 50), &options, columns, 2, rows, 2,
    cells, 4, rects));
  expect_rects(rects, want, 4, "fixed");

  /* Order of the placements does not matter; each rect follows its cell. */
  {
    ta_GridPlacement swapped[4];
    ta_Rect other[4];
    swapped[0] = cells[3];
    swapped[1] = cells[2];
    swapped[2] = cells[1];
    swapped[3] = cells[0];
    assert(ta_grid_layout(ta_rect(0, 0, 150, 50), &options, columns, 2, rows,
      2, swapped, 4, other));
    assert(same_rect(other[0], want[3]));
    assert(same_rect(other[1], want[2]));
    assert(same_rect(other[2], want[1]));
    assert(same_rect(other[3], want[0]));
  }
}

static void test_weighted_grid(void) {
  ta_GridOptions options = grid_options();
  ta_GridTrack columns[3] = {
    fixed_track(100), weight_track(1), weight_track(3)
  };
  ta_GridTrack rows[1] = { fixed_track(40) };
  ta_GridPlacement cells[3];
  ta_Rect rects[3];
  const ta_Rect want[3] = {
    { 0, 0, 100, 40 },
    { 100, 0, 100, 40 },
    { 200, 0, 300, 40 }
  };

  cells[0] = cell(0, 0);
  cells[1] = cell(1, 0);
  cells[2] = cell(2, 0);
  assert(ta_grid_layout(ta_rect(0, 0, 500, 40), &options, columns, 3, rows, 1,
    cells, 3, rects));
  expect_rects(rects, want, 3, "weighted");
}

static void test_uneven_weights_fill_exactly(void) {
  ta_GridOptions options = grid_options();
  ta_GridTrack columns[3] = {
    weight_track(1), weight_track(1), weight_track(1)
  };
  ta_GridTrack rows[1] = { weight_track(1) };
  ta_GridPlacement cells[3];
  ta_Rect rects[3];

  cells[0] = cell(0, 0);
  cells[1] = cell(1, 0);
  cells[2] = cell(2, 0);
  /* 100 does not divide by three; prefix sums give 33, 33, 34. */
  assert(ta_grid_layout(ta_rect(0, 0, 100, 10), &options, columns, 3, rows, 1,
    cells, 3, rects));
  assert(rects[0].w == 33 && rects[0].x == 0);
  assert(rects[1].w == 33 && rects[1].x == 33);
  assert(rects[2].w == 34 && rects[2].x == 66);
  assert(rects[2].x + rects[2].w == 100);
}

static void test_gaps_and_padding(void) {
  ta_GridOptions options = grid_options();
  ta_GridTrack columns[2] = { weight_track(1), weight_track(1) };
  ta_GridTrack rows[2] = { weight_track(1), weight_track(1) };
  ta_GridPlacement cells[4];
  ta_Rect rects[4];
  const ta_Rect want[4] = {
    { 10, 10, 85, 35 },
    { 105, 10, 85, 35 },
    { 10, 55, 85, 35 },
    { 105, 55, 85, 35 }
  };

  options.padding = 10;
  options.column_gap = 10;
  options.row_gap = 10;
  cells[0] = cell(0, 0);
  cells[1] = cell(1, 0);
  cells[2] = cell(0, 1);
  cells[3] = cell(1, 1);
  /* 200 - 20 padding - 10 gap = 170 across two columns. */
  assert(ta_grid_layout(ta_rect(0, 0, 200, 100), &options, columns, 2, rows, 2,
    cells, 4, rects));
  expect_rects(rects, want, 4, "gaps");
}

static void test_spans(void) {
  ta_GridOptions options = grid_options();
  ta_GridTrack columns[3];
  ta_GridTrack rows[2];
  ta_GridPlacement cells[3];
  ta_Rect rects[3];
  const ta_Rect want[3] = {
    { 0, 0, 300, 20 },
    { 0, 20, 100, 30 },
    { 100, 20, 200, 30 }
  };
  int i;

  for (i = 0; i < 3; i++) { columns[i] = fixed_track(100); }
  rows[0] = fixed_track(20);
  rows[1] = fixed_track(30);

  cells[0] = cell(0, 0);
  cells[0].column_span = 3;
  cells[1] = cell(0, 1);
  cells[2] = cell(1, 1);
  cells[2].column_span = 2;
  assert(ta_grid_layout(ta_rect(0, 0, 300, 50), &options, columns, 3, rows, 2,
    cells, 3, rects));
  expect_rects(rects, want, 3, "spans");

  /* A spanning cell includes the gaps it crosses. */
  options.column_gap = 10;
  {
    const ta_Rect spanned[3] = {
      { 0, 0, 320, 20 },
      { 0, 20, 100, 30 },
      { 110, 20, 210, 30 }
    };
    assert(ta_grid_layout(ta_rect(0, 0, 320, 50), &options, columns, 3, rows,
      2, cells, 3, rects));
    expect_rects(rects, spanned, 3, "span gaps");
  }
}

static void test_out_of_range_is_clamped(void) {
  ta_GridOptions options = grid_options();
  ta_GridTrack columns[2] = { fixed_track(50), fixed_track(50) };
  ta_GridTrack rows[1] = { fixed_track(20) };
  ta_GridPlacement cells[2];
  ta_Rect rects[2];

  cells[0] = cell(-3, -2);
  cells[0].column_span = 9;
  cells[0].row_span = 9;
  cells[1] = cell(7, 4);
  cells[1].column_span = 0;
  cells[1].row_span = 0;
  assert(ta_grid_layout(ta_rect(0, 0, 100, 20), &options, columns, 2, rows, 1,
    cells, 2, rects));
  /* Negative start clamps to the first track, an oversized span to all of
  ** them, an over-large index to the last track. */
  assert(rects[0].x == 0 && rects[0].w == 100 && rects[0].h == 20);
  assert(rects[1].x == 50 && rects[1].w == 50);
}

static void test_edge_cases(void) {
  ta_GridOptions options = grid_options();
  ta_GridTrack columns[1] = { fixed_track(10) };
  ta_GridTrack rows[1] = { fixed_track(10) };
  ta_GridPlacement cells[1];
  ta_Rect rects[1];

  cells[0] = cell(0, 0);
  assert(ta_grid_layout(ta_rect(0, 0, 100, 100), &options, columns, 1, rows, 1,
    cells, 0, rects));
  assert(!ta_grid_layout(ta_rect(0, 0, 100, 100), NULL, columns, 1, rows, 1,
    cells, 1, rects));
  assert(!ta_grid_layout(ta_rect(0, 0, 100, 100), &options, NULL, 1, rows, 1,
    cells, 1, rects));
  assert(!ta_grid_layout(ta_rect(0, 0, 100, 100), &options, columns, 1, NULL,
    1, cells, 1, rects));
  assert(!ta_grid_layout(ta_rect(0, 0, 100, 100), &options, columns, 1, rows,
    1, NULL, 1, rects));
  assert(!ta_grid_layout(ta_rect(0, 0, 100, 100), &options, columns, 1, rows,
    1, cells, 1, NULL));
  assert(!ta_grid_layout(ta_rect(0, 0, 100, 100), &options, columns, 0, rows,
    1, cells, 1, rects));
  assert(!ta_grid_layout(ta_rect(0, 0, 100, 100), &options, columns, 1, rows,
    0, cells, 1, rects));
  assert(!ta_grid_layout(ta_rect(0, 0, 100, 100), &options, columns, 1, rows,
    1, cells, -1, rects));

  /* A zero track with no weight collapses to nothing, not to garbage. */
  {
    ta_GridTrack empty[1];
    empty[0].fixed = 0;
    empty[0].weight = 0;
    assert(ta_grid_layout(ta_rect(0, 0, 100, 100), &options, empty, 1, rows, 1,
      cells, 1, rects));
    assert(rects[0].w == 0 && rects[0].x == 0);
  }

  /* Negative gaps and padding count as zero. */
  options.column_gap = -5;
  options.row_gap = -5;
  options.padding = -5;
  assert(ta_grid_layout(ta_rect(0, 0, 100, 100), &options, columns, 1, rows, 1,
    cells, 1, rects));
  assert(rects[0].x == 0 && rects[0].y == 0);
}

static void test_measure(void) {
  ta_GridOptions options = grid_options();
  ta_GridTrack columns[3] = {
    fixed_track(100), fixed_track(50), weight_track(1)
  };
  ta_GridTrack rows[2] = { fixed_track(20), weight_track(1) };
  int width = -1;
  int height = -1;

  options.column_gap = 8;
  options.row_gap = 4;
  options.padding = 6;
  /* Weighted tracks are ignored; the fixed ones plus gaps and padding are the
  ** requirement. */
  ta_grid_measure(columns, 3, rows, 2, &options, &width, &height);
  assert(width == 100 + 50 + 8 * 2 + 6 * 2);
  assert(height == 20 + 4 + 6 * 2);

  ta_grid_measure(columns, 3, rows, 2, &options, NULL, NULL);
  ta_grid_measure(NULL, 0, rows, 2, &options, &width, &height);
  assert(width == 0 && height == 0);
  ta_grid_measure(columns, 3, rows, 2, NULL, &width, &height);
  assert(width == 0 && height == 0);
}

/* The integrated grid: ta_layout_grid() feeds ta_layout_next(), which offsets
** the solved rects into the layout body like every other layout call. */
static void test_layout_integration(void) {
  _Alignas(16) unsigned char memory[1024 * 1024];
  ta_MemoryArena arena;
  ta_Context *ctx;
  ta_GridOptions options = grid_options();
  ta_GridTrack columns[2];
  ta_GridTrack rows[2];
  ta_GridPlacement cells[4];
  ta_Rect got[4];
  ta_Rect body;
  int i;

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  ctx = ta_context_create(&arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;

  columns[0] = fixed_track(100);
  columns[1] = weight_track(1);
  rows[0] = fixed_track(20);
  rows[1] = fixed_track(30);
  cells[0] = cell(0, 0);
  cells[1] = cell(1, 0);
  cells[2] = cell(0, 1);
  cells[3] = cell(1, 1);

  ta_begin(ctx);
  assert(ta_begin_window(ctx, "grid", ta_rect(20, 30, 300, 300)));
  body = ta_get_current_container(ctx)->body;
  /* Zero height sizes the block from the fixed row tracks. */
  assert(ta_layout_grid(ctx, 4, &options, columns, 2, rows, 2, cells, 0));
  for (i = 0; i < 4; i++) { got[i] = ta_layout_next(ctx); }

  assert(got[0].w == 100 && got[1].x == got[0].x + 100);
  assert(got[0].h == 20 && got[2].y == got[0].y + 20 && got[2].h == 30);
  assert(got[3].y == got[2].y);
  assert(got[2].x == got[0].x && got[3].x == got[1].x);
  assert(got[1].w == got[3].w);
  /* The columns tile the layout body, which is the container body inset by the
  ** style padding. */
  assert(got[0].x == body.x + ctx->style->padding);
  assert(got[1].x + got[1].w == body.x + body.w - ctx->style->padding);

  /* Consuming past the last cell yields an empty rect. */
  {
    ta_Rect extra = ta_layout_next(ctx);
    assert(extra.w == 0);
  }

  /* An explicit height splits weighted rows. */
  {
    ta_GridTrack weighted[2];
    ta_Rect tall[2];
    weighted[0] = weight_track(1);
    weighted[1] = weight_track(1);
    cells[0] = cell(0, 0);
    cells[1] = cell(0, 1);
    assert(ta_layout_grid(ctx, 2, &options, columns, 2, weighted, 2, cells,
      100));
    tall[0] = ta_layout_next(ctx);
    tall[1] = ta_layout_next(ctx);
    assert(tall[0].h == 50 && tall[1].y == tall[0].y + 50);
  }

  /* More cells than the solved storage is refused, as with flex. */
  {
    ta_GridPlacement many[TA_MAX_WIDTHS + 1];
    ta_GridTrack one[1];
    one[0] = weight_track(1);
    for (i = 0; i <= TA_MAX_WIDTHS; i++) { many[i] = cell(0, 0); }
    assert(!ta_layout_grid(ctx, TA_MAX_WIDTHS + 1, &options, one, 1, one, 1,
      many, 20));
  }

  ta_end_window(ctx);
  ta_end(ctx);
  printf("grid test: layout integration ok\n");
}

int main(void) {
  test_fixed_grid();
  test_weighted_grid();
  test_uneven_weights_fill_exactly();
  test_gaps_and_padding();
  test_spans();
  test_out_of_range_is_clamped();
  test_edge_cases();
  test_measure();
  test_layout_integration();
  printf("grid layout ok\n");
  return 0;
}
