#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "taushi.h"
#include "taushi_memory.h"
#include "taushi_theme.h"
#include "taushi_ui.h"

static int font_marker;

static int text_width(ta_Font font, const char *text, int length) {
  (void) font;
  if (length < 0) { length = (int) strlen(text); }
  return length * 6;
}

static int text_height(ta_Font font) {
  (void) font;
  return 12;
}

static void check_deadline(const ta_Context *context, double expected) {
  double deadline = ta_next_frame_deadline(context);
  if (expected == TA_NO_FRAME_DEADLINE) {
    assert(deadline == TA_NO_FRAME_DEADLINE);
  } else {
    assert(fabs(deadline - expected) < 1.0e-9);
  }
  assert(ta_needs_frame(context) == (expected != TA_NO_FRAME_DEADLINE));
  assert(ta_needs_frame_at(context, context->time) ==
    ta_needs_frame(context));
}

static void begin_frame(ta_Context *context) {
  ta_begin(context);
}

static void end_frame(ta_Context *context) {
  ta_end(context);
}

static void clear_timed_state(ta_Context *context) {
  context->tab_motion_count = 0;
  context->slider_motion_count = 0;
  context->toggle_motion_count = 0;
  context->scrollbar_state_count = 0;
  context->splitter_state_count = 0;
  context->ui_tooltip_id = 0;
  context->ui_tooltip_frame = 0;
  context->ui_tooltip_start = 0.0;
  context->ui_tooltip_delay = 0.0;
  context->requested_frame_deadline = TA_NO_FRAME_DEADLINE;
  context->repaint_requested = 0;
  ta_set_reduced_motion(context, 0);
}

static const ta_AccessibilityNode *find_label_node(
  const ta_Context *context, const char *label)
{
  int index;
  for (index = 0; index < ta_accessibility_node_count(context); index++) {
    const ta_AccessibilityNode *node =
      ta_accessibility_node_at(context, index);
    if (node && strcmp(node->label, label) == 0) { return node; }
  }
  return NULL;
}

static void test_empty_context(ta_Context *context) {
  ta_set_time(context, 1.0);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  assert(!ta_needs_frame_at(context, 1.0));
  assert(!ta_needs_frame_at(context, 100.0));
  assert(ta_next_frame_deadline(NULL) == TA_NO_FRAME_DEADLINE);
  assert(!ta_needs_frame_at(NULL, 0.0));
  assert(!ta_needs_frame(NULL));
  ta_request_repaint(NULL);
  ta_request_frame_at(NULL, 2.0);
}

static void test_motion_deadlines(ta_Context *context) {
  ta_TabMotionState *tab = &context->tab_motions[0];
  ta_SliderMotionState *slider = &context->slider_motions[0];
  ta_ToggleMotionState *toggle = &context->toggle_motions[0];

  memset(tab, 0, sizeof(*tab));
  tab->key = tab;
  tab->start_time = 1.0;
  tab->duration = 0.5;
  context->tab_motion_count = 1;
  ta_set_time(context, 1.0);
  check_deadline(context, 1.0);
  assert(ta_needs_frame_at(context, 1.0));
  assert(!ta_needs_frame_at(context, 0.99));
  assert(ta_needs_frame_at(context, 1.2));
  assert(!ta_needs_frame_at(context, 1.5));
  ta_set_time(context, 1.25);
  check_deadline(context, 1.25);
  ta_set_reduced_motion(context, 1);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  ta_set_reduced_motion(context, 0);
  ta_set_time(context, 1.5);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  context->tab_motion_count = 0;

  memset(slider, 0, sizeof(*slider));
  slider->key = slider;
  slider->start_time = 2.0;
  slider->duration = 0.12;
  context->slider_motion_count = 1;
  ta_set_time(context, 2.05);
  check_deadline(context, 2.05);
  ta_set_time(context, 2.2);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  context->slider_motion_count = 0;

  memset(toggle, 0, sizeof(*toggle));
  toggle->key = toggle;
  toggle->start_time = 3.0;
  toggle->duration = 0.18;
  context->toggle_motion_count = 1;
  ta_set_time(context, 3.05);
  check_deadline(context, 3.05);
  ta_set_reduced_motion(context, 1);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  ta_set_reduced_motion(context, 0);
  ta_set_time(context, 3.3);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  context->toggle_motion_count = 0;
}

static void test_tooltip_deadline(ta_Context *context) {
  context->ui_tooltip_id = 42;
  context->ui_tooltip_start = 2.0;
  context->ui_tooltip_delay = 0.4;
  ta_set_time(context, 2.0);
  check_deadline(context, 2.4);
  assert(ta_needs_frame_at(context, 2.2));
  assert(!ta_needs_frame_at(context, 2.4));
  assert(!ta_needs_frame_at(context, 2.5));
  ta_set_time(context, 2.4);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  ta_set_time(context, 2.5);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  context->ui_tooltip_id = 0;
}

