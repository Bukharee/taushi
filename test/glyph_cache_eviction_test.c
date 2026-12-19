#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "taushi_glyph_cache.h"
#include "taushi_text.h"
#include "taushi_text_backend.h"

#define GLYPH_SMALL_BASE 0x100u
#define GLYPH_STABLE_BASE 0x300u
#define GLYPH_CHURN_BASE 0x400u
#define GLYPH_LARGE_BASE 0x1000u
#define GLYPH_TOO_LARGE 0xe000u
#define GLYPH_COLOR 0x1f600u
#define GLYPH_SPACE 0x20u

typedef struct {
  float unit;
} MockFace;

typedef struct {
  MockFace faces[4];
  int face_count;
  uint32_t raster_count;
} MockBackend;

static MockBackend mock;

static int mock_create_face(void *user, const ta_FontDesc *desc,
  void **out_face)
{
  MockBackend *backend = (MockBackend*) user;
  MockFace *face;
  (void) desc;
  if (backend->face_count >= 4) { return TA_TEXT_ERROR_CAPACITY; }
  face = &backend->faces[backend->face_count++];
  face->unit = 6.0f;
  *out_face = face;
  return TA_TEXT_OK;
}

static void mock_destroy_face(void *user, void *face) {
  (void) user;
  (void) face;
}

static int mock_metrics(void *user, void *face, float size,
  ta_FontMetrics *out)
{
  (void) user;
  (void) face;
  out->ascent = size * 0.8f;
  out->descent = size * 0.2f;
  out->leading = 0.0f;
  out->line_gap = 0.0f;
  out->x_height = size * 0.5f;
  out->cap_height = size * 0.7f;
  return TA_TEXT_OK;
}

static int mock_shape(void *user, void *face, const ta_TextRun *run,
  ta_ShapedGlyph *glyphs, uint32_t glyph_capacity, uint32_t *glyph_count,
  float *advance_x)
{
  (void) user;
  (void) face;
  (void) run;
  (void) glyphs;
  (void) glyph_capacity;
  *glyph_count = 0;
  *advance_x = 0.0f;
  return TA_TEXT_OK;
}

static int mock_rasterize(void *user, void *face,
  const ta_GlyphRasterDesc *description, ta_GlyphBitmap *out)
{
  MockBackend *backend = (MockBackend*) user;
  uint32_t width = 4;
  uint32_t height = 6;
  uint32_t format = TA_GLYPH_FORMAT_A8;
  uint32_t row;
  uint32_t column;
  (void) face;
  backend->raster_count++;
  if (description->glyph == GLYPH_SPACE) {
    width = 0;
    height = 0;
  } else if (description->glyph == GLYPH_TOO_LARGE) {
    width = 20;
    height = 20;
  } else if (description->glyph == GLYPH_COLOR) {
    width = 4;
    height = 3;
    format = TA_GLYPH_FORMAT_RGBA8;
  } else if (description->glyph >= GLYPH_LARGE_BASE &&
      description->glyph < GLYPH_LARGE_BASE + 0x100u) {
    width = 8;
    height = 8;
  }
  out->width = width;
  out->height = height;
  out->pitch = format == TA_GLYPH_FORMAT_RGBA8 ? width * 4u : width;
  out->bearing_x = 1;
  out->bearing_y = (int32_t) height;
  out->advance = (float) width + 2.0f;
  out->format = format;
  if (width == 0 || height == 0) { return TA_TEXT_OK; }
  if ((size_t) out->pitch * height > out->pixel_capacity || !out->pixels) {
    return TA_TEXT_ERROR_OVERFLOW;
  }
  for (row = 0; row < height; row++) {
    for (column = 0; column < width; column++) {
      if (format == TA_GLYPH_FORMAT_RGBA8) {
        unsigned char *pixel = out->pixels + row * out->pitch + column * 4u;
        pixel[0] = 10;
        pixel[1] = 20;
        pixel[2] = 30;
        pixel[3] = 255;
      } else {
        out->pixels[(size_t) row * out->pitch + column] =
          (unsigned char) (description->glyph + row + column);
      }
    }
  }
  return TA_TEXT_OK;
}

