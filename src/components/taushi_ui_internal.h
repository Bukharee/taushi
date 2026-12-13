#ifndef TAUSHI_UI_INTERNAL_H
#define TAUSHI_UI_INTERNAL_H

#include <math.h>
#include <string.h>

#include "taushi_ui.h"

static inline ta_Color tui_with_alpha(ta_Color c, int a) {
  c.a = (unsigned char) a;
  return c;
}

static inline ta_Color tui_scale_rgb(ta_Color c, float f) {
  c.r = (unsigned char) fminf(255.0f, (float) c.r * f);
  c.g = (unsigned char) fminf(255.0f, (float) c.g * f);
  c.b = (unsigned char) fminf(255.0f, (float) c.b * f);
  return c;
}

static inline float tui_clampf(float v, float lo, float hi) {
  if (v < lo) { return lo; }
  if (v > hi) { return hi; }
  return v;
}

static inline ta_Rect tui_inset(ta_Rect r, int n) {
  r.x += n;
  r.y += n;
  r.w -= n * 2;
  r.h -= n * 2;
  return r;
}

/* Single-line inline labels keep the row's full height so their glyphs are
** centered, not clipped, when the control is shorter than text + 2 * pad. */
static inline ta_Rect tui_inset_x(ta_Rect r, int n) {
  r.x += n;
  r.w -= n * 2;
  return r;
}

static inline ta_Rect tui_expand(ta_Rect r, int n) {
  return tui_inset(r, -n);
}

static inline ta_Font tui_font_for_size(const ta_Ui *ui, int size) {
  if (size == TA_UI_CONTROL_SM) {
    return ui->fonts.small ? ui->fonts.small : ui->fonts.body;
  }
  return ui->fonts.body;
}

static inline ta_Id tui_button_id(ta_Context *ctx,
  const ta_UiButtonDesc *desc)
{
  if (desc->id) { return desc->id; }
  if (desc->label && desc->label[0]) {
    return ta_get_id(ctx, desc->label, (int) strlen(desc->label));
  }
  return ta_get_id(ctx, &desc->icon, (int) sizeof(desc->icon));
}

#endif
