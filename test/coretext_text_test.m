/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#import <Cocoa/Cocoa.h>
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "taushi_memory.h"
#include "taushi_text_backend.h"
#include "taushi_text_coretext.h"

static int shape_text(ta_TextBackend *backend, void *face,
  const char *text, uint32_t length, float size, ta_ShapedGlyph *glyphs,
  uint32_t glyph_capacity, uint32_t *glyph_count, float *advance_x)
{
  ta_TextRun run;
  memset(&run, 0, sizeof(run));
  run.text = text;
  run.length = length;
  run.style = ta_text_style_default(0, size);
  return backend->vt->shape(backend->user, face, &run, glyphs,
    glyph_capacity, glyph_count, advance_x);
}


static int utf8_boundary(const char *text, uint32_t length, uint32_t offset) {
  if (offset > length) { return 0; }
  if (offset == 0 || offset == length) { return 1; }
  return ((unsigned char) text[offset] & 0xC0u) != 0x80u;
}


static int has_cluster(const ta_ShapedGlyph *glyphs, uint32_t count,
  uint32_t cluster)
{
  uint32_t i;
  for (i = 0; i < count; i++) {
    if (glyphs[i].cluster == cluster) { return 1; }
  }
  return 0;
}


static void assert_clusters_sensible(const char *text, uint32_t length,
  const ta_ShapedGlyph *glyphs, uint32_t count)
{
  uint32_t previous = 0;
  uint32_t i;

  assert(count > 0);
  assert(glyphs[0].cluster == 0);
  for (i = 0; i < count; i++) {
    assert(glyphs[i].cluster <= length);
    assert(utf8_boundary(text, length, glyphs[i].cluster));
    assert(glyphs[i].cluster >= previous);
    previous = glyphs[i].cluster;
  }
}


static int check_raster_overflow(const ta_TextBackendVTable *vt, void *user,
  void *face, const ta_GlyphRasterDesc *desc, uint32_t expected_width,
  uint32_t expected_height, uint32_t expected_pitch)
{
  unsigned char tiny[16];
  ta_GlyphBitmap bitmap;
  uint32_t i;

  memset(tiny, 0xA5, sizeof(tiny));
  memset(&bitmap, 0, sizeof(bitmap));
  bitmap.pixels = tiny;
  bitmap.pixel_capacity = (uint32_t) sizeof(tiny);
  assert(vt->rasterize(user, face, desc, &bitmap) == TA_TEXT_ERROR_OVERFLOW);
  assert(bitmap.width == expected_width);
  assert(bitmap.height == expected_height);
  assert(bitmap.pitch == expected_pitch);
  for (i = 0; i < (uint32_t) sizeof(tiny); i++) {
    assert(tiny[i] == 0xA5);
  }
  return 1;
}


