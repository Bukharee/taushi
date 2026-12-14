/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_EFFECTS_ATLAS_H
#define TAUSHI_EFFECTS_ATLAS_H

#include <stdint.h>
#include "taushi_memory.h"

/*
** Fixed-budget atlas orchestration for generated editor content: waveform
** strips, scopes and thumbnails. The effects pass writes RGBA8 pixels into a
** region, marks the dirty rectangle and uploads only that rectangle. The UI
** then draws the region as an ordinary textured command.
**
** Regions are keyed by a caller-owned 64-bit key (usually an effect id plus
** its source revision). There is no eviction: size the atlas for the working
** set, like the glyph cache. A full atlas fails explicitly instead of
** overwriting pixels the painter may still sample.
*/

#define TA_EFFECTS_ATLAS_MAX_PAGES 16
#define TA_EFFECTS_ATLAS_MAX_REGIONS 512
#define TA_EFFECTS_ATLAS_RGBA8 4u
#define TA_EFFECTS_ATLAS_DEFAULT_PAGES 4
#define TA_EFFECTS_ATLAS_DEFAULT_PAGE_SIZE 1024
#define TA_EFFECTS_ATLAS_DEFAULT_REGIONS 128
#define TA_EFFECTS_ATLAS_DEFAULT_PADDING 1

enum {
  TA_EFFECTS_OK = 0,
  TA_EFFECTS_ERROR_INVALID = -1,
  TA_EFFECTS_ERROR_CAPACITY = -2
};

enum {
  TA_EFFECT_WAVEFORM = 1,
  TA_EFFECT_SCOPE,
  TA_EFFECT_THUMBNAIL
};

typedef struct {
  uint32_t page_capacity;
  uint32_t page_width;
  uint32_t page_height;
  uint32_t region_capacity;
  uint32_t padding;
} ta_EffectsAtlasConfig;

typedef struct {
  uint64_t key;
  uint32_t page;
  uint32_t x;
  uint32_t y;
  uint32_t width;
  uint32_t height;
  uint32_t revision;
  int kind;
} ta_EffectsAtlasRegion;

typedef struct {
  uint32_t width;
  uint32_t height;
  uint32_t pitch;
  const unsigned char *pixels;
  uint32_t revision;
  int dirty;
  int32_t dirty_x;
  int32_t dirty_y;
  int32_t dirty_w;
  int32_t dirty_h;
} ta_EffectsAtlasPageInfo;

typedef struct {
  uint32_t hits;
  uint32_t misses;
  uint32_t failures;
  uint32_t page_count;
  uint32_t region_count;
} ta_EffectsAtlasStats;

typedef struct ta_EffectsAtlas ta_EffectsAtlas;

size_t ta_effects_atlas_memory_required(
  const ta_EffectsAtlasConfig *config);
ta_EffectsAtlas *ta_effects_atlas_create(ta_MemoryArena *arena,
  const ta_EffectsAtlasConfig *config);

/* Return the region for `key`, allocating it if necessary. The region size is
** fixed after the first acquire; a larger request fails explicitly. The
** returned revision is the page revision to use in the draw command. */
int ta_effects_atlas_acquire(ta_EffectsAtlas *atlas, uint64_t key, int kind,
  uint32_t width, uint32_t height, ta_EffectsAtlasRegion *out);
int ta_effects_atlas_find(const ta_EffectsAtlas *atlas, uint64_t key,
  ta_EffectsAtlasRegion *out);

/* RGBA8 destination for the effect pass. The caller writes `width * 4` bytes
** per row and then calls mark_dirty. */
unsigned char *ta_effects_atlas_pixels(ta_EffectsAtlas *atlas,
  const ta_EffectsAtlasRegion *region);
int ta_effects_atlas_mark_dirty(ta_EffectsAtlas *atlas, uint64_t key,
  int32_t x, int32_t y, int32_t width, int32_t height);

uint32_t ta_effects_atlas_page_count(const ta_EffectsAtlas *atlas);
int ta_effects_atlas_page_info(const ta_EffectsAtlas *atlas, uint32_t page,
  ta_EffectsAtlasPageInfo *out);
void ta_effects_atlas_page_clean(ta_EffectsAtlas *atlas, uint32_t page);
const ta_EffectsAtlasStats *ta_effects_atlas_stats(
  const ta_EffectsAtlas *atlas);
int ta_effects_atlas_last_error(const ta_EffectsAtlas *atlas);

#endif
