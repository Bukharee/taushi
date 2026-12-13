/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi.h"

/*
** Flex layout is a pure solver. The caller owns the item and rect arrays, so
** there is no allocation and no hidden state. Rectangles are integers, which
** matches the rest of the display list; fractional remainders go to the first
** items instead of being accumulated.
*/

static int flex_min(const ta_FlexItem *item)
{
  return item->min > 0 ? item->min : 0;
}

/* Starting main-axis size, already bounded by min/max. */
static int flex_item_main(const ta_FlexItem *item)
{
  int size = item->basis > 0 ? item->basis : 0;
  int min = flex_min(item);
  if (size < min) { size = min; }
  if (item->max > 0 && size > item->max) { size = item->max; }
  return size;
}

static int flex_rect_main(const ta_Rect *rect, int is_row)
{
  return is_row ? rect->w : rect->h;
}

static void flex_rect_set_main(ta_Rect *rect, int is_row, int size)
{
  if (is_row) { rect->w = size; } else { rect->h = size; }
}

static int flex_item_cross(const ta_FlexItem *item, int line_cross)
{
  if (item->cross <= 0) { return line_cross; }
  if (item->cross > line_cross) { return line_cross; }
  return item->cross;
}

static int flex_cross_offset(int align, int line_cross, int size)
{
  if (align == TA_FLEX_CENTER) { return (line_cross - size) / 2; }
  if (align == TA_FLEX_END) { return line_cross - size; }
  return 0;
}

static int flex_justify_offset(int justify, int free, int count, int *extra)
{
  *extra = 0;
  if (justify == TA_FLEX_CENTER) { return free / 2; }
  if (justify == TA_FLEX_END) { return free; }
  if (free <= 0 || count <= 1) { return 0; }
  if (justify == TA_FLEX_SPACE_BETWEEN) {
    *extra = free / (count - 1);
  } else if (justify == TA_FLEX_SPACE_AROUND) {
    *extra = free / count;
    return *extra / 2;
  }
  return 0;
}

static void flex_place(ta_Rect *rect, int is_row, int main_position,
  int main_size, int cross_position, int cross_size)
{
  if (is_row) {
    rect->x = main_position;
    rect->y = cross_position;
    rect->w = main_size;
    rect->h = cross_size;
  } else {
    rect->x = cross_position;
    rect->y = main_position;
    rect->w = cross_size;
    rect->h = main_size;
  }
}

/* Add (`is_grow`) or remove (!`is_grow`) `amount` main-axis pixels across the
** items in proportion to their weight, never past `max`/`min`.
**
** Each share is a prefix-sum difference: floor((w0+..+wi) * amount / total)
** minus the same for the items before it. That apportions exactly, so the
** shares always sum to `amount` with no rounding drift toward one end of the
** list. An item clamped by its bound gives the unused pixels back, and the
** remaining items split them on the next pass. */
static void flex_distribute(ta_Rect *rects, const ta_FlexItem *items,
  int count, int is_row, int amount, int is_grow)
{
  int remaining = amount;
  int pass;
  if (amount <= 0) { return; }
  for (pass = 0; pass <= count && remaining > 0; pass++) {
    long long total = 0;
    long long cumulative = 0;
    int assigned = 0;
    int i;
    for (i = 0; i < count; i++) {
      int size = flex_rect_main(&rects[i], is_row);
      int weight = is_grow ? items[i].grow : items[i].shrink;
      if (weight <= 0) { continue; }
      if (is_grow) {
        if (items[i].max > 0 && size >= items[i].max) { continue; }
      } else if (size <= flex_min(&items[i])) {
        continue;
      }
      total += weight;
    }
    if (total <= 0) { break; }
    for (i = 0; i < count; i++) {
      int size = flex_rect_main(&rects[i], is_row);
      int weight = is_grow ? items[i].grow : items[i].shrink;
      int room, share;
      long long before;
      if (weight <= 0) { continue; }
      if (is_grow) {
        if (items[i].max > 0 && size >= items[i].max) { continue; }
      } else if (size <= flex_min(&items[i])) {
        continue;
      }
      before = cumulative;
      cumulative += weight;
      share = (int) ((cumulative * remaining) / total -
        (before * remaining) / total);
      room = is_grow
        ? (items[i].max > 0 ? items[i].max - size : remaining)
        : (size - flex_min(&items[i]));
      if (share > room) { share = room; }
      if (share <= 0) { continue; }
      flex_rect_set_main(&rects[i], is_row,
        is_grow ? size + share : size - share);
      assigned += share;
    }
    if (assigned == 0) { break; }
    remaining -= assigned;
  }
}

