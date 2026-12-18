/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_text.h"
#include "taushi_text_backend.h"
#include "taushi_utf8.h"

#include <math.h>
#include <string.h>

#define TA_TEXT_MAX_SLOTS 0xffffu

typedef struct {
  uint32_t start;
  uint32_t end;
  ta_TextStyle style;
} TaStoredSpan;

typedef struct {
  uint32_t generation;
  uint8_t valid;
  uint8_t used;
  uint8_t reserved0;
  uint8_t reserved1;
  uint64_t key;
  uint64_t last_use;
  char *text;
  uint32_t text_length;
  uint32_t text_capacity;
  TaStoredSpan *spans;
  uint32_t span_count;
  uint32_t span_capacity;
  ta_TextStyle *styles;
  uint32_t style_count;
  uint32_t style_capacity;
  ta_TextGlyph *glyphs;
  uint32_t glyph_capacity;
  ta_TextLine *lines;
  uint32_t line_capacity;
  ta_TextLayout layout;
  ta_TextStyle base_style;
  ta_TextLayoutConstraints constraints;
} TaLayoutSlot;

typedef struct {
  uint32_t generation;
  void *backend_face;
  uint8_t live;
} TaFaceSlot;

struct ta_TextEngine {
  ta_MemoryArena *arena;
  ta_TextBackend *backend;
  ta_TextEngineConfig config;
  TaFaceSlot *faces;
  uint32_t face_count;
  uint32_t face_capacity;
  TaLayoutSlot *layouts;
  uint32_t layout_capacity;
  uint64_t frame;
  int last_error;
  ta_TextEngineStats stats;
  ta_ShapedGlyph *scratch;
  uint16_t *scratch_styles;
  ta_FontFaceId *scratch_faces;
  ta_ShapedGlyph *fallback_scratch;
  uint32_t scratch_capacity;
  ta_FontMetrics *style_metrics;
  float *style_line_heights;
  ta_FontFaceId fallbacks[TA_TEXT_FALLBACK_CAPACITY];
  uint32_t fallback_count;
  uint32_t fallback_generation;
};

typedef struct {
  ta_TextEngine *engine;
  TaLayoutSlot *slot;
  uint32_t glyph_count;
  uint32_t line_count;
  float y;
  float layout_width;
  uint32_t line_first_glyph;
  float line_pen;
  float line_width;
  float max_ascent;
  float max_descent;
  float max_line_height;
  uint8_t line_has_content;
  uint32_t trailing_start;
  float trailing_width;
  uint32_t line_first_cluster;
  uint32_t line_last_cluster_end;
  uint8_t cluster_valid;
} TaBuild;

static size_t align_size(size_t n) {
  return (n + (TA_ARENA_DEFAULT_ALIGN - 1)) &
    ~(size_t) (TA_ARENA_DEFAULT_ALIGN - 1);
}

static ta_TextEngineConfig normalize_config(const ta_TextEngineConfig *in) {
  ta_TextEngineConfig c;
  if (in) {
    c = *in;
  } else {
    c.layout_capacity = TA_TEXT_DEFAULT_LAYOUTS;
    c.glyphs_per_layout = TA_TEXT_DEFAULT_GLYPHS;
    c.lines_per_layout = TA_TEXT_DEFAULT_LINES;
    c.styles_per_layout = TA_TEXT_DEFAULT_STYLES;
    c.text_bytes_per_layout = TA_TEXT_DEFAULT_TEXT_BYTES;
    c.face_capacity = TA_TEXT_DEFAULT_FACES;
  }
  if (c.layout_capacity > TA_TEXT_MAX_SLOTS) {
    c.layout_capacity = TA_TEXT_MAX_SLOTS;
  }
  if (c.face_capacity > TA_TEXT_MAX_SLOTS) {
    c.face_capacity = TA_TEXT_MAX_SLOTS;
  }
  return c;
}

static int config_valid(const ta_TextEngineConfig *c) {
  return c->layout_capacity > 0 && c->glyphs_per_layout > 0 &&
    c->lines_per_layout > 0 && c->styles_per_layout > 1 &&
    c->text_bytes_per_layout > 0 && c->face_capacity > 0;
}

size_t ta_text_engine_memory_required(const ta_TextEngineConfig *config) {
  ta_TextEngineConfig c = normalize_config(config);
  size_t n = 0;
  uint32_t i;
  if (!config_valid(&c)) { return 0; }
  n += align_size(sizeof(ta_TextEngine));
  n += align_size(sizeof(TaFaceSlot) * (size_t) c.face_capacity);
  n += align_size(sizeof(TaLayoutSlot) * (size_t) c.layout_capacity);
  n += align_size(sizeof(ta_ShapedGlyph) * (size_t) c.glyphs_per_layout);
  n += align_size(sizeof(uint16_t) * (size_t) c.glyphs_per_layout);
  n += align_size(sizeof(ta_FontFaceId) * (size_t) c.glyphs_per_layout);
  n += align_size(sizeof(ta_ShapedGlyph) * (size_t) c.glyphs_per_layout);
  n += align_size(sizeof(ta_FontMetrics) * (size_t) c.styles_per_layout);
  n += align_size(sizeof(float) * (size_t) c.styles_per_layout);
  for (i = 0; i < c.layout_capacity; i++) {
    n += align_size(sizeof(char) * (size_t) c.text_bytes_per_layout);
    n += align_size(sizeof(ta_TextGlyph) * (size_t) c.glyphs_per_layout);
    n += align_size(sizeof(ta_TextLine) * (size_t) c.lines_per_layout);
    n += align_size(sizeof(ta_TextStyle) * (size_t) c.styles_per_layout);
    n += align_size(sizeof(TaStoredSpan) *
      (size_t) (c.styles_per_layout - 1));
  }
  return n;
}

static void layout_slot_init(TaLayoutSlot *slot) {
  memset(slot, 0, sizeof(*slot));
  slot->generation = 1;
}

