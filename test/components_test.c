#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "taushi.h"
#include "taushi_memory.h"
#include "taushi_theme.h"
#include "taushi_ui.h"

static int font_marker;
static int icon_count;
static int last_icon;
static ta_Rect last_icon_rect;
static char clipboard_text[256];
static int clipboard_length;

static void set_clipboard(void *user, const char *text, int length)
{
  (void) user;
  if (length < 0) { length = 0; }
  if (length > (int) sizeof(clipboard_text) - 1) {
    length = (int) sizeof(clipboard_text) - 1;
  }
  memcpy(clipboard_text, text, (size_t) length);
  clipboard_text[length] = '\0';
  clipboard_length = length;
}

static int get_clipboard(void *user, char *output, int capacity)
{
  int length = clipboard_length;
  (void) user;
  if (capacity <= 0) { return 0; }
  if (length > capacity - 1) { length = capacity - 1; }
  memcpy(output, clipboard_text, (size_t) length);
  output[length] = '\0';
  return length;
}

static int text_width(ta_Font font, const char *text, int len) {
  (void) font;
  if (len < 0) { len = (int) strlen(text); }
  return len * 6;
}

static int text_height(ta_Font font) {
  (void) font;
  return 12;
}

static void draw_icon(void *user, ta_Context *ctx, int icon, ta_Rect rect,
  ta_Color color)
{
  (void) user;
  (void) ctx;
  (void) color;
  icon_count++;
  last_icon = icon;
  last_icon_rect = rect;
}

static void begin(ta_Context *ctx) {
  ta_begin(ctx);
}

static void end(ta_Context *ctx) {
  ta_end(ctx);
}

static int frame_number(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  float *value, const ta_UiNumberInputConfig *config, char *buffer,
  int capacity, ta_Id id)
{
  int res;
  begin(ctx);
  res = ta_ui_number_input_ex(ctx, ui, rect, value, config, buffer, capacity,
    id);
  end(ctx);
  return res;
}

static int click_button(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  ta_Id id)
{
  ta_UiButtonDesc desc;
  int res;
  memset(&desc, 0, sizeof(desc));
  desc.label = "Apply";
  desc.variant = TA_UI_BUTTON_DEFAULT;
  desc.size = TA_UI_CONTROL_SM;
  desc.id = id;
  ta_input_mousemove(ctx, rect.x + 8, rect.y + rect.h / 2);
  begin(ctx);
  res = ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  assert(res == 0);
  assert(ctx->hover == id);
  ta_input_mousedown(ctx, rect.x + 8, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  begin(ctx);
  res = ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  assert(res == 0);
  ta_input_mouseup(ctx, rect.x + 8, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  begin(ctx);
  res = ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  return res;
}

static void test_theme_tokens(ta_Context *ctx, ta_Ui *ui, ta_UiTheme *theme) {
  ta_UiButtonDesc desc;
  ta_Rect rect = ta_rect(0, 0, 100, 28);
  memset(&desc, 0, sizeof(desc));
  desc.label = "Apply";
  desc.id = 9001;

  *theme = (ta_UiTheme) { 0 };
  ta_ui_theme_default(theme);
  ta_ui_theme_apply(ctx, theme);
  assert(ctx->draw_frame != NULL);
  assert(ctx->style->colors[TA_COLOR_WINDOWBG].r == theme->background.r);
  assert(ctx->style->colors[TA_COLOR_TEXT].g == theme->text.g);
  assert(ctx->draw_frame_user == (void*) theme);

  ta_ui_theme_areator_dark(theme);
  ta_ui_theme_apply(ctx, theme);
  assert(theme->brand.r == 0 && theme->brand.g == 163 &&
    theme->brand.b == 85);
  assert(theme->radius_md == 8);
  assert(theme->border_width == 1);
  assert(theme->shadow_size > 0);

  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  assert(ctx->command_count == 4);
  assert(ctx->commands[0].p0 == 10.0f); /* 2 shadow rings at radius 10 */
  assert(ctx->commands[2].p0 == 8.0f);  /* fill; default has no border */
  assert(ctx->commands[3].p0 == 0.0f);  /* label fallback text */

  /* Zero tokens remove shadow, rounding and border. Only fill and label
  ** remain, which is the customization contract. */
  theme->shadow_size = 0;
  theme->radius_md = 0;
  theme->border_width = 0;
  theme->focus_width = 0;
  begin(ctx);
  ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  assert(ctx->command_count == 2);
  assert(ctx->commands[0].p0 == 0.0f);
  assert(ctx->commands[1].p0 == 0.0f);
}

static void test_button_state(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 0, 100, 28);
  ta_UiButtonDesc desc;
  int res;
  memset(&desc, 0, sizeof(desc));
  desc.label = "Export";
  desc.id = 42;
  desc.variant = TA_UI_BUTTON_DEFAULT;

  res = click_button(ctx, ui, rect, 42);
  assert(res & TA_RES_ACTIVE);

  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);

  desc.id = 43;
  desc.flags = TA_UI_DISABLED;
  ta_input_mousemove(ctx, 8, 14);
  begin(ctx);
  res = ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  assert(res == 0);
  assert(ctx->focus != 43);

  /* Dragging off a pressed button cancels it, even if the pointer returns
  ** before release. Hovering requests the hand cursor. */
  desc.id = 44;
  desc.flags = 0;
  ta_input_mousemove(ctx, 8, 14);
  begin(ctx);
  res = ta_ui_button(ctx, ui, rect, &desc);
  assert(ta_get_cursor(ctx) == TA_CURSOR_HAND);
  end(ctx);
  ta_input_mousedown(ctx, 8, 14, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  ta_input_mousemove(ctx, 300, 200);
  begin(ctx);
  ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  ta_input_mousemove(ctx, 8, 14);
  ta_input_mouseup(ctx, 8, 14, TA_MOUSE_LEFT);
  begin(ctx);
  res = ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  assert((res & TA_RES_ACTIVE) == 0);
  ta_input_mousemove(ctx, 500, 500);
}

static void test_tabs(ta_Context *ctx, const ta_Ui *ui) {
  const char *labels[3] = { "Video", "Text", "Audio" };
  ta_Rect rect = ta_rect(0, 40, 300, 28);
  int active = 0;

  ta_input_mousemove(ctx, 70, 54);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 3, &active);
  end(ctx);
  assert(active == 0);

  ta_input_mousedown(ctx, 70, 54, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 3, &active);
  end(ctx);
  ta_input_mouseup(ctx, 70, 54, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 3, &active);
  end(ctx);
  assert(active == 1);

  /* Arrow keys move the active tab and keep focus on the tab strip. */
  ta_input_keydown(ctx, TA_KEY_LEFT);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 3, &active);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_LEFT);
  assert(active == 0);
  ta_input_keydown(ctx, TA_KEY_RIGHT);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 3, &active);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RIGHT);
  assert(active == 1);
  ta_input_keydown(ctx, TA_KEY_END);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 3, &active);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_END);
  assert(active == 2);
  ta_input_keydown(ctx, TA_KEY_HOME);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 3, &active);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_HOME);
  assert(active == 0);
}

/* A bar longer than the fixed flex storage takes the incremental path. Both
** paths must place and hit-test the same tabs. */
static void test_tabs_past_storage(ta_Context *ctx, const ta_Ui *ui) {
  const char *labels[20];
  char names[20][8];
  ta_Rect rect = ta_rect(0, 400, 800, 28);
  const ta_UiTheme *theme = ui->theme;
  int active = 0;
  int x = rect.x;
  int i;

  for (i = 0; i < 20; i++) {
    snprintf(names[i], sizeof(names[i]), "T%d", i);
    labels[i] = names[i];
  }
  for (i = 0; i < 19; i++) {
    x += ctx->text_width(0, labels[i], -1) + theme->pad_x * 2 +
      theme->gap / 2;
  }
  x += (ctx->text_width(0, labels[19], -1) + theme->pad_x * 2) / 2;
  assert(x < rect.x + rect.w);

  ta_input_mousemove(ctx, x, rect.y + rect.h / 2);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 20, &active);
  end(ctx);
  ta_input_mousedown(ctx, x, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 20, &active);
  end(ctx);
  ta_input_mouseup(ctx, x, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 20, &active);
  end(ctx);
  assert(active == 19);

  /* Home/End still work across the long strip. */
  ta_input_keydown(ctx, TA_KEY_HOME);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 20, &active);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_HOME);
  assert(active == 0);
  ta_input_keydown(ctx, TA_KEY_END);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 20, &active);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_END);
  assert(active == 19);
}

static ta_TabMotionState *find_tab_motion(ta_Context *ctx,
  const void *key)
{
  int i;
  for (i = 0; i < ctx->tab_motion_count; i++) {
    if (ctx->tab_motions[i].key == key) { return &ctx->tab_motions[i]; }
  }
  return NULL;
}

static void test_tab_motion(ta_Context *ctx, const ta_Ui *ui) {
  static int active;
  const char *const labels[3] = { "Video", "Text", "Audio" };
  ta_Rect rect = ta_rect(0, 40, 300, 28);
  ta_TabMotionState *state;
  ta_Rect video_rect = ta_rect(0, 44, 46, 20);
  ta_Rect text_rect = ta_rect(50, 44, 40, 20);
  ta_Rect audio_rect = ta_rect(94, 44, 46, 20);

  active = 0;
  ta_set_time(ctx, 1.0);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 3, &active);
  end(ctx);
  state = find_tab_motion(ctx, &active);
  assert(state);
  assert(state->to_index == 0);
  assert(state->current_rect.x == video_rect.x);
  assert(state->current_rect.w == video_rect.w);

  active = 1;
  ta_set_time(ctx, 1.0);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 3, &active);
  end(ctx);
  assert(state->to_index == 1);
  assert(state->current_rect.x == video_rect.x);

  ta_set_time(ctx, 1.07);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 3, &active);
  end(ctx);
  assert(state->current_rect.x > video_rect.x);
  assert(state->current_rect.x < text_rect.x);

  ta_set_time(ctx, 1.2);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 3, &active);
  end(ctx);
  assert(state->current_rect.x == text_rect.x);
  assert(state->current_rect.w == text_rect.w);

  /* Without a host clock the pill snaps instead of freezing mid-slide. */
  active = 2;
  ta_set_time(ctx, 0.0);
  begin(ctx);
  ta_ui_tabs(ctx, ui, rect, labels, 3, &active);
  end(ctx);
  assert(state->to_index == 2);
  assert(state->current_rect.x == audio_rect.x);
  assert(state->current_rect.w == audio_rect.w);
}

static ta_SliderMotionState *find_slider_motion(ta_Context *ctx,
  const void *key)
{
  int i;
  for (i = 0; i < ctx->slider_motion_count; i++) {
    if (ctx->slider_motions[i].key == key) {
      return &ctx->slider_motions[i];
    }
  }
  return NULL;
}

static void test_slider_motion(ta_Context *ctx, const ta_Ui *ui) {
  static float value;
  ta_Rect rect = ta_rect(0, 160, 200, 28);
  ta_SliderMotionState *state;

  value = 25.0f;
  ta_set_time(ctx, 1.0);
  begin(ctx);
  ta_ui_slider(ctx, ui, rect, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end(ctx);
  state = find_slider_motion(ctx, &value);
  assert(state);
  assert(fabsf(state->current_pct - 0.25f) < 0.001f);

  value = 75.0f;
  ta_set_time(ctx, 1.0);
  begin(ctx);
  ta_ui_slider(ctx, ui, rect, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end(ctx);
  assert(state->to_pct == 0.75f);
  assert(state->current_pct == 0.25f);

  ta_set_time(ctx, 1.06);
  begin(ctx);
  ta_ui_slider(ctx, ui, rect, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end(ctx);
  assert(state->current_pct > 0.25f);
  assert(state->current_pct < 0.75f);

  ta_set_time(ctx, 1.2);
  begin(ctx);
  ta_ui_slider(ctx, ui, rect, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end(ctx);
  assert(fabsf(state->current_pct - 0.75f) < 0.001f);

  /* No host clock: snap to the target instead of freezing. */
  value = 10.0f;
  ta_set_time(ctx, 0.0);
  begin(ctx);
  ta_ui_slider(ctx, ui, rect, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end(ctx);
  assert(fabsf(state->current_pct - 0.10f) < 0.001f);
}

static void test_section_and_checkbox(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect section = ta_rect(0, 80, 200, 28);
  ta_Rect check_rect = ta_rect(0, 120, 200, 28);
  int open = 1;
  int checked = 1;
  int changed;
  ta_Id check_id;

  icon_count = 0;
  last_icon = 0;
  ta_input_mousemove(ctx, 100, 94);
  begin(ctx);
  changed = ta_ui_section_header(ctx, ui, section, "Transform", &open, 0);
  end(ctx);
  assert(changed == 0);
  assert(open == 1);
  assert(icon_count > 0);
  assert(last_icon == TA_UI_ICON_CHEVRON_DOWN);

  ta_input_mousedown(ctx, 100, 94, TA_MOUSE_LEFT);
  begin(ctx);
  changed = ta_ui_section_header(ctx, ui, section, "Transform", &open, 0);
  end(ctx);
  ta_input_mouseup(ctx, 100, 94, TA_MOUSE_LEFT);
  begin(ctx);
  changed = ta_ui_section_header(ctx, ui, section, "Transform", &open, 0);
  end(ctx);
  assert(changed == 1);
  assert(open == 0);

  ta_input_mousemove(ctx, 100, 94);
  begin(ctx);
  ta_ui_section_header(ctx, ui, section, "Transform", &open, 0);
  end(ctx);
  assert(last_icon == TA_UI_ICON_CHEVRON_RIGHT);

  ta_input_keydown(ctx, TA_KEY_SPACE);
  ta_input_keyup(ctx, TA_KEY_SPACE);
  begin(ctx);
  changed = ta_ui_section_header(ctx, ui, section, "Transform", &open, 0);
  end(ctx);
  assert(changed == 1);
  assert(open == 1);

  ta_input_mousemove(ctx, 100, 134);
  begin(ctx);
  changed = ta_ui_checkbox(ctx, ui, check_rect, "Visible", &checked);
  end(ctx);
  assert(changed == 0);
  assert(checked == 1);
  check_id = ctx->hover;
  assert(check_id != 0);

  ta_input_mousedown(ctx, 100, 134, TA_MOUSE_LEFT);
  begin(ctx);
  changed = ta_ui_checkbox(ctx, ui, check_rect, "Visible", &checked);
  end(ctx);
  ta_input_mouseup(ctx, 100, 134, TA_MOUSE_LEFT);
  begin(ctx);
  changed = ta_ui_checkbox(ctx, ui, check_rect, "Visible", &checked);
  end(ctx);
  assert(changed & TA_RES_CHANGE);
  assert(checked == 0);

  /* The id must follow the caller's variable, not its current value, so
  ** hover and focus survive a toggle. */
  ta_input_mousemove(ctx, 100, 134);
  begin(ctx);
  ta_ui_checkbox(ctx, ui, check_rect, "Visible", &checked);
  end(ctx);
  assert(ctx->hover == check_id);

  ta_input_keydown(ctx, TA_KEY_SPACE);
  ta_input_keyup(ctx, TA_KEY_SPACE);
  begin(ctx);
  changed = ta_ui_checkbox(ctx, ui, check_rect, "Visible", &checked);
  end(ctx);
  assert(changed & TA_RES_CHANGE);
  assert(checked == 1);
}

static void test_slider_and_input(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect slider = ta_rect(0, 160, 200, 28);
  ta_Rect input = ta_rect(0, 200, 200, 28);
  char buffer[32] = "";
  float value = 0.0f;
  int res;

  ta_input_mousemove(ctx, 150, 174);
  begin(ctx);
  ta_ui_slider(ctx, ui, slider, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end(ctx);

  ta_input_mousedown(ctx, 150, 174, TA_MOUSE_LEFT);
  begin(ctx);
  res = ta_ui_slider(ctx, ui, slider, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end(ctx);
  ta_input_mouseup(ctx, 150, 174, TA_MOUSE_LEFT);
  assert(res & TA_RES_CHANGE);
  assert(fabsf(value - 75.0f) < 0.01f);

  ta_input_mousemove(ctx, 40, 214);
  begin(ctx);
  ta_ui_text_input(ctx, ui, input, buffer, sizeof(buffer), 77, "Name",
    TA_UI_PLAIN);
  end(ctx);
  ta_input_mousedown(ctx, 40, 214, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_text_input(ctx, ui, input, buffer, sizeof(buffer), 77, "Name",
    TA_UI_PLAIN);
  end(ctx);
  ta_input_mouseup(ctx, 40, 214, TA_MOUSE_LEFT);
  assert(ctx->focus == 77);

  ta_input_text(ctx, "hi");
  begin(ctx);
  ta_ui_text_input(ctx, ui, input, buffer, sizeof(buffer), 77, "Name",
    TA_UI_PLAIN);
  end(ctx);
  assert(strcmp(buffer, "hi") == 0);

  ta_input_keydown(ctx, TA_KEY_BACKSPACE);
  begin(ctx);
  ta_ui_text_input(ctx, ui, input, buffer, sizeof(buffer), 77, "Name",
    TA_UI_PLAIN);
  end(ctx);
  assert(strcmp(buffer, "h") == 0);
}

static void test_button_keyboard(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 0, 100, 28);
  ta_UiButtonDesc desc;
  int res;
  memset(&desc, 0, sizeof(desc));
  desc.label = "Keyboard";
  desc.id = 201;
  desc.variant = TA_UI_BUTTON_DEFAULT;

  ta_input_mousemove(ctx, 500, 500);
  ta_set_focus(ctx, 201);
  begin(ctx);
  res = ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  assert(res == 0);

  ta_input_keydown(ctx, TA_KEY_RETURN);
  begin(ctx);
  res = ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  assert(res & TA_RES_ACTIVE);
  ta_input_keyup(ctx, TA_KEY_RETURN);

  ta_input_keydown(ctx, TA_KEY_SPACE);
  ta_input_keyup(ctx, TA_KEY_SPACE);
  begin(ctx);
  res = ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  assert(res & TA_RES_ACTIVE);
}

static void test_focus_traversal(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect first_rect = ta_rect(0, 0, 100, 28);
  ta_Rect second_rect = ta_rect(0, 40, 100, 28);
  ta_UiButtonDesc first;
  ta_UiButtonDesc second;
  memset(&first, 0, sizeof(first));
  memset(&second, 0, sizeof(second));
  first.label = "First";
  first.id = 210;
  second.label = "Second";
  second.id = 211;

  ta_input_mousemove(ctx, 500, 500);
  ta_set_focus(ctx, 0);
  ta_input_keydown(ctx, TA_KEY_TAB);
  begin(ctx);
  ta_ui_button(ctx, ui, first_rect, &first);
  ta_ui_button(ctx, ui, second_rect, &second);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_TAB);
  assert(ctx->focus == 210);

  ta_input_keydown(ctx, TA_KEY_TAB);
  begin(ctx);
  ta_ui_button(ctx, ui, first_rect, &first);
  ta_ui_button(ctx, ui, second_rect, &second);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_TAB);
  assert(ctx->focus == 211);

  ctx->key_down |= TA_KEY_SHIFT;
  ta_input_keydown(ctx, TA_KEY_TAB);
  begin(ctx);
  ta_ui_button(ctx, ui, first_rect, &first);
  ta_ui_button(ctx, ui, second_rect, &second);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_TAB);
  ctx->key_down &= ~TA_KEY_SHIFT;
  assert(ctx->focus == 210);
}

static void test_slider_keyboard(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 160, 200, 28);
  float value = 50.0f;
  int res;

  ta_input_mousemove(ctx, 100, 174);
  begin(ctx);
  ta_ui_slider(ctx, ui, rect, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end(ctx);
  ta_input_mousedown(ctx, 100, 174, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_slider(ctx, ui, rect, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end(ctx);
  ta_input_mouseup(ctx, 100, 174, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_slider(ctx, ui, rect, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end(ctx);
  value = 50.0f;
  assert(ctx->focus != 0);

  ta_input_keydown(ctx, TA_KEY_RIGHT);
  begin(ctx);
  res = ta_ui_slider(ctx, ui, rect, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RIGHT);
  assert(res & TA_RES_CHANGE);
  assert(value > 50.0f);

  ta_input_keydown(ctx, TA_KEY_END);
  begin(ctx);
  ta_ui_slider(ctx, ui, rect, "Scale", &value, 0.0f, 100.0f, "%", 0);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_END);
  assert(value == 100.0f);
}

static void test_text_input_selection(ta_Context *ctx, const ta_Ui *ui,
  const ta_UiTheme *theme)
{
  ta_Rect rect = ta_rect(0, 200, 200, 28);
  char buffer[32] = "hello";
  int i;
  int found_selection = 0;

  ta_input_mousemove(ctx, 40, 214);
  begin(ctx);
  ta_ui_text_input(ctx, ui, rect, buffer, sizeof(buffer), 88, "Name", 0);
  end(ctx);
  ta_input_mousedown(ctx, 40, 214, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_text_input(ctx, ui, rect, buffer, sizeof(buffer), 88, "Name", 0);
  end(ctx);
  ta_input_mouseup(ctx, 40, 214, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_text_input(ctx, ui, rect, buffer, sizeof(buffer), 88, "Name", 0);
  end(ctx);
  assert(ctx->focus == 88);

  ta_input_keydown(ctx, TA_KEY_SELECT_ALL);
  begin(ctx);
  ta_ui_text_input(ctx, ui, rect, buffer, sizeof(buffer), 88, "Name", 0);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_SELECT_ALL);
  assert(ctx->textbox.anchor == 0);
  assert(ctx->textbox.cursor == 5);

  for (i = 0; i < ctx->display_count; i++) {
    ta_Color color = ctx->display[i].color;
    if (color.r == theme->selection.r && color.g == theme->selection.g &&
        color.b == theme->selection.b && color.a == theme->selection.a) {
      found_selection = 1;
      break;
    }
  }
  assert(found_selection);
}

static void test_text_area(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 260, 200, 100);
  char buffer[64] = "";
  ta_TextEditorState state;
  memset(&state, 0, sizeof(state));

  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  ta_ui_text_area(ctx, ui, rect, buffer, sizeof(buffer), &state, 99, "Notes",
    0);
  end(ctx);
  assert(buffer[0] == '\0');

  ta_input_mousemove(ctx, 20, 270);
  begin(ctx);
  ta_ui_text_area(ctx, ui, rect, buffer, sizeof(buffer), &state, 99, "Notes",
    0);
  end(ctx);
  ta_input_mousedown(ctx, 20, 270, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_text_area(ctx, ui, rect, buffer, sizeof(buffer), &state, 99, "Notes",
    0);
  end(ctx);
  ta_input_mouseup(ctx, 20, 270, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_text_area(ctx, ui, rect, buffer, sizeof(buffer), &state, 99, "Notes",
    0);
  end(ctx);
  assert(ctx->focus == 99);

  ta_input_text(ctx, "one");
  begin(ctx);
  ta_ui_text_area(ctx, ui, rect, buffer, sizeof(buffer), &state, 99, "Notes",
    0);
  end(ctx);
  assert(strcmp(buffer, "one") == 0);
  ta_input_keydown(ctx, TA_KEY_RETURN);
  begin(ctx);
  ta_ui_text_area(ctx, ui, rect, buffer, sizeof(buffer), &state, 99, "Notes",
    0);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(strcmp(buffer, "one\n") == 0);
  ta_input_text(ctx, "two");
  begin(ctx);
  ta_ui_text_area(ctx, ui, rect, buffer, sizeof(buffer), &state, 99, "Notes",
    0);
  end(ctx);
  assert(strcmp(buffer, "one\ntwo") == 0);
  assert(state.line_count == 2);
  assert(state.cursor == 7);
}

static void test_toggle_group(ta_Context *ctx, const ta_Ui *ui) {
  const char *labels[3] = { "Left", "Center", "Right" };
  ta_Rect rect = ta_rect(0, 160, 200, 28);
  int selected = 0;
  int changed;
  ta_input_mousemove(ctx, 150, 174);
  begin(ctx);
  changed = ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected,
    502);
  end(ctx);
  assert(changed == 0);
  ta_input_mousedown(ctx, 150, 174, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 502);
  end(ctx);
  ta_input_mouseup(ctx, 150, 174, TA_MOUSE_LEFT);
  begin(ctx);
  changed = ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected,
    502);
  end(ctx);
  assert(changed == 1);
  assert(selected == 2);

  /* Keyboard arrows move between segments while a segment owns focus. */
  selected = 2;
  ta_input_mousemove(ctx, 60, 174);
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 502);
  end(ctx);
  ta_input_mousedown(ctx, 60, 174, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 502);
  end(ctx);
  ta_input_mouseup(ctx, 60, 174, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 502);
  end(ctx);
  assert(selected == 0);
  ta_input_keydown(ctx, TA_KEY_RIGHT);
  begin(ctx);
  changed = ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3,
    &selected, 502);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RIGHT);
  assert(changed == 1);
  assert(selected == 1);

  /* Roving Tab stop: only the selected segment joins the focus order. */
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 502);
  {
    int index;
    int tab_stops = 0;
    for (index = 0; index < 3; index++) {
      ta_Id segment_id = 502u ^ ((ta_Id) (index + 1) * 0x9e3779b9u);
      int slot;
      for (slot = 0; slot < ctx->focus_order_count; slot++) {
        if (ctx->focus_order[slot] == segment_id) {
          tab_stops++;
          assert(index == selected);
        }
      }
    }
    assert(tab_stops == 1);
  }
  end(ctx);
}

/* Equal slots must tile the cluster exactly. A width that does not divide by
** the count used to leave a gap between segments and stop short of the right
** edge, so the last pixel of the cluster hit nothing. */
static void test_toggle_group_fills_cluster(ta_Context *ctx, const ta_Ui *ui) {
  const char *labels[3] = { "Left", "Center", "Right" };
  ta_Rect rect = ta_rect(0, 160, 200, 28);
  const ta_UiTheme *theme = ui->theme;
  int label_width = ctx->text_width(ui->fonts.label, "Align", -1) +
    theme->pad_x * 2;
  int cluster_width = rect.w - theme->pad_x - label_width;
  int cluster_x;
  int right;
  int selected = 0;

  if (cluster_width < 3 * theme->control_sm) {
    cluster_width = 3 * theme->control_sm;
  }
  cluster_x = rect.x + rect.w - theme->pad_x - cluster_width;
  right = cluster_x + cluster_width;
  assert(cluster_width % 3 != 0);

  ta_input_mousemove(ctx, right - 1, rect.y + rect.h / 2);
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 505);
  end(ctx);
  ta_input_mousedown(ctx, right - 1, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 505);
  end(ctx);
  ta_input_mouseup(ctx, right - 1, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 505);
  end(ctx);
  assert(selected == 2);

  /* The right edge itself is outside every segment, as before. */
  selected = 0;
  ta_input_mousemove(ctx, right, rect.y + rect.h / 2);
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 505);
  end(ctx);
  ta_input_mousedown(ctx, right, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 505);
  end(ctx);
  ta_input_mouseup(ctx, right, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 505);
  end(ctx);
  assert(selected == 0);
}

static void test_slider_ex(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 80, 200, 28);
  ta_UiSliderConfig config;
  float value = 0.0f;
  int res;
  memset(&config, 0, sizeof(config));
  config.minimum = 0.0f;
  config.maximum = 100.0f;
  config.step = 10.0f;
  config.suffix = "%";
  config.precision = 0;
  config.flags = TA_UI_SLIDER_HASHMARKS;

  ta_input_mousemove(ctx, 110, 94);
  begin(ctx);
  res = ta_ui_slider_ex(ctx, ui, rect, "Scale", &value, &config, 501);
  end(ctx);
  assert(res == 0);
  assert(ctx->hover == 501);

  ta_input_mousedown(ctx, 110, 94, TA_MOUSE_LEFT);
  begin(ctx);
  res = ta_ui_slider_ex(ctx, ui, rect, "Scale", &value, &config, 501);
  end(ctx);
  assert(res & TA_RES_CHANGE);
  ta_input_mouseup(ctx, 110, 94, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_slider_ex(ctx, ui, rect, "Scale", &value, &config, 501);
  end(ctx);
  assert(value == 60.0f);
  assert(ctx->focus == 501);

  /* Shift+arrow takes a 0.1x fine step and must not be snapped back to the
  ** coarse step grid. */
  ta_input_keydown(ctx, TA_KEY_SHIFT);
  ta_input_keydown(ctx, TA_KEY_RIGHT);
  begin(ctx);
  res = ta_ui_slider_ex(ctx, ui, rect, "Scale", &value, &config, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RIGHT);
  ta_input_keyup(ctx, TA_KEY_SHIFT);
  assert(res & TA_RES_CHANGE);
  assert(fabsf(value - 61.0f) < 0.001f);
}

static void test_vertical_gradient(ta_Context *ctx, const ta_Ui *ui) {
  ta_Color stops[2] = {
    { 255, 0, 0, 255 }, { 0, 0, 255, 255 }
  };
  int before;
  (void) ui;
  begin(ctx);
  before = ctx->command_count;
  ta_ui_vertical_gradient(ctx, ta_rect(0, 0, 100, 100), 8.0f, stops, 2);
  end(ctx);
  assert(ctx->command_count > before);
  assert(ctx->command_count - before <= 45);
  assert(ctx->commands[before].color.r > ctx->commands[before].color.b);
  assert(ctx->commands[ctx->command_count - 1].color.b >
    ctx->commands[ctx->command_count - 1].color.r);
  begin(ctx);
  before = ctx->command_count;
  ta_ui_vertical_gradient(ctx, ta_rect(0, 0, 100, 100), 0.0f, stops, 0);
  end(ctx);
  assert(ctx->command_count == before);
}

static void test_scrubber(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 60, 200, 20);
  ta_UiScrubberConfig config;
  const ta_AccessibilityNode *node;
  float value = 50.0f;
  int result;
  int command_count;
  memset(&config, 0, sizeof(config));
  config.minimum = 0.0f;
  config.maximum = 100.0f;
  config.step = 10.0f;
  config.label = "Zoom level";
  config.track_height = 4;
  config.thumb_size = 10;
  ta_input_mousemove(ctx, 110, 70);
  begin(ctx);
  result = ta_ui_scrubber(ctx, ui, rect, &value, &config, 511);
  end(ctx);
  assert(result == 0);
  assert(ctx->hover == 511);
  ta_input_mousedown(ctx, 110, 70, TA_MOUSE_LEFT);
  begin(ctx);
  result = ta_ui_scrubber(ctx, ui, rect, &value, &config, 511);
  end(ctx);
  ta_input_mouseup(ctx, 110, 70, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_scrubber(ctx, ui, rect, &value, &config, 511);
  end(ctx);
  assert(result & TA_RES_CHANGE);
  assert(fabsf(value - 60.0f) < 0.001f);
  assert(ctx->focus == 511);
  node = ta_accessibility_find_node(ctx, 511);
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_SLIDER);
  assert(node->has_numeric_value && fabs(node->numeric_value - 60.0) < 0.001);
  assert(strcmp(node->label, "Zoom level") == 0);

  /* A visible window maps pointer input to a slice of the full range while
  ** Home/End still reach true minimum and maximum. */
  memset(&config, 0, sizeof(config));
  config.minimum = 0.0f;
  config.maximum = 1000.0f;
  config.step = 10.0f;
  config.label = "Playhead position";
  config.visible_minimum = 200.0f;
  config.visible_maximum = 400.0f;
  value = 300.0f;
  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 110, 70);
  begin(ctx);
  ta_ui_scrubber(ctx, ui, rect, &value, &config, 512);
  end(ctx);
  ta_input_mousedown(ctx, 110, 70, TA_MOUSE_LEFT);
  begin(ctx);
  result = ta_ui_scrubber(ctx, ui, rect, &value, &config, 512);
  end(ctx);
  ta_input_mouseup(ctx, 110, 70, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_scrubber(ctx, ui, rect, &value, &config, 512);
  end(ctx);
  assert(result & TA_RES_CHANGE);
  assert(fabsf(value - 310.0f) < 0.001f);
  ta_input_keydown(ctx, TA_KEY_HOME);
  begin(ctx);
  ta_ui_scrubber(ctx, ui, rect, &value, &config, 512);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_HOME);
  assert(value == 0.0f);
  ta_input_keydown(ctx, TA_KEY_RIGHT);
  begin(ctx);
  ta_ui_scrubber(ctx, ui, rect, &value, &config, 512);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RIGHT);
  assert(fabsf(value - 10.0f) < 0.001f);
  ta_input_keydown(ctx, TA_KEY_END);
  begin(ctx);
  ta_ui_scrubber(ctx, ui, rect, &value, &config, 512);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_END);
  assert(value == 1000.0f);

  /* Hidden-track mode keeps behavior and still registers accessibility. */
  config.flags = TA_UI_SCRUBBER_HIDE_TRACK;
  config.visible_minimum = 0.0f;
  config.visible_maximum = 0.0f;
  value = 500.0f;
  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  command_count = ctx->command_count;
  ta_ui_scrubber(ctx, ui, rect, &value, &config, 513);
  end(ctx);
  assert(ctx->command_count == command_count);
  node = ta_accessibility_find_node(ctx, 513);
  assert(node && strcmp(node->label, "Playhead position") == 0);
}

