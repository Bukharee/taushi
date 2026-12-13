#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "taushi.h"
#include "taushi_cache.h"

#define WIDTH 320
#define HEIGHT 200
#define MAX_TILES 128

static _Alignas(16) unsigned char context_memory[4 * 1024 * 1024];
static ta_MemoryArena context_arena;
static ta_Context *context;
static ta_CacheTile tile_storage[MAX_TILES];
static ta_Cache cache;
static ta_Frame frame;

static int text_width(ta_Font font, const char *text, int length) {
  (void) font;
  if (length < 0) { length = (int) strlen(text); }
  return length * 8;
}

static int text_height(ta_Font font) {
  (void) font;
  return 16;
}

static ta_GpuCommand *find_command(ta_GpuCommandType type, int occurrence) {
  ta_GpuCommand *command = NULL;
  while (ta_next_command(context, &command)) {
    if (command->type == type && occurrence-- == 0) { return command; }
  }
  return NULL;
}

static int count_type(ta_GpuCommandType type) {
  ta_GpuCommand *command = NULL;
  int count = 0;
  while (ta_next_command(context, &command)) {
    if (command->type == type) { count++; }
  }
  return count;
}

static int update(void) {
  ta_get_frame(context, &frame);
  frame.flags = TA_FRAME_ALLOW_SKIP;
  return ta_cache_update(&cache, &frame);
}

static void test_opaque_flag(void) {
  ta_GpuCommand *command;
  ta_begin(context);
  ta_draw_rect(context, ta_rect(10, 10, 30, 20), ta_color(10, 20, 30, 255));
  ta_draw_rect(context, ta_rect(50, 10, 30, 20), ta_color(10, 20, 30, 128));
  command = ta_push_command(context, TA_GPU_RECT);
  command->x = 90; command->y = 10; command->w = 30; command->h = 20;
  command->color = ta_color(1, 2, 3, 255);
  command->p0 = 4.0f;
  ta_end(context);

  command = find_command(TA_GPU_RECT, 0);
  assert(command && (command->flags & TA_GPU_FLAG_OPAQUE));
  command = find_command(TA_GPU_RECT, 1);
  assert(command && !(command->flags & TA_GPU_FLAG_OPAQUE));
  command = find_command(TA_GPU_RECT, 2);
  assert(command && !(command->flags & TA_GPU_FLAG_OPAQUE));

  ta_begin(context);
  ta_draw_rect(context, ta_rect(100, 100, 10, 10), ta_color(1, 2, 3, 255));
  ta_add_last_command_flags(context, TA_GPU_FLAG_DYNAMIC);
  ta_set_last_command_flags(context, TA_GPU_FLAG_NOCACHE);
  ta_end(context);
  command = find_command(TA_GPU_RECT, 0);
  assert(command && command->flags == TA_GPU_FLAG_NOCACHE);
  printf("ok: opaque and dynamic flags\n");
}

static void test_alpha_bounds(void) {
  ta_GpuCommand *begin;
  ta_GpuCommand *end;
  ta_begin(context);
  ta_begin_alpha(context, 0.5f);
  ta_draw_rect(context, ta_rect(10, 20, 30, 40), ta_color(200, 10, 10, 255));
  ta_draw_rect(context, ta_rect(60, 30, 20, 20), ta_color(10, 200, 10, 255));
  ta_end_alpha(context);
  ta_end(context);

  assert(count_type(TA_GPU_ALPHA_BEGIN) == 1);
  assert(count_type(TA_GPU_ALPHA_END) == 1);
  begin = find_command(TA_GPU_ALPHA_BEGIN, 0);
  end = find_command(TA_GPU_ALPHA_END, 0);
  assert(begin && end);
  assert(begin->p0 == 0.5f);
  assert(begin->x == 10 && begin->y == 20);
  assert(begin->w == 70 && begin->h == 40);
  assert(end->x == begin->x && end->y == begin->y);
  assert(end->w == begin->w && end->h == begin->h);
  printf("ok: alpha group bounds cover its children\n");
}

static void test_nested_composition(void) {
  ta_GpuCommand *alpha;
  ta_GpuCommand *shapes;
  ta_begin(context);
  ta_begin_alpha(context, 0.75f);
  ta_begin_shapes(context, ta_color(255, 255, 255, 255),
    ta_color(0, 0, 0, 255), 2.0f, 4.0f);
  ta_draw_rect(context, ta_rect(100, 100, 30, 30), ta_color(1, 2, 3, 255));
  {
    ta_GpuCommand *circle = ta_push_command(context, TA_GPU_CIRCLE);
    circle->x = 120; circle->y = 110; circle->w = 40; circle->h = 40;
    circle->color = ta_color(4, 5, 6, 255);
  }
  ta_end_shapes(context);
  ta_end_alpha(context);
  ta_end(context);

  alpha = find_command(TA_GPU_ALPHA_BEGIN, 0);
  shapes = find_command(TA_GPU_SHAPES_BEGIN, 0);
  assert(alpha && shapes);
  /* The shape group's 2 px outline and 4 px glow expand both the group and
  ** its enclosing alpha barrier. */
  assert(alpha->x == 95 && alpha->y == 95);
  assert(alpha->w == 70 && alpha->h == 60);
  assert(shapes->x == 95 && shapes->y == 95);
  assert(shapes->w == 70 && shapes->h == 60);
  assert(shapes->p0 == 2.0f && shapes->p1 == 4.0f);
  assert(shapes->color.r == 255);
  assert(shapes->data0 == 0xff000000u);
  printf("ok: nested composition bounds and styles\n");
}

