/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_glyph_cache.h"
#include "taushi_atlas.h"

#include <string.h>

#define TA_GLYPH_MIN_ENTRIES 8u
#define TA_GLYPH_PAD 1

typedef struct {
  uint64_t key;
  /* 0 empty, 1 live, 2 tombstone (invalidated by eviction). */
  uint32_t used;
  uint32_t last_used;
  uint32_t touched_frame;
  ta_GlyphQuad quad;
} TaGlyphEntry;

typedef struct {
  unsigned char *pixels;
  uint32_t format;
  uint32_t x;
  uint32_t y;
  uint32_t shelf;
  ta_SkylineAtlas skyline;
  uint32_t revision;
  uint32_t generation;
  uint32_t last_used;
  uint32_t touched_frame;
  int dirty;
  int32_t dirty_x;
  int32_t dirty_y;
  int32_t dirty_w;
  int32_t dirty_h;
} TaGlyphPage;

struct ta_GlyphCache {
  ta_MemoryArena *arena;
  ta_TextEngine *engine;
  ta_GlyphCacheConfig config;
  TaGlyphEntry *entries;
  uint32_t entry_capacity;
  uint32_t entry_count;
  uint32_t entry_mask;
  TaGlyphPage *pages;
  unsigned char *page_pixels;
  unsigned char *color_page_pixels;
  unsigned char *scratch;
  uint32_t pages_used;
  int packer;
  int last_error;
  uint32_t raster_flags;
  uint32_t frame;
  uint32_t clock;
  ta_GlyphCacheStats stats;
};

static size_t align_size(size_t n) {
  return (n + (TA_ARENA_DEFAULT_ALIGN - 1)) &
    ~(size_t) (TA_ARENA_DEFAULT_ALIGN - 1);
}

static uint32_t next_pow2(uint32_t v) {
  uint32_t n = TA_GLYPH_MIN_ENTRIES;
  while (n < v && n <= 0x40000000u) { n <<= 1; }
  return n;
}

static ta_GlyphCacheConfig normalize_config(const ta_GlyphCacheConfig *in) {
  ta_GlyphCacheConfig c;
  if (in) {
    c = *in;
  } else {
    memset(&c, 0, sizeof(c));
    c.glyph_capacity = TA_GLYPH_CACHE_DEFAULT_GLYPHS;
    c.page_capacity = TA_GLYPH_CACHE_DEFAULT_PAGES;
    c.page_width = TA_GLYPH_CACHE_DEFAULT_PAGE_SIZE;
    c.page_height = TA_GLYPH_CACHE_DEFAULT_PAGE_SIZE;
    c.scratch_pixels = TA_GLYPH_CACHE_DEFAULT_SCRATCH;
  }
  if (c.color_page_capacity == 0) { c.color_page_capacity = 1; }
  return c;
}

static int config_valid(const ta_GlyphCacheConfig *c) {
  return c->glyph_capacity > 0 && c->page_capacity > 0 &&
    c->color_page_capacity > 0 &&
    c->page_width > 2 && c->page_height > 2 &&
    c->scratch_pixels > 0;
}

static uint32_t float_bits(float f) {
  uint32_t u;
  memcpy(&u, &f, sizeof(u));
  return u;
}

static uint64_t hash_bytes(uint64_t h, const void *data, size_t size) {
  const unsigned char *p = (const unsigned char*) data;
  size_t i;
  for (i = 0; i < size; i++) {
    h ^= p[i];
    h *= 1099511628211ull;
  }
  return h;
}

static uint64_t glyph_key(ta_FontFaceId face, uint32_t glyph,
  float size, float scale, uint32_t phase_x, uint32_t phase_y,
  uint32_t raster_flags)
{
  uint64_t h = 1469598103934665603ull;
  uint32_t u;
  u = face; h = hash_bytes(h, &u, sizeof(u));
  u = glyph; h = hash_bytes(h, &u, sizeof(u));
  u = float_bits(size); h = hash_bytes(h, &u, sizeof(u));
  u = float_bits(scale); h = hash_bytes(h, &u, sizeof(u));
  u = phase_x | (phase_y << 8) | (raster_flags << 16);
  h = hash_bytes(h, &u, sizeof(u));
  return h;
}

