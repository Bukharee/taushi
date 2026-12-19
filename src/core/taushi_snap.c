/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <math.h>

#include "taushi_snap.h"

/*============================================================================
** per-axis pixel snapping
**============================================================================*/

static double snap_valid_scale(float scale)
{
  if (!(scale > 0.0f)) { return 1.0; }
  return (double) scale;
}

static int snap_policy_has_pixel_axis(ta_SnapPolicy policy)
{
  return policy.horizontal == TA_SNAP_AXIS_PIXEL ||
    policy.vertical == TA_SNAP_AXIS_PIXEL;
}

/* Nearest device pixel, ties toward positive infinity. */
static double snap_device_edge(double logical_coordinate, double scale)
{
  return floor(logical_coordinate * scale + 0.5);
}

static double snap_device_extent(double logical_extent, double scale)
{
  double device_extent = snap_device_edge(logical_extent, scale);
  if (logical_extent > 0.0 && device_extent < 1.0) {
    device_extent = 1.0;
  } else if (logical_extent < 0.0 && device_extent > -1.0) {
    device_extent = -1.0;
  }
  return device_extent;
}

static void snap_rect_axis(double origin, double extent, double scale,
  double *device_origin, double *device_extent)
{
  double start = snap_device_edge(origin, scale);
  double end = snap_device_edge(origin + extent, scale);
  if (extent > 0.0 && end <= start) {
    end = start + 1.0;
  } else if (extent < 0.0 && end >= start) {
    end = start - 1.0;
  }
  *device_origin = start;
  *device_extent = end - start;
}

ta_SnapPolicy ta_snap_policy_continuous(void)
{
  ta_SnapPolicy policy;
  policy.horizontal = TA_SNAP_AXIS_CONTINUOUS;
  policy.vertical = TA_SNAP_AXIS_CONTINUOUS;
  return policy;
}

ta_SnapPolicy ta_snap_policy_pixels(void)
{
  ta_SnapPolicy policy;
  policy.horizontal = TA_SNAP_AXIS_PIXEL;
  policy.vertical = TA_SNAP_AXIS_PIXEL;
  return policy;
}

ta_SnapPolicy ta_snap_policy_make(ta_SnapAxisPolicy horizontal,
  ta_SnapAxisPolicy vertical)
{
  ta_SnapPolicy policy;
  policy.horizontal = horizontal;
  policy.vertical = vertical;
  return policy;
}

ta_SnapPoint ta_snap_point(ta_SnapPolicy policy, float scale,
  ta_SnapPoint point)
{
  double valid_scale = snap_valid_scale(scale);
  if (policy.horizontal == TA_SNAP_AXIS_PIXEL) {
    point.x = (float) (snap_device_edge(point.x, valid_scale) / valid_scale);
  }
  if (policy.vertical == TA_SNAP_AXIS_PIXEL) {
    point.y = (float) (snap_device_edge(point.y, valid_scale) / valid_scale);
  }
  return point;
}

ta_SnapSize ta_snap_size(ta_SnapPolicy policy, float scale, ta_SnapSize size)
{
  double valid_scale = snap_valid_scale(scale);
  if (policy.horizontal == TA_SNAP_AXIS_PIXEL) {
    size.width = (float) (snap_device_extent(size.width, valid_scale) /
      valid_scale);
  }
  if (policy.vertical == TA_SNAP_AXIS_PIXEL) {
    size.height = (float) (snap_device_extent(size.height, valid_scale) /
      valid_scale);
  }
  return size;
}

ta_SnapRect ta_snap_rect(ta_SnapPolicy policy, float scale, ta_SnapRect rect)
{
  double valid_scale = snap_valid_scale(scale);
  if (policy.horizontal == TA_SNAP_AXIS_PIXEL) {
    double device_origin;
    double device_extent;
    snap_rect_axis(rect.x, rect.width, valid_scale, &device_origin,
      &device_extent);
    rect.x = (float) (device_origin / valid_scale);
    rect.width = (float) (device_extent / valid_scale);
  }
  if (policy.vertical == TA_SNAP_AXIS_PIXEL) {
    double device_origin;
    double device_extent;
    snap_rect_axis(rect.y, rect.height, valid_scale, &device_origin,
      &device_extent);
    rect.y = (float) (device_origin / valid_scale);
    rect.height = (float) (device_extent / valid_scale);
  }
  return rect;
}

