/*
** Copyright (c) 2026 taushi contributors
**
** This library is free software; you can redistribute it and/or modify it
** under the terms of the MIT license. See `LICENSE` for details.
*/

#include "editor_ui.h"
#include "sf_icons.h"

#include <stdio.h>
#include <string.h>
#include <math.h>

#define TOP_H 40
#define RAIL_W 52
#define LEFT_W 268
#define RIGHT_W 300
#define TIMELINE_H 230
#define TRACK_HEAD_W 160

enum {
  ID_PROJECT = 0x4000,
  ID_SEARCH,
  ID_MEDIA_TAB,
  ID_ASSET_GRID,
  ID_TOOL_BASE = 0x4010,
  ID_POS_X = 0x4020,
  ID_POS_Y,
  ID_BLEND,
  ID_CROP_LEFT,
  ID_CROP_RIGHT,
  ID_CROP_TOP,
  ID_CROP_BOTTOM,
  ID_TEXT_CONTENT,
  ID_DELETE,
  ID_SPLIT,
  ID_COPY,
  ID_ZOOM_OUT,
  ID_ZOOM_IN,
  ID_VISIBLE,
  ID_MUTED,
  ID_EYE,
  ID_LOCK,
  ID_VOLUME,
  ID_RULER,
  ID_CLIP_BASE = 0x5000
};

typedef struct {
  const char *name;
  const char *duration;
  ta_Color color;
} MockAsset;

static const MockAsset assets[] = {
  { "interview_a.mp4", "00:12", { 37, 71, 66, 255 } },
  { "city_night.mov", "00:08", { 42, 58, 83, 255 } },
  { "b_roll_01.mp4", "00:19", { 67, 54, 47, 255 } },
  { "logo.png", "—", { 51, 51, 51, 255 } },
  { "music_bed.wav", "01:24", { 41, 60, 50, 255 } },
  { "title_card.png", "—", { 58, 48, 64, 255 } }
};
#define ASSET_COUNT ((int) (sizeof(assets) / sizeof(assets[0])))

typedef struct {
  int track;
  float start;
  float duration;
  const char *label;
  int kind;
  ta_Color fill;
  ta_Color border;
} MockClip;

static const MockClip clips[] = {
  { 0, 1.0f, 6.0f, "Interview A", 0, { 18, 64, 53, 255 }, { 0, 163, 85, 160 } },
  { 0, 8.5f, 4.0f, "City B-roll", 0, { 28, 44, 61, 255 }, { 82, 139, 190, 160 } },
  { 0, 13.5f, 3.0f, "Title", 2, { 57, 48, 64, 255 }, { 149, 112, 180, 160 } },
  { 1, 1.0f, 10.0f, "Music bed", 1, { 31, 55, 43, 255 }, { 0, 163, 85, 130 } },
  { 1, 12.0f, 5.0f, "Voice over", 1, { 30, 47, 66, 255 }, { 82, 139, 190, 130 } }
};
#define CLIP_COUNT ((int) (sizeof(clips) / sizeof(clips[0])))

static int active_tool;
static int media_tab;
static int selected_asset;
static int inspector_tab;
static int align_tab = 1;
static int playing;
static int muted;
static int selected_clip;
static int clip_deleted[CLIP_COUNT];
static float timeline_zoom = 1.0f;
static float playhead_seconds = 5.0f;
static int visible = 1;
static int show_transform = 1;
static int show_appearance = 1;
static int show_crop;
static int show_text = 1;
static int show_audio = 1;
static float position_x;
static float position_y;
static char position_x_text[16] = "";
static char position_y_text[16] = "";
static const char *const blend_labels[] = {
  "Normal", "Multiply", "Screen", "Overlay"
};
static int blend_index;
static float crop_left;
static float crop_right;
static float crop_top;
static float crop_bottom;
static char crop_left_text[8] = "";
static char crop_right_text[8] = "";
static char crop_top_text[8] = "";
static char crop_bottom_text[8] = "";
static float scale_value = 100.0f;
static float text_size_value = 48.0f;
static float rotation_value = 0.0f;
static float opacity_value = 100.0f;
static float volume_value = 80.0f;
static float fade_value = 0.0f;
static char project_name[64] = "Midnight City — Cut 03";
static char search_text[64] = "";
static char title_text[128] = "MIDNIGHT CITY";
static char title_sub[128] = "A SHORT FILM";

static ta_Color alpha_color(ta_Color c, int a) {
  c.a = (unsigned char) a;
  return c;
}

static void fill(ta_Context *ctx, ta_Rect r, ta_Color color) {
  ta_ui_round_rect(ctx, r, 0.0f, color);
}

static void line_h(ta_Context *ctx, int x, int y, int w, ta_Color color) {
  ta_ui_round_rect(ctx, ta_rect(x, y, w, 1), 0.0f, color);
}

