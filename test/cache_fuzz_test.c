/*
** Deterministic differential fuzz test for the taushi damage cache and the
** CPU reference backend.
**
** Every generated frame is built once through the public UI API and submitted
** twice:
**   - to a persistent cached CPU backend, and
**   - to a second CPU backend whose tile cache is fully invalidated first.
**
** The two framebuffers must match exactly.  On a mismatch the test prints the
** seed, frame, pixel coordinates and both pixel values, then aborts.
**
** Build:
**   cc -std=c11 -O2 -Isrc/core -Isrc/painter -Isrc/backend/cpu test/cache_fuzz_test.c src/core/taushi.c src/core/taushi_cache.c src/backend/cpu/taushi_cpu.c -o /tmp/cache_fuzz_test
**
** Run (default: seed 1, 300 frames):
**   /tmp/cache_fuzz_test [seed] [frames]
*/

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "taushi.h"
#include "taushi_gpu.h"
#include "taushi_cache.h"
#include "taushi_cpu.h"

#define WIDTH            480
#define HEIGHT           320
#define TILE_SIZE        32
#define GRID_COLS        ((WIDTH + TILE_SIZE - 1) / TILE_SIZE)
#define GRID_ROWS        ((HEIGHT + TILE_SIZE - 1) / TILE_SIZE)
#define MAX_TILES        (GRID_COLS * GRID_ROWS)
#define ATLAS_SIZE       64
#define DEFAULT_FRAMES   300

#define MAIN_W           290
#define MAIN_H           260
#define TOOLS_W          130
#define TOOLS_H          150
#define LOG_W            220
#define LOG_H            130

/* relative layout rects (window body coordinates, before body/padding offset) */
static const ta_Rect MAIN_LABEL_REL   = {   8,   8, 180, 18 };
static const ta_Rect MAIN_BUTTON_REL  = {   8,  34,  90, 24 };
static const ta_Rect MAIN_POPUP_REL   = { 110,  34,  80, 24 };
static const ta_Rect MAIN_TEXTBOX_REL = {   8,  66, 180, 24 };
static const ta_Rect MAIN_SLIDER_REL  = {   8,  98, 180, 20 };
static const ta_Rect MAIN_CHECK_REL   = {   8, 126, 180, 20 };

static const ta_Rect TOOLS_LABEL_REL  = {   8,   8, 110, 18 };
static const ta_Rect TOOLS_BUTTON_REL = {   8,  32, 110, 24 };
static const ta_Rect TOOLS_SLIDER_REL = {   8,  64, 110, 20 };
static const ta_Rect TOOLS_CHECK_REL  = {   8,  92, 110, 20 };

static const ta_Rect LOG_PANEL_REL    = {   8,   8, 180, 80 };


/*============================================================================
** test text service (kept local to this file, like cache_render_test.c)
**============================================================================*/

static _Alignas(16) unsigned char atlas_data[ATLAS_SIZE * ATLAS_SIZE];
static ta_TextureId atlas_id;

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

static ta_TextService text_service = { NULL, draw_text, draw_icon };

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
** deterministic PRNG
**============================================================================*/

static uint64_t rng_state;
static unsigned long test_seed;

static uint64_t rng_next(void) {
  uint64_t x = rng_state;
  x ^= x >> 12;
  x ^= x << 25;
  x ^= x >> 27;
  rng_state = x;
  return x * 2685821657736338717ULL;
}

static int rng_range(int lo, int hi) {
  uint64_t span = (uint64_t) (hi - lo + 1);
  assert(span > 0);
  return lo + (int) (rng_next() % span);
}

static uint32_t rng_u32(void) {
  return (uint32_t) rng_next();
}

static int rng_chance(int one_in) {
  return one_in > 0 && (rng_next() % (uint64_t) one_in) == 0;
}

static float rng_float01(void) {
  return (float) (rng_next() % 10001ULL) / 10000.0f;
}

static ta_Color rng_color(int min_alpha) {
  return ta_color(rng_range(0, 255), rng_range(0, 255),
    rng_range(0, 255), rng_range(min_alpha, 255));
}

static int clamp_int(int v, int lo, int hi) {
  if (v < lo) { return lo; }
  if (v > hi) { return hi; }
  return v;
}

static ta_Rect rng_rect(int xmin, int xmax, int ymin, int ymax,
  int wmin, int wmax, int hmin, int hmax)
{
  ta_Rect r;
  r.w = rng_range(wmin, wmax);
  r.h = rng_range(hmin, hmax);
  if (xmax - r.w < xmin) { xmax = xmin + r.w; }
  if (ymax - r.h < ymin) { ymax = ymin + r.h; }
  r.x = rng_range(xmin, xmax - r.w);
  r.y = rng_range(ymin, ymax - r.h);
  return r;
}


/*============================================================================
** generated UI state
**============================================================================*/

