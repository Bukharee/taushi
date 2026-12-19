/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
**
** Snapping utility checks: pure functions, so no context or frame is needed.
*/

#include <assert.h>
#include <math.h>
#include <stdio.h>

#include "taushi.h"
#include "taushi_snap.h"

static int near_float(float got, float want, float tolerance)
{
  return fabsf(got - want) <= tolerance;
}

static int near_double(double got, double want, double tolerance)
{
  return fabs(got - want) <= tolerance;
}

static void expect_float(float got, float want, const char *what)
{
  if (!near_float(got, want, 1e-4f)) {
    printf("snap_test: %s got %.6f want %.6f\n", what, (double) got,
      (double) want);
  }
  assert(near_float(got, want, 1e-4f));
}

static void expect_double(double got, double want, const char *what)
{
  if (!near_double(got, want, 1e-9)) {
    printf("snap_test: %s got %.12f want %.12f\n", what, got, want);
  }
  assert(near_double(got, want, 1e-9));
}

static void expect_point(ta_SnapPoint got, ta_SnapPoint want,
  const char *what)
{
  expect_float(got.x, want.x, what);
  expect_float(got.y, want.y, what);
}

static void expect_size(ta_SnapSize got, ta_SnapSize want, const char *what)
{
  expect_float(got.width, want.width, what);
  expect_float(got.height, want.height, what);
}

static void expect_rect(ta_SnapRect got, ta_SnapRect want, const char *what)
{
  expect_float(got.x, want.x, what);
  expect_float(got.y, want.y, what);
  expect_float(got.width, want.width, what);
  expect_float(got.height, want.height, what);
}

static void expect_device_rect(ta_SnapDeviceRect got,
  ta_SnapDeviceRect want, const char *what)
{
  expect_float(got.x, want.x, what);
  expect_float(got.y, want.y, what);
  expect_float(got.width, want.width, what);
  expect_float(got.height, want.height, what);
}

static ta_SnapPoint make_point(float x, float y)
{
  ta_SnapPoint point;
  point.x = x;
  point.y = y;
  return point;
}

static ta_SnapSize make_size(float width, float height)
{
  ta_SnapSize size;
  size.width = width;
  size.height = height;
  return size;
}

static ta_SnapRect make_rect(float x, float y, float width, float height)
{
  ta_SnapRect rect;
  rect.x = x;
  rect.y = y;
  rect.width = width;
  rect.height = height;
  return rect;
}

static void test_policies_and_point_snapping(void)
{
  ta_SnapPolicy continuous = ta_snap_policy_continuous();
  ta_SnapPolicy pixels = ta_snap_policy_pixels();
  ta_SnapPolicy horizontal_only = ta_snap_policy_make(TA_SNAP_AXIS_PIXEL,
    TA_SNAP_AXIS_CONTINUOUS);
  ta_SnapPolicy vertical_only = ta_snap_policy_make(TA_SNAP_AXIS_CONTINUOUS,
    TA_SNAP_AXIS_PIXEL);
  ta_SnapPoint point;
  ta_SnapDevicePoint device_point;

  assert(continuous.horizontal == TA_SNAP_AXIS_CONTINUOUS);
  assert(continuous.vertical == TA_SNAP_AXIS_CONTINUOUS);
  assert(pixels.horizontal == TA_SNAP_AXIS_PIXEL);
  assert(pixels.vertical == TA_SNAP_AXIS_PIXEL);

  /* Continuous axes keep subpixel values in both logical and device space. */
  point = ta_snap_point(continuous, 2.25f, make_point(1.3f, -2.7f));
  expect_point(point, make_point(1.3f, -2.7f), "continuous point unchanged");
  device_point = ta_snap_point_to_device(continuous, 2.25f,
    make_point(1.3f, -2.7f));
  expect_float(device_point.x, 2.925f, "continuous device x");
  expect_float(device_point.y, -6.075f, "continuous device y");

  /* Integer scale and negative coordinates. */
  point = ta_snap_point(pixels, 1.0f, make_point(1.4f, -1.6f));
  expect_point(point, make_point(1.0f, -2.0f), "scale 1 point");
  expect_point(ta_snap_point(pixels, 1.0f, point), point,
    "scale 1 point idempotent");
  point = ta_snap_point(pixels, 1.0f, make_point(-0.5f, -0.6f));
  expect_point(point, make_point(0.0f, -1.0f), "negative half point");
  point = ta_snap_point(pixels, 1.0f, make_point(-1.5f, -1.6f));
  expect_point(point, make_point(-1.0f, -2.0f), "negative point");

  /* Fractional scale 2.0 and 2.25. */
  point = ta_snap_point(pixels, 2.0f, make_point(1.26f, -1.26f));
  expect_point(point, make_point(1.5f, -1.5f), "scale 2 point");
  expect_point(ta_snap_point(pixels, 2.0f, point), point,
    "scale 2 point idempotent");
  device_point = ta_snap_point_to_device(pixels, 2.0f,
    make_point(1.26f, -1.26f));
  expect_float(device_point.x, 3.0f, "scale 2 device x");
  expect_float(device_point.y, -3.0f, "scale 2 device y");

  point = ta_snap_point(pixels, 2.25f, make_point(1.3f, -2.7f));
  expect_float(point.x, 3.0f / 2.25f, "scale 2.25 point x");
  expect_float(point.y, -6.0f / 2.25f, "scale 2.25 point y");
  expect_point(ta_snap_point(pixels, 2.25f, point), point,
    "scale 2.25 point idempotent");
  device_point = ta_snap_point_to_device(pixels, 2.25f,
    make_point(1.3f, -2.7f));
  expect_float(device_point.x, 3.0f, "scale 2.25 device x");
  expect_float(device_point.y, -6.0f, "scale 2.25 device y");

  /* Per-axis combinations: only the selected axis moves. */
  point = ta_snap_point(horizontal_only, 2.0f, make_point(1.26f, 3.3f));
  expect_point(point, make_point(1.5f, 3.3f), "horizontal-only point");
  point = ta_snap_point(vertical_only, 2.0f, make_point(1.26f, 3.3f));
  expect_point(point, make_point(1.26f, 3.5f), "vertical-only point");

  /* Non-positive scales fall back to 1.0 instead of producing garbage. */
  point = ta_snap_point(pixels, 0.0f, make_point(1.4f, 2.6f));
  expect_point(point, make_point(1.0f, 3.0f), "zero scale fallback");
  point = ta_snap_point(pixels, -2.0f, make_point(1.4f, 2.6f));
  expect_point(point, make_point(1.0f, 3.0f), "negative scale fallback");
}

