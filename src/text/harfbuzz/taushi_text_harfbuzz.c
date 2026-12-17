/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_text_harfbuzz.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <ft2build.h>
#include FT_FREETYPE_H

#include <hb.h>
#include <hb-ft.h>
#include <hb-ot.h>

/*
** Optional HarfBuzz + FreeType backend.
**
** Allocation model:
** - ta_hb_Backend and ta_hb_Face are permanent resources pushed from the
**   caller's arena: create_face touches the arena once per face, shape and
**   rasterize touch it never.
** - FT_Library, FT_Face and hb_font_t are third-party resources with the same
**   lifetime as their owner. The font bytes are caller-owned and are never
**   copied.
** - The single hb_buffer_t is created and pre-sized with the backend and is
**   reset (not freed) on every shape call. A run larger than the reserve may
**   grow the HarfBuzz buffer; that is a resource/layout operation, not a frame
**   allocation.
** - Rasterization copies coverage into the caller's buffer with no taushi
**   allocation. FreeType owns its glyph-slot bitmap internally.
**
** There is no module-global mutable state; only the immutable vtable lives at
** file scope. The backend is single-threaded because metrics, shape and
** rasterize resize the shared FT_Face.
*/

#define TA_HB_BUFFER_PREALLOC 512u
#define TA_HB_NOMINAL_POINT_SIZE 64.0f
#define TA_HB_MAX_SIZE 100000.0f

typedef struct {
  FT_Library library;
  hb_buffer_t *buffer;
  ta_MemoryArena *arena;
} ta_hb_Backend;

typedef struct {
  FT_Face ft_face;
  hb_font_t *hb_font;
  const void *data;
  size_t data_size;
  uint32_t face_index;
} ta_hb_Face;

static int ta_hb_create_face(void *user, const ta_FontDesc *desc,
  void **out_face);
static void ta_hb_destroy_face(void *user, void *face);
static int ta_hb_metrics(void *user, void *face, float size,
  ta_FontMetrics *out);
static int ta_hb_shape(void *user, void *face, const ta_TextRun *run,
  ta_ShapedGlyph *glyphs, uint32_t glyph_capacity, uint32_t *glyph_count,
  float *advance_x);
static int ta_hb_rasterize(void *user, void *face,
  const ta_GlyphRasterDesc *desc, ta_GlyphBitmap *out);

static const ta_TextBackendVTable ta_hb_backend_vtable = {
  "harfbuzz-freetype",
  NULL,
  ta_hb_create_face,
  ta_hb_destroy_face,
  ta_hb_metrics,
  ta_hb_shape,
  ta_hb_rasterize
};

/*============================================================================
** small conversions
**============================================================================*/

static int ta_hb_scale_from_points(float size, hb_position_t *out) {
  double scaled;
  if (!out || !(size > 0.0f) || size > TA_HB_MAX_SIZE) { return 0; }
  scaled = (double) size * 64.0 + 0.5;
  if (scaled < 1.0 || scaled > 2147483647.0) { return 0; }
  *out = (hb_position_t) scaled;
  return 1;
}

static int ta_hb_char_size_from_points(float points, FT_F26Dot6 *out) {
  double scaled;
  if (!out || !(points > 0.0f) || points > TA_HB_MAX_SIZE) { return 0; }
  scaled = (double) points * 64.0 + 0.5;
  if (scaled < 1.0 || scaled > (double) LONG_MAX) { return 0; }
  *out = (FT_F26Dot6) scaled;
  return 1;
}

static int ta_hb_prepare_logical_size(ta_hb_Face *face, float size) {
  FT_F26Dot6 char_size;
  hb_position_t scale;
  if (!ta_hb_char_size_from_points(size, &char_size) ||
      !ta_hb_scale_from_points(size, &scale)) {
    return TA_TEXT_ERROR_INVALID;
  }
  if (FT_Set_Char_Size(face->ft_face, 0, char_size, 72, 72) != 0) {
    return TA_TEXT_ERROR_BACKEND;
  }
  hb_ft_font_changed(face->hb_font);
  hb_font_set_scale(face->hb_font, scale, scale);
  return TA_TEXT_OK;
}

