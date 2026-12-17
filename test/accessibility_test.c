#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "taushi.h"
#include "taushi_memory.h"
#include "taushi_theme.h"
#include "taushi_ui.h"

static int font_marker;

static int text_width(ta_Font font, const char *text, int len) {
  (void) font;
  if (len < 0) { len = (int) strlen(text); }
  return len * 6;
}

static int text_height(ta_Font font) {
  (void) font;
  return 12;
}

static void draw_icon(void *user, ta_Context *ctx, int icon, ta_Rect rect,
  ta_Color color)
{
  (void) user;
  (void) ctx;
  (void) icon;
  (void) rect;
  (void) color;
}

static void test_registry(ta_Context *ctx) {
  ta_AccessibilityNode *node;
  const ta_AccessibilityNode *found;
  char long_label[TA_ACCESSIBILITY_LABEL_CAPACITY * 2];

  ta_begin(ctx);
  assert(ctx->accessibility_node_count == 0);
  assert(ctx->accessibility_truncated == 0);
  assert(!ta_accessibility_is_truncated(ctx));

  node = ta_accessibility_register(ctx, 42, TA_ACCESSIBILITY_ROLE_BUTTON,
    ta_rect(10, 20, 100, 28), "Apply", NULL);
  assert(node);
  assert(ta_accessibility_node_count(ctx) == 1);
  assert(strcmp(node->label, "Apply") == 0);
  assert(node->value[0] == '\0');
  assert(node->bounds.x == 10 && node->bounds.y == 20);
  assert(node->bounds.w == 100 && node->bounds.h == 28);

  /* Re-registering an id updates in place; it does not append a duplicate. */
  node = ta_accessibility_register(ctx, 42, TA_ACCESSIBILITY_ROLE_BUTTON,
    ta_rect(10, 20, 120, 28), "Apply", "pressed");
  assert(node);
  assert(ta_accessibility_node_count(ctx) == 1);
  assert(node->bounds.w == 120);
  assert(strcmp(node->value, "pressed") == 0);

  node->is_focused = 1;
  node->is_disabled = 1;
  found = ta_accessibility_find_node(ctx, 42);
  assert(found == node);
  assert(found->is_focused && found->is_disabled);
  assert(ta_accessibility_node_at(ctx, 0) == node);
  assert(ta_accessibility_node_at(ctx, 1) == NULL);
  assert(ta_accessibility_find_node(ctx, 7) == NULL);

  /* Labels are bounded and stay valid UTF-8 at the cut. */
  memset(long_label, 'a', sizeof(long_label));
  long_label[sizeof(long_label) - 1] = '\0';
  node = ta_accessibility_register(ctx, 43, TA_ACCESSIBILITY_ROLE_CHECKBOX,
    ta_rect(0, 0, 20, 20), long_label, long_label);
  assert(node);
  assert(strlen(node->label) == TA_ACCESSIBILITY_LABEL_CAPACITY - 1);
  assert(strlen(node->value) == TA_ACCESSIBILITY_VALUE_CAPACITY - 1);
  ta_end(ctx);

  /* The registry is per frame. */
  ta_begin(ctx);
  assert(ta_accessibility_node_count(ctx) == 0);
  ta_end(ctx);
}

static void test_hierarchy(ta_Context *ctx) {
  ta_AccessibilityNode *group;
  ta_AccessibilityNode *node;
  int group_index;
  int nested_index;
  int index;

  ta_begin(ctx);
  assert(ta_accessibility_group_depth(ctx) == 0);

  group = ta_accessibility_open_group(ctx, 100,
    TA_ACCESSIBILITY_ROLE_NONE, ta_rect(0, 0, 200, 100), "Group");
  assert(group);
  assert(ta_accessibility_group_depth(ctx) == 1);
  assert(group->parent == -1);
  group_index = ta_accessibility_node_index(ctx, 100);
  assert(group_index == 0);

  node = ta_accessibility_register(ctx, 101, TA_ACCESSIBILITY_ROLE_BUTTON,
    ta_rect(10, 10, 80, 24), "First", NULL);
  assert(node);
  assert(node->parent == group_index);
  assert(ta_accessibility_node_index(ctx, 101) == 1);

  assert(ta_accessibility_open_group(ctx, 102,
    TA_ACCESSIBILITY_ROLE_NONE, ta_rect(10, 40, 80, 24), "Nested"));
  nested_index = ta_accessibility_node_index(ctx, 102);
  assert(nested_index == 2);
  node = ta_accessibility_register(ctx, 103,
    TA_ACCESSIBILITY_ROLE_CHECKBOX, ta_rect(10, 40, 80, 24), "Inner",
    NULL);
  assert(node && node->parent == nested_index);
  ta_accessibility_close_group(ctx);
  assert(ta_accessibility_group_depth(ctx) == 1);

  node = ta_accessibility_register(ctx, 104, TA_ACCESSIBILITY_ROLE_BUTTON,
    ta_rect(10, 70, 80, 24), "Last", NULL);
  assert(node && node->parent == group_index);
  ta_accessibility_close_group(ctx);
  assert(ta_accessibility_group_depth(ctx) == 0);

  node = ta_accessibility_register(ctx, 105, TA_ACCESSIBILITY_ROLE_BUTTON,
    ta_rect(0, 120, 80, 24), "Root", NULL);
  assert(node && node->parent == -1);

  /* Children appear in registry order, which is the order they were drawn. */
  {
    int child_count = 0;
    const ta_Id expected[3] = { 101, 102, 104 };
    for (index = 0; index < ta_accessibility_node_count(ctx); index++) {
      node = &ctx->accessibility_nodes[index];
      if (node->parent == group_index) {
        assert(child_count < 3);
        assert(node->id == expected[child_count]);
        child_count++;
      }
    }
    assert(child_count == 3);
  }

  /* Every parent link points at a live node in the same frame. */
  for (index = 0; index < ta_accessibility_node_count(ctx); index++) {
    node = &ctx->accessibility_nodes[index];
    if (node->parent >= 0) {
      assert(node->parent < ta_accessibility_node_count(ctx));
      assert(node->parent != index);
    }
  }

  /* An unbalanced close is ignored rather than rewinding a live parent. */
  ta_accessibility_close_group(ctx);
  node = ta_accessibility_register(ctx, 106, TA_ACCESSIBILITY_ROLE_BUTTON,
    ta_rect(0, 150, 80, 24), "StillRoot", NULL);
  assert(node && node->parent == -1);

  assert(!ta_accessibility_is_truncated(ctx));
  ta_end(ctx);
}

