/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef SPLITTER_UI_H
#define SPLITTER_UI_H

#include "taushi.h"
#include "taushi_ui.h"

#define SPLITTER_MAX_UI_PARTS 8
#define SPLITTER_PATH_CAPACITY 1024

typedef struct {
  char name[96];
  double seconds;
  long long bytes;
} SplitterPartResult;

typedef struct {
  char input_path[SPLITTER_PATH_CAPACITY];
  char input_name[256];
  char output_dir[SPLITTER_PATH_CAPACITY];
  int has_input;
  int has_video;
  double source_duration;
  int source_width;
  int source_height;
  long long source_bytes;
  char probe_error[256];

  float max_size_mb;
  float max_seconds;
  int quality_index;
  char max_size_text[32];
  char max_seconds_text[32];

  int plan_valid;
  int plan_part_count;
  double plan_part_seconds;
  double plan_max_segment_seconds;
  long long plan_video_bps;
  long long plan_estimated_bytes;
  int plan_quality_reduced;
  char plan_message[256];

  int is_encoding;
  int is_done;
  int is_cancelled;
  double encoding_started_at;
  double now_seconds;
  int progress_part;
  int progress_part_count;
  int progress_pass;
  float progress_fraction;
  char error[512];

  int result_count;
  int result_total;
  int result_overflow;
  SplitterPartResult results[SPLITTER_MAX_UI_PARTS];
} SplitterState;

/* Pure state helpers (splitter_ui.c). */
void splitter_state_init(SplitterState *state);
int splitter_set_input(SplitterState *state, const char *path);
void splitter_refresh_plan(SplitterState *state);
void splitter_ui_mark_done(SplitterState *state, int result_code,
  const char *error_text);

/* Host actions implemented by main.m. */
void splitter_choose_video(SplitterState *state);
void splitter_start_encoding(SplitterState *state);
void splitter_cancel_encoding(SplitterState *state);
void splitter_open_output_folder(SplitterState *state);

/* Maps taushi component icon ids to the host SF Symbols atlas. Set this as
** ta_Ui.draw_icon with the SfIcons pointer as icon_user. */
void splitter_ui_icon_callback(void *user, ta_Context *ctx, int icon,
  ta_Rect rect, ta_Color color);

/* Draws the whole window contents in layout points. */
void splitter_ui_frame(ta_Context *ctx, const ta_Ui *ui, SplitterState *state,
  int width, int height);

#endif
