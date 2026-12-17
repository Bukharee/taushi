/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_ui_internal.h"

/*
** A menu is one popup root that draws a chain of panels: the root list below
** its opener, then each open submenu beside the row that owns it. The deepest
** panel is the active one; the panels above it highlight the expanded row.
** Keeping every panel inside one root means the core's outside-click rule and
** z-order do the right thing, and the root's rect is the panel union.
*/

typedef struct {
  int open_level;    /* -1, or the level whose active row's submenu opens */
  int open_row;
  int truncate_to;   /* -1, or the new visible level count */
  int focus_row;     /* row to focus after truncating; -1 uses the path */
  int committed;
  int from_pointer;
  int value;
} ta_MenuRequests;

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

/* Keep the active row of the deepest level inside the visible window. */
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

static int menu_row_has_submenu(const ta_UiMenuItem *item)
{
  return item->submenu != NULL && item->submenu_count > 0;
}

/* Walk the open path to the item list at `level`. */
static const ta_UiMenuItem *menu_level_items(const ta_UiMenuItem *root,
  int root_count, const int *path, int level, int *count_out)
{
  const ta_UiMenuItem *items = root;
  int count = root_count;
  int depth;
  for (depth = 0; depth < level; depth++) {
    int row = path[depth];
    if (!items || row < 0 || row >= count ||
        !menu_row_has_submenu(&items[row])) {
      return NULL;
    }
    count = items[row].submenu_count;
    items = items[row].submenu;
  }
  *count_out = count;
  return items;
}

/* Resolve the item lists for every open level, truncating levels whose data
** disappeared. Returns 0 when the root list itself is unusable. */
static int menu_resolve_chain(ta_Context *ctx, const ta_UiMenuItem *items,
  int count, const ta_UiMenuItem **level_items, int *level_counts)
{
  int level;
  int levels = ctx->ui_menu_levels;
  if (levels > TA_MENU_DEPTH) { levels = TA_MENU_DEPTH; }
  for (level = 0; level < levels; level++) {
    const ta_UiMenuItem *list = menu_level_items(items, count,
      ctx->ui_menu_path, level, &level_counts[level]);
    if (!list || level_counts[level] <= 0) {
      if (level == 0) { return 0; }
      levels = level;
      break;
    }
    level_items[level] = list;
  }
  ctx->ui_menu_levels = levels;
  return levels;
}

static int menu_panel_width(ta_Context *ctx, const ta_Ui *ui,
  const ta_UiMenuItem *items, int count, int minimum)
{
  const ta_UiTheme *theme = ui->theme;
  int width = minimum;
  int i;
  for (i = 0; i < count; i++) {
    int row_width = ctx->text_width(ui->fonts.body, items[i].label,
      (int) strlen(items[i].label)) + theme->pad_x * 2;
    if (menu_row_has_submenu(&items[i])) {
      row_width += theme->icon_size + theme->pad_x;
    }
    if (row_width > width) { width = row_width; }
  }
  return width;
}

static int menu_panel_height(ta_Context *ctx, const ta_Ui *ui, int count)
{
  const ta_UiTheme *theme = ui->theme;
  return menu_visible_rows(ctx, theme, count) * theme->control_sm +
    theme->pad_y * 2;
}

