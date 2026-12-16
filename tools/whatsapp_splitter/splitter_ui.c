/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "splitter_ui.h"
#include "media.h"
#include "sf_icons.h"

#include <stdio.h>
#include <string.h>
#include <math.h>

#define SPLITTER_VERSION "1.1"
#define WINDOW_MARGIN 24
#define HEADER_HEIGHT 78
#define INPUT_CARD_HEIGHT 122
#define SETTINGS_CARD_HEIGHT 156
#define PLAN_CARD_HEIGHT 176
#define FOOTER_HEIGHT 40

enum {
  ID_CHOOSE_VIDEO = 0x7100,
  ID_INPUT_CARD,
  ID_MAX_SIZE,
  ID_MAX_SECONDS,
  ID_QUALITY,
  ID_SPLIT,
  ID_CANCEL,
  ID_OPEN_FOLDER
};

static const char *const quality_labels[] = { "High", "Balanced", "Small" };

/*============================================================================
** state helpers
**============================================================================*/

static void copy_string(char *destination, int capacity, const char *source) {
  if (capacity <= 0) { return; }
  if (!source) { source = ""; }
  snprintf(destination, (size_t) capacity, "%s", source);
}

static void path_basename(const char *path, char *out, int capacity) {
  const char *slash;
  if (!path || !path[0]) {
    copy_string(out, capacity, "");
    return;
  }
  slash = strrchr(path, '/');
  copy_string(out, capacity, slash ? slash + 1 : path);
}

static void path_directory(const char *path, char *out, int capacity) {
  const char *slash;
  if (!path || !path[0]) {
    copy_string(out, capacity, ".");
    return;
  }
  slash = strrchr(path, '/');
  if (!slash) {
    copy_string(out, capacity, ".");
  } else if (slash == path) {
    copy_string(out, capacity, "/");
  } else {
    size_t length = (size_t) (slash - path);
    if ((int) length >= capacity) { length = (size_t) capacity - 1; }
    memcpy(out, path, length);
    out[length] = '\0';
  }
}

static void strip_extension(const char *name, char *out, int capacity) {
  const char *dot;
  size_t length;
  if (!name || !name[0]) {
    copy_string(out, capacity, "video");
    return;
  }
  dot = strrchr(name, '.');
  length = dot && dot != name ? (size_t) (dot - name) : strlen(name);
  if ((int) length >= capacity) { length = (size_t) capacity - 1; }
  memcpy(out, name, length);
  out[length] = '\0';
}

static void build_output_directory(const char *input_path, char *out,
  int capacity)
{
  char directory[SPLITTER_PATH_CAPACITY];
  char name[256];
  char stem[256];
  path_directory(input_path, directory, (int) sizeof(directory));
  path_basename(input_path, name, (int) sizeof(name));
  strip_extension(name, stem, (int) sizeof(stem));
  if (strcmp(directory, "/") == 0) {
    snprintf(out, (size_t) capacity, "/%s_whatsapp", stem);
  } else {
    snprintf(out, (size_t) capacity, "%s/%s_whatsapp", directory, stem);
  }
}

static void splitter_format_time(double seconds, char *out, int capacity) {
  int total;
  int hours;
  int minutes;
  int secs;
  if (!(seconds > 0.0)) { seconds = 0.0; }
  total = (int) floor(seconds + 0.5);
  hours = total / 3600;
  minutes = (total / 60) % 60;
  secs = total % 60;
  if (hours > 0) {
    snprintf(out, (size_t) capacity, "%d:%02d:%02d", hours, minutes, secs);
  } else {
    snprintf(out, (size_t) capacity, "%d:%02d", minutes, secs);
  }
}

static void format_megabytes(long long bytes, char *out, int capacity) {
  snprintf(out, (size_t) capacity, "%.1f MB", (double) bytes / 1000000.0);
}

static void format_bitrate(long long bits_per_second, char *out,
  int capacity)
{
  double mbps = (double) bits_per_second / 1000000.0;
  if (bits_per_second % 1000000LL == 0) {
    snprintf(out, (size_t) capacity, "%.0f Mbps", mbps);
  } else {
    snprintf(out, (size_t) capacity, "%.1f Mbps", mbps);
  }
}

void splitter_refresh_plan(SplitterState *state) {
  SplitterLimits limits;
  SplitterPlan plan;
  state->plan_valid = 0;
  state->plan_part_count = 0;
  state->plan_part_seconds = 0.0;
  state->plan_max_segment_seconds = 0.0;
  state->plan_video_bps = 0;
  state->plan_estimated_bytes = 0;
  state->plan_quality_reduced = 0;
  state->plan_message[0] = '\0';
  if (!state->has_video) {
    copy_string(state->plan_message, (int) sizeof(state->plan_message),
      "Choose a video to see the split plan.");
    return;
  }
  limits.max_size_mb = (double) state->max_size_mb;
  limits.max_seconds = (double) state->max_seconds;
  limits.quality_index = state->quality_index;
  if (!splitter_plan(state->source_duration, &limits, &plan)) {
    copy_string(state->plan_message, (int) sizeof(state->plan_message),
      plan.message);
    return;
  }
  state->plan_valid = 1;
  state->plan_part_count = plan.part_count;
  state->plan_part_seconds = plan.part_seconds;
  state->plan_max_segment_seconds = plan.max_segment_seconds;
  state->plan_video_bps = plan.video_bps;
  state->plan_estimated_bytes = plan.estimated_part_bytes;
  state->plan_quality_reduced = plan.quality_reduced;
  copy_string(state->plan_message, (int) sizeof(state->plan_message),
    plan.message);
}

void splitter_state_init(SplitterState *state) {
  memset(state, 0, sizeof(*state));
  state->max_size_mb = 10.0f;
  state->max_seconds = 60.0f;
  state->quality_index = 0;
  state->max_size_text[0] = '\0';
  state->max_seconds_text[0] = '\0';
  state->progress_part_count = 1;
  state->progress_pass = 1;
  splitter_refresh_plan(state);
}