static void test_hierarchy_capacity(ta_Context *ctx) {
  ta_AccessibilityNode *node;
  int index;

  ta_begin(ctx);
  for (index = 0; index < TA_ACCESSIBILITY_NODE_CAPACITY - 1; index++) {
    node = ta_accessibility_register(ctx, (ta_Id) index + 1,
      TA_ACCESSIBILITY_ROLE_BUTTON, ta_rect(index, 0, 10, 10), "Filler",
      NULL);
    assert(node);
    assert(node->parent == -1);
  }

  /* The group takes the last slot; its child cannot be stored. The scope
  ** still closes cleanly and the group stays a well-formed empty container. */
  node = ta_accessibility_open_group(ctx, 9000, TA_ACCESSIBILITY_ROLE_NONE,
    ta_rect(0, 0, 100, 30), "Full");
  assert(node);
  assert(node->parent == -1);
  assert(ta_accessibility_node_index(ctx, 9000) ==
    TA_ACCESSIBILITY_NODE_CAPACITY - 1);
  assert(ta_accessibility_register(ctx, 9001, TA_ACCESSIBILITY_ROLE_BUTTON,
    ta_rect(0, 0, 10, 10), "Overflow", NULL) == NULL);
  assert(ta_accessibility_node_count(ctx) == TA_ACCESSIBILITY_NODE_CAPACITY);
  ta_accessibility_close_group(ctx);
  assert(ta_accessibility_group_depth(ctx) == 0);

  /* A group that cannot be stored at all still balances its scope. */
  assert(ta_accessibility_open_group(ctx, 9002, TA_ACCESSIBILITY_ROLE_NONE,
    ta_rect(0, 0, 100, 30), "NoSlot") == NULL);
  assert(ta_accessibility_register(ctx, 9003, TA_ACCESSIBILITY_ROLE_BUTTON,
    ta_rect(0, 0, 10, 10), "NoChild", NULL) == NULL);
  ta_accessibility_close_group(ctx);
  assert(ta_accessibility_group_depth(ctx) == 0);
  assert(ta_accessibility_is_truncated(ctx));

  for (index = 0; index < ta_accessibility_node_count(ctx); index++) {
    node = &ctx->accessibility_nodes[index];
    assert(node->parent >= -1);
    if (node->parent >= 0) {
      assert(node->parent < ta_accessibility_node_count(ctx));
      assert(node->parent != index);
    }
  }
  ta_end(ctx);
}

static void test_hierarchy_depth(ta_Context *ctx) {
  ta_AccessibilityNode *node;
  int depth;
  int index;
  int expected_parent;

  ta_begin(ctx);
  for (depth = 0; depth < TA_ACCESSIBILITY_GROUP_DEPTH + 3; depth++) {
    node = ta_accessibility_open_group(ctx, (ta_Id) (1000 + depth),
      TA_ACCESSIBILITY_ROLE_NONE, ta_rect(0, depth, 100, 20), "Depth");
    assert(node);
  }
  /* Only the tracked depth is reported; further opens are balanced closers. */
  assert(ta_accessibility_group_depth(ctx) == TA_ACCESSIBILITY_GROUP_DEPTH);
  assert(ta_accessibility_is_truncated(ctx));
  expected_parent = TA_ACCESSIBILITY_GROUP_DEPTH - 1;

  node = ta_accessibility_register(ctx, 2000, TA_ACCESSIBILITY_ROLE_BUTTON,
    ta_rect(0, depth, 20, 20), "DeepChild", NULL);
  assert(node);
  assert(node->parent == expected_parent);

  for (depth = 0; depth < TA_ACCESSIBILITY_GROUP_DEPTH + 3; depth++) {
    ta_accessibility_close_group(ctx);
  }
  assert(ta_accessibility_group_depth(ctx) == 0);

  /* The base scope was restored: the next registration is a root again. */
  node = ta_accessibility_register(ctx, 2001, TA_ACCESSIBILITY_ROLE_BUTTON,
    ta_rect(0, 0, 20, 20), "BackToRoot", NULL);
  assert(node && node->parent == -1);

  for (index = 0; index < ta_accessibility_node_count(ctx); index++) {
    node = &ctx->accessibility_nodes[index];
    if (node->parent >= 0) {
      assert(node->parent < ta_accessibility_node_count(ctx));
      assert(node->parent != index);
    }
  }
  ta_end(ctx);
}

static void render_accessibility_textbox(ta_Context *ctx, char *buffer,
  int capacity, ta_Id id)
{
  int options = TA_OPT_NOTITLE | TA_OPT_NORESIZE | TA_OPT_NOSCROLL |
    TA_OPT_NOFRAME;
  ta_begin(ctx);
  assert(ta_begin_window_ex(ctx, "a11y-text", ta_rect(0, 0, 400, 200),
    options));
  ta_textbox_raw(ctx, buffer, capacity, id, ta_rect(10, 10, 200, 28), 0);
  ta_end_window(ctx);
  ta_end(ctx);
}

static void test_hierarchy_cycles(ta_Context *ctx) {
  ta_AccessibilityNode *first;
  ta_AccessibilityNode *second;
  ta_AccessibilityNode *node;
  const ta_AccessibilityNode *found;
  int first_index;
  int index;

  ta_begin(ctx);
  first = ta_accessibility_open_group(ctx, 400,
    TA_ACCESSIBILITY_ROLE_GROUP, ta_rect(0, 0, 100, 100), "First");
  assert(first && first->parent == -1);
  first_index = ta_accessibility_node_index(ctx, 400);
  second = ta_accessibility_open_group(ctx, 401,
    TA_ACCESSIBILITY_ROLE_GROUP, ta_rect(0, 0, 50, 50), "Second");
  assert(second && second->parent == first_index);

  /* Re-registering the outer group inside its descendant would make a cycle.
  ** It detaches to the root so the subtree stays reachable. */
  node = ta_accessibility_register(ctx, 400, TA_ACCESSIBILITY_ROLE_GROUP,
    ta_rect(0, 0, 100, 100), "First", NULL);
  assert(node && node->parent == -1);
  assert(ta_accessibility_is_truncated(ctx));
  found = ta_accessibility_find_node(ctx, 401);
  assert(found && found->parent == first_index);
  /* Opening a group with an existing group's id cannot parent it to itself. */
  ta_accessibility_close_group(ctx);
  ta_accessibility_close_group(ctx);
  first = ta_accessibility_open_group(ctx, 400,
    TA_ACCESSIBILITY_ROLE_GROUP, ta_rect(0, 0, 100, 100), "First");
  assert(first && first->parent == -1);
  assert(ta_accessibility_group_depth(ctx) == 1);
  second = ta_accessibility_register(ctx, 401, TA_ACCESSIBILITY_ROLE_GROUP,
    ta_rect(0, 0, 50, 50), "Second", NULL);
  assert(second && second->parent == first_index);
  ta_accessibility_close_group(ctx);
  assert(ta_accessibility_group_depth(ctx) == 0);

  for (index = 0; index < ta_accessibility_node_count(ctx); index++) {
    node = &ctx->accessibility_nodes[index];
    assert(node->parent >= -1);
    if (node->parent >= 0) {
      assert(node->parent < ta_accessibility_node_count(ctx));
      assert(node->parent != index);
    }
  }
  ta_end(ctx);
}

