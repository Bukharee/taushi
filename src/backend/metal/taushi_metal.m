/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "taushi_metal.h"
#include "taushi.h"
#include "taushi_cache.h"
#include "taushi_metal_shaders.h"

#define TA_METAL_FRAME_SLOTS 3
#define TA_METAL_COMPUTE_TEXTURE_SLOTS 64u
/* R8 textures are expanded to RGBA on upload. The editor's 2048x2048 glyph
** atlas needs 16 MiB expanded; keep headroom for one image upload too. */
#define TA_METAL_UPLOAD_SCRATCH (32u * 1024u * 1024u)

typedef struct {
  float x, y;
  float u, v;
  float r, g, b, a;
  float shape_type, shape_p0, shape_p1, shape_p2;
} TaMetalVertex;

typedef struct {
  __unsafe_unretained id<MTLTexture> texture;
  ta_Rect scissor;
  uint32_t first;
  uint32_t count;
  uint32_t linear;
} TaMetalDraw;

typedef struct {
  uint32_t cmd_count, glyph_count, vert_count, tex_count;
  uint32_t tile_size, cols, rows, width, height, valid;
} TaCacheParams;

/* Must match `struct Params` in taushi_metal_shaders.h. */
typedef struct {
  uint32_t command_count, glyph_count, vertex_count, texture_count;
  uint32_t tile_size, cols, rows, width, height;
  uint32_t dirty_x, dirty_y, dirty_cols, dirty_rows;
  uint32_t commands_per_tile, coarse_shift;
  uint32_t coarse_cols, coarse_rows, coarse_words;
  uint32_t allow_solid;
  uint32_t reserved0, reserved1, reserved2;
} TaComputeParams;

/* Must match `struct TileHeader` in taushi_metal_shaders.h. */
typedef struct {
  uint32_t count, overflow, draws, solid;
} TaTileHeader;

/* Must match `struct PaintCommand` in taushi_metal_shaders.h. The float4
** members come first so the Metal struct needs no interior alignment padding. */
typedef struct {
  float rect[4];
  float params[4];
  uint32_t type, flags, color, texture, data0, data1;
  uint32_t reserved0, reserved1;
} TaPaintCommand;

typedef struct { int32_t x, y, z, w; } TaInt4;
typedef struct { float x, y, z, w; } TaFloat4;

enum {
  TA_METAL_FLAG_OPAQUE = 1u << 0,
  TA_METAL_FLAG_DYNAMIC = 1u << 1,
  TA_METAL_FLAG_NOCACHE = 1u << 2,
  TA_METAL_FLAG_TRANSFORMED = 1u << 3,
  TA_METAL_FLAG_INVERTIBLE = 1u << 4,
  TA_METAL_FLAG_TEXTURED = 1u << 5,
  TA_METAL_FLAG_INSIDE_GROUP = 1u << 6
};

static uint32_t metal_float_bits(float value) {
  uint32_t bits;
  memcpy(&bits, &value, sizeof(bits));
  return bits;
}

static float metal_bits_float(uint32_t bits) {
  float value;
  memcpy(&value, &bits, sizeof(value));
  return value;
}

static uint32_t metal_hash_value(uint32_t hash_value, uint32_t value) {
  return (hash_value ^ value) * 16777619u;
}

static uint32_t metal_hash_float(uint32_t hash_value, float value) {
  return metal_hash_value(hash_value, metal_float_bits(value));
}

static TaInt4 metal_rect_of(const ta_GpuCommand *command) {
  int left = (int) command->x;
  int top = (int) command->y;
  TaInt4 rect = { left, top, left + (int) command->w, top + (int) command->h };
  return rect;
}

static TaInt4 metal_rect_intersect(TaInt4 first, TaInt4 second) {
  int min_x = first.x > second.x ? first.x : second.x;
  int min_y = first.y > second.y ? first.y : second.y;
  int max_x = first.z < second.z ? first.z : second.z;
  int max_y = first.w < second.w ? first.w : second.w;
  if (max_x < min_x) { max_x = min_x; }
  if (max_y < min_y) { max_y = min_y; }
  {
    TaInt4 rect = { min_x, min_y, max_x, max_y };
    return rect;
  }
}

static int metal_rect_overlaps(TaInt4 first, TaInt4 second) {
  return first.x < second.z && first.z > second.x &&
    first.y < second.w && first.w > second.y;
}

static void metal_dirty_union(TaInt4 *dirty, int *any, TaInt4 rect) {
  if (rect.z <= rect.x || rect.w <= rect.y) { return; }
  if (!*any) {
    *dirty = rect;
    *any = 1;
  } else {
    if (rect.x < dirty->x) { dirty->x = rect.x; }
    if (rect.y < dirty->y) { dirty->y = rect.y; }
    if (rect.z > dirty->z) { dirty->z = rect.z; }
    if (rect.w > dirty->w) { dirty->w = rect.w; }
  }
}

static TaFloat4 metal_transform_apply(TaFloat4 first, TaFloat4 second,
    float x, float y) {
  TaFloat4 point;
  point.x = first.x * x + first.z * y + second.x;
  point.y = first.y * x + first.w * y + second.y;
  point.z = 0.0f;
  point.w = 0.0f;
  return point;
}

static void metal_transform_compose(TaFloat4 *current0, TaFloat4 *current1,
    TaFloat4 next0, TaFloat4 next1) {
  TaFloat4 result0;
  TaFloat4 result1;
  result0.x = current0->x * next0.x + current0->z * next0.y;
  result0.y = current0->y * next0.x + current0->w * next0.y;
  result0.z = current0->x * next0.z + current0->z * next0.w;
  result0.w = current0->y * next0.z + current0->w * next0.w;
  result1.x = current0->x * next1.x + current0->z * next1.y + current1->x;
  result1.y = current0->y * next1.x + current0->w * next1.y + current1->y;
  result1.z = 0.0f;
  result1.w = 0.0f;
  *current0 = result0;
  *current1 = result1;
}

static TaInt4 metal_transform_bounds(TaInt4 rect, TaFloat4 first,
    TaFloat4 second, uint32_t width, uint32_t height, int invertible) {
  TaInt4 empty = { 0, 0, 0, 0 };
  TaFloat4 p0;
  TaFloat4 p1;
  TaFloat4 p2;
  TaFloat4 p3;
  float min_x, min_y, max_x, max_y;
  if (!invertible) { return empty; }
  p0 = metal_transform_apply(first, second, (float) rect.x, (float) rect.y);
  p1 = metal_transform_apply(first, second, (float) rect.z, (float) rect.y);
  p2 = metal_transform_apply(first, second, (float) rect.x, (float) rect.w);
  p3 = metal_transform_apply(first, second, (float) rect.z, (float) rect.w);
  min_x = fminf(fminf(p0.x, p1.x), fminf(p2.x, p3.x));
  min_y = fminf(fminf(p0.y, p1.y), fminf(p2.y, p3.y));
  max_x = fmaxf(fmaxf(p0.x, p1.x), fmaxf(p2.x, p3.x));
  max_y = fmaxf(fmaxf(p0.y, p1.y), fmaxf(p2.y, p3.y));
  {
    int left = (int) fminf(fmaxf(floorf(min_x), 0.0f), (float) width);
    int top = (int) fminf(fmaxf(floorf(min_y), 0.0f), (float) height);
    int right = (int) fminf(fmaxf(ceilf(max_x), 0.0f), (float) width);
    int bottom = (int) fminf(fmaxf(ceilf(max_y), 0.0f), (float) height);
    TaInt4 result;
    if (right < left) { right = left; }
    if (bottom < top) { bottom = top; }
    result.x = left; result.y = top; result.z = right; result.w = bottom;
    return result;
  }
}

static TaInt4 metal_expand_bounds(TaInt4 rect, int padding, uint32_t width,
    uint32_t height) {
  TaInt4 empty = { 0, 0, 0, 0 };
  int left, top, right, bottom;
  TaInt4 result;
  if (padding <= 0 || rect.z <= rect.x || rect.w <= rect.y) { return rect; }
  left = rect.x - padding > 0 ? rect.x - padding : 0;
  top = rect.y - padding > 0 ? rect.y - padding : 0;
  right = rect.z + padding < (int) width ? rect.z + padding : (int) width;
  bottom = rect.w + padding < (int) height ? rect.w + padding : (int) height;
  if (right <= left || bottom <= top) { return empty; }
  result.x = left; result.y = top; result.z = right; result.w = bottom;
  return result;
}

static int metal_is_shape(uint32_t type) {
  return type >= TA_GPU_RECT && type <= TA_GPU_DIAMOND;
}

static int metal_is_composition_boundary(uint32_t type) {
  return type == TA_GPU_SHAPES_BEGIN || type == TA_GPU_SHAPES_END ||
    type == TA_GPU_ALPHA_BEGIN || type == TA_GPU_ALPHA_END;
}

static int metal_style_padding(const ta_GpuCommand *command) {
  float radius = command->p0 > command->p1 ? command->p0 : command->p1;
  if (!(radius > 0.0f)) { return 0; }
  if (radius > 100000.0f) { radius = 100000.0f; }
  return (int) (radius + 0.999f) + 1;
}

static uint32_t metal_hash_command(const ta_GpuCommand *command,
    TaInt4 visible, TaInt4 clip, TaFloat4 forward0, TaFloat4 forward1,
    uint32_t flags, const ta_Frame *frame) {
  uint32_t hash_value = 2166136261u;
  uint32_t color_bits;
  memcpy(&color_bits, &command->color, sizeof(color_bits));
  hash_value = metal_hash_value(hash_value, command->type);
  hash_value = metal_hash_value(hash_value, command->flags);
  hash_value = metal_hash_float(hash_value, command->x);
  hash_value = metal_hash_float(hash_value, command->y);
  hash_value = metal_hash_float(hash_value, command->w);
  hash_value = metal_hash_float(hash_value, command->h);
  hash_value = metal_hash_value(hash_value, color_bits);
  hash_value = metal_hash_value(hash_value, command->texture);
  hash_value = metal_hash_float(hash_value, command->p0);
  hash_value = metal_hash_float(hash_value, command->p1);
  hash_value = metal_hash_float(hash_value, command->p2);
  hash_value = metal_hash_float(hash_value, command->p3);
  hash_value = metal_hash_value(hash_value, command->data0);
  hash_value = metal_hash_value(hash_value, command->data1);
  hash_value = metal_hash_float(hash_value, (float) visible.x);
  hash_value = metal_hash_float(hash_value, (float) visible.y);
  hash_value = metal_hash_float(hash_value, (float) (visible.z - visible.x));
  hash_value = metal_hash_float(hash_value, (float) (visible.w - visible.y));
  hash_value = metal_hash_float(hash_value, (float) clip.x);
  hash_value = metal_hash_float(hash_value, (float) clip.y);
  hash_value = metal_hash_float(hash_value, (float) (clip.z - clip.x));
  hash_value = metal_hash_float(hash_value, (float) (clip.w - clip.y));
  hash_value = metal_hash_float(hash_value, forward0.x);
  hash_value = metal_hash_float(hash_value, forward0.y);
  hash_value = metal_hash_float(hash_value, forward0.z);
  hash_value = metal_hash_float(hash_value, forward0.w);
  hash_value = metal_hash_float(hash_value, forward1.x);
  hash_value = metal_hash_float(hash_value, forward1.y);
  hash_value = metal_hash_value(hash_value, flags);
  if (command->type == TA_GPU_TEXTURE || command->type == TA_GPU_GLYPHS) {
    uint32_t index;
    for (index = 0; index < frame->texture_count; index++) {
      if (frame->textures[index].id == command->texture) {
        hash_value = metal_hash_value(hash_value,
          (uint32_t) frame->textures[index].revision);
        hash_value = metal_hash_value(hash_value,
          (uint32_t) (frame->textures[index].revision >> 32));
        break;
      }
    }
  }
  return hash_value;
}

static uint32_t metal_hash_payload(uint32_t hash_value,
    const ta_GpuCommand *command, const ta_Frame *frame) {
  if (command->type == TA_GPU_GLYPHS) {
    uint32_t first = command->data0;
    uint32_t count = command->data1;
    if (first <= frame->glyph_count && count <= frame->glyph_count - first) {
      uint32_t index;
      for (index = 0; index < count; index++) {
        const ta_Glyph *glyph = &frame->glyphs[first + index];
        hash_value = metal_hash_float(hash_value, glyph->x);
        hash_value = metal_hash_float(hash_value, glyph->y);
        hash_value = metal_hash_float(hash_value, glyph->w);
        hash_value = metal_hash_float(hash_value, glyph->h);
        hash_value = metal_hash_float(hash_value, glyph->u0);
        hash_value = metal_hash_float(hash_value, glyph->v0);
        hash_value = metal_hash_float(hash_value, glyph->u1);
        hash_value = metal_hash_float(hash_value, glyph->v1);
      }
    }
  }
  if (command->type == TA_GPU_LINES || command->type == TA_GPU_TRIANGLES) {
    uint32_t first = command->data0;
    uint32_t count = command->data1;
    if (first <= frame->vertex_count && count <= frame->vertex_count - first) {
      uint32_t index;
      for (index = 0; index < count; index++) {
        const ta_Vertex *vertex = &frame->vertices[first + index];
        uint32_t color_bits;
        memcpy(&color_bits, &vertex->color, sizeof(color_bits));
        hash_value = metal_hash_float(hash_value, vertex->x);
        hash_value = metal_hash_float(hash_value, vertex->y);
        hash_value = metal_hash_float(hash_value, vertex->u);
        hash_value = metal_hash_float(hash_value, vertex->v);
        hash_value = metal_hash_value(hash_value, color_bits);
      }
    }
  }
  return hash_value;
}

static int min_int(int a, int b) { return a < b ? a : b; }
static int max_int(int a, int b) { return a > b ? a : b; }
static ta_Rect rect_make(int x, int y, int w, int h) {
  ta_Rect r = { x, y, w, h };
  return r;
}
static ta_Color color_make(int r, int g, int b, int a) {
  ta_Color c = { (unsigned char) r, (unsigned char) g,
    (unsigned char) b, (unsigned char) a };
  return c;
}

static double metal_now_ms(void) {
  return CFAbsoluteTimeGetCurrent() * 1000.0;
}

