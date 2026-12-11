/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "taushi_utf8.h"

#define TA_UTF8_REPLACEMENT 0xFFFDu
#define TA_UTF8_ZWJ         0x200Du

static int ta__utf8_is_continuation(unsigned char byte) {
  return (byte & 0xC0u) == 0x80u;
}


/*
** Start of the code point (or invalid byte) that contains `offset`.
** Continuation bytes are only grouped when a valid sequence covers them.
*/
static size_t ta__utf8_unit_start(const char *text, size_t length,
  size_t offset)
{
  unsigned char lead_byte;
  size_t lowest_offset;
  size_t probe_offset;

  if (!text || offset >= length) { return offset; }
  lead_byte = (unsigned char) text[offset];
  if (!ta__utf8_is_continuation(lead_byte)) { return offset; }

  lowest_offset = offset > 3u ? offset - 3u : 0u;
  probe_offset = offset;
  while (probe_offset > lowest_offset) {
    ta_Utf8Codepoint decoded;
    probe_offset--;
    if (ta__utf8_is_continuation((unsigned char) text[probe_offset])) {
      continue;
    }
    if (ta_utf8_decode(text, length, probe_offset, &decoded) &&
        decoded.size > offset - probe_offset) {
      return probe_offset;
    }
    break;
  }
  return offset;
}


int ta_utf8_decode(const char *text, size_t length, size_t offset,
  ta_Utf8Codepoint *output)
{
  const unsigned char *bytes;
  unsigned char lead_byte;
  uint32_t codepoint;

  if (output) {
    output->codepoint = TA_UTF8_REPLACEMENT;
    output->size = 0;
  }
  if (!text || !output || offset >= length) { return 0; }

  bytes = (const unsigned char *) text;
  lead_byte = bytes[offset];

  if (lead_byte < 0x80u) {
    output->codepoint = lead_byte;
    output->size = 1;
    return 1;
  }

  if (lead_byte >= 0xC2u && lead_byte <= 0xDFu) {
    if (length - offset < 2u ||
        !ta__utf8_is_continuation(bytes[offset + 1u])) {
      output->size = 1;
      return 0;
    }
    codepoint = ((uint32_t) (lead_byte & 0x1Fu) << 6) |
      (uint32_t) (bytes[offset + 1u] & 0x3Fu);
    output->codepoint = codepoint;
    output->size = 2;
    return 1;
  }

  if (lead_byte >= 0xE0u && lead_byte <= 0xEFu) {
    unsigned char second;
    unsigned char third;
    if (length - offset < 3u) {
      output->size = 1;
      return 0;
    }
    second = bytes[offset + 1u];
    third = bytes[offset + 2u];
    if (!ta__utf8_is_continuation(second) ||
        !ta__utf8_is_continuation(third)) {
      output->size = 1;
      return 0;
    }
    /* Reject overlong forms and UTF-16 surrogate code points. */
    if (lead_byte == 0xE0u && second < 0xA0u) {
      output->size = 1;
      return 0;
    }
    if (lead_byte == 0xEDu && second > 0x9Fu) {
      output->size = 1;
      return 0;
    }
    codepoint = ((uint32_t) (lead_byte & 0x0Fu) << 12) |
      ((uint32_t) (second & 0x3Fu) << 6) |
      (uint32_t) (third & 0x3Fu);
    output->codepoint = codepoint;
    output->size = 3;
    return 1;
  }

  if (lead_byte >= 0xF0u && lead_byte <= 0xF4u) {
    unsigned char second;
    unsigned char third;
    unsigned char fourth;
    if (length - offset < 4u) {
      output->size = 1;
      return 0;
    }
    second = bytes[offset + 1u];
    third = bytes[offset + 2u];
    fourth = bytes[offset + 3u];
    if (!ta__utf8_is_continuation(second) ||
        !ta__utf8_is_continuation(third) ||
        !ta__utf8_is_continuation(fourth)) {
      output->size = 1;
      return 0;
    }
    /* Reject overlong forms and code points above U+10FFFF. */
    if (lead_byte == 0xF0u && second < 0x90u) {
      output->size = 1;
      return 0;
    }
    if (lead_byte == 0xF4u && second > 0x8Fu) {
      output->size = 1;
      return 0;
    }
    codepoint = ((uint32_t) (lead_byte & 0x07u) << 18) |
      ((uint32_t) (second & 0x3Fu) << 12) |
      ((uint32_t) (third & 0x3Fu) << 6) |
      (uint32_t) (fourth & 0x3Fu);
    output->codepoint = codepoint;
    output->size = 4;
    return 1;
  }

  /* 0x80..0xC1, 0xF5..0xFF: continuation byte or invalid lead. */
  output->size = 1;
  return 0;
}


