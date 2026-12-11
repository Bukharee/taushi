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

static ta_Rect tab_item_rect(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int index)
{
  const ta_UiTheme *t = ui->theme;
  ta_Font font = tab_font(ui);
  int height = t->control_sm - 4;
  int y;
  int x = rect.x;
  int i;
  (void) ctx;
  if (height > rect.h) { height = rect.h; }
  y = rect.y + (rect.h - height) / 2;
  for (i = 0; i <= index; i++) {
    int width = ctx->text_width(font, labels[i], -1) + t->pad_x * 2;
    if (i == index) { return ta_rect(x, y, width, height); }
    x += width + t->gap / 2;
  }
  return ta_rect(x, y, 0, height);
}

int ta_ui_tabs(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int count, int *active)
{
  const ta_UiTheme *t;
  int i;
  int changed = 0;
  int focus_index = -1;
  if (!ctx || !ui || !ui->theme || !labels || count <= 0 || !active) {
    return 0;
  }
  t = ui->theme;
  for (i = 0; i < count; i++) {
    ta_Rect item = tab_item_rect(ctx, ui, rect, labels, i);
    ta_Id id = tab_id(ctx, active, labels[i]);
    int hover;
    ta_update_control(ctx, id, item, i == *active ? TA_OPT_FOCUSABLE : 0);
    if (ta_accessibility_consume_press(ctx, id)) {
      ta_set_focus(ctx, id);
      if (*active != i) {
        *active = i;
        changed = 1;
      }
    }
    if (ctx->focus == id) { focus_index = i; }
    hover = ctx->hover == id;
    if (ctx->focus == id && ctx->focus_visible && t->focus_width > 0) {
      ta_ui_focus_outline(ctx, item, (float) t->radius_sm,
        t->focus_width, t->border_strong);
    }
    if (i == *active) {
      ta_Color shadow = t->shadow;
      shadow.a = 22;
      ta_ui_round_rect(ctx, item, (float) t->radius_sm, t->tab_active);
      ta_draw_rect(ctx, ta_rect(item.x + 5, item.y + item.h,
        item.w - 10, 1), shadow);
      shadow.a = 12;
      ta_draw_rect(ctx, ta_rect(item.x + 7, item.y + item.h + 1,
        item.w - 14, 1), shadow);
    } else if (hover) {
      ta_ui_round_rect(ctx, item, (float) t->radius_sm, t->tab_hover);
    }
    ta_ui_label(ctx, ui, tab_font(ui), item, labels[i],
      i == *active || hover ? t->text : t->text_muted,
      TA_UI_TEXT_CENTER);
    if ((ctx->mouse_released & TA_MOUSE_LEFT) &&
        ctx->mouse_pressed_id == id && hover && *active != i) {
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
  for (i = 0; i < count; i++) {
    ta_Id id = tab_id(ctx, active, labels[i]);
    ta_AccessibilityNode *node;
    ta_Rect item = tab_item_rect(ctx, ui, rect, labels, i);
    node = ta_accessibility_register(ctx, id, TA_ACCESSIBILITY_ROLE_TAB, item,
      labels[i], NULL);
    if (node) {
      node->is_focused = ctx->focus == id;
      node->is_selected = i == *active;
    }
  }
  return changed;
}

int ta_ui_section_header(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *title, int *open, ta_Id id)
{
  const ta_UiTheme *t;
  int hover;
  int changed = 0;
  if (!ctx || !ui || !ui->theme || !title) { return 0; }
  t = ui->theme;
  if (!id) { id = ta_get_id(ctx, title, (int) strlen(title)); }
  ta_update_control(ctx, id, rect, TA_OPT_FOCUSABLE);
  hover = ctx->hover == id;
  if (ctx->focus == id && ctx->focus_visible && t->focus_width > 0) {
    ta_ui_focus_outline(ctx, rect, (float) t->radius_xs, t->focus_width,
      t->border_strong);
  }
  if (hover) {
    ta_ui_round_rect(ctx, tui_inset(rect, 1), (float) t->radius_xs,
      t->surface_hover);
  }
  {
    ta_Rect lr = tui_inset(rect, t->pad_x);
    ta_ui_label(ctx, ui, ui->fonts.label, lr, title,
      hover ? t->text : t->text_muted, TA_UI_TEXT_LEFT);
  }
  {
    int s = t->icon_size - 2;
    ta_Rect ir = ta_rect(rect.x + rect.w - t->pad_x - s,
      rect.y + (rect.h - s) / 2, s, s);
    ta_ui_icon(ctx, ui, (open && *open) ? TA_UI_ICON_CHEVRON_DOWN
      : TA_UI_ICON_CHEVRON_RIGHT, ir, t->text_muted);
  }
  if (open &&
      (ta_accessibility_consume_press(ctx, id) ||
       ((ctx->mouse_released & TA_MOUSE_LEFT) &&
         ctx->mouse_pressed_id == id && hover) ||
       (ctx->focus == id &&
         ((ctx->key_released & TA_KEY_SPACE) ||
          (ctx->key_pressed & TA_KEY_RETURN))))) {
    *open = !*open;
    changed = 1;
  }
  {
    ta_AccessibilityNode *node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_DISCLOSURE, rect, title, NULL);
    if (node) {
      node->is_focused = ctx->focus == id;
      node->is_expanded = open ? *open : 0;
    }
  }
  return changed;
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
