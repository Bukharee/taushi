/*
** Compute-painter versus raster-painter equivalence for Metal.
**
** The compute path is the target architecture; the raster path remains the
** fallback for frames it cannot represent. This test renders the same frames
** through both backends, reads the persistent targets back and compares them.
** Frames which use composition groups or transforms are compute-only, so
** those are compared against a forced compute repaint instead.
**
** The analytic primitives use the CPU reference's pixel tests in the compute
** path and an SDF in the raster path, so a small number of edge pixels are
** allowed to differ. The check reports the worst channel delta and rejects a
** whole-pixel mismatch beyond the documented tolerance.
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
#define MAX_COMMANDS 64
#define MAX_GLYPHS 8
#define MAX_VERTICES 16

typedef struct {
  ta_MetalBackend *metal;
  ta_Backend *backend;
  ta_TextureId image;
  ta_TextureId atlas;
} TestBackend;

static ta_GpuCommand commands[MAX_COMMANDS];
static ta_Glyph glyphs[MAX_GLYPHS];
static ta_Vertex vertices[MAX_VERTICES];
static ta_TextureRevision textures[2];
static ta_Frame frame;
static unsigned char image_pixels[4 * 4 * 4];
static unsigned char atlas_pixels[8 * 8];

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

static ta_GpuCommand *add_rect(int x, int y, int width, int height,
  ta_Color color)
{
  ta_GpuCommand *command = add_command(TA_GPU_RECT);
  command->x = (float) x;
  command->y = (float) y;
  command->w = (float) width;
  command->h = (float) height;
  command->color = color;
  return command;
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
  command->p2 = 1;
  command->p3 = 1;
}

static void add_glyphs(int x, int y, ta_TextureId atlas, ta_Color color) {
  ta_GpuCommand *command = add_command(TA_GPU_GLYPHS);
  int index;
  command->x = (float) x;
  command->y = (float) y;
  command->w = 32.0f;
  command->h = 16.0f;
  command->texture = atlas;
  command->color = color;
  command->data1 = 2;
  for (index = 0; index < 2; index++) {
    glyphs[index].x = (float) (x + index * 16);
    glyphs[index].y = (float) y;
    glyphs[index].w = 16.0f;
    glyphs[index].h = 16.0f;
    glyphs[index].u1 = 1.0f;
    glyphs[index].v1 = 1.0f;
  }
  frame.glyph_count = 2;
}

static void add_lines(void) {
  ta_Vertex *line = &vertices[frame.vertex_count];
  ta_GpuCommand *command;
  memset(line, 0, sizeof(ta_Vertex) * 2);
  line[0].x = 24.0f; line[0].y = 170.0f;
  line[0].color = ta_color(250, 120, 80, 255);
  line[1].x = 280.0f; line[1].y = 176.0f;
  line[1].color = ta_color(80, 200, 250, 255);
  frame.vertex_count += 2;
  command = add_command(TA_GPU_LINES);
  command->x = 20.0f; command->y = 160.0f;
  command->w = 280.0f; command->h = 30.0f;
  command->data0 = 0;
  command->data1 = 2;
  command->p0 = 4.0f;
}

static void add_triangle(void) {
  ta_Vertex *triangle = &vertices[frame.vertex_count];
  ta_GpuCommand *command;
  memset(triangle, 0, sizeof(ta_Vertex) * 3);
  triangle[0].x = 210.0f; triangle[0].y = 120.0f;
  triangle[0].color = ta_color(255, 60, 60, 200);
  triangle[1].x = 290.0f; triangle[1].y = 150.0f;
  triangle[1].color = ta_color(60, 255, 60, 200);
  triangle[2].x = 220.0f; triangle[2].y = 185.0f;
  triangle[2].color = ta_color(60, 60, 255, 200);
  frame.vertex_count += 3;
  command = add_command(TA_GPU_TRIANGLES);
  command->x = 200.0f; command->y = 110.0f;
  command->w = 100.0f; command->h = 85.0f;
  command->data0 = 0;
  command->data1 = 3;
}

static void build_plain(TestBackend *target, int phase) {
  int offset = phase * 2;
  reset_frame();
  add_rect(0, 0, WIDTH, HEIGHT,
    ta_color(28, 32, 40, 255))->flags |= TA_GPU_FLAG_OPAQUE;
  add_rect(18 + offset, 18, 72, 40, ta_color(200, 70, 50, 255));
  add_rect(110, 24 + offset, 60, 40, ta_color(60, 170, 120, 220));
  add_texture(40, 80 + offset, 64, 64, target->image,
    ta_color(255, 255, 255, 255));
  add_glyphs(140, 82, target->atlas, ta_color(240, 240, 240, 255));
  add_lines();
  add_triangle();
  textures[0].id = target->image;
  textures[0].revision = (uint64_t) phase + 1;
  textures[1].id = target->atlas;
  textures[1].revision = 1;
  frame.texture_count = 2;
}

static void build_composed(TestBackend *target, int phase) {
  (void) target;
  reset_frame();
  add_rect(0, 0, WIDTH, HEIGHT,
    ta_color(20, 24, 30, 255))->flags |= TA_GPU_FLAG_OPAQUE;
  {
    ta_GpuCommand *alpha = add_command(TA_GPU_ALPHA_BEGIN);
    alpha->x = 0; alpha->y = 0; alpha->w = WIDTH; alpha->h = HEIGHT;
    alpha->p0 = 0.55f;
  }
  add_rect(30, 30, 100, 60, ta_color(220, 80, 60, 255));
  add_rect(70 + phase, 50, 100, 60, ta_color(60, 160, 230, 255));
  {
    ta_GpuCommand *end = add_command(TA_GPU_ALPHA_END);
    end->x = 0; end->y = 0; end->w = WIDTH; end->h = HEIGHT;
  }
  {
    ta_GpuCommand *shapes = add_command(TA_GPU_SHAPES_BEGIN);
    shapes->x = 40; shapes->y = 120; shapes->w = 160; shapes->h = 70;
    shapes->color = ta_color(90, 170, 230, 230);
    shapes->data0 = ta_gpu_pack_color(ta_color(245, 245, 250, 255));
    shapes->p0 = 3.0f;
    shapes->p1 = 4.0f;
  }
  {
    ta_GpuCommand *circle = add_command(TA_GPU_CIRCLE);
    circle->x = 50; circle->y = 130; circle->w = 60; circle->h = 50;
    circle->color = ta_color(255, 255, 255, 255);
  }
  {
    ta_GpuCommand *circle = add_command(TA_GPU_CIRCLE);
    circle->x = 110 + phase; circle->y = 130; circle->w = 60; circle->h = 50;
    circle->color = ta_color(255, 255, 255, 255);
  }
  {
    ta_GpuCommand *end = add_command(TA_GPU_SHAPES_END);
    end->x = 40; end->y = 120; end->w = 160; end->h = 70;
  }
  {
    union { float f; uint32_t u; } bits;
    ta_GpuCommand *transform = add_command(TA_GPU_TRANSFORM_PUSH);
    transform->x = 20; transform->y = 20; transform->w = 280; transform->h = 180;
    transform->p0 = 1.0f;
    transform->p1 = 0.0f;
    transform->p2 = 0.0f;
    transform->p3 = 1.0f;
    bits.f = 40.0f;
    transform->data0 = bits.u;
    bits.f = 30.0f;
    transform->data1 = bits.u;
  }
  add_rect(10, 100, 40, 30, ta_color(230, 200, 70, 200));
  {
    union { float f; uint32_t u; } bits;
    ta_GpuCommand *transform = add_command(TA_GPU_TRANSFORM_PUSH);
    transform->x = 20; transform->y = 20; transform->w = 280; transform->h = 180;
    transform->p0 = 2.0f;
    transform->p1 = 0.0f;
    transform->p2 = 0.0f;
    transform->p3 = 2.0f;
    bits.f = 0.0f;
    transform->data0 = bits.u;
    bits.f = 0.0f;
    transform->data1 = bits.u;
  }
  add_rect(30, 30, 12, 12, ta_color(120, 240, 120, 255));
  add_command(TA_GPU_TRANSFORM_POP);
  add_command(TA_GPU_TRANSFORM_POP);
}

static int submit(TestBackend *target, uint32_t flags, ta_PaintStats *stats) {
  frame.flags = flags;
  frame.frame_id++;
  return target->backend->vt->submit(target->backend, &frame, stats);
}

static void read_target(TestBackend *target, unsigned char *pixels, int stride)
{
  assert(ta_metal_read_pixels(target->metal, pixels, stride));
}

typedef struct {
  int worst;
  int mismatched;
  int checked;
} Difference;

static Difference compare(const unsigned char *first,
  const unsigned char *second, int width, int height, int stride,
  int tolerance_pixels, const char *label)
{
  Difference difference = { 0, 0, 0 };
  int x, y;
  int worst_x = 0, worst_y = 0;
  int min_x = width, min_y = height, max_x = -1, max_y = -1;
  for (y = 0; y < height; y++) {
    for (x = 0; x < width; x++) {
      int offset = y * stride + x * 4;
      int pixel_worst = 0;
      int channel;
      difference.checked++;
      for (channel = 0; channel < 4; channel++) {
        int delta = abs((int) first[offset + channel] -
          (int) second[offset + channel]);
        if (delta > pixel_worst) { pixel_worst = delta; }
        if (delta > difference.worst) {
          difference.worst = delta;
          worst_x = x;
          worst_y = y;
        }
      }
      if (pixel_worst > 1) {
        difference.mismatched++;
        if (x < min_x) { min_x = x; }
        if (x > max_x) { max_x = x; }
        if (y < min_y) { min_y = y; }
        if (y > max_y) { max_y = y; }
      }
    }
  }
  if (difference.worst > 2 || difference.mismatched > tolerance_pixels) {
    fprintf(stderr, "%s: %d/%d pixels differ (worst %d at %d,%d, "
      "bbox %d..%d x %d..%d)\n", label, difference.mismatched,
      difference.checked, difference.worst, worst_x, worst_y, min_x, max_x,
      min_y, max_y);
  }
  return difference;
}

static TestBackend create_backend_for_view(NSView *view, uint32_t use_compute,
  int tile_size, int synchronous)
{
  TestBackend target;
  ta_MetalConfig config;
  ta_TextureDesc description;
  memset(&config, 0, sizeof(config));
  config.command_capacity = MAX_COMMANDS;
  config.glyph_capacity = MAX_GLYPHS;
  config.vertex_capacity = MAX_VERTICES;
  config.texture_capacity = 4;
  config.tile_size = tile_size;
  config.commands_per_tile = 64;
  config.use_compute_paint = use_compute;
  config.synchronous_submit = (uint32_t) synchronous;
  target.metal = ta_metal_create((__bridge void*) view, WIDTH, HEIGHT,
    &config);
  assert(target.metal);
  target.backend = ta_metal_backend(target.metal);

  memset(&description, 0, sizeof(description));
  description.width = 4;
  description.height = 4;
  description.format = TA_TEXTURE_RGBA8;
  description.native = image_pixels;
  assert(target.backend->vt->create_texture(target.backend, &description,
    &target.image));
  memset(&description, 0, sizeof(description));
  description.width = 8;
  description.height = 8;
  description.format = TA_TEXTURE_R8;
  description.flags = TA_TEXTURE_SMOOTH;
  description.native = atlas_pixels;
  assert(target.backend->vt->create_texture(target.backend, &description,
    &target.atlas));
  return target;
}

static TestBackend create_backend(NSView **out_view, uint32_t use_compute,
  int tile_size)
{
  /* A view without a window reports backing scale 1.0, so the logical grid
  ** and the device target have the same resolution and the raster and
  ** compute painters can be compared pixel for pixel. */
  *out_view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, WIDTH, HEIGHT)];
  return create_backend_for_view(*out_view, use_compute, tile_size, 1);
}

