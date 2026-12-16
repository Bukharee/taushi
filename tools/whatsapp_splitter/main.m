/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <dispatch/dispatch.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "taushi.h"
#include "taushi_glyph_cache.h"
#include "taushi_metal.h"
#include "taushi_text.h"
#include "taushi_text_coretext.h"
#include "taushi_text_ui.h"
#include "taushi_theme.h"
#include "taushi_ui.h"
#include "sf_icons.h"
#include "media.h"
#include "splitter_ui.h"

#define WINDOW_WIDTH 760
#define WINDOW_HEIGHT 660

typedef struct {
  ta_TextUi *ui;
} AppFont;

static _Alignas(16) unsigned char context_memory[4 * 1024 * 1024];
static _Alignas(16) unsigned char text_memory[32 * 1024 * 1024];
static ta_MemoryArena context_arena;
static ta_MemoryArena text_arena;
static ta_Context *ctx;
static ta_MetalBackend *metal;
static ta_Backend *backend;
static ta_TextBackend *text_backend;
static ta_TextEngine *text_engine;
static ta_GlyphCache *text_glyphs;
static ta_FontFaceId text_face_ui;
static ta_FontFaceId text_face_mono;
static AppFont font_body;
static AppFont font_small;
static AppFont font_label;
static AppFont font_caption;
static AppFont font_tab;
static AppFont font_title;
static AppFont font_mono;
static SfIcons *icons;
static ta_Ui ui;
static ta_UiTheme theme;
static ta_TextService text_service;
static float text_scale;
static NSTimer *timer;
static int view_width = WINDOW_WIDTH;
static int view_height = WINDOW_HEIGHT;
static NSView *g_view;
static int needs_present;
static int rendering_frame;
static int idle_streak;
static SplitterState app_state;

/* One job at a time; the background queue reads this snapshot while the UI
** stays on the main thread. */
static char job_input_path[SPLITTER_PATH_CAPACITY];
static char job_output_dir[SPLITTER_PATH_CAPACITY];
static double job_source_seconds;
static SplitterLimits job_limits;
static char startup_video_path[SPLITTER_PATH_CAPACITY];
static int startup_autostart;

static void render_frame(void);
static void start_animation_timer(void);
static void request_repaint(void);

/*============================================================================
** text and fonts
**============================================================================*/

static AppFont *font_for(ta_Font font) {
  if (font == &font_small) { return &font_small; }
  if (font == &font_label) { return &font_label; }
  if (font == &font_caption) { return &font_caption; }
  if (font == &font_tab) { return &font_tab; }
  if (font == &font_title) { return &font_title; }
  if (font == &font_mono) { return &font_mono; }
  return &font_body;
}

static int app_text_width(ta_Font font, const char *str, int len) {
  AppFont *f = font_for(font);
  return f->ui ? ta_text_ui_width(f->ui, str, len) : 0;
}

static int app_text_height(ta_Font font) {
  AppFont *f = font_for(font);
  return f->ui ? ta_text_ui_height(f->ui) : 0;
}

static void clipboard_set(void *user, const char *text, int len) {
  NSString *string;
  NSPasteboard *pasteboard;
  (void) user;
  if (len <= 0) { return; }
  string = [[NSString alloc] initWithBytes:text length:(NSUInteger) len
    encoding:NSUTF8StringEncoding];
  if (!string) { return; }
  pasteboard = [NSPasteboard generalPasteboard];
  [pasteboard clearContents];
  [pasteboard setString:string forType:NSPasteboardTypeString];
}

static int clipboard_get(void *user, char *out, int capacity) {
  NSPasteboard *pasteboard;
  NSString *string;
  NSData *data;
  const unsigned char *bytes;
  NSUInteger len;
  (void) user;
  if (capacity <= 0) { return 0; }
  pasteboard = [NSPasteboard generalPasteboard];
  string = [pasteboard stringForType:NSPasteboardTypeString];
  if (!string) { return 0; }
  data = [string dataUsingEncoding:NSUTF8StringEncoding];
  if (!data) { return 0; }
  bytes = (const unsigned char *) data.bytes;
  len = data.length;
  if (len > (NSUInteger) capacity - 1) {
    len = (NSUInteger) capacity - 1;
    while (len > 0 && len < data.length &&
        (bytes[len] & 0xc0u) == 0x80u) {
      len--;
    }
  }
  memcpy(out, bytes, (size_t) len);
  out[len] = '\0';
  return (int) len;
}

static int app_draw_text(void *user, ta_Context *context, ta_Font font,
  const char *str, int len, ta_Vec2 pos, ta_Color color, ta_Rect bounds)
{
  AppFont *f = font_for(font);
  ta_TextService *service = f->ui ? ta_text_ui_service(f->ui) : NULL;
  (void) user;
  if (!service || !service->draw_text) { return 0; }
  return service->draw_text(service->user, context, font, str, len, pos,
    color, bounds);
}

static float view_scale(NSView *view) {
  CGFloat scale = view.window ? view.window.backingScaleFactor : 1.0;
  return scale < 1.0 ? 1.0f : (float) scale;
}

static void destroy_app_font(AppFont *font) {
  if (font && font->ui) {
    ta_text_ui_destroy(font->ui);
    font->ui = NULL;
  }
}

static int create_app_font(AppFont *font, ta_FontFaceId face, float size,
  float scale)
{
  ta_TextUiConfig config;
  destroy_app_font(font);
  memset(&config, 0, sizeof(config));
  config.backend = backend;
  config.engine = text_engine;
  config.glyphs = text_glyphs;
  config.face = face;
  config.size = size;
  config.scale = scale;
  config.page_capacity = 8;
  font->ui = ta_text_ui_create(&text_arena, &config);
  if (!font->ui) { return 0; }
  return ta_text_ui_prewarm_ascii(font->ui);
}

