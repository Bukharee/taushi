/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT License. See `LICENSE` for details.
*/

#ifndef TAUSHI_TILING_H
#define TAUSHI_TILING_H

#include <stddef.h>
#include <stdint.h>

#include "taushi_ui.h"

/*
** Persistent tiling tree.
**
** A binary split tree stored entirely in caller-owned fixed storage. Every
** operation, including layout, editing, iteration and serialization, works
** without heap allocation. Nodes hold generic panel metadata instead of
** pointers to application or widget state, so the tree can outlive a frame,
** persist across runs and be reused by any host.
**
** Split direction names the axis along which the two children are placed:
**
**   TA_TILING_SPLIT_HORIZONTAL  first and second child sit side by side
**                               (the divider between them is vertical)
**   TA_TILING_SPLIT_VERTICAL    first and second child stack top to bottom
**                               (the divider between them is horizontal)
**
** A split stores the first child's share of the usable main axis as a
** fraction in [0, 1]. Layout and resize helpers clamp the effective share by
** a minimum fraction and minimum pane size without rewriting the stored
** fraction unless the caller asks to change it.
*/

#define TA_TILING_NODE_NONE (-1)
#define TA_TILING_DEFAULT_MINIMUM_FRACTION 0.05f
#define TA_TILING_DEFAULT_SPLITTER_SIZE 8

/* Fixed serialization format constants. The byte stream is little-endian:
** one 32-byte header, `node_count` 32-byte structural node records, then
** four parallel metadata arrays (`panel_type` and `panel_id` as uint32,
** `user_data` and `user_handle` as uint64). Header bytes 28..31 hold a
** 32-bit FNV-1a checksum of every stream byte except those four bytes. */
#define TA_TILING_SERIAL_MAGIC 0x474C5454u /* "TTLG" in file byte order */
#define TA_TILING_SERIAL_VERSION 1u
#define TA_TILING_SERIAL_HEADER_SIZE 32u
#define TA_TILING_SERIAL_NODE_STRUCT_SIZE 32u
#define TA_TILING_SERIAL_NODE_METADATA_SIZE 24u

typedef enum {
  TA_TILING_SPLIT_HORIZONTAL = 0,
  TA_TILING_SPLIT_VERTICAL = 1
} ta_TilingSplitDirection;

typedef enum {
  TA_TILING_NODE_EMPTY = 0,
  TA_TILING_NODE_LEAF = 1,
  TA_TILING_NODE_SPLIT = 2
} ta_TilingNodeKind;

/* Generic per-panel metadata. The fields are opaque to the tiling tree and
** are copied and serialized verbatim. Handles replace pointers so a loaded
** layout stays valid across runs. */
typedef struct {
  uint32_t panel_type;
  uint32_t panel_id;
  uint64_t user_data;
  uint64_t user_handle;
} ta_TilingPanel;

typedef struct {
  uint32_t id;
  ta_TilingNodeKind kind;
  ta_TilingSplitDirection split_direction;
  float split_fraction;
  int parent;
  int first_child;
  int last_child;
  int next_sibling;
  int previous_sibling;
  ta_TilingPanel panel;
  /* Filled by ta_tiling_layout(); not serialized. */
  ta_Rect rect;
} ta_TilingNode;

/*
** Tree state. Zero-initialized storage is a valid empty tree; call
** ta_tiling_init() with caller-owned nodes before creating panels. Node
** links are indices into `nodes`, except that public identifiers are the
** stable `ta_TilingNode.id` values returned by create and split.
*/
typedef struct {
  ta_TilingNode *nodes;
  int capacity;
  int node_count;
  int root;
  uint32_t next_id;
} ta_TilingTree;

typedef struct {
  /* Each side of a split keeps at least this share of the usable main axis.
  ** Values outside [0, 0.5] are clamped. A NULL options pointer uses
  ** TA_TILING_DEFAULT_MINIMUM_FRACTION, zero gap and zero pane minimum. */
  float minimum_fraction;
  /* Pixels reserved between the two children of a split. */
  int gap;
  /* Minimum pixel size for each child of a split. Zero disables the pixel
  ** minimum. When both minimums cannot fit, the space degrades in half. */
  int minimum_pane_size;
} ta_TilingLayoutOptions;

