#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "taushi.h"
#include "taushi_gpu.h"

static int dummy_init(ta_Backend *b, const ta_SurfaceDesc *d) {
  (void) b; (void) d; return 1;
}
static void dummy_shutdown(ta_Backend *b) { (void) b; }
static int dummy_resize(ta_Backend *b, int w, int h, float s) {
  (void) b; (void) w; (void) h; (void) s; return 1;
}
static int dummy_create_texture(ta_Backend *b, const ta_TextureDesc *d,
  ta_TextureId *id) { (void) b; (void) d; (void) id; return 1; }
static void dummy_destroy_texture(ta_Backend *b, ta_TextureId id) {
  (void) b; (void) id;
}
static int dummy_update_texture(ta_Backend *b, ta_TextureId id,
  const ta_TextureUpdate *u) { (void) b; (void) id; (void) u; return 1; }
static int dummy_submit(ta_Backend *b, const ta_Frame *f, ta_PaintStats *s) {
  (void) b; (void) f; (void) s; return 0;
}
static int dummy_present(ta_Backend *b) { (void) b; return 1; }
static void dummy_invalidate(ta_Backend *b, ta_Rect r) { (void) b; (void) r; }

static ta_BackendVTable dummy_vtable = {
  TA_GPU_ABI_VERSION,
  "dummy",
  dummy_init,
  dummy_shutdown,
  dummy_resize,
  dummy_create_texture,
  dummy_destroy_texture,
  dummy_update_texture,
  dummy_submit,
  dummy_present,
  dummy_invalidate
};

