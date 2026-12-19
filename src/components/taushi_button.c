/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"

static ta_Color button_selected_fill(const ta_UiTheme *theme,
  const ta_UiButtonDesc *desc)
{
  if (desc->selected_fill.a > 0) { return desc->selected_fill; }
  if (desc->variant == TA_UI_BUTTON_TOGGLE ||
      desc->variant == TA_UI_BUTTON_SECONDARY) {
    return theme->surface_raised;
  }
  if (desc->variant == TA_UI_BUTTON_GHOST) {
    return theme->background;
  }
  return theme->tab_active;
}

int ta_ui_button(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const ta_UiButtonDesc *desc)
{
  const ta_UiTheme *t;
  ta_Id id;
  int hover, focus, pressed, disabled, selected, checked;
  int activate_requested;
  int result = 0;
  int draw_shadow;
  ta_Color fill, border, text, icon_color;
  ta_Rect content;
  ta_Font font;
  int icon_size;
  int text_w = 0;
  int total;
  int x;
  int label_len = 0;
  const char *node_label;
  if (!ctx || !ui || !ui->theme || !desc) { return 0; }
  t = ui->theme;
  id = tui_button_id(ctx, desc);
  disabled = (desc->flags & TA_UI_DISABLED) != 0;
  selected = (desc->flags & TA_UI_SELECTED) != 0;
  checked = (desc->flags & (TA_UI_SELECTED | TA_UI_CHECKED)) != 0;
  ta_update_control(ctx, id, rect,
    disabled ? TA_OPT_NOINTERACT : TA_OPT_FOCUSABLE);
  if (disabled && ctx->focus == id) { ta_set_focus(ctx, 0); }
  hover = !disabled && ctx->hover == id;
  focus = !disabled && ctx->focus == id;
  activate_requested = !disabled &&
    ta_accessibility_consume_press(ctx, id);
  pressed = !disabled && (ta_control_pressed(ctx, id, rect) ||
    (focus && (ctx->key_down & TA_KEY_SPACE) != 0));
  if (hover || pressed) { ta_set_cursor(ctx, TA_CURSOR_HAND); }
  fill = t->surface_raised;
  border = tui_with_alpha(t->border, 0);
  text = t->text;
  draw_shadow = 1;
  switch (desc->variant) {
    case TA_UI_BUTTON_DEFAULT:
      fill = t->primary;
      text = t->primary_text;
      if (selected) { fill = button_selected_fill(t, desc); text = t->text; }
      if (pressed) { fill = tui_scale_rgb(fill, 0.90f); }
      else if (hover) { fill = tui_with_alpha(fill, 235); }
      break;
    case TA_UI_BUTTON_SECONDARY:
      fill = selected ? button_selected_fill(t, desc) : t->surface_raised;
      text = t->text;
      if (pressed) { fill = tui_scale_rgb(fill, 0.90f); }
      else if (hover) { fill = tui_scale_rgb(fill, 1.10f); }
      break;
    case TA_UI_BUTTON_OUTLINE:
      draw_shadow = 0;
      fill = selected ? button_selected_fill(t, desc) :
        pressed ? t->surface_pressed : hover ? t->surface_hover
        : tui_with_alpha(t->surface, 0);
      border = t->border_strong;
      text = t->text;
      break;
    case TA_UI_BUTTON_GHOST:
      draw_shadow = 0;
      fill = selected ? button_selected_fill(t, desc) :
        pressed ? t->surface_pressed : hover ? t->surface_hover
        : tui_with_alpha(t->surface, 0);
      text = selected || hover || pressed ? t->text : t->text_muted;
      break;
    case TA_UI_BUTTON_TOGGLE:
      draw_shadow = 0;
      fill = selected ? button_selected_fill(t, desc) :
        pressed ? t->surface_pressed : hover ? t->input_hover : t->input;
      text = selected || hover || pressed ? t->text : t->text_muted;
      break;
    case TA_UI_BUTTON_DANGER:
      fill = t->danger;
      text = t->danger_text;
      if (selected) { fill = button_selected_fill(t, desc); text = t->text; }
      if (pressed) { fill = tui_scale_rgb(fill, 0.90f); }
      else if (hover) { fill = tui_scale_rgb(fill, 1.06f); }
      break;
    case TA_UI_BUTTON_BRAND:
      fill = t->brand;
      text = t->brand_text;
      if (selected) { fill = button_selected_fill(t, desc); text = t->text; }
      if (pressed) { fill = tui_scale_rgb(fill, 0.90f); }
      else if (hover) { fill = tui_scale_rgb(fill, 1.08f); }
      break;
    case TA_UI_BUTTON_BRAND_SOFT:
      draw_shadow = 0;
      fill = selected ? button_selected_fill(t, desc) :
        tui_with_alpha(t->brand, pressed ? 64 : hover ? 48 : 28);
      border = tui_with_alpha(t->brand, 130);
      text = t->text;
      break;
    default:
      break;
  }
  if (disabled) {
    if (desc->variant == TA_UI_BUTTON_GHOST ||
        desc->variant == TA_UI_BUTTON_TOGGLE ||
        desc->variant == TA_UI_BUTTON_OUTLINE) {
      fill = tui_with_alpha(t->surface, 0);
    } else {
      fill = tui_with_alpha(t->surface_raised, 70);
    }
    border = tui_with_alpha(t->border, 0);
    text = t->text_disabled;
  }
  if (desc->flags & TA_UI_PLAIN) {
    border = tui_with_alpha(border, 0);
    draw_shadow = 0;
  }
  icon_color = (!disabled && desc->icon_tint.a > 0) ? desc->icon_tint : text;
  if (!disabled && focus && ctx->focus_visible && t->focus_width > 0) {
    ta_ui_focus_outline(ctx, rect, (float) t->radius_md, t->focus_width,
      t->focus_ring);
  }
  if (!disabled && draw_shadow && t->shadow_size > 0) {
    ta_ui_shadow(ctx, ui, rect, (float) t->radius_md);
  }
  ta_ui_frame(ctx, ui, rect, fill, border, (float) t->radius_md,
    (border.a > 0) ? t->border_width : 0);

  font = tui_font_for_size(ui, desc->size);
  if (desc->label) { label_len = (int) strlen(desc->label); }
  if (label_len > 0) { text_w = ctx->text_width(font, desc->label, label_len); }
  icon_size = desc->icon_size > 0 ? desc->icon_size : t->icon_size;
  if (desc->icon_size <= 0 && desc->size == TA_UI_CONTROL_LG) {
    icon_size = 16;
  }
  if (desc->icon_size <= 0 && rect.h - 8 < icon_size) {
    icon_size = rect.h - 8;
  }
  if (icon_size < 6) { icon_size = 6; }
  total = text_w;
  if (desc->icon) {
    total += icon_size;
    if (text_w > 0) { total += (int) (t->gap * 0.75f); }
  }
  content = tui_inset(rect, (int) (t->pad_x * 0.75f));
  if (desc->flags & TA_UI_ALIGN_LEFT) {
    x = content.x;
  } else {
    x = content.x + (content.w - total) / 2;
  }
  ta_push_clip_rect(ctx, rect);
  if (desc->icon) {
    ta_Rect ir = ta_rect(x, rect.y + (rect.h - icon_size) / 2,
      icon_size, icon_size);
    ta_ui_icon(ctx, ui, desc->icon, ir, icon_color);
    x += icon_size + (int) (t->gap * 0.75f);
  }
  if (label_len > 0) {
    ta_Rect tr = ta_rect(x, content.y, text_w + 2, content.h);
    ta_ui_label(ctx, ui, font, tr, desc->label, text, TA_UI_TEXT_LEFT);
  }
  ta_pop_clip_rect(ctx);
  if (!disabled &&
      (activate_requested ||
       ta_control_released(ctx, id, rect) ||
       (focus && ((ctx->key_released & TA_KEY_SPACE) ||
         (ctx->key_pressed & TA_KEY_RETURN))))) {
    result |= TA_RES_ACTIVE;
  }
  node_label = desc->accessible_label && desc->accessible_label[0]
    ? desc->accessible_label : desc->label;
  {
    ta_AccessibilityNode *node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_BUTTON, rect, node_label, NULL);
    if (node) {
      node->is_focused = focus;
      node->is_disabled = disabled;
      node->is_checked = checked;
      node->is_selected = selected;
    }
  }
  return result;
}

