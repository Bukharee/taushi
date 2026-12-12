# Text box specification

Status: single-line editing implemented. `ta_textbox_raw` has a UTF-8 caret,
selection, grapheme and word editing, numeric filtering, internal scrolling,
host clipboard actions, IME marked text, host spellcheck and bounded undo/redo.
Edit input is an
ordered queue of semantic commands (`ta_EditCommand` / `ta_input_edit`) rather
than a key bitmask. Multi-line/rich text remains out of scope. The full
cross-component contract is in `doc/control-behavior.md`.

## Scope

First slice: **single-line UTF-8 text field** for property panels, names and
search fields.

Not in the first slice:

- rich text/style spans inside one field,
- multi-line editing,
- bidi/RTL,
- grammar checking and spellcheck suggestion UI,
- password masking.

The multi-line title/caption editor is a separate `ta_TextEditor` state built on
the same text layout and edit primitives.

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
- Undo history is a fixed part of `ta_TextBoxState`: 32 entries and a 1024-byte
  text pool (`TA_TEXTBOX_HISTORY_CAPACITY`,
  `TA_TEXTBOX_HISTORY_TEXT_CAPACITY`). Entries describe byte ranges; the pool
  holds the removed and inserted bytes. There is no heap growth and no
  per-frame allocation.
- Zeroing the text box state clears history. Focus moving to another field
  therefore cannot replay one buffer's edits into another. Losing focus and
  regaining it on the same field also starts a fresh history.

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
```

`cursor == anchor` means no selection. Selection is the half-open byte range
between the two after normalizing order. The bytes inside the range must remain
valid UTF-8.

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
- selection rectangles behind the text (one per line eventually; one rectangle
  for the first single-line slice),
- caret at the cursor cluster,
- clip to the field inset; selection and caret rects stay inside it, and a
  partially visible text run uses a balanced painter clip instead of an
  absolute clip set,
- horizontal scroll to keep the caret visible,
- focus ring outside the field,
- placeholder when empty and unfocused,
- misspelling underline in `spell_error` while focused,
- disabled state without caret or selection interaction.

Required style tokens:

- `text`, `text_selected`, `text_placeholder`, `text_disabled`,
- `selection_bg`, `caret`, `focus_ring`, `spell_error`,
- field fill/border for normal/hover/focus/disabled,
- inner padding, corner radius, caret width.

Selection colors must be tokens; do not hardcode a blue rectangle in the
widget.

## Edit state machine

```text
unfocused -> focused          click/tab
focused -> dragging           mouse down inside text
dragging -> focused           mouse up
focused -> composing          host begins marked text
composing -> focused          host commits/cancels
focused -> unfocused          click outside, escape, submit
```

Focus loss keeps the buffer contents. Selection and undo history are cleared.
The host decides whether a focus loss submits or cancels.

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
  frame.
