/*
** Cached-vs-forced image equivalence for the Metal backend.
**
** The CPU cache tests are the fast oracle; this test is the GPU analogue.
** It renders the same scripted frame twice, once through the retained tile
** cache and once with TA_FRAME_FORCE_PAINT, reads both targets back and
** compares the pixels. It also exercises resize, texture updates and the
** whole-frame skip.
*/

#import <Cocoa/Cocoa.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "taushi.h"
#include "taushi_metal.h"

#define WIDTH 320
#define HEIGHT 200
#define MAX_PIXELS (1024 * 1024)
#define MAX_COMMANDS 64
#define MAX_GLYPHS 16
#define MAX_VERTICES 16

static ta_GpuCommand commands[MAX_COMMANDS];
static ta_Glyph glyphs[MAX_GLYPHS];
static ta_Vertex vertices[MAX_VERTICES];
static ta_TextureRevision textures[4];
static ta_Frame frame;
static unsigned char atlas[8 * 8];
static ta_TextureId atlas_id;
static ta_TextureId image_id;
static unsigned char image_pixels[4 * 4 * 4];
static int failures;

static void reset_frame(void) {
  memset(commands, 0, sizeof(commands));
  memset(glyphs, 0, sizeof(glyphs));
  memset(vertices, 0, sizeof(vertices));
  memset(textures, 0, sizeof(textures));
  memset(&frame, 0, sizeof(frame));
  frame.commands = commands;
  frame.glyphs = glyphs;
  frame.vertices = vertices;
  frame.textures = textures;
}

static ta_GpuCommand *add_command(ta_GpuCommandType type) {
  ta_GpuCommand *command = &commands[frame.command_count++];
  assert(frame.command_count <= MAX_COMMANDS);
  command->type = type;
  command->texture = TA_GPU_NO_TEXTURE;
  return command;
}

static void add_rect(int x, int y, int width, int height, ta_Color color) {
  ta_GpuCommand *command = add_command(TA_GPU_RECT);
  command->x = (float) x;
  command->y = (float) y;
  command->w = (float) width;
  command->h = (float) height;
  command->color = color;
}

static void build_frame(int phase) {
  int offset = phase * 3;
  reset_frame();
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(30, 34, 40, 255));
  add_rect(20 + offset, 20, 80, 40, ta_color(200, 60, 50, 255));
  {
    ta_GpuCommand *circle = add_command(TA_GPU_CIRCLE);
    circle->x = 130; circle->y = 20 + offset; circle->w = 48; circle->h = 48;
    circle->color = ta_color(60, 180, 120, 220);
  }
  {
    ta_GpuCommand *ring = add_command(TA_GPU_RING);
    ring->x = 190; ring->y = 20; ring->w = 48; ring->h = 48;
    ring->p0 = 6.0f;
    ring->color = ta_color(240, 220, 80, 255);
  }
  {
    ta_GpuCommand *texture = add_command(TA_GPU_TEXTURE);
    texture->x = 20; texture->y = 90; texture->w = 64; texture->h = 64;
    texture->texture = image_id;
    texture->color = ta_color(255, 255, 255, 255);
    texture->p0 = 0; texture->p1 = 0; texture->p2 = 1; texture->p3 = 1;
  }
  {
    ta_GpuCommand *glyph = add_command(TA_GPU_GLYPHS);
    glyph->x = 100; glyph->y = 90; glyph->w = 64; glyph->h = 16;
    glyph->texture = atlas_id;
    glyph->color = ta_color(240, 240, 240, 255);
    glyph->data0 = 0;
    glyph->data1 = 4;
  }
  {
    ta_GpuCommand *clip = add_command(TA_GPU_CLIP_PUSH);
    clip->x = 0; clip->y = 0; clip->w = WIDTH - phase * 20;
    clip->h = HEIGHT;
  }
  add_rect(250, 90 + offset, 50, 50, ta_color(90, 140, 240, 255));
  add_command(TA_GPU_CLIP_POP);

  {
    int index;
    for (index = 0; index < 4; index++) {
      glyphs[index].x = (float) (100 + index * 16);
      glyphs[index].y = 90.0f;
      glyphs[index].w = 16.0f;
      glyphs[index].h = 16.0f;
      glyphs[index].u0 = 0.0f;
      glyphs[index].v0 = 0.0f;
      glyphs[index].u1 = 1.0f;
      glyphs[index].v1 = 1.0f;
    }
    frame.glyph_count = 4;
  }
  textures[0].id = image_id;
  textures[0].revision = (uint64_t) phase + 1;
  textures[1].id = atlas_id;
  textures[1].revision = 1;
  frame.texture_count = 2;
}

