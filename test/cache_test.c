#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "taushi.h"
#include "taushi_cache.h"

#define WIDTH  320
#define HEIGHT 240
#define MAX_TILES 512

static _Alignas(16) unsigned char context_memory[4 * 1024 * 1024];
static ta_MemoryArena context_arena;
static ta_Context *ctx;
static ta_Cache cache;
static ta_CacheTile tile_storage[MAX_TILES];
static ta_Frame frame;
static const char *button_label = "Button";
static ta_Color background = { 40, 44, 52, 255 };
static int popup_open;

static int text_width(ta_Font font, const char *str, int len) {
  (void) font;
  if (len < 0) { len = (int) strlen(str); }
  return len * 8;
}

static int text_height(ta_Font font) {
  (void) font;
  return 16;
}

static void build_ui(int width, int height) {
  ta_begin(ctx);
  ta_draw_rect(ctx, ta_rect(0, 0, width, height), background);
  if (ta_begin_window(ctx, "Test Window", ta_rect(20, 20, 240, 180))) {
    ta_layout_row(ctx, 1, (int[]) { -1 }, 0);
    if (ta_button(ctx, button_label)) { }
    ta_label(ctx, "Hello world");
    ta_end_window(ctx);
  }
  if (popup_open) {
    if (ta_begin_popup(ctx, "Test Popup")) {
      ta_GpuCommand *cmd = ta_push_command(ctx, 100);
      cmd->x = 200; cmd->y = 120; cmd->w = 10; cmd->h = 10;
      cmd->data0 = 0x12345678;
      ta_end_popup(ctx);
    }
  }
  ta_end(ctx);
}

static int update(void) {
  ta_get_frame(ctx, &frame);
  return ta_cache_update(&cache, &frame);
}

static void frame_at(int x, int y) {
  ta_input_mousemove(ctx, x, y);
  build_ui(WIDTH, HEIGHT);
}

static int count_commands(void) {
  ta_GpuCommand *cmd = NULL;
  int n = 0;
  while (ta_next_command(ctx, &cmd)) { n++; }
  return n;
}

static int dirty_area(void) {
  int cursor = 0, area = 0;
  ta_Rect r;
  while (ta_cache_next_dirty(&cache, &cursor, &r)) {
    area += r.w * r.h;
  }
  return area;
}

static int tile_area(void) {
  int x, y, area = 0;
  for (y = 0; y < cache.rows; y++) {
    for (x = 0; x < cache.cols; x++) {
      ta_Rect r;
      ta_cache_get_tile_rect(&cache, x, y, &r);
      area += r.w * r.h;
    }
  }
  return area;
}

static void test_init_and_idle(void) {
  int dirty, total;
  assert(ta_cache_init(&cache, WIDTH, HEIGHT, 32, tile_storage, MAX_TILES));
  total = cache.cols * cache.rows;
  assert(total == 80);

  frame_at(0, 0);
  dirty = update();
  assert(dirty == total);           /* first update paints everything */
  assert(dirty_area() == tile_area());

  frame_at(0, 0);
  assert(update() == 0);            /* identical commands -> no paint */
  printf("ok: idle frame is free (%d tiles)\n", total);
}


static void test_hover_invalidates_locally(void) {
  int dirty, total = cache.cols * cache.rows;
  /* taushi resolves the hover root one frame after the mouse enters */
  frame_at(100, 55);
  update();
  frame_at(100, 55);
  dirty = update();
  assert(dirty > 0 && dirty < total);
  assert(cache.dirty_bounds.x < 260 && cache.dirty_bounds.y < 80);
  frame_at(100, 55);
  assert(update() == 0);

  frame_at(0, 0);
  dirty = update();
  assert(dirty > 0 && dirty < total);
  frame_at(0, 0);
  assert(update() == 0);
  printf("ok: hover repaints %d/%d tiles\n", dirty, total);
}


static void test_invalidate_api(void) {
  int dirty;
  ta_cache_invalidate_rect(&cache, ta_rect(100, 55, 10, 8));
  dirty = update();
  assert(dirty == 1);
  assert(cache.dirty_bounds.x == 96 && cache.dirty_bounds.y == 32);

  ta_cache_invalidate(&cache);
  dirty = update();
  assert(dirty == cache.cols * cache.rows);

  frame_at(0, 0);
  assert(update() == 0);
  printf("ok: explicit invalidation\n");
}


