/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"

#define TA_UI_TOOLTIP_MAX_WIDTH 360

static ta_Rect tooltip_frame_rect(ta_Context *ctx, const ta_Ui *ui,
  ta_Rect target, const char *text)
{
  const ta_UiTheme *theme = ui->theme;
  ta_Font font = tui_font_for_size(ui, TA_UI_CONTROL_SM);
  int text_width = ctx->text_width(font, text, (int) strlen(text));
  int width = text_width + theme->pad_x * 2;
  int height = ctx->text_height(font) + theme->pad_y * 2;
  int x;
  int y;
  ta_Rect bounds = ta_get_screen_bounds(ctx);
  int max_width = TA_UI_TOOLTIP_MAX_WIDTH;
  if (bounds.w > 0 && bounds.w < max_width) { max_width = bounds.w; }
  if (width > max_width) { width = max_width; }
  x = target.x + (target.w - width) / 2;
  y = target.y - height - theme->gap / 2;
  if (bounds.w > 0 && bounds.h > 0) {
    if (y < bounds.y) { y = target.y + target.h + theme->gap / 2; }
    if (y + height > bounds.y + bounds.h) {
      y = bounds.y + bounds.h - height;
    }
    if (y < bounds.y) { y = bounds.y; }
    if (x < bounds.x) { x = bounds.x; }
    if (x + width > bounds.x + bounds.w) {
      x = bounds.x + bounds.w - width;
    }
    if (x < bounds.x) { x = bounds.x; }
  } else {
    if (y < 0) { y = target.y + target.h + theme->gap / 2; }
    if (x < 0) { x = 0; }
  }
  return ta_rect(x, y, width, height);
}

static void tooltip_draw(ta_Context *ctx, const ta_Ui *ui, ta_Rect target,
  const char *text, ta_Id id)
{
  const ta_UiTheme *theme = ui->theme;
  ta_Font font = tui_font_for_size(ui, TA_UI_CONTROL_SM);
  ta_Rect frame = tooltip_frame_rect(ctx, ui, target, text);
  int margin = theme->shadow_size > 0 ? theme->shadow_size : 0;
  ta_Rect bounds = tui_expand(frame, margin);
  ta_Rect label_rect = frame;
  int open;
  ta_push_id(ctx, &id, (int) sizeof(id));
  open = ta_begin_overlay_at(ctx, "!tooltip", bounds);
  ta_pop_id(ctx);
  if (!open) { return; }
  ta_ui_shadow(ctx, ui, frame, (float) theme->radius_sm);
  ta_ui_frame(ctx, ui, frame, theme->surface_raised, theme->border_strong,
    (float) theme->radius_sm, theme->border_width);
  label_rect.x += theme->pad_x;
  label_rect.w -= theme->pad_x * 2;
  ta_ui_label(ctx, ui, font, label_rect, text, theme->text,
    TA_UI_TEXT_LEFT);
  ta_end_window(ctx);
}

void ta_ui_tooltip(ta_Context *ctx, const ta_Ui *ui, ta_Rect target,
  const char *text, ta_Id id, double delay)
{
  int over;
  int has_input;
  if (!ctx || !ui || !ui->theme || !text || !text[0] || !id) { return; }
  if (ctx->popup_modal) {
    if (ctx->ui_tooltip_id == id) {
      ctx->ui_tooltip_id = 0;
      ctx->ui_tooltip_frame = 0;
      ctx->ui_tooltip_start = 0.0;
    }
    return;
  }
  has_input = (ctx->mouse_pressed | ctx->mouse_released |
    ctx->key_pressed | ctx->key_released) != 0 ||
    ctx->scroll_delta.x != 0 || ctx->scroll_delta.y != 0 ||
    ctx->edit_event_count > 0 || ctx->composition_text[0] != '\0';
  over = ta_mouse_over(ctx, target);
  if (has_input || !over) {
    if (ctx->ui_tooltip_id == id) {
      ctx->ui_tooltip_id = 0;
      ctx->ui_tooltip_frame = 0;
      ctx->ui_tooltip_start = 0.0;
    }
    return;
  }
  if (ctx->ui_tooltip_id != id ||
      ctx->ui_tooltip_frame + 1 < ctx->frame) {
    ctx->ui_tooltip_id = id;
    ctx->ui_tooltip_start = ctx->time;
  }
  ctx->ui_tooltip_delay = delay;
  ctx->ui_tooltip_frame = ctx->frame;
  if (ctx->time - ctx->ui_tooltip_start < delay) { return; }
  tooltip_draw(ctx, ui, target, text, id);
}
