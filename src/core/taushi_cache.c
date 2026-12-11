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

/* keep in sync with the unclipped rect used by taushi's clip stack */
static ta_Rect cache_unclipped_rect = { 0, 0, 0x1000000, 0x1000000 };


static void cache_hash(unsigned *hash, const void *data, int size) {
  const unsigned char *p = data;
  while (size--) {
    *hash = (*hash ^ *p++) * 16777619u;
  }
}


static ta_Rect intersect_rects(ta_Rect r1, ta_Rect r2) {
  int x1 = ta_max(r1.x, r2.x);
  int y1 = ta_max(r1.y, r2.y);
  int x2 = ta_min(r1.x + r1.w, r2.x + r2.w);
  int y2 = ta_min(r1.y + r1.h, r2.y + r2.h);
  if (x2 < x1) { x2 = x1; }
  if (y2 < y1) { y2 = y1; }
  return ta_rect(x1, y1, x2 - x1, y2 - y1);
}


static ta_Rect union_rects(ta_Rect a, ta_Rect b) {
  int x1, y1, x2, y2;
  if (a.w <= 0 || a.h <= 0) { return b; }
  if (b.w <= 0 || b.h <= 0) { return a; }
  x1 = ta_min(a.x, b.x);
  y1 = ta_min(a.y, b.y);
  x2 = ta_max(a.x + a.w, b.x + b.w);
  y2 = ta_max(a.y + a.h, b.y + b.h);
  return ta_rect(x1, y1, x2 - x1, y2 - y1);
}


static void reset_tiles(ta_Cache *cache, int force) {
  int i, n = cache->cols * cache->rows;
  for (i = 0; i < n; i++) {
    cache->tiles[i].hash = 0;
    cache->tiles[i].prev = 0;
    cache->tiles[i].seen = 0;
    cache->tiles[i].dirty = 0;
    cache->tiles[i].forced = force ? 1 : 0;
  }
  cache->iter_serial = 0;
}


static int grid_size(int width, int height, int tile_size,
  int *cols, int *rows)
{
  int c, r;
  if (width <= 0 || height <= 0) { return 0; }
  if (tile_size <= 0) { tile_size = TA_CACHE_TILE_SIZE; }
  c = (width + tile_size - 1) / tile_size;
  r = (height + tile_size - 1) / tile_size;
  if (c <= 0 || r <= 0 || c > 0x10000 || r > 0x10000) { return 0; }
  if (c > 0x7fffffff / r) { return 0; }
  *cols = c;
  *rows = r;
  return 1;
}


static ta_Rect command_rect(const ta_GpuCommand *cmd) {
  return ta_rect((int) cmd->x, (int) cmd->y, (int) cmd->w, (int) cmd->h);
}


static void hash_texture_revision(unsigned *hash, const ta_Frame *frame,
  ta_TextureId texture)
{
  uint32_t i;
  for (i = 0; i < frame->texture_count; i++) {
    if (frame->textures[i].id == texture) {
      cache_hash(hash, &frame->textures[i].revision,
        sizeof(frame->textures[i].revision));
      return;
    }
  }
}


/* Hash the parts of a command which can affect the pixels it covers. The
** command's raw bounding rect is replaced by `rect`, the part which survives
** clipping, so changes to fully clipped-away geometry do not invalidate the
** tile. Glyph/vertex payloads and texture revisions are dependencies too. */
static unsigned hash_command(const ta_GpuCommand *cmd, ta_Rect rect,
  const ta_Frame *frame)
{
  unsigned hash = CACHE_HASH_INITIAL;
  ta_GpuCommand tmp = *cmd;
  /* Geometry matters even when clipping leaves the same visible rectangle:
  ** texture UVs, SDF radii/centers and rounded-corner extents derive from the
  ** original rect. Hash it in addition to the effective clipped rect. */
  cache_hash(&hash, &cmd->x, sizeof(float) * 4);
  tmp.x = (float) rect.x;
  tmp.y = (float) rect.y;
  tmp.w = (float) rect.w;
  tmp.h = (float) rect.h;
  cache_hash(&hash, &tmp, sizeof(tmp));

  if (cmd->type == TA_GPU_GLYPHS && frame->glyphs) {
    uint32_t first = cmd->data0;
    uint32_t count = cmd->data1;
    if (first <= frame->glyph_count && count <= frame->glyph_count - first) {
      cache_hash(&hash, &frame->glyphs[first], count * sizeof(ta_Glyph));
    }
  }
  if ((cmd->type == TA_GPU_LINES || cmd->type == TA_GPU_TRIANGLES) &&
      frame->vertices)
  {
    uint32_t first = cmd->data0;
    uint32_t count = cmd->data1;
    if (first <= frame->vertex_count &&
        count <= frame->vertex_count - first) {
      cache_hash(&hash, &frame->vertices[first], count * sizeof(ta_Vertex));
    }
  }
  if (cmd->type == TA_GPU_TEXTURE || cmd->type == TA_GPU_GLYPHS) {
    hash_texture_revision(&hash, frame, cmd->texture);
  }
  return hash;
}


