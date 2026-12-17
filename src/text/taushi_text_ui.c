/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_text_ui.h"

#include <math.h>
#include <string.h>

struct ta_TextUi {
  ta_Backend *backend;
  ta_TextEngine *engine;
  ta_GlyphCache *glyphs;
  ta_FontFaceId face;
  ta_TextStyle style;
  ta_TextLayoutConstraints measure_constraints;
  float scale;
  float height;
  uint32_t page_capacity;
  ta_TextureId *page_textures;
  uint32_t *page_revisions;
  ta_TextureId *retired_textures;
  uint32_t retired_capacity;
  uint32_t retired_count;
  int last_error;
  ta_TextService service;
};

static int draw_text_cb(void *user, ta_Context *ctx, ta_Font font,
  const char *text, int len, ta_Vec2 pos, ta_Color color, ta_Rect bounds);

ta_TextUi *ta_text_ui_create(ta_MemoryArena *arena,
  const ta_TextUiConfig *config)
{
  ta_TextUi *ui;
  ta_FontMetrics metrics;
  size_t before;
  int res;

  if (!arena || !config || !config->backend || !config->engine ||
      !config->glyphs || config->face == TA_FONT_FACE_NONE ||
      config->size <= 0.0f || config->scale <= 0.0f ||
      config->page_capacity == 0) {
    return NULL;
  }
  before = ta_arena_pos(arena);
  ui = ta_push_struct(arena, ta_TextUi);
  if (!ui) { ta_arena_set_pos(arena, before); return NULL; }
  ui->page_textures = ta_push_array(arena, ta_TextureId,
    config->page_capacity);
  ui->page_revisions = ta_push_array(arena, uint32_t, config->page_capacity);
  ui->retired_capacity = config->page_capacity * 8u;
  if (ui->retired_capacity < 32u) { ui->retired_capacity = 32u; }
  ui->retired_textures = ta_push_array(arena, ta_TextureId,
    ui->retired_capacity);
  if (!ui->page_textures || !ui->page_revisions || !ui->retired_textures) {
    ta_arena_set_pos(arena, before);
    return NULL;
  }
  ui->backend = config->backend;
  ui->engine = config->engine;
  ui->glyphs = config->glyphs;
  ui->face = config->face;
  ui->style = ta_text_style_default(config->face, config->size);
  ui->measure_constraints = ta_text_constraints_default();
  ui->scale = config->scale;
  ui->page_capacity = config->page_capacity;
  ui->last_error = TA_TEXT_OK;
  res = ta_text_face_metrics(ui->engine, ui->face, config->size, &metrics);
  if (res != TA_TEXT_OK) {
    ta_arena_set_pos(arena, before);
    return NULL;
  }
  ui->height = ceilf(metrics.ascent + metrics.descent + metrics.leading);
  if (ui->height < 1.0f) { ui->height = 1.0f; }
  ui->service.user = ui;
  ui->service.draw_text = draw_text_cb;
  ui->service.draw_icon = NULL;
  return ui;
}

void ta_text_ui_destroy(ta_TextUi *ui) {
  uint32_t i;
  if (!ui) { return; }
  if (ui->backend && ui->backend->vt) {
    for (i = 0; i < ui->page_capacity; i++) {
      if (ui->page_textures[i]) {
        ui->backend->vt->destroy_texture(ui->backend, ui->page_textures[i]);
        ui->page_textures[i] = 0;
      }
    }
    for (i = 0; i < ui->retired_count; i++) {
      if (ui->retired_textures[i]) {
        ui->backend->vt->destroy_texture(ui->backend,
          ui->retired_textures[i]);
        ui->retired_textures[i] = 0;
      }
    }
    ui->retired_count = 0;
  }
}

void ta_text_ui_begin_frame(ta_TextUi *ui) {
  uint32_t i;
  if (!ui) { return; }
  ui->last_error = TA_TEXT_OK;
  if (ui->backend && ui->backend->vt) {
    for (i = 0; i < ui->retired_count; i++) {
      if (ui->retired_textures[i]) {
        ui->backend->vt->destroy_texture(ui->backend,
          ui->retired_textures[i]);
        ui->retired_textures[i] = 0;
      }
    }
  }
  ui->retired_count = 0;
  ta_glyph_cache_begin_frame(ui->glyphs);
  ta_text_engine_begin_frame(ui->engine);
}

int ta_text_ui_last_error(const ta_TextUi *ui) {
  return ui ? ui->last_error : TA_TEXT_ERROR_INVALID;
}

static ta_TextLayoutDesc ui_layout_desc(ta_TextUi *ui, const char *text,
  uint32_t length, const ta_TextLayoutConstraints *constraints)
{
  ta_TextLayoutDesc desc;
  memset(&desc, 0, sizeof(desc));
  desc.text = text;
  desc.length = length;
  desc.base_style = ui->style;
  desc.constraints = *constraints;
  return desc;
}

