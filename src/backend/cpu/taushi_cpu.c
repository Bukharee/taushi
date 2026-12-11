/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <string.h>
#include <math.h>
#include "taushi_cpu.h"

typedef struct {
  ta_CpuBackend *cpu;
  ta_Rect clip;
  ta_Rect stack[32];
  int depth;
} CpuPaint;

static ta_Rect intersect(ta_Rect a, ta_Rect b) {
  int x1 = ta_max(a.x, b.x);
  int y1 = ta_max(a.y, b.y);
  int x2 = ta_min(a.x + a.w, b.x + b.w);
  int y2 = ta_min(a.y + a.h, b.y + b.h);
  if (x2 < x1) { x2 = x1; }
  if (y2 < y1) { y2 = y1; }
  return ta_rect(x1, y1, x2 - x1, y2 - y1);
}

static ta_Rect command_rect(const ta_GpuCommand *cmd) {
  return ta_rect((int) cmd->x, (int) cmd->y, (int) cmd->w, (int) cmd->h);
}

static void blend(ta_CpuBackend *cpu, int x, int y,
  int r, int g, int b, int a)
{
  unsigned *dst;
  unsigned d;
  int dr, dg, db;
  if (x < 0 || x >= cpu->width || y < 0 || y >= cpu->height || a <= 0) {
    return;
  }
  dst = &cpu->pixels[y * cpu->width + x];
  d = *dst;
  dr = (d >> 16) & 0xff;
  dg = (d >> 8) & 0xff;
  db = d & 0xff;
  if (a >= 255) {
    *dst = ((unsigned) 255 << 24) | ((unsigned) r << 16) |
           ((unsigned) g << 8) | (unsigned) b;
    return;
  }
  r = (r * a + dr * (255 - a)) / 255;
  g = (g * a + dg * (255 - a)) / 255;
  b = (b * a + db * (255 - a)) / 255;
  *dst = ((unsigned) 255 << 24) | ((unsigned) r << 16) |
         ((unsigned) g << 8) | (unsigned) b;
}

static ta_CpuTexture *find_texture(ta_CpuBackend *cpu, ta_TextureId id) {
  uint32_t index = id & 0xffffu;
  uint32_t generation = id >> 16;
  if (index == 0 || index > (uint32_t) cpu->texture_count) { return NULL; }
  if (cpu->textures[index - 1].width <= 0 ||
      cpu->texture_generations[index - 1] != generation) {
    return NULL;
  }
  return &cpu->textures[index - 1];
}

static void draw_glyphs(CpuPaint *p, const ta_Frame *frame,
  const ta_GpuCommand *cmd)
{
  ta_CpuTexture *tex = find_texture(p->cpu, cmd->texture);
  uint32_t i;
  if (!tex || !tex->pixels) { return; }
  for (i = 0; i < cmd->data1; i++) {
    uint32_t idx = cmd->data0 + i;
    const ta_Glyph *g;
    int x, y;
    if (idx >= frame->glyph_count) { break; }
    g = &frame->glyphs[idx];
    for (y = (int) g->y; y < (int) (g->y + g->h); y++) {
      for (x = (int) g->x; x < (int) (g->x + g->w); x++) {
        float u, v;
        int sx, sy;
        int cov;
        if (x < p->clip.x || x >= p->clip.x + p->clip.w ||
            y < p->clip.y || y >= p->clip.y + p->clip.h) {
          continue;
        }
        u = g->u0 + (g->u1 - g->u0) *
          (float) (x - (int) g->x + 0.5f) / g->w;
        v = g->v0 + (g->v1 - g->v0) *
          (float) (y - (int) g->y + 0.5f) / g->h;
        sx = (int) (u * tex->width);
        sy = (int) (v * tex->height);
        if (sx < 0 || sx >= tex->width || sy < 0 || sy >= tex->height) {
          continue;
        }
        if (tex->format == TA_TEXTURE_R8) {
          cov = ((const unsigned char*) tex->pixels)[sy * tex->width + sx];
          blend(p->cpu, x, y, cmd->color.r, cmd->color.g, cmd->color.b,
            cmd->color.a * cov / 255);
        } else if (tex->format == TA_TEXTURE_RGBA8 ||
                   tex->format == TA_TEXTURE_BGRA8) {
          const unsigned char *px =
            ((const unsigned char*) tex->pixels) + (sy * tex->width + sx) * 4;
          int r = px[0], g = px[1], b = px[2], a = px[3];
          if (tex->format == TA_TEXTURE_BGRA8) {
            int t = r; r = b; b = t;
          }
          blend(p->cpu, x, y, r * cmd->color.r / 255,
            g * cmd->color.g / 255, b * cmd->color.b / 255,
            a * cmd->color.a / 255);
        }
      }
    }
  }
}

