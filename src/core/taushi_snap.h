/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_SNAP_H
#define TAUSHI_SNAP_H

#include <stdint.h>
#include "taushi.h"

/*
** Snapping utilities.
**
** This module contains two independent, allocation-free facilities:
**
** 1. Per-axis pixel snapping for crisp geometry. Layout stays in floating
**    point; only final geometry or command bounds are snapped at emission.
**    Each axis is either continuous (subpixel values remain meaningful, for
**    example timeline time) or pixel-snapped (track rows, panels, borders).
**
** 2. Latch snapping for pointer-driven interactions. A raw position moves
**    1:1 until it enters the acquire threshold of the nearest target, snaps
**    to that target, and keeps the latch through break_threshold hysteresis
**    until movement exceeds it or the interaction is released.
*/

/*============================================================================
** per-axis pixel snapping
**============================================================================*/

typedef enum {
  TA_SNAP_AXIS_CONTINUOUS = 0,
  TA_SNAP_AXIS_PIXEL = 1
} ta_SnapAxisPolicy;

typedef struct {
  ta_SnapAxisPolicy horizontal;
  ta_SnapAxisPolicy vertical;
} ta_SnapPolicy;

typedef struct {
  float x;
  float y;
} ta_SnapPoint;

typedef struct {
  float width;
  float height;
} ta_SnapSize;

typedef struct {
  float x;
  float y;
  float width;
  float height;
} ta_SnapRect;

/* Device-space results. Pixel-snapped axes are whole device pixels stored as
** floats (exact integers); continuous axes keep their scaled subpixel value. */
typedef struct {
  float x;
  float y;
} ta_SnapDevicePoint;

typedef struct {
  float width;
  float height;
} ta_SnapDeviceSize;

typedef struct {
  float x;
  float y;
  float width;
  float height;
} ta_SnapDeviceRect;

/* Convenience policy constructors. A non-positive scale is treated as 1.0. */
ta_SnapPolicy ta_snap_policy_continuous(void);
ta_SnapPolicy ta_snap_policy_pixels(void);
ta_SnapPolicy ta_snap_policy_make(ta_SnapAxisPolicy horizontal,
  ta_SnapAxisPolicy vertical);

/*
** Snap logical geometry to whole device pixels on pixel-snapped axes.
**
** Rules:
** - An edge or point coordinate snaps to the nearest device pixel with ties
**   toward positive infinity: floor(coordinate * scale + 0.5). Negative
**   coordinates follow the same rule, so -0.5 snaps to 0 and -0.6 to -1.
** - A rectangle snaps its two opposite edges with the same edge rule and
**   derives its extent from them. Neighboring rectangles that shared a
**   logical edge therefore share the snapped edge too, avoiding seams.
** - A positive extent never collapses to zero device pixels; it grows to one
**   device pixel. A negative extent behaves symmetrically. Zero stays zero.
** - Continuous axes are returned unchanged in logical space and multiplied
**   by scale in device space.
*/
ta_SnapPoint ta_snap_point(ta_SnapPolicy policy, float scale,
  ta_SnapPoint point);
ta_SnapSize ta_snap_size(ta_SnapPolicy policy, float scale,
  ta_SnapSize size);
ta_SnapRect ta_snap_rect(ta_SnapPolicy policy, float scale,
  ta_SnapRect rect);

ta_SnapDevicePoint ta_snap_point_to_device(ta_SnapPolicy policy, float scale,
  ta_SnapPoint point);
ta_SnapDeviceSize ta_snap_size_to_device(ta_SnapPolicy policy, float scale,
  ta_SnapSize size);
ta_SnapDeviceRect ta_snap_rect_to_device(ta_SnapPolicy policy, float scale,
  ta_SnapRect rect);

/*
** Border snapping for analytic (signed-distance) outlines.
**
** The outer rectangle is snapped with the rectangle rules above. A positive
** border thickness is snapped to a whole number of device pixels, with a
** minimum of one device pixel when either axis is pixel-snapped, so both the
** outer and inner edges of 1px, 2px and thicker borders land on device pixel
** boundaries. The inner rectangle is inset from the snapped outer rectangle
** by the snapped thickness; its extent is clamped to zero if the border is
** larger than the rectangle. With both axes continuous the thickness is left
** untouched.
*/
float ta_snap_border_width(ta_SnapPolicy policy, float scale,
  float border_width);

