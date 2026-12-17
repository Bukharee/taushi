/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"

static int select_visible_rows(ta_Context *context, const ta_UiTheme *theme,
  int count);

/* Option ids are scoped by the select owner so two selects with the same
** option labels never share hover, focus or accessibility identity. */
static ta_Id select_option_id(ta_Context *context, ta_Id owner,
  const char *label)
{
  ta_Id item_id;
  ta_push_id(context, &owner, (int) sizeof(owner));
  item_id = ta_get_id(context, label, (int) strlen(label));
  ta_pop_id(context);
  return item_id;
}

static void select_fill_node(ta_Context *context, ta_AccessibilityNode *node,
  ta_Id id, const char *const *labels, int count, int focus, int disabled,
  const char *description)
{
  if (!node) { return; }
  node->is_focused = focus;
  node->is_disabled = disabled != 0;
  node->has_popup = 1;
  ta_accessibility_node_set_description(node, description);
  node->is_expanded = context->ui_popup_owner == id;
  if (node->is_expanded && labels && count > 0) {
    int active = context->ui_select_active;
    if (active < 0) { active = 0; }
    if (active >= count) { active = count - 1; }
    node->has_active_descendant = 1;
    node->active_descendant = select_option_id(context, id, labels[active]);
  }
}

static ta_Rect select_popup_rect(ta_Context *context, const ta_UiTheme *theme,
  ta_Rect anchor, int count)
{
  int rows = select_visible_rows(context, theme, count);
  int height = rows * theme->control_sm + (rows - 1) * theme->gap +
    theme->pad_x * 2;
  ta_Rect popup = ta_rect(anchor.x, anchor.y + anchor.h + 2, anchor.w, height);
  return ta_clamp_popup_rect(context, popup, anchor);
}

/* How many rows fit on screen. Without a viewport every row is shown, so hosts
** that never set bounds keep the old unscrolled behavior. */
static int select_visible_rows(ta_Context *context, const ta_UiTheme *theme,
  int count)
{
  ta_Rect bounds = ta_get_screen_bounds(context);
  int row_height = theme->control_sm + theme->gap;
  int rows;
  if (bounds.h <= 0 || row_height <= 0) { return count; }
  rows = (bounds.h - theme->pad_x * 2) / row_height;
  if (rows < 1) { rows = 1; }
  if (rows > count) { rows = count; }
  return rows;
}

/* Keep the active row inside the visible window, clamping the window to the
** list bounds. Idempotent, so it is safe to call after any edit to the active
** row and before drawing. */
static void select_sync_scroll(ta_Context *context, const ta_UiTheme *theme,
  int count)
{
  int rows = select_visible_rows(context, theme, count);
  int active = context->ui_select_active;
  int scroll = context->ui_select_scroll;
  if (rows >= count) {
    context->ui_select_scroll = 0;
    return;
  }
  if (active < 0) { active = 0; }
  if (active >= count) { active = count - 1; }
  if (active < scroll) {
    scroll = active;
  } else if (active >= scroll + rows) {
    scroll = active - rows + 1;
  }
  if (scroll > count - rows) { scroll = count - rows; }
  if (scroll < 0) { scroll = 0; }
  context->ui_select_scroll = scroll;
}

static int select_contains_point(ta_Rect rect, ta_Vec2 point)
{
  return point.x >= rect.x && point.y >= rect.y &&
    point.x < rect.x + rect.w && point.y < rect.y + rect.h;
}

static void select_close_popup(ta_Context *context, ta_Id id)
{
  ta_Container *popup;
  ta_push_id(context, &id, (int) sizeof(id));
  popup = ta_get_container(context, "!select");
  ta_pop_id(context);
  if (popup) { popup->open = 0; }
  if (context->ui_popup_owner == id) {
    context->ui_popup_owner = 0;
    /* Keep underlying input blocked until the frame ends. */
    context->popup_modal = 1;
  }
  tui_type_ahead_reset(context);
  ta_set_focus(context, id);
}