/* Starting main-axis size for each item in [first, end). */
static int flex_line_main(const ta_FlexItem *items, int first, int end,
  int gap)
{
  int total = 0;
  int i;
  for (i = first; i < end; i++) {
    total += flex_item_main(&items[i]);
  }
  if (end - first > 1) { total += gap * (end - first - 1); }
  return total;
}

/* Largest explicit cross size in [first, end), or 0 when every item fills the
** line. Used to size a wrapped line before items are stretched. */
static int flex_line_cross(const ta_FlexItem *items, int first, int end)
{
  int cross = 0;
  int i;
  for (i = first; i < end; i++) {
    if (items[i].cross > cross) { cross = items[i].cross; }
  }
  return cross;
}

/* Lay out items [first, end) on one line. `main_start` and `cross_start` are
** absolute in the main and cross axes. */
static void flex_layout_line(ta_Rect *rects, const ta_FlexItem *items,
  int first, int end, int is_row, int main_start, int cross_start,
  int main_available, int cross_available, const ta_FlexOptions *options)
{
  int gap = options->gap > 0 ? options->gap : 0;
  int count = end - first;
  int total_main;
  int free_main;
  int extra = 0;
  int offset;
  int cursor;
  int i;

  for (i = first; i < end; i++) {
    flex_rect_set_main(&rects[i], is_row, flex_item_main(&items[i]));
  }

  total_main = flex_line_main(items, first, end, gap);
  free_main = main_available - total_main;
  if (free_main > 0) {
    flex_distribute(rects + first, items + first, count, is_row, free_main, 1);
  } else if (free_main < 0) {
    flex_distribute(rects + first, items + first, count, is_row, -free_main, 0);
  }

  total_main = 0;
  for (i = first; i < end; i++) {
    total_main += flex_rect_main(&rects[i], is_row);
  }
  free_main = main_available - (total_main + gap * (count - 1));

  offset = flex_justify_offset(options->justify, free_main, count, &extra);
  cursor = main_start + offset;
  for (i = first; i < end; i++) {
    int main_size = flex_rect_main(&rects[i], is_row);
    int cross_size = flex_item_cross(&items[i], cross_available);
    int cross_position = cross_start +
      flex_cross_offset(options->align, cross_available, cross_size);
    flex_place(&rects[i], is_row, cursor, main_size, cross_position,
      cross_size);
    cursor += main_size;
    if (i + 1 < end) { cursor += gap + extra; }
  }
}

/* End index of the line starting at `first`: as many items as fit in
** `main_available`, always at least one. */
static int flex_line_end(const ta_FlexItem *items, int count, int first,
  int main_available, int gap)
{
  int used = 0;
  int i;
  for (i = first; i < count; i++) {
    int need = flex_item_main(&items[i]) + (i > first ? gap : 0);
    if (i > first && used + need > main_available) { break; }
    used += need;
  }
  if (i == first) { i = first + 1; }
  return i;
}

