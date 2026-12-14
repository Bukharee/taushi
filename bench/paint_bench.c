/*
** Cached-vs-forced painting benchmark for the reference backend.
**
** This measures the CPU cost of the same damage model the GPU backend uses:
** whole-frame skip, a local change, and a forced full repaint. It is also a
** harness for external power sampling on platforms where tools such as
** powermetrics are available.
*/

#include <stdio.h>
#include <string.h>
#include <time.h>
#include "taushi.h"
#include "taushi_gpu.h"
#include "taushi_cpu.h"
#include "taushi_codec.h"

#define WIDTH 800
#define HEIGHT 600
#define TILE_SIZE 32
#define MAX_TILES 512
#define MAX_COMMANDS 512
#define FRAMES 30
#define SHAPES 120

static unsigned pixels[WIDTH * HEIGHT];
static ta_CacheTile tiles[MAX_TILES];
static ta_CpuBackend backend;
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

static void run_phase(const char *name, uint32_t flags, int change_moving) {
  double total_ms = 0.0;
  unsigned long painted_tiles = 0;
  unsigned long skipped_frames = 0;
  int frame_index;
  for (frame_index = 0; frame_index < FRAMES; frame_index++) {
    ta_PaintStats stats;
    double start;
    int result;
    if (change_moving) {
      ta_GpuCommand *command = &commands[moving_command];
      command->color.r = (unsigned char) (frame_index * 7);
      command->color.g = (unsigned char) (255 - frame_index * 5);
    }
    frame.flags = flags;
    frame.frame_id++;
    start = now_ms();
    result = backend.backend.vt->submit(&backend.backend, &frame, &stats);
    total_ms += now_ms() - start;
    if (result < 0) {
      fprintf(stderr, "%s: submit failed with %d\n", name, result);
      return;
    }
    painted_tiles += stats.tiles_painted;
    if (result == 0) { skipped_frames++; }
  }
  printf("%-14s %8.3f ms/frame  %7.1f tiles/frame  %2lu/%d skipped\n",
    name, total_ms / FRAMES, (double) painted_tiles / FRAMES,
    skipped_frames, FRAMES);
}

int main(void) {
  if (!ta_cpu_backend_init(&backend, pixels, WIDTH, HEIGHT, TILE_SIZE,
      tiles, MAX_TILES)) {
    fprintf(stderr, "backend init failed\n");
    return 1;
  }
  build_scene();
  {
    static unsigned char compressed[MAX_COMMANDS * 64 * 2];
    size_t compressed_bytes = ta_command_stream_compress(frame.commands,
      frame.command_count, compressed, sizeof(compressed));
    printf("taushi paint bench: %dx%d, %d commands, %d tiles\n",
      WIDTH, HEIGHT, frame.command_count,
      (WIDTH + TILE_SIZE - 1) / TILE_SIZE *
      ((HEIGHT + TILE_SIZE - 1) / TILE_SIZE));
    if (compressed_bytes > 0) {
      printf("command stream: %u bytes raw, %zu bytes compressed\n",
        frame.command_count * (unsigned) sizeof(ta_GpuCommand),
        compressed_bytes);
    }
  }

  /* Warm the retained target and the per-tile lists. */
  run_phase("warmup", TA_FRAME_FORCE_PAINT, 0);
  run_phase("idle", TA_FRAME_ALLOW_SKIP, 0);
  run_phase("local change", TA_FRAME_ALLOW_SKIP, 1);
  run_phase("forced paint", TA_FRAME_FORCE_PAINT, 1);

  backend.backend.vt->shutdown(&backend.backend);
  return 0;
}
