/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <string.h>
#include "taushi.h"

enum {
  TA_ACCESSIBILITY_ACTION_PRESS = 1,
  TA_ACCESSIBILITY_ACTION_SET_VALUE,
  TA_ACCESSIBILITY_ACTION_INCREMENT,
  TA_ACCESSIBILITY_ACTION_DECREMENT
};

/*
** Copy a UTF-8 string into fixed storage without splitting a code point.
** Accessibility labels are display-only, so truncation is preferable to
** rejecting the node or allocating a larger buffer.
*/
static void copy_text(char *destination, int capacity, const char *source) {
  size_t length = 0;
  if (!destination || capacity <= 0) { return; }
  if (!source) {
    destination[0] = '\0';
    return;
  }
  while (length < (size_t) (capacity - 1) && source[length]) { length++; }
  if (source[length]) {
    while (length > 0 && ((unsigned char) source[length] & 0xc0u) == 0x80u) {
      length--;
    }
  }
  memcpy(destination, source, length);
  destination[length] = '\0';
}


/*
** Walk a node's ancestors. Used only when a node is re-registered, to reject a
** parent link that would make the node its own ancestor. The step bound keeps
** a pre-existing bad link from looping forever.
*/
static int parent_chain_contains(const ta_Context *context, int start,
  int target, int step_limit)
{
  int index = start;
  int steps = 0;
  while (index >= 0 && index < context->accessibility_node_count &&
      steps <= step_limit) {
    if (index == target) { return 1; }
    index = context->accessibility_nodes[index].parent;
    steps++;
  }
  return 0;
}


ta_AccessibilityNode* ta_accessibility_register(ta_Context *context, ta_Id id,
  int role, ta_Rect bounds, const char *label, const char *value)
{
  ta_AccessibilityNode *node = NULL;
  int node_index = -1;
  int index;
  if (!context || context->accessibility_suspended) { return NULL; }
  if (context->ui_modal_owner && !context->ui_modal_active) { return NULL; }
  for (index = 0; index < context->accessibility_node_count; index++) {
    if (context->accessibility_nodes[index].id == id) {
      node = &context->accessibility_nodes[index];
      node_index = index;
      break;
    }
  }
  if (!node) {
    if (context->accessibility_node_count >= TA_ACCESSIBILITY_NODE_CAPACITY) {
      context->accessibility_truncated = 1;
      return NULL;
    }
    node = &context->accessibility_nodes[context->accessibility_node_count++];
    node_index = (int) (node - context->accessibility_nodes);
    memset(node, 0, sizeof(*node));
  }
  node->id = id;
  node->role = role;
  node->bounds = bounds;
  copy_text(node->label, (int) sizeof(node->label), label);
  copy_text(node->value, (int) sizeof(node->value), value);
  node->is_focused = 0;
  node->is_disabled = 0;
  node->is_checked = 0;
  node->is_selected = 0;
  node->is_expanded = 0;
  node->has_numeric_value = 0;
  node->numeric_value = 0.0;
  node->numeric_minimum = 0.0;
  node->numeric_maximum = 0.0;
  node->parent = context->accessibility_parent;
  /*
  ** A re-registered container id can be opened inside its own descendant.
  ** Detaching it to the root keeps every node reachable instead of building a
  ** parent cycle that would make the whole subtree disappear from the roots.
  */
  if (node->parent >= 0 &&
      parent_chain_contains(context, node->parent, node_index,
        context->accessibility_node_count)) {
    node->parent = -1;
    context->accessibility_truncated = 1;
  }
  node->has_text_selection = 0;
  node->text_caret = 0;
  node->text_selection_start = 0;
  node->text_selection_end = 0;
  node->description[0] = '\0';
  node->has_numeric_step = 0;
  node->numeric_step = 0.0;
  node->is_read_only = 0;
  node->is_invalid = 0;
  node->is_required = 0;
  node->is_busy = 0;
  node->is_modal = 0;
  node->is_mixed = 0;
  node->has_popup = 0;
  node->live = TA_ACCESSIBILITY_LIVE_OFF;
  node->has_active_descendant = 0;
  node->active_descendant = 0;
  node->position_in_set = 0;
  node->size_of_set = 0;
  /*
  ** The focused text box already owns the authoritative caret and anchor.
  ** Publishing them here keeps every text field registration in sync,
  ** including the second registration some components perform after drawing.
  */
  if ((role == TA_ACCESSIBILITY_ROLE_TEXT_FIELD ||
      role == TA_ACCESSIBILITY_ROLE_SPIN_BUTTON ||
      role == TA_ACCESSIBILITY_ROLE_SEARCH_FIELD ||
      role == TA_ACCESSIBILITY_ROLE_MULTILINE_TEXT_FIELD) &&
      context->focus == id && context->textbox.id == id) {
    uint32_t cursor = context->textbox.cursor;
    uint32_t anchor = context->textbox.anchor;
    node->has_text_selection = 1;
    node->text_caret = (int) cursor;
    node->text_selection_start = (int) (anchor < cursor ? anchor : cursor);
    node->text_selection_end = (int) (anchor < cursor ? cursor : anchor);
  }
  return node;
}


