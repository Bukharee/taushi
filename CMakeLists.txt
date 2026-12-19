cmake_minimum_required(VERSION 3.20)
project(taushi VERSION 0.1.0 LANGUAGES C)

if(APPLE)
  enable_language(OBJC)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(TAUSHI_BUILD_TESTS "Build the test suite" ON)
option(TAUSHI_BUILD_DEMOS "Build available demos" ON)
option(TAUSHI_BUILD_EXAMPLES "Build examples" ON)
option(TAUSHI_WERROR "Treat compiler warnings as errors" ON)
option(TAUSHI_ENABLE_CORETEXT "Build the optional macOS Core Text backend" ${APPLE})
option(TAUSHI_ENABLE_HARFBUZZ "Build the optional HarfBuzz + FreeType backend" ON)

function(taushi_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4)
    if(TAUSHI_WERROR)
      target_compile_options(${target} PRIVATE /WX)
    endif()
  else()
    target_compile_options(${target} PRIVATE
      $<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra;-Wpedantic>
      $<$<COMPILE_LANGUAGE:OBJC>:-Wall;-Wextra>)
    if(TAUSHI_WERROR)
      target_compile_options(${target} PRIVATE -Werror)
    endif()
  endif()
endfunction()

function(taushi_target target)
  set(_taushi_build_includes)
  foreach(_dir IN LISTS ARGN)
    list(APPEND _taushi_build_includes
      "$<BUILD_INTERFACE:${_dir}>")
  endforeach()
  target_include_directories(${target} PUBLIC
    ${_taushi_build_includes}
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/taushi>)
  taushi_warnings(${target})
endfunction()

function(taushi_export_name target export_name)
  set_target_properties(${target} PROPERTIES EXPORT_NAME ${export_name})
  add_library(taushi::${export_name} ALIAS ${target})
endfunction()

#-----------------------------------------------------------------------------
# core
#-----------------------------------------------------------------------------

add_library(taushi_core STATIC
  src/core/taushi.c
  src/core/taushi_accessibility.c
  src/core/taushi_flex.c
  src/core/taushi_grid.c
  src/core/taushi_memory.c
  src/core/taushi_cache.c
  src/core/taushi_utf8.c
  src/core/taushi_snap.c)
