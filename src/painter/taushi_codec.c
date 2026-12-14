/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <string.h>
#include "taushi_codec.h"

#define CODEC_RUN_FLAG 0x80u
#define CODEC_BLOCK_MAX 128u

size_t ta_command_stream_compress_bound(uint32_t count) {
  size_t input_size;
  if (count == 0) { return 0; }
  input_size = (size_t) count * sizeof(ta_GpuCommand);
  /* One tag per 128 literal bytes, plus a possible zero-run tag. */
  return input_size + input_size / CODEC_BLOCK_MAX + 1;
}

size_t ta_command_stream_compress(const ta_GpuCommand *commands,
  uint32_t count, void *output, size_t capacity)
{
  const unsigned char *input;
  unsigned char *bytes = output;
  size_t input_size;
  size_t position = 0;
  size_t written = 0;
  if (!commands || !output || count == 0) { return 0; }
  input = (const unsigned char*) commands;
  input_size = (size_t) count * sizeof(ta_GpuCommand);
  while (position < input_size) {
    size_t zero_run = 0;
    while (zero_run < CODEC_BLOCK_MAX &&
        position + zero_run < input_size &&
        input[position + zero_run] == 0) {
      zero_run++;
    }
    if (zero_run >= 3) {
      if (written + 1 > capacity) { return 0; }
      bytes[written++] = (unsigned char) (CODEC_RUN_FLAG |
        (zero_run - 1));
      position += zero_run;
    } else {
      size_t literal_start = position;
      size_t literal_size;
      while (position < input_size &&
          position - literal_start < CODEC_BLOCK_MAX) {
        if (input[position] == 0 &&
            position + 2 < input_size &&
            input[position + 1] == 0 && input[position + 2] == 0) {
          break;
        }
        position++;
      }
      literal_size = position - literal_start;
      if (literal_size == 0) { continue; }
      if (written + 1 + literal_size > capacity) { return 0; }
      bytes[written++] = (unsigned char) (literal_size - 1);
      memcpy(&bytes[written], &input[literal_start], literal_size);
      written += literal_size;
    }
  }
  return written;
}

int ta_command_stream_decompress(const void *input, size_t input_size,
  ta_GpuCommand *commands, uint32_t capacity, uint32_t *count)
{
  const unsigned char *bytes = input;
  unsigned char *output = (unsigned char*) commands;
  size_t input_position = 0;
  size_t output_position = 0;
  size_t output_capacity = (size_t) capacity * sizeof(ta_GpuCommand);
  if (!input || !commands || !count || capacity == 0) { return 0; }
  while (input_position < input_size) {
    unsigned char tag = bytes[input_position++];
    size_t block_size = (size_t) (tag & 0x7fu) + 1;
    if (tag & CODEC_RUN_FLAG) {
      if (output_position + block_size > output_capacity) { return 0; }
      memset(&output[output_position], 0, block_size);
      output_position += block_size;
    } else {
      if (input_position + block_size > input_size) { return 0; }
      if (output_position + block_size > output_capacity) { return 0; }
      memcpy(&output[output_position], &bytes[input_position], block_size);
      input_position += block_size;
      output_position += block_size;
    }
  }
  if (output_position % sizeof(ta_GpuCommand) != 0) { return 0; }
  *count = (uint32_t) (output_position / sizeof(ta_GpuCommand));
  return 1;
}
