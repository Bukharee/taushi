/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#import <Cocoa/Cocoa.h>
#include <string.h>

#include "taushi_accessibility.h"
#include "taushi_utf8.h"

/*
** Convert a UTF-8 byte offset into an NSString/NSRange offset. AppKit text
** ranges count UTF-16 code units, so astral code points contribute two.
** Offsets from the core are always code-point boundaries; invalid bytes count
** as one unit so the conversion still makes progress.
*/
static NSUInteger utf16_offset_for_utf8_offset(const char *text,
  size_t length, int byte_offset)
{
  size_t offset = 0;
  NSUInteger units = 0;
  if (byte_offset <= 0 || !text) { return 0; }
  if ((size_t) byte_offset > length) { byte_offset = (int) length; }
  while (offset < (size_t) byte_offset) {
    ta_Utf8Codepoint decoded;
    if (ta_utf8_decode(text, length, offset, &decoded) && decoded.size > 0) {
      units += decoded.codepoint > 0xffffu ? 2u : 1u;
      offset += decoded.size;
    } else {
      units += 1u;
      offset += 1u;
    }
  }
  return units;
}

static NSString *selected_text_for_node(const ta_AccessibilityNode *node) {
  int start;
  int end;
  size_t length;
  if (!node || !node->has_text_selection) { return nil; }
  length = strlen(node->value);
  start = node->text_selection_start;
  end = node->text_selection_end;
  if (start < 0) { start = 0; }
  if (end > (int) length) { end = (int) length; }
  if (end <= start) { return nil; }
  return [[NSString alloc] initWithBytes:node->value + start
    length:(NSUInteger) (end - start) encoding:NSUTF8StringEncoding];
}

static void copy_string(char *destination, size_t capacity,
  const char *source)
{
  size_t length;
  if (!destination || capacity == 0) { return; }
  if (!source) {
    destination[0] = '\0';
    return;
  }
  length = strlen(source);
  if (length >= capacity) { length = capacity - 1; }
  memcpy(destination, source, length);
  destination[length] = '\0';
}