static void line_v(ta_Context *ctx, int x, int y, int h, ta_Color color) {
  ta_ui_round_rect(ctx, ta_rect(x, y, 1, h), 0.0f, color);
}

static void text(ta_Context *ctx, const ta_Ui *ui, ta_Font font,
  ta_Rect r, const char *s, ta_Color color, int align)
{
  ta_ui_label(ctx, ui, font, r, s, color, align);
}

static int icon_btn(ta_Context *ctx, const ta_Ui *ui, ta_Rect r, int icon,
  int variant, ta_Id id)
{
  return ta_ui_icon_button(ctx, ui, r, icon, variant, 0, id);
}

static int button(ta_Context *ctx, const ta_Ui *ui, ta_Rect r,
  const char *label, int icon, int variant, int size, ta_Id id)
{
  ta_UiButtonDesc desc;
  memset(&desc, 0, sizeof(desc));
  desc.label = label;
  desc.icon = icon;
  desc.variant = (uint16_t) variant;
  desc.size = (uint16_t) size;
  desc.id = id;
  return ta_ui_button(ctx, ui, r, &desc);
}

static void panel_header(ta_Context *ctx, const ta_Ui *ui, ta_Rect r,
  const char *label)
{
  const ta_UiTheme *t = ui->theme;
  text(ctx, ui, ui->fonts.label, ta_rect(r.x + 12, r.y + 10, r.w - 24, 16),
    label, t->text_muted, TA_UI_TEXT_LEFT);
}

static void timeline_time(float seconds, char *buf, int cap, int frames);

static void draw_preview(ta_Context *ctx, const ta_Ui *ui, ta_Rect area) {
  const ta_UiTheme *t = ui->theme;
  int avail_w = area.w - 48;
  int avail_h = area.h - 56 - 44;
  int fw, fh;
  ta_Rect frame;
  ta_Rect content;
  ta_Rect transport;
  if (avail_w < 100 || avail_h < 60) { return; }
  fw = avail_w;
  fh = fw * 9 / 16;
  if (fh > avail_h) {
    fh = avail_h;
    fw = fh * 16 / 9;
  }
  frame = ta_rect(area.x + (area.w - fw) / 2, area.y + 26 +
    (avail_h - fh) / 2, fw, fh);
  ta_ui_shadow(ctx, ui, frame, (float) t->radius_lg);
  ta_ui_round_rect(ctx, frame, (float) t->radius_lg, ta_color(4, 4, 5, 255));
  content = ta_rect(frame.x + 1, frame.y + 1, frame.w - 2, frame.h - 2);
  ta_push_clip_rect(ctx, content);
  /* abstract still frame: mocked, no video decode */
  fill(ctx, content, ta_color(7, 8, 9, 255));
  ta_ui_round_rect(ctx, ta_rect(content.x + content.w / 8,
    content.y + content.h / 7, content.w / 2, content.h / 2),
    0.0f, ta_color(9, 27, 22, 255));
  ta_ui_round_rect(ctx, ta_rect(content.x + content.w / 2,
    content.y + content.h / 4, content.w / 3, content.h / 2),
    0.0f, ta_color(21, 36, 30, 255));
  ta_ui_round_rect(ctx, ta_rect(content.x + content.w / 6,
    content.y + content.h * 2 / 3, content.w * 2 / 3, 2),
    0.0f, alpha_color(t->brand, 160));
  {
    ta_Rect tr = ta_rect(content.x + 24, content.y + content.h / 2 - 36,
      content.w - 48, 44);
    text(ctx, ui, ui->fonts.title, tr, title_text, t->text,
      TA_UI_TEXT_CENTER);
    tr = ta_rect(content.x + 24, content.y + content.h / 2 + 12,
      content.w - 48, 16);
    text(ctx, ui, ui->fonts.small, tr, title_sub, t->text_muted,
      TA_UI_TEXT_CENTER);
  }
  {
    ta_Rect badge = ta_rect(content.x + 16, content.y + 16, 84, 18);
    ta_ui_badge(ctx, ui, badge, "4K  /  24 FPS",
      alpha_color(t->surface, 180), t->text_muted);
  }
  ta_pop_clip_rect(ctx);

  transport = ta_rect(area.x, area.y + area.h - 46, area.w, 46);
  line_h(ctx, transport.x, transport.y, transport.w, t->border);
  {
    int cx = transport.x + transport.w / 2;
    int cy = transport.y + 23;
    ta_Rect play_rect = ta_rect(cx - 16, cy - 16, 32, 32);
    ta_Id play_id = ID_TOOL_BASE + 20;
    ta_ui_round_rect(ctx, play_rect, 16.0f, t->brand);
    ta_ui_icon(ctx, ui, playing ? SF_ICON_PAUSE : SF_ICON_PLAY,
      ta_rect(cx - 8, cy - 8, 16, 16), t->brand_text);
    ta_update_control(ctx, play_id, play_rect, 0);
    if ((ctx->mouse_pressed & TA_MOUSE_LEFT) && ctx->focus == play_id) {
      playing = !playing;
    }
    icon_btn(ctx, ui, ta_rect(cx - 58, cy - 12, 24, 24),
      SF_ICON_SKIP_BACK, TA_UI_BUTTON_GHOST, ID_TOOL_BASE + 21);
    icon_btn(ctx, ui, ta_rect(cx + 34, cy - 12, 24, 24),
      SF_ICON_SKIP_FORWARD, TA_UI_BUTTON_GHOST, ID_TOOL_BASE + 22);
    {
      char cur[32];
      timeline_time(playhead_seconds, cur, sizeof(cur), 1);
      text(ctx, ui, ui->fonts.mono,
        ta_rect(transport.x + 16, transport.y + 14, 100, 18), cur,
        t->text, TA_UI_TEXT_LEFT);
    }
    text(ctx, ui, ui->fonts.mono, ta_rect(transport.x + 112, transport.y + 14,
      100, 18), "/ 00:00:30:00", t->text_faint, TA_UI_TEXT_LEFT);
    icon_btn(ctx, ui, ta_rect(transport.x + transport.w - 76, cy - 12, 24, 24),
      muted ? SF_ICON_MUTE : SF_ICON_VOLUME, TA_UI_BUTTON_GHOST, ID_VOLUME);
    icon_btn(ctx, ui, ta_rect(transport.x + transport.w - 44, cy - 12, 24, 24),
      SF_ICON_FULLSCREEN, TA_UI_BUTTON_GHOST, ID_TOOL_BASE + 23);
  }
}

