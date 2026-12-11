#ifndef TAUSHI_EDITOR_UI_H
#define TAUSHI_EDITOR_UI_H

#include "taushi.h"
#include "taushi_ui.h"

/* Mocked editor surface. All data inside is hard-coded; there is no playback,
** timeline engine or media decoding. */
void editor_ui_frame(ta_Context *ctx, const ta_Ui *ui, int width, int height);

#endif
