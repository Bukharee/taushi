/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_METAL_H
#define TAUSHI_METAL_H

#include "taushi_gpu.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ta_MetalBackend ta_MetalBackend;

typedef struct {
  uint32_t command_capacity;
  uint32_t glyph_capacity;
  uint32_t vertex_capacity;
  uint32_t texture_capacity;
  int tile_size;            /* 0 = 16 pixels for the Metal backend */
  /* Fixed command-list budget per tile for the compute binning path. A tile
  ** which needs more entries sets its overflow bit and the painter scans the
  ** full command stream for that tile instead of dropping pixels. 0 uses 64. */
  uint32_t commands_per_tile;
  /* log2 of tiles per coarse binning cell; 0 uses 3 (8x8 tiles). */
  uint32_t coarse_shift;
  /* Nonzero enables the GPU tile-list and compute paint path. 0 keeps the
  ** documented default (enabled); set TA_METAL_COMPUTE_PAINT_OFF to force the
  ** raster fallback. A backend with compute support which meets an unsupported
  ** frame falls back to the raster path by itself. */
  uint32_t use_compute_paint;
  /* 1 makes submit wait for the frame's fence and fill ta_PaintStats with the
  ** completed frame's counters. 0 is the asynchronous default: submit returns
  ** after encoding; call ta_metal_flush() then ta_metal_last_stats() for the
  ** completed diagnostics. */
  uint32_t synchronous_submit;
} ta_MetalConfig;

/* Explicit raster-path selection for ta_MetalConfig.use_compute_paint. */
#define TA_METAL_COMPUTE_PAINT_OFF 2u

/* `ns_view` is an NSView*. The backend installs a CAMetalLayer on it.
** A NULL config uses the default capacities. If the context uses an explicit
** budget, pass matching capacities here. */
ta_MetalBackend *ta_metal_create(void *ns_view,
  int width, int height, const ta_MetalConfig *config);
void ta_metal_destroy(ta_MetalBackend *metal);
ta_Backend *ta_metal_backend(ta_MetalBackend *metal);
int ta_metal_resize(ta_MetalBackend *metal, int width, int height);
int ta_metal_present(ta_MetalBackend *metal);

/* Wait for all submitted Metal frames to finish and collect their statistics.
** Returns 0 if a command buffer reported a device error. */
int ta_metal_flush(ta_MetalBackend *metal);
/* Copy the most recently completed frame's statistics. Returns 0 when no
** frame has completed yet. */
int ta_metal_last_stats(ta_MetalBackend *metal, ta_PaintStats *stats);

/* Copy the retained target into caller memory as BGRA8 rows. This is a
** readback operation for tests, diagnostics and power benchmarks; it must not
** be called in the steady-state frame path. Returns 0 on failure. */
int ta_metal_read_pixels(ta_MetalBackend *metal, void *pixels, int stride);

#ifdef __cplusplus
}
#endif

#endif
