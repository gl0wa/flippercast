#pragma once
typedef void Canvas;
typedef void ViewPort;
typedef void Gui;

#define canvas_draw_rframe(canvas, x, y, w, h, r) ((void)(canvas))
#define canvas_draw_line(canvas, x, y, x2, y2) ((void)(x))
#define canvas_draw_disc(canvas, x, y, r) ((void)(y))
#define canvas_draw_str(canvas, x, y, label) ((void)(label))
#define canvas_draw_circle(canvas, x, y, r) ((void)(y))
#define canvas_string_width(canvas, s) ((void)(canvas), (unsigned)strlen(s))
#define canvas_clear(canvas) ((void)0)
#define canvas_set_font(canvas, font) ((void)0)
#define canvas_draw_box(canvas, x, y, w, h) ((void)0)
#define canvas_draw_rbox(canvas, x, y, w, h, r) ((void)(y))
#define canvas_set_color(canvas, color) ((void)0)
#define view_port_update(port) ((void)0)
#define view_port_alloc() NULL
#define view_port_draw_callback_set(port, fn, ctx) ((void)(fn))
#define view_port_input_callback_set(port, fn, ctx) ((void)(fn))
#define view_port_enabled_set(port, enabled) ((void)0)
#define view_port_free(port) ((void)0)
#define gui_add_view_port(gui, port, layer) ((void)(gui))
#define gui_remove_view_port(gui, port) ((void)0)