ta_TextEngine *ta_text_engine_create(ta_MemoryArena *arena,
  ta_TextBackend *backend, const ta_TextEngineConfig *config)
{
  ta_TextEngineConfig c = normalize_config(config);
  ta_TextEngine *engine;
  size_t before;
  uint32_t i;

  if (!arena || !backend || !backend->vt || !config_valid(&c)) {
    return NULL;
  }
  if (!backend->vt->create_face || !backend->vt->destroy_face ||
      !backend->vt->metrics || !backend->vt->shape ||
      !backend->vt->rasterize) {
    return NULL;
  }

  before = ta_arena_pos(arena);
  engine = ta_push_struct(arena, ta_TextEngine);
  if (!engine) { ta_arena_set_pos(arena, before); return NULL; }
  engine->arena = arena;
  engine->backend = backend;
  engine->config = c;
  engine->last_error = TA_TEXT_OK;

  engine->faces = ta_push_array(arena, TaFaceSlot, c.face_capacity);
  engine->face_capacity = c.face_capacity;
  engine->layouts = ta_push_array(arena, TaLayoutSlot, c.layout_capacity);
  engine->layout_capacity = c.layout_capacity;
  engine->scratch = ta_push_array(arena, ta_ShapedGlyph, c.glyphs_per_layout);
  engine->scratch_styles = ta_push_array(arena, uint16_t, c.glyphs_per_layout);
  engine->scratch_faces = ta_push_array(arena, ta_FontFaceId,
    c.glyphs_per_layout);
  engine->fallback_scratch = ta_push_array(arena, ta_ShapedGlyph,
    c.glyphs_per_layout);
  engine->scratch_capacity = c.glyphs_per_layout;
  engine->style_metrics = ta_push_array(arena, ta_FontMetrics,
    c.styles_per_layout);
  engine->style_line_heights = ta_push_array(arena, float,
    c.styles_per_layout);
  if (!engine->faces || !engine->layouts || !engine->scratch ||
      !engine->scratch_styles || !engine->scratch_faces ||
      !engine->fallback_scratch || !engine->style_metrics ||
      !engine->style_line_heights) {
    ta_arena_set_pos(arena, before);
    return NULL;
  }

  for (i = 0; i < c.layout_capacity; i++) {
    TaLayoutSlot *s = &engine->layouts[i];
    layout_slot_init(s);
    s->text = ta_push_array(arena, char, c.text_bytes_per_layout);
    s->text_capacity = c.text_bytes_per_layout;
    s->glyphs = ta_push_array(arena, ta_TextGlyph, c.glyphs_per_layout);
    s->glyph_capacity = c.glyphs_per_layout;
    s->lines = ta_push_array(arena, ta_TextLine, c.lines_per_layout);
    s->line_capacity = c.lines_per_layout;
    s->styles = ta_push_array(arena, ta_TextStyle, c.styles_per_layout);
    s->style_capacity = c.styles_per_layout;
    s->spans = ta_push_array(arena, TaStoredSpan,
      c.styles_per_layout - 1);
    s->span_capacity = c.styles_per_layout - 1;
    if (!s->text || !s->glyphs || !s->lines || !s->styles || !s->spans) {
      ta_arena_set_pos(arena, before);
      return NULL;
    }
    s->layout.text = s->text;
    s->layout.glyphs = s->glyphs;
    s->layout.lines = s->lines;
    s->layout.styles = s->styles;
  }
  return engine;
}

void ta_text_engine_destroy(ta_TextEngine *engine) {
  uint32_t i;
  if (!engine || !engine->backend || !engine->backend->vt) { return; }
  for (i = 0; i < engine->face_count; i++) {
    TaFaceSlot *face = &engine->faces[i];
    if (face->live && face->backend_face) {
      engine->backend->vt->destroy_face(engine->backend->user,
        face->backend_face);
      face->live = 0;
      face->backend_face = NULL;
    }
  }
  engine->face_count = 0;
}

int ta_text_engine_last_error(const ta_TextEngine *engine) {
  return engine ? engine->last_error : TA_TEXT_ERROR_INVALID;
}

const ta_TextEngineStats *ta_text_engine_stats(const ta_TextEngine *engine) {
  return engine ? &engine->stats : NULL;
}

static TaFaceSlot *face_slot(ta_TextEngine *engine, ta_FontFaceId id) {
  uint32_t index, generation;
  if (!engine || id == 0) { return NULL; }
  index = (id & 0xffffu) - 1u;
  generation = id >> 16;
  if (index >= engine->face_capacity) { return NULL; }
  if (!engine->faces[index].live ||
      engine->faces[index].generation != generation) {
    return NULL;
  }
  return &engine->faces[index];
}

ta_FontFaceId ta_text_face_create(ta_TextEngine *engine,
  const ta_FontDesc *desc)
{
  TaFaceSlot *face;
  void *backend_face = NULL;
  uint32_t index;
  int res;

  engine->last_error = TA_TEXT_OK;
  if (!desc) {
    engine->last_error = TA_TEXT_ERROR_INVALID;
    return TA_FONT_FACE_NONE;
  }
  if (engine->face_count >= engine->face_capacity) {
    engine->last_error = TA_TEXT_ERROR_CAPACITY;
    return TA_FONT_FACE_NONE;
  }
  index = engine->face_count;
  face = &engine->faces[index];
  res = engine->backend->vt->create_face(engine->backend->user, desc,
    &backend_face);
  if (res != TA_TEXT_OK || !backend_face) {
    engine->last_error = (res == TA_TEXT_OK) ? TA_TEXT_ERROR_BACKEND : res;
    return TA_FONT_FACE_NONE;
  }
  face->generation = 1;
  face->backend_face = backend_face;
  face->live = 1;
  engine->face_count++;
  engine->stats.faces++;
  return (ta_FontFaceId) ((face->generation << 16) | (index + 1u));
}

