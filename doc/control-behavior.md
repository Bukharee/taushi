# Fundamental control behavior specification

Status: normative for the controls listed below. This document defines what
the user should be able to do, independent of the current visual skin. Visual
tokens live in `ta_UiTheme`; text-box internals live in `doc/textbox.md`.

This is the answer to "is there a spec for this?" Yes, but no single spec
covers a GPU-drawn cross-platform UI. We combine:

- **WAI-ARIA Authoring Practices Guide (APG)** for keyboard semantics and
  component patterns: <https://www.w3.org/WAI/ARIA/apg/patterns/>
- **HTML Living Standard, form controls and selection** for the plain-text
  editing model: <https://html.spec.whatwg.org/multipage/forms.html>
- **Apple Human Interface Guidelines** for text fields, focus and selection:
  <https://developer.apple.com/design/human-interface-guidelines/text-fields>,
  <https://developer.apple.com/design/human-interface-guidelines/focus-and-selection>
- **Microsoft Windows design guidance** for text boxes and number boxes:
  <https://learn.microsoft.com/en-us/windows/apps/design/controls/text-box>,
  <https://learn.microsoft.com/en-us/windows/apps/design/controls/number-box>
- **Material Design 3** for text-field state and error presentation:
  <https://m3.material.io/components/text-fields/overview>
- **GNOME HIG** for desktop text-field conventions:
  <https://developer.gnome.org/hig/patterns/controls/text-fields.html>
- **WCAG 2.2** for focus visibility and target size:
  <https://www.w3.org/WAI/WCAG22/Understanding/focus-visible.html>,
  <https://www.w3.org/WAI/WCAG22/Understanding/target-size-minimum.html>
- **AppKit `NSTextInputClient`** for macOS input-method and command
  integration:
  <https://developer.apple.com/documentation/appkit/nstextinputclient>

Where those documents disagree, the platform the app is running on wins for
key bindings, and Taushi's visual skin wins for appearance. The behavior in
this document is the portable contract the core must preserve.

## Platform boundary

Do not reimplement platform text services, and do not embed a native text
control for every field.

Native platform owns:

- translating a physical key event into a semantic editing command,
- keyboard layouts, dead keys, compose sequences and input methods (IME),
- the system clipboard,
- platform word/line deletion and movement conventions,
- native undo/redo selectors (`undo:`, `redo:`) mapped to semantic commands,
- accessibility exposure through the portable node registry and the macOS
  `NSAccessibility` bridge,
- native context menus (implemented for focused text fields),
- spellcheck through a host service (implemented; grammar and suggestions are
  future).

Taushi core owns:

- the UTF-8 buffer and its fixed capacity,
- selection, anchor, caret, wrap and scroll state for single-line and
  multi-line fields,
- applying semantic commands to that buffer,
- the bounded edit history and undo/redo application,
- text measurement, selection/caret rendering and GPU command emission,
- the portable behavior contract used by macOS, Windows and Linux.

On macOS, AppKit resolves Option+Delete into `deleteWordBackward:`. The host
maps that selector directly to `TA_EDIT_DELETE_WORD_BACKWARD` and queues it
with `ta_input_edit()`. It does not reduce the command to a Backspace plus an
Alt guess. This is the intended hybrid: native decides *what command the user
invoked*; Taushi decides *how the buffer changes and how it is drawn*.

### Ordered edit queue

Text and edit commands share one fixed-capacity ordered queue in
`ta_Context`. `ta_input_text()` appends a text event; `ta_input_edit()` appends
a semantic command. The text box consumes them in arrival order, so typing,
deletion and movement cannot overtake each other within a frame, and holding
Backspace across a slow frame does not collapse our repeat events into one bit.

Hosts that still deliver raw key maps may call `ta_input_keydown()`; it maps
the key and current modifiers to the same semantic commands at the input
boundary. Native hosts should prefer `ta_input_edit()` and never infer a word
or line edit from modifier state inside the text box.