static ta_Rect color_popup_container_rect(ta_Context *ctx, ta_Id id) {
  ta_Rect result = ta_rect(0, 0, 0, 0);
  ta_push_id(ctx, &id, (int) sizeof(id));
  {
    ta_Container *popup = ta_get_container(ctx, "!color");
    if (popup) { result = popup->rect; }
  }
  ta_pop_id(ctx);
  return result;
}

static void test_split_helpers(void) {
  ta_Rect first, second;
  ta_Rect bounds = ta_rect(10, 20, 300, 200);

  ta_ui_split_row(bounds, 8, 100, &first, &second);
  assert(first.x == 10 && first.y == 20 && first.w == 100 && first.h == 200);
  assert(second.x == 118 && second.y == 20 && second.w == 192 &&
    second.h == 200);
  assert(second.x + second.w == bounds.x + bounds.w);

  ta_ui_split_column(bounds, 4, 30, &first, &second);
  assert(first.x == 10 && first.y == 20 && first.w == 300 && first.h == 30);
  assert(second.x == 10 && second.y == 54 && second.w == 300 &&
    second.h == 166);

  /* A fixed region larger than the parent is clamped; the remainder is zero,
  ** never negative. */
  ta_ui_split_row(bounds, 8, 1000, &first, &second);
  assert(first.w == 300);
  assert(second.x == 318 && second.w == 0);

  /* Negative gaps and sizes count as zero. */
  ta_ui_split_row(bounds, -20, -50, &first, &second);
  assert(first.w == 0);
  assert(second.x == 10 && second.w == 300);

  /* Either part may be ignored. */
  ta_ui_split_row(bounds, 8, 40, NULL, &second);
  assert(second.x == 58 && second.w == 252);
  ta_ui_split_row(bounds, 8, 40, &first, NULL);
  assert(first.w == 40);
}

static void test_dock(void) {
  ta_UiDockSizes sizes;
  ta_UiDock dock;
  ta_Rect bounds = ta_rect(0, 0, 400, 300);

  sizes.header = 40;
  sizes.footer = 24;
  sizes.sidebar = 120;
  sizes.gap = 0;
  ta_ui_dock(bounds, &sizes, &dock);
  assert(dock.header.x == 0 && dock.header.y == 0 && dock.header.w == 400 &&
    dock.header.h == 40);
  assert(dock.footer.x == 0 && dock.footer.y == 276 && dock.footer.w == 400 &&
    dock.footer.h == 24);
  assert(dock.sidebar.x == 0 && dock.sidebar.y == 40 &&
    dock.sidebar.w == 120 && dock.sidebar.h == 236);
  assert(dock.main.x == 120 && dock.main.y == 40 && dock.main.w == 280 &&
    dock.main.h == 236);
  assert(dock.main.y + dock.main.h == dock.footer.y);

  /* With a gap, the footer still keeps the bottom edge and every region is
  ** separated from its neighbour. */
  sizes.gap = 10;
  ta_ui_dock(bounds, &sizes, &dock);
  assert(dock.header.h == 40);
  assert(dock.main.y == 50 && dock.main.h == 216);
  assert(dock.footer.y == 276);
  assert(dock.sidebar.h == 216);
  assert(dock.main.x == 130 && dock.main.w == 270);
  assert(dock.main.x + dock.main.w == 400);
  assert(dock.main.y + dock.main.h == 266);
  assert(dock.footer.y == 276);

  /* Omitting a region gives it zero size and no gap. */
  sizes.header = 0;
  sizes.footer = 0;
  sizes.sidebar = 0;
  ta_ui_dock(bounds, &sizes, &dock);
  assert(dock.header.h == 0);
  assert(dock.footer.h == 0 && dock.footer.y == 300);
  assert(dock.sidebar.w == 0);
  assert(dock.main.x == 0 && dock.main.y == 0 && dock.main.w == 400 &&
    dock.main.h == 300);

  /* A region larger than the frame shrinks to it instead of going outside. */
  sizes.header = 900;
  sizes.footer = 900;
  sizes.sidebar = 900;
  ta_ui_dock(bounds, &sizes, &dock);
  assert(dock.header.h == 300);
  assert(dock.main.w == 0 && dock.main.h == 0);

  /* A NULL size description leaves the whole frame to the main region. */
  ta_ui_dock(bounds, NULL, &dock);
  assert(dock.main.w == 400 && dock.main.h == 300);
}

static void test_stack(void) {
  ta_UiStack stack;
  ta_Rect row;
  ta_Rect bounds = ta_rect(10, 20, 100, 200);

  ta_ui_stack_begin(&stack, bounds, 8);
  assert(ta_ui_stack_used(&stack) == 0);
  assert(ta_ui_stack_room(&stack) == 200);

  row = ta_ui_stack_row(&stack, 20);
  assert(row.x == 10 && row.y == 20 && row.w == 100 && row.h == 20);
  assert(ta_ui_stack_used(&stack) == 28);
  assert(ta_ui_stack_room(&stack) == 172);

  row = ta_ui_stack_row(&stack, 30);
  assert(row.x == 10 && row.y == 48 && row.w == 100 && row.h == 30);

  row = ta_ui_stack_rest(&stack);
  assert(row.x == 10 && row.y == 86 && row.w == 100 && row.h == 134);
  assert(ta_ui_stack_room(&stack) == 0);

  /* Rows past the bottom keep their height rather than shrinking. */
  ta_ui_stack_begin(&stack, bounds, 0);
  ta_ui_stack_row(&stack, 190);
  row = ta_ui_stack_row(&stack, 40);
  assert(row.h == 40 && row.y == 210);
  assert(ta_ui_stack_room(&stack) == 0);
  /* With the cursor already past the bottom, the rest starts where the cursor
  ** is and has no height. */
  row = ta_ui_stack_rest(&stack);
  assert(row.h == 0 && row.y == 250);

  /* Negative sizes count as zero, and a NULL stack is harmless. */
  ta_ui_stack_begin(&stack, bounds, -5);
  row = ta_ui_stack_row(&stack, -20);
  assert(row.h == 0 && row.y == 20);
  assert(ta_ui_stack_used(&stack) == 0);
  row = ta_ui_stack_row(NULL, 10);
  assert(row.w == 0 && row.h == 0);
  assert(ta_ui_stack_used(NULL) == 0);
  assert(ta_ui_stack_room(NULL) == 0);
}

static void test_form_row(void) {
  ta_Rect row = ta_rect(0, 100, 300, 28);
  ta_Rect label, control;

  ta_ui_form_row(row, 80, 12, &label, &control);
  assert(label.x == 0 && label.y == 100 && label.w == 80 && label.h == 28);
  assert(control.x == 92 && control.y == 100 && control.w == 208 &&
    control.h == 28);
  assert(control.x + control.w == row.x + row.w);

  /* A label wider than the row leaves the control with nothing, not with a
  ** negative width. */
  ta_ui_form_row(row, 500, 12, &label, &control);
  assert(label.w == 300);
  assert(control.w == 0);

  /* Either rect may be ignored, and negative sizes count as zero. */
  ta_ui_form_row(row, 100, 8, NULL, &control);
  assert(control.x == 108 && control.w == 192);
  ta_ui_form_row(row, -40, -8, &label, &control);
  assert(label.w == 0);
  assert(control.x == 0 && control.w == 300);
}

/* The helpers compose: dock a frame, stack rows in the sidebar, split a form
** row and drive a control placed by that math. */
static void test_layout_frame(ta_Context *ctx, const ta_Ui *ui) {
  ta_UiDockSizes sizes;
  ta_UiDock dock;
  ta_UiStack stack;
  ta_Rect bounds = ta_rect(0, 0, 800, 600);
  ta_Rect first, second, label, control;
  char buffer[32] = "frame";

  sizes.header = 32;
  sizes.footer = 24;
  sizes.sidebar = 180;
  sizes.gap = 8;
  ta_ui_dock(bounds, &sizes, &dock);

  /* Header spans the frame; the sidebar and main share the body between the
  ** header and footer and are separated by the gap. */
  assert(dock.header.x == 0 && dock.header.y == 0 && dock.header.w == 800);
  assert(dock.header.h == 32);
  assert(dock.main.x == 188 && dock.main.y == 40);
  assert(dock.main.w == 612 && dock.main.h == 528);
  assert(dock.sidebar.x == 0 && dock.sidebar.y == 40);
  assert(dock.sidebar.w == 180 && dock.sidebar.h == 528);
  assert(dock.footer.y == 576 && dock.footer.h == 24);

  /* Stacked rows in the sidebar do not overlap and honour the gap. */
  ta_ui_stack_begin(&stack, dock.sidebar, 6);
  first = ta_ui_stack_row(&stack, 28);
  second = ta_ui_stack_row(&stack, 28);
  assert(first.y == dock.sidebar.y && first.h == 28);
  assert(second.y == first.y + 34);
  assert(ta_ui_stack_used(&stack) == 68);

  /* A form row inside the main region leaves the control the rest. */
  ta_ui_stack_begin(&stack, dock.main, 6);
  first = ta_ui_stack_row(&stack, 28);
  ta_ui_form_row(first, 80, 12, &label, &control);
  assert(label.x == dock.main.x && label.w == 80);
  assert(control.x == dock.main.x + 92);
  assert(control.x + control.w == dock.main.x + dock.main.w);

  /* The control placed by that math still takes input. */
  {
    int x = control.x + control.w / 2;
    int y = control.y + control.h / 2;
    ta_input_mousemove(ctx, x, y);
    begin(ctx);
    ta_ui_text_input(ctx, ui, control, buffer, sizeof(buffer), 701, NULL, 0);
    end(ctx);
    ta_input_mousedown(ctx, x, y, TA_MOUSE_LEFT);
    begin(ctx);
    ta_ui_text_input(ctx, ui, control, buffer, sizeof(buffer), 701, NULL, 0);
    end(ctx);
    ta_input_mouseup(ctx, x, y, TA_MOUSE_LEFT);
    begin(ctx);
    ta_ui_text_input(ctx, ui, control, buffer, sizeof(buffer), 701, NULL, 0);
    end(ctx);
  }
  assert(ctx->focus == 701);

  /* A button in a stacked sidebar row responds where the stack put it. */
  {
    ta_UiButtonDesc desc;
    int x = second.x + second.w / 2;
    int y = second.y + second.h / 2;
    memset(&desc, 0, sizeof(desc));
    desc.label = "Row";
    desc.id = 702;
    ta_input_mousemove(ctx, x, y);
    begin(ctx);
    ta_ui_button(ctx, ui, second, &desc);
    end(ctx);
    assert(ctx->hover == 702);
    ta_input_mousedown(ctx, x, y, TA_MOUSE_LEFT);
    begin(ctx);
    ta_ui_button(ctx, ui, second, &desc);
    end(ctx);
    ta_input_mouseup(ctx, x, y, TA_MOUSE_LEFT);
    begin(ctx);
    ta_ui_button(ctx, ui, second, &desc);
    end(ctx);
  }
}

/* Cursor-driven controls: no rect appears in this test's call sites. The stack
** is begun once per frame, like real code, because each row advances it. */
static void test_stack_controls(ta_Context *ctx, const ta_Ui *ui) {
  const ta_UiTheme *theme = ui->theme;
  ta_UiStack stack;
  ta_UiButtonDesc desc;
  ta_Rect bounds = ta_rect(0, 0, 240, 200);
  ta_Rect button_row;
  char buffer[32] = "name";
  int control_x = 80 + theme->gap;
  int control_y = 36;
  int pressed;

  memset(&desc, 0, sizeof(desc));
  desc.label = "Apply";
  desc.id = 801;

  ta_input_mousemove(ctx, 20, 14);
  ta_ui_stack_begin(&stack, bounds, 8);
  begin(ctx);
  pressed = ta_ui_stack_button(ctx, ui, &stack, 28, &desc, &button_row);
  end(ctx);
  assert(pressed == 0);
  assert(button_row.y == 0 && button_row.h == 28 && button_row.w == 240);
  assert(ctx->hover == 801);

  ta_input_mousedown(ctx, 20, 14, TA_MOUSE_LEFT);
  ta_ui_stack_begin(&stack, bounds, 8);
  begin(ctx);
  ta_ui_stack_button(ctx, ui, &stack, 28, &desc, NULL);
  end(ctx);
  ta_input_mouseup(ctx, 20, 14, TA_MOUSE_LEFT);
  ta_ui_stack_begin(&stack, bounds, 8);
  begin(ctx);
  pressed = ta_ui_stack_button(ctx, ui, &stack, 28, &desc, NULL);
  end(ctx);
  assert(pressed == 1);

  /* The input takes the row after the button, split at the label width. */
  ta_input_mousemove(ctx, control_x + 10, control_y + 14);
  ta_ui_stack_begin(&stack, bounds, 8);
  begin(ctx);
  ta_ui_stack_button(ctx, ui, &stack, 28, &desc, NULL);
  ta_ui_stack_form_input(ctx, ui, &stack, 28, 80, "Name", buffer,
    sizeof(buffer), 802, NULL, 0);
  end(ctx);
  assert(ta_ui_stack_used(&stack) == 72);

  ta_input_mousedown(ctx, control_x + 10, control_y + 14, TA_MOUSE_LEFT);
  ta_ui_stack_begin(&stack, bounds, 8);
  begin(ctx);
  ta_ui_stack_button(ctx, ui, &stack, 28, &desc, NULL);
  ta_ui_stack_form_input(ctx, ui, &stack, 28, 80, "Name", buffer,
    sizeof(buffer), 802, NULL, 0);
  end(ctx);
  ta_input_mouseup(ctx, control_x + 10, control_y + 14, TA_MOUSE_LEFT);
  ta_ui_stack_begin(&stack, bounds, 8);
  begin(ctx);
  ta_ui_stack_button(ctx, ui, &stack, 28, &desc, NULL);
  ta_ui_stack_form_input(ctx, ui, &stack, 28, 80, "Name", buffer,
    sizeof(buffer), 802, NULL, 0);
  end(ctx);
  assert(ctx->focus == 802);
}

