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

ta_Rect ta_ui_center(ta_Rect bounds, int width, int height)
{
  int box_width = layout_size(width);
  int box_height = layout_size(height);
  if (box_width > bounds.w) { box_width = bounds.w; }
  if (box_height > bounds.h) { box_height = bounds.h; }
  return ta_rect(bounds.x + (bounds.w - box_width) / 2,
    bounds.y + (bounds.h - box_height) / 2, box_width, box_height);
}

void ta_ui_form_row(ta_Rect row, int label_width, int gap,
  ta_Rect *label, ta_Rect *control)
{
  ta_GridOptions options;
  ta_GridTrack columns[2];
  ta_GridTrack rows[1];
  ta_GridPlacement cells[2];
  ta_Rect rects[2];
  int width = layout_size(label_width);
  if (width > row.w) { width = row.w; }

  memset(&options, 0, sizeof(options));
  options.column_gap = layout_gap(gap);
  columns[0].fixed = width;
  columns[0].weight = 0;
  columns[1].fixed = 0;
  columns[1].weight = 1;
  rows[0].fixed = 0;
  rows[0].weight = 1;
  cells[0].column = 0;
  cells[0].row = 0;
  cells[0].column_span = 1;
  cells[0].row_span = 1;
  cells[1] = cells[0];
  cells[1].column = 1;
  ta_grid_layout(row, &options, columns, 2, rows, 1, cells, 2, rects);
  if (label) { *label = rects[0]; }
  if (control) { *control = rects[1]; }
}

void ta_ui_stack_begin(ta_UiStack *stack, ta_Rect bounds, int gap)
{
  if (!stack) { return; }
  memset(stack, 0, sizeof(*stack));
  stack->bounds = bounds;
  stack->gap = layout_gap(gap);
}

ta_Rect ta_ui_stack_row(ta_UiStack *stack, int height)
{
  ta_Rect row;
  int size;
  if (!stack) { return ta_rect(0, 0, 0, 0); }
  size = layout_size(height);
  row = ta_rect(stack->bounds.x, stack->bounds.y + stack->cursor,
    stack->bounds.w, size);
  stack->cursor += size + stack->gap;
  return row;
}

ta_Rect ta_ui_stack_rest(ta_UiStack *stack)
{
  int remaining;
  ta_Rect row;
  if (!stack) { return ta_rect(0, 0, 0, 0); }
  remaining = stack->bounds.h - stack->cursor;
  if (remaining < 0) { remaining = 0; }
  row = ta_rect(stack->bounds.x, stack->bounds.y + stack->cursor,
    stack->bounds.w, remaining);
  stack->cursor = stack->bounds.h;
  return row;
}

int ta_ui_stack_button(ta_Context *ctx, const ta_Ui *ui, ta_UiStack *stack,
  int height, const ta_UiButtonDesc *desc, ta_Rect *rect_out)
{
  ta_Rect row = ta_ui_stack_row(stack, height);
  if (rect_out) { *rect_out = row; }
  return ta_ui_button(ctx, ui, row, desc);
}

int ta_ui_stack_form_input(ta_Context *ctx, const ta_Ui *ui, ta_UiStack *stack,
  int height, int label_width, const char *label, char *buffer, int capacity,
  ta_Id id, const char *placeholder, int flags)
{
  const ta_UiTheme *theme;
  ta_Rect row;
  ta_Rect label_rect;
  ta_Rect control;
  if (!ui || !ui->theme) { return 0; }
  theme = ui->theme;
  row = ta_ui_stack_row(stack, height);
  ta_ui_form_row(row, label_width, theme->gap, &label_rect, &control);
  if (label) {
    ta_ui_label(ctx, ui, ui->fonts.label, label_rect, label,
      theme->text_muted, TA_UI_TEXT_LEFT);
  }
  return ta_ui_text_input(ctx, ui, control, buffer, capacity, id, placeholder,
    flags);
}

int ta_ui_stack_used(const ta_UiStack *stack)
{
  return stack ? stack->cursor : 0;
}

int ta_ui_stack_room(const ta_UiStack *stack)
{
  int remaining;
  if (!stack) { return 0; }
  remaining = stack->bounds.h - stack->cursor;
  return remaining > 0 ? remaining : 0;
}

void ta_ui_dock(ta_Rect bounds, const ta_UiDockSizes *sizes, ta_UiDock *dock)
{
  ta_Rect rest = bounds;
  int gap = sizes ? layout_gap(sizes->gap) : 0;
  int header, footer, sidebar;

  if (!dock) { return; }
  /* A region the caller did not ask for collapses against its own edge, so it
  ** still has a sane anchor if someone draws into it. */
  dock->header = ta_rect(bounds.x, bounds.y, bounds.w, 0);
  dock->footer = ta_rect(bounds.x, bounds.y + bounds.h, bounds.w, 0);
  dock->sidebar = ta_rect(bounds.x, bounds.y, 0, bounds.h);
  dock->main = bounds;
  if (!sizes) { return; }

  header = layout_size(sizes->header);
  if (header > rest.h) { header = rest.h; }
  if (header > 0) {
    dock->header = ta_rect(rest.x, rest.y, rest.w, header);
    rest.y += header + gap;
    rest.h -= header + gap;
    if (rest.h < 0) { rest.h = 0; }
  }

  /* The footer keeps the bottom edge, so the gap above it belongs to the
  ** growing main region. */
  footer = layout_size(sizes->footer);
  if (footer > rest.h) { footer = rest.h; }
  if (footer > 0) {
    dock->footer = ta_rect(rest.x, rest.y + rest.h - footer, rest.w, footer);
    rest.h -= footer + gap;
    if (rest.h < 0) { rest.h = 0; }
  }

  sidebar = layout_size(sizes->sidebar);
  if (sidebar > rest.w) { sidebar = rest.w; }
  if (sidebar > 0) {
    dock->sidebar = ta_rect(rest.x, rest.y, sidebar, rest.h);
    rest.x += sidebar + gap;
    rest.w -= sidebar + gap;
    if (rest.w < 0) { rest.w = 0; }
  }

  dock->main = rest;
}