static NSAccessibilityRole accessibility_role_for_node(
  const ta_AccessibilityNode *node)
{
  switch (node->role) {
    case TA_ACCESSIBILITY_ROLE_BUTTON:
      return NSAccessibilityButtonRole;
    case TA_ACCESSIBILITY_ROLE_CHECKBOX:
      return NSAccessibilityCheckBoxRole;
    case TA_ACCESSIBILITY_ROLE_RADIO_BUTTON:
      return NSAccessibilityRadioButtonRole;
    case TA_ACCESSIBILITY_ROLE_TEXT_FIELD:
      return NSAccessibilityTextFieldRole;
    case TA_ACCESSIBILITY_ROLE_SLIDER:
      return NSAccessibilitySliderRole;
    case TA_ACCESSIBILITY_ROLE_TAB:
      return NSAccessibilityRadioButtonRole;
    case TA_ACCESSIBILITY_ROLE_DISCLOSURE:
      return NSAccessibilityDisclosureTriangleRole;
    case TA_ACCESSIBILITY_ROLE_POPUP_BUTTON:
      return NSAccessibilityPopUpButtonRole;
    case TA_ACCESSIBILITY_ROLE_OPTION:
      return NSAccessibilityMenuItemRole;
    case TA_ACCESSIBILITY_ROLE_GROUP:
      return NSAccessibilityGroupRole;
    case TA_ACCESSIBILITY_ROLE_ROW:
      return NSAccessibilityRowRole;
    case TA_ACCESSIBILITY_ROLE_LIST:
      return NSAccessibilityListRole;
    case TA_ACCESSIBILITY_ROLE_TABLE:
      return NSAccessibilityTableRole;
    case TA_ACCESSIBILITY_ROLE_TAB_GROUP:
      return NSAccessibilityTabGroupRole;
    case TA_ACCESSIBILITY_ROLE_HEADING:
      /* AppKit gained a dedicated heading role in macOS 26. Older systems
      ** read a heading as static text, which is the semantic fallback. */
      if (@available(macOS 26.0, *)) {
        return NSAccessibilityHeadingRole;
      }
      return NSAccessibilityStaticTextRole;
    case TA_ACCESSIBILITY_ROLE_DIALOG:
    case TA_ACCESSIBILITY_ROLE_ALERT_DIALOG:
      return NSAccessibilityGroupRole;
    case TA_ACCESSIBILITY_ROLE_ALERT:
    case TA_ACCESSIBILITY_ROLE_STATUS:
    case TA_ACCESSIBILITY_ROLE_STATIC_TEXT:
      return NSAccessibilityStaticTextRole;
    case TA_ACCESSIBILITY_ROLE_PROGRESS_BAR:
      return NSAccessibilityProgressIndicatorRole;
    case TA_ACCESSIBILITY_ROLE_SWITCH:
      return NSAccessibilityCheckBoxRole;
    case TA_ACCESSIBILITY_ROLE_SPIN_BUTTON:
      return NSAccessibilityIncrementorRole;
    case TA_ACCESSIBILITY_ROLE_COMBOBOX:
      return NSAccessibilityPopUpButtonRole;
    case TA_ACCESSIBILITY_ROLE_LISTBOX:
      return NSAccessibilityListRole;
    case TA_ACCESSIBILITY_ROLE_MENU:
      return NSAccessibilityMenuRole;
    case TA_ACCESSIBILITY_ROLE_MENU_ITEM:
    case TA_ACCESSIBILITY_ROLE_MENU_ITEM_CHECKBOX:
    case TA_ACCESSIBILITY_ROLE_MENU_ITEM_RADIO:
      return NSAccessibilityMenuItemRole;
    case TA_ACCESSIBILITY_ROLE_TAB_PANEL:
      return NSAccessibilityGroupRole;
    case TA_ACCESSIBILITY_ROLE_TOOLBAR:
      return NSAccessibilityToolbarRole;
    case TA_ACCESSIBILITY_ROLE_SEARCH_FIELD:
      return NSAccessibilitySearchFieldRole;
    case TA_ACCESSIBILITY_ROLE_MULTILINE_TEXT_FIELD:
      return NSAccessibilityTextAreaRole;
    case TA_ACCESSIBILITY_ROLE_LINK:
      return NSAccessibilityLinkRole;
    case TA_ACCESSIBILITY_ROLE_COLOR_WELL:
      return NSAccessibilityColorWellRole;
    case TA_ACCESSIBILITY_ROLE_SEPARATOR:
      return NSAccessibilitySplitterRole;
    default:
      return NSAccessibilityUnknownRole;
  }
}

static BOOL node_is_toggle(const ta_AccessibilityNode *node) {
  return node->role == TA_ACCESSIBILITY_ROLE_CHECKBOX ||
    node->role == TA_ACCESSIBILITY_ROLE_RADIO_BUTTON ||
    node->role == TA_ACCESSIBILITY_ROLE_TAB ||
    node->role == TA_ACCESSIBILITY_ROLE_OPTION ||
    node->role == TA_ACCESSIBILITY_ROLE_SWITCH ||
    node->role == TA_ACCESSIBILITY_ROLE_MENU_ITEM_CHECKBOX ||
    node->role == TA_ACCESSIBILITY_ROLE_MENU_ITEM_RADIO;
}

static BOOL node_is_numeric_slider(const ta_AccessibilityNode *node) {
  return node->has_numeric_value &&
    (node->role == TA_ACCESSIBILITY_ROLE_SLIDER ||
     node->role == TA_ACCESSIBILITY_ROLE_SPIN_BUTTON ||
     node->role == TA_ACCESSIBILITY_ROLE_PROGRESS_BAR ||
     node->role == TA_ACCESSIBILITY_ROLE_SEPARATOR);
}


enum {
  TaushiAccessibilityNoChange = 0,
  TaushiAccessibilityValueChanged = 1 << 0,
  TaushiAccessibilitySelectionChanged = 1 << 1
};


