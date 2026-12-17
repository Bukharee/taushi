/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <string.h>
#include <math.h>
#include <time.h>
#include "taushi_cpu.h"

static double cpu_now_ms(void) {
  return (double) clock() * 1000.0 / (double) CLOCKS_PER_SEC;
}

#define TA_CPU_SHAPE_CHILD_CAPACITY 128

typedef struct {
  uint32_t command_index;
  ta_Rect clip;
  ta_Affine inverse_transform;
} CpuShapeChild;

typedef struct {
  ta_CpuBackend *backend;
  ta_Rect clip_rect;
  ta_Rect clip_stack[32];
  int clip_depth;
  ta_Rect tile_rect;
  ta_Affine transform;
  ta_Affine transform_inverse;
  ta_Affine transform_stack[16];
  int transform_depth;
  unsigned *alpha_layer[TA_CPU_ALPHA_DEPTH];
  float alpha_opacity[TA_CPU_ALPHA_DEPTH];
  int alpha_depth;
  int shape_group_start;
  int shape_group_depth;
  CpuShapeChild shape_children[TA_CPU_SHAPE_CHILD_CAPACITY];
  int shape_child_count;
  int shape_child_overflow;
} CpuPaint;

static ta_Rect intersect(ta_Rect first_rect, ta_Rect second_rect) {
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

static ta_Rect command_rect(const ta_GpuCommand *command) {
  return ta_rect((int) command->x, (int) command->y,
    (int) command->w, (int) command->h);
}

static int affine_is_identity(ta_Affine transform) {
  return transform.a == 1.0f && transform.b == 0.0f &&
    transform.c == 0.0f && transform.d == 1.0f &&
    transform.e == 0.0f && transform.f == 0.0f;
}

static ta_Affine command_affine(const ta_GpuCommand *command) {
  union { float f; uint32_t u; } e, f;
  ta_Affine transform;
  transform.a = command->p0;
  transform.b = command->p1;
  transform.c = command->p2;
  transform.d = command->p3;
  e.u = command->data0;
  f.u = command->data1;
  transform.e = e.f;
  transform.f = f.f;
  return transform;
}

static ta_Rect transformed_bounds(ta_Affine transform, ta_Rect rect,
  ta_Rect clip)
{
  float xs[4], ys[4];
  float min_x, min_y, max_x, max_y;
  int index;
  if (affine_is_identity(transform)) {
    return intersect(rect, clip);
  }
  xs[0] = (float) rect.x; ys[0] = (float) rect.y;
  xs[1] = (float) (rect.x + rect.w); ys[1] = (float) rect.y;
  xs[2] = (float) rect.x; ys[2] = (float) (rect.y + rect.h);
  xs[3] = (float) (rect.x + rect.w); ys[3] = (float) (rect.y + rect.h);
  min_x = max_x = transform.a * xs[0] + transform.c * ys[0] + transform.e;
  min_y = max_y = transform.b * xs[0] + transform.d * ys[0] + transform.f;
  for (index = 1; index < 4; index++) {
    float x = transform.a * xs[index] + transform.c * ys[index] + transform.e;
    float y = transform.b * xs[index] + transform.d * ys[index] + transform.f;
    if (x < min_x) { min_x = x; }
    if (x > max_x) { max_x = x; }
    if (y < min_y) { min_y = y; }
    if (y > max_y) { max_y = y; }
  }
  if (!(min_x > -2147483000.0f && max_x < 2147483000.0f &&
        min_y > -2147483000.0f && max_y < 2147483000.0f)) {
    return ta_rect(0, 0, 0, 0);
  }
  return intersect(ta_rect((int) floorf(min_x), (int) floorf(min_y),
    (int) ceilf(max_x) - (int) floorf(min_x),
    (int) ceilf(max_y) - (int) floorf(min_y)), clip);
}

static void inverse_point(ta_Affine transform, float x, float y,
  float *local_x, float *local_y)
{
  *local_x = transform.a * x + transform.c * y + transform.e;
  *local_y = transform.b * x + transform.d * y + transform.f;
}

static void vertex_position(const CpuPaint *paint, const ta_Vertex *vertex,
  float *x, float *y)
{
  *x = vertex->x;
  *y = vertex->y;
  if (!affine_is_identity(paint->transform)) {
    float screen_x = paint->transform.a * vertex->x +
      paint->transform.c * vertex->y + paint->transform.e;
    float screen_y = paint->transform.b * vertex->x +
      paint->transform.d * vertex->y + paint->transform.f;
    *x = screen_x;
    *y = screen_y;
  }
}

static int clamp_byte(int value) {
  if (value < 0) { return 0; }
  if (value > 255) { return 255; }
  return value;
}

/*
** Straight-alpha source-over. Keeping the destination alpha correct is what
** makes an alpha barrier possible: inside the barrier the tile starts
** transparent, so the subtree has its own coverage and can be composited once
** at the group opacity. The previous reference blend forced alpha to 255,
** which was fine for an opaque framebuffer but not for composition.
*/
static void blend(ta_CpuBackend *backend, int x, int y,
  int red, int green, int blue, int alpha)
{
  unsigned *destination;
  unsigned packed_pixel;
  int destination_red, destination_green, destination_blue;
  int destination_alpha;
  int source_weight;
  int destination_weight;
  int output_alpha;
  int output_red, output_green, output_blue;
  red = clamp_byte(red);
  green = clamp_byte(green);
  blue = clamp_byte(blue);
  alpha = clamp_byte(alpha);
  if (x < 0 || x >= backend->width || y < 0 || y >= backend->height ||
      alpha <= 0) {
    return;
  }
  destination = &backend->pixels[y * backend->width + x];
  packed_pixel = *destination;
  destination_red = (packed_pixel >> 16) & 0xff;
  destination_green = (packed_pixel >> 8) & 0xff;
  destination_blue = packed_pixel & 0xff;
  destination_alpha = (packed_pixel >> 24) & 0xff;
  source_weight = alpha;
  destination_weight = destination_alpha * (255 - alpha) / 255;
  output_alpha = source_weight + destination_weight;
  if (output_alpha <= 0) {
    *destination = 0;
    return;
  }
  output_red = (red * source_weight +
    destination_red * destination_weight) / output_alpha;
  output_green = (green * source_weight +
    destination_green * destination_weight) / output_alpha;
  output_blue = (blue * source_weight +
    destination_blue * destination_weight) / output_alpha;
  *destination = ((unsigned) output_alpha << 24) |
                 ((unsigned) clamp_byte(output_red) << 16) |
                 ((unsigned) clamp_byte(output_green) << 8) |
                 (unsigned) clamp_byte(output_blue);
}

static ta_CpuTexture *find_texture(ta_CpuBackend *backend,
  ta_TextureId texture_id)
{
  uint32_t index = texture_id & 0xffffu;
  uint32_t generation = texture_id >> 16;
  if (index == 0 || index > (uint32_t) backend->texture_count) { return NULL; }
  if (backend->textures[index - 1].width <= 0 ||
      backend->texture_generations[index - 1] != generation) {
    return NULL;
  }
  return &backend->textures[index - 1];
}

typedef struct {
  int red;
  int green;
  int blue;
  int alpha;
} CpuTexel;

static int clamp_texture_coordinate(int value, int high) {
  if (value < 0) { return 0; }
  if (value > high) { return high; }
  return value;
}

static CpuTexel read_texel(const ta_CpuTexture *texture, int x, int y) {
  CpuTexel texel;
  x = clamp_texture_coordinate(x, texture->width - 1);
  y = clamp_texture_coordinate(y, texture->height - 1);
  if (texture->format == TA_TEXTURE_R8) {
    int coverage = ((const unsigned char*) texture->pixels)[
      y * texture->width + x];
    texel.red = coverage;
    texel.green = coverage;
    texel.blue = coverage;
    texel.alpha = 255;
    return texel;
  }
  {
    const unsigned char *pixel =
      ((const unsigned char*) texture->pixels) +
      (y * texture->width + x) * 4;
    texel.red = pixel[0];
    texel.green = pixel[1];
    texel.blue = pixel[2];
    texel.alpha = pixel[3];
    if (texture->format == TA_TEXTURE_BGRA8) {
      int temporary = texel.red;
      texel.red = texel.blue;
      texel.blue = temporary;
    }
  }
  return texel;
}

/*
** Sample one texture at normalized coordinates. Nearest sampling keeps the
** exact texel grid used by glyph atlases and pixel art. Smooth sampling
** filters four neighbours for scaled images and icon atlases; the CPU backend
** previously ignored TA_TEXTURE_SMOOTH and visibly aliased scaled art.
*/
static CpuTexel sample_texture(const ta_CpuTexture *texture, float u, float v,
  int linear)
{
  float texture_x;
  float texture_y;
  int x;
  int y;
  if (texture->width <= 0 || texture->height <= 0) {
    CpuTexel empty = { 0, 0, 0, 0 };
    return empty;
  }
  if (u < 0.0f) { u = 0.0f; }
  if (u > 1.0f) { u = 1.0f; }
  if (v < 0.0f) { v = 0.0f; }
  if (v > 1.0f) { v = 1.0f; }
  texture_x = u * (float) texture->width;
  texture_y = v * (float) texture->height;
  if (!linear) {
    return read_texel(texture, (int) texture_x, (int) texture_y);
  }
  texture_x -= 0.5f;
  texture_y -= 0.5f;
  x = (int) floorf(texture_x);
  y = (int) floorf(texture_y);
  {
    float fraction_x = texture_x - (float) x;
    float fraction_y = texture_y - (float) y;
    CpuTexel top_left = read_texel(texture, x, y);
    CpuTexel top_right = read_texel(texture, x + 1, y);
    CpuTexel bottom_left = read_texel(texture, x, y + 1);
    CpuTexel bottom_right = read_texel(texture, x + 1, y + 1);
    CpuTexel result;
    float top_red = (float) top_left.red +
      ((float) top_right.red - (float) top_left.red) * fraction_x;
    float top_green = (float) top_left.green +
      ((float) top_right.green - (float) top_left.green) * fraction_x;
    float top_blue = (float) top_left.blue +
      ((float) top_right.blue - (float) top_left.blue) * fraction_x;
    float top_alpha = (float) top_left.alpha +
      ((float) top_right.alpha - (float) top_left.alpha) * fraction_x;
    float bottom_red = (float) bottom_left.red +
      ((float) bottom_right.red - (float) bottom_left.red) * fraction_x;
    float bottom_green = (float) bottom_left.green +
      ((float) bottom_right.green - (float) bottom_left.green) * fraction_x;
    float bottom_blue = (float) bottom_left.blue +
      ((float) bottom_right.blue - (float) bottom_left.blue) * fraction_x;
    float bottom_alpha = (float) bottom_left.alpha +
      ((float) bottom_right.alpha - (float) bottom_left.alpha) * fraction_x;
    result.red = (int) (top_red + (bottom_red - top_red) * fraction_y + 0.5f);
    result.green =
      (int) (top_green + (bottom_green - top_green) * fraction_y + 0.5f);
    result.blue =
      (int) (top_blue + (bottom_blue - top_blue) * fraction_y + 0.5f);
    result.alpha =
      (int) (top_alpha + (bottom_alpha - top_alpha) * fraction_y + 0.5f);
    return result;
  }
}

static void draw_glyphs(CpuPaint *paint, const ta_Frame *frame,
  const ta_GpuCommand *command)
{
  ta_CpuTexture *texture = find_texture(paint->backend, command->texture);
  uint32_t glyph_index;
  int linear;
  if (!texture || !texture->pixels) { return; }
  linear = (texture->flags & TA_TEXTURE_SMOOTH) != 0;
  for (glyph_index = 0; glyph_index < command->data1; glyph_index++) {
    uint32_t glyph_offset = command->data0 + glyph_index;
    const ta_Glyph *glyph;
    int x, y;
    if (glyph_offset >= frame->glyph_count) { break; }
    glyph = &frame->glyphs[glyph_offset];
    {
      int min_x = (int) floorf(glyph->x);
      int min_y = (int) floorf(glyph->y);
      int max_x = (int) ceilf(glyph->x + glyph->w);
      int max_y = (int) ceilf(glyph->y + glyph->h);
      ta_Rect glyph_rect = ta_rect(min_x, min_y, max_x - min_x, max_y - min_y);
      ta_Rect bounds = transformed_bounds(paint->transform, glyph_rect,
        paint->clip_rect);
      for (y = bounds.y; y < bounds.y + bounds.h; y++) {
        for (x = bounds.x; x < bounds.x + bounds.w; x++) {
          float local_x = (float) x + 0.5f;
          float local_y = (float) y + 0.5f;
          float texture_u, texture_v;
          CpuTexel texel;
          if (!affine_is_identity(paint->transform)) {
            inverse_point(paint->transform_inverse, (float) x + 0.5f,
              (float) y + 0.5f, &local_x, &local_y);
          }
          if (local_x < glyph->x || local_x >= glyph->x + glyph->w ||
              local_y < glyph->y || local_y >= glyph->y + glyph->h) {
            continue;
          }
          texture_u = glyph->u0 + (glyph->u1 - glyph->u0) *
            (local_x - glyph->x) / glyph->w;
          texture_v = glyph->v0 + (glyph->v1 - glyph->v0) *
            (local_y - glyph->y) / glyph->h;
          texel = sample_texture(texture, texture_u, texture_v, linear);
          if (texture->format == TA_TEXTURE_R8) {
            blend(paint->backend, x, y, command->color.r, command->color.g,
              command->color.b, command->color.a * texel.red / 255);
          } else if (texture->format == TA_TEXTURE_RGBA8 ||
                     texture->format == TA_TEXTURE_BGRA8) {
            blend(paint->backend, x, y, texel.red * command->color.r / 255,
              texel.green * command->color.g / 255,
              texel.blue * command->color.b / 255,
              texel.alpha * command->color.a / 255);
          }
        }
      }
    }
  }
}

static void draw_texture(CpuPaint *paint, const ta_GpuCommand *command) {
  ta_CpuTexture *texture = find_texture(paint->backend, command->texture);
  int linear;
  int x, y;
  ta_Rect bounds;
  if (!texture || !texture->pixels) { return; }
  linear = (texture->flags & TA_TEXTURE_SMOOTH) != 0;
  bounds = transformed_bounds(paint->transform, command_rect(command),
    paint->clip_rect);
  for (y = bounds.y; y < bounds.y + bounds.h; y++) {
    for (x = bounds.x; x < bounds.x + bounds.w; x++) {
      float local_x = (float) x + 0.5f;
      float local_y = (float) y + 0.5f;
      float texture_u, texture_v;
      CpuTexel texel;
      if (!affine_is_identity(paint->transform)) {
        inverse_point(paint->transform_inverse, (float) x + 0.5f,
          (float) y + 0.5f, &local_x, &local_y);
      }
      if (local_x < command->x || local_x >= command->x + command->w ||
          local_y < command->y || local_y >= command->y + command->h) {
        continue;
      }
      texture_u = command->p0 + (command->p2 - command->p0) *
        (local_x - command->x) / command->w;
      texture_v = command->p1 + (command->p3 - command->p1) *
        (local_y - command->y) / command->h;
      texel = sample_texture(texture, texture_u, texture_v, linear);
      if (texture->format == TA_TEXTURE_R8) {
        blend(paint->backend, x, y, command->color.r, command->color.g,
          command->color.b, command->color.a * texel.red / 255);
      } else if (texture->format == TA_TEXTURE_RGBA8 ||
                 texture->format == TA_TEXTURE_BGRA8) {
        blend(paint->backend, x, y,
          texel.red * command->color.r / 255,
          texel.green * command->color.g / 255,
          texel.blue * command->color.b / 255,
          texel.alpha * command->color.a / 255);
      }
    }
  }
}

static void draw_rect(CpuPaint *paint, const ta_GpuCommand *command) {
  int x, y;
  ta_Rect rect = transformed_bounds(paint->transform,
    command_rect(command), paint->clip_rect);
  int min_x = rect.x, min_y = rect.y;
  int max_x = rect.x + rect.w, max_y = rect.y + rect.h;
  float center_x = command->x + command->w * 0.5f;
  float center_y = command->y + command->h * 0.5f;
  float half_width = command->w * 0.5f;
  float half_height = command->h * 0.5f;
  float radius = command->p0;
  if (radius > half_width) { radius = half_width; }
  if (radius > half_height) { radius = half_height; }
  for (y = min_y; y < max_y; y++) {
    for (x = min_x; x < max_x; x++) {
      float local_x = (float) x + 0.5f;
      float local_y = (float) y + 0.5f;
      if (!affine_is_identity(paint->transform)) {
        inverse_point(paint->transform_inverse, (float) x + 0.5f,
          (float) y + 0.5f, &local_x, &local_y);
      }
      if (radius > 0.0f) {
        float relative_x = local_x - center_x;
        float relative_y = local_y - center_y;
        float absolute_x = relative_x < 0 ? -relative_x : relative_x;
        float absolute_y = relative_y < 0 ? -relative_y : relative_y;
        float distance_x = absolute_x - (half_width - radius);
        float distance_y = absolute_y - (half_height - radius);
        if (distance_x > 0 && distance_y > 0) {
          if (distance_x * distance_x + distance_y * distance_y >
              radius * radius) { continue; }
        }
      }
      blend(paint->backend, x, y, command->color.r, command->color.g,
        command->color.b, command->color.a);
    }
  }
}

static void draw_circle(CpuPaint *paint, const ta_GpuCommand *command,
  int is_ring)
{
  int x, y;
  ta_Rect rect = transformed_bounds(paint->transform,
    command_rect(command), paint->clip_rect);
  float center_x = command->x + command->w * 0.5f;
  float center_y = command->y + command->h * 0.5f;
  float radius_x = command->w * 0.5f;
  float radius_y = command->h * 0.5f;
  float thickness = is_ring ? command->p0 : 0.0f;
  int min_x = rect.x, min_y = rect.y;
  int max_x = rect.x + rect.w, max_y = rect.y + rect.h;
  for (y = min_y; y < max_y; y++) {
    for (x = min_x; x < max_x; x++) {
      float local_x = (float) x + 0.5f;
      float local_y = (float) y + 0.5f;
      float normalized_x, normalized_y;
      if (!affine_is_identity(paint->transform)) {
        inverse_point(paint->transform_inverse, (float) x + 0.5f,
          (float) y + 0.5f, &local_x, &local_y);
      }
      normalized_x = (local_x - center_x) / radius_x;
      normalized_y = (local_y - center_y) / radius_y;
      float distance_squared =
        normalized_x * normalized_x + normalized_y * normalized_y;
      if (distance_squared > 1.0f) { continue; }
      if (is_ring && thickness > 0.0f) {
        float inner_radius = 1.0f -
          thickness / (radius_x < radius_y ? radius_x : radius_y);
        if (inner_radius < 0.0f) { inner_radius = 0.0f; }
        if (distance_squared < inner_radius * inner_radius) { continue; }
      }
      blend(paint->backend, x, y, command->color.r, command->color.g,
        command->color.b, command->color.a);
    }
  }
}

static void draw_diamond(CpuPaint *paint, const ta_GpuCommand *command) {
  int x, y;
  float center_x = command->x + command->w * 0.5f;
  float center_y = command->y + command->h * 0.5f;
  ta_Rect rect = transformed_bounds(paint->transform,
    command_rect(command), paint->clip_rect);
  int min_x = rect.x, min_y = rect.y;
  int max_x = rect.x + rect.w, max_y = rect.y + rect.h;
  for (y = min_y; y < max_y; y++) {
    for (x = min_x; x < max_x; x++) {
      float local_x = (float) x + 0.5f;
      float local_y = (float) y + 0.5f;
      float normalized_x, normalized_y;
      if (!affine_is_identity(paint->transform)) {
        inverse_point(paint->transform_inverse, (float) x + 0.5f,
          (float) y + 0.5f, &local_x, &local_y);
      }
      normalized_x = fabsf(local_x - center_x) / (command->w * 0.5f);
      normalized_y = fabsf(local_y - center_y) / (command->h * 0.5f);
      if (normalized_x + normalized_y > 1.0f) { continue; }
      blend(paint->backend, x, y, command->color.r, command->color.g,
        command->color.b, command->color.a);
    }
  }
}

static float ellipse_distance(float x, float y, float center_x,
  float center_y, float radius_x, float radius_y)
{
  float normalized_x;
  float normalized_y;
  float length;
  float gradient;
  if (radius_x <= 0.0f || radius_y <= 0.0f) { return 1.0e30f; }
  normalized_x = (x - center_x) / radius_x;
  normalized_y = (y - center_y) / radius_y;
  length = sqrtf(normalized_x * normalized_x +
    normalized_y * normalized_y);
  gradient = sqrtf((normalized_x / radius_x) * (normalized_x / radius_x) +
    (normalized_y / radius_y) * (normalized_y / radius_y));
  if (gradient < 1.0e-6f) {
    return -ta_min(radius_x, radius_y);
  }
  return length * (length - 1.0f) / gradient;
}

static float shape_distance(const ta_GpuCommand *command, float x, float y) {
  float center_x = command->x + command->w * 0.5f;
  float center_y = command->y + command->h * 0.5f;
  float radius_x = command->w * 0.5f;
  float radius_y = command->h * 0.5f;
  if (radius_x <= 0.0f || radius_y <= 0.0f) { return 1.0e30f; }
  switch (command->type) {
    case TA_GPU_RECT: {
      float radius = command->p0;
      float qx;
      float qy;
      float outside_x;
      float outside_y;
      if (radius > radius_x) { radius = radius_x; }
      if (radius > radius_y) { radius = radius_y; }
      if (radius < 0.0f) { radius = 0.0f; }
      qx = fabsf(x - center_x) - (radius_x - radius);
      qy = fabsf(y - center_y) - (radius_y - radius);
      outside_x = qx > 0.0f ? qx : 0.0f;
      outside_y = qy > 0.0f ? qy : 0.0f;
      return sqrtf(outside_x * outside_x + outside_y * outside_y) +
        ta_min(ta_max(qx, qy), 0.0f) - radius;
    }
    case TA_GPU_CIRCLE:
      return ellipse_distance(x, y, center_x, center_y, radius_x, radius_y);
    case TA_GPU_RING: {
      float smallest_radius = ta_min(radius_x, radius_y);
      float inner_scale = smallest_radius > 0.0f
        ? 1.0f - command->p0 / smallest_radius : 0.0f;
      float outer;
      if (inner_scale < 0.0f) { inner_scale = 0.0f; }
      if (inner_scale > 1.0f) { inner_scale = 1.0f; }
      outer = ellipse_distance(x, y, center_x, center_y, radius_x,
        radius_y);
      if (inner_scale <= 0.0f) { return outer; }
      return ta_max(outer, -ellipse_distance(x, y, center_x, center_y,
        radius_x * inner_scale, radius_y * inner_scale));
    }
    case TA_GPU_DIAMOND: {
      float normalized_x = (x - center_x) / radius_x;
      float normalized_y = (y - center_y) / radius_y;
      float distance = fabsf(normalized_x) + fabsf(normalized_y) - 1.0f;
      float gradient_x = (normalized_x >= 0.0f ? 1.0f : -1.0f) / radius_x;
      float gradient_y = (normalized_y >= 0.0f ? 1.0f : -1.0f) / radius_y;
      float gradient = sqrtf(gradient_x * gradient_x +
        gradient_y * gradient_y);
      return gradient > 1.0e-6f ? distance / gradient : -1.0e30f;
    }
    default:
      return 1.0e30f;
  }
}

static ta_Color unpack_color(uint32_t packed) {
  ta_Color color = { (unsigned char) (packed & 0xff),
    (unsigned char) ((packed >> 8) & 0xff),
    (unsigned char) ((packed >> 16) & 0xff),
    (unsigned char) ((packed >> 24) & 0xff) };
  return color;
}

static float coverage_from_distance(float distance) {
  float coverage = 0.5f - distance;
  if (coverage < 0.0f) { return 0.0f; }
  if (coverage > 1.0f) { return 1.0f; }
  return coverage;
}

/*
** Draw one shape-group silhouette. Children contribute distance fields, not
** individual fills, so internal edges disappear. The group fill is painted
** first, then the outline and glow, once each, exactly as the command contract
** specifies. Nested groups contribute their geometry to the outer group.
*/
static int clip_contains_pixel(ta_Rect clip, int x, int y) {
  return x >= clip.x && x < clip.x + clip.w &&
    y >= clip.y && y < clip.y + clip.h;
}

static void draw_shape_group(CpuPaint *paint, const ta_Frame *frame,
  int begin_index)
{
  const ta_GpuCommand *begin = &frame->commands[begin_index];
  /* Each child is limited by the clip and transform in effect at that child,
  ** so a CLIP_SET or transform inside the group can expand it without losing
  ** an enclosing container clip. */
  ta_Rect rect = paint->tile_rect;
  ta_Color fill = begin->color;
  ta_Color outline = unpack_color(begin->data0);
  float outline_width = begin->p0;
  float glow_radius = begin->p1;
  int min_x = rect.x, min_y = rect.y;
  int max_x = rect.x + rect.w, max_y = rect.y + rect.h;
  int x, y;
  int index;
  if (paint->shape_child_count == 0) { return; }
  for (y = min_y; y < max_y; y++) {
    for (x = min_x; x < max_x; x++) {
      float pixel_x = (float) x + 0.5f;
      float pixel_y = (float) y + 0.5f;
      float distance = 1.0e30f;
      float coverage;
      int inside_clip = 0;
      for (index = 0; index < paint->shape_child_count; index++) {
        const CpuShapeChild *child = &paint->shape_children[index];
        const ta_GpuCommand *command;
        float child_distance;
        if (child->command_index >= frame->command_count) { continue; }
        if (!clip_contains_pixel(child->clip, x, y)) { continue; }
        inside_clip = 1;
        command = &frame->commands[child->command_index];
        {
          float local_x = pixel_x;
          float local_y = pixel_y;
          if (!affine_is_identity(child->inverse_transform)) {
            inverse_point(child->inverse_transform, pixel_x, pixel_y,
              &local_x, &local_y);
          }
          child_distance = shape_distance(command, local_x, local_y);
        }
        if (child_distance < distance) { distance = child_distance; }
      }
      if (!inside_clip || distance > 1.0f) { continue; }
      if (glow_radius > 0.0f && distance > 0.0f) {
        float falloff = 1.0f - distance / glow_radius;
        if (falloff > 0.0f) {
          int glow_alpha = (int) (fill.a * falloff * falloff);
          blend(paint->backend, x, y, fill.r, fill.g, fill.b, glow_alpha);
        }
      }
      coverage = coverage_from_distance(distance);
      if (coverage > 0.0f) {
        blend(paint->backend, x, y, fill.r, fill.g, fill.b,
          (int) (fill.a * coverage));
      }
      if (outline_width > 0.0f && outline.a > 0) {
        float outline_distance = fabsf(distance) - outline_width * 0.5f;
        float outline_coverage = coverage_from_distance(outline_distance);
        if (outline_coverage > 0.0f) {
          blend(paint->backend, x, y, outline.r, outline.g, outline.b,
            (int) (outline.a * outline_coverage));
        }
      }
    }
  }
}

static void draw_triangles(CpuPaint *paint, const ta_Frame *frame,
  const ta_GpuCommand *command)
{
  uint32_t index;
  for (index = 0; index + 2 < command->data1; index += 3) {
    uint32_t first = command->data0 + index;
    const ta_Vertex *a;
    const ta_Vertex *b;
    const ta_Vertex *c;
    float ax, ay, bx, by, cx, cy;
    float min_x, min_y, max_x, max_y;
    int x, y;
    if (first + 2 >= frame->vertex_count) { break; }
    a = &frame->vertices[first];
    b = &frame->vertices[first + 1];
    c = &frame->vertices[first + 2];
    vertex_position(paint, a, &ax, &ay);
    vertex_position(paint, b, &bx, &by);
    vertex_position(paint, c, &cx, &cy);
    min_x = ta_min(ax, ta_min(bx, cx));
    min_y = ta_min(ay, ta_min(by, cy));
    max_x = ta_max(ax, ta_max(bx, cx));
    max_y = ta_max(ay, ta_max(by, cy));
    {
      ta_Rect bounds = transformed_bounds(paint->transform,
        command_rect(command), paint->clip_rect);
      min_x = ta_max(min_x, (float) bounds.x);
      min_y = ta_max(min_y, (float) bounds.y);
      max_x = ta_min(max_x, (float) (bounds.x + bounds.w));
      max_y = ta_min(max_y, (float) (bounds.y + bounds.h));
    }
    if (min_x > max_x || min_y > max_y) { continue; }
    {
      float denominator = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy);
      if (fabsf(denominator) < 1.0e-6f) { continue; }
      for (y = (int) min_y; y < (int) max_y; y++) {
        for (x = (int) min_x; x < (int) max_x; x++) {
          float px = (float) x + 0.5f;
          float py = (float) y + 0.5f;
          float weight_a = ((by - cy) * (px - cx) +
            (cx - bx) * (py - cy)) / denominator;
          float weight_b = ((cy - ay) * (px - cx) +
            (ax - cx) * (py - cy)) / denominator;
          float weight_c = 1.0f - weight_a - weight_b;
          if (weight_a < 0.0f || weight_b < 0.0f || weight_c < 0.0f) {
            continue;
          }
          blend(paint->backend, x, y,
            (int) (a->color.r * weight_a + b->color.r * weight_b +
              c->color.r * weight_c),
            (int) (a->color.g * weight_a + b->color.g * weight_b +
              c->color.g * weight_c),
            (int) (a->color.b * weight_a + b->color.b * weight_b +
              c->color.b * weight_c),
            (int) (a->color.a * weight_a + b->color.a * weight_b +
              c->color.a * weight_c));
        }
      }
    }
  }
}