/* A packed four-byte ISO 639 tag, most significant byte first. */
static hb_language_t ta_hb_language_from_tag(uint32_t tag) {
  char text[5];
  text[0] = (char) ((tag >> 24) & 0xFFu);
  text[1] = (char) ((tag >> 16) & 0xFFu);
  text[2] = (char) ((tag >> 8) & 0xFFu);
  text[3] = (char) (tag & 0xFFu);
  text[4] = '\0';
  return hb_language_from_string(text, -1);
}

static void ta_hb_add_feature(hb_feature_t *features, unsigned *count,
  hb_tag_t tag, int enabled)
{
  hb_feature_t *feature = &features[*count];
  feature->tag = tag;
  feature->value = enabled ? 1u : 0u;
  feature->start = HB_FEATURE_GLOBAL_START;
  feature->end = HB_FEATURE_GLOBAL_END;
  *count += 1;
}

static unsigned ta_hb_features(uint32_t bits, hb_feature_t features[4]) {
  unsigned count = 0;
  ta_hb_add_feature(features, &count, HB_TAG('k', 'e', 'r', 'n'),
    (bits & TA_TEXT_FEATURE_KERNING) != 0);
  ta_hb_add_feature(features, &count, HB_TAG('l', 'i', 'g', 'a'),
    (bits & TA_TEXT_FEATURE_LIGATURES) != 0);
  ta_hb_add_feature(features, &count, HB_TAG('c', 'a', 'l', 't'),
    (bits & TA_TEXT_FEATURE_CONTEXTUAL) != 0);
  ta_hb_add_feature(features, &count, HB_TAG('t', 'n', 'u', 'm'),
    (bits & TA_TEXT_FEATURE_TABULAR) != 0);
  return count;
}

/*============================================================================
** backend and faces
**============================================================================*/

ta_TextBackend *ta_text_harfbuzz_backend_create(ta_MemoryArena *arena) {
  ta_hb_Backend *hb;
  ta_TextBackend *backend;
  size_t before;

  if (!arena) { return NULL; }
  before = ta_arena_pos(arena);

  hb = ta_push_struct(arena, ta_hb_Backend);
  backend = ta_push_struct(arena, ta_TextBackend);
  if (!hb || !backend) {
    ta_arena_set_pos(arena, before);
    return NULL;
  }

  if (FT_Init_FreeType(&hb->library) != 0) {
    ta_arena_set_pos(arena, before);
    return NULL;
  }

  hb->buffer = hb_buffer_create();
  if (!hb->buffer || hb->buffer == hb_buffer_get_empty() ||
      !hb_buffer_allocation_successful(hb->buffer)) {
    if (hb->buffer && hb->buffer != hb_buffer_get_empty()) {
      hb_buffer_destroy(hb->buffer);
    }
    FT_Done_FreeType(hb->library);
    ta_arena_set_pos(arena, before);
    return NULL;
  }
  if (!hb_buffer_pre_allocate(hb->buffer, TA_HB_BUFFER_PREALLOC) ||
      !hb_buffer_allocation_successful(hb->buffer)) {
    hb_buffer_destroy(hb->buffer);
    FT_Done_FreeType(hb->library);
    ta_arena_set_pos(arena, before);
    return NULL;
  }

  hb->arena = arena;
  backend->vt = &ta_hb_backend_vtable;
  backend->user = hb;
  return backend;
}

void ta_text_harfbuzz_backend_destroy(ta_TextBackend *backend) {
  ta_hb_Backend *hb;
  if (!backend) { return; }
  hb = (ta_hb_Backend *) backend->user;
  if (hb) {
    if (hb->buffer) {
      hb_buffer_destroy(hb->buffer);
      hb->buffer = NULL;
    }
    if (hb->library) {
      FT_Done_FreeType(hb->library);
      hb->library = NULL;
    }
  }
  backend->vt = NULL;
  backend->user = NULL;
}

