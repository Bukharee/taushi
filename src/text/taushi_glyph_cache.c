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
#define TA_GLYPH_PAD 1u
#define TA_GLYPH_SLOT_NONE 0xffffffffu

enum {
  TA_GLYPH_ENTRY_EMPTY = 0,
  TA_GLYPH_ENTRY_LIVE = 1,
  TA_GLYPH_ENTRY_TOMBSTONE = 2
};

typedef struct {
  uint64_t key;
  uint64_t last_used;
  uint64_t touched_frame;
  /* TA_GLYPH_ENTRY_EMPTY, LIVE or TOMBSTONE. */
  uint32_t used;
  uint32_t lru_previous;
  uint32_t lru_next;
  uint32_t page_previous;
  uint32_t page_next;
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
  uint64_t last_used;
  uint64_t touched_frame;
  uint32_t pin_count;
  uint32_t entry_head;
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
  uint32_t entry_lru_head;
  uint32_t entry_lru_tail;
  TaGlyphPage *pages;
  unsigned char *page_pixels;
  unsigned char *color_page_pixels;
  unsigned char *scratch;
  uint32_t pages_used;
  int packer;
  int last_error;
  uint32_t raster_flags;
  uint64_t frame;
  uint64_t clock;
  ta_GlyphCacheStats stats;
};

static size_t align_size(size_t size) {
  return (size + (TA_ARENA_DEFAULT_ALIGN - 1)) &
    ~(size_t) (TA_ARENA_DEFAULT_ALIGN - 1);
}

static uint32_t next_power_of_two(uint32_t value) {
  uint32_t next = TA_GLYPH_MIN_ENTRIES;
  while (next < value && next <= 0x40000000u) { next <<= 1; }
  return next;
}

static ta_GlyphCacheConfig normalize_config(
  const ta_GlyphCacheConfig *input)
{
  ta_GlyphCacheConfig config;
  if (input) {
    config = *input;
  } else {
    memset(&config, 0, sizeof(config));
    config.glyph_capacity = TA_GLYPH_CACHE_DEFAULT_GLYPHS;
    config.page_capacity = TA_GLYPH_CACHE_DEFAULT_PAGES;
    config.page_width = TA_GLYPH_CACHE_DEFAULT_PAGE_SIZE;
    config.page_height = TA_GLYPH_CACHE_DEFAULT_PAGE_SIZE;
    config.scratch_pixels = TA_GLYPH_CACHE_DEFAULT_SCRATCH;
  }
  if (config.color_page_capacity == 0) {
    config.color_page_capacity = 1;
  }
  return config;
}

static int config_valid(const ta_GlyphCacheConfig *config) {
  return config->glyph_capacity > 0 && config->page_capacity > 0 &&
    config->color_page_capacity > 0 &&
    config->page_width > 2 && config->page_height > 2 &&
    config->scratch_pixels > 0;
}

static uint32_t float_bits(float value) {
  uint32_t bits;
  memcpy(&bits, &value, sizeof(bits));
  return bits;
}

static uint64_t hash_bytes(uint64_t hash, const void *data, size_t size) {
  const unsigned char *bytes = (const unsigned char*) data;
  size_t index;
  for (index = 0; index < size; index++) {
    hash ^= bytes[index];
    hash *= 1099511628211ull;
  }
  return hash;
}

static uint64_t glyph_key(ta_FontFaceId face, uint32_t glyph,
  float size, float scale, uint32_t phase_x, uint32_t phase_y,
  uint32_t raster_flags)
{
  uint64_t hash = 1469598103934665603ull;
  uint32_t value;
  value = face;
  hash = hash_bytes(hash, &value, sizeof(value));
  value = glyph;
  hash = hash_bytes(hash, &value, sizeof(value));
  value = float_bits(size);
  hash = hash_bytes(hash, &value, sizeof(value));
  value = float_bits(scale);
  hash = hash_bytes(hash, &value, sizeof(value));
  value = phase_x | (phase_y << 8) | (raster_flags << 16);
  hash = hash_bytes(hash, &value, sizeof(value));
  return hash;
}