/* A backend with more texture slots than the compute painter's 32-entry
** array. The frame below samples the last slot, which must take the raster
** fallback instead of indexing outside the texture array. */
static TestBackend create_many_texture_backend(NSView **out_view,
  uint32_t use_compute, int texture_count, int texture_capacity,
  ta_TextureId *out_texture)
{
  TestBackend target;
  ta_MetalConfig config;
  ta_TextureDesc description;
  unsigned char white_pixel[4] = { 255, 255, 255, 255 };
  int index;
  *out_view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, WIDTH, HEIGHT)];
  memset(&config, 0, sizeof(config));
  config.command_capacity = MAX_COMMANDS;
  config.glyph_capacity = MAX_GLYPHS;
  config.vertex_capacity = MAX_VERTICES;
  config.texture_capacity = (uint32_t) texture_capacity;
  config.tile_size = 16;
  config.commands_per_tile = 64;
  config.use_compute_paint = use_compute;
  config.synchronous_submit = 1;
  target.metal = ta_metal_create((__bridge void*) *out_view, WIDTH, HEIGHT,
    &config);
  assert(target.metal);
  target.backend = ta_metal_backend(target.metal);
  target.image = 0;
  target.atlas = 0;
  memset(&description, 0, sizeof(description));
  description.width = 1;
  description.height = 1;
  description.format = TA_TEXTURE_RGBA8;
  description.native = white_pixel;
  for (index = 0; index < texture_count; index++) {
    ta_TextureId texture;
    assert(target.backend->vt->create_texture(target.backend, &description,
      &texture));
    *out_texture = texture;
  }
  return target;
}

