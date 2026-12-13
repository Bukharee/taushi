#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "taushi.h"
#include "taushi_cpu.h"
#include "text_service.h"
#include "ui.h"

#define WIDTH  800
#define HEIGHT 600
#define TILE_SIZE 32

static _Alignas(16) unsigned char context_memory[4 * 1024 * 1024];
static ta_MemoryArena context_arena;
static ta_Context *context;
static ta_CpuBackend cpu_backend;
static DemoText demo_text;
static unsigned pixels[WIDTH * HEIGHT];
static unsigned display_pixels[WIDTH * HEIGHT];
static int show_heatmap;
static ta_CacheTile tile_storage[
  ((WIDTH + TILE_SIZE - 1) / TILE_SIZE) *
  ((HEIGHT + TILE_SIZE - 1) / TILE_SIZE)];

static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *texture;
static int needs_repaint;


static int text_width(ta_Font font, const char *string, int length) {
  (void) font;
  return demo_text_width(string, length);
}

static int text_height(ta_Font font) {
  (void) font;
  return demo_text_height();
}


static unsigned heatmap_blend(unsigned destination, unsigned source,
  int alpha)
{
  int destination_red = (int) ((destination >> 16) & 0xff);
  int destination_green = (int) ((destination >> 8) & 0xff);
  int destination_blue = (int) (destination & 0xff);
  int source_red = (int) ((source >> 16) & 0xff);
  int source_green = (int) ((source >> 8) & 0xff);
  int source_blue = (int) (source & 0xff);
  int red = (source_red * alpha + destination_red * (255 - alpha)) / 255;
  int green = (source_green * alpha + destination_green * (255 - alpha)) / 255;
  int blue = (source_blue * alpha + destination_blue * (255 - alpha)) / 255;
  return ((unsigned) red << 16) | ((unsigned) green << 8) | (unsigned) blue;
}

/* Copy the retained framebuffer and tint each tile by list occupancy. This is
** a debug view, so it never writes into the backend's retained pixels. */
static void build_heatmap(void) {
  ta_Rect tile_rect;
  int tile_x, tile_y;
  memcpy(display_pixels, pixels, sizeof(display_pixels));
  for (tile_y = 0; tile_y < cpu_backend.cache.rows; tile_y++) {
    for (tile_x = 0; tile_x < cpu_backend.cache.cols; tile_x++) {
      ta_CacheTileCommands tile_commands;
      int tile_index = tile_y * cpu_backend.cache.cols + tile_x;
      int x, y;
      int count = 0;
      int is_dirty = cpu_backend.cache.tiles[tile_index].dirty;
      int overflow = 0;
      int red, green, alpha;
      if (ta_cache_get_tile_commands(&cpu_backend.cache, tile_index,
          &tile_commands)) {
        count = (int) tile_commands.count;
        overflow = tile_commands.overflow;
      }
      ta_cache_get_tile_rect(&cpu_backend.cache, tile_x, tile_y, &tile_rect);
      red = overflow ? 255 : ta_min(count * 9, 220);
      green = overflow ? 0 : 70;
      alpha = is_dirty ? 110 : 45;
      for (y = tile_rect.y; y < tile_rect.y + tile_rect.h; y++) {
        for (x = tile_rect.x; x < tile_rect.x + tile_rect.w; x++) {
          display_pixels[y * WIDTH + x] = heatmap_blend(
            display_pixels[y * WIDTH + x],
            ((unsigned) red << 16) | ((unsigned) green << 8), alpha);
        }
      }
    }
  }
}

static void upload(void) {
  SDL_UpdateTexture(texture, NULL,
    show_heatmap ? display_pixels : pixels, WIDTH * sizeof(unsigned));
}

static void present(void) {
  SDL_RenderClear(renderer);
  SDL_RenderCopy(renderer, texture, NULL, NULL);
  SDL_RenderPresent(renderer);
}

static const char button_map[256] = {
  [ SDL_BUTTON_LEFT   & 0xff ] =  TA_MOUSE_LEFT,
  [ SDL_BUTTON_RIGHT  & 0xff ] =  TA_MOUSE_RIGHT,
  [ SDL_BUTTON_MIDDLE & 0xff ] =  TA_MOUSE_MIDDLE,
};

