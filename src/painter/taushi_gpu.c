/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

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
  ta_GpuCommand *cmd = push_command(list, TA_GPU_ALPHA_BEGIN);
  if (cmd) {
    set_rect(cmd, bounds);
    cmd->p0 = opacity;
  }
  return cmd;
}


ta_GpuCommand *ta_gpu_alpha_end(ta_GpuList *list) {
  return push_command(list, TA_GPU_ALPHA_END);
}


ta_GpuCommand *ta_gpu_shapes_begin(ta_GpuList *list, ta_Rect bounds,
  ta_Color fill, ta_Color outline, float outline_width)
{
  ta_GpuCommand *cmd = push_command(list, TA_GPU_SHAPES_BEGIN);
  if (cmd) {
    set_rect(cmd, bounds);
    cmd->color = fill;
    cmd->data0 = pack_color(outline);
    cmd->p0 = outline_width;
  }
  return cmd;
}


ta_GpuCommand *ta_gpu_shapes_end(ta_GpuList *list) {
  return push_command(list, TA_GPU_SHAPES_END);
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


int ta_frame_validate(const ta_Frame *frame, uint32_t options,
  ta_PaintValidation *validation) {
  ta_PaintValidation local;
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
    int reason = TA_PAINT_VALID;
    if (command->type == TA_GPU_NONE ||
        (command->type >= TA_GPU_COUNT &&
         !(options & TA_FRAME_VALIDATE_ALLOW_CUSTOM))) {
      reason = TA_PAINT_INVALID_COMMAND_TYPE;
    } else if (is_draw_command_type(command->type) &&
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
    } else if (command->type == TA_GPU_SHAPES_BEGIN) {
      group_depth++;
    } else if (command->type == TA_GPU_SHAPES_END) {
      if (group_depth == 0) { reason = TA_PAINT_UNBALANCED_GROUP; }
      else { group_depth--; }
    } else if (command->type == TA_GPU_ALPHA_BEGIN) {
      alpha_depth++;
    } else if (command->type == TA_GPU_ALPHA_END) {
      if (alpha_depth == 0) { reason = TA_PAINT_UNBALANCED_GROUP; }
      else { alpha_depth--; }
    } else if (command->type == TA_GPU_TRANSFORM_PUSH) {
      transform_depth++;
    } else if (command->type == TA_GPU_TRANSFORM_POP) {
      if (transform_depth == 0) { reason = TA_PAINT_UNBALANCED_TRANSFORM; }
      else { transform_depth--; }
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