static void test_text_selection(ta_Context *ctx) {
  char buffer[32] = "a\xF0\x9F\x98\x80";
  const ta_AccessibilityNode *node;
  int text_length = (int) strlen(buffer);

  assert(text_length == 5);
  ta_set_focus(ctx, 321);
  render_accessibility_textbox(ctx, buffer, (int) sizeof(buffer), 321);
  node = ta_accessibility_find_node(ctx, 321);
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_TEXT_FIELD);
  assert(node->is_focused);
  assert(node->has_text_selection);
  assert(node->text_caret == text_length);
  assert(node->text_selection_start == text_length);
  assert(node->text_selection_end == text_length);

  /* Shift+Left selects the emoji as one grapheme; offsets stay in UTF-8
  ** bytes so the host can convert them to its own text units. */
  ctx->key_down |= TA_KEY_SHIFT;
  ta_input_keydown(ctx, TA_KEY_LEFT);
  render_accessibility_textbox(ctx, buffer, (int) sizeof(buffer), 321);
  ctx->key_down &= ~TA_KEY_SHIFT;
  assert(ctx->textbox.cursor == 1);
  assert(ctx->textbox.anchor == (uint32_t) text_length);
  node = ta_accessibility_find_node(ctx, 321);
  assert(node && node->has_text_selection);
  assert(node->text_caret == 1);
  assert(node->text_selection_start == 1);
  assert(node->text_selection_end == text_length);

  ta_input_keydown(ctx, TA_KEY_END);
  render_accessibility_textbox(ctx, buffer, (int) sizeof(buffer), 321);
  node = ta_accessibility_find_node(ctx, 321);
  assert(node && node->has_text_selection);
  assert(node->text_caret == text_length);
  assert(node->text_selection_start == text_length);
  assert(node->text_selection_end == text_length);

  /* An unfocused field publishes no editing range. */
  ta_set_focus(ctx, 0);
  render_accessibility_textbox(ctx, buffer, (int) sizeof(buffer), 321);
  node = ta_accessibility_find_node(ctx, 321);
  assert(node && !node->is_focused);
  assert(!node->has_text_selection);
  ta_set_focus(ctx, 0);
}

static void test_capacity(ta_Context *ctx) {
  int index;
  ta_begin(ctx);
  for (index = 0; index < TA_ACCESSIBILITY_NODE_CAPACITY + 4; index++) {
    ta_AccessibilityNode *node = ta_accessibility_register(ctx,
      (ta_Id) index + 1, TA_ACCESSIBILITY_ROLE_BUTTON,
      ta_rect(index, 0, 10, 10), "Button", NULL);
    if (index < TA_ACCESSIBILITY_NODE_CAPACITY) {
      assert(node != NULL);
    } else {
      assert(node == NULL);
    }
  }
  assert(ta_accessibility_node_count(ctx) == TA_ACCESSIBILITY_NODE_CAPACITY);
  assert(ta_accessibility_is_truncated(ctx));
  assert(!ta_failed(ctx));
  ta_end(ctx);
}

static void test_actions(ta_Context *ctx) {
  char value[TA_ACCESSIBILITY_VALUE_CAPACITY];
  ta_begin(ctx);

  ta_accessibility_request_press(ctx, 42);
  ta_accessibility_request_press(ctx, 42);
  assert(ctx->accessibility_action_count == 1);
  assert(ta_accessibility_consume_press(ctx, 7) == 0);
  assert(ta_accessibility_consume_press(ctx, 42) == 1);
  assert(ta_accessibility_consume_press(ctx, 42) == 0);

  ta_accessibility_request_set_value(ctx, 42, "hello");
  ta_accessibility_request_set_value(ctx, 42, "world");
  assert(ctx->accessibility_action_count == 1);
  assert(ta_accessibility_consume_set_value(ctx, 42, value,
    (int) sizeof(value)) == 1);
  assert(strcmp(value, "world") == 0);
  assert(ta_accessibility_consume_set_value(ctx, 42, value,
    (int) sizeof(value)) == 0);

  /* Repeated increment/decrement requests coalesce into one bounded action. */
  ta_accessibility_request_increment(ctx, 42);
  ta_accessibility_request_increment(ctx, 42);
  ta_accessibility_request_increment(ctx, 42);
  assert(ta_accessibility_consume_increment(ctx, 42) == 3);
  assert(ta_accessibility_consume_increment(ctx, 42) == 0);
  ta_accessibility_request_decrement(ctx, 42);
  ta_accessibility_request_decrement(ctx, 42);
  assert(ta_accessibility_consume_decrement(ctx, 42) == 2);
  assert(ta_accessibility_consume_decrement(ctx, 42) == 0);
  ta_accessibility_request_increment(ctx, 42);
  ta_accessibility_request_decrement(ctx, 42);
  assert(ta_accessibility_consume_decrement(ctx, 42) == 1);
  assert(ta_accessibility_consume_increment(ctx, 42) == 1);

  /* Unconsumed actions do not survive the frame. */
  ta_accessibility_request_press(ctx, 99);
  assert(ctx->accessibility_action_count == 1);
  ta_end(ctx);
  assert(ctx->accessibility_action_count == 0);
  ta_begin(ctx);
  assert(ta_accessibility_consume_press(ctx, 99) == 0);
  ta_end(ctx);
}

static const ta_AccessibilityNode *find_label(ta_Context *ctx,
  const char *label)
{
  int index;
  for (index = 0; index < ta_accessibility_node_count(ctx); index++) {
    const ta_AccessibilityNode *node = ta_accessibility_node_at(ctx, index);
    if (node && strcmp(node->label, label) == 0) { return node; }
  }
  return NULL;
}

