#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "taushi.h"
#include "taushi_gpu.h"
#include "taushi_cache.h"
#include "taushi_cpu.h"

#define WIDTH  500
#define HEIGHT 300
#define TILE_SIZE 32
#define MAX_TILES 512
#define ATLAS_SIZE 64

static _Alignas(16) unsigned char context_memory[4 * 1024 * 1024];
static ta_MemoryArena context_arena;
static ta_Context *ctx;
static ta_CpuBackend cached;
static ta_CpuBackend full;
static unsigned cached_pixels[WIDTH * HEIGHT];
static unsigned full_pixels[WIDTH * HEIGHT];
static ta_CacheTile cached_tiles[MAX_TILES];
static ta_CacheTile full_tiles[MAX_TILES];
static _Alignas(16) unsigned char atlas_data[ATLAS_SIZE * ATLAS_SIZE];
static ta_TextureId atlas_id;
static ta_Frame frame;

static char textbuf[64] = "";
static ta_Real slider = 0.5f;
static int checkbox = 1;
static const char *log_text =
  "line one\nline two\nline three\nline four\nline five\nline six\n"
  "line seven\nline eight\nline nine\nline ten\nline eleven\nline twelve";


/*============================================================================
** test text service
**============================================================================*/

static int text_width(ta_Font font, const char *str, int len) {
  (void) font;
  if (len < 0) { len = (int) strlen(str); }
  return len * 8;
}

static int text_height(ta_Font font) {
  (void) font;
  return 16;
}

static int draw_text(void *user, ta_Context *context, ta_Font font,
  const char *text, int len, ta_Vec2 pos, ta_Color color, ta_Rect bounds)
{
  ta_Glyph glyphs[64];
  int count = 0;
  int x = pos.x;
  int i;
  (void) user;
  (void) font;
  for (i = 0; i < len && text[i]; i++) {
    ta_Glyph *g;
    if (((unsigned char) text[i] & 0xc0) == 0x80) { continue; }
    g = &glyphs[count++];
    g->x = (float) x;
    g->y = (float) pos.y;
    g->w = 8.0f;
    g->h = 16.0f;
    g->u0 = 0.0f;
    g->v0 = 0.0f;
    g->u1 = 8.0f / ATLAS_SIZE;
    g->v1 = 16.0f / ATLAS_SIZE;
    x += 8;
    if (count == (int) (sizeof(glyphs) / sizeof(glyphs[0]))) {
      ta_push_glyphs(context, bounds, atlas_id, color, glyphs, count);
      count = 0;
    }
  }
  if (count) {
    ta_push_glyphs(context, bounds, atlas_id, color, glyphs, count);
  }
  ta_texture_used(context, atlas_id, 1);
  return 1;
}

static int draw_icon(void *user, ta_Context *context, int id,
  ta_Rect rect, ta_Color color)
{
  ta_Glyph g;
  (void) user;
  (void) id;
  g.x = (float) rect.x;
  g.y = (float) rect.y;
  g.w = (float) rect.w;
  g.h = (float) rect.h;
  g.u0 = 0.0f;
  g.v0 = 0.0f;
  g.u1 = 8.0f / ATLAS_SIZE;
  g.v1 = 16.0f / ATLAS_SIZE;
  ta_push_glyphs(context, rect, atlas_id, color, &g, 1);
  ta_texture_used(context, atlas_id, 1);
  return 1;
}

static ta_TextService text_service = {
  NULL, draw_text, draw_icon
};

static void init_atlas(void) {
  int x, y;
  for (y = 0; y < ATLAS_SIZE; y++) {
    for (x = 0; x < ATLAS_SIZE; x++) {
      atlas_data[y * ATLAS_SIZE + x] =
        (unsigned char) (((x * 7 + y * 3) & 15) ? 255 : 0);
    }
  }
}


/*============================================================================
** ui
**============================================================================*/

static void build_ui(void) {
  ta_begin(ctx);
  ta_draw_rect(ctx, ta_rect(0, 0, WIDTH, HEIGHT), ta_color(40, 44, 52, 255));

  if (ta_begin_window(ctx, "Main", ta_rect(20, 20, 220, 170))) {
    ta_layout_set_next(ctx, ta_rect(10, 10, 120, 20), 1);
    if (ta_button(ctx, "Button")) { }
    ta_layout_set_next(ctx, ta_rect(150, 10, 50, 20), 1);
    if (ta_button(ctx, "Popup")) {
      ta_open_popup(ctx, "Test Popup");
    }
    if (ta_begin_popup(ctx, "Test Popup")) {
      ta_layout_row(ctx, 1, (int[]) { 80 }, 0);
      if (ta_button(ctx, "Hello")) { }
      if (ta_button(ctx, "World")) { }
      ta_end_popup(ctx);
    }
    ta_layout_set_next(ctx, ta_rect(10, 40, 120, 20), 1);
    ta_textbox(ctx, textbuf, sizeof(textbuf));
    ta_layout_set_next(ctx, ta_rect(10, 70, 150, 20), 1);
    ta_slider(ctx, &slider, 0, 1);
    ta_layout_set_next(ctx, ta_rect(10, 100, 150, 20), 1);
    ta_checkbox(ctx, "Check", &checkbox);
    ta_end_window(ctx);
  }

  if (ta_begin_window(ctx, "Log", ta_rect(260, 20, 220, 150))) {
    ta_layout_row(ctx, 1, (int[]) { -1 }, -25);
    ta_begin_panel(ctx, "Log Panel");
    ta_layout_row(ctx, 1, (int[]) { -1 }, -1);
    ta_text(ctx, log_text);
    ta_end_panel(ctx);
    ta_end_window(ctx);
  }

  ta_end(ctx);
}