typedef struct {
  ta_GpuCommandType type;
  int x, y, w, h;
  ta_Color color;
  ta_TextureId texture;
  float p0, p1, p2, p3;
  uint32_t data0, data1;
  ta_GpuCommandFlags flags;
} FuzzCmd;

typedef struct {
  char button_text[32];
  char label_text[32];
  char textbuf[64];
  char panel_text[8][32];
  char log_line[2][40];

  ta_Real slider1;
  ta_Real slider2;
  int check1;
  int check2;

  ta_Color bg;
  ta_Rect base_clip;
  ta_Rect base_draw[2];
  ta_Color base_draw_color[2];
  ta_Rect clip;
  ta_Rect clip_draw[3];
  ta_Color clip_draw_color[3];

  FuzzCmd base_custom[2];
  FuzzCmd main_custom[2];
  FuzzCmd rect_shape;
  FuzzCmd diamond_shape;
  FuzzCmd circle_shape;
  FuzzCmd ring_shape;
  FuzzCmd texture_shape;

  ta_Rect glyph_bounds;
  ta_Glyph glyphs[4];
  int glyph_count;
  ta_Color glyph_color;

  int popup_open;
  int popup_needs_open;
  int popup_hold;

  int mouse_down;
  int idle_left;
  int clicks;
  int scroll_events;
  int skipped_frames;
  uint64_t painted_tiles;
  uint64_t skipped_tiles;
} FuzzState;

static FuzzState st;

/* global UI / backend state */
static _Alignas(16) unsigned char context_memory[4 * 1024 * 1024];
static ta_MemoryArena context_arena;
static ta_Context *ctx;
static ta_CpuBackend cached_cpu;
static ta_CpuBackend reference_cpu;
static unsigned cached_pixels[WIDTH * HEIGHT];
static unsigned reference_pixels[WIDTH * HEIGHT];
static ta_CacheTile cached_tiles[MAX_TILES];
static ta_CacheTile reference_tiles[MAX_TILES];
static ta_Frame current_frame;
static ta_Container *main_cnt;
static ta_Container *tools_cnt;
static ta_Container *log_cnt;
static int current_test_frame;


/*============================================================================
** seed/state initialization
**============================================================================*/

static void random_label(char *dst, size_t size, const char *prefix) {
  static const char *words[] = {
    "Alpha", "Bravo", "Charlie", "Delta",
    "Echo", "Foxtrot", "Golf", "Hotel"
  };
  snprintf(dst, size, "%s %s %d", prefix,
    words[rng_range(0, (int) (sizeof(words) / sizeof(words[0])) - 1)],
    rng_range(0, 999));
}

static void mutate_textbuf(void) {
  static const char *presets[] = {
    "", "abc", "Hello, fuzz", "0123456789", "damage cache", "text"
  };
  static const char alphabet[] = "abcdefghijklmnopqrstuvwxyz0123456789";
  size_t len = strlen(st.textbuf);
  size_t cap = sizeof(st.textbuf);
  switch (rng_range(0, 4)) {
    case 0:
      if (len + 1 < cap) {
        st.textbuf[len] = alphabet[rng_range(0, (int) sizeof(alphabet) - 2)];
        st.textbuf[len + 1] = '\0';
      }
      break;
    case 1:
      if (len > 0) { st.textbuf[len - 1] = '\0'; }
      break;
    case 2:
      snprintf(st.textbuf, cap, "%s",
        presets[rng_range(0, (int) (sizeof(presets) / sizeof(presets[0])) - 1)]);
      break;
    case 3:
      if (len + 1 < cap) {
        size_t pos = (size_t) rng_range(0, (int) len);
        memmove(st.textbuf + pos + 1, st.textbuf + pos, len - pos + 1);
        st.textbuf[pos] = alphabet[rng_range(0, (int) sizeof(alphabet) - 2)];
      }
      break;
    default:
      if (len > 1) {
        size_t pos = (size_t) rng_range(0, (int) len - 1);
        memmove(st.textbuf + pos, st.textbuf + pos + 1, len - pos);
      }
      break;
  }
}

static ta_Rect rng_rect_around(ta_Rect clip) {
  ta_Rect r;
  r.w = rng_range(10, 90);
  r.h = rng_range(10, 60);
  r.x = clip.x + rng_range(-40, clip.w);
  r.y = clip.y + rng_range(-40, clip.h);
  r.x = clamp_int(r.x, -8, WIDTH - r.w);
  r.y = clamp_int(r.y, -8, HEIGHT - r.h);
  return r;
}

static void randomize_clips(void) {
  int i;
  st.base_clip = rng_rect(0, WIDTH, 0, HEIGHT, 30, 140, 20, 80);
  for (i = 0; i < 2; i++) {
    st.base_draw[i] = rng_rect_around(st.base_clip);
    st.base_draw_color[i] = rng_color(150);
  }
  st.clip = rng_rect(5, WIDTH - 5, 40, HEIGHT - 40, 30, 120, 20, 70);
  for (i = 0; i < 3; i++) {
    st.clip_draw[i] = rng_rect_around(st.clip);
    st.clip_draw_color[i] = rng_color(140);
  }
}

