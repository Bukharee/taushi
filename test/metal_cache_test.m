/*
** Cached-vs-forced image equivalence for the Metal backend.
**
** The CPU cache tests are the fast oracle; this test is the GPU analogue.
** It renders the same scripted frame twice, once through the retained tile
** cache and once with TA_FRAME_FORCE_PAINT, reads both targets back and
** compares the pixels. Scenes cover plain draw commands, alpha barriers,
** shape groups, transforms, generated geometry, texture revisions, digest
** reset, NOCACHE content, resize and tile-list overflow.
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
#define MAX_COMMANDS 192
#define MAX_GLYPHS 32
#define MAX_VERTICES 64
#define COMMANDS_PER_TILE 16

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

enum {
  SCENE_BASIC,
  SCENE_ALPHA,
  SCENE_SHAPES,
  SCENE_TRANSFORM,
  SCENE_GEOMETRY,
  SCENE_OVERFLOW
};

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

static void add_rounded_rect(int x, int y, int width, int height,
  float radius, ta_Color color)
{
  ta_GpuCommand *command = add_command(TA_GPU_RECT);
  command->x = (float) x;
  command->y = (float) y;
  command->w = (float) width;
  command->h = (float) height;
  command->color = color;
  command->p0 = radius;
}

static void add_circle(int x, int y, int width, int height, ta_Color color) {
  ta_GpuCommand *command = add_command(TA_GPU_CIRCLE);
  command->x = (float) x;
  command->y = (float) y;
  command->w = (float) width;
  command->h = (float) height;
  command->color = color;
}

static void add_ring(int x, int y, int width, int height, float thickness,
  ta_Color color)
{
  ta_GpuCommand *command = add_command(TA_GPU_RING);
  command->x = (float) x;
  command->y = (float) y;
  command->w = (float) width;
  command->h = (float) height;
  command->p0 = thickness;
  command->color = color;
}

static void add_texture(int x, int y, int width, int height,
  ta_TextureId texture, ta_Color tint)
{
  ta_GpuCommand *command = add_command(TA_GPU_TEXTURE);
  command->x = (float) x;
  command->y = (float) y;
  command->w = (float) width;
  command->h = (float) height;
  command->texture = texture;
  command->color = tint;
  command->p0 = 0;
  command->p1 = 0;
  command->p2 = 1;
  command->p3 = 1;
}

static void add_glyph_run(int x, int y, ta_TextureId texture, ta_Color color,
  uint32_t count)
{
  ta_GpuCommand *command = add_command(TA_GPU_GLYPHS);
  uint32_t index;
  command->x = (float) x;
  command->y = (float) y;
  command->w = (float) (count * 16);
  command->h = 16;
  command->texture = texture;
  command->color = color;
  command->data0 = 0;
  command->data1 = count;
  for (index = 0; index < count && index < MAX_GLYPHS; index++) {
    glyphs[index].x = (float) (x + (int) index * 16);
    glyphs[index].y = (float) y;
    glyphs[index].w = 16.0f;
    glyphs[index].h = 16.0f;
    glyphs[index].u0 = 0.0f;
    glyphs[index].v0 = 0.0f;
    glyphs[index].u1 = 1.0f;
    glyphs[index].v1 = 1.0f;
  }
  frame.glyph_count = count;
}

static void add_alpha_begin(ta_Rect bounds, float opacity) {
  ta_GpuCommand *command = add_command(TA_GPU_ALPHA_BEGIN);
  command->x = (float) bounds.x;
  command->y = (float) bounds.y;
  command->w = (float) bounds.w;
  command->h = (float) bounds.h;
  command->p0 = opacity;
}

static void add_alpha_end(ta_Rect bounds) {
  ta_GpuCommand *command = add_command(TA_GPU_ALPHA_END);
  command->x = (float) bounds.x;
  command->y = (float) bounds.y;
  command->w = (float) bounds.w;
  command->h = (float) bounds.h;
}

static void add_shapes_begin(ta_Rect bounds, ta_Color fill, ta_Color outline,
  float outline_width, float glow_radius)
{
  ta_GpuCommand *command = add_command(TA_GPU_SHAPES_BEGIN);
  command->x = (float) bounds.x;
  command->y = (float) bounds.y;
  command->w = (float) bounds.w;
  command->h = (float) bounds.h;
  command->color = fill;
  command->data0 = ta_gpu_pack_color(outline);
  command->p0 = outline_width;
  command->p1 = glow_radius;
}

static void add_shapes_end(ta_Rect bounds) {
  ta_GpuCommand *command = add_command(TA_GPU_SHAPES_END);
  command->x = (float) bounds.x;
  command->y = (float) bounds.y;
  command->w = (float) bounds.w;
  command->h = (float) bounds.h;
}

static void add_transform(float a, float b, float c, float d, float e,
  float f, ta_Rect bounds)
{
  ta_GpuCommand *command = add_command(TA_GPU_TRANSFORM_PUSH);
  union { float f; uint32_t u; } bits;
  command->x = (float) bounds.x;
  command->y = (float) bounds.y;
  command->w = (float) bounds.w;
  command->h = (float) bounds.h;
  command->p0 = a;
  command->p1 = b;
  command->p2 = c;
  command->p3 = d;
  bits.f = e;
  command->data0 = bits.u;
  bits.f = f;
  command->data1 = bits.u;
}

static void add_transform_pop(void) { add_command(TA_GPU_TRANSFORM_POP); }

static ta_Vertex *add_vertices(uint32_t count) {
  ta_Vertex *first = &vertices[frame.vertex_count];
  assert(frame.vertex_count + count <= MAX_VERTICES);
  memset(first, 0, sizeof(ta_Vertex) * count);
  frame.vertex_count += count;
  return first;
}

static void build_basic(int phase) {
  int offset = phase * 3;
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(30, 34, 40, 255));
  add_rect(20 + offset, 20, 80, 40, ta_color(200, 60, 50, 255));
  add_circle(130, 20 + offset, 48, 48, ta_color(60, 180, 120, 220));
  add_ring(190, 20, 48, 48, 6.0f, ta_color(240, 220, 80, 255));
  add_texture(20, 90, 64, 64, image_id, ta_color(255, 255, 255, 255));
  add_glyph_run(100, 90, atlas_id, ta_color(240, 240, 240, 255), 4);
  {
    ta_GpuCommand *clip = add_command(TA_GPU_CLIP_PUSH);
    clip->x = 0;
    clip->y = 0;
    clip->w = WIDTH - phase * 20;
    clip->h = HEIGHT;
  }
  add_rect(250, 90 + offset, 50, 50, ta_color(90, 140, 240, 255));
  add_command(TA_GPU_CLIP_POP);
}

static void build_alpha(int phase) {
  int offset = phase * 2;
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(18, 22, 30, 255));
  add_rect(16, 16, 120, 80, ta_color(180, 50, 40, 255));
  /* A nested barrier inside an outer one: the outer fade must see the inner
  ** group as a single composite, not two separately faded children. */
  add_alpha_begin(ta_rect(0, 0, WIDTH, HEIGHT), 0.6f);
  add_rect(60 + offset, 30, 100, 60, ta_color(50, 160, 220, 255));
  add_alpha_begin(ta_rect(0, 0, WIDTH, HEIGHT), 0.5f);
  add_circle(80, 50 + offset, 70, 70, ta_color(240, 200, 60, 255));
  add_rounded_rect(110, 60, 80, 50, 10.0f, ta_color(220, 90, 180, 200));
  add_alpha_end(ta_rect(0, 0, WIDTH, HEIGHT));
  add_texture(150, 100, 64, 64, image_id, ta_color(255, 255, 255, 255));
  add_alpha_end(ta_rect(0, 0, WIDTH, HEIGHT));
  add_rect(220, 140, 80, 40, ta_color(120, 220, 130, 180));
}

