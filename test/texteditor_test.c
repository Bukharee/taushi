#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "taushi.h"
#include "taushi_memory.h"
#include "taushi_utf8.h"

#define EDITOR_ID 0x23456789u
#define SINGLE_LINE_ID 0x2345678au
#define EDITOR_RECT ta_rect(10, 40, 120, 80)
#define SINGLE_LINE_RECT ta_rect(10, 130, 120, 20)

static ta_Context *ctx;
static ta_TextEditorState editor;
static char clipboard[128];
static int clipboard_length;

static void clipboard_set(void *user, const char *text, int length) {
  (void) user;
  if (length < 0) { length = 0; }
  if (length > (int) sizeof(clipboard) - 1) {
    length = (int) sizeof(clipboard) - 1;
  }
  memcpy(clipboard, text, (size_t) length);
  clipboard[length] = '\0';
  clipboard_length = length;
}

static int clipboard_get(void *user, char *output, int capacity) {
  int length = clipboard_length;
  (void) user;
  if (capacity <= 0) { return 0; }
  if (length > capacity - 1) { length = capacity - 1; }
  memcpy(output, clipboard, (size_t) length);
  output[length] = '\0';
  return length;
}

static int text_width(ta_Font font, const char *text, int length) {
  (void) font;
  if (length < 0) { length = (int) strlen(text); }
  return (int) ta_utf8_count(text, (size_t) length) * 8;
}

static int text_height(ta_Font font) {
  (void) font;
  return 16;
}

static int draw_frame(char *buffer, int capacity, int options) {
  int result = 0;
  ta_begin(ctx);
  if (ta_begin_window(ctx, "test", ta_rect(0, 0, 200, 160))) {
    result = ta_text_editor_ex(ctx, buffer, capacity, &editor, EDITOR_ID,
      EDITOR_RECT, options);
    ta_end_window(ctx);
  }
  ta_end(ctx);
  return result;
}

static int input_frame(char *buffer, int capacity, const char *input,
  int key, ta_EditCommand command)
{
  int result = 0;
  ta_begin(ctx);
  if (input) { ta_input_text(ctx, input); }
  if (key) { ta_input_keydown(ctx, key); }
  if (command) { ta_input_edit(ctx, command); }
  if (key) { ta_input_keyup(ctx, key); }
  if (ta_begin_window(ctx, "test", ta_rect(0, 0, 200, 160))) {
    result = ta_text_editor_ex(ctx, buffer, capacity, &editor, EDITOR_ID,
      EDITOR_RECT, 0);
    ta_end_window(ctx);
  }
  ta_end(ctx);
  return result;
}

static int mouse_frame(char *buffer, int capacity, int x, int y, int down,
  int pressed, int click_count)
{
  int result = 0;
  ctx->mouse_pos = ta_vec2(x, y);
  ctx->mouse_down = down;
  ctx->mouse_pressed = pressed;
  ctx->mouse_click_count = click_count;
  ta_begin(ctx);
  if (ta_begin_window(ctx, "test", ta_rect(0, 0, 200, 160))) {
    result = ta_text_editor_ex(ctx, buffer, capacity, &editor, EDITOR_ID,
      EDITOR_RECT, 0);
    ta_end_window(ctx);
  }
  ta_end(ctx);
  ctx->mouse_pressed = 0;
  ctx->mouse_click_count = 1;
  return result;
}

static int mixed_frame(char *buffer, int capacity, char *single,
  int single_capacity, const char *input, int key, ta_EditCommand command)
{
  int result = 0;
  ta_begin(ctx);
  if (input) { ta_input_text(ctx, input); }
  if (key) { ta_input_keydown(ctx, key); }
  if (command) { ta_input_edit(ctx, command); }
  if (key) { ta_input_keyup(ctx, key); }
  if (ta_begin_window(ctx, "test", ta_rect(0, 0, 200, 160))) {
    result = ta_text_editor_ex(ctx, buffer, capacity, &editor, EDITOR_ID,
      EDITOR_RECT, 0);
    result |= ta_textbox_raw(ctx, single, single_capacity, SINGLE_LINE_ID,
      SINGLE_LINE_RECT, 0);
    ta_end_window(ctx);
  }
  ta_end(ctx);
  return result;
}

static void reset_editor(char *buffer, int capacity, const char *text) {
  ta_set_focus(ctx, 0);
  draw_frame(buffer, capacity, 0);
  memset(&editor, 0, sizeof(editor));
  snprintf(buffer, (size_t) capacity, "%s", text);
  ta_set_focus(ctx, EDITOR_ID);
  draw_frame(buffer, capacity, 0);
  assert(editor.id == EDITOR_ID);
  assert(editor.history.entry_count == 0);
}