static void test_scrollbar_deadlines(ta_Context *context) {
  ta_UiScrollbarState *state = &context->scrollbar_states[0];
  double fade_start;
  double fade_end;

  memset(state, 0, sizeof(*state));
  state->key = state;
  state->overlay = 1;
  state->last_use_time = 5.0;
  context->scrollbar_state_count = 1;
  fade_start = 5.0 + TA_SCROLLBAR_HOLD_SECONDS;
  fade_end = fade_start + TA_SCROLLBAR_FADE_SECONDS;
  ta_set_time(context, 5.0);
  check_deadline(context, fade_start);
  assert(ta_needs_frame_at(context, 5.5));
  assert(ta_needs_frame_at(context, fade_start));
  assert(!ta_needs_frame_at(context, fade_end));
  ta_set_time(context, 5.5);
  check_deadline(context, fade_start);
  ta_set_time(context, fade_start);
  check_deadline(context, fade_start);
  ta_set_time(context, 5.8);
  check_deadline(context, 5.8);
  ta_set_time(context, fade_end);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  ta_set_time(context, 6.1);
  check_deadline(context, TA_NO_FRAME_DEADLINE);

  state->hovering = 1;
  ta_set_time(context, 5.5);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  state->hovering = 0;

  state->overlay = 0;
  state->width_from = 6.0f;
  state->width_to = 10.0f;
  state->width_start = 10.0;
  ta_set_time(context, 10.05);
  check_deadline(context, 10.05);
  ta_set_time(context, 10.0 + TA_SCROLLBAR_WIDEN_SECONDS);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  state->width_from = state->width_to;
  ta_set_time(context, 10.05);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  context->scrollbar_state_count = 0;
}

static void test_splitter_deadlines(ta_Context *context) {
  ta_UiSplitterState *state = &context->splitter_states[0];

  memset(state, 0, sizeof(*state));
  state->key = state;
  state->anim_start = 3.0;
  state->anim_until = 3.1;
  context->splitter_state_count = 1;
  ta_set_time(context, 3.05);
  check_deadline(context, 3.05);
  assert(ta_needs_frame_at(context, 3.05));
  assert(!ta_needs_frame_at(context, 3.1));
  ta_set_reduced_motion(context, 1);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  ta_set_reduced_motion(context, 0);
  ta_set_time(context, 3.1);
  check_deadline(context, TA_NO_FRAME_DEADLINE);

  memset(state, 0, sizeof(*state));
  state->key = state;
  state->width_from = 1.0f;
  state->width_to = 3.0f;
  state->width_start = 3.5;
  state->width_duration = 0.1f;
  ta_set_time(context, 3.55);
  check_deadline(context, 3.55);
  ta_set_time(context, 3.7);
  check_deadline(context, TA_NO_FRAME_DEADLINE);

  memset(state, 0, sizeof(*state));
  state->key = state;
  state->reset_active = 1;
  state->reset_start = 4.0;
  state->reset_duration = 0.18;
  ta_set_time(context, 4.05);
  check_deadline(context, 4.05);
  ta_set_time(context, 4.18);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  ta_set_time(context, 4.3);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  context->splitter_state_count = 0;
}

static void test_frame_requests(ta_Context *context) {
  ta_set_time(context, 1.0);
  ta_request_repaint(context);
  check_deadline(context, 1.0);
  assert(ta_needs_frame_at(context, 100.0));
  begin_frame(context);
  end_frame(context);
  check_deadline(context, TA_NO_FRAME_DEADLINE);

  ta_request_frame_at(context, 7.5);
  check_deadline(context, 7.5);
  assert(ta_needs_frame_at(context, 1.0));
  assert(ta_needs_frame_at(context, 7.4));
  ta_request_frame_at(context, 6.0);
  check_deadline(context, 6.0);
  ta_request_frame_at(context, 8.0);
  check_deadline(context, 6.0);
  ta_request_frame_at(context, TA_NO_FRAME_DEADLINE);
  check_deadline(context, 6.0);
  begin_frame(context);
  end_frame(context);
  check_deadline(context, TA_NO_FRAME_DEADLINE);

  ta_request_frame_at(context, 0.5);
  check_deadline(context, 1.0);
  begin_frame(context);
  end_frame(context);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
}

