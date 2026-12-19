/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"

#include <stdio.h>
#include <stdlib.h>

static float scrollbar_clamp(float value, float low, float high) {
  if (value < low) { return low; }
  if (value > high) { return high; }
  return value;
}

static void scrollbar_thumb_rect(const ta_UiScrollbarConfig *config,
  ta_Rect track, float scroll, float *max_scroll_out, ta_Rect *out_thumb)
{
  float view = config->view_size > 0.0f && isfinite(config->view_size)
    ? config->view_size : 1.0f;
  float content = config->content_size > 0.0f && isfinite(config->content_size)
    ? config->content_size : view;
  float max_scroll = content > view ? content - view : 0.0f;
  float track_length = config->orientation == TA_UI_SCROLL_HORIZONTAL
    ? (float) track.w : (float) track.h;
  float ratio = content > 0.0f ? view / content : 1.0f;
  float thumb_length;
  float min_thumb = config->min_thumb > 0 && isfinite((float) config->min_thumb)
    ? (float) config->min_thumb : 24.0f;
  float travel;
  float position;
  if (!isfinite(track_length) || track_length < 0.0f) { track_length = 0.0f; }
  if (!isfinite(scroll)) { scroll = 0.0f; }
  if (max_scroll_out) { *max_scroll_out = max_scroll; }
  if (ratio < 0.0f) { ratio = 0.0f; }
  if (ratio > 1.0f) { ratio = 1.0f; }
  thumb_length = ratio * track_length;
  if (thumb_length < min_thumb) { thumb_length = min_thumb; }
  if (thumb_length > track_length) { thumb_length = track_length; }
  travel = track_length - thumb_length;
  scroll = scrollbar_clamp(scroll, 0.0f, max_scroll);
  position = max_scroll > 0.0f && travel > 0.0f
    ? (scroll / max_scroll) * travel : 0.0f;
  if (!isfinite(position)) { position = 0.0f; }
  if (out_thumb) {
    if (config->orientation == TA_UI_SCROLL_HORIZONTAL) {
      *out_thumb = ta_rect(track.x + (int) (position + 0.5f), track.y,
        (int) (thumb_length + 0.5f), track.h);
    } else {
      *out_thumb = ta_rect(track.x, track.y + (int) (position + 0.5f),
        track.w, (int) (thumb_length + 0.5f));
    }
  }
}

static float scrollbar_finite_size(float value, float fallback) {
  return value > 0.0f && isfinite(value) ? value : fallback;
}

int ta_ui_scrollbar_geometry(const ta_UiScrollbarConfig *config, ta_Rect track,
  ta_Rect *out_thumb, float *max_scroll)
{
  float maximum;
  if (!config || !config->scroll) { return 0; }
  scrollbar_thumb_rect(config, track, *config->scroll, &maximum, out_thumb);
  if (max_scroll) { *max_scroll = maximum; }
  return maximum > 0.0f;
}

static ta_UiScrollbarState *scrollbar_state(ta_Context *context,
  const void *key, ta_UiScrollbarState *fallback)
{
  int index;
  for (index = 0; index < context->scrollbar_state_count; index++) {
    if (context->scrollbar_states[index].key == key) {
      return &context->scrollbar_states[index];
    }
  }
  if (context->scrollbar_state_count < TA_SCROLLBAR_STATE_CAPACITY) {
    ta_UiScrollbarState *state =
      &context->scrollbar_states[context->scrollbar_state_count++];
    memset(state, 0, sizeof(*state));
    state->key = key;
    return state;
  }
  memset(fallback, 0, sizeof(*fallback));
  fallback->key = key;
  return fallback;
}

static float scrollbar_width(const ta_Context *context,
  ta_UiScrollbarState *state, float resting, float hovered)
{
  float target = state->hovering || state->dragging ? hovered : resting;
  float current;
  float t;
  if (state->width_to <= 0.0f || context->time <= 0.0 ||
      context->reduced_motion || TA_SCROLLBAR_WIDEN_SECONDS <= 0.0) {
    state->width_from = target;
    state->width_to = target;
    state->width_start = context->time;
    return target;
  }
  if (state->width_to != target) {
    state->width_from = state->width_from +
      (state->width_to - state->width_from) *
      scrollbar_clamp((float) ((context->time - state->width_start) /
        TA_SCROLLBAR_WIDEN_SECONDS), 0.0f, 1.0f);
    state->width_to = target;
    state->width_start = context->time;
  }
  if (state->width_start <= 0.0 && context->time > 0.0) {
    state->width_start = context->time;
  }
  t = (float) ((context->time - state->width_start) /
    TA_SCROLLBAR_WIDEN_SECONDS);
  if (t < 0.0f) { t = 0.0f; }
  if (t > 1.0f) { t = 1.0f; }
  t = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
  current = state->width_from + (state->width_to - state->width_from) * t;
  return current;
}

