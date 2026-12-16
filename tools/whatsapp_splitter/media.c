/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#define _DARWIN_C_SOURCE 1
#define _POSIX_C_SOURCE 200809L

#include "media.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* Fraction of the byte budget the encoder aims for. Two-pass x264 lands
** within a percent or two; the remainder absorbs container overhead and
** audio priming so a part never crosses the user's limit. */
#define SIZE_SAFETY_FRACTION 0.94
#define MIN_SEGMENT_SECONDS 4.0
#define MIN_VIDEO_BPS 150000LL
#define MAX_ENCODE_ATTEMPTS 3

static char g_ffmpeg_path[PATH_MAX];
static char g_ffprobe_path[PATH_MAX];
static _Atomic int g_cancel_requested;
static _Atomic int g_active_pid;

static const SplitterQuality g_qualities[] = {
  {
    "High",
    "1080p · 8 Mbps",
    1920, 1080, 8000000LL, 128000LL
  },
  {
    "Balanced",
    "1080p · 4.5 Mbps",
    1920, 1080, 4500000LL, 128000LL
  },
  {
    "Small",
    "720p · 2.5 Mbps",
    1280, 720, 2500000LL, 128000LL
  }
};
#define QUALITY_COUNT ((int) (sizeof(g_qualities) / sizeof(g_qualities[0])))

int splitter_quality_count(void) {
  return QUALITY_COUNT;
}

const SplitterQuality *splitter_quality(int index) {
  if (index < 0) { index = 0; }
  if (index >= QUALITY_COUNT) { index = QUALITY_COUNT - 1; }
  return &g_qualities[index];
}

static int is_executable_file(const char *path) {
  struct stat info;
  if (!path || !path[0]) { return 0; }
  if (stat(path, &info) != 0) { return 0; }
  if (!S_ISREG(info.st_mode)) { return 0; }
  return access(path, X_OK) == 0;
}

static int find_tool(const char *name, const char *bundle_bin_directory,
  char *out, int capacity)
{
  static const char *const directories[] = {
    "/opt/homebrew/bin",
    "/usr/local/bin",
    "/opt/local/bin",
    "/usr/bin"
  };
  char candidate[PATH_MAX];
  const char *path_env;
  int i;

  if (bundle_bin_directory && bundle_bin_directory[0]) {
    snprintf(candidate, sizeof(candidate), "%s/%s", bundle_bin_directory,
      name);
    if (is_executable_file(candidate)) {
      snprintf(out, (size_t) capacity, "%s", candidate);
      return 1;
    }
  }
  for (i = 0; i < (int) (sizeof(directories) / sizeof(directories[0])); i++) {
    snprintf(candidate, sizeof(candidate), "%s/%s", directories[i], name);
    if (is_executable_file(candidate)) {
      snprintf(out, (size_t) capacity, "%s", candidate);
      return 1;
    }
  }
  path_env = getenv("PATH");
  if (path_env) {
    const char *cursor = path_env;
    while (*cursor) {
      const char *end = strchr(cursor, ':');
      size_t length = end ? (size_t) (end - cursor) : strlen(cursor);
      if (length > 0 && length < sizeof(candidate) - 64) {
        memcpy(candidate, cursor, length);
        candidate[length] = '\0';
        snprintf(candidate + length, sizeof(candidate) - length, "/%s",
          name);
        if (is_executable_file(candidate)) {
          snprintf(out, (size_t) capacity, "%s", candidate);
          return 1;
        }
      }
      if (!end) { break; }
      cursor = end + 1;
    }
  }
  out[0] = '\0';
  return 0;
}

int splitter_media_init(const char *bundle_bin_directory) {
  int has_ffmpeg = find_tool("ffmpeg", bundle_bin_directory,
    g_ffmpeg_path, (int) sizeof(g_ffmpeg_path));
  int has_ffprobe = find_tool("ffprobe", bundle_bin_directory,
    g_ffprobe_path, (int) sizeof(g_ffprobe_path));
  if (!has_ffmpeg) { g_ffmpeg_path[0] = '\0'; }
  if (!has_ffprobe) { g_ffprobe_path[0] = '\0'; }
  return has_ffmpeg && has_ffprobe;
}