static void read_target(ta_MetalBackend *metal, unsigned char *pixels,
  int stride)
{
  assert(ta_metal_read_pixels(metal, pixels, stride));
}

static void compare(const unsigned char *first, const unsigned char *second,
  int width, int height, int stride, const char *label)
{
  int x, y;
  int worst = 0;
  for (y = 0; y < height; y++) {
    for (x = 0; x < width; x++) {
      int offset = y * stride + x * 4;
      int channel;
      for (channel = 0; channel < 4; channel++) {
        int difference = abs((int) first[offset + channel] -
          (int) second[offset + channel]);
        if (difference > worst) { worst = difference; }
      }
    }
  }
  if (worst > 1) {
    fprintf(stderr, "%s: pixel mismatch, worst channel delta %d\n", label,
      worst);
    failures++;
  }
}

static int submit(ta_MetalBackend *metal, uint32_t flags,
  ta_PaintStats *stats)
{
  frame.flags = flags;
  frame.frame_id++;
  return ta_metal_backend(metal)->vt->submit(ta_metal_backend(metal), &frame,
    stats);
}

static void check_frame(ta_MetalBackend *metal, unsigned char *cached,
  unsigned char *forced, int pixel_width, int pixel_height, int phase)
{
  ta_PaintStats stats;
  int stride = pixel_width * 4;
  build_frame(phase);
  assert(submit(metal, 0, &stats) >= 0);
  read_target(metal, cached, stride);

  build_frame(phase);
  assert(submit(metal, TA_FRAME_FORCE_PAINT, &stats) >= 0);
  read_target(metal, forced, stride);
  compare(cached, forced, pixel_width, pixel_height, stride, "cached/forced");

  /* An identical frame must skip the whole painter. The first allow-skip
  ** submit records the digest and finds no dirty tile; the second returns
  ** before dispatching the cache kernel. */
  build_frame(phase);
  assert(submit(metal, TA_FRAME_ALLOW_SKIP, &stats) == 0);
  build_frame(phase);
  assert(submit(metal, TA_FRAME_ALLOW_SKIP, &stats) == 0);
  assert(stats.hash_skipped == 1);
  assert(stats.tiles_skipped == stats.tiles_total);
}