static void test_center(void) {
  ta_Rect box;

  box = ta_ui_center(ta_rect(0, 0, 800, 600), 400, 300);
  assert(box.x == 200 && box.y == 150 && box.w == 400 && box.h == 300);

  /* Odd remainders stay inside and leave the extra pixel on the far side. */
  box = ta_ui_center(ta_rect(0, 0, 101, 101), 50, 50);
  assert(box.x == 25 && box.y == 25 && box.w == 50 && box.h == 50);

  /* A box larger than the parent shrinks to it. */
  box = ta_ui_center(ta_rect(10, 20, 100, 50), 400, 300);
  assert(box.x == 10 && box.y == 20 && box.w == 100 && box.h == 50);

  /* Negative sizes count as zero and center at the middle. */
  box = ta_ui_center(ta_rect(0, 0, 100, 100), -10, -10);
  assert(box.w == 0 && box.h == 0 && box.x == 50 && box.y == 50);
}

static void test_color_input(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 200, 200, 28);
  char hex[10] = "#FFFFFF";
  int changed;
  ta_input_mousemove(ctx, 100, 214);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 503);
  end(ctx);
  ta_input_mousedown(ctx, 100, 214, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 503);
  end(ctx);
  ta_input_mouseup(ctx, 100, 214, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 503);
  end(ctx);
  assert(ctx->ui_popup_owner == 503);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 503);
  end(ctx);
  ta_input_mousemove(ctx, 40, 244);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 503);
  end(ctx);
  ta_input_mousedown(ctx, 40, 244, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 503);
  end(ctx);
  ta_input_mouseup(ctx, 40, 244, TA_MOUSE_LEFT);
  begin(ctx);
  changed = ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 503);
  end(ctx);
  assert(changed == 1);
  assert(strcmp(hex, "#000000") == 0);
  assert(ctx->ui_popup_owner == 0);

  /* The palette popup clamps to the viewport like the other popups. */
  {
    const ta_UiTheme *theme = ui->theme;
    ta_Rect low = ta_rect(100, 560, 200, 28);
    ta_Rect popup;
    int x, y;
    ta_set_screen_bounds(ctx, ta_rect(0, 0, 800, 600));
    ta_input_mousemove(ctx, 200, 574);
    begin(ctx);
    ta_ui_color_input(ctx, ui, low, "Color", hex, sizeof(hex), 503);
    end(ctx);
    ta_input_mousedown(ctx, 200, 574, TA_MOUSE_LEFT);
    begin(ctx);
    ta_ui_color_input(ctx, ui, low, "Color", hex, sizeof(hex), 503);
    end(ctx);
    ta_input_mouseup(ctx, 200, 574, TA_MOUSE_LEFT);
    begin(ctx);
    ta_ui_color_input(ctx, ui, low, "Color", hex, sizeof(hex), 503);
    end(ctx);
    assert(ctx->ui_popup_owner == 503);

    popup = color_popup_container_rect(ctx, 503);
    assert(popup.y + popup.h <= 600);
    assert(popup.y + popup.h <= low.y);
    assert(popup.x + popup.w <= 800);

    /* A swatch responds at its clamped position and closes the popup. */
    x = popup.x + theme->pad_x + theme->control_sm / 2;
    y = popup.y + theme->pad_y + theme->control_sm / 4;
    ta_input_mousemove(ctx, x, y);
    begin(ctx);
    ta_ui_color_input(ctx, ui, low, "Color", hex, sizeof(hex), 503);
    end(ctx);
    ta_input_mousedown(ctx, x, y, TA_MOUSE_LEFT);
    begin(ctx);
    ta_ui_color_input(ctx, ui, low, "Color", hex, sizeof(hex), 503);
    end(ctx);
    ta_input_mouseup(ctx, x, y, TA_MOUSE_LEFT);
    begin(ctx);
    changed = ta_ui_color_input(ctx, ui, low, "Color", hex, sizeof(hex), 503);
    end(ctx);
    assert(changed == 1);
    assert(ctx->ui_popup_owner == 0);
    ta_set_screen_bounds(ctx, ta_rect(0, 0, 0, 0));
  }
}

/* The palette is a wrapped flex row, so the second line must still land on the
** swatches it did when the grid was hand-positioned. */
static void test_color_palette_grid(ta_Context *ctx, const ta_Ui *ui) {
  const ta_UiTheme *theme = ui->theme;
  ta_Rect rect = ta_rect(0, 200, 200, 28);
  char hex[10] = "#FFFFFF";
  ta_Rect popup;
  int x, y;

  ta_input_mousemove(ctx, 100, 214);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 504);
  end(ctx);
  ta_input_mousedown(ctx, 100, 214, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 504);
  end(ctx);
  ta_input_mouseup(ctx, 100, 214, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 504);
  end(ctx);
  assert(ctx->ui_popup_owner == 504);

  popup = color_popup_container_rect(ctx, 504);
  /* Index 5 is the second row, second column: one swatch plus one gap across
  ** and one row height plus one line gap down. */
  x = popup.x + theme->pad_x + (theme->control_sm + theme->pad_y) +
    theme->control_sm / 2;
  y = popup.y + theme->pad_y + (theme->control_sm / 2 + theme->pad_y) +
    theme->control_sm / 4;
  ta_input_mousemove(ctx, x, y);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 504);
  end(ctx);
  ta_input_mousedown(ctx, x, y, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 504);
  end(ctx);
  ta_input_mouseup(ctx, x, y, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 504);
  end(ctx);
  assert(strcmp(hex, "#FF6467") == 0);
  assert(ctx->ui_popup_owner == 0);

  /* Row one, far left, is index 4. */
  ta_input_mousemove(ctx, 100, 214);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 504);
  end(ctx);
  ta_input_mousedown(ctx, 100, 214, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 504);
  end(ctx);
  ta_input_mouseup(ctx, 100, 214, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 504);
  end(ctx);
  assert(ctx->ui_popup_owner == 504);
  popup = color_popup_container_rect(ctx, 504);
  x = popup.x + theme->pad_x + theme->control_sm / 2;
  y = popup.y + theme->pad_y + (theme->control_sm / 2 + theme->pad_y) +
    theme->control_sm / 4;
  ta_input_mousemove(ctx, x, y);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 504);
  end(ctx);
  ta_input_mousedown(ctx, x, y, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 504);
  end(ctx);
  ta_input_mouseup(ctx, x, y, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 504);
  end(ctx);
  assert(strcmp(hex, "#F49500") == 0);
  assert(ctx->ui_popup_owner == 0);
}

static void test_number_and_radio(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect number_rect = ta_rect(0, 240, 200, 28);
  ta_Rect radio_rect = ta_rect(0, 280, 200, 28);
  char number_buffer[32] = "";
  float number = 5.0f;
  int selected = 0;
  int res;

  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  ta_ui_number_input(ctx, ui, number_rect, &number, 0.0f, 100.0f, 0.5f,
    2, number_buffer, sizeof(number_buffer), 301, 0);
  end(ctx);
  assert(strcmp(number_buffer, "5.00") == 0);

  ta_input_mousemove(ctx, 40, 254);
  begin(ctx);
  ta_ui_number_input(ctx, ui, number_rect, &number, 0.0f, 100.0f, 0.5f,
    2, number_buffer, sizeof(number_buffer), 301, 0);
  end(ctx);
  ta_input_mousedown(ctx, 40, 254, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_number_input(ctx, ui, number_rect, &number, 0.0f, 100.0f, 0.5f,
    2, number_buffer, sizeof(number_buffer), 301, 0);
  end(ctx);
  ta_input_mouseup(ctx, 40, 254, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_number_input(ctx, ui, number_rect, &number, 0.0f, 100.0f, 0.5f,
    2, number_buffer, sizeof(number_buffer), 301, 0);
  end(ctx);
  assert(ctx->focus == 301);

  /* A pointer press places the caret, so select the value before replacing. */
  ta_input_keydown(ctx, TA_KEY_SELECT_ALL);
  begin(ctx);
  ta_ui_number_input(ctx, ui, number_rect, &number, 0.0f, 100.0f, 0.5f,
    2, number_buffer, sizeof(number_buffer), 301, 0);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_SELECT_ALL);
  ta_input_text(ctx, "12.5");
  begin(ctx);
  ta_ui_number_input(ctx, ui, number_rect, &number, 0.0f, 100.0f, 0.5f,
    2, number_buffer, sizeof(number_buffer), 301, 0);
  end(ctx);
  assert(fabsf(number - 12.5f) < 0.001f);

  ta_input_keydown(ctx, TA_KEY_UP);
  begin(ctx);
  ta_ui_number_input(ctx, ui, number_rect, &number, 0.0f, 100.0f, 0.5f,
    2, number_buffer, sizeof(number_buffer), 301, 0);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_UP);
  assert(fabsf(number - 13.0f) < 0.001f);

  ta_input_keydown(ctx, TA_KEY_SELECT_ALL);
  begin(ctx);
  ta_ui_number_input(ctx, ui, number_rect, &number, 0.0f, 100.0f, 0.5f,
    2, number_buffer, sizeof(number_buffer), 301, 0);
  end(ctx);
  ta_input_text(ctx, "999");
  begin(ctx);
  ta_ui_number_input(ctx, ui, number_rect, &number, 0.0f, 100.0f, 0.5f,
    2, number_buffer, sizeof(number_buffer), 301, 0);
  end(ctx);
  assert(number == 100.0f);

  ta_input_keydown(ctx, TA_KEY_RETURN);
  begin(ctx);
  res = ta_ui_number_input(ctx, ui, number_rect, &number, 0.0f, 100.0f, 0.5f,
    2, number_buffer, sizeof(number_buffer), 301, 0);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(res & TA_RES_SUBMIT);
  assert(strcmp(number_buffer, "100.00") == 0);
  assert(ctx->focus == 0);

  ta_input_mousemove(ctx, 40, 294);
  begin(ctx);
  ta_ui_radio(ctx, ui, radio_rect, "Radio", &selected, 1);
  end(ctx);
  assert(selected == 0);
  ta_input_mousemove(ctx, 40, 294);
  begin(ctx);
  ta_ui_radio(ctx, ui, radio_rect, "Radio", &selected, 1);
  end(ctx);
  ta_input_mousedown(ctx, 40, 294, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_radio(ctx, ui, radio_rect, "Radio", &selected, 1);
  end(ctx);
  ta_input_mouseup(ctx, 40, 294, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_radio(ctx, ui, radio_rect, "Radio", &selected, 1);
  end(ctx);
  assert(selected == 1);
}

static void test_number_scrub(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 240, 200, 28);
  ta_UiNumberInputConfig config;
  char buffer[32] = "";
  float number = 5.0f;
  int res;

  memset(&config, 0, sizeof(config));
  config.minimum = 0.0f;
  config.maximum = 100.0f;
  config.step = 0.5f;
  config.precision = 2;
  config.flags = 0;
  config.decimal_separator = '.';

  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 500, 500);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  assert(strcmp(buffer, "5.00") == 0);

  /* The value area still takes the caret and starts text editing. */
  ta_input_mousemove(ctx, rect.x + 80, rect.y + rect.h / 2);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  ta_input_mousedown(ctx, rect.x + 80, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  ta_input_mouseup(ctx, rect.x + 80, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  assert(ctx->focus == 304);

  /* Pressing the left strip starts a scrub: 24px right is 24 steps. */
  ta_input_mousemove(ctx, rect.x + 8, rect.y + rect.h / 2);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  ta_input_mousedown(ctx, rect.x + 8, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  assert(fabsf(number - 5.0f) < 0.001f);
  assert(ctx->ui_number_scrub_id == 304);
  ta_input_mousemove(ctx, rect.x + 32, rect.y + rect.h / 2);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  assert(fabsf(number - 17.0f) < 0.001f);
  assert(strcmp(buffer, "17.00") == 0);

  /* Shift is 0.1x and Alt is 10x while scrubbing. */
  ta_input_keydown(ctx, TA_KEY_SHIFT);
  ta_input_mousemove(ctx, rect.x + 42, rect.y + rect.h / 2);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  ta_input_keyup(ctx, TA_KEY_SHIFT);
  assert(fabsf(number - 17.5f) < 0.001f);
  ta_input_keydown(ctx, TA_KEY_ALT);
  ta_input_mousemove(ctx, rect.x + 44, rect.y + rect.h / 2);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  ta_input_keyup(ctx, TA_KEY_ALT);
  assert(fabsf(number - 27.5f) < 0.001f);
  assert(strcmp(buffer, "27.50") == 0);

  ta_input_mouseup(ctx, rect.x + 44, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  assert(ctx->ui_number_scrub_id == 0);
  assert(ctx->focus == 304);

  /* Release, then type past the maximum and commit with Enter. */
  ta_input_keydown(ctx, TA_KEY_SELECT_ALL);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  ta_input_keyup(ctx, TA_KEY_SELECT_ALL);
  ta_input_text(ctx, "999");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  assert(number == 100.0f);
  ta_input_keydown(ctx, TA_KEY_RETURN);
  res = frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer),
    304);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(res & TA_RES_SUBMIT);
  assert(number == 100.0f);
  assert(strcmp(buffer, "100.00") == 0);
  assert(ctx->focus == 0);

  /* Escape restores the last committed model value, not the typed text. */
  number = 12.0f;
  ta_set_focus(ctx, 304);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  ta_input_text(ctx, "77");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  assert(fabsf(number - 77.0f) < 0.001f);
  ta_input_keydown(ctx, TA_KEY_ESCAPE);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  ta_input_keyup(ctx, TA_KEY_ESCAPE);
  assert(fabsf(number - 12.0f) < 0.001f);
  assert(strcmp(buffer, "12.00") == 0);
  assert(ctx->focus == 0);

  /* A press without travel stays a click: the value is untouched. */
  number = 10.0f;
  ta_set_focus(ctx, 0);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  ta_input_mousemove(ctx, rect.x + 8, rect.y + rect.h / 2);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  ta_input_mousedown(ctx, rect.x + 8, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  assert(fabsf(number - 10.0f) < 0.001f);
  assert(ctx->ui_number_scrub_id == 304);
  assert(!ctx->ui_number_scrub_active);
  ta_input_mouseup(ctx, rect.x + 8, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  assert(fabsf(number - 10.0f) < 0.001f);
  assert(ctx->ui_number_scrub_id == 0);
  assert(ctx->focus == 304);

  /* Slow travel keeps the pixels moved before the 3px scrub threshold, and
  ** Escape during a scrub restores the value from the start of the drag. */
  number = 10.0f;
  ta_input_mousemove(ctx, rect.x + 8, rect.y + rect.h / 2);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  ta_input_mousedown(ctx, rect.x + 8, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  ta_input_mousemove(ctx, rect.x + 9, rect.y + rect.h / 2);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  ta_input_mousemove(ctx, rect.x + 10, rect.y + rect.h / 2);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  assert(fabsf(number - 10.0f) < 0.001f);
  ta_input_mousemove(ctx, rect.x + 11, rect.y + rect.h / 2);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  assert(fabsf(number - 11.5f) < 0.001f);
  ta_input_mousemove(ctx, rect.x + 31, rect.y + rect.h / 2);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  assert(fabsf(number - 21.5f) < 0.001f);
  ta_input_keydown(ctx, TA_KEY_ESCAPE);
  res = frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer),
    304);
  ta_input_keyup(ctx, TA_KEY_ESCAPE);
  assert(res & TA_RES_CHANGE);
  assert(fabsf(number - 10.0f) < 0.001f);
  assert(strcmp(buffer, "10.00") == 0);
  assert(ctx->focus == 0);
  ta_input_mouseup(ctx, rect.x + 31, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 304);
  assert(ctx->ui_number_scrub_id == 0);
}

static int radio_group_frame(ta_Context *ctx, const ta_Ui *ui,
  const ta_UiRadioItem *items, int count, int *selected)
{
  int res;
  begin(ctx);
  res = ta_ui_radio_group(ctx, ui, items, count, selected, 502);
  end(ctx);
  return res;
}

static int press_radio_group_key(ta_Context *ctx, const ta_Ui *ui,
  const ta_UiRadioItem *items, int count, int *selected, int key)
{
  int res;
  ta_input_keydown(ctx, key);
  res = radio_group_frame(ctx, ui, items, count, selected);
  ta_input_keyup(ctx, key);
  return res;
}

static void test_radio_group(ta_Context *ctx, const ta_Ui *ui) {
  ta_UiRadioItem items[3];
  ta_UiButtonDesc before;
  ta_UiButtonDesc after;
  ta_Rect before_rect = ta_rect(0, 288, 100, 28);
  ta_Rect after_rect = ta_rect(0, 416, 100, 28);
  int selected = 99;
  int res;
  ta_Id first_id;
  ta_Id second_id;
  ta_Id third_id;

  items[0].rect = ta_rect(0, 320, 200, 28);
  items[0].label = "Off";
  items[0].value = -10;
  items[1].rect = ta_rect(0, 352, 200, 28);
  items[1].label = "Bypass";
  items[1].value = 4;
  items[2].rect = ta_rect(0, 384, 200, 28);
  items[2].label = "Solo";
  items[2].value = 25;

  memset(&before, 0, sizeof(before));
  memset(&after, 0, sizeof(after));
  before.label = "Before";
  before.id = 700;
  after.label = "After";
  after.id = 701;

  /* A value outside the group stays untouched until the user acts. */
  ta_input_mousemove(ctx, 500, 500);
  ta_set_focus(ctx, 0);
  res = radio_group_frame(ctx, ui, items, 3, &selected);
  assert(res == 0);
  assert(selected == 99);
  assert(ctx->focus == 0);

  /* Capture item ids through hover so focus assertions name the same rows. */
  ta_input_mousemove(ctx, items[0].rect.x + 8, items[0].rect.y + 14);
  radio_group_frame(ctx, ui, items, 3, &selected);
  first_id = ctx->hover;
  ta_input_mousemove(ctx, items[1].rect.x + 8, items[1].rect.y + 14);
  radio_group_frame(ctx, ui, items, 3, &selected);
  second_id = ctx->hover;
  ta_input_mousemove(ctx, items[2].rect.x + 8, items[2].rect.y + 14);
  radio_group_frame(ctx, ui, items, 3, &selected);
  third_id = ctx->hover;
  assert(first_id && second_id && third_id);
  assert(first_id != second_id);
  assert(first_id != third_id);
  assert(second_id != third_id);

  /* Clicking the label area selects the row and moves focus there. */
  assert(ctx->hover == third_id);
  ta_input_mousedown(ctx, items[2].rect.x + 8, items[2].rect.y + 14,
    TA_MOUSE_LEFT);
  radio_group_frame(ctx, ui, items, 3, &selected);
  assert(ctx->focus == third_id);
  ta_input_mouseup(ctx, items[2].rect.x + 8, items[2].rect.y + 14,
    TA_MOUSE_LEFT);
  res = radio_group_frame(ctx, ui, items, 3, &selected);
  assert(res & TA_RES_CHANGE);
  assert(selected == 25);
  assert(ctx->focus == third_id);

  /* Space checks the focused radio even when another value is selected. */
  ta_set_focus(ctx, second_id);
  radio_group_frame(ctx, ui, items, 3, &selected);
  ta_input_keydown(ctx, TA_KEY_SPACE);
  ta_input_keyup(ctx, TA_KEY_SPACE);
  res = radio_group_frame(ctx, ui, items, 3, &selected);
  assert(res & TA_RES_CHANGE);
  assert(selected == 4);
  assert(ctx->focus == second_id);

  /* Right/Left and Down/Up move selection and focus; Home/End jump. */
  res = press_radio_group_key(ctx, ui, items, 3, &selected, TA_KEY_RIGHT);
  assert(res & TA_RES_CHANGE);
  assert(selected == 25);
  assert(ctx->focus == third_id);

  res = press_radio_group_key(ctx, ui, items, 3, &selected, TA_KEY_UP);
  assert(res & TA_RES_CHANGE);
  assert(selected == 4);
  assert(ctx->focus == second_id);

  res = press_radio_group_key(ctx, ui, items, 3, &selected, TA_KEY_LEFT);
  assert(res & TA_RES_CHANGE);
  assert(selected == -10);
  assert(ctx->focus == first_id);

  res = press_radio_group_key(ctx, ui, items, 3, &selected, TA_KEY_DOWN);
  assert(res & TA_RES_CHANGE);
  assert(selected == 4);
  assert(ctx->focus == second_id);

  res = press_radio_group_key(ctx, ui, items, 3, &selected, TA_KEY_RIGHT);
  assert(res & TA_RES_CHANGE);
  assert(selected == 25);
  assert(ctx->focus == third_id);

  res = press_radio_group_key(ctx, ui, items, 3, &selected, TA_KEY_HOME);
  assert(res & TA_RES_CHANGE);
  assert(selected == -10);
  assert(ctx->focus == first_id);

  res = press_radio_group_key(ctx, ui, items, 3, &selected, TA_KEY_END);
  assert(res & TA_RES_CHANGE);
  assert(selected == 25);
  assert(ctx->focus == third_id);

  /* Up at the first row wraps to the last, keeping focus in the group. */
  res = press_radio_group_key(ctx, ui, items, 3, &selected, TA_KEY_HOME);
  assert(res & TA_RES_CHANGE);
  assert(selected == -10);
  assert(ctx->focus == first_id);
  res = press_radio_group_key(ctx, ui, items, 3, &selected, TA_KEY_UP);
  assert(res & TA_RES_CHANGE);
  assert(selected == 25);
  assert(ctx->focus == third_id);

  /* The whole group is one Tab stop: entering lands on the selected row and
  ** the next Tab leaves the group instead of walking every radio. */
  selected = 4;
  ta_input_mousemove(ctx, 500, 500);
  ta_set_focus(ctx, 0);
  begin(ctx);
  ta_ui_button(ctx, ui, before_rect, &before);
  ta_ui_radio_group(ctx, ui, items, 3, &selected, 502);
  ta_ui_button(ctx, ui, after_rect, &after);
  end(ctx);

  ta_input_keydown(ctx, TA_KEY_TAB);
  begin(ctx);
  ta_ui_button(ctx, ui, before_rect, &before);
  ta_ui_radio_group(ctx, ui, items, 3, &selected, 502);
  ta_ui_button(ctx, ui, after_rect, &after);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_TAB);
  assert(ctx->focus == 700);

  ta_input_keydown(ctx, TA_KEY_TAB);
  begin(ctx);
  ta_ui_button(ctx, ui, before_rect, &before);
  ta_ui_radio_group(ctx, ui, items, 3, &selected, 502);
  ta_ui_button(ctx, ui, after_rect, &after);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_TAB);
  assert(ctx->focus == second_id);

  ta_input_keydown(ctx, TA_KEY_TAB);
  begin(ctx);
  ta_ui_button(ctx, ui, before_rect, &before);
  ta_ui_radio_group(ctx, ui, items, 3, &selected, 502);
  ta_ui_button(ctx, ui, after_rect, &after);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_TAB);
  assert(ctx->focus == 701);
}

static int draw_select(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int count, int *selected, ta_Id id)
{
  int changed;
  begin(ctx);
  changed = ta_ui_select(ctx, ui, rect, labels, count, selected, id);
  end(ctx);
  return changed;
}

static int select_item_y(const ta_Ui *ui, ta_Rect rect, int index)
{
  const ta_UiTheme *theme = ui->theme;
  return rect.y + rect.h + 2 + theme->pad_x +
    index * theme->control_sm + theme->control_sm / 2;
}

static void open_select_with_mouse(ta_Context *ctx, const ta_Ui *ui,
  ta_Rect rect, const char *const *labels, int count, int *selected,
  ta_Id id)
{
  int x = rect.x + 40;
  int y = rect.y + rect.h / 2;
  ta_input_mousemove(ctx, x, y);
  draw_select(ctx, ui, rect, labels, count, selected, id);
  ta_input_mousedown(ctx, x, y, TA_MOUSE_LEFT);
  draw_select(ctx, ui, rect, labels, count, selected, id);
  ta_input_mouseup(ctx, x, y, TA_MOUSE_LEFT);
  draw_select(ctx, ui, rect, labels, count, selected, id);
  assert(ctx->ui_popup_owner == id);
  /* The popup is a root; it is drawn on the following frame. */
  draw_select(ctx, ui, rect, labels, count, selected, id);
}

