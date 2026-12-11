#import <Cocoa/Cocoa.h>
#include <stdio.h>
#include "taushi.h"
#include "taushi_glyph_cache.h"
#include "taushi_metal.h"
#include "taushi_text.h"
#include "taushi_text_coretext.h"
#include "taushi_text_ui.h"
#include "atlas.inl"
#include "ui.h"

#define WIDTH  800
#define HEIGHT 600

static _Alignas(16) unsigned char context_memory[4 * 1024 * 1024];
static _Alignas(16) unsigned char text_memory[16 * 1024 * 1024];
static ta_MemoryArena context_arena;
static ta_MemoryArena text_arena;
static ta_Context *ctx;
static ta_MetalBackend *metal;
static ta_Backend *backend;
static ta_TextBackend *text_backend;
static ta_TextEngine *text_engine;
static ta_GlyphCache *text_glyphs;
static ta_TextUi *text_ui;
static ta_FontFaceId text_face;
static ta_TextureId icon_texture;
static ta_TextService text_service;
static float text_scale;
static NSTimer *timer;
static int view_width = WIDTH;
static int view_height = HEIGHT;
static NSView *g_view;
static int needs_present;
static double scroll_accum;


static int text_width(ta_Font font, const char *str, int len) {
  (void) font;
  return text_ui ? ta_text_ui_width(text_ui, str, len) : 0;
}