static int ta_hb_create_face(void *user, const ta_FontDesc *desc,
  void **out_face)
{
  ta_hb_Backend *hb = (ta_hb_Backend *) user;
  ta_hb_Face *face;
  size_t before;
  FT_F26Dot6 nominal_size;

  if (!hb || !hb->library || !desc || !out_face) {
    return TA_TEXT_ERROR_INVALID;
  }
  *out_face = NULL;
  if (!desc->data || desc->data_size == 0) {
    return TA_TEXT_ERROR_INVALID;
  }
  if ((uint64_t) desc->data_size > (uint64_t) LONG_MAX ||
      (uint64_t) desc->face_index > (uint64_t) LONG_MAX) {
    return TA_TEXT_ERROR_INVALID;
  }

  before = ta_arena_pos(hb->arena);
  face = ta_push_struct(hb->arena, ta_hb_Face);
  if (!face) { return TA_TEXT_ERROR_CAPACITY; }

  if (FT_New_Memory_Face(hb->library, (const FT_Byte *) desc->data,
      (FT_Long) desc->data_size, (FT_Long) desc->face_index,
      &face->ft_face) != 0) {
    ta_arena_set_pos(hb->arena, before);
    return TA_TEXT_ERROR_BACKEND;
  }

  /*
  ** hb-ft picks up the size of the underlying FT_Face when the hb_font is
  ** created. Operations set the real logical/device size later; this nominal
  ** size just keeps the FT face valid at construction time.
  */
  if (!ta_hb_char_size_from_points(TA_HB_NOMINAL_POINT_SIZE, &nominal_size) ||
      FT_Set_Char_Size(face->ft_face, 0, nominal_size, 72, 72) != 0) {
    FT_Done_Face(face->ft_face);
    face->ft_face = NULL;
    ta_arena_set_pos(hb->arena, before);
    return TA_TEXT_ERROR_BACKEND;
  }

  face->hb_font = hb_ft_font_create_referenced(face->ft_face);
  if (!face->hb_font || face->hb_font == hb_font_get_empty()) {
    FT_Done_Face(face->ft_face);
    face->ft_face = NULL;
    ta_arena_set_pos(hb->arena, before);
    return TA_TEXT_ERROR_BACKEND;
  }
  /* Layout uses unhinted outline advances and never embedded bitmaps. */
  hb_ft_font_set_load_flags(face->hb_font,
    FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP);

  face->data = desc->data;
  face->data_size = desc->data_size;
  face->face_index = desc->face_index;
  *out_face = face;
  return TA_TEXT_OK;
}

static void ta_hb_destroy_face(void *user, void *face_pointer) {
  ta_hb_Face *face = (ta_hb_Face *) face_pointer;
  (void) user;
  if (!face) { return; }
  if (face->hb_font) {
    hb_font_destroy(face->hb_font);
    face->hb_font = NULL;
  }
  if (face->ft_face) {
    FT_Done_Face(face->ft_face);
    face->ft_face = NULL;
  }
  face->data = NULL;
  face->data_size = 0;
}

/*============================================================================
** metrics
**============================================================================*/

static float ta_hb_ot_metric(hb_font_t *font, hb_ot_metrics_tag_t tag) {
  hb_position_t position = 0;
  if (!hb_ot_metrics_get_position(font, tag, &position)) { return 0.0f; }
  return (float) position / 64.0f;
}

static int ta_hb_metrics(void *user, void *face_pointer, float size,
  ta_FontMetrics *out)
{
  ta_hb_Backend *hb = (ta_hb_Backend *) user;
  ta_hb_Face *face = (ta_hb_Face *) face_pointer;
  hb_font_extents_t extents;
  float descender;
  int result;

  if (!hb || !face || !face->hb_font || !out) {
    return TA_TEXT_ERROR_INVALID;
  }
  out->ascent = 0.0f;
  out->descent = 0.0f;
  out->leading = 0.0f;
  out->line_gap = 0.0f;
  out->x_height = 0.0f;
  out->cap_height = 0.0f;
  result = ta_hb_prepare_logical_size(face, size);
  if (result != TA_TEXT_OK) { return result; }
  if (!hb_font_get_h_extents(face->hb_font, &extents)) {
    return TA_TEXT_ERROR_BACKEND;
  }

  out->ascent = (float) extents.ascender / 64.0f;
  descender = (float) extents.descender / 64.0f;
  out->descent = descender < 0.0f ? -descender : descender;
  out->line_gap = (float) extents.line_gap / 64.0f;
  out->leading = out->line_gap;
  out->x_height = ta_hb_ot_metric(face->hb_font,
    HB_OT_METRICS_TAG_X_HEIGHT);
  out->cap_height = ta_hb_ot_metric(face->hb_font,
    HB_OT_METRICS_TAG_CAP_HEIGHT);
  return TA_TEXT_OK;
}

