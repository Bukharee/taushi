/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"
#include "taushi_utf8.h"

#include <stdio.h>
#include <stdlib.h>

static void text_input_frame(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  ta_Id id, int flags)
{
  const ta_UiTheme *t = ui->theme;
  int focus = ctx->focus == id;
  int hover = ctx->hover == id;
  int invalid = (flags & TA_UI_INVALID) != 0;
  ta_Color fill = hover ? t->input_hover : t->input;
  ta_Color border = (flags & TA_UI_PLAIN)
    ? tui_with_alpha(t->border, 0) : invalid ? t->danger : t->border;
  /* Focus is a ring around the field, not a tinted fill. A tinted field
  ** changes the perceived value area and reads as selection, not focus. */
  if (focus && t->focus_width > 0) {
    ta_ui_focus_outline(ctx, rect, (float) t->radius_md, t->focus_width,
      invalid ? t->danger : t->focus_ring);
  }
  ta_ui_frame(ctx, ui, rect, fill, border, (float) t->radius_md,
    (border.a > 0) ? t->border_width : 0);
}

static int textbox_options_for_flags(int flags)
{
  return TA_OPT_NOFRAME |
    ((flags & TA_UI_DISABLED) ? TA_OPT_NOINTERACT : TA_OPT_FOCUSABLE) |
    ((flags & TA_UI_NUMERIC) ? TA_OPT_NUMERIC : 0) |
    ((flags & TA_UI_PASSWORD) ? TA_OPT_SECURE : 0) |
    ((flags & TA_UI_READ_ONLY) ? TA_OPT_READ_ONLY : 0);
}

typedef struct {
  const ta_Ui *ui;
  int icon;
} ta_TextInputActionDraw;

static void text_input_action_draw(void *user, ta_Context *ctx,
  const ta_Ui *ui, ta_Rect rect, int state)
{
  const ta_TextInputActionDraw *draw = (const ta_TextInputActionDraw*) user;
  const ta_UiTheme *t = ui->theme;
  ta_Color color;
  int size;
  ta_Rect icon_rect;
  (void) ctx;
  if (!draw || !t) { return; }
  if (state & TA_UI_STATE_DISABLED) {
    color = t->text_disabled;
  } else if (state & (TA_UI_STATE_HOVERED | TA_UI_STATE_PRESSED)) {
    color = t->text;
  } else {
    color = t->text_muted;
  }
  size = t->icon_size - 4;
  if (size < 8) { size = 8; }
  if (size > rect.w - 4) { size = rect.w - 4; }
  if (size > rect.h - 4) { size = rect.h - 4; }
  if (size < 4) { size = 4; }
  icon_rect = ta_rect(rect.x + (rect.w - size) / 2,
    rect.y + (rect.h - size) / 2, size, size);
  ta_ui_icon(ctx, ui, draw->icon, icon_rect, color);
}

int ta_ui_text_input_ex(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  char *buffer, int capacity, ta_Id id,
  const ta_UiTextInputConfig *config)
{
  const ta_UiTheme *t;
  const char *placeholder = config ? config->placeholder : NULL;
  const char *accessible_label = config ? config->accessible_label : NULL;
  const char *description = config ? config->description : NULL;
  int flags = config ? config->flags : 0;
  int password = (flags & TA_UI_PASSWORD) != 0;
  int disabled = (flags & TA_UI_DISABLED) != 0;
  int read_only = (flags & TA_UI_READ_ONLY) != 0;
  int show_clear = (flags & TA_UI_CLEAR_BUTTON) != 0 &&
    !(flags & TA_UI_READ_ONLY);
  int show_copy = (flags & TA_UI_COPY_BUTTON) != 0 && !password;
  int action_count = (show_clear ? 1 : 0) + (show_copy ? 1 : 0);
  int action_size = 0;
  int action_area = 0;
  ta_Rect text_rect;
  int res;
  int textbox_options;
  if (!ctx || !ui || !ui->theme || !buffer || capacity <= 0) { return 0; }
  t = ui->theme;
  ta_update_control(ctx, id, rect,
    TA_OPT_HOLDFOCUS | (disabled ? TA_OPT_NOINTERACT : TA_OPT_FOCUSABLE));
  if (!disabled && ctx->hover == id) {
    ta_set_cursor(ctx, TA_CURSOR_TEXT);
  }
  text_input_frame(ctx, ui, rect, id, flags);
  text_rect = rect;
  if (action_count > 0) {
    action_size = rect.h - 6;
    if (action_size > 22) { action_size = 22; }
    if (action_size < 12) { action_size = rect.h; }
    action_area = action_count * action_size + t->pad_x / 2;
    text_rect.w -= action_area;
    if (text_rect.w < 8) { text_rect.w = 8; }
  }
  textbox_options = textbox_options_for_flags(flags);
  res = ta_textbox_raw(ctx, buffer, capacity, id, text_rect, textbox_options);
  if (buffer[0] == '\0' && placeholder && ctx->focus != id) {
    ta_Rect pr = tui_inset_x(text_rect, t->pad_x);
    ta_ui_label(ctx, ui, ui->fonts.body, pr, placeholder,
      (flags & TA_UI_INVALID) ? t->danger : t->text_muted, TA_UI_TEXT_LEFT);
  }
  if (action_count > 0) {
    int action_x = rect.x + rect.w - t->pad_x / 2 -
      action_count * action_size;
    int action_y = rect.y + (rect.h - action_size) / 2;
    int action_disabled = disabled || buffer[0] == '\0';
    if (show_copy) {
      ta_Rect button = ta_rect(action_x, action_y, action_size, action_size);
      ta_TextInputActionDraw draw;
      draw.ui = ui;
      draw.icon = TA_UI_ICON_COPY;
      if (ta_ui_interactive(ctx, ui, button, id ^ 0x51c1ea13u, "Copy", NULL,
          0, action_disabled ? TA_UI_DISABLED : 0, (float) t->radius_sm,
          text_input_action_draw, &draw) & TA_RES_ACTIVE) {
        int visible = ctx->focus_visible;
        if (ctx->clipboard.set_text) {
          ctx->clipboard.set_text(ctx->clipboard.user, buffer,
            (int) strlen(buffer));
        }
        ta_set_focus(ctx, id);
        ctx->focus_visible = visible;
      }
      action_x += action_size;
    }
    if (show_clear) {
      ta_Rect button = ta_rect(action_x, action_y, action_size, action_size);
      ta_TextInputActionDraw draw;
      draw.ui = ui;
      draw.icon = TA_UI_ICON_CLOSE;
      if (ta_ui_interactive(ctx, ui, button, id ^ 0x51c1ea12u, "Clear", NULL,
          0, (action_disabled || read_only) ? TA_UI_DISABLED : 0,
          (float) t->radius_sm, text_input_action_draw, &draw) &
          TA_RES_ACTIVE) {
        int visible = ctx->focus_visible;
        buffer[0] = '\0';
        if (ctx->textbox.id == id) {
          ctx->textbox.cursor = 0;
          ctx->textbox.anchor = 0;
          ctx->textbox.scroll_x = 0.0f;
          memset(&ctx->textbox.history, 0, sizeof(ctx->textbox.history));
        }
        res |= TA_RES_CHANGE;
        ta_set_focus(ctx, id);
        ctx->focus_visible = visible;
      }
    }
  }
  {
    const char *node_label = accessible_label && accessible_label[0]
      ? accessible_label : placeholder;
    /* Secure fields never publish their contents (not even the bullet
    ** count, which leaks password length). */
    const char *node_value = password ? "" : buffer;
    ta_AccessibilityNode *node;
    node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_TEXT_FIELD, rect, node_label, node_value);
    if (node) {
      node->is_focused = ctx->focus == id;
      node->is_disabled = disabled != 0;
      node->is_read_only = read_only != 0;
      node->is_invalid = (flags & TA_UI_INVALID) != 0;
      if (password) {
        node->has_text_selection = 0;
        node->text_caret = 0;
        node->text_selection_start = 0;
        node->text_selection_end = 0;
      }
      ta_accessibility_node_set_description(node, description);
    }
  }
  return res;
}


int ta_ui_text_input(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  char *buffer, int capacity, ta_Id id, const char *placeholder, int flags)
{
  ta_UiTextInputConfig config;
  memset(&config, 0, sizeof(config));
  config.placeholder = placeholder;
  config.flags = flags;
  return ta_ui_text_input_ex(ctx, ui, rect, buffer, capacity, id, &config);
}

int ta_ui_password_input(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  char *buffer, int capacity, ta_Id id, const char *placeholder, int flags)
{
  ta_UiTextInputConfig config;
  memset(&config, 0, sizeof(config));
  config.placeholder = placeholder;
  config.accessible_label = placeholder;
  config.flags = flags | TA_UI_PASSWORD;
  return ta_ui_text_input_ex(ctx, ui, rect, buffer, capacity, id, &config);
}

