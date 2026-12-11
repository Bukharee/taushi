#import <Cocoa/Cocoa.h>
#include <stdio.h>
#include "taushi.h"
#include "taushi_metal.h"
#include "coretext_text.h"
#include "ui.h"

#define WIDTH  800
#define HEIGHT 600

static unsigned char context_memory[4 * 1024 * 1024];
static ta_MemoryArena context_arena;
static ta_Context *ctx;
static ta_MetalBackend *metal;
static ta_Backend *backend;
static CoreTextText *text;
static float text_scale;
static NSTimer *timer;
static int view_width = WIDTH;
static int view_height = HEIGHT;
static NSView *g_view;
static int needs_present;
static double scroll_accum;


static int text_width(ta_Font font, const char *str, int len) {
  (void) font;
  return coretext_text_width(text, str, len);
}

static int text_height(ta_Font font) {
  (void) font;
  return coretext_text_height(text);
}

static float view_scale(NSView *view) {
  CGFloat scale = view.window ? view.window.backingScaleFactor : 1.0;
  return scale < 1.0 ? 1.0f : (float) scale;
}

/* Rebuild the anti-aliased atlas when the backing scale changes. The new
** textures are created before the old ones are released. */
static int create_text_service(void) {
  CoreTextText *next;
  float scale;
  if (!backend || !g_view) { return 0; }
  scale = view_scale(g_view);
  next = coretext_text_create(backend, scale, 13.0f);
  if (!next) { return 0; }
  coretext_text_destroy(text);
  text = next;
  text_scale = scale;
  if (ctx) { ctx->text = coretext_text_service(text); }
  return 1;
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


@interface TaushiView : NSView
@end

@implementation TaushiView
- (BOOL)isFlipped { return YES; }
- (void)viewDidChangeBackingProperties {
  [super viewDidChangeBackingProperties];
  if (metal) {
    ta_metal_resize(metal, view_width, view_height);
    needs_present = 1;
    if (ctx && view_scale(g_view) != text_scale) {
      if (!create_text_service()) {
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
- (void)keyDown:(NSEvent*)event {
  NSString *chars = event.charactersIgnoringModifiers;
  if ([chars isEqualToString:@"\r"]) {
    ta_input_keydown(ctx, TA_KEY_RETURN);
  } else if ([chars isEqualToString:@"\x7f"]) {
    ta_input_keydown(ctx, TA_KEY_BACKSPACE);
  } else if (event.characters.length > 0) {
    unichar ch = [event.characters characterAtIndex:0];
    if (ch >= 0x20 && ch != 0x7f && !(ch >= 0xf700 && ch <= 0xf8ff)) {
      ta_input_text(ctx, [event.characters UTF8String]);
    }
  }
}
- (void)keyUp:(NSEvent*)event {
  NSString *chars = event.charactersIgnoringModifiers;
  if ([chars isEqualToString:@"\r"]) { ta_input_keyup(ctx, TA_KEY_RETURN); }
  if ([chars isEqualToString:@"\x7f"]) {
    ta_input_keyup(ctx, TA_KEY_BACKSPACE);
  }
}
- (void)flagsChanged:(NSEvent*)event {
  static NSEventModifierFlags last;
  NSEventModifierFlags now = event.modifierFlags;
  struct { NSEventModifierFlags flag; int key; } map[] = {
    { NSEventModifierFlagShift, TA_KEY_SHIFT },
    { NSEventModifierFlagControl, TA_KEY_CTRL },
    { NSEventModifierFlagOption, TA_KEY_ALT }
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

  metal = ta_metal_create((__bridge void*) view, WIDTH, HEIGHT, NULL);
  if (!metal) {
    fprintf(stderr, "ta_metal_create failed\n");
    [NSApp terminate:nil];
    return;
  }
  backend = ta_metal_backend(metal);
  if (!create_text_service()) {
    fprintf(stderr, "text atlas creation failed\n");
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
  coretext_text_destroy(text);
  text = NULL;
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
