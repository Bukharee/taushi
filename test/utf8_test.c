/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <stdio.h>
#include <string.h>
#include "taushi_utf8.h"

static int test_checks;
static int test_failures;

static void check_at(int condition, const char *what, int line) {
  test_checks++;
  if (!condition) {
    test_failures++;
    fprintf(stderr, "FAIL line %d: %s\n", line, what);
  }
}

#define CHECK(expr) check_at((expr), #expr, __LINE__)
#define CHECK_NAMED(expr, name) check_at((expr), (name), __LINE__)

static void check_roundtrip_at(uint32_t codepoint, uint32_t expected_size,
  int line)
{
  char bytes[4] = { 0, 0, 0, 0 };
  ta_Utf8Codepoint decoded;
  uint32_t size = ta_utf8_encode(codepoint, bytes);
  char name[64];

  snprintf(name, sizeof(name), "roundtrip U+%04X", (unsigned) codepoint);
  check_at(size == expected_size, name, line);
  check_at(ta_utf8_decode(bytes, size, 0, &decoded) == 1, name, line);
  check_at(decoded.codepoint == codepoint, name, line);
  check_at(decoded.size == size, name, line);
  check_at(ta_utf8_validate(bytes, size) == 1, name, line);
  check_at(ta_utf8_count(bytes, size) == 1, name, line);
}

#define CHECK_ROUNDTRIP(cp, size) check_roundtrip_at((cp), (size), __LINE__)


static void test_roundtrips(void) {
  static const char ascii[] = "A";
  static const char e_acute[] = "\xC3\xA9";
  static const char euro[] = "\xE2\x82\xAC";
  static const char emoji[] = "\xF0\x9F\x98\x80";
  static const char mixed[] =
    "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80\xFF\x80";
  ta_Utf8Codepoint cp;

  CHECK_ROUNDTRIP(0x000000u, 1u);
  CHECK_ROUNDTRIP(0x000041u, 1u);
  CHECK_ROUNDTRIP(0x00007Fu, 1u);
  CHECK_ROUNDTRIP(0x000080u, 2u);
  CHECK_ROUNDTRIP(0x0000E9u, 2u);
  CHECK_ROUNDTRIP(0x0007FFu, 2u);
  CHECK_ROUNDTRIP(0x000800u, 3u);
  CHECK_ROUNDTRIP(0x0020ACu, 3u);
  CHECK_ROUNDTRIP(0x00D7FFu, 3u);
  CHECK_ROUNDTRIP(0x00E000u, 3u);
  CHECK_ROUNDTRIP(0x00FFFDu, 3u);
  CHECK_ROUNDTRIP(0x00FFFFu, 3u);
  CHECK_ROUNDTRIP(0x010000u, 4u);
  CHECK_ROUNDTRIP(0x01F600u, 4u);
  CHECK_ROUNDTRIP(0x10FFFFu, 4u);

  CHECK(ta_utf8_decode(ascii, sizeof(ascii) - 1u, 0, &cp) == 1);
  CHECK(cp.codepoint == 0x41u && cp.size == 1u);

  CHECK(ta_utf8_decode(e_acute, sizeof(e_acute) - 1u, 0, &cp) == 1);
  CHECK(cp.codepoint == 0xE9u && cp.size == 2u);

  CHECK(ta_utf8_decode(euro, sizeof(euro) - 1u, 0, &cp) == 1);
  CHECK(cp.codepoint == 0x20ACu && cp.size == 3u);

  CHECK(ta_utf8_decode(emoji, sizeof(emoji) - 1u, 0, &cp) == 1);
  CHECK(cp.codepoint == 0x1F600u && cp.size == 4u);

  CHECK(ta_utf8_validate(emoji, sizeof(emoji) - 1u) == 1);
  CHECK(ta_utf8_count(emoji, sizeof(emoji) - 1u) == 1u);

  /* Valid code points and invalid bytes both count once. */
  CHECK(ta_utf8_validate(mixed, sizeof(mixed) - 1u) == 0);
  CHECK(ta_utf8_count(mixed, sizeof(mixed) - 1u) == 6u);
}


typedef struct {
  const unsigned char *bytes;
  size_t length;
  const char *name;
} InvalidCase;

