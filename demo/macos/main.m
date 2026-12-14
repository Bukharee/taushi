#import <Cocoa/Cocoa.h>
#include <dispatch/dispatch.h>
#include <stdio.h>
#include <string.h>
#include "taushi.h"
#include "taushi_glyph_cache.h"
#include "taushi_metal.h"
#include "taushi_text.h"
#include "taushi_text_coretext.h"
#include "taushi_text_ui.h"
#include "taushi_theme.h"
#include "taushi_ui.h"
#include "taushi_accessibility.h"
#include "editor_ui.h"
#include "sf_icons.h"
#include "taushi_spellcheck_macos.h"

#define WIDTH  1280
#define HEIGHT 800

typedef struct {
  ta_TextUi *ui;
} EditorFont;

static _Alignas(16) unsigned char context_memory[4 * 1024 * 1024];
static _Alignas(16) unsigned char text_memory[32 * 1024 * 1024];
static ta_MemoryArena context_arena;
static ta_MemoryArena text_arena;
static ta_Context *ctx;
static ta_MacAccessibility *mac_accessibility;
static ta_MetalBackend *metal;
static ta_Backend *backend;
static ta_TextBackend *text_backend;
static ta_TextEngine *text_engine;
static ta_GlyphCache *text_glyphs;
static ta_FontFaceId text_face_ui;
static ta_FontFaceId text_face_mono;
static EditorFont font_body;
static EditorFont font_small;
static EditorFont font_label;
static EditorFont font_caption;
static EditorFont font_tab;
static EditorFont font_title;
static EditorFont font_mono;
static SfIcons *icons;
static ta_Ui ui;
static ta_UiTheme theme;
static ta_TextService text_service;
static float text_scale;
static NSTimer *timer;
static int view_width = WIDTH;
static int view_height = HEIGHT;
static NSView *g_view;
static int needs_present;
static int idle_streak;
static double scroll_accum;

static void render_frame(void);

/* The display timer is an animation clock, not a polling loop. It runs while
** frames paint (clock-driven component motion, hover animation) and stops
** after a short idle streak. Input events re-arm it, so a static editor sleeps
** instead of waking the CPU and GPU 60 times a second. */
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


static EditorFont *font_for(ta_Font font) {
  if (font == &font_small) { return &font_small; }
  if (font == &font_label) { return &font_label; }
  if (font == &font_caption) { return &font_caption; }
  if (font == &font_tab) { return &font_tab; }
  if (font == &font_title) { return &font_title; }
  if (font == &font_mono) { return &font_mono; }
  return &font_body;
}

static int text_width(ta_Font font, const char *str, int len) {
  EditorFont *f = font_for(font);
  return f->ui ? ta_text_ui_width(f->ui, str, len) : 0;
}

