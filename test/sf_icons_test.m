/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#import <Cocoa/Cocoa.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "taushi.h"
#include "taushi_gpu.h"
#include "taushi_cpu.h"
#include "sf_icons.h"

#define CANVAS_WIDTH  256
#define CANVAS_HEIGHT 64
#define TILE_SIZE     32
#define TILE_COUNT    64

static _Alignas(16) unsigned char arena_memory[8 * 1024 * 1024];
static unsigned pixels[CANVAS_WIDTH * CANVAS_HEIGHT];
static ta_CacheTile tiles[TILE_COUNT];

static int test_text_width(ta_Font font, const char *str, int len) {
  (void) font;
  if (len < 0) { len = (int) strlen(str); }
  return len * 8;
}

static int test_text_height(ta_Font font) {
  (void) font;
  return 16;
}

static unsigned background_pixel(void) {
  /* ARGB, as stored by the CPU reference backend. */
  return (255u << 24) | (24u << 16) | (28u << 8) | 38u;
}

static int count_non_background(int x, int y, int w, int h) {
  int count = 0;
  int py, px;
  unsigned bg = background_pixel();
  for (py = y; py < y + h; py++) {
    for (px = x; px < x + w; px++) {
      if (px < 0 || px >= CANVAS_WIDTH || py < 0 || py >= CANVAS_HEIGHT) {
        continue;
      }
      if (pixels[py * CANVAS_WIDTH + px] != bg) { count++; }
    }
  }
  return count;
}

static int count_all_non_background(void) {
  return count_non_background(0, 0, CANVAS_WIDTH, CANVAS_HEIGHT);
}