int ta_utf8_validate(const char *text, size_t length) {
  size_t offset = 0;
  ta_Utf8Codepoint decoded;

  if (length == 0u) { return 1; }
  if (!text) { return 0; }
  while (offset < length) {
    if (!ta_utf8_decode(text, length, offset, &decoded)) { return 0; }
    offset += decoded.size;
  }
  return 1;
}


size_t ta_utf8_next(const char *text, size_t length, size_t offset) {
  ta_Utf8Codepoint decoded;
  size_t unit_start;

  if (!text || offset >= length) { return length; }
  if (ta_utf8_decode(text, length, offset, &decoded)) {
    return offset + decoded.size;
  }

  /* An offset inside a valid multi-byte code point skips the whole unit. */
  unit_start = ta__utf8_unit_start(text, length, offset);
  if (unit_start < offset &&
      ta_utf8_decode(text, length, unit_start, &decoded) &&
      decoded.size > offset - unit_start) {
    return unit_start + decoded.size;
  }
  return offset + 1u;
}


size_t ta_utf8_prev(const char *text, size_t length, size_t offset) {
  if (!text || length == 0u || offset == 0u) { return 0; }
  if (offset > length) { offset = length; }
  return ta__utf8_unit_start(text, length, offset - 1u);
}


static int ta__utf8_is_regional_indicator(uint32_t codepoint) {
  return codepoint >= 0x1F1E6u && codepoint <= 0x1F1FFu;
}


static int ta__utf8_is_extender(uint32_t codepoint) {
  if (codepoint >= 0x0300u && codepoint <= 0x036Fu) { return 1; }
  if (codepoint >= 0x1AB0u && codepoint <= 0x1AFFu) { return 1; }
  if (codepoint >= 0x1DC0u && codepoint <= 0x1DFFu) { return 1; }
  if (codepoint >= 0x20D0u && codepoint <= 0x20FFu) { return 1; }
  if (codepoint >= 0xFE20u && codepoint <= 0xFE2Fu) { return 1; }
  if (codepoint >= 0xFE00u && codepoint <= 0xFE0Fu) { return 1; }
  if (codepoint >= 0xE0100u && codepoint <= 0xE01EFu) { return 1; }
  if (codepoint >= 0x1F3FBu && codepoint <= 0x1F3FFu) { return 1; }
  return 0;
}


static size_t ta__utf8_consume_extenders(const char *text, size_t length,
  size_t position)
{
  ta_Utf8Codepoint decoded;
  while (position < length &&
         ta_utf8_decode(text, length, position, &decoded) &&
         ta__utf8_is_extender(decoded.codepoint)) {
    position += decoded.size;
  }
  return position;
}


static size_t ta__utf8_consume_regional_pair(const char *text,
  size_t length, size_t position)
{
  ta_Utf8Codepoint decoded;
  if (position < length &&
      ta_utf8_decode(text, length, position, &decoded) &&
      ta__utf8_is_regional_indicator(decoded.codepoint)) {
    return position + decoded.size;
  }
  return position;
}


size_t ta_utf8_next_grapheme(const char *text, size_t length, size_t offset) {
  ta_Utf8Codepoint decoded;
  size_t position = offset;

  if (!text || offset >= length) { return length; }
  if (!ta_utf8_decode(text, length, position, &decoded)) {
    size_t unit_start = ta__utf8_unit_start(text, length, position);
    if (unit_start < position &&
        ta_utf8_decode(text, length, unit_start, &decoded) &&
        decoded.size > position - unit_start) {
      size_t cluster_start = ta_utf8_prev_grapheme(text, length, position);
      if (cluster_start < position) {
        return ta_utf8_next_grapheme(text, length, cluster_start);
      }
    }
    return position + 1u;
  }

  position += decoded.size;
  if (ta__utf8_is_regional_indicator(decoded.codepoint)) {
    position = ta__utf8_consume_regional_pair(text, length, position);
  }
  position = ta__utf8_consume_extenders(text, length, position);

  while (position < length) {
    if (!ta_utf8_decode(text, length, position, &decoded) ||
        decoded.codepoint != TA_UTF8_ZWJ) {
      break;
    }
    position += decoded.size;
    if (position >= length) { break; }

    if (!ta_utf8_decode(text, length, position, &decoded)) {
      position += 1u;
      break;
    }
    position += decoded.size;
    if (ta__utf8_is_regional_indicator(decoded.codepoint)) {
      position = ta__utf8_consume_regional_pair(text, length, position);
    }
    position = ta__utf8_consume_extenders(text, length, position);
  }
  return position;
}


