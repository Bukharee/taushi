/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"

static ta_Rect select_popup_rect(const ta_UiTheme *t, ta_Rect anchor,
  int count)
{
  int item_height = t->control_sm;
  int height = count * item_height + t->pad_x * 2;
  return ta_rect(anchor.x, anchor.y + anchor.h + 2, anchor.w, height);
}

static void select_close_popup(ta_Context *ctx, ta_Id id)
{
  ta_Container *popup;
  ta_push_id(ctx, &id, (int) sizeof(id));
  popup = ta_get_container(ctx, "!select");
  ta_pop_id(ctx);
  if (popup) { popup->open = 0; }
  if (ctx->ui_popup_owner == id) {
    ctx->ui_popup_owner = 0;
    /* Keep underlying input blocked until the frame ends. */
    ctx->popup_modal = 1;
  }
}

static void select_draw_control(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, ta_Id id)
{
  const ta_UiTheme *t = ui->theme;
  int focus = ctx->focus == id;
  int hover = ctx->hover == id;
  ta_Color fill = hover ? t->input_hover : t->input;
  ta_Color border = t->border;
  int icon_size = t->icon_size - 2;
  ta_Rect icon_rect = ta_rect(rect.x + rect.w - t->pad_x - icon_size,
    rect.y + (rect.h - icon_size) / 2, icon_size, icon_size);
  ta_Rect label_rect = tui_inset(rect, t->pad_x);
  label_rect.w -= icon_size + 4;
  if (focus && t->focus_width > 0) {
    ta_ui_focus_outline(ctx, rect, t->focus_width, t->focus_ring);
  }
  ta_ui_frame(ctx, ui, rect, fill, border, (float) t->radius_md,
    t->border_width);
  ta_ui_label(ctx, ui, ui->fonts.body, label_rect, label ? label : "",
    t->text, TA_UI_TEXT_LEFT);
  ta_ui_icon(ctx, ui, TA_UI_ICON_CHEVRON_DOWN, icon_rect, t->text_muted);
}

int ta_ui_select(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int count, int *selected, ta_Id id)
{
  const ta_UiTheme *t;
  int interactive;
  int focus;
  int changed = 0;
  int opened = 0;
  int i;
  if (!ctx || !ui || !ui->theme || !labels || count <= 0 || !selected ||
      !id) {
    return 0;
  }
  t = ui->theme;
  interactive = 1;
  if (*selected < 0) { *selected = 0; }
  if (*selected >= count) { *selected = count - 1; }
  ta_update_control(ctx, id, rect,
    TA_OPT_FOCUSABLE |
    (ctx->ui_popup_owner == id ? TA_OPT_POPUP_CHILD : 0));
  focus = ctx->focus == id;

  if (ctx->ui_popup_owner == id) {
    ctx->ui_popup_frame = ctx->frame;
    ctx->popup_modal = 1;
    if ((ctx->key_pressed & TA_KEY_ESCAPE) ||
        (ctx->key_pressed & TA_KEY_RETURN) ||
        (ctx->key_released & TA_KEY_SPACE)) {
      select_close_popup(ctx, id);
    } else {
      if (ctx->key_pressed & TA_KEY_UP) {
        *selected = (*selected + count - 1) % count;
        changed = 1;
      }
      if (ctx->key_pressed & TA_KEY_DOWN) {
        *selected = (*selected + 1) % count;
        changed = 1;
      }
    }
  }

  if (interactive &&
      (((ctx->mouse_released & TA_MOUSE_LEFT) &&
         ctx->mouse_pressed_id == id && ta_mouse_over(ctx, rect)) ||
       (focus && ((ctx->key_released & TA_KEY_SPACE) ||
         (ctx->key_pressed & TA_KEY_RETURN))))) {
    if (ctx->ui_popup_owner == id) {
      select_close_popup(ctx, id);
    } else {
      ta_Rect popup_rect = select_popup_rect(t, rect, count);
      ta_push_id(ctx, &id, (int) sizeof(id));
      ta_open_popup_at(ctx, "!select", popup_rect);
      ta_pop_id(ctx);
      ctx->ui_popup_owner = id;
      ctx->ui_popup_frame = ctx->frame;
      ctx->popup_modal = 1;
      opened = 1;
    }
  }

  select_draw_control(ctx, ui, rect,
    *selected >= 0 && *selected < count ? labels[*selected] : "", id);

  if (ctx->ui_popup_owner == id && !opened) {
    ta_Rect popup_rect = select_popup_rect(t, rect, count);
    int open;
    ta_push_id(ctx, &id, (int) sizeof(id));
    open = ta_begin_popup_at(ctx, "!select", popup_rect);
    ta_pop_id(ctx);
    if (!open) {
      ctx->ui_popup_owner = 0;
      ctx->popup_modal = 0;
    } else {
      ta_Container *popup = ta_get_current_container(ctx);
      int width = -1;
      ctx->popup_modal = 1;
      ta_layout_row(ctx, 1, &width, t->control_sm);
      for (i = 0; i < count; i++) {
        ta_Rect item = ta_layout_next(ctx);
        ta_Id item_id = ta_get_id(ctx, labels[i], (int) strlen(labels[i]));
        int item_hover;
        ta_update_control(ctx, item_id, item, TA_OPT_POPUP_CHILD);
        item_hover = ctx->hover == item_id;
        if (i == *selected) {
          ta_ui_round_rect(ctx, tui_inset(item, 1),
            (float) t->radius_xs, t->surface_pressed);
        } else if (item_hover) {
          ta_ui_round_rect(ctx, tui_inset(item, 1),
            (float) t->radius_xs, t->surface_hover);
        }
        {
          ta_Rect lr = tui_inset(item, t->pad_x / 2);
          ta_ui_label(ctx, ui, ui->fonts.body, lr, labels[i],
            i == *selected ? t->text : t->text_muted, TA_UI_TEXT_LEFT);
        }
        if ((ctx->mouse_released & TA_MOUSE_LEFT) &&
            ctx->mouse_pressed_id == item_id && ta_mouse_over(ctx, item)) {
          *selected = i;
          changed = 1;
          popup->open = 0;
          ctx->ui_popup_owner = 0;
          /* The modal flag clears at ta_end after the rest of this frame. */
          ctx->popup_modal = 1;
        }
      }
      ta_end_window(ctx);
    }
  }

  return changed;
}