int ta_text_face_metrics(ta_TextEngine *engine, ta_FontFaceId face_id,
  float size, ta_FontMetrics *out)
{
  TaFaceSlot *face;
  int res;
  if (!engine) { return TA_TEXT_ERROR_INVALID; }
  engine->last_error = TA_TEXT_OK;
  if (!out || size <= 0.0f) {
    engine->last_error = TA_TEXT_ERROR_INVALID;
    return TA_TEXT_ERROR_INVALID;
  }
  face = face_slot(engine, face_id);
  if (!face) {
    engine->last_error = TA_TEXT_ERROR_MISSING_FACE;
    return TA_TEXT_ERROR_MISSING_FACE;
  }
  res = engine->backend->vt->metrics(engine->backend->user,
    face->backend_face, size, out);
  if (res != TA_TEXT_OK) {
    engine->last_error = res;
  }
  return res;
}

int ta_text_engine_set_fallbacks(ta_TextEngine *engine,
  const ta_FontFaceId *faces, uint32_t count)
{
  ta_FontFaceId accepted[TA_TEXT_FALLBACK_CAPACITY];
  uint32_t accepted_count = 0;
  uint32_t i;
  if (!engine || count > TA_TEXT_FALLBACK_CAPACITY ||
      (count > 0 && !faces)) {
    return TA_TEXT_ERROR_INVALID;
  }
  for (i = 0; i < count; i++) {
    uint32_t existing;
    int duplicate = 0;
    if (faces[i] == 0 || !face_slot(engine, faces[i])) {
      return TA_TEXT_ERROR_INVALID;
    }
    for (existing = 0; existing < accepted_count; existing++) {
      if (accepted[existing] == faces[i]) { duplicate = 1; break; }
    }
    if (!duplicate) { accepted[accepted_count++] = faces[i]; }
  }
  for (i = 0; i < accepted_count; i++) {
    engine->fallbacks[i] = accepted[i];
  }
  engine->fallback_count = accepted_count;
  engine->fallback_generation++;
  if (engine->fallback_generation == 0) {
    engine->fallback_generation = 1;
  }
  return TA_TEXT_OK;
}

uint32_t ta_text_engine_fallback_count(const ta_TextEngine *engine) {
  return engine ? engine->fallback_count : 0;
}

ta_FontFaceId ta_text_engine_fallback_at(const ta_TextEngine *engine,
  uint32_t index)
{
  if (!engine || index >= engine->fallback_count) { return 0; }
  return engine->fallbacks[index];
}

int ta_text_engine_rasterize_glyph(ta_TextEngine *engine,
  ta_FontFaceId face_id, const ta_GlyphRasterDesc *desc, ta_GlyphBitmap *out)
{
  TaFaceSlot *face;
  int res;
  if (!engine || !desc || !out || desc->size <= 0.0f || desc->scale <= 0.0f) {
    if (engine) { engine->last_error = TA_TEXT_ERROR_INVALID; }
    return TA_TEXT_ERROR_INVALID;
  }
  engine->last_error = TA_TEXT_OK;
  face = face_slot(engine, face_id);
  if (!face) {
    engine->last_error = TA_TEXT_ERROR_MISSING_FACE;
    return TA_TEXT_ERROR_MISSING_FACE;
  }
  res = engine->backend->vt->rasterize(engine->backend->user,
    face->backend_face, desc, out);
  if (res != TA_TEXT_OK) { engine->last_error = res; }
  return res;
}

void ta_text_engine_begin_frame(ta_TextEngine *engine) {
  uint32_t i;
  if (!engine) { return; }
  engine->frame++;
  if (engine->frame == 0) { engine->frame = 1; }
  for (i = 0; i < engine->layout_capacity; i++) {
    engine->layouts[i].used = 0;
  }
  engine->last_error = TA_TEXT_OK;
}

static uint32_t float_bits(float f) {
  uint32_t u;
  memcpy(&u, &f, sizeof(u));
  return u;
}

static uint64_t hash_bytes(uint64_t h, const void *data, size_t size) {
  const unsigned char *p = (const unsigned char*) data;
  size_t i;
  for (i = 0; i < size; i++) {
    h ^= p[i];
    h *= 1099511628211ull;
  }
  return h;
}

static uint64_t hash_u32(uint64_t h, uint32_t v) {
  return hash_bytes(h, &v, sizeof(v));
}

static uint64_t hash_style(uint64_t h, const ta_TextStyle *s) {
  h = hash_u32(h, s->face);
  h = hash_u32(h, float_bits(s->size));
  h = hash_u32(h, float_bits(s->tracking));
  h = hash_u32(h, float_bits(s->line_height));
  h = hash_u32(h, s->features);
  return h;
}

static uint64_t layout_hash(const ta_TextLayoutDesc *desc) {
  uint64_t h = 1469598103934665603ull;
  uint32_t i;
  h = hash_bytes(h, desc->text, desc->length);
  h = hash_u32(h, desc->length);
  h = hash_style(h, &desc->base_style);
  h = hash_u32(h, desc->span_count);
  for (i = 0; i < desc->span_count; i++) {
    h = hash_u32(h, desc->spans[i].start);
    h = hash_u32(h, desc->spans[i].end);
    h = hash_style(h, &desc->spans[i].style);
  }
  h = hash_u32(h, float_bits(desc->constraints.max_width));
  h = hash_u32(h, float_bits(desc->constraints.line_height));
  h = hash_u32(h, float_bits(desc->constraints.tab_width));
  h = hash_u32(h, desc->constraints.align);
  h = hash_u32(h, desc->constraints.wrap);
  h = hash_u32(h, desc->constraints.direction);
  h = hash_u32(h, desc->constraints.flags);
  return h;
}

static int style_equal(const ta_TextStyle *a, const ta_TextStyle *b) {
  return a->face == b->face && a->size == b->size &&
    a->tracking == b->tracking && a->line_height == b->line_height &&
    a->features == b->features;
}

