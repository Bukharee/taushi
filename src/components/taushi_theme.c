/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_theme.h"
#include "taushi_ui.h"

#include <string.h>

static ta_Color rgba(int r, int g, int b, int a) {
  ta_Color c;
  c.r = (unsigned char) r;
  c.g = (unsigned char) g;
  c.b = (unsigned char) b;
  c.a = (unsigned char) a;
  return c;
}

static ta_Color white_alpha(int a) {
  return rgba(255, 255, 255, a);
}

static void draw_round(ta_Context *ctx, ta_Rect r, float radius,
  ta_Color color)
{
  ta_GpuCommand *cmd;
  if (r.w <= 0 || r.h <= 0 || color.a == 0) { return; }
  cmd = ta_push_command(ctx, TA_GPU_RECT);
  cmd->x = (float) r.x;
  cmd->y = (float) r.y;
  cmd->w = (float) r.w;
  cmd->h = (float) r.h;
  cmd->color = color;
  cmd->p0 = radius;
}

static void draw_shadow(ta_Context *ctx, const ta_UiTheme *theme,
  ta_Rect r, float radius)
{
  int i;
  if (theme->shadow_size <= 0 || theme->shadow.a == 0) { return; }
  for (i = theme->shadow_size; i > 0; i--) {
    ta_Rect s = r;
    ta_Color c = theme->shadow;
    s.x -= i;
    s.y -= i + 1;
    s.w += i * 2;
    s.h += i * 2;
    c.a = (unsigned char) (theme->shadow.a /
      (unsigned) (theme->shadow_size + 1));
    draw_round(ctx, s, radius + (float) i, c);
  }
}

static ta_Color color_for(const ta_UiTheme *t, int colorid) {
  switch (colorid) {
    case TA_COLOR_TEXT: return t->text;
    case TA_COLOR_BORDER: return t->border;
    case TA_COLOR_WINDOWBG: return t->background;
    case TA_COLOR_TITLEBG: return t->surface;
    case TA_COLOR_TITLETEXT: return t->text;
    case TA_COLOR_PANELBG: return t->surface;
    case TA_COLOR_BUTTON: return t->surface_raised;
    case TA_COLOR_BUTTONHOVER: return t->surface_hover;
    case TA_COLOR_BUTTONFOCUS: return t->primary;
    case TA_COLOR_BASE: return t->input;
    case TA_COLOR_BASEHOVER: return t->input_hover;
    case TA_COLOR_BASEFOCUS: return t->input_focus;
    case TA_COLOR_SCROLLBASE: return t->surface;
    case TA_COLOR_SCROLLTHUMB: return t->text_faint;
    case TA_COLOR_SELECTION: return t->selection;
    case TA_COLOR_CARET: return t->caret;
    case TA_COLOR_SPELL_ERROR: return t->danger;
    default: return t->text;
  }
}

