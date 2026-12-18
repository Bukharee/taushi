/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#ifndef TAUSHI_UI_H
#define TAUSHI_UI_H

#include "taushi.h"
#include "taushi_theme.h"

/*
** Optional themed component kit built on the public immediate-mode core.
**
** Components take explicit rects instead of owning layout. This keeps them
** usable in editor panels, timelines and popovers without forcing one layout
** model. The theme is data; zero radius/border/shadow tokens remove them.
*/

typedef struct {
  ta_Font body;
  ta_Font small;
  ta_Font label;
  ta_Font title;
  ta_Font mono;
  /* 8px-class face for dense captions. Falls back to label. */
  ta_Font caption;
  /* 12px-class face for tab strips and panel titles. Falls back to label. */
  ta_Font tab;
} ta_UiFonts;

typedef void (*ta_UiIconFn)(void *user, ta_Context *ctx, int icon,
  ta_Rect rect, ta_Color color);

typedef struct {
  const ta_UiTheme *theme;
  ta_UiFonts fonts;
  ta_UiIconFn draw_icon;
  void *icon_user;
} ta_Ui;

enum {
  TA_UI_BUTTON_DEFAULT = 0,
  TA_UI_BUTTON_SECONDARY,
  TA_UI_BUTTON_OUTLINE,
  TA_UI_BUTTON_GHOST,
  TA_UI_BUTTON_DANGER,
  /* Brand-filled primary action (green in the editor theme). */
  TA_UI_BUTTON_BRAND,
  /* Tinted brand secondary action with a brand outline. */
  TA_UI_BUTTON_BRAND_SOFT,
  /* Inset field-like button: transparent at rest, surface hover, raised when
  ** selected. Intended for compact icon/toggle buttons. */
  TA_UI_BUTTON_TOGGLE
};

enum {
  TA_UI_CONTROL_SM = 0,
  TA_UI_CONTROL_MD,
  TA_UI_CONTROL_LG,
  TA_UI_CONTROL_ICON
};

enum {
  TA_UI_DISABLED    = 1u << 0,
  TA_UI_ALIGN_LEFT  = 1u << 1,
  TA_UI_PLAIN       = 1u << 2,
  /* Numeric text fields accept an optional sign, digits and one decimal
  ** point. Parse and clamp the buffer at the call site when it is committed. */
  TA_UI_NUMERIC     = 1u << 3,
  /* Button is in a selected state: it paints the selected surface/text and
  ** exposes checked/selected state to accessibility. */
  TA_UI_SELECTED    = 1u << 4,
  /* Button exposes checked state to accessibility without changing its skin.
  ** Use for stateful action buttons that only recolor their icon. */
  TA_UI_CHECKED     = 1u << 5,
  /* Field value is invalid: paint an error border and publish invalid state. */
  TA_UI_INVALID     = 1u << 6,
  /* Secure/password field: mask the text, suppress copy/cut, spellcheck,
  ** undo history and accessibility value/selection exposure. */
  TA_UI_PASSWORD    = 1u << 7,
  /* Draw a trailing clear action inside the field. */
  TA_UI_CLEAR_BUTTON = 1u << 8,
  /* Draw a trailing copy action inside the field (ignored for passwords). */
  TA_UI_COPY_BUTTON = 1u << 9,
  /* Focusable, selectable and copyable, but editing/clear/undo are refused. */
  TA_UI_READ_ONLY   = 1u << 10
};

enum {
  TA_UI_TEXT_LEFT = 0,
  TA_UI_TEXT_CENTER,
  TA_UI_TEXT_RIGHT
};

/* Host-resolved icon ids. Kept above the demo/editor icon range so a
** component glyph can never collide with a host icon enum. */
enum {
  TA_UI_ICON_CHECK = 1000,
  TA_UI_ICON_CHEVRON_DOWN,
  TA_UI_ICON_CHEVRON_RIGHT,
  TA_UI_ICON_CLOSE,
  TA_UI_ICON_COPY
};

