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

static int type_ahead_lower(int character) {
  if (character >= 'A' && character <= 'Z') {
    return character - 'A' + 'a';
  }
  return character;
}

void tui_type_ahead_reset(ta_Context *ctx) {
  ctx->ui_type_ahead[0] = '\0';
  ctx->ui_type_ahead_frame = 0;
}

const char *tui_type_ahead_prefix(ta_Context *ctx) {
  const char *typed = ctx->input_text;
  size_t typed_length;
  size_t current;
  size_t capacity = sizeof(ctx->ui_type_ahead) - 1;
  if (!typed[0]) { return ctx->ui_type_ahead; }
  if (ctx->ui_type_ahead_frame != 0 &&
      ctx->frame - ctx->ui_type_ahead_frame > TA_TYPE_AHEAD_FRAMES) {
    ctx->ui_type_ahead[0] = '\0';
  }
  typed_length = strlen(typed);
  if (typed_length > capacity) { typed_length = capacity; }
  current = strlen(ctx->ui_type_ahead);
  if (current + typed_length > capacity) {
    current = 0;
    ctx->ui_type_ahead[0] = '\0';
  }
  memcpy(ctx->ui_type_ahead + current, typed, typed_length);
  ctx->ui_type_ahead[current + typed_length] = '\0';
  ctx->ui_type_ahead_frame = ctx->frame;
  return ctx->ui_type_ahead;
}

