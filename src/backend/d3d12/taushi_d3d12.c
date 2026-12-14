/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <string.h>
#include "taushi_d3d12.h"
#include "taushi_cpu.h"

#define TA_D3D12_FRAMES 2

typedef struct {
  ta_Backend backend;
  HWND window;
  int width;
  int height;
  int tile_size;
  int needs_present;
  unsigned *pixels;
  ta_CacheTile *tiles;
  int tile_capacity;
  ta_CpuBackend cpu;

  ID3D12Device *device;
  ID3D12CommandQueue *queue;
  IDXGISwapChain3 *swapchain;
  ID3D12DescriptorHeap *rtv_heap;
  UINT rtv_size;
  ID3D12Resource *backbuffers[TA_D3D12_FRAMES];
  ID3D12CommandAllocator *allocator;
  ID3D12GraphicsCommandList *command_list;
  ID3D12RootSignature *root_signature;
  ID3D12PipelineState *pipeline;
  ID3D12DescriptorHeap *srv_heap;
  ID3D12Resource *texture;
  D3D12_RESOURCE_STATES texture_state;
  ID3D12Resource *upload;
  unsigned char *upload_data;
  UINT upload_pitch;
  ID3D12Fence *fence;
  HANDLE fence_event;
  UINT64 fence_value;
} TaD3D12;

static void d3d12_release(IUnknown *object) {
  if (object) { object->lpVtbl->Release(object); }
}

static D3D12_CPU_DESCRIPTOR_HANDLE d3d12_cpu_handle(
  ID3D12DescriptorHeap *heap)
{
  D3D12_CPU_DESCRIPTOR_HANDLE handle;
  heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(heap, &handle);
  return handle;
}

static D3D12_GPU_DESCRIPTOR_HANDLE d3d12_gpu_handle(
  ID3D12DescriptorHeap *heap)
{
  D3D12_GPU_DESCRIPTOR_HANDLE handle;
  heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(heap, &handle);
  return handle;
}

static const char *d3d12_shader =
  "struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
  "VSOut vs_main(uint id : SV_VertexID) {\n"
  "  VSOut o;\n"
  "  float2 p = float2((id == 1) ? 3.0 : -1.0, (id == 2) ? 3.0 : -1.0);\n"
  "  o.pos = float4(p, 0.0, 1.0);\n"
  "  o.uv = float2((p.x + 1.0) * 0.5, 1.0 - (p.y + 1.0) * 0.5);\n"
  "  return o;\n"
  "}\n"
  "Texture2D tex : register(t0);\n"
  "SamplerState samp : register(s0);\n"
  "float4 ps_main(VSOut i) : SV_Target { return tex.Sample(samp, i.uv); }\n";

static int d3d12_wait(TaD3D12 *d3d12) {
  if (!d3d12->queue || !d3d12->fence) { return 0; }
  d3d12->fence_value++;
  if (FAILED(d3d12->queue->lpVtbl->Signal(d3d12->queue, d3d12->fence,
      d3d12->fence_value))) {
    return 0;
  }
  if (d3d12->fence->lpVtbl->GetCompletedValue(d3d12->fence) <
      d3d12->fence_value) {
    if (FAILED(d3d12->fence->lpVtbl->SetEventOnCompletion(d3d12->fence,
        d3d12->fence_value, d3d12->fence_event))) {
      return 0;
    }
    WaitForSingleObject(d3d12->fence_event, INFINITE);
  }
  return 1;
}

