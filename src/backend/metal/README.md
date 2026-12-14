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
  list. A second kernel hashes each command's glyph/vertex payloads and
  texture revision with one thread per command, so rich text does not serialize
  the one-thread stack replay. `taushi_finalize` copies the work count into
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
161 commands, default tile size 16, 3000-frame `--only-phase` runs. "Normal"
is the bench without an external sampler; "power" is the same phase under
`powermetrics --samplers gpu_power`. Frame times are stable across runs; GPU
power on this laptop varied with background activity, so the table reports the
observed ranges rather than a single number.

| path | phase | normal frame | power frame | GPU power range |
|---|---|---:|---:|---:|
| compute | idle (`ALLOW_SKIP`, digest hit) | 0.05-0.08 ms | - | no GPU samples |
| compute | local change | 0.91-1.00 ms | 2.46-2.62 ms | ~360-1020 mW* |
| compute | forced repaint | 1.13-1.18 ms | 3.05-3.17 ms | ~690-860 mW |
| raster fallback | local change | 0.98-1.01 ms | 2.78-2.90 ms | ~300-800 mW* |
| raster fallback | forced repaint | 1.15-1.17 ms | 3.13-3.17 ms | ~730-770 mW |

\* The local-change power trials were visibly contaminated by background GPU
activity in one run (a 2.4 W sample appeared); the frame times and the forced
trials are the reliable signals. Representative phase breakdown (tile 16, normal bench):

| run | painted tiles | draw entries | hash/bin | paint | wait + submit |
|---|---:|---:|---:|---:|---:|
| compute forced | 1900 | 3887 | 0.65-0.68 ms | 0.48 ms | 1.12-1.16 ms |
| compute local | 12 | 40 | 0.65-0.70 ms | 0.24-0.31 ms | 0.90-1.00 ms |
| idle (digest skip) | 0 | 0 | 0.01-0.02 ms | 0.00 ms | 0.01-0.02 ms |
| raster forced | 1900 | 4048 | 0.66 ms | 0.48 ms | 1.14-1.17 ms |

Draw entries are per-tile list entries, not unique display-list commands.
The binning pass dominates a local change; the paint pass dominates a forced
repaint.

An idle run produced **no GPU power samples at
all**: the digest skip returns before any command buffer or dispatch is
created. The compute path is at parity with the raster path for a forced
repaint and faster for a clean local change, while rendering text and curves at
device resolution.

The Retina equivalence test renders the same plain frame through both painters
with window-backed views at backing scale 2: only 52 of 256,000 device pixels
differ, all on the line caps where the compute painter follows the CPU
reference's analytic coverage and the raster path rasterizes a quad.

Tile size, paint path and a single phase are selectable:

```sh
./build/taushi-metal-paint-bench --tile=16
./build/taushi-metal-paint-bench --tile=32 --raster
./build/taushi-metal-paint-bench --only-phase=forced --frames=3000
```

The AppKit demo accepts `--raster` for visual A/B and prints per-frame paint
stats to stderr when `TAUSHI_DEMO_STATS=1` is set. On the current 1280x800
editor mock at scale 2 it reports 473 commands, 4000 logical tiles and 18772
per-tile draw entries; after the parallel payload-hash split, warmed frames
submit in about 4-7 ms and the first frame (pipeline warm-up) in about
18-22 ms.

Tile 16 measured slightly better than 32 in both paths on this scene; it is
the Metal default. The binning pass dominates the frame cost; the paint
dispatch is ~0.48 ms of the ~1.15 ms forced repaint.

**Threadgroup shape.** The simple kernel uses `4x16x1` (64 threads, four
pixels per thread, Vello's fine-rasterizer shape). The composition kernel uses
`16x16x1` (256 threads, one pixel per thread). Both stay below their compiled
`maxTotalThreadsPerThreadgroup` limits (512 and 896 on this GPU). The earlier
one-pixel `32x32` shape measured 1.5-1.8 ms forced on the same scene; the
`4x16` four-pixel shape measures ~1.15 ms, which is why it is the default.

### Baseline gate

Before the compute binning rewrite, the same 800x600 scene at tile 32 measured
idle 0.06 ms, local change 0.85 ms and forced repaint 1.12 ms through the
raster+cache path. The current compute path at tile 16 measures idle 0.05 ms,
local change 0.91-1.00 ms and forced repaint 1.13-1.18 ms. Raw frame time is
therefore at parity, not a large win; the delivered change is the GPU work
list, composition/transform support and device-resolution text at that cost.
The earlier path could not paint alpha/shape groups or transforms at all and
replicated logical pixels on Retina.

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
- A compact per-tile command stream (Vello's PTCL model) so the fine rasterizer
  decodes short command tags instead of full 64-byte scene commands. The
  current per-tile lists and four-pixel threads are the first step.

## Notes

- Frame ring buffers are sized from `ta_MetalConfig`. Pass matching capacities
  when the context uses a non-default budget; `NULL` uses the core defaults.
- `ta_MetalConfig.commands_per_tile` (default 64) and `coarse_shift` (default
  3, i.e. 8x8 tiles) size the persistent binning storage. `tile_size` defaults
  to 16; `use_compute_paint` defaults to on. Set `TA_METAL_COMPUTE_PAINT_OFF`
  to force the raster path. Tile-list storage is
  `tiles * commands_per_tile * 4` bytes: at 4K, prefer tile 32 or a smaller
  `commands_per_tile` to keep it bounded.
- `CAMetalLayer.contentsScale` follows the window backing scale. The damage
  grid stays in logical points while the target and the fine-raster blocks are
  device-sized; one logical tile expands to ceil(tile_size * scale / 16)^2
  paint blocks.
- All binning, list and work-list storage is allocated at create/resize. The
  frame path performs no general-purpose allocation; the debug build asserts
  `ta_memory_frame_allocs() == 0` before returning a painted frame.
