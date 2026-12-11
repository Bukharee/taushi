#include <string.h>
#include "text_service.h"
#include "atlas.inl"

static int draw_text(void *user, ta_Context *ctx, ta_Font font,
  const char *text, int len, ta_Vec2 pos, ta_Color color, ta_Rect bounds)
{
  DemoText *dt = (DemoText*) user;
  ta_Glyph glyphs[64];
  int count = 0;
  int x = pos.x;
  int i;
  (void) font;

  for (i = 0; i < len && text[i]; i++) {
    ta_Rect src;
    ta_Glyph *g;
    if (((unsigned char) text[i] & 0xc0) == 0x80) { continue; }
    src = atlas[ATLAS_FONT + ta_min((unsigned char) text[i], 127)];
    g = &glyphs[count++];
    g->x = (float) x;
    g->y = (float) pos.y;
    g->w = (float) src.w;
    g->h = (float) src.h;
    g->u0 = src.x / (float) ATLAS_WIDTH;
    g->v0 = src.y / (float) ATLAS_HEIGHT;
    g->u1 = (src.x + src.w) / (float) ATLAS_WIDTH;
    g->v1 = (src.y + src.h) / (float) ATLAS_HEIGHT;
    x += src.w;
    if (count == (int) (sizeof(glyphs) / sizeof(glyphs[0]))) {
      ta_push_glyphs(ctx, bounds, dt->atlas, color, glyphs, count);
      count = 0;
    }
  }
  if (count) {
    ta_push_glyphs(ctx, bounds, dt->atlas, color, glyphs, count);
  }
  ta_texture_used(ctx, dt->atlas, dt->revision);
  return 1;
}


static int draw_icon(void *user, ta_Context *ctx, int id,
  ta_Rect rect, ta_Color color)
{
  DemoText *dt = (DemoText*) user;
  ta_Glyph g;
  ta_Rect src = atlas[id];
  int x = rect.x + (rect.w - src.w) / 2;
  int y = rect.y + (rect.h - src.h) / 2;
  g.x = (float) x;
  g.y = (float) y;
  g.w = (float) src.w;
  g.h = (float) src.h;
  g.u0 = src.x / (float) ATLAS_WIDTH;
  g.v0 = src.y / (float) ATLAS_HEIGHT;
  g.u1 = (src.x + src.w) / (float) ATLAS_WIDTH;
  g.v1 = (src.y + src.h) / (float) ATLAS_HEIGHT;
  ta_push_glyphs(ctx, rect, dt->atlas, color, &g, 1);
  ta_texture_used(ctx, dt->atlas, dt->revision);
  return 1;
}


int demo_text_width(const char *text, int len) {
  int res = 0;
  int i;
  for (i = 0; text[i] && (len < 0 || i < len); i++) {
    if (((unsigned char) text[i] & 0xc0) == 0x80) { continue; }
    res += atlas[ATLAS_FONT + ta_min((unsigned char) text[i], 127)].w;
  }
  return res;
}


int demo_text_height(void) {
  return 18;
}


int demo_text_create_atlas(ta_Backend *backend, ta_TextureId *atlas_id) {
  ta_TextureDesc desc;
  desc.width = ATLAS_WIDTH;
  desc.height = ATLAS_HEIGHT;
  desc.format = TA_TEXTURE_R8;
  desc.flags = 0;
  desc.native = (void*) atlas_texture;
  return backend->vt->create_texture(backend, &desc, atlas_id);
}


void demo_text_init(DemoText *text, ta_TextureId atlas_id) {
  text->service.user = text;
  text->service.draw_text = draw_text;
  text->service.draw_icon = draw_icon;
  text->atlas = atlas_id;
  text->revision = 1;
}
