# Text box and editor specification

Status: single-line fields and a separate multi-line editor are implemented.
`ta_textbox_raw` has a UTF-8 caret, selection, grapheme and word editing,
numeric filtering, internal scrolling, host clipboard actions, IME marked text,
host spellcheck and bounded undo/redo. `ta_text_editor_ex` adds wrapping, Enter
newlines, vertical motion and scrolling, per-line selection and the same
bounded edit history, all in caller-owned fixed storage. Edit input is an
ordered queue of semantic commands (`ta_EditCommand` / `ta_input_edit`) rather
than a key bitmask. Rich text remains out of scope. The full cross-component
contract is in `doc/control-behavior.md`.

## Scope

Two plain-text controls share the same UTF-8 edit primitives:

- **single-line `ta_textbox`**: property panels, names, search fields, numeric
  fields and form values. Enter submits and never inserts a newline.
- **multi-line `ta_text_editor`**: titles, captions, notes and other wraps.
  The themed wrapper is `ta_ui_text_area`.

Not implemented for either control:

- rich text/style spans inside one field,
- bidi/RTL or full UAX #29 segmentation,
- grammar checking and spellcheck suggestion UI,
- password masking,
- syntax highlighting or code-editor features (indentation, tab stops,
  bracket matching, snippets).

## Ownership and memory

- The UTF-8 byte buffer is caller-owned, with a fixed byte capacity.
- The core stores only edit state, not a copy of the text.
- Only one text box is focused at a time, so one fixed `ta_TextBoxState` in
  `ta_Context` is enough for the immediate-mode version.
- No allocation in the frame path. The text layout and glyph cache are keyed by
  the buffer contents and style; editing invalidates the layout, not every
  frame.
- Spellcheck results live in one fixed `ta_SpellcheckState` in `ta_Context`.
  The service writes into a fixed range array; the core never copies the text
  into a heap block.
- Undo history is a fixed part of each control state: 32 entries and a
  1024-byte text pool (`TA_TEXTBOX_HISTORY_CAPACITY`,
  `TA_TEXTBOX_HISTORY_TEXT_CAPACITY`). Entries describe byte ranges; the pool
  holds the removed and inserted bytes. There is no heap growth and no
  per-frame allocation.
- Zeroing the text box state clears history. Focus moving to another field
  therefore cannot replay one buffer's edits into another. Losing focus and
  regaining it on the same field also starts a fresh history.
- `ta_TextEditorState` is caller-owned and may outlive focus changes. The
  caller zeroes it once and keeps it with exactly one buffer. Moving focus
  away keeps caret, scroll and history; the state is cleared only when the
  editor is called with a different id (a different buffer or a reused state).
  An externally rewritten buffer invalidates history at the next undo, as for
  the single-line field.
- The editor's visual-line table is fixed at
  `TA_TEXT_EDITOR_LINE_CAPACITY` (256) entries inside the same caller-owned
  state. It is rebuilt each frame from the buffer and wrapped width, so there is
  no separate cache to invalidate and no allocation. A text with more wrapped
  lines than the table holds sets `line_truncated`; editing remains safe and
  the visible prefix is what draws.

State:

```c
typedef struct {
  ta_Id id;                 /* active textbox, 0 when unfocused */
  uint32_t cursor;          /* byte offset, always a grapheme boundary */
  uint32_t anchor;          /* selection anchor byte offset */
  float scroll_x;           /* horizontal scroll in points */
  uint8_t dragging;         /* mouse selection in progress */
  ta_TextBoxHistory history; /* fixed entries plus fixed text pool */
} ta_TextBoxState;

typedef struct {
  ta_Id id;
  uint32_t cursor;
  uint32_t anchor;
  uint32_t last_cursor;     /* previous frame, for external caret reveal */
  int goal_column;          /* remembered caret x for Up/Down */
  float scroll_y;
  uint8_t dragging;
  uint8_t has_goal_column;
  uint8_t was_focused;
  uint8_t prefer_next_line; /* caret affinity at a soft-wrap boundary */
  int line_count;
  int line_truncated;
  int last_width;           /* previous frame's inset, for resize reveal */
  int last_height;
  ta_TextEditorLine lines[TA_TEXT_EDITOR_LINE_CAPACITY];
  ta_TextBoxHistory history;
} ta_TextEditorState;
```

`ta_TextEditor` is an additive short alias for the same state type.

`cursor == anchor` means no selection. Selection is the half-open byte range
between the two after normalizing order. The bytes inside the range must remain
valid UTF-8. `goal_column` is a point offset, not a character index, so Up/Down
cross proportional text and short lines without drifting.

## Input behavior

- **Click**: place the caret at the nearest grapheme boundary. Use the text
  layout hit test, not byte arithmetic.
