#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "taushi.h"
#include "taushi_memory.h"

static int text_width(ta_Font font, const char *text, int len) {
  (void) font;
  if (len < 0) { len = (int) strlen(text); }
  return len * 6;
}

static int text_height(ta_Font font) {
  (void) font;
  return 12;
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

int main(void) {
  static _Alignas(16) unsigned char memory[2 * 1024 * 1024];
  ta_MemoryArena arena;
  ta_Context *ctx;

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  ctx = ta_context_create(&arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;

  test_registry(ctx);
  test_capacity(ctx);
  test_actions(ctx);
  test_core_widgets(ctx);

  printf("accessibility ok: registry, capacity, actions, core widgets\n");
  return 0;
}
