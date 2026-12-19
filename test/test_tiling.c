/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "taushi.h"
#include "taushi_memory.h"
#include "taushi_tiling.h"
#include "taushi_ui.h"

/*============================================================================
** helpers
**============================================================================*/

static int same_rect(ta_Rect first, ta_Rect second)
{
  return first.x == second.x && first.y == second.y &&
    first.w == second.w && first.h == second.h;
}

static void expect_rect(ta_Rect got, ta_Rect want, const char *what)
{
  if (!same_rect(got, want)) {
    printf("tiling_test: %s got (%d,%d %dx%d) want (%d,%d %dx%d)\n",
      what, got.x, got.y, got.w, got.h,
      want.x, want.y, want.w, want.h);
  }
  assert(same_rect(got, want));
}

static int almost_equal(float first, float second, float tolerance)
{
  return fabsf(first - second) <= tolerance;
}

static int text_width(ta_Font font, const char *string, int length)
{
  (void) font;
  if (length < 0) { length = (int) strlen(string); }
  return length * 6;
}

static int text_height(ta_Font font)
{
  (void) font;
  return 12;
}

static ta_TilingPanel make_panel(uint32_t panel_type, uint32_t panel_id,
  uint64_t user_data, uint64_t user_handle)
{
  ta_TilingPanel panel;
  panel.panel_type = panel_type;
  panel.panel_id = panel_id;
  panel.user_data = user_data;
  panel.user_handle = user_handle;
  return panel;
}

static void write_u16_le_for_test(unsigned char *destination,
  uint16_t value)
{
  destination[0] = (unsigned char) (value & 0xFFu);
  destination[1] = (unsigned char) ((value >> 8) & 0xFFu);
}

static void write_u32_le_for_test(unsigned char *destination,
  uint32_t value)
{
  destination[0] = (unsigned char) (value & 0xFFu);
  destination[1] = (unsigned char) ((value >> 8) & 0xFFu);
  destination[2] = (unsigned char) ((value >> 16) & 0xFFu);
  destination[3] = (unsigned char) ((value >> 24) & 0xFFu);
}

static uint32_t read_u32_le_for_test(const unsigned char *source)
{
  return (uint32_t) source[0] |
    ((uint32_t) source[1] << 8) |
    ((uint32_t) source[2] << 16) |
    ((uint32_t) source[3] << 24);
}

static uint32_t checksum_for_test(const unsigned char *buffer,
  size_t length)
{
  uint32_t hash = 2166136261u;
  size_t byte_index;
  for (byte_index = 0; byte_index < length; byte_index++) {
    if (byte_index >= 28 && byte_index < 32) { continue; }
    hash ^= (uint32_t) buffer[byte_index];
    hash *= 16777619u;
  }
  return hash;
}

static void fix_checksum_for_test(unsigned char *buffer, size_t length)
{
  write_u32_le_for_test(buffer + 28, checksum_for_test(buffer, length));
}

static unsigned char *serialized_record(unsigned char *buffer,
  uint32_t node_index)
{
  return buffer + TA_TILING_SERIAL_HEADER_SIZE +
    (size_t) node_index * TA_TILING_SERIAL_NODE_STRUCT_SIZE;
}

static void write_serialized_node(unsigned char *buffer, uint32_t node_index,
  uint32_t id, unsigned char kind, unsigned char direction, float fraction,
  uint32_t parent, uint32_t first_child, uint32_t last_child,
  uint32_t next_sibling, uint32_t previous_sibling)
{
  unsigned char *record = serialized_record(buffer, node_index);
  uint32_t fraction_bits;
  memcpy(&fraction_bits, &fraction, sizeof(fraction_bits));
  write_u32_le_for_test(record + 0, id);
  record[4] = kind;
  record[5] = direction;
  record[6] = 0;
  record[7] = 0;
  write_u32_le_for_test(record + 8, fraction_bits);
  write_u32_le_for_test(record + 12, parent);
  write_u32_le_for_test(record + 16, first_child);
  write_u32_le_for_test(record + 20, last_child);
  write_u32_le_for_test(record + 24, next_sibling);
  write_u32_le_for_test(record + 28, previous_sibling);
}

static void visit_count_callback(ta_Context *context, void *user,
  const ta_TilingTree *tree, const ta_TilingNode *leaf, ta_Rect rect)
{
  int *count = user;
  (void) context;
  (void) tree;
  (void) leaf;
  (void) rect;
  (*count)++;
}

/*============================================================================
** split, layout and minimum clamping
**============================================================================*/

