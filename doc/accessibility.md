# Accessibility

Status: tree slice implemented. The core publishes a per-frame accessibility
tree and the macOS host maps it to `NSAccessibilityElement` objects. Nodes carry
a fixed-pool parent index, container roles, text selection and bounded
increment/decrement actions. The tree is real hierarchy, not a flat run, but the
component coverage is still deliberately narrow.

## Portable model

`ta_Context` owns a fixed registry of `TA_ACCESSIBILITY_NODE_CAPACITY` (256)
nodes. `ta_begin` clears it, widgets register while they draw, and hosts read it
after `ta_end`. Registration never allocates: labels and values are copied into
fixed UTF-8 buffers, truncated at a code-point boundary.

A node carries:

- stable `ta_Id` identity, role and registry-index parent (`-1` for a root),
- bounds in taushi layout coordinates,
- label and value strings,
- focused, disabled, checked, selected and expanded facts,
- an optional numeric value/range for sliders and numeric fields,
- optional caret and selection offsets for text fields,
- a description/help string, numeric step, invalid/read-only/required/busy
  flags, popup/active-descendant relations, set position/size, and live-region
  politeness (`TA_ACCESSIBILITY_LIVE_POLITE` / `ASSERTIVE`).
Additional roles are available for richer hosts: dialog, alert dialog, alert,
status, progress bar, switch, spin button, combobox, listbox, menu, menu item
(plus checkable/radio variants), tab panel, toolbar, search field, multiline
text field, link, static text and color well. The macOS bridge maps them to
AppKit roles and exposes the description as accessibility help.

Parent links are indices into the fixed node pool, not pointers. Indices are
stable within a frame: registration only appends, and re-registering an id
updates its slot in place. A node is always attached to the innermost open
container scope or to the root, so no node can become unreachable through a
dangling parent. Re-registering a container id inside its own descendant would
form a cycle; that node detaches to the root and sets the truncated flag
instead.

Re-registering the same id in the same frame updates that node in place,
including its parent. Registration order is the child order hosts publish.
`ta_accessibility_node_index` resolves an id to its registry index, while
`ta_accessibility_node_at` and `ta_accessibility_find_node` expose read-only
nodes after the frame is built.

Overflow does not fail rendering or abort. A full node pool returns `NULL` and
sets `ta_accessibility_is_truncated(context)`. A container whose registration
failed still pushes a balanced scope, so its children attach to the previous
parent instead of vanishing. Container scopes deeper than
`TA_ACCESSIBILITY_GROUP_DEPTH` (16) also set the truncated flag; their children
stay under the deepest tracked parent.

### Containers and roles

`ta_accessibility_open_group` registers a container and makes it the parent of
subsequent registrations until the matching close:

```c
ta_accessibility_open_group(ctx, node_id, TA_ACCESSIBILITY_ROLE_GROUP,
  bounds, label);
ta_accessibility_register(ctx, child_id, TA_ACCESSIBILITY_ROLE_BUTTON,
  child_bounds, "Apply", NULL);
ta_accessibility_close_group(ctx);
```

Closing an unopened group is ignored. An unclosed scope is reported through
`ta_accessibility_is_truncated` in `ta_end` and reset in the next `ta_begin`;
it never corrupts the following frame.

| Role | Controls |
|---|---|
| `TA_ACCESSIBILITY_ROLE_BUTTON` | core `ta_button_ex`, `ta_ui_button`, icon buttons |
| `TA_ACCESSIBILITY_ROLE_CHECKBOX` | core `ta_checkbox`, `ta_ui_checkbox` |
| `TA_ACCESSIBILITY_ROLE_RADIO_BUTTON` | `ta_ui_radio`, `ta_ui_toggle_group`, radio-group rows |
| `TA_ACCESSIBILITY_ROLE_TEXT_FIELD` | core textbox/editor, `ta_ui_text_input`, `ta_ui_text_area` |
| `TA_ACCESSIBILITY_ROLE_SPIN_BUTTON` | `ta_ui_number_input`, `ta_ui_number_input_ex` (range, step, description) |
| `TA_ACCESSIBILITY_ROLE_COLOR_WELL` | `ta_ui_color_input` (popup + active palette swatch) |
| `TA_ACCESSIBILITY_ROLE_SLIDER` | core `ta_slider_ex`, `ta_ui_slider`, `ta_ui_slider_ex` |
| `TA_ACCESSIBILITY_ROLE_TAB` | `ta_ui_tabs` rows |
| `TA_ACCESSIBILITY_ROLE_DISCLOSURE` | core `ta_header_ex` |
| `TA_ACCESSIBILITY_ROLE_POPUP_BUTTON` | `ta_ui_select` collapsed control, `ta_ui_menu` opener |
| `TA_ACCESSIBILITY_ROLE_OPTION` | `ta_ui_select` options, visible `ta_ui_menu` rows |
| `TA_ACCESSIBILITY_ROLE_GROUP` | `ta_ui_toggle_group`, `ta_ui_radio_group` |
| `TA_ACCESSIBILITY_ROLE_TAB_GROUP` | `ta_ui_tabs` strip |
| `TA_ACCESSIBILITY_ROLE_LIST` | `ta_ui_select` open option list, `ta_ui_menu` open rows |
| `TA_ACCESSIBILITY_ROLE_HEADING` | `ta_ui_section_header` |
| `TA_ACCESSIBILITY_ROLE_ROW` | available to callers; no built-in component emits it yet |
| `TA_ACCESSIBILITY_ROLE_TABLE` | available to callers; no table component yet |

