#ifndef TAUSHI_DEMO_SF_ICONS_H
#define TAUSHI_DEMO_SF_ICONS_H

#include "taushi.h"
#include "taushi_gpu.h"

/*
** Host-side SF Symbols atlas for the macOS demo.
**
** The atlas is an R8 coverage texture baked once with AppKit at the display's
** backing scale. `sf_icon_draw` emits a single tinted glyph quad; it never
** asks AppKit to draw during the frame and never allocates.
**
** The SfIcons object is a host resource. Create it after the backend, keep it
** for the lifetime of the demo, and destroy it before the backend.
*/

typedef struct SfIcons SfIcons;

enum {
  SF_ICON_NONE = 0,
  SF_ICON_IMAGE,
  SF_ICON_TEXT,
  SF_ICON_SHAPE,
  SF_ICON_EFFECTS,
  SF_ICON_TRANSITION,
  SF_ICON_ELEMENTS,
  SF_ICON_CAPTIONS,
  SF_ICON_UPLOAD,
  SF_ICON_SEARCH,
  SF_ICON_PLAY,
  SF_ICON_PAUSE,
  SF_ICON_SKIP_BACK,
  SF_ICON_SKIP_FORWARD,
  SF_ICON_UNDO,
  SF_ICON_REDO,
  SF_ICON_SETTINGS,
  SF_ICON_CLOSE,
  SF_ICON_CHEVRON_DOWN,
  SF_ICON_CHEVRON_RIGHT,
  SF_ICON_PLUS,
  SF_ICON_MINUS,
  SF_ICON_TRASH,
  SF_ICON_COPY,
  SF_ICON_SCISSORS,
  SF_ICON_ZOOM_IN,
  SF_ICON_ZOOM_OUT,
  SF_ICON_EYE,
  SF_ICON_LOCK,
  SF_ICON_VOLUME,
  SF_ICON_MUTE,
  SF_ICON_LINK,
  SF_ICON_MOVE,
  SF_ICON_ROTATE,
  SF_ICON_CHECK,
  SF_ICON_MORE,
  SF_ICON_FOLDER,
  SF_ICON_FILM,
  SF_ICON_MUSIC,
  SF_ICON_SPARKLES,
  SF_ICON_FULLSCREEN,
  SF_ICON_DOWNLOAD,
  SF_ICON_COUNT
};

/* Build the atlas and its backend texture. `scale` is the backing scale and
** is clamped to at least 1. Must run on the main thread; requires macOS 11.
** Returns NULL on invalid arguments, when the backend cannot create the
** texture, or when no SF Symbol could be baked. */
SfIcons *sf_icons_create(ta_Backend *backend, float scale);

/* Releases the backend texture and the host memory. Safe with NULL. */
void sf_icons_destroy(SfIcons *icons);

/* Emit one centered, aspect-preserving icon quad. Invalid ids, empty rects
** and missing symbols are no-ops. The caller owns clipping. */
void sf_icon_draw(ta_Context *ctx, SfIcons *icons, int id,
  ta_Rect rect, ta_Color color);

#endif