static const unsigned char invalid_overlong_2[] = { 0xC0, 0x80 };
static const unsigned char invalid_overlong_2b[] = { 0xC1, 0xBF };
static const unsigned char invalid_overlong_3[] = { 0xE0, 0x80, 0xAF };
static const unsigned char invalid_overlong_3b[] = { 0xE0, 0x9F, 0xBF };
static const unsigned char invalid_overlong_4[] = { 0xF0, 0x80, 0x80, 0x80 };
static const unsigned char invalid_overlong_4b[] = { 0xF0, 0x8F, 0xBF, 0xBF };
static const unsigned char invalid_surrogate_high[] = { 0xED, 0xA0, 0x80 };
static const unsigned char invalid_surrogate_low[] = { 0xED, 0xBF, 0xBF };
static const unsigned char invalid_too_large[] = { 0xF4, 0x90, 0x80, 0x80 };
static const unsigned char invalid_lead_f5[] = { 0xF5, 0x80, 0x80, 0x80 };
static const unsigned char invalid_lead_f8[] = { 0xF8, 0x80, 0x80, 0x80 };
static const unsigned char invalid_lead_fe[] = { 0xFE };
static const unsigned char invalid_lead_ff[] = { 0xFF };
static const unsigned char invalid_continuation[] = { 0x80 };
static const unsigned char invalid_continuation_bf[] = { 0xBF };
static const unsigned char invalid_bad_second_2[] = { 0xC2, 0x41 };
static const unsigned char invalid_bad_second_3[] = { 0xE2, 0x28, 0xA1 };
static const unsigned char invalid_bad_third_3[] = { 0xE2, 0x82, 0x41 };
static const unsigned char invalid_bad_second_4[] = { 0xF0, 0x28, 0x8C, 0xBC };
static const unsigned char invalid_bad_fourth_4[] = { 0xF0, 0x9F, 0x98, 0x41 };
static const unsigned char invalid_truncated_2[] = { 0xC2 };
static const unsigned char invalid_truncated_3[] = { 0xE2 };
static const unsigned char invalid_truncated_3b[] = { 0xE2, 0x82 };
static const unsigned char invalid_truncated_4[] = { 0xF0 };
static const unsigned char invalid_truncated_4b[] = { 0xF0, 0x9F };
static const unsigned char invalid_truncated_4c[] = { 0xF0, 0x9F, 0x98 };

static const InvalidCase invalid_cases[] = {
  { invalid_overlong_2, sizeof(invalid_overlong_2), "overlong 2-byte C0 80" },
  { invalid_overlong_2b, sizeof(invalid_overlong_2b), "overlong 2-byte C1 BF" },
  { invalid_overlong_3, sizeof(invalid_overlong_3), "overlong 3-byte" },
  { invalid_overlong_3b, sizeof(invalid_overlong_3b), "overlong 3-byte max" },
  { invalid_overlong_4, sizeof(invalid_overlong_4), "overlong 4-byte" },
  { invalid_overlong_4b, sizeof(invalid_overlong_4b), "overlong 4-byte max" },
  { invalid_surrogate_high, sizeof(invalid_surrogate_high), "high surrogate" },
  { invalid_surrogate_low, sizeof(invalid_surrogate_low), "low surrogate" },
  { invalid_too_large, sizeof(invalid_too_large), "above U+10FFFF" },
  { invalid_lead_f5, sizeof(invalid_lead_f5), "lead F5" },
  { invalid_lead_f8, sizeof(invalid_lead_f8), "lead F8" },
  { invalid_lead_fe, sizeof(invalid_lead_fe), "lead FE" },
  { invalid_lead_ff, sizeof(invalid_lead_ff), "lead FF" },
  { invalid_continuation, sizeof(invalid_continuation), "stray continuation" },
  { invalid_continuation_bf, sizeof(invalid_continuation_bf), "stray BF" },
  { invalid_bad_second_2, sizeof(invalid_bad_second_2), "bad second byte 2" },
  { invalid_bad_second_3, sizeof(invalid_bad_second_3), "bad second byte 3" },
  { invalid_bad_third_3, sizeof(invalid_bad_third_3), "bad third byte 3" },
  { invalid_bad_second_4, sizeof(invalid_bad_second_4), "bad second byte 4" },
  { invalid_bad_fourth_4, sizeof(invalid_bad_fourth_4), "bad fourth byte 4" },
  { invalid_truncated_2, sizeof(invalid_truncated_2), "truncated 2-byte" },
  { invalid_truncated_3, sizeof(invalid_truncated_3), "truncated 3-byte" },
  { invalid_truncated_3b, sizeof(invalid_truncated_3b), "truncated 3-byte b" },
  { invalid_truncated_4, sizeof(invalid_truncated_4), "truncated 4-byte" },
  { invalid_truncated_4b, sizeof(invalid_truncated_4b), "truncated 4-byte b" },
  { invalid_truncated_4c, sizeof(invalid_truncated_4c), "truncated 4-byte c" }
};


