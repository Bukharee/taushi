/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "taushi_memory.h"

static int is_power_of_two(size_t value) {
  return value != 0 && (value & (value - 1)) == 0;
}


int ta_arena_init(ta_MemoryArena *arena, void *memory, size_t size) {
  if (!arena) { return 0; }
  memset(arena, 0, sizeof(*arena));
  if (!memory || size == 0) { return 0; }
  if (((uintptr_t) memory & (TA_ARENA_DEFAULT_ALIGN - 1)) != 0) {
    return 0;
  }
  /* Do not touch the whole block here. The platform is expected to provide
  ** zeroed pages, and push_zero() handles per-allocation zeroing. Touching
  ** every page would defeat reserve/commit. */
  arena->base = (unsigned char*) memory;
  arena->size = size;
  return 1;
}


void *ta_arena_push(ta_MemoryArena *arena, size_t size, size_t align) {
  size_t position;
  unsigned char *result;
  if (!arena || !arena->base) { return NULL; }
  if (align == 0) { align = TA_ARENA_DEFAULT_ALIGN; }
  if (!is_power_of_two(align)) { return NULL; }
  if (size == 0) { return NULL; }
  if (arena->used > (size_t) -1 - (align - 1)) { return NULL; }
  position = (arena->used + align - 1) & ~(align - 1);
  if (position > arena->size || size > arena->size - position) { return NULL; }
  result = arena->base + position;
  arena->used = position + size;
  if (arena->used > arena->peak) { arena->peak = arena->used; }
  return result;
}


void *ta_arena_push_zero(ta_MemoryArena *arena, size_t size, size_t align) {
  void *result = ta_arena_push(arena, size, align);
  if (result) { memset(result, 0, size); }
  return result;
}


size_t ta_arena_pos(const ta_MemoryArena *arena) {
  return arena ? arena->used : 0;
}


size_t ta_arena_remaining(const ta_MemoryArena *arena) {
  if (!arena || arena->used > arena->size) { return 0; }
  return arena->size - arena->used;
}


size_t ta_arena_peak(const ta_MemoryArena *arena) {
  return arena ? arena->peak : 0;
}


int ta_arena_set_pos(ta_MemoryArena *arena, size_t position) {
  if (!arena || position > arena->used) { return 0; }
  arena->used = position;
  return 1;
}


void ta_arena_clear(ta_MemoryArena *arena) {
  if (arena) { arena->used = 0; }
}


ta_TempMemory ta_temp_begin(ta_MemoryArena *arena) {
  ta_TempMemory result;
  result.arena = arena;
  result.pos = arena ? arena->used : 0;
  if (arena) { arena->temp_depth++; }
  return result;
}


void ta_temp_end(ta_TempMemory temp) {
  assert(temp.arena != NULL);
  assert(temp.arena->temp_depth > 0);
  assert(temp.pos <= temp.arena->used);
  temp.arena->used = temp.pos;
  temp.arena->temp_depth--;
}


/*============================================================================
** allocation accounting
**============================================================================*/

static ta_MemoryCounters memory_counters;


void ta_memory_counters_reset(ta_MemoryCounters *counters) {
  if (counters) { memset(counters, 0, sizeof(*counters)); }
  memset(&memory_counters, 0, sizeof(memory_counters));
}


void ta_memory_frame_begin(void) {
  memory_counters.frame_allocs = 0;
  memory_counters.frame_frees = 0;
}


uint64_t ta_memory_frame_allocs(void) {
  return memory_counters.frame_allocs;
}


uint64_t ta_memory_frame_frees(void) {
  return memory_counters.frame_frees;
}


uint64_t ta_memory_total_allocs(void) {
  return memory_counters.allocs;
}


uint64_t ta_memory_total_bytes(void) {
  return memory_counters.bytes;
}


void *ta_memory_alloc(size_t size) {
  void *pointer = malloc(size);
  if (!pointer) { return NULL; }
  memory_counters.allocs++;
  memory_counters.frame_allocs++;
  memory_counters.bytes += size;
  return pointer;
}


void *ta_memory_calloc(size_t count, size_t size) {
  void *pointer = calloc(count, size);
  if (!pointer) { return NULL; }
  memory_counters.allocs++;
  memory_counters.frame_allocs++;
  memory_counters.bytes += count * size;
  return pointer;
}


void ta_memory_free(void *pointer) {
  if (!pointer) { return; }
  memory_counters.frees++;
  memory_counters.frame_frees++;
  free(pointer);
}