static int create_text_ui(void) {
  float scale;
  ta_UiFonts fonts;
  if (!backend || !g_view || !text_engine || !text_glyphs ||
      text_face_ui == TA_FONT_FACE_NONE) {
    return 0;
  }
  scale = view_scale(g_view);
  if (icons) {
    sf_icons_destroy(icons);
    icons = NULL;
  }
  icons = sf_icons_create(backend, scale);
  if (!icons) { return 0; }
  if (!create_app_font(&font_body, text_face_ui, 13.0f, scale) ||
      !create_app_font(&font_small, text_face_ui, 11.0f, scale) ||
      !create_app_font(&font_label, text_face_ui, 11.0f, scale) ||
      !create_app_font(&font_caption, text_face_ui, 10.0f, scale) ||
      !create_app_font(&font_tab, text_face_ui, 13.0f, scale) ||
      !create_app_font(&font_title, text_face_ui, 22.0f, scale) ||
      !create_app_font(&font_mono, text_face_mono, 11.0f, scale)) {
    return 0;
  }
  text_scale = scale;
  fonts.body = &font_body;
  fonts.small = &font_small;
  fonts.label = &font_label;
  fonts.title = &font_title;
  fonts.mono = &font_mono;
  fonts.caption = &font_caption;
  fonts.tab = &font_tab;
  ta_ui_init(&ui, &theme, fonts, splitter_ui_icon_callback, icons);
  if (ctx) {
    text_service.user = NULL;
    text_service.draw_text = app_draw_text;
    text_service.draw_icon = NULL;
    ctx->text = &text_service;
    ctx->style->font = &font_body;
  }
  return 1;
}

static int create_text_stack(void) {
  ta_TextEngineConfig engine_config;
  ta_GlyphCacheConfig glyph_config;
  ta_FontDesc font_desc;

  if (!ta_arena_init(&text_arena, text_memory, sizeof(text_memory))) {
    return 0;
  }
  text_backend = ta_text_coretext_backend_create(&text_arena);
  if (!text_backend) { return 0; }

  engine_config.layout_capacity = 512;
  engine_config.glyphs_per_layout = 256;
  engine_config.lines_per_layout = 32;
  engine_config.styles_per_layout = 4;
  engine_config.text_bytes_per_layout = 1024;
  engine_config.face_capacity = 8;
  text_engine = ta_text_engine_create(&text_arena, text_backend,
    &engine_config);
  if (!text_engine) { return 0; }

  memset(&font_desc, 0, sizeof(font_desc));
  font_desc.flags = TA_FONT_FLAG_SYSTEM_UI;
  font_desc.weight = TA_FONT_WEIGHT_NORMAL;
  font_desc.width = TA_FONT_WIDTH_NORMAL;
  text_face_ui = ta_text_face_create(text_engine, &font_desc);
  if (text_face_ui == TA_FONT_FACE_NONE) { return 0; }

  font_desc.family = "Menlo";
  font_desc.flags = 0;
  text_face_mono = ta_text_face_create(text_engine, &font_desc);
  if (text_face_mono == TA_FONT_FACE_NONE) { return 0; }

  glyph_config.glyph_capacity = 1024;
  glyph_config.page_capacity = 8;
  glyph_config.page_width = 512;
  glyph_config.page_height = 512;
  glyph_config.scratch_pixels = 256 * 256;
  text_glyphs = ta_glyph_cache_create(&text_arena, text_engine,
    &glyph_config);
  if (!text_glyphs) { return 0; }

  ta_ui_theme_areator_dark(&theme);
  ta_ui_theme_apply(ctx, &theme);
  return create_text_ui();
}

/*============================================================================
** background encoding
**============================================================================*/

static void job_progress(void *user, int part_index, int part_count, int pass,
  double fraction, double elapsed)
{
  SplitterState *state = (SplitterState *) user;
  double in_part = pass == 1 ? 0.35 * fraction : 0.35 + 0.65 * fraction;
  double overall = ((double) part_index + in_part) /
    (double) (part_count > 0 ? part_count : 1);
  (void) elapsed;
  if (overall < 0.0) { overall = 0.0; }
  if (overall > 1.0) { overall = 1.0; }
  dispatch_async(dispatch_get_main_queue(), ^{
    if (!state->is_encoding) { return; }
    state->progress_part = part_index;
    state->progress_part_count = part_count;
    state->progress_pass = pass;
    state->progress_fraction = (float) overall;
    needs_present = 1;
  });
}

static void job_part_done(void *user, int part_index, const char *path,
  double seconds, long long bytes)
{
  SplitterState *state = (SplitterState *) user;
  const char *slash = strrchr(path, '/');
  const char *name = slash ? slash + 1 : path;
  NSString *copied_name = [NSString stringWithUTF8String:name];
  (void) part_index;
  dispatch_async(dispatch_get_main_queue(), ^{
    state->result_total++;
    if (state->result_count < SPLITTER_MAX_UI_PARTS) {
      SplitterPartResult *part = &state->results[state->result_count++];
      snprintf(part->name, sizeof(part->name), "%s",
        copied_name ? copied_name.UTF8String : "part.mp4");
      part->seconds = seconds;
      part->bytes = bytes;
    } else {
      state->result_overflow = 1;
    }
    needs_present = 1;
  });
}

static void remove_old_parts(NSString *directory) {
  NSFileManager *manager = [NSFileManager defaultManager];
  NSArray<NSString *> *entries = [manager contentsOfDirectoryAtPath:directory
    error:NULL];
  for (NSString *entry in entries) {
    if ([entry hasPrefix:@"part_"] && [entry hasSuffix:@".mp4"]) {
      NSString *full = [directory stringByAppendingPathComponent:entry];
      [manager removeItemAtPath:full error:NULL];
    }
  }
}

void splitter_start_encoding(SplitterState *state) {
  NSString *directory;
  NSError *directory_error = nil;

  if (!state || state->is_encoding || !state->has_video || !state->plan_valid) {
    return;
  }
  directory = [NSString stringWithUTF8String:state->output_dir];
  if (!directory || ![[NSFileManager defaultManager]
      createDirectoryAtPath:directory withIntermediateDirectories:YES
      attributes:nil error:&directory_error]) {
    snprintf(state->error, sizeof(state->error),
      "Could not create the output folder: %s",
      directory_error.localizedDescription.UTF8String
        ? directory_error.localizedDescription.UTF8String : "unknown error");
    state->is_done = 0;
    state->is_cancelled = 0;
    return;
  }
  remove_old_parts(directory);

  snprintf(job_input_path, sizeof(job_input_path), "%s", state->input_path);
  snprintf(job_output_dir, sizeof(job_output_dir), "%s", state->output_dir);
  job_source_seconds = state->source_duration;
  job_limits.max_size_mb = (double) state->max_size_mb;
  job_limits.max_seconds = (double) state->max_seconds;
  job_limits.quality_index = state->quality_index;

  state->is_encoding = 1;
  state->is_done = 0;
  state->is_cancelled = 0;
  state->error[0] = '\0';
  state->result_count = 0;
  state->result_total = 0;
  state->result_overflow = 0;
  state->progress_part = 0;
  state->progress_part_count = state->plan_part_count;
  state->progress_pass = 1;
  state->progress_fraction = 0.0f;
  state->encoding_started_at = [NSDate timeIntervalSinceReferenceDate];
  state->now_seconds = state->encoding_started_at;
  needs_present = 1;
  start_animation_timer();

  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    char captured_error[512] = "";
    NSString *error_text;
    int rc = splitter_run(job_input_path, job_output_dir, job_source_seconds,
      &job_limits, job_progress, job_part_done, &app_state, captured_error,
      (int) sizeof(captured_error));
    error_text = [NSString stringWithUTF8String:captured_error];
    dispatch_async(dispatch_get_main_queue(), ^{
      splitter_ui_mark_done(&app_state, rc,
        error_text ? error_text.UTF8String : "");
      request_repaint();
    });
  });
}

