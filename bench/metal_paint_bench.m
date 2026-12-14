/*
** Cached-vs-forced Metal benchmark.
**
** Run under powermetrics (or another external power sampler) to compare the
** retained path with a forced repaint of the same scene. The numbers printed
** here are submit time, painted tiles and draw calls; wall power is sampled
** outside the program so the benchmark does not need special privileges.
*/

#import <Cocoa/Cocoa.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "taushi.h"
#include "taushi_metal.h"

#define WIDTH 800
#define HEIGHT 600
#define TILE_SIZE 16
#define MAX_COMMANDS 512
#define FRAMES 60
#define SHAPES 160

static ta_GpuCommand commands[MAX_COMMANDS];
static ta_Frame frame;
static ta_MetalBackend *metal;
static ta_Backend *backend;
static int moving_command;
static int frame_count = FRAMES;
static int async_mode;

static double now_ms(void) {
  return CFAbsoluteTimeGetCurrent() * 1000.0;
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
  unsigned seed = 98765u;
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
  moving_command = 1;
}

static void run_phase(const char *name, uint32_t flags, int change_moving,
  int frames)
{
  double total_ms = 0.0;
  double hash_ms = 0.0;
  double paint_ms = 0.0;
  double wait_ms = 0.0;
  unsigned long painted_tiles = 0;
  unsigned long draw_calls = 0;
  unsigned long skipped_frames = 0;
  int frame_index;
  for (frame_index = 0; frame_index < frames; frame_index++) {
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
    result = backend->vt->submit(backend, &frame, &stats);
    total_ms += now_ms() - start;
    if (result < 0) {
      fprintf(stderr, "%s: submit failed with %d\n", name, result);
      return;
    }
    if (result == 0) { skipped_frames++; }
    if (!async_mode) {
      hash_ms += stats.hash_time_ms;
      paint_ms += stats.paint_time_ms;
      wait_ms += stats.wait_time_ms;
      painted_tiles += stats.tiles_painted;
      draw_calls += stats.draw_calls;
    }
  }
  if (async_mode) {
    ta_PaintStats completed;
    if (!ta_metal_flush(metal)) {
      fprintf(stderr, "%s: flush failed\n", name);
      return;
    }
    if (ta_metal_last_stats(metal, &completed)) {
      painted_tiles = completed.tiles_painted;
      draw_calls = completed.draw_calls;
      hash_ms = completed.hash_time_ms;
      paint_ms = completed.paint_time_ms;
      wait_ms = completed.wait_time_ms;
    }
    printf("%-14s %8.3f ms/frame CPU  %7.1f tiles(last)  %6.1f draws(last)  "
      "hash %6.3f  paint %6.3f  wait %6.3f  %2lu/%d skipped  async\n", name,
      total_ms / frames, (double) painted_tiles, (double) draw_calls,
      hash_ms, paint_ms, wait_ms, skipped_frames, frames);
    return;
  }
  printf("%-14s %8.3f ms/frame  %7.1f tiles/frame  %6.1f draws/frame  "
    "hash %6.3f  paint %6.3f  wait %6.3f  %2lu/%d skipped\n", name,
    total_ms / frames, (double) painted_tiles / frames,
    (double) draw_calls / frames, hash_ms / frames, paint_ms / frames,
    wait_ms / frames, skipped_frames, frames);
}

int main(int argc, char **argv) {
  @autoreleasepool {
    ta_MetalConfig config;
    int tile_size = TILE_SIZE;
    uint32_t commands_per_tile = 64;
    uint32_t use_compute_paint = 1;
    const char *only_phase = NULL;
    int argument;
    NSWindow *window;
    NSView *view;
    for (argument = 1; argument < argc; argument++) {
      if (strncmp(argv[argument], "--tile=", 7) == 0) {
        tile_size = atoi(argv[argument] + 7);
      } else if (strcmp(argv[argument], "--raster") == 0) {
        use_compute_paint = TA_METAL_COMPUTE_PAINT_OFF;
      } else if (strcmp(argv[argument], "--async") == 0) {
        async_mode = 1;
      } else if (strncmp(argv[argument], "--commands-per-tile=", 20) == 0) {
        commands_per_tile = (uint32_t) atoi(argv[argument] + 20);
      } else if (strncmp(argv[argument], "--frames=", 9) == 0) {
        frame_count = atoi(argv[argument] + 9);
      } else if (strncmp(argv[argument], "--only-phase=", 13) == 0) {
        only_phase = argv[argument] + 13;
      } else {
        fprintf(stderr, "usage: %s [--tile=N] [--raster] "
          "[--commands-per-tile=N]\n", argv[0]);
        return 2;
      }
    }
    if (frame_count < 1) {
      fprintf(stderr, "bench: --frames must be positive\n");
      return 2;
    }
    if (tile_size < 1 || tile_size > 32) {
      fprintf(stderr, "bench: tile size must be 1..32 for the compute path\n");
      return 2;
    }
    [NSApplication sharedApplication];
    window = [[NSWindow alloc]
      initWithContentRect:NSMakeRect(0, 0, WIDTH, HEIGHT)
      styleMask:NSWindowStyleMaskBorderless
      backing:NSBackingStoreBuffered defer:NO];
    view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, WIDTH, HEIGHT)];
    [window setContentView:view];
    memset(&config, 0, sizeof(config));
    config.command_capacity = MAX_COMMANDS;
    config.glyph_capacity = 16;
    config.vertex_capacity = 16;
    config.texture_capacity = 4;
    config.tile_size = tile_size;
    config.commands_per_tile = commands_per_tile;
    config.use_compute_paint = use_compute_paint;
    config.synchronous_submit = async_mode ? 0 : 1;
    metal = ta_metal_create((__bridge void*) view, WIDTH, HEIGHT, &config);
    if (!metal) {
      fprintf(stderr, "Metal backend creation failed\n");
      return 1;
    }
    backend = ta_metal_backend(metal);
    build_scene();
    printf("taushi Metal bench: %dx%d at scale %.1f, %d commands, tile %d, "
      "compute %s\n", WIDTH, HEIGHT,
      (double) window.backingScaleFactor, frame.command_count, tile_size,
      use_compute_paint == TA_METAL_COMPUTE_PAINT_OFF ? "off" : "on");
    if (async_mode) { printf("submit mode: async (CPU encode, flush per phase)\n"); }
    if (only_phase) {
      run_phase("warmup", TA_FRAME_FORCE_PAINT, 0, 8);
      if (strcmp(only_phase, "idle") == 0) {
        run_phase("idle", TA_FRAME_ALLOW_SKIP, 0, frame_count);
      } else if (strcmp(only_phase, "local") == 0) {
        run_phase("local change", TA_FRAME_ALLOW_SKIP, 1, frame_count);
      } else if (strcmp(only_phase, "forced") == 0) {
        run_phase("forced paint", TA_FRAME_FORCE_PAINT, 1, frame_count);
      } else if (strcmp(only_phase, "warmup") == 0) {
        run_phase("warmup", TA_FRAME_FORCE_PAINT, 0, frame_count);
      } else {
        fprintf(stderr, "bench: unknown phase %s\n", only_phase);
        return 2;
      }
    } else {
      run_phase("warmup", TA_FRAME_FORCE_PAINT, 0, frame_count);
      run_phase("idle", TA_FRAME_ALLOW_SKIP, 0, frame_count);
      run_phase("local change", TA_FRAME_ALLOW_SKIP, 1, frame_count);
      run_phase("forced paint", TA_FRAME_FORCE_PAINT, 1, frame_count);
    }
    ta_metal_destroy(metal);
  }
  return 0;
}