@interface TaushiAccessibilityElement : NSAccessibilityElement {
  char _last_label[TA_ACCESSIBILITY_LABEL_CAPACITY];
  char _last_value[TA_ACCESSIBILITY_VALUE_CAPACITY];
  NSAccessibilityRole _last_role;
  int _has_cached_state;
  int _last_checked;
  int _last_selected;
  int _last_expanded;
  double _last_numeric_value;
  double _last_numeric_minimum;
  double _last_numeric_maximum;
  int _last_has_text_selection;
  int _last_text_caret;
  int _last_text_selection_start;
  int _last_text_selection_end;
  int _has_numeric_value;
  NSRange _selected_text_range;
  NSString *_selected_text_string;
  BOOL _is_updating;
  NSString *_label_string;
  NSString *_value_string;
  NSNumber *_value_number;
  NSNumber *_minimum_number;
  NSNumber *_maximum_number;
}
@property (nonatomic, assign) ta_Id node_id;
@property (nonatomic, assign) ta_Context *context;
- (void)resetState;
- (int)applyNode:(const ta_AccessibilityNode *)node frame:(NSRect)frame;
@end


@implementation TaushiAccessibilityElement

- (void)resetState {
  _last_label[0] = '\0';
  _last_value[0] = '\0';
  _last_role = nil;
  _has_cached_state = 0;
  _last_checked = 0;
  _last_selected = 0;
  _last_expanded = 0;
  _last_numeric_value = 0.0;
  _last_numeric_minimum = 0.0;
  _last_numeric_maximum = 0.0;
  _last_has_text_selection = 0;
  _last_text_caret = 0;
  _last_text_selection_start = 0;
  _last_text_selection_end = 0;
  _has_numeric_value = 0;
  _selected_text_range = NSMakeRange(NSNotFound, 0);
  _selected_text_string = nil;
  _is_updating = NO;
  _label_string = nil;
  _value_string = nil;
  _value_number = nil;
  _minimum_number = nil;
  _maximum_number = nil;
  self.accessibilityLabel = nil;
  [super setAccessibilityValue:nil];
  self.accessibilitySelected = NO;
  self.accessibilityExpanded = NO;
  self.accessibilityEnabled = NO;
  [super setAccessibilityFocused:NO];
  self.accessibilitySubrole = nil;
}