static void test_invalid_sequences(void) {
  char encoded[4];
  size_t i;
  ta_Utf8Codepoint cp;

  for (i = 0; i < sizeof(invalid_cases) / sizeof(invalid_cases[0]); i++) {
    const InvalidCase *test = &invalid_cases[i];
    const char *bytes = (const char *) test->bytes;
    CHECK_NAMED(ta_utf8_decode(bytes, test->length, 0, &cp) == 0,
      test->name);
    CHECK_NAMED(ta_utf8_validate(bytes, test->length) == 0, test->name);
    CHECK_NAMED(ta_utf8_count(bytes, test->length) ==
      (uint32_t) test->length, test->name);
  }

  CHECK(ta_utf8_encode(0xD800u, encoded) == 0u);
  CHECK(ta_utf8_encode(0xDBFFu, encoded) == 0u);
  CHECK(ta_utf8_encode(0xDC00u, encoded) == 0u);
  CHECK(ta_utf8_encode(0xDFFFu, encoded) == 0u);
  CHECK(ta_utf8_encode(0x110000u, encoded) == 0u);
  CHECK(ta_utf8_encode(0xFFFFFFFFu, encoded) == 0u);

  /* Valid values on each side of the rejected surrogate/range boundaries. */
  CHECK(ta_utf8_encode(0xD7FFu, encoded) == 3u);
  CHECK(ta_utf8_encode(0xE000u, encoded) == 3u);
  CHECK(ta_utf8_encode(0x10FFFFu, encoded) == 4u);

  CHECK(ta_utf8_decode(NULL, 1u, 0, &cp) == 0);
  CHECK(ta_utf8_decode("A", 1u, 0, NULL) == 0);
  CHECK(ta_utf8_validate(NULL, 1u) == 0);
  CHECK(ta_utf8_encode(0x41u, NULL) == 0u);
}


static void check_next_prev_consistency_at(const unsigned char *bytes,
  size_t length, int line)
{
  size_t offsets[64];
  size_t count = 0;
  size_t pos = 0;
  size_t i;
  const char *text = (const char *) bytes;

  offsets[count++] = 0;
  while (pos < length) {
    size_t next = ta_utf8_next(text, length, pos);
    check_at(next > pos, "next makes progress", line);
    check_at(next <= length, "next stays in range", line);
    if (next <= pos || next > length || count >= 64u) { break; }
    pos = next;
    offsets[count++] = pos;
  }
  check_at(pos == length, "next reaches end", line);

  for (i = count; i > 1u; i--) {
    size_t previous = ta_utf8_prev(text, length, offsets[i - 1u]);
    check_at(previous == offsets[i - 2u], "prev matches forward boundary",
      line);
  }
}

#define CHECK_NEXT_PREV(bytes) \
  check_next_prev_consistency_at((bytes), sizeof(bytes), __LINE__)


