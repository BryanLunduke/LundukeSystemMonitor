// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "pages.hpp"

#include "draw.hpp"
#include "format.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace lsm {
namespace {

constexpr double kPi = 3.14159265358979323846;

void rounded_box(const Cairo::RefPtr<Cairo::Context>& cr, double x, double y, double w, double h,
                 double rad) {
  if (rad > w / 2) rad = w / 2;
  if (rad > h / 2) rad = h / 2;
  cr->begin_new_sub_path();
  cr->arc(x + w - rad, y + rad, rad, -kPi / 2, 0);
  cr->arc(x + w - rad, y + h - rad, rad, 0, kPi / 2);
  cr->arc(x + rad, y + h - rad, rad, kPi / 2, kPi);
  cr->arc(x + rad, y + rad, rad, kPi, 3 * kPi / 2);
  cr->close_path();
}

void draw_leds(const Cairo::RefPtr<Cairo::Context>& cr, Gtk::Widget& widget, Rect area,
               const std::vector<double>& percents) {
  const int n = static_cast<int>(percents.size());
  if (n <= 0 || area.h < 20) return;
  const double label_h = 14;
  const double bar_top = area.y + 4;
  const double bar_h = std::max(8.0, area.h - label_h - 8);
  // Narrow columns of separate lamps. Wide slabs read as one dark block.
  // Shrink to the panel. A fixed 8px lamp overflows once there are dozens of cores.
  double gap = n > 24 ? 2.0 : 6.0;
  double bw = (area.w - gap * (n - 1)) / n;
  const double cap = n > 16 ? 16.0 : 22.0;
  if (bw > cap) bw = cap;
  if (bw < 3.0) {
    gap = 1.0;
    bw = (area.w - gap * (n - 1)) / n;
  }
  if (bw < 2.0) bw = 2.0;
  const double total = bw * n + gap * (n - 1);
  double x = area.x + std::max(0.0, (area.w - total) / 2.0);
  cr->save();
  cr->rectangle(area.x, area.y, area.w, area.h);
  cr->clip();
  const int segs = 8;
  const double seg_gap = 3.0;
  double seg_h = (bar_h - seg_gap * (segs - 1)) / segs;
  if (seg_h > bw) seg_h = bw;
  const double stack_h = segs * seg_h + (segs - 1) * seg_gap;
  const double stack_top = bar_top + std::max(0.0, bar_h - stack_h);
  for (int i = 0; i < n; ++i) {
    double pct = percents[static_cast<std::size_t>(i)];
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    int lit = static_cast<int>(std::lround(pct / 100.0 * segs));
    if (pct >= 4.0 && lit < 1) lit = 1;
    if (lit > segs) lit = segs;
    for (int s = 0; s < segs; ++s) {
      const bool on = s >= segs - lit;
      const double y = stack_top + s * (seg_h + seg_gap);
      if (on) {
        cr->set_source_rgba(theme::green.r, theme::green.g, theme::green.b, 0.28);
        cr->rectangle(x - 1.5, y - 1.0, bw + 3.0, seg_h + 2.0);
        cr->fill();
      }
      rounded_box(cr, x, y, bw, std::max(3.0, seg_h), 1.4);
      if (!on) {
        cr->set_source_rgba(theme::green.r, theme::green.g, theme::green.b, 0.22);
        cr->fill_preserve();
        cr->set_source_rgba(theme::green.r, theme::green.g, theme::green.b, 0.45);
        cr->set_line_width(1);
        cr->stroke();
      } else {
        const double rank = lit <= 1 ? 1.0 : 1.0 - static_cast<double>(s - (segs - lit)) / static_cast<double>(lit);
        cr->set_source_rgba(theme::green.r, theme::green.g, theme::green.b, 0.55 + 0.45 * rank);
        cr->fill();
      }
    }
    if (bw >= 10) {
      char buf[16];
      std::snprintf(buf, sizeof buf, "%.0f%%", pct);
      show_text(widget, cr, buf, x + bw / 2.0, stack_top + stack_h + 2, "DejaVu Sans Mono 7", theme::green,
                Align::Center);
    }
    x += bw + gap;
  }
  cr->restore();
}

}  // namespace

bool CpuPage::ease_cores() {
  std::vector<double> target;
  if (snap_) {
    for (std::size_t i = 1; i < snap_->cpus.size(); ++i) target.push_back(snap_->cpus[i].busy);
  }
  if (shown_cores_.size() != target.size()) {
    shown_cores_ = target;
    return false;
  }
  bool moving = false;
  for (std::size_t i = 0; i < target.size(); ++i) {
    const double d = target[i] - shown_cores_[i];
    // Ignore sub-percent jitter so an idle machine does not keep a timer running.
    if (std::fabs(d) > 3.0) {
      shown_cores_[i] += d * 0.45;
      moving = true;
    } else {
      shown_cores_[i] = target[i];
    }
  }
  return moving;
}

