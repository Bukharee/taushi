/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"

static int modal_point_in_rect(ta_Rect rect, ta_Vec2 point) {
  return point.x >= rect.x && point.y >= rect.y &&
    point.x < rect.x + rect.w && point.y < rect.y + rect.h;
}

static void modal_restore_focus(ta_Context *context, int pointer_close) {
  ta_Id restore = context->ui_modal_restore_focus;
  context->ui_modal_owner = 0;
  context->ui_modal_active = 0;
  context->ui_modal_first_frame = 0;
  context->ui_modal_restore_focus = 0;
  context->ui_modal_accessibility_open = 0;
  context->ui_modal_close_id = 0;
  context->ui_modal_container = NULL;
  context->ui_modal_dismiss_requested = 0;
  context->focus_scope_start = 0;
  context->popup_modal = 1;
  if (restore) {
    ta_set_focus(context, restore);
    if (pointer_close) { context->focus_visible = 0; }
  } else {
    context->focus = 0;
    context->updated_focus = 1;
  }
}

int ta_ui_modal_is_open(const ta_Context *context) {
  return context ? context->ui_modal_owner != 0 : 0;
}

int ta_ui_modal_begin(ta_Context *context, const ta_Ui *ui, ta_Id id,
  const ta_UiModalConfig *config)
{
  const ta_UiTheme *theme;
  ta_Rect scrim;
  ta_Rect card;
  ta_Rect title_rect;
  ta_Rect close_rect;
  ta_Font title_font;
  int open = 0;
  int dismiss = 0;
  int pointer_dismiss = 0;
  int header_height;
  int close_size = 0;
  ta_Id close_id;
  ta_Container *container;

  if (!context || !ui || !ui->theme || !id || !config) { return 0; }
  theme = ui->theme;
  card = config->card;
  if (context->ui_modal_owner != id) {
    if (context->ui_modal_owner == 0) {
      context->ui_modal_restore_focus = context->focus;
    }
    context->ui_modal_owner = id;
    context->ui_modal_first_frame = 1;
    context->ui_modal_accessibility_open = 0;
    context->ui_modal_close_id = config->close_id
      ? config->close_id : (id ^ 0x6d6f6461u);
    context->ui_modal_dismiss_requested = 0;
    context->ui_modal_active = 1;
    context->popup_modal = 1;
    context->focus = 0;
    context->updated_focus = 1;
    context->focus_scope_start = context->focus_order_count;
  }
  context->ui_modal_active = 1;
  context->popup_modal = 1;
  if (context->ui_modal_first_frame) {
    context->focus_scope_start = context->focus_order_count;
  }
  close_id = context->ui_modal_close_id;
  scrim = config->scrim;
  if (scrim.w <= 0 || scrim.h <= 0) {
    scrim = ta_get_screen_bounds(context);
  }
  if (scrim.w <= 0 || scrim.h <= 0) {
    scrim = ta_rect(0, 0, card.x * 2 + card.w, card.y * 2 + card.h);
  }

  ta_push_id(context, &id, (int) sizeof(id));
  ta_open_popup_at(context, "!modal", scrim);
  open = ta_begin_popup_at_ex(context, "!modal", scrim, TA_OPT_NOFRAME);
  ta_pop_id(context);
  if (!open) {
    ta_accessibility_close_group(context);
    context->ui_modal_accessibility_open = 0;
    modal_restore_focus(context, 0);
    return 0;
  }
  container = ta_get_current_container(context);
  context->ui_modal_container = container;

  /* Backdrop and card shell. */
  ta_ui_round_rect(context, scrim, 0.0f, theme->scrim);
  ta_ui_shadow(context, ui, card, (float) theme->radius_lg);
  ta_ui_frame(context, ui, card, theme->surface_raised, theme->border_strong,
    (float) theme->radius_lg, theme->border_width);

  /* Accessibility dialog group wraps all controls drawn in the body. */
  {
    ta_AccessibilityNode *node = ta_accessibility_open_group(context,
      tui_accessibility_group_id(context, id, "!modal"), 
      TA_ACCESSIBILITY_ROLE_DIALOG, card, config->title);
    if (node) {
      node->is_modal = 1;
      ta_accessibility_node_set_description(node, config->description);
    }
    context->ui_modal_accessibility_open = 1;
  }

  /* Header: title on the left, optional close button on the right. */
  header_height = 0;
  close_size = theme->control_sm;
  if (config->title && config->title[0]) {
    header_height = theme->control_md + theme->pad_y;
  }
  if (config->flags & TA_UI_MODAL_CLOSE_BUTTON) {
    int needed = close_size + theme->pad_y;
    if (header_height < needed) { header_height = needed; }
  }
  if (header_height > card.h) { header_height = card.h; }
  title_font = ui->fonts.title ? ui->fonts.title : ui->fonts.label;
  title_rect = ta_rect(card.x + theme->pad_x, card.y,
    card.w - theme->pad_x * 2, header_height);
  close_rect = ta_rect(card.x + card.w - theme->pad_x - close_size,
    card.y + (header_height - close_size) / 2, close_size, close_size);
  if (config->flags & TA_UI_MODAL_CLOSE_BUTTON) {
    title_rect.w -= close_size + theme->pad_x / 2;
    if (title_rect.w < 0) { title_rect.w = 0; }
  }
  if (config->title && config->title[0] && header_height > 0) {
    ta_ui_label(context, ui, title_font, title_rect, config->title,
      theme->text, TA_UI_TEXT_LEFT);
  }
  if (config->flags & TA_UI_MODAL_CLOSE_BUTTON) {
    if (ta_ui_icon_button_ex(context, ui, close_rect, TA_UI_ICON_CLOSE,
        TA_UI_BUTTON_GHOST, 0, close_id, "Close") & TA_RES_ACTIVE) {
      dismiss = 1;
      pointer_dismiss = context->focus_visible == 0;
    }
  }
  context->ui_modal_body_focus_start = context->focus_order_count;

  if (!(config->flags & TA_UI_MODAL_NO_ESCAPE) &&
      (context->key_pressed & TA_KEY_ESCAPE)) {
    dismiss = 1;
    pointer_dismiss = 0;
  }
  if ((config->flags & TA_UI_MODAL_DISMISS_OUTSIDE) &&
      (context->mouse_pressed & TA_MOUSE_LEFT) &&
      !modal_point_in_rect(card, context->mouse_pos)) {
    dismiss = 1;
    pointer_dismiss = 1;
  }

  if (dismiss) {
    if (context->ui_modal_accessibility_open) {
      ta_accessibility_close_group(context);
      context->ui_modal_accessibility_open = 0;
    }
    if (container) { container->open = 0; }
    ta_end_window(context);
    modal_restore_focus(context, pointer_dismiss);
    return 0;
  }
  return 1;
}