ta_SnapDevicePoint ta_snap_point_to_device(ta_SnapPolicy policy, float scale,
  ta_SnapPoint point)
{
  double valid_scale = snap_valid_scale(scale);
  ta_SnapDevicePoint result;
  if (policy.horizontal == TA_SNAP_AXIS_PIXEL) {
    result.x = (float) snap_device_edge(point.x, valid_scale);
  } else {
    result.x = (float) ((double) point.x * valid_scale);
  }
  if (policy.vertical == TA_SNAP_AXIS_PIXEL) {
    result.y = (float) snap_device_edge(point.y, valid_scale);
  } else {
    result.y = (float) ((double) point.y * valid_scale);
  }
  return result;
}

ta_SnapDeviceSize ta_snap_size_to_device(ta_SnapPolicy policy, float scale,
  ta_SnapSize size)
{
  double valid_scale = snap_valid_scale(scale);
  ta_SnapDeviceSize result;
  if (policy.horizontal == TA_SNAP_AXIS_PIXEL) {
    result.width = (float) snap_device_extent(size.width, valid_scale);
  } else {
    result.width = (float) ((double) size.width * valid_scale);
  }
  if (policy.vertical == TA_SNAP_AXIS_PIXEL) {
    result.height = (float) snap_device_extent(size.height, valid_scale);
  } else {
    result.height = (float) ((double) size.height * valid_scale);
  }
  return result;
}

ta_SnapDeviceRect ta_snap_rect_to_device(ta_SnapPolicy policy, float scale,
  ta_SnapRect rect)
{
  double valid_scale = snap_valid_scale(scale);
  ta_SnapDeviceRect result;
  if (policy.horizontal == TA_SNAP_AXIS_PIXEL) {
    double device_origin;
    double device_extent;
    snap_rect_axis(rect.x, rect.width, valid_scale, &device_origin,
      &device_extent);
    result.x = (float) device_origin;
    result.width = (float) device_extent;
  } else {
    result.x = (float) ((double) rect.x * valid_scale);
    result.width = (float) ((double) rect.width * valid_scale);
  }
  if (policy.vertical == TA_SNAP_AXIS_PIXEL) {
    double device_origin;
    double device_extent;
    snap_rect_axis(rect.y, rect.height, valid_scale, &device_origin,
      &device_extent);
    result.y = (float) device_origin;
    result.height = (float) device_extent;
  } else {
    result.y = (float) ((double) rect.y * valid_scale);
    result.height = (float) ((double) rect.height * valid_scale);
  }
  return result;
}

float ta_snap_border_width(ta_SnapPolicy policy, float scale,
  float border_width)
{
  double valid_scale = snap_valid_scale(scale);
  if (!(border_width > 0.0f)) { return 0.0f; }
  if (!snap_policy_has_pixel_axis(policy)) { return border_width; }
  return (float) (snap_device_extent((double) border_width, valid_scale) /
    valid_scale);
}

ta_SnapBorderRect ta_snap_border_rect(ta_SnapPolicy policy, float scale,
  ta_SnapRect rect, float border_width)
{
  ta_SnapBorderRect result;
  result.outer = ta_snap_rect(policy, scale, rect);
  result.border_width = ta_snap_border_width(policy, scale, border_width);
  result.inner = result.outer;
  result.inner.x += result.border_width;
  result.inner.y += result.border_width;
  result.inner.width -= result.border_width * 2.0f;
  result.inner.height -= result.border_width * 2.0f;
  if (result.inner.width < 0.0f) { result.inner.width = 0.0f; }
  if (result.inner.height < 0.0f) { result.inner.height = 0.0f; }
  return result;
}

ta_SnapPoint ta_snap_emit_point(ta_SnapPolicy policy, float scale,
  ta_SnapPoint point)
{
  return ta_snap_point(policy, scale, point);
}

ta_SnapRect ta_snap_emit_rect(ta_SnapPolicy policy, float scale,
  ta_SnapRect rect)
{
  return ta_snap_rect(policy, scale, rect);
}

void ta_snap_emit_vertex(ta_SnapPolicy policy, float scale,
  ta_Vertex *vertex)
{
  ta_SnapPoint point;
  if (!vertex) { return; }
  point.x = vertex->x;
  point.y = vertex->y;
  point = ta_snap_point(policy, scale, point);
  vertex->x = point.x;
  vertex->y = point.y;
}

void ta_snap_emit_command(ta_SnapPolicy policy, float scale,
  ta_GpuCommand *command)
{
  ta_SnapRect rect;
  if (!command) { return; }
  rect.x = command->x;
  rect.y = command->y;
  rect.width = command->w;
  rect.height = command->h;
  rect = ta_snap_rect(policy, scale, rect);
  command->x = rect.x;
  command->y = rect.y;
  command->w = rect.width;
  command->h = rect.height;
}