static void test_split_and_layout(void)
{
  ta_TilingNode storage[16];
  ta_TilingTree tree;
  ta_TilingPanel first_panel = make_panel(1, 10, 0x1122334455667788ULL,
    0x8877665544332211ULL);
  ta_TilingPanel second_panel = make_panel(2, 20, 0x0102030405060708ULL,
    0x1112131415161718ULL);
  ta_TilingLayoutOptions options;
  uint32_t leaf_a;
  uint32_t leaf_b;
  uint32_t root_id;
  const ta_TilingNode *root;

  memset(&tree, 0, sizeof(tree));
  assert(ta_tiling_init(&tree, storage, 16));
  assert(ta_tiling_root_node(&tree) == NULL);
  assert(ta_tiling_node_count(&tree) == 0);
  assert(ta_tiling_leaf_count(&tree) == 0);
  assert(ta_tiling_find_node_const(&tree, 1) == NULL);
  assert(ta_tiling_node_at(&tree, 0) == NULL);
  assert(ta_tiling_leaf_at(&tree, 0) == NULL);

  leaf_a = ta_tiling_create_root(&tree, &first_panel);
  assert(leaf_a != 0);
  assert(!ta_tiling_create_root(&tree, &second_panel));
  assert(ta_tiling_node_count(&tree) == 1);
  assert(ta_tiling_leaf_count(&tree) == 1);
  root = ta_tiling_root_node(&tree);
  assert(root && root->id == leaf_a && root->kind == TA_TILING_NODE_LEAF);
  assert(root->panel.panel_type == 1 && root->panel.panel_id == 10);
  assert(root->panel.user_data == 0x1122334455667788ULL);
  assert(root->panel.user_handle == 0x8877665544332211ULL);
  assert(root->parent == TA_TILING_NODE_NONE);
  assert(ta_tiling_find_node(&tree, leaf_a) == root);
  assert(ta_tiling_find_node_const(&tree, leaf_a) == root);
  assert(ta_tiling_find_node_index(&tree, leaf_a) == 0);
  assert(ta_tiling_find_node_index(&tree, 999) == TA_TILING_NODE_NONE);

  assert(ta_tiling_split_leaf(&tree, 999, TA_TILING_SPLIT_HORIZONTAL,
    0.5f, &second_panel) == 0);
  assert(ta_tiling_split_leaf(&tree, leaf_a,
    (ta_TilingSplitDirection) 7, 0.5f, &second_panel) == 0);
  leaf_b = ta_tiling_split_leaf(&tree, leaf_a, TA_TILING_SPLIT_HORIZONTAL,
    0.5f, &second_panel);
  assert(leaf_b != 0 && leaf_b != leaf_a);
  assert(ta_tiling_node_count(&tree) == 3);
  assert(ta_tiling_leaf_count(&tree) == 2);
  root = ta_tiling_root_node(&tree);
  assert(root && root->kind == TA_TILING_NODE_SPLIT);
  root_id = root->id;
  assert(root->split_direction == TA_TILING_SPLIT_HORIZONTAL);
  assert(root->split_fraction == 0.5f);
  assert(root->first_child != root->last_child);
  assert(root->parent == TA_TILING_NODE_NONE);
  {
    const ta_TilingNode *node_a = ta_tiling_find_node_const(&tree, leaf_a);
    const ta_TilingNode *node_b = ta_tiling_find_node_const(&tree, leaf_b);
    assert(node_a && node_b);
    assert(node_a->kind == TA_TILING_NODE_LEAF);
    assert(node_b->kind == TA_TILING_NODE_LEAF);
    assert(node_a->parent == ta_tiling_find_node_index(&tree, root_id));
    assert(node_b->parent == ta_tiling_find_node_index(&tree, root_id));
    assert(ta_tiling_find_node_index(&tree, leaf_a) == root->first_child);
    assert(ta_tiling_find_node_index(&tree, leaf_b) == root->last_child);
    assert(node_a->next_sibling == root->last_child);
    assert(node_b->previous_sibling == root->first_child);
    assert(node_b->panel.panel_id == 20);
    assert(ta_tiling_split_leaf(&tree, root_id,
      TA_TILING_SPLIT_HORIZONTAL, 0.5f, &first_panel) == 0);
  }

  /* Horizontal split: side by side. */
  assert(ta_tiling_layout(&tree, ta_rect(0, 0, 200, 100), NULL));
  expect_rect(ta_tiling_find_node_const(&tree, leaf_a)->rect,
    ta_rect(0, 0, 100, 100), "horizontal even first");
  expect_rect(ta_tiling_find_node_const(&tree, leaf_b)->rect,
    ta_rect(100, 0, 100, 100), "horizontal even second");
  expect_rect(ta_tiling_root_node(&tree)->rect,
    ta_rect(0, 0, 200, 100), "horizontal root rect");

  memset(&options, 0, sizeof(options));
  options.minimum_fraction = 0.1f;
  options.gap = 10;
  options.minimum_pane_size = 20;
  assert(ta_tiling_layout(&tree, ta_rect(10, 20, 310, 80), &options));
  expect_rect(ta_tiling_find_node_const(&tree, leaf_a)->rect,
    ta_rect(10, 20, 150, 80), "horizontal gap first");
  expect_rect(ta_tiling_find_node_const(&tree, leaf_b)->rect,
    ta_rect(170, 20, 150, 80), "horizontal gap second");

  options.gap = 0;
  options.minimum_pane_size = 0;
  options.minimum_fraction = 0.0f;
  assert(ta_tiling_layout(&tree, ta_rect(10, 20, 301, 80), &options));
  expect_rect(ta_tiling_find_node_const(&tree, leaf_a)->rect,
    ta_rect(10, 20, 151, 80), "horizontal odd first");
  expect_rect(ta_tiling_find_node_const(&tree, leaf_b)->rect,
    ta_rect(161, 20, 150, 80), "horizontal odd second");

  assert(ta_tiling_set_split_fraction(&tree, root_id, 0.25f));
  assert(ta_tiling_find_node_const(&tree, root_id)->split_fraction == 0.25f);
  assert(ta_tiling_layout(&tree, ta_rect(0, 0, 400, 100), NULL));
  expect_rect(ta_tiling_find_node_const(&tree, leaf_a)->rect,
    ta_rect(0, 0, 100, 100), "fraction quarter first");
  expect_rect(ta_tiling_find_node_const(&tree, leaf_b)->rect,
    ta_rect(100, 0, 300, 100), "fraction quarter second");

  /* Stored fractions are clamped only for layout unless the clamped setter
  ** is used. */
  assert(ta_tiling_set_split_fraction(&tree, root_id, 0.01f));
  options.minimum_fraction = 0.2f;
  options.gap = 0;
  options.minimum_pane_size = 0;
  assert(ta_tiling_layout(&tree, ta_rect(0, 0, 400, 100), &options));
  expect_rect(ta_tiling_find_node_const(&tree, leaf_a)->rect,
    ta_rect(0, 0, 80, 100), "min fraction low first");
  expect_rect(ta_tiling_find_node_const(&tree, leaf_b)->rect,
    ta_rect(80, 0, 320, 100), "min fraction low second");
  assert(ta_tiling_find_node_const(&tree, root_id)->split_fraction == 0.01f);
  assert(ta_tiling_set_split_fraction(&tree, root_id, 0.99f));
  assert(ta_tiling_layout(&tree, ta_rect(0, 0, 400, 100), &options));
  expect_rect(ta_tiling_find_node_const(&tree, leaf_a)->rect,
    ta_rect(0, 0, 320, 100), "min fraction high first");
  expect_rect(ta_tiling_find_node_const(&tree, leaf_b)->rect,
    ta_rect(320, 0, 80, 100), "min fraction high second");
  options.minimum_fraction = 0.5f;
  assert(ta_tiling_layout(&tree, ta_rect(0, 0, 400, 100), &options));
  expect_rect(ta_tiling_find_node_const(&tree, leaf_a)->rect,
    ta_rect(0, 0, 200, 100), "min fraction half first");
  expect_rect(ta_tiling_find_node_const(&tree, leaf_b)->rect,
    ta_rect(200, 0, 200, 100), "min fraction half second");

  assert(ta_tiling_set_split_fraction_clamped(&tree, root_id, 0.01f, 0.25f));
  assert(almost_equal(ta_tiling_find_node_const(&tree, root_id)->split_fraction,
    0.25f, 0.0001f));
  assert(ta_tiling_set_split_fraction_clamped(&tree, root_id, 0.99f, 0.25f));
  assert(almost_equal(ta_tiling_find_node_const(&tree, root_id)->split_fraction,
    0.75f, 0.0001f));
  assert(!ta_tiling_set_split_fraction(&tree, leaf_a, 0.5f));
  assert(!ta_tiling_set_split_fraction(&tree, 999, 0.5f));
  assert(!ta_tiling_set_split_fraction_clamped(&tree, leaf_a, 0.5f, 0.1f));
  assert(ta_tiling_set_split_fraction(&tree, root_id, NAN));
  assert(ta_tiling_find_node_const(&tree, root_id)->split_fraction == 0.5f);

  /* Pixel pane minimums clamp each side and degrade to equal halves when
  ** both cannot fit. */
  memset(&options, 0, sizeof(options));
  options.minimum_fraction = 0.0f;
  options.gap = 0;
  options.minimum_pane_size = 30;
  assert(ta_tiling_set_split_fraction(&tree, root_id, 0.05f));
  assert(ta_tiling_layout(&tree, ta_rect(0, 0, 100, 100), &options));
  expect_rect(ta_tiling_find_node_const(&tree, leaf_a)->rect,
    ta_rect(0, 0, 30, 100), "min pane low first");
  expect_rect(ta_tiling_find_node_const(&tree, leaf_b)->rect,
    ta_rect(30, 0, 70, 100), "min pane low second");
  assert(ta_tiling_set_split_fraction(&tree, root_id, 0.95f));
  assert(ta_tiling_layout(&tree, ta_rect(0, 0, 100, 100), &options));
  expect_rect(ta_tiling_find_node_const(&tree, leaf_a)->rect,
    ta_rect(0, 0, 70, 100), "min pane high first");
  expect_rect(ta_tiling_find_node_const(&tree, leaf_b)->rect,
    ta_rect(70, 0, 30, 100), "min pane high second");
  options.minimum_pane_size = 60;
  assert(ta_tiling_layout(&tree, ta_rect(0, 0, 100, 100), &options));
  expect_rect(ta_tiling_find_node_const(&tree, leaf_a)->rect,
    ta_rect(0, 0, 50, 100), "min pane degrade first");
  expect_rect(ta_tiling_find_node_const(&tree, leaf_b)->rect,
    ta_rect(50, 0, 50, 100), "min pane degrade second");

  /* A gap larger than the bounds does not push children outside the root. */
  memset(&options, 0, sizeof(options));
  options.minimum_fraction = 0.5f;
  options.gap = 500;
  assert(ta_tiling_layout(&tree, ta_rect(5, 6, 10, 20), &options));
  expect_rect(ta_tiling_find_node_const(&tree, leaf_a)->rect,
    ta_rect(5, 6, 0, 20), "giant gap first");
  expect_rect(ta_tiling_find_node_const(&tree, leaf_b)->rect,
    ta_rect(15, 6, 0, 20), "giant gap second");
  assert(ta_tiling_layout(&tree, ta_rect(0, 0, -5, -10), NULL));
  expect_rect(ta_tiling_root_node(&tree)->rect, ta_rect(0, 0, 0, 0),
    "negative root extent");

  /* Vertical split: stacked top to bottom. */
  {
    ta_TilingNode vertical_storage[8];
    ta_TilingTree vertical_tree;
    uint32_t top_leaf;
    uint32_t bottom_leaf;
    ta_TilingPanel top_panel = make_panel(3, 30, 1, 2);
    ta_TilingPanel bottom_panel = make_panel(4, 40, 3, 4);

    assert(ta_tiling_init(&vertical_tree, vertical_storage, 8));
    top_leaf = ta_tiling_create_root(&vertical_tree, &top_panel);
    bottom_leaf = ta_tiling_split_leaf(&vertical_tree, top_leaf,
      TA_TILING_SPLIT_VERTICAL, 0.25f, &bottom_panel);
    assert(top_leaf && bottom_leaf);
    assert(ta_tiling_root_node(&vertical_tree)->split_direction ==
      TA_TILING_SPLIT_VERTICAL);
    assert(ta_tiling_layout(&vertical_tree, ta_rect(20, 30, 100, 400),
      NULL));
    expect_rect(ta_tiling_find_node_const(&vertical_tree, top_leaf)->rect,
      ta_rect(20, 30, 100, 100), "vertical first");
    expect_rect(ta_tiling_find_node_const(&vertical_tree, bottom_leaf)->rect,
      ta_rect(20, 130, 100, 300), "vertical second");
    assert(ta_tiling_set_split_fraction(&vertical_tree,
      ta_tiling_root_node(&vertical_tree)->id, 0.5f));
    assert(ta_tiling_layout(&vertical_tree, ta_rect(5, 7, 60, 101),
      NULL));
    expect_rect(ta_tiling_find_node_const(&vertical_tree, top_leaf)->rect,
      ta_rect(5, 7, 60, 51), "vertical odd first");
    expect_rect(ta_tiling_find_node_const(&vertical_tree, bottom_leaf)->rect,
      ta_rect(5, 58, 60, 50), "vertical odd second");
  }
}

