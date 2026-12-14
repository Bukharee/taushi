#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "taushi_memory.h"
#include "taushi_effects_atlas.h"

static _Alignas(16) unsigned char memory[4 * 1024 * 1024];

int main(void) {
  ta_MemoryArena arena;
  ta_EffectsAtlasConfig config;
  ta_EffectsAtlas *atlas;
  ta_EffectsAtlasRegion waveform;
  ta_EffectsAtlasRegion scope;
  ta_EffectsAtlasRegion thumbnail;
  ta_EffectsAtlasRegion again;
  ta_EffectsAtlasPageInfo info;
  unsigned char *pixels;
  int index;

  memset(&config, 0, sizeof(config));
  config.page_capacity = 2;
  config.page_width = 64;
  config.page_height = 64;
  config.region_capacity = 8;
  config.padding = 1;
  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  assert(ta_effects_atlas_memory_required(&config) <= sizeof(memory));
  atlas = ta_effects_atlas_create(&arena, &config);
  assert(atlas);

  assert(ta_effects_atlas_acquire(atlas, 1, TA_EFFECT_WAVEFORM, 40, 12,
    &waveform) == TA_EFFECTS_OK);
  assert(ta_effects_atlas_acquire(atlas, 2, TA_EFFECT_SCOPE, 24, 24,
    &scope) == TA_EFFECTS_OK);
  assert(ta_effects_atlas_acquire(atlas, 3, TA_EFFECT_THUMBNAIL, 16, 16,
    &thumbnail) == TA_EFFECTS_OK);
  assert(waveform.page < 2 && scope.page < 2 && thumbnail.page < 2);
  assert(ta_effects_atlas_page_count(atlas) >= 1);

  assert(ta_effects_atlas_acquire(atlas, 1, TA_EFFECT_WAVEFORM, 40, 12,
    &again) == TA_EFFECTS_OK);
  assert(memcmp(&waveform, &again, sizeof(waveform)) == 0);
  assert(ta_effects_atlas_stats(atlas)->hits == 1);

  pixels = ta_effects_atlas_pixels(atlas, &waveform);
  assert(pixels);
  for (index = 0; index < 40 * 12; index++) {
    pixels[index * 4 + 0] = 255;
    pixels[index * 4 + 1] = (unsigned char) (index & 0xff);
    pixels[index * 4 + 2] = 20;
    pixels[index * 4 + 3] = 255;
  }
  ta_effects_atlas_page_clean(atlas, waveform.page);
  assert(ta_effects_atlas_mark_dirty(atlas, 1, 2, 3, 10, 4) ==
    TA_EFFECTS_OK);
  assert(ta_effects_atlas_page_info(atlas, waveform.page, &info));
  assert(info.dirty);
  assert(info.dirty_x == (int32_t) waveform.x + 2);
  assert(info.dirty_y == (int32_t) waveform.y + 3);
  assert(info.dirty_w == 10 && info.dirty_h == 4);
  assert(info.pixels == ta_effects_atlas_pixels(atlas, &waveform) -
    ((size_t) waveform.y * info.pitch + waveform.x * 4));
  assert(info.pitch == 64 * 4);
  ta_effects_atlas_page_clean(atlas, waveform.page);
  assert(ta_effects_atlas_page_info(atlas, waveform.page, &info));
  assert(!info.dirty);

  assert(ta_effects_atlas_mark_dirty(atlas, 1, 39, 0, 2, 1) ==
    TA_EFFECTS_ERROR_INVALID);
  assert(ta_effects_atlas_acquire(atlas, 1, TA_EFFECT_SCOPE, 40, 12,
    &again) == TA_EFFECTS_ERROR_CAPACITY);
  assert(ta_effects_atlas_acquire(atlas, 4, TA_EFFECT_THUMBNAIL, 40, 40,
    &again) == TA_EFFECTS_OK);
  assert(ta_effects_atlas_acquire(atlas, 5, TA_EFFECT_THUMBNAIL, 40, 40,
    &again) == TA_EFFECTS_ERROR_CAPACITY);
  printf("effects atlas ok: %u pages, %u regions\n",
    ta_effects_atlas_page_count(atlas),
    ta_effects_atlas_stats(atlas)->region_count);
  return 0;
}