static void theme_frame(ta_Context *ctx, ta_Rect rect, int colorid) {
  const ta_UiTheme *t = (const ta_UiTheme*) ctx->draw_frame_user;
  ta_Color fill;
  ta_Color border;
  ta_Color focus_color;
  int radius;
  int border_width;
  int focus = 0;
  int focus_visible;
  int shadow = 0;
  if (!t) { return; }
  fill = color_for(t, colorid);
  border = t->border;
  focus_color = t->focus_ring;
  focus_visible = colorid == TA_COLOR_BASEFOCUS || ctx->focus_visible;
  radius = t->radius_md;
  border_width = t->border_width;

  switch (colorid) {
    case TA_COLOR_WINDOWBG:
      radius = t->radius_lg;
      border = t->border_strong;
      shadow = 1;
      break;
    case TA_COLOR_TITLEBG:
      radius = 0;
      border_width = 0;
      break;
    case TA_COLOR_PANELBG:
      radius = 0;
      border_width = 0;
      break;
    case TA_COLOR_SCROLLBASE:
      radius = t->radius_xs;
      border_width = 0;
      break;
    case TA_COLOR_SCROLLTHUMB:
      radius = t->radius_xs;
      border_width = 0;
      break;
    case TA_COLOR_BUTTONFOCUS:
      focus = 1;
      border = t->border_strong;
      focus_color = t->border_strong;
      break;
    case TA_COLOR_BASEFOCUS:
      focus = 1;
      border = t->focus_ring;
      break;
    case TA_COLOR_BUTTONHOVER:
    case TA_COLOR_BASEHOVER:
      border = t->border_strong;
      break;
    default:
      break;
  }

  if (shadow) { draw_shadow(ctx, t, rect, (float) radius); }

  if (focus && focus_visible && t->focus_width > 0) {
    ta_ui_focus_outline(ctx, rect, (float) radius, t->focus_width,
      focus_color);
  }

  if (border_width > 0 && border.a > 0) {
    ta_Rect inner = rect;
    float r = (float) radius;
    draw_round(ctx, rect, r, border);
    inner.x += border_width;
    inner.y += border_width;
    inner.w -= border_width * 2;
    inner.h -= border_width * 2;
    if (r > (float) border_width) { r -= (float) border_width; }
    else { r = 0.0f; }
    draw_round(ctx, inner, r, fill);
  } else {
    draw_round(ctx, rect, (float) radius, fill);
  }
}

void ta_ui_theme_default(ta_UiTheme *t) {
  if (!t) { return; }
  memset(t, 0, sizeof(*t));
  t->background = rgba(16, 16, 18, 255);
  t->surface = rgba(25, 25, 28, 255);
  t->surface_raised = rgba(38, 38, 42, 255);
  t->surface_hover = white_alpha(16);
  t->surface_pressed = white_alpha(28);
  t->tab_active = rgba(43, 43, 46, 255);
  t->tab_hover = rgba(34, 34, 36, 255);
  t->text = rgba(244, 244, 246, 255);
  t->text_muted = rgba(166, 166, 172, 255);
  t->text_faint = rgba(116, 116, 122, 255);
  t->text_disabled = rgba(166, 166, 172, 128);
  t->field_label = rgba(200, 200, 205, 255);
  t->border = white_alpha(28);
  t->border_strong = white_alpha(44);
  t->input = white_alpha(14);
  t->input_hover = white_alpha(24);
  /* Focus is shown by the ring; keep the value surface stable. */
  t->input_focus = t->input;
  t->primary = rgba(232, 232, 236, 255);
  t->primary_text = rgba(22, 22, 24, 255);
  t->brand = rgba(87, 156, 255, 255);
  t->brand_text = rgba(255, 255, 255, 255);
  t->danger = rgba(255, 100, 103, 255);
  t->danger_text = rgba(20, 20, 22, 255);
  t->selection = rgba(87, 156, 255, 110);
  t->caret = t->text;
  t->track = rgba(28, 28, 30, 255);
  t->track_active = rgba(72, 72, 76, 255);
  t->hashmark = rgba(200, 200, 205, 80);
  t->slider_thumb = rgba(250, 250, 250, 200);
  t->focus_ring = t->brand;
  t->shadow = rgba(0, 0, 0, 90);
  t->scrim = rgba(0, 0, 0, 150);
  t->radius_xs = 4;
  t->radius_sm = 6;
  t->radius_md = 8;
  t->radius_lg = 10;
  t->radius_xl = 14;
  t->border_width = 1;
  t->focus_width = 2;
  t->shadow_size = 3;
  t->control_sm = 24;
  t->control_md = 32;
  t->control_lg = 36;
  t->pad_x = 8;
  t->pad_y = 6;
  t->gap = 8;
  t->icon_size = 16;
  t->motion_fast = 0.10f;
  t->motion_control = 0.18f;
  t->motion_overlay = 0.24f;
}

