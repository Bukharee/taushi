/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <limits.h>
#include <math.h>
#include <string.h>
#include "taushi_gpu.h"

static uint32_t pack_color(ta_Color color) {
  return (uint32_t) color.r |
         ((uint32_t) color.g << 8) |
         ((uint32_t) color.b << 16) |
         ((uint32_t) color.a << 24);
}

uint32_t ta_gpu_pack_color(ta_Color color) {
  return pack_color(color);
}

static ta_GpuCommand *push_command(ta_GpuList *list, ta_GpuCommandType type) {
  ta_GpuCommand *cmd;
  if (!list->commands || list->command_count >= list->command_capacity) {
    return NULL;
  }
  cmd = &list->commands[list->command_count++];
  memset(cmd, 0, sizeof(*cmd));
  cmd->type = type;
  cmd->texture = TA_GPU_NO_TEXTURE;
  return cmd;
}

static void set_rect(ta_GpuCommand *cmd, ta_Rect rect);

static ta_Rect empty_rect(void) {
  ta_Rect rect = { 0, 0, 0, 0 };
  return rect;
}

static int union_rect(ta_Rect first_rect, ta_Rect second_rect,
  ta_Rect *out)
{
  int64_t min_x, min_y, max_x, max_y;
  if (first_rect.w <= 0 || first_rect.h <= 0) {
    *out = second_rect;
    return 1;
  }
  if (second_rect.w <= 0 || second_rect.h <= 0) {
    *out = first_rect;
    return 1;
  }
  min_x = first_rect.x < second_rect.x ? first_rect.x : second_rect.x;
  min_y = first_rect.y < second_rect.y ? first_rect.y : second_rect.y;
  max_x = (int64_t) first_rect.x + first_rect.w >
    (int64_t) second_rect.x + second_rect.w
    ? (int64_t) first_rect.x + first_rect.w
    : (int64_t) second_rect.x + second_rect.w;
  max_y = (int64_t) first_rect.y + first_rect.h >
    (int64_t) second_rect.y + second_rect.h
    ? (int64_t) first_rect.y + first_rect.h
    : (int64_t) second_rect.y + second_rect.h;
  if (max_x - min_x > INT_MAX || max_y - min_y > INT_MAX) { return 0; }
  out->x = (int) min_x;
  out->y = (int) min_y;
  out->w = (int) (max_x - min_x);
  out->h = (int) (max_y - min_y);
  return 1;
}

static int shape_style_padding(float outline_width, float glow_radius) {
  float radius = outline_width > glow_radius ? outline_width : glow_radius;
  if (radius <= 0.0f) { return 0; }
  if (radius > 100000.0f) { radius = 100000.0f; }
  return (int) (radius + 0.999f) + 1;
}

static int expand_rect(ta_Rect rect, int padding, ta_Rect *out) {
  int64_t min_x, min_y, max_x, max_y;
  if (rect.w <= 0 || rect.h <= 0 || padding <= 0) {
    *out = rect;
    return 1;
  }
  min_x = (int64_t) rect.x - padding;
  min_y = (int64_t) rect.y - padding;
  max_x = (int64_t) rect.x + rect.w + padding;
  max_y = (int64_t) rect.y + rect.h + padding;
  if (min_x < INT_MIN || min_y < INT_MIN ||
      max_x > INT_MAX || max_y > INT_MAX ||
      max_x - min_x > INT_MAX || max_y - min_y > INT_MAX) {
    return 0;
  }
  out->x = (int) min_x;
  out->y = (int) min_y;
  out->w = (int) (max_x - min_x);
  out->h = (int) (max_y - min_y);
  return 1;
}

static int list_coordinate(float value, int *out) {
  if (!(value > (float) INT_MIN && value < (float) INT_MAX)) { return 0; }
  *out = (int) value;
  return 1;
}