static void draw_lines(CpuPaint *paint, const ta_Frame *frame,
  const ta_GpuCommand *command)
{
  uint32_t index;
  float half_width = command->p0 > 0.0f ? command->p0 * 0.5f : 0.5f;
  for (index = 0; index + 1 < command->data1; index += 2) {
    uint32_t first = command->data0 + index;
    const ta_Vertex *a;
    const ta_Vertex *b;
    float ax, ay, bx, by;
    float dx, dy, length_squared;
    float min_x, min_y, max_x, max_y;
    int x, y;
    if (first + 1 >= frame->vertex_count) { break; }
    a = &frame->vertices[first];
    b = &frame->vertices[first + 1];
    vertex_position(paint, a, &ax, &ay);
    vertex_position(paint, b, &bx, &by);
    dx = bx - ax;
    dy = by - ay;
    length_squared = dx * dx + dy * dy;
    min_x = ta_min(ax, bx) - half_width;
    min_y = ta_min(ay, by) - half_width;
    max_x = ta_max(ax, bx) + half_width;
    max_y = ta_max(ay, by) + half_width;
    {
      ta_Rect bounds = transformed_bounds(paint->transform,
        command_rect(command), paint->clip_rect);
      min_x = ta_max(min_x, (float) bounds.x);
      min_y = ta_max(min_y, (float) bounds.y);
      max_x = ta_min(max_x, (float) (bounds.x + bounds.w));
      max_y = ta_min(max_y, (float) (bounds.y + bounds.h));
    }
    if (min_x > max_x || min_y > max_y) { continue; }
    for (y = (int) min_y; y < (int) max_y; y++) {
      for (x = (int) min_x; x < (int) max_x; x++) {
        float px = (float) x + 0.5f;
        float py = (float) y + 0.5f;
        float t = length_squared > 1.0e-6f
          ? ((px - ax) * dx + (py - ay) * dy) / length_squared : 0.0f;
        float closest_x, closest_y, distance_x, distance_y;
        if (t < 0.0f) { t = 0.0f; }
        if (t > 1.0f) { t = 1.0f; }
        closest_x = ax + dx * t;
        closest_y = ay + dy * t;
        distance_x = px - closest_x;
        distance_y = py - closest_y;
        if (distance_x * distance_x + distance_y * distance_y >
            half_width * half_width) {
          continue;
        }
        blend(paint->backend, x, y,
          (int) (a->color.r + (b->color.r - a->color.r) * t),
          (int) (a->color.g + (b->color.g - a->color.g) * t),
          (int) (a->color.b + (b->color.b - a->color.b) * t),
          (int) (a->color.a + (b->color.a - a->color.a) * t));
      }
    }
  }
}