static void test_next_prev(void) {
  static const char valid[] = "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";
  static const unsigned char invalid_bytes[] = {
    0x41, 0xFF, 0x80, 0xC2, 0x20
  };
  static const unsigned char overlong_bytes[] = { 0xC0, 0x80 };
  static const unsigned char stray_continuation[] = { 0xC3, 0xA9, 0x80 };
  static const unsigned char truncated_bytes[] = { 0xE2, 0x82 };
  static const unsigned char four_byte_tail[] = { 'Z', 0xF0, 0x9F, 0x98, 0x80 };
  ta_Utf8Codepoint cp;

  CHECK(ta_utf8_next(valid, sizeof(valid) - 1u, 0) == 1u);
  CHECK(ta_utf8_next(valid, sizeof(valid) - 1u, 1) == 3u);
  CHECK(ta_utf8_next(valid, sizeof(valid) - 1u, 3) == 6u);
  CHECK(ta_utf8_next(valid, sizeof(valid) - 1u, 6) == 10u);
  CHECK(ta_utf8_next(valid, sizeof(valid) - 1u, 10) == 10u);
  CHECK(ta_utf8_next(valid, sizeof(valid) - 1u, 99) == 10u);
  CHECK(ta_utf8_prev(valid, sizeof(valid) - 1u, 10) == 6u);
  CHECK(ta_utf8_prev(valid, sizeof(valid) - 1u, 6) == 3u);
  CHECK(ta_utf8_prev(valid, sizeof(valid) - 1u, 3) == 1u);
  CHECK(ta_utf8_prev(valid, sizeof(valid) - 1u, 1) == 0u);
  CHECK(ta_utf8_prev(valid, sizeof(valid) - 1u, 0) == 0u);
  CHECK(ta_utf8_prev(valid, sizeof(valid) - 1u, 99) == 6u);

  CHECK_NEXT_PREV(invalid_bytes);
  CHECK_NEXT_PREV(overlong_bytes);
  CHECK_NEXT_PREV(stray_continuation);
  CHECK_NEXT_PREV(truncated_bytes);
  CHECK_NEXT_PREV(four_byte_tail);

  /* Mid-code-point offsets must still make progress and not split a unit. */
  CHECK(ta_utf8_next("\xC3\xA9", 2u, 1u) == 2u);
  CHECK(ta_utf8_next(valid, sizeof(valid) - 1u, 2u) == 3u);
  CHECK(ta_utf8_next(valid, sizeof(valid) - 1u, 4u) == 6u);
  CHECK(ta_utf8_next(valid, sizeof(valid) - 1u, 8u) == 10u);
  CHECK(ta_utf8_next("\xC0\x80", 2u, 1u) == 2u);
  CHECK(ta_utf8_prev("\xC3\xA9", 2u, 1u) == 0u);
  CHECK(ta_utf8_prev("\xC3\xA9", 2u, 2u) == 0u);
  CHECK(ta_utf8_prev("\xC0\x80", 2u, 2u) == 1u);
  CHECK(ta_utf8_prev("\xC3\xA9\x80", 3u, 3u) == 2u);

  CHECK(ta_utf8_next_grapheme(valid, sizeof(valid) - 1u, 2u) == 3u);
  CHECK(ta_utf8_next_grapheme(valid, sizeof(valid) - 1u, 4u) == 6u);
  CHECK(ta_utf8_next_grapheme(valid, sizeof(valid) - 1u, 8u) == 10u);

  /* A four-byte code point split by an exact short range is invalid. */
  CHECK(ta_utf8_decode((const char *) four_byte_tail + 1, 3u, 0, &cp) == 0);
  CHECK(ta_utf8_decode((const char *) four_byte_tail + 1, 4u, 0, &cp) == 1);
  CHECK(cp.codepoint == 0x1F600u && cp.size == 4u);
}


static void test_whitespace(void) {
  static const uint32_t whitespace[] = {
    0x0009u, 0x000Au, 0x000Bu, 0x000Cu, 0x000Du,
    0x0020u, 0x0085u, 0x00A0u, 0x1680u,
    0x2000u, 0x2001u, 0x2002u, 0x2003u, 0x2004u, 0x2005u,
    0x2006u, 0x2007u, 0x2008u, 0x2009u, 0x200Au,
    0x2028u, 0x2029u, 0x202Fu, 0x205Fu, 0x3000u
  };
  static const uint32_t not_whitespace[] = {
    0x0000u, 0x0001u, 0x001Fu, 0x0041u, 0x007Fu, 0x0084u,
    0x00ADu, 0x180Eu, 0x200Bu, 0x200Cu, 0x200Du, 0x2060u,
    0x3001u, 0xD800u, 0xFEFFu, 0x10FFFFu
  };
  size_t i;

  for (i = 0; i < sizeof(whitespace) / sizeof(whitespace[0]); i++) {
    CHECK_NAMED(ta_utf8_is_whitespace(whitespace[i]) == 1,
      "Unicode White_Space set");
  }
  for (i = 0; i < sizeof(not_whitespace) / sizeof(not_whitespace[0]); i++) {
    CHECK_NAMED(ta_utf8_is_whitespace(not_whitespace[i]) == 0,
      "non-whitespace code points");
  }
}


