#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "taushi_glyph_cache.h"
#include "taushi_text.h"
#include "taushi_text_backend.h"

typedef struct {
  float unit;
} MockFace;

typedef struct {
  MockFace faces[4];
  int face_count;
} MockBackend;

static MockBackend mock;

static int mock_create_face(void *user, const ta_FontDesc *desc,
  void **out_face)
{
  MockBackend *b = (MockBackend*) user;
  MockFace *face;
  (void) desc;
  if (b->face_count >= 4) { return TA_TEXT_ERROR_CAPACITY; }
  face = &b->faces[b->face_count++];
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
  const ta_GlyphRasterDesc *desc, ta_GlyphBitmap *out)
{
  uint32_t w = 4, h = 6;
  uint32_t row, col;
  (void) user;
  (void) face;
  if (desc->glyph == 0x1F600u) {
    out->width = 4;
    out->height = 3;
    out->pitch = 16;
    out->bearing_x = 0;
    out->bearing_y = 3;
    out->advance = 5.0f;
    out->format = TA_GLYPH_FORMAT_RGBA8;
    if ((size_t) out->pitch * out->height > out->pixel_capacity ||
        !out->pixels) {
      return TA_TEXT_ERROR_OVERFLOW;
    }
    for (row = 0; row < out->height; row++) {
      for (col = 0; col < out->width; col++) {
        unsigned char *pixel = out->pixels + row * out->pitch + col * 4;
        pixel[0] = (unsigned char) (10 + col);
        pixel[1] = (unsigned char) (20 + row);
        pixel[2] = 30;
        pixel[3] = 255;
      }
    }
    return TA_TEXT_OK;
  }
  if (desc->glyph == ' ') { w = 0; h = 0; }
  else if (desc->glyph == 'B') { w = 8; h = 8; }
  else if (desc->glyph == 'C') { w = 8; h = 8; }
  else if (desc->glyph == 'D') { w = 8; h = 8; }
  else if (desc->glyph == 'E') { w = 8; h = 8; }
  else if (desc->glyph == 'X') { w = 20; h = 20; }
  out->width = w;
  out->height = h;
  out->pitch = w;
  out->bearing_x = 1;
  out->bearing_y = (int32_t) h;
  out->advance = (float) w + 2.0f;
  out->format = TA_GLYPH_FORMAT_A8;
  if (w == 0 || h == 0) { return TA_TEXT_OK; }
  if ((size_t) out->pitch * h > out->pixel_capacity) {
    return TA_TEXT_ERROR_OVERFLOW;
  }
  for (row = 0; row < h; row++) {
    for (col = 0; col < w; col++) {
      out->pixels[(size_t) row * out->pitch + col] =
        (unsigned char) (desc->glyph + row + col);
    }
  }
  return TA_TEXT_OK;
}

