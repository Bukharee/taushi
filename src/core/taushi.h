/*
** Copyright (c) 2024 rxi
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `taushi.c` for details.
*/

#ifndef TAUSHI_H
#define TAUSHI_H

#include "taushi_types.h"
#include "taushi_display.h"
#include "taushi_memory.h"

#define TA_VERSION "0.1.0"

#define TA_COMMAND_CAPACITY    4096
#define TA_GLYPH_CAPACITY      8192
#define TA_VERTEX_CAPACITY     4096
#define TA_TEXTURE_CAPACITY    64
#define TA_ROOTLIST_SIZE       32
#define TA_ROOTSTACK_SIZE      16
#define TA_CONTAINERSTACK_SIZE 32
#define TA_CLIPSTACK_SIZE      32
#define TA_IDSTACK_SIZE        32
#define TA_LAYOUTSTACK_SIZE    16
#define TA_COMPOSITIONSTACK_SIZE 16
#define TA_CONTAINERPOOL_SIZE  48
#define TA_TREENODEPOOL_SIZE   48
#define TA_MAX_WIDTHS          16
#define TA_REAL                float
#define TA_REAL_FMT            "%.3g"
#define TA_SLIDER_FMT          "%.2f"
#define TA_MAX_FMT             127

#define ta_stack(element_type, capacity) \
  struct { int idx; element_type items[capacity]; }
#define ta_min(first, second)  ((first) < (second) ? (first) : (second))
#define ta_max(first, second)  ((first) > (second) ? (first) : (second))
#define ta_clamp(value, low, high) ta_min(high, ta_max(low, value))

enum {
  TA_CLIP_PART = 1,
  TA_CLIP_ALL
};

enum {
  TA_COLOR_TEXT,
  TA_COLOR_BORDER,
  TA_COLOR_WINDOWBG,
  TA_COLOR_TITLEBG,
  TA_COLOR_TITLETEXT,
  TA_COLOR_PANELBG,
  TA_COLOR_BUTTON,
  TA_COLOR_BUTTONHOVER,
  TA_COLOR_BUTTONFOCUS,
  TA_COLOR_BASE,
  TA_COLOR_BASEHOVER,
  TA_COLOR_BASEFOCUS,
  TA_COLOR_SCROLLBASE,
  TA_COLOR_SCROLLTHUMB,
  TA_COLOR_SELECTION,
  TA_COLOR_CARET,
  TA_COLOR_SPELL_ERROR,
  TA_COLOR_MAX
};

enum {
  TA_ICON_CLOSE = 1,
  TA_ICON_CHECK,
  TA_ICON_COLLAPSED,
  TA_ICON_EXPANDED,
  TA_ICON_MAX
};

enum {
  TA_RES_ACTIVE       = (1 << 0),
  TA_RES_SUBMIT       = (1 << 1),
  TA_RES_CHANGE       = (1 << 2)
};

enum {
  TA_OPT_ALIGNCENTER  = (1 << 0),
  TA_OPT_ALIGNRIGHT   = (1 << 1),
  TA_OPT_NOINTERACT   = (1 << 2),
  TA_OPT_NOFRAME      = (1 << 3),
  TA_OPT_NORESIZE     = (1 << 4),
  TA_OPT_NOSCROLL     = (1 << 5),
  TA_OPT_NOCLOSE      = (1 << 6),
  TA_OPT_NOTITLE      = (1 << 7),
  TA_OPT_HOLDFOCUS    = (1 << 8),
  TA_OPT_AUTOSIZE     = (1 << 9),
  TA_OPT_POPUP        = (1 << 10),
  TA_OPT_CLOSED       = (1 << 11),
  TA_OPT_EXPANDED     = (1 << 12),
  /* Single-line text boxes accept only an optional sign, digits and one
  ** decimal point. Intermediate values such as "", "-", or "1." stay valid
  ** while editing; callers parse the buffer when they need a number. Use
  ** ta_textbox_raw_ex to accept a locale decimal separator as well. */
  TA_OPT_NUMERIC      = (1 << 13),
  /* Register this control as a Tab stop. Widgets set this explicitly so
  ** scrollbars, resize handles and custom hit regions are not tab stops. */
  TA_OPT_FOCUSABLE    = (1 << 14),
  /* Allow interaction while a modal popup is open. Only the popup contents
  ** and its opener should use this. */
  TA_OPT_POPUP_CHILD  = (1 << 15),
  /* A root that draws above other roots but never becomes the hover root.
  ** Tooltips and other decorative overlays use this so they cannot steal
  ** pointer input from the UI underneath. */
  TA_OPT_NOINPUT      = (1 << 16),
  /* Do not run the host spellcheck service for this field. Numeric fields
  ** always skip it; use this for names, identifiers and search fields. */
  TA_OPT_NOSPELLCHECK = (1 << 17),
  /* Secure/password field: render bullets, suppress copy/cut, spellcheck,
  ** undo history, accessibility text and selection ranges, and ignore
  ** accessibility set-value requests. */
  TA_OPT_SECURE      = (1 << 18),
  /* Focusable and selectable/copyable, but edits, cuts, pastes, undo/redo
  ** and accessibility SetValue are refused. */
  TA_OPT_READ_ONLY   = (1 << 19)
};

enum {
  TA_MOUSE_LEFT       = (1 << 0),
  TA_MOUSE_RIGHT      = (1 << 1),
  TA_MOUSE_MIDDLE     = (1 << 2)
};

/* Pointer shape requested by the hovered control for this frame. Hosts read
** it after ta_end and map it to their platform cursor. */
enum {
  TA_CURSOR_DEFAULT = 0,
  TA_CURSOR_HAND,
  TA_CURSOR_TEXT,
  TA_CURSOR_HORIZONTAL_RESIZE,
  TA_CURSOR_VERTICAL_RESIZE,
  TA_CURSOR_CROSSHAIR,
  TA_CURSOR_GRAB,
  TA_CURSOR_GRABBING
};

enum {
  TA_KEY_SHIFT        = (1 << 0),
  TA_KEY_CTRL         = (1 << 1),
  TA_KEY_ALT          = (1 << 2),
  TA_KEY_SUPER        = (1 << 3),
  TA_KEY_BACKSPACE    = (1 << 4),
  TA_KEY_RETURN       = (1 << 5),
  TA_KEY_LEFT         = (1 << 6),
  TA_KEY_RIGHT        = (1 << 7),
  TA_KEY_HOME         = (1 << 8),
  TA_KEY_END          = (1 << 9),
  TA_KEY_DELETE       = (1 << 10),
  TA_KEY_ESCAPE       = (1 << 11),
  TA_KEY_TAB          = (1 << 12),
  TA_KEY_SELECT_ALL   = (1 << 13),
  TA_KEY_COPY         = (1 << 14),
  TA_KEY_CUT          = (1 << 15),
  TA_KEY_PASTE        = (1 << 16),
  TA_KEY_UP           = (1 << 17),
  TA_KEY_DOWN         = (1 << 18),
  TA_KEY_SPACE        = (1 << 19),
  TA_KEY_PAGE_UP      = (1 << 20),
  TA_KEY_PAGE_DOWN    = (1 << 21),
  TA_KEY_UNDO         = (1 << 22),
  TA_KEY_REDO         = (1 << 23)
};