int ta_text_ui_width(ta_TextUi *ui, const char *text, int length) {
  ta_TextLayoutDesc desc;
  ta_TextLayoutId id;
  const ta_TextLayout *layout;
  if (!ui) { return 0; }
  if (length < 0) { length = text ? (int) strlen(text) : 0; }
  if (length == 0) { return 0; }
  desc = ui_layout_desc(ui, text, (uint32_t) length,
    &ui->measure_constraints);
  id = ta_text_layout_get(ui->engine, &desc);
  if (id == TA_TEXT_LAYOUT_NONE) {
    ui->last_error = ta_text_engine_last_error(ui->engine);
    return 0;
  }
  layout = ta_text_layout_ptr(ui->engine, id);
  if (!layout) { ui->last_error = TA_TEXT_ERROR_INVALID; return 0; }
  return (int) ceilf(layout->width);
}

int ta_text_ui_height(ta_TextUi *ui) {
  return ui ? (int) ui->height : 0;
}

static int ensure_page(ta_TextUi *ui, uint32_t page) {
  ta_GlyphPageInfo info;
  ta_TextureId texture = 0;
  ta_TextureDesc desc;
  if (page >= ui->page_capacity) {
    ui->last_error = TA_TEXT_ERROR_CAPACITY;
    return 0;
  }
  if (!ta_glyph_cache_page_info(ui->glyphs, page, &info)) {
    ui->last_error = ta_glyph_cache_last_error(ui->glyphs);
    return 0;
  }
  if (ui->page_textures[page] != 0 &&
      ui->page_revisions[page] == info.revision) {
    return 1;
  }
  /* A page that already has a texture uploads only the dirty rectangle in
  ** place; whole-texture churn is reserved for first use and full resets. */
  if (ui->page_textures[page] != 0 &&
      ui->backend->vt->update_texture && info.dirty &&
      info.dirty_w > 0 && info.dirty_h > 0) {
    ta_TextureUpdate update;
    update.x = info.dirty_x;
    update.y = info.dirty_y;
    update.w = info.dirty_w;
    update.h = info.dirty_h;
    update.stride = (int) info.pitch;
    update.pixels = info.pixels + (size_t) info.dirty_y * info.pitch +
      (size_t) info.dirty_x;
    if (ui->backend->vt->update_texture(ui->backend,
        ui->page_textures[page], &update)) {
      ui->page_revisions[page] = info.revision;
      ta_glyph_cache_page_clean(ui->glyphs, page);
      return 1;
    }
  }
  memset(&desc, 0, sizeof(desc));
  desc.width = (int) info.width;
  desc.height = (int) info.height;
  desc.format = info.format == TA_GLYPH_FORMAT_RGBA8
    ? TA_TEXTURE_RGBA8 : TA_TEXTURE_R8;
  desc.flags = TA_TEXTURE_SMOOTH;
  desc.native = (void*) info.pixels;
  if (!ui->backend->vt->create_texture(ui->backend, &desc, &texture)) {
    ui->last_error = TA_TEXT_ERROR_BACKEND;
    return 0;
  }
  if (ui->page_textures[page] != 0) {
    if (ui->retired_count >= ui->retired_capacity) {
      ui->backend->vt->destroy_texture(ui->backend, texture);
      ui->last_error = TA_TEXT_ERROR_CAPACITY;
      return 0;
    }
    ui->retired_textures[ui->retired_count++] = ui->page_textures[page];
  }
  ui->page_textures[page] = texture;
  ui->page_revisions[page] = info.revision;
  ta_glyph_cache_page_clean(ui->glyphs, page);
  return 1;
}

