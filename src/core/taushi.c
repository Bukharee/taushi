/*
** Copyright (c) 2024 rxi
**
** Permission is hereby granted, free of charge, to any person obtaining a copy
** of this software and associated documentation files (the "Software"), to
** deal in the Software without restriction, including without limitation the
** rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
** sell copies of the Software, and to permit persons to whom the Software is
** furnished to do so, subject to the following conditions:
**
** The above copyright notice and this permission notice shall be included in
** all copies or substantial portions of the Software.
**
** THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
** IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
** FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
** AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
** LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
** FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
** IN THE SOFTWARE.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "taushi.h"
#include "taushi_utf8.h"

#define unused(x) ((void) (x))

#define expect(x) do {                                               \
    if (!(x)) {                                                      \
      fprintf(stderr, "Fatal error: %s:%d: assertion '%s' failed\n", \
        __FILE__, __LINE__, #x);                                     \
      abort();                                                       \
    }                                                                \
  } while (0)

#define push(stk, val) do {                                                 \
    expect((stk).idx < (int) (sizeof((stk).items) / sizeof(*(stk).items))); \
    (stk).items[(stk).idx] = (val);                                         \
    (stk).idx++; /* incremented after incase `val` uses this value */       \
  } while (0)

#define pop(stk) do {      \
    expect((stk).idx > 0); \
    (stk).idx--;           \
  } while (0)


static ta_Rect unclipped_rect = { 0, 0, 0x1000000, 0x1000000 };

static ta_Style default_style = {
  /* font | size | padding | spacing | indent */
  NULL, { 68, 10 }, 5, 4, 24,
  /* title_height | scrollbar_size | thumb_size */
  24, 12, 8,
  {
    { 230, 230, 230, 255 }, /* TA_COLOR_TEXT */
    { 25,  25,  25,  255 }, /* TA_COLOR_BORDER */
    { 50,  50,  50,  255 }, /* TA_COLOR_WINDOWBG */
    { 25,  25,  25,  255 }, /* TA_COLOR_TITLEBG */
    { 240, 240, 240, 255 }, /* TA_COLOR_TITLETEXT */
    { 0,   0,   0,   0   }, /* TA_COLOR_PANELBG */
    { 75,  75,  75,  255 }, /* TA_COLOR_BUTTON */
    { 95,  95,  95,  255 }, /* TA_COLOR_BUTTONHOVER */
    { 115, 115, 115, 255 }, /* TA_COLOR_BUTTONFOCUS */
    { 30,  30,  30,  255 }, /* TA_COLOR_BASE */
    { 35,  35,  35,  255 }, /* TA_COLOR_BASEHOVER */
    { 40,  40,  40,  255 }, /* TA_COLOR_BASEFOCUS */
    { 43,  43,  43,  255 }, /* TA_COLOR_SCROLLBASE */
    { 30,  30,  30,  255 }, /* TA_COLOR_SCROLLTHUMB */
    { 42,  84,  128, 255 }, /* TA_COLOR_SELECTION */
    { 230, 230, 230, 255 }, /* TA_COLOR_CARET */
    { 224, 96,  96,  255 }  /* TA_COLOR_SPELL_ERROR */
  }
};


ta_Vec2 ta_vec2(int x, int y) {
  ta_Vec2 result;
  result.x = x; result.y = y;
  return result;
}


ta_Rect ta_rect(int x, int y, int width, int height) {
  ta_Rect result;
  result.x = x; result.y = y; result.w = width; result.h = height;
  return result;
}


ta_Color ta_color(int red, int green, int blue, int alpha) {
  ta_Color result;
  result.r = red; result.g = green; result.b = blue; result.a = alpha;
  return result;
}


