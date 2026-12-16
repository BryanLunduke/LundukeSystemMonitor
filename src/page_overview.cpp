// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "pages.hpp"

#include "format.hpp"

#include <glib.h>

namespace lsm {
namespace {

Rect graph_rect(Rect panel, double top) {
  const double pad = 8;
  return {panel.x + pad, panel.y + top, panel.w - pad * 2, panel.h - top - pad};
}

}  // namespace

bool OverviewPage::on_draw(const Cairo::RefPtr<Cairo::Context>& cr) {
  const gint64 t0 = g_get_monotonic_time();
  const int W = std::max(1, get_allocated_width());
  const int H = std::max(1, get_allocated_height());
  const double m = 8;
  const double gap = 6;
  const double ph = (H - 2 * m - 2 * gap) / 3.0;
  if (ph < 8 || W < 40) {
    log_frame("overview", t0);
    return false;
  }
  const Rect cpu_r{m, m, W - 2 * m, ph};
  const Rect mem_r{m, m + ph + gap, W - 2 * m, ph};
  const Rect net_r{m, m + 2 * (ph + gap), W - 2 * m, ph};
  const bool wide = expanded_;
  const char* hero = wide ? "DejaVu Sans Mono Bold 18" : "DejaVu Sans Mono Bold 15";
  const char* title_font = "DejaVu Sans Bold 10";
  const double cpu_top = wide ? 40 : 24;
  const Rect cpu_g = graph_rect(cpu_r, cpu_top);
  const Rect mem_g = graph_rect(mem_r, 24);
  const Rect net_g = graph_rect(net_r, 26);

  // Panels, grids, and the unchanging titles. Rebuilt only when the size changes.
  if (Cairo::RefPtr<Cairo::Context> off = chrome_.begin(W, H, wide ? 1 : 0)) {
    paint_bg(off, W, H);
    draw_panel(off, cpu_r, theme::green);
    draw_grid(off, cpu_g, theme::green);
    show_text(*this, off, "CPU", cpu_r.x + 10, cpu_r.y + 6, title_font, theme::green);
    draw_panel(off, mem_r, theme::magenta);
    draw_grid(off, mem_g, theme::magenta);
    show_text(*this, off, "MEMORY", mem_r.x + 10, mem_r.y + 6, title_font, theme::magenta);
    draw_panel(off, net_r, theme::cyan);
    draw_grid(off, net_g, theme::cyan);
    show_text(*this, off, "NETWORK", net_r.x + 10, net_r.y + 6, title_font, theme::cyan);
  }
  chrome_.paint(cr);

  if (wide) {
    std::string sub = "—";
    if (snap_ && snap_->threads > 0) {
      sub = std::to_string(snap_->cores > 0 ? snap_->cores : snap_->threads) + " cores";
      const std::string freq = format_freq(snap_->mhz);
      if (!freq.empty()) sub += "  ·  " + freq;
    }
    show_text(*this, cr, sub, cpu_r.x + 10, cpu_r.y + 22, "DejaVu Sans 8", theme::muted);
  }
  const bool cpu_hot = snap_ && snap_->cpu_busy >= 90.0;
  const Rgb cpu_color = cpu_hot ? mix_rgb(theme::green, theme::amber, 0.35 + 0.65 * alert_) : theme::green;
  const std::string cpu_pct = snap_ && snap_->has_delta ? format_percent_int(snap_->cpu_busy) : "—";
  show_text(*this, cr, cpu_pct, cpu_r.x + cpu_r.w - 10, cpu_r.y + 4, hero, cpu_color, Align::Right);
  if (hist_) stroke_series(cr, cpu_g, hist_->cpu, 0, 1, cpu_color, 1.6, false, true, History::cap);

  if (snap_ && snap_->mem_total > 0) {
    const uint64_t used =
        snap_->mem_available <= snap_->mem_total ? snap_->mem_total - snap_->mem_available : 0;
    const int pct = static_cast<int>(
        100.0 * static_cast<double>(used) / static_cast<double>(snap_->mem_total) + 0.5);
    const bool mem_hot = pct >= 90;
    const Rgb mem_color =
        mem_hot ? mix_rgb(theme::magenta, theme::amber, 0.35 + 0.65 * alert_) : theme::magenta;
    show_text(*this, cr, format_percent_int(pct), mem_r.x + mem_r.w - 10, mem_r.y + 4, hero, mem_color,
              Align::Right);
    show_text(*this, cr, format_gb_pair(used, snap_->mem_total), mem_r.x + mem_r.w - 78, mem_r.y + 10,
              "DejaVu Sans Mono 8", theme::magenta, Align::Right);
  } else {
    show_text(*this, cr, "—", mem_r.x + mem_r.w - 10, mem_r.y + 4, hero, theme::magenta, Align::Right);
  }
  if (hist_) stroke_series(cr, mem_g, hist_->mem, 0, 1, theme::magenta, 1.6, false, true, History::cap);

  if (snap_ && snap_->has_delta) {
    const std::string down = std::string("↓ ") + format_rate(snap_->rx_bps);
    const std::string up = std::string("↑ ") + format_rate(snap_->tx_bps);
    show_text(*this, cr, up, net_r.x + net_r.w - 10, net_r.y + 8, "DejaVu Sans Mono Bold 9", theme::magenta,
              Align::Right);
    show_text(*this, cr, down, net_r.x + net_r.w - 118, net_r.y + 8, "DejaVu Sans Mono Bold 9", theme::cyan,
              Align::Right);
  } else {
    show_text(*this, cr, "—", net_r.x + net_r.w - 10, net_r.y + 6, hero, theme::cyan, Align::Right);
  }
  if (hist_) stroke_mirror(cr, net_g, hist_->rx, hist_->tx, theme::cyan, theme::magenta, History::cap);
  log_frame("overview", t0);
  return false;
}

}  // namespace lsm
