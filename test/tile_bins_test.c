#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "taushi.h"
#include "taushi_cache.h"

#define WIDTH 320
#define HEIGHT 240
#define TILE_SIZE 32
#define MAX_TILES 128
#define BINS_MEMORY (1024 * 1024)

static _Alignas(16) unsigned char bins_memory[BINS_MEMORY];
static ta_CacheTile binned_tiles[MAX_TILES];
static ta_CacheTile full_tiles[MAX_TILES];
static ta_Cache binned;
static ta_Cache full;
static ta_GpuCommand commands[32];
static ta_Frame frame;

static void reset_frame(void) {
  memset(commands, 0, sizeof(commands));
  memset(&frame, 0, sizeof(frame));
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

static uint32_t update_both(void) {
  ta_CacheStats stats;
  int binned_dirty = ta_cache_update_binned(&binned, &frame, &stats);
  int full_dirty = ta_cache_update(&full, &frame);
  int index;
  assert(binned_dirty == full_dirty);
  assert(stats.dirty_tiles == (uint32_t) binned_dirty);
  for (index = 0; index < binned.cols * binned.rows; index++) {
    assert(binned.tiles[index].dirty == full.tiles[index].dirty);
    if (!binned.tiles[index].dirty) {
      assert(binned.tiles[index].reason == TA_CACHE_DIRTY_NONE);
    }
  }
  return (uint32_t) binned_dirty;
}

static void test_bins_and_order(void) {
  ta_CacheStats stats;
  ta_CacheTileCommands tile_commands;
  ta_GpuCommand *last;
  int tile_count = binned.cols * binned.rows;
  int tile_index = (40 / TILE_SIZE) * binned.cols + (40 / TILE_SIZE);

  reset_frame();
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(20, 20, 20, 255));
  add_rect(40, 40, 10, 10, ta_color(200, 0, 0, 255));
  frame.flags = TA_FRAME_ALLOW_SKIP;

  assert(update_both() == (uint32_t) tile_count);
  assert(ta_cache_get_tile_commands(&binned, tile_index, &tile_commands));
  assert(tile_commands.count == 2);
  assert(!tile_commands.overflow);
  assert(tile_commands.command_indices[0] == 0);
  assert(tile_commands.command_indices[1] == 1);
  assert(tile_commands.clips[0].w >= WIDTH);

  assert(ta_cache_get_tile_commands(&binned, 0, &tile_commands));
  assert(tile_commands.count == 1);
  assert(tile_commands.command_indices[0] == 0);

  frame.flags = TA_FRAME_ALLOW_SKIP;
  assert(ta_cache_update_binned(&binned, &frame, &stats) == 0);
  assert(stats.hash_skipped == 1);
  assert(stats.commands_total == 2);
  assert(stats.coarse_cells > 0);

  frame.flags = TA_FRAME_FORCE_PAINT;
  assert(update_both() == (uint32_t) tile_count);
  frame.flags = TA_FRAME_ALLOW_SKIP;

  /* A command whose clip changes but whose visible pixels do not must not
  ** dirty the tile. */
  reset_frame();
  {
    ta_GpuCommand *clip = add_command(TA_GPU_CLIP_SET);
    clip->x = 0; clip->y = 0; clip->w = 300; clip->h = 300;
  }
  add_rect(10, 10, 50, 50, ta_color(255, 0, 0, 255));
  last = add_command(TA_GPU_CLIP_SET);
  last->x = 0; last->y = 0; last->w = WIDTH; last->h = HEIGHT;
  frame.flags = TA_FRAME_FORCE_PAINT;
  ta_cache_update_binned(&binned, &frame, &stats);
  ta_cache_update(&full, &frame);

  reset_frame();
  {
    ta_GpuCommand *clip = add_command(TA_GPU_CLIP_SET);
    clip->x = 0; clip->y = 0; clip->w = 200; clip->h = 200;
  }
  add_rect(10, 10, 50, 50, ta_color(255, 0, 0, 255));
  last = add_command(TA_GPU_CLIP_SET);
  last->x = 0; last->y = 0; last->w = WIDTH; last->h = HEIGHT;
  frame.flags = TA_FRAME_ALLOW_SKIP;
  assert(update_both() == 0);
  printf("ok: coarse binning preserves command order and clip damage\n");
}