/*============================================================================
** nested splits, removal and collapsing
**============================================================================*/

static void test_nested_split_remove_collapse(void)
{
  ta_TilingNode storage[16];
  ta_TilingTree tree;
  ta_TilingPanel panel_a = make_panel(1, 100, 10, 1000);
  ta_TilingPanel panel_b = make_panel(2, 200, 20, 2000);
  ta_TilingPanel panel_c = make_panel(3, 300, 30, 3000);
  ta_TilingPanel replacement = make_panel(9, 999, 90, 9000);
  uint32_t leaf_a;
  uint32_t leaf_b;
  uint32_t leaf_c;
  uint32_t split_outer;
  uint32_t split_inner;
  const ta_TilingNode *node;
  ta_TilingLayoutOptions options;

  assert(ta_tiling_init(&tree, storage, 16));
  leaf_a = ta_tiling_create_root(&tree, &panel_a);
  leaf_b = ta_tiling_split_leaf(&tree, leaf_a, TA_TILING_SPLIT_HORIZONTAL,
    0.5f, &panel_b);
  split_outer = ta_tiling_root_node(&tree)->id;
  leaf_c = ta_tiling_split_leaf(&tree, leaf_a, TA_TILING_SPLIT_VERTICAL,
    0.25f, &panel_c);
  assert(leaf_a && leaf_b && leaf_c && split_outer);
  node = ta_tiling_find_node_const(&tree, leaf_a);
  assert(node && node->parent >= 0);
  split_inner = tree.nodes[node->parent].id;
  assert(split_inner != split_outer);
  assert(ta_tiling_root_node(&tree)->id == split_outer);
  assert(ta_tiling_node_count(&tree) == 5);
  assert(ta_tiling_leaf_count(&tree) == 3);
  assert(ta_tiling_find_node_const(&tree, split_inner)->kind ==
    TA_TILING_NODE_SPLIT);
  assert(ta_tiling_find_node_const(&tree, split_inner)->split_direction ==
    TA_TILING_SPLIT_VERTICAL);

  memset(&options, 0, sizeof(options));
  options.minimum_fraction = 0.1f;
  assert(ta_tiling_layout(&tree, ta_rect(0, 0, 400, 300), &options));
  expect_rect(ta_tiling_find_node_const(&tree, leaf_a)->rect,
    ta_rect(0, 0, 200, 75), "nested leaf a");
  expect_rect(ta_tiling_find_node_const(&tree, leaf_c)->rect,
    ta_rect(0, 75, 200, 225), "nested leaf c");
  expect_rect(ta_tiling_find_node_const(&tree, leaf_b)->rect,
    ta_rect(200, 0, 200, 300), "nested leaf b");

  /* Visual leaf iteration and lookup. */
  assert(ta_tiling_leaf_at(&tree, 0) ==
    ta_tiling_find_node_const(&tree, leaf_a));
  assert(ta_tiling_leaf_at(&tree, 1) ==
    ta_tiling_find_node_const(&tree, leaf_c));
  assert(ta_tiling_leaf_at(&tree, 2) ==
    ta_tiling_find_node_const(&tree, leaf_b));
  assert(ta_tiling_leaf_at(&tree, 3) == NULL);
  assert(ta_tiling_leaf_node_index(&tree, -1) == TA_TILING_NODE_NONE);
  assert(ta_tiling_leaf_node_index(&tree, 3) == TA_TILING_NODE_NONE);
  assert(ta_tiling_leaf_node_index(&tree, 1) ==
    ta_tiling_find_node_index(&tree, leaf_c));
  assert(ta_tiling_node_at(&tree, 0) != NULL);
  assert(ta_tiling_node_at(&tree, -1) == NULL);
  assert(ta_tiling_node_at(&tree, tree.node_count) == NULL);

  /* Replacing panel metadata affects only leaves. */
  assert(ta_tiling_replace_panel(&tree, leaf_a, &replacement));
  node = ta_tiling_find_node_const(&tree, leaf_a);
  assert(node->panel.panel_type == 9 && node->panel.panel_id == 999);
  assert(node->panel.user_data == 90 && node->panel.user_handle == 9000);
  assert(!ta_tiling_replace_panel(&tree, split_outer, &replacement));
  assert(!ta_tiling_replace_panel(&tree, 12345, &replacement));
  assert(ta_tiling_replace_panel(&tree, leaf_b, NULL));
  assert(ta_tiling_find_node_const(&tree, leaf_b)->panel.panel_id == 0);

  /* Removing a leaf collapses its parent split and promotes the sibling. */
  assert(ta_tiling_remove_node(&tree, leaf_c));
  assert(ta_tiling_find_node_const(&tree, leaf_c) == NULL);
  assert(ta_tiling_find_node_const(&tree, split_inner) == NULL);
  assert(ta_tiling_node_count(&tree) == 3);
  assert(ta_tiling_leaf_count(&tree) == 2);
  assert(ta_tiling_find_node_const(&tree, leaf_a)->parent ==
    ta_tiling_find_node_index(&tree, split_outer));
  assert(ta_tiling_root_node(&tree)->id == split_outer);
  assert(ta_tiling_layout(&tree, ta_rect(0, 0, 400, 300), &options));
  expect_rect(ta_tiling_find_node_const(&tree, leaf_a)->rect,
    ta_rect(0, 0, 200, 300), "collapsed leaf a");
  expect_rect(ta_tiling_find_node_const(&tree, leaf_b)->rect,
    ta_rect(200, 0, 200, 300), "collapsed leaf b");
  assert(ta_tiling_leaf_at(&tree, 0)->id == leaf_a);
  assert(ta_tiling_leaf_at(&tree, 1)->id == leaf_b);

  /* Removing the second leaf collapses the root split to the remaining leaf. */
  assert(ta_tiling_remove_node(&tree, leaf_b));
  assert(ta_tiling_node_count(&tree) == 1);
  assert(ta_tiling_leaf_count(&tree) == 1);
  assert(ta_tiling_root_node(&tree)->id == leaf_a);
  assert(ta_tiling_root_node(&tree)->kind == TA_TILING_NODE_LEAF);
  assert(ta_tiling_root_node(&tree)->parent == TA_TILING_NODE_NONE);
  assert(ta_tiling_layout(&tree, ta_rect(12, 34, 100, 80), NULL));
  expect_rect(ta_tiling_find_node_const(&tree, leaf_a)->rect,
    ta_rect(12, 34, 100, 80), "promoted root leaf");
  assert(!ta_tiling_remove_node(&tree, leaf_b));

  /* Removing the last leaf empties the tree. */
  assert(ta_tiling_remove_node(&tree, leaf_a));
  assert(ta_tiling_node_count(&tree) == 0);
  assert(ta_tiling_leaf_count(&tree) == 0);
  assert(ta_tiling_root_node(&tree) == NULL);
  assert(ta_tiling_leaf_at(&tree, 0) == NULL);
  assert(ta_tiling_layout(&tree, ta_rect(0, 0, 10, 10), NULL));
  assert(!ta_tiling_remove_node(&tree, leaf_a));

  /* Removing a split node removes its whole subtree; the sibling of the
  ** removed subtree replaces the parent split. */
  ta_tiling_reset(&tree);
  leaf_a = ta_tiling_create_root(&tree, &panel_a);
  leaf_b = ta_tiling_split_leaf(&tree, leaf_a, TA_TILING_SPLIT_HORIZONTAL,
    0.5f, &panel_b);
  leaf_c = ta_tiling_split_leaf(&tree, leaf_b, TA_TILING_SPLIT_VERTICAL,
    0.5f, &panel_c);
  assert(leaf_a && leaf_b && leaf_c);
  {
    int split_index = ta_tiling_find_node_index(&tree,
      ta_tiling_find_node_const(&tree, leaf_b)->parent >= 0
        ? tree.nodes[ta_tiling_find_node_const(&tree, leaf_b)->parent].id
        : ta_tiling_root_node(&tree)->id);
    uint32_t subtree_split_id = tree.nodes[split_index].id;
    assert(ta_tiling_remove_node(&tree, subtree_split_id));
    assert(ta_tiling_node_count(&tree) == 1);
    assert(ta_tiling_root_node(&tree)->id == leaf_a);
    assert(ta_tiling_find_node_const(&tree, leaf_b) == NULL);
    assert(ta_tiling_find_node_const(&tree, leaf_c) == NULL);
  }

  /* Removing the root split clears the tree. */
  ta_tiling_reset(&tree);
  leaf_a = ta_tiling_create_root(&tree, &panel_a);
  leaf_b = ta_tiling_split_leaf(&tree, leaf_a, TA_TILING_SPLIT_HORIZONTAL,
    0.5f, &panel_b);
  assert(leaf_b);
  split_outer = ta_tiling_root_node(&tree)->id;
  assert(ta_tiling_remove_node(&tree, split_outer));
  assert(ta_tiling_node_count(&tree) == 0);
  assert(ta_tiling_root_node(&tree) == NULL);

  /* Capacity failure leaves the tree unchanged. */
  {
    ta_TilingNode small_storage[3];
    ta_TilingTree small_tree;
    uint32_t small_a;
    uint32_t small_b;
    assert(ta_tiling_init(&small_tree, small_storage, 3));
    small_a = ta_tiling_create_root(&small_tree, &panel_a);
    small_b = ta_tiling_split_leaf(&small_tree, small_a,
      TA_TILING_SPLIT_HORIZONTAL, 0.5f, &panel_b);
    assert(small_a && small_b);
    assert(small_tree.node_count == 3);
    assert(ta_tiling_split_leaf(&small_tree, small_a,
      TA_TILING_SPLIT_HORIZONTAL, 0.5f, &panel_c) == 0);
    assert(small_tree.node_count == 3);
    assert(ta_tiling_leaf_count(&small_tree) == 2);
  }
}

