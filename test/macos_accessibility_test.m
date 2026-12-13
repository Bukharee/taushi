#include <assert.h>
#include <stdio.h>
#include <string.h>

#import <Cocoa/Cocoa.h>

#include "taushi.h"
#include "taushi_memory.h"
#include "taushi_accessibility.h"

static int text_width(ta_Font font, const char *text, int len) {
  (void) font;
  if (len < 0) { len = (int) strlen(text); }
  return len * 6;
}

static int text_height(ta_Font font) {
  (void) font;
  return 12;
}

int main(void) {
  @autoreleasepool {
    static _Alignas(16) unsigned char memory[2 * 1024 * 1024];
    ta_MemoryArena arena;
    ta_Context *ctx;
    NSView *view;
    ta_MacAccessibility *bridge;
    NSArray *children;
    id button_element;
    id checkbox_element;
    id group_element;
    ta_AccessibilityNode *node;
    ta_AccessibilityNode *group_node;
    char value[TA_ACCESSIBILITY_VALUE_CAPACITY];

    assert(ta_arena_init(&arena, memory, sizeof(memory)));
    ctx = ta_context_create(&arena, NULL);
    assert(ctx);
    ctx->text_width = text_width;
    ctx->text_height = text_height;

    view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 400, 300)];

    ta_begin(ctx);
    node = ta_accessibility_register(ctx, 11, TA_ACCESSIBILITY_ROLE_BUTTON,
      ta_rect(10, 10, 100, 28), "Apply", NULL);
    assert(node);
    node->is_focused = 1;
    node = ta_accessibility_register(ctx, 12, TA_ACCESSIBILITY_ROLE_CHECKBOX,
      ta_rect(10, 50, 100, 28), "Visible", NULL);
    assert(node);
    node->is_checked = 1;
    node->is_disabled = 1;
    node = ta_accessibility_register(ctx, 13, TA_ACCESSIBILITY_ROLE_SLIDER,
      ta_rect(10, 90, 200, 28), "Scale", "25%");
    assert(node);
    node->has_numeric_value = 1;
    node->numeric_value = 25.0;
    node->numeric_minimum = 0.0;
    node->numeric_maximum = 100.0;
    node = ta_accessibility_register(ctx, 14, TA_ACCESSIBILITY_ROLE_TAB,
      ta_rect(10, 130, 100, 28), "Video", NULL);
    assert(node);
    node->is_selected = 1;
    node = ta_accessibility_register(ctx, 15,
      TA_ACCESSIBILITY_ROLE_DISCLOSURE, ta_rect(10, 170, 200, 28),
      "Transform", NULL);
    assert(node);
    node->is_expanded = 1;
    node = ta_accessibility_register(ctx, 16,
      TA_ACCESSIBILITY_ROLE_POPUP_BUTTON, ta_rect(10, 210, 200, 28), NULL,
      "Normal");
    assert(node);
    node = ta_accessibility_register(ctx, 17, TA_ACCESSIBILITY_ROLE_OPTION,
      ta_rect(10, 250, 200, 28), "Normal", NULL);
    assert(node);
    node->is_selected = 1;
    ta_end(ctx);

    bridge = ta_macos_accessibility_create((__bridge void*) view, ctx);
    assert(bridge);
    ta_macos_accessibility_update(bridge);

    children = ta_macos_accessibility_children(bridge);
    assert(children.count == 7);
    button_element = children[0];
    checkbox_element = children[1];
    assert([button_element accessibilityRole] == NSAccessibilityButtonRole);
    assert([[button_element accessibilityLabel] isEqualToString:@"Apply"]);
    assert([button_element isAccessibilityEnabled]);
    assert([button_element isAccessibilityFocused]);
    assert([checkbox_element accessibilityRole] ==
      NSAccessibilityCheckBoxRole);
    assert([[checkbox_element accessibilityLabel] isEqualToString:@"Visible"]);
    assert(![checkbox_element isAccessibilityEnabled]);
    assert([[checkbox_element accessibilityValue] boolValue]);
    assert([children[2] accessibilityRole] == NSAccessibilitySliderRole);
    assert([[children[2] accessibilityMinValue] doubleValue] == 0.0);
    assert([[children[2] accessibilityMaxValue] doubleValue] == 100.0);
    assert([[children[2] accessibilityValue] doubleValue] == 25.0);
    assert([children[3] accessibilityRole] == NSAccessibilityRadioButtonRole);
    assert([[children[3] accessibilitySubrole]
      isEqualToString:NSAccessibilityTabButtonSubrole]);
    assert([children[3] isAccessibilitySelected]);
    assert([children[4] accessibilityRole] ==
      NSAccessibilityDisclosureTriangleRole);
    assert([children[4] isAccessibilityExpanded]);
    assert([children[5] accessibilityRole] == NSAccessibilityPopUpButtonRole);
    assert([[children[5] accessibilityValue] isEqualToString:@"Normal"]);
    assert([children[6] accessibilityRole] == NSAccessibilityMenuItemRole);
    assert([children[6] isAccessibilitySelected]);
    assert(ta_macos_accessibility_focused_element(bridge) == button_element);

    /* Increment/decrement use the bounded core action queue. */
    assert([children[2] isAccessibilitySelectorAllowed:
      @selector(accessibilityPerformIncrement)]);
    assert([children[2] accessibilityPerformIncrement]);
    assert(ta_accessibility_consume_increment(ctx, 13) == 1);
    assert([children[2] accessibilityPerformDecrement]);
    assert(ta_accessibility_consume_decrement(ctx, 13) == 1);
    assert(![button_element isAccessibilitySelectorAllowed:
      @selector(accessibilityPerformIncrement)]);

    /* Containers publish ordered children, parent links and native roles. */
    ta_begin(ctx);
    group_node = ta_accessibility_open_group(ctx, 10,
      TA_ACCESSIBILITY_ROLE_GROUP, ta_rect(0, 0, 220, 140), "Panel");
    assert(group_node);
    node = ta_accessibility_register(ctx, 11, TA_ACCESSIBILITY_ROLE_BUTTON,
      ta_rect(10, 10, 100, 28), "Apply", NULL);
    assert(node);
    node->is_focused = 1;
    node = ta_accessibility_register(ctx, 12, TA_ACCESSIBILITY_ROLE_CHECKBOX,
      ta_rect(10, 50, 100, 28), "Visible", NULL);
    assert(node);
    node->is_checked = 1;
    node = ta_accessibility_register(ctx, 13, TA_ACCESSIBILITY_ROLE_SLIDER,
      ta_rect(10, 90, 200, 28), "Scale", "25%");
    assert(node);
    node->has_numeric_value = 1;
    node->numeric_value = 25.0;
    node->numeric_minimum = 0.0;
    node->numeric_maximum = 100.0;
    ta_accessibility_close_group(ctx);

    node = ta_accessibility_register(ctx, 14, TA_ACCESSIBILITY_ROLE_HEADING,
      ta_rect(0, 150, 200, 24), "Transform", NULL);
    assert(node && node->parent == -1);
    node->is_expanded = 1;
    assert(ta_accessibility_open_group(ctx, 15, TA_ACCESSIBILITY_ROLE_LIST,
      ta_rect(0, 180, 200, 60), "Options"));
    node = ta_accessibility_register(ctx, 16, TA_ACCESSIBILITY_ROLE_OPTION,
      ta_rect(0, 180, 200, 28), "Normal", NULL);
    assert(node);
    node->is_selected = 1;
    ta_accessibility_close_group(ctx);
    assert(ta_accessibility_open_group(ctx, 17, TA_ACCESSIBILITY_ROLE_TABLE,
      ta_rect(0, 240, 200, 60), "Table"));
    assert(ta_accessibility_open_group(ctx, 18, TA_ACCESSIBILITY_ROLE_ROW,
      ta_rect(0, 240, 200, 28), "Row"));
    node = ta_accessibility_register(ctx, 19, TA_ACCESSIBILITY_ROLE_BUTTON,
      ta_rect(0, 240, 100, 28), "Cell", NULL);
    assert(node);
    ta_accessibility_close_group(ctx);
    ta_accessibility_close_group(ctx);
    assert(ta_accessibility_open_group(ctx, 20,
      TA_ACCESSIBILITY_ROLE_TAB_GROUP, ta_rect(0, 300, 200, 28), "Tabs"));
    node = ta_accessibility_register(ctx, 21, TA_ACCESSIBILITY_ROLE_TAB,
      ta_rect(0, 300, 100, 28), "Video", NULL);
    assert(node);
    node->is_selected = 1;
    ta_accessibility_close_group(ctx);
    node = ta_accessibility_register(ctx, 22, TA_ACCESSIBILITY_ROLE_TEXT_FIELD,
      ta_rect(0, 340, 200, 28), "Name", "a\xF0\x9F\x98\x80");
    assert(node);
    node->has_text_selection = 1;
    node->text_caret = 1;
    node->text_selection_start = 1;
    node->text_selection_end = 5;
    node->has_numeric_value = 1;
    node->numeric_value = 3.0;
    node->numeric_minimum = 0.0;
    node->numeric_maximum = 10.0;
    ta_end(ctx);

    ta_macos_accessibility_update(bridge);
    children = ta_macos_accessibility_children(bridge);
    assert(children.count == 6);
    group_element = children[0];
    assert([group_element accessibilityRole] == NSAccessibilityGroupRole);
    assert([[group_element accessibilityChildren] count] == 3);
    assert([[group_element accessibilityChildren] objectAtIndex:0] ==
      button_element);
    assert([button_element accessibilityParent] == group_element);
    assert([children[1] accessibilityRole] == NSAccessibilityStaticTextRole ||
      [children[1] accessibilityRole] == NSAccessibilityHeadingRole);
    assert([children[1] isAccessibilityExpanded]);
    assert([children[2] accessibilityRole] == NSAccessibilityListRole);
    assert([[children[2] accessibilityChildren] count] == 1);
    assert([[[children[2] accessibilityChildren] objectAtIndex:0]
      accessibilityRole] == NSAccessibilityMenuItemRole);
    assert([children[3] accessibilityRole] == NSAccessibilityTableRole);
    assert([[children[3] accessibilityChildren] count] == 1);
    {
      id row_element = [[children[3] accessibilityChildren] objectAtIndex:0];
      assert([row_element accessibilityRole] == NSAccessibilityRowRole);
      assert([[row_element accessibilityChildren] count] == 1);
      assert([[[row_element accessibilityChildren] objectAtIndex:0]
        accessibilityRole] == NSAccessibilityButtonRole);
    }
    assert([children[4] accessibilityRole] == NSAccessibilityTabGroupRole);
    assert([[children[4] accessibilityChildren] count] == 1);
    assert([children[5] accessibilityRole] == NSAccessibilityTextFieldRole);
    assert([[children[5] accessibilitySelectedText]
      isEqualToString:@"\xF0\x9F\x98\x80"]);
    assert([children[5] accessibilitySelectedTextRange].location == 1);
    assert([children[5] accessibilitySelectedTextRange].length == 2);
    assert([children[5] isAccessibilitySelectorAllowed:
      @selector(accessibilityPerformIncrement)]);

    /* An unchanged frame reuses both element and children-array identity. */
    {
      NSArray *group_children = [group_element accessibilityChildren];
      NSArray *root_children = children;
      ta_begin(ctx);
      assert(ta_accessibility_open_group(ctx, 10,
        TA_ACCESSIBILITY_ROLE_GROUP, ta_rect(0, 0, 220, 140), "Panel"));
      node = ta_accessibility_register(ctx, 11,
        TA_ACCESSIBILITY_ROLE_BUTTON, ta_rect(10, 10, 100, 28), "Apply",
        NULL);
      assert(node);
      node->is_focused = 1;
      node = ta_accessibility_register(ctx, 12,
        TA_ACCESSIBILITY_ROLE_CHECKBOX, ta_rect(10, 50, 100, 28), "Visible",
        NULL);
      assert(node);
      node->is_checked = 1;
      node = ta_accessibility_register(ctx, 13,
        TA_ACCESSIBILITY_ROLE_SLIDER, ta_rect(10, 90, 200, 28), "Scale",
        "25%");
      assert(node);
      node->has_numeric_value = 1;
      node->numeric_value = 25.0;
      node->numeric_minimum = 0.0;
      node->numeric_maximum = 100.0;
      ta_accessibility_close_group(ctx);
      node = ta_accessibility_register(ctx, 14,
        TA_ACCESSIBILITY_ROLE_HEADING, ta_rect(0, 150, 200, 24), "Transform",
        NULL);
      assert(node);
      assert(ta_accessibility_open_group(ctx, 15, TA_ACCESSIBILITY_ROLE_LIST,
        ta_rect(0, 180, 200, 60), "Options"));
      node = ta_accessibility_register(ctx, 16, TA_ACCESSIBILITY_ROLE_OPTION,
        ta_rect(0, 180, 200, 28), "Normal", NULL);
      assert(node);
      node->is_selected = 1;
      ta_accessibility_close_group(ctx);
      assert(ta_accessibility_open_group(ctx, 17, TA_ACCESSIBILITY_ROLE_TABLE,
        ta_rect(0, 240, 200, 60), "Table"));
      assert(ta_accessibility_open_group(ctx, 18, TA_ACCESSIBILITY_ROLE_ROW,
        ta_rect(0, 240, 200, 28), "Row"));
      node = ta_accessibility_register(ctx, 19, TA_ACCESSIBILITY_ROLE_BUTTON,
        ta_rect(0, 240, 100, 28), "Cell", NULL);
      assert(node);
      ta_accessibility_close_group(ctx);
      ta_accessibility_close_group(ctx);
      assert(ta_accessibility_open_group(ctx, 20,
        TA_ACCESSIBILITY_ROLE_TAB_GROUP, ta_rect(0, 300, 200, 28), "Tabs"));
      node = ta_accessibility_register(ctx, 21, TA_ACCESSIBILITY_ROLE_TAB,
        ta_rect(0, 300, 100, 28), "Video", NULL);
      assert(node);
      node->is_selected = 1;
      ta_accessibility_close_group(ctx);
      node = ta_accessibility_register(ctx, 22,
        TA_ACCESSIBILITY_ROLE_TEXT_FIELD, ta_rect(0, 340, 200, 28), "Name",
        "a\xF0\x9F\x98\x80");
      assert(node);
      node->has_text_selection = 1;
      node->text_caret = 1;
      node->text_selection_start = 1;
      node->text_selection_end = 5;
      ta_end(ctx);
      ta_macos_accessibility_update(bridge);
      assert(ta_macos_accessibility_children(bridge) == root_children);
      assert([group_element accessibilityChildren] == group_children);
      assert([ta_macos_accessibility_children(bridge) objectAtIndex:0] ==
        group_element);
    }

    /* Press and set-value actions go back through the core action queue. */
    assert([button_element accessibilityPerformPress]);
    assert(ta_accessibility_consume_press(ctx, 11));
    [button_element setAccessibilityValue:@"typed"];
    assert(ta_accessibility_consume_set_value(ctx, 11, value,
      (int) sizeof(value)));
    assert(strcmp(value, "typed") == 0);

    /* A node that disappears leaves the children array. */
    ta_begin(ctx);
    ta_accessibility_register(ctx, 11, TA_ACCESSIBILITY_ROLE_BUTTON,
      ta_rect(10, 10, 100, 28), "Apply", NULL);
    ta_end(ctx);
    ta_macos_accessibility_update(bridge);
    children = ta_macos_accessibility_children(bridge);
    assert(children.count == 1);
    assert(ta_macos_accessibility_focused_element(bridge) == nil);

    ta_macos_accessibility_destroy(bridge);
    printf("macOS accessibility bridge ok: children, states, actions\n");
  }
  return 0;
}