A native `NSTextView` overlay is not part of the current architecture. It
would bring spellcheck, accessibility and context menus for free on
macOS, but it would make the focused field a native view compositor on top of
the GPU surface, complicate clipping/z-order/theme matching, and leave Windows
with a different implementation. Revisit that only as a deliberate
`ta_TextEditor` backend decision, not as an ad-hoc field implementation.

## Common rules for every control

1. **Focus is visible and is not a value state.** Draw a focus ring outside the
   control, or a focus border. Do not tint the value/background solely to show
   focus. A tinted input background reads as selection or validation.
2. **No layout shift between states.** Hover, pressed and focus may change
   color, border and shadow, but not the control's rect or text position.
3. **Disabled controls are not focusable and do not react.** They keep their
   label visible with the disabled text token.
4. **Pointer and keyboard are equivalent.** Every mouse action must have a
   keyboard path, and every keyboard action must expose its state visually.
5. **State is explicit.** Normal, hover, pressed, focused, disabled, selected
   and checked are separate facts. Do not infer one from another when the
   platform already provides it.
6. **Hit targets follow the control rect.** Minimum target is 24x24 logical
   points for dense editor UI, 32x32 for touch-oriented surfaces.
7. **Text clips inside the control.** Clip labels and values; never paint over
   an adjacent control. Truncation is deliberate (ellipsis or scroll).
8. **No allocation in the frame path.** Buffers and edit state are caller-owned
   or fixed in `ta_Context`.
9. **One focus owner.** Focus is a single `ta_Id`; widgets must call
   `ta_update_control` in the frame or lose focus.
10. **Focus is restored only by the host or a deliberate control action.**
    Clicking outside a text field commits/clears focus. Escape cancels.

### Clip semantics

- `ta_push_clip_rect` / `ta_pop_clip_rect` intersect only the CPU cull stack.
  They emit no painter command and only constrain CPU-side culling and rect
  intersection.
- `ta_clip_push` / `ta_clip_pop` intersect the same cull stack and also emit
  a matching `TA_GPU_CLIP_PUSH` / `TA_GPU_CLIP_POP` pair for the painter. Use
  them around scroll viewports, popups and any draw whose pixels must be
  bounded in the display list.
- Every painter clip push has a matching pop on every return path. Partially
  visible text and icon runs push and pop their own painter clip; fully
  visible runs are culled only. Each focus-outline corner arc pushes and pops
  one painter clip.
- Labels use cull-only pushes; the text service adds a painter clip only when
  a run is partially visible.
- Do not emit an absolute clip set from a control. It would replace the clip
  established by an enclosing scroll viewport or popup.

## State and token mapping

| State | Fill | Border/ring | Text |
|---|---|---|---|
| normal | `input` / `surface_raised` | `border` | `text` |
| hover | `input_hover` / `surface_hover` | `border_strong` | `text` |
| focused | normal fill | `focus_ring` outside | `text` |
| pressed | `surface_pressed` | `border_strong` | `text` |
| disabled | muted surface | none | `text_disabled` |
| selected | `selection` behind text | normal | `text` |
| checked | `brand` | `border_strong` | `brand_text` |

`input_focus` remains available for a custom theme that deliberately wants a
focused value surface, but the reference themes set it equal to `input`. Focus
is carried by `focus_ring`.

## Single-line text input

The buffer is UTF-8, NUL-terminated and caller-owned. Selection is a half-open
byte range; both ends are always grapheme boundaries. `cursor == anchor` means
no selection.

### Pointer

- **Click** places the caret at the nearest grapheme boundary.
- **Click and drag** extends the selection from the press anchor.
- **Shift+click** extends the existing selection instead of discarding it.
- **Double-click** selects the word under the pointer. If the pointer is on
  trailing whitespace, select the previous word.
- **Triple-click** selects the whole field.
- Clicking outside the field clears focus.

### Keyboard: movement

| Shortcut | macOS meaning | Windows/Linux meaning | Behavior |
|---|---|---|---|
| Left/Right | character | character | Move one grapheme cluster |
| Shift+Left/Right | extend | extend | Extend selection by one cluster |
| Option+Left/Right | word | — | Move to previous/next word boundary |
| Ctrl+Left/Right | — | word | Move to previous/next word boundary |
| Command+Left/Right | line edge | — | Move to start/end of field |
| Home/End | line edge | line edge | Move to start/end of field |
| Shift+Home/End | extend | extend | Extend selection to start/end |