static void clear_rect(ta_CpuBackend *backend, ta_Rect rect) {
  int x, y;
  rect = intersect(rect, ta_rect(0, 0, backend->width, backend->height));
  for (y = rect.y; y < rect.y + rect.h; y++) {
    for (x = rect.x; x < rect.x + rect.w; x++) {
      backend->pixels[y * backend->width + x] = 0;
    }
  }
}

static unsigned *alpha_layer_pointer(ta_CpuBackend *backend, int level) {
  size_t stride = (size_t) backend->tile_size;
  return backend->alpha_scratch + (size_t) level * stride * stride;
}

static void alpha_begin(CpuPaint *paint, const ta_GpuCommand *command) {
  ta_CpuBackend *backend = paint->backend;
  int level = paint->alpha_depth;
  int width = paint->tile_rect.w;
  int height = paint->tile_rect.h;
  int x, y;
  float opacity = command->p0;
  if (opacity < 0.0f) { opacity = 0.0f; }
  if (opacity > 1.0f) { opacity = 1.0f; }
  if (level < TA_CPU_ALPHA_DEPTH && backend->alpha_scratch) {
    unsigned *layer = alpha_layer_pointer(backend, level);
    size_t stride = (size_t) backend->tile_size;
    for (y = 0; y < height; y++) {
      for (x = 0; x < width; x++) {
        unsigned *pixel = &backend->pixels[
          (paint->tile_rect.y + y) * backend->width +
          paint->tile_rect.x + x];
        layer[(size_t) y * stride + x] = *pixel;
        *pixel = 0;
      }
    }
    paint->alpha_layer[level] = layer;
    paint->alpha_opacity[level] = opacity;
  }
  paint->alpha_depth = level + 1;
}