int splitter_media_ready(void) {
  return g_ffmpeg_path[0] != '\0' && g_ffprobe_path[0] != '\0';
}

void splitter_media_tool_paths(char *ffmpeg_out, int ffmpeg_capacity,
  char *ffprobe_out, int ffprobe_capacity)
{
  if (ffmpeg_out && ffmpeg_capacity > 0) {
    snprintf(ffmpeg_out, (size_t) ffmpeg_capacity, "%s", g_ffmpeg_path);
  }
  if (ffprobe_out && ffprobe_capacity > 0) {
    snprintf(ffprobe_out, (size_t) ffprobe_capacity, "%s", g_ffprobe_path);
  }
}

/*============================================================================
** command helpers
**============================================================================*/

static void argv_add(char *argv[], int *argc, int capacity, const char *arg) {
  if (*argc < capacity - 1) {
    argv[(*argc)++] = (char *) arg;
  }
}

/* Runs argv with stdout captured into out (NUL-terminated) and stderr
** discarded. Returns the child's exit status, or -1 on process failure. */
static int run_capture(char *const argv[], char *out, int out_capacity,
  int out_bytes)
{
  int pipe_fds[2];
  pid_t pid;
  int status = 0;
  int used = 0;
  ssize_t count;
  int null_fd;

  if (out && out_capacity > 0) { out[0] = '\0'; }
  if (pipe(pipe_fds) != 0) { return -1; }
  pid = fork();
  if (pid < 0) {
    close(pipe_fds[0]);
    close(pipe_fds[1]);
    return -1;
  }
  if (pid == 0) {
    close(pipe_fds[0]);
    dup2(pipe_fds[1], STDOUT_FILENO);
    close(pipe_fds[1]);
    null_fd = open("/dev/null", O_WRONLY);
    if (null_fd >= 0) {
      dup2(null_fd, STDERR_FILENO);
      close(null_fd);
    }
    execv(argv[0], argv);
    _exit(127);
  }
  close(pipe_fds[1]);
  while (used < out_bytes) {
    count = read(pipe_fds[0], out + used, (size_t) (out_bytes - used));
    if (count > 0) {
      used += (int) count;
    } else if (count < 0 && errno == EINTR) {
      continue;
    } else {
      break;
    }
  }
  close(pipe_fds[0]);
  if (out && out_capacity > 0) {
    int terminate_at = used < out_capacity ? used : out_capacity - 1;
    if (terminate_at < 0) { terminate_at = 0; }
    out[terminate_at] = '\0';
  }
  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR) { return -1; }
  }
  if (WIFEXITED(status)) { return WEXITSTATUS(status); }
  return -1;
}

