/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_TEXT_H
#define TAUSHI_TEXT_H

#include <stddef.h>
#include <stdint.h>
#include "taushi_memory.h"

/*
** Portable text model.
**
** The core owns text documents, style resolution, layout, caching and glyph
** keys. Platform text backends own font parsing, shaping and rasterization.
** A backend can be Core Text, DirectWrite, or HarfBuzz + FreeType. The core
** never includes a platform text header and never shapes a string itself.
**
** Layout is in logical points and is independent of the device scale. Glyph
** rasterization is a separate operation keyed by logical size and device
** scale, so the same layout can be rendered to a Retina UI, a 1080p preview or
** an 8K export without re-laying out the text.
*/

#define TA_FONT_FACE_NONE 0u
#define TA_TEXT_LAYOUT_NONE 0u

typedef uint32_t ta_FontFaceId;
typedef uint32_t ta_TextLayoutId;

typedef struct ta_TextEngine ta_TextEngine;
typedef struct ta_TextBackend ta_TextBackend;

/*============================================================================
** fonts and styles
**============================================================================*/

enum {
  TA_FONT_WEIGHT_NORMAL = 400,
  TA_FONT_WEIGHT_BOLD   = 700,
  TA_FONT_WIDTH_NORMAL  = 100,
  TA_FONT_SLANT_UPRIGHT = 0,
  TA_FONT_SLANT_ITALIC  = 1
};

enum {
  /* Ask the backend for the platform UI font. `family` may be NULL. */
  TA_FONT_FLAG_SYSTEM_UI       = 1u << 0,
  /* The backend may synthesize these if no real face matches. */
  TA_FONT_FLAG_SYNTHETIC_BOLD  = 1u << 1,
  TA_FONT_FLAG_SYNTHETIC_ITALIC = 1u << 2
};

typedef struct {
  /*
  ** Optional family name for a platform font lookup. A bundled-font backend
  ** can ignore it when `data` is present.
  */
  const char *family;
  /*
  ** Optional font-file bytes. The memory must stay valid for the lifetime of
  ** the face. The engine and backend do not copy large font files.
  */
  const void *data;
  size_t data_size;
  uint32_t face_index;      /* TTC/OTC face index */
  uint16_t weight;          /* 100..900 */
  uint16_t width;           /* 50..200, 100 = normal */
  uint16_t slant;           /* TA_FONT_SLANT_* */
  uint16_t flags;           /* TA_FONT_FLAG_* */
} ta_FontDesc;

typedef struct {
  float ascent;
  float descent;            /* positive distance below the baseline */
  float leading;
  float line_gap;
  float x_height;
  float cap_height;
} ta_FontMetrics;

typedef struct {
  ta_FontFaceId face;
  float size;               /* logical points */
  float tracking;           /* extra advance per glyph, in points */
  float line_height;        /* 0 = backend/font default */
  uint32_t features;        /* TA_TEXT_FEATURE_* */
} ta_TextStyle;

enum {
  TA_TEXT_FEATURE_KERNING     = 1u << 0,
  TA_TEXT_FEATURE_LIGATURES   = 1u << 1,
  TA_TEXT_FEATURE_CONTEXTUAL  = 1u << 2,
  TA_TEXT_FEATURE_TABULAR     = 1u << 3
};

#define TA_TEXT_FEATURE_DEFAULT \
  (TA_TEXT_FEATURE_KERNING | TA_TEXT_FEATURE_LIGATURES | \
   TA_TEXT_FEATURE_CONTEXTUAL)

/*============================================================================
** shaping
**============================================================================*/

typedef struct {
  uint32_t glyph;           /* backend/font glyph index */
  uint32_t cluster;         /* UTF-8 byte offset in the shaped text */
  float advance_x;
  float advance_y;
  float offset_x;           /* kerning/placement offset from the pen */
  float offset_y;
} ta_ShapedGlyph;

typedef struct {
  const char *text;         /* UTF-8, not copied by the backend */
  uint32_t length;          /* bytes */
  ta_TextStyle style;
  uint32_t script;          /* 0 = backend guess */
  uint32_t language;        /* 0 = backend default */
} ta_TextRun;

/*============================================================================
** layout
**============================================================================*/

