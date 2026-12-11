/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_TEXT_UI_H
#define TAUSHI_TEXT_UI_H

#include "taushi.h"
#include "taushi_gpu.h"
#include "taushi_glyph_cache.h"
#include "taushi_text.h"

/*
** Bridge between the text engine and the immediate-mode UI display list.
**
** The renderer owns one style/face for UI text and one backend texture per
** glyph-cache page. Layout and glyph rasterization are cached; drawing only
** looks up cached glyphs and appends ta_Glyph runs.
**
** Icons are not handled here. A host can keep a separate icon atlas and
** compose its own ta_TextService callbacks around ta_text_ui_service().
*/

typedef struct ta_TextUi ta_TextUi;

typedef struct {
  ta_Backend *backend;
  ta_TextEngine *engine;       /* must outlive the renderer */
  ta_GlyphCache *glyphs;       /* must outlive the renderer */
  ta_FontFaceId face;
  float size;                  /* logical points */
  float scale;                 /* device pixels per point */
  uint32_t page_capacity;      /* >= ta_glyph_cache page capacity in use */
} ta_TextUiConfig;

ta_TextUi *ta_text_ui_create(ta_MemoryArena *arena,
  const ta_TextUiConfig *config);
void ta_text_ui_destroy(ta_TextUi *ui);

/*
** Call once before building a frame, before any ta_text_ui_width() calls or
** ta_TextService callbacks. Resets the layout cache's per-frame use marks.
*/
void ta_text_ui_begin_frame(ta_TextUi *ui);

int ta_text_ui_width(ta_TextUi *ui, const char *text, int length);
int ta_text_ui_height(ta_TextUi *ui);

/*
** Shape and rasterize printable ASCII so the first UI frame does not create
** glyph pages. Resource operation; call at boot or after changing scale.
*/
int ta_text_ui_prewarm_ascii(ta_TextUi *ui);

ta_TextService *ta_text_ui_service(ta_TextUi *ui);
int ta_text_ui_last_error(const ta_TextUi *ui);

#endif
