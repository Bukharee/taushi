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

/*
** Type-ahead for popup lists. The prefix lives in ta_Context; only one popup
** (select or menu) is open at a time, so one buffer serves both. Callers run
** tui_type_ahead_prefix() at most once per frame to fold this frame's typed
** text into the prefix, then match labels with tui_label_starts_with(). A
** prefix that matches nothing should be cleared with tui_type_ahead_reset().
*/
const char *tui_type_ahead_prefix(ta_Context *ctx);
void tui_type_ahead_reset(ta_Context *ctx);
int tui_label_starts_with(const char *label, const char *prefix);

/*
** Stable id for a container node owned by one control. The caller's id stack
** is left untouched, so the container does not disturb widget identity.
*/
static inline ta_Id tui_accessibility_group_id(ta_Context *context,
  ta_Id owner, const char *tag)
{
  ta_Id id;
  ta_push_id(context, &owner, (int) sizeof(owner));
  id = ta_get_id(context, tag, (int) strlen(tag));
  ta_pop_id(context);
  return id;
}

#endif
