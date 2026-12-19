/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT License. See `LICENSE` for details.
*/

#include "taushi_tiling.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/*============================================================================
** small helpers
**============================================================================*/

_Static_assert(sizeof(float) == sizeof(uint32_t),
  "tiling serialization expects 32-bit floats");

#define TILING_SERIAL_NONE_INDEX 0xFFFFFFFFu
#define TILING_SERIAL_NODE_BYTES \
  (TA_TILING_SERIAL_NODE_STRUCT_SIZE + TA_TILING_SERIAL_NODE_METADATA_SIZE)

static int tiling_is_valid_node_index(const ta_TilingTree *tree,
  int node_index)
{
  return tree && tree->nodes && node_index >= 0 &&
    node_index < tree->node_count && node_index < tree->capacity;
}

static int tiling_is_live_node_index(const ta_TilingTree *tree,
  int node_index)
{
  return tiling_is_valid_node_index(tree, node_index) &&
    tree->nodes[node_index].kind != TA_TILING_NODE_EMPTY;
}

static void tiling_copy_panel(ta_TilingPanel *destination,
  const ta_TilingPanel *panel)
{
  if (panel) {
    *destination = *panel;
  } else {
    memset(destination, 0, sizeof(*destination));
  }
}

static int tiling_find_node_index_internal(const ta_TilingTree *tree,
  uint32_t node_id)
{
  int node_index;
  if (!tree || !tree->nodes || node_id == 0) { return TA_TILING_NODE_NONE; }
  if (tree->node_count > tree->capacity) { return TA_TILING_NODE_NONE; }
  for (node_index = 0; node_index < tree->node_count; node_index++) {
    const ta_TilingNode *node = &tree->nodes[node_index];
    if (node->kind != TA_TILING_NODE_EMPTY && node->id == node_id) {
      return node_index;
    }
  }
  return TA_TILING_NODE_NONE;
}

/* Preorder successor: first child for a split, otherwise the next sibling or
** the next sibling of the nearest ancestor. The step guard makes corrupt
** cyclic links terminate instead of spinning. */
static int tiling_next_preorder_node(const ta_TilingTree *tree,
  int node_index)
{
  const ta_TilingNode *node;
  int current;
  int steps = 0;
  if (!tiling_is_valid_node_index(tree, node_index)) {
    return TA_TILING_NODE_NONE;
  }
  node = &tree->nodes[node_index];
  if (node->kind == TA_TILING_NODE_SPLIT &&
      tiling_is_valid_node_index(tree, node->first_child)) {
    return node->first_child;
  }
  current = node_index;
  while (tiling_is_valid_node_index(tree, current) &&
      steps <= tree->node_count) {
    const ta_TilingNode *walk = &tree->nodes[current];
    if (tiling_is_valid_node_index(tree, walk->next_sibling)) {
      return walk->next_sibling;
    }
    current = walk->parent;
    steps++;
  }
  return TA_TILING_NODE_NONE;
}

/*============================================================================
** lifecycle and lookup
**============================================================================*/

int ta_tiling_init(ta_TilingTree *tree, ta_TilingNode *nodes, int capacity)
{
  if (!tree || capacity < 0) { return 0; }
  if (capacity > 0 && !nodes) { return 0; }
  memset(tree, 0, sizeof(*tree));
  tree->nodes = nodes;
  tree->capacity = capacity;
  tree->node_count = 0;
  tree->root = TA_TILING_NODE_NONE;
  tree->next_id = 1;
  if (nodes && capacity > 0) {
    memset(nodes, 0, sizeof(*nodes) * (size_t) capacity);
  }
  return 1;
}

static void tiling_clear_nodes(ta_TilingTree *tree, int reset_identifiers)
{
  int clear_count;
  if (!tree) { return; }
  if (!tree->nodes || tree->capacity <= 0) {
    tree->node_count = 0;
    tree->root = TA_TILING_NODE_NONE;
    if (reset_identifiers) { tree->next_id = 1; }
    return;
  }
  clear_count = tree->node_count;
  if (clear_count < 0) { clear_count = 0; }
  if (clear_count > tree->capacity) { clear_count = tree->capacity; }
  if (clear_count > 0) {
    memset(tree->nodes, 0, sizeof(*tree->nodes) * (size_t) clear_count);
  }
  tree->node_count = 0;
  tree->root = TA_TILING_NODE_NONE;
  if (reset_identifiers) { tree->next_id = 1; }
}

void ta_tiling_reset(ta_TilingTree *tree)
{
  tiling_clear_nodes(tree, 1);
}

int ta_tiling_node_count(const ta_TilingTree *tree)
{
  if (!tree || tree->node_count <= 0) { return 0; }
  if (tree->node_count > tree->capacity) { return tree->capacity; }
  return tree->node_count;
}

int ta_tiling_leaf_count(const ta_TilingTree *tree)
{
  int leaf_count = 0;
  int node_index;
  if (!tree || !tree->nodes || tree->node_count <= 0) { return 0; }
  if (tree->node_count > tree->capacity) { return 0; }
  for (node_index = 0; node_index < tree->node_count; node_index++) {
    if (tree->nodes[node_index].kind == TA_TILING_NODE_LEAF) {
      leaf_count++;
    }
  }
  return leaf_count;
}

const ta_TilingNode *ta_tiling_root_node(const ta_TilingTree *tree)
{
  if (!tree || !tree->nodes || tree->node_count <= 0) { return NULL; }
  if (!tiling_is_valid_node_index(tree, tree->root)) { return NULL; }
  return &tree->nodes[tree->root];
}

const ta_TilingNode *ta_tiling_node_at(const ta_TilingTree *tree,
  int node_index)
{
  if (!tiling_is_valid_node_index(tree, node_index)) { return NULL; }
  if (tree->nodes[node_index].kind == TA_TILING_NODE_EMPTY) { return NULL; }
  return &tree->nodes[node_index];
}

int ta_tiling_find_node_index(const ta_TilingTree *tree, uint32_t node_id)
{
  return tiling_find_node_index_internal(tree, node_id);
}

const ta_TilingNode *ta_tiling_find_node_const(const ta_TilingTree *tree,
  uint32_t node_id)
{
  int node_index = tiling_find_node_index_internal(tree, node_id);
  if (node_index < 0) { return NULL; }
  return &tree->nodes[node_index];
}

ta_TilingNode *ta_tiling_find_node(ta_TilingTree *tree, uint32_t node_id)
{
  int node_index = tiling_find_node_index_internal(tree, node_id);
  if (node_index < 0) { return NULL; }
  return &tree->nodes[node_index];
}

