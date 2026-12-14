/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <string.h>
#include "taushi_atlas.h"

void ta_skyline_atlas_init(ta_SkylineAtlas *atlas, uint32_t width,
  uint32_t height)
{
  if (!atlas) { return; }
  memset(atlas, 0, sizeof(*atlas));
  atlas->width = width;
  atlas->height = height;
  if (width > 0 && height > 0) {
    atlas->nodes[0].x = 0;
    atlas->nodes[0].y = 0;
    atlas->nodes[0].width = width;
    atlas->node_count = 1;
  }
}

void ta_skyline_atlas_reset(ta_SkylineAtlas *atlas) {
  if (!atlas) { return; }
  ta_skyline_atlas_init(atlas, atlas->width, atlas->height);
}

int ta_skyline_atlas_pack(ta_SkylineAtlas *atlas, uint32_t width,
  uint32_t height, uint32_t padding, uint32_t *x, uint32_t *y)
{
  ta_SkylineNode next[TA_SKYLINE_MAX_NODES + 2];
  uint32_t padded_width;
  uint32_t padded_height;
  uint32_t best_y;
  uint32_t best_x;
  int best_index;
  int next_count;
  int index;
  if (!atlas || !x || !y || atlas->node_count <= 0 ||
      width == 0 || height == 0) {
    return 0;
  }
  if (padding > (uint32_t) -1 / 2) { return 0; }
  padded_width = width + padding * 2;
  padded_height = height + padding * 2;
  if (padded_width > atlas->width || padded_height > atlas->height) {
    return 0;
  }
  best_y = atlas->height + 1;
  best_x = 0;
  best_index = -1;
  for (index = 0; index < atlas->node_count; index++) {
    uint32_t span_x = atlas->nodes[index].x;
    uint32_t span_y = atlas->nodes[index].y;
    uint32_t remaining = padded_width;
    int scan = index;
    while (remaining > 0 && scan < atlas->node_count) {
      if (atlas->nodes[scan].y > span_y) {
        span_y = atlas->nodes[scan].y;
      }
      if (atlas->nodes[scan].width >= remaining) {
        remaining = 0;
      } else {
        remaining -= atlas->nodes[scan].width;
      }
      scan++;
    }
    if (remaining == 0 && span_y + padded_height <= atlas->height &&
        span_y < best_y) {
      best_y = span_y;
      best_x = span_x;
      best_index = index;
    }
  }
  if (best_index < 0) { return 0; }

  /* Rebuild the skyline around the new rectangle. */
  next_count = 0;
  for (index = 0; index < atlas->node_count; index++) {
    const ta_SkylineNode *node = &atlas->nodes[index];
    uint32_t node_end = node->x + node->width;
    uint32_t rect_end = best_x + padded_width;
    if (node_end <= best_x || node->x >= rect_end) {
      if (next_count >= TA_SKYLINE_MAX_NODES) { return 0; }
      next[next_count++] = *node;
      continue;
    }
    if (node->x < best_x) {
      if (next_count >= TA_SKYLINE_MAX_NODES) { return 0; }
      next[next_count].x = node->x;
      next[next_count].y = node->y;
      next[next_count].width = best_x - node->x;
      next_count++;
    }
    if (node_end > rect_end) {
      if (next_count >= TA_SKYLINE_MAX_NODES) { return 0; }
      next[next_count].x = rect_end;
      next[next_count].y = node->y;
      next[next_count].width = node_end - rect_end;
      next_count++;
    }
  }
  if (next_count >= TA_SKYLINE_MAX_NODES) { return 0; }
  {
    int insert = 0;
    while (insert < next_count && next[insert].x < best_x) { insert++; }
    memmove(&next[insert + 1], &next[insert],
      (size_t) (next_count - insert) * sizeof(next[0]));
    next[insert].x = best_x;
    next[insert].y = best_y + padded_height;
    next[insert].width = padded_width;
    next_count++;
  }
  /* Merge adjacent spans at the same height. */
  {
    int merged = 0;
    for (index = 0; index < next_count; index++) {
      if (merged > 0 &&
          next[merged - 1].y == next[index].y &&
          next[merged - 1].x + next[merged - 1].width == next[index].x) {
        next[merged - 1].width += next[index].width;
      } else {
        next[merged++] = next[index];
      }
    }
    next_count = merged;
  }
  if (next_count > TA_SKYLINE_MAX_NODES) { return 0; }
  memcpy(atlas->nodes, next, (size_t) next_count * sizeof(next[0]));
  atlas->node_count = next_count;
  *x = best_x + padding;
  *y = best_y + padding;
  return 1;
}