static ta_GlyphCacheConfig make_config(uint32_t glyph_capacity,
  uint32_t page_capacity, uint32_t page_width, uint32_t page_height)
{
  ta_GlyphCacheConfig config;
  memset(&config, 0, sizeof(config));
  config.glyph_capacity = glyph_capacity;
  config.page_capacity = page_capacity;
  config.color_page_capacity = 1;
  config.page_width = page_width;
  config.page_height = page_height;
  config.scratch_pixels = 64u * 64u;
  return config;
}

static void test_lru_order(ta_MemoryArena *arena, ta_TextEngine *engine,
  ta_FontFaceId face)
{
  ta_GlyphCacheConfig config = make_config(8, 4, 64, 64);
  ta_GlyphCache *cache = ta_glyph_cache_create(arena, engine, &config);
  ta_GlyphQuad quad;
  ta_GlyphCacheStats stats;
  uint32_t index;
  assert(cache);
  assert(ta_glyph_cache_set_packer(cache, TA_GLYPH_PACK_SHELF));

  ta_glyph_cache_begin_frame(cache);
  for (index = 0; index < 8; index++) {
    assert(ta_glyph_cache_get(cache, face, GLYPH_SMALL_BASE + index,
      10.0f, 2.0f, &quad) == TA_TEXT_OK);
    assert(quad.page == 0);
    assert(ta_glyph_cache_validate_quad(cache, &quad));
  }
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.hits == 0 && stats.misses == 8);
  assert(stats.page_count == 1 && stats.entry_count == 8);
  assert(stats.page_evictions == 0 && stats.entry_evictions == 0);
  assert(stats.evictions == 0 && stats.failures == 0);
  assert(stats.pages_allocated == 1 && stats.pages_freed == 0);
  assert(stats.page_high_water == 1 && stats.entry_high_water == 8);

  ta_glyph_cache_begin_frame(cache);
  assert(ta_glyph_cache_get(cache, face, GLYPH_SMALL_BASE + 0, 10.0f, 2.0f,
    &quad) == TA_TEXT_OK);
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.hits == 1 && stats.misses == 8);

  /* The entry table is full. Glyph 0 was touched this frame; glyph 1 is the
  ** oldest untouched entry and must be evicted, not glyph 0. */
  assert(ta_glyph_cache_get(cache, face, GLYPH_SMALL_BASE + 8, 10.0f, 2.0f,
    &quad) == TA_TEXT_OK);
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.hits == 1 && stats.misses == 9);
  assert(stats.entry_evictions == 1 && stats.evictions == 1);
  assert(stats.page_evictions == 0 && stats.pages_freed == 0);
  assert(stats.entry_count == 8);

  assert(ta_glyph_cache_get(cache, face, GLYPH_SMALL_BASE + 0, 10.0f, 2.0f,
    &quad) == TA_TEXT_OK);
  assert(ta_glyph_cache_get(cache, face, GLYPH_SMALL_BASE + 7, 10.0f, 2.0f,
    &quad) == TA_TEXT_OK);
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.hits == 3 && stats.misses == 9);

  /* Glyph 1 was evicted, so requesting it is a miss that evicts glyph 2. */
  assert(ta_glyph_cache_get(cache, face, GLYPH_SMALL_BASE + 1, 10.0f, 2.0f,
    &quad) == TA_TEXT_OK);
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.misses == 10 && stats.entry_evictions == 2);
  assert(ta_glyph_cache_get(cache, face, GLYPH_SMALL_BASE + 2, 10.0f, 2.0f,
    &quad) == TA_TEXT_OK);
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.misses == 11 && stats.entry_evictions == 3);
  assert(ta_glyph_cache_get(cache, face, GLYPH_SMALL_BASE + 1, 10.0f, 2.0f,
    &quad) == TA_TEXT_OK);
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.hits == 4);
  assert(stats.page_count == 1 && stats.page_high_water == 1);
  assert(stats.entry_high_water == 8);
}

