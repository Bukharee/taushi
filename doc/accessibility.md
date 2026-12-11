# Accessibility

Status: first vertical slice. The core publishes a per-frame accessibility
description, and the macOS host maps it to `NSAccessibilityElement` objects.
This is real platform exposure, not a placeholder, but the tree is still flat
and the control coverage is deliberately narrow.

## Portable model

`ta_Context` owns a fixed registry of `TA_ACCESSIBILITY_NODE_CAPACITY` (256)
nodes. `ta_begin` clears it, widgets register while they draw, and hosts read it
after `ta_end`. Registration never allocates: labels and values are copied into
fixed UTF-8 buffers, truncated at a code-point boundary.

A node carries:

- stable `ta_Id` identity and role,
- bounds in taushi layout coordinates,
- label and value strings,
- focused, disabled, checked, selected and expanded facts,
- an optional numeric value/range for sliders.

Re-registering the same id in the same frame updates that node in place.
Overflow does not fail rendering or abort; it sets
`ta_accessibility_is_truncated(context)`.

Public entry points live in `taushi.h`:

```c
ta_AccessibilityNode* ta_accessibility_register(ta_Context *context, ta_Id id,
  int role, ta_Rect bounds, const char *label, const char *value);
int ta_accessibility_node_count(const ta_Context *context);
const ta_AccessibilityNode* ta_accessibility_node_at(const ta_Context *context,
  int index);
const ta_AccessibilityNode* ta_accessibility_find_node(const ta_Context *context,
  ta_Id id);
int ta_accessibility_is_truncated(const ta_Context *context);
```

### Roles and current coverage

| Role | Controls |
|---|---|
| `TA_ACCESSIBILITY_ROLE_BUTTON` | core `ta_button_ex`, `ta_ui_button`, icon buttons |
| `TA_ACCESSIBILITY_ROLE_CHECKBOX` | core `ta_checkbox`, `ta_ui_checkbox` |
| `TA_ACCESSIBILITY_ROLE_RADIO_BUTTON` | `ta_ui_radio` |
| `TA_ACCESSIBILITY_ROLE_TEXT_FIELD` | core textbox/number, `ta_ui_text_input`, `ta_ui_number_input` |
| `TA_ACCESSIBILITY_ROLE_SLIDER` | core `ta_slider_ex`, `ta_ui_slider` |
| `TA_ACCESSIBILITY_ROLE_TAB` | `ta_ui_tabs` |
| `TA_ACCESSIBILITY_ROLE_DISCLOSURE` | core header, `ta_ui_section_header` |
| `TA_ACCESSIBILITY_ROLE_POPUP_BUTTON` | `ta_ui_select` collapsed control |
| `TA_ACCESSIBILITY_ROLE_OPTION` | `ta_ui_select` options while the popup is open |

Labels come from the control's visible text. Values come from the control's
current state: text buffer, formatted slider value, selected option label, and
so on. Static labels, panel/window titles, timeline clips and badges are not
nodes yet.

### Actions

Hosts can queue one press or set-value action per node:

```c
void ta_accessibility_request_press(ta_Context *context, ta_Id id);
int ta_accessibility_consume_press(ta_Context *context, ta_Id id);
void ta_accessibility_request_set_value(ta_Context *context, ta_Id id,
  const char *value);
int ta_accessibility_consume_set_value(ta_Context *context, ta_Id id,
  char *value, int capacity);
```

The request queue is fixed at `TA_ACCESSIBILITY_ACTION_CAPACITY` (8). Widgets
consume matching actions on the next frame:

- button: activate (`TA_RES_ACTIVE` / `TA_RES_SUBMIT`),
- checkbox/radio/tab: toggle or select,
- text field/number field: replace the buffer and focus the field,
- slider: parse, clamp and apply the value,
- section header: expand/collapse,
- select: choose the matching option; the popup's option nodes press to select.

Unconsumed actions are discarded in `ta_end`, so a stale press cannot fire on a
later frame after the control moved or disappeared.

## macOS bridge

`src/platform/macos/taushi_accessibility.{h,m}` is a small Objective-C bridge
used by the demo host:

```objc
ta_MacAccessibility *bridge = ta_macos_accessibility_create(
  (__bridge void*) view, ctx);
/* after ta_end every frame */
ta_macos_accessibility_update(bridge);
```

At creation the bridge allocates one `NSAccessibilityElement` per registry slot
and marks the view as an accessibility group. Updates reuse those elements by
node id, set roles/labels/values/frames/enabled/focused/selected/expanded state,
and rebuild the children array only when the node membership changes. The view
returns `ta_macos_accessibility_focused_element()` from
`accessibilityFocusedUIElement`.

Role mapping uses native AppKit roles:

- button -> `NSAccessibilityButtonRole`
- checkbox/radio -> `NSAccessibilityCheckBoxRole` /
  `NSAccessibilityRadioButtonRole`
- text field -> `NSAccessibilityTextFieldRole`
- slider -> `NSAccessibilitySliderRole` with numeric value and min/max
- tab -> `NSAccessibilityRadioButtonRole` with
  `NSAccessibilityTabButtonSubrole`
- disclosure -> `NSAccessibilityDisclosureTriangleRole`
- select -> `NSAccessibilityPopUpButtonRole`
- option -> `NSAccessibilityMenuItemRole`

`accessibilityPerformPress` queues a core press. `setAccessibilityValue:`
queues a core set-value action for text fields, sliders, tabs, checkboxes and
selects. Setting accessibility focus on an element also sets taushi focus.
The bridge posts focus-change and value-change notifications.

Frames are converted from flipped view coordinates to screen coordinates each
update. If the view has no window yet, frames are zero until the next update.

## Memory and lifetime

- Registry storage is inside `ta_Context`, allocated with the context from the
  caller's arena. The frame path performs no general-purpose allocation.
- The macOS element pool is created once at boot. AppKit objects are behind the
  platform boundary.
- The bridge creates `NSString`/`NSNumber` objects only when a label or value
  changes, and allocates the accessibility children array only when membership
  changes. It does not allocate on every update.
- Bridges and elements must be used on the main thread and outlive the view.
  Destroy the bridge before releasing the view.

## Known limitations

- The tree is flat. There are no groups, tab groups, rows, tables, outlines,
  panels or window-level relationships.
- Icon-only buttons and text fields without a placeholder have no label. A
  host can re-register the same id with a label after the widget draws, but the
  portable widget API has no dedicated label parameter yet.
- Text fields expose their string but not selection ranges, caret position,
  help text, validation state or units.
- Sliders do not implement increment/decrement actions; only value replacement.
- Checkboxes and tabs expose checked/selected state through accessibility
  value and selected state; richer native attributes are not tailored per
  control yet.
- Popup modality is visual and pointer-enforced; accessibility actions on
  controls behind an open select popup are not blocked yet.
- Clipped or scrolled-out controls still register if the widget ran. There is
  no visibility culling specific to accessibility.
- No live-region announcements, custom rotors, tables, timeline semantics,
  spellcheck or text-editing accessibility.
- `test/macos_accessibility_test.m` checks the bridge headlessly (children,
  roles, states, focus, actions). It has not been validated with VoiceOver
  automation on a running desktop session.

## Tests

- `test/accessibility_test.c`: registry fill, duplicate ids, focus/disabled/
  checked/selected flags, capacity overflow, action lifecycle, core and themed
  widget registration, press/set-value dispatch.
- `test/macos_accessibility_test.m`: element count/order, roles, labels,
  enabled/focused states, press and set-value actions, and removal from the
  children array.