typedef struct {
  /* Visible label. NULL for icon-only buttons. */
  const char *label;
  int icon;
  uint16_t variant;
  uint16_t size;
  uint16_t flags;
  ta_Id id;
  /* Accessibility label when the button has no visible label, or when the
  ** accessible name should be more descriptive than the visible text. */
  const char *accessible_label;
  /* Optional state skin overrides. Alpha 0 means use the theme default. */
  ta_Color selected_fill;
  ta_Color icon_tint;
  /* Optional icon edge in layout units. 0 uses the theme/control default. */
  int icon_size;
} ta_UiButtonDesc;

typedef struct {
  /* Property-style label drawn on the left; NULL for a plain select. */
  const char *label;
  /* Optional accessibility help text. */
  const char *description;
  /* TA_UI_DISABLED disables the control. */
  int flags;
} ta_UiSelectConfig;

typedef struct {
  /* Property-style label drawn on the left; NULL for a bare control. */
  const char *label;
  /* Bit i disables segment i (bits 0..31). */
  unsigned int disabled_segments;
  /* TA_UI_DISABLED disables the whole group. */
  int flags;
  const char *description;
} ta_UiToggleGroupConfig;

/* Custom-drawn interactive target state passed to a draw callback. */
enum {
  TA_UI_STATE_HOVERED  = 1u << 0,
  TA_UI_STATE_SELECTED = 1u << 1,
  TA_UI_STATE_FOCUSED  = 1u << 2,
  TA_UI_STATE_PRESSED  = 1u << 3,
  TA_UI_STATE_DISABLED = 1u << 4
};

typedef void (*ta_UiInteractiveDrawFn)(void *user, ta_Context *ctx,
  const ta_Ui *ui, ta_Rect rect, int state);

/* Number-field configuration. A zero `decimal_separator` means '.', the C
** locale. Set it to ',' to format decimals with a comma. When `label` is
** non-NULL the field is drawn as an inset property row: label on the left,
** value and optional suffix right-aligned, scrub strip over the label. */
typedef struct {
  float minimum;
  float maximum;
  float step;
  int precision;
  int flags;
  char decimal_separator;
  const char *label;
  const char *suffix;
  /* Accessibility name when there is no visible label; falls back to `label`. */
  const char *accessible_label;
  /* Optional accessibility help text. */
  const char *description;
  /* Numeric step exposed to assistive technology. 0 uses `step`, or 1 when
  ** `step` is also zero. */
  float accessible_step;
} ta_UiNumberInputConfig;

/* One row in a menu popup. `value` is the caller's option id; the menu
** commits it when the row is clicked or activated with Enter. A row with a
** non-empty `submenu` opens those items beside the menu instead of committing;
** the submenu lists are caller-owned and must outlive the call. */
enum {
  /* Draw a close icon button in the modal header. */
  TA_UI_MODAL_CLOSE_BUTTON = 1u << 0,
  /* Clicking the scrim outside the card dismisses the modal. */
  TA_UI_MODAL_DISMISS_OUTSIDE = 1u << 1,
  /* Ignore Escape (the caller must dismiss the modal itself). */
  TA_UI_MODAL_NO_ESCAPE = 1u << 2
};

typedef struct {
  /* Full dimmed backdrop rect. Zero uses ta_get_screen_bounds(); if that is
  ** also zero a rect around the card is derived. */
  ta_Rect scrim;
  /* Dialog card rect. The caller draws its body inside this card between
  ** ta_ui_modal_begin() and ta_ui_modal_end(). */
  ta_Rect card;
  const char *title;
  const char *description;
  int flags;
  /* Optional id for the header close button; 0 derives one from the modal id. */
  ta_Id close_id;
} ta_UiModalConfig;

/* Modal dialog primitive with scrim, card frame, optional title/close button,
** accessibility dialog group, background suspension, modal action gating,
** initial focus on the first modal control, Tab focus trap and focus restore.
** Returns 1 while the dialog is open (draw the body and call
** ta_ui_modal_end()); returns 0 when Escape, the close button or a scrim press
** dismissed it this frame. */
int ta_ui_modal_begin(ta_Context *ctx, const ta_Ui *ui, ta_Id id,
  const ta_UiModalConfig *config);
