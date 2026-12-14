# Painter

The painter is the GPU-facing half of taushi. The core describes the UI; the
painter turns that description into pixels and remembers what it has already
painted.

The public contract is in [`src/painter/taushi_gpu.h`](../src/painter/taushi_gpu.h).
This document explains the intended semantics.

## Fixed-size commands

A GPU command is exactly 64 bytes:

```c
typedef struct {
  ta_GpuCommandType type;
  ta_GpuCommandFlags flags;
  float x, y, w, h;          /* geometry and bounds */
  ta_Color color;
  ta_TextureId texture;
  float p0, p1, p2, p3;      /* type-specific */
  uint32_t data0, data1;     /* type-specific */
  uint32_t reserved0, reserved1;
} ta_GpuCommand;
```

The layout is fixed so commands can be uploaded to a GPU buffer without
translation. `reserved0` and `reserved1` are always zero, so a backend can hash
command bytes directly.

Every command's `x/y/w/h` is also the rectangle it can affect. A shape with a
glow, shadow or outline must expand its bounds to include that effect. Group
commands must cover the union of their children. If bounds are wrong, tiles can
keep stale pixels.

## Command language

| Type | Meaning |
|---|---|
| `TA_GPU_RECT` | Rectangle; `color` fill; `p0` corner radius |
| `TA_GPU_CIRCLE` | Ellipse fitted to bounds |
| `TA_GPU_RING` | Ring inside bounds; `p0` is thickness |
| `TA_GPU_DIAMOND` | Diamond fitted to bounds; `p0` corner radius |
| `TA_GPU_TEXTURE` | Textured quad; `texture`, `color` tint, `p0..p3` = u0,v0,u1,v1 |
| `TA_GPU_GLYPHS` | Glyph quads; `texture` atlas, `color`, `data0/1` = range in glyph array |
| `TA_GPU_LINES` | Vertex range; `data0/1` = range, `p0` = width |
| `TA_GPU_TRIANGLES` | Vertex range; `data0/1` = range |
| `TA_GPU_CLIP_PUSH` | Intersect the clip with bounds |
| `TA_GPU_CLIP_POP` | Restore the previous clip |
| `TA_GPU_TRANSFORM_PUSH` | 2D affine; `p0..p3` = a,b,c,d, `data0/1` = e,f as float bits |
| `TA_GPU_TRANSFORM_POP` | Restore the previous transform |
| `TA_GPU_SHAPES_BEGIN` | Begin a combined shape; `color` fill, `data0` outline color, `p0` outline width, `p1` glow radius |
| `TA_GPU_SHAPES_END` | Combine the child geometry and apply the group style |
| `TA_GPU_ALPHA_BEGIN` | Begin an opacity group; `p0` opacity; bounds cover the subtree |
| `TA_GPU_ALPHA_END` | Composite the group once at the group opacity |

Shape groups exist so overlapping pieces can be filled and outlined as one
object. Inside a group, child commands contribute geometry, not individual
fills. Alpha barriers exist so a popup or overlay can be faded as a unit instead
of fading each child separately; nested barriers may be supported by a backend,
or rejected in a first implementation.

## Frame and backend

```c
typedef struct {
  const ta_GpuCommand *commands;
  uint32_t command_count;
  const ta_Vertex *vertices;
  uint32_t vertex_count;
  const ta_Glyph *glyphs;
  uint32_t glyph_count;
  const ta_TextureRevision *textures;
  uint32_t texture_count;
  uint64_t frame_id;
  double time;
  uint32_t flags;
} ta_Frame;
```

A backend provides the vtable in `taushi_gpu.h`:

- `init`, `shutdown`, `resize`;
- texture creation/update/destruction;
- `submit` — bin, hash, paint changed tiles into a persistent target;
- `present` — hand the target to the display;
- `invalidate` — force a region to repaint.

`submit` returns `1` if it painted, `0` if it skipped the whole painter, and a
negative value on error. `ta_PaintStats` reports tile counts so the editor can
display diagnostics or decide whether to keep rendering.

The backend owns its target and tile storage. The frame is valid only for the
duration of `submit`; a backend that renders asynchronously must copy what it
needs.

## What a backend must implement

The Metal backend currently:

1. Uploads the linear display list, glyphs, vertices and texture revisions.
2. Runs a preprocess kernel that replays clip/transform state and derives each
   command's transformed bounds, effective clip, fingerprint and coarse-cell
   membership.
3. Bins commands into ordered per-tile lists with a compute kernel, compares
   each tile fingerprint with the previous frame's and appends changed tiles to
   an atomic GPU work list.
4. Copies the work count into indirect dispatch arguments and paints 16x16
   device-pixel blocks with a 4x16 threadgroup (four pixels per thread). The
   painter accumulates front-to-back, isolates alpha barriers and flattens
   shape groups in shader-local state, and scans the full command stream for
   tiles whose list overflowed.
5. Uses the older scissored render path only when compute setup fails, the tile
   is larger than 32 pixels, or more than 32 texture slots are referenced.

The CPU reference and the portable cache remain the semantic oracle for
composition, transforms and tile-list overflow.

## Group and alpha semantics

- Shape group children are evaluated as combined coverage; internal edges
  disappear. The group's fill/outline is applied after combining. A backend
  that cannot combine distance fields yet may approximate the group by painting
  children normally, but must document that behavior.
- Alpha barriers save the accumulated pixel result, draw the subtree into a
  separate result, apply opacity, and composite once. A simple backend can use
  an offscreen tile texture; the Blick painter keeps this in shader-local state.
- Only one alpha barrier is required to work initially. Nested barriers are
  optional for a backend but reserved by the ABI.

## Resource revisions

External content is not described by command bytes alone. For every texture
sampled by a frame, the editor supplies a revision:

```c
typedef struct {
  ta_TextureId id;
  uint64_t revision;
} ta_TextureRevision;
```

The painter must mix revisions into tile hashes for commands that use the
texture. Cursor shaders, video previews and animations can instead set
`TA_GPU_FLAG_DYNAMIC` or `TA_GPU_FLAG_NOCACHE`.

## Constraints

- Commands are fixed-capacity; `ta_GpuList` constructors return `NULL`
  when full. The editor should size buffers from its maximum expected command
  count and assert in debug builds.
- The ABI is versioned by `TA_GPU_ABI_VERSION`; a backend must reject a vtable
  with a different major version.
- The first real backend is Metal. The Windows/D3D12 backend should implement
  the same command semantics rather than fork the UI code.
