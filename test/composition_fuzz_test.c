#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "taushi.h"
#include "taushi_gpu.h"
#include "taushi_cpu.h"

#define WIDTH 256
#define HEIGHT 192
#define TILE_SIZE 32
#define MAX_TILES 64

static unsigned cached_pixels[WIDTH * HEIGHT];
static unsigned full_pixels[WIDTH * HEIGHT];
static ta_CacheTile cached_tiles[MAX_TILES];
static ta_CacheTile full_tiles[MAX_TILES];
static ta_CpuBackend cached;
static ta_CpuBackend full;
static ta_GpuCommand commands[128];
static ta_Vertex vertices[16];
static ta_Frame frame;
static uint64_t rng_state = 0x9e3779b97f4a7c15ull;

static uint32_t next_random(void) {
  rng_state ^= rng_state << 13;
  rng_state ^= rng_state >> 7;
  rng_state ^= rng_state << 17;
  return (uint32_t) (rng_state >> 16);
}

static int random_range(int low, int high) {
  if (high <= low) { return low; }
  return low + (int) (next_random() % (uint32_t) (high - low + 1));
}

static ta_Color random_color(int alpha) {
  return ta_color(random_range(0, 255), random_range(0, 255),
    random_range(0, 255), alpha);
}

static ta_GpuCommand *add_command(ta_GpuCommandType type) {
  ta_GpuCommand *command = &commands[frame.command_count++];
  memset(command, 0, sizeof(*command));
  command->type = type;
  command->texture = TA_GPU_NO_TEXTURE;
  return command;
}

static ta_Rect union_rect(ta_Rect first_rect, ta_Rect second_rect) {
  int min_x, min_y, max_x, max_y;
  if (first_rect.w <= 0 || first_rect.h <= 0) { return second_rect; }
  if (second_rect.w <= 0 || second_rect.h <= 0) { return first_rect; }
  min_x = ta_min(first_rect.x, second_rect.x);
  min_y = ta_min(first_rect.y, second_rect.y);
  max_x = ta_max(first_rect.x + first_rect.w, second_rect.x + second_rect.w);
  max_y = ta_max(first_rect.y + first_rect.h, second_rect.y + second_rect.h);
  return ta_rect(min_x, min_y, max_x - min_x, max_y - min_y);
}

static ta_Rect add_random_shape(void) {
  ta_GpuCommand *command;
  ta_Rect rect = ta_rect(random_range(0, WIDTH - 20),
    random_range(0, HEIGHT - 20), random_range(8, 70),
    random_range(8, 70));
  switch (random_range(0, 3)) {
    case 0:
      command = add_command(TA_GPU_RECT);
      command->p0 = (float) random_range(0, ta_min(rect.w, rect.h) / 2);
      break;
    case 1:
      command = add_command(TA_GPU_CIRCLE);
      break;
    case 2:
      command = add_command(TA_GPU_RING);
      command->p0 = (float) random_range(1, ta_max(1,
        ta_min(rect.w, rect.h) / 3));
      break;
    default:
      command = add_command(TA_GPU_DIAMOND);
      break;
  }
  command->x = (float) rect.x;
  command->y = (float) rect.y;
  command->w = (float) rect.w;
  command->h = (float) rect.h;
  command->color = random_color(random_range(80, 255));
  return rect;
}