static void randomize_custom(FuzzCmd *c, int type_base, int bottom_band) {
  ta_Rect r = bottom_band
    ? rng_rect(4, WIDTH - 4, 230, HEIGHT - 4, 8, 110, 8, 50)
    : rng_rect(0, WIDTH, 0, HEIGHT, 8, 120, 8, 90);
  c->type = (ta_GpuCommandType) (type_base + rng_range(0, 7));
  c->x = r.x;
  c->y = r.y;
  c->w = r.w;
  c->h = r.h;
  c->color = rng_color(0);
  c->texture = rng_range(0, 1) ? TA_GPU_NO_TEXTURE : atlas_id;
  c->p0 = rng_float01() * 10.0f;
  c->p1 = rng_float01() * 10.0f;
  c->p2 = rng_float01() * 10.0f;
  c->p3 = rng_float01() * 10.0f;
  c->data0 = rng_u32();
  c->data1 = rng_u32();
  c->flags = TA_GPU_FLAG_NONE;
}

static void randomize_base_custom(void) {
  randomize_custom(&st.base_custom[0], 100, 0);
  randomize_custom(&st.base_custom[1], 100, 0);
}

static void randomize_main_custom(void) {
  randomize_custom(&st.main_custom[0], 200, 1);
  randomize_custom(&st.main_custom[1], 200, 1);
}

static void randomize_shapes(void) {
  ta_Rect r;
  int i;

  /* A large rounded rect; draw_rect honors the per-replay tile clip. */
  r = rng_rect(4, WIDTH - 4, 232, HEIGHT - 4, 40, 150, 14, 40);
  st.rect_shape.type = TA_GPU_RECT;
  st.rect_shape.x = r.x;
  st.rect_shape.y = r.y;
  st.rect_shape.w = r.w;
  st.rect_shape.h = r.h;
  st.rect_shape.color = rng_color(160);
  st.rect_shape.texture = TA_GPU_NO_TEXTURE;
  st.rect_shape.p0 = (float) rng_range(0, 8);
  st.rect_shape.p1 = 0.0f;
  st.rect_shape.p2 = 0.0f;
  st.rect_shape.p3 = 0.0f;
  st.rect_shape.data0 = rng_u32();
  st.rect_shape.data1 = rng_u32();
  st.rect_shape.flags = TA_GPU_FLAG_NONE;

  r = rng_rect(4, WIDTH - 4, 230, HEIGHT - 4, 20, 70, 20, 70);
  st.diamond_shape.type = TA_GPU_DIAMOND;
  st.diamond_shape.x = r.x;
  st.diamond_shape.y = r.y;
  st.diamond_shape.w = r.w;
  st.diamond_shape.h = r.h;
  st.diamond_shape.color = rng_color(160);
  st.diamond_shape.texture = TA_GPU_NO_TEXTURE;
  st.diamond_shape.p0 = 0.0f;
  st.diamond_shape.p1 = 0.0f;
  st.diamond_shape.p2 = 0.0f;
  st.diamond_shape.p3 = 0.0f;
  st.diamond_shape.data0 = rng_u32();
  st.diamond_shape.data1 = rng_u32();
  st.diamond_shape.flags = TA_GPU_FLAG_NONE;

  r = rng_rect(4, WIDTH - 4, 230, HEIGHT - 4, 24, 90, 24, 70);
  st.circle_shape.type = TA_GPU_CIRCLE;
  st.circle_shape.x = r.x;
  st.circle_shape.y = r.y;
  st.circle_shape.w = r.w;
  st.circle_shape.h = r.h;
  st.circle_shape.color = rng_color(150);
  st.circle_shape.texture = TA_GPU_NO_TEXTURE;
  st.circle_shape.p0 = 0.0f;
  st.circle_shape.p1 = 0.0f;
  st.circle_shape.p2 = 0.0f;
  st.circle_shape.p3 = 0.0f;
  st.circle_shape.data0 = rng_u32();
  st.circle_shape.data1 = rng_u32();
  st.circle_shape.flags = TA_GPU_FLAG_NONE;

  r = rng_rect(4, WIDTH - 4, 230, HEIGHT - 4, 28, 100, 28, 70);
  st.ring_shape.type = TA_GPU_RING;
  st.ring_shape.x = r.x;
  st.ring_shape.y = r.y;
  st.ring_shape.w = r.w;
  st.ring_shape.h = r.h;
  st.ring_shape.color = rng_color(150);
  st.ring_shape.texture = TA_GPU_NO_TEXTURE;
  st.ring_shape.p0 = (float) rng_range(1, ta_max(1, ta_min(r.w, r.h) / 2));
  st.ring_shape.p1 = 0.0f;
  st.ring_shape.p2 = 0.0f;
  st.ring_shape.p3 = 0.0f;
  st.ring_shape.data0 = rng_u32();
  st.ring_shape.data1 = rng_u32();
  st.ring_shape.flags = TA_GPU_FLAG_NONE;

  r = rng_rect(4, WIDTH - 4, 230, HEIGHT - 4, 24, 120, 16, 60);
  st.texture_shape.type = TA_GPU_TEXTURE;
  st.texture_shape.x = r.x;
  st.texture_shape.y = r.y;
  st.texture_shape.w = r.w;
  st.texture_shape.h = r.h;
  st.texture_shape.color = rng_color(120);
  st.texture_shape.texture = atlas_id;
  st.texture_shape.p0 = rng_float01() * 0.35f;
  st.texture_shape.p1 = rng_float01() * 0.35f;
  st.texture_shape.p2 = 0.65f + rng_float01() * 0.3f;
  st.texture_shape.p3 = 0.65f + rng_float01() * 0.3f;
  st.texture_shape.data0 = rng_u32();
  st.texture_shape.data1 = rng_u32();
  st.texture_shape.flags = TA_GPU_FLAG_NONE;

  /* A direct glyph run, with every glyph inside its command bounds. */
  st.glyph_count = rng_range(2, 4);
  st.glyph_bounds.w = st.glyph_count * 8;
  st.glyph_bounds.h = 16;
  st.glyph_bounds.x = rng_range(4, WIDTH - st.glyph_bounds.w - 1);
  st.glyph_bounds.y = rng_range(230, HEIGHT - st.glyph_bounds.h - 1);
  st.glyph_color = rng_color(160);
  for (i = 0; i < st.glyph_count; i++) {
    st.glyphs[i].x = (float) (st.glyph_bounds.x + i * 8);
    st.glyphs[i].y = (float) st.glyph_bounds.y;
    st.glyphs[i].w = 8.0f;
    st.glyphs[i].h = 16.0f;
    st.glyphs[i].u0 = 0.0f;
    st.glyphs[i].v0 = 0.0f;
    st.glyphs[i].u1 = 8.0f / ATLAS_SIZE;
    st.glyphs[i].v1 = 16.0f / ATLAS_SIZE;
  }

}