size_t ta_glyph_cache_memory_required(const ta_GlyphCacheConfig *config) {
  ta_GlyphCacheConfig c = normalize_config(config);
  size_t n = 0;
  size_t pixels;
  if (!config_valid(&c)) { return 0; }
  pixels = (size_t) c.page_width * c.page_height;
  n += align_size(sizeof(ta_GlyphCache));
  n += align_size(sizeof(TaGlyphEntry) * (size_t) next_pow2(c.glyph_capacity));
  n += align_size(sizeof(TaGlyphPage) *
    (size_t) (c.page_capacity + c.color_page_capacity));
  n += align_size(pixels * (size_t) c.page_capacity);
  n += align_size(pixels * 4u * (size_t) c.color_page_capacity);
  /* Scratch is sized in pixels and holds up to four bytes per pixel so an
  ** RGBA8 color glyph fits. A8 rasterization still uses scratch_pixels as its
  ** byte budget to keep the documented single-glyph limit. */
  n += align_size((size_t) c.scratch_pixels * 4u);
  return n;
}

ta_GlyphCache *ta_glyph_cache_create(ta_MemoryArena *arena,
  ta_TextEngine *engine, const ta_GlyphCacheConfig *config)
{
  ta_GlyphCacheConfig c = normalize_config(config);
  ta_GlyphCache *cache;
  size_t before;
  size_t pixels;
  uint32_t entries;

  if (!arena || !engine || !config_valid(&c)) { return NULL; }
  before = ta_arena_pos(arena);
  entries = next_pow2(c.glyph_capacity);
  cache = ta_push_struct(arena, ta_GlyphCache);
  if (!cache) { ta_arena_set_pos(arena, before); return NULL; }
  cache->arena = arena;
  cache->engine = engine;
  cache->config = c;
  cache->entry_capacity = entries;
  cache->entry_mask = entries - 1;
  cache->last_error = TA_TEXT_OK;
  cache->entries = ta_push_array(arena, TaGlyphEntry, entries);
  cache->pages = ta_push_array(arena, TaGlyphPage,
    c.page_capacity + c.color_page_capacity);
  pixels = (size_t) c.page_width * c.page_height;
  cache->page_pixels = ta_push_bytes(arena, pixels * (size_t) c.page_capacity);
  cache->color_page_pixels = ta_push_bytes(arena,
    pixels * 4u * (size_t) c.color_page_capacity);
  cache->scratch = ta_push_bytes(arena, (size_t) c.scratch_pixels * 4u);
  if (!cache->entries || !cache->pages || !cache->page_pixels ||
      !cache->color_page_pixels || !cache->scratch) {
    ta_arena_set_pos(arena, before);
    return NULL;
  }
  return cache;
}

int ta_glyph_cache_set_packer(ta_GlyphCache *cache, int packer) {
  if (!cache || cache->pages_used > 0 ||
      (packer != TA_GLYPH_PACK_SHELF && packer != TA_GLYPH_PACK_SKYLINE)) {
    return 0;
  }
  cache->packer = packer;
  return 1;
}

void ta_glyph_cache_set_raster_flags(ta_GlyphCache *cache,
  uint32_t raster_flags)
{
  if (cache && cache->entry_count == 0) {
    cache->raster_flags = raster_flags;
  }
}

void ta_glyph_cache_begin_frame(ta_GlyphCache *cache) {
  if (!cache) { return; }
  cache->frame++;
  if (cache->frame == 0) { cache->frame = 1; }
}

int ta_glyph_cache_last_error(const ta_GlyphCache *cache) {
  return cache ? cache->last_error : TA_TEXT_ERROR_INVALID;
}

const ta_GlyphCacheStats *ta_glyph_cache_stats(const ta_GlyphCache *cache) {
  return cache ? &cache->stats : NULL;
}

uint32_t ta_glyph_cache_page_count(const ta_GlyphCache *cache) {
  return cache ? cache->pages_used : 0;
}

uint32_t ta_glyph_cache_page_revision(const ta_GlyphCache *cache,
  uint32_t page)
{
  if (!cache || page >= cache->pages_used) { return 0; }
  return cache->pages[page].revision;
}

