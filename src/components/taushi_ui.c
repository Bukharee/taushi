/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"


void ta_ui_init(ta_Ui *ui, const ta_UiTheme *theme, ta_UiFonts fonts,
  ta_UiIconFn draw_icon, void *icon_user)
{
  if (!ui) { return; }
  memset(ui, 0, sizeof(*ui));
  ui->theme = theme;
  ui->fonts = fonts;
  ui->draw_icon = draw_icon;
  ui->icon_user = icon_user;
}

void ta_ui_round_rect(ta_Context *ctx, ta_Rect rect, float radius,
  ta_Color color)
{
  ta_GpuCommand *cmd;
  float max_radius;
  if (!ctx || rect.w <= 0 || rect.h <= 0 || color.a == 0) { return; }
  cmd = ta_push_command(ctx, TA_GPU_RECT);
  cmd->x = (float) rect.x;
  cmd->y = (float) rect.y;
  cmd->w = (float) rect.w;
  cmd->h = (float) rect.h;
  cmd->color = color;
  max_radius = (float) (rect.w < rect.h ? rect.w : rect.h) * 0.5f;
  if (radius > max_radius) { radius = max_radius; }
  if (radius < 0.0f) { radius = 0.0f; }
  cmd->p0 = radius;
}

void ta_ui_focus_outline(ta_Context *ctx, ta_Rect rect, int thickness,
  ta_Color color)
{
  if (!ctx || thickness <= 0 || color.a == 0) { return; }
  ta_draw_rect(ctx, ta_rect(rect.x - thickness, rect.y - thickness,
    rect.w + thickness * 2, thickness), color);
  ta_draw_rect(ctx, ta_rect(rect.x - thickness, rect.y + rect.h,
    rect.w + thickness * 2, thickness), color);
  ta_draw_rect(ctx, ta_rect(rect.x - thickness, rect.y, thickness, rect.h),
    color);
  ta_draw_rect(ctx, ta_rect(rect.x + rect.w, rect.y, thickness, rect.h),
    color);
}

void ta_ui_circle_ring(ta_Context *ctx, ta_Rect rect, int thickness,
  ta_Color color)
{
  ta_GpuCommand *cmd;
  if (!ctx || rect.w <= 0 || rect.h <= 0 || thickness <= 0 ||
      color.a == 0) {
    return;
  }
  cmd = ta_push_command(ctx, TA_GPU_RING);
  cmd->x = (float) rect.x;
  cmd->y = (float) rect.y;
  cmd->w = (float) rect.w;
  cmd->h = (float) rect.h;
  cmd->color = color;
  cmd->p0 = (float) thickness;
}

void ta_ui_shadow(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  float radius)
{
  int i;
  const ta_UiTheme *t;
  if (!ctx || !ui || !ui->theme) { return; }
  t = ui->theme;
  if (t->shadow_size <= 0 || t->shadow.a == 0) { return; }
  for (i = t->shadow_size; i > 0; i--) {
    ta_Rect s = tui_expand(rect, i);
    ta_Color c = t->shadow;
    c.a = (unsigned char) (t->shadow.a / (unsigned) (t->shadow_size + 1));
    s.y += 1;
    ta_ui_round_rect(ctx, s, radius + (float) i, c);
  }
}

void ta_ui_frame(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  ta_Color fill, ta_Color border, float radius, int border_width)
{
  (void) ui;
  if (!ctx) { return; }
  if (border_width > 0 && border.a > 0) {
    ta_Rect inner = tui_inset(rect, border_width);
    ta_ui_round_rect(ctx, rect, radius, border);
    if (inner.w > 0 && inner.h > 0 && fill.a > 0) {
      float r = radius - (float) border_width;
      if (r < 0.0f) { r = 0.0f; }
      ta_ui_round_rect(ctx, inner, r, fill);
    }
  } else if (fill.a > 0) {
    ta_ui_round_rect(ctx, rect, radius, fill);
  }
}

void ta_ui_icon(ta_Context *ctx, const ta_Ui *ui, int icon,
  ta_Rect rect, ta_Color color)
{
  if (!ctx || !ui || icon == 0) { return; }
  if (ui->draw_icon) {
    ui->draw_icon(ui->icon_user, ctx, icon, rect, color);
  } else {
    ta_draw_icon(ctx, icon, rect, color);
  }
}

void ta_ui_label(ta_Context *ctx, const ta_Ui *ui, ta_Font font,
  ta_Rect rect, const char *text, ta_Color color, int align)
{
  int w, h, x, y;
  int len;
  (void) ui;
  if (!ctx || !text || rect.w <= 0 || rect.h <= 0 || color.a == 0) {
    return;
  }
  len = (int) strlen(text);
  w = ctx->text_width(font, text, len);
  h = ctx->text_height(font);
  if (align == TA_UI_TEXT_RIGHT) { x = rect.x + rect.w - w; }
  else if (align == TA_UI_TEXT_CENTER) { x = rect.x + (rect.w - w) / 2; }
  else { x = rect.x; }
  y = rect.y + (rect.h - h) / 2;
  ta_push_clip_rect(ctx, rect);
  ta_draw_text(ctx, font, text, len, ta_vec2(x, y), color);
  ta_pop_clip_rect(ctx);
}