typedef enum {
  TA_TEXT_ALIGN_LEFT = 0,
  TA_TEXT_ALIGN_CENTER,
  TA_TEXT_ALIGN_RIGHT
} ta_TextAlign;

typedef enum {
  TA_TEXT_WRAP_NONE = 0,
  TA_TEXT_WRAP_WORD,
  TA_TEXT_WRAP_CHAR
} ta_TextWrap;

enum {
  TA_TEXT_LAYOUT_LTR = 0,
  TA_TEXT_LAYOUT_RTL = 1
};

typedef struct {
  float max_width;          /* 0 = unbounded */
  float line_height;        /* 0 = use the style/font line height */
  float tab_width;          /* 0 = four space advances */
  uint16_t align;           /* ta_TextAlign */
  uint16_t wrap;            /* ta_TextWrap */
  uint16_t direction;       /* TA_TEXT_LAYOUT_LTR (RTL is reserved) */
  uint16_t flags;
} ta_TextLayoutConstraints;

typedef struct {
  uint32_t start;           /* byte offset, inclusive */
  uint32_t end;             /* byte offset, exclusive */
  ta_TextStyle style;
} ta_TextSpan;

typedef struct {
  uint32_t glyph;           /* backend glyph index */
  uint32_t cluster;         /* UTF-8 byte offset into layout text */
  uint16_t style;           /* index into ta_TextLayout.styles */
  uint16_t flags;
  float x;                  /* pen x, including line alignment and offsets */
  float y;                  /* baseline y within the layout */
  float advance;            /* x advance after tracking */
  /* Face that produced this glyph. Equals the style face unless a missing
  ** glyph was supplied by a fallback face. */
  ta_FontFaceId face;
} ta_TextGlyph;

typedef struct {
  float x;
  float y;                  /* top of the line */
  float width;
  float height;
  float baseline;           /* baseline y within the layout */
  uint32_t first_glyph;
  uint32_t glyph_count;
  uint32_t first_cluster;
  uint32_t cluster_count;
} ta_TextLine;

typedef struct {
  const char *text;         /* layout-owned copy */
  uint32_t text_length;
  ta_TextGlyph *glyphs;
  uint32_t glyph_count;
  ta_TextLine *lines;
  uint32_t line_count;
  ta_TextStyle *styles;
  uint32_t style_count;
  float width;
  float height;
} ta_TextLayout;

typedef struct {
  const char *text;         /* UTF-8 */
  uint32_t length;          /* bytes */
  ta_TextStyle base_style;
  const ta_TextSpan *spans; /* sorted, non-overlapping, may be NULL */
  uint32_t span_count;
  ta_TextLayoutConstraints constraints;
} ta_TextLayoutDesc;

typedef struct {
  uint32_t cluster;         /* UTF-8 byte offset */
  uint32_t line;            /* line index */
  float x;
  float y;
  float height;
} ta_TextCaret;

typedef struct {
  uint32_t layout_capacity;
  uint32_t glyphs_per_layout;
  uint32_t lines_per_layout;
  uint32_t styles_per_layout;
  uint32_t text_bytes_per_layout;
  uint32_t face_capacity;
} ta_TextEngineConfig;

enum {
  TA_TEXT_OK = 0,
  TA_TEXT_ERROR_INVALID = -1,
  TA_TEXT_ERROR_CAPACITY = -2,
  TA_TEXT_ERROR_OVERFLOW = -3,
  TA_TEXT_ERROR_BACKEND = -4,
  TA_TEXT_ERROR_MISSING_FACE = -5
};

typedef struct {
  uint32_t faces;
  uint32_t layouts_built;
  uint32_t layouts_cached;
  uint32_t evictions;
  uint32_t overflows;
  uint32_t glyphs_laid_out;
} ta_TextEngineStats;

#define TA_TEXT_DEFAULT_LAYOUTS       32
#define TA_TEXT_DEFAULT_GLYPHS        512
#define TA_TEXT_DEFAULT_LINES         64
#define TA_TEXT_DEFAULT_STYLES        8
#define TA_TEXT_DEFAULT_TEXT_BYTES    1024
#define TA_TEXT_DEFAULT_FACES         16
#define TA_TEXT_FALLBACK_CAPACITY     8

