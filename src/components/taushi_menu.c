/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"

static int menu_pointer_on(ta_Rect rect, ta_Vec2 pointer)
{
  return pointer.x >= rect.x && pointer.x < rect.x + rect.w &&
    pointer.y >= rect.y && pointer.y < rect.y + rect.h;
}

/* `slot` is the row's position within the visible window, not its index in
** the caller's item array. */
static ta_Rect menu_item_rect(ta_Rect popup, const ta_UiTheme *theme,
  int slot)
{
  return ta_rect(popup.x + theme->pad_x,
    popup.y + theme->pad_y + slot * theme->control_sm,
    popup.w - theme->pad_x * 2, theme->control_sm);
}

/* How many rows fit on screen. Without a viewport every row is shown. */
static int menu_visible_rows(ta_Context *ctx, const ta_UiTheme *theme,
  int count)
{
  ta_Rect bounds = ta_get_screen_bounds(ctx);
  int rows;
  if (bounds.h <= 0 || theme->control_sm <= 0) { return count; }
  rows = (bounds.h - theme->pad_y * 2) / theme->control_sm;
  if (rows < 1) { rows = 1; }
  if (rows > count) { rows = count; }
  return rows;
}

/* Keep the active row inside the visible window. Idempotent. */
static void menu_sync_scroll(ta_Context *ctx, const ta_UiTheme *theme,
  int count)
{
  int rows = menu_visible_rows(ctx, theme, count);
  int active = ctx->ui_menu_active;
  int scroll = ctx->ui_menu_scroll;
  if (rows >= count) {
    ctx->ui_menu_scroll = 0;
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
  ctx->ui_menu_scroll = scroll;
}

static ta_Rect menu_popup_rect(ta_Context *ctx, const ta_Ui *ui,
  ta_Rect anchor, const ta_UiMenuItem *items, int count)
{
  const ta_UiTheme *theme = ui->theme;
  int width = anchor.w;
  int rows = menu_visible_rows(ctx, theme, count);
  int i;
  for (i = 0; i < count; i++) {
    int label_width = ctx->text_width(ui->fonts.body, items[i].label,
      (int) strlen(items[i].label));
    if (label_width + theme->pad_x * 2 > width) {
      width = label_width + theme->pad_x * 2;
    }
  }
  return ta_clamp_popup_rect(ctx, ta_rect(anchor.x, anchor.y + anchor.h + 2,
    width, rows * theme->control_sm + theme->pad_y * 2), anchor);
}

static void menu_type_ahead(ta_Context *ctx, const ta_UiMenuItem *items,
  int count)
{
  const char *prefix = tui_type_ahead_prefix(ctx);
  int i;
  if (!prefix[0]) { return; }
  for (i = 0; i < count; i++) {
    if (tui_label_starts_with(items[i].label, prefix)) {
      ctx->ui_menu_active = i;
      return;
    }
  }
  /* No row matches: keep the active row and start the prefix over. */
  tui_type_ahead_reset(ctx);
}

static void menu_close_popup(ta_Context *ctx, ta_Id id)
{
  ta_Container *popup;
  ta_push_id(ctx, &id, (int) sizeof(id));
  popup = ta_get_container(ctx, "!menu");
  ta_pop_id(ctx);
  if (popup) { popup->open = 0; }
  if (ctx->ui_popup_owner == id) {
    ctx->ui_popup_owner = 0;
    /* Keep underlying input blocked until the frame ends. */
    ctx->popup_modal = 1;
    ta_set_focus(ctx, id);
  }
  ctx->ui_menu_scroll = 0;
  tui_type_ahead_reset(ctx);
}

static void menu_draw_opener(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, ta_Id id, int is_open)
{
  const ta_UiTheme *theme = ui->theme;
  int focus = ctx->focus == id;
  int hover = ctx->hover == id;
  int icon_size = theme->icon_size - 2;
  ta_Color fill = theme->surface_raised;
  ta_Color border = theme->border;
  ta_Rect icon_rect = ta_rect(rect.x + rect.w - theme->pad_x - icon_size,
    rect.y + (rect.h - icon_size) / 2, icon_size, icon_size);
  ta_Rect label_rect = tui_inset(rect, theme->pad_x);
  label_rect.w -= icon_size + 4;
  if (is_open) {
    fill = theme->surface_pressed;
    border = theme->border_strong;
  } else if (hover) {
    fill = theme->surface_hover;
    border = theme->border_strong;
  }
  if (focus && ctx->focus_visible && theme->focus_width > 0) {
    ta_ui_focus_outline(ctx, rect, (float) theme->radius_md,
      theme->focus_width, theme->border_strong);
  }
  ta_ui_frame(ctx, ui, rect, fill, border, (float) theme->radius_md,
    theme->border_width);
  ta_ui_label(ctx, ui, ui->fonts.body, label_rect, label, theme->text,
    TA_UI_TEXT_LEFT);
  ta_ui_icon(ctx, ui, TA_UI_ICON_CHEVRON_DOWN, icon_rect, theme->text_muted);
}

static int menu_draw_popup(ta_Context *ctx, const ta_Ui *ui,
  const ta_UiMenuItem *items, int count, int *chosen)
{
  const ta_UiTheme *theme = ui->theme;
  ta_Container *container = ta_get_current_container(ctx);
  ta_Rect popup = container->rect;
  int mouse_moved = ctx->mouse_delta.x != 0 || ctx->mouse_delta.y != 0;
  int committed = 0;
  int rows = menu_visible_rows(ctx, theme, count);
  int first = ctx->ui_menu_scroll;
  int last = first + rows;
  int i;
  if (last > count) { last = count; }
  if (mouse_moved) {
    for (i = first; i < last; i++) {
      if (menu_pointer_on(menu_item_rect(popup, theme, i - first),
          ctx->mouse_pos)) {
        ctx->ui_menu_active = i;
        break;
      }
    }
  }
  for (i = first; i < last; i++) {
    ta_Rect item = menu_item_rect(popup, theme, i - first);
    ta_Id item_id;
    int hover;
    ta_Color text = i == ctx->ui_menu_active ? theme->text : theme->text_muted;
    ta_push_id(ctx, &i, (int) sizeof(i));
    item_id = ta_get_id(ctx, items[i].label, (int) strlen(items[i].label));
    ta_pop_id(ctx);
    ta_update_control(ctx, item_id, item, TA_OPT_POPUP_CHILD);
    hover = ctx->hover == item_id;
    if (i == ctx->ui_menu_active) {
      ta_ui_round_rect(ctx, tui_inset(item, 1), (float) theme->radius_xs,
        theme->surface_pressed);
    } else if (hover) {
      ta_ui_round_rect(ctx, tui_inset(item, 1), (float) theme->radius_xs,
        theme->surface_hover);
    }
    {
      ta_Rect label_rect = tui_inset(item, theme->pad_x / 2);
      ta_ui_label(ctx, ui, ui->fonts.body, label_rect, items[i].label, text,
        TA_UI_TEXT_LEFT);
    }
    if ((ctx->mouse_released & TA_MOUSE_LEFT) &&
        ctx->mouse_pressed_id == item_id && hover) {
      if (chosen) { *chosen = items[i].value; }
      committed = 1;
    }
  }
  return committed;
}

int ta_ui_menu(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, const ta_UiMenuItem *items, int count, int *chosen,
  ta_Id id)
{
  int was_open;
  int result = 0;
  int opened = 0;
  int i;
  ta_Rect popup_rect;
  if (!ctx || !ui || !ui->theme || !items || count <= 0 || !id) {
    return 0;
  }
  for (i = 0; i < count; i++) {
    if (!items[i].label) { return 0; }
  }
  if (!label) { label = ""; }
  was_open = ctx->ui_popup_owner == id;
  ta_update_control(ctx, id, rect,
    TA_OPT_FOCUSABLE | (was_open ? TA_OPT_POPUP_CHILD : 0));

  if (was_open) {
    int pointer_on_opener = (ctx->mouse_pressed & TA_MOUSE_LEFT) &&
      menu_pointer_on(rect, ctx->mouse_pos);
    ctx->ui_popup_frame = ctx->frame;
    ctx->popup_modal = 1;
    if (ctx->ui_menu_active < 0) { ctx->ui_menu_active = 0; }
    if (ctx->ui_menu_active >= count) { ctx->ui_menu_active = count - 1; }
    if (pointer_on_opener || (ctx->key_pressed & TA_KEY_ESCAPE)) {
      menu_close_popup(ctx, id);
    } else {
      if (ctx->key_pressed & TA_KEY_UP) {
        ctx->ui_menu_active = (ctx->ui_menu_active + count - 1) % count;
      }
      if (ctx->key_pressed & TA_KEY_DOWN) {
        ctx->ui_menu_active = (ctx->ui_menu_active + 1) % count;
      }
      if (ctx->key_pressed & TA_KEY_HOME) { ctx->ui_menu_active = 0; }
      if (ctx->key_pressed & TA_KEY_END) {
        ctx->ui_menu_active = count - 1;
      }
      menu_type_ahead(ctx, items, count);
      if (ctx->key_pressed & TA_KEY_RETURN) {
        if (chosen) { *chosen = items[ctx->ui_menu_active].value; }
        result = 1;
        menu_close_popup(ctx, id);
      }
    }
  } else {
    int focus = ctx->focus == id;
    int pointer_open = (ctx->mouse_pressed & TA_MOUSE_LEFT) &&
      ctx->mouse_pressed_id == id && ta_mouse_over(ctx, rect);
    int keyboard_open = focus && !ctx->popup_modal &&
      ((ctx->key_pressed & TA_KEY_RETURN) ||
       (ctx->key_pressed & TA_KEY_SPACE));
    if (pointer_open || keyboard_open) {
      ctx->ui_menu_active = 0;
      ctx->ui_menu_scroll = 0;
      tui_type_ahead_reset(ctx);
      ctx->ui_popup_owner = id;
      ctx->ui_popup_frame = ctx->frame;
      ctx->popup_modal = 1;
      opened = 1;
    }
  }

  menu_draw_opener(ctx, ui, rect, label, id, ctx->ui_popup_owner == id);

  if (ctx->ui_popup_owner == id) {
    int open;
    menu_sync_scroll(ctx, ui->theme, count);
    popup_rect = menu_popup_rect(ctx, ui, rect, items, count);
    ta_push_id(ctx, &id, (int) sizeof(id));
    if (opened) { ta_open_popup_at(ctx, "!menu", popup_rect); }
    open = ta_begin_popup_at(ctx, "!menu", popup_rect);
    ta_pop_id(ctx);
    if (!open) {
      ctx->ui_popup_owner = 0;
      ctx->popup_modal = 1;
      ta_set_focus(ctx, id);
    } else {
      ctx->ui_popup_frame = ctx->frame;
      ctx->popup_modal = 1;
      if (menu_draw_popup(ctx, ui, items, count, chosen)) {
        result = 1;
      }
      ta_end_window(ctx);
      if (result) { menu_close_popup(ctx, id); }
    }
  }
  return result;
}
