#include <assert.h>
#include <string.h>
#include "taushi.h"
#include "taushi_gpu.h"
#include "taushi_cpu.h"

#define WIDTH 8
#define HEIGHT 1
#define TILE_SIZE 32

static unsigned pixels[WIDTH * HEIGHT];
static ta_CacheTile tiles[1];
static ta_CpuBackend cpu;
static ta_GpuCommand commands[1];
static ta_Frame frame;

static void run_texture(ta_TextureId texture, float width) {
  memset(pixels, 0, sizeof(pixels));
  memset(commands, 0, sizeof(commands));
  memset(&frame, 0, sizeof(frame));
  commands[0].type = TA_GPU_TEXTURE;
  commands[0].x = 0.0f;
  commands[0].y = 0.0f;
  commands[0].w = width;
  commands[0].h = 1.0f;
  commands[0].texture = texture;
  commands[0].color = ta_color(255, 255, 255, 255);
  commands[0].p0 = 0.0f;
  commands[0].p1 = 0.0f;
  commands[0].p2 = 1.0f;
  commands[0].p3 = 1.0f;
  frame.commands = commands;
  frame.command_count = 1;
  frame.flags = TA_FRAME_FORCE_PAINT;
  assert(cpu.backend.vt->submit(&cpu.backend, &frame, &(ta_PaintStats) { 0 })
    >= 0);
}

static int red_at(int x) { return (int) ((pixels[x] >> 16) & 0xff); }
static int green_at(int x) { return (int) ((pixels[x] >> 8) & 0xff); }
static int blue_at(int x) { return (int) (pixels[x] & 0xff); }

int main(void) {
  unsigned char source[4 * 4] = {
    255, 0, 0, 255,   0, 255, 0, 255,   0, 0, 255, 255,   255, 255, 255, 255
  };
  ta_TextureDesc desc;
  ta_TextureId nearest_texture;
  ta_TextureId smooth_texture;

  assert(ta_cpu_backend_init(&cpu, pixels, WIDTH, HEIGHT, TILE_SIZE,
    tiles, 1));

  memset(&desc, 0, sizeof(desc));
  desc.width = 4;
  desc.height = 1;
  desc.format = TA_TEXTURE_RGBA8;
  desc.native = source;
  assert(cpu.backend.vt->create_texture(&cpu.backend, &desc,
    &nearest_texture));

  desc.flags = TA_TEXTURE_SMOOTH;
  assert(cpu.backend.vt->create_texture(&cpu.backend, &desc,
    &smooth_texture));

  /* Nearest sampling reproduces the first four texels exactly. */
  run_texture(nearest_texture, 4.0f);
  assert(red_at(0) == 255 && green_at(0) == 0);
  assert(red_at(1) == 0 && green_at(1) == 255);
  assert(blue_at(2) == 255);
  assert(red_at(3) == 255 && green_at(3) == 255 && blue_at(3) == 255);

  /* Smooth sampling blends neighbours when the texture is magnified. */
  run_texture(smooth_texture, 8.0f);
  assert(red_at(0) == 255 && green_at(0) == 0 && blue_at(0) == 0);
  assert(red_at(1) > 150 && red_at(1) < 220);
  assert(green_at(1) > 35 && green_at(1) < 100);
  assert(red_at(2) > 35 && red_at(2) < 100);
  assert(green_at(2) > 150 && green_at(2) < 220);
  assert(blue_at(3) > 35 && blue_at(3) < 100);
  assert(green_at(3) > 150 && green_at(3) < 220);

  return 0;
}
