/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <CoreText/CoreText.h>
#include <CoreGraphics/CoreGraphics.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "taushi_text_coretext.h"

/*
** macOS Core Text backend.
**
** Ownership model:
** - The ta_TextBackend, ta_CoreTextBackend and ta_CoreTextFace structs are
**   pushed from the caller's arena and never freed individually.
** - CF/CT objects are retained by those structs and released by destroy_face
**   or ta_text_coretext_backend_destroy. The arena only owns the plain structs.
** - Shaping needs a temporary UTF-16 -> UTF-8 cluster map and four per-glyph
**   arrays. They come from a ta_TempMemory scope and are released before the
**   shape call returns. Shaping is a layout operation, not the frame path.
*/

typedef struct ta_CoreTextFace ta_CoreTextFace;

typedef struct {
  ta_MemoryArena *arena;
  ta_CoreTextFace *faces;
} ta_CoreTextBackend;

struct ta_CoreTextFace {
  CTFontRef base_font;
  CTFontDescriptorRef descriptor;
  CFStringRef family;              /* copied, never the caller's ta_FontDesc */
  CTFontSymbolicTraits symbolic_traits;
  float weight_trait;
  float width_trait;
  float slant_trait;
  uint32_t destroyed;
  ta_CoreTextFace *next;
};


/*============================================================================
** small helpers
**============================================================================*/

static int ct_valid_size(float size) {
  return isfinite(size) && size > 0.0f;
}


static CFNumberRef ct_number_float(float value) {
  return CFNumberCreate(kCFAllocatorDefault, kCFNumberFloat32Type, &value);
}


static CFNumberRef ct_number_int(int value) {
  SInt32 number = (SInt32) value;
  return CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &number);
}


/*
** Core Text silently falls back to a default face when a family is unknown.
** Report MISSING_FACE instead of pretending the fallback was requested.
*/
static int ct_font_family_matches(CTFontRef font, CFStringRef requested) {
  CFStringRef family = CTFontCopyFamilyName(font);
  int match = 0;

  if (family) {
    match = CFStringCompare(family, requested, kCFCompareCaseInsensitive) ==
      kCFCompareEqualTo;
    CFRelease(family);
  }
  return match;
}


/* CSS weight values mapped to Core Text's normalized weight trait. */
static float ct_weight_trait(uint16_t css_weight) {
  static const uint16_t css[] = {100, 200, 300, 400, 500, 600, 700, 800, 900};
  static const float normalized[] = {
    -0.8f, -0.6f, -0.4f, 0.0f, 0.23f, 0.3f, 0.4f, 0.56f, 0.62f
  };
  float weight = (css_weight == 0) ? 400.0f : (float) css_weight;
  size_t i;

  if (weight <= (float) css[0]) { return normalized[0]; }
  if (weight >= (float) css[8]) { return normalized[8]; }
  for (i = 1; i < 9; i++) {
    if (weight <= (float) css[i]) {
      float t = (weight - (float) css[i - 1]) /
        ((float) css[i] - (float) css[i - 1]);
      return normalized[i - 1] + t * (normalized[i] - normalized[i - 1]);
    }
  }
  return 0.0f;
}


static float ct_width_trait(uint16_t css_width) {
  float width = (css_width == 0) ? 100.0f : (float) css_width;
  if (width < 50.0f) { width = 50.0f; }
  if (width > 200.0f) { width = 200.0f; }
  return (width - 100.0f) / 100.0f;
}


static CTFontRef ct_font_at_size(ta_CoreTextFace *face, float size) {
  if (!face || face->destroyed || !face->descriptor) { return NULL; }
  if (!ct_valid_size(size)) { return NULL; }
  return CTFontCreateWithFontDescriptor(face->descriptor, (CGFloat) size, NULL);
}


static void ct_release_face(ta_CoreTextFace *face) {
  if (!face || face->destroyed) { return; }
  if (face->base_font) {
    CFRelease(face->base_font);
    face->base_font = NULL;
  }
  if (face->descriptor) {
    CFRelease(face->descriptor);
    face->descriptor = NULL;
  }
  if (face->family) {
    CFRelease(face->family);
    face->family = NULL;
  }
  face->destroyed = 1;
}