typedef struct {
  ta_SnapRect outer;
  ta_SnapRect inner;
  float border_width;
} ta_SnapBorderRect;

ta_SnapBorderRect ta_snap_border_rect(ta_SnapPolicy policy, float scale,
  ta_SnapRect rect, float border_width);

/*
** Final-emission helpers. Keep layout in ta_SnapRect / float coordinates and
** call these only when writing the final vertex, rectangle or command
** geometry. ta_snap_emit_point() snaps one point; ta_snap_emit_vertex() snaps
** only the x/y of a display-list vertex while keeping u/v and color;
** ta_snap_emit_command() snaps only x/y/w/h and leaves type, flags, color,
** texture, parameters and data untouched.
*/
ta_SnapPoint ta_snap_emit_point(ta_SnapPolicy policy, float scale,
  ta_SnapPoint point);
ta_SnapRect ta_snap_emit_rect(ta_SnapPolicy policy, float scale,
  ta_SnapRect rect);
void ta_snap_emit_vertex(ta_SnapPolicy policy, float scale,
  ta_Vertex *vertex);
void ta_snap_emit_command(ta_SnapPolicy policy, float scale,
  ta_GpuCommand *command);

/* Animation endpoint helpers: snap both endpoints before interpolating so a
** transition ends on a crisp device pixel on the selected axes while
** continuous axes keep their exact subpixel values. */
ta_SnapPoint ta_snap_animation_endpoint(ta_SnapPolicy policy, float scale,
  ta_SnapPoint endpoint);
ta_SnapRect ta_snap_animation_rect(ta_SnapPolicy policy, float scale,
  ta_SnapRect rect);

/*============================================================================
** latch snapping interaction
**============================================================================*/

typedef struct {
  ta_Id id;
  double position;
} ta_SnapTarget;

typedef struct {
  double acquire_threshold;
  double break_threshold;
  int is_enabled;
  int is_active;
  int is_latched;
  ta_Id latched_id;
} ta_SnapState;

typedef struct {
  double snapped_position;
  ta_Id target_id;
  int has_target;
  int is_latched;
  int is_breakthrough;
} ta_SnapResult;

/*
** Latch snapping is unit-agnostic: positions and thresholds may be pixels,
** seconds, samples or any other scalar unit. A zero-initialized ta_SnapState
** is a valid inactive state. No function allocates; the caller owns the target
** array for the duration of each update call.
**
** acquire_threshold must be non-negative; a zero threshold only latches when
** the raw position exactly equals a target. break_threshold is clamped to at
** least acquire_threshold so hysteresis never inverts. Both comparisons are
** inclusive: entering at distance <= acquire_threshold, holding at
** distance <= break_threshold, and breaking when distance > break_threshold.
**
** latched_id identifies the followed target across frames. Targets are looked
** up by id every update, so reordering the list is harmless and a moved
** target is followed to its new position. Removing the followed target
** releases the latch without reporting a breakthrough.
**
** While unlatched, the raw position is returned unchanged unless a target is
** within acquire_threshold; the nearest such target wins, with ties resolved
** by the smaller target id. While latched, the target's current position is
** returned; if the raw position moves farther than break_threshold from it,
** the latch releases, the raw position is returned and is_breakthrough is set
** for that update only. Disabling the state releases any latch. Calling end
** clears the latch and marks the interaction inactive; reset zeroes the whole
** state.
*/
void ta_snap_reset(ta_SnapState *state);
void ta_snap_set_thresholds(ta_SnapState *state, double acquire_threshold,
  double break_threshold);
void ta_snap_begin(ta_SnapState *state, double acquire_threshold,
  double break_threshold);
void ta_snap_end(ta_SnapState *state);
void ta_snap_set_enabled(ta_SnapState *state, int is_enabled);
int ta_snap_is_enabled(const ta_SnapState *state);
int ta_snap_is_latched(const ta_SnapState *state);
ta_SnapResult ta_snap_update(ta_SnapState *state, double position,
  const ta_SnapTarget *targets, int target_count);

#endif