static void draw_assets(ta_Context *ctx, const ta_Ui *ui, ta_Rect area) {
  const ta_UiTheme *t = ui->theme;
  int i;
  int card_w;
  int card_h = 104;
  int gap = 8;
  int x0 = area.x + 8;
  int y0 = area.y + 104;
  const char *tabs[2] = { "Media", "Stock" };
  ta_Rect search;
  fill(ctx, area, t->surface);
  line_v(ctx, area.x + area.w - 1, area.y, area.h, t->border);
  panel_header(ctx, ui, ta_rect(area.x, area.y, area.w, 34), "Assets");
  icon_btn(ctx, ui, ta_rect(area.x + area.w - 34, area.y + 10, 24, 24),
    SF_ICON_PLUS, TA_UI_BUTTON_GHOST, ID_TOOL_BASE + 30);
  ta_ui_tabs(ctx, ui, ta_rect(area.x + 8, area.y + 38, area.w - 16, 24),
    tabs, 2, &media_tab);
  search = ta_rect(area.x + 8, area.y + 70, area.w - 16, 28);
  ta_ui_text_input(ctx, ui, search, search_text, sizeof(search_text),
    ID_SEARCH, "Search media", TA_UI_PLAIN);
  card_w = (area.w - 16 - gap) / 2;
  ta_push_clip_rect(ctx, ta_rect(area.x, y0, area.w, area.h - 144));
  for (i = 0; i < ASSET_COUNT; i++) {
    int col = i % 2;
    int row = i / 2;
    ta_Rect card = ta_rect(x0 + col * (card_w + gap),
      y0 + row * (card_h + gap), card_w, card_h);
    ta_Rect thumb;
    ta_Id id = ID_ASSET_GRID + (ta_Id) i;
    int selected = selected_asset == i;
    ta_ui_frame(ctx, ui, card, t->surface_raised,
      selected ? t->brand : t->border, (float) t->radius_md,
      t->border_width);
    thumb = ta_rect(card.x + 4, card.y + 4, card.w - 8, 68);
    ta_ui_round_rect(ctx, thumb, (float) t->radius_sm, assets[i].color);
    icon_btn(ctx, ui, ta_rect(thumb.x + thumb.w / 2 - 9,
      thumb.y + thumb.h / 2 - 9, 18, 18),
      media_tab == 1 ? SF_ICON_SEARCH : SF_ICON_FILM,
      TA_UI_BUTTON_GHOST, ID_TOOL_BASE + 40 + (ta_Id) i);
    {
      ta_Rect db = ta_rect(thumb.x + thumb.w - 42, thumb.y + thumb.h - 18,
        38, 14);
      ta_ui_badge(ctx, ui, db, assets[i].duration,
        alpha_color(t->background, 190), t->text_muted);
    }
    text(ctx, ui, ui->fonts.small,
      ta_rect(card.x + 6, card.y + 76, card.w - 12, 18),
      assets[i].name, selected ? t->text : t->text_muted,
      TA_UI_TEXT_LEFT);
    ta_update_control(ctx, id, card, 0);
    if ((ctx->mouse_pressed & TA_MOUSE_LEFT) && ctx->hover == id) {
      selected_asset = i;
    }
  }
  ta_pop_clip_rect(ctx);
  button(ctx, ui, ta_rect(area.x + 8, area.y + area.h - 36,
    area.w - 16, 28), "Import media", SF_ICON_UPLOAD,
    TA_UI_BUTTON_OUTLINE, TA_UI_CONTROL_SM, ID_TOOL_BASE + 50);
}