static int constraints_equal(const ta_TextLayoutConstraints *a,
  const ta_TextLayoutConstraints *b)
{
  return a->max_width == b->max_width &&
    a->line_height == b->line_height &&
    a->tab_width == b->tab_width &&
    a->align == b->align && a->wrap == b->wrap &&
    a->direction == b->direction && a->flags == b->flags;
}

static int slot_matches(const TaLayoutSlot *slot,
  const ta_TextLayoutDesc *desc, uint64_t key)
{
  uint32_t i;
  if (!slot->valid || slot->key != key) { return 0; }
  if (slot->text_length != desc->length) { return 0; }
  if (desc->length > 0 && memcmp(slot->text, desc->text,
      desc->length) != 0) {
    return 0;
  }
  if (!style_equal(&slot->base_style, &desc->base_style)) { return 0; }
  if (slot->span_count != desc->span_count) { return 0; }
  for (i = 0; i < desc->span_count; i++) {
    if (slot->spans[i].start != desc->spans[i].start ||
        slot->spans[i].end != desc->spans[i].end ||
        !style_equal(&slot->spans[i].style, &desc->spans[i].style)) {
      return 0;
    }
  }
  return constraints_equal(&slot->constraints, &desc->constraints);
}

static int validate_desc(const ta_TextLayoutDesc *desc) {
  uint32_t i;
  uint32_t previous_end = 0;
  if (!desc) { return 0; }
  if (!desc->text && desc->length > 0) { return 0; }
  if (desc->constraints.direction != TA_TEXT_LAYOUT_LTR) { return 0; }
  if (desc->constraints.align > TA_TEXT_ALIGN_RIGHT) { return 0; }
  if (desc->constraints.wrap > TA_TEXT_WRAP_CHAR) { return 0; }
  if (desc->constraints.max_width < 0.0f ||
      desc->constraints.line_height < 0.0f ||
      desc->constraints.tab_width < 0.0f) {
    return 0;
  }
  if (desc->length > 0) {
    if (desc->base_style.face == 0 || desc->base_style.size <= 0.0f) {
      return 0;
    }
  }
  if (desc->span_count > 0 && !desc->spans) { return 0; }
  for (i = 0; i < desc->span_count; i++) {
    const ta_TextSpan *s = &desc->spans[i];
    if (s->start > s->end || s->end > desc->length) { return 0; }
    if (i > 0 && s->start < previous_end) { return 0; }
    if (s->style.face == 0 && desc->base_style.face == 0) { return 0; }
    if (s->style.size < 0.0f) { return 0; }
    previous_end = s->end;
  }
  return 1;
}

static uint16_t style_at(const TaLayoutSlot *slot, uint32_t offset) {
  uint32_t i;
  for (i = 0; i < slot->span_count; i++) {
    if (offset >= slot->spans[i].start && offset < slot->spans[i].end) {
      return (uint16_t) (i + 1);
    }
  }
  return 0;
}

static uint32_t next_style_boundary(const TaLayoutSlot *slot,
  uint32_t offset, uint32_t end)
{
  uint32_t i;
  for (i = 0; i < slot->span_count; i++) {
    if (offset < slot->spans[i].start) {
      return slot->spans[i].start < end ? slot->spans[i].start : end;
    }
    if (offset < slot->spans[i].end) {
      return slot->spans[i].end < end ? slot->spans[i].end : end;
    }
  }
  return end;
}

static int resolve_styles(ta_TextEngine *engine, TaLayoutSlot *slot,
  const ta_TextLayoutDesc *desc)
{
  uint32_t i;
  slot->styles[0] = desc->base_style;
  slot->style_count = desc->span_count + 1;
  if (slot->style_count > slot->style_capacity) {
    return TA_TEXT_ERROR_OVERFLOW;
  }
  for (i = 0; i < desc->span_count; i++) {
    ta_TextStyle s = desc->spans[i].style;
    if (s.face == 0) { s.face = desc->base_style.face; }
    if (s.size <= 0.0f) { s.size = desc->base_style.size; }
    slot->styles[i + 1] = s;
    slot->spans[i].start = desc->spans[i].start;
    slot->spans[i].end = desc->spans[i].end;
    slot->spans[i].style = desc->spans[i].style;
  }
  slot->span_count = desc->span_count;
  for (i = 0; i < slot->style_count; i++) {
    TaFaceSlot *face = face_slot(engine, slot->styles[i].face);
    ta_FontMetrics metrics;
    int res;
    if (!face) { return TA_TEXT_ERROR_MISSING_FACE; }
    res = engine->backend->vt->metrics(engine->backend->user,
      face->backend_face, slot->styles[i].size, &metrics);
    if (res != TA_TEXT_OK) { return res; }
    engine->style_metrics[i] = metrics;
    engine->style_line_heights[i] = slot->styles[i].line_height > 0.0f
      ? slot->styles[i].line_height
      : metrics.ascent + metrics.descent + metrics.leading;
    if (engine->style_line_heights[i] <
        metrics.ascent + metrics.descent) {
      engine->style_line_heights[i] = metrics.ascent + metrics.descent;
    }
  }
  return TA_TEXT_OK;
}