Labels come from the control's visible text. Values come from the control's
current state: text buffer, formatted slider value, selected option label, and
so on. A labeled select also uses its visible prefix as the label. Static
labels, panel/window titles, timeline clips and badges are not nodes yet.

Text fields publish `has_text_selection`, `text_caret`,
`text_selection_start` and `text_selection_end` as UTF-8 byte offsets into
`value`, matching every other text offset in taushi. A collapsed selection has
`start == end == caret`. Only the focused field publishes a range; the core
fills the fields from the same text-box state that draws the caret, so a
component's second registration cannot lose them.

### Actions

Hosts can queue press, set-value and increment/decrement actions:

```c
void ta_accessibility_request_press(ta_Context *context, ta_Id id);
int ta_accessibility_consume_press(ta_Context *context, ta_Id id);
void ta_accessibility_request_set_value(ta_Context *context, ta_Id id,
  const char *value);
int ta_accessibility_consume_set_value(ta_Context *context, ta_Id id,
  char *value, int capacity);
void ta_accessibility_request_increment(ta_Context *context, ta_Id id);
int ta_accessibility_consume_increment(ta_Context *context, ta_Id id);
void ta_accessibility_request_decrement(ta_Context *context, ta_Id id);
int ta_accessibility_consume_decrement(ta_Context *context, ta_Id id);
```

The request queue is fixed at `TA_ACCESSIBILITY_ACTION_CAPACITY` (8).
Increment and decrement requests coalesce per node; consume returns the number
of pending steps so a widget can apply them in one frame. Widgets consume
matching actions on the next frame:

- button: activate (`TA_RES_ACTIVE` / `TA_RES_SUBMIT`),
- checkbox/radio/tab: toggle or select,
- text field/number field: replace the buffer and focus the field,
- slider: parse, clamp and apply the value; increment/decrement step by the
  configured step, or range / 100 when continuous,
- number field: increment/decrement step by the configured step or 1,
- section header: expand/collapse,
- select: choose the matching option; the popup's option nodes press to select,
- menu: the opener toggles the popup, rows open a submenu or commit an item.

Unconsumed actions are discarded in `ta_end`, so a stale action cannot fire on a
later frame after the control moved or disappeared. While a popup modal is
open, actions aimed at controls drawn behind it are ignored; the popup's own
controls still receive actions. `ta_accessibility_suspend(context, 1)` mutes
registration, group scopes and actions while a host modal is open.

Live-region announcements use `ta_accessibility_announce(context, text,
politeness)`. The fixed queue deduplicates identical text, upgrades politeness
on duplicates, drops the oldest polite entry when full and is cleared at
`ta_begin`. Hosts read it after `ta_end` with
`ta_accessibility_announcement_count`/`_at`; the macOS bridge posts
`NSAccessibilityAnnouncementRequestedNotification`.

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
node id. The view's children are the root nodes in registration order; each
container element gets its direct children in registration order and an
`accessibilityParent` that mirrors the portable parent link. Element and
children-array identity survives steady frames: the hierarchy is rebuilt only
when a node id or parent link changes. Elements whose nodes disappear are
detached from the old parent and children array.

Role mapping uses native AppKit roles:

- button -> `NSAccessibilityButtonRole`
- checkbox/radio -> `NSAccessibilityCheckBoxRole` /
  `NSAccessibilityRadioButtonRole`
