/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_D3D12_H
#define TAUSHI_D3D12_H

#include "taushi_gpu.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ta_D3D12Backend ta_D3D12Backend;

typedef struct {
  int tile_size;
} ta_D3D12Config;

/*
** Windows D3D12 presentation backend.
**
** This first Windows backend keeps the reference painter for correctness and
** uses D3D12 for the swap-chain presentation path. It is a deliberate
** stepping stone: the same ta_Backend contract and display list already work,
** and the GPU painter can replace the CPU upload without changing the host.
**
** `hwnd` is a Win32 window handle. The host calls submit/present exactly like
** the CPU and Metal backends.
*/
ta_D3D12Backend *ta_d3d12_create(void *hwnd, int width, int height,
  const ta_D3D12Config *config);
void ta_d3d12_destroy(ta_D3D12Backend *backend);
ta_Backend *ta_d3d12_backend(ta_D3D12Backend *backend);
int ta_d3d12_resize(ta_D3D12Backend *backend, int width, int height);
int ta_d3d12_present(ta_D3D12Backend *backend);

#ifdef __cplusplus
}
#endif

#endif