static void prop_label(ta_Context *ctx, const ta_Ui *ui, int x, int y,
  int w, const char *label)
{
  const ta_UiTheme *t = ui->theme;
  text(ctx, ui, ui->fonts.label, ta_rect(x, y, w, 12), label,
    t->text_muted, TA_UI_TEXT_LEFT);
}

static int section_bar(ta_Context *ctx, const ta_Ui *ui, int x, int y,
  int w, const char *title, int *open, int first)
{
  const ta_UiTheme *t = ui->theme;
  if (!first) { line_h(ctx, x, y, w, t->border); }
  ta_ui_section_header(ctx, ui, ta_rect(x, y, w, 28), title, open, 0);
  line_h(ctx, x, y + 28, w, t->border);
  return y + 28;
}

static void draw_inspector(ta_Context *ctx, const ta_Ui *ui, ta_Rect area)
{
  const ta_UiTheme *t = ui->theme;
  const char *tabs[3] = { "Video", "Text", "Audio" };
  const char *align[3] = { "Left", "Center", "Right" };
  int x = area.x + 12;
  int w = area.w - 24;
  int y;
  fill(ctx, area, t->surface);
  line_v(ctx, area.x, area.y, area.h, t->border);
  ta_push_clip_rect(ctx, area);
  ta_push_id(ctx, "inspector", 9);
  {
    ta_Color header_border = t->border;
    int tab_width = ta_ui_tabs_width(ctx, ui, tabs, 3);
    header_border.a = 10;
    text(ctx, ui, ui->fonts.tab ? ui->fonts.tab : ui->fonts.label,
      ta_rect(x, area.y, 80, 36), "Panel", t->text, TA_UI_TEXT_LEFT);
    ta_ui_tabs(ctx, ui, ta_rect(area.x + area.w - 12 - tab_width, area.y,
      tab_width, 36), tabs, 3, &inspector_tab);
    line_h(ctx, area.x, area.y + 35, area.w, header_border);
  }
  y = area.y + 48;
  ta_push_clip_rect(ctx, ta_rect(area.x + 1, y - 4, area.w - 1,
    area.h - (y - area.y) - 4));

  if (inspector_tab == 0) {
    y = section_bar(ctx, ui, x, y, w, "Transform", &show_transform, 1);
    if (show_transform) {
      prop_label(ctx, ui, x, y + 8, w, "Position");
      ta_ui_number_input(ctx, ui, ta_rect(x, y + 24, (w - 8) / 2, 28),
        &position_x, -100000.0f, 100000.0f, 1.0f, 1,
        position_x_text, sizeof(position_x_text), ID_POS_X, TA_UI_PLAIN);
      ta_ui_number_input(ctx, ui, ta_rect(x + (w - 8) / 2 + 8, y + 24,
        (w - 8) / 2, 28), &position_y, -100000.0f, 100000.0f, 1.0f, 1,
        position_y_text, sizeof(position_y_text), ID_POS_Y, TA_UI_PLAIN);
      prop_label(ctx, ui, x, y + 60, w, "Scale");
      ta_ui_slider(ctx, ui, ta_rect(x, y + 76, w, 28), "Scale",
        &scale_value, 0.0f, 200.0f, "%", 0);
      prop_label(ctx, ui, x, y + 112, w, "Rotation");
      ta_ui_slider(ctx, ui, ta_rect(x, y + 128, w, 28), "Angle",
        &rotation_value, -180.0f, 180.0f, "°", 1);
      y += 164;
    }
    y = section_bar(ctx, ui, x, y, w, "Appearance", &show_appearance, 0);
    if (show_appearance) {
      prop_label(ctx, ui, x, y + 8, w, "Opacity");
      ta_ui_slider(ctx, ui, ta_rect(x, y + 24, w, 28), "Opacity",
        &opacity_value, 0.0f, 100.0f, "%", 0);
      prop_label(ctx, ui, x, y + 60, w, "Blend");
      ta_ui_select(ctx, ui, ta_rect(x, y + 76, w, 28), blend_labels,
        (int) (sizeof(blend_labels) / sizeof(blend_labels[0])),
        &blend_index, ID_BLEND);
      ta_ui_checkbox(ctx, ui, ta_rect(x, y + 112, w, 28), "Visible",
        &visible);
      y += 148;
    }
    y = section_bar(ctx, ui, x, y, w, "Crop", &show_crop, 0);
    if (show_crop) {
      int cw = (w - 8) / 2;
      prop_label(ctx, ui, x, y + 8, cw, "Left");
      ta_ui_number_input(ctx, ui, ta_rect(x, y + 24, cw, 28),
        &crop_left, 0.0f, 100.0f, 1.0f, 0,
        crop_left_text, sizeof(crop_left_text), ID_CROP_LEFT, TA_UI_PLAIN);
      prop_label(ctx, ui, x + cw + 8, y + 8, cw, "Right");
      ta_ui_number_input(ctx, ui, ta_rect(x + cw + 8, y + 24, cw, 28),
        &crop_right, 0.0f, 100.0f, 1.0f, 0,
        crop_right_text, sizeof(crop_right_text), ID_CROP_RIGHT, TA_UI_PLAIN);
      prop_label(ctx, ui, x, y + 60, cw, "Top");
      ta_ui_number_input(ctx, ui, ta_rect(x, y + 76, cw, 28),
        &crop_top, 0.0f, 100.0f, 1.0f, 0,
        crop_top_text, sizeof(crop_top_text), ID_CROP_TOP, TA_UI_PLAIN);
      prop_label(ctx, ui, x + cw + 8, y + 60, cw, "Bottom");
      ta_ui_number_input(ctx, ui, ta_rect(x + cw + 8, y + 76, cw, 28),
        &crop_bottom, 0.0f, 100.0f, 1.0f, 0,
        crop_bottom_text, sizeof(crop_bottom_text), ID_CROP_BOTTOM,
        TA_UI_PLAIN);
    }
  } else if (inspector_tab == 1) {
    y = section_bar(ctx, ui, x, y, w, "Rich Text", &show_text, 1);
    if (show_text) {
      prop_label(ctx, ui, x, y + 8, w, "Content");
      ta_ui_text_input(ctx, ui, ta_rect(x, y + 24, w, 28),
        title_text, sizeof(title_text), ID_TEXT_CONTENT,
        "Title text", TA_UI_PLAIN);
      prop_label(ctx, ui, x, y + 60, w, "Align");
      ta_ui_tabs(ctx, ui, ta_rect(x, y + 72, w, 26), align, 3, &align_tab);
      prop_label(ctx, ui, x, y + 106, w, "Fill");
      ta_ui_round_rect(ctx, ta_rect(x, y + 122, w, 28),
        (float) t->radius_md, t->input);
      ta_ui_round_rect(ctx, ta_rect(x + 6, y + 128, 16, 16),
        (float) t->radius_xs, t->brand);
      text(ctx, ui, ui->fonts.mono, ta_rect(x + 30, y + 126, w - 36, 20),
        "#00A355", t->text, TA_UI_TEXT_LEFT);
      prop_label(ctx, ui, x, y + 158, w, "Size");
      ta_ui_slider(ctx, ui, ta_rect(x, y + 174, w, 28), "Size",
        &text_size_value, 12.0f, 160.0f, "px", 0);
      y += 210;
    }
    y = section_bar(ctx, ui, x, y, w, "Appearance", &show_appearance, 0);
    if (show_appearance) {
      prop_label(ctx, ui, x, y + 8, w, "Opacity");
      ta_ui_slider(ctx, ui, ta_rect(x, y + 24, w, 28), "Opacity",
        &opacity_value, 0.0f, 100.0f, "%", 0);
    }
  } else {
    y = section_bar(ctx, ui, x, y, w, "Audio", &show_audio, 1);
    if (show_audio) {
      prop_label(ctx, ui, x, y + 8, w, "Volume");
      ta_ui_slider(ctx, ui, ta_rect(x, y + 24, w, 28), "Volume",
        &volume_value, 0.0f, 100.0f, "%", 0);
      prop_label(ctx, ui, x, y + 60, w, "Fade");
      ta_ui_slider(ctx, ui, ta_rect(x, y + 76, w, 28), "Fade",
        &fade_value, 0.0f, 100.0f, "%", 0);
      ta_ui_checkbox(ctx, ui, ta_rect(x, y + 112, w, 28), "Muted",
        &muted);
    }
  }
  ta_pop_clip_rect(ctx);
  ta_pop_id(ctx);
  ta_pop_clip_rect(ctx);
}


