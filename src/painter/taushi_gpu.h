/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_GPU_H
#define TAUSHI_GPU_H

#include <stdint.h>
#include "taushi_display.h"

/*
** taushi's painter backend ABI.
**
** The core emits one linear display list of ta_GpuCommand records. A painter
** backend turns that list into pixels: it bins commands into tiles, hashes the
** inputs and repaints only changed tiles into a persistent target.
**
** Backends are platform-specific (Metal on macOS, D3D12 on Windows, a CPU
** reference renderer for tests). The command language describes rendering, not
** widgets: a backend never sees a window, button or timeline.
*/

#define TA_GPU_ABI_VERSION TA_DISPLAY_ABI_VERSION

/* submit() results. The old boolean contract is preserved by `painted`; new
** callers should use `status` so a capacity or unsupported-command failure is
** not mistaken for a clean skip. */
enum {
  TA_PAINT_STATUS_PAINTED = 1,
  TA_PAINT_STATUS_SKIPPED = 0,
  TA_PAINT_STATUS_ERROR_UNSUPPORTED = -1,
  TA_PAINT_STATUS_ERROR_CAPACITY = -2,
  TA_PAINT_STATUS_ERROR_INVALID = -3,
  TA_PAINT_STATUS_ERROR_DEVICE = -4
};

typedef struct {
  uint32_t tiles_total;
  uint32_t tiles_painted;
  uint32_t tiles_skipped;
  uint32_t draw_calls;
  uint32_t frame_allocs;
  uint64_t frame_id;
  int painted;
  /* Diagnostics. Times are CPU wall-clock milliseconds for the submit call;
  ** GPU timestamps are backend-specific additions. */
  int status;                 /* TA_PAINT_STATUS_* */
  uint32_t commands_total;
  uint32_t commands_binned;
  uint32_t draw_commands;
  uint32_t state_commands;
  uint32_t max_commands_per_tile;
  uint32_t tile_list_overflows;
  uint32_t dirty_reasons;     /* ta_CACHE_DIRTY_* bits */
  uint32_t bytes_uploaded;
  uint32_t hash_skipped;      /* whole-frame digest short-circuit */
  double hash_time_ms;
  double bin_time_ms;
  double paint_time_ms;
  double wait_time_ms;
  double submit_time_ms;
} ta_PaintStats;

/* Why a frame could not be submitted. `command_index` and `command_type`
** identify the first offending command; both are zero for whole-frame
** failures. */
typedef struct {
  int status;                 /* TA_PAINT_STATUS_* */
  int reason;
  uint32_t command_index;
  ta_GpuCommandType command_type;
} ta_PaintValidation;

enum {
  TA_PAINT_VALID = 0,
  TA_PAINT_INVALID_COMMAND_TYPE,
  TA_PAINT_INVALID_COMMAND_RANGE,
  TA_PAINT_UNBALANCED_CLIP,
  TA_PAINT_UNBALANCED_GROUP,
  TA_PAINT_UNBALANCED_TRANSFORM,
  TA_PAINT_INVALID_BOUNDS,
  TA_PAINT_GROUP_BOUNDS,
  TA_PAINT_INVALID_FRAME
};

enum {
  /* Treat type values at or above TA_GPU_COUNT as caller-defined no-op
  ** commands. The CPU reference backend uses this so tests and preview hosts
  ** can hash custom payloads without teaching the painter about them. */
  TA_FRAME_VALIDATE_ALLOW_CUSTOM = 1u << 0,
  /* Check that every alpha/shape group's bounds contain its children. Stale
  ** pixels are the usual symptom when this contract is broken. */
  TA_FRAME_VALIDATE_GROUP_BOUNDS = 1u << 1
};

/* Validate the structural invariants every painter relies on: known command
** types, glyph/vertex ranges inside the frame, balanced clip/group/transform
** nesting and non-negative draw bounds. Backends still reject command types
** they do not implement; this catches streams which cannot be painted by any
** backend. */
int ta_frame_validate(const ta_Frame *frame, uint32_t options,
  ta_PaintValidation *validation);


/*============================================================================
** command list builder
**============================================================================*/

#define TA_GPU_COMPOSITION_DEPTH 16

typedef struct {
  ta_GpuCommand *commands;
  uint32_t command_capacity;
  uint32_t command_count;
  ta_Vertex *vertices;
  uint32_t vertex_capacity;
  uint32_t vertex_count;
  ta_Glyph *glyphs;
  uint32_t glyph_capacity;
  uint32_t glyph_count;
  /* Open alpha/shape scopes. The matching end patches the begin command's
  ** bounds with the union of its children. */
  uint32_t composition_commands[TA_GPU_COMPOSITION_DEPTH];
  int composition_depth;
  /* Set when a group union cannot be represented in int coordinates. The
  ** frame validation rejects the sentinel bounds left on the group. */
  int composition_overflow;
} ta_GpuList;

void ta_gpu_list_init(ta_GpuList *list,
  ta_GpuCommand *commands, uint32_t command_capacity,
  ta_Vertex *vertices, uint32_t vertex_capacity,
  ta_Glyph *glyphs, uint32_t glyph_capacity);
void ta_gpu_list_reset(ta_GpuList *list);

/* pack a color into the 0xAABBGGRR layout used by raw command fields */
uint32_t ta_gpu_pack_color(ta_Color color);

