/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_GLYPH_CACHE_H
#define TAUSHI_GLYPH_CACHE_H

#include "taushi_text.h"
#include "taushi_text_backend.h"

/*
** Fixed-budget CPU glyph atlas.
**
** This is a resource cache, not a frame allocator. Glyphs are rasterized when
** a layout is prepared or when new text first needs them. The painter uploads
** dirty page rectangles to its backend textures; the frame path only reads
** UVs and revisions.
**
** Pages are A8 coverage for outline glyphs and RGBA8 for color glyphs
** (BGRA/COLR/bitmap glyphs from the backend). Color glyphs live in a separate
** fixed color-page budget and are never converted to alpha.
**
** Pages and entries are recycled LRU when the fixed budget is exhausted;
** pages written in the current frame are protected.
*/

#define TA_GLYPH_PAGE_NONE 0xffffffffu

typedef struct ta_GlyphCache ta_GlyphCache;

typedef struct {
  uint32_t glyph_capacity;   /* rounded up to a power of two internally */
  uint32_t page_capacity;
  uint32_t page_width;
  uint32_t page_height;
  uint32_t scratch_pixels;   /* largest single rasterized glyph, in pixels */
  /* Number of RGBA8 color pages. 0 selects the default of one page. */
  uint32_t color_page_capacity;
} ta_GlyphCacheConfig;

#define TA_GLYPH_CACHE_DEFAULT_GLYPHS       2048
#define TA_GLYPH_CACHE_DEFAULT_PAGES        4
#define TA_GLYPH_CACHE_DEFAULT_PAGE_SIZE    1024
#define TA_GLYPH_CACHE_DEFAULT_SCRATCH      (256u * 256u)

enum {
  TA_GLYPH_PACK_SHELF = 0,
  TA_GLYPH_PACK_SKYLINE = 1
};

typedef struct {
  uint32_t page;             /* TA_GLYPH_PAGE_NONE for empty glyphs */
  float u0, v0, u1, v1;
  int32_t bearing_x;
  int32_t bearing_y;
  float advance;             /* device pixels */
  uint32_t width;
  uint32_t height;
  uint32_t format;           /* TA_GLYPH_FORMAT_A8 or RGBA8 */
} ta_GlyphQuad;

typedef struct {
  uint32_t width;
  uint32_t height;
  uint32_t pitch;            /* page_width * bytes per pixel */
  uint32_t format;           /* TA_GLYPH_FORMAT_A8 or RGBA8 */
  const unsigned char *pixels;
  uint32_t revision;
  int dirty;
  int32_t dirty_x;
  int32_t dirty_y;
  int32_t dirty_w;
  int32_t dirty_h;
} ta_GlyphPageInfo;

typedef struct {
  uint32_t hits;
  uint32_t misses;
  uint32_t page_count;
  uint32_t entry_count;
  uint32_t failures;
  uint32_t evictions;
} ta_GlyphCacheStats;

size_t ta_glyph_cache_memory_required(const ta_GlyphCacheConfig *config);
ta_GlyphCache *ta_glyph_cache_create(ta_MemoryArena *arena,
  ta_TextEngine *engine, const ta_GlyphCacheConfig *config);

/* Select the page packer before the first glyph is added. The skyline packer
** fills mixed glyph heights more densely than the default shelf packer.
** Returns 0 when the cache has already started packing. */
int ta_glyph_cache_set_packer(ta_GlyphCache *cache, int packer);

/*
** Fetch or rasterize one glyph. `size` is logical points and `scale` is the
** device pixels per point. The returned UVs are normalized page coordinates.
** The caller must batch by page and use the page's current revision.
*/
int ta_glyph_cache_get(ta_GlyphCache *cache, ta_FontFaceId face,
  uint32_t glyph, float size, float scale, ta_GlyphQuad *out);
/*
** Subpixel-positioned fetch. phase_x and phase_y are quarter-pixel steps in
** [0, 3]; each phase gets its own mask and cache entry so quads stay at
** integer device-pixel origins without shimmering as text moves.
*/
int ta_glyph_cache_get_subpixel(ta_GlyphCache *cache, ta_FontFaceId face,
  uint32_t glyph, float size, float scale, int phase_x, int phase_y,
  ta_GlyphQuad *out);

/* Select hinting / raster flags before the first glyph is cached. The flags
** are part of the cache key. */
void ta_glyph_cache_set_raster_flags(ta_GlyphCache *cache, uint32_t flags);
/* Advance the cache frame. Pages written in the current frame are protected
** from eviction; older pages are recycled least-recently-used when the atlas
** fills. Call from the UI frame boundary. */
void ta_glyph_cache_begin_frame(ta_GlyphCache *cache);

int ta_glyph_cache_last_error(const ta_GlyphCache *cache);
const ta_GlyphCacheStats *ta_glyph_cache_stats(const ta_GlyphCache *cache);

uint32_t ta_glyph_cache_page_count(const ta_GlyphCache *cache);
uint32_t ta_glyph_cache_page_revision(const ta_GlyphCache *cache,
  uint32_t page);
int ta_glyph_cache_page_info(const ta_GlyphCache *cache, uint32_t page,
  ta_GlyphPageInfo *out);
/* Call after the painter has uploaded the dirty rectangle. */
void ta_glyph_cache_page_clean(ta_GlyphCache *cache, uint32_t page);

#endif