static void test_size_snapping(void)
{
  ta_SnapPolicy continuous = ta_snap_policy_continuous();
  ta_SnapPolicy pixels = ta_snap_policy_pixels();
  ta_SnapPolicy horizontal_only = ta_snap_policy_make(TA_SNAP_AXIS_PIXEL,
    TA_SNAP_AXIS_CONTINUOUS);
  ta_SnapSize size;
  ta_SnapDeviceSize device_size;

  size = ta_snap_size(pixels, 1.0f, make_size(0.2f, 2.4f));
  expect_size(size, make_size(1.0f, 2.0f), "thin size grows to one pixel");
  expect_size(ta_snap_size(pixels, 1.0f, size), size,
    "size snap idempotent");
  device_size = ta_snap_size_to_device(pixels, 1.0f,
    make_size(0.2f, 2.4f));
  expect_float(device_size.width, 1.0f, "thin device size width");
  expect_float(device_size.height, 2.0f, "device size height");

  /* Zero stays zero; negative extents keep their sign. */
  size = ta_snap_size(pixels, 1.0f, make_size(0.0f, 0.0f));
  expect_size(size, make_size(0.0f, 0.0f), "zero size unchanged");
  size = ta_snap_size(pixels, 1.0f, make_size(-0.2f, -1.6f));
  expect_size(size, make_size(-1.0f, -2.0f), "negative size");

  /* Fractional scale 2.25: 2 * 2.25 = 4.5 rounds to 5 device pixels. */
  size = ta_snap_size(pixels, 2.25f, make_size(0.2f, 2.0f));
  expect_size(size, make_size(1.0f / 2.25f, 5.0f / 2.25f),
    "scale 2.25 size");
  expect_size(ta_snap_size(pixels, 2.25f, size), size,
    "scale 2.25 size idempotent");
  device_size = ta_snap_size_to_device(pixels, 2.25f,
    make_size(0.2f, 2.0f));
  expect_float(device_size.width, 1.0f, "scale 2.25 device width");
  expect_float(device_size.height, 5.0f, "scale 2.25 device height");

  /* Continuous and per-axis sizes preserve unselected axes. */
  size = ta_snap_size(horizontal_only, 2.25f, make_size(0.2f, 4.5f));
  expect_float(size.width, 1.0f / 2.25f, "horizontal-only size width");
  expect_float(size.height, 4.5f, "horizontal-only size height");
  size = ta_snap_size(continuous, 2.25f, make_size(3.2f, 4.5f));
  expect_size(size, make_size(3.2f, 4.5f), "continuous size unchanged");
  device_size = ta_snap_size_to_device(continuous, 2.25f,
    make_size(3.2f, 4.5f));
  expect_float(device_size.width, 7.2f, "continuous device size width");
  expect_float(device_size.height, 10.125f,
    "continuous device size height");
}