bool CpuPage::on_draw(const Cairo::RefPtr<Cairo::Context>& cr) {
  const gint64 t0 = g_get_monotonic_time();
  const int W = std::max(1, get_allocated_width());
  const int H = std::max(1, get_allocated_height());
  const double m = 8;
  const double gap = 6;
  const double graph_h = std::max(80.0, (H - 2 * m - gap) * 0.48);
  const Rect top{m, m, W - 2 * m, graph_h};
  const Rect cores{m, m + graph_h + gap, W - 2 * m, H - m - (m + graph_h + gap)};
  Rect g{top.x + 8, top.y + 28, top.w - 16, top.h - 48};
  if (g.h < 10) g.h = 10;
  if (Cairo::RefPtr<Cairo::Context> off = chrome_.begin(W, H, 0)) {
    paint_bg(off, W, H);
    draw_panel(off, top, theme::green);
    draw_grid(off, g, theme::green);
    show_text(*this, off, "CPU", top.x + 10, top.y + 6, "DejaVu Sans Bold 11", theme::green);
    show_text(*this, off, "total", top.x + 28, top.y + top.h - 18, "DejaVu Sans 8", theme::green);
    off->set_source_rgb(theme::green.r, theme::green.g, theme::green.b);
    off->set_line_width(2);
    off->move_to(top.x + 12, top.y + top.h - 12);
    off->line_to(top.x + 24, top.y + top.h - 12);
    off->stroke();
    show_text(*this, off, "kernel", top.x + 92, top.y + top.h - 18, "DejaVu Sans 8", theme::kernel);
    off->set_source_rgb(theme::kernel.r, theme::kernel.g, theme::kernel.b);
    off->set_line_width(2);
    off->move_to(top.x + 76, top.y + top.h - 12);
    off->line_to(top.x + 88, top.y + top.h - 12);
    off->stroke();
    if (cores.h > 20) {
      draw_panel(off, cores, theme::green);
      show_text(*this, off, "PER CORE", cores.x + 10, cores.y + 6, "DejaVu Sans Bold 9", theme::green);
      show_text(*this, off, "% busy", cores.x + cores.w - 10, cores.y + 7, "DejaVu Sans 8", theme::muted,
                Align::Right);
    }
  }
  chrome_.paint(cr);
  std::string meta = "—";
  if (snap_ && snap_->threads > 0) {
    meta = std::to_string(snap_->threads) + (snap_->threads == 1 ? " thread" : " threads");
    const std::string freq = format_freq(snap_->mhz);
    if (!freq.empty()) meta += "  ·  " + freq;
  }
  show_text(*this, cr, meta, top.x + 48, top.y + 8, "DejaVu Sans 9", theme::muted);
  const bool cpu_hot = snap_ && snap_->cpu_busy >= 90.0;
  const Rgb cpu_color = cpu_hot ? mix_rgb(theme::green, theme::amber, 0.35 + 0.65 * alert_) : theme::green;
  const std::string pct = snap_ && snap_->has_delta ? format_percent_int(snap_->cpu_busy) : "—";
  show_text(*this, cr, pct, top.x + top.w - 10, top.y + 4, "DejaVu Sans Mono Bold 18", cpu_color,
            Align::Right);

  if (hist_) {
    stroke_series(cr, g, hist_->cpu, 0, 1, theme::green, 1.6, false, true);
    stroke_series(cr, g, hist_->kernel, 0, 1, theme::kernel, 1.2, false, false);
  }
  if (snap_) {
    std::string foot;
    if (snap_->has_load) foot = "load " + format_load(snap_->load1);
    if (snap_->temp_c >= 0) {
      if (!foot.empty()) foot += "  ·  ";
      foot += std::to_string(static_cast<int>(std::lround(snap_->temp_c))) + " °C";
    }
    if (!foot.empty()) {
      show_text(*this, cr, foot, top.x + top.w - 12, top.y + top.h - 18, "DejaVu Sans 8", theme::muted,
                Align::Right);
    }
  }

  if (cores.h > 20) {
    std::vector<double> bars = shown_cores_;
    if (bars.empty() && snap_) {
      for (std::size_t i = 1; i < snap_->cpus.size(); ++i) bars.push_back(snap_->cpus[i].busy);
    }
    Rect leds{cores.x + 10, cores.y + 24, cores.w - 20, cores.h - 30};
    if (bars.empty()) {
      show_text(*this, cr, "Waiting for per-CPU samples", leds.x, leds.y + 8, "DejaVu Sans 9",
                theme::muted);
    } else {
      draw_leds(cr, *this, leds, bars);
    }
  }
  log_frame("cpu", t0);
  return false;
}

}  // namespace lsm