int ta_ui_icon_button(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  int icon, int variant, int flags, ta_Id id)
{
  return ta_ui_icon_button_ex(ctx, ui, rect, icon, variant, flags, id, NULL);
}

int ta_ui_icon_button_ex(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  int icon, int variant, int flags, ta_Id id,
  const char *accessible_label)
{
  ta_UiButtonDesc desc;
  memset(&desc, 0, sizeof(desc));
  desc.icon = icon;
  desc.variant = (uint16_t) variant;
  desc.size = TA_UI_CONTROL_ICON;
  desc.flags = (uint16_t) flags;
  desc.id = id;
  desc.accessible_label = accessible_label;
  return ta_ui_button(ctx, ui, rect, &desc);
}

int ta_ui_interactive(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  ta_Id id, const char *label, const char *value, int selected, int flags,
  float focus_radius, ta_UiInteractiveDrawFn draw, void *user)
{
  const ta_UiTheme *t;
  int disabled;
  int hovered;
  int focused;
  int pressed;
  int state = 0;
  int activated = 0;
  if (!ctx || !ui || !ui->theme || !id) { return 0; }
  t = ui->theme;
  disabled = (flags & TA_UI_DISABLED) != 0;
  ta_update_control(ctx, id, rect,
    disabled ? TA_OPT_NOINTERACT : TA_OPT_FOCUSABLE);
  if (disabled && ctx->focus == id) { ta_set_focus(ctx, 0); }
  hovered = !disabled && ctx->hover == id;
  focused = !disabled && ctx->focus == id;
  pressed = !disabled && (ta_control_pressed(ctx, id, rect) ||
    (focused && (ctx->key_down & TA_KEY_SPACE) != 0));
  if (hovered || pressed) { ta_set_cursor(ctx, TA_CURSOR_HAND); }
  if (hovered) { state |= TA_UI_STATE_HOVERED; }
  if (selected) { state |= TA_UI_STATE_SELECTED; }
  if (focused) { state |= TA_UI_STATE_FOCUSED; }
  if (pressed) { state |= TA_UI_STATE_PRESSED; }
  if (disabled) { state |= TA_UI_STATE_DISABLED; }
  if (draw) { draw(user, ctx, ui, rect, state); }
  if (focused && ctx->focus_visible && t->focus_width > 0) {
    ta_ui_focus_outline(ctx, rect,
      focus_radius > 0.0f ? focus_radius : (float) t->radius_md,
      t->focus_width, t->focus_ring);
  }
  if (!disabled &&
      (ta_accessibility_consume_press(ctx, id) ||
       ta_control_released(ctx, id, rect) ||
       (focused && ((ctx->key_released & TA_KEY_SPACE) ||
         (ctx->key_pressed & TA_KEY_RETURN))))) {
    activated = 1;
  }
  {
    ta_AccessibilityNode *node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_BUTTON, rect, label, value);
    if (node) {
      node->is_focused = focused;
      node->is_disabled = disabled;
      node->is_selected = selected;
      node->is_checked = selected || (flags & TA_UI_CHECKED) != 0;
    }
  }
  return activated ? TA_RES_ACTIVE : 0;
}