void splitter_cancel_encoding(SplitterState *state) {
  if (state && state->is_encoding) {
    splitter_cancel();
  }
}

void splitter_open_output_folder(SplitterState *state) {
  NSString *path;
  NSURL *url;
  if (!state || !state->output_dir[0]) { return; }
  path = [NSString stringWithUTF8String:state->output_dir];
  if (!path) { return; }
  url = [NSURL fileURLWithPath:path isDirectory:YES];
  if (url) {
    [[NSWorkspace sharedWorkspace] openURL:url];
  }
}

void splitter_choose_video(SplitterState *state) {
  NSOpenPanel *panel;
  if (!state || state->is_encoding) { return; }
  panel = [NSOpenPanel openPanel];
  panel.canChooseFiles = YES;
  panel.canChooseDirectories = NO;
  panel.allowsMultipleSelection = NO;
  panel.allowedContentTypes = @[ UTTypeMovie, UTTypeVideo ];
  panel.title = @"Choose a Video";
  panel.message = @"Choose a screen recording or any other video to split.";
  panel.prompt = @"Choose";
  if ([panel runModal] == NSModalResponseOK) {
    NSURL *url = panel.URL;
    if (url && url.isFileURL) {
      splitter_set_input(state, url.path.UTF8String);
      request_repaint();
    }
  }
}

/*============================================================================
** rendering and view host
**============================================================================*/

static void start_animation_timer(void) {
  if (timer && timer.isValid) { return; }
  timer = [NSTimer timerWithTimeInterval:1.0 / 60.0 repeats:YES
    block:^(NSTimer *unused) {
      (void) unused;
      render_frame();
    }];
  [[NSRunLoop mainRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
}

static void stop_animation_timer(void) {
  [timer invalidate];
  timer = nil;
}

static void request_repaint(void) {
  needs_present = 1;
  start_animation_timer();
  if (!rendering_frame) {
    dispatch_async(dispatch_get_main_queue(), ^{
      render_frame();
    });
  }
}

static void begin_font_frame(AppFont *font) {
  if (font->ui) { ta_text_ui_begin_frame(font->ui); }
}

static void render_frame(void) {
  ta_Frame frame;
  ta_PaintStats stats;
  int painted;

  if (!backend || !g_view || !ctx) { return; }
  rendering_frame = 1;
  {
    int w = (int) g_view.bounds.size.width;
    int h = (int) g_view.bounds.size.height;
    if (w > 0 && h > 0 && (w != view_width || h != view_height)) {
      view_width = w;
      view_height = h;
      ta_metal_resize(metal, view_width, view_height);
    }
  }
  begin_font_frame(&font_body);
  begin_font_frame(&font_small);
  begin_font_frame(&font_label);
  begin_font_frame(&font_caption);
  begin_font_frame(&font_tab);
  begin_font_frame(&font_title);
  begin_font_frame(&font_mono);
  {
    double now = [NSDate timeIntervalSinceReferenceDate];
    ta_set_time(ctx, now);
    ta_begin(ctx);
    ta_set_screen_bounds(ctx, ta_rect(0, 0, view_width, view_height));
    splitter_ui_frame(ctx, &ui, &app_state, view_width, view_height);
    ta_end(ctx);
    ta_get_frame(ctx, &frame);
    frame.time = now;
  }
  frame.flags = TA_FRAME_ALLOW_SKIP;
  painted = backend->vt->submit(backend, &frame, &stats);
  if (painted < 0) {
    idle_streak++;
  } else if (painted > 0) {
    needs_present = 1;
    idle_streak = 0;
  } else {
    idle_streak++;
  }
  if (ta_needs_frame(ctx) || app_state.is_encoding) {
    idle_streak = 0;
    start_animation_timer();
  }
  if (needs_present) {
    if (backend->vt->present(backend)) { needs_present = 0; }
  }
  if (idle_streak > 20 && !app_state.is_encoding) {
    stop_animation_timer();
  }
  rendering_frame = 0;
}

@interface SplitterView : NSView <NSTextInputClient>
@end

@implementation SplitterView {
  NSRange _markedRange;
  NSRange _selectedRange;
  NSMutableAttributedString *_markedText;
}

- (instancetype)initWithFrame:(NSRect)frameRect {
  self = [super initWithFrame:frameRect];
  if (self) {
    [self registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
  }
  return self;
}

static NSString *input_string(id value) {
  if ([value isKindOfClass:[NSAttributedString class]]) {
    return [(NSAttributedString *) value string];
  }
  if ([value isKindOfClass:[NSString class]]) {
    return (NSString *) value;
  }
  return nil;
}

static int utf8_offset_for_utf16(NSString *string, NSUInteger location) {
  NSString *prefix;
  NSData *data;
  if (!string) { return 0; }
  if (location > string.length) { location = string.length; }
  prefix = [string substringToIndex:location];
  data = [prefix dataUsingEncoding:NSUTF8StringEncoding];
  return data ? (int) data.length : 0;
}

- (BOOL)isFlipped { return YES; }
- (void)viewDidChangeBackingProperties {
  [super viewDidChangeBackingProperties];
  if (metal) {
    ta_metal_resize(metal, view_width, view_height);
    needs_present = 1;
    start_animation_timer();
    if (ctx && view_scale(g_view) != text_scale) {
      if (!create_text_ui()) {
        fprintf(stderr, "text atlas rebuild failed\n");
      }
    }
  }
}
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event {
  (void) event;
  return YES;
}

static NSArray<NSURL *> *dragged_file_urls(id<NSDraggingInfo> sender) {
  NSArray<NSURL *> *urls = [sender.draggingPasteboard
    readObjectsForClasses:@[ [NSURL class] ]
    options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }];
  NSMutableArray<NSURL *> *files = [NSMutableArray array];
  for (NSURL *url in urls) {
    if (url.isFileURL) { [files addObject:url]; }
  }
  return files;
}

- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
  if (app_state.is_encoding) { return NSDragOperationNone; }
  return dragged_file_urls(sender).count > 0 ? NSDragOperationCopy
    : NSDragOperationNone;
}

- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)sender {
  return [self draggingEntered:sender];
}

