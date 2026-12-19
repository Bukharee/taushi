/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"

static ta_Id tab_id(ta_Context *ctx, const int *active, const char *label) {
  ta_Id id;
  /* Include the tab strip's state pointer so two strips with the same labels
  ** do not share focus, hover or accessibility identity. */
  ta_push_id(ctx, &active, (int) sizeof(active));
  id = ta_get_id(ctx, label, (int) strlen(label));
  ta_pop_id(ctx);
  return id;
}

static ta_Font tab_font(const ta_Ui *ui)
{
  if (ui->fonts.tab) { return ui->fonts.tab; }
  if (ui->fonts.caption) { return ui->fonts.caption; }
  return ui->fonts.label;
}

int ta_ui_tabs_width(ta_Context *ctx, const ta_Ui *ui,
  const char *const *labels, int count)
{
  const ta_UiTheme *t;
  ta_Font font;
  int width = 0;
  int i;
  if (!ctx || !ui || !ui->theme || !labels || count <= 0) { return 0; }
  t = ui->theme;
  font = tab_font(ui);
  for (i = 0; i < count; i++) {
    width += ctx->text_width(font, labels[i], -1) + t->pad_x * 2;
    if (i + 1 < count) { width += t->gap / 2; }
  }
  return width;
}

/* One tab's rect, walking the labels from the start. O(index), and only used
** when the tab count is past the fixed flex storage. */
static ta_Rect tab_item_rect(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int index)
{
  const ta_UiTheme *t = ui->theme;
  ta_Font font = tab_font(ui);
  int height = t->control_sm - 4;
  int y;
  int x = rect.x;
  int i;
  if (height > rect.h) { height = rect.h; }
  y = rect.y + (rect.h - height) / 2;
  for (i = 0; i <= index; i++) {
    int width = ctx->text_width(font, labels[i], -1) + t->pad_x * 2;
    if (i == index) { return ta_rect(x, y, width, height); }
    x += width + t->gap / 2;
  }
  return ta_rect(x, y, 0, height);
}

/* Solve every tab rect once. Returns `count` on success, or 0 when the tabs do
** not fit the fixed storage and the caller has to fall back to tab_item_rect.
** Fixed bases plus a gap reproduce the cumulative placement exactly, so the
** flex path and the fallback agree. */
static int tab_layout(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int count, ta_Rect *rects)
{
  const ta_UiTheme *t = ui->theme;
  ta_Font font = tab_font(ui);
  ta_FlexOptions options;
  ta_FlexItem items[TA_MAX_WIDTHS];
  int i;
  if (count <= 0 || count > TA_MAX_WIDTHS) { return 0; }
  memset(&options, 0, sizeof(options));
  memset(items, 0, sizeof(items));
  options.direction = TA_FLEX_ROW;
  options.justify = TA_FLEX_START;
  options.align = TA_FLEX_ALIGN_CENTER;
  options.gap = t->gap / 2;
  for (i = 0; i < count; i++) {
    items[i].basis = ctx->text_width(font, labels[i], -1) + t->pad_x * 2;
    items[i].cross = t->control_sm - 4;
    if (items[i].cross > rect.h) { items[i].cross = rect.h; }
  }
  return ta_flex_layout(rect, &options, items, count, rects) ? count : 0;
}

static ta_TabMotionState *tab_motion_get(ta_Context *ctx, const void *key)
{
  int i;
  for (i = 0; i < ctx->tab_motion_count; i++) {
    if (ctx->tab_motions[i].key == key) { return &ctx->tab_motions[i]; }
  }
  if (ctx->tab_motion_count < TA_TAB_MOTION_CAPACITY) {
    ta_TabMotionState *state = &ctx->tab_motions[ctx->tab_motion_count++];
    memset(state, 0, sizeof(*state));
    state->key = key;
    return state;
  }
  return NULL;
}

/* Solved rects when the row fits the fixed storage; NULL falls back to walking
** the labels, which is the only path for very long tab bars. */
static ta_Rect tab_rect(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, const ta_Rect *rects, int index)
{
  if (rects) { return rects[index]; }
  return tab_item_rect(ctx, ui, rect, labels, index);
}