/*============================================================================
** serialization
**============================================================================*/

static void expect_trees_equal(const ta_TilingTree *first,
  const ta_TilingTree *second)
{
  int node_index;
  int leaf_index;
  assert(first->node_count == second->node_count);
  assert(ta_tiling_leaf_count(first) == ta_tiling_leaf_count(second));
  assert(ta_tiling_root_node(first)->id == ta_tiling_root_node(second)->id);
  for (node_index = 0; node_index < first->node_count; node_index++) {
    const ta_TilingNode *first_node = &first->nodes[node_index];
    const ta_TilingNode *second_node = &second->nodes[node_index];
    assert(first_node->id == second_node->id);
    assert(first_node->kind == second_node->kind);
    assert(first_node->split_direction == second_node->split_direction);
    assert(first_node->split_fraction == second_node->split_fraction);
    assert(first_node->parent == second_node->parent);
    assert(first_node->first_child == second_node->first_child);
    assert(first_node->last_child == second_node->last_child);
    assert(first_node->next_sibling == second_node->next_sibling);
    assert(first_node->previous_sibling == second_node->previous_sibling);
    assert(first_node->panel.panel_type == second_node->panel.panel_type);
    assert(first_node->panel.panel_id == second_node->panel.panel_id);
    assert(first_node->panel.user_data == second_node->panel.user_data);
    assert(first_node->panel.user_handle == second_node->panel.user_handle);
  }
  for (leaf_index = 0; leaf_index < ta_tiling_leaf_count(first);
      leaf_index++) {
    const ta_TilingNode *first_leaf = ta_tiling_leaf_at(first, leaf_index);
    const ta_TilingNode *second_leaf = ta_tiling_leaf_at(second, leaf_index);
    assert(first_leaf && second_leaf);
    assert(first_leaf->id == second_leaf->id);
    assert(first_leaf->panel.panel_type == second_leaf->panel.panel_type);
    assert(first_leaf->panel.panel_id == second_leaf->panel.panel_id);
    assert(first_leaf->panel.user_data == second_leaf->panel.user_data);
    assert(first_leaf->panel.user_handle == second_leaf->panel.user_handle);
  }
}