static void test_rect_and_device_rect_snapping(void)
{
  ta_SnapPolicy continuous = ta_snap_policy_continuous();
  ta_SnapPolicy pixels = ta_snap_policy_pixels();
  ta_SnapPolicy horizontal_only = ta_snap_policy_make(TA_SNAP_AXIS_PIXEL,
    TA_SNAP_AXIS_CONTINUOUS);
  ta_SnapPolicy vertical_only = ta_snap_policy_make(TA_SNAP_AXIS_CONTINUOUS,
    TA_SNAP_AXIS_PIXEL);
  ta_SnapRect rect;
  ta_SnapRect snapped;
  ta_SnapDeviceRect device_rect;

  rect = make_rect(10.2f, 20.6f, 100.4f, 40.2f);
  snapped = ta_snap_rect(pixels, 1.0f, rect);
  expect_rect(snapped, make_rect(10.0f, 21.0f, 101.0f, 40.0f),
    "scale 1 rect");
  expect_rect(ta_snap_rect(pixels, 1.0f, snapped), snapped,
    "scale 1 rect idempotent");

  rect = make_rect(1.2f, -3.4f, 3.4f, 2.2f);
  snapped = ta_snap_rect(pixels, 2.25f, rect);
  expect_rect(snapped, make_rect(3.0f / 2.25f, -8.0f / 2.25f,
    7.0f / 2.25f, 5.0f / 2.25f), "scale 2.25 rect");
  expect_rect(ta_snap_rect(pixels, 2.25f, snapped), snapped,
    "scale 2.25 rect idempotent");
  device_rect = ta_snap_rect_to_device(pixels, 2.25f, rect);
  expect_device_rect(device_rect, (ta_SnapDeviceRect) { 3.0f, -8.0f, 7.0f,
    5.0f }, "scale 2.25 device rect");
  expect_device_rect(ta_snap_rect_to_device(pixels, 2.25f, snapped),
    device_rect, "snapped rect device idempotent");

  /* Thin positive rects expand to one device pixel; zero width stays zero. */
  snapped = ta_snap_rect(pixels, 1.0f, make_rect(-0.4f, 0.0f, 0.2f, 1.0f));
  expect_rect(snapped, make_rect(0.0f, 0.0f, 1.0f, 1.0f),
    "thin rect expands");
  snapped = ta_snap_rect(pixels, 1.0f, make_rect(1.6f, 2.0f, 0.0f, 1.0f));
  expect_rect(snapped, make_rect(2.0f, 2.0f, 0.0f, 1.0f),
    "zero width rect");

  /* Adjacent rects sharing a logical edge stay adjacent after snapping. */
  {
    ta_SnapRect first = make_rect(0.4f, 0.0f, 10.2f, 4.0f);
    ta_SnapRect second = make_rect(10.6f, 0.0f, 5.1f, 4.0f);
    ta_SnapRect snapped_first = ta_snap_rect(pixels, 1.0f, first);
    ta_SnapRect snapped_second = ta_snap_rect(pixels, 1.0f, second);
    expect_float(snapped_first.x + snapped_first.width,
      snapped_second.x, "scale 1 shared edge");
    assert(near_float(snapped_second.x, 11.0f, 1e-4f));
  }
  {
    ta_SnapRect first = make_rect(0.4f, 0.0f, 10.2f, 4.0f);
    ta_SnapRect second = make_rect(10.6f, 0.0f, 5.1f, 4.0f);
    ta_SnapDeviceRect device_first = ta_snap_rect_to_device(pixels, 2.25f,
      first);
    ta_SnapDeviceRect device_second = ta_snap_rect_to_device(pixels, 2.25f,
      second);
    expect_float(device_first.x + device_first.width, device_second.x,
      "scale 2.25 shared edge");
    expect_float(device_first.x, 1.0f, "shared edge first x");
    expect_float(device_first.width, 23.0f, "shared edge first width");
    expect_float(device_second.x, 24.0f, "shared edge second x");
  }

  /* Per-axis combinations: continuous axes stay subpixel in device space. */
  rect = make_rect(1.2f, 3.3f, 2.1f, 4.4f);
  snapped = ta_snap_rect(horizontal_only, 2.0f, rect);
  expect_rect(snapped, make_rect(1.0f, 3.3f, 2.5f, 4.4f),
    "horizontal-only rect");
  device_rect = ta_snap_rect_to_device(horizontal_only, 2.0f, rect);
  expect_device_rect(device_rect, (ta_SnapDeviceRect) { 2.0f, 6.6f, 5.0f,
    8.8f }, "horizontal-only device rect");

  snapped = ta_snap_rect(vertical_only, 2.0f, rect);
  expect_rect(snapped, make_rect(1.2f, 3.5f, 2.1f, 4.0f),
    "vertical-only rect");
  device_rect = ta_snap_rect_to_device(vertical_only, 2.0f, rect);
  expect_device_rect(device_rect, (ta_SnapDeviceRect) { 2.4f, 7.0f, 4.2f,
    8.0f }, "vertical-only device rect");

  snapped = ta_snap_rect(continuous, 2.0f, rect);
  expect_rect(snapped, rect, "continuous rect unchanged");
  device_rect = ta_snap_rect_to_device(continuous, 2.0f, rect);
  expect_device_rect(device_rect, (ta_SnapDeviceRect) { 2.4f, 6.6f, 4.2f,
    8.8f }, "continuous device rect");

  snapped = ta_snap_rect(pixels, 2.0f, rect);
  expect_rect(snapped, make_rect(1.0f, 3.5f, 2.5f, 4.0f), "both axes rect");
  device_rect = ta_snap_rect_to_device(pixels, 2.0f, rect);
  expect_device_rect(device_rect, (ta_SnapDeviceRect) { 2.0f, 7.0f, 5.0f,
    8.0f }, "both axes device rect");
}