int ta_ui_text_area(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  char *buffer, int capacity, ta_TextEditorState *state, ta_Id id,
  const char *placeholder, int flags)
{
  const ta_UiTheme *theme;
  int result;
  int editor_options;
  if (!ctx || !ui || !ui->theme || !buffer || !state || capacity <= 0) {
    return 0;
  }
  theme = ui->theme;
  ta_update_control(ctx, id, rect, TA_OPT_HOLDFOCUS |
    ((flags & TA_UI_DISABLED) ? TA_OPT_NOINTERACT : TA_OPT_FOCUSABLE));
  if (!(flags & TA_UI_DISABLED) && ctx->hover == id) {
    ta_set_cursor(ctx, TA_CURSOR_TEXT);
  }
  text_input_frame(ctx, ui, rect, id, flags);
  editor_options = TA_OPT_NOFRAME |
    ((flags & TA_UI_DISABLED) ? TA_OPT_NOINTERACT : TA_OPT_FOCUSABLE) |
    ((flags & TA_UI_READ_ONLY) ? TA_OPT_READ_ONLY : 0);
  result = ta_text_editor_ex(ctx, buffer, capacity, state, id, rect,
    editor_options);
  if (buffer[0] == '\0' && placeholder && ctx->focus != id) {
    int height = ctx->text_height(ui->fonts.body);
    ta_Rect placeholder_rect;
    if (height < 1) { height = 1; }
    placeholder_rect = ta_rect(rect.x + theme->pad_x, rect.y + theme->pad_y,
      rect.w - theme->pad_x * 2, height);
    ta_ui_label(ctx, ui, ui->fonts.body, placeholder_rect, placeholder,
      theme->text_muted, TA_UI_TEXT_LEFT);
  }
  {
    ta_AccessibilityNode *node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_MULTILINE_TEXT_FIELD, rect, placeholder, buffer);
    if (node) {
      node->is_focused = ctx->focus == id;
      node->is_disabled = (flags & TA_UI_DISABLED) != 0;
      node->is_read_only = (flags & TA_UI_READ_ONLY) != 0;
      node->is_invalid = (flags & TA_UI_INVALID) != 0;
      node->is_selected = state->anchor != state->cursor;
      if (ctx->focus == id) {
        uint32_t caret = state->cursor;
        uint32_t anchor = state->anchor;
        node->has_text_selection = 1;
        node->text_caret = (int) caret;
        node->text_selection_start = (int) (anchor < caret ? anchor : caret);
        node->text_selection_end = (int) (anchor < caret ? caret : anchor);
      }
    }
  }
  return result;
}


static char number_decimal_separator(char separator)
{
  if (separator == '\0') { return '.'; }
  if (separator == '+' || separator == '-' ||
      (separator >= '0' && separator <= '9')) {
    return '.';
  }
  return separator;
}


/* The left strip of a number field drag-scrubs instead of placing the text
** caret. 32px covers the padding/label area of compact property fields. */
enum { TA_NUMBER_SCRUB_WIDTH = 32 };
/* Pointer travel before a press becomes a scrub; a click without movement
** stays a focus/edit gesture. */
enum { TA_NUMBER_SCRUB_THRESHOLD = 3 };


static float number_scrub_multiplier(const ta_Context *ctx)
{
  float multiplier = 1.0f;
  if (ctx->key_down & TA_KEY_SHIFT) { multiplier *= 0.1f; }
  if (ctx->key_down & TA_KEY_ALT) { multiplier *= 10.0f; }
  return multiplier;
}


static float number_round_precision(float value, int precision)
{
  float factor = 1.0f;
  int digit;
  if (precision <= 0) { return roundf(value); }
  if (precision > 6) { precision = 6; }
  for (digit = 0; digit < precision; digit++) { factor *= 10.0f; }
  return roundf(value * factor) / factor;
}


/* One canonical write path for the numeric model: finite, clamped, rounded to
** the configured precision (half away from zero) and free of negative zero. */
static float number_finalize(float value, float minimum, float maximum,
  int precision)
{
  if (!isfinite(value)) { value = minimum; }
  if (value < minimum) { value = minimum; }
  if (value > maximum) { value = maximum; }
  value = number_round_precision(value, precision);
  if (value < minimum) { value = minimum; }
  if (value > maximum) { value = maximum; }
  if (value == 0.0f) { value = 0.0f; }
  return value;
}


static void number_format_value(char *buffer, int capacity, double value,
  int precision, char decimal_separator)
{
  char *separator_position;
  if (!buffer || capacity <= 0) { return; }
  snprintf(buffer, (size_t) capacity, "%.*f", precision, value);
  if (decimal_separator == '.') { return; }
  separator_position = strchr(buffer, '.');
  if (separator_position) { *separator_position = decimal_separator; }
}


/* Parse without allocation: swap the configured separator to '.' in the
** caller's buffer, run strtod, then restore it. */
static int number_parse_value(char *buffer, char decimal_separator,
  double *parsed)
{
  char *separator_position = NULL;
  char *end;
  char *scan = buffer;
  double result;
  int digits = 0;
  int decimal_points = 0;
  if (!buffer || !buffer[0]) { return 0; }
  if (*scan == '+' || *scan == '-') { scan++; }
  for (; *scan; scan++) {
    if (*scan >= '0' && *scan <= '9') {
      digits++;
    } else if ((*scan == '.' || *scan == decimal_separator) &&
        decimal_points == 0) {
      decimal_points = 1;
    } else {
      return 0;
    }
  }
  if (digits == 0) { return 0; }
  if (decimal_separator != '.') {
    separator_position = strchr(buffer, decimal_separator);
    if (separator_position) { *separator_position = '.'; }
  }
  result = strtod(buffer, &end);
  if (separator_position) { *separator_position = decimal_separator; }
  if (end == buffer || *end != '\0' || !isfinite(result)) { return 0; }
  *parsed = result;
  return 1;
}


/* Shift is a 10x multiplier, Alt/Option a 0.1x multiplier, and Page Up/Down
** a 10x multiplier. The multipliers compose, so Shift+Page Up is 100x and
** Alt+Page Up is 1x the configured step. */
static float number_step_for_command(int command, int flags, float base_step)
{
  float multiplier = 1.0f;
  if (command == TA_EDIT_PAGE_INCREMENT ||
      command == TA_EDIT_PAGE_DECREMENT ||
      command == TA_EDIT_MOVE_PAGE_UP ||
      command == TA_EDIT_MOVE_PAGE_DOWN) {
    multiplier *= 10.0f;
  }
  if (flags & TA_EDIT_FLAG_SHIFT) { multiplier *= 10.0f; }
  if (flags & TA_EDIT_FLAG_ALT) { multiplier *= 0.1f; }
  return base_step * multiplier;
}


typedef struct {
  ta_Context *context;
  float *value;
  float minimum;
  float maximum;
  float step;
  int precision;
  char decimal_separator;
  ta_Id id;
  int changed;
} ta_NumberStepState;


/* Runs at the step command's position in the ordered edit queue, between any
** surrounding typing or deletion events. Stepping starts from the live draft
** when it parses, then clamps, rounds and reformats with the caret at the end. */
static int number_step_hook(void *user, int command, int flags, char *buffer,
  int capacity, uint32_t *cursor, uint32_t *anchor)
{
  ta_NumberStepState *state = (ta_NumberStepState*) user;
  float base_value = *state->value;
  double parsed;
  float delta;
  float next;
  if (!state) { return 0; }
  if (number_parse_value(buffer, state->decimal_separator, &parsed)) {
    float candidate = (float) parsed;
    if (candidate < state->minimum) { candidate = state->minimum; }
    if (candidate > state->maximum) { candidate = state->maximum; }
    base_value = candidate;
  }
  delta = number_step_for_command(command, flags, state->step);
  if (command == TA_EDIT_INCREMENT || command == TA_EDIT_PAGE_INCREMENT ||
      command == TA_EDIT_MOVE_UP || command == TA_EDIT_MOVE_PAGE_UP) {
    next = base_value + delta;
  } else {
    next = base_value - delta;
  }
  next = number_finalize(next, state->minimum, state->maximum,
    state->precision);
  number_format_value(buffer, capacity, (double) next, state->precision,
    state->decimal_separator);
  if (cursor) { *cursor = (uint32_t) strlen(buffer); }
  if (anchor) { *anchor = (uint32_t) strlen(buffer); }
  state->context->ui_number_commit_id = state->id;
  state->context->ui_number_commit_value = next;
  if (next != *state->value) {
    *state->value = next;
    state->changed = 1;
    return 1;
  }
  return 0;
}


int ta_ui_number_input(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  float *value, float minimum, float maximum, float step, int precision,
  char *buffer, int capacity, ta_Id id, int flags)
{
  ta_UiNumberInputConfig config;
  memset(&config, 0, sizeof(config));
  config.minimum = minimum;
  config.maximum = maximum;
  config.step = step;
  config.precision = precision;
  config.flags = flags;
  config.decimal_separator = '.';
  return ta_ui_number_input_ex(ctx, ui, rect, value, &config, buffer, capacity,
    id);
}