static void build_shapes(int phase) {
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(16, 18, 24, 255));
  add_shapes_begin(ta_rect(40, 30, 160, 120),
    ta_color(90, 150, 230, 230), ta_color(240, 240, 250, 255), 4.0f,
    6.0f + (float) phase);
  add_circle(55, 45, 70, 70, ta_color(255, 255, 255, 255));
  add_circle(90 + phase * 4, 60, 70, 70, ta_color(255, 255, 255, 255));
  add_rounded_rect(80, 90, 100, 40, 12.0f, ta_color(255, 255, 255, 255));
  /* A nested group contributes its children to the outer silhouette and does
  ** not apply its own style. */
  add_shapes_begin(ta_rect(40, 30, 160, 120), ta_color(1, 2, 3, 255),
    ta_color(0, 0, 0, 0), 0.0f, 0.0f);
  add_circle(100, 40, 50, 50, ta_color(255, 255, 255, 255));
  add_shapes_end(ta_rect(40, 30, 160, 120));
  add_shapes_end(ta_rect(40, 30, 160, 120));
  add_rect(220, 40, 60, 100, ta_color(190, 120, 60, 160));
}

static void build_transform(int phase) {
  int offset = phase * 2;
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(20, 24, 32, 255));
  /* translate(30, 10) * scale(2): a local rect at (10,10,20,20) lands at
  ** (50,30,40,40). */
  add_transform(1.0f, 0.0f, 0.0f, 1.0f, 30.0f, 10.0f,
    ta_rect(30, 10, 260, 160));
  add_transform(2.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f,
    ta_rect(40, 30, 200, 140));
  add_rect(10, 10, 20, 20, ta_color(220, 70, 60, 255));
  add_circle(20, 30 + offset, 30, 24, ta_color(60, 200, 120, 220));
  add_texture(60, 10, 16, 16, image_id, ta_color(255, 255, 255, 255));
  {
    ta_Vertex *line = add_vertices(2);
    line[0].x = 10.0f; line[0].y = 60.0f;
    line[0].color = ta_color(250, 240, 80, 255);
    line[1].x = 80.0f; line[1].y = 60.0f;
    line[1].color = ta_color(80, 240, 250, 255);
    {
      ta_GpuCommand *command = add_command(TA_GPU_LINES);
      command->x = 40.0f;
      command->y = 30.0f;
      command->w = 180.0f;
      command->h = 100.0f;
      command->data0 = 0;
      command->data1 = 2;
      command->p0 = 4.0f;
    }
  }
  add_transform_pop();
  add_transform_pop();
  /* An unclipped line and triangle outside any transform. */
  {
    ta_Vertex *line = add_vertices(2);
    line[0].x = 40.0f; line[0].y = 160.0f;
    line[0].color = ta_color(200, 80, 240, 255);
    line[1].x = 280.0f; line[1].y = 170.0f;
    line[1].color = ta_color(240, 200, 80, 255);
    {
      ta_GpuCommand *command = add_command(TA_GPU_LINES);
      command->x = 40.0f;
      command->y = 150.0f;
      command->w = 250.0f;
      command->h = 30.0f;
      command->data0 = 2;
      command->data1 = 2;
      command->p0 = 3.0f;
    }
  }
  {
    ta_Vertex *triangle = add_vertices(3);
    triangle[0].x = 240.0f; triangle[0].y = 150.0f;
    triangle[0].color = ta_color(255, 60, 60, 255);
    triangle[1].x = 300.0f; triangle[1].y = 170.0f;
    triangle[1].color = ta_color(60, 255, 60, 255);
    triangle[2].x = 240.0f; triangle[2].y = 190.0f;
    triangle[2].color = ta_color(60, 60, 255, 255);
    {
      ta_GpuCommand *command = add_command(TA_GPU_TRIANGLES);
      command->x = 240.0f;
      command->y = 150.0f;
      command->w = 60.0f;
      command->h = 40.0f;
      command->data0 = 3;
      command->data1 = 3;
    }
  }
}