static void test_overflow_fallback(void) {
  ta_CacheStats stats;
  ta_CacheTileCommands tile_commands;
  int tile_index = (40 / TILE_SIZE) * binned.cols + (40 / TILE_SIZE);
  static _Alignas(16) unsigned char small_memory[BINS_MEMORY];
  ta_Cache small_cache;
  ta_CacheTile small_tiles[MAX_TILES];

  assert(ta_cache_init(&small_cache, WIDTH, HEIGHT, TILE_SIZE, small_tiles,
    MAX_TILES));
  assert(ta_cache_enable_bins(&small_cache, small_memory, sizeof(small_memory),
    64, 2, 2));

  reset_frame();
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(20, 20, 20, 255));
  add_rect(34, 34, 20, 20, ta_color(1, 2, 3, 255));
  add_rect(36, 36, 20, 20, ta_color(4, 5, 6, 255));
  add_rect(38, 38, 20, 20, ta_color(7, 8, 9, 255));
  frame.flags = TA_FRAME_FORCE_PAINT;
  assert(ta_cache_update_binned(&small_cache, &frame, &stats) > 0);
  assert(stats.tile_list_overflows > 0);
  assert(ta_cache_get_tile_commands(&small_cache, tile_index,
    &tile_commands));
  assert(tile_commands.count == 2);
  assert(tile_commands.overflow);

  /* The fallback still hashes every command, so an overlapping change still
  ** dirties the tile. */
  commands[3].color = ta_color(90, 90, 90, 255);
  assert(ta_cache_update_binned(&small_cache, &frame, &stats) > 0);
  printf("ok: tile-list overflow keeps the tile correct\n");
}

static void test_skip_with_plain_frames(void) {
  ta_CacheStats stats;
  reset_frame();
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(20, 20, 20, 255));
  add_rect(10, 10, 20, 20, ta_color(200, 20, 20, 255));
  frame.flags = TA_FRAME_ALLOW_SKIP;
  assert(ta_cache_update_binned(&binned, &frame, &stats) > 0);
  assert(ta_cache_update(&full, &frame) > 0);

  /* A frame without ALLOW_SKIP must invalidate the stored digest. */
  reset_frame();
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(40, 40, 40, 255));
  add_rect(10, 10, 20, 20, ta_color(20, 200, 20, 255));
  frame.flags = 0;
  assert(ta_cache_update_binned(&binned, &frame, &stats) > 0);
  assert(ta_cache_update(&full, &frame) > 0);

  reset_frame();
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(20, 20, 20, 255));
  add_rect(10, 10, 20, 20, ta_color(200, 20, 20, 255));
  frame.flags = TA_FRAME_ALLOW_SKIP;
  assert(ta_cache_update_binned(&binned, &frame, &stats) > 0);
  assert(!binned.skipped);
  assert(ta_cache_update(&full, &frame) > 0);
  printf("ok: a plain frame clears the whole-frame digest\n");
}

static void test_nocache_never_skips(void) {
  ta_CacheStats stats;
  reset_frame();
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(20, 20, 20, 255));
  add_rect(10, 10, 20, 20, ta_color(200, 20, 20, 255));
  commands[1].flags = TA_GPU_FLAG_NOCACHE;
  frame.flags = TA_FRAME_ALLOW_SKIP;
  assert(ta_cache_update_binned(&binned, &frame, &stats) > 0);
  assert(ta_cache_update(&full, &frame) > 0);
  assert(stats.hash_skipped == 0);
  assert(ta_cache_update_binned(&binned, &frame, &stats) > 0);
  assert(ta_cache_update(&full, &frame) > 0);
  assert(stats.hash_skipped == 0);
  assert(!binned.skipped);
  printf("ok: NOCACHE commands are never whole-frame skipped\n");
}

static void test_texture_revision(void) {
  static ta_TextureRevision revisions[2];
  reset_frame();
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(20, 20, 20, 255));
  {
    ta_GpuCommand *texture = add_command(TA_GPU_TEXTURE);
    texture->x = 10; texture->y = 10; texture->w = 40; texture->h = 40;
    texture->texture = 1;
    texture->p0 = 0; texture->p1 = 0; texture->p2 = 1; texture->p3 = 1;
  }
  memset(revisions, 0, sizeof(revisions));
  revisions[0].id = 1;
  revisions[0].revision = 1;
  frame.textures = revisions;
  frame.texture_count = 1;
  frame.flags = TA_FRAME_ALLOW_SKIP;
  assert(update_both() > 0);
  revisions[0].revision = 2;
  assert(update_both() > 0);
  assert(ta_cache_update_binned(&binned, &frame, &(ta_CacheStats) { 0 }) == 0);
  printf("ok: texture revisions invalidate sampled tiles\n");
}

static void test_skip_and_dynamic(void) {
  ta_CacheStats stats;
  reset_frame();
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(20, 20, 20, 255));
  add_rect(10, 10, 20, 20, ta_color(200, 20, 20, 255));
  frame.flags = TA_FRAME_ALLOW_SKIP;
  frame.time = 1.0;
  assert(ta_cache_update_binned(&binned, &frame, &stats) > 0);
  assert(stats.hash_skipped == 0);

  frame.time = 2.0;
  assert(ta_cache_update_binned(&binned, &frame, &stats) == 0);
  assert(stats.hash_skipped == 1);

  commands[1].flags = TA_GPU_FLAG_DYNAMIC;
  assert(ta_cache_update_binned(&binned, &frame, &stats) > 0);
  assert(stats.hash_skipped == 0);
  frame.time = 3.0;
  assert(ta_cache_update_binned(&binned, &frame, &stats) > 0);
  assert(stats.hash_skipped == 0);
  commands[1].flags = TA_GPU_FLAG_NONE;
  assert(ta_cache_update_binned(&binned, &frame, &stats) > 0);
  assert(ta_cache_update_binned(&binned, &frame, &stats) == 0);
  printf("ok: whole-frame skip and dynamic commands work with bins\n");
}