int ta_accessibility_node_index(const ta_Context *context, ta_Id id) {
  int index;
  if (!context) { return -1; }
  for (index = 0; index < context->accessibility_node_count; index++) {
    if (context->accessibility_nodes[index].id == id) { return index; }
  }
  return -1;
}


ta_AccessibilityNode* ta_accessibility_open_group(ta_Context *context,
  ta_Id id, int role, ta_Rect bounds, const char *label)
{
  if (!context || context->accessibility_suspended) { return NULL; }
  if (context->ui_modal_owner && !context->ui_modal_active) { return NULL; }
  ta_AccessibilityNode *node;
  int outer_parent;
  int is_tracked = 0;
  if (!context) { return NULL; }
  outer_parent = context->accessibility_parent;
  node = ta_accessibility_register(context, id, role, bounds, label, NULL);
  if (context->accessibility_group_depth < TA_ACCESSIBILITY_GROUP_DEPTH) {
    context->accessibility_parent_stack[context->accessibility_group_depth++] =
      outer_parent;
    is_tracked = 1;
  } else {
    /* Keep the scope balanced even when the stack is full. The children stay
    ** under the deepest tracked parent, which is still reachable. */
    context->accessibility_group_overflow++;
    context->accessibility_truncated = 1;
  }
  if (node && is_tracked) {
    context->accessibility_parent =
      (int) (node - context->accessibility_nodes);
  }
  return node;
}


void ta_accessibility_close_group(ta_Context *context) {
  if (!context) { return; }
  if (context->accessibility_group_overflow > 0) {
    context->accessibility_group_overflow--;
    return;
  }
  if (context->accessibility_group_depth <= 0) {
    /* Unbalanced close: nothing to restore and nothing to corrupt. */
    return;
  }
  context->accessibility_parent =
    context->accessibility_parent_stack[--context->accessibility_group_depth];
}


int ta_accessibility_group_depth(const ta_Context *context) {
  return context ? context->accessibility_group_depth : 0;
}


int ta_accessibility_node_count(const ta_Context *context) {
  return context ? context->accessibility_node_count : 0;
}


const ta_AccessibilityNode* ta_accessibility_node_at(const ta_Context *context,
  int index)
{
  if (!context || index < 0 || index >= context->accessibility_node_count) {
    return NULL;
  }
  return &context->accessibility_nodes[index];
}


const ta_AccessibilityNode* ta_accessibility_find_node(const ta_Context *context,
  ta_Id id)
{
  int index;
  if (!context) { return NULL; }
  for (index = 0; index < context->accessibility_node_count; index++) {
    if (context->accessibility_nodes[index].id == id) {
      return &context->accessibility_nodes[index];
    }
  }
  return NULL;
}


int ta_accessibility_is_truncated(const ta_Context *context) {
  return context ? context->accessibility_truncated : 0;
}