/* Request dismissal from inside the modal body (for example after an action
** button). ta_ui_modal_end() closes the modal and restores focus. */
void ta_ui_modal_dismiss(ta_Context *ctx);
void ta_ui_modal_end(ta_Context *ctx);
int ta_ui_modal_is_open(const ta_Context *ctx);

typedef struct ta_UiMenuItem {
  const char *label;
  int value;
  /* Optional child list. `submenu` must be NULL or point at `submenu_count`
  ** rows. Nested menus stop at TA_MENU_DEPTH levels. */
  const struct ta_UiMenuItem *submenu;
  int submenu_count;
} ta_UiMenuItem;

void ta_ui_init(ta_Ui *ui, const ta_UiTheme *theme, ta_UiFonts fonts,
  ta_UiIconFn draw_icon, void *icon_user);

/*============================================================================
** app layout
**
** Plain rect arithmetic for placing panels and forms: a fixed region plus the
** space left over, a dock with header/sidebar/main/footer, a vertical row
** cursor and a label/control form row. Nothing allocates, and none of it needs
** a context, so it can run before a frame or inside one.
**============================================================================*/

/* Split `bounds` into a fixed-size first region and a second region that takes
** the rest, with `gap` between them. A first size larger than the bounds is
** clamped. Either output may be NULL. */
void ta_ui_split_row(ta_Rect bounds, int gap, int first_size,
  ta_Rect *first, ta_Rect *second);
void ta_ui_split_column(ta_Rect bounds, int gap, int first_size,
  ta_Rect *first, ta_Rect *second);

/* A window frame: a header across the top, a footer across the bottom, a
** sidebar on the left and the main region filling what is left. A size of zero
** omits that region; `gap` separates the ones that are present. */
typedef struct {
  int header;
  int footer;
  int sidebar;
  int gap;
} ta_UiDockSizes;

typedef struct {
  ta_Rect header;
  ta_Rect sidebar;
  ta_Rect main;
  ta_Rect footer;
} ta_UiDock;

void ta_ui_dock(ta_Rect bounds, const ta_UiDockSizes *sizes, ta_UiDock *dock);

/* Center a box of that size in `bounds`, which is how dialogs and empty states
** are placed. The box shrinks to the bounds instead of sticking out. */
ta_Rect ta_ui_center(ta_Rect bounds, int width, int height);

/* Split one form row into a fixed label cell and a control cell that takes the
** rest, with `gap` between them. Either output may be NULL. */
void ta_ui_form_row(ta_Rect row, int label_width, int gap,
  ta_Rect *label, ta_Rect *control);

/* A vertical row cursor: begin on a region, then take one full-width row at a
** time. Rows keep their requested height even past the bottom, so a caller
** that cares can consult ta_ui_stack_room() and scroll or clip instead of
** silently shrinking controls. */
typedef struct {
  ta_Rect bounds;
  int cursor;
  int gap;
} ta_UiStack;

void ta_ui_stack_begin(ta_UiStack *stack, ta_Rect bounds, int gap);
ta_Rect ta_ui_stack_row(ta_UiStack *stack, int height);
/* Everything from the cursor to the bottom, then the cursor sits at the end. */
ta_Rect ta_ui_stack_rest(ta_UiStack *stack);
/* Space consumed so far, and space left, both in pixels. */
int ta_ui_stack_used(const ta_UiStack *stack);
int ta_ui_stack_room(const ta_UiStack *stack);

/* Cursor-driven controls: take the next row from the stack and draw into it,
** so form code never names a rect. The rect-taking components stay available
** for callers that want to place a control somewhere specific. */
int ta_ui_stack_button(ta_Context *ctx, const ta_Ui *ui, ta_UiStack *stack,
  int height, const ta_UiButtonDesc *desc, ta_Rect *rect_out);
/* A themed label plus a text input on the next row; returns the input's change
** flag. The row is split with ta_ui_form_row and the theme gap. */
int ta_ui_stack_form_input(ta_Context *ctx, const ta_Ui *ui, ta_UiStack *stack,
  int height, int label_width, const char *label, char *buffer, int capacity,
  ta_Id id, const char *placeholder, int flags);

