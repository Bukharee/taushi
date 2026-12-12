#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "taushi.h"
#include "taushi_cpu.h"
#include "taushi_ui.h"

#define WIDTH 200
#define HEIGHT 100
#define TILE_SIZE 32

static _Alignas(16) unsigned char context_memory[2 * 1024 * 1024];
static ta_MemoryArena arena;
static ta_Context *context;
static ta_CpuBackend cpu;
static unsigned pixels[WIDTH * HEIGHT];
static ta_CacheTile tiles[((WIDTH + TILE_SIZE - 1) / TILE_SIZE) *
  ((HEIGHT + TILE_SIZE - 1) / TILE_SIZE)];
static ta_Frame frame;

static int text_width(ta_Font font, const char *string, int length) {
  (void) string;
  (void) font;
  return length * 7;
}

static int text_height(ta_Font font) {
  (void) font;
  return 14;
}

static unsigned pixel_at(int x, int y) {
  return pixels[y * WIDTH + x];
}

int main(void) {
  assert(ta_arena_init(&arena, context_memory, sizeof(context_memory)));
  context = ta_context_create(&arena, NULL);
  assert(context);
  context->text_width = text_width;
  context->text_height = text_height;
  assert(ta_cpu_backend_init(&cpu, pixels, WIDTH, HEIGHT, TILE_SIZE, tiles,
    (int) (sizeof(tiles) / sizeof(tiles[0]))));

  ta_begin(context);
  ta_draw_rect(context, ta_rect(0, 0, WIDTH, HEIGHT),
    ta_color(255, 0, 0, 255));
  ta_clip_push(context, ta_rect(0, 0, 100, 50));
  ta_draw_rect(context, ta_rect(0, 0, WIDTH, HEIGHT),
    ta_color(0, 0, 255, 255));
  ta_clip_pop(context);
  ta_draw_rect(context, ta_rect(100, 0, 100, 50),
    ta_color(0, 255, 0, 255));
  ta_end(context);

  ta_get_frame(context, &frame);
  frame.flags |= TA_FRAME_FORCE_PAINT;
  assert(cpu.backend.vt->submit(&cpu.backend, &frame,
    &(ta_PaintStats) { 0 }) >= 0);

  assert(pixel_at(10, 10) == 0xff0000ffu);
  assert(pixel_at(120, 10) == 0xff00ff00u);
  assert(pixel_at(120, 80) == 0xffff0000u);

  /* A focus outline draws four clipped corner rings. Those clips must be
  ** balanced painter pushes, not absolute CLIP_SET commands that survive the
  ** surrounding cull clip. */
  memset(pixels, 0, sizeof(pixels));
  ta_begin(context);
  ta_draw_rect(context, ta_rect(0, 0, WIDTH, HEIGHT),
    ta_color(0, 0, 0, 255));
  ta_push_clip_rect(context, ta_rect(0, 0, 100, 50));
  ta_ui_focus_outline(context, ta_rect(20, 20, 50, 28),
    6.0f, 2, ta_color(0, 160, 255, 255));
  ta_pop_clip_rect(context);
  ta_draw_rect(context, ta_rect(120, 60, 40, 30),
    ta_color(0, 255, 0, 255));
  ta_end(context);
  ta_get_frame(context, &frame);
  frame.flags |= TA_FRAME_FORCE_PAINT;
  assert(cpu.backend.vt->submit(&cpu.backend, &frame,
    &(ta_PaintStats) { 0 }) >= 0);
  assert(pixel_at(130, 70) == 0xff00ff00u);

  /* Partially clipped text used to emit an absolute CLIP_SET and reset the
  ** painter to unclipped. The run must instead push and pop its own clip. */
  memset(pixels, 0, sizeof(pixels));
  ta_begin(context);
  ta_draw_rect(context, ta_rect(0, 0, WIDTH, HEIGHT),
    ta_color(0, 0, 0, 255));
  ta_push_clip_rect(context, ta_rect(0, 0, 20, 20));
  context->text = NULL;
  ta_draw_text(context, NULL, "hello", 5, ta_vec2(10, 10),
    ta_color(255, 255, 255, 255));
  ta_pop_clip_rect(context);
  ta_draw_rect(context, ta_rect(120, 60, 40, 30),
    ta_color(0, 255, 0, 255));
  ta_end(context);
  ta_get_frame(context, &frame);
  frame.flags |= TA_FRAME_FORCE_PAINT;
  assert(cpu.backend.vt->submit(&cpu.backend, &frame,
    &(ta_PaintStats) { 0 }) >= 0);
  assert(pixel_at(130, 70) == 0xff00ff00u);
  return 0;
}
