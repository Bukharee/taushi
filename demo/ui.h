#ifndef DEMO_UI_H
#define DEMO_UI_H

#include <stdio.h>
#include <string.h>
#include "taushi.h"


static  char log_buffer[64000];
static   int log_buffer_updated = 0;
static float background_color[3] = { 90, 95, 100 };


static void write_log(const char *message) {
  if (log_buffer[0]) { strcat(log_buffer, "\n"); }
  strcat(log_buffer, message);
  log_buffer_updated = 1;
}


static void demo_shape(ta_Context *context, int shape_type, ta_Rect rect,
  ta_Color color, float shape_parameter)
{
  ta_GpuCommand *command = ta_push_command(context, shape_type);
  command->x = (float) rect.x;
  command->y = (float) rect.y;
  command->w = (float) rect.w;
  command->h = (float) rect.h;
  command->color = color;
  command->p0 = shape_parameter;
}


static void test_window(ta_Context *context) {
  /* do window */
  if (ta_begin_window(context, "Demo Window", ta_rect(40, 40, 300, 450))) {
    ta_Container *window_container = ta_get_current_container(context);
    window_container->rect.w = ta_max(window_container->rect.w, 240);
    window_container->rect.h = ta_max(window_container->rect.h, 300);

    /* window info */
    if (ta_header(context, "Window Info")) {
      ta_Container *current_container = ta_get_current_container(context);
      char info_text[64];
      ta_layout_row(context, 2, (int[]) { 54, -1 }, 0);
      ta_label(context,"Position:");
      snprintf(info_text, sizeof(info_text), "%d, %d",
        current_container->rect.x, current_container->rect.y);
      ta_label(context, info_text);
      ta_label(context, "Size:");
      snprintf(info_text, sizeof(info_text), "%d, %d",
        current_container->rect.w, current_container->rect.h);
      ta_label(context, info_text);
    }

    /* labels + buttons */
    if (ta_header_ex(context, "Test Buttons", TA_OPT_EXPANDED)) {
      ta_layout_row(context, 3, (int[]) { 100, -105, -1 }, 0);
      ta_label(context, "Test buttons 1:");
      if (ta_button(context, "Button 1")) { write_log("Pressed button 1"); }
      if (ta_button(context, "Button 2")) { write_log("Pressed button 2"); }
      ta_label(context, "Test buttons 2:");
      if (ta_button(context, "Button 3")) { write_log("Pressed button 3"); }
      if (ta_button(context, "Popup")) { ta_open_popup(context, "Test Popup"); }
      if (ta_begin_popup(context, "Test Popup")) {
        ta_button(context, "Hello");
        ta_button(context, "World");
        ta_end_popup(context);
      }
    }

    /* tree */
    if (ta_header_ex(context, "Tree and Text", TA_OPT_EXPANDED)) {
      ta_layout_row(context, 2, (int[]) { 140, -1 }, 0);
      ta_layout_begin_column(context);
      if (ta_begin_treenode(context, "Test 1")) {
        if (ta_begin_treenode(context, "Test 1a")) {
          ta_label(context, "Hello");
          ta_label(context, "world");
          ta_end_treenode(context);
        }
        if (ta_begin_treenode(context, "Test 1b")) {
          if (ta_button(context, "Button 1")) { write_log("Pressed button 1"); }
          if (ta_button(context, "Button 2")) { write_log("Pressed button 2"); }
          ta_end_treenode(context);
        }
        ta_end_treenode(context);
      }
      if (ta_begin_treenode(context, "Test 2")) {
        ta_layout_row(context, 2, (int[]) { 54, 54 }, 0);
        if (ta_button(context, "Button 3")) { write_log("Pressed button 3"); }
        if (ta_button(context, "Button 4")) { write_log("Pressed button 4"); }
        if (ta_button(context, "Button 5")) { write_log("Pressed button 5"); }
        if (ta_button(context, "Button 6")) { write_log("Pressed button 6"); }
        ta_end_treenode(context);
      }
      if (ta_begin_treenode(context, "Test 3")) {
        static int checks[3] = { 1, 0, 1 };
        ta_checkbox(context, "Checkbox 1", &checks[0]);
        ta_checkbox(context, "Checkbox 2", &checks[1]);
        ta_checkbox(context, "Checkbox 3", &checks[2]);
        ta_end_treenode(context);
      }
      ta_layout_end_column(context);

      ta_layout_begin_column(context);
      ta_layout_row(context, 1, (int[]) { -1 }, 0);
      ta_text(context, "Lorem ipsum dolor sit amet, consectetur adipiscing "
        "elit. Maecenas lacinia, sem eu lacinia molestie, mi risus faucibus "
        "ipsum, eu varius magna felis a nulla.");
      ta_layout_end_column(context);
    }

    /* analytic shapes: these exercise the Metal SDF fragment path */
    if (ta_header_ex(context, "Painter Shapes", TA_OPT_EXPANDED)) {
      ta_Rect shape_rect;
      ta_layout_row(context, 4, (int[]) { 32, 32, 32, 32 }, 32);
      shape_rect = ta_layout_next(context);
      demo_shape(context, TA_GPU_RECT, shape_rect,
        context->style->colors[TA_COLOR_BUTTON], 8.0f);
      shape_rect = ta_layout_next(context);
      demo_shape(context, TA_GPU_CIRCLE, shape_rect,
        context->style->colors[TA_COLOR_BUTTONHOVER], 0.0f);
      shape_rect = ta_layout_next(context);
      demo_shape(context, TA_GPU_RING, shape_rect,
        context->style->colors[TA_COLOR_TITLETEXT], 5.0f);
      shape_rect = ta_layout_next(context);
      demo_shape(context, TA_GPU_DIAMOND, shape_rect,
        context->style->colors[TA_COLOR_BUTTONFOCUS], 0.0f);
    }

    /* background color sliders */
    if (ta_header_ex(context, "Background Color", TA_OPT_EXPANDED)) {
      ta_layout_row(context, 2, (int[]) { -78, -1 }, 74);
      /* sliders */
      ta_layout_begin_column(context);
      ta_layout_row(context, 2, (int[]) { 46, -1 }, 0);
      ta_label(context, "Red:");   ta_slider(context, &background_color[0], 0, 255);
      ta_label(context, "Green:"); ta_slider(context, &background_color[1], 0, 255);
      ta_label(context, "Blue:");  ta_slider(context, &background_color[2], 0, 255);
      ta_layout_end_column(context);
      /* color preview */
      ta_Rect preview_rect = ta_layout_next(context);
      ta_draw_rect(context, preview_rect,
        ta_color(background_color[0], background_color[1],
          background_color[2], 255));
      char color_text[32];
      snprintf(color_text, sizeof(color_text), "#%02X%02X%02X",
        (int) background_color[0], (int) background_color[1],
        (int) background_color[2]);
      ta_draw_control_text(context, color_text, preview_rect, TA_COLOR_TEXT,
        TA_OPT_ALIGNCENTER);
    }

    ta_end_window(context);
  }
}