/*============================================================================
** overlay scrollbar
**
** A track rect is the hit strip (for example a 14px strip on a panel edge).
** The thumb rests at thumb_size, widens to hover_size on hover/drag, has a
** minimum length, drags with a grab offset outside the track, pages or jumps
** on track press, and supports arrow/page/Home/End keys and accessibility
** set-value/increment/decrement. Overlay scrollbars fade out after a short
** hold and ask for frames through ta_needs_frame while fading.
**============================================================================*/
enum {
  TA_UI_SCROLL_VERTICAL = 0,
  TA_UI_SCROLL_HORIZONTAL
};

enum {
  /* Fade out after use unless hovered or dragging. */
  TA_UI_SCROLLBAR_OVERLAY = 1u << 0,
  /* Track press centers the thumb at the pointer instead of paging. */
  TA_UI_SCROLLBAR_JUMP_ON_TRACK = 1u << 1,
  /* Disable pointer, keyboard and accessibility interaction. */
  TA_UI_SCROLLBAR_DISABLED = 1u << 2
};

typedef struct {
  float *scroll;
  float content_size;
  float view_size;
  int orientation;          /* TA_UI_SCROLL_* */
  int flags;                /* TA_UI_SCROLLBAR_* */
  int thumb_size;           /* resting thickness; 0 = 6 */
  int hover_size;           /* hovered/dragging thickness; 0 = 10 */
  int min_thumb;            /* minimum thumb length; 0 = 24 */
  const char *label;        /* accessibility label; NULL = orientation name */
  ta_Id id;
} ta_UiScrollbarConfig;

/* Pure geometry: thumb rect spans the track's cross axis with the resting
** geometry and the thumb length along the scroll axis. `max_scroll` may be
** NULL. Returns nonzero when the content overflows the view. */
int ta_ui_scrollbar_geometry(const ta_UiScrollbarConfig *config, ta_Rect track,
  ta_Rect *out_thumb, float *max_scroll);
int ta_ui_scrollbar(ta_Context *ctx, const ta_Ui *ui, ta_Rect track,
  const ta_UiScrollbarConfig *config);

/*============================================================================
** splitter
**
** A draggable divider between two panes. `rect` is the hit strip (for example
** an 8px strip centered on the pane boundary); the visible 1px line widens on
** hover/drag with the theme's fast motion. `*size` is the first pane's size in
** pixels and is clamped between minimum_first and total_size - minimum_second.
** The splitter drags 1:1 with the pointer, remembers the grab offset, handles
** lost releases, resets to default_size on double-click (animated unless
** reduced motion is set), steps with arrows (Shift = coarse), jumps with
** Home/End, and exposes a SEPARATOR accessibility node with range actions.
**============================================================================*/
enum {
  /* Vertical divider: panes sit side by side and resize horizontally. */
  TA_UI_SPLIT_VERTICAL = 0,
  /* Horizontal divider: panes stack and resize vertically. */
  TA_UI_SPLIT_HORIZONTAL
};

enum {
  TA_UI_SPLITTER_DISABLED = 1u << 0,
  /* Keep the divider out of the Tab order; pointer and accessibility range
  ** actions still work. */
  TA_UI_SPLITTER_NO_TAB_STOP = 1u << 1
};

/* Extra return bit on ta_ui_splitter(): the size changed because of a user
** action (drag, key, double-click reset, accessibility), not layout clamp. */
#define TA_UI_SPLITTER_USER_CHANGE (1 << 8)

typedef struct {
  float *size;
  float total_size;
  float minimum_first;
  float minimum_second;
  float default_size;       /* double-click reset; <= 0 keeps current size */
  float step;               /* keyboard fine step; 0 = 8 */
  int orientation;          /* TA_UI_SPLIT_VERTICAL / HORIZONTAL */
  int flags;                /* TA_UI_SPLITTER_* */
  const char *label;        /* accessibility label; NULL = "Resize panes" */
  ta_Id id;
} ta_UiSplitterConfig;

int ta_ui_splitter(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const ta_UiSplitterConfig *config);