static int list_child_bounds(const ta_GpuList *list, uint32_t begin_index,
  ta_Rect *out)
{
  ta_Rect bounds = empty_rect();
  uint32_t command_index;
  for (command_index = begin_index + 1;
      command_index < list->command_count; command_index++) {
    const ta_GpuCommand *command = &list->commands[command_index];
    switch (command->type) {
      case TA_GPU_CLIP_SET:
      case TA_GPU_CLIP_PUSH:
      case TA_GPU_CLIP_POP:
      case TA_GPU_TRANSFORM_PUSH:
      case TA_GPU_TRANSFORM_POP:
      case TA_GPU_SHAPES_BEGIN:
      case TA_GPU_ALPHA_BEGIN:
        break;
      default:
        if (command->w > 0.0f && command->h > 0.0f) {
          ta_Rect command_rect;
          if (!list_coordinate(command->x, &command_rect.x) ||
              !list_coordinate(command->y, &command_rect.y) ||
              !list_coordinate(command->w, &command_rect.w) ||
              !list_coordinate(command->h, &command_rect.h)) {
            return 0;
          }
          if (!union_rect(bounds, command_rect, &bounds)) { return 0; }
        }
        break;
    }
  }
  *out = bounds;
  return 1;
}

static ta_GpuCommand *begin_composition(ta_GpuList *list,
  ta_GpuCommandType type)
{
  ta_GpuCommand *command;
  if (!list->commands ||
      list->command_count >= list->command_capacity ||
      list->composition_depth >= TA_GPU_COMPOSITION_DEPTH) {
    return NULL;
  }
  command = push_command(list, type);
  if (!command) { return NULL; }
  list->composition_commands[list->composition_depth++] =
    list->command_count - 1;
  return command;
}

static ta_GpuCommand *end_composition(ta_GpuList *list,
  ta_GpuCommandType type)
{
  ta_GpuCommand *command;
  ta_Rect bounds;
  uint32_t begin_index;
  ta_GpuCommand *begin;
  if (!list->commands || list->command_count >= list->command_capacity) {
    return NULL;
  }
  if (list->composition_depth <= 0) {
    return push_command(list, type);
  }
  begin_index = list->composition_commands[--list->composition_depth];
  begin = &list->commands[begin_index];
  {
    ta_Rect begin_bounds;
    ta_Rect child_bounds;
    if (!list_coordinate(begin->x, &begin_bounds.x) ||
        !list_coordinate(begin->y, &begin_bounds.y) ||
        !list_coordinate(begin->w, &begin_bounds.w) ||
        !list_coordinate(begin->h, &begin_bounds.h) ||
        !list_child_bounds(list, begin_index, &child_bounds) ||
        !union_rect(begin_bounds, child_bounds, &bounds) ||
        (begin->type == TA_GPU_SHAPES_BEGIN &&
         !expand_rect(bounds,
           shape_style_padding(begin->p0, begin->p1), &bounds))) {
      list->composition_overflow = 1;
      bounds = empty_rect();
      bounds.w = -1;
      bounds.h = -1;
    }
  }
  set_rect(begin, bounds);
  command = push_command(list, type);
  if (command) { set_rect(command, bounds); }
  return command;
}

static void set_rect(ta_GpuCommand *cmd, ta_Rect rect) {
  cmd->x = (float) rect.x;
  cmd->y = (float) rect.y;
  cmd->w = (float) rect.w;
  cmd->h = (float) rect.h;
}

static int append_vertices(ta_GpuList *list, const ta_Vertex *vertices,
  uint32_t count, uint32_t *first)
{
  if (count == 0) { return 0; }
  if (!list->vertices || !vertices ||
      list->vertex_capacity - list->vertex_count < count) {
    return 0;
  }
  *first = list->vertex_count;
  memcpy(&list->vertices[list->vertex_count], vertices,
    count * sizeof(*vertices));
  list->vertex_count += count;
  return 1;
}

static int append_glyphs(ta_GpuList *list, const ta_Glyph *glyphs,
  uint32_t count, uint32_t *first)
{
  if (count == 0) { return 0; }
  if (!list->glyphs || !glyphs ||
      list->glyph_capacity - list->glyph_count < count) {
    return 0;
  }
  *first = list->glyph_count;
  memcpy(&list->glyphs[list->glyph_count], glyphs, count * sizeof(*glyphs));
  list->glyph_count += count;
  return 1;
}


void ta_gpu_list_init(ta_GpuList *list,
  ta_GpuCommand *commands, uint32_t command_capacity,
  ta_Vertex *vertices, uint32_t vertex_capacity,
  ta_Glyph *glyphs, uint32_t glyph_capacity)
{
  memset(list, 0, sizeof(*list));
  list->commands = commands;
  list->command_capacity = commands ? command_capacity : 0;
  list->vertices = vertices;
  list->vertex_capacity = vertices ? vertex_capacity : 0;
  list->glyphs = glyphs;
  list->glyph_capacity = glyphs ? glyph_capacity : 0;
}


