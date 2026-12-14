# Metal backend

`ta_BackendVTable` implementation for macOS, built on `CAMetalLayer` and
persistent Metal buffers.

## Files

```
taushi_metal.h          C-callable API and ta_MetalConfig
taushi_metal.m          ObjC backend, pipelines, texture slots, raster fallback
taushi_metal_shaders.h  embedded MSL: bin, finalize, paint
```

The backend is the only part that includes Metal headers. The C editor and
taushi core remain API-free of Objective-C. `demo/macos/main.m` is the AppKit
host.

## Implemented

- Persistent `BGRA8` render target sized in device pixels.
- **CPU derivation, GPU binning.** The backend replays the clip and transform
  stacks on the CPU and derives each command's transformed visible bounds,
  effective clip, fingerprint and coarse-cell membership into persistent
  shared buffers. The CPU also unions every changed command's old and new
  bounds into one pixel rectangle, then converts it to a dirty tile rectangle.
  Hashing glyph/vertex payloads and texture revisions happens in the same pass,
  so the GPU never runs a serial stack replay or a whole-frame hash pass.
  `taushi_bin` runs only over the dirty tile rectangle, walks the coarse bitset
  in ascending command order, exact-overlaps against the tile, appends to the
  fixed-capacity ordered list, writes the tile header and atomically appends
  the tile to the GPU work list. When the topmost command touching a tile is an
  opaque, untransformed, square-corner rectangle outside every composition
  group and covers the whole tile, the header carries its colour and the paint
  kernel fills the tile without decoding a command list. `taushi_finalize` copies the work count into
  indirect dispatch arguments.
- **Indirect compute paint.** One indirect threadgroup per 16x16 **device**
  pixel block. Following Vello's fine rasterizer shape, a 64-thread group
  (4x16) processes four consecutive pixels per thread, so command decode and
  branching are amortized four ways. The painter walks the tile list
  front-to-back in reverse, keeps a premultiplied four-lane accumulator, stops
  when every lane is opaque, isolates nested alpha barriers in shader-local
  layers, flattens shape groups into one silhouette with fill/outline/glow, and
  handles transforms, textures with per-texture nearest/linear sampling, glyph
  runs, lines and triangles. Untransformed glyph quads are snapped to the
  device pixel grid exactly like the raster path, so Retina text stays crisp.
- **Overflow without lost pixels.** A tile whose ordered list is full sets its
  overflow bit; the painter scans the full command stream in reverse using the
  preprocessed bounds, clips and transforms. There is no raster fallback for
  overflow.
- **Composition support.** Alpha barriers, nested barriers and shape groups are
  accepted by the compute path. A simple paint kernel without the composition
  state is selected when a frame has no groups; the complex kernel handles
  groups and nested barriers.
- **Logical damage, device paint.** The cache still bins in logical points, but
  painting runs at device resolution. Each dirty logical tile is split into
  16x16 device blocks (four blocks for a 32-pixel tile at scale 2) and the
  indirect work list is multiplied by the block count. A 1-pixel/thread
  composition kernel uses the same blocks with a 16x16 threadgroup. This keeps
  Retina text and curves crisp without painting logical pixels.
- **Raster fallback.** The old scissored render path remains for compute setup
  failure, tiles larger than 32 pixels, and frames which reference more than 64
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

MacBook Pro (M1 Pro, 16 GB), macOS 26, `-DCMAKE_BUILD_TYPE=Release`,
800x600 logical at backing scale 2, 161 commands, default tile size 16,
300-400 frame benchmark phases. "Normal" is the bench with
`synchronous_submit = 1` (one fence wait) so per-frame stats are immediate. GPU bin/paint columns are pass durations from the counter sample
buffer where supported; raster fallback numbers are CPU encode times because
that path is still synchronous.

| path | phase | frame time | painted tiles | CPU derive | GPU pass |
|---|---|---:|---:|---:|---:|
| compute | idle (digest hit) | 0.04-0.06 ms | 0 | - | - |
| compute | local change | 0.25-0.29 ms | 12 | ~0.005 ms | ~0.04-0.05 ms |
| compute | forced repaint | 0.51-0.57 ms | 1900 | ~0.006 ms | ~0.27-0.33 ms |
| raster fallback | local change | 0.98 ms | 12 | - | 0.63/0.29 ms CPU |
| raster fallback | forced repaint | 1.14 ms | 1900 | - | 0.63/0.47 ms CPU |

The raster rows are from the earlier run; that path is unchanged and those
numbers are CPU encode time. An idle run creates **no command buffer and no
dispatch**: the digest skip returns first.

The forced compute repaint is ~0.51-0.57 ms with one fence wait, or ~0.29 ms
per frame when submitted asynchronously (GPU-bound); a local change drops to
~0.06-0.08 ms of async CPU time. 723 of the 1900 forced tiles are single-colour fills
detected by bin, so the paint kernel can write them without decoding a command
list. Bin, finalize and paint share one compute pass; the measured pass covers
all three. The demo (473 commands, 4000 logical tiles, 18772 per-tile
entries) reports ~0.23-0.39 ms of submit time and ~2.8-4.5 ms painting at
1280x800 device resolution after warm-up; the editor scene is GPU-bound and
its shader mix (text glyph runs, rounded shapes, glow) dominates.