static void init_state(void) {
  int i;
  memset(&st, 0, sizeof(st));
  strcpy(st.button_text, "Action");
  strcpy(st.label_text, "Fuzz label");
  strcpy(st.textbuf, "hello");
  for (i = 0; i < 8; i++) {
    snprintf(st.panel_text[i], sizeof(st.panel_text[i]), "Panel line %d", i + 1);
  }
  snprintf(st.log_line[0], sizeof(st.log_line[0]), "Log line one");
  snprintf(st.log_line[1], sizeof(st.log_line[1]), "Log line two");
  st.slider1 = 0.25f;
  st.slider2 = 5.0f;
  st.check1 = 1;
  st.check2 = 0;
  st.bg = ta_color(38, 44, 52, 255);
  st.popup_open = 1;
  st.popup_needs_open = 1;
  st.popup_hold = 4;

  randomize_clips();
  randomize_base_custom();
  randomize_main_custom();
  randomize_shapes();
}


/*============================================================================
** UI generation
**============================================================================*/

static void push_fuzz_command(const FuzzCmd *c) {
  ta_GpuCommand *cmd = ta_push_command(ctx, c->type);
  cmd->flags = c->flags;
  cmd->x = (float) c->x;
  cmd->y = (float) c->y;
  cmd->w = (float) c->w;
  cmd->h = (float) c->h;
  cmd->color = c->color;
  cmd->texture = c->texture;
  cmd->p0 = c->p0;
  cmd->p1 = c->p1;
  cmd->p2 = c->p2;
  cmd->p3 = c->p3;
  cmd->data0 = c->data0;
  cmd->data1 = c->data1;
}

static void push_shapes(void) {
  push_fuzz_command(&st.rect_shape);
  push_fuzz_command(&st.diamond_shape);
  push_fuzz_command(&st.circle_shape);
  push_fuzz_command(&st.ring_shape);
  push_fuzz_command(&st.texture_shape);
  if (st.glyph_count > 0) {
    ta_push_glyphs(ctx, st.glyph_bounds, atlas_id, st.glyph_color,
      st.glyphs, st.glyph_count);
  }
  ta_texture_used(ctx, atlas_id, 1);
}

static void build_popup(void) {
  if (!st.popup_open) { return; }
  if (st.popup_needs_open) {
    /* This call is inside the "Main" window's ID scope; the matching
    ** ta_begin_popup() below is in the same scope. */
    ta_open_popup(ctx, "Fuzz Popup");
    st.popup_needs_open = 0;
  }
  if (ta_begin_popup(ctx, "Fuzz Popup")) {
    ta_layout_set_next(ctx, ta_rect(5, 5, 100, 18), 1);
    ta_label(ctx, "Popup content");
    ta_layout_set_next(ctx, ta_rect(5, 28, 100, 24), 1);
    if (ta_button(ctx, "Close")) {
      st.popup_open = 0;
      ta_get_current_container(ctx)->open = 0;
    }
    ta_end_popup(ctx);
  } else {
    st.popup_open = 0;
  }
}