size_t ta_glyph_cache_memory_required(const ta_GlyphCacheConfig *config) {
  ta_GlyphCacheConfig normalized = normalize_config(config);
  size_t total = 0;
  size_t pixels;
  if (!config_valid(&normalized)) { return 0; }
  pixels = (size_t) normalized.page_width * normalized.page_height;
  total += align_size(sizeof(ta_GlyphCache));
  total += align_size(sizeof(TaGlyphEntry) *
    (size_t) next_power_of_two(normalized.glyph_capacity));
  total += align_size(sizeof(TaGlyphPage) *
    (size_t) (normalized.page_capacity + normalized.color_page_capacity));
  total += align_size(pixels * (size_t) normalized.page_capacity);
  total += align_size(pixels * 4u * (size_t) normalized.color_page_capacity);
  /* Scratch is sized in pixels and holds up to four bytes per pixel so an
  ** RGBA8 color glyph fits. A8 rasterization still uses scratch_pixels as its
  ** byte budget to keep the documented single-glyph limit. */
  total += align_size((size_t) normalized.scratch_pixels * 4u);
  return total;
}

ta_GlyphCache *ta_glyph_cache_create(ta_MemoryArena *arena,
  ta_TextEngine *engine, const ta_GlyphCacheConfig *config)
{
  ta_GlyphCacheConfig normalized = normalize_config(config);
  ta_GlyphCache *cache;
  size_t before;
  size_t pixels;
  uint32_t entries;

  if (!arena || !engine || !config_valid(&normalized)) { return NULL; }
  before = ta_arena_pos(arena);
  entries = next_power_of_two(normalized.glyph_capacity);
  cache = ta_push_struct(arena, ta_GlyphCache);
  if (!cache) { ta_arena_set_pos(arena, before); return NULL; }
  cache->arena = arena;
  cache->engine = engine;
  cache->config = normalized;
  cache->entry_capacity = entries;
  cache->entry_mask = entries - 1;
  cache->entry_lru_head = TA_GLYPH_SLOT_NONE;
  cache->entry_lru_tail = TA_GLYPH_SLOT_NONE;
  cache->last_error = TA_TEXT_OK;
  cache->entries = ta_push_array(arena, TaGlyphEntry, entries);
  cache->pages = ta_push_array(arena, TaGlyphPage,
    normalized.page_capacity + normalized.color_page_capacity);
  pixels = (size_t) normalized.page_width * normalized.page_height;
  cache->page_pixels = ta_push_bytes(arena,
    pixels * (size_t) normalized.page_capacity);
  cache->color_page_pixels = ta_push_bytes(arena,
    pixels * 4u * (size_t) normalized.color_page_capacity);
  cache->scratch = ta_push_bytes(arena,
    (size_t) normalized.scratch_pixels * 4u);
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

int ta_glyph_cache_query_stats(const ta_GlyphCache *cache,
  ta_GlyphCacheStats *out)
{
  if (!cache || !out) { return 0; }
  *out = cache->stats;
  return 1;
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

uint32_t ta_glyph_cache_page_generation(const ta_GlyphCache *cache,
  uint32_t page)
{
  if (!cache || page >= cache->pages_used) { return 0; }
  return cache->pages[page].generation;
}

int ta_glyph_cache_page_info(const ta_GlyphCache *cache, uint32_t page,
  ta_GlyphPageInfo *out)
{
  TaGlyphPage *glyph_page;
  if (!cache || !out || page >= cache->pages_used) { return 0; }
  glyph_page = &cache->pages[page];
  out->width = cache->config.page_width;
  out->height = cache->config.page_height;
  out->format = glyph_page->format;
  out->pitch = cache->config.page_width *
    (glyph_page->format == TA_GLYPH_FORMAT_RGBA8 ? 4u : 1u);
  out->pixels = glyph_page->pixels;
  out->revision = glyph_page->revision;
  out->dirty = glyph_page->dirty;
  out->dirty_x = glyph_page->dirty_x;
  out->dirty_y = glyph_page->dirty_y;
  out->dirty_w = glyph_page->dirty_w;
  out->dirty_h = glyph_page->dirty_h;
  out->generation = glyph_page->generation;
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

int ta_glyph_cache_validate_page(const ta_GlyphCache *cache, uint32_t page,
  uint32_t generation)
{
  if (!cache || generation == 0 || page >= cache->pages_used) { return 0; }
  return cache->pages[page].generation == generation;
}

int ta_glyph_cache_validate_quad(const ta_GlyphCache *cache,
  const ta_GlyphQuad *quad)
{
  if (!cache || !quad) { return 0; }
  if (quad->page == TA_GLYPH_PAGE_NONE) {
    return quad->width == 0 && quad->height == 0;
  }
  if (!ta_glyph_cache_validate_page(cache, quad->page,
      quad->page_generation)) {
    return 0;
  }
  if (cache->pages[quad->page].format != quad->format) { return 0; }
  if (quad->width == 0 || quad->height == 0) { return 0; }
  if (quad->u0 < 0.0f || quad->v0 < 0.0f ||
      quad->u1 > 1.0f || quad->v1 > 1.0f ||
      quad->u0 >= quad->u1 || quad->v0 >= quad->v1) {
    return 0;
  }
  return 1;
}

int ta_glyph_cache_pin_page(ta_GlyphCache *cache, uint32_t page,
  uint32_t generation)
{
  TaGlyphPage *glyph_page;
  if (!cache || page >= cache->pages_used) { return 0; }
  glyph_page = &cache->pages[page];
  if (generation == 0 || glyph_page->generation != generation) { return 0; }
  if (glyph_page->pin_count == 0xffffffffu) { return 0; }
  glyph_page->pin_count++;
  return 1;
}

void ta_glyph_cache_unpin_page(ta_GlyphCache *cache, uint32_t page,
  uint32_t generation)
{
  TaGlyphPage *glyph_page;
  if (!cache || page >= cache->pages_used) { return; }
  glyph_page = &cache->pages[page];
  if (generation == 0 || glyph_page->generation != generation) { return; }
  if (glyph_page->pin_count > 0) { glyph_page->pin_count--; }
}

static uint64_t tick(ta_GlyphCache *cache) {
  cache->clock++;
  if (cache->clock == 0) { cache->clock = 1; }
  return cache->clock;
}

static void update_cache_counts(ta_GlyphCache *cache) {
  cache->stats.page_count = cache->pages_used;
  cache->stats.entry_count = cache->entry_count;
  if (cache->stats.page_count > cache->stats.page_high_water) {
    cache->stats.page_high_water = cache->stats.page_count;
  }
  if (cache->stats.entry_count > cache->stats.entry_high_water) {
    cache->stats.entry_high_water = cache->stats.entry_count;
  }
}

static void entry_lru_remove(ta_GlyphCache *cache, uint32_t index) {
  TaGlyphEntry *entry = &cache->entries[index];
  uint32_t previous = entry->lru_previous;
  uint32_t next = entry->lru_next;
  if (previous != TA_GLYPH_SLOT_NONE) {
    cache->entries[previous].lru_next = next;
  } else if (cache->entry_lru_head == index) {
    cache->entry_lru_head = next;
  }
  if (next != TA_GLYPH_SLOT_NONE) {
    cache->entries[next].lru_previous = previous;
  } else if (cache->entry_lru_tail == index) {
    cache->entry_lru_tail = previous;
  }
  entry->lru_previous = TA_GLYPH_SLOT_NONE;
  entry->lru_next = TA_GLYPH_SLOT_NONE;
}

static void entry_lru_push_front(ta_GlyphCache *cache, uint32_t index) {
  TaGlyphEntry *entry = &cache->entries[index];
  entry->lru_previous = TA_GLYPH_SLOT_NONE;
  entry->lru_next = cache->entry_lru_head;
  if (cache->entry_lru_head != TA_GLYPH_SLOT_NONE) {
    cache->entries[cache->entry_lru_head].lru_previous = index;
  }
  cache->entry_lru_head = index;
  if (cache->entry_lru_tail == TA_GLYPH_SLOT_NONE) {
    cache->entry_lru_tail = index;
  }
}

static void entry_mark_used(ta_GlyphCache *cache, uint32_t index,
  uint64_t stamp)
{
  TaGlyphEntry *entry = &cache->entries[index];
  entry_lru_remove(cache, index);
  entry_lru_push_front(cache, index);
  entry->last_used = stamp;
  entry->touched_frame = cache->frame;
}

static void entry_page_list_add(ta_GlyphCache *cache, uint32_t index) {
  TaGlyphEntry *entry = &cache->entries[index];
  TaGlyphPage *page;
  if (entry->quad.page == TA_GLYPH_PAGE_NONE ||
      entry->quad.page >= cache->pages_used) {
    entry->page_previous = TA_GLYPH_SLOT_NONE;
    entry->page_next = TA_GLYPH_SLOT_NONE;
    return;
  }
  page = &cache->pages[entry->quad.page];
  entry->page_previous = TA_GLYPH_SLOT_NONE;
  entry->page_next = page->entry_head;
  if (page->entry_head != TA_GLYPH_SLOT_NONE) {
    cache->entries[page->entry_head].page_previous = index;
  }
  page->entry_head = index;
}

static void entry_page_list_remove(ta_GlyphCache *cache, uint32_t index) {
  TaGlyphEntry *entry = &cache->entries[index];
  uint32_t previous = entry->page_previous;
  uint32_t next = entry->page_next;
  if (entry->quad.page != TA_GLYPH_PAGE_NONE &&
      entry->quad.page < cache->pages_used) {
    TaGlyphPage *page = &cache->pages[entry->quad.page];
    if (previous != TA_GLYPH_SLOT_NONE) {
      cache->entries[previous].page_next = next;
    } else if (page->entry_head == index) {
      page->entry_head = next;
    }
    if (next != TA_GLYPH_SLOT_NONE) {
      cache->entries[next].page_previous = previous;
    }
  }
  entry->page_previous = TA_GLYPH_SLOT_NONE;
  entry->page_next = TA_GLYPH_SLOT_NONE;
}

static int entry_is_pinned(const ta_GlyphCache *cache,
  const TaGlyphEntry *entry)
{
  return cache->frame != 0 && entry->touched_frame == cache->frame;
}

static void page_touch(ta_GlyphCache *cache, TaGlyphPage *page,
  uint64_t stamp)
{
  page->last_used = stamp;
  page->touched_frame = cache->frame;
}

static int page_is_pinned(const ta_GlyphCache *cache,
  const TaGlyphPage *page)
{
  if (page->pin_count > 0) { return 1; }
  return cache->frame != 0 && page->touched_frame == cache->frame;
}

static TaGlyphEntry *find_entry(ta_GlyphCache *cache, uint64_t key,
  uint32_t *out_slot)
{
  uint32_t slot = (uint32_t) (key & cache->entry_mask);
  uint32_t first_tombstone = TA_GLYPH_SLOT_NONE;
  uint32_t probe;
  for (probe = 0; probe < cache->entry_capacity; probe++) {
    TaGlyphEntry *entry = &cache->entries[slot];
    if (entry->used == TA_GLYPH_ENTRY_EMPTY) {
      *out_slot = first_tombstone != TA_GLYPH_SLOT_NONE
        ? first_tombstone : slot;
      return NULL;
    }
    if (entry->used == TA_GLYPH_ENTRY_LIVE && entry->key == key) {
      *out_slot = slot;
      return entry;
    }
    if (entry->used == TA_GLYPH_ENTRY_TOMBSTONE &&
        first_tombstone == TA_GLYPH_SLOT_NONE) {
      first_tombstone = slot;
    }
    slot = (slot + 1) & cache->entry_mask;
  }
  *out_slot = first_tombstone;
  return NULL;
}

/* Drop the least-recently-used live entry that was not used this frame. */
static int evict_entry(ta_GlyphCache *cache) {
  uint32_t index = cache->entry_lru_tail;
  TaGlyphEntry *entry;
  while (index != TA_GLYPH_SLOT_NONE &&
      entry_is_pinned(cache, &cache->entries[index])) {
    index = cache->entries[index].lru_previous;
  }
  if (index == TA_GLYPH_SLOT_NONE) { return 0; }
  entry = &cache->entries[index];
  entry_lru_remove(cache, index);
  entry_page_list_remove(cache, index);
  entry->used = TA_GLYPH_ENTRY_TOMBSTONE;
  entry->quad.page = TA_GLYPH_PAGE_NONE;
  cache->entry_count--;
  cache->stats.evictions++;
  cache->stats.entry_evictions++;
  update_cache_counts(cache);
  return 1;
}

static void mark_dirty(TaGlyphPage *page, int32_t x, int32_t y,
  int32_t width, int32_t height)
{
  int32_t right;
  int32_t bottom;
  if (width <= 0 || height <= 0) { return; }
  if (!page->dirty) {
    page->dirty = 1;
    page->dirty_x = x;
    page->dirty_y = y;
    page->dirty_w = width;
    page->dirty_h = height;
    return;
  }
  right = page->dirty_x + page->dirty_w;
  bottom = page->dirty_y + page->dirty_h;
  if (x < page->dirty_x) { page->dirty_x = x; }
  if (y < page->dirty_y) { page->dirty_y = y; }
  if (x + width > right) { right = x + width; }
  if (y + height > bottom) { bottom = y + height; }
  page->dirty_w = right - page->dirty_x;
  page->dirty_h = bottom - page->dirty_y;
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
  uint32_t width, uint32_t height, uint32_t *out_x, uint32_t *out_y)
{
  TaGlyphPage *page = &cache->pages[page_index];
  uint64_t candidate_x;
  uint64_t candidate_y;
  uint64_t shelf_height;
  if (cache->packer == TA_GLYPH_PACK_SKYLINE) {
    return ta_skyline_atlas_pack(&page->skyline, width, height,
      TA_GLYPH_PAD, out_x, out_y);
  }
  candidate_x = page->x;
  candidate_y = page->y;
  shelf_height = page->shelf;
  if (candidate_x + width + TA_GLYPH_PAD > cache->config.page_width) {
    candidate_x = TA_GLYPH_PAD;
    candidate_y += shelf_height + TA_GLYPH_PAD;
    shelf_height = 0;
  }
  if (candidate_y + height + TA_GLYPH_PAD > cache->config.page_height) {
    return 0;
  }
  *out_x = (uint32_t) candidate_x;
  *out_y = (uint32_t) candidate_y;
  page->x = (uint32_t) (candidate_x + width + TA_GLYPH_PAD);
  page->y = (uint32_t) candidate_y;
  page->shelf = (uint32_t) (shelf_height > height ? shelf_height : height);
  return 1;
}

static int evict_page(ta_GlyphCache *cache, uint32_t format,
  uint32_t *out_page)
{
  uint32_t index;
  uint32_t chosen = TA_GLYPH_SLOT_NONE;
  uint64_t oldest_used = 0;
  TaGlyphPage *page;
  size_t pixels;
  for (index = 0; index < cache->pages_used; index++) {
    TaGlyphPage *candidate = &cache->pages[index];
    if (candidate->format != format) { continue; }
    if (page_is_pinned(cache, candidate)) { continue; }
    if (chosen == TA_GLYPH_SLOT_NONE ||
        candidate->last_used < oldest_used ||
        (candidate->last_used == oldest_used && index < chosen)) {
      chosen = index;
      oldest_used = candidate->last_used;
    }
  }
  if (chosen == TA_GLYPH_SLOT_NONE) { return 0; }
  page = &cache->pages[chosen];
  index = page->entry_head;
  page->entry_head = TA_GLYPH_SLOT_NONE;
  while (index != TA_GLYPH_SLOT_NONE) {
    TaGlyphEntry *entry = &cache->entries[index];
    uint32_t next_index = entry->page_next;
    entry_lru_remove(cache, index);
    entry->used = TA_GLYPH_ENTRY_TOMBSTONE;
    entry->lru_previous = TA_GLYPH_SLOT_NONE;
    entry->lru_next = TA_GLYPH_SLOT_NONE;
    entry->page_previous = TA_GLYPH_SLOT_NONE;
    entry->page_next = TA_GLYPH_SLOT_NONE;
    entry->quad.page = TA_GLYPH_PAGE_NONE;
    cache->entry_count--;
    cache->stats.entries_invalidated++;
    index = next_index;
  }
  pixels = (size_t) cache->config.page_width * cache->config.page_height;
  if (format == TA_GLYPH_FORMAT_RGBA8) { pixels *= 4u; }
  memset(page->pixels, 0, pixels);
  reset_page_space(cache, page);
  page->revision++;
  if (page->revision == 0) { page->revision = 1; }
  page->generation++;
  if (page->generation == 0) { page->generation = 1; }
  page->pin_count = 0;
  page_touch(cache, page, tick(cache));
  page->dirty = 1;
  page->dirty_x = 0;
  page->dirty_y = 0;
  page->dirty_w = (int32_t) cache->config.page_width;
  page->dirty_h = (int32_t) cache->config.page_height;
  cache->stats.evictions++;
  cache->stats.page_evictions++;
  cache->stats.pages_freed++;
  cache->stats.pages_allocated++;
  update_cache_counts(cache);
  *out_page = chosen;
  return 1;
}

static int pack_glyph(ta_GlyphCache *cache, uint32_t width, uint32_t height,
  uint32_t format, uint32_t *out_page, uint32_t *out_x, uint32_t *out_y)
{
  uint32_t index;
  uint32_t same_format = 0;
  size_t pixels = (size_t) cache->config.page_width *
    cache->config.page_height;
  if ((uint64_t) width + TA_GLYPH_PAD * 2u > cache->config.page_width ||
      (uint64_t) height + TA_GLYPH_PAD * 2u > cache->config.page_height) {
    return 0;
  }
  for (index = 0; index < cache->pages_used; index++) {
    TaGlyphPage *page = &cache->pages[index];
    if (page->format != format) { continue; }
    same_format++;
    if (pack_into_page(cache, index, width, height, out_x, out_y)) {
      page_touch(cache, page, tick(cache));
      *out_page = index;
      return 1;
    }
  }
  if ((format == TA_GLYPH_FORMAT_RGBA8 &&
       same_format < cache->config.color_page_capacity) ||
      (format != TA_GLYPH_FORMAT_RGBA8 &&
       same_format < cache->config.page_capacity)) {
    uint32_t page_index = cache->pages_used;
    TaGlyphPage *page = &cache->pages[page_index];
    memset(page, 0, sizeof(*page));
    page->entry_head = TA_GLYPH_SLOT_NONE;
    page->format = format;
    if (format == TA_GLYPH_FORMAT_RGBA8) {
      page->pixels = cache->color_page_pixels + (size_t) same_format *
        pixels * 4u;
    } else {
      page->pixels = cache->page_pixels + (size_t) same_format * pixels;
    }
    page->revision = 1;
    page->generation = 1;
    reset_page_space(cache, page);
    if (!pack_into_page(cache, page_index, width, height, out_x, out_y)) {
      return 0;
    }
    page_touch(cache, page, tick(cache));
    *out_page = page_index;
    cache->pages_used++;
    cache->stats.pages_allocated++;
    update_cache_counts(cache);
    return 1;
  }
  /* Full for this format: recycle the coldest page not pinned this frame. */
  {
    uint32_t page_index = 0;
    if (evict_page(cache, format, &page_index)) {
      if (pack_into_page(cache, page_index, width, height, out_x, out_y)) {
        page_touch(cache, &cache->pages[page_index], tick(cache));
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
  int result;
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
  result = ta_text_engine_rasterize_glyph(cache->engine, face, &desc, out);
  if (result == TA_TEXT_ERROR_OVERFLOW) {
    size_t scratch_bytes = (size_t) cache->config.scratch_pixels * 4u;
    size_t required = (size_t) out->width * out->height *
      (out->format == TA_GLYPH_FORMAT_RGBA8 ? 4u : 1u);
    if (required > 0 && required <= scratch_bytes &&
        (out->format == TA_GLYPH_FORMAT_RGBA8 ||
         required <= cache->config.scratch_pixels)) {
      uint32_t needed_format = out->format;
      memset(out, 0, sizeof(*out));
      out->pixels = cache->scratch;
      out->pixel_capacity = needed_format == TA_GLYPH_FORMAT_RGBA8
        ? (uint32_t) scratch_bytes : cache->config.scratch_pixels;
      result = ta_text_engine_rasterize_glyph(cache->engine, face, &desc,
        out);
    }
  }
  if (result != TA_TEXT_OK) { return result; }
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
  uint32_t quantized_x;
  uint32_t quantized_y;
  TaGlyphEntry *entry;
  ta_GlyphBitmap bitmap;
  uint32_t page_index;
  uint32_t x;
  uint32_t y;
  TaGlyphPage *page;
  uint64_t stamp;
  int result;
  uint32_t row;

  if (!cache || !out || face == 0 || size <= 0.0f || scale <= 0.0f) {
    if (cache) { cache->last_error = TA_TEXT_ERROR_INVALID; }
    return TA_TEXT_ERROR_INVALID;
  }
  cache->last_error = TA_TEXT_OK;
  quantized_x = (uint32_t) (((phase_x % 4) + 4) % 4);
  quantized_y = (uint32_t) (((phase_y % 4) + 4) % 4);
  key = glyph_key(face, glyph, size, scale, quantized_x, quantized_y,
    cache->raster_flags);
  entry = find_entry(cache, key, &slot);
  if (entry) {
    stamp = tick(cache);
    entry_mark_used(cache, slot, stamp);
    if (entry->quad.page != TA_GLYPH_PAGE_NONE &&
        entry->quad.page < cache->pages_used) {
      page_touch(cache, &cache->pages[entry->quad.page], stamp);
    }
    *out = entry->quad;
    cache->stats.hits++;
    return TA_TEXT_OK;
  }
  if (slot == TA_GLYPH_SLOT_NONE ||
      cache->entry_count >= cache->entry_capacity) {
    if (!evict_entry(cache)) {
      cache->last_error = TA_TEXT_ERROR_CAPACITY;
      cache->stats.failures++;
      return TA_TEXT_ERROR_CAPACITY;
    }
    entry = find_entry(cache, key, &slot);
    if (entry) {
      stamp = tick(cache);
      entry_mark_used(cache, slot, stamp);
      if (entry->quad.page != TA_GLYPH_PAGE_NONE &&
          entry->quad.page < cache->pages_used) {
        page_touch(cache, &cache->pages[entry->quad.page], stamp);
      }
      *out = entry->quad;
      cache->stats.hits++;
      return TA_TEXT_OK;
    }
    if (slot == TA_GLYPH_SLOT_NONE) {
      cache->last_error = TA_TEXT_ERROR_CAPACITY;
      cache->stats.failures++;
      return TA_TEXT_ERROR_CAPACITY;
    }
  }
  cache->stats.misses++;
  result = rasterize(cache, face, glyph, size, scale, quantized_x,
    quantized_y, &bitmap);
  if (result != TA_TEXT_OK) {
    cache->last_error = result;
    cache->stats.failures++;
    return result;
  }

  memset(out, 0, sizeof(*out));
  out->page = TA_GLYPH_PAGE_NONE;
  out->bearing_x = bitmap.bearing_x;
  out->bearing_y = bitmap.bearing_y;
  out->advance = bitmap.advance;
  out->width = bitmap.width;
  out->height = bitmap.height;
  out->format = bitmap.format;
  out->page_generation = 0;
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
    out->page_generation = page->generation;
    out->u0 = (float) x / (float) cache->config.page_width;
    out->v0 = (float) y / (float) cache->config.page_height;
    out->u1 = (float) (x + bitmap.width) / (float) cache->config.page_width;
    out->v1 = (float) (y + bitmap.height) / (float) cache->config.page_height;
  }

  entry = &cache->entries[slot];
  if (entry->used != TA_GLYPH_ENTRY_LIVE) { cache->entry_count++; }
  entry->used = TA_GLYPH_ENTRY_LIVE;
  entry->key = key;
  entry->quad = *out;
  entry->lru_previous = TA_GLYPH_SLOT_NONE;
  entry->lru_next = TA_GLYPH_SLOT_NONE;
  entry->page_previous = TA_GLYPH_SLOT_NONE;
  entry->page_next = TA_GLYPH_SLOT_NONE;
  stamp = tick(cache);
  entry_mark_used(cache, slot, stamp);
  entry_page_list_add(cache, slot);
  if (out->page != TA_GLYPH_PAGE_NONE) {
    page_touch(cache, &cache->pages[out->page], stamp);
  }
  update_cache_counts(cache);
  return TA_TEXT_OK;
}

int ta_glyph_cache_get(ta_GlyphCache *cache, ta_FontFaceId face,
  uint32_t glyph, float size, float scale, ta_GlyphQuad *out)
{
  return ta_glyph_cache_get_subpixel(cache, face, glyph, size, scale,
    0, 0, out);
}