static ta_ToggleMotionState *toggle_motion_get(ta_Context *ctx,
  const void *key)
{
  int index;
  for (index = 0; index < ctx->toggle_motion_count; index++) {
    if (ctx->toggle_motions[index].key == key) {
      return &ctx->toggle_motions[index];
    }
  }
  if (ctx->toggle_motion_count < TA_TOGGLE_MOTION_CAPACITY) {
    ta_ToggleMotionState *state =
      &ctx->toggle_motions[ctx->toggle_motion_count++];
    memset(state, 0, sizeof(*state));
    state->key = key;
    return state;
  }
  return NULL;
}

static ta_Rect toggle_motion_rect(ta_Context *ctx, const void *key,
  const ta_Rect *targets, int count, int selected, double duration)
{
  ta_ToggleMotionState *state;
  ta_Rect target;
  float t;
  double elapsed;
  if (!targets || count <= 0 || selected < 0 || selected >= count) {
    return ta_rect(0, 0, 0, 0);
  }
  target = targets[selected];
  state = toggle_motion_get(ctx, key);
  if (!state) { return target; }
  if (state->count != count || state->duration <= 0.0 ||
      ctx->time <= 0.0 || ctx->reduced_motion) {
    state->count = count;
    state->to_index = selected;
    state->from_rect = target;
    state->current_rect = target;
    state->duration = duration;
    state->start_time = ctx->time - state->duration;
    return target;
  }
  state->duration = duration;
  if (state->to_index != selected) {
    state->from_rect = state->current_rect;
    state->to_index = selected;
    state->start_time = ctx->time;
  }
  elapsed = ctx->time - state->start_time;
  t = (float) (elapsed / state->duration);
  if (t < 0.0f) { t = 0.0f; }
  if (t > 1.0f) { t = 1.0f; }
  t = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
  state->current_rect = ta_rect(
    state->from_rect.x + (int) ((target.x - state->from_rect.x) * t),
    state->from_rect.y + (int) ((target.y - state->from_rect.y) * t),
    state->from_rect.w + (int) ((target.w - state->from_rect.w) * t),
    state->from_rect.h + (int) ((target.h - state->from_rect.h) * t));
  if (t >= 1.0f) { state->current_rect = target; }
  return state->current_rect;
}