int ta_ui_number_input_ex(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  float *value, const ta_UiNumberInputConfig *config,
  char *buffer, int capacity, ta_Id id)
{
  float minimum;
  float maximum;
  float step;
  int precision;
  int flags;
  char decimal_separator;
  int interactive;
  int focus_before;
  int focus;
  int gained_focus;
  int textbox_was_active;
  int lost_focus;
  int cancelled = 0;
  int scrubbing = 0;
  float safe_step;
  ta_NumberStepState step_state;
  int scrub_width;
  int property_row;
  int hovered;
  int suffix_width = 0;
  const char *suffix;
  ta_Rect scrub_rect;
  int res = 0;
  int textbox_options;
  int event_index;
  double parsed;
  if (!ctx || !ui || !ui->theme || !value || !buffer || capacity <= 0 ||
      !config) {
    return 0;
  }
  property_row = config->label && config->label[0];
  suffix = config->suffix;
  minimum = config->minimum;
  maximum = config->maximum;
  step = config->step;
  precision = config->precision;
  flags = config->flags;
  if (!isfinite(minimum)) { minimum = 0.0f; }
  if (!isfinite(maximum)) { maximum = minimum; }
  if (minimum > maximum) { maximum = minimum; }
  if (!isfinite(step) || step < 0.0f) { step = 0.0f; }
  if (precision < 0) { precision = 0; }
  if (precision > 9) { precision = 9; }
  safe_step = step > 0.0f ? step : 1.0f;
  if (!isfinite(*value)) { *value = minimum; }
  if (*value < minimum) { *value = minimum; }
  if (*value > maximum) { *value = maximum; }
  decimal_separator = number_decimal_separator(config->decimal_separator);
  interactive = !(flags & TA_UI_DISABLED);
  focus_before = ctx->focus == id;
  textbox_was_active = ctx->textbox.id == id;
  ta_update_control(ctx, id, rect, TA_OPT_HOLDFOCUS |
    (interactive ? TA_OPT_FOCUSABLE : TA_OPT_NOINTERACT));
  focus = ctx->focus == id;
  hovered = ctx->hover == id;
  gained_focus = focus && (!focus_before || !textbox_was_active);

  /* Format the model value when this field is not the active editor. */
  if (!focus || gained_focus) {
    number_format_value(buffer, capacity, (double) *value, precision,
      decimal_separator);
  }

  /* A new edit session remembers the model value Escape restores. */
  if (gained_focus) {
    ctx->ui_number_commit_id = id;
    ctx->ui_number_commit_value = *value;
  }

  /* Accessibility set-value is validated and finalized here, before the text
  ** box can accept an arbitrary string. Invalid requests leave the buffer
  ** alone; increment/decrement are ordered steps, not text replacement. */
  if (interactive) {
    char requested[TA_ACCESSIBILITY_VALUE_CAPACITY];
    if (ta_accessibility_consume_set_value(ctx, id, requested,
        (int) sizeof(requested))) {
      float next;
      if (number_parse_value(requested, decimal_separator, &parsed)) {
        next = number_finalize((float) parsed, minimum, maximum, precision);
        *value = next;
        number_format_value(buffer, capacity, (double) *value, precision,
          decimal_separator);
        ta_set_focus(ctx, id);
        focus = ctx->focus == id;
        gained_focus = focus && (!focus_before || !textbox_was_active);
        if (ctx->textbox.id == id) {
          ctx->textbox.cursor = (uint32_t) strlen(buffer);
          ctx->textbox.anchor = ctx->textbox.cursor;
        }
        ctx->ui_number_commit_id = id;
        ctx->ui_number_commit_value = *value;
        res |= TA_RES_CHANGE;
      }
    }
    {
      int increments = ta_accessibility_consume_increment(ctx, id);
      int decrements = ta_accessibility_consume_decrement(ctx, id);
      if (increments != 0 || decrements != 0) {
        float next = *value +
          (float) (increments - decrements) * safe_step;
        next = number_finalize(next, minimum, maximum, precision);
        if (next != *value) {
          *value = next;
          number_format_value(buffer, capacity, (double) *value, precision,
            decimal_separator);
          if (ctx->textbox.id == id) {
            ctx->textbox.cursor = (uint32_t) strlen(buffer);
            ctx->textbox.anchor = ctx->textbox.cursor;
          }
          ctx->ui_number_commit_id = id;
          ctx->ui_number_commit_value = *value;
          res |= TA_RES_CHANGE;
        }
      }
    }
  }

  /* Drag-scrub lives on the left strip so the rest of the field still places
  ** the text caret. A short press stays a click; only travel past the scrub
  ** threshold starts changing the value. An accumulator anchored at the start
  ** value keeps the drag exact, and modifiers compose per frame without a
  ** jump when they change mid-drag. */
  scrub_width = property_row
    ? ui->theme->control_md + ui->theme->pad_x - 2
    : TA_NUMBER_SCRUB_WIDTH;
  if (scrub_width < 0) { scrub_width = 0; }
  if (rect.w < scrub_width) { scrub_width = rect.w; }
  scrub_rect = ta_rect(rect.x, rect.y, scrub_width, rect.h);
  scrubbing = interactive && !ctx->popup_modal &&
    ctx->ui_number_scrub_id == id;
  if (interactive && !ctx->popup_modal &&
      (ctx->mouse_pressed & TA_MOUSE_LEFT) &&
      ta_mouse_over(ctx, scrub_rect)) {
    ctx->ui_number_scrub_id = id;
    ctx->ui_number_scrub_last_x = ctx->mouse_pos.x;
    ctx->ui_number_scrub_start_x = ctx->mouse_pos.x;
    ctx->ui_number_scrub_start_value = *value;
    ctx->ui_number_scrub_accumulator = 0.0f;
    ctx->ui_number_scrub_active = 0;
    ctx->ui_number_commit_id = id;
    ctx->ui_number_commit_value = *value;
    scrubbing = 1;
  }
  if (scrubbing && !(ctx->mouse_down & TA_MOUSE_LEFT)) {
    ctx->ui_number_scrub_id = 0;
    ctx->ui_number_scrub_active = 0;
    scrubbing = 0;
  }
  if (scrubbing && (ctx->mouse_down & TA_MOUSE_LEFT)) {
    int delta_x = ctx->mouse_pos.x - ctx->ui_number_scrub_last_x;
    ctx->ui_number_scrub_last_x = ctx->mouse_pos.x;
    if (!ctx->ui_number_scrub_active) {
      int travel = ctx->mouse_pos.x - ctx->ui_number_scrub_start_x;
      if (travel < 0) { travel = -travel; }
      if (travel >= TA_NUMBER_SCRUB_THRESHOLD) {
        ctx->ui_number_scrub_active = 1;
        /* Apply the travel accumulated before the threshold in one step so
        ** slow drags do not lose the first few pixels. */
        delta_x = ctx->mouse_pos.x - ctx->ui_number_scrub_start_x;
      }
    }
    if (ctx->ui_number_scrub_active) {
      float next;
      ctx->ui_number_scrub_accumulator +=
        (float) delta_x * number_scrub_multiplier(ctx);
      next = ctx->ui_number_scrub_start_value +
        ctx->ui_number_scrub_accumulator * safe_step;
      if (next < minimum) {
        next = minimum;
        ctx->ui_number_scrub_accumulator =
          (minimum - ctx->ui_number_scrub_start_value) / safe_step;
      }
      if (next > maximum) {
        next = maximum;
        ctx->ui_number_scrub_accumulator =
          (maximum - ctx->ui_number_scrub_start_value) / safe_step;
      }
      next = number_finalize(next, minimum, maximum, precision);
      if (next != *value) {
        *value = next;
        number_format_value(buffer, capacity, (double) *value, precision,
          decimal_separator);
        res |= TA_RES_CHANGE;
      }
    }
  }

  if (interactive && ctx->hover == id) {
    ta_set_cursor(ctx, ta_mouse_over(ctx, scrub_rect)
      ? TA_CURSOR_HORIZONTAL_RESIZE : TA_CURSOR_TEXT);
  }
  if (scrubbing) { ta_set_cursor(ctx, TA_CURSOR_HORIZONTAL_RESIZE); }

  memset(&step_state, 0, sizeof(step_state));
  step_state.context = ctx;
  step_state.value = value;
  step_state.minimum = minimum;
  step_state.maximum = maximum;
  step_state.step = safe_step;
  step_state.precision = precision;
  step_state.decimal_separator = decimal_separator;
  step_state.id = id;
  ctx->numeric_step_hook = number_step_hook;
  ctx->numeric_step_hook_user = &step_state;

  if (property_row) {
    ta_Font saved_font = ctx->style->font;
    int saved_padding = ctx->style->padding;
    ta_Color transparent = ui->theme->border;
    transparent.a = 0;
    suffix_width = suffix && suffix[0]
      ? ctx->text_width(ui->fonts.mono, suffix, (int) strlen(suffix)) : 0;
    if (focus && ui->theme->focus_width > 0) {
      ta_ui_focus_outline(ctx, rect, (float) ui->theme->radius_md,
        ui->theme->focus_width, ui->theme->focus_ring);
    }
    ta_ui_frame(ctx, ui, rect,
      (!interactive ? ui->theme->input :
        hovered || scrubbing ? ui->theme->input_hover : ui->theme->input),
      transparent, (float) ui->theme->radius_md, 0);
    ta_ui_label(ctx, ui, ui->fonts.label,
      ta_rect(rect.x + ui->theme->pad_x, rect.y, rect.w / 2, rect.h),
      config->label, ui->theme->text_muted, TA_UI_TEXT_LEFT);
    textbox_options = TA_OPT_NOFRAME | TA_OPT_NUMERIC | TA_OPT_ALIGNRIGHT |
      (interactive ? TA_OPT_FOCUSABLE : TA_OPT_NOINTERACT);
    if (scrubbing) { textbox_options |= TA_OPT_NOINTERACT; }
    ctx->style->font = ui->fonts.mono;
    ctx->style->padding = ui->theme->pad_x + suffix_width;
    res |= ta_textbox_raw_ex(ctx, buffer, capacity, id, rect,
      textbox_options, decimal_separator);
    ctx->style->font = saved_font;
    ctx->style->padding = saved_padding;
    if (suffix_width > 0) {
      ta_ui_label(ctx, ui, ui->fonts.mono,
        ta_rect(rect.x + rect.w - ui->theme->pad_x - suffix_width,
          rect.y, suffix_width + 1, rect.h), suffix, ui->theme->text,
        TA_UI_TEXT_RIGHT);
    }
  } else {
    text_input_frame(ctx, ui, rect, id, flags);
    textbox_options = TA_OPT_NOFRAME | TA_OPT_NUMERIC |
      (interactive ? TA_OPT_FOCUSABLE : TA_OPT_NOINTERACT);
    /* Suppress the textbox on a scrub press so it cannot start a selection. */
    if (scrubbing) { textbox_options |= TA_OPT_NOINTERACT; }
    res |= ta_textbox_raw_ex(ctx, buffer, capacity, id, rect,
      textbox_options, decimal_separator);
  }
  ctx->numeric_step_hook = NULL;
  ctx->numeric_step_hook_user = NULL;
  if (step_state.changed) { res |= TA_RES_CHANGE; }

  /* Keyboard/programmatic focus selects the whole value so typing replaces
  ** it. A pointer press in the text area lets the text box place its caret. */
  if (gained_focus && ctx->focus == id && ctx->focus_visible) {
    ctx->textbox.anchor = 0;
    ctx->textbox.cursor = (uint32_t) strlen(buffer);
  }

  if (focus && interactive) {
    for (event_index = 0; event_index < ctx->edit_event_count; event_index++) {
      if (ctx->edit_events[event_index].command == TA_EDIT_CANCEL) {
        cancelled = 1;
        break;
      }
    }
  }
  if (cancelled) {
    if (ctx->ui_number_commit_id == id &&
        *value != ctx->ui_number_commit_value) {
      *value = ctx->ui_number_commit_value;
      res |= TA_RES_CHANGE;
    }
    if (*value < minimum) { *value = minimum; }
    if (*value > maximum) { *value = maximum; }
    number_format_value(buffer, capacity, (double) *value, precision,
      decimal_separator);
    if (scrubbing) {
      ctx->ui_number_scrub_id = 0;
      ctx->ui_number_scrub_active = 0;
      scrubbing = 0;
      ta_set_focus(ctx, 0);
    }
  }

  if (focus && interactive && !cancelled) {
    if (number_parse_value(buffer, decimal_separator, &parsed)) {
      float clamped = (float) parsed;
      if (clamped < minimum) { clamped = minimum; }
      if (clamped > maximum) { clamped = maximum; }
      if (clamped != *value) {
        *value = clamped;
        res |= TA_RES_CHANGE;
      }
    }
  }

  /* Commit on Enter/blur. Invalid intermediate text reverts to the model and
  ** the model is rounded to the configured precision and clamped, so the
  ** formatted buffer and the caller's value agree once editing ends. */
  lost_focus = (focus_before || gained_focus || textbox_was_active) &&
    ctx->focus != id;
  if (lost_focus) {
    *value = number_finalize(*value, minimum, maximum, precision);
    number_format_value(buffer, capacity, (double) *value, precision,
      decimal_separator);
    ctx->ui_number_commit_id = id;
    ctx->ui_number_commit_value = *value;
  }
  {
    const char *node_label = config->accessible_label &&
      config->accessible_label[0] ? config->accessible_label :
      (property_row ? config->label : NULL);
    float node_step = config->accessible_step > 0.0f
      ? config->accessible_step : (step > 0.0f ? step : 1.0f);
    ta_AccessibilityNode *node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_SPIN_BUTTON, rect, node_label, buffer);
    if (node) {
      node->is_focused = ctx->focus == id;
      node->is_disabled = (flags & TA_UI_DISABLED) != 0;
      node->is_invalid = (flags & TA_UI_INVALID) != 0;
      node->has_numeric_value = 1;
      node->numeric_value = *value;
      node->numeric_minimum = minimum;
      node->numeric_maximum = maximum;
      node->has_numeric_step = 1;
      node->numeric_step = node_step;
      ta_accessibility_node_set_description(node, config->description);
    }
  }
  return res;
}