static void open_select_with_keyboard(ta_Context *ctx, const ta_Ui *ui,
  ta_Rect rect, const char *const *labels, int count, int *selected,
  ta_Id id)
{
  ta_set_focus(ctx, id);
  draw_select(ctx, ui, rect, labels, count, selected, id);
  assert(ctx->focus == id);
  ta_input_keydown(ctx, TA_KEY_RETURN);
  draw_select(ctx, ui, rect, labels, count, selected, id);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(ctx->ui_popup_owner == id);
  draw_select(ctx, ui, rect, labels, count, selected, id);
}

static int press_select_key(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int count, int *selected, ta_Id id, int key)
{
  int changed;
  ta_input_keydown(ctx, key);
  changed = draw_select(ctx, ui, rect, labels, count, selected, id);
  ta_input_keyup(ctx, key);
  return changed;
}

static void test_select_pointer(ta_Context *ctx, const ta_Ui *ui) {
  const char *const labels[3] = { "One", "Two", "Three" };
  ta_Rect rect = ta_rect(0, 0, 200, 28);
  int selected = 0;
  int item_y;

  ta_input_mousemove(ctx, 500, 500);
  draw_select(ctx, ui, rect, labels, 3, &selected, 77);
  assert(selected == 0);

  open_select_with_mouse(ctx, ui, rect, labels, 3, &selected, 77);

  item_y = select_item_y(ui, rect, 1);
  ta_input_mousemove(ctx, 40, item_y);
  draw_select(ctx, ui, rect, labels, 3, &selected, 77);
  ta_input_mousedown(ctx, 40, item_y, TA_MOUSE_LEFT);
  draw_select(ctx, ui, rect, labels, 3, &selected, 77);
  ta_input_mouseup(ctx, 40, item_y, TA_MOUSE_LEFT);
  draw_select(ctx, ui, rect, labels, 3, &selected, 77);
  assert(selected == 1);
  assert(ctx->ui_popup_owner == 0);
  assert(ctx->popup_modal == 0);
}

static void test_select_labeled(ta_Context *ctx, const ta_Ui *ui) {
  const char *const labels[3] = { "Low", "Medium", "High" };
  ta_Rect rect = ta_rect(0, 0, 200, 28);
  const ta_AccessibilityNode *node;
  int selected = 1;

  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  ta_ui_select_labeled(ctx, ui, rect, "Quality", labels, 3, &selected, 79);
  end(ctx);
  assert(selected == 1);
  node = ta_accessibility_find_node(ctx, 79);
  assert(node && strcmp(node->value, "Medium") == 0);
  assert(ctx->ui_popup_owner == 0);

  ta_input_mousemove(ctx, 40, 14);
  ta_input_mousedown(ctx, 40, 14, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_select_labeled(ctx, ui, rect, "Quality", labels, 3, &selected, 79);
  end(ctx);
  ta_input_mouseup(ctx, 40, 14, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_select_labeled(ctx, ui, rect, "Quality", labels, 3, &selected, 79);
  end(ctx);
  assert(ctx->ui_popup_owner == 79);

  ta_input_keydown(ctx, TA_KEY_ESCAPE);
  begin(ctx);
  ta_ui_select_labeled(ctx, ui, rect, "Quality", labels, 3, &selected, 79);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_ESCAPE);
  assert(ctx->ui_popup_owner == 0);
  assert(selected == 1);
}

static void test_select_long_list(ta_Context *ctx, const ta_Ui *ui) {
  const char *labels[12] = {
    "One", "Two", "Three", "Four", "Five", "Six",
    "Seven", "Eight", "Nine", "Ten", "Eleven", "Twelve"
  };
  ta_Rect rect = ta_rect(0, 0, 200, 28);
  const ta_UiTheme *theme = ui->theme;
  int selected = 0;
  int item_y;

  open_select_with_mouse(ctx, ui, rect, labels, 12, &selected, 77);
  item_y = rect.y + rect.h + 2 + theme->pad_x +
    11 * (theme->control_sm + theme->gap) + theme->control_sm / 2;
  ta_input_mousemove(ctx, 40, item_y);
  draw_select(ctx, ui, rect, labels, 12, &selected, 77);
  ta_input_mousedown(ctx, 40, item_y, TA_MOUSE_LEFT);
  draw_select(ctx, ui, rect, labels, 12, &selected, 77);
  ta_input_mouseup(ctx, 40, item_y, TA_MOUSE_LEFT);
  draw_select(ctx, ui, rect, labels, 12, &selected, 77);
  assert(selected == 11);
}

static void test_select_keyboard(ta_Context *ctx, const ta_Ui *ui) {
  const char *const labels[3] = { "One", "Two", "Three" };
  ta_Rect rect = ta_rect(0, 0, 200, 28);
  int selected = 0;
  int changed;

  /* Home/End and arrow keys move the active option without committing. */
  open_select_with_keyboard(ctx, ui, rect, labels, 3, &selected, 77);
  changed = press_select_key(ctx, ui, rect, labels, 3, &selected, 77,
    TA_KEY_END);
  assert(changed == 0);
  assert(selected == 0);
  changed = press_select_key(ctx, ui, rect, labels, 3, &selected, 77,
    TA_KEY_RETURN);
  assert(changed == 1);
  assert(selected == 2);
  assert(ctx->ui_popup_owner == 0);
  assert(ctx->focus == 77);

  /* Up and Down wrap while open and never write the caller's value. */
  open_select_with_keyboard(ctx, ui, rect, labels, 3, &selected, 77);
  changed = press_select_key(ctx, ui, rect, labels, 3, &selected, 77,
    TA_KEY_DOWN);
  assert(changed == 0);
  assert(selected == 2);
  assert(ctx->ui_popup_owner == 77);
  changed = press_select_key(ctx, ui, rect, labels, 3, &selected, 77,
    TA_KEY_UP);
  assert(changed == 0);
  assert(selected == 2);
  assert(ctx->ui_popup_owner == 77);

  /* Escape cancels the active option and closes the popup. */
  changed = press_select_key(ctx, ui, rect, labels, 3, &selected, 77,
    TA_KEY_ESCAPE);
  assert(changed == 0);
  assert(selected == 2);
  assert(ctx->ui_popup_owner == 0);
  assert(ctx->focus == 77);

  /* Home moves to the first option; Enter commits that active option. */
  open_select_with_keyboard(ctx, ui, rect, labels, 3, &selected, 77);
  changed = press_select_key(ctx, ui, rect, labels, 3, &selected, 77,
    TA_KEY_HOME);
  assert(changed == 0);
  assert(selected == 2);
  assert(ctx->ui_popup_owner == 77);
  changed = press_select_key(ctx, ui, rect, labels, 3, &selected, 77,
    TA_KEY_RETURN);
  assert(changed == 1);
  assert(selected == 0);
  assert(ctx->ui_popup_owner == 0);

  /* Active and selected are separate: moving to Two does not change the
  ** committed value until Enter is pressed. */
  open_select_with_keyboard(ctx, ui, rect, labels, 3, &selected, 77);
  changed = press_select_key(ctx, ui, rect, labels, 3, &selected, 77,
    TA_KEY_DOWN);
  assert(changed == 0);
  assert(selected == 0);
  changed = press_select_key(ctx, ui, rect, labels, 3, &selected, 77,
    TA_KEY_RETURN);
  assert(changed == 1);
  assert(selected == 1);
}

static void test_select_type_ahead(ta_Context *ctx, const ta_Ui *ui) {
  const char *const labels[3] = { "One", "Two", "Three" };
  ta_Rect rect = ta_rect(0, 0, 200, 28);
  int selected = 0;
  int changed;

  /* "t" matches Two first; the next frame appends "h" and matches Three. */
  open_select_with_keyboard(ctx, ui, rect, labels, 3, &selected, 77);
  assert(selected == 0);
  ta_input_text(ctx, "t");
  changed = draw_select(ctx, ui, rect, labels, 3, &selected, 77);
  assert(changed == 0);
  assert(selected == 0);
  ta_input_text(ctx, "h");
  changed = draw_select(ctx, ui, rect, labels, 3, &selected, 77);
  assert(changed == 0);
  assert(selected == 0);
  changed = press_select_key(ctx, ui, rect, labels, 3, &selected, 77,
    TA_KEY_RETURN);
  assert(changed == 1);
  assert(selected == 2);

  /* Matching is case-insensitive and starts from the first label. */
  open_select_with_keyboard(ctx, ui, rect, labels, 3, &selected, 77);
  ta_input_text(ctx, "TW");
  changed = draw_select(ctx, ui, rect, labels, 3, &selected, 77);
  assert(changed == 0);
  assert(selected == 2);
  changed = press_select_key(ctx, ui, rect, labels, 3, &selected, 77,
    TA_KEY_RETURN);
  assert(changed == 1);
  assert(selected == 1);

  /* A prefix that matches nothing leaves the active option alone. */
  open_select_with_keyboard(ctx, ui, rect, labels, 3, &selected, 77);
  ta_input_text(ctx, "zz");
  changed = draw_select(ctx, ui, rect, labels, 3, &selected, 77);
  assert(changed == 0);
  assert(selected == 1);
  changed = press_select_key(ctx, ui, rect, labels, 3, &selected, 77,
    TA_KEY_RETURN);
  assert(changed == 1);
  assert(selected == 1);
}

static ta_Rect select_popup_container_rect(ta_Context *ctx, ta_Id id) {
  ta_Rect result = ta_rect(0, 0, 0, 0);
  ta_push_id(ctx, &id, (int) sizeof(id));
  {
    ta_Container *popup = ta_get_container(ctx, "!select");
    if (popup) { result = popup->rect; }
  }
  ta_pop_id(ctx);
  return result;
}

static void test_select_popup_clamp(ta_Context *ctx, const ta_Ui *ui) {
  const char *const labels[3] = { "One", "Two", "Three" };
  const ta_UiTheme *theme = ui->theme;
  int popup_height = 3 * theme->control_sm + 2 * theme->gap +
    theme->pad_x * 2;
  int selected = 0;
  ta_Rect rect = ta_rect(760, 500, 200, 28);
  ta_Rect popup;

  /* With no viewport the popup keeps its unclamped placement. */
  open_select_with_keyboard(ctx, ui, rect, labels, 3, &selected, 77);
  popup = select_popup_container_rect(ctx, 77);
  assert(popup.x == rect.x);
  assert(popup.y == rect.y + rect.h + 2);
  assert(popup.h == popup_height);
  press_select_key(ctx, ui, rect, labels, 3, &selected, 77, TA_KEY_ESCAPE);

  /* A viewport flips the popup above the control and shifts it inside the
  ** right edge without changing its height. */
  ta_set_screen_bounds(ctx, ta_rect(0, 0, 800, 600));
  open_select_with_keyboard(ctx, ui, rect, labels, 3, &selected, 77);
  popup = select_popup_container_rect(ctx, 77);
  assert(popup.x >= 0 && popup.x + popup.w <= 800);
  assert(popup.y >= 0 && popup.y + popup.h <= 600);
  assert(popup.y + popup.h <= rect.y);
  assert(popup.h == popup_height);
  press_select_key(ctx, ui, rect, labels, 3, &selected, 77, TA_KEY_ESCAPE);
  assert(ctx->ui_popup_owner == 0);

  ta_set_screen_bounds(ctx, ta_rect(0, 0, 0, 0));
}

static void test_select_scroll(ta_Context *ctx, const ta_Ui *ui) {
  const char *labels[30];
  char names[30][12];
  const ta_UiTheme *theme = ui->theme;
  ta_Rect rect = ta_rect(100, 100, 200, 28);
  int rows = (600 - theme->pad_x * 2) /
    (theme->control_sm + theme->gap);
  int height;
  int selected = 0;
  int i;

  for (i = 0; i < 30; i++) {
    snprintf(names[i], sizeof(names[i]), "Item %d", i);
    labels[i] = names[i];
  }
  if (rows > 30) { rows = 30; }
  height = rows * theme->control_sm + (rows - 1) * theme->gap +
    theme->pad_x * 2;

  ta_set_screen_bounds(ctx, ta_rect(0, 0, 800, 600));
  open_select_with_keyboard(ctx, ui, rect, labels, 30, &selected, 77);
  {
    ta_Rect popup = select_popup_container_rect(ctx, 77);
    assert(popup.h == height);
    assert(popup.y + popup.h <= 600);
  }
  assert(ctx->ui_select_scroll == 0);

  /* End jumps to the last row and scrolls the window to the bottom. */
  press_select_key(ctx, ui, rect, labels, 30, &selected, 77, TA_KEY_END);
  assert(ctx->ui_select_active == 29);
  assert(ctx->ui_select_scroll == 30 - rows);

  /* Home returns to the top. */
  press_select_key(ctx, ui, rect, labels, 30, &selected, 77, TA_KEY_HOME);
  assert(ctx->ui_select_scroll == 0);

  /* Stepping down advances the window only at the bottom edge. */
  for (i = 0; i < rows; i++) {
    press_select_key(ctx, ui, rect, labels, 30, &selected, 77, TA_KEY_DOWN);
  }
  assert(ctx->ui_select_active == rows);
  assert(ctx->ui_select_scroll == 1);

  /* The first visible row is `scroll`, not row 0. */
  {
    ta_Rect popup = select_popup_container_rect(ctx, 77);
    int x = popup.x + 20;
    int y = popup.y + theme->pad_x +
      ctx->ui_select_scroll * (theme->control_sm + theme->gap) +
      theme->control_sm / 2;
    ta_input_mousemove(ctx, x, y);
    draw_select(ctx, ui, rect, labels, 30, &selected, 77);
    ta_input_mousedown(ctx, x, y, TA_MOUSE_LEFT);
    draw_select(ctx, ui, rect, labels, 30, &selected, 77);
    ta_input_mouseup(ctx, x, y, TA_MOUSE_LEFT);
    draw_select(ctx, ui, rect, labels, 30, &selected, 77);
  }
  assert(selected == 1);
  assert(ctx->ui_popup_owner == 0);

  ta_set_screen_bounds(ctx, ta_rect(0, 0, 0, 0));
}

static void test_select_outside_click(ta_Context *ctx, const ta_Ui *ui) {
  const char *const labels[3] = { "One", "Two", "Three" };
  ta_Rect rect = ta_rect(0, 0, 200, 28);
  ta_Rect button_rect = ta_rect(400, 100, 100, 28);
  ta_UiButtonDesc button;
  int selected = 0;
  int res;

  memset(&button, 0, sizeof(button));
  button.label = "Behind";
  button.variant = TA_UI_BUTTON_DEFAULT;
  button.id = 88;

  open_select_with_mouse(ctx, ui, rect, labels, 3, &selected, 77);

  /* The modal popup keeps pointer input away from the control underneath. */
  ta_input_mousemove(ctx, button_rect.x + 10, button_rect.y + 14);
  begin(ctx);
  ta_ui_select(ctx, ui, rect, labels, 3, &selected, 77);
  res = ta_ui_button(ctx, ui, button_rect, &button);
  end(ctx);
  assert(res == 0);
  assert(ctx->hover != 88);

  /* Clicking outside dismisses without committing and returns focus. */
  ta_input_mousedown(ctx, button_rect.x + 10, button_rect.y + 14,
    TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_select(ctx, ui, rect, labels, 3, &selected, 77);
  res = ta_ui_button(ctx, ui, button_rect, &button);
  end(ctx);
  assert(res == 0);
  assert(ctx->ui_popup_owner == 0);
  assert(selected == 0);
  assert(ctx->focus == 77);

  ta_input_mouseup(ctx, button_rect.x + 10, button_rect.y + 14,
    TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_select(ctx, ui, rect, labels, 3, &selected, 77);
  res = ta_ui_button(ctx, ui, button_rect, &button);
  end(ctx);
  assert(res == 0);
  assert(selected == 0);
  assert(ctx->ui_popup_owner == 0);
  assert(ctx->popup_modal == 0);
  assert(ctx->focus == 77);
}

static void test_number_steps_and_locale(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 240, 200, 28);
  ta_UiNumberInputConfig config;
  char buffer[32] = "";
  float number = 20.0f;
  int res;

  memset(&config, 0, sizeof(config));
  config.minimum = 0.0f;
  config.maximum = 100.0f;
  config.step = 0.5f;
  config.precision = 2;
  config.flags = 0;
  config.decimal_separator = '.';

  ta_input_mousemove(ctx, 500, 500);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  assert(strcmp(buffer, "20.00") == 0);

  ta_set_focus(ctx, 302);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  assert(ctx->focus == 302);
  assert(ctx->textbox.anchor == 0);
  assert(ctx->textbox.cursor == 5);

  /* Page Up/Down step by 10x; Shift is 10x and Alt is 0.1x. */
  ta_input_keydown(ctx, TA_KEY_PAGE_UP);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  ta_input_keyup(ctx, TA_KEY_PAGE_UP);
  assert(fabsf(number - 25.0f) < 0.001f);
  assert(strcmp(buffer, "25.00") == 0);

  ta_input_keydown(ctx, TA_KEY_PAGE_DOWN);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  ta_input_keyup(ctx, TA_KEY_PAGE_DOWN);
  assert(fabsf(number - 20.0f) < 0.001f);

  /* Modifiers compose: Shift+Page Up is 100x the configured step. */
  ta_input_keydown(ctx, TA_KEY_SHIFT);
  ta_input_keydown(ctx, TA_KEY_PAGE_UP);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  ta_input_keyup(ctx, TA_KEY_PAGE_UP);
  ta_input_keyup(ctx, TA_KEY_SHIFT);
  assert(fabsf(number - 70.0f) < 0.001f);
  assert(strcmp(buffer, "70.00") == 0);
  ta_input_keydown(ctx, TA_KEY_SHIFT);
  ta_input_keydown(ctx, TA_KEY_PAGE_DOWN);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  ta_input_keyup(ctx, TA_KEY_PAGE_DOWN);
  ta_input_keyup(ctx, TA_KEY_SHIFT);
  assert(fabsf(number - 20.0f) < 0.001f);

  ta_input_keydown(ctx, TA_KEY_SHIFT);
  ta_input_keydown(ctx, TA_KEY_UP);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  ta_input_keyup(ctx, TA_KEY_UP);
  ta_input_keyup(ctx, TA_KEY_SHIFT);
  assert(fabsf(number - 25.0f) < 0.001f);

  ta_input_keydown(ctx, TA_KEY_ALT);
  ta_input_keydown(ctx, TA_KEY_UP);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  ta_input_keyup(ctx, TA_KEY_UP);
  ta_input_keyup(ctx, TA_KEY_ALT);
  assert(fabsf(number - 25.05f) < 0.001f);
  assert(strcmp(buffer, "25.05") == 0);

  ta_input_keydown(ctx, TA_KEY_ALT);
  ta_input_keydown(ctx, TA_KEY_DOWN);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  ta_input_keyup(ctx, TA_KEY_DOWN);
  ta_input_keyup(ctx, TA_KEY_ALT);
  assert(fabsf(number - 25.0f) < 0.001f);
  assert(strcmp(buffer, "25.00") == 0);

  /* Typing updates the model; invalid text reverts on blur. */
  ta_input_keydown(ctx, TA_KEY_SELECT_ALL);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  ta_input_keyup(ctx, TA_KEY_SELECT_ALL);
  ta_input_text(ctx, "12.5");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  assert(fabsf(number - 12.5f) < 0.001f);

  ta_input_keydown(ctx, TA_KEY_SELECT_ALL);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  ta_input_keyup(ctx, TA_KEY_SELECT_ALL);
  ta_input_text(ctx, "999");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  assert(number == 100.0f);
  ta_input_mousemove(ctx, 500, 500);
  ta_input_mousedown(ctx, 500, 500, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  ta_input_mouseup(ctx, 500, 500, TA_MOUSE_LEFT);
  assert(ctx->focus == 0);
  assert(strcmp(buffer, "100.00") == 0);

  ta_set_focus(ctx, 302);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  ta_input_text(ctx, "-");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  assert(number == 100.0f);
  ta_input_mousemove(ctx, 500, 500);
  ta_input_mousedown(ctx, 500, 500, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  ta_input_mouseup(ctx, 500, 500, TA_MOUSE_LEFT);
  assert(strcmp(buffer, "100.00") == 0);
  assert(number == 100.0f);

  /* Paste sanitizes grouping separators and clamps on the live update. */
  ta_set_focus(ctx, 302);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  set_clipboard(NULL, "1,234.50", 8);
  ta_input_keydown(ctx, TA_KEY_PASTE);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  ta_input_keyup(ctx, TA_KEY_PASTE);
  assert(strcmp(buffer, "1234.50") == 0);
  assert(number == 100.0f);
  ta_input_mousemove(ctx, 500, 500);
  ta_input_mousedown(ctx, 500, 500, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 302);
  ta_input_mouseup(ctx, 500, 500, TA_MOUSE_LEFT);
  assert(strcmp(buffer, "100.00") == 0);

  /* A comma configured as the decimal separator formats the display and
  ** accepts both ',' and '.' while editing. */
  config.decimal_separator = ',';
  number = 5.0f;
  ta_set_focus(ctx, 303);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  assert(strcmp(buffer, "5,00") == 0);
  ta_input_text(ctx, "12,5");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  assert(strcmp(buffer, "12,5") == 0);
  assert(fabsf(number - 12.5f) < 0.001f);
  ta_input_text(ctx, "0");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  assert(strcmp(buffer, "12,50") == 0);
  assert(fabsf(number - 12.5f) < 0.001f);

  ta_input_keydown(ctx, TA_KEY_SELECT_ALL);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  ta_input_keyup(ctx, TA_KEY_SELECT_ALL);
  ta_input_text(ctx, "7.25");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  assert(strcmp(buffer, "7.25") == 0);
  assert(fabsf(number - 7.25f) < 0.001f);

  ta_input_keydown(ctx, TA_KEY_RETURN);
  res = frame_number(ctx, ui, rect, &number, &config, buffer,
    sizeof(buffer), 303);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(res & TA_RES_SUBMIT);
  assert(number == 7.25f);
  assert(strcmp(buffer, "7,25") == 0);

  set_clipboard(NULL, "1,2x5,6", 7);
  ta_set_focus(ctx, 303);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  ta_input_keydown(ctx, TA_KEY_PASTE);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  ta_input_keyup(ctx, TA_KEY_PASTE);
  assert(strcmp(buffer, "1,256") == 0);
  assert(fabsf(number - 1.256f) < 0.001f);
  ta_input_mousemove(ctx, 500, 500);
  ta_input_mousedown(ctx, 500, 500, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  ta_input_mouseup(ctx, 500, 500, TA_MOUSE_LEFT);
  assert(strcmp(buffer, "1,26") == 0);

  /* Commit-on-blur clamps and formats with the configured separator. */
  ta_set_focus(ctx, 303);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  ta_input_text(ctx, "999,9");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  assert(number == 100.0f);
  ta_input_mousemove(ctx, 500, 500);
  ta_input_mousedown(ctx, 500, 500, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  ta_input_mouseup(ctx, 500, 500, TA_MOUSE_LEFT);
  assert(strcmp(buffer, "100,00") == 0);
  assert(number == 100.0f);

  /* A valid blur commits with the configured separator; invalid text
  ** reverts to the last valid model value. */
  ta_set_focus(ctx, 303);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  ta_input_text(ctx, "42,5");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  assert(fabsf(number - 42.5f) < 0.001f);
  ta_input_mousemove(ctx, 500, 500);
  ta_input_mousedown(ctx, 500, 500, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  ta_input_mouseup(ctx, 500, 500, TA_MOUSE_LEFT);
  assert(strcmp(buffer, "42,50") == 0);

  ta_set_focus(ctx, 303);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  ta_input_text(ctx, "-");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  assert(fabsf(number - 42.5f) < 0.001f);
  ta_input_mousemove(ctx, 500, 500);
  ta_input_mousedown(ctx, 500, 500, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 303);
  ta_input_mouseup(ctx, 500, 500, TA_MOUSE_LEFT);
  assert(strcmp(buffer, "42,50") == 0);
  assert(fabsf(number - 42.5f) < 0.001f);
}

static void test_menu(ta_Context *ctx, const ta_Ui *ui) {
  const ta_UiMenuItem items[3] = {
    { "Rename", 10, NULL, 0 },
    { "Duplicate", 20, NULL, 0 },
    { "Delete", 30, NULL, 0 }
  };
  ta_Rect rect = ta_rect(0, 300, 160, 28);
  ta_Rect blocked_rect = ta_rect(0, 440, 160, 28);
  int chosen = -1;
  int res;

  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  res = ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  assert(res == 0);
  assert(ctx->ui_popup_owner == 0);
  assert(chosen == -1);

  /* A pointer press opens the menu. The popup is a root, not clipped to the
  ** panel that owns the opener. */
  ta_input_mousemove(ctx, 20, 314);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_mousedown(ctx, 20, 314, TA_MOUSE_LEFT);
  begin(ctx);
  res = ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  assert(res == 0);
  assert(ctx->ui_popup_owner == 501);
  assert(ctx->popup_modal == 1);
  assert(ctx->focus == 501);
  assert(ctx->root_list.idx > 0);
  ta_input_mouseup(ctx, 20, 314, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  assert(ctx->ui_popup_owner == 501);

  /* Underlying controls stay inert while the popup is open. */
  ta_update_control(ctx, 999, blocked_rect, TA_OPT_FOCUSABLE);
  assert(ctx->focus != 999);
  assert(ctx->hover != 999);

  /* Arrows move the active row; Home and End jump. */
  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_keydown(ctx, TA_KEY_DOWN);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_DOWN);
  assert(ctx->ui_menu_active == 1);
  ta_input_keydown(ctx, TA_KEY_END);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_END);
  assert(ctx->ui_menu_active == 2);
  ta_input_keydown(ctx, TA_KEY_HOME);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_HOME);
  assert(ctx->ui_menu_active == 0);

  /* Enter commits the active row and returns focus to the opener. */
  ta_input_keydown(ctx, TA_KEY_END);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_END);
  assert(ctx->ui_menu_active == 2);
  ta_input_keydown(ctx, TA_KEY_RETURN);
  begin(ctx);
  res = ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(res == 1);
  assert(chosen == 30);
  assert(ctx->ui_popup_owner == 0);
  assert(ctx->focus == 501);

  /* Space opens; Escape cancels without committing. */
  chosen = -1;
  ta_input_keydown(ctx, TA_KEY_SPACE);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_SPACE);
  assert(ctx->ui_popup_owner == 501);
  ta_input_keydown(ctx, TA_KEY_ESCAPE);
  begin(ctx);
  res = ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_ESCAPE);
  assert(res == 0);
  assert(chosen == -1);
  assert(ctx->ui_popup_owner == 0);
  assert(ctx->focus == 501);

  /* Clicking a row commits its value. */
  ta_input_keydown(ctx, TA_KEY_RETURN);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(ctx->ui_popup_owner == 501);
  ta_input_mousemove(ctx, 20, 366);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  assert(ctx->ui_menu_active == 1);
  ta_input_mousedown(ctx, 20, 366, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_mouseup(ctx, 20, 366, TA_MOUSE_LEFT);
  begin(ctx);
  res = ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  assert(res == 1);
  assert(chosen == 20);
  assert(ctx->ui_popup_owner == 0);
  assert(ctx->focus == 501);

  /* A click outside closes the menu without a commit. */
  chosen = -1;
  ta_input_keydown(ctx, TA_KEY_RETURN);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(ctx->ui_popup_owner == 501);
  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_mousedown(ctx, 500, 500, TA_MOUSE_LEFT);
  begin(ctx);
  res = ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_mouseup(ctx, 500, 500, TA_MOUSE_LEFT);
  begin(ctx);
  res = ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  assert(res == 0);
  assert(chosen == -1);
  assert(ctx->ui_popup_owner == 0);
  assert(ctx->focus == 501);

  /* Clicking the opener while the menu is open closes it as well. */
  chosen = -1;
  ta_input_keydown(ctx, TA_KEY_RETURN);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(ctx->ui_popup_owner == 501);
  ta_input_mousemove(ctx, 20, 314);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_mousedown(ctx, 20, 314, TA_MOUSE_LEFT);
  begin(ctx);
  res = ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_mouseup(ctx, 20, 314, TA_MOUSE_LEFT);
  assert(res == 0);
  assert(chosen == -1);
  assert(ctx->ui_popup_owner == 0);
  assert(ctx->focus == 501);
}


static ta_Rect menu_popup_container_rect(ta_Context *ctx, ta_Id id) {
  ta_Rect result = ta_rect(0, 0, 0, 0);
  ta_push_id(ctx, &id, (int) sizeof(id));
  {
    ta_Container *popup = ta_get_container(ctx, "!menu");
    if (popup) { result = popup->rect; }
  }
  ta_pop_id(ctx);
  return result;
}

static void test_menu_popup_clamp(ta_Context *ctx, const ta_Ui *ui) {
  const ta_UiMenuItem items[3] = {
    { "Rename", 10, NULL, 0 },
    { "Duplicate", 20, NULL, 0 },
    { "Delete", 30, NULL, 0 }
  };
  const ta_UiTheme *theme = ui->theme;
  int popup_height = 3 * theme->control_sm + theme->pad_y * 2;
  ta_Rect rect = ta_rect(760, 520, 200, 28);
  ta_Rect popup;
  int chosen = -1;

  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 780, 534);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_mousedown(ctx, 780, 534, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_mouseup(ctx, 780, 534, TA_MOUSE_LEFT);
  assert(ctx->ui_popup_owner == 501);

  /* The viewport flips the menu above the opener and shifts it inside the
  ** right edge; its height is preserved. */
  ta_set_screen_bounds(ctx, ta_rect(0, 0, 800, 600));
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  popup = menu_popup_container_rect(ctx, 501);
  assert(popup.x >= 0 && popup.x + popup.w <= 800);
  assert(popup.y >= 0 && popup.y + popup.h <= 600);
  assert(popup.y + popup.h <= rect.y);
  assert(popup.h == popup_height);

  ta_input_keydown(ctx, TA_KEY_ESCAPE);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_ESCAPE);
  assert(ctx->ui_popup_owner == 0);
  assert(chosen == -1);
  ta_set_screen_bounds(ctx, ta_rect(0, 0, 0, 0));
}


static void test_menu_type_ahead(ta_Context *ctx, const ta_Ui *ui) {
  const ta_UiMenuItem items[3] = {
    { "Rename", 10, NULL, 0 },
    { "Duplicate", 20, NULL, 0 },
    { "Delete", 30, NULL, 0 }
  };
  ta_Rect rect = ta_rect(0, 300, 160, 28);
  int chosen = -1;
  int res;

  /* Open with the pointer. */
  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 20, 314);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_mousedown(ctx, 20, 314, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_mouseup(ctx, 20, 314, TA_MOUSE_LEFT);
  assert(ctx->ui_popup_owner == 501);
  assert(ctx->ui_menu_active == 0);

  /* "d" jumps to the first row starting with d (Duplicate) without
  ** committing. */
  ta_input_text(ctx, "d");
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  assert(ctx->ui_menu_active == 1);
  assert(chosen == -1);
  assert(ctx->ui_popup_owner == 501);

  /* Extending the prefix to "del" refines the match to Delete. */
  ta_input_text(ctx, "el");
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  assert(ctx->ui_menu_active == 2);
  assert(chosen == -1);

  /* Enter commits the active row. */
  ta_input_keydown(ctx, TA_KEY_RETURN);
  begin(ctx);
  res = ta_ui_menu(ctx, ui, rect, "Actions", items, 3, &chosen, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(res == 1);
  assert(chosen == 30);
  assert(ctx->ui_popup_owner == 0);
}

static void test_menu_scroll(ta_Context *ctx, const ta_Ui *ui) {
  ta_UiMenuItem items[30];
  memset(items, 0, sizeof(items));
  ta_Rect rect = ta_rect(100, 300, 160, 28);
  const ta_UiTheme *theme = ui->theme;
  int rows = (600 - theme->pad_y * 2) / theme->control_sm;
  int height;
  int chosen = -1;
  int res;
  int i;

  for (i = 0; i < 30; i++) {
    items[i].label = "Action placeholder";
    items[i].value = i * 10;
  }  if (rows > 30) { rows = 30; }
  height = rows * theme->control_sm + theme->pad_y * 2;
  ta_set_screen_bounds(ctx, ta_rect(0, 0, 800, 600));

  /* Open with the pointer. */
  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 120, 314);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 30, &chosen, 501);
  end(ctx);
  ta_input_mousedown(ctx, 120, 314, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 30, &chosen, 501);
  end(ctx);
  ta_input_mouseup(ctx, 120, 314, TA_MOUSE_LEFT);
  assert(ctx->ui_popup_owner == 501);
  {
    ta_Rect popup = menu_popup_container_rect(ctx, 501);
    assert(popup.h == height);
    assert(popup.y + popup.h <= 600);
  }
  assert(ctx->ui_menu_scroll == 0);

  /* End scrolls the window to the last row; Home returns to the top. */
  ta_input_keydown(ctx, TA_KEY_END);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 30, &chosen, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_END);
  assert(ctx->ui_menu_active == 29);
  assert(ctx->ui_menu_scroll == 30 - rows);

  ta_input_keydown(ctx, TA_KEY_HOME);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", items, 30, &chosen, 501);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_HOME);
  assert(ctx->ui_menu_scroll == 0);

  /* Stepping down past the window advances it by one row. */
  for (i = 0; i < rows; i++) {
    ta_input_keydown(ctx, TA_KEY_DOWN);
    begin(ctx);
    ta_ui_menu(ctx, ui, rect, "Actions", items, 30, &chosen, 501);
    end(ctx);
    ta_input_keyup(ctx, TA_KEY_DOWN);
  }
  assert(ctx->ui_menu_active == rows);
  assert(ctx->ui_menu_scroll == 1);

  /* The first visible row is `scroll`, and committing it returns its value. */
  {
    ta_Rect popup = menu_popup_container_rect(ctx, 501);
    int x = popup.x + theme->pad_x + 8;
    int y = popup.y + theme->pad_y + theme->control_sm / 2;
    ta_input_mousemove(ctx, x, y);
    begin(ctx);
    ta_ui_menu(ctx, ui, rect, "Actions", items, 30, &chosen, 501);
    end(ctx);
    ta_input_mousedown(ctx, x, y, TA_MOUSE_LEFT);
    begin(ctx);
    ta_ui_menu(ctx, ui, rect, "Actions", items, 30, &chosen, 501);
    end(ctx);
    ta_input_mouseup(ctx, x, y, TA_MOUSE_LEFT);
    begin(ctx);
    res = ta_ui_menu(ctx, ui, rect, "Actions", items, 30, &chosen, 501);
    end(ctx);
  }
  assert(res == 1);
  assert(chosen == 10);
  assert(ctx->ui_popup_owner == 0);

  ta_set_screen_bounds(ctx, ta_rect(0, 0, 0, 0));
}