int ta_tiling_leaf_node_index(const ta_TilingTree *tree, int leaf_index)
{
  int current;
  int ordinal = 0;
  int steps = 0;
  if (!tree || !tree->nodes || tree->node_count <= 0 || leaf_index < 0) {
    return TA_TILING_NODE_NONE;
  }
  if (!tiling_is_valid_node_index(tree, tree->root)) {
    return TA_TILING_NODE_NONE;
  }
  current = tree->root;
  while (tiling_is_valid_node_index(tree, current) &&
      steps <= tree->node_count) {
    const ta_TilingNode *node = &tree->nodes[current];
    if (node->kind == TA_TILING_NODE_LEAF) {
      if (ordinal == leaf_index) { return current; }
      ordinal++;
    } else if (node->kind != TA_TILING_NODE_SPLIT) {
      return TA_TILING_NODE_NONE;
    }
    current = tiling_next_preorder_node(tree, current);
    steps++;
  }
  return TA_TILING_NODE_NONE;
}

const ta_TilingNode *ta_tiling_leaf_at(const ta_TilingTree *tree,
  int leaf_index)
{
  int node_index = ta_tiling_leaf_node_index(tree, leaf_index);
  if (node_index < 0) { return NULL; }
  return &tree->nodes[node_index];
}

/*============================================================================
** edits
**============================================================================*/

static uint32_t tiling_allocate_id(ta_TilingTree *tree)
{
  int probe;
  if (!tree) { return 0; }
  if (tree->next_id == 0) { tree->next_id = 1; }
  for (probe = 0; probe <= tree->node_count; probe++) {
    uint32_t candidate = tree->next_id;
    if (candidate == UINT32_MAX) {
      tree->next_id = 1;
    } else {
      tree->next_id = candidate + 1;
    }
    if (candidate == 0) { continue; }
    if (tiling_find_node_index_internal(tree, candidate) < 0) {
      return candidate;
    }
  }
  return 0;
}

static int tiling_allocate_node(ta_TilingTree *tree)
{
  int node_index;
  ta_TilingNode *node;
  if (!tree || !tree->nodes || tree->capacity <= 0) {
    return TA_TILING_NODE_NONE;
  }
  if (tree->node_count < 0 || tree->node_count >= tree->capacity) {
    return TA_TILING_NODE_NONE;
  }
  node_index = tree->node_count;
  tree->node_count++;
  node = &tree->nodes[node_index];
  memset(node, 0, sizeof(*node));
  node->parent = TA_TILING_NODE_NONE;
  node->first_child = TA_TILING_NODE_NONE;
  node->last_child = TA_TILING_NODE_NONE;
  node->next_sibling = TA_TILING_NODE_NONE;
  node->previous_sibling = TA_TILING_NODE_NONE;
  node->split_direction = TA_TILING_SPLIT_HORIZONTAL;
  node->split_fraction = 0.0f;
  node->rect = ta_rect(0, 0, 0, 0);
  return node_index;
}

uint32_t ta_tiling_create_root(ta_TilingTree *tree,
  const ta_TilingPanel *panel)
{
  uint32_t node_id;
  int node_index;
  ta_TilingNode *node;
  if (!tree || !tree->nodes || tree->capacity <= 0) { return 0; }
  if (tree->node_count != 0) { return 0; }
  node_index = tiling_allocate_node(tree);
  if (node_index != 0) { return 0; }
  node_id = tiling_allocate_id(tree);
  if (node_id == 0) {
    tree->node_count = 0;
    return 0;
  }
  node = &tree->nodes[node_index];
  node->id = node_id;
  node->kind = TA_TILING_NODE_LEAF;
  node->split_direction = TA_TILING_SPLIT_HORIZONTAL;
  node->split_fraction = 0.0f;
  tiling_copy_panel(&node->panel, panel);
  tree->root = node_index;
  return node_id;
}

uint32_t ta_tiling_split_leaf(ta_TilingTree *tree, uint32_t leaf_id,
  ta_TilingSplitDirection direction, float fraction,
  const ta_TilingPanel *new_panel)
{
  int leaf_index;
  int old_parent;
  int old_previous;
  int old_next;
  int split_index;
  int new_leaf_index;
  uint32_t new_split_id;
  uint32_t new_leaf_id;
  ta_TilingNode *existing;
  ta_TilingNode *split_node;
  ta_TilingNode *new_leaf;
  if (!tree || !tree->nodes || tree->capacity <= 0) { return 0; }
  if (direction != TA_TILING_SPLIT_HORIZONTAL &&
      direction != TA_TILING_SPLIT_VERTICAL) {
    return 0;
  }
  if (tree->node_count < 0 || tree->capacity - tree->node_count < 2) {
    return 0;
  }
  leaf_index = tiling_find_node_index_internal(tree, leaf_id);
  if (leaf_index < 0 ||
      tree->nodes[leaf_index].kind != TA_TILING_NODE_LEAF) {
    return 0;
  }
  old_parent = tree->nodes[leaf_index].parent;
  old_previous = tree->nodes[leaf_index].previous_sibling;
  old_next = tree->nodes[leaf_index].next_sibling;
  if (old_parent >= 0) {
    if (!tiling_is_live_node_index(tree, old_parent)) { return 0; }
  }
  if (old_previous >= 0 &&
      !tiling_is_live_node_index(tree, old_previous)) {
    return 0;
  }
  if (old_next >= 0 && !tiling_is_live_node_index(tree, old_next)) {
    return 0;
  }
  new_split_id = tiling_allocate_id(tree);
  if (new_split_id == 0) { return 0; }
  new_leaf_id = tiling_allocate_id(tree);
  if (new_leaf_id == 0) { return 0; }
  split_index = tiling_allocate_node(tree);
  if (split_index < 0) { return 0; }
  new_leaf_index = tiling_allocate_node(tree);
  if (new_leaf_index < 0) {
    tree->node_count -= 1;
    return 0;
  }

  split_node = &tree->nodes[split_index];
  split_node->id = new_split_id;
  split_node->kind = TA_TILING_NODE_SPLIT;
  split_node->split_direction = direction;
  split_node->split_fraction = ta_tiling_normalize_fraction(fraction);
  split_node->parent = old_parent;
  split_node->first_child = leaf_index;
  split_node->last_child = new_leaf_index;
  split_node->next_sibling = old_next;
  split_node->previous_sibling = old_previous;

  new_leaf = &tree->nodes[new_leaf_index];
  new_leaf->id = new_leaf_id;
  new_leaf->kind = TA_TILING_NODE_LEAF;
  new_leaf->split_direction = TA_TILING_SPLIT_HORIZONTAL;
  new_leaf->split_fraction = 0.0f;
  new_leaf->parent = split_index;
  new_leaf->previous_sibling = leaf_index;
  new_leaf->next_sibling = TA_TILING_NODE_NONE;
  tiling_copy_panel(&new_leaf->panel, new_panel);

  existing = &tree->nodes[leaf_index];
  existing->parent = split_index;
  existing->previous_sibling = TA_TILING_NODE_NONE;
  existing->next_sibling = new_leaf_index;

  if (old_parent < 0) {
    tree->root = split_index;
  } else {
    ta_TilingNode *parent = &tree->nodes[old_parent];
    if (parent->first_child == leaf_index) {
      parent->first_child = split_index;
    }
    if (parent->last_child == leaf_index) {
      parent->last_child = split_index;
    }
  }
  if (old_previous >= 0) {
    tree->nodes[old_previous].next_sibling = split_index;
  }
  if (old_next >= 0) {
    tree->nodes[old_next].previous_sibling = split_index;
  }
  return new_leaf_id;
}