When a selection exists and Shift is not held:

- Left collapses to the start of the selection.
- Right collapses to the end of the selection.
- Home/End collapse to the start/end of the field.

Shift+movement keeps the anchor and moves the cursor.

### Keyboard: deletion

| Shortcut | Behavior |
|---|---|
| Backspace | Delete selection if present; otherwise previous grapheme |
| Delete | Delete selection if present; otherwise next grapheme |
| Option+Backspace / Ctrl+Backspace | Delete previous word; leave the preceding space |
| Option+Delete / Ctrl+Delete | Delete next word and its trailing whitespace |
| Command+Backspace | Delete from caret to start of field |
| Command+Delete | Delete from caret to end of field |
| Cmd/Ctrl+A | Select all |
| Typing a printable character | Replace selection, then insert |
| Cmd/Ctrl+C / X / V | Copy, cut, paste through the host clipboard |

Word movement and word deletion are whitespace-delimited in the portable
first slice. Punctuation stays attached to the word it touches. Full UAX #29
word segmentation is a text-backend/editor feature, not a widget-specific
keymap.

### Keyboard: undo and redo

| Shortcut | Behavior |
|---|---|
| Cmd/Ctrl+Z | Undo the last edit |
| Shift+Cmd/Ctrl+Z | Redo the last undone edit |

- History records insert, grapheme delete, word/line delete, cut, paste and
  selection replacement. A selection replacement is one entry.
- Consecutive typing at the caret coalesces into one undo step up to a small
  byte limit. Paste remains its own step.
- A new edit after undo discards the redo suffix.
- The history is fixed-capacity and lives in `ta_TextBoxState`: no heap and no
  frame-path allocation. When full, the oldest entries are dropped. An edit
  larger than the whole text pool clears history; the edit still applies.
- History clears whenever the focused text box changes. Undo never touches a
  previously focused buffer.
- Native hosts map `undo:` and `redo:` directly to `TA_EDIT_UNDO` and
  `TA_EDIT_REDO`; fallback key-map hosts use `TA_KEY_UNDO` / `TA_KEY_REDO`, or
  send `TA_EDIT_UNDO` with Shift for redo.

### Keyboard: commit, cancel and focus

- **Enter**: submit (`TA_RES_SUBMIT`), then clear focus. Single-line fields
  never insert a newline.
- **Escape**: cancel composition, clear selection and focus.
- **Tab/Shift+Tab**: commit the field and move focus to the next/previous
  control in frame order. Single-line fields never insert a tab.
- **IME composition**: marked text is displayed at the caret and is not
  committed to the caller buffer until the platform commits it.
- **Focus loss**: buffer contents stay; edit state, selection and undo history
  are cleared by the next frame.

### Numeric mode

Numeric fields are text fields with a constrained grammar:

```text
sign? ( digits ( decimal digits? )? | decimal digits )
```

`decimal` is `.` and, when the field is configured with one, its locale
decimal separator. Both forms are accepted while editing. Intermediate values
such as `""`, `"-"`, `"+"`, `"."`, `"1."` and `"1,"` (comma locale) stay valid.
Rejected: letters, spaces, a second decimal point of either form, a sign
anywhere except the first byte.

- Invalid typed characters are ignored; the caret does not move for them.
- Pasted text is sanitized with the same rule. With the default `.` separator,
  for example `1,234.50` becomes `1234.50`.
- The caller parses and clamps on commit. A numeric text field must never write
  a value outside its declared range into the model.
- The portable numeric text box API accepts '.' plus an optional configured
  separator (`ta_textbox_raw_ex`); the component kit exposes it through
  `ta_ui_number_input_ex` and `ta_UiNumberInputConfig.decimal_separator`.