int splitter_set_input(SplitterState *state, const char *path) {
  SplitterProbeResult probe;
  state->has_input = path && path[0];
  state->has_video = 0;
  state->source_duration = 0.0;
  state->source_width = 0;
  state->source_height = 0;
  state->source_bytes = 0;
  state->probe_error[0] = '\0';
  state->input_path[0] = '\0';
  state->input_name[0] = '\0';
  state->output_dir[0] = '\0';
  state->is_done = 0;
  state->is_cancelled = 0;
  state->error[0] = '\0';
  state->result_count = 0;
  state->result_total = 0;
  state->result_overflow = 0;
  state->progress_fraction = 0.0f;
  state->progress_part = 0;
  state->progress_pass = 1;
  if (!state->has_input) {
    splitter_refresh_plan(state);
    return 0;
  }
  copy_string(state->input_path, (int) sizeof(state->input_path), path);
  path_basename(path, state->input_name, (int) sizeof(state->input_name));
  if (!splitter_probe(path, &probe)) {
    copy_string(state->probe_error, (int) sizeof(state->probe_error),
      probe.error[0] ? probe.error : "This video could not be read.");
    splitter_refresh_plan(state);
    return 0;
  }
  state->has_video = 1;
  state->source_duration = probe.duration;
  state->source_width = probe.width;
  state->source_height = probe.height;
  state->source_bytes = probe.source_bytes;
  build_output_directory(path, state->output_dir,
    (int) sizeof(state->output_dir));
  splitter_refresh_plan(state);
  return 1;
}

void splitter_ui_mark_done(SplitterState *state, int result_code,
  const char *error_text)
{
  state->is_encoding = 0;
  state->is_cancelled = result_code == 2;
  state->is_done = result_code == 0;
  if (result_code == 0) {
    state->progress_fraction = 1.0f;
    state->error[0] = '\0';
  } else if (result_code == 1) {
    copy_string(state->error, (int) sizeof(state->error),
      error_text && error_text[0] ? error_text : "Encoding failed.");
  } else {
    state->error[0] = '\0';
  }
}

/*============================================================================
** drawing helpers
**============================================================================*/

void splitter_ui_icon_callback(void *user, ta_Context *ctx, int icon,
  ta_Rect rect, ta_Color color)
{
  SfIcons *icons = (SfIcons *) user;
  if (!icons) { return; }
  if (icon == TA_UI_ICON_CHECK) { icon = SF_ICON_CHECK; }
  else if (icon == TA_UI_ICON_CHEVRON_DOWN) { icon = SF_ICON_CHEVRON_DOWN; }
  else if (icon == TA_UI_ICON_CHEVRON_RIGHT) { icon = SF_ICON_CHEVRON_RIGHT; }
  if (icon > SF_ICON_NONE && icon < SF_ICON_COUNT) {
    sf_icon_draw(ctx, icons, icon, rect, color);
  }
}

static void draw_icon(ta_Context *ctx, const ta_Ui *ui, int icon,
  ta_Rect rect, ta_Color color)
{
  splitter_ui_icon_callback(ui->icon_user, ctx, icon, rect, color);
}

static void fill_rect(ta_Context *ctx, ta_Rect rect, ta_Color color) {
  ta_ui_round_rect(ctx, rect, 0.0f, color);
}

static int button(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, int icon, int variant, int size, int flags, ta_Id id)
{
  ta_UiButtonDesc desc;
  memset(&desc, 0, sizeof(desc));
  desc.label = label;
  desc.icon = icon;
  desc.variant = (uint16_t) variant;
  desc.size = (uint16_t) size;
  desc.flags = (uint16_t) flags;
  desc.id = id;
  return ta_ui_button(ctx, ui, rect, &desc);
}

static void text_elided(ta_Context *ctx, const ta_Ui *ui, ta_Font font,
  ta_Rect rect, const char *source, ta_Color color, int align)
{
  char normalized[SPLITTER_PATH_CAPACITY + 8];
  char buffer[SPLITTER_PATH_CAPACITY + 8];
  char candidate[SPLITTER_PATH_CAPACITY + 8];
  int length;
  int cut;
  const char ellipsis[] = "\xE2\x80\xA6";
  if (!source || !source[0] || rect.w <= 0) { return; }
  /* macOS screen recordings use U+202F before AM/PM; show a plain space in
  ** the UI while keeping the real path untouched on disk. */
  {
    size_t read_index = 0;
    int write_index = 0;
    while (source[read_index] && write_index < (int) sizeof(normalized) - 1) {
      if ((unsigned char) source[read_index] == 0xe2 &&
          (unsigned char) source[read_index + 1] == 0x80 &&
          (unsigned char) source[read_index + 2] == 0xaf) {
        normalized[write_index++] = ' ';
        read_index += 3;
      } else {
        normalized[write_index++] = source[read_index++];
      }
    }
    normalized[write_index] = '\0';
    source = normalized;
  }
  length = (int) strlen(source);
  cut = length;
  if (ctx->text_width(font, source, length) <= rect.w) {
    ta_ui_label(ctx, ui, font, rect, source, color, align);
    return;
  }
  while (cut > 0) {
    int prefix;
    if (cut < length && (((unsigned char) source[cut] & 0xc0u) == 0x80u)) {
      cut--;
      continue;
    }
    prefix = cut;
    if (prefix > SPLITTER_PATH_CAPACITY - 1) {
      prefix = SPLITTER_PATH_CAPACITY - 1;
    }
    memcpy(candidate, source, (size_t) prefix);
    memcpy(candidate + prefix, ellipsis, sizeof(ellipsis));
    if (ctx->text_width(font, candidate, prefix + 3) <= rect.w) {
      copy_string(buffer, (int) sizeof(buffer), candidate);
      ta_ui_label(ctx, ui, font, rect, buffer, color, align);
      return;
    }
    cut--;
  }
  ta_ui_label(ctx, ui, font, rect, ellipsis, color, align);
}