static ta_Id radio_item_id(ta_Context *context, int value)
{
  return ta_get_id(context, &value, (int) sizeof(value));
}

static int radio_item_activated(ta_Context *context, ta_Id id, ta_Rect rect)
{
  return ta_accessibility_consume_press(context, id) ||
    ta_control_released(context, id, rect) ||
    (context->focus == id && (context->key_released & TA_KEY_SPACE));
}

static void radio_item_frame(ta_Context *context, const ta_Ui *ui,
  ta_Rect rect, const char *label, int is_selected, ta_Id id)
{
  const ta_UiTheme *theme = ui->theme;
  int is_hovered = context->hover == id;
  int has_focus = context->focus == id;
  int circle_size = 14;
  ta_Rect circle;
  ta_Rect label_rect;
  if (is_hovered) { ta_set_cursor(context, TA_CURSOR_HAND); }
  ta_ui_frame(context, ui, rect,
    is_hovered ? theme->surface_hover : theme->input,
    tui_with_alpha(theme->border, 0), (float) theme->radius_md, 0);
  if (label) {
    label_rect = tui_inset_x(rect, theme->pad_x);
    label_rect.w -= 20;
    ta_ui_label(context, ui, ui->fonts.label, label_rect, label,
      theme->text_muted, TA_UI_TEXT_LEFT);
  }
  circle = ta_rect(rect.x + rect.w - theme->pad_x - circle_size,
    rect.y + (rect.h - circle_size) / 2, circle_size, circle_size);
  if (has_focus && context->focus_visible && theme->focus_width > 0) {
    ta_ui_circle_ring(context, tui_expand(circle, 2), theme->focus_width,
      theme->focus_ring);
  }
  ta_ui_frame(context, ui, circle,
    is_selected ? theme->brand : tui_with_alpha(theme->surface, 0),
    theme->border_strong, (float) (circle_size / 2), theme->border_width);
  if (is_selected) {
    ta_Rect dot = tui_inset(circle, 4);
    ta_ui_round_rect(context, dot, (float) (dot.w / 2), theme->brand_text);
  }
  {
    ta_AccessibilityNode *node = ta_accessibility_register(context, id,
      TA_ACCESSIBILITY_ROLE_RADIO_BUTTON, rect, label, NULL);
    if (node) {
      node->is_focused = context->focus == id;
      node->is_checked = is_selected;
      node->is_selected = is_selected;
    }
  }
}

int ta_ui_radio(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, int *selected, int value)
{
  ta_Id id;
  int changed = 0;
  if (!ctx || !ui || !ui->theme || !selected) { return 0; }
  ta_push_id(ctx, &selected, (int) sizeof(selected));
  id = radio_item_id(ctx, value);
  ta_pop_id(ctx);
  ta_update_control(ctx, id, rect, TA_OPT_FOCUSABLE);
  if (radio_item_activated(ctx, id, rect) && *selected != value) {
    *selected = value;
    changed |= TA_RES_CHANGE;
  }
  radio_item_frame(ctx, ui, rect, label, *selected == value, id);
  return changed;
}

int ta_ui_radio_group(ta_Context *ctx, const ta_Ui *ui,
  const ta_UiRadioItem *items, int count, int *selected, ta_Id id)
{
  ta_Id group_id;
  int changed = 0;
  int selected_index = -1;
  int focus_index = -1;
  int tab_stop_index;
  int index;
  ta_Rect group_bounds;
  int left;
  int top;
  int right;
  int bottom;
  if (!ctx || !ui || !ui->theme || !items || count <= 0 || !selected) {
    return 0;
  }
  group_id = id ? id : ta_get_id(ctx, &selected, (int) sizeof(selected));
  ta_push_id(ctx, &group_id, (int) sizeof(group_id));

  /* Stable item ids follow the caller's values, so non-contiguous values are
  ** first-class and reordering the array does not change an item's identity. */
  left = items[0].rect.x;
  top = items[0].rect.y;
  right = items[0].rect.x + items[0].rect.w;
  bottom = items[0].rect.y + items[0].rect.h;
  for (index = 0; index < count; index++) {
    ta_Id item_id = radio_item_id(ctx, items[index].value);
    if (ctx->focus == item_id) { focus_index = index; }
    if (*selected == items[index].value) { selected_index = index; }
    if (items[index].rect.x < left) { left = items[index].rect.x; }
    if (items[index].rect.y < top) { top = items[index].rect.y; }
    if (items[index].rect.x + items[index].rect.w > right) {
      right = items[index].rect.x + items[index].rect.w;
    }
    if (items[index].rect.y + items[index].rect.h > bottom) {
      bottom = items[index].rect.y + items[index].rect.h;
    }
  }
  group_bounds = ta_rect(left, top, right - left, bottom - top);
  tab_stop_index = focus_index >= 0 ? focus_index
    : (selected_index >= 0 ? selected_index : 0);

  ta_accessibility_open_group(ctx,
    tui_accessibility_group_id(ctx, group_id, "!radio-group"),
    TA_ACCESSIBILITY_ROLE_GROUP, group_bounds, NULL);
  for (index = 0; index < count; index++) {
    const ta_UiRadioItem *item = &items[index];
    ta_Id item_id = radio_item_id(ctx, item->value);
    ta_update_control(ctx, item_id, item->rect,
      index == tab_stop_index ? TA_OPT_FOCUSABLE : 0);
    if (radio_item_activated(ctx, item_id, item->rect) &&
        *selected != item->value) {
      *selected = item->value;
      changed |= TA_RES_CHANGE;
    }
    radio_item_frame(ctx, ui, item->rect, item->label,
      *selected == item->value, item_id);
  }
  ta_accessibility_close_group(ctx);

  /* Navigation belongs to the group, not to each radio, so the same key
  ** press cannot move selection twice. Focus follows the selected row. */
  if (focus_index >= 0) {
    int target_index = -1;
    if (ctx->key_pressed & (TA_KEY_UP | TA_KEY_LEFT)) {
      target_index = (focus_index + count - 1) % count;
    }
    if (ctx->key_pressed & (TA_KEY_DOWN | TA_KEY_RIGHT)) {
      target_index = (focus_index + 1) % count;
    }
    if (ctx->key_pressed & TA_KEY_HOME) { target_index = 0; }
    if (ctx->key_pressed & TA_KEY_END) { target_index = count - 1; }
    if (target_index >= 0) {
      if (*selected != items[target_index].value) {
        *selected = items[target_index].value;
        changed |= TA_RES_CHANGE;
      }
      if (target_index != focus_index) {
        ta_set_focus(ctx, radio_item_id(ctx, items[target_index].value));
      }
    }
  }

  ta_pop_id(ctx);
  return changed;
}


static ta_SliderMotionState *slider_motion_get(ta_Context *ctx,
  const void *key)
{
  int i;
  for (i = 0; i < ctx->slider_motion_count; i++) {
    if (ctx->slider_motions[i].key == key) {
      return &ctx->slider_motions[i];
    }
  }
  if (ctx->slider_motion_count < TA_SLIDER_MOTION_CAPACITY) {
    ta_SliderMotionState *state =
      &ctx->slider_motions[ctx->slider_motion_count++];
    memset(state, 0, sizeof(*state));
    state->key = key;
    return state;
  }
  return NULL;
}