static void build_geometry(int phase) {
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(12, 14, 20, 255));
  {
    ta_Vertex *line = add_vertices(6);
    int index;
    for (index = 0; index < 6; index++) {
      line[index].x = 20.0f + (float) index * 40.0f;
      line[index].y = 30.0f + (float) ((index + phase) % 2) * 20.0f;
      line[index].color = ta_color(40 + index * 30, 200 - index * 20,
        240, 255);
    }
    {
      ta_GpuCommand *command = add_command(TA_GPU_LINES);
      command->x = 10.0f;
      command->y = 20.0f;
      command->w = 280.0f;
      command->h = 50.0f;
      command->data0 = 0;
      command->data1 = 6;
      command->p0 = 5.0f;
    }
  }
  {
    ta_Vertex *triangle = add_vertices(6);
    triangle[0].x = 40.0f; triangle[0].y = 100.0f;
    triangle[0].color = ta_color(255, 40, 40, 255);
    triangle[1].x = 170.0f; triangle[1].y = 110.0f;
    triangle[1].color = ta_color(40, 255, 40, 255);
    triangle[2].x = 60.0f; triangle[2].y = 180.0f;
    triangle[2].color = ta_color(40, 40, 255, 255);
    triangle[3].x = 190.0f; triangle[3].y = 100.0f;
    triangle[3].color = ta_color(255, 200, 40, 255);
    triangle[4].x = 300.0f; triangle[4].y = 120.0f;
    triangle[4].color = ta_color(200, 40, 255, 255);
    triangle[5].x = 250.0f; triangle[5].y = 190.0f;
    triangle[5].color = ta_color(40, 240, 240, 255);
    {
      ta_GpuCommand *command = add_command(TA_GPU_TRIANGLES);
      command->x = 30.0f;
      command->y = 90.0f;
      command->w = 280.0f;
      command->h = 110.0f;
      command->data0 = 6;
      command->data1 = 6;
    }
  }
  {
    ta_GpuCommand *clip = add_command(TA_GPU_CLIP_PUSH);
    clip->x = 100.0f;
    clip->y = 60.0f;
    clip->w = 120.0f;
    clip->h = 100.0f;
  }
  add_texture(80, 50 + phase, 160, 160, image_id,
    ta_color(200, 220, 255, 180));
  add_command(TA_GPU_CLIP_POP);
}