/* Shift a side panel into the viewport. Unlike ta_clamp_popup_rect() this
** never flips above an anchor: a submenu is always beside its parent row, so
** only the bounds matter. */
static ta_Rect menu_clamp_panel(ta_Context *ctx, ta_Rect panel)
{
  ta_Rect bounds = ta_get_screen_bounds(ctx);
  if (bounds.w <= 0 || bounds.h <= 0) { return panel; }
  if (panel.w > bounds.w) { panel.w = bounds.w; }
  if (panel.x + panel.w > bounds.x + bounds.w) {
    panel.x = bounds.x + bounds.w - panel.w;
  }
  if (panel.x < bounds.x) { panel.x = bounds.x; }
  if (panel.h > bounds.h) { panel.h = bounds.h; }
  if (panel.y + panel.h > bounds.y + bounds.h) {
    panel.y = bounds.y + bounds.h - panel.h;
  }
  if (panel.y < bounds.y) { panel.y = bounds.y; }
  return panel;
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

static void menu_reset_open_state(ta_Context *ctx)
{
  int i;
  ctx->ui_menu_levels = 1;
  ctx->ui_menu_active = 0;
  ctx->ui_menu_scroll = 0;
  for (i = 0; i < TA_MENU_DEPTH; i++) {
    ctx->ui_menu_path[i] = 0;
    ctx->ui_menu_parent_scroll[i] = 0;
  }
  ctx->ui_menu_hover_id = 0;
  ctx->ui_menu_hover_frame = 0;
  ctx->ui_menu_opened_frame = ctx->frame;
}

/* Open the submenu of `row` at `level`, remembering that level's scroll. */
static void menu_open_child(ta_Context *ctx, int level, int row)
{
  if (level + 1 >= TA_MENU_DEPTH) { return; }
  if (ctx->ui_menu_levels == level + 2 &&
      ctx->ui_menu_path[level] == row) {
    return;
  }
  ctx->ui_menu_parent_scroll[level] =
    (level == ctx->ui_menu_levels - 1)
      ? ctx->ui_menu_scroll
      : ctx->ui_menu_parent_scroll[level];
  ctx->ui_menu_path[level] = row;
  ctx->ui_menu_levels = level + 2;
  ctx->ui_menu_active = 0;
  ctx->ui_menu_scroll = 0;
}

/* Close levels above `new_levels` and place focus on the deepest remaining
** row. A negative `focus_row` uses the expanded path entry. */
static void menu_focus_level(ta_Context *ctx, int new_levels, int focus_row)
{
  if (new_levels < 1) { new_levels = 1; }
  if (new_levels > ctx->ui_menu_levels) {
    new_levels = ctx->ui_menu_levels;
  }
  if (new_levels < ctx->ui_menu_levels) {
    ctx->ui_menu_levels = new_levels;
    ctx->ui_menu_scroll = ctx->ui_menu_parent_scroll[new_levels - 1];
    ctx->ui_menu_active = focus_row >= 0
      ? focus_row
      : ctx->ui_menu_path[new_levels - 1];
  } else if (focus_row >= 0) {
    ctx->ui_menu_active = focus_row;
  }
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
  ctx->ui_menu_levels = 0;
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
      theme->focus_width, theme->focus_ring);
  }
  ta_ui_frame(ctx, ui, rect, fill, border, (float) theme->radius_md,
    theme->border_width);
  ta_ui_label(ctx, ui, ui->fonts.body, label_rect, label, theme->text,
    TA_UI_TEXT_LEFT);
  ta_ui_icon(ctx, ui, TA_UI_ICON_CHEVRON_DOWN, icon_rect, theme->text_muted);
}

