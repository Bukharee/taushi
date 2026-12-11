/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_SPELLCHECK_MACOS_H
#define TAUSHI_SPELLCHECK_MACOS_H

#include "taushi.h"

/*
** Install an NSSpellChecker-backed spellcheck service. Call once after
** ta_context_create(), on the main thread.
**
** The core calls the service only when the focused field's text changes, so
** unchanged frames do not enter AppKit. The callback may create autoreleased
** Foundation objects inside the platform boundary; taushi's arena and frame
** allocation counters are never touched.
*/
void ta_spellcheck_macos_install(ta_Context *context);

#endif
