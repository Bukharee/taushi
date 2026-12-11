/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "taushi_memory.h"
#include "taushi_text_backend.h"
#include "taushi_text_harfbuzz.h"

#define FONT_PATH "/System/Library/Fonts/Supplemental/Arial.ttf"
#define TEST_SIZE 13.0f
#define TEST_SCALE 2.0f

static unsigned char *read_file(const char *path, size_t *out_size) {
  FILE *file;
  long size;
  size_t read;
  unsigned char *data;

  file = fopen(path, "rb");
  assert(file);
  assert(fseek(file, 0, SEEK_END) == 0);
  size = ftell(file);
  assert(size > 0);
  assert(fseek(file, 0, SEEK_SET) == 0);
  data = (unsigned char *) malloc((size_t) size);
  assert(data);
  read = fread(data, 1, (size_t) size, file);
  assert(read == (size_t) size);
  assert(fclose(file) == 0);
  *out_size = (size_t) size;
  return data;
}

static ta_ShapedGlyph *shape_allocate(ta_TextBackend *backend, void *face,
  const char *text, uint32_t length, uint32_t script, uint32_t language,
  uint32_t *out_count, float *out_advance)
{
  ta_TextRun run;
  ta_ShapedGlyph *glyphs;
  uint32_t required = 0;
  float advance = 0.0f;
  int result;

  memset(&run, 0, sizeof(run));
  run.text = text;
  run.length = length;
  run.style = ta_text_style_default(0, TEST_SIZE);
  run.script = script;
  run.language = language;

  /* An undersized probe reports the required glyph count. */
  result = backend->vt->shape(backend->user, face, &run, NULL, 0,
    &required, &advance);
  if (length == 0) {
    assert(result == TA_TEXT_OK);
    assert(required == 0);
    assert(advance == 0.0f);
    *out_count = 0;
    *out_advance = 0.0f;
    return NULL;
  }

  assert(result == TA_TEXT_ERROR_OVERFLOW);
  assert(required > 0);
  glyphs = (ta_ShapedGlyph *) malloc((size_t) required * sizeof(*glyphs));
  assert(glyphs);
  memset(glyphs, 0, (size_t) required * sizeof(*glyphs));

  result = backend->vt->shape(backend->user, face, &run, glyphs, required,
    out_count, out_advance);
  assert(result == TA_TEXT_OK);
  assert(*out_count == required);
  return glyphs;
}

static uint64_t coverage_sum(const uint8_t *pixels, size_t count) {
  uint64_t sum = 0;
  size_t i;
  for (i = 0; i < count; i++) { sum += pixels[i]; }
  return sum;
}

static int rasterize_call(ta_TextBackend *backend, void *face,
  uint32_t glyph, ta_GlyphBitmap *bitmap, uint8_t *pixels,
  uint32_t capacity)
{
  ta_GlyphRasterDesc desc;
  memset(&desc, 0, sizeof(desc));
  desc.glyph = glyph;
  desc.size = TEST_SIZE;
  desc.scale = TEST_SCALE;

  memset(bitmap, 0, sizeof(*bitmap));
  bitmap->pixels = pixels;
  bitmap->pixel_capacity = capacity;
  return backend->vt->rasterize(backend->user, face, &desc, bitmap);
}

