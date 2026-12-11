#import <Cocoa/Cocoa.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "taushi.h"
#include "taushi_memory.h"
#include "taushi_cpu.h"
#include "coretext_text.h"

static CoreTextText *text;

static int text_width(ta_Font font, const char *str, int len) {
  (void) font;
  return coretext_text_width(text, str, len);
}

static int text_height(ta_Font font) {
  (void) font;
  return coretext_text_height(text);
}

int main(void) {
  @autoreleasepool {
    static unsigned char context_memory[2 * 1024 * 1024];
    static unsigned pixels[320 * 96];
    static ta_CacheTile tiles[64];
    ta_MemoryArena arena;
    ta_CpuBackend cpu;
    ta_Backend *backend;
    ta_Context *ctx;
    ta_Frame frame;
    ta_PaintStats stats;
    char long_text[101];
    int w1, w2, w3, lit, i;

    assert(ta_arena_init(&arena, context_memory, sizeof(context_memory)));
    ctx = ta_context_create(&arena, NULL);
    assert(ctx);
    assert(ta_cpu_backend_init(&cpu, pixels, 320, 96, 32, tiles, 64));
    backend = ta_cpu_backend(&cpu);

    text = coretext_text_create(backend, 1.0f, 13.0f);
    assert(text);
    ctx->text = coretext_text_service(text);
    ctx->text_width = text_width;
    ctx->text_height = text_height;
    assert(coretext_text_height(text) >= 10);

    w1 = coretext_text_width(text, "i", -1);
    w2 = coretext_text_width(text, "hello", -1);
    w3 = coretext_text_width(text, "hello world", -1);
    assert(w1 > 0 && w2 > w1 && w3 > w2);

    ta_begin(ctx);
    ta_draw_rect(ctx, ta_rect(0, 0, 320, 96), ta_color(0, 0, 0, 255));
    ta_draw_text(ctx, NULL, "hello world", 11, ta_vec2(4, 4),
      ta_color(255, 255, 255, 255));
    ta_end(ctx);
    ta_get_frame(ctx, &frame);
    /* the space has an advance but no glyph bitmap */
    assert(frame.glyph_count == 10);
    assert(backend->vt->submit(backend, &frame, &stats) >= 0);
    assert(stats.tiles_painted > 0);
    lit = 0;
    for (i = 0; i < 320 * 96; i++) {
      if ((pixels[i] & 0x00ffffffu) != 0) { lit++; }
    }
    assert(lit > 50);

    /* More than the service's 64-glyph stack chunk exercises the flush path. */
    memset(long_text, 'A', 100);
    long_text[100] = 0;
    ta_begin(ctx);
    ta_draw_rect(ctx, ta_rect(0, 0, 320, 96), ta_color(0, 0, 0, 255));
    ta_draw_text(ctx, NULL, long_text, 100, ta_vec2(2, 2),
      ta_color(255, 255, 255, 255));
    ta_end(ctx);
    ta_get_frame(ctx, &frame);
    assert(frame.glyph_count == 100);
    assert(backend->vt->submit(backend, &frame, &stats) >= 0);

    printf("coretext text ok: widths=%d/%d/%d height=%d glyphs=%u lit=%d\n",
      w1, w2, w3, coretext_text_height(text), frame.glyph_count, lit);
    coretext_text_destroy(text);
  }
  return 0;
}
