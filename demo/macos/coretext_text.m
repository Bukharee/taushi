#import <Cocoa/Cocoa.h>
#include <CoreText/CoreText.h>
#include <CoreGraphics/CoreGraphics.h>
#include <math.h>
#include <string.h>
#include "coretext_text.h"
#include "taushi_memory.h"
#include "atlas.inl"

#define ATLAS_SIZE 512
#define GLYPH_PAD 2
#define ASCII_FIRST 32
#define ASCII_LAST 126
#define ASCII_COUNT (ASCII_LAST - ASCII_FIRST + 1)

typedef struct {
  int x, y, w, h;
  int has_bitmap;
  float u0, v0, u1, v1;
  float xoff, yoff;
  float advance;
} CoreTextGlyph;

struct CoreTextText {
  ta_TextService service;
  ta_Backend *backend;
  ta_TextureId text_texture;
  ta_TextureId icon_texture;
  int height;
  float scale;
  CoreTextGlyph glyphs[ASCII_COUNT];
  unsigned char *atlas;
};

static void glyph_for_char(CoreTextText *text, unsigned char ch,
  CoreTextGlyph **glyph)
{
  int index;
  if (ch < ASCII_FIRST || ch > ASCII_LAST) { ch = '?'; }
  index = (int) ch - ASCII_FIRST;
  *glyph = &text->glyphs[index];
}


CoreTextText *coretext_text_create(ta_Backend *backend, float scale,
  float font_size)
{
  CoreTextText *text;
  CTFontRef font = NULL;
  CGContextRef context = NULL;
  const unsigned char *flipped;
  CGFloat ascent, descent, leading;
  int x = GLYPH_PAD, y = GLYPH_PAD, row_height = 0;
  int i;

  if (!backend || font_size <= 0.0f) { return NULL; }
  if (scale < 1.0f) { scale = 1.0f; }
  text = ta_memory_calloc(1, sizeof(*text));
  if (!text) { return NULL; }
  text->backend = backend;
  text->scale = scale;
  text->atlas = ta_memory_calloc(ATLAS_SIZE * ATLAS_SIZE, 1);
  if (!text->atlas) { ta_memory_free(text); return NULL; }

  font = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem,
    font_size * scale, NULL);
  if (!font) { coretext_text_destroy(text); return NULL; }
  ascent = CTFontGetAscent(font);
  descent = CTFontGetDescent(font);
  leading = CTFontGetLeading(font);
  text->height = (int) ceil((ascent + descent + leading) / scale);

  context = CGBitmapContextCreate(NULL, ATLAS_SIZE, ATLAS_SIZE, 8,
    ATLAS_SIZE, NULL, (CGBitmapInfo) kCGImageAlphaOnly);
  if (!context) { CFRelease(font); coretext_text_destroy(text); return NULL; }
  CGContextSetShouldAntialias(context, true);
  CGContextSetAllowsAntialiasing(context, true);
  CGContextSetAllowsFontSubpixelPositioning(context, true);
  CGContextSetAllowsFontSubpixelQuantization(context, false);
  CGContextSetShouldSmoothFonts(context, false);
  CGContextSetGrayFillColor(context, 1.0, 1.0);

  for (i = 0; i < ASCII_COUNT; i++) {
    unsigned char ch = (unsigned char) (ASCII_FIRST + i);
    UniChar uni = ch;
    CGGlyph glyph = 0;
    CGRect bounds;
    CGSize advance = CGSizeMake(0, 0);
    CoreTextGlyph *g = &text->glyphs[i];
    int cell_w, cell_h;

    if (!CTFontGetGlyphsForCharacters(font, &uni, &glyph, 1)) {
      continue;
    }
    CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal,
      &glyph, &advance, 1);
    g->advance = (float) (advance.width / scale);
    if (ch == ' ') { continue; }
    bounds = CTFontGetBoundingRectsForGlyphs(font,
      kCTFontOrientationHorizontal, &glyph, NULL, 1);
    if (bounds.size.width <= 0.0 || bounds.size.height <= 0.0) { continue; }

    cell_w = (int) ceil(bounds.size.width) + GLYPH_PAD * 2;
    cell_h = (int) ceil(bounds.size.height) + GLYPH_PAD * 2;
    if (cell_w > ATLAS_SIZE || cell_h > ATLAS_SIZE) { continue; }
    if (x + cell_w + GLYPH_PAD > ATLAS_SIZE) {
      x = GLYPH_PAD;
      y += row_height + GLYPH_PAD;
      row_height = 0;
    }
    if (y + cell_h + GLYPH_PAD > ATLAS_SIZE) {
      CFRelease(font);
      CGContextRelease(context);
      coretext_text_destroy(text);
      return NULL;
    }
    g->x = x;
    g->y = y;
    g->w = cell_w;
    g->h = cell_h;
    g->has_bitmap = 1;
    g->u0 = (float) x / ATLAS_SIZE;
    g->v0 = (float) y / ATLAS_SIZE;
    g->u1 = (float) (x + cell_w) / ATLAS_SIZE;
    g->v1 = (float) (y + cell_h) / ATLAS_SIZE;
    g->xoff = (float) ((bounds.origin.x - GLYPH_PAD) / scale);
    g->yoff = (float) ((ascent -
      (bounds.origin.y + bounds.size.height) - GLYPH_PAD) / scale);

    {
      CGPoint position = CGPointMake(
        x + GLYPH_PAD - bounds.origin.x,
        (ATLAS_SIZE - y - cell_h) + GLYPH_PAD - bounds.origin.y);
      CTFontDrawGlyphs(font, &glyph, &position, 1, context);
    }

    x += cell_w + GLYPH_PAD;
    if (cell_h > row_height) { row_height = cell_h; }
    (void) ch;
  }

  CGContextFlush(context);
  flipped = CGBitmapContextGetData(context);
  if (!flipped) {
    CFRelease(font);
    CGContextRelease(context);
    coretext_text_destroy(text);
    return NULL;
  }
  /* CGBitmapContext stores rows top-down even though drawing coordinates
  ** are bottom-up. Mirroring here would put every glyph off-atlas. */
  memcpy(text->atlas, flipped, (size_t) ATLAS_SIZE * ATLAS_SIZE);
  CGContextRelease(context);
  CFRelease(font);

  {
    ta_TextureDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.width = ATLAS_SIZE;
    desc.height = ATLAS_SIZE;
    desc.format = TA_TEXTURE_R8;
    desc.flags = TA_TEXTURE_SMOOTH;
    desc.native = text->atlas;
    if (!backend->vt->create_texture(backend, &desc, &text->text_texture)) {
      coretext_text_destroy(text);
      return NULL;
    }
    desc.width = ATLAS_WIDTH;
    desc.height = ATLAS_HEIGHT;
    desc.flags = 0;
    desc.native = atlas_texture;
    if (!backend->vt->create_texture(backend, &desc, &text->icon_texture)) {
      coretext_text_destroy(text);
      return NULL;
    }
  }

  text->service.user = text;
  text->service.draw_text = NULL;
  text->service.draw_icon = NULL;
  return text;
}