void ta_gpu_list_reset(ta_GpuList *list) {
  list->command_count = 0;
  list->vertex_count = 0;
  list->glyph_count = 0;
  list->composition_depth = 0;
  list->composition_overflow = 0;
}


ta_GpuCommand *ta_gpu_push(ta_GpuList *list, ta_GpuCommandType type) {
  return push_command(list, type);
}


ta_GpuCommand *ta_gpu_rect(ta_GpuList *list, ta_Rect rect,
  ta_Color color, float radius)
{
  ta_GpuCommand *cmd = push_command(list, TA_GPU_RECT);
  if (cmd) {
    set_rect(cmd, rect);
    cmd->color = color;
    cmd->p0 = radius;
  }
  return cmd;
}


ta_GpuCommand *ta_gpu_circle(ta_GpuList *list, ta_Rect rect, ta_Color color) {
  ta_GpuCommand *cmd = push_command(list, TA_GPU_CIRCLE);
  if (cmd) {
    set_rect(cmd, rect);
    cmd->color = color;
  }
  return cmd;
}


ta_GpuCommand *ta_gpu_ring(ta_GpuList *list, ta_Rect rect,
  ta_Color color, float thickness)
{
  ta_GpuCommand *cmd = push_command(list, TA_GPU_RING);
  if (cmd) {
    set_rect(cmd, rect);
    cmd->color = color;
    cmd->p0 = thickness;
  }
  return cmd;
}


ta_GpuCommand *ta_gpu_texture(ta_GpuList *list, ta_Rect rect,
  ta_TextureId texture, ta_Color tint)
{
  return ta_gpu_texture_uv(list, rect, texture, tint, 0.0f, 0.0f, 1.0f, 1.0f);
}


ta_GpuCommand *ta_gpu_texture_uv(ta_GpuList *list, ta_Rect rect,
  ta_TextureId texture, ta_Color tint,
  float u0, float v0, float u1, float v1)
{
  ta_GpuCommand *cmd = push_command(list, TA_GPU_TEXTURE);
  if (cmd) {
    set_rect(cmd, rect);
    cmd->texture = texture;
    cmd->color = tint;
    cmd->p0 = u0;
    cmd->p1 = v0;
    cmd->p2 = u1;
    cmd->p3 = v1;
  }
  return cmd;
}


ta_GpuCommand *ta_gpu_glyphs(ta_GpuList *list, ta_Rect bounds,
  ta_TextureId atlas, ta_Color color, const ta_Glyph *glyphs,
  uint32_t glyph_count)
{
  uint32_t first;
  ta_GpuCommand *cmd;
  if (!append_glyphs(list, glyphs, glyph_count, &first)) { return NULL; }
  cmd = push_command(list, TA_GPU_GLYPHS);
  if (!cmd) {
    list->glyph_count -= glyph_count;
    return NULL;
  }
  set_rect(cmd, bounds);
  cmd->texture = atlas;
  cmd->color = color;
  cmd->data0 = first;
  cmd->data1 = glyph_count;
  return cmd;
}


ta_GpuCommand *ta_gpu_triangles(ta_GpuList *list, ta_Rect bounds,
  const ta_Vertex *vertices, uint32_t vertex_count)
{
  uint32_t first;
  ta_GpuCommand *cmd;
  if (!append_vertices(list, vertices, vertex_count, &first)) { return NULL; }
  cmd = push_command(list, TA_GPU_TRIANGLES);
  if (!cmd) {
    list->vertex_count -= vertex_count;
    return NULL;
  }
  set_rect(cmd, bounds);
  cmd->data0 = first;
  cmd->data1 = vertex_count;
  return cmd;
}


ta_GpuCommand *ta_gpu_lines(ta_GpuList *list, ta_Rect bounds,
  const ta_Vertex *vertices, uint32_t vertex_count, float width)
{
  uint32_t first;
  ta_GpuCommand *cmd;
  if (!append_vertices(list, vertices, vertex_count, &first)) { return NULL; }
  cmd = push_command(list, TA_GPU_LINES);
  if (!cmd) {
    list->vertex_count -= vertex_count;
    return NULL;
  }
  set_rect(cmd, bounds);
  cmd->p0 = width;
  cmd->data0 = first;
  cmd->data1 = vertex_count;
  return cmd;
}