static int d3d12_create_targets(TaD3D12 *d3d12) {
  D3D12_HEAP_PROPERTIES heap = { 0 };
  D3D12_RESOURCE_DESC description = { 0 };
  D3D12_RESOURCE_DESC upload_description = { 0 };
  D3D12_SHADER_RESOURCE_VIEW_DESC view = { 0 };
  UINT index;
  HRESULT result;

  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  heap.CreationNodeMask = 1;
  heap.VisibleNodeMask = 1;
  description.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  description.Width = (UINT64) d3d12->width;
  description.Height = (UINT) d3d12->height;
  description.DepthOrArraySize = 1;
  description.MipLevels = 1;
  description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  description.SampleDesc.Count = 1;
  description.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
  description.Flags = D3D12_RESOURCE_FLAG_NONE;
  result = d3d12->device->lpVtbl->CreateCommittedResource(d3d12->device,
    &heap, D3D12_HEAP_FLAG_NONE, &description, D3D12_RESOURCE_STATE_COPY_DEST,
    NULL, &IID_ID3D12Resource, (void**) &d3d12->texture);
  if (FAILED(result)) { return 0; }
  d3d12->texture_state = D3D12_RESOURCE_STATE_COPY_DEST;

  d3d12->upload_pitch = ((UINT) d3d12->width * 4u + 255u) & ~255u;
  upload_description.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  upload_description.Width = (UINT64) d3d12->upload_pitch *
    (UINT64) d3d12->height;
  upload_description.Height = 1;
  upload_description.DepthOrArraySize = 1;
  upload_description.MipLevels = 1;
  upload_description.Format = DXGI_FORMAT_UNKNOWN;
  upload_description.SampleDesc.Count = 1;
  upload_description.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  heap.Type = D3D12_HEAP_TYPE_UPLOAD;
  result = d3d12->device->lpVtbl->CreateCommittedResource(d3d12->device,
    &heap, D3D12_HEAP_FLAG_NONE, &upload_description,
    D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource,
    (void**) &d3d12->upload);
  if (FAILED(result)) { return 0; }
  result = d3d12->upload->lpVtbl->Map(d3d12->upload, 0, NULL,
    (void**) &d3d12->upload_data);
  if (FAILED(result)) { return 0; }

  for (index = 0; index < TA_D3D12_FRAMES; index++) {
    result = d3d12->swapchain->lpVtbl->GetBuffer(d3d12->swapchain, index,
      &IID_ID3D12Resource, (void**) &d3d12->backbuffers[index]);
    if (FAILED(result)) { return 0; }
    d3d12->device->lpVtbl->CreateRenderTargetView(d3d12->device,
      d3d12->backbuffers[index], NULL,
      d3d12_cpu_handle(d3d12->rtv_heap));
    if (index + 1 < TA_D3D12_FRAMES) {
      D3D12_CPU_DESCRIPTOR_HANDLE handle =
        d3d12_cpu_handle(d3d12->rtv_heap);
      handle.ptr += (SIZE_T) d3d12->rtv_size * (index + 1);
      d3d12->device->lpVtbl->CreateRenderTargetView(d3d12->device,
        d3d12->backbuffers[index], NULL, handle);
    }
  }

  view.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  view.Texture2D.MipLevels = 1;
  d3d12->device->lpVtbl->CreateShaderResourceView(d3d12->device,
    d3d12->texture, &view,
    d3d12_cpu_handle(d3d12->srv_heap));
  return 1;
}

static void d3d12_release_targets(TaD3D12 *d3d12) {
  UINT index;
  if (d3d12->upload_data) {
    d3d12->upload->lpVtbl->Unmap(d3d12->upload, 0, NULL);
    d3d12->upload_data = NULL;
  }
  for (index = 0; index < TA_D3D12_FRAMES; index++) {
    d3d12_release((IUnknown*) d3d12->backbuffers[index]);
    d3d12->backbuffers[index] = NULL;
  }
  d3d12_release((IUnknown*) d3d12->texture);
  d3d12->texture = NULL;
  d3d12_release((IUnknown*) d3d12->upload);
  d3d12->upload = NULL;
}