/* All push functions return NULL if capacity is exhausted and leave the list
** unchanged. */
ta_GpuCommand *ta_gpu_push(ta_GpuList *list, ta_GpuCommandType type);
ta_GpuCommand *ta_gpu_rect(ta_GpuList *list, ta_Rect rect,
  ta_Color color, float radius);
ta_GpuCommand *ta_gpu_circle(ta_GpuList *list, ta_Rect rect, ta_Color color);
ta_GpuCommand *ta_gpu_ring(ta_GpuList *list, ta_Rect rect,
  ta_Color color, float thickness);
ta_GpuCommand *ta_gpu_texture(ta_GpuList *list, ta_Rect rect,
  ta_TextureId texture, ta_Color tint);
ta_GpuCommand *ta_gpu_texture_uv(ta_GpuList *list, ta_Rect rect,
  ta_TextureId texture, ta_Color tint,
  float u0, float v0, float u1, float v1);
ta_GpuCommand *ta_gpu_glyphs(ta_GpuList *list, ta_Rect bounds,
  ta_TextureId atlas, ta_Color color, const ta_Glyph *glyphs,
  uint32_t glyph_count);
ta_GpuCommand *ta_gpu_triangles(ta_GpuList *list, ta_Rect bounds,
  const ta_Vertex *vertices, uint32_t vertex_count);
ta_GpuCommand *ta_gpu_lines(ta_GpuList *list, ta_Rect bounds,
  const ta_Vertex *vertices, uint32_t vertex_count, float width);
ta_GpuCommand *ta_gpu_clip_push(ta_GpuList *list, ta_Rect rect);
ta_GpuCommand *ta_gpu_clip_pop(ta_GpuList *list);
ta_GpuCommand *ta_gpu_alpha_begin(ta_GpuList *list,
  ta_Rect bounds, float opacity);
ta_GpuCommand *ta_gpu_alpha_end(ta_GpuList *list);
ta_GpuCommand *ta_gpu_shapes_begin(ta_GpuList *list, ta_Rect bounds,
  ta_Color fill, ta_Color outline, float outline_width);
ta_GpuCommand *ta_gpu_shapes_end(ta_GpuList *list);
ta_GpuCommand *ta_gpu_transform_push(ta_GpuList *list, ta_Rect bounds,
  float a, float b, float c, float d, float e, float f);
ta_GpuCommand *ta_gpu_transform_pop(ta_GpuList *list);


/*============================================================================
** backend interface
**============================================================================*/

enum {
  TA_COLOR_SPACE_SRGB = 0,
  TA_COLOR_SPACE_DISPLAY_P3,
  TA_COLOR_SPACE_EXTENDED_LINEAR
};

enum {
  TA_TEXTURE_RGBA8 = 0,
  TA_TEXTURE_BGRA8,
  TA_TEXTURE_R8,
  TA_TEXTURE_RGBA16F
};

enum {
  TA_TEXTURE_DYNAMIC  = 1u << 0,
  TA_TEXTURE_EXTERNAL = 1u << 1,
  TA_TEXTURE_MIPMAPS  = 1u << 2,
  /* Sample with linear filtering. Anti-aliased glyph atlases set this; pixel
  ** art, icons and UI atlas sprites leave it clear and stay nearest-neighbour. */
  TA_TEXTURE_SMOOTH   = 1u << 3
};

typedef struct {
  int width, height;
  float scale;
  int tile_size;            /* 0 = backend default */
  int vsync;
  int color_space;          /* TA_COLOR_SPACE_* */
} ta_SurfaceDesc;

typedef struct {
  int width, height;
  uint32_t format;          /* TA_TEXTURE_* */
  uint32_t flags;           /* TA_TEXTURE_* flags */
  void *native;             /* backend-specific (IOSurface, MTLTexture, ...) */
} ta_TextureDesc;

typedef struct {
  int x, y, w, h;
  int stride;               /* bytes per row */
  const void *pixels;
} ta_TextureUpdate;

typedef struct ta_Backend ta_Backend;
typedef struct ta_BackendVTable ta_BackendVTable;

struct ta_Backend {
  const ta_BackendVTable *vt;
  void *user;
};

struct ta_BackendVTable {
  uint32_t abi_version;
  const char *name;

  int  (*init)(ta_Backend *backend, const ta_SurfaceDesc *desc);
  void (*shutdown)(ta_Backend *backend);
  int  (*resize)(ta_Backend *backend,
         int width, int height, float scale);

  int  (*create_texture)(ta_Backend *backend,
         const ta_TextureDesc *desc, ta_TextureId *texture);
  void (*destroy_texture)(ta_Backend *backend, ta_TextureId texture);
  int  (*update_texture)(ta_Backend *backend, ta_TextureId texture,
         const ta_TextureUpdate *update);

  /* Submit a frame. The backend bins commands into tiles, hashes them against
  ** the previous frame and paints only changed tiles. Returns 0 if the frame
  ** was skipped, 1 if painted, or a negative value on error. */
  int  (*submit)(ta_Backend *backend, const ta_Frame *frame,
         ta_PaintStats *stats);
  int  (*present)(ta_Backend *backend);

  /* Force tiles to be repainted; useful for external content revisions. */
  void (*invalidate)(ta_Backend *backend, ta_Rect rect);
};

/* Returns nonzero when the backend's major ABI version matches this build. */
int ta_backend_abi_compatible(const ta_BackendVTable *vt);

#endif
