#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "taushi.h"
#include "taushi_memory.h"
#include "taushi_utf8.h"

#define TEXTBOX_ID 0x51e11e5u
#define TEXT_RECT ta_rect(10, 40, 120, 20)
#define TEXT_PADDING 5
#define TEXT_HEIGHT 16
#define TEXT_X (TEXT_RECT.x + TEXT_PADDING)
#define TEXT_Y (TEXT_RECT.y + (TEXT_RECT.h - TEXT_HEIGHT) / 2)
#define UNDERLINE_Y (TEXT_Y + TEXT_HEIGHT - 1)

static ta_Context *ctx;
static char buffer[96];

static int service_calls;
static int service_capacity;
static int service_length;
static char service_text[128];
static ta_SpellRange service_ranges[TA_SPELLCHECK_RANGE_CAPACITY * 4];
static int service_range_count;
static int service_return_count = -1;

static int text_width(ta_Font font, const char *text, int length) {
  (void) font;
  if (length < 0) { length = (int) strlen(text); }
  return (int) ta_utf8_count(text, (size_t) length) * 8;
}

static int text_height(ta_Font font) {
  (void) font;
  return TEXT_HEIGHT;
}

static int fake_check_text(void *user, const char *text, int length,
  ta_SpellRange *ranges, int capacity)
{
  int copy_count;
  (void) user;
  service_calls++;
  service_capacity = capacity;
  service_length = length;
  if (length > (int) sizeof(service_text) - 1) {
    length = (int) sizeof(service_text) - 1;
  }
  memcpy(service_text, text, (size_t) length);
  service_text[length] = '\0';
  copy_count = service_range_count < capacity
    ? service_range_count : capacity;
  if (copy_count > 0) {
    memcpy(ranges, service_ranges,
      (size_t) copy_count * sizeof(*service_ranges));
  }
  if (service_return_count >= 0) { return service_return_count; }
  return service_range_count;
}

static int frame_options(const char *input, int keys, int options) {
  int result;
  ta_begin(ctx);
  if (input) { ta_input_text(ctx, input); }
  if (keys) { ta_input_keydown(ctx, keys); }
  result = 0;
  if (ta_begin_window(ctx, "spellcheck", ta_rect(0, 0, 200, 120))) {
    result = ta_textbox_raw(ctx, buffer, (int) sizeof(buffer), TEXTBOX_ID,
      TEXT_RECT, options);
    ta_end_window(ctx);
  }
  ta_end(ctx);
  return result;
}

static int frame(const char *input, int keys) {
  return frame_options(input, keys, 0);
}

static int collect_spell_rects(ta_Rect *rects, int capacity) {
  ta_GpuCommand *command = NULL;
  int count = 0;
  while (ta_next_command(ctx, &command)) {
    if (command->type != TA_GPU_RECT) { continue; }
    if (command->color.r != 1 || command->color.g != 2 ||
        command->color.b != 3 || command->color.a != 255) {
      continue;
    }
    if (count < capacity) {
      rects[count] = ta_rect((int) command->x, (int) command->y,
        (int) command->w, (int) command->h);
    }
    count++;
  }
  return count;
}

static void expect_range(const ta_SpellRange *ranges, int index,
  uint32_t start, uint32_t end)
{
  assert(ranges[index].start == start);
  assert(ranges[index].end == end);
}

