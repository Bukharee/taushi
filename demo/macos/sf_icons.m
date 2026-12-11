/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#import <Cocoa/Cocoa.h>
#include <CoreGraphics/CoreGraphics.h>
#include <math.h>
#include <string.h>
#include "sf_icons.h"

/*
** One fixed atlas, baked at creation time. SF Symbols are vector images, so
** the backing scale is applied while rasterizing; drawing later is a plain
** R8 glyph sample with no AppKit involvement.
*/

#define SF_ICON_ATLAS_SIZE 512
#define SF_ICON_POINT_SIZE 20.0f
#define SF_ICON_PADDING    2
#define SF_ICON_REVISION   1u

typedef struct {
  float u0, v0, u1, v1;
  int valid;
} SfIconEntry;

struct SfIcons {
  ta_Backend *backend;
  ta_TextureId texture;
  unsigned char *pixels;             /* atlas storage, owned until destroy */
  float scale;
  SfIconEntry entries[SF_ICON_COUNT];
};

/*
** The names follow the enum order. NONE is unused; entries that the running
** macOS cannot resolve stay invalid and draw as no-ops.
*/
static const char *const sf_symbol_names[SF_ICON_COUNT] = {
  NULL,
  "photo",
  "textformat",
  "square.on.circle",
  "wand.and.stars",
  "arrow.left.arrow.right",
  "square.grid.2x2",
  "captions.bubble",
  "arrow.up.circle",
  "magnifyingglass",
  "play.fill",
  "pause.fill",
  "backward.end.fill",
  "forward.end.fill",
  "arrow.uturn.backward",
  "arrow.uturn.forward",
  "gearshape",
  "xmark",
  "chevron.down",
  "chevron.right",
  "plus",
  "minus",
  "trash",
  "doc.on.doc",
  "scissors",
  "plus.magnifyingglass",
  "minus.magnifyingglass",
  "eye",
  "lock",
  "speaker.wave.2",
  "speaker.slash",
  "link",
  "arrow.up.and.down.and.arrow.left.and.right",
  "rotate.right",
  "checkmark",
  "ellipsis",
  "folder",
  "film",
  "music.note",
  "sparkles",
  "arrow.up.left.and.arrow.down.right",
  "arrow.down.circle"
};