static int draw_wrapped_text(ta_Context *ctx, const ta_Ui *ui, ta_Font font,
  ta_Rect rect, const char *text, ta_Color color, int line_height,
  int max_lines)
{
  char line[512];
  int line_length = 0;
  int lines = 0;
  const char *cursor = text;
  if (!text || !text[0] || max_lines <= 0) { return 0; }
  while (*cursor && lines < max_lines) {
    const char *word_start = cursor;
    const char *word_end;
    int word_length;
    int prefix_length;
    int candidate_length;
    char candidate[512];
    if (*cursor == '\n') {
      if (line_length > 0) {
        line[line_length] = '\0';
        ta_ui_label(ctx, ui, font,
          ta_rect(rect.x, rect.y + lines * line_height, rect.w,
            line_height), line, color, TA_UI_TEXT_LEFT);
        lines++;
        line_length = 0;
      }
      cursor++;
      continue;
    }
    while (*cursor == ' ' || *cursor == '\t') { cursor++; }
    if (!*cursor) { break; }
    if (*cursor == '\n') { continue; }
    word_start = cursor;
    while (*cursor && *cursor != ' ' && *cursor != '\t' && *cursor != '\n') {
      cursor++;
    }
    word_end = cursor;
    word_length = (int) (word_end - word_start);
    prefix_length = line_length > 0 ? line_length + 1 : 0;
    if (prefix_length + word_length >= (int) sizeof(candidate)) {
      word_length = (int) sizeof(candidate) - 1 - prefix_length;
      if (word_length < 0) { word_length = 0; }
    }
    memcpy(candidate, line, (size_t) line_length);
    if (line_length > 0) {
      candidate[line_length] = ' ';
    }
    memcpy(candidate + prefix_length, word_start, (size_t) word_length);
    candidate_length = prefix_length + word_length;
    candidate[candidate_length] = '\0';
    if (line_length > 0 &&
        ctx->text_width(font, candidate, candidate_length) > rect.w) {
      line[line_length] = '\0';
      ta_ui_label(ctx, ui, font,
        ta_rect(rect.x, rect.y + lines * line_height, rect.w, line_height),
        line, color, TA_UI_TEXT_LEFT);
      lines++;
      line_length = 0;
      if (lines >= max_lines) { break; }
      if (word_length > (int) sizeof(line) - 1) {
        word_length = (int) sizeof(line) - 1;
      }
      memcpy(line, word_start, (size_t) word_length);
      line_length = word_length;
    } else {
      memcpy(line, candidate, (size_t) candidate_length);
      line_length = candidate_length;
    }
  }
  if (line_length > 0 && lines < max_lines) {
    line[line_length] = '\0';
    ta_ui_label(ctx, ui, font,
      ta_rect(rect.x, rect.y + lines * line_height, rect.w, line_height),
      line, color, TA_UI_TEXT_LEFT);
    lines++;
  }
  return lines;
}

static void draw_card(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  int highlighted)
{
  const ta_UiTheme *t = ui->theme;
  ta_ui_frame(ctx, ui, rect,
    highlighted ? t->surface_raised : t->surface,
    highlighted ? t->brand : t->border,
    (float) t->radius_lg, t->border_width);
}

static void draw_quality_static(ta_Context *ctx, const ta_Ui *ui,
  ta_Rect rect, int selected)
{
  const ta_UiTheme *t = ui->theme;
  int index;
  int count = splitter_quality_count();
  int pad = 2;
  int cluster_width = rect.w - 4;
  ta_Rect cluster = ta_rect(rect.x + pad, rect.y + pad, cluster_width,
    rect.h - pad * 2);
  ta_ui_frame(ctx, ui, rect, t->input,
    (ta_Color) { t->border.r, t->border.g, t->border.b, 0 },
    (float) t->radius_md, 0);
  ta_ui_round_rect(ctx, cluster, (float) t->radius_sm, t->surface_raised);
  for (index = 0; index < count; index++) {
    int x = cluster.x + cluster.w * index / count;
    int next_x = cluster.x + cluster.w * (index + 1) / count;
    ta_Rect segment = ta_rect(x, cluster.y, next_x - x, cluster.h);
    ta_Rect hit = ta_rect(segment.x + 2, segment.y + 2, segment.w - 4,
      segment.h - 4);
    if (index == selected) {
      ta_ui_round_rect(ctx, hit, (float) t->radius_sm, t->surface_pressed);
    }
    ta_ui_label(ctx, ui, ui->fonts.label, segment,
      quality_labels[index < 3 ? index : 0],
      index == selected ? t->text : t->text_muted, TA_UI_TEXT_CENTER);
  }
}

static int format_limits_badge(const SplitterState *state, char *out,
  int capacity)
{
  char size_text[32];
  char seconds_text[32];
  if (fabsf(state->max_size_mb - roundf(state->max_size_mb)) < 0.01f) {
    snprintf(size_text, sizeof(size_text), "%.0f MB",
      (double) state->max_size_mb);
  } else {
    snprintf(size_text, sizeof(size_text), "%.1f MB",
      (double) state->max_size_mb);
  }
  if (fabsf(state->max_seconds - roundf(state->max_seconds)) < 0.01f) {
    snprintf(seconds_text, sizeof(seconds_text), "%.0f s",
      (double) state->max_seconds);
  } else {
    snprintf(seconds_text, sizeof(seconds_text), "%.1f s",
      (double) state->max_seconds);
  }
  return snprintf(out, (size_t) capacity, "%s \xC2\xB7 %s per clip",
    size_text, seconds_text);
}