int ta_glyph_cache_page_info(const ta_GlyphCache *cache, uint32_t page,
  ta_GlyphPageInfo *out)
{
  TaGlyphPage *p;
  if (!cache || !out || page >= cache->pages_used) { return 0; }
  p = &cache->pages[page];
  out->width = cache->config.page_width;
  out->height = cache->config.page_height;
  out->format = p->format;
  out->pitch = cache->config.page_width *
    (p->format == TA_GLYPH_FORMAT_RGBA8 ? 4u : 1u);
  out->pixels = p->pixels;
  out->revision = p->revision;
  out->dirty = p->dirty;
  out->dirty_x = p->dirty_x;
  out->dirty_y = p->dirty_y;
  out->dirty_w = p->dirty_w;
  out->dirty_h = p->dirty_h;
  return 1;
}

void ta_glyph_cache_page_clean(ta_GlyphCache *cache, uint32_t page) {
  if (!cache || page >= cache->pages_used) { return; }
  cache->pages[page].dirty = 0;
  cache->pages[page].dirty_x = 0;
  cache->pages[page].dirty_y = 0;
  cache->pages[page].dirty_w = 0;
  cache->pages[page].dirty_h = 0;
}

static uint32_t tick(ta_GlyphCache *cache) {
  cache->clock++;
  if (cache->clock == 0) { cache->clock = 1; }
  return cache->clock;
}

static TaGlyphEntry *find_entry(ta_GlyphCache *cache, uint64_t key,
  uint32_t *out_slot)
{
  uint32_t slot = (uint32_t) (key & cache->entry_mask);
  uint32_t first_tombstone = 0xffffffffu;
  uint32_t i;
  for (i = 0; i < cache->entry_capacity; i++) {
    TaGlyphEntry *entry = &cache->entries[slot];
    if (entry->used == 0) {
      *out_slot = first_tombstone != 0xffffffffu ? first_tombstone : slot;
      return NULL;
    }
    if (entry->used == 1 && entry->key == key) {
      *out_slot = slot;
      return entry;
    }
    if (entry->used == 2 && first_tombstone == 0xffffffffu) {
      first_tombstone = slot;
    }
    slot = (slot + 1) & cache->entry_mask;
  }
  *out_slot = first_tombstone;
  return NULL;
}

/* Drop the least-recently-used live entry that was not used this frame. */
static int evict_entry(ta_GlyphCache *cache) {
  uint32_t index;
  uint32_t oldest_index = 0xffffffffu;
  uint32_t oldest_used = 0xffffffffu;
  for (index = 0; index < cache->entry_capacity; index++) {
    TaGlyphEntry *entry = &cache->entries[index];
    if (entry->used != 1) { continue; }
    if (cache->frame > 0 && entry->touched_frame == cache->frame) {
      continue;
    }
    if (entry->last_used < oldest_used) {
      oldest_used = entry->last_used;
      oldest_index = index;
    }
  }
  if (oldest_index == 0xffffffffu) { return 0; }
  cache->entries[oldest_index].used = 2;
  cache->entry_count--;
  cache->stats.evictions++;
  return 1;
}

static void mark_dirty(TaGlyphPage *page, int32_t x, int32_t y,
  int32_t w, int32_t h)
{
  int32_t x1, y1;
  if (w <= 0 || h <= 0) { return; }
  if (!page->dirty) {
    page->dirty = 1;
    page->dirty_x = x;
    page->dirty_y = y;
    page->dirty_w = w;
    page->dirty_h = h;
    return;
  }
  x1 = page->dirty_x + page->dirty_w;
  y1 = page->dirty_y + page->dirty_h;
  if (x < page->dirty_x) { page->dirty_x = x; }
  if (y < page->dirty_y) { page->dirty_y = y; }
  if (x + w > x1) { x1 = x + w; }
  if (y + h > y1) { y1 = y + h; }
  page->dirty_w = x1 - page->dirty_x;
  page->dirty_h = y1 - page->dirty_y;
}

static void reset_page_space(ta_GlyphCache *cache, TaGlyphPage *page) {
  page->x = TA_GLYPH_PAD;
  page->y = TA_GLYPH_PAD;
  page->shelf = 0;
  if (cache->packer == TA_GLYPH_PACK_SKYLINE) {
    ta_skyline_atlas_init(&page->skyline, cache->config.page_width,
      cache->config.page_height);
  }
}