/*============================================================================
** face creation
**============================================================================*/

static int ct_create_face(void *user, const ta_FontDesc *desc,
  void **out_face)
{
  ta_CoreTextBackend *state = (ta_CoreTextBackend*) user;
  ta_CoreTextFace *face = NULL;
  CTFontRef raw = NULL;
  CTFontRef styled = NULL;
  CTFontDescriptorRef descriptor = NULL;
  CTFontDescriptorRef base_descriptor = NULL;
  CFStringRef family = NULL;
  CFStringRef requested = NULL;
  CFMutableDictionaryRef traits = NULL;
  CFMutableDictionaryRef attrs = NULL;
  CFNumberRef weight_number = NULL;
  CFNumberRef width_number = NULL;
  CFNumberRef slant_number = NULL;
  CTFontSymbolicTraits want;
  CTFontSymbolicTraits have;
  float weight_css;
  float width_css;
  float weight_trait;
  float width_trait;
  float slant_trait;
  int system_ui;
  int result = TA_TEXT_ERROR_BACKEND;

  if (!out_face) { return TA_TEXT_ERROR_INVALID; }
  *out_face = NULL;
  if (!state || !state->arena || !desc) {
    return TA_TEXT_ERROR_INVALID;
  }
  if (desc->data || desc->data_size != 0) {
    /* File-backed fonts are not implemented by this backend. */
    return TA_TEXT_ERROR_INVALID;
  }

  system_ui = (desc->flags & TA_FONT_FLAG_SYSTEM_UI) != 0;
  if (system_ui || !desc->family || desc->family[0] == '\0') {
    raw = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, 12.0, NULL);
  } else {
    requested = CFStringCreateWithCString(kCFAllocatorDefault, desc->family,
      kCFStringEncodingUTF8);
    if (!requested) {
      result = TA_TEXT_ERROR_INVALID;
      goto cleanup;
    }
    raw = CTFontCreateWithName(requested, 12.0, NULL);
    if (!raw) {
      result = TA_TEXT_ERROR_MISSING_FACE;
      goto cleanup;
    }
    if (!ct_font_family_matches(raw, requested)) {
      result = TA_TEXT_ERROR_MISSING_FACE;
      goto cleanup;
    }
  }
  if (!raw) { goto cleanup; }

  family = CTFontCopyFamilyName(raw);
  if (!family && requested) {
    family = (CFStringRef) CFRetain(requested);
  }
  if (!family && desc->family && desc->family[0] != '\0') {
    family = CFStringCreateWithCString(kCFAllocatorDefault, desc->family,
      kCFStringEncodingUTF8);
  }
  if (!family) { goto cleanup; }

  weight_css = (desc->weight == 0) ? 400.0f : (float) desc->weight;
  if (weight_css < 100.0f) { weight_css = 100.0f; }
  if (weight_css > 900.0f) { weight_css = 900.0f; }
  width_css = (desc->width == 0) ? 100.0f : (float) desc->width;
  if (width_css < 50.0f) { width_css = 50.0f; }
  if (width_css > 200.0f) { width_css = 200.0f; }

  weight_trait = ct_weight_trait((uint16_t) weight_css);
  width_trait = ct_width_trait((uint16_t) width_css);
  slant_trait = desc->slant ? 1.0f : 0.0f;

  traits = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
    &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  if (!traits) { goto cleanup; }
  weight_number = ct_number_float(weight_trait);
  width_number = ct_number_float(width_trait);
  slant_number = ct_number_float(slant_trait);
  if (!weight_number || !width_number || !slant_number) { goto cleanup; }
  CFDictionarySetValue(traits, kCTFontWeightTrait, weight_number);
  CFDictionarySetValue(traits, kCTFontWidthTrait, width_number);
  CFDictionarySetValue(traits, kCTFontSlantTrait, slant_number);

  attrs = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
    &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  if (!attrs) { goto cleanup; }
  CFDictionarySetValue(attrs, kCTFontTraitsAttribute, traits);

  if (system_ui || !requested) {
    /*
    ** System UI faces are private (".SFNS" / ".AppleSystemUIFont"), so keep
    ** the UI font's descriptor and only override the trait values.
    */
    base_descriptor = CTFontCopyFontDescriptor(raw);
    if (!base_descriptor) { goto cleanup; }
    descriptor = CTFontDescriptorCreateCopyWithAttributes(base_descriptor,
      attrs);
  } else {
    CFDictionarySetValue(attrs, kCTFontFamilyNameAttribute, family);
    descriptor = CTFontDescriptorCreateWithAttributes(attrs);
    if (descriptor) {
      styled = CTFontCreateWithFontDescriptor(descriptor, 12.0, NULL);
    }
    if (!styled) {
      /* Family matching failed; keep the resolved face and vary traits. */
      if (descriptor) {
        CFRelease(descriptor);
        descriptor = NULL;
      }
      base_descriptor = CTFontCopyFontDescriptor(raw);
      if (!base_descriptor) { goto cleanup; }
      CFDictionaryRemoveValue(attrs, kCTFontFamilyNameAttribute);
      descriptor = CTFontDescriptorCreateCopyWithAttributes(base_descriptor,
        attrs);
    }
  }
  if (!descriptor) { goto cleanup; }
  if (!styled) {
    styled = CTFontCreateWithFontDescriptor(descriptor, 12.0, NULL);
  }
  if (!styled) { goto cleanup; }

  /*
  ** The descriptor normally resolves italic/width through its numeric traits.
  ** If the family has a matching face but did not advertise the symbolic bit,
  ** ask Core Text for it explicitly. Weight stays numeric so a 600 face is
  ** not flattened to the 700 face just because it lacks kCTFontTraitBold.
  */
  want = 0;
  if (desc->slant) { want |= kCTFontTraitItalic; }
  if (width_css <= 75.0f) { want |= kCTFontTraitCondensed; }
  else if (width_css >= 125.0f) { want |= kCTFontTraitExpanded; }
  have = CTFontGetSymbolicTraits(styled);
  if (((uint32_t) want & ~(uint32_t) have) != 0) {
    CTFontRef alternate = CTFontCreateCopyWithSymbolicTraits(styled, 12.0,
      NULL, want, want);
    if (alternate) {
      CTFontDescriptorRef alternate_descriptor =
        CTFontCopyFontDescriptor(alternate);
      if (alternate_descriptor) {
        CFRelease(styled);
        styled = alternate;
        CFRelease(descriptor);
        descriptor = alternate_descriptor;
      } else {
        CFRelease(alternate);
      }
    }
  }

  face = ta_push_struct(state->arena, ta_CoreTextFace);
  if (!face) {
    result = TA_TEXT_ERROR_CAPACITY;
    goto cleanup;
  }
  face->base_font = styled;
  styled = NULL;
  face->descriptor = descriptor;
  descriptor = NULL;
  face->family = family;
  family = NULL;
  face->symbolic_traits = CTFontGetSymbolicTraits(face->base_font);
  face->weight_trait = weight_trait;
  face->width_trait = width_trait;
  face->slant_trait = slant_trait;
  face->next = state->faces;
  state->faces = face;

  *out_face = face;
  result = TA_TEXT_OK;