/*============================================================================
** sections
**============================================================================*/

static void draw_header(ta_Context *ctx, const ta_Ui *ui,
  const SplitterState *state, int width)
{
  const ta_UiTheme *t = ui->theme;
  ta_Rect mark = ta_rect(WINDOW_MARGIN, 20, 36, 36);
  char badge_text[64];
  int badge_width;
  ta_ui_round_rect(ctx, mark, 10.0f, t->brand);
  draw_icon(ctx, ui, SF_ICON_SCISSORS, ta_rect(mark.x + 9, mark.y + 9, 18, 18),
    t->brand_text);
  ta_ui_label(ctx, ui, ui->fonts.title,
    ta_rect(WINDOW_MARGIN + 48, 16, width - WINDOW_MARGIN * 2 - 220, 30),
    "WhatsApp Status Splitter", t->text, TA_UI_TEXT_LEFT);
  ta_ui_label(ctx, ui, ui->fonts.small,
    ta_rect(WINDOW_MARGIN + 48, 45, width - WINDOW_MARGIN * 2 - 220, 18),
    "Split a video into ready-to-post parts \xE2\x80\x94 without crushing quality.",
    t->text_muted, TA_UI_TEXT_LEFT);
  format_limits_badge(state, badge_text, (int) sizeof(badge_text));
  badge_width = ctx->text_width(ui->fonts.label, badge_text,
    (int) strlen(badge_text)) + 26;
  if (badge_width < 120) { badge_width = 120; }
  ta_ui_badge(ctx, ui,
    ta_rect(width - WINDOW_MARGIN - badge_width, 29, badge_width, 24),
    badge_text, t->surface_raised, t->text_muted);
}

static void draw_input_card(ta_Context *ctx, const ta_Ui *ui,
  SplitterState *state, ta_Rect card)
{
  const ta_UiTheme *t = ui->theme;
  int disabled = state->is_encoding;
  int choose_clicked = 0;
  int hovered;

  if (!disabled) {
    ta_update_control(ctx, ID_INPUT_CARD, card, 0);
  }
  hovered = !disabled && ctx->hover == ID_INPUT_CARD;
  draw_card(ctx, ui, card, hovered || (state->has_input && state->has_video &&
    !state->is_done && !state->is_encoding));
  if (!state->has_input) {
    ta_Rect icon_frame = ta_rect(card.x + 24, card.y + 33, 56, 56);
    ta_ui_round_rect(ctx, icon_frame, (float) t->radius_md,
      t->surface_raised);
    draw_icon(ctx, ui, SF_ICON_FILM,
      ta_rect(icon_frame.x + 14, icon_frame.y + 14, 28, 28), t->brand);
    ta_ui_label(ctx, ui, ui->fonts.tab,
      ta_rect(card.x + 96, card.y + 30, card.w - 120 - 180, 22),
      "Drop a video here", t->text, TA_UI_TEXT_LEFT);
    ta_ui_label(ctx, ui, ui->fonts.small,
      ta_rect(card.x + 96, card.y + 54, card.w - 120 - 180, 18),
      "or click anywhere in this box to choose a file from your Mac",
      t->text_muted, TA_UI_TEXT_LEFT);
    if (button(ctx, ui,
        ta_rect(card.x + card.w - 24 - 152, card.y + 42, 152, 38),
        "Choose Video\xE2\x80\xA6", SF_ICON_FOLDER, TA_UI_BUTTON_DEFAULT,
        TA_UI_CONTROL_MD, disabled ? TA_UI_DISABLED : 0, ID_CHOOSE_VIDEO) &
        TA_RES_ACTIVE) {
      choose_clicked = 1;
    }
    if (!disabled && (ctx->mouse_released & TA_MOUSE_LEFT) &&
        ctx->mouse_pressed_id == ID_INPUT_CARD && ta_mouse_over(ctx, card)) {
      choose_clicked = 1;
    }
  } else {
    char meta[160];
    char time_text[32];
    char size_text[32];
    ta_Rect icon_frame = ta_rect(card.x + 24, card.y + 29, 64, 64);
    int text_x = card.x + 104;
    int button_width = 140;
    int text_width = card.w - 104 - 24 - button_width - 14;
    ta_Color icon_color = state->has_video ? t->brand : t->danger;
    ta_ui_round_rect(ctx, icon_frame, (float) t->radius_md,
      t->surface_raised);
    draw_icon(ctx, ui, state->has_video ? SF_ICON_FILM : SF_ICON_CLOSE,
      ta_rect(icon_frame.x + 16, icon_frame.y + 16, 32, 32), icon_color);
    text_elided(ctx, ui, ui->fonts.tab,
      ta_rect(text_x, card.y + 22, text_width, 22), state->input_name,
      t->text, TA_UI_TEXT_LEFT);
    if (state->has_video) {
      splitter_format_time(state->source_duration, time_text,
        (int) sizeof(time_text));
      format_megabytes(state->source_bytes, size_text,
        (int) sizeof(size_text));
      snprintf(meta, sizeof(meta), "%s  \xC2\xB7  %s  \xC2\xB7  %d\xC3\x97%d",
        time_text, size_text, state->source_width, state->source_height);
      ta_ui_label(ctx, ui, ui->fonts.mono,
        ta_rect(text_x, card.y + 47, text_width, 18), meta, t->text_muted,
        TA_UI_TEXT_LEFT);
      {
        char path_line[SPLITTER_PATH_CAPACITY + 32];
        snprintf(path_line, sizeof(path_line), "Save to  %s",
          state->output_dir);
        text_elided(ctx, ui, ui->fonts.small,
          ta_rect(text_x, card.y + 68, text_width, 18), path_line,
          t->text_faint, TA_UI_TEXT_LEFT);
      }
    } else {
      draw_wrapped_text(ctx, ui, ui->fonts.small,
        ta_rect(text_x, card.y + 46, text_width, 60), state->probe_error,
        t->danger, 16, 3);
    }
    if (button(ctx, ui,
        ta_rect(card.x + card.w - 24 - button_width, card.y + 44,
          button_width, 34), "Change\xE2\x80\xA6", 0, TA_UI_BUTTON_OUTLINE,
        TA_UI_CONTROL_SM, disabled ? TA_UI_DISABLED : 0, ID_CHOOSE_VIDEO) &
        TA_RES_ACTIVE) {
      choose_clicked = 1;
    }
  }
  if (choose_clicked) {
    splitter_choose_video(state);
  }
}