static void test_core_widgets(ta_Context *ctx) {
  char buffer[32] = "hello";
  int checked = 1;
  float value = 25.0f;
  const ta_AccessibilityNode *node;
  int options = TA_OPT_NOTITLE | TA_OPT_NORESIZE | TA_OPT_NOSCROLL |
    TA_OPT_NOFRAME;

  ta_set_focus(ctx, 1234);
  ta_begin(ctx);
  assert(ta_begin_window_ex(ctx, "a11y", ta_rect(0, 0, 400, 400), options));
  ta_layout_set_next(ctx, ta_rect(10, 10, 100, 28), 0);
  ta_button_ex(ctx, "Apply", 0, 0);
  ta_layout_set_next(ctx, ta_rect(10, 50, 100, 28), 0);
  ta_button_ex(ctx, "Disabled", 0, TA_OPT_NOINTERACT);
  ta_layout_set_next(ctx, ta_rect(10, 90, 200, 28), 0);
  ta_checkbox(ctx, "Visible", &checked);
  ta_layout_set_next(ctx, ta_rect(10, 130, 200, 28), 0);
  ta_textbox_raw(ctx, buffer, (int) sizeof(buffer), 1234,
    ta_rect(10, 130, 200, 28), 0);
  ta_layout_set_next(ctx, ta_rect(10, 170, 200, 28), 0);
  ta_slider_ex(ctx, &value, 0.0f, 100.0f, 1.0f, "%.2f", 0);
  ta_layout_set_next(ctx, ta_rect(10, 210, 200, 28), 0);
  ta_header_ex(ctx, "Transform", 0);
  ta_end_window(ctx);
  ta_end(ctx);

  node = find_label(ctx, "Apply");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_BUTTON);
  assert(!node->is_disabled);
  node = find_label(ctx, "Disabled");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_BUTTON);
  assert(node->is_disabled);
  node = find_label(ctx, "Visible");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_CHECKBOX);
  assert(node->is_checked);
  node = ta_accessibility_find_node(ctx, 1234);
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_TEXT_FIELD);
  assert(strcmp(node->value, "hello") == 0);
  assert(node->is_focused);
  node = find_label(ctx, "Transform");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_DISCLOSURE);
  {
    int index;
    int found_slider = 0;
    for (index = 0; index < ta_accessibility_node_count(ctx); index++) {
      node = ta_accessibility_node_at(ctx, index);
      if (node->role == TA_ACCESSIBILITY_ROLE_SLIDER) {
        assert(node->has_numeric_value);
        assert(node->numeric_value == 25.0);
        assert(node->numeric_minimum == 0.0);
        assert(node->numeric_maximum == 100.0);
        found_slider = 1;
      }
    }
    assert(found_slider);
  }
  ta_set_focus(ctx, 0);
}

static const ta_AccessibilityNode *find_role(ta_Context *ctx, int role) {
  int index;
  for (index = 0; index < ta_accessibility_node_count(ctx); index++) {
    const ta_AccessibilityNode *node = ta_accessibility_node_at(ctx, index);
    if (node && node->role == role) { return node; }
  }
  return NULL;
}

static void render_core_panel(ta_Context *ctx, char *buffer, int *checked,
  float *value, int *button_result, int *checkbox_result, int *slider_result)
{
  int options = TA_OPT_NOTITLE | TA_OPT_NORESIZE | TA_OPT_NOSCROLL |
    TA_OPT_NOFRAME;
  ta_begin(ctx);
  assert(ta_begin_window_ex(ctx, "a11y-action", ta_rect(0, 0, 400, 400),
    options));
  ta_layout_set_next(ctx, ta_rect(10, 10, 100, 28), 0);
  *button_result = ta_button_ex(ctx, "Apply", 0, 0);
  ta_layout_set_next(ctx, ta_rect(10, 50, 200, 28), 0);
  *checkbox_result = ta_checkbox(ctx, "Visible", checked);
  ta_layout_set_next(ctx, ta_rect(10, 90, 200, 28), 0);
  ta_textbox_raw(ctx, buffer, 32, 1234, ta_rect(10, 90, 200, 28), 0);
  ta_layout_set_next(ctx, ta_rect(10, 130, 200, 28), 0);
  *slider_result = ta_slider_ex(ctx, value, 0.0f, 100.0f, 1.0f, "%.2f", 0);
  ta_layout_set_next(ctx, ta_rect(10, 170, 200, 28), 0);
  ta_header_ex(ctx, "Transform", 0);
  ta_end_window(ctx);
  ta_end(ctx);
}

static void test_core_actions(ta_Context *ctx) {
  char buffer[32] = "old";
  int checked = 0;
  float value = 10.0f;
  int button_result = 0;
  int checkbox_result = 0;
  int slider_result = 0;
  const ta_AccessibilityNode *node;
  const ta_AccessibilityNode *button_node;
  const ta_AccessibilityNode *checkbox_node;
  const ta_AccessibilityNode *slider_node;

  render_core_panel(ctx, buffer, &checked, &value, &button_result,
    &checkbox_result, &slider_result);
  button_node = find_label(ctx, "Apply");
  checkbox_node = find_label(ctx, "Visible");
  slider_node = find_role(ctx, TA_ACCESSIBILITY_ROLE_SLIDER);
  assert(button_node && checkbox_node && slider_node);

  ta_accessibility_request_press(ctx, button_node->id);
  render_core_panel(ctx, buffer, &checked, &value, &button_result,
    &checkbox_result, &slider_result);
  assert(button_result & TA_RES_SUBMIT);
  assert(checkbox_result == 0);
  assert(slider_result == 0);

  ta_accessibility_request_press(ctx, checkbox_node->id);
  render_core_panel(ctx, buffer, &checked, &value, &button_result,
    &checkbox_result, &slider_result);
  assert(checked == 1);
  assert(checkbox_result & TA_RES_CHANGE);

  ta_accessibility_request_set_value(ctx, 1234, "world");
  render_core_panel(ctx, buffer, &checked, &value, &button_result,
    &checkbox_result, &slider_result);
  assert(strcmp(buffer, "world") == 0);
  assert(ctx->focus == 1234);
  node = ta_accessibility_find_node(ctx, 1234);
  assert(node && strcmp(node->value, "world") == 0);

  ta_accessibility_request_set_value(ctx, slider_node->id, "75");
  render_core_panel(ctx, buffer, &checked, &value, &button_result,
    &checkbox_result, &slider_result);
  assert(slider_result & TA_RES_CHANGE);
  assert(value == 75.0f);

  /* Increment/decrement apply the same step as the keyboard path. */
  ta_accessibility_request_increment(ctx, slider_node->id);
  ta_accessibility_request_increment(ctx, slider_node->id);
  ta_accessibility_request_decrement(ctx, slider_node->id);
  render_core_panel(ctx, buffer, &checked, &value, &button_result,
    &checkbox_result, &slider_result);
  assert(slider_result & TA_RES_CHANGE);
  assert(value == 76.0f);

  ta_accessibility_request_set_value(ctx, slider_node->id, "40");
  render_core_panel(ctx, buffer, &checked, &value, &button_result,
    &checkbox_result, &slider_result);
  assert(value == 40.0f);
  ta_set_focus(ctx, 0);
}