static void build_ui(void) {
  int i;

  ta_begin(ctx);
  ta_draw_rect(ctx, ta_rect(0, 0, WIDTH, HEIGHT), st.bg);

  /* Clip commands in the base command list; reset before any root draws. */
  ta_set_clip(ctx, st.base_clip);
  for (i = 0; i < 2; i++) {
    ta_draw_rect(ctx, st.base_draw[i], st.base_draw_color[i]);
  }
  ta_set_clip(ctx, ta_rect(0, 0, WIDTH, HEIGHT));
  for (i = 0; i < 2; i++) {
    push_fuzz_command(&st.base_custom[i]);
  }

  if (ta_begin_window(ctx, "Main", main_cnt->rect)) {
    ta_layout_set_next(ctx, MAIN_LABEL_REL, 1);
    ta_label(ctx, st.label_text);

    ta_layout_set_next(ctx, MAIN_BUTTON_REL, 1);
    if (ta_button(ctx, st.button_text)) {
      st.check1 ^= 1;
    }

    ta_layout_set_next(ctx, MAIN_POPUP_REL, 1);
    if (ta_button(ctx, "Popup")) {
      st.popup_open = 1;
      st.popup_needs_open = 1;
      st.popup_hold = 8;
    }

    ta_layout_set_next(ctx, MAIN_TEXTBOX_REL, 1);
    ta_textbox(ctx, st.textbuf, (int) sizeof(st.textbuf));

    ta_layout_set_next(ctx, MAIN_SLIDER_REL, 1);
    ta_slider(ctx, &st.slider1, 0.0f, 1.0f);

    ta_layout_set_next(ctx, MAIN_CHECK_REL, 1);
    ta_checkbox(ctx, "Enabled", &st.check1);

    /* Dynamic clip test via the public ta_set_clip()/ta_draw_rect() API. */
    ta_set_clip(ctx, st.clip);
    for (i = 0; i < 3; i++) {
      ta_draw_rect(ctx, st.clip_draw[i], st.clip_draw_color[i]);
    }
    ta_set_clip(ctx, ta_rect(0, 0, WIDTH, HEIGHT));

    /* Custom payload commands and the clip-safe analytic shapes. */
    for (i = 0; i < 2; i++) {
      push_fuzz_command(&st.main_custom[i]);
    }
    push_shapes();

    /* Opened and drawn within Main's ID scope, exactly like a real popup. */
    build_popup();

    ta_end_window(ctx);
  }

  if (ta_begin_window(ctx, "Tools", tools_cnt->rect)) {
    ta_layout_set_next(ctx, TOOLS_LABEL_REL, 1);
    ta_label(ctx, "Tools");
    ta_layout_set_next(ctx, TOOLS_BUTTON_REL, 1);
    if (ta_button(ctx, "Toggle")) {
      st.check2 ^= 1;
    }
    ta_layout_set_next(ctx, TOOLS_SLIDER_REL, 1);
    ta_slider(ctx, &st.slider2, 0.0f, 10.0f);
    ta_layout_set_next(ctx, TOOLS_CHECK_REL, 1);
    ta_checkbox(ctx, "On", &st.check2);
    ta_end_window(ctx);
  }

  if (ta_begin_window(ctx, "Log", log_cnt->rect)) {
    ta_layout_set_next(ctx, LOG_PANEL_REL, 1);
    ta_begin_panel(ctx, "Scroll Panel");
    ta_layout_row(ctx, 1, (int[]) { -1 }, 0);
    for (i = 0; i < 8; i++) {
      ta_label(ctx, st.panel_text[i]);
    }
    ta_end_panel(ctx);

    ta_layout_row(ctx, 1, (int[]) { -1 }, 0);
    ta_label(ctx, st.log_line[0]);
    ta_label(ctx, st.log_line[1]);
    ta_end_window(ctx);
  }

  ta_end(ctx);
}


/*============================================================================
** state and input mutation
**============================================================================*/