static void clamp_playhead(float duration) {
  if (playhead_seconds < 0.0f) { playhead_seconds = 0.0f; }
  if (playhead_seconds > duration) { playhead_seconds = duration; }
}

static void timeline_time(float seconds, char *buf, int cap, int frames) {
  int total = (int) seconds;
  int h = total / 3600;
  int m = (total / 60) % 60;
  int s = total % 60;
  int f = frames ? (int) ((seconds - (float) total) * 24.0f) : 0;
  if (frames) {
    snprintf(buf, cap, "%02d:%02d:%02d:%02d", h, m, s, f);
  } else {
    snprintf(buf, cap, "%02d:%02d", m, s);
  }
}

static void draw_timeline_clip(ta_Context *ctx, const ta_Ui *ui,
  ta_Rect r, const MockClip *clip, int i)
{
  const ta_UiTheme *t = ui->theme;
  ta_Id id = ID_CLIP_BASE + (ta_Id) i;
  int selected = selected_clip == i;
  int hover;
  int bars;
  int n;
  ta_update_control(ctx, id, r, 0);
  hover = ctx->hover == id;
  ta_ui_frame(ctx, ui, r, clip->fill,
    selected ? t->brand : clip->border, 5.0f, selected ? 2 : 1);
  ta_push_clip_rect(ctx, r);
  if (clip->kind == 0) {
    bars = r.w / 18;
    for (n = 0; n < bars; n++) {
      int bx = r.x + 6 + n * 18;
      ta_ui_round_rect(ctx, ta_rect(bx, r.y + 6, 10, r.h - 24),
        2.0f, alpha_color(clip->border, 60));
    }
  } else if (clip->kind == 1) {
    bars = r.w / 4;
    for (n = 0; n < bars; n++) {
      int h = 3 + ((n * 11 + i * 7) % (r.h / 2));
      int bx = r.x + 3 + n * 4;
      ta_ui_round_rect(ctx, ta_rect(bx, r.y + r.h - 8 - h, 2, h),
        1.0f, alpha_color(clip->border, 150));
    }
  }
  if (r.w > 56) {
    text(ctx, ui, ui->fonts.small,
      ta_rect(r.x + 7, r.y + 4, r.w - 14, 16), clip->label,
      selected || hover ? t->text : t->text_muted, TA_UI_TEXT_LEFT);
  }
  ta_pop_clip_rect(ctx);
  if ((ctx->mouse_pressed & TA_MOUSE_LEFT) && hover) {
    selected_clip = i;
  }
}

