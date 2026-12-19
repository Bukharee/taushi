/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"

#include <stdio.h>

#define TA_TOAST_DEFAULT_DURATION 2.4
#define TA_TOAST_ENTER_SECONDS 0.18
#define TA_TOAST_EXIT_SECONDS 0.14
#define TA_TOAST_SLIDE 8.0f

static void toast_copy(char *destination, int capacity, const char *source) {
  size_t length = 0;
  if (!destination || capacity <= 0) { return; }
  if (!source) { destination[0] = '\0'; return; }
  while (length < (size_t) (capacity - 1) && source[length]) { length++; }
  if (source[length]) {
    while (length > 0 && ((unsigned char) source[length] & 0xc0u) == 0x80u) {
      length--;
    }
  }
  memcpy(destination, source, length);
  destination[length] = '\0';
}

static ta_Id toast_id_for_text(const char *text) {
  ta_Id hash = 2166136261u;
  const unsigned char *bytes = (const unsigned char*) text;
  while (*bytes) {
    hash = (hash ^ *bytes++) * 16777619u;
  }
  return hash ? hash : 1u;
}

static int toast_point_in_rect(ta_Rect rect, ta_Vec2 point) {
  return point.x >= rect.x && point.y >= rect.y &&
    point.x < rect.x + rect.w && point.y < rect.y + rect.h;
}

void ta_ui_toasts_init(ta_UiToasts *toasts) {
  if (toasts) { memset(toasts, 0, sizeof(*toasts)); }
}

int ta_ui_toast_push(ta_UiToasts *toasts, const ta_Context *context,
  ta_Id id, const char *text, const char *action_label, double duration,
  int politeness)
{
  int index;
  double now = context ? context->time : 0.0;
  ta_UiToastEntry *entry;
  if (!toasts || !text || !text[0]) { return 0; }
  if (politeness != TA_ACCESSIBILITY_LIVE_ASSERTIVE) {
    politeness = TA_ACCESSIBILITY_LIVE_POLITE;
  }
  if (!id) { id = toast_id_for_text(text); }
  if (duration <= 0.0) { duration = TA_TOAST_DEFAULT_DURATION; }
  for (index = 0; index < toasts->count; index++) {
    entry = &toasts->entries[index];
    if (entry->active && (entry->id == id ||
        strcmp(entry->text, text) == 0)) {
      entry->id = id;
      toast_copy(entry->text, (int) sizeof(entry->text), text);
      toast_copy(entry->action_label, (int) sizeof(entry->action_label),
        action_label);
      entry->politeness = politeness;
      entry->duration = duration;
      entry->start_time = now;
      entry->end_time = 0.0;
      entry->ending = 0;
      entry->announced = 0;
      return 1;
    }
  }
  if (toasts->count >= TA_UI_TOAST_CAPACITY) {
    int drop = 0;
    for (index = 1; index < toasts->count; index++) {
      if (toasts->entries[index].start_time <
          toasts->entries[drop].start_time) {
        drop = index;
      }
    }
    if (drop + 1 < toasts->count) {
      memmove(&toasts->entries[drop], &toasts->entries[drop + 1],
        (size_t) (toasts->count - drop - 1) * sizeof(toasts->entries[0]));
    }
    toasts->count--;
  }
  entry = &toasts->entries[toasts->count++];
  memset(entry, 0, sizeof(*entry));
  entry->id = id;
  toast_copy(entry->text, (int) sizeof(entry->text), text);
  toast_copy(entry->action_label, (int) sizeof(entry->action_label),
    action_label);
  entry->politeness = politeness;
  entry->duration = duration;
  entry->start_time = now;
  entry->active = 1;
  return 1;
}

int ta_ui_toasts_needs_frame(const ta_UiToasts *toasts) {
  return toasts && toasts->count > 0;
}

static int toast_pill_width(ta_Context *context, const ta_Ui *ui,
  const ta_UiToastEntry *entry, int max_width)
{
  const ta_UiTheme *theme = ui->theme;
  ta_Font font = ui->fonts.body ? ui->fonts.body : ui->fonts.label;
  int width = context->text_width(font, entry->text, -1) + theme->pad_x * 2;
  if (entry->action_label[0]) {
    int action_width = context->text_width(ui->fonts.label,
      entry->action_label, -1) + theme->pad_x + theme->gap;
    width += action_width;
  }
  if (width > max_width) { width = max_width; }
  if (width < 96) { width = 96; }
  return width;
}

static int toast_pill_height(ta_Context *context, const ta_Ui *ui) {
  const ta_UiTheme *theme = ui->theme;
  ta_Font font = ui->fonts.body ? ui->fonts.body : ui->fonts.label;
  int height = context->text_height(font) + theme->pad_y * 2 + 4;
  if (height < theme->control_md) { height = theme->control_md; }
  return height;
}

static float toast_ease_out(float t) {
  if (t < 0.0f) { t = 0.0f; }
  if (t > 1.0f) { t = 1.0f; }
  return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
}

