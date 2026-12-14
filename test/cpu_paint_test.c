#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "taushi.h"
#include "taushi_gpu.h"
#include "taushi_cpu.h"

#define WIDTH 96
#define HEIGHT 96
#define TILE_SIZE 32
#define MAX_TILES 16

static unsigned pixels[WIDTH * HEIGHT];
static ta_CacheTile tiles[MAX_TILES];
static ta_CpuBackend cpu;
static ta_GpuCommand commands[64];
static ta_Vertex vertices[64];
static ta_Glyph glyph_storage[4];
static ta_Frame frame;
static ta_TextureId transform_texture;

static unsigned pixel_at(int x, int y) {
  return pixels[y * WIDTH + x];
}

static int channel(unsigned pixel, int shift) {
  return (int) ((pixel >> shift) & 0xff);
}

static int red_at(int x, int y) { return channel(pixel_at(x, y), 16); }
static int green_at(int x, int y) { return channel(pixel_at(x, y), 8); }
static int blue_at(int x, int y) { return channel(pixel_at(x, y), 0); }

static void clear_frame(void) {
  memset(commands, 0, sizeof(commands));
  memset(vertices, 0, sizeof(vertices));
  memset(&frame, 0, sizeof(frame));
  frame.commands = commands;
  frame.vertices = vertices;
  frame.commands = commands;
}