/*
** Rasterize a symbol at device resolution and extract its coverage.
**
** AppKit's NSImage drawing path refuses to paint into a kCGImageAlphaOnly
** bitmap (it produces zero coverage), so the symbol is drawn into an RGBA
** scratch context and the alpha channel becomes the atlas coverage. Returns 0
** when the symbol is unavailable or nothing was painted.
*/
static int sf_rasterize_symbol(const char *name, unsigned char *pixels,
  unsigned char *rgba, int pixel_size, float point_size)
{
  NSImage *base = nil;
  NSImage *image = nil;
  CGContextRef context = NULL;
  CGColorSpaceRef color_space = NULL;
  NSGraphicsContext *graphics;
  NSGraphicsContext *previous;
  CGFloat points = (CGFloat) point_size;
  CGFloat image_width;
  CGFloat image_height;
  CGFloat fit;
  NSRect target;
  int x, y;
  int covered = 0;

  if (@available(macOS 11.0, *)) {
    NSString *symbol = [NSString stringWithUTF8String:name];
    if (!symbol) { return 0; }
    base = [NSImage imageWithSystemSymbolName:symbol
      accessibilityDescription:nil];
    if (!base) { return 0; }
    image = [base imageWithSymbolConfiguration:
      [NSImageSymbolConfiguration configurationWithPointSize:points
        weight:NSFontWeightRegular]];
    if (!image) { return 0; }
  } else {
    return 0;
  }

  memset(rgba, 0, (size_t) pixel_size * (size_t) pixel_size * 4u);
  color_space = CGColorSpaceCreateDeviceRGB();
  if (!color_space) { return 0; }
  context = CGBitmapContextCreate(rgba, (size_t) pixel_size,
    (size_t) pixel_size, 8, (size_t) pixel_size * 4u, color_space,
    (CGBitmapInfo) kCGImageAlphaPremultipliedLast);
  CGColorSpaceRelease(color_space);
  if (!context) { return 0; }
  CGContextSetShouldAntialias(context, true);
  CGContextSetInterpolationQuality(context, kCGInterpolationHigh);
  /* Draw in points and let the CTM resolve the backing scale, so AppKit
  ** rasterizes the vector symbol at device resolution. */
  CGContextScaleCTM(context, (CGFloat) pixel_size / points,
    (CGFloat) pixel_size / points);

  graphics = [NSGraphicsContext graphicsContextWithCGContext:context
    flipped:NO];
  if (!graphics) {
    CGContextRelease(context);
    return 0;
  }
  /* Keep the symbol's natural aspect ratio; some symbols are not square
  ** (play.fill is 18x20 points). */
  image_width = image.size.width;
  image_height = image.size.height;
  if (image_width <= 0.0 || image_height <= 0.0) {
    CGContextRelease(context);
    return 0;
  }
  fit = points / (image_width > image_height ? image_width : image_height);
  target.size.width = image_width * fit;
  target.size.height = image_height * fit;
  target.origin.x = (points - target.size.width) * 0.5;
  target.origin.y = (points - target.size.height) * 0.5;
  previous = [NSGraphicsContext currentContext];
  [NSGraphicsContext setCurrentContext:graphics];
  [image drawInRect:target fromRect:NSZeroRect
    operation:NSCompositingOperationSourceOver fraction:1.0];
  [NSGraphicsContext setCurrentContext:previous];
  CGContextRelease(context);

  for (y = 0; y < pixel_size; y++) {
    for (x = 0; x < pixel_size; x++) {
      size_t index = (size_t) y * (size_t) pixel_size + (size_t) x;
      pixels[index] = rgba[index * 4u + 3u];
      covered += pixels[index] != 0;
    }
  }
  return covered > 0;
}