ta_SnapPoint ta_snap_animation_endpoint(ta_SnapPolicy policy, float scale,
  ta_SnapPoint endpoint)
{
  return ta_snap_point(policy, scale, endpoint);
}

ta_SnapRect ta_snap_animation_rect(ta_SnapPolicy policy, float scale,
  ta_SnapRect rect)
{
  return ta_snap_rect(policy, scale, rect);
}

/*============================================================================
** latch snapping interaction
**============================================================================*/

static void snap_release_latch(ta_SnapState *state)
{
  state->is_latched = 0;
  state->latched_id = 0;
}

void ta_snap_reset(ta_SnapState *state)
{
  if (!state) { return; }
  *state = (ta_SnapState) { 0 };
}

void ta_snap_set_thresholds(ta_SnapState *state, double acquire_threshold,
  double break_threshold)
{
  if (!state) { return; }
  if (!(acquire_threshold > 0.0)) { acquire_threshold = 0.0; }
  if (!(break_threshold > 0.0)) { break_threshold = 0.0; }
  if (break_threshold < acquire_threshold) {
    break_threshold = acquire_threshold;
  }
  state->acquire_threshold = acquire_threshold;
  state->break_threshold = break_threshold;
}

void ta_snap_begin(ta_SnapState *state, double acquire_threshold,
  double break_threshold)
{
  if (!state) { return; }
  ta_snap_set_thresholds(state, acquire_threshold, break_threshold);
  state->is_enabled = 1;
  state->is_active = 1;
  snap_release_latch(state);
}

void ta_snap_end(ta_SnapState *state)
{
  if (!state) { return; }
  state->is_active = 0;
  snap_release_latch(state);
}

void ta_snap_set_enabled(ta_SnapState *state, int is_enabled)
{
  if (!state) { return; }
  state->is_enabled = is_enabled ? 1 : 0;
  if (!state->is_enabled) { snap_release_latch(state); }
}

int ta_snap_is_enabled(const ta_SnapState *state)
{
  return state && state->is_enabled ? 1 : 0;
}

int ta_snap_is_latched(const ta_SnapState *state)
{
  return state && state->is_latched ? 1 : 0;
}

static ta_SnapResult snap_raw_result(double position)
{
  ta_SnapResult result;
  result.snapped_position = position;
  result.target_id = 0;
  result.has_target = 0;
  result.is_latched = 0;
  result.is_breakthrough = 0;
  return result;
}

static ta_SnapResult snap_latched_result(const ta_SnapTarget *target)
{
  ta_SnapResult result;
  result.snapped_position = target->position;
  result.target_id = target->id;
  result.has_target = 1;
  result.is_latched = 1;
  result.is_breakthrough = 0;
  return result;
}

ta_SnapResult ta_snap_update(ta_SnapState *state, double position,
  const ta_SnapTarget *targets, int target_count)
{
  int has_targets = targets != NULL && target_count > 0;
  if (!state) { return snap_raw_result(position); }
  if (!state->is_active || !state->is_enabled) {
    snap_release_latch(state);
    return snap_raw_result(position);
  }

  if (state->is_latched) {
    const ta_SnapTarget *latched_target = NULL;
    int index;
    if (has_targets) {
      for (index = 0; index < target_count; index++) {
        if (targets[index].id == state->latched_id) {
          latched_target = &targets[index];
          break;
        }
      }
    }
    if (!latched_target) {
      snap_release_latch(state);
      return snap_raw_result(position);
    }
    if (fabs(position - latched_target->position) > state->break_threshold) {
      snap_release_latch(state);
      {
        ta_SnapResult result = snap_raw_result(position);
        result.is_breakthrough = 1;
        return result;
      }
    }
    return snap_latched_result(latched_target);
  }

  if (!has_targets) { return snap_raw_result(position); }

  {
    int found = 0;
    double best_distance = 0.0;
    const ta_SnapTarget *best_target = NULL;
    int index;
    for (index = 0; index < target_count; index++) {
      double distance = fabs(position - targets[index].position);
      if (!(distance <= state->acquire_threshold)) { continue; }
      if (!found || distance < best_distance ||
          (distance == best_distance &&
            targets[index].id < best_target->id)) {
        found = 1;
        best_distance = distance;
        best_target = &targets[index];
      }
    }
    if (found) {
      state->is_latched = 1;
      state->latched_id = best_target->id;
      return snap_latched_result(best_target);
    }
  }
  return snap_raw_result(position);
}