static int run_probe(const char *input_path, SplitterProbeResult *result,
  char *error, int error_capacity)
{
  char *argv[24];
  int argc = 0;
  char output[4096];
  int status;
  const char *line;
  const char *value;
  double duration = 0.0;
  int width = 0;
  int height = 0;

  if (!splitter_media_ready()) {
    snprintf(error, (size_t) error_capacity,
      "ffmpeg and ffprobe were not found on this Mac.");
    return 0;
  }
  argv_add(argv, &argc, 24, g_ffprobe_path);
  argv_add(argv, &argc, 24, "-v");
  argv_add(argv, &argc, 24, "error");
  argv_add(argv, &argc, 24, "-select_streams");
  argv_add(argv, &argc, 24, "v:0");
  argv_add(argv, &argc, 24, "-show_entries");
  argv_add(argv, &argc, 24, "stream=width,height:format=duration");
  argv_add(argv, &argc, 24, "-of");
  argv_add(argv, &argc, 24, "default=noprint_wrappers=1");
  argv_add(argv, &argc, 24, input_path);
  argv[argc] = NULL;

  status = run_capture(argv, output, (int) sizeof(output),
    (int) sizeof(output) - 1);
  if (status != 0) {
    snprintf(error, (size_t) error_capacity,
      "This file could not be read as a video.");
    return 0;
  }
  line = output;
  while (line && *line) {
    const char *next = strchr(line, '\n');
    if (strncmp(line, "width=", 6) == 0) {
      width = atoi(line + 6);
    } else if (strncmp(line, "height=", 7) == 0) {
      height = atoi(line + 7);
    } else if (strncmp(line, "duration=", 9) == 0) {
      value = line + 9;
      if (strncmp(value, "N/A", 3) != 0) {
        duration = strtod(value, NULL);
      }
    }
    line = next ? next + 1 : NULL;
  }

  /* Some streams lack width/height on the selected stream entry or the
  ** container has no format duration; retry with separate simple probes. */
  if (duration <= 0.0) {
    argc = 0;
    argv_add(argv, &argc, 24, g_ffprobe_path);
    argv_add(argv, &argc, 24, "-v");
    argv_add(argv, &argc, 24, "error");
    argv_add(argv, &argc, 24, "-show_entries");
    argv_add(argv, &argc, 24, "format=duration");
    argv_add(argv, &argc, 24, "-of");
    argv_add(argv, &argc, 24, "default=noprint_wrappers=1:nokey=1");
    argv_add(argv, &argc, 24, input_path);
    argv[argc] = NULL;
    if (run_capture(argv, output, (int) sizeof(output),
        (int) sizeof(output) - 1) == 0) {
      duration = strtod(output, NULL);
    }
  }
  result->duration = duration;
  result->width = width;
  result->height = height;
  result->has_video = width > 0 && height > 0;
  if (!result->has_video) {
    snprintf(error, (size_t) error_capacity,
      "No video stream was found in this file.");
    return 0;
  }
  if (!(duration > 0.0)) {
    snprintf(error, (size_t) error_capacity,
      "The video duration could not be read.");
    return 0;
  }
  return 1;
}

int splitter_probe(const char *input_path, SplitterProbeResult *result) {
  struct stat info;
  int ok;
  if (!result) { return 0; }
  memset(result, 0, sizeof(*result));
  if (!input_path || !input_path[0]) {
    snprintf(result->error, sizeof(result->error), "No video was chosen.");
    return 0;
  }
  if (stat(input_path, &info) != 0 || !S_ISREG(info.st_mode)) {
    snprintf(result->error, sizeof(result->error),
      "The chosen file could not be opened.");
    return 0;
  }
  result->source_bytes = (long long) info.st_size;
  ok = run_probe(input_path, result, result->error,
    (int) sizeof(result->error));
  result->success = ok;
  return ok;
}

/*============================================================================
** planning
**============================================================================*/

