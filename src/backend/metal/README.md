# Metal backend

`ta_BackendVTable` implementation for macOS, built on `CAMetalLayer` and
persistent Metal buffers.

## Files

```
taushi_metal.h          C-callable API and ta_MetalConfig
taushi_metal.m          ObjC backend, pipelines, texture slots, raster fallback
taushi_metal_shaders.h  embedded MSL: preprocess, bin, finalize, paint
```

The backend is the only part that includes Metal headers. The C editor and
taushi core remain API-free of Objective-C. `demo/macos/main.m` is the AppKit
host.

## Implemented

- Persistent `BGRA8` render target sized in device pixels.
- **GPU tile binning.** `taushi_preprocess` replays the clip and transform
  stacks on one thread and derives each command's transformed visible bounds,
  effective clip, fingerprint, payload flags and coarse-cell membership.
  `taushi_bin` runs one thread per fine tile, walks the coarse bitset in
  ascending command order, exact-overlaps against the tile, appends to the
  fixed-capacity ordered list, combines the fingerprints, compares with the
  previous frame's hash, and atomically appends changed tiles to the GPU work
  list. `taushi_finalize` copies the work count into indirect dispatch
  arguments.
- **Indirect compute paint.** One threadgroup per dirty tile; each thread owns
  one logical pixel. The painter walks the tile list front-to-back in reverse,
  keeps a premultiplied accumulator, stops when it is opaque, isolates nested
  alpha barriers in shader-local layers, flattens shape groups into one
  silhouette with fill/outline/glow, and handles transforms, textures with
  per-texture nearest/linear sampling, glyph runs, lines and triangles.
- **Overflow without lost pixels.** A tile whose ordered list is full sets its
  overflow bit; the painter scans the full command stream in reverse using the
  preprocessed bounds, clips and transforms. There is no raster fallback for
  overflow.
- **Composition support.** Alpha barriers, nested barriers and shape groups are
  accepted by the compute path. A simple paint kernel without the composition
  state is selected when a frame has no groups; the complex kernel handles
  groups and nested barriers.
- **Threadgroup adaptation.** The paint threadgroup shape is derived from the
  compiled pipeline's `maxTotalThreadsPerThreadgroup`; the pipeline can require
  fewer than `tile_size²` threads. A tile may therefore be painted by more than
  one indirect threadgroup, each owning a row block.
- **Raster fallback.** The old scissored render path remains for compute setup
  failure, tiles larger than 32 pixels, and frames which reference more than 32
  texture slots. The raster path rejects composition groups and transforms
  explicitly; the compute path accepts them.
- Whole-frame digest skip: an idle frame returns before creating a command
  buffer. `TA_FRAME_ALLOW_SKIP` plus an unchanged stream is a CPU-only early
  return.
- Texture revisions are hashed into each command fingerprint. Texture slot
  create/destroy/update invalidates the retained target.
- Persistent target readback through `ta_metal_read_pixels` for tests and
  diagnostics.

## Measured status

MacBook Pro (M1 Pro, 16 GB), macOS 26, 800x600 logical at backing scale 2,
161 commands, tile size 32, `--only-phase` runs of 3000 frames. GPU power is
from `sudo bench/power_bench.sh` with `powermetrics --samplers gpu_power`.

| path | phase | frame time | painted tiles | GPU power |
|---|---|---:|---:|---:|
| compute | idle (`ALLOW_SKIP`, digest hit) | 0.05 ms | 0 | no GPU samples |
| compute | local change | 2.30 ms | 6 | ~360 mW steady |
| compute | forced repaint | 2.55 ms | 475 | ~910 mW mean |
| raster fallback | local change | 2.66 ms | 6 | ~370 mW steady |
| raster fallback | forced repaint | 3.04 ms | 475 | ~870 mW mean |

An idle run produced no GPU power samples at all: the digest skip returns
before any command buffer or dispatch is created. Paired power numbers are
means of 13-17 powermetrics samples; the raster forced run included one 2.0 W
outlier, so its median is lower (~800 mW).

Tile size 16 vs 32 and the compute/raster choice are selectable in the bench:

```sh
./build/taushi-metal-paint-bench --tile=16
./build/taushi-metal-paint-bench --tile=32 --raster
./build/taushi-metal-paint-bench --only-phase=forced --frames=3000
```

The bill of materials is dominated by the binning pass (~1.0-1.6 ms including
its wait) rather than the paint dispatch (~0.5-1.0 ms). On this scene the
compute path is roughly at parity with the retained raster path; it is the
architectural target because it owns composition, transforms and the GPU work
list.

## Waits and lifetime

`submit` still performs two synchronous waits per painted frame: one after the
reset/preprocess/bin/finalize pass (which also provides the dirty count for
diagnostics) and one after the paint pass. Frame-ring slots are triple
buffered, but resources are not retired with fences yet, so the waits are
required. Removing them needs a `MTLSharedEvent` timeline and per-slot
retirement; that is deliberate follow-up work, not an untested shortcut.

## Not yet implemented

- Asynchronous submit and fence-based frame retirement (see above).
- GPU timestamp sampling for per-pass phase times; current phase times include
  the synchronous waits.
- More than 32 texture slots in the compute painter (the raster path handles
  larger slot tables).
- External `MTLTexture`/IOSurface import for video frames.
- Removing the two CPU-side readbacks used for statistics (dirty count and
  per-tile headers). They happen after the paint pass and do not affect
  encoding.

## Notes

- Frame ring buffers are sized from `ta_MetalConfig`. Pass matching capacities
  when the context uses a non-default budget; `NULL` uses the core defaults.
- `ta_MetalConfig.commands_per_tile` (default 64) and `coarse_shift` (default
  3, i.e. 8x8 tiles) size the persistent binning storage. `use_compute_paint`
  defaults to on; set `TA_METAL_COMPUTE_PAINT_OFF` to force the raster path.
- `CAMetalLayer.contentsScale` follows the window backing scale. The tile grid
  stays in logical points while the target is device-sized; the compute painter
  writes a `scale x scale` block per logical pixel.
- All binning, list and work-list storage is allocated at create/resize. The
  frame path performs no general-purpose allocation; the debug build asserts
  `ta_memory_frame_allocs() == 0` before returning a painted frame.
