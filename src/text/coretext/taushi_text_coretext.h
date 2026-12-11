/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_TEXT_CORETEXT_H
#define TAUSHI_TEXT_CORETEXT_H

#include "taushi_text_backend.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
** Optional macOS Core Text text backend.
**
** The backend struct, its user data and every face struct come from `arena`.
** The arena must stay alive for as long as the backend and any face are used.
** Core Text/Core Foundation objects are retained by those structs and are
** released by destroy_face() or by ta_text_coretext_backend_destroy(); neither
** function frees arena memory.
**
** create_face supports the system UI font (TA_FONT_FLAG_SYSTEM_UI) or a family
** name, with weight/width/slant resolved through a Core Text descriptor. Font
** file bytes in ta_FontDesc.data are not supported and produce
** TA_TEXT_ERROR_INVALID. An unknown family produces TA_TEXT_ERROR_MISSING_FACE.
** The synthetic bold/italic flags are not separately synthesized; the resolved
** Core Text face traits are used.
**
** Shaping uses CTLine and returns UTF-8 byte cluster offsets. Core Text may
** split a run into fallback-font runs; those glyph IDs belong to the fallback
** font, while the current text engine rasterizes with the face's base font, so
** fallback glyphs are not renderable yet. Shaping is LTR-oriented; the text
** API reserves RTL layout. Kerning and ligature feature bits are honored;
** contextual and tabular feature bits currently use Core Text defaults. The
** script/language hints in ta_TextRun are not used; Core Text infers them.
** Shaping uses a temporary arena scope for the cluster map and run buffers;
** an exhausted arena returns TA_TEXT_ERROR_CAPACITY.
**
** Rasterization returns A8 coverage at size * scale device pixels. CGBitmap
** context rows are top-down and are returned without flipping. Whitespace or
** otherwise empty glyphs return a zero-size bitmap and a valid advance. The
** rasterizer always produces A8; glyph flags and RGBA8 are not used yet.
**
** The backend is not thread-safe. Link with CoreText and CoreGraphics.
*/

/* Returns NULL on failure. Rolls the arena back to its previous position. */
ta_TextBackend *ta_text_coretext_backend_create(ta_MemoryArena *arena);

/*
** Release the Core Text objects owned by the backend and by faces that were
** not already destroyed through the vtable. The backend and face memory remains
** arena-owned, so reset the arena after destroying the engine and backend.
*/
void ta_text_coretext_backend_destroy(ta_TextBackend *backend);

#ifdef __cplusplus
}
#endif

#endif