cleanup:
  if (slant_number) { CFRelease(slant_number); }
  if (width_number) { CFRelease(width_number); }
  if (weight_number) { CFRelease(weight_number); }
  if (attrs) { CFRelease(attrs); }
  if (traits) { CFRelease(traits); }
  if (base_descriptor) { CFRelease(base_descriptor); }
  if (descriptor) { CFRelease(descriptor); }
  if (styled) { CFRelease(styled); }
  if (raw) { CFRelease(raw); }
  if (family) { CFRelease(family); }
  if (requested) { CFRelease(requested); }
  return result;
}


static void ct_destroy_face(void *user, void *face_pointer) {
  ta_CoreTextBackend *state = (ta_CoreTextBackend*) user;
  ta_CoreTextFace *face = (ta_CoreTextFace*) face_pointer;

  if (!face) { return; }
  if (state) {
    ta_CoreTextFace **link = &state->faces;
    while (*link) {
      if (*link == face) {
        *link = face->next;
        break;
      }
      link = &(*link)->next;
    }
  }
  face->next = NULL;
  ct_release_face(face);
}


/*============================================================================
** metrics
**============================================================================*/

static int ct_metrics(void *user, void *face_pointer, float size,
  ta_FontMetrics *out)
{
  ta_CoreTextBackend *state = (ta_CoreTextBackend*) user;
  ta_CoreTextFace *face = (ta_CoreTextFace*) face_pointer;
  CTFontRef font;
  float leading;

  if (!out) { return TA_TEXT_ERROR_INVALID; }
  memset(out, 0, sizeof(*out));
  if (!state || !state->arena || !face || face->destroyed) {
    return TA_TEXT_ERROR_INVALID;
  }
  if (!ct_valid_size(size)) { return TA_TEXT_ERROR_INVALID; }

  font = ct_font_at_size(face, size);
  if (!font) { return TA_TEXT_ERROR_BACKEND; }

  out->ascent = (float) CTFontGetAscent(font);
  out->descent = (float) CTFontGetDescent(font);
  leading = (float) CTFontGetLeading(font);
  /* Core Text exposes one leading value; publish it as both fields. */
  out->leading = leading;
  out->line_gap = leading;
  out->x_height = (float) CTFontGetXHeight(font);
  out->cap_height = (float) CTFontGetCapHeight(font);
  CFRelease(font);

  if (!isfinite(out->ascent) || !isfinite(out->descent) ||
      !isfinite(out->leading) || !isfinite(out->x_height) ||
      !isfinite(out->cap_height))
  {
    memset(out, 0, sizeof(*out));
    return TA_TEXT_ERROR_BACKEND;
  }
  return TA_TEXT_OK;
}