void ta_ui_theme_areator_dark(ta_UiTheme *t) {
  if (!t) { return; }
  ta_ui_theme_default(t);
  t->background = rgba(10, 10, 10, 255);
  t->surface = rgba(23, 23, 23, 255);
  t->surface_raised = rgba(38, 38, 38, 255);
  t->surface_hover = white_alpha(13);
  t->surface_pressed = white_alpha(28);
  t->tab_active = rgba(42, 42, 42, 255);
  t->tab_hover = rgba(32, 32, 32, 255);
  t->text = rgba(250, 250, 250, 255);
  t->text_muted = rgba(161, 161, 161, 255);
  t->text_faint = rgba(115, 115, 115, 255);
  t->text_disabled = rgba(161, 161, 161, 128);
  t->field_label = rgba(189, 189, 189, 255);
  t->border = white_alpha(26);
  t->border_strong = white_alpha(38);
  t->input = white_alpha(13);
  t->input_hover = white_alpha(26);
  /* No green wash behind a focused field; the brand ring carries focus. */
  t->input_focus = t->input;
  t->primary = rgba(229, 229, 229, 255);
  t->primary_text = rgba(23, 23, 23, 255);
  t->brand = rgba(0, 163, 85, 255);
  t->brand_text = rgba(255, 255, 255, 255);
  t->danger = rgba(255, 100, 103, 255);
  t->danger_text = rgba(23, 23, 23, 255);
  t->selection = rgba(0, 163, 85, 110);
  t->caret = rgba(250, 250, 250, 255);
  t->track = rgba(39, 39, 39, 255);
  t->track_active = rgba(72, 72, 72, 255);
  t->hashmark = rgba(90, 90, 90, 255);
  t->slider_thumb = rgba(255, 255, 255, 200);
  t->focus_ring = rgba(0, 163, 85, 255);
  t->shadow = rgba(0, 0, 0, 90);
  t->scrim = rgba(0, 0, 0, 170);
  t->radius_xs = 4;
  t->radius_sm = 6;
  t->radius_md = 8;
  t->radius_lg = 10;
  t->radius_xl = 14;
  t->border_width = 1;
  t->focus_width = 1;
  t->shadow_size = 2;
  t->control_sm = 24;
  t->control_md = 28;
  t->control_lg = 36;
  t->pad_x = 8;
  t->pad_y = 6;
  t->gap = 8;
  t->icon_size = 14;
  t->motion_fast = 0.10f;
  t->motion_control = 0.18f;
  t->motion_overlay = 0.24f;
}

void ta_ui_theme_apply(ta_Context *ctx, const ta_UiTheme *t) {
  ta_Style *s;
  if (!ctx || !t) { return; }
  s = ctx->style;
  s->padding = t->pad_x;
  s->spacing = t->gap;
  s->size.x = 64;
  s->size.y = t->control_md - t->pad_x * 2;
  if (s->size.y < 8) { s->size.y = 8; }
  s->title_height = 32;
  s->scrollbar_size = 8;
  s->thumb_size = 6;
  s->colors[TA_COLOR_TEXT] = t->text;
  s->colors[TA_COLOR_BORDER] = t->border;
  s->colors[TA_COLOR_WINDOWBG] = t->background;
  s->colors[TA_COLOR_TITLEBG] = t->surface;
  s->colors[TA_COLOR_TITLETEXT] = t->text;
  s->colors[TA_COLOR_PANELBG] = t->surface;
  s->colors[TA_COLOR_BUTTON] = t->surface_raised;
  s->colors[TA_COLOR_BUTTONHOVER] = t->surface_hover;
  s->colors[TA_COLOR_BUTTONFOCUS] = t->primary;
  s->colors[TA_COLOR_BASE] = t->input;
  s->colors[TA_COLOR_BASEHOVER] = t->input_hover;
  s->colors[TA_COLOR_BASEFOCUS] = t->input_focus;
  s->colors[TA_COLOR_SCROLLBASE] = t->surface;
  s->colors[TA_COLOR_SCROLLTHUMB] = t->text_faint;
  s->colors[TA_COLOR_SELECTION] = t->selection;
  s->colors[TA_COLOR_CARET] = t->caret;
  s->colors[TA_COLOR_SPELL_ERROR] = t->danger;
  ctx->draw_frame = theme_frame;
  ctx->draw_frame_user = (void*) t;
}