/*============================================================================
** engine
**============================================================================*/

/* A NULL config uses the TA_TEXT_DEFAULT_* values. */
size_t ta_text_engine_memory_required(const ta_TextEngineConfig *config);

/*
** The arena must be persistent for as long as the engine lives. The backend
** and its user data must outlive the engine. Creation rolls the arena back on
** failure and returns NULL.
*/
ta_TextEngine *ta_text_engine_create(ta_MemoryArena *arena,
  ta_TextBackend *backend, const ta_TextEngineConfig *config);

/*
** Calls the backend's destroy_face for every live face. It does not free the
** arena or the backend. Layout storage is arena-owned.
*/
void ta_text_engine_destroy(ta_TextEngine *engine);

ta_FontFaceId ta_text_face_create(ta_TextEngine *engine,
  const ta_FontDesc *desc);
int ta_text_face_metrics(ta_TextEngine *engine, ta_FontFaceId face,
  float size, ta_FontMetrics *out);

/*
** Install an ordered fallback face chain (tried in order when the primary
** face shapes a cluster as .notdef glyph 0). The engine copies the IDs.
** Existing cached layouts are rebuilt against the new chain. Pass count = 0
** to clear the chain. Returns TA_TEXT_OK or an error code.
*/
int ta_text_engine_set_fallbacks(ta_TextEngine *engine,
  const ta_FontFaceId *faces, uint32_t count);
uint32_t ta_text_engine_fallback_count(const ta_TextEngine *engine);
ta_FontFaceId ta_text_engine_fallback_at(const ta_TextEngine *engine,
  uint32_t index);

/*
** Mark all cached layouts as unused. Call once at the start of a frame so the
** cache can evict layouts that are no longer on screen. Handles remain valid
** until their slot is reused; always re-fetch a layout each frame.
*/
void ta_text_engine_begin_frame(ta_TextEngine *engine);

/*
** Return a cached layout for the description. The cache hashes the text, the
** resolved styles and the constraints. New layouts are built inside the
** fixed engine storage; no allocation happens after engine creation.
**
** Returns TA_TEXT_LAYOUT_NONE on invalid input or when no slot can be evicted
** this frame. A layout that overflows its configured glyph/line/text budget
** sets TA_TEXT_ERROR_OVERFLOW and increments stats->overflows.
*/
ta_TextLayoutId ta_text_layout_get(ta_TextEngine *engine,
  const ta_TextLayoutDesc *desc);

/* Returns NULL for an invalid or stale handle. */
const ta_TextLayout *ta_text_layout_ptr(ta_TextEngine *engine,
  ta_TextLayoutId layout);

/*
** LTR caret geometry. `hit_test` finds the nearest cluster boundary for a
** point in layout coordinates. `caret` returns the caret for a byte cluster.
** RTL/vertical layout is reserved by the constraint API and not handled here.
*/
int ta_text_layout_hit_test(const ta_TextLayout *layout, float x, float y,
  ta_TextCaret *out);
int ta_text_layout_caret(const ta_TextLayout *layout, uint32_t cluster,
  ta_TextCaret *out);

int ta_text_engine_last_error(const ta_TextEngine *engine);
const ta_TextEngineStats *ta_text_engine_stats(const ta_TextEngine *engine);

/*============================================================================
** small helpers
**============================================================================*/

static inline ta_TextLayoutConstraints ta_text_constraints_default(void) {
  ta_TextLayoutConstraints c;
  c.max_width = 0.0f;
  c.line_height = 0.0f;
  c.tab_width = 0.0f;
  c.align = TA_TEXT_ALIGN_LEFT;
  c.wrap = TA_TEXT_WRAP_NONE;
  c.direction = TA_TEXT_LAYOUT_LTR;
  c.flags = 0;
  return c;
}

static inline ta_TextStyle ta_text_style_default(ta_FontFaceId face,
  float size)
{
  ta_TextStyle s;
  s.face = face;
  s.size = size;
  s.tracking = 0.0f;
  s.line_height = 0.0f;
  s.features = TA_TEXT_FEATURE_DEFAULT;
  return s;
}

#endif
