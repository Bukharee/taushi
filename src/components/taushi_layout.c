/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT License. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"

/*
** App layout helpers. These are plain rect arithmetic over caller-owned
** rectangles: no allocation, no hidden state, and nothing here knows about a
** context or a frame. They exist so panels, docks and forms do not accumulate
** hand-written `x + w + gap` math in application code.
*/

static int layout_gap(int gap)
{
  return gap > 0 ? gap : 0;
}

static int layout_size(int size)
{
  return size > 0 ? size : 0;
}

/* `first_size` is clamped to the bounds, so a too-large fixed region cannot
** push the second one outside the parent. */
void ta_ui_split_row(ta_Rect bounds, int gap, int first_size,
  ta_Rect *first, ta_Rect *second)
{
  int spacing = layout_gap(gap);
  int size = layout_size(first_size);
  int remaining;
  if (size > bounds.w) { size = bounds.w; }
  if (first) { *first = ta_rect(bounds.x, bounds.y, size, bounds.h); }
  if (!second) { return; }
  remaining = bounds.w - size - spacing;
  if (remaining < 0) { remaining = 0; }
  *second = ta_rect(bounds.x + size + spacing, bounds.y, remaining, bounds.h);
}

void ta_ui_split_column(ta_Rect bounds, int gap, int first_size,
  ta_Rect *first, ta_Rect *second)
{
  int spacing = layout_gap(gap);
  int size = layout_size(first_size);
  int remaining;
  if (size > bounds.h) { size = bounds.h; }
  if (first) { *first = ta_rect(bounds.x, bounds.y, bounds.w, size); }
  if (!second) { return; }
  remaining = bounds.h - size - spacing;
  if (remaining < 0) { remaining = 0; }
  *second = ta_rect(bounds.x, bounds.y + size + spacing, bounds.w, remaining);
}