static int shape_token(ta_TextEngine *engine, TaLayoutSlot *slot,
  uint32_t start, uint32_t end, uint32_t *out_count, float *out_width)
{
  uint32_t cursor = start;
  uint32_t used = 0;
  float width = 0.0f;
  while (cursor < end) {
    uint16_t style_index = style_at(slot, cursor);
    uint32_t chunk_end = next_style_boundary(slot, cursor, end);
    uint32_t chunk_length;
    ta_TextRun run;
    uint32_t primary_count = 0;
    float primary_advance = 0.0f;
    uint32_t out_start;
    uint32_t out_index;
    uint32_t i;
    int res;
    if (chunk_end <= cursor) { chunk_end = end; }
    chunk_length = chunk_end - cursor;
    run.text = slot->text + cursor;
    run.length = chunk_length;
    run.style = slot->styles[style_index];
    run.script = 0;
    run.language = 0;
    {
      TaFaceSlot *face = face_slot(engine, run.style.face);
      if (!face) { return TA_TEXT_ERROR_MISSING_FACE; }
      res = engine->backend->vt->shape(engine->backend->user,
        face->backend_face, &run, engine->fallback_scratch,
        engine->scratch_capacity, &primary_count, &primary_advance);
    }
    if (res == TA_TEXT_ERROR_OVERFLOW) {
      return TA_TEXT_ERROR_OVERFLOW;
    }
    if (res != TA_TEXT_OK) { return res; }
    if (primary_count > engine->scratch_capacity) {
      return TA_TEXT_ERROR_OVERFLOW;
    }
    (void) primary_advance;
    out_start = used;
    out_index = used;
    i = 0;
    while (i < primary_count) {
      uint32_t cluster = engine->fallback_scratch[i].cluster;
      uint32_t group_end_index = i + 1;
      uint32_t group_end = chunk_length;
      int missing = 0;
      uint32_t k;
      while (group_end_index < primary_count &&
          engine->fallback_scratch[group_end_index].cluster == cluster) {
        group_end_index++;
      }
      for (k = group_end_index; k < primary_count; k++) {
        if (engine->fallback_scratch[k].cluster > cluster) {
          group_end = engine->fallback_scratch[k].cluster;
          break;
        }
      }
      if (cluster > chunk_length) { cluster = chunk_length; }
      if (group_end > chunk_length) { group_end = chunk_length; }
      if (group_end < cluster) { group_end = cluster; }
      for (k = i; k < group_end_index; k++) {
        if (engine->fallback_scratch[k].glyph == 0) { missing = 1; break; }
      }
      if (missing && group_end > cluster) {
        uint32_t fallback_index;
        int accepted = 0;
        for (fallback_index = 0; fallback_index < engine->fallback_count;
            fallback_index++) {
          ta_FontFaceId fallback_face = engine->fallbacks[fallback_index];
          TaFaceSlot *fallback_slot;
          ta_TextRun fallback_run = run;
          uint32_t fallback_count = 0;
          float fallback_advance = 0.0f;
          uint32_t remaining = engine->scratch_capacity - out_index;
          int fallback_ok = 1;
          if (fallback_face == run.style.face || remaining == 0) { continue; }
          fallback_slot = face_slot(engine, fallback_face);
          if (!fallback_slot) { continue; }
          fallback_run.text = slot->text + cursor + cluster;
          fallback_run.length = group_end - cluster;
          fallback_run.style.face = fallback_face;
          res = engine->backend->vt->shape(engine->backend->user,
            fallback_slot->backend_face, &fallback_run,
            &engine->scratch[out_index], remaining, &fallback_count,
            &fallback_advance);
          if (res != TA_TEXT_OK || fallback_count == 0 ||
              fallback_count > remaining) {
            continue;
          }
          for (k = 0; k < fallback_count; k++) {
            if (engine->scratch[out_index + k].glyph == 0) {
              fallback_ok = 0;
              break;
            }
          }
          if (!fallback_ok) { continue; }
          for (k = 0; k < fallback_count; k++) {
            engine->scratch[out_index + k].cluster += cursor + cluster;
            engine->scratch_faces[out_index + k] = fallback_face;
          }
          out_index += fallback_count;
          accepted = 1;
          break;
        }
        if (accepted) { i = group_end_index; continue; }
      }
      if (out_index + (group_end_index - i) > engine->scratch_capacity) {
        return TA_TEXT_ERROR_OVERFLOW;
      }
      for (k = i; k < group_end_index; k++) {
        engine->scratch[out_index] = engine->fallback_scratch[k];
        engine->scratch[out_index].cluster += cursor;
        engine->scratch_faces[out_index] = run.style.face;
        out_index++;
      }
      i = group_end_index;
    }
    for (i = out_start; i < out_index; i++) {
      ta_ShapedGlyph *g = &engine->scratch[i];
      g->advance_x += run.style.tracking;
      engine->scratch_styles[i] = style_index;
      width += g->advance_x;
    }
    used = out_index;
    cursor = chunk_end;
  }
  *out_count = used;
  *out_width = width;
  return TA_TEXT_OK;
}

static void line_style_metrics(TaBuild *b, uint16_t style) {
  ta_FontMetrics *m = &b->engine->style_metrics[style];
  float lh = b->engine->style_line_heights[style];
  if (m->ascent > b->max_ascent) { b->max_ascent = m->ascent; }
  if (m->descent > b->max_descent) { b->max_descent = m->descent; }
  if (lh > b->max_line_height) { b->max_line_height = lh; }
}