static void test_frame_pinning_and_generation(ta_MemoryArena *arena,
  ta_TextEngine *engine, ta_FontFaceId face)
{
  ta_GlyphCacheConfig config = make_config(16, 1, 20, 20);
  ta_GlyphCache *cache = ta_glyph_cache_create(arena, engine, &config);
  ta_GlyphQuad quads[4];
  ta_GlyphQuad next_quad;
  ta_GlyphPageInfo page_info;
  ta_GlyphCacheStats stats;
  uint32_t revision;
  uint32_t generation;
  uint32_t index;
  assert(cache);

  ta_glyph_cache_begin_frame(cache);
  for (index = 0; index < 4; index++) {
    assert(ta_glyph_cache_get(cache, face, GLYPH_LARGE_BASE + index,
      10.0f, 2.0f, &quads[index]) == TA_TEXT_OK);
    assert(quads[index].page == 0);
    assert(quads[index].page_generation != 0);
    assert(quads[index].page_generation ==
      ta_glyph_cache_page_generation(cache, 0));
    assert(ta_glyph_cache_validate_quad(cache, &quads[index]));
  }
  assert(ta_glyph_cache_page_info(cache, 0, &page_info));
  assert(page_info.generation == quads[0].page_generation);
  revision = page_info.revision;
  generation = page_info.generation;

  /* Page 0 is pinned by the current frame, so overflow fails cleanly. */
  assert(ta_glyph_cache_get(cache, face, GLYPH_LARGE_BASE + 4,
    10.0f, 2.0f, &next_quad) == TA_TEXT_ERROR_CAPACITY);
  assert(ta_glyph_cache_last_error(cache) == TA_TEXT_ERROR_CAPACITY);
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.failures == 1 && stats.evictions == 0);
  assert(stats.page_evictions == 0 && stats.pages_freed == 0);
  assert(ta_glyph_cache_page_revision(cache, 0) == revision);
  assert(ta_glyph_cache_validate_quad(cache, &quads[0]));

  /* A hit early in the next frame pins the page for that frame as well. */
  ta_glyph_cache_begin_frame(cache);
  assert(ta_glyph_cache_get(cache, face, GLYPH_LARGE_BASE + 0,
    10.0f, 2.0f, &next_quad) == TA_TEXT_OK);
  assert(memcmp(&next_quad, &quads[0], sizeof(next_quad)) == 0);
  assert(ta_glyph_cache_get(cache, face, GLYPH_LARGE_BASE + 4,
    10.0f, 2.0f, &next_quad) == TA_TEXT_ERROR_CAPACITY);
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.failures == 2 && stats.evictions == 0);
  assert(ta_glyph_cache_validate_quad(cache, &quads[0]));

  /* In an untouched frame the page is recycled and the old quad is stale. */
  ta_glyph_cache_begin_frame(cache);
  assert(ta_glyph_cache_get(cache, face, GLYPH_LARGE_BASE + 4,
    10.0f, 2.0f, &next_quad) == TA_TEXT_OK);
  assert(next_quad.page == 0);
  assert(next_quad.page_generation == generation + 1);
  assert(ta_glyph_cache_validate_quad(cache, &next_quad));
  assert(!ta_glyph_cache_validate_quad(cache, &quads[0]));
  assert(!ta_glyph_cache_validate_quad(cache, &quads[3]));
  assert(ta_glyph_cache_validate_page(cache, 0,
    next_quad.page_generation));
  assert(!ta_glyph_cache_validate_page(cache, 0, generation));
  assert(!ta_glyph_cache_validate_page(cache, 0, 0));
  assert(!ta_glyph_cache_validate_page(cache, 99, generation));
  assert(ta_glyph_cache_page_generation(cache, 99) == 0);
  assert(!ta_glyph_cache_page_info(cache, 99, &page_info));
  assert(!ta_glyph_cache_pin_page(cache, 0, generation));
  assert(ta_glyph_cache_pin_page(cache, 0, next_quad.page_generation));
  ta_glyph_cache_unpin_page(cache, 0, next_quad.page_generation);
  assert(ta_glyph_cache_page_info(cache, 0, &page_info));
  assert(page_info.generation == next_quad.page_generation);
  assert(page_info.revision > revision);
  assert(page_info.dirty);
  assert(page_info.dirty_x == 0 && page_info.dirty_y == 0);
  assert(page_info.dirty_w == 20 && page_info.dirty_h == 20);
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.page_evictions == 1 && stats.entry_evictions == 0);
  assert(stats.evictions == 1 && stats.entries_invalidated == 4);
  assert(stats.pages_freed == 1 && stats.pages_allocated == 2);
  assert(stats.page_count == 1 && stats.page_high_water == 1);
  assert(stats.entry_count == 1 && stats.failures == 2);
}