int main(void) {
  static _Alignas(16) unsigned char memory[2 * 1024 * 1024];
  ta_MemoryArena arena;
  ta_TextBackend backend;
  ta_TextBackendVTable vt;
  ta_TextEngineConfig engine_config;
  ta_GlyphCacheConfig cache_config;
  ta_TextEngine *engine;
  ta_GlyphCache *cache;
  ta_FontDesc font_desc;
  ta_FontFaceId face;
  ta_GlyphQuad a, a2, b, c, d, e, space, x;
  ta_GlyphPageInfo info;
  uint32_t page0_revision;

  memset(&mock, 0, sizeof(mock));
  memset(&vt, 0, sizeof(vt));
  vt.name = "mock";
  vt.create_face = mock_create_face;
  vt.destroy_face = mock_destroy_face;
  vt.metrics = mock_metrics;
  vt.shape = mock_shape;
  vt.rasterize = mock_rasterize;
  backend.vt = &vt;
  backend.user = &mock;

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  engine_config.layout_capacity = 1;
  engine_config.glyphs_per_layout = 8;
  engine_config.lines_per_layout = 4;
  engine_config.styles_per_layout = 2;
  engine_config.text_bytes_per_layout = 32;
  engine_config.face_capacity = 2;
  engine = ta_text_engine_create(&arena, &backend, &engine_config);
  assert(engine);
  memset(&font_desc, 0, sizeof(font_desc));
  font_desc.family = "mock";
  face = ta_text_face_create(engine, &font_desc);
  assert(face);

  cache_config.glyph_capacity = 16;
  cache_config.page_capacity = 2;
  cache_config.page_width = 20;
  cache_config.page_height = 20;
  cache_config.scratch_pixels = 64 * 64;
  assert(ta_glyph_cache_memory_required(&cache_config) <= sizeof(memory));
  cache = ta_glyph_cache_create(&arena, engine, &cache_config);
  assert(cache);

  assert(ta_glyph_cache_get(cache, face, 'A', 10.0f, 2.0f, &a) ==
    TA_TEXT_OK);
  assert(a.page == 0);
  assert(a.width == 4 && a.height == 6);
  assert(a.u0 == 1.0f / 20.0f && a.v0 == 1.0f / 20.0f);
  assert(a.u1 == 5.0f / 20.0f && a.v1 == 7.0f / 20.0f);
  assert(a.bearing_x == 1 && a.bearing_y == 6);
  assert(a.advance == 6.0f);
  assert(ta_glyph_cache_page_count(cache) == 1);
  page0_revision = ta_glyph_cache_page_revision(cache, 0);
  assert(page0_revision == 2);
  assert(ta_glyph_cache_page_info(cache, 0, &info));
  assert(info.dirty && info.dirty_x == 1 && info.dirty_y == 1 &&
    info.dirty_w == 4 && info.dirty_h == 6);
  assert(info.pixels[1 * info.pitch + 1] == (unsigned char) ('A' + 0 + 0));
  assert(info.pixels[2 * info.pitch + 2] == (unsigned char) ('A' + 1 + 1));

  assert(ta_glyph_cache_get(cache, face, 'A', 10.0f, 2.0f, &a2) ==
    TA_TEXT_OK);
  assert(memcmp(&a, &a2, sizeof(a)) == 0);
  assert(ta_glyph_cache_stats(cache)->hits == 1);

  ta_glyph_cache_page_clean(cache, 0);
  assert(ta_glyph_cache_get(cache, face, 'B', 10.0f, 2.0f, &b) ==
    TA_TEXT_OK);
  assert(b.page == 0);
  assert(b.u0 == 6.0f / 20.0f && b.v0 == 1.0f / 20.0f);
  assert(ta_glyph_cache_page_revision(cache, 0) == page0_revision + 1);
  assert(ta_glyph_cache_page_info(cache, 0, &info));
  assert(info.dirty_x == 6 && info.dirty_y == 1 &&
    info.dirty_w == 8 && info.dirty_h == 8);

  assert(ta_glyph_cache_get(cache, face, 'C', 10.0f, 2.0f, &c) ==
    TA_TEXT_OK);
  assert(c.page == 0 && c.v0 == 10.0f / 20.0f);
  assert(ta_glyph_cache_get(cache, face, 'D', 10.0f, 2.0f, &d) ==
    TA_TEXT_OK);
  assert(d.page == 0 && d.u0 == 10.0f / 20.0f);
  assert(ta_glyph_cache_get(cache, face, 'E', 10.0f, 2.0f, &e) ==
    TA_TEXT_OK);
  assert(e.page == 1);
  assert(ta_glyph_cache_page_count(cache) == 2);

  assert(ta_glyph_cache_get(cache, face, ' ', 10.0f, 2.0f, &space) ==
    TA_TEXT_OK);
  assert(space.page == TA_GLYPH_PAGE_NONE);
  assert(space.width == 0 && space.height == 0);
  assert(space.advance == 2.0f);

  assert(ta_glyph_cache_get(cache, face, 'X', 10.0f, 2.0f, &x) ==
    TA_TEXT_ERROR_CAPACITY);
  assert(ta_glyph_cache_last_error(cache) == TA_TEXT_ERROR_CAPACITY);

  {
    ta_GlyphCacheConfig small = cache_config;
    ta_GlyphCache *small_cache;
    ta_GlyphQuad q;
    small.scratch_pixels = 16;
    small_cache = ta_glyph_cache_create(&arena, engine, &small);
    assert(small_cache);
    assert(ta_glyph_cache_get(small_cache, face, 'A', 10.0f, 2.0f, &q) ==
      TA_TEXT_ERROR_OVERFLOW);
    assert(ta_glyph_cache_last_error(small_cache) == TA_TEXT_ERROR_OVERFLOW);
  }

  {
    ta_GlyphCache *skyline_cache;
    ta_GlyphQuad quads[5];
    int index, other;
    skyline_cache = ta_glyph_cache_create(&arena, engine, &cache_config);
    assert(skyline_cache);
    assert(ta_glyph_cache_set_packer(skyline_cache,
      TA_GLYPH_PACK_SKYLINE));
    assert(!ta_glyph_cache_set_packer(skyline_cache, 99));
    for (index = 0; index < 5; index++) {
      assert(ta_glyph_cache_get(skyline_cache, face, 'A' + index, 10.0f,
        2.0f, &quads[index]) == TA_TEXT_OK);
    }
    for (index = 0; index < 5; index++) {
      for (other = index + 1; other < 5; other++) {
        if (quads[index].page != quads[other].page) { continue; }
        assert(quads[index].u1 <= quads[other].u0 ||
          quads[other].u1 <= quads[index].u0 ||
          quads[index].v1 <= quads[other].v0 ||
          quads[other].v1 <= quads[index].v0);
      }
    }
  }

  {
    /* Subpixel phases are separate cache entries with distinct atlas quads. */
    ta_GlyphCache *phase_cache;
    ta_GlyphQuad p0, p1, p2, p1_again;
    phase_cache = ta_glyph_cache_create(&arena, engine, &cache_config);
    assert(phase_cache);
    assert(ta_glyph_cache_get_subpixel(phase_cache, face, 'A', 10.0f, 2.0f,
      0, 0, &p0) == TA_TEXT_OK);
    assert(ta_glyph_cache_get_subpixel(phase_cache, face, 'A', 10.0f, 2.0f,
      1, 0, &p1) == TA_TEXT_OK);
    assert(p0.u0 != p1.u0 || p0.v0 != p1.v0);
    assert(ta_glyph_cache_get_subpixel(phase_cache, face, 'A', 10.0f, 2.0f,
      0, 2, &p2) == TA_TEXT_OK);
    assert(p2.u0 != p0.u0 || p2.v0 != p0.v0);
    assert(ta_glyph_cache_get(phase_cache, face, 'A', 10.0f, 2.0f,
      &p1_again) == TA_TEXT_OK);
    assert(memcmp(&p0, &p1_again, sizeof(p0)) == 0);
    assert(ta_glyph_cache_stats(phase_cache)->misses == 3);
    assert(ta_glyph_cache_stats(phase_cache)->hits == 1);
  }

  {
    /* A full atlas protects pages written this frame, then recycles the
    ** least-recently-used page on a later frame and reuses its space. */
    ta_GlyphCacheConfig evict_config = cache_config;
    ta_GlyphCache *evict_cache;
    ta_GlyphQuad q;
    uint32_t revision_before;
    evict_config.page_capacity = 1;
    evict_cache = ta_glyph_cache_create(&arena, engine, &evict_config);
    assert(evict_cache);
    ta_glyph_cache_begin_frame(evict_cache);
    assert(ta_glyph_cache_get(evict_cache, face, 'B', 10.0f, 2.0f, &q) ==
      TA_TEXT_OK);
    assert(ta_glyph_cache_get(evict_cache, face, 'C', 10.0f, 2.0f, &q) ==
      TA_TEXT_OK);
    assert(ta_glyph_cache_get(evict_cache, face, 'D', 10.0f, 2.0f, &q) ==
      TA_TEXT_OK);
    assert(ta_glyph_cache_get(evict_cache, face, 'E', 10.0f, 2.0f, &q) ==
      TA_TEXT_OK);
    revision_before = ta_glyph_cache_page_revision(evict_cache, 0);
    assert(ta_glyph_cache_get(evict_cache, face, 'F', 10.0f, 2.0f, &q) ==
      TA_TEXT_ERROR_CAPACITY);
    assert(ta_glyph_cache_stats(evict_cache)->evictions == 0);
    /* A page hit early in a frame protects that page from reuse later in
    ** the same frame, even when a new glyph does not fit. */
    ta_glyph_cache_begin_frame(evict_cache);
    assert(ta_glyph_cache_get(evict_cache, face, 'B', 10.0f, 2.0f, &q) ==
      TA_TEXT_OK);
    assert(ta_glyph_cache_get(evict_cache, face, 'F', 10.0f, 2.0f, &q) ==
      TA_TEXT_ERROR_CAPACITY);
    assert(ta_glyph_cache_stats(evict_cache)->evictions == 0);
    assert(ta_glyph_cache_page_revision(evict_cache, 0) == revision_before);
    ta_glyph_cache_begin_frame(evict_cache);
    assert(ta_glyph_cache_get(evict_cache, face, 'F', 10.0f, 2.0f, &q) ==
      TA_TEXT_OK);
    assert(ta_glyph_cache_stats(evict_cache)->evictions > 0);
    assert(ta_glyph_cache_page_revision(evict_cache, 0) > revision_before);
    assert(ta_glyph_cache_page_info(evict_cache, 0, &info));
    assert(info.dirty && info.dirty_x == 0 && info.dirty_y == 0 &&
      info.dirty_w == (int32_t) evict_config.page_width &&
      info.dirty_h == (int32_t) evict_config.page_height);
  }

  {
    /* Color glyphs use separate RGBA8 pages and never alias A8 masks. */
    ta_GlyphCache *color_cache;
    ta_GlyphQuad mono, color, color_again;
    ta_GlyphPageInfo mono_info, color_info;
    color_cache = ta_glyph_cache_create(&arena, engine, &cache_config);
    assert(color_cache);
    assert(ta_glyph_cache_get(color_cache, face, 'A', 10.0f, 2.0f,
      &mono) == TA_TEXT_OK);
    assert(mono.format == TA_GLYPH_FORMAT_A8);
    assert(ta_glyph_cache_get(color_cache, face, 0x1F600u, 10.0f, 2.0f,
      &color) == TA_TEXT_OK);
    assert(color.format == TA_GLYPH_FORMAT_RGBA8);
    assert(color.page != mono.page);
    assert(color.width == 4 && color.height == 3);
    assert(color.u1 > color.u0 && color.v1 > color.v0);
    assert(ta_glyph_cache_page_count(color_cache) == 2);
    assert(ta_glyph_cache_page_info(color_cache, mono.page, &mono_info));
    assert(ta_glyph_cache_page_info(color_cache, color.page, &color_info));
    assert(mono_info.format == TA_GLYPH_FORMAT_A8);
    assert(mono_info.pitch == 20);
    assert(color_info.format == TA_GLYPH_FORMAT_RGBA8);
    assert(color_info.pitch == 80);
    {
      int px = (int) ((color.u0 + color.u1) * 0.5f * 20.0f);
      int py = (int) ((color.v0 + color.v1) * 0.5f * 20.0f);
      const unsigned char *pixel = color_info.pixels +
        (size_t) py * color_info.pitch + (size_t) px * 4;
      assert(pixel[0] >= 10 && pixel[0] < 14);
      assert(pixel[1] >= 20 && pixel[1] < 23);
      assert(pixel[2] == 30 && pixel[3] == 255);
    }
    assert(ta_glyph_cache_get(color_cache, face, 0x1F600u, 10.0f, 2.0f,
      &color_again) == TA_TEXT_OK);
    assert(memcmp(&color, &color_again, sizeof(color)) == 0);
    assert(ta_glyph_cache_stats(color_cache)->hits == 1);
  }

  printf("glyph cache ok: hits=%u misses=%u pages=%u entries=%u peak=%zu\n",
    ta_glyph_cache_stats(cache)->hits,
    ta_glyph_cache_stats(cache)->misses,
    ta_glyph_cache_stats(cache)->page_count,
    ta_glyph_cache_stats(cache)->entry_count,
    ta_arena_peak(&arena));
  ta_text_engine_destroy(engine);
  return 0;
}