static ta_Rect tab_motion_update(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, const ta_Rect *rects, int count, const void *key,
  int active, double duration)
{
  ta_TabMotionState *state = tab_motion_get(ctx, key);
  ta_Rect target = tab_rect(ctx, ui, rect, labels, rects, active);
  ta_Rect previous_target;
  ta_Rect current;
  double elapsed;
  float t;
  if (!state) { return target; }
  if (state->count != count || duration <= 0.0 || ctx->reduced_motion) {
    state->count = count;
    state->to_index = active;
    state->from_rect = target;
    state->current_rect = target;
    state->duration = duration > 0.0 ? duration : 0.0;
    state->start_time = ctx->time - state->duration;
    return target;
  }
  state->duration = duration;
  previous_target = tab_rect(ctx, ui, rect, labels, rects, state->to_index);
  if (ctx->time <= 0.0 || state->duration <= 0.0) {
    t = 1.0f;
  } else {
    elapsed = ctx->time - state->start_time;
    t = (float) (elapsed / state->duration);
    if (t < 0.0f) { t = 0.0f; }
    if (t > 1.0f) { t = 1.0f; }
    t = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
  }
  current = ta_rect(
    state->from_rect.x + (int) ((previous_target.x - state->from_rect.x) * t),
    state->from_rect.y + (int) ((previous_target.y - state->from_rect.y) * t),
    state->from_rect.w + (int) ((previous_target.w - state->from_rect.w) * t),
    state->from_rect.h + (int) ((previous_target.h - state->from_rect.h) * t));
  if (active != state->to_index) {
    state->from_rect = current;
    state->to_index = active;
    state->start_time = ctx->time;
    if (ctx->time <= 0.0) {
      state->from_rect = target;
      state->current_rect = target;
      return target;
    }
  } else {
    state->current_rect = (t >= 1.0f) ? previous_target : current;
  }
  return state->current_rect;
}

int ta_ui_tabs(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int count, int *active)
{
  const ta_UiTheme *t;
  ta_Rect item_rects[TA_MAX_WIDTHS];
  const ta_Rect *rects;
  int i;
  int changed = 0;
  int focus_index = -1;
  if (!ctx || !ui || !ui->theme || !labels || count <= 0 || !active) {
    return 0;
  }
  t = ui->theme;
  rects = tab_layout(ctx, ui, rect, labels, count, item_rects)
    ? item_rects : NULL;
  for (i = 0; i < count; i++) {
    ta_Rect item = tab_rect(ctx, ui, rect, labels, rects, i);
    ta_Id id = tab_id(ctx, active, labels[i]);
    ta_update_control(ctx, id, item, i == *active ? TA_OPT_FOCUSABLE : 0);
    if (ctx->hover == id) { ta_set_cursor(ctx, TA_CURSOR_HAND); }
    if (ta_accessibility_consume_press(ctx, id)) {
      ta_set_focus(ctx, id);
      if (*active != i) {
        *active = i;
        changed = 1;
      }
    }
    if (ctx->focus == id) { focus_index = i; }
    if (i != *active && ctx->hover == id) {
      ta_ui_round_rect(ctx, item, (float) t->radius_sm, t->tab_hover);
    }
  }
  {
    ta_Rect pill = tab_motion_update(ctx, ui, rect, labels, rects, count, active,
      *active, (double) t->motion_control);
    ta_Color shadow = t->shadow;
    shadow.a = 22;
    ta_draw_rect(ctx, ta_rect(pill.x + 5, pill.y + pill.h,
      pill.w - 10, 1), shadow);
    shadow.a = 12;
    ta_draw_rect(ctx, ta_rect(pill.x + 7, pill.y + pill.h + 1,
      pill.w - 14, 1), shadow);
    ta_ui_round_rect(ctx, pill, (float) t->radius_sm, t->tab_active);
  }
  for (i = 0; i < count; i++) {
    ta_Rect item = tab_rect(ctx, ui, rect, labels, rects, i);
    ta_Id id = tab_id(ctx, active, labels[i]);
    int hover = ctx->hover == id;
    if (ctx->focus == id && ctx->focus_visible && t->focus_width > 0) {
      ta_ui_focus_outline(ctx, item, (float) t->radius_sm,
        t->focus_width, t->focus_ring);
    }
    ta_ui_label(ctx, ui, tab_font(ui), item, labels[i],
      i == *active || hover ? t->text : t->text_muted,
      TA_UI_TEXT_CENTER);
    if (ta_control_released(ctx, id, item) && *active != i) {
      *active = i;
      changed = 1;
    }
  }
  if (focus_index >= 0) {
    int target = -1;
    if (ctx->key_pressed & TA_KEY_LEFT) {
      target = (focus_index + count - 1) % count;
    }
    if (ctx->key_pressed & TA_KEY_RIGHT) {
      target = (focus_index + 1) % count;
    }
    if (ctx->key_pressed & TA_KEY_HOME) { target = 0; }
    if (ctx->key_pressed & TA_KEY_END) { target = count - 1; }
    if ((ctx->key_pressed & TA_KEY_RETURN) ||
        (ctx->key_released & TA_KEY_SPACE)) {
      target = focus_index;
    }
    if (target >= 0) {
      if (*active != target) {
        *active = target;
        changed = 1;
      }
      if (target != focus_index) {
        ta_set_focus(ctx, tab_id(ctx, active, labels[target]));
      }
    }
  }
  {
    ta_AccessibilityNode *group_node = ta_accessibility_open_group(ctx,
      tab_id(ctx, active, "!tab-group"),
      TA_ACCESSIBILITY_ROLE_TAB_GROUP, rect, NULL);
    if (group_node) {
      group_node->has_active_descendant = 1;
      group_node->active_descendant = tab_id(ctx, active, labels[*active]);
    }
  }
  for (i = 0; i < count; i++) {
    ta_Id id = tab_id(ctx, active, labels[i]);
    ta_AccessibilityNode *node;
    ta_Rect item = tab_rect(ctx, ui, rect, labels, rects, i);
    node = ta_accessibility_register(ctx, id, TA_ACCESSIBILITY_ROLE_TAB, item,
      labels[i], NULL);
    if (node) {
      node->is_focused = ctx->focus == id ||
        (ctx->focus == tab_id(ctx, active, labels[*active]) && i == *active);
      node->is_selected = i == *active;
      node->position_in_set = i + 1;
      node->size_of_set = count;
    }
  }
  ta_accessibility_close_group(ctx);
  return changed;
}