int tui_label_starts_with(const char *label, const char *prefix) {
  while (*prefix) {
    if (!*label) { return 0; }
    if (type_ahead_lower((unsigned char) *label) !=
        type_ahead_lower((unsigned char) *prefix)) {
      return 0;
    }
    label++;
    prefix++;
  }
  return 1;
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

static ta_Color gradient_sample(const ta_Color *stops, int stop_count,
  float amount)
{
  float scaled;
  int index;
  float local;
  ta_Color from;
  ta_Color to;
  ta_Color result;
  if (amount < 0.0f) { amount = 0.0f; }
  if (amount > 1.0f) { amount = 1.0f; }
  if (stop_count <= 1) { return stops[0]; }
  scaled = amount * (float) (stop_count - 1);
  index = (int) scaled;
  if (index >= stop_count - 1) {
    index = stop_count - 2;
    local = 1.0f;
  } else {
    local = scaled - (float) index;
  }
  from = stops[index];
  to = stops[index + 1];
  result.r = (unsigned char) ((float) from.r +
    ((float) to.r - (float) from.r) * local + 0.5f);
  result.g = (unsigned char) ((float) from.g +
    ((float) to.g - (float) from.g) * local + 0.5f);
  result.b = (unsigned char) ((float) from.b +
    ((float) to.b - (float) from.b) * local + 0.5f);
  result.a = (unsigned char) ((float) from.a +
    ((float) to.a - (float) from.a) * local + 0.5f);
  return result;
}

void ta_ui_vertical_gradient(ta_Context *ctx, ta_Rect rect, float radius,
  const ta_Color *stops, int stop_count)
{
  int row = 0;
  float max_radius;
  if (!ctx || rect.w <= 0 || rect.h <= 0 || !stops || stop_count <= 0) {
    return;
  }
  max_radius = (float) (rect.w < rect.h ? rect.w : rect.h) * 0.5f;
  if (radius > max_radius) { radius = max_radius; }
  if (radius < 0.0f) { radius = 0.0f; }
  if (stop_count == 1) {
    ta_ui_round_rect(ctx, rect, radius, stops[0]);
    return;
  }
  while (row < rect.h) {
    float y_center = (float) row + 0.5f;
    int corner_band = y_center < radius ||
      y_center > (float) rect.h - radius;
    int span = corner_band ? 1 : 4;
    int y0 = rect.y + row;
    int y1 = y0 + span;
    float distance;
    float inset = 0.0f;
    ta_Rect band;
    if (span > rect.h - row) { span = rect.h - row; y1 = rect.y + rect.h; }
    y_center = (float) row + (float) span * 0.5f;
    distance = y_center;
    if ((float) rect.h - y_center < distance) {
      distance = (float) rect.h - y_center;
    }
    if (radius > 0.0f && distance < radius) {
      float delta = radius - distance;
      inset = radius - sqrtf(radius * radius - delta * delta);
    }
    band = ta_rect(rect.x + (int) (inset + 0.5f), y0,
      rect.w - (int) (inset * 2.0f + 0.5f), y1 - y0);
    if (band.w < 1) { band.w = 1; }
    ta_ui_round_rect(ctx, band, 0.0f,
      gradient_sample(stops, stop_count,
        ((float) row + (float) span * 0.5f) / (float) rect.h));
    row += span;
  }
}

static ta_Rect focus_intersect(ta_Rect first, ta_Rect second)
{
  int x0 = ta_max(first.x, second.x);
  int y0 = ta_max(first.y, second.y);
  int x1 = ta_min(first.x + first.w, second.x + second.w);
  int y1 = ta_min(first.y + first.h, second.y + second.h);
  return ta_rect(x0, y0, ta_max(0, x1 - x0), ta_max(0, y1 - y0));
}

void ta_ui_focus_outline(ta_Context *ctx, ta_Rect rect, float radius,
  int thickness, ta_Color color)
{
  int corner_radius;
  ta_Rect previous_clip;
  ta_Rect ring;
  ta_Rect clip;
  if (!ctx || rect.w <= 0 || rect.h <= 0 || thickness <= 0 ||
      color.a == 0) {
    return;
  }
  corner_radius = (int) radius;
  if (corner_radius < 0) { corner_radius = 0; }
  if (corner_radius > rect.w / 2) { corner_radius = rect.w / 2; }
  if (corner_radius > rect.h / 2) { corner_radius = rect.h / 2; }

  /* Straight segments between the rounded corners. */
  ta_draw_rect(ctx, ta_rect(rect.x + corner_radius, rect.y - thickness,
    rect.w - corner_radius * 2, thickness), color);
  ta_draw_rect(ctx, ta_rect(rect.x + corner_radius, rect.y + rect.h,
    rect.w - corner_radius * 2, thickness), color);
  ta_draw_rect(ctx, ta_rect(rect.x - thickness, rect.y + corner_radius,
    thickness, rect.h - corner_radius * 2), color);
  ta_draw_rect(ctx, ta_rect(rect.x + rect.w, rect.y + corner_radius,
    thickness, rect.h - corner_radius * 2), color);

  if (corner_radius == 0) { return; }
  previous_clip = ta_get_clip_rect(ctx);
  ring = ta_rect(rect.x - thickness, rect.y - thickness,
    (corner_radius + thickness) * 2,
    (corner_radius + thickness) * 2);
  clip = focus_intersect(previous_clip,
    ta_rect(rect.x - thickness, rect.y - thickness,
      corner_radius + thickness, corner_radius + thickness));
  ta_clip_push(ctx, clip);
  ta_ui_circle_ring(ctx, ring, thickness, color);
  ta_clip_pop(ctx);

  ring.x = rect.x + rect.w - corner_radius * 2 - thickness;
  clip = focus_intersect(previous_clip,
    ta_rect(rect.x + rect.w - corner_radius, rect.y - thickness,
      corner_radius + thickness, corner_radius + thickness));
  ta_clip_push(ctx, clip);
  ta_ui_circle_ring(ctx, ring, thickness, color);
  ta_clip_pop(ctx);

  ring.y = rect.y + rect.h - corner_radius * 2 - thickness;
  clip = focus_intersect(previous_clip,
    ta_rect(rect.x + rect.w - corner_radius,
      rect.y + rect.h - corner_radius,
      corner_radius + thickness, corner_radius + thickness));
  ta_clip_push(ctx, clip);
  ta_ui_circle_ring(ctx, ring, thickness, color);
  ta_clip_pop(ctx);

  ring.x = rect.x - thickness;
  clip = focus_intersect(previous_clip,
    ta_rect(rect.x - thickness, rect.y + rect.h - corner_radius,
      corner_radius + thickness, corner_radius + thickness));
  ta_clip_push(ctx, clip);
  ta_ui_circle_ring(ctx, ring, thickness, color);
  ta_clip_pop(ctx);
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