static float slider_motion_pct(ta_Context *ctx, const void *key,
  float target, int snap)
{
  ta_SliderMotionState *state = slider_motion_get(ctx, key);
  double elapsed;
  float t;
  if (!state) { return target; }
  if (state->duration <= 0.0) {
    state->duration = 0.12;
    state->from_pct = target;
    state->to_pct = target;
    state->current_pct = target;
    state->start_time = ctx->time - state->duration;
    return target;
  }
  if (snap || ctx->time <= 0.0 || ctx->reduced_motion) {
    state->from_pct = target;
    state->to_pct = target;
    state->current_pct = target;
    state->start_time = ctx->time - state->duration;
    return target;
  }
  if (state->to_pct != target) {
    state->from_pct = state->current_pct;
    state->to_pct = target;
    state->start_time = ctx->time;
  }
  elapsed = ctx->time - state->start_time;
  t = (float) (elapsed / state->duration);
  if (t < 0.0f) { t = 0.0f; }
  if (t > 1.0f) { t = 1.0f; }
  t = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
  state->current_pct = state->from_pct +
    (state->to_pct - state->from_pct) * t;
  return state->current_pct;
}

int ta_ui_slider_ex(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, float *value, const ta_UiSliderConfig *config,
  ta_Id id)
{
  const ta_UiTheme *t;
  int hovered;
  int focused;
  int changed = 0;
  int interactive;
  float range;
  float percentage;
  char text[64];
  int text_width;
  ta_Rect value_rect;
  if (!ctx || !ui || !ui->theme || !value || !config) { return 0; }
  t = ui->theme;
  interactive = (config->flags & TA_UI_SLIDER_DISABLED) == 0;
  range = config->maximum - config->minimum;
  if (!id) { id = ta_get_id(ctx, &value, (int) sizeof(value)); }
  ta_update_control(ctx, id, rect,
    interactive ? TA_OPT_FOCUSABLE : TA_OPT_NOINTERACT);
  hovered = interactive && ctx->hover == id;
  focused = interactive && ctx->focus == id;
  if (hovered || (interactive && ctx->mouse_pressed_id == id)) {
    ta_set_cursor(ctx, TA_CURSOR_HAND);
  }
  if (interactive) {
    if (ta_accessibility_consume_press(ctx, id)) {
      ta_set_focus(ctx, id);
      focused = 1;
    }
    {
      char requested[TA_ACCESSIBILITY_VALUE_CAPACITY];
      if (ta_accessibility_consume_set_value(ctx, id, requested,
          (int) sizeof(requested))) {
        double parsed;
        if (number_parse_value(requested, '.', &parsed)) {
          float requested_value = (float) parsed;
          requested_value = tui_clampf(requested_value, config->minimum,
            config->maximum);
          if (requested_value != *value) {
            *value = requested_value;
            changed = 1;
          }
        }
      }
    }
    {
      int increments = ta_accessibility_consume_increment(ctx, id);
      int decrements = ta_accessibility_consume_decrement(ctx, id);
      if (increments != 0 || decrements != 0) {
        float adjust_step = config->step > 0.0f ? config->step : range / 100.0f;
        float next;
        if (adjust_step <= 0.0f) { adjust_step = 1.0f; }
        next = *value + (float) (increments - decrements) * adjust_step;
        if (config->step > 0.0f) {
          next = config->minimum + floorf((next - config->minimum) /
            config->step + 0.5f) * config->step;
        }
        next = tui_clampf(next, config->minimum, config->maximum);
        if (next != *value) {
          *value = next;
          changed = 1;
        }
      }
    }
  }
  if (interactive && (ctx->mouse_pressed & TA_MOUSE_LEFT) && hovered) {
    ta_set_focus(ctx, id);
    focused = 1;
  }
  if (focused && (ctx->mouse_down & TA_MOUSE_LEFT) &&
      ctx->mouse_pressed_id == id && rect.w > 0) {
    float next;
    percentage = (float) (ctx->mouse_pos.x - rect.x) / (float) rect.w;
    percentage = tui_clampf(percentage, 0.0f, 1.0f);
    next = config->minimum + percentage * range;
    if (config->step > 0.0f) {
      next = config->minimum +
        floorf((next - config->minimum) / config->step + 0.5f) * config->step;
    }
    next = tui_clampf(next, config->minimum, config->maximum);
    if (next != *value) {
      *value = next;
      changed = 1;
    }
  }
  if (focused && (ctx->key_pressed &
      (TA_KEY_LEFT | TA_KEY_RIGHT | TA_KEY_UP | TA_KEY_DOWN |
       TA_KEY_HOME | TA_KEY_END))) {
    float keyboard_step = config->step > 0.0f ? config->step :
      range / 100.0f;
    float snap_grid = config->step;
    float next = *value;
    if (keyboard_step <= 0.0f) { keyboard_step = 1.0f; }
    if (ctx->key_down & TA_KEY_SHIFT) {
      keyboard_step *= 0.1f;
      snap_grid = keyboard_step;
    }
    if (ctx->key_down & TA_KEY_ALT) { keyboard_step *= 10.0f; }
    if (ctx->key_pressed & (TA_KEY_LEFT | TA_KEY_DOWN)) {
      next -= keyboard_step;
    }
    if (ctx->key_pressed & (TA_KEY_RIGHT | TA_KEY_UP)) {
      next += keyboard_step;
    }
    if (ctx->key_pressed & TA_KEY_HOME) { next = config->minimum; }
    if (ctx->key_pressed & TA_KEY_END) { next = config->maximum; }
    next = tui_clampf(next, config->minimum, config->maximum);
    if (snap_grid > 0.0f) {
      next = config->minimum +
        floorf((next - config->minimum) / snap_grid + 0.5f) * snap_grid;
      next = tui_clampf(next, config->minimum, config->maximum);
    }
    if (next != *value) {
      *value = next;
      changed = 1;
    }
  }
  percentage = range > 0.0f ? (*value - config->minimum) / range : 0.0f;
  percentage = tui_clampf(percentage, 0.0f, 1.0f);
  ta_ui_frame(ctx, ui, rect, t->track, tui_with_alpha(t->border, 0),
    (float) t->radius_md, 0);
  if (percentage > 0.0f) {
    ta_Rect fill = rect;
    fill.w = (int) ((float) rect.w * percentage + 0.5f);
    if (fill.w > 0) {
      ta_ui_round_rect(ctx, fill, (float) t->radius_md,
        interactive ? t->track_active :
        tui_with_alpha(t->track_active, 90));
    }
  }
  if (interactive && (config->flags & TA_UI_SLIDER_HASHMARKS) &&
      (hovered || focused)) {
    int index;
    for (index = 1; index <= 9; index++) {
      ta_Rect mark = ta_rect(rect.x + rect.w * index / 10 - 1,
        rect.y + rect.h / 2 - 1, 1, 2);
      ta_draw_rect(ctx, mark, t->hashmark);
    }
    {
      ta_Rect thumb = ta_rect(rect.x + (int) ((float) rect.w * percentage),
        rect.y + (rect.h - (t->control_md / 2)) / 2, 3,
        t->control_md / 2);
      if (thumb.x < rect.x + 5) { thumb.x = rect.x + 5; }
      if (thumb.x + thumb.w > rect.x + rect.w - 2) {
        thumb.x = rect.x + rect.w - 2 - thumb.w;
      }
      ta_ui_round_rect(ctx, thumb, 2.0f, t->slider_thumb);
    }
  }
  if (label) {
    ta_Rect label_rect = tui_inset_x(rect, t->pad_x + t->pad_x / 4);
    ta_ui_label(ctx, ui, ui->fonts.label, label_rect, label,
      interactive ? t->field_label : t->text_disabled, TA_UI_TEXT_LEFT);
  }
  snprintf(text, sizeof(text), "%.*f%s", config->precision, (double) *value,
    config->suffix ? config->suffix : "");
  text_width = ctx->text_width(ui->fonts.mono, text, (int) strlen(text));
  value_rect = tui_inset_x(rect, t->pad_x + t->pad_x / 4);
  value_rect.x = rect.x + rect.w - (t->pad_x + t->pad_x / 4) - text_width;
  value_rect.w = text_width + 1;
  ta_ui_label(ctx, ui, ui->fonts.mono, value_rect, text,
    interactive ? t->text : t->text_disabled, TA_UI_TEXT_LEFT);
  if (focused && ctx->focus_visible && t->focus_width > 0) {
    ta_ui_focus_outline(ctx, rect, (float) t->radius_md, t->focus_width,
      t->focus_ring);
  }
  {
    float slider_step = config->step > 0.0f ? config->step :
      (range > 0.0f ? range / 100.0f : 1.0f);
    ta_AccessibilityNode *node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_SLIDER, rect, label, text);
    if (node) {
      node->is_focused = focused;
      node->is_disabled = !interactive;
      node->has_numeric_value = 1;
      node->numeric_value = *value;
      node->numeric_minimum = config->minimum;
      node->numeric_maximum = config->maximum;
      node->has_numeric_step = 1;
      node->numeric_step = slider_step;
      ta_accessibility_node_set_description(node, config->description);
    }
  }
  return changed ? TA_RES_CHANGE : 0;
}