static void test_explicit_pin(ta_MemoryArena *arena, ta_TextEngine *engine,
  ta_FontFaceId face)
{
  ta_GlyphCacheConfig config = make_config(16, 1, 20, 20);
  ta_GlyphCache *cache = ta_glyph_cache_create(arena, engine, &config);
  ta_GlyphQuad quads[4];
  ta_GlyphQuad stale_quad;
  ta_GlyphQuad next_quad;
  ta_GlyphCacheStats stats;
  uint32_t page;
  uint32_t generation;
  uint32_t index;
  assert(cache);

  ta_glyph_cache_begin_frame(cache);
  for (index = 0; index < 4; index++) {
    assert(ta_glyph_cache_get(cache, face, GLYPH_LARGE_BASE + index,
      10.0f, 2.0f, &quads[index]) == TA_TEXT_OK);
  }
  stale_quad = quads[0];
  page = stale_quad.page;
  generation = stale_quad.page_generation;
  assert(!ta_glyph_cache_pin_page(cache, page, 0));
  assert(!ta_glyph_cache_pin_page(cache, page, generation + 7));
  assert(ta_glyph_cache_pin_page(cache, page, generation));
  assert(ta_glyph_cache_pin_page(cache, page, generation));

  ta_glyph_cache_begin_frame(cache);
  assert(ta_glyph_cache_get(cache, face, GLYPH_LARGE_BASE + 4,
    10.0f, 2.0f, &next_quad) == TA_TEXT_ERROR_CAPACITY);
  assert(ta_glyph_cache_validate_quad(cache, &stale_quad));
  ta_glyph_cache_unpin_page(cache, page, generation);
  assert(ta_glyph_cache_get(cache, face, GLYPH_LARGE_BASE + 4,
    10.0f, 2.0f, &next_quad) == TA_TEXT_ERROR_CAPACITY);
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.failures == 2 && stats.evictions == 0);
  assert(ta_glyph_cache_validate_quad(cache, &stale_quad));

  ta_glyph_cache_unpin_page(cache, page, generation);
  assert(ta_glyph_cache_get(cache, face, GLYPH_LARGE_BASE + 4,
    10.0f, 2.0f, &next_quad) == TA_TEXT_OK);
  assert(!ta_glyph_cache_validate_quad(cache, &stale_quad));
  assert(ta_glyph_cache_validate_quad(cache, &next_quad));
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.page_evictions == 1 && stats.pages_freed == 1);
  assert(stats.pages_allocated == 2);
  assert(ta_glyph_cache_page_generation(cache, page) ==
    next_quad.page_generation);

  /* Stale unpins and pins are ignored, and bad input does not crash. */
  ta_glyph_cache_unpin_page(cache, page, generation);
  assert(!ta_glyph_cache_pin_page(cache, page, generation));
  assert(!ta_glyph_cache_validate_quad(cache, &stale_quad));
  ta_glyph_cache_unpin_page(cache, 99, generation);
  assert(!ta_glyph_cache_pin_page(cache, 99, generation));
}