ta_GpuCommand *ta_gpu_clip_push(ta_GpuList *list, ta_Rect rect) {
  ta_GpuCommand *cmd = push_command(list, TA_GPU_CLIP_PUSH);
  if (cmd) { set_rect(cmd, rect); }
  return cmd;
}


ta_GpuCommand *ta_gpu_clip_pop(ta_GpuList *list) {
  return push_command(list, TA_GPU_CLIP_POP);
}


ta_GpuCommand *ta_gpu_alpha_begin(ta_GpuList *list,
  ta_Rect bounds, float opacity)
{
  ta_GpuCommand *cmd = begin_composition(list, TA_GPU_ALPHA_BEGIN);
  if (cmd) {
    set_rect(cmd, bounds);
    cmd->p0 = opacity;
  }
  return cmd;
}


ta_GpuCommand *ta_gpu_alpha_end(ta_GpuList *list) {
  return end_composition(list, TA_GPU_ALPHA_END);
}


ta_GpuCommand *ta_gpu_shapes_begin(ta_GpuList *list, ta_Rect bounds,
  ta_Color fill, ta_Color outline, float outline_width)
{
  ta_GpuCommand *cmd = begin_composition(list, TA_GPU_SHAPES_BEGIN);
  if (cmd) {
    set_rect(cmd, bounds);
    cmd->color = fill;
    cmd->data0 = pack_color(outline);
    cmd->p0 = outline_width;
  }
  return cmd;
}


ta_GpuCommand *ta_gpu_shapes_end(ta_GpuList *list) {
  return end_composition(list, TA_GPU_SHAPES_END);
}


ta_GpuCommand *ta_gpu_transform_push(ta_GpuList *list, ta_Rect bounds,
  float a, float b, float c, float d, float e, float f)
{
  ta_GpuCommand *cmd = push_command(list, TA_GPU_TRANSFORM_PUSH);
  if (cmd) {
    union { float f; uint32_t u; } u;
    set_rect(cmd, bounds);
    cmd->p0 = a;
    cmd->p1 = b;
    cmd->p2 = c;
    cmd->p3 = d;
    u.f = e;
    cmd->data0 = u.u;
    u.f = f;
    cmd->data1 = u.u;
  }
  return cmd;
}


ta_GpuCommand *ta_gpu_transform_pop(ta_GpuList *list) {
  return push_command(list, TA_GPU_TRANSFORM_POP);
}


static int is_draw_command_type(ta_GpuCommandType type) {
  return type >= TA_GPU_RECT && type <= TA_GPU_TRIANGLES;
}


static int validation_min(int first, int second) {
  return first < second ? first : second;
}

static int validation_max(int first, int second) {
  return first > second ? first : second;
}

static ta_Rect validation_rect(int x, int y, int width, int height) {
  ta_Rect rect = { x, y, width, height };
  return rect;
}

/* Converting a NaN or an out-of-range float to int is undefined behavior. A
** malformed frame must be rejected, not crash the validator. */
static int validation_coordinate(float value) {
  if (!(value > -2147483648.0f && value < 2147483648.0f)) { return 0; }
  return (int) value;
}

static int validation_union(ta_Rect first_rect, ta_Rect second_rect,
  ta_Rect *out)
{
  int64_t min_x, min_y, max_x, max_y;
  if (first_rect.w <= 0 || first_rect.h <= 0) {
    *out = second_rect;
    return 1;
  }
  if (second_rect.w <= 0 || second_rect.h <= 0) {
    *out = first_rect;
    return 1;
  }
  min_x = validation_min(first_rect.x, second_rect.x);
  min_y = validation_min(first_rect.y, second_rect.y);
  max_x = validation_max((int64_t) first_rect.x + first_rect.w,
    (int64_t) second_rect.x + second_rect.w);
  max_y = validation_max((int64_t) first_rect.y + first_rect.h,
    (int64_t) second_rect.y + second_rect.h);
  if (max_x - min_x > INT_MAX || max_y - min_y > INT_MAX) { return 0; }
  *out = validation_rect((int) min_x, (int) min_y,
    (int) (max_x - min_x), (int) (max_y - min_y));
  return 1;
}

static int validation_contains(ta_Rect outer, ta_Rect inner) {
  if (inner.w <= 0 || inner.h <= 0) { return 1; }
  return outer.x <= inner.x && outer.y <= inner.y &&
    outer.x + outer.w >= inner.x + inner.w &&
    outer.y + outer.h >= inner.y + inner.h;
}