/*============================================================================
** shaping
**============================================================================*/

/*
** Strict UTF-8 decode used only to build the UTF-16 -> UTF-8 cluster map.
** CFStringCreateWithBytes has already rejected malformed input by this point,
** but keep the checks so a decoder mistake cannot produce a bogus cluster.
*/
static int ct_utf8_decode(const unsigned char *text, size_t length,
  size_t *consumed, uint32_t *out_codepoint)
{
  uint32_t codepoint;
  size_t size;
  unsigned char b0;

  if (!text || length == 0 || !consumed || !out_codepoint) { return 0; }
  b0 = text[0];
  if (b0 < 0x80u) {
    codepoint = b0;
    size = 1;
  } else if ((b0 & 0xE0u) == 0xC0u) {
    if (length < 2 || (text[1] & 0xC0u) != 0x80u) { return 0; }
    codepoint = ((uint32_t) (b0 & 0x1Fu) << 6) |
      (uint32_t) (text[1] & 0x3Fu);
    if (codepoint < 0x80u) { return 0; }
    size = 2;
  } else if ((b0 & 0xF0u) == 0xE0u) {
    if (length < 3 || (text[1] & 0xC0u) != 0x80u ||
        (text[2] & 0xC0u) != 0x80u)
    {
      return 0;
    }
    codepoint = ((uint32_t) (b0 & 0x0Fu) << 12) |
      ((uint32_t) (text[1] & 0x3Fu) << 6) |
      (uint32_t) (text[2] & 0x3Fu);
    if (codepoint < 0x800u ||
        (codepoint >= 0xD800u && codepoint <= 0xDFFFu))
    {
      return 0;
    }
    size = 3;
  } else if ((b0 & 0xF8u) == 0xF0u) {
    if (length < 4 || (text[1] & 0xC0u) != 0x80u ||
        (text[2] & 0xC0u) != 0x80u || (text[3] & 0xC0u) != 0x80u)
    {
      return 0;
    }
    codepoint = ((uint32_t) (b0 & 0x07u) << 18) |
      ((uint32_t) (text[1] & 0x3Fu) << 12) |
      ((uint32_t) (text[2] & 0x3Fu) << 6) |
      (uint32_t) (text[3] & 0x3Fu);
    if (codepoint < 0x10000u || codepoint > 0x10FFFFu) { return 0; }
    size = 4;
  } else {
    return 0;
  }

  *consumed = size;
  *out_codepoint = codepoint;
  return 1;
}