static void draw_timeline(ta_Context *ctx, const ta_Ui *ui, ta_Rect area)
{
  const ta_UiTheme *t = ui->theme;
  int toolbar_h = 36;
  int ruler_h = 24;
  int track_h = (area.h - toolbar_h - ruler_h) / 2;
  int track_y;
  int track_x = TRACK_HEAD_W;
  int lane_w = area.w - TRACK_HEAD_W;
  float pps;
  float duration = 30.0f;
  int i;
  char timebuf[32];
  ta_Rect toolbar = ta_rect(area.x, area.y, area.w, toolbar_h);
  ta_Rect ruler = ta_rect(track_x, area.y + toolbar_h + 1, lane_w, ruler_h);
  int playhead_x;
  if (track_h < 44) { return; }
  fill(ctx, area, t->surface);
  line_h(ctx, 0, area.y, area.w, t->border);

  fill(ctx, toolbar, t->surface);
  line_h(ctx, 0, toolbar.y + toolbar_h - 1, area.w, t->border);
  icon_btn(ctx, ui, ta_rect(12, toolbar.y + 7, 24, 24), SF_ICON_TRASH,
    TA_UI_BUTTON_GHOST, ID_DELETE);
  icon_btn(ctx, ui, ta_rect(42, toolbar.y + 7, 24, 24), SF_ICON_SCISSORS,
    TA_UI_BUTTON_GHOST, ID_SPLIT);
  icon_btn(ctx, ui, ta_rect(72, toolbar.y + 7, 24, 24), SF_ICON_COPY,
    TA_UI_BUTTON_GHOST, ID_COPY);
  timeline_time(playhead_seconds, timebuf, sizeof(timebuf), 1);
  text(ctx, ui, ui->fonts.mono,
    ta_rect(area.w / 2 - 60, toolbar.y + 9, 120, 18), timebuf,
    t->text, TA_UI_TEXT_CENTER);
  icon_btn(ctx, ui, ta_rect(area.w - 82, toolbar.y + 7, 24, 24),
    SF_ICON_ZOOM_OUT, TA_UI_BUTTON_GHOST, ID_ZOOM_OUT);
  icon_btn(ctx, ui, ta_rect(area.w - 52, toolbar.y + 7, 24, 24),
    SF_ICON_ZOOM_IN, TA_UI_BUTTON_GHOST, ID_ZOOM_IN);
  if ((ctx->mouse_pressed & TA_MOUSE_LEFT) && ctx->hover == ID_ZOOM_OUT) {
    timeline_zoom *= 0.8f;
    if (timeline_zoom < 0.5f) { timeline_zoom = 0.5f; }
  }
  if ((ctx->mouse_pressed & TA_MOUSE_LEFT) && ctx->hover == ID_ZOOM_IN) {
    timeline_zoom *= 1.25f;
    if (timeline_zoom > 2.0f) { timeline_zoom = 2.0f; }
  }
  if ((ctx->mouse_pressed & TA_MOUSE_LEFT) && ctx->hover == ID_DELETE &&
      selected_clip >= 0 && selected_clip < CLIP_COUNT) {
    clip_deleted[selected_clip] = 1;
    selected_clip = -1;
  }

  pps = ((float) lane_w - 12.0f) / duration * timeline_zoom;
  if (pps < 18.0f) { pps = 18.0f; }
  playhead_x = track_x + (int) (playhead_seconds * pps);

  fill(ctx, ta_rect(0, area.y + toolbar_h, TRACK_HEAD_W,
    area.h - toolbar_h), t->surface);
  line_v(ctx, TRACK_HEAD_W - 1, area.y + toolbar_h,
    area.h - toolbar_h, t->border);
  fill(ctx, ruler, t->background);
  line_h(ctx, 0, ruler.y + ruler.h - 1, area.w, t->border);
  for (i = 0; i <= 30; i++) {
    int x = track_x + (int) (i * pps);
    int major = (i % 5) == 0;
    if (x > area.w) { break; }
    ta_ui_round_rect(ctx, ta_rect(x, ruler.y + (major ? 8 : 14), 1,
      major ? 10 : 5), 0.0f, major ? t->text_faint : t->border_strong);
    if (major && x + 44 < area.w) {
      timeline_time((float) i, timebuf, sizeof(timebuf), 0);
      text(ctx, ui, ui->fonts.mono,
        ta_rect(x + 4, ruler.y + 3, 60, 14), timebuf, t->text_muted,
        TA_UI_TEXT_LEFT);
    }
  }
  {
    ta_Id id = ID_RULER;
    ta_Rect hr = ta_rect(track_x, ruler.y, lane_w, ruler.h);
    ta_update_control(ctx, id, hr, 0);
    if (ctx->focus == id && (ctx->mouse_down & TA_MOUSE_LEFT)) {
      playhead_seconds = (ctx->mouse_pos.x - track_x) / pps;
      clamp_playhead(duration);
    }
  }

  track_y = area.y + toolbar_h + ruler_h;
  for (i = 0; i < 2; i++) {
    ta_Rect header = ta_rect(0, track_y + i * track_h, TRACK_HEAD_W,
      track_h);
    ta_Rect lane = ta_rect(track_x, track_y + i * track_h, lane_w,
      track_h);
    fill(ctx, header, t->background);
    line_h(ctx, 0, header.y + track_h - 1, TRACK_HEAD_W, t->border);
    line_v(ctx, TRACK_HEAD_W - 1, header.y, track_h, t->border);
    text(ctx, ui, ui->fonts.label,
      ta_rect(12, header.y + 8, 100, 14), i == 0 ? "V1" : "A1",
      t->text_muted, TA_UI_TEXT_LEFT);
    if (i == 0) {
      icon_btn(ctx, ui, ta_rect(TRACK_HEAD_W - 64, header.y + 6, 20, 20),
        SF_ICON_EYE, TA_UI_BUTTON_GHOST, ID_EYE);
      icon_btn(ctx, ui, ta_rect(TRACK_HEAD_W - 36, header.y + 6, 20, 20),
        SF_ICON_LOCK, TA_UI_BUTTON_GHOST, ID_LOCK);
    } else {
      icon_btn(ctx, ui, ta_rect(TRACK_HEAD_W - 64, header.y + 6, 20, 20),
        muted ? SF_ICON_MUTE : SF_ICON_VOLUME, TA_UI_BUTTON_GHOST, ID_VOLUME);
      icon_btn(ctx, ui, ta_rect(TRACK_HEAD_W - 36, header.y + 6, 20, 20),
        SF_ICON_LOCK, TA_UI_BUTTON_GHOST, ID_LOCK);
    }
    fill(ctx, lane, i == 0 ? t->background : t->surface);
    {
      int g;
      for (g = 0; g <= 30; g += 5) {
        int gx = track_x + (int) (g * pps);
        line_v(ctx, gx, lane.y, lane.h, alpha_color(t->border, 90));
      }
    }
  }
  for (i = 0; i < CLIP_COUNT; i++) {
    const MockClip *clip = &clips[i];
    int x;
    int w;
    int y;
    if (clip_deleted[i]) { continue; }
    x = track_x + (int) (clip->start * pps);
    w = (int) (clip->duration * pps);
    y = track_y + clip->track * track_h + 7;
    if (x < track_x) { w -= track_x - x; x = track_x; }
    if (x + w > area.w) { w = area.w - x; }
    if (w < 4) { continue; }
    draw_timeline_clip(ctx, ui, ta_rect(x, y, w, track_h - 14), clip, i);
  }
  playhead_x = track_x + (int) (playhead_seconds * pps);
  if (playhead_x >= track_x && playhead_x <= area.w) {
    ta_ui_round_rect(ctx, ta_rect(playhead_x, ruler.y + 2, 1,
      area.h - ruler.y - 2), 0.0f, t->brand);
    ta_ui_round_rect(ctx, ta_rect(playhead_x - 4, ruler.y + 1, 9, 7),
      3.0f, t->brand);
  }
}

