# Metal backend

MVP implementation of the `ta_BackendVTable` for macOS.

## Files

```
taushi_metal.h      C-callable API
taushi_metal.m      ObjC backend, CAMetalLayer, embedded MSL shaders,
                    persistent target, CPU tile cache, command encoding
```

The backend is the only part that includes Metal headers. The C editor and
taushi core remain API-free of Objective-C. `demo/macos/main.m` is a minimal
AppKit host.

## Implemented

- Persistent `BGRA8` render target.
- **Metal compute tile cache:** per-tile hashing of commands, effective clipped
  bounds, glyph/vertex payloads, texture revisions and dynamic flags; previous
  hashes are retained in GPU buffers and dirty flags drive the paint passes.
- Per-tile render pass; tiles are cleared and replayed with per-command scissor
  clipping.
- Textured quads and glyph runs using an RGBA8 atlas (R8 glyph atlases are
  expanded on upload).
- Analytic SDF rectangles with corner radius, circles, rings and diamonds.
- Generated line and triangle geometry from the shared vertex buffer.
- Whole-frame digest skip: an idle frame returns before uploading commands or
  dispatching the cache kernel.
- Explicit paint status and timing diagnostics. Invalid frames, unsupported
  commands and capacity overflow return a negative status instead of silently
  leaving stale pixels.
- `ta_metal_read_pixels()` and a macOS cached-vs-forced image test covering
  ordinary frames, texture updates and resize.
- Presentation by blitting the persistent target to the `CAMetalLayer`
  drawable.
- Synchronous submit for the MVP; one command buffer per dirty tile.

## Not yet implemented

- Coarse-region bitsets, per-tile command lists and indirect paint dispatch.
- Combined shape groups and alpha barriers (the ABI and CPU reference support
  them; this backend rejects them explicitly).
- Transforms.
- Texture updates through external `MTLTexture`/IOSurface import for video.
- Asynchronous submit and triple buffering.

These are the next stages, not architectural exceptions. All of them fit the
same `ta_Frame`/`ta_Backend` contract.

## Notes

- Frame ring buffers are sized from `ta_MetalConfig`. Pass matching capacities
  when the context uses a non-default budget; `NULL` uses the core defaults.
- `CAMetalLayer.contentsScale` follows the window backing scale; the target is
  pixel-sized while the display list and tile grid remain in logical points.
  The host is resizable and invalidates the cache on size/backing changes.
- The host runs a 60 Hz animation timer only while frames paint, stops it after
  a short idle streak, and re-arms it from input events. The backend now skips
  the whole painter when the frame digest matches; a production host should
  move the same pacing to display-link/event wakeups.
- The compute cache hashes every command against every tile. This is the
  correctness version; coarse-region/tile lists and indirect dispatch are next.
  The portable cache already implements and tests the same ordered-list model.
- Texture upload is synchronous and external/IOSurface textures are not wired
  up yet.