/*
** A ZWJ is a connector when a preceding element exists and this is the first,
** third, fifth... ZWJ of a consecutive run. Without a preceding element the
** first ZWJ starts the cluster and the second, fourth... one is the connector.
*/
static int ta__utf8_zwj_is_connector(const char *text, size_t length,
  size_t zwj_offset)
{
  ta_Utf8Codepoint decoded;
  size_t run_start = zwj_offset;
  uint32_t zwj_count = 0;
  int has_previous = 0;

  while (run_start > 0u) {
    size_t probe_offset = ta__utf8_unit_start(text, length, run_start - 1u);
    if (!ta_utf8_decode(text, length, probe_offset, &decoded) ||
        decoded.codepoint != TA_UTF8_ZWJ) {
      break;
    }
    zwj_count++;
    run_start = probe_offset;
  }

  if (run_start > 0u) {
    size_t probe_offset = ta__utf8_unit_start(text, length, run_start - 1u);
    if (ta_utf8_decode(text, length, probe_offset, &decoded) &&
        decoded.codepoint != TA_UTF8_ZWJ) {
      has_previous = 1;
    }
  }

  if (has_previous) { return (zwj_count & 1u) == 0u; }
  return (zwj_count & 1u) != 0u;
}


size_t ta_utf8_prev_grapheme(const char *text, size_t length, size_t offset) {
  ta_Utf8Codepoint decoded;

  if (!text || length == 0u || offset == 0u) { return 0; }
  if (offset > length) { offset = length; }
  if (offset == 0u) { return 0; }

  for (;;) {
    size_t unit_start;
    if (offset == 0u) { return 0; }

    unit_start = ta__utf8_unit_start(text, length, offset - 1u);

    if (!ta_utf8_decode(text, length, unit_start, &decoded)) {
      /* An invalid byte is its own cluster unless a connector ZWJ owns it. */
      if (unit_start > 0u) {
        size_t zwj_offset = ta__utf8_unit_start(text, length, unit_start - 1u);
        ta_Utf8Codepoint zwj_code_point;
        if (ta_utf8_decode(text, length, zwj_offset, &zwj_code_point) &&
            zwj_code_point.codepoint == TA_UTF8_ZWJ &&
            ta__utf8_zwj_is_connector(text, length, zwj_offset)) {
          offset = zwj_offset;
          continue;
        }
      }
      return unit_start;
    }

    if (ta__utf8_is_extender(decoded.codepoint)) {
      size_t run_start = unit_start;
      while (run_start > 0u) {
        size_t probe_offset =
          ta__utf8_unit_start(text, length, run_start - 1u);
        ta_Utf8Codepoint previous;
        if (!ta_utf8_decode(text, length, probe_offset, &previous) ||
            !ta__utf8_is_extender(previous.codepoint)) {
          break;
        }
        run_start = probe_offset;
      }
      if (run_start == 0u) { return 0; }
      {
        size_t previous_start =
          ta__utf8_unit_start(text, length, run_start - 1u);
        ta_Utf8Codepoint previous;
        if (!ta_utf8_decode(text, length, previous_start, &previous)) {
          return run_start;
        }
        if (previous.codepoint == TA_UTF8_ZWJ) {
          if (ta__utf8_zwj_is_connector(text, length, previous_start)) {
            offset = previous_start;
            continue;
          }
          return run_start;
        }
        /* The extenders belong to the element ending at `run_start`. */
        offset = previous_start + previous.size;
        continue;
      }
    }

    if (decoded.codepoint == TA_UTF8_ZWJ) {
      size_t run_start = unit_start;
      while (run_start > 0u) {
        size_t probe_offset =
          ta__utf8_unit_start(text, length, run_start - 1u);
        ta_Utf8Codepoint previous;
        if (!ta_utf8_decode(text, length, probe_offset, &previous) ||
            previous.codepoint != TA_UTF8_ZWJ) {
          break;
        }
        run_start = probe_offset;
      }
      if (run_start == 0u) { return 0; }
      {
        size_t previous_start =
          ta__utf8_unit_start(text, length, run_start - 1u);
        ta_Utf8Codepoint previous;
        if (ta_utf8_decode(text, length, previous_start, &previous)) {
          offset = run_start;
          continue;
        }
        return run_start;
      }
    }

    {
      size_t cluster_start = unit_start;
      if (ta__utf8_is_regional_indicator(decoded.codepoint)) {
        size_t run_start = unit_start;
        uint32_t regional_count = 0;
        for (;;) {
          size_t probe_offset;
          ta_Utf8Codepoint previous;
          if (run_start == 0u) { break; }
          probe_offset = ta__utf8_unit_start(text, length, run_start - 1u);
          if (!ta_utf8_decode(text, length, probe_offset, &previous) ||
              !ta__utf8_is_regional_indicator(previous.codepoint)) {
            break;
          }
          regional_count++;
          run_start = probe_offset;
        }
        if ((regional_count & 1u) != 0u) {
          cluster_start =
            ta__utf8_unit_start(text, length, unit_start - 1u);
        }
      }

      if (cluster_start > 0u) {
        size_t zwj_offset =
          ta__utf8_unit_start(text, length, cluster_start - 1u);
        ta_Utf8Codepoint zwj_code_point;
        if (ta_utf8_decode(text, length, zwj_offset, &zwj_code_point) &&
            zwj_code_point.codepoint == TA_UTF8_ZWJ &&
            ta__utf8_zwj_is_connector(text, length, zwj_offset)) {
          offset = zwj_offset;
          continue;
        }
      }
      return cluster_start;
    }
  }
}


