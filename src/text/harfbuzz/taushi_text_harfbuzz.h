/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_TEXT_HARFBUZZ_H
#define TAUSHI_TEXT_HARFBUZZ_H

#include "taushi_memory.h"
#include "taushi_text_backend.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
** Optional deterministic HarfBuzz + FreeType text backend.
**
** Memory and lifetime:
** - The ta_TextBackend object and its private user data are pushed from
**   `arena` during creation, so the arena must outlive the backend.
** - FT_Library, FT_Face, hb_font_t and the reusable hb_buffer_t are
**   third-party resources created at resource/boot boundaries. Destroy
**   releases them; it does not free the arena and does not free font bytes.
** - A font's post-creation memory cost is one arena face record plus the
**   FreeType/HarfBuzz objects for that face. Shape and rasterize do not push
**   arena memory. The backend reuses one HarfBuzz buffer for every shape call.
** - Faces must be destroyed before the backend.
**
** Font data:
** - ta_FontDesc.data is not copied. FreeType reads from those bytes for the
**   lifetime of the face, so they must stay valid and unchanged until the
**   face is destroyed. The caller owns the bytes.
**
** Threading:
** - The backend is single-threaded. It owns one hb_buffer_t, and metrics,
**   shape and rasterize temporarily change the shared FreeType face size.
**   Do not call one face from multiple threads concurrently.
**
** Coordinates:
** - metrics and shape output are logical points.
** - rasterize output is device pixels at size * scale, 72 dpi, A8 coverage.
** - ta_TextRun.script, when nonzero, is a HarfBuzz script tag
**   (for example HB_TAG('L','a','t','n')). ta_TextRun.language, when nonzero,
**   is a packed four-byte ISO 639 tag with the first character in the most
**   significant byte (for example HB_TAG('e','n',0,0)).
** - Color (BGRA) glyphs are not converted to coverage. They return
**   TA_TEXT_ERROR_BACKEND because the public error enum has no separate
**   unsupported-code value.
*/

/*
** Create a backend from `arena`. The arena must be initialized and remain
** valid until after ta_text_harfbuzz_backend_destroy(). Creation rolls the
** arena back on failure and returns NULL.
*/
ta_TextBackend *ta_text_harfbuzz_backend_create(ta_MemoryArena *arena);

/*
** Release the reusable HarfBuzz buffer and the FreeType library. The backend
** and user records stay in the arena but must not be used again. Does not
** free the arena, face objects or font data; destroy every face first.
*/
void ta_text_harfbuzz_backend_destroy(ta_TextBackend *backend);

#ifdef __cplusplus
}
#endif

#endif