- (BOOL)prepareForDragOperation:(id<NSDraggingInfo>)sender {
  (void) sender;
  return !app_state.is_encoding;
}

- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
  NSArray<NSURL *> *files = dragged_file_urls(sender);
  if (files.count == 0 || app_state.is_encoding) { return NO; }
  splitter_set_input(&app_state, files[0].path.UTF8String);
  request_repaint();
  return YES;
}

- (void)mouseMoved:(NSEvent *)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mousemove(ctx, (int) p.x, (int) p.y);
}
- (void)mouseDragged:(NSEvent *)event { [self mouseMoved:event]; }
- (void)mouseDown:(NSEvent *)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mousedown_ex(ctx, (int) p.x, (int) p.y, TA_MOUSE_LEFT,
    (int) event.clickCount);
}
- (void)mouseUp:(NSEvent *)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mouseup(ctx, (int) p.x, (int) p.y, TA_MOUSE_LEFT);
}
- (void)contextCut:(id)sender {
  (void) sender;
  ta_input_edit(ctx, TA_EDIT_CUT);
}
- (void)contextCopy:(id)sender {
  (void) sender;
  ta_input_edit(ctx, TA_EDIT_COPY);
}
- (void)contextPaste:(id)sender {
  (void) sender;
  ta_input_edit(ctx, TA_EDIT_PASTE);
}
- (void)contextSelectAll:(id)sender {
  (void) sender;
  ta_input_edit(ctx, TA_EDIT_SELECT_ALL);
}
- (void)contextUndo:(id)sender {
  (void) sender;
  ta_input_edit(ctx, TA_EDIT_UNDO);
}
- (void)contextRedo:(id)sender {
  (void) sender;
  ta_input_edit(ctx, TA_EDIT_REDO);
}
- (void)undo:(id)sender {
  (void) sender;
  ta_input_edit(ctx, TA_EDIT_UNDO);
}
- (void)redo:(id)sender {
  (void) sender;
  ta_input_edit(ctx, TA_EDIT_REDO);
}
- (void)cut:(id)sender { (void) sender; ta_input_edit(ctx, TA_EDIT_CUT); }
- (void)copy:(id)sender { (void) sender; ta_input_edit(ctx, TA_EDIT_COPY); }
- (void)paste:(id)sender { (void) sender; ta_input_edit(ctx, TA_EDIT_PASTE); }
- (void)selectAll:(id)sender {
  (void) sender;
  ta_input_edit(ctx, TA_EDIT_SELECT_ALL);
}
- (void)rightMouseDown:(NSEvent *)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  if (ctx && ctx->textbox.id) {
    NSMenu *menu = [[NSMenu alloc] init];
    NSArray *items = @[
      @[ @"Undo", NSStringFromSelector(@selector(contextUndo:)) ],
      @[ @"Redo", NSStringFromSelector(@selector(contextRedo:)) ],
      @[ @"Cut", NSStringFromSelector(@selector(contextCut:)) ],
      @[ @"Copy", NSStringFromSelector(@selector(contextCopy:)) ],
      @[ @"Paste", NSStringFromSelector(@selector(contextPaste:)) ],
      @[ @"Select All", NSStringFromSelector(@selector(contextSelectAll:)) ]
    ];
    for (NSUInteger i = 0; i < items.count; i++) {
      NSArray *entry = items[i];
      NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:entry[0]
        action:NSSelectorFromString(entry[1]) keyEquivalent:@""];
      item.target = self;
      [menu addItem:item];
    }
    ta_input_mousemove(ctx, (int) p.x, (int) p.y);
    [NSMenu popUpContextMenu:menu withEvent:event forView:self];
    return;
  }
  ta_input_mousedown(ctx, (int) p.x, (int) p.y, TA_MOUSE_RIGHT);
}
- (void)rightMouseUp:(NSEvent *)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mouseup(ctx, (int) p.x, (int) p.y, TA_MOUSE_RIGHT);
}
- (void)otherMouseDown:(NSEvent *)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mousedown(ctx, (int) p.x, (int) p.y, TA_MOUSE_MIDDLE);
}
- (void)otherMouseUp:(NSEvent *)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mouseup(ctx, (int) p.x, (int) p.y, TA_MOUSE_MIDDLE);
}
- (void)scrollWheel:(NSEvent *)event {
  (void) event;
}
static int key_for_event(NSEvent *event) {
  NSString *chars = event.charactersIgnoringModifiers;
  unichar ch = chars.length > 0 ? [chars characterAtIndex:0] : 0;
  switch (event.keyCode) {
    case 36: return TA_KEY_RETURN;
    case 48: return TA_KEY_TAB;
    case 49: return TA_KEY_SPACE;
    case 51: return TA_KEY_BACKSPACE;
    case 53: return TA_KEY_ESCAPE;
    case 115: return TA_KEY_HOME;
    case 116: return TA_KEY_PAGE_UP;
    case 117: return TA_KEY_DELETE;
    case 119: return TA_KEY_END;
    case 121: return TA_KEY_PAGE_DOWN;
    case 123: return TA_KEY_LEFT;
    case 124: return TA_KEY_RIGHT;
    case 125: return TA_KEY_DOWN;
    case 126: return TA_KEY_UP;
    default: break;
  }
  if (ch == '\r') { return TA_KEY_RETURN; }
  if (ch == 0x7f) { return TA_KEY_BACKSPACE; }
  if (ch == 0x1b) { return TA_KEY_ESCAPE; }
  if (ch == 0x09) { return TA_KEY_TAB; }
  switch (ch) {
    case NSLeftArrowFunctionKey: return TA_KEY_LEFT;
    case NSRightArrowFunctionKey: return TA_KEY_RIGHT;
    case NSHomeFunctionKey: return TA_KEY_HOME;
    case NSEndFunctionKey: return TA_KEY_END;
    case NSDeleteFunctionKey: return TA_KEY_DELETE;
    case NSPageUpFunctionKey: return TA_KEY_PAGE_UP;
    case NSPageDownFunctionKey: return TA_KEY_PAGE_DOWN;
    default: return 0;
  }
}