void coretext_text_destroy(CoreTextText *text) {
  if (!text) { return; }
  if (text->backend) {
    if (text->text_texture) {
      text->backend->vt->destroy_texture(text->backend, text->text_texture);
    }
    if (text->icon_texture) {
      text->backend->vt->destroy_texture(text->backend, text->icon_texture);
    }
  }
  ta_memory_free(text->atlas);
  ta_memory_free(text);
}


int coretext_text_width(CoreTextText *text, const char *str, int len) {
  float width = 0.0f;
  int i;
  if (!text) { return 0; }
  if (len < 0) { len = (int) strlen(str); }
  for (i = 0; i < len && str[i]; i++) {
    CoreTextGlyph *g;
    if (((unsigned char) str[i] & 0xc0) == 0x80) { continue; }
    glyph_for_char(text, (unsigned char) str[i], &g);
    width += g->advance;
  }
  return (int) ceil(width);
}


int coretext_text_height(CoreTextText *text) {
  return text ? text->height : 0;
}


static int draw_text(void *user, ta_Context *ctx, ta_Font font,
  const char *str, int len, ta_Vec2 pos, ta_Color color, ta_Rect bounds)
{
  CoreTextText *text = (CoreTextText*) user;
  ta_Glyph glyphs[64];
  int count = 0;
  float pen = 0.0f;
  int i;
  ta_Rect expanded = bounds;
  (void) font;
  if (!text) { return 0; }
  expanded.x -= 3;
  expanded.y -= 3;
  expanded.w += 6;
  expanded.h += 6;

  for (i = 0; i < len && str[i]; i++) {
    CoreTextGlyph *g;
    if (((unsigned char) str[i] & 0xc0) == 0x80) { continue; }
    glyph_for_char(text, (unsigned char) str[i], &g);
    if (g->has_bitmap) {
      ta_Glyph *out = &glyphs[count++];
      out->x = (float) pos.x + pen + g->xoff;
      out->y = (float) pos.y + g->yoff;
      out->w = (float) g->w / text->scale;
      out->h = (float) g->h / text->scale;
      out->u0 = g->u0;
      out->v0 = g->v0;
      out->u1 = g->u1;
      out->v1 = g->v1;
      if (count == (int) (sizeof(glyphs) / sizeof(glyphs[0]))) {
        ta_push_glyphs(ctx, expanded, text->text_texture, color,
          glyphs, count);
        count = 0;
      }
    }
    pen += g->advance;
  }
  if (count) {
    ta_push_glyphs(ctx, expanded, text->text_texture, color, glyphs, count);
  }
  ta_texture_used(ctx, text->text_texture, 1);
  return 1;
}


static int draw_icon(void *user, ta_Context *ctx, int id,
  ta_Rect rect, ta_Color color)
{
  CoreTextText *text = (CoreTextText*) user;
  ta_Glyph glyph;
  ta_Rect src = atlas[id];
  if (!text) { return 0; }
  glyph.x = (float) (rect.x + (rect.w - src.w) / 2);
  glyph.y = (float) (rect.y + (rect.h - src.h) / 2);
  glyph.w = (float) src.w;
  glyph.h = (float) src.h;
  glyph.u0 = (float) src.x / ATLAS_WIDTH;
  glyph.v0 = (float) src.y / ATLAS_HEIGHT;
  glyph.u1 = (float) (src.x + src.w) / ATLAS_WIDTH;
  glyph.v1 = (float) (src.y + src.h) / ATLAS_HEIGHT;
  ta_push_glyphs(ctx, rect, text->icon_texture, color, &glyph, 1);
  ta_texture_used(ctx, text->icon_texture, 1);
  return 1;
}


ta_TextService *coretext_text_service(CoreTextText *text) {
  if (!text) { return NULL; }
  text->service.draw_text = draw_text;
  text->service.draw_icon = draw_icon;
  return &text->service;
}