static void test_background_is_a_command(void) {
  int dirty, total;
  ta_GpuCommand *cmd = NULL;
  frame_at(0, 0);
  total = cache.cols * cache.rows;
  update();
  assert(ta_next_command(ctx, &cmd));
  assert(cmd->type == TA_GPU_RECT);
  assert(cmd->x == 0 && cmd->y == 0 && cmd->w == WIDTH && cmd->h == HEIGHT);
  background = ta_color(200, 100, 50, 255);
  frame_at(0, 0);
  dirty = update();
  assert(dirty == total);
  frame_at(0, 0);
  assert(update() == 0);
  background = ta_color(40, 44, 52, 255);
  printf("ok: background is part of the display list\n");
}


static void test_text_fallback_bounds(void) {
  ta_GpuCommand *cmd = NULL;
  int found = 0;
  frame_at(0, 0);
  while (ta_next_command(ctx, &cmd)) {
    if (cmd->type == TA_GPU_RECT &&
        cmd->w == 11 * 8 && cmd->h == 16) {
      found++;
    }
  }
  assert(found >= 1);
  update();
  printf("ok: fallback text keeps layout bounds\n");
}


static void test_clip_commands_do_not_invalidate(void) {
  int dirty;
  /* A rect entirely inside the clip. Changing the clip size must not dirty
  ** tiles as long as the visible pixels are unchanged. */
  ta_begin(ctx);
  ta_set_clip(ctx, ta_rect(0, 0, 200, 200));
  ta_draw_rect(ctx, ta_rect(10, 10, 50, 50), ta_color(255, 0, 0, 255));
  ta_end(ctx);
  update();

  ta_begin(ctx);
  ta_set_clip(ctx, ta_rect(0, 0, 300, 300));
  ta_draw_rect(ctx, ta_rect(10, 10, 50, 50), ta_color(255, 0, 0, 255));
  ta_end(ctx);
  dirty = update();
  assert(dirty == 0);

  ta_begin(ctx);
  ta_set_clip(ctx, ta_rect(0, 0, 30, 300));
  ta_draw_rect(ctx, ta_rect(10, 10, 50, 50), ta_color(255, 0, 0, 255));
  ta_end(ctx);
  dirty = update();
  assert(dirty == 4);               /* the 50x50 area spans a 2x2 tile block */
  assert(dirty_area() == 4 * 32 * 32);
  printf("ok: clip changes only invalidate when pixels change\n");
}


static void test_label_change(void) {
  int dirty;
  frame_at(0, 0);
  update();
  button_label = "B";
  frame_at(0, 0);
  dirty = update();
  assert(dirty > 0 && dirty < cache.cols * cache.rows);
  button_label = "Button";
  frame_at(0, 0);
  assert(update() > 0);
  printf("ok: text changes invalidate their tiles\n");
}


static void test_popup_order(void) {
  ta_GpuCommand *cmd = NULL;
  int found = 0;
  popup_open = 1;
  ta_input_mousemove(ctx, 200, 120);
  ta_begin(ctx);
  ta_draw_rect(ctx, ta_rect(0, 0, WIDTH, HEIGHT), background);
  if (ta_begin_window(ctx, "Outer", ta_rect(10, 10, 200, 150))) {
    ta_layout_row(ctx, 1, (int[]) { -1 }, 0);
    ta_label(ctx, "before");
    ta_open_popup(ctx, "Test Popup");
    if (ta_begin_popup(ctx, "Test Popup")) {
      ta_GpuCommand *popup_cmd = ta_push_command(ctx, 100);
      popup_cmd->x = 200; popup_cmd->y = 120;
      popup_cmd->w = 10; popup_cmd->h = 10;
      popup_cmd->data0 = 0xabcdef01;
      ta_end_popup(ctx);
    }
    ta_label(ctx, "after");
    ta_end_window(ctx);
  }
  ta_end(ctx);
  while (ta_next_command(ctx, &cmd)) {
    if (cmd->type == 100 && cmd->data0 == 0xabcdef01) { found++; }
  }
  assert(found == 1);
  assert(update() >= 0);
  popup_open = 0;
  printf("ok: nested root commands reach the linear display list\n");
}