static void draw_settings_card(ta_Context *ctx, const ta_Ui *ui,
  SplitterState *state, ta_Rect card, int *settings_changed)
{
  const ta_UiTheme *t = ui->theme;
  const SplitterQuality *quality = splitter_quality(state->quality_index);
  int inner_x = card.x + 20;
  int inner_right = card.x + card.w - 20;
  int col_width = 168;
  int col_gap = 12;
  int helper_x = inner_x + col_width * 2 + col_gap + 24;
  int helper_width = inner_right - helper_x;
  float old_size = state->max_size_mb;
  float old_seconds = state->max_seconds;
  int old_quality = state->quality_index;
  char size_shape[32];
  char seconds_shape[32];
  char quality_line[128];
  int disabled = state->is_encoding;
  float size_value = state->max_size_mb;
  float seconds_value = state->max_seconds;
  int flags = TA_UI_PLAIN | (disabled ? TA_UI_DISABLED : 0);

  copy_string(size_shape, (int) sizeof(size_shape), state->max_size_text);
  copy_string(seconds_shape, (int) sizeof(seconds_shape),
    state->max_seconds_text);
  draw_card(ctx, ui, card, 0);

  ta_ui_label(ctx, ui, ui->fonts.small,
    ta_rect(inner_x, card.y + 18, col_width, 16), "Max file size (MB)",
    t->text_muted, TA_UI_TEXT_LEFT);
  if (ta_ui_number_input(ctx, ui,
      ta_rect(inner_x, card.y + 36, col_width, 34),
      disabled ? &size_value : &state->max_size_mb, 1.0f, 5000.0f, 1.0f, 0,
      disabled ? size_shape : state->max_size_text,
      (int) sizeof(state->max_size_text), ID_MAX_SIZE, flags) &
      TA_RES_CHANGE) {
    /* Compared below after all controls update. */
  }
  ta_ui_label(ctx, ui, ui->fonts.small,
    ta_rect(inner_x + col_width + col_gap, card.y + 18, col_width, 16),
    "Max clip length (seconds)", t->text_muted, TA_UI_TEXT_LEFT);
  if (ta_ui_number_input(ctx, ui,
      ta_rect(inner_x + col_width + col_gap, card.y + 36, col_width, 34),
      disabled ? &seconds_value : &state->max_seconds, 1.0f, 3600.0f, 1.0f,
      0, disabled ? seconds_shape : state->max_seconds_text,
      (int) sizeof(state->max_seconds_text), ID_MAX_SECONDS, flags) &
      TA_RES_CHANGE) {
    /* Compared below. */
  }

  draw_wrapped_text(ctx, ui, ui->fonts.small,
    ta_rect(helper_x, card.y + 20, helper_width, 66),
    "Quality first: when a clip would exceed the size limit, it ends earlier instead of lowering the bitrate.",
    t->text_faint, 16, 4);

  ta_ui_label(ctx, ui, ui->fonts.small,
    ta_rect(inner_x, card.y + 86, 120, 16), "Quality", t->text_muted,
    TA_UI_TEXT_LEFT);
  {
    ta_Rect toggle_rect = ta_rect(inner_x, card.y + 106,
      col_width * 2 + col_gap, 34);
    if (disabled) {
      draw_quality_static(ctx, ui, toggle_rect, state->quality_index);
    } else if (ta_ui_toggle_group(ctx, ui, toggle_rect, NULL, quality_labels,
        splitter_quality_count(), &state->quality_index, ID_QUALITY) &
        TA_RES_CHANGE) {
      /* Compared below. */
    }
  }
  snprintf(quality_line, sizeof(quality_line), "%s target", quality->summary);
  ta_ui_label(ctx, ui, ui->fonts.small,
    ta_rect(helper_x, card.y + 114, helper_width, 18), quality_line,
    t->text_muted, TA_UI_TEXT_LEFT);

  if (!disabled && (state->max_size_mb != old_size ||
      state->max_seconds != old_seconds ||
      state->quality_index != old_quality)) {
    *settings_changed = 1;
  }
}

static void draw_output_row(ta_Context *ctx, const ta_Ui *ui,
  const SplitterState *state, ta_Rect card, int y)
{
  const ta_UiTheme *t = ui->theme;
  int label_width;
  ta_Font font = ui->fonts.small;
  if (!state->output_dir[0]) { return; }
  draw_icon(ctx, ui, SF_ICON_FOLDER,
    ta_rect(card.x + 20, y, 14, 14), t->text_muted);
  label_width = ctx->text_width(font, "Save to", 7) + 10;
  ta_ui_label(ctx, ui, font,
    ta_rect(card.x + 40, y - 1, label_width, 16), "Save to", t->text_muted,
    TA_UI_TEXT_LEFT);
  text_elided(ctx, ui, font,
    ta_rect(card.x + 40 + label_width, y - 1,
      card.w - 60 - label_width, 16), state->output_dir,
    t->text, TA_UI_TEXT_LEFT);
}