static int text_height(ta_Font font) {
  (void) font;
  return text_ui ? ta_text_ui_height(text_ui) : 0;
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
  bytes = (const unsigned char*) data.bytes;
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

static int demo_draw_text(void *user, ta_Context *context, ta_Font font,
  const char *str, int len, ta_Vec2 pos, ta_Color color, ta_Rect bounds)
{
  ta_TextService *service = ta_text_ui_service(text_ui);
  (void) user;
  if (!service || !service->draw_text) { return 0; }
  return service->draw_text(service->user, context, font, str, len, pos,
    color, bounds);
}

static int demo_draw_icon(void *user, ta_Context *context, int id,
  ta_Rect rect, ta_Color color)
{
  ta_Glyph glyph;
  ta_Rect src = atlas[id];
  (void) user;
  glyph.x = (float) (rect.x + (rect.w - src.w) / 2);
  glyph.y = (float) (rect.y + (rect.h - src.h) / 2);
  glyph.w = (float) src.w;
  glyph.h = (float) src.h;
  glyph.u0 = (float) src.x / ATLAS_WIDTH;
  glyph.v0 = (float) src.y / ATLAS_HEIGHT;
  glyph.u1 = (float) (src.x + src.w) / ATLAS_WIDTH;
  glyph.v1 = (float) (src.y + src.h) / ATLAS_HEIGHT;
  ta_push_glyphs(context, rect, icon_texture, color, &glyph, 1);
  ta_texture_used(context, icon_texture, 1);
  return 1;
}

static float view_scale(NSView *view) {
  CGFloat scale = view.window ? view.window.backingScaleFactor : 1.0;
  return scale < 1.0 ? 1.0f : (float) scale;
}

static int create_text_ui(void) {
  ta_TextUiConfig config;
  float scale;
  if (!backend || !g_view || !text_engine || !text_glyphs ||
      text_face == TA_FONT_FACE_NONE) {
    return 0;
  }
  scale = view_scale(g_view);
  if (text_ui) {
    ta_text_ui_destroy(text_ui);
    text_ui = NULL;
  }
  memset(&config, 0, sizeof(config));
  config.backend = backend;
  config.engine = text_engine;
  config.glyphs = text_glyphs;
  config.face = text_face;
  config.size = 13.0f;
  config.scale = scale;
  config.page_capacity = 4;
  text_ui = ta_text_ui_create(&text_arena, &config);
  if (!text_ui) { return 0; }
  if (!ta_text_ui_prewarm_ascii(text_ui)) { return 0; }
  text_scale = scale;
  text_service.user = NULL;
  text_service.draw_text = demo_draw_text;
  text_service.draw_icon = demo_draw_icon;
  if (ctx) { ctx->text = &text_service; }
  return 1;
}

static int create_text_stack(void) {
  ta_TextEngineConfig engine_config;
  ta_GlyphCacheConfig glyph_config;
  ta_FontDesc font_desc;
  ta_TextureDesc icon_desc;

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
  engine_config.face_capacity = 4;
  text_engine = ta_text_engine_create(&text_arena, text_backend,
    &engine_config);
  if (!text_engine) { return 0; }

  memset(&font_desc, 0, sizeof(font_desc));
  font_desc.flags = TA_FONT_FLAG_SYSTEM_UI;
  font_desc.weight = TA_FONT_WEIGHT_NORMAL;
  font_desc.width = TA_FONT_WIDTH_NORMAL;
  text_face = ta_text_face_create(text_engine, &font_desc);
  if (text_face == TA_FONT_FACE_NONE) { return 0; }

  glyph_config.glyph_capacity = 512;
  glyph_config.page_capacity = 4;
  glyph_config.page_width = 512;
  glyph_config.page_height = 512;
  glyph_config.scratch_pixels = 256 * 256;
  text_glyphs = ta_glyph_cache_create(&text_arena, text_engine,
    &glyph_config);
  if (!text_glyphs) { return 0; }

  memset(&icon_desc, 0, sizeof(icon_desc));
  icon_desc.width = ATLAS_WIDTH;
  icon_desc.height = ATLAS_HEIGHT;
  icon_desc.format = TA_TEXTURE_R8;
  icon_desc.native = (void*) atlas_texture;
  if (!backend->vt->create_texture(backend, &icon_desc, &icon_texture)) {
    return 0;
  }
  return create_text_ui();
}


static void render_frame(void) {
  ta_Frame frame;
  ta_PaintStats stats;
  int painted;

  if (!backend || !g_view) { return; }
  {
    int w = (int) g_view.bounds.size.width;
    int h = (int) g_view.bounds.size.height;
    if (w > 0 && h > 0 && (w != view_width || h != view_height)) {
      view_width = w;
      view_height = h;
      ta_metal_resize(metal, view_width, view_height);
    }
  }
  if (text_ui) { ta_text_ui_begin_frame(text_ui); }
  process_frame(ctx, view_width, view_height);
  ta_get_frame(ctx, &frame);
  frame.time = [NSDate timeIntervalSinceReferenceDate];
  frame.flags = TA_FRAME_ALLOW_SKIP;
  painted = backend->vt->submit(backend, &frame, &stats);
  if (painted) { needs_present = 1; }

  if (needs_present) {
    if (backend->vt->present(backend)) { needs_present = 0; }
  }

}


@interface TaushiView : NSView <NSTextInputClient>
@end

@implementation TaushiView {
  NSRange _markedRange;
  NSRange _selectedRange;
  NSMutableAttributedString *_markedText;
}

static NSString *input_string(id value) {
  if ([value isKindOfClass:[NSAttributedString class]]) {
    return [(NSAttributedString*) value string];
  }
  if ([value isKindOfClass:[NSString class]]) {
    return (NSString*) value;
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
    if (ctx && view_scale(g_view) != text_scale) {
      if (!create_text_ui()) {
        fprintf(stderr, "text atlas rebuild failed\n");
      }
    }
  }
}
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event {
  (void) event;
  return YES;
}
- (void)mouseMoved:(NSEvent*)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mousemove(ctx, (int) p.x, (int) p.y);
}
- (void)mouseDragged:(NSEvent*)event { [self mouseMoved:event]; }
- (void)mouseDown:(NSEvent*)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mousedown(ctx, (int) p.x, (int) p.y, TA_MOUSE_LEFT);
}
- (void)mouseUp:(NSEvent*)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mouseup(ctx, (int) p.x, (int) p.y, TA_MOUSE_LEFT);
}
- (void)rightMouseDown:(NSEvent*)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mousedown(ctx, (int) p.x, (int) p.y, TA_MOUSE_RIGHT);
}
- (void)rightMouseUp:(NSEvent*)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mouseup(ctx, (int) p.x, (int) p.y, TA_MOUSE_RIGHT);
}
- (void)otherMouseDown:(NSEvent*)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mousedown(ctx, (int) p.x, (int) p.y, TA_MOUSE_MIDDLE);
}
- (void)otherMouseUp:(NSEvent*)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mouseup(ctx, (int) p.x, (int) p.y, TA_MOUSE_MIDDLE);
}
- (void)scrollWheel:(NSEvent*)event {
  int dy;
  scroll_accum += event.scrollingDeltaY * -30.0;
  dy = (int) scroll_accum;
  if (dy) {
    scroll_accum -= dy;
    ta_input_scroll(ctx, 0, dy);
  }
}
static int key_for_event(NSEvent *event) {
  NSString *chars = event.charactersIgnoringModifiers;
  unichar ch = chars.length > 0 ? [chars characterAtIndex:0] : 0;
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
    default: return 0;
  }
}