static void test_menu_submenu(ta_Context *ctx, const ta_Ui *ui) {
  ta_UiMenuItem children[2] = {
    { "Open", 100, NULL, 0 },
    { "Save", 200, NULL, 0 }
  };
  ta_UiMenuItem root[3] = {
    { "File", 1, children, 2 },
    { "Edit", 2, NULL, 0 },
    { "View", 3, NULL, 0 }
  };
  const ta_UiTheme *theme = ui->theme;
  const int root_width = 160;
  ta_Rect rect = ta_rect(100, 100, root_width, 28);
  int chosen = -1;
  int res = 0;
  ta_Rect popup;
  int root_height = 3 * theme->control_sm + theme->pad_y * 2;

  ta_set_screen_bounds(ctx, ta_rect(0, 0, 800, 600));
  ta_set_focus(ctx, 0);

  /* Open with the pointer. */
  ta_input_mousemove(ctx, 120, 114);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);
  ta_input_mousedown(ctx, 120, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);
  ta_input_mouseup(ctx, 120, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);
  assert(ctx->ui_popup_owner == 601);
  assert(ctx->ui_menu_levels == 1);
  popup = menu_popup_container_rect(ctx, 601);
  assert(popup.h == root_height);

  /* Hovering a row with children opens its submenu instead of committing. */
  {
    int x = popup.x + theme->pad_x + 8;
    int y = popup.y + theme->pad_y + theme->control_sm / 2;
    ta_input_mousemove(ctx, x, y);
    begin(ctx);
    ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
    end(ctx);
    /* The hover root follows the pointer one frame later. */
    begin(ctx);
    ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
    end(ctx);
  }
  assert(ctx->ui_popup_owner == 601);
  assert(ctx->ui_menu_levels == 2);
  assert(ctx->ui_menu_path[0] == 0);
  assert(ctx->ui_menu_active == 0);
  assert(chosen == -1);

  /* One more frame lays out the union of both panels. */
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);

  /* The submenu sits beside the root panel, inside the viewport. */
  popup = menu_popup_container_rect(ctx, 601);
  assert(popup.x >= 0 && popup.x + popup.w <= 800);
  assert(popup.w > root_width);

  /* Clicking a submenu row commits its value and closes the menu. */
  {
    int submenu_y = popup.y + theme->pad_y;
    int x = popup.x + root_width + 2 + theme->pad_x + 4;
    int y = submenu_y + theme->pad_y + theme->control_sm +
      theme->control_sm / 2;
    ta_input_mousemove(ctx, x, y);
    begin(ctx);
    ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
    end(ctx);
    ta_input_mousedown(ctx, x, y, TA_MOUSE_LEFT);
    begin(ctx);
    ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
    end(ctx);
    ta_input_mouseup(ctx, x, y, TA_MOUSE_LEFT);
    begin(ctx);
    res = ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
    end(ctx);
  }
  assert(res == 1);
  assert(chosen == 200);
  assert(ctx->ui_popup_owner == 0);

  /* Reopen by clicking the opener, then drive the submenu from keys. */
  ta_input_mousemove(ctx, 120, 114);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);
  ta_input_mousedown(ctx, 120, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);
  ta_input_mouseup(ctx, 120, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);
  assert(ctx->ui_popup_owner == 601);
  assert(ctx->ui_menu_levels == 1);

  ta_input_keydown(ctx, TA_KEY_RIGHT);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RIGHT);
  assert(ctx->ui_menu_levels == 2);

  /* Escape unwinds one level and leaves the root menu open. */
  ta_input_keydown(ctx, TA_KEY_ESCAPE);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_ESCAPE);
  assert(ctx->ui_popup_owner == 601);
  assert(ctx->ui_menu_levels == 1);
  assert(ctx->ui_menu_active == 0);

  /* A second Escape closes the menu. */
  ta_input_keydown(ctx, TA_KEY_ESCAPE);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_ESCAPE);
  assert(ctx->ui_popup_owner == 0);

  /* Hovering a leaf row in the parent panel closes the submenu. */
  ta_input_mousemove(ctx, 120, 114);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);
  ta_input_mousedown(ctx, 120, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);
  ta_input_mouseup(ctx, 120, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);
  assert(ctx->ui_popup_owner == 601);
  popup = menu_popup_container_rect(ctx, 601);
  {
    int x = popup.x + theme->pad_x + 8;
    int y = popup.y + theme->pad_y + theme->control_sm / 2;
    ta_input_mousemove(ctx, x, y);
    begin(ctx);
    ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
    end(ctx);
    begin(ctx);
    ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
    end(ctx);
  }
  assert(ctx->ui_menu_levels == 2);
  {
    int x = popup.x + theme->pad_x + 8;
    int y = popup.y + theme->pad_y + theme->control_sm +
      theme->control_sm / 2;
    ta_input_mousemove(ctx, x, y);
    begin(ctx);
    ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
    end(ctx);
    begin(ctx);
    ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
    end(ctx);
  }
  assert(ctx->ui_menu_levels == 1);
  assert(ctx->ui_menu_active == 1);

  /* Close by clicking the opener. */
  ta_input_mousedown(ctx, 120, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);
  ta_input_mouseup(ctx, 120, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_menu(ctx, ui, rect, "Actions", root, 3, &chosen, 601);
  end(ctx);
  assert(ctx->ui_popup_owner == 0);

  /* Nesting stops at TA_MENU_DEPTH instead of overrunning its arrays. */
  {
    ta_UiMenuItem level4[1] = { { "Level 5", 500, NULL, 0 } };
    ta_UiMenuItem level3[1] = { { "Level 4", 400, level4, 1 } };
    ta_UiMenuItem level2[1] = { { "Level 3", 300, level3, 1 } };
    ta_UiMenuItem level1[1] = { { "Level 2", 200, level2, 1 } };
    ta_UiMenuItem level0[1] = { { "Level 1", 100, level1, 1 } };
    int depth;
    ta_input_mousemove(ctx, 120, 114);
    begin(ctx);
    ta_ui_menu(ctx, ui, rect, "Deep", level0, 1, &chosen, 602);
    end(ctx);
    ta_input_mousedown(ctx, 120, 114, TA_MOUSE_LEFT);
    begin(ctx);
    ta_ui_menu(ctx, ui, rect, "Deep", level0, 1, &chosen, 602);
    end(ctx);
    ta_input_mouseup(ctx, 120, 114, TA_MOUSE_LEFT);
    begin(ctx);
    ta_ui_menu(ctx, ui, rect, "Deep", level0, 1, &chosen, 602);
    end(ctx);
    assert(ctx->ui_popup_owner == 602);
    for (depth = 0; depth < TA_MENU_DEPTH; depth++) {
      ta_input_keydown(ctx, TA_KEY_RIGHT);
      begin(ctx);
      ta_ui_menu(ctx, ui, rect, "Deep", level0, 1, &chosen, 602);
      end(ctx);
      ta_input_keyup(ctx, TA_KEY_RIGHT);
      assert(ctx->ui_menu_levels <= TA_MENU_DEPTH);
    }
    assert(ctx->ui_menu_levels == TA_MENU_DEPTH);
    for (depth = 0; depth < TA_MENU_DEPTH; depth++) {
      ta_input_keydown(ctx, TA_KEY_ESCAPE);
      begin(ctx);
      ta_ui_menu(ctx, ui, rect, "Deep", level0, 1, &chosen, 602);
      end(ctx);
      ta_input_keyup(ctx, TA_KEY_ESCAPE);
    }
    assert(ctx->ui_popup_owner == 0);
  }

  ta_set_screen_bounds(ctx, ta_rect(0, 0, 0, 0));
}

static void test_tooltip(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect target = ta_rect(100, 100, 80, 24);
  ta_Id id = 601;

  ta_set_focus(ctx, 0);
  ctx->hover = 0;
  ta_set_time(ctx, 1.0);
  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  ta_ui_tooltip(ctx, ui, target, "Blend mode", id, 0.5);
  end(ctx);
  assert(ctx->display_count == 0);
  assert(ctx->ui_tooltip_id == 0);

  /* The hover clock starts on the first rested frame. */
  ta_input_mousemove(ctx, 120, 110);
  ta_set_time(ctx, 1.0);
  begin(ctx);
  ta_ui_tooltip(ctx, ui, target, "Blend mode", id, 0.5);
  end(ctx);
  assert(ctx->display_count == 0);
  assert(ctx->ui_tooltip_id == id);

  ta_set_time(ctx, 1.2);
  begin(ctx);
  ta_ui_tooltip(ctx, ui, target, "Blend mode", id, 0.5);
  end(ctx);
  assert(ctx->display_count == 0);

  /* After the delay the tooltip is a non-interactive overlay root. */
  ta_set_time(ctx, 1.6);
  begin(ctx);
  ta_ui_tooltip(ctx, ui, target, "Blend mode", id, 0.5);
  end(ctx);
  assert(ctx->display_count > 0);
  assert(ctx->root_list.idx == 1);
  assert(ctx->ui_tooltip_id == id);
  assert(ctx->ui_popup_owner == 0);
  assert(ctx->popup_modal == 0);
  assert(ctx->next_hover_root == NULL);
  assert(ctx->focus == 0);
  assert(ctx->focus_order_count == 0);
  assert(ctx->hover == 0);

  /* Leaving hides it and resets the delay. */
  ta_input_mousemove(ctx, 500, 500);
  ta_set_time(ctx, 1.7);
  begin(ctx);
  ta_ui_tooltip(ctx, ui, target, "Blend mode", id, 0.5);
  end(ctx);
  assert(ctx->display_count == 0);
  assert(ctx->ui_tooltip_id == 0);

  /* Input hides a visible tooltip and restarts the delay. */
  ta_input_mousemove(ctx, 120, 110);
  ta_set_time(ctx, 2.0);
  begin(ctx);
  ta_ui_tooltip(ctx, ui, target, "Blend mode", id, 0.5);
  end(ctx);
  ta_set_time(ctx, 2.6);
  begin(ctx);
  ta_ui_tooltip(ctx, ui, target, "Blend mode", id, 0.5);
  end(ctx);
  assert(ctx->display_count > 0);

  ta_input_keydown(ctx, TA_KEY_SHIFT);
  ta_set_time(ctx, 2.7);
  begin(ctx);
  ta_ui_tooltip(ctx, ui, target, "Blend mode", id, 0.5);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_SHIFT);
  assert(ctx->display_count == 0);
  assert(ctx->ui_tooltip_id == 0);

  ta_set_time(ctx, 2.8);
  begin(ctx);
  ta_ui_tooltip(ctx, ui, target, "Blend mode", id, 0.5);
  end(ctx);
  assert(ctx->display_count == 0);
  assert(ctx->ui_tooltip_id == 0);

  /* The key release itself is input; the delay restarts after it. */
  ta_set_time(ctx, 2.9);
  begin(ctx);
  ta_ui_tooltip(ctx, ui, target, "Blend mode", id, 0.5);
  end(ctx);
  assert(ctx->display_count == 0);
  assert(ctx->ui_tooltip_id == id);
  ta_set_time(ctx, 3.5);
  begin(ctx);
  ta_ui_tooltip(ctx, ui, target, "Blend mode", id, 0.5);
  end(ctx);
  assert(ctx->display_count > 0);

  /* Typed text is input too, even when no key bit is set. */
  ta_input_text(ctx, "x");
  ta_set_time(ctx, 3.6);
  begin(ctx);
  ta_ui_tooltip(ctx, ui, target, "Blend mode", id, 0.5);
  end(ctx);
  assert(ctx->display_count == 0);
  assert(ctx->ui_tooltip_id == 0);
}


static void test_icon_dispatch(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(4, 4, 14, 14);
  icon_count = 0;
  last_icon = 0;
  last_icon_rect = ta_rect(0, 0, 0, 0);
  begin(ctx);
  ta_ui_icon(ctx, ui, 1234, rect, ta_color(255, 0, 0, 255));
  end(ctx);
  assert(icon_count == 1);
  assert(last_icon == 1234);
  assert(last_icon_rect.x == 4 && last_icon_rect.w == 14);
}

static int interactive_state;
static int interactive_draws;

static void interactive_draw(void *user, ta_Context *ctx, const ta_Ui *ui,
  ta_Rect rect, int state)
{
  (void) user;
  (void) ctx;
  (void) ui;
  (void) rect;
  interactive_state = state;
  interactive_draws++;
}