/*
** Build map[utf16_index] = utf8_byte_offset. A low surrogate maps to the
** start of its pair so a cluster that begins at a surrogate cannot produce a
** mid-code-point byte offset. The map has utf16_units + 1 entries.
*/
static int ct_build_utf16_map(ta_MemoryArena *arena, const char *text,
  uint32_t length, uint32_t **out_map, uint32_t *out_units)
{
  const unsigned char *bytes = (const unsigned char*) text;
  uint32_t units = 0;
  uint32_t final_units;
  uint32_t *map;
  size_t i;

  if (!arena || !text || !out_map || !out_units) {
    return TA_TEXT_ERROR_INVALID;
  }
  i = 0;
  while (i < length) {
    uint32_t codepoint;
    size_t consumed;
    if (!ct_utf8_decode(bytes + i, (size_t) length - i, &consumed,
        &codepoint))
    {
      return TA_TEXT_ERROR_BACKEND;
    }
    units += (codepoint >= 0x10000u) ? 2u : 1u;
    i += consumed;
  }

  map = ta_push_array(arena, uint32_t, (size_t) units + 1u);
  if (!map) { return TA_TEXT_ERROR_CAPACITY; }

  i = 0;
  units = 0;
  while (i < length) {
    uint32_t codepoint;
    size_t consumed;
    if (!ct_utf8_decode(bytes + i, (size_t) length - i, &consumed,
        &codepoint))
    {
      return TA_TEXT_ERROR_BACKEND;
    }
    map[units] = (uint32_t) i;
    if (codepoint >= 0x10000u) {
      map[units + 1] = (uint32_t) i;
      units += 2;
    } else {
      units += 1;
    }
    i += consumed;
  }
  final_units = units;
  map[final_units] = length;

  *out_map = map;
  *out_units = final_units;
  return TA_TEXT_OK;
}