int ta_ui_scrubber(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  float *value, const ta_UiScrubberConfig *config, ta_Id id)
{
  const ta_UiTheme *t;
  int hovered;
  int focused;
  int changed = 0;
  int interactive;
  int precision;
  float minimum;
  float maximum;
  float step;
  float range;
  float percentage;
  float window_minimum;
  float window_maximum;
  float window_range;
  int track_height;
  int thumb_size;
  ta_Color track_color;
  ta_Color fill_color;
  ta_Color thumb_color;
  char value_text[32];
  if (!ctx || !ui || !ui->theme || !value || !config) { return 0; }
  t = ui->theme;
  minimum = config->minimum;
  maximum = config->maximum;
  if (!isfinite(minimum)) { minimum = 0.0f; }
  if (!isfinite(maximum)) { maximum = minimum; }
  if (minimum > maximum) { maximum = minimum; }
  step = config->step;
  if (!isfinite(step) || step < 0.0f) { step = 0.0f; }
  precision = config->precision;
  if (precision < 0) { precision = 2; }
  if (precision > 6) { precision = 6; }
  range = maximum - minimum;
  window_minimum = minimum;
  window_maximum = maximum;
  if (config->visible_maximum > config->visible_minimum) {
    window_minimum = tui_clampf(config->visible_minimum, minimum, maximum);
    window_maximum = tui_clampf(config->visible_maximum, minimum, maximum);
  }
  window_range = window_maximum - window_minimum;
  interactive = !config->disabled;
  if (!isfinite(*value)) { *value = minimum; }
  *value = tui_clampf(*value, minimum, maximum);
  if (!id) { id = ta_get_id(ctx, &value, (int) sizeof(value)); }
  ta_update_control(ctx, id, rect,
    interactive ? TA_OPT_FOCUSABLE : TA_OPT_NOINTERACT);
  hovered = interactive && ctx->hover == id;
  focused = interactive && ctx->focus == id;
  if (hovered || (interactive && ctx->mouse_pressed_id == id)) {
    ta_set_cursor(ctx, TA_CURSOR_HAND);
  }
  if (interactive) {
    if (ta_accessibility_consume_press(ctx, id)) {
      ta_set_focus(ctx, id);
      focused = 1;
    }
    {
      char requested[TA_ACCESSIBILITY_VALUE_CAPACITY];
      if (ta_accessibility_consume_set_value(ctx, id, requested,
          (int) sizeof(requested))) {
        double parsed;
        if (number_parse_value(requested, '.', &parsed)) {
          float requested_value = (float) parsed;
          requested_value = tui_clampf(requested_value, minimum, maximum);
          if (step > 0.0f) {
            requested_value = minimum +
              floorf((requested_value - minimum) / step + 0.5f) * step;
            requested_value = tui_clampf(requested_value, minimum, maximum);
          }
          if (requested_value != *value) {
            *value = requested_value;
            changed = 1;
          }
        }
      }
    }
    {
      int increments = ta_accessibility_consume_increment(ctx, id);
      int decrements = ta_accessibility_consume_decrement(ctx, id);
      if (increments != 0 || decrements != 0) {
        float adjust_step = step > 0.0f ? step :
          (range > 0.0f ? range / 100.0f : 1.0f);
        float next = *value + (float) (increments - decrements) * adjust_step;
        if (step > 0.0f) {
          next = minimum +
            floorf((next - minimum) / step + 0.5f) * step;
        }
        next = tui_clampf(next, minimum, maximum);
        if (next != *value) {
          *value = next;
          changed = 1;
        }
      }
    }
    if ((ctx->mouse_pressed & TA_MOUSE_LEFT) && hovered) {
      ta_set_focus(ctx, id);
      focused = 1;
    }
    if (focused && (ctx->mouse_down & TA_MOUSE_LEFT) &&
        ctx->mouse_pressed_id == id && rect.w > 0) {
      float next;
      percentage = (float) (ctx->mouse_pos.x - rect.x) / (float) rect.w;
      percentage = tui_clampf(percentage, 0.0f, 1.0f);
      next = window_minimum + percentage * window_range;
      if (step > 0.0f) {
        next = minimum + floorf((next - minimum) / step + 0.5f) * step;
      }
      next = tui_clampf(next, minimum, maximum);
      if (next != *value) {
        *value = next;
        changed = 1;
      }
    }
    if (focused && (ctx->key_pressed &
        (TA_KEY_LEFT | TA_KEY_RIGHT | TA_KEY_UP | TA_KEY_DOWN |
         TA_KEY_HOME | TA_KEY_END))) {
      float keyboard_step = step > 0.0f ? step :
        (range > 0.0f ? range / 100.0f : 1.0f);
      float snap_grid = step;
      float next = *value;
      if (keyboard_step <= 0.0f) { keyboard_step = 1.0f; }
      if (ctx->key_down & TA_KEY_SHIFT) {
        keyboard_step *= 0.1f;
        snap_grid = keyboard_step;
      }
      if (ctx->key_down & TA_KEY_ALT) { keyboard_step *= 10.0f; }
      if (ctx->key_pressed & (TA_KEY_LEFT | TA_KEY_DOWN)) {
        next -= keyboard_step;
      }
      if (ctx->key_pressed & (TA_KEY_RIGHT | TA_KEY_UP)) {
        next += keyboard_step;
      }
      if (ctx->key_pressed & TA_KEY_HOME) { next = minimum; }
      if (ctx->key_pressed & TA_KEY_END) { next = maximum; }
      next = tui_clampf(next, minimum, maximum);
      if (snap_grid > 0.0f) {
        next = minimum +
          floorf((next - minimum) / snap_grid + 0.5f) * snap_grid;
        next = tui_clampf(next, minimum, maximum);
      }
      if (next != *value) {
        *value = next;
        changed = 1;
      }
    }
  }
  percentage = window_range > 0.0f
    ? (*value - window_minimum) / window_range : 0.0f;
  percentage = tui_clampf(percentage, 0.0f, 1.0f);
  track_height = config->track_height > 0 ? config->track_height : 4;
  if (track_height > rect.h) { track_height = rect.h; }
  thumb_size = config->thumb_size > 0 ? config->thumb_size : 0;
  if (thumb_size > rect.h) { thumb_size = rect.h; }
  track_color = config->track_color.a > 0 ? config->track_color : t->track;
  fill_color = config->fill_color.a > 0 ? config->fill_color : t->track_active;
  thumb_color = config->thumb_color.a > 0 ? config->thumb_color : t->brand;
  if (focused && ctx->focus_visible && t->focus_width > 0) {
    ta_ui_focus_outline(ctx, rect, (float) t->radius_md, t->focus_width,
      t->focus_ring);
  }
  if (!(config->flags & TA_UI_SCRUBBER_HIDE_TRACK)) {
    ta_Rect track = ta_rect(rect.x, rect.y + (rect.h - track_height) / 2,
      rect.w, track_height);
    ta_ui_round_rect(ctx, track, (float) track_height * 0.5f, track_color);
    if (percentage > 0.0f) {
      ta_Rect fill = track;
      fill.w = (int) ((float) rect.w * percentage + 0.5f);
      if (fill.w > 0) {
        ta_ui_round_rect(ctx, fill, (float) track_height * 0.5f, fill_color);
      }
    }
  }
  if (thumb_size > 0 && !(config->flags & TA_UI_SCRUBBER_HIDE_TRACK)) {
    int thumb_x = rect.x + (int) ((float) rect.w * percentage + 0.5f) -
      thumb_size / 2;
    int thumb_y = rect.y + (rect.h - thumb_size) / 2;
    if (thumb_x < rect.x) { thumb_x = rect.x; }
    if (thumb_x + thumb_size > rect.x + rect.w) {
      thumb_x = rect.x + rect.w - thumb_size;
    }
    ta_ui_round_rect(ctx, ta_rect(thumb_x, thumb_y, thumb_size, thumb_size),
      (float) thumb_size * 0.5f, thumb_color);
  }
  snprintf(value_text, sizeof(value_text), "%.*f", precision,
    (double) *value);
  {
    float scrubber_step = step > 0.0f ? step :
      (range > 0.0f ? range / 100.0f : 1.0f);
    ta_AccessibilityNode *node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_SLIDER, rect, config->label, value_text);
    if (node) {
      node->is_focused = focused;
      node->is_disabled = config->disabled != 0;
      node->has_numeric_value = 1;
      node->numeric_value = *value;
      node->numeric_minimum = minimum;
      node->numeric_maximum = maximum;
      node->has_numeric_step = 1;
      node->numeric_step = scrubber_step;
      ta_accessibility_node_set_description(node, config->description);
    }
  }
  return changed ? TA_RES_CHANGE : 0;
}