static int flush_line(TaBuild *b, uint32_t cluster_start,
  uint32_t cluster_end)
{
  TaLayoutSlot *slot = b->slot;
  ta_TextLine *line;
  float line_height;
  float target;
  float offset;
  float baseline;
  uint32_t i;

  if (b->line_count >= slot->line_capacity) {
    return TA_TEXT_ERROR_OVERFLOW;
  }
  if (b->trailing_width > 0.0f) {
    b->glyph_count = b->trailing_start;
    b->line_pen -= b->trailing_width;
    b->line_width = b->line_pen;
    b->trailing_width = 0.0f;
  }
  if (!b->cluster_valid) {
    b->line_first_cluster = cluster_start;
    b->line_last_cluster_end = cluster_end;
  }
  if (b->glyph_count == b->line_first_glyph) {
    ta_FontMetrics *m = &b->engine->style_metrics[0];
    line_height = slot->constraints.line_height > 0.0f
      ? slot->constraints.line_height
      : slot->styles[0].line_height > 0.0f
        ? slot->styles[0].line_height
        : b->engine->style_line_heights[0];
    b->max_ascent = m->ascent;
    b->max_descent = m->descent;
    b->line_width = 0.0f;
  } else {
    line_height = slot->constraints.line_height > 0.0f
      ? slot->constraints.line_height
      : b->max_line_height;
  }
  if (line_height < b->max_ascent + b->max_descent) {
    line_height = b->max_ascent + b->max_descent;
  }
  target = slot->constraints.max_width > 0.0f
    ? slot->constraints.max_width : b->line_width;
  offset = 0.0f;
  if (slot->constraints.align == TA_TEXT_ALIGN_CENTER) {
    offset = (target - b->line_width) * 0.5f;
  } else if (slot->constraints.align == TA_TEXT_ALIGN_RIGHT) {
    offset = target - b->line_width;
  }
  baseline = b->y + b->max_ascent +
    (line_height - (b->max_ascent + b->max_descent)) * 0.5f;
  for (i = b->line_first_glyph; i < b->glyph_count; i++) {
    slot->glyphs[i].x += offset;
    slot->glyphs[i].y = baseline;
  }
  line = &slot->lines[b->line_count++];
  line->x = offset;
  line->y = b->y;
  line->width = b->line_width;
  line->height = line_height;
  line->baseline = baseline;
  line->first_glyph = b->line_first_glyph;
  line->glyph_count = b->glyph_count - b->line_first_glyph;
  line->first_cluster = b->line_first_cluster;
  line->cluster_count = b->line_last_cluster_end >= b->line_first_cluster
    ? b->line_last_cluster_end - b->line_first_cluster : 0;
  if (b->line_width > b->layout_width) { b->layout_width = b->line_width; }
  b->y += line_height;
  b->line_first_glyph = b->glyph_count;
  b->line_pen = 0.0f;
  b->line_width = 0.0f;
  b->max_ascent = 0.0f;
  b->max_descent = 0.0f;
  b->max_line_height = 0.0f;
  b->line_has_content = 0;
  b->trailing_start = b->glyph_count;
  b->trailing_width = 0.0f;
  b->cluster_valid = 0;
  b->line_first_cluster = cluster_start;
  b->line_last_cluster_end = cluster_start;
  return TA_TEXT_OK;
}

static int place_glyphs(TaBuild *b, uint32_t count, uint8_t is_space,
  uint32_t token_start, uint32_t token_end)
{
  TaLayoutSlot *slot = b->slot;
  uint32_t i;
  if (count == 0) { return TA_TEXT_OK; }
  if (count > slot->glyph_capacity ||
      b->glyph_count > slot->glyph_capacity - count) {
    return TA_TEXT_ERROR_OVERFLOW;
  }
  if (!b->cluster_valid) {
    b->line_first_cluster = token_start;
    b->cluster_valid = 1;
  }
  b->line_last_cluster_end = token_end;
  if (is_space && b->trailing_width == 0.0f) {
    b->trailing_start = b->glyph_count;
  }
  for (i = 0; i < count; i++) {
    ta_ShapedGlyph *src = &b->engine->scratch[i];
    ta_TextGlyph *dst = &slot->glyphs[b->glyph_count++];
    dst->glyph = src->glyph;
    dst->cluster = src->cluster;
    dst->style = b->engine->scratch_styles[i];
    dst->flags = 0;
    dst->x = b->line_pen + src->offset_x;
    dst->y = 0.0f;
    dst->advance = src->advance_x;
    dst->face = b->engine->scratch_faces[i];
    b->line_pen += src->advance_x;
    line_style_metrics(b, dst->style);
  }
  b->line_width = b->line_pen;
  if (is_space) {
    b->trailing_width = 0.0f;
    for (i = b->trailing_start; i < b->glyph_count; i++) {
      b->trailing_width += slot->glyphs[i].advance;
    }
  } else {
    b->trailing_width = 0.0f;
    b->trailing_start = b->glyph_count;
    b->line_has_content = 1;
  }
  return TA_TEXT_OK;
}

static int submit_token(TaBuild *b, uint32_t start, uint32_t end,
  uint8_t is_space)
{
  uint32_t count = 0;
  float width = 0.0f;
  float max_width = b->slot->constraints.max_width;
  int wrap = b->slot->constraints.wrap;
  int res = shape_token(b->engine, b->slot, start, end, &count, &width);
  if (res != TA_TEXT_OK) { return res; }
  if (is_space && !b->line_has_content) { return TA_TEXT_OK; }
  if (max_width > 0.0f && wrap != TA_TEXT_WRAP_NONE &&
      b->line_has_content && b->line_width + width > max_width) {
    res = flush_line(b, start, start);
    if (res != TA_TEXT_OK) { return res; }
    if (is_space) { return TA_TEXT_OK; }
  }
  return place_glyphs(b, count, is_space, start, end);
}

static int build_paragraph(TaBuild *b, uint32_t start, uint32_t end)
{
  TaLayoutSlot *slot = b->slot;
  uint32_t offset;
  uint32_t first_line = b->line_count;
  int wrap = slot->constraints.wrap;
  int res;

  if (start == end || wrap == TA_TEXT_WRAP_NONE) {
    if (end > start) {
      res = submit_token(b, start, end, 0);
      if (res != TA_TEXT_OK) { return res; }
    }
    return flush_line(b, start, end);
  }

  offset = start;
  while (offset < end) {
    ta_Utf8Codepoint cp;
    uint32_t token_start, token_end;
    int is_space;
    if (!ta_utf8_decode(slot->text, end, offset, &cp)) {
      return TA_TEXT_ERROR_INVALID;
    }
    if (wrap == TA_TEXT_WRAP_CHAR) {
      token_start = offset;
      token_end = (uint32_t) ta_utf8_next_grapheme(slot->text, end, offset);
      if (token_end <= token_start) { token_end = token_start + cp.size; }
      is_space = ta_utf8_is_whitespace(cp.codepoint);
    } else {
      is_space = ta_utf8_is_whitespace(cp.codepoint);
      token_start = offset;
      token_end = offset + cp.size;
      while (token_end < end) {
        ta_Utf8Codepoint next;
        if (!ta_utf8_decode(slot->text, end, token_end, &next)) {
          return TA_TEXT_ERROR_INVALID;
        }
        if ((int) ta_utf8_is_whitespace(next.codepoint) != is_space) {
          break;
        }
        token_end += next.size;
      }
    }
    res = submit_token(b, token_start, token_end, (uint8_t) is_space);
    if (res != TA_TEXT_OK) { return res; }
    offset = token_end;
  }
  if (b->glyph_count > b->line_first_glyph || b->line_count == first_line) {
    return flush_line(b, start, end);
  }
  return TA_TEXT_OK;
}