The Retina equivalence test renders the same plain frame through both painters
with window-backed views at backing scale 2: only 52 of 256,000 device pixels
differ, all on the line caps where the compute painter follows the CPU
reference's analytic coverage and the raster path rasterizes a quad.

Tile size, paint path and a single phase are selectable:

```sh
./build/taushi-metal-paint-bench --tile=16
./build/taushi-metal-paint-bench --tile=16 --async
./build/taushi-metal-paint-bench --tile=32 --raster
./build/taushi-metal-paint-bench --only-phase=forced --frames=3000
```

`--async` submits all frames without per-frame flushes and flushes once per
phase; it reports CPU time per frame (GPU-bound ~0.29 ms forced, 0.06-0.08 ms
local on this machine) and the last completed frame's GPU counters. Without
`--async` the bench uses `synchronous_submit`, so the frame time includes one
fence wait (0.51-0.57 ms forced).

Tile 16 measured slightly better than 32 in both paths on this scene; it is
the Metal default. CPU derivation and the fixed submit/fence cost dominate a
local change; the paint pass dominates a forced repaint.

**Threadgroup shape.** The simple kernel uses `4x16x1` (64 threads, four
pixels per thread, Vello's fine-rasterizer shape). The composition kernel uses
`16x16x1` (256 threads, one pixel per thread). Both stay below their compiled
`maxTotalThreadsPerThreadgroup` limits (512 and 896 on this GPU). The earlier
one-pixel `32x32` shape measured 1.5-1.8 ms forced on the same scene; the
`4x16` four-pixel shape measures ~1.0-1.1 ms, which is why it is the default.

## Submission and retirement

The compute path is asynchronous by default. `submit` uploads into a frame
slot, derives the command state on the CPU, then encodes bin/finalize/paint
into **one command buffer and one compute pass**, signals a `MTLSharedEvent`,
and returns without `waitUntilCompleted`. Three frame slots own separate bin/paint buffers; a slot
is reused only after its previous shared-event value has been signaled. The
derived command hashes and bounds also roll over those slots, so frame N is
compared against frame N-1 without a swap race. The dirty tile rectangle is
known before encoding, so bin is dispatched only over the changed tiles and
the shader does not read a previous-frame tile hash. The target is shared but
the queue serializes paint and present work.

Because the GPU counters are not read synchronously, the `ta_PaintStats`
returned by an async `submit` contain encode-time fields and
`TA_PAINT_STATUS_PAINTED`; tile counts are filled later. Call:

```c
ta_metal_flush(metal);
ta_metal_last_stats(metal, &stats);
```

to wait for all submitted frames and retrieve the completed counters. Tests and
the benchmark set `ta_MetalConfig.synchronous_submit = 1`, which waits on the
frame's fence inside `submit` and fills the stats immediately (still one fence
wait, not a command-buffer wait). The raster fallback remains synchronous
because it needs the dirty-tile list to encode render runs.

GPU timestamps use a two-sample `MTLCounterSampleBuffer` around the single
compute pass. This M1 Pro supports stage-boundary sampling, so
`paint_time_ms` is the real GPU duration of bin+finalize+paint and
`hash_time_ms` is the CPU derivation time. Devices which report no
stage-boundary sampling fall back to CPU encode durations; `wait_time_ms`
always carries the fence/Timeline wait. No numbers in this document are
fabricated from unsupported counters.

Per-slot compute storage triples the bin/paint buffers. At 4K with tile 16,
prefer tile 32 or a lower `commands_per_tile` to keep that bounded.

## Notes

- Frame ring buffers are sized from `ta_MetalConfig`. Pass matching capacities
  when the context uses a non-default budget; `NULL` uses the core defaults.
- `ta_MetalConfig.commands_per_tile` (default 64) and `coarse_shift` (default
  3, i.e. 8x8 tiles) size the persistent binning storage. `tile_size` defaults
  to 16; `use_compute_paint` defaults to on. Set `TA_METAL_COMPUTE_PAINT_OFF`
  to force the raster path. `synchronous_submit` defaults to 0; set 1 for
  immediate `ta_PaintStats` (still one fence wait). Tile-list storage is
  `tiles * commands_per_tile * 4` bytes: at 4K, prefer tile 32 or a smaller
  `commands_per_tile` to keep it bounded.
- `CAMetalLayer.contentsScale` follows the window backing scale. The damage
  grid stays in logical points while the target and the fine-raster blocks are
  device-sized; one logical tile expands to ceil(tile_size * scale / 16)^2
  paint blocks.
- All binning, list and work-list storage is allocated at create/resize. The
  frame path performs no general-purpose allocation; the debug build asserts
  `ta_memory_frame_allocs() == 0` before returning a painted frame.
