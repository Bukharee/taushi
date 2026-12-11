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
- selection, anchor, caret and horizontal scroll state,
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
- On focus, select all so typing replaces the current value.
- On Enter or blur, parse, clamp to `[min, max]`, format with precision and
  the configured separator, then write back. Invalid text reverts to the last
  valid value on blur.
- Up/Down, Page Up/Page Down and typed edits update the model immediately; the
  displayed buffer is normalized on commit.
- Never allow a model value that is not representable by the configured range.
- Optional drag-to-scrub belongs to the editor, not to every field.

## Button

- Pointer: pressed on mouse down inside, activated on mouse up inside.
  Moving outside cancels; re-entering does not activate.
- Keyboard: Enter activates the focused button; Space activates on key up.
- Press and release must land on the same control. Dragging outside cancels.
- Focus ring outside; disabled buttons are skipped by focus traversal.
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
- Check mark is an icon in a token color, not a font glyph.
- Disabled state dims both box and label.

## Slider

- Clicking the track moves the thumb to that position and starts dragging.
- Dragging continues while the pointer is outside the control.
- Keyboard: Left/Down decrement, Right/Up increment, Home/End jump to bounds,
  Shift for a fine step. (Keyboard control is not implemented in the themed
  slider yet.)
- Value label follows the theme font and precision; it does not overlap the
  track.
- Click and keyboard value changes ease the filled portion over 120ms. Direct
  dragging snaps to the pointer so the control never lags behind it.
- Focus ring is visible while dragging. Disabled slider is inert.

## Tabs

- Click selects a tab.
- Left/Right move between tabs; Home/End jump to first/last.
- Tab focus and selection are separate: focus follows the selected tab unless
  the implementation uses a roving tabindex.
- Selected state is visible without hover. Keyboard focus is visible on the
  active tab.
- The active pill slides between items over 140ms with an ease-out curve. This
  uses `ta_set_time`; without a host clock it snaps rather than freezing.

## Section header / disclosure

- Click, Enter or Space toggles expanded/collapsed.
- Chevron points down when expanded and right when collapsed.
- The whole header row is the target.
- State is exposed by the chevron and the content visibility, not by hover.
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
- While open, the popup is modal: pointer input underneath is blocked by
  `TA_OPT_POPUP_CHILD` and `popup_modal`.
- The selected option is visually distinct from hover and from the active
  option's focus ring.

Still a gap for select:

- nested submenus and keyboard-only menu traversal.

`ta_ui_menu` is implemented as a labelled menu button with a fixed row list.
Each row carries a caller-owned option value:

- Click, Enter or Space opens the popup. It is a core root, so panels cannot
  clip it.
- While open, Up/Down move the active row (wrapping), Home/End jump to the
  first/last row, Enter commits the active row, and Escape or a click outside
  closes without committing.
- The active row is distinct from pointer hover. Moving the pointer over a row
  makes it active so a following Enter commits the row under the pointer.
- Committing returns the row's value and restores focus to the opener. Cancel
  and click-outside also restore focus to the opener.
- While open, `popup_modal` and `TA_OPT_POPUP_CHILD` block input underneath.
  Only the popup rows and the opener can interact.

Still a gap for menus:

- type-ahead,
- nested submenus and a menu-bar traversal model,
- a separate checked/radio menu-row state,
- separators and section headings inside menus.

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
| Text: IME marked text | implemented |
| Text: host spellcheck underline | implemented |
| Text: undo/redo with bounded history | implemented |
| Spellcheck suggestions, grammar and ignore-word | gap |
| Focus: Tab/Shift+Tab traversal | implemented via `TA_OPT_FOCUSABLE` |
| Number field: range, step, commit/clamp | implemented |
| Number field: Page Up/Down, Shift 10x, Alt 0.1x | implemented |
| Number field: locale decimal separator | implemented |
| Button: release semantics and Space activation | implemented |
| Slider keyboard control | implemented |
| Tabs keyboard navigation | implemented |
| Checkbox/Space and section keyboard toggle | implemented |
| Radio button (click/Space) | implemented |
| Radio group arrow navigation | implemented |
| Select/dropdown with modal popup, active option and type-ahead | implemented |
| Menu: modal popup, arrows/Home/End, Enter commit, Escape/outside cancel | implemented |
| Tooltip: delayed non-interactive overlay | implemented via `ta_ui_tooltip` |
| Nested submenus, menu-bar traversal and menu type-ahead | gap |
| Accessibility tree | first slice implemented: fixed core registry + macOS elements; flat tree and gaps in `doc/accessibility.md` |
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
- accessibility nodes expose role, label, value, bounds, focus and
  checked/selected state, and capacity overflow stays observable,
- a normal frame performs zero general-purpose allocations,
- the UTF-8 buffer stays valid after every operation,
- the spellcheck service runs only when focused text changes,
- host spellcheck ranges are clamped and snapped to grapheme boundaries before
  they reach text measurement.

When a behavior is not implemented yet, it stays in the status matrix and is
not silently implied by the API.