/*============================================================================
** toast region
**
** Caller-owned fixed-capacity toast queue (up to 3 visible). Pushing an
** existing id or identical text refreshes/coalesces the entry. Drawing stacks
** pills bottom-up inside `bounds`, fades/slides them in and out, pauses expiry
** while hovered, publishes STATUS/ALERT nodes with live-region announcements
** and returns an activated action button's toast id through `result`.
**============================================================================*/
#define TA_UI_TOAST_CAPACITY 3
#define TA_UI_TOAST_TEXT_CAPACITY 96
#define TA_UI_TOAST_ACTION_CAPACITY 24

typedef struct {
  ta_Id id;
  char text[TA_UI_TOAST_TEXT_CAPACITY];
  char action_label[TA_UI_TOAST_ACTION_CAPACITY];
  int politeness;
  double duration;
  double start_time;
  double end_time;
  int ending;
  int announced;
  int active;
} ta_UiToastEntry;

typedef struct {
  ta_UiToastEntry entries[TA_UI_TOAST_CAPACITY];
  int count;
  double last_time;
  int has_last_time;
} ta_UiToasts;

typedef struct {
  /* Toast id whose action button was activated this frame, or 0. */
  ta_Id activated_action;
} ta_UiToastResult;

void ta_ui_toasts_init(ta_UiToasts *toasts);
/* Queue or refresh a toast. `duration` <= 0 uses 2.4 seconds. `politeness` is
** TA_ACCESSIBILITY_LIVE_POLITE or ASSERTIVE. Returns 1 when queued. */
int ta_ui_toast_push(ta_UiToasts *toasts, const ta_Context *ctx, ta_Id id,
  const char *text, const char *action_label, double duration,
  int politeness);
int ta_ui_toasts_needs_frame(const ta_UiToasts *toasts);
void ta_ui_toasts_draw(ta_Context *ctx, const ta_Ui *ui, ta_UiToasts *toasts,
  ta_Rect bounds, ta_UiToastResult *result);

/* primitive drawing (usable by editor-specific widgets) */
void ta_ui_round_rect(ta_Context *ctx, ta_Rect rect, float radius,
  ta_Color color);
/* Vertical multi-stop gradient banded into a few rounded-rect commands.
** Stops are evenly spaced from top to bottom; radius rounds the silhouette
** and may be zero for a plain gradient fill. */
void ta_ui_vertical_gradient(ta_Context *ctx, ta_Rect rect, float radius,
  const ta_Color *stops, int stop_count);
/* Focus rings are outlines, not a filled rect behind the control. A filled
** ring under a translucent field tints the whole value surface. */
void ta_ui_focus_outline(ta_Context *ctx, ta_Rect rect, float radius,
  int thickness, ta_Color color);
void ta_ui_circle_ring(ta_Context *ctx, ta_Rect rect, int thickness,
  ta_Color color);
void ta_ui_frame(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  ta_Color fill, ta_Color border, float radius, int border_width);
void ta_ui_shadow(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  float radius);
void ta_ui_label(ta_Context *ctx, const ta_Ui *ui, ta_Font font,
  ta_Rect rect, const char *text, ta_Color color, int align);
void ta_ui_icon(ta_Context *ctx, const ta_Ui *ui, int icon,
  ta_Rect rect, ta_Color color);

/* components */
int ta_ui_button(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const ta_UiButtonDesc *desc);
int ta_ui_icon_button(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  int icon, int variant, int flags, ta_Id id);
/* Icon button with an accessibility label. Same behavior as ta_ui_button with
** an icon-only descriptor. */
int ta_ui_icon_button_ex(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  int icon, int variant, int flags, ta_Id id, const char *accessible_label);
/* Custom-drawn single-target control with the same pointer, keyboard, focus,
** and accessibility contract as a button. The callback draws the visual
** content; this wrapper handles hover/press/focus state, Enter/Space and
** accessibility press activation, the focus ring and the button node. */
int ta_ui_interactive(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  ta_Id id, const char *label, const char *value, int selected, int flags,
  float focus_radius, ta_UiInteractiveDrawFn draw, void *user);
/* Single-line field options. `accessible_label` names the control when there
** is no visible label (falling back to the placeholder); `description` is
** published as accessibility help. */
typedef struct {
  const char *placeholder;
  const char *accessible_label;
  const char *description;
  int flags;
} ta_UiTextInputConfig;

