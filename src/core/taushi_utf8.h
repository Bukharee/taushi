/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_UTF8_H
#define TAUSHI_UTF8_H

#include <stddef.h>
#include <stdint.h>

/*
** UTF-8 helpers.
**
** Offsets are byte offsets. Decoding is strict: overlong forms, surrogate
** code points and values above U+10FFFF are rejected.
**
** Grapheme iteration is a small extended-cluster approximation for editing:
** it keeps combining marks, variation selectors, ZWJ sequences, emoji
** modifiers and regional-indicator pairs together. Full UAX #29 tailoring is
** the text backend/editor's job, not a reason to treat bytes as characters.
*/

typedef struct {
  uint32_t codepoint;
  uint32_t size;            /* bytes consumed, 1..4 */
} ta_Utf8Codepoint;

/* Returns 1 on success, 0 on invalid input. */
int ta_utf8_decode(const char *text, size_t length, size_t offset,
  ta_Utf8Codepoint *output);

/* Returns 1 if the whole range is valid UTF-8. */
int ta_utf8_validate(const char *text, size_t length);

/*
** Next/previous code-point offset. Invalid bytes advance/retreat by one byte
** so callers always make progress.
*/
size_t ta_utf8_next(const char *text, size_t length, size_t offset);
size_t ta_utf8_prev(const char *text, size_t length, size_t offset);

/*
** Next/previous extended-grapheme offset. These functions never split a
** multi-byte code point or a supported cluster.
*/
size_t ta_utf8_next_grapheme(const char *text, size_t length, size_t offset);
size_t ta_utf8_prev_grapheme(const char *text, size_t length, size_t offset);

/* Counts decoded code points; invalid bytes count as one each. */
uint32_t ta_utf8_count(const char *text, size_t length);

int ta_utf8_is_whitespace(uint32_t codepoint);

/* Encodes one code point. Returns 0 for invalid values. */
uint32_t ta_utf8_encode(uint32_t codepoint, char output[4]);

#endif