static void expect_layouts_equal(const ta_TilingTree *first,
  const ta_TilingTree *second)
{
  int leaf_index;
  for (leaf_index = 0; leaf_index < ta_tiling_leaf_count(first);
      leaf_index++) {
    const ta_TilingNode *first_leaf = ta_tiling_leaf_at(first, leaf_index);
    const ta_TilingNode *second_leaf = ta_tiling_leaf_at(second, leaf_index);
    assert(first_leaf && second_leaf);
    expect_rect(second_leaf->rect, first_leaf->rect,
      "serialized layout rect");
  }
}

static void expect_deserialize_rejected(ta_TilingTree *target,
  const unsigned char *buffer, size_t length, uint32_t kept_id,
  int kept_count, const char *what)
{
  int rejected = !ta_tiling_deserialize(target, buffer, length);
  if (!rejected) { printf("tiling_test: corrupt accepted: %s\n", what); }
  assert(rejected);
  assert(target->node_count == kept_count);
  assert(ta_tiling_find_node_const(target, kept_id) != NULL);
  assert(ta_tiling_leaf_count(target) == 1);
}

static void test_serialization_roundtrip_and_rejection(void)
{
  ta_TilingNode storage[16];
  ta_TilingTree tree;
  ta_TilingNode loaded_storage[16];
  ta_TilingTree loaded;
  ta_TilingNode target_storage[16];
  ta_TilingTree target;
  ta_TilingPanel panel_a = make_panel(0x01020304u, 0x11111111u,
    0x1122334455667788ULL, 0xFEDCBA9876543210ULL);
  ta_TilingPanel panel_b = make_panel(0x05060708u, 0x22222222u,
    0x0102030405060708ULL, 0x8877665544332211ULL);
  ta_TilingPanel panel_c = make_panel(0x090A0B0Cu, 0x33333333u,
    0xDEADBEEFCAFEBABEULL, 0x0123456789ABCDEFULL);
  ta_TilingPanel kept_panel = make_panel(7, 77, 700, 7000);
  ta_TilingLayoutOptions options;
  unsigned char buffer[1024];
  unsigned char work[1024];
  unsigned char trailing[1025];
  size_t serialized_size;
  size_t written = 999;
  uint32_t leaf_a;
  uint32_t leaf_b;
  uint32_t leaf_c;
  uint32_t root_id;
  uint32_t kept_id;
  int root_index;
  int split_index;

  assert(ta_tiling_init(&tree, storage, 16));
  leaf_a = ta_tiling_create_root(&tree, &panel_a);
  leaf_b = ta_tiling_split_leaf(&tree, leaf_a, TA_TILING_SPLIT_HORIZONTAL,
    0.4f, &panel_b);
  root_id = ta_tiling_root_node(&tree)->id;
  leaf_c = ta_tiling_split_leaf(&tree, leaf_a, TA_TILING_SPLIT_VERTICAL,
    0.3f, &panel_c);
  assert(leaf_a && leaf_b && leaf_c && root_id);
  assert(ta_tiling_set_split_fraction(&tree, root_id, 0.625f));
  memset(&options, 0, sizeof(options));
  options.minimum_fraction = 0.1f;
  options.gap = 4;
  assert(ta_tiling_layout(&tree, ta_rect(10, 20, 400, 300), &options));

  serialized_size = ta_tiling_serialized_size(&tree);
  assert(serialized_size == TA_TILING_SERIAL_HEADER_SIZE +
    (size_t) tree.node_count * (TA_TILING_SERIAL_NODE_STRUCT_SIZE +
      TA_TILING_SERIAL_NODE_METADATA_SIZE));
  assert(!ta_tiling_serialize(&tree, NULL, sizeof(buffer), &written));
  assert(written == 0);
  assert(!ta_tiling_serialize(&tree, buffer, serialized_size - 1, &written));
  assert(written == 0);
  assert(ta_tiling_serialize(&tree, buffer, sizeof(buffer), &written));
  assert(written == serialized_size);
  assert(buffer[0] == 0x54 && buffer[1] == 0x54 &&
    buffer[2] == 0x4Cu && buffer[3] == 0x47u);
  assert(buffer[4] == TA_TILING_SERIAL_VERSION && buffer[5] == 0);
  assert(buffer[6] == TA_TILING_SERIAL_HEADER_SIZE && buffer[7] == 0);
  assert(read_u32_le_for_test(buffer + 8) == (uint32_t) tree.node_count);
  assert(read_u32_le_for_test(buffer + 12) == 3);
  assert(read_u32_le_for_test(buffer + 16) ==
    (uint32_t) ta_tiling_find_node_index(&tree, root_id));
  assert(read_u32_le_for_test(buffer + 20) ==
    (uint32_t) ((size_t) tree.node_count * 56u));
  assert(read_u32_le_for_test(buffer + 24) == 0);
  assert(read_u32_le_for_test(buffer + 28) ==
    checksum_for_test(buffer, serialized_size));

  assert(ta_tiling_init(&loaded, loaded_storage, 16));
  assert(ta_tiling_deserialize(&loaded, buffer, serialized_size));
  expect_trees_equal(&tree, &loaded);
  assert(ta_tiling_layout(&loaded, ta_rect(10, 20, 400, 300), &options));
  expect_layouts_equal(&tree, &loaded);
  {
    uint32_t new_leaf = ta_tiling_split_leaf(&loaded, leaf_b,
      TA_TILING_SPLIT_HORIZONTAL, 0.5f, &kept_panel);
    assert(new_leaf != 0);
    assert(ta_tiling_find_node_const(&loaded, new_leaf) != NULL);
    assert(ta_tiling_find_node_const(&loaded, leaf_a) != NULL);
    assert(ta_tiling_find_node_const(&loaded, leaf_b) != NULL);
    assert(ta_tiling_find_node_const(&loaded, leaf_c) != NULL);
  }

  /* Empty layout roundtrip clears an existing tree. */
  ta_tiling_reset(&tree);
  serialized_size = ta_tiling_serialized_size(&tree);
  assert(serialized_size == TA_TILING_SERIAL_HEADER_SIZE);
  assert(ta_tiling_serialize(&tree, buffer, sizeof(buffer), &written));
  assert(written == TA_TILING_SERIAL_HEADER_SIZE);
  assert(ta_tiling_deserialize(&loaded, buffer, serialized_size));
  assert(loaded.node_count == 0);
  assert(ta_tiling_root_node(&loaded) == NULL);
  assert(ta_tiling_leaf_count(&loaded) == 0);

  /* Insufficient capacity is rejected and leaves the target untouched. */
  assert(ta_tiling_init(&target, target_storage, 16));
  kept_id = ta_tiling_create_root(&target, &kept_panel);
  {
    ta_TilingNode tiny_storage[2];
    ta_TilingTree tiny;
    uint32_t tiny_root;
    ta_TilingNode full_storage[16];
    ta_TilingTree full;
    assert(ta_tiling_init(&full, full_storage, 16));
    tiny_root = ta_tiling_create_root(&full, &panel_a);
    assert(ta_tiling_split_leaf(&full, tiny_root,
      TA_TILING_SPLIT_HORIZONTAL, 0.5f, &panel_b) != 0);
    assert(ta_tiling_split_leaf(&full, tiny_root,
      TA_TILING_SPLIT_VERTICAL, 0.5f, &panel_c) != 0);
    assert(ta_tiling_serialize(&full, buffer, sizeof(buffer), &written));
    assert(ta_tiling_init(&tiny, tiny_storage, 2));
    assert(!ta_tiling_deserialize(&tiny, buffer, written));
    assert(ta_tiling_deserialize(&target, buffer, written));
    assert(target.node_count == 5);
    assert(ta_tiling_leaf_count(&target) == 3);
    /* Restore the small kept target for the corruption checks. */
    ta_tiling_reset(&target);
    kept_id = ta_tiling_create_root(&target, &kept_panel);
  }

  /* Re-serialize the full tree for mutation tests. */
  assert(ta_tiling_init(&tree, storage, 16));
  leaf_a = ta_tiling_create_root(&tree, &panel_a);
  leaf_b = ta_tiling_split_leaf(&tree, leaf_a, TA_TILING_SPLIT_HORIZONTAL,
    0.4f, &panel_b);
  root_id = ta_tiling_root_node(&tree)->id;
  leaf_c = ta_tiling_split_leaf(&tree, leaf_a, TA_TILING_SPLIT_VERTICAL,
    0.3f, &panel_c);
  assert(leaf_a && leaf_b && leaf_c);
  assert(ta_tiling_set_split_fraction(&tree, root_id, 0.625f));
  assert(ta_tiling_serialize(&tree, buffer, sizeof(buffer), &written));
  serialized_size = written;
  root_index = ta_tiling_find_node_index(&tree, root_id);
  split_index = ta_tiling_find_node_index(&tree, root_id);
  assert(root_index >= 0 && split_index >= 0);

  memcpy(work, buffer, serialized_size);
  work[0] ^= 0x01u;
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "bad magic");

  memcpy(work, buffer, serialized_size);
  work[4] = 2;
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "bad version");

  memcpy(work, buffer, serialized_size);
  work[6] = 33;
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "bad header size");

  memcpy(work, buffer, serialized_size);
  write_u32_le_for_test(work + 24, 1);
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "reserved header field");

  memcpy(work, buffer, serialized_size);
  work[serialized_size - 1] ^= 0x01u;
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "payload checksum");

  memcpy(work, buffer, serialized_size);
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size - 1, kept_id,
    1, "truncated");

  memcpy(trailing, buffer, serialized_size);
  trailing[serialized_size] = 0;
  expect_deserialize_rejected(&target, trailing, serialized_size + 1,
    kept_id, 1, "trailing byte");

  memcpy(work, buffer, serialized_size);
  write_u32_le_for_test(work + 20,
    read_u32_le_for_test(work + 20) + 4u);
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "payload size mismatch");

  memcpy(work, buffer, serialized_size);
  write_u32_le_for_test(work + 12,
    read_u32_le_for_test(work + 12) + 1u);
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "leaf count mismatch");

  memcpy(work, buffer, serialized_size);
  write_u32_le_for_test(work + 8,
    read_u32_le_for_test(work + 8) + 1u);
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "node count mismatch");

  memcpy(work, buffer, serialized_size);
  serialized_record(work, (uint32_t) split_index)[4] = 3;
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "invalid node kind");

  memcpy(work, buffer, serialized_size);
  serialized_record(work, (uint32_t) split_index)[5] = 2;
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "invalid split direction");

  memcpy(work, buffer, serialized_size);
  write_u32_le_for_test(serialized_record(work, 1),
    read_u32_le_for_test(serialized_record(work, 0)));
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "duplicate node id");

  memcpy(work, buffer, serialized_size);
  write_u32_le_for_test(serialized_record(work, (uint32_t) root_index) + 12,
    root_index == 0 ? 1u : 0u);
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "root has parent");

  memcpy(work, buffer, serialized_size);
  write_u32_le_for_test(serialized_record(work, (uint32_t) split_index) + 16,
    0xFFFFFFFFu);
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "split missing first child");

  memcpy(work, buffer, serialized_size);
  write_u32_le_for_test(serialized_record(work, (uint32_t) split_index) + 8,
    0x7FC00000u);
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "nan split fraction");

  memcpy(work, buffer, serialized_size);
  serialized_record(work, 0)[5] = 1;
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "leaf direction");

  memcpy(work, buffer, serialized_size);
  write_u32_le_for_test(serialized_record(work, 1) + 28, 2);
  fix_checksum_for_test(work, serialized_size);
  expect_deserialize_rejected(&target, work, serialized_size, kept_id, 1,
    "sibling mismatch");

  /* Valid local links but a disconnected split cycle must still be rejected. */
  {
    unsigned char cycle[TA_TILING_SERIAL_HEADER_SIZE + 5u * 56u];
    memset(cycle, 0, sizeof(cycle));
    write_u32_le_for_test(cycle + 0, TA_TILING_SERIAL_MAGIC);
    write_u16_le_for_test(cycle + 4, TA_TILING_SERIAL_VERSION);
    write_u16_le_for_test(cycle + 6, TA_TILING_SERIAL_HEADER_SIZE);
    write_u32_le_for_test(cycle + 8, 5);
    write_u32_le_for_test(cycle + 12, 3);
    write_u32_le_for_test(cycle + 16, 0);
    write_u32_le_for_test(cycle + 20, 5u * 56u);
    write_u32_le_for_test(cycle + 24, 0);
    write_serialized_node(cycle, 0, 10, TA_TILING_NODE_LEAF, 0, 0.0f,
      0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu);
    write_serialized_node(cycle, 1, 11, TA_TILING_NODE_SPLIT, 0, 0.5f,
      2, 2, 3, 4, 0xFFFFFFFFu);
    write_serialized_node(cycle, 2, 12, TA_TILING_NODE_SPLIT, 1, 0.25f,
      1, 1, 4, 3, 0xFFFFFFFFu);
    write_serialized_node(cycle, 3, 13, TA_TILING_NODE_LEAF, 0, 0.0f,
      1, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 2);
    write_serialized_node(cycle, 4, 14, TA_TILING_NODE_LEAF, 0, 0.0f,
      2, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 1);
    fix_checksum_for_test(cycle, sizeof(cycle));
    expect_deserialize_rejected(&target, cycle, sizeof(cycle), kept_id, 1,
      "disconnected cycle");
  }

  assert(ta_tiling_deserialize(&target, buffer, serialized_size));
  assert(target.node_count == 5);
}