#define TA_INPUT_TEXT_CAPACITY 256
#define TA_CLIPBOARD_TEXT_CAPACITY 512
#define TA_COMPOSITION_TEXT_CAPACITY 256
#define TA_EDIT_EVENT_CAPACITY 128
#define TA_FOCUS_ORDER_CAPACITY 128
#define TA_TYPE_AHEAD_CAPACITY 32
/* Consecutive keystrokes reset after this many idle frames. */
#define TA_TYPE_AHEAD_FRAMES 30
/* Maximum open menu levels: the root list plus nested submenus. */
#define TA_MENU_DEPTH 4
#define TA_TEXTBOX_HISTORY_CAPACITY 32
#define TA_TEXTBOX_HISTORY_TEXT_CAPACITY 1024
#define TA_TEXTBOX_HISTORY_COALESCE_LIMIT 64
#define TA_ACCESSIBILITY_NODE_CAPACITY 256
#define TA_ACCESSIBILITY_LABEL_CAPACITY 128
#define TA_ACCESSIBILITY_VALUE_CAPACITY 128
#define TA_ACCESSIBILITY_DESCRIPTION_CAPACITY 128
#define TA_ACCESSIBILITY_ANNOUNCEMENT_CAPACITY 4
#define TA_ACCESSIBILITY_ACTION_CAPACITY 8
/* Open container nodes tracked per frame. Deeper nesting is reported as
** truncated instead of overflowing the fixed stack. */
#define TA_ACCESSIBILITY_GROUP_DEPTH 16
#define TA_TAB_MOTION_CAPACITY 8
#define TA_SLIDER_MOTION_CAPACITY 16
#define TA_TOGGLE_MOTION_CAPACITY 8
#define TA_SCROLLBAR_STATE_CAPACITY 8
#define TA_SPLITTER_STATE_CAPACITY 8
#define TA_SCROLLBAR_HOLD_SECONDS 0.75
#define TA_SCROLLBAR_FADE_SECONDS 0.28
#define TA_SCROLLBAR_WIDEN_SECONDS 0.12

typedef struct {
  const void *key;
  int dragging;
  float grab_offset;
  double last_use_time;
  float last_scroll;
  int has_last_scroll;
  int overlay;
  int hovering;
  double width_start;
  float width_from;
  float width_to;
} ta_UiScrollbarState;

typedef struct {
  const void *key;
  int dragging;
  int start_pointer;
  float start_size;
  int hovering;
  double anim_start;
  double anim_until;
  double width_start;
  float width_from;
  float width_to;
  float width_duration;
  int reset_active;
  float reset_from;
  float reset_to;
  double reset_start;
  double reset_duration;
} ta_UiSplitterState;

typedef struct {
  const void *key;
  int to_index;
  int count;
  ta_Rect from_rect;
  ta_Rect current_rect;
  double start_time;
  double duration;
} ta_TabMotionState;

typedef struct {
  const void *key;
  float from_pct;
  float to_pct;
  float current_pct;
  double start_time;
  double duration;
} ta_SliderMotionState;

typedef struct {
  const void *key;
  int to_index;
  int count;
  ta_Rect from_rect;
  ta_Rect current_rect;
  double start_time;
  double duration;
} ta_ToggleMotionState;

/*
** Ordered semantic edit commands. Hosts translate platform key bindings into
** these commands; text controls apply them in arrival order. Do not encode
** "Option+Delete" as a Backspace bit plus a modifier guess.
*/
typedef enum {
  TA_EDIT_INSERT_TEXT = 1,
  TA_EDIT_BACKSPACE,
  TA_EDIT_DELETE,
  TA_EDIT_DELETE_WORD_BACKWARD,
  TA_EDIT_DELETE_WORD_FORWARD,
  TA_EDIT_DELETE_TO_LINE_START,
  TA_EDIT_DELETE_TO_LINE_END,
  TA_EDIT_MOVE_LEFT,
  TA_EDIT_MOVE_RIGHT,
  TA_EDIT_MOVE_WORD_LEFT,
  TA_EDIT_MOVE_WORD_RIGHT,
  TA_EDIT_MOVE_LINE_START,
  TA_EDIT_MOVE_LINE_END,
  TA_EDIT_SELECT_ALL,
  TA_EDIT_COPY,
  TA_EDIT_CUT,
  TA_EDIT_PASTE,
  TA_EDIT_UNDO,
  TA_EDIT_REDO,
  TA_EDIT_SUBMIT,
  TA_EDIT_CANCEL,
  TA_EDIT_TAB,
  TA_EDIT_INCREMENT,
  TA_EDIT_DECREMENT,
  TA_EDIT_PAGE_INCREMENT,
  TA_EDIT_PAGE_DECREMENT,
  /* Enter in a text editor inserts a line break. A single-line text box
  ** treats this command as a submit so existing field behaviour is unchanged.
  ** TA_EDIT_SUBMIT stays the explicit commit command for both controls. */
  TA_EDIT_INSERT_NEWLINE,
  /* Vertical and document motion. Number fields interpret the vertical
  ** commands as increment/decrement so the key map stays shared. */
  TA_EDIT_MOVE_UP,
  TA_EDIT_MOVE_DOWN,
  TA_EDIT_MOVE_DOCUMENT_START,
  TA_EDIT_MOVE_DOCUMENT_END,
  TA_EDIT_MOVE_PAGE_UP,
  TA_EDIT_MOVE_PAGE_DOWN
} ta_EditCommand;

enum {
  TA_EDIT_FLAG_SHIFT = 1 << 0,
  TA_EDIT_FLAG_ALT = 1 << 1
};

typedef struct {
  int command;
  int flags;
  int text_offset;
  int text_length;
} ta_EditEvent;

/* Optional handler a numeric field installs around a text box call so step
** commands are applied at their position in the ordered edit queue, between
** any surrounding typing or deletion events. It formats the buffer and moves
** the caret; returning nonzero reports a value change. */
typedef int (*ta_NumericStepHook)(void *user, int command, int flags,
  char *buffer, int capacity, uint32_t *cursor, uint32_t *anchor);


typedef struct ta_Context ta_Context;
typedef unsigned ta_Id;
typedef TA_REAL ta_Real;
typedef void* ta_Font;

/*
** Portable accessibility roles. The core only describes roles, bounds, labels,
** values and states; each platform host maps them to its native objects.
*/
enum {
  TA_ACCESSIBILITY_ROLE_NONE = 0,
  TA_ACCESSIBILITY_ROLE_BUTTON,
  TA_ACCESSIBILITY_ROLE_CHECKBOX,
  TA_ACCESSIBILITY_ROLE_RADIO_BUTTON,
  TA_ACCESSIBILITY_ROLE_TEXT_FIELD,
  TA_ACCESSIBILITY_ROLE_SLIDER,
  TA_ACCESSIBILITY_ROLE_TAB,
  TA_ACCESSIBILITY_ROLE_DISCLOSURE,
  TA_ACCESSIBILITY_ROLE_POPUP_BUTTON,
  TA_ACCESSIBILITY_ROLE_OPTION,
  /* Container roles. Register these with ta_accessibility_open_group() so
  ** their children stay ordered and reachable. */
  TA_ACCESSIBILITY_ROLE_GROUP,
  TA_ACCESSIBILITY_ROLE_ROW,
  TA_ACCESSIBILITY_ROLE_LIST,
  TA_ACCESSIBILITY_ROLE_TABLE,
  TA_ACCESSIBILITY_ROLE_TAB_GROUP,
  TA_ACCESSIBILITY_ROLE_HEADING,
  /* Additional roles for richer host surfaces. Existing widget roles above
  ** stay stable so hosts and tests can rely on them. */
  TA_ACCESSIBILITY_ROLE_DIALOG,
  TA_ACCESSIBILITY_ROLE_ALERT_DIALOG,
  TA_ACCESSIBILITY_ROLE_ALERT,
  TA_ACCESSIBILITY_ROLE_STATUS,
  TA_ACCESSIBILITY_ROLE_PROGRESS_BAR,
  TA_ACCESSIBILITY_ROLE_SWITCH,
  TA_ACCESSIBILITY_ROLE_SPIN_BUTTON,
  TA_ACCESSIBILITY_ROLE_COMBOBOX,
  TA_ACCESSIBILITY_ROLE_LISTBOX,
  TA_ACCESSIBILITY_ROLE_MENU,
  TA_ACCESSIBILITY_ROLE_MENU_ITEM,
  TA_ACCESSIBILITY_ROLE_MENU_ITEM_CHECKBOX,
  TA_ACCESSIBILITY_ROLE_MENU_ITEM_RADIO,
  TA_ACCESSIBILITY_ROLE_TAB_PANEL,
  TA_ACCESSIBILITY_ROLE_TOOLBAR,
  TA_ACCESSIBILITY_ROLE_SEARCH_FIELD,
  TA_ACCESSIBILITY_ROLE_MULTILINE_TEXT_FIELD,
  TA_ACCESSIBILITY_ROLE_LINK,
  TA_ACCESSIBILITY_ROLE_STATIC_TEXT,
  TA_ACCESSIBILITY_ROLE_COLOR_WELL,
  TA_ACCESSIBILITY_ROLE_SEPARATOR
};

