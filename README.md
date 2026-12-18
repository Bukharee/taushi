# taushi

A procedural, GPU-first immediate-mode UI foundation for high-density
applications: video editors, timelines, DAWs, and similar tools.

Taushi grew out of [rxi's microui](https://github.com/rxi/microui). The widget
core and the pure-C programming style are inherited; the renderer model is
being rebuilt around a GPU command stream and retained tiles, following public
writing on cached immediate-mode UI painting and
[rxi's cached software rendering](https://rxi.github.io/cached_software_rendering.html).

**Status: early foundation.** The core, reference cache, Metal backend and
AppKit host work and are tested. The API is not stable yet (`0.1.0`).

## Design

- **Pure C core.** No OOP framework, no code generation, no hidden allocation.
  UI code is still ordinary top-to-bottom immediate-mode C.
- **C ABI.** The platform shell can be AppKit/Metal on macOS and Win32/D3D12 on
  Windows without giving up the same UI core.
- **Describe UI, retain pixels.** Every UI command carries its bounds. A painter
  bins commands into tiles, hashes what affects each tile, and keeps unchanged
  pixels.
- **GPU-first painter.** `src/painter/taushi_gpu.h` defines a fixed-size
  (64-byte) command language with analytic shapes, textured quads, glyph runs,
  clip/transform stacks, shape groups and alpha barriers.
- **Native where it matters.** Use the platform for OS behavior — windows,
  menus, file panels, IME, accessibility, drag and drop — and custom GPU
  drawing for the editor surface. The macOS target is AppKit + `CAMetalLayer` +
  Metal, the same split Ghostty and Rex use on their respective platforms.
- **No Odin.** Taushi and its editor are pure C; the only non-C code in the
  macOS target will be the thin Objective-C/Swift host required by AppKit and
  Metal.

## Repository layout

```
src/core/            immediate-mode widgets, layout, input, display list,
                     UTF-8, damage cache
src/painter/         GPU command ABI and backend interface
src/backend/cpu/     reference software backend (same display list)
src/backend/metal/   Metal backend (GPU binning, indirect compute paint,
                     raster fallback)
src/platform/macos/  production AppKit host plan
src/text/            portable text engine, glyph cache and UI bridge
src/text/coretext/   optional macOS Core Text backend
src/text/harfbuzz/   optional HarfBuzz + FreeType backend
src/components/      themed base widgets, editor skin and token system
examples/            headless text example
bench/               cached-vs-forced paint and power harnesses
demo/                SDL CPU reference demo
demo/macos/          AppKit + Metal host and mocked editor surface
test/                headless cache, pixel-equivalence, text and GPU ABI tests
cmake/               package config
```

## Build and test

```sh
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Or use the wrapper:

```sh
./test/run.sh
```

On macOS this builds the Metal demo and a headless text example:

```sh
./build/taushi-metal-demo      # mocked editor: assets, preview, inspector, timeline
./build/taushi-headless-text   # writes taushi-text.ppm
```

The editor demo is a pure-C taushi surface hosted by AppKit + Metal. It uses
hard-coded project, media, inspector and timeline data; there is no playback or
media decoding. Native window chrome, menus, clipboard, spellcheck and IME come
from the platform host; every panel, control and icon is drawn by taushi.

The core, CPU backend, text engine and glyph cache have no third-party
dependencies. The SDL CPU demo builds when SDL2 is found. Core Text and Metal
are enabled automatically on macOS. HarfBuzz + FreeType builds when CMake can
find them; pass `CMAKE_PREFIX_PATH` when they are in a non-standard location.
No Homebrew path is hardcoded. The current HarfBuzz backend is source/tree
only; it is not part of the installed package yet.

The CPU reference demo settles to all 475 tiles cached; both it and the Metal
demo skip the whole painter when nothing changes. The SDL demo toggles a
tile-density/dirty heatmap with F1.

`./build/taushi-paint-bench` compares idle, locally changed and forced repaint
frames through the reference backend. `./build/taushi-tile-bench` runs the same
scene at 16, 32 and 64 pixel tiles. On macOS, build the Metal backend and use
`sudo bench/power_bench.sh` to sample GPU power while
`./build/taushi-metal-paint-bench` runs the same phases. The Metal bench takes
`--tile=N`, `--raster`, `--async`, `--frames=N` and
`--only-phase=warmup|idle|local|forced` so compute and raster trials can be
sampled in a steady state; extra arguments after the output path are passed
through by `power_bench.sh`.

The native editor in `areator/apps/editor-native` is the current integration
test. It consumes taushi from a sibling checkout (`-DTAUSHI_DIR=...`) and uses
the component kit for its inspector gallery and control surfaces.

## Current state

- Window, panel, button, slider, textbox, multi-line text editor, label,
  checkbox, tree and wordwrapped text controls.
- Multi-line text editing: `ta_text_editor` takes a caller-owned buffer and
  zero-initialized `ta_TextEditorState`, wraps by width, keeps a caret and
  selection per visual line, scrolls vertically, inserts newlines, joins lines
  on Backspace/Delete, normalizes CRLF paste, moves by visual line with a
  remembered column, and reuses the bounded undo history. `ta_ui_text_area`
  adds the themed frame and placeholder. All editor storage is fixed and the
  frame path never allocates.
- Flex layout: row or column, optional wrapping, grow and shrink weights
  bounded by min/max, gap, line gap, padding, main-axis justification and
  cross-axis alignment. Shares are apportioned exactly, so items always fill
  the box without drift. `ta_flex_layout` is a pure function over
  caller-owned arrays and `ta_flex_measure` reports the size the content
  needs. Inside a window or panel, `ta_layout_flex` starts a flex row and the
  usual `ta_layout_next` calls return its rectangles, so layout needs no
  manual rect math; solved rows use the same fixed `TA_MAX_WIDTHS` storage as
  `ta_layout_row` and never allocate, and a row longer than that is refused
  (returning zero) rather than silently laid out differently. Tabs and toggle
  groups solve their strips with `ta_flex_layout` into a local buffer, falling
  back to their incremental placement when a strip is longer than that buffer.
- Grid layout: `ta_grid_layout` places cells on fixed or weighted column and
  row tracks with gaps, padding and track spans, apportioning weighted tracks
  the same exact way. `ta_layout_grid` runs a grid inside a window or panel and
  hands the cells to `ta_layout_next`. The color-input palette is a 4x2 grid.
- App layout: `ta_ui_split_row`/`ta_ui_split_column` divide a region into a
  fixed part and the rest, `ta_ui_dock` builds the header/footer/sidebar/main
  editor frame in one call, `ta_ui_stack_begin`/`ta_ui_stack_row` advance
  full-width form rows, `ta_ui_form_row` splits a row into a label cell and a
  control cell, and `ta_ui_center` places a dialog-sized box. `ta_ui_stack_button`
  and `ta_ui_stack_form_input` draw a control into the next row, so a form or a
  dialog contains no rect math at all; the stack is caller-owned and begun once
  per frame, in the same immediate-mode shape as `ta_layout_row`. None of the
  helpers allocate or need a frame.
- Themed component kit (`taushi_components`): data-driven `ta_UiTheme`, neutral
  and areator dark themes, buttons and icon buttons, text and number inputs,
  multi-line text areas, sliders, checkboxes, radio buttons and radio groups,
  tabs, section headers, selects, menus, color inputs, toggle groups and
  badges. Number fields
  drag-scrub from the left strip and step with Up/Down, Page Up/Page Down (10x)
  and an Alt/Option fine step, and can format with a locale decimal separator
  through `ta_ui_number_input_ex`. `ta_ui_slider_ex` draws a filled track with
  optional hashmarks and a thumb and honors focus/keyboard step changes;
  `ta_ui_scrubber` provides the bare slider surface (including a visible
  sub-range for scrollable surfaces and a hidden-track mode for custom
  rulers), and `ta_ui_vertical_gradient` batches multi-stop gradients into a
  few rounded-rect commands. `ta_ui_interactive` is the reusable focus,
  pointer, keyboard and accessibility contract for custom-drawn cards and
  tiles. `ta_ui_color_input` opens a keyboard-navigable palette popup;
  `ta_ui_toggle_group` is a single segmented control with arrow-key
  navigation and a sliding selection pill. Sliders, selects, toggle-group
  segments and scrubbers support disabled states; `ta_ui_text_input_ex` adds
  secure password masking (`TA_UI_PASSWORD`) and optional clear/copy action
  buttons (`TA_UI_CLEAR_BUTTON`, `TA_UI_COPY_BUTTON`, with copy suppressed on
  secure fields) around the accessible textbox core. Overlay primitives cover
  the remaining app chrome: `ta_ui_modal_begin`/`ta_ui_modal_end` provide a
  scrim, titled card, close button, dialog accessibility group, background
  input suspension, initial focus, Tab focus trap and focus restore (with
  `ta_ui_modal_dismiss` for body actions); `ta_ui_scrollbar` implements
  vertical/horizontal overlay scrollbars with wider hit strips, hover/drag
  widening, grab-offset dragging, track paging, keyboard and accessibility
  actions, and fade-out frame requests; `ta_ui_toasts` queues a fixed-capacity
  deduplicating toast region with expiry, hover pause, enter/exit animation,
  optional action buttons and live-region announcements; `ta_ui_splitter` is a
  draggable pane divider with pointer-drag ownership shielding, Escape cancel,
  proportional minimum clamping, keyboard/accessibility range actions,
  double-click eased reset and optional tab-stop suppression. Scrollbars hide
  completely when content fits, consume wheel input over their own strip, and
  support proportional drag. Text fields support `TA_UI_READ_ONLY` (focus,
  selection and copy stay available while edits, cuts, pastes and SetValue
  are refused), publish redacted values for secure fields, and multi-line
  editors register as multiline text fields with caret/selection ranges.
  Tab order is explicit through
  `TA_OPT_FOCUSABLE`; buttons, checkboxes, radio groups, tabs, sliders and
  sections have keyboard activation/navigation. A radio group is one Tab stop
  with arrow-key selection over its caller-laid-out rows; toggle groups use a
  roving Tab stop on the selected segment. Tab pills slide
  between items and slider fills ease to new values over short ease-outs when
  `ta_set_time` supplies the clock; direct slider dragging stays 1:1 with the
  pointer. Theme motion durations drive the slides; `ta_set_reduced_motion`
  snaps structural motion and `ta_needs_frame` reports pending transitions.
  Presses that leave their control are cancelled (re-entering does not
  activate), pointer shapes are requested through `ta_get_cursor`, and key
  auto-repeats reach the text edit queue without re-activating controls.
  Select popups and menus use core popup roots, so they draw above panel clips
  and block input underneath while open. An active select option is separate
  from the committed value: Up/Down wrap, Home/End jump, printable input types
  ahead, Enter commits and Escape cancels. Menus track an active row, support
  Up/Down/Home/End and case-insensitive type-ahead, commit with Enter, cancel
  with Escape or an outside click, and return focus to the opener. Menu rows
  may carry caller-owned child lists: Right or hover opens a submenu, Left or
  Escape unwinds one level, and the whole chain is one popup root. Both clamp
  to the viewport set by `ta_set_screen_bounds`: they flip above the anchor near
  the bottom edge, shift inside the right edge, and a list taller than the
  viewport windows around the active row instead of running off screen.
  Tooltips use a non-interactive overlay root
  (`TA_OPT_NOINPUT`) and a caller-provided `ta_set_time` clock: they never take
  focus or pointer input, hide on leave or input and clamp to the viewport set
  by `ta_set_screen_bounds`. A host that sleeps while
  idle calls `ta_needs_frame` to keep its animation clock alive until a tooltip
  delay or tab/slider ease finishes. Radius, borders, focus
  rings and shadows are tokens; setting them to zero removes them. A headless
  test covers widget state, focus order, keyboard control, popup selection,
  menu commit/cancel and tooltip show/hide.
- Accessibility tree: widgets register a fixed-capacity node per frame with
  role, bounds, label, value, parent index and focus/disabled/checked/selected
  state; container helpers group radio sets, tab strips, selects and menus.
  Text fields publish caret and selection, and press, set-value and
  increment/decrement actions come back through a bounded queue. Nodes also
  carry descriptions/help, numeric step, invalid/read-only/required flags,
  active descendants for composites, and live-region announcements. Actions on
  background controls are ignored while a popup modal is open
  (`ta_accessibility_suspend` mutes background registration for host modals).
  The macOS host publishes nested `NSAccessibilityElement`s with native
  container roles, screen frames, help text, focus/value notifications,
  announcements and actions. See `doc/accessibility.md` for coverage and
  remaining gaps.
- macOS editor mock: top bar, tool rail, asset grid, preview, transport,
  inspector and timeline with hard-coded data. SF Symbols are baked once into an
  atlas; icons draw from the same display list as every other surface.
- Single-line UTF-8 text boxes now have caret editing, grapheme and word
  movement/deletion, double/triple-click selection, numeric filtering,
  selection rendering, horizontal scrolling, host clipboard copy/cut/paste,
  bounded undo/redo with typing-run coalescing, macOS IME marked text through
  `NSTextInputClient`, a native Cut/Copy/Paste/Select All/Undo/Redo context
  menu and host spellcheck. Spellcheck is a fixed-capacity platform service:
  focused text is checked only when it changes, and cached misspelling ranges
  draw a `spell_error` underline. The macOS demo uses `NSSpellChecker`;
  suggestions and grammar checking are not implemented yet. Edit input is an
  ordered queue of semantic commands (`ta_input_edit`), so native selectors
  and key-map hosts share one behavior path. Multi-line rich text and the
  title/caption editor are still separate work.
- One linear, fixed-size 64-byte display list emitted directly by the core.
  Per-root command lists make nested windows/popups correct; there is no jump
  chain and no second CPU command model.
- `ta_Context` is created from a caller-owned `ta_MemoryArena` with an explicit
  command/glyph/vertex/texture budget. Budget overflow sets `failed` and
  `ta_failed(ctx)`; it does not abort mid-frame. `ta_set_time` supplies the
  explicit frame clock used by delayed components; there is no hidden static
  clock. `ta_set_screen_bounds` supplies the popup placement viewport that
  clamping and scroll-to-active use; there is no hidden window size.
- `ta_MetalConfig` sizes the Metal frame rings; backend textures use fixed slot
  tables with generation-encoded handles. Taushi-owned allocations are counted,
  and `ta_PaintStats.frame_allocs` is exposed for the zero-allocation frame rule.
- Portable text stack: UTF-8 decoding, fixed-budget font faces, a shaped-run
  and layout cache, glyph-atlas pages, and a `ta_TextUi` bridge that emits glyph
  runs into the existing display list. Optional Core Text (macOS) and
  HarfBuzz + FreeType (deterministic/composition) backends share the same
  interfaces. The macOS demo uses the Core Text backend at the backing scale;
  icons keep nearest sampling.
- Current text scope: LTR layout, UTF-8 clusters, style spans, real Core
  Text/HarfBuzz shaping, weight/width/slant descriptors and fixed-budget A8
  glyph pages. Glyph cache entries are keyed by quarter-pixel subpixel phase
  and raster flags, pages/entries recycle least-recently-used when the atlas
  fills, and `ta_text_ui` uploads only dirty page rectangles instead of
  recreating textures. Color glyphs (FreeType BGRA/COLR/bitmap strikes rasterize
  as straight RGBA8) use a separate fixed RGBA8 page budget and RGBA textures
  rendered untinted; each layout glyph records its resolved face, and
  `ta_text_engine_set_fallbacks` installs an ordered fallback chain that
  re-shapes `.notdef` clusters while keeping layout output fixed-budget. CPU
  glyph bounds round like the GPU painter. Variable-axis animation, bidi and
  rich-text titles are not complete yet; those stay in the text
  backend/editor rather than leaking into widget code.
- Tile-hash damage cache with clip-aware hashing, glyph/texture dependencies,
  2D dirty-rectangle merging, explicit invalidation and resize support. A
  whole-frame digest skips hashing and painting entirely when the command
  stream, payloads, texture revisions and invalidate generation are unchanged.
- Optional coarse-region binning for the cache: command fingerprints, a
  coarse-cell bitset, fixed-capacity ordered command lists per fine tile,
  list-overflow fallback and an ordered dirty-tile work list. The reference
  backend paints from those lists instead of rescanning the frame per tile.
  `ta_cache_update_binned()` reports bin, list-overflow and per-tile occupancy
  diagnostics, and the SDL demo overlays them with F1. Coarse-cell binning
  gathers each cell's candidates once and distributes them with a four-lane
  overlap test on GCC/Clang, with a scalar fallback. `bench/tile_bench` measures
  16/32/64 pixel tiles for the current scene. The Metal backend implements the
  same coarse-cell/fine-tile/ordered-list model in compute and dispatches the
  painter indirectly over the GPU work list.
- Optional PackBits-style compression for the fixed 64-byte command stream
  (`ta_command_stream_compress`/`decompress`), with fixed output budgets and
  truncated-input rejection. The in-memory frame format is unchanged.
- Skyline rectangle packing for glyph pages (`ta_skyline_atlas_pack`, opt-in
  via `ta_glyph_cache_set_packer`) and a fixed-budget effects atlas registry
  for waveform, scope and thumbnail RGBA regions, revisions and dirty upload
  rectangles.
- CPU reference backend implementing the same `ta_Backend` contract as the
  Metal backend. It composites nested alpha barriers once per group, combines
  shape-group distance fields before fill/outline/glow, rasterizes generated
  lines and triangles, starts each tile at the last opaque command which
  covers it, and applies affine transforms per command. Shapes, textures and
  glyphs use the inverse transform per pixel; lines and triangles transform
  their vertices forward. The tile cache stores each command's effective
  transform alongside its clip so cached replay matches a full scan.
- Handmade-Hero-style memory model: fixed arena/temporary-memory API, explicit
  lifetimes, no per-frame general-purpose allocation; the Metal backend uses
  persistent 3-slot frame buffers and backend scratch.
- Metal backend: persistent BGRA8 target, **CPU command derivation with GPU
  coarse-cell/fine-tile binning over only the dirty tile rectangle**, indirect
  compute paint over 16x16 device blocks with a Vello-style 4x16 threadgroup
  and four pixels per thread. The painter has shader-local premultiplied
  accumulators, alpha barriers, combined shape-group fill/outline/glow,
  affine transforms (inverse per pixel for shapes/textures/glyphs, forward
  vertices for lines/triangles), textured rects/glyphs, generated
  lines/triangles, clips, whole-frame digest skip, paint status and timing
  diagnostics, and CAMetalLayer presentation. Damage is binned in logical
  points while painting runs at device resolution, so Retina text stays crisp
  without painting logical pixels. Submit is asynchronous by default: one
  command buffer per frame signals a shared event, three frame slots retire by
  fence, and `ta_metal_flush()`/`ta_metal_last_stats()` expose completed
  counters. GPU pass timestamps come from compute-pass counter attachments
  where the device supports them. A simple paint kernel without composition
  state is used when a frame has no groups; the full kernel handles nested
  barriers and shape groups. The raster path remains as a fallback for tiles
  larger than 32 pixels, more than 64 texture slots, or compute setup failure,
  and rejects groups/transforms explicitly. A target readback API backs
  cached-vs-forced and compute-vs-raster image tests. Unsupported commands,
  invalid streams and budget overflow return an explicit negative status
  instead of silently leaving stale pixels. A malformed core frame sets
  `ta_Frame.failed` and `TA_FRAME_INVALID`, and both backends reject it.
- Measured Metal status on a MacBook Pro M1 Pro (Release build, 800x600 at
  scale 2, 161 commands, tile 16): a forced compute repaint takes 0.51-0.57 ms
  with one fence wait and the retained raster path ~1.14 ms. A clean local
  change takes 0.25-0.29 ms. An idle digest-skipped frame takes 0.04-0.06 ms
  and produces no GPU dispatches. The async compute submit is GPU-bound at
  ~0.29 ms/frame forced or ~0.06-0.08 ms local; the command state is derived on
  the CPU and the GPU bins and paints the changed tiles in one compute pass. `ta_metal_flush()` waits for the completed frame. The Retina
  equivalence test differs on 52 of 256,000 device pixels, all line caps. See
  `src/backend/metal/README.md` for the table and caveats.
- AppKit editor host: native window/menu, CAMetalLayer view, mouse/keyboard,
  clipboard and `NSTextInputClient` IME, with a display-paced render timer.
- Windows D3D12 presentation backend scaffold: the reference painter owns the
  pixels and a persistent texture; D3D12 presents it through a flip-model
  swapchain. It is built only on Windows and still needs a Windows build/test
  pass; replacing the CPU upload with the GPU tile painter is the next step.
- CMake package with installable targets and headers, CTest, and macOS/Linux
  CI. Optional backends and demos are discovered, not hardcoded.
- Text tests: UTF-8/grapheme coverage, layout wrapping/alignment/caching,
  glyph atlas packing, Core Text and HarfBuzz backend tests, undo/redo history
  bounds, clipboard and IME paths, multi-line wrapping, line joining, vertical
  motion, selection, scrolling, paste normalization, capacity exhaustion and
  single-line/multi-line coexistence, a full text-to-pixels UI test through the
  CPU backend, and a fake-host spellcheck test covering cache invalidation,
  range bounds, UTF-8 snapping and underline commands.
- Pixel-equivalence test: cached and full rendering are compared across a
  scripted interaction sequence. The CPU composition test covers alpha
  barriers, nested barriers, combined shape groups, lines and triangles; the
  tile-bin test compares binned hashing against the full cache and checks list
  order, overflow and full-scan fallback, digest resets, NOCACHE commands,
  texture revisions and dynamic commands.
- Differential fuzz test: 300 randomized frames by default, comparing cached
  and full rendering pixel-for-pixel.
- Metal cached-vs-forced image test on macOS: renders plain frames, alpha
  barriers, nested barriers, shape groups with outline/glow, transforms, lines,
  triangles, texture revisions and tile-list overflow through the retained
  cache and through `TA_FRAME_FORCE_PAINT`, then compares the readback. It also
  covers digest reset, repeated NOCACHE frames, resize with the same and a
  changed tile count, and explicit painted/skipped statuses.
- Metal compute-vs-raster test on macOS: renders the same plain frames through
  the compute painter and the raster fallback and compares the targets, then
  compares compute cached/forced repaints for composition and transform frames.
  It also checks that the raster fallback rejects groups/transforms and that a
  tile larger than 32 pixels still paints through the fallback.
- GPU painter command/backend ABI with a headless builder test and frame
  validation tests.
- Codec roundtrip/truncation tests, skyline non-overlap tests, and effects
  atlas region/dirty/revision/capacity tests.

## Roadmap

1. **Production AppKit host.** IME through `NSTextInputClient`, richer text
   shaping/fallback, table/outline accessibility and validated VoiceOver
   support, full keyboard handling, display-link pacing, resizing/Retina and
   native panels.
2. **Editor integration.** Timeline virtualization, effects atlases for
   waveforms/scopes/thumbnails, and native media panels.
3. **Windows backend.** The D3D12 presentation scaffold exists behind the same
   backend ABI; replace its CPU upload with the GPU tile painter and validate
   it on Windows hardware.
4. **Wider Metal resource support.** The compute painter now owns 64 texture
   slots; larger tables, multi-atlas binding and removal of the post-paint
   statistic readbacks remain.

## Caching and the painter

The reference cache and the GPU painter share one idea: the display list is a
pure description and can be hashed; pixels are retained separately.

```c
ta_begin(ctx);
ta_draw_rect(ctx, screen, background);   /* background is a command */
/* ... describe the whole UI ... */
ta_end(ctx);

ta_Frame frame;
ta_get_frame(ctx, &frame);
frame.flags = TA_FRAME_ALLOW_SKIP;

if (ta_cache_update(&cache, &frame) == 0) {
  /* nothing changed: keep the previous pixels and sleep */
}

int cursor = 0;
ta_Rect dirty;
while (ta_cache_next_dirty(&cache, &cursor, &dirty)) {
  /* replay frame.commands clipped to `dirty`, leaving other tiles alone */
}
```

## Attribution

Taushi is derived from [microui](https://github.com/rxi/microui),
Copyright (c) 2024 rxi, under the MIT license. The GPU painter design is
inspired by public writing on cached immediate-mode UI painting, rxi's cached
software rendering write-up, and Guerrilla's tile-based UIPainter work.

## License

MIT. See [`LICENSE`](LICENSE).
