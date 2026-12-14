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
  /* Optional tile-list acceleration. See ta_cache_enable_bins(). */
  struct ta_CacheBins *bins;
} ta_Cache;

#define TA_CACHE_DEFAULT_MAX_COMMANDS 8192
#define TA_CACHE_DEFAULT_COMMANDS_PER_TILE 32
#define TA_CACHE_DEFAULT_COARSE_SHIFT 3

/* Binning diagnostics for one update. `commands_binned` is the sum of the
** per-tile list entries; it can exceed the command count because one command
** may affect several tiles. */
typedef struct {
  uint32_t commands_total;
  uint32_t commands_binned;
  uint32_t max_commands_per_tile;
  uint32_t tile_list_overflows;
  uint32_t coarse_cells;
  uint32_t dirty_tiles;
  uint32_t hash_skipped;
  uint64_t frame_digest;
} ta_CacheStats;

/* One tile's ordered command list. Entries preserve draw order, so a painter
** can replay the list front-to-back without walking the whole frame. `clips`
** holds the effective clip rect for each command; clip state commands are not
** stored. When `overflow` is set the list is incomplete and the painter must
** fall back to scanning the full command stream for that tile. */
typedef struct {
  const uint32_t *command_indices;
  const ta_Rect *clips;
  const ta_Affine *transforms;
  uint32_t count;
  int overflow;
} ta_CacheTileCommands;

/* Memory needed for the optional tile lists, coarse bitsets, command
** fingerprints and dirty work list. Zero on invalid arguments. */
size_t ta_cache_bins_memory_required(int width, int height, int tile_size,
  int max_commands, int commands_per_tile, int coarse_shift);

/* Enable per-tile command lists. `memory` must be at least the size returned
** by ta_cache_bins_memory_required() and is owned by the caller; the cache
** never allocates. The block is zeroed here. Enabling bins invalidates every
** tile. `coarse_shift` is the log2 number of tiles per coarse cell (3 means
** 8x8 tiles); pass 0 for the default. Returns 0 on invalid arguments or a
** block that is too small. */
int ta_cache_enable_bins(ta_Cache *cache, void *memory, size_t memory_size,
  int max_commands, int commands_per_tile, int coarse_shift);
void ta_cache_disable_bins(ta_Cache *cache);

/* Update with bins and fill optional diagnostics. Falls back to the full
** scan when bins are not enabled. ta_cache_update() automatically uses this
** path when bins are enabled. */
int ta_cache_update_binned(ta_Cache *cache, const ta_Frame *frame,
  ta_CacheStats *stats);

/* Read one tile's ordered command list. Returns 0 when bins are disabled or
** the tile index is out of range. */
int ta_cache_get_tile_commands(const ta_Cache *cache, int tile_index,
  ta_CacheTileCommands *commands);

/* The GPU-style dirty work list: dirty tile indices in ascending order. The
** cache paints nothing itself; hosts and painters can use this to drive a
** heatmap or a backend work list. Returns 0 when bins are disabled. */
int ta_cache_dirty_tile_count(const ta_Cache *cache);
int ta_cache_dirty_tile_at(const ta_Cache *cache, int index);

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
** invalidated. Returns 0 if the storage is too small for the new size. Tile
** lists are tied to the grid geometry, so a successful resize disables them;
** call ta_cache_enable_bins() again with new storage before the next update. */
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

/* True when any command carries TA_GPU_FLAG_NOCACHE. Such a frame must not
** take the whole-frame skip even when its command bytes are unchanged: the
** flag is the command's promise that its content changes outside the stream. */
int ta_frame_has_nocache(const ta_Frame *frame);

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