- Implemented: character filtering, paste sanitization, range clamping,
  Up/Down step, Shift for 10x step, Alt/Option for a 0.1x fine step,
  Page Up/Page Down for a 10x step, locale decimal separators,
  commit-on-blur and revert-on-invalid.

### Rendering

- Selection rectangle behind the text, clipped to the field.
- Caret at the cursor cluster, blinking only when focused.
- Horizontal scroll keeps the caret visible and is clamped to measured text.
- Placeholder only when the buffer is empty and the field is unfocused.
- Focus ring outside the field; the fill stays on `input`/`input_hover`.
- Disabled field has no caret, selection or editing interaction.
- Misspelled ranges from the host service get a `spell_error` underline while
  the field is focused. The host is queried only when the text changes.

## Number field / spin box

`ta_ui_number_input` implements the core behavior; `ta_ui_number_input_ex`
takes a `ta_UiNumberInputConfig` for locale-aware fields.

- Allowed grammar as in numeric mode. Set
  `ta_UiNumberInputConfig.decimal_separator` to `','` (or another one-byte
  separator) to format with it. Both `.` and the configured separator are
  accepted while editing; parsing normalizes to `.` first.
- Up/Down increments by `step`; Shift+Up/Down by 10x; Alt/Option+Up/Down by
  0.1x; Page Up/Page Down by 10x. Modifiers compose: Shift+Page Up is 100x,
  Alt+Page Up is 1x, and Shift+Alt+Up is 1x.
- Keyboard or programmatic focus selects all so typing replaces the current
  value. A pointer press in the value area places the caret and supports
  normal text selection, double/triple click and dragging.
- On Enter or blur, parse, clamp to `[min, max]`, round half away from zero to
  the configured precision, format with the configured separator, and write
  the rounded value back to the model. Invalid text and non-finite values
  revert to the last valid model value. Inverted bounds collapse to the
  minimum, negative precision is clamped to zero, and non-positive or
  non-finite steps fall back to 1.
- Up/Down, Page Up/Page Down and typed edits update the model immediately;
  step commands run at their position in the ordered edit queue, so typing
  and stepping in the same frame keep arrival order. The displayed buffer is
  normalized on commit.
- Never allow a model value that is not representable by the configured range.
- Drag-scrub lives on the left 32px strip (the label strip on property rows,
  or the whole field when it is narrower). A press is a click until pointer
  travel passes a 3px dead zone; a click without travel leaves the value
  unchanged. Horizontal travel is accumulated in an anchored accumulator so
  the drag does not drift, multiplied by `step` (1 when `step` is 0), with
  Shift scaling by 0.1x and Alt/Option by 10x; the multipliers compose and
  the result clamps to `[min, max]`. This is the inverse of the keyboard step
  modifiers. The model and formatted buffer update while dragging, release
  ends the scrub, and scrubbing is suppressed while a modal popup is open.
- The value area outside the scrub strip remains a text box: a press there
  places the caret, supports selection and edits the buffer as above. During
  a scrub the text box is non-interactive so the drag cannot start a text
  selection. The hovered scrub strip requests a horizontal-resize cursor and
  the value area a text cursor.
- Escape restores the model value from the start of the edit or scrub,
  discards typed text that has not been committed, reformats the buffer and
  clears focus.
- Number fields publish the spin-button role with label/description, numeric
  value, range and step; accessibility set-value validates and finalizes
  atomically, and increment/decrement step by the configured step. Optional
  `accessible_label`, `description` and `accessible_step` live on
  `ta_UiNumberInputConfig`.

## Button

- Pointer: pressed on mouse down inside, activated on mouse up inside.
  Moving outside cancels; re-entering does not activate.
- Keyboard: Enter activates the focused button; Space activates on key up and
  paints the pressed state while held. Auto-repeat keydowns do not activate
  controls again.
- Press and release must land on the same control. Dragging outside cancels.
- Focus rings use `focus_ring`; disabled controls are skipped by focus
  traversal and release focus if they become disabled while focused.
- Icon, label and gap follow theme tokens. Labels clip inside the button.
- Variants: default, secondary, outline, ghost, danger. Variant changes color,
  not geometry.
- Do not use hover color as the only pressed indication.