static ta_GpuCommand *add_command(ta_GpuCommandType type) {
  ta_GpuCommand *command = &commands[frame.command_count++];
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

static void add_background(ta_Color color) {
  add_rect(0, 0, WIDTH, HEIGHT, color);
}

static void submit_with_flags(uint32_t flags) {
  ta_PaintStats stats;
  memset(&stats, 0, sizeof(stats));
  frame.flags = flags;
  assert(cpu.backend.vt->submit(&cpu.backend, &frame, &stats) >= 0);
  if (flags & TA_FRAME_FORCE_PAINT) { assert(stats.painted); }
}

static void submit(void) {
  submit_with_flags(TA_FRAME_FORCE_PAINT);
}

static ta_GpuCommand *add_transform(ta_Affine transform) {
  ta_GpuCommand *command = add_command(TA_GPU_TRANSFORM_PUSH);
  union { float f; uint32_t u; } e, f;
  command->x = 0; command->y = 0;
  command->w = WIDTH; command->h = HEIGHT;
  command->p0 = transform.a;
  command->p1 = transform.b;
  command->p2 = transform.c;
  command->p3 = transform.d;
  e.f = transform.e;
  f.f = transform.f;
  command->data0 = e.u;
  command->data1 = f.u;
  return command;
}

static void add_transform_pop(void) {
  ta_GpuCommand *command = add_command(TA_GPU_TRANSFORM_POP);
  command->x = 0; command->y = 0;
  command->w = WIDTH; command->h = HEIGHT;
}

static void test_alpha_barrier(void) {
  ta_GpuCommand *begin;
  clear_frame();
  add_background(ta_color(0, 0, 0, 255));
  begin = add_command(TA_GPU_ALPHA_BEGIN);
  begin->p0 = 0.5f;
  begin->x = 8; begin->y = 8; begin->w = 64; begin->h = 64;
  add_rect(8, 8, 32, 32, ta_color(255, 0, 0, 255));
  add_rect(24, 8, 32, 32, ta_color(255, 0, 0, 255));
  {
    ta_GpuCommand *end = add_command(TA_GPU_ALPHA_END);
    end->x = 8; end->y = 8; end->w = 64; end->h = 64;
  }
  submit();

  /* Two 50% children would blend to 75% red if each faded separately. The
  ** barrier renders them together and composites the group once. */
  assert(red_at(20, 20) >= 124 && red_at(20, 20) <= 130);
  assert(red_at(40, 20) >= 124 && red_at(40, 20) <= 130);
  assert(red_at(80, 80) == 0);
  printf("ok: alpha barrier composites overlapping children once\n");
}

static void test_nested_alpha(void) {
  ta_GpuCommand *outer;
  ta_GpuCommand *inner;
  clear_frame();
  add_background(ta_color(0, 0, 0, 255));
  outer = add_command(TA_GPU_ALPHA_BEGIN);
  outer->p0 = 0.5f;
  outer->x = 0; outer->y = 0; outer->w = WIDTH; outer->h = HEIGHT;
  add_rect(8, 8, 32, 32, ta_color(255, 0, 0, 255));
  inner = add_command(TA_GPU_ALPHA_BEGIN);
  inner->p0 = 0.5f;
  inner->x = 8; inner->y = 8; inner->w = 32; inner->h = 32;
  add_rect(8, 8, 32, 32, ta_color(0, 0, 255, 255));
  {
    ta_GpuCommand *end = add_command(TA_GPU_ALPHA_END);
    end->x = 8; end->y = 8; end->w = 32; end->h = 32;
  }
  {
    ta_GpuCommand *end = add_command(TA_GPU_ALPHA_END);
    end->x = 0; end->y = 0; end->w = WIDTH; end->h = HEIGHT;
  }
  submit();
  assert(red_at(20, 20) >= 60 && red_at(20, 20) <= 68);
  assert(blue_at(20, 20) >= 60 && blue_at(20, 20) <= 68);
  printf("ok: nested alpha barriers compose inner before outer\n");
}

static void test_shape_group(void) {
  ta_GpuCommand *begin;
  clear_frame();
  add_background(ta_color(0, 0, 0, 255));
  begin = add_command(TA_GPU_SHAPES_BEGIN);
  begin->x = 8; begin->y = 8; begin->w = 56; begin->h = 24;
  begin->color = ta_color(0, 255, 0, 255);
  begin->data0 = 0xff0000ffu; /* opaque red outline, 0xAABBGGRR */
  begin->p0 = 4.0f;
  add_rect(8, 8, 32, 24, ta_color(255, 255, 255, 255));
  add_rect(32, 8, 32, 24, ta_color(255, 255, 255, 255));
  {
    ta_GpuCommand *end = add_command(TA_GPU_SHAPES_END);
    end->x = 8; end->y = 8; end->w = 56; end->h = 24;
  }
  submit();

  /* The internal seam at x=32 is not an outline edge: both children are one
  ** silhouette. A per-shape painter would leave a red vertical line here. */
  assert(green_at(30, 20) > 200 && red_at(30, 20) < 60);
  assert(green_at(34, 20) > 200 && red_at(34, 20) < 60);
  /* The outer left edge still carries the group outline. */
  assert(red_at(8, 20) > 150);
  printf("ok: shape group fills a combined silhouette\n");
}

static void test_triangles_and_lines(void) {
  ta_GpuCommand *triangle;
  ta_GpuCommand *line;
  clear_frame();
  add_background(ta_color(0, 0, 0, 255));
  vertices[0] = (ta_Vertex) { 10, 10, 0, 0,
    { 255, 0, 0, 255 } };
  vertices[1] = (ta_Vertex) { 50, 10, 0, 0,
    { 255, 0, 0, 255 } };
  vertices[2] = (ta_Vertex) { 30, 50, 0, 0,
    { 255, 0, 0, 255 } };
  triangle = add_command(TA_GPU_TRIANGLES);
  triangle->x = 10; triangle->y = 10; triangle->w = 40; triangle->h = 40;
  triangle->data0 = 0;
  triangle->data1 = 3;
  vertices[3] = (ta_Vertex) { 10, 70, 0, 0,
    { 0, 0, 255, 255 } };
  vertices[4] = (ta_Vertex) { 50, 70, 0, 0,
    { 0, 0, 255, 255 } };
  line = add_command(TA_GPU_LINES);
  line->x = 8; line->y = 68; line->w = 44; line->h = 4;
  line->data0 = 3;
  line->data1 = 2;
  line->p0 = 4.0f;
  frame.vertex_count = 5;
  submit();
  assert(red_at(30, 20) > 200);
  assert(green_at(30, 20) == 0);
  assert(blue_at(30, 70) > 200);
  printf("ok: CPU triangles and lines rasterize\n");
}

static void test_shape_group_clip(void) {
  ta_GpuCommand *begin;
  clear_frame();
  add_background(ta_color(0, 0, 0, 255));
  {
    ta_GpuCommand *clip = add_command(TA_GPU_CLIP_SET);
    clip->x = 0; clip->y = 0; clip->w = 32; clip->h = 64;
  }
  begin = add_command(TA_GPU_SHAPES_BEGIN);
  begin->x = 0; begin->y = 0; begin->w = 64; begin->h = 64;
  begin->color = ta_color(0, 255, 0, 255);
  begin->p0 = 0.0f;
  add_rect(0, 0, 64, 64, ta_color(255, 255, 255, 255));
  {
    ta_GpuCommand *end = add_command(TA_GPU_SHAPES_END);
    end->x = 0; end->y = 0; end->w = 64; end->h = 64;
  }
  submit();
  assert(green_at(16, 20) > 200);
  assert(green_at(48, 20) == 0);
  printf("ok: shape groups respect the enclosing clip\n");

  /* A CLIP_SET inside the group can expand it again. */
  clear_frame();
  add_background(ta_color(0, 0, 0, 255));
  {
    ta_GpuCommand *clip = add_command(TA_GPU_CLIP_SET);
    clip->x = 0; clip->y = 0; clip->w = 32; clip->h = 64;
  }
  begin = add_command(TA_GPU_SHAPES_BEGIN);
  begin->x = 0; begin->y = 0; begin->w = 64; begin->h = 64;
  begin->color = ta_color(0, 255, 0, 255);
  {
    ta_GpuCommand *clip = add_command(TA_GPU_CLIP_SET);
    clip->x = 0; clip->y = 0; clip->w = 96; clip->h = 96;
  }
  add_rect(0, 0, 64, 64, ta_color(255, 255, 255, 255));
  {
    ta_GpuCommand *end = add_command(TA_GPU_SHAPES_END);
    end->x = 0; end->y = 0; end->w = 64; end->h = 64;
  }
  submit();
  assert(green_at(48, 20) > 200);
  printf("ok: a shape group can expand its clip internally\n");
}

static void test_transforms(void) {
  ta_Affine transform = ta_affine_identity();

  clear_frame();
  add_background(ta_color(0, 0, 0, 255));
  transform.e = 10.0f;
  transform.f = 20.0f;
  add_transform(transform);
  add_rect(0, 0, 20, 20, ta_color(255, 0, 0, 255));
  add_transform_pop();
  submit_with_flags(TA_FRAME_ALLOW_SKIP);
  assert(red_at(15, 25) > 200);
  assert(red_at(5, 5) == 0);

  /* Moving the transform must repaint the old and new tiles. */
  clear_frame();
  add_background(ta_color(0, 0, 0, 255));
  transform.e = 30.0f;
  transform.f = 40.0f;
  add_transform(transform);
  add_rect(0, 0, 20, 20, ta_color(255, 0, 0, 255));
  add_transform_pop();
  submit_with_flags(TA_FRAME_ALLOW_SKIP);
  assert(red_at(35, 45) > 200);
  assert(red_at(15, 25) == 0);

  /* A rotated rectangle is rasterized through the inverse transform. */
  clear_frame();
  add_background(ta_color(0, 0, 0, 255));
  transform = ta_affine_identity();
  transform.a = 0.0f; transform.b = 1.0f;
  transform.c = -1.0f; transform.d = 0.0f;
  transform.e = 50.0f; transform.f = 0.0f;
  add_transform(transform);
  add_rect(0, 0, 20, 10, ta_color(0, 255, 0, 255));
  add_transform_pop();
  submit();
  assert(green_at(45, 5) > 200);

  /* Textures and glyph runs use the inverse transform. */
  clear_frame();
  add_background(ta_color(0, 0, 0, 255));
  transform = ta_affine_identity();
  transform.e = 10.0f;
  transform.f = 20.0f;
  add_transform(transform);
  {
    ta_GpuCommand *texture = add_command(TA_GPU_TEXTURE);
    texture->x = 0; texture->y = 0; texture->w = 20; texture->h = 20;
    texture->texture = transform_texture;
    texture->color = ta_color(255, 255, 255, 255);
    texture->p0 = 0; texture->p1 = 0; texture->p2 = 1; texture->p3 = 1;
  }
  add_transform_pop();
  submit();
  assert(red_at(15, 25) > 200 && green_at(15, 25) > 200);

  clear_frame();
  add_background(ta_color(0, 0, 0, 255));
  frame.glyphs = glyph_storage;
  frame.glyph_count = 1;
  glyph_storage[0] = (ta_Glyph) { 0, 0, 20, 20, 0, 0, 1, 1 };
  add_transform(transform);
  {
    ta_GpuCommand *glyphs = add_command(TA_GPU_GLYPHS);
    glyphs->x = 0; glyphs->y = 0; glyphs->w = 20; glyphs->h = 20;
    glyphs->texture = transform_texture;
    glyphs->color = ta_color(255, 255, 255, 255);
    glyphs->data0 = 0;
    glyphs->data1 = 1;
  }
  add_transform_pop();
  submit();
  assert(red_at(15, 25) > 200 && green_at(15, 25) > 200);

  /* Generated geometry uses the forward transform. */
  clear_frame();
  add_background(ta_color(0, 0, 0, 255));
  transform = ta_affine_identity();
  transform.e = 10.0f;
  transform.f = 10.0f;
  add_transform(transform);
  vertices[0] = (ta_Vertex) { 0, 0, 0, 0, { 255, 0, 0, 255 } };
  vertices[1] = (ta_Vertex) { 20, 0, 0, 0, { 255, 0, 0, 255 } };
  vertices[2] = (ta_Vertex) { 10, 20, 0, 0, { 255, 0, 0, 255 } };
  {
    ta_GpuCommand *triangle = add_command(TA_GPU_TRIANGLES);
    triangle->x = 0; triangle->y = 0;
    triangle->w = 20; triangle->h = 20;
    triangle->data0 = 0;
    triangle->data1 = 3;
  }
  add_transform_pop();
  frame.vertex_count = 3;
  submit();
  assert(red_at(20, 20) > 200);
  printf("ok: CPU transforms cover shapes, textures, glyphs and geometry\n");
}

int main(void) {
  ta_CpuBackendConfig config;
  ta_CpuBackend configured;
  static unsigned configured_pixels[WIDTH * HEIGHT];
  static ta_CacheTile configured_tiles[MAX_TILES];
  memset(&config, 0, sizeof(config));
  config.max_commands = 4;
  config.commands_per_tile = 2;
  config.coarse_shift = 1;
  assert(ta_cpu_backend_init_ex(&configured, configured_pixels, WIDTH,
    HEIGHT, TILE_SIZE, configured_tiles, MAX_TILES, &config));
  assert(configured.bins_max_commands == 4);
  assert(configured.bins_commands_per_tile == 2);
  assert(configured.bins_coarse_shift == 1);
  configured.backend.vt->shutdown(&configured.backend);

  assert(ta_cpu_backend_init(&cpu, pixels, WIDTH, HEIGHT, TILE_SIZE,
    tiles, MAX_TILES));
  {
    static unsigned char transform_pixels[4] = { 255, 255, 255, 255 };
    ta_TextureDesc description;
    memset(&description, 0, sizeof(description));
    description.width = 2;
    description.height = 2;
    description.format = TA_TEXTURE_R8;
    description.native = transform_pixels;
    assert(cpu.backend.vt->create_texture(&cpu.backend, &description,
      &transform_texture));
  }
  test_alpha_barrier();
  test_nested_alpha();
  test_shape_group();
  test_shape_group_clip();
  test_triangles_and_lines();
  test_transforms();
  cpu.backend.vt->shutdown(&cpu.backend);
  printf("all CPU composition tests passed\n");
  return 0;
}
