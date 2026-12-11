#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "taushi.h"
#include "taushi_memory.h"
#include "taushi_utf8.h"

#define TEXTBOX_ID 0x12345678u
#define TEXT_RECT ta_rect(10, 40, 120, 20)

static ta_Context *ctx;
static char clipboard[128];
static int clipboard_len;
static int mouse_x;
static int mouse_y;
static int mouse_down;
static int mouse_pressed;
static int mouse_click_count = 1;

static int text_width(ta_Font font, const char *text, int len) {
  (void) font;
  if (len < 0) { len = (int) strlen(text); }
  return (int) ta_utf8_count(text, (size_t) len) * 8;
}

static int text_height(ta_Font font) {
  (void) font;
  return 16;
}

static void clipboard_set(void *user, const char *text, int len) {
  (void) user;
  if (len < 0) { len = 0; }
  if (len > (int) sizeof(clipboard) - 1) {
    len = (int) sizeof(clipboard) - 1;
  }
  memcpy(clipboard, text, (size_t) len);
  clipboard[len] = '\0';
  clipboard_len = len;
}

static int clipboard_get(void *user, char *out, int capacity) {
  int len = clipboard_len;
  (void) user;
  if (capacity <= 0) { return 0; }
  if (len > capacity - 1) { len = capacity - 1; }
  memcpy(out, clipboard, (size_t) len);
  out[len] = '\0';
  return len;
}

static int frame_options_ex(char *buf, int bufsz, const char *input,
  int keys, int options, char decimal_separator)
{
  int res;
  ctx->mouse_pos = ta_vec2(mouse_x, mouse_y);
  ctx->mouse_down = mouse_down;
  ctx->mouse_pressed = mouse_pressed;
  ctx->mouse_click_count = mouse_click_count;
  ta_begin(ctx);
  if (input) { ta_input_text(ctx, input); }
  if (keys) { ta_input_keydown(ctx, keys); }
  res = 0;
  if (ta_begin_window(ctx, "test", ta_rect(0, 0, 200, 120))) {
    res = ta_textbox_raw_ex(ctx, buf, bufsz, TEXTBOX_ID, TEXT_RECT, options,
      decimal_separator);
    ta_end_window(ctx);
  }
  ta_end(ctx);
  mouse_pressed = 0;
  mouse_click_count = 1;
  return res;
}

static int frame_options(char *buf, int bufsz, const char *input, int keys,
  int options)
{
  return frame_options_ex(buf, bufsz, input, keys, options, '.');
}