/*============================================================================
** resize math
**============================================================================*/

static void test_resize_math(void)
{
  float fraction;
  assert(ta_tiling_normalize_fraction(NAN) == 0.5f);
  assert(ta_tiling_normalize_fraction(-1.0f) == 0.0f);
  assert(ta_tiling_normalize_fraction(2.0f) == 1.0f);
  assert(ta_tiling_normalize_fraction(0.25f) == 0.25f);

  assert(almost_equal(ta_tiling_clamp_fraction(0.01f, 0.2f), 0.2f, 0.0001f));
  assert(almost_equal(ta_tiling_clamp_fraction(0.99f, 0.2f), 0.8f, 0.0001f));
  assert(almost_equal(ta_tiling_clamp_fraction(0.2f, 0.9f), 0.5f, 0.0001f));
  assert(almost_equal(ta_tiling_clamp_fraction(NAN, 0.2f), 0.5f, 0.0001f));

  assert(almost_equal(ta_tiling_clamp_split_size(10.0f, 400.0f, 0.0f,
    50.0f, 50.0f), 50.0f, 0.001f));
  assert(almost_equal(ta_tiling_clamp_split_size(500.0f, 400.0f, 0.0f,
    50.0f, 50.0f), 350.0f, 0.001f));
  assert(almost_equal(ta_tiling_clamp_split_size(200.0f, 400.0f, 8.0f,
    50.0f, 50.0f), 200.0f, 0.001f));
  assert(almost_equal(ta_tiling_clamp_split_size(500.0f, 400.0f, 8.0f,
    50.0f, 50.0f), 342.0f, 0.001f));
  assert(almost_equal(ta_tiling_clamp_split_size(NAN, 400.0f, 0.0f,
    50.0f, 50.0f), 50.0f, 0.001f));
  assert(almost_equal(ta_tiling_clamp_split_size(10.0f, 200.0f, 0.0f,
    120.0f, 180.0f), 80.0f, 0.001f));
  assert(ta_tiling_clamp_split_size(10.0f, 0.0f, 0.0f, 10.0f, 10.0f) ==
    0.0f);
  assert(ta_tiling_clamp_split_size(10.0f, 20.0f, 30.0f, 10.0f, 10.0f) ==
    0.0f);

  fraction = ta_tiling_drag_split_fraction(0.5f, 100.0f, 140.0f, 400.0f,
    0.0f, 50.0f, 50.0f);
  assert(almost_equal(fraction, 0.6f, 0.0001f));
  fraction = ta_tiling_drag_split_fraction(0.5f, 100.0f, -1000.0f, 400.0f,
    0.0f, 50.0f, 50.0f);
  assert(almost_equal(fraction, 0.125f, 0.0001f));
  fraction = ta_tiling_drag_split_fraction(0.5f, 100.0f, 1000.0f, 400.0f,
    0.0f, 50.0f, 50.0f);
  assert(almost_equal(fraction, 0.875f, 0.0001f));
  fraction = ta_tiling_drag_split_fraction(0.5f, 100.0f, 2000.0f, 400.0f,
    8.0f, 80.0f, 40.0f);
  assert(almost_equal(fraction, 352.0f / 392.0f, 0.0001f));
  fraction = ta_tiling_drag_split_fraction(0.25f, 0.0f, 0.0f, 0.0f,
    0.0f, 50.0f, 50.0f);
  assert(almost_equal(fraction, 0.25f, 0.0001f));
  fraction = ta_tiling_drag_split_fraction(NAN, 0.0f, 10.0f, 400.0f,
    0.0f, 50.0f, 50.0f);
  assert(isfinite(fraction) && fraction >= 0.0f && fraction <= 1.0f);
}