int ta_tiling_replace_panel(ta_TilingTree *tree, uint32_t leaf_id,
  const ta_TilingPanel *panel)
{
  int leaf_index = tiling_find_node_index_internal(tree, leaf_id);
  if (leaf_index < 0 ||
      tree->nodes[leaf_index].kind != TA_TILING_NODE_LEAF) {
    return 0;
  }
  tiling_copy_panel(&tree->nodes[leaf_index].panel, panel);
  return 1;
}

int ta_tiling_set_split_fraction(ta_TilingTree *tree, uint32_t split_id,
  float fraction)
{
  int split_index = tiling_find_node_index_internal(tree, split_id);
  if (split_index < 0 ||
      tree->nodes[split_index].kind != TA_TILING_NODE_SPLIT) {
    return 0;
  }
  tree->nodes[split_index].split_fraction =
    ta_tiling_normalize_fraction(fraction);
  return 1;
}

int ta_tiling_set_split_fraction_clamped(ta_TilingTree *tree,
  uint32_t split_id, float fraction, float minimum_fraction)
{
  int split_index = tiling_find_node_index_internal(tree, split_id);
  if (split_index < 0 ||
      tree->nodes[split_index].kind != TA_TILING_NODE_SPLIT) {
    return 0;
  }
  tree->nodes[split_index].split_fraction =
    ta_tiling_clamp_fraction(fraction, minimum_fraction);
  return 1;
}

static void tiling_mark_subtree_empty(ta_TilingTree *tree, int node_index)
{
  ta_TilingNode *node;
  int first_child;
  int last_child;
  if (!tiling_is_live_node_index(tree, node_index)) { return; }
  node = &tree->nodes[node_index];
  if (node->kind == TA_TILING_NODE_SPLIT) {
    first_child = node->first_child;
    last_child = node->last_child;
    tiling_mark_subtree_empty(tree, first_child);
    if (last_child != first_child) {
      tiling_mark_subtree_empty(tree, last_child);
    }
  }
  node->kind = TA_TILING_NODE_EMPTY;
}

static int tiling_map_old_index(const ta_TilingTree *tree, int old_count,
  int old_index)
{
  int mapped = 0;
  int index;
  if (old_index == TA_TILING_NODE_NONE) { return TA_TILING_NODE_NONE; }
  if (old_index < 0 || old_index >= old_count) {
    return TA_TILING_NODE_NONE;
  }
  for (index = 0; index < old_index; index++) {
    if (tree->nodes[index].kind != TA_TILING_NODE_EMPTY) {
      mapped++;
    }
  }
  return mapped;
}

static void tiling_compact_tree(ta_TilingTree *tree)
{
  int old_count = tree->node_count;
  int node_index;
  int write_index = 0;
  for (node_index = 0; node_index < old_count; node_index++) {
    ta_TilingNode *node = &tree->nodes[node_index];
    if (node->kind == TA_TILING_NODE_EMPTY) { continue; }
    node->parent = tiling_map_old_index(tree, old_count, node->parent);
    node->first_child =
      tiling_map_old_index(tree, old_count, node->first_child);
    node->last_child =
      tiling_map_old_index(tree, old_count, node->last_child);
    node->next_sibling =
      tiling_map_old_index(tree, old_count, node->next_sibling);
    node->previous_sibling =
      tiling_map_old_index(tree, old_count, node->previous_sibling);
  }
  if (tree->root != TA_TILING_NODE_NONE) {
    tree->root = tiling_map_old_index(tree, old_count, tree->root);
  }
  for (node_index = 0; node_index < old_count; node_index++) {
    if (tree->nodes[node_index].kind == TA_TILING_NODE_EMPTY) { continue; }
    {
      ta_TilingNode moved = tree->nodes[node_index];
      tree->nodes[write_index] = moved;
    }
    write_index++;
  }
  if (write_index < old_count) {
    memset(&tree->nodes[write_index], 0,
      sizeof(*tree->nodes) * (size_t) (old_count - write_index));
  }
  tree->node_count = write_index;
}

int ta_tiling_remove_node(ta_TilingTree *tree, uint32_t node_id)
{
  int node_index;
  int parent_index;
  int sibling_index;
  int grandparent_index;
  int parent_previous;
  int parent_next;
  ta_TilingNode *parent;
  if (!tree || !tree->nodes || tree->node_count <= 0) { return 0; }
  node_index = tiling_find_node_index_internal(tree, node_id);
  if (node_index < 0) { return 0; }
  if (node_index == tree->root) {
    tiling_clear_nodes(tree, 0);
    return 1;
  }
  parent_index = tree->nodes[node_index].parent;
  if (!tiling_is_live_node_index(tree, parent_index) ||
      parent_index == node_index) {
    return 0;
  }
  parent = &tree->nodes[parent_index];
  if (parent->kind != TA_TILING_NODE_SPLIT) { return 0; }
  if (parent->first_child == node_index) {
    sibling_index = parent->last_child;
  } else if (parent->last_child == node_index) {
    sibling_index = parent->first_child;
  } else {
    return 0;
  }
  if (sibling_index == node_index ||
      !tiling_is_live_node_index(tree, sibling_index) ||
      tree->nodes[sibling_index].parent != parent_index) {
    return 0;
  }
  grandparent_index = parent->parent;
  parent_previous = parent->previous_sibling;
  parent_next = parent->next_sibling;
  if (grandparent_index >= 0) {
    const ta_TilingNode *grandparent;
    if (!tiling_is_live_node_index(tree, grandparent_index)) { return 0; }
    grandparent = &tree->nodes[grandparent_index];
    if (grandparent->kind != TA_TILING_NODE_SPLIT) { return 0; }
    if (grandparent->first_child != parent_index &&
        grandparent->last_child != parent_index) {
      return 0;
    }
  } else if (tree->root != parent_index) {
    return 0;
  }
  if (parent_previous >= 0) {
    if (!tiling_is_live_node_index(tree, parent_previous) ||
        tree->nodes[parent_previous].next_sibling != parent_index) {
      return 0;
    }
  }
  if (parent_next >= 0) {
    if (!tiling_is_live_node_index(tree, parent_next) ||
        tree->nodes[parent_next].previous_sibling != parent_index) {
      return 0;
    }
  }

  tree->nodes[sibling_index].parent = grandparent_index;
  tree->nodes[sibling_index].previous_sibling = parent_previous;
  tree->nodes[sibling_index].next_sibling = parent_next;
  if (grandparent_index < 0) {
    tree->root = sibling_index;
  } else {
    ta_TilingNode *grandparent = &tree->nodes[grandparent_index];
    if (grandparent->first_child == parent_index) {
      grandparent->first_child = sibling_index;
    }
    if (grandparent->last_child == parent_index) {
      grandparent->last_child = sibling_index;
    }
  }
  if (parent_previous >= 0) {
    tree->nodes[parent_previous].next_sibling = sibling_index;
  }
  if (parent_next >= 0) {
    tree->nodes[parent_next].previous_sibling = sibling_index;
  }

  tiling_mark_subtree_empty(tree, node_index);
  tree->nodes[parent_index].kind = TA_TILING_NODE_EMPTY;
  tiling_compact_tree(tree);
  return 1;
}