static void test_original_geometry_in_hash(void) {
  int dirty;
  ta_Cache local;
  static ta_CacheTile local_tiles[256];
  assert(ta_cache_init(&local, WIDTH, HEIGHT, 32, local_tiles, 256));

  /* Same visible rect under the same clip, but different original geometry.
  ** The hash must include the original bounds because UV/radius/center derive
  ** from them. */
  ta_begin(ctx);
  ta_set_clip(ctx, ta_rect(10, 10, 30, 30));
  {
    ta_GpuCommand *cmd = ta_push_command(ctx, 100);
    cmd->x = 10; cmd->y = 10; cmd->w = 30; cmd->h = 30;
  }
  ta_end(ctx);
  ta_get_frame(ctx, &frame);
  assert(ta_cache_update(&local, &frame) > 0);

  ta_begin(ctx);
  ta_set_clip(ctx, ta_rect(10, 10, 30, 30));
  {
    ta_GpuCommand *cmd = ta_push_command(ctx, 100);
    cmd->x = -10; cmd->y = 10; cmd->w = 60; cmd->h = 30;
  }
  ta_end(ctx);
  ta_get_frame(ctx, &frame);
  dirty = ta_cache_update(&local, &frame);
  assert(dirty > 0);
  printf("ok: original geometry participates in the cache hash\n");
}


static void test_whole_frame_skip(void) {
  static ta_CacheTile local_tiles[256];
  ta_Cache local;
  assert(ta_cache_init(&local, WIDTH, HEIGHT, 32, local_tiles, 256));

  frame_at(0, 0);
  ta_get_frame(ctx, &frame);
  frame.flags = TA_FRAME_ALLOW_SKIP;
  assert(ta_cache_update(&local, &frame) > 0);
  assert(!local.skipped);

  frame_at(0, 0);
  ta_get_frame(ctx, &frame);
  frame.flags = TA_FRAME_ALLOW_SKIP;
  assert(ta_cache_update(&local, &frame) == 0);
  assert(local.skipped);

  /* A static stream ignores the clock: the digest does not include time. */
  frame_at(0, 0);
  ta_get_frame(ctx, &frame);
  frame.flags = TA_FRAME_ALLOW_SKIP;
  frame.time = 12.5;
  assert(ta_cache_update(&local, &frame) == 0);
  assert(local.skipped);

  /* A dynamic command opts the clock back into the digest. */
  ta_begin(ctx);
  {
    ta_GpuCommand *command = ta_push_command(ctx, TA_GPU_RECT);
    command->flags = TA_GPU_FLAG_DYNAMIC;
    command->x = 10; command->y = 10; command->w = 20; command->h = 20;
    command->color = ta_color(200, 40, 40, 255);
  }
  ta_end(ctx);
  ta_get_frame(ctx, &frame);
  frame.flags = TA_FRAME_ALLOW_SKIP;
  frame.time = 1.0;
  assert(ta_cache_update(&local, &frame) > 0);
  ta_get_frame(ctx, &frame);
  frame.flags = TA_FRAME_ALLOW_SKIP;
  frame.time = 1.0;
  assert(ta_cache_update(&local, &frame) == 0);
  ta_get_frame(ctx, &frame);
  frame.flags = TA_FRAME_ALLOW_SKIP;
  frame.time = 1.1;
  assert(ta_cache_update(&local, &frame) > 0);

  /* Explicit invalidation defeats the digest for exactly one update. */
  ta_cache_invalidate(&local);
  ta_get_frame(ctx, &frame);
  frame.flags = TA_FRAME_ALLOW_SKIP;
  frame.time = 1.1;
  assert(ta_cache_update(&local, &frame) > 0);
  assert(!local.skipped);
  ta_get_frame(ctx, &frame);
  frame.flags = TA_FRAME_ALLOW_SKIP;
  frame.time = 1.1;
  assert(ta_cache_update(&local, &frame) == 0);
  assert(local.skipped);
  printf("ok: identical frames skip the whole painter\n");
}


