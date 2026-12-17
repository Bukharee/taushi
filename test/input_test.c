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

  /* Text and semantic commands share one ordered event queue. */
  ctx->input_text[0] = '\0';
  ctx->edit_event_count = 0;
  ta_input_text(ctx, "a");
  ta_input_edit(ctx, TA_EDIT_BACKSPACE);
  assert(ctx->edit_event_count == 2);
  assert(ctx->edit_events[0].command == TA_EDIT_INSERT_TEXT);
  assert(ctx->edit_events[0].text_offset == 0);
  assert(ctx->edit_events[0].text_length == 1);
  assert(ctx->edit_events[1].command == TA_EDIT_BACKSPACE);

  /* Last-resort key-map hosts get the same semantic commands at the
  ** boundary; the text box never sees an "Alt is down" guess. */
  ctx->key_down = 0;
  ctx->edit_event_count = 0;
  ctx->key_down |= TA_KEY_ALT;
  ta_input_keydown(ctx, TA_KEY_BACKSPACE);
  assert(ctx->edit_event_count == 1);
  assert(ctx->edit_events[0].command == TA_EDIT_DELETE_WORD_BACKWARD);
  ta_input_keyup(ctx, TA_KEY_ALT);
  ctx->key_down = 0;
  ctx->edit_event_count = 0;

  /* Enter is a line-break request at the input boundary. Single-line fields
  ** consume it as a submit; the multi-line editor inserts a newline. */
  ta_input_keydown(ctx, TA_KEY_RETURN);
  assert(ctx->edit_event_count == 1);
  assert(ctx->edit_events[0].command == TA_EDIT_INSERT_NEWLINE);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  ctx->edit_event_count = 0;

  /* Vertical keys are semantic motion, shared by editors and number fields. */
  ta_input_keydown(ctx, TA_KEY_UP);
  assert(ctx->edit_events[0].command == TA_EDIT_MOVE_UP);
  ta_input_keyup(ctx, TA_KEY_UP);
  ta_input_keydown(ctx, TA_KEY_DOWN);
  assert(ctx->edit_events[1].command == TA_EDIT_MOVE_DOWN);
  ta_input_keyup(ctx, TA_KEY_DOWN);
  ta_input_keydown(ctx, TA_KEY_PAGE_UP);
  assert(ctx->edit_events[2].command == TA_EDIT_MOVE_PAGE_UP);
  ta_input_keyup(ctx, TA_KEY_PAGE_UP);
  ta_input_keydown(ctx, TA_KEY_PAGE_DOWN);
  assert(ctx->edit_events[3].command == TA_EDIT_MOVE_PAGE_DOWN);
  ta_input_keyup(ctx, TA_KEY_PAGE_DOWN);
  ctx->edit_event_count = 0;

  /* Cmd/Ctrl+Home/End reach the document edges; plain Home/End stay on the
  ** current line. */
  ctx->key_down |= TA_KEY_SUPER;
  ta_input_keydown(ctx, TA_KEY_HOME);
  assert(ctx->edit_events[0].command == TA_EDIT_MOVE_DOCUMENT_START);
  ta_input_keyup(ctx, TA_KEY_HOME);
  ta_input_keydown(ctx, TA_KEY_END);
  assert(ctx->edit_events[1].command == TA_EDIT_MOVE_DOCUMENT_END);
  ta_input_keyup(ctx, TA_KEY_END);
  ctx->key_down &= ~TA_KEY_SUPER;
  ctx->edit_event_count = 0;
  ctx->key_down = 0;

  /* Undo/redo are semantic commands too. Shift turns an undo request into a
  ** redo, so a host with only Cmd/Ctrl+Z still gets both directions. */
  ta_input_edit(ctx, TA_EDIT_UNDO);
  assert(ctx->edit_event_count == 1);
  assert(ctx->edit_events[0].command == TA_EDIT_UNDO);
  ctx->key_down |= TA_KEY_SHIFT;
  ta_input_edit(ctx, TA_EDIT_UNDO);
  assert(ctx->edit_event_count == 2);
  assert(ctx->edit_events[1].command == TA_EDIT_REDO);
  ta_input_keydown(ctx, TA_KEY_UNDO);
  assert(ctx->edit_event_count == 3);
  assert(ctx->edit_events[2].command == TA_EDIT_REDO);
  ta_input_keyup(ctx, TA_KEY_SHIFT);
  ta_input_keydown(ctx, TA_KEY_UNDO);
  assert(ctx->edit_event_count == 4);
  assert(ctx->edit_events[3].command == TA_EDIT_UNDO);
  ta_input_keydown(ctx, TA_KEY_REDO);
  assert(ctx->edit_event_count == 5);
  assert(ctx->edit_events[4].command == TA_EDIT_REDO);
  ctx->key_down = 0;
  ctx->edit_event_count = 0;

  /* A host may draw controls without opening a container first. */
  ta_input_mousemove(ctx, 4, 4);
  assert(ta_mouse_over(ctx, ta_rect(0, 0, 8, 8)));
  assert(!ta_mouse_over(ctx, ta_rect(8, 8, 8, 8)));

  /* A press that leaves its control is cancelled even when the pointer comes
  ** back before release. Re-entering does not activate the control. */
  {
    ta_Rect control = ta_rect(10, 10, 80, 24);
    ta_input_mousemove(ctx, 20, 20);
    ta_begin(ctx);
    ta_update_control(ctx, 77, control, TA_OPT_FOCUSABLE);
    ta_end(ctx);
    ta_input_mousedown(ctx, 20, 20, TA_MOUSE_LEFT);
    ta_begin(ctx);
    ta_update_control(ctx, 77, control, TA_OPT_FOCUSABLE);
    assert(ta_control_pressed(ctx, 77, control));
    ta_end(ctx);
    ta_input_mousemove(ctx, 200, 200);
    ta_begin(ctx);
    ta_update_control(ctx, 77, control, TA_OPT_FOCUSABLE);
    assert(!ta_control_pressed(ctx, 77, control));
    ta_end(ctx);
    ta_input_mousemove(ctx, 20, 20);
    ta_input_mouseup(ctx, 20, 20, TA_MOUSE_LEFT);
    ta_begin(ctx);
    assert(!ta_control_released(ctx, 77, control));
    ta_update_control(ctx, 77, control, TA_OPT_FOCUSABLE);
    ta_end(ctx);

    /* A clean press and release on the same control still activates. */
    ta_input_mousedown(ctx, 20, 20, TA_MOUSE_LEFT);
    ta_begin(ctx);
    ta_update_control(ctx, 77, control, TA_OPT_FOCUSABLE);
    assert(ta_control_pressed(ctx, 77, control));
    ta_end(ctx);
    ta_input_mouseup(ctx, 20, 20, TA_MOUSE_LEFT);
    ta_begin(ctx);
    assert(ta_control_released(ctx, 77, control));
    ta_update_control(ctx, 77, control, TA_OPT_FOCUSABLE);
    ta_end(ctx);
  }

  /* Disabled controls are not focusable and release focus at frame end. */
  {
    ta_Rect control = ta_rect(10, 10, 80, 24);
    ta_begin(ctx);
    ta_set_focus(ctx, 91);
    ta_update_control(ctx, 91, control, TA_OPT_FOCUSABLE);
    ta_end(ctx);
    assert(ctx->focus == 91);
    ta_begin(ctx);
    ta_update_control(ctx, 91, control, TA_OPT_NOINTERACT);
    ta_end(ctx);
    assert(ctx->focus == 0);
  }

  /* A keydown for a key that is already held is an auto-repeat: it still
  ** reaches the ordered edit queue but does not set key_pressed for controls. */
  ctx->key_down = 0;
  ctx->key_pressed = 0;
  ctx->key_released = 0;
  ctx->edit_event_count = 0;
  ta_begin(ctx);
  ta_input_keydown(ctx, TA_KEY_RETURN);
  assert((ctx->key_pressed & TA_KEY_RETURN) != 0);
  ta_end(ctx);
  ta_begin(ctx);
  ta_input_keydown(ctx, TA_KEY_RETURN);
  assert((ctx->key_pressed & TA_KEY_RETURN) == 0);
  assert((ctx->key_repeat & TA_KEY_RETURN) != 0);
  assert(ctx->edit_event_count == 1);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  ta_end(ctx);
  ta_begin(ctx);
  ta_input_keydown(ctx, TA_KEY_RETURN);
  assert((ctx->key_pressed & TA_KEY_RETURN) != 0);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  ta_end(ctx);
  ctx->edit_event_count = 0;

  /* The hovered control may request a pointer shape; it resets each frame. */
  ta_begin(ctx);
  ta_set_cursor(ctx, TA_CURSOR_HAND);
  assert(ta_get_cursor(ctx) == TA_CURSOR_HAND);
  ta_end(ctx);
  ta_begin(ctx);
  assert(ta_get_cursor(ctx) == TA_CURSOR_DEFAULT);
  ta_end(ctx);

  printf("input text ok: capacity=%d\n", TA_INPUT_TEXT_CAPACITY);
  return 0;
}