void editor_ui_frame(ta_Context *ctx, const ta_Ui *ui, int width,
  int height)
{
  const ta_UiTheme *t = ui->theme;
  int main_h = height - TOP_H - TIMELINE_H;
  ta_Rect top = ta_rect(0, 0, width, TOP_H);
  ta_Rect rail = ta_rect(0, TOP_H, RAIL_W, main_h);
  ta_Rect assets = ta_rect(RAIL_W, TOP_H, LEFT_W, main_h);
  ta_Rect center = ta_rect(RAIL_W + LEFT_W, TOP_H,
    width - RAIL_W - LEFT_W - RIGHT_W, main_h);
  ta_Rect inspector = ta_rect(width - RIGHT_W, TOP_H, RIGHT_W, main_h);
  ta_Rect timeline = ta_rect(0, height - TIMELINE_H, width, TIMELINE_H);
  static const int tool_icons[] = {
    SF_ICON_IMAGE, SF_ICON_TEXT, SF_ICON_SHAPE, SF_ICON_EFFECTS,
    SF_ICON_TRANSITION, SF_ICON_ELEMENTS, SF_ICON_CAPTIONS
  };
  int i;
  if (width < 900 || height < 620) { return; }
  fill(ctx, ta_rect(0, 0, width, height), t->background);

  /* top bar */
  fill(ctx, top, t->surface);
  line_h(ctx, 0, TOP_H - 1, width, t->border);
  ta_ui_round_rect(ctx, ta_rect(16, 8, 24, 24), (float) t->radius_sm,
    t->brand);
  text(ctx, ui, ui->fonts.body, ta_rect(16, 8, 24, 24), "A",
    t->brand_text, TA_UI_TEXT_CENTER);
  ta_ui_text_input(ctx, ui, ta_rect(50, 8, 246, 24),
    project_name, sizeof(project_name), ID_PROJECT, "Untitled project",
    TA_UI_PLAIN);
  icon_btn(ctx, ui, ta_rect(width / 2 - 44, 8, 24, 24),
    SF_ICON_UNDO, TA_UI_BUTTON_GHOST, ID_TOOL_BASE + 60);
  icon_btn(ctx, ui, ta_rect(width / 2 - 16, 8, 24, 24),
    SF_ICON_REDO, TA_UI_BUTTON_GHOST, ID_TOOL_BASE + 61);
  button(ctx, ui, ta_rect(width - 268, 8, 88, 24), "Inspector", 0,
    TA_UI_BUTTON_GHOST, TA_UI_CONTROL_SM, ID_TOOL_BASE + 62);
  button(ctx, ui, ta_rect(width - 172, 7, 92, 26), "Export",
    SF_ICON_DOWNLOAD, TA_UI_BUTTON_DEFAULT, TA_UI_CONTROL_SM,
    ID_TOOL_BASE + 63);
  icon_btn(ctx, ui, ta_rect(width - 70, 8, 24, 24),
    SF_ICON_SETTINGS, TA_UI_BUTTON_GHOST, ID_TOOL_BASE + 64);
  text(ctx, ui, ui->fonts.mono, ta_rect(width - 44, 10, 32, 18), "60",
    t->text_faint, TA_UI_TEXT_RIGHT);

  /* left rail */
  fill(ctx, rail, t->surface);
  line_v(ctx, RAIL_W - 1, TOP_H, main_h, t->border);
  ta_ui_round_rect(ctx, ta_rect(10, TOP_H + 12, 32, 7 * 34 + 4),
    (float) t->radius_lg, t->surface_raised);
  for (i = 0; i < 7; i++) {
    ta_Rect r = ta_rect(12, TOP_H + 16 + i * 34, 28, 28);
    int res = icon_btn(ctx, ui, r, tool_icons[i],
      active_tool == i ? TA_UI_BUTTON_SECONDARY : TA_UI_BUTTON_GHOST,
      ID_TOOL_BASE + i);
    if (res & TA_RES_ACTIVE) { active_tool = i; }
  }

  draw_assets(ctx, ui, assets);
  fill(ctx, center, t->background);
  draw_preview(ctx, ui, center);

  draw_inspector(ctx, ui, inspector);

  draw_timeline(ctx, ui, timeline);
}