static void build_overflow(int phase) {
  int index;
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(24, 28, 34, 255));
  /* More entries than COMMANDS_PER_TILE overlap the same tiles, so the bin
  ** kernel must set the overflow bit and the painter must take the full-scan
  ** path for those tiles without losing pixels. */
  for (index = 0; index < 40; index++) {
    int x = 40 + (index % 8) * 8 + (phase % 2);
    int y = 40 + (index / 8) * 6;
    add_rounded_rect(x, y, 120, 30, 6.0f,
      ta_color(40 + index * 5, 120 + (index % 4) * 30,
        220 - index * 3, 180));
  }
}

static void build_scene(int scene, int phase) {
  reset_frame();
  switch (scene) {
    case SCENE_BASIC: build_basic(phase); break;
    case SCENE_ALPHA: build_alpha(phase); break;
    case SCENE_SHAPES: build_shapes(phase); break;
    case SCENE_TRANSFORM: build_transform(phase); break;
    case SCENE_GEOMETRY: build_geometry(phase); break;
    default: build_overflow(phase); break;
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

static void check_frame(ta_MetalBackend *metal, int scene, int phase,
  unsigned char *cached, unsigned char *forced, int pixel_width,
  int pixel_height, const char *label)
{
  ta_PaintStats stats;
  int stride = pixel_width * 4;
  int result;

  build_scene(scene, phase);
  {
    ta_PaintValidation validation;
    int valid = ta_frame_validate(&frame, TA_FRAME_VALIDATE_GROUP_BOUNDS,
      &validation);
    if (valid != TA_PAINT_STATUS_PAINTED) {
      fprintf(stderr, "%s phase %d frame validation failed: status %d "
        "reason %d command %u type %u\n", label, phase, validation.status,
        validation.reason, validation.command_index,
        validation.command_type);
    }
  }
  result = submit(metal, 0, &stats);
  if (result != 1) {
    fprintf(stderr, "%s phase %d cached submit returned %d status %d\n",
      label, phase, result, stats.status);
  }
  assert(result == 1);
  assert(stats.status == TA_PAINT_STATUS_PAINTED);
  assert(stats.painted == 1);
  assert(stats.frame_allocs == 0);
  assert(stats.tiles_painted > 0);
  assert(stats.tiles_painted + stats.tiles_skipped == stats.tiles_total);
  read_target(metal, cached, stride);

  build_scene(scene, phase);
  result = submit(metal, TA_FRAME_FORCE_PAINT, &stats);
  assert(result == 1);
  assert(stats.status == TA_PAINT_STATUS_PAINTED);
  assert(stats.painted == 1);
  assert(stats.frame_allocs == 0);
  assert(stats.tiles_painted == stats.tiles_total);
  assert(stats.tiles_skipped == 0);
  read_target(metal, forced, stride);
  compare(cached, forced, pixel_width, pixel_height, stride, label);

  /* The frame after a forced repaint is cache-valid but the digest was
  ** cleared, so the first allow-skip submit runs the tile pass and skips
  ** every tile; the second returns before any GPU work. */
  build_scene(scene, phase);
  result = submit(metal, TA_FRAME_ALLOW_SKIP, &stats);
  assert(result == 0);
  assert(stats.status == TA_PAINT_STATUS_SKIPPED);
  assert(stats.tiles_skipped == stats.tiles_total);
  build_scene(scene, phase);
  result = submit(metal, TA_FRAME_ALLOW_SKIP, &stats);
  assert(result == 0);
  assert(stats.status == TA_PAINT_STATUS_SKIPPED);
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
    config.commands_per_tile = COMMANDS_PER_TILE;
    config.coarse_shift = 3;
    config.use_compute_paint = 1;
    config.synchronous_submit = 1;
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
      check_frame(metal, SCENE_BASIC, phase, cached, forced, pixel_width,
        pixel_height, "basic");
    }
    for (phase = 0; phase < 3; phase++) {
      check_frame(metal, SCENE_ALPHA, phase, cached, forced, pixel_width,
        pixel_height, "alpha group");
      check_frame(metal, SCENE_SHAPES, phase, cached, forced, pixel_width,
        pixel_height, "shape group");
      check_frame(metal, SCENE_TRANSFORM, phase, cached, forced, pixel_width,
        pixel_height, "transform");
      check_frame(metal, SCENE_GEOMETRY, phase, cached, forced, pixel_width,
        pixel_height, "geometry");
    }

    /* Overflow: dense overlapping draws exceed the per-tile list budget. */
    build_scene(SCENE_OVERFLOW, 9);
    assert(submit(metal, TA_FRAME_FORCE_PAINT, &stats) == 1);
    assert(stats.tile_list_overflows > 0);
    assert(stats.status == TA_PAINT_STATUS_PAINTED);
    for (phase = 0; phase < 3; phase++) {
      check_frame(metal, SCENE_OVERFLOW, phase, cached, forced, pixel_width,
        pixel_height, "overflow");
    }

    /* A plain frame between two allow-skip frames must clear the digest. */
    build_scene(SCENE_BASIC, 0);
    assert(submit(metal, TA_FRAME_ALLOW_SKIP, &stats) >= 0);
    build_scene(SCENE_BASIC, 1);
    assert(submit(metal, 0, &stats) == 1);
    assert(stats.status == TA_PAINT_STATUS_PAINTED);
    build_scene(SCENE_BASIC, 0);
    assert(submit(metal, TA_FRAME_ALLOW_SKIP, &stats) == 1);
    assert(stats.status == TA_PAINT_STATUS_PAINTED);
    assert(stats.hash_skipped == 0);

    /* NOCACHE content is never whole-frame skipped and never reports a
    ** hash-only skip, even when its bytes repeat. */
    build_scene(SCENE_BASIC, 2);
    commands[1].flags |= TA_GPU_FLAG_NOCACHE;
    assert(submit(metal, TA_FRAME_ALLOW_SKIP, &stats) == 1);
    assert(stats.status == TA_PAINT_STATUS_PAINTED);
    assert(stats.hash_skipped == 0);
    assert(submit(metal, TA_FRAME_ALLOW_SKIP, &stats) == 1);
    assert(stats.status == TA_PAINT_STATUS_PAINTED);
    assert(stats.hash_skipped == 0);
    assert(stats.tiles_painted > 0);

    /* A texture revision must invalidate the cached pixels. */
    {
      ta_TextureUpdate update;
      image_pixels[0] ^= 0xff;
      memset(&update, 0, sizeof(update));
      update.x = 0; update.y = 0; update.w = 4; update.h = 4;
      update.stride = 16;
      update.pixels = image_pixels;
      assert(backend->vt->update_texture(backend, image_id, &update));
      check_frame(metal, SCENE_BASIC, 2, cached, forced, pixel_width,
        pixel_height, "texture update");
    }

    /* A texture revision alone must dirty the tiles that sample it. */
    {
      build_scene(SCENE_BASIC, 0);
      textures[0].revision = 11;
      assert(submit(metal, 0, &stats) == 1);
      read_target(metal, cached, pixel_width * 4);
      textures[0].revision = 12;
      assert(submit(metal, 0, &stats) == 1);
      assert(stats.status == TA_PAINT_STATUS_PAINTED);
      read_target(metal, cached, pixel_width * 4);
      build_scene(SCENE_BASIC, 0);
      textures[0].revision = 12;
      assert(submit(metal, TA_FRAME_FORCE_PAINT, &stats) == 1);
      read_target(metal, forced, pixel_width * 4);
      compare(cached, forced, pixel_width, pixel_height, pixel_width * 4,
        "texture revision");
    }

    /* Resize to the same 7x10 tile count and then to a different tile count.
    ** Both must invalidate the retained target and agree with a forced
    ** repaint at the new size. */
    {
      assert(ta_metal_resize(metal, 224, 320));
      pixel_width = (int) (224 * scale);
      pixel_height = (int) (320 * scale);
      check_frame(metal, SCENE_ALPHA, 3, cached, forced, pixel_width,
        pixel_height, "resize same tiles");
      assert(ta_metal_resize(metal, 256, 192));
      pixel_width = (int) (256 * scale);
      pixel_height = (int) (192 * scale);
      check_frame(metal, SCENE_SHAPES, 3, cached, forced, pixel_width,
        pixel_height, "resize changed tiles");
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
