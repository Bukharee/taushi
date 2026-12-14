/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_ATLAS_H
#define TAUSHI_ATLAS_H

#include <stdint.h>

/*
** Fixed-budget skyline rectangle packer.
**
** A skyline is the list of horizontal spans along the top edge of the packed
** area. New rectangles are placed at the lowest span that can hold them, which
** keeps narrow and tall glyphs/effect tiles from wasting a whole shelf. The
** node array is caller-owned inside the atlas struct, so packing never
** allocates and never moves existing pixels.
*/

#define TA_SKYLINE_MAX_NODES 256

typedef struct {
  uint32_t x;
  uint32_t y;
  uint32_t width;
} ta_SkylineNode;

typedef struct {
  uint32_t width;
  uint32_t height;
  int node_count;
  ta_SkylineNode nodes[TA_SKYLINE_MAX_NODES];
} ta_SkylineAtlas;

void ta_skyline_atlas_init(ta_SkylineAtlas *atlas, uint32_t width,
  uint32_t height);
void ta_skyline_atlas_reset(ta_SkylineAtlas *atlas);

/* Pack a `width` x `height` rectangle with `padding` pixels on every side.
** Writes the unpadded top-left position. Returns 0 when the page is full or
** the skyline needs more nodes than TA_SKYLINE_MAX_NODES. */
int ta_skyline_atlas_pack(ta_SkylineAtlas *atlas, uint32_t width,
  uint32_t height, uint32_t padding, uint32_t *x, uint32_t *y);

#endif