static void test_capacity_overflow(ta_MemoryArena *arena,
  ta_TextEngine *engine, ta_FontFaceId face)
{
  ta_GlyphCacheConfig config = make_config(8, 2, 64, 64);
  ta_GlyphCache *cache = ta_glyph_cache_create(arena, engine, &config);
  ta_GlyphQuad quads[8];
  ta_GlyphQuad quad;
  ta_GlyphCacheStats stats;
  uint32_t index;
  assert(cache);

  /* All entries are pinned by the current frame, so entry overflow fails
  ** without evicting any live entry or writing into the atlas. */
  ta_glyph_cache_begin_frame(cache);
  for (index = 0; index < 8; index++) {
    assert(ta_glyph_cache_get(cache, face, GLYPH_SMALL_BASE + index,
      10.0f, 2.0f, &quads[index]) == TA_TEXT_OK);
  }
  assert(ta_glyph_cache_get(cache, face, GLYPH_SMALL_BASE + 8,
    10.0f, 2.0f, &quad) == TA_TEXT_ERROR_CAPACITY);
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.failures == 1 && stats.evictions == 0);
  assert(stats.entry_evictions == 0 && stats.entry_count == 8);
  for (index = 0; index < 8; index++) {
    assert(ta_glyph_cache_validate_quad(cache, &quads[index]));
  }

  {
    ta_GlyphCacheConfig large_config = make_config(16, 1, 20, 20);
    ta_GlyphCache *large_cache = ta_glyph_cache_create(arena, engine,
      &large_config);
    ta_GlyphQuad retained;
    uint32_t revision;
    assert(large_cache);
    ta_glyph_cache_begin_frame(large_cache);
    assert(ta_glyph_cache_get(large_cache, face, GLYPH_LARGE_BASE,
      10.0f, 2.0f, &retained) == TA_TEXT_OK);
    revision = ta_glyph_cache_page_revision(large_cache, 0);
    ta_glyph_cache_begin_frame(large_cache);
    assert(ta_glyph_cache_get(large_cache, face, GLYPH_TOO_LARGE,
      10.0f, 2.0f, &quad) == TA_TEXT_ERROR_CAPACITY);
    assert(ta_glyph_cache_query_stats(large_cache, &stats));
    assert(stats.failures == 1 && stats.evictions == 0);
    assert(stats.page_evictions == 0 && stats.pages_freed == 0);
    assert(stats.pages_allocated == 1 && stats.page_count == 1);
    assert(ta_glyph_cache_page_revision(large_cache, 0) == revision);
    assert(ta_glyph_cache_validate_quad(large_cache, &retained));
  }

  {
    ta_GlyphCacheConfig empty_config = make_config(8, 1, 20, 20);
    ta_GlyphCache *empty_cache = ta_glyph_cache_create(arena, engine,
      &empty_config);
    ta_GlyphQuad empty;
    ta_GlyphQuad invalid;
    assert(empty_cache);
    assert(ta_glyph_cache_get(empty_cache, face, GLYPH_SPACE,
      10.0f, 2.0f, &empty) == TA_TEXT_OK);
    assert(empty.page == TA_GLYPH_PAGE_NONE);
    assert(empty.width == 0 && empty.height == 0);
    assert(empty.page_generation == 0);
    assert(ta_glyph_cache_validate_quad(empty_cache, &empty));
    invalid = empty;
    invalid.width = 1;
    assert(!ta_glyph_cache_validate_quad(empty_cache, &invalid));
    invalid = empty;
    invalid.page = 0;
    assert(!ta_glyph_cache_validate_quad(empty_cache, &invalid));
    assert(ta_glyph_cache_get(empty_cache, face, GLYPH_SPACE,
      10.0f, 2.0f, &quad) == TA_TEXT_OK);
    assert(ta_glyph_cache_query_stats(empty_cache, &stats));
    assert(stats.hits == 1 && stats.misses == 1);
    assert(stats.page_count == 0 && stats.pages_allocated == 0);
    assert(stats.entry_count == 1);
  }
}

