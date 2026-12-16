// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "draw.hpp"

#include "format.hpp"

#include <algorithm>
#include <cmath>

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

void build_series(const Cairo::RefPtr<Cairo::Context>& cr, Rect rect,
                  const std::vector<double>& values, double ymin, double ymax, bool from_center,
                  bool downward) {
  if (values.empty() || rect.w < 2 || rect.h < 2) return;
  const std::size_t n = values.size();
  auto x_of = [&](std::size_t i) {
    if (n == 1) return rect.x;
    return rect.x + rect.w * static_cast<double>(i) / static_cast<double>(n - 1);
  };
  auto y_of = [&](double v) {
    return series_y(rect, unit_scale(v, ymin, ymax), from_center, downward);
  };
  if (n == 1) {
    const double y = y_of(values[0]);
    cr->move_to(rect.x, y);
    cr->line_to(rect.x + rect.w, y);
    return;
  }
  cr->move_to(x_of(0), y_of(values[0]));
  for (std::size_t i = 1; i < n; ++i) cr->line_to(x_of(i), y_of(values[i]));
}

void glow_stroke(const Cairo::RefPtr<Cairo::Context>& cr, Rect rect, const std::vector<double>& values,
                 double ymin, double ymax, Rgb color, double width, bool dashed, bool from_center,
                 bool downward, bool fill) {
  if (values.empty()) return;
  cr->save();
  cr->rectangle(rect.x, rect.y, rect.w, rect.h);
  cr->clip();
  cr->set_line_join(Cairo::LINE_JOIN_ROUND);
  cr->set_line_cap(Cairo::LINE_CAP_ROUND);
  auto path = [&]() { build_series(cr, rect, values, ymin, ymax, from_center, downward); };
  if (fill && !from_center) {
    path();
    const double x1 = rect.x + rect.w;
    const double base = series_y(rect, 0, false, false);
    cr->line_to(x1, base);
    cr->line_to(rect.x, base);
    cr->close_path();
    cr->set_source_rgba(color.r, color.g, color.b, 0.14);
    cr->fill();
  }
  if (dashed) {
    std::vector<double> dashes = {4.0, 3.0};
    cr->set_dash(dashes, 0);
  }
  path();
  cr->set_line_width(width + 4.0);
  cr->set_source_rgba(color.r, color.g, color.b, 0.16);
  cr->stroke();
  path();
  cr->set_line_width(width + 1.6);
  cr->set_source_rgba(color.r, color.g, color.b, 0.38);
  cr->stroke();
  path();
  cr->set_line_width(width);
  cr->set_source_rgb(color.r, color.g, color.b);
  cr->stroke();
  if (!dashed) {
    const double t = unit_scale(values.back(), ymin, ymax);
    const double x = rect.x + rect.w - 1.5;
    const double y = series_y(rect, t, from_center, downward);
    cr->set_dash(std::vector<double>(), 0);
    cr->arc(x, y, 2.4, 0, 2 * kPi);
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
  double peak = 1;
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

void draw_sweep(const Cairo::RefPtr<Cairo::Context>& cr, Rect rect, double sweep, Rgb color) {
  if (rect.empty() || sweep < 0 || sweep >= 1) return;
  cr->save();
  cr->rectangle(rect.x, rect.y, rect.w, rect.h);
  cr->clip();
  const double x = std::floor(rect.x + rect.w * sweep) + 0.5;
  cr->set_source_rgba(color.r, color.g, color.b, 0.22);
  cr->set_line_width(7);
  cr->move_to(x, rect.y);
  cr->line_to(x, rect.y + rect.h);
  cr->stroke();
  cr->restore();
}

int show_text(Gtk::Widget& widget, const Cairo::RefPtr<Cairo::Context>& cr, const std::string& text,
              double x, double y, const std::string& font, Rgb color, Align align, double max_w) {
  if (text.empty()) return 0;
  auto layout = widget.create_pango_layout(text);
  layout->set_font_description(Pango::FontDescription(font));
  if (max_w > 2) {
    layout->set_width(static_cast<int>(max_w * PANGO_SCALE));
    layout->set_ellipsize(Pango::ELLIPSIZE_END);
  }
  int tw = 0;
  int th = 0;
  layout->get_pixel_size(tw, th);
  double dx = x;
  if (align == Align::Right) dx = x - tw;
  else if (align == Align::Center) dx = x - tw / 2.0;
  cr->set_source_rgb(color.r, color.g, color.b);
  cr->move_to(dx, y);
  layout->show_in_cairo_context(cr);
  return tw;
}

}  // namespace lsm