static size_t append_codepoint(char *buffer, size_t capacity, size_t offset,
  uint32_t codepoint)
{
  char encoded[4];
  uint32_t size = ta_utf8_encode(codepoint, encoded);
  if (size == 0u || offset > capacity || (size_t) size > capacity - offset) {
    return offset;
  }
  memcpy(buffer + offset, encoded, size);
  return offset + (size_t) size;
}


static void check_single_cluster_at(const char *text, size_t length,
  const char *name, int line)
{
  check_at(ta_utf8_next_grapheme(text, length, 0) == length, name, line);
  check_at(ta_utf8_prev_grapheme(text, length, length) == 0, name, line);
}


static void test_graphemes(void) {
  static const char e_acute[] = "\xC3\xA9";
  static const char e_acute_mark[] = "\x65\xCC\x81";
  static const char e_two_marks[] = "\x65\xCC\x81\xCC\xA3";
  static const char heart_vs16[] = "\xE2\x9D\xA4\xEF\xB8\x8F";
  static const char family[] =
    "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9"
    "\xE2\x80\x8D\xF0\x9F\x91\xA7";
  static const char heart_vs16_zwj_fire[] =
    "\xE2\x9D\xA4\xEF\xB8\x8F\xE2\x80\x8D\xF0\x9F\x94\xA5";
  static const char thumbs_up_medium[] =
    "\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD";
  static const char flag_us[] = "\xF0\x9F\x87\xBA\xF0\x9F\x87\xB8";
  static const char flag_us_gb[] =
    "\xF0\x9F\x87\xBA\xF0\x9F\x87\xB8"
    "\xF0\x9F\x87\xAC\xF0\x9F\x87\xA7";
  static const char three_indicators[] =
    "\xF0\x9F\x87\xBA\xF0\x9F\x87\xB8\xF0\x9F\x87\xA8";
  static const char ascii_zwj[] = "\x61\xE2\x80\x8D\x62";
  static const uint32_t marks[] = {
    0x0300u, 0x036Fu, 0x1AB0u, 0x1AFFu, 0x1DC0u,
    0x1DFFu, 0x20D0u, 0x20FFu, 0xFE20u, 0xFE2Fu
  };
  static const uint32_t selectors[] = {
    0xFE00u, 0xFE0Fu, 0xE0100u, 0xE01EFu
  };
  static const uint32_t modifiers[] = { 0x1F3FBu, 0x1F3FFu };
  char built[16];
  size_t length;
  size_t i;

  check_single_cluster_at(e_acute, sizeof(e_acute) - 1u,
    "precomposed e-acute", __LINE__);
  check_single_cluster_at(e_acute_mark, sizeof(e_acute_mark) - 1u,
    "e + combining acute", __LINE__);
  check_single_cluster_at(e_two_marks, sizeof(e_two_marks) - 1u,
    "e + two combining marks", __LINE__);
  check_single_cluster_at(heart_vs16, sizeof(heart_vs16) - 1u,
    "heart + VS16", __LINE__);
  check_single_cluster_at(family, sizeof(family) - 1u,
    "ZWJ family emoji", __LINE__);
  check_single_cluster_at(heart_vs16_zwj_fire,
    sizeof(heart_vs16_zwj_fire) - 1u, "VS16 ZWJ emoji", __LINE__);
  check_single_cluster_at(thumbs_up_medium, sizeof(thumbs_up_medium) - 1u,
    "skin tone modifier", __LINE__);
  check_single_cluster_at(flag_us, sizeof(flag_us) - 1u,
    "regional indicator pair", __LINE__);
  check_single_cluster_at(ascii_zwj, sizeof(ascii_zwj) - 1u,
    "ASCII ZWJ sequence", __LINE__);

  CHECK(ta_utf8_next_grapheme(flag_us_gb, sizeof(flag_us_gb) - 1u, 0) == 8u);
  CHECK(ta_utf8_next_grapheme(flag_us_gb, sizeof(flag_us_gb) - 1u, 8) == 16u);
  CHECK(ta_utf8_next_grapheme(flag_us_gb, sizeof(flag_us_gb) - 1u, 16) == 16u);
  CHECK(ta_utf8_prev_grapheme(flag_us_gb, sizeof(flag_us_gb) - 1u, 16) == 8u);
  CHECK(ta_utf8_prev_grapheme(flag_us_gb, sizeof(flag_us_gb) - 1u, 8) == 0u);

  /* A third unpaired regional indicator is its own cluster. */
  CHECK(ta_utf8_next_grapheme(three_indicators,
    sizeof(three_indicators) - 1u, 0) == 8u);
  CHECK(ta_utf8_next_grapheme(three_indicators,
    sizeof(three_indicators) - 1u, 8) == 12u);
  CHECK(ta_utf8_prev_grapheme(three_indicators,
    sizeof(three_indicators) - 1u, 12) == 8u);
  CHECK(ta_utf8_prev_grapheme(three_indicators,
    sizeof(three_indicators) - 1u, 8) == 0u);

  /* Offsets inside a code point return the end of its whole cluster. */
  CHECK(ta_utf8_next_grapheme(family, sizeof(family) - 1u, 9u) ==
    sizeof(family) - 1u);
  CHECK(ta_utf8_next_grapheme(flag_us, sizeof(flag_us) - 1u, 5u) ==
    sizeof(flag_us) - 1u);
  CHECK(ta_utf8_next_grapheme(e_acute_mark, sizeof(e_acute_mark) - 1u, 2u) ==
    sizeof(e_acute_mark) - 1u);

  for (i = 0; i < sizeof(marks) / sizeof(marks[0]); i++) {
    built[0] = 'e';
    length = 1u;
    length = append_codepoint(built, sizeof(built), length, marks[i]);
    check_single_cluster_at(built, length, "combining range boundary",
      __LINE__);
  }

  for (i = 0; i < sizeof(selectors) / sizeof(selectors[0]); i++) {
    built[0] = 'A';
    length = 1u;
    length = append_codepoint(built, sizeof(built), length, selectors[i]);
    check_single_cluster_at(built, length, "variation selector boundary",
      __LINE__);
  }

  for (i = 0; i < sizeof(modifiers) / sizeof(modifiers[0]); i++) {
    length = 0u;
    length = append_codepoint(built, sizeof(built), length, 0x1F44Du);
    length = append_codepoint(built, sizeof(built), length, modifiers[i]);
    check_single_cluster_at(built, length, "emoji modifier boundary",
      __LINE__);
  }
}


