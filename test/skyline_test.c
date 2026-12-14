#include <assert.h>
#include <stdio.h>
#include "taushi_atlas.h"

typedef struct {
  uint32_t x, y, w, h;
} Placed;

static int overlaps(Placed first, Placed second) {
  return first.x < second.x + second.w &&
    first.x + first.w > second.x &&
    first.y < second.y + second.h &&
    first.y + first.h > second.y;
}

int main(void) {
  ta_SkylineAtlas atlas;
  Placed placed[32];
  int count = 0;
  int index, other;
  uint32_t sizes[][2] = {
    { 4, 6 }, { 8, 8 }, { 8, 8 }, { 8, 8 }, { 5, 3 }, { 3, 9 }, { 7, 4 }
  };
  ta_skyline_atlas_init(&atlas, 20, 20);
  for (index = 0; index < (int) (sizeof(sizes) / sizeof(sizes[0])); index++) {
    uint32_t x, y;
    if (!ta_skyline_atlas_pack(&atlas, sizes[index][0], sizes[index][1], 1,
        &x, &y)) {
      break;
    }
    placed[count].x = x;
    placed[count].y = y;
    placed[count].w = sizes[index][0];
    placed[count].h = sizes[index][1];
    assert(x >= 1 && y >= 1);
    assert(x + sizes[index][0] + 1 <= 20);
    assert(y + sizes[index][1] + 1 <= 20);
    count++;
  }
  assert(count >= 4);
  for (index = 0; index < count; index++) {
    for (other = index + 1; other < count; other++) {
      assert(!overlaps(placed[index], placed[other]));
    }
  }
  /* A rectangle larger than the page fails explicitly. */
  {
    uint32_t x, y;
    assert(!ta_skyline_atlas_pack(&atlas, 19, 19, 1, &x, &y));
  }
  ta_skyline_atlas_reset(&atlas);
  {
    uint32_t x, y;
    assert(ta_skyline_atlas_pack(&atlas, 18, 18, 1, &x, &y));
    assert(x == 1 && y == 1);
    assert(!ta_skyline_atlas_pack(&atlas, 1, 1, 1, &x, &y));
  }
  printf("skyline packed %d rectangles without overlap\n", count);
  return 0;
}
