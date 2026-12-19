/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"

#include <stdio.h>
#include <stdlib.h>

static float splitter_nonnegative(float value) {
  return isfinite(value) && value > 0.0f ? value : 0.0f;
}

static float splitter_clamp(float value, float total, float minimum_first,
  float minimum_second, float *minimum_out, float *maximum_out)
{
  float first = splitter_nonnegative(minimum_first);
  float second = splitter_nonnegative(minimum_second);
  float minimum;
  float maximum;
  if (!isfinite(total) || total < 0.0f) { total = 0.0f; }
  /* When both minimums cannot fit, degrade proportionally instead of
  ** starving the second pane or oscillating at tiny sizes. */
  if (first + second > total && first + second > 0.0f) {
    float fixed = total * (first / (first + second));
    if (minimum_out) { *minimum_out = fixed; }
    if (maximum_out) { *maximum_out = fixed; }
    return fixed;
  }
  minimum = first > total ? total : first;
  maximum = total - second;
  if (maximum > total) { maximum = total; }
  if (maximum < minimum) { maximum = minimum; }
  if (!isfinite(value)) { value = minimum; }
  if (value < minimum) { value = minimum; }
  if (value > maximum) { value = maximum; }
  if (minimum_out) { *minimum_out = minimum; }
  if (maximum_out) { *maximum_out = maximum; }
  return value;
}

static ta_UiSplitterState *splitter_state(ta_Context *context, const void *key,
  ta_UiSplitterState *fallback)
{
  int index;
  for (index = 0; index < context->splitter_state_count; index++) {
    if (context->splitter_states[index].key == key) {
      return &context->splitter_states[index];
    }
  }
  if (context->splitter_state_count < TA_SPLITTER_STATE_CAPACITY) {
    ta_UiSplitterState *state =
      &context->splitter_states[context->splitter_state_count++];
    memset(state, 0, sizeof(*state));
    state->key = key;
    return state;
  }
  memset(fallback, 0, sizeof(*fallback));
  fallback->key = key;
  return fallback;
}

static float splitter_ease_out_cubic(float t) {
  float inverse;
  if (t <= 0.0f) { return 0.0f; }
  if (t >= 1.0f) { return 1.0f; }
  inverse = 1.0f - t;
  return 1.0f - inverse * inverse * inverse;
}

static float splitter_thickness(ta_Context *context, ta_UiSplitterState *state,
  float resting, float hovered, double duration)
{
  float target = state->hovering || state->dragging ? hovered : resting;
  float elapsed;
  float t;
  if (duration <= 0.0 || context->time <= 0.0 || context->reduced_motion ||
      state->width_to <= 0.0f) {
    state->width_from = target;
    state->width_to = target;
    state->width_start = context->time;
    state->width_duration = duration > 0.0 ? (float) duration : 0.0f;
    state->anim_start = context->time;
    state->anim_until = context->time;
    return target;
  }
  if (state->width_to != target) {
    float previous = state->width_from +
      (state->width_to - state->width_from) *
      splitter_ease_out_cubic((float) ((context->time - state->width_start) /
        duration));
    state->width_from = previous;
    state->width_to = target;
    state->width_start = context->time;
    state->width_duration = (float) duration;
    state->anim_start = context->time;
    state->anim_until = context->time + duration;
  }
  elapsed = (float) ((context->time - state->width_start) / duration);
  t = elapsed < 0.0f ? 0.0f : elapsed > 1.0f ? 1.0f : elapsed;
  t = splitter_ease_out_cubic(t);
  return state->width_from + (state->width_to - state->width_from) * t;
}