static int ct_shape(void *user, void *face_pointer, const ta_TextRun *run,
  ta_ShapedGlyph *glyphs, uint32_t glyph_capacity, uint32_t *glyph_count,
  float *advance_x)
{
  ta_CoreTextBackend *state = (ta_CoreTextBackend*) user;
  ta_CoreTextFace *face = (ta_CoreTextFace*) face_pointer;
  ta_TempMemory temp;
  int temp_active = 0;
  CFStringRef string = NULL;
  CTFontRef font = NULL;
  CFMutableDictionaryRef attributes = NULL;
  CFAttributedStringRef attributed = NULL;
  CTLineRef line = NULL;
  CFArrayRef runs = NULL;
  uint32_t *utf16_map = NULL;
  uint32_t utf16_units = 0;
  CGGlyph *run_glyphs = NULL;
  CGPoint *run_positions = NULL;
  CGSize *run_advances = NULL;
  CFIndex *run_indices = NULL;
  uint32_t total = 0;
  uint32_t out_index = 0;
  CGFloat cumulative = 0.0;
  double line_width = 0.0;
  CFIndex run_count;
  CFIndex run_index;
  int map_result;
  int result = TA_TEXT_ERROR_BACKEND;

  if (!glyph_count || !advance_x) { return TA_TEXT_ERROR_INVALID; }
  *glyph_count = 0;
  *advance_x = 0.0f;
  if (!state || !state->arena || !face || face->destroyed || !run) {
    return TA_TEXT_ERROR_INVALID;
  }
  if (!run->text && run->length != 0) { return TA_TEXT_ERROR_INVALID; }
  if (run->length == 0 || !run->text) { return TA_TEXT_OK; }
  if (!ct_valid_size(run->style.size)) { return TA_TEXT_ERROR_INVALID; }
  if (!glyphs && glyph_capacity != 0) { return TA_TEXT_ERROR_INVALID; }

  temp = ta_temp_begin(state->arena);
  temp_active = 1;

  string = CFStringCreateWithBytes(kCFAllocatorDefault,
    (const UInt8*) run->text, (CFIndex) run->length, kCFStringEncodingUTF8,
    false);
  if (!string) { goto cleanup; }

  font = ct_font_at_size(face, run->style.size);
  if (!font) { goto cleanup; }

  attributes = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
    &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  if (!attributes) { goto cleanup; }
  CFDictionarySetValue(attributes, kCTFontAttributeName, font);

  if (!(run->style.features & TA_TEXT_FEATURE_KERNING)) {
    CFNumberRef zero = ct_number_float(0.0f);
    if (!zero) { goto cleanup; }
    /* A zero kern attribute disables the font's standard kerning. */
    CFDictionarySetValue(attributes, kCTKernAttributeName, zero);
    CFRelease(zero);
  }
  if (!(run->style.features & TA_TEXT_FEATURE_LIGATURES)) {
    CFNumberRef disable = ct_number_int(0);
    if (!disable) { goto cleanup; }
    /* 0 keeps only essential ligatures; the default is 1 (standard). */
    CFDictionarySetValue(attributes, kCTLigatureAttributeName, disable);
    CFRelease(disable);
  }

  attributed = CFAttributedStringCreate(kCFAllocatorDefault, string,
    attributes);
  if (!attributed) { goto cleanup; }
  line = CTLineCreateWithAttributedString(attributed);
  if (!line) { goto cleanup; }

  runs = CTLineGetGlyphRuns(line);
  if (!runs) { goto cleanup; }

  line_width = (double) CTLineGetTypographicBounds(line, NULL, NULL, NULL);
  if (!isfinite(line_width) || line_width < 0.0) { goto cleanup; }

  run_count = CFArrayGetCount(runs);
  for (run_index = 0; run_index < run_count; run_index++) {
    CTRunRef current = (CTRunRef) CFArrayGetValueAtIndex(runs, run_index);
    CFIndex count = CTRunGetGlyphCount(current);
    if (count < 0) { goto cleanup; }
    if ((uint64_t) total + (uint64_t) count > (uint64_t) UINT32_MAX) {
      *glyph_count = UINT32_MAX;
      *advance_x = (float) line_width;
      result = TA_TEXT_ERROR_OVERFLOW;
      goto cleanup;
    }
    total += (uint32_t) count;
  }

  if (total > glyph_capacity) {
    *glyph_count = total;
    *advance_x = (float) line_width;
    result = TA_TEXT_ERROR_OVERFLOW;
    goto cleanup;
  }
  if (total == 0) {
    *glyph_count = 0;
    *advance_x = (float) line_width;
    result = TA_TEXT_OK;
    goto cleanup;
  }
  if (!glyphs) { goto cleanup; }

  map_result = ct_build_utf16_map(state->arena, run->text, run->length,
    &utf16_map, &utf16_units);
  if (map_result != TA_TEXT_OK) {
    result = map_result;
    goto cleanup;
  }

  run_glyphs = ta_push_array(state->arena, CGGlyph, total);
  run_positions = ta_push_array(state->arena, CGPoint, total);
  run_advances = ta_push_array(state->arena, CGSize, total);
  run_indices = ta_push_array(state->arena, CFIndex, total);
  if (!run_glyphs || !run_positions || !run_advances || !run_indices) {
    result = TA_TEXT_ERROR_CAPACITY;
    goto cleanup;
  }

  for (run_index = 0; run_index < run_count; run_index++) {
    CTRunRef current = (CTRunRef) CFArrayGetValueAtIndex(runs, run_index);
    CFIndex count = CTRunGetGlyphCount(current);
    CFRange range;
    CFIndex glyph_index;

    if (count <= 0) { continue; }
    range.location = 0;
    range.length = count;
    CTRunGetGlyphs(current, range, run_glyphs);
    CTRunGetPositions(current, range, run_positions);
    CTRunGetAdvances(current, range, run_advances);
    CTRunGetStringIndices(current, range, run_indices);

    for (glyph_index = 0; glyph_index < count; glyph_index++) {
      CFIndex string_index = run_indices[glyph_index];
      uint32_t cluster;
      ta_ShapedGlyph *glyph;

      if (out_index >= total) { goto cleanup; }
      if (string_index < 0) { string_index = 0; }
      if (string_index > (CFIndex) utf16_units) {
        string_index = (CFIndex) utf16_units;
      }
      cluster = utf16_map[string_index];

      glyph = &glyphs[out_index];
      glyph->glyph = (uint32_t) run_glyphs[glyph_index];
      glyph->cluster = cluster;
      glyph->advance_x = (float) run_advances[glyph_index].width;
      glyph->advance_y = (float) run_advances[glyph_index].height;
      /*
      ** Core Text positions are relative to the line origin. Some fonts put
      ** kerning in the preceding advance, others in the next position; this
      ** difference keeps either representation intact.
      */
      glyph->offset_x = (float) (run_positions[glyph_index].x - cumulative);
      glyph->offset_y = (float) run_positions[glyph_index].y;
      cumulative += run_advances[glyph_index].width;
      out_index++;
    }
  }
  if (out_index != total) { goto cleanup; }

  *glyph_count = total;
  *advance_x = (float) line_width;
  result = TA_TEXT_OK;

cleanup:
  if (line) { CFRelease(line); }
  if (attributed) { CFRelease(attributed); }
  if (attributes) { CFRelease(attributes); }
  if (font) { CFRelease(font); }
  if (string) { CFRelease(string); }
  if (temp_active) { ta_temp_end(temp); }
  return result;
}