static void draw_plan_idle(ta_Context *ctx, const ta_Ui *ui,
  const SplitterState *state, ta_Rect card)
{
  const ta_UiTheme *t = ui->theme;
  int inner_x = card.x + 20;
  int inner_width = card.w - 40;

  ta_ui_label(ctx, ui, ui->fonts.label,
    ta_rect(inner_x, card.y + 14, 120, 16), "Plan", t->text_muted,
    TA_UI_TEXT_LEFT);

  if (!state->has_input) {
    ta_ui_label(ctx, ui, ui->fonts.tab,
      ta_rect(inner_x, card.y + 34, inner_width, 22),
      "Choose a video to get started.", t->text, TA_UI_TEXT_LEFT);
    draw_wrapped_text(ctx, ui, ui->fonts.small,
      ta_rect(inner_x, card.y + 64, inner_width, 52),
      "Each part is kept under your size and length limits. If a clip would need heavy compression, it is split shorter instead so the picture stays sharp.",
      t->text_muted, 17, 3);
    ta_ui_label(ctx, ui, ui->fonts.small,
      ta_rect(inner_x, card.y + 142, inner_width, 18),
      "Works with .mov, .mp4 and other formats ffmpeg can read. Output is H.264 + AAC MP4.",
      t->text_faint, TA_UI_TEXT_LEFT);
    return;
  }
  if (!state->has_video) {
    char wrapped[512];
    snprintf(wrapped, sizeof(wrapped), "%s",
      state->probe_error[0] ? state->probe_error :
      "This file could not be read as a video.");
    ta_ui_label(ctx, ui, ui->fonts.tab,
      ta_rect(inner_x, card.y + 34, inner_width, 22),
      "Could not read this video.", t->text, TA_UI_TEXT_LEFT);
    draw_wrapped_text(ctx, ui, ui->fonts.small,
      ta_rect(inner_x, card.y + 64, inner_width, 72), wrapped, t->danger,
      17, 4);
    return;
  }
  if (!state->plan_valid) {
    ta_ui_label(ctx, ui, ui->fonts.tab,
      ta_rect(inner_x, card.y + 34, inner_width, 22),
      "These limits leave no room for a clip.", t->text, TA_UI_TEXT_LEFT);
    draw_wrapped_text(ctx, ui, ui->fonts.small,
      ta_rect(inner_x, card.y + 64, inner_width, 52),
      state->plan_message, t->danger, 17, 3);
    return;
  }
  {
    char time_text[32];
    char size_text[32];
    char bitrate_text[32];
    char headline[192];
    const SplitterQuality *quality = splitter_quality(state->quality_index);
    splitter_format_time(state->plan_part_seconds, time_text,
      (int) sizeof(time_text));
    format_megabytes(state->plan_estimated_bytes, size_text,
      (int) sizeof(size_text));
    format_bitrate(state->plan_video_bps, bitrate_text,
      (int) sizeof(bitrate_text));
    if (state->plan_part_count == 1) {
      snprintf(headline, sizeof(headline),
        "1 clip  \xC2\xB7  about %s  \xC2\xB7  up to %s", time_text,
        size_text);
    } else {
      snprintf(headline, sizeof(headline),
        "%d clips  \xC2\xB7  about %s each  \xC2\xB7  up to %s each",
        state->plan_part_count, time_text, size_text);
    }
    ta_ui_label(ctx, ui, ui->fonts.tab,
      ta_rect(inner_x, card.y + 33, inner_width, 22), headline, t->text,
      TA_UI_TEXT_LEFT);
    if (state->plan_quality_reduced) {
      char detail[320];
      snprintf(detail, sizeof(detail),
        "Bitrate lowered to %s so every clip still has room to play within the size limit.",
        bitrate_text);
      draw_wrapped_text(ctx, ui, ui->fonts.small,
        ta_rect(inner_x, card.y + 58, inner_width, 36), detail,
        t->text_muted, 17, 2);
    } else {
      char detail[384];
      snprintf(detail, sizeof(detail),
        "%s is kept for every clip. If a clip would hit the size limit, it ends earlier instead of lowering quality.",
        quality->summary);
      draw_wrapped_text(ctx, ui, ui->fonts.small,
        ta_rect(inner_x, card.y + 58, inner_width, 36), detail,
        t->text_muted, 17, 2);
    }
    draw_output_row(ctx, ui, state, card, card.y + 106);
    ta_ui_label(ctx, ui, ui->fonts.small,
      ta_rect(inner_x, card.y + 142, inner_width, 18),
      "H.264 + AAC  \xC2\xB7  MP4  \xC2\xB7  30 fps  \xC2\xB7  ready for WhatsApp Status",
      t->text_faint, TA_UI_TEXT_LEFT);
  }
}