/* Draw one panel's rows. The deepest panel owns the pointer and keyboard;
** panels above only report pointer transitions that open or close levels. */
static void menu_draw_level(ta_Context *ctx, const ta_Ui *ui,
  const ta_UiMenuItem *items, int count, ta_Rect panel, int level,
  int first, int is_deepest, int pointer_in_deepest,
  ta_MenuRequests *requests, ta_Id *active_item_id)
{
  const ta_UiTheme *theme = ui->theme;
  int mouse_moved = ctx->mouse_delta.x != 0 || ctx->mouse_delta.y != 0;
  int rows = menu_visible_rows(ctx, theme, count);
  int last = first + rows;
  int i;
  if (last > count) { last = count; }
  for (i = first; i < last; i++) {
    ta_Rect item = menu_item_rect(panel, theme, i - first);
    ta_Id item_id;
    int hover;
    int hover_entered = 0;
    int item_requested;
    int has_submenu = menu_row_has_submenu(&items[i]);
    int expanded = is_deepest ? 0 : ctx->ui_menu_path[level] == i;
    ta_Color text = (is_deepest ? i == ctx->ui_menu_active : expanded)
      ? theme->text : theme->text_muted;
    ta_push_id(ctx, &level, (int) sizeof(level));
    ta_push_id(ctx, &i, (int) sizeof(i));
    item_id = ta_get_id(ctx, items[i].label, (int) strlen(items[i].label));
    ta_pop_id(ctx);
    ta_pop_id(ctx);
    ta_update_control(ctx, item_id, item, TA_OPT_POPUP_CHILD);
    hover = ctx->hover == item_id;
    if (hover) {
      hover_entered = ctx->ui_menu_hover_id != item_id ||
        ctx->ui_menu_hover_frame + 1 < ctx->frame;
      if (ctx->ui_menu_opened_frame >= ctx->frame) { hover_entered = 0; }
      ctx->ui_menu_hover_id = item_id;
      ctx->ui_menu_hover_frame = ctx->frame;
      ta_set_cursor(ctx, TA_CURSOR_HAND);
    }
    item_requested = ta_accessibility_consume_press(ctx, item_id);
    if (is_deepest ? i == ctx->ui_menu_active : expanded) {
      ta_ui_round_rect(ctx, tui_inset(item, 1), (float) theme->radius_xs,
        theme->surface_pressed);
    } else if (hover) {
      ta_ui_round_rect(ctx, tui_inset(item, 1), (float) theme->radius_xs,
        theme->surface_hover);
    }
    {
      ta_Rect label_rect = tui_inset(item, theme->pad_x / 2);
      if (has_submenu) {
        label_rect.w -= theme->icon_size + theme->pad_x / 2;
      }
      ta_ui_label(ctx, ui, ui->fonts.body, label_rect, items[i].label, text,
        TA_UI_TEXT_LEFT);
    }
    if (has_submenu) {
      int icon_size = theme->icon_size - 4;
      ta_Rect icon_rect = ta_rect(item.x + item.w - theme->pad_x / 2 - icon_size,
        item.y + (item.h - icon_size) / 2, icon_size, icon_size);
      ta_ui_icon(ctx, ui, TA_UI_ICON_CHEVRON_RIGHT, icon_rect, text);
    }
    if (is_deepest && i == ctx->ui_menu_active && active_item_id) {
      *active_item_id = item_id;
    }
    {
      ta_AccessibilityNode *node = ta_accessibility_register(ctx, item_id,
        TA_ACCESSIBILITY_ROLE_OPTION, item, items[i].label, NULL);
      if (node) {
        node->is_focused = is_deepest ? i == ctx->ui_menu_active : expanded;
        node->is_selected = is_deepest ? i == ctx->ui_menu_active : expanded;
        node->is_expanded = has_submenu ? expanded : 0;
        node->has_popup = has_submenu;
        node->position_in_set = i + 1;
        node->size_of_set = count;
      }
    }
    if (item_requested) {
      if (has_submenu) {
        requests->open_level = level;
        requests->open_row = i;
      } else if (is_deepest) {
        requests->committed = 1;
        requests->value = items[i].value;
        return;
      } else {
        requests->truncate_to = level + 1;
        requests->focus_row = i;
      }
    }
    if (!hover) { continue; }
    if (!is_deepest) {
      /* A pointer over the deepest panel owns the interaction; a parent row
      ** underneath it must not steal the focus. Only pointer motion or
      ** entering the row follows it, so a stationary pointer cannot fight
      ** keyboard navigation. */
      if (pointer_in_deepest) { continue; }
      if (mouse_moved || hover_entered) {
        if (has_submenu) {
          requests->open_level = level;
          requests->open_row = i;
        } else {
          requests->truncate_to = level + 1;
          requests->focus_row = i;
        }
      }
      continue;
    }
    if (mouse_moved) { ctx->ui_menu_active = i; }
    if (has_submenu && hover && (mouse_moved || hover_entered)) {
      requests->open_level = level;
      requests->open_row = i;
    }
    if (ta_control_released(ctx, item_id, item)) {
      requests->from_pointer = 1;
      if (has_submenu) {
        requests->open_level = level;
        requests->open_row = i;
      } else {
        requests->committed = 1;
        requests->value = items[i].value;
      }
      return;
    }
  }
}