void ta_ui_modal_dismiss(ta_Context *context) {
  if (context && context->ui_modal_owner) {
    context->ui_modal_dismiss_requested = 1;
  }
}

void ta_ui_modal_end(ta_Context *context) {
  ta_Container *window_container;
  int dismiss;
  int pointer_dismiss;
  if (!context) { return; }
  if (context->ui_modal_first_frame) {
    if (context->focus == 0) {
      int start = context->ui_modal_body_focus_start;
      if (start < context->focus_scope_start) {
        start = context->focus_scope_start;
      }
      if (start < context->focus_order_count) {
        ta_set_focus(context, context->focus_order[start]);
      } else if (context->focus_order_count > context->focus_scope_start) {
        ta_set_focus(context, context->focus_order[context->focus_scope_start]);
      }
    }
    context->ui_modal_first_frame = 0;
  }
  if (context->ui_modal_accessibility_open) {
    ta_accessibility_close_group(context);
    context->ui_modal_accessibility_open = 0;
  }
  context->ui_modal_active = 0;
  window_container = context->ui_modal_container;
  dismiss = context->ui_modal_dismiss_requested;
  pointer_dismiss = context->focus_visible == 0;
  ta_end_window(context);
  if (dismiss) {
    if (window_container) { window_container->open = 0; }
    modal_restore_focus(context, pointer_dismiss);
  }
}