/*============================================================================
** layout and resize math
**============================================================================*/

float ta_tiling_normalize_fraction(float fraction)
{
  if (!isfinite(fraction)) { return 0.5f; }
  if (fraction < 0.0f) { return 0.0f; }
  if (fraction > 1.0f) { return 1.0f; }
  return fraction;
}

float ta_tiling_clamp_fraction(float fraction, float minimum_fraction)
{
  float minimum = minimum_fraction;
  float maximum;
  float normalized = ta_tiling_normalize_fraction(fraction);
  if (!isfinite(minimum) || minimum < 0.0f) { minimum = 0.0f; }
  if (minimum > 0.5f) { minimum = 0.5f; }
  maximum = 1.0f - minimum;
  if (normalized < minimum) { normalized = minimum; }
  if (normalized > maximum) { normalized = maximum; }
  return normalized;
}

static float tiling_nonnegative_finite(float value)
{
  return isfinite(value) && value > 0.0f ? value : 0.0f;
}

float ta_tiling_clamp_split_size(float size, float total_size, float gap,
  float minimum_first, float minimum_second)
{
  float total = tiling_nonnegative_finite(total_size);
  float spacing = tiling_nonnegative_finite(gap);
  float first = tiling_nonnegative_finite(minimum_first);
  float second = tiling_nonnegative_finite(minimum_second);
  float usable;
  float minimum;
  float maximum;
  if (spacing > total) { spacing = total; }
  usable = total - spacing;
  if (usable <= 0.0f) { return 0.0f; }
  if (first + second > usable && first + second > 0.0f) {
    return usable * (first / (first + second));
  }
  minimum = first > usable ? usable : first;
  maximum = usable - second;
  if (maximum > usable) { maximum = usable; }
  if (maximum < minimum) { maximum = minimum; }
  if (!isfinite(size)) { size = minimum; }
  if (size < minimum) { size = minimum; }
  if (size > maximum) { size = maximum; }
  return size;
}

float ta_tiling_drag_split_fraction(float start_fraction,
  float start_pointer, float pointer, float total_size, float gap,
  float minimum_first, float minimum_second)
{
  float total = tiling_nonnegative_finite(total_size);
  float spacing = tiling_nonnegative_finite(gap);
  float start = ta_tiling_normalize_fraction(start_fraction);
  float usable;
  float start_size;
  float delta = 0.0f;
  float size;
  if (spacing > total) { spacing = total; }
  usable = total - spacing;
  if (usable <= 0.0f) { return start; }
  if (isfinite(start_pointer) && isfinite(pointer)) {
    delta = pointer - start_pointer;
  }
  start_size = start * usable;
  size = ta_tiling_clamp_split_size(start_size + delta, total, spacing,
    minimum_first, minimum_second);
  return ta_tiling_clamp_fraction(size / usable, 0.0f);
}

static void tiling_resolve_layout_options(
  const ta_TilingLayoutOptions *options, float *minimum_fraction, int *gap,
  int *minimum_pane_size)
{
  float minimum = options ? options->minimum_fraction
    : TA_TILING_DEFAULT_MINIMUM_FRACTION;
  int spacing = options ? options->gap : 0;
  int pane_minimum = options ? options->minimum_pane_size : 0;
  if (!isfinite(minimum) || minimum < 0.0f) { minimum = 0.0f; }
  if (minimum > 0.5f) { minimum = 0.5f; }
  if (spacing < 0) { spacing = 0; }
  if (pane_minimum < 0) { pane_minimum = 0; }
  *minimum_fraction = minimum;
  *gap = spacing;
  *minimum_pane_size = pane_minimum;
}

static void tiling_layout_split_node(ta_TilingTree *tree, int node_index,
  float minimum_fraction, int gap, int minimum_pane_size)
{
  ta_TilingNode *node = &tree->nodes[node_index];
  ta_TilingNode *first = &tree->nodes[node->first_child];
  ta_TilingNode *last = &tree->nodes[node->last_child];
  int horizontal = node->split_direction != TA_TILING_SPLIT_VERTICAL;
  int extent = horizontal ? node->rect.w : node->rect.h;
  int spacing = gap;
  int usable;
  int first_size;
  int second_size;
  float fraction;
  double raw;
  if (extent < 0) { extent = 0; }
  if (spacing > extent) { spacing = extent; }
  usable = extent - spacing;
  fraction = ta_tiling_clamp_fraction(node->split_fraction,
    minimum_fraction);
  raw = (double) fraction * (double) usable;
  first_size = (int) raw;
  if (raw - (double) first_size >= 0.5) { first_size++; }
  if (minimum_pane_size > 0) {
    if ((long long) minimum_pane_size * 2 > (long long) usable) {
      first_size = usable / 2;
    } else {
      if (first_size < minimum_pane_size) {
        first_size = minimum_pane_size;
      }
      if (first_size > usable - minimum_pane_size) {
        first_size = usable - minimum_pane_size;
      }
    }
  }
  if (first_size < 0) { first_size = 0; }
  if (first_size > usable) { first_size = usable; }
  second_size = usable - first_size;
  if (horizontal) {
    first->rect = ta_rect(node->rect.x, node->rect.y, first_size,
      node->rect.h);
    last->rect = ta_rect(node->rect.x + first_size + spacing, node->rect.y,
      second_size, node->rect.h);
  } else {
    first->rect = ta_rect(node->rect.x, node->rect.y, node->rect.w,
      first_size);
    last->rect = ta_rect(node->rect.x, node->rect.y + first_size + spacing,
      node->rect.w, second_size);
  }
}