/*============================================================================
** shaping
**============================================================================*/

static int ta_hb_shape(void *user, void *face_pointer, const ta_TextRun *run,
  ta_ShapedGlyph *glyphs, uint32_t glyph_capacity, uint32_t *glyph_count,
  float *advance_x)
{
  ta_hb_Backend *hb = (ta_hb_Backend *) user;
  ta_hb_Face *face = (ta_hb_Face *) face_pointer;
  hb_feature_t features[4];
  unsigned feature_count;
  unsigned int length = 0;
  hb_glyph_info_t *infos;
  hb_glyph_position_t *positions;
  float total = 0.0f;
  uint32_t i;
  int result;

  if (!hb || !hb->buffer || !face || !face->hb_font || !run ||
      !glyph_count || !advance_x) {
    return TA_TEXT_ERROR_INVALID;
  }
  *glyph_count = 0;
  *advance_x = 0.0f;
  if (!(run->style.size > 0.0f)) { return TA_TEXT_ERROR_INVALID; }
  if (run->length > (uint32_t) INT_MAX) { return TA_TEXT_ERROR_INVALID; }
  if (run->length > 0 && !run->text) { return TA_TEXT_ERROR_INVALID; }
  if (glyph_capacity > 0 && !glyphs) { return TA_TEXT_ERROR_INVALID; }

  result = ta_hb_prepare_logical_size(face, run->style.size);
  if (result != TA_TEXT_OK) { return result; }

  /*
  ** hb_buffer_reset clears previous contents and segment properties while
  ** keeping the buffer's allocated storage.
  */
  hb_buffer_reset(hb->buffer);
  hb_buffer_set_cluster_level(hb->buffer,
    HB_BUFFER_CLUSTER_LEVEL_MONOTONE_GRAPHEMES);
  if (run->length > 0) {
    hb_buffer_add_utf8(hb->buffer, run->text, (int) run->length, 0,
      (int) run->length);
  }
  if (run->script != 0) {
    hb_buffer_set_script(hb->buffer, (hb_script_t) run->script);
  }
  if (run->language != 0) {
    hb_buffer_set_language(hb->buffer,
      ta_hb_language_from_tag(run->language));
  }
  hb_buffer_guess_segment_properties(hb->buffer);
  hb_buffer_set_direction(hb->buffer, HB_DIRECTION_LTR);

  feature_count = ta_hb_features(run->style.features, features);
  hb_shape(face->hb_font, hb->buffer, features, feature_count);

  if (!hb_buffer_allocation_successful(hb->buffer)) {
    return TA_TEXT_ERROR_BACKEND;
  }
  length = hb_buffer_get_length(hb->buffer);
  if (length > glyph_capacity) {
    *glyph_count = length;
    return TA_TEXT_ERROR_OVERFLOW;
  }

  infos = hb_buffer_get_glyph_infos(hb->buffer, NULL);
  positions = hb_buffer_get_glyph_positions(hb->buffer, NULL);
  if (length > 0 && (!infos || !positions)) {
    return TA_TEXT_ERROR_BACKEND;
  }

  for (i = 0; i < length; i++) {
    ta_ShapedGlyph *glyph = &glyphs[i];
    glyph->glyph = infos[i].codepoint;
    glyph->cluster = infos[i].cluster;
    glyph->advance_x = (float) positions[i].x_advance / 64.0f;
    glyph->advance_y = (float) positions[i].y_advance / 64.0f;
    glyph->offset_x = (float) positions[i].x_offset / 64.0f;
    glyph->offset_y = (float) positions[i].y_offset / 64.0f;
    total += glyph->advance_x;
  }
  *glyph_count = length;
  *advance_x = total;
  return TA_TEXT_OK;
}

/*============================================================================
** rasterization
**============================================================================*/

