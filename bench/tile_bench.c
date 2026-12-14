/*
** Tile-size tuning benchmark for the reference backend.
**
** The same command stream is painted with 16, 32 and 64 pixel tiles. The
** numbers show the tradeoff between hash/bin overhead and repaint
** granularity; pick a tile size from measurement, not folklore.
*/

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "taushi.h"
#include "taushi_gpu.h"
#include "taushi_cpu.h"

#define WIDTH 800
#define HEIGHT 600
#define MAX_TILES 2048
#define MAX_COMMANDS 256
#define FRAMES 20
#define SHAPES 120

static unsigned pixels[WIDTH * HEIGHT];
static ta_GpuCommand commands[MAX_COMMANDS];
static ta_Frame frame;
static int moving_command;

static double now_ms(void) {
  return (double) clock() * 1000.0 / (double) CLOCKS_PER_SEC;
}

static ta_GpuCommand *add_command(ta_GpuCommandType type) {
  ta_GpuCommand *command = &commands[frame.command_count++];
  memset(command, 0, sizeof(*command));
  command->type = type;
  command->texture = TA_GPU_NO_TEXTURE;
  return command;
}

static void add_rect(int x, int y, int width, int height, ta_Color color,
  uint32_t flags)
{
  ta_GpuCommand *command = add_command(TA_GPU_RECT);
  command->x = (float) x;
  command->y = (float) y;
  command->w = (float) width;
  command->h = (float) height;
  command->color = color;
  command->flags = flags;
}

static void build_scene(void) {
  unsigned seed = 12345u;
  int index;
  memset(commands, 0, sizeof(commands));
  memset(&frame, 0, sizeof(frame));
  frame.commands = commands;
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(24, 27, 32, 255),
    TA_GPU_FLAG_OPAQUE);
  for (index = 0; index < SHAPES; index++) {
    int x, y, width, height;
    seed = seed * 1664525u + 1013904223u;
    x = (int) (seed % (WIDTH - 80));
    seed = seed * 1664525u + 1013904223u;
    y = (int) (seed % (HEIGHT - 60));
    seed = seed * 1664525u + 1013904223u;
    width = 20 + (int) (seed % 60);
    seed = seed * 1664525u + 1013904223u;
    height = 16 + (int) (seed % 44);
    switch (index % 4) {
      case 0:
        add_rect(x, y, width, height,
          ta_color((int) (seed & 0xff), 80, 160, 255), 0);
        break;
      case 1: {
        ta_GpuCommand *circle = add_command(TA_GPU_CIRCLE);
        circle->x = (float) x; circle->y = (float) y;
        circle->w = (float) width; circle->h = (float) height;
        circle->color = ta_color(80, (int) (seed & 0xff), 120, 230);
        break;
      }
      case 2: {
        ta_GpuCommand *ring = add_command(TA_GPU_RING);
        ring->x = (float) x; ring->y = (float) y;
        ring->w = (float) width; ring->h = (float) height;
        ring->p0 = 3.0f;
        ring->color = ta_color(220, 180, 60, 255);
        break;
      }
      default: {
        ta_GpuCommand *diamond = add_command(TA_GPU_DIAMOND);
        diamond->x = (float) x; diamond->y = (float) y;
        diamond->w = (float) width; diamond->h = (float) height;
        diamond->color = ta_color(120, 90, 220, 220);
        break;
      }
    }
  }
  {
    ta_GpuCommand *begin = add_command(TA_GPU_ALPHA_BEGIN);
    begin->x = 40; begin->y = 40; begin->w = 220; begin->h = 160;
    begin->p0 = 0.6f;
    add_rect(40, 40, 100, 100, ta_color(240, 80, 80, 255), 0);
    add_rect(100, 40, 100, 100, ta_color(240, 80, 80, 255), 0);
    {
      ta_GpuCommand *end = add_command(TA_GPU_ALPHA_END);
      end->x = 40; end->y = 40; end->w = 220; end->h = 160;
    }
  }
  moving_command = 1;
}

static void run_tile_size(int tile_size) {
  ta_CpuBackend backend;
  ta_CpuBackendConfig config;
  ta_CacheTile tile_storage[MAX_TILES];
  double local_ms = 0.0;
  double forced_ms = 0.0;
  unsigned long local_tiles = 0;
  int index;
  memset(&config, 0, sizeof(config));
  config.max_commands = MAX_COMMANDS;
  config.commands_per_tile = 64;
  config.coarse_shift = 3;
  if (!ta_cpu_backend_init_ex(&backend, pixels, WIDTH, HEIGHT, tile_size,
      tile_storage, MAX_TILES, &config)) {
    printf("tile %2d: init failed\n", tile_size);
    return;
  }
  for (index = 0; index < FRAMES; index++) {
    ta_PaintStats stats;
    double start;
    frame.flags = TA_FRAME_FORCE_PAINT;
    frame.frame_id++;
    start = now_ms();
    {
      int result = backend.backend.vt->submit(&backend.backend, &frame,
        &stats);
      assert(result >= 0);
      (void) result;
    }
    forced_ms += now_ms() - start;
  }
  for (index = 0; index < FRAMES; index++) {
    ta_PaintStats stats;
    double start;
    commands[moving_command].color.r = (unsigned char) (index * 7);
    commands[moving_command].color.g = (unsigned char) (255 - index * 5);
    frame.flags = TA_FRAME_ALLOW_SKIP;
    frame.frame_id++;
    start = now_ms();
    {
      int result = backend.backend.vt->submit(&backend.backend, &frame,
        &stats);
      assert(result >= 0);
      (void) result;
    }
    local_ms += now_ms() - start;
    local_tiles += stats.tiles_painted;
  }
  printf("tile %2d: %3d tiles  forced %7.3f ms  local %7.3f ms"
    "  %5.1f tiles/frame\n", tile_size,
    backend.cache.cols * backend.cache.rows, forced_ms / FRAMES,
    local_ms / FRAMES, (double) local_tiles / FRAMES);
  backend.backend.vt->shutdown(&backend.backend);
}

int main(void) {
  build_scene();
  printf("taushi tile bench: %dx%d, %d commands\n", WIDTH, HEIGHT,
    frame.command_count);
  run_tile_size(16);
  run_tile_size(32);
  run_tile_size(64);
  return 0;
}