- (int)applyNode:(const ta_AccessibilityNode *)node frame:(NSRect)frame {
  NSAccessibilityRole role = accessibility_role_for_node(node);
  BOOL value_changed = NO;
  BOOL selection_changed = NO;
  BOOL is_toggle = node_is_toggle(node);
  BOOL is_numeric = node_is_numeric_slider(node);
  int checked = node->is_checked || node->is_selected;
  int changes = TaushiAccessibilityNoChange;

  _is_updating = YES;

  if (_has_cached_state) {
    if (is_toggle) {
      value_changed = _last_checked != checked ||
        _last_selected != node->is_selected;
    } else if (is_numeric) {
      value_changed = _last_numeric_value != node->numeric_value;
    } else {
      value_changed = strcmp(_last_value, node->value) != 0;
    }
    selection_changed = _last_has_text_selection != node->has_text_selection ||
      _last_text_caret != node->text_caret ||
      _last_text_selection_start != node->text_selection_start ||
      _last_text_selection_end != node->text_selection_end;
  } else {
    selection_changed = node->has_text_selection != 0;
  }
  if (value_changed) { changes |= TaushiAccessibilityValueChanged; }
  if (selection_changed) {
    changes |= TaushiAccessibilitySelectionChanged;
  }

  if (role != _last_role) {
    self.accessibilityRole = role;
    _last_role = role;
  }
  if (node->role == TA_ACCESSIBILITY_ROLE_TAB) {
    self.accessibilitySubrole = NSAccessibilityTabButtonSubrole;
  } else {
    self.accessibilitySubrole = nil;
  }

  if (strcmp(_last_label, node->label) != 0) {
    copy_string(_last_label, sizeof(_last_label), node->label);
    if (node->label[0]) {
      _label_string = [NSString stringWithUTF8String:node->label];
      if (!_label_string) {
        _label_string = [[NSString alloc] initWithBytes:node->label
          length:strlen(node->label) encoding:NSUTF8StringEncoding];
      }
    } else {
      _label_string = nil;
    }
    self.accessibilityLabel = _label_string;
  }

  if (is_toggle) {
    if (!_has_cached_state || _last_checked != checked) {
      _value_number = [NSNumber numberWithBool:checked != 0];
      self.accessibilityValue = _value_number;
    }
    self.accessibilitySelected = node->is_selected != 0;
  } else if (is_numeric) {
    if (!_has_cached_state ||
        _last_numeric_value != node->numeric_value) {
      _value_number = [NSNumber numberWithDouble:node->numeric_value];
      self.accessibilityValue = _value_number;
    }
    if (!_has_cached_state ||
        _last_numeric_minimum != node->numeric_minimum) {
      _minimum_number = [NSNumber numberWithDouble:node->numeric_minimum];
      self.accessibilityMinValue = _minimum_number;
    }
    if (!_has_cached_state ||
        _last_numeric_maximum != node->numeric_maximum) {
      _maximum_number = [NSNumber numberWithDouble:node->numeric_maximum];
      self.accessibilityMaxValue = _maximum_number;
    }
  } else {
    if (!_has_cached_state || strcmp(_last_value, node->value) != 0) {
      copy_string(_last_value, sizeof(_last_value), node->value);
      if (node->value[0]) {
        _value_string = [NSString stringWithUTF8String:node->value];
        if (!_value_string) {
          _value_string = [[NSString alloc] initWithBytes:node->value
            length:strlen(node->value) encoding:NSUTF8StringEncoding];
        }
      } else {
        _value_string = nil;
      }
      self.accessibilityValue = _value_string;
    }
  }

  if ((node->role == TA_ACCESSIBILITY_ROLE_DISCLOSURE ||
      node->role == TA_ACCESSIBILITY_ROLE_HEADING) &&
      (!_has_cached_state || _last_expanded != node->is_expanded)) {
    self.accessibilityExpanded = node->is_expanded != 0;
  }
  self.accessibilityEnabled = node->is_disabled == 0;
  self.accessibilityFocused = node->is_focused != 0;
  if (node->description[0]) {
    NSString *help = [NSString stringWithUTF8String:node->description];
    if (!help) {
      help = [[NSString alloc] initWithBytes:node->description
        length:strlen(node->description) encoding:NSUTF8StringEncoding];
    }
    self.accessibilityHelp = help;
  } else {
    self.accessibilityHelp = nil;
  }
  self.accessibilityFrame = frame;

  /* Recompute the selected range and substring only when the value or the
  ** range changed. A steady frame allocates nothing here. */
  if (value_changed || selection_changed ||
      (!_has_cached_state && node->has_text_selection)) {
    if (node->has_text_selection) {
      size_t value_length = strlen(node->value);
      NSUInteger start = utf16_offset_for_utf8_offset(node->value,
        value_length, node->text_selection_start);
      NSUInteger end = utf16_offset_for_utf8_offset(node->value,
        value_length, node->text_selection_end);
      if (end < start) { end = start; }
      _selected_text_range = NSMakeRange(start, end - start);
      _selected_text_string = selected_text_for_node(node);
    } else {
      _selected_text_range = NSMakeRange(NSNotFound, 0);
      _selected_text_string = nil;
    }
  }

  _last_checked = checked;
  _last_selected = node->is_selected;
  _last_expanded = node->is_expanded;
  _last_numeric_value = node->numeric_value;
  _last_numeric_minimum = node->numeric_minimum;
  _last_numeric_maximum = node->numeric_maximum;
  _last_has_text_selection = node->has_text_selection;
  _last_text_caret = node->text_caret;
  _last_text_selection_start = node->text_selection_start;
  _last_text_selection_end = node->text_selection_end;
  _has_numeric_value = node->has_numeric_value;
  _has_cached_state = 1;
  _is_updating = NO;
  return changes;
}

- (BOOL)accessibilityPerformPress {
  if (!self.context || self.node_id == 0) { return NO; }
  ta_accessibility_request_press(self.context, self.node_id);
  return YES;
}

- (BOOL)accessibilityPerformIncrement {
  if (!self.context || self.node_id == 0) { return NO; }
  ta_accessibility_request_increment(self.context, self.node_id);
  return YES;
}

- (BOOL)accessibilityPerformDecrement {
  if (!self.context || self.node_id == 0) { return NO; }
  ta_accessibility_request_decrement(self.context, self.node_id);
  return YES;
}