int splitter_plan(double source_seconds, const SplitterLimits *limits,
  SplitterPlan *plan)
{
  const SplitterQuality *quality;
  double limit_bytes;
  double usable_bits;
  double audio_bps;
  long long video_bps;
  double max_by_size;
  double max_segment;
  int part_count;
  double part_seconds;

  if (!plan) { return 0; }
  memset(plan, 0, sizeof(*plan));
  if (!limits) {
    snprintf(plan->message, sizeof(plan->message), "Missing limits.");
    return 0;
  }
  if (!(limits->max_size_mb >= 1.0f) || limits->max_size_mb > 5000.0f) {
    snprintf(plan->message, sizeof(plan->message),
      "Max file size must be between 1 and 5000 MB.");
    return 0;
  }
  if (!(limits->max_seconds >= 1.0f) || limits->max_seconds > 3600.0f) {
    snprintf(plan->message, sizeof(plan->message),
      "Max clip length must be between 1 and 3600 seconds.");
    return 0;
  }
  if (!(source_seconds > 0.0)) {
    snprintf(plan->message, sizeof(plan->message),
      "Choose a video to see the split plan.");
    return 0;
  }

  quality = splitter_quality(limits->quality_index);
  limit_bytes = limits->max_size_mb * 1000000.0;
  usable_bits = limit_bytes * 8.0 * SIZE_SAFETY_FRACTION;
  audio_bps = (double) quality->audio_bps;
  video_bps = quality->video_bps;
  max_by_size = usable_bits / ((double) video_bps + audio_bps);
  max_segment = (double) limits->max_seconds < max_by_size
    ? (double) limits->max_seconds : max_by_size;

  /* The user prefers shorter clips over crushed quality. Only when even a
  ** minimum-length clip could not fit the chosen quality bitrate do we lower
  ** the bitrate, and never below a floor that keeps the video watchable. */
  if (max_segment < MIN_SEGMENT_SECONDS) {
    double target_seconds = (double) limits->max_seconds < MIN_SEGMENT_SECONDS
      ? (double) limits->max_seconds : MIN_SEGMENT_SECONDS;
    double budget = usable_bits / target_seconds - audio_bps;
    if (budget < (double) MIN_VIDEO_BPS) {
      snprintf(plan->message, sizeof(plan->message),
        "Size limit is too small for a readable clip. Raise it or pick Small.");
      return 0;
    }
    if (budget < (double) video_bps) {
      video_bps = (long long) budget;
      plan->quality_reduced = 1;
    }
    max_segment = target_seconds;
  }

  if (max_segment < 0.5) {
    snprintf(plan->message, sizeof(plan->message),
      "Size limit is too small for these settings.");
    return 0;
  }

  part_count = (int) ceil(source_seconds / max_segment - 1e-9);
  if (part_count < 1) { part_count = 1; }
  part_seconds = source_seconds / (double) part_count;

  plan->valid = 1;
  plan->part_count = part_count;
  plan->part_seconds = part_seconds;
  plan->max_segment_seconds = max_segment;
  plan->video_bps = video_bps;
  plan->audio_bps = quality->audio_bps;
  plan->limit_bytes = (long long) limit_bytes;
  plan->estimated_part_bytes = (long long)
    (((double) video_bps + audio_bps) / 8.0 * part_seconds);
  snprintf(plan->message, sizeof(plan->message), "%s", quality->summary);
  return 1;
}

void splitter_cancel(void) {
  int pid;
  atomic_store(&g_cancel_requested, 1);
  pid = atomic_load(&g_active_pid);
  if (pid > 0) {
    kill((pid_t) pid, SIGTERM);
  }
}

/*============================================================================
** encoding
**============================================================================*/

static void trim_trailing_newline(char *text) {
  size_t length = strlen(text);
  while (length > 0 &&
      (text[length - 1] == '\n' || text[length - 1] == '\r' ||
       text[length - 1] == ' ' || text[length - 1] == '\t')) {
    text[--length] = '\0';
  }
}

static void read_error_log(const char *path, char *error, int capacity) {
  FILE *file = fopen(path, "r");
  char line[512];
  char last[512];
  last[0] = '\0';
  if (!file) { return; }
  while (fgets(line, (int) sizeof(line), file)) {
    trim_trailing_newline(line);
    if (line[0]) {
      snprintf(last, sizeof(last), "%s", line);
    }
  }
  fclose(file);
  if (last[0]) {
    snprintf(error, (size_t) capacity, "ffmpeg: %s", last);
  }
}

static void build_scale_filter(char *out, size_t capacity,
  const SplitterQuality *quality)
{
  snprintf(out, capacity,
    "fps=30,scale=w='if(gte(iw,ih),min(iw,%d),min(iw,%d))'"
    ":h='if(gte(iw,ih),min(ih,%d),min(ih,%d))'"
    ":force_original_aspect_ratio=decrease:force_divisible_by=2",
    quality->max_width, quality->max_height,
    quality->max_height, quality->max_width);
}