int main(void) {
  @autoreleasepool {
    static _Alignas(16) unsigned char arena_memory[4 * 1024 * 1024];
    static _Alignas(16) unsigned char pixels[128 * 128];
    ta_MemoryArena arena;
    ta_TextBackend *backend;
    ta_FontDesc desc;
    ta_FontDesc default_desc;
    ta_FontMetrics metrics;
    ta_FontMetrics metrics_small;
    ta_ShapedGlyph glyphs[64];
    ta_ShapedGlyph small[64];
    ta_ShapedGlyph h_glyphs[4];
    ta_ShapedGlyph space_glyphs[4];
    ta_GlyphRasterDesc raster;
    ta_GlyphBitmap bitmap;
    ta_GlyphBitmap exact;
    ta_GlyphBitmap blank;
    void *face = NULL;
    void *default_face = NULL;
    uint32_t count;
    uint32_t required;
    uint32_t i;
    float advance;
    uint64_t covered;
    size_t arena_pos_before;
    const char *accent = "A\xc3\xa9";
    const char *reversed = "\xc3\xa9" "A";
    const char *emoji = "A\xf0\x9f\x98\x80" "B";
    const char *cjk = "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e";

    assert(ta_arena_init(&arena, arena_memory, sizeof(arena_memory)));
    assert(ta_text_coretext_backend_create(NULL) == NULL);
    {
      _Alignas(16) unsigned char tiny_memory[16];
      ta_MemoryArena tiny;
      assert(ta_arena_init(&tiny, tiny_memory, sizeof(tiny_memory)));
      assert(ta_text_coretext_backend_create(&tiny) == NULL);
      assert(ta_arena_pos(&tiny) == 0);
    }
    backend = ta_text_coretext_backend_create(&arena);
    assert(backend);
    assert(backend->vt && backend->user);

    memset(&desc, 0, sizeof(desc));
    desc.weight = TA_FONT_WEIGHT_NORMAL;
    desc.width = TA_FONT_WIDTH_NORMAL;
    desc.slant = TA_FONT_SLANT_UPRIGHT;
    desc.flags = TA_FONT_FLAG_SYSTEM_UI;
    assert(backend->vt->create_face(backend->user, &desc, &face) ==
      TA_TEXT_OK);
    assert(face);

    /* A NULL family without the system UI flag must use a system default. */
    memset(&default_desc, 0, sizeof(default_desc));
    default_desc.weight = TA_FONT_WEIGHT_NORMAL;
    default_desc.width = TA_FONT_WIDTH_NORMAL;
    default_desc.slant = TA_FONT_SLANT_UPRIGHT;
    assert(backend->vt->create_face(backend->user, &default_desc,
      &default_face) == TA_TEXT_OK);
    assert(default_face);

    assert(backend->vt->metrics(backend->user, face, 24.0f, &metrics) ==
      TA_TEXT_OK);
    assert(metrics.ascent > 0.0f);
    assert(metrics.descent >= 0.0f);
    assert(metrics.leading >= 0.0f);
    assert(metrics.line_gap >= 0.0f);
    assert(metrics.x_height > 0.0f);
    assert(metrics.cap_height > 0.0f);
    assert(metrics.cap_height >= metrics.x_height);
    assert(backend->vt->metrics(backend->user, face, 12.0f,
      &metrics_small) == TA_TEXT_OK);
    assert(metrics_small.ascent > 0.0f);
    assert(metrics.ascent > metrics_small.ascent);

    /* ASCII shaping. */
    count = 0;
    advance = 0.0f;
    arena_pos_before = ta_arena_pos(&arena);
    assert(shape_text(backend, face, "hello world", 11, 24.0f, glyphs,
      64, &count, &advance) == TA_TEXT_OK);
    assert(ta_arena_pos(&arena) == arena_pos_before);
    assert(count > 0);
    assert(advance > 0.0f);
    assert_clusters_sensible("hello world", 11, glyphs, count);
    assert(has_cluster(glyphs, count, 10));

    /* UTF-8 byte clusters, not UTF-16 or code-point indices. */
    count = 0;
    advance = 0.0f;
    assert(shape_text(backend, face, accent, 3, 24.0f, glyphs, 64, &count,
      &advance) == TA_TEXT_OK);
    assert(count >= 2);
    assert_clusters_sensible(accent, 3, glyphs, count);
    assert(has_cluster(glyphs, count, 1));

    count = 0;
    advance = 0.0f;
    assert(shape_text(backend, face, reversed, 3, 24.0f, glyphs, 64, &count,
      &advance) == TA_TEXT_OK);
    assert(count >= 2);
    assert_clusters_sensible(reversed, 3, glyphs, count);
    assert(has_cluster(glyphs, count, 2));

    /* The emoji needs a surrogate pair in UTF-16; its cluster is byte 1. */
    count = 0;
    advance = 0.0f;
    assert(shape_text(backend, face, emoji, 6, 24.0f, glyphs, 64, &count,
      &advance) == TA_TEXT_OK);
    assert(count >= 3);
    assert_clusters_sensible(emoji, 6, glyphs, count);
    assert(has_cluster(glyphs, count, 1));
    assert(has_cluster(glyphs, count, 5));

    count = 0;
    advance = 0.0f;
    assert(shape_text(backend, face, cjk, 9, 24.0f, glyphs, 64, &count,
      &advance) == TA_TEXT_OK);
    assert(count >= 3);
    assert_clusters_sensible(cjk, 9, glyphs, count);
    assert(has_cluster(glyphs, count, 0));
    assert(has_cluster(glyphs, count, 3));
    assert(has_cluster(glyphs, count, 6));

    /* Empty runs succeed without touching glyph storage. */
    count = 123;
    advance = 123.0f;
    assert(shape_text(backend, face, "", 0, 24.0f, NULL, 0, &count,
      &advance) == TA_TEXT_OK);
    assert(count == 0);
    assert(advance == 0.0f);

    /* Required-count overflow must not write to the caller's array. */
    count = 0;
    advance = 0.0f;
    arena_pos_before = ta_arena_pos(&arena);
    assert(shape_text(backend, face, "hello world", 11, 24.0f, NULL, 0,
      &count, &advance) == TA_TEXT_ERROR_OVERFLOW);
    assert(ta_arena_pos(&arena) == arena_pos_before);
    required = count;
    assert(required > 1);

    memset(small, 0xCD, sizeof(small));
    count = 0;
    advance = 0.0f;
    assert(shape_text(backend, face, "hello world", 11, 24.0f, small,
      required - 1, &count, &advance) == TA_TEXT_ERROR_OVERFLOW);
    assert(count == required);
    for (i = 0; i < 64; i++) {
      assert(small[i].glyph == 0xCDCDCDCDu);
    }

    count = 0;
    advance = 0.0f;
    assert(shape_text(backend, face, "hello world", 11, 24.0f, glyphs,
      required, &count, &advance) == TA_TEXT_OK);
    assert(count == required);

    /* Rasterize H at 24 points * 2 device pixels per point. */
    count = 0;
    advance = 0.0f;
    assert(shape_text(backend, face, "H", 1, 24.0f, h_glyphs, 4, &count,
      &advance) == TA_TEXT_OK);
    assert(count >= 1);

    memset(&raster, 0, sizeof(raster));
    raster.glyph = h_glyphs[0].glyph;
    raster.size = 24.0f;
    raster.scale = 2.0f;
    memset(&bitmap, 0, sizeof(bitmap));
    bitmap.pixels = pixels;
    bitmap.pixel_capacity = (uint32_t) sizeof(pixels);
    assert(backend->vt->rasterize(backend->user, face, &raster, &bitmap) ==
      TA_TEXT_OK);
    assert(bitmap.format == TA_GLYPH_FORMAT_A8);
    assert(bitmap.width > 0);
    assert(bitmap.height > 0);
    assert(bitmap.pitch >= bitmap.width);
    assert((uint64_t) bitmap.pitch * (uint64_t) bitmap.height <=
      sizeof(pixels));
    assert(bitmap.advance > 0.0f);
    assert(bitmap.bearing_y > 0);

    covered = 0;
    for (i = 0; i < bitmap.height; i++) {
      uint32_t x;
      for (x = 0; x < bitmap.width; x++) {
        if (pixels[(size_t) i * bitmap.pitch + x] != 0) { covered++; }
      }
    }
    assert(covered > 0);

    /* An exact-fit buffer must not be overrun by one byte. */
    {
      size_t exact_bytes = (size_t) bitmap.pitch * bitmap.height;
      assert(exact_bytes < sizeof(pixels));
      pixels[exact_bytes] = 0x5A;
      memset(&exact, 0, sizeof(exact));
      exact.pixels = pixels;
      exact.pixel_capacity = (uint32_t) exact_bytes;
      assert(backend->vt->rasterize(backend->user, face, &raster, &exact) ==
        TA_TEXT_OK);
      assert(exact.width == bitmap.width);
      assert(exact.height == bitmap.height);
      assert(exact.pitch == bitmap.pitch);
      assert(pixels[exact_bytes] == 0x5A);
    }

    assert(check_raster_overflow(backend->vt, backend->user, face, &raster,
      bitmap.width, bitmap.height, bitmap.pitch));

    /* Whitespace: no bitmap, but the advance stays usable. */
    count = 0;
    advance = 0.0f;
    assert(shape_text(backend, face, " ", 1, 24.0f, space_glyphs, 4, &count,
      &advance) == TA_TEXT_OK);
    assert(count >= 1);
    memset(&blank, 0, sizeof(blank));
    raster.glyph = space_glyphs[0].glyph;
    assert(backend->vt->rasterize(backend->user, face, &raster, &blank) ==
      TA_TEXT_OK);
    assert(blank.width == 0);
    assert(blank.height == 0);
    assert(blank.pitch == 0);
    assert(blank.advance > 0.0f);
    assert(blank.format == TA_GLYPH_FORMAT_A8);

    printf("coretext backend ok: hello=%u advance=%.2f metrics=%.2f/%.2f/"
      "%.2f/%.2f H=%ux%u covered=%llu\n", required, bitmap.advance,
      metrics.ascent, metrics.descent, metrics.x_height,
      metrics.cap_height, bitmap.width, bitmap.height,
      (unsigned long long) covered);

    backend->vt->destroy_face(backend->user, default_face);
    backend->vt->destroy_face(backend->user, face);
    ta_text_coretext_backend_destroy(backend);
  }
  return 0;
}