/*============================================================================
** allocation behavior
**============================================================================*/

static void test_zero_allocation(void)
{
  ta_MemoryCounters counters;
  ta_TilingNode storage[16];
  ta_TilingNode loaded_storage[16];
  ta_TilingTree tree;
  ta_TilingTree loaded;
  ta_TilingPanel panel_a = make_panel(1, 1, 11, 111);
  ta_TilingPanel panel_b = make_panel(2, 2, 22, 222);
  ta_TilingPanel panel_c = make_panel(3, 3, 33, 333);
  ta_TilingLayoutOptions options;
  unsigned char buffer[1024];
  size_t written = 0;
  uint32_t leaf_a;
  uint32_t leaf_b;
  uint32_t leaf_c;
  uint32_t split_id;
  int visited = 0;

  memset(&options, 0, sizeof(options));
  options.minimum_fraction = 0.1f;
  options.gap = 4;
  options.minimum_pane_size = 16;
  ta_memory_counters_reset(&counters);
  ta_memory_frame_begin();

  assert(ta_tiling_init(&tree, storage, 16));
  assert(ta_tiling_init(&loaded, loaded_storage, 16));
  leaf_a = ta_tiling_create_root(&tree, &panel_a);
  leaf_b = ta_tiling_split_leaf(&tree, leaf_a, TA_TILING_SPLIT_HORIZONTAL,
    0.5f, &panel_b);
  split_id = ta_tiling_root_node(&tree)->id;
  leaf_c = ta_tiling_split_leaf(&tree, leaf_a, TA_TILING_SPLIT_VERTICAL,
    0.25f, &panel_c);
  assert(leaf_a && leaf_b && leaf_c);
  assert(ta_tiling_layout(&tree, ta_rect(0, 0, 400, 300), &options));
  assert(ta_tiling_visit_leaves(&tree, ta_rect(0, 0, 400, 300), &options,
    visit_count_callback, &visited));
  assert(visited == 3);
  assert(ta_tiling_replace_panel(&tree, leaf_b, &panel_a));
  assert(ta_tiling_set_split_fraction_clamped(&tree, split_id, 0.9f, 0.2f));
  assert(ta_tiling_serialize(&tree, buffer, sizeof(buffer), &written));
  assert(ta_tiling_deserialize(&loaded, buffer, written));
  assert(ta_tiling_layout(&loaded, ta_rect(0, 0, 400, 300), &options));
  assert(ta_tiling_remove_node(&tree, leaf_c));
  assert(almost_equal(ta_tiling_drag_split_fraction(0.5f, 0.0f, 15.0f,
    400.0f, 4.0f, 24.0f, 24.0f), 213.0f / 396.0f, 0.001f));

  assert(ta_memory_frame_allocs() == 0);
  assert(ta_memory_frame_frees() == 0);
  assert(ta_memory_total_allocs() == 0);
  assert(ta_memory_total_bytes() == 0);
  printf("tiling test: zero allocation ok\n");
}

/*============================================================================
** immediate-mode helpers and host renderer
**============================================================================*/

typedef struct {
  int count;
  uint32_t panel_ids[8];
  ta_Rect rects[8];
  ta_Context *contexts[8];
  int panel_begins;
} TilingEmitLog;

static void emit_log_callback(ta_Context *context, void *user,
  const ta_TilingTree *tree, const ta_TilingNode *leaf, ta_Rect rect)
{
  TilingEmitLog *log = user;
  (void) tree;
  if (log->count < 8) {
    log->panel_ids[log->count] = leaf->panel.panel_id;
    log->rects[log->count] = rect;
    log->contexts[log->count] = context;
  }
  log->count++;
  if (context) {
    char name[32];
    snprintf(name, sizeof(name), "Tile %u",
      (unsigned) leaf->panel.panel_id);
    ta_layout_set_next(context, rect, 0);
    ta_begin_panel(context, name);
    ta_end_panel(context);
    log->panel_begins++;
  }
}

static int host_frame(ta_Context *context, const ta_Ui *ui,
  ta_TilingTree *tree, ta_Rect root_rect,
  const ta_TilingLayoutOptions *layout_options,
  const ta_TilingHostOptions *host_options,
  TilingEmitLog *log, int *changed)
{
  int result = 0;
  memset(log, 0, sizeof(*log));
  ta_begin(context);
  if (ta_begin_window(context, "Tiling Host", ta_rect(0, 0, 520, 320))) {
    result = ta_tiling_host_render(context, ui, tree, root_rect,
      layout_options, host_options, emit_log_callback, log, changed);
    ta_end_window(context);
  }
  ta_end(context);
  return result;
}