int ta_ui_text_input(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  char *buffer, int capacity, ta_Id id, const char *placeholder, int flags);
int ta_ui_text_input_ex(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  char *buffer, int capacity, ta_Id id,
  const ta_UiTextInputConfig *config);
/* Password field convenience wrapper: masked text, no copy/cut/history and
** redacted accessibility value. Pass TA_UI_CLEAR_BUTTON to add a clear action. */
int ta_ui_password_input(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  char *buffer, int capacity, ta_Id id, const char *placeholder, int flags);
/* Themed multi-line editor. Draws the theme field frame and focus ring, then
** hands editing and text rendering to ta_text_editor_ex. `state` is the
** caller-owned ta_TextEditorState described in taushi.h; zero it once and
** keep it with `buffer`. The placeholder shows while empty and unfocused. */
int ta_ui_text_area(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  char *buffer, int capacity, ta_TextEditorState *state, ta_Id id,
  const char *placeholder, int flags);
/* Numeric field with range, step and commit-on-submit/blur. `buffer` is
** caller-owned scratch storage that persists while the field is edited.
** Dragging the left 32px strip scrubs the value by horizontal delta * step
** (Shift 0.1x, Alt 10x); clicking the rest of the field still edits text.
** Escape restores the last committed model value. */
int ta_ui_number_input(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  float *value, float minimum, float maximum, float step, int precision,
  char *buffer, int capacity, ta_Id id, int flags);
/* Locale-aware number field. Both '.' and the configured separator are
** accepted while editing; the committed display uses the configured
** separator. Scrub and Escape behavior match ta_ui_number_input. */
int ta_ui_number_input_ex(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  float *value, const ta_UiNumberInputConfig *config,
  char *buffer, int capacity, ta_Id id);
/* Segmented choice control. The selected segment keeps the radio role and the
** whole control sits inside one accessibility group node. */
int ta_ui_toggle_group(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, const char *const *labels, int count, int *selected,
  ta_Id id);
/* Toggle group with per-segment disabled bits, whole-group disabled flag and
** an optional accessibility description. Disabled segments are skipped by
** pointer, keyboard navigation and accessibility actions. */
int ta_ui_toggle_group_ex(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int count, int *selected, ta_Id id,
  const ta_UiToggleGroupConfig *config);
int ta_ui_radio(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, int *selected, int value);
/* One row of a radio group. The whole `rect` is the hit target. Values may be
** any distinct integers; group navigation does not assume contiguous values. */
typedef struct {
  ta_Rect rect;
  const char *label;
  int value;
} ta_UiRadioItem;
/* Draw caller-laid-out radio rows as one keyboard group. Up/Left select the
** previous row, Down/Right the next (wrapping), Home/End the first/last. The
** selected or focused row is the single Tab stop, and focus follows selection.
** `id` identifies the group; pass 0 to derive it from `selected`. Item values
** must be distinct. */
int ta_ui_radio_group(ta_Context *ctx, const ta_Ui *ui,
  const ta_UiRadioItem *items, int count, int *selected, ta_Id id);
int ta_ui_slider(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, float *value, float min, float max, const char *suffix,
  int precision);
/* Legacy inline slider with TA_UI_SLIDER_DISABLED and future slider flags. */
int ta_ui_slider_flags(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, float *value, float min, float max, const char *suffix,
  int precision, int flags);

enum {
  /* Draw nine tick marks and a thumb while hovered or focused. */
  TA_UI_SLIDER_HASHMARKS = 1u << 0,
  /* Disable interaction, focus and keyboard/accessibility actions. */
  TA_UI_SLIDER_DISABLED = 1u << 1
};