/* Live-region politeness for nodes and announcements. */
enum {
  TA_ACCESSIBILITY_LIVE_OFF = 0,
  TA_ACCESSIBILITY_LIVE_POLITE,
  TA_ACCESSIBILITY_LIVE_ASSERTIVE
};

/*
** One node in the per-frame accessibility registry. Storage is fixed in
** `ta_Context`; registration never allocates. Strings are UTF-8, truncated at
** a code-point boundary to their fixed capacities.
*/
typedef struct {
  ta_Id id;
  int role;
  ta_Rect bounds;
  char label[TA_ACCESSIBILITY_LABEL_CAPACITY];
  char value[TA_ACCESSIBILITY_VALUE_CAPACITY];
  int is_focused;
  int is_disabled;
  int is_checked;
  int is_selected;
  int is_expanded;
  int has_numeric_value;
  double numeric_value;
  double numeric_minimum;
  double numeric_maximum;
  /* Registry index of the containing node, or -1 for a root. Indices are
  ** stable within a frame because registration only appends to the fixed
  ** pool and re-registering an id updates its slot in place. */
  int parent;
  /* Text fields publish caret and selection as UTF-8 byte offsets into
  ** `value`, matching every other text offset in taushi. Hosts convert them
  ** to their native text units. */
  int has_text_selection;
  int text_caret;
  int text_selection_start;
  int text_selection_end;
  /* Help text exposed as the platform description/help attribute. */
  char description[TA_ACCESSIBILITY_DESCRIPTION_CAPACITY];
  /* Numeric step for sliders, scrubbers and spin buttons. */
  int has_numeric_step;
  double numeric_step;
  /* State flags and relations. */
  int is_read_only;
  int is_invalid;
  int is_required;
  int is_busy;
  int is_modal;
  int is_mixed;
  int has_popup;
  int live;
  int has_active_descendant;
  ta_Id active_descendant;
  int position_in_set;
  int size_of_set;
} ta_AccessibilityNode;

/* One live-region announcement queued for the host. Announcements are cleared
** at ta_begin() and stay readable after ta_end(). */
typedef struct {
  char text[TA_ACCESSIBILITY_LABEL_CAPACITY];
  int politeness;
} ta_AccessibilityAnnouncement;

/* A host action waiting for the next frame to consume. */
typedef struct {
  ta_Id id;
  int kind;
  char value[TA_ACCESSIBILITY_VALUE_CAPACITY];
  /* Increment/decrement requests coalesce; the widget applies this many
  ** steps at once. Press and set-value leave it zero. */
  int repeat_count;
} ta_AccessibilityAction;


typedef struct {
  uint32_t command_capacity;
  uint32_t glyph_capacity;
  uint32_t vertex_capacity;
  uint32_t texture_capacity;
} ta_ContextConfig;

typedef struct { ta_Id id; int last_update; } ta_PoolItem;

/*
** Text and icons are platform services. The core measures text through
** `text_width`/`text_height` during layout and calls this service when it is
** time to emit drawing. A service appends glyphs/textures to the current
** display list; it does not render.
*/
typedef struct {
  void *user;
  int (*draw_text)(void *user, ta_Context *context, ta_Font font,
    const char *text, int length, ta_Vec2 position, ta_Color color, ta_Rect bounds);
  int (*draw_icon)(void *user, ta_Context *context, int id,
    ta_Rect rect, ta_Color color);
} ta_TextService;

typedef struct {
  ta_Rect body;
  ta_Rect next;
  ta_Vec2 position;
  ta_Vec2 size;
  ta_Vec2 max;
  int widths[TA_MAX_WIDTHS];
  int items;
  int item_index;
  int next_row;
  int next_type;
  int indent;
  /* Solved rectangles of the current flex or grid row, and how many are left
  ** to hand out. The storage is fixed, so a solved row never allocates. */
  ta_Rect solved_rects[TA_MAX_WIDTHS];
  int solved_count;
  int solved_index;
} ta_Layout;

typedef struct {
  int head, tail;           /* indices into the command node pool, or -1 */
  ta_Rect rect;
  ta_Rect body;
  ta_Vec2 content_size;
  ta_Vec2 scroll;
  int zindex;
  int open;
  int is_root;
  int no_input;
} ta_Container;

/* One open alpha or shape-composition scope. The begin command is patched with
** the union of its children's bounds when the scope closes. */
typedef struct {
  int command_index;        /* begin command, or -1 when the frame overflowed */
  int kind;                 /* TA_GPU_ALPHA_BEGIN or TA_GPU_SHAPES_BEGIN */
  ta_Rect bounds;
  ta_Container *container;  /* must match when the scope closes */
} ta_CompositionScope;

/*
** Fixed undo history for the focused text box. An entry describes one edit as
** a byte range: `removed_length` bytes were deleted at `position`, then
** `inserted_length` bytes were inserted there. The text bytes live in a fixed
** pool owned by the text box state. There is no heap and no per-frame
** allocation. Zeroing the text box state clears the history, so focus changes
** cannot leave one field's history attached to another.
*/
typedef struct {
  uint32_t position;             /* byte offset in the caller buffer */
  uint32_t removed_length;       /* bytes deleted at position */
  uint32_t inserted_length;      /* bytes inserted after the removal */
  uint32_t removed_text_offset;  /* offset into ta_TextBoxHistory.text */
  uint32_t inserted_text_offset; /* offset into ta_TextBoxHistory.text */
  uint32_t cursor_before;
  uint32_t anchor_before;
  uint32_t cursor_after;
  uint32_t anchor_after;
  uint8_t is_typing;             /* a typing run may extend this entry */
} ta_TextBoxHistoryEntry;

typedef struct {
  ta_TextBoxHistoryEntry entries[TA_TEXTBOX_HISTORY_CAPACITY];
  char text[TA_TEXTBOX_HISTORY_TEXT_CAPACITY];
  uint32_t text_used;
  int entry_count;   /* entries in chronological order */
  int entry_index;   /* entries [0, entry_index) are currently applied */
} ta_TextBoxHistory;

typedef struct {
  ta_Id id;
  uint32_t cursor;
  uint32_t anchor;
  float scroll_x;
  uint8_t dragging;
  ta_TextBoxHistory history;
} ta_TextBoxState;

/*============================================================================
** multi-line text editor
**
** The caller owns the UTF-8 buffer, its fixed byte capacity and one
** zero-initialized ta_TextEditorState. The state embeds the bounded undo
** history and the visual-line table, so editing and drawing never allocate.
** Call ta_text_editor() from the frame loop; it behaves like a text box with
** TA_OPT_FOCUSABLE and TA_OPT_HOLDFOCUS built in.
**
** The buffer is NUL-terminated and must hold buffer_size bytes. Return inserts
** '\n' (paste normalizes CR and CRLF to '\n'); a single-line ta_textbox keeps
** submitting instead. The editor wraps at spaces, hard-wraps an overlong word
** at a grapheme boundary, scrolls vertically to keep the caret visible and
** reports TA_RES_CHANGE when the buffer changed. Home/End move to the logical
** line edges; a modifier makes them document edges.
**
** Fixed caps: the undo history has TA_TEXTBOX_HISTORY_CAPACITY entries and
** TA_TEXTBOX_HISTORY_TEXT_CAPACITY text bytes; the visual-line table has
** TA_TEXT_EDITOR_LINE_CAPACITY entries. When the buffer is full, insertion
** stops at the last complete UTF-8 code point. When the line table fills, the
** remaining text still edits but is not laid out or drawn.
**============================================================================*/