void ta_accessibility_node_set_description(ta_AccessibilityNode *node,
  const char *description)
{
  if (!node) { return; }
  copy_text(node->description, (int) sizeof(node->description), description);
}


static int action_allowed(const ta_Context *context, ta_Id id) {
  int index;
  if (!context || context->accessibility_suspended) { return 0; }
  for (index = 0; index < context->accessibility_blocked_count; index++) {
    if (context->accessibility_blocked_ids[index] == id) { return 0; }
  }
  return 1;
}


static ta_AccessibilityAction *find_action(ta_Context *context, ta_Id id,
  int kind)
{
  int index;
  for (index = 0; index < context->accessibility_action_count; index++) {
    ta_AccessibilityAction *action = &context->accessibility_actions[index];
    if (action->id == id && action->kind == kind) { return action; }
  }
  return NULL;
}


static void remove_action(ta_Context *context, int index) {
  if (index < 0 || index >= context->accessibility_action_count) { return; }
  if (index + 1 < context->accessibility_action_count) {
    memmove(&context->accessibility_actions[index],
      &context->accessibility_actions[index + 1],
      (size_t) (context->accessibility_action_count - index - 1) *
        sizeof(context->accessibility_actions[0]));
  }
  context->accessibility_action_count--;
}


void ta_accessibility_request_press(ta_Context *context, ta_Id id) {
  ta_AccessibilityAction *action;
  if (!context || context->accessibility_suspended) { return; }
  action = find_action(context, id, TA_ACCESSIBILITY_ACTION_PRESS);
  if (action) { return; }
  if (context->accessibility_action_count >=
      TA_ACCESSIBILITY_ACTION_CAPACITY) {
    return;
  }
  action = &context->accessibility_actions[
    context->accessibility_action_count++];
  action->id = id;
  action->kind = TA_ACCESSIBILITY_ACTION_PRESS;
  action->value[0] = '\0';
  action->repeat_count = 0;
}


int ta_accessibility_consume_press(ta_Context *context, ta_Id id) {
  int index;
  if (!context || !action_allowed(context, id)) { return 0; }
  for (index = 0; index < context->accessibility_action_count; index++) {
    ta_AccessibilityAction *action = &context->accessibility_actions[index];
    if (action->id == id && action->kind == TA_ACCESSIBILITY_ACTION_PRESS) {
      remove_action(context, index);
      return 1;
    }
  }
  return 0;
}


static void request_repeating_action(ta_Context *context, ta_Id id, int kind) {
  ta_AccessibilityAction *action;
  if (!context || context->accessibility_suspended) { return; }
  action = find_action(context, id, kind);
  if (action) {
    action->repeat_count++;
    return;
  }
  if (context->accessibility_action_count >= TA_ACCESSIBILITY_ACTION_CAPACITY) {
    return;
  }
  action = &context->accessibility_actions[
    context->accessibility_action_count++];
  action->id = id;
  action->kind = kind;
  action->value[0] = '\0';
  action->repeat_count = 1;
}


static int consume_repeating_action(ta_Context *context, ta_Id id, int kind) {
  int index;
  if (!context || !action_allowed(context, id)) { return 0; }
  for (index = 0; index < context->accessibility_action_count; index++) {
    ta_AccessibilityAction *action = &context->accessibility_actions[index];
    if (action->id == id && action->kind == kind) {
      int repeat_count = action->repeat_count > 0
        ? action->repeat_count : 1;
      remove_action(context, index);
      return repeat_count;
    }
  }
  return 0;
}


void ta_accessibility_request_increment(ta_Context *context, ta_Id id) {
  request_repeating_action(context, id, TA_ACCESSIBILITY_ACTION_INCREMENT);
}


int ta_accessibility_consume_increment(ta_Context *context, ta_Id id) {
  return consume_repeating_action(context, id,
    TA_ACCESSIBILITY_ACTION_INCREMENT);
}