static void test_full_scan_fallback(void) {
  static _Alignas(16) unsigned char tiny_memory[BINS_MEMORY];
  ta_Cache tiny_cache;
  ta_CacheTile tiny_tiles[MAX_TILES];
  ta_CacheTileCommands tile_commands;
  ta_CacheStats stats;
  assert(ta_cache_init(&tiny_cache, WIDTH, HEIGHT, TILE_SIZE, tiny_tiles,
    MAX_TILES));
  assert(ta_cache_enable_bins(&tiny_cache, tiny_memory, sizeof(tiny_memory),
    1, 1, 2));
  reset_frame();
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(20, 20, 20, 255));
  add_rect(30, 30, 20, 20, ta_color(200, 0, 0, 255));
  add_rect(60, 60, 20, 20, ta_color(0, 0, 200, 255));
  frame.flags = TA_FRAME_FORCE_PAINT;
  assert(ta_cache_update_binned(&tiny_cache, &frame, &stats) > 0);
  assert(ta_cache_get_tile_commands(&tiny_cache, 0, &tile_commands));
  assert(tile_commands.overflow);
  assert(stats.tile_list_overflows ==
    (uint32_t) (tiny_cache.cols * tiny_cache.rows));
  commands[1].color = ta_color(0, 200, 0, 255);
  assert(ta_cache_update_binned(&tiny_cache, &frame, &stats) > 0);
  frame.failed = 1;
  assert(ta_cache_update_binned(&tiny_cache, &frame, &stats) == 0);
  assert(!tiny_cache.skipped);
  frame.failed = 0;

  /* The same fallback must paint an allow-skip frame whose content changed. */
  frame.flags = TA_FRAME_ALLOW_SKIP;
  commands[2].color = ta_color(30, 30, 30, 255);
  assert(ta_cache_update_binned(&tiny_cache, &frame, &stats) > 0);
  assert(stats.hash_skipped == 0);
  printf("ok: a frame over the command budget falls back to a full scan\n");
}

static void test_large_invalidate_rect(void) {
  ta_CacheStats stats;
  reset_frame();
  add_rect(0, 0, WIDTH, HEIGHT, ta_color(20, 20, 20, 255));
  frame.flags = TA_FRAME_ALLOW_SKIP;
  assert(ta_cache_update_binned(&binned, &frame, &stats) > 0);
  assert(ta_cache_update_binned(&binned, &frame, &stats) == 0);
  ta_cache_invalidate_rect(&binned,
    ta_rect(100, 0, INT_MAX - 50, 100));
  assert(ta_cache_update_binned(&binned, &frame, &stats) > 0);
  assert(binned.dirty_bounds.x == 96);
  assert(binned.dirty_bounds.w == WIDTH - 96);
  assert(binned.dirty_bounds.h == 128);
  printf("ok: a huge invalidation rectangle is clamped without overflow\n");
}

static void test_dirty_work_list(void) {
  int index;
  int dirty = ta_cache_dirty_tile_count(&binned);
  assert(dirty == binned.dirty_count);
  for (index = 0; index < dirty; index++) {
    int tile_index = ta_cache_dirty_tile_at(&binned, index);
    assert(tile_index >= 0 && tile_index < binned.cols * binned.rows);
    assert(binned.tiles[tile_index].dirty);
    if (index > 0) {
      assert(tile_index > ta_cache_dirty_tile_at(&binned, index - 1));
    }
  }
  assert(ta_cache_dirty_tile_at(&binned, dirty) == -1);
  printf("ok: dirty tiles are exposed as an ordered work list\n");
}

int main(void) {
  assert(ta_cache_init(&binned, WIDTH, HEIGHT, TILE_SIZE, binned_tiles,
    MAX_TILES));
  assert(ta_cache_init(&full, WIDTH, HEIGHT, TILE_SIZE, full_tiles,
    MAX_TILES));
  assert(ta_cache_bins_memory_required(WIDTH, HEIGHT, TILE_SIZE, 1024, 8, 2) <=
    BINS_MEMORY);
  assert(ta_cache_enable_bins(&binned, bins_memory, sizeof(bins_memory),
    1024, 8, 2));

  test_bins_and_order();
  test_overflow_fallback();
  test_full_scan_fallback();
  test_skip_with_plain_frames();
  test_nocache_never_skips();
  test_texture_revision();
  test_skip_and_dynamic();
  test_large_invalidate_rect();
  test_dirty_work_list();
  printf("all tile-bin tests passed\n");
  return 0;
}