/*============================================================================
** rasterization
**============================================================================*/

static int ct_rasterize(void *user, void *face_pointer,
  const ta_GlyphRasterDesc *desc, ta_GlyphBitmap *out)
{
  ta_CoreTextBackend *state = (ta_CoreTextBackend*) user;
  ta_CoreTextFace *face = (ta_CoreTextFace*) face_pointer;
  CTFontRef font = NULL;
  CGContextRef context = NULL;
  CGGlyph glyph;
  CGSize advance;
  CGRect bounds;
  uint8_t *pixels;
  uint32_t capacity;
  float pixel_size;
  int32_t x0;
  int32_t y0;
  int32_t x1;
  int32_t y1;
  uint32_t width;
  uint32_t height;
  uint32_t pitch;
  size_t required;
  int result = TA_TEXT_ERROR_BACKEND;

  if (!out) { return TA_TEXT_ERROR_INVALID; }
  pixels = out->pixels;
  capacity = out->pixel_capacity;
  memset(out, 0, sizeof(*out));
  out->pixels = pixels;
  out->pixel_capacity = capacity;
  out->format = TA_GLYPH_FORMAT_A8;

  if (!state || !state->arena || !face || face->destroyed || !desc) {
    return TA_TEXT_ERROR_INVALID;
  }
  if (!ct_valid_size(desc->size) || !ct_valid_size(desc->scale)) {
    return TA_TEXT_ERROR_INVALID;
  }
  if (desc->glyph > 0xFFFFu) { return TA_TEXT_ERROR_INVALID; }
  pixel_size = desc->size * desc->scale;
  if (!ct_valid_size(pixel_size)) { return TA_TEXT_ERROR_INVALID; }

  font = ct_font_at_size(face, pixel_size);
  if (!font) { return TA_TEXT_ERROR_BACKEND; }

  glyph = (CGGlyph) desc->glyph;
  CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &glyph,
    &advance, 1);
  bounds = CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationHorizontal,
    &glyph, NULL, 1);
  out->advance = (float) advance.width;
  if (CGRectIsNull(bounds) || CGRectIsInfinite(bounds) ||
      !isfinite(bounds.origin.x) || !isfinite(bounds.origin.y) ||
      !isfinite(bounds.size.width) || !isfinite(bounds.size.height))
  {
    result = TA_TEXT_ERROR_INVALID;
    goto cleanup;
  }

  if (bounds.size.width <= 0.0 || bounds.size.height <= 0.0) {
    /* Whitespace and other empty glyphs keep their advance, no bitmap. */
    result = TA_TEXT_OK;
    goto cleanup;
  }

  {
    double phase_x = (double) desc->phase_x;
    double phase_y = (double) desc->phase_y;
    double fx0 = floor((double) bounds.origin.x + phase_x);
    double fy0 = floor((double) bounds.origin.y - phase_y);
    double fx1 = ceil((double) bounds.origin.x +
      (double) bounds.size.width + phase_x);
    double fy1 = ceil((double) bounds.origin.y +
      (double) bounds.size.height - phase_y);

    if (fx0 < (double) INT32_MIN || fx0 > (double) INT32_MAX ||
        fy0 < (double) INT32_MIN || fy0 > (double) INT32_MAX ||
        fx1 < (double) INT32_MIN || fx1 > (double) INT32_MAX ||
        fy1 < (double) INT32_MIN || fy1 > (double) INT32_MAX)
    {
      result = TA_TEXT_ERROR_OVERFLOW;
      goto cleanup;
    }
    x0 = (int32_t) fx0;
    y0 = (int32_t) fy0;
    x1 = (int32_t) fx1;
    y1 = (int32_t) fy1;
  }

  if ((int64_t) x1 <= (int64_t) x0 || (int64_t) y1 <= (int64_t) y0) {
    result = TA_TEXT_OK;
    goto cleanup;
  }

  {
    int64_t width64 = (int64_t) x1 - (int64_t) x0;
    int64_t height64 = (int64_t) y1 - (int64_t) y0;
    if (width64 > (int64_t) UINT32_MAX ||
        height64 > (int64_t) UINT32_MAX)
    {
      result = TA_TEXT_ERROR_OVERFLOW;
      goto cleanup;
    }
    width = (uint32_t) width64;
    height = (uint32_t) height64;
  }
  pitch = width;

  if ((size_t) pitch > SIZE_MAX / (size_t) height) {
    result = TA_TEXT_ERROR_OVERFLOW;
    goto cleanup;
  }
  required = (size_t) pitch * (size_t) height;

  out->width = width;
  out->height = height;
  out->pitch = pitch;
  out->bearing_x = x0;
  out->bearing_y = y1;

  if (required > (size_t) capacity) {
    result = TA_TEXT_ERROR_OVERFLOW;
    goto cleanup;
  }
  if (!pixels) {
    result = TA_TEXT_ERROR_INVALID;
    goto cleanup;
  }

  context = CGBitmapContextCreate(pixels, (size_t) width, (size_t) height, 8,
    (size_t) pitch, NULL, (CGBitmapInfo) kCGImageAlphaOnly);
  if (!context) { goto cleanup; }

  CGContextSetShouldAntialias(context, true);
  CGContextSetAllowsAntialiasing(context, true);
  CGContextSetAllowsFontSubpixelPositioning(context, true);
  CGContextSetAllowsFontSubpixelQuantization(context, false);
  CGContextSetShouldSmoothFonts(context, false);
  CGContextSetGrayFillColor(context, 1.0, 1.0);
  CGContextSetTextMatrix(context, CGAffineTransformIdentity);
  CGContextClearRect(context, CGRectMake(0.0, 0.0, (CGFloat) width,
    (CGFloat) height));

  {
    CGPoint position;
    position.x = -(CGFloat) x0 + (CGFloat) desc->phase_x;
    position.y = -(CGFloat) y0 - (CGFloat) desc->phase_y;
    CTFontDrawGlyphs(font, &glyph, &position, 1, context);
  }
  CGContextFlush(context);
  result = TA_TEXT_OK;

