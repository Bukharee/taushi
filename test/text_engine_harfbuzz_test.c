#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "taushi_glyph_cache.h"
#include "taushi_text.h"
#include "taushi_text_harfbuzz.h"

#define FONT_PATH "/System/Library/Fonts/Supplemental/Arial.ttf"

static unsigned char *read_file(const char *path, size_t *out_size) {
  FILE *file;
  long size;
  unsigned char *data;
  file = fopen(path, "rb");
  assert(file);
  assert(fseek(file, 0, SEEK_END) == 0);
  size = ftell(file);
  assert(size > 0);
  assert(fseek(file, 0, SEEK_SET) == 0);
  data = (unsigned char*) malloc((size_t) size);
  assert(data);
  assert(fread(data, 1, (size_t) size, file) == (size_t) size);
  assert(fclose(file) == 0);
  *out_size = (size_t) size;
  return data;
}

int main(void) {
  static _Alignas(16) unsigned char arena_memory[8 * 1024 * 1024];
  ta_MemoryArena arena;
  ta_TextBackend *backend;
  ta_TextEngineConfig engine_config;
  ta_GlyphCacheConfig cache_config;
  ta_TextEngine *engine;
  ta_GlyphCache *cache;
  ta_FontDesc font_desc;
  ta_FontFaceId face;
  ta_TextStyle style;
  ta_TextLayoutDesc desc;
  ta_TextLayoutId id;
  const ta_TextLayout *layout;
  ta_GlyphQuad quad;
  ta_GlyphPageInfo page;
  unsigned char *font_data;
  size_t font_size;

  assert(ta_arena_init(&arena, arena_memory, sizeof(arena_memory)));
  backend = ta_text_harfbuzz_backend_create(&arena);
  assert(backend);

  engine_config.layout_capacity = 8;
  engine_config.glyphs_per_layout = 256;
  engine_config.lines_per_layout = 32;
  engine_config.styles_per_layout = 4;
  engine_config.text_bytes_per_layout = 512;
  engine_config.face_capacity = 4;
  engine = ta_text_engine_create(&arena, backend, &engine_config);
  assert(engine);

  font_data = read_file(FONT_PATH, &font_size);
  memset(&font_desc, 0, sizeof(font_desc));
  font_desc.data = font_data;
  font_desc.data_size = font_size;
  font_desc.face_index = 0;
  font_desc.weight = TA_FONT_WEIGHT_NORMAL;
  font_desc.width = TA_FONT_WIDTH_NORMAL;
  face = ta_text_face_create(engine, &font_desc);
  assert(face);
  style = ta_text_style_default(face, 13.0f);

  memset(&desc, 0, sizeof(desc));
  desc.text = "hello world";
  desc.length = 11;
  desc.base_style = style;
  desc.constraints = ta_text_constraints_default();
  ta_text_engine_begin_frame(engine);
  id = ta_text_layout_get(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);
  layout = ta_text_layout_ptr(engine, id);
  assert(layout);
  assert(layout->glyph_count == 11);
  assert(layout->line_count == 1);
  assert(layout->width > 40.0f && layout->width < 100.0f);
  assert(layout->height > 10.0f && layout->height < 30.0f);
  assert(layout->glyphs[0].glyph != 0);

  desc.constraints.max_width = layout->width * 0.55f;
  desc.constraints.wrap = TA_TEXT_WRAP_WORD;
  ta_text_engine_begin_frame(engine);
  id = ta_text_layout_get(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);
  layout = ta_text_layout_ptr(engine, id);
  assert(layout->line_count == 2);
  assert(layout->width <= desc.constraints.max_width);

  cache_config.glyph_capacity = 256;
  cache_config.page_capacity = 2;
  cache_config.page_width = 512;
  cache_config.page_height = 512;
  cache_config.scratch_pixels = 256 * 256;
  cache = ta_glyph_cache_create(&arena, engine, &cache_config);
  assert(cache);
  assert(ta_glyph_cache_get(cache, face, layout->glyphs[0].glyph, 13.0f,
    2.0f, &quad) == TA_TEXT_OK);
  assert(quad.page == 0);
  assert(quad.width > 0 && quad.height > 0);
  assert(quad.advance > 0.0f);
  assert(quad.u1 > quad.u0 && quad.v1 > quad.v0);
  assert(ta_glyph_cache_page_info(cache, 0, &page));
  assert(page.revision > 1);
  assert(page.dirty);
  assert(page.dirty_w > 0 && page.dirty_h > 0);

  printf("text engine + harfbuzz ok: glyphs=%u lines=%u width=%.2f cache=%ux%u\n",
    layout->glyph_count, layout->line_count, layout->width,
    quad.width, quad.height);
  ta_text_engine_destroy(engine);
  ta_text_harfbuzz_backend_destroy(backend);
  free(font_data);
  return 0;
}
