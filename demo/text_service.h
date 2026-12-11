#ifndef TAUSHI_DEMO_TEXT_H
#define TAUSHI_DEMO_TEXT_H

#include "taushi.h"
#include "taushi_gpu.h"

typedef struct {
  ta_TextService service;
  ta_TextureId atlas;
  uint64_t revision;
} DemoText;

int demo_text_width(const char *text, int len);
int demo_text_height(void);

/* Create the backend texture for the demo's R8 glyph/icon atlas. */
int demo_text_create_atlas(ta_Backend *backend, ta_TextureId *atlas);

/* `atlas` must be a TA_TEXTURE_R8 texture containing the 128x128 demo atlas. */
void demo_text_init(DemoText *text, ta_TextureId atlas);

#endif