static void test_immediate_helpers_and_host(void)
{
  _Alignas(16) unsigned char memory[1024 * 1024];
  ta_MemoryArena arena;
  ta_Context *context;
  ta_UiTheme theme;
  ta_UiFonts fonts;
  ta_Ui ui;
  ta_TilingNode storage[16];
  ta_TilingTree tree;
  ta_TilingPanel panel_a = make_panel(1, 1, 101, 1001);
  ta_TilingPanel panel_b = make_panel(2, 2, 202, 2002);
  ta_TilingLayoutOptions layout_options;
  ta_TilingHostOptions host_options;
  TilingEmitLog log;
  ta_Rect root_rect = ta_rect(10, 40, 400, 200);
  uint32_t leaf_a;
  uint32_t leaf_b;
  uint32_t split_id;
  int changed = 0;
  int result;
  int index;

  assert(ta_arena_init(&arena, memory, sizeof(memory)));
  context = ta_context_create(&arena, NULL);
  assert(context);
  context->text_width = text_width;
  context->text_height = text_height;
  ta_set_time(context, 0.0);
  memset(&theme, 0, sizeof(theme));
  theme.border = ta_color(80, 80, 80, 255);
  theme.focus_ring = ta_color(120, 170, 255, 255);
  theme.motion_control = 0.0f;
  theme.motion_fast = 0.0f;
  memset(&fonts, 0, sizeof(fonts));
  ta_ui_init(&ui, &theme, fonts, NULL, NULL);

  memset(&layout_options, 0, sizeof(layout_options));
  layout_options.minimum_fraction = 0.1f;
  layout_options.gap = 0;
  layout_options.minimum_pane_size = 20;
  memset(&host_options, 0, sizeof(host_options));
  host_options.splitter_thickness = 8;
  host_options.splitter_label = "Resize tiles";

  assert(ta_tiling_init(&tree, storage, 16));
  leaf_a = ta_tiling_create_root(&tree, &panel_a);
  leaf_b = ta_tiling_split_leaf(&tree, leaf_a, TA_TILING_SPLIT_HORIZONTAL,
    0.5f, &panel_b);
  split_id = ta_tiling_root_node(&tree)->id;
  assert(leaf_a && leaf_b && split_id);

  /* Pure visit passes NULL context; emit passes the real context and lets
  ** the callback emit panels with ta_begin_panel(). */
  memset(&log, 0, sizeof(log));
  assert(ta_tiling_visit_leaves(&tree, root_rect, &layout_options,
    emit_log_callback, &log));
  assert(log.count == 2);
  assert(log.panel_begins == 0);
  assert(log.contexts[0] == NULL && log.contexts[1] == NULL);
  assert(log.panel_ids[0] == 1 && log.panel_ids[1] == 2);
  expect_rect(log.rects[0], ta_rect(10, 40, 200, 200), "visit first rect");
  expect_rect(log.rects[1], ta_rect(210, 40, 200, 200), "visit second rect");
  assert(ta_tiling_visit_leaves(&tree, root_rect, &layout_options,
    NULL, NULL));

  memset(&log, 0, sizeof(log));
  ta_begin(context);
  assert(ta_begin_window(context, "Tiling Host", ta_rect(0, 0, 520, 320)));
  assert(ta_tiling_emit_panels(context, &tree, root_rect, &layout_options,
    emit_log_callback, &log));
  ta_end_window(context);
  ta_end(context);
  assert(log.count == 2 && log.panel_begins == 2);
  assert(log.contexts[0] == context && log.contexts[1] == context);
  assert(log.panel_ids[0] == 1 && log.panel_ids[1] == 2);
  assert(!ta_failed(context));
  assert(!ta_tiling_emit_panels(NULL, &tree, root_rect, &layout_options,
    emit_log_callback, &log));

  /* Host renderer draws panels and then interactive splitter. Drag moves the
  ** fraction and clamps at the configured minimum. */
  ta_input_mousemove(context, 500, 300);
  result = host_frame(context, &ui, &tree, root_rect, &layout_options,
    &host_options, &log, &changed);
  assert(result);
  assert(!changed);
  assert(log.count == 2 && log.panel_ids[0] == 1 && log.panel_ids[1] == 2);
  expect_rect(log.rects[0], ta_rect(10, 40, 200, 200), "host initial first");
  expect_rect(log.rects[1], ta_rect(210, 40, 200, 200), "host initial second");

  ta_input_mousemove(context, 210, 90);
  assert(host_frame(context, &ui, &tree, root_rect, &layout_options,
    &host_options, &log, &changed));
  assert(!changed);
  ta_input_mousedown(context, 210, 90, TA_MOUSE_LEFT);
  assert(host_frame(context, &ui, &tree, root_rect, &layout_options,
    &host_options, &log, &changed));
  ta_input_mousemove(context, 270, 90);
  assert(host_frame(context, &ui, &tree, root_rect, &layout_options,
    &host_options, &log, &changed));
  assert(changed != 0);
  assert(almost_equal(ta_tiling_find_node_const(&tree, split_id)->split_fraction,
    0.65f, 0.001f));
  assert(host_frame(context, &ui, &tree, root_rect, &layout_options,
    &host_options, &log, &changed));
  assert(log.count == 2);
  expect_rect(log.rects[0], ta_rect(10, 40, 260, 200), "host dragged first");
  expect_rect(log.rects[1], ta_rect(270, 40, 140, 200), "host dragged second");
  ta_input_mouseup(context, 270, 90, TA_MOUSE_LEFT);
  assert(host_frame(context, &ui, &tree, root_rect, &layout_options,
    &host_options, &log, &changed));

  ta_input_mousemove(context, 270, 90);
  assert(host_frame(context, &ui, &tree, root_rect, &layout_options,
    &host_options, &log, &changed));
  ta_input_mousedown(context, 270, 90, TA_MOUSE_LEFT);
  assert(host_frame(context, &ui, &tree, root_rect, &layout_options,
    &host_options, &log, &changed));
  ta_input_mousemove(context, 400, 90);
  assert(host_frame(context, &ui, &tree, root_rect, &layout_options,
    &host_options, &log, &changed));
  assert(changed != 0);
  assert(almost_equal(ta_tiling_find_node_const(&tree, split_id)->split_fraction,
    0.9f, 0.001f));
  ta_input_mouseup(context, 400, 90, TA_MOUSE_LEFT);
  assert(host_frame(context, &ui, &tree, root_rect, &layout_options,
    &host_options, &log, &changed));
  assert(host_frame(context, &ui, &tree, root_rect, &layout_options,
    &host_options, &log, &changed));
  assert(log.count == 2);
  expect_rect(log.rects[0], ta_rect(10, 40, 360, 200), "host clamped first");
  expect_rect(log.rects[1], ta_rect(370, 40, 40, 200), "host clamped second");

  ta_input_mousemove(context, 500, 300);
  assert(host_frame(context, &ui, &tree, root_rect, &layout_options,
    &host_options, &log, &changed));
  for (index = 0; index < log.count && index < 8; index++) {
    assert(log.contexts[index] == context);
  }
  assert(!ta_failed(context));

  /* The host frame performs no taushi heap allocation. */
  ta_memory_frame_begin();
  assert(host_frame(context, &ui, &tree, root_rect, &layout_options,
    &host_options, &log, &changed));
  assert(ta_memory_frame_allocs() == 0);
  assert(ta_memory_frame_frees() == 0);
  printf("tiling test: host integration ok\n");
}

int main(void)
{
  test_split_and_layout();
  test_nested_split_remove_collapse();
  test_serialization_roundtrip_and_rejection();
  test_resize_math();
  test_zero_allocation();
  test_immediate_helpers_and_host();
  printf("tiling tree ok\n");
  return 0;
}