static const char *metal_shader =
  "#include <metal_stdlib>\n"
  "using namespace metal;\n"
  "struct V { float2 pos; float2 uv; float4 color; float4 shape; };\n"
  "struct VOut { float4 pos [[position]]; float2 uv; float4 color; float4 shape; };\n"
  "vertex VOut vmain(uint vid [[vertex_id]],\n"
  "  const device V *verts [[buffer(0)]],\n"
  "  const device float2 *size [[buffer(1)]])\n"
  "{\n"
  "  V v = verts[vid];\n"
  "  VOut o;\n"
  "  float2 p = v.pos / *size;\n"
  "  o.pos = float4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0);\n"
  "  o.uv = v.uv;\n"
  "  o.color = v.color;\n"
  "  o.shape = v.shape;\n"
  "  return o;\n"
  "}\n"
  "fragment float4 fmain(VOut in [[stage_in]],\n"
  "  texture2d<float> tex [[texture(0)]],\n"
  "  sampler samp [[sampler(0)]])\n"
  "{\n"
  "  if (in.shape.x > 0.5) {\n"
  "    float2 p = (in.uv - 0.5) * 2.0;\n"
  "    float d;\n"
  "    if (in.shape.x < 1.5) { d = length(p) - 1.0; }\n"
  "    else if (in.shape.x < 2.5) {\n"
  "      float rlen = length(p);\n"
  "      if (in.shape.y <= 0.0) { d = rlen - 1.0; }\n"
  "      else { d = max(rlen - 1.0, (1.0 - in.shape.y) - rlen); }\n"
  "    }\n"
  "    else if (in.shape.x < 3.5) { d = abs(p.x)+abs(p.y)-1.0; }\n"
  "    else {\n"
  "      float2 he = float2(in.shape.z, in.shape.w);\n"
  "      float2 pix = (in.uv - 0.5) * 2.0 * he;\n"
  "      float2 q = abs(pix) - (he - in.shape.y);\n"
  "      d = length(max(q,0.0)) + min(max(q.x,q.y),0.0) - in.shape.y;\n"
  "    }\n"
  "    float a = 1.0 - smoothstep(-0.015, 0.015, d);\n"
  "    if (a <= 0.0) discard_fragment();\n"
  "    return float4(in.color.rgb, in.color.a * a);\n"
  "  }\n"
  "  return tex.sample(samp, in.uv) * in.color;\n"
  "}\n";

static const char *cache_shader =
  "struct Cmd { uint type; uint flags; float x,y,w,h; uint color; uint texture;\n"
  "  float p0,p1,p2,p3; uint d0,d1,r0,r1; };\n"
  "struct Glyph { float x,y,w,h,u0,v0,u1,v1; };\n"
  "struct Vert { float x,y,u,v; uint color; };\n"
  "struct TexRev { uint id; uint pad; ulong rev; };\n"
  "struct Params { uint cmd_count, glyph_count, vert_count, tex_count;\n"
  "  uint tile_size, cols, rows, width, height, valid; };\n"
  "uint fnv(uint h, uint v) { return (h ^ v) * 16777619u; }\n"
  "uint ff(uint h, float f) { return fnv(h, as_type<uint>(f)); }\n"
  "int4 cmd_rect(thread const Cmd &c) {\n"
  "  return int4((int)c.x, (int)c.y, (int)c.x + (int)c.w, (int)c.y + (int)c.h);\n"
  "}\n"
  "int4 isect(int4 a, int4 b) {\n"
  "  int x0=max(a.x,b.x), y0=max(a.y,b.y);\n"
  "  int x1=min(a.z,b.z), y1=min(a.w,b.w);\n"
  "  if (x1 < x0) x1 = x0; if (y1 < y0) y1 = y0;\n"
  "  return int4(x0,y0,x1,y1);\n"
  "}\n"
  "bool overlap(int4 a, int4 b) {\n"
  "  return a.x < b.z && a.z > b.x && a.y < b.w && a.w > b.y;\n"
  "}\n"
  "uint hash_cmd(uint h, thread const Cmd &c, int4 r) {\n"
  "  h=fnv(h,c.type); h=fnv(h,c.flags);\n"
  "  h=ff(h,c.x); h=ff(h,c.y); h=ff(h,c.w); h=ff(h,c.h);\n"
  "  h=fnv(h,as_type<uint>(float(r.x))); h=fnv(h,as_type<uint>(float(r.y)));\n"
  "  h=fnv(h,as_type<uint>(float(r.z-r.x)));\n"
  "  h=fnv(h,as_type<uint>(float(r.w-r.y)));\n"
  "  h=fnv(h,c.color); h=fnv(h,c.texture);\n"
  "  h=ff(h,c.p0); h=ff(h,c.p1); h=ff(h,c.p2); h=ff(h,c.p3);\n"
  "  h=fnv(h,c.d0); h=fnv(h,c.d1);\n"
  "  return h;\n"
  "}\n"
  "kernel void cache_kernel(\n"
  "  device const Cmd *cmds [[buffer(0)]],\n"
  "  device const Glyph *glyphs [[buffer(1)]],\n"
  "  device const Vert *verts [[buffer(2)]],\n"
  "  device const TexRev *texs [[buffer(3)]],\n"
  "  device const uint *prev [[buffer(4)]],\n"
  "  device uint *cur [[buffer(5)]],\n"
  "  device uint *dirty [[buffer(6)]],\n"
  "  constant Params &p [[buffer(7)]],\n"
  "  uint gid [[thread_position_in_grid]])\n"
  "{\n"
  "  if (gid >= p.cols * p.rows) return;\n"
  "  uint tx = gid % p.cols, ty = gid / p.cols;\n"
  "  int4 tile = int4((int)(tx*p.tile_size), (int)(ty*p.tile_size),\n"
  "    (int)(min((tx+1)*p.tile_size, p.width)),\n"
  "    (int)(min((ty+1)*p.tile_size, p.height)));\n"
  "  int4 clip = int4(0,0,(int)p.width,(int)p.height);\n"
  "  int4 stack[32]; int depth = 0;\n"
  "  uint h = 2166136261u; uint forced = 0;\n"
  "  for (uint i=0; i<p.cmd_count; i++) {\n"
  "    Cmd c = cmds[i];\n"
  "    if (c.type == 9) { clip = isect(cmd_rect(c), tile); depth = 0; continue; }\n"
  "    if (c.type == 10) { if (depth < 32) stack[depth++] = clip;\n"
  "      clip = isect(clip, cmd_rect(c)); continue; }\n"
  "    if (c.type == 11) { if (depth > 0) clip = stack[--depth]; continue; }\n"
  "    int4 eff = isect(cmd_rect(c), clip);\n"
  "    if (eff.z <= eff.x || eff.w <= eff.y || !overlap(eff, tile)) continue;\n"
  "    h = hash_cmd(h, c, eff);\n"
  "    if (c.flags & 6u) forced = 1;\n"
  "    if (c.type == 6) {\n"
  "      for (uint g=0; g<c.d1 && c.d0+g<p.glyph_count; g++) {\n"
  "        Glyph q = glyphs[c.d0+g];\n"
  "        h=ff(h,q.x); h=ff(h,q.y); h=ff(h,q.w); h=ff(h,q.h);\n"
  "        h=ff(h,q.u0); h=ff(h,q.v0); h=ff(h,q.u1); h=ff(h,q.v1);\n"
  "      }\n"
  "    }\n"
  "    if (c.type == 7 || c.type == 8) {\n"
  "      for (uint v=0; v<c.d1 && c.d0+v<p.vert_count; v++) {\n"
  "        Vert q = verts[c.d0+v];\n"
  "        h=ff(h,q.x); h=ff(h,q.y); h=ff(h,q.u); h=ff(h,q.v);\n"
  "        h=fnv(h,q.color);\n"
  "      }\n"
  "    }\n"
  "    if (c.type == 5 || c.type == 6) {\n"
  "      for (uint t=0; t<p.tex_count; t++) {\n"
  "        if (texs[t].id == c.texture) {\n"
  "          h=fnv(h,(uint)texs[t].rev); h=fnv(h,(uint)(texs[t].rev>>32));\n"
  "          break;\n"
  "        }\n"
  "      }\n"
  "    }\n"
  "  }\n"
  "  uint was = prev[gid];\n"
  "  dirty[gid] = (p.valid == 0 || forced || was != h) ? 1u : 0u;\n"
  "  cur[gid] = h;\n"
  "}\n";


typedef struct {
  uint64_t frame_id;
  uint64_t signal_value;
  uint32_t status;
  uint32_t painted;
  uint32_t tile_total;
  uint32_t command_count;
  uint32_t frame_allocs;
  uint32_t uses_bin;
  double submit_ms;
  double hash_encode_ms;
  double paint_encode_ms;
  double wait_ms;
  int pending;
} TaPendingFrame;

@interface TaMetalState : NSObject
@property (nonatomic, strong) id<MTLDevice> device;
@property (nonatomic, strong) id<MTLCommandQueue> queue;
@property (nonatomic, strong) CAMetalLayer *layer;
@property (nonatomic, strong) id<MTLRenderPipelineState> uiPipeline;
@property (nonatomic, strong) id<MTLRenderPipelineState> clearPipeline;
@property (nonatomic, strong) id<MTLComputePipelineState> cachePipeline;
@property (nonatomic, strong) id<MTLComputePipelineState> binPipeline;
@property (nonatomic, strong) id<MTLComputePipelineState> finalizePipeline;
@property (nonatomic, strong) id<MTLComputePipelineState> paintPipeline;
@property (nonatomic, strong) id<MTLComputePipelineState> paintSimplePipeline;
@property (nonatomic, strong) id<MTLSamplerState> sampler;
@property (nonatomic, strong) id<MTLSamplerState> linearSampler;
@property (nonatomic, strong) id<MTLTexture> target;
@property (nonatomic, strong) MTLRenderPassDescriptor *renderPass;
@property (nonatomic, strong) id<MTLTexture> white;
@property (nonatomic, strong) NSMutableArray *textures;
@property (nonatomic, assign) int width;
@property (nonatomic, assign) int height;
@property (nonatomic, assign) int tileSize;
@property (nonatomic, assign) int cols;
@property (nonatomic, assign) int rows;
@property (nonatomic, assign) uint32_t maxCommands;
@property (nonatomic, assign) uint32_t maxGlyphs;
@property (nonatomic, assign) uint32_t maxVertices;
@property (nonatomic, assign) uint32_t maxTextures;
@property (nonatomic, assign) uint32_t maxDraws;
@property (nonatomic, assign) uint32_t maxDrawVerts;
@property (nonatomic, assign) uint32_t *textureGens;
@property (nonatomic, assign) unsigned char *textureLinear;
@property (nonatomic, assign) unsigned char *textureR8;
@property (nonatomic, assign) unsigned char *uploadScratch;
@property (nonatomic, assign) uint32_t commandsPerTile;
@property (nonatomic, assign) uint32_t coarseShift;
@property (nonatomic, assign) BOOL useComputePaint;
- (instancetype)initWithView:(NSView*)view width:(int)width height:(int)height
  tileSize:(int)tileSize config:(const ta_MetalConfig*)config;
- (void)resize:(int)width height:(int)height;
- (ta_TextureId)createTexture:(const ta_TextureDesc*)desc;
- (id<MTLTexture>)textureFor:(ta_TextureId)texture_id;
- (void)updateTextureFlagsAtIndex:(NSUInteger)index;
- (void)invalidateCache;
- (BOOL)frameFitsComputePaint:(const ta_Frame*)frame;
- (BOOL)frameHasComposition:(const ta_Frame*)frame;
- (BOOL)flushFrames;
- (BOOL)copyLastStats:(ta_PaintStats*)stats;
- (int)submit:(const ta_Frame*)frame stats:(ta_PaintStats*)stats;
- (int)present;
- (int)readPixels:(void*)pixels stride:(int)stride;
@end