static void alpha_end(CpuPaint *paint) {
  ta_CpuBackend *backend = paint->backend;
  int level = paint->alpha_depth - 1;
  size_t stride = (size_t) backend->tile_size;
  float opacity;
  unsigned *layer;
  int width = paint->tile_rect.w;
  int height = paint->tile_rect.h;
  int x, y;
  if (level < 0) { return; }
  paint->alpha_depth = level;
  if (level >= TA_CPU_ALPHA_DEPTH || !backend->alpha_scratch) { return; }
  layer = paint->alpha_layer[level];
  opacity = paint->alpha_opacity[level];
  if (!layer) { return; }
  for (y = 0; y < height; y++) {
    for (x = 0; x < width; x++) {
      unsigned *pixel = &backend->pixels[
        (paint->tile_rect.y + y) * backend->width +
        paint->tile_rect.x + x];
      unsigned group = *pixel;
      unsigned saved = layer[(size_t) y * stride + x];
      int group_alpha = (int) ((group >> 24) & 0xff);
      int saved_alpha = (int) ((saved >> 24) & 0xff);
      int group_weight = (int) (group_alpha * opacity);
      int saved_weight;
      int output_alpha;
      if (group_weight > 0) {
        saved_weight = saved_alpha * (255 - group_weight) / 255;
        output_alpha = group_weight + saved_weight;
      } else {
        saved_weight = saved_alpha;
        output_alpha = saved_alpha;
      }
      if (output_alpha <= 0) {
        *pixel = 0;
        continue;
      }
      *pixel = ((unsigned) clamp_byte(output_alpha) << 24) |
        ((unsigned) clamp_byte((int)
          (((group >> 16) & 0xff) * group_weight +
           ((saved >> 16) & 0xff) * saved_weight) / output_alpha) << 16) |
        ((unsigned) clamp_byte((int)
          (((group >> 8) & 0xff) * group_weight +
           ((saved >> 8) & 0xff) * saved_weight) / output_alpha) << 8) |
        (unsigned) clamp_byte((int)
          ((group & 0xff) * group_weight +
           (saved & 0xff) * saved_weight) / output_alpha);
    }
  }
}

