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

#include <limits.h>
#include <math.h>
#include <string.h>
#include "taushi_cache.h"

#if defined(_MSC_VER)
#include <intrin.h>
#elif defined(__GNUC__) || defined(__clang__)
__extension__ typedef int ta_Int4 __attribute__((vector_size(16)));
#define TA_CACHE_HAVE_SIMD 1
#endif

#define CACHE_HASH_INITIAL 2166136261u
#define FRAME_HASH_INITIAL 1469598103934665603ull
#define FRAME_HASH_PRIME   1099511628211ull

struct ta_CacheBins {
  int max_commands;
  int commands_per_tile;
  int coarse_shift;
  int coarse_cols;
  int coarse_rows;
  int coarse_words;
  uint32_t *command_hashes;
  ta_Rect *command_visible;
  ta_Rect *command_clip;
  ta_Affine *command_transforms;
  unsigned char *command_reason;
  uint64_t *coarse_bits;
  uint32_t *tile_commands;
  ta_Rect *tile_clips;
  uint32_t *tile_counts;
  unsigned char *tile_overflow;
  uint32_t *dirty_tiles;
  int dirty_capacity;
  int full_scan;
};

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


static int cache_coordinate(float value, int *out) {
  if (!(value > (float) INT_MIN && value < (float) INT_MAX)) { return 0; }
  *out = (int) value;
  return 1;
}

static int shape_style_padding(const ta_GpuCommand *command) {
  float radius = command->p0 > command->p1 ? command->p0 : command->p1;
  if (radius <= 0.0f) { return 0; }
  if (radius > 100000.0f) { radius = 100000.0f; }
  return (int) (radius + 0.999f) + 1;
}