#define TA_TEXT_EDITOR_LINE_CAPACITY 256

/* One wrapped visual line. `start` and `end` are byte offsets into the UTF-8
** buffer, with `end` exclusive. `paragraph_end` points at the terminating
** newline byte, or at the buffer length for the last physical line.
** `ends_paragraph` is set on the last visual line of a physical line. */
typedef struct {
  uint32_t start;
  uint32_t end;
  uint32_t paragraph_end;
  int width;
  uint8_t ends_paragraph;
} ta_TextEditorLine;

typedef struct {
  ta_Id id;
  uint32_t cursor;          /* byte offset, always a grapheme boundary */
  uint32_t anchor;          /* selection anchor byte offset */
  uint32_t last_cursor;     /* previous frame's caret, for external moves */
  int goal_column;          /* remembered caret x for Up/Down */
  float scroll_y;           /* vertical scroll in points */
  uint8_t dragging;         /* mouse selection in progress */
  uint8_t has_goal_column;
  uint8_t was_focused;      /* previous frame's focus, for caret reveal */
  uint8_t prefer_next_line; /* caret affinity at a soft-wrap boundary */
  int line_count;           /* visual lines in use this frame */
  int line_truncated;       /* the line table filled before the text ended */
  int last_width;           /* previous frame's text inset, for resize reveal */
  int last_height;          /* previous frame's text height, for resize reveal */
  ta_TextEditorLine lines[TA_TEXT_EDITOR_LINE_CAPACITY];
  ta_TextBoxHistory history;
} ta_TextEditorState;

/* Short alias for callers that prefer the plain editor name. */
typedef ta_TextEditorState ta_TextEditor;

#define TA_SPELLCHECK_RANGE_CAPACITY 32

/* One half-open UTF-8 byte range [start, end) reported as misspelled. */
typedef struct {
  uint32_t start;
  uint32_t end;
} ta_SpellRange;

/*
** Host spellcheck service for focused single-line text fields. `check_text`
** receives a NUL-terminated UTF-8 buffer and its byte length, and writes at
** most `capacity` misspelling ranges. It returns the number of ranges it
** found; values above `capacity` are clamped by the core.
**
** The core copies the ranges immediately, so the service must not retain the
** text pointer or the output pointer after returning. Service calls happen
** only when the checked text changes, never once per frame.
*/
typedef struct {
  void *user;
  int (*check_text)(void *user, const char *text, int length,
    ta_SpellRange *ranges, int capacity);
} ta_SpellcheckService;

/*
** Last result cached by the focused text box. The cache is keyed by the
** text byte length and a 64-bit hash of the bytes; a hash collision can defer
** a recheck until the next text change, which is the same tradeoff the text
** layout cache makes. Ranges are stored as UTF-8 byte offsets.
*/
typedef struct {
  uint64_t text_hash;
  uint32_t text_length;
  int is_checked;
  int range_count;
  ta_SpellRange ranges[TA_SPELLCHECK_RANGE_CAPACITY];
} ta_SpellcheckState;

/*
** Host clipboard. set_text receives UTF-8 bytes. get_text must copy at most
** capacity bytes, NUL-terminate the result, and return the byte length. The
** core never frees clipboard data.
*/
typedef struct {
  void *user;
  void (*set_text)(void *user, const char *text, int length);
  int (*get_text)(void *user, char *output, int capacity);
} ta_Clipboard;

typedef struct {
  ta_Font font;
  ta_Vec2 size;
  int padding;
  int spacing;
  int indent;
  int title_height;
  int scrollbar_size;
  int thumb_size;
  ta_Color colors[TA_COLOR_MAX];
} ta_Style;

struct ta_Context {
  /* callbacks and platform services */
  int (*text_width)(ta_Font font, const char *string, int length);
  int (*text_height)(ta_Font font);
  void (*draw_frame)(ta_Context *context, ta_Rect rect, int color_index);
  void *draw_frame_user;
  ta_TextService *text;

  /* core state */
  ta_Style _style;
  ta_Style *style;
  ta_Id hover;
  ta_Id focus;
  ta_Id last_id;
  ta_Rect last_rect;
  int last_zindex;
  int updated_focus;
  /* Set for keyboard/programmatic focus, cleared for pointer focus. Inputs
  ** always show their focus border; other controls use this for :focus-visible
  ** style rings. */
  int focus_visible;
  int frame;
  /* Explicit frame time in seconds. Hosts and tests advance it; delayed
  ** components such as tooltips must never read a hidden global clock. */
  double time;
  /* Popup placement viewport in layout coordinates. Set it with
  ** ta_set_screen_bounds() so selects, menus and other popups can keep
  ** themselves on screen. A zero rect means the host has no viewport yet and
  ** popups keep their unclamped placement. */
  ta_Rect screen_bounds;
  ta_Container *hover_root;
  ta_Container *next_hover_root;
  ta_Container *scroll_target;
  ta_Id scrollbar_drag_id;
  float scrollbar_drag_offset;
  char number_edit_buf[TA_MAX_FMT];
  ta_Id number_edit;
  ta_TextBoxState textbox;
  ta_Clipboard clipboard;
  char clipboard_text[TA_CLIPBOARD_TEXT_CAPACITY];
  ta_SpellcheckService spellcheck;
  ta_SpellcheckState spellcheck_state;
  char composition_text[TA_COMPOSITION_TEXT_CAPACITY];
  uint32_t composition_cursor;
  ta_Rect textbox_caret_rect;

  /* budgeted display storage, carved from the caller's arena */
  ta_GpuCommand *commands;
  int *command_next;
  int command_count;
  int command_capacity;
  int base_head, base_tail;
  ta_Container *root;
  ta_stack(ta_Container*, TA_ROOTSTACK_SIZE) root_stack;

  /* the final linear display list, rebuilt in ta_end() */
  ta_GpuCommand *display;
  int display_count;
  int display_capacity;

  /* shared glyph/vertex pools referenced by command data0/data1 */
  ta_Glyph *glyphs;
  int glyph_count;
  int glyph_capacity;
  ta_Vertex *vertices;
  int vertex_count;
  int vertex_capacity;

  /* texture revisions sampled by this frame */
  ta_TextureRevision *textures;
  int texture_count;
  int texture_capacity;

  /* set when a frame exceeds its budget; no mid-frame abort */
  int failed;
  ta_GpuCommand overflow_command;

  /* stacks */
  ta_stack(ta_Container*, TA_ROOTLIST_SIZE) root_list;
  ta_stack(ta_Container*, TA_CONTAINERSTACK_SIZE) container_stack;
  ta_stack(ta_Rect, TA_CLIPSTACK_SIZE) clip_stack;
  ta_stack(ta_Id, TA_IDSTACK_SIZE) id_stack;
  ta_stack(ta_Layout, TA_LAYOUTSTACK_SIZE) layout_stack;
  ta_stack(ta_CompositionScope, TA_COMPOSITIONSTACK_SIZE) composition_stack;

  /* retained state pools */
  ta_PoolItem container_pool[TA_CONTAINERPOOL_SIZE];
  ta_Container containers[TA_CONTAINERPOOL_SIZE];
  ta_PoolItem treenode_pool[TA_TREENODEPOOL_SIZE];

