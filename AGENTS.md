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

## Build and verification

```sh
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Or run `./test/run.sh`, which uses the same CMake/CTest path. ASan/UBSan runs
are expected for cache, fuzz and backend changes.