static int slider_impl(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, float *value, float min, float max, const char *suffix,
  int precision, int flags)
{
  const ta_UiTheme *t;
  ta_Id id;
  int interactive;
  int hover, focus;
  int res = 0;
  int value_w;
  ta_Rect value_rect;
  char buf[64];
  float pct;
  if (!ctx || !ui || !ui->theme || !value) { return 0; }
  t = ui->theme;
  interactive = (flags & TA_UI_SLIDER_DISABLED) == 0;
  id = ta_get_id(ctx, &value, (int) sizeof(value));
  ta_update_control(ctx, id, rect,
    interactive ? TA_OPT_FOCUSABLE : TA_OPT_NOINTERACT);
  hover = interactive && ctx->hover == id;
  focus = interactive && ctx->focus == id;
  if (hover || (interactive && ctx->mouse_pressed_id == id)) {
    ta_set_cursor(ctx, TA_CURSOR_HAND);
  }
  if (interactive) {
    if (ta_accessibility_consume_press(ctx, id)) {
      ta_set_focus(ctx, id);
      focus = 1;
    }
    {
      char requested[TA_ACCESSIBILITY_VALUE_CAPACITY];
      if (ta_accessibility_consume_set_value(ctx, id, requested,
          (int) sizeof(requested))) {
        double parsed;
        if (number_parse_value(requested, '.', &parsed)) {
          float requested_value = (float) parsed;
          requested_value = tui_clampf(requested_value, min, max);
          if (requested_value != *value) {
            *value = requested_value;
            res |= TA_RES_CHANGE;
          }
        }
      }
    }
    {
      int increments = ta_accessibility_consume_increment(ctx, id);
      int decrements = ta_accessibility_consume_decrement(ctx, id);
      if (increments != 0 || decrements != 0) {
        float adjust_step = (max - min) / 100.0f;
        float next;
        if (adjust_step <= 0.0f) { adjust_step = 1.0f; }
        next = *value + (float) (increments - decrements) * adjust_step;
        next = tui_clampf(next, min, max);
        if (next != *value) {
          *value = next;
          res |= TA_RES_CHANGE;
        }
      }
    }
  }
  if (focus && (ctx->mouse_down & TA_MOUSE_LEFT) &&
      ctx->mouse_pressed_id == id && rect.w > 0) {
    float nv;
    pct = (float) (ctx->mouse_pos.x - rect.x) / (float) rect.w;
    pct = tui_clampf(pct, 0.0f, 1.0f);
    nv = min + pct * (max - min);
    if (nv != *value) { *value = nv; res |= TA_RES_CHANGE; }
  }
  if (focus) {
    float keyboard_step = (max - min) / 100.0f;
    float next = *value;
    if (keyboard_step <= 0.0f) { keyboard_step = 1.0f; }
    if (ctx->key_down & TA_KEY_SHIFT) { keyboard_step /= 10.0f; }
    if (ctx->key_pressed & (TA_KEY_LEFT | TA_KEY_DOWN)) {
      next -= keyboard_step;
    }
    if (ctx->key_pressed & (TA_KEY_RIGHT | TA_KEY_UP)) {
      next += keyboard_step;
    }
    if (ctx->key_pressed & TA_KEY_HOME) { next = min; }
    if (ctx->key_pressed & TA_KEY_END) { next = max; }
    next = tui_clampf(next, min, max);
    if (next != *value) { *value = next; res |= TA_RES_CHANGE; }
  }
  pct = max > min ? (*value - min) / (max - min) : 0.0f;
  pct = tui_clampf(pct, 0.0f, 1.0f);
  pct = slider_motion_pct(ctx, value, pct,
    focus && (ctx->mouse_down & TA_MOUSE_LEFT) &&
    !(ctx->mouse_pressed & TA_MOUSE_LEFT));
  if (focus && ctx->focus_visible && t->focus_width > 0) {
    ta_ui_focus_outline(ctx, rect, (float) t->radius_md, t->focus_width,
      t->focus_ring);
  }
  ta_ui_frame(ctx, ui, rect,
    hover ? t->surface_hover : t->input, tui_with_alpha(t->border, 0),
    (float) t->radius_md, 0);
  if (pct > 0.0f) {
    ta_Rect fill = rect;
    fill.w = (int) ((float) rect.w * pct);
    if (fill.w > 0) {
      ta_ui_round_rect(ctx, fill, (float) t->radius_md,
        interactive ? (focus || hover ? t->surface_pressed : t->surface_hover)
        : tui_with_alpha(t->surface_hover, 60));
    }
  }
  if (label) {
    ta_Rect lr = tui_inset_x(rect, t->pad_x);
    ta_ui_label(ctx, ui, ui->fonts.label, lr, label,
      interactive ? t->text_muted : t->text_disabled, TA_UI_TEXT_LEFT);
  }
  snprintf(buf, sizeof(buf), "%.*f%s", precision, (double) *value,
    suffix ? suffix : "");
  value_w = ctx->text_width(ui->fonts.mono, buf, (int) strlen(buf));
  value_rect = tui_inset_x(rect, t->pad_x);
  value_rect.x = rect.x + rect.w - t->pad_x - value_w;
  value_rect.w = value_w + 1;
  ta_ui_label(ctx, ui, ui->fonts.mono, value_rect, buf,
    interactive ? t->text : t->text_disabled, TA_UI_TEXT_LEFT);
  {
    float slider_step = max > min ? (max - min) / 100.0f : 1.0f;
    ta_AccessibilityNode *node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_SLIDER, rect, label, buf);
    if (node) {
      node->is_focused = focus;
      node->is_disabled = !interactive;
      node->has_numeric_value = 1;
      node->numeric_value = *value;
      node->numeric_minimum = min;
      node->numeric_maximum = max;
      node->has_numeric_step = 1;
      node->numeric_step = slider_step;
    }
  }
  return res;
}


int ta_ui_slider(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, float *value, float min, float max, const char *suffix,
  int precision)
{
  return slider_impl(ctx, ui, rect, label, value, min, max, suffix,
    precision, 0);
}


int ta_ui_slider_flags(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, float *value, float min, float max, const char *suffix,
  int precision, int flags)
{
  return slider_impl(ctx, ui, rect, label, value, min, max, suffix,
    precision, flags);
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
  ta_update_control(ctx, id, rect, TA_OPT_FOCUSABLE);
  hover = ctx->hover == id;
  if (hover) { ta_set_cursor(ctx, TA_CURSOR_HAND); }
  if (ta_accessibility_consume_press(ctx, id) ||
      ta_control_released(ctx, id, rect) ||
      (ctx->focus == id && (ctx->key_released & TA_KEY_SPACE))) {
    *checked = !*checked;
    res |= TA_RES_CHANGE;
  }
  ta_ui_frame(ctx, ui, rect,
    hover ? t->surface_hover : t->input, tui_with_alpha(t->border, 0),
    (float) t->radius_md, 0);
  if (label) {
    ta_Rect lr = tui_inset_x(rect, t->pad_x);
    lr.w -= 18;
    ta_ui_label(ctx, ui, ui->fonts.label, lr, label, t->text_muted,
      TA_UI_TEXT_LEFT);
  }
  size = 12;
  box = ta_rect(rect.x + rect.w - t->pad_x - size,
    rect.y + (rect.h - size) / 2, size, size);
  if (ctx->focus == id && ctx->focus_visible && t->focus_width > 0) {
    ta_ui_focus_outline(ctx, tui_expand(box, 2),
      (float) (t->radius_xs + 2), t->focus_width, t->focus_ring);
  }
  ta_ui_frame(ctx, ui, box,
    *checked ? t->brand : tui_with_alpha(t->surface, 0), t->border_strong,
    (float) t->radius_xs, t->border_width);
  if (*checked) {
    ta_Rect ir = tui_inset(box, 2);
    ta_ui_icon(ctx, ui, TA_UI_ICON_CHECK, ir, t->brand_text);
  }
  {
    ta_AccessibilityNode *node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_CHECKBOX, rect, label, NULL);
    if (node) {
      node->is_focused = ctx->focus == id;
      node->is_checked = *checked;
    }
  }
  return res;
}

static int color_hex_digit(char value) {
  if (value >= '0' && value <= '9') { return value - '0'; }
  if (value >= 'a' && value <= 'f') { return value - 'a' + 10; }
  if (value >= 'A' && value <= 'F') { return value - 'A' + 10; }
  return -1;
}

static ta_Color color_input_parse(const char *hex, ta_Color fallback) {
  unsigned int value = 0;
  int index;
  if (!hex || hex[0] != '#' || hex[1] == '\0') { return fallback; }
  for (index = 0; index < 6; index++) {
    int digit = color_hex_digit(hex[1 + index]);
    if (digit < 0) { return fallback; }
    value = (value << 4) | (unsigned int) digit;
  }
  if (hex[7] != '\0') { return fallback; }
  return ta_color((int) ((value >> 16) & 0xff), (int) ((value >> 8) & 0xff),
    (int) (value & 0xff), 255);
}

static ta_Rect color_input_popup_rect(ta_Context *ctx, const ta_UiTheme *theme,
  ta_Rect anchor) {
  int width = theme->pad_x * 2 + 4 * (theme->control_sm + theme->pad_y);
  int height = theme->pad_y * 2 + 2 * (theme->control_sm / 2 + theme->pad_y);
  ta_Rect popup = ta_rect(anchor.x, anchor.y + anchor.h + 4, width, height);
  return ta_clamp_popup_rect(ctx, popup, anchor);
}

/* The palette is a 4x2 grid of fixed-size swatches, with the theme padding as
** the outer inset and the same value between cells. */
static void color_palette_layout(const ta_UiTheme *theme, ta_Rect popup,
  ta_Rect *swatches, int count)
{
  ta_GridOptions options;
  ta_GridTrack columns[4];
  ta_GridTrack rows[2];
  ta_GridPlacement cells[8];
  ta_Rect bounds;
  int i;
  if (count > 8) { count = 8; }
  memset(&options, 0, sizeof(options));
  memset(cells, 0, sizeof(cells));
  options.column_gap = theme->pad_y;
  options.row_gap = theme->pad_y;
  for (i = 0; i < 4; i++) {
    columns[i].fixed = theme->control_sm;
    columns[i].weight = 0;
  }
  for (i = 0; i < 2; i++) {
    rows[i].fixed = theme->control_sm / 2;
    rows[i].weight = 0;
  }
  for (i = 0; i < count; i++) {
    cells[i].column = i % 4;
    cells[i].row = i / 4;
    cells[i].column_span = 1;
    cells[i].row_span = 1;
  }
  bounds = ta_rect(popup.x + theme->pad_x, popup.y + theme->pad_y,
    popup.w - theme->pad_x * 2, popup.h - theme->pad_y * 2);
  ta_grid_layout(bounds, &options, columns, 4, rows, 2, cells, count, swatches);
}

static void color_input_close(ta_Context *ctx, ta_Id id) {
  ta_Container *popup;
  ta_push_id(ctx, &id, (int) sizeof(id));
  popup = ta_get_container(ctx, "!color");
  ta_pop_id(ctx);
  if (popup) { popup->open = 0; }
  if (ctx->ui_popup_owner == id) {
    ctx->ui_popup_owner = 0;
    ctx->popup_modal = 1;
  }
  ta_set_focus(ctx, id);
}

static int color_hex_matches(const char *first, const char *second)
{
  int index;
  if (!first || !second) { return 0; }
  for (index = 0; index < 7; index++) {
    unsigned char a = (unsigned char) first[index];
    unsigned char b = (unsigned char) second[index];
    if (a >= 'a' && a <= 'f') { a = (unsigned char) (a - 'a' + 'A'); }
    if (b >= 'a' && b <= 'f') { b = (unsigned char) (b - 'a' + 'A'); }
    if (a != b) { return 0; }
    if (!a) { return 1; }
  }
  return 1;
}

