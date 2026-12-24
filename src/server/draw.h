/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_DRAW_H
#define ZG_DRAW_H

#include <stdint.h>

/* Shapes for Zygone's menu, drawn over what is there, with their edges smoothed
 * by how far each pixel is from them. Pixels are premultiplied RGBA in memory
 * order, the layer's. Everything is in pixels; angles in radians, clockwise,
 * as y grows down. */
struct canvas {
  uint32_t *pixels;
  int width, height;
};

/* 0xRRGGBB at alpha 0 to 1, premultiplied. */
uint32_t draw_colour(uint32_t rgb, double alpha);

void draw_round_rect(const struct canvas *c, double x, double y, double w,
                     double h, double radius, uint32_t colour);
/* The line along its edge, width thick, inside it. */
void draw_round_frame(const struct canvas *c, double x, double y, double w,
                      double h, double radius, double width, uint32_t colour);
void draw_circle(const struct canvas *c, double cx, double cy, double radius,
                 uint32_t colour);
/* The top half of a circle. */
void draw_half_disc(const struct canvas *c, double cx, double cy, double radius,
                    uint32_t colour);
/* A circle's line, width thick, centred on radius. */
void draw_ring(const struct canvas *c, double cx, double cy, double radius,
               double width, uint32_t colour);
/* A line with round ends. */
void draw_segment(const struct canvas *c, double x0, double y0, double x1,
                  double y1, double width, uint32_t colour);
/* Part of a ring with round ends, from angle start, sweep clockwise. */
void draw_arc(const struct canvas *c, double cx, double cy, double radius,
              double start, double sweep, double width, uint32_t colour);
/* One line of Cantarell centred on cx and cy, size pixels to the em, made
 * smaller if it is wider than room. */
void draw_text(const struct canvas *c, double cx, double cy, double size,
               double room, uint32_t colour, const char *line);
/* How wide that line is at size, before any room makes it smaller. */
double draw_text_width(double size, const char *line);
/* src's rows from src_y, rows of them, over c at x, y: premultiplied, as the
 * shapes are. */
void draw_picture(const struct canvas *c, const struct canvas *src, int x,
                  int y, int src_y, int rows);

#endif
