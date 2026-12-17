/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_THEME_H
#define TAUSHI_THEME_H

#include "taushi.h"

/*
** A theme is data, not behavior. Components read these tokens; setting a
** radius, border or shadow to zero removes it. The default theme is neutral;
** the areator dark theme is the reference mapping for the editor mock.
*/

typedef struct {
  ta_Color background;
  ta_Color surface;
  ta_Color surface_raised;
  ta_Color surface_hover;
  ta_Color surface_pressed;
  /* Properties-panel tab pills. */
  ta_Color tab_active;
  ta_Color tab_hover;
  ta_Color text;
  ta_Color text_muted;
  ta_Color text_faint;
  ta_Color text_disabled;
  /* Label inside an inset field; lighter than secondary text. */
  ta_Color field_label;
  ta_Color border;
  ta_Color border_strong;
  ta_Color input;
  ta_Color input_hover;
  ta_Color input_focus;
  ta_Color primary;
  ta_Color primary_text;
  ta_Color brand;
  ta_Color brand_text;
  ta_Color danger;
  ta_Color danger_text;
  ta_Color selection;
  ta_Color caret;
  ta_Color track;
  ta_Color track_active;
  ta_Color hashmark;
  ta_Color slider_thumb;
  ta_Color focus_ring;
  ta_Color shadow;
  /* Modal scrim painted over the dimmed background. */
  ta_Color scrim;

  int radius_xs;
  int radius_sm;
  int radius_md;
  int radius_lg;
  int radius_xl;

  int border_width;
  int focus_width;
  int shadow_size;

  int control_sm;
  int control_md;
  int control_lg;

  int pad_x;
  int pad_y;
  int gap;
  int icon_size;

  /* Motion durations in seconds. Zero duration snaps immediately. */
  float motion_fast;      /* hover/press feedback (0.10) */
  float motion_control;   /* tabs, segmented indicators, toggles (0.18) */
  float motion_overlay;   /* popups, dialogs, tooltips (0.24) */
} ta_UiTheme;

/* Neutral defaults. Rounded, but without the editor's green accent. */
void ta_ui_theme_default(ta_UiTheme *theme);

/* The reference dark theme extracted from areator's editor skin. */
void ta_ui_theme_areator_dark(ta_UiTheme *theme);

/*
** Install a theme into a context:
** - maps the legacy color ids and metrics for old widgets,
** - installs a rounded fill/border/focus-ring frame painter,
** - leaves the font and text service to the host.
*/
void ta_ui_theme_apply(ta_Context *ctx, const ta_UiTheme *theme);

#endif