static void test_skyline_page_recycle(ta_MemoryArena *arena,
  ta_TextEngine *engine, ta_FontFaceId face)
{
  ta_GlyphCacheConfig config = make_config(64, 1, 32, 32);
  ta_GlyphCache *cache = ta_glyph_cache_create(arena, engine, &config);
  ta_GlyphQuad first_quad;
  ta_GlyphQuad quad;
  ta_GlyphCacheStats stats;
  uint32_t glyph_index;
  int result = TA_TEXT_ERROR_CAPACITY;
  assert(cache);
  assert(ta_glyph_cache_set_packer(cache, TA_GLYPH_PACK_SKYLINE));

  ta_glyph_cache_begin_frame(cache);
  for (glyph_index = 0; glyph_index < 64; glyph_index++) {
    result = ta_glyph_cache_get(cache, face,
      GLYPH_SMALL_BASE + glyph_index, 10.0f, 2.0f, &quad);
    if (glyph_index == 0) { first_quad = quad; }
    if (result != TA_TEXT_OK) { break; }
  }
  assert(result == TA_TEXT_ERROR_CAPACITY);
  assert(glyph_index > 0 && glyph_index < 64);
  assert(ta_glyph_cache_validate_quad(cache, &first_quad));
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.evictions == 0 && stats.page_evictions == 0);

  ta_glyph_cache_begin_frame(cache);
  assert(ta_glyph_cache_get(cache, face, GLYPH_SMALL_BASE + glyph_index,
    10.0f, 2.0f, &quad) == TA_TEXT_OK);
  assert(ta_glyph_cache_validate_quad(cache, &quad));
  assert(!ta_glyph_cache_validate_quad(cache, &first_quad));
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.page_evictions == 1 && stats.pages_freed == 1);
  assert(stats.pages_allocated == 2 && stats.page_count == 1);
}

static void test_churn_reuse(ta_MemoryArena *arena, ta_TextEngine *engine,
  ta_FontFaceId face)
{
  ta_GlyphCacheConfig config = make_config(64, 2, 32, 32);
  ta_GlyphCache *cache = ta_glyph_cache_create(arena, engine, &config);
  ta_GlyphQuad stable_first[4];
  ta_GlyphQuad frame_quads[8];
  ta_GlyphCacheStats stats;
  uint32_t stable_page;
  uint32_t stable_generation;
  uint32_t frame_index;
  uint32_t index;
  assert(cache);

  for (frame_index = 0; frame_index < 300; frame_index++) {
    ta_glyph_cache_begin_frame(cache);
    for (index = 0; index < 4; index++) {
      assert(ta_glyph_cache_get(cache, face, GLYPH_STABLE_BASE + index,
        10.0f, 2.0f, &frame_quads[index]) == TA_TEXT_OK);
      assert(ta_glyph_cache_validate_quad(cache, &frame_quads[index]));
    }
    for (index = 0; index < 4; index++) {
      uint32_t churn_glyph = GLYPH_CHURN_BASE +
        ((frame_index * 4u + index) % 300u);
      assert(ta_glyph_cache_get(cache, face, churn_glyph,
        10.0f, 2.0f, &frame_quads[4 + index]) == TA_TEXT_OK);
      assert(ta_glyph_cache_validate_quad(cache, &frame_quads[4 + index]));
    }
    if (frame_index == 0) {
      for (index = 0; index < 4; index++) {
        stable_first[index] = frame_quads[index];
      }
      stable_page = stable_first[0].page;
      stable_generation = stable_first[0].page_generation;
    } else {
      for (index = 0; index < 4; index++) {
        assert(frame_quads[index].page == stable_page);
        assert(frame_quads[index].page_generation == stable_generation);
        assert(memcmp(&frame_quads[index], &stable_first[index],
          sizeof(frame_quads[index])) == 0);
      }
    }
    assert(ta_glyph_cache_page_count(cache) <= 2);
  }
  assert(ta_glyph_cache_validate_quad(cache, &stable_first[0]));
  assert(ta_glyph_cache_query_stats(cache, &stats));
  assert(stats.failures == 0);
  assert(stats.page_count == 2 && stats.page_high_water == 2);
  assert(stats.entry_count <= 64 && stats.entry_high_water <= 64);
  assert(stats.page_evictions > 0);
  assert(stats.pages_freed == stats.page_evictions);
  assert(stats.pages_allocated == stats.pages_freed + stats.page_count);
  assert(stats.evictions == stats.page_evictions + stats.entry_evictions);
  assert(stats.entries_invalidated > 0);
  assert(stats.hits > 0 && stats.misses > 0);
  assert(stats.hits + stats.misses == 300u * 8u);
  assert(ta_glyph_cache_page_generation(cache, stable_page) ==
    stable_generation);
}

