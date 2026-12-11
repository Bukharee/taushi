#ifndef TAUSHI_CORETEXT_TEXT_H
#define TAUSHI_CORETEXT_TEXT_H

#include "taushi.h"
#include "taushi_gpu.h"

typedef struct CoreTextText CoreTextText;

/* Create an anti-aliased ASCII system-font atlas rasterized at `scale`
** (2 on Retina) for a font size in logical points. The atlas is registered
** with the backend; the returned service emits glyph runs referencing it. */
CoreTextText *coretext_text_create(ta_Backend *backend, float scale,
  float font_size);
void coretext_text_destroy(CoreTextText *text);
ta_TextService *coretext_text_service(CoreTextText *text);
int coretext_text_width(CoreTextText *text, const char *str, int len);
int coretext_text_height(CoreTextText *text);

#endif