int ta_tiling_layout(ta_TilingTree *tree, ta_Rect root_rect,
  const ta_TilingLayoutOptions *options)
{
  float minimum_fraction;
  int gap;
  int minimum_pane_size;
  int current;
  int steps = 0;
  if (!tree) { return 0; }
  if (tree->node_count <= 0) { return 1; }
  if (!tree->nodes || tree->node_count > tree->capacity) { return 0; }
  if (tree->root < 0 || tree->root >= tree->node_count) { return 0; }
  if (tree->nodes[tree->root].kind == TA_TILING_NODE_EMPTY) { return 0; }
  tiling_resolve_layout_options(options, &minimum_fraction, &gap,
    &minimum_pane_size);
  if (root_rect.w < 0) { root_rect.w = 0; }
  if (root_rect.h < 0) { root_rect.h = 0; }
  tree->nodes[tree->root].rect = root_rect;
  current = tree->root;
  while (tiling_is_valid_node_index(tree, current) &&
      steps <= tree->node_count) {
    ta_TilingNode *node = &tree->nodes[current];
    if (node->kind == TA_TILING_NODE_SPLIT) {
      if (!tiling_is_valid_node_index(tree, node->first_child) ||
          !tiling_is_valid_node_index(tree, node->last_child) ||
          node->first_child == node->last_child ||
          tree->nodes[node->first_child].parent != current ||
          tree->nodes[node->last_child].parent != current ||
          tree->nodes[node->first_child].kind == TA_TILING_NODE_EMPTY ||
          tree->nodes[node->last_child].kind == TA_TILING_NODE_EMPTY) {
        return 0;
      }
      tiling_layout_split_node(tree, current, minimum_fraction, gap,
        minimum_pane_size);
    } else if (node->kind != TA_TILING_NODE_LEAF) {
      return 0;
    }
    current = tiling_next_preorder_node(tree, current);
    steps++;
  }
  if (steps != tree->node_count) { return 0; }
  return 1;
}

/*============================================================================
** immediate-mode integration
**============================================================================*/

static void tiling_walk_leaves(ta_TilingTree *tree, ta_Context *context,
  ta_TilingPanelCallback callback, void *user)
{
  int current;
  int steps = 0;
  if (!callback || !tree || !tree->nodes || tree->node_count <= 0) {
    return;
  }
  if (!tiling_is_valid_node_index(tree, tree->root)) { return; }
  current = tree->root;
  while (tiling_is_valid_node_index(tree, current) &&
      steps <= tree->node_count) {
    const ta_TilingNode *node = &tree->nodes[current];
    if (node->kind == TA_TILING_NODE_LEAF) {
      callback(context, user, tree, node, node->rect);
    }
    current = tiling_next_preorder_node(tree, current);
    steps++;
  }
}

int ta_tiling_visit_leaves(ta_TilingTree *tree, ta_Rect root_rect,
  const ta_TilingLayoutOptions *options,
  ta_TilingPanelCallback callback, void *user)
{
  if (!tree) { return 0; }
  if (!ta_tiling_layout(tree, root_rect, options)) { return 0; }
  tiling_walk_leaves(tree, NULL, callback, user);
  return 1;
}

int ta_tiling_emit_panels(ta_Context *context, ta_TilingTree *tree,
  ta_Rect root_rect, const ta_TilingLayoutOptions *options,
  ta_TilingPanelCallback callback, void *user)
{
  if (!context || !tree) { return 0; }
  if (!ta_tiling_layout(tree, root_rect, options)) { return 0; }
  tiling_walk_leaves(tree, context, callback, user);
  return 1;
}

static ta_Id tiling_splitter_id(uint32_t node_id)
{
  uint32_t value = node_id + 0x9E3779B9u;
  value ^= value >> 16;
  value *= 0x7FEB352Du;
  value ^= value >> 15;
  value *= 0x846CA68Bu;
  value ^= value >> 16;
  if (value == 0) { value = 1; }
  return (ta_Id) value;
}

static void tiling_host_splitter(ta_Context *context, const ta_Ui *ui,
  ta_TilingTree *tree, int split_index, float minimum_fraction, int gap,
  int minimum_pane_size, const ta_TilingHostOptions *host_options,
  int *layout_changed)
{
  ta_TilingNode *node = &tree->nodes[split_index];
  ta_TilingNode *first;
  int horizontal;
  int extent;
  int spacing;
  int usable;
  int first_size;
  float minimum_side;
  int thickness;
  ta_Rect hit_rect;
  ta_UiSplitterConfig config;
  float size;
  int splitter_result;
  if (node->kind != TA_TILING_NODE_SPLIT ||
      node->first_child < 0 || node->last_child < 0 ||
      node->first_child >= tree->node_count ||
      node->last_child >= tree->node_count) {
    return;
  }
  first = &tree->nodes[node->first_child];
  horizontal = node->split_direction != TA_TILING_SPLIT_VERTICAL;
  extent = horizontal ? node->rect.w : node->rect.h;
  if (extent < 0) { extent = 0; }
  spacing = gap;
  if (spacing > extent) { spacing = extent; }
  if (spacing < 0) { spacing = 0; }
  usable = extent - spacing;
  if (usable <= 0) { return; }
  first_size = horizontal ? first->rect.w : first->rect.h;
  minimum_side = (float) usable * minimum_fraction;
  if ((float) minimum_pane_size > minimum_side) {
    minimum_side = (float) minimum_pane_size;
  }
  thickness = host_options && host_options->splitter_thickness > 0
    ? host_options->splitter_thickness : TA_TILING_DEFAULT_SPLITTER_SIZE;
  if (horizontal) {
    int center = first->rect.x + first->rect.w + spacing / 2;
    hit_rect = ta_rect(center - thickness / 2, node->rect.y, thickness,
      node->rect.h);
  } else {
    int center = first->rect.y + first->rect.h + spacing / 2;
    hit_rect = ta_rect(node->rect.x, center - thickness / 2, node->rect.w,
      thickness);
  }
  memset(&config, 0, sizeof(config));
  size = (float) first_size;
  config.size = &size;
  config.total_size = (float) usable;
  config.minimum_first = minimum_side;
  config.minimum_second = minimum_side;
  config.default_size = (float) usable * 0.5f;
  config.step = 0.0f;
  config.orientation = horizontal ? TA_UI_SPLIT_VERTICAL
    : TA_UI_SPLIT_HORIZONTAL;
  config.flags = host_options ? host_options->splitter_flags : 0;
  config.label = host_options ? host_options->splitter_label : NULL;
  config.id = tiling_splitter_id(node->id);
  splitter_result = ta_ui_splitter(context, ui, hit_rect, &config);
  if ((splitter_result & TA_RES_CHANGE) &&
      fabsf(size - (float) first_size) > 0.0001f) {
    node->split_fraction = ta_tiling_normalize_fraction(
      size / (float) usable);
    if (layout_changed) { *layout_changed = 1; }
  }
}

int ta_tiling_host_render(ta_Context *context, const ta_Ui *ui,
  ta_TilingTree *tree, ta_Rect root_rect,
  const ta_TilingLayoutOptions *options,
  const ta_TilingHostOptions *host_options,
  ta_TilingPanelCallback callback, void *user,
  int *layout_changed_out)
{
  float minimum_fraction;
  int gap;
  int minimum_pane_size;
  int changed = 0;
  int current;
  int steps;
  if (layout_changed_out) { *layout_changed_out = 0; }
  if (!context || !tree) { return 0; }
  if (!ta_tiling_layout(tree, root_rect, options)) { return 0; }
  tiling_resolve_layout_options(options, &minimum_fraction, &gap,
    &minimum_pane_size);

  tiling_walk_leaves(tree, context, callback, user);

  if (ui && ui->theme) {
    current = tree->root;
    steps = 0;
    while (tiling_is_valid_node_index(tree, current) &&
        steps <= tree->node_count) {
      ta_TilingNode *node = &tree->nodes[current];
      if (node->kind == TA_TILING_NODE_SPLIT) {
        tiling_host_splitter(context, ui, tree, current, minimum_fraction,
          gap, minimum_pane_size, host_options, &changed);
      }
      current = tiling_next_preorder_node(tree, current);
      steps++;
    }
  }
  if (layout_changed_out) { *layout_changed_out = changed; }
  return 1;
}

