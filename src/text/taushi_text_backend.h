/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_TEXT_BACKEND_H
#define TAUSHI_TEXT_BACKEND_H

#include "taushi_text.h"

/*
** Platform text backend ABI.
**
** A backend implements font loading, shaping and glyph rasterization. It owns
** the actual font objects; the engine owns the public face IDs and invokes the
** backend only on text changes, not in the frame path.
**
** Backends may allocate through their platform libraries. Those operations are
** resource/layout operations: create faces, build a layout, or prepare glyphs.
** The frame path only consumes cached layouts and rasterized glyphs.
*/

enum {
  TA_GLYPH_FORMAT_A8 = 0,
  TA_GLYPH_FORMAT_RGBA8
};

typedef struct {
  uint32_t glyph;
  float size;               /* logical points */
  float scale;              /* device pixels per logical point */
  /* TA_GLYPH_RASTER_* flags. Backends may ignore flags they do not support. */
  uint32_t flags;
  /* Horizontal/vertical subpixel offset of the pen in device pixels, in
  ** [0, 1). The backend rasterizes the mask already shifted by this phase so
  ** the returned quad can sit at an integer device-pixel origin. */
  float phase_x;
  float phase_y;
} ta_GlyphRasterDesc;

enum {
  /* Disable native hinting; use the font's outline at the exact ppem. */
  TA_GLYPH_RASTER_UNHINTED = 1u << 0,
  /* Prefer light/auto hinting when available. */
  TA_GLYPH_RASTER_LIGHT_HINT = 1u << 1
};

typedef struct {
  uint32_t width;
  uint32_t height;
  uint32_t pitch;           /* bytes per row */
  int32_t bearing_x;        /* device pixels from pen x to bitmap left */
  int32_t bearing_y;        /* device pixels from baseline up to bitmap top */
  float advance;            /* device pixels */
  uint32_t format;          /* TA_GLYPH_FORMAT_* */
  uint8_t *pixels;
  uint32_t pixel_capacity;
} ta_GlyphBitmap;

/*
** Shape one UTF-8 run.
**
** - glyphs may be NULL when glyph_capacity is zero.
** - On success, *glyph_count and *advance_x are set.
** - If the run needs more glyphs than glyph_capacity, set *glyph_count to the
**   required count and return TA_TEXT_ERROR_OVERFLOW. The engine treats that
**   as a layout budget failure.
** - Advances are in logical points and do not include letter tracking; the
**   engine applies tracking after shaping.
** - cluster is the UTF-8 byte offset. If the backend cannot provide byte
**   offsets it must return TA_TEXT_ERROR_BACKEND rather than inventing them.
**
** Rasterize one glyph at `size * scale` device pixels.
**
** - Return A8 coverage or RGBA8 color.
** - The returned pixels must fit in pixel_capacity. If they do not, set the
**   required width/height/pitch and return TA_TEXT_ERROR_OVERFLOW.
** - bearing_y is positive upward from the baseline to the top of the bitmap.
** - advance is in device pixels.
*/
typedef struct {
  const char *name;
  void *user;

  int (*create_face)(void *user, const ta_FontDesc *desc, void **out_face);
  void (*destroy_face)(void *user, void *face);

  int (*metrics)(void *user, void *face, float size, ta_FontMetrics *out);

  int (*shape)(void *user, void *face, const ta_TextRun *run,
    ta_ShapedGlyph *glyphs, uint32_t glyph_capacity, uint32_t *glyph_count,
    float *advance_x);

  int (*rasterize)(void *user, void *face, const ta_GlyphRasterDesc *desc,
    ta_GlyphBitmap *out);
} ta_TextBackendVTable;

struct ta_TextBackend {
  const ta_TextBackendVTable *vt;
  void *user;
};

/*
** Convenience entry point for glyph caches and composition renderers. The
** engine resolves the public face ID and calls the backend rasterizer. The
** operation is a resource/prepare step, not a per-frame call.
*/
int ta_text_engine_rasterize_glyph(ta_TextEngine *engine,
  ta_FontFaceId face, const ta_GlyphRasterDesc *desc, ta_GlyphBitmap *out);

#endif