static void select_type_ahead(ta_Context *context, const char *const *labels,
  int count)
{
  const char *prefix = tui_type_ahead_prefix(context);
  int i;
  if (!prefix[0]) { return; }
  for (i = 0; i < count; i++) {
    if (tui_label_starts_with(labels[i], prefix)) {
      context->ui_select_active = i;
      return;
    }
  }
  /* A prefix that matches nothing leaves the active option alone. */
  tui_type_ahead_reset(context);
}

static void select_move_active(ta_Context *context, int count)
{
  if (context->key_pressed & TA_KEY_HOME) {
    context->ui_select_active = 0;
  }
  if (context->key_pressed & TA_KEY_END) {
    context->ui_select_active = count - 1;
  }
  if (context->key_pressed & TA_KEY_UP) {
    context->ui_select_active =
      (context->ui_select_active + count - 1) % count;
  }
  if (context->key_pressed & TA_KEY_DOWN) {
    context->ui_select_active = (context->ui_select_active + 1) % count;
  }
}

static void select_draw_control(ta_Context *context, const ta_Ui *ui,
  ta_Rect rect, const char *prefix, const char *value, ta_Id id,
  int interactive)
{
  const ta_UiTheme *theme = ui->theme;
  int focus = interactive && context->focus == id;
  int hover = interactive && context->hover == id;
  ta_Color fill = hover ? theme->input_hover : theme->input;
  ta_Color border = theme->border;
  int icon_size = theme->icon_size - 2;
  ta_Rect icon_rect = ta_rect(rect.x + rect.w - theme->pad_x - icon_size,
    rect.y + (rect.h - icon_size) / 2, icon_size, icon_size);
  ta_Rect content_rect = tui_inset_x(rect, theme->pad_x);
  ta_Rect prefix_rect = content_rect;
  ta_Rect value_rect;
  int value_width;
  content_rect.w -= icon_size + 6;
  prefix_rect = content_rect;
  value_width = value ? context->text_width(ui->fonts.body, value,
    (int) strlen(value)) : 0;
  value_rect = content_rect;
  value_rect.x = content_rect.x + content_rect.w - value_width;
  value_rect.w = value_width + 1;
  prefix_rect.w -= value_width + 6;
  if (prefix_rect.w < 0) { prefix_rect.w = 0; }
  if (focus && context->focus_visible && theme->focus_width > 0) {
    ta_ui_focus_outline(context, rect, (float) theme->radius_md,
      theme->focus_width, theme->focus_ring);
  }
  /* A labeled select is usually a row inside a form; keep its surface flat
  ** like the surrounding rows instead of framing it as a standalone field. */
  ta_ui_frame(context, ui, rect, fill,
    prefix ? tui_with_alpha(border, 0) : border, (float) theme->radius_md,
    prefix ? 0 : theme->border_width);
  if (prefix) {
    ta_ui_label(context, ui, ui->fonts.label, prefix_rect, prefix,
      interactive ? theme->text_muted : theme->text_disabled,
      TA_UI_TEXT_LEFT);
  }
  ta_ui_label(context, ui, ui->fonts.body, value_rect, value ? value : "",
    interactive ? theme->text : theme->text_disabled, TA_UI_TEXT_RIGHT);
  ta_ui_icon(context, ui, TA_UI_ICON_CHEVRON_DOWN, icon_rect,
    interactive ? theme->text_muted : theme->text_disabled);
}

