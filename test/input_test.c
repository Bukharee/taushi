#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "taushi.h"
#include "taushi_memory.h"
#include "taushi_utf8.h"

static int text_width(ta_Font font, const char *text, int len) {
  (void) font;
  if (len < 0) { len = (int) strlen(text); }
  return len * 6;
}

static int text_height(ta_Font font) {
  (void) font;
  return 16;
}

int main(void) {
  static _Alignas(16) unsigned char memory[1024 * 1024];
  ta_MemoryArena arena;
  ta_Context *ctx;
  char large[400];

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  ctx = ta_context_create(&arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;

  ta_input_text(ctx, "abc");
  assert(strcmp(ctx->input_text, "abc") == 0);
  ta_input_text(ctx, "\xc3\xa9"); /* é */
  assert(strcmp(ctx->input_text, "abc\xc3\xa9") == 0);
  ta_input_text(ctx, "\xf0\x9f\x98\x80"); /* emoji */
  assert(ta_utf8_validate(ctx->input_text, strlen(ctx->input_text)));

  /* Invalid UTF-8 is dropped, not copied byte by byte. */
  ta_input_text(ctx, "\xff");
  assert(strcmp(ctx->input_text, "abc\xc3\xa9\xf0\x9f\x98\x80") == 0);

  /* A multi-byte sequence that does not fit is not split. */
  memset(ctx->input_text, 'a', TA_INPUT_TEXT_CAPACITY - 2);
  ctx->input_text[TA_INPUT_TEXT_CAPACITY - 2] = '\0';
  ta_input_text(ctx, "\xf0\x9f\x98\x80");
  assert(strlen(ctx->input_text) == TA_INPUT_TEXT_CAPACITY - 2);
  assert(ta_utf8_validate(ctx->input_text, strlen(ctx->input_text)));

  memset(large, 'x', sizeof(large));
  large[sizeof(large) - 1] = '\0';
  ctx->input_text[0] = '\0';
  ta_input_text(ctx, large);
  assert(strlen(ctx->input_text) == TA_INPUT_TEXT_CAPACITY - 1);
  assert(ta_utf8_validate(ctx->input_text, strlen(ctx->input_text)));

  ctx->key_pressed = 0;
  ctx->key_down = 0;
  ta_input_keydown(ctx, TA_KEY_COPY);
  assert((ctx->key_pressed & TA_KEY_COPY) != 0);
  assert((ctx->key_down & TA_KEY_COPY) == 0);

  /* A host may draw controls without opening a container first. */
  ta_input_mousemove(ctx, 4, 4);
  assert(ta_mouse_over(ctx, ta_rect(0, 0, 8, 8)));
  assert(!ta_mouse_over(ctx, ta_rect(8, 8, 8, 8)));

  printf("input text ok: capacity=%d\n", TA_INPUT_TEXT_CAPACITY);
  return 0;
}