uint32_t ta_utf8_count(const char *text, size_t length) {
  size_t offset = 0;
  uint32_t count = 0;
  ta_Utf8Codepoint decoded;

  if (!text) { return 0; }
  while (offset < length) {
    if (ta_utf8_decode(text, length, offset, &decoded)) {
      offset += decoded.size;
    } else {
      offset += 1u;
    }
    count++;
  }
  return count;
}


int ta_utf8_is_whitespace(uint32_t codepoint) {
  if (codepoint >= 0x0009u && codepoint <= 0x000Du) { return 1; }
  if (codepoint == 0x0020u) { return 1; }
  if (codepoint >= 0x2000u && codepoint <= 0x200Au) { return 1; }
  switch (codepoint) {
    case 0x0085u: return 1; /* next line */
    case 0x00A0u: return 1; /* no-break space */
    case 0x1680u: return 1; /* ogham space mark */
    case 0x2028u: return 1; /* line separator */
    case 0x2029u: return 1; /* paragraph separator */
    case 0x202Fu: return 1; /* narrow no-break space */
    case 0x205Fu: return 1; /* medium mathematical space */
    case 0x3000u: return 1; /* ideographic space */
    default: break;
  }
  return 0;
}


uint32_t ta_utf8_encode(uint32_t codepoint, char output[4]) {
  if (!output) { return 0; }

  if (codepoint <= 0x7Fu) {
    output[0] = (char) codepoint;
    return 1;
  }
  if (codepoint <= 0x7FFu) {
    output[0] = (char) (0xC0u | (codepoint >> 6));
    output[1] = (char) (0x80u | (codepoint & 0x3Fu));
    return 2;
  }
  if (codepoint >= 0xD800u && codepoint <= 0xDFFFu) { return 0; }
  if (codepoint <= 0xFFFFu) {
    output[0] = (char) (0xE0u | (codepoint >> 12));
    output[1] = (char) (0x80u | ((codepoint >> 6) & 0x3Fu));
    output[2] = (char) (0x80u | (codepoint & 0x3Fu));
    return 3;
  }
  if (codepoint <= 0x10FFFFu) {
    output[0] = (char) (0xF0u | (codepoint >> 18));
    output[1] = (char) (0x80u | ((codepoint >> 12) & 0x3Fu));
    output[2] = (char) (0x80u | ((codepoint >> 6) & 0x3Fu));
    output[3] = (char) (0x80u | (codepoint & 0x3Fu));
    return 4;
  }
  return 0;
}
