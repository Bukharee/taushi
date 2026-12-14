/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_TYPES_H
#define TAUSHI_TYPES_H

typedef struct { int x, y; } ta_Vec2;
typedef struct { int x, y, w, h; } ta_Rect;
typedef struct { unsigned char r, g, b, a; } ta_Color;

/* 2D affine transform: x' = a*x + c*y + e, y' = b*x + d*y + f. */
typedef struct { float a, b, c, d, e, f; } ta_Affine;

#endif