- (BOOL)isAccessibilitySelectorAllowed:(SEL)selector {
  if (selector == @selector(accessibilityPerformIncrement) ||
      selector == @selector(accessibilityPerformDecrement)) {
    return self.accessibilityRole == NSAccessibilitySliderRole ||
      self.accessibilityRole == NSAccessibilitySplitterRole ||
      self.accessibilityRole == NSAccessibilityIncrementorRole ||
      ((self.accessibilityRole == NSAccessibilityTextFieldRole ||
        self.accessibilityRole == NSAccessibilityIncrementorRole) &&
       _has_numeric_value);
  }
  return [super isAccessibilitySelectorAllowed:selector];
}

- (void)setAccessibilityValue:(id)value {
  NSString *text = nil;
  if (_is_updating) {
    [super setAccessibilityValue:value];
    return;
  }
  if ([value isKindOfClass:[NSString class]]) {
    text = (NSString*) value;
  } else if ([value isKindOfClass:[NSNumber class]]) {
    text = [(NSNumber*) value stringValue];
  }
  if (text && self.context && self.node_id != 0) {
    ta_accessibility_request_set_value(self.context, self.node_id,
      [text UTF8String]);
  }
}

- (void)setAccessibilityFocused:(BOOL)focused {
  [super setAccessibilityFocused:focused];
  if (_is_updating) { return; }
  if (focused && self.context && self.node_id != 0) {
    ta_set_focus(self.context, self.node_id);
  }
}

- (NSRange)accessibilitySelectedTextRange {
  return _selected_text_range;
}

/* The core publishes caret and selection; applying a new range from AppKit
** would need an ordered selection action. Focus the field so the user can
** continue editing, and leave the range owned by taushi. */
- (void)setAccessibilitySelectedTextRange:(NSRange)range {
  (void) range;
  if (self.context && self.node_id != 0) {
    ta_set_focus(self.context, self.node_id);
  }
}

- (NSString *)accessibilitySelectedText {
  return _selected_text_string;
}

- (void)setAccessibilitySelectedText:(NSString *)text {
  (void) text;
}

@end


@interface TaushiMacAccessibilityBridge : NSObject {
  __weak NSView *_view;
  ta_Context *_context;
  NSMutableArray<TaushiAccessibilityElement *> *_pool;
  NSArray *_children;
  TaushiAccessibilityElement *_focused_element;
  /* Membership cache. Root children are rebuilt only when a node id or a
  ** parent link changes; leaves and containers then keep the same element
  ** identity across frames. */
  ta_Id _node_ids[TA_ACCESSIBILITY_NODE_CAPACITY];
  int _node_parents[TA_ACCESSIBILITY_NODE_CAPACITY];
  int _node_id_count;
}
- (instancetype)initWithView:(NSView *)view context:(ta_Context *)context;
- (void)update;
- (void)detach;
- (NSArray *)children;
- (id)focusedElement;
@end


@implementation TaushiMacAccessibilityBridge

- (instancetype)initWithView:(NSView *)view context:(ta_Context *)context {
  int index;
  self = [super init];
  if (!self) { return nil; }
  _view = view;
  _context = context;
  _pool = [NSMutableArray arrayWithCapacity:TA_ACCESSIBILITY_NODE_CAPACITY];
  for (index = 0; index < TA_ACCESSIBILITY_NODE_CAPACITY; index++) {
    TaushiAccessibilityElement *element =
      [[TaushiAccessibilityElement alloc] init];
    element.context = context;
    element.accessibilityParent = view;
    element.accessibilityEnabled = NO;
    [_pool addObject:element];
  }
  _children = @[];
  view.accessibilityElement = YES;
  view.accessibilityRole = NSAccessibilityGroupRole;
  view.accessibilityLabel = @"Taushi editor";
  view.accessibilityChildren = _children;
  return self;
}

- (void)detach {
  _view.accessibilityChildren = @[];
  _view = nil;
  _context = NULL;
  _children = @[];
  _focused_element = nil;
  _node_id_count = 0;
}