- **Drag**: extend the selection from the press anchor.
- **Shift-click**: extend the existing selection.
- **Left/Right**: move by grapheme cluster.
- **Shift+Left/Right**: extend by grapheme cluster.
- **Home/End**: go to the start/end of the field.
- **Shift+Home/End**: extend to the start/end.
- **Backspace/Delete**: delete the selection if present, otherwise one
  grapheme on each side.
- **Cmd/Ctrl+A**: select all.
- **Cmd/Ctrl+C / X / V**: copy, cut, paste. Clipboard is host-owned.
- **Cmd/Ctrl+Z**: undo the last edit.
- **Shift+Cmd/Ctrl+Z**: redo the last undone edit.
- **Native selectors**: `undo:` and `redo:` map directly to
  `TA_EDIT_UNDO` and `TA_EDIT_REDO`.
- **Enter**: submit; single-line fields do not insert a newline.
- **Escape**: cancel composition, then clear focus.
- **IME**: the host sends marked/composition text. Committed text replaces the
  current selection. Marked text is rendered with an underline and is never
  committed until the host commits it.

Keyboard hosts send semantic commands through `ta_input_edit()`:

- movement: character, word, line start/end, with an extend-selection flag,
- deletion: character, word, line start/end,
- selection and clipboard: select all, copy, cut, paste,
- history: undo, redo,
- commit/cancel: submit, cancel.

macOS maps AppKit selectors such as `moveWordLeft:`, `deleteWordBackward:`,
`selectAll:`, `undo:` and `redo:` directly to those commands. Fallback hosts may
call `ta_input_keydown()`, which maps key codes and modifiers to the same
commands at the input boundary. The text box never infers a word or line edit
from a modifier inside the edit loop.

### Multi-line editor input

`ta_text_editor` consumes the same ordered edit queue and adds:

- **Enter**: `TA_EDIT_INSERT_NEWLINE` inserts one `\n`. A single-line text box
  treats the same command as submit, so Return never enters its buffer.
  `TA_EDIT_SUBMIT` stays the explicit commit command for both controls.
- **Backspace/Delete**: remove a grapheme; at a line edge they remove the
  newline and join the two lines.
- **Word deletion**: stays inside the logical line. At the line start a
  backward word delete joins the previous line without taking its last word.
- **Home/End**: start/end of the logical line (the paragraph between newlines),
  not the visual wrap segment. Shift extends; `TA_EDIT_MOVE_DOCUMENT_START` and
  `TA_EDIT_MOVE_DOCUMENT_END` (Ctrl/Cmd+Home/End) reach the document edges.
- **Up/Down**: move by visual line. The caret x is remembered as `goal_column`
  and restored when the target line is long enough, so crossing short lines
  does not pull the caret to the right edge. At the first/last line the same
  key goes to the document start/end.
- **Page Up/Down**: move by `visible_lines - 1` visual lines, clamped to the
  document, and reveal the caret.
- **Shift+arrows/Home/End/Page Up/Down**: extend the selection. A plain
  horizontal move with a selection collapses to the active edge first.
- **Cmd/Ctrl+A**: select the whole document.
- **Click**: maps to a visual line and the nearest grapheme boundary in that
  line. **Drag** extends from the press anchor. **Double-click** selects a word
  on that line; **triple-click** selects all. Shift-click keeps the anchor.
- **Paste**: CRLF and lone CR become LF before insertion. The bounded history
  stores the replacement as one step.
- **Undo/redo**: the same `ta_TextBoxHistory` and command semantics as the
  single-line field. A new edit after undo discards the redo suffix.
- **IME**: marked text is drawn at the caret on the active visual line, with an
  underline and the same `ta_textbox_caret_rect` candidate-window position.
  Committed text replaces the selection and is clamped to the buffer capacity.
- **Wheel**: scrolls the editor under the pointer. A caret move or edit reveals
  the caret; scrolling away from it is allowed until the next edit or motion.

The buffer is NUL-terminated. Insertion stops at the last complete code point
that fits in `buffer_size - 1`; a newline at a full buffer is rejected. Word and
line deletion never split UTF-8.

Text insertion is UTF-8 safe and length-carrying inside the fixed
`input_text[TA_INPUT_TEXT_CAPACITY]` store. A text event records a byte range
in that store; it never splits a multi-byte sequence.

## Undo history

One edit is one history entry: a byte position, the bytes removed there, the
bytes inserted there, and the caret/anchor before and after. Insert, grapheme
and word/line deletion, cut, paste and selection replacement all go through
this path. A selection replacement is a single entry, so one undo restores the
replaced text and its selection.

- Typing at the caret coalesces into one entry up to 64 bytes
  (`TA_TEXTBOX_HISTORY_COALESCE_LIMIT`). Paste does not coalesce with typing.
