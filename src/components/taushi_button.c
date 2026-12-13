/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"

int ta_ui_button(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const ta_UiButtonDesc *desc)
{
  const ta_UiTheme *t;
  ta_Id id;
  int hover, focus, pressed, disabled;
  int activate_requested;
  int res = 0;
  ta_Color fill, border, text;
  ta_Rect content;
  ta_Font font;
  int icon_size;
  int text_w = 0;
  int total;
  int x;
  int label_len = 0;
  if (!ctx || !ui || !ui->theme || !desc) { return 0; }
  t = ui->theme;
  id = tui_button_id(ctx, desc);
  disabled = (desc->flags & TA_UI_DISABLED) != 0;
  ta_update_control(ctx, id, rect,
    disabled ? TA_OPT_NOINTERACT : TA_OPT_FOCUSABLE);
  hover = !disabled && ctx->hover == id;
  focus = !disabled && ctx->focus == id;
  activate_requested = !disabled &&
    ta_accessibility_consume_press(ctx, id);
  pressed = !disabled && hover && ctx->mouse_pressed_id == id &&
    (ctx->mouse_down & TA_MOUSE_LEFT) != 0;
  fill = t->surface_raised;
  border = tui_with_alpha(t->border, 0);
  text = t->text;
  switch (desc->variant) {
    case TA_UI_BUTTON_DEFAULT:
      fill = t->primary;
      text = t->primary_text;
      if (pressed) { fill = tui_scale_rgb(fill, 0.90f); }
      else if (hover) { fill = tui_with_alpha(fill, 235); }
      break;
    case TA_UI_BUTTON_SECONDARY:
      fill = t->surface_raised;
      text = t->text;
      if (pressed) { fill = tui_scale_rgb(fill, 0.90f); }
      else if (hover) { fill = tui_scale_rgb(fill, 1.10f); }
      break;
    case TA_UI_BUTTON_OUTLINE:
      fill = pressed ? t->surface_pressed : hover ? t->surface_hover
        : tui_with_alpha(t->surface, 0);
      border = t->border_strong;
      text = t->text;
      break;
    case TA_UI_BUTTON_GHOST:
      fill = pressed ? t->surface_pressed : hover ? t->surface_hover
        : tui_with_alpha(t->surface, 0);
      text = hover || pressed ? t->text : t->text_muted;
      break;
    case TA_UI_BUTTON_DANGER:
      fill = t->danger;
      text = t->danger_text;
      if (pressed) { fill = tui_scale_rgb(fill, 0.90f); }
      else if (hover) { fill = tui_scale_rgb(fill, 1.06f); }
      break;
    default:
      break;
  }
  if (disabled) {
    fill = tui_with_alpha(t->surface_raised, 70);
    border = tui_with_alpha(t->border, 0);
    text = t->text_disabled;
  }
  if (desc->flags & TA_UI_PLAIN) {
    border = tui_with_alpha(border, 0);
  }
  if (!disabled && focus && ctx->focus_visible && t->focus_width > 0) {
    ta_ui_focus_outline(ctx, rect, (float) t->radius_md, t->focus_width,
      t->border_strong);
  }
  if (!disabled && t->shadow_size > 0) {
    ta_ui_shadow(ctx, ui, rect, (float) t->radius_md);
  }
  ta_ui_frame(ctx, ui, rect, fill, border, (float) t->radius_md,
    (border.a > 0) ? t->border_width : 0);

  font = tui_font_for_size(ui, desc->size);
  if (desc->label) { label_len = (int) strlen(desc->label); }
  if (label_len > 0) { text_w = ctx->text_width(font, desc->label, label_len); }
  icon_size = t->icon_size;
  if (desc->size == TA_UI_CONTROL_LG) { icon_size = 16; }
  if (rect.h - 8 < icon_size) { icon_size = rect.h - 8; }
  if (icon_size < 8) { icon_size = 8; }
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
    ta_ui_icon(ctx, ui, desc->icon, ir, text);
    x += icon_size + (int) (t->gap * 0.75f);
  }
  if (label_len > 0) {
    ta_Rect tr = ta_rect(x, content.y, text_w + 2, content.h);
    ta_ui_label(ctx, ui, font, tr, desc->label, text, TA_UI_TEXT_LEFT);
  }
  ta_pop_clip_rect(ctx);
  if (!disabled &&
      (activate_requested ||
       ((ctx->mouse_released & TA_MOUSE_LEFT) &&
         ctx->mouse_pressed_id == id && ta_mouse_over(ctx, rect)) ||
       (focus && ((ctx->key_released & TA_KEY_SPACE) ||
         (ctx->key_pressed & TA_KEY_RETURN))))) {
    res |= TA_RES_ACTIVE;
  }
  {
    ta_AccessibilityNode *node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_BUTTON, rect, desc->label, NULL);
    if (node) {
      node->is_focused = focus;
      node->is_disabled = disabled;
    }
  }
  return res;
}