cleanup:
  if (context) { CGContextRelease(context); }
  if (font) { CFRelease(font); }
  return result;
}


/*============================================================================
** backend
**============================================================================*/

static const ta_TextBackendVTable ct_backend_vtable = {
  "coretext",
  NULL,
  ct_create_face,
  ct_destroy_face,
  ct_metrics,
  ct_shape,
  ct_rasterize
};


ta_TextBackend *ta_text_coretext_backend_create(ta_MemoryArena *arena) {
  ta_TextBackend *backend;
  ta_CoreTextBackend *state;
  size_t position;

  if (!arena) { return NULL; }
  position = ta_arena_pos(arena);
  backend = ta_push_struct(arena, ta_TextBackend);
  state = ta_push_struct(arena, ta_CoreTextBackend);
  if (!backend || !state) {
    ta_arena_set_pos(arena, position);
    return NULL;
  }
  state->arena = arena;
  backend->vt = &ct_backend_vtable;
  backend->user = state;
  return backend;
}


void ta_text_coretext_backend_destroy(ta_TextBackend *backend) {
  ta_CoreTextBackend *state;
  ta_CoreTextFace *face;
  ta_CoreTextFace *next;

  if (!backend) { return; }
  state = (ta_CoreTextBackend*) backend->user;
  if (state) {
    face = state->faces;
    state->faces = NULL;
    while (face) {
      next = face->next;
      face->next = NULL;
      ct_release_face(face);
      face = next;
    }
    state->arena = NULL;
  }
  backend->user = NULL;
  backend->vt = NULL;
}