/*============================================================================
** serialization
**============================================================================*/

static void tiling_write_u16_le(unsigned char *destination, uint16_t value)
{
  destination[0] = (unsigned char) (value & 0xFFu);
  destination[1] = (unsigned char) ((value >> 8) & 0xFFu);
}

static void tiling_write_u32_le(unsigned char *destination, uint32_t value)
{
  destination[0] = (unsigned char) (value & 0xFFu);
  destination[1] = (unsigned char) ((value >> 8) & 0xFFu);
  destination[2] = (unsigned char) ((value >> 16) & 0xFFu);
  destination[3] = (unsigned char) ((value >> 24) & 0xFFu);
}

static void tiling_write_u64_le(unsigned char *destination, uint64_t value)
{
  int byte_index;
  for (byte_index = 0; byte_index < 8; byte_index++) {
    destination[byte_index] =
      (unsigned char) ((value >> (byte_index * 8)) & 0xFFu);
  }
}

static uint16_t tiling_read_u16_le(const unsigned char *source)
{
  return (uint16_t) ((uint16_t) source[0] |
    ((uint16_t) source[1] << 8));
}

static uint32_t tiling_read_u32_le(const unsigned char *source)
{
  return (uint32_t) source[0] |
    ((uint32_t) source[1] << 8) |
    ((uint32_t) source[2] << 16) |
    ((uint32_t) source[3] << 24);
}

static uint64_t tiling_read_u64_le(const unsigned char *source)
{
  uint64_t value = 0;
  int byte_index;
  for (byte_index = 0; byte_index < 8; byte_index++) {
    value |= (uint64_t) source[byte_index] << (byte_index * 8);
  }
  return value;
}

static uint32_t tiling_float_bits(float value)
{
  uint32_t bits;
  memcpy(&bits, &value, sizeof(bits));
  return bits;
}

static float tiling_bits_float(uint32_t bits)
{
  float value;
  memcpy(&value, &bits, sizeof(value));
  return value;
}

static uint32_t tiling_checksum(const unsigned char *buffer, size_t length)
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

static uint32_t tiling_link_to_serial(int link)
{
  return link < 0 ? TILING_SERIAL_NONE_INDEX : (uint32_t) link;
}

static int tiling_serial_to_link(uint32_t value)
{
  return value == TILING_SERIAL_NONE_INDEX
    ? TA_TILING_NODE_NONE : (int) value;
}

static const unsigned char *tiling_serial_record(
  const unsigned char *buffer, uint32_t node_index)
{
  return buffer + TA_TILING_SERIAL_HEADER_SIZE +
    (size_t) node_index * TA_TILING_SERIAL_NODE_STRUCT_SIZE;
}

static const unsigned char *tiling_serial_metadata(
  const unsigned char *buffer, uint32_t node_count)
{
  return buffer + TA_TILING_SERIAL_HEADER_SIZE +
    (size_t) node_count * TA_TILING_SERIAL_NODE_STRUCT_SIZE;
}

size_t ta_tiling_serialized_size(const ta_TilingTree *tree)
{
  int node_count;
  if (!tree) { return 0; }
  node_count = tree->node_count > 0 ? tree->node_count : 0;
  return (size_t) TA_TILING_SERIAL_HEADER_SIZE +
    (size_t) node_count * (size_t) TILING_SERIAL_NODE_BYTES;
}

static int tiling_link_is_serializable(int link, int node_count)
{
  return link == TA_TILING_NODE_NONE ||
    (link >= 0 && link < node_count);
}

int ta_tiling_serialize(const ta_TilingTree *tree, unsigned char *buffer,
  size_t capacity, size_t *written_size)
{
  int node_count;
  int leaf_count = 0;
  int node_index;
  uint32_t root_index;
  size_t total_size;
  size_t metadata_offset;
  size_t panel_type_offset;
  size_t panel_id_offset;
  size_t user_data_offset;
  size_t user_handle_offset;
  if (written_size) { *written_size = 0; }
  if (!tree || !buffer) { return 0; }
  node_count = tree->node_count > 0 ? tree->node_count : 0;
  if (node_count > 0 && (!tree->nodes || node_count > tree->capacity)) {
    return 0;
  }
  if (node_count == 0) {
    root_index = TILING_SERIAL_NONE_INDEX;
  } else {
    if (tree->root < 0 || tree->root >= node_count) { return 0; }
    root_index = (uint32_t) tree->root;
  }
  if ((uint64_t) node_count * (uint64_t) TILING_SERIAL_NODE_BYTES >
      (uint64_t) UINT32_MAX) {
    return 0;
  }
  total_size = (size_t) TA_TILING_SERIAL_HEADER_SIZE +
    (size_t) node_count * (size_t) TILING_SERIAL_NODE_BYTES;
  if (capacity < total_size) { return 0; }

  for (node_index = 0; node_index < node_count; node_index++) {
    const ta_TilingNode *node = &tree->nodes[node_index];
    if (node->kind != TA_TILING_NODE_LEAF &&
        node->kind != TA_TILING_NODE_SPLIT) {
      return 0;
    }
    if (node->kind == TA_TILING_NODE_LEAF) { leaf_count++; }
    if (!tiling_link_is_serializable(node->parent, node_count) ||
        !tiling_link_is_serializable(node->first_child, node_count) ||
        !tiling_link_is_serializable(node->last_child, node_count) ||
        !tiling_link_is_serializable(node->next_sibling, node_count) ||
        !tiling_link_is_serializable(node->previous_sibling, node_count)) {
      return 0;
    }
  }

  tiling_write_u32_le(buffer + 0, TA_TILING_SERIAL_MAGIC);
  tiling_write_u16_le(buffer + 4, (uint16_t) TA_TILING_SERIAL_VERSION);
  tiling_write_u16_le(buffer + 6,
    (uint16_t) TA_TILING_SERIAL_HEADER_SIZE);
  tiling_write_u32_le(buffer + 8, (uint32_t) node_count);
  tiling_write_u32_le(buffer + 12, (uint32_t) leaf_count);
  tiling_write_u32_le(buffer + 16, root_index);
  tiling_write_u32_le(buffer + 20,
    (uint32_t) ((size_t) node_count * TILING_SERIAL_NODE_BYTES));
  tiling_write_u32_le(buffer + 24, 0);
  tiling_write_u32_le(buffer + 28, 0);

  metadata_offset = (size_t) TA_TILING_SERIAL_HEADER_SIZE +
    (size_t) node_count * TA_TILING_SERIAL_NODE_STRUCT_SIZE;
  panel_type_offset = metadata_offset;
  panel_id_offset = panel_type_offset + (size_t) node_count * 4u;
  user_data_offset = panel_id_offset + (size_t) node_count * 4u;
  user_handle_offset = user_data_offset + (size_t) node_count * 8u;

  for (node_index = 0; node_index < node_count; node_index++) {
    const ta_TilingNode *node = &tree->nodes[node_index];
    unsigned char *record = buffer + TA_TILING_SERIAL_HEADER_SIZE +
      (size_t) node_index * TA_TILING_SERIAL_NODE_STRUCT_SIZE;
    tiling_write_u32_le(record + 0, node->id);
    record[4] = (unsigned char) node->kind;
    record[5] = (unsigned char) node->split_direction;
    tiling_write_u16_le(record + 6, 0);
    tiling_write_u32_le(record + 8,
      tiling_float_bits(node->split_fraction));
    tiling_write_u32_le(record + 12,
      tiling_link_to_serial(node->parent));
    tiling_write_u32_le(record + 16,
      tiling_link_to_serial(node->first_child));
    tiling_write_u32_le(record + 20,
      tiling_link_to_serial(node->last_child));
    tiling_write_u32_le(record + 24,
      tiling_link_to_serial(node->next_sibling));
    tiling_write_u32_le(record + 28,
      tiling_link_to_serial(node->previous_sibling));
    tiling_write_u32_le(buffer + panel_type_offset +
      (size_t) node_index * 4u, node->panel.panel_type);
    tiling_write_u32_le(buffer + panel_id_offset +
      (size_t) node_index * 4u, node->panel.panel_id);
    tiling_write_u64_le(buffer + user_data_offset +
      (size_t) node_index * 8u, node->panel.user_data);
    tiling_write_u64_le(buffer + user_handle_offset +
      (size_t) node_index * 8u, node->panel.user_handle);
  }
  tiling_write_u32_le(buffer + 28, tiling_checksum(buffer, total_size));
  if (written_size) { *written_size = total_size; }
  return 1;
}

