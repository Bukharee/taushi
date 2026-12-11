/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#import <Cocoa/Cocoa.h>

#include "taushi_spellcheck_macos.h"

/*
** UTF-8 byte length of a UTF-16 range. NSSpellChecker reports UTF-16 ranges;
** taushi ranges are UTF-8 byte offsets. Computing the width by hand avoids
** copying text into Foundation storage; the checker's own transient work stays
** inside the platform boundary.
*/
static uint32_t utf8_bytes_for_utf16_range(NSString *string,
  NSUInteger location, NSUInteger length)
{
  uint32_t byte_count = 0;
  NSUInteger index = 0;
  NSUInteger end;
  if (!string || location >= string.length) { return 0; }
  end = location + length;
  if (end > string.length || end < location) { end = string.length; }
  while (location + index < end) {
    unichar first = [string characterAtIndex:location + index];
    uint32_t codepoint = first;
    NSUInteger units = 1;
    if (first >= 0xD800u && first <= 0xDBFFu &&
        location + index + 1 < end) {
      unichar second = [string characterAtIndex:location + index + 1];
      if (second >= 0xDC00u && second <= 0xDFFFu) {
        codepoint = 0x10000u +
          (((uint32_t) (first - 0xD800u) << 10) |
            (uint32_t) (second - 0xDC00u));
        units = 2;
      }
    }
    if (codepoint < 0x80u) { byte_count += 1; }
    else if (codepoint < 0x800u) { byte_count += 2; }
    else if (codepoint < 0x10000u) { byte_count += 3; }
    else { byte_count += 4; }
    index += units;
  }
  return byte_count;
}


static int macos_check_text(void *user, const char *text, int length,
  ta_SpellRange *ranges, int capacity)
{
  static NSInteger spell_document_tag = -1;
  NSSpellChecker *checker;
  NSString *string;
  NSUInteger search_location = 0;
  int range_count = 0;
  (void) user;
  if (!text || length <= 0 || !ranges || capacity <= 0) { return 0; }
  @autoreleasepool {
    string = [[NSString alloc] initWithBytesNoCopy:(void*) text
      length:(NSUInteger) length encoding:NSUTF8StringEncoding
      freeWhenDone:NO];
    if (!string) { return 0; }
    checker = [NSSpellChecker sharedSpellChecker];
    if (spell_document_tag < 0) {
      spell_document_tag = [NSSpellChecker uniqueSpellDocumentTag];
    }
    while (range_count < capacity && search_location < string.length) {
      NSRange misspelling = [checker checkSpellingOfString:string
        startingAt:(NSInteger) search_location language:nil wrap:NO
        inSpellDocumentWithTag:spell_document_tag wordCount:NULL];
      NSUInteger next_location;
      uint32_t start;
      uint32_t end;
      if (misspelling.location == NSNotFound) { break; }
      if (misspelling.length == 0 ||
          misspelling.location < search_location) {
        next_location = misspelling.location + 1;
        if (next_location <= search_location) {
          next_location = search_location + 1;
        }
        search_location = next_location;
        continue;
      }
      start = utf8_bytes_for_utf16_range(string, 0, misspelling.location);
      end = start + utf8_bytes_for_utf16_range(string, misspelling.location,
        misspelling.length);
      if (end > (uint32_t) length) { end = (uint32_t) length; }
      if (start < end) {
        ranges[range_count].start = start;
        ranges[range_count].end = end;
        range_count++;
      }
      next_location = NSMaxRange(misspelling);
      if (next_location <= search_location) {
        next_location = search_location + 1;
      }
      search_location = next_location;
    }
  }
  return range_count;
}


void ta_spellcheck_macos_install(ta_Context *context) {
  if (!context) { return; }
  context->spellcheck.user = NULL;
  context->spellcheck.check_text = macos_check_text;
}