static void test_border_snapping(void)
{
  ta_SnapPolicy continuous = ta_snap_policy_continuous();
  ta_SnapPolicy pixels = ta_snap_policy_pixels();
  ta_SnapPolicy horizontal_only = ta_snap_policy_make(TA_SNAP_AXIS_PIXEL,
    TA_SNAP_AXIS_CONTINUOUS);
  ta_SnapBorderRect border;
  ta_SnapRect rect = make_rect(10.2f, 20.6f, 100.4f, 40.2f);
  float thickness;

  /* Odd and even thicknesses at scale 1 all give crisp integer edges. */
  border = ta_snap_border_rect(pixels, 1.0f, rect, 1.0f);
  expect_rect(border.outer, make_rect(10.0f, 21.0f, 101.0f, 40.0f),
    "scale 1 border outer");
  expect_float(border.border_width, 1.0f, "scale 1 border 1 width");
  expect_rect(border.inner, make_rect(11.0f, 22.0f, 99.0f, 38.0f),
    "scale 1 border 1 inner");

  border = ta_snap_border_rect(pixels, 1.0f, rect, 2.0f);
  expect_float(border.border_width, 2.0f, "scale 1 border 2 width");
  expect_rect(border.inner, make_rect(12.0f, 23.0f, 97.0f, 36.0f),
    "scale 1 border 2 inner");

  border = ta_snap_border_rect(pixels, 1.0f, rect, 3.0f);
  expect_float(border.border_width, 3.0f, "scale 1 border 3 width");
  expect_rect(border.inner, make_rect(13.0f, 24.0f, 95.0f, 34.0f),
    "scale 1 border 3 inner");

  /* Scale 2.0: logical 1px becomes 2 device pixels, 2px becomes 4. */
  rect = make_rect(1.2f, 2.4f, 10.2f, 6.6f);
  border = ta_snap_border_rect(pixels, 2.0f, rect, 1.0f);
  expect_rect(border.outer, make_rect(1.0f, 2.5f, 10.5f, 6.5f),
    "scale 2 border outer");
  expect_float(border.border_width, 1.0f, "scale 2 border 1 width");
  expect_rect(border.inner, make_rect(2.0f, 3.5f, 8.5f, 4.5f),
    "scale 2 border 1 inner");
  expect_device_rect(ta_snap_rect_to_device(pixels, 2.0f, border.inner),
    (ta_SnapDeviceRect) { 4.0f, 7.0f, 17.0f, 9.0f },
    "scale 2 border 1 device inner");

  border = ta_snap_border_rect(pixels, 2.0f, rect, 2.0f);
  expect_float(border.border_width, 2.0f, "scale 2 border 2 width");
  expect_rect(border.inner, make_rect(3.0f, 4.5f, 6.5f, 2.5f),
    "scale 2 border 2 inner");
  expect_device_rect(ta_snap_rect_to_device(pixels, 2.0f, border.inner),
    (ta_SnapDeviceRect) { 6.0f, 9.0f, 13.0f, 5.0f },
    "scale 2 border 2 device inner");

  /* Scale 2.25: 1px -> 2 device, 2px -> 5 device, 3px -> 7 device. */
  rect = make_rect(1.2f, -3.4f, 8.4f, 6.2f);
  border = ta_snap_border_rect(pixels, 2.25f, rect, 1.0f);
  expect_device_rect(ta_snap_rect_to_device(pixels, 2.25f, border.outer),
    (ta_SnapDeviceRect) { 3.0f, -8.0f, 19.0f, 14.0f },
    "scale 2.25 border outer device");
  expect_float(border.border_width, 2.0f / 2.25f, "scale 2.25 border 1 width");
  expect_device_rect(ta_snap_rect_to_device(pixels, 2.25f, border.inner),
    (ta_SnapDeviceRect) { 5.0f, -6.0f, 15.0f, 10.0f },
    "scale 2.25 border 1 device inner");

  border = ta_snap_border_rect(pixels, 2.25f, rect, 2.0f);
  expect_float(border.border_width, 5.0f / 2.25f, "scale 2.25 border 2 width");
  expect_device_rect(ta_snap_rect_to_device(pixels, 2.25f, border.inner),
    (ta_SnapDeviceRect) { 8.0f, -3.0f, 9.0f, 4.0f },
    "scale 2.25 border 2 device inner");

  border = ta_snap_border_rect(pixels, 2.25f, rect, 3.0f);
  expect_float(border.border_width, 7.0f / 2.25f, "scale 2.25 border 3 width");
  expect_device_rect(ta_snap_rect_to_device(pixels, 2.25f, border.inner),
    (ta_SnapDeviceRect) { 10.0f, -1.0f, 5.0f, 0.0f },
    "scale 2.25 border 3 device inner");

  /* A hairline border never collapses; zero and negative borders are zero. */
  thickness = ta_snap_border_width(pixels, 1.0f, 0.1f);
  expect_float(thickness, 1.0f, "hairline border minimum");
  border = ta_snap_border_rect(pixels, 1.0f, rect, 0.0f);
  expect_float(border.border_width, 0.0f, "zero border width");
  expect_rect(border.inner, border.outer, "zero border inner equals outer");
  border = ta_snap_border_rect(pixels, 1.0f, rect, -2.0f);
  expect_float(border.border_width, 0.0f, "negative border width");

  /* Border thicker than the rectangle clamps the inner extent to zero. */
  border = ta_snap_border_rect(pixels, 1.0f, make_rect(0.0f, 0.0f, 1.0f,
    1.0f), 2.0f);
  expect_rect(border.inner, make_rect(2.0f, 2.0f, 0.0f, 0.0f),
    "oversized border clamps inner");

  /* Continuous both axes leave the rect and thickness untouched. */
  rect = make_rect(1.2f, 3.3f, 8.4f, 6.2f);
  border = ta_snap_border_rect(continuous, 2.25f, rect, 1.0f);
  expect_rect(border.outer, rect, "continuous border outer");
  expect_float(border.border_width, 1.0f, "continuous border width");
  expect_rect(border.inner, make_rect(2.2f, 4.3f, 6.4f, 4.2f),
    "continuous border inner");

  /* Mixed axes: snap x edges and thickness, keep y subpixel. */
  rect = make_rect(1.2f, 3.3f, 2.1f, 4.4f);
  border = ta_snap_border_rect(horizontal_only, 2.0f, rect, 1.0f);
  expect_rect(border.outer, make_rect(1.0f, 3.3f, 2.5f, 4.4f),
    "mixed border outer");
  expect_float(border.border_width, 1.0f, "mixed border width");
  expect_rect(border.inner, make_rect(2.0f, 4.3f, 0.5f, 2.4f),
    "mixed border inner");
  expect_device_rect(ta_snap_rect_to_device(horizontal_only, 2.0f,
    border.inner), (ta_SnapDeviceRect) { 4.0f, 8.6f, 1.0f, 4.8f },
    "mixed border device inner");

  /* Idempotence: snapping the results again changes nothing. */
  border = ta_snap_border_rect(pixels, 2.25f,
    make_rect(1.2f, -3.4f, 8.4f, 6.2f), 2.0f);
  expect_rect(ta_snap_rect(pixels, 2.25f, border.outer), border.outer,
    "border outer idempotent");
  expect_float(ta_snap_border_width(pixels, 2.25f, border.border_width),
    border.border_width, "border width idempotent");
}