static int build_layout(ta_TextEngine *engine, TaLayoutSlot *slot,
  const ta_TextLayoutDesc *desc)
{
  uint32_t offset = 0;
  TaBuild b;
  int res;

  slot->layout.text = slot->text;
  slot->layout.text_length = slot->text_length;
  slot->layout.glyphs = slot->glyphs;
  slot->layout.lines = slot->lines;
  slot->layout.styles = slot->styles;
  slot->layout.glyph_count = 0;
  slot->layout.line_count = 0;
  slot->layout.style_count = 1;
  slot->layout.width = 0.0f;
  slot->layout.height = 0.0f;
  slot->styles[0] = desc->base_style;
  slot->style_count = 1;
  if (slot->text_length == 0) { return TA_TEXT_OK; }

  res = resolve_styles(engine, slot, desc);
  if (res != TA_TEXT_OK) { return res; }
  slot->layout.style_count = slot->style_count;

  memset(&b, 0, sizeof(b));
  b.engine = engine;
  b.slot = slot;
  b.line_first_glyph = 0;
  b.trailing_start = 0;
  b.line_first_cluster = 0;
  b.line_last_cluster_end = 0;

  while (offset <= slot->text_length) {
    uint32_t start = offset;
    uint32_t end = offset;
    uint32_t skip;
    while (end < slot->text_length) {
      ta_Utf8Codepoint cp;
      if (!ta_utf8_decode(slot->text, slot->text_length, end, &cp)) {
        return TA_TEXT_ERROR_INVALID;
      }
      if (cp.codepoint == '\n' || cp.codepoint == '\r' ||
          cp.codepoint == 0x2028 || cp.codepoint == 0x2029) {
        break;
      }
      end += cp.size;
    }
    res = build_paragraph(&b, start, end);
    if (res != TA_TEXT_OK) { return res; }
    if (end >= slot->text_length) { break; }
    skip = end;
    {
      ta_Utf8Codepoint cp;
      if (!ta_utf8_decode(slot->text, slot->text_length, skip, &cp)) {
        return TA_TEXT_ERROR_INVALID;
      }
      skip += cp.size;
      if (cp.codepoint == '\r' && skip < slot->text_length &&
          slot->text[skip] == '\n') {
        skip++;
      }
    }
    offset = skip;
  }
  slot->layout.glyph_count = b.glyph_count;
  slot->layout.line_count = b.line_count;
  slot->layout.width = b.layout_width;
  slot->layout.height = b.y;
  return TA_TEXT_OK;
}

static TaLayoutSlot *choose_victim(ta_TextEngine *engine) {
  uint32_t i;
  TaLayoutSlot *oldest = NULL;
  for (i = 0; i < engine->layout_capacity; i++) {
    TaLayoutSlot *s = &engine->layouts[i];
    if (!s->valid) { return s; }
  }
  for (i = 0; i < engine->layout_capacity; i++) {
    TaLayoutSlot *s = &engine->layouts[i];
    if (s->used) { continue; }
    if (!oldest || s->last_use < oldest->last_use) { oldest = s; }
  }
  return oldest;
}

ta_TextLayoutId ta_text_layout_get(ta_TextEngine *engine,
  const ta_TextLayoutDesc *desc)
{
  uint64_t key;
  uint32_t i;
  TaLayoutSlot *slot;
  int res;

  if (!engine) { return TA_TEXT_LAYOUT_NONE; }
  engine->last_error = TA_TEXT_OK;
  if (!validate_desc(desc)) {
    engine->last_error = TA_TEXT_ERROR_INVALID;
    return TA_TEXT_LAYOUT_NONE;
  }
  if (desc->length > engine->config.text_bytes_per_layout) {
    engine->last_error = TA_TEXT_ERROR_OVERFLOW;
    engine->stats.overflows++;
    return TA_TEXT_LAYOUT_NONE;
  }
  if (desc->span_count >= engine->config.styles_per_layout) {
    engine->last_error = TA_TEXT_ERROR_OVERFLOW;
    engine->stats.overflows++;
    return TA_TEXT_LAYOUT_NONE;
  }
  key = layout_hash(desc);
  key = hash_bytes(key, &engine->fallback_generation,
    sizeof(engine->fallback_generation));
  for (i = 0; i < engine->layout_capacity; i++) {
    slot = &engine->layouts[i];
    if (slot_matches(slot, desc, key)) {
      slot->used = 1;
      slot->last_use = engine->frame;
      engine->stats.layouts_cached++;
      return (ta_TextLayoutId) ((slot->generation << 16) | (i + 1u));
    }
  }
  slot = choose_victim(engine);
  if (!slot) {
    engine->last_error = TA_TEXT_ERROR_CAPACITY;
    engine->stats.overflows++;
    return TA_TEXT_LAYOUT_NONE;
  }
  slot->generation++;
  if (slot->generation == 0) { slot->generation = 1; }
  slot->valid = 0;
  slot->used = 1;
  slot->last_use = engine->frame;
  slot->base_style = desc->base_style;
  slot->constraints = desc->constraints;
  slot->text_length = desc->length;
  if (desc->length > 0) {
    memcpy(slot->text, desc->text, desc->length);
  }
  for (i = 0; i < desc->span_count; i++) {
    slot->spans[i].start = desc->spans[i].start;
    slot->spans[i].end = desc->spans[i].end;
    slot->spans[i].style = desc->spans[i].style;
  }
  slot->span_count = desc->span_count;
  slot->layout.text = slot->text;
  slot->layout.text_length = slot->text_length;
  slot->layout.glyphs = slot->glyphs;
  slot->layout.lines = slot->lines;
  slot->layout.styles = slot->styles;
  res = build_layout(engine, slot, desc);
  if (res != TA_TEXT_OK) {
    slot->valid = 0;
    slot->layout.glyph_count = 0;
    slot->layout.line_count = 0;
    engine->last_error = res;
    engine->stats.overflows++;
    return TA_TEXT_LAYOUT_NONE;
  }
  slot->valid = 1;
  slot->key = key;
  engine->stats.layouts_built++;
  engine->stats.glyphs_laid_out += slot->layout.glyph_count;
  {
    uint32_t slot_index = (uint32_t) (slot - engine->layouts);
    return (ta_TextLayoutId) ((slot->generation << 16) | (slot_index + 1u));
  }
}