int ta_ui_menu(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, const ta_UiMenuItem *items, int count, int *chosen,
  ta_Id id)
{
  int was_open;
  int result = 0;
  int opened = 0;
  int activation_requested;
  int i;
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
  activation_requested = ta_accessibility_consume_press(ctx, id);

  if (was_open) {
    const ta_UiMenuItem *level_items[TA_MENU_DEPTH];
    int level_counts[TA_MENU_DEPTH];
    int levels = menu_resolve_chain(ctx, items, count, level_items,
      level_counts);
    int pointer_on_opener = (ctx->mouse_pressed & TA_MOUSE_LEFT) &&
      menu_pointer_on(rect, ctx->mouse_pos);
    int deepest;
    ctx->ui_popup_frame = ctx->frame;
    ctx->popup_modal = 1;
    if (levels == 0) {
      menu_close_popup(ctx, id);
      was_open = 0;
    } else {
      deepest = ctx->ui_menu_levels - 1;
      if (ctx->ui_menu_active < 0) { ctx->ui_menu_active = 0; }
      if (ctx->ui_menu_active >= level_counts[deepest]) {
        ctx->ui_menu_active = level_counts[deepest] - 1;
      }
      if (pointer_on_opener || activation_requested) {
        menu_close_popup(ctx, id);
        if (pointer_on_opener) { ctx->focus_visible = 0; }
        was_open = 0;
      } else if (ctx->key_pressed & TA_KEY_ESCAPE) {
        /* Escape unwinds one level at a time and only closes the whole menu
        ** when the root list is the deepest open level. */
        if (ctx->ui_menu_levels > 1) {
          menu_focus_level(ctx, ctx->ui_menu_levels - 1, -1);
        } else {
          menu_close_popup(ctx, id);
          was_open = 0;
        }
      } else {
        if ((ctx->key_pressed & TA_KEY_LEFT) && ctx->ui_menu_levels > 1) {
          menu_focus_level(ctx, ctx->ui_menu_levels - 1, -1);
        }
        deepest = ctx->ui_menu_levels - 1;
        if (ctx->key_pressed & TA_KEY_RIGHT) {
          if (menu_row_has_submenu(&level_items[deepest]
              [ctx->ui_menu_active])) {
            menu_open_child(ctx, deepest, ctx->ui_menu_active);
          }
        } else if (ctx->key_pressed & TA_KEY_RETURN) {
          if (menu_row_has_submenu(&level_items[deepest]
              [ctx->ui_menu_active])) {
            menu_open_child(ctx, deepest, ctx->ui_menu_active);
          } else {
            if (chosen) {
              *chosen = level_items[deepest][ctx->ui_menu_active].value;
            }
            result = 1;
            menu_close_popup(ctx, id);
            was_open = 0;
          }
        }
        if (was_open) {
          if (ctx->key_pressed & TA_KEY_UP) {
            ctx->ui_menu_active = (ctx->ui_menu_active +
              level_counts[deepest] - 1) % level_counts[deepest];
          }
          if (ctx->key_pressed & TA_KEY_DOWN) {
            ctx->ui_menu_active =
              (ctx->ui_menu_active + 1) % level_counts[deepest];
          }
          if (ctx->key_pressed & TA_KEY_HOME) { ctx->ui_menu_active = 0; }
          if (ctx->key_pressed & TA_KEY_END) {
            ctx->ui_menu_active = level_counts[deepest] - 1;
          }
          menu_type_ahead(ctx, level_items[deepest], level_counts[deepest]);
        }
      }
    }
  } else {
    int focus = ctx->focus == id;
    int pointer_open = (ctx->mouse_pressed & TA_MOUSE_LEFT) &&
      ctx->mouse_pressed_id == id && ta_mouse_over(ctx, rect);
    int keyboard_open = focus && !ctx->popup_modal &&
      ((ctx->key_pressed & TA_KEY_RETURN) ||
       (ctx->key_pressed & TA_KEY_SPACE));
    if (pointer_open || keyboard_open || activation_requested) {
      menu_reset_open_state(ctx);
      tui_type_ahead_reset(ctx);
      ctx->ui_popup_owner = id;
      ctx->ui_popup_frame = ctx->frame;
      ctx->popup_modal = 1;
      opened = 1;
    }
  }

  menu_draw_opener(ctx, ui, rect, label, id, ctx->ui_popup_owner == id);
  {
    ta_AccessibilityNode *node = ta_accessibility_register(ctx, id,
      TA_ACCESSIBILITY_ROLE_POPUP_BUTTON, rect, label, NULL);
    if (node) {
      node->is_focused = ctx->focus == id;
      node->has_popup = 1;
      node->is_expanded = ctx->ui_popup_owner == id;
    }
  }

  if (ctx->ui_popup_owner == id) {
    const ta_UiTheme *theme = ui->theme;
    const ta_UiMenuItem *level_items[TA_MENU_DEPTH];
    int level_counts[TA_MENU_DEPTH];
    int scroll[TA_MENU_DEPTH];
    ta_Rect panel[TA_MENU_DEPTH];
    int levels = menu_resolve_chain(ctx, items, count, level_items,
      level_counts);
    int deepest;
    int level;
    int open;
    ta_MenuRequests requests;
    ta_Rect union_rect;
    if (levels == 0) {
      menu_close_popup(ctx, id);
      return result;
    }
    deepest = levels - 1;
    for (level = 0; level <= deepest; level++) {
      scroll[level] = (level == deepest) ? ctx->ui_menu_scroll
        : ctx->ui_menu_parent_scroll[level];
    }
    menu_sync_scroll(ctx, theme, level_counts[deepest]);
    scroll[deepest] = ctx->ui_menu_scroll;

    /* Root panel under the opener; each child panel beside its parent row. */
    panel[0] = ta_rect(rect.x, rect.y + rect.h + 2,
      menu_panel_width(ctx, ui, level_items[0], level_counts[0], rect.w),
      menu_panel_height(ctx, ui, level_counts[0]));
    panel[0] = ta_clamp_popup_rect(ctx, panel[0], rect);
    for (level = 1; level <= deepest; level++) {
      int parent_slot = ctx->ui_menu_path[level - 1] - scroll[level - 1];
      int parent_rows = menu_visible_rows(ctx, theme, level_counts[level - 1]);
      int width = menu_panel_width(ctx, ui, level_items[level],
        level_counts[level], 0);
      int height = menu_panel_height(ctx, ui, level_counts[level]);
      ta_Rect parent_row;
      ta_Rect bounds = ta_get_screen_bounds(ctx);
      int x;
      if (parent_slot < 0) { parent_slot = 0; }
      if (parent_slot >= parent_rows) { parent_slot = parent_rows - 1; }
      parent_row = menu_item_rect(panel[level - 1], theme, parent_slot);
      x = panel[level - 1].x + panel[level - 1].w + 2;
      if (bounds.w > 0 && x + width > bounds.x + bounds.w) {
        int left = panel[level - 1].x - width - 2;
        if (left >= bounds.x) { x = left; }
      }
      panel[level] = menu_clamp_panel(ctx, ta_rect(x, parent_row.y, width,
        height));
    }

    union_rect = panel[0];
    for (level = 1; level <= deepest; level++) {
      int x0 = ta_min(union_rect.x, panel[level].x);
      int y0 = ta_min(union_rect.y, panel[level].y);
      int x1 = ta_max(union_rect.x + union_rect.w, panel[level].x +
        panel[level].w);
      int y1 = ta_max(union_rect.y + union_rect.h, panel[level].y +
        panel[level].h);
      union_rect = ta_rect(x0, y0, x1 - x0, y1 - y0);
    }

    memset(&requests, 0, sizeof(requests));
    requests.open_level = -1;
    requests.truncate_to = -1;
    requests.focus_row = -1;

    ta_push_id(ctx, &id, (int) sizeof(id));
    if (opened) { ta_open_popup_at(ctx, "!menu", union_rect); }
    open = ta_begin_popup_at_ex(ctx, "!menu", union_rect, TA_OPT_NOFRAME);
    ta_pop_id(ctx);
    if (!open) {
      ctx->ui_popup_owner = 0;
      ctx->popup_modal = 1;
      ctx->ui_menu_levels = 0;
      ta_set_focus(ctx, id);
      return result;
    }
    ctx->ui_popup_frame = ctx->frame;
    ctx->popup_modal = 1;
    ta_AccessibilityNode *list_node = ta_accessibility_open_group(ctx,
      tui_accessibility_group_id(ctx, id, "!menu-list"),
      TA_ACCESSIBILITY_ROLE_LIST, union_rect, label[0] ? label : NULL);
    {
      int pointer_in_deepest = menu_pointer_on(panel[deepest], ctx->mouse_pos);
      ta_Id active_item_id = 0;
      for (level = 0; level <= deepest; level++) {
        ta_ui_shadow(ctx, ui, panel[level], (float) theme->radius_md);
        ta_ui_frame(ctx, ui, panel[level], theme->surface_raised,
          theme->border, (float) theme->radius_md, theme->border_width);
        menu_draw_level(ctx, ui, level_items[level], level_counts[level],
          panel[level], level, scroll[level], level == deepest,
          pointer_in_deepest, &requests, &active_item_id);
      }
      if (list_node) {
        list_node->has_active_descendant = 1;
        list_node->active_descendant = active_item_id;
      }
    }
    ta_accessibility_close_group(ctx);
    ta_end_window(ctx);
    if (requests.committed) {
      if (chosen) { *chosen = requests.value; }
      result = 1;
      menu_close_popup(ctx, id);
      if (requests.from_pointer) { ctx->focus_visible = 0; }
    } else if (requests.open_level >= 0) {
      menu_open_child(ctx, requests.open_level, requests.open_row);
    } else if (requests.truncate_to >= 0) {
      menu_focus_level(ctx, requests.truncate_to, requests.focus_row);
    }
  }
  return result;
}