/* Runs one ffmpeg pass. Returns 0 on success, 2 if cancelled, 1 on error. */
static int run_ffmpeg_pass(const char *input_path, const char *output_path,
  double start_seconds, double duration_seconds, const char *filter,
  long long video_bps, int pass, const char *passlog_prefix,
  const char *error_log_path, int part_index, int part_count,
  SplitterProgressCallback progress, void *user,
  char *error, int error_capacity)
{
  char start_arg[32];
  char duration_arg[32];
  char bitrate_arg[32];
  char maxrate_arg[32];
  char bufsize_arg[32];
  char pass_arg[8];
  char *argv[64];
  int argc = 0;
  int pipe_fds[2];
  int error_fd;
  pid_t pid;
  int status = 0;
  FILE *stream;
  char line[512];
  double last_seconds = 0.0;
  long long maxrate = video_bps * 3 / 2;
  long long bufsize = video_bps * 3;

  snprintf(start_arg, sizeof(start_arg), "%.3f", start_seconds);
  snprintf(duration_arg, sizeof(duration_arg), "%.3f", duration_seconds);
  snprintf(bitrate_arg, sizeof(bitrate_arg), "%lld", video_bps);
  snprintf(maxrate_arg, sizeof(maxrate_arg), "%lld", maxrate);
  snprintf(bufsize_arg, sizeof(bufsize_arg), "%lld", bufsize);
  snprintf(pass_arg, sizeof(pass_arg), "%d", pass);

  error_fd = open(error_log_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (error_fd < 0) {
    snprintf(error, (size_t) error_capacity,
      "Could not create a temporary log file.");
    return 1;
  }
  if (pipe(pipe_fds) != 0) {
    close(error_fd);
    snprintf(error, (size_t) error_capacity, "Could not start ffmpeg.");
    return 1;
  }
  pid = fork();
  if (pid < 0) {
    close(pipe_fds[0]);
    close(pipe_fds[1]);
    close(error_fd);
    snprintf(error, (size_t) error_capacity, "Could not start ffmpeg.");
    return 1;
  }
  if (pid == 0) {
    close(pipe_fds[0]);
    dup2(pipe_fds[1], STDOUT_FILENO);
    dup2(error_fd, STDERR_FILENO);
    close(pipe_fds[1]);
    if (error_fd > 2) { close(error_fd); }

    argv_add(argv, &argc, 64, g_ffmpeg_path);
    argv_add(argv, &argc, 64, "-hide_banner");
    argv_add(argv, &argc, 64, "-loglevel");
    argv_add(argv, &argc, 64, "error");
    argv_add(argv, &argc, 64, "-nostdin");
    argv_add(argv, &argc, 64, "-y");
    argv_add(argv, &argc, 64, "-ss");
    argv_add(argv, &argc, 64, start_arg);
    argv_add(argv, &argc, 64, "-t");
    argv_add(argv, &argc, 64, duration_arg);
    argv_add(argv, &argc, 64, "-i");
    argv_add(argv, &argc, 64, input_path);
    argv_add(argv, &argc, 64, "-map");
    argv_add(argv, &argc, 64, "0:v:0");
    if (pass == 2) {
      argv_add(argv, &argc, 64, "-map");
      argv_add(argv, &argc, 64, "0:a:0?");
    }
    argv_add(argv, &argc, 64, "-vf");
    argv_add(argv, &argc, 64, filter);
    argv_add(argv, &argc, 64, "-c:v");
    argv_add(argv, &argc, 64, "libx264");
    argv_add(argv, &argc, 64, "-preset");
    argv_add(argv, &argc, 64, "medium");
    argv_add(argv, &argc, 64, "-profile:v");
    argv_add(argv, &argc, 64, "high");
    argv_add(argv, &argc, 64, "-pix_fmt");
    argv_add(argv, &argc, 64, "yuv420p");
    argv_add(argv, &argc, 64, "-b:v");
    argv_add(argv, &argc, 64, bitrate_arg);
    argv_add(argv, &argc, 64, "-maxrate");
    argv_add(argv, &argc, 64, maxrate_arg);
    argv_add(argv, &argc, 64, "-bufsize");
    argv_add(argv, &argc, 64, bufsize_arg);
    argv_add(argv, &argc, 64, "-pass");
    argv_add(argv, &argc, 64, pass_arg);
    argv_add(argv, &argc, 64, "-passlogfile");
    argv_add(argv, &argc, 64, passlog_prefix);
    if (pass == 1) {
      argv_add(argv, &argc, 64, "-an");
    } else {
      argv_add(argv, &argc, 64, "-c:a");
      argv_add(argv, &argc, 64, "aac");
      argv_add(argv, &argc, 64, "-b:a");
      argv_add(argv, &argc, 64, "128k");
      argv_add(argv, &argc, 64, "-ac");
      argv_add(argv, &argc, 64, "2");
      argv_add(argv, &argc, 64, "-movflags");
      argv_add(argv, &argc, 64, "+faststart");
    }
    argv_add(argv, &argc, 64, "-progress");
    argv_add(argv, &argc, 64, "pipe:1");
    argv_add(argv, &argc, 64, "-nostats");
    if (pass == 1) {
      argv_add(argv, &argc, 64, "-f");
      argv_add(argv, &argc, 64, "null");
      argv_add(argv, &argc, 64, "/dev/null");
    } else {
      argv_add(argv, &argc, 64, output_path);
    }
    argv[argc] = NULL;
    execv(argv[0], argv);
    _exit(127);
  }

  close(pipe_fds[1]);
  close(error_fd);
  atomic_store(&g_active_pid, (int) pid);
  if (atomic_load(&g_cancel_requested)) {
    kill(pid, SIGTERM);
  }
  stream = fdopen(pipe_fds[0], "r");
  if (stream) {
    while (fgets(line, (int) sizeof(line), stream)) {
      const char *value = NULL;
      if (strncmp(line, "out_time_us=", 12) == 0) {
        value = line + 12;
      } else if (strncmp(line, "out_time_ms=", 12) == 0) {
        value = line + 12;
      }
      if (value) {
        double seconds = strtod(value, NULL) / 1000000.0;
        double fraction;
        if (seconds < 0.0) { seconds = 0.0; }
        if (seconds >= last_seconds) { last_seconds = seconds; }
        fraction = duration_seconds > 0.0
          ? last_seconds / duration_seconds : 0.0;
        if (fraction < 0.0) { fraction = 0.0; }
        if (fraction > 1.0) { fraction = 1.0; }
        if (progress) {
          progress(user, part_index, part_count, pass, fraction,
            last_seconds);
        }
      }
    }
    fclose(stream);
  } else {
    close(pipe_fds[0]);
  }
  atomic_store(&g_active_pid, 0);
  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR) {
      snprintf(error, (size_t) error_capacity, "ffmpeg did not finish.");
      return 1;
    }
  }
  if (atomic_load(&g_cancel_requested)) {
    return 2;
  }
  if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
    if (progress) {
      progress(user, part_index, part_count, pass, 1.0, duration_seconds);
    }
    return 0;
  }
  snprintf(error, (size_t) error_capacity,
    "ffmpeg failed while encoding part %d.", part_index + 1);
  read_error_log(error_log_path, error, error_capacity);
  return 1;
}