static void mutate_state(int frame) {
  int i;

  if (frame % 37 == 19) {
    tools_cnt->open = !tools_cnt->open;
  }
  if (frame % 8 == 3) {
    main_cnt->rect.x = clamp_int(main_cnt->rect.x + rng_range(-4, 4), 10, 50);
    main_cnt->rect.y = clamp_int(main_cnt->rect.y + rng_range(-4, 4), 10, 40);
  }
  if (frame % 11 == 6) {
    tools_cnt->rect.x = clamp_int(tools_cnt->rect.x + rng_range(-3, 3), 330, 345);
    tools_cnt->rect.y = clamp_int(tools_cnt->rect.y + rng_range(-2, 2), 10, 25);
  }
  if (frame % 13 == 8) {
    log_cnt->rect.x = clamp_int(log_cnt->rect.x + rng_range(-2, 2), 240, 255);
    log_cnt->rect.y = clamp_int(log_cnt->rect.y + rng_range(-2, 2), 165, 185);
  }

  if (frame % 29 == 5) {
    random_label(st.button_text, sizeof(st.button_text), "Action");
  }
  if (frame % 31 == 7) {
    random_label(st.label_text, sizeof(st.label_text), "Label");
  }
  if (frame % 13 == 4) {
    mutate_textbuf();
  }
  if (frame % 9 == 2) {
    st.slider1 = rng_float01();
  }
  if (frame % 11 == 8) {
    st.slider2 = rng_float01() * 10.0f;
  }
  if (frame % 17 == 10) {
    st.check1 ^= 1;
    st.check2 ^= 1;
  }
  if (frame % 19 == 11) {
    i = rng_range(0, 7);
    snprintf(st.panel_text[i], sizeof(st.panel_text[i]),
      "Panel %d %d", i + 1, rng_range(0, 99));
  }
  if (frame % 31 == 13) {
    snprintf(st.log_line[0], sizeof(st.log_line[0]), "Log %d", rng_range(0, 99));
    snprintf(st.log_line[1], sizeof(st.log_line[1]), "Note %d", rng_range(0, 99));
  }
  if (frame % 53 == 23) {
    st.bg = rng_color(255);
  }

  if (frame % 6 == 1) { randomize_clips(); }
  if (frame % 12 == 5) { randomize_base_custom(); }
  if (frame % 10 == 3) { randomize_main_custom(); }
  if (frame % 7 == 2) { randomize_shapes(); }

  if (st.popup_hold > 0) {
    st.popup_hold--;
    if (st.popup_hold == 0) {
      st.popup_open = 0;
      st.popup_needs_open = 0;
    }
  }
  if (frame % 47 == 21) {
    st.popup_open = 1;
    st.popup_needs_open = 1;
    st.popup_hold = 8;
  }
}

enum {
  TARGET_BUTTON,
  TARGET_POPUP,
  TARGET_TEXTBOX,
  TARGET_SLIDER,
  TARGET_CHECKBOX,
  TARGET_TOOLS,
  TARGET_COUNT
};

static void control_point(ta_Container *cnt, ta_Rect rel, int *x, int *y) {
  *x = cnt->rect.x - cnt->scroll.x + ctx->style->padding + rel.x + rel.w / 2;
  *y = cnt->rect.y - cnt->scroll.y + ctx->style->title_height +
       ctx->style->padding + rel.y + rel.h / 2;
}

static void target_point(int target, int *x, int *y) {
  switch (target) {
    case TARGET_BUTTON:
      control_point(main_cnt, MAIN_BUTTON_REL, x, y);
      break;
    case TARGET_POPUP:
      control_point(main_cnt, MAIN_POPUP_REL, x, y);
      break;
    case TARGET_TEXTBOX:
      control_point(main_cnt, MAIN_TEXTBOX_REL, x, y);
      break;
    case TARGET_SLIDER:
      control_point(main_cnt, MAIN_SLIDER_REL, x, y);
      break;
    case TARGET_CHECKBOX:
      control_point(main_cnt, MAIN_CHECK_REL, x, y);
      break;
    default:
      switch (rng_range(0, 2)) {
        case 0: control_point(tools_cnt, TOOLS_BUTTON_REL, x, y); break;
        case 1: control_point(tools_cnt, TOOLS_SLIDER_REL, x, y); break;
        default: control_point(tools_cnt, TOOLS_CHECK_REL, x, y); break;
      }
      break;
  }
  *x = clamp_int(*x, 0, WIDTH - 1);
  *y = clamp_int(*y, 0, HEIGHT - 1);
}

static void panel_point(int *x, int *y) {
  *x = log_cnt->rect.x - log_cnt->scroll.x + ctx->style->padding +
       LOG_PANEL_REL.x + LOG_PANEL_REL.w / 2;
  *y = log_cnt->rect.y - log_cnt->scroll.y + ctx->style->title_height +
       ctx->style->padding + LOG_PANEL_REL.y + LOG_PANEL_REL.h / 2;
  *x = clamp_int(*x, 0, WIDTH - 1);
  *y = clamp_int(*y, 0, HEIGHT - 1);
}

static void log_scroll_point(int *x, int *y) {
  *x = log_cnt->rect.x + ctx->style->padding + 100;
  *y = log_cnt->rect.y + ctx->style->title_height + 100;
  *x = clamp_int(*x, 0, WIDTH - 1);
  *y = clamp_int(*y, 0, HEIGHT - 1);
}