static int inside_valid_codepoint(const char *text, size_t length,
  size_t index)
{
  unsigned char byte;
  size_t floor;
  size_t probe;

  if (index >= length) { return 0; }
  byte = (unsigned char) text[index];
  if ((byte & 0xC0u) != 0x80u) { return 0; }

  floor = index > 3u ? index - 3u : 0u;
  probe = index;
  while (probe > floor) {
    ta_Utf8Codepoint cp;
    probe--;
    if (((unsigned char) text[probe] & 0xC0u) == 0x80u) { continue; }
    if (ta_utf8_decode(text, length, probe, &cp) &&
        cp.size > index - probe) {
      return 1;
    }
    break;
  }
  return 0;
}


static size_t collect_grapheme_boundaries(const char *text, size_t length,
  size_t *bounds, size_t capacity)
{
  size_t count = 0;
  size_t pos = 0;

  if (capacity == 0u) { return 0; }
  bounds[count++] = 0;
  while (pos < length) {
    size_t next = ta_utf8_next_grapheme(text, length, pos);
    if (next <= pos || next > length || count >= capacity) { break; }
    pos = next;
    bounds[count++] = pos;
  }
  return count;
}


static void check_grapheme_consistency_at(const char *text, size_t length,
  int line)
{
  size_t bounds[256];
  size_t count;
  size_t i;

  count = collect_grapheme_boundaries(text, length, bounds,
    sizeof(bounds) / sizeof(bounds[0]));
  check_at(count > 0u && bounds[count - 1u] == length,
    "forward grapheme scan reaches end", line);

  for (i = 1; i < count; i++) {
    check_at(ta_utf8_prev_grapheme(text, length, bounds[i]) ==
      bounds[i - 1u], "backward boundary matches forward", line);
    check_at(ta_utf8_next_grapheme(text, length, bounds[i - 1u]) ==
      bounds[i], "next boundary matches forward", line);
  }
  check_at(ta_utf8_prev_grapheme(text, length, 0) == 0u,
    "previous of zero is zero", line);

  /*
  ** For every byte offset, prev must land on a cluster start and the forward
  ** cluster from that start must cover the offset. This catches a backward
  ** scan that splits a cluster even when boundaries themselves look right.
  */
  for (i = 1; i <= length; i++) {
    size_t previous = ta_utf8_prev_grapheme(text, length, i);
    size_t next;
    size_t j;
    int is_boundary = 0;
    check_at(previous < i, "previous grapheme makes progress", line);
    for (j = 0; j < count; j++) {
      if (bounds[j] == previous) { is_boundary = 1; break; }
    }
    check_at(is_boundary, "previous grapheme is a cluster start", line);
    next = ta_utf8_next_grapheme(text, length, previous);
    check_at(next >= i, "backward cluster covers offset", line);
  }

  /*
  ** Forward iteration from any byte offset must not split a multi-byte code
  ** point. Starting inside a code point returns the end of its cluster.
  */
  for (i = 0; i < length; i++) {
    size_t next = ta_utf8_next_grapheme(text, length, i);
    check_at(next > i, "next grapheme makes progress", line);
    check_at(next <= length, "next grapheme stays in range", line);
    check_at(!inside_valid_codepoint(text, length, next),
      "next grapheme does not split a code point", line);
    if (inside_valid_codepoint(text, length, i)) {
      size_t j;
      int is_boundary = 0;
      for (j = 0; j < count; j++) {
        if (bounds[j] == next) { is_boundary = 1; break; }
      }
      check_at(is_boundary, "mid-code-point next reaches a cluster end", line);
    }
  }
}