static int d3d12_create_pipeline(TaD3D12 *d3d12) {
  D3D12_ROOT_PARAMETER parameter = { 0 };
  D3D12_DESCRIPTOR_RANGE range = { 0 };
  D3D12_STATIC_SAMPLER_DESC sampler = { 0 };
  D3D12_ROOT_SIGNATURE_DESC signature = { 0 };
  ID3DBlob *signature_blob = NULL;
  ID3DBlob *error_blob = NULL;
  ID3DBlob *vertex_blob = NULL;
  ID3DBlob *pixel_blob = NULL;
  D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline = { 0 };
  D3D12_DESCRIPTOR_HEAP_DESC heap = { 0 };
  HRESULT result;
  range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
  range.NumDescriptors = 1;
  range.BaseShaderRegister = 0;
  range.RegisterSpace = 0;
  range.OffsetInDescriptorsFromTableStart = 0;
  parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  parameter.DescriptorTable.NumDescriptorRanges = 1;
  parameter.DescriptorTable.pDescriptorRanges = &range;
  parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
  sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
  sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
  sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
  sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
  sampler.MaxLOD = D3D12_FLOAT32_MAX;
  sampler.ShaderRegister = 0;
  sampler.RegisterSpace = 0;
  sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  signature.NumParameters = 1;
  signature.pParameters = &parameter;
  signature.NumStaticSamplers = 1;
  signature.pStaticSamplers = &sampler;
  signature.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
  result = D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1,
    &signature_blob, &error_blob);
  if (FAILED(result)) { goto done; }
  result = d3d12->device->lpVtbl->CreateRootSignature(d3d12->device, 0,
    signature_blob->lpVtbl->GetBufferPointer(signature_blob),
    signature_blob->lpVtbl->GetBufferSize(signature_blob),
    &IID_ID3D12RootSignature, (void**) &d3d12->root_signature);
  if (FAILED(result)) { goto done; }
  result = D3DCompile(d3d12_shader, strlen(d3d12_shader), NULL, NULL, NULL,
    "vs_main", "vs_5_0", 0, 0, &vertex_blob, &error_blob);
  if (FAILED(result)) { goto done; }
  result = D3DCompile(d3d12_shader, strlen(d3d12_shader), NULL, NULL, NULL,
    "ps_main", "ps_5_0", 0, 0, &pixel_blob, &error_blob);
  if (FAILED(result)) { goto done; }
  pipeline.pRootSignature = d3d12->root_signature;
  pipeline.VS.pShaderBytecode = vertex_blob->lpVtbl->GetBufferPointer(
    vertex_blob);
  pipeline.VS.BytecodeLength = vertex_blob->lpVtbl->GetBufferSize(vertex_blob);
  pipeline.PS.pShaderBytecode = pixel_blob->lpVtbl->GetBufferPointer(
    pixel_blob);
  pipeline.PS.BytecodeLength = pixel_blob->lpVtbl->GetBufferSize(pixel_blob);
  pipeline.BlendState.RenderTarget[0].RenderTargetWriteMask =
    D3D12_COLOR_WRITE_ENABLE_ALL;
  pipeline.SampleMask = UINT_MAX;
  pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
  pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
  pipeline.RasterizerState.DepthClipEnable = TRUE;
  pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
  pipeline.NumRenderTargets = 1;
  pipeline.RTVFormats[0] = DXGI_FORMAT_B8G8R8A8_UNORM;
  pipeline.SampleDesc.Count = 1;
  result = d3d12->device->lpVtbl->CreateGraphicsPipelineState(d3d12->device,
    &pipeline, &IID_ID3D12PipelineState, (void**) &d3d12->pipeline);
  if (FAILED(result)) { goto done; }
  heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
  heap.NumDescriptors = 1;
  heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
  result = d3d12->device->lpVtbl->CreateDescriptorHeap(d3d12->device, &heap,
    &IID_ID3D12DescriptorHeap, (void**) &d3d12->srv_heap);
done:
  d3d12_release((IUnknown*) signature_blob);
  d3d12_release((IUnknown*) error_blob);
  d3d12_release((IUnknown*) vertex_blob);
  d3d12_release((IUnknown*) pixel_blob);
  return SUCCEEDED(result) ? 1 : 0;
}