void ta_accessibility_request_decrement(ta_Context *context, ta_Id id) {
  request_repeating_action(context, id, TA_ACCESSIBILITY_ACTION_DECREMENT);
}


int ta_accessibility_consume_decrement(ta_Context *context, ta_Id id) {
  return consume_repeating_action(context, id,
    TA_ACCESSIBILITY_ACTION_DECREMENT);
}


void ta_accessibility_request_set_value(ta_Context *context, ta_Id id,
  const char *value)
{
  ta_AccessibilityAction *action;
  if (!context || !value || context->accessibility_suspended) { return; }
  action = find_action(context, id, TA_ACCESSIBILITY_ACTION_SET_VALUE);
  if (!action) {
    if (context->accessibility_action_count >=
        TA_ACCESSIBILITY_ACTION_CAPACITY) {
      return;
    }
    action = &context->accessibility_actions[
      context->accessibility_action_count++];
    action->id = id;
    action->kind = TA_ACCESSIBILITY_ACTION_SET_VALUE;
    action->repeat_count = 0;
  }
  copy_text(action->value, (int) sizeof(action->value), value);
}


int ta_accessibility_consume_set_value(ta_Context *context, ta_Id id,
  char *value, int capacity)
{
  int index;
  if (!context || !value || capacity <= 0) { return 0; }
  if (!action_allowed(context, id)) { return 0; }
  for (index = 0; index < context->accessibility_action_count; index++) {
    ta_AccessibilityAction *action = &context->accessibility_actions[index];
    if (action->id == id &&
        action->kind == TA_ACCESSIBILITY_ACTION_SET_VALUE) {
      copy_text(value, capacity, action->value);
      remove_action(context, index);
      return 1;
    }
  }
  return 0;
}

void ta_accessibility_suspend(ta_Context *context, int suspended) {
  if (context) { context->accessibility_suspended = suspended ? 1 : 0; }
}


void ta_accessibility_announce(ta_Context *context, const char *text,
  int politeness)
{
  int index;
  ta_AccessibilityAnnouncement *announcement;
  if (!context || !text || !text[0]) { return; }
  if (politeness != TA_ACCESSIBILITY_LIVE_ASSERTIVE) {
    politeness = TA_ACCESSIBILITY_LIVE_POLITE;
  }
  for (index = 0; index < context->accessibility_announcement_count; index++) {
    if (strcmp(context->accessibility_announcements[index].text, text) == 0) {
      if (politeness > context->accessibility_announcements[index].politeness) {
        context->accessibility_announcements[index].politeness = politeness;
      }
      return;
    }
  }
  if (context->accessibility_announcement_count >=
      TA_ACCESSIBILITY_ANNOUNCEMENT_CAPACITY) {
    int drop = 0;
    for (index = 0; index < context->accessibility_announcement_count; index++) {
      if (context->accessibility_announcements[index].politeness ==
          TA_ACCESSIBILITY_LIVE_POLITE) { drop = index; break; }
    }
    if (drop + 1 < context->accessibility_announcement_count) {
      memmove(&context->accessibility_announcements[drop],
        &context->accessibility_announcements[drop + 1],
        (size_t) (context->accessibility_announcement_count - drop - 1) *
          sizeof(context->accessibility_announcements[0]));
    }
    context->accessibility_announcement_count =
      TA_ACCESSIBILITY_ANNOUNCEMENT_CAPACITY - 1;
  }
  announcement = &context->accessibility_announcements[
    context->accessibility_announcement_count++];
  copy_text(announcement->text, (int) sizeof(announcement->text), text);
  announcement->politeness = politeness;
}


int ta_accessibility_announcement_count(const ta_Context *context) {
  return context ? context->accessibility_announcement_count : 0;
}


const ta_AccessibilityAnnouncement* ta_accessibility_announcement_at(
  const ta_Context *context, int index)
{
  if (!context || index < 0 ||
      index >= context->accessibility_announcement_count) {
    return NULL;
  }
  return &context->accessibility_announcements[index];
}