int ta_ui_icon_button(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  int icon, int variant, int flags, ta_Id id)
{
  ta_UiButtonDesc desc;
  memset(&desc, 0, sizeof(desc));
  desc.icon = icon;
  desc.variant = (uint16_t) variant;
  desc.size = TA_UI_CONTROL_ICON;
  desc.flags = (uint16_t) flags;
  desc.id = id;
  return ta_ui_button(ctx, ui, rect, &desc);
}

int ta_ui_toggle_group(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, const char *const *labels, int count, int *selected,
  ta_Id id)
{
  const ta_UiTheme *t;
  int index;
  int changed = 0;
  int cluster_width;
  int label_width = 0;
  ta_Rect cluster;
  if (!ctx || !ui || !ui->theme || !labels || count <= 0 || !selected) {
    return 0;
  }
  t = ui->theme;
  if (*selected < 0) { *selected = 0; }
  if (*selected >= count) { *selected = count - 1; }
  if (label) {
    label_width = ctx->text_width(ui->fonts.label, label, -1) + t->pad_x * 2;
  }
  cluster_width = rect.w - t->pad_x - label_width;
  if (cluster_width < count * t->control_sm) {
    cluster_width = count * t->control_sm;
  }
  cluster = ta_rect(rect.x + rect.w - t->pad_x - cluster_width,
    rect.y + t->pad_y / 2, cluster_width, rect.h - t->pad_y);
  ta_ui_frame(ctx, ui, rect, t->input, tui_with_alpha(t->border, 0),
    (float) t->radius_md, 0);
  if (label) {
    ta_ui_label(ctx, ui, ui->fonts.label,
      ta_rect(rect.x + t->pad_x, rect.y, label_width, rect.h), label,
      t->text_muted, TA_UI_TEXT_LEFT);
  }
  ta_ui_round_rect(ctx, cluster, (float) t->radius_sm, t->surface_raised);
  {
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
      ta_Id segment_id = (id ? id : ta_get_id(ctx, &selected,
        (int) sizeof(selected))) ^ (ta_Id) (index * 0x9e3779b9u);
      int hovered;
      ta_update_control(ctx, segment_id, segment, TA_OPT_FOCUSABLE);
      hovered = ctx->hover == segment_id;
      if (*selected == index) {
        ta_ui_round_rect(ctx, tui_inset(segment, 2), (float) t->radius_sm,
          t->surface_pressed);
      } else if (hovered) {
        ta_ui_round_rect(ctx, tui_inset(segment, 2), (float) t->radius_sm,
          t->surface_hover);
      }
      ta_ui_label(ctx, ui, ui->fonts.tab, segment, labels[index],
        *selected == index ? t->text : t->text_muted, TA_UI_TEXT_CENTER);
      if ((ctx->mouse_released & TA_MOUSE_LEFT) && hovered &&
          ctx->mouse_pressed_id == segment_id && *selected != index) {
        *selected = index;
        changed = 1;
      }
      if (ctx->focus == segment_id) {
        int next = index;
        if ((ctx->key_released & TA_KEY_SPACE) ||
            (ctx->key_pressed & TA_KEY_RETURN)) {
          if (*selected != index) {
            *selected = index;
            changed = 1;
          }
        }
        if (ctx->key_pressed & (TA_KEY_LEFT | TA_KEY_UP)) {
          next = (index + count - 1) % count;
        }
        if (ctx->key_pressed & (TA_KEY_RIGHT | TA_KEY_DOWN)) {
          next = (index + 1) % count;
        }
        if (ctx->key_pressed & TA_KEY_HOME) { next = 0; }
        if (ctx->key_pressed & TA_KEY_END) { next = count - 1; }
        if (next != index) {
          *selected = next;
          ta_set_focus(ctx, (id ? id : ta_get_id(ctx, &selected,
            (int) sizeof(selected))) ^
            (ta_Id) (next * 0x9e3779b9u));
          changed = 1;
        }
      }
    }
  }
  if (id) {
    ta_AccessibilityNode *node;
    ta_accessibility_open_group(ctx,
      tui_accessibility_group_id(ctx, id, "!toggle-group"),
      TA_ACCESSIBILITY_ROLE_GROUP, rect, NULL);
    node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_RADIO_BUTTON, rect, label, labels[*selected]);
    if (node) { node->is_selected = 1; }
    ta_accessibility_close_group(ctx);
  }
  return changed;
}
