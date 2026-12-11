#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "taushi.h"
#include "taushi_memory.h"

static int text_width(ta_Font font, const char *str, int len) {
  (void) font;
  if (len < 0) { len = (int) strlen(str); }
  return len * 8;
}

static int text_height(ta_Font font) {
  (void) font;
  return 16;
}

int main(void) {
  _Alignas(16) unsigned char memory[1024 * 1024];
  _Alignas(16) unsigned char small_memory[4096];
  ta_MemoryArena arena;
  ta_MemoryArena small;
  ta_ContextConfig cfg = { 8, 4, 4, 2 };
  ta_Context *ctx;
  size_t required;
  int i;

  required = ta_context_memory_required(&cfg);
  assert(required > 0 && required <= sizeof(memory));
  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  ctx = ta_context_create(&arena, &cfg);
  assert(ctx);
  assert(!ta_failed(ctx));
  ctx->text_width = text_width;
  ctx->text_height = text_height;

  ta_begin(ctx);
  for (i = 0; i < 20; i++) {
    ta_draw_rect(ctx, ta_rect(i, i, 10, 10), ta_color(255, 0, 0, 255));
  }
  ta_end(ctx);
  assert(ta_failed(ctx));
  assert(ctx->command_count == (int) cfg.command_capacity);
  assert(ctx->display_count <= ctx->display_capacity);

  /* A new frame clears the error flag, but the budget remains enforced. */
  ta_begin(ctx);
  assert(!ta_failed(ctx));
  ta_draw_rect(ctx, ta_rect(0, 0, 4, 4), ta_color(0, 255, 0, 255));
  ta_end(ctx);
  assert(!ta_failed(ctx));

  /* Failed creation must roll the arena back to its previous position. */
  assert(ta_arena_init(&small, small_memory, sizeof(small_memory)));
  {
    size_t before = ta_arena_pos(&small);
    ta_ContextConfig huge = { 4096, 4096, 4096, 64 };
    assert(ta_context_create(&small, &huge) == NULL);
    assert(ta_arena_pos(&small) == before);
  }

  printf("context budget ok: required=%zu default=%zu\n", required,
    ta_context_memory_required(NULL));
  return 0;
}
