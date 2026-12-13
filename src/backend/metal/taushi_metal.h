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
  int tile_size;
} ta_MetalConfig;

/* `ns_view` is an NSView*. The backend installs a CAMetalLayer on it.
** A NULL config uses the default capacities. If the context uses an explicit
** budget, pass matching capacities here. */
ta_MetalBackend *ta_metal_create(void *ns_view,
  int width, int height, const ta_MetalConfig *config);
void ta_metal_destroy(ta_MetalBackend *metal);
ta_Backend *ta_metal_backend(ta_MetalBackend *metal);
int ta_metal_resize(ta_MetalBackend *metal, int width, int height);
int ta_metal_present(ta_MetalBackend *metal);

/* Copy the retained target into caller memory as BGRA8 rows. This is a
** readback operation for tests, diagnostics and power benchmarks; it must not
** be called in the steady-state frame path. Returns 0 on failure. */
int ta_metal_read_pixels(ta_MetalBackend *metal, void *pixels, int stride);

#ifdef __cplusplus
}
#endif

#endif