typedef struct {
  char text[32];
  char number_text[32];
  int checked;
  int radio;
  int active;
  int open;
  int select_index;
  float value;
  float number_value;
  int text_result;
  int button_result;
  int checkbox_result;
  int radio_result;
  int slider_result;
  int number_result;
  int tab_changed;
  int section_changed;
  int select_changed;
} ComponentState;

static void render_component_panel(ta_Context *ctx, const ta_Ui *ui,
  ComponentState *state)
{
  const char *const tabs[3] = { "Video", "Text", "Audio" };
  const char *const options[3] = { "One", "Two", "Three" };
  ta_UiButtonDesc button;
  memset(&button, 0, sizeof(button));
  button.label = "Render";
  button.id = 501;

  ta_begin(ctx);
  state->button_result = ta_ui_button(ctx, ui, ta_rect(10, 10, 100, 28),
    &button);
  state->text_result = ta_ui_text_input(ctx, ui, ta_rect(10, 50, 200, 28),
    state->text, (int) sizeof(state->text), 503, "Name", 0);
  state->checkbox_result = ta_ui_checkbox(ctx, ui,
    ta_rect(10, 90, 200, 28), "Muted", &state->checked);
  state->radio_result = ta_ui_radio(ctx, ui, ta_rect(10, 130, 200, 28),
    "Radio", &state->radio, 1);
  state->slider_result = ta_ui_slider(ctx, ui,
    ta_rect(10, 170, 200, 28), "Scale", &state->value, 0.0f, 100.0f,
    "%", 0);
  state->tab_changed = ta_ui_tabs(ctx, ui, ta_rect(10, 210, 300, 28), tabs,
    3, &state->active);
  state->section_changed = ta_ui_section_header(ctx, ui,
    ta_rect(10, 250, 200, 28), "Transform", &state->open, 601);
  state->select_changed = ta_ui_select(ctx, ui,
    ta_rect(10, 290, 200, 28), options, 3, &state->select_index, 701);
  state->number_result = ta_ui_number_input(ctx, ui,
    ta_rect(10, 330, 200, 28), &state->number_value, 0.0f, 100.0f, 1.0f, 0,
    state->number_text, (int) sizeof(state->number_text), 801, 0);
  ta_end(ctx);
}

static void test_component_actions(ta_Context *ctx, const ta_Ui *ui) {
  ComponentState state;
  const ta_AccessibilityNode *checkbox_node;
  const ta_AccessibilityNode *radio_node;
  const ta_AccessibilityNode *slider_node;
  const ta_AccessibilityNode *tab_node;
  const ta_AccessibilityNode *option_node;

  memset(&state, 0, sizeof(state));
  strcpy(state.text, "Ada");
  state.checked = 1;
  state.open = 1;
  state.value = 40.0f;
  state.number_value = 50.0f;
  state.select_index = 1;
  render_component_panel(ctx, ui, &state);
  checkbox_node = find_label(ctx, "Muted");
  radio_node = find_label(ctx, "Radio");
  slider_node = find_label(ctx, "Scale");
  tab_node = find_label(ctx, "Audio");
  assert(checkbox_node && radio_node && slider_node && tab_node);

  ta_accessibility_request_press(ctx, 501);
  render_component_panel(ctx, ui, &state);
  assert(state.button_result & TA_RES_ACTIVE);

  ta_accessibility_request_press(ctx, checkbox_node->id);
  render_component_panel(ctx, ui, &state);
  assert(state.checked == 0);
  assert(state.checkbox_result & TA_RES_CHANGE);

  ta_accessibility_request_press(ctx, radio_node->id);
  render_component_panel(ctx, ui, &state);
  assert(state.radio == 1);
  assert(state.radio_result & TA_RES_CHANGE);

  ta_accessibility_request_set_value(ctx, 503, "Grace");
  render_component_panel(ctx, ui, &state);
  assert(strcmp(state.text, "Grace") == 0);
  assert(ctx->focus == 503);

  ta_accessibility_request_set_value(ctx, slider_node->id, "250");
  render_component_panel(ctx, ui, &state);
  assert(state.slider_result & TA_RES_CHANGE);
  assert(state.value == 100.0f);

  ta_accessibility_request_decrement(ctx, slider_node->id);
  ta_accessibility_request_decrement(ctx, slider_node->id);
  render_component_panel(ctx, ui, &state);
  assert(state.slider_result & TA_RES_CHANGE);
  assert(state.value == 98.0f);

  ta_accessibility_request_increment(ctx, 801);
  ta_accessibility_request_increment(ctx, 801);
  ta_accessibility_request_decrement(ctx, 801);
  render_component_panel(ctx, ui, &state);
  assert(state.number_result & TA_RES_CHANGE);
  assert(state.number_value == 51.0f);

  ta_accessibility_request_press(ctx, tab_node->id);
  render_component_panel(ctx, ui, &state);
  assert(state.tab_changed);
  assert(state.active == 2);

  ta_accessibility_request_press(ctx, 601);
  render_component_panel(ctx, ui, &state);
  assert(state.section_changed);
  assert(state.open == 0);

  ta_accessibility_request_set_value(ctx, 701, "One");
  render_component_panel(ctx, ui, &state);
  assert(state.select_changed);
  assert(state.select_index == 0);

  ta_accessibility_request_press(ctx, 701);
  render_component_panel(ctx, ui, &state);
  render_component_panel(ctx, ui, &state);
  assert(ctx->ui_popup_owner == 701);
  /* A press aimed at a background button is ignored while the popup modal is
  ** open; the popup's own options still receive actions. */
  ta_accessibility_request_press(ctx, 501);
  render_component_panel(ctx, ui, &state);
  assert(state.button_result == 0);
  option_node = find_label(ctx, "Three");
  assert(option_node && option_node->role == TA_ACCESSIBILITY_ROLE_OPTION);
  ta_accessibility_request_press(ctx, option_node->id);
  render_component_panel(ctx, ui, &state);
  assert(state.select_index == 2);
  assert(ctx->ui_popup_owner == 0);
  ta_set_focus(ctx, 0);
}

