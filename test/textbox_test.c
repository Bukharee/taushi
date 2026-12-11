#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "taushi.h"
#include "taushi_memory.h"
#include "taushi_utf8.h"

#define TEXTBOX_ID 0x12345678u
#define TEXT_RECT ta_rect(10, 10, 120, 20)

static ta_Context *ctx;

static int text_width(ta_Font font, const char *text, int len) {
  (void) font;
  if (len < 0) { len = (int) strlen(text); }
  return (int) ta_utf8_count(text, (size_t) len) * 8;
}

static int text_height(ta_Font font) {
  (void) font;
  return 16;
}

static int frame(char *buf, int bufsz, const char *input, int keys) {
  int res;
  ta_begin(ctx);
  if (input) { ta_input_text(ctx, input); }
  ctx->key_pressed |= keys;
  res = ta_textbox_raw(ctx, buf, bufsz, TEXTBOX_ID, TEXT_RECT, 0);
  ta_end(ctx);
  return res;
}

int main(void) {
  static _Alignas(16) unsigned char memory[2 * 1024 * 1024];
  ta_MemoryArena arena;
  char buf[32];
  int res;

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  ctx = ta_context_create(&arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;
  ta_set_focus(ctx, TEXTBOX_ID);

  strcpy(buf, "hello");
  res = frame(buf, sizeof(buf), NULL, 0);
  assert(res == 0);
  assert(strcmp(buf, "hello") == 0);
  assert(ctx->textbox.id == TEXTBOX_ID);
  assert(ctx->textbox.cursor == 5);
  assert(ctx->textbox.anchor == 5);

  frame(buf, sizeof(buf), "!", 0);
  assert(strcmp(buf, "hello!") == 0);
  assert(ctx->textbox.cursor == 6);

  frame(buf, sizeof(buf), NULL, TA_KEY_LEFT);
  assert(ctx->textbox.cursor == 5);
  frame(buf, sizeof(buf), "X", 0);
  assert(strcmp(buf, "helloX!") == 0);
  assert(ctx->textbox.cursor == 6);

  frame(buf, sizeof(buf), NULL, TA_KEY_HOME);
  assert(ctx->textbox.cursor == 0);
  frame(buf, sizeof(buf), "A", 0);
  assert(strcmp(buf, "AhelloX!") == 0);
  assert(ctx->textbox.cursor == 1);

  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  assert(ctx->textbox.cursor == (uint32_t) strlen(buf));
  frame(buf, sizeof(buf), NULL, TA_KEY_BACKSPACE);
  assert(strcmp(buf, "AhelloX") == 0);

  strcpy(buf, "abc");
  frame(buf, sizeof(buf), NULL, TA_KEY_HOME);
  frame(buf, sizeof(buf), NULL, TA_KEY_DELETE);
  assert(strcmp(buf, "bc") == 0);
  assert(ctx->textbox.cursor == 0);
  frame(buf, sizeof(buf), NULL, TA_KEY_RIGHT);
  assert(ctx->textbox.cursor == 1);

  strcpy(buf, "a\xc3\xa9");
  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  assert(ctx->textbox.cursor == 3);
  frame(buf, sizeof(buf), NULL, TA_KEY_LEFT);
  assert(ctx->textbox.cursor == 1);
  frame(buf, sizeof(buf), NULL, TA_KEY_BACKSPACE);
  assert(strcmp(buf, "\xc3\xa9") == 0);
  assert(ctx->textbox.cursor == 0);
  frame(buf, sizeof(buf), NULL, TA_KEY_RIGHT);
  assert(ctx->textbox.cursor == 2);
  frame(buf, sizeof(buf), "\xf0\x9f\x98\x80", 0);
  assert(strcmp(buf, "\xc3\xa9\xf0\x9f\x98\x80") == 0);
  assert(ctx->textbox.cursor == 6);
  assert(ta_utf8_validate(buf, strlen(buf)));

  strcpy(buf, "1234567");
  frame(buf, 9, NULL, TA_KEY_END);
  frame(buf, 9, "8", 0);
  assert(strcmp(buf, "12345678") == 0);
  frame(buf, 9, "9", 0);
  assert(strcmp(buf, "12345678") == 0);
  assert(ctx->textbox.scroll_x >= 0.0f);

  res = frame(buf, 9, NULL, TA_KEY_RETURN);
  assert((res & TA_RES_SUBMIT) != 0);
  assert(ctx->focus == 0);
  assert(ctx->textbox.id == 0);

  ta_set_focus(ctx, TEXTBOX_ID);
  res = frame(buf, 9, NULL, TA_KEY_ESCAPE);
  assert(res == 0);
  assert(ctx->focus == 0);
  assert(ctx->textbox.id == 0);

  printf("textbox ok: UTF-8 editing, caret, keys\n");
  return 0;
}