## Checkbox and radio

- Click toggles a checkbox or selects a radio; Space toggles or selects when
  focused.
- The whole label row is the target, not only the box or circle glyph.
- Checkbox: independent `checked` boolean.
- Radio: one selected value per group. `ta_ui_radio` is the single control;
  `ta_ui_radio_group` groups caller-laid-out rows and owns their keyboard
  behavior.
- Radio group: Up/Left select the previous row, Down/Right the next (wrapping),
  Home/End the first/last. Selection and focus move together.
- Radio group values need not be contiguous: each `ta_UiRadioItem` carries an
  explicit `value`, and values must be distinct within a group.
- A radio group is one Tab stop. Tab enters at the selected or focused row and
  the next Tab leaves the group; arrow keys keep focus inside it.
- The group publishes a container node; every row keeps the radio role and its
  selected state as a child.
- Check mark is an icon in a token color, not a font glyph.
- Disabled state dims both box and label.

## Toggle group

`ta_ui_toggle_group` is a single-select segmented control. An optional
property label sits on the left and the segments share one rounded cluster on
the right.

- Click a segment to select it. Press and release must land on the same
  segment; releasing over a different segment or outside leaves the selection
  unchanged.
- Enter (on key press) or Space (on key release) selects the focused segment.
- Left/Up and Right/Down move selection and focus to the previous/next
  segment, wrapping at the ends. Home/End move to the first/last segment.
  Selection and focus move together for these keys.
- Each segment is a separate Tab stop. Tab alone can focus a segment without
  changing the selection; Enter or Space then selects it.
- The selected segment uses the pressed surface, hover uses the hover surface,
  and labels use normal/muted text.
- The control publishes one group node containing the selected-segment radio
  node, so the label and value are not left as a bare run.
- The API does not expose a disabled segment state yet.

## Slider

Two themed sliders share the slider role and core keyboard behavior:

- `ta_ui_slider` is the original control: a track with an optional label and
  right-aligned value, continuous pointer movement, keyboard steps of 1% of
  the range and an eased fill.
- `ta_ui_slider_ex` is the property-panel control configured by
  `ta_UiSliderConfig`: the label sits inside the filled track, the value is
  right-aligned inside it, the track uses `track`/`track_active`, and the
  optional marks and thumb use `hashmark`/`slider_thumb`. It has no easing.

Behavior shared by both:

- Clicking anywhere in the control focuses it and moves the value to the
  pointer position, then starts dragging. Dragging continues while the
  pointer is outside the control; release ends it.
- Left/Down decrement and Right/Up increment. Home/End target the configured
  minimum and maximum. Shift applies a 0.1x fine step. `ta_ui_slider_ex`
  steps by `config->step` (or `range / 100` when it is 0), applies a 10x
  coarse step with Alt/Option, and snaps pointer and keyboard results to the
  step grid when `config->step` is nonzero. `ta_ui_slider` uses `range / 100`
  as its keyboard step and has no step grid.
- `TA_UI_SLIDER_HASHMARKS` draws nine tick marks and a thumb only while the
  property slider is hovered or focused. Without the flag it draws only the
  fill, label and value.
- Both format the value with precision and suffix and draw the label and value
  inside the control rect over the track.
- `ta_ui_slider` eases click and keyboard value changes over 120ms through
  `ta_set_time`; direct dragging snaps so the control never lags the pointer.
  Without a host clock it snaps.
- Focus ring outside. Both register the slider role with a label, display
  value, numeric value, minimum and maximum; an accessibility set-value
  request is clamped to the slider range, and increment/decrement requests step
  by the configured step or range / 100. Neither slider implements a disabled
  state yet.

## Color input

`ta_ui_color_input` is a property-row color control, not a text field.

- The row draws an optional label on the left, the current `#RRGGBB` value in
  uppercase, and a swatch filled from that value on the right. `hex` is
  caller-owned and the capacity must be at least 10 bytes.
- The hex text is display-only. Free-form hex entry is not implemented yet.
- A click on the row opens a palette popup with eight fixed preset swatches in
  a 4x2 grid. The popup is a modal core root, so it draws above panels and
  blocks pointer input to the UI underneath; the opener remains a popup
  child.