static int tiling_serial_link_valid_or_none(uint32_t value,
  uint32_t node_count)
{
  return value == TILING_SERIAL_NONE_INDEX || value < node_count;
}

static int tiling_validate_serialized(const unsigned char *buffer,
  uint32_t node_count, uint32_t root_index, uint32_t leaf_count)
{
  uint32_t node_index;
  uint32_t counted_leaves = 0;
  for (node_index = 0; node_index < node_count; node_index++) {
    const unsigned char *record = tiling_serial_record(buffer, node_index);
    const unsigned char *parent_record;
    uint32_t id = tiling_read_u32_le(record + 0);
    unsigned char kind = record[4];
    unsigned char direction = record[5];
    uint16_t flags = tiling_read_u16_le(record + 6);
    float fraction = tiling_bits_float(tiling_read_u32_le(record + 8));
    uint32_t parent = tiling_read_u32_le(record + 12);
    uint32_t first_child = tiling_read_u32_le(record + 16);
    uint32_t last_child = tiling_read_u32_le(record + 20);
    uint32_t next_sibling = tiling_read_u32_le(record + 24);
    uint32_t previous_sibling = tiling_read_u32_le(record + 28);
    uint32_t other_index;
    if (flags != 0 || id == 0) { return 0; }
    if (kind != TA_TILING_NODE_LEAF && kind != TA_TILING_NODE_SPLIT) {
      return 0;
    }
    if (direction > TA_TILING_SPLIT_VERTICAL) { return 0; }
    if (!isfinite(fraction) || fraction < 0.0f || fraction > 1.0f) {
      return 0;
    }
    for (other_index = 0; other_index < node_index; other_index++) {
      const unsigned char *other_record =
        tiling_serial_record(buffer, other_index);
      if (tiling_read_u32_le(other_record + 0) == id) { return 0; }
    }
    if (!tiling_serial_link_valid_or_none(first_child, node_count) ||
        !tiling_serial_link_valid_or_none(last_child, node_count) ||
        !tiling_serial_link_valid_or_none(next_sibling, node_count) ||
        !tiling_serial_link_valid_or_none(previous_sibling, node_count) ||
        (parent != TILING_SERIAL_NONE_INDEX && parent >= node_count)) {
      return 0;
    }
    if (next_sibling != TILING_SERIAL_NONE_INDEX) {
      const unsigned char *sibling_record;
      if (next_sibling >= node_count || next_sibling == node_index) {
        return 0;
      }
      sibling_record = tiling_serial_record(buffer, next_sibling);
      if (tiling_read_u32_le(sibling_record + 28) != node_index ||
          tiling_read_u32_le(sibling_record + 12) != parent) {
        return 0;
      }
    }
    if (previous_sibling != TILING_SERIAL_NONE_INDEX) {
      const unsigned char *sibling_record;
      if (previous_sibling >= node_count ||
          previous_sibling == node_index) {
        return 0;
      }
      sibling_record = tiling_serial_record(buffer, previous_sibling);
      if (tiling_read_u32_le(sibling_record + 24) != node_index ||
          tiling_read_u32_le(sibling_record + 12) != parent) {
        return 0;
      }
    }
    if (node_index == root_index) {
      if (parent != TILING_SERIAL_NONE_INDEX) { return 0; }
    } else {
      if (parent >= node_count || parent == node_index) { return 0; }
      parent_record = tiling_serial_record(buffer, parent);
      if (parent_record[4] != TA_TILING_NODE_SPLIT) { return 0; }
      if (tiling_read_u32_le(parent_record + 16) != node_index &&
          tiling_read_u32_le(parent_record + 20) != node_index) {
        return 0;
      }
      if (tiling_read_u32_le(parent_record + 16) == node_index &&
          previous_sibling != TILING_SERIAL_NONE_INDEX) {
        return 0;
      }
      if (tiling_read_u32_le(parent_record + 20) == node_index &&
          next_sibling != TILING_SERIAL_NONE_INDEX) {
        return 0;
      }
    }
    if (kind == TA_TILING_NODE_LEAF) {
      if (direction != TA_TILING_SPLIT_HORIZONTAL ||
          fraction != 0.0f ||
          first_child != TILING_SERIAL_NONE_INDEX ||
          last_child != TILING_SERIAL_NONE_INDEX) {
        return 0;
      }
      counted_leaves++;
    } else {
      const unsigned char *first_record;
      const unsigned char *last_record;
      if (first_child == TILING_SERIAL_NONE_INDEX ||
          last_child == TILING_SERIAL_NONE_INDEX ||
          first_child >= node_count || last_child >= node_count ||
          first_child == last_child || first_child == node_index ||
          last_child == node_index) {
        return 0;
      }
      first_record = tiling_serial_record(buffer, first_child);
      last_record = tiling_serial_record(buffer, last_child);
      if (tiling_read_u32_le(first_record + 12) != node_index ||
          tiling_read_u32_le(last_record + 12) != node_index ||
          tiling_read_u32_le(first_record + 24) != last_child ||
          tiling_read_u32_le(last_record + 28) != first_child ||
          tiling_read_u32_le(first_record + 28) != TILING_SERIAL_NONE_INDEX ||
          tiling_read_u32_le(last_record + 24) != TILING_SERIAL_NONE_INDEX) {
        return 0;
      }
    }
  }
  if (counted_leaves != leaf_count) { return 0; }
  {
    uint32_t current = root_index;
    uint32_t visited = 0;
    while (current != TILING_SERIAL_NONE_INDEX) {
      const unsigned char *record;
      uint32_t walk;
      uint32_t climb_steps = 0;
      uint32_t next = TILING_SERIAL_NONE_INDEX;
      if (current >= node_count || visited >= node_count) { return 0; }
      visited++;
      record = tiling_serial_record(buffer, current);
      if (record[4] == TA_TILING_NODE_SPLIT) {
        uint32_t first_child = tiling_read_u32_le(record + 16);
        if (first_child != TILING_SERIAL_NONE_INDEX) {
          current = first_child;
          continue;
        }
      }
      walk = current;
      while (walk != TILING_SERIAL_NONE_INDEX) {
        const unsigned char *walk_record;
        uint32_t sibling;
        if (walk >= node_count || climb_steps >= node_count) { return 0; }
        walk_record = tiling_serial_record(buffer, walk);
        sibling = tiling_read_u32_le(walk_record + 24);
        if (sibling != TILING_SERIAL_NONE_INDEX) {
          next = sibling;
          break;
        }
        walk = tiling_read_u32_le(walk_record + 12);
        climb_steps++;
      }
      current = next;
    }
    if (visited != node_count) { return 0; }
  }
  return 1;
}