static void test_tab_component_deadline(ta_Context *context, const ta_Ui *ui) {
  static int active;
  const char *const labels[3] = { "Video", "Text", "Audio" };
  ta_Rect rect = ta_rect(0, 0, 300, 28);

  active = 0;
  ta_set_time(context, 1.0);
  begin_frame(context);
  ta_ui_tabs(context, ui, rect, labels, 3, &active);
  end_frame(context);
  check_deadline(context, TA_NO_FRAME_DEADLINE);

  active = 1;
  begin_frame(context);
  ta_ui_tabs(context, ui, rect, labels, 3, &active);
  end_frame(context);
  check_deadline(context, 1.0);
  ta_set_time(context, 1.09);
  begin_frame(context);
  ta_ui_tabs(context, ui, rect, labels, 3, &active);
  end_frame(context);
  check_deadline(context, 1.09);
  ta_set_time(context, 1.2);
  begin_frame(context);
  ta_ui_tabs(context, ui, rect, labels, 3, &active);
  end_frame(context);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
}

static void test_slider_component_deadline(ta_Context *context,
  const ta_Ui *ui)
{
  static float value;
  ta_Rect rect = ta_rect(0, 60, 200, 28);

  value = 25.0f;
  ta_set_time(context, 2.0);
  begin_frame(context);
  ta_ui_slider(context, ui, rect, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end_frame(context);
  check_deadline(context, TA_NO_FRAME_DEADLINE);

  value = 75.0f;
  begin_frame(context);
  ta_ui_slider(context, ui, rect, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end_frame(context);
  check_deadline(context, 2.0);
  ta_set_time(context, 2.06);
  begin_frame(context);
  ta_ui_slider(context, ui, rect, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end_frame(context);
  check_deadline(context, 2.06);
  ta_set_time(context, 2.2);
  begin_frame(context);
  ta_ui_slider(context, ui, rect, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end_frame(context);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
}

static void test_scrollbar_component_deadline(ta_Context *context,
  const ta_Ui *ui)
{
  static float scroll;
  ta_Rect track = ta_rect(0, 120, 12, 100);
  ta_UiScrollbarConfig config;
  double fade_start;
  double fade_end;

  memset(&config, 0, sizeof(config));
  config.scroll = &scroll;
  config.content_size = 1000.0f;
  config.view_size = 100.0f;
  config.orientation = TA_UI_SCROLL_VERTICAL;
  config.flags = TA_UI_SCROLLBAR_OVERLAY;
  config.thumb_size = 6;
  config.hover_size = 10;
  config.min_thumb = 24;
  config.id = 77;
  scroll = 100.0f;
  ta_set_time(context, 5.0);
  begin_frame(context);
  ta_ui_scrollbar(context, ui, track, &config);
  end_frame(context);
  fade_start = 5.0 + TA_SCROLLBAR_HOLD_SECONDS;
  fade_end = fade_start + TA_SCROLLBAR_FADE_SECONDS;
  check_deadline(context, fade_start);

  scroll = 200.0f;
  begin_frame(context);
  ta_ui_scrollbar(context, ui, track, &config);
  end_frame(context);
  check_deadline(context, fade_start);
  ta_set_time(context, fade_start);
  begin_frame(context);
  ta_ui_scrollbar(context, ui, track, &config);
  end_frame(context);
  check_deadline(context, fade_start);
  ta_set_time(context, 5.8);
  begin_frame(context);
  ta_ui_scrollbar(context, ui, track, &config);
  end_frame(context);
  check_deadline(context, 5.8);
  ta_set_time(context, fade_end + 0.05);
  begin_frame(context);
  ta_ui_scrollbar(context, ui, track, &config);
  end_frame(context);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
}

static void test_splitter_component_deadline(ta_Context *context,
  const ta_Ui *ui)
{
  static float size;
  ta_Rect rect = ta_rect(100, 100, 8, 80);
  ta_UiSplitterConfig config;

  memset(&config, 0, sizeof(config));
  config.size = &size;
  config.total_size = 400.0f;
  config.minimum_first = 50.0f;
  config.minimum_second = 50.0f;
  config.default_size = 120.0f;
  config.step = 8.0f;
  config.orientation = TA_UI_SPLIT_VERTICAL;
  config.id = 78;
  size = 100.0f;
  ta_set_time(context, 7.0);
  ta_input_mousemove(context, 500, 500);
  begin_frame(context);
  ta_ui_splitter(context, ui, rect, &config);
  end_frame(context);
  check_deadline(context, TA_NO_FRAME_DEADLINE);

  ta_input_mousemove(context, 104, 140);
  begin_frame(context);
  ta_ui_splitter(context, ui, rect, &config);
  end_frame(context);
  check_deadline(context, 7.0);
  ta_set_time(context, 7.05);
  begin_frame(context);
  ta_ui_splitter(context, ui, rect, &config);
  end_frame(context);
  check_deadline(context, 7.05);
  ta_set_time(context, 7.2);
  begin_frame(context);
  ta_ui_splitter(context, ui, rect, &config);
  end_frame(context);
  check_deadline(context, TA_NO_FRAME_DEADLINE);

  ta_input_mousemove(context, 500, 500);
  begin_frame(context);
  ta_ui_splitter(context, ui, rect, &config);
  end_frame(context);
  check_deadline(context, 7.2);
  ta_set_time(context, 7.4);
  begin_frame(context);
  ta_ui_splitter(context, ui, rect, &config);
  end_frame(context);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
}

static void test_toast_deadlines(ta_Context *context, const ta_Ui *ui) {
  ta_UiToasts toasts;
  ta_UiToastResult result;
  ta_Rect bounds = ta_rect(0, 300, 400, 200);
  const ta_AccessibilityNode *node;
  double expiry;

  ta_ui_toasts_init(&toasts);
  ta_input_mousemove(context, 500, 500);
  ta_set_time(context, 10.0);
  assert(ta_ui_toast_push(&toasts, context, 2101, "Queued", NULL, 1.0,
    TA_ACCESSIBILITY_LIVE_POLITE));
  begin_frame(context);
  ta_ui_toasts_draw(context, ui, &toasts, bounds, &result);
  end_frame(context);
  check_deadline(context, 10.0);

  ta_set_time(context, 10.2);
  begin_frame(context);
  ta_ui_toasts_draw(context, ui, &toasts, bounds, &result);
  end_frame(context);
  expiry = toasts.entries[0].start_time + toasts.entries[0].duration;
  check_deadline(context, expiry);
  assert(ta_ui_toasts_needs_frame(&toasts));

  node = find_label_node(context, "Queued");
  assert(node);
  {
    ta_Rect pill = node->bounds;
    int center_x = pill.x + pill.w / 2;
    int center_y = pill.y + pill.h / 2;
    ta_input_mousemove(context, center_x, center_y);
    ta_set_time(context, 10.5);
    begin_frame(context);
    ta_ui_toasts_draw(context, ui, &toasts, bounds, &result);
    end_frame(context);
    check_deadline(context, TA_NO_FRAME_DEADLINE);
    ta_input_mousemove(context, 500, 500);
  }

  expiry = toasts.entries[0].start_time + toasts.entries[0].duration;
  ta_set_time(context, expiry);
  begin_frame(context);
  ta_ui_toasts_draw(context, ui, &toasts, bounds, &result);
  end_frame(context);
  check_deadline(context, context->time);
  ta_set_time(context, context->time + 0.001);
  begin_frame(context);
  ta_ui_toasts_draw(context, ui, &toasts, bounds, &result);
  end_frame(context);
  assert(toasts.count == 1 && toasts.entries[0].ending);
  check_deadline(context, context->time);

  ta_set_time(context, context->time + 0.2);
  begin_frame(context);
  ta_ui_toasts_draw(context, ui, &toasts, bounds, &result);
  end_frame(context);
  assert(toasts.count == 0);
  check_deadline(context, TA_NO_FRAME_DEADLINE);
  assert(!ta_ui_toasts_needs_frame(&toasts));
}

int main(void) {
  static _Alignas(16) unsigned char memory[2 * 1024 * 1024];
  ta_MemoryArena arena;
  ta_Context *context;
  ta_UiTheme theme;
  ta_Ui ui;
  ta_UiFonts fonts;

  memset(&theme, 0, sizeof(theme));
  memset(&fonts, 0, sizeof(fonts));
  fonts.body = &font_marker;
  fonts.small = &font_marker;
  fonts.label = &font_marker;
  fonts.title = &font_marker;
  fonts.mono = &font_marker;

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  context = ta_context_create(&arena, NULL);
  assert(context);
  context->text_width = text_width;
  context->text_height = text_height;
  ta_ui_theme_default(&theme);
  ta_ui_init(&ui, &theme, fonts, NULL, NULL);

  test_empty_context(context);

  test_motion_deadlines(context);
  clear_timed_state(context);
  test_tooltip_deadline(context);
  clear_timed_state(context);
  test_scrollbar_deadlines(context);
  clear_timed_state(context);
  test_splitter_deadlines(context);
  clear_timed_state(context);
  test_frame_requests(context);

  test_tab_component_deadline(context, &ui);
  clear_timed_state(context);
  test_slider_component_deadline(context, &ui);
  clear_timed_state(context);
  test_scrollbar_component_deadline(context, &ui);
  clear_timed_state(context);
  test_splitter_component_deadline(context, &ui);
  clear_timed_state(context);
  test_toast_deadlines(context, &ui);

  printf("frame scheduling ok: deadlines, requests and component timers\n");
  return 0;
}