static int select_impl(ta_Context *context, const ta_Ui *ui, ta_Rect rect,
  const char *prefix, const char *const *labels, int count, int *selected,
  ta_Id id, int flags, const char *description)
{
  const ta_UiTheme *theme;
  int interactive;
  int focus;
  int changed = 0;
  int opened = 0;
  int was_open;
  int activation_requested = 0;
  int i;
  if (!context || !ui || !ui->theme || !labels || count <= 0 || !selected ||
      !id) {
    return 0;
  }
  theme = ui->theme;
  interactive = (flags & TA_UI_DISABLED) == 0;
  if (*selected < 0) { *selected = 0; }
  if (*selected >= count) { *selected = count - 1; }
  was_open = context->ui_popup_owner == id;
  if (!interactive && was_open) {
    select_close_popup(context, id);
    ta_set_focus(context, 0);
    was_open = 0;
  }
  ta_update_control(context, id, rect,
    (interactive ? TA_OPT_FOCUSABLE : TA_OPT_NOINTERACT) |
    (was_open ? TA_OPT_POPUP_CHILD : 0));
  focus = interactive && context->focus == id;
  if (interactive && context->hover == id) {
    ta_set_cursor(context, TA_CURSOR_HAND);
  }
  if (interactive) {
    activation_requested = ta_accessibility_consume_press(context, id);
  }
  if (interactive) {
    char requested[TA_ACCESSIBILITY_VALUE_CAPACITY];
    if (ta_accessibility_consume_set_value(context, id, requested,
        (int) sizeof(requested))) {
      for (i = 0; i < count; i++) {
        if (strcmp(labels[i], requested) == 0) {
          if (*selected != i) {
            *selected = i;
            changed = 1;
          }
          break;
        }
      }
    }
  }

  if (was_open && interactive) {
    ta_Rect popup_rect = select_popup_rect(context, theme, rect, count);
    context->ui_popup_frame = context->frame;
    context->popup_modal = 1;
    if (context->ui_select_active < 0) {
      context->ui_select_active = 0;
    }
    if (context->ui_select_active >= count) {
      context->ui_select_active = count - 1;
    }
    if (context->key_pressed & TA_KEY_ESCAPE) {
      /* Escape cancels: leave the caller's value untouched. */
      select_close_popup(context, id);
    } else if (context->key_pressed & TA_KEY_RETURN) {
      *selected = context->ui_select_active;
      changed = 1;
      select_close_popup(context, id);
    } else if (context->key_released & TA_KEY_SPACE) {
      *selected = context->ui_select_active;
      changed = 1;
      select_close_popup(context, id);
    } else {
      select_move_active(context, count);
      select_type_ahead(context, labels, count);
      /* A press outside the option list dismisses without committing and
      ** returns focus to the control that opened it. */
      if (context->mouse_pressed &&
          !select_contains_point(popup_rect, context->mouse_pos)) {
        select_close_popup(context, id);
        context->focus_visible = 0;
        /* Do not let the matching release re-open the control. */
        context->mouse_pressed_id = 0;
      }
    }
  }

  if (interactive && !was_open &&
      (activation_requested ||
       ta_control_released(context, id, rect) ||
       (focus && ((context->key_released & TA_KEY_SPACE) ||
         (context->key_pressed & TA_KEY_RETURN))))) {
    ta_Rect popup_rect = select_popup_rect(context, theme, rect, count);
    ta_push_id(context, &id, (int) sizeof(id));
    ta_open_popup_at(context, "!select", popup_rect);
    ta_pop_id(context);
    context->ui_popup_owner = id;
    context->ui_popup_frame = context->frame;
    context->popup_modal = 1;
    context->ui_select_active = *selected;
    context->ui_select_scroll = 0;
    select_sync_scroll(context, theme, count);
    tui_type_ahead_reset(context);
    opened = 1;
  }

  select_draw_control(context, ui, rect, prefix,
    *selected >= 0 && *selected < count ? labels[*selected] : "", id,
    interactive);
  {
    const char *value = (*selected >= 0 && *selected < count)
      ? labels[*selected] : "";
    ta_AccessibilityNode *node = ta_accessibility_register(context, id,
      TA_ACCESSIBILITY_ROLE_POPUP_BUTTON, rect, prefix, value);
    select_fill_node(context, node, id, labels, count, focus, !interactive,
      description);
  }

  if (context->ui_popup_owner == id && !opened) {
    ta_Rect popup_rect;
    int open;
    select_sync_scroll(context, theme, count);
    popup_rect = select_popup_rect(context, theme, rect, count);
    ta_push_id(context, &id, (int) sizeof(id));
    open = ta_begin_popup_at(context, "!select", popup_rect);
    ta_pop_id(context);
    if (!open) {
      select_close_popup(context, id);
    } else {
      int width = -1;
      int rows = select_visible_rows(context, theme, count);
      int first = context->ui_select_scroll;
      int last = first + rows;
      context->popup_modal = 1;
      ta_accessibility_open_group(context,
        tui_accessibility_group_id(context, id, "!select-list"),
        TA_ACCESSIBILITY_ROLE_LIST, popup_rect, prefix);
      ta_layout_row(context, 1, &width, theme->control_sm);
      for (i = 0; i < count; i++) {
        ta_Rect item = ta_layout_next(context);
        ta_Id item_id;
        int item_hover;
        int item_requested;
        /* Rows outside the visible window keep their layout advance so the
        ** visible rows stay pixel-aligned, but draw and hit-test nothing. */
        if (i < first || i >= last) { continue; }
        item_id = ta_get_id(context, labels[i], (int) strlen(labels[i]));
        ta_update_control(context, item_id, item, TA_OPT_POPUP_CHILD);
        item_hover = context->hover == item_id;
        if (item_hover) { ta_set_cursor(context, TA_CURSOR_HAND); }
        item_requested = ta_accessibility_consume_press(context, item_id);
        if (i == *selected) {
          ta_ui_round_rect(context, tui_inset(item, 1),
            (float) theme->radius_xs, theme->surface_pressed);
        } else if (item_hover) {
          ta_ui_round_rect(context, tui_inset(item, 1),
            (float) theme->radius_xs, theme->surface_hover);
        }
        if (i == context->ui_select_active && theme->focus_width > 0) {
          ta_ui_focus_outline(context, tui_inset(item, 1),
            (float) theme->radius_xs, theme->focus_width,
            theme->focus_ring);
        }
        {
          ta_Rect label_rect = tui_inset(item, theme->pad_x / 2);
          ta_ui_label(context, ui, ui->fonts.body, label_rect, labels[i],
            i == *selected || i == context->ui_select_active
              ? theme->text : theme->text_muted, TA_UI_TEXT_LEFT);
        }
        if (item_requested || ta_control_released(context, item_id, item)) {
          int from_pointer = !item_requested;
          *selected = i;
          context->ui_select_active = i;
          changed = 1;
          select_close_popup(context, id);
          if (from_pointer) { context->focus_visible = 0; }
        }
        {
          ta_AccessibilityNode *node = ta_accessibility_register(context,
            item_id, TA_ACCESSIBILITY_ROLE_OPTION, item, labels[i], NULL);
          if (node) {
            node->is_focused = i == context->ui_select_active;
            node->is_selected = i == *selected;
            node->position_in_set = i + 1;
            node->size_of_set = count;
          }
        }
      }
      ta_accessibility_close_group(context);
      ta_end_window(context);
    }
  }

  {
    const char *value = (*selected >= 0 && *selected < count)
      ? labels[*selected] : "";
    ta_AccessibilityNode *node = ta_accessibility_register(context, id,
      TA_ACCESSIBILITY_ROLE_POPUP_BUTTON, rect, prefix, value);
    select_fill_node(context, node, id, labels, count, focus, !interactive,
      description);
  }
  return changed;
}

int ta_ui_select_ex(ta_Context *context, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int count, int *selected, ta_Id id,
  const ta_UiSelectConfig *config)
{
  return select_impl(context, ui, rect, config ? config->label : NULL,
    labels, count, selected, id, config ? config->flags : 0,
    config ? config->description : NULL);
}

int ta_ui_select(ta_Context *context, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int count, int *selected, ta_Id id)
{
  return select_impl(context, ui, rect, NULL, labels, count, selected, id,
    0, NULL);
}

int ta_ui_select_labeled(ta_Context *context, const ta_Ui *ui, ta_Rect rect,
  const char *label, const char *const *labels, int count, int *selected,
  ta_Id id)
{
  return select_impl(context, ui, rect, label, labels, count, selected, id,
    0, NULL);
}