static int text_height(ta_Font font) {
  EditorFont *f = font_for(font);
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

static int editor_draw_text(void *user, ta_Context *context, ta_Font font,
  const char *str, int len, ta_Vec2 pos, ta_Color color, ta_Rect bounds)
{
  EditorFont *f = font_for(font);
  ta_TextService *service = f->ui ? ta_text_ui_service(f->ui) : NULL;
  (void) user;
  if (!service || !service->draw_text) { return 0; }
  return service->draw_text(service->user, context, font, str, len, pos,
    color, bounds);
}

static void editor_draw_icon(void *user, ta_Context *context, int icon,
  ta_Rect rect, ta_Color color)
{
  SfIcons *set = (SfIcons*) user;
  if (icon == TA_UI_ICON_CHECK) { icon = SF_ICON_CHECK; }
  else if (icon == TA_UI_ICON_CHEVRON_DOWN) {
    icon = SF_ICON_CHEVRON_DOWN;
  } else if (icon == TA_UI_ICON_CHEVRON_RIGHT) {
    icon = SF_ICON_CHEVRON_RIGHT;
  }
  sf_icon_draw(context, set, icon, rect, color);
}

static float view_scale(NSView *view) {
  CGFloat scale = view.window ? view.window.backingScaleFactor : 1.0;
  return scale < 1.0 ? 1.0f : (float) scale;
}

static void destroy_editor_font(EditorFont *font) {
  if (font && font->ui) {
    ta_text_ui_destroy(font->ui);
    font->ui = NULL;
  }
}

static int create_editor_font(EditorFont *font, ta_FontFaceId face,
  float size, float scale)
{
  ta_TextUiConfig config;
  destroy_editor_font(font);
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
  if (!create_editor_font(&font_body, text_face_ui, 11.0f, scale) ||
      !create_editor_font(&font_small, text_face_ui, 10.0f, scale) ||
      !create_editor_font(&font_label, text_face_ui, 10.0f, scale) ||
      !create_editor_font(&font_caption, text_face_ui, 8.0f, scale) ||
      !create_editor_font(&font_tab, text_face_ui, 10.0f, scale) ||
      !create_editor_font(&font_title, text_face_ui, 28.0f, scale) ||
      !create_editor_font(&font_mono, text_face_mono, 10.0f, scale)) {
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
  ta_ui_init(&ui, &theme, fonts, editor_draw_icon, icons);
  if (ctx) {
    text_service.user = NULL;
    text_service.draw_text = editor_draw_text;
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

static void render_frame(void) {
  ta_Frame frame;
  ta_PaintStats stats;
  int painted;

  if (!backend || !g_view || !ctx) { return; }
  {
    int w = (int) g_view.bounds.size.width;
    int h = (int) g_view.bounds.size.height;
    if (w > 0 && h > 0 && (w != view_width || h != view_height)) {
      view_width = w;
      view_height = h;
      ta_metal_resize(metal, view_width, view_height);
    }
  }
  if (font_body.ui) { ta_text_ui_begin_frame(font_body.ui); }
  if (font_small.ui) { ta_text_ui_begin_frame(font_small.ui); }
  if (font_label.ui) { ta_text_ui_begin_frame(font_label.ui); }
  if (font_caption.ui) { ta_text_ui_begin_frame(font_caption.ui); }
  if (font_tab.ui) { ta_text_ui_begin_frame(font_tab.ui); }
  if (font_title.ui) { ta_text_ui_begin_frame(font_title.ui); }
  if (font_mono.ui) { ta_text_ui_begin_frame(font_mono.ui); }

  {
    double now = [NSDate timeIntervalSinceReferenceDate];
    ta_set_time(ctx, now);
    ta_begin(ctx);
    /* The view is the popup placement viewport in layout points, so popups
    ** clamp against the same coordinates the UI is drawn in. */
    ta_set_screen_bounds(ctx, ta_rect(0, 0, view_width, view_height));
    editor_ui_frame(ctx, &ui, view_width, view_height);
    ta_end(ctx);
    ta_macos_accessibility_update(mac_accessibility);
    ta_get_frame(ctx, &frame);
    frame.time = now;
  }
  frame.flags = TA_FRAME_ALLOW_SKIP;
  painted = backend->vt->submit(backend, &frame, &stats);
  {
    static int report_stats = -1;
    if (report_stats < 0) {
      report_stats = getenv("TAUSHI_DEMO_STATS") != NULL;
    }
    if (report_stats) {
      ta_PaintStats completed;
      ta_metal_flush(metal);
      if (ta_metal_last_stats(metal, &completed)) { stats = completed; }
      fprintf(stderr, "paint %d status %d tiles %u/%u cmds %u binned %u "
        "max %u over %u hash %.2f paint %.2f wait %.2f submit %.2f draws %u\n",
        painted, stats.status, stats.tiles_painted, stats.tiles_total,
        stats.commands_total, stats.commands_binned,
        stats.max_commands_per_tile, stats.tile_list_overflows,
        stats.hash_time_ms, stats.paint_time_ms, stats.wait_time_ms,
        stats.submit_time_ms, stats.draw_calls);
    }
  }
  if (painted < 0) {
    static int reported_paint_failure;
    if (!reported_paint_failure) {
      fprintf(stderr, "paint submit failed with status %d\n", painted);
      reported_paint_failure = 1;
    }
    idle_streak++;
  }
  if (painted > 0) {
    needs_present = 1;
    idle_streak = 0;
  } else if (painted == 0) {
    idle_streak++;
  }
  if (ta_needs_frame(ctx)) {
    idle_streak = 0;
    start_animation_timer();
  }

  if (needs_present) {
    if (backend->vt->present(backend)) { needs_present = 0; }
  }
  if (idle_streak > 20) { stop_animation_timer(); }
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
    start_animation_timer();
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
- (id)accessibilityFocusedUIElement {
  return ta_macos_accessibility_focused_element(mac_accessibility);
}
- (void)mouseMoved:(NSEvent*)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mousemove(ctx, (int) p.x, (int) p.y);
}
- (void)mouseDragged:(NSEvent*)event { [self mouseMoved:event]; }
- (void)mouseDown:(NSEvent*)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  ta_input_mousedown_ex(ctx, (int) p.x, (int) p.y, TA_MOUSE_LEFT,
    (int) event.clickCount);
}
- (void)mouseUp:(NSEvent*)event {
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
/* Native menu/selector entry points. AppKit may resolve Cmd+Z to `undo:` in
** the responder chain instead of delivering a raw key event. */
- (void)undo:(id)sender {
  (void) sender;
  ta_input_edit(ctx, TA_EDIT_UNDO);
}
- (void)redo:(id)sender {
  (void) sender;
  ta_input_edit(ctx, TA_EDIT_REDO);
}
- (void)rightMouseDown:(NSEvent*)event {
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
  /* Key codes are the stable fallback for shortcuts where AppKit returns no
  ** printable character (Command+Backspace, function keys, and so on). */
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

- (void)keyDown:(NSEvent*)event {
  NSEventModifierFlags mods = event.modifierFlags;
  NSString *chars = event.charactersIgnoringModifiers;
  unichar ch = chars.length > 0 ? [chars characterAtIndex:0] : 0;
  int key = key_for_event(event);
  NSEventModifierFlags command_mods = NSEventModifierFlagCommand |
    NSEventModifierFlagControl | NSEventModifierFlagOption;

  /* Plain navigation/edit keys go through the core key map so widgets such
  ** as sliders and tabs can see key_pressed. Option/Command variants still
  ** fall through to AppKit's semantic selectors. */
  if (!(mods & command_mods)) {
    if (key == TA_KEY_SPACE) {
      ta_input_keydown(ctx, key);
      [self interpretKeyEvents:@[event]];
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
    /* Character lookup covers layout-specific letters; key codes are a
    ** fallback for layouts/events that suppress the character. */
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
      /* Cmd+Z on macOS, Ctrl+Z on the portable key map; Shift is redo. */
      ta_input_edit(ctx, (mods & NSEventModifierFlagShift)
        ? TA_EDIT_REDO : TA_EDIT_UNDO);
      return;
    } else {
      /* Command/Control + arrows and delete are line/word commands. AppKit
      ** still owns the meaning of those keys; we transport the command. */
      ta_EditCommand command = edit_command_for_modified_key(
        key_for_event(event), mods);
      if (command) {
        ta_input_edit(ctx, command);
      }
      return;
    }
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
  ta_EditCommand command = 0;
  /* AppKit has already resolved the user's key bindings here. Send the
  ** semantic edit command directly; there is no second key map to maintain
  ** and no "Backspace plus Alt means word" guess. */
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


@interface TaushiAppDelegate : NSObject <NSApplicationDelegate>
@property (nonatomic, strong) NSWindow *window;
@end

@implementation TaushiAppDelegate
- (void)windowDidChangeOcclusionState:(NSNotification*)notification {
  (void) notification;
  needs_present = 1;
  start_animation_timer();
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
  [self.window setTitle:@"taushi editor mock"];
  [self.window setRestorable:NO];
  [self.window center];
  [self.window setContentSize:NSMakeSize(WIDTH, HEIGHT)];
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
  ta_spellcheck_macos_install(ctx);
  mac_accessibility = ta_macos_accessibility_create((__bridge void*) view,
    ctx);
  if (!mac_accessibility) {
    fprintf(stderr, "accessibility bridge creation failed\n");
    [NSApp terminate:nil];
    return;
  }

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
    if ([[[NSProcessInfo processInfo] arguments] containsObject:@"--raster"]) {
      metal_config.use_compute_paint = TA_METAL_COMPUTE_PAINT_OFF;
    }
    metal = ta_metal_create((__bridge void*) view, WIDTH, HEIGHT,
      &metal_config);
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

  [NSApp activateIgnoringOtherApps:YES];
  [self.window makeKeyAndOrderFront:nil];
  [self.window makeFirstResponder:view];
  [self.window setAcceptsMouseMovedEvents:YES];

  /* Input events wake the animation timer and render once after AppKit has
  ** delivered the event to the view. The timer then stops again when the UI
  ** settles. */
  [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskAny
    handler:^NSEvent*(NSEvent *event) {
      start_animation_timer();
      dispatch_async(dispatch_get_main_queue(), ^{
        render_frame();
      });
      return event;
    }];
  start_animation_timer();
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
  ta_macos_accessibility_destroy(mac_accessibility);
  mac_accessibility = NULL;
  destroy_editor_font(&font_body);
  destroy_editor_font(&font_small);
  destroy_editor_font(&font_label);
  destroy_editor_font(&font_caption);
  destroy_editor_font(&font_tab);
  destroy_editor_font(&font_title);
  destroy_editor_font(&font_mono);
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