static void build_frame(void) {
  int group;
  memset(commands, 0, sizeof(commands));
  memset(vertices, 0, sizeof(vertices));
  memset(&frame, 0, sizeof(frame));
  frame.commands = commands;
  frame.vertices = vertices;

  {
    ta_GpuCommand *background = add_command(TA_GPU_RECT);
    background->x = 0; background->y = 0;
    background->w = WIDTH; background->h = HEIGHT;
    background->color = random_color(255);
    background->flags = TA_GPU_FLAG_OPAQUE;
  }

  for (group = 0; group < 3; group++) {
    ta_Rect bounds = ta_rect(0, 0, 0, 0);
    int shape_count = random_range(1, 4);
    int shape;
    int use_shapes = random_range(0, 2) == 0;
    int expand_clip = random_range(0, 3) == 0;
    int style_padding = 0;
    ta_GpuCommand *begin;
    if (expand_clip) {
      ta_GpuCommand *clip = add_command(TA_GPU_CLIP_SET);
      clip->x = 0; clip->y = 0; clip->w = 1; clip->h = 1;
    }
    if (use_shapes) {
      begin = add_command(TA_GPU_SHAPES_BEGIN);
      begin->color = random_color(random_range(80, 255));
      begin->data0 = (uint32_t) random_color(255).a << 24 |
        (uint32_t) random_range(0, 255) << 16 |
        (uint32_t) random_range(0, 255) << 8 |
        (uint32_t) random_range(0, 255);
      begin->p0 = (float) random_range(0, 5);
      begin->p1 = (float) random_range(0, 12);
      style_padding = (int) (ta_max(begin->p0, begin->p1) + 0.999f) + 1;
    } else {
      begin = add_command(TA_GPU_ALPHA_BEGIN);
      begin->p0 = (float) random_range(0, 100) / 100.0f;
    }
    if (expand_clip) {
      ta_GpuCommand *clip = add_command(TA_GPU_CLIP_SET);
      clip->x = 0; clip->y = 0; clip->w = WIDTH; clip->h = HEIGHT;
    }
    for (shape = 0; shape < shape_count; shape++) {
      bounds = union_rect(bounds, add_random_shape());
    }
    if (style_padding > 0) {
      bounds.x -= style_padding;
      bounds.y -= style_padding;
      bounds.w += style_padding * 2;
      bounds.h += style_padding * 2;
    }
    begin->x = (float) bounds.x;
    begin->y = (float) bounds.y;
    begin->w = (float) bounds.w;
    begin->h = (float) bounds.h;
    {
      ta_GpuCommand *end = add_command(use_shapes ? TA_GPU_SHAPES_END :
        TA_GPU_ALPHA_END);
      end->x = (float) bounds.x;
      end->y = (float) bounds.y;
      end->w = (float) bounds.w;
      end->h = (float) bounds.h;
    }
  }

  {
    int min_x = WIDTH, min_y = HEIGHT, max_x = 0, max_y = 0;
    int corner;
    for (corner = 0; corner < 3; corner++) {
      vertices[corner].x = (float) random_range(0, WIDTH - 1);
      vertices[corner].y = (float) random_range(0, HEIGHT - 1);
      vertices[corner].color = random_color(255);
      if ((int) vertices[corner].x < min_x) { min_x = (int) vertices[corner].x; }
      if ((int) vertices[corner].y < min_y) { min_y = (int) vertices[corner].y; }
      if ((int) vertices[corner].x > max_x) { max_x = (int) vertices[corner].x; }
      if ((int) vertices[corner].y > max_y) { max_y = (int) vertices[corner].y; }
    }
    {
      ta_GpuCommand *triangle = add_command(TA_GPU_TRIANGLES);
      triangle->x = (float) min_x;
      triangle->y = (float) min_y;
      triangle->w = (float) (max_x - min_x + 1);
      triangle->h = (float) (max_y - min_y + 1);
      triangle->data0 = 0;
      triangle->data1 = 3;
    }
    vertices[3].x = (float) random_range(0, WIDTH - 1);
    vertices[3].y = (float) random_range(0, HEIGHT - 1);
    vertices[3].color = random_color(255);
    vertices[4].x = (float) random_range(0, WIDTH - 1);
    vertices[4].y = (float) random_range(0, HEIGHT - 1);
    vertices[4].color = random_color(255);
    {
      ta_GpuCommand *line = add_command(TA_GPU_LINES);
      int line_min_x = (int) ta_min(vertices[3].x, vertices[4].x);
      int line_min_y = (int) ta_min(vertices[3].y, vertices[4].y);
      int line_max_x = (int) ta_max(vertices[3].x, vertices[4].x);
      int line_max_y = (int) ta_max(vertices[3].y, vertices[4].y);
      line->x = (float) line_min_x;
      line->y = (float) line_min_y;
      line->w = (float) (line_max_x - line_min_x + 1);
      line->h = (float) (line_max_y - line_min_y + 1);
      line->p0 = 3.0f;
      line->data0 = 3;
      line->data1 = 2;
      frame.vertex_count = 5;
    }
  }
}

static int current_frame_index;

static void compare(void) {
  int index;
  for (index = 0; index < WIDTH * HEIGHT; index++) {
    if (cached_pixels[index] != full_pixels[index]) {
      fprintf(stderr,
        "frame %d pixel mismatch at %d,%d: cached %08x full %08x\n",
        current_frame_index, index % WIDTH, index / WIDTH,
        cached_pixels[index], full_pixels[index]);
      abort();
    }
  }
}

int main(void) {
  ta_PaintStats cached_stats;
  ta_PaintStats full_stats;
  int frame_index;
  assert(ta_cpu_backend_init(&cached, cached_pixels, WIDTH, HEIGHT,
    TILE_SIZE, cached_tiles, MAX_TILES));
  assert(ta_cpu_backend_init(&full, full_pixels, WIDTH, HEIGHT,
    TILE_SIZE, full_tiles, MAX_TILES));
  ta_cache_disable_bins(&full.cache);

  for (frame_index = 0; frame_index < 200; frame_index++) {
    int ret;
    current_frame_index = frame_index;
    build_frame();
    frame.flags = TA_FRAME_ALLOW_SKIP;
    ret = cached.backend.vt->submit(&cached.backend, &frame, &cached_stats);
    assert(ret >= 0);
    ta_cache_invalidate(&full.cache);
    ret = full.backend.vt->submit(&full.backend, &frame, &full_stats);
    assert(ret > 0);
    compare();
  }
  printf("all composition fuzz frames matched (%d frames)\n", frame_index);
  return 0;
}