- (void)update {
  int node_count;
  int slot_for_node[TA_ACCESSIBILITY_NODE_CAPACITY];
  BOOL matched[TA_ACCESSIBILITY_NODE_CAPACITY];
  BOOL hierarchy_changed = NO;
  TaushiAccessibilityElement *focused_element = nil;
  int index;
  int next_free = 0;

  if (!_view || !_context) { return; }
  node_count = ta_accessibility_node_count(_context);
  if (node_count < 0) { node_count = 0; }
  if (node_count > TA_ACCESSIBILITY_NODE_CAPACITY) {
    node_count = TA_ACCESSIBILITY_NODE_CAPACITY;
  }

  for (index = 0; index < TA_ACCESSIBILITY_NODE_CAPACITY; index++) {
    matched[index] = NO;
  }
  for (index = 0; index < node_count; index++) {
    const ta_AccessibilityNode *node =
      ta_accessibility_node_at(_context, index);
    int slot;
    slot_for_node[index] = -1;
    if (!node) { continue; }
    for (slot = 0; slot < TA_ACCESSIBILITY_NODE_CAPACITY; slot++) {
      TaushiAccessibilityElement *element = _pool[slot];
      if (element.node_id == node->id) {
        matched[slot] = YES;
        slot_for_node[index] = slot;
        break;
      }
    }
  }
  for (index = 0; index < node_count; index++) {
    const ta_AccessibilityNode *node =
      ta_accessibility_node_at(_context, index);
    TaushiAccessibilityElement *element;
    NSRect frame;
    int changes;
    if (!node) { continue; }
    if (slot_for_node[index] < 0) {
      while (next_free < TA_ACCESSIBILITY_NODE_CAPACITY &&
          matched[next_free]) {
        next_free++;
      }
      if (next_free >= TA_ACCESSIBILITY_NODE_CAPACITY) { break; }
      slot_for_node[index] = next_free;
      matched[next_free] = YES;
      element = _pool[next_free];
      [element resetState];
      element.node_id = node->id;
      next_free++;
    }
    element = _pool[slot_for_node[index]];
    frame = NSMakeRect(node->bounds.x, node->bounds.y,
      node->bounds.w, node->bounds.h);
    if (_view.window) {
      NSRect window_frame = [_view convertRect:frame toView:nil];
      frame = [_view.window convertRectToScreen:window_frame];
    } else {
      frame = NSZeroRect;
    }
    changes = [element applyNode:node frame:frame];
    if (changes & TaushiAccessibilityValueChanged) {
      NSAccessibilityPostNotification(element,
        NSAccessibilityValueChangedNotification);
    }
    if (changes & TaushiAccessibilitySelectionChanged) {
      NSAccessibilityPostNotification(element,
        NSAccessibilitySelectedTextChangedNotification);
    }
    if (node->is_focused) { focused_element = element; }
  }

  /* Rebuild the tree only when membership or a parent link changed. Element
  ** identity is keyed by node id, so steady frames keep every element and its
  ** children array untouched. */
  hierarchy_changed = node_count != _node_id_count;
  for (index = 0; index < node_count && !hierarchy_changed; index++) {
    const ta_AccessibilityNode *node =
      ta_accessibility_node_at(_context, index);
    if (!node || _node_ids[index] != node->id ||
        _node_parents[index] != node->parent) {
      hierarchy_changed = YES;
    }
  }
  if (hierarchy_changed) {
    NSMutableArray *buckets = [NSMutableArray arrayWithCapacity:
      (NSUInteger) node_count];
    NSMutableArray *roots = [NSMutableArray arrayWithCapacity:
      (NSUInteger) node_count];
    int slot;
    for (index = 0; index < node_count; index++) {
      [buckets addObject:[NSNull null]];
    }
    for (index = 0; index < node_count; index++) {
      const ta_AccessibilityNode *node =
        ta_accessibility_node_at(_context, index);
      int parent_index = node ? node->parent : -1;
      if (parent_index >= 0 && parent_index < node_count) {
        id bucket = buckets[(NSUInteger) parent_index];
        if (bucket == [NSNull null]) {
          bucket = [NSMutableArray array];
          buckets[(NSUInteger) parent_index] = bucket;
        }
        [bucket addObject:_pool[slot_for_node[index]]];
      } else {
        [roots addObject:_pool[slot_for_node[index]]];
      }
    }
    for (index = 0; index < node_count; index++) {
      const ta_AccessibilityNode *node =
        ta_accessibility_node_at(_context, index);
      TaushiAccessibilityElement *element = _pool[slot_for_node[index]];
      id bucket = buckets[(NSUInteger) index];
      int parent_index = node ? node->parent : -1;
      if (bucket == [NSNull null]) {
        element.accessibilityChildren = nil;
      } else {
        element.accessibilityChildren = [bucket copy];
      }
      if (parent_index >= 0 && parent_index < node_count &&
          slot_for_node[parent_index] >= 0) {
        element.accessibilityParent = _pool[slot_for_node[parent_index]];
      } else {
        element.accessibilityParent = _view;
      }
    }
    /* An element whose node disappeared must not keep stale children or a
    ** parent from the previous frame. */
    for (slot = 0; slot < TA_ACCESSIBILITY_NODE_CAPACITY; slot++) {
      if (!matched[slot]) {
        _pool[slot].accessibilityChildren = nil;
        _pool[slot].accessibilityParent = _view;
      }
    }
    _children = [roots copy];
    _view.accessibilityChildren = _children;
    for (index = 0; index < node_count; index++) {
      const ta_AccessibilityNode *node =
        ta_accessibility_node_at(_context, index);
      _node_ids[index] = node ? node->id : 0;
      _node_parents[index] = node ? node->parent : -1;
    }
    _node_id_count = node_count;
  }

  if (focused_element != _focused_element) {
    _focused_element = focused_element;
    NSAccessibilityPostNotification(
      focused_element ? (id) focused_element : (id) _view,
      NSAccessibilityFocusedUIElementChangedNotification);
  }

  /* Announcements queued during the frame are posted once per update. */
  {
    int announcement_count = ta_accessibility_announcement_count(_context);
    int announcement_index;
    for (announcement_index = 0; announcement_index < announcement_count;
        announcement_index++) {
      const ta_AccessibilityAnnouncement *announcement =
        ta_accessibility_announcement_at(_context, announcement_index);
      NSString *text;
      NSDictionary *info;
      if (!announcement) { continue; }
      text = [NSString stringWithUTF8String:announcement->text];
      if (!text) { continue; }
      info = @{
        NSAccessibilityAnnouncementKey: text,
        NSAccessibilityPriorityKey:
          announcement->politeness == TA_ACCESSIBILITY_LIVE_ASSERTIVE
            ? @(NSAccessibilityPriorityHigh)
            : @(NSAccessibilityPriorityMedium)
      };
      NSAccessibilityPostNotificationWithUserInfo(_view,
        NSAccessibilityAnnouncementRequestedNotification, info);
    }
  }
}