/*
** Callback for one leaf in visual order. `context` is NULL for
** ta_tiling_visit_leaves() and the caller's context for
** ta_tiling_emit_panels() and ta_tiling_host_render(). The callback can
** position a panel with ta_layout_set_next() and emit ta_begin_panel() /
** widgets / ta_end_panel() using `leaf->panel` and `rect`.
*/
typedef void (*ta_TilingPanelCallback)(ta_Context *context, void *user,
  const ta_TilingTree *tree, const ta_TilingNode *leaf, ta_Rect rect);

typedef struct {
  /* Hit strip thickness for interactive splitters. <= 0 uses
  ** TA_TILING_DEFAULT_SPLITTER_SIZE. */
  int splitter_thickness;
  /* TA_UI_SPLITTER_* flags forwarded to ta_ui_splitter(). */
  int splitter_flags;
  /* Optional accessibility label forwarded to each splitter. */
  const char *splitter_label;
} ta_TilingHostOptions;

/*============================================================================
** lifecycle and lookup
**============================================================================*/

/* Bind caller-owned node storage to a tree and clear it. Returns nonzero on
** success. Capacity zero with NULL storage is allowed and represents an empty
** tree that can still hold a deserialized empty layout. */
int ta_tiling_init(ta_TilingTree *tree, ta_TilingNode *nodes, int capacity);

/* Clear all nodes and reset the identifier sequence. Storage remains bound. */
void ta_tiling_reset(ta_TilingTree *tree);

int ta_tiling_node_count(const ta_TilingTree *tree);
int ta_tiling_leaf_count(const ta_TilingTree *tree);

const ta_TilingNode *ta_tiling_root_node(const ta_TilingTree *tree);
const ta_TilingNode *ta_tiling_node_at(const ta_TilingTree *tree,
  int node_index);
const ta_TilingNode *ta_tiling_leaf_at(const ta_TilingTree *tree,
  int leaf_index);
int ta_tiling_leaf_node_index(const ta_TilingTree *tree, int leaf_index);

int ta_tiling_find_node_index(const ta_TilingTree *tree, uint32_t node_id);
const ta_TilingNode *ta_tiling_find_node_const(const ta_TilingTree *tree,
  uint32_t node_id);
ta_TilingNode *ta_tiling_find_node(ta_TilingTree *tree, uint32_t node_id);

/*============================================================================
** edits
**============================================================================*/

/* Create the root leaf of an empty tree. `panel` may be NULL for zeroed
** metadata. Returns the new node id, or 0 on failure. */
uint32_t ta_tiling_create_root(ta_TilingTree *tree,
  const ta_TilingPanel *panel);

/* Split `leaf_id` into a new split node with the existing leaf as the first
** child and a new leaf as the second child. `fraction` is the first child's
** share and is normalized to [0, 1] (non-finite becomes 0.5). `new_panel` may
** be NULL for zeroed metadata. Returns the new second leaf's node id, or 0 on
** failure. The existing leaf keeps its id and metadata. */
uint32_t ta_tiling_split_leaf(ta_TilingTree *tree, uint32_t leaf_id,
  ta_TilingSplitDirection direction, float fraction,
  const ta_TilingPanel *new_panel);

/* Remove a leaf or an entire split subtree. When the removed node has a
** parent, the parent split collapses and the sibling takes its place.
** Removing the root clears the tree. Returns nonzero when the node existed. */
int ta_tiling_remove_node(ta_TilingTree *tree, uint32_t node_id);

/* Replace a leaf's panel metadata. `panel` may be NULL for zeroed metadata. */
int ta_tiling_replace_panel(ta_TilingTree *tree, uint32_t leaf_id,
  const ta_TilingPanel *panel);

/* Set a split node's stored fraction, normalized to [0, 1]. Non-finite values
** become 0.5. Rejects leaves and missing ids. */
int ta_tiling_set_split_fraction(ta_TilingTree *tree, uint32_t split_id,
  float fraction);

/* Same as ta_tiling_set_split_fraction() with the stored fraction clamped so
** neither side is smaller than `minimum_fraction` (itself clamped to
** [0, 0.5]). */
int ta_tiling_set_split_fraction_clamped(ta_TilingTree *tree,
  uint32_t split_id, float fraction, float minimum_fraction);

