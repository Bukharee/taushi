#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "taushi.h"
#include "taushi_cpu.h"
#include "taushi_glyph_cache.h"
#include "taushi_memory.h"
#include "taushi_text.h"
#include "taushi_text_harfbuzz.h"
#include "taushi_text_ui.h"

#define FONT_PATH "/System/Library/Fonts/Supplemental/Arial.ttf"

static ta_TextUi *ui;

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

static int text_width(ta_Font font, const char *text, int length) {
  (void) font;
  return ta_text_ui_width(ui, text, length);
}

static int text_height(ta_Font font) {
  (void) font;
  return ta_text_ui_height(ui);
}

int main(void) {
  static _Alignas(16) unsigned char arena_memory[8 * 1024 * 1024];
  static _Alignas(16) unsigned char context_memory[2 * 1024 * 1024];
  static unsigned pixels[320 * 96];
  static ta_CacheTile tiles[64];
  ta_MemoryArena arena;
  ta_MemoryArena context_arena;
  ta_CpuBackend cpu;
  ta_Backend *backend;
  ta_TextBackend *text_backend;
  ta_TextEngineConfig engine_config;
  ta_GlyphCacheConfig cache_config;
  ta_TextUiConfig ui_config;
  ta_TextEngine *engine;
  ta_GlyphCache *cache;
  ta_Context *ctx;
  ta_FontDesc font_desc;
  ta_FontFaceId face;
  ta_Frame frame;
  ta_PaintStats stats;
  unsigned char *font_data;
  size_t font_size;
  int w1, w2, lit, i;

  assert(ta_arena_init(&arena, arena_memory, sizeof(arena_memory)));
  assert(ta_arena_init(&context_arena, context_memory,
    sizeof(context_memory)));
  assert(ta_cpu_backend_init(&cpu, pixels, 320, 96, 32, tiles, 64));
  backend = ta_cpu_backend(&cpu);

  text_backend = ta_text_harfbuzz_backend_create(&arena);
  assert(text_backend);
  engine_config.layout_capacity = 64;
  engine_config.glyphs_per_layout = 256;
  engine_config.lines_per_layout = 16;
  engine_config.styles_per_layout = 2;
  engine_config.text_bytes_per_layout = 512;
  engine_config.face_capacity = 2;
  engine = ta_text_engine_create(&arena, text_backend, &engine_config);
  assert(engine);
  font_data = read_file(FONT_PATH, &font_size);
  memset(&font_desc, 0, sizeof(font_desc));
  font_desc.data = font_data;
  font_desc.data_size = font_size;
  font_desc.weight = TA_FONT_WEIGHT_NORMAL;
  font_desc.width = TA_FONT_WIDTH_NORMAL;
  face = ta_text_face_create(engine, &font_desc);
  assert(face);

  cache_config.glyph_capacity = 512;
  cache_config.page_capacity = 2;
  cache_config.page_width = 256;
  cache_config.page_height = 256;
  cache_config.scratch_pixels = 128 * 128;
  cache = ta_glyph_cache_create(&arena, engine, &cache_config);
  assert(cache);

  memset(&ui_config, 0, sizeof(ui_config));
  ui_config.backend = backend;
  ui_config.engine = engine;
  ui_config.glyphs = cache;
  ui_config.face = face;
  ui_config.size = 13.0f;
  ui_config.scale = 1.0f;
  ui_config.page_capacity = 2;
  ui = ta_text_ui_create(&arena, &ui_config);
  assert(ui);
  assert(ta_text_ui_height(ui) > 0);
  assert(ta_text_ui_prewarm_ascii(ui));
  w1 = ta_text_ui_width(ui, "i", -1);
  w2 = ta_text_ui_width(ui, "Hello, world!", -1);
  assert(w1 > 0 && w2 > w1);

  ctx = ta_context_create(&context_arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;
  ctx->text = ta_text_ui_service(ui);

  ta_text_ui_begin_frame(ui);
  ta_begin(ctx);
  ta_draw_rect(ctx, ta_rect(0, 0, 320, 96), ta_color(0, 0, 0, 255));
  ta_draw_text(ctx, NULL, "Hello, world!", -1, ta_vec2(4, 4),
    ta_color(255, 255, 255, 255));
  ta_end(ctx);
  ta_get_frame(ctx, &frame);
  assert(frame.glyph_count > 0);
  assert(backend->vt->submit(backend, &frame, &stats) >= 0);

  lit = 0;
  for (i = 0; i < 320 * 96; i++) {
    if ((pixels[i] & 0x00ffffffu) != 0) { lit++; }
  }
  assert(lit > 100);
  assert(ta_text_ui_last_error(ui) == TA_TEXT_OK);
  assert(ta_glyph_cache_stats(cache)->hits > 0);

  /* A glyph that was not prewarmed forces a page revision and a retired
  ** texture, exercising the mid-frame atlas update path. */
  ta_text_ui_begin_frame(ui);
  ta_begin(ctx);
  ta_draw_rect(ctx, ta_rect(0, 0, 320, 96), ta_color(0, 0, 0, 255));
  ta_draw_text(ctx, NULL, "\xc3\xa9", -1, ta_vec2(4, 4),
    ta_color(255, 255, 255, 255));
  ta_end(ctx);
  ta_get_frame(ctx, &frame);
  assert(frame.glyph_count > 0);
  assert(backend->vt->submit(backend, &frame, &stats) >= 0);
  assert(ta_text_ui_last_error(ui) == TA_TEXT_OK);
  lit = 0;
  for (i = 0; i < 320 * 96; i++) {
    if ((pixels[i] & 0x00ffffffu) != 0) { lit++; }
  }
  assert(lit > 10);

  printf("text ui ok: width=%d height=%d glyphs=%u lit=%d pages=%u\n",
    w2, ta_text_ui_height(ui), frame.glyph_count, lit,
    ta_glyph_cache_page_count(cache));

  ta_text_ui_destroy(ui);
  ta_text_engine_destroy(engine);
  ta_text_harfbuzz_backend_destroy(text_backend);
  free(font_data);
  return 0;
}
