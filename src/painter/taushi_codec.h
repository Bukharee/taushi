/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_CODEC_H
#define TAUSHI_CODEC_H

#include <stddef.h>
#include <stdint.h>
#include "taushi_display.h"

/*
** Optional byte-oriented compression for the fixed 64-byte command stream.
**
** Commands contain long zero runs (unused parameters, reserved fields, zero
** colours), so a PackBits-style encoder is enough to cut upload bandwidth
** without changing the command ABI. The codec is pure and allocation-free:
** both directions write into caller-owned storage.
**
** A backend may upload compressed commands and decode them in a compute pass,
** or use the codec for a transport/benchmark. The in-memory ta_Frame and all
** painter semantics remain uncompressed.
*/

/* Worst-case output size for `count` commands. */
size_t ta_command_stream_compress_bound(uint32_t count);

/* Compress `count` commands into `output`. Returns the number of bytes
** written, or 0 when the output is too small. `count == 0` also returns 0. */
size_t ta_command_stream_compress(const ta_GpuCommand *commands,
  uint32_t count, void *output, size_t capacity);

/* Decompress into `commands`, which must hold `capacity` records. Returns 1
** on success and writes the decoded command count. Rejects truncated input,
** a decoded size which is not a multiple of 64 bytes, and output overflow. */
int ta_command_stream_decompress(const void *input, size_t input_size,
  ta_GpuCommand *commands, uint32_t capacity, uint32_t *count);

#endif