static ta_EditCommand edit_command_for_modified_key(int key,
  NSEventModifierFlags mods)
{
  int command_modifier = (mods & NSEventModifierFlagCommand) != 0;
  switch (key) {
    case TA_KEY_BACKSPACE:
      return command_modifier ? TA_EDIT_DELETE_TO_LINE_START
        : TA_EDIT_DELETE_WORD_BACKWARD;
    case TA_KEY_DELETE:
      return command_modifier ? TA_EDIT_DELETE_TO_LINE_END
        : TA_EDIT_DELETE_WORD_FORWARD;
    case TA_KEY_LEFT:
      return command_modifier ? TA_EDIT_MOVE_LINE_START
        : TA_EDIT_MOVE_WORD_LEFT;
    case TA_KEY_RIGHT:
      return command_modifier ? TA_EDIT_MOVE_LINE_END
        : TA_EDIT_MOVE_WORD_RIGHT;
    case TA_KEY_HOME:
      return TA_EDIT_MOVE_LINE_START;
    case TA_KEY_END:
      return TA_EDIT_MOVE_LINE_END;
    default:
      return 0;
  }
}

- (void)keyDown:(NSEvent *)event {
  NSEventModifierFlags mods = event.modifierFlags;
  NSString *chars = event.charactersIgnoringModifiers;
  unichar ch = chars.length > 0 ? [chars characterAtIndex:0] : 0;
  int key = key_for_event(event);
  NSEventModifierFlags command_mods = NSEventModifierFlagCommand |
    NSEventModifierFlagControl | NSEventModifierFlagOption;

  if (!(mods & command_mods)) {
    if (key == TA_KEY_SPACE) {
      ta_input_keydown(ctx, key);
      [self interpretKeyEvents:@[ event ]];
      return;
    }
    if (key == TA_KEY_BACKSPACE || key == TA_KEY_DELETE ||
        key == TA_KEY_LEFT || key == TA_KEY_RIGHT ||
        key == TA_KEY_HOME || key == TA_KEY_END ||
        key == TA_KEY_UP || key == TA_KEY_DOWN ||
        key == TA_KEY_PAGE_UP || key == TA_KEY_PAGE_DOWN ||
        key == TA_KEY_RETURN || key == TA_KEY_TAB ||
        key == TA_KEY_ESCAPE) {
      ta_input_keydown(ctx, key);
      return;
    }
  }
  if (mods & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) {
    if (ch == 'a' || ch == 'A' || event.keyCode == 0) {
      ta_input_edit(ctx, TA_EDIT_SELECT_ALL);
      return;
    } else if (ch == 'c' || ch == 'C' || event.keyCode == 8) {
      ta_input_edit(ctx, TA_EDIT_COPY);
      return;
    } else if (ch == 'x' || ch == 'X' || event.keyCode == 7) {
      ta_input_edit(ctx, TA_EDIT_CUT);
      return;
    } else if (ch == 'v' || ch == 'V' || event.keyCode == 9) {
      ta_input_edit(ctx, TA_EDIT_PASTE);
      return;
    } else if (ch == 'z' || ch == 'Z' || event.keyCode == 6) {
      ta_input_edit(ctx, (mods & NSEventModifierFlagShift)
        ? TA_EDIT_REDO : TA_EDIT_UNDO);
      return;
    } else {
      ta_EditCommand command = edit_command_for_modified_key(
        key_for_event(event), mods);
      if (command) {
        ta_input_edit(ctx, command);
      }
      return;
    }
  }
  [self interpretKeyEvents:@[ event ]];
}
- (void)keyUp:(NSEvent *)event {
  int key = key_for_event(event);
  if (key) { ta_input_keyup(ctx, key); }
}
- (void)flagsChanged:(NSEvent *)event {
  static NSEventModifierFlags last;
  NSEventModifierFlags now = event.modifierFlags;
  struct { NSEventModifierFlags flag; int key; } map[] = {
    { NSEventModifierFlagShift, TA_KEY_SHIFT },
    { NSEventModifierFlagControl, TA_KEY_CTRL },
    { NSEventModifierFlagOption, TA_KEY_ALT },
    { NSEventModifierFlagCommand, TA_KEY_SUPER }
  };
  int i;
  for (i = 0; i < (int) (sizeof(map) / sizeof(map[0])); i++) {
    if ((now & map[i].flag) && !(last & map[i].flag)) {
      ta_input_keydown(ctx, map[i].key);
    } else if (!(now & map[i].flag) && (last & map[i].flag)) {
      ta_input_keyup(ctx, map[i].key);
    }
  }
  last = now;
}
- (BOOL)hasMarkedText {
  return _markedText != nil && _markedText.length > 0;
}
- (NSRange)markedRange {
  if (![self hasMarkedText]) { return NSMakeRange(NSNotFound, 0); }
  return _markedRange;
}
- (NSRange)selectedRange {
  if (![self hasMarkedText]) { return NSMakeRange(NSNotFound, 0); }
  return _selectedRange;
}
- (NSArray *)validAttributesForMarkedText { return @[]; }
- (NSAttributedString *)attributedSubstringForProposedRange:(NSRange)range
  actualRange:(NSRangePointer)actualRange
{
  (void) range;
  if (actualRange) { *actualRange = NSMakeRange(NSNotFound, 0); }
  return nil;
}
- (void)insertText:(id)string {
  [self insertText:string replacementRange:NSMakeRange(NSNotFound, 0)];
}
- (void)insertText:(id)string replacementRange:(NSRange)replacementRange {
  NSString *text = input_string(string);
  (void) replacementRange;
  if (!text) { return; }
  if (ctx && text.length > 0) {
    ta_input_text(ctx, [text UTF8String]);
  }
  [self unmarkText];
}
- (void)setMarkedText:(id)string selectedRange:(NSRange)selectedRange
  replacementRange:(NSRange)replacementRange
{
  NSString *text = input_string(string);
  (void) replacementRange;
  if (!text || text.length == 0) {
    [self unmarkText];
    return;
  }
  _markedText = [[NSMutableAttributedString alloc] initWithString:text];
  _markedRange = NSMakeRange(0, text.length);
  _selectedRange = selectedRange;
  if (ctx) {
    ta_input_composition(ctx, [text UTF8String],
      utf8_offset_for_utf16(text, selectedRange.location));
  }
}
- (void)unmarkText {
  if (ctx) { ta_input_composition(ctx, "", 0); }
  _markedText = nil;
  _markedRange = NSMakeRange(NSNotFound, 0);
  _selectedRange = NSMakeRange(NSNotFound, 0);
}
- (void)doCommandBySelector:(SEL)selector {
  ta_EditCommand command = 0;
  if (selector == @selector(moveLeft:)) { command = TA_EDIT_MOVE_LEFT; }
  else if (selector == @selector(moveRight:)) { command = TA_EDIT_MOVE_RIGHT; }
  else if (selector == @selector(moveWordLeft:)) {
    command = TA_EDIT_MOVE_WORD_LEFT;
  } else if (selector == @selector(moveWordRight:)) {
    command = TA_EDIT_MOVE_WORD_RIGHT;
  } else if (selector == @selector(moveLeftAndModifySelection:)) {
    command = TA_EDIT_MOVE_LEFT;
  } else if (selector == @selector(moveRightAndModifySelection:)) {
    command = TA_EDIT_MOVE_RIGHT;
  } else if (selector == @selector(moveWordLeftAndModifySelection:)) {
    command = TA_EDIT_MOVE_WORD_LEFT;
  } else if (selector == @selector(moveWordRightAndModifySelection:)) {
    command = TA_EDIT_MOVE_WORD_RIGHT;
  } else if (selector == @selector(moveToBeginningOfLine:)) {
    command = TA_EDIT_MOVE_LINE_START;
  } else if (selector == @selector(moveToEndOfLine:)) {
    command = TA_EDIT_MOVE_LINE_END;
  } else if (selector == @selector(moveToBeginningOfLineAndModifySelection:)) {
    command = TA_EDIT_MOVE_LINE_START;
  } else if (selector == @selector(moveToEndOfLineAndModifySelection:)) {
    command = TA_EDIT_MOVE_LINE_END;
  } else if (selector == @selector(moveToBeginningOfDocument:)) {
    command = TA_EDIT_MOVE_DOCUMENT_START;
  } else if (selector == @selector(moveToEndOfDocument:)) {
    command = TA_EDIT_MOVE_DOCUMENT_END;
  } else if (selector == @selector(moveToBeginningOfDocumentAndModifySelection:)) {
    command = TA_EDIT_MOVE_DOCUMENT_START;
  } else if (selector == @selector(moveToEndOfDocumentAndModifySelection:)) {
    command = TA_EDIT_MOVE_DOCUMENT_END;
  } else if (selector == @selector(deleteBackward:)) {
    command = TA_EDIT_BACKSPACE;
  } else if (selector == @selector(deleteForward:)) {
    command = TA_EDIT_DELETE;
  } else if (selector == @selector(deleteWordBackward:)) {
    command = TA_EDIT_DELETE_WORD_BACKWARD;
  } else if (selector == @selector(deleteWordForward:)) {
    command = TA_EDIT_DELETE_WORD_FORWARD;
  } else if (selector == @selector(deleteToBeginningOfLine:)) {
    command = TA_EDIT_DELETE_TO_LINE_START;
  } else if (selector == @selector(deleteToEndOfLine:)) {
    command = TA_EDIT_DELETE_TO_LINE_END;
  } else if (selector == @selector(insertNewline:)) {
    command = TA_EDIT_INSERT_NEWLINE;
  } else if (selector == @selector(insertTab:)) {
    command = TA_EDIT_TAB;
  } else if (selector == @selector(insertBacktab:)) {
    command = TA_EDIT_TAB;
  } else if (selector == @selector(moveUp:)) {
    command = TA_EDIT_MOVE_UP;
  } else if (selector == @selector(moveDown:)) {
    command = TA_EDIT_MOVE_DOWN;
  } else if (selector == @selector(pageUp:)) {
    command = TA_EDIT_MOVE_PAGE_UP;
  } else if (selector == @selector(pageDown:)) {
    command = TA_EDIT_MOVE_PAGE_DOWN;
  } else if (selector == @selector(selectAll:)) {
    command = TA_EDIT_SELECT_ALL;
  } else if (selector == @selector(copy:)) {
    command = TA_EDIT_COPY;
  } else if (selector == @selector(cut:)) {
    command = TA_EDIT_CUT;
  } else if (selector == @selector(paste:)) {
    command = TA_EDIT_PASTE;
  } else if (selector == @selector(undo:)) {
    command = TA_EDIT_UNDO;
  } else if (selector == @selector(redo:)) {
    command = TA_EDIT_REDO;
  } else if (selector == @selector(cancelOperation:)) {
    [self unmarkText];
    command = TA_EDIT_CANCEL;
  } else {
    [super doCommandBySelector:selector];
    return;
  }
  ta_input_edit(ctx, command);
}
- (NSRect)firstRectForCharacterRange:(NSRange)range
  actualRange:(NSRangePointer)actualRange
{
  ta_Rect caret;
  NSRect rect;
  (void) range;
  if (actualRange) { *actualRange = range; }
  if (!ctx || !ta_textbox_caret_rect(ctx, &caret) || !self.window) {
    return NSZeroRect;
  }
  rect = NSMakeRect(caret.x, caret.y,
    caret.w > 0 ? caret.w : 1, caret.h > 0 ? caret.h : 1);
  rect = [self convertRect:rect toView:nil];
  return [self.window convertRectToScreen:rect];
}
- (NSUInteger)characterIndexForPoint:(NSPoint)point {
  (void) point;
  return 0;
}
- (void)drawRect:(NSRect)dirtyRect {
  (void) dirtyRect;
  needs_present = 1;
  render_frame();
}
@end