/*============================================================================
** layout and resize math
**============================================================================*/

/* Compute every live node's `rect` from `root_rect` without allocating.
** Returns 1 on success (including an empty tree) and 0 for invalid tree
** state. `root_rect` negative extents are treated as zero. */
int ta_tiling_layout(ta_TilingTree *tree, ta_Rect root_rect,
  const ta_TilingLayoutOptions *options);

/* Normalize a stored fraction to [0, 1]. Non-finite input becomes 0.5. */
float ta_tiling_normalize_fraction(float fraction);

/* Clamp a fraction to [minimum_fraction, 1 - minimum_fraction], where
** `minimum_fraction` is clamped to [0, 0.5]. */
float ta_tiling_clamp_fraction(float fraction, float minimum_fraction);

/* Clamp a first-pane pixel size for a split whose main axis is `total_size`
** with `gap` between children and the given pixel minimums. Non-finite or
** non-positive totals clamp to zero. When both minimums cannot fit, the result
** degrades proportionally between them. */
float ta_tiling_clamp_split_size(float size, float total_size, float gap,
  float minimum_first, float minimum_second);

/* Drag math for a splitter: move a pane from `start_fraction` by the pointer
** delta (pointer - start_pointer), clamp the resulting pixel size with the
** given gap and minimums, and return the new fraction. No state is mutated. */
float ta_tiling_drag_split_fraction(float start_fraction,
  float start_pointer, float pointer, float total_size, float gap,
  float minimum_first, float minimum_second);

/*============================================================================
** immediate-mode integration
**============================================================================*/

/* Compute layout, then invoke `callback` once per leaf in visual order with
** its computed rect. `context` passed to the callback is NULL. A NULL callback
** only performs layout. Returns 1 on success, 0 for invalid tree state. */
int ta_tiling_visit_leaves(ta_TilingTree *tree, ta_Rect root_rect,
  const ta_TilingLayoutOptions *options,
  ta_TilingPanelCallback callback, void *user);

/* Same as ta_tiling_visit_leaves(), but forwards `context` to the callback so
** the caller can emit ta_begin_panel()/widgets/ta_end_panel(). */
int ta_tiling_emit_panels(ta_Context *context, ta_TilingTree *tree,
  ta_Rect root_rect, const ta_TilingLayoutOptions *options,
  ta_TilingPanelCallback callback, void *user);

/* Layout the tree, invoke the callback for each leaf in visual order, and
** drive one taushi splitter for every internal split so drag, keyboard,
** double-click reset and accessibility resize update `split_fraction`.
** Call inside an open ta_begin()/ta_end() frame. If `ui` or its theme is NULL
** the panels are still emitted but splitters are skipped. `host_options` may
** be NULL. Returns 1 on success and 0 for invalid arguments. When
** `layout_changed_out` is non-NULL it receives nonzero if a split fraction
** changed this frame. */
int ta_tiling_host_render(ta_Context *context, const ta_Ui *ui,
  ta_TilingTree *tree, ta_Rect root_rect,
  const ta_TilingLayoutOptions *options,
  const ta_TilingHostOptions *host_options,
  ta_TilingPanelCallback callback, void *user,
  int *layout_changed_out);

/*============================================================================
** serialization
**============================================================================*/

/* Bytes required by ta_tiling_serialize(), or 0 when `tree` is NULL. */
size_t ta_tiling_serialized_size(const ta_TilingTree *tree);

/* Write the layout to a caller-provided fixed little-endian buffer. Returns
** nonzero on success; fails without writing past `capacity` when the buffer is
** too small or `buffer` is NULL. `written_size` may be NULL. */
int ta_tiling_serialize(const ta_TilingTree *tree, unsigned char *buffer,
  size_t capacity, size_t *written_size);

/* Validate and load a serialized layout into `tree`, replacing its current
** contents. The tree's node storage and capacity must remain bound. Rejects
** bad magic/version, truncated or trailing bytes, checksum mismatch, invalid
** node kinds, duplicate ids, broken links, cycles, disconnected nodes and
** leaf-count mismatches. On failure the existing tree is left untouched. */
int ta_tiling_deserialize(ta_TilingTree *tree, const unsigned char *buffer,
  size_t length);

#endif