static void draw_texture(CpuPaint *p, const ta_GpuCommand *cmd) {
  ta_CpuTexture *tex = find_texture(p->cpu, cmd->texture);
  int x, y;
  if (!tex || !tex->pixels) { return; }
  for (y = (int) cmd->y; y < (int) (cmd->y + cmd->h); y++) {
    for (x = (int) cmd->x; x < (int) (cmd->x + cmd->w); x++) {
      float u = cmd->p0 + (cmd->p2 - cmd->p0) *
        (float) (x - (int) cmd->x + 0.5f) / cmd->w;
      float v = cmd->p1 + (cmd->p3 - cmd->p1) *
        (float) (y - (int) cmd->y + 0.5f) / cmd->h;
      int sx, sy;
      if (x < p->clip.x || x >= p->clip.x + p->clip.w ||
          y < p->clip.y || y >= p->clip.y + p->clip.h) {
        continue;
      }
      sx = (int) (u * tex->width);
      sy = (int) (v * tex->height);
      if (sx < 0 || sx >= tex->width || sy < 0 || sy >= tex->height) {
        continue;
      }
      if (tex->format == TA_TEXTURE_R8) {
        int cov = ((const unsigned char*) tex->pixels)[sy * tex->width + sx];
        blend(p->cpu, x, y, cmd->color.r, cmd->color.g, cmd->color.b,
          cmd->color.a * cov / 255);
      } else {
        const unsigned char *px =
          ((const unsigned char*) tex->pixels) + (sy * tex->width + sx) * 4;
        int r = px[0], g = px[1], b = px[2], a = px[3];
        if (tex->format == TA_TEXTURE_BGRA8) {
          int t = r; r = b; b = t;
        }
        blend(p->cpu, x, y, r, g, b, a * cmd->color.a / 255);
      }
    }
  }
}

static void draw_rect(CpuPaint *p, const ta_GpuCommand *cmd) {
  int x, y;
  ta_Rect r = intersect(command_rect(cmd), p->clip);
  int x1 = r.x, y1 = r.y;
  int x2 = r.x + r.w, y2 = r.y + r.h;
  float cx = cmd->x + cmd->w * 0.5f;
  float cy = cmd->y + cmd->h * 0.5f;
  float hw = cmd->w * 0.5f;
  float hh = cmd->h * 0.5f;
  float rad = cmd->p0;
  if (rad > hw) { rad = hw; }
  if (rad > hh) { rad = hh; }
  for (y = y1; y < y2; y++) {
    for (x = x1; x < x2; x++) {
      if (rad > 0.0f) {
        float qx = (float) x + 0.5f - cx;
        float qy = (float) y + 0.5f - cy;
        float ax = qx < 0 ? -qx : qx;
        float ay = qy < 0 ? -qy : qy;
        float dx = ax - (hw - rad);
        float dy = ay - (hh - rad);
        if (dx > 0 && dy > 0) {
          if (dx * dx + dy * dy > rad * rad) { continue; }
        }
      }
      blend(p->cpu, x, y, cmd->color.r, cmd->color.g, cmd->color.b,
        cmd->color.a);
    }
  }
}

static void draw_circle(CpuPaint *p, const ta_GpuCommand *cmd, int ring) {
  int x, y;
  ta_Rect r = intersect(command_rect(cmd), p->clip);
  float cx = cmd->x + cmd->w * 0.5f;
  float cy = cmd->y + cmd->h * 0.5f;
  float rx = cmd->w * 0.5f;
  float ry = cmd->h * 0.5f;
  float thick = ring ? cmd->p0 : 0.0f;
  int x1 = r.x, y1 = r.y;
  int x2 = r.x + r.w, y2 = r.y + r.h;
  for (y = y1; y < y2; y++) {
    for (x = x1; x < x2; x++) {
      float dx = ((float) x + 0.5f - cx) / rx;
      float dy = ((float) y + 0.5f - cy) / ry;
      float d = dx * dx + dy * dy;
      if (d > 1.0f) { continue; }
      if (ring && thick > 0.0f) {
        float inner = 1.0f - thick / (rx < ry ? rx : ry);
        if (inner < 0.0f) { inner = 0.0f; }
        if (d < inner * inner) { continue; }
      }
      blend(p->cpu, x, y, cmd->color.r, cmd->color.g, cmd->color.b,
        cmd->color.a);
    }
  }
}