int ta_tiling_deserialize(ta_TilingTree *tree, const unsigned char *buffer,
  size_t length)
{
  uint32_t magic;
  uint16_t version;
  uint16_t header_size;
  uint32_t node_count;
  uint32_t leaf_count;
  uint32_t root_index;
  uint32_t payload_size;
  uint32_t reserved;
  uint32_t stored_checksum;
  uint64_t expected_payload;
  const unsigned char *metadata_base;
  const unsigned char *panel_type_array;
  const unsigned char *panel_id_array;
  const unsigned char *user_data_array;
  const unsigned char *user_handle_array;
  uint32_t node_index;
  uint32_t maximum_id = 0;
  if (!tree || !buffer) { return 0; }
  if (length < TA_TILING_SERIAL_HEADER_SIZE) { return 0; }
  magic = tiling_read_u32_le(buffer + 0);
  version = tiling_read_u16_le(buffer + 4);
  header_size = tiling_read_u16_le(buffer + 6);
  node_count = tiling_read_u32_le(buffer + 8);
  leaf_count = tiling_read_u32_le(buffer + 12);
  root_index = tiling_read_u32_le(buffer + 16);
  payload_size = tiling_read_u32_le(buffer + 20);
  reserved = tiling_read_u32_le(buffer + 24);
  stored_checksum = tiling_read_u32_le(buffer + 28);
  if (magic != TA_TILING_SERIAL_MAGIC ||
      version != TA_TILING_SERIAL_VERSION ||
      header_size != TA_TILING_SERIAL_HEADER_SIZE ||
      reserved != 0) {
    return 0;
  }
  if (stored_checksum != tiling_checksum(buffer, length)) { return 0; }
  expected_payload = (uint64_t) node_count * TILING_SERIAL_NODE_BYTES;
  if ((uint64_t) payload_size != expected_payload) { return 0; }
  if ((uint64_t) TA_TILING_SERIAL_HEADER_SIZE + expected_payload !=
      (uint64_t) length) {
    return 0;
  }
  if (node_count > (uint32_t) INT_MAX) { return 0; }
  if (node_count > 0) {
    if (!tree->nodes || tree->capacity <= 0 ||
        node_count > (uint32_t) tree->capacity) {
      return 0;
    }
  }
  if (node_count == 0) {
    if (root_index != TILING_SERIAL_NONE_INDEX || leaf_count != 0) {
      return 0;
    }
  } else {
    if (root_index >= node_count) { return 0; }
    if (leaf_count == 0 || leaf_count > node_count) { return 0; }
    if (!tiling_validate_serialized(buffer, node_count, root_index,
        leaf_count)) {
      return 0;
    }
  }

  if (tree->nodes && tree->capacity > 0) {
    memset(tree->nodes, 0,
      sizeof(*tree->nodes) * (size_t) tree->capacity);
  }
  if (node_count == 0) {
    tree->node_count = 0;
    tree->root = TA_TILING_NODE_NONE;
    tree->next_id = 1;
    return 1;
  }
  metadata_base = tiling_serial_metadata(buffer, node_count);
  panel_type_array = metadata_base;
  panel_id_array = panel_type_array + (size_t) node_count * 4u;
  user_data_array = panel_id_array + (size_t) node_count * 4u;
  user_handle_array = user_data_array + (size_t) node_count * 8u;
  for (node_index = 0; node_index < node_count; node_index++) {
    const unsigned char *record = tiling_serial_record(buffer, node_index);
    ta_TilingNode *node = &tree->nodes[node_index];
    node->id = tiling_read_u32_le(record + 0);
    node->kind = record[4] == TA_TILING_NODE_LEAF
      ? TA_TILING_NODE_LEAF : TA_TILING_NODE_SPLIT;
    node->split_direction = record[5] == TA_TILING_SPLIT_VERTICAL
      ? TA_TILING_SPLIT_VERTICAL : TA_TILING_SPLIT_HORIZONTAL;
    node->split_fraction = tiling_bits_float(tiling_read_u32_le(record + 8));
    node->parent = tiling_serial_to_link(tiling_read_u32_le(record + 12));
    node->first_child =
      tiling_serial_to_link(tiling_read_u32_le(record + 16));
    node->last_child = tiling_serial_to_link(tiling_read_u32_le(record + 20));
    node->next_sibling =
      tiling_serial_to_link(tiling_read_u32_le(record + 24));
    node->previous_sibling =
      tiling_serial_to_link(tiling_read_u32_le(record + 28));
    node->panel.panel_type =
      tiling_read_u32_le(panel_type_array + (size_t) node_index * 4u);
    node->panel.panel_id =
      tiling_read_u32_le(panel_id_array + (size_t) node_index * 4u);
    node->panel.user_data =
      tiling_read_u64_le(user_data_array + (size_t) node_index * 8u);
    node->panel.user_handle =
      tiling_read_u64_le(user_handle_array + (size_t) node_index * 8u);
    node->rect = ta_rect(0, 0, 0, 0);
    if (node->id > maximum_id) { maximum_id = node->id; }
  }
  tree->node_count = (int) node_count;
  tree->root = (int) root_index;
  tree->next_id = maximum_id == UINT32_MAX ? 0u : maximum_id + 1u;
  return 1;
}