int ta_ui_section_header_ex(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *title, int *open, ta_Id id,
  const ta_UiSectionHeaderOptions *options)
{
  const ta_UiTheme *t;
  ta_Font font;
  int hover;
  int changed = 0;
  int open_icon;
  int closed_icon;
  int icon_inset;
  int icon_size;
  int hover_bleed;
  ta_Rect hover_rect;
  if (!ctx || !ui || !ui->theme || !title) { return 0; }
  t = ui->theme;
  if (!id) { id = ta_get_id(ctx, title, (int) strlen(title)); }
  font = options && options->font ? options->font : ui->fonts.label;
  open_icon = options && options->open_icon > 0
    ? options->open_icon : TA_UI_ICON_CHEVRON_DOWN;
  closed_icon = options && options->closed_icon > 0
    ? options->closed_icon : TA_UI_ICON_CHEVRON_RIGHT;
  icon_inset = options && options->icon_inset > 0
    ? options->icon_inset : t->pad_x;
  icon_size = options && options->icon_size > 0
    ? options->icon_size : t->icon_size - 2;
  hover_bleed = options ? options->hover_bleed : 0;
  if (icon_size < 6) { icon_size = 6; }
  ta_update_control(ctx, id, rect, TA_OPT_FOCUSABLE);
  hover = ctx->hover == id;
  if (hover && open) { ta_set_cursor(ctx, TA_CURSOR_HAND); }
  if (ctx->focus == id && ctx->focus_visible && t->focus_width > 0) {
    ta_ui_focus_outline(ctx, rect, (float) t->radius_xs, t->focus_width,
      t->focus_ring);
  }
  hover_rect = hover_bleed > 0
    ? ta_rect(rect.x - hover_bleed, rect.y + 1,
        rect.w + hover_bleed * 2, rect.h - 2)
    : tui_inset(rect, 1);
  if (hover) {
    ta_ui_round_rect(ctx, hover_rect, (float) t->radius_xs,
      t->surface_hover);
  }
  {
    int label_width = rect.w - t->pad_x - icon_inset - icon_size -
      t->pad_x / 2;
    ta_Rect label_rect = ta_rect(rect.x + t->pad_x, rect.y,
      label_width > 0 ? label_width : 0, rect.h);
    int bright = options && options->label_always_bright;
    ta_ui_label(ctx, ui, font, label_rect, title,
      bright || hover ? t->text : t->text_muted, TA_UI_TEXT_LEFT);
  }
  {
    int icon_x;
    if (options && options->icon_follows_title) {
      int title_width = ctx->text_width(font, title, -1);
      int gap = options->icon_gap > 0 ? options->icon_gap : t->gap / 2;
      icon_x = rect.x + t->pad_x + title_width + gap;
      if (icon_x + icon_size > rect.x + rect.w - icon_inset) {
        icon_x = rect.x + rect.w - icon_inset - icon_size;
      }
    } else {
      icon_x = rect.x + rect.w - icon_inset - icon_size;
    }
    {
      ta_Rect ir = ta_rect(icon_x,
        rect.y + (rect.h - icon_size) / 2, icon_size, icon_size);
      ta_ui_icon(ctx, ui, (open && *open) ? open_icon : closed_icon, ir,
        t->text_muted);
    }
  }
  if (open &&
      (ta_accessibility_consume_press(ctx, id) ||
       ta_control_released(ctx, id, rect) ||
       (ctx->focus == id &&
         ((ctx->key_released & TA_KEY_SPACE) ||
          (ctx->key_pressed & TA_KEY_RETURN))))) {
    *open = !*open;
    changed = 1;
  }
  {
    ta_AccessibilityNode *node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_HEADING, rect, title, NULL);
    if (node) {
      node->is_focused = ctx->focus == id;
      node->is_expanded = open ? *open : 0;
    }
  }
  return changed;
}

int ta_ui_section_header(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *title, int *open, ta_Id id)
{
  return ta_ui_section_header_ex(ctx, ui, rect, title, open, id, NULL);
}

void ta_ui_badge(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *text, ta_Color bg, ta_Color fg)
{
  const ta_UiTheme *t;
  if (!ctx || !ui || !ui->theme || !text) { return; }
  t = ui->theme;
  ta_ui_round_rect(ctx, rect, (float) t->radius_xs, bg);
  ta_ui_label(ctx, ui, ui->fonts.label, rect, text, fg,
    TA_UI_TEXT_CENTER);
}