static void ta_hb_copy_gray(const FT_Bitmap *bitmap, uint8_t *pixels,
  uint32_t width, uint32_t height)
{
  ptrdiff_t stride = (ptrdiff_t) bitmap->pitch;
  uint32_t y;
  for (y = 0; y < height; y++) {
    const uint8_t *source = bitmap->buffer + (ptrdiff_t) y * stride;
    memcpy(pixels + (size_t) y * width, source, width);
  }
}

static void ta_hb_copy_mono(const FT_Bitmap *bitmap, uint8_t *pixels,
  uint32_t width, uint32_t height)
{
  ptrdiff_t stride = (ptrdiff_t) bitmap->pitch;
  uint32_t y;
  for (y = 0; y < height; y++) {
    const uint8_t *source = bitmap->buffer + (ptrdiff_t) y * stride;
    uint8_t *row = pixels + (size_t) y * width;
    uint32_t x;
    for (x = 0; x < width; x++) {
      row[x] = (source[x >> 3] & (0x80u >> (x & 7u))) ? 255u : 0u;
    }
  }
}

static void ta_hb_copy_bgra(const FT_Bitmap *bitmap, uint8_t *pixels,
  uint32_t width, uint32_t height)
{
  ptrdiff_t stride = (ptrdiff_t) bitmap->pitch;
  uint32_t y;
  for (y = 0; y < height; y++) {
    const uint8_t *source;
    uint8_t *row = pixels + (size_t) y * width * 4u;
    uint32_t x;
    if (stride >= 0) {
      source = bitmap->buffer + (ptrdiff_t) y * stride;
    } else {
      source = bitmap->buffer + (ptrdiff_t) (height - 1 - y) * (-stride);
    }
    for (x = 0; x < width; x++) {
      uint32_t blue = source[x * 4u + 0u];
      uint32_t green = source[x * 4u + 1u];
      uint32_t red = source[x * 4u + 2u];
      uint32_t alpha = source[x * 4u + 3u];
      if (alpha == 0) {
        row[x * 4u + 0u] = 0;
        row[x * 4u + 1u] = 0;
        row[x * 4u + 2u] = 0;
        row[x * 4u + 3u] = 0;
        continue;
      }
      /* FreeType color bitmaps are premultiplied BGRA; Taushi textures carry
      ** straight RGBA so tinting and alpha blending stay consistent. */
      if (alpha < 255u) {
        red = (red * 255u + alpha / 2u) / alpha;
        green = (green * 255u + alpha / 2u) / alpha;
        blue = (blue * 255u + alpha / 2u) / alpha;
        if (red > 255u) { red = 255u; }
        if (green > 255u) { green = 255u; }
        if (blue > 255u) { blue = 255u; }
      }
      row[x * 4u + 0u] = (uint8_t) red;
      row[x * 4u + 1u] = (uint8_t) green;
      row[x * 4u + 2u] = (uint8_t) blue;
      row[x * 4u + 3u] = (uint8_t) alpha;
    }
  }
}