static void test_alpha_damage(void) {
  assert(ta_cache_init(&cache, WIDTH, HEIGHT, 32, tile_storage, MAX_TILES));

  ta_begin(context);
  ta_draw_rect(context, ta_rect(0, 0, WIDTH, HEIGHT),
    ta_color(20, 20, 20, 255));
  ta_begin_alpha(context, 0.5f);
  ta_draw_rect(context, ta_rect(40, 40, 60, 60), ta_color(200, 0, 0, 255));
  ta_end_alpha(context);
  ta_end(context);
  assert(update() > 0);

  ta_begin(context);
  ta_draw_rect(context, ta_rect(0, 0, WIDTH, HEIGHT),
    ta_color(20, 20, 20, 255));
  ta_begin_alpha(context, 0.5f);
  ta_draw_rect(context, ta_rect(40, 40, 60, 60), ta_color(200, 0, 0, 255));
  ta_end_alpha(context);
  ta_end(context);
  assert(update() == 0);
  assert(cache.skipped);

  /* Changing only the barrier opacity dirties the group, not the screen. */
  ta_begin(context);
  ta_draw_rect(context, ta_rect(0, 0, WIDTH, HEIGHT),
    ta_color(20, 20, 20, 255));
  ta_begin_alpha(context, 0.25f);
  ta_draw_rect(context, ta_rect(40, 40, 60, 60), ta_color(200, 0, 0, 255));
  ta_end_alpha(context);
  ta_end(context);
  assert(update() > 0);
  assert(cache.dirty_bounds.x <= 32 && cache.dirty_bounds.y <= 32);
  assert(cache.dirty_bounds.x + cache.dirty_bounds.w >= 96);
  assert(cache.dirty_bounds.y + cache.dirty_bounds.h >= 96);
  printf("ok: alpha opacity participates in tile damage\n");
}

static void test_needs_frame(void) {
  ta_set_time(context, 1.0);
  context->tab_motion_count = 1;
  context->tab_motions[0].start_time = 1.0;
  context->tab_motions[0].duration = 0.5;
  assert(ta_needs_frame(context));
  ta_set_time(context, 1.6);
  assert(!ta_needs_frame(context));
  context->tab_motion_count = 0;
  context->ui_tooltip_id = 7;
  context->ui_tooltip_start = 1.6;
  context->ui_tooltip_delay = 0.4;
  assert(ta_needs_frame(context));
  ta_set_time(context, 2.1);
  assert(!ta_needs_frame(context));
  context->ui_tooltip_id = 0;
  printf("ok: pending tooltip and motion frames are visible to the host\n");
}

static void test_balance_failures(void) {
  ta_begin(context);
  ta_begin_alpha(context, 0.5f);
  ta_end(context);
  assert(ta_failed(context));
  ta_begin(context);
  assert(!ta_failed(context));

  ta_begin(context);
  ta_end_alpha(context);
  assert(ta_failed(context));
  ta_begin(context);

  ta_begin(context);
  ta_begin_shapes(context, ta_color(1, 1, 1, 255),
    ta_color(0, 0, 0, 255), 1.0f, 0.0f);
  ta_end_alpha(context);
  assert(ta_failed(context));
  ta_end(context);

  /* A scope must open and close inside one root. */
  ta_begin(context);
  if (ta_begin_window(context, "Cross root", ta_rect(10, 10, 80, 60))) {
    ta_begin_alpha(context, 0.5f);
    ta_draw_rect(context, ta_rect(20, 20, 20, 20),
      ta_color(255, 0, 0, 255));
    ta_end_window(context);
  }
  ta_end_alpha(context);
  assert(ta_failed(context));
  ta_end(context);

  /* A root opened inside a scope is just as invalid as a scope that closes
  ** after its root. */
  ta_begin(context);
  ta_begin_alpha(context, 0.5f);
  if (ta_begin_window(context, "Root in scope", ta_rect(10, 10, 80, 60))) {
    ta_end_window(context);
  }
  ta_end_alpha(context);
  assert(ta_failed(context));
  ta_end(context);
  {
    ta_Frame invalid_frame;
    ta_get_frame(context, &invalid_frame);
    assert(invalid_frame.failed);
    assert(invalid_frame.flags & TA_FRAME_INVALID);
  }
  printf("ok: unbalanced composition scopes fail the frame\n");
}

int main(void) {
  assert(ta_arena_init(&context_arena, context_memory,
    sizeof(context_memory)));
  context = ta_context_create(&context_arena, NULL);
  assert(context);
  context->text_width = text_width;
  context->text_height = text_height;

  test_opaque_flag();
  test_alpha_bounds();
  test_nested_composition();
  test_alpha_damage();
  test_needs_frame();
  test_balance_failures();
  printf("all composition tests passed\n");
  return 0;
}
