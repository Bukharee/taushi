#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "taushi_memory.h"

int main(void) {
  _Alignas(16) unsigned char memory[256];
  ta_MemoryArena arena;
  ta_TempMemory temp;
  unsigned char *a, *b, *c;
  size_t i;

  memset(memory, 0xaa, sizeof(memory));
  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  assert(ta_arena_pos(&arena) == 0);

  a = (unsigned char*) ta_arena_push_zero(&arena, 16, 0);
  assert(a == memory);
  assert(((uintptr_t) a % 16) == 0);
  for (i = 0; i < 16; i++) { assert(a[i] == 0); }

  b = (unsigned char*) ta_arena_push(&arena, 1, 0);
  assert(b == memory + 16);
  c = (unsigned char*) ta_arena_push(&arena, 3, 0);
  assert(c == memory + 32);
  assert(((uintptr_t) c % 16) == 0);
  assert(ta_arena_pos(&arena) == 35);
  assert(ta_arena_remaining(&arena) == sizeof(memory) - 35);
  assert(ta_arena_peak(&arena) == 35);

  temp = ta_temp_begin(&arena);
  assert(ta_push_struct(&arena, uint64_t));
  assert(ta_push_array(&arena, uint32_t, 7));
  assert(ta_arena_pos(&arena) > 35);
  ta_temp_end(temp);
  assert(ta_arena_pos(&arena) == 35);
  assert(arena.temp_depth == 0);

  {
    ta_TempMemory outer = ta_temp_begin(&arena);
    void *p1 = ta_push_bytes(&arena, 33);
    ta_TempMemory inner = ta_temp_begin(&arena);
    void *p2 = ta_push_bytes(&arena, 64);
    assert(p1 && p2);
    ta_temp_end(inner);
    assert(ta_arena_pos(&arena) == 81);
    ta_temp_end(outer);
    assert(ta_arena_pos(&arena) == 35);
  }

  assert(!ta_arena_set_pos(&arena, 64));
  assert(ta_arena_set_pos(&arena, 16));
  assert(ta_arena_pos(&arena) == 16);
  ta_arena_clear(&arena);
  assert(ta_arena_pos(&arena) == 0);
  assert(ta_arena_peak(&arena) == 160);

  assert(ta_arena_push(&arena, sizeof(memory) + 1, 16) == NULL);
  assert(ta_arena_push(&arena, 16, 3) == NULL);
  assert(ta_arena_push(&arena, 0, 16) == NULL);
  assert(ta_arena_pos(&arena) == 0);

  {
    size_t peak = ta_arena_peak(&arena);
    void *p;
    ta_memory_counters_reset(NULL);
    ta_memory_frame_begin();
    p = ta_memory_alloc(32);
    assert(p);
    assert(ta_memory_frame_allocs() == 1);
    ta_memory_free(p);
    assert(ta_memory_frame_frees() == 1);
    ta_memory_frame_begin();
    assert(ta_memory_frame_allocs() == 0);
    {
      unsigned char unaligned[32];
      size_t off;
      for (off = 0; off < 16; off++) {
        if (((uintptr_t) (unaligned + off) % 16) != 0) { break; }
      }
      assert(off < 16);
      assert(!ta_arena_init(&arena, unaligned + off, 16));
    }
    assert(!ta_arena_init(&arena, NULL, 16));
    assert(!ta_arena_init(&arena, memory, 0));
    printf("memory arena ok: %zu-byte block, peak=%zu, depth=%u\n",
      sizeof(memory), peak, arena.temp_depth);
  }
  return 0;
}