static void draw_plan_encoding(ta_Context *ctx, const ta_Ui *ui,
  const SplitterState *state, ta_Rect card)
{
  const ta_UiTheme *t = ui->theme;
  int inner_x = card.x + 20;
  int inner_width = card.w - 40;
  char heading[128];
  char percent[16];
  char elapsed_text[32];
  char bitrate_text[32];
  char detail[256];
  int part = state->progress_part + 1;
  int count = state->progress_part_count > 0 ? state->progress_part_count : 1;
  int pass = state->progress_pass;
  float fraction = state->progress_fraction;
  double elapsed = state->now_seconds - state->encoding_started_at;
  int bar_x = inner_x;
  int bar_y = card.y + 48;
  int bar_w = inner_width;
  int bar_h = 12;
  int fill_w;
  ta_Font font = ui->fonts.tab;

  if (part > count) { part = count; }
  if (pass < 1) { pass = 1; }
  if (pass > 2) { pass = 2; }
  if (fraction < 0.0f) { fraction = 0.0f; }
  if (fraction > 1.0f) { fraction = 1.0f; }
  snprintf(heading, sizeof(heading),
    "Encoding clip %d of %d  \xC2\xB7  pass %d of 2", part, count, pass);
  ta_ui_label(ctx, ui, font,
    ta_rect(inner_x, card.y + 16, inner_width - 90, 20), heading, t->text,
    TA_UI_TEXT_LEFT);
  snprintf(percent, sizeof(percent), "%d%%", (int) floor(fraction * 100.0f));
  ta_ui_label(ctx, ui, ui->fonts.title,
    ta_rect(card.x + card.w - 20 - 84, card.y + 8, 84, 30), percent, t->text,
    TA_UI_TEXT_RIGHT);

  ta_ui_round_rect(ctx, ta_rect(bar_x, bar_y, bar_w, bar_h),
    (float) (bar_h / 2), t->input);
  fill_w = (int) ((float) bar_w * fraction);
  if (fraction > 0.0f && fill_w < bar_h) { fill_w = bar_h; }
  if (fill_w > bar_w) { fill_w = bar_w; }
  if (fill_w > 0) {
    ta_ui_round_rect(ctx, ta_rect(bar_x, bar_y, fill_w, bar_h),
      (float) (bar_h / 2), t->brand);
  }

  splitter_format_time(elapsed, elapsed_text, (int) sizeof(elapsed_text));
  format_bitrate(state->plan_video_bps, bitrate_text,
    (int) sizeof(bitrate_text));
  snprintf(detail, sizeof(detail), "Elapsed %s  \xC2\xB7  %s  \xC2\xB7  %d clip%s total",
    elapsed_text, bitrate_text, count, count == 1 ? "" : "s");
  ta_ui_label(ctx, ui, ui->fonts.small,
    ta_rect(inner_x, card.y + 72, inner_width, 18), detail, t->text_muted,
    TA_UI_TEXT_LEFT);
  ta_ui_label(ctx, ui, ui->fonts.small,
    ta_rect(inner_x, card.y + 92, inner_width, 18),
    "Finished clips are checked against both limits before the next one starts.",
    t->text_faint, TA_UI_TEXT_LEFT);
  draw_output_row(ctx, ui, state, card, card.y + 124);
  ta_ui_label(ctx, ui, ui->fonts.small,
    ta_rect(inner_x, card.y + 148, inner_width, 16),
    "You can keep using your Mac; encoding runs in the background.",
    t->text_faint, TA_UI_TEXT_LEFT);
}

static void draw_plan_done(ta_Context *ctx, const ta_Ui *ui,
  const SplitterState *state, ta_Rect card)
{
  const ta_UiTheme *t = ui->theme;
  int inner_x = card.x + 20;
  int inner_width = card.w - 40;
  char heading[160];
  int count = state->result_total;
  int columns = 2;
  int gap_x = 12;
  int gap_y = 5;
  int cell_w = (inner_width - gap_x) / columns;
  int cell_h = 22;
  int top = card.y + 42;
  int index;
  int shown = state->result_count;

  if (count == 1) {
    snprintf(heading, sizeof(heading), "Done \xE2\x80\x94 1 clip is ready for WhatsApp");
  } else {
    snprintf(heading, sizeof(heading),
      "Done \xE2\x80\x94 %d clips are ready for WhatsApp", count);
  }
  draw_icon(ctx, ui, SF_ICON_CHECK,
    ta_rect(inner_x, card.y + 16, 16, 16), t->brand);
  ta_ui_label(ctx, ui, ui->fonts.tab,
    ta_rect(inner_x + 24, card.y + 14, inner_width - 24, 20), heading,
    t->text, TA_UI_TEXT_LEFT);

  if (shown > SPLITTER_MAX_UI_PARTS) { shown = SPLITTER_MAX_UI_PARTS; }
  for (index = 0; index < shown; index++) {
    int column = index % columns;
    int row = index / columns;
    ta_Rect cell = ta_rect(inner_x + column * (cell_w + gap_x),
      top + row * (cell_h + gap_y), cell_w, cell_h);
    char size_text[32];
    char time_text[32];
    char right_text[80];
    const SplitterPartResult *part = &state->results[index];
    ta_ui_round_rect(ctx, cell, (float) t->radius_sm, t->surface_raised);
    ta_ui_label(ctx, ui, ui->fonts.small,
      ta_rect(cell.x + 10, cell.y, 110, cell.h), part->name, t->text,
      TA_UI_TEXT_LEFT);
    format_megabytes(part->bytes, size_text, (int) sizeof(size_text));
    splitter_format_time(part->seconds, time_text, (int) sizeof(time_text));
    snprintf(right_text, sizeof(right_text), "%s  \xC2\xB7  %s", size_text,
      time_text);
    ta_ui_label(ctx, ui, ui->fonts.mono,
      ta_rect(cell.x + 120, cell.y, cell.w - 130, cell.h), right_text,
      t->text_muted, TA_UI_TEXT_RIGHT);
  }
  if (state->result_overflow && count > shown) {
    char overflow_text[96];
    snprintf(overflow_text, sizeof(overflow_text),
      "+%d more clip%s in the output folder", count - shown,
      count - shown == 1 ? "" : "s");
    ta_ui_label(ctx, ui, ui->fonts.small,
      ta_rect(inner_x, card.y + 149, inner_width, 16), overflow_text,
      t->text_muted, TA_UI_TEXT_LEFT);
  } else {
    ta_ui_label(ctx, ui, ui->fonts.small,
      ta_rect(inner_x, card.y + 149, inner_width, 16),
      "Upload them one after another \xE2\x80\x94 every part fits the size and length limits.",
      t->text_faint, TA_UI_TEXT_LEFT);
  }
}