  /* per-frame accessibility description; rebuilt during every frame */
  ta_AccessibilityNode accessibility_nodes[TA_ACCESSIBILITY_NODE_CAPACITY];
  int accessibility_node_count;
  int accessibility_truncated;
  ta_AccessibilityAction accessibility_actions[TA_ACCESSIBILITY_ACTION_CAPACITY];
  int accessibility_action_count;
  /* Current parent index and the stack that restores it when a container
  ** closes. `group_overflow` counts opens that could not be tracked; their
  ** matching closes unwind the counter without touching the parent. */
  int accessibility_parent;
  int accessibility_parent_stack[TA_ACCESSIBILITY_GROUP_DEPTH];
  int accessibility_group_depth;
  int accessibility_group_overflow;
  int accessibility_suspended;
  ta_AccessibilityAnnouncement
    accessibility_announcements[TA_ACCESSIBILITY_ANNOUNCEMENT_CAPACITY];
  int accessibility_announcement_count;
  /* Ids drawn behind a modal popup this frame. Accessibility actions on
  ** these ids are ignored until the popup closes. */
  ta_Id accessibility_blocked_ids[TA_FOCUS_ORDER_CAPACITY];
  int accessibility_blocked_count;

  /* input state */
  ta_Vec2 mouse_pos;
  ta_Vec2 last_mouse_pos;
  ta_Vec2 mouse_delta;
  ta_Vec2 scroll_delta;
  int mouse_down;
  int mouse_pressed;
  int mouse_click_count;
  int mouse_released;
  ta_Id mouse_pressed_id;
  ta_Rect mouse_pressed_rect;
  int mouse_press_cancelled;
  int cursor;
  int key_down;
  int key_pressed;
  int key_released;
  /* Keys whose latest keydown was an auto-repeat while already held. Repeat
  ** events still reach the ordered text edit queue, but controls that act on
  ** key_pressed ignore them so holding Enter cannot re-activate a popup. */
  int key_repeat;
  ta_EditEvent edit_events[TA_EDIT_EVENT_CAPACITY];
  int edit_event_count;
  ta_NumericStepHook numeric_step_hook;
  void *numeric_step_hook_user;
  ta_Id focus_order[TA_FOCUS_ORDER_CAPACITY];
  int focus_order_count;
  int focus_move;
  /* First focus-order index inside the active modal scope; Tab wraps inside
  ** the scope instead of walking background controls. */
  int focus_scope_start;
  int ui_modal_body_focus_start;
  /* Component-kit modal dialog state. `ui_modal_owner` persists across frames
  ** while open; `ui_modal_active` is set only while the modal body is drawn. */
  ta_Id ui_modal_owner;
  ta_Id ui_modal_restore_focus;
  int ui_modal_active;
  int ui_modal_first_frame;
  ta_Id ui_modal_close_id;
  int ui_modal_accessibility_open;
  ta_Container *ui_modal_container;
  int ui_modal_dismiss_requested;
  /* Component-kit modal popup state. The popup itself is a normal core
  ** container/root; these fields only gate pointer input underneath it. */
  ta_Id ui_popup_owner;
  int ui_popup_frame;
  int popup_modal;
  ta_TabMotionState tab_motions[TA_TAB_MOTION_CAPACITY];
  int tab_motion_count;
  ta_SliderMotionState slider_motions[TA_SLIDER_MOTION_CAPACITY];
  int slider_motion_count;
  ta_ToggleMotionState toggle_motions[TA_TOGGLE_MOTION_CAPACITY];
  int toggle_motion_count;
  ta_UiScrollbarState scrollbar_states[TA_SCROLLBAR_STATE_CAPACITY];
  int scrollbar_state_count;
  ta_UiSplitterState splitter_states[TA_SPLITTER_STATE_CAPACITY];
  int splitter_state_count;
  /* Control that owns the active pointer drag (splitter, scrollbar, ...).
  ** Other controls ignore hover/press while it is non-zero, so a drag that
  ** crosses panels cannot activate or highlight controls underneath. */
  ta_Id ui_pointer_drag_owner;
  /* Host opt-in reduced motion: structural motion snaps instead of sliding.
  ** Tooltip delays still apply; only travel/scale animation is suppressed. */
  int reduced_motion;
  /* Themed popup lists (select and menu): keyboard-active row, distinct from
  ** the committed caller value, plus a shared fixed type-ahead prefix. Only
  ** one popup is open at a time, so one prefix buffer serves both. */
  int ui_select_active;
  int ui_color_active;
  int ui_type_ahead_frame;
  char ui_type_ahead[TA_TYPE_AHEAD_CAPACITY];
  /* First visible row of an open popup list, when the list is taller than the
  ** screen allows. Kept in view of the active row. */
  int ui_select_scroll;
  /* Active row of the deepest open menu level, and its first visible row.
  ** `ui_menu_levels` is 0 while closed, 1 for the root list and grows with
  ** each open submenu up to TA_MENU_DEPTH. `ui_menu_path[level]` is the row
  ** whose submenu is open at the next level; `ui_menu_parent_scroll[level]`
  ** remembers the parent list's scroll so closing a child restores it. */
  int ui_menu_active;
  int ui_menu_scroll;
  int ui_menu_levels;
  int ui_menu_path[TA_MENU_DEPTH];
  int ui_menu_parent_scroll[TA_MENU_DEPTH];
  /* Hover row tracking so a stationary pointer does not open or truncate
  ** submenus while the keyboard moves the active row. */
  ta_Id ui_menu_hover_id;
  int ui_menu_hover_frame;
  int ui_menu_opened_frame;
  /* Numeric-field edit session. `ui_number_commit_id` names the field whose
  ** last committed model value is `ui_number_commit_value`; Escape restores
  ** it. `ui_number_scrub_id` owns an active drag-scrub and
  ** `ui_number_scrub_last_x` is the pointer x of its last consumed delta. */
  ta_Id ui_number_commit_id;
  float ui_number_commit_value;
  ta_Id ui_number_scrub_id;
  int ui_number_scrub_last_x;
  int ui_number_scrub_start_x;
  float ui_number_scrub_start_value;
  float ui_number_scrub_accumulator;
  int ui_number_scrub_active;
  /* Tooltip hover clock. `ui_tooltip_start` is the context time when the
  ** pointer began resting on `ui_tooltip_id`. */
  ta_Id ui_tooltip_id;
  int ui_tooltip_frame;
  double ui_tooltip_start;
  double ui_tooltip_delay;
  char input_text[TA_INPUT_TEXT_CAPACITY];
  /* Idle frame scheduling state, appended so earlier field offsets stay
  ** stable. `requested_frame_deadline` is the earliest explicit wake time
  ** registered since the last ta_begin(), or TA_NO_FRAME_DEADLINE when none.
  ** `repaint_requested` holds an immediate frame request until the next
  ** ta_begin(). */
  double requested_frame_deadline;
  int repaint_requested;
};


ta_Vec2 ta_vec2(int x, int y);
ta_Rect ta_rect(int x, int y, int width, int height);
ta_Color ta_color(int red, int green, int blue, int alpha);
ta_Affine ta_affine_identity(void);
ta_Affine ta_affine_multiply(ta_Affine first, ta_Affine second);
/* Returns the inverse. Sets *is_invertible to 0 (and returns identity) when
** the determinant is zero. */
ta_Affine ta_affine_invert(ta_Affine transform, int *is_invertible);

/* Create a context in caller-owned arena memory. A NULL config uses the
** default capacities below. Returns NULL if the arena cannot provide the
** requested budget; nothing is allocated from the general heap. */
size_t ta_context_memory_required(const ta_ContextConfig *config);
ta_Context* ta_context_create(ta_MemoryArena *arena,
  const ta_ContextConfig *config);
int ta_failed(const ta_Context *context);