@interface SplitterAppDelegate : NSObject <NSApplicationDelegate>
@property (nonatomic, strong) NSWindow *window;
@end

@implementation SplitterAppDelegate
- (void)windowDidChangeOcclusionState:(NSNotification *)notification {
  (void) notification;
  needs_present = 1;
  start_animation_timer();
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
  NSRect frame = NSMakeRect(0, 0, WINDOW_WIDTH, WINDOW_HEIGHT);
  NSMenu *menubar = [[NSMenu alloc] init];
  NSMenuItem *appItem = [[NSMenuItem alloc] init];
  NSMenu *appMenu = [[NSMenu alloc] initWithTitle:@"WhatsApp Status Splitter"];
  NSMenuItem *editItem = [[NSMenuItem alloc] init];
  NSMenu *editMenu = [[NSMenu alloc] initWithTitle:@"Edit"];
  NSMenuItem *windowItem = [[NSMenuItem alloc] init];
  NSMenu *windowMenu = [[NSMenu alloc] initWithTitle:@"Window"];
  SplitterView *view;
  (void) notification;

  [appMenu addItemWithTitle:@"About WhatsApp Status Splitter"
    action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];
  [appMenu addItem:[NSMenuItem separatorItem]];
  [appMenu addItemWithTitle:@"Hide WhatsApp Status Splitter"
    action:@selector(hide:) keyEquivalent:@"h"];
  [appMenu addItemWithTitle:@"Hide Others"
    action:@selector(hideOtherApplications:) keyEquivalent:@"h"];
  [[appMenu itemWithTitle:@"Hide Others"] setKeyEquivalentModifierMask:
    NSEventModifierFlagCommand | NSEventModifierFlagOption];
  [appMenu addItemWithTitle:@"Show All"
    action:@selector(unhideAllApplications:) keyEquivalent:@""];
  [appMenu addItem:[NSMenuItem separatorItem]];
  [appMenu addItemWithTitle:@"Quit WhatsApp Status Splitter"
    action:@selector(terminate:) keyEquivalent:@"q"];
  appItem.submenu = appMenu;
  [menubar addItem:appItem];

  [editMenu addItemWithTitle:@"Undo" action:@selector(undo:) keyEquivalent:@"z"];
  [editMenu addItemWithTitle:@"Redo" action:@selector(redo:)
    keyEquivalent:@"z"];
  [[editMenu itemWithTitle:@"Redo"] setKeyEquivalentModifierMask:
    NSEventModifierFlagCommand | NSEventModifierFlagShift];
  [editMenu addItem:[NSMenuItem separatorItem]];
  [editMenu addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
  [editMenu addItemWithTitle:@"Copy" action:@selector(copy:)
    keyEquivalent:@"c"];
  [editMenu addItemWithTitle:@"Paste" action:@selector(paste:)
    keyEquivalent:@"v"];
  [editMenu addItemWithTitle:@"Select All" action:@selector(selectAll:)
    keyEquivalent:@"a"];
  editItem.submenu = editMenu;
  [menubar addItem:editItem];

  [windowMenu addItemWithTitle:@"Minimize"
    action:@selector(performMiniaturize:) keyEquivalent:@"m"];
  [windowMenu addItemWithTitle:@"Close"
    action:@selector(performClose:) keyEquivalent:@"w"];
  windowItem.submenu = windowMenu;
  [menubar addItem:windowItem];
  [NSApp setMainMenu:menubar];
  [NSApp setWindowsMenu:windowMenu];

  self.window = [[NSWindow alloc] initWithContentRect:frame
    styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
      NSWindowStyleMaskMiniaturizable)
    backing:NSBackingStoreBuffered defer:NO];
  [self.window setTitle:@"WhatsApp Status Splitter"];
  [self.window setRestorable:NO];
  [self.window setContentSize:NSMakeSize(WINDOW_WIDTH, WINDOW_HEIGHT)];
  [self.window center];
  view = [[SplitterView alloc] initWithFrame:frame];
  g_view = view;
  view_width = WINDOW_WIDTH;
  view_height = WINDOW_HEIGHT;
  [self.window setContentView:view];

  if (!ta_arena_init(&context_arena, context_memory, sizeof(context_memory))) {
    fprintf(stderr, "context arena init failed\n");
    [NSApp terminate:nil];
    return;
  }
  ctx = ta_context_create(&context_arena, NULL);
  if (!ctx) {
    fprintf(stderr, "context allocation failed\n");
    [NSApp terminate:nil];
    return;
  }
  ctx->text_width = app_text_width;
  ctx->text_height = app_text_height;
  ctx->clipboard.user = NULL;
  ctx->clipboard.set_text = clipboard_set;
  ctx->clipboard.get_text = clipboard_get;

  {
    ta_MetalConfig metal_config;
    memset(&metal_config, 0, sizeof(metal_config));
    metal_config.command_capacity = TA_COMMAND_CAPACITY;
    metal_config.glyph_capacity = TA_GLYPH_CAPACITY;
    metal_config.vertex_capacity = TA_VERTEX_CAPACITY;
    metal_config.texture_capacity = TA_TEXTURE_CAPACITY;
    metal_config.tile_size = 16;
    metal_config.commands_per_tile = 64;
    metal_config.coarse_shift = 3;
    metal_config.use_compute_paint = 1;
    metal = ta_metal_create((__bridge void *) view, WINDOW_WIDTH,
      WINDOW_HEIGHT, &metal_config);
  }
  if (!metal) {
    fprintf(stderr, "ta_metal_create failed\n");
    [NSApp terminate:nil];
    return;
  }
  backend = ta_metal_backend(metal);
  if (!create_text_stack()) {
    fprintf(stderr, "text stack creation failed\n");
    [NSApp terminate:nil];
    return;
  }

  splitter_state_init(&app_state);
  {
    NSString *resource_path = [[NSBundle mainBundle] resourcePath];
    NSString *bundle_bin = resource_path
      ? [resource_path stringByAppendingPathComponent:@"bin"] : nil;
    splitter_media_init(bundle_bin ? bundle_bin.UTF8String : NULL);
  }
  if (startup_video_path[0]) {
    splitter_set_input(&app_state, startup_video_path);
    if (startup_autostart) {
      splitter_start_encoding(&app_state);
    }
  }

  [NSApp activateIgnoringOtherApps:YES];
  [self.window makeKeyAndOrderFront:nil];
  [self.window makeFirstResponder:view];
  [self.window setAcceptsMouseMovedEvents:YES];

  [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskAny
    handler:^NSEvent *(NSEvent *event) {
      start_animation_timer();
      dispatch_async(dispatch_get_main_queue(), ^{
        render_frame();
      });
      return event;
    }];
  start_animation_timer();
}