static void test_button_extensions(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 40, 24, 24);
  ta_UiButtonDesc desc;
  const ta_AccessibilityNode *node;
  int result;

  memset(&desc, 0, sizeof(desc));
  desc.label = "Visible";
  desc.accessible_label = "Descriptive name";
  desc.id = 910;
  desc.flags = TA_UI_SELECTED;
  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  node = ta_accessibility_find_node(ctx, 910);
  assert(node && strcmp(node->label, "Descriptive name") == 0);
  assert(node->is_selected && node->is_checked);

  desc.flags = TA_UI_CHECKED;
  begin(ctx);
  ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  node = ta_accessibility_find_node(ctx, 910);
  assert(node && node->is_checked && !node->is_selected);

  /* Icon button with an accessible label. */
  begin(ctx);
  result = ta_ui_icon_button_ex(ctx, ui, rect, 77, TA_UI_BUTTON_GHOST, 0,
    911, "Icon action");
  end(ctx);
  assert(result == 0);
  node = ta_accessibility_find_node(ctx, 911);
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_BUTTON);
  assert(strcmp(node->label, "Icon action") == 0);
  assert(!node->is_disabled);

  ta_set_focus(ctx, 911);
  ta_input_keydown(ctx, TA_KEY_RETURN);
  begin(ctx);
  result = ta_ui_icon_button_ex(ctx, ui, rect, 77, TA_UI_BUTTON_GHOST, 0,
    911, "Icon action");
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(result & TA_RES_ACTIVE);

  /* Brand variants share the same input and accessibility contract. */
  memset(&desc, 0, sizeof(desc));
  desc.label = "Create";
  desc.id = 913;
  desc.variant = TA_UI_BUTTON_BRAND;
  begin(ctx);
  result = ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  assert(result == 0);
  node = ta_accessibility_find_node(ctx, 913);
  assert(node && strcmp(node->label, "Create") == 0);
  desc.variant = TA_UI_BUTTON_BRAND_SOFT;
  desc.id = 914;
  begin(ctx);
  ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  node = ta_accessibility_find_node(ctx, 914);
  assert(node && strcmp(node->label, "Create") == 0);

  /* Explicit icon size overrides the theme default. */
  memset(&desc, 0, sizeof(desc));
  desc.icon = 77;
  desc.id = 915;
  desc.icon_size = 10;
  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  ta_ui_button(ctx, ui, rect, &desc);
  end(ctx);
  assert(last_icon_rect.w == 10 && last_icon_rect.h == 10);

  /* Disabled buttons are not focusable and drop stale focus. */
  ta_set_focus(ctx, 912);
  begin(ctx);
  result = ta_ui_icon_button_ex(ctx, ui, rect, 77, TA_UI_BUTTON_GHOST,
    TA_UI_DISABLED, 912, "Disabled");
  end(ctx);
  assert(result == 0);
  assert(ctx->focus == 0);
  node = ta_accessibility_find_node(ctx, 912);
  assert(node && node->is_disabled);
}

static void test_interactive_control(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 120, 120, 80);
  const ta_AccessibilityNode *node;
  int result;

  interactive_state = 0;
  interactive_draws = 0;
  ta_input_mousemove(ctx, 500, 500);
  ta_set_focus(ctx, 0);
  begin(ctx);
  result = ta_ui_interactive(ctx, ui, rect, 950, "Card", "detail", 1, 0,
    8.0f, interactive_draw, NULL);
  end(ctx);
  assert(result == 0);
  assert(interactive_draws == 1);
  assert((interactive_state & TA_UI_STATE_SELECTED) != 0);
  node = ta_accessibility_find_node(ctx, 950);
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_BUTTON);
  assert(strcmp(node->label, "Card") == 0);
  assert(strcmp(node->value, "detail") == 0);
  assert(node->is_selected && node->is_checked);

  /* Pointer press and release on the same target activates. */
  ta_input_mousemove(ctx, 60, 160);
  begin(ctx);
  ta_ui_interactive(ctx, ui, rect, 950, "Card", "detail", 0, 0, 8.0f,
    interactive_draw, NULL);
  end(ctx);
  assert((interactive_state & TA_UI_STATE_HOVERED) != 0);
  ta_input_mousedown(ctx, 60, 160, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_interactive(ctx, ui, rect, 950, "Card", "detail", 0, 0, 8.0f,
    interactive_draw, NULL);
  end(ctx);
  assert((interactive_state & TA_UI_STATE_PRESSED) != 0);
  ta_input_mouseup(ctx, 60, 160, TA_MOUSE_LEFT);
  begin(ctx);
  result = ta_ui_interactive(ctx, ui, rect, 950, "Card", "detail", 0, 0,
    8.0f, interactive_draw, NULL);
  end(ctx);
  assert(result & TA_RES_ACTIVE);

  /* Keyboard and accessibility actions activate the same target. */
  ta_set_focus(ctx, 950);
  ta_input_mousemove(ctx, 500, 500);
  ta_input_keydown(ctx, TA_KEY_RETURN);
  begin(ctx);
  result = ta_ui_interactive(ctx, ui, rect, 950, "Card", "detail", 0, 0,
    8.0f, interactive_draw, NULL);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(result & TA_RES_ACTIVE);
  ta_input_keydown(ctx, TA_KEY_SPACE);
  ta_input_keyup(ctx, TA_KEY_SPACE);
  begin(ctx);
  result = ta_ui_interactive(ctx, ui, rect, 950, "Card", "detail", 0, 0,
    8.0f, interactive_draw, NULL);
  end(ctx);
  assert(result & TA_RES_ACTIVE);
  ta_accessibility_request_press(ctx, 950);
  begin(ctx);
  result = ta_ui_interactive(ctx, ui, rect, 950, "Card", "detail", 0, 0,
    8.0f, interactive_draw, NULL);
  end(ctx);
  assert(result & TA_RES_ACTIVE);

  /* Disabled targets clear focus and ignore input. */
  ta_set_focus(ctx, 950);
  begin(ctx);
  result = ta_ui_interactive(ctx, ui, rect, 950, "Card", "detail", 0,
    TA_UI_DISABLED, 8.0f, interactive_draw, NULL);
  end(ctx);
  assert(result == 0);
  assert(ctx->focus == 0);
  assert((interactive_state & TA_UI_STATE_DISABLED) != 0);
  node = ta_accessibility_find_node(ctx, 950);
  assert(node && node->is_disabled);
}

static void test_section_header_options(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(10, 80, 200, 28);
  ta_UiSectionHeaderOptions options;
  int open = 1;
  int changed;
  memset(&options, 0, sizeof(options));
  options.font = &font_marker;
  options.open_icon = 2001;
  options.closed_icon = 2002;
  options.hover_bleed = 6;
  options.label_always_bright = 1;
  options.icon_inset = 10;
  options.icon_size = 12;
  icon_count = 0;
  ta_input_mousemove(ctx, 50, 94);
  begin(ctx);
  changed = ta_ui_section_header_ex(ctx, ui, rect, "Section", &open, 920,
    &options);
  end(ctx);
  assert(changed == 0);
  assert(last_icon == 2001);
  ta_input_mousedown(ctx, 50, 94, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_section_header_ex(ctx, ui, rect, "Section", &open, 920, &options);
  end(ctx);
  ta_input_mouseup(ctx, 50, 94, TA_MOUSE_LEFT);
  begin(ctx);
  changed = ta_ui_section_header_ex(ctx, ui, rect, "Section", &open, 920,
    &options);
  end(ctx);
  assert(changed == 1 && open == 0);
  begin(ctx);
  ta_ui_section_header_ex(ctx, ui, rect, "Section", &open, 920, &options);
  end(ctx);
  assert(last_icon == 2002);
}

static void test_number_property_row(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 240, 200, 28);
  ta_UiNumberInputConfig config;
  char buffer[32] = "";
  float value = 12.0f;
  const ta_AccessibilityNode *node;
  int res;

  memset(&config, 0, sizeof(config));
  config.minimum = 0.0f;
  config.maximum = 600.0f;
  config.step = 1.0f;
  config.precision = 0;
  config.decimal_separator = '.';
  config.label = "Width";
  config.suffix = "%";

  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 500, 500);
  frame_number(ctx, ui, rect, &value, &config, buffer, sizeof(buffer), 960);
  assert(strcmp(buffer, "12") == 0);
  node = ta_accessibility_find_node(ctx, 960);
  assert(node && strcmp(node->label, "Width") == 0);
  assert(node->has_numeric_value && node->numeric_value == 12.0f);
  assert(node->numeric_maximum == 600.0f);

  /* Scrubbing over the label strip changes the value. */
  ta_input_mousemove(ctx, rect.x + 8, rect.y + rect.h / 2);
  frame_number(ctx, ui, rect, &value, &config, buffer, sizeof(buffer), 960);
  ta_input_mousedown(ctx, rect.x + 8, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &value, &config, buffer, sizeof(buffer), 960);
  ta_input_mousemove(ctx, rect.x + 16, rect.y + rect.h / 2);
  res = frame_number(ctx, ui, rect, &value, &config, buffer, sizeof(buffer),
    960);
  assert(res & TA_RES_CHANGE);
  assert(fabsf(value - 20.0f) < 0.001f);
  ta_input_mouseup(ctx, rect.x + 16, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &value, &config, buffer, sizeof(buffer), 960);

  /* Accessibility label and numeric range survive editing. */
  ta_input_mousemove(ctx, rect.x + 150, rect.y + rect.h / 2);
  frame_number(ctx, ui, rect, &value, &config, buffer, sizeof(buffer), 960);
  ta_input_mousedown(ctx, rect.x + 150, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  res = frame_number(ctx, ui, rect, &value, &config, buffer, sizeof(buffer),
    960);
  ta_input_mouseup(ctx, rect.x + 150, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &value, &config, buffer, sizeof(buffer), 960);
  assert(ctx->focus == 960);
  node = ta_accessibility_find_node(ctx, 960);
  assert(node && strcmp(node->label, "Width") == 0);
  assert(node->has_numeric_value);
  ta_input_keydown(ctx, TA_KEY_SELECT_ALL);
  frame_number(ctx, ui, rect, &value, &config, buffer, sizeof(buffer), 960);
  ta_input_keyup(ctx, TA_KEY_SELECT_ALL);
  ta_input_text(ctx, "33");
  res = frame_number(ctx, ui, rect, &value, &config, buffer, sizeof(buffer),
    960);
  assert(res & TA_RES_CHANGE);
  assert(fabsf(value - 33.0f) < 0.001f);
  node = ta_accessibility_find_node(ctx, 960);
  assert(node && strcmp(node->label, "Width") == 0);
  ta_input_keydown(ctx, TA_KEY_RETURN);
  res = frame_number(ctx, ui, rect, &value, &config, buffer, sizeof(buffer),
    960);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(res & TA_RES_SUBMIT);
  assert(strcmp(buffer, "33") == 0);
  assert(ctx->focus == 0);
}

static void test_color_input_keyboard(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 200, 200, 28);
  char hex[10] = "#FFFFFF";
  int changed;
  ta_set_focus(ctx, 970);
  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 970);
  end(ctx);
  ta_input_keydown(ctx, TA_KEY_RETURN);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 970);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(ctx->ui_popup_owner == 970);

  /* Arrow keys move the active swatch; Enter commits it. */
  ta_input_keydown(ctx, TA_KEY_RIGHT);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 970);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RIGHT);
  assert(ctx->ui_color_active == 1);
  ta_input_keydown(ctx, TA_KEY_RETURN);
  begin(ctx);
  changed = ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 970);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(changed == 1);
  assert(strcmp(hex, "#000000") == 0);
  assert(ctx->ui_popup_owner == 0);

  /* Escape closes without changing the value. */
  ta_set_focus(ctx, 970);
  ta_input_keydown(ctx, TA_KEY_RETURN);
  begin(ctx);
  ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 970);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(ctx->ui_popup_owner == 970);
  ta_input_keydown(ctx, TA_KEY_ESCAPE);
  begin(ctx);
  changed = ta_ui_color_input(ctx, ui, rect, "Color", hex, sizeof(hex), 970);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_ESCAPE);
  assert(changed == 0);
  assert(strcmp(hex, "#000000") == 0);
  assert(ctx->ui_popup_owner == 0);
}

static void test_number_finalize_and_queue(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 240, 200, 28);
  ta_UiNumberInputConfig config;
  char buffer[32] = "";
  float number = 5.0f;
  int res;

  memset(&config, 0, sizeof(config));
  config.minimum = 0.0f;
  config.maximum = 100.0f;
  config.step = 1.0f;
  config.precision = 1;
  config.decimal_separator = '.';

  /* Click the value area, type more decimals than configured, then commit
  ** with Enter: the model rounds half away to the configured precision. */
  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, rect.x + 120, rect.y + rect.h / 2);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 1301);
  ta_input_mousedown(ctx, rect.x + 120, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 1301);
  ta_input_mouseup(ctx, rect.x + 120, rect.y + rect.h / 2, TA_MOUSE_LEFT);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 1301);
  ta_input_keydown(ctx, TA_KEY_SELECT_ALL);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 1301);
  ta_input_keyup(ctx, TA_KEY_SELECT_ALL);
  ta_input_text(ctx, "1.26");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 1301);
  assert(strcmp(buffer, "1.26") == 0);
  ta_input_keydown(ctx, TA_KEY_RETURN);
  res = frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer),
    1301);
  ta_input_keyup(ctx, TA_KEY_RETURN);
  assert(res & TA_RES_SUBMIT);
  assert(fabsf(number - 1.3f) < 0.001f);
  assert(strcmp(buffer, "1.3") == 0);
  assert(ctx->focus == 0);

  /* A blur caused by a control drawn earlier in the frame still finalizes
  ** and formats the number field when it runs later in that frame. */
  ta_set_focus(ctx, 1301);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 1301);
  ta_input_keydown(ctx, TA_KEY_SELECT_ALL);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 1301);
  ta_input_keyup(ctx, TA_KEY_SELECT_ALL);
  ta_input_text(ctx, "2.34");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 1301);
  assert(strcmp(buffer, "2.34") == 0);
  ta_input_mousemove(ctx, 500, 300);
  ta_input_mousedown(ctx, 500, 300, TA_MOUSE_LEFT);
  begin(ctx);
  ta_update_control(ctx, 1399, ta_rect(480, 280, 60, 40), TA_OPT_FOCUSABLE);
  res = ta_ui_number_input_ex(ctx, ui, rect, &number, &config, buffer,
    sizeof(buffer), 1301);
  end(ctx);
  assert((res & TA_RES_SUBMIT) == 0);
  assert(fabsf(number - 2.3f) < 0.001f);
  assert(strcmp(buffer, "2.3") == 0);
  ta_input_mouseup(ctx, 500, 300, TA_MOUSE_LEFT);
  begin(ctx);
  ta_end(ctx);

  /* Typing and stepping in the same frame run in arrival order. */
  number = 10.0f;
  ta_set_focus(ctx, 1301);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 1301);
  ta_input_text(ctx, "5");
  ta_input_keydown(ctx, TA_KEY_UP);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 1301);
  ta_input_keyup(ctx, TA_KEY_UP);
  assert(fabsf(number - 6.0f) < 0.001f);
  assert(strcmp(buffer, "6.0") == 0);

  /* Accessibility SetValue validates and finalizes; garbage leaves the
  ** buffer and model untouched, a valid value clamps and rounds. */
  ta_accessibility_request_set_value(ctx, 1301, "abc");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 1301);
  assert(fabsf(number - 6.0f) < 0.001f);
  assert(strcmp(buffer, "6.0") == 0);
  ta_accessibility_request_set_value(ctx, 1301, "1.26");
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 1301);
  assert(fabsf(number - 1.3f) < 0.001f);
  assert(strcmp(buffer, "1.3") == 0);
  assert(ctx->focus == 1301);

  /* Inverted bounds collapse and invalid precision is clamped instead of
  ** letting non-finite or negative values leak into the model. */
  config.minimum = 50.0f;
  config.maximum = 10.0f;
  config.precision = -3;
  number = 100.0f;
  ta_set_focus(ctx, 0);
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 1301);
  assert(number == 50.0f);
  assert(strcmp(buffer, "50") == 0);
  config.minimum = 0.0f;
  config.maximum = 100.0f;
  config.precision = 1;
  number = INFINITY;
  frame_number(ctx, ui, rect, &number, &config, buffer, sizeof(buffer), 1301);
  assert(fabsf(number - 0.0f) < 0.001f);
  assert(strcmp(buffer, "0.0") == 0);
}

static ta_ToggleMotionState *find_toggle_motion(ta_Context *ctx,
  const void *key)
{
  int index;
  for (index = 0; index < ctx->toggle_motion_count; index++) {
    if (ctx->toggle_motions[index].key == key) {
      return &ctx->toggle_motions[index];
    }
  }
  return NULL;
}

static void test_toggle_group_motion(ta_Context *ctx, const ta_Ui *ui) {
  static int selected;
  const char *const labels[3] = { "Left", "Center", "Right" };
  ta_Rect rect = ta_rect(0, 160, 200, 28);
  ta_ToggleMotionState *state;
  ta_Rect start;
  int mid_x;
  int end_x;

  selected = 0;
  ta_set_time(ctx, 3.0);
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 1501);
  end(ctx);
  state = find_toggle_motion(ctx, &selected);
  assert(state && state->to_index == 0);
  start = state->current_rect;

  selected = 1;
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 1501);
  end(ctx);
  assert(state->to_index == 1);
  assert(state->current_rect.x == start.x);
  assert(ta_needs_frame(ctx));

  ta_set_time(ctx, 3.09);
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 1501);
  end(ctx);
  mid_x = state->current_rect.x;
  assert(mid_x > start.x);

  ta_set_time(ctx, 3.2);
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 1501);
  end(ctx);
  end_x = state->current_rect.x;
  assert(end_x > mid_x);
  assert(!ta_needs_frame(ctx));

  /* Reduced motion snaps the pill to the new segment without requesting
  ** another frame. */
  selected = 2;
  ta_set_time(ctx, 3.3);
  ta_set_reduced_motion(ctx, 1);
  begin(ctx);
  ta_ui_toggle_group(ctx, ui, rect, "Align", labels, 3, &selected, 1501);
  end(ctx);
  assert(state->to_index == 2);
  assert(state->current_rect.x > end_x);
  assert(!ta_needs_frame(ctx));
  ta_set_reduced_motion(ctx, 0);
  ta_set_time(ctx, 0.0);
}

static const ta_AccessibilityNode *find_label_node(ta_Context *ctx,
  const char *label)
{
  int index;
  for (index = 0; index < ta_accessibility_node_count(ctx); index++) {
    const ta_AccessibilityNode *node = ta_accessibility_node_at(ctx, index);
    if (node && strcmp(node->label, label) == 0) { return node; }
  }
  return NULL;
}