void ta_ui_toasts_draw(ta_Context *context, const ta_Ui *ui,
  ta_UiToasts *toasts, ta_Rect bounds, ta_UiToastResult *result)
{
  const ta_UiTheme *theme;
  ta_Font body_font;
  ta_Font action_font;
  double now;
  double delta = 0.0;
  ta_Rect pills[TA_UI_TOAST_CAPACITY];
  int index;
  int hovered = 0;
  int needs_immediate = 0;
  double earliest_deadline = TA_NO_FRAME_DEADLINE;
  int height;
  ta_Rect root_rect;
  if (result) { result->activated_action = 0; }
  if (!context || !ui || !ui->theme || !toasts) { return; }
  if (toasts->count == 0) {
    toasts->has_last_time = 0;
    return;
  }
  theme = ui->theme;
  body_font = ui->fonts.body ? ui->fonts.body : ui->fonts.label;
  action_font = ui->fonts.label ? ui->fonts.label : body_font;
  now = context->time;
  if (toasts->has_last_time && now > toasts->last_time) {
    delta = now - toasts->last_time;
  } else if (toasts->has_last_time && now < toasts->last_time) {
    delta = 0.0;
  }

  height = toast_pill_height(context, ui);
  /* Compute provisional pill rects bottom-up, newest at the bottom. */
  {
    int bottom = bounds.y + bounds.h - theme->pad_y;
    int max_width = bounds.w - theme->pad_x * 2;
    if (max_width < 96) { max_width = 96; }
    for (index = toasts->count - 1; index >= 0; index--) {
      ta_UiToastEntry *entry = &toasts->entries[index];
      int width = toast_pill_width(context, ui, entry, max_width);
      pills[index] = ta_rect(bounds.x + (bounds.w - width) / 2,
        bottom - height, width, height);
      bottom -= height + theme->gap;
    }
  }
  for (index = 0; index < toasts->count; index++) {
    if (toast_point_in_rect(pills[index], context->mouse_pos) &&
        ta_mouse_over(context, pills[index])) {
      hovered = 1;
    }
  }
  /* Hover pauses expiry timers by shifting starts forward with elapsed time
  ** before the expiry check runs. */
  if (hovered && delta > 0.0) {
    for (index = 0; index < toasts->count; index++) {
      ta_UiToastEntry *entry = &toasts->entries[index];
      entry->start_time += delta;
      if (entry->ending) { entry->end_time += delta; }
    }
  }
  /* Move expired entries into the exit animation, drop finished exits and
  ** compact the list. */
  for (index = 0; index < toasts->count; index++) {
    ta_UiToastEntry *entry = &toasts->entries[index];
    if (!entry->ending && now > 0.0 &&
        now - entry->start_time >= entry->duration) {
      entry->ending = 1;
      entry->end_time = now;
    }
  }
  {
    int write = 0;
    for (index = 0; index < toasts->count; index++) {
      ta_UiToastEntry *entry = &toasts->entries[index];
      if (entry->ending && now > 0.0 &&
          now - entry->end_time >= TA_TOAST_EXIT_SECONDS) {
        continue;
      }
      if (write != index) { toasts->entries[write] = *entry; }
      write++;
    }
    toasts->count = write;
  }
  toasts->last_time = now;
  toasts->has_last_time = 1;
  if (toasts->count == 0) { return; }

  /* Report the earliest timed need for this queue to the context. Hovering
  ** pauses entry/exit/expiry timers, so no wake deadline is needed until the
  ** pointer moves away. */
  if (now > 0.0 && !hovered) {
    for (index = 0; index < toasts->count; index++) {
      const ta_UiToastEntry *entry = &toasts->entries[index];
      double expiry_time;
      if (entry->ending) {
        needs_immediate = 1;
        break;
      }
      if (now - entry->start_time < TA_TOAST_ENTER_SECONDS) {
        needs_immediate = 1;
        break;
      }
      expiry_time = entry->start_time + entry->duration;
      if (expiry_time > now) {
        if (earliest_deadline == TA_NO_FRAME_DEADLINE ||
            expiry_time < earliest_deadline) {
          earliest_deadline = expiry_time;
        }
      } else if (expiry_time <= now) {
        needs_immediate = 1;
        break;
      }
    }
  }
  if (needs_immediate) {
    ta_request_repaint(context);
  } else if (earliest_deadline != TA_NO_FRAME_DEADLINE) {
    ta_request_frame_at(context, earliest_deadline);
  }

  /* Recompute pill rects after compaction. */
  {
    int bottom = bounds.y + bounds.h - theme->pad_y;
    int max_width = bounds.w - theme->pad_x * 2;
    if (max_width < 96) { max_width = 96; }
    for (index = toasts->count - 1; index >= 0; index--) {
      ta_UiToastEntry *entry = &toasts->entries[index];
      int width = toast_pill_width(context, ui, entry, max_width);
      pills[index] = ta_rect(bounds.x + (bounds.w - width) / 2,
        bottom - height, width, height);
      bottom -= height + theme->gap;
    }
  }

  /* Root bounds cover every visible pill plus room for the slide/shadow. */
  root_rect = pills[0];
  for (index = 1; index < toasts->count; index++) {
    int x0 = ta_min(root_rect.x, pills[index].x);
    int y0 = ta_min(root_rect.y, pills[index].y);
    int x1 = ta_max(root_rect.x + root_rect.w, pills[index].x +
      pills[index].w);
    int y1 = ta_max(root_rect.y + root_rect.h, pills[index].y +
      pills[index].h);
    root_rect = ta_rect(x0, y0, x1 - x0, y1 - y0);
  }
  root_rect = tui_expand(root_rect, theme->shadow_size + 2);

  {
    int open;
    ta_push_id(context, &toasts, (int) sizeof(toasts));
    open = ta_begin_layer_at(context, "!toasts", root_rect);
    ta_pop_id(context);
    if (!open) { return; }
  }
  for (index = 0; index < toasts->count; index++) {
    ta_UiToastEntry *entry = &toasts->entries[index];
    ta_Rect pill = pills[index];
    float age = (float) (now - entry->start_time);
    float alpha = 1.0f;
    float offset_y = 0.0f;
    ta_Rect draw_rect;
    ta_Rect label_rect;
    int action_width = 0;
    if (now > 0.0 && age < TA_TOAST_ENTER_SECONDS) {
      float t = toast_ease_out(age / (float) TA_TOAST_ENTER_SECONDS);
      alpha *= t;
      offset_y += (1.0f - t) * TA_TOAST_SLIDE;
    }
    if (entry->ending && now > 0.0) {
      float t = now > 0.0
        ? (float) ((now - entry->end_time) / TA_TOAST_EXIT_SECONDS) : 1.0f;
      if (t < 0.0f) { t = 0.0f; }
      if (t > 1.0f) { t = 1.0f; }
      alpha *= 1.0f - t;
      offset_y += t * TA_TOAST_SLIDE;
    }
    if (alpha <= 0.001f) { continue; }
    draw_rect = ta_rect(pill.x, pill.y + (int) (offset_y + 0.5f),
      pill.w, pill.h);
    if (entry->action_label[0]) {
      action_width = context->text_width(action_font, entry->action_label,
        -1) + theme->pad_x * 2;
      if (action_width > draw_rect.w / 2) {
        action_width = draw_rect.w / 2;
      }
    }
    label_rect = ta_rect(draw_rect.x + theme->pad_x, draw_rect.y,
      draw_rect.w - theme->pad_x * 2 - action_width, draw_rect.h);
    if (alpha < 0.999f) { ta_begin_alpha(context, alpha); }
    ta_ui_shadow(context, ui, draw_rect, (float) theme->radius_md);
    ta_ui_frame(context, ui, draw_rect, theme->surface_raised,
      theme->border_strong, (float) theme->radius_md, theme->border_width);
    ta_ui_label(context, ui, body_font, label_rect, entry->text, theme->text,
      TA_UI_TEXT_LEFT);
    if (entry->action_label[0]) {
      ta_Rect action_rect = ta_rect(
        draw_rect.x + draw_rect.w - theme->pad_x / 2 - action_width +
          theme->pad_x / 2,
        draw_rect.y + (draw_rect.h - theme->control_sm) / 2,
        action_width, theme->control_sm);
      ta_Id action_id;
      ta_UiButtonDesc desc;
      ta_push_id(context, &entry->id, (int) sizeof(entry->id));
      action_id = ta_get_id(context, "!toast-action", 13);
      ta_pop_id(context);
      memset(&desc, 0, sizeof(desc));
      desc.label = entry->action_label;
      desc.variant = TA_UI_BUTTON_GHOST;
      desc.size = TA_UI_CONTROL_SM;
      desc.id = action_id;
      if (ta_ui_button(context, ui, action_rect, &desc) & TA_RES_ACTIVE) {
        if (result) { result->activated_action = entry->id; }
        entry->ending = 1;
        entry->end_time = now;
        ta_request_repaint(context);
      }
    }
    if (alpha < 0.999f) { ta_end_alpha(context); }
    {
      ta_Id node_id;
      ta_AccessibilityNode *node;
      ta_push_id(context, &entry->id, (int) sizeof(entry->id));
      node_id = ta_get_id(context, "!toast", 6);
      ta_pop_id(context);
      node = ta_accessibility_register(context, node_id,
        entry->politeness == TA_ACCESSIBILITY_LIVE_ASSERTIVE
          ? TA_ACCESSIBILITY_ROLE_ALERT : TA_ACCESSIBILITY_ROLE_STATUS,
        draw_rect, entry->text, NULL);
      if (node) { node->live = entry->politeness; }
    }
    if (!entry->announced) {
      entry->announced = 1;
      ta_accessibility_announce(context, entry->text, entry->politeness);
    }
  }
  ta_end_window(context);
}
