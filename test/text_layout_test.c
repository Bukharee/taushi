#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "taushi_text.h"
#include "taushi_text_backend.h"
#include "taushi_utf8.h"

typedef struct {
  float unit;
  int kind;
} MockFace;

typedef struct {
  MockFace faces[8];
  int face_count;
  int destroyed;
} MockBackend;

static MockBackend mock;

static int mock_create_face(void *user, const ta_FontDesc *desc,
  void **out_face)
{
  MockBackend *b = (MockBackend*) user;
  MockFace *face;
  if (b->face_count >= (int) (sizeof(b->faces) / sizeof(b->faces[0]))) {
    return TA_TEXT_ERROR_CAPACITY;
  }
  face = &b->faces[b->face_count++];
  face->unit = 6.0f;
  face->kind = 0;
  if (desc->family && strcmp(desc->family, "wide") == 0) {
    face->unit = 10.0f;
  } else if (desc->family && strcmp(desc->family, "fallback1") == 0) {
    face->kind = 1;
  } else if (desc->family && strcmp(desc->family, "fallback2") == 0) {
    face->kind = 2;
  } else if (desc->family && strcmp(desc->family, "empty") == 0) {
    face->kind = 3;
  }
  *out_face = face;
  return TA_TEXT_OK;
}

static void mock_destroy_face(void *user, void *face) {
  MockBackend *b = (MockBackend*) user;
  (void) face;
  b->destroyed++;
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

static int mock_shape(void *user, void *face_ptr, const ta_TextRun *run,
  ta_ShapedGlyph *glyphs, uint32_t glyph_capacity, uint32_t *glyph_count,
  float *advance_x)
{
  MockBackend *b = (MockBackend*) user;
  MockFace *face = (MockFace*) face_ptr;
  size_t offset = 0;
  uint32_t count = 0;
  float width = 0.0f;
  float advance = face->unit * run->style.size / 10.0f;
  (void) b;
  while (offset < run->length) {
    ta_Utf8Codepoint cp;
    if (!ta_utf8_decode(run->text, run->length, offset, &cp)) {
      return TA_TEXT_ERROR_INVALID;
    }
    if (glyphs && count < glyph_capacity) {
      ta_ShapedGlyph *g = &glyphs[count];
      if (face->kind == 0 && cp.codepoint == 0x2603) {
        g->glyph = 0;
      } else if (face->kind == 1) {
        g->glyph = 0x1000u + cp.codepoint;
      } else if (face->kind == 2) {
        g->glyph = 0x2000u + cp.codepoint;
      } else if (face->kind == 3) {
        g->glyph = 0;
      } else {
        g->glyph = cp.codepoint;
      }
      g->cluster = (uint32_t) offset;
      g->advance_x = advance;
      g->advance_y = 0.0f;
      g->offset_x = 0.0f;
      g->offset_y = 0.0f;
    }
    count++;
    width += advance;
    offset += cp.size;
  }
  *glyph_count = count;
  *advance_x = width;
  if (count > glyph_capacity) { return TA_TEXT_ERROR_OVERFLOW; }
  return TA_TEXT_OK;
}

static int mock_rasterize(void *user, void *face,
  const ta_GlyphRasterDesc *desc, ta_GlyphBitmap *out)
{
  (void) user;
  (void) face;
  (void) desc;
  (void) out;
  return TA_TEXT_ERROR_BACKEND;
}

static ta_TextStyle style_for(ta_FontFaceId face, float size) {
  return ta_text_style_default(face, size);
}

static ta_TextLayoutId get_layout(ta_TextEngine *engine,
  ta_TextLayoutDesc *desc)
{
  ta_text_engine_begin_frame(engine);
  return ta_text_layout_get(engine, desc);
}

static ta_TextLayoutDesc desc_for(const char *text, ta_TextStyle style) {
  ta_TextLayoutDesc desc;
  memset(&desc, 0, sizeof(desc));
  desc.text = text;
  desc.length = (uint32_t) strlen(text);
  desc.base_style = style;
  desc.constraints = ta_text_constraints_default();
  return desc;
}

int main(void) {
  static _Alignas(16) unsigned char memory[4 * 1024 * 1024];
  ta_MemoryArena arena;
  ta_TextBackend backend;
  ta_TextBackendVTable vt;
  ta_TextEngineConfig config;
  ta_TextEngine *engine;
  ta_FontDesc font_desc;
  ta_FontFaceId normal, wide, fallback1, fallback2;
  ta_TextStyle base;
  ta_TextLayoutDesc desc;
  ta_TextLayoutId id, id2, ids[4];
  const ta_TextLayout *layout;
  char long_text[81];
  size_t arena_before;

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

  config.layout_capacity = 4;
  config.glyphs_per_layout = 64;
  config.lines_per_layout = 16;
  config.styles_per_layout = 4;
  config.text_bytes_per_layout = 128;
  config.face_capacity = 4;

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  assert(ta_text_engine_memory_required(&config) <= sizeof(memory));
  engine = ta_text_engine_create(&arena, &backend, &config);
  assert(engine);

  memset(&font_desc, 0, sizeof(font_desc));
  font_desc.family = "normal";
  font_desc.weight = TA_FONT_WEIGHT_NORMAL;
  font_desc.width = TA_FONT_WIDTH_NORMAL;
  normal = ta_text_face_create(engine, &font_desc);
  assert(normal != TA_FONT_FACE_NONE);
  font_desc.family = "wide";
  wide = ta_text_face_create(engine, &font_desc);
  assert(wide != TA_FONT_FACE_NONE);
  font_desc.family = "fallback1";
  fallback1 = ta_text_face_create(engine, &font_desc);
  assert(fallback1 != TA_FONT_FACE_NONE);
  font_desc.family = "fallback2";
  fallback2 = ta_text_face_create(engine, &font_desc);
  assert(fallback2 != TA_FONT_FACE_NONE);

  base = style_for(normal, 10.0f);
  arena_before = ta_arena_pos(&arena);

  desc = desc_for("hello", base);
  id = get_layout(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);
  assert(ta_arena_pos(&arena) == arena_before);
  layout = ta_text_layout_ptr(engine, id);
  assert(layout);
  assert(layout->glyph_count == 5);
  assert(layout->line_count == 1);
  assert(layout->width == 30.0f);
  assert(layout->height == 10.0f);
  assert(layout->lines[0].baseline == 8.0f);
  assert(layout->glyphs[4].x == 24.0f);
  assert(ta_text_engine_last_error(engine) == TA_TEXT_OK);
  {
    ta_TextCaret caret;
    assert(ta_text_layout_caret(layout, 0, &caret) == TA_TEXT_OK);
    assert(caret.cluster == 0 && caret.line == 0 && caret.x == 0.0f);
    assert(ta_text_layout_caret(layout, 6, &caret) == TA_TEXT_OK);
    assert(caret.cluster == 5 && caret.x == 30.0f);
    assert(ta_text_layout_hit_test(layout, 1.0f, 1.0f, &caret) ==
      TA_TEXT_OK);
    assert(caret.cluster == 0 && caret.x == 0.0f);
    assert(ta_text_layout_hit_test(layout, 4.0f, 1.0f, &caret) ==
      TA_TEXT_OK);
    assert(caret.cluster == 1 && caret.x == 6.0f);
  }

  id2 = get_layout(engine, &desc);
  assert(id2 == id);
  assert(ta_text_engine_stats(engine)->layouts_cached == 1);
  assert(ta_arena_pos(&arena) == arena_before);

  desc = desc_for("hello world", base);
  desc.constraints.max_width = 35.0f;
  desc.constraints.wrap = TA_TEXT_WRAP_WORD;
  id = get_layout(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);
  layout = ta_text_layout_ptr(engine, id);
  assert(layout->line_count == 2);
  assert(layout->glyph_count == 10);
  assert(layout->width == 30.0f);
  assert(layout->height == 20.0f);
  assert(layout->lines[0].width == 30.0f);
  assert(layout->lines[1].width == 30.0f);
  assert(layout->lines[0].first_cluster == 0);
  assert(layout->lines[1].first_cluster == 6);
  {
    ta_TextCaret caret;
    assert(ta_text_layout_hit_test(layout, 1.0f, 15.0f, &caret) ==
      TA_TEXT_OK);
    assert(caret.line == 1 && caret.cluster == 6);
    assert(ta_text_layout_caret(layout, 6, &caret) == TA_TEXT_OK);
    assert(caret.line == 1 && caret.x == 0.0f);
  }

  desc = desc_for("a\nbb", base);
  id = get_layout(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);
  layout = ta_text_layout_ptr(engine, id);
  assert(layout->line_count == 2);
  assert(layout->height == 20.0f);
  assert(layout->lines[0].width == 6.0f);
  assert(layout->lines[1].width == 12.0f);
  {
    ta_TextCaret caret;
    assert(ta_text_layout_hit_test(layout, 100.0f, 5.0f, &caret) ==
      TA_TEXT_OK);
    assert(caret.line == 0 && caret.cluster == 1);
    assert(ta_text_layout_caret(layout, 1, &caret) == TA_TEXT_OK);
    assert(caret.line == 0 && caret.x == 6.0f && caret.cluster == 1);
    assert(ta_text_layout_caret(layout, 2, &caret) == TA_TEXT_OK);
    assert(caret.line == 1 && caret.x == 0.0f && caret.cluster == 2);
  }

  desc = desc_for("a\n\nb", base);
  id = get_layout(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);
  layout = ta_text_layout_ptr(engine, id);
  assert(layout->line_count == 3);
  {
    ta_TextCaret caret;
    ta_TextCaret round;
    assert(ta_text_layout_caret(layout, 2, &caret) == TA_TEXT_OK);
    assert(caret.line == 1 && caret.x == 0.0f && caret.cluster == 2);
    assert(ta_text_layout_hit_test(layout, 0.0f, caret.y + 1.0f, &round) ==
      TA_TEXT_OK);
    assert(round.line == 1 && round.cluster == 2);
    assert(ta_text_layout_caret(layout, 1, &caret) == TA_TEXT_OK);
    assert(caret.line == 0 && caret.x == 6.0f);
    assert(ta_text_layout_caret(layout, 3, &caret) == TA_TEXT_OK);
    assert(caret.line == 2 && caret.x == 0.0f && caret.cluster == 3);
  }

  desc = desc_for("\n", base);
  desc.constraints.line_height = 16.0f;
  id = get_layout(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);
  layout = ta_text_layout_ptr(engine, id);
  assert(layout->line_count == 2);
  assert(layout->height == 32.0f);
  assert(layout->lines[0].height == 16.0f &&
    layout->lines[1].height == 16.0f);
  desc.constraints.line_height = 0.0f;

  desc = desc_for("\n", base);
  id = get_layout(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);
  layout = ta_text_layout_ptr(engine, id);
  assert(layout->line_count == 2);
  assert(layout->glyph_count == 0);
  assert(layout->height == 20.0f);

  desc = desc_for("a", base);
  desc.constraints.max_width = 60.0f;
  desc.constraints.align = TA_TEXT_ALIGN_CENTER;
  id = get_layout(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);
  layout = ta_text_layout_ptr(engine, id);
  assert(layout->glyphs[0].x == 27.0f);
  assert(layout->lines[0].x == 27.0f);

  desc = desc_for("abc", base);
  desc.constraints.max_width = 15.0f;
  desc.constraints.wrap = TA_TEXT_WRAP_CHAR;
  id = get_layout(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);
  layout = ta_text_layout_ptr(engine, id);
  assert(layout->line_count == 2);
  assert(layout->lines[0].width == 12.0f);
  assert(layout->lines[1].width == 6.0f);

  desc = desc_for("hello world", base);
  desc.constraints.max_width = 10.0f;
  desc.constraints.wrap = TA_TEXT_WRAP_NONE;
  id = get_layout(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);
  layout = ta_text_layout_ptr(engine, id);
  assert(layout->line_count == 1);
  assert(layout->width == 66.0f);

  desc = desc_for("  hello", base);
  desc.constraints.max_width = 100.0f;
  desc.constraints.wrap = TA_TEXT_WRAP_WORD;
  id = get_layout(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);
  layout = ta_text_layout_ptr(engine, id);
  assert(layout->glyph_count == 5);
  assert(layout->width == 30.0f);

  {
    ta_TextStyle wide_style = style_for(wide, 20.0f);
    ta_TextSpan span;
    desc = desc_for("AB", base);
    span.start = 0;
    span.end = 1;
    span.style = wide_style;
    desc.spans = &span;
    desc.span_count = 1;
    id = get_layout(engine, &desc);
    assert(id != TA_TEXT_LAYOUT_NONE);
    layout = ta_text_layout_ptr(engine, id);
    assert(layout->style_count == 2);
    assert(layout->glyph_count == 2);
    assert(layout->glyphs[0].style == 1);
    assert(layout->glyphs[1].style == 0);
    assert(layout->width == 26.0f);
    assert(layout->height == 20.0f);
  }

  {
    ta_TextStyle tracking = base;
    tracking.tracking = 1.0f;
    desc = desc_for("ab", tracking);
    id = get_layout(engine, &desc);
    assert(id != TA_TEXT_LAYOUT_NONE);
    layout = ta_text_layout_ptr(engine, id);
    assert(layout->width == 14.0f);
  }

  {
    ta_TextStyle inherit;
    ta_TextSpan span;
    memset(&inherit, 0, sizeof(inherit));
    desc = desc_for("AB", base);
    span.start = 0;
    span.end = 1;
    span.style = inherit;
    desc.spans = &span;
    desc.span_count = 1;
    id = get_layout(engine, &desc);
    assert(id != TA_TEXT_LAYOUT_NONE);
    layout = ta_text_layout_ptr(engine, id);
    assert(layout->styles[1].face == normal);
    assert(layout->styles[1].size == 10.0f);
    assert(layout->width == 12.0f);
  }

  desc = desc_for("a\r\nb", base);
  id = get_layout(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);
  layout = ta_text_layout_ptr(engine, id);
  assert(layout->line_count == 2);
  assert(layout->lines[0].width == 6.0f);
  assert(layout->lines[1].width == 6.0f);

  {
    const char *text = "a\xc3\xa9";
    desc = desc_for(text, base);
    id = get_layout(engine, &desc);
    assert(id != TA_TEXT_LAYOUT_NONE);
    layout = ta_text_layout_ptr(engine, id);
    assert(layout->glyph_count == 2);
    assert(layout->glyphs[0].cluster == 0);
    assert(layout->glyphs[1].cluster == 1);
  }

  desc = desc_for("", base);
  id = get_layout(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);
  layout = ta_text_layout_ptr(engine, id);
  assert(layout->glyph_count == 0);
  assert(layout->line_count == 0);
  assert(layout->width == 0.0f && layout->height == 0.0f);
  {
    ta_TextCaret caret;
    assert(ta_text_layout_caret(layout, 0, &caret) == TA_TEXT_OK);
    assert(caret.cluster == 0 && caret.line == 0 && caret.x == 0.0f);
    assert(ta_text_layout_hit_test(layout, 5.0f, 5.0f, &caret) ==
      TA_TEXT_OK);
    assert(caret.cluster == 0 && caret.x == 0.0f);
  }

  arena_before = ta_arena_pos(&arena);
  ta_text_engine_begin_frame(engine);
  ids[0] = ta_text_layout_get(engine, &(ta_TextLayoutDesc){
    "one", 3, base, NULL, 0, ta_text_constraints_default() });
  ids[1] = ta_text_layout_get(engine, &(ta_TextLayoutDesc){
    "two", 3, base, NULL, 0, ta_text_constraints_default() });
  ids[2] = ta_text_layout_get(engine, &(ta_TextLayoutDesc){
    "three", 5, base, NULL, 0, ta_text_constraints_default() });
  ids[3] = ta_text_layout_get(engine, &(ta_TextLayoutDesc){
    "four", 4, base, NULL, 0, ta_text_constraints_default() });
  assert(ids[0] && ids[1] && ids[2] && ids[3]);
  id = ta_text_layout_get(engine, &(ta_TextLayoutDesc){
    "five", 4, base, NULL, 0, ta_text_constraints_default() });
  assert(id == TA_TEXT_LAYOUT_NONE);
  assert(ta_text_engine_last_error(engine) == TA_TEXT_ERROR_CAPACITY);
  assert(ta_arena_pos(&arena) == arena_before);

  ta_text_engine_begin_frame(engine);
  id = ta_text_layout_get(engine, &(ta_TextLayoutDesc){
    "five", 4, base, NULL, 0, ta_text_constraints_default() });
  assert(id != TA_TEXT_LAYOUT_NONE);
  {
    int alive = 0;
    int i;
    for (i = 0; i < 4; i++) {
      if (ta_text_layout_ptr(engine, ids[i])) { alive++; }
    }
    assert(alive == 3);
  }

  memset(long_text, 'x', 80);
  long_text[80] = 0;
  desc = desc_for(long_text, base);
  id = get_layout(engine, &desc);
  assert(id == TA_TEXT_LAYOUT_NONE);
  assert(ta_text_engine_last_error(engine) == TA_TEXT_ERROR_OVERFLOW);
  assert(ta_text_engine_stats(engine)->overflows > 0);

  desc = desc_for("x", base);
  desc.base_style.face = 9999;
  id = get_layout(engine, &desc);
  assert(id == TA_TEXT_LAYOUT_NONE);
  assert(ta_text_engine_last_error(engine) == TA_TEXT_ERROR_MISSING_FACE);

  desc = desc_for("\xff", base);
  id = get_layout(engine, &desc);
  assert(id == TA_TEXT_LAYOUT_NONE);
  assert(ta_text_engine_last_error(engine) == TA_TEXT_ERROR_INVALID);

  desc = desc_for("x", base);
  desc.base_style.face = normal;
  desc.base_style.size = 10.0f;
  desc.base_style.tracking = 0.0f;
  desc.base_style.line_height = 0.0f;
  desc.base_style.features = TA_TEXT_FEATURE_DEFAULT;
  id = get_layout(engine, &desc);
  assert(id != TA_TEXT_LAYOUT_NONE);

  {
    ta_FontFaceId chain[3];
    uint32_t built_before;
    assert(ta_text_engine_set_fallbacks(engine, NULL, 1) ==
      TA_TEXT_ERROR_INVALID);
    assert(ta_text_engine_set_fallbacks(engine, &fallback1, 1) ==
      TA_TEXT_OK);
    assert(ta_text_engine_fallback_count(engine) == 1);
    assert(ta_text_engine_fallback_at(engine, 0) == fallback1);
    assert(ta_text_engine_fallback_at(engine, 1) == 0);
    chain[0] = fallback1;
    chain[1] = fallback1;
    chain[2] = fallback2;
    assert(ta_text_engine_set_fallbacks(engine, chain, 3) == TA_TEXT_OK);
    assert(ta_text_engine_fallback_count(engine) == 2);
    assert(ta_text_engine_fallback_at(engine, 1) == fallback2);
    desc = desc_for("\xE2\x98\x83!", base);
    built_before = ta_text_engine_stats(engine)->layouts_built;
    id = get_layout(engine, &desc);
    assert(id != TA_TEXT_LAYOUT_NONE);
    layout = ta_text_layout_ptr(engine, id);
    assert(layout && layout->glyph_count == 2);
    assert(layout->glyphs[0].glyph == 0x1000u + 0x2603u);
    assert(layout->glyphs[0].face == fallback1);
    assert(layout->glyphs[0].cluster == 0);
    assert(layout->glyphs[1].glyph == '!');
    assert(layout->glyphs[1].face == normal);
    assert(layout->glyphs[1].cluster == 3);
    assert(ta_text_engine_set_fallbacks(engine, &fallback2, 1) ==
      TA_TEXT_OK);
    id = get_layout(engine, &desc);
    assert(id != TA_TEXT_LAYOUT_NONE);
    layout = ta_text_layout_ptr(engine, id);
    assert(layout && layout->glyphs[0].glyph == 0x2000u + 0x2603u);
    assert(layout->glyphs[0].face == fallback2);
    assert(ta_text_engine_stats(engine)->layouts_built > built_before);
    assert(ta_text_engine_set_fallbacks(engine, NULL, 0) == TA_TEXT_OK);
    assert(ta_text_engine_fallback_count(engine) == 0);
    id = get_layout(engine, &desc);
    assert(id != TA_TEXT_LAYOUT_NONE);
    layout = ta_text_layout_ptr(engine, id);
    assert(layout && layout->glyphs[0].glyph == 0);
    assert(layout->glyphs[0].face == normal);
    {
      ta_FontFaceId invalid = 9999;
      assert(ta_text_engine_set_fallbacks(engine, &invalid, 1) ==
        TA_TEXT_ERROR_INVALID);
    }
  }

  {
    ta_TextEngineConfig small_config;
    ta_TextEngine *small;
    ta_TextLayoutDesc small_desc;
    ta_FontFaceId small_face;
    small_config.layout_capacity = 1;
    small_config.glyphs_per_layout = 8;
    small_config.lines_per_layout = 1;
    small_config.styles_per_layout = 2;
    small_config.text_bytes_per_layout = 8;
    small_config.face_capacity = 1;
    small = ta_text_engine_create(&arena, &backend, &small_config);
    assert(small);
    memset(&font_desc, 0, sizeof(font_desc));
    font_desc.family = "normal";
    small_face = ta_text_face_create(small, &font_desc);
    assert(small_face);
    assert(ta_text_face_create(small, &font_desc) == TA_FONT_FACE_NONE);
    assert(ta_text_engine_last_error(small) == TA_TEXT_ERROR_CAPACITY);

    small_desc = desc_for("a\nb", style_for(small_face, 10.0f));
    ta_text_engine_begin_frame(small);
    assert(ta_text_layout_get(small, &small_desc) == TA_TEXT_LAYOUT_NONE);
    assert(ta_text_engine_last_error(small) == TA_TEXT_ERROR_OVERFLOW);

    small_desc = desc_for("123456789", style_for(small_face, 10.0f));
    ta_text_engine_begin_frame(small);
    assert(ta_text_layout_get(small, &small_desc) == TA_TEXT_LAYOUT_NONE);
    assert(ta_text_engine_last_error(small) == TA_TEXT_ERROR_OVERFLOW);
    ta_text_engine_destroy(small);
  }

  {
    const ta_TextEngineStats *stats = ta_text_engine_stats(engine);
    printf("text layout ok: cached=%u built=%u glyphs=%u peak=%zu\n",
      stats->layouts_cached, stats->layouts_built,
      stats->glyphs_laid_out, ta_arena_peak(&arena));
  }
  ta_text_engine_destroy(engine);
  assert(mock.destroyed >= 2);
  return 0;
}