static void paint_one(CpuPaint *paint, const ta_Frame *frame,
  uint32_t command_index)
{
  const ta_GpuCommand *command = &frame->commands[command_index];
  switch (command->type) {
    case TA_GPU_CLIP_SET:
      paint->clip_rect = intersect(command_rect(command),
        paint->tile_rect);
      paint->clip_depth = 0;
      break;
    case TA_GPU_CLIP_PUSH:
      if (paint->clip_depth <
          (int) (sizeof(paint->clip_stack) /
            sizeof(paint->clip_stack[0]))) {
        paint->clip_stack[paint->clip_depth++] = paint->clip_rect;
      }
      paint->clip_rect = intersect(paint->clip_rect,
        command_rect(command));
      break;
    case TA_GPU_CLIP_POP:
      if (paint->clip_depth > 0) {
        paint->clip_rect = paint->clip_stack[--paint->clip_depth];
      }
      break;
    case TA_GPU_TRANSFORM_PUSH: {
      int is_invertible;
      if (paint->transform_depth <
          (int) (sizeof(paint->transform_stack) /
            sizeof(paint->transform_stack[0]))) {
        paint->transform_stack[paint->transform_depth++] =
          paint->transform;
      }
      paint->transform = ta_affine_multiply(paint->transform,
        command_affine(command));
      paint->transform_inverse = ta_affine_invert(paint->transform,
        &is_invertible);
      (void) is_invertible;
      break;
    }
    case TA_GPU_TRANSFORM_POP:
      if (paint->transform_depth > 0) {
        int is_invertible;
        paint->transform =
          paint->transform_stack[--paint->transform_depth];
        paint->transform_inverse = ta_affine_invert(paint->transform,
          &is_invertible);
        (void) is_invertible;
      }
      break;
    case TA_GPU_ALPHA_BEGIN:
      alpha_begin(paint, command);
      break;
    case TA_GPU_ALPHA_END:
      alpha_end(paint);
      break;
    case TA_GPU_SHAPES_BEGIN:
      if (paint->shape_group_depth == 0) {
        paint->shape_group_start = (int) command_index;
        paint->shape_child_count = 0;
        paint->shape_child_overflow = 0;
      }
      paint->shape_group_depth++;
      break;
    case TA_GPU_SHAPES_END:
      if (paint->shape_group_depth > 0) {
        paint->shape_group_depth--;
        if (paint->shape_group_depth == 0 && paint->shape_group_start >= 0) {
          draw_shape_group(paint, frame, paint->shape_group_start);
          paint->shape_group_start = -1;
        }
      }
      break;
    case TA_GPU_RECT:
      if (paint->shape_group_depth > 0) {
        if (paint->shape_child_count < TA_CPU_SHAPE_CHILD_CAPACITY) {
          CpuShapeChild *child =
            &paint->shape_children[paint->shape_child_count++];
          child->command_index = command_index;
          child->clip = paint->clip_rect;
          child->inverse_transform = paint->transform_inverse;
        } else {
          paint->shape_child_overflow = 1;
        }
      } else {
        draw_rect(paint, command);
      }
      break;
    case TA_GPU_CIRCLE:
      if (paint->shape_group_depth > 0) {
        if (paint->shape_child_count < TA_CPU_SHAPE_CHILD_CAPACITY) {
          CpuShapeChild *child =
            &paint->shape_children[paint->shape_child_count++];
          child->command_index = command_index;
          child->clip = paint->clip_rect;
          child->inverse_transform = paint->transform_inverse;
        } else {
          paint->shape_child_overflow = 1;
        }
      } else {
        draw_circle(paint, command, 0);
      }
      break;
    case TA_GPU_RING:
      if (paint->shape_group_depth > 0) {
        if (paint->shape_child_count < TA_CPU_SHAPE_CHILD_CAPACITY) {
          CpuShapeChild *child =
            &paint->shape_children[paint->shape_child_count++];
          child->command_index = command_index;
          child->clip = paint->clip_rect;
          child->inverse_transform = paint->transform_inverse;
        } else {
          paint->shape_child_overflow = 1;
        }
      } else {
        draw_circle(paint, command, 1);
      }
      break;
    case TA_GPU_DIAMOND:
      if (paint->shape_group_depth > 0) {
        if (paint->shape_child_count < TA_CPU_SHAPE_CHILD_CAPACITY) {
          CpuShapeChild *child =
            &paint->shape_children[paint->shape_child_count++];
          child->command_index = command_index;
          child->clip = paint->clip_rect;
          child->inverse_transform = paint->transform_inverse;
        } else {
          paint->shape_child_overflow = 1;
        }
      } else {
        draw_diamond(paint, command);
      }
      break;
    case TA_GPU_TEXTURE:
      if (paint->shape_group_depth == 0) { draw_texture(paint, command); }
      break;
    case TA_GPU_GLYPHS:
      if (paint->shape_group_depth == 0) {
        draw_glyphs(paint, frame, command);
      }
      break;
    case TA_GPU_TRIANGLES:
      if (paint->shape_group_depth == 0) {
        draw_triangles(paint, frame, command);
      }
      break;
    case TA_GPU_LINES:
      if (paint->shape_group_depth == 0) {
        draw_lines(paint, frame, command);
      }
      break;
    /* Transforms are accepted by the ABI but not implemented by the CPU
    ** reference path yet. The core does not emit them; a backend which does
    ** support them owns the semantics. */
    default:
      break;
  }
}