static void draw_diamond(CpuPaint *p, const ta_GpuCommand *cmd) {
  int x, y;
  float cx = cmd->x + cmd->w * 0.5f;
  float cy = cmd->y + cmd->h * 0.5f;
  ta_Rect r = intersect(command_rect(cmd), p->clip);
  int x1 = r.x, y1 = r.y;
  int x2 = r.x + r.w, y2 = r.y + r.h;
  for (y = y1; y < y2; y++) {
    for (x = x1; x < x2; x++) {
      float dx = fabsf((float) x + 0.5f - cx) / (cmd->w * 0.5f);
      float dy = fabsf((float) y + 0.5f - cy) / (cmd->h * 0.5f);
      if (dx + dy > 1.0f) { continue; }
      blend(p->cpu, x, y, cmd->color.r, cmd->color.g, cmd->color.b,
        cmd->color.a);
    }
  }
}

static void clear_rect(ta_CpuBackend *cpu, ta_Rect rect) {
  int x, y;
  rect = intersect(rect, ta_rect(0, 0, cpu->width, cpu->height));
  for (y = rect.y; y < rect.y + rect.h; y++) {
    for (x = rect.x; x < rect.x + rect.w; x++) {
      cpu->pixels[y * cpu->width + x] = 0;
    }
  }
}

static void replay(ta_CpuBackend *cpu, const ta_Frame *frame, ta_Rect tile) {
  CpuPaint p;
  uint32_t i;
  p.cpu = cpu;
  p.clip = tile;
  p.depth = 0;
  clear_rect(cpu, tile);

  for (i = 0; i < frame->command_count; i++) {
    const ta_GpuCommand *cmd = &frame->commands[i];
    switch (cmd->type) {
      case TA_GPU_CLIP_SET:
        p.clip = intersect(command_rect(cmd), tile);
        p.depth = 0;
        break;
      case TA_GPU_CLIP_PUSH:
        if (p.depth < (int) (sizeof(p.stack) / sizeof(p.stack[0]))) {
          p.stack[p.depth++] = p.clip;
        }
        p.clip = intersect(p.clip, command_rect(cmd));
        break;
      case TA_GPU_CLIP_POP:
        if (p.depth > 0) { p.clip = p.stack[--p.depth]; }
        break;
      case TA_GPU_RECT:
        draw_rect(&p, cmd);
        break;
      case TA_GPU_CIRCLE:
        draw_circle(&p, cmd, 0);
        break;
      case TA_GPU_RING:
        draw_circle(&p, cmd, 1);
        break;
      case TA_GPU_DIAMOND:
        draw_diamond(&p, cmd);
        break;
      case TA_GPU_TEXTURE:
        draw_texture(&p, cmd);
        break;
      case TA_GPU_GLYPHS:
        draw_glyphs(&p, frame, cmd);
        break;
      /* groups, alpha barriers and transforms are GPU-backend features for
      ** now; their children still draw normally in the CPU reference path */
      default:
        break;
    }
  }
}

static int cpu_init(ta_Backend *backend, const ta_SurfaceDesc *desc) {
  (void) backend;
  (void) desc;
  return 1;
}

static void cpu_shutdown(ta_Backend *backend) {
  (void) backend;
}

static int cpu_resize(ta_Backend *backend, int width, int height, float scale) {
  ta_CpuBackend *cpu = backend->user;
  (void) scale;
  if (!ta_cache_resize(&cpu->cache, width, height)) { return 0; }
  cpu->width = width;
  cpu->height = height;
  return 1;
}