int ta_frame_validate(const ta_Frame *frame, uint32_t options,
  ta_PaintValidation *validation) {
  ta_PaintValidation local;
  ta_Rect group_bounds[32];
  ta_Rect group_union[32];
  int group_kind[32];
  int group_stack = 0;
  int clip_depth = 0;
  int group_depth = 0;
  int alpha_depth = 0;
  int transform_depth = 0;
  uint32_t command_index;
  if (!validation) { validation = &local; }
  memset(validation, 0, sizeof(*validation));
  if (!frame || (frame->command_count > 0 && !frame->commands)) {
    validation->status = TA_PAINT_STATUS_ERROR_INVALID;
    validation->reason = TA_PAINT_INVALID_COMMAND_RANGE;
    return TA_PAINT_STATUS_ERROR_INVALID;
  }
  if (frame->failed || (frame->flags & TA_FRAME_INVALID)) {
    validation->status = TA_PAINT_STATUS_ERROR_INVALID;
    validation->reason = TA_PAINT_INVALID_FRAME;
    return TA_PAINT_STATUS_ERROR_INVALID;
  }
  if ((frame->glyph_count > 0 && !frame->glyphs) ||
      (frame->vertex_count > 0 && !frame->vertices) ||
      (frame->texture_count > 0 && !frame->textures)) {
    validation->status = TA_PAINT_STATUS_ERROR_INVALID;
    validation->reason = TA_PAINT_INVALID_COMMAND_RANGE;
    return TA_PAINT_STATUS_ERROR_INVALID;
  }

  for (command_index = 0; command_index < frame->command_count;
      command_index++) {
    const ta_GpuCommand *command = &frame->commands[command_index];
    ta_Rect command_bounds = validation_rect(
      validation_coordinate(command->x), validation_coordinate(command->y),
      validation_coordinate(command->w), validation_coordinate(command->h));
    int is_group_begin = command->type == TA_GPU_SHAPES_BEGIN ||
      command->type == TA_GPU_ALPHA_BEGIN;
    int is_group_end = command->type == TA_GPU_SHAPES_END ||
      command->type == TA_GPU_ALPHA_END;
    int reason = TA_PAINT_VALID;
    int stack_index;
    int64_t right = (int64_t) command_bounds.x + command_bounds.w;
    int64_t bottom = (int64_t) command_bounds.y + command_bounds.h;
    if (!isfinite(command->x) || !isfinite(command->y) ||
        !isfinite(command->w) || !isfinite(command->h) ||
        command->x <= (float) INT_MIN || command->x >= (float) INT_MAX ||
        command->y <= (float) INT_MIN || command->y >= (float) INT_MAX ||
        command->w <= (float) INT_MIN || command->w >= (float) INT_MAX ||
        command->h <= (float) INT_MIN || command->h >= (float) INT_MAX) {
      reason = TA_PAINT_INVALID_BOUNDS;
    } else if (right < INT_MIN || right > INT_MAX ||
               bottom < INT_MIN || bottom > INT_MAX) {
      reason = TA_PAINT_INVALID_BOUNDS;
    } else if (command->type == TA_GPU_NONE ||
        (command->type >= TA_GPU_COUNT &&
         !(options & TA_FRAME_VALIDATE_ALLOW_CUSTOM))) {
      reason = TA_PAINT_INVALID_COMMAND_TYPE;
    } else if ((is_draw_command_type(command->type) || is_group_begin ||
                is_group_end) &&
        (command->w < 0.0f || command->h < 0.0f)) {
      reason = TA_PAINT_INVALID_BOUNDS;
    } else if (command->type == TA_GPU_GLYPHS) {
      if (command->data1 > 0 &&
          (command->data0 > frame->glyph_count ||
           command->data1 > frame->glyph_count - command->data0)) {
        reason = TA_PAINT_INVALID_COMMAND_RANGE;
      }
    } else if (command->type == TA_GPU_LINES ||
               command->type == TA_GPU_TRIANGLES) {
      if (command->data1 > 0 &&
          (command->data0 > frame->vertex_count ||
           command->data1 > frame->vertex_count - command->data0)) {
        reason = TA_PAINT_INVALID_COMMAND_RANGE;
      }
    } else if (command->type == TA_GPU_CLIP_PUSH) {
      if (clip_depth >= 32) { reason = TA_PAINT_INVALID_COMMAND_RANGE; }
      clip_depth++;
    } else if (command->type == TA_GPU_CLIP_POP) {
      if (clip_depth == 0) { reason = TA_PAINT_UNBALANCED_CLIP; }
      else { clip_depth--; }
    } else if (command->type == TA_GPU_CLIP_SET) {
      clip_depth = 0;
    } else if (command->type == TA_GPU_SHAPES_END) {
      if (group_depth == 0) { reason = TA_PAINT_UNBALANCED_GROUP; }
    } else if (command->type == TA_GPU_ALPHA_END) {
      if (alpha_depth == 0) { reason = TA_PAINT_UNBALANCED_GROUP; }
    } else if (command->type == TA_GPU_TRANSFORM_PUSH) {
      transform_depth++;
    } else if (command->type == TA_GPU_TRANSFORM_POP) {
      if (transform_depth == 0) { reason = TA_PAINT_UNBALANCED_TRANSFORM; }
      else { transform_depth--; }
    }

    /* Keep the child union of every open group. This is independent of the
    ** backend: a group whose bounds do not contain its children will leave
    ** stale pixels in every tile cache. */
    if (is_group_begin) {
      for (stack_index = 0; stack_index < group_stack; stack_index++) {
        if (!validation_union(group_union[stack_index], command_bounds,
            &group_union[stack_index])) {
          reason = TA_PAINT_INVALID_BOUNDS;
        }
      }
      if (group_stack >= 32) {
        reason = TA_PAINT_INVALID_COMMAND_RANGE;
      } else {
        group_bounds[group_stack] = command_bounds;
        group_union[group_stack] = validation_rect(0, 0, 0, 0);
        group_kind[group_stack] = (int) command->type;
        group_stack++;
      }
      if (command->type == TA_GPU_SHAPES_BEGIN) { group_depth++; }
      else { alpha_depth++; }
    } else if (is_group_end) {
      ta_GpuCommandType expected = command->type == TA_GPU_SHAPES_END
        ? TA_GPU_SHAPES_BEGIN : TA_GPU_ALPHA_BEGIN;
      if (group_stack <= 0 ||
          group_kind[group_stack - 1] != (int) expected) {
        reason = TA_PAINT_UNBALANCED_GROUP;
      } else {
        if ((options & TA_FRAME_VALIDATE_GROUP_BOUNDS) &&
            (!validation_contains(group_bounds[group_stack - 1],
              group_union[group_stack - 1]) ||
             !validation_contains(command_bounds,
              group_union[group_stack - 1]))) {
          reason = TA_PAINT_GROUP_BOUNDS;
        }
        group_stack--;
        if (command->type == TA_GPU_SHAPES_END) {
          if (group_depth > 0) { group_depth--; }
        } else if (alpha_depth > 0) {
          alpha_depth--;
        }
        for (stack_index = 0; stack_index < group_stack; stack_index++) {
          if (!validation_union(group_union[stack_index], command_bounds,
              &group_union[stack_index])) {
            reason = TA_PAINT_INVALID_BOUNDS;
          }
        }
      }
    } else if (is_draw_command_type(command->type)) {
      for (stack_index = 0; stack_index < group_stack; stack_index++) {
        if (!validation_union(group_union[stack_index], command_bounds,
            &group_union[stack_index])) {
          reason = TA_PAINT_INVALID_BOUNDS;
        }
      }
    }

    if (reason != TA_PAINT_VALID) {
      validation->status = TA_PAINT_STATUS_ERROR_INVALID;
      validation->reason = reason;
      validation->command_index = command_index;
      validation->command_type = command->type;
      return TA_PAINT_STATUS_ERROR_INVALID;
    }
  }

  if (clip_depth != 0 || group_depth != 0 || alpha_depth != 0 ||
      transform_depth != 0) {
    validation->status = TA_PAINT_STATUS_ERROR_INVALID;
    validation->reason = clip_depth != 0 ? TA_PAINT_UNBALANCED_CLIP :
      transform_depth != 0 ? TA_PAINT_UNBALANCED_TRANSFORM :
      TA_PAINT_UNBALANCED_GROUP;
    return TA_PAINT_STATUS_ERROR_INVALID;
  }
  validation->status = TA_PAINT_STATUS_PAINTED;
  return TA_PAINT_STATUS_PAINTED;
}


int ta_backend_abi_compatible(const ta_BackendVTable *vt) {
  return vt && (vt->abi_version >> 16) == (TA_GPU_ABI_VERSION >> 16);
}