static const ta_AccessibilityNode *parent_of(const ta_Context *ctx,
  const ta_AccessibilityNode *node)
{
  if (!node) { return NULL; }
  return ta_accessibility_node_at(ctx, node->parent);
}

static void assert_child_labels(ta_Context *ctx,
  const ta_AccessibilityNode *parent, const char *const *labels, int count)
{
  int index;
  int found = 0;
  int parent_index;
  if (!parent) { assert(0); return; }
  parent_index = ta_accessibility_node_index(ctx, parent->id);
  for (index = 0; index < ta_accessibility_node_count(ctx); index++) {
    const ta_AccessibilityNode *node = ta_accessibility_node_at(ctx, index);
    if (node->parent == parent_index) {
      assert(found < count);
      assert(strcmp(node->label, labels[found]) == 0);
      found++;
    }
  }
  assert(found == count);
}

typedef struct {
  int toggle;
  int radio;
  int active;
  int open;
  int select_index;
  int menu_chosen;
} GroupState;

static void render_group_panel(ta_Context *ctx, const ta_Ui *ui,
  GroupState *state)
{
  const char *const align_labels[3] = { "Left", "Center", "Right" };
  const char *const tabs[3] = { "Video", "Text", "Audio" };
  const char *const options[3] = { "One", "Two", "Three" };
  ta_UiRadioItem items[3];
  ta_UiMenuItem menu_items[2];
  memset(items, 0, sizeof(items));
  memset(menu_items, 0, sizeof(menu_items));
  menu_items[0].label = "Copy";
  menu_items[0].value = 1;
  menu_items[1].label = "Paste";
  menu_items[1].value = 2;
  items[0].rect = ta_rect(10, 50, 240, 28);
  items[0].label = "Low";
  items[0].value = 1;
  items[1].rect = ta_rect(10, 90, 240, 28);
  items[1].label = "Mid";
  items[1].value = 2;
  items[2].rect = ta_rect(10, 130, 240, 28);
  items[2].label = "High";
  items[2].value = 3;

  ta_begin(ctx);
  ta_ui_toggle_group(ctx, ui, ta_rect(10, 10, 300, 28), "Align",
    align_labels, 3, &state->toggle, 901);
  ta_ui_radio_group(ctx, ui, items, 3, &state->radio, 902);
  ta_ui_tabs(ctx, ui, ta_rect(10, 180, 300, 28), tabs, 3, &state->active);
  ta_ui_menu(ctx, ui, ta_rect(10, 260, 120, 28), "Edit", menu_items, 2,
    &state->menu_chosen, 904);
  ta_ui_select(ctx, ui, ta_rect(10, 220, 200, 28), options, 3,
    &state->select_index, 903);
  ta_end(ctx);
}

static void test_component_groups(ta_Context *ctx, const ta_Ui *ui) {
  GroupState state;
  const ta_AccessibilityNode *node;
  const ta_AccessibilityNode *parent;
  const ta_AccessibilityNode *radio_group;
  const ta_AccessibilityNode *tab_group;
  const char *const radio_labels[3] = { "Low", "Mid", "High" };
  const char *const tab_labels[3] = { "Video", "Text", "Audio" };
  const char *const option_labels[3] = { "One", "Two", "Three" };
  const char *const menu_labels[2] = { "Copy", "Paste" };

  memset(&state, 0, sizeof(state));
  state.radio = 1;
  state.select_index = 1;
  render_group_panel(ctx, ui, &state);

  /* A segmented toggle group is one labeled control inside a container. */
  node = find_label(ctx, "Align");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_RADIO_BUTTON);
  parent = parent_of(ctx, node);
  assert(parent && parent->role == TA_ACCESSIBILITY_ROLE_GROUP);
  assert(ta_accessibility_node_index(ctx, parent->id) <
    ta_accessibility_node_index(ctx, node->id));

  /* Radio rows share one container and keep their registry order. */
  node = find_label(ctx, "Low");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_RADIO_BUTTON);
  radio_group = parent_of(ctx, node);
  assert(radio_group && radio_group->role == TA_ACCESSIBILITY_ROLE_GROUP);
  assert_child_labels(ctx, radio_group, radio_labels, 3);
  assert(parent_of(ctx, find_label(ctx, "Mid")) == radio_group);
  assert(parent_of(ctx, find_label(ctx, "High")) == radio_group);

  /* A tab strip is a tab group; tabs stay native tab roles inside it. */
  node = find_label(ctx, "Video");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_TAB);
  tab_group = parent_of(ctx, node);
  assert(tab_group && tab_group->role == TA_ACCESSIBILITY_ROLE_TAB_GROUP);
  assert_child_labels(ctx, tab_group, tab_labels, 3);
  assert(parent_of(ctx, find_label(ctx, "Text")) == tab_group);
  assert(parent_of(ctx, find_label(ctx, "Audio")) == tab_group);

  /* A menu is a popup button plus a list of option rows. */
  node = find_label(ctx, "Edit");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_POPUP_BUTTON);
  assert(node->parent == -1);
  ta_accessibility_request_press(ctx, 904);
  render_group_panel(ctx, ui, &state);
  render_group_panel(ctx, ui, &state);
  assert(ctx->ui_popup_owner == 904);
  node = find_label(ctx, "Copy");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_OPTION);
  parent = parent_of(ctx, node);
  assert(parent && parent->role == TA_ACCESSIBILITY_ROLE_LIST);
  assert(strcmp(parent->label, "Edit") == 0);
  assert(parent->parent == -1);
  assert_child_labels(ctx, parent, menu_labels, 2);
  assert(ta_accessibility_node_index(ctx, 904) <
    ta_accessibility_node_index(ctx, parent->id));
  ta_accessibility_request_press(ctx, find_label(ctx, "Copy")->id);
  render_group_panel(ctx, ui, &state);
  assert(state.menu_chosen == 1);
  assert(ctx->ui_popup_owner == 0);
  render_group_panel(ctx, ui, &state);
  assert(find_label(ctx, "Copy") == NULL);

  /* The select control stays a root popup button. */
  node = ta_accessibility_find_node(ctx, 903);
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_POPUP_BUTTON);
  assert(node->parent == -1);

  /* Opening the select puts its options in a list container after the
  ** control, so the control is still read first. */
  ta_accessibility_request_press(ctx, 903);
  render_group_panel(ctx, ui, &state);
  render_group_panel(ctx, ui, &state);
  assert(ctx->ui_popup_owner == 903);
  node = find_label(ctx, "One");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_OPTION);
  parent = parent_of(ctx, node);
  assert(parent && parent->role == TA_ACCESSIBILITY_ROLE_LIST);
  assert(parent->parent == -1);
  assert_child_labels(ctx, parent, option_labels, 3);
  assert(parent_of(ctx, find_label(ctx, "Three")) == parent);
  assert(ta_accessibility_node_index(ctx, 903) <
    ta_accessibility_node_index(ctx, parent->id));

  /* Choosing an option closes the popup and removes the list from the tree. */
  ta_accessibility_request_press(ctx, find_label(ctx, "One")->id);
  render_group_panel(ctx, ui, &state);
  assert(state.select_index == 0);
  assert(ctx->ui_popup_owner == 0);
  render_group_panel(ctx, ui, &state);
  node = find_label(ctx, "One");
  assert(node == NULL);
  ta_set_focus(ctx, 0);
}