void ta_begin(ta_Context *context);
void ta_end(ta_Context *context);
/* Set the current frame time in seconds. Hosts call this once per frame from
** their own clock; headless tests advance it explicitly. */
void ta_set_time(ta_Context *context, double seconds);
/* Tell the component kit to snap sliding indicators and similar travel
** instead of animating them. Pointer-driven values are never delayed. */
void ta_set_reduced_motion(ta_Context *context, int reduced);
int ta_get_reduced_motion(const ta_Context *context);
#define TA_NO_FRAME_DEADLINE (-1.0)
/* Return the absolute deadline, on the ta_set_time() clock, for the next
** host frame:
**   - context->time when an animation/ease/fade is active now or a repaint
**     was requested. The host should schedule its next display tick; do not
**     spin on an unchanged clock.
**   - a later absolute timestamp when only a delayed event is pending, such
**     as a tooltip reveal, overlay scrollbar fade start or toast expiry.
**   - TA_NO_FRAME_DEADLINE when no timed state is pending and the host may
**     wait for input events.
** Components register extra deadlines during a frame with
** ta_request_frame_at() or ta_request_repaint(). The schedule is stable after
** ta_end(), and explicit requests are consumed by the next ta_begin(). */
double ta_next_frame_deadline(const ta_Context *context);
/* Evaluate the stored timed state at `time` without changing context->time.
** Returns nonzero when a frame is pending at that timestamp; equals
** ta_needs_frame() when `time` is context->time. */
int ta_needs_frame_at(const ta_Context *context, double time);
/* True when a time-driven transition or explicit frame request is pending:
** a tooltip delay, a motion/fade, or a component timer. Equivalent to
** ta_needs_frame_at(context, context->time) and to
** ta_next_frame_deadline(context) != TA_NO_FRAME_DEADLINE. The answer is
** stable after ta_end(). */
int ta_needs_frame(const ta_Context *context);
/* Request an immediate frame until the next ta_begin(). */
void ta_request_repaint(ta_Context *context);
/* Register an absolute frame deadline for idle scheduling. The earliest
** registered deadline wins and is consumed by the next ta_begin(). Negative
** values and TA_NO_FRAME_DEADLINE are ignored. Components call this during a
** frame for one-shot timers such as toast expiry. */
void ta_request_frame_at(ta_Context *context, double time);
/* Open a popup container at an explicit rect, and draw it at that rect while
** it stays open. Popups are roots, so z-order is handled by the core. */
void ta_open_popup_at(ta_Context *context, const char *name, ta_Rect rect);
/* Same as ta_begin_popup_at() with extra TA_OPT_* flags for the container, for
** popups that draw their own frames per section (such as a menu with
** submenus) or otherwise need to override the default popup options. */
int ta_begin_popup_at_ex(ta_Context *context, const char *name, ta_Rect rect,
  int extra_options);

/*
** Popup placement. Hosts call ta_set_screen_bounds() once per frame (or on
** resize) with the drawable area in layout coordinates. Popups then clamp
** themselves so they never hang off screen.
**
** ta_clamp_popup_rect() keeps `popup` inside the bounds and mirrors the
** caller's gap above `anchor` when the popup would overflow the bottom and
** the space above is roomier. A popup taller than the viewport starts at the
** viewport's top edge. With no bounds set, `popup` is returned unchanged.
*/
void ta_set_screen_bounds(ta_Context *context, ta_Rect bounds);
ta_Rect ta_get_screen_bounds(const ta_Context *context);
ta_Rect ta_clamp_popup_rect(const ta_Context *context, ta_Rect popup,
  ta_Rect anchor);
int ta_begin_popup_at(ta_Context *context, const char *name, ta_Rect rect);
/* Begin a decorative root at an explicit rect. It is brought to the front,
** does not clip to panels and never becomes the hover root, so pointer input
** passes through to the UI underneath. */
int ta_begin_overlay_at(ta_Context *context, const char *name, ta_Rect rect);
/* Begin an interactive root layer at an explicit rect (for toast regions and
** similar floating panels). It draws above regular roots, takes pointer input
** only inside its rect and does not auto-close on outside presses. */
int ta_begin_layer_at(ta_Context *context, const char *name, ta_Rect rect);
void ta_set_focus(ta_Context *context, ta_Id id);
ta_Id ta_get_id(ta_Context *context, const void *data, int size);
void ta_push_id(ta_Context *context, const void *data, int size);
void ta_pop_id(ta_Context *context);
void ta_push_clip_rect(ta_Context *context, ta_Rect rect);
void ta_pop_clip_rect(ta_Context *context);
/* Clip both the immediate-mode cull stack and the painter. Use these around
** scroll viewports and popups. ta_push_clip_rect only constrains CPU-side
** culling; it deliberately does not add painter clip commands for every
** label. */
void ta_clip_push(ta_Context *context, ta_Rect rect);
void ta_clip_pop(ta_Context *context);
ta_Rect ta_get_clip_rect(ta_Context *context);
int ta_check_clip(ta_Context *context, ta_Rect rect);
ta_Container* ta_get_current_container(ta_Context *context);
ta_Container* ta_get_container(ta_Context *context, const char *name);
void ta_bring_to_front(ta_Context *context, ta_Container *container);

int ta_pool_init(ta_Context *context, ta_PoolItem *items, int length, ta_Id id);
int ta_pool_get(ta_Context *context, ta_PoolItem *items, int length, ta_Id id);
void ta_pool_update(ta_Context *context, ta_PoolItem *items, int index);

/* Request the pointer shape for this frame. Controls call this while hovered;
** ta_begin resets it to TA_CURSOR_DEFAULT. */
void ta_set_cursor(ta_Context *context, int shape);
int ta_get_cursor(const ta_Context *context);
/* True while the left button is held on `id` and the pointer has not left
** `rect`. A press that leaves its control is cancelled and never activates. */
int ta_control_pressed(const ta_Context *context, ta_Id id, ta_Rect rect);
/* True on the frame the left button is released over `id`, when the press
** started on `id` and never left `rect`. */
int ta_control_released(ta_Context *context, ta_Id id, ta_Rect rect);
void ta_input_mousemove(ta_Context *context, int x, int y);
void ta_input_mousedown(ta_Context *context, int x, int y, int button);
/* Hosts with native click counting pass 1, 2 or 3 here. `ta_input_mousedown`
** behaves like a click count of 1. Text boxes use the count for word and
** select-all gestures. */
void ta_input_mousedown_ex(ta_Context *context, int x, int y, int button,
  int click_count);
void ta_input_mouseup(ta_Context *context, int x, int y, int button);
void ta_input_scroll(ta_Context *context, int x, int y);
void ta_input_keydown(ta_Context *context, int key);
void ta_input_keyup(ta_Context *context, int key);
void ta_input_text(ta_Context *context, const char *text);
/* Queue one semantic edit command. This is the preferred host entry point:
** platform key bindings and native selectors should map directly here. */
void ta_input_edit(ta_Context *context, ta_EditCommand command);

/*
** IME marked text. The text is displayed at the textbox caret and does not
** modify the caller's buffer until the host commits it with ta_input_text().
** `cursor` is a UTF-8 byte offset within the marked text. An empty text clears
** the composition.
*/
void ta_input_composition(ta_Context *context, const char *text, int cursor);

/* Last focused textbox or text-editor caret rect in layout coordinates; zero
** if none. Native IME hosts use it for the candidate window. */
int ta_textbox_caret_rect(const ta_Context *context, ta_Rect *output);

/* Copy the misspelling ranges cached for the last focused single-line text
** box check. Ranges are UTF-8 byte offsets into the checked buffer. Returns
** the number of ranges copied; a NULL output with capacity <= 0 only reports
** the count. */
int ta_textbox_spellcheck_ranges(const ta_Context *context,
  ta_SpellRange *output, int capacity);

/*
** Accessibility registry. Widgets register one node per control while they
** draw; the registry is reset in `ta_begin` and remains readable after
** `ta_end` until the next frame. Registration is fixed-capacity and never
** allocates. A repeated id updates the existing node in place.
**
** Nodes form a tree. Registration attaches the node to the innermost open
** group, or to the root when no group is open. `ta_accessibility_open_group`
** registers a container and makes it the parent of subsequent registrations
** until the matching close. Closing an unopened group is ignored, and a group
** whose registration failed still pushes a balanced scope, so children stay
** attached to the previous parent instead of becoming unreachable.
*/
ta_AccessibilityNode* ta_accessibility_register(ta_Context *context, ta_Id id,
  int role, ta_Rect bounds, const char *label, const char *value);
ta_AccessibilityNode* ta_accessibility_open_group(ta_Context *context,
  ta_Id id, int role, ta_Rect bounds, const char *label);