static int cpu_create_texture(ta_Backend *backend,
  const ta_TextureDesc *desc, ta_TextureId *texture)
{
  ta_CpuBackend *cpu = backend->user;
  int i;
  for (i = 0; i < cpu->texture_count; i++) {
    if (cpu->textures[i].width == 0) { break; }
  }
  if (i == cpu->texture_count) {
    if (i >= TA_CPU_MAX_TEXTURES) { return 0; }
    cpu->texture_count++;
  }
  cpu->textures[i].width = desc->width;
  cpu->textures[i].height = desc->height;
  cpu->textures[i].format = desc->format;
  cpu->textures[i].pixels = desc->native;
  *texture = (ta_TextureId) ((cpu->texture_generations[i] << 16) |
    (uint32_t) (i + 1));
  return 1;
}

static void cpu_destroy_texture(ta_Backend *backend, ta_TextureId texture) {
  ta_CpuBackend *cpu = backend->user;
  {
    uint32_t index = texture & 0xffffu;
    uint32_t generation = texture >> 16;
    if (index > 0 && index <= (uint32_t) cpu->texture_count &&
        cpu->texture_generations[index - 1] == generation) {
      memset(&cpu->textures[index - 1], 0, sizeof(ta_CpuTexture));
      cpu->texture_generations[index - 1]++;
    }
  }
}

static int cpu_update_texture(ta_Backend *backend, ta_TextureId texture,
  const ta_TextureUpdate *update)
{
  (void) backend;
  (void) texture;
  (void) update;
  return 0;
}

static int is_draw_command(const ta_GpuCommand *cmd) {
  return cmd->type >= TA_GPU_RECT && cmd->type <= TA_GPU_TRIANGLES;
}

static int cpu_submit(ta_Backend *backend, const ta_Frame *frame,
  ta_PaintStats *stats)
{
  ta_CpuBackend *cpu = backend->user;
  int cursor = 0;
  int dirty;
  ta_Rect rect;
  uint32_t i;

  memset(stats, 0, sizeof(*stats));
  stats->tiles_total = (uint32_t) (cpu->cache.cols * cpu->cache.rows);
  if (frame->flags & TA_FRAME_FORCE_PAINT) {
    ta_cache_invalidate(&cpu->cache);
  }
  dirty = ta_cache_update(&cpu->cache, frame);
  if (dirty == 0) {
    stats->tiles_skipped = stats->tiles_total;
    return 0;
  }
  stats->tiles_painted = (uint32_t) dirty;
  stats->tiles_skipped = stats->tiles_total - (uint32_t) dirty;
  while (ta_cache_next_dirty(&cpu->cache, &cursor, &rect)) {
    replay(cpu, frame, rect);
  }
  for (i = 0; i < frame->command_count; i++) {
    if (is_draw_command(&frame->commands[i])) { stats->draw_calls++; }
  }
  stats->frame_id = frame->frame_id;
  stats->painted = 1;
  return 1;
}

static int cpu_present(ta_Backend *backend) {
  (void) backend;
  return 1;
}

static void cpu_invalidate(ta_Backend *backend, ta_Rect rect) {
  ta_CpuBackend *cpu = backend->user;
  ta_cache_invalidate_rect(&cpu->cache, rect);
}

static ta_BackendVTable cpu_vtable = {
  TA_GPU_ABI_VERSION,
  "cpu",
  cpu_init,
  cpu_shutdown,
  cpu_resize,
  cpu_create_texture,
  cpu_destroy_texture,
  cpu_update_texture,
  cpu_submit,
  cpu_present,
  cpu_invalidate
};


int ta_cpu_backend_init(ta_CpuBackend *cpu, unsigned *pixels,
  int width, int height, int tile_size,
  ta_CacheTile *tiles, int tile_capacity)
{
  memset(cpu, 0, sizeof(*cpu));
  cpu->pixels = pixels;
  cpu->width = width;
  cpu->height = height;
  cpu->tiles = tiles;
  cpu->tile_capacity = tile_capacity;
  cpu->tile_size = tile_size > 0 ? tile_size : TA_CACHE_TILE_SIZE;
  if (!ta_cache_init(&cpu->cache, width, height, cpu->tile_size,
      tiles, tile_capacity)) {
    return 0;
  }
  cpu->backend.vt = &cpu_vtable;
  cpu->backend.user = cpu;
  return 1;
}


ta_Backend *ta_cpu_backend(ta_CpuBackend *cpu) {
  return &cpu->backend;
}
