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
** Pages and entries are recycled deterministically in least-recently-used
** order when the fixed budget is exhausted. Pages and entries referenced in
** the current frame are pinned and cannot be evicted. Callers that keep glyph
** or page references across frames can pin a page explicitly and validate
** page generations before sampling or uploading.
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
  /* Generation of the page slot when this quad was produced. Zero for empty
  ** glyphs. The quad becomes stale when the page slot is recycled. */
  uint32_t page_generation;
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
  /* Page slot generation. It changes every time the slot is recycled. */
  uint32_t generation;
} ta_GlyphPageInfo;

typedef struct {
  uint32_t hits;
  uint32_t misses;
  uint32_t page_count;
  uint32_t entry_count;
  uint32_t failures;
  /* Total eviction operations (entry evictions plus page evictions). */
  uint32_t evictions;
  /* Breakdown of eviction activity. */
  uint32_t page_evictions;
  uint32_t entry_evictions;
  /* Live entries dropped because their page slot was recycled. */
  uint32_t entries_invalidated;
  /* Logical page slot allocations and frees. New pages grow the active page
  ** array; recycling an evicted page frees and reallocates the same slot. */
  uint32_t pages_allocated;
  uint32_t pages_freed;
  /* Highest simultaneous active page and entry counts observed. */
  uint32_t page_high_water;
  uint32_t entry_high_water;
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
/* Copy the current counters into `out`. Returns 1 on success, 0 when either
** argument is NULL. */
int ta_glyph_cache_query_stats(const ta_GlyphCache *cache,
  ta_GlyphCacheStats *out);

uint32_t ta_glyph_cache_page_count(const ta_GlyphCache *cache);
uint32_t ta_glyph_cache_page_revision(const ta_GlyphCache *cache,
  uint32_t page);
uint32_t ta_glyph_cache_page_generation(const ta_GlyphCache *cache,
  uint32_t page);
int ta_glyph_cache_page_info(const ta_GlyphCache *cache, uint32_t page,
  ta_GlyphPageInfo *out);
/* Call after the painter has uploaded the dirty rectangle. */
void ta_glyph_cache_page_clean(ta_GlyphCache *cache, uint32_t page);

/* Generation validation. A stale quad or page reference fails validation after
** the page slot has been recycled. Empty quads with TA_GLYPH_PAGE_NONE are
** valid only when their width and height are zero. */
int ta_glyph_cache_validate_quad(const ta_GlyphCache *cache,
  const ta_GlyphQuad *quad);
int ta_glyph_cache_validate_page(const ta_GlyphCache *cache, uint32_t page,
  uint32_t generation);

/* Explicit pinning for references that outlive the current frame, such as
** in-flight glyph records. The generation must match the live page slot.
** Pinned pages are skipped by eviction until every pin is released; unpinning
** with a stale generation or page index is ignored. */
int ta_glyph_cache_pin_page(ta_GlyphCache *cache, uint32_t page,
  uint32_t generation);
void ta_glyph_cache_unpin_page(ta_GlyphCache *cache, uint32_t page,
  uint32_t generation);

#endif