int main(void) {
  ta_MetalBackend *metal;
  ta_Backend *backend;
  ta_MetalConfig config;
  NSWindow *window;
  NSView *view;
  float scale;
  int pixel_width, pixel_height;
  unsigned char *cached;
  unsigned char *forced;
  ta_TextureDesc description;
  ta_PaintStats stats;
  int phase;

  @autoreleasepool {
    [NSApplication sharedApplication];
    window = [[NSWindow alloc]
      initWithContentRect:NSMakeRect(0, 0, WIDTH, HEIGHT)
      styleMask:NSWindowStyleMaskBorderless
      backing:NSBackingStoreBuffered defer:NO];
    view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, WIDTH, HEIGHT)];
    [window setContentView:view];
    scale = (float) window.backingScaleFactor;
    if (scale < 1.0f) { scale = 1.0f; }
    pixel_width = (int) (WIDTH * scale);
    pixel_height = (int) (HEIGHT * scale);
    cached = calloc(MAX_PIXELS, 4);
    forced = calloc(MAX_PIXELS, 4);
    assert(cached && forced);

    memset(&config, 0, sizeof(config));
    config.command_capacity = MAX_COMMANDS;
    config.glyph_capacity = MAX_GLYPHS;
    config.vertex_capacity = MAX_VERTICES;
    config.texture_capacity = 4;
    config.tile_size = 32;
    metal = ta_metal_create((__bridge void*) view, WIDTH, HEIGHT, &config);
    assert(metal);
    backend = ta_metal_backend(metal);

    memset(&description, 0, sizeof(description));
    description.width = 8;
    description.height = 8;
    description.format = TA_TEXTURE_R8;
    description.flags = TA_TEXTURE_SMOOTH;
    {
      int i;
      for (i = 0; i < 8 * 8; i++) { atlas[i] = (unsigned char) (i * 4); }
    }
    description.native = atlas;
    assert(backend->vt->create_texture(backend, &description, &atlas_id));

    memset(&description, 0, sizeof(description));
    description.width = 4;
    description.height = 4;
    description.format = TA_TEXTURE_RGBA8;
    {
      int i;
      for (i = 0; i < 4 * 4; i++) {
        image_pixels[i * 4 + 0] = (unsigned char) (i * 16);
        image_pixels[i * 4 + 1] = 40;
        image_pixels[i * 4 + 2] = 200;
        image_pixels[i * 4 + 3] = 255;
      }
    }
    description.native = image_pixels;
    assert(backend->vt->create_texture(backend, &description, &image_id));

    for (phase = 0; phase < 4; phase++) {
      check_frame(metal, cached, forced, pixel_width, pixel_height, phase);
    }

    /* A plain frame between two allow-skip frames must clear the digest. */
    build_frame(0);
    assert(submit(metal, TA_FRAME_ALLOW_SKIP, &stats) >= 0);
    build_frame(1);
    assert(submit(metal, 0, &stats) == 1);
    build_frame(0);
    assert(submit(metal, TA_FRAME_ALLOW_SKIP, &stats) == 1);
    assert(stats.status == TA_PAINT_STATUS_PAINTED);

    /* NOCACHE content is never whole-frame skipped. */
    build_frame(2);
    commands[1].flags |= TA_GPU_FLAG_NOCACHE;
    assert(submit(metal, TA_FRAME_ALLOW_SKIP, &stats) == 1);
    assert(submit(metal, TA_FRAME_ALLOW_SKIP, &stats) == 1);
    assert(stats.hash_skipped == 0);
    assert(stats.status == TA_PAINT_STATUS_PAINTED);

    /* A texture revision must invalidate the cached pixels. */
    {
      ta_TextureUpdate update;
      image_pixels[0] ^= 0xff;
      memset(&update, 0, sizeof(update));
      update.x = 0; update.y = 0; update.w = 4; update.h = 4;
      update.stride = 16;
      update.pixels = image_pixels;
      assert(backend->vt->update_texture(backend, image_id, &update));
      check_frame(metal, cached, forced, pixel_width, pixel_height, 2);
    }

    /* A texture revision alone must dirty the tiles that sample it. */
    {
      build_frame(0);
      textures[0].revision = 11;
      assert(submit(metal, 0, &stats) >= 0);
      read_target(metal, cached, pixel_width * 4);
      textures[0].revision = 12;
      assert(submit(metal, 0, &stats) == 1);
      assert(stats.status == TA_PAINT_STATUS_PAINTED);
      read_target(metal, cached, pixel_width * 4);
      build_frame(0);
      textures[0].revision = 12;
      assert(submit(metal, TA_FRAME_FORCE_PAINT, &stats) >= 0);
      read_target(metal, forced, pixel_width * 4);
      compare(cached, forced, pixel_width, pixel_height, pixel_width * 4,
        "texture revision");
    }

    /* Resize invalidates everything and must not leave stale pixels. 224x320
    ** is still 7x10 tiles at 32 px, so this specifically checks that the
    ** digest/cache-valid state is cleared without reallocating hash buffers. */
    {
      assert(ta_metal_resize(metal, 224, 320));
      pixel_width = (int) (224 * scale);
      pixel_height = (int) (320 * scale);
      check_frame(metal, cached, forced, pixel_width, pixel_height, 3);
    }

    ta_metal_destroy(metal);
    free(cached);
    free(forced);
    if (failures) {
      fprintf(stderr, "%d Metal cache image checks failed\n", failures);
      return 1;
    }
    printf("metal cache images match across cached and forced painting\n");
  }
  return 0;
}