int ta_ui_color_input(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, char *hex, int capacity, ta_Id id)
{
  static const char *const palette[8] = {
    "#FFFFFF", "#000000", "#2569AD", "#00A355",
    "#F49500", "#FF6467", "#A855F7", "#14B8A6"
  };
  static const char *const palette_labels[8] = {
    "White", "Black", "Blue", "Green", "Orange", "Red", "Purple", "Teal"
  };
  const ta_UiTheme *t;
  int hovered;
  int focused;
  int was_open;
  int changed = 0;
  int swatch_size;
  ta_Rect swatch;
  char upper[10];
  int index;
  if (!ctx || !ui || !ui->theme || !hex || capacity < 8) { return 0; }
  t = ui->theme;
  if (!id) { id = ta_get_id(ctx, &hex, (int) sizeof(hex)); }
  was_open = ctx->ui_popup_owner == id;
  ta_update_control(ctx, id, rect, TA_OPT_FOCUSABLE |
    (was_open ? TA_OPT_POPUP_CHILD : 0));
  hovered = ctx->hover == id;
  focused = ctx->focus == id;
  if (hovered) { ta_set_cursor(ctx, TA_CURSOR_HAND); }
  swatch_size = t->control_md - t->pad_x * 3 / 2;
  swatch = ta_rect(rect.x + rect.w - t->pad_x - swatch_size,
    rect.y + (rect.h - swatch_size) / 2, swatch_size, swatch_size);

  if (was_open) {
    ta_Rect popup_rect = color_input_popup_rect(ctx, t, rect);
    int requested_press = ta_accessibility_consume_press(ctx, id);
    int close_requested = 0;
    int commit_requested = 0;
    ctx->ui_popup_frame = ctx->frame;
    ctx->popup_modal = 1;
    if (ctx->ui_color_active < 0) { ctx->ui_color_active = 0; }
    if (ctx->ui_color_active >= 8) { ctx->ui_color_active = 7; }
    if (ctx->key_pressed & TA_KEY_ESCAPE) {
      close_requested = 1;
    } else if (ctx->key_pressed & TA_KEY_RETURN ||
        ctx->key_released & TA_KEY_SPACE) {
      commit_requested = 1;
    } else {
      int active = ctx->ui_color_active;
      if (ctx->key_pressed & TA_KEY_LEFT) {
        if (active % 4 > 0) { active--; }
      }
      if (ctx->key_pressed & TA_KEY_RIGHT) {
        if (active % 4 < 3) { active++; }
      }
      if (ctx->key_pressed & TA_KEY_UP) {
        if (active >= 4) { active -= 4; }
      }
      if (ctx->key_pressed & TA_KEY_DOWN) {
        if (active < 4) { active += 4; }
      }
      if (ctx->key_pressed & TA_KEY_HOME) { active = 0; }
      if (ctx->key_pressed & TA_KEY_END) { active = 7; }
      ctx->ui_color_active = active;
    }
    if (ctx->mouse_pressed &&
        !(ctx->mouse_pos.x >= popup_rect.x &&
          ctx->mouse_pos.y >= popup_rect.y &&
          ctx->mouse_pos.x < popup_rect.x + popup_rect.w &&
          ctx->mouse_pos.y < popup_rect.y + popup_rect.h)) {
      close_requested = 1;
      ctx->mouse_pressed_id = 0;
    }
    if (close_requested) {
      int from_pointer = ctx->mouse_pressed != 0;
      color_input_close(ctx, id);
      if (from_pointer) { ctx->focus_visible = 0; }
    } else if (commit_requested) {
      snprintf(hex, (size_t) capacity, "%s", palette[ctx->ui_color_active]);
      changed = 1;
      color_input_close(ctx, id);
    } else if (requested_press) {
      commit_requested = 1;
      snprintf(hex, (size_t) capacity, "%s", palette[ctx->ui_color_active]);
      changed = 1;
      color_input_close(ctx, id);
    }
  }

  ta_ui_frame(ctx, ui, rect, hovered ? t->input_hover : t->input,
    tui_with_alpha(t->border, 0), (float) t->radius_md, 0);
  ta_ui_label(ctx, ui, ui->fonts.label,
    ta_rect(rect.x + t->pad_x, rect.y, rect.w / 2, rect.h),
    label,
    t->text_muted, TA_UI_TEXT_LEFT);
  for (index = 0; index < 9 && hex[index]; index++) {
    upper[index] = hex[index];
    if (upper[index] >= 'a' && upper[index] <= 'f') {
      upper[index] = (char) (upper[index] - 'a' + 'A');
    }
  }
  upper[index] = '\0';
  {
    int text_width = ctx->text_width(ui->fonts.mono, upper, -1);
    ta_ui_label(ctx, ui, ui->fonts.mono,
      ta_rect(swatch.x - t->pad_x - text_width, rect.y, text_width + 1,
        rect.h), upper, t->text, TA_UI_TEXT_LEFT);
  }
  ta_ui_round_rect(ctx, swatch, (float) t->radius_xs,
    color_input_parse(hex, ta_color(255, 255, 255, 255)));
  ta_ui_focus_outline(ctx, swatch, (float) t->radius_xs, 1,
    tui_with_alpha(t->border_strong, 80));
  if (focused && ctx->focus_visible && t->focus_width > 0) {
    ta_ui_focus_outline(ctx, rect, (float) t->radius_md, t->focus_width,
      t->focus_ring);
  }
  if (ctx->ui_popup_owner != id &&
      !(ctx->popup_modal && ctx->ui_popup_frame == ctx->frame) &&
      (ta_accessibility_consume_press(ctx, id) ||
       ta_control_released(ctx, id, rect) ||
       (focused && ((ctx->key_released & TA_KEY_SPACE) ||
        (ctx->key_pressed & TA_KEY_RETURN))))) {
    ta_Rect popup_rect = color_input_popup_rect(ctx, t, rect);
    int active = 0;
    ta_push_id(ctx, &id, (int) sizeof(id));
    ta_open_popup_at(ctx, "!color", popup_rect);
    ta_pop_id(ctx);
    for (index = 0; index < 8; index++) {
      if (color_hex_matches(hex, palette[index])) { active = index; break; }
    }
    ctx->ui_color_active = active;
    ctx->ui_popup_owner = id;
    ctx->popup_modal = 1;
    ctx->ui_popup_frame = ctx->frame;
    ta_set_focus(ctx, id);
    focused = 1;
  }
  if (ctx->ui_popup_owner == id) {
    ta_Rect popup_rect = color_input_popup_rect(ctx, t, rect);
    int open;
    ctx->ui_popup_frame = ctx->frame;
    ta_push_id(ctx, &id, (int) sizeof(id));
    open = ta_begin_popup_at(ctx, "!color", popup_rect);
    ta_pop_id(ctx);
    if (!open) {
      color_input_close(ctx, id);
    } else {
      ta_Rect swatches[8];
      int closed = 0;
      ta_AccessibilityNode *list_node;
      ta_Id active_item_id = 0;
      ctx->popup_modal = 1;
      color_palette_layout(t, popup_rect, swatches, 8);
      list_node = ta_accessibility_open_group(ctx,
        tui_accessibility_group_id(ctx, id, "!color-list"),
        TA_ACCESSIBILITY_ROLE_LIST, popup_rect, label);
      for (index = 0; index < 8 && !closed; index++) {
        ta_Rect item = swatches[index];
        ta_Id item_id;
        int item_hovered;
        int item_requested;
        ta_push_id(ctx, &id, (int) sizeof(id));
        item_id = ta_get_id(ctx, &index, (int) sizeof(index));
        ta_pop_id(ctx);
        ta_update_control(ctx, item_id, item, TA_OPT_POPUP_CHILD);
        item_hovered = ctx->hover == item_id;
        if (item_hovered) {
          ctx->ui_color_active = index;
          ta_set_cursor(ctx, TA_CURSOR_HAND);
        }
        if (index == ctx->ui_color_active) { active_item_id = item_id; }
        ta_ui_round_rect(ctx, item, (float) t->radius_xs,
          color_input_parse(palette[index], ta_color(255, 255, 255, 255)));
        if (item_hovered || index == ctx->ui_color_active) {
          ta_ui_focus_outline(ctx, item, (float) t->radius_xs,
            t->focus_width, t->focus_ring);
        }
        item_requested = ta_accessibility_consume_press(ctx, item_id);
        if (item_requested || ta_control_released(ctx, item_id, item)) {
          int from_pointer = !item_requested;
          snprintf(hex, (size_t) capacity, "%s", palette[index]);
          changed = 1;
          color_input_close(ctx, id);
          if (from_pointer) { ctx->focus_visible = 0; }
          closed = 1;
        }
        {
          ta_AccessibilityNode *node = ta_accessibility_register(ctx,
            item_id, TA_ACCESSIBILITY_ROLE_OPTION, item,
            palette_labels[index], palette[index]);
          if (node) {
            node->is_focused = index == ctx->ui_color_active;
            node->is_selected = index == ctx->ui_color_active;
            node->position_in_set = index + 1;
            node->size_of_set = 8;
          }
        }
      }
      if (list_node) {
        list_node->has_active_descendant = 1;
        list_node->active_descendant = active_item_id;
      }
      ta_accessibility_close_group(ctx);
      ta_end_window(ctx);
    }
  }
  {
    ta_AccessibilityNode *node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_COLOR_WELL, rect, label, upper);
    if (node) {
      node->is_focused = focused;
      node->has_popup = 1;
      node->is_expanded = ctx->ui_popup_owner == id;
      if (ctx->ui_popup_owner == id) {
        ta_Id active_item = 0;
        int active_index = ctx->ui_color_active;
        if (active_index < 0) { active_index = 0; }
        if (active_index > 7) { active_index = 7; }
        ta_push_id(ctx, &id, (int) sizeof(id));
        active_item = ta_get_id(ctx, &active_index, (int) sizeof(active_index));
        ta_pop_id(ctx);
        node->has_active_descendant = 1;
        node->active_descendant = active_item;
      }
    }
  }
  return changed;
}
