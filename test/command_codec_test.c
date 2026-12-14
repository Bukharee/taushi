#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "taushi.h"
#include "taushi_gpu.h"
#include "taushi_codec.h"

static ta_GpuCommand commands[128];
static ta_GpuCommand decoded[128];
static unsigned char compressed[128 * 64 * 2];

static void fill_command(ta_GpuCommand *command, int index) {
  memset(command, 0, sizeof(*command));
  command->type = (ta_GpuCommandType) (1 + index % 4);
  command->x = (float) (index * 7);
  command->y = (float) (index * 3);
  command->w = 20.0f;
  command->h = 10.0f;
  command->color = ta_color(index * 11, index * 5, 200, 255);
  command->texture = TA_GPU_NO_TEXTURE;
}

static void test_roundtrip(void) {
  uint32_t count = 0;
  size_t bytes;
  int index;
  for (index = 0; index < 128; index++) {
    fill_command(&commands[index], index);
  }
  bytes = ta_command_stream_compress(commands, 128, compressed,
    sizeof(compressed));
  assert(bytes > 0);
  assert(bytes < 128 * sizeof(ta_GpuCommand));
  assert(ta_command_stream_decompress(compressed, bytes, decoded, 128,
    &count));
  assert(count == 128);
  assert(memcmp(commands, decoded, sizeof(commands)) == 0);
  printf("ok: command stream roundtrip (%zu of %zu bytes)\n", bytes,
    sizeof(commands));
}

static void test_zero_runs(void) {
  uint32_t count = 0;
  size_t bytes;
  memset(commands, 0, sizeof(commands));
  bytes = ta_command_stream_compress(commands, 64, compressed,
    sizeof(compressed));
  assert(bytes > 0);
  assert(bytes < 64);
  assert(ta_command_stream_decompress(compressed, bytes, decoded, 64,
    &count));
  assert(count == 64);
  assert(memcmp(commands, decoded, sizeof(ta_GpuCommand) * 64) == 0);
  printf("ok: zero command stream compresses to %zu bytes\n", bytes);
}

static void test_failures(void) {
  uint32_t count = 0;
  size_t bytes;
  fill_command(&commands[0], 1);
  assert(ta_command_stream_compress(commands, 1, compressed, 1) == 0);
  bytes = ta_command_stream_compress(commands, 1, compressed,
    sizeof(compressed));
  assert(bytes > 0);
  assert(!ta_command_stream_decompress(compressed, bytes - 1, decoded, 1,
    &count));
  assert(!ta_command_stream_decompress(compressed, bytes, decoded, 0,
    &count));
  {
    unsigned char bad[2] = { 0x80, 0x00 };
    assert(!ta_command_stream_decompress(bad, sizeof(bad), decoded, 1,
      &count));
  }
  printf("ok: codec rejects truncated and undersized buffers\n");
}

int main(void) {
  test_roundtrip();
  test_zero_runs();
  test_failures();
  printf("all command codec tests passed\n");
  return 0;
}