static void paint_begin(CpuPaint *paint, ta_CpuBackend *backend, ta_Rect tile) {
  memset(paint, 0, sizeof(*paint));
  paint->backend = backend;
  paint->clip_rect = tile;
  paint->tile_rect = tile;
  paint->transform = ta_affine_identity();
  paint->transform_inverse = paint->transform;
  paint->shape_group_start = -1;
  clear_rect(backend, tile);
}

static void paint_finish(CpuPaint *paint) {
  /* A malformed stream can leave a barrier open; flush inner levels so the
  ** tile is not left transparent. The validator reports the imbalance. */
  while (paint->alpha_depth > 0) {
    alpha_end(paint);
  }
}

static void replay(ta_CpuBackend *backend, const ta_Frame *frame,
  ta_Rect tile)
{
  CpuPaint paint;
  uint32_t command_index;
  paint_begin(&paint, backend, tile);
  for (command_index = 0; command_index < frame->command_count;
      command_index++) {
    paint_one(&paint, frame, command_index);
  }
  paint_finish(&paint);
}

static int rect_contains(ta_Rect outer, ta_Rect inner) {
  return outer.x <= inner.x && outer.y <= inner.y &&
    outer.x + outer.w >= inner.x + inner.w &&
    outer.y + outer.h >= inner.y + inner.h;
}

static uint32_t tile_paint_start(const ta_Frame *frame, ta_Rect tile,
  const ta_CacheTileCommands *commands)
{
  uint32_t start = 0;
  uint32_t entry_index;
  int composition_depth = 0;
  for (entry_index = 0; entry_index < commands->count; entry_index++) {
    uint32_t command_index = commands->command_indices[entry_index];
    const ta_GpuCommand *command;
    if (command_index >= frame->command_count) { continue; }
    command = &frame->commands[command_index];
    if (command->type == TA_GPU_ALPHA_BEGIN ||
        command->type == TA_GPU_SHAPES_BEGIN) {
      composition_depth++;
    } else if (command->type == TA_GPU_ALPHA_END ||
               command->type == TA_GPU_SHAPES_END) {
      if (composition_depth > 0) { composition_depth--; }
    } else if (composition_depth == 0 &&
        (command->flags & TA_GPU_FLAG_OPAQUE) &&
        command->type >= TA_GPU_RECT && command->type <= TA_GPU_TEXTURE &&
        rect_contains(command_rect(command), tile) &&
        rect_contains(commands->clips[entry_index], tile)) {
      /* Everything earlier in the list is hidden behind this command. */
      start = entry_index;
    }
  }
  return start;
}