int main(void) {
  static _Alignas(16) unsigned char memory[2 * 1024 * 1024];
  ta_MemoryArena arena;
  char buffer[256];
  size_t arena_position;
  ta_Rect caret;
  const ta_AccessibilityNode *node;

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  ctx = ta_context_create(&arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;
  ctx->clipboard.set_text = clipboard_set;
  ctx->clipboard.get_text = clipboard_get;
  arena_position = ta_arena_pos(&arena);

  /* Newlines produce one visual line each, including an empty last line for a
  ** trailing newline. */
  reset_editor(buffer, sizeof(buffer), "one\ntwo\nthree");
  assert(editor.line_count == 3);
  assert(editor.lines[0].start == 0 && editor.lines[0].end == 3);
  assert(editor.lines[1].start == 4 && editor.lines[1].end == 7);
  assert(editor.lines[2].start == 8 && editor.lines[2].end == 13);
  assert(editor.lines[0].ends_paragraph);
  assert(editor.lines[2].ends_paragraph);
  assert(editor.lines[0].width == 24);
  assert(editor.cursor == 13);
  assert(editor.anchor == 13);

  /* The caret is placed at the active visual line. */
  editor.cursor = 0;
  editor.anchor = 0;
  draw_frame(buffer, sizeof(buffer), 0);
  assert(ta_textbox_caret_rect(ctx, &caret));
  assert(caret.x == 15);
  assert(caret.y == 45);
  assert(caret.w == 1);
  assert(caret.h == 16);
  editor.cursor = 4;
  editor.anchor = 4;
  draw_frame(buffer, sizeof(buffer), 0);
  assert(ta_textbox_caret_rect(ctx, &caret));
  assert(caret.x == 15);
  assert(caret.y == 61);

  /* Long paragraphs wrap at spaces, and a word longer than the field hard
  ** wraps at a grapheme boundary. */
  reset_editor(buffer, sizeof(buffer), "alpha beta gamma delta");
  assert(editor.line_count == 2);
  assert(editor.lines[0].start == 0);
  assert(editor.lines[0].end == 11);
  assert(editor.lines[1].start == 11);
  assert(editor.lines[1].end == 22);

  reset_editor(buffer, sizeof(buffer), "abcdefghijklmnopqrstuvwxyz");
  assert(editor.line_count == 2);
  assert(editor.lines[0].end == 13);
  assert(editor.lines[1].start == 13);
  assert(editor.lines[1].end == 26);

  reset_editor(buffer, sizeof(buffer), "");
  assert(editor.line_count == 1);
  assert(editor.lines[0].start == 0);
  assert(editor.lines[0].end == 0);
  assert(editor.cursor == 0);

  /* Selection is exposed as a text-field state; the registry has no range
  ** field, so the boolean records that a selection exists. */
  reset_editor(buffer, sizeof(buffer), "one\ntwo");
  editor.anchor = 2;
  editor.cursor = 5;
  draw_frame(buffer, sizeof(buffer), 0);
  node = ta_accessibility_find_node(ctx, EDITOR_ID);
  assert(node);
  assert(node->role == TA_ACCESSIBILITY_ROLE_MULTILINE_TEXT_FIELD);
  assert(strcmp(node->value, "one\ntwo") == 0);
  assert(node->is_focused);
  assert(node->is_selected);
  assert(node->has_text_selection);
  assert(node->text_caret == 5);
  assert(node->text_selection_start == 2 && node->text_selection_end == 5);

  /* Disabled editors draw no caret and report the disabled state. */
  editor.anchor = editor.cursor;
  ta_set_focus(ctx, 0);
  draw_frame(buffer, sizeof(buffer), TA_OPT_NOINTERACT | TA_OPT_NOFRAME);
  node = ta_accessibility_find_node(ctx, EDITOR_ID);
  assert(node);
  assert(node->is_disabled);

  /* Read-only editors stay focusable and copyable but refuse edits. */
  reset_editor(buffer, sizeof(buffer), "read only");
  editor.anchor = 0;
  editor.cursor = 4;
  ta_set_focus(ctx, EDITOR_ID);
  draw_frame(buffer, sizeof(buffer), TA_OPT_READ_ONLY);
  ta_input_text(ctx, "XX");
  draw_frame(buffer, sizeof(buffer), TA_OPT_READ_ONLY);
  assert(strcmp(buffer, "read only") == 0);
  ta_input_keydown(ctx, TA_KEY_BACKSPACE);
  draw_frame(buffer, sizeof(buffer), TA_OPT_READ_ONLY);
  ta_input_keyup(ctx, TA_KEY_BACKSPACE);
  assert(strcmp(buffer, "read only") == 0);
  node = ta_accessibility_find_node(ctx, EDITOR_ID);
  assert(node && node->is_read_only);
  ta_input_keydown(ctx, TA_KEY_COPY);
  draw_frame(buffer, sizeof(buffer), TA_OPT_READ_ONLY);
  ta_input_keyup(ctx, TA_KEY_COPY);
  assert(clipboard_length == 4 && strncmp(clipboard, "read", 4) == 0);
  assert(strcmp(buffer, "read only") == 0);

  /* Typing inserts at the caret and Enter inserts a real line break. */
  reset_editor(buffer, sizeof(buffer), "");
  assert(editor.cursor == 0);
  input_frame(buffer, sizeof(buffer), "hello", 0, 0);
  assert(strcmp(buffer, "hello") == 0);
  assert(editor.cursor == 5);
  assert(editor.anchor == 5);
  assert(editor.line_count == 1);
  input_frame(buffer, sizeof(buffer), NULL, TA_KEY_RETURN, 0);
  assert(strcmp(buffer, "hello\n") == 0);
  assert(editor.cursor == 6);
  assert(editor.line_count == 2);
  input_frame(buffer, sizeof(buffer), "world", 0, 0);
  assert(strcmp(buffer, "hello\nworld") == 0);
  assert(editor.cursor == 11);
  assert(editor.line_count == 2);
  assert(editor.lines[1].start == 6);
  assert(editor.lines[1].end == 11);

  /* A newline in the middle splits the line without moving the other bytes. */
  editor.cursor = 2;
  editor.anchor = 2;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_INSERT_NEWLINE);
  assert(strcmp(buffer, "he\nllo\nworld") == 0);
  assert(editor.cursor == 3);
  assert(editor.line_count == 3);

  /* Typing over a selection replaces it as one edit. */
  editor.anchor = 0;
  editor.cursor = 2;
  input_frame(buffer, sizeof(buffer), "X", 0, 0);
  assert(strcmp(buffer, "X\nllo\nworld") == 0);
  assert(editor.cursor == 1);
  assert(editor.anchor == 1);
  assert(editor.history.entry_count > 0);

  /* Backspace at a line start and Delete at a line end remove the newline and
  ** join the lines. */
  reset_editor(buffer, sizeof(buffer), "one\ntwo");
  editor.cursor = 4;
  editor.anchor = 4;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_BACKSPACE);
  assert(strcmp(buffer, "onetwo") == 0);
  assert(editor.cursor == 3);
  assert(editor.line_count == 1);

  reset_editor(buffer, sizeof(buffer), "one\ntwo");
  editor.cursor = 3;
  editor.anchor = 3;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_DELETE);
  assert(strcmp(buffer, "onetwo") == 0);
  assert(editor.cursor == 3);

  /* Word and line deletion stay inside the logical line; a word delete at the
  ** line start joins the previous line without taking its last word. */
  reset_editor(buffer, sizeof(buffer), "alpha beta\ngamma delta");
  editor.cursor = (uint32_t) strlen(buffer);
  editor.anchor = editor.cursor;
  input_frame(buffer, sizeof(buffer), NULL, 0,
    TA_EDIT_DELETE_WORD_BACKWARD);
  assert(strcmp(buffer, "alpha beta\ngamma ") == 0);
  editor.cursor = 11;
  editor.anchor = 11;
  input_frame(buffer, sizeof(buffer), NULL, 0,
    TA_EDIT_DELETE_WORD_BACKWARD);
  assert(strcmp(buffer, "alpha betagamma ") == 0);

  reset_editor(buffer, sizeof(buffer), "alpha beta\ngamma");
  editor.cursor = 6;
  editor.anchor = 6;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_DELETE_WORD_FORWARD);
  assert(strcmp(buffer, "alpha \ngamma") == 0);
  assert(editor.cursor == 6);

  reset_editor(buffer, sizeof(buffer), "alpha beta");
  editor.cursor = 6;
  editor.anchor = 6;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_DELETE_TO_LINE_START);
  assert(strcmp(buffer, "beta") == 0);
  assert(editor.cursor == 0);

  reset_editor(buffer, sizeof(buffer), "alpha beta");
  editor.cursor = 5;
  editor.anchor = 5;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_DELETE_TO_LINE_END);
  assert(strcmp(buffer, "alpha") == 0);
  assert(editor.cursor == 5);

  /* A selection spanning lines is removed as one range. */
  reset_editor(buffer, sizeof(buffer), "one\ntwo");
  editor.anchor = 1;
  editor.cursor = 6;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_BACKSPACE);
  assert(strcmp(buffer, "oo") == 0);
  assert(editor.cursor == 1);
  assert(editor.anchor == 1);

  /* Up and Down keep the caret's pixel column while crossing short lines. */
  reset_editor(buffer, sizeof(buffer), "ab\ncd\nef");
  editor.cursor = 7;
  editor.anchor = 7;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_UP);
  assert(editor.cursor == 4);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_UP);
  assert(editor.cursor == 1);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_UP);
  assert(editor.cursor == 0);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_DOWN);
  assert(editor.cursor == 4);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_DOWN);
  assert(editor.cursor == 7);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_DOWN);
  assert(editor.cursor == 8);

  /* Vertical motion follows visual lines through a wrapped paragraph. */
  reset_editor(buffer, sizeof(buffer), "abcdefghijklmnopqrstuvwxyz");
  assert(editor.line_count == 2);
  editor.cursor = 0;
  editor.anchor = 0;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_DOWN);
  assert(editor.cursor == 13);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_DOWN);
  assert(editor.cursor == 26);

  /* At a soft-wrap boundary the caret keeps line affinity: moving down from
  ** the end of one visual line lands on the next, not the one after it. */
  reset_editor(buffer, sizeof(buffer),
    "abcdefghijklmnopqrstuvwxyz0123456789ABCD");
  assert(editor.line_count == 4);
  editor.cursor = 13;
  editor.anchor = 13;
  editor.prefer_next_line = 0;
  editor.has_goal_column = 0;
  draw_frame(buffer, sizeof(buffer), 0);
  assert(ta_textbox_caret_rect(ctx, &caret));
  assert(caret.y == 45);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_DOWN);
  assert(editor.cursor == 26);
  draw_frame(buffer, sizeof(buffer), 0);
  assert(ta_textbox_caret_rect(ctx, &caret));
  assert(caret.y == 61);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_DOWN);
  assert(editor.cursor == 39);
  draw_frame(buffer, sizeof(buffer), 0);
  assert(ta_textbox_caret_rect(ctx, &caret));
  assert(caret.y == 77);

  /* A click at the start of the next visual line keeps the next-line
  ** affinity; a click at the right edge stays on the line that was clicked. */
  mouse_frame(buffer, sizeof(buffer), 15, 61, TA_MOUSE_LEFT,
    TA_MOUSE_LEFT, 1);
  assert(editor.cursor == 13);
  draw_frame(buffer, sizeof(buffer), 0);
  assert(ta_textbox_caret_rect(ctx, &caret));
  assert(caret.y == 61);
  mouse_frame(buffer, sizeof(buffer), 124, 45, TA_MOUSE_LEFT,
    TA_MOUSE_LEFT, 1);
  assert(editor.cursor == 13);
  draw_frame(buffer, sizeof(buffer), 0);
  assert(ta_textbox_caret_rect(ctx, &caret));
  assert(caret.y == 45);

  /* Home and End are logical line edges; the modifier reaches the document. */
  reset_editor(buffer, sizeof(buffer), "ab\ncd\nef");
  editor.cursor = 4;
  editor.anchor = 4;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_LINE_START);
  assert(editor.cursor == 3);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_LINE_END);
  assert(editor.cursor == 5);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_DOCUMENT_START);
  assert(editor.cursor == 0);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_DOCUMENT_END);
  assert(editor.cursor == 8);

  /* Shift extends the selection; a plain arrow collapses to the active edge. */
  editor.cursor = 0;
  editor.anchor = 0;
  ctx->key_down |= TA_KEY_SHIFT;
  input_frame(buffer, sizeof(buffer), NULL, TA_KEY_RIGHT, 0);
  input_frame(buffer, sizeof(buffer), NULL, TA_KEY_RIGHT, 0);
  assert(editor.anchor == 0);
  assert(editor.cursor == 2);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_DOWN);
  assert(editor.anchor == 0);
  assert(editor.cursor == 5);
  ctx->key_down &= ~TA_KEY_SHIFT;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_RIGHT);
  assert(editor.anchor == 5);
  assert(editor.cursor == 5);

  /* Shift+Home/End keep the anchor while moving to the line edges. */
  reset_editor(buffer, sizeof(buffer), "ab\ncd");
  editor.cursor = 4;
  editor.anchor = 4;
  ctx->key_down |= TA_KEY_SHIFT;
  input_frame(buffer, sizeof(buffer), NULL, TA_KEY_HOME, 0);
  assert(editor.anchor == 4);
  assert(editor.cursor == 3);
  input_frame(buffer, sizeof(buffer), NULL, TA_KEY_END, 0);
  assert(editor.anchor == 4);
  assert(editor.cursor == 5);
  ctx->key_down &= ~TA_KEY_SHIFT;

  /* A selection spanning lines emits one highlight per touched line. */
  reset_editor(buffer, sizeof(buffer), "one\ntwo");
  editor.anchor = 1;
  editor.cursor = 6;
  draw_frame(buffer, sizeof(buffer), 0);
  {
    int command_index;
    int selection_rectangles = 0;
    ta_Color selection = ctx->style->colors[TA_COLOR_SELECTION];
    for (command_index = 0; command_index < ctx->display_count;
        command_index++) {
      const ta_GpuCommand *command = &ctx->display[command_index];
      if (command->type == TA_GPU_RECT && command->color.r == selection.r &&
          command->color.g == selection.g && command->color.b == selection.b &&
          command->color.a == selection.a) {
        selection_rectangles++;
      }
    }
    assert(selection_rectangles >= 2);
  }

  /* Cmd/Ctrl+Home and Cmd/Ctrl+End reach the document through the key map. */
  reset_editor(buffer, sizeof(buffer), "ab\ncd");
  editor.cursor = 4;
  editor.anchor = 4;
  input_frame(buffer, sizeof(buffer), NULL, TA_KEY_HOME, 0);
  assert(editor.cursor == 3);
  ctx->key_down |= TA_KEY_SUPER;
  input_frame(buffer, sizeof(buffer), NULL, TA_KEY_END, 0);
  ctx->key_down &= ~TA_KEY_SUPER;
  assert(editor.cursor == 5);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_SELECT_ALL);
  assert(editor.anchor == 0);
  assert(editor.cursor == 5);

  /* Page Up/Down move by a viewport's worth of lines and reveal the caret. */
  reset_editor(buffer, sizeof(buffer),
    "00\n01\n02\n03\n04\n05\n06\n07\n08\n09");
  assert(editor.line_count == 10);
  editor.cursor = (uint32_t) strlen(buffer);
  editor.anchor = editor.cursor;
  editor.scroll_y = 0.0f;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_PAGE_UP);
  assert(editor.cursor == 20);
  assert(editor.scroll_y > 0.0f);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_PAGE_DOWN);
  assert(editor.cursor == 29);
  assert(editor.scroll_y == 90.0f);

  /* The wheel scrolls away from the caret without snapping back. A later
  ** caret move reveals the caret again at the new scroll position. */
  ctx->mouse_pos = ta_vec2(15, 65);
  ta_input_scroll(ctx, 0, -32);
  draw_frame(buffer, sizeof(buffer), 0);
  assert(editor.scroll_y == 58.0f);
  assert(editor.cursor == 29);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_MOVE_UP);
  assert(editor.cursor == 26);
  assert(editor.scroll_y == 74.0f);
  assert(ta_textbox_caret_rect(ctx, &caret));
  assert(caret.y >= 45);
  assert(caret.y + caret.h <= 115);
  ta_input_scroll(ctx, 0, 1000);
  draw_frame(buffer, sizeof(buffer), 0);
  assert(editor.scroll_y == 90.0f);

  /* A programmatic caret move outside the event queue still reveals it. */
  editor.cursor = 0;
  editor.anchor = 0;
  draw_frame(buffer, sizeof(buffer), 0);
  assert(editor.scroll_y == 0.0f);

  /* Click focus positions the caret by visual line and column. */
  reset_editor(buffer, sizeof(buffer), "one\ntwo\nthree");
  ta_set_focus(ctx, 0);
  draw_frame(buffer, sizeof(buffer), 0);
  assert(ctx->focus == 0);
  mouse_frame(buffer, sizeof(buffer), 15, 45, TA_MOUSE_LEFT,
    TA_MOUSE_LEFT, 1);
  assert(ctx->focus == EDITOR_ID);
  assert(editor.cursor == 0);
  assert(editor.anchor == 0);
  mouse_frame(buffer, sizeof(buffer), 15, 65, TA_MOUSE_LEFT,
    TA_MOUSE_LEFT, 1);
  assert(editor.cursor == 4);
  mouse_frame(buffer, sizeof(buffer), 23, 65, TA_MOUSE_LEFT,
    TA_MOUSE_LEFT, 1);
  assert(editor.cursor == 5);

  /* Drag extends from the press anchor across lines. */
  mouse_frame(buffer, sizeof(buffer), 15, 45, TA_MOUSE_LEFT,
    TA_MOUSE_LEFT, 1);
  assert(editor.cursor == 0);
  assert(editor.anchor == 0);
  assert(editor.dragging);
  mouse_frame(buffer, sizeof(buffer), 23, 65, TA_MOUSE_LEFT, 0, 1);
  assert(editor.cursor == 5);
  assert(editor.anchor == 0);
  mouse_frame(buffer, sizeof(buffer), 23, 65, 0, 0, 1);
  assert(!editor.dragging);
  assert(editor.cursor == 5);
  assert(editor.anchor == 0);

  /* Double-click selects a word; triple-click selects the document. */
  mouse_frame(buffer, sizeof(buffer), 23, 45, TA_MOUSE_LEFT,
    TA_MOUSE_LEFT, 2);
  assert(editor.anchor == 0);
  assert(editor.cursor == 3);
  mouse_frame(buffer, sizeof(buffer), 23, 45, TA_MOUSE_LEFT,
    TA_MOUSE_LEFT, 3);
  assert(editor.anchor == 0);
  assert(editor.cursor == 13);

  /* Shift-click extends the existing selection instead of replacing it. */
  editor.anchor = 0;
  editor.cursor = 0;
  ctx->key_down |= TA_KEY_SHIFT;
  mouse_frame(buffer, sizeof(buffer), 15, 65, TA_MOUSE_LEFT,
    TA_MOUSE_LEFT, 1);
  ctx->key_down &= ~TA_KEY_SHIFT;
  assert(editor.anchor == 0);
  assert(editor.cursor == 4);
  mouse_frame(buffer, sizeof(buffer), 15, 65, 0, 0, 1);

  /* Copy, cut and paste move UTF-8 bytes through the host clipboard. */
  reset_editor(buffer, sizeof(buffer), "abcdef");
  editor.anchor = 2;
  editor.cursor = 4;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_COPY);
  assert(strcmp(clipboard, "cd") == 0);
  assert(strcmp(buffer, "abcdef") == 0);
  editor.anchor = 1;
  editor.cursor = 5;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_PASTE);
  assert(strcmp(buffer, "acdf") == 0);
  assert(editor.cursor == 3);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_UNDO);
  assert(strcmp(buffer, "abcdef") == 0);
  assert(editor.anchor == 1);
  assert(editor.cursor == 5);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_REDO);
  assert(strcmp(buffer, "acdf") == 0);

  reset_editor(buffer, sizeof(buffer), "one\ntwo");
  editor.anchor = 0;
  editor.cursor = 4;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_CUT);
  assert(strcmp(clipboard, "one\n") == 0);
  assert(strcmp(buffer, "two") == 0);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_UNDO);
  assert(strcmp(buffer, "one\ntwo") == 0);
  assert(editor.anchor == 0);
  assert(editor.cursor == 4);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_REDO);
  assert(strcmp(buffer, "two") == 0);

  /* CRLF and lone CR paste as LF line breaks. Text events and accessibility
  ** value replacement use the same normalization. */
  clipboard_set(NULL, "x\r\ny\rz", 6);
  reset_editor(buffer, sizeof(buffer), "");
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_PASTE);
  assert(strcmp(buffer, "x\ny\nz") == 0);
  assert(editor.line_count == 3);
  assert(editor.cursor == 5);

  reset_editor(buffer, sizeof(buffer), "");
  input_frame(buffer, sizeof(buffer), "a\r\nb", 0, 0);
  assert(strcmp(buffer, "a\nb") == 0);
  assert(editor.line_count == 2);

  /* Undo/redo walk typing, newline and deletion steps in order. */
  reset_editor(buffer, sizeof(buffer), "");
  input_frame(buffer, sizeof(buffer), "ab", 0, 0);
  input_frame(buffer, sizeof(buffer), NULL, TA_KEY_RETURN, 0);
  input_frame(buffer, sizeof(buffer), "cd", 0, 0);
  assert(strcmp(buffer, "ab\ncd") == 0);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_UNDO);
  assert(strcmp(buffer, "ab\n") == 0);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_UNDO);
  assert(strcmp(buffer, "ab") == 0);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_UNDO);
  assert(strcmp(buffer, "") == 0);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_REDO);
  assert(strcmp(buffer, "ab") == 0);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_REDO);
  assert(strcmp(buffer, "ab\n") == 0);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_REDO);
  assert(strcmp(buffer, "ab\ncd") == 0);

  reset_editor(buffer, sizeof(buffer), "one\ntwo");
  editor.cursor = 4;
  editor.anchor = 4;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_BACKSPACE);
  assert(strcmp(buffer, "onetwo") == 0);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_UNDO);
  assert(strcmp(buffer, "one\ntwo") == 0);
  assert(editor.cursor == 4);

  /* Multi-byte graphemes round-trip through the byte history. */
  reset_editor(buffer, sizeof(buffer), "a\xc3\xa9");
  editor.cursor = 3;
  editor.anchor = 3;
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_BACKSPACE);
  assert(strcmp(buffer, "a") == 0);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_UNDO);
  assert(strcmp(buffer, "a\xc3\xa9") == 0);
  assert(editor.cursor == 3);
  assert(ta_utf8_validate(buffer, strlen(buffer)));

  /* A new edit after undo discards the redo suffix. */
  reset_editor(buffer, sizeof(buffer), "");
  input_frame(buffer, sizeof(buffer), "a", 0, 0);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_UNDO);
  assert(strcmp(buffer, "") == 0);
  input_frame(buffer, sizeof(buffer), "b", 0, 0);
  assert(strcmp(buffer, "b") == 0);
  input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_REDO);
  assert(strcmp(buffer, "b") == 0);

  /* IME marked text draws at the caret, stays out of the buffer until commit,
  ** and moves the caret rect used by the native candidate window. */
  reset_editor(buffer, sizeof(buffer), "");
  input_frame(buffer, sizeof(buffer), "ab", 0, 0);
  ta_input_composition(ctx, "\xe3\x81\xab", 3);
  draw_frame(buffer, sizeof(buffer), 0);
  assert(strcmp(buffer, "ab") == 0);
  assert(strcmp(ctx->composition_text, "\xe3\x81\xab") == 0);
  assert(ta_textbox_caret_rect(ctx, &caret));
  assert(caret.x == 39);
  assert(caret.y == 45);
  ta_input_composition(ctx, "abc", 100);
  draw_frame(buffer, sizeof(buffer), 0);
  assert(ta_textbox_caret_rect(ctx, &caret));
  assert(caret.x <= 125);
  ta_input_text(ctx, "\xe6\x97\xa5");
  draw_frame(buffer, sizeof(buffer), 0);
  assert(strcmp(buffer, "ab\xe6\x97\xa5") == 0);
  assert(ctx->composition_text[0] == '\0');
  assert(editor.cursor == 5);
  assert(ta_utf8_validate(buffer, strlen(buffer)));

  /* Leaving the editor cancels any composition that was still marked. */
  ta_input_composition(ctx, "mark", 4);
  draw_frame(buffer, sizeof(buffer), 0);
  assert(strcmp(ctx->composition_text, "mark") == 0);
  ta_set_focus(ctx, 0);
  draw_frame(buffer, sizeof(buffer), 0);
  assert(ctx->composition_text[0] == '\0');

  /* Capacity exhaustion drops input at a code-point boundary instead of
  ** overrunning the buffer, and a full buffer cannot accept a newline. */
  {
    char small[8];
    reset_editor(small, sizeof(small), "");
    input_frame(small, sizeof(small), "abcdefghij", 0, 0);
    assert(strcmp(small, "abcdefg") == 0);
    assert(editor.cursor == 7);
    input_frame(small, sizeof(small), NULL, TA_KEY_RETURN, 0);
    assert(strcmp(small, "abcdefg") == 0);
    assert(ctx->focus == EDITOR_ID);
    input_frame(small, sizeof(small), "Z", 0, 0);
    assert(strcmp(small, "abcdefg") == 0);

    reset_editor(small, sizeof(small), "abcde");
    input_frame(small, sizeof(small), "\xf0\x9f\x98\x80", 0, 0);
    assert(strcmp(small, "abcde") == 0);
    assert(editor.cursor == 5);
    input_frame(small, sizeof(small), "\xc3\xa9", 0, 0);
    assert(strcmp(small, "abcde\xc3\xa9") == 0);
    assert(strlen(small) == 7);
    assert(ta_utf8_validate(small, strlen(small)));

    reset_editor(small, sizeof(small), "abc");
    editor.anchor = 0;
    editor.cursor = 3;
    clipboard_set(NULL, "0123456789", 10);
    input_frame(small, sizeof(small), NULL, 0, TA_EDIT_PASTE);
    assert(strcmp(small, "0123456") == 0);
    assert(strlen(small) == 7);
    assert(ta_utf8_validate(small, strlen(small)));
    input_frame(small, sizeof(small), NULL, 0, TA_EDIT_UNDO);
    assert(strcmp(small, "abc") == 0);
  }

  /* The fixed history stays bounded under repeated replacements. */
  reset_editor(buffer, sizeof(buffer), "12345678");
  clipboard_set(NULL, "12345678", 8);
  {
    int cycle;
    for (cycle = 0; cycle < TA_TEXTBOX_HISTORY_CAPACITY + 8; cycle++) {
      input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_SELECT_ALL);
      input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_PASTE);
      assert(strcmp(buffer, "12345678") == 0);
      assert(editor.history.entry_count <= TA_TEXTBOX_HISTORY_CAPACITY);
      assert(editor.history.text_used <= TA_TEXTBOX_HISTORY_TEXT_CAPACITY);
    }
  }
  assert(editor.history.entry_count == TA_TEXTBOX_HISTORY_CAPACITY);
  {
    int retained = editor.history.entry_index;
    int undo_count = 0;
    while (input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_UNDO) &
        TA_RES_CHANGE) {
      undo_count++;
      assert(undo_count <= retained);
      assert(ta_utf8_validate(buffer, strlen(buffer)));
    }
    assert(undo_count == retained);
    while (input_frame(buffer, sizeof(buffer), NULL, 0, TA_EDIT_REDO) &
        TA_RES_CHANGE) {
      undo_count--;
      assert(undo_count >= 0);
    }
    assert(undo_count == 0);
    assert(strcmp(buffer, "12345678") == 0);
  }

  /* A text with more lines than the fixed layout table still edits safely and
  ** reports that the table was truncated. */
  {
    char many[2048];
    size_t offset = 0;
    int line;
    ta_set_focus(ctx, 0);
    memset(&editor, 0, sizeof(editor));
    for (line = 0; line < 300; line++) {
      many[offset++] = 'a';
      many[offset++] = 'b';
      if (line + 1 < 300) { many[offset++] = '\n'; }
    }
    many[offset] = '\0';
    ta_set_focus(ctx, EDITOR_ID);
    draw_frame(many, sizeof(many), 0);
    assert(editor.line_count == TA_TEXT_EDITOR_LINE_CAPACITY);
    assert(editor.line_truncated);
    assert(strlen(many) == offset);
  }

  /* Accessibility can replace the whole value through the existing action,
  ** with the same CRLF normalization as paste. */
  reset_editor(buffer, sizeof(buffer), "a");
  ta_accessibility_request_set_value(ctx, EDITOR_ID, "one\r\ntwo");
  draw_frame(buffer, sizeof(buffer), 0);
  assert(strcmp(buffer, "one\ntwo") == 0);
  assert(editor.cursor == 7);
  assert(ctx->focus == EDITOR_ID);

  /* A single-line text box in the same frame still submits on Enter and never
  ** inserts the newline; the unfocused editor is untouched. */
  {
    char single[32];
    int result;
    reset_editor(buffer, sizeof(buffer), "editor");
    strcpy(single, "");
    ta_set_focus(ctx, SINGLE_LINE_ID);
    mixed_frame(buffer, sizeof(buffer), single, sizeof(single), "abc", 0, 0);
    assert(strcmp(single, "abc") == 0);
    assert(strcmp(buffer, "editor") == 0);
    result = mixed_frame(buffer, sizeof(buffer), single, sizeof(single), NULL,
      TA_KEY_RETURN, 0);
    assert((result & TA_RES_SUBMIT) != 0);
    assert(ctx->focus == 0);
    assert(strcmp(single, "abc") == 0);
    assert(strchr(single, '\n') == NULL);
    assert(strcmp(buffer, "editor") == 0);
  }

  /* Return submits only when the caller asks for TA_EDIT_SUBMIT. */
  reset_editor(buffer, sizeof(buffer), "kept");
  {
    int result = input_frame(buffer, sizeof(buffer), NULL, 0,
      TA_EDIT_SUBMIT);
    assert((result & TA_RES_SUBMIT) != 0);
    assert(ctx->focus == 0);
    assert(strcmp(buffer, "kept") == 0);
  }

  /* The editor owns no arena memory and performs no general allocation. */
  assert(ta_arena_pos(&arena) == arena_position);
  ta_memory_frame_begin();
  draw_frame(buffer, sizeof(buffer), 0);
  assert(ta_memory_frame_allocs() == 0);
  assert(ta_memory_frame_frees() == 0);

  printf("texteditor ok: layout, caret, selection, accessibility\n");
  return 0;
}