static int draw_text_cb(void *user, ta_Context *ctx, ta_Font font,
  const char *text, int len, ta_Vec2 pos, ta_Color color, ta_Rect bounds)
{
  ta_TextUi *ui = (ta_TextUi*) user;
  ta_TextLayoutDesc desc;
  ta_TextLayoutId id;
  const ta_TextLayout *layout;
  ta_Glyph pending[128];
  uint32_t pending_count = 0;
  uint32_t current_page = TA_GLYPH_PAGE_NONE;
  ta_TextureId current_texture = 0;
  uint32_t current_revision = 0;
  ta_Color current_color = color;
  ta_Rect expanded = bounds;
  uint32_t i;
  (void) font;
  if (!ui) { return 0; }
  if (len < 0) { len = text ? (int) strlen(text) : 0; }
  if (len == 0) { return 1; }
  desc = ui_layout_desc(ui, text, (uint32_t) len, &ui->measure_constraints);
  id = ta_text_layout_get(ui->engine, &desc);
  if (id == TA_TEXT_LAYOUT_NONE) {
    ui->last_error = ta_text_engine_last_error(ui->engine);
    return 0;
  }
  layout = ta_text_layout_ptr(ui->engine, id);
  if (!layout) { ui->last_error = TA_TEXT_ERROR_INVALID; return 0; }
  expanded.x -= 3;
  expanded.y -= 3;
  expanded.w += 6;
  expanded.h += 6;

  for (i = 0; i < layout->glyph_count; i++) {
    const ta_TextGlyph *glyph = &layout->glyphs[i];
    ta_FontFaceId glyph_face = glyph->face ? glyph->face : ui->face;
    ta_GlyphQuad quad;
    ta_Glyph *out;
    int res = ta_glyph_cache_get(ui->glyphs, glyph_face, glyph->glyph,
      ui->style.size, ui->scale, &quad);
    if (res != TA_TEXT_OK) {
      ui->last_error = res;
      return 0;
    }
    if (quad.page == TA_GLYPH_PAGE_NONE ||
        quad.width == 0 || quad.height == 0) {
      continue;
    }
    if (quad.page != current_page) {
      if (pending_count > 0) {
        ta_push_glyphs(ctx, expanded, current_texture, current_color,
          pending, (int) pending_count);
        ta_texture_used(ctx, current_texture, current_revision);
        pending_count = 0;
      }
      if (!ensure_page(ui, quad.page)) { return 0; }
      current_page = quad.page;
      current_texture = ui->page_textures[quad.page];
      current_revision = ui->page_revisions[quad.page];
      current_color = quad.format == TA_GLYPH_FORMAT_RGBA8
        ? ta_color(255, 255, 255, 255) : color;
    }
    out = &pending[pending_count++];
    /* Snap quad edges once here, in device pixels, so the CPU reference
    ** backend and GPU backends paint the same logical rectangles. */
    {
      float origin_x = (float) pos.x + glyph->x +
        (float) quad.bearing_x / ui->scale;
      float origin_y = (float) pos.y + glyph->y -
        (float) quad.bearing_y / ui->scale;
      out->x = roundf(origin_x * ui->scale) / ui->scale;
      out->y = roundf(origin_y * ui->scale) / ui->scale;
      out->w = roundf((float) quad.width) / ui->scale;
      out->h = roundf((float) quad.height) / ui->scale;
    }
    out->u0 = quad.u0;
    out->v0 = quad.v0;
    out->u1 = quad.u1;
    out->v1 = quad.v1;
    if (pending_count == (uint32_t) (sizeof(pending) / sizeof(pending[0]))) {
      ta_push_glyphs(ctx, expanded, current_texture, current_color, pending,
        (int) pending_count);
      ta_texture_used(ctx, current_texture, current_revision);
      pending_count = 0;
    }
  }
  if (pending_count > 0) {
    ta_push_glyphs(ctx, expanded, current_texture, current_color, pending,
      (int) pending_count);
    ta_texture_used(ctx, current_texture, current_revision);
  }
  return 1;
}

int ta_text_ui_prewarm_ascii(ta_TextUi *ui) {
  char ascii[95];
  ta_TextLayoutDesc desc;
  ta_TextLayoutId id;
  const ta_TextLayout *layout;
  uint32_t i;
  if (!ui) { return 0; }
  for (i = 0; i < 95; i++) { ascii[i] = (char) (32 + i); }
  desc = ui_layout_desc(ui, ascii, 95, &ui->measure_constraints);
  id = ta_text_layout_get(ui->engine, &desc);
  if (id == TA_TEXT_LAYOUT_NONE) {
    ui->last_error = ta_text_engine_last_error(ui->engine);
    return 0;
  }
  layout = ta_text_layout_ptr(ui->engine, id);
  if (!layout) { ui->last_error = TA_TEXT_ERROR_INVALID; return 0; }
  for (i = 0; i < layout->glyph_count; i++) {
    ta_GlyphQuad quad;
    ta_FontFaceId glyph_face = layout->glyphs[i].face
      ? layout->glyphs[i].face : ui->face;
    int res = ta_glyph_cache_get(ui->glyphs, glyph_face,
      layout->glyphs[i].glyph, ui->style.size, ui->scale, &quad);
    if (res != TA_TEXT_OK) {
      ui->last_error = res;
      return 0;
    }
  }
  for (i = 0; i < ta_glyph_cache_page_count(ui->glyphs); i++) {
    if (!ensure_page(ui, i)) { return 0; }
  }
  return 1;
}

ta_TextService *ta_text_ui_service(ta_TextUi *ui) {
  return ui ? &ui->service : NULL;
}
