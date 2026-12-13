/*
** Copyright (c) 2024 rxi
**
** Permission is hereby granted, free of charge, to any person obtaining a copy
** of this software and associated documentation files (the "Software"), to
** deal in the Software without restriction, including without limitation the
** rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
** sell copies of the Software, and to permit persons to whom the Software is
** furnished to do so, subject to the following conditions:
**
** The above copyright notice and this permission notice shall be included in
** all copies or substantial portions of the Software.
**
** THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
** IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
** FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
** AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
** LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
** FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
** IN THE SOFTWARE.
*/

#include <string.h>
#include "taushi_cache.h"

#define CACHE_HASH_INITIAL 2166136261u
#define FRAME_HASH_INITIAL 1469598103934665603ull
#define FRAME_HASH_PRIME   1099511628211ull

/* keep in sync with the unclipped rect used by taushi's clip stack */
static ta_Rect cache_unclipped_rect = { 0, 0, 0x1000000, 0x1000000 };


static void cache_hash(unsigned *hash_value, const void *data, int size) {
  const unsigned char *bytes = data;
  while (size--) {
    *hash_value = (*hash_value ^ *bytes++) * 16777619u;
  }
}


static ta_Rect intersect_rects(ta_Rect first_rect, ta_Rect second_rect) {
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


static ta_Rect union_rects(ta_Rect first_rect, ta_Rect second_rect) {
  int min_x, min_y, max_x, max_y;
  if (first_rect.w <= 0 || first_rect.h <= 0) { return second_rect; }
  if (second_rect.w <= 0 || second_rect.h <= 0) { return first_rect; }
  min_x = ta_min(first_rect.x, second_rect.x);
  min_y = ta_min(first_rect.y, second_rect.y);
  max_x = ta_max(first_rect.x + first_rect.w, second_rect.x + second_rect.w);
  max_y = ta_max(first_rect.y + first_rect.h, second_rect.y + second_rect.h);
  return ta_rect(min_x, min_y, max_x - min_x, max_y - min_y);
}


static void reset_tiles(ta_Cache *cache, int make_forced) {
  int index;
  int tile_count = cache->cols * cache->rows;
  for (index = 0; index < tile_count; index++) {
    cache->tiles[index].hash = 0;
    cache->tiles[index].prev = 0;
    cache->tiles[index].seen = 0;
    cache->tiles[index].dirty = 0;
    cache->tiles[index].forced = make_forced ? 1 : 0;
    cache->tiles[index].reason = make_forced ? TA_CACHE_DIRTY_FORCED
      : TA_CACHE_DIRTY_NONE;
  }
  cache->iter_serial = 0;
  cache->dirty_reasons = 0;
}


static int grid_size(int width, int height, int tile_size,
  int *column_count, int *row_count)
{
  int columns, rows;
  if (width <= 0 || height <= 0) { return 0; }
  if (tile_size <= 0) { tile_size = TA_CACHE_TILE_SIZE; }
  columns = (width + tile_size - 1) / tile_size;
  rows = (height + tile_size - 1) / tile_size;
  if (columns <= 0 || rows <= 0 ||
      columns > 0x10000 || rows > 0x10000) { return 0; }
  if (columns > 0x7fffffff / rows) { return 0; }
  *column_count = columns;
  *row_count = rows;
  return 1;
}


static ta_Rect command_rect(const ta_GpuCommand *command) {
  return ta_rect((int) command->x, (int) command->y,
    (int) command->w, (int) command->h);
}


static void digest_bytes(uint64_t *digest, const void *data, size_t size) {
  const unsigned char *bytes = data;
  while (size--) {
    *digest = (*digest ^ *bytes++) * FRAME_HASH_PRIME;
  }
}


static int frame_has_dynamic_command(const ta_Frame *frame) {
  uint32_t command_index;
  if (!frame || !frame->commands) { return 0; }
  for (command_index = 0; command_index < frame->command_count;
      command_index++) {
    if (frame->commands[command_index].flags & TA_GPU_FLAG_DYNAMIC) {
      return 1;
    }
  }
  return 0;
}


uint64_t ta_frame_digest(const ta_Frame *frame) {
  uint64_t digest = FRAME_HASH_INITIAL;
  static const char marker[] = "taushi-frame-v1";
  if (!frame) { return 0; }
  digest_bytes(&digest, marker, sizeof(marker));
  digest_bytes(&digest, &frame->command_count,
    sizeof(frame->command_count));
  if (frame->commands && frame->command_count > 0) {
    digest_bytes(&digest, frame->commands,
      (size_t) frame->command_count * sizeof(*frame->commands));
  }
  digest_bytes(&digest, &frame->glyph_count, sizeof(frame->glyph_count));
  if (frame->glyphs && frame->glyph_count > 0) {
    digest_bytes(&digest, frame->glyphs,
      (size_t) frame->glyph_count * sizeof(*frame->glyphs));
  }
  digest_bytes(&digest, &frame->vertex_count, sizeof(frame->vertex_count));
  if (frame->vertices && frame->vertex_count > 0) {
    digest_bytes(&digest, frame->vertices,
      (size_t) frame->vertex_count * sizeof(*frame->vertices));
  }
  digest_bytes(&digest, &frame->texture_count, sizeof(frame->texture_count));
  if (frame->textures && frame->texture_count > 0) {
    digest_bytes(&digest, frame->textures,
      (size_t) frame->texture_count * sizeof(*frame->textures));
  }
  /* Commands marked dynamic are allowed to depend on the frame clock. Static
  ** streams ignore it so an idle caret blink does not repaint the world. */
  if (frame_has_dynamic_command(frame)) {
    digest_bytes(&digest, &frame->time, sizeof(frame->time));
  }
  return digest;
}


static void hash_texture_revision(unsigned *hash_value, const ta_Frame *frame,
  ta_TextureId texture_id)
{
  uint32_t texture_index;
  for (texture_index = 0; texture_index < frame->texture_count;
      texture_index++) {
    if (frame->textures[texture_index].id == texture_id) {
      cache_hash(hash_value, &frame->textures[texture_index].revision,
        sizeof(frame->textures[texture_index].revision));
      return;
    }
  }
}


/* Hash the parts of a command which can affect the pixels it covers. The
** command's raw bounding rect is replaced by `visible_rect`, the part which
** survives clipping, so changes to fully clipped-away geometry do not
** invalidate the tile. Glyph/vertex payloads and texture revisions are
** dependencies too. */
static unsigned hash_command(const ta_GpuCommand *command, ta_Rect visible_rect,
  const ta_Frame *frame)
{
  unsigned hash_value = CACHE_HASH_INITIAL;
  ta_GpuCommand clipped_command = *command;
  /* Geometry matters even when clipping leaves the same visible rectangle:
  ** texture UVs, SDF radii/centers and rounded-corner extents derive from the
  ** original rect. Hash it in addition to the effective clipped rect. */
  cache_hash(&hash_value, &command->x, sizeof(float) * 4);
  clipped_command.x = (float) visible_rect.x;
  clipped_command.y = (float) visible_rect.y;
  clipped_command.w = (float) visible_rect.w;
  clipped_command.h = (float) visible_rect.h;
  cache_hash(&hash_value, &clipped_command, sizeof(clipped_command));

  if (command->type == TA_GPU_GLYPHS && frame->glyphs) {
    uint32_t first_glyph = command->data0;
    uint32_t glyph_count = command->data1;
    if (first_glyph <= frame->glyph_count &&
        glyph_count <= frame->glyph_count - first_glyph) {
      cache_hash(&hash_value, &frame->glyphs[first_glyph],
        glyph_count * sizeof(ta_Glyph));
    }
  }
  if ((command->type == TA_GPU_LINES ||
       command->type == TA_GPU_TRIANGLES) && frame->vertices)
  {
    uint32_t first_vertex = command->data0;
    uint32_t vertex_count = command->data1;
    if (first_vertex <= frame->vertex_count &&
        vertex_count <= frame->vertex_count - first_vertex) {
      cache_hash(&hash_value, &frame->vertices[first_vertex],
        vertex_count * sizeof(ta_Vertex));
    }
  }
  if (command->type == TA_GPU_TEXTURE || command->type == TA_GPU_GLYPHS) {
    hash_texture_revision(&hash_value, frame, command->texture);
  }
  return hash_value;
}


static void bin_command(ta_Cache *cache, ta_Rect visible_rect,
  unsigned hash_value, int dirty_reason)
{
  int min_x = ta_max(visible_rect.x, 0);
  int min_y = ta_max(visible_rect.y, 0);
  int max_x = ta_min(visible_rect.x + visible_rect.w - 1, cache->width - 1);
  int max_y = ta_min(visible_rect.y + visible_rect.h - 1, cache->height - 1);
  int first_tile_x, first_tile_y, last_tile_x, last_tile_y;
  int tile_x, tile_y;
  if (min_x > max_x || min_y > max_y) { return; }
  first_tile_x = min_x / cache->tile_size;
  first_tile_y = min_y / cache->tile_size;
  last_tile_x = max_x / cache->tile_size;
  last_tile_y = max_y / cache->tile_size;
  for (tile_y = first_tile_y; tile_y <= last_tile_y; tile_y++) {
    for (tile_x = first_tile_x; tile_x <= last_tile_x; tile_x++) {
      ta_CacheTile *tile = &cache->tiles[tile_y * cache->cols + tile_x];
      cache_hash(&tile->hash, &hash_value, sizeof(hash_value));
      if (dirty_reason) {
        tile->forced = 1;
        tile->reason |= (unsigned char) dirty_reason;
      }
    }
  }
}


int ta_cache_tile_count(int width, int height, int tile_size) {
  int column_count, row_count;
  if (!grid_size(width, height, tile_size, &column_count, &row_count)) {
    return 0;
  }
  return column_count * row_count;
}


int ta_cache_init(ta_Cache *cache, int width, int height, int tile_size,
  ta_CacheTile *tiles, int tile_capacity)
{
  int column_count, row_count;
  memset(cache, 0, sizeof(*cache));
  if (tile_size <= 0) { tile_size = TA_CACHE_TILE_SIZE; }
  if (!tiles ||
      !grid_size(width, height, tile_size, &column_count, &row_count)) {
    return 0;
  }
  if (column_count * row_count > tile_capacity) { return 0; }
  cache->width = width;
  cache->height = height;
  cache->tile_size = tile_size;
  cache->cols = column_count;
  cache->rows = row_count;
  cache->tiles = tiles;
  cache->tile_capacity = tile_capacity;
  cache->dirty_bounds = ta_rect(0, 0, 0, 0);
  cache->frame_digest = 0;
  cache->has_frame_digest = 0;
  cache->skipped = 0;
  cache->invalidate_generation = 0;
  reset_tiles(cache, 1);
  return 1;
}


int ta_cache_resize(ta_Cache *cache, int width, int height) {
  int column_count, row_count;
  if (!cache->tiles ||
      !grid_size(width, height, cache->tile_size,
        &column_count, &row_count)) {
    return 0;
  }
  if (column_count * row_count > cache->tile_capacity) { return 0; }
  cache->width = width;
  cache->height = height;
  cache->cols = column_count;
  cache->rows = row_count;
  cache->dirty_count = 0;
  cache->dirty_bounds = ta_rect(0, 0, 0, 0);
  cache->frame_digest = 0;
  cache->has_frame_digest = 0;
  cache->skipped = 0;
  cache->invalidate_generation++;
  reset_tiles(cache, 1);
  return 1;
}


int ta_cache_update(ta_Cache *cache, const ta_Frame *frame) {
  int index, tile_count, tile_x, tile_y;
  ta_Rect clip = cache_unclipped_rect;
  ta_Rect clip_stack[32];
  int clip_depth = 0;

  if (!cache->tiles || cache->cols <= 0 || cache->rows <= 0 ||
      !frame || !frame->commands) {
    return 0;
  }
  tile_count = cache->cols * cache->rows;

  cache->skipped = 0;
  if (frame->flags & TA_FRAME_FORCE_PAINT) {
    /* A forced repaint must not be short-circuited by the digest. */
    cache->has_frame_digest = 0;
  } else if (frame->flags & TA_FRAME_ALLOW_SKIP) {
    uint64_t digest = ta_frame_digest(frame);
    digest ^= (uint64_t) cache->invalidate_generation * 0x9e3779b97f4a7c15ull;
    if (cache->has_frame_digest && digest == cache->frame_digest) {
      cache->skipped = 1;
      return 0;
    }
    cache->frame_digest = digest;
    cache->has_frame_digest = 1;
  }

  /* start with an empty command list for every tile */
  for (index = 0; index < tile_count; index++) {
    cache->tiles[index].hash = CACHE_HASH_INITIAL;
    cache->tiles[index].reason = cache->tiles[index].forced
      ? TA_CACHE_DIRTY_FORCED : TA_CACHE_DIRTY_NONE;
  }

  /* iterate the display list in drawing order and mix each command into the
  ** tiles it can affect. clip commands update state but draw nothing. */
  for (index = 0; index < (int) frame->command_count; index++) {
    const ta_GpuCommand *command = &frame->commands[index];
    ta_Rect visible_rect;
    unsigned hash_value;
    int dirty_reason = TA_CACHE_DIRTY_NONE;

    if (command->type == TA_GPU_CLIP_SET) {
      clip = command_rect(command);
      clip_depth = 0;
      continue;
    }
    if (command->type == TA_GPU_CLIP_PUSH) {
      if (clip_depth < (int) (sizeof(clip_stack) / sizeof(clip_stack[0]))) {
        clip_stack[clip_depth++] = clip;
      }
      clip = intersect_rects(clip, command_rect(command));
      continue;
    }
    if (command->type == TA_GPU_CLIP_POP) {
      if (clip_depth > 0) { clip = clip_stack[--clip_depth]; }
      continue;
    }

    visible_rect = intersect_rects(command_rect(command), clip);
    if (visible_rect.w <= 0 || visible_rect.h <= 0) { continue; }
    hash_value = hash_command(command, visible_rect, frame);
    if (command->flags & TA_GPU_FLAG_DYNAMIC) {
      dirty_reason = TA_CACHE_DIRTY_DYNAMIC;
    } else if (command->flags & TA_GPU_FLAG_NOCACHE) {
      dirty_reason = TA_CACHE_DIRTY_NOCACHE;
    }
    bin_command(cache, visible_rect, hash_value, dirty_reason);
  }

  /* compare this frame's tile hashes with the previous frame's */
  cache->dirty_count = 0;
  cache->dirty_reasons = 0;
  cache->dirty_bounds = ta_rect(0, 0, 0, 0);
  for (index = 0; index < tile_count; index++) {
    ta_CacheTile *tile = &cache->tiles[index];
    unsigned char reason = 0;
    if (tile->hash != tile->prev) { reason |= TA_CACHE_DIRTY_HASH; }
    if (tile->forced) { reason |= tile->reason & TA_CACHE_DIRTY_FORCED; }
    reason |= tile->reason & (TA_CACHE_DIRTY_DYNAMIC |
      TA_CACHE_DIRTY_NOCACHE);
    tile->dirty = reason != 0;
    tile->reason = reason;
    tile->forced = 0;
    tile->prev = tile->hash;
    if (tile->dirty) {
      ta_Rect tile_rect;
      tile_x = index % cache->cols;
      tile_y = index / cache->cols;
      ta_cache_get_tile_rect(cache, tile_x, tile_y, &tile_rect);
      cache->dirty_bounds = union_rects(cache->dirty_bounds, tile_rect);
      cache->dirty_count++;
      cache->dirty_reasons |= reason;
    }
  }
  return cache->dirty_count;
}


void ta_cache_invalidate(ta_Cache *cache) {
  int index, tile_count;
  if (!cache->tiles) { return; }
  cache->invalidate_generation++;
  cache->has_frame_digest = 0;
  tile_count = cache->cols * cache->rows;
  for (index = 0; index < tile_count; index++) {
    cache->tiles[index].forced = 1;
    cache->tiles[index].reason |= TA_CACHE_DIRTY_FORCED;
  }
}


void ta_cache_invalidate_rect(ta_Cache *cache, ta_Rect rect) {
  int min_x, min_y, max_x, max_y;
  int first_tile_x, first_tile_y, last_tile_x, last_tile_y;
  int tile_x, tile_y;
  if (!cache->tiles) { return; }
  cache->invalidate_generation++;
  cache->has_frame_digest = 0;
  min_x = ta_max(rect.x, 0);
  min_y = ta_max(rect.y, 0);
  max_x = ta_min(rect.x + rect.w - 1, cache->width - 1);
  max_y = ta_min(rect.y + rect.h - 1, cache->height - 1);
  if (min_x > max_x || min_y > max_y) { return; }
  first_tile_x = min_x / cache->tile_size;
  first_tile_y = min_y / cache->tile_size;
  last_tile_x = max_x / cache->tile_size;
  last_tile_y = max_y / cache->tile_size;
  for (tile_y = first_tile_y; tile_y <= last_tile_y; tile_y++) {
    for (tile_x = first_tile_x; tile_x <= last_tile_x; tile_x++) {
      ta_CacheTile *tile = &cache->tiles[tile_y * cache->cols + tile_x];
      tile->forced = 1;
      tile->reason |= TA_CACHE_DIRTY_FORCED;
    }
  }
}


void ta_cache_get_tile_rect(ta_Cache *cache, int tile_x, int tile_y,
  ta_Rect *rect)
{
  int width = ta_min(cache->tile_size,
    cache->width - tile_x * cache->tile_size);
  int height = ta_min(cache->tile_size,
    cache->height - tile_y * cache->tile_size);
  rect->x = tile_x * cache->tile_size;
  rect->y = tile_y * cache->tile_size;
  rect->w = width > 0 ? width : 0;
  rect->h = height > 0 ? height : 0;
}


int ta_cache_next_dirty(ta_Cache *cache, int *cursor, ta_Rect *rect) {
  int tile_index = *cursor;
  int tile_count = cache->cols * cache->rows;
  int tile_x, tile_y, run_width, run_height, column, row;
  ta_Rect first_rect, last_rect;

  if (*cursor == 0) {
    cache->iter_serial++;
    if (cache->iter_serial == 0) {
      /* wrapped: clear all stamps and start again at 1 */
      for (tile_index = 0; tile_index < tile_count; tile_index++) {
        cache->tiles[tile_index].seen = 0;
      }
      cache->iter_serial = 1;
    }
    tile_index = 0;
  }

  while (tile_index < tile_count &&
         (!cache->tiles[tile_index].dirty ||
          cache->tiles[tile_index].seen == cache->iter_serial)) {
    tile_index++;
  }
  if (tile_index >= tile_count) {
    *cursor = tile_count;
    return 0;
  }

  tile_x = tile_index % cache->cols;
  tile_y = tile_index / cache->cols;

  /* extend to the right while the run is dirty and untouched */
  run_width = 1;
  while (tile_x + run_width < cache->cols) {
    ta_CacheTile *tile =
      &cache->tiles[tile_y * cache->cols + tile_x + run_width];
    if (!tile->dirty || tile->seen == cache->iter_serial) { break; }
    run_width++;
  }

  /* extend downwards while the entire run is dirty and untouched */
  run_height = 1;
  while (tile_y + run_height < cache->rows) {
    int is_fully_dirty = 1;
    for (column = tile_x; column < tile_x + run_width; column++) {
      ta_CacheTile *tile =
        &cache->tiles[(tile_y + run_height) * cache->cols + column];
      if (!tile->dirty || tile->seen == cache->iter_serial) {
        is_fully_dirty = 0;
        break;
      }
    }
    if (!is_fully_dirty) { break; }
    run_height++;
  }

  for (row = tile_y; row < tile_y + run_height; row++) {
    for (column = tile_x; column < tile_x + run_width; column++) {
      cache->tiles[row * cache->cols + column].seen = cache->iter_serial;
    }
  }

  ta_cache_get_tile_rect(cache, tile_x, tile_y, &first_rect);
  ta_cache_get_tile_rect(cache, tile_x + run_width - 1,
    tile_y + run_height - 1, &last_rect);
  rect->x = first_rect.x;
  rect->y = first_rect.y;
  rect->w = last_rect.x + last_rect.w - first_rect.x;
  rect->h = last_rect.y + last_rect.h - first_rect.y;
  *cursor = tile_index + 1;
  return 1;
}