ta_Affine ta_affine_identity(void) {
  ta_Affine result = { 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
  return result;
}


ta_Affine ta_affine_multiply(ta_Affine first, ta_Affine second) {
  ta_Affine result;
  result.a = first.a * second.a + first.c * second.b;
  result.b = first.b * second.a + first.d * second.b;
  result.c = first.a * second.c + first.c * second.d;
  result.d = first.b * second.c + first.d * second.d;
  result.e = first.a * second.e + first.c * second.f + first.e;
  result.f = first.b * second.e + first.d * second.f + first.f;
  return result;
}


ta_Affine ta_affine_invert(ta_Affine transform, int *is_invertible) {
  float determinant = transform.a * transform.d - transform.b * transform.c;
  ta_Affine result;
  if (determinant > -1.0e-8f && determinant < 1.0e-8f) {
    if (is_invertible) { *is_invertible = 0; }
    return ta_affine_identity();
  }
  if (is_invertible) { *is_invertible = 1; }
  {
    float inverse = 1.0f / determinant;
    result.a = transform.d * inverse;
    result.b = -transform.b * inverse;
    result.c = -transform.c * inverse;
    result.d = transform.a * inverse;
    result.e = (transform.c * transform.f - transform.d * transform.e) *
      inverse;
    result.f = (transform.b * transform.e - transform.a * transform.f) *
      inverse;
  }
  return result;
}


static ta_Rect expand_rect(ta_Rect rect, int amount) {
  return ta_rect(rect.x - amount, rect.y - amount,
    rect.w + amount * 2, rect.h + amount * 2);
}


static ta_Rect union_rects(ta_Rect first_rect, ta_Rect second_rect) {
  int min_x, min_y, max_x, max_y;
  if (first_rect.w <= 0 || first_rect.h <= 0) { return second_rect; }
  if (second_rect.w <= 0 || second_rect.h <= 0) { return first_rect; }
  min_x = ta_min(first_rect.x, second_rect.x);
  min_y = ta_min(first_rect.y, second_rect.y);
  max_x = ta_max(first_rect.x + first_rect.w,
    second_rect.x + second_rect.w);
  max_y = ta_max(first_rect.y + first_rect.h,
    second_rect.y + second_rect.h);
  return ta_rect(min_x, min_y, max_x - min_x, max_y - min_y);
}


static ta_Rect intersect_rects(ta_Rect first_rect, ta_Rect second_rect) {
  int min_x = ta_max(first_rect.x, second_rect.x);
  int min_y = ta_max(first_rect.y, second_rect.y);
  int max_x = ta_min(first_rect.x + first_rect.w,
    second_rect.x + second_rect.w);
  int max_y = ta_min(first_rect.y + first_rect.h,
    second_rect.y + second_rect.h);
  if (max_x < min_x) { max_x = min_x; }
  if (max_y < min_y) { max_y = min_y; }
  return ta_rect(min_x, min_y, max_x - min_x, max_y - min_y);
}


static int rect_overlaps_vec2(ta_Rect rect, ta_Vec2 position) {
  return position.x >= rect.x && position.x < rect.x + rect.w &&
    position.y >= rect.y && position.y < rect.y + rect.h;
}


static void draw_frame(ta_Context *context, ta_Rect rect, int color_index) {
  ta_draw_rect(context, rect, context->style->colors[color_index]);
  if (color_index == TA_COLOR_SCROLLBASE  ||
      color_index == TA_COLOR_SCROLLTHUMB ||
      color_index == TA_COLOR_TITLEBG) { return; }
  /* draw border */
  if (context->style->colors[TA_COLOR_BORDER].a) {
    ta_draw_box(context, expand_rect(rect, 1), context->style->colors[TA_COLOR_BORDER]);
  }
}


static size_t align_up(size_t value) {
  return (value + (TA_ARENA_DEFAULT_ALIGN - 1)) &
    ~(size_t) (TA_ARENA_DEFAULT_ALIGN - 1);
}


static void default_context_config(ta_ContextConfig *config) {
  config->command_capacity = TA_COMMAND_CAPACITY;
  config->glyph_capacity = TA_GLYPH_CAPACITY;
  config->vertex_capacity = TA_VERTEX_CAPACITY;
  config->texture_capacity = TA_TEXTURE_CAPACITY;
}


size_t ta_context_memory_required(const ta_ContextConfig *config) {
  ta_ContextConfig cfg;
  size_t size;
  if (config) { cfg = *config; } else { default_context_config(&cfg); }
  if (cfg.command_capacity == 0 || cfg.glyph_capacity == 0 ||
      cfg.vertex_capacity == 0 || cfg.texture_capacity == 0) {
    return 0;
  }
  size = align_up(sizeof(ta_Context));
  size += align_up((size_t) cfg.command_capacity * sizeof(ta_GpuCommand));
  size += align_up((size_t) cfg.command_capacity * sizeof(int));
  size += align_up((size_t) cfg.command_capacity * sizeof(ta_GpuCommand));
  size += align_up((size_t) cfg.glyph_capacity * sizeof(ta_Glyph));
  size += align_up((size_t) cfg.vertex_capacity * sizeof(ta_Vertex));
  size += align_up((size_t) cfg.texture_capacity * sizeof(ta_TextureRevision));
  return size;
}


ta_Context* ta_context_create(ta_MemoryArena *arena,
  const ta_ContextConfig *config)
{
  ta_ContextConfig cfg;
  ta_TempMemory temp;
  ta_Context *context;
  if (!arena) { return NULL; }
  if (config) { cfg = *config; } else { default_context_config(&cfg); }
  if (cfg.command_capacity == 0 || cfg.glyph_capacity == 0 ||
      cfg.vertex_capacity == 0 || cfg.texture_capacity == 0 ||
      cfg.command_capacity > 0x7fffffff ||
      cfg.glyph_capacity > 0x7fffffff ||
      cfg.vertex_capacity > 0x7fffffff ||
      cfg.texture_capacity > 0x7fffffff) {
    return NULL;
  }
  temp = ta_temp_begin(arena);
  context = ta_arena_push_zero(arena, sizeof(*context), TA_ARENA_DEFAULT_ALIGN);
  if (!context) { ta_temp_end(temp); return NULL; }
  context->commands = ta_arena_push_zero(arena,
    (size_t) cfg.command_capacity * sizeof(ta_GpuCommand),
    TA_ARENA_DEFAULT_ALIGN);
  context->command_next = ta_arena_push_zero(arena,
    (size_t) cfg.command_capacity * sizeof(int), TA_ARENA_DEFAULT_ALIGN);
  context->display = ta_arena_push_zero(arena,
    (size_t) cfg.command_capacity * sizeof(ta_GpuCommand),
    TA_ARENA_DEFAULT_ALIGN);
  context->glyphs = ta_arena_push_zero(arena,
    (size_t) cfg.glyph_capacity * sizeof(ta_Glyph), TA_ARENA_DEFAULT_ALIGN);
  context->vertices = ta_arena_push_zero(arena,
    (size_t) cfg.vertex_capacity * sizeof(ta_Vertex), TA_ARENA_DEFAULT_ALIGN);
  context->textures = ta_arena_push_zero(arena,
    (size_t) cfg.texture_capacity * sizeof(ta_TextureRevision),
    TA_ARENA_DEFAULT_ALIGN);
  if (!context->commands || !context->command_next || !context->display ||
      !context->glyphs || !context->vertices || !context->textures) {
    ta_temp_end(temp);
    return NULL;
  }
  context->command_capacity = (int) cfg.command_capacity;
  context->display_capacity = (int) cfg.command_capacity;
  context->glyph_capacity = (int) cfg.glyph_capacity;
  context->vertex_capacity = (int) cfg.vertex_capacity;
  context->texture_capacity = (int) cfg.texture_capacity;
  context->draw_frame = draw_frame;
  context->_style = default_style;
  context->style = &context->_style;
  context->requested_frame_deadline = TA_NO_FRAME_DEADLINE;
  return context;
}


int ta_failed(const ta_Context *context) {
  return context && context->failed;
}


void ta_set_time(ta_Context *context, double seconds) {
  if (!context) { return; }
  context->time = seconds;
}


void ta_set_reduced_motion(ta_Context *context, int reduced) {
  if (!context) { return; }
  context->reduced_motion = reduced ? 1 : 0;
}


int ta_get_reduced_motion(const ta_Context *context) {
  return context ? context->reduced_motion : 0;
}


typedef struct {
  int needs_immediate;
  int has_pending;
  double next_deadline;
} ta_FrameSchedule;

static void frame_schedule_mark_immediate(ta_FrameSchedule *schedule) {
  schedule->needs_immediate = 1;
  schedule->has_pending = 1;
}

static void frame_schedule_add_deadline(ta_FrameSchedule *schedule,
  double deadline, double time)
{
  if (!(deadline > time)) { return; }
  if (schedule->next_deadline == TA_NO_FRAME_DEADLINE ||
      deadline < schedule->next_deadline) {
    schedule->next_deadline = deadline;
  }
  schedule->has_pending = 1;
}

static int motion_active_at(double start_time, double duration,
  double time)
{
  double elapsed;
  if (!(duration > 0.0)) { return 0; }
  elapsed = time - start_time;
  return elapsed >= 0.0 && elapsed < duration - 1.0e-9;
}

static ta_FrameSchedule frame_schedule_at(const ta_Context *context,
  double time)
{
  ta_FrameSchedule schedule;
  int index;
  schedule.needs_immediate = 0;
  schedule.has_pending = 0;
  schedule.next_deadline = TA_NO_FRAME_DEADLINE;
  if (context->ui_tooltip_id != 0) {
    double reveal_time = context->ui_tooltip_start + context->ui_tooltip_delay;
    if (time < reveal_time) {
      schedule.has_pending = 1;
      frame_schedule_add_deadline(&schedule, reveal_time, time);
    }
  }
  if (!context->reduced_motion) {
    for (index = 0; index < context->tab_motion_count; index++) {
      const ta_TabMotionState *motion = &context->tab_motions[index];
      if (motion_active_at(motion->start_time, motion->duration, time)) {
        frame_schedule_mark_immediate(&schedule);
      }
    }
    for (index = 0; index < context->slider_motion_count; index++) {
      const ta_SliderMotionState *motion = &context->slider_motions[index];
      if (motion_active_at(motion->start_time, motion->duration, time)) {
        frame_schedule_mark_immediate(&schedule);
      }
    }
    for (index = 0; index < context->toggle_motion_count; index++) {
      const ta_ToggleMotionState *motion = &context->toggle_motions[index];
      if (motion_active_at(motion->start_time, motion->duration, time)) {
        frame_schedule_mark_immediate(&schedule);
      }
    }
  }
  for (index = 0; index < context->scrollbar_state_count; index++) {
    const ta_UiScrollbarState *state = &context->scrollbar_states[index];
    if (state->overlay && !state->hovering && !state->dragging &&
        state->last_use_time > 0.0) {
      double elapsed = time - state->last_use_time;
      double fade_start = state->last_use_time + TA_SCROLLBAR_HOLD_SECONDS;
      double fade_end = fade_start + TA_SCROLLBAR_FADE_SECONDS;
      if (elapsed >= 0.0 && time < fade_end) {
        schedule.has_pending = 1;
        if (time >= fade_start) {
          frame_schedule_mark_immediate(&schedule);
        } else {
          frame_schedule_add_deadline(&schedule, fade_start, time);
        }
      }
    }
    if (!context->reduced_motion && state->width_to > 0.0f &&
        state->width_from != state->width_to && state->width_start > 0.0 &&
        time >= state->width_start &&
        time < state->width_start + TA_SCROLLBAR_WIDEN_SECONDS) {
      frame_schedule_mark_immediate(&schedule);
    }
  }
  if (!context->reduced_motion) {
    for (index = 0; index < context->splitter_state_count; index++) {
      const ta_UiSplitterState *state = &context->splitter_states[index];
      if (state->anim_until > state->anim_start &&
          time >= state->anim_start && time < state->anim_until) {
        frame_schedule_mark_immediate(&schedule);
      }
      if (state->width_duration > 0.0f &&
          state->width_from != state->width_to &&
          state->width_start > 0.0 && time >= state->width_start &&
          time < state->width_start + (double) state->width_duration) {
        frame_schedule_mark_immediate(&schedule);
      }
      if (state->reset_active && state->reset_duration > 0.0 &&
          time >= state->reset_start &&
          time < state->reset_start + state->reset_duration) {
        frame_schedule_mark_immediate(&schedule);
      }
    }
  }
  return schedule;
}

double ta_next_frame_deadline(const ta_Context *context) {
  ta_FrameSchedule schedule;
  double earliest;
  double now;
  if (!context) { return TA_NO_FRAME_DEADLINE; }
  now = context->time;
  if (context->repaint_requested) { return now; }
  schedule = frame_schedule_at(context, now);
  if (schedule.needs_immediate) { return now; }
  earliest = schedule.next_deadline;
  if (context->requested_frame_deadline != TA_NO_FRAME_DEADLINE) {
    if (context->requested_frame_deadline <= now) { return now; }
    if (earliest == TA_NO_FRAME_DEADLINE ||
        context->requested_frame_deadline < earliest) {
      earliest = context->requested_frame_deadline;
    }
  }
  return earliest;
}

int ta_needs_frame_at(const ta_Context *context, double time) {
  ta_FrameSchedule schedule;
  if (!context) { return 0; }
  if (context->repaint_requested) { return 1; }
  if (context->requested_frame_deadline != TA_NO_FRAME_DEADLINE) {
    return 1;
  }
  schedule = frame_schedule_at(context, time);
  return schedule.has_pending;
}

int ta_needs_frame(const ta_Context *context) {
  if (!context) { return 0; }
  return ta_needs_frame_at(context, context->time);
}

void ta_request_repaint(ta_Context *context) {
  if (!context) { return; }
  context->repaint_requested = 1;
}

void ta_request_frame_at(ta_Context *context, double time) {
  if (!context) { return; }
  if (!(time >= 0.0)) { return; }
  if (context->requested_frame_deadline == TA_NO_FRAME_DEADLINE ||
      time < context->requested_frame_deadline) {
    context->requested_frame_deadline = time;
  }
}


void ta_begin(ta_Context *context) {
  expect(context->text_width && context->text_height);
  context->failed = 0;
  context->requested_frame_deadline = TA_NO_FRAME_DEADLINE;
  context->repaint_requested = 0;
  context->command_count = 0;
  context->display_count = 0;
  context->glyph_count = 0;
  context->vertex_count = 0;
  context->texture_count = 0;
  context->base_head = context->base_tail = -1;
  context->root = NULL;
  context->root_stack.idx = 0;
  context->root_list.idx = 0;
  context->composition_stack.idx = 0;
  context->focus_order_count = 0;
  context->focus_scope_start = 0;
  context->ui_modal_active = 0;
  context->accessibility_node_count = 0;
  context->accessibility_truncated = 0;
  context->accessibility_parent = -1;
  context->accessibility_group_depth = 0;
  context->accessibility_group_overflow = 0;
  context->accessibility_announcement_count = 0;
  context->accessibility_blocked_count = 0;
  context->scroll_target = NULL;
  context->textbox_caret_rect = ta_rect(0, 0, 0, 0);
  context->hover_root = context->next_hover_root;
  context->next_hover_root = NULL;
  context->cursor = TA_CURSOR_DEFAULT;
  context->mouse_delta.x = context->mouse_pos.x - context->last_mouse_pos.x;
  context->mouse_delta.y = context->mouse_pos.y - context->last_mouse_pos.y;
  context->frame++;
}


static void ta_focus_step(ta_Context *context, int direction) {
  int count = context->focus_order_count;
  int start = context->focus_scope_start;
  int scope_count;
  int index = -1;
  int i;
  if (count <= 0) { return; }
  if (start < 0 || start > count) { start = 0; }
  scope_count = count - start;
  if (scope_count <= 0) { start = 0; scope_count = count; }
  for (i = start; i < start + scope_count; i++) {
    if (context->focus_order[i] == context->focus) {
      index = i - start;
      break;
    }
  }
  if (index < 0) {
    index = direction > 0 ? 0 : scope_count - 1;
  } else {
    index = (index + direction + scope_count) % scope_count;
  }
  ta_set_focus(context, context->focus_order[start + index]);
}


static int compare_zindex(const void *first, const void *second) {
  return (*(ta_Container**) first)->zindex -
    (*(ta_Container**) second)->zindex;
}


static void copy_command_list(ta_Context *context, int head) {
  int index;
  for (index = head; index >= 0; index = context->command_next[index]) {
    if (context->display_count >= context->display_capacity) {
      context->failed = 1;
      return;
    }
    context->display[context->display_count++] = context->commands[index];
  }
}


void ta_end(ta_Context *context) {
  int root_index, root_count;
  /* check stacks */
  expect(context->container_stack.idx == 0);
  expect(context->clip_stack.idx      == 0);
  expect(context->id_stack.idx        == 0);
  expect(context->layout_stack.idx    == 0);
  expect(context->root_stack.idx      == 0);
  /* An unclosed alpha/shape scope cannot be repaired here; keep the frame but
  ** report it so a host does not silently present a half-composited image. */
  if (context->composition_stack.idx != 0) {
    context->failed = 1;
    context->composition_stack.idx = 0;
  }

  /* handle scroll input */
  if (context->scroll_target) {
    ta_Container *target = context->scroll_target;
    float padding = (float) context->style->padding * 2.0f;
    float max_x = target->content_size.x + padding -
      (float) target->body.w;
    float max_y = target->content_size.y + padding -
      (float) target->body.h;
    if (max_x < 0.0f) { max_x = 0.0f; }
    if (max_y < 0.0f) { max_y = 0.0f; }
    target->scroll.x = ta_clamp(target->scroll.x + context->scroll_delta.x,
      0.0f, max_x);
    target->scroll.y = ta_clamp(target->scroll.y + context->scroll_delta.y,
      0.0f, max_y);
  }

  /* Move focus after the whole frame has registered its Tab order. */
  while (context->focus_move > 0) {
    ta_focus_step(context, 1);
    context->focus_move--;
  }
  while (context->focus_move < 0) {
    ta_focus_step(context, -1);
    context->focus_move++;
  }

  /* unset focus if focus id was not touched this frame */
  if (!context->updated_focus) {
    context->focus = 0;
    context->focus_visible = 0;
  }
  context->updated_focus = 0;

  /* bring hover root to front if mouse was pressed */
  if (context->mouse_pressed && context->next_hover_root &&
      context->next_hover_root->zindex < context->last_zindex &&
      context->next_hover_root->zindex >= 0
  ) {
    ta_bring_to_front(context, context->next_hover_root);
  }

  /* reset input state */
  context->key_pressed = 0;
  context->key_released = 0;
  context->key_repeat = 0;
  context->mouse_released = 0;
  if (!(context->mouse_down & TA_MOUSE_LEFT)) {
    context->mouse_pressed_id = 0;
    context->mouse_pressed_rect = ta_rect(0, 0, 0, 0);
    context->mouse_press_cancelled = 0;
    context->ui_pointer_drag_owner = 0;
    context->scrollbar_drag_id = 0;
    context->scrollbar_drag_offset = 0.0f;
  }
  context->edit_event_count = 0;
  context->input_text[0] = '\0';
  context->accessibility_action_count = 0;
  /* An unclosed container scope means the published tree is malformed. Keep
  ** the frame, but report it instead of aborting or guessing a parent. */
  if (context->accessibility_group_depth != 0 ||
      context->accessibility_group_overflow != 0) {
    context->accessibility_truncated = 1;
  }

  /* A popup whose owner was not drawn this frame cannot stay modal. */
  if (context->ui_popup_owner && context->ui_popup_frame != context->frame) {
    context->ui_popup_owner = 0;
  }
  if (!context->ui_popup_owner && !context->ui_modal_owner) {
    context->popup_modal = 0;
  }
  if (context->textbox.id && context->focus != context->textbox.id) {
    memset(&context->textbox, 0, sizeof(context->textbox));
    context->composition_text[0] = '\0';
    context->composition_cursor = 0;
  }
  context->mouse_pressed = 0;
  context->scroll_delta = ta_vec2(0, 0);
  context->last_mouse_pos = context->mouse_pos;

  /* sort root containers by zindex */
  root_count = context->root_list.idx;
  qsort(context->root_list.items, root_count, sizeof(ta_Container*),
    compare_zindex);

  /* Flatten the per-root command lists into one linear display list. Base
  ** commands (a background, for example) come first, then roots in z order.
  ** This is the only ordering step; the painter never sees jumps. */
  context->display_count = 0;
  copy_command_list(context, context->base_head);
  for (root_index = 0; root_index < root_count; root_index++) {
    copy_command_list(context, context->root_list.items[root_index]->head);
  }
}


void ta_set_focus(ta_Context *context, ta_Id id) {
  context->focus = id;
  context->updated_focus = 1;
  context->focus_visible = id != 0;
}


/* 32bit fnv-1a hash */
#define HASH_INITIAL 2166136261

static void hash_bytes(ta_Id *hash_value, const void *data, int byte_count) {
  const unsigned char *bytes = data;
  while (byte_count--) {
    *hash_value = (*hash_value ^ *bytes++) * 16777619;
  }
}


ta_Id ta_get_id(ta_Context *context, const void *data, int size) {
  int stack_index = context->id_stack.idx;
  ta_Id id = (stack_index > 0) ?
    context->id_stack.items[stack_index - 1] : HASH_INITIAL;
  hash_bytes(&id, data, size);
  context->last_id = id;
  return id;
}


void ta_push_id(ta_Context *context, const void *data, int size) {
  push(context->id_stack, ta_get_id(context, data, size));
}


void ta_pop_id(ta_Context *context) {
  pop(context->id_stack);
}


void ta_push_clip_rect(ta_Context *context, ta_Rect rect) {
  ta_Rect previous_clip = ta_get_clip_rect(context);
  push(context->clip_stack, intersect_rects(rect, previous_clip));
}


void ta_pop_clip_rect(ta_Context *context) {
  pop(context->clip_stack);
}


void ta_clip_push(ta_Context *context, ta_Rect rect) {
  ta_GpuCommand *command;
  ta_push_clip_rect(context, rect);
  command = ta_push_command(context, TA_GPU_CLIP_PUSH);
  if (command) {
    ta_Rect clip = ta_get_clip_rect(context);
    command->x = (float) clip.x;
    command->y = (float) clip.y;
    command->w = (float) clip.w;
    command->h = (float) clip.h;
  }
}


void ta_clip_pop(ta_Context *context) {
  if (context->clip_stack.idx == 0) { return; }
  ta_pop_clip_rect(context);
  ta_push_command(context, TA_GPU_CLIP_POP);
}


ta_Rect ta_get_clip_rect(ta_Context *context) {
  /* outside of any container the clip rect is unconstrained; this allows
  ** commands to be drawn before the first window (a background, for example) */
  if (context->clip_stack.idx == 0) { return unclipped_rect; }
  return context->clip_stack.items[context->clip_stack.idx - 1];
}


int ta_check_clip(ta_Context *context, ta_Rect rect) {
  ta_Rect clip_rect = ta_get_clip_rect(context);
  if (rect.x > clip_rect.x + clip_rect.w ||
      rect.x + rect.w < clip_rect.x ||
      rect.y > clip_rect.y + clip_rect.h ||
      rect.y + rect.h < clip_rect.y) { return TA_CLIP_ALL; }
  if (rect.x >= clip_rect.x && rect.x + rect.w <= clip_rect.x + clip_rect.w &&
      rect.y >= clip_rect.y && rect.y + rect.h <= clip_rect.y + clip_rect.h) {
    return 0;
  }
  return TA_CLIP_PART;
}


static void push_layout(ta_Context *context, ta_Rect body, ta_Vec2 scroll) {
  ta_Layout layout;
  int width = 0;
  memset(&layout, 0, sizeof(layout));
  layout.body = ta_rect(body.x - scroll.x, body.y - scroll.y, body.w, body.h);
  layout.max = ta_vec2(-0x1000000, -0x1000000);
  push(context->layout_stack, layout);
  ta_layout_row(context, 1, &width, 0);
}


static ta_Layout* get_layout(ta_Context *context) {
  return &context->layout_stack.items[context->layout_stack.idx - 1];
}


static void pop_container(ta_Context *context) {
  ta_Container *container = ta_get_current_container(context);
  ta_Layout *layout = get_layout(context);
  container->content_size.x = layout->max.x - layout->body.x;
  container->content_size.y = layout->max.y - layout->body.y;
  /* pop container, layout and id */
  pop(context->container_stack);
  pop(context->layout_stack);
  ta_pop_id(context);
}


ta_Container* ta_get_current_container(ta_Context *context) {
  expect(context->container_stack.idx > 0);
  return context->container_stack.items[ context->container_stack.idx - 1 ];
}


static ta_Container* get_container(ta_Context *context, ta_Id id, int options) {
  ta_Container *container;
  /* try to get existing container from pool */
  int index = ta_pool_get(context, context->container_pool, TA_CONTAINERPOOL_SIZE, id);
  if (index >= 0) {
    if (context->containers[index].open || ~options & TA_OPT_CLOSED) {
      ta_pool_update(context, context->container_pool, index);
    }
    return &context->containers[index];
  }
  if (options & TA_OPT_CLOSED) { return NULL; }
  /* container not found in pool: init new container */
  index = ta_pool_init(context, context->container_pool, TA_CONTAINERPOOL_SIZE, id);
  container = &context->containers[index];
  memset(container, 0, sizeof(*container));
  container->head = container->tail = -1;
  container->open = 1;
  ta_bring_to_front(context, container);
  return container;
}


static ta_Container* find_container(ta_Context *context, ta_Id id) {
  int index = ta_pool_get(context, context->container_pool,
    TA_CONTAINERPOOL_SIZE, id);
  return index >= 0 ? &context->containers[index] : NULL;
}


ta_Container* ta_get_container(ta_Context *context, const char *name) {
  ta_Id id = ta_get_id(context, name, strlen(name));
  return get_container(context, id, 0);
}


void ta_bring_to_front(ta_Context *context, ta_Container *container) {
  container->zindex = ++context->last_zindex;
}


/*============================================================================
** pool
**============================================================================*/

int ta_pool_init(ta_Context *context, ta_PoolItem *items, int length, ta_Id id) {
  int index, oldest_index = -1, oldest_frame = context->frame;
  for (index = 0; index < length; index++) {
    if (items[index].last_update < oldest_frame) {
      oldest_frame = items[index].last_update;
      oldest_index = index;
    }
  }
  expect(oldest_index > -1);
  items[oldest_index].id = id;
  ta_pool_update(context, items, oldest_index);
  return oldest_index;
}


int ta_pool_get(ta_Context *context, ta_PoolItem *items, int length, ta_Id id) {
  int index;
  unused(context);
  for (index = 0; index < length; index++) {
    if (items[index].id == id) { return index; }
  }
  return -1;
}


void ta_pool_update(ta_Context *context, ta_PoolItem *items, int index) {
  items[index].last_update = context->frame;
}


/*============================================================================
** input handlers
**============================================================================*/

void ta_set_cursor(ta_Context *context, int shape) {
  if (context) { context->cursor = shape; }
}


int ta_get_cursor(const ta_Context *context) {
  return context ? context->cursor : TA_CURSOR_DEFAULT;
}


static int ta_point_in_rect(ta_Rect rect, ta_Vec2 point) {
  return point.x >= rect.x && point.y >= rect.y &&
    point.x < rect.x + rect.w && point.y < rect.y + rect.h;
}


int ta_control_pressed(const ta_Context *context, ta_Id id, ta_Rect rect) {
  if (!context || !id) { return 0; }
  return (context->mouse_down & TA_MOUSE_LEFT) != 0 &&
    context->mouse_pressed_id == id &&
    !context->mouse_press_cancelled &&
    ta_point_in_rect(rect, context->mouse_pos);
}


int ta_control_released(ta_Context *context, ta_Id id, ta_Rect rect) {
  if (!context || !id) { return 0; }
  return (context->mouse_released & TA_MOUSE_LEFT) != 0 &&
    context->mouse_pressed_id == id &&
    !context->mouse_press_cancelled &&
    ta_mouse_over(context, rect);
}


void ta_input_mousemove(ta_Context *context, int x, int y) {
  if (!context) { return; }
  context->mouse_pos = ta_vec2(x, y);
  if ((context->mouse_down & TA_MOUSE_LEFT) &&
      !context->mouse_press_cancelled &&
      !ta_point_in_rect(context->mouse_pressed_rect, context->mouse_pos)) {
    context->mouse_press_cancelled = 1;
  }
}


void ta_input_mousedown(ta_Context *context, int x, int y, int button) {
  ta_input_mousedown_ex(context, x, y, button, 1);
}


void ta_input_mousedown_ex(ta_Context *context, int x, int y, int button,
  int click_count)
{
  ta_input_mousemove(context, x, y);
  context->mouse_down |= button;
  context->mouse_pressed |= button;
  context->mouse_click_count = click_count > 0 ? click_count : 1;
}


void ta_input_mouseup(ta_Context *context, int x, int y, int button) {
  ta_input_mousemove(context, x, y);
  context->mouse_down &= ~button;
  context->mouse_released |= button;
}


int ta_pointer_drag_active(const ta_Context *context) {
  return context && context->ui_pointer_drag_owner != 0;
}


void ta_cancel_pointer_drag(ta_Context *context) {
  if (!context) { return; }
  context->ui_pointer_drag_owner = 0;
  context->scrollbar_drag_id = 0;
  context->scrollbar_drag_offset = 0.0f;
  context->mouse_down &= ~TA_MOUSE_LEFT;
  context->mouse_pressed &= ~TA_MOUSE_LEFT;
  context->mouse_pressed_id = 0;
}


void ta_input_focus_lost(ta_Context *context) {
  if (!context) { return; }
  context->mouse_down = 0;
  context->mouse_pressed = 0;
  context->mouse_released = 0;
  context->mouse_pressed_id = 0;
  context->mouse_press_cancelled = 0;
  context->key_down = 0;
  context->key_pressed = 0;
  context->key_released = 0;
  context->key_repeat = 0;
  context->scroll_delta = ta_vec2(0, 0);
  context->scroll_target = NULL;
  context->hover = 0;
  context->ui_pointer_drag_owner = 0;
  context->scrollbar_drag_id = 0;
  context->scrollbar_drag_offset = 0.0f;
  context->composition_text[0] = '\0';
  context->composition_cursor = 0;
  context->cursor = TA_CURSOR_DEFAULT;
}


void ta_input_scroll(ta_Context *context, int x, int y) {
  context->scroll_delta.x += x;
  context->scroll_delta.y += y;
}


static void ta_input_push_edit(ta_Context *context, int command, int flags)
{
  ta_EditEvent *event;
  if (context->edit_event_count >= TA_EDIT_EVENT_CAPACITY) { return; }
  event = &context->edit_events[context->edit_event_count++];
  event->command = command;
  event->flags = flags;
  event->text_offset = 0;
  event->text_length = 0;
}


void ta_input_edit(ta_Context *context, ta_EditCommand command) {
  int flags = 0;
  if (!context || command <= 0) { return; }
  if (context->key_down & TA_KEY_SHIFT) { flags |= TA_EDIT_FLAG_SHIFT; }
  if (context->key_down & TA_KEY_ALT) { flags |= TA_EDIT_FLAG_ALT; }
  /* A host that only knows Cmd/Ctrl+Z can keep sending UNDO; Shift turns the
  ** same semantic request into a redo. Native hosts should prefer REDO. */
  if (command == TA_EDIT_UNDO && (flags & TA_EDIT_FLAG_SHIFT)) {
    command = TA_EDIT_REDO;
  }
  if (command == TA_EDIT_TAB) {
    context->focus_move += (flags & TA_EDIT_FLAG_SHIFT) ? -1 : 1;
  }
  ta_input_push_edit(context, command, flags);
}


void ta_input_keydown(ta_Context *context, int key) {
  int edit_flags;
  int modifiers = TA_KEY_SHIFT | TA_KEY_CTRL | TA_KEY_ALT | TA_KEY_SUPER;
  int is_repeat;
  if (!context) { return; }
  is_repeat = (context->key_down & key) != 0 && (key & modifiers) == 0;
  if (is_repeat) {
    context->key_repeat |= key;
  } else {
    context->key_pressed |= key;
  }
  if (!(key & (TA_KEY_SELECT_ALL | TA_KEY_COPY | TA_KEY_CUT |
      TA_KEY_PASTE | TA_KEY_UNDO | TA_KEY_REDO))) {
    context->key_down |= key;
  }
  edit_flags = 0;
  if (context->key_down & TA_KEY_SHIFT) { edit_flags |= TA_EDIT_FLAG_SHIFT; }
  if (context->key_down & TA_KEY_ALT) { edit_flags |= TA_EDIT_FLAG_ALT; }

  if (key & TA_KEY_SELECT_ALL) {
    ta_input_push_edit(context, TA_EDIT_SELECT_ALL, edit_flags);
  }
  if (key & TA_KEY_COPY) {
    ta_input_push_edit(context, TA_EDIT_COPY, edit_flags);
  }
  if (key & TA_KEY_CUT) {
    ta_input_push_edit(context, TA_EDIT_CUT, edit_flags);
  }
  if (key & TA_KEY_PASTE) {
    ta_input_push_edit(context, TA_EDIT_PASTE, edit_flags);
  }
  if (key & TA_KEY_UNDO) {
    ta_input_push_edit(context,
      (edit_flags & TA_EDIT_FLAG_SHIFT) ? TA_EDIT_REDO : TA_EDIT_UNDO,
      edit_flags);
  }
  if (key & TA_KEY_REDO) {
    ta_input_push_edit(context, TA_EDIT_REDO, edit_flags);
  }
  if (key & TA_KEY_BACKSPACE) {
    if (context->key_down & TA_KEY_SUPER) {
      ta_input_push_edit(context, TA_EDIT_DELETE_TO_LINE_START, edit_flags);
    } else if (context->key_down & (TA_KEY_ALT | TA_KEY_CTRL)) {
      ta_input_push_edit(context, TA_EDIT_DELETE_WORD_BACKWARD, edit_flags);
    } else {
      ta_input_push_edit(context, TA_EDIT_BACKSPACE, edit_flags);
    }
  }
  if (key & TA_KEY_DELETE) {
    if (context->key_down & TA_KEY_SUPER) {
      ta_input_push_edit(context, TA_EDIT_DELETE_TO_LINE_END, edit_flags);
    } else if (context->key_down & (TA_KEY_ALT | TA_KEY_CTRL)) {
      ta_input_push_edit(context, TA_EDIT_DELETE_WORD_FORWARD, edit_flags);
    } else {
      ta_input_push_edit(context, TA_EDIT_DELETE, edit_flags);
    }
  }
  if (key & TA_KEY_LEFT) {
    if (context->key_down & TA_KEY_SUPER) {
      ta_input_push_edit(context, TA_EDIT_MOVE_LINE_START, edit_flags);
    } else if (context->key_down & (TA_KEY_ALT | TA_KEY_CTRL)) {
      ta_input_push_edit(context, TA_EDIT_MOVE_WORD_LEFT, edit_flags);
    } else {
      ta_input_push_edit(context, TA_EDIT_MOVE_LEFT, edit_flags);
    }
  }
  if (key & TA_KEY_RIGHT) {
    if (context->key_down & TA_KEY_SUPER) {
      ta_input_push_edit(context, TA_EDIT_MOVE_LINE_END, edit_flags);
    } else if (context->key_down & (TA_KEY_ALT | TA_KEY_CTRL)) {
      ta_input_push_edit(context, TA_EDIT_MOVE_WORD_RIGHT, edit_flags);
    } else {
      ta_input_push_edit(context, TA_EDIT_MOVE_RIGHT, edit_flags);
    }
  }
  if (key & TA_KEY_HOME) {
    if (context->key_down & (TA_KEY_SUPER | TA_KEY_CTRL)) {
      ta_input_push_edit(context, TA_EDIT_MOVE_DOCUMENT_START, edit_flags);
    } else {
      ta_input_push_edit(context, TA_EDIT_MOVE_LINE_START, edit_flags);
    }
  }
  if (key & TA_KEY_END) {
    if (context->key_down & (TA_KEY_SUPER | TA_KEY_CTRL)) {
      ta_input_push_edit(context, TA_EDIT_MOVE_DOCUMENT_END, edit_flags);
    } else {
      ta_input_push_edit(context, TA_EDIT_MOVE_LINE_END, edit_flags);
    }
  }
  if (key & TA_KEY_RETURN) {
    ta_input_push_edit(context, TA_EDIT_INSERT_NEWLINE, edit_flags);
  }
  if (key & TA_KEY_ESCAPE) {
    ta_input_push_edit(context, TA_EDIT_CANCEL, edit_flags);
  }
  if (key & TA_KEY_TAB) {
    context->focus_move += (edit_flags & TA_EDIT_FLAG_SHIFT) ? -1 : 1;
    ta_input_push_edit(context, TA_EDIT_TAB, edit_flags);
  }
  if (key & TA_KEY_UP) {
    ta_input_push_edit(context, TA_EDIT_MOVE_UP, edit_flags);
  }
  if (key & TA_KEY_DOWN) {
    ta_input_push_edit(context, TA_EDIT_MOVE_DOWN, edit_flags);
  }
  if (key & TA_KEY_PAGE_UP) {
    ta_input_push_edit(context, TA_EDIT_MOVE_PAGE_UP, edit_flags);
  }
  if (key & TA_KEY_PAGE_DOWN) {
    ta_input_push_edit(context, TA_EDIT_MOVE_PAGE_DOWN, edit_flags);
  }
}


void ta_input_keyup(ta_Context *context, int key) {
  context->key_down &= ~key;
  context->key_released |= key;
}


void ta_input_text(ta_Context *context, const char *text) {
  size_t current;
  size_t length;
  size_t offset = 0;
  size_t added_bytes = 0;
  size_t capacity;
  if (!context) { return; }
  context->composition_text[0] = '\0';
  context->composition_cursor = 0;
  if (!text || !text[0]) { return; }
  current = strlen(context->input_text);
  length = strlen(text);
  capacity = sizeof(context->input_text) - 1;
  if (current > capacity) { current = capacity; }
  while (offset < length) {
    ta_Utf8Codepoint decoded;
    if (!ta_utf8_decode(text, length, offset, &decoded)) { break; }
    if (decoded.size > capacity - current - added_bytes) { break; }
    added_bytes += decoded.size;
    offset += decoded.size;
  }
  if (added_bytes == 0) { return; }
  memcpy(context->input_text + current, text, added_bytes);
  context->input_text[current + added_bytes] = '\0';

  /* Consecutive text from one frame coalesces into one ordered event. A
  ** command between text calls keeps them separate, so insert/delete order is
  ** preserved instead of silently moving all typing to the start of a frame. */
  if (context->edit_event_count > 0) {
    ta_EditEvent *last =
      &context->edit_events[context->edit_event_count - 1];
    if (last->command == TA_EDIT_INSERT_TEXT &&
        last->text_offset + last->text_length == (int) current) {
      last->text_length += (int) added_bytes;
      return;
    }
  }
  if (context->edit_event_count < TA_EDIT_EVENT_CAPACITY) {
    ta_EditEvent *event =
      &context->edit_events[context->edit_event_count++];
    event->command = TA_EDIT_INSERT_TEXT;
    event->flags = 0;
    event->text_offset = (int) current;
    event->text_length = (int) added_bytes;
  }
}


void ta_input_composition(ta_Context *context, const char *text, int cursor) {
  size_t length;
  size_t offset = 0;
  size_t added_bytes = 0;
  size_t capacity;
  if (!context) { return; }
  if (!text || !text[0]) {
    context->composition_text[0] = '\0';
    context->composition_cursor = 0;
    return;
  }
  length = strlen(text);
  capacity = sizeof(context->composition_text) - 1;
  while (offset < length) {
    ta_Utf8Codepoint decoded;
    if (!ta_utf8_decode(text, length, offset, &decoded)) { break; }
    if (decoded.size > capacity - added_bytes) { break; }
    added_bytes += decoded.size;
    offset += decoded.size;
  }
  memcpy(context->composition_text, text, added_bytes);
  context->composition_text[added_bytes] = '\0';
  if (cursor < 0) { cursor = 0; }
  if ((size_t) cursor > added_bytes) { cursor = (int) added_bytes; }
  context->composition_cursor = (uint32_t) cursor;
}


int ta_textbox_caret_rect(const ta_Context *context, ta_Rect *output) {
  if (!context || !output) { return 0; }
  *output = context->textbox_caret_rect;
  return output->w > 0 && output->h > 0;
}


int ta_textbox_spellcheck_ranges(const ta_Context *context,
  ta_SpellRange *output, int capacity)
{
  int count;
  if (!context || !context->spellcheck_state.is_checked) { return 0; }
  count = context->spellcheck_state.range_count;
  if (count < 0) { count = 0; }
  if (count > TA_SPELLCHECK_RANGE_CAPACITY) {
    count = TA_SPELLCHECK_RANGE_CAPACITY;
  }
  if (!output || capacity <= 0) { return count; }
  if (count > capacity) { count = capacity; }
  memcpy(output, context->spellcheck_state.ranges,
    (size_t) count * sizeof(*output));
  return count;
}



/*============================================================================
** display list
**============================================================================*/

ta_GpuCommand* ta_push_command(ta_Context *context, ta_GpuCommandType type) {
  int index;
  ta_GpuCommand *command;
  if (context->failed || context->command_count >= context->command_capacity) {
    context->failed = 1;
    memset(&context->overflow_command, 0, sizeof(context->overflow_command));
    context->overflow_command.type = type;
    context->overflow_command.texture = TA_GPU_NO_TEXTURE;
    return &context->overflow_command;
  }
  index = context->command_count++;
  command = &context->commands[index];
  memset(command, 0, sizeof(*command));
  command->type = type;
  command->texture = TA_GPU_NO_TEXTURE;
  context->command_next[index] = -1;
  if (context->root) {
    if (context->root->head < 0) { context->root->head = index; }
    else { context->command_next[context->root->tail] = index; }
    context->root->tail = index;
  } else {
    if (context->base_head < 0) { context->base_head = index; }
    else { context->command_next[context->base_tail] = index; }
    context->base_tail = index;
  }
  return command;
}


ta_GpuCommand* ta_get_last_command(ta_Context *context) {
  int command_index;
  if (!context || context->failed) { return NULL; }
  command_index = context->root ? context->root->tail : context->base_tail;
  if (command_index < 0 || command_index >= context->command_count) {
    return NULL;
  }
  return &context->commands[command_index];
}


void ta_set_last_command_flags(ta_Context *context,
  ta_GpuCommandFlags flags)
{
  ta_GpuCommand *command = ta_get_last_command(context);
  if (command) { command->flags = flags; }
}


void ta_add_last_command_flags(ta_Context *context,
  ta_GpuCommandFlags flags)
{
  ta_GpuCommand *command = ta_get_last_command(context);
  if (command) { command->flags |= flags; }
}


static uint32_t pack_color(ta_Color color) {
  return (uint32_t) color.r |
         ((uint32_t) color.g << 8) |
         ((uint32_t) color.b << 16) |
         ((uint32_t) color.a << 24);
}


static int shape_style_padding(float outline_width, float glow_radius) {
  float radius = outline_width > glow_radius ? outline_width : glow_radius;
  if (radius <= 0.0f) { return 0; }
  if (radius > 100000.0f) { radius = 100000.0f; }
  return (int) (radius + 0.999f) + 1;
}


static ta_Rect expand_rect_bounds(ta_Rect rect, int padding) {
  int64_t min_x, min_y, max_x, max_y;
  if (rect.w <= 0 || rect.h <= 0 || padding <= 0) { return rect; }
  min_x = (int64_t) rect.x - padding;
  min_y = (int64_t) rect.y - padding;
  max_x = (int64_t) rect.x + rect.w + padding;
  max_y = (int64_t) rect.y + rect.h + padding;
  if (min_x < -2147483647LL) { min_x = -2147483647LL; }
  if (min_y < -2147483647LL) { min_y = -2147483647LL; }
  if (max_x > 2147483647LL) { max_x = 2147483647LL; }
  if (max_y > 2147483647LL) { max_y = 2147483647LL; }
  if (max_x - min_x > 2147483647LL) {
    max_x = min_x + 2147483647LL;
  }
  if (max_y - min_y > 2147483647LL) {
    max_y = min_y + 2147483647LL;
  }
  rect.x = (int) min_x;
  rect.y = (int) min_y;
  rect.w = (int) (max_x - min_x);
  rect.h = (int) (max_y - min_y);
  return rect;
}


static ta_Rect composition_child_bounds(ta_Context *context,
  int begin_command_index)
{
  ta_Rect bounds = ta_rect(0, 0, 0, 0);
  int command_index;
  if (begin_command_index < 0) { return bounds; }
  for (command_index = begin_command_index + 1;
      command_index < context->command_count; command_index++) {
    const ta_GpuCommand *command = &context->commands[command_index];
    switch (command->type) {
      case TA_GPU_CLIP_SET:
      case TA_GPU_CLIP_PUSH:
      case TA_GPU_CLIP_POP:
      case TA_GPU_TRANSFORM_PUSH:
      case TA_GPU_TRANSFORM_POP:
      case TA_GPU_SHAPES_BEGIN:
      case TA_GPU_ALPHA_BEGIN:
        break;
      case TA_GPU_NONE:
      default:
        if (command->w > 0.0f && command->h > 0.0f) {
          bounds = union_rects(bounds, ta_rect((int) command->x,
            (int) command->y, (int) command->w, (int) command->h));
        }
        break;
    }
  }
  return bounds;
}


static ta_GpuCommand *begin_composition(ta_Context *context,
  ta_GpuCommandType type)
{
  int command_index = -1;
  ta_GpuCommand *command = NULL;
  ta_CompositionScope *scope;
  if (!context->failed &&
      context->composition_stack.idx < TA_COMPOSITIONSTACK_SIZE) {
    command_index = context->command_count;
    command = ta_push_command(context, type);
    if (context->failed) {
      command_index = -1;
      command = NULL;
    }
  } else {
    context->failed = 1;
  }
  if (context->composition_stack.idx < TA_COMPOSITIONSTACK_SIZE) {
    scope = &context->composition_stack.items[
      context->composition_stack.idx++];
    scope->command_index = command_index;
    scope->kind = type;
    scope->bounds = ta_rect(0, 0, 0, 0);
    scope->container = context->root;
  }
  return command;
}


static void end_composition(ta_Context *context, ta_GpuCommandType begin_type,
  ta_GpuCommandType end_type)
{
  ta_CompositionScope scope;
  ta_GpuCommand *begin_command = NULL;
  ta_Rect bounds = ta_rect(0, 0, 0, 0);
  if (context->composition_stack.idx <= 0 ||
      context->composition_stack.items[
        context->composition_stack.idx - 1].kind != (int) begin_type) {
    context->failed = 1;
    return;
  }
  scope = context->composition_stack.items[
    --context->composition_stack.idx];
  if (scope.container != context->root) {
    /* A scope cannot cross a root boundary: flattening reorders roots, so the
    ** children would paint outside the group. Drop the frame instead. */
    context->failed = 1;
    return;
  }
  if (scope.command_index >= 0 &&
      scope.command_index < context->command_count) {
    begin_command = &context->commands[scope.command_index];
    bounds = composition_child_bounds(context, scope.command_index);
    if (begin_type == TA_GPU_SHAPES_BEGIN) {
      bounds = expand_rect_bounds(bounds,
        shape_style_padding(begin_command->p0, begin_command->p1));
    }
    begin_command->x = (float) bounds.x;
    begin_command->y = (float) bounds.y;
    begin_command->w = (float) bounds.w;
    begin_command->h = (float) bounds.h;
  }
  {
    ta_GpuCommand *end_command = ta_push_command(context, end_type);
    if (end_command) {
      end_command->x = (float) bounds.x;
      end_command->y = (float) bounds.y;
      end_command->w = (float) bounds.w;
      end_command->h = (float) bounds.h;
    }
  }
}


void ta_begin_alpha(ta_Context *context, float opacity) {
  ta_GpuCommand *command;
  float clamped = opacity;
  if (clamped < 0.0f) { clamped = 0.0f; }
  if (clamped > 1.0f) { clamped = 1.0f; }
  command = begin_composition(context, TA_GPU_ALPHA_BEGIN);
  if (command) {
    command->p0 = clamped;
  }
}


void ta_end_alpha(ta_Context *context) {
  end_composition(context, TA_GPU_ALPHA_BEGIN, TA_GPU_ALPHA_END);
}


void ta_begin_shapes(ta_Context *context, ta_Color fill, ta_Color outline,
  float outline_width, float glow_radius)
{
  ta_GpuCommand *command = begin_composition(context, TA_GPU_SHAPES_BEGIN);
  if (command) {
    command->color = fill;
    command->data0 = pack_color(outline);
    command->p0 = outline_width;
    command->p1 = glow_radius;
  }
}


void ta_end_shapes(ta_Context *context) {
  end_composition(context, TA_GPU_SHAPES_BEGIN, TA_GPU_SHAPES_END);
}


ta_GpuCommand* ta_push_glyphs(ta_Context *context, ta_Rect bounds,
  ta_TextureId texture, ta_Color color, const ta_Glyph *glyphs, int count)
{
  int first_glyph;
  ta_GpuCommand *command;
  if (count <= 0) { return NULL; }
  if (context->failed || context->glyph_count > context->glyph_capacity - count) {
    context->failed = 1;
    return NULL;
  }
  first_glyph = context->glyph_count;
  memcpy(&context->glyphs[first_glyph], glyphs, count * sizeof(*glyphs));
  context->glyph_count += count;
  command = ta_push_command(context, TA_GPU_GLYPHS);
  command->x = (float) bounds.x;
  command->y = (float) bounds.y;
  command->w = (float) bounds.w;
  command->h = (float) bounds.h;
  command->texture = texture;
  command->color = color;
  command->data0 = (uint32_t) first_glyph;
  command->data1 = (uint32_t) count;
  return command;
}


ta_GpuCommand* ta_push_texture(ta_Context *context, ta_Rect rect,
  ta_TextureId texture, ta_Color tint,
  float u0, float v0, float u1, float v1)
{
  ta_GpuCommand *command = ta_push_command(context, TA_GPU_TEXTURE);
  command->x = (float) rect.x;
  command->y = (float) rect.y;
  command->w = (float) rect.w;
  command->h = (float) rect.h;
  command->texture = texture;
  command->color = tint;
  command->p0 = u0;
  command->p1 = v0;
  command->p2 = u1;
  command->p3 = v1;
  return command;
}


void ta_texture_used(ta_Context *context, ta_TextureId texture, uint64_t revision) {
  int texture_index;
  for (texture_index = 0; texture_index < context->texture_count;
      texture_index++) {
    if (context->textures[texture_index].id == texture) {
      context->textures[texture_index].revision = revision;
      return;
    }
  }
  if (context->texture_count >= context->texture_capacity) {
    context->failed = 1;
    return;
  }
  context->textures[context->texture_count].id = texture;
  context->textures[context->texture_count].revision = revision;
  context->texture_count++;
}


int ta_next_command(ta_Context *context, ta_GpuCommand **command) {
  int index;
  if (context->display_count == 0) { return 0; }
  if (*command == NULL) {
    *command = &context->display[0];
    return 1;
  }
  index = (int) (*command - context->display) + 1;
  if (index >= context->display_count) { return 0; }
  *command = &context->display[index];
  return 1;
}


void ta_get_frame(ta_Context *context, ta_Frame *frame) {
  memset(frame, 0, sizeof(*frame));
  frame->commands = context->display;
  frame->command_count = (uint32_t) context->display_count;
  frame->vertices = context->vertices;
  frame->vertex_count = (uint32_t) context->vertex_count;
  frame->glyphs = context->glyphs;
  frame->glyph_count = (uint32_t) context->glyph_count;
  frame->textures = context->textures;
  frame->texture_count = (uint32_t) context->texture_count;
  frame->frame_id = (uint64_t) context->frame;
  frame->failed = context->failed;
  if (context->failed) { frame->flags |= TA_FRAME_INVALID; }
}


static void set_command_rect(ta_GpuCommand *command, ta_Rect rect) {
  command->x = (float) rect.x;
  command->y = (float) rect.y;
  command->w = (float) rect.w;
  command->h = (float) rect.h;
}


void ta_set_clip(ta_Context *context, ta_Rect rect) {
  ta_GpuCommand *command = ta_push_command(context, TA_GPU_CLIP_SET);
  set_command_rect(command, rect);
}


void ta_draw_rect(ta_Context *context, ta_Rect rect, ta_Color color) {
  ta_GpuCommand *command;
  rect = intersect_rects(rect, ta_get_clip_rect(context));
  if (rect.w > 0 && rect.h > 0) {
    command = ta_push_command(context, TA_GPU_RECT);
    set_command_rect(command, rect);
    command->color = color;
    command->p0 = 0.0f;
    if (color.a == 255) {
      command->flags |= TA_GPU_FLAG_OPAQUE;
    }
  }
}


void ta_draw_box(ta_Context *context, ta_Rect rect, ta_Color color) {
  ta_draw_rect(context, ta_rect(rect.x + 1, rect.y, rect.w - 2, 1), color);
  ta_draw_rect(context, ta_rect(rect.x + 1, rect.y + rect.h - 1, rect.w - 2, 1), color);
  ta_draw_rect(context, ta_rect(rect.x, rect.y, 1, rect.h), color);
  ta_draw_rect(context, ta_rect(rect.x + rect.w - 1, rect.y, 1, rect.h), color);
}


void ta_draw_text(ta_Context *context, ta_Font font, const char *string, int length,
  ta_Vec2 position, ta_Color color)
{
  ta_Rect rect = ta_rect(
    position.x, position.y, context->text_width(font, string, length), context->text_height(font));
  int clip_result = ta_check_clip(context, rect);
  if (clip_result == TA_CLIP_ALL) { return; }
  /* A partial text run gets a real painter clip. An absolute CLIP_SET here
  ** would clobber a surrounding scroll-viewport clip and is the reason a
  ** label inside a panel could leak into the next panel's paint. */
  if (clip_result == TA_CLIP_PART) { ta_clip_push(context, rect); }
  if (length < 0) { length = (int) strlen(string); }
  if (context->text && context->text->draw_text) {
    context->text->draw_text(context->text->user, context, font, string, length, position, color, rect);
  } else {
    /* no text service: keep layout/commands visible for debugging */
    ta_draw_rect(context, rect, color);
  }
  if (clip_result == TA_CLIP_PART) { ta_clip_pop(context); }
}


void ta_draw_icon(ta_Context *context, int id, ta_Rect rect, ta_Color color) {
  int clip_result = ta_check_clip(context, rect);
  if (clip_result == TA_CLIP_ALL) { return; }
  if (clip_result == TA_CLIP_PART) { ta_clip_push(context, rect); }
  if (context->text && context->text->draw_icon) {
    context->text->draw_icon(context->text->user, context, id, rect, color);
  } else {
    ta_draw_rect(context, rect, color);
  }
  if (clip_result == TA_CLIP_PART) { ta_clip_pop(context); }
}


/*============================================================================
** layout
**============================================================================*/

enum { RELATIVE = 1, ABSOLUTE = 2 };


void ta_layout_begin_column(ta_Context *context) {
  push_layout(context, ta_layout_next(context), ta_vec2(0, 0));
}


void ta_layout_end_column(ta_Context *context) {
  ta_Layout *parent, *child;
  child = get_layout(context);
  pop(context->layout_stack);
  /* inherit position/next_row/max from child layout if they are greater */
  parent = get_layout(context);
  parent->position.x = ta_max(parent->position.x,
    child->position.x + child->body.x - parent->body.x);
  parent->next_row = ta_max(parent->next_row,
    child->next_row + child->body.y - parent->body.y);
  parent->max.x = ta_max(parent->max.x, child->max.x);
  parent->max.y = ta_max(parent->max.y, child->max.y);
}


void ta_layout_row(ta_Context *context, int items, const int *widths, int height) {
  ta_Layout *layout = get_layout(context);
  if (widths) {
    expect(items <= TA_MAX_WIDTHS);
    memcpy(layout->widths, widths, items * sizeof(widths[0]));
  }
  layout->items = items;
  layout->position = ta_vec2(layout->indent, layout->next_row);
  layout->size.y = height;
  layout->item_index = 0;
  /* a plain row replaces any pending flex rectangles */
  layout->solved_count = 0;
  layout->solved_index = 0;
}


int ta_layout_flex(ta_Context *context, int items,
  const ta_FlexItem *flex_items, int height, const ta_FlexOptions *options)
{
  ta_Layout *layout = get_layout(context);
  ta_Style *style = context->style;
  ta_FlexOptions defaults;
  ta_Rect row;
  int measured = 0;

  layout->solved_count = 0;
  layout->solved_index = 0;
  if (items <= 0 || !flex_items) {
    ta_layout_row(context, items > 0 ? items : 1, NULL, height);
    return 0;
  }
  /* The solved rects live in fixed storage. Refusing is better than silently
  ** laying out a different row than the caller asked for; the plain row keeps
  ** the layout usable so the frame still completes. */
  if (items > TA_MAX_WIDTHS) {
    ta_layout_row(context, TA_MAX_WIDTHS, NULL, height);
    return 0;
  }
  if (!options) {
    memset(&defaults, 0, sizeof(defaults));
    options = &defaults;
  }

  row = ta_rect(layout->indent, layout->next_row,
    layout->body.w - layout->indent, height);
  if (row.w < 0) { row.w = 0; }

  if (height <= 0) {
    /* content height: the caller asked the row to size itself */
    ta_flex_measure(row, options, flex_items, items, NULL, &measured);
    if (measured <= 0) {
      measured = style->size.y + style->padding * 2;
    }
    row.h = measured;
  }

  if (!ta_flex_layout(row, options, flex_items, items, layout->solved_rects)) {
    ta_layout_row(context, items, NULL, row.h);
    return 0;
  }
  layout->items = items;
  layout->item_index = 0;
  layout->size.y = row.h;
  layout->solved_count = items;
  layout->solved_index = 0;
  layout->next_row = ta_max(layout->next_row, row.y + row.h + style->spacing);
  return 1;
}


int ta_layout_grid(ta_Context *context, int items,
  const ta_GridOptions *grid_options,
  const ta_GridTrack *columns, int column_count,
  const ta_GridTrack *rows, int row_count,
  const ta_GridPlacement *placements, int height)
{
  ta_Layout *layout = get_layout(context);
  ta_Style *style = context->style;
  ta_Rect block;
  int padding;
  int computed = 0;
  int i;

  layout->solved_count = 0;
  layout->solved_index = 0;
  if (!grid_options || !columns || !rows || !placements ||
      column_count <= 0 || row_count <= 0 || items <= 0) {
    ta_layout_row(context, 1, NULL, height);
    return 0;
  }
  if (items > TA_MAX_WIDTHS) {
    ta_layout_row(context, TA_MAX_WIDTHS, NULL, height);
    return 0;
  }

  block = ta_rect(layout->indent, layout->next_row,
    layout->body.w - layout->indent, height);
  if (block.w < 0) { block.w = 0; }

  padding = grid_options->padding > 0 ? grid_options->padding : 0;
  if (height <= 0) {
    /* content height: what the fixed tracks ask for */
    int row_gap = grid_options->row_gap > 0 ? grid_options->row_gap : 0;
    for (i = 0; i < row_count; i++) {
      if (rows[i].fixed > 0) { computed += rows[i].fixed; }
    }
    computed += row_gap * (row_count - 1) + padding * 2;
    if (computed <= 0) { computed = style->size.y + style->padding * 2; }
    block.h = computed;
  }

  if (!ta_grid_layout(block, grid_options, columns, column_count, rows,
      row_count, placements, items, layout->solved_rects)) {
    ta_layout_row(context, items, NULL, block.h);
    return 0;
  }
  layout->items = items;
  layout->item_index = 0;
  layout->size.y = block.h;
  layout->solved_count = items;
  layout->solved_index = 0;
  layout->next_row = ta_max(layout->next_row, block.y + block.h +
    style->spacing);
  return 1;
}


void ta_layout_width(ta_Context *context, int width) {
  get_layout(context)->size.x = width;
}


void ta_layout_height(ta_Context *context, int height) {
  get_layout(context)->size.y = height;
}


void ta_layout_set_next(ta_Context *context, ta_Rect rect, int relative) {
  ta_Layout *layout = get_layout(context);
  layout->next = rect;
  layout->next_type = relative ? RELATIVE : ABSOLUTE;
}


ta_Rect ta_layout_next(ta_Context *context) {
  ta_Layout *layout = get_layout(context);
  ta_Style *style = context->style;
  ta_Rect result;

  if (layout->next_type) {
    /* handle rect set by `ta_layout_set_next` */
    int next_type = layout->next_type;
    layout->next_type = 0;
    result = layout->next;
    if (next_type == ABSOLUTE) { return (context->last_rect = result); }

  } else if (layout->solved_count > 0) {
    /* solved flex row: hand out its rectangles in order, then an empty one
    ** past the end so an over-consuming caller stays inside the row */
    if (layout->solved_index < layout->solved_count) {
      result = layout->solved_rects[layout->solved_index++];
    } else {
      result = layout->solved_rects[layout->solved_count - 1];
      result.x += result.w;
      result.w = 0;
    }
    result.x += layout->body.x;
    result.y += layout->body.y;
    layout->max.x = ta_max(layout->max.x, result.x + result.w);
    layout->max.y = ta_max(layout->max.y, result.y + result.h);
    return (context->last_rect = result);

  } else {
    /* handle next row */
    if (layout->item_index == layout->items) {
      ta_layout_row(context, layout->items, NULL, layout->size.y);
    }

    /* position */
    result.x = layout->position.x;
    result.y = layout->position.y;

    /* size */
    result.w = layout->items > 0 ? layout->widths[layout->item_index] : layout->size.x;
    result.h = layout->size.y;
    if (result.w == 0) { result.w = style->size.x + style->padding * 2; }
    if (result.h == 0) { result.h = style->size.y + style->padding * 2; }
    if (result.w <  0) { result.w += layout->body.w - result.x + 1; }
    if (result.h <  0) { result.h += layout->body.h - result.y + 1; }

    layout->item_index++;
  }

  /* update position */
  layout->position.x += result.w + style->spacing;
  layout->next_row = ta_max(layout->next_row, result.y + result.h + style->spacing);

  /* apply body offset */
  result.x += layout->body.x;
  result.y += layout->body.y;

  /* update max position */
  layout->max.x = ta_max(layout->max.x, result.x + result.w);
  layout->max.y = ta_max(layout->max.y, result.y + result.h);

  return (context->last_rect = result);
}


/*============================================================================
** controls
**============================================================================*/

static int in_hover_root(ta_Context *context) {
  int stack_index = context->container_stack.idx;
  while (stack_index--) {
    if (context->container_stack.items[stack_index] == context->hover_root) {
      return 1;
    }
    /* stop searching when the current root container is reached; panels are
    ** part of the root's command stream, not separate roots */
    if (context->container_stack.items[stack_index]->is_root) { break; }
  }
  return 0;
}


void ta_draw_control_frame(ta_Context *context, ta_Id id, ta_Rect rect,
  int color_index, int options)
{
  if (options & TA_OPT_NOFRAME) { return; }
  color_index += (context->focus == id) ? 2 : (context->hover == id) ? 1 : 0;
  context->draw_frame(context, rect, color_index);
}


void ta_draw_control_text(ta_Context *context, const char *string, ta_Rect rect,
  int color_index, int options)
{
  ta_Vec2 position;
  ta_Font font = context->style->font;
  int label_width = context->text_width(font, string, -1);
  ta_push_clip_rect(context, rect);
  position.y = rect.y + (rect.h - context->text_height(font)) / 2;
  if (options & TA_OPT_ALIGNCENTER) {
    position.x = rect.x + (rect.w - label_width) / 2;
  } else if (options & TA_OPT_ALIGNRIGHT) {
    position.x = rect.x + rect.w - label_width - context->style->padding;
  } else {
    position.x = rect.x + context->style->padding;
  }
  ta_draw_text(context, font, string, -1, position, context->style->colors[color_index]);
  ta_pop_clip_rect(context);
}


int ta_mouse_over(ta_Context *context, ta_Rect rect) {
  if (!rect_overlaps_vec2(rect, context->mouse_pos) ||
      !rect_overlaps_vec2(ta_get_clip_rect(context), context->mouse_pos)) {
    return 0;
  }
  /* A host may paint a full-window UI without opening a container first.
  ** In that case there is no hover root to gate against, so the clip rect
  ** is the only authority. Windowed UI keeps the existing root rule. */
  if (context->root_list.idx == 0) { return 1; }
  return in_hover_root(context);
}


void ta_update_control(ta_Context *context, ta_Id id, ta_Rect rect, int options) {
  int mouse_over = ta_mouse_over(context, rect);
  int i;

  /* Disabled controls are not focusable: do not refresh focus for them, so a
  ** control that becomes disabled releases focus at the end of the frame. */
  if (options & TA_OPT_NOINTERACT) {
    if (context->hover == id) { context->hover = 0; }
    return;
  }
  /* While a control owns a pointer drag, nothing underneath it may hover,
  ** take focus or react to the press. The owner itself still updates. */
  if (context->ui_pointer_drag_owner &&
      context->ui_pointer_drag_owner != id) {
    if (context->hover == id) { context->hover = 0; }
    return;
  }
  if (context->focus == id) { context->updated_focus = 1; }
  if (context->popup_modal) {
    int modal_allows = context->ui_modal_active &&
      context->ui_modal_owner != 0 &&
      (context->ui_popup_owner == 0 ||
       context->ui_popup_owner == context->ui_modal_owner);
    if (!(options & TA_OPT_POPUP_CHILD) && !modal_allows) {
      int index;
      int seen = 0;
      for (index = 0; index < context->accessibility_blocked_count; index++) {
        if (context->accessibility_blocked_ids[index] == id) { seen = 1; break; }
      }
      if (!seen && context->accessibility_blocked_count <
          TA_FOCUS_ORDER_CAPACITY) {
        context->accessibility_blocked_ids[
          context->accessibility_blocked_count++] = id;
      }
      return;
    }
  }
  if ((options & TA_OPT_FOCUSABLE) &&
      context->focus_order_count < TA_FOCUS_ORDER_CAPACITY) {
    for (i = 0; i < context->focus_order_count; i++) {
      if (context->focus_order[i] == id) { break; }
    }
    if (i == context->focus_order_count) {
      context->focus_order[context->focus_order_count++] = id;
    }
  }
  if (mouse_over && !context->mouse_down) { context->hover = id; }
  if (mouse_over && (context->mouse_pressed & TA_MOUSE_LEFT)) {
    ta_set_focus(context, id);
    context->focus_visible = 0;
    context->mouse_pressed_id = id;
    context->mouse_pressed_rect = rect;
    context->mouse_press_cancelled = 0;
  }
  if ((context->mouse_down & TA_MOUSE_LEFT) &&
      context->mouse_pressed_id == id && !mouse_over) {
    context->mouse_press_cancelled = 1;
  }

  if (context->focus == id) {
    /* Focus survives mouse release so keyboard activation and Tab traversal
    ** have a stable owner. A press outside the control still clears it. */
    if (context->mouse_pressed && !mouse_over) { ta_set_focus(context, 0); }
  }

  if (context->hover == id && !mouse_over) {
    context->hover = 0;
  }
}


void ta_text(ta_Context *context, const char *text) {
  const char *start, *end, *scan = text;
  int width = -1;
  ta_Font font = context->style->font;
  ta_Color color = context->style->colors[TA_COLOR_TEXT];
  ta_layout_begin_column(context);
  ta_layout_row(context, 1, &width, context->text_height(font));
  do {
    ta_Rect rect = ta_layout_next(context);
    int line_width = 0;
    start = end = scan;
    do {
      const char* word = scan;
      while (*scan && *scan != ' ' && *scan != '\n') { scan++; }
      line_width += context->text_width(font, word, scan - word);
      if (line_width > rect.w && end != start) { break; }
      line_width += context->text_width(font, scan, 1);
      end = scan++;
    } while (*end && *end != '\n');
    ta_draw_text(context, font, start, end - start, ta_vec2(rect.x, rect.y), color);
    scan = end + 1;
  } while (*end);
  ta_layout_end_column(context);
}


void ta_label(ta_Context *context, const char *text) {
  ta_draw_control_text(context, text, ta_layout_next(context), TA_COLOR_TEXT, 0);
}


int ta_button_ex(ta_Context *context, const char *label, int icon, int options) {
  int result = 0;
  ta_Id id = label ? ta_get_id(context, label, strlen(label))
                   : ta_get_id(context, &icon, sizeof(icon));
  ta_Rect rect = ta_layout_next(context);
  int interactive = !(options & TA_OPT_NOINTERACT);
  int activated = 0;
  int accessibility_pressed;
  ta_update_control(context, id, rect,
    options | (interactive ? TA_OPT_FOCUSABLE : 0));
  accessibility_pressed = interactive &&
    ta_accessibility_consume_press(context, id);
  /* A click activates only when press and release land on the same control.
  ** Keyboard activation uses Enter or the Space release. */
  if (interactive) {
    activated = accessibility_pressed ||
      ta_control_released(context, id, rect) ||
      (context->focus == id &&
        ((context->key_released & TA_KEY_SPACE) ||
         (context->key_pressed & TA_KEY_RETURN)));
  }
  if (activated) { result |= TA_RES_SUBMIT; }
  {
    ta_AccessibilityNode *node = ta_accessibility_register(context, id,
      TA_ACCESSIBILITY_ROLE_BUTTON, rect, label, NULL);
    if (node) {
      node->is_focused = context->focus == id;
      node->is_disabled = !interactive;
    }
  }
  /* draw */
  ta_draw_control_frame(context, id, rect, TA_COLOR_BUTTON, options);
  if (label) { ta_draw_control_text(context, label, rect, TA_COLOR_TEXT, options); }
  if (icon) { ta_draw_icon(context, icon, rect, context->style->colors[TA_COLOR_TEXT]); }
  return result;
}


int ta_checkbox(ta_Context *context, const char *label, int *state) {
  int result = 0;
  ta_Id id = ta_get_id(context, &state, sizeof(state));
  ta_Rect rect = ta_layout_next(context);
  ta_Rect box = ta_rect(rect.x, rect.y, rect.h, rect.h);
  ta_update_control(context, id, rect, TA_OPT_FOCUSABLE);
  /* Toggle on a completed click or Space release, not on mouse down. */
  if (ta_accessibility_consume_press(context, id) ||
      ta_control_released(context, id, rect) ||
      (context->focus == id && (context->key_released & TA_KEY_SPACE))) {
    result |= TA_RES_CHANGE;
    *state = !*state;
  }
  {
    ta_AccessibilityNode *node = ta_accessibility_register(context, id,
      TA_ACCESSIBILITY_ROLE_CHECKBOX, rect, label, NULL);
    if (node) {
      node->is_focused = context->focus == id;
      node->is_checked = *state;
    }
  }
  /* draw */
  ta_draw_control_frame(context, id, box, TA_COLOR_BASE, 0);
  if (*state) {
    ta_draw_icon(context, TA_ICON_CHECK, box, context->style->colors[TA_COLOR_TEXT]);
  }
  rect = ta_rect(rect.x + box.w, rect.y, rect.w - box.w, rect.h);
  ta_draw_control_text(context, label, rect, TA_COLOR_TEXT, 0);
  return result;
}


static uint32_t textbox_boundary(const char *buffer, uint32_t length,
  uint32_t position)
{
  uint32_t offset = 0;
  uint32_t last_offset = 0;
  if (position > length) { position = length; }
  while (offset < position) {
    last_offset = offset;
    offset = (uint32_t) ta_utf8_next_grapheme(buffer, length, offset);
    if (offset <= last_offset) { return last_offset; }
  }
  return (offset == position) ? position : last_offset;
}


static uint32_t textbox_spellcheck_end(const char *buffer, uint32_t length,
  uint32_t position)
{
  uint32_t boundary = textbox_boundary(buffer, length, position);
  if (boundary == position || boundary >= length) { return boundary; }
  return (uint32_t) ta_utf8_next_grapheme(buffer, length, boundary);
}


static uint64_t textbox_spellcheck_hash(const char *text, uint32_t length)
{
  uint64_t text_hash = 14695981039346656037ull;
  uint32_t byte_index;
  for (byte_index = 0; byte_index < length; byte_index++) {
    text_hash ^= (uint64_t) (unsigned char) text[byte_index];
    text_hash *= 1099511628211ull;
  }
  return text_hash;
}


/*
** Ask the host only when the text changed. Host ranges are untrusted: clamp
** them to the buffer, snap them to grapheme boundaries and drop empty,
** reversed or out-of-bounds results. This keeps the painter and text
** measurement on valid UTF-8 prefixes.
*/
static void textbox_spellcheck_update(ta_Context *context, const char *buffer,
  uint32_t length, int enabled)
{
  ta_SpellcheckState *state = &context->spellcheck_state;
  uint64_t text_hash;
  int provided_count;
  int read_index;
  int write_index = 0;
  if (!enabled || !context->spellcheck.check_text) {
    state->is_checked = 0;
    state->range_count = 0;
    return;
  }
  text_hash = textbox_spellcheck_hash(buffer, length);
  if (state->is_checked && state->text_length == length &&
      state->text_hash == text_hash) {
    return;
  }
  state->is_checked = 1;
  state->text_length = length;
  state->text_hash = text_hash;
  state->range_count = 0;
  if (length == 0) { return; }
  provided_count = context->spellcheck.check_text(context->spellcheck.user,
    buffer, (int) length, state->ranges, TA_SPELLCHECK_RANGE_CAPACITY);
  if (provided_count < 0) { provided_count = 0; }
  if (provided_count > TA_SPELLCHECK_RANGE_CAPACITY) {
    provided_count = TA_SPELLCHECK_RANGE_CAPACITY;
  }
  for (read_index = 0; read_index < provided_count; read_index++) {
    uint32_t start = state->ranges[read_index].start;
    uint32_t end = state->ranges[read_index].end;
    if (start >= length || start >= end) { continue; }
    if (end > length) { end = length; }
    start = textbox_boundary(buffer, length, start);
    end = textbox_spellcheck_end(buffer, length, end);
    if (start >= end) { continue; }
    if (write_index > 0 &&
        state->ranges[write_index - 1].start == start &&
        state->ranges[write_index - 1].end == end) {
      continue;
    }
    state->ranges[write_index].start = start;
    state->ranges[write_index].end = end;
    write_index++;
  }
  state->range_count = write_index;
}


/*
** Word boundaries are whitespace-delimited for the first single-line slice.
** Punctuation stays attached to the word it touches; full UAX #29 word
** segmentation belongs in the text backend, not in the edit key handler.
*/
static uint32_t textbox_prev_word(const char *buffer, uint32_t length,
  uint32_t position)
{
  ta_Utf8Codepoint decoded;
  if (position > length) { position = length; }
  while (position > 0) {
    uint32_t previous = (uint32_t) ta_utf8_prev_grapheme(buffer, length,
      position);
    if (!ta_utf8_decode(buffer, length, previous, &decoded) ||
        !ta_utf8_is_whitespace(decoded.codepoint)) {
      break;
    }
    position = previous;
  }
  while (position > 0) {
    uint32_t previous = (uint32_t) ta_utf8_prev_grapheme(buffer, length,
      position);
    if (ta_utf8_decode(buffer, length, previous, &decoded) &&
        ta_utf8_is_whitespace(decoded.codepoint)) {
      break;
    }
    position = previous;
  }
  return position;
}


static uint32_t textbox_next_word(const char *buffer, uint32_t length,
  uint32_t position)
{
  ta_Utf8Codepoint decoded;
  if (position > length) { position = length; }
  while (position < length) {
    if (ta_utf8_decode(buffer, length, position, &decoded) &&
        !ta_utf8_is_whitespace(decoded.codepoint)) {
      break;
    }
    position = (uint32_t) ta_utf8_next_grapheme(buffer, length, position);
  }
  while (position < length) {
    if (ta_utf8_decode(buffer, length, position, &decoded) &&
        ta_utf8_is_whitespace(decoded.codepoint)) {
      break;
    }
    position = (uint32_t) ta_utf8_next_grapheme(buffer, length, position);
  }
  return position;
}


/* The word under the double-clicked position, or the previous word when the
** click landed on trailing whitespace. */
static void textbox_word_range(const char *buffer, uint32_t length,
  uint32_t position, uint32_t *start, uint32_t *end)
{
  ta_Utf8Codepoint decoded;
  uint32_t probe;
  int position_is_space;
  if (position > length) { position = length; }
  position_is_space = position >= length ||
    (ta_utf8_decode(buffer, length, position, &decoded) &&
      ta_utf8_is_whitespace(decoded.codepoint));
  if (!position_is_space) {
    *start = position;
    while (*start > 0) {
      uint32_t previous = (uint32_t) ta_utf8_prev_grapheme(buffer, length,
        *start);
      if (!ta_utf8_decode(buffer, length, previous, &decoded) ||
          ta_utf8_is_whitespace(decoded.codepoint)) {
        break;
      }
      *start = previous;
    }
    *end = position;
    while (*end < length) {
      if (ta_utf8_decode(buffer, length, *end, &decoded) &&
          ta_utf8_is_whitespace(decoded.codepoint)) {
        break;
      }
      *end = (uint32_t) ta_utf8_next_grapheme(buffer, length, *end);
    }
    return;
  }
  probe = position;
  while (probe > 0) {
    uint32_t previous = (uint32_t) ta_utf8_prev_grapheme(buffer, length,
      probe);
    if (!ta_utf8_decode(buffer, length, previous, &decoded) ||
        !ta_utf8_is_whitespace(decoded.codepoint)) {
      break;
    }
    probe = previous;
  }
  if (probe > 0) {
    *start = textbox_prev_word(buffer, length, position);
    *end = textbox_next_word(buffer, length, *start);
    return;
  }
  *start = 0;
  *end = 0;
  while (*end < length) {
    if (ta_utf8_decode(buffer, length, *end, &decoded) &&
        !ta_utf8_is_whitespace(decoded.codepoint)) {
      break;
    }
    *end = (uint32_t) ta_utf8_next_grapheme(buffer, length, *end);
  }
}


static void textbox_delete(char *buffer, uint32_t *length, uint32_t start,
  uint32_t end)
{
  if (start > end) {
    uint32_t temporary = start;
    start = end;
    end = temporary;
  }
  if (end > *length) { end = *length; }
  if (start >= end) { return; }
  memmove(buffer + start, buffer + end, *length - end + 1);
  *length -= end - start;
}


static uint32_t textbox_insert(char *buffer, int buffer_size, uint32_t *length,
  uint32_t position, const char *input)
{
  uint32_t capacity;
  size_t input_length;
  size_t offset = 0;
  size_t added_bytes = 0;
  if (!buffer || buffer_size <= 0 || !input || !input[0]) { return 0; }
  if (position > *length) { position = *length; }
  capacity = (uint32_t) buffer_size - 1;
  if (*length > capacity) { *length = capacity; }
  input_length = strlen(input);
  while (offset < input_length) {
    ta_Utf8Codepoint decoded;
    if (!ta_utf8_decode(input, input_length, offset, &decoded)) { break; }
    if (decoded.size > capacity - *length - added_bytes) { break; }
    added_bytes += decoded.size;
    offset += decoded.size;
  }
  if (added_bytes == 0) { return 0; }
  memmove(buffer + position + added_bytes, buffer + position,
    *length - position + 1);
  memcpy(buffer + position, input, added_bytes);
  *length += (uint32_t) added_bytes;
  return (uint32_t) added_bytes;
}


/* Length-carrying insertion for history text, which is not NUL-terminated at
** every entry boundary. Complete UTF-8 sequences only. */
static uint32_t textbox_insert_bytes(char *buffer, int buffer_size,
  uint32_t *length, uint32_t position, const char *bytes, uint32_t byte_count)
{
  uint32_t capacity;
  uint32_t offset = 0;
  uint32_t added_bytes = 0;
  if (!buffer || buffer_size <= 0 || !bytes || byte_count == 0) { return 0; }
  if (position > *length) { position = *length; }
  capacity = (uint32_t) buffer_size - 1;
  if (*length > capacity) { *length = capacity; }
  while (offset < byte_count) {
    ta_Utf8Codepoint decoded;
    if (!ta_utf8_decode(bytes, byte_count, offset, &decoded)) { break; }
    if (decoded.size > capacity - *length - added_bytes) { break; }
    added_bytes += decoded.size;
    offset += decoded.size;
  }
  if (added_bytes == 0) { return 0; }
  memmove(buffer + position + added_bytes, buffer + position,
    *length - position + 1);
  memcpy(buffer + position, bytes, added_bytes);
  *length += added_bytes;
  return added_bytes;
}


static int textbox_numeric_valid(const char *buffer, uint32_t length,
  char decimal_separator)
{
  uint32_t offset = 0;
  int has_decimal_point = 0;
  if (length == 0) { return 1; }
  if (buffer[0] == '-' || buffer[0] == '+') { offset = 1; }
  while (offset < length) {
    unsigned char byte = (unsigned char) buffer[offset];
    if (byte == '.' || byte == (unsigned char) decimal_separator) {
      if (has_decimal_point) { return 0; }
      has_decimal_point = 1;
    } else if (byte < '0' || byte > '9') {
      return 0;
    }
    offset++;
  }
  return 1;
}


/*
** Numeric fields keep intermediate strings such as "", "-", "." and "1."
** valid. Insert one code point at a time so a pasted "1,234.50" with the
** default '.' separator becomes "1234.50" instead of rejecting the whole
** paste.
*/
static uint32_t textbox_insert_input(char *buffer, int buffer_size,
  uint32_t *length, uint32_t position, const char *input, int numeric,
  char decimal_separator)
{
  size_t input_length;
  size_t offset = 0;
  uint32_t inserted_total = 0;
  if (!numeric) {
    return textbox_insert(buffer, buffer_size, length, position, input);
  }
  if (!buffer || buffer_size <= 0 || !input) { return 0; }
  input_length = strlen(input);
  while (offset < input_length) {
    ta_Utf8Codepoint decoded;
    char one[5];
    uint32_t inserted;
    if (!ta_utf8_decode(input, input_length, offset, &decoded)) {
      offset++;
      continue;
    }
    memcpy(one, input + offset, decoded.size);
    one[decoded.size] = '\0';
    inserted = textbox_insert(buffer, buffer_size, length, position, one);
    if (inserted > 0) {
      if (textbox_numeric_valid(buffer, *length, decimal_separator)) {
        position += inserted;
        inserted_total += inserted;
      } else {
        textbox_delete(buffer, length, position, position + inserted);
      }
    }
    offset += decoded.size;
  }
  return inserted_total;
}


static int textbox_selection(const ta_TextBoxState *state,
  uint32_t *start, uint32_t *end)
{
  if (state->anchor == state->cursor) { return 0; }
  if (state->anchor < state->cursor) {
    *start = state->anchor;
    *end = state->cursor;
  } else {
    *start = state->cursor;
    *end = state->anchor;
  }
  return 1;
}


/* A removal that will be committed to history. The removed bytes sit in a
** stack scratch block until `finish` reserves history storage and copies
** them in, so evicting old entries never invalidates pending text. */
typedef struct {
  uint32_t position;
  uint32_t removed_length;
  uint32_t old_length;
  uint32_t cursor_before;
  uint32_t anchor_before;
  int is_valid;
  char removed_text[TA_TEXTBOX_HISTORY_TEXT_CAPACITY];
} ta_TextBoxHistoryTransaction;


static uint32_t textbox_history_entry_end(
  const ta_TextBoxHistoryEntry *entry)
{
  uint32_t end = 0;
  if (entry->removed_length > 0) {
    end = entry->removed_text_offset + entry->removed_length;
  }
  if (entry->inserted_length > 0 &&
      entry->inserted_text_offset + entry->inserted_length > end) {
    end = entry->inserted_text_offset + entry->inserted_length;
  }
  return end;
}


static void textbox_history_clear(ta_TextBoxHistory *history) {
  history->entry_count = 0;
  history->entry_index = 0;
  history->text_used = 0;
}


static void textbox_history_truncate_redo(ta_TextBoxHistory *history) {
  if (history->entry_index >= history->entry_count) { return; }
  history->entry_count = history->entry_index;
  history->text_used = history->entry_count > 0
    ? textbox_history_entry_end(&history->entries[history->entry_count - 1])
    : 0;
}


/* Drop the oldest entry and compact the surviving text to the front. This is
** the only place history text moves; it runs at a new edit, never per frame. */
static void textbox_history_drop_oldest(ta_TextBoxHistory *history) {
  uint32_t used = 0;
  int index;
  if (history->entry_count <= 0) { return; }
  memmove(&history->entries[0], &history->entries[1],
    sizeof(history->entries[0]) * (size_t) (history->entry_count - 1));
  history->entry_count--;
  if (history->entry_index > 0) { history->entry_index--; }
  for (index = 0; index < history->entry_count; index++) {
    ta_TextBoxHistoryEntry *entry = &history->entries[index];
    if (entry->removed_length > 0) {
      memmove(history->text + used,
        history->text + entry->removed_text_offset,
        entry->removed_length);
      entry->removed_text_offset = used;
      used += entry->removed_length;
    }
    if (entry->inserted_length > 0) {
      memmove(history->text + used,
        history->text + entry->inserted_text_offset,
        entry->inserted_length);
      entry->inserted_text_offset = used;
      used += entry->inserted_length;
    }
  }
  history->text_used = used;
}


/* Reserve one entry slot and `needed` text bytes, evicting the oldest history
** first. Returns 0 and clears the history when a single edit cannot fit; the
** caller's edit is still applied, it simply becomes the oldest state. */
static int textbox_history_make_room(ta_TextBoxHistory *history,
  uint32_t needed)
{
  while (history->text_used + needed > TA_TEXTBOX_HISTORY_TEXT_CAPACITY ||
      history->entry_count >= TA_TEXTBOX_HISTORY_CAPACITY) {
    if (history->entry_count == 0) {
      textbox_history_clear(history);
      return 0;
    }
    textbox_history_drop_oldest(history);
  }
  return 1;
}


static void textbox_history_begin(ta_TextBoxHistory *history,
  const char *buffer, uint32_t position, uint32_t removed_length,
  uint32_t old_length, uint32_t cursor_before, uint32_t anchor_before,
  ta_TextBoxHistoryTransaction *transaction)
{
  transaction->is_valid = 0;
  if (removed_length == 0) { return; }
  if (removed_length > TA_TEXTBOX_HISTORY_TEXT_CAPACITY) {
    textbox_history_clear(history);
    return;
  }
  textbox_history_truncate_redo(history);
  transaction->position = position;
  transaction->removed_length = removed_length;
  transaction->old_length = old_length;
  transaction->cursor_before = cursor_before;
  transaction->anchor_before = anchor_before;
  memcpy(transaction->removed_text, buffer + position, removed_length);
  transaction->is_valid = 1;
}


static void textbox_history_finish(ta_TextBoxHistory *history,
  const char *buffer, uint32_t length_after,
  uint32_t cursor_after, uint32_t anchor_after,
  ta_TextBoxHistoryTransaction *transaction)
{
  uint32_t inserted_length;
  uint32_t removed_text_offset = 0;
  uint32_t inserted_text_offset = 0;
  ta_TextBoxHistoryEntry *entry;
  if (!transaction->is_valid) { return; }
  transaction->is_valid = 0;
  if (length_after + transaction->removed_length < transaction->old_length) {
    textbox_history_clear(history);
    return;
  }
  inserted_length = length_after -
    (transaction->old_length - transaction->removed_length);
  if (inserted_length > TA_TEXTBOX_HISTORY_TEXT_CAPACITY ||
      transaction->removed_length + inserted_length >
        TA_TEXTBOX_HISTORY_TEXT_CAPACITY) {
    textbox_history_clear(history);
    return;
  }
  if (!textbox_history_make_room(history,
      transaction->removed_length + inserted_length)) {
    return;
  }
  if (transaction->removed_length > 0) {
    removed_text_offset = history->text_used;
    memcpy(history->text + history->text_used, transaction->removed_text,
      transaction->removed_length);
    history->text_used += transaction->removed_length;
  }
  if (inserted_length > 0) {
    inserted_text_offset = history->text_used;
    memcpy(history->text + history->text_used,
      buffer + transaction->position, inserted_length);
    history->text_used += inserted_length;
  }
  entry = &history->entries[history->entry_count++];
  entry->position = transaction->position;
  entry->removed_length = transaction->removed_length;
  entry->inserted_length = inserted_length;
  entry->removed_text_offset = removed_text_offset;
  entry->inserted_text_offset = inserted_text_offset;
  entry->cursor_before = transaction->cursor_before;
  entry->anchor_before = transaction->anchor_before;
  entry->cursor_after = cursor_after;
  entry->anchor_after = anchor_after;
  entry->is_typing = 0;
  history->entry_index = history->entry_count;
}


/*
** Record an insertion after it has been applied. Consecutive typing at the
** caret coalesces into one undo step up to a small byte limit; paste passes
** `coalesce = 0` so it remains its own step. No history entry is created when
** the insertion was rejected (numeric filtering, capacity), which preserves
** the redo stack.
*/
static void textbox_history_record_insert(ta_TextBoxHistory *history,
  const char *buffer, uint32_t position, uint32_t inserted_length,
  uint32_t cursor_before, uint32_t anchor_before,
  uint32_t cursor_after, uint32_t anchor_after, int coalesce)
{
  ta_TextBoxHistoryEntry *entry;
  if (inserted_length == 0) { return; }
  if (inserted_length > TA_TEXTBOX_HISTORY_TEXT_CAPACITY) {
    textbox_history_clear(history);
    return;
  }
  textbox_history_truncate_redo(history);
  if (!textbox_history_make_room(history, inserted_length)) { return; }
  if (coalesce && history->entry_count > 0 &&
      history->entry_index == history->entry_count) {
    entry = &history->entries[history->entry_count - 1];
    if (entry->is_typing && entry->removed_length == 0 &&
        entry->position + entry->inserted_length == position &&
        entry->cursor_after == position &&
        entry->inserted_length + inserted_length <=
          TA_TEXTBOX_HISTORY_COALESCE_LIMIT &&
        entry->inserted_text_offset + entry->inserted_length ==
          history->text_used) {
      memcpy(history->text + history->text_used, buffer + position,
        inserted_length);
      entry->inserted_length += inserted_length;
      entry->cursor_after = cursor_after;
      entry->anchor_after = anchor_after;
      history->text_used += inserted_length;
      return;
    }
  }
  entry = &history->entries[history->entry_count++];
  entry->position = position;
  entry->removed_length = 0;
  entry->inserted_length = inserted_length;
  entry->removed_text_offset = 0;
  entry->inserted_text_offset = history->text_used;
  entry->cursor_before = cursor_before;
  entry->anchor_before = anchor_before;
  entry->cursor_after = cursor_after;
  entry->anchor_after = anchor_after;
  entry->is_typing = coalesce ? 1 : 0;
  memcpy(history->text + history->text_used, buffer + position,
    inserted_length);
  history->text_used += inserted_length;
  history->entry_index = history->entry_count;
}


static uint32_t textbox_hit_test(ta_Context *context, const char *buffer,
  uint32_t length, int x)
{
  uint32_t position = 0;
  int width = 0;
  ta_Font font = context->style->font;
  while (position < length) {
    uint32_t next_position =
      (uint32_t) ta_utf8_next_grapheme(buffer, length, position);
    int character_width;
    if (next_position <= position) { break; }
    character_width = context->text_width(font, buffer + position,
      (int) (next_position - position));
    if (x < width + character_width / 2) { return position; }
    width += character_width;
    position = next_position;
  }
  return position;
}


static int textbox_copy_selection(ta_Context *context, const char *buffer,
  uint32_t start, uint32_t end)
{
  if (!context->clipboard.set_text || end <= start) { return 0; }
  context->clipboard.set_text(context->clipboard.user, buffer + start,
    (int) (end - start));
  return 1;
}


/* Verify that the region an entry expects is still present. A caller can
** change its buffer behind the text box; stale history is discarded rather
** than applied at a wrong offset. */
static int textbox_history_matches(const ta_TextBoxHistory *history,
  const ta_TextBoxHistoryEntry *entry, const char *buffer, uint32_t length,
  int forward)
{
  uint32_t offset = forward ? entry->removed_text_offset
    : entry->inserted_text_offset;
  uint32_t expected = forward ? entry->removed_length
    : entry->inserted_length;
  if (entry->position > length || expected > length - entry->position) {
    return 0;
  }
  if (expected == 0) { return 1; }
  return memcmp(buffer + entry->position, history->text + offset,
    expected) == 0;
}


static int textbox_history_apply_range(ta_TextBoxHistory *history,
  char *buffer, int buffer_size, uint32_t *length, uint32_t *cursor,
  uint32_t *anchor, int forward)
{
  ta_TextBoxHistoryEntry *entry;
  uint32_t delete_length;
  uint32_t insert_length;
  uint32_t insert_text_offset;
  uint32_t capacity;
  uint32_t inserted;
  if (forward) {
    if (history->entry_index >= history->entry_count) { return 0; }
    entry = &history->entries[history->entry_index];
  } else {
    if (history->entry_index <= 0) { return 0; }
    entry = &history->entries[history->entry_index - 1];
  }
  if (!textbox_history_matches(history, entry, buffer, *length, forward)) {
    textbox_history_clear(history);
    return 0;
  }
  /* Undo removes what the edit inserted and restores what it removed. Redo is
  ** the mirror image. */
  delete_length = forward ? entry->removed_length : entry->inserted_length;
  insert_length = forward ? entry->inserted_length : entry->removed_length;
  insert_text_offset = forward ? entry->inserted_text_offset
    : entry->removed_text_offset;
  capacity = (uint32_t) buffer_size - 1;
  if (delete_length > *length ||
      *length - delete_length + insert_length > capacity) {
    textbox_history_clear(history);
    return 0;
  }
  textbox_delete(buffer, length, entry->position,
    entry->position + delete_length);
  if (insert_length > 0) {
    inserted = textbox_insert_bytes(buffer, buffer_size, length,
      entry->position, history->text + insert_text_offset, insert_length);
    if (inserted != insert_length) {
      textbox_history_clear(history);
      return 0;
    }
  }
  if (forward) {
    *cursor = textbox_boundary(buffer, *length, entry->cursor_after);
    *anchor = textbox_boundary(buffer, *length, entry->anchor_after);
    history->entry_index++;
  } else {
    *cursor = textbox_boundary(buffer, *length, entry->cursor_before);
    *anchor = textbox_boundary(buffer, *length, entry->anchor_before);
    history->entry_index--;
  }
  return 1;
}


static int textbox_history_undo(ta_Context *context, char *buffer,
  int buffer_size, uint32_t *length)
{
  return textbox_history_apply_range(&context->textbox.history, buffer,
    buffer_size, length, &context->textbox.cursor, &context->textbox.anchor,
    0);
}


static int textbox_history_redo(ta_Context *context, char *buffer,
  int buffer_size, uint32_t *length)
{
  return textbox_history_apply_range(&context->textbox.history, buffer,
    buffer_size, length, &context->textbox.cursor, &context->textbox.anchor,
    1);
}


/* Replace the selection (or insert at the caret) and record the whole
** replacement as one undo step. Returns 1 when the buffer changed. */
static int textbox_insert_at_selection(ta_Context *context, char *buffer,
  int buffer_size, uint32_t *length, const char *input, int numeric,
  char decimal_separator, int coalesce)
{
  ta_TextBoxHistory *history = &context->textbox.history;
  ta_TextBoxHistoryTransaction transaction;
  uint32_t selection_start;
  uint32_t selection_end;
  uint32_t cursor_before = context->textbox.cursor;
  uint32_t anchor_before = context->textbox.anchor;
  uint32_t old_length = *length;
  uint32_t position;
  uint32_t inserted;
  int has_selection = textbox_selection(&context->textbox,
    &selection_start, &selection_end);
  int changed = 0;

  if (has_selection) {
    textbox_history_begin(history, buffer, selection_start,
      selection_end - selection_start, old_length, cursor_before,
      anchor_before, &transaction);
    textbox_delete(buffer, length, selection_start, selection_end);
    context->textbox.cursor = selection_start;
    context->textbox.anchor = selection_start;
    position = selection_start;
    changed = 1;
  } else {
    position = context->textbox.cursor;
    transaction.is_valid = 0;
  }
  inserted = textbox_insert_input(buffer, buffer_size, length, position,
    input, numeric, decimal_separator);
  if (inserted > 0) {
    context->textbox.cursor = position + inserted;
    context->textbox.anchor = context->textbox.cursor;
    changed = 1;
  }
  if (has_selection) {
    textbox_history_finish(history, buffer, *length, context->textbox.cursor,
      context->textbox.anchor, &transaction);
  } else if (inserted > 0) {
    textbox_history_record_insert(history, buffer, position, inserted,
      cursor_before, anchor_before, context->textbox.cursor,
      context->textbox.anchor, coalesce);
  }
  return changed;
}


/* Delete a byte range and record it as one undo step in any edit history. */
static int textbox_history_delete_range(ta_TextBoxHistory *history,
  char *buffer, uint32_t *length, uint32_t *cursor, uint32_t *anchor,
  uint32_t start, uint32_t end)
{
  ta_TextBoxHistoryTransaction transaction;
  uint32_t cursor_before = *cursor;
  uint32_t anchor_before = *anchor;
  if (start > end) {
    uint32_t temporary = start;
    start = end;
    end = temporary;
  }
  if (start >= end) { return 0; }
  textbox_history_begin(history, buffer, start, end - start, *length,
    cursor_before, anchor_before, &transaction);
  textbox_delete(buffer, length, start, end);
  *cursor = start;
  *anchor = start;
  textbox_history_finish(history, buffer, *length, *cursor, *anchor,
    &transaction);
  return 1;
}


static int textbox_delete_range(ta_Context *context, char *buffer,
  uint32_t *length, uint32_t start, uint32_t end)
{
  return textbox_history_delete_range(&context->textbox.history, buffer,
    length, &context->textbox.cursor, &context->textbox.anchor, start, end);
}


static void textbox_move_cursor(ta_Context *context, const char *buffer,
  uint32_t length, int command, int extend)
{
  uint32_t selection_start;
  uint32_t selection_end;
  uint32_t cursor = context->textbox.cursor;
  int has_selection = textbox_selection(&context->textbox, &selection_start,
    &selection_end);
  int at_line_start = command == TA_EDIT_MOVE_LINE_START ||
    command == TA_EDIT_MOVE_DOCUMENT_START;
  int at_line_end = command == TA_EDIT_MOVE_LINE_END ||
    command == TA_EDIT_MOVE_DOCUMENT_END;
  int moving_left = command == TA_EDIT_MOVE_LEFT ||
    command == TA_EDIT_MOVE_WORD_LEFT || at_line_start;
  int moving_right = command == TA_EDIT_MOVE_RIGHT ||
    command == TA_EDIT_MOVE_WORD_RIGHT || at_line_end;

  if (!extend && has_selection && !at_line_start && !at_line_end) {
    if (moving_left) { cursor = selection_start; }
    else if (moving_right) { cursor = selection_end; }
    context->textbox.cursor = cursor;
    context->textbox.anchor = cursor;
    return;
  }

  switch (command) {
    case TA_EDIT_MOVE_LEFT:
      cursor = (uint32_t) ta_utf8_prev_grapheme(buffer, length, cursor);
      break;
    case TA_EDIT_MOVE_RIGHT:
      cursor = (uint32_t) ta_utf8_next_grapheme(buffer, length, cursor);
      break;
    case TA_EDIT_MOVE_WORD_LEFT:
      cursor = textbox_prev_word(buffer, length, cursor);
      break;
    case TA_EDIT_MOVE_WORD_RIGHT:
      cursor = textbox_next_word(buffer, length, cursor);
      break;
    case TA_EDIT_MOVE_LINE_START:
    case TA_EDIT_MOVE_DOCUMENT_START:
      /* A single-line field's line and document edges are the same place. */
      cursor = 0;
      break;
    case TA_EDIT_MOVE_LINE_END:
    case TA_EDIT_MOVE_DOCUMENT_END:
      cursor = length;
      break;
    default:
      break;
  }
  context->textbox.cursor = cursor;
  if (!extend) { context->textbox.anchor = cursor; }
}


/* Resolve a deletion command to the byte range it would remove, without
** touching the buffer, so history can capture the bytes first. */
static int textbox_delete_range_for_command(ta_Context *context,
  const char *buffer, uint32_t length, int command, uint32_t *start,
  uint32_t *end)
{
  uint32_t cursor = context->textbox.cursor;
  if (textbox_selection(&context->textbox, start, end)) {
    return *start < *end;
  }
  if (command == TA_EDIT_BACKSPACE ||
      command == TA_EDIT_DELETE_WORD_BACKWARD ||
      command == TA_EDIT_DELETE_TO_LINE_START) {
    if (cursor == 0) { return 0; }
    if (command == TA_EDIT_BACKSPACE) {
      *start = (uint32_t) ta_utf8_prev_grapheme(buffer, length, cursor);
    } else if (command == TA_EDIT_DELETE_WORD_BACKWARD) {
      *start = textbox_prev_word(buffer, length, cursor);
    } else {
      *start = 0;
    }
    *end = cursor;
  } else {
    ta_Utf8Codepoint decoded;
    if (cursor >= length) { return 0; }
    *start = cursor;
    if (command == TA_EDIT_DELETE) {
      *end = (uint32_t) ta_utf8_next_grapheme(buffer, length, cursor);
    } else if (command == TA_EDIT_DELETE_WORD_FORWARD) {
      *end = textbox_next_word(buffer, length, cursor);
      /* Forward word deletion takes the separating whitespace with it;
      ** backward deletion leaves the space before the caret alone. */
      while (*end < length &&
          ta_utf8_decode(buffer, length, *end, &decoded) &&
          ta_utf8_is_whitespace(decoded.codepoint)) {
        *end = (uint32_t) ta_utf8_next_grapheme(buffer, length, *end);
      }
    } else {
      *end = length;
    }
  }
  return *start < *end;
}


static char textbox_numeric_separator(char decimal_separator)
{
  if (decimal_separator == '\0') { return '.'; }
  if (decimal_separator == '+' || decimal_separator == '-' ||
      (decimal_separator >= '0' && decimal_separator <= '9')) {
    return '.';
  }
  return decimal_separator;
}


static void textbox_draw_spellcheck(ta_Context *context, const char *buffer,
  uint32_t length, int text_x, int underline_y)
{
  ta_SpellcheckState *state = &context->spellcheck_state;
  ta_Color color = context->style->colors[TA_COLOR_SPELL_ERROR];
  int range_index;
  if (!state->is_checked || color.a == 0) { return; }
  for (range_index = 0; range_index < state->range_count; range_index++) {
    uint32_t start = state->ranges[range_index].start;
    uint32_t end = state->ranges[range_index].end;
    int start_x;
    int end_x;
    if (end > length || end <= start) { continue; }
    start_x = context->text_width(context->style->font, buffer, (int) start);
    end_x = context->text_width(context->style->font, buffer, (int) end);
    if (end_x <= start_x) { continue; }
    ta_draw_rect(context, ta_rect(text_x + start_x, underline_y,
      end_x - start_x, 1), color);
  }
}


static int edit_command_mutates(int command) {
  switch (command) {
    case TA_EDIT_INSERT_TEXT:
    case TA_EDIT_INSERT_NEWLINE:
    case TA_EDIT_BACKSPACE:
    case TA_EDIT_DELETE:
    case TA_EDIT_DELETE_WORD_BACKWARD:
    case TA_EDIT_DELETE_WORD_FORWARD:
    case TA_EDIT_DELETE_TO_LINE_START:
    case TA_EDIT_DELETE_TO_LINE_END:
    case TA_EDIT_CUT:
    case TA_EDIT_PASTE:
    case TA_EDIT_UNDO:
    case TA_EDIT_REDO:
      return 1;
    default:
      return 0;
  }
}


int ta_textbox_raw(ta_Context *context, char *buffer, int buffer_size, ta_Id id, ta_Rect rect,
  int options)
{
  return ta_textbox_raw_ex(context, buffer, buffer_size, id, rect, options,
    '.');
}


#define TA_SECURE_MASK_CAPACITY 512
#define TA_SECURE_BOUNDARY_CAPACITY 172

static void textbox_secure_build(const char *buffer, uint32_t length,
  char *display, uint32_t *boundaries, uint32_t *display_length,
  uint32_t *boundary_count)
{
  static const char bullet[3] = { (char) 0xe2, (char) 0x80, (char) 0xa2 };
  uint32_t count = 0;
  uint32_t offset = 0;
  boundaries[0] = 0;
  while (offset < length && count < TA_SECURE_BOUNDARY_CAPACITY - 1) {
    uint32_t next = (uint32_t) ta_utf8_next_grapheme(buffer, length, offset);
    if (next <= offset) { break; }
    memcpy(display + count * 3u, bullet, 3);
    offset = next;
    count++;
    boundaries[count] = offset;
  }
  display[count * 3u] = '\0';
  *display_length = count * 3u;
  *boundary_count = count;
}

static uint32_t textbox_secure_display_bytes(const uint32_t *boundaries,
  uint32_t boundary_count, uint32_t real_offset)
{
  uint32_t count = 0;
  while (count < boundary_count && boundaries[count] < real_offset) {
    count++;
  }
  return count * 3u;
}

static uint32_t textbox_secure_real_offset(const uint32_t *boundaries,
  uint32_t boundary_count, uint32_t mask_offset)
{
  uint32_t index = mask_offset / 3u;
  if (index > boundary_count) { index = boundary_count; }
  return boundaries[index];
}


int ta_textbox_raw_ex(ta_Context *context, char *buffer, int buffer_size,
  ta_Id id, ta_Rect rect, int options, char decimal_separator)
{
  int result = 0;
  uint32_t length;
  uint32_t selection_start = 0;
  uint32_t selection_end = 0;
  int interactive;
  int numeric;
  int secure;
  int read_only;
  ta_Font font;
  int focused;
  int accessibility_value_changed = 0;
  char secure_display[TA_SECURE_MASK_CAPACITY];
  uint32_t secure_boundaries[TA_SECURE_BOUNDARY_CAPACITY];
  uint32_t secure_display_length = 0;
  uint32_t secure_boundary_count = 0;

  if (!buffer || buffer_size <= 0) { return 0; }
  decimal_separator = textbox_numeric_separator(decimal_separator);
  length = (uint32_t) strlen(buffer);
  if (length >= (uint32_t) buffer_size) { length = (uint32_t) buffer_size - 1; }
  if (context->textbox.id == id && context->focus != id) {
    memset(&context->textbox, 0, sizeof(context->textbox));
  }
  ta_update_control(context, id, rect,
    options | TA_OPT_HOLDFOCUS | TA_OPT_FOCUSABLE);
  interactive = !(options & TA_OPT_NOINTERACT);
  numeric = (options & TA_OPT_NUMERIC) != 0;
  secure = (options & TA_OPT_SECURE) != 0;
  read_only = (options & TA_OPT_READ_ONLY) != 0;
  if (interactive) {
    char requested[TA_ACCESSIBILITY_VALUE_CAPACITY];
    int pressed = ta_accessibility_consume_press(context, id);
    if (!secure && !read_only &&
        ta_accessibility_consume_set_value(context, id, requested,
        (int) sizeof(requested))) {
      if (numeric) {
        buffer[0] = '\0';
        length = 0;
        textbox_insert_input(buffer, buffer_size, &length, 0, requested, 1,
          decimal_separator);
      } else {
        size_t requested_length = strlen(requested);
        size_t capacity = (size_t) buffer_size - 1;
        if (requested_length > capacity) {
          requested_length = capacity;
          while (requested_length > 0 &&
              ((unsigned char) requested[requested_length] & 0xc0u) == 0x80u) {
            requested_length--;
          }
        }
        memcpy(buffer, requested, requested_length);
        buffer[requested_length] = '\0';
        length = (uint32_t) requested_length;
      }
      result |= TA_RES_CHANGE;
      accessibility_value_changed = 1;
      ta_set_focus(context, id);
    }
    if (pressed) { ta_set_focus(context, id); }
  }
  focused = (context->focus == id);

  if (focused) {
    if (context->textbox.id != id) {
      /* A different field is focused. Zero the edit state, including the undo
      ** history, so keystrokes can never replay into another buffer. */
      memset(&context->textbox, 0, sizeof(context->textbox));
      context->textbox.id = id;
      context->textbox.cursor = length;
      context->textbox.anchor = length;
      context->textbox.scroll_x = 0.0f;
      context->textbox.dragging = 0;
    } else {
      context->textbox.cursor = textbox_boundary(buffer, length,
        context->textbox.cursor);
      context->textbox.anchor = textbox_boundary(buffer, length,
        context->textbox.anchor);
    }
  }
  if (accessibility_value_changed && focused) {
    context->textbox.cursor = length;
    context->textbox.anchor = length;
  }

  if (focused && interactive) {
    int padding = context->style->padding;
    int inner_width = rect.w - padding * 2;
    int text_x;
    int mouse_over_text;
    uint32_t position;
    if (inner_width < 1) { inner_width = 1; }
    if ((options & TA_OPT_ALIGNRIGHT)) {
      int cur_width = context->text_width(context->style->font, buffer,
        (int) length);
      if (cur_width <= inner_width) {
        text_x = rect.x + rect.w - padding - cur_width;
      } else {
        text_x = rect.x + padding - (int) context->textbox.scroll_x;
      }
    } else {
      text_x = rect.x + padding - (int) context->textbox.scroll_x;
    }
    mouse_over_text = ta_mouse_over(context,
      ta_rect(rect.x + padding, rect.y, inner_width, rect.h));

    if ((context->mouse_pressed & TA_MOUSE_LEFT) && mouse_over_text) {
      int click_count = context->mouse_click_count;
      if (click_count < 1) { click_count = 1; }
      if (secure) {
        textbox_secure_build(buffer, length, secure_display,
          secure_boundaries, &secure_display_length, &secure_boundary_count);
        position = textbox_secure_real_offset(secure_boundaries,
          secure_boundary_count, textbox_hit_test(context, secure_display,
            (uint32_t) secure_display_length, context->mouse_pos.x - text_x));
      } else {
        position = textbox_hit_test(context, buffer, length,
          context->mouse_pos.x - text_x);
      }
      if (click_count >= 3) {
        context->textbox.anchor = 0;
        context->textbox.cursor = length;
        context->textbox.dragging = 0;
      } else if (click_count == 2) {
        uint32_t word_start = position;
        uint32_t word_end = position;
        textbox_word_range(buffer, length, position, &word_start, &word_end);
        context->textbox.anchor = word_start;
        context->textbox.cursor = word_end;
        context->textbox.dragging = 0;
      } else {
        context->textbox.cursor = position;
        if (!(context->key_down & TA_KEY_SHIFT)) {
          context->textbox.anchor = position;
        }
        context->textbox.dragging = 1;
      }
    } else if ((context->mouse_down & TA_MOUSE_LEFT) &&
        context->textbox.dragging) {
      if (secure) {
        textbox_secure_build(buffer, length, secure_display,
          secure_boundaries, &secure_display_length, &secure_boundary_count);
        position = textbox_secure_real_offset(secure_boundaries,
          secure_boundary_count, textbox_hit_test(context, secure_display,
            (uint32_t) secure_display_length, context->mouse_pos.x - text_x));
      } else {
        position = textbox_hit_test(context, buffer, length,
          context->mouse_pos.x - text_x);
      }
      context->textbox.cursor = position;
    }
    if (!(context->mouse_down & TA_MOUSE_LEFT)) {
      context->textbox.dragging = 0;
    }

    /* Edit commands are consumed in arrival order. This is the only place
    ** that applies keyboard editing, so text and commands cannot overtake each
    ** other and auto-repeat is not collapsed by the key bitmask. */
    {
      int event_index;
      for (event_index = 0; event_index < context->edit_event_count && focused;
          event_index++) {
        ta_EditEvent *event = &context->edit_events[event_index];
        int event_shift = (event->flags & TA_EDIT_FLAG_SHIFT) != 0;
        int event_has_selection = textbox_selection(&context->textbox,
          &selection_start, &selection_end);
        if (read_only && edit_command_mutates(event->command)) { continue; }
        switch (event->command) {
          case TA_EDIT_INSERT_TEXT: {
            char input[TA_INPUT_TEXT_CAPACITY];
            int input_length = event->text_length;
            if (input_length <= 0) { break; }
            if (input_length > (int) sizeof(input) - 1) {
              input_length = (int) sizeof(input) - 1;
            }
            if (event->text_offset < 0 ||
                event->text_offset >
                  (int) sizeof(context->input_text) - input_length) {
              break;
            }
            memcpy(input, context->input_text + event->text_offset,
              (size_t) input_length);
            input[input_length] = '\0';
            if (textbox_insert_at_selection(context, buffer, buffer_size,
                &length, input, numeric, decimal_separator, 1)) {
              result |= TA_RES_CHANGE;
            }
            break;
          }
          case TA_EDIT_BACKSPACE:
          case TA_EDIT_DELETE:
          case TA_EDIT_DELETE_WORD_BACKWARD:
          case TA_EDIT_DELETE_WORD_FORWARD:
          case TA_EDIT_DELETE_TO_LINE_START:
          case TA_EDIT_DELETE_TO_LINE_END: {
            uint32_t delete_start;
            uint32_t delete_end;
            if (textbox_delete_range_for_command(context, buffer, length,
                event->command, &delete_start, &delete_end) &&
                textbox_delete_range(context, buffer, &length, delete_start,
                  delete_end)) {
              result |= TA_RES_CHANGE;
            }
            break;
          }
          case TA_EDIT_MOVE_LEFT:
          case TA_EDIT_MOVE_RIGHT:
          case TA_EDIT_MOVE_WORD_LEFT:
          case TA_EDIT_MOVE_WORD_RIGHT:
          case TA_EDIT_MOVE_LINE_START:
          case TA_EDIT_MOVE_LINE_END:
          case TA_EDIT_MOVE_DOCUMENT_START:
          case TA_EDIT_MOVE_DOCUMENT_END:
            textbox_move_cursor(context, buffer, length, event->command,
              event_shift);
            break;
          case TA_EDIT_SELECT_ALL:
            context->textbox.anchor = 0;
            context->textbox.cursor = length;
            break;
          case TA_EDIT_COPY:
            if (event_has_selection && !secure) {
              textbox_copy_selection(context, buffer, selection_start,
                selection_end);
            }
            break;
          case TA_EDIT_CUT:
            if (event_has_selection) {
              if (!secure) {
                textbox_copy_selection(context, buffer, selection_start,
                  selection_end);
              }
              if (textbox_delete_range(context, buffer, &length,
                  selection_start, selection_end)) {
                result |= TA_RES_CHANGE;
              }
            }
            break;
          case TA_EDIT_PASTE: {
            int pasted = 0;
            if (!context->clipboard.get_text) { break; }
            pasted = context->clipboard.get_text(context->clipboard.user,
              context->clipboard_text, (int) sizeof(context->clipboard_text));
            if (pasted < 0) { pasted = 0; }
            if (pasted >= (int) sizeof(context->clipboard_text)) {
              pasted = (int) sizeof(context->clipboard_text) - 1;
            }
            context->clipboard_text[pasted] = '\0';
            if (pasted <= 0) { break; }
            {
              int character_index;
              for (character_index = 0; character_index < pasted;
                  character_index++) {
                if (context->clipboard_text[character_index] == '\r' ||
                    context->clipboard_text[character_index] == '\n') {
                  context->clipboard_text[character_index] = ' ';
                }
              }
            }
            if (textbox_insert_at_selection(context, buffer, buffer_size,
                &length, context->clipboard_text, numeric,
                decimal_separator, 0)) {
              result |= TA_RES_CHANGE;
            }
            break;
          }
          case TA_EDIT_UNDO:
            if (!secure &&
                textbox_history_undo(context, buffer, buffer_size, &length)) {
              result |= TA_RES_CHANGE;
            }
            break;
          case TA_EDIT_REDO:
            if (!secure &&
                textbox_history_redo(context, buffer, buffer_size, &length)) {
              result |= TA_RES_CHANGE;
            }
            break;
          case TA_EDIT_INSERT_NEWLINE:
          case TA_EDIT_SUBMIT:
            /* Enter commits a single-line field; a line break never enters
            ** its buffer. The multi-line editor handles the newline instead. */
            ta_set_focus(context, 0);
            result |= TA_RES_SUBMIT;
            memset(&context->textbox, 0, sizeof(context->textbox));
            focused = 0;
            break;
          case TA_EDIT_CANCEL:
            ta_set_focus(context, 0);
            memset(&context->textbox, 0, sizeof(context->textbox));
            focused = 0;
            break;
          case TA_EDIT_TAB:
            /* Focus movement is applied at ta_end, after the frame has
            ** registered its Tab order. */
            focused = 0;
            break;
          case TA_EDIT_INCREMENT:
          case TA_EDIT_DECREMENT:
          case TA_EDIT_PAGE_INCREMENT:
          case TA_EDIT_PAGE_DECREMENT:
          case TA_EDIT_MOVE_UP:
          case TA_EDIT_MOVE_DOWN:
          case TA_EDIT_MOVE_PAGE_UP:
          case TA_EDIT_MOVE_PAGE_DOWN:
            /* A numeric field installs a step hook so stepping happens at
            ** its ordered position in the edit queue. A plain text box
            ** ignores these commands. */
            if (context->numeric_step_hook) {
              if (context->numeric_step_hook(context->numeric_step_hook_user,
                  event->command, event->flags, buffer, buffer_size,
                  &context->textbox.cursor, &context->textbox.anchor)) {
                length = (uint32_t) strlen(buffer);
                result |= TA_RES_CHANGE;
              } else {
                length = (uint32_t) strlen(buffer);
              }
            }
            break;
          default:
            break;
        }
      }
    }
  }

  if (secure) {
    textbox_secure_build(buffer, length, secure_display, secure_boundaries,
      &secure_display_length, &secure_boundary_count);
    textbox_history_clear(&context->textbox.history);
  }
  if (focused) {
    textbox_spellcheck_update(context, buffer, length,
      interactive && !numeric && !secure &&
      !(options & TA_OPT_NOSPELLCHECK));
  }

  if (focused) {
    ta_draw_control_frame(context, id, rect,
      context->textbox.id ? TA_COLOR_BASEFOCUS : TA_COLOR_BASE, options);
  } else {
    ta_draw_control_frame(context, id, rect,
      context->hover == id ? TA_COLOR_BASEHOVER : TA_COLOR_BASE, options);
  }

  if (focused) {
    ta_Color color = context->style->colors[TA_COLOR_TEXT];
    ta_Color caret_color = context->style->colors[TA_COLOR_CARET];
    ta_Color selection_color = context->style->colors[TA_COLOR_SELECTION];
    int padding = context->style->padding;
    int inner_width = rect.w - padding * 2;
    int text_height_value;
    int text_width_value;
    int caret_x;
    int composition_length;
    int composition_width;
    int composition_caret;
    int visual_width;
    int visual_caret;
    int max_scroll;
    int text_x;
    int text_y;
    uint32_t composition_offset;
    if (inner_width < 1) { inner_width = 1; }
    font = context->style->font;
    text_height_value = context->text_height(font);
    if (secure) {
      text_width_value = context->text_width(font, secure_display,
        (int) secure_display_length);
      caret_x = context->text_width(font, secure_display,
        (int) textbox_secure_display_bytes(secure_boundaries,
          secure_boundary_count, context->textbox.cursor));
    } else {
      text_width_value = context->text_width(font, buffer, (int) length);
      caret_x = context->text_width(font, buffer,
        (int) context->textbox.cursor);
    }
    composition_length = secure ? 0 : (int) strlen(context->composition_text);
    composition_width = composition_length > 0
      ? context->text_width(font, context->composition_text, composition_length) : 0;
    composition_offset = textbox_boundary(context->composition_text,
      (uint32_t) composition_length, context->composition_cursor);
    composition_caret = composition_length > 0
      ? context->text_width(font, context->composition_text, (int) composition_offset) : 0;
    visual_width = text_width_value + composition_width;
    visual_caret = caret_x + composition_caret;
    text_y = rect.y + (rect.h - text_height_value) / 2;
    max_scroll = visual_width > inner_width ? visual_width - inner_width : 0;
    if (visual_width <= inner_width) {
      context->textbox.scroll_x = 0.0f;
    }
    if ((float) visual_caret - context->textbox.scroll_x >
        (float) (inner_width - 1)) {
      context->textbox.scroll_x = (float) (visual_caret - inner_width + 1);
    }
    if ((float) visual_caret < context->textbox.scroll_x) {
      context->textbox.scroll_x = (float) visual_caret;
    }
    if (context->textbox.scroll_x < 0.0f) { context->textbox.scroll_x = 0.0f; }
    if (context->textbox.scroll_x > (float) max_scroll) {
      context->textbox.scroll_x = (float) max_scroll;
    }
    if ((options & TA_OPT_ALIGNRIGHT) && visual_width <= inner_width) {
      text_x = rect.x + rect.w - padding - visual_width;
    } else {
      text_x = rect.x + padding - (int) context->textbox.scroll_x;
    }
    ta_push_clip_rect(context, ta_rect(rect.x + padding, rect.y, inner_width + 2, rect.h));
    if (textbox_selection(&context->textbox, &selection_start, &selection_end)) {
      int selection_start_x;
      int selection_end_x;
      if (secure) {
        selection_start_x = context->text_width(font, secure_display,
          (int) textbox_secure_display_bytes(secure_boundaries,
            secure_boundary_count, selection_start));
        selection_end_x = context->text_width(font, secure_display,
          (int) textbox_secure_display_bytes(secure_boundaries,
            secure_boundary_count, selection_end));
      } else {
        selection_start_x = context->text_width(font, buffer,
          (int) selection_start);
        selection_end_x = context->text_width(font, buffer,
          (int) selection_end);
      }
      if (selection_end_x > selection_start_x) {
        ta_draw_rect(context, ta_rect(text_x + selection_start_x, text_y, selection_end_x - selection_start_x, text_height_value),
          selection_color);
      }
    }
    if (secure) {
      ta_draw_text(context, font, secure_display,
        (int) secure_display_length, ta_vec2(text_x, text_y), color);
    } else if (composition_length > 0) {
      if (context->textbox.cursor > 0) {
        ta_draw_text(context, font, buffer, (int) context->textbox.cursor,
          ta_vec2(text_x, text_y), color);
      }
      ta_draw_text(context, font, context->composition_text, composition_length,
        ta_vec2(text_x + caret_x, text_y), color);
      if (composition_width > 0) {
        ta_draw_rect(context, ta_rect(text_x + caret_x, text_y + text_height_value - 1,
          composition_width, 1), caret_color);
      }
      if (context->textbox.cursor < length) {
        ta_draw_text(context, font, buffer + context->textbox.cursor,
          (int) (length - context->textbox.cursor),
          ta_vec2(text_x + caret_x + composition_width, text_y), color);
      }
    } else {
      ta_draw_text(context, font, buffer, -1, ta_vec2(text_x, text_y), color);
    }
    if (composition_length == 0 && !secure) {
      textbox_draw_spellcheck(context, buffer, length, text_x,
        text_y + text_height_value - 1);
    }
    if ((float) visual_caret >= context->textbox.scroll_x &&
        (float) visual_caret <= context->textbox.scroll_x + (float) inner_width) {
      ta_draw_rect(context, ta_rect(text_x + visual_caret, text_y, 1, text_height_value),
        caret_color);
    }
    context->textbox_caret_rect = ta_rect(text_x + visual_caret, text_y, 1, text_height_value);
    ta_pop_clip_rect(context);
  } else {
    ta_draw_control_text(context, secure ? secure_display : buffer, rect,
      TA_COLOR_TEXT, options);
  }

  {
    ta_AccessibilityNode *node = ta_accessibility_register(context, id,
      TA_ACCESSIBILITY_ROLE_TEXT_FIELD, rect, NULL,
      secure ? "" : buffer);
    if (node) {
      node->is_focused = context->focus == id;
      node->is_disabled = !interactive;
      node->is_read_only = read_only;
      if (secure) {
        node->has_text_selection = 0;
        node->text_caret = 0;
        node->text_selection_start = 0;
        node->text_selection_end = 0;
      }
    }
  }

  return result;
}


/*============================================================================
** multi-line text editor
**============================================================================*/

static uint32_t text_editor_paragraph_start(const char *buffer,
  uint32_t position)
{
  while (position > 0 && buffer[position - 1] != '\n') { position--; }
  return position;
}


static uint32_t text_editor_paragraph_end(const char *buffer, uint32_t length,
  uint32_t position)
{
  if (position > length) { position = length; }
  while (position < length && buffer[position] != '\n') { position++; }
  return position;
}


static int text_editor_grapheme_is_space(const char *buffer, uint32_t length,
  uint32_t position)
{
  ta_Utf8Codepoint decoded;
  return ta_utf8_decode(buffer, length, position, &decoded) &&
    ta_utf8_is_whitespace(decoded.codepoint);
}


static int text_editor_add_line(ta_TextEditorState *state, uint32_t start,
  uint32_t end, uint32_t paragraph_end, int width, int ends_paragraph)
{
  ta_TextEditorLine *line;
  if (state->line_count >= TA_TEXT_EDITOR_LINE_CAPACITY) {
    state->line_truncated = 1;
    return 0;
  }
  line = &state->lines[state->line_count++];
  line->start = start;
  line->end = end;
  line->paragraph_end = paragraph_end;
  line->width = width;
  line->ends_paragraph = (uint8_t) (ends_paragraph != 0);
  return 1;
}


/*
** Greedy word wrap over one logical paragraph. A break prefers the last space
** that still fits; an overlong word hard-wraps at the grapheme that overflows,
** so every visual line makes progress. The table is fixed storage: when it
** fills, the flag stays set and the rest of the text is simply not laid out.
*/
static void text_editor_rebuild_layout(ta_Context *context, const char *buffer,
  uint32_t length, int max_width, ta_TextEditorState *state)
{
  ta_Font font = context->style->font;
  uint32_t paragraph_start = 0;
  if (max_width < 1) { max_width = 1; }
  state->line_count = 0;
  state->line_truncated = 0;
  for (;;) {
    uint32_t paragraph_end = paragraph_start;
    while (paragraph_end < length && buffer[paragraph_end] != '\n') {
      paragraph_end++;
    }
    if (paragraph_start == paragraph_end) {
      if (!text_editor_add_line(state, paragraph_start, paragraph_end,
          paragraph_end, 0, 1)) {
        return;
      }
    } else {
      uint32_t line_start = paragraph_start;
      uint32_t cursor = paragraph_start;
      uint32_t last_break = UINT32_MAX;
      int line_width = 0;
      while (cursor < paragraph_end) {
        uint32_t next = (uint32_t) ta_utf8_next_grapheme(buffer, length,
          cursor);
        int grapheme_width;
        if (next <= cursor) { next = cursor + 1; }
        grapheme_width = context->text_width(font, buffer + cursor,
          (int) (next - cursor));
        if (line_width > 0 && line_width + grapheme_width > max_width) {
          uint32_t line_end = (last_break != UINT32_MAX &&
            last_break > line_start) ? last_break : cursor;
          int measured = context->text_width(font, buffer + line_start,
            (int) (line_end - line_start));
          if (!text_editor_add_line(state, line_start, line_end,
              paragraph_end, measured, 0)) {
            return;
          }
          line_start = line_end;
          cursor = line_start;
          line_width = 0;
          last_break = UINT32_MAX;
          continue;
        }
        line_width += grapheme_width;
        if (text_editor_grapheme_is_space(buffer, length, cursor)) {
          last_break = next;
        }
        cursor = next;
      }
      if (!text_editor_add_line(state, line_start, paragraph_end,
          paragraph_end, line_width, 1)) {
        return;
      }
    }
    if (paragraph_end >= length) { break; }
    paragraph_start = paragraph_end + 1;
  }
}


/* A soft-wrap boundary is one byte offset shared by two visual lines. The
** affinity flag decides which one the caret belongs to, so a click on the next
** line and a vertical move clamped to the previous line both render where the
** user aimed. */
static void text_editor_update_affinity(ta_TextEditorState *state,
  int line_index, uint32_t offset)
{
  state->prefer_next_line = 0;
  if (line_index <= 0 || line_index >= state->line_count) { return; }
  if (offset == state->lines[line_index].start &&
      offset == state->lines[line_index - 1].end &&
      !state->lines[line_index - 1].ends_paragraph) {
    state->prefer_next_line = 1;
  }
}


/* The visual line that displays `offset`. At a soft-wrap boundary the affinity
** flag chooses the previous line's end or the next line's start; a paragraph
** boundary stays on the line it ends. */
static int text_editor_line_for_offset(const ta_TextEditorState *state,
  uint32_t offset)
{
  int index;
  if (state->line_count <= 0) { return 0; }
  for (index = 0; index < state->line_count; index++) {
    const ta_TextEditorLine *line = &state->lines[index];
    if (offset < line->start) { return index > 0 ? index - 1 : 0; }
    if (offset < line->end) { return index; }
    if (offset == line->end) {
      if (state->prefer_next_line && !line->ends_paragraph &&
          index + 1 < state->line_count &&
          state->lines[index + 1].start == offset) {
        continue;
      }
      return index;
    }
    if (line->ends_paragraph && offset <= line->paragraph_end) {
      return index;
    }
  }
  return state->line_count - 1;
}


static int text_editor_offset_x(ta_Context *context, const char *buffer,
  const ta_TextEditorLine *line, uint32_t offset)
{
  if (offset < line->start) { return 0; }
  if (offset > line->end) { offset = line->end; }
  return context->text_width(context->style->font, buffer + line->start,
    (int) (offset - line->start));
}


static int text_editor_selection(const ta_TextEditorState *state,
  uint32_t *start, uint32_t *end)
{
  if (state->anchor == state->cursor) { return 0; }
  if (state->anchor < state->cursor) {
    *start = state->anchor;
    *end = state->cursor;
  } else {
    *start = state->cursor;
    *end = state->anchor;
  }
  return 1;
}


static void text_editor_initialize(ta_TextEditorState *state, ta_Id id,
  uint32_t length)
{
  memset(state, 0, sizeof(*state));
  state->id = id;
  state->cursor = length;
  state->anchor = length;
}


static uint32_t text_editor_copy_buffer(char *buffer, int buffer_size,
  const char *text)
{
  size_t length = strlen(text);
  size_t capacity = (size_t) buffer_size - 1;
  if (length > capacity) {
    length = capacity;
    while (length > 0 &&
        ((unsigned char) text[length] & 0xc0u) == 0x80u) {
      length--;
    }
  }
  memcpy(buffer, text, length);
  buffer[length] = '\0';
  return (uint32_t) length;
}


static void text_editor_clamp_scroll(ta_TextEditorState *state,
  int content_height, int visible_height)
{
  int maximum = content_height > visible_height
    ? content_height - visible_height : 0;
  if (state->scroll_y < 0.0f) { state->scroll_y = 0.0f; }
  if (state->scroll_y > (float) maximum) {
    state->scroll_y = (float) maximum;
  }
}


static void text_editor_reveal_caret(ta_TextEditorState *state,
  int line_index, int line_height, int visible_height)
{
  int top = line_index * line_height;
  int bottom = top + line_height;
  if ((float) top < state->scroll_y) {
    state->scroll_y = (float) top;
  }
  if ((float) bottom > state->scroll_y + (float) visible_height) {
    state->scroll_y = (float) (bottom - visible_height);
  }
}


/* Replace the selection (or insert at the caret) and record the replacement as
** one undo step. Input bytes that do not fit are dropped at a code-point
** boundary; the caller's buffer is never overrun. */
static int text_editor_replace_selection(ta_TextEditorState *state,
  char *buffer, int buffer_size, uint32_t *length, const char *input,
  int coalesce)
{
  ta_TextBoxHistoryTransaction transaction;
  uint32_t selection_start;
  uint32_t selection_end;
  uint32_t cursor_before = state->cursor;
  uint32_t anchor_before = state->anchor;
  uint32_t old_length = *length;
  uint32_t position;
  uint32_t inserted;
  int has_selection = text_editor_selection(state, &selection_start,
    &selection_end);
  int changed = 0;

  if (has_selection) {
    textbox_history_begin(&state->history, buffer, selection_start,
      selection_end - selection_start, old_length, cursor_before,
      anchor_before, &transaction);
    textbox_delete(buffer, length, selection_start, selection_end);
    state->cursor = selection_start;
    state->anchor = selection_start;
    position = selection_start;
    changed = 1;
  } else {
    position = state->cursor;
    transaction.is_valid = 0;
  }
  inserted = textbox_insert(buffer, buffer_size, length, position, input);
  if (inserted > 0) {
    state->cursor = position + inserted;
    state->anchor = state->cursor;
    changed = 1;
  }
  if (has_selection) {
    textbox_history_finish(&state->history, buffer, *length, state->cursor,
      state->anchor, &transaction);
  } else if (inserted > 0) {
    textbox_history_record_insert(&state->history, buffer, position, inserted,
      cursor_before, anchor_before, state->cursor, state->anchor, coalesce);
  }
  if (changed) {
    state->has_goal_column = 0;
    state->prefer_next_line = 0;
  }
  return changed;
}


/* Hit test one visual line. The boundary nearest the requested x wins, so a
** click in the second half of a grapheme places the caret after it. */
static uint32_t text_editor_hit_test_line(ta_Context *context,
  const char *buffer, const ta_TextEditorLine *line, int x)
{
  uint32_t position = line->start;
  int width = 0;
  if (x <= 0) { return line->start; }
  while (position < line->end) {
    uint32_t next = (uint32_t) ta_utf8_next_grapheme(buffer, line->paragraph_end,
      position);
    int grapheme_width;
    if (next <= position) { next = position + 1; }
    grapheme_width = context->text_width(context->style->font, buffer + position,
      (int) (next - position));
    if (x < width + grapheme_width / 2) { return position; }
    width += grapheme_width;
    position = next;
  }
  return line->end;
}


static uint32_t text_editor_hit_test(ta_Context *context, const char *buffer,
  const ta_TextEditorState *state, int x, int y, int origin_x, int origin_y,
  int line_height, int scroll_y, int *line_out)
{
  int line_index;
  if (state->line_count <= 0) {
    if (line_out) { *line_out = 0; }
    return 0;
  }
  line_index = (y - origin_y + scroll_y) / line_height;
  if (line_index < 0) { line_index = 0; }
  if (line_index >= state->line_count) {
    line_index = state->line_count - 1;
  }
  if (line_out) { *line_out = line_index; }
  return text_editor_hit_test_line(context, buffer, &state->lines[line_index],
    x - origin_x);
}


static void text_editor_move_vertical(ta_Context *context, const char *buffer,
  uint32_t length, ta_TextEditorState *state, int delta, int extend)
{
  int current_line;
  int target_line;
  uint32_t offset;
  if (state->line_count <= 0) { return; }
  current_line = text_editor_line_for_offset(state, state->cursor);
  if (!state->has_goal_column) {
    state->goal_column = text_editor_offset_x(context, buffer,
      &state->lines[current_line], state->cursor);
    state->has_goal_column = 1;
  }
  target_line = current_line + delta;
  if (target_line < 0) { target_line = 0; }
  if (target_line >= state->line_count) {
    target_line = state->line_count - 1;
  }
  if (target_line == current_line) {
    offset = delta < 0 ? 0 : length;
  } else {
    offset = text_editor_hit_test_line(context, buffer,
      &state->lines[target_line], state->goal_column);
  }
  state->cursor = offset;
  text_editor_update_affinity(state, target_line, offset);
  if (!extend) { state->anchor = offset; }
}


static void text_editor_move_page(ta_Context *context, const char *buffer,
  uint32_t length, ta_TextEditorState *state, int direction, int line_height,
  int visible_height, int extend)
{
  int visible_lines = visible_height / line_height;
  int steps;
  if (visible_lines < 2) { visible_lines = 2; }
  steps = visible_lines - 1;
  text_editor_move_vertical(context, buffer, length, state, direction * steps,
    extend);
}


static void text_editor_move_line_edge(const char *buffer, uint32_t length,
  ta_TextEditorState *state, int to_end, int extend)
{
  uint32_t offset = to_end
    ? text_editor_paragraph_end(buffer, length, state->cursor)
    : text_editor_paragraph_start(buffer, state->cursor);
  state->cursor = offset;
  if (!extend) { state->anchor = offset; }
  state->has_goal_column = 0;
  state->prefer_next_line = 0;
}


static void text_editor_move_document(ta_TextEditorState *state,
  uint32_t length, int to_end, int extend)
{
  uint32_t offset = to_end ? length : 0;
  state->cursor = offset;
  if (!extend) { state->anchor = offset; }
  state->has_goal_column = 0;
  state->prefer_next_line = 0;
}


static void text_editor_move_cursor(ta_Context *context, const char *buffer,
  uint32_t length, ta_TextEditorState *state, int command, int extend,
  int line_height, int visible_height)
{
  uint32_t selection_start;
  uint32_t selection_end;
  uint32_t cursor = state->cursor;
  int has_selection = text_editor_selection(state, &selection_start,
    &selection_end);
  int moving_left = command == TA_EDIT_MOVE_LEFT ||
    command == TA_EDIT_MOVE_WORD_LEFT;
  int moving_right = command == TA_EDIT_MOVE_RIGHT ||
    command == TA_EDIT_MOVE_WORD_RIGHT;

  if (!extend && has_selection && (moving_left || moving_right)) {
    state->cursor = moving_left ? selection_start : selection_end;
    state->anchor = state->cursor;
    state->has_goal_column = 0;
    state->prefer_next_line = 0;
    if (state->line_count > 0) {
      int line = text_editor_line_for_offset(state, state->cursor);
      text_editor_update_affinity(state, line, state->cursor);
    }
    return;
  }

  switch (command) {
    case TA_EDIT_MOVE_LEFT:
      cursor = (uint32_t) ta_utf8_prev_grapheme(buffer, length, cursor);
      break;
    case TA_EDIT_MOVE_RIGHT:
      cursor = (uint32_t) ta_utf8_next_grapheme(buffer, length, cursor);
      break;
    case TA_EDIT_MOVE_WORD_LEFT:
      cursor = textbox_prev_word(buffer, length, cursor);
      break;
    case TA_EDIT_MOVE_WORD_RIGHT:
      cursor = textbox_next_word(buffer, length, cursor);
      break;
    case TA_EDIT_MOVE_LINE_START:
      text_editor_move_line_edge(buffer, length, state, 0, extend);
      return;
    case TA_EDIT_MOVE_LINE_END:
      text_editor_move_line_edge(buffer, length, state, 1, extend);
      return;
    case TA_EDIT_MOVE_DOCUMENT_START:
      text_editor_move_document(state, length, 0, extend);
      return;
    case TA_EDIT_MOVE_DOCUMENT_END:
      text_editor_move_document(state, length, 1, extend);
      return;
    case TA_EDIT_MOVE_UP:
      text_editor_move_vertical(context, buffer, length, state, -1, extend);
      return;
    case TA_EDIT_MOVE_DOWN:
      text_editor_move_vertical(context, buffer, length, state, 1, extend);
      return;
    case TA_EDIT_MOVE_PAGE_UP:
      text_editor_move_page(context, buffer, length, state, -1, line_height,
        visible_height, extend);
      return;
    case TA_EDIT_MOVE_PAGE_DOWN:
      text_editor_move_page(context, buffer, length, state, 1, line_height,
        visible_height, extend);
      return;
    default:
      return;
  }
  state->cursor = cursor;
  state->prefer_next_line = (uint8_t) (moving_right != 0);
  if (!extend) { state->anchor = cursor; }
  state->has_goal_column = 0;
}


/* Resolve a deletion command to a byte range. Word and line deletion stay
** inside the logical line; a plain Backspace/Delete at a line edge removes the
** newline and joins the two lines. */
static int text_editor_delete_range_for_command(const ta_TextEditorState *state,
  const char *buffer, uint32_t length, int command, uint32_t *start,
  uint32_t *end)
{
  uint32_t cursor = state->cursor;
  uint32_t line_start;
  uint32_t line_end;
  if (text_editor_selection(state, start, end)) {
    return *start < *end;
  }
  if (command == TA_EDIT_BACKSPACE ||
      command == TA_EDIT_DELETE_WORD_BACKWARD ||
      command == TA_EDIT_DELETE_TO_LINE_START) {
    if (cursor == 0) { return 0; }
    if (command == TA_EDIT_BACKSPACE) {
      *start = (uint32_t) ta_utf8_prev_grapheme(buffer, length, cursor);
    } else if (command == TA_EDIT_DELETE_WORD_BACKWARD) {
      line_start = text_editor_paragraph_start(buffer, cursor);
      *start = textbox_prev_word(buffer, length, cursor);
      if (*start < line_start) { *start = line_start; }
      if (*start == cursor) {
        *start = (uint32_t) ta_utf8_prev_grapheme(buffer, length, cursor);
      }
    } else {
      *start = text_editor_paragraph_start(buffer, cursor);
    }
    *end = cursor;
  } else {
    if (cursor >= length) { return 0; }
    *start = cursor;
    if (command == TA_EDIT_DELETE) {
      *end = (uint32_t) ta_utf8_next_grapheme(buffer, length, cursor);
    } else if (command == TA_EDIT_DELETE_WORD_FORWARD) {
      line_end = text_editor_paragraph_end(buffer, length, cursor);
      *end = textbox_next_word(buffer, length, cursor);
      if (*end > line_end) { *end = line_end; }
      if (*end == cursor) {
        *end = (uint32_t) ta_utf8_next_grapheme(buffer, length, cursor);
      }
    } else {
      *end = text_editor_paragraph_end(buffer, length, cursor);
    }
  }
  return *start < *end;
}


/* Line endings are normalized to LF. A CRLF pair becomes one line break, and a
** lone CR becomes one too, so text copied from Windows or old documents never
** leaves a literal carriage return in the editor buffer. */
static int text_editor_normalize_line_endings(char *text, int length)
{
  int read_index = 0;
  int write_index = 0;
  while (read_index < length) {
    if (text[read_index] == '\r') {
      text[write_index++] = '\n';
      if (read_index + 1 < length && text[read_index + 1] == '\n') {
        read_index++;
      }
    } else {
      text[write_index++] = text[read_index];
    }
    read_index++;
  }
  text[write_index] = '\0';
  return write_index;
}


static void text_editor_draw_selection(ta_Context *context, const char *buffer,
  const ta_TextEditorState *state, int origin_x, int origin_y,
  int line_height, int scroll_y, uint32_t selection_start,
  uint32_t selection_end)
{
  ta_Color color = context->style->colors[TA_COLOR_SELECTION];
  int index;
  for (index = 0; index < state->line_count; index++) {
    const ta_TextEditorLine *line = &state->lines[index];
    uint32_t start = selection_start > line->start
      ? selection_start : line->start;
    uint32_t end = selection_end < line->end
      ? selection_end : line->end;
    int y = origin_y + index * line_height - scroll_y;
    if (start < end) {
      int start_x = text_editor_offset_x(context, buffer, line, start);
      int end_x = text_editor_offset_x(context, buffer, line, end);
      if (end_x > start_x) {
        ta_draw_rect(context, ta_rect(origin_x + start_x, y,
          end_x - start_x, line_height), color);
      }
    } else if (line->start == line->end &&
        selection_start <= line->start && selection_end > line->start) {
      int marker = line_height / 4;
      if (marker < 2) { marker = 2; }
      ta_draw_rect(context, ta_rect(origin_x, y, marker, line_height), color);
    }
    if (line->ends_paragraph && selection_end > line->paragraph_end) {
      int marker = line_height / 4;
      if (marker < 2) { marker = 2; }
      ta_draw_rect(context, ta_rect(origin_x + line->width, y, marker,
        line_height), color);
    }
  }
}


int ta_text_editor(ta_Context *context, char *buffer, int buffer_size,
  ta_TextEditorState *state, int options)
{
  ta_Id id;
  ta_Rect rect;
  if (!context || !state) { return 0; }
  id = ta_get_id(context, &state, (int) sizeof(state));
  rect = ta_layout_next(context);
  return ta_text_editor_ex(context, buffer, buffer_size, state, id, rect,
    options);
}


int ta_text_editor_ex(ta_Context *context, char *buffer, int buffer_size,
  ta_TextEditorState *state, ta_Id id, ta_Rect rect, int options)
{
  int result = 0;
  uint32_t length;
  uint32_t selection_start = 0;
  uint32_t selection_end = 0;
  int interactive;
  int pointer_enabled;
  int read_only;
  int focused;
  int has_selection;
  int padding;
  int inner_x;
  int inner_y;
  int inner_width;
  int inner_height;
  int line_height;
  int content_height;
  int scroll_y;
  int caret_line = 0;
  int layout_dirty = 0;
  int reveal_caret = 0;
  int focus_gained;
  int mouse_over_text;
  int composition_length;
  int composition_width = 0;
  int composition_caret = 0;
  int line_caret_x = 0;
  ta_Font font;
  ta_Color text_color;
  ta_Color caret_color;

  if (!context || !buffer || !state || buffer_size <= 0) { return 0; }
  if (!id) { id = ta_get_id(context, &state, (int) sizeof(state)); }
  length = (uint32_t) strlen(buffer);
  if (length >= (uint32_t) buffer_size) {
    length = (uint32_t) buffer_size - 1;
  }
  if (state->id != id) {
    /* A new buffer or a stale state: caret, scroll and history start clean.
    ** Focus changes do not clear caller-owned editor state. */
    text_editor_initialize(state, id, length);
  }

  ta_update_control(context, id, rect,
    options | TA_OPT_HOLDFOCUS | TA_OPT_FOCUSABLE);
  interactive = !(options & TA_OPT_NOINTERACT);
  read_only = (options & TA_OPT_READ_ONLY) != 0;
  pointer_enabled = interactive &&
    (!context->popup_modal || (options & TA_OPT_POPUP_CHILD));
  if (interactive) {
    char requested[TA_ACCESSIBILITY_VALUE_CAPACITY];
    int pressed = ta_accessibility_consume_press(context, id);
    if (!read_only && ta_accessibility_consume_set_value(context, id,
        requested, (int) sizeof(requested))) {
      text_editor_normalize_line_endings(requested, (int) strlen(requested));
      length = text_editor_copy_buffer(buffer, buffer_size, requested);
      memset(&state->history, 0, sizeof(state->history));
      state->cursor = length;
      state->anchor = length;
      state->has_goal_column = 0;
      state->prefer_next_line = 0;
      reveal_caret = 1;
      result |= TA_RES_CHANGE;
      ta_set_focus(context, id);
    }
    if (pressed) { ta_set_focus(context, id); }
  }
  focused = (context->focus == id);
  focus_gained = focused && !state->was_focused;
  state->cursor = textbox_boundary(buffer, length, state->cursor);
  state->anchor = textbox_boundary(buffer, length, state->anchor);
  if (state->cursor != state->last_cursor) { reveal_caret = 1; }
  font = context->style->font;
  padding = context->style->padding;
  inner_x = rect.x + padding;
  inner_y = rect.y + padding;
  inner_width = rect.w - padding * 2;
  inner_height = rect.h - padding * 2;
  if (inner_width < 1) { inner_width = 1; }
  if (inner_height < 1) { inner_height = 1; }
  line_height = context->text_height(font);
  if (line_height < 1) { line_height = 1; }
  if (state->last_width != inner_width || state->last_height != inner_height) {
    reveal_caret = 1;
  }
  text_editor_rebuild_layout(context, buffer, length, inner_width, state);
  mouse_over_text = ta_mouse_over(context,
    ta_rect(inner_x, inner_y, inner_width, inner_height));

  if (pointer_enabled && mouse_over_text &&
      context->scroll_delta.y != 0.0f) {
    /* The wheel scrolls the editor itself, not whichever container holds it.
    ** The caret is not revealed here: scrolling away from it is intentional. */
    state->scroll_y += context->scroll_delta.y;
    context->scroll_delta = ta_vec2(0, 0);
    text_editor_clamp_scroll(state, state->line_count * line_height,
      inner_height);
  }

  if (focused && pointer_enabled) {
    if ((context->mouse_pressed & TA_MOUSE_LEFT) && mouse_over_text) {
      int click_count = context->mouse_click_count;
      int click_line = 0;
      uint32_t position;
      if (click_count < 1) { click_count = 1; }
      position = text_editor_hit_test(context, buffer, state,
        context->mouse_pos.x, context->mouse_pos.y, inner_x, inner_y,
        line_height, (int) state->scroll_y, &click_line);
      if (click_count >= 3) {
        state->anchor = 0;
        state->cursor = length;
        state->dragging = 0;
        state->prefer_next_line = 0;
      } else if (click_count == 2) {
        uint32_t word_start = position;
        uint32_t word_end = position;
        int word_line;
        textbox_word_range(buffer, length, position, &word_start, &word_end);
        state->anchor = word_start;
        state->cursor = word_end;
        state->dragging = 0;
        state->prefer_next_line = 0;
        word_line = text_editor_line_for_offset(state, word_end);
        text_editor_update_affinity(state, word_line, word_end);
      } else {
        state->cursor = position;
        if (!(context->key_down & TA_KEY_SHIFT)) {
          state->anchor = position;
        }
        state->dragging = 1;
        text_editor_update_affinity(state, click_line, position);
      }
      state->has_goal_column = 0;
      reveal_caret = 1;
    } else if ((context->mouse_down & TA_MOUSE_LEFT) && state->dragging) {
      int drag_line = 0;
      state->cursor = text_editor_hit_test(context, buffer, state,
        context->mouse_pos.x, context->mouse_pos.y, inner_x, inner_y,
        line_height, (int) state->scroll_y, &drag_line);
      text_editor_update_affinity(state, drag_line, state->cursor);
      state->has_goal_column = 0;
      reveal_caret = 1;
    }
    if (!(context->mouse_down & TA_MOUSE_LEFT)) {
      state->dragging = 0;
    }
  }

  if (focused && interactive) {
    int event_index;
    for (event_index = 0;
        event_index < context->edit_event_count && focused; event_index++) {
      ta_EditEvent *event;
      int event_shift;
      int event_has_selection;
      uint32_t event_selection_start = 0;
      uint32_t event_selection_end = 0;
      if (layout_dirty) {
        text_editor_rebuild_layout(context, buffer, length, inner_width,
          state);
        layout_dirty = 0;
      }
      event = &context->edit_events[event_index];
      event_shift = (event->flags & TA_EDIT_FLAG_SHIFT) != 0;
      event_has_selection = text_editor_selection(state, &event_selection_start,
        &event_selection_end);
      if (read_only && edit_command_mutates(event->command)) { continue; }
      switch (event->command) {
        case TA_EDIT_INSERT_TEXT: {
          char input[TA_INPUT_TEXT_CAPACITY];
          int input_length = event->text_length;
          if (input_length <= 0) { break; }
          if (input_length > (int) sizeof(input) - 1) {
            input_length = (int) sizeof(input) - 1;
          }
          if (event->text_offset < 0 ||
              event->text_offset >
                (int) sizeof(context->input_text) - input_length) {
            break;
          }
          memcpy(input, context->input_text + event->text_offset,
            (size_t) input_length);
          input[input_length] = '\0';
          input_length = text_editor_normalize_line_endings(input,
            input_length);
          if (input_length <= 0) { break; }
          if (text_editor_replace_selection(state, buffer, buffer_size,
              &length, input, 1)) {
            layout_dirty = 1;
            reveal_caret = 1;
            result |= TA_RES_CHANGE;
          }
          break;
        }
        case TA_EDIT_INSERT_NEWLINE:
          if (text_editor_replace_selection(state, buffer, buffer_size,
              &length, "\n", 0)) {
            layout_dirty = 1;
            reveal_caret = 1;
            result |= TA_RES_CHANGE;
          }
          break;
        case TA_EDIT_BACKSPACE:
        case TA_EDIT_DELETE:
        case TA_EDIT_DELETE_WORD_BACKWARD:
        case TA_EDIT_DELETE_WORD_FORWARD:
        case TA_EDIT_DELETE_TO_LINE_START:
        case TA_EDIT_DELETE_TO_LINE_END: {
          uint32_t delete_start;
          uint32_t delete_end;
          if (text_editor_delete_range_for_command(state, buffer, length,
              event->command, &delete_start, &delete_end) &&
              textbox_history_delete_range(&state->history, buffer, &length,
                &state->cursor, &state->anchor, delete_start, delete_end)) {
            state->has_goal_column = 0;
            state->prefer_next_line = 0;
            layout_dirty = 1;
            reveal_caret = 1;
            result |= TA_RES_CHANGE;
          }
          break;
        }
        case TA_EDIT_MOVE_LEFT:
        case TA_EDIT_MOVE_RIGHT:
        case TA_EDIT_MOVE_WORD_LEFT:
        case TA_EDIT_MOVE_WORD_RIGHT:
        case TA_EDIT_MOVE_LINE_START:
        case TA_EDIT_MOVE_LINE_END:
        case TA_EDIT_MOVE_UP:
        case TA_EDIT_MOVE_DOWN:
        case TA_EDIT_MOVE_DOCUMENT_START:
        case TA_EDIT_MOVE_DOCUMENT_END:
        case TA_EDIT_MOVE_PAGE_UP:
        case TA_EDIT_MOVE_PAGE_DOWN:
          text_editor_move_cursor(context, buffer, length, state,
            event->command, event_shift, line_height, inner_height);
          reveal_caret = 1;
          break;
        case TA_EDIT_SELECT_ALL:
          state->anchor = 0;
          state->cursor = length;
          state->has_goal_column = 0;
          state->prefer_next_line = 0;
          reveal_caret = 1;
          break;
        case TA_EDIT_COPY:
          if (event_has_selection) {
            textbox_copy_selection(context, buffer, event_selection_start,
              event_selection_end);
          }
          break;
        case TA_EDIT_CUT:
          if (event_has_selection) {
            textbox_copy_selection(context, buffer, event_selection_start,
              event_selection_end);
            if (textbox_history_delete_range(&state->history, buffer, &length,
                &state->cursor, &state->anchor, event_selection_start,
                event_selection_end)) {
              state->has_goal_column = 0;
              state->prefer_next_line = 0;
              layout_dirty = 1;
              reveal_caret = 1;
              result |= TA_RES_CHANGE;
            }
          }
          break;
        case TA_EDIT_PASTE: {
          int pasted;
          if (!context->clipboard.get_text) { break; }
          pasted = context->clipboard.get_text(context->clipboard.user,
            context->clipboard_text, (int) sizeof(context->clipboard_text));
          if (pasted < 0) { pasted = 0; }
          if (pasted >= (int) sizeof(context->clipboard_text)) {
            pasted = (int) sizeof(context->clipboard_text) - 1;
          }
          context->clipboard_text[pasted] = '\0';
          pasted = text_editor_normalize_line_endings(context->clipboard_text,
            pasted);
          if (pasted <= 0) { break; }
          if (text_editor_replace_selection(state, buffer, buffer_size,
              &length, context->clipboard_text, 0)) {
            layout_dirty = 1;
            reveal_caret = 1;
            result |= TA_RES_CHANGE;
          }
          break;
        }
        case TA_EDIT_UNDO:
        case TA_EDIT_REDO:
          if (textbox_history_apply_range(&state->history, buffer,
              buffer_size, &length, &state->cursor, &state->anchor,
              event->command == TA_EDIT_REDO)) {
            state->has_goal_column = 0;
            state->prefer_next_line = 0;
            layout_dirty = 1;
            reveal_caret = 1;
            result |= TA_RES_CHANGE;
          }
          break;
        case TA_EDIT_SUBMIT:
          ta_set_focus(context, 0);
          result |= TA_RES_SUBMIT;
          focused = 0;
          break;
        case TA_EDIT_CANCEL:
          ta_set_focus(context, 0);
          focused = 0;
          break;
        case TA_EDIT_TAB:
          /* Focus movement is applied at ta_end, after the frame registers
          ** its Tab order. */
          focused = 0;
          break;
        default:
          break;
      }
    }
  }
  if (layout_dirty) {
    text_editor_rebuild_layout(context, buffer, length, inner_width, state);
  }

  state->cursor = textbox_boundary(buffer, length, state->cursor);
  state->anchor = textbox_boundary(buffer, length, state->anchor);
  content_height = state->line_count * line_height;
  has_selection = text_editor_selection(state, &selection_start,
    &selection_end);

  if (focused) {
    caret_line = text_editor_line_for_offset(state, state->cursor);
    if (reveal_caret || focus_gained) {
      text_editor_reveal_caret(state, caret_line, line_height, inner_height);
    }
  }
  text_editor_clamp_scroll(state, content_height, inner_height);
  scroll_y = (int) state->scroll_y;
  composition_length = (int) strlen(context->composition_text);
  if (!focused || !interactive) { composition_length = 0; }
  if (composition_length > 0 && state->line_count > 0) {
    uint32_t composition_offset = textbox_boundary(context->composition_text,
      (uint32_t) composition_length, context->composition_cursor);
    composition_width = context->text_width(font, context->composition_text,
      composition_length);
    composition_caret = context->text_width(font, context->composition_text,
      (int) composition_offset);
    line_caret_x = text_editor_offset_x(context, buffer,
      &state->lines[caret_line], state->cursor);
  }

  if (focused) {
    ta_draw_control_frame(context, id, rect, TA_COLOR_BASEFOCUS, options);
  } else {
    ta_draw_control_frame(context, id, rect,
      context->hover == id ? TA_COLOR_BASEHOVER : TA_COLOR_BASE, options);
  }

  ta_clip_push(context, ta_rect(inner_x, inner_y, inner_width, inner_height));
  if (has_selection) {
    text_editor_draw_selection(context, buffer, state, inner_x, inner_y,
      line_height, scroll_y, selection_start, selection_end);
  }
  text_color = context->style->colors[TA_COLOR_TEXT];
  {
    int index;
    for (index = 0; index < state->line_count; index++) {
      const ta_TextEditorLine *line = &state->lines[index];
      int y = inner_y + index * line_height - scroll_y;
      if (y + line_height <= inner_y || y >= inner_y + inner_height) {
        continue;
      }
      if (composition_length > 0 && index == caret_line) {
        uint32_t split = state->cursor;
        int split_x;
        if (split < line->start) { split = line->start; }
        if (split > line->end) { split = line->end; }
        split_x = text_editor_offset_x(context, buffer, line, split);
        if (split > line->start) {
          ta_draw_text(context, font, buffer + line->start,
            (int) (split - line->start), ta_vec2(inner_x, y), text_color);
        }
        ta_draw_text(context, font, context->composition_text,
          composition_length, ta_vec2(inner_x + split_x, y), text_color);
        if (line->end > split) {
          ta_draw_text(context, font, buffer + split,
            (int) (line->end - split),
            ta_vec2(inner_x + split_x + composition_width, y), text_color);
        }
      } else if (line->end > line->start) {
        ta_draw_text(context, font, buffer + line->start,
          (int) (line->end - line->start), ta_vec2(inner_x, y), text_color);
      }
    }
  }
  caret_color = context->style->colors[TA_COLOR_CARET];
  if (composition_length > 0) {
    int y = inner_y + caret_line * line_height - scroll_y;
    if (composition_width > 0) {
      ta_draw_rect(context, ta_rect(inner_x + line_caret_x,
        y + line_height - 1, composition_width, 1), caret_color);
    }
  }
  if (focused && interactive) {
    int caret_x = inner_x + line_caret_x + composition_caret;
    int caret_y = inner_y + caret_line * line_height - scroll_y;
    int caret_height = line_height;
    if (composition_length == 0) {
      caret_x = inner_x + text_editor_offset_x(context, buffer,
        &state->lines[caret_line], state->cursor);
    }
    if (caret_x < inner_x) { caret_x = inner_x; }
    if (caret_x > inner_x + inner_width - 1) {
      caret_x = inner_x + inner_width - 1;
    }
    if (caret_y + caret_height > inner_y + inner_height) {
      caret_height = inner_y + inner_height - caret_y;
    }
    if (caret_y < inner_y) { caret_y = inner_y; }
    if (caret_height < 1) { caret_height = 1; }
    ta_draw_rect(context, ta_rect(caret_x, caret_y, 1, caret_height),
      caret_color);
    context->textbox_caret_rect = ta_rect(caret_x, caret_y, 1, caret_height);
  }
  ta_clip_pop(context);

  {
    ta_AccessibilityNode *node = ta_accessibility_register(context, id,
      TA_ACCESSIBILITY_ROLE_MULTILINE_TEXT_FIELD, rect, NULL, buffer);
    if (node) {
      node->is_focused = focused;
      node->is_disabled = !interactive;
      node->is_read_only = read_only;
      node->is_selected = has_selection;
      if (focused) {
        uint32_t caret = state->cursor;
        uint32_t anchor = state->anchor;
        node->has_text_selection = 1;
        node->text_caret = (int) caret;
        node->text_selection_start = (int) (anchor < caret ? anchor : caret);
        node->text_selection_end = (int) (anchor < caret ? caret : anchor);
      }
    }
  }
  if (state->was_focused && !focused) {
    /* The native marked text belongs to this field. Leaving it behind would
    ** paint a stale composition at the next field's caret. */
    context->composition_text[0] = '\0';
    context->composition_cursor = 0;
  }
  state->last_cursor = state->cursor;
  state->last_width = inner_width;
  state->last_height = inner_height;
  state->was_focused = (uint8_t) (focused != 0);

  return result;
}


static int number_textbox(ta_Context *context, ta_Real *value, ta_Rect rect,
  ta_Id id) {
  if (context->mouse_pressed == TA_MOUSE_LEFT && context->key_down & TA_KEY_SHIFT &&
      context->hover == id
  ) {
    context->number_edit = id;
    snprintf(context->number_edit_buf, sizeof(context->number_edit_buf),
      TA_REAL_FMT, *value);
  }
  if (context->number_edit == id) {
    int result = ta_textbox_raw(
      context, context->number_edit_buf, sizeof(context->number_edit_buf), id,
      rect, TA_OPT_NUMERIC);
    if (result & TA_RES_SUBMIT || context->focus != id) {
      *value = strtod(context->number_edit_buf, NULL);
      context->number_edit = 0;
    } else {
      return 1;
    }
  }
  return 0;
}


int ta_textbox_ex(ta_Context *context, char *buffer, int buffer_size, int options) {
  ta_Id id = ta_get_id(context, &buffer, sizeof(buffer));
  ta_Rect rect = ta_layout_next(context);
  return ta_textbox_raw(context, buffer, buffer_size, id, rect, options);
}


int ta_slider_ex(ta_Context *context, ta_Real *value, ta_Real low, ta_Real high,
  ta_Real step, const char *format, int options)
{
  char buffer[TA_MAX_FMT + 1];
  ta_Rect thumb;
  int thumb_x, thumb_width, result = 0;
  ta_Real previous_value = *value;
  ta_Real current_value = previous_value;
  ta_Id id = ta_get_id(context, &value, sizeof(value));
  ta_Rect base_rect = ta_layout_next(context);

  /* handle text input mode */
  if (number_textbox(context, &current_value, base_rect, id)) {
    return result;
  }

  /* handle normal mode */
  ta_update_control(context, id, base_rect, options | TA_OPT_FOCUSABLE);
  if (!(options & TA_OPT_NOINTERACT)) {
    char requested[TA_ACCESSIBILITY_VALUE_CAPACITY];
    int increments = ta_accessibility_consume_increment(context, id);
    int decrements = ta_accessibility_consume_decrement(context, id);
    if (ta_accessibility_consume_press(context, id)) {
      ta_set_focus(context, id);
    }
    if (ta_accessibility_consume_set_value(context, id, requested,
        (int) sizeof(requested))) {
      current_value = (ta_Real) strtod(requested, NULL);
    }
    if (increments != 0 || decrements != 0) {
      ta_Real adjust_step = step ? step : (high - low) / 100;
      current_value += (ta_Real) (increments - decrements) * adjust_step;
    }
  }

  /* handle input */
  if (context->focus == id &&
      (context->mouse_down | context->mouse_pressed) == TA_MOUSE_LEFT)
  {
    current_value = low + (context->mouse_pos.x - base_rect.x) *
      (high - low) / base_rect.w;
    if (step) {
      current_value =
        ((long long)((current_value + step / 2) / step)) * step;
    }
  }
  if (context->focus == id) {
    ta_Real keyboard_step = step ? step : (high - low) / 100;
    if (context->key_down & TA_KEY_SHIFT) { keyboard_step /= 10; }
    if (context->key_pressed & (TA_KEY_LEFT | TA_KEY_DOWN)) {
      current_value -= keyboard_step;
    }
    if (context->key_pressed & (TA_KEY_RIGHT | TA_KEY_UP)) {
      current_value += keyboard_step;
    }
    if (context->key_pressed & TA_KEY_HOME) { current_value = low; }
    if (context->key_pressed & TA_KEY_END) { current_value = high; }
  }
  /* clamp and store value, update result */
  *value = current_value = ta_clamp(current_value, low, high);
  if (previous_value != current_value) { result |= TA_RES_CHANGE; }

  /* draw base */
  ta_draw_control_frame(context, id, base_rect, TA_COLOR_BASE, options);
  /* draw thumb */
  thumb_width = context->style->thumb_size;
  thumb_x = (current_value - low) * (base_rect.w - thumb_width) /
    (high - low);
  thumb = ta_rect(base_rect.x + thumb_x, base_rect.y, thumb_width,
    base_rect.h);
  ta_draw_control_frame(context, id, thumb, TA_COLOR_BUTTON, options);
  /* draw text  */
  snprintf(buffer, sizeof(buffer), format, current_value);
  {
    ta_AccessibilityNode *node = ta_accessibility_register(context, id,
      TA_ACCESSIBILITY_ROLE_SLIDER, base_rect, NULL, buffer);
    if (node) {
      node->is_focused = context->focus == id;
      node->is_disabled = (options & TA_OPT_NOINTERACT) != 0;
      node->has_numeric_value = 1;
      node->numeric_value = current_value;
      node->numeric_minimum = low;
      node->numeric_maximum = high;
    }
  }
  ta_draw_control_text(context, buffer, base_rect, TA_COLOR_TEXT, options);

  return result;
}


int ta_number_ex(ta_Context *context, ta_Real *value, ta_Real step,
  const char *format, int options)
{
  char buffer[TA_MAX_FMT + 1];
  int result = 0;
  ta_Id id = ta_get_id(context, &value, sizeof(value));
  ta_Rect base_rect = ta_layout_next(context);
  ta_Real previous_value = *value;

  /* handle text input mode */
  if (number_textbox(context, value, base_rect, id)) { return result; }

  /* handle normal mode */
  ta_update_control(context, id, base_rect, options | TA_OPT_FOCUSABLE);
  if (!(options & TA_OPT_NOINTERACT)) {
    char requested[TA_ACCESSIBILITY_VALUE_CAPACITY];
    int increments = ta_accessibility_consume_increment(context, id);
    int decrements = ta_accessibility_consume_decrement(context, id);
    if (ta_accessibility_consume_press(context, id)) {
      ta_set_focus(context, id);
    }
    if (ta_accessibility_consume_set_value(context, id, requested,
        (int) sizeof(requested))) {
      *value = (ta_Real) strtod(requested, NULL);
    }
    if (increments != 0 || decrements != 0) {
      ta_Real adjust_step = step ? step : 1;
      *value += (ta_Real) (increments - decrements) * adjust_step;
    }
  }

  /* handle input */
  if (context->focus == id && context->mouse_down == TA_MOUSE_LEFT) {
    *value += context->mouse_delta.x * step;
  }
  if (context->focus == id) {
    ta_Real keyboard_step = step ? step : 1;
    if (context->key_down & TA_KEY_SHIFT) { keyboard_step *= 10; }
    if (context->key_pressed & TA_KEY_UP) { *value += keyboard_step; }
    if (context->key_pressed & TA_KEY_DOWN) { *value -= keyboard_step; }
  }
  /* set flag if value changed */
  if (*value != previous_value) { result |= TA_RES_CHANGE; }

  /* draw base */
  ta_draw_control_frame(context, id, base_rect, TA_COLOR_BASE, options);
  /* draw text  */
  snprintf(buffer, sizeof(buffer), format, *value);
  {
    ta_AccessibilityNode *node = ta_accessibility_register(context, id,
      TA_ACCESSIBILITY_ROLE_TEXT_FIELD, base_rect, NULL, buffer);
    if (node) {
      node->is_focused = context->focus == id;
      node->is_disabled = (options & TA_OPT_NOINTERACT) != 0;
      node->has_numeric_value = 1;
      node->numeric_value = *value;
      node->numeric_minimum = 0.0;
      node->numeric_maximum = 0.0;
    }
  }
  ta_draw_control_text(context, buffer, base_rect, TA_COLOR_TEXT, options);

  return result;
}


static int header(ta_Context *context, const char *label, int is_tree_node, int options) {
  ta_Rect rect;
  int active, expanded;
  ta_Id id = ta_get_id(context, label, strlen(label));
  int pool_index = ta_pool_get(context, context->treenode_pool,
    TA_TREENODEPOOL_SIZE, id);
  int width = -1;
  ta_layout_row(context, 1, &width, 0);

  active = (pool_index >= 0);
  expanded = (options & TA_OPT_EXPANDED) ? !active : active;
  rect = ta_layout_next(context);
  ta_update_control(context, id, rect, TA_OPT_FOCUSABLE);

  /* Toggle on a completed click or Space/Enter, matching other buttons. */
  if (ta_accessibility_consume_press(context, id) ||
      ta_control_released(context, id, rect) ||
      (context->focus == id &&
        ((context->key_released & TA_KEY_SPACE) ||
         (context->key_pressed & TA_KEY_RETURN)))) {
    active = !active;
  }

  /* update pool ref */
  if (pool_index >= 0) {
    if (active) {
      ta_pool_update(context, context->treenode_pool, pool_index);
    } else {
      memset(&context->treenode_pool[pool_index], 0, sizeof(ta_PoolItem));
    }
  } else if (active) {
    ta_pool_init(context, context->treenode_pool, TA_TREENODEPOOL_SIZE, id);
  }

  /* draw */
  {
    ta_AccessibilityNode *node = ta_accessibility_register(context, id,
      TA_ACCESSIBILITY_ROLE_DISCLOSURE, rect, label, NULL);
    if (node) {
      node->is_focused = context->focus == id;
      node->is_expanded = expanded;
    }
  }
  if (is_tree_node) {
    if (context->hover == id) { context->draw_frame(context, rect, TA_COLOR_BUTTONHOVER); }
  } else {
    ta_draw_control_frame(context, id, rect, TA_COLOR_BUTTON, 0);
  }
  ta_draw_icon(
    context, expanded ? TA_ICON_EXPANDED : TA_ICON_COLLAPSED,
    ta_rect(rect.x, rect.y, rect.h, rect.h), context->style->colors[TA_COLOR_TEXT]);
  rect.x += rect.h - context->style->padding;
  rect.w -= rect.h - context->style->padding;
  ta_draw_control_text(context, label, rect, TA_COLOR_TEXT, 0);

  return expanded ? TA_RES_ACTIVE : 0;
}


int ta_header_ex(ta_Context *context, const char *label, int options) {
  return header(context, label, 0, options);
}


int ta_begin_treenode_ex(ta_Context *context, const char *label, int options) {
  int result = header(context, label, 1, options);
  if (result & TA_RES_ACTIVE) {
    get_layout(context)->indent += context->style->indent;
    push(context->id_stack, context->last_id);
  }
  return result;
}


void ta_end_treenode(ta_Context *context) {
  get_layout(context)->indent -= context->style->indent;
  ta_pop_id(context);
}


/* Legacy container scrollbar. `track` is the bar strip in device pixels and
** `vertical` selects the axis. The context keeps the grab offset so a drag
** continues when the pointer leaves the strip. */
static void core_scrollbar(ta_Context *context, ta_Container *container,
  ta_Rect body, ta_Vec2 content_size, int vertical, ta_Rect track)
{
  int *scroll_int = vertical ? &container->scroll.y : &container->scroll.x;
  float scroll_value = (float) *scroll_int;
  float view = vertical ? (float) body.h : (float) body.w;
  float content = vertical ? content_size.y : content_size.x;
  float max_scroll = content - view;
  float track_length = vertical ? (float) track.h : (float) track.w;
  float thumb_length;
  float travel;
  float thumb_start;
  float pointer_along;
  ta_Rect thumb;
  int bar_size = context->style->scrollbar_size;
  ta_Id id;
  if (max_scroll <= 0.0f || view <= 0.0f || track_length <= 0.0f) {
    *scroll_int = 0;
    return;
  }
  id = ta_get_id(context, vertical ? "!scrollbary" : "!scrollbarx", 11);
  if (scroll_value < 0.0f) { scroll_value = 0.0f; }
  if (scroll_value > max_scroll) { scroll_value = max_scroll; }
  thumb_length = ta_max((float) context->style->thumb_size,
    track_length * view / content);
  if (thumb_length > track_length) { thumb_length = track_length; }
  travel = track_length - thumb_length;
  thumb_start = travel > 0.0f ? (scroll_value / max_scroll) * travel : 0.0f;

  ta_update_control(context, id, track, 0);
  pointer_along = vertical ? context->mouse_pos.y : context->mouse_pos.x;
  if (context->focus == id && (context->mouse_down & TA_MOUSE_LEFT)) {
    if (context->mouse_pressed & TA_MOUSE_LEFT) {
      float local = pointer_along -
        (float) (vertical ? track.y : track.x);
      if (local >= thumb_start && local < thumb_start + thumb_length) {
        context->scrollbar_drag_id = id;
        context->scrollbar_drag_offset = local - thumb_start;
      } else {
        scroll_value += local < thumb_start ? -view : view;
        context->scrollbar_drag_id = 0;
        context->scrollbar_drag_offset = 0.0f;
      }
    } else if (context->scrollbar_drag_id == id) {
      float local = pointer_along -
        (float) (vertical ? track.y : track.x) -
        context->scrollbar_drag_offset;
      if (local < 0.0f) { local = 0.0f; }
      if (local > travel) { local = travel; }
      scroll_value = travel > 0.0f ? (local / travel) * max_scroll : 0.0f;
    }
  } else if (context->scrollbar_drag_id == id) {
    context->scrollbar_drag_id = 0;
    context->scrollbar_drag_offset = 0.0f;
  }
  if (scroll_value < 0.0f) { scroll_value = 0.0f; }
  if (scroll_value > max_scroll) { scroll_value = max_scroll; }
  *scroll_int = (int) (scroll_value + 0.5f);
  thumb_start = travel > 0.0f ? (scroll_value / max_scroll) * travel : 0.0f;

  context->draw_frame(context, track, TA_COLOR_SCROLLBASE);
  if (vertical) {
    thumb = ta_rect(track.x, track.y + (int) (thumb_start + 0.5f),
      bar_size > 0 ? bar_size : track.w, (int) (thumb_length + 0.5f));
  } else {
    thumb = ta_rect(track.x + (int) (thumb_start + 0.5f), track.y,
      (int) (thumb_length + 0.5f), bar_size > 0 ? bar_size : track.h);
  }
  context->draw_frame(context, thumb, TA_COLOR_SCROLLTHUMB);
}

static void scrollbars(ta_Context *context, ta_Container *container, ta_Rect *body) {
  int bar_size = context->style->scrollbar_size;
  ta_Vec2 content_size = container->content_size;
  ta_Rect full = *body;
  ta_Rect vertical_track;
  ta_Rect horizontal_track;
  ta_Rect inner;
  int has_vertical;
  int has_horizontal;
  content_size.x += context->style->padding * 2;
  content_size.y += context->style->padding * 2;
  if (content_size.y > body->h) {
    body->w -= bar_size;
    if (body->w < 0) { body->w = 0; }
  }
  if (content_size.x > body->w) {
    body->h -= bar_size;
    if (body->h < 0) { body->h = 0; }
  }
  inner = *body;
  has_vertical = content_size.y > inner.h && inner.h > 0 && bar_size > 0 &&
    inner.w > 0;
  has_horizontal = content_size.x > inner.w && inner.w > 0 && bar_size > 0 &&
    inner.h > 0;
  vertical_track = ta_rect(inner.x + inner.w, inner.y, bar_size, inner.h);
  horizontal_track = ta_rect(inner.x, inner.y + inner.h, inner.w, bar_size);
  ta_push_clip_rect(context, full);
  if (has_vertical) {
    core_scrollbar(context, container, inner, content_size, 1, vertical_track);
  } else {
    container->scroll.y = 0;
  }
  if (has_horizontal) {
    core_scrollbar(context, container, inner, content_size, 0,
      horizontal_track);
  } else {
    container->scroll.x = 0;
  }
  ta_pop_clip_rect(context);
  /* Wheel over the panel or either bar scrolls this container. The last
  ** (innermost) container under the pointer wins. */
  if (!context->popup_modal && ta_mouse_over(context, full)) {
    context->scroll_target = container;
  }
}


static void push_container_body(
  ta_Context *context, ta_Container *container, ta_Rect body, int options
) {
  if (~options & TA_OPT_NOSCROLL) {
    scrollbars(context, container, &body);
  }
  push_layout(context, expand_rect(body, -context->style->padding),
    container->scroll);
  container->body = body;
}


static void begin_root_container(ta_Context *context, ta_Container *container) {
  /* A composition scope must live inside one root command list. Opening a
  ** window or popup inside it would reorder the children during flattening. */
  if (context->composition_stack.idx > 0) { context->failed = 1; }
  push(context->container_stack, container);
  /* push container to roots list and make it the current command list */
  push(context->root_list, container);
  push(context->root_stack, context->root);
  context->root = container;
  container->head = container->tail = -1;
  container->is_root = 1;
  /* set as hover root if the mouse is overlapping this container and it has a
  ** higher zindex than the current hover root */
  if (!container->no_input &&
      rect_overlaps_vec2(container->rect, context->mouse_pos) &&
      (!context->next_hover_root ||
       container->zindex > context->next_hover_root->zindex)
  ) {
    context->next_hover_root = container;
  }
  /* clipping is reset here in case a root-container is made within
  ** another root-containers's begin/end block; this prevents the inner
  ** root-container being clipped to the outer */
  push(context->clip_stack, unclipped_rect);
}


static void end_root_container(ta_Context *context) {
  /* restore the enclosing root's command list */
  context->root = context->root_stack.items[context->root_stack.idx - 1];
  pop(context->root_stack);
  /* pop base clip rect and container */
  ta_pop_clip_rect(context);
  pop_container(context);
}


int ta_begin_window_ex(ta_Context *context, const char *title, ta_Rect rect,
  int options)
{
  ta_Rect body;
  ta_Id id = ta_get_id(context, title, strlen(title));
  ta_Container *container = get_container(context, id, options);
  if (!container || !container->open) { return 0; }
  container->no_input = (options & TA_OPT_NOINPUT) != 0;
  push(context->id_stack, id);

  if (container->rect.w == 0) { container->rect = rect; }
  begin_root_container(context, container);
  rect = body = container->rect;

  /* draw frame */
  if (~options & TA_OPT_NOFRAME) {
    context->draw_frame(context, rect, TA_COLOR_WINDOWBG);
  }

  /* do title bar */
  if (~options & TA_OPT_NOTITLE) {
    ta_Rect title_rect = rect;
    title_rect.h = context->style->title_height;
    context->draw_frame(context, title_rect, TA_COLOR_TITLEBG);

    /* do title text */
    if (~options & TA_OPT_NOTITLE) {
      ta_Id id = ta_get_id(context, "!title", 6);
      ta_update_control(context, id, title_rect, options);
      ta_draw_control_text(context, title, title_rect, TA_COLOR_TITLETEXT,
        options);
      if (id == context->focus && context->mouse_down == TA_MOUSE_LEFT) {
        container->rect.x += context->mouse_delta.x;
        container->rect.y += context->mouse_delta.y;
      }
      body.y += title_rect.h;
      body.h -= title_rect.h;
    }

    /* do `close` button */
    if (~options & TA_OPT_NOCLOSE) {
      ta_Id id = ta_get_id(context, "!close", 6);
      ta_Rect close_rect = ta_rect(title_rect.x + title_rect.w - title_rect.h,
        title_rect.y, title_rect.h, title_rect.h);
      title_rect.w -= close_rect.w;
      ta_draw_icon(context, TA_ICON_CLOSE, close_rect,
        context->style->colors[TA_COLOR_TITLETEXT]);
      ta_update_control(context, id, close_rect, options);
      if (context->mouse_pressed == TA_MOUSE_LEFT && id == context->focus) {
        container->open = 0;
      }
    }
  }

  push_container_body(context, container, body, options);

  /* do `resize` handle */
  if (~options & TA_OPT_NORESIZE) {
    int resize_size = context->style->title_height;
    ta_Id id = ta_get_id(context, "!resize", 7);
    ta_Rect resize_rect = ta_rect(rect.x + rect.w - resize_size,
      rect.y + rect.h - resize_size, resize_size, resize_size);
    ta_update_control(context, id, resize_rect, options);
    if (id == context->focus && context->mouse_down == TA_MOUSE_LEFT) {
      container->rect.w = ta_max(96,
        container->rect.w + context->mouse_delta.x);
      container->rect.h = ta_max(64,
        container->rect.h + context->mouse_delta.y);
    }
  }

  /* resize to content size */
  if (options & TA_OPT_AUTOSIZE) {
    ta_Rect layout_body = get_layout(context)->body;
    container->rect.w = container->content_size.x +
      (container->rect.w - layout_body.w);
    container->rect.h = container->content_size.y +
      (container->rect.h - layout_body.h);
  }

  /* close if this is a popup window and elsewhere was clicked */
  if (options & TA_OPT_POPUP && context->mouse_pressed && context->hover_root != container) {
    container->open = 0;
  }

  ta_push_clip_rect(context, container->body);
  return TA_RES_ACTIVE;
}


void ta_end_window(ta_Context *context) {
  ta_pop_clip_rect(context);
  end_root_container(context);
}


void ta_open_popup(ta_Context *context, const char *name) {
  ta_open_popup_at(context, name,
    ta_rect(context->mouse_pos.x, context->mouse_pos.y, 1, 1));
}


void ta_set_screen_bounds(ta_Context *context, ta_Rect bounds) {
  if (!context) { return; }
  context->screen_bounds = bounds;
}


ta_Rect ta_get_screen_bounds(const ta_Context *context) {
  return context ? context->screen_bounds : ta_rect(0, 0, 0, 0);
}


ta_Rect ta_clamp_popup_rect(const ta_Context *context, ta_Rect popup,
  ta_Rect anchor)
{
  ta_Rect bounds;
  int gap_above_anchor, room_below, room_above;
  if (!context) { return popup; }
  bounds = context->screen_bounds;
  if (bounds.w <= 0 || bounds.h <= 0) { return popup; }

  /* Horizontal: match the viewport width at most, then shift inside it. */
  if (popup.w > bounds.w) { popup.w = bounds.w; }
  if (popup.x + popup.w > bounds.x + bounds.w) {
    popup.x = bounds.x + bounds.w - popup.w;
  }
  if (popup.x < bounds.x) { popup.x = bounds.x; }

  /* Vertical: mirror the caller's gap above the anchor when the popup would
  ** overflow the bottom and the space above offers more room. */
  gap_above_anchor = popup.y - (anchor.y + anchor.h);
  room_below = bounds.y + bounds.h - (anchor.y + anchor.h) - gap_above_anchor;
  room_above = anchor.y - bounds.y;
  if (popup.h > room_below && room_above > room_below) {
    popup.y = anchor.y - gap_above_anchor - popup.h;
  }

  /* Pin into the viewport. A popup taller than the viewport starts at its
  ** top edge and is truncated to its height. */
  if (popup.h > bounds.h) { popup.h = bounds.h; }
  if (popup.y + popup.h > bounds.y + bounds.h) {
    popup.y = bounds.y + bounds.h - popup.h;
  }
  if (popup.y < bounds.y) { popup.y = bounds.y; }
  return popup;
}


void ta_open_popup_at(ta_Context *context, const char *name, ta_Rect rect) {
  ta_Container *container = ta_get_container(context, name);
  if (!container) { return; }
  /* set as hover root so popup isn't closed in begin_window_ex()  */
  context->hover_root = context->next_hover_root = container;
  container->rect = rect;
  container->open = 1;
  ta_bring_to_front(context, container);
}


int ta_begin_popup_at(ta_Context *context, const char *name, ta_Rect rect) {
  return ta_begin_popup_at_ex(context, name, rect, 0);
}


int ta_begin_popup_at_ex(ta_Context *context, const char *name, ta_Rect rect,
  int extra_options)
{
  ta_Id id = ta_get_id(context, name, strlen(name));
  ta_Container *container = find_container(context, id);
  if (container && container->open) { container->rect = rect; }
  return ta_begin_window_ex(context, name, rect,
    TA_OPT_POPUP | TA_OPT_NOTITLE | TA_OPT_NORESIZE | TA_OPT_NOSCROLL |
    TA_OPT_CLOSED | extra_options);
}


int ta_begin_overlay_at(ta_Context *context, const char *name, ta_Rect rect) {
  const int options = TA_OPT_NOINPUT | TA_OPT_NOFRAME | TA_OPT_NOTITLE |
    TA_OPT_NORESIZE | TA_OPT_NOSCROLL;
  ta_Id id;
  ta_Container *container;
  if (!context || !name) { return 0; }
  id = ta_get_id(context, name, strlen(name));
  container = get_container(context, id, options);
  if (!container) { return 0; }
  container->rect = rect;
  container->open = 1;
  ta_bring_to_front(context, container);
  return ta_begin_window_ex(context, name, rect, options);
}


int ta_begin_layer_at(ta_Context *context, const char *name, ta_Rect rect) {
  const int options = TA_OPT_NOFRAME | TA_OPT_NOTITLE | TA_OPT_NORESIZE |
    TA_OPT_NOSCROLL;
  ta_Id id;
  ta_Container *container;
  if (!context || !name) { return 0; }
  id = ta_get_id(context, name, strlen(name));
  container = get_container(context, id, options);
  if (!container) { return 0; }
  container->rect = rect;
  container->open = 1;
  ta_bring_to_front(context, container);
  return ta_begin_window_ex(context, name, rect, options);
}


int ta_begin_popup(ta_Context *context, const char *name) {
  int options = TA_OPT_POPUP | TA_OPT_AUTOSIZE | TA_OPT_NORESIZE |
            TA_OPT_NOSCROLL | TA_OPT_NOTITLE | TA_OPT_CLOSED;
  return ta_begin_window_ex(context, name, ta_rect(0, 0, 0, 0), options);
}


void ta_end_popup(ta_Context *context) {
  ta_end_window(context);
}


void ta_begin_panel_ex(ta_Context *context, const char *name, int options) {
  ta_Container *container;
  ta_push_id(context, name, strlen(name));
  container = get_container(context, context->last_id, options);
  container->rect = ta_layout_next(context);
  if (~options & TA_OPT_NOFRAME) {
    context->draw_frame(context, container->rect, TA_COLOR_PANELBG);
  }
  push(context->container_stack, container);
  push_container_body(context, container, container->rect, options);
  ta_push_clip_rect(context, container->body);
}


void ta_end_panel(ta_Context *context) {
  ta_pop_clip_rect(context);
  pop_container(context);
}