static int pack_into_page(ta_GlyphCache *cache, uint32_t page_index,
  uint32_t w, uint32_t h, uint32_t *out_x, uint32_t *out_y)
{
  TaGlyphPage *page = &cache->pages[page_index];
  if (cache->packer == TA_GLYPH_PACK_SKYLINE) {
    return ta_skyline_atlas_pack(&page->skyline, w, h, TA_GLYPH_PAD,
      out_x, out_y);
  }
  if (page->x + w + TA_GLYPH_PAD > cache->config.page_width) {
    page->x = TA_GLYPH_PAD;
    page->y += page->shelf + TA_GLYPH_PAD;
    page->shelf = 0;
  }
  if (page->y + h + TA_GLYPH_PAD > cache->config.page_height) {
    return 0;
  }
  *out_x = page->x;
  *out_y = page->y;
  page->x += w + TA_GLYPH_PAD;
  if (h > page->shelf) { page->shelf = h; }
  return 1;
}

static int evict_page(ta_GlyphCache *cache, uint32_t format,
  uint32_t *out_page)
{
  uint32_t index;
  uint32_t chosen = 0xffffffffu;
  uint32_t oldest_used = 0xffffffffu;
  TaGlyphPage *page;
  size_t pixels;
  for (index = 0; index < cache->pages_used; index++) {
    TaGlyphPage *candidate = &cache->pages[index];
    if (candidate->format != format) { continue; }
    if (cache->frame > 0 && candidate->touched_frame == cache->frame) {
      continue;
    }
    if (candidate->last_used < oldest_used) {
      oldest_used = candidate->last_used;
      chosen = index;
    }
  }
  if (chosen == 0xffffffffu) { return 0; }
  page = &cache->pages[chosen];
  for (index = 0; index < cache->entry_capacity; index++) {
    TaGlyphEntry *entry = &cache->entries[index];
    if (entry->used == 1 && entry->quad.page == chosen) {
      entry->used = 2;
      cache->entry_count--;
    }
  }
  pixels = (size_t) cache->config.page_width * cache->config.page_height;
  if (format == TA_GLYPH_FORMAT_RGBA8) { pixels *= 4u; }
  memset(page->pixels, 0, pixels);
  reset_page_space(cache, page);
  page->revision++;
  if (page->revision == 0) { page->revision = 1; }
  page->generation++;
  page->last_used = tick(cache);
  page->touched_frame = cache->frame;
  page->dirty = 1;
  page->dirty_x = 0;
  page->dirty_y = 0;
  page->dirty_w = (int32_t) cache->config.page_width;
  page->dirty_h = (int32_t) cache->config.page_height;
  cache->stats.evictions++;
  *out_page = chosen;
  return 1;
}

static int pack_glyph(ta_GlyphCache *cache, uint32_t w, uint32_t h,
  uint32_t format, uint32_t *out_page, uint32_t *out_x, uint32_t *out_y)
{
  uint32_t i;
  uint32_t same_format = 0;
  size_t pixels = (size_t) cache->config.page_width *
    cache->config.page_height;
  if (w + TA_GLYPH_PAD * 2 > cache->config.page_width ||
      h + TA_GLYPH_PAD * 2 > cache->config.page_height) {
    return 0;
  }
  for (i = 0; i < cache->pages_used; i++) {
    TaGlyphPage *page = &cache->pages[i];
    if (page->format != format) { continue; }
    same_format++;
    if (pack_into_page(cache, i, w, h, out_x, out_y)) {
      page->last_used = tick(cache);
      page->touched_frame = cache->frame;
      *out_page = i;
      return 1;
    }
  }
  if ((format == TA_GLYPH_FORMAT_RGBA8 &&
       same_format < cache->config.color_page_capacity) ||
      (format != TA_GLYPH_FORMAT_RGBA8 &&
       same_format < cache->config.page_capacity)) {
    TaGlyphPage *page = &cache->pages[cache->pages_used];
    memset(page, 0, sizeof(*page));
    page->format = format;
    if (format == TA_GLYPH_FORMAT_RGBA8) {
      page->pixels = cache->color_page_pixels + (size_t) same_format *
        pixels * 4u;
    } else {
      page->pixels = cache->page_pixels + (size_t) same_format * pixels;
    }
    page->revision = 1;
    reset_page_space(cache, page);
    if (!pack_into_page(cache, cache->pages_used, w, h, out_x, out_y)) {
      return 0;
    }
    page->last_used = tick(cache);
    page->touched_frame = cache->frame;
    *out_page = cache->pages_used;
    cache->pages_used++;
    return 1;
  }
  /* Full for this format: recycle the coldest page not written this frame. */
  {
    uint32_t page_index = 0;
    if (evict_page(cache, format, &page_index)) {
      if (pack_into_page(cache, page_index, w, h, out_x, out_y)) {
        *out_page = page_index;
        return 1;
      }
    }
  }
  return 0;
}