static void test_dirty_rect_merging(void) {
  static ta_CacheTile tiles[64];
  ta_Cache c;
  int cursor, i, rects = 0, area = 0;
  unsigned char covered[64];
  ta_Rect r;
  assert(ta_cache_init(&c, 64, 64, 16, tiles, 64));
  memset(covered, 0, sizeof(covered));
  tiles[0].dirty = 1;
  tiles[1].dirty = 1;
  tiles[4].dirty = 1;
  cursor = 0;
  while (ta_cache_next_dirty(&c, &cursor, &r)) {
    int x1 = r.x / 16, y1 = r.y / 16;
    int x2 = (r.x + r.w - 1) / 16, y2 = (r.y + r.h - 1) / 16;
    int x, y;
    rects++;
    area += r.w * r.h;
    for (y = y1; y <= y2; y++) {
      for (x = x1; x <= x2; x++) {
        assert(c.tiles[y * c.cols + x].dirty);
        assert(!covered[y * c.cols + x]);
        covered[y * c.cols + x] = 1;
      }
    }
  }
  assert(rects == 2);
  assert(area == 3 * 16 * 16);
  for (i = 0; i < 64; i++) {
    assert(covered[i] == (unsigned char) c.tiles[i].dirty);
  }
  printf("ok: dirty tiles merge into non-overlapping rectangles\n");
}


static void test_resize(void) {
  int dirty;
  ta_cache_invalidate(&cache);
  update();
  assert(ta_cache_resize(&cache, 400, 300));
  assert(cache.cols == 13 && cache.rows == 10);
  frame_at(0, 0);
  dirty = update();
  assert(dirty == 130);
  assert(!ta_cache_resize(&cache, 4000, 3000));
  printf("ok: resize invalidates and checks capacity\n");
}


static void test_no_containers(void) {
  int dirty;
  ta_begin(ctx);
  ta_draw_rect(ctx, ta_rect(0, 0, 100, 100), ta_color(1, 2, 3, 255));
  ta_end(ctx);
  assert(count_commands() == 1);
  assert(ta_cache_resize(&cache, WIDTH, HEIGHT));
  dirty = update();
  assert(dirty > 0);
  ta_begin(ctx);
  ta_draw_rect(ctx, ta_rect(0, 0, 100, 100), ta_color(1, 2, 3, 255));
  ta_end(ctx);
  assert(update() == 0);
  printf("ok: commands work without containers\n");
}


static void test_custom_commands(void) {
  assert(ta_cache_resize(&cache, WIDTH, HEIGHT));
  ta_begin(ctx);
  {
    ta_GpuCommand *cmd = ta_push_command(ctx, 100);
    cmd->x = 40; cmd->y = 40; cmd->w = 20; cmd->h = 20;
    cmd->data0 = 1;
  }
  ta_end(ctx);
  update();
  ta_begin(ctx);
  {
    ta_GpuCommand *cmd = ta_push_command(ctx, 100);
    cmd->x = 40; cmd->y = 40; cmd->w = 20; cmd->h = 20;
    cmd->data0 = 1;
  }
  ta_end(ctx);
  assert(update() == 0);
  ta_begin(ctx);
  {
    ta_GpuCommand *cmd = ta_push_command(ctx, 100);
    cmd->x = 40; cmd->y = 40; cmd->w = 20; cmd->h = 20;
    cmd->data0 = 2;
  }
  ta_end(ctx);
  assert(update() > 0);
  printf("ok: custom command payloads are hashed\n");
}


int main(void) {
  assert(ta_arena_init(&context_arena, context_memory,
    sizeof(context_memory)));
  ctx = ta_context_create(&context_arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;

  test_init_and_idle();
  test_hover_invalidates_locally();
  test_invalidate_api();
  test_background_is_a_command();
  test_text_fallback_bounds();
  test_clip_commands_do_not_invalidate();
  test_label_change();
  test_popup_order();
  test_original_geometry_in_hash();
  test_whole_frame_skip();
  test_dirty_rect_merging();
  test_resize();
  test_no_containers();
  test_custom_commands();

  printf("all cache tests passed\n");
  return 0;
}