static const int key_map[256] = {
  [ SDLK_LSHIFT       & 0xff ] = TA_KEY_SHIFT,
  [ SDLK_RSHIFT       & 0xff ] = TA_KEY_SHIFT,
  [ SDLK_LCTRL        & 0xff ] = TA_KEY_CTRL,
  [ SDLK_RCTRL        & 0xff ] = TA_KEY_CTRL,
  [ SDLK_LALT         & 0xff ] = TA_KEY_ALT,
  [ SDLK_RALT         & 0xff ] = TA_KEY_ALT,
  [ SDLK_RETURN       & 0xff ] = TA_KEY_RETURN,
  [ SDLK_BACKSPACE    & 0xff ] = TA_KEY_BACKSPACE,
  [ SDLK_ESCAPE       & 0xff ] = TA_KEY_ESCAPE,
  [ SDLK_TAB          & 0xff ] = TA_KEY_TAB,
  [ SDLK_SPACE        & 0xff ] = TA_KEY_SPACE,
  [ SDLK_LEFT         & 0xff ] = TA_KEY_LEFT,
  [ SDLK_RIGHT        & 0xff ] = TA_KEY_RIGHT,
  [ SDLK_UP           & 0xff ] = TA_KEY_UP,
  [ SDLK_DOWN         & 0xff ] = TA_KEY_DOWN,
  [ SDLK_PAGEUP       & 0xff ] = TA_KEY_PAGE_UP,
  [ SDLK_PAGEDOWN     & 0xff ] = TA_KEY_PAGE_DOWN,
  [ SDLK_HOME         & 0xff ] = TA_KEY_HOME,
  [ SDLK_END          & 0xff ] = TA_KEY_END,
  [ SDLK_DELETE       & 0xff ] = TA_KEY_DELETE,
};

static void handle_event(SDL_Event *event) {
  switch (event->type) {
    case SDL_MOUSEMOTION:
      ta_input_mousemove(context, event->motion.x, event->motion.y);
      break;
    case SDL_MOUSEWHEEL:
      ta_input_scroll(context, 0, event->wheel.y * -30);
      break;
    case SDL_TEXTINPUT:
      ta_input_text(context, event->text.text);
      break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: {
      int button = button_map[event->button.button & 0xff];
      if (button && event->type == SDL_MOUSEBUTTONDOWN) {
        ta_input_mousedown(context, event->button.x, event->button.y, button);
      }
      if (button && event->type == SDL_MOUSEBUTTONUP) {
        ta_input_mouseup(context, event->button.x, event->button.y, button);
      }
      break;
    }
    case SDL_KEYDOWN:
    case SDL_KEYUP: {
      int key = key_map[event->key.keysym.sym & 0xff];
      if (event->type == SDL_KEYDOWN && event->key.keysym.sym == SDLK_F1) {
        show_heatmap = !show_heatmap;
        needs_repaint = 1;
        break;
      }
      if (key && event->type == SDL_KEYDOWN) { ta_input_keydown(context, key); }
      if (key && event->type == SDL_KEYUP) { ta_input_keyup(context, key); }
      break;
    }
    case SDL_WINDOWEVENT:
      if (event->window.event == SDL_WINDOWEVENT_EXPOSED) { needs_repaint = 1; }
      break;
  }
}


int main(int argc, char **argv) {
  int running = 1;
  ta_Backend *backend;
  ta_TextureId atlas;
  (void) argc;
  (void) argv;

  if (SDL_Init(SDL_INIT_VIDEO) != 0) {
    fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
    return 1;
  }
  window = SDL_CreateWindow("taushi",
    SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, WIDTH, HEIGHT, 0);
  renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
  texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
    SDL_TEXTUREACCESS_STREAMING, WIDTH, HEIGHT);

  if (!ta_arena_init(&context_arena, context_memory,
      sizeof(context_memory))) { return 1; }
  context = ta_context_create(&context_arena, NULL);
  if (!context) { fprintf(stderr, "context allocation failed\n"); return 1; }
  context->text_width = text_width;
  context->text_height = text_height;

  if (!ta_cpu_backend_init(&cpu_backend, pixels, WIDTH, HEIGHT, TILE_SIZE,
      tile_storage, (int) (sizeof(tile_storage) / sizeof(tile_storage[0])))) {
    fprintf(stderr, "ta_cpu_backend_init failed\n");
    return 1;
  }
  backend = ta_cpu_backend(&cpu_backend);
  if (!demo_text_create_atlas(backend, &atlas)) {
    fprintf(stderr, "atlas texture creation failed\n");
    return 1;
  }
  demo_text_init(&demo_text, atlas);
  context->text = &demo_text.service;

  while (running) {
    SDL_Event event;
    ta_Frame frame;
    ta_PaintStats stats;
    int painted;
    while (SDL_PollEvent(&event)) {
      if (event.type == SDL_QUIT) { running = 0; }
      handle_event(&event);
    }
    if (!running) { break; }

    {
      double now = SDL_GetTicks() / 1000.0;
      ta_set_time(context, now);
      process_frame(context, WIDTH, HEIGHT);
      ta_get_frame(context, &frame);
      frame.time = now;
    }
    frame.flags = TA_FRAME_ALLOW_SKIP;
    painted = backend->vt->submit(backend, &frame, &stats);
    if (painted < 0) {
      fprintf(stderr, "paint submit failed with status %d\n", painted);
      break;
    }

    if (painted || needs_repaint || show_heatmap) {
      if (show_heatmap) { build_heatmap(); }
      upload();
      present();
      needs_repaint = 0;
    } else if (ta_needs_frame(context)) {
      SDL_Delay(16);
    } else {
      if (SDL_WaitEvent(&event)) {
        if (event.type == SDL_QUIT) { running = 0; }
        else { handle_event(&event); }
      }
    }
  }

  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
