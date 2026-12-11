# taushi project instructions

Before changing memory management, allocation, GPU resources, frame scratch
data, text shaping scratch, or object lifetimes, follow this memory model. The
long-form design notes are kept outside the public repository. The model
follows Handmade Hero / Casey Muratori's permanent/transient memory, arena,
temporary-memory and reserve/commit principles, plus Ryan Fleury's arena
lifetime model.

## Non-negotiables

- No general-purpose allocation in the UI or frame path. Boot, teardown and
  explicit resource operations only.
- Every allocation has a lifetime class, an owner and an arena or pool.
- Pre-size at startup and fail there; do not `abort()` mid-frame because a
  command/glyph/vertex pool filled.
- Zero-initialize storage. 16-byte-align pointer/SIMD/GPU-facing data.
- Never `realloc` live data. Reserve address space/commit pages or grow by
  blocks; use handles when data must move.
- No individual `free` by default. Reset an arena or return to a pool.
- No hidden allocations from containers, Objective-C collections, Metal/AppKit,
  or other libraries in the frame callback. Keep third-party allocation behind
  the platform/backend boundary and preallocate.
- GPU frame data uses persistent double/triple-buffered slots, never per-frame
  `newBufferWithBytes`/`newTexture`.
- Process-lifetime memory does not need ceremonial freeing at exit; the OS is
  the final owner. Free what has a real ownership boundary.
- Measure instead of guessing: used/committed/reserved/peak per arena, frame
  allocation counters, budgets in debug builds.
- Any new memory design must include tests for capacity, empty, overflow and
  frame-allocation behavior.

## Review questions

1. What is this allocation's lifetime?
2. Where does its memory come from?
3. Is it allocated at boot/growth points only?
4. What resets or reuses it?
5. What protects it while the GPU still reads it?
6. What happens when its budget is exhausted?
7. Does the frame allocation counter stay flat?

If these cannot be answered clearly, the change is not ready.

## Naming

Code is read more often than written. Names are for the reader, not the
compiler. Follow Jai / Jonathan Blow's plain-language style: if a name would
not make sense read aloud in a sentence, it is not finished.

- Spell words out: `context`, not `ctx`; `command`, not `cmd`; `texture`, not
  `tex`; `buffer`, not `buf`; `length`, not `len`; `options`, not `opt`.
- Name the thing, not its type or storage: `dirty_tile_count`, not `dtc`;
  `window_rect`, not `r`; `texture_pixels`, not `p`.
- Keep single letters only where the domain already owns them: `x`/`y` for
  coordinates, `u`/`v` for texture coordinates, and `i` only in a short loop
  where the index is the whole story. Prefer a real name everywhere else.
- Colors are `red`, `green`, `blue`, `alpha` in local code. The public
  `ta_Color` fields stay `r/g/b/a` for ABI stability.
- Booleans read as yes/no facts: `is_open`, `needs_repaint`, `has_selection`,
  `mouse_over`.
- Do not encode types in names. No `p_rect`, `n_count`, `str_name`.
- Public API names and struct fields are compatibility surface; keep them
  stable. Their parameter names should still be readable.
- Rename when you touch code. Do not leave an old abbreviation next to a new
  spelled-out name in the same function.

Before/after:

```c
/* before */
ta_Container *cnt = ta_get_current_container(ctx);
ta_Rect r = ta_layout_next(ctx);
int w = cnt->body.w;

/* after */
ta_Container *container = ta_get_current_container(context);
ta_Rect rect = ta_layout_next(context);
int width = container->body.w;
```

## Build and verification

```sh
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Or run `./test/run.sh`, which uses the same CMake/CTest path. ASan/UBSan runs
are expected for cache, fuzz and backend changes.