static int rasterize(ta_GlyphCache *cache, ta_FontFaceId face,
  uint32_t glyph, float size, float scale, uint32_t phase_x,
  uint32_t phase_y, ta_GlyphBitmap *out)
{
  ta_GlyphRasterDesc desc;
  int res;
  memset(&desc, 0, sizeof(desc));
  desc.glyph = glyph;
  desc.size = size;
  desc.scale = scale;
  desc.flags = cache->raster_flags;
  desc.phase_x = (float) phase_x / 4.0f;
  desc.phase_y = (float) phase_y / 4.0f;
  memset(out, 0, sizeof(*out));
  out->pixels = cache->scratch;
  out->pixel_capacity = cache->config.scratch_pixels;
  res = ta_text_engine_rasterize_glyph(cache->engine, face, &desc, out);
  if (res == TA_TEXT_ERROR_OVERFLOW) {
    size_t scratch_bytes = (size_t) cache->config.scratch_pixels * 4u;
    size_t required = (size_t) out->width * out->height *
      (out->format == TA_GLYPH_FORMAT_RGBA8 ? 4u : 1u);
    if (required > 0 && required <= scratch_bytes &&
        (out->format == TA_GLYPH_FORMAT_RGBA8 ||
         required <= cache->config.scratch_pixels)) {
      uint32_t need_format = out->format;
      memset(out, 0, sizeof(*out));
      out->pixels = cache->scratch;
      out->pixel_capacity = need_format == TA_GLYPH_FORMAT_RGBA8
        ? (uint32_t) scratch_bytes : cache->config.scratch_pixels;
      res = ta_text_engine_rasterize_glyph(cache->engine, face, &desc, out);
    }
  }
  if (res != TA_TEXT_OK) { return res; }
  if (out->format != TA_GLYPH_FORMAT_A8 &&
      out->format != TA_GLYPH_FORMAT_RGBA8) {
    return TA_TEXT_ERROR_BACKEND;
  }
  if (out->width == 0 || out->height == 0) {
    out->pitch = 0;
    return TA_TEXT_OK;
  }
  if (out->format == TA_GLYPH_FORMAT_RGBA8) {
    size_t scratch_bytes = (size_t) cache->config.scratch_pixels * 4u;
    if (!out->pixels || (size_t) out->pitch < (size_t) out->width * 4u ||
        (size_t) out->pitch * out->height > scratch_bytes) {
      return TA_TEXT_ERROR_BACKEND;
    }
  } else if (!out->pixels || out->pitch < out->width ||
      (size_t) out->pitch * out->height > cache->config.scratch_pixels) {
    return TA_TEXT_ERROR_BACKEND;
  }
  return TA_TEXT_OK;
}