static void test_emission_and_animation_helpers(void)
{
  ta_SnapPolicy pixels = ta_snap_policy_pixels();
  ta_SnapPolicy vertical_only = ta_snap_policy_make(TA_SNAP_AXIS_CONTINUOUS,
    TA_SNAP_AXIS_PIXEL);
  ta_SnapRect layout_rect = make_rect(1.2f, -3.4f, 3.4f, 2.2f);
  ta_SnapRect original_rect = layout_rect;
  ta_SnapRect emitted_rect;
  ta_SnapPoint point;
  ta_Vertex vertex;
  ta_GpuCommand command;

  /* Layout keeps its floating point values; only emission is snapped. */
  emitted_rect = ta_snap_emit_rect(pixels, 2.25f, layout_rect);
  expect_rect(emitted_rect, make_rect(3.0f / 2.25f, -8.0f / 2.25f,
    7.0f / 2.25f, 5.0f / 2.25f), "emitted rect");
  expect_rect(layout_rect, original_rect, "layout rect stays float");

  point = ta_snap_emit_point(vertical_only, 2.25f, make_point(1.3f, -2.7f));
  expect_float(point.x, 1.3f, "emitted point continuous x");
  expect_float(point.y, -6.0f / 2.25f, "emitted point snapped y");
  expect_float(ta_snap_point_to_device(vertical_only, 2.25f, point).y,
    -6.0f, "emitted point device y");

  vertex.x = 1.3f;
  vertex.y = -2.7f;
  vertex.u = 0.25f;
  vertex.v = 0.75f;
  vertex.color = (ta_Color) { 10, 20, 30, 40 };
  ta_snap_emit_vertex(vertical_only, 2.25f, &vertex);
  expect_float(vertex.x, 1.3f, "emitted vertex continuous x");
  expect_float(vertex.y, -6.0f / 2.25f, "emitted vertex snapped y");
  expect_float(vertex.u, 0.25f, "emitted vertex u untouched");
  expect_float(vertex.v, 0.75f, "emitted vertex v untouched");
  assert(vertex.color.r == 10 && vertex.color.g == 20 &&
    vertex.color.b == 30 && vertex.color.a == 40);
  ta_snap_emit_vertex(vertical_only, 2.25f, NULL);

  command.x = 1.2f;
  command.y = -3.4f;
  command.w = 3.4f;
  command.h = 2.2f;
  command.type = TA_GPU_RECT;
  command.flags = TA_GPU_FLAG_OPAQUE;
  command.color = (ta_Color) { 1, 2, 3, 4 };
  command.texture = 42;
  command.p0 = 0.25f;
  command.p1 = 0.5f;
  command.p2 = 0.75f;
  command.p3 = 1.0f;
  command.data0 = 7;
  command.data1 = 9;
  command.reserved0 = 0;
  command.reserved1 = 0;
  ta_snap_emit_command(pixels, 2.25f, &command);
  expect_rect(make_rect(command.x, command.y, command.w, command.h),
    emitted_rect, "emitted command rect");
  assert(command.type == TA_GPU_RECT);
  assert(command.flags == TA_GPU_FLAG_OPAQUE);
  assert(command.color.r == 1 && command.color.g == 2 &&
    command.color.b == 3 && command.color.a == 4);
  assert(command.texture == 42);
  expect_float(command.p0, 0.25f, "command p0 untouched");
  expect_float(command.p3, 1.0f, "command p3 untouched");
  assert(command.data0 == 7 && command.data1 == 9);
  ta_snap_emit_command(pixels, 2.25f, NULL);

  /* Animation endpoints snap only on selected axes. */
  point = ta_snap_animation_endpoint(vertical_only, 2.0f,
    make_point(1.3f, 2.4f));
  expect_point(point, make_point(1.3f, 2.5f), "animation endpoint");
  expect_rect(ta_snap_animation_rect(vertical_only, 2.0f,
    make_rect(1.2f, 3.3f, 2.1f, 4.4f)),
    make_rect(1.2f, 3.5f, 2.1f, 4.0f), "animation rect");
}

