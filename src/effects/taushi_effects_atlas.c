/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <string.h>
#include "taushi_effects_atlas.h"
#include "taushi_atlas.h"

typedef struct {
  uint64_t key;
  uint32_t region;
  uint8_t used;
} TaEffectEntry;

typedef struct {
  unsigned char *pixels;
  ta_SkylineAtlas skyline;
  uint32_t revision;
  int dirty;
  int32_t dirty_x;
  int32_t dirty_y;
  int32_t dirty_w;
  int32_t dirty_h;
} TaEffectPage;

struct ta_EffectsAtlas {
  ta_MemoryArena *arena;
  ta_EffectsAtlasConfig config;
  TaEffectEntry *entries;
  uint32_t entry_capacity;
  uint32_t entry_mask;
  uint32_t entry_count;
  TaEffectPage *pages;
  unsigned char *page_pixels;
  ta_EffectsAtlasRegion *regions;
  uint32_t region_count;
  int last_error;
  ta_EffectsAtlasStats stats;
};

static size_t effect_align(size_t value) {
  return (value + (TA_ARENA_DEFAULT_ALIGN - 1)) &
    ~(size_t) (TA_ARENA_DEFAULT_ALIGN - 1);
}

static uint32_t effect_next_pow2(uint32_t value) {
  uint32_t result = 1;
  while (result < value && result <= 0x40000000u) { result <<= 1; }
  return result;
}

static ta_EffectsAtlasConfig effect_config(
  const ta_EffectsAtlasConfig *input)
{
  ta_EffectsAtlasConfig config;
  if (input) {
    config = *input;
  } else {
    config.page_capacity = TA_EFFECTS_ATLAS_DEFAULT_PAGES;
    config.page_width = TA_EFFECTS_ATLAS_DEFAULT_PAGE_SIZE;
    config.page_height = TA_EFFECTS_ATLAS_DEFAULT_PAGE_SIZE;
    config.region_capacity = TA_EFFECTS_ATLAS_DEFAULT_REGIONS;
    config.padding = TA_EFFECTS_ATLAS_DEFAULT_PADDING;
  }
  if (config.padding == 0) { config.padding = 1; }
  return config;
}

static int effect_config_valid(const ta_EffectsAtlasConfig *config) {
  return config->page_capacity > 0 &&
    config->page_capacity <= TA_EFFECTS_ATLAS_MAX_PAGES &&
    config->page_width > 2 && config->page_height > 2 &&
    config->region_capacity > 0 &&
    config->region_capacity <= TA_EFFECTS_ATLAS_MAX_REGIONS;
}

size_t ta_effects_atlas_memory_required(
  const ta_EffectsAtlasConfig *config)
{
  ta_EffectsAtlasConfig normalized = effect_config(config);
  size_t entries;
  size_t pixels;
  if (!effect_config_valid(&normalized)) { return 0; }
  entries = effect_next_pow2(normalized.region_capacity);
  pixels = (size_t) normalized.page_width * normalized.page_height *
    TA_EFFECTS_ATLAS_RGBA8;
  return effect_align(sizeof(ta_EffectsAtlas)) +
    effect_align(entries * sizeof(TaEffectEntry)) +
    effect_align((size_t) normalized.page_capacity *
      sizeof(TaEffectPage)) +
    effect_align(pixels * (size_t) normalized.page_capacity) +
    effect_align((size_t) normalized.region_capacity *
      sizeof(ta_EffectsAtlasRegion));
}

ta_EffectsAtlas *ta_effects_atlas_create(ta_MemoryArena *arena,
  const ta_EffectsAtlasConfig *config)
{
  ta_EffectsAtlasConfig normalized = effect_config(config);
  ta_EffectsAtlas *atlas;
  size_t before;
  size_t entries;
  size_t pixels;
  if (!arena || !effect_config_valid(&normalized)) { return NULL; }
  before = ta_arena_pos(arena);
  entries = effect_next_pow2(normalized.region_capacity);
  pixels = (size_t) normalized.page_width * normalized.page_height *
    TA_EFFECTS_ATLAS_RGBA8;
  atlas = ta_push_struct(arena, ta_EffectsAtlas);
  if (!atlas) { ta_arena_set_pos(arena, before); return NULL; }
  atlas->arena = arena;
  atlas->config = normalized;
  atlas->entry_capacity = (uint32_t) entries;
  atlas->entry_mask = (uint32_t) entries - 1;
  atlas->entries = ta_push_array(arena, TaEffectEntry, entries);
  atlas->pages = ta_push_array(arena, TaEffectPage,
    normalized.page_capacity);
  atlas->page_pixels = ta_push_bytes(arena, pixels *
    (size_t) normalized.page_capacity);
  atlas->regions = ta_push_array(arena, ta_EffectsAtlasRegion,
    normalized.region_capacity);
  if (!atlas->entries || !atlas->pages || !atlas->page_pixels ||
      !atlas->regions) {
    ta_arena_set_pos(arena, before);
    return NULL;
  }
  atlas->last_error = TA_EFFECTS_OK;
  return atlas;
}