SfIcons *sf_icons_create(ta_Backend *backend, float scale) {
  SfIcons *icons = NULL;
  unsigned char *scratch = NULL;
  unsigned char *rgba = NULL;
  int pixel_size;
  int cell_size;
  int pen_x = 0;
  int pen_y = 0;
  int can_pack;
  int loaded = 0;
  int id;

  if (!backend || !backend->vt || !backend->vt->create_texture) {
    return NULL;
  }
  if (!(scale >= 1.0f)) { scale = 1.0f; }

  icons = ta_memory_calloc(1, sizeof(*icons));
  if (!icons) { return NULL; }
  icons->pixels = ta_memory_calloc((size_t) SF_ICON_ATLAS_SIZE *
    (size_t) SF_ICON_ATLAS_SIZE, 1);
  if (!icons->pixels) {
    ta_memory_free(icons);
    return NULL;
  }
  icons->backend = backend;
  icons->scale = scale;

  {
    float requested = SF_ICON_POINT_SIZE * scale;
    can_pack = requested <= (float) SF_ICON_ATLAS_SIZE;
    pixel_size = can_pack ? (int) ceilf(requested) : 0;
    cell_size = pixel_size + SF_ICON_PADDING * 2;
    can_pack = can_pack && pixel_size > 0 &&
      cell_size <= SF_ICON_ATLAS_SIZE;
  }
  if (can_pack) {
    scratch = ta_memory_calloc((size_t) pixel_size * (size_t) pixel_size, 1);
    rgba = ta_memory_calloc((size_t) pixel_size * (size_t) pixel_size, 4);
    if (!scratch || !rgba) {
      ta_memory_free(rgba);
      ta_memory_free(scratch);
      ta_memory_free(icons->pixels);
      ta_memory_free(icons);
      return NULL;
    }
  }

  @autoreleasepool {
    for (id = 1; id < SF_ICON_COUNT && can_pack; id++) {
      int iy;
      SfIconEntry *entry;

      if (pen_x + cell_size > SF_ICON_ATLAS_SIZE) {
        pen_x = 0;
        pen_y += cell_size;
      }
      if (pen_y + cell_size > SF_ICON_ATLAS_SIZE) {
        can_pack = 0;
        break;
      }

      entry = &icons->entries[id];
      if (sf_rasterize_symbol(sf_symbol_names[id], scratch, rgba, pixel_size,
          SF_ICON_POINT_SIZE)) {
        int cell_x = pen_x + SF_ICON_PADDING;
        int cell_y = pen_y + SF_ICON_PADDING;
        for (iy = 0; iy < pixel_size; iy++) {
          memcpy(icons->pixels + (size_t) (cell_y + iy) * SF_ICON_ATLAS_SIZE
            + (size_t) cell_x,
            scratch + (size_t) iy * (size_t) pixel_size, (size_t) pixel_size);
        }
        entry->u0 = (float) cell_x / (float) SF_ICON_ATLAS_SIZE;
        entry->v0 = (float) cell_y / (float) SF_ICON_ATLAS_SIZE;
        entry->u1 = (float) (cell_x + pixel_size) /
          (float) SF_ICON_ATLAS_SIZE;
        entry->v1 = (float) (cell_y + pixel_size) /
          (float) SF_ICON_ATLAS_SIZE;
        entry->valid = 1;
        loaded++;
      }
      pen_x += cell_size;
    }
  }

  if (scratch) { ta_memory_free(scratch); }
  if (rgba) { ta_memory_free(rgba); }

  if (loaded == 0) {
    ta_memory_free(icons->pixels);
    ta_memory_free(icons);
    return NULL;
  }

  {
    ta_TextureDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.width = SF_ICON_ATLAS_SIZE;
    desc.height = SF_ICON_ATLAS_SIZE;
    desc.format = TA_TEXTURE_R8;
    desc.flags = TA_TEXTURE_SMOOTH;
    desc.native = icons->pixels;
    if (!backend->vt->create_texture(backend, &desc, &icons->texture)) {
      ta_memory_free(icons->pixels);
      ta_memory_free(icons);
      return NULL;
    }
  }

  return icons;
}


void sf_icons_destroy(SfIcons *icons) {
  if (!icons) { return; }
  if (icons->backend && icons->backend->vt &&
      icons->backend->vt->destroy_texture && icons->texture) {
    icons->backend->vt->destroy_texture(icons->backend, icons->texture);
  }
  ta_memory_free(icons->pixels);
  ta_memory_free(icons);
}


void sf_icon_draw(ta_Context *ctx, SfIcons *icons, int id,
  ta_Rect rect, ta_Color color)
{
  const SfIconEntry *entry;
  ta_Glyph glyph;
  float size;

  if (!ctx || !icons || !icons->texture || icons->scale < 1.0f) { return; }
  if (id <= SF_ICON_NONE || id >= SF_ICON_COUNT) { return; }
  if (rect.w <= 0 || rect.h <= 0) { return; }

  entry = &icons->entries[id];
  if (!entry->valid) { return; }

  /* Preserve the symbol's square aspect ratio; center it in the target. */
  size = (float) (rect.w < rect.h ? rect.w : rect.h);
  glyph.x = (float) rect.x + ((float) rect.w - size) * 0.5f;
  glyph.y = (float) rect.y + ((float) rect.h - size) * 0.5f;
  glyph.w = size;
  glyph.h = size;
  glyph.u0 = entry->u0;
  glyph.v0 = entry->v0;
  glyph.u1 = entry->u1;
  glyph.v1 = entry->v1;

  ta_push_glyphs(ctx, rect, icons->texture, color, &glyph, 1);
  ta_texture_used(ctx, icons->texture, SF_ICON_REVISION);
}