static int d3d12_create_cpu(TaD3D12 *d3d12, int width, int height) {
  int tile_count = ((width + d3d12->tile_size - 1) / d3d12->tile_size) *
    ((height + d3d12->tile_size - 1) / d3d12->tile_size);
  d3d12->pixels = ta_memory_calloc((size_t) width * height,
    sizeof(unsigned));
  d3d12->tiles = ta_memory_calloc((size_t) tile_count,
    sizeof(ta_CacheTile));
  d3d12->tile_capacity = tile_count;
  if (!d3d12->pixels || !d3d12->tiles) {
    ta_memory_free(d3d12->pixels);
    ta_memory_free(d3d12->tiles);
    d3d12->pixels = NULL;
    d3d12->tiles = NULL;
    d3d12->tile_capacity = 0;
    return 0;
  }
  return ta_cpu_backend_init(&d3d12->cpu, d3d12->pixels, width, height,
    d3d12->tile_size, d3d12->tiles, tile_count);
}

static void d3d12_destroy_cpu(TaD3D12 *d3d12) {
  if (d3d12->cpu.backend.vt) {
    d3d12->cpu.backend.vt->shutdown(&d3d12->cpu.backend);
    memset(&d3d12->cpu, 0, sizeof(d3d12->cpu));
  }
  ta_memory_free(d3d12->pixels);
  ta_memory_free(d3d12->tiles);
  d3d12->pixels = NULL;
  d3d12->tiles = NULL;
  d3d12->tile_capacity = 0;
}

static int d3d12_create_device(TaD3D12 *d3d12) {
  D3D12_COMMAND_QUEUE_DESC queue = { 0 };
  DXGI_SWAP_CHAIN_DESC1 swapchain = { 0 };
  IDXGIFactory4 *factory = NULL;
  IDXGISwapChain1 *swapchain1 = NULL;
  D3D12_DESCRIPTOR_HEAP_DESC heap = { 0 };
  HRESULT result;
  result = D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0,
    &IID_ID3D12Device, (void**) &d3d12->device);
  if (FAILED(result)) { return 0; }
  queue.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
  queue.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
  result = d3d12->device->lpVtbl->CreateCommandQueue(d3d12->device, &queue,
    &IID_ID3D12CommandQueue, (void**) &d3d12->queue);
  if (FAILED(result)) { return 0; }
  result = CreateDXGIFactory2(0, &IID_IDXGIFactory4, (void**) &factory);
  if (FAILED(result)) { return 0; }
  swapchain.Width = (UINT) d3d12->width;
  swapchain.Height = (UINT) d3d12->height;
  swapchain.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  swapchain.SampleDesc.Count = 1;
  swapchain.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  swapchain.BufferCount = TA_D3D12_FRAMES;
  swapchain.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
  swapchain.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
  result = factory->lpVtbl->CreateSwapChainForHwnd(factory,
    (IUnknown*) d3d12->queue, d3d12->window, &swapchain, NULL, NULL,
    &swapchain1);
  if (FAILED(result)) { d3d12_release((IUnknown*) factory); return 0; }
  result = swapchain1->lpVtbl->QueryInterface(swapchain1,
    &IID_IDXGISwapChain3, (void**) &d3d12->swapchain);
  d3d12_release((IUnknown*) swapchain1);
  d3d12_release((IUnknown*) factory);
  if (FAILED(result)) { return 0; }

  heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
  heap.NumDescriptors = TA_D3D12_FRAMES;
  result = d3d12->device->lpVtbl->CreateDescriptorHeap(d3d12->device, &heap,
    &IID_ID3D12DescriptorHeap, (void**) &d3d12->rtv_heap);
  if (FAILED(result)) { return 0; }
  d3d12->rtv_size = d3d12->device->lpVtbl->GetDescriptorHandleIncrementSize(
    d3d12->device, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  result = d3d12->device->lpVtbl->CreateCommandAllocator(d3d12->device,
    D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator,
    (void**) &d3d12->allocator);
  if (FAILED(result)) { return 0; }
  result = d3d12->device->lpVtbl->CreateCommandList(d3d12->device, 0,
    D3D12_COMMAND_LIST_TYPE_DIRECT, d3d12->allocator, NULL,
    &IID_ID3D12GraphicsCommandList, (void**) &d3d12->command_list);
  if (FAILED(result)) { return 0; }
  result = d3d12->command_list->lpVtbl->Close(d3d12->command_list);
  if (FAILED(result)) { return 0; }
  result = d3d12->device->lpVtbl->CreateFence(d3d12->device, 0,
    D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void**) &d3d12->fence);
  if (FAILED(result)) { return 0; }
  d3d12->fence_event = CreateEvent(NULL, FALSE, FALSE, NULL);
  if (!d3d12->fence_event) { return 0; }
  if (!d3d12_create_pipeline(d3d12)) { return 0; }
  if (!d3d12_create_targets(d3d12)) { return 0; }
  return 1;
}