static void test_latch_no_pull_in_and_breakthrough(void)
{
  ta_SnapState state = { 0 };
  ta_SnapTarget targets[1];
  ta_SnapResult result;

  targets[0].id = 7;
  targets[0].position = 10.0;
  assert(!ta_snap_is_enabled(&state));
  assert(!ta_snap_is_latched(&state));

  /* Inactive state passes the raw position through. */
  result = ta_snap_update(&state, 9.0, targets, 1);
  expect_double(result.snapped_position, 9.0, "inactive raw position");
  assert(!result.is_latched && !result.has_target);
  assert(!result.is_breakthrough);

  ta_snap_begin(&state, 2.0, 5.0);
  assert(ta_snap_is_enabled(&state));

  /* No magnetic pull-in: far away, the position stays 1:1. */
  result = ta_snap_update(&state, 4.0, targets, 1);
  expect_double(result.snapped_position, 4.0, "far raw position");
  assert(!result.is_latched && !result.has_target && result.target_id == 0);
  assert(!result.is_breakthrough);

  result = ta_snap_update(&state, 7.99, targets, 1);
  expect_double(result.snapped_position, 7.99, "just outside acquire");
  assert(!result.is_latched);

  /* Enter at exactly the acquire threshold. */
  result = ta_snap_update(&state, 8.0, targets, 1);
  expect_double(result.snapped_position, 10.0, "acquired position");
  assert(result.is_latched && result.has_target && result.target_id == 7);
  assert(state.is_latched && state.latched_id == 7);

  /* Hold through the hysteresis band in the positive direction. */
  result = ta_snap_update(&state, 9.5, targets, 1);
  expect_double(result.snapped_position, 10.0, "hold positive");
  assert(result.is_latched && !result.is_breakthrough);
  result = ta_snap_update(&state, 15.0, targets, 1);
  expect_double(result.snapped_position, 10.0, "hold at break threshold");
  assert(result.is_latched && !result.is_breakthrough);

  /* Movement beyond the break threshold breaks through once. */
  result = ta_snap_update(&state, 15.01, targets, 1);
  expect_double(result.snapped_position, 15.01, "breakthrough positive raw");
  assert(!result.is_latched && !result.has_target && result.target_id == 0);
  assert(result.is_breakthrough);
  assert(!ta_snap_is_latched(&state));

  result = ta_snap_update(&state, 15.01, targets, 1);
  expect_double(result.snapped_position, 15.01, "after breakthrough raw");
  assert(!result.is_latched && !result.is_breakthrough);

  /* Re-enter and break in the negative direction. */
  result = ta_snap_update(&state, 12.0, targets, 1);
  expect_double(result.snapped_position, 10.0, "reacquired positive side");
  assert(result.is_latched);
  result = ta_snap_update(&state, 5.0, targets, 1);
  expect_double(result.snapped_position, 10.0, "hold negative threshold");
  assert(result.is_latched && !result.is_breakthrough);
  result = ta_snap_update(&state, 4.99, targets, 1);
  expect_double(result.snapped_position, 4.99, "breakthrough negative raw");
  assert(!result.is_latched && result.is_breakthrough);
  result = ta_snap_update(&state, 8.0, targets, 1);
  expect_double(result.snapped_position, 10.0, "reacquired negative side");
  assert(result.is_latched && !result.is_breakthrough);

  /* End releases the latch and makes updates pass raw positions through. */
  ta_snap_end(&state);
  assert(!ta_snap_is_latched(&state));
  result = ta_snap_update(&state, 9.0, targets, 1);
  expect_double(result.snapped_position, 9.0, "ended raw position");
  assert(!result.is_latched && !result.is_breakthrough);
}