static int click_target_for_frame(int frame) {
  if (frame % 47 == 20) { return TARGET_POPUP; }
  if (frame % 19 == 6) { return TARGET_TEXTBOX; }
  if (frame % 23 == 10) { return TARGET_CHECKBOX; }
  if (frame % 31 == 12) { return TARGET_SLIDER; }
  if (frame % 41 == 17) {
    return tools_cnt->open ? TARGET_TOOLS : TARGET_BUTTON;
  }
  if (frame % 9 == 4) {
    return rng_range(TARGET_BUTTON, TARGET_CHECKBOX);
  }
  return -1;
}

static void random_mouse_move(void) {
  int x, y;
  if (rng_chance(3)) {
    x = ctx->mouse_pos.x + rng_range(-24, 24);
    y = ctx->mouse_pos.y + rng_range(-16, 16);
  } else if (rng_chance(2)) {
    int target = rng_range(TARGET_BUTTON, TARGET_COUNT - 1);
    if (target == TARGET_TOOLS && !tools_cnt->open) {
      target = TARGET_CHECKBOX;
    }
    target_point(target, &x, &y);
    x += rng_range(-8, 8);
    y += rng_range(-6, 6);
  } else {
    x = rng_range(0, WIDTH - 1);
    y = rng_range(0, HEIGHT - 1);
  }
  ta_input_mousemove(ctx, clamp_int(x, 0, WIDTH - 1),
    clamp_int(y, 0, HEIGHT - 1));
}

static int take_idle_frame(int frame, int frame_count) {
  int idle = 0;
  if (frame % 41 == 39) {
    st.idle_left = 3;
  }
  if (st.idle_left > 0) {
    idle = 1;
    st.idle_left--;
  }
  if (frame_count > 8 && frame >= frame_count - 3) {
    idle = 1;
  }
  return idle;
}

static void prepare_frame(int idle, int frame, int *key_mask) {
  int target;

  *key_mask = 0;

  if (idle) {
    if (st.mouse_down) {
      ta_input_mouseup(ctx, ctx->mouse_pos.x, ctx->mouse_pos.y, TA_MOUSE_LEFT);
      st.mouse_down = 0;
    }
    return;
  }

  if (st.mouse_down) {
    ta_input_mouseup(ctx, ctx->mouse_pos.x, ctx->mouse_pos.y, TA_MOUSE_LEFT);
    st.mouse_down = 0;
  }

  target = click_target_for_frame(frame);
  if (target == TARGET_TOOLS && !tools_cnt->open) {
    target = TARGET_BUTTON;
  }

  if (target >= 0) {
    int x, y;
    target_point(target, &x, &y);
    ta_input_mousedown(ctx, x, y, TA_MOUSE_LEFT);
    st.mouse_down = 1;
    st.clicks++;
    if (target == TARGET_TEXTBOX) {
      ta_input_text(ctx, "ab");
    }
  } else if (frame % 7 == 3) {
    int x, y;
    if (rng_range(0, 1)) {
      panel_point(&x, &y);
    } else {
      log_scroll_point(&x, &y);
    }
    ta_input_mousemove(ctx, x, y);
    ta_input_scroll(ctx, 0, rng_range(0, 1) ? rng_range(32, 96)
                                             : -rng_range(32, 96));
    st.scroll_events++;
  } else {
    random_mouse_move();
  }

  if (frame % 17 == 5) { *key_mask |= TA_KEY_BACKSPACE; }
  if (frame % 19 == 9) { *key_mask |= TA_KEY_RETURN; }
  if (target < 0 && frame % 23 == 13) { *key_mask |= TA_KEY_SHIFT; }
  if (*key_mask) {
    ta_input_keydown(ctx, *key_mask);
  }
}


/*============================================================================
** backend submission and comparison
**============================================================================*/

static void compare_pixels(void) {
  int i;
  int bad = 0;
  for (i = 0; i < WIDTH * HEIGHT; i++) {
    if (cached_pixels[i] != reference_pixels[i]) {
      if (bad < 16) {
        fprintf(stderr,
          "MISMATCH seed=%lu frame=%d (frame_id=%llu) at x=%d y=%d: "
          "cached=%08x reference=%08x\n",
          test_seed, current_test_frame,
          (unsigned long long) current_frame.frame_id,
          i % WIDTH, i / WIDTH, cached_pixels[i], reference_pixels[i]);
      }
      bad++;
    }
  }
  if (bad) {
    fprintf(stderr,
      "MISMATCH seed=%lu frame=%d: %d of %d pixels differ; aborting\n",
      test_seed, current_test_frame, bad, WIDTH * HEIGHT);
    abort();
  }
}

