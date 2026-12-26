// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "draw.hpp"

#include "format.hpp"

#include <pango/pangocairo.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <unordered_set>
#include <vector>

namespace lsm {
namespace {

constexpr double kPi = 3.14159265358979323846;

void rounded(const Cairo::RefPtr<Cairo::Context>& cr, Rect rect, double rad) {
  double x = rect.x;
  double y = rect.y;
  double w = rect.w;
  double h = rect.h;
  if (rad > w / 2) rad = w / 2;
  if (rad > h / 2) rad = h / 2;
  cr->begin_new_sub_path();
  cr->arc(x + w - rad, y + rad, rad, -kPi / 2, 0);
  cr->arc(x + w - rad, y + h - rad, rad, 0, kPi / 2);
  cr->arc(x + rad, y + h - rad, rad, kPi / 2, kPi);
  cr->arc(x + rad, y + rad, rad, kPi, 3 * kPi / 2);
  cr->close_path();
}

// Keep 0% and 100% off the clip edge so a quiet line is not swallowed by the border.
constexpr double kPlotInset = 3.0;

double series_y(Rect rect, double t, bool from_center, bool downward) {
  if (from_center) {
    const double mid = rect.y + rect.h / 2.0;
    const double reach = std::max(1.0, rect.h / 2.0 - kPlotInset);
    return downward ? mid + t * reach : mid - t * reach;
  }
  const double inner = std::max(1.0, rect.h - 2.0 * kPlotInset);
  return rect.y + rect.h - kPlotInset - t * inner;
}

double series_x(Rect rect, std::size_t i, std::size_t n) {
  if (n < 2) return rect.x + rect.w;
  return rect.x + rect.w * static_cast<double>(i) / static_cast<double>(n - 1);
}

void build_series(const Cairo::RefPtr<Cairo::Context>& cr, Rect rect,
                  const std::vector<double>& values, double ymin, double ymax, bool from_center,
                  bool downward) {
  if (values.size() < 2 || rect.w < 2 || rect.h < 2) return;
  const std::size_t n = values.size();
  auto x_of = [&](std::size_t i) { return series_x(rect, i, n); };
  auto y_of = [&](double v) {
    return series_y(rect, unit_scale(v, ymin, ymax), from_center, downward);
  };
  cr->move_to(x_of(0), y_of(values[0]));
  for (std::size_t i = 1; i < n; ++i) cr->line_to(x_of(i), y_of(values[i]));
}

void glow_stroke(const Cairo::RefPtr<Cairo::Context>& cr, Rect rect, const std::vector<double>& values,
                 double ymin, double ymax, Rgb color, double width, bool dashed, bool from_center,
                 bool downward, bool fill) {
  if (values.empty() || rect.w < 2 || rect.h < 2) return;
  cr->save();
  cr->rectangle(rect.x, rect.y, rect.w, rect.h);
  cr->clip();
  cr->set_line_join(Cairo::LINE_JOIN_ROUND);
  cr->set_line_cap(Cairo::LINE_CAP_ROUND);
  auto path = [&]() { build_series(cr, rect, values, ymin, ymax, from_center, downward); };
  if (fill && !from_center && values.size() >= 2) {
    path();
    const double x0 = series_x(rect, 0, values.size());
    const double x1 = series_x(rect, values.size() - 1, values.size());
    const double base = series_y(rect, 0, false, false);
    cr->line_to(x1, base);
    cr->line_to(x0, base);
    cr->close_path();
    cr->set_source_rgba(color.r, color.g, color.b, 0.14);
    cr->fill();
  }
  static const std::vector<double> kDash{4.0, 3.0};
  if (dashed) cr->set_dash(kDash, 0);
  // One soft pass and one crisp pass. A third stroke was most of the draw cost.
  path();
  cr->set_line_width(width + 2.4);
  cr->set_source_rgba(color.r, color.g, color.b, 0.28);
  cr->stroke();
  path();
  cr->set_line_width(width);
  cr->set_source_rgb(color.r, color.g, color.b);
  cr->stroke();
  if (!dashed) {
    const double t = unit_scale(values.back(), ymin, ymax);
    const double x = series_x(rect, values.size() - 1, values.size());
    const double y = series_y(rect, t, from_center, downward);
    cr->arc(x - 1.5, y, 2.2, 0, 2 * kPi);
    cr->set_source_rgba(color.r, color.g, color.b, 0.95);
    cr->fill();
  }
  cr->restore();
}

}  // namespace

void paint_bg(const Cairo::RefPtr<Cairo::Context>& cr, double w, double h) {
  cr->set_source_rgb(theme::bg.r, theme::bg.g, theme::bg.b);
  cr->rectangle(0, 0, w, h);
  cr->fill();
}

void draw_panel(const Cairo::RefPtr<Cairo::Context>& cr, Rect rect, Rgb accent) {
  if (rect.empty()) return;
  cr->save();
  rounded(cr, rect, 4);
  cr->set_source_rgb(theme::panel.r, theme::panel.g, theme::panel.b);
  cr->fill_preserve();
  cr->set_source_rgba(accent.r, accent.g, accent.b, 0.38);
  cr->set_line_width(1.0);
  cr->stroke();
  cr->restore();
}

void draw_grid(const Cairo::RefPtr<Cairo::Context>& cr, Rect rect, Rgb accent) {
  if (rect.empty()) return;
  cr->save();
  cr->rectangle(rect.x, rect.y, rect.w, rect.h);
  cr->clip();
  cr->set_source_rgba(accent.r, accent.g, accent.b, 0.13);
  cr->set_line_width(1);
  for (int i = 1; i <= 3; ++i) {
    const double y = std::floor(rect.y + rect.h * i / 4.0) + 0.5;
    cr->move_to(rect.x, y);
    cr->line_to(rect.x + rect.w, y);
  }
  const double step = 48;
  for (double x = rect.x + step; x < rect.x + rect.w; x += step) {
    const double cx = std::floor(x) + 0.5;
    cr->move_to(cx, rect.y);
    cr->line_to(cx, rect.y + rect.h);
  }
  cr->stroke();
  cr->restore();
}

void stroke_series(const Cairo::RefPtr<Cairo::Context>& cr, Rect rect,
                   const std::vector<double>& values, double ymin, double ymax, Rgb color,
                   double width, bool dashed, bool fill) {
  glow_stroke(cr, rect, values, ymin, ymax, color, width, dashed, false, false, fill);
}

void stroke_mirror(const Cairo::RefPtr<Cairo::Context>& cr, Rect rect,
                   const std::vector<double>& above, const std::vector<double>& below, Rgb above_color,
                   Rgb below_color) {
  if (rect.empty()) return;
  // A 1 byte/s floor pinned any real trickle to the top and bottom edges.
  // 64 KiB/s keeps a few KB/s near the centre line; larger bursts still fill it.
  constexpr double kMinPeak = 64.0 * 1024.0;
  double peak = kMinPeak;
  for (double v : above) peak = std::max(peak, v);
  for (double v : below) peak = std::max(peak, v);
  cr->save();
  cr->rectangle(rect.x, rect.y, rect.w, rect.h);
  cr->clip();
  cr->set_source_rgba(theme::muted.r, theme::muted.g, theme::muted.b, 0.35);
  cr->set_line_width(1);
  const double mid = std::floor(rect.y + rect.h / 2.0) + 0.5;
  cr->move_to(rect.x, mid);
  cr->line_to(rect.x + rect.w, mid);
  cr->stroke();
  cr->restore();
  glow_stroke(cr, rect, above, 0, peak, above_color, 1.4, false, true, false, false);
  glow_stroke(cr, rect, below, 0, peak, below_color, 1.3, false, true, true, false);
}

Cairo::RefPtr<Cairo::Context> FrameCache::begin(int width, int height, int variant) {
  if (width < 1) width = 1;
  if (height < 1) height = 1;
  if (surface && w == width && h == height && key == variant) return {};
  surface = Cairo::ImageSurface::create(Cairo::FORMAT_ARGB32, width, height);
  w = width;
  h = height;
  key = variant;
  return Cairo::Context::create(surface);
}

void FrameCache::paint(const Cairo::RefPtr<Cairo::Context>& cr) const {
  if (!surface) return;
  cr->set_source(surface, 0, 0);
  cr->paint();
}

void FrameCache::clear() {
  surface.clear();
  w = 0;
  h = 0;
  key = -1;
}

void design_text_resolution(const Glib::RefPtr<Pango::Layout>& layout) {
  if (!layout) return;
  pango_cairo_context_set_resolution(layout->get_context()->gobj(), 96.0);
}

void log_frame(const char* page, gint64 started_us) {
  static int enabled = -1;
  if (enabled < 0) enabled = g_getenv("LUNDUKE_SYSMON_FRAME") != nullptr ? 1 : 0;
  if (!enabled) return;
  std::cerr << "frame_us=" << (g_get_monotonic_time() - started_us) << " page=" << page << "\n";
}

int show_text(Gtk::Widget& widget, const Cairo::RefPtr<Cairo::Context>& cr, const std::string& text,
              double x, double y, const std::string& font, Rgb color, Align align, double max_w) {
  if (text.empty()) return 0;
  // Repeated labels ("70%", "1.2 KB/s", uptime) otherwise build a new Pango
  // layout on every redraw. The cache is UI-thread only.
  struct Cached {
    const Gtk::Widget* widget = nullptr;
    std::string text;
    std::string font;
    int max_w = 0;
    Glib::RefPtr<Pango::Layout> layout;
    int tw = 0;
    int th = 0;
  };
  static std::vector<Cached> cache;
  static std::unordered_set<const Gtk::Widget*> hooked;
  if (hooked.insert(&widget).second) {
    widget.signal_unrealize().connect([&widget] {
      cache.erase(std::remove_if(cache.begin(), cache.end(),
                                 [&](const Cached& hit) { return hit.widget == &widget; }),
                  cache.end());
      hooked.erase(&widget);
    });
  }
  const int width_key = max_w > 2 ? static_cast<int>(max_w) : 0;
  Glib::RefPtr<Pango::Layout> layout;
  int tw = 0;
  int th = 0;
  for (std::size_t i = 0; i < cache.size(); ++i) {
    const Cached& hit = cache[i];
    if (hit.widget == &widget && hit.max_w == width_key && hit.font == font && hit.text == text) {
      layout = hit.layout;
      tw = hit.tw;
      th = hit.th;
      break;
    }
  }
  if (!layout) {
    layout = widget.create_pango_layout(text);
    design_text_resolution(layout);
    layout->set_font_description(Pango::FontDescription(font));
    if (max_w > 2) {
      layout->set_width(static_cast<int>(max_w * PANGO_SCALE));
      layout->set_ellipsize(Pango::ELLIPSIZE_END);
    }
    layout->get_pixel_size(tw, th);
    cache.insert(cache.begin(), Cached{&widget, text, font, width_key, layout, tw, th});
    // An expanded process list paints more labels than the old 48-slot cache.
    if (cache.size() > 160) cache.pop_back();
  }
  double dx = x;
  if (align == Align::Right) dx = x - tw;
  else if (align == Align::Center) dx = x - tw / 2.0;
  cr->set_source_rgb(color.r, color.g, color.b);
  cr->move_to(dx, y);
  layout->show_in_cairo_context(cr);
  return tw;
}

int text_width(Gtk::Widget& widget, const std::string& text, const std::string& font) {
  if (text.empty()) return 0;
  auto layout = widget.create_pango_layout(text);
  design_text_resolution(layout);
  layout->set_font_description(Pango::FontDescription(font));
  int tw = 0;
  int th = 0;
  layout->get_pixel_size(tw, th);
  return tw;
}

}  // namespace lsm
