/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <string.h>
#include <math.h>
#include "taushi_cpu.h"

typedef struct {
  ta_CpuBackend *backend;
  ta_Rect clip_rect;
  ta_Rect clip_stack[32];
  int clip_depth;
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

static void blend(ta_CpuBackend *backend, int x, int y,
  int red, int green, int blue, int alpha)
{
  unsigned *destination;
  unsigned packed_pixel;
  int destination_red, destination_green, destination_blue;
  if (x < 0 || x >= backend->width || y < 0 || y >= backend->height ||
      alpha <= 0) {
    return;
  }
  destination = &backend->pixels[y * backend->width + x];
  packed_pixel = *destination;
  destination_red = (packed_pixel >> 16) & 0xff;
  destination_green = (packed_pixel >> 8) & 0xff;
  destination_blue = packed_pixel & 0xff;
  if (alpha >= 255) {
    *destination = ((unsigned) 255 << 24) | ((unsigned) red << 16) |
                   ((unsigned) green << 8) | (unsigned) blue;
    return;
  }
  red = (red * alpha + destination_red * (255 - alpha)) / 255;
  green = (green * alpha + destination_green * (255 - alpha)) / 255;
  blue = (blue * alpha + destination_blue * (255 - alpha)) / 255;
  *destination = ((unsigned) 255 << 24) | ((unsigned) red << 16) |
                 ((unsigned) green << 8) | (unsigned) blue;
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
    for (y = (int) glyph->y; y < (int) (glyph->y + glyph->h); y++) {
      for (x = (int) glyph->x; x < (int) (glyph->x + glyph->w); x++) {
        float texture_u, texture_v;
        CpuTexel texel;
        if (x < paint->clip_rect.x ||
            x >= paint->clip_rect.x + paint->clip_rect.w ||
            y < paint->clip_rect.y ||
            y >= paint->clip_rect.y + paint->clip_rect.h) {
          continue;
        }
        texture_u = glyph->u0 + (glyph->u1 - glyph->u0) *
          (float) (x - (int) glyph->x + 0.5f) / glyph->w;
        texture_v = glyph->v0 + (glyph->v1 - glyph->v0) *
          (float) (y - (int) glyph->y + 0.5f) / glyph->h;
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

static void draw_texture(CpuPaint *paint, const ta_GpuCommand *command) {
  ta_CpuTexture *texture = find_texture(paint->backend, command->texture);
  int linear;
  int x, y;
  if (!texture || !texture->pixels) { return; }
  linear = (texture->flags & TA_TEXTURE_SMOOTH) != 0;
  for (y = (int) command->y; y < (int) (command->y + command->h); y++) {
    for (x = (int) command->x; x < (int) (command->x + command->w); x++) {
      float texture_u = command->p0 + (command->p2 - command->p0) *
        (float) (x - (int) command->x + 0.5f) / command->w;
      float texture_v = command->p1 + (command->p3 - command->p1) *
        (float) (y - (int) command->y + 0.5f) / command->h;
      CpuTexel texel;
      if (x < paint->clip_rect.x ||
          x >= paint->clip_rect.x + paint->clip_rect.w ||
          y < paint->clip_rect.y ||
          y >= paint->clip_rect.y + paint->clip_rect.h) {
        continue;
      }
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
  ta_Rect rect = intersect(command_rect(command), paint->clip_rect);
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
      if (radius > 0.0f) {
        float relative_x = (float) x + 0.5f - center_x;
        float relative_y = (float) y + 0.5f - center_y;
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
  ta_Rect rect = intersect(command_rect(command), paint->clip_rect);
  float center_x = command->x + command->w * 0.5f;
  float center_y = command->y + command->h * 0.5f;
  float radius_x = command->w * 0.5f;
  float radius_y = command->h * 0.5f;
  float thickness = is_ring ? command->p0 : 0.0f;
  int min_x = rect.x, min_y = rect.y;
  int max_x = rect.x + rect.w, max_y = rect.y + rect.h;
  for (y = min_y; y < max_y; y++) {
    for (x = min_x; x < max_x; x++) {
      float normalized_x = ((float) x + 0.5f - center_x) / radius_x;
      float normalized_y = ((float) y + 0.5f - center_y) / radius_y;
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
  ta_Rect rect = intersect(command_rect(command), paint->clip_rect);
  int min_x = rect.x, min_y = rect.y;
  int max_x = rect.x + rect.w, max_y = rect.y + rect.h;
  for (y = min_y; y < max_y; y++) {
    for (x = min_x; x < max_x; x++) {
      float normalized_x =
        fabsf((float) x + 0.5f - center_x) / (command->w * 0.5f);
      float normalized_y =
        fabsf((float) y + 0.5f - center_y) / (command->h * 0.5f);
      if (normalized_x + normalized_y > 1.0f) { continue; }
      blend(paint->backend, x, y, command->color.r, command->color.g,
        command->color.b, command->color.a);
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

static void replay(ta_CpuBackend *backend, const ta_Frame *frame,
  ta_Rect tile)
{
  CpuPaint paint;
  uint32_t command_index;
  paint.backend = backend;
  paint.clip_rect = tile;
  paint.clip_depth = 0;
  clear_rect(backend, tile);

  for (command_index = 0; command_index < frame->command_count;
      command_index++) {
    const ta_GpuCommand *command = &frame->commands[command_index];
    switch (command->type) {
      case TA_GPU_CLIP_SET:
        paint.clip_rect = intersect(command_rect(command), tile);
        paint.clip_depth = 0;
        break;
      case TA_GPU_CLIP_PUSH:
        if (paint.clip_depth <
            (int) (sizeof(paint.clip_stack) / sizeof(paint.clip_stack[0]))) {
          paint.clip_stack[paint.clip_depth++] = paint.clip_rect;
        }
        paint.clip_rect = intersect(paint.clip_rect, command_rect(command));
        break;
      case TA_GPU_CLIP_POP:
        if (paint.clip_depth > 0) {
          paint.clip_rect = paint.clip_stack[--paint.clip_depth];
        }
        break;
      case TA_GPU_RECT:
        draw_rect(&paint, command);
        break;
      case TA_GPU_CIRCLE:
        draw_circle(&paint, command, 0);
        break;
      case TA_GPU_RING:
        draw_circle(&paint, command, 1);
        break;
      case TA_GPU_DIAMOND:
        draw_diamond(&paint, command);
        break;
      case TA_GPU_TEXTURE:
        draw_texture(&paint, command);
        break;
      case TA_GPU_GLYPHS:
        draw_glyphs(&paint, frame, command);
        break;
      /* groups, alpha barriers and transforms are GPU-backend features for
      ** now; their children still draw normally in the CPU reference path */
      default:
        break;
    }
  }
}

static int cpu_init(ta_Backend *backend, const ta_SurfaceDesc *description) {
  (void) backend;
  (void) description;
  return 1;
}

static void cpu_shutdown(ta_Backend *backend) {
  (void) backend;
}

static int cpu_resize(ta_Backend *backend, int width, int height, float scale) {
  ta_CpuBackend *cpu_backend = backend->user;
  (void) scale;
  if (!ta_cache_resize(&cpu_backend->cache, width, height)) { return 0; }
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
  ** update is already visible without copying. Other formats would need an
  ** owned staging buffer; reject them rather than silently ignoring bytes. */
  return texture->format == TA_TEXTURE_R8;
}

static int is_draw_command(const ta_GpuCommand *command) {
  return command->type >= TA_GPU_RECT && command->type <= TA_GPU_TRIANGLES;
}

static int cpu_submit(ta_Backend *backend, const ta_Frame *frame,
  ta_PaintStats *stats)
{
  ta_CpuBackend *cpu_backend = backend->user;
  ta_PaintValidation validation;
  int dirty_cursor = 0;
  int dirty_tile_count;
  ta_Rect dirty_rect;
  uint32_t command_index;

  memset(stats, 0, sizeof(*stats));
  stats->status = TA_PAINT_STATUS_SKIPPED;
  stats->tiles_total = (uint32_t) (cpu_backend->cache.cols *
    cpu_backend->cache.rows);
  if (!frame) {
    stats->status = TA_PAINT_STATUS_ERROR_INVALID;
    return TA_PAINT_STATUS_ERROR_INVALID;
  }
  stats->commands_total = frame->command_count;
  if (ta_frame_validate(frame, TA_FRAME_VALIDATE_ALLOW_CUSTOM,
      &validation) != TA_PAINT_STATUS_PAINTED) {
    stats->status = validation.status;
    return validation.status;
  }
  if (frame->flags & TA_FRAME_FORCE_PAINT) {
    ta_cache_invalidate(&cpu_backend->cache);
  }
  dirty_tile_count = ta_cache_update(&cpu_backend->cache, frame);
  stats->hash_skipped = cpu_backend->cache.skipped ? 1u : 0u;
  stats->dirty_reasons = cpu_backend->cache.dirty_reasons;
  if (dirty_tile_count == 0) {
    stats->tiles_skipped = stats->tiles_total;
    stats->frame_id = frame->frame_id;
    return TA_PAINT_STATUS_SKIPPED;
  }
  stats->tiles_painted = (uint32_t) dirty_tile_count;
  stats->tiles_skipped =
    stats->tiles_total - (uint32_t) dirty_tile_count;
  while (ta_cache_next_dirty(&cpu_backend->cache, &dirty_cursor,
      &dirty_rect)) {
    replay(cpu_backend, frame, dirty_rect);
  }
  for (command_index = 0; command_index < frame->command_count;
      command_index++) {
    if (is_draw_command(&frame->commands[command_index])) {
      stats->draw_calls++;
      stats->draw_commands++;
    } else {
      stats->state_commands++;
    }
  }
  stats->frame_id = frame->frame_id;
  stats->painted = 1;
  stats->status = TA_PAINT_STATUS_PAINTED;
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
  memset(cpu_backend, 0, sizeof(*cpu_backend));
  cpu_backend->pixels = pixels;
  cpu_backend->width = width;
  cpu_backend->height = height;
  cpu_backend->tiles = tiles;
  cpu_backend->tile_capacity = tile_capacity;
  cpu_backend->tile_size = tile_size > 0 ? tile_size : TA_CACHE_TILE_SIZE;
  if (!ta_cache_init(&cpu_backend->cache, width, height,
      cpu_backend->tile_size, tiles, tile_capacity)) {
    return 0;
  }
  cpu_backend->backend.vt = &cpu_backend_functions;
  cpu_backend->backend.user = cpu_backend;
  return 1;
}


ta_Backend *ta_cpu_backend(ta_CpuBackend *cpu_backend) {
  return &cpu_backend->backend;
}