int ta_ui_scrollbar(ta_Context *context, const ta_Ui *ui, ta_Rect track,
  const ta_UiScrollbarConfig *config)
{
  const ta_UiTheme *theme;
  ta_UiScrollbarState local_state;
  ta_UiScrollbarState *state;
  const void *key;
  ta_Color thumb_color;
  ta_Rect thumb;
  float view;
  float content;
  float max_scroll;
  float old_scroll;
  float pointer_along;
  float thumb_start;
  float thumb_length;
  float track_length;
  float travel;
  float width;
  float resting;
  float hovered_width;
  float visibility = 1.0f;
  int disabled;
  int interactive;
  int scrollable;
  int hovered;
  int focused;
  int was_hovering_or_dragging;
  int changed = 0;
  ta_Id id;
  char value_text[32];
  if (!context || !ui || !ui->theme || !config || !config->scroll ||
      track.w <= 0 || track.h <= 0) {
    return 0;
  }
  theme = ui->theme;
  view = scrollbar_finite_size(config->view_size, 1.0f);
  content = scrollbar_finite_size(config->content_size, view);
  if (content < view) { content = view; }
  max_scroll = content > view ? content - view : 0.0f;
  scrollable = max_scroll > 0.0f;
  disabled = (config->flags & TA_UI_SCROLLBAR_DISABLED) != 0;
  interactive = !disabled && scrollable;
  key = config->id ? (const void*) (size_t) config->id
    : (const void*) config->scroll;
  if (config->id) {
    id = config->id;
  } else {
    id = ta_get_id(context, &config->scroll, (int) sizeof(config->scroll));
  }
  state = scrollbar_state(context, key, &local_state);
  was_hovering_or_dragging = state->hovering || state->dragging;
  state->overlay = (config->flags & TA_UI_SCROLLBAR_OVERLAY) != 0;
  if (!isfinite(*config->scroll)) { *config->scroll = 0.0f; }
  old_scroll = *config->scroll;
  *config->scroll = scrollbar_clamp(*config->scroll, 0.0f, max_scroll);
  if (*config->scroll != old_scroll) { changed = 1; }
  if (!state->has_last_scroll) {
    state->last_scroll = *config->scroll;
    state->has_last_scroll = 1;
    state->last_use_time = context->time;
  } else if (state->last_scroll != *config->scroll) {
    state->last_scroll = *config->scroll;
    state->last_use_time = context->time;
  }

  /* When everything fits there is no scrollbar at all: no full-length thumb,
  ** no hit target and no accessibility node. Clamp any stale offset back to
  ** zero and drop a drag that outlived the content. */
  if (!scrollable) {
    if (state->dragging) { state->dragging = 0; }
    state->hovering = 0;
    state->last_scroll = 0.0f;
    state->last_use_time = 0.0;
    state->width_from = 0.0f;
    state->width_to = 0.0f;
    state->width_start = 0.0;
    if (context->hover == id) { context->hover = 0; }
    if (context->focus == id) {
      context->focus = 0;
      context->focus_visible = 0;
      context->updated_focus = 0;
    }
    return changed ? TA_RES_CHANGE : 0;
  }

  ta_update_control(context, id, track,
    interactive ? TA_OPT_FOCUSABLE : TA_OPT_NOINTERACT);
  hovered = interactive && context->hover == id;
  focused = interactive && context->focus == id;
  if (!(context->mouse_down & TA_MOUSE_LEFT)) { state->dragging = 0; }
  state->hovering = hovered || state->dragging;
  if (was_hovering_or_dragging || state->hovering || state->dragging) {
    state->last_use_time = context->time;
  }

  thumb_length = 0.0f;
  thumb_start = 0.0f;
  travel = 0.0f;
  track_length = config->orientation == TA_UI_SCROLL_HORIZONTAL
    ? (float) track.w : (float) track.h;
  scrollbar_thumb_rect(config, track, *config->scroll, &max_scroll, &thumb);
  thumb_start = config->orientation == TA_UI_SCROLL_HORIZONTAL
    ? (float) thumb.x : (float) thumb.y;
  thumb_length = config->orientation == TA_UI_SCROLL_HORIZONTAL
    ? (float) thumb.w : (float) thumb.h;
  travel = track_length - thumb_length;
  pointer_along = config->orientation == TA_UI_SCROLL_HORIZONTAL
    ? (float) context->mouse_pos.x : (float) context->mouse_pos.y;
  if (state->dragging) {
    ta_set_cursor(context, TA_CURSOR_GRABBING);
  } else if (hovered && pointer_along >= thumb_start &&
      pointer_along < thumb_start + thumb_length) {
    ta_set_cursor(context, TA_CURSOR_GRAB);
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
          float next = scrollbar_clamp(parsed, 0.0f, max_scroll);
          if (next != *config->scroll) {
            *config->scroll = next;
            changed = 1;
            state->last_use_time = context->time;
          }
        }
      }
    }
    {
      int increments = ta_accessibility_consume_increment(context, id);
      int decrements = ta_accessibility_consume_decrement(context, id);
      if (increments != 0 || decrements != 0) {
        float step = view / 10.0f;
        float next;
        if (step < 1.0f) { step = 1.0f; }
        next = scrollbar_clamp(*config->scroll +
          (float) (increments - decrements) * step, 0.0f, max_scroll);
        if (next != *config->scroll) {
          *config->scroll = next;
          changed = 1;
          state->last_use_time = context->time;
        }
      }
    }
    /* A wheel over the bar scrolls the viewport it belongs to, as a native
    ** scrollbar does; consume that axis so the parent does not apply it twice. */
    if (hovered &&
        (context->scroll_delta.x != 0.0f || context->scroll_delta.y != 0.0f)) {
      float wheel = config->orientation == TA_UI_SCROLL_HORIZONTAL
        ? context->scroll_delta.x : context->scroll_delta.y;
      if (wheel != 0.0f) {
        float next = scrollbar_clamp(*config->scroll + wheel, 0.0f, max_scroll);
        if (config->orientation == TA_UI_SCROLL_HORIZONTAL) {
          context->scroll_delta.x = 0.0f;
        } else {
          context->scroll_delta.y = 0.0f;
        }
        if (next != *config->scroll) {
          *config->scroll = next;
          changed = 1;
          state->last_use_time = context->time;
        }
      }
    }
    if ((context->mouse_pressed & TA_MOUSE_LEFT) && hovered) {
      if (pointer_along >= thumb_start &&
          pointer_along < thumb_start + thumb_length) {
        state->dragging = 1;
        state->grab_offset = pointer_along - thumb_start;
      } else if (config->flags & TA_UI_SCROLLBAR_JUMP_ON_TRACK) {
        state->dragging = 1;
        state->grab_offset = thumb_length * 0.5f;
      } else {
        float next;
        if (pointer_along < thumb_start) {
          next = *config->scroll - view;
        } else {
          next = *config->scroll + view;
        }
        next = scrollbar_clamp(next, 0.0f, max_scroll);
        if (next != *config->scroll) {
          *config->scroll = next;
          changed = 1;
        }
      }
      state->last_use_time = context->time;
    }
    if (state->dragging && (context->mouse_down & TA_MOUSE_LEFT)) {
      float position = pointer_along - state->grab_offset;
      float next;
      position = scrollbar_clamp(position, 0.0f, travel);
      next = travel > 0.0f && max_scroll > 0.0f
        ? (position / travel) * max_scroll : 0.0f;
      if (next != *config->scroll) {
        *config->scroll = next;
        changed = 1;
        state->last_use_time = context->time;
      }
    }
    if (focused) {
      float next = *config->scroll;
      float step = view * 0.1f;
      if (step < 8.0f) { step = 8.0f; }
      if (context->key_pressed & (TA_KEY_LEFT | TA_KEY_UP)) {
        next -= step;
      }
      if (context->key_pressed & (TA_KEY_RIGHT | TA_KEY_DOWN)) {
        next += step;
      }
      if (context->key_pressed & TA_KEY_PAGE_UP) { next -= view; }
      if (context->key_pressed & TA_KEY_PAGE_DOWN) { next += view; }
      if (context->key_pressed & TA_KEY_HOME) { next = 0.0f; }
      if (context->key_pressed & TA_KEY_END) { next = max_scroll; }
      next = scrollbar_clamp(next, 0.0f, max_scroll);
      if (next != *config->scroll) {
        *config->scroll = next;
        changed = 1;
        state->last_use_time = context->time;
      }
    }
  }
  if (*config->scroll != state->last_scroll) {
    state->last_scroll = *config->scroll;
  }

  /* Visibility for overlay style scrollbars. */
  if (state->overlay) {
    double elapsed;
    if (state->hovering || state->dragging || context->time <= 0.0) {
      visibility = 1.0f;
    } else {
      elapsed = context->time - state->last_use_time;
      if (elapsed <= TA_SCROLLBAR_HOLD_SECONDS) {
        visibility = 1.0f;
      } else if (elapsed >= TA_SCROLLBAR_HOLD_SECONDS +
          TA_SCROLLBAR_FADE_SECONDS) {
        visibility = 0.0f;
      } else {
        visibility = (float) (1.0 -
          (elapsed - TA_SCROLLBAR_HOLD_SECONDS) /
          TA_SCROLLBAR_FADE_SECONDS);
      }
    }
  }
  if (visibility <= 0.0f && !state->hovering && !state->dragging) {
    /* Keep accessibility registration only while visible or focused. */
    if (!focused) { return changed ? TA_RES_CHANGE : 0; }
  }

  scrollbar_thumb_rect(config, track, *config->scroll, &max_scroll, &thumb);
  resting = config->thumb_size > 0 ? (float) config->thumb_size : 6.0f;
  hovered_width = config->hover_size > 0 ? (float) config->hover_size : 10.0f;
  if (resting > track.w && config->orientation == TA_UI_SCROLL_VERTICAL) {
    resting = (float) track.w;
  }
  if (resting > track.h && config->orientation == TA_UI_SCROLL_HORIZONTAL) {
    resting = (float) track.h;
  }
  if (hovered_width > track.w &&
      config->orientation == TA_UI_SCROLL_VERTICAL) {
    hovered_width = (float) track.w;
  }
  if (hovered_width > track.h &&
      config->orientation == TA_UI_SCROLL_HORIZONTAL) {
    hovered_width = (float) track.h;
  }
  if (hovered_width < resting) { hovered_width = resting; }
  width = scrollbar_width(context, state, resting, hovered_width);
  thumb_color = disabled ? theme->text_disabled :
    state->hovering || state->dragging ? theme->text_muted :
    theme->text_faint;
  thumb_color.a = (unsigned char) ((float) thumb_color.a * visibility);
  if (visibility > 0.0f) {
    ta_Rect visual = thumb;
    if (config->orientation == TA_UI_SCROLL_HORIZONTAL) {
      int w = (int) (width + 0.5f);
      if (w < 2) { w = 2; }
      visual.y = track.y + (track.h - w) / 2;
      visual.h = w;
    } else {
      int w = (int) (width + 0.5f);
      if (w < 2) { w = 2; }
      visual.x = track.x + (track.w - w) / 2;
      visual.w = w;
    }
    if (visual.w > 0 && visual.h > 0) {
      ta_ui_round_rect(context, visual,
        (float) (visual.w < visual.h ? visual.w : visual.h) * 0.5f,
        thumb_color);
    }
  }
  if (focused && context->focus_visible && theme->focus_width > 0) {
    ta_ui_focus_outline(context, track, (float) theme->radius_xs,
      theme->focus_width, theme->focus_ring);
  }
  snprintf(value_text, sizeof(value_text), "%.0f", (double) *config->scroll);
  {
    const char *label = config->label ? config->label :
      config->orientation == TA_UI_SCROLL_HORIZONTAL
        ? "Horizontal scroll" : "Vertical scroll";
    float step = view / 10.0f;
    ta_AccessibilityNode *node;
    if (step < 1.0f) { step = 1.0f; }
    node = ta_accessibility_register(context, id, TA_ACCESSIBILITY_ROLE_SLIDER,
      track, label, value_text);
    if (node) {
      node->is_focused = focused;
      node->is_disabled = !interactive;
      node->has_numeric_value = 1;
      node->numeric_value = *config->scroll;
      node->numeric_minimum = 0.0;
      node->numeric_maximum = max_scroll;
      node->has_numeric_step = 1;
      node->numeric_step = step;
    }
  }
  return changed ? TA_RES_CHANGE : 0;
}
