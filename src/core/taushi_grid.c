/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT License. See `LICENSE` for details.
*/

#include "taushi.h"

/*
** Grid layout is a pure solver over caller-owned arrays, like the flex solver.
** Track sizes are prefix-sum apportioned, so weighted tracks always fill the
** space exactly and no rounding drifts toward one edge. Cells are described by
** a placement, so nothing about the caller's ordering matters.
*/

static int grid_spacing(int value)
{
  return value > 0 ? value : 0;
}

static int grid_span(int value)
{
  return value > 0 ? value : 1;
}

static int grid_is_fixed(const ta_GridTrack *track)
{
  return track->fixed > 0;
}

static int grid_total_weight(const ta_GridTrack *tracks, int count)
{
  int total = 0;
  int i;
  for (i = 0; i < count; i++) {
    if (!grid_is_fixed(&tracks[i]) && tracks[i].weight > 0) {
      total += tracks[i].weight;
    }
  }
  return total;
}

static int grid_total_fixed(const ta_GridTrack *tracks, int count)
{
  int total = 0;
  int i;
  for (i = 0; i < count; i++) {
    if (grid_is_fixed(&tracks[i])) { total += tracks[i].fixed; }
  }
  return total;
}

/* Weight of every track before `index`. */
static long long grid_weight_before(const ta_GridTrack *tracks, int index)
{
  long long total = 0;
  int i;
  for (i = 0; i < index; i++) {
    if (!grid_is_fixed(&tracks[i]) && tracks[i].weight > 0) {
      total += tracks[i].weight;
    }
  }
  return total;
}

/* Size of one track. `free` is the space left after the fixed tracks and the
** gaps, and `total_weight` the sum of every flexible weight. */
static int grid_track_size(const ta_GridTrack *tracks, int index, int free,
  int total_weight)
{
  const ta_GridTrack *track = &tracks[index];
  long long before, after;
  if (grid_is_fixed(track)) { return track->fixed; }
  if (track->weight <= 0 || total_weight <= 0 || free <= 0) { return 0; }
  before = grid_weight_before(tracks, index);
  after = before + track->weight;
  return (int) ((after * free) / total_weight - (before * free) / total_weight);
}

/* Offset of the leading edge of track `index`, including the gaps before it. */
static int grid_track_start(const ta_GridTrack *tracks, int index, int free,
  int total_weight, int gap)
{
  int start = 0;
  int i;
  for (i = 0; i < index; i++) {
    start += grid_track_size(tracks, i, free, total_weight) + gap;
  }
  return start;
}

/* Size of the block spanning `span` tracks from `start`. The trailing gap is
** excluded so a cell fits its tracks exactly. */
static int grid_span_size(const ta_GridTrack *tracks, int start, int span,
  int free, int total_weight, int gap)
{
  int leading = grid_track_start(tracks, start, free, total_weight, gap);
  int trailing = grid_track_start(tracks, start + span, free, total_weight, gap);
  int size = trailing - leading;
  if (span > 0) { size -= gap; }
  return size > 0 ? size : 0;
}

/* Clamp a cell axis into the available tracks so a bad placement cannot read
** past the track arrays. */
static void grid_clamp(int start, int span, int track_count, int *out_start,
  int *out_span)
{
  int first = start;
  int size = grid_span(span);
  if (first < 0) { first = 0; }
  if (first >= track_count) { first = track_count - 1; }
  if (first + size > track_count) { size = track_count - first; }
  *out_start = first;
  *out_span = size;
}

int ta_grid_layout(ta_Rect bounds, const ta_GridOptions *options,
  const ta_GridTrack *columns, int column_count,
  const ta_GridTrack *rows, int row_count,
  const ta_GridPlacement *placements, int count, ta_Rect *rects)
{
  int padding;
  int column_gap;
  int row_gap;
  int column_free;
  int row_free;
  int column_weight;
  int row_weight;
  int inner_width;
  int inner_height;
  int i;

  if (!options || !columns || !rows || !placements || !rects || count < 0) {
    return 0;
  }
  if (column_count <= 0 || row_count <= 0) { return 0; }
  if (count == 0) { return 1; }

  padding = grid_spacing(options->padding);
  column_gap = grid_spacing(options->column_gap);
  row_gap = grid_spacing(options->row_gap);

  inner_width = bounds.w - padding * 2;
  inner_height = bounds.h - padding * 2;
  column_free = inner_width - (grid_total_fixed(columns, column_count) +
    column_gap * (column_count - 1));
  row_free = inner_height - (grid_total_fixed(rows, row_count) +
    row_gap * (row_count - 1));
  if (column_free < 0) { column_free = 0; }
  if (row_free < 0) { row_free = 0; }
  column_weight = grid_total_weight(columns, column_count);
  row_weight = grid_total_weight(rows, row_count);

  for (i = 0; i < count; i++) {
    int column, column_span, row, row_span;
    grid_clamp(placements[i].column, placements[i].column_span, column_count,
      &column, &column_span);
    grid_clamp(placements[i].row, placements[i].row_span, row_count, &row,
      &row_span);
    rects[i] = ta_rect(
      bounds.x + padding + grid_track_start(columns, column, column_free,
        column_weight, column_gap),
      bounds.y + padding + grid_track_start(rows, row, row_free, row_weight,
        row_gap),
      grid_span_size(columns, column, column_span, column_free, column_weight,
        column_gap),
      grid_span_size(rows, row, row_span, row_free, row_weight, row_gap));
  }
  return 1;
}

void ta_grid_measure(const ta_GridTrack *columns, int column_count,
  const ta_GridTrack *rows, int row_count, const ta_GridOptions *options,
  int *width_out, int *height_out)
{
  int padding;
  int column_gap;
  int row_gap;
  int width;
  int height;

  if (width_out) { *width_out = 0; }
  if (height_out) { *height_out = 0; }
  if (!options || !columns || !rows || column_count <= 0 || row_count <= 0) {
    return;
  }
  padding = grid_spacing(options->padding);
  column_gap = grid_spacing(options->column_gap);
  row_gap = grid_spacing(options->row_gap);
  width = grid_total_fixed(columns, column_count) +
    column_gap * (column_count - 1) + padding * 2;
  height = grid_total_fixed(rows, row_count) +
    row_gap * (row_count - 1) + padding * 2;
  if (width_out) { *width_out = width; }
  if (height_out) { *height_out = height; }
}