static int d3d12_resize(TaD3D12 *d3d12, int width, int height) {
  if (!d3d12 || width <= 0 || height <= 0) { return 0; }
  d3d12_wait(d3d12);
  d3d12_release_targets(d3d12);
  if (FAILED(d3d12->swapchain->lpVtbl->ResizeBuffers(d3d12->swapchain,
      TA_D3D12_FRAMES, (UINT) width, (UINT) height,
      DXGI_FORMAT_B8G8R8A8_UNORM, 0))) {
    return 0;
  }
  d3d12->width = width;
  d3d12->height = height;
  if (!d3d12_create_targets(d3d12)) { return 0; }
  d3d12_destroy_cpu(d3d12);
  if (!d3d12_create_cpu(d3d12, width, height)) {
    d3d12_destroy_cpu(d3d12);
    return 0;
  }
  d3d12->needs_present = 1;
  return 1;
}

static int d3d12_submit(ta_Backend *backend, const ta_Frame *frame,
  ta_PaintStats *stats)
{
  TaD3D12 *d3d12 = backend->user;
  int result = d3d12->cpu.backend.vt->submit(&d3d12->cpu.backend, frame,
    stats);
  if (result < 0) { return result; }
  if (result > 0) {
    int row;
    for (row = 0; row < d3d12->height; row++) {
      memcpy(d3d12->upload_data + (size_t) row * d3d12->upload_pitch,
        (const unsigned char*) d3d12->pixels +
          (size_t) row * d3d12->width * 4u,
        (size_t) d3d12->width * 4u);
    }
    d3d12->needs_present = 1;
  }
  return result;
}