static void submit_and_compare(void) {
  ta_PaintStats cached_stats;
  ta_PaintStats reference_stats;
  int ret;

  ta_get_frame(ctx, &current_frame);
  current_frame.flags = TA_FRAME_ALLOW_SKIP;

  ret = cached_cpu.backend.vt->submit(&cached_cpu.backend, &current_frame,
    &cached_stats);
  if (ret < 0) {
    fprintf(stderr, "cached backend submit failed at frame %llu\n",
      (unsigned long long) current_frame.frame_id);
    abort();
  }
  st.skipped_frames += (ret == 0);
  st.painted_tiles += cached_stats.tiles_painted;
  st.skipped_tiles += cached_stats.tiles_skipped;

  ta_cache_invalidate(&reference_cpu.cache);
  ret = reference_cpu.backend.vt->submit(&reference_cpu.backend,
    &current_frame, &reference_stats);
  if (ret < 0 || !reference_stats.painted) {
    fprintf(stderr, "reference backend submit failed at frame %llu\n",
      (unsigned long long) current_frame.frame_id);
    abort();
  }

  compare_pixels();
}


/*============================================================================
** main
**============================================================================*/

int main(int argc, char **argv) {
  unsigned long seed = 1;
  int frame_count = DEFAULT_FRAMES;
  int frame;
  ta_TextureDesc desc;
  ta_TextureId cached_atlas = 0;
  ta_TextureId reference_atlas = 0;

  if (argc > 1) {
    seed = strtoul(argv[1], NULL, 0);
  }
  if (argc > 2) {
    long value = strtol(argv[2], NULL, 0);
    if (value > 0) { frame_count = (int) value; }
  }

  test_seed = seed;
  rng_state = (uint64_t) seed * 0x9e3779b97f4a7c15ULL + 0x243f6a8885a308d3ULL;
  if (rng_state == 0) { rng_state = 1; }

  assert(ta_arena_init(&context_arena, context_memory,
    sizeof(context_memory)));
  ctx = ta_context_create(&context_arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;
  ctx->text = &text_service;

  init_atlas();
  assert(ta_cpu_backend_init(&cached_cpu, cached_pixels, WIDTH, HEIGHT,
    TILE_SIZE, cached_tiles, MAX_TILES));
  assert(ta_cpu_backend_init(&reference_cpu, reference_pixels, WIDTH, HEIGHT,
    TILE_SIZE, reference_tiles, MAX_TILES));
  /* The reference paints every command for every dirty tile. The cached
  ** backend uses coarse bins and ordered lists, so this compares the fast
  ** path against the original full scan. */
  ta_cache_disable_bins(&reference_cpu.cache);

  memset(&desc, 0, sizeof(desc));
  desc.width = ATLAS_SIZE;
  desc.height = ATLAS_SIZE;
  desc.format = TA_TEXTURE_R8;
  desc.native = atlas_data;
  assert(cached_cpu.backend.vt->create_texture(&cached_cpu.backend, &desc,
    &cached_atlas));
  assert(reference_cpu.backend.vt->create_texture(&reference_cpu.backend,
    &desc, &reference_atlas));
  assert(cached_atlas == reference_atlas);
  atlas_id = cached_atlas;

  init_state();

  /*
  ** The container pool uses the current frame number as its reuse stamp, so
  ** a container cannot be created before the first ta_begin()/ta_end() pair.
  ** Run one empty warm-up frame, then fetch/create containers by name.
  */
  ta_begin(ctx);
  ta_draw_rect(ctx, ta_rect(0, 0, WIDTH, HEIGHT), st.bg);
  ta_end(ctx);

  main_cnt = ta_get_container(ctx, "Main");
  tools_cnt = ta_get_container(ctx, "Tools");
  log_cnt = ta_get_container(ctx, "Log");
  main_cnt->rect = ta_rect(20, 20, MAIN_W, MAIN_H);
  tools_cnt->rect = ta_rect(338, 16, TOOLS_W, TOOLS_H);
  log_cnt->rect = ta_rect(248, 176, LOG_W, LOG_H);
  main_cnt->open = 1;
  tools_cnt->open = 1;
  log_cnt->open = 1;

  ta_input_mousemove(ctx, 120, 80);

  for (frame = 0; frame < frame_count; frame++) {
    int key_mask;
    int idle;
    current_test_frame = frame;
    idle = take_idle_frame(frame, frame_count);
    if (!idle) {
      mutate_state(frame);
    }
    prepare_frame(idle, frame, &key_mask);
    build_ui();
    if (key_mask) {
      ta_input_keyup(ctx, key_mask);
    }
    submit_and_compare();
  }

  printf("cache_fuzz_test: OK seed=%lu frames=%d pixel_checks=%llu "
         "clicks=%d scrolls=%d cached_skips=%d cached_tiles_painted=%llu "
         "cached_tiles_skipped=%llu\n",
    seed, frame_count, (unsigned long long) frame_count * WIDTH * HEIGHT,
    st.clicks, st.scroll_events, st.skipped_frames,
    (unsigned long long) st.painted_tiles,
    (unsigned long long) st.skipped_tiles);
  return 0;
}