/* Temporarily suppress registration and group scopes for background content
** drawn behind a host modal. Existing nodes are left untouched; closing the
** modal and clearing the flag resumes normal publication. */
void ta_accessibility_suspend(ta_Context *context, int suspended);
/* Copy UTF-8 help text into a node field without splitting a code point. */
void ta_accessibility_node_set_description(ta_AccessibilityNode *node,
  const char *description);
/* Queue a live-region announcement for the host. Identical repeated text is
** deduplicated; the queue is fixed-capacity and drops the oldest entry when
** full. Politeness is TA_ACCESSIBILITY_LIVE_POLITE or ASSERTIVE. */
void ta_accessibility_announce(ta_Context *context, const char *text,
  int politeness);
int ta_accessibility_announcement_count(const ta_Context *context);
const ta_AccessibilityAnnouncement* ta_accessibility_announcement_at(
  const ta_Context *context, int index);
void ta_accessibility_close_group(ta_Context *context);
int ta_accessibility_group_depth(const ta_Context *context);
int ta_accessibility_node_index(const ta_Context *context, ta_Id id);
int ta_accessibility_node_count(const ta_Context *context);
const ta_AccessibilityNode* ta_accessibility_node_at(const ta_Context *context,
  int index);
const ta_AccessibilityNode* ta_accessibility_find_node(const ta_Context *context,
  ta_Id id);
int ta_accessibility_is_truncated(const ta_Context *context);

/*
** Host actions. The macOS bridge calls the request functions from AppKit;
** the matching widget consumes them during the next frame. Unconsumed actions
** are discarded in `ta_end` so a stale press cannot fire on a later frame.
*/
void ta_accessibility_request_press(ta_Context *context, ta_Id id);
int ta_accessibility_consume_press(ta_Context *context, ta_Id id);
void ta_accessibility_request_set_value(ta_Context *context, ta_Id id,
  const char *value);
/* Returns 1 and copies the requested value when an action was waiting. */
int ta_accessibility_consume_set_value(ta_Context *context, ta_Id id,
  char *value, int capacity);
/*
** Increment/decrement requests coalesce per node. Consume returns the number
** of pending steps (0 when none) so a widget can apply them in one frame.
*/
void ta_accessibility_request_increment(ta_Context *context, ta_Id id);
int ta_accessibility_consume_increment(ta_Context *context, ta_Id id);
void ta_accessibility_request_decrement(ta_Context *context, ta_Id id);
int ta_accessibility_consume_decrement(ta_Context *context, ta_Id id);

/* Emit a command into the current root's list. Custom controls use this,
** then fill in the command fields. Bounds (x/y/w/h) must be set. */
ta_GpuCommand* ta_push_command(ta_Context *context, ta_GpuCommandType type);
ta_GpuCommand* ta_get_last_command(ta_Context *context);
/* Annotate the command just emitted. OPAQUE promises the command covers its
** bounds with opaque pixels (a solid rounded rectangle does, a circle does
** not); DYNAMIC and NOCACHE force the affected tiles to repaint. Custom
** controls that animate without changing their command bytes should add
** TA_GPU_FLAG_DYNAMIC or bump a texture revision. */
void ta_set_last_command_flags(ta_Context *context, ta_GpuCommandFlags flags);
void ta_add_last_command_flags(ta_Context *context, ta_GpuCommandFlags flags);

/*
** Composition scopes.
**
** ta_begin_alpha()/ta_end_alpha() fade the enclosed commands as one unit: two
** 50% children do not become 75% opaque where they overlap. The begin command
** is patched with the union of the children's bounds when the scope closes, so
** the tile cache treats the whole group as one dependency.
**
** ta_begin_shapes()/ta_end_shapes() combine enclosed analytic shapes into one
** silhouette before applying the group's fill, outline and glow. Backends that
** cannot combine distance fields yet may approximate the group by drawing the
** children normally; that behavior is documented by the backend.
**
** Scopes nest up to TA_COMPOSITIONSTACK_SIZE and must close in order and
** inside the same root/container that opened them. Closing without an open
** scope marks the context failed instead of corrupting the stream. These
** commands are part of the display list; the core is still an immediate-mode
** API and does not retain a scene graph.
*/
void ta_begin_alpha(ta_Context *context, float opacity);
void ta_end_alpha(ta_Context *context);
void ta_begin_shapes(ta_Context *context, ta_Color fill, ta_Color outline,
  float outline_width, float glow_radius);
void ta_end_shapes(ta_Context *context);
ta_GpuCommand* ta_push_glyphs(ta_Context *context, ta_Rect bounds,
  ta_TextureId texture, ta_Color color, const ta_Glyph *glyphs, int count);
ta_GpuCommand* ta_push_texture(ta_Context *context, ta_Rect rect,
  ta_TextureId texture, ta_Color tint,
  float u0, float v0, float u1, float v1);
void ta_texture_used(ta_Context *context, ta_TextureId texture, uint64_t revision);

/* Iterate the final linear display list. `*command` must be NULL initially. */
int ta_next_command(ta_Context *context, ta_GpuCommand **command);
/* Fill a frame description; the caller sets frame_id, time and flags. */
void ta_get_frame(ta_Context *context, ta_Frame *frame);

void ta_set_clip(ta_Context *context, ta_Rect rect);
void ta_draw_rect(ta_Context *context, ta_Rect rect, ta_Color color);
void ta_draw_box(ta_Context *context, ta_Rect rect, ta_Color color);
void ta_draw_text(ta_Context *context, ta_Font font, const char *string, int length, ta_Vec2 position, ta_Color color);
void ta_draw_icon(ta_Context *context, int id, ta_Rect rect, ta_Color color);

void ta_layout_row(ta_Context *context, int items, const int *widths, int height);
void ta_layout_width(ta_Context *context, int width);
void ta_layout_height(ta_Context *context, int height);
void ta_layout_begin_column(ta_Context *context);
void ta_layout_end_column(ta_Context *context);
void ta_layout_set_next(ta_Context *context, ta_Rect rect, int relative);
ta_Rect ta_layout_next(ta_Context *context);

/*============================================================================
** flex layout
**
** A pure solver: the caller passes item descriptions and receives one rect per
** item. It never allocates and never touches context state, so hosts, tests and
** components can use it without a frame. Sizes are integers; grow and shrink
** are relative weights. The main axis is horizontal for TA_FLEX_ROW and
** vertical for TA_FLEX_COLUMN.
**============================================================================*/

typedef enum {
  TA_FLEX_ROW = 0,
  TA_FLEX_COLUMN
} ta_FlexDirection;

/* Main-axis distribution after grow/shrink. SPACE_BETWEEN and SPACE_AROUND
** only add space when the free size is positive. */
typedef enum {
  TA_FLEX_START = 0,
  TA_FLEX_CENTER,
  TA_FLEX_END,
  TA_FLEX_SPACE_BETWEEN,
  TA_FLEX_SPACE_AROUND
} ta_FlexJustify;

/* Cross-axis placement inside each line. An item with `cross <= 0` fills the
** line, so its alignment is already satisfied. */
typedef enum {
  TA_FLEX_ALIGN_START = 0,
  TA_FLEX_ALIGN_CENTER,
  TA_FLEX_ALIGN_END,
  TA_FLEX_ALIGN_STRETCH
} ta_FlexAlign;

/* Wrapping puts items that do not fit on a new line. Lines stack from the
** cross-axis start; `line_gap` separates them. */
typedef enum {
  TA_FLEX_NOWRAP = 0,
  TA_FLEX_WRAP
} ta_FlexWrap;

/* One flex container. `padding` insets all four sides, `gap` separates items on
** the main axis and `line_gap` separates wrapped lines. */
typedef struct {
  int direction;  /* ta_FlexDirection */
  int justify;    /* ta_FlexJustify */
  int align;      /* ta_FlexAlign */
  int gap;
  int line_gap;
  int padding;
  int wrap;       /* ta_FlexWrap */
} ta_FlexOptions;

