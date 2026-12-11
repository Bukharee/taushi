#include <string.h>
#include "text_service.h"
#include "atlas.inl"

static int draw_text(void *user, ta_Context *context, ta_Font font,
  const char *string, int length, ta_Vec2 position, ta_Color color,
  ta_Rect bounds)
{
  DemoText *demo_text = (DemoText*) user;
  ta_Glyph glyphs[64];
  int count = 0;
  int x = position.x;
  int index;
  (void) font;

  for (index = 0; index < length && string[index]; index++) {
    ta_Rect source_rect;
    ta_Glyph *glyph;
    if (((unsigned char) string[index] & 0xc0) == 0x80) { continue; }
    source_rect = atlas[ATLAS_FONT + ta_min((unsigned char) string[index], 127)];
    glyph = &glyphs[count++];
    glyph->x = (float) x;
    glyph->y = (float) position.y;
    glyph->w = (float) source_rect.w;
    glyph->h = (float) source_rect.h;
    glyph->u0 = source_rect.x / (float) ATLAS_WIDTH;
    glyph->v0 = source_rect.y / (float) ATLAS_HEIGHT;
    glyph->u1 = (source_rect.x + source_rect.w) / (float) ATLAS_WIDTH;
    glyph->v1 = (source_rect.y + source_rect.h) / (float) ATLAS_HEIGHT;
    x += source_rect.w;
    if (count == (int) (sizeof(glyphs) / sizeof(glyphs[0]))) {
      ta_push_glyphs(context, bounds, demo_text->atlas, color, glyphs, count);
      count = 0;
    }
  }
  if (count) {
    ta_push_glyphs(context, bounds, demo_text->atlas, color, glyphs, count);
  }
  ta_texture_used(context, demo_text->atlas, demo_text->revision);
  return 1;
}


static int draw_icon(void *user, ta_Context *context, int id,
  ta_Rect rect, ta_Color color)
{
  DemoText *demo_text = (DemoText*) user;
  ta_Glyph glyph;
  ta_Rect source_rect = atlas[id];
  int x = rect.x + (rect.w - source_rect.w) / 2;
  int y = rect.y + (rect.h - source_rect.h) / 2;
  glyph.x = (float) x;
  glyph.y = (float) y;
  glyph.w = (float) source_rect.w;
  glyph.h = (float) source_rect.h;
  glyph.u0 = source_rect.x / (float) ATLAS_WIDTH;
  glyph.v0 = source_rect.y / (float) ATLAS_HEIGHT;
  glyph.u1 = (source_rect.x + source_rect.w) / (float) ATLAS_WIDTH;
  glyph.v1 = (source_rect.y + source_rect.h) / (float) ATLAS_HEIGHT;
  ta_push_glyphs(context, rect, demo_text->atlas, color, &glyph, 1);
  ta_texture_used(context, demo_text->atlas, demo_text->revision);
  return 1;
}


int demo_text_width(const char *string, int length) {
  int width = 0;
  int index;
  for (index = 0; string[index] && (length < 0 || index < length); index++) {
    if (((unsigned char) string[index] & 0xc0) == 0x80) { continue; }
    width += atlas[ATLAS_FONT + ta_min((unsigned char) string[index], 127)].w;
  }
  return width;
}


int demo_text_height(void) {
  return 18;
}


int demo_text_create_atlas(ta_Backend *backend, ta_TextureId *atlas_id) {
  ta_TextureDesc description;
  description.width = ATLAS_WIDTH;
  description.height = ATLAS_HEIGHT;
  description.format = TA_TEXTURE_R8;
  description.flags = 0;
  description.native = (void*) atlas_texture;
  return backend->vt->create_texture(backend, &description, atlas_id);
}


void demo_text_init(DemoText *demo_text, ta_TextureId atlas_id) {
  demo_text->service.user = demo_text;
  demo_text->service.draw_text = draw_text;
  demo_text->service.draw_icon = draw_icon;
  demo_text->atlas = atlas_id;
  demo_text->revision = 1;
}
