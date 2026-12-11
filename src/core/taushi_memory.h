/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_MEMORY_H
#define TAUSHI_MEMORY_H

#include <stddef.h>
#include <stdint.h>

/*
** Fixed-block linear arena.
**
** A taushi arena is a caller-owned block of zeroed memory with a bump
** position. Push allocations move the position forward; temporary memory
** restores it to an earlier point (LIFO). There is no per-allocation free.
**
** The default alignment is 16 bytes, matching the pointer/SIMD alignment rule
** in doc/memory.md. All pushes return NULL on overflow; callers must treat
** that as a boot/growth error, not as a reason to abort mid-frame.
*/

#define TA_ARENA_DEFAULT_ALIGN 16

/* Debug allocation accounting. These wrappers count only taushi-owned
** allocations; use them at resource/boot boundaries. The global counter is
** single-threaded, matching the current UI/backend model. */
typedef struct {
  uint64_t allocs;
  uint64_t frees;
  uint64_t bytes;
  uint64_t frame_allocs;
  uint64_t frame_frees;
} ta_MemoryCounters;

void ta_memory_counters_reset(ta_MemoryCounters *counters);
void ta_memory_frame_begin(void);
uint64_t ta_memory_frame_allocs(void);
uint64_t ta_memory_frame_frees(void);
uint64_t ta_memory_total_allocs(void);
uint64_t ta_memory_total_bytes(void);
void *ta_memory_alloc(size_t size);
void *ta_memory_calloc(size_t count, size_t size);
void ta_memory_free(void *pointer);

typedef struct {
  unsigned char *base;
  size_t size;
  size_t used;
  size_t peak;
  uint32_t temp_depth;
} ta_MemoryArena;

typedef struct {
  ta_MemoryArena *arena;
  size_t pos;
} ta_TempMemory;

/* Initialize an arena over caller-owned memory. The platform is expected to
** provide zeroed pages; push_zero() zeroes individual allocations. */
int ta_arena_init(ta_MemoryArena *arena, void *memory, size_t size);

/* Push memory. `align` must be a power of two; 0 means 16-byte alignment.
** Returns NULL on overflow. `push_zero` clears the returned block. */
void *ta_arena_push(ta_MemoryArena *arena, size_t size, size_t align);
void *ta_arena_push_zero(ta_MemoryArena *arena, size_t size, size_t align);

size_t ta_arena_pos(const ta_MemoryArena *arena);
size_t ta_arena_remaining(const ta_MemoryArena *arena);
size_t ta_arena_peak(const ta_MemoryArena *arena);

/* Rewind to a previous position. Returns 0 if it is beyond the used range. */
int ta_arena_set_pos(ta_MemoryArena *arena, size_t position);

/* Rewind to empty. Does not clear the backing bytes; use push_zero for
** zero-initialized reuse. */
void ta_arena_clear(ta_MemoryArena *arena);

/* Temporary sub-lifetime. Begin/end must nest LIFO. End restores the position
** captured by begin. */
ta_TempMemory ta_temp_begin(ta_MemoryArena *arena);
void ta_temp_end(ta_TempMemory temp);

#define ta_push_struct(arena, element_type) \
  ((element_type*) ta_arena_push_zero((arena), sizeof(element_type), \
    TA_ARENA_DEFAULT_ALIGN))
#define ta_push_struct_align(arena, element_type, align) \
  ((element_type*) ta_arena_push_zero((arena), sizeof(element_type), (align)))
#define ta_push_array(arena, element_type, count) \
  ((element_type*) ta_arena_push_zero((arena), \
    sizeof(element_type) * (size_t) (count), TA_ARENA_DEFAULT_ALIGN))
#define ta_push_bytes(arena, count) \
  ((unsigned char*) ta_arena_push_zero((arena), (count), \
    TA_ARENA_DEFAULT_ALIGN))

#endif
