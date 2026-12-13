/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_DISPLAY_H
#define TAUSHI_DISPLAY_H

#include <stdint.h>
#include "taushi_types.h"

/*
** The renderer-facing display list.
**
** This is the single command language shared by the CPU reference backend and
** the GPU backends. The UI core emits these commands directly; there is no
** second, string-based command model and no translation pass.
**
** Commands are fixed at 64 bytes, carry their affected bounds, and are emitted
** in final draw order. The display list is a pure description: it owns no
** pixels and no platform resources.
*/

#define TA_DISPLAY_ABI_VERSION 0x00020000u
#define TA_GPU_COMMAND_SIZE 64
#define TA_GPU_NO_TEXTURE 0xffffffffu

typedef uint32_t ta_TextureId;
typedef uint32_t ta_GpuCommandType;
typedef uint32_t ta_GpuCommandFlags;

enum {
  TA_GPU_FLAG_NONE     = 0,
  /* the command's bounds are fully covered with opaque pixels */
  TA_GPU_FLAG_OPAQUE   = 1u << 0,
  /* content changes independently of the command stream (animated shader,
  ** video frame, cursor blink); included in the damage key or repainted */
  TA_GPU_FLAG_DYNAMIC  = 1u << 1,
  /* the command must not be skipped by the tile cache */
  TA_GPU_FLAG_NOCACHE = 1u << 2
};

enum {
  TA_GPU_NONE = 0,

  /* analytic shapes; x/y/w/h is both geometry and bounds */
  TA_GPU_RECT,            /* color; p0 = corner radius */
  TA_GPU_CIRCLE,          /* color */
  TA_GPU_RING,            /* color; p0 = ring thickness */
  TA_GPU_DIAMOND,         /* color; p0 = corner radius */

  /* textured shapes */
  TA_GPU_TEXTURE,         /* texture, color tint; p0..p3 = u0,v0,u1,v1 */
  TA_GPU_GLYPHS,          /* texture atlas, color; data0 = first glyph,
                          ** data1 = glyph count */

  /* generated geometry */
  TA_GPU_LINES,           /* data0 = first vertex, data1 = count,
                          ** p0 = line width */
  TA_GPU_TRIANGLES,       /* data0 = first vertex, data1 = count */

  /* state */
  TA_GPU_CLIP_SET,        /* set the absolute clip rect */
  TA_GPU_CLIP_PUSH,       /* intersect the clip with bounds */
  TA_GPU_CLIP_POP,
  TA_GPU_TRANSFORM_PUSH,  /* p0..p3 = a,b,c,d; data0/data1 = e,f as float bits;
                          ** x/y/w/h = transformed bounds */
  TA_GPU_TRANSFORM_POP,

  /* composition */
  TA_GPU_SHAPES_BEGIN,    /* color = fill; data0 = outline color;
                          ** p0 = outline width; p1 = glow radius;
                          ** x/y/w/h = union of child bounds */
  TA_GPU_SHAPES_END,
  TA_GPU_ALPHA_BEGIN,     /* p0 = opacity; x/y/w/h = union of child bounds */
  TA_GPU_ALPHA_END,

  TA_GPU_COUNT
};

/*
** The command layout is fixed. Type-specific fields are documented above.
** `reserved` must be zero so a painter can hash the command bytes without
** false invalidations.
*/
typedef struct {
  ta_GpuCommandType type;
  ta_GpuCommandFlags flags;
  float x, y, w, h;
  ta_Color color;
  ta_TextureId texture;
  float p0, p1, p2, p3;
  uint32_t data0, data1;
  uint32_t reserved0, reserved1;
} ta_GpuCommand;

/* compile-time ABI check */
typedef char ta__gpu_command_size_check[
  (sizeof(ta_GpuCommand) == TA_GPU_COMMAND_SIZE) ? 1 : -1];

typedef struct {
  float x, y, w, h;
  float u0, v0, u1, v1;
} ta_Glyph;

typedef struct {
  float x, y;
  float u, v;
  ta_Color color;
} ta_Vertex;

typedef struct {
  ta_TextureId id;
  uint64_t revision;
} ta_TextureRevision;

enum {
  TA_FRAME_ALLOW_SKIP  = 1u << 0,
  TA_FRAME_FORCE_PAINT = 1u << 1,
  /* The core detected a malformed frame (a budget overflow, an unbalanced
  ** scope, or a composition crossing roots). Backends must reject it instead
  ** of painting a partial image. */
  TA_FRAME_INVALID     = 1u << 2
};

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
  /* Set when the core could not build a complete frame (budget overflow,
  ** unbalanced scope, cross-root composition). Separate from `flags` so a
  ** host assigning TA_FRAME_ALLOW_SKIP cannot accidentally clear it. */
  int failed;
} ta_Frame;

#endif