static void draw_plan_message(ta_Context *ctx, const ta_Ui *ui,
  const SplitterState *state, ta_Rect card, int is_error)
{
  const ta_UiTheme *t = ui->theme;
  int inner_x = card.x + 20;
  int inner_width = card.w - 40;
  if (is_error) {
    ta_ui_label(ctx, ui, ui->fonts.tab,
      ta_rect(inner_x, card.y + 16, inner_width, 20),
      "Could not finish the split.", t->text, TA_UI_TEXT_LEFT);
    draw_wrapped_text(ctx, ui, ui->fonts.small,
      ta_rect(inner_x, card.y + 44, inner_width, 100),
      state->error[0] ? state->error : "Encoding failed.", t->danger, 17, 5);
    return;
  }
  ta_ui_label(ctx, ui, ui->fonts.tab,
    ta_rect(inner_x, card.y + 16, inner_width, 20), "Cancelled.",
    t->text, TA_UI_TEXT_LEFT);
  draw_wrapped_text(ctx, ui, ui->fonts.small,
    ta_rect(inner_x, card.y + 44, inner_width, 52),
    "Any clips that finished before you cancelled were kept in the output folder.",
    t->text_muted, 17, 3);
  draw_output_row(ctx, ui, state, card, card.y + 110);
}

static void draw_plan_card(ta_Context *ctx, const ta_Ui *ui,
  const SplitterState *state, ta_Rect card)
{
  draw_card(ctx, ui, card, 0);
  if (state->is_encoding) {
    draw_plan_encoding(ctx, ui, state, card);
  } else if (state->is_done) {
    draw_plan_done(ctx, ui, state, card);
  } else if (state->error[0]) {
    draw_plan_message(ctx, ui, state, card, 1);
  } else if (state->is_cancelled) {
    draw_plan_message(ctx, ui, state, card, 0);
  } else {
    draw_plan_idle(ctx, ui, state, card);
  }
}

static void draw_footer(ta_Context *ctx, const ta_Ui *ui,
  SplitterState *state, int width, int height)
{
  const ta_UiTheme *t = ui->theme;
  int y = height - WINDOW_MARGIN - FOOTER_HEIGHT + 4;
  int button_h = FOOTER_HEIGHT;
  int split_w = 164;
  int open_w = 148;
  ta_Rect split_rect;
  ta_Rect open_rect;
  int show_open = (state->is_done || state->is_cancelled) &&
    state->output_dir[0] != '\0';

  ta_ui_label(ctx, ui, ui->fonts.small,
    ta_rect(WINDOW_MARGIN, y, width - WINDOW_MARGIN * 2 - split_w - open_w -
      48, button_h),
    "v" SPLITTER_VERSION "  \xC2\xB7  Encoded locally with ffmpeg. Nothing is uploaded.",
    t->text_faint, TA_UI_TEXT_LEFT);

  if (state->is_encoding) {
    ta_Rect cancel_rect = ta_rect(width - WINDOW_MARGIN - 122, y, 122,
      button_h);
    if (button(ctx, ui, cancel_rect, "Cancel", SF_ICON_CLOSE,
        TA_UI_BUTTON_OUTLINE, TA_UI_CONTROL_MD, 0, ID_CANCEL) &
        TA_RES_ACTIVE) {
      splitter_cancel_encoding(state);
    }
    return;
  }

  split_rect = ta_rect(width - WINDOW_MARGIN - split_w, y, split_w, button_h);
  {
    int split_flags = (!state->has_video || !state->plan_valid)
      ? TA_UI_DISABLED : 0;
    const char *label = state->is_done ? "Split Again" : "Split Video";
    if (button(ctx, ui, split_rect, label, SF_ICON_SCISSORS,
        TA_UI_BUTTON_DEFAULT, TA_UI_CONTROL_MD, split_flags, ID_SPLIT) &
        TA_RES_ACTIVE) {
      splitter_start_encoding(state);
    }
  }
  if (show_open) {
    open_rect = ta_rect(split_rect.x - 12 - open_w, y, open_w, button_h);
    if (button(ctx, ui, open_rect, "Open Folder", SF_ICON_FOLDER,
        TA_UI_BUTTON_OUTLINE, TA_UI_CONTROL_MD, 0, ID_OPEN_FOLDER) &
        TA_RES_ACTIVE) {
      splitter_open_output_folder(state);
    }
  }
}

void splitter_ui_frame(ta_Context *ctx, const ta_Ui *ui, SplitterState *state,
  int width, int height)
{
  const ta_UiTheme *t = ui->theme;
  int content_w = width - WINDOW_MARGIN * 2;
  int input_y = HEADER_HEIGHT + 8;
  int settings_y = input_y + INPUT_CARD_HEIGHT + 12;
  int plan_y = settings_y + SETTINGS_CARD_HEIGHT + 12;
  int settings_changed = 0;
  ta_Rect input_card;
  ta_Rect settings_card;
  ta_Rect plan_card;

  fill_rect(ctx, ta_rect(0, 0, width, height), t->background);
  if (width < 640 || height < 600) { return; }

  state->now_seconds = ctx->time;

  draw_header(ctx, ui, state, width);

  input_card = ta_rect(WINDOW_MARGIN, input_y, content_w, INPUT_CARD_HEIGHT);
  draw_input_card(ctx, ui, state, input_card);

  settings_card = ta_rect(WINDOW_MARGIN, settings_y, content_w,
    SETTINGS_CARD_HEIGHT);
  draw_settings_card(ctx, ui, state, settings_card, &settings_changed);

  if (settings_changed && !state->is_encoding) {
    state->is_done = 0;
    state->is_cancelled = 0;
    state->error[0] = '\0';
    state->result_count = 0;
    state->result_total = 0;
    state->result_overflow = 0;
    state->progress_fraction = 0.0f;
    splitter_refresh_plan(state);
  }

  plan_card = ta_rect(WINDOW_MARGIN, plan_y, content_w, PLAN_CARD_HEIGHT);
  draw_plan_card(ctx, ui, state, plan_card);

  draw_footer(ctx, ui, state, width, height);
}