- A new edit after an undo discards the redo suffix.
- When the entry count or text pool is full, the oldest entries are dropped.
  An edit whose removed plus inserted bytes exceed the whole pool clears the
  history; the edit is still applied.
- Before applying an entry, the core checks that the expected bytes are still
  in the caller buffer at the recorded offset. A caller that rewrites its
  buffer while the field is focused invalidates the stale history instead of
  corrupting the text.
- History is zero-initialized with the text box state and cleared whenever
  focus moves to another field (or focus is lost). Undo can never apply to a
  different caller buffer.
- Undo and redo return `TA_RES_CHANGE` when they modify the buffer. With no
  usable entry they are no-ops.


## Rendering

Use the text layout for all geometry:

- background/frame from the control style,
- selection rectangles behind the text, one per visual line; a selection that
  includes a newline draws a small marker after the line, and an empty selected
  line draws a marker at its start,
- caret rectangle at the cursor cluster on the active visual line,
- wrap at the field inset: prefer the last space that fits, otherwise hard-wrap
  at the grapheme that overflows so an overlong word still makes progress,
- vertical scroll clamps to the content height; caret motion and edits reveal
  the caret, wheel scrolling does not snap back,
- clip to the field inset with a balanced painter clip; selection, text,
  composition and caret stay inside it,
- focus ring outside the field,
- placeholder when empty and unfocused (the component wrapper draws it),
- misspelling underline in `spell_error` while focused for the single-line
  field,
- disabled state without caret or selection interaction,
- IME marked text inserted at the caret on the active line, with the following
  text shifted by the marked width and an underline beneath it.

The multi-line editor ignores `TA_OPT_ALIGNCENTER` and `TA_OPT_ALIGNRIGHT`;
wrapped text is always left-aligned. `TA_OPT_NOFRAME` lets the component
wrapper draw the themed field frame. `TA_OPT_NOINTERACT` disables editing and
the caret while keeping the text visible.

Required style tokens:

- `text`, `text_selected`, `text_placeholder`, `text_disabled`,
- `selection_bg`, `caret`, `focus_ring`, `spell_error`,
- field fill/border for normal/hover/focus/disabled,
- inner padding, corner radius, caret width.

Selection colors must be tokens; do not hardcode a blue rectangle in the
widget.

## Multi-line layout and caps

- Each paragraph is the byte range between `\n` bytes. A trailing newline
  creates a final empty paragraph, so "a\n" has two visual lines.
- `ta_TextEditorLine` stores the visual line's byte start/end, its paragraph
  end, measured width and whether it ends the paragraph. Soft-wrap boundaries
  belong to the next line when the caret is placed there; paragraph boundaries
  belong to the line they end.
- Vertical scrolling is in points. `scroll_y` is clamped to
  `line_count * text_height - visible_height`.
- All storage is fixed and caller-owned. The editor does not allocate in the
  frame path and does not move the arena.
- Buffer capacity is `buffer_size - 1` bytes. Insertion accepts only whole
  UTF-8 code points that fit. History capacity is the shared 32 entries /
  1024 bytes; when it fills, the oldest edits are dropped.
- The visual-line table stops at `TA_TEXT_EDITOR_LINE_CAPACITY`. When it fills,
  `line_truncated` is set, the remaining text is not drawn, and edits still
  apply safely to the buffer. A host that needs more visible lines should split
  the document across editors or raise the compile-time capacity.
- The current layout is rebuilt every frame. It performs no allocation, but it
  is not a retained layout cache; a future revision can key it by text hash and
  width if profiling shows the per-frame measurement cost matters.

## Edit state machine

```text
unfocused -> focused          click/tab
focused -> dragging           mouse down inside text
dragging -> focused           mouse up
focused -> composing          host begins marked text
composing -> focused          host commits/cancels
focused -> unfocused          click outside, escape, submit
```

Focus loss keeps the buffer contents. A single-line text box clears its
selection and undo history because the state lives in `ta_Context` and may be
reused by another field. The multi-line editor keeps its caller-owned selection,
scroll and history across focus changes; calling it with a different id clears
them. The host decides whether a focus loss submits or cancels. Escape clears
focus without reverting the buffer for both controls; use undo for that.

## Clipboard

The core does not own the OS clipboard. A small host interface is required:

```c
typedef struct {
  void *user;
  void (*set_text)(void *user, const char *utf8, int len);
  int (*get_text)(void *user, char *out, int capacity); /* UTF-8 bytes */
} ta_Clipboard;
```

Clipboard data must be bounded and UTF-8 validated. The core must not allocate
for a paste; it inserts only what fits in the caller buffer.

## Spellcheck

Spellcheck is a host service, like the clipboard. The core owns the cache and
the underline; the platform owns dictionaries and word recognition.