static void log_window(ta_Context *context) {
  if (ta_begin_window(context, "Log Window", ta_rect(350, 40, 300, 200))) {
    /* output text panel */
    ta_layout_row(context, 1, (int[]) { -1 }, -25);
    ta_begin_panel(context, "Log Output");
    ta_Container *panel = ta_get_current_container(context);
    ta_layout_row(context, 1, (int[]) { -1 }, -1);
    ta_text(context, log_buffer);
    ta_end_panel(context);
    if (log_buffer_updated) {
      panel->scroll.y = panel->content_size.y;
      log_buffer_updated = 0;
    }

    /* input textbox + submit button */
    static char input_buffer[128];
    int submitted = 0;
    ta_layout_row(context, 2, (int[]) { -70, -1 }, 0);
    if (ta_textbox(context, input_buffer, sizeof(input_buffer)) &
        TA_RES_SUBMIT) {
      ta_set_focus(context, context->last_id);
      submitted = 1;
    }
    if (ta_button(context, "Submit")) { submitted = 1; }
    if (submitted) {
      write_log(input_buffer);
      input_buffer[0] = '\0';
    }

    ta_end_window(context);
  }
}


static int uint8_slider(ta_Context *context, unsigned char *value, int low,
  int high)
{
  static float slider_value;
  ta_push_id(context, &value, sizeof(value));
  slider_value = *value;
  int result = ta_slider_ex(context, &slider_value, low, high, 0, "%.0f",
    TA_OPT_ALIGNCENTER);
  *value = slider_value;
  ta_pop_id(context);
  return result;
}


static void style_window(ta_Context *context) {
  static struct { const char *label; int color_index; } colors[] = {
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

  if (ta_begin_window(context, "Style Editor", ta_rect(350, 250, 300, 240))) {
    int slider_width = ta_get_current_container(context)->body.w * 0.14;
    ta_layout_row(context, 6, (int[]) { 80, slider_width, slider_width,
      slider_width, slider_width, -1 }, 0);
    for (int color_index = 0; colors[color_index].label; color_index++) {
      ta_label(context, colors[color_index].label);
      uint8_slider(context, &context->style->colors[color_index].r, 0, 255);
      uint8_slider(context, &context->style->colors[color_index].g, 0, 255);
      uint8_slider(context, &context->style->colors[color_index].b, 0, 255);
      uint8_slider(context, &context->style->colors[color_index].a, 0, 255);
      ta_draw_rect(context, ta_layout_next(context),
        context->style->colors[color_index]);
    }
    ta_end_window(context);
  }
}


static void process_frame(ta_Context *context, int width, int height) {
  ta_begin(context);
  /* The window is the popup placement viewport: selects and menus near an
  ** edge flip and shift to stay on screen. */
  ta_set_screen_bounds(context, ta_rect(0, 0, width, height));
  /* draw the background as an ordinary command: a cached renderer can then
  ** repaint any tile without the application having to clear it separately */
  ta_draw_rect(context, ta_rect(0, 0, width, height),
    ta_color(background_color[0], background_color[1], background_color[2], 255));
  style_window(context);
  log_window(context);
  test_window(context);
  ta_end(context);
}

#endif