int main(void) {
  static _Alignas(16) unsigned char memory[4 * 1024 * 1024];
  ta_MemoryArena arena;
  ta_TextBackend backend;
  ta_TextBackendVTable vtable;
  ta_TextEngineConfig engine_config;
  ta_TextEngine *engine;
  ta_FontDesc font_description;
  ta_FontFaceId face;
  ta_GlyphCacheStats stats;
  ta_GlyphCacheConfig check_config;

  memset(&mock, 0, sizeof(mock));
  memset(&vtable, 0, sizeof(vtable));
  vtable.name = "mock";
  vtable.create_face = mock_create_face;
  vtable.destroy_face = mock_destroy_face;
  vtable.metrics = mock_metrics;
  vtable.shape = mock_shape;
  vtable.rasterize = mock_rasterize;
  backend.vt = &vtable;
  backend.user = &mock;

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  memset(&engine_config, 0, sizeof(engine_config));
  engine_config.layout_capacity = 1;
  engine_config.glyphs_per_layout = 8;
  engine_config.lines_per_layout = 4;
  engine_config.styles_per_layout = 2;
  engine_config.text_bytes_per_layout = 32;
  engine_config.face_capacity = 2;
  engine = ta_text_engine_create(&arena, &backend, &engine_config);
  assert(engine);
  memset(&font_description, 0, sizeof(font_description));
  font_description.family = "mock";
  face = ta_text_face_create(engine, &font_description);
  assert(face);

  check_config = make_config(16, 1, 20, 20);
  assert(ta_glyph_cache_memory_required(&check_config) > 0);
  assert(ta_glyph_cache_memory_required(&check_config) <=
    ta_arena_remaining(&arena));

  test_lru_order(&arena, engine, face);
  test_frame_pinning_and_generation(&arena, engine, face);
  test_explicit_pin(&arena, engine, face);
  test_capacity_overflow(&arena, engine, face);
  test_skyline_page_recycle(&arena, engine, face);
  test_churn_reuse(&arena, engine, face);

  assert(ta_glyph_cache_query_stats(NULL, &stats) == 0);
  assert(!ta_glyph_cache_stats(NULL));
  assert(ta_glyph_cache_page_count(NULL) == 0);
  assert(ta_glyph_cache_validate_quad(NULL, NULL) == 0);

  printf("glyph cache eviction ok: rasterized=%u arena_peak=%zu\n",
    mock.raster_count, ta_arena_peak(&arena));
  ta_text_engine_destroy(engine);
  return 0;
}