const ta_TextLayout *ta_text_layout_ptr(ta_TextEngine *engine,
  ta_TextLayoutId id)
{
  uint32_t index, generation;
  TaLayoutSlot *slot;
  if (!engine || id == 0) { return NULL; }
  index = (id & 0xffffu) - 1u;
  generation = id >> 16;
  if (index >= engine->layout_capacity) { return NULL; }
  slot = &engine->layouts[index];
  if (!slot->valid || slot->generation != generation) { return NULL; }
  slot->used = 1;
  slot->last_use = engine->frame;
  return &slot->layout;
}


/*============================================================================
** caret geometry (LTR)
**============================================================================*/

static uint32_t line_for_y(const ta_TextLayout *layout, float y) {
  uint32_t i;
  if (layout->line_count == 0) { return 0; }
  for (i = 0; i < layout->line_count; i++) {
    if (y < layout->lines[i].y + layout->lines[i].height) { return i; }
  }
  return layout->line_count - 1;
}

int ta_text_layout_hit_test(const ta_TextLayout *layout, float x, float y,
  ta_TextCaret *out)
{
  uint32_t line_index;
  const ta_TextLine *line;
  uint32_t i;
  uint32_t end;
  if (!layout || !out) { return TA_TEXT_ERROR_INVALID; }
  if (layout->line_count == 0) {
    out->cluster = 0;
    out->line = 0;
    out->x = 0.0f;
    out->y = 0.0f;
    out->height = 0.0f;
    return TA_TEXT_OK;
  }
  line_index = line_for_y(layout, y);
  line = &layout->lines[line_index];
  out->line = line_index;
  out->y = line->y;
  out->height = line->height;
  if (line->glyph_count == 0) {
    out->cluster = line->first_cluster;
    out->x = line->x;
    return TA_TEXT_OK;
  }
  end = line->first_glyph + line->glyph_count;
  for (i = line->first_glyph; i < end; i++) {
    const ta_TextGlyph *glyph = &layout->glyphs[i];
    if (x < glyph->x + glyph->advance * 0.5f) {
      out->cluster = glyph->cluster;
      out->x = glyph->x;
      return TA_TEXT_OK;
    }
  }
  out->cluster = line->first_cluster + line->cluster_count;
  out->x = line->x + line->width;
  return TA_TEXT_OK;
}

int ta_text_layout_caret(const ta_TextLayout *layout, uint32_t cluster,
  ta_TextCaret *out)
{
  uint32_t i;
  const ta_TextLine *line = NULL;
  uint32_t end;
  if (!layout || !out) { return TA_TEXT_ERROR_INVALID; }
  if (layout->line_count == 0) {
    out->cluster = 0;
    out->line = 0;
    out->x = 0.0f;
    out->y = 0.0f;
    out->height = 0.0f;
    return TA_TEXT_OK;
  }
  {
    int at_line_end = 0;
    for (i = 0; i < layout->line_count; i++) {
      uint32_t line_end;
      uint32_t next_start;
      line = &layout->lines[i];
      line_end = line->first_cluster + line->cluster_count;
      if (cluster < line_end) {
        out->line = i;
        break;
      }
      next_start = i + 1 < layout->line_count
        ? layout->lines[i + 1].first_cluster : line_end;
      /* A hard break or trailing newline creates a gap between this line's
      ** last cluster and the next line's start; a caret in that gap belongs
      ** to the end of this line. At a wrapped boundary (no gap) it belongs
      ** to the start of the next line. */
      if (cluster == line_end && (i + 1 >= layout->line_count ||
          cluster < next_start)) {
        at_line_end = 1;
        break;
      }
      if (cluster > line_end && cluster < next_start) {
        at_line_end = 1;
        break;
      }
      line = NULL;
    }
    if (line && at_line_end) {
      out->line = i;
      out->cluster = cluster;
      out->x = line->x + line->width;
      out->y = line->y;
      out->height = line->height;
      return TA_TEXT_OK;
    }
  }
  if (!line) {
    line = &layout->lines[layout->line_count - 1];
    out->line = layout->line_count - 1;
    out->cluster = line->first_cluster + line->cluster_count;
    out->x = line->x + line->width;
    out->y = line->y;
    out->height = line->height;
    return TA_TEXT_OK;
  }
  out->cluster = cluster;
  out->y = line->y;
  out->height = line->height;
  if (line->glyph_count == 0) {
    out->cluster = line->first_cluster;
    out->x = line->x;
    return TA_TEXT_OK;
  }
  end = line->first_glyph + line->glyph_count;
  for (i = line->first_glyph; i < end; i++) {
    const ta_TextGlyph *glyph = &layout->glyphs[i];
    if (glyph->cluster >= cluster) {
      out->cluster = glyph->cluster;
      out->x = glyph->x;
      return TA_TEXT_OK;
    }
  }
  out->cluster = line->first_cluster + line->cluster_count;
  out->x = line->x + line->width;
  return TA_TEXT_OK;
}
