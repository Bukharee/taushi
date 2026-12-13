/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_CPU_H
#define TAUSHI_CPU_H

#include "taushi_gpu.h"
#include "taushi_cache.h"

#define TA_CPU_MAX_TEXTURES 32
/* Nested alpha barriers are rare; four levels cover popups fading tooltips and
** a dialog. Deeper scopes keep painting but are flattened into the parent. */
#define TA_CPU_ALPHA_DEPTH 4

typedef struct {
  /* Command budget covered by the coarse bitsets. A frame above this falls
  ** back to the full scan instead of losing correctness. 0 uses the default. */
  int max_commands;
  /* Fixed number of entries per tile before that tile falls back. */
  int commands_per_tile;
  /* log2 of tiles per coarse cell; 0 uses the default (8x8 tiles). */
  int coarse_shift;
} ta_CpuBackendConfig;

typedef struct {
  int width, height;
  uint32_t format;
  uint32_t flags;
  const void *pixels;
} ta_CpuTexture;

/*
** A reference backend. It consumes the same ta_Frame and ta_GpuCommand
** display list as the Metal backend, owns a persistent ARGB canvas, and uses
** the same tile cache to repaint only changed regions.
**
** It intentionally supports only the drawing needed by the reference UI
** (rects, textures, glyphs, clipping and the simple analytic shapes). Alpha
** barriers and shape groups are left to the GPU backend for now.
*/
typedef struct {
  ta_Backend backend;
  unsigned *pixels;             /* ARGB, width * height */
  int width, height;
  ta_Cache cache;
  ta_CacheTile *tiles;
  int tile_capacity;
  int tile_size;
  ta_CpuTexture textures[TA_CPU_MAX_TEXTURES];
  uint32_t texture_generations[TA_CPU_MAX_TEXTURES];
  int texture_count;
  /* One saved tile per open alpha barrier. Allocated at creation, never in the
  ** frame path. */
  unsigned *alpha_scratch;
  size_t alpha_scratch_size;
  /* Caller-visible acceleration storage is owned by the backend and rebuilt
  ** only at creation/resize, never in the frame path. */
  void *bins_memory;
  size_t bins_memory_size;
  int bins_max_commands;
  int bins_commands_per_tile;
  int bins_coarse_shift;
} ta_CpuBackend;

int ta_cpu_backend_init(ta_CpuBackend *cpu_backend, unsigned *pixels,
  int width, int height, int tile_size,
  ta_CacheTile *tiles, int tile_capacity);

/* Same as ta_cpu_backend_init with explicit tile-list budgets. A NULL config
** uses TA_CACHE_DEFAULT_MAX_COMMANDS, TA_CACHE_DEFAULT_COMMANDS_PER_TILE and
** TA_CACHE_DEFAULT_COARSE_SHIFT. */
int ta_cpu_backend_init_ex(ta_CpuBackend *cpu_backend, unsigned *pixels,
  int width, int height, int tile_size,
  ta_CacheTile *tiles, int tile_capacity,
  const ta_CpuBackendConfig *config);

ta_Backend *ta_cpu_backend(ta_CpuBackend *cpu_backend);

#endif
