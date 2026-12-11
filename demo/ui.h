#ifndef DEMO_UI_H
#define DEMO_UI_H

#include <stdio.h>
#include <string.h>
#include "taushi.h"


static  char logbuf[64000];
static   int logbuf_updated = 0;
static float bg[3] = { 90, 95, 100 };


static void write_log(const char *text) {
  if (logbuf[0]) { strcat(logbuf, "\n"); }
  strcat(logbuf, text);
  logbuf_updated = 1;
}


static void demo_shape(ta_Context *ctx, int type, ta_Rect r,
  ta_Color color, float p0)
{
  ta_GpuCommand *cmd = ta_push_command(ctx, type);
  cmd->x = (float) r.x;
  cmd->y = (float) r.y;
  cmd->w = (float) r.w;
  cmd->h = (float) r.h;
  cmd->color = color;
  cmd->p0 = p0;
}


static void test_window(ta_Context *ctx) {
  /* do window */
  if (ta_begin_window(ctx, "Demo Window", ta_rect(40, 40, 300, 450))) {
    ta_Container *win = ta_get_current_container(ctx);
    win->rect.w = ta_max(win->rect.w, 240);
    win->rect.h = ta_max(win->rect.h, 300);

    /* window info */
    if (ta_header(ctx, "Window Info")) {
      ta_Container *win = ta_get_current_container(ctx);
      char buf[64];
      ta_layout_row(ctx, 2, (int[]) { 54, -1 }, 0);
      ta_label(ctx,"Position:");
      sprintf(buf, "%d, %d", win->rect.x, win->rect.y); ta_label(ctx, buf);
      ta_label(ctx, "Size:");
      sprintf(buf, "%d, %d", win->rect.w, win->rect.h); ta_label(ctx, buf);
    }

    /* labels + buttons */
    if (ta_header_ex(ctx, "Test Buttons", TA_OPT_EXPANDED)) {
      ta_layout_row(ctx, 3, (int[]) { 100, -105, -1 }, 0);
      ta_label(ctx, "Test buttons 1:");
      if (ta_button(ctx, "Button 1")) { write_log("Pressed button 1"); }
      if (ta_button(ctx, "Button 2")) { write_log("Pressed button 2"); }
      ta_label(ctx, "Test buttons 2:");
      if (ta_button(ctx, "Button 3")) { write_log("Pressed button 3"); }
      if (ta_button(ctx, "Popup")) { ta_open_popup(ctx, "Test Popup"); }
      if (ta_begin_popup(ctx, "Test Popup")) {
        ta_button(ctx, "Hello");
        ta_button(ctx, "World");
        ta_end_popup(ctx);
      }
    }

    /* tree */
    if (ta_header_ex(ctx, "Tree and Text", TA_OPT_EXPANDED)) {
      ta_layout_row(ctx, 2, (int[]) { 140, -1 }, 0);
      ta_layout_begin_column(ctx);
      if (ta_begin_treenode(ctx, "Test 1")) {
        if (ta_begin_treenode(ctx, "Test 1a")) {
          ta_label(ctx, "Hello");
          ta_label(ctx, "world");
          ta_end_treenode(ctx);
        }
        if (ta_begin_treenode(ctx, "Test 1b")) {
          if (ta_button(ctx, "Button 1")) { write_log("Pressed button 1"); }
          if (ta_button(ctx, "Button 2")) { write_log("Pressed button 2"); }
          ta_end_treenode(ctx);
        }
        ta_end_treenode(ctx);
      }
      if (ta_begin_treenode(ctx, "Test 2")) {
        ta_layout_row(ctx, 2, (int[]) { 54, 54 }, 0);
        if (ta_button(ctx, "Button 3")) { write_log("Pressed button 3"); }
        if (ta_button(ctx, "Button 4")) { write_log("Pressed button 4"); }
        if (ta_button(ctx, "Button 5")) { write_log("Pressed button 5"); }
        if (ta_button(ctx, "Button 6")) { write_log("Pressed button 6"); }
        ta_end_treenode(ctx);
      }
      if (ta_begin_treenode(ctx, "Test 3")) {
        static int checks[3] = { 1, 0, 1 };
        ta_checkbox(ctx, "Checkbox 1", &checks[0]);
        ta_checkbox(ctx, "Checkbox 2", &checks[1]);
        ta_checkbox(ctx, "Checkbox 3", &checks[2]);
        ta_end_treenode(ctx);
      }
      ta_layout_end_column(ctx);

      ta_layout_begin_column(ctx);
      ta_layout_row(ctx, 1, (int[]) { -1 }, 0);
      ta_text(ctx, "Lorem ipsum dolor sit amet, consectetur adipiscing "
        "elit. Maecenas lacinia, sem eu lacinia molestie, mi risus faucibus "
        "ipsum, eu varius magna felis a nulla.");
      ta_layout_end_column(ctx);
    }

    /* analytic shapes: these exercise the Metal SDF fragment path */
    if (ta_header_ex(ctx, "Painter Shapes", TA_OPT_EXPANDED)) {
      ta_Rect r;
      ta_layout_row(ctx, 4, (int[]) { 32, 32, 32, 32 }, 32);
      r = ta_layout_next(ctx);
      demo_shape(ctx, TA_GPU_RECT, r, ctx->style->colors[TA_COLOR_BUTTON], 8.0f);
      r = ta_layout_next(ctx);
      demo_shape(ctx, TA_GPU_CIRCLE, r, ctx->style->colors[TA_COLOR_BUTTONHOVER], 0.0f);
      r = ta_layout_next(ctx);
      demo_shape(ctx, TA_GPU_RING, r, ctx->style->colors[TA_COLOR_TITLETEXT], 5.0f);
      r = ta_layout_next(ctx);
      demo_shape(ctx, TA_GPU_DIAMOND, r, ctx->style->colors[TA_COLOR_BUTTONFOCUS], 0.0f);
    }

    /* background color sliders */
    if (ta_header_ex(ctx, "Background Color", TA_OPT_EXPANDED)) {
      ta_layout_row(ctx, 2, (int[]) { -78, -1 }, 74);
      /* sliders */
      ta_layout_begin_column(ctx);
      ta_layout_row(ctx, 2, (int[]) { 46, -1 }, 0);
      ta_label(ctx, "Red:");   ta_slider(ctx, &bg[0], 0, 255);
      ta_label(ctx, "Green:"); ta_slider(ctx, &bg[1], 0, 255);
      ta_label(ctx, "Blue:");  ta_slider(ctx, &bg[2], 0, 255);
      ta_layout_end_column(ctx);
      /* color preview */
      ta_Rect r = ta_layout_next(ctx);
      ta_draw_rect(ctx, r, ta_color(bg[0], bg[1], bg[2], 255));
      char buf[32];
      sprintf(buf, "#%02X%02X%02X", (int) bg[0], (int) bg[1], (int) bg[2]);
      ta_draw_control_text(ctx, buf, r, TA_COLOR_TEXT, TA_OPT_ALIGNCENTER);
    }

    ta_end_window(ctx);
  }
}