- Clicking a swatch writes its uppercase hex value, closes the popup and
  returns focus to the opener. Clicking outside closes the popup without
  changing the value and also returns focus to the opener; the control
  underneath is not activated.
- The palette is pointer-only so far: swatch traversal and Escape dismissal
  are not implemented. The hovered swatch draws a focus-ring outline. Disabled
  state is also not exposed yet.

## Tabs

- Click selects a tab.
- Left/Right move between tabs; Home/End jump to first/last.
- Tab focus and selection are separate: focus follows the selected tab unless
  the implementation uses a roving tabindex.
- Selected state is visible without hover. Keyboard focus is visible on the
  active tab.
- The active pill slides between items over 140ms with an ease-out curve. This
  uses `ta_set_time`; without a host clock it snaps rather than freezing.
- Tabs are children of one tab-group accessibility node and keep their tab
  role and selected state.

## Section header / disclosure

- Click, Enter or Space toggles expanded/collapsed.
- Chevron points down when expanded and right when collapsed.
- The whole header row is the target.
- State is exposed by the chevron and the content visibility, not by hover.
- Publishes an accessibility heading node with the open state and a press
  action that toggles it.
- Disabled headers do not toggle.

## Select, dropdown, menu and combobox

`ta_ui_select` is implemented for a fixed option list:

- Collapsed control shows the current value and a chevron.
- Click/Enter/Space opens; keyboard opening leaves focus on the control.
- Up/Down move the active option and wrap while the list stays open.
  Home/End jump to the first/last option.
- The active option is keyboard focus and is visually separate from the
  committed selected value. Enter or Space commits the active option and
  closes; Escape cancels and closes without changing the value.
- Printable input selects the first label with a matching case-insensitive
  prefix. Consecutive keystrokes accumulate for a short idle window, then
  reset. Type-ahead uses the existing text event path and fixed state.
- Clicking an option commits it. Clicking outside closes without committing,
  returns focus to the opener and does not activate the control underneath.
- The popup is a core root, so it draws above panels and outside their clip.
- The popup clamps to the screen viewport set by `ta_set_screen_bounds`: it
  flips above its control near the bottom edge and shifts inside the right
  edge. A list taller than the viewport shows only the rows that fit and
  windows them around the active option; Home/End and arrows keep it in view.
  Without a viewport every row is shown at the anchor's unclamped position.
- While open, the popup is modal: pointer input underneath is blocked by
  `TA_OPT_POPUP_CHILD` and `popup_modal`.
- The selected option is visually distinct from hover and from the active
  option's focus ring.
- The collapsed control is a root popup button; open options are children of
  one list node so assistive tech reads the list as a group.

Still a gap for select:

- nested submenus and keyboard-only menu traversal,
- mouse-wheel scrolling inside an open list.

`ta_ui_menu` is implemented as a labelled menu button with a fixed row list.
Each row carries a caller-owned option value and an optional caller-owned child
list:

- Click, Enter or Space opens the popup. It is a core root, so panels cannot
  clip it.
- While open, Up/Down move the active row at the deepest level (wrapping),
  Home/End jump to the first/last row, Enter commits the active row, and Escape
  or a click outside closes without committing.
- A row with a `submenu` opens its child rows beside the parent panel instead of
  committing. Right or hovering the row opens it; Left or Escape unwinds one
  level and returns focus to the row that owns the closed submenu. Enter on the
  parent row also opens it. The child panels share one popup root, so the
  outside-click rule and z-order treat the whole chain as one menu.
- Each open level is windowed and clamped independently: the root flips above
  the opener near the bottom edge, and each submenu is placed beside its parent
  row and shifted inside the viewport. Nesting stops at `TA_MENU_DEPTH` levels
  so the open path stays fixed-size.
- Printable input moves the active row to the first row with a matching
  case-insensitive prefix at the deepest level, sharing the select type-ahead
  buffer and idle timeout. A prefix that matches nothing leaves the active row
  alone.