static int ta_hb_rasterize(void *user, void *face_pointer,
  const ta_GlyphRasterDesc *desc, ta_GlyphBitmap *out)
{
  ta_hb_Backend *hb = (ta_hb_Backend *) user;
  ta_hb_Face *face = (ta_hb_Face *) face_pointer;
  FT_Face ft_face;
  FT_GlyphSlot slot;
  FT_Bitmap *bitmap;
  FT_F26Dot6 char_size;
  uint32_t width;
  uint32_t height;
  size_t required;

  if (!hb || !face || !face->ft_face || !desc || !out) {
    return TA_TEXT_ERROR_INVALID;
  }
  out->width = 0;
  out->height = 0;
  out->pitch = 0;
  out->bearing_x = 0;
  out->bearing_y = 0;
  out->advance = 0.0f;
  out->format = TA_GLYPH_FORMAT_A8;

  if (!(desc->size > 0.0f) || !(desc->scale > 0.0f)) {
    return TA_TEXT_ERROR_INVALID;
  }
  ft_face = face->ft_face;
  if ((uint64_t) desc->glyph >= (uint64_t) ft_face->num_glyphs) {
    return TA_TEXT_ERROR_INVALID;
  }
  if (!ta_hb_char_size_from_points(desc->size * desc->scale, &char_size)) {
    return TA_TEXT_ERROR_INVALID;
  }
  if (FT_Set_Char_Size(ft_face, 0, char_size, 72, 72) != 0) {
    return TA_TEXT_ERROR_BACKEND;
  }
  {
    FT_Int32 load_flags = FT_LOAD_DEFAULT | FT_LOAD_TARGET_NORMAL |
      FT_LOAD_COLOR;
    if (desc->flags & TA_GLYPH_RASTER_UNHINTED) {
      load_flags = FT_LOAD_NO_HINTING | FT_LOAD_COLOR;
    } else if (desc->flags & TA_GLYPH_RASTER_LIGHT_HINT) {
      load_flags = FT_LOAD_TARGET_LIGHT | FT_LOAD_COLOR;
    }
    if (FT_Load_Glyph(ft_face, desc->glyph, load_flags) != 0) {
      return TA_TEXT_ERROR_BACKEND;
    }
  }

  slot = ft_face->glyph;
  if (slot->format != FT_GLYPH_FORMAT_BITMAP) {
    if (slot->format != FT_GLYPH_FORMAT_OUTLINE) {
      return TA_TEXT_ERROR_BACKEND;
    }
    /* Shift the outline before rasterizing so the mask already carries the
    ** subpixel phase and the quad can sit on an integer pixel origin. */
    if (desc->phase_x != 0.0f || desc->phase_y != 0.0f) {
      FT_Pos shift_x = (FT_Pos) ((desc->phase_x * 64.0f) >= 0.0f ?
        (desc->phase_x * 64.0f + 0.5f) : (desc->phase_x * 64.0f - 0.5f));
      FT_Pos shift_y = (FT_Pos) ((desc->phase_y * 64.0f) >= 0.0f ?
        (desc->phase_y * 64.0f + 0.5f) : (desc->phase_y * 64.0f - 0.5f));
      FT_Outline_Translate(&slot->outline, shift_x, -shift_y);
    }
    if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL) != 0) {
      return TA_TEXT_ERROR_BACKEND;
    }
  }
  bitmap = &slot->bitmap;

  width = bitmap->width;
  height = bitmap->rows;
  out->width = width;
  out->height = height;
  out->pitch = width;
  out->bearing_x = slot->bitmap_left;
  out->bearing_y = slot->bitmap_top;
  out->advance = (float) slot->advance.x / 64.0f;

  /* Whitespace and other empty glyphs have a valid advance and no bitmap. */
  if (width == 0 || height == 0) {
    return TA_TEXT_OK;
  }
  if (bitmap->pixel_mode == FT_PIXEL_MODE_BGRA) {
    out->format = TA_GLYPH_FORMAT_RGBA8;
    out->pitch = width * 4u;
    if ((size_t) height != 0 &&
        (size_t) width > SIZE_MAX / ((size_t) height * 4u)) {
      return TA_TEXT_ERROR_OVERFLOW;
    }
    required = (size_t) width * (size_t) height * 4u;
    if (required > (size_t) out->pixel_capacity || !out->pixels) {
      return TA_TEXT_ERROR_OVERFLOW;
    }
    if (!bitmap->buffer) { return TA_TEXT_ERROR_BACKEND; }
    ta_hb_copy_bgra(bitmap, out->pixels, width, height);
    return TA_TEXT_OK;
  }
  if (bitmap->pixel_mode != FT_PIXEL_MODE_GRAY &&
      bitmap->pixel_mode != FT_PIXEL_MODE_MONO) {
    out->width = 0;
    out->height = 0;
    out->pitch = 0;
    return TA_TEXT_ERROR_BACKEND;
  }
  if ((size_t) height != 0 &&
      (size_t) width > SIZE_MAX / (size_t) height) {
    return TA_TEXT_ERROR_OVERFLOW;
  }
  required = (size_t) width * (size_t) height;
  if (required > (size_t) out->pixel_capacity || !out->pixels) {
    return TA_TEXT_ERROR_OVERFLOW;
  }
  if (!bitmap->buffer) {
    return TA_TEXT_ERROR_BACKEND;
  }

  if (bitmap->pixel_mode == FT_PIXEL_MODE_GRAY) {
    ta_hb_copy_gray(bitmap, out->pixels, width, height);
  } else {
    ta_hb_copy_mono(bitmap, out->pixels, width, height);
  }
  return TA_TEXT_OK;
}