int main(void) {
  static _Alignas(16) unsigned char memory[2 * 1024 * 1024];
  ta_MemoryArena arena;
  ta_SpellRange cached[TA_SPELLCHECK_RANGE_CAPACITY];
  ta_Rect rects[TA_SPELLCHECK_RANGE_CAPACITY * 4];
  size_t arena_position;
  int count;

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  ctx = ta_context_create(&arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;
  ctx->style->colors[TA_COLOR_SPELL_ERROR] = ta_color(1, 2, 3, 255);
  assert(ctx->spellcheck.check_text == NULL);

  /* No service installed: the text box still edits and draws normally. */
  strcpy(buffer, "helo");
  ta_set_focus(ctx, TEXTBOX_ID);
  frame(NULL, 0);
  assert(ctx->textbox.id == TEXTBOX_ID);
  assert(collect_spell_rects(rects, 16) == 0);

  ctx->spellcheck.user = NULL;
  ctx->spellcheck.check_text = fake_check_text;

  /* First check runs once, then the unchanged text reuses the cache. */
  strcpy(buffer, "helo wrld");
  ctx->textbox.cursor = (uint32_t) strlen(buffer);
  ctx->textbox.anchor = ctx->textbox.cursor;
  service_ranges[0] = (ta_SpellRange) { 0, 4 };
  service_ranges[1] = (ta_SpellRange) { 5, 9 };
  service_range_count = 2;
  service_return_count = -1;
  arena_position = ta_arena_pos(&arena);
  ta_memory_frame_begin();
  frame(NULL, 0);
  assert(ta_memory_frame_allocs() == 0);
  assert(ta_arena_pos(&arena) == arena_position);
  assert(service_calls == 1);
  assert(service_capacity == TA_SPELLCHECK_RANGE_CAPACITY);
  assert(service_length == 9);
  assert(strcmp(service_text, "helo wrld") == 0);
  count = ta_textbox_spellcheck_ranges(ctx, cached,
    TA_SPELLCHECK_RANGE_CAPACITY);
  assert(count == 2);
  expect_range(cached, 0, 0, 4);
  expect_range(cached, 1, 5, 9);
  count = collect_spell_rects(rects, 16);
  assert(count == 2);
  assert(rects[0].x == TEXT_X && rects[0].y == UNDERLINE_Y);
  assert(rects[0].w == 32 && rects[0].h == 1);
  assert(rects[1].x == TEXT_X + 40 && rects[1].y == UNDERLINE_Y);
  assert(rects[1].w == 32 && rects[1].h == 1);

  frame(NULL, 0);
  assert(service_calls == 1);
  count = collect_spell_rects(rects, 16);
  assert(count == 2);
  assert(rects[0].x == TEXT_X && rects[0].w == 32);

  /* Typing changes the text and invalidates the cache. */
  service_ranges[0] = (ta_SpellRange) { 0, 4 };
  service_range_count = 1;
  frame("x", 0);
  assert(strcmp(buffer, "helo wrldx") == 0);
  assert(service_calls == 2);
  assert(service_length == 10);
  count = ta_textbox_spellcheck_ranges(ctx, cached,
    TA_SPELLCHECK_RANGE_CAPACITY);
  assert(count == 1);
  expect_range(cached, 0, 0, 4);

  /* A same-length external edit is still a new text key. */
  strcpy(buffer, "helo wrldy");
  frame(NULL, 0);
  assert(service_calls == 3);
  frame(NULL, 0);
  assert(service_calls == 3);

  /* Empty text needs no platform call and clears the underline cache. */
  strcpy(buffer, "");
  frame(NULL, 0);
  assert(service_calls == 3);
  assert(ta_textbox_spellcheck_ranges(ctx, cached,
    TA_SPELLCHECK_RANGE_CAPACITY) == 0);
  assert(collect_spell_rects(rects, 16) == 0);

  strcpy(buffer, "helo");
  service_range_count = 1;
  frame(NULL, 0);
  assert(service_calls == 4);
  assert(ta_textbox_spellcheck_ranges(ctx, cached,
    TA_SPELLCHECK_RANGE_CAPACITY) == 1);

  /* Numeric fields and explicit opt-outs never reach the service. */
  frame_options(NULL, 0, TA_OPT_NUMERIC);
  assert(service_calls == 4);
  assert(ta_textbox_spellcheck_ranges(ctx, cached,
    TA_SPELLCHECK_RANGE_CAPACITY) == 0);
  assert(collect_spell_rects(rects, 16) == 0);

  ta_set_focus(ctx, TEXTBOX_ID);
  frame_options(NULL, 0, TA_OPT_NOSPELLCHECK);
  assert(service_calls == 4);
  assert(ta_textbox_spellcheck_ranges(ctx, cached,
    TA_SPELLCHECK_RANGE_CAPACITY) == 0);
  assert(collect_spell_rects(rects, 16) == 0);

  /* Removing the service clears the cache; reinstalling rechecks. */
  ctx->spellcheck.check_text = NULL;
  frame(NULL, 0);
  assert(service_calls == 4);
  assert(collect_spell_rects(rects, 16) == 0);
  ctx->spellcheck.check_text = fake_check_text;
  frame(NULL, 0);
  assert(service_calls == 5);

  /* Host ranges are untrusted: clamp, drop and snap to grapheme edges. */
  strcpy(buffer, "h\xc3\xa9llo w\xc3\xb6rld");
  assert(strlen(buffer) == 13);
  service_ranges[0] = (ta_SpellRange) { 1, 2 };
  service_ranges[1] = (ta_SpellRange) { 2, 3 };
  service_ranges[2] = (ta_SpellRange) { 7, 13 };
  service_ranges[3] = (ta_SpellRange) { 20, 30 };
  service_ranges[4] = (ta_SpellRange) { 4, 2 };
  service_ranges[5] = (ta_SpellRange) { 3, 3 };
  service_range_count = 6;
  frame(NULL, 0);
  assert(service_calls == 6);
  count = ta_textbox_spellcheck_ranges(ctx, cached,
    TA_SPELLCHECK_RANGE_CAPACITY);
  assert(count == 2);
  expect_range(cached, 0, 1, 3);
  expect_range(cached, 1, 7, 13);
  assert(ta_utf8_validate(buffer, strlen(buffer)));
  count = collect_spell_rects(rects, 16);
  assert(count == 2);
  assert(rects[0].x == TEXT_X + 8 && rects[0].y == UNDERLINE_Y);
  assert(rects[0].w == 8 && rects[0].h == 1);
  assert(rects[1].x == TEXT_X + 48 && rects[1].y == UNDERLINE_Y);
  assert(rects[1].w == 40 && rects[1].h == 1);

  /* A hostile return count is clamped to the fixed range capacity. */
  strcpy(buffer, "capacity");
  {
    int range_index;
    for (range_index = 0; range_index < TA_SPELLCHECK_RANGE_CAPACITY * 4;
        range_index++) {
      service_ranges[range_index].start = 0;
      service_ranges[range_index].end = (range_index & 1) ? 8 : 1;
    }
  }
  service_range_count = TA_SPELLCHECK_RANGE_CAPACITY * 4;
  service_return_count = TA_SPELLCHECK_RANGE_CAPACITY * 4;
  frame(NULL, 0);
  assert(service_calls == 7);
  count = ta_textbox_spellcheck_ranges(ctx, cached,
    TA_SPELLCHECK_RANGE_CAPACITY);
  assert(count == TA_SPELLCHECK_RANGE_CAPACITY);
  assert(collect_spell_rects(rects, 0) == TA_SPELLCHECK_RANGE_CAPACITY);
  service_return_count = -1;
  service_range_count = 0;

  /* Marked IME text suppresses underlines; the base text is not rechecked. */
  strcpy(buffer, "helo");
  service_ranges[0] = (ta_SpellRange) { 0, 4 };
  service_range_count = 1;
  frame(NULL, 0);
  assert(service_calls == 8);
  assert(collect_spell_rects(rects, 16) == 1);
  ta_input_composition(ctx, "\xe6\x9c\xac", 3);
  frame(NULL, 0);
  assert(service_calls == 8);
  assert(collect_spell_rects(rects, 16) == 0);
  ta_input_composition(ctx, "", 0);
  frame(NULL, 0);
  assert(service_calls == 8);
  assert(collect_spell_rects(rects, 16) == 1);

  /* Unfocused fields do not draw cached underlines. */
  ta_set_focus(ctx, 0);
  frame(NULL, 0);
  assert(ctx->textbox.id == 0);
  assert(collect_spell_rects(rects, 16) == 0);

  printf("spellcheck ok: cache, bounds, UTF-8, commands, no frame allocs\n");
  return 0;
}