static void test_disabled_controls(ta_Context *ctx, const ta_Ui *ui) {
  ta_Rect rect = ta_rect(0, 100, 200, 28);
  const char *const options[3] = { "One", "Two", "Three" };
  const char *const labels[3] = { "Left", "Center", "Right" };
  const ta_AccessibilityNode *node;
  ta_UiSliderConfig slider_config;
  ta_UiSelectConfig select_config;
  ta_UiToggleGroupConfig group_config;
  float value = 50.0f;
  int selected = 0;
  int res;

  /* Disabled legacy slider: no pointer, keyboard or accessibility changes. */
  memset(&slider_config, 0, sizeof(slider_config));
  slider_config.minimum = 0.0f;
  slider_config.maximum = 100.0f;
  slider_config.step = 10.0f;
  slider_config.flags = TA_UI_SLIDER_DISABLED;
  ta_input_mousemove(ctx, 100, 114);
  begin(ctx);
  res = ta_ui_slider_flags(ctx, ui, rect, "Scale", &value, 0.0f, 100.0f,
    "%", 0, TA_UI_SLIDER_DISABLED);
  end(ctx);
  assert(res == 0);
  ta_input_mousedown(ctx, 100, 114, TA_MOUSE_LEFT);
  begin(ctx);
  res = ta_ui_slider_flags(ctx, ui, rect, "Scale", &value, 0.0f, 100.0f,
    "%", 0, TA_UI_SLIDER_DISABLED);
  end(ctx);
  ta_input_mouseup(ctx, 100, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_slider_flags(ctx, ui, rect, "Scale", &value, 0.0f, 100.0f,
    "%", 0, TA_UI_SLIDER_DISABLED);
  end(ctx);
  assert(value == 50.0f);
  assert(ctx->focus != ta_get_id(ctx, &value, (int) sizeof(value)));
  ta_accessibility_request_increment(ctx, 1720);
  begin(ctx);
  ta_ui_slider_ex(ctx, ui, rect, "Scale", &value, &slider_config, 1720);
  end(ctx);
  assert(value == 50.0f);
  node = ta_accessibility_find_node(ctx, 1720);
  assert(node && node->is_disabled);

  /* Disabled select: cannot open or react to actions, publishes description. */
  memset(&select_config, 0, sizeof(select_config));
  select_config.label = "Type";
  select_config.description = "Shape type";
  select_config.flags = TA_UI_DISABLED;
  ta_input_mousemove(ctx, 100, 114);
  begin(ctx);
  ta_ui_select_ex(ctx, ui, rect, options, 3, &selected, 1721, &select_config);
  end(ctx);
  ta_input_mousedown(ctx, 100, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_select_ex(ctx, ui, rect, options, 3, &selected, 1721, &select_config);
  end(ctx);
  ta_input_mouseup(ctx, 100, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_select_ex(ctx, ui, rect, options, 3, &selected, 1721, &select_config);
  end(ctx);
  assert(ctx->ui_popup_owner == 0);
  ta_accessibility_request_set_value(ctx, 1721, "Three");
  begin(ctx);
  ta_ui_select_ex(ctx, ui, rect, options, 3, &selected, 1721, &select_config);
  end(ctx);
  assert(selected == 0);
  node = ta_accessibility_find_node(ctx, 1721);
  assert(node && node->is_disabled);
  assert(strcmp(node->description, "Shape type") == 0);

  /* Toggle group skips disabled segments in pointer and keyboard navigation. */
  memset(&group_config, 0, sizeof(group_config));
  group_config.label = "Align";
  group_config.disabled_segments = 1u << 1;
  ta_input_mousemove(ctx, 120, 114);
  begin(ctx);
  ta_ui_toggle_group_ex(ctx, ui, rect, labels, 3, &selected, 1722,
    &group_config);
  end(ctx);
  ta_input_mousedown(ctx, 120, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_toggle_group_ex(ctx, ui, rect, labels, 3, &selected, 1722,
    &group_config);
  end(ctx);
  ta_input_mouseup(ctx, 120, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_toggle_group_ex(ctx, ui, rect, labels, 3, &selected, 1722,
    &group_config);
  end(ctx);
  assert(selected == 0);
  node = find_label_node(ctx, "Center");
  assert(node && node->is_disabled);
  /* Focus the first segment, then Right skips Center and lands on Right. */
  ta_input_mousemove(ctx, 70, 114);
  begin(ctx);
  ta_ui_toggle_group_ex(ctx, ui, rect, labels, 3, &selected, 1722,
    &group_config);
  end(ctx);
  ta_input_mousedown(ctx, 70, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_toggle_group_ex(ctx, ui, rect, labels, 3, &selected, 1722,
    &group_config);
  end(ctx);
  ta_input_mouseup(ctx, 70, 114, TA_MOUSE_LEFT);
  begin(ctx);
  ta_ui_toggle_group_ex(ctx, ui, rect, labels, 3, &selected, 1722,
    &group_config);
  end(ctx);
  assert(selected == 0);
  ta_input_keydown(ctx, TA_KEY_RIGHT);
  begin(ctx);
  res = ta_ui_toggle_group_ex(ctx, ui, rect, labels, 3, &selected, 1722,
    &group_config);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_RIGHT);
  assert(res == 1 && selected == 2);
  ta_input_keydown(ctx, TA_KEY_LEFT);
  begin(ctx);
  res = ta_ui_toggle_group_ex(ctx, ui, rect, labels, 3, &selected, 1722,
    &group_config);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_LEFT);
  assert(res == 1 && selected == 0);
  /* Whole group disabled: no focus stop and no activation. */
  group_config.flags = TA_UI_DISABLED;
  ta_set_focus(ctx, 0);
  ta_input_keydown(ctx, TA_KEY_SPACE);
  begin(ctx);
  ta_ui_toggle_group_ex(ctx, ui, rect, labels, 3, &selected, 1723,
    &group_config);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_SPACE);
  assert(ctx->focus == 0 && selected == 0);
  ta_input_mousemove(ctx, 500, 500);
}

static void click_rect_center(ta_Context *ctx, ta_Rect rect) {
  int x = rect.x + rect.w / 2;
  int y = rect.y + rect.h / 2;
  ta_input_mousemove(ctx, x, y);
  ta_input_mousedown(ctx, x, y, TA_MOUSE_LEFT);
  ta_input_mouseup(ctx, x, y, TA_MOUSE_LEFT);
}

static void test_text_input_actions_and_password(ta_Context *ctx,
  const ta_Ui *ui)
{
  ta_Rect rect = ta_rect(0, 150, 240, 28);
  char buffer[32] = "hello world";
  ta_UiTextInputConfig config;
  const ta_AccessibilityNode *field;
  const ta_AccessibilityNode *copy_button;
  const ta_AccessibilityNode *clear_button;
  int res;

  clipboard_text[0] = '\0';
  clipboard_length = 0;
  memset(&config, 0, sizeof(config));
  config.placeholder = "Name";
  config.accessible_label = "Name";
  config.description = "Display name";
  config.flags = TA_UI_CLEAR_BUTTON | TA_UI_COPY_BUTTON;
  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1801, &config);
  end(ctx);
  copy_button = find_label_node(ctx, "Copy");
  clear_button = find_label_node(ctx, "Clear");
  assert(copy_button && clear_button);
  assert(copy_button->role == TA_ACCESSIBILITY_ROLE_BUTTON);
  assert(clear_button->role == TA_ACCESSIBILITY_ROLE_BUTTON);

  /* Copy writes the buffer to the clipboard and keeps the text. */
  {
    ta_Rect button = copy_button->bounds;
    click_rect_center(ctx, button);
    begin(ctx);
    res = ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1801,
      &config);
    end(ctx);
    begin(ctx);
    ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1801, &config);
    end(ctx);
    assert(strcmp(clipboard_text, "hello world") == 0);
    assert(strcmp(buffer, "hello world") == 0);
    assert(ctx->focus == 1801);
  }

  /* Clear empties the buffer, reports a change and focuses the field. */
  {
    ta_Rect button = clear_button->bounds;
    click_rect_center(ctx, button);
    begin(ctx);
    res = ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1801,
      &config);
    end(ctx);
    begin(ctx);
    res |= ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1801,
      &config);
    end(ctx);
    assert(buffer[0] == '\0');
    assert(res & TA_RES_CHANGE);
    assert(ctx->focus == 1801);
  }

  /* With an empty buffer the actions are disabled and do nothing. */
  clipboard_text[0] = '\0';
  clipboard_length = 0;
  begin(ctx);
  ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1801, &config);
  end(ctx);
  copy_button = find_label_node(ctx, "Copy");
  clear_button = find_label_node(ctx, "Clear");
  assert(copy_button && copy_button->is_disabled);
  assert(clear_button && clear_button->is_disabled);
  {
    ta_Rect button = copy_button->bounds;
    click_rect_center(ctx, button);
    begin(ctx);
    res = ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1801,
      &config);
    end(ctx);
    begin(ctx);
    ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1801, &config);
    end(ctx);
    assert(clipboard_text[0] == '\0');
  }

  /* Password fields draw bullets, never expose the value, refuse copy and
  ** ignore accessibility set-value requests. */
  strcpy(buffer, "s3cret");
  clipboard_text[0] = 'x';
  clipboard_text[1] = '\0';
  clipboard_length = 1;
  memset(&config, 0, sizeof(config));
  config.placeholder = "Password";
  config.accessible_label = "Password";
  config.flags = TA_UI_PASSWORD | TA_UI_CLEAR_BUTTON | TA_UI_COPY_BUTTON;
  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1802, &config);
  end(ctx);
  assert(find_label_node(ctx, "Copy") == NULL);
  assert(find_label_node(ctx, "Clear") != NULL);
  field = ta_accessibility_find_node(ctx, 1802);
  assert(field && field->role == TA_ACCESSIBILITY_ROLE_TEXT_FIELD);
  assert(strcmp(field->value, "") == 0);
  assert(!field->has_text_selection);
  ta_accessibility_request_set_value(ctx, 1802, "hacked");
  begin(ctx);
  ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1802, &config);
  end(ctx);
  assert(strcmp(buffer, "s3cret") == 0);
  field = ta_accessibility_find_node(ctx, 1802);
  assert(field && strcmp(field->value, "") == 0);

  /* Select-all + copy does not leak the password to the clipboard. */
  ta_set_focus(ctx, 1802);
  begin(ctx);
  ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1802, &config);
  end(ctx);
  ta_input_keydown(ctx, TA_KEY_SELECT_ALL);
  begin(ctx);
  ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1802, &config);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_SELECT_ALL);
  ta_input_keydown(ctx, TA_KEY_COPY);
  begin(ctx);
  ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1802, &config);
  end(ctx);
  ta_input_keyup(ctx, TA_KEY_COPY);
  assert(strcmp(clipboard_text, "x") == 0);

  /* Typing appends at the end of the selection then clear removes it. */
  ta_input_text(ctx, "!");
  begin(ctx);
  ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1802, &config);
  end(ctx);
  assert(strcmp(buffer, "!") == 0);
  clear_button = find_label_node(ctx, "Clear");
  assert(clear_button);
  {
    ta_Rect button = clear_button->bounds;
    click_rect_center(ctx, button);
    begin(ctx);
    ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1802, &config);
    end(ctx);
    begin(ctx);
    ta_ui_text_input_ex(ctx, ui, rect, buffer, sizeof(buffer), 1802, &config);
    end(ctx);
    assert(buffer[0] == '\0');
    assert(ctx->focus == 1802);
  }
  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 500, 500);
}

static int modal_frame(ta_Context *ctx, const ta_Ui *ui,
  const ta_UiModalConfig *config, int *background_active)
{
  ta_UiButtonDesc desc;
  ta_Rect bg_rect = ta_rect(10, 10, 90, 24);
  ta_Rect ok_rect = ta_rect(120, 120, 80, 24);
  ta_Rect cancel_rect = ta_rect(210, 120, 80, 24);
  int open;
  memset(&desc, 0, sizeof(desc));
  desc.label = "Background";
  desc.id = 1899;
  begin(ctx);
  *background_active = (ta_ui_button(ctx, ui, bg_rect, &desc) &
    TA_RES_ACTIVE) != 0;
  open = ta_ui_modal_begin(ctx, ui, 1900, config);
  if (open) {
    memset(&desc, 0, sizeof(desc));
    desc.label = "OK";
    desc.id = 1901;
    desc.variant = TA_UI_BUTTON_DEFAULT;
    ta_ui_button(ctx, ui, ok_rect, &desc);
    memset(&desc, 0, sizeof(desc));
    desc.label = "Cancel";
    desc.id = 1902;
    desc.variant = TA_UI_BUTTON_SECONDARY;
    ta_ui_button(ctx, ui, cancel_rect, &desc);
    ta_ui_modal_end(ctx);
  }
  end(ctx);
  return open;
}

static void test_modal_dialog(ta_Context *ctx, const ta_Ui *ui) {
  ta_UiModalConfig config;
  const ta_AccessibilityNode *node;
  int background_active = 0;
  int open;

  ta_set_screen_bounds(ctx, ta_rect(0, 0, 400, 300));
  memset(&config, 0, sizeof(config));
  config.card = ta_rect(100, 60, 220, 150);
  config.scrim = ta_rect(0, 0, 400, 300);
  config.title = "Confirm";
  config.description = "Test modal";
  config.flags = TA_UI_MODAL_CLOSE_BUTTON;

  /* Focus the background opener, then open the modal. */
  ta_input_mousemove(ctx, 40, 22);
  begin(ctx);
  {
    ta_UiButtonDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.label = "Background";
    desc.id = 1899;
    ta_ui_button(ctx, ui, ta_rect(10, 10, 90, 24), &desc);
  }
  end(ctx);
  ta_set_focus(ctx, 1899);
  begin(ctx);
  {
    ta_UiButtonDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.label = "Background";
    desc.id = 1899;
    ta_ui_button(ctx, ui, ta_rect(10, 10, 90, 24), &desc);
  }
  end(ctx);
  assert(ctx->focus == 1899);

  open = modal_frame(ctx, ui, &config, &background_active);
  assert(open == 1);
  assert(ctx->focus == 1901); /* initial focus lands on the first modal control */
  node = ta_accessibility_find_node(ctx, 1900 ^ 0x6d6f6461u);
  node = NULL;
  {
    int index;
    int found_dialog = 0;
    for (index = 0; index < ta_accessibility_node_count(ctx); index++) {
      const ta_AccessibilityNode *candidate =
        ta_accessibility_node_at(ctx, index);
      if (candidate->role == TA_ACCESSIBILITY_ROLE_DIALOG) {
        found_dialog = 1;
        assert(candidate->is_modal);
        assert(strcmp(candidate->label, "Confirm") == 0);
        assert(strcmp(candidate->description, "Test modal") == 0);
      }
    }
    assert(found_dialog);
  }

  /* Second frame: background controls are blocked and not published. */
  open = modal_frame(ctx, ui, &config, &background_active);
  assert(open == 1);
  assert(background_active == 0);
  assert(ta_accessibility_find_node(ctx, 1899) == NULL);

  /* Tab is trapped inside the modal: OK -> Cancel -> Close -> OK. */
  {
    const ta_AccessibilityNode *close_node = find_label_node(ctx, "Close");
    ta_Id close_id;
    assert(close_node);
    close_id = close_node->id;
    ta_input_keydown(ctx, TA_KEY_TAB);
    modal_frame(ctx, ui, &config, &background_active);
    ta_input_keyup(ctx, TA_KEY_TAB);
    assert(ctx->focus == 1902);
    ta_input_keydown(ctx, TA_KEY_TAB);
    modal_frame(ctx, ui, &config, &background_active);
    ta_input_keyup(ctx, TA_KEY_TAB);
    assert(ctx->focus == close_id);
    ta_input_keydown(ctx, TA_KEY_TAB);
    modal_frame(ctx, ui, &config, &background_active);
    ta_input_keyup(ctx, TA_KEY_TAB);
    assert(ctx->focus == 1901);
    ta_input_keydown(ctx, TA_KEY_SHIFT);
    ta_input_keydown(ctx, TA_KEY_TAB);
    modal_frame(ctx, ui, &config, &background_active);
    ta_input_keyup(ctx, TA_KEY_TAB);
    ta_input_keyup(ctx, TA_KEY_SHIFT);
    assert(ctx->focus == close_id);
  }

  /* A pointer press and an accessibility press on the background do nothing. */
  ta_input_mousemove(ctx, 40, 22);
  ta_input_mousedown(ctx, 40, 22, TA_MOUSE_LEFT);
  modal_frame(ctx, ui, &config, &background_active);
  ta_input_mouseup(ctx, 40, 22, TA_MOUSE_LEFT);
  open = modal_frame(ctx, ui, &config, &background_active);
  assert(open == 1 && background_active == 0);
  ta_accessibility_request_press(ctx, 1899);
  open = modal_frame(ctx, ui, &config, &background_active);
  assert(open == 1 && background_active == 0);

  /* Close button dismisses and restores focus to the opener. */
  node = find_label_node(ctx, "Close");
  assert(node);
  {
    ta_Rect close_rect = node->bounds;
    ta_input_mousemove(ctx, close_rect.x + close_rect.w / 2,
      close_rect.y + close_rect.h / 2);
    ta_input_mousedown(ctx, close_rect.x + close_rect.w / 2,
      close_rect.y + close_rect.h / 2, TA_MOUSE_LEFT);
    modal_frame(ctx, ui, &config, &background_active);
    ta_input_mouseup(ctx, close_rect.x + close_rect.w / 2,
      close_rect.y + close_rect.h / 2, TA_MOUSE_LEFT);
    open = modal_frame(ctx, ui, &config, &background_active);
  }
  assert(open == 0);
  assert(ctx->focus == 1899);
  assert(!ta_ui_modal_is_open(ctx));

  /* Escape dismisses; scrim click dismisses only with the flag. */
  config.flags = 0;
  open = modal_frame(ctx, ui, &config, &background_active);
  assert(open == 1);
  open = modal_frame(ctx, ui, &config, &background_active);
  assert(open == 1);
  ta_input_keydown(ctx, TA_KEY_ESCAPE);
  open = modal_frame(ctx, ui, &config, &background_active);
  ta_input_keyup(ctx, TA_KEY_ESCAPE);
  assert(open == 0);
  assert(ctx->focus == 1899);

  config.flags = TA_UI_MODAL_DISMISS_OUTSIDE;
  open = modal_frame(ctx, ui, &config, &background_active);
  assert(open == 1);
  open = modal_frame(ctx, ui, &config, &background_active);
  assert(open == 1);
  ta_input_mousemove(ctx, 20, 200);
  ta_input_mousedown(ctx, 20, 200, TA_MOUSE_LEFT);
  open = modal_frame(ctx, ui, &config, &background_active);
  ta_input_mouseup(ctx, 20, 200, TA_MOUSE_LEFT);
  assert(open == 0);
  assert(ctx->focus == 1899);
  assert(ctx->focus_visible == 0);

  /* A click inside the card does not dismiss an outside-dismiss modal. */
  open = modal_frame(ctx, ui, &config, &background_active);
  assert(open == 1);
  ta_input_mousemove(ctx, 200, 170);
  ta_input_mousedown(ctx, 200, 170, TA_MOUSE_LEFT);
  open = modal_frame(ctx, ui, &config, &background_active);
  ta_input_mouseup(ctx, 200, 170, TA_MOUSE_LEFT);
  assert(open == 1);
  ta_input_keydown(ctx, TA_KEY_ESCAPE);
  open = modal_frame(ctx, ui, &config, &background_active);
  ta_input_keyup(ctx, TA_KEY_ESCAPE);
  assert(open == 0);

  /* A body action can dismiss the modal explicitly; owner and focus restore
  ** immediately at modal_end(). */
  config.flags = 0;
  open = modal_frame(ctx, ui, &config, &background_active);
  assert(open == 1);
  ta_accessibility_request_press(ctx, 1901);
  begin(ctx);
  open = ta_ui_modal_begin(ctx, ui, 1900, &config);
  if (open) {
    ta_UiButtonDesc description;
    memset(&description, 0, sizeof(description));
    description.label = "OK";
    description.id = 1901;
    description.variant = TA_UI_BUTTON_DEFAULT;
    if (ta_ui_button(ctx, ui, ta_rect(120, 120, 80, 24), &description) &
        TA_RES_ACTIVE) {
      ta_ui_modal_dismiss(ctx);
    }
    ta_ui_modal_end(ctx);
  }
  end(ctx);
  assert(!ta_ui_modal_is_open(ctx));
  assert(ctx->focus == 1899);
  open = modal_frame(ctx, ui, &config, &background_active);
  assert(open == 1);
  ta_input_keydown(ctx, TA_KEY_ESCAPE);
  open = modal_frame(ctx, ui, &config, &background_active);
  ta_input_keyup(ctx, TA_KEY_ESCAPE);
  assert(open == 0);
  ta_set_focus(ctx, 0);
  ta_set_screen_bounds(ctx, ta_rect(0, 0, 0, 0));
  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  end(ctx);
}

static int scrollbar_frame(ta_Context *ctx, const ta_Ui *ui, ta_Rect track,
  const ta_UiScrollbarConfig *config)
{
  int res;
  begin(ctx);
  res = ta_ui_scrollbar(ctx, ui, track, config);
  end(ctx);
  return res;
}

static void test_scrollbar(ta_Context *ctx, const ta_Ui *ui) {
  ta_UiScrollbarConfig config;
  ta_Rect track = ta_rect(100, 10, 14, 100);
  ta_Rect htrack = ta_rect(10, 10, 100, 14);
  ta_Rect thumb;
  float max_scroll = 0.0f;
  float scroll = 0.0f;
  int res;
  const ta_AccessibilityNode *node;

  memset(&config, 0, sizeof(config));
  config.scroll = &scroll;
  config.content_size = 1000.0f;
  config.view_size = 100.0f;
  config.orientation = TA_UI_SCROLL_VERTICAL;
  config.id = 2001;
  assert(ta_ui_scrollbar_geometry(&config, track, &thumb, &max_scroll));
  assert(max_scroll == 900.0f);
  assert(thumb.h == 24 && thumb.x == 100 && thumb.w == 14 && thumb.y == 10);
  scroll = 450.0f;
  assert(ta_ui_scrollbar_geometry(&config, track, &thumb, NULL));
  assert(thumb.y == 10 + 38);
  config.orientation = TA_UI_SCROLL_HORIZONTAL;
  scroll = 900.0f;
  assert(ta_ui_scrollbar_geometry(&config, htrack, &thumb, NULL));
  assert(thumb.w == 24 && thumb.h == 14 && thumb.y == 10 && thumb.x == 86);
  config.orientation = TA_UI_SCROLL_VERTICAL;
  config.min_thumb = 40;
  scroll = 0.0f;
  assert(ta_ui_scrollbar_geometry(&config, track, &thumb, NULL));
  assert(thumb.h == 40);
  config.min_thumb = 0;

  /* Drag the thumb; the grab offset keeps the thumb under the pointer and the
  ** drag continues even when the pointer leaves the track. */
  scroll = 0.0f;
  ta_set_time(ctx, 1.0);
  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 500, 500);
  scrollbar_frame(ctx, ui, track, &config);
  ta_input_mousemove(ctx, 107, 22);
  scrollbar_frame(ctx, ui, track, &config);
  assert(ctx->hover == 2001);
  ta_input_mousedown(ctx, 107, 22, TA_MOUSE_LEFT);
  scrollbar_frame(ctx, ui, track, &config);
  assert(ctx->focus == 2001);
  ta_input_mousemove(ctx, 107, 52);
  res = scrollbar_frame(ctx, ui, track, &config);
  assert(res & TA_RES_CHANGE);
  assert(fabsf(scroll - (40.0f / 76.0f) * 900.0f) < 1.0f);
  ta_input_mousemove(ctx, 107, 400);
  scrollbar_frame(ctx, ui, track, &config);
  assert(scroll == 900.0f);
  ta_input_mouseup(ctx, 107, 400, TA_MOUSE_LEFT);
  scrollbar_frame(ctx, ui, track, &config);
  assert(scroll == 900.0f);

  /* Track press pages one viewport toward the pointer. */
  scroll = 450.0f;
  ta_input_mousemove(ctx, 107, 90);
  scrollbar_frame(ctx, ui, track, &config);
  ta_input_mousedown(ctx, 107, 90, TA_MOUSE_LEFT);
  res = scrollbar_frame(ctx, ui, track, &config);
  assert(res & TA_RES_CHANGE);
  assert(scroll == 550.0f);
  ta_input_mouseup(ctx, 107, 90, TA_MOUSE_LEFT);
  scrollbar_frame(ctx, ui, track, &config);

  /* Jump-on-track centers the thumb at the pointer. */
  config.flags = TA_UI_SCROLLBAR_JUMP_ON_TRACK;
  scroll = 0.0f;
  ta_input_mousemove(ctx, 107, 90);
  scrollbar_frame(ctx, ui, track, &config);
  ta_input_mousedown(ctx, 107, 90, TA_MOUSE_LEFT);
  scrollbar_frame(ctx, ui, track, &config);
  assert(scroll == 900.0f);
  ta_input_mouseup(ctx, 107, 90, TA_MOUSE_LEFT);
  scrollbar_frame(ctx, ui, track, &config);
  config.flags = 0;

  /* Keyboard and accessibility actions. */
  scroll = 0.0f;
  ta_set_focus(ctx, 2001);
  scrollbar_frame(ctx, ui, track, &config);
  assert(ctx->focus == 2001);
  ta_input_keydown(ctx, TA_KEY_RIGHT);
  scrollbar_frame(ctx, ui, track, &config);
  ta_input_keyup(ctx, TA_KEY_RIGHT);
  assert(scroll == 10.0f);
  ta_input_keydown(ctx, TA_KEY_PAGE_DOWN);
  scrollbar_frame(ctx, ui, track, &config);
  ta_input_keyup(ctx, TA_KEY_PAGE_DOWN);
  assert(scroll == 110.0f);
  ta_input_keydown(ctx, TA_KEY_END);
  scrollbar_frame(ctx, ui, track, &config);
  ta_input_keyup(ctx, TA_KEY_END);
  assert(scroll == 900.0f);
  ta_input_keydown(ctx, TA_KEY_HOME);
  scrollbar_frame(ctx, ui, track, &config);
  ta_input_keyup(ctx, TA_KEY_HOME);
  assert(scroll == 0.0f);
  ta_accessibility_request_set_value(ctx, 2001, "300");
  scrollbar_frame(ctx, ui, track, &config);
  assert(scroll == 300.0f);
  ta_accessibility_request_increment(ctx, 2001);
  scrollbar_frame(ctx, ui, track, &config);
  assert(scroll == 310.0f);
  node = ta_accessibility_find_node(ctx, 2001);
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_SLIDER);
  assert(strcmp(node->label, "Vertical scroll") == 0);
  assert(node->has_numeric_value && node->numeric_value == 310.0f);
  assert(node->numeric_maximum == 900.0f);

  /* Overlay scrollbars request frames while fading, then settle. */
  config.flags = TA_UI_SCROLLBAR_OVERLAY;
  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 500, 500);
  scroll = 100.0f;
  ta_set_time(ctx, 5.0);
  scrollbar_frame(ctx, ui, track, &config);
  scroll = 200.0f;
  scrollbar_frame(ctx, ui, track, &config);
  assert(ta_needs_frame(ctx));
  ta_set_time(ctx, 5.5);
  scrollbar_frame(ctx, ui, track, &config);
  assert(ta_needs_frame(ctx));
  ta_set_time(ctx, 6.1);
  scrollbar_frame(ctx, ui, track, &config);
  assert(!ta_needs_frame(ctx));

  /* Content that fits has no scrollbar at all: no thumb and no node. */
  config.flags = 0;
  config.content_size = 100.0f;
  config.view_size = 100.0f;
  scroll = 30.0f;
  config.id = 2003;
  res = scrollbar_frame(ctx, ui, track, &config);
  assert(res & TA_RES_CHANGE);
  assert(scroll == 0.0f);
  assert(ta_accessibility_find_node(ctx, 2003) == NULL);
  assert(!ta_ui_scrollbar_geometry(&config, track, &thumb, &max_scroll));
  assert(max_scroll == 0.0f);

  /* A wheel over the bar scrolls its viewport and consumes that axis. */
  config.content_size = 1000.0f;
  config.view_size = 100.0f;
  scroll = 0.0f;
  ta_set_time(ctx, 0.0);
  ta_input_mousemove(ctx, 107, 22);
  scrollbar_frame(ctx, ui, track, &config);
  ta_input_scroll(ctx, 0, 60);
  ta_input_scroll(ctx, 12, 0);
  begin(ctx);
  res = ta_ui_scrollbar(ctx, ui, track, &config);
  assert(ctx->scroll_delta.y == 0.0f);
  assert(ctx->scroll_delta.x == 12.0f);
  end(ctx);
  assert(res & TA_RES_CHANGE);
  assert(scroll == 60.0f);
  ta_input_mousemove(ctx, 500, 500);
  scrollbar_frame(ctx, ui, track, &config);

  /* Disabled scrollbar ignores input and accessibility actions. */
  config.flags = TA_UI_SCROLLBAR_DISABLED;
  config.id = 2002;
  scroll = 100.0f;
  ta_set_time(ctx, 0.0);
  ta_input_mousemove(ctx, 107, 22);
  scrollbar_frame(ctx, ui, track, &config);
  ta_input_mousedown(ctx, 107, 22, TA_MOUSE_LEFT);
  scrollbar_frame(ctx, ui, track, &config);
  ta_input_mouseup(ctx, 107, 22, TA_MOUSE_LEFT);
  scrollbar_frame(ctx, ui, track, &config);
  assert(scroll == 100.0f && ctx->focus != 2002);
  ta_accessibility_request_increment(ctx, 2002);
  scrollbar_frame(ctx, ui, track, &config);
  assert(scroll == 100.0f);
  node = ta_accessibility_find_node(ctx, 2002);
  assert(node && node->is_disabled);
  ta_set_time(ctx, 0.0);
  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  end(ctx);
}