int ta_ui_splitter(ta_Context *context, const ta_Ui *ui, ta_Rect rect,
  const ta_UiSplitterConfig *config)
{
  const ta_UiTheme *theme;
  ta_UiSplitterState local_state;
  ta_UiSplitterState *state;
  const void *key;
  ta_Id id;
  float previous;
  float total;
  float minimum;
  float maximum;
  float step;
  float thickness;
  float resting;
  float hovered_thickness;
  float duration;
  double width_duration;
  int vertical;
  int disabled;
  int interactive;
  int no_tab_stop;
  int hovered;
  int focused;
  int changed = 0;
  int user_change = 0;
  char value_text[32];
  if (!context || !ui || !ui->theme || !config || !config->size ||
      rect.w <= 0 || rect.h <= 0) {
    return 0;
  }
  theme = ui->theme;
  vertical = config->orientation != TA_UI_SPLIT_HORIZONTAL;
  disabled = (config->flags & TA_UI_SPLITTER_DISABLED) != 0;
  no_tab_stop = (config->flags & TA_UI_SPLITTER_NO_TAB_STOP) != 0;
  interactive = !disabled;
  total = splitter_nonnegative(config->total_size);
  if (!isfinite(*config->size)) { *config->size = 0.0f; }
  previous = *config->size;
  *config->size = splitter_clamp(*config->size, total, config->minimum_first,
    config->minimum_second, &minimum, &maximum);
  if (*config->size != previous) { changed = 1; }
  step = isfinite(config->step) && config->step > 0.0f ? config->step : 8.0f;
  key = config->id ? (const void*) (size_t) config->id
    : (const void*) config->size;
  state = splitter_state(context, key, &local_state);
  id = config->id ? config->id
    : ta_get_id(context, &config->size, (int) sizeof(config->size));

  ta_update_control(context, id, rect,
    interactive ? (no_tab_stop ? 0 : TA_OPT_FOCUSABLE)
      : TA_OPT_NOINTERACT);
  hovered = interactive && context->hover == id;
  focused = interactive && context->focus == id;
  if (!(context->mouse_down & TA_MOUSE_LEFT)) {
    state->dragging = 0;
    if (context->ui_pointer_drag_owner == id) {
      context->ui_pointer_drag_owner = 0;
    }
  }
  if (!interactive) {
    state->dragging = 0;
    if (context->ui_pointer_drag_owner == id) {
      context->ui_pointer_drag_owner = 0;
    }
  }
  state->hovering = hovered || state->dragging;
  if (state->hovering || state->dragging) {
    ta_set_cursor(context, vertical ? TA_CURSOR_HORIZONTAL_RESIZE
      : TA_CURSOR_VERTICAL_RESIZE);
  }

  if (state->reset_active) {
    double elapsed = context->time - state->reset_start;
    float t;
    float value = 0.0f;
    if (state->reset_duration <= 0.0 || elapsed >= state->reset_duration ||
        context->reduced_motion) {
      *config->size = state->reset_to;
      state->reset_active = 0;
    } else {
      t = (float) (elapsed / state->reset_duration);
      if (t < 0.0f) { t = 0.0f; }
      if (t > 1.0f) { t = 1.0f; }
      t = splitter_ease_out_cubic(t);
      value = state->reset_from + (state->reset_to - state->reset_from) * t;
      *config->size = splitter_clamp(value, total, config->minimum_first,
        config->minimum_second, NULL, NULL);
    }
    if (*config->size != previous) {
      changed = 1;
      user_change = 1;
    }
  }

  if (interactive) {
    if (ta_accessibility_consume_press(context, id)) {
      ta_set_focus(context, id);
      focused = 1;
    }
    {
      char requested[TA_ACCESSIBILITY_VALUE_CAPACITY];
      if (ta_accessibility_consume_set_value(context, id, requested,
          (int) sizeof(requested))) {
        char *end = NULL;
        float parsed = (float) strtod(requested, &end);
        if (end != requested && isfinite(parsed)) {
          float next = splitter_clamp(parsed, total, config->minimum_first,
            config->minimum_second, NULL, NULL);
          if (next != *config->size) {
            *config->size = next;
            state->reset_active = 0;
            changed = 1;
            user_change = 1;
          }
        }
      }
    }
    {
      int increments = ta_accessibility_consume_increment(context, id);
      int decrements = ta_accessibility_consume_decrement(context, id);
      if (increments != 0 || decrements != 0) {
        float next = splitter_clamp(*config->size +
          (float) (increments - decrements) * step, total,
          config->minimum_first, config->minimum_second, NULL, NULL);
        if (next != *config->size) {
          *config->size = next;
          state->reset_active = 0;
          changed = 1;
          user_change = 1;
        }
      }
    }
    if ((context->mouse_pressed & TA_MOUSE_LEFT) && hovered) {
      ta_set_focus(context, id);
      focused = 1;
      if (context->mouse_click_count >= 2 && config->default_size > 0.0f) {
        float target = splitter_clamp(config->default_size, total,
          config->minimum_first, config->minimum_second, NULL, NULL);
        state->dragging = 0;
        if (context->ui_pointer_drag_owner == id) {
          context->ui_pointer_drag_owner = 0;
        }
        if (context->reduced_motion || context->time <= 0.0 ||
            theme->motion_control <= 0.0f) {
          state->reset_active = 0;
          if (target != *config->size) {
            *config->size = target;
            changed = 1;
            user_change = 1;
          }
        } else if (target != *config->size) {
          state->reset_active = 1;
          state->reset_from = *config->size;
          state->reset_to = target;
          state->reset_start = context->time;
          state->reset_duration = theme->motion_control;
          state->anim_start = context->time;
          state->anim_until = context->time + theme->motion_control;
        }
      } else {
        state->reset_active = 0;
        state->dragging = 1;
        state->start_pointer = vertical ? (int) context->mouse_pos.x
          : (int) context->mouse_pos.y;
        state->start_size = *config->size;
        context->ui_pointer_drag_owner = id;
      }
    }
    if (state->dragging && (context->mouse_down & TA_MOUSE_LEFT)) {
      float pointer = vertical ? context->mouse_pos.x : context->mouse_pos.y;
      float next = splitter_clamp(state->start_size +
        (pointer - (float) state->start_pointer), total,
        config->minimum_first, config->minimum_second, NULL, NULL);
      if (next != *config->size) {
        *config->size = next;
        changed = 1;
        user_change = 1;
      }
    }
    if (focused && context->key_pressed) {
      float next = *config->size;
      float keyboard_step = step;
      int decrease_key = vertical ? TA_KEY_LEFT : TA_KEY_UP;
      int increase_key = vertical ? TA_KEY_RIGHT : TA_KEY_DOWN;
      if ((context->key_pressed & TA_KEY_ESCAPE) && state->dragging) {
        float restored = splitter_clamp(state->start_size, total,
          config->minimum_first, config->minimum_second, NULL, NULL);
        state->dragging = 0;
        if (context->ui_pointer_drag_owner == id) {
          context->ui_pointer_drag_owner = 0;
        }
        if (restored != *config->size) {
          *config->size = restored;
          changed = 1;
          user_change = 1;
        }
      } else {
        if (context->key_down & TA_KEY_SHIFT) { keyboard_step *= 5.0f; }
        if (context->key_pressed & decrease_key) { next -= keyboard_step; }
        if (context->key_pressed & increase_key) { next += keyboard_step; }
        if (context->key_pressed & TA_KEY_HOME) { next = minimum; }
        if (context->key_pressed & TA_KEY_END) { next = maximum; }
        if ((context->key_pressed & (TA_KEY_RETURN | TA_KEY_SPACE)) &&
            config->default_size > 0.0f) {
          next = config->default_size;
        }
        next = splitter_clamp(next, total, config->minimum_first,
          config->minimum_second, NULL, NULL);
        if (next != *config->size) {
          *config->size = next;
          state->reset_active = 0;
          changed = 1;
          user_change = 1;
        }
      }
    }
  }
  if (!(context->mouse_down & TA_MOUSE_LEFT) &&
      context->ui_pointer_drag_owner == id) {
    context->ui_pointer_drag_owner = 0;
  }

  /* Resting line is 1px; hover/drag widens it to 3px with fast easing. */
  duration = theme->motion_fast;
  width_duration = duration > 0.0f ? (double) duration : 0.0;
  resting = 1.0f;
  hovered_thickness = 3.0f;
  thickness = splitter_thickness(context, state, resting, hovered_thickness,
    width_duration);
  if (thickness < 1.0f) { thickness = 1.0f; }
  {
    ta_Color line_color = state->hovering || state->dragging
      ? theme->focus_ring : theme->border;
    int pixel = (int) (thickness + 0.5f);
    ta_Rect visual;
    if (pixel < 1) { pixel = 1; }
    if (vertical) {
      visual = ta_rect(rect.x + (rect.w - pixel) / 2, rect.y, pixel, rect.h);
    } else {
      visual = ta_rect(rect.x, rect.y + (rect.h - pixel) / 2, rect.w, pixel);
    }
    if (visual.w > 0 && visual.h > 0) {
      ta_ui_round_rect(context, visual, (float) pixel * 0.5f, line_color);
    }
  }
  if (focused && context->focus_visible && theme->focus_width > 0) {
    ta_ui_focus_outline(context, rect, (float) theme->radius_xs,
      theme->focus_width, theme->focus_ring);
  }
  snprintf(value_text, sizeof(value_text), "%.0f", (double) *config->size);
  {
    const char *label = config->label ? config->label : "Resize panes";
    ta_AccessibilityNode *node = ta_accessibility_register(context, id,
      TA_ACCESSIBILITY_ROLE_SEPARATOR, rect, label, value_text);
    if (node) {
      node->is_focused = focused;
      node->is_disabled = !interactive;
      node->has_numeric_value = 1;
      node->numeric_value = *config->size;
      node->numeric_minimum = minimum;
      node->numeric_maximum = maximum;
      node->has_numeric_step = 1;
      node->numeric_step = step;
    }
  }
  return (changed ? TA_RES_CHANGE : 0) |
    (user_change ? TA_UI_SPLITTER_USER_CHANGE : 0);
}