static void test_component_widgets(ta_Context *ctx, const ta_Ui *ui) {
  const char *const tabs[3] = { "Video", "Text", "Audio" };
  const char *const options[3] = { "One", "Two", "Three" };
  char text[32] = "Ada";
  int checked = 1;
  int radio = 1;
  int active = 0;
  int open = 1;
  float value = 40.0f;
  int select_index = 1;
  ta_UiButtonDesc button;
  ta_UiButtonDesc disabled;
  const ta_AccessibilityNode *node;

  memset(&button, 0, sizeof(button));
  button.label = "Render";
  button.id = 501;
  memset(&disabled, 0, sizeof(disabled));
  disabled.label = "Disabled";
  disabled.id = 502;
  disabled.flags = TA_UI_DISABLED;

  ta_set_focus(ctx, 503);
  ta_input_mousemove(ctx, 500, 500);
  ta_begin(ctx);
  ta_ui_button(ctx, ui, ta_rect(10, 10, 100, 28), &button);
  ta_ui_button(ctx, ui, ta_rect(10, 50, 100, 28), &disabled);
  ta_ui_text_input(ctx, ui, ta_rect(10, 90, 200, 28), text,
    (int) sizeof(text), 503, "Name", 0);
  ta_ui_checkbox(ctx, ui, ta_rect(10, 130, 200, 28), "Muted", &checked);
  ta_ui_radio(ctx, ui, ta_rect(10, 170, 200, 28), "Radio", &radio, 1);
  ta_ui_slider(ctx, ui, ta_rect(10, 210, 200, 28), "Scale", &value,
    0.0f, 100.0f, "%", 0);
  ta_ui_tabs(ctx, ui, ta_rect(10, 250, 300, 28), tabs, 3, &active);
  ta_ui_section_header(ctx, ui, ta_rect(10, 290, 200, 28), "Transform",
    &open, 601);
  ta_ui_select(ctx, ui, ta_rect(10, 330, 200, 28), options, 3,
    &select_index, 701);
  ta_end(ctx);

  node = find_label(ctx, "Render");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_BUTTON);
  assert(!node->is_disabled);
  node = find_label(ctx, "Disabled");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_BUTTON);
  assert(node->is_disabled);
  node = ta_accessibility_find_node(ctx, 503);
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_TEXT_FIELD);
  assert(strcmp(node->label, "Name") == 0);
  assert(strcmp(node->value, "Ada") == 0);
  assert(node->is_focused);
  node = find_label(ctx, "Muted");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_CHECKBOX);
  assert(node->is_checked);
  node = find_label(ctx, "Radio");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_RADIO_BUTTON);
  assert(node->is_checked && node->is_selected);
  node = find_label(ctx, "Scale");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_SLIDER);
  assert(strcmp(node->value, "40%") == 0);
  assert(node->has_numeric_value && node->numeric_value == 40.0);
  node = find_label(ctx, "Video");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_TAB);
  assert(node->is_selected);
  node = find_label(ctx, "Text");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_TAB);
  assert(!node->is_selected);
  node = find_label(ctx, "Transform");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_HEADING);
  assert(node->is_expanded);
  node = ta_accessibility_find_node(ctx, 701);
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_POPUP_BUTTON);
  assert(strcmp(node->value, "Two") == 0);
  assert(!node->is_expanded);
  ta_set_focus(ctx, 0);
}