/*============================================================================
** frames
**============================================================================*/

static int comparisons;

static void check(void) {
  ta_PaintStats stats;
  uint32_t i;
  ta_get_frame(ctx, &frame);
  frame.flags = TA_FRAME_ALLOW_SKIP;

  cached.backend.vt->submit(&cached.backend, &frame, &stats);
  ta_cache_invalidate(&full.cache);
  full.backend.vt->submit(&full.backend, &frame, &stats);

  for (i = 0; i < WIDTH * HEIGHT; i++) {
    if (cached_pixels[i] != full_pixels[i]) {
      printf("frame %d: pixel mismatch at %d,%d: cached %08x full %08x\n",
        comparisons, i % WIDTH, i / WIDTH, cached_pixels[i], full_pixels[i]);
      abort();
    }
  }
  comparisons++;
}

static void step(int mx, int my) {
  ta_input_mousemove(ctx, mx, my);
  build_ui();
  check();
}

static void mouse_down(int x, int y) {
  step(x, y);
  step(x, y);
  ta_input_mousedown(ctx, x, y, TA_MOUSE_LEFT);
  build_ui();
  check();
}

static void mouse_up(int x, int y) {
  ta_input_mouseup(ctx, x, y, TA_MOUSE_LEFT);
  build_ui();
  check();
}

static void click(int x, int y) {
  mouse_down(x, y);
  mouse_up(x, y);
}

int main(void) {
  ta_TextureDesc desc;
  int i;
  (void) i;

  assert(ta_arena_init(&context_arena, context_memory,
    sizeof(context_memory)));
  ctx = ta_context_create(&context_arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;
  ctx->text = &text_service;

  init_atlas();
  assert(ta_cpu_backend_init(&cached, cached_pixels, WIDTH, HEIGHT,
    TILE_SIZE, cached_tiles, MAX_TILES));
  assert(ta_cpu_backend_init(&full, full_pixels, WIDTH, HEIGHT,
    TILE_SIZE, full_tiles, MAX_TILES));
  /* Keep the reference on the full-scan path: cached and full now differ in
  ** both damage tracking and per-tile list replay. */
  ta_cache_disable_bins(&full.cache);

  memset(&desc, 0, sizeof(desc));
  desc.width = ATLAS_SIZE;
  desc.height = ATLAS_SIZE;
  desc.format = TA_TEXTURE_R8;
  desc.native = atlas_data;
  assert(cached.backend.vt->create_texture(&cached.backend, &desc, &atlas_id));
  assert(atlas_id == 1);
  {
    ta_TextureId other;
    ta_TextureId temporary;
    ta_TextureId reused;
    assert(full.backend.vt->create_texture(&full.backend, &desc, &other));
    assert(other == 1);
    assert(cached.backend.vt->create_texture(&cached.backend, &desc,
      &temporary));
    assert(temporary != atlas_id);
    cached.backend.vt->destroy_texture(&cached.backend, temporary);
    assert(cached.backend.vt->create_texture(&cached.backend, &desc, &reused));
    assert(reused != temporary);
    cached.backend.vt->destroy_texture(&cached.backend, reused);
  }

  step(0, 0);
  step(0, 0);

  /* hover and click the button */
  step(95, 69);
  step(95, 69);
  step(95, 69);
  click(95, 69);

  /* focus and edit the textbox */
  click(95, 99);
  ta_input_text(ctx, "abc");
  build_ui(); check();
  ta_input_keydown(ctx, TA_KEY_BACKSPACE);
  build_ui(); check();
  ta_input_keyup(ctx, TA_KEY_BACKSPACE);
  build_ui(); check();

  /* drag the slider */
  mouse_down(95, 129);
  step(120, 129);
  step(140, 129);
  mouse_up(140, 129);

  /* toggle the checkbox */
  click(40, 159);

  /* scroll the log panel */
  step(370, 100);
  step(370, 100);
  ta_input_scroll(ctx, 0, -30);
  build_ui(); check();
  ta_input_scroll(ctx, 0, -30);
  build_ui(); check();

  /* open and close the popup */
  click(200, 69);
  step(210, 100);
  step(210, 100);
  click(400, 250);

  /* drag the main window by its title bar, then resize it */
  mouse_down(100, 30);
  step(130, 50);
  step(160, 70);
  mouse_up(160, 70);
  mouse_down(296, 226);
  step(316, 246);
  mouse_up(316, 246);

  /* push it partly off-screen */
  mouse_down(200, 80);
  step(100, 40);
  step(-50, -20);
  mouse_up(-50, -20);

  /* idle again: cached and full must still agree */
  step(0, 0);
  step(0, 0);

  assert(strcmp(textbuf, "ab") == 0);
  assert(slider > 0.5f);
  assert(checkbox == 0);
  {
    ta_Container *main = ta_get_container(ctx, "Main");
    assert(main->rect.x != 20 || main->rect.y != 20);
  }

  printf("all frames matched (%d comparisons)\n", comparisons);
  return 0;
}