int main(void) {
  @autoreleasepool {
    ta_MemoryArena arena;
    ta_Context *ctx;
    ta_CpuBackend cpu;
    ta_Backend *backend;
    ta_Frame frame;
    ta_PaintStats stats;
    SfIcons *icons;
    uint64_t baseline;
    uint64_t baseline_frees;
    int painted;

    assert(ta_arena_init(&arena, arena_memory, sizeof(arena_memory)));
    ctx = ta_context_create(&arena, NULL);
    assert(ctx);
    ctx->text_width = test_text_width;
    ctx->text_height = test_text_height;

    assert(ta_cpu_backend_init(&cpu, pixels, CANVAS_WIDTH, CANVAS_HEIGHT,
      TILE_SIZE, tiles, TILE_COUNT));
    backend = ta_cpu_backend(&cpu);
    assert(backend && backend->vt);

    ta_memory_counters_reset(NULL);
    baseline = ta_memory_total_allocs();
    baseline_frees = ta_memory_frame_frees();
    assert(sf_icons_create(NULL, 2.0f) == NULL);
    assert(ta_memory_total_allocs() == baseline);
    sf_icons_destroy(NULL);

    icons = sf_icons_create(backend, 2.0f);
    assert(icons);
    assert(ta_memory_total_allocs() > baseline);

    /* Invalid draws must not emit commands, use glyph storage or register a
    ** texture. A NULL context/icons, NONE/out-of-range ids and empty rects
    ** are all no-ops. */
    ta_begin(ctx);
    ta_draw_rect(ctx, ta_rect(0, 0, CANVAS_WIDTH, CANVAS_HEIGHT),
      ta_color(24, 28, 38, 255));
    sf_icon_draw(NULL, icons, SF_ICON_PLAY, ta_rect(8, 8, 32, 32),
      ta_color(255, 255, 255, 255));
    sf_icon_draw(ctx, NULL, SF_ICON_PLAY, ta_rect(8, 8, 32, 32),
      ta_color(255, 255, 255, 255));
    sf_icon_draw(ctx, icons, SF_ICON_NONE, ta_rect(8, 8, 32, 32),
      ta_color(255, 255, 255, 255));
    sf_icon_draw(ctx, icons, SF_ICON_COUNT, ta_rect(8, 8, 32, 32),
      ta_color(255, 255, 255, 255));
    sf_icon_draw(ctx, icons, -3, ta_rect(8, 8, 32, 32),
      ta_color(255, 255, 255, 255));
    sf_icon_draw(ctx, icons, SF_ICON_PLAY, ta_rect(8, 8, 0, 32),
      ta_color(255, 255, 255, 255));
    sf_icon_draw(ctx, icons, SF_ICON_PLAY, ta_rect(8, 8, 32, -5),
      ta_color(255, 255, 255, 255));
    ta_end(ctx);
    assert(!ta_failed(ctx));
    ta_get_frame(ctx, &frame);
    assert(frame.command_count == 1);
    assert(frame.glyph_count == 0);
    assert(frame.texture_count == 0);

    /* Draw a handful of icons, including a non-square target, then paint. */
    ta_begin(ctx);
    ta_draw_rect(ctx, ta_rect(0, 0, CANVAS_WIDTH, CANVAS_HEIGHT),
      ta_color(24, 28, 38, 255));
    sf_icon_draw(ctx, icons, SF_ICON_IMAGE, ta_rect(8, 8, 40, 40),
      ta_color(255, 255, 255, 255));
    sf_icon_draw(ctx, icons, SF_ICON_TEXT, ta_rect(56, 8, 48, 24),
      ta_color(255, 255, 255, 255));
    sf_icon_draw(ctx, icons, SF_ICON_SHAPE, ta_rect(112, 0, 64, 64),
      ta_color(255, 255, 255, 255));
    sf_icon_draw(ctx, icons, SF_ICON_FOLDER, ta_rect(184, 16, 32, 32),
      ta_color(255, 255, 255, 255));
    sf_icon_draw(ctx, icons, SF_ICON_MUSIC, ta_rect(224, 8, 24, 48),
      ta_color(255, 255, 255, 255));
    ta_end(ctx);
    assert(!ta_failed(ctx));
    ta_get_frame(ctx, &frame);
    assert(frame.command_count == 6);
    assert(frame.glyph_count == 5);
    assert(frame.texture_count == 1);
    assert(frame.textures[0].id != 0);
    assert(frame.textures[0].revision == 1u);

    /* Aspect ratio is preserved and the symbol is centered. */
    assert(frame.glyphs[0].w == 40.0f && frame.glyphs[0].h == 40.0f);
    assert(frame.glyphs[1].w == 24.0f && frame.glyphs[1].h == 24.0f);
    assert(frame.glyphs[1].x == 68.0f && frame.glyphs[1].y == 8.0f);
    assert(frame.glyphs[4].w == 24.0f && frame.glyphs[4].h == 24.0f);
    assert(frame.glyphs[4].x == 224.0f && frame.glyphs[4].y == 20.0f);
    assert(frame.glyphs[1].u0 >= 0.0f && frame.glyphs[1].u1 <= 1.0f);
    assert(frame.glyphs[1].v0 >= 0.0f && frame.glyphs[1].v1 <= 1.0f);
    assert(frame.glyphs[1].u1 > frame.glyphs[1].u0);
    assert(frame.glyphs[1].v1 > frame.glyphs[1].v0);

    frame.flags = TA_FRAME_FORCE_PAINT;
    painted = backend->vt->submit(backend, &frame, &stats);
    assert(painted == 1);
    assert(stats.painted == 1);
    /* Binned encoding replays the background in every tile and each icon in
    ** every tile its bounds touch: 16 background draws plus 19 icon entries. */
    assert(stats.draw_calls == 35);
    assert(stats.draw_commands == 6);

    assert(count_non_background(8, 8, 40, 40) > 0);
    assert(count_non_background(56, 8, 48, 24) > 0);
    assert(count_non_background(112, 0, 64, 64) > 0);
    assert(count_non_background(184, 16, 32, 32) > 0);
    assert(count_non_background(224, 8, 24, 48) > 0);
    assert(count_all_non_background() > 100);

    sf_icons_destroy(icons);
    assert(ta_memory_total_allocs() - baseline ==
      ta_memory_frame_frees() - baseline_frees);

    /* A scale too large to fit even one cell must fail cleanly, not abort or
    ** leak host memory. */
    {
      uint64_t allocs_before = ta_memory_total_allocs();
      uint64_t frees_before = ta_memory_frame_frees();
      assert(sf_icons_create(backend, 100.0f) == NULL);
      assert(ta_memory_total_allocs() - allocs_before ==
        ta_memory_frame_frees() - frees_before);
    }

    printf("sf_icons ok: painted=%d draw_calls=%u changed_pixels=%d\n",
      painted, stats.draw_calls, count_all_non_background());
  }
  return 0;
}
