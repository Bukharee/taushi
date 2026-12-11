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
static ta_Context *ctx;
static ta_CpuBackend cpu;
static DemoText text;
static unsigned pixels[WIDTH * HEIGHT];
static ta_CacheTile tile_storage[
  ((WIDTH + TILE_SIZE - 1) / TILE_SIZE) *
  ((HEIGHT + TILE_SIZE - 1) / TILE_SIZE)];

static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *texture;
static int needs_repaint;


static int text_width(ta_Font font, const char *str, int len) {
  (void) font;
  return demo_text_width(str, len);
}

static int text_height(ta_Font font) {
  (void) font;
  return demo_text_height();
}


static void upload(void) {
  SDL_UpdateTexture(texture, NULL, pixels, WIDTH * sizeof(unsigned));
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

static const char key_map[256] = {
  [ SDLK_LSHIFT       & 0xff ] = TA_KEY_SHIFT,
  [ SDLK_RSHIFT       & 0xff ] = TA_KEY_SHIFT,
  [ SDLK_LCTRL        & 0xff ] = TA_KEY_CTRL,
  [ SDLK_RCTRL        & 0xff ] = TA_KEY_CTRL,
  [ SDLK_LALT         & 0xff ] = TA_KEY_ALT,
  [ SDLK_RALT         & 0xff ] = TA_KEY_ALT,
  [ SDLK_RETURN       & 0xff ] = TA_KEY_RETURN,
  [ SDLK_BACKSPACE    & 0xff ] = TA_KEY_BACKSPACE,
};

static void handle_event(SDL_Event *e) {
  switch (e->type) {
    case SDL_MOUSEMOTION:
      ta_input_mousemove(ctx, e->motion.x, e->motion.y);
      break;
    case SDL_MOUSEWHEEL:
      ta_input_scroll(ctx, 0, e->wheel.y * -30);
      break;
    case SDL_TEXTINPUT:
      ta_input_text(ctx, e->text.text);
      break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: {
      int b = button_map[e->button.button & 0xff];
      if (b && e->type == SDL_MOUSEBUTTONDOWN) {
        ta_input_mousedown(ctx, e->button.x, e->button.y, b);
      }
      if (b && e->type == SDL_MOUSEBUTTONUP) {
        ta_input_mouseup(ctx, e->button.x, e->button.y, b);
      }
      break;
    }
    case SDL_KEYDOWN:
    case SDL_KEYUP: {
      int c = key_map[e->key.keysym.sym & 0xff];
      if (c && e->type == SDL_KEYDOWN) { ta_input_keydown(ctx, c); }
      if (c && e->type == SDL_KEYUP) { ta_input_keyup(ctx, c); }
      break;
    }
    case SDL_WINDOWEVENT:
      if (e->window.event == SDL_WINDOWEVENT_EXPOSED) { needs_repaint = 1; }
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
  ctx = ta_context_create(&context_arena, NULL);
  if (!ctx) { fprintf(stderr, "context allocation failed\n"); return 1; }
  ctx->text_width = text_width;
  ctx->text_height = text_height;

  if (!ta_cpu_backend_init(&cpu, pixels, WIDTH, HEIGHT, TILE_SIZE,
      tile_storage, (int) (sizeof(tile_storage) / sizeof(tile_storage[0])))) {
    fprintf(stderr, "ta_cpu_backend_init failed\n");
    return 1;
  }
  backend = ta_cpu_backend(&cpu);
  if (!demo_text_create_atlas(backend, &atlas)) {
    fprintf(stderr, "atlas texture creation failed\n");
    return 1;
  }
  demo_text_init(&text, atlas);
  ctx->text = &text.service;

  while (running) {
    SDL_Event e;
    ta_Frame frame;
    ta_PaintStats stats;
    int painted;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_QUIT) { running = 0; }
      handle_event(&e);
    }
    if (!running) { break; }

    process_frame(ctx, WIDTH, HEIGHT);
    ta_get_frame(ctx, &frame);
    frame.time = SDL_GetTicks() / 1000.0;
    frame.flags = TA_FRAME_ALLOW_SKIP;
    painted = backend->vt->submit(backend, &frame, &stats);

    if (painted) {
      upload();
      present();
      needs_repaint = 0;
    } else if (needs_repaint) {
      upload();
      present();
      needs_repaint = 0;
    } else {
      if (SDL_WaitEvent(&e)) {
        if (e.type == SDL_QUIT) { running = 0; }
        else { handle_event(&e); }
      }
    }
  }

  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