```c
#define TA_SPELLCHECK_RANGE_CAPACITY 32

typedef struct {
  uint32_t start;
  uint32_t end;
} ta_SpellRange;          /* half-open UTF-8 byte range */

typedef struct {
  void *user;
  int (*check_text)(void *user, const char *text, int length,
    ta_SpellRange *ranges, int capacity);
} ta_SpellcheckService;
```

- `check_text` receives the focused single-line UTF-8 buffer and writes
  half-open byte ranges for misspelled words. It returns the number of ranges;
  the core clamps the count to `capacity`.
- Host ranges are untrusted. The core clamps them to the buffer, drops empty
  and reversed ranges, and snaps both ends outward to grapheme boundaries so
  text measurement always sees a valid UTF-8 prefix.
- The cache is keyed by byte length and a 64-bit hash of the text, the same
  tradeoff the text layout cache uses. The service runs only when the focused
  text changes; an unchanged frame reuses the cached ranges.
- Underlines are one-pixel rectangle commands in the `TA_COLOR_SPELL_ERROR`
  token, clipped with the field. The token is `danger` in `ta_UiTheme`.
- Numeric fields and fields with `TA_OPT_NOSPELLCHECK` never call the service.
  Unfocused fields do not draw underlines or recheck text.
- `ta_textbox_spellcheck_ranges()` copies the sanitized cache for hosts that
  add suggestion UI later.
- macOS installs an `NSSpellChecker` bridge with
  `ta_spellcheck_macos_install()`. It converts UTF-16 ranges to UTF-8 offsets
  and enters AppKit only when the text changes. The bridge may create
  autoreleased Foundation objects inside the platform boundary; taushi arena
  and frame allocation counters stay untouched.

Current limits:

- single-line fields only; one language/checking domain per context,
- at most `TA_SPELLCHECK_RANGE_CAPACITY` (32) ranges per check; extra
  misspellings are dropped,
- no grammar checking,
- no suggestion menu, learning or ignore-word commands,
- marked IME text is not checked until it is committed,
- dictionary changes do not invalidate the cache; the next text edit does,
- `NSSpellChecker` suggestions and a native context-menu item remain host work.

## Tests

- insertion and deletion at the caret,
- replacement of a selection,
- undo/redo across typing, grapheme deletion, word/line deletion, cut, paste
  and selection replacement,
- typing-run coalescing and the entry/text-pool bounds, empty history and
  oversized edits,
- history clearing when the focused text box changes,
- ordered text/command events, including repeated Backspace in one frame,
- semantic word/line commands without modifier inference,
- grapheme movement across combining marks and emoji ZWJ sequences,
- click, drag, double-click and triple-click hit testing,
- selection rendering bounds,
- horizontal scroll clamping,
- UTF-8 and numeric capacity boundaries,
- no arena movement during a normal frame,
- clipboard copy/cut/paste through a fake host,
- IME marked text commit and cancel through a fake host,
- spellcheck cache hits and invalidation after edits,
- spellcheck range clamping, reversed/empty ranges and UTF-8 boundary
  snapping,
- numeric and `TA_OPT_NOSPELLCHECK` fields skip the service,
- spellcheck underline commands and their bounds,
- zero arena movement and zero general-purpose allocation in a spellchecked
  frame,
- multi-line wrapping at spaces and hard wrapping of an overlong word,
- Enter inserts a newline while a single-line field in the same frame submits,
- Backspace/Delete joining lines and line-local word deletion,
- Up/Down visual-line motion with a remembered column, including wrapped
  paragraphs,
- logical Home/End, document Home/End, Page Up/Down and Shift extension,
- click, drag, double-click and triple-click placement across visual lines,
- wheel scrolling away from the caret and caret reveal after motion,
- CRLF/lone-CR paste normalization, copy/cut and undo/redo across joins,
- full-buffer rejection at a code-point boundary, bounded history and a
  truncated visual-line table,
- IME marked text at the editor caret and its commit,
- editor accessibility value replacement and the text-field node,
- zero arena movement and zero frame allocation in the editor.

## Remaining gaps

- Rich text, style spans, inline images and per-span fonts.
- Bidi/RTL, full UAX #29 word/grapheme tailoring and grapheme clusters that
  need dictionary segmentation (Thai, Khmer, CJK line breaking).
- Spellcheck and its underline are single-line only. The editor does not call
  the host spellcheck service.
- Accessibility exposes the text and a selection-present flag, but not byte
  ranges, caret offset or selected text. `ta_textbox_caret_rect` gives the
  native candidate window the caret position.
- The visual-line table caps at 256 lines and rebuilds every frame. There is
  no retained layout cache.
- No syntax highlighting, code indentation, soft tabs, bracket matching,
  line numbers, minimap, find/replace or diagnostics.
- No native context menu, drag-and-drop text, or automatic scroll while
  dragging a selection past the viewport.
- Selection rendering does not paint a full newline glyph; it draws a small
  marker after a selected line break.
