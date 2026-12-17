#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "taushi.h"
#include "taushi_cpu.h"
#include "taushi_glyph_cache.h"
#include "taushi_memory.h"
#include "taushi_text.h"
#include "taushi_text_ui.h"
#include "taushi_utf8.h"

typedef struct {
  int kind;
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
  if (b->face_count >= 4) { return TA_TEXT_ERROR_CAPACITY; }
  face = &b->faces[b->face_count++];
  face->kind = desc->family && strcmp(desc->family, "fallback") == 0 ? 1 : 0;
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

static int mock_shape(void *user, void *face_pointer, const ta_TextRun *run,
  ta_ShapedGlyph *glyphs, uint32_t glyph_capacity, uint32_t *glyph_count,
  float *advance_x)
{
  MockFace *face = (MockFace*) face_pointer;
  size_t offset = 0;
  uint32_t count = 0;
  float width = 0.0f;
  (void) user;
  while (offset < run->length) {
    ta_Utf8Codepoint cp;
    if (!ta_utf8_decode(run->text, run->length, offset, &cp)) {
      return TA_TEXT_ERROR_INVALID;
    }
    if (glyphs && count < glyph_capacity) {
      ta_ShapedGlyph *g = &glyphs[count];
      if (face->kind == 0 && cp.codepoint == 0x1F600) {
        g->glyph = 0;
      } else {
        g->glyph = cp.codepoint;
      }
      g->cluster = (uint32_t) offset;
      g->advance_x = 6.0f;
      g->advance_y = 0.0f;
      g->offset_x = 0.0f;
      g->offset_y = 0.0f;
    }
    count++;
    width += 6.0f;
    offset += cp.size;
  }
  *glyph_count = count;
  *advance_x = width;
  if (count > glyph_capacity) { return TA_TEXT_ERROR_OVERFLOW; }
  return TA_TEXT_OK;
}

static int mock_rasterize(void *user, void *face, const ta_GlyphRasterDesc *desc,
  ta_GlyphBitmap *out)
{
  uint32_t row;
  uint32_t col;
  (void) user;
  (void) face;
  if (desc->glyph == 0x1F600u) {
    out->width = 4;
    out->height = 4;
    out->pitch = 16;
    out->bearing_x = 0;
    out->bearing_y = 4;
    out->advance = 6.0f * desc->scale;
    out->format = TA_GLYPH_FORMAT_RGBA8;
    if ((size_t) out->pitch * out->height > out->pixel_capacity ||
        !out->pixels) {
      return TA_TEXT_ERROR_OVERFLOW;
    }
    for (row = 0; row < 4; row++) {
      for (col = 0; col < 4; col++) {
        unsigned char *pixel = out->pixels + row * out->pitch + col * 4;
        pixel[0] = 255;
        pixel[1] = 180;
        pixel[2] = 0;
        pixel[3] = 255;
      }
    }
    return TA_TEXT_OK;
  }
  out->width = 6;
  out->height = 8;
  out->pitch = 6;
  out->bearing_x = 0;
  out->bearing_y = 8;
  out->advance = 6.0f * desc->scale;
  out->format = TA_GLYPH_FORMAT_A8;
  if ((size_t) out->pitch * out->height > out->pixel_capacity ||
      !out->pixels) {
    return TA_TEXT_ERROR_OVERFLOW;
  }
  for (row = 0; row < out->height; row++) {
    for (col = 0; col < out->width; col++) {
      out->pixels[row * out->pitch + col] = 200;
    }
  }
  return TA_TEXT_OK;
}

static ta_TextUi *ui;

static int text_width(ta_Font font, const char *text, int length) {
  (void) font;
  return ta_text_ui_width(ui, text, length);
}

static int text_height(ta_Font font) {
  (void) font;
  return ta_text_ui_height(ui);
}

int main(void) {
  static _Alignas(16) unsigned char arena_memory[4 * 1024 * 1024];
  static _Alignas(16) unsigned char context_memory[2 * 1024 * 1024];
  static unsigned pixels[160 * 64];
  static ta_CacheTile tiles[32];
  ta_MemoryArena arena;
  ta_MemoryArena context_arena;
  ta_CpuBackend cpu;
  ta_Backend *backend;
  ta_TextBackend text_backend;
  ta_TextBackendVTable vt;
  ta_TextEngineConfig engine_config;
  ta_GlyphCacheConfig cache_config;
  ta_TextUiConfig ui_config;
  ta_TextEngine *engine;
  ta_GlyphCache *cache;
  ta_Context *ctx;
  ta_FontDesc font_desc;
  ta_FontFaceId primary;
  ta_FontFaceId fallback;
  ta_Frame frame;
  ta_PaintStats stats;
  uint32_t pages;
  uint32_t i;
  int colored = 0;
  int tinted = 0;

  memset(&mock, 0, sizeof(mock));
  memset(&vt, 0, sizeof(vt));
  vt.name = "mock";
  vt.create_face = mock_create_face;
  vt.destroy_face = mock_destroy_face;
  vt.metrics = mock_metrics;
  vt.shape = mock_shape;
  vt.rasterize = mock_rasterize;
  text_backend.vt = &vt;
  text_backend.user = &mock;

  assert(ta_arena_init(&arena, arena_memory, sizeof(arena_memory)));
  assert(ta_arena_init(&context_arena, context_memory,
    sizeof(context_memory)));
  assert(ta_cpu_backend_init(&cpu, pixels, 160, 64, 32, tiles, 32));
  backend = ta_cpu_backend(&cpu);

  memset(&engine_config, 0, sizeof(engine_config));
  engine_config.layout_capacity = 8;
  engine_config.glyphs_per_layout = 128;
  engine_config.lines_per_layout = 8;
  engine_config.styles_per_layout = 2;
  engine_config.text_bytes_per_layout = 128;
  engine_config.face_capacity = 2;
  engine = ta_text_engine_create(&arena, &text_backend, &engine_config);
  assert(engine);

  memset(&font_desc, 0, sizeof(font_desc));
  font_desc.family = "primary";
  primary = ta_text_face_create(engine, &font_desc);
  assert(primary);
  font_desc.family = "fallback";
  fallback = ta_text_face_create(engine, &font_desc);
  assert(fallback);
  assert(ta_text_engine_set_fallbacks(engine, &fallback, 1) == TA_TEXT_OK);

  memset(&cache_config, 0, sizeof(cache_config));
  cache_config.glyph_capacity = 64;
  cache_config.page_capacity = 2;
  cache_config.color_page_capacity = 1;
  cache_config.page_width = 128;
  cache_config.page_height = 128;
  cache_config.scratch_pixels = 256;
  cache = ta_glyph_cache_create(&arena, engine, &cache_config);
  assert(cache);

  memset(&ui_config, 0, sizeof(ui_config));
  ui_config.backend = backend;
  ui_config.engine = engine;
  ui_config.glyphs = cache;
  ui_config.face = primary;
  ui_config.size = 10.0f;
  ui_config.scale = 1.0f;
  ui_config.page_capacity = 3;
  ui = ta_text_ui_create(&arena, &ui_config);
  assert(ui);
  assert(ta_text_ui_prewarm_ascii(ui));
  assert(ta_text_ui_last_error(ui) == TA_TEXT_OK);

  ctx = ta_context_create(&context_arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;
  ctx->text = ta_text_ui_service(ui);

  ta_text_ui_begin_frame(ui);
  ta_begin(ctx);
  ta_draw_rect(ctx, ta_rect(0, 0, 160, 64), ta_color(0, 0, 0, 255));
  ta_draw_text(ctx, NULL, "A\xF0\x9F\x98\x80", -1, ta_vec2(4, 4),
    ta_color(0, 0, 255, 255));
  ta_end(ctx);
  ta_get_frame(ctx, &frame);
  assert(frame.glyph_count == 2);
  assert(backend->vt->submit(backend, &frame, &stats) >= 0);
  assert(ta_text_ui_last_error(ui) == TA_TEXT_OK);

  pages = ta_glyph_cache_page_count(cache);
  assert(pages == 2);
  {
    ta_GlyphPageInfo info;
    assert(ta_glyph_cache_page_info(cache, 0, &info));
    assert(info.format == TA_GLYPH_FORMAT_A8);
    assert(ta_glyph_cache_page_info(cache, 1, &info));
    assert(info.format == TA_GLYPH_FORMAT_RGBA8);
  }
  for (i = 0; i < 160u * 64u; i++) {
    unsigned packed = pixels[i];
    unsigned rgb = packed & 0x00ffffffu;
    if (rgb == 0x00ffb400u) { colored++; }
    if ((rgb & 0x00ffff00u) == 0 && (rgb & 0x000000ffu) != 0) {
      tinted++;
    }
  }
  /* The emoji quad keeps its own orange color while the A8 'A' is tinted
  ** blue by the draw color. */
  assert(colored >= 8);
  assert(tinted >= 4);

  printf("text ui mock ok: pages=%u colored=%d tinted=%d\n", pages, colored,
    tinted);
  ta_text_ui_destroy(ui);
  ta_text_engine_destroy(engine);
  return 0;
}