static void log_window(ta_Context *ctx) {
  if (ta_begin_window(ctx, "Log Window", ta_rect(350, 40, 300, 200))) {
    /* output text panel */
    ta_layout_row(ctx, 1, (int[]) { -1 }, -25);
    ta_begin_panel(ctx, "Log Output");
    ta_Container *panel = ta_get_current_container(ctx);
    ta_layout_row(ctx, 1, (int[]) { -1 }, -1);
    ta_text(ctx, logbuf);
    ta_end_panel(ctx);
    if (logbuf_updated) {
      panel->scroll.y = panel->content_size.y;
      logbuf_updated = 0;
    }

    /* input textbox + submit button */
    static char buf[128];
    int submitted = 0;
    ta_layout_row(ctx, 2, (int[]) { -70, -1 }, 0);
    if (ta_textbox(ctx, buf, sizeof(buf)) & TA_RES_SUBMIT) {
      ta_set_focus(ctx, ctx->last_id);
      submitted = 1;
    }
    if (ta_button(ctx, "Submit")) { submitted = 1; }
    if (submitted) {
      write_log(buf);
      buf[0] = '\0';
    }

    ta_end_window(ctx);
  }
}


static int uint8_slider(ta_Context *ctx, unsigned char *value, int low, int high) {
  static float tmp;
  ta_push_id(ctx, &value, sizeof(value));
  tmp = *value;
  int res = ta_slider_ex(ctx, &tmp, low, high, 0, "%.0f", TA_OPT_ALIGNCENTER);
  *value = tmp;
  ta_pop_id(ctx);
  return res;
}


static void style_window(ta_Context *ctx) {
  static struct { const char *label; int idx; } colors[] = {
    { "text:",         TA_COLOR_TEXT        },
    { "border:",       TA_COLOR_BORDER      },
    { "windowbg:",     TA_COLOR_WINDOWBG    },
    { "titlebg:",      TA_COLOR_TITLEBG     },
    { "titletext:",    TA_COLOR_TITLETEXT   },
    { "panelbg:",      TA_COLOR_PANELBG     },
    { "button:",       TA_COLOR_BUTTON      },
    { "buttonhover:",  TA_COLOR_BUTTONHOVER },
    { "buttonfocus:",  TA_COLOR_BUTTONFOCUS },
    { "base:",         TA_COLOR_BASE        },
    { "basehover:",    TA_COLOR_BASEHOVER   },
    { "basefocus:",    TA_COLOR_BASEFOCUS   },
    { "scrollbase:",   TA_COLOR_SCROLLBASE  },
    { "scrollthumb:",  TA_COLOR_SCROLLTHUMB },
    { NULL, 0 }
  };

  if (ta_begin_window(ctx, "Style Editor", ta_rect(350, 250, 300, 240))) {
    int sw = ta_get_current_container(ctx)->body.w * 0.14;
    ta_layout_row(ctx, 6, (int[]) { 80, sw, sw, sw, sw, -1 }, 0);
    for (int i = 0; colors[i].label; i++) {
      ta_label(ctx, colors[i].label);
      uint8_slider(ctx, &ctx->style->colors[i].r, 0, 255);
      uint8_slider(ctx, &ctx->style->colors[i].g, 0, 255);
      uint8_slider(ctx, &ctx->style->colors[i].b, 0, 255);
      uint8_slider(ctx, &ctx->style->colors[i].a, 0, 255);
      ta_draw_rect(ctx, ta_layout_next(ctx), ctx->style->colors[i]);
    }
    ta_end_window(ctx);
  }
}


static void process_frame(ta_Context *ctx, int width, int height) {
  ta_begin(ctx);
  /* draw the background as an ordinary command: a cached renderer can then
  ** repaint any tile without the application having to clear it separately */
  ta_draw_rect(ctx, ta_rect(0, 0, width, height),
    ta_color(bg[0], bg[1], bg[2], 255));
  style_window(ctx);
  log_window(ctx);
  test_window(ctx);
  ta_end(ctx);
}

#endif
