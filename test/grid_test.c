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

int main(void) {
  test_fixed_grid();
  test_weighted_grid();
  test_uneven_weights_fill_exactly();
  test_gaps_and_padding();
  test_spans();
  test_out_of_range_is_clamped();
  test_edge_cases();
  printf("grid layout ok\n");
  return 0;
}