- text field -> `NSAccessibilityTextFieldRole`
- slider -> `NSAccessibilitySliderRole` with numeric value and min/max
- tab -> `NSAccessibilityRadioButtonRole` with
  `NSAccessibilityTabButtonSubrole`
- disclosure -> `NSAccessibilityDisclosureTriangleRole`
- select/menu opener -> `NSAccessibilityPopUpButtonRole`
- option -> `NSAccessibilityMenuItemRole`
- group -> `NSAccessibilityGroupRole`
- row -> `NSAccessibilityRowRole`
- list -> `NSAccessibilityListRole`
- table -> `NSAccessibilityTableRole`
- tab group -> `NSAccessibilityTabGroupRole`
- heading -> `NSAccessibilityHeadingRole` on macOS 26 and later;
  `NSAccessibilityStaticTextRole` on older systems

`accessibilityPerformPress` queues a core press.
`accessibilityPerformIncrement`/`accessibilityPerformDecrement` queue step
actions for sliders and numeric text fields; other roles report the selectors as
disallowed. `setAccessibilityValue:` queues a core set-value action for text
fields, sliders, tabs, checkboxes and selects. Setting accessibility focus on an
element also sets taushi focus. The bridge posts focus-change,
value-change and selected-text-change notifications.

Text fields publish `accessibilitySelectedText` and
`accessibilitySelectedTextRange` when the core node has a selection. AppKit
ranges count UTF-16 code units, so the bridge converts from the core's UTF-8
byte offsets, including surrogate pairs. Setting a range or selected text from
AppKit focuses the field but does not mutate the selection; that needs an
ordered selection action the core does not have yet.

Frames are converted from flipped view coordinates to screen coordinates each
update. If the view has no window yet, frames are zero until the next update.

## Memory and lifetime

- Registry storage, the parent stack and action queue are inside `ta_Context`,
  allocated with the context from the caller's arena. The frame path performs
  no general-purpose allocation.
- The macOS element pool is created once at boot. AppKit objects are behind the
  platform boundary.
- Parent links are fixed-width indices. Opening and closing a container updates
  an index and a bounded stack; it never allocates.
- The bridge creates `NSString`/`NSNumber` objects only when a label, value or
  selection changes, and rebuilds children arrays only when membership or
  hierarchy changes. It does not allocate on every update.
- Bridges and elements must be used on the main thread and outlive the view.
  Destroy the bridge before releasing the view.

## Known limitations

- `ROW` and `TABLE` are published and mapped, but there is no table, outline or
  tree-table component with cell/column relationships yet. Menu submenus are
  flattened into one ordered list per menu rather than nested lists.
- `ta_ui_icon_button_ex` and `ta_ui_text_input_ex` take explicit accessible
  labels and descriptions; the plain icon-button wrapper without a label is
  still nameless, and `ta_ui_select`/`ta_ui_menu` only name themselves from a
  visible label or prefix.
- Text and number fields expose label, value, caret/selection, description,
  invalid state and (for numbers) range and step. Accessibility-driven
  selection replacement and text editing are not wired; only value/focus and
  increment/decrement are.
- Checkboxes and tabs expose checked/selected state through generic
  accessibility value and selected state; richer native attributes are not
  tailored per control yet.
- Popup modality is enforced for pointer input and accessibility actions on
  background controls; keyboard focus is kept on the popup/opener, and Tab
  traversal is limited to registered controls while the popup is modal.
- Clipped or scrolled-out controls still register if the widget ran. There is
  no visibility culling specific to accessibility.
- There is no toolbar component; the demo's hand-drawn toolbar is not grouped.
  Section headers are headings, but their following content is not
  automatically wrapped in a group by the component API.
- No live-region announcements, custom rotors, timeline semantics, spellcheck
  or text-editing accessibility.
- `test/macos_accessibility_test.m` checks the bridge headlessly (hierarchy,
  roles, states, selection, focus, actions and element reuse). It has not been
  validated with VoiceOver automation on a running desktop session.

## Tests

- `test/accessibility_test.c`: registry fill, duplicate ids, parent links,
  nested groups, group-depth and node-capacity exhaustion without corruption,
  ordered children, focus/disabled/checked/selected flags, caret/selection
  values, capacity overflow, action lifecycle, increment/decrement coalescing,
  core and themed widget registration, press/set-value dispatch, and component
  groups (toggle, radio, tab strip, select list, menu list).
- `test/macos_accessibility_test.m`: element count/order, nested children and
  parent links, native container roles, labels, enabled/focused states, text
  selection conversion, element and children-array reuse, press and
  increment/decrement actions, set-value actions, and removal from the tree.
