/*
** Copyright (c) 2024 rxi
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `taushi.c` for details.
*/

#ifndef TAUSHI_CACHE_H
#define TAUSHI_CACHE_H

#include "taushi.h"

/*
** A tile-based cache for taushi's command list.
**
** The UI is still described from scratch every frame, but every command now
** carries the rectangle it can affect. `ta_cache_update()` bins the frame's
** commands into a grid of tiles and hashes the commands affecting each tile,
** in drawing order. Tiles whose hash did not change can keep the pixels they
** had last frame.
**
** The cache does not own any pixels: the application keeps its framebuffer
** and repaints only the rectangles returned by `ta_cache_next_dirty()`. This
** matches taushi's renderer-agnostic design -- the cache only answers the
** question "what changed?", not "how do I draw it?".
*/

#ifndef TA_CACHE_TILE_SIZE
#define TA_CACHE_TILE_SIZE 32
#endif

enum {
  TA_CACHE_DIRTY_NONE = 0,
  TA_CACHE_DIRTY_HASH = 1u << 0,
  TA_CACHE_DIRTY_FORCED = 1u << 1,
  TA_CACHE_DIRTY_DYNAMIC = 1u << 2,
  TA_CACHE_DIRTY_NOCACHE = 1u << 3
};

typedef struct {
  unsigned hash;          /* hash of this frame's commands affecting the tile */
  unsigned prev;          /* same, from the previous update */
  unsigned seen;          /* iteration stamp used by ta_cache_next_dirty() */
  unsigned char dirty;    /* tile changed during the last update */
  unsigned char forced;   /* explicitly invalidated by the application */
  unsigned char reason;   /* TA_CACHE_DIRTY_* bits explaining the last update */
} ta_CacheTile;

typedef struct {
  int width, height;      /* size of the cached surface, in pixels */
  int tile_size;          /* edge length of a tile, in pixels */
  int cols, rows;         /* grid dimensions */
  ta_CacheTile *tiles;    /* caller-owned array of `cols * rows` tiles */
  int tile_capacity;      /* number of elements in `tiles` */
  int dirty_count;        /* number of dirty tiles from the last update */
  unsigned dirty_reasons; /* OR of ta_CacheTile.reason for dirty tiles */
  ta_Rect dirty_bounds;   /* bounding rectangle of all dirty tiles */
  unsigned iter_serial;   /* iteration stamp for dirty rectangle merging */
  /* Whole-frame skip. A cheap digest over the command stream and its
  ** dependencies lets the cache return before hashing any tile when nothing
  ** changed. `skipped` reports that the last update took this path. */
  uint64_t frame_digest;  /* digest of the last update */
  int has_frame_digest;
  int skipped;
  unsigned invalidate_generation;
} ta_Cache;

/* Number of tiles needed for a given surface size. */
int ta_cache_tile_count(int width, int height, int tile_size);

/* Initialise a cache. `tiles` must point to at least `ta_cache_tile_count()`
** elements; no memory is allocated by the cache itself. Pass 0 as `tile_size`
** to use TA_CACHE_TILE_SIZE. Returns 1 on success, 0 on invalid arguments or
** insufficient tile storage. The first update marks every tile dirty.
*/
int ta_cache_init(ta_Cache *cache, int width, int height, int tile_size,
  ta_CacheTile *tiles, int tile_capacity);

/* Resize the cached surface, keeping the existing tile storage. All tiles are
** invalidated. Returns 0 if the storage is too small for the new size. */
int ta_cache_resize(ta_Cache *cache, int width, int height);

/* Hash a frame's display list into the tile grid and compare it with the
** previous update. Returns the number of dirty tiles; when this is 0 the
** whole painter can be skipped.
**
** When the frame sets TA_FRAME_ALLOW_SKIP and the command stream, glyph and
** vertex payloads, texture revisions and invalidate generation all match the
** previous update, the function returns before walking any tile and sets
** `cache->skipped`. Time is part of the digest only when a command is marked
** TA_GPU_FLAG_DYNAMIC, because animated content is allowed to depend on it. */
int ta_cache_update(ta_Cache *cache, const ta_Frame *frame);

/* A stable 64-bit digest of everything which can change the pixels of a
** frame, apart from external resource contents (which use revisions) and
** renderer state (which uses ta_cache_invalidate). Exposed so a GPU backend
** can perform the same whole-frame skip before uploading anything. */
uint64_t ta_frame_digest(const ta_Frame *frame);

/* Invalidate the entire cache, or a region of it. Causes the affected tiles
** to be marked dirty by the next `ta_cache_update()`. Useful when an input
** which is not part of the command list changes -- a texture atlas revision,
** for example.
*/
void ta_cache_invalidate(ta_Cache *cache);
void ta_cache_invalidate_rect(ta_Cache *cache, ta_Rect rect);

/* Iterate the dirty tiles as merged, non-overlapping rectangles. Set `cursor`
** to 0 before the first call and keep passing its address. Adjacent dirty
** tiles are merged greedily into rectangles; returns 0 when there is nothing
** left. Only one iteration may be in progress at a time.
*/
int ta_cache_next_dirty(ta_Cache *cache, int *cursor, ta_Rect *rect);

/* Get the screen-space rectangle of a single tile. */
void ta_cache_get_tile_rect(ta_Cache *cache, int x, int y, ta_Rect *rect);

#endif
