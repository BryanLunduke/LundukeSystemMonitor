// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include <cairomm/context.h>
#include <cairomm/surface.h>
#include <glib.h>
#include <gtkmm/widget.h>
#include <pangomm/layout.h>

#include <string>
#include <vector>

namespace lsm {

struct Rgb {
  double r = 0;
  double g = 0;
  double b = 0;
  static Rgb hex(unsigned int value) {
    return {((value >> 16) & 255) / 255.0, ((value >> 8) & 255) / 255.0, (value & 255) / 255.0};
  }
};

struct Rect {
  double x = 0;
  double y = 0;
  double w = 0;
  double h = 0;
  bool empty() const { return w < 2 || h < 2; }
};

enum class Align { Left, Right, Center };

namespace theme {
inline const Rgb bg = Rgb::hex(0x05080f);
inline const Rgb panel = Rgb::hex(0x07111b);
inline const Rgb text = Rgb::hex(0xe7fff3);
inline const Rgb muted = Rgb::hex(0x7d93a1);
inline const Rgb green = Rgb::hex(0x3dff7a);
inline const Rgb magenta = Rgb::hex(0xff2bd6);
inline const Rgb cyan = Rgb::hex(0x22e8ff);
inline const Rgb amber = Rgb::hex(0xf0b429);
inline const Rgb kernel = Rgb::hex(0xff5a2a);
inline const Rgb purple = Rgb::hex(0xb06bff);
inline const Rgb shared = Rgb::hex(0xff7ad9);
inline const Rgb free_col = Rgb::hex(0x3d4a56);
inline const Rgb select = Rgb::hex(0x14606c);
inline const Rgb red = Rgb::hex(0xff4458);
}  // namespace theme

void paint_bg(const Cairo::RefPtr<Cairo::Context>& cr, double w, double h);
void draw_panel(const Cairo::RefPtr<Cairo::Context>& cr, Rect rect, Rgb accent);
void draw_grid(const Cairo::RefPtr<Cairo::Context>& cr, Rect rect, Rgb accent);
inline Rgb mix_rgb(Rgb a, Rgb b, double t) {
  if (t < 0) t = 0;
  if (t > 1) t = 1;
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

// Samples on hand span the whole plot. The oldest is at the left edge and the
// newest is at the right, so a short history is still a graph and not a mark
// in the corner. fill paints under the line down to the 0% baseline.
void stroke_series(const Cairo::RefPtr<Cairo::Context>& cr, Rect rect,
                   const std::vector<double>& values, double ymin, double ymax, Rgb color,
                   double width, bool dashed, bool fill);
void stroke_mirror(const Cairo::RefPtr<Cairo::Context>& cr, Rect rect,
                   const std::vector<double>& above, const std::vector<double>& below, Rgb above_color,
                   Rgb below_color);

struct FrameCache {
  Cairo::RefPtr<Cairo::ImageSurface> surface;
  int w = 0;
  int h = 0;
  int key = 0;
  // Returns a context when the cache must be rebuilt. Empty when it still fits.
  // key distinguishes layouts that share a size, such as compact versus wide.
  Cairo::RefPtr<Cairo::Context> begin(int width, int height, int variant);
  void paint(const Cairo::RefPtr<Cairo::Context>& cr) const;
  void clear();
};

void log_frame(const char* page, gint64 started_us);

// Custom panels are laid out in pixels for a 96 DPI screen. A scaled display
// otherwise enlarges the point size and the labels collide.
void design_text_resolution(const Glib::RefPtr<Pango::Layout>& layout);

int show_text(Gtk::Widget& widget, const Cairo::RefPtr<Cairo::Context>& cr, const std::string& text,
              double x, double y, const std::string& font, Rgb color, Align align = Align::Left,
              double max_w = 0);

int text_width(Gtk::Widget& widget, const std::string& text, const std::string& font);

}  // namespace lsm