- The popup clamps to the screen viewport like a select, and a row list taller
  than the viewport windows around the active row.
- The opener publishes a popup button and visible rows are option children of
  one list node; pressing a row opens its submenu or commits it.
- The active row is distinct from pointer hover. Moving the pointer over a row
  makes it active so a following Enter commits the row under the pointer.
- Committing returns the row's value and restores focus to the opener. Cancel
  and click-outside also restore focus to the opener.
- While open, `popup_modal` and `TA_OPT_POPUP_CHILD` block input underneath.
  Only the popup rows and the opener can interact.

Still a gap for menus:

- a menu-bar model with open-on-press across sibling menus,
- a separate checked/radio menu-row state,
- separators and section headings inside menus,
- mouse-wheel scrolling inside an open list.

## Tooltip

`ta_ui_tooltip` is implemented as a themed, non-interactive overlay:

- The tooltip becomes visible after the pointer rests over its target for the
  caller's delay in seconds.
- Time is explicit: hosts and tests call `ta_set_time`; there is no hidden
  static clock.
- The overlay is a core root, so it draws above panels and other roots.
- It uses `TA_OPT_NOINPUT`, so it never becomes the hover root and pointer
  input passes through to the UI underneath.
- It never calls `ta_update_control`, so it never takes focus.
- Pointer leave, a click, a key press/release, typing, IME composition,
  scrolling, or an open modal popup hides it and restarts the delay.
- Tooltip width is bounded; long text clips instead of growing the popup past
  a fixed maximum.

## Scrollbar

- Track and thumb use scroll tokens.
- Thumb has a minimum size and reflects the visible content ratio.
- Wheel scrolling targets the container under the pointer.
- Dragging the thumb continues outside the track.
- Keyboard scrolling belongs to the focused scrollable region.

## Status matrix

| Area | Status |
|---|---|
| Text: ordered semantic edit queue | implemented |
| Text: click, drag, shift-click selection | implemented |
| Text: double/triple-click selection | implemented |
| Text: Cmd/Ctrl+A, copy, cut, paste | implemented |
| Text: selection replacement and selection deletion | implemented |
| Text: grapheme-aware backspace/delete | implemented |
| Text: Cmd/Ctrl word and line deletion | implemented |
| Text: numeric character filtering | implemented |
| Text: IME marked text | implemented for single-line and multi-line |
| Text: host spellcheck underline | implemented for single-line |
| Text: undo/redo with bounded history | implemented for single-line and multi-line |
| Text: multi-line editing, wrapping, vertical motion and scrolling | implemented via `ta_text_editor` / `ta_ui_text_area` |
| Text: rich text and style spans | gap |
| Spellcheck suggestions, grammar and ignore-word | gap |
| Focus: Tab/Shift+Tab traversal | implemented via `TA_OPT_FOCUSABLE` |
| Number field: range, step, commit/clamp | implemented |
| Number field: Page Up/Down, Shift 10x, Alt 0.1x | implemented |
| Number field: locale decimal separator | implemented |
| Number field: drag-scrub from left strip, Shift 0.1x, Alt 10x, clamp | implemented |
| Number field: 3px scrub dead zone, anchored accumulator, resize cursor | implemented |
| Number field: rounded/clamped model on commit, step, scrub and a11y set | implemented |
| Number field: spin-button a11y role with label/help/range/step | implemented |
| Number field: Escape restores the start value of the edit or scrub | implemented |
| Button: release semantics and Space activation | implemented |
| Slider: keyboard control in both variants | implemented |
| Slider: property variant with filled track, step rounding, hashmarks/thumb and accessible numeric value | implemented |
| Slider: disabled state | gap |
| Tabs keyboard navigation | implemented |
| Checkbox/Space and section keyboard toggle | implemented |
| Radio button (click/Space) | implemented |
| Radio group arrow navigation | implemented |
| Toggle group: pointer, Space/Enter, arrows/Home/End | implemented |
| Toggle group: sliding selection pill with reduced-motion snap | implemented |
| Toggle group: disabled segments | gap |
| Select/dropdown with modal popup, active option and type-ahead | implemented |
| Menu: modal popup, arrows/Home/End, Enter commit, Escape/outside cancel | implemented |
| Menu: type-ahead, screen-edge clamping and scroll-to-active | implemented |
| Menu: caller-owned nested submenus, Right/Left and Escape unwind | implemented |
| Popup screen-edge clamping and scroll-to-active for long lists | implemented via `ta_set_screen_bounds` |
| Tooltip: delayed non-interactive overlay | implemented via `ta_ui_tooltip`; clamps to screen bounds |
| Color input: label, uppercase hex, swatch and modal palette | implemented |
| Color input: free-form hex entry | gap |
| Color input: palette keyboard traversal and Escape close | implemented |
| Color input: disabled state | gap |
| Flex layout: row/column, wrap, grow/shrink bounds, gaps, justify, align | implemented |
| Grid layout: fixed/weighted tracks, spans, gaps, in-frame rows | implemented |
| App layout: splits, dock, stack cursor, form row, centering | implemented |
| Cursor-driven controls: button and labeled input from a stack row | implemented |
| Clipping: balanced painter push/pop for partial text/icons and focus rings | implemented |
| Menu-bar traversal across sibling menus | gap |
| Accessibility tree | implemented: fixed core tree with parent links, container roles, text selection, descriptions, numeric step, invalid state, modal action gating, live announcements and active descendants; remaining gaps in `doc/accessibility.md` |
| Modal/accessibility action gating | implemented: background controls are muted while a popup modal is open or accessibility is suspended |
| Motion tokens and reduced motion | implemented: theme motion durations, `ta_set_reduced_motion`, tab and toggle indicator slides, slider fill ease, `ta_needs_frame` |
| Pointer/keyboard press model | implemented: cancelled press tracking, cursor requests, key-repeat filtering for activation |
| Glyph cache | implemented: quarter-pixel subpixel phases, LRU page/entry eviction, dirty-rect texture updates |
| Native text-field context menu | implemented |