int ta_flex_layout(ta_Rect bounds, const ta_FlexOptions *options,
  const ta_FlexItem *items, int count, ta_Rect *rects)
{
  int is_row;
  int padding;
  int gap;
  int line_gap;
  int inner_width, inner_height;
  int main_start, cross_start, main_available, cross_available;

  if (!options || !items || !rects || count < 0) { return 0; }
  if (count == 0) { return 1; }

  is_row = options->direction != TA_FLEX_COLUMN;
  padding = options->padding > 0 ? options->padding : 0;
  gap = options->gap > 0 ? options->gap : 0;
  line_gap = options->line_gap > 0 ? options->line_gap : 0;
  inner_width = bounds.w - padding * 2;
  inner_height = bounds.h - padding * 2;
  if (inner_width < 0) { inner_width = 0; }
  if (inner_height < 0) { inner_height = 0; }

  if (is_row) {
    main_start = bounds.x + padding;
    cross_start = bounds.y + padding;
    main_available = inner_width;
    cross_available = inner_height;
  } else {
    main_start = bounds.y + padding;
    cross_start = bounds.x + padding;
    main_available = inner_height;
    cross_available = inner_width;
  }

  if (!options->wrap) {
    flex_layout_line(rects, items, 0, count, is_row, main_start, cross_start,
      main_available, cross_available, options);
    return 1;
  }

  /* Wrapped: measure each line once, then reuse the space that lines without
  ** explicit cross sizes leave over. Two passes keep the solver allocation
  ** free; line counts are small because every line holds at least one item. */
  {
    int line_count = 0;
    int explicit_total = 0;
    int flexible_lines = 0;
    int extra_line_cross = 0;
    int cursor;
    int first;

    for (first = 0; first < count;) {
      int end = flex_line_end(items, count, first, main_available, gap);
      int cross = flex_line_cross(items, first, end);
      line_count++;
      if (cross > 0) { explicit_total += cross; } else { flexible_lines++; }
      first = end;
    }
    if (flexible_lines > 0) {
      int leftover = cross_available - explicit_total;
      if (line_count > 1) { leftover -= line_gap * (line_count - 1); }
      if (leftover > 0) { extra_line_cross = leftover / flexible_lines; }
    }

    cursor = cross_start;
    for (first = 0; first < count;) {
      int end = flex_line_end(items, count, first, main_available, gap);
      int cross = flex_line_cross(items, first, end);
      if (cross <= 0) { cross = extra_line_cross; }
      flex_layout_line(rects, items, first, end, is_row, main_start, cursor,
        main_available, cross, options);
      cursor += cross + line_gap;
      first = end;
    }
  }
  return 1;
}

void ta_flex_measure(ta_Rect bounds, const ta_FlexOptions *options,
  const ta_FlexItem *items, int count, int *main_out, int *cross_out)
{
  int is_row;
  int padding;
  int gap;
  int line_gap;
  int main_extent = 0;
  int cross_extent = 0;
  int main_available;
  int i;

  if (main_out) { *main_out = 0; }
  if (cross_out) { *cross_out = 0; }
  if (!options || !items || count <= 0) { return; }

  is_row = options->direction != TA_FLEX_COLUMN;
  padding = options->padding > 0 ? options->padding : 0;
  gap = options->gap > 0 ? options->gap : 0;
  line_gap = options->line_gap > 0 ? options->line_gap : 0;
  main_available = (is_row ? bounds.w : bounds.h) - padding * 2;

  for (i = 0; i < count;) {
    int end = count;
    int line_main = 0;
    int line_cross = 0;
    if (options->wrap && main_available > 0) {
      end = flex_line_end(items, count, i, main_available, gap);
    }
    line_main = flex_line_main(items, i, end, gap);
    line_cross = flex_line_cross(items, i, end);
    if (line_main > main_extent) { main_extent = line_main; }
    if (cross_extent > 0) { cross_extent += line_gap; }
    cross_extent += line_cross;
    i = end;
  }

  if (main_out) { *main_out = main_extent + padding * 2; }
  if (cross_out) { *cross_out = cross_extent + padding * 2; }
}