#define CHECK_GRAPHEME_CONSISTENCY(text, length) \
  check_grapheme_consistency_at((text), (length), __LINE__)


static void test_mixed_graphemes(void) {
  static const char mixed[] =
    "Hi "
    "\xC3\xA9"
    " e\xCC\x81"
    " \xE2\x9D\xA4\xEF\xB8\x8F"
    " \xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9"
    "\xE2\x80\x8D\xF0\x9F\x91\xA7"
    " \xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD"
    " \xF0\x9F\x87\xBA\xF0\x9F\x87\xB8\xF0\x9F\x87\xAC\xF0\x9F\x87\xA7"
    " A\xF3\xA0\x84\x80!";
  static const unsigned char invalid_mix[] = {
    'a', 0x80, 0xFF, 0xE2, 0x82, 'b', 0xF0, 0x9F, 0x98, 0x80,
    0xCC, 0x81, 0xC3, 0xA9, 0xE2, 0x80, 0x8D, 0x20
  };
  size_t bounds[256];
  size_t count;
  size_t i;

  CHECK_GRAPHEME_CONSISTENCY(mixed, sizeof(mixed) - 1u);
  CHECK_GRAPHEME_CONSISTENCY((const char *) invalid_mix,
    sizeof(invalid_mix));

  count = collect_grapheme_boundaries(mixed, sizeof(mixed) - 1u, bounds,
    sizeof(bounds) / sizeof(bounds[0]));
  CHECK(count > 1u);
  for (i = 0; i + 1u < count; i++) {
    ta_Utf8Codepoint cp;
    CHECK(ta_utf8_decode(mixed, sizeof(mixed) - 1u, bounds[i], &cp) == 1);
  }
}


static uint32_t fuzz_state = 0x12345678u;

static uint32_t fuzz_next(void) {
  fuzz_state = fuzz_state * 1664525u + 1013904223u;
  return fuzz_state;
}


static void test_fuzz_consistency(void) {
  static const uint32_t pool[] = {
    0x0009u, 0x0041u, 0x0061u, 0x00E9u, 0x0301u, 0x036Fu,
    0x1AB0u, 0x1AFFu, 0x1DC0u, 0x20D0u, 0xFE20u, 0xFE0Fu,
    0xE0100u, 0x200Du, 0x1F468u, 0x1F469u, 0x1F3FBu, 0x1F3FFu,
    0x1F1E6u, 0x1F1FFu, 0x1F600u, 0x2764u, 0x1F525u, 0x20ACu
  };
  unsigned char raw[40];
  char text[96];
  size_t iteration;

  for (iteration = 0; iteration < 400u; iteration++) {
    size_t length = 1u + (size_t) (fuzz_next() % 32u);
    size_t i;
    for (i = 0; i < length; i++) {
      raw[i] = (unsigned char) (fuzz_next() & 0xFFu);
    }
    check_grapheme_consistency_at((const char *) raw, length, __LINE__);
  }

  for (iteration = 0; iteration < 400u; iteration++) {
    size_t codepoints = 1u + (size_t) (fuzz_next() % 16u);
    size_t length = 0u;
    size_t i;
    for (i = 0; i < codepoints; i++) {
      uint32_t value = fuzz_next();
      if ((value & 7u) == 0u) {
        unsigned char byte = (unsigned char) (value >> 8);
        if (length < sizeof(text)) { text[length++] = (char) byte; }
      } else {
        uint32_t codepoint = pool[value % (uint32_t)
          (sizeof(pool) / sizeof(pool[0]))];
        length = append_codepoint(text, sizeof(text), length, codepoint);
      }
    }
    check_grapheme_consistency_at(text, length, __LINE__);
  }
}


