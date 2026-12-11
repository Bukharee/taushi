#import <Cocoa/Cocoa.h>
#include <stdio.h>
#include <string.h>

#include "taushi.h"
#include "taushi_cpu.h"
#include "taushi_glyph_cache.h"
#include "taushi_memory.h"
#include "taushi_text.h"
#include "taushi_text_coretext.h"
#include "taushi_text_ui.h"

static ta_TextUi *ui;

static int text_width(ta_Font font, const char *text, int length) {
  (void) font;
  return ta_text_ui_width(ui, text, length);
}

static int text_height(ta_Font font) {
  (void) font;
  return ta_text_ui_height(ui);
}

int main(void) {
  @autoreleasepool {
    static _Alignas(16) unsigned char text_memory[8 * 1024 * 1024];
    static _Alignas(16) unsigned char context_memory[2 * 1024 * 1024];
    static unsigned pixels[320 * 96];
    static ta_CacheTile tiles[64];
    ta_MemoryArena text_arena;
    ta_MemoryArena context_arena;
    ta_CpuBackend cpu;
    ta_Backend *backend;
    ta_TextBackend *text_backend;
    ta_TextEngineConfig engine_config;
    ta_GlyphCacheConfig glyph_config;
    ta_TextUiConfig ui_config;
    ta_TextEngine *engine;
    ta_GlyphCache *glyphs;
    ta_Context *ctx;
    ta_FontDesc font_desc;
    ta_FontFaceId face;
    ta_Frame frame;
    ta_PaintStats stats;
    FILE *file;
    int lit = 0;
    int i;

    if (!ta_arena_init(&text_arena, text_memory, sizeof(text_memory)) ||
        !ta_arena_init(&context_arena, context_memory,
          sizeof(context_memory)) ||
        !ta_cpu_backend_init(&cpu, pixels, 320, 96, 32, tiles, 64)) {
      fprintf(stderr, "initialization failed\n");
      return 1;
    }
    backend = ta_cpu_backend(&cpu);
    text_backend = ta_text_coretext_backend_create(&text_arena);
    if (!text_backend) {
      fprintf(stderr, "Core Text backend creation failed\n");
      return 1;
    }
    engine_config.layout_capacity = 64;
    engine_config.glyphs_per_layout = 256;
    engine_config.lines_per_layout = 16;
    engine_config.styles_per_layout = 4;
    engine_config.text_bytes_per_layout = 512;
    engine_config.face_capacity = 2;
    engine = ta_text_engine_create(&text_arena, text_backend,
      &engine_config);
    if (!engine) {
      fprintf(stderr, "text engine creation failed\n");
      return 1;
    }
    memset(&font_desc, 0, sizeof(font_desc));
    font_desc.flags = TA_FONT_FLAG_SYSTEM_UI;
    font_desc.weight = TA_FONT_WEIGHT_NORMAL;
    font_desc.width = TA_FONT_WIDTH_NORMAL;
    face = ta_text_face_create(engine, &font_desc);
    if (face == TA_FONT_FACE_NONE) {
      fprintf(stderr, "font face creation failed\n");
      return 1;
    }
    glyph_config.glyph_capacity = 512;
    glyph_config.page_capacity = 2;
    glyph_config.page_width = 512;
    glyph_config.page_height = 512;
    glyph_config.scratch_pixels = 256 * 256;
    glyphs = ta_glyph_cache_create(&text_arena, engine, &glyph_config);
    if (!glyphs) {
      fprintf(stderr, "glyph cache creation failed\n");
      return 1;
    }
    memset(&ui_config, 0, sizeof(ui_config));
    ui_config.backend = backend;
    ui_config.engine = engine;
    ui_config.glyphs = glyphs;
    ui_config.face = face;
    ui_config.size = 13.0f;
    ui_config.scale = 1.0f;
    ui_config.page_capacity = 2;
    ui = ta_text_ui_create(&text_arena, &ui_config);
    if (!ui || !ta_text_ui_prewarm_ascii(ui)) {
      fprintf(stderr, "text UI creation failed\n");
      return 1;
    }

    ctx = ta_context_create(&context_arena, NULL);
    if (!ctx) {
      fprintf(stderr, "context creation failed\n");
      return 1;
    }
    ctx->text_width = text_width;
    ctx->text_height = text_height;
    ctx->text = ta_text_ui_service(ui);

    ta_text_ui_begin_frame(ui);
    ta_begin(ctx);
    ta_draw_rect(ctx, ta_rect(0, 0, 320, 96), ta_color(18, 20, 24, 255));
    ta_draw_text(ctx, NULL, "Hello, taushi", -1, ta_vec2(12, 12),
      ta_color(240, 240, 240, 255));
    ta_end(ctx);
    ta_get_frame(ctx, &frame);
    if (backend->vt->submit(backend, &frame, &stats) < 0) {
      fprintf(stderr, "render failed\n");
      return 1;
    }
    for (i = 0; i < 320 * 96; i++) {
      if ((pixels[i] & 0x00ffffffu) != 0x00121418u) { lit++; }
    }
    file = fopen("taushi-text.ppm", "wb");
    if (!file) {
      fprintf(stderr, "could not write taushi-text.ppm\n");
      return 1;
    }
    fprintf(file, "P6\n320 96\n255\n");
    for (i = 0; i < 320 * 96; i++) {
      unsigned p = pixels[i];
      unsigned char rgb[3];
      rgb[0] = (unsigned char) ((p >> 16) & 0xffu);
      rgb[1] = (unsigned char) ((p >> 8) & 0xffu);
      rgb[2] = (unsigned char) (p & 0xffu);
      fwrite(rgb, 1, sizeof(rgb), file);
    }
    fclose(file);
    printf("wrote taushi-text.ppm (%d lit pixels)\n", lit);

    ta_text_ui_destroy(ui);
    ta_text_engine_destroy(engine);
    ta_text_coretext_backend_destroy(text_backend);
  }
  return 0;
}