- (void)application:(NSApplication *)application
  openURLs:(NSArray<NSURL *> *)urls
{
  NSURL *chosen = nil;
  (void) application;
  for (NSURL *url in urls) {
    if (url.isFileURL) {
      chosen = url;
      break;
    }
  }
  if (!chosen) { return; }
  if (!ctx) {
    snprintf(startup_video_path, sizeof(startup_video_path), "%s",
      chosen.path.UTF8String);
    return;
  }
  if (app_state.is_encoding) { return; }
  splitter_set_input(&app_state, chosen.path.UTF8String);
  request_repaint();
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:
  (NSApplication *)sender
{
  (void) sender;
  return YES;
}

- (void)applicationWillTerminate:(NSNotification *)notification {
  (void) notification;
  if (app_state.is_encoding) {
    splitter_cancel();
  }
  [timer invalidate];
  timer = nil;
  destroy_app_font(&font_body);
  destroy_app_font(&font_small);
  destroy_app_font(&font_label);
  destroy_app_font(&font_caption);
  destroy_app_font(&font_tab);
  destroy_app_font(&font_title);
  destroy_app_font(&font_mono);
  if (icons) {
    sf_icons_destroy(icons);
    icons = NULL;
  }
  if (text_engine) {
    ta_text_engine_destroy(text_engine);
    text_engine = NULL;
  }
  if (text_backend) {
    ta_text_coretext_backend_destroy(text_backend);
    text_backend = NULL;
  }
  ta_metal_destroy(metal);
  metal = NULL;
  backend = NULL;
  g_view = nil;
}
@end

/*============================================================================
** command-line mode (used for testing and scripting)
**============================================================================*/

static int cli_last_percent = -1;
static int cli_last_part = -1;
static int cli_last_pass = -1;

static void cli_progress(void *user, int part_index, int part_count, int pass,
  double fraction, double elapsed)
{
  int percent = (int) floor(fraction * 100.0);
  (void) user;
  (void) elapsed;
  if (part_index == cli_last_part && pass == cli_last_pass &&
      percent == cli_last_percent) {
    return;
  }
  cli_last_part = part_index;
  cli_last_pass = pass;
  cli_last_percent = percent;
  fprintf(stderr, "\rpart %d/%d pass %d %3d%%", part_index + 1, part_count,
    pass, percent);
  fflush(stderr);
}

static void cli_part_done(void *user, int part_index, const char *path,
  double seconds, long long bytes)
{
  const char *slash = strrchr(path, '/');
  (void) user;
  if (cli_last_part >= 0) { fprintf(stderr, "\n"); }
  cli_last_part = -1;
  cli_last_pass = -1;
  cli_last_percent = -1;
  printf("PART %02d %s %.2fs %.2f MB\n", part_index + 1,
    slash ? slash + 1 : path, seconds, (double) bytes / 1000000.0);
  fflush(stdout);
}

static int parse_quality(const char *text) {
  if (strcmp(text, "high") == 0 || strcmp(text, "0") == 0) { return 0; }
  if (strcmp(text, "balanced") == 0 || strcmp(text, "1") == 0) { return 1; }
  if (strcmp(text, "small") == 0 || strcmp(text, "2") == 0) { return 2; }
  return -1;
}

static int run_cli(int argc, const char *argv[]) {
  SplitterState state;
  NSString *resource_path;
  NSString *bundle_bin;
  int index;
  char error_text[512] = "";
  int rc;

  if (argc < 3) {
    fprintf(stderr,
      "usage: %s --cli <input-video> [--size MB] [--seconds S] "
      "[--quality high|balanced|small] [--out folder]\n", argv[0]);
    return 2;
  }
  resource_path = [[NSBundle mainBundle] resourcePath];
  bundle_bin = resource_path
    ? [resource_path stringByAppendingPathComponent:@"bin"] : nil;
  if (!splitter_media_init(bundle_bin ? bundle_bin.UTF8String : NULL)) {
    fprintf(stderr, "ffmpeg and ffprobe were not found.\n");
    return 1;
  }
  splitter_state_init(&state);
  splitter_set_input(&state, argv[2]);
  for (index = 3; index < argc; index++) {
    if (strcmp(argv[index], "--size") == 0 && index + 1 < argc) {
      state.max_size_mb = (float) atof(argv[++index]);
    } else if (strcmp(argv[index], "--seconds") == 0 && index + 1 < argc) {
      state.max_seconds = (float) atof(argv[++index]);
    } else if (strcmp(argv[index], "--quality") == 0 && index + 1 < argc) {
      int quality = parse_quality(argv[++index]);
      if (quality < 0) {
        fprintf(stderr, "unknown quality: %s\n", argv[index]);
        return 2;
      }
      state.quality_index = quality;
    } else if (strcmp(argv[index], "--out") == 0 && index + 1 < argc) {
      snprintf(state.output_dir, sizeof(state.output_dir), "%s",
        argv[++index]);
    } else {
      fprintf(stderr, "unknown or incomplete option: %s\n", argv[index]);
      return 2;
    }
  }
  splitter_refresh_plan(&state);
  if (!state.has_video) {
    fprintf(stderr, "probe failed: %s\n", state.probe_error);
    return 1;
  }
  printf("PROBE %.3fs %dx%d %.2f MB\n", state.source_duration,
    state.source_width, state.source_height,
    (double) state.source_bytes / 1000000.0);
  if (!state.plan_valid) {
    fprintf(stderr, "plan failed: %s\n", state.plan_message);
    return 1;
  }
  printf("PLAN %d part%s of %.2fs, %s, est %.2f MB each, reduced=%d\n",
    state.plan_part_count, state.plan_part_count == 1 ? "" : "s",
    state.plan_part_seconds, state.plan_message,
    (double) state.plan_estimated_bytes / 1000000.0,
    state.plan_quality_reduced);
  {
    NSError *directory_error = nil;
    NSString *directory = [NSString stringWithUTF8String:state.output_dir];
    if (!directory || ![[NSFileManager defaultManager]
        createDirectoryAtPath:directory withIntermediateDirectories:YES
        attributes:nil error:&directory_error]) {
      fprintf(stderr, "could not create output folder: %s\n",
        directory_error.localizedDescription.UTF8String
          ? directory_error.localizedDescription.UTF8String : "error");
      return 1;
    }
  }
  {
    SplitterLimits limits;
    limits.max_size_mb = (double) state.max_size_mb;
    limits.max_seconds = (double) state.max_seconds;
    limits.quality_index = state.quality_index;
    rc = splitter_run(state.input_path, state.output_dir,
      state.source_duration, &limits, cli_progress, cli_part_done, NULL,
      error_text, (int) sizeof(error_text));
  }
  if (cli_last_part >= 0) { fprintf(stderr, "\n"); }
  if (rc == 0) {
    printf("DONE %s\n", state.output_dir);
  } else {
    fprintf(stderr, "FAILED: %s\n", error_text);
  }
  return rc;
}

static SplitterAppDelegate *g_delegate;

int main(int argc, const char *argv[]) {
  int index;
  if (argc >= 2 && strcmp(argv[1], "--cli") == 0) {
    @autoreleasepool {
      return run_cli(argc, argv);
    }
  }
  for (index = 1; index < argc; index++) {
    if (strcmp(argv[index], "--autostart") == 0) {
      startup_autostart = 1;
    } else if (argv[index][0] != '-' && !startup_video_path[0]) {
      snprintf(startup_video_path, sizeof(startup_video_path), "%s",
        argv[index]);
    }
  }
  @autoreleasepool {
    NSApplication *app = [NSApplication sharedApplication];
    SplitterAppDelegate *delegate = [[SplitterAppDelegate alloc] init];
    g_delegate = delegate;
    [app setDelegate:delegate];
    [app setActivationPolicy:NSApplicationActivationPolicyRegular];
    [app run];
  }
  return 0;
}