static uint32_t effect_hash(uint64_t key) {
  key ^= key >> 33;
  key *= 0xff51afd7ed558ccdull;
  key ^= key >> 33;
  return (uint32_t) key;
}

static TaEffectEntry *effect_find(ta_EffectsAtlas *atlas, uint64_t key,
  uint32_t *slot_out)
{
  uint32_t slot = effect_hash(key) & atlas->entry_mask;
  uint32_t index;
  for (index = 0; index < atlas->entry_capacity; index++) {
    TaEffectEntry *entry = &atlas->entries[slot];
    if (!entry->used) {
      if (slot_out) { *slot_out = slot; }
      return NULL;
    }
    if (entry->key == key) {
      if (slot_out) { *slot_out = slot; }
      return entry;
    }
    slot = (slot + 1) & atlas->entry_mask;
  }
  if (slot_out) { *slot_out = 0xffffffffu; }
  return NULL;
}

static void effect_mark_dirty(TaEffectPage *page, int32_t x, int32_t y,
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

int ta_effects_atlas_acquire(ta_EffectsAtlas *atlas, uint64_t key, int kind,
  uint32_t width, uint32_t height, ta_EffectsAtlasRegion *out)
{
  TaEffectEntry *entry;
  TaEffectPage *page;
  uint32_t slot;
  uint32_t page_index;
  uint32_t x, y;
  ta_EffectsAtlasRegion *region;
  if (!atlas || !out || width == 0 || height == 0 || kind == 0) {
    if (atlas) { atlas->last_error = TA_EFFECTS_ERROR_INVALID; }
    return TA_EFFECTS_ERROR_INVALID;
  }
  atlas->last_error = TA_EFFECTS_OK;
  entry = effect_find(atlas, key, &slot);
  if (entry) {
    region = &atlas->regions[entry->region];
    if (region->kind != kind || width > region->width ||
        height > region->height) {
      atlas->last_error = TA_EFFECTS_ERROR_CAPACITY;
      atlas->stats.failures++;
      return TA_EFFECTS_ERROR_CAPACITY;
    }
    *out = *region;
    atlas->stats.hits++;
    return TA_EFFECTS_OK;
  }
  if (slot == 0xffffffffu ||
      atlas->region_count >= atlas->config.region_capacity) {
    atlas->last_error = TA_EFFECTS_ERROR_CAPACITY;
    atlas->stats.failures++;
    return TA_EFFECTS_ERROR_CAPACITY;
  }
  page_index = 0;
  for (; page_index < atlas->stats.page_count; page_index++) {
    if (ta_skyline_atlas_pack(&atlas->pages[page_index].skyline, width,
        height, atlas->config.padding, &x, &y)) {
      break;
    }
  }
  if (page_index == atlas->stats.page_count) {
    if (atlas->stats.page_count >= atlas->config.page_capacity) {
      atlas->last_error = TA_EFFECTS_ERROR_CAPACITY;
      atlas->stats.failures++;
      return TA_EFFECTS_ERROR_CAPACITY;
    }
    page = &atlas->pages[atlas->stats.page_count];
    page->pixels = atlas->page_pixels +
      (size_t) atlas->stats.page_count * atlas->config.page_width *
      atlas->config.page_height * TA_EFFECTS_ATLAS_RGBA8;
    page->revision = 1;
    ta_skyline_atlas_init(&page->skyline, atlas->config.page_width,
      atlas->config.page_height);
    if (!ta_skyline_atlas_pack(&page->skyline, width, height,
        atlas->config.padding, &x, &y)) {
      atlas->last_error = TA_EFFECTS_ERROR_CAPACITY;
      atlas->stats.failures++;
      return TA_EFFECTS_ERROR_CAPACITY;
    }
    atlas->stats.page_count++;
  } else {
    page = &atlas->pages[page_index];
  }
  region = &atlas->regions[atlas->region_count];
  region->key = key;
  region->page = page_index;
  region->x = x;
  region->y = y;
  region->width = width;
  region->height = height;
  region->kind = kind;
  region->revision = page->revision + 1;
  page->revision = region->revision;
  effect_mark_dirty(page, (int32_t) x, (int32_t) y,
    (int32_t) width, (int32_t) height);
  entry = &atlas->entries[slot];
  entry->used = 1;
  entry->key = key;
  entry->region = atlas->region_count;
  atlas->region_count++;
  atlas->entry_count++;
  atlas->stats.misses++;
  atlas->stats.region_count = atlas->region_count;
  *out = *region;
  return TA_EFFECTS_OK;
}

int ta_effects_atlas_find(const ta_EffectsAtlas *atlas, uint64_t key,
  ta_EffectsAtlasRegion *out)
{
  TaEffectEntry *entry;
  if (!atlas || !out) { return TA_EFFECTS_ERROR_INVALID; }
  entry = effect_find((ta_EffectsAtlas*) atlas, key, NULL);
  if (!entry) { return TA_EFFECTS_ERROR_INVALID; }
  *out = atlas->regions[entry->region];
  return TA_EFFECTS_OK;
}

unsigned char *ta_effects_atlas_pixels(ta_EffectsAtlas *atlas,
  const ta_EffectsAtlasRegion *region)
{
  TaEffectPage *page;
  if (!atlas || !region || region->page >= atlas->stats.page_count) {
    return NULL;
  }
  page = &atlas->pages[region->page];
  return page->pixels +
    ((size_t) region->y * atlas->config.page_width + region->x) *
    TA_EFFECTS_ATLAS_RGBA8;
}

int ta_effects_atlas_mark_dirty(ta_EffectsAtlas *atlas, uint64_t key,
  int32_t x, int32_t y, int32_t width, int32_t height)
{
  TaEffectEntry *entry;
  ta_EffectsAtlasRegion *region;
  TaEffectPage *page;
  if (!atlas) { return TA_EFFECTS_ERROR_INVALID; }
  entry = effect_find(atlas, key, NULL);
  if (!entry) {
    atlas->last_error = TA_EFFECTS_ERROR_INVALID;
    return TA_EFFECTS_ERROR_INVALID;
  }
  region = &atlas->regions[entry->region];
  if (x < 0 || y < 0 || width <= 0 || height <= 0 ||
      (uint32_t) x + (uint32_t) width > region->width ||
      (uint32_t) y + (uint32_t) height > region->height) {
    atlas->last_error = TA_EFFECTS_ERROR_INVALID;
    return TA_EFFECTS_ERROR_INVALID;
  }
  page = &atlas->pages[region->page];
  page->revision++;
  region->revision = page->revision;
  effect_mark_dirty(page, (int32_t) region->x + x,
    (int32_t) region->y + y, width, height);
  return TA_EFFECTS_OK;
}

uint32_t ta_effects_atlas_page_count(const ta_EffectsAtlas *atlas) {
  return atlas ? atlas->stats.page_count : 0;
}

int ta_effects_atlas_page_info(const ta_EffectsAtlas *atlas, uint32_t page,
  ta_EffectsAtlasPageInfo *out)
{
  const TaEffectPage *source;
  if (!atlas || !out || page >= atlas->stats.page_count) { return 0; }
  source = &atlas->pages[page];
  out->width = atlas->config.page_width;
  out->height = atlas->config.page_height;
  out->pitch = atlas->config.page_width * TA_EFFECTS_ATLAS_RGBA8;
  out->pixels = source->pixels;
  out->revision = source->revision;
  out->dirty = source->dirty;
  out->dirty_x = source->dirty_x;
  out->dirty_y = source->dirty_y;
  out->dirty_w = source->dirty_w;
  out->dirty_h = source->dirty_h;
  return 1;
}

void ta_effects_atlas_page_clean(ta_EffectsAtlas *atlas, uint32_t page) {
  TaEffectPage *source;
  if (!atlas || page >= atlas->stats.page_count) { return; }
  source = &atlas->pages[page];
  source->dirty = 0;
  source->dirty_x = 0;
  source->dirty_y = 0;
  source->dirty_w = 0;
  source->dirty_h = 0;
}

const ta_EffectsAtlasStats *ta_effects_atlas_stats(
  const ta_EffectsAtlas *atlas)
{
  return atlas ? &atlas->stats : NULL;
}

int ta_effects_atlas_last_error(const ta_EffectsAtlas *atlas) {
  return atlas ? atlas->last_error : TA_EFFECTS_ERROR_INVALID;
}