static void test_latch_nearest_target(void)
{
  ta_SnapState state = { 0 };
  ta_SnapTarget targets[3];
  ta_SnapResult result;

  targets[0].id = 1;
  targets[0].position = 0.0;
  targets[1].id = 2;
  targets[1].position = 10.0;
  targets[2].id = 4;
  targets[2].position = 12.0;

  ta_snap_begin(&state, 2.0, 5.0);
  result = ta_snap_update(&state, 9.0, targets, 3);
  expect_double(result.snapped_position, 10.0, "nearest target position");
  assert(result.target_id == 2 && result.is_latched);

  ta_snap_begin(&state, 2.0, 5.0);
  result = ta_snap_update(&state, 11.4, targets, 3);
  expect_double(result.snapped_position, 12.0, "nearest switches target");
  assert(result.target_id == 4 && result.is_latched);

  /* Equal distance resolves to the smaller id regardless of list order. */
  ta_snap_begin(&state, 2.0, 5.0);
  result = ta_snap_update(&state, 11.0, targets, 3);
  expect_double(result.snapped_position, 10.0, "tie smaller id");
  assert(result.target_id == 2 && result.is_latched);

  {
    ta_SnapTarget reordered[3];
    reordered[0] = targets[2];
    reordered[1] = targets[1];
    reordered[2] = targets[0];
    ta_snap_begin(&state, 2.0, 5.0);
    result = ta_snap_update(&state, 11.0, reordered, 3);
    expect_double(result.snapped_position, 10.0, "tie independent of order");
    assert(result.target_id == 2 && result.is_latched);

    ta_snap_begin(&state, 2.0, 5.0);
    result = ta_snap_update(&state, 11.4, reordered, 3);
    expect_double(result.snapped_position, 12.0,
      "nearest independent of order");
    assert(result.target_id == 4 && result.is_latched);
  }

  /* Exact acquire threshold is inclusive; just outside does not latch. */
  ta_snap_begin(&state, 2.0, 5.0);
  result = ta_snap_update(&state, 8.0, targets, 3);
  expect_double(result.snapped_position, 10.0, "acquire inclusive");
  assert(result.is_latched && result.target_id == 2);
  ta_snap_begin(&state, 2.0, 5.0);
  result = ta_snap_update(&state, 7.999, targets, 3);
  expect_double(result.snapped_position, 7.999, "acquire exclusive");
  assert(!result.is_latched);

  /* Target id zero is a valid stable identifier. */
  {
    ta_SnapTarget zero_id_target;
    zero_id_target.id = 0;
    zero_id_target.position = 50.0;
    ta_snap_begin(&state, 2.0, 5.0);
    result = ta_snap_update(&state, 49.5, &zero_id_target, 1);
    expect_double(result.snapped_position, 50.0, "zero id target position");
    assert(result.is_latched && result.has_target);
    assert(result.target_id == 0 && state.latched_id == 0);
  }
}

static void test_latch_target_follow_and_removal(void)
{
  ta_SnapState state = { 0 };
  ta_SnapTarget targets[2];
  ta_SnapResult result;

  targets[0].id = 1;
  targets[0].position = 0.0;
  targets[1].id = 2;
  targets[1].position = 10.0;
  ta_snap_begin(&state, 2.0, 5.0);
  result = ta_snap_update(&state, 9.5, targets, 2);
  expect_double(result.snapped_position, 10.0, "initial latch");
  assert(result.target_id == 2 && result.is_latched);

  /* Reorder the list and move the latched target; it is followed by id. */
  targets[0].id = 2;
  targets[0].position = 12.0;
  targets[1].id = 1;
  targets[1].position = 0.0;
  result = ta_snap_update(&state, 9.5, targets, 2);
  expect_double(result.snapped_position, 12.0, "moved target followed");
  assert(result.target_id == 2 && result.is_latched && !result.is_breakthrough);

  /* Move again while still within the break band. */
  targets[0].position = 14.0;
  result = ta_snap_update(&state, 9.5, targets, 2);
  expect_double(result.snapped_position, 14.0, "moved target followed again");
  assert(result.target_id == 2 && result.is_latched);

  /* A target that jumps beyond the break band releases the latch. */
  targets[0].position = 15.0;
  result = ta_snap_update(&state, 9.5, targets, 2);
  expect_double(result.snapped_position, 9.5, "target jump breakthrough raw");
  assert(!result.is_latched && result.is_breakthrough);
  assert(state.is_latched == 0);

  /* Reacquire, then remove the latched target from the list. */
  targets[0].position = 10.0;
  result = ta_snap_update(&state, 9.0, targets, 2);
  expect_double(result.snapped_position, 10.0, "reacquired target");
  assert(result.is_latched && result.target_id == 2);

  result = ta_snap_update(&state, 9.5, &targets[1], 1);
  expect_double(result.snapped_position, 9.5, "removed target raw position");
  assert(!result.is_latched && !result.has_target && result.target_id == 0);
  assert(!result.is_breakthrough && !ta_snap_is_latched(&state));

  /* Re-adding the target allows a fresh latch. */
  result = ta_snap_update(&state, 10.5, targets, 2);
  expect_double(result.snapped_position, 10.0, "re-added target latch");
  assert(result.is_latched && result.target_id == 2);

  /* An empty or null target list releases an existing latch. */
  result = ta_snap_update(&state, 9.5, NULL, 0);
  expect_double(result.snapped_position, 9.5, "null targets release");
  assert(!result.is_latched && !result.is_breakthrough);
  result = ta_snap_update(&state, 9.5, targets, 0);
  expect_double(result.snapped_position, 9.5, "empty targets release");
  assert(!result.is_latched && !result.is_breakthrough);
}

