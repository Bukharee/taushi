# macOS host

A minimal AppKit host exists in [`demo/macos/main.m`](../../demo/macos/main.m).
It creates a native `NSWindow`, installs a `CAMetalLayer` view, translates
mouse/keyboard input into taushi and runs the Metal backend. The production
host described below expands that foundation.

## Responsibilities

- `NSApplication`, app delegate, menus, keyboard equivalents.
- `NSWindow` / tab / split management; native full-screen and continuity.
- A custom `NSView` backed by `CAMetalLayer` for the editor, timeline and
  viewer.
- Input translation into `ta_input_*` calls; IME through `NSTextInputClient`.
- Core Text shaping and glyph atlas construction; expose glyphs to the painter.
- File panels, drag and drop, services, clipboard.
- Spellcheck through `NSSpellChecker`; the bridge lives in
  `taushi_spellcheck_macos.m` and is queried only when focused text changes.
- Accessibility (`NSAccessibility`) for the custom editor surface, through
  `taushi_accessibility` and the core per-frame node registry.
- Display pacing through `CVDisplayLink` or `CADisplayLink`.
- High-DPI (`contentsScale`) and color/EDR management.

## Accessibility bridge

[`taushi_accessibility.h`](taushi_accessibility.h) exposes a small C API. The
host creates one bridge for its Metal view, updates it after `ta_end` each
frame, and returns `ta_macos_accessibility_focused_element()` from the view's
`accessibilityFocusedUIElement`. The bridge keeps a fixed element pool and maps
taushi roles to AppKit roles, including group, row, list, table, tab-group and
heading containers. Following the core parent links, container elements publish
their direct children in order, while text fields expose caret and selection
ranges. Press, set-value and increment/decrement actions go back through the
core action queue. Tables with cells/columns, outlines and accessibility-driven
text editing are still future work; see `doc/accessibility.md`.

## Layer boundary

```
Objective-C/Swift host  ──C ABI──  taushi core + editor
        │
        └── CAMetalLayer ── Metal backend
```

The host never implements widgets or layout. It owns the native window and
surface, converts platform events to taushi input, and presents the painter's
target. The editor never calls AppKit directly.

## Why not pure C here

AppKit and Metal are Objective-C APIs. Writing the host in C via `objc_msgSend`
is possible but makes delegates, ARC, IME and accessibility fragile. A small
Objective-C or Swift host is the mature choice; the rest of taushi remains pure
C. This mirrors Ghostty's Swift/AppKit host over a C-ABI core and Rex's native
Windows host over a shared terminal core.