## Acceptance tests

Every listed behavior must have a headless test in `test/` that drives the
public input API. At minimum:

- selection survives click, drag, shift-click, double-click and triple-click,
- typing replaces a selection; Backspace/Delete remove a selection in one step,
- word/line movement and deletion use grapheme boundaries,
- undo/redo round-trips typing, deletion, selection replacement, cut and paste,
  and history clears when focus changes,
- history capacity, empty state and oversized-edit behavior stay bounded,
- numeric mode rejects invalid characters and sanitizes paste,
- number fields step by page, fine-step with Alt and format with the
  configured decimal separator,
- number fields drag-scrub from the left strip by step, compose Shift 0.1x
  and Alt 10x, and restore the committed value on Escape,
- property sliders round pointer changes to the configured step,
- toggle groups select a segment on pointer release,
- color inputs open the palette and commit the clicked swatch,
- painter clip pushes and pops stay balanced for partially clipped text and
  focus-ring corner arcs,
- focus ring renders without changing the fill,
- disabled controls never take focus,
- select popups keep the active and committed values separate, wrap with
  Up/Down, jump with Home/End, type ahead, commit on Enter, cancel on Escape
  and restore focus to the opener on an outside click,
- menu open, keyboard navigation, Enter commit, Escape cancel and click-outside
  dismiss all keep focus on the opener,
- tooltip waits for the hover delay, stays non-interactive, and hides on leave
  or input,
- every keyboard shortcut has a mouse equivalent (and vice versa) where the
  platform defines one,
- accessibility nodes expose role, label, value, bounds, focus, parent links
  and checked/selected state, container scopes stay balanced, text selection
  offsets survive registration, increment/decrement actions step values, and
  capacity overflow stays observable,
- a normal frame performs zero general-purpose allocations,
- the UTF-8 buffer stays valid after every operation,
- the spellcheck service runs only when focused text changes,
- host spellcheck ranges are clamped and snapped to grapheme boundaries before
  they reach text measurement.

When a behavior is not implemented yet, it stays in the status matrix and is
not silently implied by the API.