static void replay_commands(ta_CpuBackend *backend, const ta_Frame *frame,
  ta_Rect tile, const ta_CacheTileCommands *commands)
{
  CpuPaint paint;
  uint32_t entry_index;
  uint32_t first_entry = tile_paint_start(frame, tile, commands);
  paint_begin(&paint, backend, tile);
  for (entry_index = first_entry; entry_index < commands->count;
      entry_index++) {
    uint32_t command_index = commands->command_indices[entry_index];
    if (command_index >= frame->command_count) { continue; }
    paint.clip_rect = intersect(commands->clips[entry_index], tile);
    paint.clip_depth = 0;
    paint.transform = commands->transforms[command_index];
    paint.transform_inverse = ta_affine_invert(paint.transform, NULL);
    paint_one(&paint, frame, command_index);
  }
  paint_finish(&paint);
}

static int cpu_allocate_bins(ta_CpuBackend *cpu_backend, int width,
  int height)
{
  size_t required = ta_cache_bins_memory_required(width, height,
    cpu_backend->tile_size, cpu_backend->bins_max_commands,
    cpu_backend->bins_commands_per_tile, cpu_backend->bins_coarse_shift);
  void *memory;
  if (required == 0) { return 0; }
  memory = ta_memory_alloc(required);
  if (!memory) { return 0; }
  if (!ta_cache_enable_bins(&cpu_backend->cache, memory, required,
      cpu_backend->bins_max_commands, cpu_backend->bins_commands_per_tile,
      cpu_backend->bins_coarse_shift)) {
    ta_memory_free(memory);
    return 0;
  }
  cpu_backend->bins_memory = memory;
  cpu_backend->bins_memory_size = required;
  return 1;
}

static int cpu_init(ta_Backend *backend, const ta_SurfaceDesc *description) {
  (void) backend;
  (void) description;
  return 1;
}

static void cpu_shutdown(ta_Backend *backend) {
  ta_CpuBackend *cpu_backend = backend ? backend->user : NULL;
  if (!cpu_backend) { return; }
  ta_memory_free(cpu_backend->alpha_scratch);
  cpu_backend->alpha_scratch = NULL;
  cpu_backend->alpha_scratch_size = 0;
  ta_cache_disable_bins(&cpu_backend->cache);
  ta_memory_free(cpu_backend->bins_memory);
  cpu_backend->bins_memory = NULL;
  cpu_backend->bins_memory_size = 0;
}

static int cpu_resize(ta_Backend *backend, int width, int height, float scale) {
  ta_CpuBackend *cpu_backend = backend->user;
  size_t required;
  void *new_memory = NULL;
  (void) scale;
  if (!cpu_backend->cache.bins) {
    if (!ta_cache_resize(&cpu_backend->cache, width, height)) { return 0; }
    cpu_backend->width = width;
    cpu_backend->height = height;
    return 1;
  }
  required = ta_cache_bins_memory_required(width, height,
    cpu_backend->tile_size, cpu_backend->bins_max_commands,
    cpu_backend->bins_commands_per_tile, cpu_backend->bins_coarse_shift);
  if (required > 0) {
    new_memory = ta_memory_alloc(required);
    if (!new_memory) { return 0; }
  }
  {
    void *old_memory = cpu_backend->bins_memory;
    size_t old_size = cpu_backend->bins_memory_size;
    ta_cache_disable_bins(&cpu_backend->cache);
    if (!ta_cache_resize(&cpu_backend->cache, width, height)) {
      if (old_memory) {
        ta_cache_enable_bins(&cpu_backend->cache, old_memory, old_size,
          cpu_backend->bins_max_commands,
          cpu_backend->bins_commands_per_tile,
          cpu_backend->bins_coarse_shift);
      }
      ta_memory_free(new_memory);
      return 0;
    }
    cpu_backend->bins_memory = NULL;
    cpu_backend->bins_memory_size = 0;
    ta_memory_free(old_memory);
    if (new_memory) {
      if (!ta_cache_enable_bins(&cpu_backend->cache, new_memory, required,
          cpu_backend->bins_max_commands,
          cpu_backend->bins_commands_per_tile,
          cpu_backend->bins_coarse_shift)) {
        ta_memory_free(new_memory);
        return 0;
      }
      cpu_backend->bins_memory = new_memory;
      cpu_backend->bins_memory_size = required;
    }
  }
  cpu_backend->width = width;
  cpu_backend->height = height;
  return 1;
}

static int cpu_create_texture(ta_Backend *backend,
  const ta_TextureDesc *description, ta_TextureId *out_texture)
{
  ta_CpuBackend *cpu_backend = backend->user;
  int texture_index;
  for (texture_index = 0; texture_index < cpu_backend->texture_count;
      texture_index++) {
    if (cpu_backend->textures[texture_index].width == 0) { break; }
  }
  if (texture_index == cpu_backend->texture_count) {
    if (texture_index >= TA_CPU_MAX_TEXTURES) { return 0; }
    cpu_backend->texture_count++;
  }
  cpu_backend->textures[texture_index].width = description->width;
  cpu_backend->textures[texture_index].height = description->height;
  cpu_backend->textures[texture_index].format = description->format;
  cpu_backend->textures[texture_index].flags = description->flags;
  cpu_backend->textures[texture_index].pixels = description->native;
  *out_texture = (ta_TextureId) (
    (cpu_backend->texture_generations[texture_index] << 16) |
    (uint32_t) (texture_index + 1));
  return 1;
}

static void cpu_destroy_texture(ta_Backend *backend, ta_TextureId texture_id) {
  ta_CpuBackend *cpu_backend = backend->user;
  {
    uint32_t index = texture_id & 0xffffu;
    uint32_t generation = texture_id >> 16;
    if (index > 0 && index <= (uint32_t) cpu_backend->texture_count &&
        cpu_backend->texture_generations[index - 1] == generation) {
      memset(&cpu_backend->textures[index - 1], 0, sizeof(ta_CpuTexture));
      cpu_backend->texture_generations[index - 1]++;
      ta_cache_invalidate(&cpu_backend->cache);
    }
  }
}

static int cpu_update_texture(ta_Backend *backend, ta_TextureId texture_id,
  const ta_TextureUpdate *texture_update)
{
  ta_CpuBackend *cpu_backend = backend->user;
  uint32_t index = texture_id & 0xffffu;
  uint32_t generation = texture_id >> 16;
  ta_CpuTexture *texture;
  if (!texture_update || index == 0 ||
      index > (uint32_t) cpu_backend->texture_count ||
      cpu_backend->texture_generations[index - 1] != generation) {
    return 0;
  }
  texture = &cpu_backend->textures[index - 1];
  if (texture_update->w <= 0 || texture_update->h <= 0 ||
      texture_update->x < 0 || texture_update->y < 0 ||
      texture_update->x + texture_update->w > texture->width ||
      texture_update->y + texture_update->h > texture->height ||
      !texture_update->pixels) {
    return 0;
  }
  /* R8 coverage textures are sampled from the caller's atlas memory, so an
  ** update is already visible without copying. The tile hashes cannot see
  ** that mutation, so invalidate them here. Other formats would need an owned
  ** staging buffer; reject them rather than silently ignoring bytes. */
  if (texture->format != TA_TEXTURE_R8) { return 0; }
  ta_cache_invalidate(&cpu_backend->cache);
  return 1;
}

static int is_draw_command(const ta_GpuCommand *command) {
  return command->type >= TA_GPU_RECT && command->type <= TA_GPU_TRIANGLES;
}