static void test_empty_and_exact_ranges(void) {
  static const char with_prefix[] = { 'X', (char) 0xC3, (char) 0xA9, 'Y' };
  static const char with_four[] = { 'Z', (char) 0xF0, (char) 0x9F,
    (char) 0x98, (char) 0x80 };
  ta_Utf8Codepoint cp;

  CHECK(ta_utf8_validate(NULL, 0) == 1);
  CHECK(ta_utf8_validate("", 0) == 1);
  CHECK(ta_utf8_decode(NULL, 0, 0, &cp) == 0);
  CHECK(ta_utf8_decode("", 0, 0, &cp) == 0);
  CHECK(ta_utf8_count(NULL, 0) == 0u);
  CHECK(ta_utf8_count("", 0) == 0u);
  CHECK(ta_utf8_next(NULL, 0, 0) == 0u);
  CHECK(ta_utf8_next("", 0, 0) == 0u);
  CHECK(ta_utf8_prev(NULL, 0, 0) == 0u);
  CHECK(ta_utf8_prev("", 0, 0) == 0u);
  CHECK(ta_utf8_next_grapheme(NULL, 0, 0) == 0u);
  CHECK(ta_utf8_next_grapheme("", 0, 0) == 0u);
  CHECK(ta_utf8_prev_grapheme(NULL, 0, 0) == 0u);
  CHECK(ta_utf8_prev_grapheme("", 0, 0) == 0u);

  /* Only the two bytes of the range belong to it; X and Y are excluded. */
  CHECK(ta_utf8_validate(with_prefix + 1, 2u) == 1);
  CHECK(ta_utf8_count(with_prefix + 1, 2u) == 1u);
  CHECK(ta_utf8_decode(with_prefix + 1, 2u, 0, &cp) == 1);
  CHECK(cp.codepoint == 0xE9u && cp.size == 2u);
  CHECK(ta_utf8_next(with_prefix + 1, 2u, 0) == 2u);
  CHECK(ta_utf8_prev(with_prefix + 1, 2u, 2u) == 0u);
  CHECK(ta_utf8_validate(with_prefix + 1, 1u) == 0);
  CHECK(ta_utf8_decode(with_prefix + 1, 1u, 0, &cp) == 0);

  /* The exact four-byte suffix decodes; three bytes do not. */
  CHECK(ta_utf8_decode(with_four + 1, 4u, 0, &cp) == 1);
  CHECK(cp.codepoint == 0x1F600u && cp.size == 4u);
  CHECK(ta_utf8_decode(with_four + 1, 3u, 0, &cp) == 0);
  CHECK(ta_utf8_validate(with_four + 1, 4u) == 1);
  CHECK(ta_utf8_next(with_four + 1, 4u, 0) == 4u);
  CHECK(ta_utf8_prev(with_four + 1, 4u, 4u) == 0u);
  CHECK(ta_utf8_next_grapheme(with_four + 1, 4u, 0) == 4u);
  CHECK(ta_utf8_prev_grapheme(with_four + 1, 4u, 4u) == 0u);
}


int main(void) {
  test_roundtrips();
  test_invalid_sequences();
  test_next_prev();
  test_whitespace();
  test_graphemes();
  test_mixed_graphemes();
  test_fuzz_consistency();
  test_empty_and_exact_ranges();

  if (test_failures != 0) {
    fprintf(stderr, "%d of %d checks failed\n", test_failures, test_checks);
    return 1;
  }
  printf("utf8_test: %d checks passed\n", test_checks);
  return 0;
}