static void test_latch_disabled_reset_and_thresholds(void)
{
  ta_SnapState state = { 0 };
  ta_SnapTarget targets[1];
  ta_SnapResult result;

  targets[0].id = 3;
  targets[0].position = 10.0;
  ta_snap_begin(&state, 2.0, 5.0);
  result = ta_snap_update(&state, 9.0, targets, 1);
  assert(result.is_latched && result.target_id == 3);

  /* Disabling releases the latch and suppresses new snaps. */
  ta_snap_set_enabled(&state, 0);
  assert(!ta_snap_is_enabled(&state));
  assert(!ta_snap_is_latched(&state));
  result = ta_snap_update(&state, 10.0, targets, 1);
  expect_double(result.snapped_position, 10.0, "disabled raw position");
  assert(!result.is_latched && !result.has_target && !result.is_breakthrough);
  result = ta_snap_update(&state, 9.0, targets, 1);
  expect_double(result.snapped_position, 9.0, "disabled near target raw");
  assert(!result.is_latched);

  /* Re-enabling allows acquiring again. */
  ta_snap_set_enabled(&state, 1);
  assert(ta_snap_is_enabled(&state));
  result = ta_snap_update(&state, 9.0, targets, 1);
  expect_double(result.snapped_position, 10.0, "re-enabled latch");
  assert(result.is_latched && result.target_id == 3);

  /* End clears active/latch; reset zeroes the whole state. */
  ta_snap_end(&state);
  assert(!ta_snap_is_latched(&state));
  assert(!state.is_active);
  ta_snap_begin(&state, 2.0, 5.0);
  result = ta_snap_update(&state, 9.0, targets, 1);
  assert(result.is_latched);
  ta_snap_reset(&state);
  assert(!state.is_enabled && !state.is_active && !state.is_latched);
  assert(state.latched_id == 0);
  assert(!ta_snap_is_enabled(&state) && !ta_snap_is_latched(&state));
  result = ta_snap_update(&state, 9.0, targets, 1);
  expect_double(result.snapped_position, 9.0, "reset raw position");
  assert(!result.is_latched && !result.is_breakthrough);

  /* Threshold sanitation: negative to zero, break never below acquire. */
  ta_snap_begin(&state, -3.0, 2.0);
  expect_double(state.acquire_threshold, 0.0, "negative acquire threshold");
  expect_double(state.break_threshold, 2.0, "positive break threshold kept");
  ta_snap_begin(&state, 4.0, 1.0);
  expect_double(state.acquire_threshold, 4.0, "acquire threshold kept");
  expect_double(state.break_threshold, 4.0, "break threshold clamped");

  /* Zero acquire threshold still latches on an exact match. */
  ta_snap_begin(&state, 0.0, 2.0);
  result = ta_snap_update(&state, 10.0, targets, 1);
  expect_double(result.snapped_position, 10.0, "zero threshold exact latch");
  assert(result.is_latched && result.target_id == 3);
  ta_snap_reset(&state);
  ta_snap_begin(&state, 0.0, 2.0);
  result = ta_snap_update(&state, 10.1, targets, 1);
  expect_double(result.snapped_position, 10.1, "zero threshold miss");
  assert(!result.is_latched);

  /* Null state and negative target counts are handled without allocation. */
  ta_snap_reset(NULL);
  ta_snap_begin(NULL, 1.0, 2.0);
  ta_snap_end(NULL);
  ta_snap_set_enabled(NULL, 0);
  assert(!ta_snap_is_enabled(NULL) && !ta_snap_is_latched(NULL));
  result = ta_snap_update(NULL, 5.0, targets, 1);
  expect_double(result.snapped_position, 5.0, "null state raw position");
  assert(!result.is_latched && !result.is_breakthrough);

  ta_snap_begin(&state, 2.0, 5.0);
  result = ta_snap_update(&state, 9.0, targets, -1);
  expect_double(result.snapped_position, 9.0, "negative target count");
  assert(!result.is_latched);
  result = ta_snap_update(&state, 9.0, NULL, 2);
  expect_double(result.snapped_position, 9.0, "null targets with count");
  assert(!result.is_latched);
}

static void test_latch_units(void)
{
  ta_SnapState state = { 0 };
  ta_SnapTarget targets[1];
  ta_SnapResult result;

  /* Seconds-scale positions and thresholds behave like pixel-scale ones. */
  targets[0].id = 11;
  targets[0].position = 1000.0;
  ta_snap_begin(&state, 0.01, 0.05);

  result = ta_snap_update(&state, 999.9, targets, 1);
  expect_double(result.snapped_position, 999.9, "time far raw");
  assert(!result.is_latched);
  result = ta_snap_update(&state, 999.995, targets, 1);
  expect_double(result.snapped_position, 1000.0, "time acquired");
  assert(result.is_latched && result.target_id == 11);
  result = ta_snap_update(&state, 1000.04, targets, 1);
  expect_double(result.snapped_position, 1000.0, "time hold positive");
  assert(result.is_latched && !result.is_breakthrough);
  result = ta_snap_update(&state, 999.955, targets, 1);
  expect_double(result.snapped_position, 1000.0, "time hold negative");
  assert(result.is_latched && !result.is_breakthrough);
  result = ta_snap_update(&state, 1000.051, targets, 1);
  expect_double(result.snapped_position, 1000.051, "time breakthrough raw");
  assert(!result.is_latched && result.is_breakthrough);
}

int main(void)
{
  test_policies_and_point_snapping();
  test_size_snapping();
  test_rect_and_device_rect_snapping();
  test_border_snapping();
  test_emission_and_animation_helpers();
  test_latch_no_pull_in_and_breakthrough();
  test_latch_nearest_target();
  test_latch_target_follow_and_removal();
  test_latch_disabled_reset_and_thresholds();
  test_latch_units();
  printf("test_snap_ui: ok\n");
  return 0;
}