int main(void) {
  unsigned char *font_data;
  size_t font_size;
  unsigned char *arena_memory;
  const size_t arena_size = 1024u * 1024u;
  ta_MemoryArena arena;
  ta_TextBackend *backend;
  ta_FontDesc desc;
  void *face = NULL;
  ta_FontMetrics metrics;
  const char *hello = "hello world";
  uint32_t hello_length = (uint32_t) strlen(hello);
  ta_ShapedGlyph *hello_glyphs;
  uint32_t hello_count = 0;
  uint32_t required = 0;
  float hello_advance = 0.0f;
  uint32_t i;
  int result;

  font_data = read_file(FONT_PATH, &font_size);
  arena_memory = (unsigned char *) malloc(arena_size);
  assert(arena_memory);
  assert(ta_arena_init(&arena, arena_memory, arena_size));

  backend = ta_text_harfbuzz_backend_create(&arena);
  assert(backend);
  assert(backend->vt);
  assert(backend->user);

  memset(&desc, 0, sizeof(desc));
  desc.family = "Arial";
  desc.data = font_data;
  desc.data_size = font_size;
  desc.face_index = 0;
  desc.weight = 400;
  desc.width = 100;
  desc.slant = TA_FONT_SLANT_UPRIGHT;

  /* Missing font bytes must be rejected. */
  {
    ta_FontDesc bad = desc;
    void *bad_face = (void *) 1;
    bad.data = NULL;
    assert(backend->vt->create_face(backend->user, &bad, &bad_face) ==
      TA_TEXT_ERROR_INVALID);
    assert(bad_face == NULL);
  }

  result = backend->vt->create_face(backend->user, &desc, &face);
  assert(result == TA_TEXT_OK);
  assert(face);

  memset(&metrics, 0, sizeof(metrics));
  result = backend->vt->metrics(backend->user, face, TEST_SIZE, &metrics);
  assert(result == TA_TEXT_OK);
  assert(metrics.ascent > 0.0f);
  assert(metrics.descent > 0.0f);
  printf("metrics: ascent=%.3f descent=%.3f leading=%.3f gap=%.3f "
    "x=%.3f cap=%.3f\n", (double) metrics.ascent,
    (double) metrics.descent, (double) metrics.leading,
    (double) metrics.line_gap, (double) metrics.x_height,
    (double) metrics.cap_height);

  /* Empty text succeeds without glyphs. */
  {
    ta_ShapedGlyph *empty = shape_allocate(backend, face, NULL, 0, 0, 0,
      &required, &hello_advance);
    assert(empty == NULL);
    assert(required == 0);
    assert(hello_advance == 0.0f);
  }

  hello_glyphs = shape_allocate(backend, face, hello, hello_length, 0, 0,
    &hello_count, &hello_advance);
  assert(hello_glyphs);
  assert(hello_count > 0);
  assert(hello_advance > 0.0f);
  for (i = 0; i < hello_count; i++) {
    assert(hello_glyphs[i].advance_x > 0.0f);
    assert(hello_glyphs[i].cluster < hello_length);
  }
  printf("shaped \"%s\": glyphs=%u advance=%.3f\n", hello, hello_count,
    (double) hello_advance);

  /* A non-null output array that is one glyph too small still overflows. */
  {
    uint32_t count = 0;
    float advance = 0.0f;
    ta_TextRun run;
    memset(&run, 0, sizeof(run));
    run.text = hello;
    run.length = hello_length;
    run.style = ta_text_style_default(0, TEST_SIZE);
    assert(hello_count > 1);
    result = backend->vt->shape(backend->user, face, &run, hello_glyphs,
      hello_count - 1, &count, &advance);
    assert(result == TA_TEXT_ERROR_OVERFLOW);
    assert(count == hello_count);
  }
  free(hello_glyphs);

  /* Rasterize 'H' at 13pt * 2x. */
  {
    ta_ShapedGlyph *h_glyphs;
    uint32_t h_count = 0;
    float h_advance = 0.0f;
    uint32_t glyph;
    ta_GlyphBitmap bitmap;
    uint32_t width;
    uint32_t height;
    size_t pixel_count;
    uint8_t *pixels;
    uint8_t tiny[4] = { 0, 0, 0, 0 };

    h_glyphs = shape_allocate(backend, face, "H", 1, 0, 0, &h_count,
      &h_advance);
    assert(h_glyphs);
    assert(h_count > 0);
    assert(h_advance > 0.0f);
    glyph = h_glyphs[0].glyph;
    free(h_glyphs);

    result = rasterize_call(backend, face, glyph, &bitmap, NULL, 0);
    assert(result == TA_TEXT_ERROR_OVERFLOW);
    width = bitmap.width;
    height = bitmap.height;
    assert(width > 0);
    assert(height > 0);
    assert(bitmap.pitch == width);
    assert(bitmap.format == TA_GLYPH_FORMAT_A8);
    pixel_count = (size_t) width * (size_t) height;
    assert(pixel_count > 4);

    /* Too-small buffer: dimensions are still reported, buffer untouched. */
    result = rasterize_call(backend, face, glyph, &bitmap, tiny, 4);
    assert(result == TA_TEXT_ERROR_OVERFLOW);
    assert(bitmap.width == width);
    assert(bitmap.height == height);
    assert(bitmap.pitch == width);
    for (i = 0; i < 4; i++) { assert(tiny[i] == 0); }

    /* Exact buffer plus guard bytes: success and no write past capacity. */
    pixels = (uint8_t *) malloc(pixel_count + 32);
    assert(pixels);
    memset(pixels, 0xAB, pixel_count + 32);
    result = rasterize_call(backend, face, glyph, &bitmap, pixels,
      width * height);
    assert(result == TA_TEXT_OK);
    assert(bitmap.width == width);
    assert(bitmap.height == height);
    assert(bitmap.pitch == width);
    assert(bitmap.advance > 0.0f);
    assert(coverage_sum(pixels, pixel_count) > 0);
    for (i = 0; i < 32; i++) {
      assert(pixels[pixel_count + i] == 0xAB);
    }
    printf("raster H: %ux%u pixel_sum=%llu advance=%.3f\n", width, height,
      (unsigned long long) coverage_sum(pixels, pixel_count),
      (double) bitmap.advance);
    free(pixels);
  }

  /* Whitespace has an advance but an empty bitmap. */
  {
    ta_ShapedGlyph *space_glyphs;
    uint32_t space_count = 0;
    float space_advance = 0.0f;
    ta_GlyphBitmap bitmap;

    space_glyphs = shape_allocate(backend, face, " ", 1, 0, 0, &space_count,
      &space_advance);
    assert(space_glyphs);
    assert(space_count == 1);
    assert(space_advance > 0.0f);

    result = rasterize_call(backend, face, space_glyphs[0].glyph, &bitmap,
      NULL, 0);
    assert(result == TA_TEXT_OK);
    assert(bitmap.width == 0);
    assert(bitmap.height == 0);
    assert(bitmap.pitch == 0);
    assert(bitmap.advance > 0.0f);
    free(space_glyphs);
  }

  /* Non-ASCII clusters must remain UTF-8 byte offsets. "éa" is 3 bytes;
  ** the 'a' begins at byte 2 (code-point index 1). The explicit script and
  ** language also exercise the nonzero tag path. */
  {
    const char *unicode_text = "\xC3\xA9" "a";
    uint32_t unicode_length = (uint32_t) strlen(unicode_text);
    ta_ShapedGlyph *unicode_glyphs;
    uint32_t unicode_count = 0;
    float unicode_advance = 0.0f;

    assert(unicode_length == 3);
    unicode_glyphs = shape_allocate(backend, face, unicode_text,
      unicode_length, 0x4C61746Eu /* Latn */, 0x656E0000u /* en */,
      &unicode_count, &unicode_advance);
    assert(unicode_glyphs);
    assert(unicode_count >= 2);
    assert(unicode_glyphs[0].cluster == 0);
    assert(unicode_glyphs[unicode_count - 1].cluster == 2);
    assert(unicode_advance > 0.0f);
    for (i = 0; i < unicode_count; i++) {
      assert(unicode_glyphs[i].cluster < unicode_length);
    }
    printf("shaped UTF-8: glyphs=%u clusters=%u..%u advance=%.3f\n",
      unicode_count, unicode_glyphs[0].cluster,
      unicode_glyphs[unicode_count - 1].cluster, (double) unicode_advance);
    free(unicode_glyphs);
  }

  backend->vt->destroy_face(backend->user, face);
  face = NULL;
  ta_text_harfbuzz_backend_destroy(backend);
  assert(backend->vt == NULL);
  assert(backend->user == NULL);

  free(font_data);
  free(arena_memory);
  printf("harfbuzz text ok\n");
  return 0;
}