static ta_Rect expand_visible_rect(const ta_Cache *cache, ta_Rect rect,
  int padding)
{
  int64_t min_x, min_y, max_x, max_y;
  if (rect.w <= 0 || rect.h <= 0 || padding <= 0) { return rect; }
  min_x = (int64_t) rect.x - padding;
  min_y = (int64_t) rect.y - padding;
  max_x = (int64_t) rect.x + rect.w + padding;
  max_y = (int64_t) rect.y + rect.h + padding;
  if (min_x < 0) { min_x = 0; }
  if (min_y < 0) { min_y = 0; }
  if (max_x > cache->width) { max_x = cache->width; }
  if (max_y > cache->height) { max_y = cache->height; }
  if (max_x <= min_x || max_y <= min_y) { return ta_rect(0, 0, 0, 0); }
  return ta_rect((int) min_x, (int) min_y, (int) (max_x - min_x),
    (int) (max_y - min_y));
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

static ta_Rect transform_rect_bounds(ta_Affine transform, ta_Rect rect) {
  float points_x[4], points_y[4];
  if (transform.a == 1.0f && transform.b == 0.0f &&
      transform.c == 0.0f && transform.d == 1.0f &&
      transform.e == 0.0f && transform.f == 0.0f) {
    return rect;
  }
  float min_x, min_y, max_x, max_y;
  int index;
  points_x[0] = (float) rect.x;
  points_y[0] = (float) rect.y;
  points_x[1] = (float) (rect.x + rect.w);
  points_y[1] = (float) rect.y;
  points_x[2] = (float) rect.x;
  points_y[2] = (float) (rect.y + rect.h);
  points_x[3] = (float) (rect.x + rect.w);
  points_y[3] = (float) (rect.y + rect.h);
  min_x = max_x = transform.a * points_x[0] + transform.c * points_y[0] +
    transform.e;
  min_y = max_y = transform.b * points_x[0] + transform.d * points_y[0] +
    transform.f;
  for (index = 1; index < 4; index++) {
    float x = transform.a * points_x[index] + transform.c * points_y[index] +
      transform.e;
    float y = transform.b * points_x[index] + transform.d * points_y[index] +
      transform.f;
    if (x < min_x) { min_x = x; }
    if (x > max_x) { max_x = x; }
    if (y < min_y) { min_y = y; }
    if (y > max_y) { max_y = y; }
  }
  if (!(min_x > -2147483000.0f && max_x < 2147483000.0f &&
        min_y > -2147483000.0f && max_y < 2147483000.0f)) {
    return ta_rect(0, 0, 0, 0);
  }
  return ta_rect((int) floorf(min_x), (int) floorf(min_y),
    (int) ceilf(max_x) - (int) floorf(min_x),
    (int) ceilf(max_y) - (int) floorf(min_y));
}

static int is_composition_boundary(ta_GpuCommandType type) {
  return type == TA_GPU_SHAPES_BEGIN || type == TA_GPU_SHAPES_END ||
    type == TA_GPU_ALPHA_BEGIN || type == TA_GPU_ALPHA_END;
}

static ta_Rect screen_rect(const ta_Cache *cache) {
  return ta_rect(0, 0, cache->width, cache->height);
}

static ta_Rect command_rect(const ta_GpuCommand *command) {
  int x, y, width, height;
  int64_t right, bottom;
  if (!cache_coordinate(command->x, &x) ||
      !cache_coordinate(command->y, &y) ||
      !cache_coordinate(command->w, &width) ||
      !cache_coordinate(command->h, &height)) {
    return ta_rect(0, 0, 0, 0);
  }
  right = (int64_t) x + width;
  bottom = (int64_t) y + height;
  if (right < INT_MIN || right > INT_MAX ||
      bottom < INT_MIN || bottom > INT_MAX) {
    return ta_rect(0, 0, 0, 0);
  }
  return ta_rect(x, y, width, height);
}


static void digest_bytes(uint64_t *digest, const void *data, size_t size) {
  const unsigned char *bytes = data;
  while (size--) {
    *digest = (*digest ^ *bytes++) * FRAME_HASH_PRIME;
  }
}


int ta_frame_has_nocache(const ta_Frame *frame) {
  uint32_t command_index;
  if (!frame || !frame->commands) { return 0; }
  for (command_index = 0; command_index < frame->command_count;
      command_index++) {
    if (frame->commands[command_index].flags & TA_GPU_FLAG_NOCACHE) {
      return 1;
    }
  }
  return 0;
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
  if (frame->textures) {
    uint32_t texture_index;
    for (texture_index = 0; texture_index < frame->texture_count;
        texture_index++) {
      digest_bytes(&digest, &frame->textures[texture_index].id,
        sizeof(frame->textures[texture_index].id));
      digest_bytes(&digest, &frame->textures[texture_index].revision,
        sizeof(frame->textures[texture_index].revision));
    }
  }
  /* Commands marked dynamic are allowed to depend on the frame clock. Static
  ** streams ignore it so an idle caret blink does not repaint the world. */
  if (frame_has_dynamic_command(frame)) {
    digest_bytes(&digest, &frame->time, sizeof(frame->time));
  }
  return digest;
}


#define CACHE_TEXTURE_LOOKUP_CAPACITY 128

typedef struct {
  ta_TextureId ids[CACHE_TEXTURE_LOOKUP_CAPACITY];
  uint64_t revisions[CACHE_TEXTURE_LOOKUP_CAPACITY];
  unsigned char used[CACHE_TEXTURE_LOOKUP_CAPACITY];
} CacheTextureLookup;

static unsigned texture_lookup_slot(ta_TextureId texture_id) {
  return (unsigned) ((texture_id * 2654435761u) >>
    (32 - 7));
}

static void texture_lookup_build(CacheTextureLookup *lookup,
  const ta_Frame *frame)
{
  uint32_t texture_index;
  memset(lookup, 0, sizeof(*lookup));
  if (!frame->textures) { return; }
  for (texture_index = 0; texture_index < frame->texture_count &&
      texture_index < CACHE_TEXTURE_LOOKUP_CAPACITY; texture_index++) {
    ta_TextureId texture_id = frame->textures[texture_index].id;
    unsigned slot = texture_lookup_slot(texture_id);
    unsigned probe;
    for (probe = 0; probe < CACHE_TEXTURE_LOOKUP_CAPACITY; probe++) {
      unsigned candidate = (slot + probe) % CACHE_TEXTURE_LOOKUP_CAPACITY;
      if (!lookup->used[candidate] ||
          lookup->ids[candidate] == texture_id) {
        lookup->ids[candidate] = texture_id;
        lookup->revisions[candidate] =
          frame->textures[texture_index].revision;
        lookup->used[candidate] = 1;
        break;
      }
    }
  }
}

static int texture_lookup_revision(const CacheTextureLookup *lookup,
  const ta_Frame *frame, ta_TextureId texture_id, uint64_t *revision)
{
  unsigned slot = texture_lookup_slot(texture_id);
  unsigned probe;
  for (probe = 0; probe < CACHE_TEXTURE_LOOKUP_CAPACITY; probe++) {
    unsigned candidate = (slot + probe) % CACHE_TEXTURE_LOOKUP_CAPACITY;
    if (!lookup->used[candidate]) { break; }
    if (lookup->ids[candidate] == texture_id) {
      *revision = lookup->revisions[candidate];
      return 1;
    }
  }
  /* More textures than the fixed lookup holds: keep the linear fallback so
  ** the hash can never silently omit a dependency. */
  if (frame->textures) {
    uint32_t texture_index;
    for (texture_index = 0; texture_index < frame->texture_count;
        texture_index++) {
      if (frame->textures[texture_index].id == texture_id) {
        *revision = frame->textures[texture_index].revision;
        return 1;
      }
    }
  }
  return 0;
}

static void hash_texture_revision(unsigned *hash_value,
  const CacheTextureLookup *lookup, const ta_Frame *frame,
  ta_TextureId texture_id)
{
  uint64_t revision;
  if (texture_lookup_revision(lookup, frame, texture_id, &revision)) {
    cache_hash(hash_value, &revision, sizeof(revision));
  }
}


/* Hash the parts of a command which can affect the pixels it covers. The
** command's raw bounding rect is replaced by `visible_rect`, the part which
** survives clipping, so changes to fully clipped-away geometry do not
** invalidate the tile. Glyph/vertex payloads and texture revisions are
** dependencies too. */
static unsigned hash_command(const ta_GpuCommand *command, ta_Rect visible_rect,
  ta_Affine transform, const ta_Frame *frame,
  const CacheTextureLookup *texture_lookup)
{
  unsigned hash_value = CACHE_HASH_INITIAL;
  ta_GpuCommand clipped_command = *command;
  /* Geometry matters even when clipping leaves the same visible rectangle:
  ** texture UVs, SDF radii/centers and rounded-corner extents derive from the
  ** original rect. Hash it in addition to the effective clipped rect. */
  cache_hash(&hash_value, &command->x, sizeof(float) * 4);
  cache_hash(&hash_value, &transform, sizeof(transform));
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
    hash_texture_revision(&hash_value, texture_lookup, frame,
      command->texture);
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
  if (!cache || !cache->tiles ||
      !grid_size(width, height, cache->tile_size,
        &column_count, &row_count)) {
    return 0;
  }
  if (column_count * row_count > cache->tile_capacity) { return 0; }
  /* Tile-list geometry depends on cols/rows; the caller must rebuild it. */
  cache->bins = NULL;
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


static void mark_all_clean(ta_Cache *cache) {
  int index;
  int tile_count = cache->cols * cache->rows;
  for (index = 0; index < tile_count; index++) {
    cache->tiles[index].dirty = 0;
    cache->tiles[index].forced = 0;
    cache->tiles[index].reason = TA_CACHE_DIRTY_NONE;
  }
  cache->dirty_count = 0;
  cache->dirty_reasons = 0;
  cache->dirty_bounds = ta_rect(0, 0, 0, 0);
}

static int cache_update_full(ta_Cache *cache, const ta_Frame *frame) {
  int index, tile_count, tile_x, tile_y;
  ta_Rect clip = cache_unclipped_rect;
  ta_Rect clip_stack[32];
  ta_Affine transform = ta_affine_identity();
  ta_Affine transform_stack[16];
  int shape_padding_stack[32];
  int shape_padding_depth = 0;
  int transform_depth = 0;
  int clip_depth = 0;

  if (!cache->tiles || cache->cols <= 0 || cache->rows <= 0 ||
      !frame || !frame->commands) {
    return 0;
  }
  if (frame->failed || (frame->flags & TA_FRAME_INVALID)) {
    cache->skipped = 0;
    return 0;
  }
  tile_count = cache->cols * cache->rows;

  cache->skipped = 0;
  if ((frame->flags & TA_FRAME_FORCE_PAINT) ||
      !(frame->flags & TA_FRAME_ALLOW_SKIP) ||
      ta_frame_has_nocache(frame)) {
    /* A forced repaint, an unsolicited frame or external NOCACHE content
    ** must not be short-circuited by the digest. */
    cache->has_frame_digest = 0;
  } else {
    uint64_t digest = ta_frame_digest(frame);
    digest ^= (uint64_t) cache->invalidate_generation * 0x9e3779b97f4a7c15ull;
    if (cache->has_frame_digest && digest == cache->frame_digest) {
      cache->skipped = 1;
      mark_all_clean(cache);
      return 0;
    }
    cache->frame_digest = digest;
    cache->has_frame_digest = 1;
  }

  /* start with an empty command list for every tile */
  for (index = 0; index < tile_count; index++) {
    if (frame->flags & TA_FRAME_FORCE_PAINT) {
      cache->tiles[index].forced = 1;
    }
    cache->tiles[index].hash = CACHE_HASH_INITIAL;
    cache->tiles[index].reason = cache->tiles[index].forced
      ? TA_CACHE_DIRTY_FORCED : TA_CACHE_DIRTY_NONE;
  }

  {
    CacheTextureLookup texture_lookup;
    texture_lookup_build(&texture_lookup, frame);
    /* iterate the display list in drawing order and mix each command into the
    ** tiles it can affect. clip commands update state but draw nothing. */
    for (index = 0; index < (int) frame->command_count; index++) {
    const ta_GpuCommand *command = &frame->commands[index];
    ta_Rect visible_rect;
    unsigned hash_value;
    int dirty_reason = TA_CACHE_DIRTY_NONE;

    if (command->type == TA_GPU_SHAPES_END && shape_padding_depth > 0) {
      shape_padding_depth--;
    }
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
    if (command->type == TA_GPU_TRANSFORM_PUSH) {
      if (transform_depth < 16) {
        transform_stack[transform_depth++] = transform;
      }
      transform = ta_affine_multiply(transform, command_affine(command));
      continue;
    }
    if (command->type == TA_GPU_TRANSFORM_POP) {
      if (transform_depth > 0) {
        transform = transform_stack[--transform_depth];
      }
      continue;
    }

    {
      ta_Rect command_bounds = transform_rect_bounds(transform,
        command_rect(command));
      if (is_composition_boundary(command->type)) {
        /* A CLIP_SET inside the group can expand the clip, so the boundary
        ** itself must be binned wherever the group can affect pixels. */
        visible_rect = intersect_rects(command_bounds, screen_rect(cache));
      } else {
        visible_rect = intersect_rects(command_bounds, clip);
      }
    }
    if (shape_padding_depth > 0 &&
        command->type >= TA_GPU_RECT && command->type <= TA_GPU_DIAMOND) {
      visible_rect = expand_visible_rect(cache, visible_rect,
        shape_padding_stack[shape_padding_depth - 1]);
    }
    if (visible_rect.w <= 0 || visible_rect.h <= 0) { continue; }
    hash_value = hash_command(command, visible_rect, transform, frame,
      &texture_lookup);
    if (command->flags & TA_GPU_FLAG_DYNAMIC) {
      dirty_reason = TA_CACHE_DIRTY_DYNAMIC;
    } else if (command->flags & TA_GPU_FLAG_NOCACHE) {
      dirty_reason = TA_CACHE_DIRTY_NOCACHE;
    }
    bin_command(cache, visible_rect, hash_value, dirty_reason);
    if (command->type == TA_GPU_SHAPES_BEGIN &&
        shape_padding_depth < 32) {
      shape_padding_stack[shape_padding_depth++] =
        shape_style_padding(command);
    }
    }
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
  int64_t min_x64, min_y64, max_x64, max_y64;
  int first_tile_x, first_tile_y, last_tile_x, last_tile_y;
  int tile_x, tile_y;
  if (!cache->tiles || rect.w <= 0 || rect.h <= 0) { return; }
  min_x64 = ta_max((int64_t) rect.x, 0);
  min_y64 = ta_max((int64_t) rect.y, 0);
  max_x64 = ta_min((int64_t) rect.x + rect.w - 1, cache->width - 1);
  max_y64 = ta_min((int64_t) rect.y + rect.h - 1, cache->height - 1);
  if (min_x64 > max_x64 || min_y64 > max_y64) { return; }
  min_x = (int) min_x64;
  min_y = (int) min_y64;
  max_x = (int) max_x64;
  max_y = (int) max_y64;
  cache->invalidate_generation++;
  cache->has_frame_digest = 0;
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


static size_t align_up_size(size_t value, size_t alignment) {
  return (value + alignment - 1) & ~(alignment - 1);
}

static int add_size(size_t *total, size_t count, size_t element_size) {
  if (count != 0 && element_size > ((size_t) -1) / count) { return 0; }
  element_size *= count;
  if (*total > (size_t) -1 - element_size) { return 0; }
  *total += element_size;
  return 1;
}

static int cache_bins_layout(int width, int height, int tile_size,
  int max_commands, int commands_per_tile, int coarse_shift,
  int *column_count, int *row_count, int *coarse_columns, int *coarse_rows,
  int *coarse_words)
{
  int columns, rows, shift;
  if (max_commands <= 0 || commands_per_tile <= 0) { return 0; }
  if (!grid_size(width, height, tile_size, &columns, &rows)) { return 0; }
  if (coarse_shift < 0) { return 0; }
  shift = coarse_shift;
  if (shift > 8) { shift = 8; }
  *column_count = columns;
  *row_count = rows;
  *coarse_columns = (columns + (1 << shift) - 1) >> shift;
  *coarse_rows = (rows + (1 << shift) - 1) >> shift;
  *coarse_words = (max_commands - 1) / 64 + 1;
  if (*coarse_columns <= 0 || *coarse_rows <= 0 || *coarse_words <= 0) {
    return 0;
  }
  return 1;
}

size_t ta_cache_bins_memory_required(int width, int height, int tile_size,
  int max_commands, int commands_per_tile, int coarse_shift)
{
  int columns, rows, coarse_columns, coarse_rows, coarse_words;
  size_t tiles, coarse_cells;
  size_t total;
  if (!cache_bins_layout(width, height, tile_size, max_commands,
      commands_per_tile, coarse_shift, &columns, &rows, &coarse_columns,
      &coarse_rows, &coarse_words)) {
    return 0;
  }
  tiles = (size_t) columns * (size_t) rows;
  coarse_cells = (size_t) coarse_columns * (size_t) coarse_rows;
  total = align_up_size(sizeof(struct ta_CacheBins), 16);
  if (!add_size(&total, (size_t) max_commands, sizeof(uint32_t))) { return 0; }
  if (!add_size(&total, (size_t) max_commands, sizeof(ta_Rect))) { return 0; }
  if (!add_size(&total, (size_t) max_commands, sizeof(ta_Rect))) { return 0; }
  if (!add_size(&total, (size_t) max_commands, sizeof(ta_Affine))) { return 0; }
  if (!add_size(&total, (size_t) max_commands, 1)) { return 0; }
  total = align_up_size(total, 16);
  if (!add_size(&total, coarse_cells, (size_t) coarse_words *
      sizeof(uint64_t))) { return 0; }
  total = align_up_size(total, 16);
  if (!add_size(&total, tiles, (size_t) commands_per_tile *
      sizeof(uint32_t))) { return 0; }
  if (!add_size(&total, tiles, (size_t) commands_per_tile *
      sizeof(ta_Rect))) { return 0; }
  if (!add_size(&total, tiles, sizeof(uint32_t))) { return 0; }
  if (!add_size(&total, tiles, 1)) { return 0; }
  total = align_up_size(total, 16);
  if (!add_size(&total, tiles, sizeof(uint32_t))) { return 0; }
  return total;
}

int ta_cache_enable_bins(ta_Cache *cache, void *memory, size_t memory_size,
  int max_commands, int commands_per_tile, int coarse_shift)
{
  struct ta_CacheBins *bins;
  unsigned char *cursor;
  size_t required;
  size_t tiles;
  int columns, rows, coarse_columns, coarse_rows, coarse_words;
  if (!cache || !cache->tiles || !memory) { return 0; }
  if (((uintptr_t) memory & 15u) != 0) { return 0; }
  if (coarse_shift <= 0) { coarse_shift = TA_CACHE_DEFAULT_COARSE_SHIFT; }
  if (coarse_shift > 8) { coarse_shift = 8; }
  if (!cache_bins_layout(cache->width, cache->height, cache->tile_size,
      max_commands, commands_per_tile, coarse_shift, &columns, &rows,
      &coarse_columns, &coarse_rows, &coarse_words)) {
    return 0;
  }
  required = ta_cache_bins_memory_required(cache->width, cache->height,
    cache->tile_size, max_commands, commands_per_tile, coarse_shift);
  if (required == 0 || memory_size < required) { return 0; }
  memset(memory, 0, memory_size);
  bins = (struct ta_CacheBins*) memory;
  tiles = (size_t) columns * (size_t) rows;
  bins->max_commands = max_commands;
  bins->commands_per_tile = commands_per_tile;
  bins->coarse_shift = coarse_shift;
  bins->coarse_cols = coarse_columns;
  bins->coarse_rows = coarse_rows;
  bins->coarse_words = coarse_words;
  bins->dirty_capacity = (int) tiles;
  cursor = (unsigned char*) memory +
    align_up_size(sizeof(struct ta_CacheBins), 16);
  bins->command_hashes = (uint32_t*) cursor;
  cursor += (size_t) max_commands * sizeof(uint32_t);
  bins->command_visible = (ta_Rect*) cursor;
  cursor += (size_t) max_commands * sizeof(ta_Rect);
  bins->command_clip = (ta_Rect*) cursor;
  cursor += (size_t) max_commands * sizeof(ta_Rect);
  bins->command_transforms = (ta_Affine*) cursor;
  cursor += (size_t) max_commands * sizeof(ta_Affine);
  bins->command_reason = (unsigned char*) cursor;
  cursor += (size_t) max_commands;
  cursor = (unsigned char*) memory +
    align_up_size((size_t) (cursor - (unsigned char*) memory), 16);
  bins->coarse_bits = (uint64_t*) cursor;
  cursor += (size_t) coarse_columns * (size_t) coarse_rows *
    (size_t) coarse_words * sizeof(uint64_t);
  cursor = (unsigned char*) memory +
    align_up_size((size_t) (cursor - (unsigned char*) memory), 16);
  bins->tile_commands = (uint32_t*) cursor;
  cursor += tiles * (size_t) commands_per_tile * sizeof(uint32_t);
  bins->tile_clips = (ta_Rect*) cursor;
  cursor += tiles * (size_t) commands_per_tile * sizeof(ta_Rect);
  bins->tile_counts = (uint32_t*) cursor;
  cursor += tiles * sizeof(uint32_t);
  bins->tile_overflow = (unsigned char*) cursor;
  cursor += tiles;
  cursor = (unsigned char*) memory +
    align_up_size((size_t) (cursor - (unsigned char*) memory), 16);
  bins->dirty_tiles = (uint32_t*) cursor;
  cache->bins = bins;
  ta_cache_invalidate(cache);
  return 1;
}

void ta_cache_disable_bins(ta_Cache *cache) {
  if (!cache) { return; }
  cache->bins = NULL;
  cache->has_frame_digest = 0;
}

int ta_cache_get_tile_commands(const ta_Cache *cache, int tile_index,
  ta_CacheTileCommands *commands)
{
  const struct ta_CacheBins *bins;
  int tile_count;
  if (!cache || !commands || !cache->bins) { return 0; }
  bins = cache->bins;
  tile_count = cache->cols * cache->rows;
  if (tile_index < 0 || tile_index >= tile_count) { return 0; }
  commands->command_indices = bins->tile_commands +
    (size_t) tile_index * (size_t) bins->commands_per_tile;
  commands->clips = bins->tile_clips +
    (size_t) tile_index * (size_t) bins->commands_per_tile;
  commands->transforms = bins->command_transforms;
  commands->count = bins->tile_counts[tile_index];
  commands->overflow = bins->full_scan ||
    bins->tile_overflow[tile_index] != 0;
  return 1;
}

static int first_set_bit(uint64_t bits) {
#if defined(_MSC_VER)
  unsigned long index;
  _BitScanForward64(&index, bits);
  return (int) index;
#else
  return __builtin_ctzll(bits);
#endif
}

int ta_cache_dirty_tile_count(const ta_Cache *cache) {
  if (!cache || !cache->bins) { return 0; }
  return cache->dirty_count;
}

int ta_cache_dirty_tile_at(const ta_Cache *cache, int index) {
  int tile_index, tile_count, seen = 0;
  if (!cache || !cache->bins || index < 0 || index >= cache->dirty_count) {
    return -1;
  }
  if (!cache->bins->full_scan) {
    return (int) cache->bins->dirty_tiles[index];
  }
  tile_count = cache->cols * cache->rows;
  for (tile_index = 0; tile_index < tile_count; tile_index++) {
    if (!cache->tiles[tile_index].dirty) { continue; }
    if (seen++ == index) { return tile_index; }
  }
  return -1;
}

static int rects_overlap(ta_Rect first_rect, ta_Rect second_rect) {
  return first_rect.w > 0 && first_rect.h > 0 &&
    second_rect.w > 0 && second_rect.h > 0 &&
    first_rect.x < second_rect.x + second_rect.w &&
    first_rect.x + first_rect.w > second_rect.x &&
    first_rect.y < second_rect.y + second_rect.h &&
    first_rect.y + first_rect.h > second_rect.y;
}

static void bins_add_command(struct ta_CacheBins *bins,
  int tile_index, ta_Rect tile_rect, uint32_t command_index,
  uint32_t *hash_value, uint32_t *entry_count, unsigned char *overflow,
  unsigned char *dirty_reason)
{
  if (!rects_overlap(tile_rect, bins->command_visible[command_index])) {
    return;
  }
  if (*entry_count < (uint32_t) bins->commands_per_tile &&
      !*overflow) {
    size_t offset = (size_t) tile_index *
      (size_t) bins->commands_per_tile + *entry_count;
    bins->tile_commands[offset] = command_index;
    bins->tile_clips[offset] = bins->command_clip[command_index];
    (*entry_count)++;
  } else {
    *overflow = 1;
  }
  cache_hash(hash_value, &bins->command_hashes[command_index],
    sizeof(bins->command_hashes[command_index]));
  *dirty_reason |= bins->command_reason[command_index];
}

static int cache_update_binned(ta_Cache *cache, const ta_Frame *frame,
  ta_CacheStats *stats)
{
  struct ta_CacheBins *bins = cache->bins;
  ta_CacheStats local_stats;
  ta_Rect clip;
  ta_Rect clip_stack[32];
  ta_Affine transform;
  ta_Affine transform_stack[16];
  int shape_padding_stack[32];
  CacheTextureLookup texture_lookup;
  int shape_padding_depth = 0;
  int transform_depth = 0;
  int clip_depth = 0;
  int tile_count;
  int tile_index;
  uint32_t command_index;
  uint32_t commands_binned = 0;
  uint32_t max_per_tile = 0;
  uint32_t overflows = 0;

  if (!stats) { stats = &local_stats; }
  memset(stats, 0, sizeof(*stats));
  if (!bins) { return cache_update_full(cache, frame); }
  if (frame->failed || (frame->flags & TA_FRAME_INVALID) ||
      (frame->command_count > 0 && !frame->commands)) {
    cache->skipped = 0;
    return 0;
  }
  tile_count = cache->cols * cache->rows;
  stats->commands_total = frame->command_count;
  stats->coarse_cells = (uint32_t) (bins->coarse_cols *
    bins->coarse_rows);

  if ((frame->flags & TA_FRAME_FORCE_PAINT) ||
      !(frame->flags & TA_FRAME_ALLOW_SKIP) ||
      ta_frame_has_nocache(frame)) {
    cache->has_frame_digest = 0;
  } else {
    uint64_t digest = ta_frame_digest(frame);
    digest ^= (uint64_t) cache->invalidate_generation * 0x9e3779b97f4a7c15ull;
    if (cache->has_frame_digest && digest == cache->frame_digest) {
      cache->skipped = 1;
      mark_all_clean(cache);
      stats->hash_skipped = 1;
      stats->frame_digest = digest;
      return 0;
    }
    cache->frame_digest = digest;
    cache->has_frame_digest = 1;
    stats->frame_digest = digest;
  }
  cache->skipped = 0;

  for (tile_index = 0; tile_index < tile_count; tile_index++) {
    ta_CacheTile *tile = &cache->tiles[tile_index];
    if (frame->flags & TA_FRAME_FORCE_PAINT) { tile->forced = 1; }
    tile->hash = CACHE_HASH_INITIAL;
    tile->reason = tile->forced ? TA_CACHE_DIRTY_FORCED
      : TA_CACHE_DIRTY_NONE;
    bins->tile_counts[tile_index] = 0;
    bins->tile_overflow[tile_index] = 0;
  }
  bins->full_scan = 0;

  if (frame->command_count > (uint32_t) bins->max_commands) {
    bins->full_scan = 1;
    for (tile_index = 0; tile_index < tile_count; tile_index++) {
      bins->tile_overflow[tile_index] = 1;
    }
    stats->tile_list_overflows = (uint32_t) tile_count;
    /* The digest for this frame was already stored above. Clear it so the
    ** full-scan fallback does not mistake its own digest for an idle frame. */
    cache->has_frame_digest = 0;
    stats->dirty_tiles = (uint32_t) cache_update_full(cache, frame);
    stats->hash_skipped = cache->skipped ? 1u : 0u;
    return (int) stats->dirty_tiles;
  }

  memset(bins->coarse_bits, 0, (size_t) bins->coarse_cols *
    (size_t) bins->coarse_rows * (size_t) bins->coarse_words *
    sizeof(uint64_t));
  texture_lookup_build(&texture_lookup, frame);
  clip = cache_unclipped_rect;
  transform = ta_affine_identity();

  for (command_index = 0; command_index < frame->command_count;
      command_index++) {
    const ta_GpuCommand *command = &frame->commands[command_index];
    ta_Rect visible_rect;
    int reason = TA_CACHE_DIRTY_NONE;
    if (command->type == TA_GPU_SHAPES_END && shape_padding_depth > 0) {
      shape_padding_depth--;
    }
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
    if (command->type == TA_GPU_TRANSFORM_PUSH) {
      if (transform_depth < 16) {
        transform_stack[transform_depth++] = transform;
      }
      transform = ta_affine_multiply(transform, command_affine(command));
      continue;
    }
    if (command->type == TA_GPU_TRANSFORM_POP) {
      if (transform_depth > 0) {
        transform = transform_stack[--transform_depth];
      }
      continue;
    }
    {
      ta_Rect command_bounds = transform_rect_bounds(transform,
        command_rect(command));
      if (is_composition_boundary(command->type)) {
        visible_rect = intersect_rects(command_bounds, screen_rect(cache));
      } else {
        visible_rect = intersect_rects(command_bounds, clip);
      }
    }
    if (shape_padding_depth > 0 &&
        command->type >= TA_GPU_RECT && command->type <= TA_GPU_DIAMOND) {
      visible_rect = expand_visible_rect(cache, visible_rect,
        shape_padding_stack[shape_padding_depth - 1]);
    }
    if (visible_rect.w <= 0 || visible_rect.h <= 0) { continue; }
    bins->command_hashes[command_index] = hash_command(command, visible_rect,
      transform, frame, &texture_lookup);
    bins->command_visible[command_index] = visible_rect;
    bins->command_clip[command_index] = clip;
    bins->command_transforms[command_index] = transform;
    if (command->flags & TA_GPU_FLAG_DYNAMIC) {
      reason = TA_CACHE_DIRTY_DYNAMIC;
    } else if (command->flags & TA_GPU_FLAG_NOCACHE) {
      reason = TA_CACHE_DIRTY_NOCACHE;
    }
    bins->command_reason[command_index] = (unsigned char) reason;
    {
      int shift = bins->coarse_shift;
      int first_x = ta_max(visible_rect.x, 0) / cache->tile_size >> shift;
      int first_y = ta_max(visible_rect.y, 0) / cache->tile_size >> shift;
      int last_x = (ta_min(visible_rect.x + visible_rect.w - 1,
        cache->width - 1)) / cache->tile_size >> shift;
      int last_y = (ta_min(visible_rect.y + visible_rect.h - 1,
        cache->height - 1)) / cache->tile_size >> shift;
      int cell_y, cell_x;
      for (cell_y = first_y; cell_y <= last_y; cell_y++) {
        for (cell_x = first_x; cell_x <= last_x; cell_x++) {
          size_t cell = (size_t) cell_y * (size_t) bins->coarse_cols +
            (size_t) cell_x;
          uint64_t *words = bins->coarse_bits +
            cell * (size_t) bins->coarse_words;
          words[command_index >> 6] |= 1ull << (command_index & 63u);
        }
      }
    }
    if (command->type == TA_GPU_SHAPES_BEGIN &&
        shape_padding_depth < 32) {
      shape_padding_stack[shape_padding_depth++] =
        shape_style_padding(command);
    }
  }

  cache->dirty_count = 0;
  cache->dirty_reasons = 0;
  cache->dirty_bounds = ta_rect(0, 0, 0, 0);
  for (tile_index = 0; tile_index < tile_count; tile_index++) {
    cache->tiles[tile_index].hash = CACHE_HASH_INITIAL;
  }

  /* Cooperative binning: gather each coarse cell's candidate commands once,
  ** then distribute them to that cell's tiles. Each tile still receives its
  ** commands in ascending command order. */
  {
    int shift = bins->coarse_shift;
    int cell_tiles = 1 << shift;
    int cell_y, cell_x;
    for (cell_y = 0; cell_y < bins->coarse_rows; cell_y++) {
      int first_tile_y = cell_y << shift;
      int last_tile_y = ta_min(first_tile_y + cell_tiles, cache->rows);
      for (cell_x = 0; cell_x < bins->coarse_cols; cell_x++) {
        size_t cell = (size_t) cell_y * (size_t) bins->coarse_cols +
          (size_t) cell_x;
        const uint64_t *words = bins->coarse_bits +
          cell * (size_t) bins->coarse_words;
        int first_tile_x = cell_x << shift;
        int last_tile_x = ta_min(first_tile_x + cell_tiles, cache->cols);
        int word_index;
        for (word_index = 0; word_index < bins->coarse_words; word_index++) {
          uint64_t bits = words[word_index];
          while (bits) {
            uint32_t bit = (uint32_t) first_set_bit(bits);
            uint32_t command_index = (uint32_t) word_index * 64u + bit;
            ta_Rect command_bounds;
            unsigned char command_reason;
            bits &= bits - 1;
            if (command_index >= frame->command_count) { continue; }
            command_bounds = bins->command_visible[command_index];
            command_reason = bins->command_reason[command_index];
            {
              int ty;
              for (ty = first_tile_y; ty < last_tile_y; ty++) {
                int tile_top = ty * cache->tile_size;
                int tile_bottom = ta_min(tile_top + cache->tile_size,
                  cache->height);
                int tx;
                if (command_bounds.y >= tile_bottom ||
                    command_bounds.y + command_bounds.h <= tile_top) {
                  continue;
                }
                tx = first_tile_x;
#if defined(TA_CACHE_HAVE_SIMD)
                while (tx + 4 <= last_tile_x) {
                  ta_Int4 left = {
                    tx * cache->tile_size,
                    (tx + 1) * cache->tile_size,
                    (tx + 2) * cache->tile_size,
                    (tx + 3) * cache->tile_size
                  };
                  ta_Int4 right = {
                    ta_min((tx + 1) * cache->tile_size, cache->width),
                    ta_min((tx + 2) * cache->tile_size, cache->width),
                    ta_min((tx + 3) * cache->tile_size, cache->width),
                    ta_min((tx + 4) * cache->tile_size, cache->width)
                  };
                  ta_Int4 x = {
                    command_bounds.x, command_bounds.x,
                    command_bounds.x, command_bounds.x
                  };
                  ta_Int4 r = {
                    command_bounds.x + command_bounds.w,
                    command_bounds.x + command_bounds.w,
                    command_bounds.x + command_bounds.w,
                    command_bounds.x + command_bounds.w
                  };
                  ta_Int4 mask = (x < right) & (r > left);
                  int lane;
                  for (lane = 0; lane < 4; lane++) {
                    int lane_tile;
                    ta_Rect tile_rect;
                    if (mask[lane] == 0) { continue; }
                    lane_tile = ty * cache->cols + tx + lane;
                    ta_cache_get_tile_rect(cache, tx + lane, ty, &tile_rect);
                    bins_add_command(bins, lane_tile, tile_rect,
                      command_index, &cache->tiles[lane_tile].hash,
                      &bins->tile_counts[lane_tile],
                      &bins->tile_overflow[lane_tile],
                      &cache->tiles[lane_tile].reason);
                    if (command_reason) {
                      cache->tiles[lane_tile].forced = 1;
                    }
                  }
                  tx += 4;
                }
#endif
                for (; tx < last_tile_x; tx++) {
                  int lane_tile = ty * cache->cols + tx;
                  ta_Rect tile_rect;
                  ta_cache_get_tile_rect(cache, tx, ty, &tile_rect);
                  bins_add_command(bins, lane_tile, tile_rect, command_index,
                    &cache->tiles[lane_tile].hash,
                    &bins->tile_counts[lane_tile],
                    &bins->tile_overflow[lane_tile],
                    &cache->tiles[lane_tile].reason);
                  if (command_reason) {
                    cache->tiles[lane_tile].forced = 1;
                  }
                }
              }
            }
          }
        }
      }
    }
  }

  for (tile_index = 0; tile_index < tile_count; tile_index++) {
    ta_CacheTile *tile = &cache->tiles[tile_index];
    uint32_t count = bins->tile_counts[tile_index];
    int overflow = bins->tile_overflow[tile_index] != 0;
    unsigned char reason = 0;
    ta_Rect tile_rect;
    ta_cache_get_tile_rect(cache, tile_index % cache->cols,
      tile_index / cache->cols, &tile_rect);
    if (count > max_per_tile) { max_per_tile = count; }
    if (overflow) { overflows++; }
    commands_binned += count;
    if (tile->hash != tile->prev) { reason |= TA_CACHE_DIRTY_HASH; }
    if (tile->forced) {
      reason |= tile->reason & TA_CACHE_DIRTY_FORCED;
    }
    reason |= tile->reason & (TA_CACHE_DIRTY_DYNAMIC |
      TA_CACHE_DIRTY_NOCACHE);
    tile->dirty = reason != 0;
    tile->reason = reason;
    tile->forced = 0;
    tile->prev = tile->hash;
    if (tile->dirty) {
      if (cache->dirty_count < bins->dirty_capacity) {
        bins->dirty_tiles[cache->dirty_count] = (uint32_t) tile_index;
      }
      cache->dirty_bounds = union_rects(cache->dirty_bounds, tile_rect);
      cache->dirty_count++;
      cache->dirty_reasons |= reason;
    }
  }
  stats->commands_binned = commands_binned;
  stats->max_commands_per_tile = max_per_tile;
  stats->tile_list_overflows = overflows;
  stats->dirty_tiles = (uint32_t) cache->dirty_count;
  return cache->dirty_count;
}

int ta_cache_update_binned(ta_Cache *cache, const ta_Frame *frame,
  ta_CacheStats *stats)
{
  ta_CacheStats local_stats;
  if (!stats) { stats = &local_stats; }
  if (!cache || !frame) {
    memset(stats, 0, sizeof(*stats));
    return 0;
  }
  if (cache->bins) { return cache_update_binned(cache, frame, stats); }
  memset(stats, 0, sizeof(*stats));
  stats->commands_total = frame->command_count;
  stats->dirty_tiles = (uint32_t) cache_update_full(cache, frame);
  stats->hash_skipped = cache->skipped ? 1u : 0u;
  return (int) stats->dirty_tiles;
}

int ta_cache_update(ta_Cache *cache, const ta_Frame *frame) {
  if (!cache) { return 0; }
  if (cache->bins) {
    return ta_cache_update_binned(cache, frame, NULL);
  }
  return cache_update_full(cache, frame);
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