static void bin_command(ta_Cache *cache, ta_Rect rect, unsigned hash,
  int force)
{
  int x1 = ta_max(rect.x, 0);
  int y1 = ta_max(rect.y, 0);
  int x2 = ta_min(rect.x + rect.w - 1, cache->width - 1);
  int y2 = ta_min(rect.y + rect.h - 1, cache->height - 1);
  int tx1, ty1, tx2, ty2, x, y;
  if (x1 > x2 || y1 > y2) { return; }
  tx1 = x1 / cache->tile_size;
  ty1 = y1 / cache->tile_size;
  tx2 = x2 / cache->tile_size;
  ty2 = y2 / cache->tile_size;
  for (y = ty1; y <= ty2; y++) {
    for (x = tx1; x <= tx2; x++) {
      ta_CacheTile *tile = &cache->tiles[y * cache->cols + x];
      cache_hash(&tile->hash, &hash, sizeof(hash));
      if (force) { tile->forced = 1; }
    }
  }
}


int ta_cache_tile_count(int width, int height, int tile_size) {
  int cols, rows;
  if (!grid_size(width, height, tile_size, &cols, &rows)) { return 0; }
  return cols * rows;
}


int ta_cache_init(ta_Cache *cache, int width, int height, int tile_size,
  ta_CacheTile *tiles, int tile_capacity)
{
  int cols, rows;
  memset(cache, 0, sizeof(*cache));
  if (tile_size <= 0) { tile_size = TA_CACHE_TILE_SIZE; }
  if (!tiles || !grid_size(width, height, tile_size, &cols, &rows)) {
    return 0;
  }
  if (cols * rows > tile_capacity) { return 0; }
  cache->width = width;
  cache->height = height;
  cache->tile_size = tile_size;
  cache->cols = cols;
  cache->rows = rows;
  cache->tiles = tiles;
  cache->tile_capacity = tile_capacity;
  cache->dirty_bounds = ta_rect(0, 0, 0, 0);
  reset_tiles(cache, 1);
  return 1;
}


int ta_cache_resize(ta_Cache *cache, int width, int height) {
  int cols, rows;
  if (!cache->tiles ||
      !grid_size(width, height, cache->tile_size, &cols, &rows)) {
    return 0;
  }
  if (cols * rows > cache->tile_capacity) { return 0; }
  cache->width = width;
  cache->height = height;
  cache->cols = cols;
  cache->rows = rows;
  cache->dirty_count = 0;
  cache->dirty_bounds = ta_rect(0, 0, 0, 0);
  reset_tiles(cache, 1);
  return 1;
}


int ta_cache_update(ta_Cache *cache, const ta_Frame *frame) {
  int i, n, tile_x, tile_y;
  ta_Rect clip = cache_unclipped_rect;
  ta_Rect clip_stack[32];
  int clip_depth = 0;

  if (!cache->tiles || cache->cols <= 0 || cache->rows <= 0 ||
      !frame || !frame->commands) {
    return 0;
  }
  n = cache->cols * cache->rows;

  /* start with an empty command list for every tile */
  for (i = 0; i < n; i++) {
    cache->tiles[i].hash = CACHE_HASH_INITIAL;
  }

  /* iterate the display list in drawing order and mix each command into the
  ** tiles it can affect. clip commands update state but draw nothing. */
  for (i = 0; i < (int) frame->command_count; i++) {
    const ta_GpuCommand *cmd = &frame->commands[i];
    ta_Rect rect;
    unsigned hash;
    int force;

    if (cmd->type == TA_GPU_CLIP_SET) {
      clip = command_rect(cmd);
      clip_depth = 0;
      continue;
    }
    if (cmd->type == TA_GPU_CLIP_PUSH) {
      if (clip_depth < (int) (sizeof(clip_stack) / sizeof(clip_stack[0]))) {
        clip_stack[clip_depth++] = clip;
      }
      clip = intersect_rects(clip, command_rect(cmd));
      continue;
    }
    if (cmd->type == TA_GPU_CLIP_POP) {
      if (clip_depth > 0) { clip = clip_stack[--clip_depth]; }
      continue;
    }

    rect = intersect_rects(command_rect(cmd), clip);
    if (rect.w <= 0 || rect.h <= 0) { continue; }
    hash = hash_command(cmd, rect, frame);
    force = (cmd->flags & (TA_GPU_FLAG_DYNAMIC | TA_GPU_FLAG_NOCACHE)) != 0;
    bin_command(cache, rect, hash, force);
  }

  /* compare this frame's tile hashes with the previous frame's */
  cache->dirty_count = 0;
  cache->dirty_bounds = ta_rect(0, 0, 0, 0);
  for (i = 0; i < n; i++) {
    ta_CacheTile *tile = &cache->tiles[i];
    tile->dirty = (tile->hash != tile->prev) || tile->forced;
    tile->forced = 0;
    tile->prev = tile->hash;
    if (tile->dirty) {
      ta_Rect rect;
      tile_x = i % cache->cols;
      tile_y = i / cache->cols;
      ta_cache_get_tile_rect(cache, tile_x, tile_y, &rect);
      cache->dirty_bounds = union_rects(cache->dirty_bounds, rect);
      cache->dirty_count++;
    }
  }
  return cache->dirty_count;
}