taushi_target(taushi_core ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
taushi_export_name(taushi_core core)

#-----------------------------------------------------------------------------
# painter and CPU reference backend
#-----------------------------------------------------------------------------

add_library(taushi_painter STATIC
  src/painter/taushi_gpu.c
  src/painter/taushi_codec.c)
taushi_target(taushi_painter
  ${CMAKE_CURRENT_SOURCE_DIR}/src/painter
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
target_link_libraries(taushi_painter PUBLIC taushi_core)
taushi_export_name(taushi_painter painter)

add_library(taushi_cpu STATIC src/backend/cpu/taushi_cpu.c)
taushi_target(taushi_cpu
  ${CMAKE_CURRENT_SOURCE_DIR}/src/backend/cpu
  ${CMAKE_CURRENT_SOURCE_DIR}/src/painter
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
target_link_libraries(taushi_cpu PUBLIC taushi_core taushi_painter)
taushi_export_name(taushi_cpu cpu)

#-----------------------------------------------------------------------------
# portable text
#-----------------------------------------------------------------------------

add_library(taushi_text STATIC
  src/text/taushi_text.c
  src/text/taushi_glyph_cache.c
  src/text/taushi_atlas.c)
taushi_target(taushi_text
  ${CMAKE_CURRENT_SOURCE_DIR}/src/text
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
target_link_libraries(taushi_text PUBLIC taushi_core)
taushi_export_name(taushi_text text)

add_library(taushi_text_ui STATIC src/text/taushi_text_ui.c)
taushi_target(taushi_text_ui
  ${CMAKE_CURRENT_SOURCE_DIR}/src/text
  ${CMAKE_CURRENT_SOURCE_DIR}/src/painter
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
target_link_libraries(taushi_text_ui PUBLIC taushi_core taushi_text taushi_painter)
taushi_export_name(taushi_text_ui text_ui)

add_library(taushi_effects STATIC src/effects/taushi_effects_atlas.c)
taushi_target(taushi_effects
  ${CMAKE_CURRENT_SOURCE_DIR}/src/effects
  ${CMAKE_CURRENT_SOURCE_DIR}/src/text
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
target_link_libraries(taushi_effects PUBLIC taushi_core taushi_text)
taushi_export_name(taushi_effects effects)

if(UNIX AND NOT APPLE)
  target_link_libraries(taushi_text PUBLIC m)
  target_link_libraries(taushi_cpu PUBLIC m)
endif()

#-----------------------------------------------------------------------------
# themed components
#-----------------------------------------------------------------------------

add_library(taushi_components STATIC
  src/components/taushi_theme.c
  src/components/taushi_ui.c
  src/components/taushi_layout.c
  src/components/taushi_button.c
  src/components/taushi_input.c
  src/components/taushi_nav.c
  src/components/taushi_select.c
  src/components/taushi_menu.c
  src/components/taushi_tooltip.c
  src/components/taushi_modal.c
  src/components/taushi_scrollbar.c
  src/components/taushi_splitter.c
  src/components/taushi_tiling.c
  src/components/taushi_toast.c)
taushi_target(taushi_components
  ${CMAKE_CURRENT_SOURCE_DIR}/src/components
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
target_link_libraries(taushi_components PUBLIC taushi_core)
if(UNIX AND NOT APPLE)
  target_link_libraries(taushi_components PUBLIC m)
endif()
taushi_export_name(taushi_components components)

#-----------------------------------------------------------------------------
# optional platform backends
#-----------------------------------------------------------------------------

if(APPLE)
  find_library(TAUSHI_COCOA_FRAMEWORK Cocoa REQUIRED)
  find_library(TAUSHI_METAL_FRAMEWORK Metal REQUIRED)
  find_library(TAUSHI_QUARTZCORE_FRAMEWORK QuartzCore REQUIRED)
  find_library(TAUSHI_CORETEXT_FRAMEWORK CoreText REQUIRED)
  find_library(TAUSHI_COREGRAPHICS_FRAMEWORK CoreGraphics REQUIRED)

  add_library(taushi_metal STATIC src/backend/metal/taushi_metal.m)
  taushi_target(taushi_metal
    ${CMAKE_CURRENT_SOURCE_DIR}/src/backend/metal
    ${CMAKE_CURRENT_SOURCE_DIR}/src/painter
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
  target_link_libraries(taushi_metal PUBLIC taushi_core taushi_painter)
  target_link_libraries(taushi_metal PRIVATE
    ${TAUSHI_METAL_FRAMEWORK}
    ${TAUSHI_QUARTZCORE_FRAMEWORK}
    ${TAUSHI_COCOA_FRAMEWORK})
  target_compile_options(taushi_metal PRIVATE -fobjc-arc -fmodules)
  taushi_export_name(taushi_metal metal)

  add_library(taushi_spellcheck_macos STATIC
    src/platform/macos/taushi_spellcheck_macos.m)
  taushi_target(taushi_spellcheck_macos
    ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/macos
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
  target_link_libraries(taushi_spellcheck_macos PUBLIC taushi_core)
  target_link_libraries(taushi_spellcheck_macos PRIVATE
    ${TAUSHI_COCOA_FRAMEWORK})
  target_compile_options(taushi_spellcheck_macos PRIVATE -fobjc-arc -fmodules)
  taushi_export_name(taushi_spellcheck_macos spellcheck_macos)

  add_library(taushi_macos_accessibility STATIC
    src/platform/macos/taushi_accessibility.m)
  taushi_target(taushi_macos_accessibility
    ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/macos
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
  target_link_libraries(taushi_macos_accessibility PUBLIC taushi_core)
  target_link_libraries(taushi_macos_accessibility PRIVATE
    ${TAUSHI_COCOA_FRAMEWORK})
  target_compile_options(taushi_macos_accessibility PRIVATE
    -fobjc-arc -fmodules)
  taushi_export_name(taushi_macos_accessibility macos_accessibility)

  if(TAUSHI_ENABLE_CORETEXT)
    add_library(taushi_text_coretext STATIC
      src/text/coretext/taushi_text_coretext.m)
    taushi_target(taushi_text_coretext
      ${CMAKE_CURRENT_SOURCE_DIR}/src/text/coretext
      ${CMAKE_CURRENT_SOURCE_DIR}/src/text
      ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
    target_link_libraries(taushi_text_coretext PUBLIC taushi_core taushi_text)
    target_link_libraries(taushi_text_coretext PRIVATE
      ${TAUSHI_CORETEXT_FRAMEWORK}
      ${TAUSHI_COREGRAPHICS_FRAMEWORK}
      ${TAUSHI_COCOA_FRAMEWORK})
    target_compile_options(taushi_text_coretext PRIVATE
      -fobjc-arc -fmodules)
    taushi_export_name(taushi_text_coretext text_coretext)
  endif()
endif()

if(WIN32)
  add_library(taushi_d3d12 STATIC src/backend/d3d12/taushi_d3d12.c)
  taushi_target(taushi_d3d12
    ${CMAKE_CURRENT_SOURCE_DIR}/src/backend/d3d12
    ${CMAKE_CURRENT_SOURCE_DIR}/src/backend/cpu
    ${CMAKE_CURRENT_SOURCE_DIR}/src/painter
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
  target_link_libraries(taushi_d3d12 PUBLIC
    taushi_cpu taushi_painter taushi_core)
  target_link_libraries(taushi_d3d12 PRIVATE d3d12 dxgi d3dcompiler)
  taushi_export_name(taushi_d3d12 d3d12)
endif()

if(TAUSHI_ENABLE_HARFBUZZ)
  find_path(TAUSHI_HARFBUZZ_INCLUDE_DIR hb.h PATH_SUFFIXES harfbuzz)
  find_library(TAUSHI_HARFBUZZ_LIBRARY NAMES harfbuzz)
  find_package(Freetype QUIET)

  if(TAUSHI_HARFBUZZ_INCLUDE_DIR AND TAUSHI_HARFBUZZ_LIBRARY AND Freetype_FOUND)
    add_library(taushi_text_harfbuzz STATIC
      src/text/harfbuzz/taushi_text_harfbuzz.c)
    taushi_target(taushi_text_harfbuzz
      ${CMAKE_CURRENT_SOURCE_DIR}/src/text/harfbuzz
      ${CMAKE_CURRENT_SOURCE_DIR}/src/text
      ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
    target_include_directories(taushi_text_harfbuzz PRIVATE
      ${TAUSHI_HARFBUZZ_INCLUDE_DIR})
    target_link_libraries(taushi_text_harfbuzz PUBLIC
      taushi_core taushi_text)
    if(TARGET Freetype::Freetype)
      target_link_libraries(taushi_text_harfbuzz PRIVATE
        ${TAUSHI_HARFBUZZ_LIBRARY} Freetype::Freetype)
    else()
      target_include_directories(taushi_text_harfbuzz PRIVATE
        ${FREETYPE_INCLUDE_DIRS})
      target_link_libraries(taushi_text_harfbuzz PRIVATE
        ${TAUSHI_HARFBUZZ_LIBRARY} ${FREETYPE_LIBRARIES})
    endif()
    taushi_export_name(taushi_text_harfbuzz text_harfbuzz)
  else()
    message(STATUS
      "taushi: HarfBuzz/FreeType not found; portable composition backend disabled")
  endif()
endif()

#-----------------------------------------------------------------------------
# tests
#-----------------------------------------------------------------------------

if(TAUSHI_BUILD_TESTS)
  enable_testing()

  function(taushi_test target)
    add_executable(${target} ${ARGN})
    taushi_warnings(${target})
    # Tests are meaningful only with assertions enabled. CMake's Release
    # configuration defines NDEBUG, so undo it for test targets.
    if(MSVC)
      target_compile_options(${target} PRIVATE /UNDEBUG)
    else()
      target_compile_options(${target} PRIVATE -UNDEBUG)
    endif()
  endfunction()

  taushi_test(memory_test test/memory_test.c)
  target_link_libraries(memory_test PRIVATE taushi_core)
  add_test(NAME memory_test COMMAND memory_test)

  taushi_test(context_test test/context_test.c)
  target_link_libraries(context_test PRIVATE taushi_core)
  add_test(NAME context_test COMMAND context_test)

  taushi_test(popup_test test/popup_test.c)
  target_link_libraries(popup_test PRIVATE taushi_core)
  add_test(NAME popup_test COMMAND popup_test)

  taushi_test(composition_test test/composition_test.c)
  target_link_libraries(composition_test PRIVATE taushi_core)
  add_test(NAME composition_test COMMAND composition_test)

  taushi_test(flex_test test/flex_test.c)
  target_link_libraries(flex_test PRIVATE taushi_core)
  add_test(NAME flex_test COMMAND flex_test)

  taushi_test(grid_test test/grid_test.c)
  target_link_libraries(grid_test PRIVATE taushi_core)
  add_test(NAME grid_test COMMAND grid_test)

  taushi_test(input_test test/input_test.c)
  target_link_libraries(input_test PRIVATE taushi_core)
  add_test(NAME input_test COMMAND input_test)

  taushi_test(snap_ui_test test/test_snap_ui.c)
  target_link_libraries(snap_ui_test PRIVATE taushi_core)
  add_test(NAME snap_ui_test COMMAND snap_ui_test)

  taushi_test(textbox_test test/textbox_test.c)
  target_link_libraries(textbox_test PRIVATE taushi_core)
  add_test(NAME textbox_test COMMAND textbox_test)

  taushi_test(texteditor_test test/texteditor_test.c)
  target_link_libraries(texteditor_test PRIVATE taushi_core)
  add_test(NAME texteditor_test COMMAND texteditor_test)

  taushi_test(spellcheck_test test/spellcheck_test.c)
  target_link_libraries(spellcheck_test PRIVATE taushi_core)
  add_test(NAME spellcheck_test COMMAND spellcheck_test)

  taushi_test(accessibility_test test/accessibility_test.c)
  target_link_libraries(accessibility_test PRIVATE taushi_components)
  add_test(NAME accessibility_test COMMAND accessibility_test)

  taushi_test(frame_scheduling_test test/frame_scheduling_test.c)
  target_link_libraries(frame_scheduling_test PRIVATE taushi_components)
  add_test(NAME frame_scheduling_test COMMAND frame_scheduling_test)

  taushi_test(cache_test test/cache_test.c)
  target_link_libraries(cache_test PRIVATE taushi_core)
  add_test(NAME cache_test COMMAND cache_test)

  taushi_test(tile_bins_test test/tile_bins_test.c)
  target_link_libraries(tile_bins_test PRIVATE taushi_core)
  add_test(NAME tile_bins_test COMMAND tile_bins_test)

  taushi_test(cache_render_test test/cache_render_test.c)
  target_link_libraries(cache_render_test PRIVATE taushi_cpu)
  add_test(NAME cache_render_test COMMAND cache_render_test)

  taushi_test(cpu_texture_filter_test test/cpu_texture_filter_test.c)
  target_link_libraries(cpu_texture_filter_test PRIVATE taushi_cpu)
  add_test(NAME cpu_texture_filter_test COMMAND cpu_texture_filter_test)

  taushi_test(cpu_paint_test test/cpu_paint_test.c)
  target_link_libraries(cpu_paint_test PRIVATE taushi_cpu)
  add_test(NAME cpu_paint_test COMMAND cpu_paint_test)

  taushi_test(clip_test test/clip_test.c)
  target_link_libraries(clip_test PRIVATE taushi_cpu taushi_components)
  add_test(NAME clip_test COMMAND clip_test)

  taushi_test(cache_fuzz_test test/cache_fuzz_test.c)
  target_link_libraries(cache_fuzz_test PRIVATE taushi_cpu)
  add_test(NAME cache_fuzz_test COMMAND cache_fuzz_test 1 300)

  taushi_test(composition_fuzz_test test/composition_fuzz_test.c)
  target_link_libraries(composition_fuzz_test PRIVATE taushi_cpu)
  add_test(NAME composition_fuzz_test COMMAND composition_fuzz_test)

  taushi_test(gpu_test test/gpu_test.c)
  target_link_libraries(gpu_test PRIVATE taushi_painter)
  add_test(NAME gpu_test COMMAND gpu_test)

  taushi_test(command_codec_test test/command_codec_test.c)
  target_link_libraries(command_codec_test PRIVATE taushi_painter)
  add_test(NAME command_codec_test COMMAND command_codec_test)

  taushi_test(components_test test/components_test.c)
  target_link_libraries(components_test PRIVATE taushi_components)
  add_test(NAME components_test COMMAND components_test)

  taushi_test(tiling_test test/test_tiling.c)
  target_link_libraries(tiling_test PRIVATE taushi_components)
  add_test(NAME tiling_test COMMAND tiling_test)

  taushi_test(utf8_test test/utf8_test.c)
  target_link_libraries(utf8_test PRIVATE taushi_core)
  add_test(NAME utf8_test COMMAND utf8_test)

  taushi_test(text_layout_test test/text_layout_test.c)
  target_link_libraries(text_layout_test PRIVATE taushi_text)
  add_test(NAME text_layout_test COMMAND text_layout_test)

  taushi_test(glyph_cache_test test/glyph_cache_test.c)
  target_link_libraries(glyph_cache_test PRIVATE taushi_text)
  add_test(NAME glyph_cache_test COMMAND glyph_cache_test)

  taushi_test(glyph_cache_eviction_test test/glyph_cache_eviction_test.c)
  target_link_libraries(glyph_cache_eviction_test PRIVATE taushi_text)
  add_test(NAME glyph_cache_eviction_test COMMAND glyph_cache_eviction_test)

  taushi_test(text_ui_mock_test test/text_ui_mock_test.c)
  target_link_libraries(text_ui_mock_test PRIVATE taushi_cpu taushi_text_ui)
  add_test(NAME text_ui_mock_test COMMAND text_ui_mock_test)

  taushi_test(skyline_test test/skyline_test.c)
  target_link_libraries(skyline_test PRIVATE taushi_text)
  add_test(NAME skyline_test COMMAND skyline_test)

  taushi_test(effects_atlas_test test/effects_atlas_test.c)
  target_link_libraries(effects_atlas_test PRIVATE taushi_effects)
  add_test(NAME effects_atlas_test COMMAND effects_atlas_test)

  if(TARGET taushi_text_harfbuzz)
    taushi_test(harfbuzz_text_test test/harfbuzz_text_test.c)
    target_link_libraries(harfbuzz_text_test PRIVATE
      taushi_text_harfbuzz)
    add_test(NAME harfbuzz_text_test COMMAND harfbuzz_text_test)

    taushi_test(text_engine_harfbuzz_test test/text_engine_harfbuzz_test.c)
    target_link_libraries(text_engine_harfbuzz_test PRIVATE
      taushi_text_harfbuzz)
    add_test(NAME text_engine_harfbuzz_test COMMAND text_engine_harfbuzz_test)

    taushi_test(text_ui_test test/text_ui_test.c)
    target_link_libraries(text_ui_test PRIVATE
      taushi_cpu taushi_text_ui taushi_text_harfbuzz)
    add_test(NAME text_ui_test COMMAND text_ui_test)
  endif()

  if(APPLE)
    taushi_test(sf_icons_test test/sf_icons_test.m demo/macos/sf_icons.m)
    target_include_directories(sf_icons_test PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/demo/macos)
    target_compile_options(sf_icons_test PRIVATE -fobjc-arc -fmodules)
    target_link_libraries(sf_icons_test PRIVATE
      taushi_core taushi_cpu
      ${TAUSHI_COCOA_FRAMEWORK}
      ${TAUSHI_COREGRAPHICS_FRAMEWORK})
    add_test(NAME sf_icons_test COMMAND sf_icons_test)

    taushi_test(macos_accessibility_test
      test/macos_accessibility_test.m)
    target_compile_options(macos_accessibility_test PRIVATE
      -fobjc-arc -fmodules)
    target_link_libraries(macos_accessibility_test PRIVATE
      taushi_macos_accessibility
      ${TAUSHI_COCOA_FRAMEWORK})
    add_test(NAME macos_accessibility_test COMMAND macos_accessibility_test)

    if(TARGET taushi_metal)
      taushi_test(metal_cache_test test/metal_cache_test.m)
      target_include_directories(metal_cache_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/backend/metal)
      target_compile_options(metal_cache_test PRIVATE -fobjc-arc -fmodules)
      target_link_libraries(metal_cache_test PRIVATE
        taushi_metal
        ${TAUSHI_COCOA_FRAMEWORK}
        ${TAUSHI_METAL_FRAMEWORK}
        ${TAUSHI_QUARTZCORE_FRAMEWORK})
      add_test(NAME metal_cache_test COMMAND metal_cache_test)

      taushi_test(metal_compute_test test/metal_compute_test.m)
      target_include_directories(metal_compute_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/backend/metal)
      target_compile_options(metal_compute_test PRIVATE -fobjc-arc -fmodules)
      target_link_libraries(metal_compute_test PRIVATE
        taushi_metal
        ${TAUSHI_COCOA_FRAMEWORK}
        ${TAUSHI_METAL_FRAMEWORK}
        ${TAUSHI_QUARTZCORE_FRAMEWORK})
      add_test(NAME metal_compute_test COMMAND metal_compute_test)
    endif()
  endif()

  if(TARGET taushi_text_coretext)
    taushi_test(coretext_text_test test/coretext_text_test.m)
    target_compile_options(coretext_text_test PRIVATE -fobjc-arc -fmodules)
    target_link_libraries(coretext_text_test PRIVATE
      taushi_text_coretext
      ${TAUSHI_CORETEXT_FRAMEWORK}
      ${TAUSHI_COREGRAPHICS_FRAMEWORK}
      ${TAUSHI_COCOA_FRAMEWORK})
    add_test(NAME coretext_text_test COMMAND coretext_text_test)

    taushi_test(text_ui_coretext_test test/text_ui_coretext_test.m)
    target_compile_options(text_ui_coretext_test PRIVATE -fobjc-arc -fmodules)
    target_link_libraries(text_ui_coretext_test PRIVATE
      taushi_cpu taushi_text_ui taushi_text_coretext
      ${TAUSHI_CORETEXT_FRAMEWORK}
      ${TAUSHI_COREGRAPHICS_FRAMEWORK}
      ${TAUSHI_COCOA_FRAMEWORK})
    add_test(NAME text_ui_coretext_test COMMAND text_ui_coretext_test)
  endif()
endif()

#-----------------------------------------------------------------------------
# demos
#-----------------------------------------------------------------------------

if(TAUSHI_BUILD_DEMOS)
  add_executable(taushi-paint-bench bench/paint_bench.c)
  target_link_libraries(taushi-paint-bench PRIVATE taushi_cpu)
  taushi_warnings(taushi-paint-bench)

  add_executable(taushi-tile-bench bench/tile_bench.c)
  target_link_libraries(taushi-tile-bench PRIVATE taushi_cpu)
  taushi_warnings(taushi-tile-bench)

  if(APPLE AND TARGET taushi_metal)
    add_executable(taushi-metal-paint-bench bench/metal_paint_bench.m)
    target_compile_options(taushi-metal-paint-bench PRIVATE
      -fobjc-arc -fmodules)
    target_link_libraries(taushi-metal-paint-bench PRIVATE
      taushi_metal
      ${TAUSHI_COCOA_FRAMEWORK}
      ${TAUSHI_METAL_FRAMEWORK}
      ${TAUSHI_QUARTZCORE_FRAMEWORK})
    taushi_warnings(taushi-metal-paint-bench)
  endif()

  if(APPLE AND TARGET taushi_metal AND TARGET taushi_text_coretext)
    add_executable(taushi-metal-demo
      demo/macos/main.m
      demo/macos/editor_ui.c
      demo/macos/sf_icons.m)
    target_include_directories(taushi-metal-demo PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/demo
      ${CMAKE_CURRENT_SOURCE_DIR}/demo/macos
      ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/macos)
    target_link_libraries(taushi-metal-demo PRIVATE
      taushi_components
      taushi_macos_accessibility
      taushi_text_ui
      taushi_text_coretext
      taushi_spellcheck_macos
      taushi_metal
      ${TAUSHI_COCOA_FRAMEWORK}
      ${TAUSHI_METAL_FRAMEWORK}
      ${TAUSHI_QUARTZCORE_FRAMEWORK}
      ${TAUSHI_CORETEXT_FRAMEWORK}
      ${TAUSHI_COREGRAPHICS_FRAMEWORK})
    target_compile_options(taushi-metal-demo PRIVATE -fobjc-arc -fmodules)
    taushi_warnings(taushi-metal-demo)

    find_library(TAUSHI_UNIFORMTYPEIDENTIFIERS_FRAMEWORK
      UniformTypeIdentifiers REQUIRED)
    add_executable(whatsapp-splitter
      tools/whatsapp_splitter/main.m
      tools/whatsapp_splitter/splitter_ui.c
      tools/whatsapp_splitter/media.c
      demo/macos/sf_icons.m)
    target_include_directories(whatsapp-splitter PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/tools/whatsapp_splitter
      ${CMAKE_CURRENT_SOURCE_DIR}/demo/macos)
    target_link_libraries(whatsapp-splitter PRIVATE
      taushi_components
      taushi_text_ui
      taushi_text_coretext
      taushi_metal
      ${TAUSHI_COCOA_FRAMEWORK}
      ${TAUSHI_METAL_FRAMEWORK}
      ${TAUSHI_QUARTZCORE_FRAMEWORK}
      ${TAUSHI_CORETEXT_FRAMEWORK}
      ${TAUSHI_COREGRAPHICS_FRAMEWORK}
      ${TAUSHI_UNIFORMTYPEIDENTIFIERS_FRAMEWORK})
    target_compile_options(whatsapp-splitter PRIVATE -fobjc-arc -fmodules)
    taushi_warnings(whatsapp-splitter)
  endif()

  find_package(SDL2 QUIET)
  if(SDL2_FOUND)
    add_executable(taushi-demo demo/main.c demo/text_service.c)
    target_include_directories(taushi-demo PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/demo)
    target_link_libraries(taushi-demo PRIVATE taushi_cpu)
    if(TARGET SDL2::SDL2)
      target_link_libraries(taushi-demo PRIVATE SDL2::SDL2)
    else()
      target_include_directories(taushi-demo PRIVATE ${SDL2_INCLUDE_DIRS})
      target_link_libraries(taushi-demo PRIVATE ${SDL2_LIBRARIES})
    endif()
    taushi_warnings(taushi-demo)
  endif()
endif()

#-----------------------------------------------------------------------------
# examples
#-----------------------------------------------------------------------------

if(TAUSHI_BUILD_EXAMPLES AND TARGET taushi_text_coretext)
  add_executable(taushi-headless-text examples/headless_text.m)
  target_link_libraries(taushi-headless-text PRIVATE
    taushi_cpu
    taushi_text_ui
    taushi_text_coretext
    ${TAUSHI_COCOA_FRAMEWORK}
    ${TAUSHI_CORETEXT_FRAMEWORK}
    ${TAUSHI_COREGRAPHICS_FRAMEWORK})
  target_compile_options(taushi-headless-text PRIVATE -fobjc-arc -fmodules)
  taushi_warnings(taushi-headless-text)
endif()

#-----------------------------------------------------------------------------
# install
#-----------------------------------------------------------------------------

set(TAUSHI_INSTALL_TARGETS
  taushi_core
  taushi_painter
  taushi_cpu
  taushi_text
  taushi_text_ui
  taushi_effects
  taushi_components)

if(TARGET taushi_metal)
  list(APPEND TAUSHI_INSTALL_TARGETS taushi_metal)
endif()
if(TARGET taushi_d3d12)
  list(APPEND TAUSHI_INSTALL_TARGETS taushi_d3d12)
endif()
if(TARGET taushi_spellcheck_macos)
  list(APPEND TAUSHI_INSTALL_TARGETS taushi_spellcheck_macos)
endif()
if(TARGET taushi_macos_accessibility)
  list(APPEND TAUSHI_INSTALL_TARGETS taushi_macos_accessibility)
endif()
if(TARGET taushi_text_coretext)
  list(APPEND TAUSHI_INSTALL_TARGETS taushi_text_coretext)
endif()

install(TARGETS ${TAUSHI_INSTALL_TARGETS}
  EXPORT taushiTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/taushi)

install(FILES
  src/core/taushi.h
  src/core/taushi_types.h
  src/core/taushi_display.h
  src/core/taushi_memory.h
  src/core/taushi_cache.h
  src/core/taushi_utf8.h
  src/painter/taushi_gpu.h
  src/painter/taushi_codec.h
  src/backend/cpu/taushi_cpu.h
  src/text/taushi_text.h
  src/text/taushi_text_backend.h
  src/text/taushi_atlas.h
  src/text/taushi_glyph_cache.h
  src/text/taushi_text_ui.h
  src/effects/taushi_effects_atlas.h
  src/components/taushi_theme.h
  src/components/taushi_ui.h
  src/components/taushi_tiling.h
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/taushi)

if(TARGET taushi_metal)
  install(FILES src/backend/metal/taushi_metal.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/taushi)
endif()
if(TARGET taushi_d3d12)
  install(FILES src/backend/d3d12/taushi_d3d12.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/taushi)
endif()
if(TARGET taushi_spellcheck_macos)
  install(FILES src/platform/macos/taushi_spellcheck_macos.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/taushi)
endif()
if(TARGET taushi_macos_accessibility)
  install(FILES src/platform/macos/taushi_accessibility.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/taushi)
endif()
if(TARGET taushi_text_coretext)
  install(FILES src/text/coretext/taushi_text_coretext.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/taushi)
endif()

configure_package_config_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/cmake/taushiConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/taushiConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/taushi)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/taushiConfigVersion.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)
install(EXPORT taushiTargets
  FILE taushiTargets.cmake
  NAMESPACE taushi::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/taushi)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/taushiConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/taushiConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/taushi)
