/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"

#include <stdio.h>

int ta_ui_text_input(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  char *buffer, int capacity, ta_Id id, const char *placeholder, int flags)
{
  const ta_UiTheme *t;
  ta_Color fill, border;
  int focus, hover;
  int res;
  int textbox_options;
  if (!ctx || !ui || !ui->theme || !buffer || capacity <= 0) { return 0; }
  t = ui->theme;
  focus = ctx->focus == id;
  hover = ctx->hover == id;
  /* Focus is a ring around the field, not a tinted fill. A tinted field
  ** changes the perceived value area and reads as selection, not focus. */
  fill = hover ? t->input_hover : t->input;
  border = (flags & TA_UI_PLAIN) ? tui_with_alpha(t->border, 0) : t->border;
  if (focus && t->focus_width > 0) {
    ta_ui_round_rect(ctx, tui_expand(rect, t->focus_width),
      (float) (t->radius_md + t->focus_width), t->focus_ring);
  }
  ta_ui_frame(ctx, ui, rect, fill, border, (float) t->radius_md,
    (border.a > 0) ? t->border_width : 0);
  textbox_options = TA_OPT_NOFRAME |
    ((flags & TA_UI_DISABLED) ? TA_OPT_NOINTERACT : 0) |
    ((flags & TA_UI_NUMERIC) ? TA_OPT_NUMERIC : 0);
  res = ta_textbox_raw(ctx, buffer, capacity, id, rect, textbox_options);
  if (buffer[0] == '\0' && placeholder && ctx->focus != id) {
    ta_Rect pr = tui_inset(rect, t->pad_x);
    ta_ui_label(ctx, ui, ui->fonts.body, pr, placeholder,
      t->text_faint, TA_UI_TEXT_LEFT);
  }
  return res;
}

int ta_ui_slider(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, float *value, float min, float max, const char *suffix,
  int precision)
{
  const ta_UiTheme *t;
  ta_Id id;
  int hover, focus;
  int res = 0;
  int value_w;
  ta_Rect value_rect;
  char buf[64];
  float pct;
  if (!ctx || !ui || !ui->theme || !value) { return 0; }
  t = ui->theme;
  id = ta_get_id(ctx, &value, (int) sizeof(value));
  ta_update_control(ctx, id, rect, 0);
  hover = ctx->hover == id;
  focus = ctx->focus == id;
  if (focus && (ctx->mouse_down & TA_MOUSE_LEFT) && rect.w > 0) {
    float nv;
    pct = (float) (ctx->mouse_pos.x - rect.x) / (float) rect.w;
    pct = tui_clampf(pct, 0.0f, 1.0f);
    nv = min + pct * (max - min);
    if (nv != *value) { *value = nv; res |= TA_RES_CHANGE; }
  }
  pct = max > min ? (*value - min) / (max - min) : 0.0f;
  pct = tui_clampf(pct, 0.0f, 1.0f);
  ta_ui_frame(ctx, ui, rect,
    hover ? t->surface_hover : t->input, tui_with_alpha(t->border, 0),
    (float) t->radius_md, 0);
  if (pct > 0.0f) {
    ta_Rect fill = rect;
    fill.w = (int) ((float) rect.w * pct);
    if (fill.w > 0) {
      ta_ui_round_rect(ctx, fill, (float) t->radius_md,
        focus || hover ? t->surface_pressed : t->surface_hover);
    }
  }
  if (label) {
    ta_Rect lr = tui_inset(rect, t->pad_x);
    ta_ui_label(ctx, ui, ui->fonts.label, lr, label, t->text_muted,
      TA_UI_TEXT_LEFT);
  }
  snprintf(buf, sizeof(buf), "%.*f%s", precision, (double) *value,
    suffix ? suffix : "");
  value_w = ctx->text_width(ui->fonts.mono, buf, (int) strlen(buf));
  value_rect = tui_inset(rect, t->pad_x);
  value_rect.x = rect.x + rect.w - t->pad_x - value_w;
  value_rect.w = value_w + 1;
  ta_ui_label(ctx, ui, ui->fonts.mono, value_rect, buf, t->text,
    TA_UI_TEXT_LEFT);
  return res;
}

int ta_ui_checkbox(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, int *checked)
{
  const ta_UiTheme *t;
  ta_Id id;
  int hover;
  int res = 0;
  int size;
  ta_Rect box;
  if (!ctx || !ui || !ui->theme || !checked) { return 0; }
  t = ui->theme;
  id = ta_get_id(ctx, &checked, (int) sizeof(checked));
  ta_update_control(ctx, id, rect, 0);
  hover = ctx->hover == id;
  if ((ctx->mouse_pressed & TA_MOUSE_LEFT) && hover) {
    *checked = !*checked;
    res |= TA_RES_CHANGE;
  }
  ta_ui_frame(ctx, ui, rect,
    hover ? t->surface_hover : t->input, tui_with_alpha(t->border, 0),
    (float) t->radius_md, 0);
  if (label) {
    ta_Rect lr = tui_inset(rect, t->pad_x);
    lr.w -= 18;
    ta_ui_label(ctx, ui, ui->fonts.label, lr, label, t->text_muted,
      TA_UI_TEXT_LEFT);
  }
  size = 12;
  box = ta_rect(rect.x + rect.w - t->pad_x - size,
    rect.y + (rect.h - size) / 2, size, size);
  ta_ui_frame(ctx, ui, box,
    *checked ? t->brand : tui_with_alpha(t->surface, 0), t->border_strong,
    (float) t->radius_xs, t->border_width);
  if (*checked) {
    ta_Rect ir = tui_inset(box, 2);
    ta_ui_icon(ctx, ui, TA_UI_ICON_CHECK, ir, t->brand_text);
  }
  return res;
}