- (NSArray *)children {
  return _children;
}

- (id)focusedElement {
  return _focused_element;
}

@end


ta_MacAccessibility *ta_macos_accessibility_create(void *view,
  ta_Context *context)
{
  TaushiMacAccessibilityBridge *bridge;
  if (!view || !context) { return NULL; }
  bridge = [[TaushiMacAccessibilityBridge alloc]
    initWithView:(__bridge NSView *) view context:context];
  return (__bridge_retained ta_MacAccessibility *) bridge;
}

void ta_macos_accessibility_destroy(ta_MacAccessibility *accessibility) {
  TaushiMacAccessibilityBridge *bridge;
  if (!accessibility) { return; }
  bridge = (__bridge_transfer TaushiMacAccessibilityBridge *) accessibility;
  [bridge detach];
  bridge = nil;
}

void ta_macos_accessibility_update(ta_MacAccessibility *accessibility) {
  if (!accessibility) { return; }
  [(__bridge TaushiMacAccessibilityBridge *) accessibility update];
}

NSArray *ta_macos_accessibility_children(
  ta_MacAccessibility *accessibility)
{
  if (!accessibility) { return @[]; }
  return [(__bridge TaushiMacAccessibilityBridge *) accessibility children];
}

id ta_macos_accessibility_focused_element(
  ta_MacAccessibility *accessibility)
{
  if (!accessibility) { return nil; }
  return [(__bridge TaushiMacAccessibilityBridge *) accessibility
    focusedElement];
}