static int splitter_frame(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  ta_UiSplitterConfig *config)
{
  int res;
  begin(ctx);
  res = ta_ui_splitter(ctx, ui, rect, config);
  end(ctx);
  return res;
}

static void test_splitter(ta_Context *ctx, const ta_Ui *ui) {
  ta_UiSplitterConfig config;
  ta_Rect rect = ta_rect(100, 10, 8, 120);
  float size = 100.0f;
  int res;
  const ta_AccessibilityNode *node;

  memset(&config, 0, sizeof(config));
  config.size = &size;
  config.total_size = 400.0f;
  config.minimum_first = 50.0f;
  config.minimum_second = 50.0f;
  config.default_size = 120.0f;
  config.step = 8.0f;
  config.orientation = TA_UI_SPLIT_VERTICAL;
  config.label = "Resize panes";
  config.id = 2101;
  ta_set_time(ctx, 1.0);
  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 500, 500);
  splitter_frame(ctx, ui, rect, &config);
  node = ta_accessibility_find_node(ctx, 2101);
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_SEPARATOR);
  assert(node->has_numeric_value && node->numeric_value == 100.0f);
  assert(node->numeric_minimum == 50.0f && node->numeric_maximum == 350.0f);
  assert(node->numeric_step == 8.0f);

  /* Hover shows the resize cursor; dragging follows the pointer 1:1 and
  ** clamps at the pane minimums. */
  ta_input_mousemove(ctx, 104, 60);
  splitter_frame(ctx, ui, rect, &config);
  assert(ctx->hover == 2101);
  assert(ctx->cursor == TA_CURSOR_HORIZONTAL_RESIZE);
  ta_input_mousedown(ctx, 104, 60, TA_MOUSE_LEFT);
  splitter_frame(ctx, ui, rect, &config);
  assert(ctx->focus == 2101);
  ta_input_mousemove(ctx, 144, 60);
  res = splitter_frame(ctx, ui, rect, &config);
  assert(res & TA_RES_CHANGE);
  assert(size == 140.0f);
  ta_input_mousemove(ctx, 900, 60);
  splitter_frame(ctx, ui, rect, &config);
  assert(size == 350.0f);
  ta_input_mouseup(ctx, 900, 60, TA_MOUSE_LEFT);
  splitter_frame(ctx, ui, rect, &config);
  assert(size == 350.0f);

  /* Keyboard stepping, Shift coarse step and Home/End. */
  size = 100.0f;
  ta_set_focus(ctx, 2101);
  splitter_frame(ctx, ui, rect, &config);
  ta_input_keydown(ctx, TA_KEY_RIGHT);
  splitter_frame(ctx, ui, rect, &config);
  ta_input_keyup(ctx, TA_KEY_RIGHT);
  assert(size == 108.0f);
  ta_input_keydown(ctx, TA_KEY_SHIFT);
  ta_input_keydown(ctx, TA_KEY_RIGHT);
  splitter_frame(ctx, ui, rect, &config);
  ta_input_keyup(ctx, TA_KEY_RIGHT);
  ta_input_keyup(ctx, TA_KEY_SHIFT);
  assert(size == 148.0f);
  ta_input_keydown(ctx, TA_KEY_HOME);
  splitter_frame(ctx, ui, rect, &config);
  ta_input_keyup(ctx, TA_KEY_HOME);
  assert(size == 50.0f);
  ta_input_keydown(ctx, TA_KEY_END);
  splitter_frame(ctx, ui, rect, &config);
  ta_input_keyup(ctx, TA_KEY_END);
  assert(size == 350.0f);
  ta_accessibility_request_set_value(ctx, 2101, "200");
  splitter_frame(ctx, ui, rect, &config);
  assert(size == 200.0f);
  ta_accessibility_request_increment(ctx, 2101);
  splitter_frame(ctx, ui, rect, &config);
  assert(size == 208.0f);

  /* Double-click resets to the default with eased motion, and requests
  ** frames while the reset runs. */
  size = 200.0f;
  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 500, 500);
  ta_set_time(ctx, 2.0);
  splitter_frame(ctx, ui, rect, &config);
  ta_input_mousemove(ctx, 104, 60);
  splitter_frame(ctx, ui, rect, &config);
  ta_input_mousedown_ex(ctx, 104, 60, TA_MOUSE_LEFT, 2);
  splitter_frame(ctx, ui, rect, &config);
  ta_input_mouseup(ctx, 104, 60, TA_MOUSE_LEFT);
  splitter_frame(ctx, ui, rect, &config);
  assert(size == 200.0f);
  assert(ta_needs_frame(ctx));
  ta_set_time(ctx, 2.06);
  splitter_frame(ctx, ui, rect, &config);
  assert(size < 200.0f && size > 120.0f);
  ta_set_time(ctx, 2.5);
  splitter_frame(ctx, ui, rect, &config);
  assert(size == 120.0f);
  assert(!ta_needs_frame(ctx));

  /* Reduced motion snaps the reset immediately. */
  size = 200.0f;
  ta_set_reduced_motion(ctx, 1);
  ta_set_time(ctx, 3.0);
  ta_input_mousemove(ctx, 104, 60);
  splitter_frame(ctx, ui, rect, &config);
  ta_input_mousedown_ex(ctx, 104, 60, TA_MOUSE_LEFT, 2);
  splitter_frame(ctx, ui, rect, &config);
  assert(size == 120.0f);
  assert(!ta_needs_frame(ctx));
  ta_input_mouseup(ctx, 104, 60, TA_MOUSE_LEFT);
  splitter_frame(ctx, ui, rect, &config);
  ta_set_reduced_motion(ctx, 0);

  /* Horizontal splitter reports vertical resize and clamps the cross axis. */
  config.orientation = TA_UI_SPLIT_HORIZONTAL;
  config.id = 2102;
  size = 100.0f;
  rect = ta_rect(10, 100, 120, 8);
  ta_set_time(ctx, 4.0);
  ta_input_mousemove(ctx, 60, 104);
  splitter_frame(ctx, ui, rect, &config);
  assert(ctx->cursor == TA_CURSOR_VERTICAL_RESIZE);
  ta_input_mousedown_ex(ctx, 60, 104, TA_MOUSE_LEFT, 2);
  splitter_frame(ctx, ui, rect, &config);
  assert(ta_needs_frame(ctx));
  ta_set_time(ctx, 4.5);
  splitter_frame(ctx, ui, rect, &config);
  assert(size == 120.0f);
  ta_input_mouseup(ctx, 60, 104, TA_MOUSE_LEFT);
  splitter_frame(ctx, ui, rect, &config);

  /* Proportional degradation when both minimums cannot fit. */
  config.orientation = TA_UI_SPLIT_VERTICAL;
  config.flags = 0;
  config.total_size = 200.0f;
  config.minimum_first = 120.0f;
  config.minimum_second = 180.0f;
  config.id = 2110;
  size = 100.0f;
  rect = ta_rect(100, 10, 8, 120);
  ta_set_time(ctx, 4.6);
  ta_input_mousemove(ctx, 500, 500);
  splitter_frame(ctx, ui, rect, &config);
  assert(fabsf(size - 80.0f) < 0.01f);
  node = ta_accessibility_find_node(ctx, 2110);
  assert(node && fabs(node->numeric_minimum - 80.0) < 0.01);
  assert(fabs(node->numeric_maximum - 80.0) < 0.01);
  config.total_size = 400.0f;
  config.minimum_first = 50.0f;
  config.minimum_second = 50.0f;

  /* Layout clamps report TA_RES_CHANGE without the user-change bit. */
  size = 350.0f;
  splitter_frame(ctx, ui, rect, &config);
  assert(size == 350.0f);
  config.total_size = 300.0f;
  res = splitter_frame(ctx, ui, rect, &config);
  assert(res & TA_RES_CHANGE);
  assert(!(res & TA_UI_SPLITTER_USER_CHANGE));
  assert(size == 250.0f);
  config.total_size = 400.0f;

  /* Escape cancels an active drag and restores the starting size. */
  config.id = 2112;
  size = 160.0f;
  ta_set_time(ctx, 4.8);
  ta_input_mousemove(ctx, 104, 60);
  splitter_frame(ctx, ui, rect, &config);
  ta_input_mousedown(ctx, 104, 60, TA_MOUSE_LEFT);
  splitter_frame(ctx, ui, rect, &config);
  assert(ta_pointer_drag_active(ctx));
  ta_input_mousemove(ctx, 134, 60);
  res = splitter_frame(ctx, ui, rect, &config);
  assert((res & TA_UI_SPLITTER_USER_CHANGE) != 0);
  assert(size == 190.0f);
  {
    int result;
    ta_input_keydown(ctx, TA_KEY_ESCAPE);
    begin(ctx);
    result = ta_ui_splitter(ctx, ui, rect, &config);
    ta_update_control(ctx, 9999, ta_rect(100, 10, 80, 120),
      TA_OPT_FOCUSABLE);
    end(ctx);
    assert(result & TA_RES_CHANGE);
    assert(result & TA_UI_SPLITTER_USER_CHANGE);
    assert(size == 160.0f);
    assert(!ta_pointer_drag_active(ctx));
    ta_input_keyup(ctx, TA_KEY_ESCAPE);
  }
  ta_input_mouseup(ctx, 134, 60, TA_MOUSE_LEFT);
  splitter_frame(ctx, ui, rect, &config);
  /* Pointer shielding: while dragging, controls under the pointer are
  ** ignored and cannot take hover/focus. */
  ta_input_mousemove(ctx, 104, 60);
  splitter_frame(ctx, ui, rect, &config);
  ta_input_mousedown(ctx, 104, 60, TA_MOUSE_LEFT);
  splitter_frame(ctx, ui, rect, &config);
  assert(ta_pointer_drag_active(ctx));
  ta_input_mousemove(ctx, 140, 60);
  begin(ctx);
  ta_ui_splitter(ctx, ui, rect, &config);
  ta_update_control(ctx, 9999, ta_rect(100, 10, 120, 120),
    TA_OPT_FOCUSABLE);
  assert(ctx->hover != 9999);
  end(ctx);
  ta_input_mouseup(ctx, 140, 60, TA_MOUSE_LEFT);
  splitter_frame(ctx, ui, rect, &config);
  assert(!ta_pointer_drag_active(ctx));

  /* NO_TAB_STOP keeps the divider out of the Tab order while pointer and
  ** accessibility actions still work. */
  config.id = 2113;
  config.flags = TA_UI_SPLITTER_NO_TAB_STOP;
  size = 200.0f;
  ta_set_focus(ctx, 0);
  ta_input_mousemove(ctx, 500, 500);
  splitter_frame(ctx, ui, rect, &config);
  {
    int index;
    int found = 0;
    for (index = 0; index < ctx->focus_order_count; index++) {
      if (ctx->focus_order[index] == 2113) { found = 1; break; }
    }
    assert(!found);
  }
  ta_accessibility_request_increment(ctx, 2113);
  splitter_frame(ctx, ui, rect, &config);
  assert(size == 208.0f);
  config.flags = 0;
  splitter_frame(ctx, ui, rect, &config);
  {
    int index;
    int found = 0;
    for (index = 0; index < ctx->focus_order_count; index++) {
      if (ctx->focus_order[index] == 2113) { found = 1; break; }
    }
    assert(found);
  }

  /* Disabled splitter ignores pointer, keyboard and accessibility actions. */
  config.orientation = TA_UI_SPLIT_VERTICAL;
  config.flags = TA_UI_SPLITTER_DISABLED;
  config.id = 2103;
  size = 180.0f;
  rect = ta_rect(100, 10, 8, 120);
  ta_set_time(ctx, 5.0);
  ta_input_mousemove(ctx, 104, 60);
  splitter_frame(ctx, ui, rect, &config);
  ta_input_mousedown(ctx, 104, 60, TA_MOUSE_LEFT);
  splitter_frame(ctx, ui, rect, &config);
  ta_input_mousemove(ctx, 150, 60);
  splitter_frame(ctx, ui, rect, &config);
  ta_input_mouseup(ctx, 150, 60, TA_MOUSE_LEFT);
  splitter_frame(ctx, ui, rect, &config);
  assert(size == 180.0f && ctx->focus != 2103);
  ta_accessibility_request_increment(ctx, 2103);
  splitter_frame(ctx, ui, rect, &config);
  assert(size == 180.0f);
  node = ta_accessibility_find_node(ctx, 2103);
  assert(node && node->is_disabled);
  ta_input_mousemove(ctx, 500, 500);
  ta_set_time(ctx, 0.0);
  begin(ctx);
  end(ctx);
}

static void toast_frame(ta_Context *ctx, const ta_Ui *ui,
  ta_UiToasts *toasts, ta_Rect bounds, ta_UiToastResult *result)
{
  begin(ctx);
  ta_ui_toasts_draw(ctx, ui, toasts, bounds, result);
  end(ctx);
}

static void test_toasts(ta_Context *ctx, const ta_Ui *ui) {
  ta_UiToasts toasts;
  ta_UiToastResult result;
  ta_Rect bounds = ta_rect(0, 300, 400, 200);
  const ta_AccessibilityNode *node;
  int index;

  ta_ui_toasts_init(&toasts);
  ta_set_time(ctx, 1.0);
  ta_input_mousemove(ctx, 500, 500);
  assert(ta_ui_toast_push(&toasts, ctx, 2101, "Saved", "Undo", 2.0,
    TA_ACCESSIBILITY_LIVE_POLITE));
  assert(ta_ui_toasts_needs_frame(&toasts));
  ta_set_time(ctx, 1.2);
  toast_frame(ctx, ui, &toasts, bounds, &result);
  assert(result.activated_action == 0);
  assert(ta_accessibility_announcement_count(ctx) == 1);
  assert(strcmp(ta_accessibility_announcement_at(ctx, 0)->text,
    "Saved") == 0);
  {
    int found = 0;
    for (index = 0; index < ta_accessibility_node_count(ctx); index++) {
      const ta_AccessibilityNode *candidate =
        ta_accessibility_node_at(ctx, index);
      if (candidate->role == TA_ACCESSIBILITY_ROLE_STATUS &&
          strcmp(candidate->label, "Saved") == 0) {
        found = 1;
        assert(candidate->live == TA_ACCESSIBILITY_LIVE_POLITE);
      }
    }
    assert(found);
  }

  /* Second frame: action button activates and dismisses the toast. */
  toast_frame(ctx, ui, &toasts, bounds, &result);
  assert(ta_accessibility_announcement_count(ctx) == 0);
  node = find_label_node(ctx, "Undo");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_BUTTON);
  {
    ta_Rect button = node->bounds;
    int x = button.x + button.w / 2;
    int y = button.y + button.h / 2;
    ta_input_mousemove(ctx, x, y);
    toast_frame(ctx, ui, &toasts, bounds, &result);
    ta_input_mousedown(ctx, x, y, TA_MOUSE_LEFT);
    toast_frame(ctx, ui, &toasts, bounds, &result);
    ta_input_mouseup(ctx, x, y, TA_MOUSE_LEFT);
    toast_frame(ctx, ui, &toasts, bounds, &result);
    assert(result.activated_action == 2101);
  }
  assert(toasts.entries[0].ending);
  ta_input_mousemove(ctx, 500, 500);

  /* Expiry fades out then removes; same-id pushes refresh and coalesce. */
  ta_ui_toasts_init(&toasts);
  ta_set_time(ctx, 2.0);
  assert(ta_ui_toast_push(&toasts, ctx, 2102, "Done", NULL, 1.0,
    TA_ACCESSIBILITY_LIVE_ASSERTIVE));
  assert(ta_ui_toast_push(&toasts, ctx, 2102, "Done", NULL, 1.0,
    TA_ACCESSIBILITY_LIVE_ASSERTIVE));
  assert(toasts.count == 1);
  ta_set_time(ctx, 2.2);
  toast_frame(ctx, ui, &toasts, bounds, &result);
  assert(ta_accessibility_announcement_count(ctx) == 1);
  assert(ta_accessibility_announcement_at(ctx, 0)->politeness ==
    TA_ACCESSIBILITY_LIVE_ASSERTIVE);
  node = find_label_node(ctx, "Done");
  assert(node && node->role == TA_ACCESSIBILITY_ROLE_ALERT);
  ta_set_time(ctx, 3.25);
  toast_frame(ctx, ui, &toasts, bounds, &result);
  assert(toasts.count == 1 && toasts.entries[0].ending);
  ta_set_time(ctx, 3.45);
  toast_frame(ctx, ui, &toasts, bounds, &result);
  assert(toasts.count == 0);
  assert(!ta_ui_toasts_needs_frame(&toasts));

  /* Hover pauses expiry while the pointer rests on the pill. */
  ta_ui_toasts_init(&toasts);
  ta_set_time(ctx, 10.0);
  assert(ta_ui_toast_push(&toasts, ctx, 2103, "Hold", NULL, 1.0,
    TA_ACCESSIBILITY_LIVE_POLITE));
  ta_set_time(ctx, 10.2);
  toast_frame(ctx, ui, &toasts, bounds, &result);
  node = find_label_node(ctx, "Hold");
  assert(node);
  {
    ta_Rect pill = node->bounds;
    int x = pill.x + pill.w / 2;
    int y = pill.y + pill.h / 2;
    ta_input_mousemove(ctx, x, y);
    ta_set_time(ctx, 10.8);
    toast_frame(ctx, ui, &toasts, bounds, &result);
    toast_frame(ctx, ui, &toasts, bounds, &result);
    ta_set_time(ctx, 11.8);
    toast_frame(ctx, ui, &toasts, bounds, &result);
    assert(toasts.count == 1 && !toasts.entries[0].ending);
    ta_input_mousemove(ctx, 500, 500);
    toast_frame(ctx, ui, &toasts, bounds, &result);
    ta_set_time(ctx, 12.4);
    toast_frame(ctx, ui, &toasts, bounds, &result);
    assert(toasts.count == 1 && !toasts.entries[0].ending);
    ta_set_time(ctx, 12.8);
    toast_frame(ctx, ui, &toasts, bounds, &result);
    assert(toasts.entries[0].ending);
  }

  /* Capacity keeps at most three entries, dropping the oldest. */
  ta_ui_toasts_init(&toasts);
  ta_set_time(ctx, 20.0);
  assert(ta_ui_toast_push(&toasts, ctx, 1, "One", NULL, 5.0, 0));
  toast_frame(ctx, ui, &toasts, bounds, &result);
  assert(ta_ui_toast_push(&toasts, ctx, 2, "Two", NULL, 5.0, 0));
  toast_frame(ctx, ui, &toasts, bounds, &result);
  assert(ta_ui_toast_push(&toasts, ctx, 3, "Three", NULL, 5.0, 0));
  assert(ta_ui_toast_push(&toasts, ctx, 4, "Four", NULL, 5.0, 0));
  assert(toasts.count == TA_UI_TOAST_CAPACITY);
  {
    int saw_one = 0;
    int saw_four = 0;
    for (index = 0; index < toasts.count; index++) {
      if (toasts.entries[index].id == 1) { saw_one = 1; }
      if (toasts.entries[index].id == 4) { saw_four = 1; }
    }
    assert(!saw_one && saw_four);
  }
  ta_ui_toasts_init(&toasts);
  ta_set_time(ctx, 0.0);
  ta_input_mousemove(ctx, 500, 500);
  begin(ctx);
  end(ctx);
}

int main(void) {
  static _Alignas(16) unsigned char memory[2 * 1024 * 1024];
  ta_MemoryArena arena;
  ta_Context *ctx;
  ta_UiTheme theme;
  ta_Ui ui;
  ta_UiFonts fonts;

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  ctx = ta_context_create(&arena, NULL);
  assert(ctx);
  ctx->text_width = text_width;
  ctx->text_height = text_height;
  ctx->clipboard.set_text = set_clipboard;
  ctx->clipboard.get_text = get_clipboard;

  memset(&fonts, 0, sizeof(fonts));
  fonts.body = &font_marker;
  fonts.small = &font_marker;
  fonts.label = &font_marker;
  fonts.title = &font_marker;
  fonts.mono = &font_marker;

  ta_ui_theme_default(&theme);
  ta_ui_init(&ui, &theme, fonts, draw_icon, NULL);

    test_theme_tokens(ctx, &ui, &theme);
    test_button_state(ctx, &ui);
    test_button_keyboard(ctx, &ui);
    test_focus_traversal(ctx, &ui);
    test_tabs(ctx, &ui);
    test_tabs_past_storage(ctx, &ui);
    test_tab_motion(ctx, &ui);
    test_slider_motion(ctx, &ui);
    test_section_and_checkbox(ctx, &ui);
    test_slider_and_input(ctx, &ui);
    test_text_input_selection(ctx, &ui, &theme);
    test_text_area(ctx, &ui);
    test_slider_keyboard(ctx, &ui);
    test_number_and_radio(ctx, &ui);
    test_number_scrub(ctx, &ui);
    test_number_finalize_and_queue(ctx, &ui);
  test_split_helpers();
  test_dock();
  test_stack();
  test_form_row();
  test_center();
  test_stack_controls(ctx, &ui);
  test_layout_frame(ctx, &ui);
  test_color_input(ctx, &ui);
  test_color_palette_grid(ctx, &ui);
  test_slider_ex(ctx, &ui);
  test_vertical_gradient(ctx, &ui);
  test_scrubber(ctx, &ui);
  test_toggle_group(ctx, &ui);
  test_toggle_group_fills_cluster(ctx, &ui);
  test_toggle_group_motion(ctx, &ui);
  test_disabled_controls(ctx, &ui);
  test_radio_group(ctx, &ui);
  test_select_pointer(ctx, &ui);
  test_select_long_list(ctx, &ui);
  test_select_labeled(ctx, &ui);
  test_select_keyboard(ctx, &ui);
  test_select_type_ahead(ctx, &ui);
  test_select_popup_clamp(ctx, &ui);
  test_select_scroll(ctx, &ui);
  test_select_outside_click(ctx, &ui);
  test_number_steps_and_locale(ctx, &ui);
  test_menu(ctx, &ui);
  test_menu_popup_clamp(ctx, &ui);
  test_menu_type_ahead(ctx, &ui);
  test_menu_scroll(ctx, &ui);
  test_menu_submenu(ctx, &ui);
  test_tooltip(ctx, &ui);
  test_icon_dispatch(ctx, &ui);
  test_button_extensions(ctx, &ui);
  test_interactive_control(ctx, &ui);
  test_section_header_options(ctx, &ui);
  test_number_property_row(ctx, &ui);
  test_color_input_keyboard(ctx, &ui);
  test_text_input_actions_and_password(ctx, &ui);
  test_modal_dialog(ctx, &ui);
  test_scrollbar(ctx, &ui);
  test_splitter(ctx, &ui);
  test_toasts(ctx, &ui);

  printf("components ok: theme, button, focus, tabs, section, checkbox,"
    " slider, number, radio, radio group, select, input, icons\n");
  return 0;
}
