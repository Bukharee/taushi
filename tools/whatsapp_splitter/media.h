/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef SPLITTER_MEDIA_H
#define SPLITTER_MEDIA_H

#include <stddef.h>

/*
** Pure-C media layer for the WhatsApp status splitter.
**
** Probes an input video, plans a quality-first split under a per-clip byte
** budget and a per-clip duration budget, and encodes the parts as
** H.264/AAC MP4 files with ffmpeg (two-pass so each part lands under the byte
** budget without guessing). No UI or AppKit dependency lives here.
*/

typedef struct {
  const char *name;
  const char *summary;
  int max_width;        /* landscape bounding box width */
  int max_height;       /* landscape bounding box height */
  long long video_bps;  /* target video bitrate */
  long long audio_bps;  /* AAC audio bitrate */
} SplitterQuality;

typedef struct {
  int success;
  int has_video;
  int width;
  int height;
  double duration;
  long long source_bytes;
  char error[512];
} SplitterProbeResult;

typedef struct {
  int quality_index;
  double max_size_mb;
  double max_seconds;
} SplitterLimits;

typedef struct {
  int valid;
  int part_count;
  double part_seconds;
  double max_segment_seconds;
  long long video_bps;
  long long audio_bps;
  long long limit_bytes;
  long long estimated_part_bytes;
  int quality_reduced;
  char message[256];
} SplitterPlan;

typedef void (*SplitterProgressCallback)(void *user, int part_index,
  int part_count, int pass, double fraction, double elapsed_seconds);
typedef void (*SplitterPartCallback)(void *user, int part_index,
  const char *path, double seconds, long long bytes);

/* Locate ffmpeg and ffprobe: optional bundled bin directory first, then the
** usual Homebrew/MacPorts locations and finally PATH. Returns nonzero when
** both tools are executable. */
int splitter_media_init(const char *bundle_bin_directory);
int splitter_media_ready(void);
void splitter_media_tool_paths(char *ffmpeg_out, int ffmpeg_capacity,
  char *ffprobe_out, int ffprobe_capacity);

int splitter_quality_count(void);
const SplitterQuality *splitter_quality(int index);

int splitter_probe(const char *input_path, SplitterProbeResult *result);
int splitter_plan(double source_seconds, const SplitterLimits *limits,
  SplitterPlan *plan);

/* Encode the input into part_01.mp4, part_02.mp4, ... inside output_dir
** (which must already exist). Returns 0 on success, 2 when cancelled and 1 on
** error, with a human-readable message in error. */
int splitter_run(const char *input_path, const char *output_dir,
  double source_seconds, const SplitterLimits *limits,
  SplitterProgressCallback progress, SplitterPartCallback part_done,
  void *user, char *error, int error_capacity);

/* Thread-safe: asks the active ffmpeg process to stop. The next splitter_run
** clears the flag. */
void splitter_cancel(void);

#endif