static int toggle_segment_disabled(const ta_UiToggleGroupConfig *config,
  int index)
{
  if (!config) { return 0; }
  if (config->flags & TA_UI_DISABLED) { return 1; }
  if (index >= 0 && index < 32) {
    return (config->disabled_segments & (1u << index)) != 0;
  }
  return 0;
}

static int toggle_next_enabled(const ta_UiToggleGroupConfig *config,
  int count, int start, int direction)
{
  int step;
  for (step = 1; step <= count; step++) {
    int candidate = ((start + direction * step) % count + count) % count;
    if (!toggle_segment_disabled(config, candidate)) { return candidate; }
  }
  return -1;
}

static int ta_ui_toggle_group_impl(ta_Context *ctx, const ta_Ui *ui,
  ta_Rect rect, const char *const *labels, int count, int *selected,
  ta_Id id, const ta_UiToggleGroupConfig *config)
{
  const ta_UiTheme *t;
  const char *label = config ? config->label : NULL;
  const char *description = config ? config->description : NULL;
  int index;
  int changed = 0;
  int cluster_width;
  int label_width = 0;
  int group_disabled;
  ta_Rect cluster;
  ta_Id base_id;
  ta_Id focused_segment;
  ta_Id segment_ids[TA_MAX_WIDTHS];
  ta_Rect segment_rects[TA_MAX_WIDTHS];
  if (!ctx || !ui || !ui->theme || !labels || count <= 0 || !selected) {
    return 0;
  }
  t = ui->theme;
  group_disabled = config && (config->flags & TA_UI_DISABLED);
  if (*selected < 0) { *selected = 0; }
  if (*selected >= count) { *selected = count - 1; }
  if (label) {
    label_width = ctx->text_width(ui->fonts.label, label, -1) + t->pad_x * 2;
    cluster_width = rect.w - t->pad_x - label_width;
    if (cluster_width < count * t->control_sm) {
      cluster_width = count * t->control_sm;
    }
    cluster = ta_rect(rect.x + rect.w - t->pad_x - cluster_width,
      rect.y + t->pad_y / 2, cluster_width, rect.h - t->pad_y);
  } else {
    cluster_width = rect.w - t->pad_x * 2;
    if (cluster_width < count * t->control_sm) {
      cluster_width = count * t->control_sm;
    }
    cluster = ta_rect(rect.x + t->pad_x, rect.y + t->pad_y / 2,
      cluster_width, rect.h - t->pad_y);
  }
  ta_ui_frame(ctx, ui, rect, t->input, tui_with_alpha(t->border, 0),
    (float) t->radius_md, 0);
  if (label) {
    ta_ui_label(ctx, ui, ui->fonts.label,
      ta_rect(rect.x + t->pad_x, rect.y, label_width, rect.h), label,
      group_disabled ? t->text_disabled : t->text_muted, TA_UI_TEXT_LEFT);
  }
  ta_ui_round_rect(ctx, cluster, (float) t->radius_sm, t->surface_raised);
  base_id = id ? id : ta_get_id(ctx, &selected, (int) sizeof(selected));
  focused_segment = ctx->focus;
  {
    /* Roving Tab stop: the group is entered once on its selected segment;
    ** arrows move focus and selection, clicks focus the segment directly. */
    int tab_stop = *selected;
    if (toggle_segment_disabled(config, tab_stop)) {
      tab_stop = toggle_next_enabled(config, count, tab_stop, 1);
      if (tab_stop < 0) {
        tab_stop = toggle_next_enabled(config, count, *selected, -1);
      }
    }
    /* Equal-width segments: flex grows every slot, so remainders spread over
    ** the prefix sums instead of leaving a ragged last segment. Longer groups
    ** than the fixed storage keep the plain division. */
    ta_Rect segments[TA_MAX_WIDTHS];
    int solved = 0;
    if (count <= TA_MAX_WIDTHS) {
      ta_FlexOptions options;
      ta_FlexItem items[TA_MAX_WIDTHS];
      int i;
      memset(&options, 0, sizeof(options));
      memset(items, 0, sizeof(items));
      options.direction = TA_FLEX_ROW;
      options.justify = TA_FLEX_START;
      options.align = TA_FLEX_ALIGN_STRETCH;
      for (i = 0; i < count; i++) { items[i].grow = 1; }
      solved = ta_flex_layout(cluster, &options, items, count, segments);
    }
    for (index = 0; index < count; index++) {
      ta_Rect segment = solved
        ? segments[index]
        : ta_rect(cluster.x + cluster.w * index / count, cluster.y,
            cluster.w / count, cluster.h);
      ta_Id segment_id = base_id ^
        ((ta_Id) (index + 1) * 0x9e3779b9u);
      int disabled = toggle_segment_disabled(config, index);
      if (index < TA_MAX_WIDTHS) {
        segment_ids[index] = segment_id;
        segment_rects[index] = segment;
      }
      ta_update_control(ctx, segment_id, segment,
        disabled ? TA_OPT_NOINTERACT
          : (index == tab_stop ? TA_OPT_FOCUSABLE : 0));
      if (!disabled && ctx->hover == segment_id) {
        ta_set_cursor(ctx, TA_CURSOR_HAND);
      }
      if (!disabled &&
          (ta_accessibility_consume_press(ctx, segment_id) ||
           (ta_control_released(ctx, segment_id, segment) &&
            *selected != index))) {
        if (*selected != index) {
          *selected = index;
          changed = 1;
        }
      }
      if (!disabled && focused_segment == segment_id) {
        int next = -1;
        if ((ctx->key_released & TA_KEY_SPACE) ||
            (ctx->key_pressed & TA_KEY_RETURN)) {
          if (*selected != index) {
            *selected = index;
            changed = 1;
          }
        }
        if (ctx->key_pressed & (TA_KEY_LEFT | TA_KEY_UP)) {
          next = toggle_next_enabled(config, count, index, -1);
        }
        if (ctx->key_pressed & (TA_KEY_RIGHT | TA_KEY_DOWN)) {
          next = toggle_next_enabled(config, count, index, 1);
        }
        if (ctx->key_pressed & TA_KEY_HOME) {
          next = toggle_next_enabled(config, count, count - 1, 1);
        }
        if (ctx->key_pressed & TA_KEY_END) {
          next = toggle_next_enabled(config, count, 0, -1);
        }
        if (next >= 0 && next != index) {
          *selected = next;
          ta_set_focus(ctx, base_id ^
            ((ta_Id) (next + 1) * 0x9e3779b9u));
          changed = 1;
        }
      }
    }
    /* Hover surfaces first, then the sliding selected pill, then labels and
    ** focus rings so the selected indicator never hides either. */
    for (index = 0; index < count; index++) {
      ta_Rect segment = solved
        ? segments[index]
        : ta_rect(cluster.x + cluster.w * index / count, cluster.y,
            cluster.w / count, cluster.h);
      ta_Id segment_id = base_id ^
        ((ta_Id) (index + 1) * 0x9e3779b9u);
      if (!toggle_segment_disabled(config, index) &&
          *selected != index && ctx->hover == segment_id) {
        ta_ui_round_rect(ctx, tui_inset(segment, 2), (float) t->radius_sm,
          t->surface_hover);
      }
    }
    if (solved) {
      ta_Rect pill = toggle_motion_rect(ctx, selected, segment_rects, count,
        *selected, (double) t->motion_control);
      ta_ui_round_rect(ctx, tui_inset(pill, 2), (float) t->radius_sm,
        t->surface_pressed);
    }
    for (index = 0; index < count; index++) {
      ta_Rect segment = solved
        ? segments[index]
        : ta_rect(cluster.x + cluster.w * index / count, cluster.y,
            cluster.w / count, cluster.h);
      ta_Id segment_id = base_id ^
        ((ta_Id) (index + 1) * 0x9e3779b9u);
      int disabled = toggle_segment_disabled(config, index);
      if (!solved && *selected == index) {
        ta_ui_round_rect(ctx, tui_inset(segment, 2), (float) t->radius_sm,
          t->surface_pressed);
      }
      ta_ui_label(ctx, ui, ui->fonts.tab, segment, labels[index],
        disabled ? t->text_disabled :
        (*selected == index ? t->text : t->text_muted), TA_UI_TEXT_CENTER);
      if (!disabled && ctx->focus == segment_id && ctx->focus_visible &&
          t->focus_width > 0) {
        ta_ui_focus_outline(ctx, tui_inset(segment, 2),
          (float) t->radius_sm, t->focus_width, t->focus_ring);
      }
    }
  }
  if (id) {
    ta_AccessibilityNode *node;
    ta_AccessibilityNode *group_node;
    ta_Id active_segment_id = (*selected >= 0 && *selected < TA_MAX_WIDTHS)
      ? segment_ids[*selected] : 0;
    group_node = ta_accessibility_open_group(ctx,
      tui_accessibility_group_id(ctx, id, "!toggle-group"),
      TA_ACCESSIBILITY_ROLE_GROUP, rect, NULL);
    if (group_node) {
      group_node->has_active_descendant = 1;
      group_node->active_descendant = active_segment_id;
      group_node->is_disabled = group_disabled != 0;
      ta_accessibility_node_set_description(group_node, description);
    }
    node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_RADIO_BUTTON, rect, label, labels[*selected]);
    if (node) {
      node->is_selected = 1;
      node->is_checked = 1;
      node->is_disabled = group_disabled != 0;
      node->has_active_descendant = 1;
      node->active_descendant = active_segment_id;
      ta_accessibility_node_set_description(node, description);
    }
    for (index = 0; index < count && index < TA_MAX_WIDTHS; index++) {
      ta_Rect segment = segment_rects[index];
      int disabled = toggle_segment_disabled(config, index);
      node = ta_accessibility_register(ctx, segment_ids[index],
        TA_ACCESSIBILITY_ROLE_RADIO_BUTTON, segment, labels[index], NULL);
      if (node) {
        node->is_selected = index == *selected;
        node->is_checked = index == *selected;
        node->is_focused = !disabled && ctx->focus == segment_ids[index];
        node->is_disabled = disabled != 0;
        node->position_in_set = index + 1;
        node->size_of_set = count;
      }
    }
    ta_accessibility_close_group(ctx);
  }
  return changed;
}

int ta_ui_toggle_group(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, const char *const *labels, int count, int *selected,
  ta_Id id)
{
  ta_UiToggleGroupConfig config;
  memset(&config, 0, sizeof(config));
  config.label = label;
  return ta_ui_toggle_group_impl(ctx, ui, rect, labels, count, selected, id,
    &config);
}

int ta_ui_toggle_group_ex(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int count, int *selected, ta_Id id,
  const ta_UiToggleGroupConfig *config)
{
  return ta_ui_toggle_group_impl(ctx, ui, rect, labels, count, selected, id,
    config);
}