static void build_wide_texture_frame(ta_TextureId texture, int with_transform) {
  reset_frame();
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(20, 24, 30, 255));
  if (with_transform) {
    ta_GpuCommand *transform = add_command(TA_GPU_TRANSFORM_PUSH);
    transform->x = 0; transform->y = 0;
    transform->w = WIDTH; transform->h = HEIGHT;
    transform->p0 = 1.0f; transform->p2 = 0.0f; transform->p3 = 1.0f;
  }
  {
    ta_GpuCommand *command = add_command(TA_GPU_TEXTURE);
    command->x = 40; command->y = 40;
    command->w = 80; command->h = 60;
    command->texture = texture;
    command->color = ta_color(255, 255, 255, 255);
    command->p2 = 1;
    command->p3 = 1;
  }
  if (with_transform) { add_command(TA_GPU_TRANSFORM_POP); }
  textures[0].id = texture;
  textures[0].revision = 1;
  frame.texture_count = 1;
}

int main(void) {
  NSView *compute_view;
  NSView *raster_view;
  TestBackend compute;
  TestBackend raster;
  unsigned char *compute_pixels;
  unsigned char *raster_pixels;
  unsigned char *forced_pixels;
  int pixel_width;
  int pixel_height;
  int stride;
  int phase;

  @autoreleasepool {
    int index;
    [NSApplication sharedApplication];
    for (index = 0; index < 4 * 4; index++) {
      image_pixels[index * 4 + 0] = (unsigned char) (index * 16);
      image_pixels[index * 4 + 1] = 60;
      image_pixels[index * 4 + 2] = 200;
      image_pixels[index * 4 + 3] = 255;
    }
    for (index = 0; index < 8 * 8; index++) {
      atlas_pixels[index] = (unsigned char) (index * 4);
    }
    compute = create_backend(&compute_view, 1, 32);
    raster = create_backend(&raster_view, TA_METAL_COMPUTE_PAINT_OFF, 32);
    pixel_width = WIDTH;
    pixel_height = HEIGHT;
    stride = pixel_width * 4;
    compute_pixels = calloc((size_t) stride * (size_t) pixel_height, 1);
    raster_pixels = calloc((size_t) stride * (size_t) pixel_height, 1);
    forced_pixels = calloc((size_t) stride * (size_t) pixel_height, 1);
    assert(compute_pixels && raster_pixels && forced_pixels);

    for (phase = 0; phase < 3; phase++) {
      ta_PaintStats stats;
      Difference difference;
      build_plain(&compute, phase);
      assert(submit(&compute, 0, &stats) == 1);
      assert(stats.status == TA_PAINT_STATUS_PAINTED);
      assert(stats.frame_allocs == 0);
      read_target(&compute, compute_pixels, stride);
      build_plain(&raster, phase);
      assert(submit(&raster, 0, &stats) == 1);
      assert(stats.status == TA_PAINT_STATUS_PAINTED);
      read_target(&raster, raster_pixels, stride);
      difference = compare(compute_pixels, raster_pixels, pixel_width,
        pixel_height, stride, (pixel_width * pixel_height) / 100,
        "compute/raster");
      /* Curved and generated geometry uses different coverage rules in each
      ** painter: the compute path follows the CPU reference's analytic pixel
      ** tests while the raster path rasterizes triangles. Edge pixels can
      ** therefore differ by a whole colour; keep the comparison honest by
      ** requiring the mismatched pixels to stay under one percent. */
      if (difference.mismatched > (pixel_width * pixel_height) / 100) {
        fprintf(stderr, "compute/raster differ beyond tolerance: %d pixels, "
          "worst %d\n", difference.mismatched, difference.worst);
        return 1;
      }
      /* A forced compute repaint must reproduce the cached image exactly. */
      build_plain(&compute, phase);
      assert(submit(&compute, TA_FRAME_FORCE_PAINT, &stats) == 1);
      read_target(&compute, forced_pixels, stride);
      difference = compare(compute_pixels, forced_pixels, pixel_width,
        pixel_height, stride, 0, "compute cached/forced");
      if (difference.worst > 1) {
        fprintf(stderr, "compute cached/forced repaint differs\n");
        return 1;
      }
    }
    /* Asynchronous submit: no command-buffer wait happens during submit; the
    ** shared event retires the slot, and ta_metal_flush()/last_stats() expose
    ** the completed frame's counters. */
    {
      NSView *async_view;
      TestBackend async_backend;
      ta_PaintStats stats;
      ta_PaintStats last;
      uint64_t expected_frame;
      async_view = [[NSView alloc]
        initWithFrame:NSMakeRect(0, 0, WIDTH, HEIGHT)];
      async_backend = create_backend_for_view(async_view, 1, 16, 0);
      /* Six frames exercise the three-slot retirement and rolling hashes. */
      {
        int async_phase;
        for (async_phase = 0; async_phase < 6; async_phase++) {
          build_plain(&async_backend, async_phase);
          assert(submit(&async_backend, 0, &stats) == 1);
        }
      }
      expected_frame = frame.frame_id;
      assert(ta_metal_flush(async_backend.metal) == 1);
      assert(ta_metal_last_stats(async_backend.metal, &last) == 1);
      assert(last.frame_id == expected_frame);
      assert(last.status == TA_PAINT_STATUS_PAINTED);
      assert(last.painted == 1);
      assert(last.tiles_painted > 0);
      assert(last.frame_allocs == 0);
      read_target(&async_backend, compute_pixels, stride);
      build_plain(&raster, 5);
      assert(submit(&raster, 0, &stats) == 1);
      read_target(&raster, raster_pixels, stride);
      {
        Difference difference = compare(compute_pixels, raster_pixels,
          pixel_width, pixel_height, stride, (pixel_width * pixel_height) / 100,
          "async compute/raster");
        if (difference.mismatched > (pixel_width * pixel_height) / 100) {
          fprintf(stderr, "async compute/raster differ beyond tolerance\n");
          return 1;
        }
      }
      build_plain(&async_backend, 1);
      assert(submit(&async_backend, TA_FRAME_ALLOW_SKIP, &stats) >= 1);
      build_plain(&async_backend, 1);
      assert(submit(&async_backend, TA_FRAME_ALLOW_SKIP, &stats) == 0);
      assert(ta_metal_flush(async_backend.metal) == 1);
      ta_metal_destroy(async_backend.metal);
    }
    for (phase = 0; phase < 3; phase++) {
      ta_PaintStats stats;
      Difference difference;
      build_composed(&compute, phase);
      assert(submit(&compute, 0, &stats) == 1);
      assert(stats.frame_allocs == 0);
      read_target(&compute, compute_pixels, stride);
      build_composed(&compute, phase);
      assert(submit(&compute, TA_FRAME_FORCE_PAINT, &stats) == 1);
      assert(stats.frame_allocs == 0);
      read_target(&compute, forced_pixels, stride);
      difference = compare(compute_pixels, forced_pixels, pixel_width,
        pixel_height, stride, 0, "composed cached/forced");
      if (difference.worst > 1) {
        fprintf(stderr, "composed cached/forced repaint differs\n");
        return 1;
      }
    }
    /* The raster fallback has no composition or transform semantics, so it
    ** must reject such a frame instead of painting a partial image. */
    {
      ta_PaintStats stats;
      build_composed(&raster, 0);
      assert(submit(&raster, TA_FRAME_FORCE_PAINT, &stats) ==
        TA_PAINT_STATUS_ERROR_UNSUPPORTED);
      assert(stats.status == TA_PAINT_STATUS_ERROR_UNSUPPORTED);
    }

    /* The compute painter now owns 64 texture slots. Slot 33 must be
    ** computed, not silently sent to the raster path; a transform proves the
    ** compute kernel handled it because the raster path rejects transforms. */
    {
      NSView *wide_compute_view;
      NSView *wide_raster_view;
      TestBackend wide_compute;
      TestBackend wide_raster;
      ta_TextureId wide_compute_texture;
      ta_TextureId wide_raster_texture;
      ta_PaintStats stats;
      wide_compute = create_many_texture_backend(&wide_compute_view, 1,
        33, 40, &wide_compute_texture);
      wide_raster = create_many_texture_backend(&wide_raster_view,
        TA_METAL_COMPUTE_PAINT_OFF, 33, 40, &wide_raster_texture);
      build_wide_texture_frame(wide_compute_texture, 1);
      {
        int result = submit(&wide_compute, 0, &stats);
        if (result != 1) {
          fprintf(stderr, "texture slot 33 transform submit returned %d "
            "status %d\n", result, stats.status);
        }
        assert(result == 1);
      }
      assert(stats.status == TA_PAINT_STATUS_PAINTED);
      assert(stats.frame_allocs == 0);
      read_target(&wide_compute, compute_pixels, stride);
      build_wide_texture_frame(wide_raster_texture, 0);
      assert(submit(&wide_raster, 0, &stats) == 1);
      read_target(&wide_raster, raster_pixels, stride);
      {
        Difference difference = compare(compute_pixels, raster_pixels,
          pixel_width, pixel_height, stride, 0, "texture slot 33");
        if (difference.worst > 1) {
          fprintf(stderr, "texture slot 33 image differs\n");
          return 1;
        }
      }
      ta_metal_destroy(wide_compute.metal);
      ta_metal_destroy(wide_raster.metal);
    }
    /* A frame beyond the 64-entry compute array must use the raster fallback,
    ** not index out of bounds. */
    {
      NSView *fallback_compute_view;
      NSView *fallback_raster_view;
      TestBackend fallback_compute;
      TestBackend fallback_raster;
      ta_TextureId fallback_compute_texture;
      ta_TextureId fallback_raster_texture;
      ta_PaintStats stats;
      fallback_compute = create_many_texture_backend(&fallback_compute_view, 1,
        65, 70, &fallback_compute_texture);
      fallback_raster = create_many_texture_backend(&fallback_raster_view,
        TA_METAL_COMPUTE_PAINT_OFF, 65, 70, &fallback_raster_texture);
      build_wide_texture_frame(fallback_compute_texture, 0);
      assert(submit(&fallback_compute, 0, &stats) == 1);
      assert(stats.status == TA_PAINT_STATUS_PAINTED);
      assert(stats.frame_allocs == 0);
      read_target(&fallback_compute, compute_pixels, stride);
      build_wide_texture_frame(fallback_raster_texture, 0);
      assert(submit(&fallback_raster, 0, &stats) == 1);
      read_target(&fallback_raster, raster_pixels, stride);
      {
        Difference difference = compare(compute_pixels, raster_pixels,
          pixel_width, pixel_height, stride, 0, "texture slot fallback");
        if (difference.worst > 1) {
          fprintf(stderr, "texture slot fallback image differs\n");
          return 1;
        }
      }
      ta_metal_destroy(fallback_compute.metal);
      ta_metal_destroy(fallback_raster.metal);
    }
    /* A tile larger than 32 pixels is outside the compute kernel's threadgroup
    ** budget, so the backend must fall back to the raster path and still
    ** produce the same image. */
    {
      NSView *large_compute_view;
      NSView *large_raster_view;
      TestBackend large_compute;
      TestBackend large_raster;
      ta_PaintStats stats;
      large_compute = create_backend(&large_compute_view, 1, 64);
      large_raster = create_backend(&large_raster_view,
        TA_METAL_COMPUTE_PAINT_OFF, 64);
      build_plain(&large_compute, 1);
      assert(submit(&large_compute, 0, &stats) == 1);
      assert(stats.status == TA_PAINT_STATUS_PAINTED);
      assert(stats.frame_allocs == 0);
      read_target(&large_compute, compute_pixels, stride);
      build_plain(&large_raster, 1);
      assert(submit(&large_raster, 0, &stats) == 1);
      read_target(&large_raster, raster_pixels, stride);
      {
        Difference difference = compare(compute_pixels, raster_pixels,
          pixel_width, pixel_height, stride, 0, "large tile fallback");
        if (difference.worst > 1) {
          fprintf(stderr, "large tile fallback image differs\n");
          return 1;
        }
      }
      ta_metal_destroy(large_compute.metal);
      ta_metal_destroy(large_raster.metal);
    }
    /* Retina comparison: both backends target device pixels, so a window at
    ** backing scale 2 must still agree with the raster path. */
    {
      NSWindow *compute_window = [[NSWindow alloc]
        initWithContentRect:NSMakeRect(0, 0, WIDTH, HEIGHT)
        styleMask:NSWindowStyleMaskBorderless
        backing:NSBackingStoreBuffered defer:NO];
      NSWindow *raster_window = [[NSWindow alloc]
        initWithContentRect:NSMakeRect(0, 0, WIDTH, HEIGHT)
        styleMask:NSWindowStyleMaskBorderless
        backing:NSBackingStoreBuffered defer:NO];
      NSView *compute_scaled_view = [[NSView alloc]
        initWithFrame:NSMakeRect(0, 0, WIDTH, HEIGHT)];
      NSView *raster_scaled_view = [[NSView alloc]
        initWithFrame:NSMakeRect(0, 0, WIDTH, HEIGHT)];
      TestBackend scaled_compute;
      TestBackend scaled_raster;
      ta_PaintStats stats;
      float device_scale;
      int scaled_width, scaled_height, scaled_stride;
      unsigned char *scaled_compute_pixels;
      unsigned char *scaled_raster_pixels;
      [compute_window setContentView:compute_scaled_view];
      [raster_window setContentView:raster_scaled_view];
      scaled_compute = create_backend_for_view(compute_scaled_view, 1, 16, 1);
      scaled_raster = create_backend_for_view(raster_scaled_view,
        TA_METAL_COMPUTE_PAINT_OFF, 16, 1);
      device_scale = (float) compute_window.backingScaleFactor;
      if (device_scale < 1.0f) { device_scale = 1.0f; }
      scaled_width = (int) (WIDTH * device_scale);
      scaled_height = (int) (HEIGHT * device_scale);
      scaled_stride = scaled_width * 4;
      scaled_compute_pixels = calloc((size_t) scaled_stride *
        (size_t) scaled_height, 1);
      scaled_raster_pixels = calloc((size_t) scaled_stride *
        (size_t) scaled_height, 1);
      assert(scaled_compute_pixels && scaled_raster_pixels);
      build_plain(&scaled_compute, 2);
      assert(submit(&scaled_compute, 0, &stats) == 1);
      read_target(&scaled_compute, scaled_compute_pixels, scaled_stride);
      build_plain(&scaled_raster, 2);
      assert(submit(&scaled_raster, 0, &stats) == 1);
      read_target(&scaled_raster, scaled_raster_pixels, scaled_stride);
      {
        Difference difference = compare(scaled_compute_pixels,
          scaled_raster_pixels, scaled_width, scaled_height, scaled_stride,
          (scaled_width * scaled_height) / 100, "retina compute/raster");
        if (difference.mismatched > (scaled_width * scaled_height) / 100) {
          fprintf(stderr, "retina compute/raster differ beyond tolerance\n");
          return 1;
        }
      }
      free(scaled_compute_pixels);
      free(scaled_raster_pixels);
      ta_metal_destroy(scaled_compute.metal);
      ta_metal_destroy(scaled_raster.metal);
    }
    ta_metal_destroy(compute.metal);
    ta_metal_destroy(raster.metal);
    free(compute_pixels);
    free(raster_pixels);
    free(forced_pixels);
    printf("metal compute and raster paths agree on shared frames\n");
  }
  return 0;
}