int ta_glyph_cache_get_subpixel(ta_GlyphCache *cache, ta_FontFaceId face,
  uint32_t glyph, float size, float scale, int phase_x, int phase_y,
  ta_GlyphQuad *out)
{
  uint64_t key;
  uint32_t slot;
  uint32_t qx;
  uint32_t qy;
  TaGlyphEntry *entry;
  ta_GlyphBitmap bitmap;
  uint32_t page_index, x, y;
  TaGlyphPage *page;
  int res;
  uint32_t row;

  if (!cache || !out || face == 0 || size <= 0.0f || scale <= 0.0f) {
    if (cache) { cache->last_error = TA_TEXT_ERROR_INVALID; }
    return TA_TEXT_ERROR_INVALID;
  }
  cache->last_error = TA_TEXT_OK;
  qx = (uint32_t) (((phase_x % 4) + 4) % 4);
  qy = (uint32_t) (((phase_y % 4) + 4) % 4);
  key = glyph_key(face, glyph, size, scale, qx, qy, cache->raster_flags);
  entry = find_entry(cache, key, &slot);
  if (entry) {
    entry->last_used = tick(cache);
    entry->touched_frame = cache->frame;
    if (entry->quad.page != TA_GLYPH_PAGE_NONE &&
        entry->quad.page < cache->pages_used) {
      cache->pages[entry->quad.page].last_used = entry->last_used;
      cache->pages[entry->quad.page].touched_frame = cache->frame;
    }
    *out = entry->quad;
    cache->stats.hits++;
    return TA_TEXT_OK;
  }
  if (slot == 0xffffffffu || cache->entry_count >= cache->entry_capacity) {
    if (!evict_entry(cache)) {
      cache->last_error = TA_TEXT_ERROR_CAPACITY;
      cache->stats.failures++;
      return TA_TEXT_ERROR_CAPACITY;
    }
    entry = find_entry(cache, key, &slot);
    if (entry) {
      entry->last_used = tick(cache);
      entry->touched_frame = cache->frame;
      if (entry->quad.page != TA_GLYPH_PAGE_NONE &&
          entry->quad.page < cache->pages_used) {
        cache->pages[entry->quad.page].last_used = entry->last_used;
        cache->pages[entry->quad.page].touched_frame = cache->frame;
      }
      *out = entry->quad;
      cache->stats.hits++;
      return TA_TEXT_OK;
    }
    if (slot == 0xffffffffu) {
      cache->last_error = TA_TEXT_ERROR_CAPACITY;
      cache->stats.failures++;
      return TA_TEXT_ERROR_CAPACITY;
    }
  }
  cache->stats.misses++;
  res = rasterize(cache, face, glyph, size, scale, qx, qy, &bitmap);
  if (res != TA_TEXT_OK) {
    cache->last_error = res;
    cache->stats.failures++;
    return res;
  }

  memset(out, 0, sizeof(*out));
  out->page = TA_GLYPH_PAGE_NONE;
  out->bearing_x = bitmap.bearing_x;
  out->bearing_y = bitmap.bearing_y;
  out->advance = bitmap.advance;
  out->width = bitmap.width;
  out->height = bitmap.height;
  out->format = bitmap.format;
  if (bitmap.width > 0 && bitmap.height > 0) {
    uint32_t bytes_per_pixel =
      bitmap.format == TA_GLYPH_FORMAT_RGBA8 ? 4u : 1u;
    if (!pack_glyph(cache, bitmap.width, bitmap.height, bitmap.format,
        &page_index, &x, &y)) {
      cache->last_error = TA_TEXT_ERROR_CAPACITY;
      cache->stats.failures++;
      return TA_TEXT_ERROR_CAPACITY;
    }
    page = &cache->pages[page_index];
    for (row = 0; row < bitmap.height; row++) {
      unsigned char *destination = page->pixels +
        ((size_t) (y + row) * cache->config.page_width + x) * bytes_per_pixel;
      memcpy(destination, bitmap.pixels + (size_t) row * bitmap.pitch,
        (size_t) bitmap.width * bytes_per_pixel);
    }
    mark_dirty(page, (int32_t) x, (int32_t) y,
      (int32_t) bitmap.width, (int32_t) bitmap.height);
    page->revision++;
    if (page->revision == 0) { page->revision = 1; }
    out->page = page_index;
    out->u0 = (float) x / (float) cache->config.page_width;
    out->v0 = (float) y / (float) cache->config.page_height;
    out->u1 = (float) (x + bitmap.width) / (float) cache->config.page_width;
    out->v1 = (float) (y + bitmap.height) / (float) cache->config.page_height;
  }

  entry = &cache->entries[slot];
  if (entry->used != 1) { cache->entry_count++; }
  entry->used = 1;
  entry->key = key;
  entry->last_used = tick(cache);
  entry->touched_frame = cache->frame;
  entry->quad = *out;
  if (cache->stats.page_count < cache->pages_used) {
    cache->stats.page_count = cache->pages_used;
  }
  cache->stats.entry_count = cache->entry_count;
  return TA_TEXT_OK;
}

int ta_glyph_cache_get(ta_GlyphCache *cache, ta_FontFaceId face,
  uint32_t glyph, float size, float scale, ta_GlyphQuad *out)
{
  return ta_glyph_cache_get_subpixel(cache, face, glyph, size, scale,
    0, 0, out);
}
