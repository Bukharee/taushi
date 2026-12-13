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
static ta_Frame frame;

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

static void submit(void) {
  ta_PaintStats stats;
  memset(&stats, 0, sizeof(stats));
  frame.flags = TA_FRAME_FORCE_PAINT;
  assert(cpu.backend.vt->submit(&cpu.backend, &frame, &stats) >= 0);
  assert(stats.painted);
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
  test_alpha_barrier();
  test_nested_alpha();
  test_shape_group();
  test_shape_group_clip();
  test_triangles_and_lines();
  cpu.backend.vt->shutdown(&cpu.backend);
  printf("all CPU composition tests passed\n");
  return 0;
}