int main(void) {
  ta_GpuCommand commands[16];
  ta_GpuCommand small[2];
  ta_GpuList list;
  ta_GpuList full;
  ta_Vertex vertices[8];
  ta_Glyph glyphs[4];
  ta_GpuCommand *cmd;
  ta_Rect rect = { 10, 20, 30, 40 };
  ta_Color color = { 1, 2, 3, 4 };
  ta_Backend backend;
  ta_SurfaceDesc surface;

  assert(sizeof(ta_GpuCommand) == TA_GPU_COMMAND_SIZE);
  assert(sizeof(ta_GpuCommand) == 64);
  assert(ta_gpu_pack_color(color) == 0x04030201u);

  ta_gpu_list_init(&list, commands, 16, vertices, 8, glyphs, 4);
  assert(list.command_count == 0);

  cmd = ta_gpu_rect(&list, rect, color, 3.0f);
  assert(cmd && cmd->type == TA_GPU_RECT);
  assert(cmd->x == 10 && cmd->y == 20 && cmd->w == 30 && cmd->h == 40);
  assert(cmd->color.r == 1 && cmd->color.a == 4);
  assert(cmd->p0 == 3.0f);
  assert(cmd->texture == TA_GPU_NO_TEXTURE);
  assert(cmd->reserved0 == 0 && cmd->reserved1 == 0);

  cmd = ta_gpu_circle(&list, rect, color);
  assert(cmd && cmd->type == TA_GPU_CIRCLE);
  cmd = ta_gpu_ring(&list, rect, color, 2.0f);
  assert(cmd && cmd->type == TA_GPU_RING && cmd->p0 == 2.0f);

  cmd = ta_gpu_texture(&list, rect, 7, color);
  assert(cmd && cmd->type == TA_GPU_TEXTURE);

  /* a full list rejects new commands and leaves its counters alone */
  ta_gpu_list_init(&full, small, 2, vertices, 8, glyphs, 4);
  assert(ta_gpu_rect(&full, rect, color, 0.0f));
  assert(ta_gpu_circle(&full, rect, color));
  assert(ta_gpu_texture(&full, rect, 7, color) == NULL);
  assert(full.command_count == 2);
  ta_gpu_list_reset(&full);

  ta_gpu_list_reset(&list);
  assert(list.command_count == 0 && list.vertex_count == 0 &&
    list.glyph_count == 0);

  cmd = ta_gpu_texture(&list, rect, 7, color);
  assert(cmd && cmd->texture == 7);
  assert(cmd->p0 == 0.0f && cmd->p1 == 0.0f);
  assert(cmd->p2 == 1.0f && cmd->p3 == 1.0f);

  cmd = ta_gpu_texture_uv(&list, rect, 8, color, 0.25f, 0.5f, 0.75f, 1.0f);
  assert(cmd && cmd->texture == 8);
  assert(cmd->p0 == 0.25f && cmd->p1 == 0.5f);
  assert(cmd->p2 == 0.75f && cmd->p3 == 1.0f);

  ta_gpu_list_reset(&list);
  {
    ta_Glyph g[2] = {
      { 0, 0, 8, 8, 0, 0, 0.5f, 0.5f },
      { 8, 0, 8, 8, 0, 0.5f, 0.5f, 1.0f }
    };
    cmd = ta_gpu_glyphs(&list, rect, 3, color, g, 2);
    assert(cmd && cmd->type == TA_GPU_GLYPHS);
    assert(cmd->data0 == 0 && cmd->data1 == 2);
    assert(list.glyph_count == 2);
    assert(list.glyphs[1].x == 8 && list.glyphs[1].v1 == 1.0f);
  }

  /* a failed command must roll back its vertex/glyph allocation */
  full.command_count = full.command_capacity;
  {
    ta_Glyph g = { 0, 0, 8, 8, 0, 0, 0.5f, 0.5f };
    cmd = ta_gpu_glyphs(&full, rect, 3, color, &g, 1);
    assert(cmd == NULL);
    assert(full.glyph_count == 0);
  }

  ta_gpu_list_reset(&list);
  {
    ta_Vertex v[3] = {
      { 0, 0, 0, 0, color },
      { 10, 0, 0, 0, color },
      { 0, 10, 0, 0, color }
    };
    cmd = ta_gpu_triangles(&list, rect, v, 3);
    assert(cmd && cmd->type == TA_GPU_TRIANGLES);
    assert(cmd->data0 == 0 && cmd->data1 == 3);
    assert(list.vertex_count == 3);
    cmd = ta_gpu_lines(&list, rect, v, 2, 1.5f);
    assert(cmd && cmd->type == TA_GPU_LINES && cmd->p0 == 1.5f);
    assert(cmd->data0 == 3 && cmd->data1 == 2);
  }

  ta_gpu_list_reset(&list);
  assert(ta_gpu_clip_push(&list, rect)->type == TA_GPU_CLIP_PUSH);
  assert(ta_gpu_clip_pop(&list)->type == TA_GPU_CLIP_POP);
  assert(ta_gpu_alpha_begin(&list, rect, 0.5f)->type == TA_GPU_ALPHA_BEGIN);
  assert(ta_gpu_alpha_end(&list)->type == TA_GPU_ALPHA_END);
  assert(ta_gpu_shapes_begin(&list, rect, color, color, 1.0f)->type ==
    TA_GPU_SHAPES_BEGIN);
  assert(ta_gpu_shapes_end(&list)->type == TA_GPU_SHAPES_END);
  assert(ta_gpu_transform_push(&list, rect,
    1.0f, 0.0f, 0.0f, 1.0f, 5.0f, 6.0f)->type == TA_GPU_TRANSFORM_PUSH);
  assert(ta_gpu_transform_pop(&list)->type == TA_GPU_TRANSFORM_POP);

  /* The builder patches group bounds from its children, so frames built with
  ** the public helpers pass the same group validation as core frames. */
  ta_gpu_list_reset(&list);
  {
    ta_GpuCommand *begin = ta_gpu_alpha_begin(&list,
      ta_rect(10, 10, 10, 10), 0.5f);
    ta_GpuCommand *child = ta_gpu_rect(&list, ta_rect(20, 20, 30, 40),
      color, 0.0f);
    ta_GpuCommand *end = ta_gpu_alpha_end(&list);
    ta_Frame built_frame;
    ta_PaintValidation built_validation;
    assert(begin && child && end);
    assert(begin->x == 10 && begin->y == 10);
    assert(begin->w == 40 && begin->h == 50);
    assert(end->x == 10 && end->y == 10);
    assert(end->w == 40 && end->h == 50);
    memset(&built_frame, 0, sizeof(built_frame));
    built_frame.commands = list.commands;
    built_frame.command_count = list.command_count;
    assert(ta_frame_validate(&built_frame,
      TA_FRAME_VALIDATE_GROUP_BOUNDS, &built_validation) ==
      TA_PAINT_STATUS_PAINTED);
  }

  ta_gpu_list_reset(&list);
  {
    ta_GpuCommand *begin = ta_gpu_shapes_begin(&list,
      ta_rect(10, 10, 10, 10), color, color, 2.0f);
    ta_GpuCommand *child = ta_gpu_rect(&list, ta_rect(20, 20, 10, 10),
      color, 0.0f);
    ta_GpuCommand *end = ta_gpu_shapes_end(&list);
    ta_Frame built_frame;
    ta_PaintValidation built_validation;
    assert(begin && child && end);
    assert(begin->x == 7 && begin->y == 7);
    assert(begin->w == 26 && begin->h == 26);
    memset(&built_frame, 0, sizeof(built_frame));
    built_frame.commands = list.commands;
    built_frame.command_count = list.command_count;
    assert(ta_frame_validate(&built_frame,
      TA_FRAME_VALIDATE_GROUP_BOUNDS, &built_validation) ==
      TA_PAINT_STATUS_PAINTED);
  }

  ta_gpu_list_reset(&list);
  {
    ta_GpuCommand *begin = ta_gpu_alpha_begin(&list,
      ta_rect(-2000000000, 0, 1, 1), 0.5f);
    ta_GpuCommand *child = ta_gpu_rect(&list,
      ta_rect(0, 0, 2000000000, 1), color, 0.0f);
    ta_GpuCommand *end = ta_gpu_alpha_end(&list);
    ta_Frame built_frame;
    ta_PaintValidation built_validation;
    assert(begin && child && end);
    assert(list.composition_overflow);
    assert(begin->w < 0 && begin->h < 0);
    assert(end->w < 0 && end->h < 0);
    memset(&built_frame, 0, sizeof(built_frame));
    built_frame.commands = list.commands;
    built_frame.command_count = list.command_count;
    assert(ta_frame_validate(&built_frame,
      TA_FRAME_VALIDATE_GROUP_BOUNDS, &built_validation) ==
      TA_PAINT_STATUS_ERROR_INVALID);
    assert(built_validation.reason == TA_PAINT_INVALID_BOUNDS);
  }

  {
    ta_Frame frame;
    ta_PaintValidation validation;
    ta_GpuCommand valid_commands[5];
    memset(&frame, 0, sizeof(frame));
    memset(valid_commands, 0, sizeof(valid_commands));
    valid_commands[0].type = TA_GPU_RECT;
    valid_commands[0].w = 20; valid_commands[0].h = 10;
    valid_commands[1].type = TA_GPU_CLIP_PUSH;
    valid_commands[2].type = TA_GPU_ALPHA_BEGIN;
    valid_commands[3].type = TA_GPU_ALPHA_END;
    valid_commands[4].type = TA_GPU_CLIP_POP;
    frame.commands = valid_commands;
    frame.command_count = 5;
    assert(ta_frame_validate(&frame, 0, &validation) ==
      TA_PAINT_STATUS_PAINTED);
    assert(validation.reason == TA_PAINT_VALID);

    frame.flags = TA_FRAME_INVALID;
    assert(ta_frame_validate(&frame, 0, &validation) ==
      TA_PAINT_STATUS_ERROR_INVALID);
    assert(validation.reason == TA_PAINT_INVALID_FRAME);
    frame.flags = 0;
    frame.failed = 1;
    assert(ta_frame_validate(&frame, 0, &validation) ==
      TA_PAINT_STATUS_ERROR_INVALID);
    assert(validation.reason == TA_PAINT_INVALID_FRAME);
    frame.failed = 0;

    /* an unclosed clip is caught at the end of the stream */
    valid_commands[1].type = TA_GPU_CLIP_PUSH;
    valid_commands[4].type = TA_GPU_RECT;
    assert(ta_frame_validate(&frame, 0, &validation) ==
      TA_PAINT_STATUS_ERROR_INVALID);
    assert(validation.reason == TA_PAINT_UNBALANCED_CLIP);

    /* an unmatched pop is caught at its command */
    valid_commands[1].type = TA_GPU_CLIP_POP;
    assert(ta_frame_validate(&frame, 0, &validation) ==
      TA_PAINT_STATUS_ERROR_INVALID);
    assert(validation.reason == TA_PAINT_UNBALANCED_CLIP);
    assert(validation.command_index == 1);

    valid_commands[1].type = TA_GPU_RECT;
    valid_commands[1].w = -1;
    assert(ta_frame_validate(&frame, 0, &validation) ==
      TA_PAINT_STATUS_ERROR_INVALID);
    assert(validation.reason == TA_PAINT_INVALID_BOUNDS);
    valid_commands[1].w = 1.0e30f;
    assert(ta_frame_validate(&frame, 0, &validation) ==
      TA_PAINT_STATUS_ERROR_INVALID);
    assert(validation.reason == TA_PAINT_INVALID_BOUNDS);
    valid_commands[1].x = 2000000000.0f;
    valid_commands[1].w = 2000000000.0f;
    assert(ta_frame_validate(&frame, 0, &validation) ==
      TA_PAINT_STATUS_ERROR_INVALID);
    assert(validation.reason == TA_PAINT_INVALID_BOUNDS);

    valid_commands[1].x = 0;
    valid_commands[1].w = 10;
    valid_commands[1].type = (ta_GpuCommandType) 100;
    assert(ta_frame_validate(&frame, 0, &validation) ==
      TA_PAINT_STATUS_ERROR_INVALID);
    assert(validation.reason == TA_PAINT_INVALID_COMMAND_TYPE);
    assert(ta_frame_validate(&frame, TA_FRAME_VALIDATE_ALLOW_CUSTOM,
      &validation) == TA_PAINT_STATUS_PAINTED);

    valid_commands[1].type = TA_GPU_GLYPHS;
    valid_commands[1].w = 10; valid_commands[1].h = 10;
    valid_commands[1].data0 = 0;
    valid_commands[1].data1 = 1;
    assert(ta_frame_validate(&frame, 0, &validation) ==
      TA_PAINT_STATUS_ERROR_INVALID);
    assert(validation.reason == TA_PAINT_INVALID_COMMAND_RANGE);

    /* A group must cover its children, or tiles can keep stale pixels. */
    {
      ta_GpuCommand group_commands[3];
      ta_Frame group_frame;
      memset(&group_frame, 0, sizeof(group_frame));
      memset(group_commands, 0, sizeof(group_commands));
      group_commands[0].type = TA_GPU_ALPHA_BEGIN;
      group_commands[0].x = 10; group_commands[0].y = 10;
      group_commands[0].w = 20; group_commands[0].h = 20;
      group_commands[1].type = TA_GPU_RECT;
      group_commands[1].x = 40; group_commands[1].y = 40;
      group_commands[1].w = 10; group_commands[1].h = 10;
      group_commands[2].type = TA_GPU_ALPHA_END;
      group_commands[2].x = 10; group_commands[2].y = 10;
      group_commands[2].w = 20; group_commands[2].h = 20;
      group_frame.commands = group_commands;
      group_frame.command_count = 3;
      assert(ta_frame_validate(&group_frame,
        TA_FRAME_VALIDATE_GROUP_BOUNDS, &validation) ==
        TA_PAINT_STATUS_ERROR_INVALID);
      assert(validation.reason == TA_PAINT_GROUP_BOUNDS);
      assert(validation.command_index == 2);
      group_commands[2].x = 10; group_commands[2].y = 10;
      group_commands[2].w = 40; group_commands[2].h = 40;
      group_commands[0].w = 40; group_commands[0].h = 40;
      assert(ta_frame_validate(&group_frame,
        TA_FRAME_VALIDATE_GROUP_BOUNDS, &validation) ==
        TA_PAINT_STATUS_PAINTED);
    }

    /* The union of children can exceed int range even when every individual
    ** right edge is representable. */
    {
      ta_GpuCommand wide_commands[4];
      ta_Frame wide_frame;
      memset(&wide_frame, 0, sizeof(wide_frame));
      memset(wide_commands, 0, sizeof(wide_commands));
      wide_commands[0].type = TA_GPU_ALPHA_BEGIN;
      wide_commands[0].w = 1; wide_commands[0].h = 1;
      wide_commands[1].type = TA_GPU_RECT;
      wide_commands[1].x = -2.0e9f; wide_commands[1].w = 2.0e9f;
      wide_commands[1].h = 1;
      wide_commands[2].type = TA_GPU_RECT;
      wide_commands[2].w = 2.0e9f; wide_commands[2].h = 1;
      wide_commands[3].type = TA_GPU_ALPHA_END;
      wide_commands[3].w = 1; wide_commands[3].h = 1;
      wide_frame.commands = wide_commands;
      wide_frame.command_count = 4;
      assert(ta_frame_validate(&wide_frame,
        TA_FRAME_VALIDATE_GROUP_BOUNDS, &validation) ==
        TA_PAINT_STATUS_ERROR_INVALID);
      assert(validation.reason == TA_PAINT_INVALID_BOUNDS);
    }

    /* Alpha and shape scopes must close in order, not interleave. */
    {
      ta_GpuCommand mixed_commands[4];
      ta_Frame mixed_frame;
      memset(&mixed_frame, 0, sizeof(mixed_frame));
      memset(mixed_commands, 0, sizeof(mixed_commands));
      mixed_commands[0].type = TA_GPU_SHAPES_BEGIN;
      mixed_commands[0].x = 0; mixed_commands[0].y = 0;
      mixed_commands[0].w = 100; mixed_commands[0].h = 100;
      mixed_commands[1].type = TA_GPU_ALPHA_BEGIN;
      mixed_commands[1].x = 0; mixed_commands[1].y = 0;
      mixed_commands[1].w = 100; mixed_commands[1].h = 100;
      mixed_commands[2].type = TA_GPU_SHAPES_END;
      mixed_commands[2].x = 0; mixed_commands[2].y = 0;
      mixed_commands[2].w = 100; mixed_commands[2].h = 100;
      mixed_commands[3].type = TA_GPU_ALPHA_END;
      mixed_commands[3].x = 0; mixed_commands[3].y = 0;
      mixed_commands[3].w = 100; mixed_commands[3].h = 100;
      mixed_frame.commands = mixed_commands;
      mixed_frame.command_count = 4;
      assert(ta_frame_validate(&mixed_frame, 0, &validation) ==
        TA_PAINT_STATUS_ERROR_INVALID);
      assert(validation.reason == TA_PAINT_UNBALANCED_GROUP);
      assert(validation.command_index == 2);
    }
  }

  backend.vt = &dummy_vtable;
  backend.user = NULL;
  surface.width = 800;
  surface.height = 600;
  surface.scale = 2.0f;
  surface.tile_size = 32;
  surface.vsync = 1;
  surface.color_space = TA_COLOR_SPACE_SRGB;
  assert(backend.vt->abi_version == TA_GPU_ABI_VERSION);
  assert(ta_backend_abi_compatible(backend.vt));
  {
    ta_BackendVTable bad = dummy_vtable;
    bad.abi_version = 0x00010001u;
    assert(!ta_backend_abi_compatible(&bad));
    bad.abi_version = 0x00030000u;
    assert(!ta_backend_abi_compatible(&bad));
  }
  assert(backend.vt->init(&backend, &surface) == 1);

  printf("gpu abi ok: %u-byte commands, %u command types\n",
    (unsigned) sizeof(ta_GpuCommand), (unsigned) TA_GPU_COUNT);
  return 0;
}