static int cpu_submit(ta_Backend *backend, const ta_Frame *frame,
  ta_PaintStats *stats)
{
  ta_CpuBackend *cpu_backend = backend->user;
  ta_PaintValidation validation;
  ta_CacheStats cache_stats;
  int dirty_tile_count;
  int tile_index;
  uint32_t command_index;
  double submit_start = cpu_now_ms();
  double phase_start;

  memset(stats, 0, sizeof(*stats));
  stats->status = TA_PAINT_STATUS_SKIPPED;
  stats->tiles_total = (uint32_t) (cpu_backend->cache.cols *
    cpu_backend->cache.rows);
  if (!frame) {
    stats->status = TA_PAINT_STATUS_ERROR_INVALID;
    return TA_PAINT_STATUS_ERROR_INVALID;
  }
  stats->commands_total = frame->command_count;
  if (ta_frame_validate(frame, TA_FRAME_VALIDATE_ALLOW_CUSTOM |
      TA_FRAME_VALIDATE_GROUP_BOUNDS, &validation) !=
      TA_PAINT_STATUS_PAINTED) {
    stats->status = validation.status;
    return validation.status;
  }
  if (frame->flags & TA_FRAME_FORCE_PAINT) {
    ta_cache_invalidate(&cpu_backend->cache);
  }
  phase_start = cpu_now_ms();
  dirty_tile_count = ta_cache_update_binned(&cpu_backend->cache, frame,
    &cache_stats);
  stats->hash_time_ms = cpu_now_ms() - phase_start;
  stats->bin_time_ms = 0.0;
  stats->hash_skipped = cache_stats.hash_skipped;
  stats->commands_binned = cache_stats.commands_binned;
  stats->max_commands_per_tile = cache_stats.max_commands_per_tile;
  stats->tile_list_overflows = cache_stats.tile_list_overflows;
  stats->dirty_reasons = cpu_backend->cache.dirty_reasons;
  if (dirty_tile_count == 0) {
    stats->tiles_skipped = stats->tiles_total;
    stats->frame_id = frame->frame_id;
    stats->submit_time_ms = cpu_now_ms() - submit_start;
    return TA_PAINT_STATUS_SKIPPED;
  }
  stats->tiles_painted = (uint32_t) dirty_tile_count;
  stats->tiles_skipped =
    stats->tiles_total - (uint32_t) dirty_tile_count;
  phase_start = cpu_now_ms();
  for (tile_index = 0;
      tile_index < cpu_backend->cache.cols * cpu_backend->cache.rows;
      tile_index++) {
    ta_CacheTileCommands tile_commands;
    ta_Rect tile_rect;
    if (!cpu_backend->cache.tiles[tile_index].dirty) { continue; }
    ta_cache_get_tile_rect(&cpu_backend->cache,
      tile_index % cpu_backend->cache.cols,
      tile_index / cpu_backend->cache.cols, &tile_rect);
    if (ta_cache_get_tile_commands(&cpu_backend->cache, tile_index,
        &tile_commands) && !tile_commands.overflow) {
      uint32_t entry_index;
      for (entry_index = 0; entry_index < tile_commands.count;
          entry_index++) {
        uint32_t command_index = tile_commands.command_indices[entry_index];
        if (command_index < frame->command_count &&
            is_draw_command(&frame->commands[command_index])) {
          stats->draw_calls++;
        }
      }
      replay_commands(cpu_backend, frame, tile_rect, &tile_commands);
    } else {
      for (command_index = 0; command_index < frame->command_count;
          command_index++) {
        if (is_draw_command(&frame->commands[command_index])) {
          stats->draw_calls++;
        }
      }
      replay(cpu_backend, frame, tile_rect);
    }
  }
  stats->paint_time_ms = cpu_now_ms() - phase_start;
  for (command_index = 0; command_index < frame->command_count;
      command_index++) {
    if (is_draw_command(&frame->commands[command_index])) {
      stats->draw_commands++;
    } else {
      stats->state_commands++;
    }
  }
  stats->frame_id = frame->frame_id;
  stats->painted = 1;
  stats->status = TA_PAINT_STATUS_PAINTED;
  stats->submit_time_ms = cpu_now_ms() - submit_start;
  return TA_PAINT_STATUS_PAINTED;
}

static int cpu_present(ta_Backend *backend) {
  (void) backend;
  return 1;
}

static void cpu_invalidate(ta_Backend *backend, ta_Rect rect) {
  ta_CpuBackend *cpu_backend = backend->user;
  ta_cache_invalidate_rect(&cpu_backend->cache, rect);
}

static ta_BackendVTable cpu_backend_functions = {
  TA_GPU_ABI_VERSION,
  "cpu",
  cpu_init,
  cpu_shutdown,
  cpu_resize,
  cpu_create_texture,
  cpu_destroy_texture,
  cpu_update_texture,
  cpu_submit,
  cpu_present,
  cpu_invalidate
};


int ta_cpu_backend_init(ta_CpuBackend *cpu_backend, unsigned *pixels,
  int width, int height, int tile_size,
  ta_CacheTile *tiles, int tile_capacity)
{
  return ta_cpu_backend_init_ex(cpu_backend, pixels, width, height,
    tile_size, tiles, tile_capacity, NULL);
}


int ta_cpu_backend_init_ex(ta_CpuBackend *cpu_backend, unsigned *pixels,
  int width, int height, int tile_size,
  ta_CacheTile *tiles, int tile_capacity,
  const ta_CpuBackendConfig *config)
{
  memset(cpu_backend, 0, sizeof(*cpu_backend));
  cpu_backend->pixels = pixels;
  cpu_backend->width = width;
  cpu_backend->height = height;
  cpu_backend->tiles = tiles;
  cpu_backend->tile_capacity = tile_capacity;
  cpu_backend->tile_size = tile_size > 0 ? tile_size : TA_CACHE_TILE_SIZE;
  cpu_backend->bins_max_commands = config && config->max_commands > 0
    ? config->max_commands : TA_CACHE_DEFAULT_MAX_COMMANDS;
  cpu_backend->bins_commands_per_tile =
    config && config->commands_per_tile > 0
    ? config->commands_per_tile : TA_CACHE_DEFAULT_COMMANDS_PER_TILE;
  cpu_backend->bins_coarse_shift = config && config->coarse_shift > 0
    ? config->coarse_shift : TA_CACHE_DEFAULT_COARSE_SHIFT;
  if (cpu_backend->bins_coarse_shift > 8) { return 0; }
  if (!ta_cache_init(&cpu_backend->cache, width, height,
      cpu_backend->tile_size, tiles, tile_capacity)) {
    return 0;
  }
  {
    size_t stride = (size_t) cpu_backend->tile_size;
    if (stride > (size_t) -1 / stride ||
        stride * stride > (size_t) -1 / TA_CPU_ALPHA_DEPTH) {
      return 0;
    }
    cpu_backend->alpha_scratch_size = stride * stride *
      TA_CPU_ALPHA_DEPTH;
    cpu_backend->alpha_scratch = ta_memory_calloc(
      cpu_backend->alpha_scratch_size, sizeof(unsigned));
    if (!cpu_backend->alpha_scratch) {
      cpu_backend->alpha_scratch_size = 0;
      return 0;
    }
  }
  if (!cpu_allocate_bins(cpu_backend, width, height)) {
    ta_memory_free(cpu_backend->alpha_scratch);
    cpu_backend->alpha_scratch = NULL;
    cpu_backend->alpha_scratch_size = 0;
    return 0;
  }
  cpu_backend->backend.vt = &cpu_backend_functions;
  cpu_backend->backend.user = cpu_backend;
  return 1;
}


ta_Backend *ta_cpu_backend(ta_CpuBackend *cpu_backend) {
  return &cpu_backend->backend;
}