static long long file_size_bytes(const char *path) {
  struct stat info;
  if (stat(path, &info) != 0) { return -1; }
  return (long long) info.st_size;
}

int splitter_run(const char *input_path, const char *output_dir,
  double source_seconds, const SplitterLimits *limits,
  SplitterProgressCallback progress, SplitterPartCallback part_done,
  void *user, char *error, int error_capacity)
{
  SplitterPlan plan;
  const SplitterQuality *quality;
  char temp_root[PATH_MAX];
  char temp_dir[PATH_MAX];
  char passlog_prefix[PATH_MAX];
  char error_log_path[PATH_MAX];
  char filter[512];
  const char *tmp;
  int part_index;
  int result = 0;

  if (error && error_capacity > 0) { error[0] = '\0'; }
  atomic_store(&g_cancel_requested, 0);
  atomic_store(&g_active_pid, 0);
  if (!splitter_media_ready()) {
    snprintf(error, (size_t) error_capacity,
      "ffmpeg and ffprobe were not found on this Mac.");
    return 1;
  }
  if (!splitter_plan(source_seconds, limits, &plan)) {
    snprintf(error, (size_t) error_capacity, "%s", plan.message);
    return 1;
  }
  quality = splitter_quality(limits->quality_index);
  build_scale_filter(filter, sizeof(filter), quality);

  tmp = getenv("TMPDIR");
  if (!tmp || !tmp[0]) { tmp = "/tmp"; }
  snprintf(temp_root, sizeof(temp_root), "%s", tmp);
  {
    size_t length = strlen(temp_root);
    while (length > 1 && temp_root[length - 1] == '/') {
      temp_root[--length] = '\0';
    }
  }
  snprintf(temp_dir, sizeof(temp_dir), "%s/wa_split_XXXXXX", temp_root);
  if (!mkdtemp(temp_dir)) {
    snprintf(error, (size_t) error_capacity,
      "Could not create a temporary folder for ffmpeg passes.");
    return 1;
  }
  snprintf(passlog_prefix, sizeof(passlog_prefix), "%s/pass", temp_dir);
  snprintf(error_log_path, sizeof(error_log_path), "%s/ffmpeg.log", temp_dir);

  for (part_index = 0; part_index < plan.part_count; part_index++) {
    char output_path[PATH_MAX];
    double start = (double) part_index * plan.part_seconds;
    double duration = plan.part_count == 1 ? source_seconds
      : plan.part_seconds;
    long long video_bps = plan.video_bps;
    long long bytes = 0;
    int attempt;
    int pass_result = 1;

    if (part_index == plan.part_count - 1) {
      duration = source_seconds - start;
      if (duration <= 0.0) { duration = plan.part_seconds; }
    }
    snprintf(output_path, sizeof(output_path), "%s/part_%02d.mp4",
      output_dir, part_index + 1);

    for (attempt = 0; attempt < MAX_ENCODE_ATTEMPTS; attempt++) {
      pass_result = run_ffmpeg_pass(input_path, output_path, start, duration,
        filter, video_bps, 1, passlog_prefix, error_log_path, part_index,
        plan.part_count, progress, user, error, error_capacity);
      if (pass_result != 0) { break; }
      pass_result = run_ffmpeg_pass(input_path, output_path, start, duration,
        filter, video_bps, 2, passlog_prefix, error_log_path, part_index,
        plan.part_count, progress, user, error, error_capacity);
      if (pass_result != 0) { break; }
      bytes = file_size_bytes(output_path);
      if (bytes > 0 && bytes <= plan.limit_bytes) { break; }
      if (bytes <= 0) {
        snprintf(error, (size_t) error_capacity,
          "ffmpeg did not produce part %d.", part_index + 1);
        pass_result = 1;
        break;
      }
      if (attempt == MAX_ENCODE_ATTEMPTS - 1) {
        snprintf(error, (size_t) error_capacity,
          "Part %d is still above the size limit after retrying.",
          part_index + 1);
        pass_result = 1;
        break;
      }
      /* Two-pass landed slightly above the budget (rare). Retry with a
      ** proportional bitrate cut; the shorter clip keeps its resolution. */
      {
        double ratio = ((double) plan.limit_bytes * 0.95 /
          (double) bytes) * 0.97;
        double next_bps = (double) video_bps * ratio;
        if (next_bps < (double) MIN_VIDEO_BPS) {
          next_bps = (double) MIN_VIDEO_BPS;
        }
        video_bps = (long long) next_bps;
      }
      pass_result = 1;
    }
    if (pass_result == 2) {
      unlink(output_path);
      result = 2;
      snprintf(error, (size_t) error_capacity, "Encoding was cancelled.");
      break;
    }
    if (pass_result != 0) {
      result = 1;
      break;
    }
    if (part_done) {
      part_done(user, part_index, output_path, duration, bytes);
    }
  }

  unlink(error_log_path);
  {
    char log_path[PATH_MAX];
    snprintf(log_path, sizeof(log_path), "%s-0.log", passlog_prefix);
    unlink(log_path);
    snprintf(log_path, sizeof(log_path), "%s-0.log.mbtree", passlog_prefix);
    unlink(log_path);
    snprintf(log_path, sizeof(log_path), "%s-0.log.temp", passlog_prefix);
    unlink(log_path);
  }
  rmdir(temp_dir);
  return result;
}