void ta_cache_invalidate(ta_Cache *cache) {
  int i, n;
  if (!cache->tiles) { return; }
  n = cache->cols * cache->rows;
  for (i = 0; i < n; i++) {
    cache->tiles[i].forced = 1;
  }
}


void ta_cache_invalidate_rect(ta_Cache *cache, ta_Rect rect) {
  int x1, y1, x2, y2, tx1, ty1, tx2, ty2, x, y;
  if (!cache->tiles) { return; }
  x1 = ta_max(rect.x, 0);
  y1 = ta_max(rect.y, 0);
  x2 = ta_min(rect.x + rect.w - 1, cache->width - 1);
  y2 = ta_min(rect.y + rect.h - 1, cache->height - 1);
  if (x1 > x2 || y1 > y2) { return; }
  tx1 = x1 / cache->tile_size;
  ty1 = y1 / cache->tile_size;
  tx2 = x2 / cache->tile_size;
  ty2 = y2 / cache->tile_size;
  for (y = ty1; y <= ty2; y++) {
    for (x = tx1; x <= tx2; x++) {
      cache->tiles[y * cache->cols + x].forced = 1;
    }
  }
}


void ta_cache_get_tile_rect(ta_Cache *cache, int x, int y, ta_Rect *rect) {
  int w = ta_min(cache->tile_size, cache->width - x * cache->tile_size);
  int h = ta_min(cache->tile_size, cache->height - y * cache->tile_size);
  rect->x = x * cache->tile_size;
  rect->y = y * cache->tile_size;
  rect->w = w > 0 ? w : 0;
  rect->h = h > 0 ? h : 0;
}


int ta_cache_next_dirty(ta_Cache *cache, int *cursor, ta_Rect *rect) {
  int i = *cursor;
  int n = cache->cols * cache->rows;
  int x, y, w, h, xx, yy;
  ta_Rect a, b;

  if (*cursor == 0) {
    cache->iter_serial++;
    if (cache->iter_serial == 0) {
      /* wrapped: clear all stamps and start again at 1 */
      for (i = 0; i < n; i++) { cache->tiles[i].seen = 0; }
      cache->iter_serial = 1;
    }
    i = 0;
  }

  while (i < n && (!cache->tiles[i].dirty ||
                   cache->tiles[i].seen == cache->iter_serial)) {
    i++;
  }
  if (i >= n) {
    *cursor = n;
    return 0;
  }

  x = i % cache->cols;
  y = i / cache->cols;

  /* extend to the right while the run is dirty and untouched */
  w = 1;
  while (x + w < cache->cols) {
    ta_CacheTile *tile = &cache->tiles[y * cache->cols + x + w];
    if (!tile->dirty || tile->seen == cache->iter_serial) { break; }
    w++;
  }

  /* extend downwards while the entire run is dirty and untouched */
  h = 1;
  while (y + h < cache->rows) {
    int ok = 1;
    for (xx = x; xx < x + w; xx++) {
      ta_CacheTile *tile = &cache->tiles[(y + h) * cache->cols + xx];
      if (!tile->dirty || tile->seen == cache->iter_serial) {
        ok = 0;
        break;
      }
    }
    if (!ok) { break; }
    h++;
  }

  for (yy = y; yy < y + h; yy++) {
    for (xx = x; xx < x + w; xx++) {
      cache->tiles[yy * cache->cols + xx].seen = cache->iter_serial;
    }
  }

  ta_cache_get_tile_rect(cache, x, y, &a);
  ta_cache_get_tile_rect(cache, x + w - 1, y + h - 1, &b);
  rect->x = a.x;
  rect->y = a.y;
  rect->w = b.x + b.w - a.x;
  rect->h = b.y + b.h - a.y;
  *cursor = i + 1;
  return 1;
}