- (void)keyDown:(NSEvent*)event {
  NSEventModifierFlags mods = event.modifierFlags;
  NSString *chars = event.charactersIgnoringModifiers;
  unichar ch = chars.length > 0 ? [chars characterAtIndex:0] : 0;
  if (mods & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) {
    if (ch == 'a' || ch == 'A') {
      ta_input_keydown(ctx, TA_KEY_SELECT_ALL);
    } else if (ch == 'c' || ch == 'C') {
      ta_input_keydown(ctx, TA_KEY_COPY);
    } else if (ch == 'x' || ch == 'X') {
      ta_input_keydown(ctx, TA_KEY_CUT);
    } else if (ch == 'v' || ch == 'V') {
      ta_input_keydown(ctx, TA_KEY_PASTE);
    }
    return;
  }
  [self interpretKeyEvents:@[event]];
}
- (void)keyUp:(NSEvent*)event {
  int key = key_for_event(event);
  if (key) { ta_input_keyup(ctx, key); }
}
- (void)flagsChanged:(NSEvent*)event {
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

- (NSArray*)validAttributesForMarkedText {
  return @[];
}

- (NSAttributedString*)attributedSubstringForProposedRange:(NSRange)range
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
  int key = 0;
  if (selector == @selector(moveLeft:)) { key = TA_KEY_LEFT; }
  else if (selector == @selector(moveRight:)) { key = TA_KEY_RIGHT; }
  else if (selector == @selector(moveLeftAndModifySelection:)) {
    key = TA_KEY_LEFT;
  } else if (selector == @selector(moveRightAndModifySelection:)) {
    key = TA_KEY_RIGHT;
  } else if (selector == @selector(moveToBeginningOfLine:)) {
    key = TA_KEY_HOME;
  } else if (selector == @selector(moveToEndOfLine:)) {
    key = TA_KEY_END;
  } else if (selector == @selector(moveToBeginningOfLineAndModifySelection:)) {
    key = TA_KEY_HOME;
  } else if (selector == @selector(moveToEndOfLineAndModifySelection:)) {
    key = TA_KEY_END;
  } else if (selector == @selector(deleteBackward:)) {
    key = TA_KEY_BACKSPACE;
  } else if (selector == @selector(deleteForward:)) {
    key = TA_KEY_DELETE;
  } else if (selector == @selector(insertNewline:)) {
    key = TA_KEY_RETURN;
  } else if (selector == @selector(insertTab:)) {
    key = TA_KEY_TAB;
  } else if (selector == @selector(selectAll:)) {
    key = TA_KEY_SELECT_ALL;
  } else if (selector == @selector(copy:)) {
    key = TA_KEY_COPY;
  } else if (selector == @selector(cut:)) {
    key = TA_KEY_CUT;
  } else if (selector == @selector(paste:)) {
    key = TA_KEY_PASTE;
  } else if (selector == @selector(cancelOperation:)) {
    [self unmarkText];
    key = TA_KEY_ESCAPE;
  } else {
    [super doCommandBySelector:selector];
    return;
  }
  ta_input_keydown(ctx, key);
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


@interface TaushiAppDelegate : NSObject <NSApplicationDelegate>
@property (nonatomic, strong) NSWindow *window;
@end

@implementation TaushiAppDelegate
- (void)tick:(NSTimer*)t {
  (void) t;
  render_frame();
}

- (void)windowDidChangeOcclusionState:(NSNotification*)notification {
  (void) notification;
  needs_present = 1;
}

- (void)applicationDidFinishLaunching:(NSNotification*)notification {
  NSRect frame = NSMakeRect(0, 0, WIDTH, HEIGHT);
  NSMenu *menubar;
  NSMenuItem *appItem;
  NSMenu *appMenu;
  NSMenuItem *quit;
  TaushiView *view;
  (void) notification;

  menubar = [[NSMenu alloc] init];
  appItem = [[NSMenuItem alloc] init];
  appMenu = [[NSMenu alloc] init];
  quit = [[NSMenuItem alloc] initWithTitle:@"Quit"
    action:@selector(terminate:) keyEquivalent:@"q"];
  [menubar addItem:appItem];
  [appMenu addItem:quit];
  appItem.submenu = appMenu;
  [NSApp setMainMenu:menubar];

  self.window = [[NSWindow alloc] initWithContentRect:frame
    styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
      NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable)
    backing:NSBackingStoreBuffered defer:NO];
  [self.window setTitle:@"taushi"];
  [self.window center];
  view = [[TaushiView alloc] initWithFrame:frame];
  g_view = view;
  view_width = WIDTH;
  view_height = HEIGHT;
  [self.window setContentView:view];

  if (!ta_arena_init(&context_arena, context_memory,
      sizeof(context_memory))) {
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
  ctx->text_width = text_width;
  ctx->text_height = text_height;
  ctx->clipboard.user = NULL;
  ctx->clipboard.set_text = clipboard_set;
  ctx->clipboard.get_text = clipboard_get;

  metal = ta_metal_create((__bridge void*) view, WIDTH, HEIGHT, NULL);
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

  [self.window makeKeyAndOrderFront:nil];
  [self.window makeFirstResponder:view];
  [self.window setAcceptsMouseMovedEvents:YES];

  timer = [NSTimer timerWithTimeInterval:1.0 / 60.0
    target:self selector:@selector(tick:) userInfo:nil repeats:YES];
  [[NSRunLoop mainRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
  [NSApp activateIgnoringOtherApps:YES];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:
  (NSApplication*)sender
{
  (void) sender;
  return YES;
}

- (void)applicationWillTerminate:(NSNotification*)notification {
  (void) notification;
  [timer invalidate];
  if (text_ui) {
    ta_text_ui_destroy(text_ui);
    text_ui = NULL;
  }
  if (text_engine) {
    ta_text_engine_destroy(text_engine);
    text_engine = NULL;
  }
  if (text_backend) {
    ta_text_coretext_backend_destroy(text_backend);
    text_backend = NULL;
  }
  if (icon_texture && backend && backend->vt) {
    backend->vt->destroy_texture(backend, icon_texture);
    icon_texture = 0;
  }
  ta_metal_destroy(metal);
  metal = NULL;
  backend = NULL;
  g_view = nil;
}
@end


static TaushiAppDelegate *g_delegate;

int main(int argc, const char *argv[]) {
  (void) argc;
  (void) argv;
  @autoreleasepool {
    NSApplication *app = [NSApplication sharedApplication];
    TaushiAppDelegate *delegate = [[TaushiAppDelegate alloc] init];
    g_delegate = delegate;
    [app setDelegate:delegate];
    [app setActivationPolicy:NSApplicationActivationPolicyRegular];
    [app run];
  }
  return 0;
}