static int d3d12_present(ta_Backend *backend) {
  TaD3D12 *d3d12 = backend->user;
  D3D12_RESOURCE_BARRIER barrier = { 0 };
  D3D12_TEXTURE_COPY_LOCATION source = { 0 };
  D3D12_TEXTURE_COPY_LOCATION destination = { 0 };
  D3D12_CPU_DESCRIPTOR_HANDLE rtv;
  UINT index;
  HRESULT result;
  if (!d3d12->needs_present) { return 1; }
  d3d12_wait(d3d12);
  result = d3d12->allocator->lpVtbl->Reset(d3d12->allocator);
  if (FAILED(result)) { return 0; }
  result = d3d12->command_list->lpVtbl->Reset(d3d12->command_list,
    d3d12->allocator, NULL);
  if (FAILED(result)) { return 0; }
  barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  barrier.Transition.pResource = d3d12->texture;
  barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  barrier.Transition.StateBefore = d3d12->texture_state;
  barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
  if (d3d12->texture_state != D3D12_RESOURCE_STATE_COPY_DEST) {
    d3d12->command_list->lpVtbl->ResourceBarrier(d3d12->command_list, 1,
      &barrier);
  }
  source.pResource = d3d12->upload;
  source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  source.PlacedFootprint.Footprint.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  source.PlacedFootprint.Footprint.Width = (UINT) d3d12->width;
  source.PlacedFootprint.Footprint.Height = (UINT) d3d12->height;
  source.PlacedFootprint.Footprint.Depth = 1;
  source.PlacedFootprint.Footprint.RowPitch = d3d12->upload_pitch;
  destination.pResource = d3d12->texture;
  destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  destination.SubresourceIndex = 0;
  d3d12->command_list->lpVtbl->CopyTextureRegion(d3d12->command_list,
    &destination, 0, 0, 0, &source, NULL);
  barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
  barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
  d3d12->command_list->lpVtbl->ResourceBarrier(d3d12->command_list, 1,
    &barrier);
  d3d12->texture_state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

  index = d3d12->swapchain->lpVtbl->GetCurrentBackBufferIndex(
    d3d12->swapchain);
  barrier.Transition.pResource = d3d12->backbuffers[index];
  barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
  barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
  d3d12->command_list->lpVtbl->ResourceBarrier(d3d12->command_list, 1,
    &barrier);
  rtv = d3d12_cpu_handle(d3d12->rtv_heap);
  rtv.ptr += (SIZE_T) d3d12->rtv_size * index;
  d3d12->command_list->lpVtbl->OMSetRenderTargets(d3d12->command_list, 1,
    &rtv, FALSE, NULL);
  {
    D3D12_VIEWPORT viewport = { 0, 0, (float) d3d12->width,
      (float) d3d12->height, 0, 1 };
    D3D12_RECT scissor = { 0, 0, d3d12->width, d3d12->height };
    d3d12->command_list->lpVtbl->RSSetViewports(d3d12->command_list, 1,
      &viewport);
    d3d12->command_list->lpVtbl->RSSetScissorRects(d3d12->command_list, 1,
      &scissor);
  }
  d3d12->command_list->lpVtbl->SetGraphicsRootSignature(
    d3d12->command_list, d3d12->root_signature);
  d3d12->command_list->lpVtbl->SetPipelineState(d3d12->command_list,
    d3d12->pipeline);
  d3d12->command_list->lpVtbl->SetDescriptorHeaps(d3d12->command_list, 1,
    &d3d12->srv_heap);
  d3d12->command_list->lpVtbl->SetGraphicsRootDescriptorTable(
    d3d12->command_list, 0,
    d3d12_gpu_handle(d3d12->srv_heap));
  d3d12->command_list->lpVtbl->IASetPrimitiveTopology(
    d3d12->command_list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  d3d12->command_list->lpVtbl->DrawInstanced(d3d12->command_list, 3, 1, 0,
    0);
  barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
  barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
  d3d12->command_list->lpVtbl->ResourceBarrier(d3d12->command_list, 1,
    &barrier);
  result = d3d12->command_list->lpVtbl->Close(d3d12->command_list);
  if (FAILED(result)) { return 0; }
  d3d12->queue->lpVtbl->ExecuteCommandLists(d3d12->queue, 1,
    (ID3D12CommandList* const*) &d3d12->command_list);
  if (FAILED(d3d12->swapchain->lpVtbl->Present(d3d12->swapchain, 1, 0))) {
    return 0;
  }
  d3d12_wait(d3d12);
  d3d12->needs_present = 0;
  return 1;
}

static int d3d12_create_texture(ta_Backend *backend,
  const ta_TextureDesc *description, ta_TextureId *texture)
{
  TaD3D12 *d3d12 = backend->user;
  return d3d12->cpu.backend.vt->create_texture(&d3d12->cpu.backend,
    description, texture);
}

static void d3d12_destroy_texture(ta_Backend *backend, ta_TextureId texture) {
  TaD3D12 *d3d12 = backend->user;
  d3d12->cpu.backend.vt->destroy_texture(&d3d12->cpu.backend, texture);
}

static int d3d12_update_texture(ta_Backend *backend, ta_TextureId texture,
  const ta_TextureUpdate *update)
{
  TaD3D12 *d3d12 = backend->user;
  return d3d12->cpu.backend.vt->update_texture(&d3d12->cpu.backend, texture,
    update);
}

static void d3d12_invalidate(ta_Backend *backend, ta_Rect rect) {
  TaD3D12 *d3d12 = backend->user;
  d3d12->cpu.backend.vt->invalidate(&d3d12->cpu.backend, rect);
}

static int d3d12_init(ta_Backend *backend, const ta_SurfaceDesc *description) {
  (void) backend;
  (void) description;
  return 1;
}

static void d3d12_shutdown(ta_Backend *backend) { (void) backend; }

static int d3d12_backend_resize(ta_Backend *backend, int width, int height,
  float scale)
{
  (void) scale;
  return d3d12_resize(backend->user, width, height);
}

static ta_BackendVTable d3d12_functions = {
  TA_GPU_ABI_VERSION,
  "d3d12",
  d3d12_init,
  d3d12_shutdown,
  d3d12_backend_resize,
  d3d12_create_texture,
  d3d12_destroy_texture,
  d3d12_update_texture,
  d3d12_submit,
  d3d12_present,
  d3d12_invalidate
};

ta_D3D12Backend *ta_d3d12_create(void *hwnd, int width, int height,
  const ta_D3D12Config *config)
{
  TaD3D12 *d3d12 = ta_memory_calloc(1, sizeof(*d3d12));
  int tile_size = config && config->tile_size > 0 ? config->tile_size : 32;
  if (!d3d12) { return NULL; }
  d3d12->window = (HWND) hwnd;
  d3d12->width = width;
  d3d12->height = height;
  d3d12->tile_size = tile_size;
  if (!d3d12_create_cpu(d3d12, width, height)) { goto fail; }
  if (!d3d12_create_device(d3d12)) { goto fail; }
  d3d12->backend.vt = &d3d12_functions;
  d3d12->backend.user = d3d12;
  return (ta_D3D12Backend*) d3d12;
fail:
  ta_d3d12_destroy((ta_D3D12Backend*) d3d12);
  return NULL;
}

void ta_d3d12_destroy(ta_D3D12Backend *backend) {
  TaD3D12 *d3d12 = (TaD3D12*) backend;
  if (!d3d12) { return; }
  d3d12_wait(d3d12);
  d3d12_release_targets(d3d12);
  d3d12_release((IUnknown*) d3d12->srv_heap);
  d3d12_release((IUnknown*) d3d12->pipeline);
  d3d12_release((IUnknown*) d3d12->root_signature);
  d3d12_release((IUnknown*) d3d12->command_list);
  d3d12_release((IUnknown*) d3d12->allocator);
  d3d12_release((IUnknown*) d3d12->rtv_heap);
  d3d12_release((IUnknown*) d3d12->swapchain);
  d3d12_release((IUnknown*) d3d12->queue);
  d3d12_release((IUnknown*) d3d12->fence);
  d3d12_release((IUnknown*) d3d12->device);
  if (d3d12->fence_event) { CloseHandle(d3d12->fence_event); }
  d3d12_destroy_cpu(d3d12);
  ta_memory_free(d3d12);
}

ta_Backend *ta_d3d12_backend(ta_D3D12Backend *backend) {
  TaD3D12 *d3d12 = (TaD3D12*) backend;
  return d3d12 ? &d3d12->backend : NULL;
}

int ta_d3d12_resize(ta_D3D12Backend *backend, int width, int height) {
  return d3d12_resize((TaD3D12*) backend, width, height);
}

int ta_d3d12_present(ta_D3D12Backend *backend) {
  TaD3D12 *d3d12 = (TaD3D12*) backend;
  return d3d12 ? d3d12_present(&d3d12->backend) : 0;
}