static int frame(char *buf, int bufsz, const char *input, int keys) {
  return frame_options(buf, bufsz, input, keys, 0);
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
  ctx->clipboard.set_text = clipboard_set;
  ctx->clipboard.get_text = clipboard_get;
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

  /* Mouse click and drag selection, replaced by typing. */
  strcpy(buf, "abcdef");
  mouse_x = 15;
  mouse_y = 45;
  mouse_down = 0;
  mouse_pressed = 0;
  ta_set_focus(ctx, TEXTBOX_ID);
  frame(buf, sizeof(buf), NULL, 0);
  mouse_down = TA_MOUSE_LEFT;
  mouse_pressed = TA_MOUSE_LEFT;
  frame(buf, sizeof(buf), NULL, 0);
  assert(ctx->textbox.cursor == 0);
  assert(ctx->textbox.anchor == 0);
  mouse_x = 39;
  mouse_pressed = 0;
  frame(buf, sizeof(buf), NULL, 0);
  assert(ctx->textbox.anchor == 0);
  assert(ctx->textbox.cursor == 3);
  mouse_down = 0;
  frame(buf, sizeof(buf), NULL, 0);
  assert(ctx->textbox.anchor == 0);
  assert(ctx->textbox.cursor == 3);
  frame(buf, sizeof(buf), "X", 0);
  assert(strcmp(buf, "Xdef") == 0);
  assert(ctx->textbox.cursor == 1);
  assert(ctx->textbox.anchor == 1);

  /* Shift selection and grapheme-safe deletion. */
  strcpy(buf, "abcdef");
  frame(buf, sizeof(buf), NULL, TA_KEY_HOME);
  ctx->key_down |= TA_KEY_SHIFT;
  frame(buf, sizeof(buf), NULL, TA_KEY_RIGHT);
  frame(buf, sizeof(buf), NULL, TA_KEY_RIGHT);
  ctx->key_down &= ~TA_KEY_SHIFT;
  assert(ctx->textbox.anchor == 0);
  assert(ctx->textbox.cursor == 2);
  frame(buf, sizeof(buf), NULL, TA_KEY_BACKSPACE);
  assert(strcmp(buf, "cdef") == 0);
  assert(ctx->textbox.cursor == 0);

  res = frame(buf, 9, NULL, TA_KEY_ESCAPE);
  assert(res == 0);
  assert(ctx->focus == 0);
  assert(ctx->textbox.id == 0);

  /* Clipboard actions use the host callbacks; the core never owns data. */
  ta_set_focus(ctx, TEXTBOX_ID);
  strcpy(buf, "abcdef");
  frame(buf, sizeof(buf), NULL, TA_KEY_HOME);
  ctx->key_down |= TA_KEY_SHIFT;
  frame(buf, sizeof(buf), NULL, TA_KEY_RIGHT);
  frame(buf, sizeof(buf), NULL, TA_KEY_RIGHT);
  frame(buf, sizeof(buf), NULL, TA_KEY_RIGHT);
  ctx->key_down &= ~TA_KEY_SHIFT;
  frame(buf, sizeof(buf), NULL, TA_KEY_COPY);
  assert(strcmp(buf, "abcdef") == 0);
  assert(strcmp(clipboard, "abc") == 0);
  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  frame(buf, sizeof(buf), NULL, TA_KEY_PASTE);
  assert(strcmp(buf, "abcdefabc") == 0);

  frame(buf, sizeof(buf), NULL, TA_KEY_SELECT_ALL);
  frame(buf, sizeof(buf), NULL, TA_KEY_CUT);
  assert(strcmp(buf, "") == 0);
  assert(strcmp(clipboard, "abcdefabc") == 0);
  frame(buf, sizeof(buf), NULL, TA_KEY_PASTE);
  assert(strcmp(buf, "abcdefabc") == 0);

  clipboard_set(NULL, "x\ny", 3);
  frame(buf, sizeof(buf), NULL, TA_KEY_SELECT_ALL);
  frame(buf, sizeof(buf), NULL, TA_KEY_PASTE);
  assert(strcmp(buf, "x y") == 0);

  /* Select all + Backspace/Delete replaces the whole buffer in one step. */
  strcpy(buf, "abcdef");
  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  frame(buf, sizeof(buf), NULL, TA_KEY_SELECT_ALL);
  assert(ctx->textbox.anchor == 0);
  assert(ctx->textbox.cursor == 6);
  frame(buf, sizeof(buf), NULL, TA_KEY_BACKSPACE);
  assert(strcmp(buf, "") == 0);
  strcpy(buf, "abcdef");
  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  frame(buf, sizeof(buf), NULL, TA_KEY_SELECT_ALL);
  frame(buf, sizeof(buf), "Z", 0);
  assert(strcmp(buf, "Z") == 0);
  assert(ctx->textbox.cursor == 1);

  /* Option/Ctrl word motion and deletion. */
  strcpy(buf, "alpha beta gamma");
  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  ctx->key_down |= TA_KEY_ALT;
  frame(buf, sizeof(buf), NULL, TA_KEY_LEFT);
  assert(ctx->textbox.cursor == 11);
  frame(buf, sizeof(buf), NULL, TA_KEY_LEFT);
  assert(ctx->textbox.cursor == 6);
  frame(buf, sizeof(buf), NULL, TA_KEY_RIGHT);
  assert(ctx->textbox.cursor == 10);
  frame(buf, sizeof(buf), NULL, TA_KEY_RIGHT);
  assert(ctx->textbox.cursor == 16);
  ctx->key_down &= ~TA_KEY_ALT;

  strcpy(buf, "alpha beta");
  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  ctx->key_down |= TA_KEY_ALT;
  frame(buf, sizeof(buf), NULL, TA_KEY_BACKSPACE);
  ctx->key_down &= ~TA_KEY_ALT;
  assert(strcmp(buf, "alpha ") == 0);
  assert(ctx->textbox.cursor == 6);

  strcpy(buf, "alpha beta");
  frame(buf, sizeof(buf), NULL, TA_KEY_HOME);
  ctx->key_down |= TA_KEY_ALT;
  frame(buf, sizeof(buf), NULL, TA_KEY_DELETE);
  ctx->key_down &= ~TA_KEY_ALT;
  assert(strcmp(buf, "beta") == 0);
  assert(ctx->textbox.cursor == 0);

  /* Command+Backspace/Delete remove to the line edge on macOS. */
  strcpy(buf, "alpha beta");
  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  ctx->key_down |= TA_KEY_SUPER;
  frame(buf, sizeof(buf), NULL, TA_KEY_BACKSPACE);
  ctx->key_down &= ~TA_KEY_SUPER;
  assert(strcmp(buf, "") == 0);
  strcpy(buf, "alpha beta");
  frame(buf, sizeof(buf), NULL, TA_KEY_HOME);
  ctx->key_down |= TA_KEY_SUPER;
  frame(buf, sizeof(buf), NULL, TA_KEY_DELETE);
  ctx->key_down &= ~TA_KEY_SUPER;
  assert(strcmp(buf, "") == 0);

  /* Ordered edit queue: repeats and text/command order survive one frame. */
  strcpy(buf, "abcd");
  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  ta_input_keydown(ctx, TA_KEY_BACKSPACE);
  ta_input_keydown(ctx, TA_KEY_BACKSPACE);
  frame(buf, sizeof(buf), NULL, 0);
  assert(strcmp(buf, "ab") == 0);

  strcpy(buf, "ab");
  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  ta_input_text(ctx, "X");
  ta_input_keydown(ctx, TA_KEY_BACKSPACE);
  frame(buf, sizeof(buf), NULL, 0);
  assert(strcmp(buf, "ab") == 0);

  strcpy(buf, "ab");
  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  ta_input_keydown(ctx, TA_KEY_BACKSPACE);
  ta_input_text(ctx, "Z");
  frame(buf, sizeof(buf), NULL, 0);
  assert(strcmp(buf, "aZ") == 0);

  /* Native hosts send semantic commands directly, without modifier guesses. */
  strcpy(buf, "alpha beta");
  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  ta_input_edit(ctx, TA_EDIT_DELETE_WORD_BACKWARD);
  frame(buf, sizeof(buf), NULL, 0);
  assert(strcmp(buf, "alpha ") == 0);
  ta_input_edit(ctx, TA_EDIT_MOVE_WORD_LEFT);
  frame(buf, sizeof(buf), NULL, 0);
  assert(ctx->textbox.cursor == 0);

  /* Numeric mode keeps a valid editing string and drops stray characters. */
  strcpy(buf, "12");
  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  frame_options(buf, sizeof(buf), "a3.4.5", 0, TA_OPT_NUMERIC);
  assert(strcmp(buf, "123.45") == 0);
  frame_options(buf, sizeof(buf), "-", 0, TA_OPT_NUMERIC);
  assert(strcmp(buf, "123.45") == 0);
  ctx->textbox.cursor = 0;
  ctx->textbox.anchor = 0;
  frame_options(buf, sizeof(buf), "-", 0, TA_OPT_NUMERIC);
  assert(strcmp(buf, "-123.45") == 0);
  ctx->textbox.cursor = (uint32_t) strlen(buf);
  ctx->textbox.anchor = ctx->textbox.cursor;
  frame_options(buf, sizeof(buf), "6", 0, TA_OPT_NUMERIC);
  frame_options(buf, sizeof(buf), ".", 0, TA_OPT_NUMERIC);
  assert(strcmp(buf, "-123.456") == 0);

  /* A configured locale separator is accepted alongside '.', and paste
  ** sanitization keeps only the first decimal marker. */
  ta_set_focus(ctx, TEXTBOX_ID);
  strcpy(buf, "1,5");
  frame_options_ex(buf, sizeof(buf), NULL, TA_KEY_END, TA_OPT_NUMERIC, ',');
  frame_options_ex(buf, sizeof(buf), "2", 0, TA_OPT_NUMERIC, ',');
  assert(strcmp(buf, "1,52") == 0);
  frame_options_ex(buf, sizeof(buf), ".", 0, TA_OPT_NUMERIC, ',');
  assert(strcmp(buf, "1,52") == 0);
  frame_options_ex(buf, sizeof(buf), NULL, TA_KEY_SELECT_ALL,
    TA_OPT_NUMERIC, ',');
  frame_options_ex(buf, sizeof(buf), "2.5", 0, TA_OPT_NUMERIC, ',');
  assert(strcmp(buf, "2.5") == 0);
  clipboard_set(NULL, "3,4x5,6", 7);
  frame_options_ex(buf, sizeof(buf), NULL, TA_KEY_SELECT_ALL,
    TA_OPT_NUMERIC, ',');
  frame_options_ex(buf, sizeof(buf), NULL, TA_KEY_PASTE, TA_OPT_NUMERIC, ',');
  assert(strcmp(buf, "3,456") == 0);
  clipboard_set(NULL, "1,234.50", 8);
  frame_options(buf, sizeof(buf), NULL, TA_KEY_SELECT_ALL, TA_OPT_NUMERIC);
  frame_options(buf, sizeof(buf), NULL, TA_KEY_PASTE, TA_OPT_NUMERIC);
  assert(strcmp(buf, "1234.50") == 0);

  /* Double-click selects a word; triple-click selects all. */
  strcpy(buf, "alpha beta");
  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  mouse_x = 20;
  mouse_y = 45;
  mouse_down = TA_MOUSE_LEFT;
  mouse_pressed = TA_MOUSE_LEFT;
  mouse_click_count = 2;
  frame(buf, sizeof(buf), NULL, 0);
  assert(ctx->textbox.anchor == 0);
  assert(ctx->textbox.cursor == 5);
  mouse_pressed = TA_MOUSE_LEFT;
  mouse_click_count = 3;
  frame(buf, sizeof(buf), NULL, 0);
  assert(ctx->textbox.anchor == 0);
  assert(ctx->textbox.cursor == 10);
  mouse_down = 0;
  frame(buf, sizeof(buf), NULL, 0);
  assert(ctx->textbox.anchor == 0);
  assert(ctx->textbox.cursor == 10);
  assert(strcmp(buf, "alpha beta") == 0);

  /* Marked text stays out of the caller buffer until committed. */
  strcpy(buf, "ab");
  frame(buf, sizeof(buf), NULL, TA_KEY_END);
  ta_input_composition(ctx, "\xe3\x81\xab", 3);
  frame(buf, sizeof(buf), NULL, 0);
  assert(strcmp(buf, "ab") == 0);
  assert(strcmp(ctx->composition_text, "\xe3\x81\xab") == 0);
  {
    ta_Rect caret;
    assert(ta_textbox_caret_rect(ctx, &caret));
    assert(caret.w == 1 && caret.h > 0);
  }
  ta_input_text(ctx, "\xe6\x97\xa5");
  frame(buf, sizeof(buf), NULL, 0);
  assert(strcmp(buf, "ab\xe6\x97\xa5") == 0);
  assert(ctx->composition_text[0] == '\0');
  ta_input_composition(ctx, "\xe6\x9c\xac", 3);
  ta_input_composition(ctx, "", 0);
  assert(ctx->composition_text[0] == '\0');

  printf("textbox ok: UTF-8 editing, caret, selection, clipboard, IME, keys\n");
  return 0;
}