static void test_node_extensions(ta_Context *ctx, const ta_Ui *ui) {
  char text[32] = "Ada";
  char number_text[32] = "";
  float number = 12.5f;
  float slider = 30.0f;
  ta_UiTextInputConfig text_config;
  ta_UiNumberInputConfig number_config;
  ta_UiSliderConfig slider_config;
  const ta_AccessibilityNode *node;

  memset(&text_config, 0, sizeof(text_config));
  text_config.placeholder = "name";
  text_config.accessible_label = "Username";
  text_config.description = "Your public name";
  text_config.flags = TA_UI_INVALID;
  memset(&number_config, 0, sizeof(number_config));
  number_config.minimum = 0.0f;
  number_config.maximum = 100.0f;
  number_config.step = 0.5f;
  number_config.precision = 1;
  number_config.accessible_label = "Opacity";
  number_config.description = "Layer opacity";
  number_config.accessible_step = 2.0f;
  memset(&slider_config, 0, sizeof(slider_config));
  slider_config.minimum = 0.0f;
  slider_config.maximum = 100.0f;
  slider_config.step = 5.0f;
  slider_config.description = "Playback volume";

  ta_set_focus(ctx, 1101);
  ta_input_mousemove(ctx, 500, 500);
  ta_begin(ctx);
  ta_ui_text_input_ex(ctx, ui, ta_rect(10, 10, 200, 28), text,
    (int) sizeof(text), 1101, &text_config);
  ta_ui_number_input_ex(ctx, ui, ta_rect(10, 50, 200, 28), &number,
    &number_config, number_text, (int) sizeof(number_text), 1102);
  ta_ui_slider_ex(ctx, ui, ta_rect(10, 90, 200, 28), "Volume", &slider,
    &slider_config, 1103);
  ta_end(ctx);

  node = ta_accessibility_find_node(ctx, 1101);
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_TEXT_FIELD);
  assert(strcmp(node->label, "Username") == 0);
  assert(strcmp(node->description, "Your public name") == 0);
  assert(node->is_invalid);
  assert(node->is_focused);
  node = ta_accessibility_find_node(ctx, 1102);
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_SPIN_BUTTON);
  assert(strcmp(node->label, "Opacity") == 0);
  assert(strcmp(node->description, "Layer opacity") == 0);
  assert(node->has_numeric_step && node->numeric_step == 2.0);
  assert(node->has_numeric_value && node->numeric_value == 12.5);
  node = ta_accessibility_find_node(ctx, 1103);
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_SLIDER);
  assert(strcmp(node->description, "Playback volume") == 0);
  assert(node->has_numeric_step && node->numeric_step == 5.0);
  ta_set_focus(ctx, 0);

  /* Announcements deduplicate, upgrade politeness and stay bounded. */
  ta_accessibility_announce(ctx, "Saved", TA_ACCESSIBILITY_LIVE_POLITE);
  ta_accessibility_announce(ctx, "Saved", TA_ACCESSIBILITY_LIVE_POLITE);
  assert(ta_accessibility_announcement_count(ctx) == 1);
  ta_accessibility_announce(ctx, "Saved", TA_ACCESSIBILITY_LIVE_ASSERTIVE);
  assert(ta_accessibility_announcement_count(ctx) == 1);
  assert(ta_accessibility_announcement_at(ctx, 0)->politeness ==
    TA_ACCESSIBILITY_LIVE_ASSERTIVE);
  ta_accessibility_announce(ctx, "One", TA_ACCESSIBILITY_LIVE_POLITE);
  ta_accessibility_announce(ctx, "Two", TA_ACCESSIBILITY_LIVE_POLITE);
  ta_accessibility_announce(ctx, "Three", TA_ACCESSIBILITY_LIVE_POLITE);
  ta_accessibility_announce(ctx, "Four", TA_ACCESSIBILITY_LIVE_POLITE);
  assert(ta_accessibility_announcement_count(ctx) ==
    TA_ACCESSIBILITY_ANNOUNCEMENT_CAPACITY);
  node = NULL;
  {
    int index;
    int found = 0;
    for (index = 0; index < ta_accessibility_announcement_count(ctx); index++) {
      if (strcmp(ta_accessibility_announcement_at(ctx, index)->text,
          "Four") == 0) { found = 1; }
    }
    assert(found);
  }
  ta_begin(ctx);
  assert(ta_accessibility_announcement_count(ctx) == 0);
  ta_end(ctx);
}

static void test_active_descendants(ta_Context *ctx, const ta_Ui *ui) {
  GroupState state;
  const ta_AccessibilityNode *node;
  const ta_AccessibilityNode *target;

  memset(&state, 0, sizeof(state));
  state.radio = 1;
  state.select_index = 1;
  render_group_panel(ctx, ui, &state);

  node = find_label(ctx, "Align");
  target = find_label(ctx, "Left");
  assert(node && target);
  assert(node->has_active_descendant && node->active_descendant == target->id);

  node = parent_of(ctx, find_label(ctx, "Video"));
  target = find_label(ctx, "Video");
  assert(node && target);
  assert(node->has_active_descendant && node->active_descendant == target->id);

  node = ta_accessibility_find_node(ctx, 903);
  assert(node && node->has_popup);
  ta_accessibility_request_press(ctx, 903);
  render_group_panel(ctx, ui, &state);
  render_group_panel(ctx, ui, &state);
  assert(ctx->ui_popup_owner == 903);
  node = ta_accessibility_find_node(ctx, 903);
  target = find_label(ctx, "Two");
  assert(node && target);
  assert(node->is_expanded && node->has_active_descendant);
  assert(node->active_descendant == target->id);
  assert(target->position_in_set == 2 && target->size_of_set == 3);
  ta_accessibility_request_press(ctx, target->id);
  render_group_panel(ctx, ui, &state);
  assert(ctx->ui_popup_owner == 0);

  ta_accessibility_request_press(ctx, 904);
  render_group_panel(ctx, ui, &state);
  render_group_panel(ctx, ui, &state);
  assert(ctx->ui_popup_owner == 904);
  node = ta_accessibility_find_node(ctx, 904);
  assert(node && node->has_popup && node->is_expanded);
  target = find_label(ctx, "Copy");
  assert(target && target->position_in_set == 1 && target->size_of_set == 2);
  node = parent_of(ctx, target);
  assert(node && node->has_active_descendant &&
    node->active_descendant == target->id);
  ta_accessibility_request_press(ctx, target->id);
  render_group_panel(ctx, ui, &state);
  assert(ctx->ui_popup_owner == 0);
  ta_set_focus(ctx, 0);
}

static void test_modal_suspend(ta_Context *ctx, const ta_Ui *ui) {
  GroupState state;
  memset(&state, 0, sizeof(state));
  ta_accessibility_suspend(ctx, 1);
  render_group_panel(ctx, ui, &state);
  assert(ta_accessibility_node_count(ctx) == 0);
  ta_accessibility_request_press(ctx, 904);
  render_group_panel(ctx, ui, &state);
  assert(ctx->ui_popup_owner == 0);
  ta_accessibility_suspend(ctx, 0);
  render_group_panel(ctx, ui, &state);
  assert(ta_accessibility_node_count(ctx) > 0);
  ta_set_focus(ctx, 0);
}

int main(void) {
  static _Alignas(16) unsigned char memory[2 * 1024 * 1024];
  ta_MemoryArena arena;
  ta_Context *ctx;
  ta_UiTheme theme;
  ta_Ui ui;
  ta_UiFonts fonts;

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  ctx = ta_context_create(&arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;

  memset(&fonts, 0, sizeof(fonts));
  fonts.body = &font_marker;
  fonts.small = &font_marker;
  fonts.label = &font_marker;
  fonts.title = &font_marker;
  fonts.mono = &font_marker;
  ta_ui_theme_default(&theme);
  ta_ui_init(&ui, &theme, fonts, draw_icon, NULL);

  test_registry(ctx);
  test_hierarchy(ctx);
  test_hierarchy_capacity(ctx);
  test_hierarchy_depth(ctx);
  test_hierarchy_cycles(ctx);
  test_text_selection(ctx);
  test_capacity(ctx);
  test_actions(ctx);
  test_core_widgets(ctx);
  test_core_actions(ctx);
  test_component_widgets(ctx, &ui);
  test_component_groups(ctx, &ui);
  test_component_actions(ctx, &ui);
  test_node_extensions(ctx, &ui);
  test_active_descendants(ctx, &ui);
  test_modal_suspend(ctx, &ui);

  printf("accessibility ok: registry, hierarchy, text selection, capacity,"
    " actions, core and component widgets, groups\n");
  return 0;
}