typedef struct {
  float minimum;
  float maximum;
  float step;               /* 0 = continuous */
  const char *suffix;
  int precision;
  int flags;
  /* Optional accessibility help text. */
  const char *description;
} ta_UiSliderConfig;
/* Bare slider/scrubber for custom surfaces such as a playback progress bar,
** a timeline zoom control or a ruler. It has no label/value text inside the
** track; the label is published to accessibility. Track and thumb sizes are
** in layout units; zero sizes use 4px and no thumb. Zero colors use theme
** tokens. `visible_minimum..visible_maximum`, when set, is the sub-range the
** pointer maps onto while keyboard Home/End and accessibility still use the
** full minimum..maximum range (for scrollable surfaces such as a ruler). */
typedef struct {
  float minimum;
  float maximum;
  float step;
  const char *label;
  int track_height;
  int thumb_size;
  ta_Color track_color;
  ta_Color fill_color;
  ta_Color thumb_color;
  float visible_minimum;
  float visible_maximum;
  uint16_t flags;
  const char *description;
  /* Value precision for the accessibility text; negative uses 2 decimals. */
  int precision;
  int disabled;
} ta_UiScrubberConfig;

enum {
  /* Keep input, focus and accessibility behavior but let the caller paint the
  ** surface (for example a timeline ruler). */
  TA_UI_SCRUBBER_HIDE_TRACK = 1u << 0
};

/* Label-inside slider used by property panels. The label sits left, the value
** is right-aligned and the filled track carries the state. */
int ta_ui_slider_ex(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, float *value, const ta_UiSliderConfig *config,
  ta_Id id);
int ta_ui_scrubber(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  float *value, const ta_UiScrubberConfig *config, ta_Id id);
int ta_ui_color_input(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, char *hex, int capacity, ta_Id id);
int ta_ui_checkbox(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, int *checked);
int ta_ui_tabs_width(ta_Context *ctx, const ta_Ui *ui,
  const char *const *labels, int count);
/* Rows are children of one tab-group accessibility node and keep the tab
** role and selected state. */
int ta_ui_tabs(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int count, int *active);
int ta_ui_select(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int count, int *selected, ta_Id id);
/* Same select with a muted property label on the left and the committed value
** right-aligned. The popup, keyboard model and accessibility node are
** identical to ta_ui_select. */
int ta_ui_select_labeled(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, const char *const *labels, int count, int *selected,
  ta_Id id);
/* Select with optional label, accessibility description and TA_UI_DISABLED. */
int ta_ui_select_ex(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *const *labels, int count, int *selected, ta_Id id,
  const ta_UiSelectConfig *config);
/* A labelled menu button with a modal popup list. Returns nonzero when an item
** commits and writes its value to `chosen`; returns zero when cancelled or
** still open. A row with a `submenu` opens child rows beside it instead of
** committing; Right or hover opens, Left or Escape unwinds one level. The
** whole chain is one core root, so panels cannot clip it. The opener is a
** popup button and visible rows are option children of one list node. */
int ta_ui_menu(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *label, const ta_UiMenuItem *items, int count, int *chosen,
  ta_Id id);
/* Reveal a themed tooltip after the pointer rests over `target` for `delay`
** seconds. Time comes from ta_set_time(); there is no hidden clock. The
** tooltip is a non-interactive overlay root: it draws above the UI, never
** takes focus or pointer input, and hides on leave or any input. `id` must be
** stable while the same target is hovered. */
void ta_ui_tooltip(ta_Context *ctx, const ta_Ui *ui, ta_Rect target,
  const char *text, ta_Id id, double delay);
/* Section header customization. Zero-initialized options use the default
** label font, chevron icons and theme padding. `open_icon`/`closed_icon` can
** select host icons (for example plus/minus); `hover_bleed` extends the hover
** surface past the row edges; `label_always_bright` keeps the title in the
** primary text color. */
typedef struct {
  ta_Font font;
  int open_icon;
  int closed_icon;
  int hover_bleed;
  int label_always_bright;
  int icon_inset;
  int icon_size;
  /* Place the disclosure icon right after the measured title instead of at
  ** the row's trailing edge. */
  int icon_follows_title;
  int icon_gap;
} ta_UiSectionHeaderOptions;
/* Publishes a heading node that keeps the disclosure state and press action. */
int ta_ui_section_header(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *title, int *open, ta_Id id);
int ta_ui_section_header_ex(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *title, int *open, ta_Id id,
  const ta_UiSectionHeaderOptions *options);
void ta_ui_badge(ta_Context *ctx, const ta_Ui *ui, ta_Rect rect,
  const char *text, ta_Color bg, ta_Color fg);

#endif