/* One flex item. `basis` is the main-axis starting size. `grow` and `shrink`
** are relative weights; zero keeps the size fixed. `min`/`max` bound the final
** main-axis size, where 0 means no bound. `cross` is the cross-axis size,
** where 0 fills the line. */
typedef struct {
  int basis;
  int grow;
  int shrink;
  int min;
  int max;
  int cross;
} ta_FlexItem;

/* Lay out `count` items inside `bounds` and write `count` rectangles. Returns
** nonzero on success. `rects` must hold `count` entries; nothing is allocated. */
int ta_flex_layout(ta_Rect bounds, const ta_FlexOptions *options,
  const ta_FlexItem *items, int count, ta_Rect *rects);

/* The size the items need, including the container padding. Grow and shrink
** are ignored: growth only claims space the caller already has. `bounds` is
** used only to decide where wrapped lines break; pass a zero rect to measure
** as one line. Either output pointer may be NULL. */
void ta_flex_measure(ta_Rect bounds, const ta_FlexOptions *options,
  const ta_FlexItem *items, int count, int *main_out, int *cross_out);

/* Start a flex row at the layout's next free line. The following
** ta_layout_next() calls return the solved rectangles in order, so callers lay
** out with grow, shrink, gap, justification and wrapping without computing
** rects themselves. A `height` of zero uses the height the content needs.
**
** Returns nonzero when the row was solved. The solved rectangles use the same
** fixed TA_MAX_WIDTHS storage as ta_layout_row, so more than that many items
** is refused instead of silently laid out with different geometry: the call
** returns zero and falls back to a plain equal-width row with that many
** entries, keeping the frame complete. Use ta_flex_layout() with a caller-owned
** array for longer rows. */
int ta_layout_flex(ta_Context *context, int items,
  const ta_FlexItem *flex_items, int height, const ta_FlexOptions *options);

/*============================================================================
** grid layout
**
** A grid is a fixed set of column and row tracks. A track is either a fixed
** number of pixels (`fixed`) or a share of the space left over (`weight`);
** `fixed` wins when both are set. Like the flex solver this is pure: it reads
** the caller's arrays and writes one rect per item, and never allocates.
**============================================================================*/

typedef struct {
  int fixed;
  int weight;
} ta_GridTrack;

/* One cell. A span of zero or less is treated as one track. */
typedef struct {
  int column;
  int row;
  int column_span;
  int row_span;
} ta_GridPlacement;

typedef struct {
  int column_gap;
  int row_gap;
  int padding;
} ta_GridOptions;

/* Lay out `count` cells inside `bounds`. `rects` must hold `count` entries.
** Returns nonzero on success. Placements outside the tracks are clamped into
** them instead of reading past the arrays. */
int ta_grid_layout(ta_Rect bounds, const ta_GridOptions *options,
  const ta_GridTrack *columns, int column_count,
  const ta_GridTrack *rows, int row_count,
  const ta_GridPlacement *placements, int count, ta_Rect *rects);

/* The size the fixed tracks ask for, including gaps and padding. Weighted
** tracks contribute nothing, since they only take space the caller already
** has. Either output pointer may be NULL. */
void ta_grid_measure(const ta_GridTrack *columns, int column_count,
  const ta_GridTrack *rows, int row_count, const ta_GridOptions *options,
  int *width_out, int *height_out);

/* Start a grid at the layout's next free line. The following ta_layout_next()
** calls return one rect per cell, so a form or a panel mosaic needs no rect
** math. A `height` of zero uses the height the fixed row tracks ask for; with
** weighted rows pass the available height. Returns nonzero when the grid was
** solved, with the same fixed TA_MAX_WIDTHS limit and fallback as
** ta_layout_flex. */
int ta_layout_grid(ta_Context *context, int items,
  const ta_GridOptions *grid_options,
  const ta_GridTrack *columns, int column_count,
  const ta_GridTrack *rows, int row_count,
  const ta_GridPlacement *placements, int height);

void ta_draw_control_frame(ta_Context *context, ta_Id id, ta_Rect rect, int color_index, int options);
void ta_draw_control_text(ta_Context *context, const char *string, ta_Rect rect, int color_index, int options);
int ta_mouse_over(ta_Context *context, ta_Rect rect);
void ta_update_control(ta_Context *context, ta_Id id, ta_Rect rect, int options);
/* Non-zero while a control owns an active pointer drag. */
int ta_pointer_drag_active(const ta_Context *context);
/* Cancel the active pointer drag owner (for example when a modal opens or
** the window loses key focus). */
void ta_cancel_pointer_drag(ta_Context *context);
/* Host reports that the window/app lost key focus: clear held pointer,
** keyboard and modifier state, hover and IME composition so nothing stays
** stuck when focus returns. Focus identity itself is preserved. */
void ta_input_focus_lost(ta_Context *context);

#define ta_button(context, label)             ta_button_ex(context, label, 0, TA_OPT_ALIGNCENTER)
#define ta_textbox(context, buffer, buffer_size)       ta_textbox_ex(context, buffer, buffer_size, 0)
#define ta_slider(context, value, low, high) \
  ta_slider_ex(context, value, low, high, 0, TA_SLIDER_FMT, \
    TA_OPT_ALIGNCENTER)
#define ta_number(context, value, step)       ta_number_ex(context, value, step, TA_SLIDER_FMT, TA_OPT_ALIGNCENTER)
#define ta_header(context, label)             ta_header_ex(context, label, 0)
#define ta_begin_treenode(context, label)     ta_begin_treenode_ex(context, label, 0)
#define ta_begin_window(context, title, rect) ta_begin_window_ex(context, title, rect, 0)
#define ta_begin_panel(context, name)         ta_begin_panel_ex(context, name, 0)

void ta_text(ta_Context *context, const char *text);
void ta_label(ta_Context *context, const char *text);
int ta_button_ex(ta_Context *context, const char *label, int icon, int options);
int ta_checkbox(ta_Context *context, const char *label, int *state);
int ta_textbox_raw(ta_Context *context, char *buffer, int buffer_size, ta_Id id, ta_Rect rect, int options);
/* Numeric text boxes accept both '.' and `decimal_separator` while editing,
** so hosts can present a locale-specific field without losing the editing
** grammar. Pass '.' or 0 for the C locale. */
int ta_textbox_raw_ex(ta_Context *context, char *buffer, int buffer_size,
  ta_Id id, ta_Rect rect, int options, char decimal_separator);
int ta_textbox_ex(ta_Context *context, char *buffer, int buffer_size, int options);
/* Draw and edit one multi-line text editor. `state` must be zeroed once and
** then reserved for this buffer; the same pointer owns the caret, selection,
** scroll position and undo history. The automatic form derives a stable id
** from `state` and takes the next layout rect. */
int ta_text_editor(ta_Context *context, char *buffer, int buffer_size,
  ta_TextEditorState *state, int options);
int ta_text_editor_ex(ta_Context *context, char *buffer, int buffer_size,
  ta_TextEditorState *state, ta_Id id, ta_Rect rect, int options);
int ta_slider_ex(ta_Context *context, ta_Real *value, ta_Real low, ta_Real high, ta_Real step, const char *format, int options);
int ta_number_ex(ta_Context *context, ta_Real *value, ta_Real step, const char *format, int options);
int ta_header_ex(ta_Context *context, const char *label, int options);
int ta_begin_treenode_ex(ta_Context *context, const char *label, int options);
void ta_end_treenode(ta_Context *context);
int ta_begin_window_ex(ta_Context *context, const char *title, ta_Rect rect, int options);
void ta_end_window(ta_Context *context);
void ta_open_popup(ta_Context *context, const char *name);
int ta_begin_popup(ta_Context *context, const char *name);
void ta_end_popup(ta_Context *context);
void ta_begin_panel_ex(ta_Context *context, const char *name, int options);
void ta_end_panel(ta_Context *context);

#endif
