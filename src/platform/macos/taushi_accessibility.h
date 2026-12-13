/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_MACOS_ACCESSIBILITY_H
#define TAUSHI_MACOS_ACCESSIBILITY_H

#include "taushi.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
** Minimal NSAccessibility bridge for a taushi-drawn NSView.
**
** The bridge owns a fixed pool of accessibility elements created at boot. It
** is updated on the main thread after each frame from the portable registry.
** The view must stay alive for the lifetime of the bridge.
*/
typedef struct ta_MacAccessibility ta_MacAccessibility;

ta_MacAccessibility *ta_macos_accessibility_create(void *view,
  ta_Context *context);
void ta_macos_accessibility_destroy(ta_MacAccessibility *accessibility);
void ta_macos_accessibility_update(ta_MacAccessibility *accessibility);

#ifdef __OBJC__
@class NSArray;
/* Current root child elements in registration order. Container elements own
** their nested children through -accessibilityChildren. */
NSArray *ta_macos_accessibility_children(
  ta_MacAccessibility *accessibility);
/* Element for the node marked focused, or nil. */
id ta_macos_accessibility_focused_element(
  ta_MacAccessibility *accessibility);
#endif

#ifdef __cplusplus
}
#endif

#endif