@implementation TaMetalState {
  id<MTLBuffer> _hashes[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _dirtyBuf;
  BOOL _cacheValid;
  NSUInteger _cacheTiles;
  uint64_t _lastFrameDigest;
  BOOL _hasFrameDigest;
  unsigned _invalidateGeneration;
  __unsafe_unretained NSView *_view;
  float _scale;
  int _pixelWidth;
  int _pixelHeight;
  id<MTLBuffer> _cmdBufs[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _glyphBufs[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _vertBufs[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _texBufs[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _drawVertBufs[TA_METAL_FRAME_SLOTS];
  TaMetalVertex *_drawVerts;
  TaMetalDraw *_draws;
  uint32_t *_textureGens;
  unsigned char *_textureLinear;
  unsigned char *_textureR8;
  unsigned char *_uploadScratch;
  unsigned char *_seen;
  ta_Rect *_runs;
  NSUInteger _scratchTiles;
  uint64_t _frameIndex;
  /* Persistent per-slot GPU binning and paint storage. Allocated at
  ** create/resize and never in submit(). */
  id<MTLBuffer> _commandHashes[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _commandBounds[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _commandClips[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _commandTransforms[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _paintCommands[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _coarseBits[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _tileHeaders[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _tileIndices[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _dirtyTiles[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _dirtyCount[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _indirectArguments[TA_METAL_FRAME_SLOTS];
  id<MTLBuffer> _textureFlags;
  id<MTLSharedEvent> _event;
  id<MTLCounterSampleBuffer> _timestamps[TA_METAL_FRAME_SLOTS];
  id<MTLCommandBuffer> _pendingCommandBuffers[TA_METAL_FRAME_SLOTS];
  TaPendingFrame _pending[TA_METAL_FRAME_SLOTS];
  ta_PaintStats _completedStats[TA_METAL_FRAME_SLOTS];
  ta_PaintStats _lastStats;
  int _hasCompleted[TA_METAL_FRAME_SLOTS];
  int _hasLastStats;
  int _deviceError;
  int _synchronousSubmit;
  uint64_t _signalValue;
  uint32_t _slotCommandCount[TA_METAL_FRAME_SLOTS];
  int _lastFrameUsedBin;
  BOOL _computeReady;
  NSUInteger _computeTiles;
  uint32_t _computeCoarseCols;
  uint32_t _computeCoarseRows;
  uint32_t _computeCoarseWords;
  uint32_t _paintBlocksPerSide;
  uint32_t _paintBlocksPerTile;
}

- (instancetype)initWithView:(NSView*)view width:(int)width height:(int)height
  tileSize:(int)tileSize config:(const ta_MetalConfig*)config
{
  self = [super init];
  NSError *error = nil;
  id<MTLLibrary> library;
  id<MTLLibrary> compute_library;
  MTLRenderPipelineDescriptor *pd;
  MTLSamplerDescriptor *sd;
  NSString *source;
  ta_MetalConfig cfg;
  if (!self) { return nil; }
  if (config) {
    cfg = *config;
  } else {
    cfg.command_capacity = TA_COMMAND_CAPACITY;
    cfg.glyph_capacity = TA_GLYPH_CAPACITY;
    cfg.vertex_capacity = TA_VERTEX_CAPACITY;
    cfg.texture_capacity = TA_TEXTURE_CAPACITY;
    cfg.tile_size = tileSize > 0 ? tileSize : 16;
    cfg.commands_per_tile = 64;
    cfg.coarse_shift = 3;
    cfg.use_compute_paint = 1;
    cfg.synchronous_submit = 0;
  }
  if (cfg.commands_per_tile == 0) { cfg.commands_per_tile = 64; }
  if (cfg.coarse_shift == 0) { cfg.coarse_shift = 3; }
  if (cfg.commands_per_tile > 4096) { cfg.commands_per_tile = 4096; }
  if (cfg.coarse_shift > 8) { cfg.coarse_shift = 8; }
  _commandsPerTile = cfg.commands_per_tile;
  _coarseShift = cfg.coarse_shift;
  _useComputePaint = cfg.use_compute_paint != TA_METAL_COMPUTE_PAINT_OFF;
  _synchronousSubmit = cfg.synchronous_submit != 0;
  if (cfg.command_capacity == 0 || cfg.glyph_capacity == 0 ||
      cfg.vertex_capacity == 0 || cfg.texture_capacity == 0) {
    return nil;
  }
  _maxCommands = cfg.command_capacity;
  _maxGlyphs = cfg.glyph_capacity;
  _maxVertices = cfg.vertex_capacity;
  _maxTextures = cfg.texture_capacity;
  _maxDraws = cfg.command_capacity + cfg.glyph_capacity + 1;
  _maxDrawVerts = (cfg.command_capacity + cfg.glyph_capacity) * 6 + 12;
  if (cfg.tile_size > 0) { tileSize = cfg.tile_size; }

  _device = MTLCreateSystemDefaultDevice();
  if (!_device) { return nil; }
  _queue = [_device newCommandQueue];
  _event = [_device newSharedEvent];
  if (!_queue || !_event) { return nil; }
  {
    id<MTLCounterSet> timestamp_set = nil;
    for (id<MTLCounterSet> counter_set in _device.counterSets) {
      if ([counter_set.name isEqualToString:MTLCommonCounterSetTimestamp]) {
        timestamp_set = counter_set;
        break;
      }
    }
    if (timestamp_set &&
        [_device supportsCounterSampling:
          MTLCounterSamplingPointAtStageBoundary]) {
      MTLCounterSampleBufferDescriptor *descriptor =
        [MTLCounterSampleBufferDescriptor new];
      NSUInteger counter_slot;
      descriptor.counterSet = timestamp_set;
      descriptor.storageMode = MTLStorageModeShared;
      descriptor.sampleCount = 4;
      for (counter_slot = 0; counter_slot < TA_METAL_FRAME_SLOTS;
          counter_slot++) {
        _timestamps[counter_slot] = [_device
          newCounterSampleBufferWithDescriptor:descriptor error:&error];
      }
    }
  }
  _view = view;
  _layer = [CAMetalLayer layer];
  _layer.device = _device;
  _layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
  _layer.framebufferOnly = NO;
  _scale = view.window ? (float) view.window.backingScaleFactor : 1.0f;
  _layer.contentsScale = _scale;
  view.wantsLayer = YES;
  view.layer = _layer;
  _width = width;
  _height = height;
  _tileSize = tileSize > 0 ? tileSize : 16;
  _layer.frame = view.bounds;
  _layer.drawableSize = CGSizeMake(width * _scale, height * _scale);

  source = [NSString stringWithFormat:@"%s\n%s", metal_shader, cache_shader];
  library = [_device newLibraryWithSource:source options:nil error:&error];
  if (!library) {
    NSLog(@"taushi metal shader: %@", error);
    return nil;
  }
  compute_library = [_device newLibraryWithSource:
    [NSString stringWithUTF8String:metal_compute_shader] options:nil
    error:&error];
  if (!compute_library) {
    /* The raster path and the old cache kernel can still run. Composition and
    ** transform frames will be rejected by the raster path, which is exactly
    ** the documented fallback contract. */
    NSLog(@"taushi metal compute shader: %@", error);
  }

  pd = [MTLRenderPipelineDescriptor new];
  pd.vertexFunction = [library newFunctionWithName:@"vmain"];
  pd.fragmentFunction = [library newFunctionWithName:@"fmain"];
  pd.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
  pd.colorAttachments[0].blendingEnabled = YES;
  pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
  pd.colorAttachments[0].destinationRGBBlendFactor =
    MTLBlendFactorOneMinusSourceAlpha;
  pd.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
  pd.colorAttachments[0].destinationAlphaBlendFactor =
    MTLBlendFactorOneMinusSourceAlpha;
  _uiPipeline = [_device newRenderPipelineStateWithDescriptor:pd error:&error];
  if (!_uiPipeline) { NSLog(@"taushi metal pipeline: %@", error); return nil; }

  pd.colorAttachments[0].blendingEnabled = NO;
  _clearPipeline = [_device newRenderPipelineStateWithDescriptor:pd
    error:&error];
  if (!_clearPipeline) { NSLog(@"taushi metal clear pipeline: %@", error); return nil; }

  _cachePipeline = [_device
    newComputePipelineStateWithFunction:
      [library newFunctionWithName:@"cache_kernel"] error:&error];
  if (!_cachePipeline) { NSLog(@"taushi metal cache pipeline: %@", error); return nil; }
  _binPipeline = compute_library ? [_device
    newComputePipelineStateWithFunction:
      [compute_library newFunctionWithName:@"taushi_bin"] error:&error] : nil;
  _finalizePipeline = compute_library ? [_device
    newComputePipelineStateWithFunction:
      [compute_library newFunctionWithName:@"taushi_finalize"] error:&error]
    : nil;
  _paintPipeline = compute_library ? [_device
    newComputePipelineStateWithFunction:
      [compute_library newFunctionWithName:@"taushi_paint"] error:&error]
    : nil;
  _paintSimplePipeline = compute_library ? [_device
    newComputePipelineStateWithFunction:
      [compute_library newFunctionWithName:@"taushi_paint_simple"]
      error:&error] : nil;
  if (!_cachePipeline &&
      (!_binPipeline || !_finalizePipeline)) {
    NSLog(@"taushi metal: no usable cache pipeline: %@", error);
    return nil;
  }
  /* Dispatch shapes are fixed at 4x16 for the simple kernel and 16x16 for the
  ** composition kernel. Retire a pipeline whose register use cannot launch
  ** those shapes instead of submitting an invalid dispatch. */
  if (_paintSimplePipeline &&
      _paintSimplePipeline.maxTotalThreadsPerThreadgroup < 64) {
    _paintSimplePipeline = nil;
  }
  if (_paintPipeline &&
      _paintPipeline.maxTotalThreadsPerThreadgroup < 256) {
    _paintPipeline = nil;
  }
  sd = [MTLSamplerDescriptor new];
  sd.minFilter = MTLSamplerMinMagFilterNearest;
  sd.magFilter = MTLSamplerMinMagFilterNearest;
  sd.sAddressMode = MTLSamplerAddressModeClampToEdge;
  sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
  _sampler = [_device newSamplerStateWithDescriptor:sd];
  sd.minFilter = MTLSamplerMinMagFilterLinear;
  sd.magFilter = MTLSamplerMinMagFilterLinear;
  _linearSampler = [_device newSamplerStateWithDescriptor:sd];

  {
    uint32_t white = 0xffffffffu;
    MTLTextureDescriptor *td = [MTLTextureDescriptor
      texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
      width:1 height:1 mipmapped:NO];
    td.usage = MTLTextureUsageShaderRead;
    td.storageMode = MTLStorageModeShared;
    _white = [_device newTextureWithDescriptor:td];
    [_white replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0
      withBytes:&white bytesPerRow:4];
  }

  _textures = [NSMutableArray arrayWithCapacity:_maxTextures];
  for (NSUInteger i = 0; i < _maxTextures; i++) {
    [_textures addObject:[NSNull null]];
  }
  _drawVerts = ta_memory_calloc((size_t) _maxDrawVerts,
    sizeof(TaMetalVertex));
  _draws = ta_memory_calloc((size_t) _maxDraws,
    sizeof(TaMetalDraw));
  _textureGens = ta_memory_calloc((size_t) _maxTextures,
    sizeof(uint32_t));
  _textureLinear = ta_memory_calloc((size_t) _maxTextures, 1);
  _textureR8 = ta_memory_calloc((size_t) _maxTextures, 1);
  _uploadScratch = ta_memory_alloc(TA_METAL_UPLOAD_SCRATCH);
  {
    NSUInteger flag_count = _maxTextures > TA_METAL_COMPUTE_TEXTURE_SLOTS
      ? _maxTextures : TA_METAL_COMPUTE_TEXTURE_SLOTS;
    _textureFlags = [_device newBufferWithLength:flag_count
      options:MTLResourceStorageModeShared];
  }
  self.textureGens = _textureGens;
  self.textureLinear = _textureLinear;
  self.textureR8 = _textureR8;
  self.uploadScratch = _uploadScratch;
  if (!_drawVerts || !_draws || !_textureGens || !_textureLinear ||
      !_textureR8 || !_uploadScratch || !_textureFlags) {
    return nil;
  }
  for (NSUInteger slot = 0; slot < TA_METAL_FRAME_SLOTS; slot++) {
    _cmdBufs[slot] = [_device
      newBufferWithLength:(NSUInteger) _maxCommands * sizeof(ta_GpuCommand)
      options:MTLResourceStorageModeShared];
    _glyphBufs[slot] = [_device
      newBufferWithLength:(NSUInteger) _maxGlyphs * sizeof(ta_Glyph)
      options:MTLResourceStorageModeShared];
    _vertBufs[slot] = [_device
      newBufferWithLength:(NSUInteger) _maxVertices * sizeof(ta_Vertex)
      options:MTLResourceStorageModeShared];
    _texBufs[slot] = [_device
      newBufferWithLength:(NSUInteger) _maxTextures *
        sizeof(ta_TextureRevision)
      options:MTLResourceStorageModeShared];
    _drawVertBufs[slot] = [_device
      newBufferWithLength:(NSUInteger) _maxDrawVerts *
        sizeof(TaMetalVertex)
      options:MTLResourceStorageModeShared];
    if (!_cmdBufs[slot] || !_glyphBufs[slot] || !_vertBufs[slot] ||
        !_texBufs[slot] || !_drawVertBufs[slot]) {
      return nil;
    }
  }
  [self resize:width height:height];
  return self;
}


- (void)dealloc {
  ta_memory_free(_drawVerts);
  ta_memory_free(_draws);
  ta_memory_free(_seen);
  ta_memory_free(_runs);
  ta_memory_free(_textureGens);
  ta_memory_free(_textureLinear);
  ta_memory_free(_textureR8);
  ta_memory_free(_uploadScratch);
}


- (BOOL)allocateComputeBuffersForTiles:(NSUInteger)tiles {
  uint32_t shift = _coarseShift;
  uint32_t coarse_columns;
  uint32_t coarse_rows;
  uint32_t coarse_words;
  uint64_t list_entries;
  uint64_t coarse_cells;
  NSUInteger flags_count;
  if (tiles == 0 || _maxCommands == 0 || _commandsPerTile == 0) {
    _computeReady = NO;
    return NO;
  }
  coarse_columns = (uint32_t) (((uint64_t) _cols + (1ull << shift) - 1ull)
    >> shift);
  coarse_rows = (uint32_t) (((uint64_t) _rows + (1ull << shift) - 1ull)
    >> shift);
  coarse_words = (_maxCommands + 31u) / 32u;
  if (_computeReady && _computeTiles == tiles &&
      _computeCoarseCols == coarse_columns &&
      _computeCoarseRows == coarse_rows &&
      _computeCoarseWords == coarse_words) {
    return YES;
  }
  _computeReady = NO;
  list_entries = (uint64_t) tiles * (uint64_t) _commandsPerTile;
  coarse_cells = (uint64_t) coarse_columns * (uint64_t) coarse_rows *
    (uint64_t) coarse_words;
  if (list_entries > (uint64_t) NSUIntegerMax / 16u ||
      coarse_cells > (uint64_t) NSUIntegerMax / 4u) {
    return NO;
  }
  for (NSUInteger slot = 0; slot < TA_METAL_FRAME_SLOTS; slot++) {
    _commandHashes[slot] = [_device newBufferWithLength:
      (NSUInteger) _maxCommands * sizeof(uint32_t)
      options:MTLResourceStorageModeShared];
    _commandBounds[slot] = [_device newBufferWithLength:
      (NSUInteger) _maxCommands * 4u * sizeof(int32_t)
      options:MTLResourceStorageModeShared];
    _commandClips[slot] = [_device newBufferWithLength:
      (NSUInteger) _maxCommands * 4u * sizeof(int32_t)
      options:MTLResourceStorageModeShared];
    _commandTransforms[slot] = [_device newBufferWithLength:
      (NSUInteger) _maxCommands * 4u * sizeof(float) * 4u
      options:MTLResourceStorageModeShared];
    _paintCommands[slot] = [_device newBufferWithLength:
      (NSUInteger) _maxCommands * sizeof(TaPaintCommand)
      options:MTLResourceStorageModeShared];
    _coarseBits[slot] = [_device newBufferWithLength:(NSUInteger) coarse_cells *
      sizeof(uint32_t) options:MTLResourceStorageModeShared];
    _tileHeaders[slot] = [_device newBufferWithLength:
      tiles * sizeof(TaTileHeader) options:MTLResourceStorageModeShared];
    _tileIndices[slot] = [_device newBufferWithLength:(NSUInteger) list_entries *
      sizeof(uint32_t) options:MTLResourceStorageModeShared];
    _dirtyTiles[slot] = [_device newBufferWithLength:tiles * sizeof(uint32_t)
      options:MTLResourceStorageModeShared];
    _dirtyCount[slot] = [_device newBufferWithLength:sizeof(uint32_t)
      options:MTLResourceStorageModeShared];
    _indirectArguments[slot] = [_device newBufferWithLength:
      3u * sizeof(uint32_t) options:MTLResourceStorageModeShared];
  }
  flags_count = _maxTextures > TA_METAL_COMPUTE_TEXTURE_SLOTS
    ? _maxTextures : TA_METAL_COMPUTE_TEXTURE_SLOTS;
  if (!_textureFlags || _textureFlags.length < flags_count * sizeof(uint32_t)) {
    _textureFlags = [_device newBufferWithLength:flags_count * sizeof(uint32_t)
      options:MTLResourceStorageModeShared];
  }
  for (NSUInteger slot = 0; slot < TA_METAL_FRAME_SLOTS; slot++) {
    if (!_commandHashes[slot] || !_commandBounds[slot] ||
        !_commandClips[slot] ||
        !_commandTransforms[slot] || !_paintCommands[slot] ||
        !_coarseBits[slot] || !_tileHeaders[slot] ||
        !_tileIndices[slot] || !_dirtyTiles[slot] ||
        !_dirtyCount[slot] || !_indirectArguments[slot]) {
      return NO;
    }
  }
  if (!_textureFlags) { return NO; }
  _computeTiles = tiles;
  _computeCoarseCols = coarse_columns;
  _computeCoarseRows = coarse_rows;
  _computeCoarseWords = coarse_words;
  _computeReady = YES;
  return YES;
}


- (void)resize:(int)width height:(int)height {
  MTLTextureDescriptor *td;
  [self flushFrames];
  NSUInteger tiles;
  _width = width;
  _height = height;
  _scale = _view.window ? (float) _view.window.backingScaleFactor : _scale;
  if (_scale < 1.0f) { _scale = 1.0f; }
  _pixelWidth = (int) (width * _scale);
  _pixelHeight = (int) (height * _scale);
  _layer.contentsScale = _scale;
  _cols = (width + _tileSize - 1) / _tileSize;
  _rows = (height + _tileSize - 1) / _tileSize;
  tiles = (NSUInteger) _cols * (NSUInteger) _rows;
  _layer.frame = NSMakeRect(0, 0, width, height);
  _layer.drawableSize = CGSizeMake(_pixelWidth, _pixelHeight);
  td = [MTLTextureDescriptor
    texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
    width:_pixelWidth height:_pixelHeight mipmapped:NO];
  td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead |
    MTLTextureUsageShaderWrite;
  td.storageMode = MTLStorageModePrivate;
  _target = [_device newTextureWithDescriptor:td];
  _renderPass = [MTLRenderPassDescriptor renderPassDescriptor];
  _renderPass.colorAttachments[0].texture = _target;
  _renderPass.colorAttachments[0].loadAction = MTLLoadActionLoad;
  _renderPass.colorAttachments[0].storeAction = MTLStoreActionStore;
  if (tiles != _cacheTiles) {
    for (NSUInteger hash_slot = 0; hash_slot < TA_METAL_FRAME_SLOTS;
        hash_slot++) {
      _hashes[hash_slot] = [_device
        newBufferWithLength:tiles * sizeof(uint32_t)
        options:MTLResourceStorageModeShared];
    }
    _dirtyBuf = [_device newBufferWithLength:tiles * sizeof(uint32_t)
      options:MTLResourceStorageModeShared];
    _cacheTiles = tiles;
  }
  if (tiles != _scratchTiles) {
    ta_memory_free(_seen);
    ta_memory_free(_runs);
    _seen = ta_memory_calloc(tiles, 1);
    _runs = ta_memory_alloc(tiles * sizeof(ta_Rect));
    _scratchTiles = tiles;
  }
  {
    float device_tile = ceilf((float) _tileSize * _scale);
    uint32_t blocks = ((uint32_t) device_tile + 15u) / 16u;
    if (blocks < 1u) { blocks = 1u; }
    _paintBlocksPerSide = blocks;
    _paintBlocksPerTile = blocks * blocks;
  }
  [self allocateComputeBuffersForTiles:tiles];
  _cacheValid = NO;
  _hasFrameDigest = NO;
}


- (void)invalidateCache {
  _cacheValid = NO;
  _hasFrameDigest = NO;
  _invalidateGeneration++;
}


- (ta_TextureId)createTexture:(const ta_TextureDesc*)desc {
  NSUInteger index = 0;
  id<MTLTexture> texture;
  MTLTextureDescriptor *td;
  MTLPixelFormat format;
  NSUInteger bpp;
  while (index < _textures.count &&
         [_textures[index] isKindOfClass:[NSNull class]] == NO) {
    index++;
  }
  if (index >= _maxTextures) { return 0; }

  switch (desc->format) {
    case TA_TEXTURE_R8:     format = MTLPixelFormatRGBA8Unorm; bpp = 4; break;
    case TA_TEXTURE_RGBA8:  format = MTLPixelFormatRGBA8Unorm; bpp = 4; break;
    case TA_TEXTURE_BGRA8:  format = MTLPixelFormatBGRA8Unorm; bpp = 4; break;
    case TA_TEXTURE_RGBA16F: format = MTLPixelFormatRGBA16Float; bpp = 8; break;
    default: return 0;
  }
  td = [MTLTextureDescriptor
    texture2DDescriptorWithPixelFormat:format
    width:desc->width height:desc->height mipmapped:NO];
  td.usage = MTLTextureUsageShaderRead;
  td.storageMode = MTLStorageModeShared;
  texture = [_device newTextureWithDescriptor:td];
  if (!texture) { return 0; }

  if (desc->native && desc->format == TA_TEXTURE_R8) {
    const unsigned char *src = (const unsigned char*) desc->native;
    unsigned char *dst = _uploadScratch;
    size_t bytes = (size_t) desc->width * (size_t) desc->height * 4u;
    int i, n = desc->width * desc->height;
    if (bytes > TA_METAL_UPLOAD_SCRATCH) {
      return 0;
    }
    for (i = 0; i < n; i++) {
      dst[i * 4 + 0] = 255;
      dst[i * 4 + 1] = 255;
      dst[i * 4 + 2] = 255;
      dst[i * 4 + 3] = src[i];
    }
    [texture replaceRegion:MTLRegionMake2D(0, 0, desc->width, desc->height)
      mipmapLevel:0 withBytes:dst bytesPerRow:desc->width * 4];
  } else if (desc->native) {
    [texture replaceRegion:MTLRegionMake2D(0, 0, desc->width, desc->height)
      mipmapLevel:0 withBytes:desc->native
      bytesPerRow:desc->width * bpp];
  }

  _textures[index] = texture;
  _textureLinear[index] = (desc->flags & TA_TEXTURE_SMOOTH) ? 1 : 0;
  _textureR8[index] = (desc->format == TA_TEXTURE_R8) ? 1 : 0;
  [self updateTextureFlagsAtIndex:index];
  return (ta_TextureId) ((_textureGens[index] << 16) |
    (uint32_t) (index + 1));
}


- (void)updateTextureFlagsAtIndex:(NSUInteger)index {
  uint32_t *flags;
  NSUInteger capacity;
  if (!_textureFlags) { return; }
  capacity = _textureFlags.length / sizeof(uint32_t);
  if (index >= capacity) { return; }
  flags = (uint32_t*) _textureFlags.contents;
  flags[index] = (_textureLinear[index] ? 1u : 0u) |
    (_textureR8[index] ? 2u : 0u);
}


- (id<MTLTexture>)textureFor:(ta_TextureId)texture_id {
  uint32_t index = texture_id & 0xffffu;
  uint32_t generation = texture_id >> 16;
  if (index == 0 || index > _textures.count ||
      _textureGens[index - 1] != generation) {
    return nil;
  }
  {
    id texture = _textures[index - 1];
    if ([texture isKindOfClass:[NSNull class]]) { return nil; }
    return texture;
  }
}


static ta_Rect intersect_rect(ta_Rect a, ta_Rect b) {
  int x1 = max_int(a.x, b.x);
  int y1 = max_int(a.y, b.y);
  int x2 = min_int(a.x + a.w, b.x + b.w);
  int y2 = min_int(a.y + a.h, b.y + b.h);
  if (x2 < x1) { x2 = x1; }
  if (y2 < y1) { y2 = y1; }
  return rect_make(x1, y1, x2 - x1, y2 - y1);
}

static void push_quad_f(TaMetalVertex *v,
  float x, float y, float w, float h,
  float u0, float v0, float u1, float v1, ta_Color c)
{
  float cr = c.r / 255.0f, cg = c.g / 255.0f;
  float cb = c.b / 255.0f, ca = c.a / 255.0f;
  float x0 = x, y0 = y;
  float x1 = x + w, y1 = y + h;
  TaMetalVertex q[6] = {
    { x0, y0, u0, v0, cr, cg, cb, ca, 0, 0, 0, 0 },
    { x1, y0, u1, v0, cr, cg, cb, ca, 0, 0, 0, 0 },
    { x0, y1, u0, v1, cr, cg, cb, ca, 0, 0, 0, 0 },
    { x1, y0, u1, v0, cr, cg, cb, ca, 0, 0, 0, 0 },
    { x1, y1, u1, v1, cr, cg, cb, ca, 0, 0, 0, 0 },
    { x0, y1, u0, v1, cr, cg, cb, ca, 0, 0, 0, 0 }
  };
  memcpy(v, q, sizeof(q));
}

static void push_quad(TaMetalVertex *v, ta_Rect r,
  float u0, float v0, float u1, float v1, ta_Color c)
{
  push_quad_f(v, (float) r.x, (float) r.y, (float) r.w, (float) r.h,
    u0, v0, u1, v1, c);
}


static void push_shape_quad(TaMetalVertex *v, ta_Rect r, ta_Color c,
  float type, float p0, float p1, float p2)
{
  int i;
  push_quad(v, r, 0, 0, 1, 1, c);
  for (i = 0; i < 6; i++) {
    v[i].shape_type = type;
    v[i].shape_p0 = p0;
    v[i].shape_p1 = p1;
    v[i].shape_p2 = p2;
  }
}

static int metal_command_supported(ta_GpuCommandType type) {
  switch (type) {
    case TA_GPU_RECT:
    case TA_GPU_CIRCLE:
    case TA_GPU_RING:
    case TA_GPU_DIAMOND:
    case TA_GPU_TEXTURE:
    case TA_GPU_GLYPHS:
    case TA_GPU_LINES:
    case TA_GPU_TRIANGLES:
    case TA_GPU_CLIP_SET:
    case TA_GPU_CLIP_PUSH:
    case TA_GPU_CLIP_POP:
      return 1;
    default:
      return 0;
  }
}


- (BOOL)frameFitsComputePaint:(const ta_Frame*)frame {
  uint32_t command_index;
  int transform_depth = 0;
  if (!_useComputePaint || !_computeReady || !_paintPipeline) { return NO; }
  if (_tileSize < 1 || _tileSize > 32) { return NO; }
  if (frame->texture_count > TA_METAL_COMPUTE_TEXTURE_SLOTS) { return NO; }
  for (command_index = 0; command_index < frame->command_count;
      command_index++) {
    const ta_GpuCommand *command = &frame->commands[command_index];
    if (command->type == TA_GPU_TEXTURE ||
        command->type == TA_GPU_GLYPHS) {
      uint32_t slot = (command->texture & 0xffffu);
      if (slot == 0 || slot > TA_METAL_COMPUTE_TEXTURE_SLOTS) { return NO; }
    }
    if (command->type == TA_GPU_TRANSFORM_PUSH) {
      transform_depth++;
      if (transform_depth > 32) { return NO; }
    } else if (command->type == TA_GPU_TRANSFORM_POP) {
      if (transform_depth > 0) { transform_depth--; }
    }
  }
  return YES;
}

- (BOOL)frameHasComposition:(const ta_Frame*)frame {
  uint32_t command_index;
  for (command_index = 0; command_index < frame->command_count;
      command_index++) {
    ta_GpuCommandType type = frame->commands[command_index].type;
    if (type == TA_GPU_SHAPES_BEGIN || type == TA_GPU_SHAPES_END ||
        type == TA_GPU_ALPHA_BEGIN || type == TA_GPU_ALPHA_END) {
      return YES;
    }
  }
  return NO;
}


- (void)collectSlot:(NSUInteger)slot {
  TaPendingFrame *pending = &_pending[slot];
  ta_PaintStats *completed = &_completedStats[slot];
  uint32_t dirty_count = 0;
  if (!pending->pending) { return; }
  if (_pendingCommandBuffers[slot] &&
      _pendingCommandBuffers[slot].error) {
    _deviceError = 1;
  }
  _pendingCommandBuffers[slot] = nil;
  memset(completed, 0, sizeof(*completed));
  completed->tiles_total = pending->tile_total;
  completed->commands_total = pending->command_count;
  completed->frame_id = pending->frame_id;
  completed->frame_allocs = pending->frame_allocs;
  completed->submit_time_ms = pending->submit_ms;
  completed->hash_time_ms = pending->hash_encode_ms;
  completed->paint_time_ms = pending->paint_encode_ms;
  if (pending->uses_bin && _timestamps[slot]) {
    NSData *samples = [_timestamps[slot]
      resolveCounterRange:NSMakeRange(0, 4)];
    if (samples && samples.length >= 4 * sizeof(MTLCounterResultTimestamp)) {
      const MTLCounterResultTimestamp *timestamps =
        (const MTLCounterResultTimestamp*) samples.bytes;
      if (timestamps[3].timestamp > timestamps[2].timestamp &&
          timestamps[1].timestamp > timestamps[0].timestamp) {
        completed->hash_time_ms =
          (double) (timestamps[1].timestamp - timestamps[0].timestamp) /
            1.0e6;
        completed->paint_time_ms =
          (double) (timestamps[3].timestamp - timestamps[2].timestamp) /
            1.0e6;
      }
    }
  }
  completed->wait_time_ms = pending->wait_ms;
  completed->status = pending->status;
  completed->painted = pending->painted;
  completed->tiles_painted = 0;
  completed->tiles_skipped = completed->tiles_total;
  if (pending->uses_bin) {
    TaTileHeader *headers = (TaTileHeader*) _tileHeaders[slot].contents;
    uint32_t *dirty_tiles = (uint32_t*) _dirtyTiles[slot].contents;
    uint32_t commands_binned = 0;
    uint32_t max_per_tile = 0;
    uint32_t overflows = 0;
    uint32_t draws_encoded = 0;
    uint32_t index;
    dirty_count = *(uint32_t*) _dirtyCount[slot].contents;
    if (dirty_count > pending->tile_total) {
      dirty_count = pending->tile_total;
    }
    for (index = 0; index < dirty_count; index++) {
      uint32_t tile_index = dirty_tiles[index];
      if (tile_index >= pending->tile_total) { continue; }
      if (headers[tile_index].overflow) {
        commands_binned += pending->command_count;
        overflows++;
      } else {
        commands_binned += headers[tile_index].count;
        if (headers[tile_index].count > max_per_tile) {
          max_per_tile = headers[tile_index].count;
        }
      }
      draws_encoded += headers[tile_index].draws;
    }
    completed->commands_binned = commands_binned;
    completed->max_commands_per_tile = max_per_tile;
    completed->tile_list_overflows = overflows;
    completed->draw_calls = draws_encoded;
    completed->tiles_painted = dirty_count;
    completed->tiles_skipped = completed->tiles_total - dirty_count;
    completed->status = dirty_count > 0 ? TA_PAINT_STATUS_PAINTED
      : TA_PAINT_STATUS_SKIPPED;
    completed->painted = dirty_count > 0 ? 1 : 0;
  }
  if (!_hasLastStats || completed->frame_id >= _lastStats.frame_id) {
    _lastStats = *completed;
    _hasLastStats = 1;
  }
  _hasCompleted[slot] = 1;
  pending->pending = 0;
}


- (void)retireSlot:(NSUInteger)slot {
  if (!_pending[slot].pending) { return; }
  {
    double wait_start = metal_now_ms();
    BOOL signaled = [_event waitUntilSignaledValue:_pending[slot].signal_value
      timeoutMS:5000];
    _pending[slot].wait_ms += metal_now_ms() - wait_start;
    if (!signaled) {
      fprintf(stderr, "metal: event wait timed out value %llu\n",
        (unsigned long long) _pending[slot].signal_value);
      _deviceError = 1;
    }
  }
  [self collectSlot:slot];
}


- (BOOL)flushFrames {
  NSUInteger slot;
  for (slot = 0; slot < TA_METAL_FRAME_SLOTS; slot++) {
    [self retireSlot:slot];
  }
  return _deviceError ? NO : YES;
}


- (BOOL)copyLastStats:(ta_PaintStats*)stats {
  if (!stats || !_hasLastStats) { return NO; }
  *stats = _lastStats;
  return YES;
}


/* Replays the display list on the CPU. The derived arrays are small enough
** that a serial pass costs microseconds, while a single GPU thread replaying
** the same stacks costs hundreds of microseconds. The dirty rectangle is the
** union of every changed command's old and new bounds, so the GPU only bins
** the tiles that can contain changed pixels. */
- (void)deriveComputeState:(const ta_Frame*)frame slot:(uint32_t)slot
    previousValid:(BOOL)previous_valid previousSlot:(uint32_t)previous_slot
    dirty:(TaInt4*)dirty {
  TaPaintCommand *paint_commands =
    (TaPaintCommand*) _paintCommands[slot].contents;
  uint32_t *hashes = (uint32_t*) _commandHashes[slot].contents;
  TaInt4 *bounds = (TaInt4*) _commandBounds[slot].contents;
  TaInt4 *clips = (TaInt4*) _commandClips[slot].contents;
  float *transforms = (float*) _commandTransforms[slot].contents;
  uint32_t *coarse_bits = (uint32_t*) _coarseBits[slot].contents;
  const uint32_t *previous_hashes = previous_valid
    ? (const uint32_t*) _commandHashes[previous_slot].contents : NULL;
  const TaInt4 *previous_bounds = previous_valid
    ? (const TaInt4*) _commandBounds[previous_slot].contents : NULL;
  uint32_t previous_count = 0;
  uint32_t coarse_cells;
  TaInt4 screen = { 0, 0, _width, _height };
  TaInt4 clip = screen;
  TaInt4 clip_stack[32];
  int clip_depth = 0;
  TaFloat4 transform0 = { 1.0f, 0.0f, 0.0f, 1.0f };
  TaFloat4 transform1 = { 0.0f, 0.0f, 0.0f, 0.0f };
  TaFloat4 transform_stack0[32];
  TaFloat4 transform_stack1[32];
  int transform_depth = 0;
  int padding_stack[32];
  int padding_depth = 0;
  int composition_depth = 0;
  int dirty_any = 0;
  uint32_t index;

  dirty->x = 0; dirty->y = 0; dirty->z = 0; dirty->w = 0;
  if (previous_valid) {
    previous_count = _slotCommandCount[previous_slot];
    if (previous_count > _maxCommands) { previous_count = _maxCommands; }
  }
  coarse_cells = _computeCoarseCols * _computeCoarseRows * _computeCoarseWords;
  memset(coarse_bits, 0, (size_t) coarse_cells * sizeof(uint32_t));

  for (index = 0; index < frame->command_count; index++) {
    const ta_GpuCommand *command = &frame->commands[index];
    TaPaintCommand *paint_command = &paint_commands[index];
    TaInt4 command_rect = metal_rect_of(command);
    TaInt4 visible;
    uint32_t flags = 0;
    uint32_t hash_value;

    paint_command->type = command->type;
    paint_command->flags = 0;
    memcpy(&paint_command->color, &command->color, sizeof(uint32_t));
    paint_command->texture = command->texture;
    paint_command->data0 = command->data0;
    paint_command->data1 = command->data1;
    paint_command->rect[0] = command->x;
    paint_command->rect[1] = command->y;
    paint_command->rect[2] = command->w;
    paint_command->rect[3] = command->h;
    paint_command->params[0] = command->p0;
    paint_command->params[1] = command->p1;
    paint_command->params[2] = command->p2;
    paint_command->params[3] = command->p3;
    paint_command->reserved0 = 0;
    paint_command->reserved1 = 0;

    if (command->flags & TA_GPU_FLAG_OPAQUE) {
      flags |= TA_METAL_FLAG_OPAQUE;
    }
    if (command->flags & TA_GPU_FLAG_DYNAMIC) {
      flags |= TA_METAL_FLAG_DYNAMIC;
    } else if (command->flags & TA_GPU_FLAG_NOCACHE) {
      flags |= TA_METAL_FLAG_NOCACHE;
    }
    if (command->type == TA_GPU_SHAPES_END && padding_depth > 0) {
      padding_depth--;
    }
    if ((command->type == TA_GPU_ALPHA_END ||
        command->type == TA_GPU_SHAPES_END) && composition_depth > 0) {
      composition_depth--;
    }
    if (command->type == TA_GPU_CLIP_SET) {
      clip = metal_rect_intersect(command_rect, screen);
      clip_depth = 0;
      hashes[index] = 0;
      bounds[index].x = 0; bounds[index].y = 0;
      bounds[index].z = 0; bounds[index].w = 0;
      clips[index] = clip;
      continue;
    }
    if (command->type == TA_GPU_CLIP_PUSH) {
      if (clip_depth < 32) { clip_stack[clip_depth++] = clip; }
      clip = metal_rect_intersect(clip,
        metal_rect_intersect(command_rect, screen));
      hashes[index] = 0;
      bounds[index].x = 0; bounds[index].y = 0;
      bounds[index].z = 0; bounds[index].w = 0;
      clips[index] = clip;
      continue;
    }
    if (command->type == TA_GPU_CLIP_POP) {
      if (clip_depth > 0) { clip = clip_stack[--clip_depth]; }
      hashes[index] = 0;
      bounds[index].x = 0; bounds[index].y = 0;
      bounds[index].z = 0; bounds[index].w = 0;
      clips[index] = clip;
      continue;
    }
    if (command->type == TA_GPU_TRANSFORM_PUSH) {
      TaFloat4 next0 = { command->p0, command->p1, command->p2, command->p3 };
      TaFloat4 next1 = { metal_bits_float(command->data0),
        metal_bits_float(command->data1), 0.0f, 0.0f };
      if (transform_depth < 32) {
        transform_stack0[transform_depth] = transform0;
        transform_stack1[transform_depth] = transform1;
        transform_depth++;
      }
      metal_transform_compose(&transform0, &transform1, next0, next1);
      hashes[index] = 0;
      bounds[index].x = 0; bounds[index].y = 0;
      bounds[index].z = 0; bounds[index].w = 0;
      clips[index] = clip;
      continue;
    }
    if (command->type == TA_GPU_TRANSFORM_POP) {
      if (transform_depth > 0) {
        transform_depth--;
        transform0 = transform_stack0[transform_depth];
        transform1 = transform_stack1[transform_depth];
      }
      hashes[index] = 0;
      bounds[index].x = 0; bounds[index].y = 0;
      bounds[index].z = 0; bounds[index].w = 0;
      clips[index] = clip;
      continue;
    }

    {
      int invertible = fabsf(transform0.x * transform0.w -
        transform0.y * transform0.z) > 1.0e-9f;
      float determinant = invertible
        ? transform0.x * transform0.w - transform0.y * transform0.z : 1.0f;
      TaFloat4 inverse0;
      TaFloat4 inverse1;
      TaInt4 transformed;
      inverse0.x = invertible ? transform0.w / determinant : 1.0f;
      inverse0.y = invertible ? -transform0.y / determinant : 0.0f;
      inverse0.z = invertible ? -transform0.z / determinant : 0.0f;
      inverse0.w = invertible ? transform0.x / determinant : 1.0f;
      inverse1.x = invertible
        ? -(inverse0.x * transform1.x + inverse0.z * transform1.y) : 0.0f;
      inverse1.y = invertible
        ? -(inverse0.y * transform1.x + inverse0.w * transform1.y) : 0.0f;
      inverse1.z = 0.0f;
      inverse1.w = 0.0f;
      transformed = metal_transform_bounds(command_rect, transform0,
        transform1, (uint32_t) _width, (uint32_t) _height, invertible);
      if (metal_is_composition_boundary(command->type)) {
        visible = metal_rect_intersect(transformed, screen);
      } else {
        visible = metal_rect_intersect(transformed, clip);
      }
      if (padding_depth > 0 && metal_is_shape(command->type)) {
        visible = metal_expand_bounds(visible,
          padding_stack[padding_depth - 1], (uint32_t) _width,
          (uint32_t) _height);
      }
      if (transform0.x != 1.0f || transform0.y != 0.0f ||
          transform0.z != 0.0f || transform0.w != 1.0f ||
          transform1.x != 0.0f || transform1.y != 0.0f) {
        flags |= TA_METAL_FLAG_TRANSFORMED;
      }
      if (invertible) { flags |= TA_METAL_FLAG_INVERTIBLE; }
      if (command->type == TA_GPU_TEXTURE ||
          command->type == TA_GPU_GLYPHS) {
        flags |= TA_METAL_FLAG_TEXTURED;
      }
      if (composition_depth > 0) { flags |= TA_METAL_FLAG_INSIDE_GROUP; }
      paint_command->flags = flags;
      hash_value = metal_hash_command(command, visible, clip, transform0,
        transform1, flags, frame);
      hash_value = metal_hash_payload(hash_value, command, frame);
      hashes[index] = hash_value;
      bounds[index] = visible;
      clips[index] = clip;
      transforms[index * 16 + 0] = transform0.x;
      transforms[index * 16 + 1] = transform0.y;
      transforms[index * 16 + 2] = transform0.z;
      transforms[index * 16 + 3] = transform0.w;
      transforms[index * 16 + 4] = transform1.x;
      transforms[index * 16 + 5] = transform1.y;
      transforms[index * 16 + 6] = transform1.z;
      transforms[index * 16 + 7] = transform1.w;
      transforms[index * 16 + 8] = inverse0.x;
      transforms[index * 16 + 9] = inverse0.y;
      transforms[index * 16 + 10] = inverse0.z;
      transforms[index * 16 + 11] = inverse0.w;
      transforms[index * 16 + 12] = inverse1.x;
      transforms[index * 16 + 13] = inverse1.y;
      transforms[index * 16 + 14] = inverse1.z;
      transforms[index * 16 + 15] = inverse1.w;
      if (metal_rect_overlaps(visible, screen)) {
        int first_x = (visible.x / _tileSize) >> _coarseShift;
        int first_y = (visible.y / _tileSize) >> _coarseShift;
        int last_x = ((visible.z - 1) / _tileSize) >> _coarseShift;
        int last_y = ((visible.w - 1) / _tileSize) >> _coarseShift;
        int cell_y;
        for (cell_y = first_y; cell_y <= last_y; cell_y++) {
          int cell_x;
          for (cell_x = first_x; cell_x <= last_x; cell_x++) {
            uint32_t cell = (uint32_t) cell_y * _computeCoarseCols +
              (uint32_t) cell_x;
            coarse_bits[cell * _computeCoarseWords + (index >> 5)] |=
              1u << (index & 31u);
          }
        }
      }
      if (command->type == TA_GPU_SHAPES_BEGIN && padding_depth < 32) {
        padding_stack[padding_depth++] = metal_style_padding(command);
      }
      if ((command->type == TA_GPU_ALPHA_BEGIN ||
          command->type == TA_GPU_SHAPES_BEGIN) && composition_depth < 32) {
        composition_depth++;
      }
    }

    if (previous_valid) {
      if (index >= previous_count) {
        metal_dirty_union(dirty, &dirty_any, visible);
      } else {
        int changed = hashes[index] != previous_hashes[index] ||
          bounds[index].x != previous_bounds[index].x ||
          bounds[index].y != previous_bounds[index].y ||
          bounds[index].z != previous_bounds[index].z ||
          bounds[index].w != previous_bounds[index].w;
        if (changed) {
          metal_dirty_union(dirty, &dirty_any, visible);
          metal_dirty_union(dirty, &dirty_any, previous_bounds[index]);
        }
        if (flags & (TA_METAL_FLAG_DYNAMIC | TA_METAL_FLAG_NOCACHE)) {
          metal_dirty_union(dirty, &dirty_any, visible);
        }
      }
    }
  }

  if (!previous_valid) {
    *dirty = screen;
    dirty_any = 1;
  } else {
    for (index = frame->command_count; index < previous_count; index++) {
      metal_dirty_union(dirty, &dirty_any, previous_bounds[index]);
    }
  }
  if (!dirty_any) {
    dirty->x = 0; dirty->y = 0; dirty->z = 0; dirty->w = 0;
  }
}


- (int)submit:(const ta_Frame*)frame stats:(ta_PaintStats*)stats {
  TaCacheParams params;
  TaComputeParams compute_params;
  id<MTLBuffer> cmd_buf;
  id<MTLBuffer> glyph_buf;
  id<MTLBuffer> vert_buf;
  id<MTLBuffer> tex_buf;
  id<MTLBuffer> prev_buf = nil;
  id<MTLBuffer> cur_buf = nil;
  id<MTLCommandBuffer> cb;
  id<MTLComputeCommandEncoder> ce;
  uint32_t *dirty_flags;
  uint32_t dirty_count = 0;
  uint32_t i;
  int tile_x, tile_y;
  TaMetalVertex *verts;
  TaMetalDraw *draws;
  uint64_t max_tris;
  uint32_t vert_count = 0;
  uint32_t draw_count = 0;
  uint32_t slot;
  uint32_t prev_slot = 0;
  ta_Rect clip = rect_make(0, 0, _width, _height);
  ta_Rect stack[32];
  int depth = 0;
  id<MTLBuffer> vertex_buffer;
  ta_PaintValidation validation;
  double submit_start = metal_now_ms();
  double phase_start;
  double paint_start = 0.0;
  BOOL use_bin;
  BOOL compute_paint;
  BOOL simple_paint = NO;
  BOOL merged_from_bin;
  id<MTLComputePipelineState> paint_pipeline = nil;
  uint32_t tile_total;
  TaInt4 dirty;
  uint32_t dirty_left = 0;
  uint32_t dirty_top = 0;
  uint32_t dirty_width = 0;
  uint32_t dirty_height = 0;
  uint32_t dirty_tile_count = 0;

  memset(stats, 0, sizeof(*stats));
  stats->status = TA_PAINT_STATUS_SKIPPED;
  ta_memory_frame_begin();
  stats->tiles_total = (uint32_t) (_cols * _rows);
  if (!frame) {
    stats->status = TA_PAINT_STATUS_ERROR_INVALID;
    return TA_PAINT_STATUS_ERROR_INVALID;
  }
  stats->commands_total = frame->command_count;
  tile_total = (uint32_t) (_cols * _rows);
  if (!_hashes[0] || !_hashes[1] || !_hashes[2]) {
    stats->status = TA_PAINT_STATUS_ERROR_DEVICE;
    return TA_PAINT_STATUS_ERROR_DEVICE;
  }
  if (_cacheTiles != (NSUInteger) tile_total) {
    stats->status = TA_PAINT_STATUS_ERROR_DEVICE;
    return TA_PAINT_STATUS_ERROR_DEVICE;
  }
  use_bin = _computeReady && _computeTiles == (NSUInteger) tile_total &&
    _binPipeline && _finalizePipeline &&
    _commandHashes[0] && _commandBounds[0] && _commandClips[0] &&
    _commandTransforms[0] && _paintCommands[0] &&
    _coarseBits[0] && _tileHeaders[0] && _tileIndices[0] &&
    _dirtyTiles[0] && _dirtyCount[0] && _indirectArguments[0];
  if (!use_bin && (!_cachePipeline || !_dirtyBuf)) {
    stats->status = TA_PAINT_STATUS_ERROR_DEVICE;
    return TA_PAINT_STATUS_ERROR_DEVICE;
  }
  if (!_seen || !_runs || !_drawVerts || !_draws) {
    stats->status = TA_PAINT_STATUS_ERROR_DEVICE;
    return TA_PAINT_STATUS_ERROR_DEVICE;
  }
  if (frame->command_count > _maxCommands ||
      frame->glyph_count > _maxGlyphs ||
      frame->vertex_count > _maxVertices ||
      frame->texture_count > _maxTextures) {
    _cacheValid = NO;
    stats->status = TA_PAINT_STATUS_ERROR_CAPACITY;
    return TA_PAINT_STATUS_ERROR_CAPACITY;
  }
  if (ta_frame_validate(frame, TA_FRAME_VALIDATE_GROUP_BOUNDS,
      &validation) != TA_PAINT_STATUS_PAINTED) {
    _cacheValid = NO;
    stats->status = validation.status;
    return validation.status;
  }
  compute_paint = [self frameFitsComputePaint:frame];
  if (compute_paint) {
    simple_paint = _paintSimplePipeline != nil &&
      ![self frameHasComposition:frame];
    paint_pipeline = simple_paint ? _paintSimplePipeline : _paintPipeline;
  }
  if (!compute_paint) {
    use_bin = NO;
    for (i = 0; i < frame->command_count; i++) {
      if (!metal_command_supported(frame->commands[i].type)) {
        _cacheValid = NO;
        stats->status = TA_PAINT_STATUS_ERROR_UNSUPPORTED;
        return TA_PAINT_STATUS_ERROR_UNSUPPORTED;
      }
    }
  }

  if ((frame->flags & TA_FRAME_FORCE_PAINT) ||
      !(frame->flags & TA_FRAME_ALLOW_SKIP) ||
      ta_frame_has_nocache(frame)) {
    _hasFrameDigest = NO;
  } else {
    uint64_t digest = ta_frame_digest(frame) ^
      ((uint64_t) _invalidateGeneration * 0x9e3779b97f4a7c15ull);
    if (_cacheValid && _hasFrameDigest && digest == _lastFrameDigest) {
      stats->hash_skipped = 1;
      stats->tiles_skipped = stats->tiles_total;
      stats->frame_id = frame->frame_id;
      stats->frame_allocs = (uint32_t) ta_memory_frame_allocs();
      stats->submit_time_ms = metal_now_ms() - submit_start;
      stats->status = TA_PAINT_STATUS_SKIPPED;
      if (!_hasLastStats || frame->frame_id >= _lastStats.frame_id) {
        _lastStats = *stats;
        _hasLastStats = 1;
      }
      return TA_PAINT_STATUS_SKIPPED;
    }
    _lastFrameDigest = digest;
    _hasFrameDigest = YES;
  }
  merged_from_bin = _lastFrameUsedBin != 0;
  _lastFrameUsedBin = 0;

  {
    uint64_t frame_index = _frameIndex;
    slot = (uint32_t) (frame_index % TA_METAL_FRAME_SLOTS);
    if (_pending[slot].pending) {
      [self retireSlot:slot];
    }
    _frameIndex = frame_index + 1;
    prev_buf = _hashes[(frame_index + TA_METAL_FRAME_SLOTS - 1) %
      TA_METAL_FRAME_SLOTS];
    cur_buf = _hashes[slot];
    prev_slot = (uint32_t) ((frame_index + TA_METAL_FRAME_SLOTS - 1) %
      TA_METAL_FRAME_SLOTS);
  }
  cmd_buf = _cmdBufs[slot];
  glyph_buf = _glyphBufs[slot];
  vert_buf = _vertBufs[slot];
  tex_buf = _texBufs[slot];
  if (frame->command_count > 0) {
    memcpy(cmd_buf.contents, frame->commands,
      frame->command_count * sizeof(ta_GpuCommand));
  }
  if (frame->glyph_count > 0) {
    memcpy(glyph_buf.contents, frame->glyphs,
      frame->glyph_count * sizeof(ta_Glyph));
  }
  if (frame->vertex_count > 0) {
    memcpy(vert_buf.contents, frame->vertices,
      frame->vertex_count * sizeof(ta_Vertex));
  }
  if (frame->texture_count > 0) {
    memcpy(tex_buf.contents, frame->textures,
      frame->texture_count * sizeof(ta_TextureRevision));
  }
  stats->bytes_uploaded = frame->command_count * (uint32_t) sizeof(ta_GpuCommand) +
    frame->glyph_count * (uint32_t) sizeof(ta_Glyph) +
    frame->vertex_count * (uint32_t) sizeof(ta_Vertex) +
    frame->texture_count * (uint32_t) sizeof(ta_TextureRevision);

  {
    BOOL previous_valid = merged_from_bin && _cacheValid &&
      !(frame->flags & TA_FRAME_FORCE_PAINT);
    memset(&compute_params, 0, sizeof(compute_params));
    compute_params.command_count = frame->command_count;
    compute_params.glyph_count = frame->glyph_count;
    compute_params.vertex_count = frame->vertex_count;
    compute_params.texture_count = frame->texture_count;
    compute_params.tile_size = (uint32_t) _tileSize;
    compute_params.cols = (uint32_t) _cols;
    compute_params.rows = (uint32_t) _rows;
    compute_params.width = (uint32_t) _width;
    compute_params.height = (uint32_t) _height;
    compute_params.commands_per_tile = _commandsPerTile;
    compute_params.coarse_shift = _coarseShift;
    compute_params.coarse_cols = _computeCoarseCols;
    compute_params.coarse_rows = _computeCoarseRows;
    compute_params.coarse_words = _computeCoarseWords;
    {
      union { float f; uint32_t u; } scale_bits;
      scale_bits.f = _scale < 1.0f ? 1.0f : _scale;
      compute_params.reserved0 = scale_bits.u;
    }
    compute_params.allow_solid = 1u;
    compute_params.reserved1 = _paintBlocksPerSide;
    compute_params.reserved2 = _paintBlocksPerTile;

    params.cmd_count = frame->command_count;
    params.glyph_count = frame->glyph_count;
    params.vert_count = frame->vertex_count;
    params.tex_count = frame->texture_count;
    params.tile_size = (uint32_t) _tileSize;
    params.cols = (uint32_t) _cols;
    params.rows = (uint32_t) _rows;
    params.width = (uint32_t) _width;
    params.height = (uint32_t) _height;
    params.valid = (_cacheValid &&
      !(frame->flags & TA_FRAME_FORCE_PAINT)) ? 1u : 0u;

    phase_start = metal_now_ms();
    if (use_bin) {
      [self deriveComputeState:frame slot:slot previousValid:previous_valid
        previousSlot:prev_slot dirty:&dirty];
      stats->hash_time_ms = metal_now_ms() - phase_start;
      if (dirty.z > dirty.x && dirty.w > dirty.y) {
        dirty_left = (uint32_t) (dirty.x / _tileSize);
        dirty_top = (uint32_t) (dirty.y / _tileSize);
        dirty_width = (uint32_t) ((dirty.z - 1) / _tileSize) -
          dirty_left + 1u;
        dirty_height = (uint32_t) ((dirty.w - 1) / _tileSize) -
          dirty_top + 1u;
        if (dirty_left >= (uint32_t) _cols) {
          dirty_left = (uint32_t) _cols - 1u;
        }
        if (dirty_top >= (uint32_t) _rows) {
          dirty_top = (uint32_t) _rows - 1u;
        }
        if (dirty_left + dirty_width > (uint32_t) _cols) {
          dirty_width = (uint32_t) _cols - dirty_left;
        }
        if (dirty_top + dirty_height > (uint32_t) _rows) {
          dirty_height = (uint32_t) _rows - dirty_top;
        }
      }
      dirty_tile_count = dirty_width * dirty_height;
      if (dirty_tile_count == 0) {
        _cacheValid = YES;
        _slotCommandCount[slot] = frame->command_count;
        _lastFrameUsedBin = 1;
        if (!(frame->flags & TA_FRAME_ALLOW_SKIP)) { _hasFrameDigest = NO; }
        stats->tiles_painted = 0;
        stats->tiles_skipped = stats->tiles_total;
        stats->frame_id = frame->frame_id;
        stats->frame_allocs = (uint32_t) ta_memory_frame_allocs();
        stats->submit_time_ms = metal_now_ms() - submit_start;
        stats->status = TA_PAINT_STATUS_SKIPPED;
        if (!_hasLastStats || frame->frame_id >= _lastStats.frame_id) {
          _lastStats = *stats;
          _hasLastStats = 1;
        }
        return TA_PAINT_STATUS_SKIPPED;
      }
      compute_params.dirty_x = dirty_left;
      compute_params.dirty_y = dirty_top;
      compute_params.dirty_cols = dirty_width;
      compute_params.dirty_rows = dirty_height;
      *(uint32_t*) _dirtyCount[slot].contents = 0;
    }
  }

  cb = [_queue commandBuffer];
  if (use_bin) {
    if (_timestamps[slot]) {
      MTLComputePassDescriptor *cache_pass =
        [MTLComputePassDescriptor computePassDescriptor];
      MTLComputePassSampleBufferAttachmentDescriptor *attachment =
        cache_pass.sampleBufferAttachments[0];
      attachment.sampleBuffer = _timestamps[slot];
      attachment.startOfEncoderSampleIndex = 0;
      attachment.endOfEncoderSampleIndex = 1;
      ce = [cb computeCommandEncoderWithDescriptor:cache_pass];
    } else {
      ce = [cb computeCommandEncoder];
    }
    [ce setComputePipelineState:_binPipeline];
    [ce setBuffer:cmd_buf offset:0 atIndex:0];
    [ce setBytes:&compute_params length:sizeof(compute_params) atIndex:1];
    [ce setBuffer:_commandBounds[slot] offset:0 atIndex:2];
    [ce setBuffer:_coarseBits[slot] offset:0 atIndex:3];
    [ce setBuffer:_tileHeaders[slot] offset:0 atIndex:4];
    [ce setBuffer:_tileIndices[slot] offset:0 atIndex:5];
    [ce setBuffer:_dirtyTiles[slot] offset:0 atIndex:6];
    [ce setBuffer:_dirtyCount[slot] offset:0 atIndex:7];
    [ce setBuffer:_paintCommands[slot] offset:0 atIndex:8];
    [ce dispatchThreads:MTLSizeMake(dirty_tile_count, 1, 1)
      threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
    [ce memoryBarrierWithScope:MTLBarrierScopeBuffers];
    [ce setComputePipelineState:_finalizePipeline];
    [ce setBuffer:_dirtyCount[slot] offset:0 atIndex:0];
    [ce setBytes:&compute_params length:sizeof(compute_params) atIndex:1];
    [ce setBuffer:_indirectArguments[slot] offset:0 atIndex:2];
    [ce dispatchThreads:MTLSizeMake(1, 1, 1)
      threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [ce memoryBarrierWithScope:MTLBarrierScopeBuffers];
    [ce endEncoding];
    if (compute_paint) {
      __unsafe_unretained id<MTLTexture> texture_table[
        TA_METAL_COMPUTE_TEXTURE_SLOTS];
      NSUInteger texture_index;
      if (_timestamps[slot]) {
        MTLComputePassDescriptor *paint_pass =
          [MTLComputePassDescriptor computePassDescriptor];
        MTLComputePassSampleBufferAttachmentDescriptor *attachment =
          paint_pass.sampleBufferAttachments[0];
        attachment.sampleBuffer = _timestamps[slot];
        attachment.startOfEncoderSampleIndex = 2;
        attachment.endOfEncoderSampleIndex = 3;
        ce = [cb computeCommandEncoderWithDescriptor:paint_pass];
      } else {
        ce = [cb computeCommandEncoder];
      }
      for (texture_index = 0;
          texture_index < TA_METAL_COMPUTE_TEXTURE_SLOTS; texture_index++) {
        id slot_texture = texture_index < _textures.count
          ? _textures[texture_index] : (id) _white;
        texture_table[texture_index] =
          [slot_texture isKindOfClass:[NSNull class]]
            ? _white : (id<MTLTexture>) slot_texture;
      }
      [ce setComputePipelineState:paint_pipeline];
      [ce setBuffer:cmd_buf offset:0 atIndex:0];
      [ce setBuffer:glyph_buf offset:0 atIndex:1];
      [ce setBuffer:vert_buf offset:0 atIndex:2];
      [ce setBytes:&compute_params length:sizeof(compute_params) atIndex:4];
      [ce setBuffer:_commandBounds[slot] offset:0 atIndex:5];
      [ce setBuffer:_commandClips[slot] offset:0 atIndex:6];
      [ce setBuffer:_commandTransforms[slot] offset:0 atIndex:8];
      [ce setBuffer:_tileHeaders[slot] offset:0 atIndex:9];
      [ce setBuffer:_tileIndices[slot] offset:0 atIndex:10];
      [ce setBuffer:_dirtyTiles[slot] offset:0 atIndex:11];
      [ce setBuffer:_textureFlags offset:0 atIndex:12];
      [ce setBuffer:_paintCommands[slot] offset:0 atIndex:13];
      [ce setTextures:texture_table
        withRange:NSMakeRange(0, TA_METAL_COMPUTE_TEXTURE_SLOTS)];
      [ce setTexture:_target atIndex:TA_METAL_COMPUTE_TEXTURE_SLOTS];
      [ce setSamplerState:_sampler atIndex:0];
      [ce setSamplerState:_linearSampler atIndex:1];
      paint_start = metal_now_ms();
      [ce dispatchThreadgroupsWithIndirectBuffer:_indirectArguments[slot]
        indirectBufferOffset:0
        threadsPerThreadgroup:simple_paint
          ? MTLSizeMake(4, 16, 1) : MTLSizeMake(16, 16, 1)];
      stats->paint_time_ms = metal_now_ms() - paint_start;
      [ce endEncoding];
    }
  } else {
    ce = [cb computeCommandEncoder];
    [ce setComputePipelineState:_cachePipeline];
    [ce setBuffer:cmd_buf offset:0 atIndex:0];
    [ce setBuffer:glyph_buf offset:0 atIndex:1];
    [ce setBuffer:vert_buf offset:0 atIndex:2];
    [ce setBuffer:tex_buf offset:0 atIndex:3];
    [ce setBuffer:prev_buf offset:0 atIndex:4];
    [ce setBuffer:cur_buf offset:0 atIndex:5];
    [ce setBuffer:_dirtyBuf offset:0 atIndex:6];
    [ce setBytes:&params length:sizeof(params) atIndex:7];
    [ce dispatchThreads:MTLSizeMake(tile_total, 1, 1)
      threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
    [ce endEncoding];
  }
  if (use_bin && compute_paint) {
    uint64_t signal_value;
    TaPendingFrame *pending;
    _signalValue++;
    signal_value = _signalValue;
    [cb encodeSignalEvent:_event value:signal_value];
    [cb commit];
    pending = &_pending[slot];
    memset(pending, 0, sizeof(*pending));
    pending->frame_id = frame->frame_id;
    pending->signal_value = signal_value;
    pending->status = TA_PAINT_STATUS_PAINTED;
    pending->painted = 1;
    pending->tile_total = stats->tiles_total;
    pending->command_count = stats->commands_total;
    pending->frame_allocs = (uint32_t) ta_memory_frame_allocs();
    pending->submit_ms = metal_now_ms() - submit_start;
    pending->hash_encode_ms = stats->hash_time_ms;
    pending->paint_encode_ms = stats->paint_time_ms;
    pending->uses_bin = 1;
    _pendingCommandBuffers[slot] = cb;
    pending->pending = 1;
    _slotCommandCount[slot] = frame->command_count;
    _lastFrameUsedBin = 1;
#ifndef NDEBUG
    assert(ta_memory_frame_allocs() == 0);
#endif
    _cacheValid = YES;
    if (!(frame->flags & TA_FRAME_ALLOW_SKIP)) { _hasFrameDigest = NO; }
    if (_synchronousSubmit) {
      [self retireSlot:slot];
      if (_deviceError) {
        stats->status = TA_PAINT_STATUS_ERROR_DEVICE;
        return TA_PAINT_STATUS_ERROR_DEVICE;
      }
      *stats = _completedStats[slot];
      return stats->status;
    }
    stats->tiles_painted = 0;
    stats->tiles_skipped = 0;
    stats->status = TA_PAINT_STATUS_PAINTED;
    stats->painted = 1;
    stats->frame_id = frame->frame_id;
    stats->frame_allocs = (uint32_t) ta_memory_frame_allocs();
    stats->submit_time_ms = metal_now_ms() - submit_start;
    stats->wait_time_ms = 0.0;
    return TA_PAINT_STATUS_PAINTED;
  }
  [cb commit];
  {
    double wait_start = metal_now_ms();
    [cb waitUntilCompleted];
    stats->wait_time_ms = metal_now_ms() - wait_start;
  }
  stats->hash_time_ms = metal_now_ms() - phase_start;
  if (cb.status != MTLCommandBufferStatusCompleted || cb.error) {
    _cacheValid = NO;
    stats->status = TA_PAINT_STATUS_ERROR_DEVICE;
    return TA_PAINT_STATUS_ERROR_DEVICE;
  }

  dirty_flags = (uint32_t*) _dirtyBuf.contents;
  for (i = 0; i < tile_total; i++) {
    if (dirty_flags[i]) { dirty_count++; }
  }
  stats->tiles_painted = dirty_count;
  stats->tiles_skipped = stats->tiles_total - dirty_count;
  stats->frame_id = frame->frame_id;
  if (dirty_count == 0) {
    _cacheValid = YES;
    if (!(frame->flags & TA_FRAME_ALLOW_SKIP)) { _hasFrameDigest = NO; }
    stats->tiles_skipped = stats->tiles_total;
    stats->frame_id = frame->frame_id;
    stats->status = TA_PAINT_STATUS_SKIPPED;
    return TA_PAINT_STATUS_SKIPPED;
  }
  if (use_bin) {
    TaTileHeader *headers = (TaTileHeader*) _tileHeaders[slot].contents;
    uint32_t commands_binned = 0;
    uint32_t max_per_tile = 0;
    uint32_t overflows = 0;
    uint32_t draws_encoded = 0;
    for (i = 0; i < tile_total; i++) {
      if (headers[i].overflow) {
        commands_binned += frame->command_count;
        overflows++;
      } else {
        commands_binned += headers[i].count;
        if (headers[i].count > max_per_tile) {
          max_per_tile = headers[i].count;
        }
      }
      if (dirty_flags[i]) {
        draws_encoded += headers[i].draws;
      }
    }
    stats->commands_binned = commands_binned;
    stats->max_commands_per_tile = max_per_tile;
    stats->tile_list_overflows = overflows;
    stats->draw_calls = draws_encoded;
  }
  /* exact vertex demand, including one glyph run per glyph command */
  max_tris = 12;
  for (i = 0; i < frame->command_count; i++) {
    const ta_GpuCommand *cmd = &frame->commands[i];
    if (cmd->type == TA_GPU_GLYPHS) {
      uint32_t n = cmd->data1;
      if (cmd->data0 >= frame->glyph_count) { n = 0; }
      else if (n > frame->glyph_count - cmd->data0) {
        n = frame->glyph_count - cmd->data0;
      }
      max_tris += (uint64_t) n * 6;
    } else if (cmd->type == TA_GPU_LINES) {
      max_tris += ((uint64_t) cmd->data1 / 2u) * 6u;
    } else if (cmd->type == TA_GPU_TRIANGLES) {
      max_tris += cmd->data1;
    } else if (cmd->type >= TA_GPU_RECT && cmd->type <= TA_GPU_TEXTURE) {
      max_tris += 6;
    }
  }
  if (max_tris > _maxDrawVerts) {
    _cacheValid = NO;
    stats->status = TA_PAINT_STATUS_ERROR_CAPACITY;
    return TA_PAINT_STATUS_ERROR_CAPACITY;
  }
  verts = _drawVerts;
  draws = _draws;

  for (i = 0; i < frame->command_count; i++) {
    const ta_GpuCommand *cmd = &frame->commands[i];
    TaMetalDraw *draw;
    ta_Rect r = rect_make((int) cmd->x, (int) cmd->y,
      (int) cmd->w, (int) cmd->h);
    if (cmd->type == TA_GPU_CLIP_SET) {
      clip = intersect_rect(r, rect_make(0, 0, _width, _height));
      depth = 0;
      continue;
    }
    if (cmd->type == TA_GPU_CLIP_PUSH) {
      if (depth < (int) (sizeof(stack) / sizeof(stack[0]))) {
        stack[depth++] = clip;
      }
      clip = intersect_rect(clip, r);
      continue;
    }
    if (cmd->type == TA_GPU_CLIP_POP) {
      if (depth > 0) { clip = stack[--depth]; }
      continue;
    }
    if (cmd->type == TA_GPU_RECT) {
      ta_Rect scissor = intersect_rect(clip, r);
      float radius = cmd->p0;
      if (scissor.w <= 0 || scissor.h <= 0) { continue; }
      if (radius > 0.0f) {
        push_shape_quad(&verts[vert_count], r, cmd->color, 4.0f,
          radius, cmd->w * 0.5f, cmd->h * 0.5f);
      } else {
        push_quad(&verts[vert_count], r, 0, 0, 1, 1, cmd->color);
      }
      draw = &draws[draw_count++];
      draw->texture = _white;
      draw->linear = 0;
      draw->scissor = scissor;
      draw->first = vert_count;
      draw->count = 6;
      vert_count += 6;
    } else if (cmd->type == TA_GPU_CIRCLE) {
      ta_Rect scissor = intersect_rect(clip, r);
      if (scissor.w <= 0 || scissor.h <= 0) { continue; }
      push_shape_quad(&verts[vert_count], r, cmd->color, 1.0f, 0.0f, 0.0f, 0.0f);
      draw = &draws[draw_count++];
      draw->texture = _white;
      draw->linear = 0;
      draw->scissor = scissor;
      draw->first = vert_count;
      draw->count = 6;
      vert_count += 6;
    } else if (cmd->type == TA_GPU_RING) {
      ta_Rect scissor = intersect_rect(clip, r);
      float min_dim = (float) min_int((int) cmd->w, (int) cmd->h);
      float thickness = min_dim > 0 ? cmd->p0 / (min_dim * 0.5f) : 0.0f;
      if (scissor.w <= 0 || scissor.h <= 0) { continue; }
      push_shape_quad(&verts[vert_count], r, cmd->color, 2.0f, thickness, 0.0f, 0.0f);
      draw = &draws[draw_count++];
      draw->texture = _white;
      draw->linear = 0;
      draw->scissor = scissor;
      draw->first = vert_count;
      draw->count = 6;
      vert_count += 6;
    } else if (cmd->type == TA_GPU_DIAMOND) {
      ta_Rect scissor = intersect_rect(clip, r);
      if (scissor.w <= 0 || scissor.h <= 0) { continue; }
      push_shape_quad(&verts[vert_count], r, cmd->color, 3.0f, 0.0f, 0.0f, 0.0f);
      draw = &draws[draw_count++];
      draw->texture = _white;
      draw->linear = 0;
      draw->scissor = scissor;
      draw->first = vert_count;
      draw->count = 6;
      vert_count += 6;
    } else if (cmd->type == TA_GPU_TEXTURE) {
      ta_Rect scissor = intersect_rect(clip, r);
      if (scissor.w <= 0 || scissor.h <= 0) { continue; }
      {
        id<MTLTexture> tex = [self textureFor:cmd->texture];
        if (!tex) { continue; }
        push_quad(&verts[vert_count], r,
          cmd->p0, cmd->p1, cmd->p2, cmd->p3, cmd->color);
        draw = &draws[draw_count++];
        draw->texture = tex;
        draw->linear = self.textureLinear[(cmd->texture & 0xffffu) - 1];
      }
      draw->scissor = scissor;
      draw->first = vert_count;
      draw->count = 6;
      vert_count += 6;
    } else if (cmd->type == TA_GPU_GLYPHS) {
      uint32_t g;
      ta_Rect scissor = intersect_rect(clip, r);
      uint32_t first = vert_count;
      if (scissor.w <= 0 || scissor.h <= 0) { continue; }
      for (g = 0; g < cmd->data1; g++) {
        uint32_t gi = cmd->data0 + g;
        const ta_Glyph *glyph;
        float gx, gy;
        if (gi >= frame->glyph_count) { break; }
        glyph = &frame->glyphs[gi];
        /* Glyphs are rasterized at the device scale. Snap the quad origin to
        ** the device pixel grid so linear sampling reads texel centres exactly;
        ** cell sizes are already an integer number of device pixels. */
        gx = roundf(glyph->x * _scale) / _scale;
        gy = roundf(glyph->y * _scale) / _scale;
        push_quad_f(&verts[vert_count],
          gx, gy,
          roundf((glyph->x + glyph->w) * _scale) / _scale - gx,
          roundf((glyph->y + glyph->h) * _scale) / _scale - gy,
          glyph->u0, glyph->v0, glyph->u1, glyph->v1, cmd->color);
        vert_count += 6;
      }
      if (vert_count > first) {
        id<MTLTexture> tex = [self textureFor:cmd->texture];
        if (!tex) {
          vert_count = first;
          continue;
        }
        draw = &draws[draw_count++];
        draw->texture = tex;
        draw->linear = self.textureLinear[(cmd->texture & 0xffffu) - 1];
        draw->scissor = scissor;
        draw->first = first;
        draw->count = vert_count - first;
      }
    } else if (cmd->type == TA_GPU_TRIANGLES) {
      uint32_t first = vert_count;
      uint32_t v;
      ta_Rect scissor = intersect_rect(clip, r);
      if (scissor.w <= 0 || scissor.h <= 0) { continue; }
      for (v = 0; v + 2 < cmd->data1; v += 3) {
        uint32_t base = cmd->data0 + v;
        uint32_t corner;
        if (base + 2 >= frame->vertex_count) { break; }
        for (corner = 0; corner < 3; corner++) {
          const ta_Vertex *source = &frame->vertices[base + corner];
          TaMetalVertex *target = &verts[vert_count++];
          target->x = source->x;
          target->y = source->y;
          target->u = source->u;
          target->v = source->v;
          target->r = source->color.r / 255.0f;
          target->g = source->color.g / 255.0f;
          target->b = source->color.b / 255.0f;
          target->a = source->color.a / 255.0f;
          target->shape_type = 0;
          target->shape_p0 = 0;
          target->shape_p1 = 0;
          target->shape_p2 = 0;
        }
      }
      if (vert_count > first) {
        draw = &draws[draw_count++];
        draw->texture = _white;
        draw->linear = 0;
        draw->scissor = scissor;
        draw->first = first;
        draw->count = vert_count - first;
      }
    } else if (cmd->type == TA_GPU_LINES) {
      uint32_t first = vert_count;
      uint32_t v;
      float half_width = cmd->p0 > 0.0f ? cmd->p0 * 0.5f : 0.5f;
      ta_Rect scissor = intersect_rect(clip, r);
      if (scissor.w <= 0 || scissor.h <= 0) { continue; }
      for (v = 0; v + 1 < cmd->data1; v += 2) {
        uint32_t base = cmd->data0 + v;
        const ta_Vertex *a;
        const ta_Vertex *b;
        float dx, dy, length, normal_x, normal_y;
        if (base + 1 >= frame->vertex_count) { break; }
        a = &frame->vertices[base];
        b = &frame->vertices[base + 1];
        dx = b->x - a->x;
        dy = b->y - a->y;
        length = sqrtf(dx * dx + dy * dy);
        if (length < 1.0e-6f) { continue; }
        normal_x = -dy / length * half_width;
        normal_y = dx / length * half_width;
        {
          TaMetalVertex quad[6];
          TaMetalVertex *target = quad;
          uint32_t corner;
          struct { float x, y; const ta_Vertex *source; } points[4] = {
            { a->x + normal_x, a->y + normal_y, a },
            { a->x - normal_x, a->y - normal_y, a },
            { b->x - normal_x, b->y - normal_y, b },
            { b->x + normal_x, b->y + normal_y, b }
          };
          int order[6] = { 0, 1, 2, 0, 2, 3 };
          for (corner = 0; corner < 6; corner++) {
            int point = order[corner];
            target[corner].x = points[point].x;
            target[corner].y = points[point].y;
            target[corner].u = 0;
            target[corner].v = 0;
            target[corner].r = points[point].source->color.r / 255.0f;
            target[corner].g = points[point].source->color.g / 255.0f;
            target[corner].b = points[point].source->color.b / 255.0f;
            target[corner].a = points[point].source->color.a / 255.0f;
            target[corner].shape_type = 0;
            target[corner].shape_p0 = 0;
            target[corner].shape_p1 = 0;
            target[corner].shape_p2 = 0;
          }
          memcpy(&verts[vert_count], quad, sizeof(quad));
          vert_count += 6;
        }
      }
      if (vert_count > first) {
        draw = &draws[draw_count++];
        draw->texture = _white;
        draw->linear = 0;
        draw->scissor = scissor;
        draw->first = first;
        draw->count = vert_count - first;
      }
    }
  }

  vertex_buffer = nil;
  if (vert_count > 0) {
    vertex_buffer = _drawVertBufs[slot];
    memcpy(vertex_buffer.contents, verts,
      (size_t) vert_count * sizeof(TaMetalVertex));
  }

  {
    uint32_t tiles = (uint32_t) (_cols * _rows);
    unsigned char *seen = _seen;
    ta_Rect *runs = _runs;
    uint32_t run_count = 0;
    uint32_t run;
    int paint_failed = 0;
    id<MTLCommandBuffer> pcb;
    id<MTLRenderCommandEncoder> enc;

    memset(seen, 0, tiles);

    /* Merge adjacent dirty tiles into rectangles. A window drag otherwise
    ** turns into hundreds of tiny render passes and draws. */
    for (tile_y = 0; tile_y < _rows; tile_y++) {
      for (tile_x = 0; tile_x < _cols; tile_x++) {
        uint32_t tid = (uint32_t) (tile_y * _cols + tile_x);
        int x1 = tile_x, y1 = tile_y, x2 = tile_x, y2 = tile_y;
        int xx, yy;
        if (!dirty_flags[tid] || seen[tid]) { continue; }
        while (x2 + 1 < _cols) {
          uint32_t t = (uint32_t) (y1 * _cols + x2 + 1);
          if (!dirty_flags[t] || seen[t]) { break; }
          x2++;
        }
        while (y2 + 1 < _rows) {
          int ok = 1;
          for (xx = x1; xx <= x2; xx++) {
            uint32_t t = (uint32_t) ((y2 + 1) * _cols + xx);
            if (!dirty_flags[t] || seen[t]) { ok = 0; break; }
          }
          if (!ok) { break; }
          y2++;
        }
        for (yy = y1; yy <= y2; yy++) {
          for (xx = x1; xx <= x2; xx++) {
            seen[yy * _cols + xx] = 1;
          }
        }
        runs[run_count++] = rect_make(
          x1 * _tileSize, y1 * _tileSize,
          min_int((x2 + 1) * _tileSize, _width) - x1 * _tileSize,
          min_int((y2 + 1) * _tileSize, _height) - y1 * _tileSize);
      }
    }

    phase_start = metal_now_ms();
    pcb = [_queue commandBuffer];
    enc = [pcb renderCommandEncoderWithDescriptor:_renderPass];
    [enc setViewport:(MTLViewport){ 0, 0, _pixelWidth, _pixelHeight, 0, 1 }];
    for (run = 0; run < run_count; run++) {
      ta_Rect rect = runs[run];
      TaMetalVertex clear_quad[6];
      float viewport[2] = { (float) _width, (float) _height };
      uint32_t d;

      push_quad(clear_quad, rect, 0, 0, 1, 1, color_make(0, 0, 0, 0));
      [enc setRenderPipelineState:_clearPipeline];
      [enc setVertexBytes:clear_quad length:sizeof(clear_quad) atIndex:0];
      [enc setVertexBytes:viewport length:sizeof(viewport) atIndex:1];
      [enc setFragmentTexture:_white atIndex:0];
      [enc setScissorRect:(MTLScissorRect){
        (NSUInteger) (rect.x * _scale), (NSUInteger) (rect.y * _scale),
        (NSUInteger) (rect.w * _scale), (NSUInteger) (rect.h * _scale) }];
      [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];

      if (draw_count > 0) {
        [enc setRenderPipelineState:_uiPipeline];
        [enc setVertexBuffer:vertex_buffer offset:0 atIndex:0];
        [enc setVertexBytes:viewport length:sizeof(viewport) atIndex:1];
        for (d = 0; d < draw_count; d++) {
          ta_Rect sc = intersect_rect(draws[d].scissor, rect);
          if (sc.w <= 0 || sc.h <= 0) { continue; }
          [enc setScissorRect:(MTLScissorRect){
            (NSUInteger) (sc.x * _scale), (NSUInteger) (sc.y * _scale),
            (NSUInteger) (sc.w * _scale), (NSUInteger) (sc.h * _scale) }];
          [enc setFragmentSamplerState:
            draws[d].linear ? _linearSampler : _sampler atIndex:0];
          [enc setFragmentTexture:draws[d].texture atIndex:0];
          [enc drawPrimitives:MTLPrimitiveTypeTriangle
            vertexStart:draws[d].first vertexCount:draws[d].count];
          stats->draw_calls++;
        }
      }
    }
    [enc endEncoding];
    [pcb commit];
    [pcb waitUntilCompleted];
    stats->paint_time_ms = metal_now_ms() - phase_start;
    stats->wait_time_ms += stats->paint_time_ms;
    if (pcb.status != MTLCommandBufferStatusCompleted || pcb.error) {
      paint_failed = 1;
    }
    if (paint_failed) {
      _cacheValid = NO;
      stats->painted = 0;
      stats->status = TA_PAINT_STATUS_ERROR_DEVICE;
      return TA_PAINT_STATUS_ERROR_DEVICE;
    }
  }
#ifndef NDEBUG
  assert(ta_memory_frame_allocs() == 0);
#endif
  _cacheValid = YES;
  if (!(frame->flags & TA_FRAME_ALLOW_SKIP)) { _hasFrameDigest = NO; }
  {
    uint32_t draw_commands = 0;
    for (i = 0; i < frame->command_count; i++) {
      ta_GpuCommandType type = frame->commands[i].type;
      if (type >= TA_GPU_RECT && type <= TA_GPU_TRIANGLES) { draw_commands++; }
    }
    stats->draw_commands = draw_commands;
    stats->state_commands = frame->command_count > draw_commands
      ? frame->command_count - draw_commands : 0;
  }
  stats->frame_allocs = (uint32_t) ta_memory_frame_allocs();
  stats->frame_id = frame->frame_id;
  stats->painted = 1;
  stats->status = TA_PAINT_STATUS_PAINTED;
  stats->submit_time_ms = metal_now_ms() - submit_start;
  _slotCommandCount[slot] = frame->command_count;
  _lastFrameUsedBin = (int) use_bin;
  return TA_PAINT_STATUS_PAINTED;
}


- (int)readPixels:(void*)pixels stride:(int)stride {
  NSUInteger length;
  id<MTLBuffer> buffer;
  id<MTLCommandBuffer> cb;
  id<MTLBlitCommandEncoder> blit;
  int row;
  if (!_target || !pixels || stride < _pixelWidth * 4 ||
      _pixelWidth <= 0 || _pixelHeight <= 0) {
    return 0;
  }
  length = (NSUInteger) _pixelWidth * (NSUInteger) _pixelHeight * 4u;
  buffer = [_device newBufferWithLength:length
    options:MTLResourceStorageModeShared];
  if (!buffer) { return 0; }
  cb = [_queue commandBuffer];
  blit = [cb blitCommandEncoder];
  [blit copyFromTexture:_target sourceSlice:0 sourceLevel:0
    sourceOrigin:MTLOriginMake(0, 0, 0)
    sourceSize:MTLSizeMake(_pixelWidth, _pixelHeight, 1)
    toBuffer:buffer destinationOffset:0
    destinationBytesPerRow:(NSUInteger) _pixelWidth * 4u
    destinationBytesPerImage:length];
  [blit endEncoding];
  [cb commit];
  [cb waitUntilCompleted];
  if (cb.status != MTLCommandBufferStatusCompleted || cb.error) {
    return 0;
  }
  [self flushFrames];
  for (row = 0; row < _pixelHeight; row++) {
    memcpy((unsigned char*) pixels + (size_t) row * (size_t) stride,
      (const unsigned char*) buffer.contents +
        (size_t) row * (size_t) _pixelWidth * 4u,
      (size_t) _pixelWidth * 4u);
  }
  return 1;
}


- (int)present {
  id<CAMetalDrawable> drawable = [_layer nextDrawable];
  id<MTLCommandBuffer> cb;
  id<MTLBlitCommandEncoder> blit;
  if (!drawable || !_target) { return 0; }
  cb = [_queue commandBuffer];
  blit = [cb blitCommandEncoder];
  [blit copyFromTexture:_target sourceSlice:0 sourceLevel:0
    sourceOrigin:MTLOriginMake(0, 0, 0)
    sourceSize:MTLSizeMake(_pixelWidth, _pixelHeight, 1)
    toTexture:drawable.texture destinationSlice:0 destinationLevel:0
    destinationOrigin:MTLOriginMake(0, 0, 0)];
  [blit endEncoding];
  [cb presentDrawable:drawable];
  [cb commit];
  return 1;
}

@end


struct ta_MetalBackend {
  ta_Backend backend;
  void *impl;
  int width, height;
};

static ta_MetalBackend *metal_from_backend(ta_Backend *backend) {
  return (ta_MetalBackend*) backend->user;
}

static TaMetalState *state_from_backend(ta_Backend *backend) {
  ta_MetalBackend *mb = metal_from_backend(backend);
  return (__bridge TaMetalState*) mb->impl;
}

static int metal_init(ta_Backend *backend, const ta_SurfaceDesc *desc) {
  (void) backend; (void) desc; return 1;
}
static void metal_shutdown(ta_Backend *backend) { (void) backend; }

static int metal_resize(ta_Backend *backend, int width, int height, float scale) {
  ta_MetalBackend *mb = metal_from_backend(backend);
  TaMetalState *state = state_from_backend(backend);
  (void) scale;
  [state resize:width height:height];
  mb->width = width;
  mb->height = height;
  return 1;
}

static int metal_create_texture(ta_Backend *backend,
  const ta_TextureDesc *desc, ta_TextureId *texture)
{
  TaMetalState *state = state_from_backend(backend);
  *texture = [state createTexture:desc];
  return *texture != 0;
}

static void metal_destroy_texture(ta_Backend *backend, ta_TextureId texture) {
  TaMetalState *state = state_from_backend(backend);
  uint32_t index = texture & 0xffffu;
  uint32_t generation = texture >> 16;
  if (index > 0 && index <= state.maxTextures &&
      state.textureGens[index - 1] == generation) {
    state.textures[index - 1] = [NSNull null];
    state.textureGens[index - 1]++;
    state.textureLinear[index - 1] = 0;
    state.textureR8[index - 1] = 0;
    [state updateTextureFlagsAtIndex:index - 1];
    [state invalidateCache];
  }
}

static int metal_update_texture(ta_Backend *backend, ta_TextureId texture,
  const ta_TextureUpdate *update)
{
  TaMetalState *state = state_from_backend(backend);
  uint32_t index = texture & 0xffffu;
  uint32_t generation = texture >> 16;
  id<MTLTexture> target;
  if (!update || index == 0 || index > state.maxTextures ||
      state.textureGens[index - 1] != generation) {
    return 0;
  }
  target = state.textures[index - 1];
  if (!target || [target isKindOfClass:[NSNull class]]) { return 0; }
  if (update->w <= 0 || update->h <= 0 || update->x < 0 || update->y < 0 ||
      update->x + update->w > (int) target.width ||
      update->y + update->h > (int) target.height ||
      !update->pixels || update->stride < update->w) {
    return 0;
  }
  if (state.textureR8[index - 1]) {
    unsigned char *scratch = (unsigned char*) state.uploadScratch;
    size_t bytes = (size_t) update->w * (size_t) update->h * 4u;
    int row;
    if (bytes > TA_METAL_UPLOAD_SCRATCH) { return 0; }
    for (row = 0; row < update->h; row++) {
      const unsigned char *source = (const unsigned char*) update->pixels +
        (size_t) row * (size_t) update->stride;
      unsigned char *destination = scratch + (size_t) row *
        (size_t) update->w * 4u;
      int column;
      for (column = 0; column < update->w; column++) {
        destination[column * 4 + 0] = 255;
        destination[column * 4 + 1] = 255;
        destination[column * 4 + 2] = 255;
        destination[column * 4 + 3] = source[column];
      }
    }
    [target replaceRegion:MTLRegionMake2D(update->x, update->y, update->w,
      update->h) mipmapLevel:0 withBytes:scratch
      bytesPerRow:(NSUInteger) update->w * 4u];
  } else {
    [target replaceRegion:MTLRegionMake2D(update->x, update->y, update->w,
      update->h) mipmapLevel:0 withBytes:update->pixels
      bytesPerRow:(NSUInteger) update->stride];
  }
  [state invalidateCache];
  return 1;
}

static int metal_submit(ta_Backend *backend, const ta_Frame *frame,
  ta_PaintStats *stats)
{
  TaMetalState *state = state_from_backend(backend);
  return [state submit:frame stats:stats];
}

static int metal_present(ta_Backend *backend) {
  return [state_from_backend(backend) present];
}

static void metal_invalidate(ta_Backend *backend, ta_Rect rect) {
  (void) rect;
  [state_from_backend(backend) invalidateCache];
}

static ta_BackendVTable metal_vtable = {
  TA_GPU_ABI_VERSION,
  "metal",
  metal_init,
  metal_shutdown,
  metal_resize,
  metal_create_texture,
  metal_destroy_texture,
  metal_update_texture,
  metal_submit,
  metal_present,
  metal_invalidate
};


ta_MetalBackend *ta_metal_create(void *ns_view,
  int width, int height, const ta_MetalConfig *config)
{
  ta_MetalBackend *mb;
  TaMetalState *state;
  int tile_size = config && config->tile_size > 0 ? config->tile_size : 16;
  mb = ta_memory_calloc(1, sizeof(*mb));
  if (!mb) { return NULL; }
  state = [[TaMetalState alloc] initWithView:(__bridge NSView*) ns_view
    width:width height:height tileSize:tile_size config:config];
  if (!state) { ta_memory_free(mb); return NULL; }
  mb->impl = (void*) CFBridgingRetain(state);
  mb->backend.vt = &metal_vtable;
  mb->backend.user = mb;
  mb->width = width;
  mb->height = height;
  return mb;
}


void ta_metal_destroy(ta_MetalBackend *mb) {
  if (!mb) { return; }
  if (mb->impl) {
    [state_from_backend(&mb->backend) flushFrames];
    CFBridgingRelease(mb->impl);
  }
  ta_memory_free(mb);
}


ta_Backend *ta_metal_backend(ta_MetalBackend *mb) {
  return &mb->backend;
}


int ta_metal_resize(ta_MetalBackend *mb, int width, int height) {
  return metal_resize(&mb->backend, width, height, 1.0f);
}


int ta_metal_present(ta_MetalBackend *mb) {
  return metal_present(&mb->backend);
}


int ta_metal_read_pixels(ta_MetalBackend *mb, void *pixels, int stride) {
  if (!mb || !mb->impl) { return 0; }
  return [state_from_backend(&mb->backend) readPixels:pixels stride:stride];
}


int ta_metal_flush(ta_MetalBackend *mb) {
  if (!mb || !mb->impl) { return 0; }
  return [state_from_backend(&mb->backend) flushFrames] ? 1 : 0;
}


int ta_metal_last_stats(ta_MetalBackend *mb, ta_PaintStats *stats) {
  if (!mb || !mb->impl) { return 0; }
  return [state_from_backend(&mb->backend) copyLastStats:stats] ? 1 : 0;
}
